// Shader DXIL (Direct3D 12, shader model 6.0 tới 6.6) -> SPIR-V 1.6.
// DXIL là LLVM bitcode đời 3.7. Tệp này tự đọc bitcode (dòng bit, bảng kiểu, hằng, metadata, thân hàm), dựng lại luồng điều khiển có cấu trúc, rồi ghi SPIR-V.
// Luồng: dxil_open -> read_module -> read_function (mọi hàm) -> signatures, resources -> emit_function (đường có cấu trúc, khó quá thì vòng lặp + switch).
// Mọi lỗi của blob đi qua bail() (longjmp), nên không nơi nào phải trả lỗi từng tầng; mọi bộ nhớ nằm trong arena và Spv.
#include "d3d_spv.h"
bool spv_done(u32 **code, size_t *words, const ShOpts *o); bool spv_check(const u32 *code, size_t words); // d3d_spvopt.c
#include <setjmp.h>
#include <stdarg.h>
#include <strings.h>

// ---- bộ nhớ và lỗi ----
typedef struct Chunk { struct Chunk *next; size_t used, cap; u8 d[]; } Chunk;
enum { TY_VOID, TY_FP, TY_INT, TY_PTR, TY_ARRAY, TY_STRUCT, TY_FUNC, TY_VEC, TY_OTHER }; // Ty.k; TY_FP: a = 16, 32, 64; TY_INT: a = số bit; TY_ARRAY: a phần tử kiểu e[0]; TY_FUNC: e[0] trả về, sau đó là tham số
typedef struct { u8 k; u32 a, n; u32 *e; } Ty;
enum { VK_NONE, VK_INT, VK_FP, VK_NULL, VK_UNDEF, VK_AGG, VK_DATA, VK_GEP, VK_GLOBAL, VK_FUNC, VK_ARG, VK_INST };
typedef struct { u8 k; bool constant; u32 ty; u64 u; u32 n; u32 *e; u64 *d; u32 nc, *ids, *vars, bb, phi; const char *name; } Val;
// u: giá trị (VK_INT, VK_FP), số lệnh (VK_INST), số hàm (VK_FUNC), addrspace (VK_GLOBAL). nc, ids: các thành phần SPIR-V; vars: biến giữ giá trị khi nó sống qua khối khác; phi: biến của phi
typedef struct { u16 op; u8 sub, flags; u32 ty, val, nv, nl, *v, *l, bb, callee; int dx; } Inst; // v: toán hạng là giá trị; l: số đi kèm (khối, chỉ số). dx: mã dx.op, -1 nếu không phải
typedef struct { u32 first, end, *succ, nsucc, *pred, npred, rpo, idom, tin, tout, loop, kid, sib; bool merge, header, done; u32 label; } Block; // loop: khối đầu của vòng lặp trong cùng, ~0 nếu không có
typedef struct { u32 ty, val; bool proto; u64 at; u32 vbase, nargs, ibase, nb; Block *b; u32 *rpo, nrpo; bool parsed, reducible; u32 id; u8 state; u32 *lparent; } Func;
typedef struct { u8 k; u32 n, *e



























































; const char *s; u32 v; } Md;                       // k: 1 chữ, 2 giá trị, 3 nút (e: số + 1, 0 là null)
typedef struct { u8 enc; u64 v; } AOp;
typedef struct { u32 n; AOp *op; } Abbrev;
typedef struct { Abbrev *a; u32 n, cap; } AList;
typedef struct Sig { u32 id; char name[48]; u8 comp, kind, interp, rows, cols; i32 row; u8 col; u32 idx[32]; u32 vars[32]; u32 base, stream; bool plain, at_vertex; struct Sig *twin; } Sig;
typedef struct { ShRes r; u32 id; u32 sym; ShLoc loc, ctr; bool located, ctr_located, atomic, coherent, nonuni, big; u32 var, img, elem, ctrvar, elemvar[16], long_elem, long_var, offvar[2]; ShLoc offloc[2]; u8 offst[2]; } Res; // off*: bảng số byte lệch của buffer và của bộ đếm; offst: 0 chưa hỏi, 1 không có, 2 có
typedef struct Exit { struct Exit *next; u32 target; u32 *pos, npos, cap; bool pinned; } Exit;
typedef struct { u32 header, cont, merge; Exit *exits; } Loop;
typedef struct {
    jmp_buf jb; char err[200]; Chunk *mem; size_t total, limit;
    const u8 *p; u64 bits, at;                                                      // dòng bit
    AList info[32]; u64 *op; u32 nop, op_cap, code;                                 // bản ghi vừa đọc
    Ty *ty; u32 nty, ty_cap; Val *val; u32 nval, val_cap, nmod; Inst *in; u32 nin, in_cap; Func *fn; u32 nfn, fn_cap; Md *md; u32 nmd, md_cap;
    u32 *globals, nglobals; u64 *globals_init; u32 md_entry, md_res;
    u32 cur, cur_base;                                                              // hàm đang đọc
    u32 t_i1, t_ptr, relative;
    // shader
    int stage; u32 sm_minor; const ShOpts *o; Shader *out; Sig *sig[3]; int nsig[3]; Res *res; u32 nres, res_cap; u64 flags; bool native16;
    u32 entry, patch_fn; const char *entry_name;
    // SPIR-V
    u32 mesh_v, mesh_p, mesh_ix, payload, payload_ty; Spv m; u32 *iface, niface, iface_cap; u32 bi[8][2]; int nbi; u32 u32t, i32t, f32t, boolt, push, clipvar[4], clipn[4]; u32 point_var;
    u8 *nudone; u32 nucap; u32 noff, offs[8][3]; bool prim_ext, lib; u8 cs_grad; /* đạo hàm trong compute: 1 theo ô 2 x 2, 2 theo hàng */ const char *pick; u32 ents[64], nents; Func *f; u32 fi, bbnow, selvar; bool dispatch, bad; int depth, calls;
} C;

__attribute__((noreturn, format(printf, 2, 3))) static void bail(C *c, const char *f, ...) { va_list a; va_start(a, f); vsnprintf(c->err, sizeof c->err, f, a); va_end(a); longjmp(c->jb, 1); }
static void *mem(C *c, size_t n) { // luôn trả vùng đã xoá về 0
    n = (n + 15) & ~(size_t)15; Chunk *k = c->mem;
    if (!k || k->cap - k->used < n) {
        size_t cap = n > 65536 ? n : 65536; if (n > c->limit || c->total + cap > c->limit) bail(c, "shader quá lớn"); if (!(k = malloc(sizeof *k + cap))) bail(c, "hết bộ nhớ");
        k->next = c->mem; k->used = 0; k->cap = cap; c->mem = k; c->total += cap;
    }
    void *r = k->d + k->used; k->used += n; return memset(r, 0, n);
}
static void *grow(C *c, void *old, u32 n, u32 *cap, size_t each) { // chỗ cho phần tử thứ n
    if (n < *cap) return old;
    u32 to = *cap ? *cap * 2 : 64; while (to <= n) { if (to > 1u << 28) bail(c, "shader quá lớn"); to *= 2; }
    void *r = mem(c, to * each); if (*cap) memcpy(r, old, *cap * each); *cap = to; return r;
}
#define PUSH(c, arr, n, cap) (*(typeof(arr))(arr = grow(c, arr, n, &(cap), sizeof *(arr)), (arr) + (n)++))

// ---- dòng bit ----
static u64 rd(C *c, u32 n) {
    if (n > 64 || c->bits - c->at < n) bail(c, "bitcode bị cắt");
    u64 v = 0; for (u32 k = 0; k < n;) { u32 in = (u32)(c->at & 7), take = 8 - in; if (take > n - k) take = n - k; v |= (u64)(c->p[c->at >> 3] >> in & ((1u << take) - 1)) << k; k += take; c->at += take; }
    return v;
}
static u64 vbr(C *c, u32 n) {
    if (n < 2 || n > 32) bail(c, "bitcode hỏng (vbr)");
    u64 v = 0, hi = 1ull << (n - 1); for (u32 s = 0;; s += n - 1) { u64 x = rd(c, n); if (s < 64) v |= (x & (hi - 1)) << s; if (!(x & hi)) return v; if (s > 70) bail(c, "bitcode hỏng (vbr dài)"); }
}
static void align32(C *c) { c->at = (c->at + 31) & ~31ull; if (c->at > c->bits) bail(c, "bitcode bị cắt"); }
typedef struct { u32 id, width; u64 end; AList a; } Blk;
enum { EV_END, EV_BLOCK, EV_RECORD };
static void enter(C *c, Blk *b, u32 id) {
    b->id = id; b->width = (u32)vbr(c, 4); align32(c); u64 len = rd(c, 32) * 32; if (len > c->bits - c->at || b->width < 2 || b->width > 32) bail(c, "bitcode hỏng (khối %u)", id); b->end = c->at + len;
    memset(&b->a, 0, sizeof b->a); if (id < 32) for (u32 k = 0; k < c->info[id].n; k++) PUSH(c, b->a.a, b->a.n, b->a.cap) = c->info[id].a[k];
}
static Abbrev read_abbrev(C *c) {
    Abbrev a; a.n = (u32)vbr(c, 5); if (a.n > 4096 || !a.n) bail(c, "bitcode hỏng (abbrev)"); a.op = mem(c, a.n * sizeof *a.op);
    for (u32 k = 0; k < a.n; k++) {
        if (rd(c, 1)) { a.op[k].enc = 0; a.op[k].v = vbr(c, 8); continue; }
        a.op[k].enc = (u8)rd(c, 3); if (a.op[k].enc < 1 || a.op[k].enc > 5) bail(c, "bitcode hỏng (kiểu abbrev)");
        if (a.op[k].enc <= 2) { a.op[k].v = vbr(c, 5); if (a.op[k].v > 64 || (a.op[k].enc == 2 && (a.op[k].v == 1 || a.op[k].v > 32))) bail(c, "bitcode hỏng (cỡ abbrev)"); }
    }
    return a;
}
static void op_add(C *c, u64 v) { PUSH(c, c->op, c->nop, c->op_cap) = v; }
static u64 scalar(C *c, const AOp *o) {
    static const char tab[] = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789._";
    switch (o->enc) { case 0: return o->v; case 1: return o->v ? rd(c, (u32)o->v) : 0; case 2: return o->v ? vbr(c, (u32)o->v) : 0; case 4: return (u8)tab[rd(c, 6)]; default: bail(c, "bitcode hỏng (abbrev lồng)"); }
}
static int next(C *c, Blk *b, u32 *sub) { // đọc tới sự kiện kế; bản ghi nằm ở c->code, c->op
    for (;;) {
        if (c->at >= b->end) return EV_END;
        u32 id = (u32)rd(c, b->width);
        if (id == 0) { align32(c); return EV_END; }
        if (id == 1) { *sub = (u32)vbr(c, 8); return EV_BLOCK; }
        if (id == 2) { Abbrev a = read_abbrev(c); PUSH(c, b->a.a, b->a.n, b->a.cap) = a; continue; }
        c->nop = 0;
        if (id == 3) { c->code = (u32)vbr(c, 6); u64 n = vbr(c, 6); if (n > (c->bits - c->at) / 6 + 1) bail(c, "bitcode hỏng (bản ghi)"); for (u64 k = 0; k < n; k++) op_add(c, vbr(c, 6)); return EV_RECORD; }
        if (id - 4 >= b->a.n) bail(c, "bitcode hỏng (abbrev %u)", id);
        const Abbrev a = b->a.a[id - 4];
        for (u32 k = 0; k < a.n; k++) {
            if (a.op[k].enc == 3) {
                if (k + 2 != a.n) bail(c, "bitcode hỏng (mảng)");
                u64 n = vbr(c, 6); if (n > c->bits - c->at + 1) bail(c, "bitcode hỏng (mảng)"); for (u64 j = 0; j < n; j++) op_add(c, scalar(c, &a.op[k + 1])); break;
            }
            if (a.op[k].enc == 5) { u64 n = vbr(c, 6); align32(c); if (n > (c->bits - c->at) / 8) bail(c, "bitcode hỏng (blob)"); for (u64 j = 0; j < n; j++) op_add(c, rd(c, 8)); align32(c); break; }
            op_add(c, scalar(c, &a.op[k]));
        }
        if (!c->nop) bail(c, "bitcode hỏng (bản ghi rỗng)");
        c->code = (u32)c->op[0]; c->op++; c->nop--; c->op_cap--; return EV_RECORD; // op trỏ vào arena nên dịch được
    }
}
static void skip(C *c, Blk *b) { c->at = b->end; }
static u64 opn(C *c, u32 k) { if (k >= c->nop) bail(c, "bản ghi %u thiếu toán hạng", c->code); return c->op[k]; }
static i64 svbr(u64 v) { return v & 1 ? (v == 1 ? INT64_MIN : -(i64)(v >> 1)) : (i64)(v >> 1); }
static const char *text(C *c, u32 from) { char *s = mem(c, c->nop - (from < c->nop ? from : c->nop) + 1ul); for (u32 k = from; k < c->nop; k++) s[k - from] = (char)c->op[k]; return s; }

// ---- kiểu, hằng, metadata ----
static const Ty *type_at(C *c, u32 t) { if (t >= c->nty) bail(c, "kiểu %u không có", t); return &c->ty[t]; }
static u32 add_type(C *c, Ty t) { PUSH(c, c->ty, c->nty, c->ty_cap) = t; return c->nty - 1; }
static u32 *copy_ops(C *c, u32 from, u32 *n) { *n = from < c->nop ? c->nop - from : 0; u32 *e = mem(c, *n * 4ul + 4); for (u32 k = 0; k < *n; k++) e[k] = (u32)c->op[from + k]; return e; }
static void read_types(C *c) {
    Blk b; enter(c, &b, 17); u32 sub;
    for (int ev; (ev = next(c, &b, &sub)) != EV_END;) {
        if (ev == EV_BLOCK) { Blk s; enter(c, &s, sub); skip(c, &s); continue; }
        Ty t = { .k = TY_OTHER };
        switch (c->code) {
        case 1: case 19: continue;
        case 2: t.k = TY_VOID; break;
        case 3: t.k = TY_FP; t.a = 32; break; case 4: t.k = TY_FP; t.a = 64; break; case 10: t.k = TY_FP; t.a = 16; break;
        case 7: t.k = TY_INT; t.a = (u32)opn(c, 0); if (!t.a || t.a > 64) t.k = TY_OTHER; break;
        case 8: t.k = TY_PTR; t.e = copy_ops(c, 0, &t.n); t.a = t.n > 1 ? t.e[1] : 0; break;
        case 11: t.k = TY_ARRAY; t.a = opn(c, 0) > 1u << 24 ? ~0u : (u32)c->op[0]; t.e = copy_ops(c, 1, &t.n); if (!t.n) bail(c, "kiểu mảng hỏng"); break;
        case 12: t.k = TY_VEC; t.a = (u32)opn(c, 0); t.e = copy_ops(c, 1, &t.n); break;
        case 18: case 20: t.k = TY_STRUCT; t.e = copy_ops(c, 1, &t.n); break;
        case 21: t.k = TY_FUNC; t.e = copy_ops(c, 1, &t.n); if (!t.n) bail(c, "kiểu hàm hỏng"); break;
        default: break;
        }
        add_type(c, t);
    }
}
static u32 vidx(C *c, u32 id) { return id < c->nmod || !c->cur_base ? id : c->cur_base + (id - c->nmod); } // số giá trị trong bitcode -> chỗ trong c->val (mỗi hàm một đoạn riêng)
static Val *add_val(C *c, Val v) { PUSH(c, c->val, c->nval, c->val_cap) = v; return &c->val[c->nval - 1]; }
static void read_constants(C *c) {
    Blk b; enter(c, &b, 11); u32 sub, ty = 0;
    for (int ev; (ev = next(c, &b, &sub)) != EV_END;) {
        if (ev == EV_BLOCK) { Blk s; enter(c, &s, sub); skip(c, &s); continue; }
        if (c->code == 1) { ty = (u32)opn(c, 0); type_at(c, ty); continue; }
        Val v = { .ty = ty, .k = VK_UNDEF }; const Ty *t = type_at(c, ty);
        switch (c->code) {
        case 2: v.k = VK_NULL; break;
        case 3: break;
        case 4: v.k = VK_INT; v.u = (u64)svbr(opn(c, 0)); break;
        case 6: v.k = VK_FP; v.u = opn(c, 0); break;
        case 7: v.k = VK_AGG; v.e = copy_ops(c, 0, &v.n); for (u32 k = 0; k < v.n; k++) v.e[k] = vidx(c, v.e[k]); break;
        case 8: case 9: case 22:
            v.k = VK_DATA; v.n = c->nop + (c->code == 9); if (t->k != TY_ARRAY && t->k != TY_VEC) bail(c, "hằng mảng sai kiểu");
            v.d = mem(c, v.n * 8ul + 8); memcpy(v.d, c->op, c->nop * 8ul); break;
        case 12: case 20: { // GEP hằng: số lẻ thì đứng đầu là kiểu
            u32 at = c->nop & 1, n = (c->nop - at) / 2; v.k = VK_GEP; v.n = n; v.e = mem(c, n * 4ul + 4); for (u32 k = 0; k < n; k++) v.e[k] = vidx(c, (u32)c->op[at + 2 * k + 1]); if (!n) bail(c, "GEP hỏng"); break; }
        case 11: if (c->nop > 2 && opn(c, 0) == 11 && t->k == TY_PTR) { v.k = VK_GEP; v.u = 1; v.n = 1; v.e = mem(c, 4); v.e[0] = vidx(c, (u32)opn(c, 2)); } else v.k = VK_NONE; break; // đổi kiểu con trỏ, u = 1
        default: v.k = VK_NONE; break; // biểu thức hằng khác: báo lỗi khi có nơi dùng
        }
        add_val(c, v);
    }
}
static void read_metadata(C *c) {
    Blk b; enter(c, &b, 15); u32 sub; const char *name = NULL;
    for (int ev; (ev = next(c, &b, &sub)) != EV_END;) {
        if (ev == EV_BLOCK) { Blk s; enter(c, &s, sub); skip(c, &s); continue; }
        Md m = { 0 };
        switch (c->code) {
        case 4: name = text(c, 0); continue;
        case 6: case 11: continue;
        case 10: if (name && !strcmp(name, "dx.entryPoints") && c->nop) { c->md_entry = (u32)c->op[0] + 1; for (u32 k = 0; k < c->nop && c->nents < 64; k++) c->ents[c->nents++] = (u32)c->op[k] + 1; } else if (name && !strcmp(name, "dx.resources") && c->nop) c->md_res = (u32)c->op[0] + 1; name = NULL; continue;
        case 1: m.k = 1; m.s = text(c, 0); break;
        case 2: m.k = 2; m.v = (u32)opn(c, 1); break;
        case 3: case 5: m.k = 3; m.e = copy_ops(c, c->code == 5 && 0, &m.n); break;
        default: break; // thông tin gỡ lỗi: chỉ giữ chỗ cho đúng số
        }
        PUSH(c, c->md, c->nmd, c->md_cap) = m;
    }
}
static const Md *md_at(C *c, u32 ref) { static const Md none; return ref && ref <= c->nmd ? &c->md[ref - 1] : &none; } // ref: số + 1
static const Md *md_kid(C *c, const Md *m, u32 k) { return m->k == 3 && k < m->n ? md_at(c, m->e[k]) : md_at(c, 0); }
static u64 md_int(C *c, const Md *m, u64 def) { if (m->k != 2 || m->v >= c->nmod) return def; const Val *v = &c->val[m->v]; return v->k == VK_INT ? v->u : v->k == VK_NULL ? 0 : def; }
static u64 md_num(C *c, const Md *m, u32 k, u64 def) { return md_int(c, md_kid(c, m, k), def); }

// ---- module và thân hàm ----
static void read_module(C *c, Blk *b) {
    u32 sub, cap_g = 0, cap_gi = 0, ng2 = 0;
    for (int ev; (ev = next(c, b, &sub)) != EV_END;) {
        if (ev == EV_BLOCK) {
            switch (sub) {
            case 0: { Blk s; enter(c, &s, 0); u32 x, cur = ~0u; memset(&s.a, 0, sizeof s.a); // BLOCKINFO: abbrev định nghĩa ở đây thuộc về khối SETBID
                for (;;) {
                    if (c->at >= s.end) break;
                    u64 was = c->at; u32 id = (u32)rd(c, s.width);
                    if (id == 0) { align32(c); break; }
                    if (id == 2) { Abbrev a = read_abbrev(c); if (cur < 32) PUSH(c, c->info[cur].a, c->info[cur].n, c->info[cur].cap) = a; continue; }
                    c->at = was; if (next(c, &s, &x) != EV_RECORD) bail(c, "BLOCKINFO hỏng"); if (c->code == 1) cur = (u32)opn(c, 0);
                } break; }
            case 17: read_types(c); break;
            case 11: read_constants(c); break;
            case 15: read_metadata(c); break;
            case 14: { Blk s; enter(c, &s, 14); u32 x; for (int e2; (e2 = next(c, &s, &x)) != EV_END;) {
                    if (e2 == EV_BLOCK) { Blk q; enter(c, &q, x); skip(c, &q); } else if ((c->code == 1 || c->code == 3) && c->nop && c->op[0] < c->nval) c->val[c->op[0]].name = text(c, c->code == 1 ? 1 : 2);
                } break; }
            case 12: { Blk s; u64 at = c->at; enter(c, &s, 12); u32 k = 0; while (k < c->nfn && (c->fn[k].proto || c->fn[k].at)) k++; if (k == c->nfn) bail(c, "thừa thân hàm"); c->fn[k].at = at + 1; skip(c, &s); break; }
            default: { Blk s; enter(c, &s, sub); skip(c, &s); }
            }
            continue;
        }
        if (c->code == 1) c->relative = (u32)opn(c, 0);
        else if (c->code == 7) { // biến toàn cục
            u32 t = (u32)opn(c, 0), f = (u32)opn(c, 1), as = f >> 2; const Ty *p = type_at(c, t);
            if (!(f & 2)) { if (p->k != TY_PTR || !p->n) bail(c, "biến toàn cục hỏng"); as = p->a; t = p->e[0]; type_at(c, t); }
            PUSH(c, c->globals, c->nglobals, cap_g) = c->nval; PUSH(c, c->globals_init, ng2, cap_gi) = opn(c, 2);
            Val v = { .k = VK_GLOBAL, .ty = t, .u = as, .constant = f & 1 }; v.ids = mem(c, 4); add_val(c, v);
        } else if (c->code == 8) {
            u32 t = (u32)opn(c, 0); const Ty *p = type_at(c, t); if (p->k == TY_PTR && p->n) { t = p->e[0]; p = type_at(c, t); } if (p->k != TY_FUNC) bail(c, "hàm sai kiểu");
            Func f = { .ty = t, .val = c->nval, .proto = opn(c, 2) != 0, .nargs = p->n - 1 }; PUSH(c, c->fn, c->nfn, c->fn_cap) = f; add_val(c, (Val){ .k = VK_FUNC, .ty = t, .u = c->nfn - 1 });
        }
    }
}
static u32 comps(C *c, u32 ty) { // số thành phần của một giá trị SSA: 1, hoặc số trường nếu là struct toàn vô hướng
    const Ty *t = type_at(c, ty); if (t->k == TY_VOID) return 0; if (t->k != TY_STRUCT) return 1;
    for (u32 k = 0; k < t->n; k++) { u32 kk = type_at(c, t->e[k])->k; if (kk != TY_INT && kk != TY_FP) return 1; }
    return t->n;
}
static Val *slot(C *c, Val v) { v.nc = comps(c, v.ty); v.ids = mem(c, v.nc * 8ul + 8); v.vars = v.ids + v.nc; return add_val(c, v); }
// Toán hạng: số tương đối với lệnh đang đọc; tham chiếu tới trước thì kèm kiểu.
static u32 rel(C *c, u32 id) { return c->relative ? c->cur - id : id; }
static u32 pop_vt(C *c, u32 *at, u32 *ty) { u32 id = rel(c, (u32)opn(c, (*at)++)), x = vidx(c, id); if (id < c->cur) *ty = c->val[x].ty; else { *ty = (u32)opn(c, (*at)++); type_at(c, *ty); } return x; }
static u32 pop_v(C *c, u32 *at) { return vidx(c, rel(c, (u32)opn(c, (*at)++))); }
static void read_function(C *c, u32 fi) {
    Func *f = &c->fn[fi]; if (f->parsed || f->proto || !f->at) return; f->parsed = true; c->at = f->at - 1; Blk b; enter(c, &b, 12);
    f->vbase = c->nval; c->cur_base = c->nval ? c->nval : 1; c->cur = c->nmod; const Ty ft = *type_at(c, f->ty); if (c->cur_base != c->nval) bail(c, "module rỗng");
    for (u32 k = 0; k < f->nargs; k++) { slot(c, (Val){ .k = VK_ARG, .ty = ft.e[k + 1], .u = k }); c->cur++; }
    f->ibase = c->nin; u32 bb = 0, sub; bool open = false;
    for (int ev; (ev = next(c, &b, &sub)) != EV_END;) {
        if (ev == EV_BLOCK) { if (sub == 11) { read_constants(c); c->cur = c->nmod + (c->nval - f->vbase); } else { Blk s; enter(c, &s, sub); skip(c, &s); } continue; }
        u32 at = 0, t = 0, t2, code = c->code; Inst i = { .op = (u16)code, .ty = ~0u, .bb = bb, .dx = -1 }; bool term = false;
        #define VALS(k) (i.v = mem(c, (k) * 4ul + 4))
        #define LITS(k) (i.l = mem(c, (k) * 4ul + 4))
        switch (code) {
        case 1: { u64 n = opn(c, 0); if (f->b || !n || n > 65536) bail(c, "số khối hỏng"); f->nb = (u32)n; f->b = mem(c, n * sizeof *f->b); continue; }
        case 2: VALS(2); i.v[0] = pop_vt(c, &at, &t); i.v[1] = pop_v(c, &at); i.nv = 2; i.sub = (u8)opn(c, at++); if (at < c->nop) i.flags = (u8)c->op[at]; i.ty = t; break;
        case 3: VALS(1); i.v[0] = pop_vt(c, &at, &t); i.nv = 1; i.ty = (u32)opn(c, at++); type_at(c, i.ty); i.sub = (u8)opn(c, at);
            if (type_at(c, i.ty)->k == TY_PTR) i.op = 48; // ép kiểu con trỏ: đi xuyên qua, op 48 là số riêng của tệp này
            break;
        case 43: at = 2; /* fall through */
        case 4: case 30: VALS(c->nop); while (at < c->nop) i.v[i.nv++] = pop_vt(c, &at, &t); if (!i.nv) bail(c, "GEP hỏng"); i.op = 43; i.ty = c->t_ptr; break;
        case 29: VALS(3); i.v[1] = pop_vt(c, &at, &t); i.v[2] = pop_v(c, &at); i.v[0] = pop_vt(c, &at, &t2); i.nv = 3; i.ty = t; break; // v: điều kiện, đúng, sai
        case 26: { VALS(1); LITS(c->nop); i.v[0] = pop_vt(c, &at, &t); i.nv = 1; while (at < c->nop) { const Ty *a = type_at(c, t); u32 x = (u32)c->op[at++]; i.l[i.nl++] = x; if (a->k == TY_STRUCT ? x >= a->n : a->k != TY_ARRAY || x >= a->a) bail(c, "extractvalue hỏng"); t = a->e[a->k == TY_STRUCT ? x : 0]; } i.ty = t; break; }
        case 9: case 28: VALS(2); i.v[0] = pop_vt(c, &at, &t); i.v[1] = pop_v(c, &at); i.nv = 2; i.sub = (u8)opn(c, at); i.op = 28; i.ty = c->t_i1; break;
        case 10: if (c->nop) { VALS(1); i.v[0] = pop_vt(c, &at, &t); i.nv = 1; } term = true; break;
        case 11: LITS(2); i.l[0] = (u32)opn(c, 0); i.nl = 1; if (c->nop > 1) { i.l[1] = (u32)opn(c, 1); i.nl = 2; at = 2; VALS(1); i.v[0] = pop_v(c, &at); i.nv = 1; } term = true; break;
        case 12: { at = 1; VALS(c->nop); LITS(c->nop); i.v[i.nv++] = pop_v(c, &at); i.l[i.nl++] = (u32)opn(c, at++); while (at + 1 < c->nop) { i.v[i.nv++] = vidx(c, (u32)c->op[at]); i.l[i.nl++] = (u32)c->op[at + 1]; at += 2; } term = true; break; }
        case 15: term = true; break;
        case 16: i.ty = (u32)opn(c, 0); type_at(c, i.ty); VALS(c->nop); LITS(c->nop); for (at = 1; at + 1 < c->nop; at += 2) { i.v[i.nv++] = vidx(c, c->relative ? c->cur - (u32)svbr(c->op[at]) : (u32)c->op[at]); i.l[i.nl++] = (u32)c->op[at + 1]; } break;
        case 19: { u32 a = (u32)opn(c, 0); const Ty *p = type_at(c, a); if (!(opn(c, 3) & 64)) { if (p->k != TY_PTR || !p->n) bail(c, "alloca hỏng"); a = p->e[0]; type_at(c, a); } LITS(1); i.l[0] = a; i.nl = 1; i.ty = c->t_ptr; break; }
        case 20: case 41: VALS(1); i.v[0] = pop_vt(c, &at, &t); i.nv = 1; { const Ty *p = type_at(c, t); if (c->nop == at + 3 + 2 * (code == 41)) i.ty = (u32)c->op[at]; else if (p->k == TY_PTR && p->n) i.ty = p->e[0]; else bail(c, "load hỏng"); } type_at(c, i.ty); i.op = 20; break;
        case 44: case 45: VALS(2); i.v[0] = pop_vt(c, &at, &t); i.v[1] = pop_vt(c, &at, &t2); i.nv = 2; i.op = 44; break;
        case 24: VALS(2); i.v[0] = pop_vt(c, &at, &t); i.v[1] = pop_v(c, &at); i.nv = 2; i.op = 44; break;
        case 38: { VALS(2); i.v[0] = pop_vt(c, &at, &t); i.v[1] = pop_v(c, &at); i.nv = 2; i.sub = (u8)opn(c, at); const Ty *p = type_at(c, t); if (p->k == TY_PTR && p->n) i.ty = p->e[0]; else if (i.v[1] < c->nval) i.ty = c->val[i.v[1]].ty; else bail(c, "atomicrmw hỏng"); type_at(c, i.ty); break; }
        case 37: case 46: { VALS(3); i.v[0] = pop_vt(c, &at, &t); if (code == 46) i.v[1] = pop_vt(c, &at, &t2); else { i.v[1] = pop_v(c, &at); t2 = i.v[1] < c->nval ? c->val[i.v[1]].ty : 0; } i.v[2] = pop_v(c, &at); i.nv = 3; i.op = 46;
            u32 *e = mem(c, 8); e[0] = t2; e[1] = c->t_i1; i.ty = add_type(c, (Ty){ .k = TY_STRUCT, .n = 2, .e = e }); break; }
        case 34: {
            u32 cc = (u32)opn(c, 1), fty = 0; at = 2; if (cc >> 15 & 1) fty = (u32)opn(c, at++); u32 callee = pop_vt(c, &at, &t); if (callee >= c->nval || c->val[callee].k != VK_FUNC) bail(c, "gọi hàm gián tiếp");
            (void)fty; const Ty *g = type_at(c, c->val[callee].ty); i.callee = (u32)c->val[callee].u; VALS(g->n);
            for (u32 k = 1; k < g->n; k++) i.v[i.nv++] = pop_v(c, &at);
            i.ty = g->e[0]; const char *nm = c->val[callee].name; if (nm && !strncmp(nm, "llvm.", 5)) { i.op = 0; i.nv = 0; if (type_at(c, i.ty)->k != TY_VOID) bail(c, "hàm %s chưa hỗ trợ", nm); }
            else if (c->fn[i.callee].proto) { const Val *v = i.nv && i.v[0] < c->nval ? &c->val[i.v[0]] : NULL; if (!nm || strncmp(nm, "dx.op.", 6) || !v || (v->k != VK_INT && v->k != VK_NULL)) bail(c, "gọi hàm lạ %s", nm ? nm : "?"); i.dx = v->k == VK_INT ? (int)v->u : 0; }
            break; }
        case 33: case 35: continue; // vị trí nguồn
        case 36: i.op = 36; break;
        default: bail(c, "lệnh LLVM %u chưa hỗ trợ", code);
        }
        if (bb >= f->nb) bail(c, "lệnh nằm ngoài khối");
        if (!open) { f->b[bb].first = c->nin; open = true; }
        if (i.ty != ~0u && type_at(c, i.ty)->k != TY_VOID) { i.val = c->nval; slot(c, (Val){ .k = VK_INST, .ty = i.ty, .u = c->nin, .bb = bb }); c->cur++; } else i.val = ~0u;
        PUSH(c, c->in, c->nin, c->in_cap) = i;
        if (term) { f->b[bb].end = c->nin; bb++; open = false; }
    }
    if (bb != f->nb) bail(c, "hàm thiếu khối");
    for (u32 k = f->ibase; k < c->nin; k++) { const Inst *i = &c->in[k]; // tham chiếu tới trước giờ mới kiểm được
        for (u32 j = 0; j < i->nv; j++) if (i->v[j] >= c->nval || (i->v[j] >= c->nmod && i->v[j] < f->vbase)) bail(c, "toán hạng ngoài bảng");
        if (i->op == 11 || i->op == 12 || i->op == 16) for (u32 j = 0; j < i->nl; j++) if (i->l[j] >= f->nb) bail(c, "khối ngoài bảng"); }
}

// ---- luồng điều khiển ----
static void build_cfg(C *c, Func *f) { // RPO, dominator, vòng lặp tự nhiên. f->reducible = false nếu có cạnh lùi không về khối trội
    Block *b = f->b; u32 n = f->nb, *stk = mem(c, n * 8ul + 8), *post = mem(c, n * 4ul + 4), sp = 0, np = 0; u8 *seen = mem(c, n); f->rpo = mem(c, n * 4ul + 4); f->reducible = true; f->lparent = mem(c, n * 4ul + 4);
    for (u32 k = 0; k < n; k++) { const Inst *t = &c->in[b[k].end - 1]; u32 cnt = t->op == 11 || t->op == 12 ? t->nl : 0; b[k].succ = mem(c, cnt * 4ul + 4);
        if (cnt < 24) { for (u32 j = 0; j < cnt; j++) { bool dup = false; for (u32 q = 0; q < b[k].nsucc; q++) dup |= b[k].succ[q] == t->l[j]; if (!dup) b[k].succ[b[k].nsucc++] = t->l[j]; } }
        else { u32 *mark = mem(c, n * 4ul); for (u32 j = 0; j < cnt; j++) if (!mark[t->l[j]]) { mark[t->l[j]] = 1; b[k].succ[b[k].nsucc++] = t->l[j]; } }
        b[k].rpo = b[k].loop = b[k].idom = f->lparent[k] = ~0u; b[k].kid = b[k].sib = ~0u; }
    stk[0] = 0; seen[0] = 1; sp = 1; u32 *it = stk + n;
    while (sp) { u32 x = stk[sp - 1]; if (it[sp - 1] < b[x].nsucc) { u32 y = b[x].succ[it[sp - 1]++]; if (!seen[y]) { seen[y] = 1; it[sp] = 0; stk[sp++] = y; } } else { post[np++] = x; sp--; } }
    f->nrpo = np; for (u32 k = 0; k < np; k++) { f->rpo[k] = post[np - 1 - k]; b[f->rpo[k]].rpo = k; }
    for (u32 k = 0; k < np; k++) { Block *x = &b[f->rpo[k]]; for (u32 j = 0; j < x->nsucc; j++) b[x->succ[j]].npred++; }
    for (u32 k = 0; k < np; k++) { Block *x = &b[f->rpo[k]]; x->pred = mem(c, x->npred * 4ul + 4); x->npred = 0; }
    for (u32 k = 0; k < np; k++) { Block *x = &b[f->rpo[k]]; for (u32 j = 0; j < x->nsucc; j++) { Block *y = &b[x->succ[j]]; y->pred[y->npred++] = f->rpo[k]; } }
    b[0].idom = 0; bool ch = true; for (int round = 0; ch; round++) { ch = false; if (round > 200) { f->reducible = false; break; }
        for (u32 k = 1; k < np; k++) { u32 x = f->rpo[k], d = ~0u; for (u32 j = 0; j < b[x].npred; j++) { u32 p = b[x].pred[j]; if (b[p].idom == ~0u) continue; if (d == ~0u) { d = p; continue; } while (p != d) { while (b[p].rpo > b[d].rpo) p = b[p].idom; while (b[d].rpo > b[p].rpo) d = b[d].idom; } } if (b[x].idom != d) { b[x].idom = d; ch = true; } } }
    for (u32 k = np; k-- > 1;) { u32 x = f->rpo[k], d = b[x].idom; b[x].sib = b[d].kid; b[d].kid = x; } // con của mỗi khối, theo thứ tự RPO
    u32 clock = 0; sp = 1; stk[0] = 0; it[0] = b[0].kid; b[0].tin = clock++;
    while (sp) { u32 y = it[sp - 1]; if (y != ~0u) { it[sp - 1] = b[y].sib; b[y].tin = clock++; it[sp] = b[y].kid; stk[sp++] = y; } else { b[stk[sp - 1]].tout = clock++; sp--; } }
    #define DOM(x, y) (b[x].tin <= b[y].tin && b[y].tout <= b[x].tout)
    if (!f->reducible) return;
    for (u32 k = np; k-- > 0;) { u32 h = f->rpo[k]; sp = 0; u32 fwd = 0; // vòng trong trước
        for (u32 j = 0; j < b[h].npred; j++) { u32 p = b[h].pred[j]; if (b[p].rpo < k) { fwd++; continue; } if (!DOM(h, p)) { f->reducible = false; return; } b[h].header = true; }
        b[h].merge = fwd > 1; if (!b[h].header) continue;
        b[h].loop = h; memset(seen, 0, n);
        for (u32 j = 0; j < b[h].npred; j++) { u32 p = b[h].pred[j]; if (b[p].rpo >= k && p != h && !seen[p]) { seen[p] = 1; stk[sp++] = p; } }
        while (sp) { u32 x = stk[--sp], from = x; if (b[x].loop == ~0u) b[x].loop = h; else { u32 l = b[x].loop; while (f->lparent[l] != ~0u) l = f->lparent[l]; if (l == h) continue; f->lparent[l] = h; from = l; }
            for (u32 j = 0; j < b[from].npred; j++) { u32 p = b[from].pred[j]; if (p == h || seen[p] || (from != x && b[p].rpo >= b[from].rpo && DOM(from, p))) continue; seen[p] = 1; if (sp >= n) { f->reducible = false; return; } stk[sp++] = p; } } }
}
static bool in_loop(const Func *f, u32 h, u32 x) { u32 l = f->b[x].loop; while (l != ~0u && l != h) l = f->lparent[l]; return l == h; }

// ---- mã dx.op: nhãn dùng khi báo lỗi và khi quét trước ----
static const Val *operand(C *c, const Inst *i, u32 k) { if (k >= i->nv) bail(c, "dx.op %d thiếu tham số", i->dx); return &c->val[i->v[k]]; }
static bool const_u(const Val *v, u64 *u) { if (v->k == VK_INT) { *u = v->u; return true; } if (v->k == VK_NULL || v->k == VK_UNDEF) { *u = 0; return true; } return false; }
static u32 arg_u(C *c, const Inst *i, u32 k) { u64 u; if (!const_u(operand(c, i, k), &u)) bail(c, "dx.op %d: tham số %u phải là hằng", i->dx, k); return (u32)u; }
static const Inst *def_of(C *c, u32 v) { return c->val[v].k == VK_INST ? &c->in[c->val[v].u] : NULL; }
static bool clear_inst(const Inst *i) { return i->op == 43 || i->op == 48 || i->dx == 57 || i->dx == 160 || (i->dx >= 216 && i->dx <= 218); } // con trỏ và handle không có số SPIR-V riêng: dựng lại ở mỗi nơi dùng

typedef struct { Res *r; u32 index; bool nonuni; } Handle; // index: giá trị DXIL, tính theo thanh ghi HLSL
static Res *res_find(C *c, u32 cls, u32 id) { for (u32 k = 0; k < c->nres; k++) if (c->res[k].r.cls == cls && c->res[k].id == id) return &c->res[k]; bail(c, "không có tài nguyên loại %u số %u", cls, id); }
static u32 class_of(C *c, u32 x) { static const u8 m[4] = { RES_SRV, RES_UAV, RES_CBV, RES_SAMPLER }; if (x > 3) bail(c, "loại tài nguyên lạ"); return m[x]; }
static const u8 dims[] = { 0, DIM_1D, DIM_2D, DIM_2DMS, DIM_3D, DIM_CUBE, DIM_1DA, DIM_2DA, DIM_2DMSA, DIM_CUBEA, DIM_TBUF, DIM_RAW, DIM_STRUCT, 0, 0, DIM_TBUF };
static u8 comp_kind(u32 t);
// ResourceDescriptorHeap / SamplerDescriptorHeap (6.6): không có khai báo, loại tài nguyên lấy từ annotateHandle. Gộp các lượt dùng cùng loại thành một tài nguyên giả với space = ~0, reg 0, count 0.
static Res *heap_res(C *c, bool sampler, const Val *prop) {
    u64 e[2] = { 0 }; if (!prop) bail(c, "ResourceDescriptorHeap thiếu annotateHandle"); if (prop->k == VK_AGG) { for (u32 k = 0; k < prop->n && k < 2; k++) if (prop->e[k] < c->nval) const_u(&c->val[prop->e[k]], &e[k]); } else if (prop->k == VK_DATA) { for (u32 k = 0; k < prop->n && k < 2; k++) e[k] = prop->d[k]; } else if (prop->k != VK_NULL) bail(c, "ResourceProperties phải là hằng");
    u32 a = (u32)e[0], b = (u32)e[1], kind = a & 255; Res r = { .id = ~0u, .sym = ~0u }; r.r.space = ~0u;
    if (sampler || kind == 14) { r.r.cls = RES_SAMPLER; r.r.compare = a >> 15 & 1; }
    else if (kind == 13) { if (b > 1u << 27) bail(c, "cbuffer quá lớn"); r.r.cls = RES_CBV; r.r.size = (b + 15) / 16; }
    else { if (kind >= sizeof dims || !dims[kind]) bail(c, "loại tài nguyên %u trong heap chưa hỗ trợ", kind); r.r.cls = a >> 12 & 1 ? RES_UAV : RES_SRV; r.r.dim = dims[kind]; r.coherent = a >> 14 & 1; if (kind == 12) r.r.size = b; else if (kind != 11) { r.r.comp = comp_kind(b & 255); r.big = (b & 255) == 6 || (b & 255) == 7 || ((b & 255) - 4 < 2 && (b >> 8 & 255) == 2); } if (kind == 12 && (b < 4 || b > 2048 || b & 3)) bail(c, "cỡ phần tử StructuredBuffer %u chưa hỗ trợ", b); }
    for (u32 k = 0; k < c->nres; k++) { Res *q = &c->res[k]; if (q->id == ~0u && q->r.cls == r.r.cls && q->r.dim == r.r.dim && q->r.comp == r.r.comp && q->big == r.big && q->r.size == r.r.size && q->r.compare == r.r.compare && q->coherent == r.coherent) return q; }
    if (c->nres > 4096) bail(c, "quá nhiều tài nguyên");
    PUSH(c, c->res, c->nres, c->res_cap) = r; return &c->res[c->nres - 1]; // chỉ thêm trong scan_uses, trước khi có ai giữ con trỏ Res
}
static Handle handle(C *c, u32 v) {
    const Val *prop = NULL;
    for (int d = 0; d < 16; d++) {
        const Inst *i = def_of(c, v); if (!i) break;
        if (i->dx == 216) { prop = operand(c, i, 2); v = i->v[1]; continue; }
        if (i->dx == 57) { u32 id = arg_u(c, i, 2); Res *r = res_find(c, class_of(c, arg_u(c, i, 1)), id); operand(c, i, 4); u64 nu; bool un = const_u(&c->val[i->v[4]], &nu) && nu; return (Handle){ r, i->v[3], un }; }
        if (i->dx == 217) {
            const Val *b = operand(c, i, 1); operand(c, i, 3); u64 e[4] = { 0 }; if (b->k == VK_AGG) { for (u32 k = 0; k < b->n && k < 4; k++) if (b->e[k] < c->nval) const_u(&c->val[b->e[k]], &e[k]); } else if (b->k == VK_DATA) { for (u32 k = 0; k < b->n && k < 4; k++) e[k] = b->d[k]; } else if (b->k != VK_NULL) bail(c, "ResBind phải là hằng");
            u32 cls = class_of(c, (u32)e[3]); u64 nu; bool un = const_u(&c->val[i->v[3]], &nu) && nu;
            for (u32 k = 0; k < c->nres; k++) { Res *r = &c->res[k]; if (r->r.cls == cls && r->r.space == (u32)e[2] && (u32)e[0] >= r->r.reg && (!r->r.count || (u32)e[0] - r->r.reg < r->r.count)) return (Handle){ r, i->v[2], un }; }
            bail(c, "createHandleFromBinding: không có tài nguyên ở space %u, register %u", (u32)e[2], (u32)e[0]);
        }
        if (i->dx == 160) { // thư viện: handle lấy từ biến toàn cục
            const Inst *l = def_of(c, i->nv > 1 ? i->v[1] : 0); if (!l || l->op != 20) break; u32 p = l->v[0], ix = ~0u; const Inst *g = def_of(c, p);
            if (g && g->op == 43) { p = g->v[0]; if (g->nv > 2) ix = g->v[2]; } else if (c->val[p].k == VK_GEP && c->val[p].n) { const Val *q = &c->val[p]; p = q->e[0]; if (q->n > 2) ix = q->e[2]; if (p >= c->nval) break; }
            for (u32 k = 0; k < c->nres; k++) if (c->res[k].sym == p) return (Handle){ &c->res[k], ix, false }; // ix ở đây đếm từ 0, xem res_ptr
            break;
        }
        if (i->dx == 218) { operand(c, i, 3); u64 sh = 0, nu = 0; const_u(&c->val[i->v[2]], &sh); bool un = const_u(&c->val[i->v[3]], &nu) && nu; return (Handle){ heap_res(c, sh & 1, prop), i->v[1], un }; }
        break;
    }
    bail(c, "handle không lần được về tài nguyên");
}
static u32 width(C *c, u32 ty);
static void scan_uses(C *c) { // cờ của từng tài nguyên phải biết trước khi hỏi locate
    for (u32 k = 0; k < c->nin; k++) {
        const Inst *i = &c->in[k]; if (i->dx < 0) continue;
        if ((i->dx >= 60 && i->dx <= 65) || i->dx == 73 || i->dx == 74 || i->dx == 81 || i->dx == 223 || i->dx == 224) { operand(c, i, 2); handle(c, i->v[2]); handle(c, i->v[1]); }
        bool rd_ = false, wr = false, at = false, cnt = false;
        switch (i->dx) { case 66: case 68: case 139: case 72: case 81: case 60: case 61: case 62: case 63: case 64: case 65: case 73: case 74: rd_ = true; break; case 67: case 69: case 140: case 225: wr = true; break; case 78: case 79: rd_ = wr = at = true; break; case 70: cnt = true; break; case 58: case 59: rd_ = true; break; default: continue; }
        operand(c, i, 1); Res *r = handle(c, i->v[1]).r; r->r.read |= rd_; r->r.written |= wr; r->atomic |= at; r->r.counter |= cnt; if (at && width(c, i->ty) == 64) r->big = true; // dxc ghi phần tử 64 bit của ảnh thành hai số 32 bit: chỉ phép nguyên tử mới lộ ra
    }
}

// ---- chữ ký và tài nguyên từ metadata ----
static int read_sig(C *c, const Md *l, Sig **out) {
    if (l->k != 3 || !l->n) return 0;
    if (l->n > 128) bail(c, "chữ ký quá dài");
    Sig *s = *out = mem(c, l->n * sizeof *s);
    for (u32 k = 0; k < l->n; k++) {
        const Md *e = md_kid(c, l, k), *nm = md_kid(c, e, 1), *ix = md_kid(c, e, 4); Sig *g = &s[k];
        g->id = (u32)md_num(c, e, 0, 0); snprintf(g->name, sizeof g->name, "%s", nm->k == 1 ? nm->s : ""); g->comp = (u8)md_num(c, e, 2, 9); g->kind = (u8)md_num(c, e, 3, 0); g->interp = (u8)md_num(c, e, 5, 0);
        u64 rows = md_num(c, e, 6, 1), cols = md_num(c, e, 7, 1); if (!rows || rows > 32 || !cols || cols > 4) bail(c, "phần tử chữ ký hỏng"); g->rows = (u8)rows; g->cols = (u8)cols; g->row = (i32)md_num(c, e, 8, 0); g->col = (u8)md_num(c, e, 9, 0); if (g->row < -1 || g->row > 63 || (u32)g->col + g->cols > 4) { if (g->row != -1) bail(c, "chỗ đặt chữ ký hỏng"); g->col = 0; }
        const Md *x = md_kid(c, e, 10); for (u32 j = 0; j + 1 < x->n && x->k == 3; j += 2) if (md_num(c, x, j, 99) == 0) g->stream = (u32)md_num(c, x, j + 1, 0) & 3;
        for (u32 j = 0; j < 32; j++) g->idx[j] = ix->k == 3 && j < ix->n ? (u32)md_num(c, ix, j, j) : j;
    }
    return (int)l->n;
}
static u8 comp_kind(u32 t); // DXIL ComponentType -> 0 float, 1 int, 2 uint
static u8 comp_kind(u32 t) { return t == 1 || t == 3 || t == 5 || t == 7 || t == 18 ? 2 : t == 2 || t == 4 || t == 6 || t == 17 ? 1 : 0; } // DXIL ComponentType -> 0 float, 1 int, 2 uint
static void list_sig(C *c, int which, ShElem *out, int max, int *n, int stage) {
    for (int k = 0; k < c->nsig[which]; k++) { const Sig *s = &c->sig[which][k];
        for (u32 r = 0; r < s->rows && *n < max; r++) { ShElem *e = &out[(*n)++]; snprintf(e->name, sizeof e->name, "%.31s", s->name); e->index = (u8)s->idx[r]; e->reg = (u8)(s->row < 0 ? 255 : s->row + (i32)r); e->mask = e->used = (u8)(((1u << s->cols) - 1) << s->col);
            static const u8 sv[33] = { [1] = 6, [2] = 8, [3] = 1, [4] = 4, [5] = 5, [6] = 2, [7] = 3, [10] = 7, [12] = 10, [13] = 9, [14] = 66, [16] = 64, [17] = 65, [18] = 68, [19] = 67, [20] = 69 }; e->sysval = s->kind < 33 ? sv[s->kind] : 0;
            if (s->kind == 25 || s->kind == 26) { u32 d = c->out->domain; e->sysval = (u8)(d == 3 ? 11 : d == 2 ? 13 : r ? 15 : 16) ; if (s->kind == 26) e->sysval++; } if (stage == SH_PS && which == 1 && s->kind == 16) e->reg = e->index;
            static const u8 ty[3] = { 3, 2, 1 }; e->type = ty[comp_kind(s->comp)]; } }
}
static void read_resources(C *c, const Md *l) {
    static const u8 order[4] = { RES_SRV, RES_UAV, RES_CBV, RES_SAMPLER };
    for (u32 q = 0; q < 4; q++) { const Md *g = md_kid(c, l, q); if (g->k != 3) continue;
        for (u32 k = 0; k < g->n; k++) {
            const Md *e = md_kid(c, g, k); if (e->k != 3) continue; Res r = { .id = (u32)md_num(c, e, 0, 0) }; const Md *sy = md_kid(c, e, 1); r.sym = sy->k == 2 ? sy->v : ~0u; r.r.cls = order[q];
            r.r.space = (u32)md_num(c, e, 3, 0); r.r.reg = (u32)md_num(c, e, 4, 0); r.r.count = (u32)md_num(c, e, 5, 1); if (r.r.count == ~0u) r.r.count = 0;
            if (q == 2) { u64 z = md_num(c, e, 6, 0); if (z > 1u << 27) bail(c, "cbuffer quá lớn"); r.r.size = (u32)(z + 15) / 16; }
            else if (q == 3) r.r.compare = md_num(c, e, 6, 0) == 1;
            else {
                u32 kind = (u32)md_num(c, e, 6, 0); if (kind >= sizeof dims || !dims[kind]) bail(c, kind == 16 ? "ray tracing chưa hỗ trợ" : "loại tài nguyên %u chưa hỗ trợ", kind); r.r.dim = dims[kind];
                const Md *x = md_kid(c, e, q ? 10 : 8); u32 et = 9; if (q) r.coherent = md_num(c, e, 7, 0) & 1;
                for (u32 j = 0; j + 1 < x->n && x->k == 3; j += 2) { u64 tag = md_num(c, x, j, 99); if (tag == 0) et = (u32)md_num(c, x, j + 1, 9); else if (tag == 1) r.r.size = (u32)md_num(c, x, j + 1, 4); }
                r.big = et == 6 || et == 7; r.r.comp = comp_kind(et); if (r.r.dim == DIM_STRUCT && (r.r.size < (c->native16 ? 2 : 4) || r.r.size > 2048 || r.r.size & (c->native16 ? 1 : 3))) bail(c, "cỡ phần tử StructuredBuffer %u chưa hỗ trợ", r.r.size);
            }
            if (c->nres > 4096) bail(c, "quá nhiều tài nguyên");
            PUSH(c, c->res, c->nres, c->res_cap) = r;
        } }
}

// ---- kiểu và giá trị ở phía SPIR-V ----
#define M (&c->m)
#define VAL(op, t, ...) SPV_VAL(M, op, t, __VA_ARGS__)
#define GLSL(fn, t, ...) SPV_GLSL(M, t, fn, __VA_ARGS__)
#define ST(...) SPV_OP(M, SPV_CODE, __VA_ARGS__)
#define UC(v) spv_u(M, (u32)(v))
static u32 f64t(C *c) { spv_cap(M, SpvCapabilityFloat64); return spv_float(M, 64); }
static u32 u64t(C *c) { spv_cap(M, SpvCapabilityInt64); return spv_int(M, 64, false); }
static u32 sty(C *c, u32 ty, int depth) {
    const Ty *t = type_at(c, ty); if (depth > 12) bail(c, "kiểu lồng quá sâu");
    switch (t->k) {
    case TY_FP: return t->a == 64 ? f64t(c) : t->a == 16 && c->native16 ? (spv_cap(M, SpvCapabilityFloat16), spv_float(M, 16)) : c->f32t;                               // half ở đây là min-precision: tính bằng 32 bit
    case TY_INT: return t->a == 1 ? c->boolt : t->a == 16 && c->native16 ? (spv_cap(M, SpvCapabilityInt16), spv_int(M, 16, false)) : t->a <= 32 ? c->u32t : u64t(c);
    case TY_ARRAY: if (!t->a || t->a == ~0u) bail(c, "mảng rỗng hoặc quá lớn"); return SPV_TYPE(M, SpvOpTypeArray, sty(c, t->e[0], depth + 1), UC(t->a));
    case TY_STRUCT: { u32 e[64]; if (!t->n || t->n > 64) bail(c, "struct chưa hỗ trợ"); for (u32 k = 0; k < t->n; k++) e[k] = sty(c, t->e[k], depth + 1); return spv_unique(M, SpvOpTypeStruct, false, (int)t->n, e); }
    default: bail(c, t->k == TY_VEC ? "vector LLVM chưa hỗ trợ" : "kiểu không dùng được làm giá trị");
    }
}
static bool is_int(C *c, u32 ty) { return type_at(c, ty)->k == TY_INT; }
static u32 width(C *c, u32 ty) { const Ty *t = type_at(c, ty); return t->k == TY_INT || t->k == TY_FP ? t->a : 0; }
static float half_to_float(u32 h) { u32 s = (h & 0x8000) << 16, e = h >> 10 & 31, m = h & 1023, b; float f; if (e == 31) b = s | 0x7f800000 | m << 13; else if (e) b = s | (e + 112) << 23 | m << 13; else { f = (float)m / 16777216.f; memcpy(&b, &f, 4); b |= s; } memcpy(&f, &b, 4); return f; }
static u32 const_num(C *c, u32 ty, u64 u) { // u: bit của số
    const Ty *t = type_at(c, ty);
    if (t->k == TY_INT && t->a == 1) return spv_unique(M, u & 1 ? SpvOpConstantTrue : SpvOpConstantFalse, true, 1, &c->boolt);
    if (t->a == 16 && c->native16) return spv_const(M, sty(c, ty, 0), (u32)u & 0xffff);
    if (t->k == TY_INT && t->a <= 32) return UC(u);
    if (t->k == TY_FP && t->a == 16) return spv_f(M, half_to_float((u32)u & 0xffff));
    if (t->k == TY_FP && t->a == 32) return spv_const(M, c->f32t, (u32)u);
    if (t->k != TY_INT && t->k != TY_FP) bail(c, "hằng sai kiểu");
    u32 st = sty(c, ty, 0); return spv_unique(M, SpvOpConstant, true, 3, (u32[]){ st, (u32)u, (u32)(u >> 32) });
}
static u32 const_any(C *c, u32 v, int depth) { // hằng có thể là mảng, struct
    if (v >= c->nval || depth > 12) bail(c, "hằng hỏng");
    const Val *x = &c->val[v]; const Ty *t = type_at(c, x->ty);
    if (x->k == VK_INT || x->k == VK_FP) return const_num(c, x->ty, x->u);
    u32 st = sty(c, x->ty, 0); if (x->k == VK_NULL || x->k == VK_UNDEF) return t->k == TY_INT || t->k == TY_FP ? const_num(c, x->ty, 0) : spv_unique(M, SpvOpConstantNull, true, 1, &st);
    if ((x->k != VK_AGG && x->k != VK_DATA) || x->n != (t->k == TY_ARRAY ? t->a : t->n) || (t->k != TY_ARRAY && t->k != TY_STRUCT)) bail(c, "hằng tập hợp chưa hỗ trợ");
    u32 *w = mem(c, x->n * 4ul + 8); w[0] = st; for (u32 k = 0; k < x->n; k++) w[k + 1] = x->k == VK_DATA ? const_num(c, t->e[0], x->d[k]) : const_any(c, x->e[k], depth + 1);
    if (x->n + 3 > 65535) bail(c, "hằng mảng quá lớn");
    return spv_unique(M, SpvOpConstantComposite, true, (int)x->n + 1, w);
}
static bool needs_var(C *c, u32 def, u32 use) { const Func *f = c->f; if (def == use) return false; if (c->dispatch) return true; u32 l = f->b[def].loop; return l != ~0u && !in_loop(f, l, use); }
static u32 valc(C *c, u32 v, u32 k) { // thành phần k của giá trị v, dùng trong khối đang ghi
    Val *x = &c->val[v]; const Ty *t = type_at(c, x->ty);
    switch (x->k) {
    case VK_INT: case VK_FP: return const_num(c, x->ty, x->u);
    case VK_NULL: case VK_UNDEF: case VK_AGG: case VK_DATA: if (t->k == TY_STRUCT) { if (k >= t->n) bail(c, "thành phần ngoài struct"); return x->k == VK_AGG && k < x->n ? const_any(c, x->e[k], 0) : const_num(c, t->e[k], x->k == VK_DATA && k < x->n ? x->d[k] : 0); } return const_any(c, v, 0);
    case VK_ARG: if (k < x->nc && x->ids[k]) return x->ids[k]; break;
    case VK_INST: if (k < x->nc) { u32 ty = t->k == TY_STRUCT ? t->e[k] : x->ty; if (x->vars[k] && needs_var(c, x->bb, c->bbnow)) return VAL(SpvOpLoad, sty(c, ty, 0), x->vars[k]); if (x->ids[k]) return x->ids[k]; } break;
    default: break;
    }
    bail(c, "giá trị %u chưa có khi dùng", v);
}
static u32 val(C *c, u32 v) { return valc(c, v, 0); }
static void defc(C *c, const Inst *i, u32 k, u32 id) { Val *x = &c->val[i->val]; if (k >= x->nc) bail(c, "kết quả sai số thành phần"); x->ids[k] = id; if (x->vars[k]) ST(SpvOpStore, x->vars[k], id); }
static void def(C *c, const Inst *i, u32 id) { if (i->val == ~0u) return; defc(c, i, 0, id); }
// Chuyển giữa kiểu 32 bit ở biên (chữ ký, texture, buffer) và kiểu DXIL, kể cả 16 bit gốc
static u32 to_ty(C *c, u32 id, u32 from, u32 ty) { u32 w = sty(c, ty, 0), a = width(c, ty); if (a == 64) bail(c, "thành phần 64 bit ở chỗ chưa hỗ trợ"); if (a != 16 || !c->native16) return from == w ? id : VAL(SpvOpBitcast, w, id); if (is_int(c, ty)) return VAL(SpvOpUConvert, w, from == c->f32t ? VAL(SpvOpBitcast, c->u32t, id) : from == c->i32t ? VAL(SpvOpBitcast, c->u32t, id) : id); return VAL(SpvOpFConvert, w, from == c->f32t ? id : VAL(SpvOpBitcast, c->f32t, id)); }
static u32 from_ty(C *c, u32 v, u32 to) { u32 ty = c->val[v].ty, id = val(c, v), w = sty(c, ty, 0), a = width(c, ty), m; if (a == 64) bail(c, "thành phần 64 bit ở chỗ chưa hỗ trợ"); if (a != 16 || !c->native16) return to == w ? id : VAL(SpvOpBitcast, to, id); m = is_int(c, ty) ? c->u32t : c->f32t; id = VAL(!is_int(c, ty) ? SpvOpFConvert : to == c->i32t ? SpvOpSConvert : SpvOpUConvert, m, id); return to == m ? id : VAL(SpvOpBitcast, to, id); }
static u32 half_of(C *c, u32 word, u32 bit2, u32 ty) { u32 x = VAL(SpvOpUConvert, spv_int(M, 16, false), VAL(SpvOpShiftRightLogical, c->u32t, word, VAL(SpvOpShiftLeftLogical, c->u32t, bit2, UC(3)))), w = sty(c, ty, 0); spv_cap(M, SpvCapabilityInt16); return is_int(c, ty) ? x : VAL(SpvOpBitcast, w, x); } // bit2: 0 hay 2, nửa nào của từ
static u32 label(C *c) { return spv_id(M); }
static void at_label(C *c, u32 l) { ST(SpvOpLabel, l); }
static void br(C *c, u32 l) { ST(SpvOpBranch, l); }
static u32 global(C *c, int sc, u32 type) { u32 v = spv_var(M, sc, type); PUSH(c, c->iface, c->niface, c->iface_cap) = v; return v; }
static u32 cast_to(C *c, u32 id, u32 from, u32 to) { return from == to ? id : VAL(SpvOpBitcast, to, id); }
static u32 vec_of(C *c, u32 t, int n, const u32 *e) { return n == 1 ? e[0] : spv_val(M, SpvOpCompositeConstruct, spv_vec(M, t, n), n, e); }
static u32 to_bool(C *c, u32 id) { return VAL(SpvOpINotEqual, c->boolt, id, UC(0)); }
static u32 add_u(C *c, u32 a, u32 b) { return a == UC(0) ? b : b == UC(0) ? a : VAL(SpvOpIAdd, c->u32t, a, b); }
static u32 idx_const(C *c, u32 v, u64 *k) { return const_u(&c->val[v], k); }
static u32 shr_u(C *c, u32 v, u32 s) { u64 k; return idx_const(c, v, &k) ? UC((u32)k >> s) : VAL(SpvOpShiftRightLogical, c->u32t, val(c, v), UC(s)); }

// ---- biến dựng sẵn, chữ ký ----
static u32 builtin(C *c, u32 b, u32 type, int sc) { // biến vào dựng sẵn không theo đỉnh; tạo một lần
    for (int k = 0; k < c->nbi; k++) if (c->bi[k][0] == (b | (u32)sc << 16)) return c->bi[k][1];
    u32 v = global(c, sc, type); SPV_DECO(M, v, SpvDecorationBuiltIn, b); if (c->stage == SH_PS && sc == SpvStorageClassInput && type != c->boolt && b != SpvBuiltInFragCoord && b != SpvBuiltInSampleMask) SPV_DECO(M, v, SpvDecorationFlat);
    if (c->nbi < 8) { c->bi[c->nbi][0] = b | (u32)sc << 16; c->bi[c->nbi++][1] = v; } return v;
}
static u32 bi_load(C *c, u32 b) { return VAL(SpvOpLoad, c->u32t, builtin(c, b, c->u32t, SpvStorageClassInput)); }
static u32 bi_comp(C *c, u32 b, u32 k) { if (k > 2) bail(c, "thành phần builtin ngoài biên"); u32 v = builtin(c, b, spv_vec(M, c->u32t, 3), SpvStorageClassInput); return VAL(SpvOpLoad, c->u32t, VAL(SpvOpAccessChain, spv_ptr(M, SpvStorageClassInput, c->u32t), v, UC(k))); }
enum { S_IN, S_OUT, S_PC };
static u32 per_vertex(C *c, int w) { // số đỉnh của mảng ngoài cùng, 0 nếu biến không theo đỉnh
    if (w == S_IN) return c->stage == SH_HS || c->stage == SH_DS ? (c->out->cp_in ? c->out->cp_in : 32) : c->stage == SH_GS ? c->out->gs_in : 0;
    return w == S_OUT && c->stage == SH_HS ? (c->out->cp_out ? c->out->cp_out : 1) : 0;
}
static u32 sig_type(C *c, const Sig *s) { int k = comp_kind(s->comp); return k == 0 ? c->f32t : k == 1 ? c->i32t : c->u32t; }
typedef struct { u32 stream; const char *name; u32 index; u8 start, count, slot; } SoDecl; // D3D11_SO_DECLARATION_ENTRY, D3D12_SO_DECLARATION_ENTRY (64 bit)
static void stream_out(C *c, const Sig *s, u32 row, u32 cols, u32 var) { // gắn chỗ ghi của transform feedback cho một biến ra
    const SoDecl *d = c->o->so_decl; if (!c->o->xfb || !d) return;
    u32 off[4] = { 0 }, stride[4], at = 0; const SoDecl *hit = NULL;
    for (u32 k = 0; k < c->o->so_count; k++) { u32 b = d[k].slot & 3; if (!hit && d[k].name && !strcasecmp(d[k].name, s->name) && d[k].index == s->idx[row] && d[k].stream == s->stream) { hit = &d[k]; at = off[b]; } off[b] += 4u * d[k].count; }
    if (!hit) return;
    if (hit->start || hit->count != cols) bail(c, "stream output chỉ lấy một phần của %s%u chưa hỗ trợ", s->name, s->idx[row]);
    for (u32 k = 0; k < 4; k++) stride[k] = c->o->so_stride[k] ? c->o->so_stride[k] : off[k];
    spv_cap(M, SpvCapabilityTransformFeedback); SPV_DECO(M, var, SpvDecorationXfbBuffer, hit->slot & 3); SPV_DECO(M, var, SpvDecorationXfbStride, stride[hit->slot & 3]); SPV_DECO(M, var, SpvDecorationOffset, at);
}
static u32 sig_ptr(C *c, int w, Sig *s, u32 row, u32 col, u32 vertex, u32 *type) { // con trỏ tới một thành phần; col, row là số thường
    bool out = w == S_OUT || (w == S_PC && c->stage == SH_HS); int sc = out ? SpvStorageClassOutput : SpvStorageClassInput; u32 n = per_vertex(c, w), bi = ~0u, elem = sig_type(c, s), t = elem, comps_ = 1, idx = col; u32 *var = &s->vars[row]; bool arr = false, noidx = false;
    bool raster_in = c->stage == SH_PS && !out;
    switch (s->plain ? 0 : s->kind) {
    case 3: bi = raster_in ? SpvBuiltInFragCoord : SpvBuiltInPosition; if (!out && c->stage == SH_VS) { bi = ~0u; break; } comps_ = 4; var = &s->vars[0]; break;
    case 6: case 7: { int cull = s->kind == 7, slot_ = (out ? 2 : 0) + cull; bi = cull ? SpvBuiltInCullDistance : SpvBuiltInClipDistance; spv_cap(M, cull ? SpvCapabilityCullDistance : SpvCapabilityClipDistance); var = &c->clipvar[slot_]; comps_ = c->clipn[slot_]; arr = true; idx = s->base + row * s->cols + col; if (idx >= comps_) bail(c, "clip distance ngoài biên"); break; }
    case 4: case 5: if (!out && c->stage == SH_VS) break; bi = s->kind == 4 ? SpvBuiltInLayer : SpvBuiltInViewportIndex; elem = t = c->i32t; noidx = true; if (c->stage == SH_GS) { if (s->kind == 5) spv_cap(M, SpvCapabilityMultiViewport); } else spv_cap(M, s->kind == 4 ? SpvCapabilityShaderLayer : SpvCapabilityShaderViewportIndex); break;
    case 10: if (!out && c->stage == SH_VS) break; bi = SpvBuiltInPrimitiveId; elem = t = c->i32t; noidx = true; if (raster_in) spv_cap(M, SpvCapabilityGeometry); break;
    case 12: if (raster_in) { bi = SpvBuiltInSampleId; elem = t = c->u32t; noidx = true; spv_cap(M, SpvCapabilitySampleRateShading); c->out->sample_rate = true; } break;
    case 14: bi = SpvBuiltInSampleMask; elem = c->u32t; arr = true; comps_ = 1; idx = 0; if (out) c->out->writes_coverage = true; break;
    case 17: case 18: case 19: if (out && c->stage == SH_PS) { bi = SpvBuiltInFragDepth; elem = t = c->f32t; noidx = true; c->out->writes_depth = true; } break;
    case 20: if (out && c->stage == SH_PS) { bi = SpvBuiltInFragStencilRefEXT; elem = t = c->i32t; noidx = true; } break;
    case 25: case 26: if (w == S_PC) { bi = s->kind == 25 ? SpvBuiltInTessLevelOuter : SpvBuiltInTessLevelInner; arr = true; comps_ = s->kind == 25 ? 4 : 2; idx = row; var = &s->vars[0]; elem = c->f32t; if (idx >= comps_) bail(c, "tess factor ngoài biên"); } break;
    case 11: case 9: case 21: case 22: case 23: case 24: case 28: case 29: case 30: if (s->kind == 28 && raster_in) { bool flat_ = s->interp == 4 || s->interp == 5 || s->interp == 7; bi = flat_ ? SpvBuiltInBaryCoordNoPerspKHR : SpvBuiltInBaryCoordKHR; comps_ = 3; spv_cap(M, SpvCapabilityFragmentBarycentricKHR); if (!*var) spv_ext(M, "SPV_KHR_fragment_shader_barycentric"); break; } if (s->kind != 11 && s->kind != 9) break; /* fall through */
    default: break;
    }
    if (bi == ~0u) comps_ = s->cols;
    if (!*var) {
        t = noidx ? elem : arr ? SPV_TYPE(M, SpvOpTypeArray, elem, UC(comps_)) : spv_vec(M, elem, (int)comps_); u32 vt = n && w != S_PC ? SPV_TYPE(M, SpvOpTypeArray, t, UC(n)) : t; *var = global(c, sc, vt);
        if (bi != ~0u) { SPV_DECO(M, *var, SpvDecorationBuiltIn, bi); if (w == S_PC) SPV_DECO(M, *var, SpvDecorationPatch); if (raster_in && noidx) SPV_DECO(M, *var, SpvDecorationFlat); }
        else {
            u32 loc = s->row < 0 ? 0 : (u32)s->row + row, comp = s->col; bool target = c->stage == SH_PS && out;
            if (target) { loc = s->idx[row]; comp = 0; if (c->o->spec[0] == 1 && loc == 1) { loc = 0; SPV_DECO(M, *var, SpvDecorationIndex, 1); } }
            if (w == S_PC) { SPV_DECO(M, *var, SpvDecorationPatch); loc = loc < 32 ? 31 - loc : loc; } // hằng patch và đầu ra theo đỉnh dùng chung dãy Location: cho đi từ hai đầu
            if (s->stream) { loc += 8 * s->stream; spv_cap(M, SpvCapabilityGeometryStreams); SPV_DECO(M, *var, SpvDecorationStream, s->stream); }
            SPV_DECO(M, *var, SpvDecorationLocation, loc); if (comp) SPV_DECO(M, *var, SpvDecorationComponent, comp);
            if (raster_in && s->row >= 0 && s->row + row < 32 && c->o->spec[4] >> ((u32)s->row + row) & 1) { spv_cap(M, SpvCapabilityMeshShadingEXT); if (!c->prim_ext) { c->prim_ext = true; spv_ext(M, "SPV_EXT_mesh_shader"); } spv_op(M, SPV_DECOS, SpvOpDecorate, 2, (u32[]){ *var, SpvDecorationPerPrimitiveEXT }); if (elem != c->f32t) SPV_DECO(M, *var, SpvDecorationFlat); } // mesh shader đưa mỗi hình một giá trị
            else if (raster_in) spv_interpolation(M, c->out, *var, elem == c->f32t ? s->interp : 1);
        }
        if (w == S_OUT && c->stage != SH_PS && c->stage != SH_HS && !arr && s->kind != 4 && s->kind != 5) stream_out(c, s, row, comps_, *var);
        char nm[64]; snprintf(nm, sizeof nm, "%s%u", s->name, s->idx[row]); spv_name(M, *var, nm);
    }
    *type = elem; u32 ix[3], k = 0; ix[k++] = *var; if (n && w != S_PC) ix[k++] = vertex; if (!noidx && comps_ > 1) { if (idx >= comps_) bail(c, "thành phần chữ ký ngoài biên"); ix[k++] = UC(idx); } else if (arr) ix[k++] = UC(idx);
    return k == 1 ? *var : spv_val(M, SpvOpAccessChain, spv_ptr(M, sc, elem), (int)k, ix);
}
static Sig *sig_find(C *c, int w, u32 id) { for (int k = 0; k < c->nsig[w]; k++) if (c->sig[w][k].id == id) return &c->sig[w][k]; bail(c, "không có phần tử chữ ký %u", id); }
static u32 attr_ptr(C *c, Sig *s, u32 row, u32 col, u32 vertex) { // thuộc tính theo từng đỉnh của tam giác trong pixel shader: biến vào là mảng 3 đỉnh
    if (row >= s->rows || col >= s->cols || c->stage != SH_PS || s->row < 0) bail(c, "GetAttributeAtVertex ngoài biên");
    u32 *v = &s->vars[row], et = sig_type(c, s), vt = spv_vec(M, et, s->cols); spv_cap(M, SpvCapabilityFragmentBarycentricKHR);
    if (!*v) { spv_ext(M, "SPV_KHR_fragment_shader_barycentric"); *v = global(c, SpvStorageClassInput, SPV_TYPE(M, SpvOpTypeArray, vt, UC(3))); SPV_DECO(M, *v, SpvDecorationLocation, (u32)s->row + row); if (s->col) SPV_DECO(M, *v, SpvDecorationComponent, s->col); spv_op(M, SPV_DECOS, SpvOpDecorate, 2, (u32[]){ *v, SpvDecorationPerVertexKHR }); }
    u32 a[3] = { *v, vertex, UC(col) }; return spv_val(M, SpvOpAccessChain, spv_ptr(M, SpvStorageClassInput, et), s->cols > 1 ? 3 : 2, a);
}
static u32 sig_read(C *c, int w, u32 id, u32 rowv, u32 col, u32 vertex, u32 rty) { // rowv: giá trị DXIL
    Sig *s = sig_find(c, w, id); u32 want = sty(c, rty, 0), et; if (col >= s->cols) bail(c, "cột chữ ký ngoài biên"); bool in = w == S_IN;
    if (in && c->stage == SH_VS && (s->kind == 1 || s->kind == 2 || s->kind == 31 || s->kind == 32)) {
        spv_cap(M, SpvCapabilityDrawParameters); bool v = s->kind == 1; u32 b = VAL(SpvOpLoad, c->i32t, builtin(c, s->kind == 1 || s->kind == 31 ? SpvBuiltInBaseVertex : SpvBuiltInBaseInstance, c->i32t, SpvStorageClassInput)); if (s->kind > 2) return cast_to(c, b, c->i32t, want);
        return cast_to(c, VAL(SpvOpISub, c->i32t, VAL(SpvOpLoad, c->i32t, builtin(c, v ? SpvBuiltInVertexIndex : SpvBuiltInInstanceIndex, c->i32t, SpvStorageClassInput)), b), c->i32t, want);
    }
    if (in && c->stage == SH_PS && s->kind == 13) return cast_to(c, VAL(SpvOpSelect, c->u32t, VAL(SpvOpLoad, c->boolt, builtin(c, SpvBuiltInFrontFacing, c->boolt, SpvStorageClassInput)), UC(~0u), UC(0)), c->u32t, want);
    u64 row = 0; bool fixed = idx_const(c, rowv, &row); if (fixed && row >= s->rows) bail(c, "hàng chữ ký ngoài biên"); u32 r = 0, dyn = fixed ? 0 : val(c, rowv);
    for (u32 k = fixed ? (u32)row : 0; k < (fixed ? (u32)row + 1 : s->rows); k++) {
        u32 p = in && s->at_vertex ? (et = sig_type(c, s), attr_ptr(c, s, k, col, UC(0))) : sig_ptr(c, w, s, k, col, vertex, &et), x = VAL(SpvOpLoad, et, p); if (s->kind == 3 && c->stage == SH_PS && col == 3) x = VAL(SpvOpFDiv, c->f32t, spv_f(M, 1), x); // Direct3D: w của SV_Position là w của clip, Vulkan đưa 1/w
        x = to_ty(c, x, et, rty); r = r ? VAL(SpvOpSelect, want, VAL(SpvOpIEqual, c->boolt, dyn, UC(k)), x, r) : x;
    }
    return r;
}
static void sig_write(C *c, int w, u32 id, u32 rowv, u32 col, u32 v) { // giá trị đổi về kiểu của biến
    Sig *s = sig_find(c, w, id); if (col >= s->cols) bail(c, "cột chữ ký ngoài biên"); u32 et; u64 row = 0; bool fixed = idx_const(c, rowv, &row); if (fixed && row >= s->rows) bail(c, "hàng chữ ký ngoài biên"); u32 dyn = fixed ? 0 : val(c, rowv);
    u32 vertex = c->stage == SH_HS && w == S_OUT ? bi_load(c, SpvBuiltInInvocationId) : 0;
    if ((s->kind == 25 || s->kind == 26) && fixed && (c->out->domain == 1 ? row > 1 : c->out->domain == 2 ? row > (s->kind == 25 ? 2u : 0u) : false)) return;
    if (w == S_OUT && !s->plain && (s->kind == 4 || s->kind == 5) && c->stage != SH_PS && s->row >= 0) { // tầng sau có thể là GS hay HS, nơi Layer và ViewportIndex chỉ là dữ liệu thường
        if (!s->twin) { s->twin = mem(c, sizeof *s); *s->twin = *s; s->twin->plain = true; memset(s->twin->vars, 0, sizeof s->vars); }
        u32 p = sig_ptr(c, w, s->twin, fixed ? (u32)row : 0, col, vertex, &et); ST(SpvOpStore, p, from_ty(c, v, et));
    }
    for (u32 k = fixed ? (u32)row : 0; k < (fixed ? (u32)row + 1 : s->rows); k++) { u32 p = sig_ptr(c, w, s, k, col, vertex, &et), y = from_ty(c, v, et); if (!fixed) y = VAL(SpvOpSelect, et, VAL(SpvOpIEqual, c->boolt, dyn, UC(k)), y, VAL(SpvOpLoad, et, p)); ST(SpvOpStore, p, y); }
}

// ---- tài nguyên ----
static u32 push_word(C *c, u32 w) { // w: số SPIR-V của chỉ số từ trong khối push constant; đọc quá cuối trả 0
    if (!c->push) { u32 n = c->o->push_size / 4; if (!n) bail(c, "thiếu push constant"); u32 a = spv_id(M), s = spv_id(M); SPV_OP(M, SPV_GLOBALS, SpvOpTypeArray, a, c->u32t, UC(n)); SPV_DECO(M, a, SpvDecorationArrayStride, 4); SPV_OP(M, SPV_GLOBALS, SpvOpTypeStruct, s, a); SPV_DECO(M, s, SpvDecorationBlock); SPV_DECO_M(M, s, 0, SpvDecorationOffset, 0); c->push = global(c, SpvStorageClassPushConstant, s); }
    return VAL(SpvOpLoad, c->u32t, VAL(SpvOpAccessChain, spv_ptr(M, SpvStorageClassPushConstant, c->u32t), c->push, UC(0), w));
}
static u32 push_safe(C *c, u32 w) { u32 n = c->o->push_size / 4; u32 ok = VAL(SpvOpULessThan, c->boolt, w, UC(n)); return VAL(SpvOpSelect, c->u32t, ok, push_word(c, VAL(SpvOpSelect, c->u32t, ok, w, UC(0))), UC(0)); }
static bool is_buf(const Res *r) { return r->r.cls == RES_CBV || ((r->r.cls == RES_SRV || r->r.cls == RES_UAV) && (r->r.dim == DIM_RAW || r->r.dim == DIM_STRUCT)); }
static bool cbv_ssbo(const Res *r) { return r->r.cls == RES_CBV && r->r.size > 4096; }
static u32 block_of(C *c, u32 elem, u32 stride, u32 count, bool ro) { // struct { elem a[count] }, count = 0: mảng chạy
    u32 a = spv_id(M), s = spv_id(M); if (count) SPV_OP(M, SPV_GLOBALS, SpvOpTypeArray, a, elem, UC(count)); else SPV_OP(M, SPV_GLOBALS, SpvOpTypeRuntimeArray, a, elem); SPV_DECO(M, a, SpvDecorationArrayStride, stride);
    SPV_OP(M, SPV_GLOBALS, SpvOpTypeStruct, s, a); SPV_DECO(M, s, SpvDecorationBlock); SPV_DECO_M(M, s, 0, SpvDecorationOffset, 0); if (ro) SPV_DECO_M(M, s, 0, SpvDecorationNonWritable); return s;
}
// Ảnh UAV 64 bit có phép nguyên tử (visibility buffer của Unreal 5): phải nhìn bằng định dạng R64, nằm ở mảng descriptor riêng. Không có phép nguyên tử thì nhìn như hai số 32 bit
static bool wide_image(const Res *r) { return r->big && r->atomic && r->r.cls == RES_UAV && r->r.dim >= DIM_1D; }
static u32 long_t(C *c, const Res *r) { spv_cap(M, SpvCapabilityInt64); return spv_int(M, 64, r->r.comp == 1); }
static u32 image_type(C *c, Res *r) {
    bool uav = r->r.cls == RES_UAV; u32 dim = SpvDim2D, arr = 0, ms = 0, t = r->r.comp == 0 ? c->f32t : r->r.comp == 1 ? c->i32t : c->u32t;
    switch (r->r.dim) { case DIM_TBUF: dim = SpvDimBuffer; spv_cap(M, uav ? SpvCapabilityImageBuffer : SpvCapabilitySampledBuffer); break; case DIM_1DA: arr = 1; /* fall through */ case DIM_1D: dim = SpvDim1D; spv_cap(M, uav ? SpvCapabilityImage1D : SpvCapabilitySampled1D); break;
    case DIM_2DA: arr = 1; break; case DIM_2DMSA: arr = 1; if (uav) spv_cap(M, SpvCapabilityImageMSArray); /* fall through */ case DIM_2DMS: ms = 1; if (uav) spv_cap(M, SpvCapabilityStorageImageMultisample); break; case DIM_3D: dim = SpvDim3D; break; case DIM_CUBEA: arr = 1; spv_cap(M, SpvCapabilitySampledCubeArray); /* fall through */ case DIM_CUBE: dim = SpvDimCube; break; default: break; }
    u32 fmt = SpvImageFormatUnknown; if (uav && r->atomic) { fmt = r->r.comp == 0 ? SpvImageFormatR32f : r->r.comp == 1 ? SpvImageFormatR32i : SpvImageFormatR32ui; }
    else if (uav) { if (r->r.read) spv_cap(M, SpvCapabilityStorageImageReadWithoutFormat); if (r->r.written) spv_cap(M, SpvCapabilityStorageImageWriteWithoutFormat); }
    if (wide_image(r)) { spv_ext(M, "SPV_EXT_shader_image_int64"); spv_cap(M, SpvCapabilityInt64ImageEXT); t = long_t(c, r); fmt = r->r.comp == 1 ? SpvImageFormatR64i : SpvImageFormatR64ui; }
    return SPV_TYPE(M, SpvOpTypeImage, t, dim, 0, arr, ms, uav ? 2 : 1, fmt);
}
static void locate(C *c, Res *r, const ShRes *q, ShLoc *l) { memset(l, 0, sizeof *l); if (!c->o->locate || !c->o->locate(c->o->who, c->stage, q, l)) bail(c, "không có chỗ gắn cho %s%u space %u", (const char *[]){ "b", "t", "u", "s" }[r->r.cls & 3], q->reg, q->space); }
static u32 res_var(C *c, Res *r, const ShLoc *l, u32 kind_sc, u32 elem) { // khai báo descriptor
    bool heap = l->offset & 0x80000000u; u32 t = elem;
    if (l->array || heap) { if (heap || !r->r.count) { spv_cap(M, SpvCapabilityRuntimeDescriptorArray); t = SPV_TYPE(M, SpvOpTypeRuntimeArray, elem); } else t = SPV_TYPE(M, SpvOpTypeArray, elem, UC(l->index + r->r.count)); }
    u32 v = global(c, (int)kind_sc, t); SPV_DECO(M, v, SpvDecorationDescriptorSet, l->set); SPV_DECO(M, v, SpvDecorationBinding, l->binding); return v;
}
typedef struct { u32 ptr, sc; bool nonuni; const Res *r; ShLoc l; u32 ix, off; } Ref; // ix: chỉ số trong mảng descriptor, 0 nếu không phải mảng; ptr: con trỏ tới descriptor (đã chọn phần tử). off: số từ cộng vào mọi vị trí, 0 nếu không có
static u32 mark_nu(C *c, u32 id) { // SPIR-V cấm ghi NonUniform hai lần cho cùng một số
    if (id >= c->nucap) { u32 cap = id * 2 + 256; u8 *t = mem(c, cap); if (c->nucap) memcpy(t, c->nudone, c->nucap); c->nudone = t; c->nucap = cap; }
    if (!c->nudone[id]) { c->nudone[id] = 1; SPV_DECO(M, id, SpvDecorationNonUniform); }
    return id;
}
static u32 index_caps(const Res *r, bool nu) {
    if (r->r.cls == RES_CBV && !cbv_ssbo(r)) return nu ? SpvCapabilityUniformBufferArrayNonUniformIndexing : SpvCapabilityUniformBufferArrayDynamicIndexing;
    if (is_buf(r)) return nu ? SpvCapabilityStorageBufferArrayNonUniformIndexing : SpvCapabilityStorageBufferArrayDynamicIndexing;
    if (r->r.dim == DIM_TBUF) return r->r.cls == RES_UAV ? (nu ? SpvCapabilityStorageTexelBufferArrayNonUniformIndexing : SpvCapabilityStorageTexelBufferArrayDynamicIndexing) : nu ? SpvCapabilityUniformTexelBufferArrayNonUniformIndexing : SpvCapabilityUniformTexelBufferArrayDynamicIndexing;
    return r->r.cls == RES_UAV ? (nu ? SpvCapabilityStorageImageArrayNonUniformIndexing : SpvCapabilityStorageImageArrayDynamicIndexing) : nu ? SpvCapabilitySampledImageArrayNonUniformIndexing : SpvCapabilitySampledImageArrayDynamicIndexing;
}
static u32 slot_word(C *c, Res *r, bool counter, bool fixed, u32 k, u32 hindex, bool lib) { // số 32 bit đi kèm ô descriptor, 0 nếu không có bảng
    if (!r->offst[counter]) {
        ShRes q = r->r; q.dim = DIM_NONE; q.counter = counter ? 3 : 2; ShLoc *l = &r->offloc[counter]; memset(l, 0, sizeof *l); r->offst[counter] = c->o->locate(c->o->who, c->stage, &q, l) ? 2 : 1;
        if (r->offst[counter] == 2 && l->how == LOC_SET) {
            if (l->array) bail(c, "bảng độ lệch phải là một buffer thường");
            for (u32 j = 0; j < c->noff; j++) if (c->offs[j][0] == l->set && c->offs[j][1] == l->binding) r->offvar[counter] = c->offs[j][2];
            if (!r->offvar[counter]) { u32 v = global(c, SpvStorageClassStorageBuffer, block_of(c, c->u32t, 4, 0, true)); SPV_DECO(M, v, SpvDecorationDescriptorSet, l->set); SPV_DECO(M, v, SpvDecorationBinding, l->binding); r->offvar[counter] = v; if (c->noff < 8) { c->offs[c->noff][0] = l->set; c->offs[c->noff][1] = l->binding; c->offs[c->noff++][2] = v; } }
        }
    }
    if (r->offst[counter] == 1) return 0;
    const ShLoc *l = &r->offloc[counter]; u32 v; if (l->how == LOC_PUSH) v = push_word(c, UC(l->offset / 4));
    else { u32 ix = fixed ? UC(l->index + k - r->r.reg) : add_u(c, val(c, hindex), UC(l->index - (lib ? 0 : r->r.reg))); if (l->offset & 0x80000000u) ix = add_u(c, ix, push_word(c, UC((l->offset & 0x7fffffffu) / 4))); v = VAL(SpvOpLoad, c->u32t, VAL(SpvOpAccessChain, spv_ptr(M, SpvStorageClassStorageBuffer, c->u32t), r->offvar[counter], UC(0), ix)); }
    return v;
}
static u32 off_words(C *c, Res *r, bool counter, bool fixed, u32 k, u32 hindex, bool lib) { // descriptor bị kéo xuống lề của driver: số từ phải cộng thêm
    if (!c->o->spec[2] || !c->o->locate || r->r.cls == RES_CBV || !(is_buf(r) || (r->r.dim == DIM_TBUF && r->r.cls != RES_SAMPLER && c->o->spec[2] & 2))) return 0; // bit 1: cả buffer có định dạng, bảng ghi số phần tử nhân 4
    const u32 v = slot_word(c, r, counter, fixed, k, hindex, lib); return v ? VAL(SpvOpShiftRightLogical, c->u32t, v, UC(2)) : 0;
}
static Ref ref_of(C *c, u32 hv, bool counter);
static Ref ref(C *c, u32 hv, bool counter) {
    Ref o = ref_of(c, hv, counter); if (!c->o->spec[2] || o.l.how != LOC_SET) return o;
    Handle h = handle(c, hv); u64 k = 0; Res *r = h.r; bool fixed = h.index == ~0u || idx_const(c, h.index, &k), lib = r->sym != ~0u && h.index != ~0u && c->in[c->val[hv].k == VK_INST ? c->val[hv].u : 0].dx == 160; if (h.index == ~0u) k = r->r.reg; else if (lib) k += r->r.reg;
    o.off = off_words(c, r, counter, fixed, (u32)k, h.index, lib); return o;
}
static Ref ref_of(C *c, u32 hv, bool counter) {
    Handle h = handle(c, hv); Res *r = h.r; u64 k = 0; bool fixed = h.index == ~0u || idx_const(c, h.index, &k), lib = r->sym != ~0u && h.index != ~0u && c->in[c->val[hv].k == VK_INST ? c->val[hv].u : 0].dx == 160; if (h.index == ~0u) k = r->r.reg; else if (lib) k += r->r.reg;
    u32 rel_ = (u32)k - r->r.reg; if (fixed && r->r.count && rel_ >= r->r.count) bail(c, "chỉ số tài nguyên ngoài dải khai báo");
    bool *done = counter ? &r->ctr_located : &r->located; ShLoc *l = counter ? &r->ctr : &r->loc; ShRes q = r->r; if (counter) { q.dim = DIM_NONE; q.counter = 1; }
    const bool wide = !counter && wide_image(r); if (wide) q.counter = 4;
    if (!*done) { locate(c, r, &q, l); *done = true; }
    Ref o = { .r = r, .l = *l, .nonuni = h.nonuni && !fixed };
    if (l->how != LOC_SET) o.nonuni = false;
    if (l->how != LOC_SET) { if (l->how == LOC_ADDR && !c->m.s[SPV_MODEL].n) { spv_cap(M, SpvCapabilityPhysicalStorageBufferAddresses); SPV_OP(M, SPV_MODEL, SpvOpMemoryModel, SpvAddressingModelPhysicalStorageBuffer64, SpvMemoryModelGLSL450); } return o; }
    u32 elem; bool buf = counter || is_buf(r); o.sc = !buf ? SpvStorageClassUniformConstant : !counter && r->r.cls == RES_CBV && !cbv_ssbo(r) ? SpvStorageClassUniform : SpvStorageClassStorageBuffer;
    if (counter) { if (!r->ctrvar) r->ctrvar = block_of(c, c->u32t, 4, 1, false); elem = r->ctrvar; }
    else { if (!r->elem) r->elem = r->r.cls == RES_SAMPLER ? spv_unique(M, SpvOpTypeSampler, false, 0, NULL) : r->r.cls == RES_CBV ? block_of(c, spv_vec(M, c->u32t, 4), 16, cbv_ssbo(r) ? 0 : r->r.size ? r->r.size : 1, cbv_ssbo(r)) : buf ? block_of(c, c->u32t, 4, 0, r->r.cls == RES_SRV) : image_type(c, r); elem = r->elem; }
    bool heap = l->offset & 0x80000000u, array = l->array || heap; u32 *var = counter ? &r->elemvar[15] : &r->var; ShLoc one = *l;
    if (!array && r->r.count != 1) { // mỗi thanh ghi một binding riêng: hỏi lại cho đúng thanh ghi
        if (!fixed) bail(c, "chỉ số tài nguyên động nhưng binding không phải mảng");
        q.reg = (u32)k; q.count = 1; o.nonuni = false; if (rel_) locate(c, r, &q, &one); u32 tmp = 0; var = !counter && rel_ < 15 ? (rel_ ? &r->elemvar[rel_] : &r->var) : (memset(&tmp, 0, 4), &tmp); u32 v = *var ? *var : res_var(c, r, &one, o.sc, elem); if (var != &tmp) *var = v; o.ptr = v; return o;
    }
    if (!*var) { *var = res_var(c, r, l, o.sc, elem); if (r->coherent && !counter) SPV_DECO(M, *var, SpvDecorationCoherent); char nm[24]; snprintf(nm, sizeof nm, "%c%u_%u%s", "btus"[r->r.cls & 3], r->r.reg, r->r.space, counter ? "_dem" : ""); spv_name(M, *var, nm); }
    if (!array) { o.ptr = *var; o.nonuni = false; return o; }
    u32 ix = fixed ? UC(l->index + rel_) : add_u(c, val(c, h.index), UC(l->index - (lib ? 0 : r->r.reg))); if (heap) ix = add_u(c, ix, push_word(c, UC((l->offset & 0x7fffffffu) / 4)));
    if (wide) { ix = slot_word(c, r, false, fixed, (u32)k, h.index, lib); if (!ix) bail(c, "ảnh 64 bit thiếu bảng chỉ số"); }
    if (!fixed || heap || wide) spv_cap(M, (int)index_caps(r, false));
    if (o.nonuni) { spv_cap(M, SpvCapabilityShaderNonUniform); spv_cap(M, (int)index_caps(r, true)); mark_nu(c, ix); }
    o.ix = ix; o.ptr = VAL(SpvOpAccessChain, spv_ptr(M, (int)o.sc, elem), *var, ix); if (o.nonuni) mark_nu(c, o.ptr); return o;
}
static u32 nu(C *c, const Ref *r, u32 id) { return r->nonuni ? mark_nu(c, id) : id; }
static u32 addr_ptr(C *c, const Ref *r, u32 elem, u32 stride) { // LOC_ADDR: con trỏ GPU 64 bit nằm trong push constant
    u32 b = block_of(c, elem, stride, 0, false), w = r->l.offset / 4, a = VAL(SpvOpCompositeConstruct, spv_vec(M, c->u32t, 2), push_word(c, UC(w)), push_word(c, UC(w + 1))); return VAL(SpvOpBitcast, spv_ptr(M, SpvStorageClassPhysicalStorageBuffer, b), a);
}
static u32 word_ptr(C *c, Ref *r, u32 w) { // con trỏ tới từ 32 bit thứ w của buffer thô. LOC_PUSH không có con trỏ
    if (r->off) w = add_u(c, w, r->off);
    if (r->l.how == LOC_ADDR) { if (!r->ptr) { u32 a = spv_id(M); (void)a; r->ptr = addr_ptr(c, r, c->u32t, 4); r->sc = SpvStorageClassPhysicalStorageBuffer; } }
    return nu(c, r, VAL(SpvOpAccessChain, spv_ptr(M, (int)r->sc, c->u32t), r->ptr, UC(0), w));
}
static u32 word_load(C *c, Ref *r, u32 w) {
    if (r->l.how == LOC_PUSH) return push_safe(c, add_u(c, w, UC(r->l.offset / 4)));
    u32 p = word_ptr(c, r, w); return nu(c, r, r->l.how == LOC_ADDR ? VAL(SpvOpLoad, c->u32t, p, SpvMemoryAccessAlignedMask, 4) : VAL(SpvOpLoad, c->u32t, p));
}
static void word_store(C *c, Ref *r, u32 w, u32 v) { if (r->l.how == LOC_PUSH) bail(c, "ghi vào push constant"); u32 p = word_ptr(c, r, w); if (r->l.how == LOC_ADDR) ST(SpvOpStore, p, v, SpvMemoryAccessAlignedMask, 4); else ST(SpvOpStore, p, v); }
static void row_load(C *c, Ref *r, u32 row, u32 o[4]) { // một hàng vec4 của cbuffer
    if (r->l.how == LOC_PUSH) { u32 b = add_u(c, VAL(SpvOpShiftLeftLogical, c->u32t, row, UC(2)), UC(r->l.offset / 4)); for (u32 k = 0; k < 4; k++) o[k] = push_safe(c, add_u(c, b, UC(k))); return; }
    u32 v4 = spv_vec(M, c->u32t, 4), v; if (r->l.how == LOC_ADDR) { r->ptr = addr_ptr(c, r, v4, 16); r->sc = SpvStorageClassPhysicalStorageBuffer; v = VAL(SpvOpLoad, v4, VAL(SpvOpAccessChain, spv_ptr(M, SpvStorageClassPhysicalStorageBuffer, v4), r->ptr, UC(0), row), SpvMemoryAccessAlignedMask, 16); }
    else v = nu(c, r, VAL(SpvOpLoad, v4, nu(c, r, VAL(SpvOpAccessChain, spv_ptr(M, (int)r->sc, v4), r->ptr, UC(0), row))));
    for (u32 k = 0; k < 4; k++) o[k] = VAL(SpvOpCompositeExtract, c->u32t, v, k);
}
static bool grads(C *c) { // đạo hàm và mức mip tự tính: pixel shader, và compute từ SM 6.6 khi GPU có (ShOpts.spec[5] = 1: đã bật VK_KHR_compute_shader_derivatives)
    if (c->stage == SH_PS) return true;
    const u32 *n = c->out->local; int how = n[0] & 1 ? 0 : !(n[1] & 1) ? 1 : !(n[0] & 3) && n[1] == 1 && n[2] == 1 ? 2 : 0; // cỡ nhóm khác hai dạng này thì HLSL không định nghĩa đạo hàm
    if (c->stage != SH_CS || !c->o->spec[5] || !how) return false;
    if (!c->cs_grad) { c->cs_grad = (u8)how; spv_ext(M, "SPV_KHR_compute_shader_derivatives"); spv_cap(M, how == 1 ? SpvCapabilityComputeDerivativeGroupQuadsKHR : SpvCapabilityComputeDerivativeGroupLinearKHR); }
    return true;
}
static u32 texel_at(C *c, const Ref *r, u32 ix) { return r->off && r->r->r.dim == DIM_TBUF ? VAL(SpvOpIAdd, c->u32t, SPV_GLSL(M, c->u32t, GLSLstd450UMin, ix, UC(0x3fffffff)), r->off) : ix; } // chặn trước khi cộng để chỉ số ngoài biên không quay vòng
static u32 img_load(C *c, Ref *r) { return nu(c, r, VAL(SpvOpLoad, r->r->elem, r->ptr)); }
static int space_dims(int d) { switch (d) { case DIM_1D: case DIM_1DA: case DIM_TBUF: return 1; case DIM_3D: case DIM_CUBE: case DIM_CUBEA: return 3; default: return 2; } }
static bool is_array(int d) { return d == DIM_1DA || d == DIM_2DA || d == DIM_2DMSA || d == DIM_CUBEA; }
static u32 img_scalar(C *c, const Res *r) { return r->r.comp == 0 ? c->f32t : r->r.comp == 1 ? c->i32t : c->u32t; }
static bool undef(C *c, u32 v) { return c->val[v].k == VK_UNDEF; }

static u32 payload_var(C *c, u32 ty);
// Con trỏ LLVM: alloca, groupshared, mảng hằng
typedef struct { u32 id, ty, sc; } Ptr;
static Ptr pointer(C *c, u32 v, int depth) {
    if (v >= c->nval || depth > 24) bail(c, "con trỏ hỏng");
    Val *x = &c->val[v]; const Inst *i = def_of(c, v); const u32 *e = NULL; u32 n = 0;
    if (x->k == VK_GLOBAL) {
        u32 sc = x->u == 3 ? SpvStorageClassWorkgroup : SpvStorageClassPrivate; if (x->u != 3 && x->u != 0) bail(c, "addrspace %u chưa hỗ trợ", (u32)x->u);
        if (!x->ids[0]) { u32 g = 0; while (g < c->nglobals && c->globals[g] != v) g++; u64 init = g < c->nglobals ? c->globals_init[g] : 0; u32 t = sty(c, x->ty, 0);
            if (sc == SpvStorageClassPrivate && init) { u32 k = const_any(c, (u32)(init - 1 < c->nmod ? init - 1 : ~0u), 0); u32 id = spv_id(M); SPV_OP(M, SPV_GLOBALS, SpvOpVariable, spv_ptr(M, (int)sc, t), id, sc, k); PUSH(c, c->iface, c->niface, c->iface_cap) = id; x->ids[0] = id; } else x->ids[0] = global(c, (int)sc, t); }
        return (Ptr){ x->ids[0], x->ty, sc };
    }
    if (i && i->op == 19) { if (!x->ids[0]) bail(c, "alloca chưa khai"); return (Ptr){ x->ids[0], i->l[0], SpvStorageClassFunction }; }
    if (i && i->op == 48) return pointer(c, i->v[0], depth + 1);
    if (i && i->dx == 170) { const Ty *t = type_at(c, i->ty); if (t->k != TY_PTR || !t->n || c->stage != SH_MS) bail(c, "payload hỏng"); return (Ptr){ payload_var(c, t->e[0]), t->e[0], SpvStorageClassTaskPayloadWorkgroupEXT }; }
    const bool turned = i && i->op == 3 && i->sub == 11;
    if (turned || (x->k == VK_GEP && x->u)) { // nhìn ô nhớ bằng kiểu khác: chỉ nhận về số đơn, nằm ở phần tử đầu
        Ptr q = pointer(c, turned ? i->v[0] : x->e[0], depth + 1); const Ty *want = type_at(c, turned ? i->ty : x->ty); u32 w[16], m = 0; w[m++] = q.id;
        if (want->k != TY_PTR || !want->n || !width(c, want->e[0])) bail(c, "ép kiểu con trỏ chưa hỗ trợ");
        for (const Ty *t; t = type_at(c, q.ty), t->k == TY_ARRAY || t->k == TY_STRUCT;) { if (!t->n && t->k == TY_STRUCT) bail(c, "struct rỗng"); if (m > 15) bail(c, "GEP quá sâu"); q.ty = t->e[0]; w[m++] = UC(0); }
        if (width(c, q.ty) != width(c, want->e[0])) bail(c, "ép con trỏ %u sang %u bit chưa hỗ trợ", width(c, q.ty), width(c, want->e[0]));
        if (m > 1) q.id = spv_val(M, SpvOpAccessChain, spv_ptr(M, (int)q.sc, sty(c, q.ty, 0)), (int)m, w);
        return q;
    }
    if (i && i->op == 43) { e = i->v; n = i->nv; } else if (x->k == VK_GEP) { e = x->e; n = x->n; } else bail(c, "con trỏ dạng này chưa hỗ trợ");
    Ptr p = pointer(c, e[0], depth + 1); if (n < 2) return p; u64 k0; if (e[1] >= c->nval || !const_u(&c->val[e[1]], &k0) || k0) bail(c, "GEP: chỉ số đầu phải là 0"); if (n == 2) return p; if (n > 16) bail(c, "GEP quá sâu");
    u32 w[16], m = 0; w[m++] = p.id;
    for (u32 k = 2; k < n; k++) { const Ty *t = type_at(c, p.ty); u64 u; if (e[k] >= c->nval) bail(c, "GEP hỏng"); bool fixed = const_u(&c->val[e[k]], &u); if (t->k == TY_STRUCT) { if (!fixed || u >= t->n) bail(c, "GEP vào struct hỏng"); p.ty = t->e[u]; w[m++] = UC(u); } else if (t->k == TY_ARRAY) { if (fixed && u >= t->a) u = 0; p.ty = t->e[0]; w[m++] = fixed ? UC(u) : val(c, e[k]); } else bail(c, "GEP vào kiểu vô hướng"); }
    p.id = spv_val(M, SpvOpAccessChain, spv_ptr(M, (int)p.sc, sty(c, p.ty, 0)), (int)m, w); return p;
}

// ---- lệnh dx.op ----
static u32 ety(C *c, const Inst *i, u32 k) { const Ty *t = type_at(c, i->ty); if (t->k != TY_STRUCT) return i->ty; if (k >= t->n) bail(c, "kết quả thiếu thành phần"); return t->e[k]; }
static bool wants(C *c, const Inst *i, u32 k) { return i->val != ~0u && k < 32 && (c->val[i->val].phi >> k & 1); } // phi của giá trị struct mượn làm mặt nạ thành phần có người dùng
static void ret_vec(C *c, const Inst *i, u32 v, u32 from, int n) { for (int k = 0; k < 4; k++) if (wants(c, i, (u32)k)) defc(c, i, (u32)k, to_ty(c, n == 1 ? v : VAL(SpvOpCompositeExtract, from, v, (u32)k), from, ety(c, i, (u32)k))); if (wants(c, i, 4)) defc(c, i, 4, UC(1)); }
static u32 texel(C *c, const Inst *i, u32 first, u32 t) { u32 e[4]; for (u32 k = 0; k < 4; k++) { operand(c, i, first + k); e[k] = undef(c, i->v[first + k]) ? cast_to(c, UC(0), c->u32t, t) : from_ty(c, i->v[first + k], t); } return vec_of(c, t, 4, e); }
static u32 icoord(C *c, const Inst *i, u32 first, int n, int off) { // toạ độ nguyên, cộng độ lệch nếu có
    u32 e[4]; for (int k = 0; k < n; k++) { operand(c, i, first + (u32)k); e[k] = val(c, i->v[first + (u32)k]); if (off && k < off) { operand(c, i, first + 3 + (u32)k); e[k] = add_u(c, e[k], val(c, i->v[first + 3 + (u32)k])); } } return vec_of(c, c->u32t, n, e);
}
static u32 raw_word(C *c, const Res *r, u32 a, u32 b) { // chỉ số từ 32 bit của (a, b): (byte) với RAW, (phần tử, byte trong phần tử) với STRUCT
    if (r->r.dim == DIM_RAW) return undef(c, b) ? shr_u(c, a, 2) : add_u(c, shr_u(c, a, 2), shr_u(c, b, 2));
    if (r->r.size & 3) return VAL(SpvOpShiftRightLogical, c->u32t, add_u(c, VAL(SpvOpIMul, c->u32t, val(c, a), UC(r->r.size)), undef(c, b) ? UC(0) : val(c, b)), UC(2));
    u64 k; u32 s = r->r.size / 4, x = idx_const(c, a, &k) ? UC((u32)k * s) : s == 1 ? val(c, a) : VAL(SpvOpIMul, c->u32t, val(c, a), UC(s)); return undef(c, b) ? x : add_u(c, x, shr_u(c, b, 2));
}
static u32 raw_byte(C *c, const Res *r, u32 a, u32 b) { u32 x = val(c, a); if (r->r.dim == DIM_STRUCT) x = VAL(SpvOpIMul, c->u32t, x, UC(r->r.size)); return undef(c, b) ? x : add_u(c, x, val(c, b)); }
static void op_buffer_load(C *c, const Inst *i) {
    operand(c, i, 3); Ref r = ref(c, i->v[1], false);
    if (r.r->r.cls != RES_SRV && r.r->r.cls != RES_UAV) bail(c, "bufferLoad trên loại lạ");
    if (!is_buf(r.r)) { if (r.r->r.dim != DIM_TBUF) bail(c, "bufferLoad trên texture"); u32 t = img_scalar(c, r.r), im = img_load(c, &r); ret_vec(c, i, nu(c, &r, VAL(r.r->r.cls == RES_UAV ? SpvOpImageRead : SpvOpImageFetch, spv_vec(M, t, 4), im, texel_at(c, &r, val(c, i->v[2])))), t, 4); return; }
    if (c->native16 && width(c, ety(c, i, 0)) == 16) {
        u32 b = raw_byte(c, r.r, i->v[2], i->v[3]); for (u32 k = 0; k < 4; k++) if (wants(c, i, k)) { u32 at = add_u(c, b, UC(2 * k)); defc(c, i, k, half_of(c, word_load(c, &r, VAL(SpvOpShiftRightLogical, c->u32t, at, UC(2))), VAL(SpvOpBitwiseAnd, c->u32t, at, UC(2)), ety(c, i, k))); }
        if (wants(c, i, 4)) defc(c, i, 4, UC(1));
        return;
    }
    u32 w = raw_word(c, r.r, i->v[2], i->v[3]);
    for (u32 k = 0; k < 4; k++) if (wants(c, i, k)) { u32 et = ety(c, i, k), st = sty(c, et, 0); if (width(c, et) == 64) { u32 lo = word_load(c, &r, add_u(c, w, UC(2 * k))), hi = word_load(c, &r, add_u(c, w, UC(2 * k + 1))); defc(c, i, k, VAL(SpvOpBitcast, st, VAL(SpvOpCompositeConstruct, spv_vec(M, c->u32t, 2), lo, hi))); }
        else defc(c, i, k, cast_to(c, word_load(c, &r, add_u(c, w, UC(k))), c->u32t, st)); }
    if (wants(c, i, 4)) defc(c, i, 4, UC(1));
}
static void op_buffer_store(C *c, const Inst *i) {
    u32 mask = arg_u(c, i, 8); Ref r = ref(c, i->v[1], false); if (r.r->r.cls != RES_UAV) bail(c, "ghi vào tài nguyên chỉ đọc");
    if (!is_buf(r.r)) { if (r.r->r.dim != DIM_TBUF) bail(c, "bufferStore trên texture"); u32 im = img_load(c, &r); ST(SpvOpImageWrite, im, texel_at(c, &r, val(c, i->v[2])), texel(c, i, 4, img_scalar(c, r.r))); return; }
    if (c->native16 && width(c, c->val[i->v[4]].ty) == 16) { // thay đúng 16 bit của từ, luồng khác có thể đang ghi nửa kia
        u32 b = raw_byte(c, r.r, i->v[2], i->v[3]), sc = UC(SpvScopeDevice), z = UC(0); if (r.l.how == LOC_PUSH) bail(c, "ghi vào push constant");
        for (u32 k = 0; k < 4; k++) if (mask >> k & 1) { u32 v = i->v[4 + k], x = val(c, v), at = add_u(c, b, UC(2 * k)), sh = VAL(SpvOpShiftLeftLogical, c->u32t, VAL(SpvOpBitwiseAnd, c->u32t, at, UC(2)), UC(3)), p = word_ptr(c, &r, VAL(SpvOpShiftRightLogical, c->u32t, at, UC(2)));
            if (!is_int(c, c->val[v].ty)) { spv_cap(M, SpvCapabilityInt16); x = VAL(SpvOpBitcast, spv_int(M, 16, false), x); }
            x = VAL(SpvOpShiftLeftLogical, c->u32t, VAL(SpvOpUConvert, c->u32t, x), sh); VAL(SpvOpAtomicAnd, c->u32t, p, sc, z, VAL(SpvOpNot, c->u32t, VAL(SpvOpShiftLeftLogical, c->u32t, UC(0xffff), sh))); VAL(SpvOpAtomicOr, c->u32t, p, sc, z, x); }
        return;
    }
    u32 w = raw_word(c, r.r, i->v[2], i->v[3]);
    for (u32 k = 0; k < 4; k++) if (mask >> k & 1) { u32 v = i->v[4 + k], t = c->val[v].ty, x = val(c, v); if (width(c, t) == 64) { u32 p = VAL(SpvOpBitcast, spv_vec(M, c->u32t, 2), x); for (u32 j = 0; j < 2; j++) word_store(c, &r, add_u(c, w, UC(2 * k + j)), VAL(SpvOpCompositeExtract, c->u32t, p, j)); } else word_store(c, &r, add_u(c, w, UC(k)), cast_to(c, x, sty(c, t, 0), c->u32t)); }
}
static void op_cbuffer(C *c, const Inst *i) {
    operand(c, i, 2); Ref r = ref(c, i->v[1], false); if (r.r->r.cls != RES_CBV) bail(c, "cbufferLoad trên loại lạ"); u32 row[4];
    if (i->dx == 58) { u32 st = sty(c, i->ty, 0);  row_load(c, &r, shr_u(c, i->v[2], 4), row); u32 k = VAL(SpvOpBitwiseAnd, c->u32t, shr_u(c, i->v[2], 2), UC(3)); u32 rv = vec_of(c, c->u32t, 4, row), x = VAL(SpvOpVectorExtractDynamic, c->u32t, rv, k), w = width(c, i->ty);
        if (w == 64) x = VAL(SpvOpBitcast, st, VAL(SpvOpCompositeConstruct, spv_vec(M, c->u32t, 2), x, VAL(SpvOpVectorExtractDynamic, c->u32t, rv, VAL(SpvOpBitwiseOr, c->u32t, k, UC(1)))));
        else if (w == 16 && c->native16) x = half_of(c, x, VAL(SpvOpBitwiseAnd, c->u32t, val(c, i->v[2]), UC(2)), i->ty);
        else x = cast_to(c, x, c->u32t, st);
        def(c, i, x); return; }
    row_load(c, &r, val(c, i->v[2]), row); u32 nc = c->val[i->val == ~0u ? 0 : i->val].nc; if (i->val == ~0u) return; if (nc > 4) { if (nc != 8 || !c->native16) bail(c, "cbuffer dạng này chưa hỗ trợ"); for (u32 k = 0; k < 8; k++) if (wants(c, i, k)) defc(c, i, k, half_of(c, row[k / 2], UC((k & 1) * 2), ety(c, i, k))); return; }
    for (u32 k = 0; k < nc; k++) if (wants(c, i, k)) { u32 et = ety(c, i, k), st = sty(c, et, 0); if (width(c, et) == 64) { if (k > 1) bail(c, "cbuffer 64 bit hỏng"); defc(c, i, k, VAL(SpvOpBitcast, st, VAL(SpvOpCompositeConstruct, spv_vec(M, c->u32t, 2), row[2 * k], row[2 * k + 1]))); } else defc(c, i, k, to_ty(c, row[k], c->u32t, et)); }
}
static u32 fvec(C *c, const Inst *i, u32 first, int n) { u32 e[4], t = sty(c, operand(c, i, first)->ty, 0); for (int k = 0; k < n; k++) { operand(c, i, first + (u32)k); e[k] = val(c, i->v[first + (u32)k]); } return vec_of(c, t, n, e); }
static u32 offsets(C *c, const Inst *i, u32 first, int n, bool *fixed) { // 0: không có độ lệch
    u32 e[3]; bool any = false; *fixed = true; for (int k = 0; k < n; k++) { operand(c, i, first + (u32)k); u64 u; if (const_u(&c->val[i->v[first + (u32)k]], &u)) any |= u != 0; else { any = true; *fixed = false; } } if (!any) return 0;
    if (*fixed) { u32 w[4] = { spv_vec(M, c->i32t, n) }; for (int k = 0; k < n; k++) { u64 u = 0; const_u(&c->val[i->v[first + (u32)k]], &u); w[k + 1] = spv_i(M, (i32)u); } return n == 1 ? w[1] : spv_unique(M, SpvOpConstantComposite, true, n + 1, w); }
    for (int k = 0; k < n; k++) e[k] = VAL(SpvOpBitcast, c->i32t, val(c, i->v[first + (u32)k]));
    return vec_of(c, c->i32t, n, e);
}
static u32 shifted(C *c, u32 im, u32 co, int nc, int sd, u32 off, u32 level) { // độ lệch texel không phải hằng (6.7): Vulkan không nhận, nên cộng thẳng vào toạ độ theo cỡ của mức sẽ đọc
    spv_cap(M, SpvCapabilityImageQuery); u32 f = c->f32t, top = VAL(SpvOpConvertUToF, f, VAL(SpvOpISub, c->u32t, VAL(SpvOpImageQueryLevels, c->u32t, im), UC(1))), l = VAL(SpvOpConvertFToU, c->u32t, GLSL(GLSLstd450RoundEven, f, GLSL(GLSLstd450NClamp, f, level, spv_f(M, 0), top)));
    u32 sz = VAL(SpvOpConvertUToF, spv_vec(M, f, nc), VAL(SpvOpImageQuerySizeLod, spv_vec(M, c->u32t, nc), im, l)), of = VAL(SpvOpConvertSToF, spv_vec(M, f, sd), off), e[4];
#define PART(v, n, k) ((n) == 1 ? (v) : VAL(SpvOpCompositeExtract, f, v, (u32)(k)))
    for (int k = 0; k < nc; k++) { e[k] = PART(co, nc, k); if (k < sd) e[k] = VAL(SpvOpFAdd, f, e[k], VAL(SpvOpFDiv, f, PART(of, sd, k), PART(sz, nc, k))); }
    return vec_of(c, f, (u32)nc, e);
}
static u32 first_of(C *c, u32 v, int n, int k) { u32 e[4]; if (n == k) return v; for (int j = 0; j < k; j++) e[j] = VAL(SpvOpCompositeExtract, c->f32t, v, (u32)j); return vec_of(c, c->f32t, (u32)k, e); }
static u32 grad_level(C *c, u32 im, int nc, int sd, u32 dx, u32 dy) { // mức theo hai đạo hàm, như phần cứng tính khi không lọc dị hướng
    spv_cap(M, SpvCapabilityImageQuery); u32 f = c->f32t, vt = spv_vec(M, f, sd), sz = first_of(c, VAL(SpvOpConvertUToF, spv_vec(M, f, nc), VAL(SpvOpImageQuerySizeLod, spv_vec(M, c->u32t, nc), im, UC(0))), nc, sd), a = GLSL(GLSLstd450Length, f, VAL(SpvOpFMul, vt, dx, sz)), b = GLSL(GLSLstd450Length, f, VAL(SpvOpFMul, vt, dy, sz));
    return GLSL(GLSLstd450Log2, f, GLSL(GLSLstd450FMax, f, GLSL(GLSLstd450FMax, f, a, b), spv_f(M, 1e-10f)));
}
static void op_sample(C *c, const Inst *i) {
    operand(c, i, 6); Ref t = ref(c, i->v[1], false), s = ref(c, i->v[2], false); const Res *r = t.r; int dim = r->r.dim, sd = space_dims(dim), nc = sd + is_array(dim); if (r->r.cls != RES_SRV || is_buf(r) || dim == DIM_TBUF || dim == DIM_2DMS || dim == DIM_2DMSA || s.r->r.cls != RES_SAMPLER) bail(c, "lấy mẫu trên tài nguyên không hợp");
    u32 st = img_scalar(c, r), v4 = spv_vec(M, st, 4), co = fvec(c, i, 3, nc), im = img_load(c, &t), sm = img_load(c, &s), si = VAL(SpvOpSampledImage, SPV_TYPE(M, SpvOpTypeSampledImage, r->elem), im, sm); if (t.nonuni || s.nonuni) mark_nu(c, si);
    bool gather = i->dx == 73 || i->dx == 74 || i->dx == 223, ps = !gather && grads(c), fixed = true; bool cube = dim == DIM_CUBE || dim == DIM_CUBEA; u32 off = cube ? 0 : offsets(c, i, 7, gather ? 2 : sd, &fixed);
    u32 move = 0; if (off && !fixed) { if (gather) spv_cap(M, SpvCapabilityImageGatherExtended); else { move = off; off = 0; } }
    u32 a[16], n = 0, mask = 0, x[8], nx = 0; a[n++] = si; a[n++] = co; int op; bool dref = false; u64 z;
    if (gather) { if (i->dx == 74) { a[n++] = (operand(c, i, 10), val(c, i->v[10])); op = SpvOpImageDrefGather; } else { a[n++] = UC(i->dx == 73 ? arg_u(c, i, 9) & 3 : 0); op = SpvOpImageGather; } }
    else {
        u32 clamp = 0;
        switch (i->dx) {
        case 60: if (ps) { op = SpvOpImageSampleImplicitLod; clamp = 10; } else { op = SpvOpImageSampleExplicitLod; mask |= 2; x[nx++] = spv_f(M, 0); } break;
        case 61: if (ps) { op = SpvOpImageSampleImplicitLod; clamp = 11; mask |= 1; x[nx++] = (operand(c, i, 10), val(c, i->v[10])); } else { op = SpvOpImageSampleExplicitLod; mask |= 2; x[nx++] = (operand(c, i, 10), val(c, i->v[10])); } break;
        case 62: op = SpvOpImageSampleExplicitLod; mask |= 2; x[nx++] = (operand(c, i, 10), val(c, i->v[10])); break;
        case 63: op = SpvOpImageSampleExplicitLod; mask |= 4; x[nx++] = fvec(c, i, 10, sd); x[nx++] = fvec(c, i, 13, sd); clamp = 16; break;
        case 64: dref = true; a[n++] = (operand(c, i, 10), val(c, i->v[10])); if (ps) { op = SpvOpImageSampleDrefImplicitLod; clamp = 11; } else { op = SpvOpImageSampleDrefExplicitLod; mask |= 2; x[nx++] = spv_f(M, 0); } break;
        case 65: dref = true; a[n++] = (operand(c, i, 10), val(c, i->v[10])); op = SpvOpImageSampleDrefExplicitLod; mask |= 2; x[nx++] = spv_f(M, 0); break;
        case 254: dref = true; a[n++] = (operand(c, i, 16), val(c, i->v[10])); op = SpvOpImageSampleDrefExplicitLod; mask |= 4; x[nx++] = fvec(c, i, 11, sd); x[nx++] = fvec(c, i, 14, sd); clamp = 17; break;
        case 255: dref = true; a[n++] = (operand(c, i, 11), val(c, i->v[10])); x[nx++] = val(c, i->v[11]); if (ps) { op = SpvOpImageSampleDrefImplicitLod; mask |= 1; clamp = 12; } else { op = SpvOpImageSampleDrefExplicitLod; mask |= 2; } break;
        default: dref = true; a[n++] = (operand(c, i, 11), val(c, i->v[10])); op = SpvOpImageSampleDrefExplicitLod; mask |= 2; x[nx++] = val(c, i->v[11]); break;
        }
        if (move) {
            u32 f = c->f32t, vt = spv_vec(M, f, sd), lev;
            if (op == SpvOpImageSampleImplicitLod || op == SpvOpImageSampleDrefImplicitLod) { // đạo hàm lấy từ toạ độ gốc: độ lệch khác nhau giữa các điểm ảnh không được đổi mức
                u32 at = first_of(c, co, nc, sd), dx = VAL(SpvOpDPdx, vt, at), dy = VAL(SpvOpDPdy, vt, at); spv_cap(M, SpvCapabilityImageQuery); lev = VAL(SpvOpCompositeExtract, f, VAL(SpvOpImageQueryLod, spv_vec(M, f, 2), si, at), 0);
                if (mask & 1) { u32 m = GLSL(GLSLstd450Exp2, f, x[0]); lev = VAL(SpvOpFAdd, f, lev, x[0]); if (sd == 1) { dx = VAL(SpvOpFMul, f, dx, m); dy = VAL(SpvOpFMul, f, dy, m); } else { dx = VAL(SpvOpVectorTimesScalar, vt, dx, m); dy = VAL(SpvOpVectorTimesScalar, vt, dy, m); } }
                op = op == SpvOpImageSampleImplicitLod ? SpvOpImageSampleExplicitLod : SpvOpImageSampleDrefExplicitLod; mask = (mask & ~1u) | 4; x[0] = dx; x[1] = dy; nx = 2;
            } else lev = mask & 4 ? grad_level(c, im, nc, sd, x[0], x[1]) : x[0];
            a[1] = shifted(c, im, co, nc, sd, move, lev);
        }
        if (clamp && clamp < i->nv && !undef(c, i->v[clamp]) && !(idx_const(c, i->v[clamp], &z) || (c->val[i->v[clamp]].k == VK_FP && !(c->val[i->v[clamp]].u << 33)))) { mask |= 0x80; spv_cap(M, SpvCapabilityMinLod); }
        if (mask & 0x80) { if (off) { mask |= 8; x[nx++] = off; off = 0; } x[nx++] = val(c, i->v[clamp]); }
    }
    if (off) { mask |= fixed ? 8 : 0x10; x[nx++] = off; }
    if (mask) { a[n++] = mask; for (u32 k = 0; k < nx; k++) a[n++] = x[k]; }
    if (dref && r->r.comp) bail(c, "SampleCmp trên texture số nguyên");
    u32 v = spv_val(M, op, dref ? st : v4, (int)n, a); ret_vec(c, i, v, st, dref ? 1 : 4);
}
static void op_texture_load(C *c, const Inst *i) {
    operand(c, i, 8); Ref t = ref(c, i->v[1], false); const Res *r = t.r; int dim = r->r.dim, sd = space_dims(dim), nc = sd + is_array(dim); bool ms = dim == DIM_2DMS || dim == DIM_2DMSA, uav = r->r.cls == RES_UAV; if (is_buf(r) || dim == DIM_CUBE || dim == DIM_CUBEA || r->r.cls == RES_SAMPLER) bail(c, "textureLoad trên tài nguyên không hợp");
    u32 co = icoord(c, i, 3, nc, uav || dim == DIM_TBUF ? 0 : sd), im = img_load(c, &t), st = wide_image(r) ? long_t(c, r) : img_scalar(c, r), v4 = spv_vec(M, st, 4), v, m = undef(c, i->v[2]) ? UC(0) : val(c, i->v[2]);
    if (ms) v = VAL(uav ? SpvOpImageRead : SpvOpImageFetch, v4, im, co, SpvImageOperandsSampleMask, m); else if (uav) v = VAL(SpvOpImageRead, v4, im, co); else if (dim == DIM_TBUF) v = VAL(SpvOpImageFetch, v4, im, co); else v = VAL(SpvOpImageFetch, v4, im, co, SpvImageOperandsLodMask, m);
    if (wide_image(r)) { u32 v2 = spv_vec(M, c->u32t, 2), p = VAL(SpvOpBitcast, v2, VAL(SpvOpCompositeExtract, long_t(c, r), v, 0)); st = c->u32t; v = VAL(SpvOpCompositeConstruct, spv_vec(M, st, 4), p, UC(0), UC(0)); }
    ret_vec(c, i, v, st, 4);
}
static void op_dimensions(C *c, const Inst *i) {
    operand(c, i, 2); Ref t = ref(c, i->v[1], false); const Res *r = t.r; u32 o[4] = { UC(0), UC(0), UC(0), UC(0) };
    if (r->r.cls == RES_CBV || r->r.cls == RES_SAMPLER) bail(c, "getDimensions trên loại lạ");
    if (is_buf(r)) { u32 n = t.l.how == LOC_SET ? VAL(SpvOpArrayLength, c->u32t, t.ptr, 0) : UC(0); if (t.off) n = VAL(SpvOpISub, c->u32t, SPV_GLSL(M, c->u32t, GLSLstd450UMax, n, t.off), t.off); if (r->r.dim == DIM_RAW) o[0] = VAL(SpvOpShiftLeftLogical, c->u32t, n, UC(2)); else { o[0] = r->r.size & 3 ? VAL(SpvOpUDiv, c->u32t, VAL(SpvOpIMul, c->u32t, n, UC(4)), UC(r->r.size)) : VAL(SpvOpUDiv, c->u32t, n, UC(r->r.size / 4)); o[1] = UC(r->r.size); } }
    else {
        spv_cap(M, SpvCapabilityImageQuery); int dim = r->r.dim, n = (dim == DIM_CUBE || dim == DIM_CUBEA ? 2 : space_dims(dim)) + is_array(dim); bool ms = dim == DIM_2DMS || dim == DIM_2DMSA, lod = r->r.cls == RES_SRV && !ms && dim != DIM_TBUF; u32 im = img_load(c, &t), vt = spv_vec(M, c->u32t, n);
        u32 v = lod ? VAL(SpvOpImageQuerySizeLod, vt, im, undef(c, i->v[2]) ? UC(0) : val(c, i->v[2])) : VAL(SpvOpImageQuerySize, vt, im); if (dim == DIM_TBUF && t.off) v = VAL(SpvOpISub, c->u32t, SPV_GLSL(M, c->u32t, GLSLstd450UMax, v, t.off), t.off); for (int k = 0; k < n; k++) o[k] = n == 1 ? v : VAL(SpvOpCompositeExtract, c->u32t, v, (u32)k);
        if (lod) o[3] = VAL(SpvOpImageQueryLevels, c->u32t, im); else if (ms) o[3] = VAL(SpvOpImageQuerySamples, c->u32t, im);
    }
    for (u32 k = 0; k < 4; k++) if (wants(c, i, k)) defc(c, i, k, o[k]);
}
static u32 long_ptr(C *c, Ref *r, u32 a, u32 b) { // con trỏ tới một số 64 bit của buffer thô: khai thêm một biến nhìn cùng binding theo kiểu 64 bit
    u32 L = u64t(c), at = VAL(SpvOpShiftRightLogical, c->u32t, r->off ? add_u(c, raw_byte(c, r->r, a, b), VAL(SpvOpShiftLeftLogical, c->u32t, r->off, UC(2))) : raw_byte(c, r->r, a, b), UC(3)), P, sc = SpvStorageClassStorageBuffer, base; Res *q = (Res *)r->r; if (r->l.how == LOC_ADDR) { sc = SpvStorageClassPhysicalStorageBuffer; base = addr_ptr(c, r, L, 8); }
    else { if (!q->long_elem) { q->long_elem = block_of(c, L, 8, 0, false); q->long_var = res_var(c, q, &r->l, sc, q->long_elem); spv_op(M, SPV_DECOS, SpvOpDecorate, 2, (u32[]){ q->long_var, SpvDecorationAliased }); if (q->var) spv_op(M, SPV_DECOS, SpvOpDecorate, 2, (u32[]){ q->var, SpvDecorationAliased }); } base = r->ix ? nu(c, r, VAL(SpvOpAccessChain, spv_ptr(M, (int)sc, q->long_elem), q->long_var, r->ix)) : q->long_var; }
    P = spv_ptr(M, (int)sc, L); return nu(c, r, VAL(SpvOpAccessChain, P, base, UC(0), at));
}
static void op_atomic(C *c, const Inst *i) { // 78: op, handle, phép, c0, c1, c2, giá trị. 79: op, handle, c0, c1, c2, so sánh, mới
    bool cas = i->dx == 79; u32 at = cas ? 2 : 3; operand(c, i, 6); Ref r = ref(c, i->v[1], false); u32 p, t = c->u32t; if (r.r->r.cls != RES_UAV || r.l.how == LOC_PUSH) bail(c, "phép nguyên tử trên tài nguyên không hợp"); bool big = width(c, i->ty) == 64; const bool wide = big && wide_image(r.r); if (width(c, i->ty) != 32 && !(big && is_buf(r.r)) && !wide) bail(c, "phép nguyên tử %u bit trên tài nguyên loại %u (phần tử 64 bit: %d) chưa hỗ trợ", width(c, i->ty), r.r->r.dim, r.r->big);
    if (big && !wide) { spv_cap(M, SpvCapabilityInt64Atomics); t = u64t(c); p = long_ptr(c, &r, i->v[at], i->v[at + 1]); }
    else if (is_buf(r.r)) p = word_ptr(c, &r, raw_word(c, r.r, i->v[at], i->v[at + 1]));
    else { int d = r.r->r.dim, n = space_dims(d) + is_array(d); t = wide ? long_t(c, r.r) : img_scalar(c, r.r); if (wide) spv_cap(M, SpvCapabilityInt64Atomics); p = nu(c, &r, VAL(SpvOpImageTexelPointer, spv_ptr(M, SpvStorageClassImage, t), r.ptr, d == DIM_TBUF ? texel_at(c, &r, icoord(c, i, at, n, 0)) : icoord(c, i, at, n, 0), UC(0))); }
    u32 want = sty(c, i->ty, 0), v, x = cast_to(c, val(c, i->v[6]), want, t);
    if (cas) v = VAL(SpvOpAtomicCompareExchange, t, p, UC(1), UC(0), UC(0), x, cast_to(c, val(c, i->v[5]), want, t));
    else { static const u16 ops[] = { SpvOpAtomicIAdd, SpvOpAtomicAnd, SpvOpAtomicOr, SpvOpAtomicXor, SpvOpAtomicSMin, SpvOpAtomicSMax, SpvOpAtomicUMin, SpvOpAtomicUMax, SpvOpAtomicExchange }; u32 k = arg_u(c, i, 2); if (k > 8 || (t == c->f32t && k != 8)) bail(c, "phép nguyên tử %u chưa hỗ trợ", k); v = VAL(ops[k], t, p, UC(1), UC(0), x); }
    def(c, i, cast_to(c, v, t, want));
}
static void op_wave(C *c, const Inst *i) {
    u32 sg = UC(SpvScopeSubgroup), t = i->ty == ~0u || type_at(c, i->ty)->k == TY_VOID || type_at(c, i->ty)->k == TY_STRUCT ? c->u32t : sty(c, i->ty, 0), v4 = spv_vec(M, c->u32t, 4), x = i->nv > 1 ? val(c, i->v[1]) : 0; spv_cap(M, SpvCapabilityGroupNonUniform);
    #define NEED(n) operand(c, i, n)
    switch (i->dx) {
    case 110: def(c, i, VAL(SpvOpGroupNonUniformElect, c->boolt, sg)); break;
    case 111: def(c, i, bi_load(c, SpvBuiltInSubgroupLocalInvocationId)); break;
    case 112: def(c, i, bi_load(c, SpvBuiltInSubgroupSize)); break;
    case 113: case 114: case 115: NEED(1); spv_cap(M, SpvCapabilityGroupNonUniformVote); def(c, i, VAL(i->dx == 113 ? SpvOpGroupNonUniformAny : i->dx == 114 ? SpvOpGroupNonUniformAll : SpvOpGroupNonUniformAllEqual, c->boolt, sg, x)); break;
    case 116: NEED(1); spv_cap(M, SpvCapabilityGroupNonUniformBallot); ret_vec(c, i, VAL(SpvOpGroupNonUniformBallot, v4, sg, x), c->u32t, 4); break;
    case 117: { NEED(2); u64 k; if (idx_const(c, i->v[2], &k)) { spv_cap(M, SpvCapabilityGroupNonUniformBallot); def(c, i, VAL(SpvOpGroupNonUniformBroadcast, t, sg, x, UC(k))); } else { spv_cap(M, SpvCapabilityGroupNonUniformShuffle); def(c, i, VAL(SpvOpGroupNonUniformShuffle, t, sg, x, val(c, i->v[2]))); } break; }
    case 118: NEED(1); spv_cap(M, SpvCapabilityGroupNonUniformBallot); def(c, i, VAL(SpvOpGroupNonUniformBroadcastFirst, t, sg, x)); break;
    case 119: case 121: { u32 k = arg_u(c, i, 2), un = arg_u(c, i, 3) & 1; bool in = is_int(c, i->ty); if (k > 3 || (i->dx == 121 && k > 1)) bail(c, "phép wave %u lạ", k); spv_cap(M, SpvCapabilityGroupNonUniformArithmetic);
        static const u16 f[4] = { SpvOpGroupNonUniformFAdd, SpvOpGroupNonUniformFMul, SpvOpGroupNonUniformFMin, SpvOpGroupNonUniformFMax }, s[4] = { SpvOpGroupNonUniformIAdd, SpvOpGroupNonUniformIMul, SpvOpGroupNonUniformSMin, SpvOpGroupNonUniformSMax };
        int op = !in ? f[k] : un && k == 2 ? SpvOpGroupNonUniformUMin : un && k == 3 ? SpvOpGroupNonUniformUMax : s[k]; def(c, i, VAL(op, t, sg, i->dx == 121 ? SpvGroupOperationExclusiveScan : SpvGroupOperationReduce, x)); break; }
    case 120: { u32 k = arg_u(c, i, 2); static const u16 b[3] = { SpvOpGroupNonUniformBitwiseAnd, SpvOpGroupNonUniformBitwiseOr, SpvOpGroupNonUniformBitwiseXor }; if (k > 2) bail(c, "phép wave bit %u lạ", k); spv_cap(M, SpvCapabilityGroupNonUniformArithmetic); def(c, i, VAL(b[k], t, sg, SpvGroupOperationReduce, x)); break; }
    case 122: { NEED(2); spv_cap(M, SpvCapabilityGroupNonUniformQuad); def(c, i, VAL(SpvOpGroupNonUniformQuadBroadcast, t, sg, x, val(c, i->v[2]))); break; }
    case 123: { u32 k = arg_u(c, i, 2); if (k > 2) bail(c, "phép quad lạ"); spv_cap(M, SpvCapabilityGroupNonUniformQuad); def(c, i, VAL(SpvOpGroupNonUniformQuadSwap, t, sg, x, UC(k))); break; }
    case 135: case 136: NEED(1); spv_cap(M, SpvCapabilityGroupNonUniformBallot); def(c, i, VAL(SpvOpGroupNonUniformBallotBitCount, c->u32t, sg, i->dx == 136 ? SpvGroupOperationExclusiveScan : SpvGroupOperationReduce, VAL(SpvOpGroupNonUniformBallot, v4, sg, x))); break;
    }
}
// Nhóm luồng cùng giá trị (WaveMatch) hay cùng mặt nạ (WaveMultiPrefix): mỗi vòng lấy khóa của luồng đầu, ai trùng khóa thì làm rồi thoát, còn lại vòng sau
static void op_wave_multi(C *c, const Inst *i) {
    u32 sg = UC(SpvScopeSubgroup), v4 = spv_vec(M, c->u32t, 4), b4 = spv_vec(M, c->boolt, 4), t = i->dx == 166 ? sty(c, i->ty, 0) : c->u32t, x, key, kt, n = 1; operand(c, i, i->dx == 165 ? 1 : 5); x = val(c, i->v[1]);
    spv_cap(M, SpvCapabilityGroupNonUniform); spv_cap(M, SpvCapabilityGroupNonUniformBallot); spv_cap(M, SpvCapabilityGroupNonUniformVote);
    if (i->dx == 165) { u32 ty = c->val[i->v[1]].ty, w = width(c, ty), st = sty(c, ty, 0); kt = w == 1 ? c->boolt : w == 64 ? u64t(c) : w == 16 && c->native16 ? (spv_cap(M, SpvCapabilityInt16), spv_int(M, 16, false)) : c->u32t; key = cast_to(c, x, st, kt); }
    else { u32 e[4]; for (u32 k = 0; k < 4; k++) e[k] = val(c, i->v[2 + k]); key = vec_of(c, c->u32t, 4, e); kt = v4; n = 4; }
    u32 pre = label(c), hd = label(c), body = label(c), hit = label(c), cont = label(c), out = label(c); br(c, pre); at_label(c, pre); br(c, hd);
    at_label(c, hd); ST(SpvOpLoopMerge, out, cont, 0); br(c, body); at_label(c, body); u32 f = VAL(SpvOpGroupNonUniformBroadcastFirst, kt, sg, key), eq = n == 4 ? VAL(SpvOpAll, c->boolt, VAL(SpvOpIEqual, b4, key, f)) : VAL(kt == c->boolt ? SpvOpLogicalEqual : SpvOpIEqual, c->boolt, key, f);
    u32 bal = i->dx == 165 ? VAL(SpvOpGroupNonUniformBallot, v4, sg, eq) : 0, r = bal; ST(SpvOpBranchConditional, eq, hit, cont); at_label(c, hit);
    if (i->dx == 167) r = VAL(SpvOpGroupNonUniformBallotBitCount, c->u32t, sg, SpvGroupOperationExclusiveScan, VAL(SpvOpGroupNonUniformBallot, v4, sg, x));
    else if (i->dx == 166) { u32 k = arg_u(c, i, 6); if (k > 4) bail(c, "phép wave %u lạ", k); spv_cap(M, SpvCapabilityGroupNonUniformArithmetic); static const u16 in[5] = { SpvOpGroupNonUniformIAdd, SpvOpGroupNonUniformBitwiseAnd, SpvOpGroupNonUniformBitwiseOr, SpvOpGroupNonUniformBitwiseXor, SpvOpGroupNonUniformIMul }; bool ii = is_int(c, i->ty); if (!ii && k != 0 && k != 4) bail(c, "phép wave bit trên số thực");
        r = VAL(ii ? in[k] : k ? SpvOpGroupNonUniformFMul : SpvOpGroupNonUniformFAdd, t, sg, SpvGroupOperationExclusiveScan, x); }
    br(c, out); at_label(c, cont); br(c, hd); at_label(c, out); if (i->dx == 165) ret_vec(c, i, r, c->u32t, 4); else def(c, i, r);
}
// Vị trí mẫu chuẩn của Direct3D (phần 16 pixel), xếp theo 1, 2, 4, 8, 16 mẫu; ngoài biên là (0, 0)
static void op_sample_pos(C *c, const Inst *i) {
    static const i8 xy[31][2] = { { 0, 0 }, { 4, 4 }, { -4, -4 }, { -2, -6 }, { 6, -2 }, { -6, 2 }, { 2, 6 }, { 1, -3 }, { -1, 3 }, { 5, 1 }, { -3, -5 }, { -5, 5 }, { -7, -1 }, { 3, 7 }, { 7, -7 }, { 1, 1 }, { -1, -3 }, { -3, 2 }, { 4, -1 }, { -5, -2 }, { 2, 5 }, { 5, 3 }, { 3, -5 }, { -2, 6 }, { 0, -7 }, { -4, -6 }, { -6, 4 }, { -8, 0 }, { 7, -4 }, { 6, 7 }, { -7, -8 } };
    u32 v2 = spv_vec(M, c->f32t, 2), at = SPV_TYPE(M, SpvOpTypeArray, v2, UC(32)), n, ix, w[34]; w[0] = at; for (int k = 0; k < 32; k++) w[k + 1] = spv_unique(M, SpvOpConstantComposite, true, 3, (u32[]){ v2, spv_f(M, k < 31 ? (float)xy[k][0] / 16 : 0), spv_f(M, k < 31 ? (float)xy[k][1] / 16 : 0) });
    if (i->dx == 75) { operand(c, i, 2); Ref r = ref(c, i->v[1], false); if (r.r->r.dim != DIM_2DMS && r.r->r.dim != DIM_2DMSA) bail(c, "GetSamplePosition trên ảnh không có mẫu"); spv_cap(M, SpvCapabilityImageQuery); n = VAL(SpvOpImageQuerySamples, c->u32t, img_load(c, &r)); ix = val(c, i->v[2]); } else { operand(c, i, 1); n = UC(c->o->spec[3] ? c->o->spec[3] : 1); ix = val(c, i->v[1]); }
    u32 init = spv_unique(M, SpvOpConstantComposite, true, 33, w), var = spv_id(M); SPV_OP(M, SPV_GLOBALS, SpvOpVariable, spv_ptr(M, SpvStorageClassPrivate, at), var, SpvStorageClassPrivate, init); PUSH(c, c->iface, c->niface, c->iface_cap) = var;
    u32 k = VAL(SpvOpSelect, c->u32t, VAL(SpvOpULessThan, c->boolt, ix, n), GLSL(GLSLstd450UMin, c->u32t, VAL(SpvOpIAdd, c->u32t, VAL(SpvOpISub, c->u32t, n, UC(1)), ix), UC(31)), UC(31));
    ret_vec(c, i, VAL(SpvOpLoad, v2, VAL(SpvOpAccessChain, spv_ptr(M, SpvStorageClassPrivate, v2), var, k)), c->f32t, 2);
}
static void op_attr_at(C *c, const Inst *i) { // GetAttributeAtVertex
    operand(c, i, 4); Sig *s = sig_find(c, S_IN, arg_u(c, i, 1)); u32 row = arg_u(c, i, 2), col = arg_u(c, i, 3), et = sig_type(c, s);
    def(c, i, to_ty(c, VAL(SpvOpLoad, et, attr_ptr(c, s, row, col, from_ty(c, i->v[4], c->u32t))), et, i->ty));
}
// ---- mesh và amplification shader ----
static void mesh_store(C *c, int w, const Inst *i) { // 171, 172: op, phần tử, hàng, cột, giá trị, đỉnh hay hình thứ mấy
    operand(c, i, 5); Sig *s = sig_find(c, w, arg_u(c, i, 1)); u32 col = arg_u(c, i, 3), n = w == S_OUT ? c->mesh_v : c->mesh_p, at = val(c, i->v[5]); if (col >= s->cols) bail(c, "cột chữ ký ngoài biên"); if (!n) return;
    u64 row = 0; bool fixed = idx_const(c, i->v[2], &row); if (fixed && row >= s->rows) bail(c, "hàng chữ ký ngoài biên");
    for (u32 k = fixed ? (u32)row : 0; k < (fixed ? (u32)row + 1 : s->rows); k++) {
        u32 bi = ~0u, et = sig_type(c, s), nc = s->cols, idx = col, *var = &s->vars[k]; bool arr = false;
        switch (s->kind) {
        case 3: bi = SpvBuiltInPosition; nc = 4; break; case 4: bi = SpvBuiltInLayer; spv_cap(M, SpvCapabilityShaderLayer); et = c->i32t; break; case 5: bi = SpvBuiltInViewportIndex; spv_cap(M, SpvCapabilityShaderViewportIndex); et = c->i32t; break; case 10: bi = SpvBuiltInPrimitiveId; et = c->i32t; break;
        case 6: case 7: { int cull = s->kind == 7; bi = cull ? SpvBuiltInCullDistance : SpvBuiltInClipDistance; spv_cap(M, cull ? SpvCapabilityCullDistance : SpvCapabilityClipDistance); var = &c->clipvar[2 + cull]; nc = c->clipn[2 + cull]; idx = s->base + k * s->cols + col; arr = true; if (idx >= nc) bail(c, "clip distance ngoài biên"); break; }
        case 30: bi = SpvBuiltInCullPrimitiveEXT; et = c->boolt; break; case 29: bail(c, "SV_ShadingRate trong mesh shader chưa hỗ trợ");
        }
        if (!*var) {
            if (s->kind == 30) { // spirv-val chỉ nhận dạng khối { bool }[n]
                u32 st = spv_id(M); SPV_OP(M, SPV_GLOBALS, SpvOpTypeStruct, st, et); SPV_DECO(M, st, SpvDecorationBlock); SPV_DECO_M(M, st, 0, SpvDecorationBuiltIn, bi); spv_op(M, SPV_DECOS, SpvOpMemberDecorate, 3, (u32[]){ st, 0, SpvDecorationPerPrimitiveEXT });
                *var = global(c, SpvStorageClassOutput, SPV_TYPE(M, SpvOpTypeArray, st, UC(n))); goto have;
            }
            u32 t = arr ? SPV_TYPE(M, SpvOpTypeArray, et, UC(nc)) : spv_vec(M, et, (int)nc); *var = global(c, SpvStorageClassOutput, SPV_TYPE(M, SpvOpTypeArray, t, UC(n)));
            if (bi != ~0u) SPV_DECO(M, *var, SpvDecorationBuiltIn, bi); else { u32 loc = (s->row < 0 ? 0 : (u32)s->row + k), top = 0; if (w == S_PC) for (int j = 0; j < c->nsig[1]; j++) { const Sig *q = &c->sig[1][j]; if (q->row >= 0 && (u32)q->row + q->rows > top) top = (u32)q->row + q->rows; } SPV_DECO(M, *var, SpvDecorationLocation, loc + top); if (s->col) SPV_DECO(M, *var, SpvDecorationComponent, s->col); }
            if (w == S_PC) spv_op(M, SPV_DECOS, SpvOpDecorate, 2, (u32[]){ *var, SpvDecorationPerPrimitiveEXT });
        }
    have:;
        u32 a[3] = { *var, at, UC(s->kind == 30 ? 0 : idx) }, p = spv_val(M, SpvOpAccessChain, spv_ptr(M, SpvStorageClassOutput, et), nc > 1 || arr || s->kind == 30 ? 3 : 2, a), y;
        if (et == c->boolt) { y = val(c, i->v[4]); if (width(c, c->val[i->v[4]].ty) != 1) y = to_bool(c, from_ty(c, i->v[4], c->u32t)); } else y = from_ty(c, i->v[4], et);
        if (!fixed) y = VAL(SpvOpSelect, et, VAL(SpvOpIEqual, c->boolt, val(c, i->v[2]), UC(k)), y, VAL(SpvOpLoad, et, p));
        ST(SpvOpStore, p, y);
    }
}
static u32 payload_var(C *c, u32 ty) { if (!c->payload) { c->payload = global(c, SpvStorageClassTaskPayloadWorkgroupEXT, sty(c, ty, 0)); c->payload_ty = ty; } else if (sty(c, ty, 0) != sty(c, c->payload_ty, 0)) bail(c, "payload có hai kiểu"); return c->payload; }
static void copy_tree(C *c, u32 to, u32 to_sc, u32 from, u32 from_sc, u32 ty, int depth) { // chép từng số: hai vùng nhớ khác loại
    const Ty *t = type_at(c, ty); if (depth > 8) bail(c, "payload lồng quá sâu"); u32 st = sty(c, ty, 0);
    if (t->k != TY_STRUCT && t->k != TY_ARRAY) { ST(SpvOpStore, to, VAL(SpvOpLoad, st, from)); return; }
    u32 n = t->k == TY_ARRAY ? t->a : t->n; if (n > 4096) bail(c, "payload quá lớn"); for (u32 k = 0; k < n; k++) { u32 e = t->k == TY_ARRAY ? t->e[0] : t->e[k], et = sty(c, e, 0); copy_tree(c, VAL(SpvOpAccessChain, spv_ptr(M, (int)to_sc, et), to, UC(k)), to_sc, VAL(SpvOpAccessChain, spv_ptr(M, (int)from_sc, et), from, UC(k)), from_sc, e, depth + 1); }
}
static void op_mesh(C *c, const Inst *i) {
    if (c->stage != SH_MS && !(c->stage == SH_AS && i->dx == 173)) bail(c, "lệnh mesh ngoài mesh shader");
    switch (i->dx) {
    case 168: operand(c, i, 2); ST(SpvOpSetMeshOutputsEXT, val(c, i->v[1]), val(c, i->v[2])); break;
    case 169: { bool line = c->out->gs_out == 1; operand(c, i, line ? 3 : 4); if (!c->mesh_p) break; u32 n = line ? 2 : 3, vt = spv_vec(M, c->u32t, (int)n), e[3]; for (u32 k = 0; k < n; k++) e[k] = val(c, i->v[2 + k]);
        if (!c->mesh_ix) { c->mesh_ix = global(c, SpvStorageClassOutput, SPV_TYPE(M, SpvOpTypeArray, vt, UC(c->mesh_p))); SPV_DECO(M, c->mesh_ix, SpvDecorationBuiltIn, line ? SpvBuiltInPrimitiveLineIndicesEXT : SpvBuiltInPrimitiveTriangleIndicesEXT); }
        ST(SpvOpStore, VAL(SpvOpAccessChain, spv_ptr(M, SpvStorageClassOutput, vt), c->mesh_ix, val(c, i->v[1])), vec_of(c, c->u32t, (int)n, e)); break; }
    case 171: mesh_store(c, S_OUT, i); break; case 172: mesh_store(c, S_PC, i); break;
    case 173: { operand(c, i, 4); Ptr p = pointer(c, i->v[4], 0); u32 v = payload_var(c, p.ty), l; copy_tree(c, v, SpvStorageClassTaskPayloadWorkgroupEXT, p.id, p.sc, p.ty, 0); u32 x = val(c, i->v[1]), y = val(c, i->v[2]), z = val(c, i->v[3]); ST(SpvOpEmitMeshTasksEXT, x, y, z, v); l = label(c); at_label(c, l); break; } // lệnh này kết thúc khối; phần sau không ai tới
    }
}
static u32 bitfield(C *c, u32 *w, u32 *o, u32 wv, u32 ov) { *o = VAL(SpvOpBitwiseAnd, c->u32t, val(c, ov), UC(31)); u32 a = VAL(SpvOpBitwiseAnd, c->u32t, val(c, wv), UC(31)), room = VAL(SpvOpISub, c->u32t, UC(32), *o); return *w = GLSL(GLSLstd450UMin, c->u32t, a, room); }
static void emit_vertex(C *c, const Inst *i, bool emit, bool cut) {
    u32 s = arg_u(c, i, 1); if (s > 3) bail(c, "luồng GS lạ"); if (s) spv_cap(M, SpvCapabilityGeometryStreams); if (emit && c->point_var) ST(SpvOpStore, c->point_var, spv_f(M, 1));
    if (emit) { if (s) ST(SpvOpEmitStreamVertex, UC(s)); else SPV_OP(M, SPV_CODE, SpvOpEmitVertex, 0), M->s[SPV_CODE].n--, M->s[SPV_CODE].w[M->s[SPV_CODE].n - 1] = 1u << 16 | SpvOpEmitVertex; }
    if (cut) { if (s) ST(SpvOpEndStreamPrimitive, UC(s)); else spv_op(M, SPV_CODE, SpvOpEndPrimitive, 0, NULL); }
}
static void bits64(C *c, const Inst *i, u32 v) { // bfrev, countbits, firstbit của số 64 bit: SPIR-V của Vulkan chỉ có bản 32 bit nên làm trên hai nửa
    u32 u = c->u32t, u2 = spv_vec(M, u, 2), h = VAL(SpvOpBitcast, u2, v), lo = VAL(SpvOpCompositeExtract, u, h, 0), hi = VAL(SpvOpCompositeExtract, u, h, 1);
    if (i->dx == 30) { def(c, i, VAL(SpvOpBitcast, u64t(c), VAL(SpvOpCompositeConstruct, u2, VAL(SpvOpBitReverse, u, hi), VAL(SpvOpBitReverse, u, lo)))); return; }
    if (i->dx == 31) { def(c, i, VAL(SpvOpIAdd, u, VAL(SpvOpBitCount, u, lo), VAL(SpvOpBitCount, u, hi))); return; }
    if (i->dx == 34) { u32 s = VAL(SpvOpBitcast, u, VAL(SpvOpShiftRightArithmetic, c->i32t, VAL(SpvOpBitcast, c->i32t, hi), UC(31))); lo = VAL(SpvOpBitwiseXor, u, lo, s); hi = VAL(SpvOpBitwiseXor, u, hi, s); }
    bool low = i->dx == 32; u32 a = low ? lo : hi, b = low ? hi : lo, any = VAL(SpvOpINotEqual, c->boolt, a, UC(0)), none = VAL(SpvOpIEqual, c->boolt, VAL(SpvOpBitwiseOr, u, lo, hi), UC(0));
    #define FIND(x) (low ? SPV_GLSL(M, u, GLSLstd450FindILsb, x) : VAL(SpvOpISub, u, UC(31), SPV_GLSL(M, u, GLSLstd450FindUMsb, x))) // hai lệnh kia của DXIL đếm từ bit cao nhất
    u32 r = VAL(SpvOpSelect, u, any, FIND(a), VAL(SpvOpIAdd, u, FIND(b), UC(32))); def(c, i, VAL(SpvOpSelect, u, none, UC(~0u), r));
    #undef FIND
}
static void emit_dx(C *c, const Inst *i) {
    #define A(k) (operand(c, i, k), val(c, i->v[k]))
    #define F1(fn) def(c, i, GLSL(fn, t, A(1)))
    #define F2(fn) do { u32 x_ = A(1), y_ = A(2); def(c, i, GLSL(fn, t, x_, y_)); } while (0)
    const Ty *rt = type_at(c, i->ty); u32 t = rt->k == TY_INT || rt->k == TY_FP ? sty(c, i->ty, 0) : 0, u = c->u32t; bool dbl = i->nv > 1 && width(c, c->val[i->v[1]].ty) == 64;
    switch (i->dx) {
    case 4: { operand(c, i, 4); u32 vx = per_vertex(c, S_IN) ? val(c, i->v[4]) : 0; def(c, i, sig_read(c, S_IN, arg_u(c, i, 1), i->v[2], arg_u(c, i, 3), vx, i->ty)); break; }
    case 5: operand(c, i, 4); sig_write(c, S_OUT, arg_u(c, i, 1), i->v[2], arg_u(c, i, 3), i->v[4]); break;
    case 6: F1(GLSLstd450FAbs); break;
    case 7: { u32 z = const_num(c, i->ty, 0), o = const_num(c, i->ty, dbl ? 0x3ff0000000000000ull : width(c, i->ty) == 16 ? 0x3c00 : 0x3f800000); def(c, i, GLSL(GLSLstd450NClamp, t, A(1), z, o)); break; }
    case 8: def(c, i, VAL(SpvOpIsNan, c->boolt, A(1))); break; case 9: def(c, i, VAL(SpvOpIsInf, c->boolt, A(1))); break;
    case 10: case 11: { if (dbl) bail(c, "isfinite 64 bit chưa hỗ trợ"); operand(c, i, 1); u32 e = VAL(SpvOpBitwiseAnd, u, VAL(SpvOpBitcast, u, from_ty(c, i->v[1], c->f32t)), UC(0x7f800000)), r = VAL(SpvOpINotEqual, c->boolt, e, UC(0x7f800000)); if (i->dx == 11) r = VAL(SpvOpLogicalAnd, c->boolt, r, VAL(SpvOpINotEqual, c->boolt, e, UC(0))); def(c, i, r); break; }
    case 12: F1(GLSLstd450Cos); break; case 13: F1(GLSLstd450Sin); break; case 14: F1(GLSLstd450Tan); break; case 15: F1(GLSLstd450Acos); break; case 16: F1(GLSLstd450Asin); break; case 17: F1(GLSLstd450Atan); break;
    case 18: F1(GLSLstd450Cosh); break; case 19: F1(GLSLstd450Sinh); break; case 20: F1(GLSLstd450Tanh); break; case 21: F1(GLSLstd450Exp2); break; case 22: F1(GLSLstd450Fract); break; case 23: F1(GLSLstd450Log2); break; case 24: F1(GLSLstd450Sqrt); break; case 25: F1(GLSLstd450InverseSqrt); break;
    case 26: F1(GLSLstd450RoundEven); break; case 27: F1(GLSLstd450Floor); break; case 28: F1(GLSLstd450Ceil); break; case 29: F1(GLSLstd450Trunc); break;
    case 30: if (dbl) { bits64(c, i, A(1)); break; } def(c, i, VAL(SpvOpBitReverse, t, A(1))); break; case 31: if (dbl) { bits64(c, i, A(1)); break; } operand(c, i, 1); def(c, i, VAL(SpvOpBitCount, u, from_ty(c, i->v[1], u))); break; case 32: if (dbl) { bits64(c, i, A(1)); break; } def(c, i, GLSL(GLSLstd450FindILsb, u, A(1))); break;
    case 33: case 34: { if (dbl) { bits64(c, i, A(1)); break; } u32 x = i->dx == 33 ? GLSL(GLSLstd450FindUMsb, u, A(1)) : GLSL(GLSLstd450FindSMsb, u, A(1)); def(c, i, VAL(SpvOpSelect, u, VAL(SpvOpIEqual, c->boolt, x, UC(~0u)), UC(~0u), VAL(SpvOpISub, u, UC(31), x))); break; }
    case 35: F2(GLSLstd450NMax); break; case 36: F2(GLSLstd450NMin); break; case 37: F2(GLSLstd450SMax); break; case 38: F2(GLSLstd450SMin); break; case 39: F2(GLSLstd450UMax); break; case 40: F2(GLSLstd450UMin); break;
    case 41: case 42: { u32 x = A(1), y = A(2), st = spv_unique(M, SpvOpTypeStruct, false, 2, (u32[]){ u, u }), r = VAL(i->dx == 41 ? SpvOpSMulExtended : SpvOpUMulExtended, st, x, y); defc(c, i, 0, VAL(SpvOpCompositeExtract, u, r, 1)); defc(c, i, 1, VAL(SpvOpCompositeExtract, u, r, 0)); break; } // {cao, thấp}
    case 43: { u32 x = A(1), y = A(2), z = VAL(SpvOpIEqual, c->boolt, y, UC(0)); u32 d = VAL(SpvOpSelect, u, z, UC(1), y); defc(c, i, 0, VAL(SpvOpSelect, u, z, UC(~0u), VAL(SpvOpUDiv, u, x, d))); defc(c, i, 1, VAL(SpvOpSelect, u, z, UC(~0u), VAL(SpvOpUMod, u, x, d))); break; }
    case 44: case 45: { u32 x = A(1), y = A(2), st = spv_unique(M, SpvOpTypeStruct, false, 2, (u32[]){ u, u }), r = VAL(i->dx == 44 ? SpvOpIAddCarry : SpvOpISubBorrow, st, x, y); defc(c, i, 0, VAL(SpvOpCompositeExtract, u, r, 0)); defc(c, i, 1, to_bool(c, VAL(SpvOpCompositeExtract, u, r, 1))); break; }
    case 46: { u32 x = A(1), y = A(2), z = A(3), m = VAL(SpvOpFMul, t, x, y), r = VAL(SpvOpFAdd, t, m, z); if (c->flags & 2) { SPV_DECO(M, m, SpvDecorationNoContraction); SPV_DECO(M, r, SpvDecorationNoContraction); } def(c, i, r); break; }
    case 47: { u32 x = A(1), y = A(2), z = A(3); def(c, i, GLSL(GLSLstd450Fma, t, x, y, z)); break; }
    case 48: case 49: { u32 x = A(1), y = A(2), z = A(3); def(c, i, VAL(SpvOpIAdd, t, VAL(SpvOpIMul, t, x, y), z)); break; }
    case 50: { u32 r = A(1), s = A(2), a = A(3), it = c->i32t; for (u32 k = 0; k < 4; k++) { u32 x = VAL(SpvOpBitFieldUExtract, u, r, UC(8 * k), UC(8)), y = VAL(SpvOpBitFieldUExtract, u, s, UC(8 * k), UC(8)), d = VAL(SpvOpBitcast, u, GLSL(GLSLstd450SAbs, it, VAL(SpvOpISub, it, x, y))); a = VAL(SpvOpIAdd, u, a, VAL(SpvOpSelect, u, to_bool(c, x), d, UC(0))); } def(c, i, a); break; }
    case 51: case 52: { operand(c, i, 3); u32 w, o; bitfield(c, &w, &o, i->v[1], i->v[2]); u32 v = A(3); if (i->dx == 52) def(c, i, VAL(SpvOpBitFieldUExtract, u, v, o, w)); else def(c, i, VAL(SpvOpBitcast, u, VAL(SpvOpBitFieldSExtract, c->i32t, VAL(SpvOpBitcast, c->i32t, v), o, w))); break; }
    case 53: { operand(c, i, 4); u32 w, o; bitfield(c, &w, &o, i->v[1], i->v[2]); u32 v = A(3), b = A(4); def(c, i, VAL(SpvOpBitFieldInsert, u, b, v, o, w)); break; }
    case 54: case 55: case 56: { int n = i->dx - 52; u32 x = fvec(c, i, 1, n), y = fvec(c, i, 1 + (u32)n, n); def(c, i, VAL(SpvOpDot, t, x, y)); break; }
    case 57: case 160: case 170: case 216: case 217: case 218: break; // dựng lại ở nơi dùng
    case 75: case 76: op_sample_pos(c, i); break; case 77: def(c, i, UC(c->o->spec[3] ? c->o->spec[3] : 1)); break; // số mẫu của đích vẽ: Vulkan không cho shader biết, nơi gọi nói qua spec[3]
    case 137: op_attr_at(c, i); break;
    case 162: { operand(c, i, 5); u32 e[4]; for (u32 k = 0; k < 4; k++) e[k] = from_ty(c, i->v[2 + k], c->f32t); u32 a = A(1); def(c, i, VAL(SpvOpFAdd, t, VAL(SpvOpFAdd, t, a, VAL(SpvOpFMul, t, e[0], e[2])), VAL(SpvOpFMul, t, e[1], e[3]))); break; }
    case 165: case 166: case 167: op_wave_multi(c, i); break;
    case 168: case 169: case 171: case 172: case 173: op_mesh(c, i); break;
    case 256: case 257: spv_cap(M, SpvCapabilityDrawParameters); if (c->stage != SH_VS) bail(c, "vị trí vẽ ngoài vertex shader"); def(c, i, VAL(SpvOpBitcast, t, VAL(SpvOpLoad, c->i32t, builtin(c, i->dx == 256 ? SpvBuiltInBaseVertex : SpvBuiltInBaseInstance, c->i32t, SpvStorageClassInput)))); break;
    case 58: case 59: op_cbuffer(c, i); break;
    case 60: case 61: case 62: case 63: case 64: case 65: case 73: case 74: case 223: case 224: case 254: case 255: op_sample(c, i); break;
    case 66: op_texture_load(c, i); break;
    case 219: { bool sg = arg_u(c, i, 1) & 1; u32 x = A(2), it = sg ? c->i32t : u; for (u32 k = 0; k < 4; k++) if (wants(c, i, k)) defc(c, i, k, to_ty(c, VAL(sg ? SpvOpBitFieldSExtract : SpvOpBitFieldUExtract, it, cast_to(c, x, u, it), UC(8 * k), UC(8)), it, ety(c, i, k))); break; }
    case 220: { u32 mode = arg_u(c, i, 1), r = UC(0); for (u32 k = 0; k < 4; k++) { operand(c, i, 2 + k); u32 x = from_ty(c, i->v[2 + k], c->i32t); if (mode) x = GLSL(GLSLstd450SClamp, c->i32t, x, spv_i(M, mode == 1 ? 0 : -128), spv_i(M, mode == 1 ? 255 : 127)); r = VAL(SpvOpBitFieldInsert, u, r, VAL(SpvOpBitcast, u, x), UC(8 * k), UC(8)); } def(c, i, r); break; }
    case 222: { u32 all = arg_u(c, i, 2) & 1, x = VAL(SpvOpSelect, u, A(1), UC(1), UC(0)), r = x, sg = UC(SpvScopeSubgroup); spv_cap(M, SpvCapabilityGroupNonUniform); spv_cap(M, SpvCapabilityGroupNonUniformQuad); for (u32 k = 0; k < 3; k++) r = VAL(all ? SpvOpBitwiseAnd : SpvOpBitwiseOr, u, r, VAL(SpvOpGroupNonUniformQuadSwap, u, sg, x, UC(k))); def(c, i, to_bool(c, r)); break; }
    case 67: case 225: { operand(c, i, 9); Ref r = ref(c, i->v[1], false); if (r.r->r.cls != RES_UAV || is_buf(r.r)) bail(c, "textureStore trên tài nguyên không hợp"); int d = r.r->r.dim; u32 im = img_load(c, &r); u32 co = icoord(c, i, 2, space_dims(d) + is_array(d), 0); u32 tx;
        if (wide_image(r.r)) { u32 e[4], L = long_t(c, r.r); for (u32 k = 0; k < 2; k++) e[k] = undef(c, i->v[5 + k]) ? UC(0) : from_ty(c, i->v[5 + k], c->u32t); e[0] = VAL(SpvOpBitcast, L, vec_of(c, c->u32t, 2, e)); e[1] = e[2] = e[3] = e[0]; tx = vec_of(c, L, 4, e); }
        else tx = texel(c, i, 5, img_scalar(c, r.r));
        if (i->dx == 225) ST(SpvOpImageWrite, im, co, tx, SpvImageOperandsSampleMask, A(10)); else ST(SpvOpImageWrite, im, co, tx); break; }
    case 68: case 139: op_buffer_load(c, i); break;
    case 69: case 140: op_buffer_store(c, i); break;
    case 70: { bool dec = (i8)arg_u(c, i, 2) < 0; Ref r = ref(c, i->v[1], true); if (r.r->r.cls != RES_UAV) bail(c, "bộ đếm trên tài nguyên lạ"); u32 p; if (r.l.how == LOC_SET) p = VAL(SpvOpAccessChain, spv_ptr(M, SpvStorageClassStorageBuffer, u), r.ptr, UC(0), r.off ? r.off : UC(0)); else if (r.l.how == LOC_ADDR) p = word_ptr(c, &r, UC(0)); else bail(c, "bộ đếm nằm trong push constant");
        u32 v = VAL(dec ? SpvOpAtomicIDecrement : SpvOpAtomicIIncrement, u, p, UC(1), UC(0)); def(c, i, dec ? VAL(SpvOpISub, u, v, UC(1)) : v); break; } // giảm: Direct3D trả giá trị sau khi trừ
    case 71: def(c, i, const_num(c, i->ty, 1)); break;
    case 72: op_dimensions(c, i); break;
    case 78: case 79: op_atomic(c, i); break;
    case 80: { u32 k = arg_u(c, i, 1), sem = SpvMemorySemanticsAcquireReleaseMask, sc = k & 2 ? SpvScopeDevice : SpvScopeWorkgroup; if (k & 6) sem |= SpvMemorySemanticsUniformMemoryMask | SpvMemorySemanticsImageMemoryMask; if (k & 8) sem |= SpvMemorySemanticsWorkgroupMemoryMask; if (sem == SpvMemorySemanticsAcquireReleaseMask) sem |= SpvMemorySemanticsWorkgroupMemoryMask;
        if (c->stage != SH_CS && c->stage != SH_MS && c->stage != SH_AS) sem &= ~(u32)SpvMemorySemanticsWorkgroupMemoryMask;
        if (k & 1) ST(SpvOpControlBarrier, UC(SpvScopeWorkgroup), UC(sc), UC(sem)); else ST(SpvOpMemoryBarrier, UC(sc), UC(sem)); break; }
    case 81: { operand(c, i, 6); if (!grads(c)) { def(c, i, spv_f(M, 0)); break; } Ref x = ref(c, i->v[1], false), s = ref(c, i->v[2], false); if (is_buf(x.r) || x.r->r.cls != RES_SRV || s.r->r.cls != RES_SAMPLER || x.r->r.dim == DIM_TBUF) bail(c, "calculateLOD trên loại lạ"); spv_cap(M, SpvCapabilityImageQuery); u32 im = img_load(c, &x), sm = img_load(c, &s), co = fvec(c, i, 3, space_dims(x.r->r.dim)); def(c, i, VAL(SpvOpCompositeExtract, c->f32t, VAL(SpvOpImageQueryLod, spv_vec(M, c->f32t, 2), VAL(SpvOpSampledImage, SPV_TYPE(M, SpvOpTypeSampledImage, x.r->elem), im, sm), co), arg_u(c, i, 6) & 1 ? 0 : 1)); break; }
    case 82: { u32 k = A(1), a = label(c), b = label(c); ST(SpvOpSelectionMerge, b, 0); ST(SpvOpBranchConditional, k, a, b); at_label(c, a); if (c->o->demote) { spv_cap(M, SpvCapabilityDemoteToHelperInvocation); spv_op(M, SPV_CODE, SpvOpDemoteToHelperInvocation, 0, NULL); br(c, b); } else spv_op(M, SPV_CODE, SpvOpKill, 0, NULL); at_label(c, b); break; }
    case 83: case 84: case 85: case 86: { static const u16 d[4] = { SpvOpDPdxCoarse, SpvOpDPdyCoarse, SpvOpDPdxFine, SpvOpDPdyFine }; if (!grads(c)) { def(c, i, const_num(c, i->ty, 0)); break; } spv_cap(M, SpvCapabilityDerivativeControl); operand(c, i, 1); def(c, i, to_ty(c, VAL(d[i->dx - 83], c->f32t, from_ty(c, i->v[1], c->f32t)), c->f32t, i->ty)); break; }
    case 87: case 88: case 89: { u32 id = arg_u(c, i, 1), row = arg_u(c, i, 2), col = arg_u(c, i, 3), et; Sig *s = sig_find(c, S_IN, id); if (row >= s->rows || col >= s->cols || c->stage != SH_PS || s->kind == 13) bail(c, "nội suy lại ngoài biên"); u32 p = sig_ptr(c, S_IN, s, row, col, 0, &et); if (et != c->f32t || s->interp == 1) { def(c, i, cast_to(c, VAL(SpvOpLoad, et, p), et, t)); break; } spv_cap(M, SpvCapabilityInterpolationFunction);
        if (i->dx == 89) def(c, i, GLSL(GLSLstd450InterpolateAtCentroid, t, p)); else if (i->dx == 88) def(c, i, GLSL(GLSLstd450InterpolateAtSample, t, p, A(4))); else { u32 x = VAL(SpvOpConvertSToF, t, A(4)), y = VAL(SpvOpConvertSToF, t, A(5)), k = spv_f(M, 1 / 16.f), e[2] = { VAL(SpvOpFMul, t, x, k), VAL(SpvOpFMul, t, y, k) }; def(c, i, GLSL(GLSLstd450InterpolateAtOffset, t, p, vec_of(c, t, 2, e))); } break; }
    case 90: spv_cap(M, SpvCapabilitySampleRateShading); c->out->sample_rate = true; def(c, i, bi_load(c, SpvBuiltInSampleId)); break;
    case 92: spv_cap(M, SpvCapabilityFragmentFullyCoveredEXT); spv_ext(M, "SPV_EXT_fragment_fully_covered"); def(c, i, VAL(SpvOpSelect, u, VAL(SpvOpLoad, c->boolt, builtin(c, SpvBuiltInFullyCoveredEXT, c->boolt, SpvStorageClassInput)), UC(1), UC(0))); break;
    case 91: { u32 v = builtin(c, SpvBuiltInSampleMask, SPV_TYPE(M, SpvOpTypeArray, u, UC(1)), SpvStorageClassInput), m = VAL(SpvOpLoad, u, VAL(SpvOpAccessChain, spv_ptr(M, SpvStorageClassInput, u), v, UC(0))); def(c, i, m); break; }
    case 93: def(c, i, bi_comp(c, SpvBuiltInGlobalInvocationId, arg_u(c, i, 1))); break; case 94: def(c, i, bi_comp(c, SpvBuiltInWorkgroupId, arg_u(c, i, 1))); break; case 95: def(c, i, bi_comp(c, SpvBuiltInLocalInvocationId, arg_u(c, i, 1))); break; case 96: def(c, i, bi_load(c, SpvBuiltInLocalInvocationIndex)); break;
    case 97: emit_vertex(c, i, true, false); break; case 98: emit_vertex(c, i, false, true); break; case 99: emit_vertex(c, i, true, true); break;
    case 100: case 107: def(c, i, bi_load(c, SpvBuiltInInvocationId)); break;
    case 101: { u32 x = A(1), y = A(2); def(c, i, VAL(SpvOpBitcast, t, VAL(SpvOpCompositeConstruct, spv_vec(M, u, 2), x, y))); break; }
    case 102: { u32 p = VAL(SpvOpBitcast, spv_vec(M, u, 2), A(1)); defc(c, i, 0, VAL(SpvOpCompositeExtract, u, p, 0)); defc(c, i, 1, VAL(SpvOpCompositeExtract, u, p, 1)); break; }
    case 103: operand(c, i, 4); if (c->stage != SH_HS) bail(c, "loadOutputControlPoint ngoài hull shader"); def(c, i, sig_read(c, S_OUT, arg_u(c, i, 1), i->v[2], arg_u(c, i, 3), val(c, i->v[4]), i->ty)); break;
    case 104: operand(c, i, 3); def(c, i, sig_read(c, S_PC, arg_u(c, i, 1), i->v[2], arg_u(c, i, 3), 0, i->ty)); break;
    case 105: { u32 k = arg_u(c, i, 1); if (k > 2 || c->stage != SH_DS) bail(c, "domainLocation ngoài biên"); u32 v = builtin(c, SpvBuiltInTessCoord, spv_vec(M, c->f32t, 3), SpvStorageClassInput); def(c, i, VAL(SpvOpLoad, c->f32t, VAL(SpvOpAccessChain, spv_ptr(M, SpvStorageClassInput, c->f32t), v, UC(k)))); break; }
    case 106: operand(c, i, 4); if (c->stage != SH_HS) bail(c, "storePatchConstant ngoài hull shader"); sig_write(c, S_PC, arg_u(c, i, 1), i->v[2], arg_u(c, i, 3), i->v[4]); break;
    case 108: if (c->stage == SH_PS) spv_cap(M, SpvCapabilityGeometry); def(c, i, bi_load(c, SpvBuiltInPrimitiveId)); break;
    case 110 ... 123: case 135: case 136: op_wave(c, i); break;
    case 126: case 127: case 128: case 129: case 124: case 125: def(c, i, cast_to(c, A(1), sty(c, c->val[i->v[1]].ty, 0), t)); break;
    case 130: { u32 e[2] = { A(1), spv_f(M, 0) }; def(c, i, GLSL(GLSLstd450PackHalf2x16, u, vec_of(c, c->f32t, 2, e))); break; }
    case 131: def(c, i, VAL(SpvOpCompositeExtract, c->f32t, GLSL(GLSLstd450UnpackHalf2x16, spv_vec(M, c->f32t, 2), A(1)), 0)); break;
    case 132: def(c, i, VAL(SpvOpFConvert, t, A(1))); break; case 133: def(c, i, VAL(SpvOpConvertFToS, t, A(1))); break; case 134: def(c, i, VAL(SpvOpConvertFToU, t, A(1))); break;
    case 138: if (c->o->spec[6] & 1) { spv_cap(M, SpvCapabilityMultiView); def(c, i, bi_load(c, SpvBuiltInViewIndex)); } else def(c, i, UC(0)); break; // ViewID: nơi gọi vẽ bằng multiview thì bật spec[6], không thì luôn là view 0
    case 163: case 164: { u32 a = A(1), x = A(2), y = A(3), it = i->dx == 163 ? c->i32t : u; for (u32 k = 0; k < 4; k++) { u32 p = VAL(i->dx == 163 ? SpvOpBitFieldSExtract : SpvOpBitFieldUExtract, it, cast_to(c, x, u, it), UC(8 * k), UC(8)), q = VAL(i->dx == 163 ? SpvOpBitFieldSExtract : SpvOpBitFieldUExtract, it, cast_to(c, y, u, it), UC(8 * k), UC(8)); a = VAL(SpvOpIAdd, u, a, VAL(SpvOpIMul, u, p, q)); } def(c, i, a); break; }
    case 221: if (!c->o->demote) { def(c, i, VAL(SpvOpLoad, c->boolt, builtin(c, SpvBuiltInHelperInvocation, c->boolt, SpvStorageClassInput))); break; } spv_cap(M, SpvCapabilityDemoteToHelperInvocation); spv_ext(M, "SPV_EXT_demote_to_helper_invocation"); { u32 id = spv_id(M); SPV_OP(M, SPV_CODE, SpvOpIsHelperInvocationEXT, c->boolt, id); def(c, i, id); } break;
    default: bail(c, i->dx >= 141 && i->dx <= 161 ? "ray tracing chưa hỗ trợ (dx.op %d)" : i->dx >= 168 && i->dx <= 173 ? "mesh shader chưa hỗ trợ (dx.op %d)" : "dx.op %d chưa hỗ trợ", i->dx);
    }
}

// ---- lệnh LLVM ----
static void emit_inst(C *c, const Inst *i) {
    if (i->dx >= 0) { emit_dx(c, i); return; }
    switch (i->op) {
    case 0: case 43: case 48: case 19: break;
    case 2: {
        bool in = is_int(c, i->ty), b1 = in && width(c, i->ty) == 1; u32 t = sty(c, i->ty, 0), x = val(c, i->v[0]), y = val(c, i->v[1]);
        if (type_at(c, i->ty)->k != TY_INT && type_at(c, i->ty)->k != TY_FP) bail(c, "phép tính sai kiểu");
        static const u16 io[13] = { SpvOpIAdd, SpvOpISub, SpvOpIMul, SpvOpUDiv, SpvOpSDiv, SpvOpUMod, SpvOpSRem, SpvOpShiftLeftLogical, SpvOpShiftRightLogical, SpvOpShiftRightArithmetic, SpvOpBitwiseAnd, SpvOpBitwiseOr, SpvOpBitwiseXor }, fo[7] = { SpvOpFAdd, SpvOpFSub, SpvOpFMul, 0, SpvOpFDiv, 0, SpvOpFRem }, bo[13] = { SpvOpLogicalNotEqual, SpvOpLogicalNotEqual, SpvOpLogicalAnd, 0, 0, 0, 0, 0, 0, 0, SpvOpLogicalAnd, SpvOpLogicalOr, SpvOpLogicalNotEqual };
        int op = i->sub > 12 ? 0 : b1 ? bo[i->sub] : in ? io[i->sub] : i->sub < 7 ? fo[i->sub] : 0; if (!op) bail(c, "phép tính %u chưa hỗ trợ", i->sub);
        if (in && (op == SpvOpUDiv || op == SpvOpUMod)) { u64 k; if (!idx_const(c, i->v[1], &k) || !k) { u32 z = VAL(SpvOpIEqual, c->boolt, y, const_num(c, i->ty, 0)); u32 d = VAL(SpvOpSelect, t, z, const_num(c, i->ty, 1), y); def(c, i, VAL(SpvOpSelect, t, z, const_num(c, i->ty, ~0ull), VAL(op, t, x, d))); break; } } // chia cho 0: Direct3D trả toàn bit 1
        u32 r = VAL(op, t, x, y); if (!in && !(i->flags & 1) && op != SpvOpFRem) SPV_DECO(M, r, SpvDecorationNoContraction); def(c, i, r); break; }
    case 3: {
        if (i->sub == 11 && type_at(c, i->ty)->k == TY_PTR) break; // con trỏ: xem pointer
        u32 from = c->val[i->v[0]].ty, a = width(c, from), b = width(c, i->ty), x, t, st; if (!a || !b) bail(c, "ép kiểu con trỏ chưa hỗ trợ"); x = val(c, i->v[0]); t = sty(c, i->ty, 0); st = sty(c, from, 0); u32 r = x; bool w16 = a == 16 && c->native16;
        switch (i->sub) {
        case 0: if (b == 1) r = a == 64 ? VAL(SpvOpINotEqual, c->boolt, VAL(SpvOpBitwiseAnd, st, x, const_num(c, from, 1)), const_num(c, from, 0)) : to_bool(c, VAL(SpvOpBitwiseAnd, c->u32t, w16 ? VAL(SpvOpUConvert, c->u32t, x) : x, UC(1))); else if (st != t) r = VAL(SpvOpUConvert, t, x); break;
        case 1: if (a == 1) r = VAL(SpvOpSelect, t, x, const_num(c, i->ty, 1), const_num(c, i->ty, 0)); else { if (a < 32 && !w16) r = VAL(SpvOpBitwiseAnd, st, x, UC((1u << a) - 1)); if (st != t) r = VAL(SpvOpUConvert, t, r); } break;
        case 2: if (a == 1) r = VAL(SpvOpSelect, t, x, const_num(c, i->ty, ~0ull), const_num(c, i->ty, 0)); else { if (a < 32 && !w16) r = VAL(SpvOpShiftRightArithmetic, st, VAL(SpvOpShiftLeftLogical, st, x, UC(32 - a)), UC(32 - a)); if (st != t) r = VAL(SpvOpSConvert, t, r); } break;
        case 3: case 4: if (b == 1) r = to_bool(c, VAL(SpvOpConvertFToU, c->u32t, x)); else r = VAL(i->sub == 3 ? SpvOpConvertFToU : SpvOpConvertFToS, t, x); break;
        case 5: case 6: if (a == 1) x = VAL(SpvOpSelect, c->u32t, x, UC(i->sub == 5 ? 1 : ~0u), UC(0)); else if (a < 32 && !w16) x = i->sub == 5 ? VAL(SpvOpBitwiseAnd, st, x, UC((1u << a) - 1)) : VAL(SpvOpShiftRightArithmetic, st, VAL(SpvOpShiftLeftLogical, st, x, UC(32 - a)), UC(32 - a)); r = VAL(i->sub == 5 ? SpvOpConvertUToF : SpvOpConvertSToF, t, x); break;
        case 7: case 8: if (st != t) r = VAL(SpvOpFConvert, t, x); break;
        case 11: if ((a <= 32) != (b <= 32) || (a == 1) != (b == 1) || (a == 16 && st != t && !w16) || (a == 16) != (b == 16)) bail(c, "bitcast %u sang %u bit chưa hỗ trợ", a, b); r = cast_to(c, x, st, t); break;
        default: bail(c, "phép ép kiểu %u chưa hỗ trợ", i->sub);
        }
        def(c, i, r); break; }
    case 29: { const Ty *t = type_at(c, i->ty); if (t->k != TY_INT && t->k != TY_FP) bail(c, "select trên con trỏ hay handle"); u32 k = val(c, i->v[0]), x = val(c, i->v[1]), y = val(c, i->v[2]); def(c, i, VAL(SpvOpSelect, sty(c, i->ty, 0), k, x, y)); break; }
    case 26: { if (i->nl != 1 || !type_at(c, c->val[i->v[0]].ty)->n) bail(c, "extractvalue lồng chưa hỗ trợ"); def(c, i, valc(c, i->v[0], i->l[0])); break; }
    case 28: {
        u32 ty = c->val[i->v[0]].ty, x = val(c, i->v[0]), y = val(c, i->v[1]), p = i->sub, b = c->boolt, r;
        if (p < 32) { static const u16 f[16] = { 0, SpvOpFOrdEqual, SpvOpFOrdGreaterThan, SpvOpFOrdGreaterThanEqual, SpvOpFOrdLessThan, SpvOpFOrdLessThanEqual, SpvOpFOrdNotEqual, 0, 0, SpvOpFUnordEqual, SpvOpFUnordGreaterThan, SpvOpFUnordGreaterThanEqual, SpvOpFUnordLessThan, SpvOpFUnordLessThanEqual, SpvOpFUnordNotEqual, 0 }; if (p > 15 || is_int(c, ty)) bail(c, "phép so sánh lạ");
            if (f[p]) r = VAL(f[p], b, x, y); else if (p == 0 || p == 15) r = spv_unique(M, p ? SpvOpConstantTrue : SpvOpConstantFalse, true, 1, &b); else { r = VAL(SpvOpLogicalOr, b, VAL(SpvOpIsNan, b, x), VAL(SpvOpIsNan, b, y)); if (p == 7) r = VAL(SpvOpLogicalNot, b, r); } }
        else { static const u16 n[10] = { SpvOpIEqual, SpvOpINotEqual, SpvOpUGreaterThan, SpvOpUGreaterThanEqual, SpvOpULessThan, SpvOpULessThanEqual, SpvOpSGreaterThan, SpvOpSGreaterThanEqual, SpvOpSLessThan, SpvOpSLessThanEqual }; if (p > 41 || !is_int(c, ty)) bail(c, "phép so sánh lạ");
            if (width(c, ty) == 1) { if (p > 33) bail(c, "so sánh lớn bé trên bool"); r = VAL(p == 32 ? SpvOpLogicalEqual : SpvOpLogicalNotEqual, b, x, y); } else r = VAL(n[p - 32], b, x, y); }
        def(c, i, r); break; }
    case 20: { Ptr p = pointer(c, i->v[0], 0); u32 st = sty(c, p.ty, 0), t = sty(c, i->ty, 0); const Ty *q = type_at(c, i->ty); if (q->k != TY_INT && q->k != TY_FP) bail(c, "load cả mảng hay struct chưa hỗ trợ"); u32 x = VAL(SpvOpLoad, st, p.id); def(c, i, cast_to(c, x, st, t)); break; }
    case 44: { Ptr p = pointer(c, i->v[0], 0); u32 st = sty(c, p.ty, 0), ty = c->val[i->v[1]].ty; const Ty *q = type_at(c, ty); if (q->k != TY_INT && q->k != TY_FP) bail(c, "store cả mảng hay struct chưa hỗ trợ"); if (c->val[i->v[0]].k == VK_GLOBAL && c->val[i->v[0]].constant) bail(c, "ghi vào hằng"); ST(SpvOpStore, p.id, cast_to(c, val(c, i->v[1]), sty(c, ty, 0), st)); break; }
    case 38: { static const u16 ops[11] = { SpvOpAtomicExchange, SpvOpAtomicIAdd, SpvOpAtomicISub, SpvOpAtomicAnd, 0, SpvOpAtomicOr, SpvOpAtomicXor, SpvOpAtomicSMax, SpvOpAtomicSMin, SpvOpAtomicUMax, SpvOpAtomicUMin }; Ptr p = pointer(c, i->v[0], 0); u32 st = sty(c, p.ty, 0), t = sty(c, i->ty, 0); if (i->sub > 10 || !ops[i->sub] || p.sc != SpvStorageClassWorkgroup || (width(c, p.ty) != 32 && width(c, p.ty) != 64) || (!is_int(c, p.ty) && i->sub)) bail(c, "atomicrmw dạng này chưa hỗ trợ"); if (width(c, p.ty) == 64) spv_cap(M, SpvCapabilityInt64Atomics); def(c, i, cast_to(c, VAL(ops[i->sub], st, p.id, UC(SpvScopeWorkgroup), UC(0), cast_to(c, val(c, i->v[1]), t, st)), st, t)); break; }
    case 46: { Ptr p = pointer(c, i->v[0], 0); u32 st = sty(c, p.ty, 0); if (!is_int(c, p.ty) || width(c, p.ty) < 32 || p.sc != SpvStorageClassWorkgroup) bail(c, "cmpxchg dạng này chưa hỗ trợ"); if (width(c, p.ty) == 64) spv_cap(M, SpvCapabilityInt64Atomics); u32 k = val(c, i->v[1]), n = val(c, i->v[2]), r = VAL(SpvOpAtomicCompareExchange, st, p.id, UC(SpvScopeWorkgroup), UC(0), UC(0), n, k); defc(c, i, 0, r); defc(c, i, 1, VAL(SpvOpIEqual, c->boolt, r, k)); break; }
    case 36: ST(SpvOpMemoryBarrier, UC(SpvScopeWorkgroup), UC(SpvMemorySemanticsAcquireReleaseMask | SpvMemorySemanticsWorkgroupMemoryMask)); break;
    case 34: { Func *g = &c->fn[i->callee]; if (!g->id) g->id = spv_id(M); const Ty *ft = type_at(c, g->ty); u32 a[65], n = 0; a[n++] = g->id; if (i->nv > 64 || comps(c, ft->e[0]) > 1) bail(c, "gọi hàm dạng này chưa hỗ trợ"); for (u32 k = 0; k < i->nv; k++) a[n++] = val(c, i->v[k]); u32 rt = type_at(c, ft->e[0])->k == TY_VOID ? spv_void(M) : sty(c, ft->e[0], 0), r = spv_val(M, SpvOpFunctionCall, rt, (int)n, a); def(c, i, r); break; }
    default: bail(c, "lệnh LLVM %u chưa hỗ trợ", i->op);
    }
}

// ---- luồng điều khiển: đường có cấu trúc ----
// Mỗi khối ghi đúng một lần, theo cây dominator. Cạnh đi tới khối chưa ghi được ngay thì "rời": đích ghi vào biến sel, nhảy ra khối merge, và nơi gom (khối trội trực tiếp của đích) chọn đích theo sel.
// Đích chỉ có một thì không cần sel: các OpStore đã ghi đổi thành OpNop.
static void phi_stores(C *c, u32 from, u32 to) {
    c->bbnow = from; const Block *b = &c->f->b[to]; u32 n = 0, cap = 0, *ids = NULL;
    for (u32 k = b->first; k < b->end && c->in[k].op == 16; k++) { const Inst *p = &c->in[k]; u32 v = ~0u; for (u32 j = 0; j < p->nl; j++) if (p->l[j] == from) { v = p->v[j]; break; } if (v == ~0u) bail(c, "phi thiếu nhánh"); const Ty *t = type_at(c, p->ty); if (t->k != TY_INT && t->k != TY_FP) bail(c, "phi trên con trỏ hay handle"); PUSH(c, ids, n, cap) = undef(c, v) ? 0 : val(c, v); }
    for (u32 k = 0; k < n; k++) if (ids[k]) ST(SpvOpStore, c->val[c->in[b->first + k].val].phi, ids[k]);
}
static void block_body(C *c, u32 b) {
    const Block *x = &c->f->b[b]; c->bbnow = b;
    for (u32 k = x->first; k + 1 < x->end; k++) { const Inst *i = &c->in[k]; if (i->op == 16) { def(c, i, VAL(SpvOpLoad, sty(c, i->ty, 0), c->val[i->val].phi)); continue; } emit_inst(c, i); }
}
static void do_return(C *c, const Inst *t) { if (t->nv) ST(SpvOpReturnValue, val(c, t->v[0])); else spv_op(M, SPV_CODE, SpvOpReturn, 0, NULL); }
static void do_unreachable(C *c) { spv_op(M, SPV_CODE, SpvOpUnreachable, 0, NULL); }
static Exit *exit_add(C *c, Exit *s, u32 target, const u32 *pos, u32 n, bool pinned) {
    Exit *e = s; while (e && e->target != target) e = e->next; if (!e) { e = mem(c, sizeof *e); e->target = target; e->next = s; s = e; }
    for (u32 k = 0; k < n; k++) PUSH(c, e->pos, e->npos, e->cap) = pos[k];
    e->pinned |= pinned; return s;
}
static Exit *exit_join(C *c, Exit *a, Exit *b) { for (; b; b = b->next) a = exit_add(c, a, b->target, b->pos, b->npos, b->pinned); return a; }
static Exit *leave(C *c, u32 target) { u32 p = (u32)M->s[SPV_CODE].n; ST(SpvOpStore, c->selvar, UC(target)); return exit_add(c, NULL, target, &p, 1, false); }
static void erase(C *c, Exit *e) { if (!e->pinned) for (u32 k = 0; k < e->npos; k++) for (u32 j = 0; j < 3; j++) M->s[SPV_CODE].w[e->pos[k] + j] = 1u << 16 | SpvOpNop; }
static void pin(Exit *e) { for (; e; e = e->next) e->pinned = true; }
static Exit *drop(Exit *s, u32 target) { Exit **p = &s; while (*p && (*p)->target != target) p = &(*p)->next; if (*p) *p = (*p)->next; return s; }
static Exit *translate(C *c, u32 x, Loop *l);
static bool escapes(C *c, u32 t, const Loop *l) { return l && (t == l->header || !in_loop(c->f, l->header, t)); }
static Exit *jump(C *c, u32 from, u32 to, Loop *l) { // nhãn đang mở là cuối khối from. Trả tập đích còn treo; NULL nghĩa là nhãn đã đóng
    phi_stores(c, from, to); const Block *b = &c->f->b[to];
    if (l && to == l->header) { br(c, l->cont); return NULL; }
    if (l && !in_loop(c->f, l->header, to)) { l->exits = exit_join(c, l->exits, leave(c, to)); br(c, l->merge); return NULL; }
    if (b->idom == from && !b->merge && to != from) return translate(c, to, l);
    return leave(c, to);
}
static Exit *settle(C *c, Exit *p, Loop *l) { // đích treo sau một vòng lặp có thể là continue hay break của vòng ngoài
    for (Exit *e = p, *nx; e; e = nx) {
        nx = e->next; if (!escapes(c, e->target, l)) continue; bool head = e->target == l->header; u32 out = head ? l->cont : l->merge, sm = 0;
        if (p->next) { pin(p); u32 a = label(c); sm = label(c); u32 q = VAL(SpvOpIEqual, c->boolt, VAL(SpvOpLoad, c->u32t, c->selvar), UC(e->target)); ST(SpvOpSelectionMerge, sm, 0); ST(SpvOpBranchConditional, q, a, sm); at_label(c, a); } else if (head) erase(c, e);
        if (!head) l->exits = exit_add(c, l->exits, e->target, e->pos, e->npos, e->pinned);
        br(c, out); p = drop(p, e->target); if (sm) at_label(c, sm);
    }
    return p;
}
static Exit *gather(C *c, Exit *p, const u32 *list, u32 n, Loop *l) { // ghi các khối gom, theo RPO
    for (u32 k = 0; k < n; k++) {
        u32 j = list[k]; Exit *e = p; while (e && e->target != j) e = e->next; if (!e) continue;
        if (!p->next) { erase(c, e); p = translate(c, j, l); continue; }
        pin(p); u32 a = label(c), sm = label(c), q = VAL(SpvOpIEqual, c->boolt, VAL(SpvOpLoad, c->u32t, c->selvar), UC(j)); ST(SpvOpSelectionMerge, sm, 0); ST(SpvOpBranchConditional, q, a, sm);
        at_label(c, a); p = drop(p, j); Exit *z = translate(c, j, l); if (z) br(c, sm); at_label(c, sm); p = exit_join(c, p, z); pin(p);
    }
    return p;
}
static bool quick(C *c, u32 from, u32 t, const Loop *l) { const Block *b = &c->f->b[t]; if (escapes(c, t, l)) return true; const Inst *i = &c->in[b->end - 1]; return b->idom == from && !b->merge && (i->op == 10 || i->op == 15); }
static Exit *tree(C *c, u32 x, Loop *l) {
    Func *f = c->f; const Block *b = &f->b[x]; const Inst *t = &c->in[b->end - 1]; Exit *p = NULL; block_body(c, x);
    if (t->op == 10) do_return(c, t); else if (t->op == 15) do_unreachable(c);
    else if (b->nsucc == 1) p = jump(c, x, b->succ[0], l);
    else if (t->op == 11) {
        u32 k = val(c, t->v[0]), y[2] = { t->l[0], t->l[1] }, lb[2] = { label(c), label(c) }, sm = label(c), at = (u32)M->s[SPV_CODE].n + 1; ST(SpvOpSelectionMerge, sm, 0); ST(SpvOpBranchConditional, k, lb[0], lb[1]);
        int a = !quick(c, x, y[0], l) && quick(c, x, y[1], l); at_label(c, lb[a]); Exit *q = jump(c, x, y[a], l);
        if (!q) { M->s[SPV_CODE].w[at] = lb[!a]; at_label(c, lb[!a]); p = jump(c, x, y[!a], l); } // nhánh kia không quay lại: phần còn lại đi thẳng, không lồng thêm
        else { br(c, sm); at_label(c, lb[!a]); Exit *r = jump(c, x, y[!a], l); if (r) br(c, sm); at_label(c, sm); p = exit_join(c, q, r); }
    } else {
        u32 sm = label(c), n = b->nsucc, *lb = mem(c, n * 4ul), *of = mem(c, f->nb * 4ul); for (u32 k = 0; k < n; k++) { lb[k] = label(c); of[b->succ[k]] = lb[k]; }
        u32 cv = val(c, t->v[0]), wide = width(c, c->val[t->v[0]].ty) == 64; if (wide || t->nv > 16000) bail(c, "switch dạng này chưa hỗ trợ"); ST(SpvOpSelectionMerge, sm, 0); u32 *w = mem(c, t->nv * 8ul + 8), m = 0; w[m++] = cv; w[m++] = of[t->l[0]];
        for (u32 k = 1; k < t->nv; k++) { u64 u; if (!const_u(&c->val[t->v[k]], &u)) bail(c, "nhãn switch phải là hằng"); w[m++] = (u32)u; w[m++] = of[t->l[k]]; } spv_op(M, SPV_CODE, SpvOpSwitch, (int)m, w);
        for (u32 k = 0; k < n; k++) { at_label(c, lb[k]); Exit *q = jump(c, x, b->succ[k], l); if (q) br(c, sm); p = exit_join(c, p, q); }
        at_label(c, sm); if (!p) do_unreachable(c);
    }
    u32 n = 0; for (u32 k = b->kid; k != ~0u; k = f->b[k].sib) if (f->b[k].merge && !(l && !in_loop(f, l->header, k))) n++;
    if (n) { u32 *list = mem(c, n * 4ul), m = 0; for (u32 k = b->kid; k != ~0u; k = f->b[k].sib) if (f->b[k].merge && !(l && !in_loop(f, l->header, k))) list[m++] = k; p = gather(c, p, list, n, l); }
    return p;
}
static Exit *translate(C *c, u32 x, Loop *l) {
    Func *f = c->f; if (f->b[x].done || ++c->depth > 4000) bail(c, "luồng điều khiển quá sâu"); f->b[x].done = true; Exit *p;
    if (!f->b[x].header) p = tree(c, x, l);
    else {
        Loop n = { x, label(c), label(c), NULL }; u32 hdr = label(c), body = label(c); br(c, hdr); at_label(c, hdr); ST(SpvOpLoopMerge, n.merge, n.cont, 0); br(c, body); at_label(c, body);
        if (tree(c, x, &n)) bail(c, "vòng lặp không khép kín");
        at_label(c, n.cont); br(c, hdr); at_label(c, n.merge); p = n.exits; if (!p) do_unreachable(c);
        u32 cnt = 0, cap = 0, *list = NULL; for (u32 k = f->b[x].rpo + 1; p && k < f->nrpo; k++) { u32 y = f->rpo[k]; if (f->b[y].tin > f->b[x].tout) continue; if (f->b[y].tin > f->b[x].tin && !in_loop(f, x, y) && in_loop(f, x, f->b[y].idom)) PUSH(c, list, cnt, cap) = y; }
        p = settle(c, gather(c, settle(c, p, l), list, cnt, l), l);
    }
    c->depth--; return p;
}

// ---- luồng điều khiển: đường dự phòng, đúng với mọi CFG ----
static void dispatcher(C *c) { // vòng lặp + switch trên số khối; mọi giá trị qua khối nằm trong biến
    Func *f = c->f; u32 hdr = label(c), cont = label(c), end = label(c), sw = label(c), sm = label(c), bad = label(c), n = f->nrpo; ST(SpvOpStore, c->selvar, UC(0)); br(c, hdr); at_label(c, hdr); ST(SpvOpLoopMerge, end, cont, 0); br(c, sw); at_label(c, sw);
    if (n > 16000) bail(c, "quá nhiều khối");
    u32 *w = mem(c, n * 8ul + 16), m = 0; w[m++] = VAL(SpvOpLoad, c->u32t, c->selvar); w[m++] = bad; for (u32 k = 0; k < n; k++) { u32 b = f->rpo[k]; f->b[b].label = label(c); w[m++] = b; w[m++] = f->b[b].label; }
    ST(SpvOpSelectionMerge, sm, 0); spv_op(M, SPV_CODE, SpvOpSwitch, (int)m, w); at_label(c, bad); do_unreachable(c);
    for (u32 k = 0; k < n; k++) { u32 x = f->rpo[k]; const Block *b = &f->b[x]; const Inst *t = &c->in[b->end - 1]; at_label(c, b->label); block_body(c, x);
        if (t->op == 10) { do_return(c, t); continue; } if (t->op == 15) { do_unreachable(c); continue; }
        for (u32 j = 0; j < b->nsucc; j++) phi_stores(c, x, b->succ[j]); // biến phi chỉ được đọc ngay khi vào khối của nó, nên ghi cho cả nhánh không đi là vô hại
        u32 to = UC(t->l[0]); if (t->op == 11 && t->nl == 2) to = VAL(SpvOpSelect, c->u32t, val(c, t->v[0]), to, UC(t->l[1])); else if (t->op == 12) { u32 v = val(c, t->v[0]), ty = c->val[t->v[0]].ty; for (u32 j = 1; j < t->nv; j++) to = VAL(SpvOpSelect, c->u32t, VAL(SpvOpIEqual, c->boolt, v, const_any(c, t->v[j], 0)), UC(t->l[j]), to); (void)ty; }
        ST(SpvOpStore, c->selvar, to); br(c, sm); }
    at_label(c, sm); br(c, cont); at_label(c, cont); br(c, hdr); at_label(c, end); do_unreachable(c);
}

// ---- hàm ----
static void use(C *c, u32 v, u32 bb, u32 comp) { // đánh dấu giá trị sống qua khối; đi xuyên con trỏ và handle
    for (int d = 0; d < 40; d++) {
        const Inst *i = def_of(c, v); if (!i) return; Val *x = &c->val[v];
        if (!clear_inst(i)) { if (i->op == 19) return; if (type_at(c, x->ty)->k == TY_STRUCT) x->phi |= comp < 32 ? 1u << comp : ~0u; if (needs_var(c, x->bb, bb)) for (u32 k = 0; k < x->nc; k++) if (comp == k || comp >= x->nc || x->nc == 1) x->vars[k] = 1; return; }
        u32 nextv = ~0u; for (u32 k = 0; k < i->nv; k++) { const Inst *j = def_of(c, i->v[k]); if (!j) continue; if (clear_inst(j) || j->op == 19 || (i->dx == 160 && j->op == 20)) { if (nextv != ~0u) bail(c, "con trỏ lồng con trỏ"); nextv = i->v[k]; } else use(c, i->v[k], bb, 99); }
        if (nextv == ~0u) return;
        v = nextv;
    }
    bail(c, "chuỗi con trỏ quá dài");
}
static void check_calls(C *c, u32 fi, int depth) { // SPIR-V cấm đệ quy
    Func *f = &c->fn[fi]; if (f->state == 2) return; if (f->state == 1 || depth > 32) bail(c, "hàm gọi đệ quy"); if (!f->parsed) bail(c, "hàm không có thân"); f->state = 1;
    u32 end = c->nin; for (u32 k = 0; k < c->nfn; k++) if (c->fn[k].parsed && c->fn[k].ibase > f->ibase && c->fn[k].ibase < end) end = c->fn[k].ibase;
    for (u32 k = f->ibase; k < end; k++) if (c->in[k].op == 34 && c->in[k].dx < 0) check_calls(c, c->in[k].callee, depth + 1);
    f->state = 2;
}
static void emit_function(C *c, u32 fi) {
    Func *f = c->f = &c->fn[fi]; build_cfg(c, f); u32 dom = 0; { u32 *d = mem(c, f->nb * 4ul + 4); for (u32 k = 1; k < f->nrpo; k++) { u32 x = f->rpo[k]; d[x] = d[f->b[x].idom == ~0u ? 0 : f->b[x].idom] + 1; if (d[x] > dom) dom = d[x]; } }
    c->dispatch = !f->reducible || dom > 600 || c->bad; c->depth = 0; if (!f->id) f->id = spv_id(M);
    for (u32 q = 0; q < f->nrpo; q++) { u32 b = f->rpo[q]; for (u32 k = f->b[b].first; k < f->b[b].end; k++) { const Inst *i = &c->in[k]; if (clear_inst(i) || i->op == 0) continue; if (i->op == 16) { for (u32 j = 0; j < i->nv; j++) if (f->b[i->l[j]].rpo != ~0u) use(c, i->v[j], i->l[j], 99); continue; } for (u32 j = 0; j < i->nv; j++) use(c, i->v[j], b, i->op == 26 && i->nl == 1 ? i->l[0] : 99); } }
    const Ty ft = *type_at(c, f->ty); u32 rt = type_at(c, ft.e[0])->k == TY_VOID ? spv_void(M) : sty(c, ft.e[0], 0), pt[65] = { rt }; if (f->nargs > 64) bail(c, "hàm quá nhiều tham số"); for (u32 k = 0; k < f->nargs; k++) { const Ty *a = type_at(c, ft.e[k + 1]); if (a->k != TY_INT && a->k != TY_FP) bail(c, "tham số hàm dạng này chưa hỗ trợ"); pt[k + 1] = sty(c, ft.e[k + 1], 0); }
    ST(SpvOpFunction, rt, f->id, 0, spv_unique(M, SpvOpTypeFunction, false, (int)f->nargs + 1, pt));
    for (u32 k = 0; k < f->nargs; k++) { u32 id = spv_id(M); ST(SpvOpFunctionParameter, pt[k + 1], id); c->val[f->vbase + k].ids[0] = id; }
    at_label(c, label(c)); c->selvar = spv_id(M); ST(SpvOpVariable, spv_ptr(M, SpvStorageClassFunction, c->u32t), c->selvar, SpvStorageClassFunction);
    #define FVAR(t) ({ u32 t_ = (t), id_ = spv_id(M); ST(SpvOpVariable, spv_ptr(M, SpvStorageClassFunction, t_), id_, SpvStorageClassFunction); id_; })
    for (u32 q = 0; q < f->nrpo; q++) { const Block *b = &f->b[f->rpo[q]]; for (u32 k = b->first; k < b->end; k++) { const Inst *i = &c->in[k]; if (i->val == ~0u || clear_inst(i)) continue; Val *x = &c->val[i->val];
        if (i->op == 19) { x->ids[0] = FVAR(sty(c, i->l[0], 0)); continue; } const Ty *t = type_at(c, i->ty); if (i->op == 16) { if (t->k != TY_INT && t->k != TY_FP) bail(c, "phi trên con trỏ hay handle"); x->phi = FVAR(sty(c, i->ty, 0)); }
        for (u32 j = 0; j < x->nc; j++) if (x->vars[j]) x->vars[j] = FVAR(sty(c, t->k == TY_STRUCT ? t->e[j] : i->ty, 0)); } }
    if (c->dispatch) dispatcher(c); else if (translate(c, 0, NULL)) bail(c, "luồng điều khiển không khép kín");
    spv_op(M, SPV_CODE, SpvOpFunctionEnd, 0, NULL); f->state = 3;
}

// ---- cả shader ----
static const u8 *chunk(const u8 *b, size_t n, const char *tag, u32 *len) {
    u32 v[8]; if (!b || n < 32 || memcmp(b, "DXBC", 4)) return NULL; memcpy(v, b, 32); if (v[6] < n) n = v[6]; if (v[7] > (n - 32) / 4) return NULL;
    for (u32 k = 0; k < v[7]; k++) { u32 o, s; memcpy(&o, b + 32 + 4 * k, 4); if (o > n || n - o < 8) continue; memcpy(&s, b + o + 4, 4); if (s > n - o - 8) continue; if (!memcmp(b + o, tag, 4)) { *len = s; return b + o + 8; } }
    return NULL;
}
static void open_container(C *c, const void *blob, size_t size) {
    u32 n, v[6]; const u8 *p = chunk(blob, size, "DXIL", &n); if (!p) bail(c, "không có đoạn DXIL"); if (n < 24) bail(c, "đoạn DXIL quá ngắn"); memcpy(v, p, 24);
    static const i8 st[16] = { SH_PS, SH_VS, SH_GS, SH_HS, SH_DS, SH_CS, -1, -1, -1, -1, -1, -1, -1, SH_MS, SH_AS, -1 }; u32 kind = v[0] >> 16; if (kind == 6) { if (!c->pick) bail(c, "thư viện shader (lib_6_x): phải nói rõ điểm vào, và ray tracing hay work graph thì chưa hỗ trợ"); c->lib = true; kind = 5; } // tầng thật đọc từ metadata của điểm vào
    if (kind > 15 || st[kind] < 0) bail(c, "loại chương trình DXIL %u chưa hỗ trợ", kind);
    c->stage = st[kind]; c->sm_minor = v[0] & 15;
    if (v[2] != 0x4C495844) bail(c, "đầu chương trình DXIL hỏng");
    if (v[4] > n - 8 || v[5] > n - 8 - v[4] || v[5] < 8) bail(c, "độ dài bitcode hỏng");
    c->p = p + 8 + v[4]; c->bits = (u64)(v[5] & ~3u) * 8; if (memcmp(c->p, "BC\xC0\xDE", 4)) bail(c, "thiếu dấu bitcode"); c->at = 32; c->limit = (64ul << 20) + size * 64;
}
static void pick_entry(C *c) { // thư viện: tìm điểm vào theo tên, và tầng của nó (nhãn 8)
    static const i8 st[16] = { SH_PS, SH_VS, SH_GS, SH_HS, SH_DS, SH_CS, -1, -1, -1, -1, -1, -1, -1, SH_MS, SH_AS, -1 };
    for (u32 j = 0; j < c->nents; j++) {
        const Md *e = md_at(c, c->ents[j]); if (e->k != 3 || e->n < 5) continue;
        const Md *nm = md_kid(c, e, 1), *pr = md_kid(c, e, 4); const char *text = nm->k == 1 ? nm->s : NULL; if (!text || strcmp(text, c->pick)) continue;
        u32 kind = 15; for (u32 k = 0; pr->k == 3 && k + 1 < pr->n; k += 2) if (md_num(c, pr, k, 99) == 8) kind = (u32)md_num(c, pr, k + 1, 15);
        if (kind > 15 || st[kind] < 0) bail(c, "điểm vào %.40s là shader ray tracing hay work graph (loại %u), chưa hỗ trợ", c->pick, kind);
        c->stage = c->out->stage = st[kind]; c->md_entry = c->ents[j]; return;
    }
    bail(c, "thư viện không có điểm vào %.40s", c->pick);
}
static void state(C *c) { // metadata của điểm vào
    Shader *o = c->out; if (c->lib) pick_entry(c);
    const Md *l = md_at(c, c->md_entry), *e = l; if (e->k != 3) bail(c, "thiếu dx.entryPoints");
    const Md *fnm = md_kid(c, e, 0), *sg = md_kid(c, e, 2), *rs = md_kid(c, e, 3), *pr = md_kid(c, e, 4); if (fnm->k != 2 || fnm->v >= c->nmod || c->val[fnm->v].k != VK_FUNC) bail(c, "điểm vào hỏng"); c->entry = (u32)c->val[fnm->v].u; c->patch_fn = ~0u;
    for (u32 k = 0; k + 1 < pr->n && pr->k == 3; k += 2) {
        u64 tag = md_num(c, pr, k, 99); const Md *v = md_kid(c, pr, k + 1);
        if (tag == 0) c->flags = md_int(c, v, 0);
        else if (tag == 1) { o->gs_in = (u32)md_num(c, v, 0, 3); o->gs_max = (u32)md_num(c, v, 1, 0); o->gs_out = (u32)md_num(c, v, 3, 5); o->cp_out = (u32)md_num(c, v, 4, 1); }
        else if (tag == 2) { o->domain = (u32)md_num(c, v, 0, 0); o->cp_in = (u32)md_num(c, v, 1, 0); }
        else if (tag == 3) { const Md *f = md_kid(c, v, 0); if (f->k == 2 && f->v < c->nmod && c->val[f->v].k == VK_FUNC) c->patch_fn = (u32)c->val[f->v].u; o->cp_in = (u32)md_num(c, v, 1, 0); o->cp_out = (u32)md_num(c, v, 2, 0); o->domain = (u32)md_num(c, v, 3, 0); o->partition = (u32)md_num(c, v, 4, 1); o->out_prim = (u32)md_num(c, v, 5, 3); }
        else if (tag == 9 || tag == 10) { const Md *g = md_kid(c, v, 0); for (u32 j = 0; j < 3; j++) o->local[j] = (u32)md_num(c, g, j, 1); if (tag == 9) { c->mesh_v = (u32)md_num(c, v, 1, 0); c->mesh_p = (u32)md_num(c, v, 2, 0); o->gs_out = (u32)md_num(c, v, 3, 2); o->gs_max = c->mesh_v; if (c->mesh_v > 256 || c->mesh_p > 256) bail(c, "mesh shader quá nhiều đỉnh hay hình"); } }
        else if (tag == 4) for (u32 j = 0; j < 3; j++) o->local[j] = (u32)md_num(c, v, j, 1);
    }
    if (o->cp_in > 32 || o->cp_out > 32) bail(c, "số điểm điều khiển hỏng");
    o->early_z = c->flags >> 3 & 1; c->native16 = c->flags >> 23 & 1;
    bool grp = c->stage == SH_CS || c->stage == SH_MS || c->stage == SH_AS; if (grp && (!o->local[0] || !o->local[1] || !o->local[2] || o->local[0] > 1024 || o->local[1] > 1024 || o->local[2] > 1024)) bail(c, "numthreads hỏng");
    for (int k = 0; k < 3; k++) c->nsig[k] = read_sig(c, md_kid(c, sg, (u32)k), &c->sig[k]);
    for (int w = 0; w < 2; w++) { u32 n[2] = { 0 }; for (int k = 0; k < c->nsig[w]; k++) { Sig *s = &c->sig[w][k]; if (s->kind == 6 || s->kind == 7) { s->base = n[s->kind - 6]; n[s->kind - 6] += (u32)s->rows * s->cols; } } for (int k = 0; k < 2; k++) { if (n[k] > 8) bail(c, "quá 8 clip distance"); c->clipn[w * 2 + k] = n[k]; } }
    for (int k = 0; k < c->nsig[0]; k++) { Sig *s = &c->sig[0][k]; if (c->stage != SH_PS && (s->kind == 4 || s->kind == 5 || s->kind == 10)) s->plain = true; }
    for (int k = 0; k < c->nsig[1]; k++) { Sig *s = &c->sig[1][k]; if (s->stream || (c->stage == SH_HS && (s->kind == 4 || s->kind == 5))) s->plain = true; }
    const Md *top = md_at(c, c->md_res); read_resources(c, rs->k == 3 ? rs : top);
}
static void modes(C *c, u32 id) {
    Shader *o = c->out;
    #define MODE(...) SPV_OP(M, SPV_MODES, SpvOpExecutionMode, id, __VA_ARGS__)
    if (c->o->xfb && c->o->so_decl && (c->stage == SH_VS || c->stage == SH_DS || c->stage == SH_GS)) { spv_cap(M, SpvCapabilityTransformFeedback); MODE(SpvExecutionModeXfb); }
    if (c->o->float_controls) { spv_cap(M, SpvCapabilitySignedZeroInfNanPreserve); MODE(SpvExecutionModeSignedZeroInfNanPreserve, 32); }
    if (c->stage == SH_HS || c->stage == SH_DS) { spv_cap(M, SpvCapabilityTessellation); MODE(o->domain == 1 ? SpvExecutionModeIsolines : o->domain == 3 ? SpvExecutionModeQuads : SpvExecutionModeTriangles); }
    switch (c->stage) {
    case SH_PS: MODE(SpvExecutionModeOriginUpperLeft); if (o->early_z) MODE(SpvExecutionModeEarlyFragmentTests); if (o->writes_depth) MODE(SpvExecutionModeDepthReplacing);
        for (int k = 0; k < c->nsig[1]; k++) { const Sig *s = &c->sig[1][k]; if (s->kind == 18 && s->vars[0]) MODE(SpvExecutionModeDepthLess); if (s->kind == 19 && s->vars[0]) MODE(SpvExecutionModeDepthGreater); if (s->kind == 20 && s->vars[0]) { spv_cap(M, SpvCapabilityStencilExportEXT); spv_ext(M, "SPV_EXT_shader_stencil_export"); MODE(SpvExecutionModeStencilRefReplacingEXT); } } break;
    case SH_MS: MODE(SpvExecutionModeOutputVertices, c->mesh_v ? c->mesh_v : 1); MODE(SpvExecutionModeOutputPrimitivesEXT, c->mesh_p ? c->mesh_p : 1); MODE(o->gs_out == 1 ? SpvExecutionModeOutputLinesEXT : SpvExecutionModeOutputTrianglesEXT); /* fall through */
    case SH_AS: spv_cap(M, SpvCapabilityMeshShadingEXT); spv_ext(M, "SPV_EXT_mesh_shader"); /* fall through */
    case SH_CS: MODE(SpvExecutionModeLocalSize, o->local[0], o->local[1], o->local[2]); if (c->cs_grad) MODE(c->cs_grad == 1 ? SpvExecutionModeDerivativeGroupQuadsKHR : SpvExecutionModeDerivativeGroupLinearKHR); break;
    case SH_HS: MODE(SpvExecutionModeOutputVertices, o->cp_out ? o->cp_out : 1); MODE(o->partition == 3 ? SpvExecutionModeSpacingFractionalOdd : o->partition == 4 ? SpvExecutionModeSpacingFractionalEven : SpvExecutionModeSpacingEqual); if (o->domain != 1) MODE(o->out_prim == 4 ? SpvExecutionModeVertexOrderCcw : SpvExecutionModeVertexOrderCw); if (o->out_prim == 1) MODE(SpvExecutionModePointMode); break;
    case SH_GS: { spv_cap(M, SpvCapabilityGeometry); static const struct { u8 prim, n; u8 mode; } in[] = { { 1, 1, SpvExecutionModeInputPoints }, { 2, 2, SpvExecutionModeInputLines }, { 3, 3, SpvExecutionModeTriangles }, { 6, 4, SpvExecutionModeInputLinesAdjacency }, { 7, 6, SpvExecutionModeInputTrianglesAdjacency } };
        for (int k = 0; k < 5; k++) if (o->gs_in == in[k].n) MODE(in[k].mode);
        MODE(SpvExecutionModeInvocations, o->cp_out ? o->cp_out : 1); MODE(o->gs_out == 1 ? SpvExecutionModeOutputPoints : o->gs_out == 2 || o->gs_out == 3 ? SpvExecutionModeOutputLineStrip : SpvExecutionModeOutputTriangleStrip); MODE(SpvExecutionModeOutputVertices, o->gs_max ? o->gs_max : 1); break; }
    default: break;
    }
}
static void run(C *c, const void *blob, size_t size) {
    Shader *o = c->out; open_container(c, blob, size); o->stage = c->stage; Blk top = { .width = 2, .end = c->bits }; u32 sub; bool found = false;
    for (int ev; (ev = next(c, &top, &sub)) != EV_END;) { if (ev != EV_BLOCK) continue; Blk b; enter(c, &b, sub); if (sub == 8 && !found) { found = true; read_module(c, &b); break; } skip(c, &b); }
    if (!found) bail(c, "không có module");
    c->nmod = c->nval; if (!c->nmod) bail(c, "module rỗng"); c->t_i1 = add_type(c, (Ty){ .k = TY_INT, .a = 1 }); c->t_ptr = add_type(c, (Ty){ .k = TY_PTR }); for (u32 k = 0; k < c->nmod; k++) type_at(c, c->val[k].ty);
    state(c); if (c->stage == SH_GS) { static const u8 n[8] = { 0, 1, 2, 3, 0, 0, 4, 6 }; o->gs_in = o->gs_in < 8 ? n[o->gs_in] : 0; if (!o->gs_in) bail(c, "kiểu đầu vào GS lạ"); }
    for (u32 k = 0; k < c->nfn; k++) read_function(c, k);
    scan_uses(c);
    if (c->stage == SH_PS) for (u32 k = 0; k < c->nin; k++) if (c->in[k].dx == 137) { u64 id; if (c->in[k].nv > 1 && c->in[k].v[1] < c->nval && const_u(&c->val[c->in[k].v[1]], &id)) sig_find(c, S_IN, (u32)id)->at_vertex = true; } // chỗ khác đọc thường thì lấy đỉnh đầu
    if (c->entry >= c->nfn || !c->fn[c->entry].parsed) bail(c, "điểm vào không có thân");
    check_calls(c, c->entry, 0); if (c->stage == SH_HS && c->patch_fn != ~0u) check_calls(c, c->patch_fn, 0);
    spv_begin(M); c->u32t = spv_int(M, 32, false); c->i32t = spv_int(M, 32, true); c->f32t = spv_float(M, 32); c->boolt = spv_bool(M); c->bad = getenv("VIGIL_DXIL_DISPATCH") != NULL;
    if (c->o->point_size && (c->stage == SH_VS || c->stage == SH_DS || c->stage == SH_GS)) { c->point_var = global(c, SpvStorageClassOutput, c->f32t); SPV_DECO(M, c->point_var, SpvDecorationBuiltIn, SpvBuiltInPointSize); if (c->stage != SH_VS) spv_cap(M, c->stage == SH_GS ? SpvCapabilityGeometryPointSize : SpvCapabilityTessellationPointSize); if (c->stage == SH_GS) spv_cap(M, SpvCapabilityGeometry); }
    if (c->fn[c->entry].nargs) bail(c, "điểm vào có tham số");
    if (c->stage == SH_HS && c->patch_fn != ~0u && c->fn[c->patch_fn].nargs) bail(c, "hàm hằng patch có tham số");
    u32 ids[2] = { 0 }; ids[0] = c->fn[c->entry].id = spv_id(M); if (c->stage == SH_HS && c->patch_fn != ~0u) { if (!c->fn[c->patch_fn].id) c->fn[c->patch_fn].id = spv_id(M); ids[1] = c->fn[c->patch_fn].id; }
    for (bool more = true; more;) { more = false; for (u32 k = 0; k < c->nfn; k++) if (c->fn[k].id && c->fn[k].state != 3) { emit_function(c, k); more = true; } }
    u32 vd = spv_void(M), mainf = spv_id(M); ST(SpvOpFunction, vd, mainf, 0, spv_unique(M, SpvOpTypeFunction, false, 1, &vd)); at_label(c, label(c)); if (c->point_var && c->stage != SH_GS) ST(SpvOpStore, c->point_var, spv_f(M, 1));
    VAL(SpvOpFunctionCall, vd, ids[0]);
    if (ids[1]) { ST(SpvOpControlBarrier, UC(SpvScopeWorkgroup), UC(SpvScopeInvocation), UC(0)); u32 a = label(c), b = label(c), q = VAL(SpvOpIEqual, c->boolt, bi_load(c, SpvBuiltInInvocationId), UC(0)); ST(SpvOpSelectionMerge, b, 0); ST(SpvOpBranchConditional, q, a, b); at_label(c, a); VAL(SpvOpFunctionCall, vd, ids[1]); br(c, b); at_label(c, b); }
    spv_op(M, SPV_CODE, SpvOpReturn, 0, NULL); spv_op(M, SPV_CODE, SpvOpFunctionEnd, 0, NULL); modes(c, mainf);
    static const u16 model[] = { SpvExecutionModelVertex, SpvExecutionModelTessellationControl, SpvExecutionModelTessellationEvaluation, SpvExecutionModelGeometry, SpvExecutionModelFragment, SpvExecutionModelGLCompute, SpvExecutionModelTaskEXT, SpvExecutionModelMeshEXT };
    if (c->niface > 60000) bail(c, "quá nhiều biến");
    spv_put(M, SPV_ENTRY, (u32)(5 + c->niface) << 16 | SpvOpEntryPoint); spv_put(M, SPV_ENTRY, model[c->stage]); spv_put(M, SPV_ENTRY, mainf); u32 nm[2]; spv_str(nm, "main"); spv_put(M, SPV_ENTRY, nm[0]); spv_put(M, SPV_ENTRY, nm[1]); for (u32 k = 0; k < c->niface; k++) spv_put(M, SPV_ENTRY, c->iface[k]);
    if (c->nres && !(o->res = calloc(c->nres, sizeof *o->res))) bail(c, "hết bộ nhớ");
    for (u32 k = 0; k < c->nres; k++) o->res[k] = c->res[k].r;
    o->res_n = (int)c->nres;
    list_sig(c, 0, o->in, 32, &o->in_n, c->stage); list_sig(c, 1, o->out, 64, &o->out_n, c->stage); list_sig(c, 2, o->patch, 32, &o->patch_n, c->stage);
    if (!(o->code = spv_finish(M, &o->words))) bail(c, "hết bộ nhớ");
    if (!spv_check(o->code, o->words)) bail(c, "shader hỏng: có phép tính sai kiểu");
    if (!spv_done(&o->code, &o->words, c->o)) bail(c, "hết bộ nhớ");
}
bool dxil_mesh_ready(void);
bool dxil_mesh_ready(void) { return true; }               // nt_d3d12.c hỏi để báo MeshShaderTier
u32 dxil_prim_mask(const void *ps, size_t n, const Shader *mesh);
u32 dxil_prim_mask(const void *ps, size_t n, const Shader *mesh) { // hàng đầu vào nào của pixel shader là đầu ra theo từng hình của mesh shader: đưa vào ShOpts.spec[4] khi dịch pixel shader đó
    u32 len = 0, mask = 0; const char *tag = "ISG1"; const u8 *p = dxbc_chunk(ps, n, tag, &len); if (!p) p = dxbc_chunk(ps, n, tag = "ISGN", &len);
    ShElem e[32]; int k = p ? dxbc_signature(p, len, tag, e, 32) : 0;
    for (int j = 0; j < k; j++) for (int q = 0; mesh && q < mesh->patch_n && q < 32; q++) if (!e[j].sysval && e[j].reg < 32 && mesh->patch[q].index == e[j].index && !strcasecmp(mesh->patch[q].name, e[j].name)) mask |= 1u << e[j].reg;
    return mask;
}
bool shader_dxil_entry(const void *blob, size_t size, const char *entry, const ShOpts *o, Shader *out);
bool shader_dxil(const void *blob, size_t size, const ShOpts *o, Shader *out) { return shader_dxil_entry(blob, size, NULL, o, out); }
bool shader_dxil_entry(const void *blob, size_t size, const char *entry, const ShOpts *o, Shader *out) { // entry: tên điểm vào khi blob là thư viện (lib_6_x); shader thường thì bỏ qua
    memset(out, 0, sizeof *out); C *c = calloc(1, sizeof *c); if (!c) return false; c->o = o; c->pick = entry; c->out = out; c->limit = 1 << 20; bool ok = !setjmp(c->jb); // c nằm trên heap nên giữ nguyên qua longjmp
    if (ok) run(c, blob, size); else { free(out->res); out->res = NULL; out->res_n = 0; free(out->code); out->code = NULL; out->words = 0; snprintf(out->err, sizeof out->err, "DXIL: %s", c->err); }
    if (c->m.s[0].cap || c->m.hash) spv_drop(&c->m);
    while (c->mem) { Chunk *k = c->mem; c->mem = k->next; free(k); } free(c); return ok;
}
