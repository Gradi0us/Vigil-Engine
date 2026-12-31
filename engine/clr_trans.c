// Dịch IL sang mã trong (clr_ops.h).
//
// Ngăn xếp của IL được mô phỏng lúc dịch. Mỗi mục có "ô nhà" cố định trong khung; mục còn có thể chỉ là tên gọi khác của một biến,
// một hằng số hay địa chỉ của một biến (Ent), và chỉ được ghi vào ô nhà khi thật cần. Nhờ vậy `a = b + c` thành đúng một lệnh ba địa chỉ.
// Ở ranh giới khối cơ bản mọi mục đều nằm trong ô nhà. Phương thức nhỏ được chép thẳng vào nơi gọi.
#include "clr.h"
#include "clr_ops.h"
#include <math.h>

const char *const clr_op_name[] = {
#define X(n) #n,
    CLR_OPS(X)
#undef X
};
enum { V_I4, V_I8, V_F, V_D, V_REF, V_VT };
enum { E_HOME, E_SLOT, E_C4, E_C8, E_ADDR };
typedef struct { u8 k, v, vol, exact, nat; i32 off, home, ins; i32 size; Class *c; i64 imm; } Ent; // vol: tên gọi khác của biến có thể bị ghi qua con trỏ. exact: c là lớp thật của đối tượng. nat: số nguyên cỡ con trỏ của chương trình 32 bit
typedef struct { i32 off; Class *c; u8 v, addr, small, used; } Var;
typedef struct Shape { u32 n; Ent e[]; } Shape;
typedef struct Ctx {
    Method *m; Image *im; const u8 *il; u32 size; GCtx g; struct Ctx *up;
    Ent *args; Var *av; u32 nargs; Var *loc; u32 nloc;
    u8 *lead; Shape **shape; u32 *at; u32 base_n; i32 ret_home, base_top; bool inl; u32 ncl; Clause *cl;
    Class *thisc;
} Ctx;
typedef struct { u32 ins; Ctx *cx; u32 il; i32 table; } Fix;
typedef struct Tr {
    ClrThread *t; Method *m; Ins *code; u32 *ilm; u32 n, cap; u32 sp; i32 top, max; u32 blk;
    Fix *fix; u32 nfix, cfix; Ctx *cx; u32 il; bool fail, abort_inline; int depth; u32 inl_total; bool tail; JNote *jn; u32 njn, cjn;
    u16 *inm; Inl *inl; u32 ninl; u16 iid; // thân nội tuyến đang chép, để vết ngăn xếp vẫn kể tên nó
    Ent st[1024]; // để cuối: không phải xoá về 0, mục nào cũng được ghi trọn khi đẩy vào
} Tr;
static void note(Tr *t, i32 off, u32 size) { if (!clr_jit_on) return; for (u32 i = t->njn; i-- > 0 && i + 32 > t->njn;) if (t->jn[i].off == off && t->jn[i].size == size) return; if (t->njn == t->cjn) { t->cjn = t->cjn * 2 + 16; t->jn = realloc(t->jn, t->cjn * sizeof *t->jn); } t->jn[t->njn++] = (JNote){ off, size }; }

static u32 emit(Tr *t, int op, i32 d, i32 a, i32 b, void *p) {
    if (t->n == t->cap) { t->cap = t->cap ? t->cap * 2 : 128; t->code = realloc(t->code, t->cap * sizeof *t->code); t->ilm = realloc(t->ilm, t->cap * 4); t->inm = realloc(t->inm, t->cap * 2); }
    t->code[t->n] = (Ins){ .h = (u32)op, .d = d, .a = a, .b = b, .p = p }; t->ilm[t->n] = t->il; t->inm[t->n] = t->iid;
    return t->n++;
}
#define PU(v) ((void *)(u64)(v))
static u8 vk(const Class *c) { static const u8 v[] = { [S_I1] = V_I4, [S_U1] = V_I4, [S_I2] = V_I4, [S_U2] = V_I4, [S_IP] = V_I8, [S_I4] = V_I4, [S_U4] = V_I4, [S_I8] = V_I8, [S_R4] = V_F, [S_R8] = V_D, [S_REF] = V_REF, [S_VT] = V_VT, [S_VOID] = V_I4 }; return v[c->st]; }
static i32 slot_size(const Class *c) { return c->st == S_VT ? (i32)((c->vsize + 7) & ~7u) : 8; }
static Ent *push_raw(Tr *t, u8 k, u8 v, Class *c, i32 size) {
    if (t->sp >= 1000) clr_unsupported("ngăn xếp IL quá sâu");
    Ent *e = &t->st[t->sp++]; *e = (Ent){ .k = k, .v = v, .c = c, .home = t->top, .size = size, .ins = -1, .nat = c && c->st == S_IP };
    t->top += size; if (t->top > t->max) t->max = t->top;
    return e;
}
static i32 push(Tr *t, Class *c) { Ent *e = push_raw(t, E_HOME, vk(c), c, slot_size(c)); e->ins = (i32)t->n; return e->home; } // gọi ngay trước khi emit lệnh ghi vào đó
static i32 pushv(Tr *t, u8 v) { Ent *e = push_raw(t, E_HOME, v, NULL, 8); e->ins = (i32)t->n; return e->home; }
static Ent pop(Tr *t) { if (!t->sp) { t->fail = true; clr_type_error("System", "InvalidProgramException", "Common Language Runtime detected an invalid program."); return (Ent){ .k = E_C4 }; } Ent e = t->st[--t->sp]; t->top = e.home; return e; }
static void put(Tr *t, Ent *e, i32 at) { // ghi giá trị của mục vào ô `at`
    switch (e->k) {
    case E_HOME: if (at == e->home) return; // fall through
    case E_SLOT: { const i32 from = e->k == E_HOME ? e->home : e->off; if (from == at) break;
        if (e->v == V_VT) emit(t, e->size == 8 ? OP_MOV8 : e->size == 16 ? OP_MOV16 : OP_MOVV, at, from, e->size, NULL); else emit(t, e->v == V_I4 || e->v == V_F ? OP_MOV4 : OP_MOV8, at, from, 0, NULL); break; }
    case E_C4: emit(t, OP_LDC4, at, (i32)e->imm, 0, NULL); break;
    case E_C8: emit(t, OP_LDC8, at, 0, 0, PU(e->imm)); break;
    case E_ADDR: emit(t, OP_LEA, at, e->off, 0, NULL); break;
    }
}
static void home(Tr *t, Ent *e) { if (e->k == E_HOME) return; put(t, e, e->home); e->k = E_HOME; e->vol = 0; e->ins = -1; }
static i32 src(Tr *t, Ent *e) { if (e->k == E_HOME) return e->home; if (e->k == E_SLOT) return e->off; home(t, e); return e->home; }
static void flush(Tr *t) { for (u32 i = 0; i < t->sp; i++) home(t, &t->st[i]); }
static void flush_vol(Tr *t) { for (u32 i = 0; i < t->sp; i++) if (t->st[i].vol && t->st[i].k == E_SLOT) home(t, &t->st[i]); }
static void flush_var(Tr *t, i32 off, i32 size) { for (u32 i = 0; i < t->sp; i++) if (t->st[i].k == E_SLOT && t->st[i].off < off + size && t->st[i].off + t->st[i].size > off) home(t, &t->st[i]); }
static bool bad(Tr *t) { if (clr_pending_type_error()) t->fail = true; return t->fail; }

// ---- ép kiểu trên ngăn xếp ----
static void as_v(Tr *t, Ent *e, u8 v) { // đổi mục sang I8, F, D khi IL cho phép ngầm
    if (e->v == v || e->v == V_VT) return;
    if (v == V_I8 && e->v == V_I4) { if (e->k == E_C4) { e->k = E_C8; e->v = V_I8; return; } const i32 s = src(t, e); emit(t, OP_SX48, e->home, s, 0, NULL); }
    else if (v == V_I4 && (e->v == V_I8 || e->v == V_REF)) { if (e->k == E_C8) { e->k = E_C4; e->imm = (i32)e->imm; e->v = V_I4; return; } if (e->k != E_ADDR) { e->v = v; return; } home(t, e); e->v = v; return; }
    else if (v == V_D && e->v == V_F && e->k == E_C4) { union { i32 i; float f; } x = { .i = (i32)e->imm }; union { double d; i64 i; } y = { .d = x.f }; e->k = E_C8; e->imm = y.i; e->v = V_D; return; }
    else if (v == V_D && e->v == V_F) { const i32 s = src(t, e); emit(t, OP_FD, e->home, s, 0, NULL); }
    else if (v == V_F && e->v == V_D) { const i32 s = src(t, e); emit(t, OP_DF, e->home, s, 0, NULL); }
    else if (v == V_D && e->v == V_I4) { const i32 s = src(t, e); emit(t, OP_I4D, e->home, s, 0, NULL); }
    else if (v == V_D && e->v == V_I8) { const i32 s = src(t, e); emit(t, OP_I8D, e->home, s, 0, NULL); }
    else if (v == V_F && e->v == V_I4) { const i32 s = src(t, e); emit(t, OP_I4F, e->home, s, 0, NULL); }
    else { e->v = v; return; } // I8, REF là một
    e->k = E_HOME; e->v = v; e->vol = 0; e->ins = (i32)t->n - 1;
}
static void coerce(Tr *t, Ent *e, Class *to) { const u8 v = vk(to); if (v != V_VT) as_v(t, e, v == V_REF ? (e->v == V_I4 ? V_I8 : e->v) : v); }

// ---- khối cơ bản ----
static void save_shape(Tr *t, Ctx *cx, u32 il) { // gọi sau flush
    Shape *s = cx->shape[il]; const u32 n = t->sp - cx->base_n;
    if (!s) { s = malloc(sizeof *s + n * sizeof(Ent)); s->n = n; memcpy(s->e, t->st + cx->base_n, n * sizeof(Ent)); for (u32 i = 0; i < n; i++) { s->e[i].ins = -1; s->e[i].exact = 0; } cx->shape[il] = s; return; }
    if (s->n != n) { t->fail = true; clr_type_error("System", "InvalidProgramException", "Common Language Runtime detected an invalid program."); return; }
    for (u32 i = 0; i < n; i++) { // hai nhánh khác cỡ số
        Ent *e = &t->st[cx->base_n + i]; const u8 v = s->e[i].v;
        if (e->v != v && v != V_VT) { as_v(t, e, v); home(t, e); }
    }
}
static void add_fix(Tr *t, u32 ins, Ctx *cx, u32 il, i32 table) { if (t->nfix == t->cfix) { t->cfix = t->cfix * 2 + 32; t->fix = realloc(t->fix, t->cfix * sizeof *t->fix); } t->fix[t->nfix++] = (Fix){ ins, cx, il, table }; }
static void branch(Tr *t, int op, i32 a, i32 b, u32 target) {
    if (target >= t->cx->size) { t->fail = true; clr_type_error("System", "InvalidProgramException", "Common Language Runtime detected an invalid program."); return; }
    save_shape(t, t->cx, target);
    add_fix(t, emit(t, op, 0, a, b, NULL), t->cx, target, -1);
}

// ---- đọc IL ----
#define R16(p) (*(const __attribute__((aligned(1))) u16 *)(p))
#define R32(p) (*(const __attribute__((aligned(1))) u32 *)(p))
#define R64(p) (*(const __attribute__((aligned(1))) u64 *)(p))
// độ dài toán hạng của từng mã: 0 1 2 4 8, 9 là switch, 0xff: mã không có
static int opnd(const u8 *p) {
    const u8 o = p[0];
    if (o == 0xfe) { switch (p[1]) { case 0x06: case 0x07: case 0x15: case 0x16: case 0x1c: return 4; case 0x09: case 0x0a: case 0x0b: case 0x0c: case 0x0d: case 0x0e: return 2; case 0x12: case 0x19: return 1; } return p[1] <= 0x1e ? 0 : 0xff; }
    if (o <= 0x0d) return 0; if (o <= 0x13) return 1; if (o <= 0x1e) return 0; if (o == 0x1f) return 1; if (o == 0x20 || o == 0x22) return 4; if (o == 0x21 || o == 0x23) return 8;
    if (o >= 0x27 && o <= 0x29) return 4; if (o >= 0x2b && o <= 0x37) return 1; if (o >= 0x38 && o <= 0x44) return 4; if (o == 0x45) return 9;
    if (o >= 0x6f && o <= 0x75) return 4; if (o == 0x79 || (o >= 0x7b && o <= 0x81) || o == 0x8c || o == 0x8d || o == 0x8f || o == 0xa3 || o == 0xa4 || o == 0xa5 || o == 0xc2 || o == 0xc6 || o == 0xd0 || o == 0xdd) return 4;
    if (o == 0xde) return 1;
    return 0;
}
u32 il_length(const u8 *p);
static u8 il_tab[512]; // độ dài của từng mã, 0xfe xx ở nửa sau; 0: phải tính (switch)
static void il_tab_init(void) { for (u32 o = 0; o < 512; o++) { const u8 b[2] = { o < 256 ? (u8)o : 0xfe, (u8)o }; if (o == 0xfe) continue; const int n = opnd(b); if (n != 9) il_tab[o] = (u8)((b[0] == 0xfe ? 2 : 1) + (n == 0xff ? 0 : n)); } }
static u32 il_len(const u8 *p) { const u32 k = il_tab[*p == 0xfe ? 256u + p[1] : *p]; if (likely(k)) return k; const int n = opnd(p); const u32 b = p[0] == 0xfe ? 2 : 1; return n == 9 ? 5 + 4 * R32(p + 1) : b + (u32)(n == 0xff ? 0 : n); }
u32 il_length(const u8 *p) { return il_len(p); }
typedef struct { const u8 *il; u32 size, max; const u8 *eh; bool fat_eh, init; u32 neh, locals; } Body;
static const u8 *local_sig(Image *im, u32 tok) { if (im->dyn && dyn_owns(im, tok)) return dyn_locals(im); return md_blob(im, md(im, T_SIGNATURE, tok & 0xffffff, 0), NULL); }
static bool method_body(Method *m, Body *b) {
    const u32 rva = m->body ? 0 : md(m->im, T_METHOD, m->row, 0); const u8 *p = m->body ? m->body : rva ? image_rva(m->im, rva) : NULL;
    memset(b, 0, sizeof *b); if (!p) return false;
    if ((*p & 3) == 2) { b->il = p + 1; b->size = *p >> 2; b->max = 8; b->init = false; return true; }
    const u16 f = R16(p); b->max = R16(p + 2); b->size = R32(p + 4); b->locals = R32(p + 8); b->il = p + 4 * (f >> 12); b->init = (f & 0x10) != 0;
    if (f & 8) { const u8 *s = b->il + b->size; if (m->im->dyn) { b->fat_eh = true; s = b->il + ((b->size + 3) & ~3u); b->neh = ((R32(s) >> 8) - 4) / 24; b->eh = s + 4; return true; } s = m->im->file + (((u64)(s - m->im->file) + 3) & ~3ull);
        for (;;) { const u8 k = s[0]; const u32 n = k & 0x40 ? R32(s) >> 8 : s[1]; if ((k & 0x3f) == 1) { b->eh = s + 4; b->fat_eh = (k & 0x40) != 0; b->neh = b->fat_eh ? (n - 4) / 24 : (n - 4) / 12; } if (!(k & 0x80)) break; s += n; s = m->im->file + (((u64)(s - m->im->file) + 3) & ~3ull); } }
    return true;
}
static void find_leaders(Ctx *cx) {
    const u8 *il = cx->il;
    for (u32 i = 0; i < cx->size;) {
        const u8 o = il[i]; const u32 n = il_len(il + i), next = i + n;
        if ((o >= 0x2b && o <= 0x37) || o == 0xde) { const u32 to = next + (u32)(i32)(i8)il[i + 1]; if (to < cx->size) cx->lead[to] |= to > i ? 1 : o != 0xde ? 7 : 5; if (next < cx->size && !cx->lead[next]) cx->lead[next] = 1; }
        else if ((o >= 0x38 && o <= 0x44) || o == 0xdd) { const u32 to = next + R32(il + i + 1); if (to < cx->size) cx->lead[to] |= to > i ? 1 : o != 0xdd ? 7 : 5; if (next < cx->size && !cx->lead[next]) cx->lead[next] = 1; }
        else if (o == 0x45) { const u32 k = R32(il + i + 1); for (u32 q = 0; q < k; q++) { const u32 to = next + R32(il + i + 5 + 4 * q); if (to < cx->size) cx->lead[to] |= to > i ? 1 : 5; } if (next < cx->size && !cx->lead[next]) cx->lead[next] = 1; }
        else if (o == 0x2a || o == 0x7a || o == 0xdc || (o == 0xfe && (il[i + 1] == 0x1a || il[i + 1] == 0x11))) { if (next < cx->size && !cx->lead[next]) cx->lead[next] = 1; }
        i = next;
    }
}
static void ctx_alloc(Ctx *cx, u32 nargs) { // một lần xin cho cả bốn bảng: phần lớn thời gian dịch thân nhỏ từng nằm ở malloc
    const u64 z = (cx->size + 1) * sizeof *cx->shape, v = (nargs + 1) * sizeof *cx->av, a = (cx->size + 2) * 4; u8 *p = malloc(z + v + a + cx->size + 1); if (!p) die("hết bộ nhớ");
    cx->shape = (Shape **)p; cx->av = (Var *)(p + z); cx->at = (u32 *)(p + z + v); cx->lead = p + z + v + a; memset(p, 0, z + v); memset(cx->lead, 0, cx->size + 1);
}
static void ctx_free(Ctx *cx) { for (u32 i = 0; i < cx->size; i++) if (cx->shape[i]) free(cx->shape[i]); free(cx->shape); free(cx->loc); }

// ---- đọc và ghi bộ nhớ theo kiểu ----
static const u16 op_ld[] = { [S_I1] = OP_LD_I1, [S_U1] = OP_LD_U1, [S_I2] = OP_LD_I2, [S_U2] = OP_LD_U2, [S_IP] = OP_LDIP, [S_I4] = OP_LD4, [S_U4] = OP_LD4, [S_I8] = OP_LD8, [S_R4] = OP_LD4, [S_R8] = OP_LD8, [S_REF] = OP_LD8, [S_VT] = OP_LDV };
static const u16 op_st[] = { [S_I1] = OP_ST1, [S_U1] = OP_ST1, [S_I2] = OP_ST2, [S_U2] = OP_ST2, [S_IP] = OP_ST4, [S_I4] = OP_ST4, [S_U4] = OP_ST4, [S_I8] = OP_ST8, [S_R4] = OP_ST4, [S_R8] = OP_ST8, [S_REF] = OP_STREF, [S_VT] = OP_STV };
static const u16 op_lds[] = { [S_I1] = OP_LDS_I1, [S_U1] = OP_LDS_U1, [S_I2] = OP_LDS_I2, [S_U2] = OP_LDS_U2, [S_IP] = OP_LDSIP, [S_I4] = OP_LDS4, [S_U4] = OP_LDS4, [S_I8] = OP_LDS8, [S_R4] = OP_LDS4, [S_R8] = OP_LDS8, [S_REF] = OP_LDS8, [S_VT] = OP_LDSV };
static const u16 op_sts[] = { [S_I1] = OP_STS1, [S_U1] = OP_STS1, [S_I2] = OP_STS2, [S_U2] = OP_STS2, [S_IP] = OP_STS4, [S_I4] = OP_STS4, [S_U4] = OP_STS4, [S_I8] = OP_STS8, [S_R4] = OP_STS4, [S_R8] = OP_STS8, [S_REF] = OP_STS8, [S_VT] = OP_STSV };
static const u16 op_lde[] = { [S_I1] = OP_LDE_I1, [S_U1] = OP_LDE_U1, [S_I2] = OP_LDE_I2, [S_U2] = OP_LDE_U2, [S_IP] = OP_LDEIP, [S_I4] = OP_LDE4, [S_U4] = OP_LDE4, [S_I8] = OP_LDE8, [S_R4] = OP_LDE4, [S_R8] = OP_LDE8, [S_REF] = OP_LDE8, [S_VT] = OP_LDEV };
static const u16 op_ste[] = { [S_I1] = OP_STE1, [S_U1] = OP_STE1, [S_I2] = OP_STE2, [S_U2] = OP_STE2, [S_IP] = OP_STE4, [S_I4] = OP_STE4, [S_U4] = OP_STE4, [S_I8] = OP_STE8, [S_R4] = OP_STE4, [S_R8] = OP_STE8, [S_REF] = OP_STEREF, [S_VT] = OP_STEV };
static const u16 op_mov[] = { [S_I1] = OP_MOV_I1, [S_U1] = OP_MOV_U1, [S_I2] = OP_MOV_I2, [S_U2] = OP_MOV_U2, [S_IP] = OP_SX48, [S_I4] = OP_MOV4, [S_U4] = OP_MOV4, [S_I8] = OP_MOV8, [S_R4] = OP_MOV4, [S_R8] = OP_MOV8, [S_REF] = OP_MOV8, [S_VT] = OP_MOVV };

static void fence(Tr *t) {
#ifdef __aarch64__
    emit(t, OP_FENCE, 0, 0, 0, NULL);
#else
    (void)t;
#endif
}
static void fence_st(Tr *t) { // đối tượng mới phải thấy được trọn vẹn trước con trỏ tới nó: struct có con trỏ chép bằng lệnh ghi thường
#ifdef __aarch64__
    emit(t, OP_FENCE, 0, 0, 1, NULL);
#else
    (void)t;
#endif
}
static void load_slot(Tr *t, Class *c, i32 off, bool vol) { // giá trị kiểu c nằm sẵn trong khung ở `off`
    cls_layout(c);
    if ((c->st >= S_I4 && c->st != S_VT && c->st != S_VOID && !(off & 3)) || (c->st == S_VT && !(c->vsize & 7) && !(off & 7))) { Ent *e = push_raw(t, E_SLOT, vk(c), c, slot_size(c)); e->off = off; e->vol = vol; return; }
    const i32 d = push(t, c); emit(t, op_mov[c->st], d, off, (i32)c->vsize, NULL);
}
static void load_mem(Tr *t, Class *c, Ent *p, i32 off) { // p: con trỏ hoặc đối tượng, đã pop
    cls_layout(c);
    if (p->k == E_ADDR) { load_slot(t, c, p->off + off, true); return; }
    if (p->k == E_C8 && p->imm) { const i32 d = push(t, c); emit(t, op_lds[c->st], d, 0, (i32)c->vsize, PU(p->imm + off)); return; }
    const i32 a = src(t, p), d = push(t, c);
    if (c->st == S_VT && c->vsize == 8) emit(t, OP_LD8, d, a, off, NULL); else if (c->st == S_VT && c->vsize == 16) emit(t, OP_LD16, d, a, off, NULL);
    else emit(t, op_ld[c->st], d, a, off, PU(c->vsize));
}
bool clr_writes4(u32 op) { // chỉ ghi 4 byte thấp của ô đích
    if (op == OP_MOV8 || op == OP_LDC8 || op == OP_ZERO8 || op == OP_LEA || (op >= OP_ADD8 && op <= OP_SHRU8I) || op == OP_NEG8 || op == OP_NOT8 || (op >= OP_ADDD && op <= OP_NEGD) || op == OP_MADDD || (op >= OP_ADDO8 && op <= OP_MULOU8) || op == OP_SX48 || op == OP_ZX48 || op == OP_I4D || op == OP_I8D || op == OP_U4D || op == OP_U8D || op == OP_FD || op == OP_DI8 || op == OP_CONVO || op == OP_CKFIN || op == OP_LD8 || op == OP_LDIP || op == OP_LDSIP || op == OP_LDEIP || op == OP_LDFLDA || op == OP_LDS8 || op == OP_LDE8 || op == OP_LDELEMA || op == OP_LDELEMAC || op == OP_XADD8 || op == OP_XCHG8 || op == OP_CMPXCHG8 || op == OP_SQRTD || op == OP_ABSD || op == OP_FLOORD || op == OP_CEILD) return false;
    if (op == OP_NEWALLOC || op == OP_NEWARR || op == OP_NEWDLG || op == OP_BOX || op == OP_UNBOX || op == OP_CAST || op == OP_ISINST || op == OP_GETTYPE || op == OP_TLSADDR || op == OP_CALLIC || op == OP_CALL || op == OP_CALLV || op == OP_CALLN || op == OP_CALLC || op == OP_DLGINV || op == OP_NEWOBJ || op == OP_CALLPTR || op == OP_FINCALL || op == OP_LDFTNV || op == OP_LOCALLOC || op == OP_NEWMD || op == OP_UNBOXN || op == OP_REFANYV || op == OP_REFANYT || op == OP_DU8 || op == OP_MOV16 || op == OP_MOVV || op == OP_LD16 || op == OP_LDV || op == OP_LDEV || op == OP_LDSV || op == OP_ZERO) return false;
    return true;
}
static inline bool is_newobj(u32 h) { return h == OP_NEWOBJ || h == OP_PXNEW; } // ghi ô kết quả trước khi ctor chạy: trong vùng try thì không được ghi thẳng vào biến
static void store_slot(Tr *t, Class *c, i32 off, Ent *v) { // ghi vào khung, đúng cỡ của kiểu
    cls_layout(c); coerce(t, v, c); flush_var(t, off, (i32)c->vsize);
    if (c->st >= S_I4 || c->st == S_VT) {
        if (v->k == E_HOME && v->ins >= 0 && (u32)v->ins == t->n - 1 && t->n > t->blk && !(c->st == S_VT && c->vsize & 7) && (c->vsize != 4 || clr_writes4(t->code[v->ins].h)) && !(is_newobj(t->code[v->ins].h) && t->cx->ncl)) { t->code[v->ins].d = off; return; }
        if (c->st == S_VT) { const i32 s = src(t, v); if (c->vsize == 8) emit(t, OP_MOV8, off, s, 0, NULL); else if (c->vsize == 16) emit(t, OP_MOV16, off, s, 0, NULL); else emit(t, OP_MOVV, off, s, (i32)c->vsize, NULL); }
        else { Ent x = *v; put(t, &x, off); }
        return;
    }
    const i32 s = src(t, v); emit(t, c->vsize == 1 ? OP_PUT1 : c->vsize == 4 ? OP_MOV4 : OP_PUT2, off, s, 0, NULL);
}
static void store_mem(Tr *t, Class *c, Ent *p, i32 off, Ent *v) {
    cls_layout(c);
    if (p->k == E_ADDR) { if (c->vsize < 8) note(t, p->off + off, 0); store_slot(t, c, p->off + off, v); return; }
    coerce(t, v, c); flush_vol(t); if (c->st == S_VT && c->has_refs) fence_st(t);
    if (p->k == E_C8 && p->imm) { emit(t, op_sts[c->st], 0, src(t, v), (i32)c->vsize, PU(p->imm + off)); return; }
    const i32 a = src(t, p), b = src(t, v);
    if (c->st == S_VT && !c->has_refs && c->vsize == 8) emit(t, OP_ST8, off, a, b, NULL); else if (c->st == S_VT && c->vsize == 16) emit(t, OP_ST16, off, a, b, NULL);
    else emit(t, op_st[c->st], off, a, b, PU(c->vsize));
}
static bool norm_op(u32 op, u8 st) { // lệnh đã cho giá trị vừa với kiểu nhỏ
    if (st == S_IP) return op == OP_SX48 || op == OP_LDIP || op == OP_LDSIP || op == OP_LDEIP;
    if (op >= OP_CEQ4 && op <= OP_CGEUD) return true;
    switch (st) {
    case S_I1: return op == OP_MOV_I1 || op == OP_LD_I1 || op == OP_LDS_I1 || op == OP_LDE_I1;
    case S_U1: return op == OP_MOV_U1 || op == OP_LD_U1 || op == OP_LDS_U1 || op == OP_LDE_U1;
    case S_I2: return op == OP_MOV_I2 || op == OP_LD_I2 || op == OP_LDS_I2 || op == OP_LDE_I2;
    case S_U2: return op == OP_MOV_U2 || op == OP_LD_U2 || op == OP_LDS_U2 || op == OP_LDE_U2 || op == OP_STRCH;
    }
    return false;
}
static void load_var(Tr *t, Var *v) {
    v->used = 1;
    if (v->small && v->addr) { const i32 d = push(t, v->c); emit(t, op_mov[v->c->st], d, v->off, 0, NULL); return; }
    Ent *e = push_raw(t, E_SLOT, v->v, v->c, slot_size(v->c)); e->off = v->off; e->vol = v->addr;
}
static void store_var(Tr *t, Var *v, Ent *e) {
    v->used = 1; coerce(t, e, v->c); flush_var(t, v->off, slot_size(v->c));
    if (v->small) {
        if (e->k == E_C4) { i32 x = (i32)e->imm; x = v->c->st == S_I1 ? (i8)x : v->c->st == S_U1 ? (u8)x : v->c->st == S_I2 ? (i16)x : (u16)x; emit(t, OP_LDC4, v->off, x, 0, NULL); return; }
        if (e->k == E_HOME && e->ins >= 0 && (u32)e->ins == t->n - 1 && t->n > t->blk && norm_op(t->code[e->ins].h, v->c->st)) { t->code[e->ins].d = v->off; return; }
        const i32 s = src(t, e); emit(t, op_mov[v->c->st], v->off, s, 0, NULL); return;
    }
    if (e->k == E_HOME && e->ins >= 0 && (u32)e->ins == t->n - 1 && t->n > t->blk && !(is_newobj(t->code[e->ins].h) && t->cx->ncl)) { t->code[e->ins].d = v->off; return; }
    Ent x = *e; put(t, &x, v->off);
}

// ---- hằng số ----
static void push_c4(Tr *t, i32 v) { push_raw(t, E_C4, V_I4, K.i4, 8)->imm = v; }
static void push_c8(Tr *t, i64 v, u8 k, Class *c) { Ent *e = push_raw(t, E_C8, k, c, 8); e->imm = v; }

// ---- phép tính ----
enum { B_ADD, B_SUB, B_MUL, B_DIV, B_DIVU, B_REM, B_REMU, B_AND, B_OR, B_XOR, B_SHL, B_SHR, B_SHRU };
static void binary64(Tr *t, int k) {
    Ent b = pop(t), a = pop(t); if (t->fail) return;
    if (k >= B_SHL) { as_v(t, &b, V_I4); }
    else if (a.v == V_F || a.v == V_D || b.v == V_F || b.v == V_D) {
        const u8 v = a.v == V_D || b.v == V_D ? V_D : V_F; as_v(t, &a, v); as_v(t, &b, v);
        const i32 y = src(t, &b), x = src(t, &a), d = pushv(t, v); t->st[t->sp - 1].c = v == V_D ? K.r8 : K.r4;
        static const u16 of[] = { [B_ADD] = OP_ADDF, [B_SUB] = OP_SUBF, [B_MUL] = OP_MULF, [B_DIV] = OP_DIVF, [B_REM] = OP_REMF };
        emit(t, of[k == B_DIVU ? B_DIV : k == B_REMU ? B_REM : k] + (v == V_D ? OP_ADDD - OP_ADDF : 0), d, x, y, NULL); return;
    } else if (a.v != b.v && (a.v == V_I8 || b.v == V_I8 || a.v == V_REF || b.v == V_REF)) { as_v(t, &a, V_I8); as_v(t, &b, V_I8); }
    const bool w = a.v != V_I4; if (a.v == V_REF) a.v = V_I8;
    if (a.k == E_C4 || a.k == E_C8) { // hằng với hằng, hoặc đổi chỗ
        if (b.k == E_C4 || b.k == E_C8) {
            i64 x = a.imm, y = b.imm, r = 0; bool ok = true;
            switch (k) { case B_ADD: r = (i64)((u64)x + (u64)y); break; case B_SUB: r = (i64)((u64)x - (u64)y); break; case B_MUL: r = (i64)((u64)x * (u64)y); break; case B_AND: r = x & y; break; case B_OR: r = x | y; break; case B_XOR: r = x ^ y; break;
            case B_SHL: r = w ? (i64)((u64)x << (y & 63)) : (i64)(i32)((u32)x << (y & 31)); break; case B_SHR: r = w ? x >> (y & 63) : (i32)x >> (y & 31); break; default: ok = false; }
            if (ok) { if (w) push_c8(t, r, V_I8, K.i8); else push_c4(t, (i32)r); return; }
        }
        if ((k == B_ADD || k == B_MUL || k == B_AND || k == B_OR || k == B_XOR) && (a.imm == (i32)a.imm || b.k != E_HOME)) { Ent x = a; a = b; b = x; i32 h = a.home; a.home = b.home; b.home = h; if (a.k == E_HOME) { a.k = E_SLOT; a.off = b.home; } }
    }
    if (a.k == E_ADDR && b.k == E_C8 && k == B_ADD) { Ent *e = push_raw(t, E_ADDR, V_I8, NULL, 8); e->off = a.off + (i32)b.imm; return; }
    const bool imm = (b.k == E_C4 || b.k == E_C8) && b.imm == (i32)b.imm && !((k >= B_DIV && k <= B_REMU) && (b.imm == 0 || b.imm == -1 || (k == B_DIVU || k == B_REMU ? b.imm < 0 : false)));
    const int base = w ? OP_ADD8 : OP_ADD4, basei = w ? OP_ADD8I : OP_ADD4I;
    if (imm) {
        i32 y = (i32)b.imm; int kk = k; if (k == B_SUB) { if (y == INT32_MIN) goto plain; y = -y; kk = B_ADD; }
        if (kk == B_ADD && !y) { Ent *e = push_raw(t, a.k, a.v, a.c, 8); const i32 h = e->home; *e = a; if (a.k == E_HOME && a.home != h) { e->k = E_SLOT; e->off = a.home; } e->home = h; return; }
        const i32 x = src(t, &a), d = pushv(t, w ? V_I8 : V_I4); emit(t, basei + kk, d, x, y, NULL); return;
    }
    if (k == B_SUB && (a.k == E_C4 || a.k == E_C8) && a.imm == (i32)a.imm) { const i32 y = src(t, &b), d = pushv(t, w ? V_I8 : V_I4); emit(t, w ? OP_RSUB8I : OP_RSUB4I, d, y, (i32)a.imm, NULL); return; }
plain:;
    const i32 y = src(t, &b), x = src(t, &a), d = pushv(t, w ? V_I8 : V_I4); emit(t, base + k, d, x, y, NULL);
}
static void re32(Tr *t, bool sign) { // mục trên cùng (8 byte): giữ 32 bit thấp, mở rộng theo dấu hay bằng 0
    Ent a = pop(t); if (t->fail) return; if (a.k == E_C8) { push_c8(t, sign ? (i64)(i32)a.imm : (i64)(u32)a.imm, V_I8, NULL); return; }
    const i32 s = src(t, &a), d = pushv(t, V_I8); emit(t, sign ? OP_SX48 : OP_ZX48, d, s, 0, NULL);
}
static void binary(Tr *t, int k) { // số cỡ con trỏ của chương trình 32 bit: tính bằng 64 bit rồi đưa về dạng chuẩn
    if (!PTR32 || t->sp < 2) { binary64(t, k); return; }
    const Ent *a = &t->st[t->sp - 2], *b = a + 1; const bool wa = a->v == V_I8 && a->k != E_ADDR, sh = k >= B_SHL; const bool nat = (a->nat || b->nat) && (wa ? a->nat : a->v == V_I4) && (b->v == V_I8 && b->k != E_ADDR ? b->nat || sh : b->v == V_I4) && (wa || !sh);
    if (!nat) { binary64(t, k); return; }
    if (k == B_DIVU || k == B_REMU) { Ent y = pop(t); as_v(t, &y, V_I8); Ent x = pop(t); as_v(t, &x, V_I8); const i32 ys = src(t, &y); emit(t, OP_ZX48, y.home, ys, 0, NULL); const i32 xs = src(t, &x); emit(t, OP_ZX48, x.home, xs, 0, NULL); push_raw(t, E_HOME, V_I8, NULL, 8); push_raw(t, E_HOME, V_I8, NULL, 8); }
    else if (k == B_SHRU) { Ent y = pop(t); as_v(t, &y, V_I4); home(t, &y); Ent x = pop(t); const i32 xs = src(t, &x); emit(t, OP_ZX48, x.home, xs, 0, NULL); push_raw(t, E_HOME, V_I8, NULL, 8); push_raw(t, E_HOME, V_I4, NULL, 8); }
    binary64(t, k); if (t->fail) return;
    if (k != B_AND && k != B_OR && k != B_XOR && k != B_SHR) re32(t, true);
    t->st[t->sp - 1].nat = 1;
}
static void pair(Tr *t, Ent *a, Ent *b) { // hai vế so sánh cùng loại
    if (a->v == V_F || a->v == V_D || b->v == V_F || b->v == V_D) { const u8 v = a->v == V_D || b->v == V_D ? V_D : V_F; as_v(t, a, v); as_v(t, b, v); }
    else if (a->v != b->v && (a->v != V_I4 || b->v != V_I4)) { as_v(t, a, V_I8); as_v(t, b, V_I8); }
}
enum { C_EQ, C_NE, C_LT, C_LE, C_GT, C_GE, C_LTU, C_LEU, C_GTU, C_GEU };
static const u8 c_swap[] = { C_EQ, C_NE, C_GT, C_GE, C_LT, C_LE, C_GTU, C_GEU, C_LTU, C_LEU };
static int cmp_ops(Tr *t, Ent *a, Ent *b, int *k, i32 *x, i32 *y) { // trả về độ lệch họ lệnh (4, 8, 4I, 8I, F, D)
    pair(t, a, b);
    if (a->v == V_F || a->v == V_D) { *y = src(t, b); *x = src(t, a); return a->v == V_F ? 40 : 50; }
    const bool w = a->v != V_I4;
    if ((a->k == E_C4 || a->k == E_C8) && !(b->k == E_C4 || b->k == E_C8)) { Ent s = *a; *a = *b; *b = s; *k = c_swap[*k]; }
    if ((b->k == E_C4 || b->k == E_C8) && b->imm == (i32)b->imm && !(w && *k >= C_LTU && b->imm < 0)) { *x = src(t, a); *y = (i32)b->imm; return w ? 30 : 20; }
    *y = src(t, b); *x = src(t, a); return w ? 10 : 0;
}
static void compare(Tr *t, int k) { Ent b = pop(t), a = pop(t); if (t->fail) return; i32 x, y; const int f = cmp_ops(t, &a, &b, &k, &x, &y); const i32 d = pushv(t, V_I4); t->st[t->sp - 1].c = K.boolean; emit(t, OP_CEQ4 + f + k, d, x, y, NULL); }
static void cond_branch(Tr *t, int k, u32 target) {
    Ent b = pop(t), a = pop(t); if (t->fail) return; i32 x, y; const int f = cmp_ops(t, &a, &b, &k, &x, &y); flush(t); branch(t, OP_BEQ4 + f + k, x, y, target);
}
static void bool_branch(Tr *t, bool sense, u32 target) {
    Ent a = pop(t); if (t->fail) return;
    if (a.k == E_HOME && a.ins >= 0 && (u32)a.ins == t->n - 1 && t->n > t->blk && t->code[a.ins].h >= OP_CEQ4 && t->code[a.ins].h <= OP_CGEUD) { // so sánh rồi nhảy: gộp làm một
        const Ins c = t->code[a.ins]; int f = (int)(c.h - OP_CEQ4) / 10 * 10, k = (int)(c.h - OP_CEQ4) % 10;
        if (!sense) { static const u8 inv[] = { C_NE, C_EQ, C_GE, C_GT, C_LE, C_LT, C_GEU, C_GTU, C_LEU, C_LTU }, finv[] = { C_NE, C_EQ, C_GEU, C_GTU, C_LEU, C_LTU, C_GE, C_GT, C_LE, C_LT }; k = f >= 40 ? finv[k] : inv[k]; }
        t->n--; flush(t); branch(t, OP_BEQ4 + f + k, c.a, c.b, target); return;
    }
    if (a.k == E_C4 || a.k == E_C8) { flush(t); if ((a.imm != 0) == sense) branch(t, OP_BR, 0, 0, target); else if (target < t->cx->size) save_shape(t, t->cx, target); return; } // nhánh không đi vẫn phải ghi dạng ngăn xếp cho khối đích
    if (a.k == E_ADDR) { flush(t); if (sense) branch(t, OP_BR, 0, 0, target); else if (target < t->cx->size) save_shape(t, t->cx, target); return; }
    const i32 s = src(t, &a); flush(t);
    branch(t, a.v == V_I4 ? (sense ? OP_BT4 : OP_BF4) : (sense ? OP_BT8 : OP_BF8), s, 0, target);
}
static void unary(Tr *t, bool neg) {
    const bool nat = PTR32 && t->sp && t->st[t->sp - 1].nat && t->st[t->sp - 1].v == V_I8;
    Ent a = pop(t); if (t->fail) return; const i32 s = src(t, &a), d = pushv(t, a.v); t->st[t->sp - 1].c = a.c;
    emit(t, neg ? (a.v == V_I4 ? OP_NEG4 : a.v == V_F ? OP_NEGF : a.v == V_D ? OP_NEGD : OP_NEG8) : a.v == V_I4 ? OP_NOT4 : OP_NOT8, d, s, 0, NULL);
    if (nat) { if (neg) re32(t, true); t->st[t->sp - 1].nat = 1; }
}
static void conv64(Tr *t, u8 to, bool un) { // to: S_*, với S_I8 cho cả i, u; un: nguồn không dấu (chỉ cho r.un và u8/u)
    Ent a = pop(t); if (t->fail) return;
    if (a.k == E_ADDR) home(t, &a);
    if (to == S_R4 || to == S_R8) {
        if (a.v == V_F || a.v == V_D) { const u8 v = to == S_R4 ? V_F : V_D; if (a.v == v) { Ent *e = push_raw(t, a.k, a.v, a.c, 8); const i32 h = e->home; *e = a; e->home = h; return; } const i32 s = src(t, &a), d = pushv(t, v); emit(t, v == V_F ? OP_DF : OP_FD, d, s, 0, NULL); return; }
        const i32 s = src(t, &a), d = pushv(t, to == S_R4 ? V_F : V_D);
        emit(t, (a.v == V_I4 ? (un ? OP_U4F : OP_I4F) : (un ? OP_U8F : OP_I8F)) + (to == S_R8), d, s, 0, NULL); return;
    }
    if (a.v == V_F || a.v == V_D) {
        if (a.v == V_F && to != S_I4) as_v(t, &a, V_D);
        const i32 s = src(t, &a), d = pushv(t, to == S_I8 ? V_I8 : V_I4);
        emit(t, to == S_I8 ? (un ? OP_DU8 : OP_DI8) : to == S_U4 ? OP_DU4 : a.v == V_F ? OP_FI4 : OP_DI4, d, s, 0, NULL);
        if (to < S_I4) emit(t, op_mov[to], d, d, 0, NULL);
        return;
    }
    if (a.k == E_C4 || a.k == E_C8) {
        i64 v = a.imm; if (a.k == E_C4 && un) v = (u32)v;
        if (to == S_I8) { push_c8(t, v, V_I8, un ? K.u8_ : K.i8); return; }
        push_c4(t, to == S_I1 ? (i8)v : to == S_U1 ? (u8)v : to == S_I2 ? (i16)v : to == S_U2 ? (u16)v : (i32)v); return;
    }
    if (to == S_I8) { if (a.v != V_I4) { Ent *e = push_raw(t, a.k, V_I8, a.c, 8); const i32 h = e->home; *e = a; e->home = h; e->v = V_I8; e->exact = 0; return; } const i32 s = src(t, &a), d = pushv(t, V_I8); emit(t, un ? OP_ZX48 : OP_SX48, d, s, 0, NULL); return; }
    if (to == S_I4 || to == S_U4) { Ent *e = push_raw(t, a.k, V_I4, a.c, 8); const i32 h = e->home; *e = a; e->home = h; e->v = V_I4; return; }
    const i32 s = src(t, &a), d = pushv(t, V_I4); emit(t, op_mov[to], d, s, 0, NULL);
}
static bool is_nat(Tr *t) { return PTR32 && t->sp && t->st[t->sp - 1].nat && t->st[t->sp - 1].v == V_I8; }
static void conv(Tr *t, u8 to, bool un) { if (un && is_nat(t)) re32(t, false); conv64(t, to, un); if (PTR32 && t->sp) t->st[t->sp - 1].nat = 0; }
static void conv_nat(Tr *t, bool un) { // conv.i, conv.u
    if (!PTR32) { conv64(t, S_I8, un); return; } if (!t->sp) { pop(t); return; }
    const Ent *e = &t->st[t->sp - 1]; if (is_nat(t)) return;
    if (e->k == E_ADDR || e->v == V_REF) { conv64(t, S_I8, un); t->st[t->sp - 1].nat = 1; return; } // địa chỉ: luôn dưới 2 GB
    conv64(t, S_I8, un); if (t->fail) return; if (!(t->n && t->code[t->n - 1].h == OP_SX48 && t->st[t->sp - 1].ins == (i32)t->n - 1)) re32(t, true); t->st[t->sp - 1].nat = 1;
}
static void conv_ovf64(Tr *t, u8 to_et, bool un) { Ent a = pop(t); if (t->fail) return; if (a.v == V_F) as_v(t, &a, V_D); const i32 s = src(t, &a), d = pushv(t, to_et == ET_I8 || to_et == ET_U8 ? V_I8 : V_I4); emit(t, OP_CONVO, d, s, to_et | un << 8 | (a.v == V_D ? 2 : a.v == V_I4 ? 0 : 1) << 9, NULL); }
static void conv_ovf(Tr *t, u8 to_et, bool un) { if (un && is_nat(t)) re32(t, false); conv_ovf64(t, to_et, un); }
static void conv_ovf_nat(Tr *t, u8 to_et, bool un) { if (!PTR32) { conv_ovf64(t, to_et, un); return; } conv_ovf(t, to_et == ET_I8 ? ET_I4 : ET_U4, un); if (t->fail) return; Ent a = pop(t); as_v(t, &a, V_I8); push_raw(t, E_HOME, V_I8, NULL, 8)->nat = 1; }
static void arith_ovf(Tr *t, int op) {
    if (PTR32 && t->sp >= 2) { Ent *y = &t->st[t->sp - 1], *x = y - 1; if ((x->nat || y->nat) && (x->nat || x->v == V_I4) && (y->nat || y->v == V_I4)) { Ent b = pop(t), a = pop(t); const i32 q = src(t, &b), p = src(t, &a), d = pushv(t, V_I4); emit(t, op, d, p, q, NULL); Ent r = pop(t); as_v(t, &r, V_I8); push_raw(t, E_HOME, V_I8, NULL, 8)->nat = 1; return; } }
    Ent b = pop(t), a = pop(t); if (t->fail) return; pair(t, &a, &b); const bool w = a.v != V_I4; const i32 y = src(t, &b), x = src(t, &a), d = pushv(t, w ? V_I8 : V_I4); emit(t, op + (w ? 6 : 0), d, x, y, NULL); }

// ---- gọi phương thức ----
static bool need_init(Class *c) { return c->has_cctor && dom_neutral(c) ? true : c->has_cctor && atomic_load_explicit(&c->init, memory_order_acquire) != 2; }
static void cinit(Tr *t, Class *c) { // trước khi chạm trường tĩnh, phương thức tĩnh, ctor
    cls_members(c);
    if (!c->has_cctor) { if (!c->init) atomic_store(&c->init, 2); return; }
    if (!need_init(c)) return;
    for (Ctx *x = t->cx; x; x = x->up) { if (x->m->cls == c && !x->inl && !(x->m == c->cctor)) { if ((x->m->flags & M_STATIC) || !strcmp(x->m->name, ".ctor")) { if (!c->before_field_init) return; } } if (x->m == c->cctor) return; }
    for (u32 i = t->n; i-- > t->blk;) if ((t->code[i].h == OP_CINIT || t->code[i].h == OP_DCINIT) && t->code[i].p == c) return;
    flush_vol(t); emit(t, dom_neutral(c) ? OP_DCINIT : OP_CINIT, 0, 0, 0, c);
}
static bool translate_body(Tr *t, Ctx *cx, Body *b);
static bool crawl_name(Method *m);
// trường của đối tượng MarshalByRefObject khác `this`: có thể là proxy
// OP_PXFLD thay ô chứa proxy bằng một đối tượng tạm mang giá trị trường lấy từ xa, nên lệnh đọc ghi thường ngay sau vẫn đúng; ghi xong OP_PXFST gửi giá trị đi.
static bool px_far(Tr *t, Ent *a, Field *f) { return px_mode && a->v == V_REF && !(a->k == E_SLOT && !a->off && t->cx->m->hasthis && !px_cbo(f->cls)) && px_mbr(f->cls); }
static void px_own(Tr *t, Ent *a) { const i32 s = src(t, a); if (s != a->home) emit(t, OP_MOV8, a->home, s, 0, NULL); *a = (Ent){ .k = E_HOME, .v = V_REF, .c = a->c, .home = a->home, .size = 8, .ins = -1 }; }
static bool gives_up(Method *m) { return crawl_name(m) || com_hook(m) || (px_mode && m->hasthis && px_mbr(m->cls) && strcmp(m->name, ".ctor")) || (m->flags & (M_ABSTRACT | M_PINVOKE | 0x8000 /* RequireSecObject: .NET Framework không nội tuyến */)) || m->is_icall || m->wrap || m->no_inline || (m->iflags & (MI_ICALL | MI_RUNTIME | MI_SYNC | MI_NOINLINE)) || m->vararg || (m->im->corlib && cls_custom_attr(m->im, m->row << 5, "System.Security", "DynamicSecurityMethodAttribute")); } // thuộc tính này trong mscorlib kèm nghĩa NoInlining
static int inline_state(Method *m) { // 1: có thể chép vào nơi gọi
    if (m->inl_state) return m->inl_state;
    int s = 2; Body b;
    if (!gives_up(m) && strcmp(m->name, ".cctor") && method_body(m, &b) && b.size <= 48 && !b.neh) {
        s = 1; u32 calls = 0;
        for (u32 i = 0; i < b.size && s == 1;) {
            const u8 *p = b.il + i; const u8 o = *p; const u32 n = il_len(p);
            if (o == 0x7a || o == 0x27 || o == 0x29 || o == 0x45 || o == 0xc2 || o == 0xc6 || o == 0xdd || o == 0xde || (o == 0xfe && (p[1] == 0x00 || p[1] == 0x0f || p[1] == 0x06 || p[1] == 0x07 || p[1] == 0x11 || p[1] == 0x14 || p[1] == 0x1a || p[1] == 0x1d))) s = 2;
            if ((o >= 0x2b && o <= 0x37 && (i8)p[1] < 0) || (o >= 0x38 && o <= 0x44 && (i32)R32(p + 1) < 0)) s = 2; // không chép vòng lặp
            if (o == 0x28 || o == 0x6f || o == 0x73) calls++;
            i += n;
        }
        if (calls > 2 || (calls && b.size > 32)) s = 2;
    }
    return m->inl_state = (u8)s;
}
static bool crawl_name(Method *m) { // phương thức hỏi ai gọi mình
    if (!m->im->corlib) return false;
    return !strcmp(m->name, "GetCallingAssembly") || !strcmp(m->name, "GetExecutingAssembly") || !strcmp(m->name, "GetCurrentMethod") || !strcmp(m->name, "get_StackTrace") || (!strcmp(m->cls->name, "StackTrace") && !strcmp(m->name, ".ctor")) || (!strcmp(m->cls->name, "StackFrame") && !strcmp(m->name, ".ctor")) ||
        (!strcmp(m->cls->name, "Activator") && !strcmp(m->name, "CreateInstance"));
}
static bool try_inline(Tr *t, Method *m, Ent *args, u32 n, i32 res_home, Class *thisc) { // args đã pop; ô nhà của chúng vẫn dưới t->top
    if (t->depth >= 6 || t->ninl >= 65000 || t->inl_total > 1500 || inline_state(m) != 1) return false;
    for (Ctx *x = t->cx; x; x = x->up) if (x->m == m) return false;
    Body b; if (!method_body(m, &b)) return false;
    mth_sig(m); if (bad(t)) return false;
    const u32 n0 = t->n, sp0 = t->sp, nfix0 = t->nfix, blk0 = t->blk; const i32 top0 = t->top; Ent keep[16]; if (n > 16) return false;
    memcpy(keep, args, n * sizeof *args); Ent small[32], *stk = sp0 <= 32 ? small : malloc(sp0 * sizeof *stk); memcpy(stk, t->st, sp0 * sizeof *stk);
    Ctx cx = { .m = m, .im = m->im, .il = b.il, .size = b.size, .g = mth_ctx(m), .up = t->cx, .inl = true, .ret_home = res_home, .thisc = thisc };
    ctx_alloc(&cx, n); cx.args = args; cx.nargs = n;
    find_leaders(&cx);
    bool multi = false; for (u32 i = 1; i < b.size; i++) if (cx.lead[i]) multi = true;
    for (u32 i = 0; i < b.size;) { // biến nào bị ghi hay lấy địa chỉ
        const u8 *p = b.il + i; u32 k = ~0u; if (*p == 0x0f || *p == 0x10) k = p[1]; else if (*p == 0xfe && (p[1] == 0x0a || p[1] == 0x0b)) k = R16(p + 2);
        if (k < n) cx.av[k].addr = 1;
        i += il_len(p);
    }
    for (u32 i = 0; i < n; i++) {
        Class *pc = m->hasthis ? (i ? m->params[i - 1] : m->cls->is_vt ? cls_byref(m->cls) : m->cls) : m->params[i];
        coerce(t, &args[i], pc);
        if (cx.av[i].addr || (args[i].k == E_SLOT && args[i].vol)) home(t, &args[i]);
        cx.av[i].c = pc; cx.av[i].v = vk(pc); cx.av[i].small = pc->st < S_I4; cx.av[i].off = args[i].home;
        if (pc->st < S_I4 && cx.av[i].addr) cx.av[i].small = 1;
        if (args[i].k == E_HOME) { args[i].ins = -1; if (!cx.av[i].addr) { args[i].k = E_SLOT; args[i].off = args[i].home; } }
        if (args[i].v != V_VT && args[i].c == NULL) args[i].c = pc;
    }
    if (multi) flush(t);
    cx.base_n = t->sp; t->cx = &cx; t->depth++; const u32 il0 = t->il; const u16 iid0 = t->iid;
    { if (!(t->ninl & (t->ninl + 1))) t->inl = realloc(t->inl, (2 * (size_t)t->ninl + 2) * sizeof *t->inl); t->inl[++t->ninl] = (Inl){ m, il0, iid0 }; t->iid = (u16)t->ninl; }
    bool ok = translate_body(t, &cx, &b);
    t->il = il0; t->iid = iid0; t->depth--; t->cx = cx.up;
    if (!ok || t->abort_inline || t->fail) {
        extern void clr_clear_type_error(void); clr_clear_type_error();
        t->fail = false; t->abort_inline = false; t->n = n0; t->nfix = nfix0; t->sp = sp0; t->top = top0; t->blk = blk0; memcpy(t->st, stk, sp0 * sizeof *stk); memcpy(args, keep, n * sizeof *args); m->inl_state = 2; ok = false;
        goto out;
    }
    for (u32 i = nfix0; i < t->nfix; i++) if (t->fix[i].cx == &cx) { // sửa nhảy của phần vừa chép
        Fix *f = &t->fix[i]; const u32 to = f->il == ~0u ? t->n : cx.at[f->il]; f->cx = NULL; f->il = to;
    }
    t->inl_total += t->n - n0;
out:
    if (stk != small) free(stk); ctx_free(&cx);
    return ok;
}
static void set_args(Tr *t, Ent *e, u32 n, i32 shift) { for (u32 i = n; i--;) { if (!shift) home(t, &e[i]); else { Ent x = e[i]; put(t, &x, e[i].home + shift); } } const i32 end = n ? e[n - 1].home + e[n - 1].size + shift : t->top + shift; if (end > t->max) t->max = end; }
static bool intrinsic(Tr *t, Method *m, Ent *a, u32 n);
// Lời gọi vararg: các tham số sau "..." gói vào một object[] { kiểu, giá trị đóng hộp, kiểu, giá trị... } đặt ở ô ẩn ngay sau tham số cố định.
// Hàm được gọi đọc nó qua __arglist (RuntimeArgumentHandle) và ArgIterator, xem ai_* trong clr_ic_refl.c.
static void va_pack(Tr *t, Image *im, u32 tok, const GCtx *g) {
    Class *x[128]; const u32 n = sig_extra(im, tok, g, x, 128); if (n == ~0u) { bad(t); t->fail = true; return; } if (t->sp < n) { t->fail = true; return; }
    Class *const ac = K.a_object; cls_layout(ac); cls_vtable(ac); push_c8(t, 2 * n, V_I8, NULL); { Ent k = pop(t); const i32 s = src(t, &k), d = push(t, ac); emit(t, OP_NEWARR, d, s, 0, ac); }
    const Ent arr = t->st[t->sp - 1]; const u32 at = t->sp - 1 - n;
    for (u32 i = 0; i < n; i++) {
        Class *c = x[i]; Ent v = t->st[at + i]; cls_layout(c); cls_vtable(c); if (cls_nullable_arg(c) || c->is_byreflike) clr_unsupported("tham số vararg kiểu %s", c->name); coerce(t, &v, c); i32 s = src(t, &v);
        if (c->st != S_REF) { cls_ready(c); const i32 d = push(t, K.object); emit(t, OP_BOX, d, s, 0, c->is_vt ? c : K.i); s = d; }
        push_c8(t, (i64)type_object(t->t, c), V_REF, K.type); Ent ty = pop(t); const i32 ts = src(t, &ty); t->top = ty.home + 8; Ent k0 = { .k = E_C4, .v = V_I4, .imm = 2 * i, .home = t->top }, k1 = k0; k1.imm++; const i32 room = t->top + 8; t->top += 16; if (t->top > t->max) t->max = t->top;
        i32 k = src(t, &k0); emit(t, OP_STE8, arr.home, k, ts, PU(8)); k1.home = room; k = src(t, &k1); emit(t, OP_STE8, arr.home, k, s, PU(8)); while (t->sp > at + n + 1) pop(t); t->top = arr.home + 8;
    }
    if (bad(t)) return; const i32 to = n ? t->st[at].home : arr.home; if (to != arr.home) emit(t, OP_MOV8, to, arr.home, 0, NULL); t->st[at] = arr; t->st[at].home = to; t->st[at].ins = -1; t->sp = at + 1; t->top = to + 8;
}
static Method *va_pinvoke(Tr *t, Method *m, Image *im, u32 tok, const GCtx *g) { // P/Invoke vararg: mỗi chỗ gọi thành một hàm thường có đủ tham số
    Class *x[64]; const u32 n = sig_extra(im, tok, g, x, 64); if (n == ~0u) { bad(t); t->fail = true; return m; } Method *v = perm(sizeof *v); *v = *m; v->ins = NULL; v->native = NULL; v->icall = NULL; v->vararg = 0; v->argsize -= 8; v->params = perm((m->nparams + n + 1) * sizeof(Class *)); memcpy(v->params, m->params, m->nparams * sizeof(Class *));
    for (u32 i = 0; i < n; i++) { cls_layout(x[i]); v->params[v->nparams++] = x[i]; v->argsize += (x[i]->vsize + 7) & ~7u; } return v;
}
static void access_check(Tr *t, Method *m, Field *f) { // không có quyền thì ném đúng lúc chạy tới lệnh này, như .NET
    Method *const from = t->cx->m; Class *const o = m ? m->cls : f->cls; const u32 vis = (m ? m->flags : f->flags) & 7;
    Image *const im = from->im; if (from->body || from->wrap || (o->im == im && (vis == 6 || vis == 3) && !o->nest) || (im->dyn && (dyn_home(im) != im || vis != 1)) || acc_member(from->cls, o, vis)) return; // DynamicMethod: không xét; assembly động chỉ xét private, vì mscorlib cũng tự dựng assembly động dùng thành viên internal của nó (GetTypeFromCLSID)
    if (im->corlib || im->t[T_DECLSEC].rows || cls_custom_attr(im, 1 << 5 | 14, "System.Runtime.CompilerServices", "IgnoresAccessChecksToAttribute")) return; // assembly xin SkipVerification thì .NET không xét
    void **v = perm(3 * sizeof *v); v[0] = from; v[1] = m; v[2] = f; flush_vol(t); emit(t, OP_NOACC, 0, 0, 0, v);
}
static void do_call(Tr *t, Method *m, bool virt, Class *constr) {
    mth_sig(m); if (bad(t)) return;
    const u32 n = m->nparams + m->hasthis + m->vararg; Ent args[260]; if (n > 256 || t->sp < n) { pop(t); t->fail = true; return; }
    for (u32 i = n; i--;) { args[i] = pop(t); }
    for (u32 i = n; i--;) { const u32 pi = i - m->hasthis; if (pi == m->nparams && (i || !m->hasthis)) continue; if (!m->hasthis || i) coerce(t, &args[i], m->params[pi]); else if (args[0].v == V_I4) as_v(t, &args[0], V_I8); }
    if (t->fail) return;
    const i32 base = t->top; const bool has_ret = m->ret->st != S_VOID; bool direct = !virt; bool tail = t->tail; t->tail = false;
    for (u32 i = 0; tail && i < n; i++) if (args[i].k == E_ADDR  || (!i && m->hasthis && m->cls->is_vt)) tail = false;
    if (constr && m->hasthis) {
        cls_layout(constr);
        if (constr->st == S_REF && !constr->is_vt) { Ent p = args[0]; const i32 s = src(t, &p); emit(t, OP_LD8, p.home, s, 0, NULL); args[0] = p; args[0].k = E_HOME; args[0].ins = -1; args[0].vol = 0; args[0].exact = 0; args[0].c = constr; }
        else {
            Method *r = vt_find(constr, m); if (bad(t)) return;
            if (!r) { clr_type_error("System", "EntryPointNotFoundException", "Entry point was not found."); t->fail = true; return; }
            if (r->cls == constr) { m = r; mth_sig(m); direct = true; }
            else { // Object.ToString... trên kiểu giá trị: đóng hộp
                Ent p = args[0]; cls_vtable(constr); const i32 tmp = base + (i32)0; (void)tmp;
                i32 v; if (p.k == E_ADDR) v = p.off; else { const i32 s = src(t, &p); v = t->max; t->max += slot_size(constr) + 8; const u32 vs = constr->vsize; emit(t, constr->st == S_VT ? OP_LDV : op_ld[constr->st], v, s, 0, PU(vs)); }
                emit(t, OP_BOX, p.home, v, 0, constr); args[0] = p; args[0].k = E_HOME; args[0].ins = -1; args[0].vol = 0; args[0].c = constr; m = r; mth_sig(m); direct = true;
            }
        }
    }
    if (virt && !direct) {
        Method *b = m->gdef ? m->gdef : m;
        if (!(b->flags & M_VIRTUAL)) direct = true;
        else if ((b->flags & M_FINAL) || (m->cls->flags & 0x100 && !m->cls->is_iface)) direct = true;
        else if (args[0].exact && args[0].c && args[0].c->kind <= K_INST) { Method *r = vt_find(args[0].c, m); if (r && !r->cls->is_vt) { m = r; mth_sig(m); direct = true; } if (bad(t)) return; }
    }
    if (m->cls == K.object && !strcmp(m->name, ".ctor")) return;
    if (direct && intrinsic(t, m, args, n)) return;
    if (direct) { if (!m->hasthis || !strcmp(m->name, ".ctor") || !m->cls->before_field_init) { if (!(m->cls->before_field_init)) cinit(t, m->cls); } }
    if (bad(t)) return;
    if (crawl_name(m)) m->crawls = 1;
    if (m->crawls) { t->cx->m->crawls = 1; if (t->cx->inl) t->abort_inline = true; }
    flush_vol(t);
    t->top = base + (n ? args[n - 1].home + args[n - 1].size - base : 0); if (t->top > t->max) t->max = t->top;
    if (direct && !tail && !m->is_open && !(m->iflags & MI_NOINLINE)) {
        bool nullck = virt && m->hasthis && args[0].k != E_ADDR && !args[0].exact && !(t->cx->m->hasthis && args[0].k == E_SLOT && !t->cx->inl && args[0].off == 0 && !t->cx->av[0].addr);
        if (inline_state(m) == 1) {
            const u32 n0 = t->n; const i32 top1 = t->top;
            if (nullck) { const i32 s = src(t, &args[0]); emit(t, OP_NULLCK, 0, s, 0, NULL); }
            const i32 rs = has_ret ? slot_size(m->ret) : 0; if (base + rs > t->max) t->max = base + rs;
            if (t->top < base + rs) t->top = base + rs;
            if (try_inline(t, m, args, n, base, n && m->hasthis ? args[0].c : NULL)) { // kết quả nằm ở ô nhà `base`
                t->top = base; t->blk = t->cx == NULL ? 0 : t->blk;
                if (has_ret) { Ent r = t->st[t->sp]; push(t, m->ret); Ent *e = &t->st[t->sp - 1]; if (r.k != E_HOME) { const i32 h = e->home; const u8 v0 = e->v; Class *c0 = e->c; if (r.v != v0) { r.home = h; coerce(t, &r, m->ret); } r.home = h; if (!r.c || r.c != c0) { if (!r.exact) r.c = c0; } r.size = e->size; *e = r; } else { e->ins = r.ins; } }
                return;
            }
            t->n = n0; t->top = top1; if (m->crawls) { t->cx->m->crawls = 1; if (t->cx->inl) { t->abort_inline = true; return; } }
        }
        (void)nullck;
    }
    t->top = base;
    set_args(t, args, n, 0);
    CallCache *cc = NULL; int op = OP_CALL; void *p = m; i32 b = 0;
    if (!direct) {
        Method *bd = m->gdef ? m->gdef : m;
        if (m->cls->is_iface || m->gdef) { cls_vtable(m->cls); cc = perm(sizeof *cc); cc->decl = m; p = cc; op = OP_CALLC; }
        else { cls_vtable(m->cls); op = OP_CALLV; b = bd->slot; if (b < 0) { op = OP_CALLN; } }
    } else if (m->cls->is_dlg && m == m->cls->invoke) { op = OP_DLGINV; }
    else if ((m->flags & M_ABSTRACT) || (!m->is_icall && !m->is_pinvoke && !m->wrap && m->iflags & MI_RUNTIME && !m->cls->is_dlg)) op = OP_CALL;
    else if (m->is_icall && !(m->iflags & MI_SYNC) && !(px_mode && m->hasthis && px_mbr(m->cls)) && (m->icall || (m->icall = icall_find(m)))) { op = OP_CALLIC; if (virt && m->hasthis) emit(t, OP_NULLCK, 0, base, 0, NULL); }
    else if (virt && m->hasthis) op = OP_CALLN;
    if (bad(t)) return;
    if (tail && (op == OP_CALL || op == OP_CALLN || op == OP_CALLV || op == OP_CALLC)) emit(t, OP_TAIL, 0, base, op, NULL);
    if (has_ret) { const i32 d = push(t, m->ret); emit(t, op, d, base, b, p); if (m->ret->st < S_I4 && op == OP_CALLIC) emit(t, op_mov[m->ret->st], d, d, 0, NULL); }
    else { if (base + 8 > t->max) t->max = base + 8; emit(t, op, base, base, b, p); }
}
static void do_newobj(Tr *t, Method *m) {
    Class *c = m->cls; mth_sig(m); cls_layout(c); cls_vtable(c); if (unlikely((c->gdef ? c->gdef : c)->lack != NULL)) { extern void cls_ready(Class *); cls_ready(c); } if (bad(t)) return; if (m->vararg) clr_unsupported("hàm tạo vararg của %s", c->name);
    if (crawl_name(m)) { m->crawls = t->cx->m->crawls = 1; if (t->cx->inl) { t->abort_inline = true; return; } }
    const u32 n = m->nparams; Ent args[260]; if (n > 256 || t->sp < n) { t->fail = true; return; }
    for (u32 i = n; i--;) { args[i] = pop(t); }
    for (u32 i = n; i--;) coerce(t, &args[i], m->params[i]);
    if (t->fail) return;
    const i32 base = t->top; flush_vol(t);
    if (c == K.string) { // ctor của String: InternalCall trả về chuỗi
        set_args(t, args, n, 0); if (!m->icall) m->icall = icall_find(m); const i32 d = push(t, c); if (base + 8 > t->max) t->max = base + 8; emit(t, OP_CALLIC, d, base, 0, m); return;
    }
    if (c->gdef && c->is_vt && c->im->corlib && !strcmp(c->name, "ByReference`1")) { const i32 s = src(t, &args[0]), d = push(t, c); emit(t, OP_MOV8, d, s, 0, NULL); return; }
    if (c->kind == K_MDARRAY || c->kind == K_SZARRAY) { set_args(t, args, n, 0); const i32 d = push(t, c); emit(t, OP_NEWMD, d, base, (i32)n, c); return; }
    if (c->is_dlg) { const i32 f = src(t, &args[1]), o = src(t, &args[0]), d = push(t, c); t->st[t->sp - 1].exact = 1; emit(t, OP_NEWDLG, d, o, f, c); return; }
    if (c->is_abstract) { clr_type_error("System", "MemberAccessException", "Cannot create an abstract class."); t->fail = true; return; }
    if (!c->before_field_init) cinit(t, c); // beforefieldinit: chỉ khi chạm trường tĩnh
    cls_statics(c); if (bad(t)) return;
    if (c->is_vt) { // giá trị ở ô nhà, `this` là địa chỉ của nó
        const i32 vs = slot_size(c), end = n ? args[n - 1].home + args[n - 1].size : base;
        // giá trị phải nằm ngoài vùng tham số cho tới khi ctor xong
        const i32 tmp = end; t->top = tmp + vs; if (t->top > t->max) t->max = t->top;
        emit(t, vs == 8 ? OP_ZERO8 : OP_ZERO, tmp, 0, vs, NULL);
        note(t, tmp, (u32)vs); Ent a2[261]; a2[0] = (Ent){ .k = E_ADDR, .v = V_I8, .off = tmp, .home = t->top, .size = 8, .ins = -1 }; t->top += 8; memcpy(a2 + 1, args, n * sizeof *args); if (t->top > t->max) t->max = t->top;
        const u32 n0 = t->n; const i32 top1 = t->top;
        bool done = false;
        if (!m->is_open && inline_state(m) == 1 && n < 15) { done = try_inline(t, m, a2, n + 1, t->top, NULL); if (!done) { t->n = n0; } t->top = top1; }
        if (!done) {
            i32 at = tmp + vs; Ent th = { .k = E_ADDR, .v = V_I8, .off = tmp }; put(t, &th, at); i32 q = at + 8;
            for (u32 i = 0; i < n; i++) { Ent x = args[i]; put(t, &x, q); q += x.size; }
            if (q > t->max) t->max = q;
            emit(t, OP_CALL, at, at, 0, m);
        }
        t->top = base; const i32 d = push(t, c); emit(t, c->st == S_VT ? (vs == 8 ? OP_MOV8 : vs == 16 ? OP_MOV16 : OP_MOVV) : op_mov[c->st], d, tmp, vs, NULL);
        return;
    }
    const bool px = px_mode && px_mbr(c); // có thể là ContextBoundObject
    if (!px && !m->is_open && !m->is_icall && inline_state(m) == 1 && n < 15) { // cấp phát rồi chép thân ctor vào đây
        const i32 end = n ? args[n - 1].home + args[n - 1].size : base; const u32 n0 = t->n;
        Ent a2[16]; a2[0] = (Ent){ .k = E_SLOT, .v = V_REF, .c = c, .exact = 1, .off = end, .home = end, .size = 8, .ins = -1 }; memcpy(a2 + 1, args, n * sizeof *args);
        t->top = end + 8; if (t->top > t->max) t->max = t->top;
        for (u32 i = 1; i <= n; i++) if (a2[i].k == E_C4 || a2[i].k == E_C8 || a2[i].k == E_ADDR) continue;
        emit(t, OP_NEWALLOC, end, 0, 0, c);
        if (try_inline(t, m, a2, n + 1, end + 8, c)) { t->top = base; if (n0 + 1 == t->n) { t->code[n0].d = push(t, c); t->st[t->sp - 1].ins = (i32)n0; } else { const i32 d = push(t, c); emit(t, OP_MOV8, d, end, 0, NULL); } t->st[t->sp - 1].exact = 1; return; }
        t->n = n0; t->top = base;
    }
    set_args(t, args, n, 16);
    const i32 d = push(t, c); t->st[t->sp - 1].exact = 1; const i32 e = base + 16 + (n ? args[n - 1].home + args[n - 1].size - base : 0); if (e > t->max) t->max = e;
    emit(t, px ? OP_PXNEW : OP_NEWOBJ, d, base + 8, 0, m);
}
static void push_static(Tr *t, Field *f, bool addr) {
    Class *c = f->cls; cls_statics(c); if (bad(t)) return;
    if (f->flags & F_LITERAL) { clr_type_error("System", "MissingFieldException", "Literal field %s", f->name); t->fail = true; return; }
    if (!f->has_rva || c->has_cctor) cinit(t, c);
    cls_layout(f->type);
    if (f->tls || (!f->has_rva && dom_neutral(c))) { const i32 d = pushv(t, V_I8); emit(t, OP_TLSADDR, d, 0, 0, f); if (!addr) { Ent p = pop(t); load_mem(t, f->type, &p, 0); } return; }
    void *at = static_addr(t->t, f);
    if (addr) { push_c8(t, (i64)at, V_I8, NULL); return; }
    const i32 d = push(t, f->type); emit(t, op_lds[f->type->st], d, 0, (i32)f->type->vsize, at);
}
static i32 idx(Tr *t, Ent *e) { if (e->v == V_I4) return src(t, e); if (e->k == E_C8 && (u64)e->imm < 0x7fffffff) { e->k = E_C4; e->v = V_I4; return src(t, e); } const i32 s = src(t, e); emit(t, OP_IDX8, e->home, s, 0, NULL); return e->home; }
static CastCache *cast_cache(Class *c) { CastCache *k = perm(sizeof *k); k->to = c; return k; }
static Class *elem_of(Ent *e) { return e->c && (e->c->kind == K_PTR || e->c->kind == K_BYREF) ? e->c->elem : NULL; }

static void same(Tr *t, Ent *a, Class *c) { Ent *e = push_raw(t, a->k, a->v, c, a->size); const i32 h = e->home; *e = *a; if (a->k == E_HOME && a->home != h) { e->k = E_SLOT; e->off = a->home; } e->home = h; e->c = c; e->exact = 0; e->ins = -1; } // cùng giá trị, kiểu khác
static bool is_m(Method *m, const char *cls, const char *name) { return !strcmp(m->name, name) && !strcmp(m->cls->name, cls); }
// ---- hàm lá của mscorlib viết lại bằng C ----
// Thân IL của chúng là vòng lặp trên bộ nhớ thô hay chữ số: chạy ở mã máy nhanh hơn nhiều lần, kết quả giống hệt. Thứ tự tham số như lời gọi InternalCall.
IC(q_move) { u8 *d = A(u8 *, 0); const u8 *s = A(u8 *, 1); const i32 n = A(i32, 2); if (n <= 0) return; if (!d || !s) throw_nre(t); memmove(d, s, (u32)n); }
IC(q_moveu) { u8 *d = A(u8 *, 0); const u8 *s = A(u8 *, 1); const u32 n = A(u32, 2); if (!n) return; if (!d || !s) throw_nre(t); memmove(d, s, n); }
IC(q_wcpy) { u8 *d = A(u8 *, 0); const u8 *s = A(u8 *, 1); const i32 n = A(i32, 2); if (n <= 0) return; if (!d || !s) throw_nre(t); memmove(d, s, 2 * (size_t)(u32)n); }
IC(q_seqeq) { const u8 *x = A(u8 *, 0), *y = A(u8 *, 1); const u64 n = A(u64, 2); if (n && x != y && (!x || !y)) throw_nre(t); RET(i32, !n || x == y || !memcmp(x, y, n)); }
IC(q_indexc) { // IndexOf(ref char, char, int)
    const ALIAS(u16) *p = A(void *, 0); const u16 v = A(u16, 1); const i32 n = A(i32, 2); i32 i = 0; if (n > 0 && !p) throw_nre(t);
    const u64 pat = v * 0x0001000100010001ull; for (; i + 4 <= n; i += 4) { u64 w; memcpy(&w, p + i, 8); w ^= pat; if ((w - 0x0001000100010001ull) & ~w & 0x8000800080008000ull) break; }
    for (; i < n; i++) if (p[i] == v) { RET(i32, i); return; }
    RET(i32, -1);
}
IC(q_seqcmp) { // SequenceCompareTo(ref char, int, ref char, int)
    const ALIAS(u16) *x = A(void *, 0), *y = A(void *, 2); const i32 nx = A(i32, 1), ny = A(i32, 3), n = nx < ny ? nx : ny; if (n > 0 && x != y && (!x || !y)) throw_nre(t);
    i32 i = 0; if (x == y) i = n; else for (; i + 4 <= n && !memcmp(x + i, y + i, 8); i += 4) {}
    for (; i < n; i++) if (x[i] != y[i]) { RET(i32, (i32)x[i] - y[i]); return; }
    RET(i32, nx - ny);
}
IC(q_hash) { // String.GetLegacyNonRandomizedHashCode: dừng ở chữ 0 đầu tiên như bản gốc
    const String *s = A(String *, 0); if (!s) throw_nre(t);
    const u16 *p = s->ch; u32 h1 = 5381, h2 = 5381, c; while ((c = p[0])) { h1 = h1 * 33 ^ c; if (!(c = p[1])) break; h2 = h2 * 33 ^ c; p += 2; } RET(u32, h1 + h2 * 1566083941u);
}
static inline u32 rol(u32 v, int n) { return v << n | v >> (32 - n); }
static inline void marvin_block(u32 *a, u32 *b) { u32 p = *a, q = *b; q ^= p; p = rol(p, 20); p += q; q = rol(q, 9); q ^= p; p = rol(p, 27); p += q; q = rol(q, 19); *a = p; *b = q; }
IC(q_marvin) { // Marvin.ComputeHash32(ref byte, int, ulong): string.GetHashCode
    const u8 *d = A(u8 *, 0); const i32 n = A(i32, 1); const u64 seed = A(u64, 2); if (n && !d) throw_nre(t);
    u32 p = (u32)seed, q = (u32)(seed >> 32), w; u32 left = (u32)n; for (; left >= 4; d += 4, left -= 4) { memcpy(&w, d, 4); p += w; marvin_block(&p, &q); }
    p += left == 0 ? 0x80u : left == 1 ? 0x8000u | d[0] : left == 2 ? 0x800000u | d[0] | (u32)d[1] << 8 : 0x80000000u | d[0] | (u32)d[1] << 8 | (u32)d[2] << 16;
    marvin_block(&p, &q); marvin_block(&p, &q); RET(u32, q ^ p);
}
static int dec_digits(u32 v, i32 digits, u16 b[], int cap) { int n = 0; do { b[cap - ++n] = (u16)('0' + v % 10); v /= 10; } while (v); while (n < digits && n < cap) b[cap - ++n] = '0'; return n; }
IC(q_dec) { // Number.UInt32ToDecStr(uint, int)
    const u32 v = A(u32, 0); const i32 digits = A(i32, 1); u16 b[16]; const int n = dec_digits(v, digits, b, 16), total = digits > n ? digits : n;
    String *s = str_alloc(t, total); for (int i = 0; i < total - n; i++) s->ch[i] = '0'; memcpy(s->ch + (total - n), b + 16 - n, 2 * (size_t)n); RET(String *, s);
}
IC(q_trydec) { // Number.TryUInt32ToDecStr(uint, int, Span<char>, out int)
    const u32 v = A(u32, 0); const i32 digits = A(i32, 1), room = A(i32, 3); u16 *d = A(u16 *, 2); i32 *out = A(i32 *, 4); u16 b[16]; const int n = dec_digits(v, digits, b, 16), total = digits > n ? digits : n;
    if (total > room) { *out = 0; RET(i32, 0); return; }
    *out = total; for (int i = 0; i < total - n; i++) d[i] = '0'; memcpy(d + (total - n), b + 16 - n, 2 * (size_t)n); RET(i32, 1);
}
static ICall quick_find(Method *m, u32 n) {
    Class *c = m->cls; const char *q = m->name; if (m->ngargs) return NULL;
#define Q(name_, n_) (n == n_ && !strcmp(q, name_))
    if (c == K.string) { if (Q("wstrcpy", 3)) return q_wcpy; if (n == 3 && !strncmp(q, "memcpy", 6)) return q_move; if (Q("GetLegacyNonRandomizedHashCode", 1)) return q_hash; return NULL; }
    if (strcmp(c->ns, "System")) return NULL;
    if (!strcmp(c->name, "Buffer")) { if (n != 3 || m->params[0]->kind != K_PTR) return NULL; if (Q("Memcpy", 3) || Q("memcpy4", 3) || Q("memcpy2", 3) || Q("memcpy1", 3)) return q_move; if (Q("Memmove", 3) && m->params[2] == K.u4) return q_moveu; return NULL; }
    if (!strcmp(c->name, "SpanHelpers")) {
        const Class *e = n && m->params[0]->kind == K_BYREF ? m->params[0]->elem : NULL;
        if (Q("SequenceEqual", 3) && e == K.u1 && m->params[2]->vsize == 8) return q_seqeq; if (Q("IndexOf", 3) && e == K.char_ && m->params[1] == K.char_) return q_indexc; if (Q("SequenceCompareTo", 4) && e == K.char_) return q_seqcmp; return NULL;
    }
    if (!strcmp(c->name, "Marvin")) return Q("ComputeHash32", 3) && m->params[0]->kind == K_BYREF && m->params[0]->elem == K.u1 ? q_marvin : NULL;
    if (!strcmp(c->name, "Number")) {
        if (Q("UInt32ToDecStr", 2)) return q_dec;
        if (Q("TryUInt32ToDecStr", 4)) { Class *s = m->params[2]; cls_layout(s); Field *p = cls_field(s, "_pointer"), *l = cls_field(s, "_length"); return s->vsize == 16 && p && l && !p->offset && l->offset == 8 ? q_trydec : NULL; }
    }
#undef Q
    return NULL;
}
static bool quick_call(Tr *t, Method *m, Ent *a, u32 n) {
    for (u32 i = m->hasthis; i < n; i++) cls_layout(m->params[i - m->hasthis]);
    const ICall f = quick_find(m, n); if (!f) return false;
    m->icall = f; const i32 base = t->top; flush_vol(t); set_args(t, a, n, 0); i32 d = base; if (m->ret->st != S_VOID) d = push(t, m->ret); else if (base + 8 > t->max) t->max = base + 8;
    emit(t, OP_CALLIC, d, base, 0, m); return true;
}
static bool intrinsic(Tr *t, Method *m, Ent *a, u32 n) { // phương thức hay gọi của mscorlib làm bằng một lệnh. a đã pop
    Class *c = m->cls; if (!m->im->corlib) return false;
    if (n && n < 5 && quick_call(t, m, a, n)) return true;
    if (c->gdef && !strcmp(c->name, "ByReference`1")) { // con trỏ tới T gói trong struct: lõi của Span
        if (!strcmp(m->name, "get_Value")) { load_mem(t, K.i, &a[0], 0); t->st[t->sp - 1].c = m->ret; return true; }
        if (!strcmp(m->name, ".ctor")) { store_mem(t, K.i, &a[0], 0, &a[1]); return true; }
    }
    if (c == K.string) {
        if (!strcmp(m->name, "get_Length")) { const i32 s = src(t, &a[0]), d = push(t, K.i4); emit(t, OP_STRLEN, d, s, 0, NULL); return true; }
        if (!strcmp(m->name, "get_Chars")) { const i32 i = src(t, &a[1]), s = src(t, &a[0]), d = push(t, K.char_); emit(t, OP_STRCH, d, s, i, NULL); return true; }
        return false;
    }
    if (c == K.object) {
        if (!strcmp(m->name, "GetType") && n == 1) { const i32 s = src(t, &a[0]), d = push(t, K.type); emit(t, OP_GETTYPE, d, s, 0, NULL); return true; }
        if (!strcmp(m->name, "ReferenceEquals")) { const i32 y = src(t, &a[1]), x = src(t, &a[0]), d = push(t, K.boolean); emit(t, OP_CEQ8, d, x, y, NULL); return true; }
        return false;
    }
    if (c == K.array && m->name[0] != 'U') { if (!strcmp(m->name, "get_Length")) { const i32 s = src(t, &a[0]), d = push(t, K.i4); emit(t, OP_LDLEN, d, s, 0, NULL); return true; } return false; }
    if (!strcmp(c->ns, "System") && !strcmp(c->name, "Math")) {
        int op = -1; Class *p = n ? m->params[0] : NULL;
        if (!strcmp(m->name, "Sqrt")) op = OP_SQRTD; else if (!strcmp(m->name, "Abs")) op = p == K.r8 ? OP_ABSD : p == K.r4 ? OP_ABSF : -1; else if (!strcmp(m->name, "Floor") && p == K.r8) op = OP_FLOORD; else if (!strcmp(m->name, "Ceiling") && p == K.r8) op = OP_CEILD;
        else if (p == K.i4 && n == 2 && !strcmp(m->name, "Min")) op = OP_MIN4; else if (p == K.i4 && n == 2 && !strcmp(m->name, "Max")) op = OP_MAX4;
        if (op < 0) return false;
        const i32 y = n > 1 ? src(t, &a[1]) : 0, s = src(t, &a[0]), d = push(t, m->ret); emit(t, op, d, s, y, NULL); return true;
    }
    if (c == K.i || c == K.u) {
        if (!strcmp(m->name, "op_Equality") || !strcmp(m->name, "op_Inequality")) { const i32 y = src(t, &a[1]), x = src(t, &a[0]), d = push(t, K.boolean); emit(t, m->name[3] == 'E' ? OP_CEQ8 : OP_CNE8, d, x, y, NULL); return true; }
        return false;
    }
    if (c == K.array && m->ngargs == 2 && !m->is_open && !strcmp(m->name, "UnsafeMov")) { // đổi kiểu mà không kiểm: enum sang số, tham chiếu sang tham chiếu
        Class *x = m->gargs[0], *y = m->gargs[1]; cls_layout(x); cls_layout(y); if (x->st == S_VT || y->st == S_VT || (x->st == S_REF) != (y->st == S_REF) || vk(x) != vk(y)) return false; same(t, &a[0], y); return true;
    }
    if (!strcmp(c->name, "Unsafe") && !strcmp(c->ns + (strncmp(c->ns, "Internal.", 9) ? 7 : 9), "Runtime.CompilerServices") && !m->is_open) { // thân trong mscorlib chỉ ném NotImplementedException
        Class *g = m->ngargs ? m->gargs[0] : NULL; const char *q = m->name; if (g) cls_layout(g); const i64 sz = g ? g->vsize : 0; if (n > 0 && a[0].v == V_I4) as_v(t, &a[0], V_I8);
        if (!strcmp(q, "As") || !strcmp(q, "AsPointer") || !strcmp(q, "AsRef")) { same(t, &a[0], m->ret); return true; }
        if (!strcmp(q, "SizeOf")) { push_c4(t, (i32)sz); return true; }
        const int cmp = !strcmp(q, "AreSame") ? OP_CEQ8 : !strcmp(q, "IsAddressLessThan") ? OP_CLTU8 : !strcmp(q, "IsAddressGreaterThan") ? OP_CGTU8 : 0;
        if (cmp) { const i32 y = src(t, &a[1]), x = src(t, &a[0]), d = push(t, K.boolean); emit(t, cmp, d, x, y, NULL); return true; }
        const bool add = !strcmp(q, "Add"), sub = !strcmp(q, "Subtract");
        if (add || sub || !strcmp(q, "AddByteOffset") || !strcmp(q, "ByteOffset") || !strcmp(q, "SubtractByteOffset")) {
            as_v(t, &a[1], V_I8); i32 y = src(t, &a[1]); const i32 x = src(t, &a[0]); if ((add || sub) && sz != 1) { const i32 h = a[1].home; emit(t, OP_MUL8I, h, y, (i32)sz, NULL); y = h; }
            const i32 d = push(t, m->ret); if (*q == 'B') emit(t, OP_SUB8, d, y, x, NULL); else emit(t, sub || *q == 'S' ? OP_SUB8 : OP_ADD8, d, x, y, NULL); return true;
        }
        if (!strcmp(q, "Read") || !strcmp(q, "ReadUnaligned")) { load_mem(t, g, &a[0], 0); return true; }
        if (!strcmp(q, "Write") || !strcmp(q, "WriteUnaligned")) { store_mem(t, g, &a[0], 0, &a[1]); return true; }
        if (!strncmp(q, "CopyBlock", 9) || !strncmp(q, "InitBlock", 9)) { flush_vol(t); const i32 k = src(t, &a[2]), y = src(t, &a[1]), x = src(t, &a[0]); emit(t, *q == 'C' ? OP_CPBLK : OP_INITBLK, k, x, y, NULL); return true; }
        clr_unsupported("Unsafe.%s", q);
    }
    if (is_m(m, "RuntimeHelpers", "get_OffsetToStringData")) { push_c4(t, STR_CHARS); return true; }
    if (is_m(m, "RuntimeHelpers", "IsReferenceOrContainsReferences") && m->ngargs == 1 && !m->is_open) { cls_layout(m->gargs[0]); push_c4(t, m->gargs[0]->st == S_REF || m->gargs[0]->has_refs); return true; }
    if (!strcmp(c->name, "Interlocked") && !strcmp(c->ns, "System.Threading")) {
        const u8 st = n ? (m->params[0]->kind == K_BYREF ? (cls_layout(m->params[0]->elem), m->params[0]->elem->st) : 0) : 0; int op = -1; Class *rt = m->ret; bool one = false; i32 k = 0;
        const bool w = st == S_I8 || st == S_REF; if (st != S_I4 && st != S_I8 && st != S_REF) return false;
        if (rt->st == S_VOID) return false;
        if (!strcmp(m->name, "Increment")) { op = w ? OP_XADD8 : OP_XADD4; one = true; k = 1; } else if (!strcmp(m->name, "Decrement")) { op = w ? OP_XADD8 : OP_XADD4; one = true; k = -1; }
        else if (!strcmp(m->name, "Add")) op = w ? OP_XADD8 : OP_XADD4; else if (!strcmp(m->name, "Exchange") && n == 2) op = w ? OP_XCHG8 : OP_XCHG4; else if (!strcmp(m->name, "CompareExchange") && n == 3) op = w ? OP_CMPXCHG8 : OP_CMPXCHG4;
        if (op < 0) return false;
        flush_vol(t);
        Ent vk1 = { .k = E_C4, .v = V_I4, .imm = k, .home = a[0].home + 8, .size = 8, .ins = -1 }; if (one && w) vk1.k = E_C8;
        const i32 cmp = n == 3 ? src(t, &a[2]) : 0, v = one ? src(t, &vk1) : src(t, &a[1]), p = src(t, &a[0]); if (a[0].home + 16 > t->max) t->max = a[0].home + 16;
        const i32 d = push(t, rt); emit(t, op, d, p, v, PU((u64)(u32)cmp)); return true;
    }
    if (c == K.type && !strcmp(m->name, "GetTypeFromHandle") && a[0].k == E_C8 && a[0].imm) { // typeof(T)
        Class *k = (Class *)a[0].imm; if (k->is_open && 0) return false;
        Object *o = type_object(t->t, k); push_c8(t, (i64)o, V_REF, K.rtype); return true;
    }
    if (c == K.type && n == 2 && (!strcmp(m->name, "op_Equality") || !strcmp(m->name, "op_Inequality"))) { const i32 y = src(t, &a[1]), x = src(t, &a[0]), d = push(t, K.boolean); emit(t, m->name[3] == 'E' ? OP_CEQ8 : OP_CNE8, d, x, y, NULL); return true; }
    return false;
}

static void ld_token(Tr *t, u32 tok) {
    Ctx *cx = t->cx; void *h = NULL; Class *hc = K.rtypehandle; const u32 k = tok >> 24;
    if (cx->im->dyn && dyn_owns(cx->im, tok)) { const int d = dyn_kind(cx->im, tok); if (d == 1) h = cls_token(cx->im, tok, &cx->g); else if (d == 3) { h = fld_token(cx->im, tok, &cx->g); hc = K.rfieldhandle; } else { h = mth_token(cx->im, tok, &cx->g, NULL); hc = K.rmethodhandle; } }
    else if (k == T_TYPEDEF || k == T_TYPEREF || k == T_TYPESPEC) { Class *c = cls_token(cx->im, tok, &cx->g); if (c && c->kind <= K_INST && !cx->im->dyn) cls_layout(c); h = c; }
    else if (k == T_FIELD) { h = fld_token(cx->im, tok, &cx->g); hc = K.rfieldhandle; }
    else if (k == T_METHOD || k == T_METHODSPEC) { h = mth_token(cx->im, tok, &cx->g, NULL); hc = K.rmethodhandle; }
    else if (k == T_MEMBERREF) { const u8 *s = md_blob(cx->im, md(cx->im, T_MEMBERREF, tok & 0xffffff, 2), NULL); if (*s == 6) { h = fld_token(cx->im, tok, &cx->g); hc = K.rfieldhandle; } else { h = mth_token(cx->im, tok, &cx->g, NULL); hc = K.rmethodhandle; } }
    if (!h || bad(t)) { t->fail = true; return; }
    cls_layout(hc); push_raw(t, E_C8, V_VT, hc, 8)->imm = (i64)h;
}
static void leave(Tr *t, Ctx *cx, u32 from, u32 target) { // chạy các finally nằm giữa rồi nhảy
    while (t->sp > cx->base_n) pop(t);
    for (u32 i = 0; i < cx->ncl; i++) { const Clause *c = &cx->cl[i]; if (c->kind == 2 && from >= c->from && from < c->to && !(target >= c->from && target < c->to)) add_fix(t, emit(t, OP_FINCALL, 0, c->slot, 0, NULL), cx, c->handler, -1); }
    for (u32 i = 0; i < cx->ncl; i++) { const Clause *c = &cx->cl[i]; if (c->kind < 2 && from >= c->handler && from < c->hend && !(target >= c->handler && target < c->hend)) { emit(t, OP_ABORTCK, 0, 0, 0, NULL); break; } } // ThreadAbortException tự ném lại khi ra khỏi catch
    branch(t, OP_BR, 0, 0, target);
}
// Thư viện lớp của Mono có vài câu báo lỗi khác .NET Framework; chương trình ghi ra nhật ký hoặc so chuỗi thì phải thấy câu của .NET.
static const char *net_text(const u16 *q, u32 n) {
    static const char *const map[][2] = {
        { "Could not find file \"{0}\"", "Could not find file '{0}'." },
        { "Could not find a part of the path \"{0}\"", "Could not find a part of the path '{0}'." }, { "Could not find a part of the path \"{0}\".", "Could not find a part of the path '{0}'." },
        { "Access to the path \"{0}\" is denied.", "Access to the path '{0}' is denied." },
        { "Could not create file \"{0}\". File already exists.", "The file '{0}' already exists." },
        { "Sharing violation on path {0}", "The process cannot access the file '{0}' because it is being used by another process." },
        { "Lock violation on path {0}", "The process cannot access the file because another process has locked a portion of the file.\r\n" },
        { "Disk full. Path {0}", "There is not enough space on the disk.\r\n" }, { "Directory {0} is not empty", "The directory is not empty.\r\n" },
        { "The directory name is invalid", "The directory name is invalid.\r\n" }, { "Invalid parameter", "The parameter is incorrect.\r\n" },
        { "Could not find the drive  '{0}'. The drive might not be ready or might not be mapped.", "Could not find the drive '{0}'. The drive might not be ready or might not be mapped." },
        { "Cannot create a file that already exist.", "Cannot create a file when that file already exists.\r\n" },
        { "Source and destination are not on the same device", "The system cannot move the file to a different disk drive.\r\n" },
        { "Invalid handle to path \"{0}\"", "The handle is invalid.\r\n" }, { "Write fault on path {0}", "The system cannot write to the specified device.\r\n" },
        { "Cannot create a file when that file already exists", "Cannot create a file when that file already exists.\r\n" }, { "Directory \"", "Could not find a part of the path '" }, { "\" not found.", "'." },
        { "Combining FileMode: {0} with FileAccess: {1} is invalid.", "Combining FileMode: {1} with FileAccess: {0} is invalid." }, // Mono truyền hai tham số ngược nhau
        { "Cannot create '{0}' because a file or directory with the same name already exists.", "Cannot create \"{0}\" because a file or directory with the same name already exists." },
        { "Too many open files", "The system cannot open the file.\r\n" }, { "Path is empty", "Empty path name is not legal." }, { "Name has invalid chars", "Illegal characters in path." },
    };
    if (n < 11 || n > 100) return NULL;
    for (size_t i = 0; i < sizeof map / sizeof *map; i++) { const char *a = map[i][0]; u32 k = 0; while (k < n && a[k] && q[k] == (u8)a[k]) k++; if (k == n && !a[k]) return map[i][1]; }
    return NULL;
}
static void debug_break(ClrThread *t, u8 *a, void *r) { // không có trình gỡ lỗi: Windows kết thúc chương trình với STATUS_BREAKPOINT
    (void)t; (void)a; (void)r; fflush(stdout); fprintf(stderr, "\nUnhandled exception: a breakpoint has been reached (0x80000003).\n"); process_exit(0x80000003u);
}
static bool arg_bad(const Ent *e, Class *want) { return want->st == S_REF && (e->v == V_I4 || e->v == V_F || e->v == V_D || e->v == V_VT); } // số đưa vào chỗ của đối tượng
static __attribute__((noinline)) bool translate_body(Tr *t, Ctx *cx, Body *body) {
    // biến cục bộ
    if (body->locals) {
        const u8 *p = local_sig(cx->im, body->locals); p++; cx->nloc = sig_u(&p); cx->loc = calloc(cx->nloc + 1, sizeof *cx->loc);
        const i32 from = t->top;
        for (u32 i = 0; i < cx->nloc; i++) {
            Class *c = cls_sig(cx->im, &p, &cx->g); if (!c || bad(t)) { t->fail = true; return false; }
            cls_layout(c); cx->loc[i] = (Var){ .off = t->top, .c = c, .v = vk(c), .small = c->st < S_I4 }; t->top += slot_size(c);
        }
        if (t->top > t->max) t->max = t->top;
        for (u32 i = 0; i < cx->size;) { const u8 *q = cx->il + i; u32 k = ~0u; if (*q == 0x12) k = q[1]; else if (*q == 0xfe && q[1] == 0x0d) k = R16(q + 2); if (k < cx->nloc) cx->loc[k].addr = 1; i += il_len(q); }
        if (cx->inl && t->top > from) { // chỉ xoá biến có thể bị đọc trước khi ghi
            for (u32 i = 0; i < cx->nloc; i++) {
                bool need = true;
                for (u32 q = 0; q < cx->size;) { const u8 *s = cx->il + q; u32 k = ~0u; bool st = false; if (q && cx->lead[q]) break;
                    if (*s >= 0x06 && *s <= 0x09) k = *s - 0x06u; else if (*s >= 0x0a && *s <= 0x0d) { k = *s - 0x0au; st = true; } else if (*s == 0x11 || *s == 0x12) k = s[1]; else if (*s == 0x13) { k = s[1]; st = true; } else if (*s == 0xfe && (s[1] == 0x0c || s[1] == 0x0d)) k = R16(s + 2); else if (*s == 0xfe && s[1] == 0x0e) { k = R16(s + 2); st = true; }
                    if (k == i) { need = !st; break; } q += il_len(s); }
                if (need) { const i32 sz = slot_size(cx->loc[i].c); emit(t, sz == 8 ? OP_ZERO8 : OP_ZERO, cx->loc[i].off, 0, sz, NULL); }
            }
        }
        if (!cx->inl) { t->m->zoff = (u32)from; t->m->zsize = (u32)(t->top - from); }
    }
    cx->base_n = t->sp; bool dead = false; Class *constr = NULL; bool vol = false; bool readonly = false;
    const u8 *il = cx->il;
    for (u32 i = 0; i < cx->size;) {
        const u8 *p = il + i; u32 o = *p; const u32 next = i + il_len(p); t->il = i;
        if (dead && cx->lead[i] && !(cx->lead[i] & 4) && !cx->shape[i]) { cx->at[i] = t->n; i = next; continue; } // không ai tới được
        if (cx->lead[i] || i == 0) {
            if (i && !dead) { flush(t); save_shape(t, cx, i); }
            if (i) {
                const Shape *sh = cx->shape[i]; t->sp = cx->base_n; if (sh) { memcpy(t->st + cx->base_n, sh->e, sh->n * sizeof(Ent)); t->sp += sh->n; }
                t->top = t->sp > cx->base_n ? t->st[t->sp - 1].home + t->st[t->sp - 1].size : cx->base_top;
            } else cx->base_top = t->top;
            dead = false; t->blk = t->n;
        }
        if (dead) { cx->at[i] = t->n; i = next; continue; }
        cx->at[i] = t->n;
        if (cx->lead[i] & 2) { emit(t, OP_HOT, 0, (i32)(400 / clr_jit_div), 1, NULL); t->blk = t->n; } // đầu vòng lặp
        if (o == 0xfe) o = 0x100 + p[1];
        switch (o) {
        case 0x00: break;
        case 0x01: { static Method bk; bk.icall = debug_break; bk.cls = K.object; bk.name = "break"; if (t->top + 8 > t->max) t->max = t->top + 8; flush(t); emit(t, OP_CALLIC, t->top, t->top, 0, &bk); break; }
        case 0x02: case 0x03: case 0x04: case 0x05: case 0x0e: case 0x109: { // ldarg
            const u32 k = o < 0x06 ? o - 2 : o == 0x0e ? p[1] : R16(p + 2); if (k >= cx->nargs) goto invalid;
            if (cx->inl && !cx->av[k].addr) { Ent a = cx->args[k]; Ent *e = push_raw(t, a.k, a.v, a.c, a.size); const i32 h = e->home; *e = a; e->home = h; e->ins = -1; if (k == 0 && cx->thisc && a.exact) e->exact = 1; }
            else load_var(t, &cx->av[k]);
            break;
        }
        case 0x0f: case 0x10a: { const u32 k = o == 0x0f ? p[1] : R16(p + 2); if (k >= cx->nargs) goto invalid; Ent *e = push_raw(t, E_ADDR, V_I8, cls_byref(cx->av[k].c), 8); e->off = cx->av[k].off; note(t, e->off, (u32)slot_size(cx->av[k].c)); break; }
        case 0x10: case 0x10b: { const u32 k = o == 0x10 ? p[1] : R16(p + 2); if (k >= cx->nargs) goto invalid; Ent e = pop(t); store_var(t, &cx->av[k], &e); break; }
        case 0x06: case 0x07: case 0x08: case 0x09: case 0x11: case 0x10c: { const u32 k = o < 0x0a ? o - 6 : o == 0x11 ? p[1] : R16(p + 2); if (k >= cx->nloc) goto invalid; load_var(t, &cx->loc[k]); break; }
        case 0x0a: case 0x0b: case 0x0c: case 0x0d: case 0x13: case 0x10e: { const u32 k = o < 0x0e ? o - 0x0a : o == 0x13 ? p[1] : R16(p + 2); if (k >= cx->nloc) goto invalid; Ent e = pop(t); store_var(t, &cx->loc[k], &e); break; }
        case 0x12: case 0x10d: { const u32 k = o == 0x12 ? p[1] : R16(p + 2); if (k >= cx->nloc) goto invalid; Ent *e = push_raw(t, E_ADDR, V_I8, cls_byref(cx->loc[k].c), 8); e->off = cx->loc[k].off; note(t, e->off, (u32)slot_size(cx->loc[k].c)); break; }
        case 0x14: push_c8(t, 0, V_REF, NULL); break;
        case 0x15: case 0x16: case 0x17: case 0x18: case 0x19: case 0x1a: case 0x1b: case 0x1c: case 0x1d: case 0x1e: push_c4(t, (i32)o - 0x16); break;
        case 0x1f: push_c4(t, (i8)p[1]); break;
        case 0x20: push_c4(t, (i32)R32(p + 1)); break;
        case 0x21: push_c8(t, (i64)R64(p + 1), V_I8, K.i8); break;
        case 0x22: { Ent *e = push_raw(t, E_C4, V_F, K.r4, 8); e->imm = (i32)R32(p + 1); break; }
        case 0x23: push_c8(t, (i64)R64(p + 1), V_D, K.r8); break;
        case 0x25: { // dup
            Ent a = t->st[t->sp - 1]; if (t->sp <= cx->base_n) goto invalid; Ent *e = push_raw(t, a.k, a.v, a.c, a.size); const i32 h = e->home; *e = a; e->home = h; e->ins = -1; if (a.k == E_HOME) { e->k = E_SLOT; e->off = a.home; e->vol = 0; t->st[t->sp - 2].ins = -1; } break; }
        case 0x26: { Ent e = pop(t); if (e.k == E_HOME && e.ins >= 0 && (u32)e.ins == t->n - 1 && t->n > t->blk) { const u32 op = t->code[e.ins].h; if (op >= OP_MOV_I1 && op <= OP_LEA) t->n--; } break; }
        case 0x27: { Method *m = mth_token(cx->im, R32(p + 1), &cx->g, NULL); if (!m || bad(t)) { t->fail = true; return false; } mth_sig(m); if (cx->ncl || cx->m->iflags & MI_SYNC) goto invalid; emit(t, OP_TAIL, 0, 0, OP_CALL, NULL); emit(t, OP_CALL, 0, 0, 0, m); dead = true; t->sp = cx->base_n; break; }
        case 0x28: case 0x6f: { // call, callvirt
            Method *m = mth_token(cx->im, R32(p + 1), &cx->g, NULL); if (!m || bad(t)) { t->fail = true; return false; }
            if (cx->im->dyn && m->ngargs && !m->gdef && m->ngargs <= cx->g.nm) m = mth_inst(m, cx->g.m, m->ngargs); // Emit(Call, định nghĩa generic) nghĩa là M<!!0,...>
            bool virt = o == 0x6f && m->hasthis; if (o == 0x28 && !constr && (m->flags & M_ABSTRACT) && m->cls->is_iface && cx->m->cls->is_iface) virt = true; // thân mặc định gọi phương thức trừu tượng của giao diện: .NET coi như callvirt
            else if (o == 0x28 && !constr && (m->flags & M_ABSTRACT)) { clr_type_error("System", "BadImageFormatException", "Bad IL format."); t->fail = true; return false; }
            mth_sig(m); if (m->vararg) { if (m->is_pinvoke) m = va_pinvoke(t, m, cx->im, R32(p + 1), &cx->g); else va_pack(t, cx->im, R32(p + 1), &cx->g); if (t->fail) return false; }
            access_check(t, m, NULL); do_call(t, m, virt, constr); constr = NULL; break;
        }
        case 0x29: { // calli
            const u8 *s = cx->im->dyn ? dyn_sig(cx->im, R32(p + 1)) : md_blob(cx->im, md(cx->im, T_SIGNATURE, R32(p + 1) & 0xffffff, 0), NULL); if (!s) goto invalid; Method *m = perm(sizeof *m); m->cls = K.object; m->name = "calli"; m->im = cx->im; m->sig = s; m->hasthis = (*s & 0x20) != 0 && !(*s & 0x40);
            m->gargs = cx->g.m; m->ngargs = cx->g.nm; if (cx->g.nc) { Class *q = perm(sizeof *q); *q = *K.object; q->gargs = cx->g.c; q->ngargs = cx->g.nc; m->cls = q; }
            mth_sig(m); if (bad(t)) return false;
            if ((*s & 0xf) != 0) { m->is_pinvoke = true; m->flags |= M_STATIC; }
            bool tail = t->tail && !m->is_pinvoke; t->tail = false; Ent f = pop(t); const u32 n = m->nparams + m->hasthis; Ent a[260]; if (n > 256) goto invalid; for (u32 k = n; k--;) { a[k] = pop(t); if (t->fail) return false; if ((!m->hasthis || k) && arg_bad(&a[k], m->params[k - m->hasthis])) goto invalid; if (!m->hasthis || k) coerce(t, &a[k], m->params[k - m->hasthis]); }
            flush_vol(t); const i32 base = t->top; const i32 end = n ? a[n - 1].home + a[n - 1].size : base; put(t, &f, end); if (end + 8 > t->max) t->max = end + 8;
            for (u32 k = 0; k < n; k++) if (a[k].k == E_ADDR) tail = false; set_args(t, a, n, 0); if (tail) emit(t, OP_TAIL, 0, base, OP_CALLPTR, NULL); const i32 d = m->ret->st != S_VOID ? push(t, m->ret) : base; if (base + 8 > t->max) t->max = base + 8; emit(t, OP_CALLPTR, d, base, end, m); break;
        }
        case 0x2a: { // ret
            Class *rt = cx->m->ret;
            if (cx->inl) {
                if (rt->st != S_VOID) {
                    Ent e = pop(t); if (t->fail) return false; coerce(t, &e, rt);
                    bool only = next == cx->size; for (u32 k = 1; k < cx->size && only; k++) if (cx->lead[k]) only = false;
                    if (rt->st < S_I4 && !(e.k == E_C4) && !(e.k == E_HOME && e.ins >= 0 && (u32)e.ins == t->n - 1 && norm_op(t->code[e.ins].h, rt->st)) && !(e.k == E_SLOT && e.c == rt) ) { const i32 s = src(t, &e); emit(t, op_mov[rt->st], e.home, s, 0, NULL); e.k = E_HOME; e.ins = (i32)t->n - 1; }
                    if (only && (e.k == E_C4 || e.k == E_C8 || (e.k == E_ADDR) || (e.k == E_SLOT && !e.vol && e.off < cx->ret_home))) { t->sp = cx->base_n; t->st[t->sp] = e; return true; } // giữ nguyên dạng lười
                    const u32 nb = t->n; i32 at = -1;
                    if (e.k == E_HOME && e.ins >= 0 && (u32)e.ins == t->n - 1 && t->n > t->blk && !(is_newobj(t->code[e.ins].h) && cx->up->ncl)) { t->code[e.ins].d = cx->ret_home; at = e.ins; } else { Ent x = e; put(t, &x, cx->ret_home); if (t->n > nb) at = (i32)t->n - 1; }
                    t->sp = cx->base_n; t->st[t->sp] = (Ent){ .k = E_HOME, .v = vk(rt), .c = rt, .ins = only ? at : -1 };
                } else { t->sp = cx->base_n; }
                if (next < cx->size) { bool rest = false; for (u32 k = next; k < cx->size; k++) if (cx->lead[k]) rest = true; if (rest) { add_fix(t, emit(t, OP_BR, 0, 0, 0, NULL), cx, ~0u, -1); } }
                dead = true;
                break;
            }
            if (cx->m->iflags & MI_SYNC) { emit(t, OP_SYNCEXIT, 0, 0, 0, cx->m); }
            if (rt->st == S_VOID) emit(t, OP_RET, 0, 0, 0, NULL);
            else { Ent e = pop(t); if (t->fail) return false; coerce(t, &e, rt); i32 s = src(t, &e);
                if (rt->st < S_I4 && !(e.k == E_HOME && e.ins >= 0 && (u32)e.ins == t->n - 1 && norm_op(t->code[e.ins].h, rt->st)) && !(e.k == E_SLOT && e.c == rt)) { if (!(t->n && t->code[t->n - 1].h == OP_LDC4 && t->code[t->n - 1].d == s)) { emit(t, op_mov[rt->st], e.home, s, 0, NULL); s = e.home; } }
                if (slot_size(rt) == 8) emit(t, OP_RET8, 0, s, 0, NULL); else emit(t, OP_RETV, 0, s, slot_size(rt), NULL); }
            dead = true; t->sp = cx->base_n; break;
        }
        case 0x2b: case 0x38: { const u32 to = next + (o == 0x2b ? (u32)(i32)(i8)p[1] : R32(p + 1)); flush(t); branch(t, OP_BR, 0, 0, to); dead = true; break; }
        case 0x2c: case 0x2d: bool_branch(t, o == 0x2d, next + (u32)(i32)(i8)p[1]); break;
        case 0x39: case 0x3a: bool_branch(t, o == 0x3a, next + R32(p + 1)); break;
        case 0x2e: case 0x2f: case 0x30: case 0x31: case 0x32: case 0x33: case 0x34: case 0x35: case 0x36: case 0x37:
        case 0x3b: case 0x3c: case 0x3d: case 0x3e: case 0x3f: case 0x40: case 0x41: case 0x42: case 0x43: case 0x44: {
            static const u8 k[] = { C_EQ, C_GE, C_GT, C_LE, C_LT, C_NE, C_GEU, C_GTU, C_LEU, C_LTU }; const bool sh = o < 0x38;
            cond_branch(t, k[o - (sh ? 0x2e : 0x3b)], next + (sh ? (u32)(i32)(i8)p[1] : R32(p + 1))); break;
        }
        case 0x45: { // switch
            const u32 n = R32(p + 1); Ent e = pop(t); const i32 s = src(t, &e); flush(t); Ins **tab = perm((n + 1) * sizeof *tab); const u32 at = emit(t, OP_SWITCH, 0, s, (i32)n, tab);
            for (u32 k = 0; k < n; k++) { const u32 to = next + R32(p + 5 + 4 * k); if (to >= cx->size) goto invalid; save_shape(t, cx, to); add_fix(t, at, cx, to, (i32)k); }
            break;
        }
#define LDIND(op_, cls_) case op_: { Ent a = pop(t); if (t->fail) return false; load_mem(t, cls_, &a, 0); if (vol) { home(t, &t->st[t->sp - 1]); fence(t); vol = false; } break; }
        LDIND(0x46, K.i1) LDIND(0x47, K.u1) LDIND(0x48, K.i2) LDIND(0x49, K.u2) LDIND(0x4a, K.i4) LDIND(0x4b, K.u4) LDIND(0x4c, K.i8) LDIND(0x4d, K.i) LDIND(0x4e, K.r4) LDIND(0x4f, K.r8)
        case 0x50: { Ent a = pop(t); if (t->fail) return false; Class *c = elem_of(&a); load_mem(t, c && c->st == S_REF ? c : K.object, &a, 0); if (vol) { home(t, &t->st[t->sp - 1]); fence(t); vol = false; } break; }
#define STIND(op_, cls_) case op_: { Ent v = pop(t), a = pop(t); if (t->fail) return false; if (vol) fence(t); store_mem(t, cls_, &a, 0, &v); if (vol) { fence(t); vol = false; } break; }
        STIND(0x51, K.object) STIND(0x52, K.i1) STIND(0x53, K.i2) STIND(0x54, K.i4) STIND(0x55, K.i8) STIND(0x56, K.r4) STIND(0x57, K.r8) STIND(0xdf, K.i)
        case 0x58: binary(t, B_ADD); break; case 0x59: binary(t, B_SUB); break; case 0x5a: binary(t, B_MUL); break; case 0x5b: binary(t, B_DIV); break; case 0x5c: binary(t, B_DIVU); break; case 0x5d: binary(t, B_REM); break; case 0x5e: binary(t, B_REMU); break;
        case 0x5f: binary(t, B_AND); break; case 0x60: binary(t, B_OR); break; case 0x61: binary(t, B_XOR); break; case 0x62: binary(t, B_SHL); break; case 0x63: binary(t, B_SHR); break; case 0x64: binary(t, B_SHRU); break;
        case 0x65: unary(t, true); break; case 0x66: unary(t, false); break;
        case 0x67: conv(t, S_I1, false); break; case 0x68: conv(t, S_I2, false); break; case 0x69: conv(t, S_I4, false); break; case 0x6a: conv(t, S_I8, false); break; case 0x6b: conv(t, S_R4, false); break; case 0x6c: conv(t, S_R8, false); break; case 0x6d: conv(t, S_U4, false); break; case 0x6e: conv(t, S_I8, true); break;
        case 0x76: conv(t, S_R8, true); break; case 0xd1: conv(t, S_U2, false); break; case 0xd2: conv(t, S_U1, false); break; case 0xd3: conv_nat(t, false); break; case 0xe0: conv_nat(t, true); break;
        case 0x82: conv_ovf(t, ET_I1, true); break; case 0x83: conv_ovf(t, ET_I2, true); break; case 0x84: conv_ovf(t, ET_I4, true); break; case 0x85: conv_ovf(t, ET_I8, true); break; case 0x86: conv_ovf(t, ET_U1, true); break; case 0x87: conv_ovf(t, ET_U2, true); break; case 0x88: conv_ovf(t, ET_U4, true); break; case 0x89: conv_ovf(t, ET_U8, true); break; case 0x8a: conv_ovf_nat(t, ET_I8, true); break; case 0x8b: conv_ovf_nat(t, ET_U8, true); break;
        case 0xb3: conv_ovf(t, ET_I1, false); break; case 0xb4: conv_ovf(t, ET_U1, false); break; case 0xb5: conv_ovf(t, ET_I2, false); break; case 0xb6: conv_ovf(t, ET_U2, false); break; case 0xb7: conv_ovf(t, ET_I4, false); break; case 0xb8: conv_ovf(t, ET_U4, false); break; case 0xb9: conv_ovf(t, ET_I8, false); break; case 0xba: conv_ovf(t, ET_U8, false); break; case 0xd4: conv_ovf_nat(t, ET_I8, false); break; case 0xd5: conv_ovf_nat(t, ET_U8, false); break;
        case 0xd6: arith_ovf(t, OP_ADDO4); break; case 0xd7: arith_ovf(t, OP_ADDOU4); break; case 0xd8: arith_ovf(t, OP_MULO4); break; case 0xd9: arith_ovf(t, OP_MULOU4); break; case 0xda: arith_ovf(t, OP_SUBO4); break; case 0xdb: arith_ovf(t, OP_SUBOU4); break;
        case 0x70: { Class *c = cls_token(cx->im, R32(p + 1), &cx->g); if (!c) { t->fail = true; return false; } Ent s = pop(t), d = pop(t); cls_layout(c); load_mem(t, c, &s, 0); Ent v = pop(t); if (v.k == E_HOME) { v.home = t->max; t->max += slot_size(c); if ((u32)v.ins == t->n - 1) t->code[v.ins].d = v.home; v.k = E_SLOT; v.off = v.home; } store_mem(t, c, &d, 0, &v); break; } // cpobj
        case 0x71: { Class *c = cls_token(cx->im, R32(p + 1), &cx->g); if (!c || bad(t)) { t->fail = true; return false; } Ent a = pop(t); load_mem(t, c, &a, 0); if (vol) { home(t, &t->st[t->sp - 1]); fence(t); vol = false; } break; } // ldobj
        case 0x81: { Class *c = cls_token(cx->im, R32(p + 1), &cx->g); if (!c || bad(t)) { t->fail = true; return false; } Ent v = pop(t), a = pop(t); if (vol) fence(t); store_mem(t, c, &a, 0, &v); if (vol) { fence(t); vol = false; } break; } // stobj
        case 0x72: { // ldstr
            if (cx->im->dyn) { String *s = dyn_string(cx->im, R32(p + 1)); if (!s) goto invalid; s = str_intern(t->t, s, true); push_c8(t, (i64)s, V_REF, K.string); t->st[t->sp - 1].exact = 1; break; }
            const u32 off = R32(p + 1) & 0xffffff; const u8 *q = cx->im->us + off; const u32 n = sig_u(&q) / 2;
            const char *alt = (cx->im->corlib || !strcmp(cx->im->name, "System")) ? net_text((const u16 *)q, n) : NULL;
            String *s = str_intern(t->t, alt ? str_utf8(t->t, alt) : str_u16(t->t, (const u16 *)q, (i32)n), true); push_c8(t, (i64)s, V_REF, K.string); t->st[t->sp - 1].exact = 1; break;
        }
        case 0x73: { Method *m = mth_token(cx->im, R32(p + 1), &cx->g, NULL); if (!m || bad(t)) { t->fail = true; return false; } access_check(t, m, NULL); do_newobj(t, m); break; }
        case 0x74: case 0x75: { // castclass, isinst
            Class *c = cls_token(cx->im, R32(p + 1), &cx->g); if (!c || bad(t)) { t->fail = true; return false; }
            Ent a = pop(t); Class *n = cls_nullable_arg(c); cls_vtable(c); const i32 s = src(t, &a), d = push(t, K.object); t->st[t->sp - 1].c = c; emit(t, o == 0x74 ? OP_CAST : OP_ISINST, d, s, 0, cast_cache(n ? n : c)); break;
        }
        case 0x79: { Class *c = cls_token(cx->im, R32(p + 1), &cx->g); if (!c || bad(t)) { t->fail = true; return false; } cls_layout(c); Ent a = pop(t); const i32 s = src(t, &a), d = pushv(t, V_I8); if (cls_nullable_arg(c)) clr_unsupported("unbox Nullable"); emit(t, OP_UNBOX, d, s, 0, c); t->st[t->sp - 1].c = cls_byref(c); break; }
        case 0xa5: { // unbox.any
            Class *c = cls_token(cx->im, R32(p + 1), &cx->g); if (!c || bad(t)) { t->fail = true; return false; } cls_layout(c); cls_vtable(c); Ent a = pop(t); const i32 s = src(t, &a);
            if (cls_nullable_arg(c)) { cls_layout(cls_nullable_arg(c)); const i32 d = push(t, c); emit(t, OP_UNBOXN, d, s, 0, c); }
            else if (c->is_vt) { emit(t, OP_UNBOX, a.home, s, 0, c); Ent q = { .k = E_HOME, .v = V_I8, .home = a.home, .size = 8, .ins = -1 }; load_mem(t, c, &q, 0); }
            else { const i32 d = push(t, c); emit(t, OP_CAST, d, s, 0, cast_cache(c)); }
            break;
        }
        case 0x8c: { // box
            Class *c = cls_token(cx->im, R32(p + 1), &cx->g); if (!c || bad(t)) { t->fail = true; return false; } if (!c->is_vt) break;
            if (c->is_byreflike || c == K.typedref) { clr_type_error("System", "BadImageFormatException", "Cannot box IsByRefLike type '%s'.", c->name); t->fail = true; return false; }
            cls_layout(c); cls_vtable(c); cls_statics(c); Ent a = pop(t); coerce(t, &a, c);
            // box T rồi brtrue/brfalse: so null với kiểu giá trị, không cần cấp phát
            if (next < cx->size && !cx->lead[next] && !cls_nullable_arg(c) && (il[next] == 0x2c || il[next] == 0x2d || il[next] == 0x39 || il[next] == 0x3a)) { push_c8(t, 1, V_REF, NULL); break; }
            const i32 s = src(t, &a), d = push(t, K.object); t->st[t->sp - 1].c = c; if (!cls_nullable_arg(c)) t->st[t->sp - 1].exact = 1; emit(t, OP_BOX, d, s, 0, c); break;
        }
        case 0x7a: { Ent a = pop(t); const i32 s = src(t, &a); emit(t, OP_THROW, 0, s, 0, NULL); dead = true; t->sp = cx->base_n; break; }
        case 0x7b: { // ldfld
            Field *f = fld_token(cx->im, R32(p + 1), &cx->g); if (!f || bad(t)) { t->fail = true; return false; } access_check(t, NULL, f); Ent a = pop(t); if (t->fail) return false;
            if (f->flags & F_STATIC) { push_static(t, f, false); break; }
            cls_layout(f->cls);
            if (a.v == V_VT || (a.c && a.c->is_vt && a.c == f->cls && a.v != V_I8 && a.v != V_REF)) { // trường của giá trị trên ngăn xếp
                const bool v0 = a.vol; const i32 s = src(t, &a); const i32 h = t->top; Class *ft = f->type; cls_layout(ft);
                if (a.k == E_SLOT) load_slot(t, ft, s + (i32)f->offset, v0);
                else { const i32 d = push(t, ft); (void)h; if (f->offset || ft->st < S_I4 || ft->st == S_VT) emit(t, ft->st == S_VT && ft->vsize == 8 ? OP_MOV8 : op_mov[ft->st], d, s + (i32)f->offset, (i32)ft->vsize, NULL); else t->st[t->sp - 1].ins = -1; }
                break;
            }
            if (px_far(t, &a, f)) { px_own(t, &a); emit(t, OP_PXFLD, -1, a.home, 0, f); } load_mem(t, f->type, &a, (i32)f->offset + (f->cls->is_vt ? 0 : OBJ_HDR)); if (vol) { home(t, &t->st[t->sp - 1]); fence(t); vol = false; } break;
        }
        case 0x7c: { // ldflda
            Field *f = fld_token(cx->im, R32(p + 1), &cx->g); if (!f || bad(t)) { t->fail = true; return false; } access_check(t, NULL, f); Ent a = pop(t); if (t->fail) return false; cls_layout(f->cls); vol = false;
            if (f->flags & F_STATIC) { push_static(t, f, true); break; }
            const i32 off = (i32)f->offset + (f->cls->is_vt ? 0 : OBJ_HDR);
            if (a.k == E_ADDR) { Ent *e = push_raw(t, E_ADDR, V_I8, cls_byref(f->type), 8); e->off = a.off + off; break; }
            if (px_far(t, &a, f)) { px_own(t, &a); emit(t, OP_PXFLD, -1, a.home, 2, f); } const bool ptr = a.v == V_I8 && f->cls->is_vt; const i32 s = src(t, &a), d = pushv(t, V_I8); t->st[t->sp - 1].c = cls_byref(f->type); emit(t, ptr ? OP_ADD8I : OP_LDFLDA, d, s, off, NULL); break;
        }
        case 0x7d: { // stfld
            Field *f = fld_token(cx->im, R32(p + 1), &cx->g); if (!f || bad(t)) { t->fail = true; return false; } access_check(t, NULL, f); Ent v = pop(t), a = pop(t); if (t->fail) return false; cls_layout(f->cls);
            if (f->flags & F_STATIC) { t->st[t->sp] = a; goto store_static; store_static:; cinit(t, f->cls); if (dom_neutral(f->cls)) clr_unsupported("stfld trên trường tĩnh"); void *at = static_addr(t->t, f); coerce(t, &v, f->type); emit(t, op_sts[f->type->st], 0, src(t, &v), (i32)f->type->vsize, at); break; }
            i32 far = -1; if (px_far(t, &a, f)) { px_own(t, &a); far = v.home + (i32)slot_size(f->type) + 16; if (far + 8 > t->max) t->max = far + 8; emit(t, OP_PXFLD, far, a.home, 1, f); }
            if (vol) fence(t); store_mem(t, f->type, &a, (i32)f->offset + (f->cls->is_vt ? 0 : OBJ_HDR), &v); if (far >= 0) emit(t, OP_PXFST, 0, a.home, far, f); if (vol) { fence(t); vol = false; } break;
        }
        case 0x7e: case 0x7f: { Field *f = fld_token(cx->im, R32(p + 1), &cx->g); if (!f || bad(t)) { t->fail = true; return false; } access_check(t, NULL, f); push_static(t, f, o == 0x7f); if (vol && o == 0x7e) fence(t); vol = false; if (bad(t)) return false; break; }
        case 0x80: { // stsfld
            Field *f = fld_token(cx->im, R32(p + 1), &cx->g); if (!f || bad(t)) { t->fail = true; return false; } access_check(t, NULL, f); Ent v = pop(t); if (t->fail) return false; cls_statics(f->cls); cls_layout(f->type); coerce(t, &v, f->type); if (bad(t)) return false;
            // cinit có thể chạy mã tuỳ ý: giá trị đang chờ phải nằm yên
            if (need_init(f->cls) && v.vol) home(t, &v);
            cinit(t, f->cls);
            if (vol) fence(t);
            if (f->tls || dom_neutral(f->cls)) { const i32 s = src(t, &v), tmp = v.home + slot_size(f->type); if (tmp + 8 > t->max) t->max = tmp + 8; emit(t, OP_TLSADDR, tmp, 0, 0, f); emit(t, op_st[f->type->st], 0, tmp, s, PU(f->type->vsize)); }
            else { const i32 s = src(t, &v); emit(t, op_sts[f->type->st], 0, s, (i32)f->type->vsize, static_addr(t->t, f)); }
            if (vol) fence(t); vol = false; break;
        }
        case 0x8d: { Class *c = cls_token(cx->im, R32(p + 1), &cx->g); if (!c || bad(t)) { t->fail = true; return false; } Class *ac = cls_array(c); cls_layout(ac); cls_vtable(ac); Ent n = pop(t); if (n.v == V_I4) as_v(t, &n, V_I8); const i32 s = src(t, &n), d = push(t, ac); t->st[t->sp - 1].exact = 1; emit(t, OP_NEWARR, d, s, 0, ac); if (bad(t)) return false; break; }
        case 0x8e: { Ent a = pop(t); const i32 s = src(t, &a), d = push(t, K.i4); emit(t, OP_LDLEN, d, s, 0, NULL); break; }
        case 0x8f: { // ldelema
            Class *c = cls_token(cx->im, R32(p + 1), &cx->g); if (!c || bad(t)) { t->fail = true; return false; } cls_layout(c); Ent x = pop(t), a = pop(t); const i32 k = idx(t, &x), s = src(t, &a), d = pushv(t, V_I8); t->st[t->sp - 1].c = cls_byref(c);
            if (c->st == S_REF && !readonly) emit(t, OP_LDELEMAC, d, s, k, cls_array(c)); else emit(t, OP_LDELEMA, d, s, k, PU(c->vsize)); readonly = false; break;
        }
#define LDELEM(op_, cls_) case op_: ec = cls_; goto ldelem;
        { Class *ec; 
        LDELEM(0x90, K.i1) LDELEM(0x91, K.u1) LDELEM(0x92, K.i2) LDELEM(0x93, K.u2) LDELEM(0x94, K.i4) LDELEM(0x95, K.u4) LDELEM(0x96, K.i8) LDELEM(0x97, K.i) LDELEM(0x98, K.r4) LDELEM(0x99, K.r8)
        case 0x9a: ec = t->sp >= 2 && t->st[t->sp - 2].c && t->st[t->sp - 2].c->kind == K_SZARRAY && t->st[t->sp - 2].c->elem->st == S_REF ? t->st[t->sp - 2].c->elem : K.object; goto ldelem;
        case 0xa3: ec = cls_token(cx->im, R32(p + 1), &cx->g); if (!ec || bad(t)) { t->fail = true; return false; }
        ldelem:; cls_layout(ec); Ent x = pop(t), a = pop(t); if (t->fail) return false; const i32 k = idx(t, &x), s = src(t, &a), d = push(t, ec); emit(t, op_lde[ec->st], d, s, k, PU(ec->vsize)); break; }
#define STELEM(op_, cls_) case op_: ec = cls_; goto stelem;
        { Class *ec;
        STELEM(0x9b, K.i) STELEM(0x9c, K.i1) STELEM(0x9d, K.i2) STELEM(0x9e, K.i4) STELEM(0x9f, K.i8) STELEM(0xa0, K.r4) STELEM(0xa1, K.r8) STELEM(0xa2, K.object)
        case 0xa4: ec = cls_token(cx->im, R32(p + 1), &cx->g); if (!ec || bad(t)) { t->fail = true; return false; }
        stelem:; cls_layout(ec); Ent v = pop(t), x = pop(t), a = pop(t); if (t->fail) return false; coerce(t, &v, ec); flush_vol(t); const i32 vs = src(t, &v), k = idx(t, &x), s = src(t, &a);
            const bool nochk = ec->st == S_REF && v.k == E_C8 && !v.imm; emit(t, nochk ? OP_STE8 : op_ste[ec->st], s, k, vs, PU(ec->vsize)); break; }
        case 0xc2: { Class *c = cls_token(cx->im, R32(p + 1), &cx->g); if (!c || bad(t)) { t->fail = true; return false; } Ent a = pop(t); const i32 s = src(t, &a), d = pushv(t, V_I8); emit(t, OP_REFANYV, d, s, 0, c); break; }
        case 0xc6: { Class *c = cls_token(cx->im, R32(p + 1), &cx->g); if (!c || bad(t)) { t->fail = true; return false; } cls_layout(K.typedref); Ent a = pop(t); const i32 s = src(t, &a), d = push(t, K.typedref); emit(t, OP_MKREF, d, s, 0, c); break; }
        case 0x11d: { Ent a = pop(t); const i32 s = src(t, &a), d = push(t, K.rtypehandle); emit(t, OP_REFANYT, d, s, 0, NULL); break; }
        case 0xc3: { Ent a = pop(t); if (a.v == V_F) as_v(t, &a, V_D); const i32 s = src(t, &a), d = pushv(t, V_D); emit(t, OP_CKFIN, d, s, 0, NULL); break; }
        case 0xd0: ld_token(t, R32(p + 1)); if (t->fail) return false; break;
        case 0xdc: { // endfinally
            const Clause *c = NULL; for (u32 k = 0; k < cx->ncl; k++) if (cx->cl[k].kind >= 2 && i >= cx->cl[k].handler && i < cx->cl[k].hend && (!c || cx->cl[k].hend - cx->cl[k].handler < c->hend - c->handler)) c = &cx->cl[k];
            if (!c) goto invalid; t->sp = cx->base_n; emit(t, OP_ENDFIN, 0, c->slot, 0, NULL); dead = true; break;
        }
        case 0xdd: case 0xde: leave(t, cx, i, next + (o == 0xdd ? R32(p + 1) : (u32)(i32)(i8)p[1])); dead = true; break;
        case 0x100: { if (!cx->m->vararg) goto invalid; Class *const hc = cls_get("System", "RuntimeArgumentHandle"); cls_layout(hc); const i32 d = push(t, hc); emit(t, OP_MOV8, d, (i32)cx->m->argsize - 8, 0, NULL); break; }
        case 0x101: compare(t, C_EQ); break; case 0x102: compare(t, C_GT); break; case 0x103: compare(t, C_GTU); break; case 0x104: compare(t, C_LT); break; case 0x105: compare(t, C_LTU); break;
        case 0x106: { Method *m = mth_token(cx->im, R32(p + 2), &cx->g, NULL); if (!m || bad(t)) { t->fail = true; return false; } mth_sig(m); access_check(t, m, NULL); if (!m->cls->before_field_init && (m->flags & M_STATIC)) cinit(t, m->cls); push_c8(t, (i64)m, V_I8, K.i); break; }
        case 0x107: { Method *m = mth_token(cx->im, R32(p + 2), &cx->g, NULL); if (!m || bad(t)) { t->fail = true; return false; } mth_sig(m); cls_vtable(m->cls); access_check(t, m, NULL); Ent a = pop(t); const i32 s = src(t, &a), d = pushv(t, V_I8); emit(t, OP_LDFTNV, d, s, 0, m); break; }
        case 0x10f: { Ent a = pop(t); if (a.v == V_I4) as_v(t, &a, V_I8); const i32 s = src(t, &a), d = pushv(t, V_I8); emit(t, OP_LOCALLOC, d, s, 0, NULL); break; }
        case 0x111: { Ent a = pop(t); as_v(t, &a, V_I4); const i32 s = src(t, &a); emit(t, OP_ENDFILTER, 0, s, 0, NULL); dead = true; t->sp = cx->base_n; break; }
        case 0x114: t->tail = !cx->inl && !cx->ncl && !(cx->m->iflags & MI_SYNC) && next + 5 < cx->size && (il[next] == 0x28 || il[next] == 0x6f || il[next] == 0x29) && il[next + 5] == 0x2a; break;
        case 0x112: case 0x119: break; // unaligned., tail., no.
        case 0x113: vol = true; i = next; continue;
        case 0x115: { Class *c = cls_token(cx->im, R32(p + 2), &cx->g); if (!c || bad(t)) { t->fail = true; return false; } cls_layout(c); Ent a = pop(t); const i32 vs = (i32)c->vsize;
            if (a.k == E_ADDR) { flush_var(t, a.off, vs); if (vs & 7 || a.off & 7) { const i32 s = src(t, &a); emit(t, OP_ZEROM, 0, s, vs, NULL); } else emit(t, vs == 8 ? OP_ZERO8 : OP_ZERO, a.off, 0, vs, NULL); }
            else { flush_vol(t); const i32 s = src(t, &a); emit(t, OP_ZEROM, 0, s, vs, NULL); } break; }
        case 0x116: constr = cls_token(cx->im, R32(p + 2), &cx->g); if (!constr || bad(t)) { t->fail = true; return false; } i = next; continue;
        case 0x117: case 0x118: { Ent n = pop(t), b = pop(t), a = pop(t); as_v(t, &n, V_I4); flush_vol(t); const i32 z = src(t, &n), y = src(t, &b), x = src(t, &a); emit(t, o == 0x117 ? OP_CPBLK : OP_INITBLK, z, x, y, NULL); vol = false; break; }
        case 0x11a: { const Clause *c = NULL; for (u32 k = 0; k < cx->ncl; k++) if (cx->cl[k].kind < 2 && i >= cx->cl[k].handler && i < cx->cl[k].hend && (!c || cx->cl[k].hend - cx->cl[k].handler < c->hend - c->handler)) c = &cx->cl[k]; if (!c) goto invalid; emit(t, OP_RETHROW, 0, c->slot, 0, NULL); dead = true; t->sp = cx->base_n; break; }
        case 0x11c: { Class *c = cls_token(cx->im, R32(p + 2), &cx->g); if (!c || bad(t)) { t->fail = true; return false; } cls_layout(c); push_c4(t, (i32)c->vsize); break; }
        case 0x11e: readonly = true; i = next; continue;
        default: goto invalid;
        }
        if (t->fail || t->abort_inline) return false;
        i = next;
    }
    if (cx->inl) { // mọi `ret` nhảy về đây
        t->sp = cx->base_n;
        if (!dead) return false;
        for (u32 k = 1; k < cx->size; k++) if (cx->lead[k]) { t->blk = t->n; t->st[t->sp].ins = -1; break; }
    }
    return true;
invalid:
    clr_type_error("System", "InvalidProgramException", "Common Language Runtime detected an invalid program."); t->fail = true; return false;
}

// ---- thân do bộ chạy dựng ----
void trans_setup(void); void trans_setup(void) { il_tab_init(); }
static Ins *one_ins(Method *m, int op, u32 frame) { Ins *c = perm(2 * sizeof *c); c->h = op_table[op]; c->p = m; m->frame = frame; m->nins = 1; m->cl = NULL; return c; }
static bool synth(ClrThread *t, Method *m) { // InternalCall, P/Invoke, Invoke của delegate, phương thức mảng
    Ins *c = NULL; const u32 fr = m->argsize + 32 + m->rsize;
    if (m->wrap >= 10) c = one_ins(m, OP_ICBODY, fr);
    else if (m->cls->is_dlg && (m->iflags & MI_RUNTIME)) { if (m == m->cls->invoke) c = one_ins(m, OP_MCAST, m->argsize * 2 + 96 + m->rsize), c[1].h = op_table[OP_DLGNEXT], m->zoff = m->argsize, m->zsize = 16; else c = one_ins(m, OP_BADCALL, fr); }
    else if (m->flags & M_ABSTRACT) c = one_ins(m, OP_BADCALL, fr);
    else if (m->is_icall || (m->iflags & 3) == MI_RUNTIME) { if (!m->icall) m->icall = (m->cls->flags & 0x1000) && !m->cls->is_iface ? (!strcmp(m->name, ".ctor") ? com_ctor : com_cls_call) : icall_find(m); c = one_ins(m, m->icall ? OP_ICBODY : OP_BADCALL, fr); }
    else if (m->is_pinvoke) { pinvoke_prepare(t, m); if (clr_pending_type_error()) return false; c = one_ins(m, OP_ICBODY, fr); }
    if (!c) return false; if (m->hasthis && c->h == op_table[OP_ICBODY] && px_mode && m->icall && px_mbr(m->cls) && m->cls->im->corlib && !m->no_inline) { Ins *q = perm(3 * sizeof *q); q[0].h = op_table[OP_PXCK]; q[0].p = m; q[1] = *c; m->nins = 2; c = q; } // hàm nội bộ của lớp MarshalByRefObject, như AppDomain.SetData
    __atomic_store_n(&m->ins, c, __ATOMIC_RELEASE);
    return true;
}
static void dump(Method *m, Tr *t) {
    char b[600]; fprintf(stderr, "== %s.%s khung %d\n", cls_fullname(m->cls, b, sizeof b, 0), m->name, t->max);
    for (u32 i = 0; i < t->n; i++) { const Ins *c = &t->code[i]; fprintf(stderr, "%4u IL_%04x %-9s d=%d a=%d b=%d", i, t->ilm[i], clr_op_name[c->h], c->d, c->a, c->b); if (c->h >= OP_BR && c->h <= OP_BGEUD) fprintf(stderr, " -> %ld", (long)(i64)c->p); else if (c->h == OP_CALL || c->h == OP_CALLN || c->h == OP_CALLIC || c->h == OP_NEWOBJ || c->h == OP_CALLV) fprintf(stderr, " %s.%s", ((Method *)c->p)->cls->name, ((Method *)c->p)->name); else fprintf(stderr, " p=%p", c->p); fputc('\n', stderr); }
}
static u32 fuse(const Ins *c, u32 i, u32 n) { // op chạy gộp lệnh i với lệnh sau nó, xem CLR_FUSED. c: mã trước khi thay nhãn, đích nhảy còn là chỉ số
    static const u16 pairs[][3] = {
#define Y(a, b) { OP_##a, OP_##b, OP_F_##a##_##b },
        CLR_FUSED(Y)
#undef Y
    };
    static u16 *tab; static u8 first[OP_COUNT]; // tab[a * OP_COUNT + b]
    if (!tab) { u16 *q = perm((u64)OP_COUNT * OP_COUNT * sizeof *q); for (size_t k = 0; k < sizeof pairs / sizeof *pairs; k++) { q[pairs[k][0] * OP_COUNT + pairs[k][1]] = pairs[k][2]; first[pairs[k][0]] = 1; } tab = q; }
    const u32 a = c[i].h; if (i + 1 >= n) return a; const Ins *x = c + i, *y = x + 1;
#define TOHOT(q) ((q)->u < n && c[(q)->u].h == OP_HOT)
    if (a == OP_ADD4I) {
        if (y->h == OP_BLT4 && y->a == x->d && y->b != x->d && TOHOT(y)) return OP_F_ADDBLT; if (y->h == OP_BLT4I && y->a == x->d && TOHOT(y)) return OP_F_ADDBLTI;
        if (y->h == OP_LDLEN && i + 2 < n && y[1].h == OP_BLT4 && y[1].a == x->d && y[1].b == y->d && y->d != x->d && TOHOT(y + 1)) return OP_F_ADDLENBLT;
    }
#undef TOHOT
    if (a == OP_LDLEN && y->h == OP_BLT4 && y->b == x->d && y->a != x->d) return OP_F_LENBLT;
    return first[a] && tab[a * OP_COUNT + y->h] ? tab[a * OP_COUNT + y->h] : a;
}
bool clr_translate(ClrThread *th, Method *m) {
    static int dbg = -1; static const char *dbgname; if (dbg < 0) { dbgname = getenv("VIGIL_CLR_DUMP"); dbg = dbgname != NULL; }
    LOCKED();
    if (m->ins) { UNLOCK(); return true; }
    mth_sig(m); cls_layout(m->cls);
    if (clr_pending_type_error()) { UNLOCK(); return false; }
    if (synth(th, m)) { UNLOCK(); return true; } if (clr_pending_type_error()) { UNLOCK(); return false; }
    Body b; if (!method_body(m, &b)) { clr_type_error("System", "InvalidProgramException", "Method %s has no body.", m->name); UNLOCK(); return false; }
    if (m->is_open) { char n[512]; clr_type_error("System", "InvalidOperationException", "Could not execute the method '%s.%s' because either the method itself or the containing type is not fully instantiated.", cls_fullname(m->cls, n, sizeof n, 0), m->name); UNLOCK(); return false; }
    Tr *t = malloc(sizeof *t); memset(t, 0, offsetof(Tr, st)); t->t = th; t->m = m;
    Ctx cx = { .m = m, .im = m->im, .il = b.il, .size = b.size, .g = mth_ctx(m) };
    cx.nargs = m->nparams + m->hasthis; ctx_alloc(&cx, cx.nargs); i32 off = 0;
    for (u32 i = 0; i < cx.nargs; i++) { Class *c = m->hasthis ? (i ? m->params[i - 1] : m->cls->is_vt ? cls_byref(m->cls) : m->cls) : m->params[i]; cls_layout(c); cx.av[i] = (Var){ .off = off, .c = c, .v = vk(c), .small = c->st < S_I4 }; off += slot_size(c); }
    for (u32 i = 0; i < b.size;) { const u8 *q = b.il + i; u32 k = ~0u; if (*q == 0x0f) k = q[1]; else if (*q == 0xfe && q[1] == 0x0a) k = R16(q + 2); if (k < cx.nargs) cx.av[k].addr = 1; i += il_len(q); }
    if (m->vararg) off += 8; t->top = t->max = off; t->cx = &cx;
    if (b.neh) { // khối bảo vệ
        cx.cl = calloc(b.neh, sizeof *cx.cl); cx.ncl = b.neh;
        for (u32 i = 0; i < b.neh; i++) {
            Clause *c = &cx.cl[i]; const u8 *e = b.eh + (b.fat_eh ? 24 : 12) * i; u32 f, a, n, h, hn, x;
            if (b.fat_eh) { f = R32(e); a = R32(e + 4); n = R32(e + 8); h = R32(e + 12); hn = R32(e + 16); x = R32(e + 20); } else { f = R16(e); a = R16(e + 2); n = e[4]; h = R16(e + 5); hn = e[7]; x = R32(e + 8); }
            c->kind = (u8)f; c->from = a; c->to = a + n; c->handler = h; c->hend = h + hn; c->slot = t->top; t->top += c->kind >= 2 ? 32 : 8;
            if (f == 1) c->filter = x; if (f == 0) { c->cls = cls_token(m->im, x, &cx.g); if (!c->cls || clr_pending_type_error()) { t->fail = true; break; } cls_vtable(c->cls); }
            cx.lead[h] |= 5; cx.lead[a] |= 1; if (c->to < b.size) cx.lead[c->to] |= 1; if (c->hend < b.size) cx.lead[c->hend] |= 1; if (f == 1) cx.lead[x] |= 5;
        }
        if (t->top > t->max) t->max = t->top;
    }
    if (clr_jit_on) emit(t, OP_HOT, 0, (i32)(60 / clr_jit_div), 0, NULL);
    { const ClrHook h = com_hook(m); if (h) emit(t, OP_HOOK, 0, 0, 0, (void *)h); }
    if (m->hasthis && px_mode && px_mbr(m->cls)) emit(t, OP_PXCK, 0, 0, 0, m); else m->noprox = 1;
    if (m->iflags & MI_SYNC) emit(t, OP_SYNCENTER, 0, 0, 0, m);
    find_leaders(&cx);
    if (!t->fail && b.neh) { // ô ngăn xếp lúc vào handler: đối tượng ngoại lệ ở ô nhà đầu tiên; vị trí đó chỉ biết sau khi xếp biến cục bộ
        i32 top = t->top; if (b.locals) { const u8 *p = local_sig(cx.im, b.locals); p++; u32 n = sig_u(&p); while (n--) { Class *c = cls_sig(cx.im, &p, &cx.g); if (!c) { t->fail = true; break; } cls_layout(c); top += slot_size(c); } }
        for (u32 i = 0; i < cx.ncl; i++) { Clause *c = &cx.cl[i]; if (c->kind > 1) continue; c->xoff = top;
            for (int k = 0; k <= c->kind; k++) { const u32 at = k ? c->filter : c->handler; if (cx.shape[at]) continue; Shape *s = malloc(sizeof *s + sizeof(Ent)); s->n = 1; s->e[0] = (Ent){ .k = E_HOME, .v = V_REF, .c = c->cls ? c->cls : K.object, .home = top, .size = 8, .ins = -1 }; cx.shape[at] = s; } }
        if (top + 8 > t->max) t->max = top + 8;
    }
    bool ok = !t->fail && translate_body(t, &cx, &b) && !t->fail && !clr_pending_type_error();
    if (ok) {
        t->max += 16; // chỗ cho kết quả của lời gọi không tham số
        cx.at[b.size] = t->n;
        for (u32 i = 0; i < t->nfix; i++) { const Fix *f = &t->fix[i]; const u64 to = f->cx ? cx.at[f->il] : f->il; if (f->table < 0) t->code[f->ins].p = PU(to); }
        if (dbg && (!*dbgname || strstr(m->name, dbgname))) dump(m, t);
        Ins *code = perm((t->n + 1) * sizeof *code); memcpy(code, t->code, t->n * sizeof *code);
        for (u32 i = 0; i < t->nfix; i++) { const Fix *f = &t->fix[i]; Ins *to = code + (f->cx ? cx.at[f->il] : f->il); if (f->table < 0) code[f->ins].p = to; else ((Ins **)code[f->ins].p)[f->table] = to; }
        for (u32 i = 0; i < t->n; i++) code[i].h = op_table[clr_jit_on ? code[i].h : fuse(t->code, i, t->n)];
        code[t->n].h = op_table[OP_BADCALL]; code[t->n].p = m;
        m->ilmap = perm((t->n + 1) * 4); memcpy(m->ilmap, t->ilm, t->n * 4);
        bool inl = false; for (u32 i = 0; i < t->n && !inl; i++) inl = t->inm[i]; if (inl) { m->inmap = perm((t->n + 1) * 2); memcpy(m->inmap, t->inm, t->n * 2); m->inl = perm((t->ninl + 1) * sizeof *m->inl); memcpy(m->inl + 1, t->inl + 1, t->ninl * sizeof *m->inl); }
        if (cx.ncl) { m->cl = perm(cx.ncl * sizeof *m->cl); m->ncl = cx.ncl; for (u32 i = 0; i < cx.ncl; i++) { Clause *c = &m->cl[i]; *c = cx.cl[i]; c->from = cx.at[c->from]; c->to = c->to >= b.size ? t->n : cx.at[c->to]; c->handler = cx.at[c->handler]; c->hend = c->hend >= b.size ? t->n : cx.at[c->hend]; if (c->kind == 1) c->filter = cx.at[c->filter]; } }
        m->frame = (u32)t->max; m->nins = t->n;
        if (t->njn) { m->jn = perm(t->njn * sizeof *m->jn); memcpy(m->jn, t->jn, t->njn * sizeof *m->jn); m->njn = t->njn; }
        __atomic_store_n(&m->ins, code, __ATOMIC_RELEASE);
    } else if (!clr_pending_type_error()) clr_type_error("System", "InvalidProgramException", "Common Language Runtime detected an invalid program.");
    free(cx.cl); ctx_free(&cx); free(t->code); free(t->ilm); free(t->inm); free(t->inl); free(t->fix); free(t->jn); free(t);
    UNLOCK();
    return ok;
}
