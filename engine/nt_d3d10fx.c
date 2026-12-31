// Hiệu ứng của Direct3D 10 (ID3D10Effect): đọc khối FX10 trong tệp .fxo hoặc do nt_fx10.h vừa dịch, giữ biến, dựng trạng thái và áp dụng pass.
#include "nt.h"
#include "d3d.h"
#include <ctype.h>
#include <float.h>
#include <pthread.h>
#include <string.h>

#define F(n) static u64 n(__attribute__((unused)) Cpu *c)
#define E_NOTIMPL 0x80004001u
#ifndef COUNT
#define COUNT(a) (sizeof(a) / sizeof *(a))
#endif
#define CALL(o, slot, ...) com_call((void *)(o), slot, (int)(sizeof((u64[]){ __VA_ARGS__ }) / 8), (u64[]){ __VA_ARGS__ })
#define CALL0(o, slot) com_call((void *)(o), slot, 0, NULL)
static void rel(void *o) { if (o) CALL0(o, 2); }
static void add(void *o) { if (o) CALL0(o, 1); }
static void keep(void **slot, void *o) { add(o); rel(*slot); *slot = o; }
enum { // số thứ tự hàm trong ID3D10Device
    D_VS_CB = 3, D_PS_SRV = 4, D_PS = 5, D_PS_SAMP = 6, D_VS = 7, D_PS_CB = 10, D_GS_CB = 16, D_GS = 17, D_VS_SRV = 19, D_VS_SAMP = 20, D_GS_SRV = 22, D_GS_SAMP = 23, D_RT = 24, D_BLEND = 25, D_DSS = 26, D_RAST = 29, D_UPDATE = 34,
    D_MK_BUF = 71, D_MK_SRV = 75, D_MK_VS = 79, D_MK_GS = 80, D_MK_GSSO = 81, D_MK_PS = 82, D_MK_BLEND = 83, D_MK_DSS = 84, D_MK_RAST = 85, D_MK_SAMP = 86 };
enum { OT_STRING = 1, OT_BLEND, OT_DSS, OT_RAST, OT_PS, OT_VS, OT_GS, OT_GSSO, OT_TEX, OT_CB = 18, OT_RTV, OT_DSV, OT_SAMP, OT_BUF, OT_CUBEA };
enum { IV_VAR, IV_CB, IV_SCALAR, IV_VECTOR, IV_MATRIX, IV_STRING, IV_SRV, IV_RTV, IV_DSV, IV_SHADER, IV_BLEND, IV_DSS, IV_RAST, IV_SAMP, IV_N };

typedef struct Fx Fx; typedef struct Ty Ty; typedef struct Var Var; typedef struct Cb Cb; typedef struct Pass Pass; typedef struct Tech Tech;
typedef struct { const char *name, *sem; u32 off; Ty *t; } Mem;
struct Ty { u64 vt; const char *name; u32 kind, elems, total, stride, packed, lay, scalar, rows, cols, obj, nmem; bool colm; Mem *mem; Ty *el; }; // kind: 1 số, 2 đối tượng, 3 struct
typedef struct { const char *name; u32 type, slot, count; } Bind;
typedef struct { const u8 *code; u32 len; const char *so; void *obj; Bind *b; int nb; } Shd;
typedef struct { u8 d[68]; void *obj; char *tex; } State; // tex: biến texture gắn trong khối sampler
struct Var { u64 vt; Fx *e; Ty *t; const char *name, *sem; u32 off, bind, flags, iv; Var *ann; u32 nann; Cb *cb; u8 *mem; u32 cap, first; Var *elem, *memb; union { void **res; State *st; Shd *sh; const char **str; }; }; // cap: số byte còn lại từ mem. first: phần tử đầu khi là con của mảng
struct Cb { Var v; u32 size, nvar; u8 *data; bool dirty, tb; void *buf, *srv, *own_buf, *own_srv; };  // buf, srv: đang dùng. own: của hiệu ứng
typedef struct { u32 st, index, kind, nn, num[4]; Var *v; u32 k; Var *ix; } Set;
struct Pass { u64 vt; Fx *e; const char *name; Var *ann; u32 nann, nset; Set *set; Var inl[3]; Shd shd[3]; };
struct Tech { u64 vt; Fx *e; const char *name; Var *ann; u32 nann, npass; Pass *pass; };
typedef struct Blk { struct Blk *next; } Blk;
struct Fx { u64 vt; _Atomic int ref; void *dev; Blk *mem; u8 *blob; const u8 *u; u32 un; Cb *cb; u32 ncb, nnum, nobj, ntech; Var *var; Tech *tech; bool opt, bad; };

static u64 vt_iv[IV_N], vt_ty, vt_tech, vt_pass, vt_fx; static Var no_var[IV_N]; static Ty no_ty; static Tech no_tech; static Pass no_pass;
static void *al(Fx *e, size_t n) { Blk *b = calloc(1, sizeof(Blk) + 8 + n); if (!b) { e->bad = true; static _Alignas(16) u8 zero[1 << 16]; return n <= sizeof zero ? zero : NULL; } b->next = e->mem; e->mem = b; return (u8 *)(b + 1) + 8; }
static bool is(const char *a, const char *b) { return a && b && !strcmp(a, b); }
static bool ieq(const char *a, const char *b) { return a && b && !strcasecmp(a, b); }

// ======== đọc khối ========
typedef struct { const u8 *p; size_t n, at; bool bad; } Rd;
static u32 rd(Rd *r) { u32 v = 0; if (r->at + 4 > r->n) { r->bad = true; return 0; } memcpy(&v, r->p + r->at, 4); r->at += 4; return v; }
static u32 at32(Fx *e, u32 o) { u32 v = 0; if ((u64)o + 4 > e->un) { e->bad = true; return 0; } memcpy(&v, e->u + o, 4); return v; }
static const char *text(Fx *e, u32 o) { if (!o) return NULL; if (o >= e->un || !memchr(e->u + o, 0, e->un - o)) { e->bad = true; return NULL; } return (const char *)e->u + o; }
static Ty *type_at(Fx *e, u32 o, int deep) {
    Ty *t = al(e, sizeof *t); t->vt = vt_ty; if (deep > 16) { e->bad = true; return t; }
    t->name = text(e, at32(e, o)); t->kind = at32(e, o + 4); t->elems = at32(e, o + 8); t->total = at32(e, o + 12); t->stride = at32(e, o + 16); t->packed = at32(e, o + 20); if (t->elems > 65536) e->bad = true; if (e->bad) return t;
    u32 w = at32(e, o + 24);
    if (t->kind == 1) { t->lay = w & 7; t->scalar = w >> 3 & 31; t->rows = w >> 8 & 7; t->cols = w >> 11 & 7; t->colm = w >> 14 & 1; if (!t->rows || !t->cols || t->rows > 4 || t->cols > 4) e->bad = true; }
    else if (t->kind == 2) t->obj = w;
    else if (t->kind == 3) { if (w > 4096) { e->bad = true; return t; } t->nmem = w; t->mem = al(e, w * sizeof(Mem)); for (u32 i = 0; i < w && !e->bad; i++) { u32 q = o + 28 + 16 * i; t->mem[i] = (Mem){ text(e, at32(e, q)), text(e, at32(e, q + 4)), at32(e, q + 8), type_at(e, at32(e, q + 12), deep + 1) }; } }
    else e->bad = true;
    if (t->elems > 65536 || t->total > 1u << 20 || (u64)t->stride * t->elems > 1u << 24) e->bad = true;
    t->el = t; if (t->elems) { t->el = al(e, sizeof *t); *t->el = *t; t->el->elems = 0; t->el->total = t->stride; t->el->packed = t->packed / t->elems; t->el->el = t->el; }
    return t;
}
static u32 iv_of(const Ty *t) {
    if (t->kind == 1) return t->lay == 1 ? IV_SCALAR : t->lay == 2 ? IV_VECTOR : IV_MATRIX;
    if (t->kind != 2) return IV_VAR;
    switch (t->obj) { case OT_STRING: return IV_STRING; case OT_BLEND: return IV_BLEND; case OT_DSS: return IV_DSS; case OT_RAST: return IV_RAST; case OT_PS: case OT_VS: case OT_GS: case OT_GSSO: return IV_SHADER; case OT_RTV: return IV_RTV; case OT_DSV: return IV_DSV; case OT_SAMP: return IV_SAMP; default: return IV_SRV; }
}
static void var_init(Fx *e, Var *v, Ty *t) { v->e = e; v->t = t; v->iv = iv_of(t); v->vt = vt_iv[v->iv]; }
static Var *annots(Fx *e, Rd *r, u32 *n) {
    *n = rd(r); if (*n > 4096) { r->bad = true; *n = 0; } Var *a = *n ? al(e, *n * sizeof(Var)) : NULL;
    for (u32 i = 0; i < *n && !r->bad && !e->bad; i++) {
        Var *v = &a[i]; v->name = text(e, rd(r)); var_init(e, v, type_at(e, rd(r), 0)); v->flags = 2; u32 k = v->t->elems ? v->t->elems : 1; if (v->iv > IV_MATRIX && v->iv != IV_STRING) v->iv = IV_VAR, v->vt = vt_iv[IV_VAR];
        if (v->iv == IV_STRING) { v->str = al(e, k * sizeof(char *)); for (u32 q = 0; q < k; q++) v->str[q] = text(e, rd(r)); }
        else { u32 o = rd(r); v->mem = al(e, v->t->total + 16); v->cap = v->t->total; if (o >= e->un) e->bad = true; else memcpy(v->mem, e->u + o, v->t->total < e->un - o ? v->t->total : e->un - o); }
    }
    return a;
}
static bool shader_at(Fx *e, Shd *s, u32 o) { // tài nguyên mà shader cần đọc từ bảng RDEF
    if (!o) return true;
    s->len = at32(e, o); if (e->bad || s->len > e->un - o - 4) { e->bad = true; return false; } s->code = e->u + o + 4; if (s->len < 32 || memcmp(s->code, "DXBC", 4)) { s->len = 0; s->code = NULL; return true; }
    u32 k; memcpy(&k, s->code + 28, 4); for (u32 i = 0; i < k && 36 + 4 * (u64)i <= s->len; i++) {
        u32 a, l; memcpy(&a, s->code + 32 + 4 * i, 4); if ((u64)a + 8 > s->len || memcmp(s->code + a, "RDEF", 4)) continue;
        memcpy(&l, s->code + a + 4, 4); const u8 *p = s->code + a + 8; if (l > s->len - a - 8 || l < 28) break;
        u32 n, ro; memcpy(&n, p + 8, 4); memcpy(&ro, p + 12, 4); if (n > 4096 || (u64)ro + 32ull * n > l) break;
        s->b = al(e, n * sizeof(Bind) + 1); for (u32 q = 0; q < n; q++) { u32 w[8]; memcpy(w, p + ro + 32 * q, 32); if (w[0] >= l || !memchr(p + w[0], 0, l - w[0])) continue; s->b[s->nb++] = (Bind){ (const char *)p + w[0], w[1], w[5], w[6] }; } break;
    }
    return true;
}
static void put32(u8 *d, u32 o, u32 v) { memcpy(d + o, &v, 4); }
static void state_default(u8 *d, u32 iv) {
    static const u32 bl[] = { 2, 1, 1, 2, 1, 1 }, ds[] = { 1, 1, 2, 0, 0xffff, 1, 1, 1, 8, 1, 1, 1, 8 }, rs[] = { 3, 3, 0, 0, 0, 0, 1, 0, 0, 0 }, sp[] = { 0, 1, 1, 1, 0, 16, 1, 0, 0, 0, 0, 0, 0x7f7fffff };
    memset(d, 0, 68); if (iv == IV_BLEND) { memcpy(d + 36, bl, 24); memset(d + 60, 15, 8); } else if (iv == IV_DSS) memcpy(d, ds, sizeof ds); else if (iv == IV_RAST) memcpy(d, rs, sizeof rs); else memcpy(d, sp, sizeof sp);
}
static Var *var_named(Fx *e, const char *n) { for (u32 i = 0; i < e->nnum + e->nobj; i++) if (is(e->var[i].name, n)) return &e->var[i]; return NULL; }
static bool set_at(Fx *e, Rd *r, Set *s) { // một lệnh gán
    s->st = rd(r); s->index = rd(r); s->kind = rd(r); u32 o = rd(r); if (r->bad) return false; const char *n;
    if (s->kind == 1) { s->nn = at32(e, o); if (s->nn > 4) s->nn = 4; for (u32 i = 0; i < s->nn; i++) { u32 ty = at32(e, o + 4 + 8 * i), v = at32(e, o + 8 + 8 * i); bool real = s->st == 10 || s->st == 16 || s->st == 17 || s->st == 49 || (s->st >= 52 && s->st <= 54); float f; memcpy(&f, &v, 4); if (real && ty != 1) { f = ty == 3 ? (float)v : (float)(i32)v; memcpy(&v, &f, 4); } else if (!real && ty == 1) v = (u32)(i64)f; s->num[i] = v; } return true; }
    if (s->kind == 2) n = text(e, o); else if (s->kind == 3 || s->kind == 4) { n = text(e, at32(e, o)); if (s->kind == 3) s->k = at32(e, o + 4); else s->ix = var_named(e, text(e, at32(e, o + 4))); } else return s->kind == 7;
    s->v = var_named(e, n); return s->v != NULL;
}
static void state_set(Fx *e, State *t, u32 iv, const Set *s) {
    static const u16 at[] = { [12] = 0, 4, 8, 12, 16, 20, 24, 28, 32, 36, [22] = 0, 4, 8, 12, 0x110, 0x111, 20, 24, 28, 32, 36, 40, 44, 48, [36] = 0, 4, 36, 40, 44, 48, 52, 56, 0x13c, [45] = 0, 4, 8, 12, 16, 20, 24, 28, 44, 48 };
    static const u8 own[] = { [IV_RAST] = 12, [IV_DSS] = 22, [IV_BLEND] = 36, [IV_SAMP] = 45 }, end[] = { [IV_RAST] = 21, [IV_DSS] = 35, [IV_BLEND] = 44, [IV_SAMP] = 54 };
    if (s->st == 55 && iv == IV_SAMP) { if (s->v) t->tex = (char *)s->v->name; return; }
    if (s->st < own[iv] || s->st > end[iv]) return;
    u32 v[4] = { s->num[0], s->num[1], s->num[2], s->num[3] }, a = at[s->st], n = s->st == 52 ? 4 : 1; if (s->kind == 2 && s->v && s->v->mem) memcpy(v, s->v->mem, s->v->t->total < 16 ? s->v->t->total : 16); (void)e;
    if (a & 0x100) { a &= 0xff; if (s->st == 44) a += s->index < 8 ? s->index : 0; t->d[a] = (u8)v[0]; return; }
    if (s->st == 37) a += 4 * (s->index < 8 ? s->index : 0);
    for (u32 i = 0; i < n; i++) put32(t->d, a + 4 * i, v[i]);
}
static u32 make_so(void *dev, Shd *s) { // "SLOT:TEN1.xy; ..."
    struct { const char *n; u32 idx; u8 st, cnt, slot; } d[64]; u32 n = 0, stride = 0; char tx[2048], *p = tx; snprintf(tx, sizeof tx, "%s", s->so);
    for (char *q; n < 64 && (q = strsep(&p, ";")); ) {
        while (isspace((u8)*q)) q++;
        if (!*q) continue;
        memset(&d[n], 0, sizeof d[n]); if (isdigit((u8)*q) && strchr(q, ':')) { d[n].slot = (u8)atoi(q); q = strchr(q, ':') + 1; while (isspace((u8)*q)) q++; }
        char *m = strchr(q, '.'); u32 mask = 15; if (m) { *m++ = 0; mask = 0; for (; *m; m++) { const char *x = strchr("xyzwrgba", tolower((u8)*m)); if (x && *x) mask |= 1u << ((x - "xyzwrgba") & 3); } if (!mask) mask = 15; }
        size_t l = strlen(q); while (l && isspace((u8)q[l - 1])) q[--l] = 0;
        size_t k = l; while (k && isdigit((u8)q[k - 1])) k--;
        d[n].idx = (u32)atoi(q + k); q[k] = 0; d[n].n = strcasecmp(q, "$SKIP") ? q : NULL; d[n].st = (u8)__builtin_ctz(mask); d[n].cnt = (u8)__builtin_popcount(mask); if (!d[n].slot) stride += 4u * d[n].cnt; n++;
    }
    for (u32 i = 0; i < n; i++) if (d[i].slot) stride = 0; // mỗi ngõ ra một phần tử: bước tự suy
    return CALL(dev, D_MK_GSSO, (u64)s->code, s->len, (u64)d, n, stride, (u64)&s->obj);
}
static u32 make_shader(Fx *e, Shd *s, u32 ot) {
    if (!s->code || !e->dev) return 0;
    if (s->so && *s->so) return make_so(e->dev, s);
    return CALL(e->dev, ot == OT_VS ? D_MK_VS : ot == OT_PS ? D_MK_PS : D_MK_GS, (u64)s->code, s->len, (u64)&s->obj);
}
static u32 make_state(Fx *e, State *s, u32 iv) { return !e->dev ? 0 : CALL(e->dev, iv == IV_BLEND ? D_MK_BLEND : iv == IV_DSS ? D_MK_DSS : iv == IV_RAST ? D_MK_RAST : D_MK_SAMP, (u64)s->d, (u64)&s->obj); }
static u32 cb_make(Fx *e, Cb *b) {
    if (!e->dev || !b->size) return 0;
    u32 d[5] = { b->size, 0, b->tb ? 8 : 4, 0, 0 }; void *init[2] = { b->data, NULL }; u32 r = CALL(e->dev, D_MK_BUF, (u64)d, (u64)init, (u64)&b->own_buf); if (r) return r;
    if (b->tb) { u32 v[6] = { 2, 1, 0, b->size / 16, 0, 0 }; r = CALL(e->dev, D_MK_SRV, (u64)b->own_buf, (u64)v, (u64)&b->own_srv); if (r) return r; }
    keep(&b->buf, b->own_buf); keep(&b->srv, b->own_srv); return 0;
}
static void fx_free(Fx *e) {
    for (u32 i = 0; i < e->ncb; i++) { Cb *b = &e->cb[i]; rel(b->buf); rel(b->srv); rel(b->own_srv); rel(b->own_buf); }
    for (u32 i = 0; e->var && i < e->nobj; i++) { Var *v = &e->var[e->nnum + i]; if (!v->t || !v->res) continue; u32 n = v->t->elems ? v->t->elems : 1; for (u32 k = 0; k < n; k++) { if (v->iv == IV_SHADER) rel(v->sh[k].obj); else if (v->iv >= IV_BLEND) rel(v->st[k].obj); else if (v->iv != IV_STRING) rel(v->res[k]); } }
    for (u32 i = 0; e->tech && i < e->ntech; i++) for (u32 k = 0; e->tech[i].pass && k < e->tech[i].npass; k++) for (int q = 0; q < 3; q++) rel(e->tech[i].pass[k].shd[q].obj);
    rel(e->dev); for (Blk *b = e->mem; b; ) { Blk *n = b->next; free(b); b = n; } free(e->blob); free(e);
}
static u32 fx_load(Fx *e, const u8 *p, size_t n) { // p: khối FX10
    if (n < 76) return E_FAIL;
    u32 h[19]; memcpy(h, p, 76); if (h[0] != 0xfeff1001 && h[0] != 0xfeff1011) return E_FAIL;
    if (h[4] || h[5] || h[6]) return E_NOTIMPL; // hiệu ứng con dùng biến của pool
    if (h[1] > 4096 || h[2] > 65536 || h[3] > 65536 || h[7] > 65536 || h[8] > n - 76) return E_FAIL;
    if (!(e->blob = calloc(1, n + 1))) return E_OUTOFMEMORY;
    memcpy(e->blob, p, n); e->u = e->blob + 76; e->un = h[8]; Rd r = { e->blob, n, 76 + (size_t)h[8], false };
    e->cb = al(e, h[1] * sizeof(Cb)); e->var = al(e, (h[2] + h[3]) * sizeof(Var)); e->tech = al(e, h[7] * sizeof(Tech)); if (e->bad) return E_OUTOFMEMORY; static Ty cbt[2] = { { .kind = 2, .obj = OT_CB, .name = "cbuffer" }, { .kind = 2, .obj = OT_CB, .name = "tbuffer" } }; cbt[0].vt = cbt[1].vt = vt_ty; cbt[0].el = &cbt[0]; cbt[1].el = &cbt[1];
    for (u32 i = 0; i < h[1]; i++) {
        Cb *b = &e->cb[i]; b->v.name = text(e, rd(&r)); b->size = rd(&r); u32 fl = rd(&r); b->nvar = rd(&r); b->v.bind = rd(&r); b->tb = fl & 1; b->v.e = e; b->v.t = &cbt[b->tb]; b->v.iv = IV_CB; b->v.vt = vt_iv[IV_CB]; b->v.ann = annots(e, &r, &b->v.nann); if (r.bad || e->bad || b->size > 65536 || b->nvar > h[2] - e->nnum) return E_FAIL;
        b->size = (b->size + 15) & ~15u; b->data = al(e, b->size + 64); b->v.mem = b->data; b->v.cap = b->size; b->v.cb = b; e->ncb++;
        for (u32 k = 0; k < b->nvar; k++) {
            Var *v = &e->var[e->nnum++]; v->name = text(e, rd(&r)); var_init(e, v, type_at(e, rd(&r), 0)); v->sem = text(e, rd(&r)); v->off = rd(&r); u32 def = rd(&r); v->flags = rd(&r); v->bind = v->flags & 4 ? v->off : 0; v->cb = b; v->ann = annots(e, &r, &v->nann); if (r.bad || e->bad || v->iv > IV_MATRIX || v->off > b->size) return E_FAIL;
            v->mem = b->data + v->off; v->cap = b->size - v->off; if (v->t->total > b->size - v->off) v->t->total = b->size - v->off; // phần tử cuối không có đệm
            if (def) { if (def >= e->un) return E_FAIL; u32 z = v->t->total < e->un - def ? v->t->total : e->un - def; memcpy(v->mem, e->u + def, z); }
        }
        b->dirty = true;
    }
    if (e->nnum != h[2]) return E_FAIL;
    for (u32 i = 0; i < h[3]; i++) { // khối trạng thái có thể trỏ tới biến đứng sau: đọc hai lượt
        Var *v = &e->var[e->nnum + i]; v->name = text(e, rd(&r)); var_init(e, v, type_at(e, rd(&r), 0)); v->sem = text(e, rd(&r)); v->bind = rd(&r); if (r.bad || e->bad || v->t->kind != 2) return E_FAIL; u32 k = v->t->elems ? v->t->elems : 1; e->nobj++;
        if (v->iv == IV_STRING) { v->str = al(e, k * sizeof(char *)); for (u32 q = 0; q < k; q++) v->str[q] = text(e, rd(&r)); }
        else if (v->iv == IV_SHADER) { v->sh = al(e, k * sizeof(Shd)); for (u32 q = 0; q < k && !e->bad; q++) { shader_at(e, &v->sh[q], rd(&r)); if (v->t->obj == OT_GSSO) v->sh[q].so = text(e, rd(&r)); } }
        else if (v->iv >= IV_BLEND) { v->st = al(e, k * sizeof(State)); for (u32 q = 0; q < k && !r.bad; q++) { state_default(v->st[q].d, v->iv); u32 m = rd(&r); for (u32 z = 0; z < m && !r.bad; z++) { Set s = { 0 }; size_t back = r.at; if (!set_at(e, &r, &s) && !r.bad) { if (s.st == 55) { u32 o; memcpy(&o, r.p + back + 12, 4); v->st[q].tex = (char *)text(e, s.kind == 2 ? o : at32(e, o)); } continue; } state_set(e, &v->st[q], v->iv, &s); } } }
        else v->res = al(e, k * sizeof(void *));
        v->ann = annots(e, &r, &v->nann); if (r.bad || e->bad) return E_FAIL;
    }
    for (u32 i = 0; i < h[7]; i++) {
        Tech *t = &e->tech[i]; t->vt = vt_tech; t->e = e; t->name = text(e, rd(&r)); u32 np = rd(&r); t->ann = annots(e, &r, &t->nann); if (r.bad || e->bad || np > 4096) return E_FAIL; t->pass = al(e, np * sizeof(Pass)); t->npass = np; e->ntech++;
        for (u32 k = 0; k < np; k++) {
            Pass *q = &t->pass[k]; q->vt = vt_pass; q->e = e; q->name = text(e, rd(&r)); u32 ns = rd(&r); q->ann = annots(e, &r, &q->nann); if (r.bad || e->bad || ns > 4096) return E_FAIL; q->set = al(e, ns * sizeof(Set));
            for (u32 z = 0; z < ns; z++) {
                Set *s = &q->set[q->nset]; size_t back = r.at; memset(s, 0, sizeof *s); if (!set_at(e, &r, s)) { if (r.bad || e->bad) return E_FAIL; log_api("effect: pass %s: lệnh gán %u kiểu %u không đọc được", q->name ? q->name : "?", s->st, s->kind); continue; }
                q->nset++; if (s->kind != 7) continue;
                if (s->st < 6 || s->st > 8) return E_FAIL;
                u32 o; memcpy(&o, r.p + back + 12, 4); Shd *sh = &q->shd[s->st - 6]; shader_at(e, sh, at32(e, o)); sh->so = text(e, at32(e, o + 4)); if (e->bad) return E_FAIL;
                Var *v = &q->inl[s->st - 6]; static Ty st[3]; static const u8 ot[3] = { OT_VS, OT_PS, OT_GS }; static const char *const nm[3] = { "vertexshader", "pixelshader", "geometryshader" }; Ty *ty = &st[s->st - 6]; *ty = (Ty){ .vt = vt_ty, .kind = 2, .obj = ot[s->st - 6], .name = nm[s->st - 6], .el = ty }; var_init(e, v, ty); v->name = "$Anonymous"; v->sh = sh; s->v = v;
                u32 hr = make_shader(e, sh, ty->obj); if (hr) return hr;
            }
        }
    }
    for (u32 i = 0; i < e->ncb; i++) { u32 hr = cb_make(e, &e->cb[i]); if (hr) return hr; }
    for (u32 i = 0; i < e->nobj; i++) { Var *v = &e->var[e->nnum + i]; u32 k = v->t->elems ? v->t->elems : 1, hr = 0; for (u32 q = 0; q < k && !hr; q++) hr = v->iv == IV_SHADER ? make_shader(e, &v->sh[q], v->t->obj == OT_GSSO ? OT_GS : v->t->obj) : v->iv >= IV_BLEND ? make_state(e, &v->st[q], v->iv) : 0; if (hr) return hr; }
    return e->bad ? E_FAIL : 0;
}

// ======== kiểu ========
#define TY P(Ty, 0)
F(t_valid) { return TY != &no_ty; }
F(t_desc) {
    struct { const char *n; u32 cls, type, el, mem, rows, cols, packed, total, stride; } *d = P(void, 1); Ty *t = TY; if (!d || t == &no_ty) return d ? E_FAIL : E_INVALIDARG; memset(d, 0, sizeof *d);
    static const u8 num[] = { 0, 3, 2, 19, 1 }; static const u8 obj[] = { [OT_STRING] = 4, [OT_BLEND] = 24, [OT_DSS] = 23, [OT_RAST] = 22, [OT_PS] = 15, [OT_VS] = 16, [OT_GS] = 21, [OT_GSSO] = 21, [OT_TEX] = 5, 6, 28, 7, 29, 32, 33, 8, 9, 26, 30, 31, 10, 25, 34 }; // D3D10_SVT
    d->n = t->name; d->el = t->elems; d->mem = t->nmem; d->packed = t->packed; d->total = t->total; d->stride = t->stride;
    if (t->kind == 1) { d->cls = t->lay == 1 ? 0 : t->lay == 2 ? 1 : t->colm ? 3 : 2; d->type = t->scalar < 5 ? num[t->scalar] : 0; d->rows = t->rows; d->cols = t->cols; } else if (t->kind == 3) d->cls = 5; else { d->cls = 4; d->type = t->obj < COUNT(obj) ? obj[t->obj] : 0; }
    return 0;
}
F(t_mem_i) { Ty *t = TY; return (u64)(U32(1) < t->nmem ? t->mem[U32(1)].t : &no_ty); }
F(t_mem_n) { Ty *t = TY; for (u32 i = 0; i < t->nmem; i++) if (is(t->mem[i].name, P(char, 1))) return (u64)t->mem[i].t; return (u64)&no_ty; }
F(t_mem_s) { Ty *t = TY; for (u32 i = 0; i < t->nmem; i++) if (ieq(t->mem[i].sem, P(char, 1))) return (u64)t->mem[i].t; return (u64)&no_ty; }
F(t_mname) { Ty *t = TY; return (u64)(U32(1) < t->nmem ? t->mem[U32(1)].name : NULL); }
F(t_msem) { Ty *t = TY; return (u64)(U32(1) < t->nmem ? t->mem[U32(1)].sem : NULL); }

// ======== biến ========
#define V P(Var, 0)
#define NEED(kind) Var *v = V; if (v->iv != (kind) || !v->e) return E_FAIL
static u32 count_of(const Var *v) { return v->t && v->t->elems ? v->t->elems : 1; }
F(v_valid) { return V->e != NULL; }
F(v_type) { return (u64)(V->t ? V->t : &no_ty); }
F(v_desc) { struct { const char *n, *s; u32 fl, ann, off, bind; } *d = P(void, 1); Var *v = V; if (!d) return E_INVALIDARG; if (!v->e) return E_FAIL; d->n = v->name; d->s = v->sem; d->fl = v->flags; d->ann = v->nann; d->off = v->off; d->bind = v->bind == ~0u ? 0 : v->bind; if (v->bind != ~0u && (v->iv == IV_CB || v->iv >= IV_STRING)) d->fl |= 4; return 0; }
static u64 ann_i(Var *a, u32 n, u32 i) { return (u64)(i < n ? &a[i] : &no_var[IV_VAR]); }
static u64 ann_n(Var *a, u32 n, const char *s) { for (u32 i = 0; i < n; i++) if (is(a[i].name, s)) return (u64)&a[i]; return (u64)&no_var[IV_VAR]; }
F(v_ann_i) { return ann_i(V->ann, V->nann, U32(1)); }
F(v_ann_n) { return ann_n(V->ann, V->nann, P(char, 1)); }
static pthread_mutex_t kid_mu = PTHREAD_MUTEX_INITIALIZER;
static Var *member(Var *v, u32 i) {
    if (!v->e || !v->t || v->t->kind != 3 || v->t->elems || i >= v->t->nmem) return &no_var[IV_VAR];
    pthread_mutex_lock(&kid_mu); if (!v->memb) { Var *m = al(v->e, v->t->nmem * sizeof(Var)); for (u32 k = 0; m && k < v->t->nmem; k++) { Mem *q = &v->t->mem[k]; var_init(v->e, &m[k], q->t); if (m[k].iv > IV_MATRIX) m[k].iv = IV_VAR, m[k].vt = vt_iv[IV_VAR]; m[k].name = q->name; m[k].sem = q->sem; m[k].off = v->off + q->off; m[k].cb = v->cb; if (v->mem && q->off < v->cap) m[k].mem = v->mem + q->off, m[k].cap = v->cap - q->off; else m[k].iv = IV_VAR, m[k].vt = vt_iv[IV_VAR]; } v->memb = m; } pthread_mutex_unlock(&kid_mu); return v->memb ? &v->memb[i] : &no_var[IV_VAR];
}
static Var *element(Var *v, u32 i) {
    if (!v->e || !v->t || (v->t->elems ? i >= v->t->elems : i || v->iv == IV_CB)) return &no_var[IV_VAR];
    if (!v->t->elems) return v;
    pthread_mutex_lock(&kid_mu); if (!v->elem) { Var *m = al(v->e, v->t->elems * sizeof(Var)); for (u32 k = 0; m && k < v->t->elems; k++) { m[k] = *v; m[k].elem = m[k].memb = NULL; m[k].t = v->t->el; m[k].off = v->off + k * v->t->stride; if (v->mem) { const u32 at = k * v->t->stride; const bool in = at < v->cap; m[k].mem = in ? v->mem + at : v->mem; m[k].cap = in ? v->cap - at : 0; } m[k].first = k; if (v->iv == IV_SHADER) m[k].sh = v->sh + k; else if (v->iv == IV_STRING) m[k].str = v->str + k; else if (v->iv >= IV_BLEND) m[k].st = v->st + k; else if (v->iv >= IV_SRV) m[k].res = v->res + k; } v->elem = m; } pthread_mutex_unlock(&kid_mu); return v->elem ? &v->elem[i] : &no_var[IV_VAR];
}
F(v_mem_i) { return (u64)member(V, U32(1)); }
F(v_mem_n) { Var *v = V; if (v->t && v->t->kind == 3) for (u32 i = 0; i < v->t->nmem; i++) if (is(v->t->mem[i].name, P(char, 1))) return (u64)member(v, i); return (u64)&no_var[IV_VAR]; }
F(v_mem_s) { Var *v = V; if (v->t && v->t->kind == 3) for (u32 i = 0; i < v->t->nmem; i++) if (ieq(v->t->mem[i].sem, P(char, 1))) return (u64)member(v, i); return (u64)&no_var[IV_VAR]; }
F(v_elem) { return (u64)element(V, U32(1)); }
F(v_cb) { Var *v = V; return (u64)(v->cb && v->iv != IV_CB ? &v->cb->v : &no_var[IV_CB]); }
#define AS(n, k) F(v_as_##n) { return (u64)(V->iv == (k) ? V : &no_var[k]); }
AS(scalar, IV_SCALAR) AS(vector, IV_VECTOR) AS(matrix, IV_MATRIX) AS(string, IV_STRING) AS(srv, IV_SRV) AS(rtv, IV_RTV) AS(dsv, IV_DSV) AS(cb, IV_CB) AS(shader, IV_SHADER) AS(blend, IV_BLEND) AS(dss, IV_DSS) AS(rast, IV_RAST) AS(samp, IV_SAMP)
static void touch(Var *v) { if (v->cb) v->cb->dirty = true; }
static u32 room(const Var *v) { return v->cap; }
F(v_raw_set) { Var *v = V; if (!v->e || !v->mem || !P(void, 1)) return E_FAIL; if ((u64)U32(2) + U32(3) > room(v)) return E_INVALIDARG; memcpy(v->mem + U32(2), P(void, 1), U32(3)); touch(v); return 0; }
F(v_raw_get) { Var *v = V; if (!v->e || !v->mem || !P(void, 1)) return E_FAIL; if ((u64)U32(2) + U32(3) > room(v)) return E_INVALIDARG; memcpy(P(void, 1), v->mem + U32(2), U32(3)); return 0; }
// Đổi giữa kiểu của chương trình (1 thực, 2 nguyên, 4 đúng/sai) và kiểu lưu trong hiệu ứng
static u32 num(u32 x, u32 from, u32 to) {
    if (from == 3) from = 2;
    if (to == 3) to = 2;
    if (from == to) return x;
    float f; memcpy(&f, &x, 4); if (to == 1) { f = from == 4 ? (x ? 1.f : 0.f) : (float)(i32)x; memcpy(&x, &f, 4); return x; }
    if (to == 4) return from == 1 ? f != 0 : x != 0;
    return from == 4 ? x != 0 : f != f ? 0 : f >= 2147483648.f ? 0x7fffffffu : f <= -2147483648.f ? 0x80000000u : (u32)(i32)f;
}
static u32 cells(Var *v, u32 *p, u32 from, u32 n, u32 cols, u32 ty, bool set) { // từng phần tử một dòng thanh ghi
    if (!v->e || !p) return v->e ? E_INVALIDARG : E_FAIL;
    u32 have = count_of(v), room_ = room(v); if (from >= have) return n ? E_INVALIDARG : 0; if (n > have - from) n = have - from;
    for (u32 i = 0; i < n; i++) for (u32 k = 0; k < cols; k++) { u64 o = (u64)(from + i) * (v->t->elems ? v->t->stride : 0) + 4 * k; if (o + 4 > room_) return 0; if (set) { u32 x = num(p[i * cols + k], ty, v->t->scalar); memcpy(v->mem + o, &x, 4); } else { u32 x; memcpy(&x, v->mem + o, 4); p[i * cols + k] = num(x, v->t->scalar, ty); } }
    if (set) touch(v);
    return 0;
}
F(s_setf) { NEED(IV_SCALAR); float f = argf(c, 1); u32 x; memcpy(&x, &f, 4); return cells(v, &x, 0, 1, 1, 1, true); }
#define SC(n, ty, one, set) F(s_##n) { NEED(IV_SCALAR); return cells(v, P(u32, 1), one ? 0 : U32(2), one ? 1 : U32(3), 1, ty, set); }
SC(getf, 1, true, false) SC(setfa, 1, false, true) SC(getfa, 1, false, false) SC(geti, 2, true, false) SC(setia, 2, false, true) SC(getia, 2, false, false) SC(getb, 4, true, false) SC(setba, 4, false, true) SC(getba, 4, false, false)
F(s_seti) { NEED(IV_SCALAR); u32 x = U32(1); return cells(v, &x, 0, 1, 1, 2, true); }
F(s_setb) { NEED(IV_SCALAR); u32 x = U32(1); return cells(v, &x, 0, 1, 1, 4, true); }
static u32 vecs(Var *v, u32 *p, u32 from, u32 n, u32 ty, bool set, bool arr) { // mảng: mỗi vector chiếm 4 số
    if (!arr) return cells(v, p, 0, 1, v->t->cols, ty, set);
    if (!p) return E_INVALIDARG;
    for (u32 i = 0; i < n && from + i < count_of(v); i++) { Var *q = element(v, from + i); u32 r = q->e ? cells(q, p + 4 * i, 0, 1, v->t->cols, ty, set) : E_FAIL; if (r) return r; }
    return 0;
}
#define VC(n, ty, set) F(vc_##n) { NEED(IV_VECTOR); return vecs(v, P(u32, 1), 0, 1, ty, set, false); } F(vc_##n##a) { NEED(IV_VECTOR); return vecs(v, P(u32, 1), U32(2), U32(3), ty, set, true); }
VC(setb, 4, true) VC(seti, 2, true) VC(setf, 1, true) VC(getb, 4, false) VC(geti, 2, false) VC(getf, 1, false)
static u32 mats(Var *v, float *p, u32 from, u32 n, bool set, bool tr) { // p: ma trận 4x4 theo hàng; tr: theo cột
    if (!p) return E_INVALIDARG;
    u32 have = count_of(v), z = room(v); Ty *t = v->t;
    for (u32 i = 0; i < n && from + i < have; i++, p += 16) for (u32 r = 0; r < t->rows; r++) for (u32 k = 0; k < t->cols; k++) {
        u64 o = (u64)(from + i) * (t->elems ? t->stride : 0) + (t->colm ? k * 16 + r * 4 : r * 16 + k * 4); float *q = tr ? &p[k * 4 + r] : &p[r * 4 + k]; if (o + 4 > z) continue;
        u32 x; if (set) { memcpy(&x, q, 4); x = num(x, 1, t->scalar); memcpy(v->mem + o, &x, 4); } else { memcpy(&x, v->mem + o, 4); x = num(x, t->scalar, 1); memcpy(q, &x, 4); }
    }
    if (set) touch(v);
    return 0;
}
#define MX(n, set, tr) F(m_##n) { NEED(IV_MATRIX); return mats(v, P(float, 1), 0, 1, set, tr); } F(m_##n##a) { NEED(IV_MATRIX); return mats(v, P(float, 1), U32(2), U32(3), set, tr); }
MX(set, true, false) MX(get, false, false) MX(sett, true, true) MX(gett, false, true)
F(st_get) { NEED(IV_STRING); if (!P(void *, 1)) return E_INVALIDARG; *P(const char *, 1) = v->str[0]; return 0; }
F(st_geta) { NEED(IV_STRING); if (!P(void *, 1)) return E_INVALIDARG; for (u32 i = 0; i < U32(3) && U32(2) + i < count_of(v); i++) P(const char *, 1)[i] = v->str[U32(2) + i]; return 0; }
static u32 objs(Var *v, void **p, u32 from, u32 n, bool set) { if (!p) return E_INVALIDARG; if (v->iv < IV_SRV || v->iv > IV_DSV || !v->e) return E_FAIL; for (u32 i = 0; i < n && from + i < count_of(v); i++) { if (set) keep(&v->res[from + i], p[i]); else { p[i] = v->res[from + i]; add(p[i]); } } return 0; }
F(o_set) { void *o = P(void, 1); return objs(V, &o, 0, 1, true); }
F(o_get) { return objs(V, P(void *, 1), 0, 1, false); }
F(o_seta) { return objs(V, P(void *, 1), U32(2), U32(3), true); }
F(o_geta) { return objs(V, P(void *, 1), U32(2), U32(3), false); }
F(cb_set) { NEED(IV_CB); keep(&v->cb->buf, P(void, 1) ? P(void, 1) : v->cb->own_buf); return 0; }
F(cb_get) { NEED(IV_CB); if (!P(void *, 1)) return E_INVALIDARG; *P(void *, 1) = v->cb->buf; add(v->cb->buf); return 0; }
F(cb_sett) { NEED(IV_CB); if (!v->cb->tb) return E_FAIL; keep(&v->cb->srv, P(void, 1) ? P(void, 1) : v->cb->own_srv); return 0; }
F(cb_gett) { NEED(IV_CB); if (!P(void *, 1)) return E_INVALIDARG; if (!v->cb->tb) return E_FAIL; *P(void *, 1) = v->cb->srv; add(v->cb->srv); return 0; }
F(so_get) { Var *v = V; if (!v->e || v->iv < IV_BLEND) return E_FAIL; if (!P(void *, 2) || U32(1) >= count_of(v)) return E_INVALIDARG; *P(void *, 2) = v->st[U32(1)].obj; add(v->st[U32(1)].obj); return 0; }
F(so_desc) { Var *v = V; static const u8 z[] = { [IV_BLEND] = 68, [IV_DSS] = 52, [IV_RAST] = 40, [IV_SAMP] = 52 }; if (!v->e || v->iv < IV_BLEND) return E_FAIL; if (!P(void, 2) || U32(1) >= count_of(v)) return E_INVALIDARG; memcpy(P(void, 2), v->st[U32(1)].d, z[v->iv]); return 0; }
static const u8 *chunk(const Shd *s, const char *tag, u32 *len) { if (!s->code) return NULL; u32 k; memcpy(&k, s->code + 28, 4); for (u32 i = 0; i < k && 36 + 4 * (u64)i <= s->len; i++) { u32 a; memcpy(&a, s->code + 32 + 4 * i, 4); if ((u64)a + 8 > s->len || memcmp(s->code + a, tag, 4)) continue; memcpy(len, s->code + a + 4, 4); return *len <= s->len - a - 8 ? s->code + a + 8 : NULL; } return NULL; }
static u32 sig_count(const Shd *s, const char *tag) { u32 l, n = 0; const u8 *p = chunk(s, tag, &l); if (p && l >= 8) memcpy(&n, p, 4); return n; }
F(sh_desc) { NEED(IV_SHADER); struct { const u8 *sig; u32 inl; const u8 *code; u32 len; const char *so; u32 in, out; } *d = P(void, 2); if (!d || U32(1) >= count_of(v)) return E_INVALIDARG; Shd *s = &v->sh[U32(1)]; memset(d, 0, sizeof *d); d->sig = s->code; d->inl = is(v->name, "$Anonymous"); d->code = s->code; d->len = s->len; d->so = s->so; d->in = sig_count(s, "ISGN"); d->out = sig_count(s, "OSGN"); return 0; }
static u32 sh_obj(Var *v, u32 i, void **o, u32 a, u32 b) { if (!v->e || v->iv != IV_SHADER) return E_FAIL; if (!o || i >= count_of(v)) return E_INVALIDARG; *o = NULL; if (v->t->obj != a && v->t->obj != b) return E_FAIL; *o = v->sh[i].obj; add(*o); return 0; }
F(sh_vs) { return sh_obj(V, U32(1), P(void *, 2), OT_VS, OT_VS); }
F(sh_gs) { return sh_obj(V, U32(1), P(void *, 2), OT_GS, OT_GSSO); }
F(sh_ps) { return sh_obj(V, U32(1), P(void *, 2), OT_PS, OT_PS); }
static u32 sh_sig(Var *v, u32 i, u32 k, void *out, const char *tag) {
    struct { const char *n; u32 idx, reg, sys, type; u8 mask, rw; } *d = out; if (!v->e || v->iv != IV_SHADER) return E_FAIL; if (!d || i >= count_of(v)) return E_INVALIDARG; u32 l, n, w[6]; const u8 *p = chunk(&v->sh[i], tag, &l); if (!p || l < 8) return E_FAIL;
    memcpy(&n, p, 4); if (k >= n || 8 + 24 * (u64)(k + 1) > l) return E_INVALIDARG; memcpy(w, p + 8 + 24 * k, 24); if (w[0] >= l) return E_FAIL; memset(d, 0, sizeof *d); d->n = (const char *)p + w[0]; d->idx = w[1]; d->sys = w[2]; d->type = w[3]; d->reg = w[4]; d->mask = (u8)w[5]; d->rw = (u8)(w[5] >> 8); return 0;
}
F(sh_in) { return sh_sig(V, U32(1), U32(2), P(void, 3), "ISGN"); }
F(sh_out) { return sh_sig(V, U32(1), U32(2), P(void, 3), "OSGN"); }

// ======== pass, technique ========
static u32 pick_ix(const Set *s) { u32 x = 0; if (s->kind == 3) return s->k; if (s->kind == 4 && s->ix && s->ix->mem) { memcpy(&x, s->ix->mem, 4); x = num(x, s->ix->t->scalar, 2); } return x; }
static u32 pick_num(const Set *s) { u32 x = s->num[0]; if (s->kind == 2 && s->v && s->v->mem) { memcpy(&x, s->v->mem, 4); x = num(x, s->v->t->scalar, 2); } return x; }
#define PS_ P(Pass, 0)
F(p_valid) { return PS_->e != NULL; }
F(p_desc) {
    struct { const char *n; u32 ann; const u8 *sig; u64 sigz; u32 ref, mask; float bf[4]; } *d = P(void, 1); Pass *p = PS_; if (!d) return E_INVALIDARG; if (!p->e) return E_FAIL; memset(d, 0, sizeof *d); d->n = p->name; d->ann = p->nann; d->mask = ~0u;
    for (u32 i = 0; i < p->nset; i++) { Set *s = &p->set[i]; if (s->st == 6 && s->v && s->v->iv == IV_SHADER) { u32 k = pick_ix(s); if (k < count_of(s->v)) { d->sig = s->v->sh[k].code; d->sigz = s->v->sh[k].len; } } else if (s->st == 9) d->ref = pick_num(s); else if (s->st == 11) d->mask = pick_num(s); else if (s->st == 10) memcpy(d->bf, s->kind == 2 && s->v && s->v->mem ? s->v->mem : (u8 *)s->num, 16); }
    return 0;
}
static u32 p_shader(Pass *p, void *out, u32 st) { struct { Var *v; u32 i; } *d = out; if (!d) return E_INVALIDARG; if (!p->e) return E_FAIL; d->v = &no_var[IV_SHADER]; d->i = 0; for (u32 i = 0; i < p->nset; i++) if (p->set[i].st == st && p->set[i].v) { d->v = p->set[i].v; d->i = pick_ix(&p->set[i]); } return 0; }
F(p_vs) { return p_shader(PS_, P(void, 1), 6); }
F(p_gs) { return p_shader(PS_, P(void, 1), 8); }
F(p_ps) { return p_shader(PS_, P(void, 1), 7); }
F(p_ann_i) { return ann_i(PS_->ann, PS_->nann, U32(1)); }
F(p_ann_n) { return ann_n(PS_->ann, PS_->nann, P(char, 1)); }
static Var *bound(Fx *e, const char *n, u32 *k) { // tên trong RDEF: "bien" hoặc "bien[3]"
    char b[256]; const char *q = strchr(n, '['); *k = 0; if (!q) return var_named(e, n); size_t l = (size_t)(q - n); if (l >= sizeof b) return NULL; memcpy(b, n, l); b[l] = 0; *k = (u32)atoi(q + 1); return var_named(e, b);
}
static void cb_push(Fx *e, Cb *b) { if (b->dirty && b->own_buf) { b->dirty = false; CALL(e->dev, D_UPDATE, (u64)b->own_buf, 0, 0, (u64)b->data, 0, 0); } }
static void bind_shader(Fx *e, const Shd *s, u32 st) {
    static const u8 cb[] = { D_VS_CB, D_PS_CB, D_GS_CB }, tx[] = { D_VS_SRV, D_PS_SRV, D_GS_SRV }, sm[] = { D_VS_SAMP, D_PS_SAMP, D_GS_SAMP }; st -= 6;
    for (int i = 0; i < s->nb; i++) {
        const Bind *b = &s->b[i]; void *o = NULL; u32 k;
        if (b->type <= 1) { for (u32 q = 0; q < e->ncb; q++) if (is(e->cb[q].v.name, b->name)) { cb_push(e, &e->cb[q]); o = b->type ? e->cb[q].srv : e->cb[q].buf; CALL(e->dev, b->type ? tx[st] : cb[st], b->slot, 1, (u64)&o); break; } continue; }
        Var *v = bound(e, b->name, &k); if (!v) continue;
        for (u32 q = 0; q < (b->count ? b->count : 1); q++, k++) { if (b->type == 3) { if (v->iv != IV_SAMP || k >= count_of(v)) break; o = v->st[k].obj; CALL(e->dev, sm[st], b->slot + q, 1, (u64)&o); } else { Var *t = v; u32 n = k; if (v->iv == IV_SAMP) { t = k < count_of(v) ? var_named(e, v->st[k].tex) : NULL; n = 0; } if (!t || t->iv != IV_SRV || n >= count_of(t)) break; o = t->res[n]; CALL(e->dev, tx[st], b->slot + q, 1, (u64)&o); } }
    }
}
F(p_apply) {
    Pass *p = PS_; Fx *e = p->e; if (!e || !e->dev) return E_FAIL; void *rt[8] = { 0 }, *dsv = NULL, *bl = NULL, *ds = NULL; u32 nrt = 0, ref = 0, mask = ~0u, hr = 0; float bf[4] = { 1, 1, 1, 1 }; bool om = false, b_ = false, d_ = false;
    for (u32 i = 0; i < p->nset; i++) {
        Set *s = &p->set[i]; Var *v = s->v; u32 k = pick_ix(s); if (v && s->st <= 8 && k >= count_of(v)) { hr = E_FAIL; continue; }
        switch (s->st) {
        case 0: { void *o = v && v->iv == IV_RAST ? v->st[k].obj : NULL; CALL(e->dev, D_RAST, (u64)o); break; }
        case 1: ds = v && v->iv == IV_DSS ? v->st[k].obj : NULL; d_ = true; break; case 2: bl = v && v->iv == IV_BLEND ? v->st[k].obj : NULL; b_ = true; break;
        case 3: if (s->index < 8) { rt[s->index] = v && v->iv == IV_RTV ? v->res[k] : NULL; if (s->index + 1 > nrt) nrt = s->index + 1; } om = true; break; case 4: dsv = v && v->iv == IV_DSV ? v->res[k] : NULL; om = true; break;
        case 6: case 7: case 8: { Shd *h = v && v->iv == IV_SHADER ? &v->sh[k] : NULL; CALL(e->dev, s->st == 6 ? D_VS : s->st == 7 ? D_PS : D_GS, (u64)(h ? h->obj : NULL)); if (h) bind_shader(e, h, s->st); break; }
        case 9: ref = pick_num(s); break; case 10: memcpy(bf, s->kind == 2 && v && v->mem ? v->mem : (u8 *)s->num, 16); break; case 11: mask = pick_num(s); break;
        default: break;
        }
    }
    if (om) CALL(e->dev, D_RT, nrt, (u64)rt, (u64)dsv);
    if (b_) CALL(e->dev, D_BLEND, (u64)bl, (u64)bf, mask);
    if (d_) CALL(e->dev, D_DSS, (u64)ds, ref);
    return hr;
}
// Mặt nạ trạng thái mà pass đụng tới. Bố cục 76 byte của D3D10_STATE_BLOCK_MASK
static void mask_bit(u8 *m, u32 at, u32 i) { m[at + i / 8] |= (u8)(1u << (i & 7)); }
static u32 p_mask(Pass *p, u8 *m) {
    if (!m) return E_INVALIDARG;
    if (!p->e) return E_FAIL; // VS, GS, PS: mỗi tầng 1 + 2 + 16 + 2 byte
    for (u32 i = 0; i < p->nset; i++) {
        Set *s = &p->set[i]; if (s->st >= 6 && s->st <= 8) { u32 o = (s->st == 6 ? 0u : s->st == 8 ? 1u : 2u) * 21; m[o] = 1; u32 k = pick_ix(s); if (!s->v || s->v->iv != IV_SHADER || k >= count_of(s->v)) continue; Shd *h = &s->v->sh[k]; for (int q = 0; q < h->nb; q++) for (u32 z = 0; z < 128 && z < (h->b[q].count ? h->b[q].count : 1); z++) { u32 at = h->b[q].slot + z; if (h->b[q].type == 3) { if (at < 16) mask_bit(m, o + 1, at); } else if (!h->b[q].type) { if (at < 14) mask_bit(m, o + 19, at); } else if (at < 128) mask_bit(m, o + 3, at); } continue; }
        const u32 t = 63 + 2; // IA: 2 byte đệm đỉnh, 1 chỉ số, 1 bố cục, 1 kiểu hình
        if (s->st == 3 || s->st == 4) m[t + 3] = 1; else if (s->st == 1) m[t + 4] = 1; else if (s->st == 2) m[t + 5] = 1; else if (s->st == 0) m[t + 8] = 1;
    }
    return 0;
}
F(p_sbm) { if (P(void, 1)) memset(P(void, 1), 0, 76); return p_mask(PS_, P(u8, 1)); }
#define TE P(Tech, 0)
F(q_valid) { return TE->e != NULL; }
F(q_desc) { struct { const char *n; u32 np, na; } *d = P(void, 1); if (!d) return E_INVALIDARG; if (!TE->e) return E_FAIL; d->n = TE->name; d->np = TE->npass; d->na = TE->nann; return 0; }
F(q_ann_i) { return ann_i(TE->ann, TE->nann, U32(1)); }
F(q_ann_n) { return ann_n(TE->ann, TE->nann, P(char, 1)); }
F(q_pass_i) { return (u64)(U32(1) < TE->npass ? &TE->pass[U32(1)] : &no_pass); }
F(q_pass_n) { Tech *t = TE; for (u32 i = 0; i < t->npass; i++) if (is(t->pass[i].name, P(char, 1))) return (u64)&t->pass[i]; return (u64)&no_pass; }
F(q_sbm) { u8 *m = P(u8, 1); if (!m) return E_INVALIDARG; if (!TE->e) return E_FAIL; memset(m, 0, 76); for (u32 i = 0; i < TE->npass; i++) p_mask(&TE->pass[i], m); return 0; }

// ======== hiệu ứng ========
#define FX P(Fx, 0)
static const Guid iid_unk = { 0, 0, 0, { 0xc0, 0, 0, 0, 0, 0, 0, 0x46 } }, iid_fx = { 0x51b0ca8b, 0xec0b, 0x4519, { 0x87, 0x0d, 0x8e, 0xe1, 0xcb, 0x50, 0x17, 0xc7 } };
F(e_qi) { void **o = P(void *, 2); if (!o) return E_POINTER; *o = NULL; if (!P(Guid, 1) || (!guid_eq(P(Guid, 1), &iid_unk) && !guid_eq(P(Guid, 1), &iid_fx))) return E_NOINTERFACE; FX->ref++; *o = FX; return 0; }
F(e_add) { return (u32)++FX->ref; }
F(e_rel) { int k = --FX->ref; if (!k) fx_free(FX); return (u32)k; }
F(e_valid) { return 1; }
F(e_false) { return 0; }
F(e_dev) { if (!P(void *, 1)) return E_INVALIDARG; *P(void *, 1) = FX->dev; add(FX->dev); return 0; }
F(e_desc) { u32 *d = P(u32, 1); if (!d) return E_INVALIDARG; Fx *e = FX; u32 v[6] = { 0, e->ncb, 0, e->nnum + e->nobj, 0, e->ntech }; memcpy(d, v, 24); return 0; }
F(e_cb_i) { return (u64)(U32(1) < FX->ncb ? &FX->cb[U32(1)].v : &no_var[IV_CB]); }
F(e_cb_n) { Fx *e = FX; for (u32 i = 0; i < e->ncb; i++) if (is(e->cb[i].v.name, P(char, 1))) return (u64)&e->cb[i].v; return (u64)&no_var[IV_CB]; }
F(e_var_i) { return (u64)(U32(1) < FX->nnum + FX->nobj ? &FX->var[U32(1)] : &no_var[IV_VAR]); }
F(e_var_n) { Var *v = P(char, 1) ? var_named(FX, P(char, 1)) : NULL; return (u64)(v ? v : &no_var[IV_VAR]); }
F(e_var_s) { Fx *e = FX; for (u32 i = 0; i < e->nnum + e->nobj; i++) if (ieq(e->var[i].sem, P(char, 1))) return (u64)&e->var[i]; return (u64)&no_var[IV_VAR]; }
F(e_tech_i) { return (u64)(U32(1) < FX->ntech ? &FX->tech[U32(1)] : &no_tech); }
F(e_tech_n) { Fx *e = FX; for (u32 i = 0; i < e->ntech; i++) if (is(e->tech[i].name, P(char, 1))) return (u64)&e->tech[i]; return (u64)&no_tech; }
F(e_opt) { FX->opt = true; return 0; }
F(e_isopt) { return FX->opt; }
static void tables(void) {
    #define BASE v_valid, v_type, v_desc, v_ann_i, v_ann_n, v_mem_i, v_mem_n, v_mem_s, v_elem, v_cb, v_as_scalar, v_as_vector, v_as_matrix, v_as_string, v_as_srv, v_as_rtv, v_as_dsv, v_as_cb, v_as_shader, v_as_blend, v_as_dss, v_as_rast, v_as_samp, v_raw_set, v_raw_get
    #define T(k, nm, ...) do { static const ApiFn f_[] = { BASE, ##__VA_ARGS__ }; vt_iv[k] = com_vtable(nm, f_, COUNT(f_)); } while (0)
    T(IV_VAR, "ID3D10EffectVariable"); T(IV_CB, "ID3D10EffectConstantBuffer", cb_set, cb_get, cb_sett, cb_gett);
    T(IV_SCALAR, "ID3D10EffectScalarVariable", s_setf, s_getf, s_setfa, s_getfa, s_seti, s_geti, s_setia, s_getia, s_setb, s_getb, s_setba, s_getba);
    T(IV_VECTOR, "ID3D10EffectVectorVariable", vc_setb, vc_seti, vc_setf, vc_getb, vc_geti, vc_getf, vc_setba, vc_setia, vc_setfa, vc_getba, vc_getia, vc_getfa);
    T(IV_MATRIX, "ID3D10EffectMatrixVariable", m_set, m_get, m_seta, m_geta, m_sett, m_gett, m_setta, m_getta); T(IV_STRING, "ID3D10EffectStringVariable", st_get, st_geta);
    T(IV_SRV, "ID3D10EffectShaderResourceVariable", o_set, o_get, o_seta, o_geta); T(IV_RTV, "ID3D10EffectRenderTargetViewVariable", o_set, o_get, o_seta, o_geta); T(IV_DSV, "ID3D10EffectDepthStencilViewVariable", o_set, o_get, o_seta, o_geta);
    T(IV_SHADER, "ID3D10EffectShaderVariable", sh_desc, sh_vs, sh_gs, sh_ps, sh_in, sh_out); T(IV_BLEND, "ID3D10EffectBlendVariable", so_get, so_desc); T(IV_DSS, "ID3D10EffectDepthStencilVariable", so_get, so_desc); T(IV_RAST, "ID3D10EffectRasterizerVariable", so_get, so_desc); T(IV_SAMP, "ID3D10EffectSamplerVariable", so_get, so_desc);
    static const ApiFn ft[] = { t_valid, t_desc, t_mem_i, t_mem_n, t_mem_s, t_mname, t_msem }, fq[] = { q_valid, q_desc, q_ann_i, q_ann_n, q_pass_i, q_pass_n, q_sbm }, fp[] = { p_valid, p_desc, p_vs, p_gs, p_ps, p_ann_i, p_ann_n, p_apply, p_sbm }, fe[] = { e_qi, e_add, e_rel, e_valid, e_false, e_dev, e_desc, e_cb_i, e_cb_n, e_var_i, e_var_n, e_var_s, e_tech_i, e_tech_n, e_opt, e_isopt };
    vt_ty = com_vtable("ID3D10EffectType", ft, COUNT(ft)); vt_tech = com_vtable("ID3D10EffectTechnique", fq, COUNT(fq)); vt_pass = com_vtable("ID3D10EffectPass", fp, COUNT(fp)); vt_fx = com_vtable("ID3D10Effect", fe, COUNT(fe));
    for (int i = 0; i < IV_N; i++) { no_var[i].vt = vt_iv[i]; no_var[i].iv = (u32)i; no_var[i].t = &no_ty; } no_ty.vt = vt_ty; no_tech.vt = vt_tech; no_pass.vt = vt_pass;
}
static u32 create(const void *data, size_t n, void *dev, void **out) {
    static pthread_once_t once = PTHREAD_ONCE_INIT; pthread_once(&once, tables); if (!out) return E_INVALIDARG; *out = NULL; if (!data || !dev) return E_INVALIDARG;
    const u8 *p = data; size_t z = n; if (n >= 32 && !memcmp(p, "DXBC", 4)) { Shd s = { .code = p, .len = n > ~0u ? ~0u : (u32)n }; u32 l; p = chunk(&s, "FX10", &l); if (!p) return E_FAIL; z = l; }
    Fx *e = calloc(1, sizeof *e); if (!e) return E_OUTOFMEMORY; e->vt = vt_fx; e->ref = 1; keep(&e->dev, dev); u32 r = fx_load(e, p, z); if (r) { log_api("effect: không nạp được, mã 0x%08x", r); fx_free(e); return r; } *out = e; return 0;
}
u64 D3D10CreateEffectFromMemory(Cpu *c); u64 D3D10CreateEffectFromMemory(Cpu *c) { if (P(void, 4)) return E_NOTIMPL; return create(P(void, 0), arg(c, 1), P(void, 3), P(void *, 5)); } // hiệu ứng dùng chung biến qua pool chưa làm
u64 D3D10CreateEffectPoolFromMemory(Cpu *c); u64 D3D10CreateEffectPoolFromMemory(Cpu *c) { if (P(void *, 4)) *P(void *, 4) = NULL; return E_NOTIMPL; }
u32 fx10_compile(const char *src, size_t len, const char *file, const void *defs, void *inc, u32 flags, const char *profile, void **out, size_t *size, char **msg);
void *d3dc_blob(void *p, size_t n); // nt_d3dc.c, nhận luôn vùng nhớ p
u64 D3D10CompileEffectFromMemory(Cpu *c); u64 D3D10CompileEffectFromMemory(Cpu *c) {
    void **o = P(void *, 7), **er = P(void *, 8); if (o) *o = NULL; if (er) *er = NULL; if (!P(void, 0)) return E_INVALIDARG;
    void *b; size_t z = 0; char *m; u32 r = fx10_compile(P(char, 0), arg(c, 1), P(char, 2), P(void, 3), P(void, 4), U32(5), "fx_4_0", &b, &z, &m); if (m) { log_api("effect: %s", m); if (er) *er = d3dc_blob(m, strlen(m) + 1); else free(m); }
    if (!r && o) *o = d3dc_blob(b, z); else free(b);
    return r;
}
// Cho d3dx10: nguồn .fx thì dịch trước, tệp .fxo thì nạp thẳng.
u32 fx10_make(const void *data, size_t n, const char *file, const void *defs, void *inc, const char *profile, u32 flags, void *dev, void *pool, void **out, void **errs);
u32 fx10_make(const void *data, size_t n, const char *file, const void *defs, void *inc, const char *profile, u32 flags, void *dev, void *pool, void **out, void **errs) {
    u32 tag = 0; if (out) *out = NULL;
    if (errs) *errs = NULL;
    if (!data || !out) return E_INVALIDARG;
    if (pool) return E_NOTIMPL;
    if (n >= 4) memcpy(&tag, data, 4);
    if (tag == 0x43425844 || (tag & 0xffff0000) == 0xfeff0000) return create(data, n, dev, out);
    void *b; size_t z = 0; char *m; u32 r = fx10_compile(data, n, file, defs, inc, flags, profile, &b, &z, &m);
    if (m) { log_api("effect: %s", m); if (errs) *errs = d3dc_blob(m, strlen(m) + 1); else free(m); }
    if (!r) r = create(b, z, dev, out);
    free(b); return r;
}
