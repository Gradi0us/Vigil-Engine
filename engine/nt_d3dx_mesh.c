// Lưới của D3DX 9: ID3DXMesh đủ các hàm, khối cơ bản, tối ưu, pháp tuyến, tiếp tuyến, và tệp X (chữ và nhị phân). nt_d3dx.c kê các hàm này vào bảng xuất.
#include "d3d.h"
#pragma GCC diagnostic ignored "-Wmisleading-indentation" // nhiều câu ngắn chung dòng
#include <ctype.h>
#include <math.h>
#include <strings.h>
#include <sys/stat.h>

#define COUNT(a) ((int)(sizeof(a) / sizeof *(a)))
#define F(n) static u64 n(Cpu *c)
#define X(n) u64 dxm_##n(Cpu *c); u64 dxm_##n(Cpu *c)
#define INVALIDCALL 0x8876086Cu
#define NOTAVAIL    0x8876086Au
#define INVALIDMESH 0x88760b54u // D3DXERR_INVALIDMESH
#define NOATTR      0x88760b56u // D3DXERR_CANNOTATTRSORT
#define BADDATA     0x88760b59u // D3DXERR_INVALIDDATA
#define CALL(o, slot, ...) com_call((void *)(o), slot, (int)(sizeof((u64[]){ __VA_ARGS__ }) / 8), (u64[]){ __VA_ARGS__ })
#define CALL0(o, slot) com_call((void *)(o), slot, 0, NULL)
const u8 *gui_resource(u64 inst, u32 type, u64 name, bool wide, u32 *size);
extern const size_t dx_buffer_at; void *dx_buffer(u32 n, u8 **at); // nt_d3dx.c: ID3DXBuffer toàn 0
static void *buffer(u32 n) { return dx_buffer(n, NULL); }
static u8 *buf_at(void *b) { return b ? *(u8 **)((u8 *)b + dx_buffer_at) : NULL; }
static void rel(void *o) { if (o) CALL0(o, 2); }
static void addref(void *o) { if (o) CALL0(o, 1); }
typedef struct { float x, y; } V2; typedef struct { float x, y, z; } V3; typedef struct { float x, y, z, w; } V4;
static float d3(V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
static V3 cross(V3 a, V3 b) { return (V3){ a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x }; }
static V3 sub(V3 a, V3 b) { return (V3){ a.x - b.x, a.y - b.y, a.z - b.z }; }
static V3 add(V3 a, V3 b) { return (V3){ a.x + b.x, a.y + b.y, a.z + b.z }; }
static V3 mul(V3 a, float k) { return (V3){ a.x * k, a.y * k, a.z * k }; }
static V3 norm(V3 a) { float l = sqrtf(d3(a, a)); return l > 0 ? mul(a, 1 / l) : (V3){ 0, 0, 0 }; }

// ---- khai báo đỉnh ----
typedef struct { u16 stream, off; u8 type, method, usage, index; } El;
enum { MAX_EL = 65 };
static const u8 esize[] = { 4, 8, 12, 16, 4, 4, 4, 8, 4, 4, 8, 4, 8, 4, 4, 4, 8, 0 };
static const El EL_END = { 0xff, 0, 17, 0, 0, 0 };
static int el_count(const El *e) { int n = 0; while (n < MAX_EL - 1 && e[n].stream != 0xff) n++; return n; }
static u32 el_stride(const El *e) { u32 m = 0; for (int i = 0, n = el_count(e); i < n; i++) if (!e[i].stream && e[i].type < 18 && e[i].off + esize[e[i].type] > (int)m) m = (u32)e[i].off + esize[e[i].type]; return m; }
static const El *el_find(const El *e, u8 usage, u8 index) { for (int i = 0, n = el_count(e); i < n; i++) if (e[i].usage == usage && e[i].index == index && !e[i].stream) return &e[i]; return NULL; }
static u32 el_from_fvf(u32 f, El *o) {
    int n = 0; u16 at = 0; static const u8 tt[4] = { 1, 2, 3, 0 };
    #define PUT(t, u, i) do { o[n++] = (El){ 0, at, (t), 0, (u), (u8)(i) }; at = (u16)(at + esize[t]); } while (0)
    if ((f & 0x400e) == 4) PUT(3, 9, 0); else if ((f & 0x400e) == 0x4002) PUT(3, 0, 0); else if (f & 0xe) PUT(2, 0, 0);
    u32 bw = (f >> 1 & 7) >= 3 ? (f >> 1 & 7) - 2 : 0; if (bw) { bool ub = f & 0x1000, cl = f & 0x8000; u32 w = ub || cl ? bw - 1 : bw; if (w) PUT((u8)(w - 1), 1, 0); if (ub) PUT(5, 2, 0); else if (cl) PUT(4, 2, 0); }
    if (f & 16) PUT(2, 3, 0); if (f & 32) PUT(0, 4, 0); if (f & 64) PUT(4, 10, 0); if (f & 128) PUT(4, 10, 1);
    for (u32 i = 0; i < (f >> 8 & 15) && i < 8; i++) PUT(tt[f >> (16 + 2 * i) & 3], 5, i);
    o[n] = EL_END;
    return at;
}
static u32 fvf_of(const El *e) { // 0 nếu không viết được bằng FVF
    u32 f = 0, tex = 0; for (int i = 0, n = el_count(e); i < n; i++) { const El *x = &e[i]; if (x->usage == 0 && x->type == 2) f |= 2; else if (x->usage == 9 && x->type == 3) f |= 4; else if (x->usage == 3 && !x->index && x->type == 2) f |= 16; else if (x->usage == 4 && !x->type) f |= 32; else if (x->usage == 10 && x->type == 4 && x->index < 2) f |= x->index ? 128 : 64;
        else if (x->usage == 5 && x->type < 4 && x->index == tex) { static const u8 ft[4] = { 3, 0, 1, 2 }; f |= (u32)ft[x->type] << (16 + 2 * tex); tex++; } else return 0; }
    f |= tex << 8; El t[MAX_EL]; el_from_fvf(f, t); return !memcmp(t, e, (size_t)(el_count(e) + 1) * sizeof(El)) ? f : 0;
}
static u16 half(float v) { union { float f; u32 u; } a = { .f = v }; u32 s = a.u >> 16 & 0x8000; i32 e = (i32)(a.u >> 23 & 255) - 112; u32 m = a.u & 0x7fffff; if (e >= 31) return (u16)(s | 0x7c00 | (e == 143 && m ? 0x200 : 0)); if (e <= 0) { if (e < -10) return (u16)s; m |= 0x800000; return (u16)(s | ((m >> (14 - e)) + (m >> (13 - e) & 1))); } return (u16)(s + ((u32)e << 10 | m >> 13) + (m >> 12 & 1)); }
static float unhalf(u16 h) { u32 e = h >> 10 & 31, m = h & 1023; float v = !e ? ldexpf((float)m, -24) : e == 31 ? (m ? NAN : INFINITY) : ldexpf((float)(m | 1024), (int)e - 25); return h & 0x8000 ? -v : v; }
static V4 el_get(const El *e, const u8 *vert) {
    const u8 *p = vert + e->off; float f[4] = { 0, 0, 0, 1 }; i16 s[4]; u16 u[4];
    switch (e->type) {
    case 0: case 1: case 2: case 3: memcpy(f, p, esize[e->type]); break;
    case 4: f[0] = p[2] / 255.f; f[1] = p[1] / 255.f; f[2] = p[0] / 255.f; f[3] = p[3] / 255.f; break;
    case 5: for (int i = 0; i < 4; i++) f[i] = p[i]; break;
    case 8: for (int i = 0; i < 4; i++) f[i] = p[i] / 255.f; break;
    case 6: case 7: case 9: case 10: { int n = e->type == 6 || e->type == 9 ? 2 : 4; memcpy(s, p, (size_t)n * 2); for (int i = 0; i < n; i++) f[i] = e->type > 7 ? s[i] / 32767.f : s[i]; break; }
    case 11: case 12: { int n = e->type == 11 ? 2 : 4; memcpy(u, p, (size_t)n * 2); for (int i = 0; i < n; i++) f[i] = u[i] / 65535.f; break; }
    case 15: case 16: { int n = e->type == 15 ? 2 : 4; memcpy(u, p, (size_t)n * 2); for (int i = 0; i < n; i++) f[i] = unhalf(u[i]); break; }
    case 13: case 14: { u32 v; memcpy(&v, p, 4); for (int i = 0; i < 3; i++) { u32 q = v >> (10 * i) & 1023; f[i] = e->type == 13 ? (float)q : (float)((i32)(q << 22) >> 22) / 511.f; } break; }
    }
    return (V4){ f[0], f[1], f[2], f[3] };
}
static void el_put(const El *e, u8 *vert, V4 v) {
    u8 *p = vert + e->off; float f[4] = { v.x, v.y, v.z, v.w }; i16 s[4]; u16 u[4];
    #define SAT(x, a, b) ((x) < (a) ? (a) : (x) > (b) ? (b) : (x))
    switch (e->type) {
    case 0: case 1: case 2: case 3: memcpy(p, f, esize[e->type]); break;
    case 4: { static const u8 at[4] = { 2, 1, 0, 3 }; for (int i = 0; i < 4; i++) p[at[i]] = (u8)(SAT(f[i], 0, 1) * 255 + 0.5f); break; }
    case 5: for (int i = 0; i < 4; i++) p[i] = (u8)(SAT(f[i], 0, 255) + 0.5f); break;
    case 8: for (int i = 0; i < 4; i++) p[i] = (u8)(SAT(f[i], 0, 1) * 255 + 0.5f); break;
    case 6: case 7: case 9: case 10: { int n = e->type == 6 || e->type == 9 ? 2 : 4; for (int i = 0; i < n; i++) s[i] = (i16)lrintf(e->type > 7 ? SAT(f[i], -1, 1) * 32767 : SAT(f[i], -32768, 32767)); memcpy(p, s, (size_t)n * 2); break; }
    case 11: case 12: { int n = e->type == 11 ? 2 : 4; for (int i = 0; i < n; i++) u[i] = (u16)lrintf(SAT(f[i], 0, 1) * 65535); memcpy(p, u, (size_t)n * 2); break; }
    case 15: case 16: { int n = e->type == 15 ? 2 : 4; for (int i = 0; i < n; i++) u[i] = half(f[i]); memcpy(p, u, (size_t)n * 2); break; }
    case 13: case 14: { u32 q = 0; for (int i = 0; i < 3; i++) q |= ((u32)(i32)lrintf(e->type == 13 ? SAT(f[i], 0, 1023) : SAT(f[i], -1, 1) * 511) & 1023) << (10 * i); memcpy(p, &q, 4); break; }
    }
}

// ---- ID3DXMesh ----
typedef struct { u32 id, face, faces, vert, verts; } ARange;
typedef struct { u64 vt; _Atomic int ref; void *dev, *vb, *ib, *decl; u32 nf, nv, fvf, opt, stride, *attr, nt, locks; ARange *tab; El el[MAX_EL]; } Mesh;
enum { M_32 = 1, COMPACT = 0x1000000, ATTRSORT = 0x2000000, VCACHE = 0x4000000, STRIPS = 0x8000000, KEEPVERTS = 0x10000000 };
static void *lock(void *b, u32 fl) { void *p = NULL; return CALL(b, 11, 0, 0, (u64)&p, fl) ? NULL : p; }
static void unlock(void *b) { CALL0(b, 12); }
static u32 ix_get(const Mesh *m, const void *p, u32 i) { return m->opt & M_32 ? ((const u32 *)p)[i] : ((const u16 *)p)[i]; }
static void ix_put(const Mesh *m, void *p, u32 i, u32 v) { if (m->opt & M_32) ((u32 *)p)[i] = v; else ((u16 *)p)[i] = (u16)v; }
static u32 *ix_all(Mesh *m) { u32 *r = malloc(((size_t)m->nf * 3 + 1) * 4); const void *p = r ? lock(m->ib, 16) : NULL; if (!p) { free(r); return NULL; } for (u32 i = 0; i < m->nf * 3; i++) { u32 v = ix_get(m, p, i); r[i] = v < m->nv ? v : 0; } unlock(m->ib); return r; }
static bool ix_set(Mesh *m, const u32 *v) { void *p = lock(m->ib, 0); if (!p) return false; for (u32 i = 0; i < m->nf * 3; i++) ix_put(m, p, i, v[i]); unlock(m->ib); return true; }
static V3 *positions(Mesh *m) { const El *e = el_find(m->el, 0, 0); if (!e) e = el_find(m->el, 9, 0); V3 *r = e ? malloc(((size_t)m->nv + 1) * 12) : NULL; const u8 *p = r ? lock(m->vb, 16) : NULL; if (!p) { free(r); return NULL; } for (u32 i = 0; i < m->nv; i++) { V4 v = el_get(e, p + (size_t)i * m->stride); r[i] = (V3){ v.x, v.y, v.z }; } unlock(m->vb); return r; }
static Mesh *mesh_new(void *dev, u32 nf, u32 nv, u32 opt, const El *el, u32 *hr);
F(me_qi) { void **o = P(void *, 2); if (!o) return E_INVALIDARG; P(Mesh, 0)->ref++; *o = P(void, 0); return 0; }
F(me_add) { return (u32)++P(Mesh, 0)->ref; }
F(me_rel) { Mesh *m = P(Mesh, 0); int k = --m->ref; if (!k) { rel(m->vb); rel(m->ib); rel(m->decl); rel(m->dev); free(m->attr); free(m->tab); free(m); } return (u32)k; }
F(me_draw) {
    Mesh *m = P(Mesh, 0); u32 id = U32(1), r = 0;
    if (m->fvf) CALL(m->dev, 89, m->fvf); else CALL(m->dev, 87, (u64)m->decl);
    CALL(m->dev, 100, 0, (u64)m->vb, 0, m->stride); CALL(m->dev, 104, (u64)m->ib);
    if (m->nt) { for (u32 i = 0; i < m->nt; i++) if (m->tab[i].id == id && m->tab[i].faces) r = CALL(m->dev, 82, 4, 0, m->tab[i].vert, m->tab[i].verts, m->tab[i].face * 3, m->tab[i].faces); return r; }
    for (u32 i = 0; i < m->nf;) { if (m->attr[i] != id) { i++; continue; } u32 j = i; while (j < m->nf && m->attr[j] == id) j++; r = CALL(m->dev, 82, 4, 0, 0, m->nv, i * 3, j - i); i = j; }
    return r;
}
F(me_nf) { return P(Mesh, 0)->nf; } F(me_nv) { return P(Mesh, 0)->nv; } F(me_fvf) { return P(Mesh, 0)->fvf; } F(me_stride) { return P(Mesh, 0)->stride; } F(me_opt) { return P(Mesh, 0)->opt; }
F(me_dev) { if (!arg(c, 1)) return INVALIDCALL; addref(P(Mesh, 0)->dev); *P(void *, 1) = P(Mesh, 0)->dev; return 0; }
F(me_vb) { if (!arg(c, 1)) return INVALIDCALL; addref(P(Mesh, 0)->vb); *P(void *, 1) = P(Mesh, 0)->vb; return 0; }
F(me_ib) { if (!arg(c, 1)) return INVALIDCALL; addref(P(Mesh, 0)->ib); *P(void *, 1) = P(Mesh, 0)->ib; return 0; }
F(me_lvb) { return CALL(P(Mesh, 0)->vb, 11, 0, 0, arg(c, 2), U32(1)); } F(me_uvb) { return CALL0(P(Mesh, 0)->vb, 12); } F(me_lib) { return CALL(P(Mesh, 0)->ib, 11, 0, 0, arg(c, 2), U32(1)); } F(me_uib) { return CALL0(P(Mesh, 0)->ib, 12); }
F(me_decl) { Mesh *m = P(Mesh, 0); if (!P(void, 1)) return INVALIDCALL; memcpy(P(void, 1), m->el, (size_t)(el_count(m->el) + 1) * sizeof(El)); return 0; }
F(me_at) { Mesh *m = P(Mesh, 0); if (P(void, 1)) memcpy(P(void, 1), m->tab, (size_t)m->nt * sizeof(ARange)); if (P(u32, 2)) *P(u32, 2) = m->nt; return 0; }
F(me_lat) { Mesh *m = P(Mesh, 0); if (!P(void, 2)) return INVALIDCALL; m->locks++; if (!(U32(1) & 16)) { free(m->tab); m->tab = NULL; m->nt = 0; } *P(void *, 2) = m->attr; return 0; }
F(me_uat) { Mesh *m = P(Mesh, 0); if (!m->locks) return INVALIDCALL; m->locks--; return 0; }
F(me_sat) { Mesh *m = P(Mesh, 0); u32 n = U32(2); ARange *t = n && n < 1u << 20 ? malloc(n * sizeof(ARange)) : NULL; if (n && !t) return E_OUTOFMEMORY; if (n) memcpy(t, P(void, 1), n * sizeof(ARange)); free(m->tab); m->tab = t; m->nt = n; return 0; }
F(me_sem) { Mesh *m = P(Mesh, 0); const El *e = P(El, 1); if (!e) return INVALIDCALL; int n = el_count(e); if (el_stride(e) != m->stride) return INVALIDCALL; void *d = NULL; u32 r = CALL(m->dev, 86, (u64)e, (u64)&d); if (r) return r; rel(m->decl); m->decl = d; memcpy(m->el, e, (size_t)(n + 1) * sizeof(El)); m->fvf = fvf_of(m->el); return 0; }
static u32 clone(Mesh *m, void *dev, u32 opt, const El *el, Mesh **out) {
    u32 r; Mesh *d = mesh_new(dev, m->nf, m->nv, opt, el, &r); if (!d) return r;
    const u8 *s = lock(m->vb, 16); u8 *t = s ? lock(d->vb, 0) : NULL; u32 *ix = ix_all(m);
    if (!t || !ix) { if (s) unlock(m->vb); if (t) unlock(d->vb); free(ix); CALL0(d, 2); return E_FAIL; }
    for (int k = 0, n = el_count(d->el); k < n; k++) { const El *a = &d->el[k], *b = el_find(m->el, a->usage, a->index); for (u32 i = 0; i < m->nv; i++) { u8 *q = t + (size_t)i * d->stride; if (!b) memset(q + a->off, 0, esize[a->type]); else if (a->type == b->type) memcpy(q + a->off, s + (size_t)i * m->stride + b->off, esize[a->type]); else el_put(a, q, el_get(b, s + (size_t)i * m->stride)); } }
    unlock(d->vb); unlock(m->vb); ix_set(d, ix); free(ix); memcpy(d->attr, m->attr, (size_t)m->nf * 4);
    if (m->nt && (d->tab = malloc(m->nt * sizeof(ARange)))) { memcpy(d->tab, m->tab, m->nt * sizeof(ARange)); d->nt = m->nt; }
    *out = d; return 0;
}
F(me_clone) { Mesh *m = P(Mesh, 0); if (!P(void, 4) || !P(void, 2)) return INVALIDCALL; *P(void *, 4) = NULL; return clone(m, P(void, 3) ? P(void, 3) : m->dev, U32(1), P(El, 2), P(Mesh *, 4)); }
F(me_clonef) { Mesh *m = P(Mesh, 0); El e[MAX_EL]; if (!P(void, 4)) return INVALIDCALL; *P(void *, 4) = NULL; el_from_fvf(U32(2), e); return clone(m, P(void, 3) ? P(void, 3) : m->dev, U32(1), e, P(Mesh *, 4)); }

// Đỉnh trùng chỗ (trong khoảng eps) có chung một đại diện: xếp theo x rồi so trong cửa sổ
static __thread const V3 *by; static int by_x(const void *a, const void *b) { u32 i = *(const u32 *)a, j = *(const u32 *)b; return by[i].x < by[j].x ? -1 : by[i].x > by[j].x ? 1 : i < j ? -1 : 1; }
static u32 *weld(const V3 *v, u32 n, float eps) {
    u32 *o = malloc(((size_t)n + 1) * 4), *r = malloc(((size_t)n + 1) * 4); if (!o || !r) { free(o); free(r); return NULL; }
    for (u32 i = 0; i < n; i++) o[i] = r[i] = i;
    by = v; qsort(o, n, 4, by_x);
    for (u32 a = 0; a < n; a++) for (u32 b = a + 1; b < n && v[o[b]].x - v[o[a]].x <= eps; b++) { u32 i = o[a], j = o[b]; if (r[j] != j || fabsf(v[i].y - v[j].y) > eps || fabsf(v[i].z - v[j].z) > eps) continue; u32 k = r[i]; if (j < k) { r[k] = j; r[i] = j; } else r[j] = k; }
    for (u32 i = 0; i < n; i++) { u32 k = i; while (r[k] != k) k = r[k]; r[i] = k; }
    free(o); return r;
}
static bool adj_make(const u32 *ix, const u32 *rep, u32 nf, u32 *adj) { // cạnh (a, b) của mặt này ghép với cạnh (b, a) của mặt khác
    u32 cap = 16; while (cap < nf * 6) cap *= 2; typedef struct { u32 a, b, e; } H; H *h = malloc((size_t)cap * sizeof(H)); if (!h) return false; memset(h, 0xff, (size_t)cap * sizeof(H));
    memset(adj, 0xff, (size_t)nf * 12);
    for (u32 e = 0; e < nf * 3; e++) {
        u32 a = rep[ix[e]], b = rep[ix[e / 3 * 3 + (e + 1) % 3]]; if (a == b) continue;
        u32 k = (b * 2654435761u ^ a * 40503u) & (cap - 1); bool hit = false; // tìm cạnh ngược còn trống
        for (; h[k].e != ~0u; k = (k + 1) & (cap - 1)) if (h[k].a == b && h[k].b == a && adj[h[k].e] == ~0u && h[k].e / 3 != e / 3) { adj[h[k].e] = e / 3; adj[e] = h[k].e / 3; hit = true; break; }
        if (hit) continue;
        k = (a * 2654435761u ^ b * 40503u) & (cap - 1); while (h[k].e != ~0u) k = (k + 1) & (cap - 1); h[k] = (H){ a, b, e };
    }
    free(h); return true;
}
static bool adj_eps(Mesh *m, float eps, u32 *out) { V3 *v = positions(m); u32 *ix = ix_all(m), *r = v ? weld(v, m->nv, eps > 0 ? eps : 0) : NULL; bool ok = ix && r && adj_make(ix, r, m->nf, out); free(v); free(ix); free(r); return ok; }
static bool adj_of(Mesh *m, u32 *out) { return out && adj_eps(m, 0, out); }
F(me_genadj) { return P(u32, 2) ? adj_eps(P(Mesh, 0), argf(c, 1), P(u32, 2)) ? 0 : E_FAIL : INVALIDCALL; }
F(me_pr2adj) { Mesh *m = P(Mesh, 0); if (!P(u32, 2)) return INVALIDCALL; u32 *ix = ix_all(m), *id = NULL; const u32 *r = P(u32, 1); if (!r && (r = id = malloc(((size_t)m->nv + 1) * 4))) for (u32 i = 0; i < m->nv; i++) id[i] = i; bool ok = ix && r; for (u32 i = 0; ok && i < m->nv; i++) if (r[i] >= m->nv) ok = false; if (ok) ok = adj_make(ix, r, m->nf, P(u32, 2)); free(ix); free(id); return ok ? 0 : INVALIDCALL; }
static bool adj_ok(const u32 *a, u32 nf) { for (u32 i = 0; i < nf * 3; i++) if (a[i] != ~0u && a[i] >= nf) return false; return true; }
F(me_adj2pr) { // hai mặt kề nhau thì hai đỉnh ở cạnh chung là một điểm
    Mesh *m = P(Mesh, 0); const u32 *a = P(u32, 1); u32 *r = P(u32, 2); if (!a || !r) return INVALIDCALL; u32 *ix = ix_all(m); if (!ix) return E_FAIL; if (!adj_ok(a, m->nf)) { free(ix); return INVALIDCALL; }
    for (u32 i = 0; i < m->nv; i++) r[i] = i;
    for (int again = 1; again;) { again = 0; for (u32 e = 0; e < m->nf * 3; e++) { u32 g = a[e]; if (g == ~0u) continue; for (u32 k = 0; k < 3; k++) if (a[g * 3 + k] == e / 3) { u32 p[2] = { ix[e], ix[e / 3 * 3 + (e + 1) % 3] }, q[2] = { ix[g * 3 + (k + 1) % 3], ix[g * 3 + k] }; for (int z = 0; z < 2; z++) if (r[p[z]] != r[q[z]]) { u32 lo = r[p[z]] < r[q[z]] ? r[p[z]] : r[q[z]]; r[p[z]] = r[q[z]] = lo; again = 1; } break; } } }
    free(ix); return 0;
}
// Thứ tự mặt hợp với bộ nhớ đệm đỉnh: đi quanh từng đỉnh (Sander, Nehab, Barczak 2007), đệm 16 đỉnh
static void tipsify(const u32 *ix, const u32 *face, u32 n, u32 nv, u32 *out) {
    u32 *live = calloc((size_t)nv + 1, 4), *at = calloc((size_t)nv + 2, 4), *list = malloc(((size_t)n * 3 + 1) * 4), *time = calloc((size_t)nv + 1, 4), *stack = malloc(((size_t)n * 3 + 1) * 4); u8 *done = calloc(1, (size_t)n + 1); u32 k = 0, sp = 0, now = 17, cur = 0;
    if (!live || !at || !list || !time || !stack || !done) { memcpy(out, face, (size_t)n * 4); goto end; }
    for (u32 i = 0; i < n; i++) for (int j = 0; j < 3; j++) live[ix[face[i] * 3 + (u32)j]]++;
    for (u32 i = 0; i < nv; i++) at[i + 1] = at[i] + live[i];
    { u32 *w = malloc(((size_t)nv + 1) * 4); if (!w) { memcpy(out, face, (size_t)n * 4); goto end; } memcpy(w, at, (size_t)nv * 4); for (u32 i = 0; i < n; i++) for (u32 j = 0; j < 3; j++) list[w[ix[face[i] * 3 + j]]++] = i; free(w); }
    for (i64 f = n ? (i64)ix[face[0] * 3] : -1; f >= 0;) {
        u32 from = sp;
        for (u32 q = at[f]; q < at[f + 1]; q++) { u32 t = list[q]; if (done[t]) continue; done[t] = 1; out[k++] = face[t]; for (u32 j = 0; j < 3; j++) { u32 v = ix[face[t] * 3 + j]; stack[sp++] = v; live[v]--; if (now - time[v] > 16) time[v] = now++; } }
        i64 best = -1; i64 pr = -1; for (u32 q = from; q < sp; q++) { u32 v = stack[q]; if (!live[v]) continue; i64 p = 0; if (now - time[v] + 2 * live[v] <= 16) p = now - time[v]; if (p > pr) { pr = p; best = v; } }
        while (best < 0 && sp) { u32 v = stack[--sp]; if (live[v]) best = v; }
        if (best < 0) { while (cur < n && done[cur]) cur++; if (cur < n) best = ix[face[cur] * 3]; }
        f = best;
        if (sp + 3 * (f >= 0 ? at[f + 1] - at[f] : 0) > n * 3) sp = 0; // danh sách chỉ là gợi ý, bỏ đi vẫn đúng
    }
end:
    free(live); free(at); free(list); free(time); free(stack); free(done);
}
static __thread const u32 *by_at; static int by_attr(const void *a, const void *b) { u32 i = *(const u32 *)a, j = *(const u32 *)b; return by_at[i] < by_at[j] ? -1 : by_at[i] > by_at[j] ? 1 : i < j ? -1 : 1; }
static u32 optimize(Mesh *m, u32 fl, const u32 *ain, u32 *aout, u32 *fmap, void **vmap) {
    if (fl & ATTRSORT && m->locks) return INVALIDCALL;
    u32 *ix = ix_all(m), *ord = malloc(((size_t)m->nf + 1) * 4), *inv = malloc(((size_t)m->nf + 1) * 4), *nix = malloc(((size_t)m->nf * 3 + 1) * 4), *vm = malloc(((size_t)m->nv + 1) * 4), *old = malloc(((size_t)m->nv + 1) * 4), *na = malloc(((size_t)m->nf + 1) * 4); u32 hr = E_OUTOFMEMORY;
    if (!ix || !ord || !inv || !nix || !vm || !old || !na) goto end;
    for (u32 i = 0; i < m->nf; i++) ord[i] = i;
    bool sort = fl & (ATTRSORT | VCACHE | STRIPS);
    if (sort) { by_at = m->attr; qsort(ord, m->nf, 4, by_attr); }
    if (fl & (VCACHE | STRIPS)) for (u32 i = 0, j; i < m->nf; i = j) { for (j = i; j < m->nf && m->attr[ord[j]] == m->attr[ord[i]]; j++) ; u32 *t = malloc((size_t)(j - i) * 4); if (!t) goto end; tipsify(ix, ord + i, j - i, m->nv, t); memcpy(ord + i, t, (size_t)(j - i) * 4); free(t); }
    for (u32 i = 0; i < m->nf; i++) { inv[ord[i]] = i; na[i] = m->attr[ord[i]]; for (u32 j = 0; j < 3; j++) nix[i * 3 + j] = ix[ord[i] * 3 + j]; }
    u32 used = 0; memset(vm, 0xff, (size_t)m->nv * 4);
    if (!(fl & KEEPVERTS)) { for (u32 i = 0; i < m->nf * 3; i++) if (vm[nix[i]] == ~0u) { old[used] = nix[i]; vm[nix[i]] = used++; } } else { for (u32 i = 0; i < m->nv; i++) { old[i] = vm[i] = i; } used = m->nv; }
    u32 keep = used; if (!(fl & (COMPACT | ATTRSORT | VCACHE | STRIPS))) for (u32 i = 0; i < m->nv; i++) if (vm[i] == ~0u) { old[keep] = i; vm[i] = keep++; }
    if (!(fl & KEEPVERTS)) { // xếp lại đỉnh. Lưới bớt đỉnh thì phần đuôi của bộ đệm bỏ không
        u8 *p = lock(m->vb, 0), *t = p ? malloc((size_t)m->nv * m->stride + 1) : NULL; if (!t) { if (p) unlock(m->vb); goto end; } memcpy(t, p, (size_t)m->nv * m->stride);
        for (u32 i = 0; i < keep; i++) memcpy(p + (size_t)i * m->stride, t + (size_t)old[i] * m->stride, m->stride);
        free(t); unlock(m->vb); for (u32 i = 0; i < m->nf * 3; i++) nix[i] = vm[nix[i]]; m->nv = keep;
    }
    if (vmap) { void *b = buffer(keep * 4); if (b) memcpy(buf_at(b), old, (size_t)keep * 4); *vmap = b; }
    ix_set(m, nix); memcpy(m->attr, na, (size_t)m->nf * 4);
    if (fmap) memcpy(fmap, ord, (size_t)m->nf * 4);
    if (aout && ain && adj_ok(ain, m->nf)) { u32 *t = malloc((size_t)m->nf * 12 + 4); if (!t) goto end; for (u32 i = 0; i < m->nf; i++) for (u32 j = 0; j < 3; j++) { u32 a = ain[ord[i] * 3 + j]; t[i * 3 + j] = a == ~0u ? a : inv[a]; } memcpy(aout, t, (size_t)m->nf * 12); free(t); }
    free(m->tab); m->tab = NULL; m->nt = 0;
    if (sort) { u32 n = 0; for (u32 i = 0; i < m->nf; i++) n += !i || na[i] != na[i - 1]; ARange *t = calloc(n + 1u, sizeof(ARange)); if (!t) goto end; n = 0;
        for (u32 i = 0, j; i < m->nf; i = j) { u32 lo = ~0u, hi = 0; for (j = i; j < m->nf && na[j] == na[i]; j++) for (u32 k = 0; k < 3; k++) { u32 v = nix[j * 3 + k]; if (v < lo) lo = v; if (v > hi) hi = v; } t[n++] = (ARange){ na[i], i, j - i, lo, hi - lo + 1 }; }
        m->tab = t; m->nt = n; }
    hr = 0;
end:
    free(ix); free(ord); free(inv); free(nix); free(vm); free(old); free(na); return hr;
}
F(me_optin) { return optimize(P(Mesh, 0), U32(1), P(u32, 2), P(u32, 3), P(u32, 4), P(void *, 5)); }
F(me_optim) { Mesh *m = P(Mesh, 0), *d; if (!P(void, 6)) return INVALIDCALL; *P(void *, 6) = NULL; u32 r = clone(m, m->dev, U32(1) & 0xffff, m->el, &d); if (r) return r; r = optimize(d, U32(1), P(u32, 2), P(u32, 3), P(u32, 4), P(void *, 5)); if (r) { CALL0(d, 2); return r; } *P(void *, 6) = d; return 0; }
static Mesh *mesh_new(void *dev, u32 nf, u32 nv, u32 opt, const El *el, u32 *hr) {
    *hr = INVALIDCALL; u32 st = el_stride(el);
    if (!dev || !nf || !nv || !st || nf > 1u << 24 || nv > 1u << 24 || (nv > 65535 && !(opt & M_32))) return NULL;
    Mesh *m = calloc(1, sizeof *m); if (!m) { *hr = E_OUTOFMEMORY; return NULL; }
    static const ApiFn f[] = { me_qi, me_add, me_rel, me_draw, me_nf, me_nv, me_fvf, me_decl, me_stride, me_opt, me_dev, me_clonef, me_clone, me_vb, me_ib, me_lvb, me_uvb, me_lib, me_uib, me_at, me_pr2adj, me_adj2pr, me_genadj, me_sem, me_lat, me_uat, me_optim, me_optin, me_sat };
    m->vt = com_vtable("ID3DXMesh", f, COUNT(f)); m->ref = 1; m->dev = dev; addref(dev); m->nf = nf; m->nv = nv; m->opt = opt & 0x7fff; m->stride = st; memcpy(m->el, el, (size_t)(el_count(el) + 1) * sizeof(El)); m->fvf = fvf_of(m->el); m->attr = calloc(nf, 4);
    static const struct { u32 bit, use; } um[] = { { 2, 0x10 }, { 4, 0x20 }, { 0x4000, 0x40 }, { 0x2000, 0x80 } }; u32 uv = 0, ui = 0, pv = opt & 0x20 ? 1 : opt & 0x10 ? 2 : 0, pi = opt & 0x200 ? 1 : opt & 0x100 ? 2 : 0; // cờ POINTS, RTPATCHES, NPATCHES, SOFTWAREPROCESSING của cả hai
    (void)um; if (opt & 0x40) uv |= 8; if (opt & 0x80) uv |= 0x200; if (opt & 0x400) ui |= 8; if (opt & 0x800) ui |= 0x200;
    if (opt & 0x40) pv = pv == 1 ? 0 : pv; if (opt & 0x80 && pv == 1) pv = 0; if (opt & 0x800 && pi == 1) pi = 0;
    u32 r = CALL(dev, 26, st * nv, uv, m->fvf, pv, (u64)&m->vb, 0); if (!r) r = CALL(dev, 27, nf * (opt & M_32 ? 12 : 6), ui, opt & M_32 ? 102 : 101, pi, (u64)&m->ib, 0); if (!r) r = CALL(dev, 86, (u64)m->el, (u64)&m->decl);
    *hr = r; if (r || !m->attr) { rel(m->vb); rel(m->ib); rel(m->decl); rel(dev); free(m->attr); free(m); return NULL; }
    return m;
}
X(create) { u32 r; if (!P(void, 5) || !P(void, 3)) return INVALIDCALL; *P(void *, 5) = mesh_new(P(void, 4), U32(0), U32(1), U32(2), P(El, 3), &r); return r; }
X(create_fvf) { u32 r; El e[MAX_EL]; if (!P(void, 5)) return INVALIDCALL; el_from_fvf(U32(3), e); *P(void *, 5) = mesh_new(P(void, 4), U32(0), U32(1), U32(2), e, &r); return r; }
X(fvf_from) { if (!P(void, 0) || !P(u32, 1)) return INVALIDCALL; u32 f = fvf_of(P(El, 0)); *P(u32, 1) = f; return f ? 0 : INVALIDCALL; }

// ---- khối cơ bản ----
typedef struct { V3 p, n; } PN;
typedef struct { PN *v; u16 *ix; u32 nv, ni; } Shape;
static bool shape_new(Shape *s, u32 nv, u32 nf) { s->nv = s->ni = 0; s->v = nv <= 65535 ? calloc(nv, sizeof(PN)) : NULL; s->ix = calloc(nf, 6); if (s->v && s->ix) return true; free(s->v); free(s->ix); return false; }
static void tri(Shape *s, u32 a, u32 b, u32 c) { s->ix[s->ni++] = (u16)a; s->ix[s->ni++] = (u16)b; s->ix[s->ni++] = (u16)c; }
static u64 shape_done(Shape *s, void *dev, void **out, void **adj) {
    u32 r; El e[MAX_EL]; Mesh *m = NULL; if (out) { el_from_fvf(0x12, e); m = mesh_new(dev, s->ni / 3, s->nv, 0x220, e, &r); *out = m; } else r = INVALIDCALL;
    if (adj) *adj = NULL;
    if (m) { void *p = lock(m->vb, 0); if (p) { memcpy(p, s->v, s->nv * sizeof(PN)); unlock(m->vb); } p = lock(m->ib, 0); if (p) { memcpy(p, s->ix, s->ni * 2); unlock(m->ib); }
        if (adj && (*adj = buffer(m->nf * 12))) adj_of(m, (u32 *)(void *)buf_at(*adj)); }
    free(s->v); free(s->ix); return r;
}
X(cylinder) { // trục z, hai nắp có đỉnh riêng vì pháp tuyến khác
    float r1 = argf(c, 1), r2 = argf(c, 2), len = argf(c, 3); u32 sl = U32(4), st = U32(5); Shape s; if (r1 < 0 || r2 < 0 || len < 0 || sl < 2 || st < 1 || (u64)sl * (st + 4) > 65000) return INVALIDCALL;
    if (!shape_new(&s, 2 + sl * (st + 3), 2 * sl * (st + 1))) return E_OUTOFMEMORY;
    float slope = len > 0 ? (r1 - r2) / len : 0; s.v[s.nv++] = (PN){ { 0, 0, -len / 2 }, { 0, 0, -1 } };
    #define RING(rad, z, nx) for (u32 j = 0; j < sl; j++) { float a = 2 * (float)M_PI * (float)j / (float)sl; V3 d = { cosf(a), sinf(a), 0 }; s.v[s.nv++] = (PN){ { d.x * (rad), d.y * (rad), (z) }, nx }; }
    RING(r1, -len / 2, ((V3){ 0, 0, -1 }))
    for (u32 i = 0; i <= st; i++) { float t = (float)i / (float)st; RING(r1 + (r2 - r1) * t, len * (t - 0.5f), norm((V3){ d.x, d.y, slope })) }
    RING(r2, len / 2, ((V3){ 0, 0, 1 })) s.v[s.nv++] = (PN){ { 0, 0, len / 2 }, { 0, 0, 1 } };
    for (u32 j = 0; j < sl; j++) tri(&s, 0, 1 + (j + 1) % sl, 1 + j);
    for (u32 i = 0; i < st; i++) for (u32 j = 0; j < sl; j++) { u32 b = 1 + sl + i * sl, k = (j + 1) % sl; tri(&s, b + j, b + k, b + sl + j); tri(&s, b + k, b + sl + k, b + sl + j); }
    u32 b = 1 + sl + (st + 1) * sl; for (u32 j = 0; j < sl; j++) tri(&s, b + j, b + (j + 1) % sl, s.nv - 1);
    return shape_done(&s, P(void, 0), P(void *, 6), P(void *, 7));
}
X(torus) {
    float ri = argf(c, 1), ro = argf(c, 2); u32 sd = U32(3), rg = U32(4); Shape s; if (ri < 0 || ro < 0 || sd < 3 || rg < 3 || (u64)sd * rg > 65000) return INVALIDCALL; if (!shape_new(&s, sd * rg, 2 * sd * rg)) return E_OUTOFMEMORY;
    for (u32 i = 0; i < rg; i++) for (u32 j = 0; j < sd; j++) { float a = 2 * (float)M_PI * (float)i / (float)rg, b = 2 * (float)M_PI * (float)j / (float)sd, k = ro + ri * cosf(b); V3 n = { cosf(a) * cosf(b), sinf(a) * cosf(b), sinf(b) }; s.v[s.nv++] = (PN){ { cosf(a) * k, sinf(a) * k, ri * sinf(b) }, n }; }
    for (u32 i = 0; i < rg; i++) for (u32 j = 0; j < sd; j++) { u32 i1 = (i + 1) % rg, j1 = (j + 1) % sd; tri(&s, i * sd + j, i * sd + j1, i1 * sd + j); tri(&s, i * sd + j1, i1 * sd + j1, i1 * sd + j); }
    return shape_done(&s, P(void, 0), P(void *, 5), P(void *, 6));
}
X(polygon) {
    float len = argf(c, 1); u32 sd = U32(2); Shape s; if (len < 0 || sd < 3 || sd > 60000) return INVALIDCALL; if (!shape_new(&s, sd + 1, sd)) return E_OUTOFMEMORY; float r = len / 2 / sinf((float)M_PI / (float)sd);
    s.v[s.nv++] = (PN){ { 0, 0, 0 }, { 0, 0, 1 } }; for (u32 j = 0; j < sd; j++) { float a = 2 * (float)M_PI * (float)j / (float)sd; s.v[s.nv++] = (PN){ { r * cosf(a), r * sinf(a), 0 }, { 0, 0, 1 } }; } for (u32 j = 0; j < sd; j++) tri(&s, 0, 1 + j, 1 + (j + 1) % sd);
    return shape_done(&s, P(void, 0), P(void *, 3), P(void *, 4));
}

// ---- pháp tuyến, tiếp tuyến, hàn đỉnh, kiểm lưới, tia ----
static u32 normals(Mesh *m, const u32 *adj) { // cộng theo góc của từng mặt tại đỉnh; có adj thì các đỉnh trùng chỗ chung một pháp tuyến
    const El *e = el_find(m->el, 3, 0); if (!e) return INVALIDCALL; V3 *v = positions(m), *n = calloc((size_t)m->nv + 1, 12); u32 *ix = ix_all(m), *rep = malloc(((size_t)m->nv + 1) * 4); u32 r = E_OUTOFMEMORY;
    if (v && n && ix && rep) {
        for (u32 i = 0; i < m->nv; i++) rep[i] = i;
        if (adj && adj_ok(adj, m->nf)) CALL(m, 21, (u64)adj, (u64)rep);
        for (u32 f = 0; f < m->nf; f++) { V3 p[3]; for (u32 k = 0; k < 3; k++) p[k] = v[ix[f * 3 + k]]; V3 fn = norm(cross(sub(p[1], p[0]), sub(p[2], p[0]))); for (u32 k = 0; k < 3; k++) { V3 a = norm(sub(p[(k + 1) % 3], p[k])), b = norm(sub(p[(k + 2) % 3], p[k])); float d = d3(a, b); u32 q = rep[ix[f * 3 + k]]; n[q] = add(n[q], mul(fn, acosf(d < -1 ? -1 : d > 1 ? 1 : d))); } }
        u8 *p = lock(m->vb, 0); if (p) { for (u32 i = 0; i < m->nv; i++) { V3 q = norm(n[rep[i]]); el_put(e, p + (size_t)i * m->stride, (V4){ q.x, q.y, q.z, 1 }); } unlock(m->vb); r = 0; }
    }
    free(v); free(n); free(ix); free(rep); return r;
}
X(normals) { return P(void, 0) ? normals(P(Mesh, 0), P(u32, 1)) : INVALIDCALL; }
static u32 tangents(Mesh *m, u32 stage, u32 tu, u32 ti, u32 bu, u32 bi, u32 nu, u32 ni, bool wrap) { // (texcoord, tiếp tuyến, phó pháp tuyến, pháp tuyến)
    (void)wrap; const El *uv = el_find(m->el, 5, (u8)stage), *te = tu == ~0u ? NULL : el_find(m->el, (u8)tu, (u8)ti), *be = bu == ~0u ? NULL : el_find(m->el, (u8)bu, (u8)bi), *ne = nu == ~0u ? NULL : el_find(m->el, (u8)nu, (u8)ni);
    if (!uv || (!te && !be)) return INVALIDCALL; V3 *v = positions(m), *t = calloc((size_t)m->nv + 1, 12), *b = calloc((size_t)m->nv + 1, 12); u32 *ix = ix_all(m), r = E_OUTOFMEMORY; u8 *p = lock(m->vb, 0);
    if (v && t && b && ix && p) {
        for (u32 f = 0; f < m->nf; f++) { u32 *q = ix + f * 3; V4 a = el_get(uv, p + (size_t)q[0] * m->stride), d = el_get(uv, p + (size_t)q[1] * m->stride), g = el_get(uv, p + (size_t)q[2] * m->stride); V3 e1 = sub(v[q[1]], v[q[0]]), e2 = sub(v[q[2]], v[q[0]]); float s1 = d.x - a.x, t1 = d.y - a.y, s2 = g.x - a.x, t2 = g.y - a.y, k = s1 * t2 - s2 * t1; if (fabsf(k) < 1e-20f) continue; V3 tt = mul(sub(mul(e1, t2), mul(e2, t1)), 1 / k), bb = mul(sub(mul(e2, s1), mul(e1, s2)), 1 / k); for (int z = 0; z < 3; z++) { t[q[z]] = add(t[q[z]], tt); b[q[z]] = add(b[q[z]], bb); } }
        for (u32 i = 0; i < m->nv; i++) { u8 *w = p + (size_t)i * m->stride; V3 tt = norm(t[i]), bb = norm(b[i]); if (ne) { V4 k = el_get(ne, w); V3 n = norm((V3){ k.x, k.y, k.z }); tt = norm(sub(tt, mul(n, d3(n, tt)))); V3 o = cross(n, tt); bb = d3(o, bb) < 0 ? mul(o, -1) : o; } if (te) el_put(te, w, (V4){ tt.x, tt.y, tt.z, 1 }); if (be) el_put(be, w, (V4){ bb.x, bb.y, bb.z, 1 }); }
        r = 0;
    }
    if (p) unlock(m->vb); free(v); free(t); free(b); free(ix); return r;
}
X(tangent) { Mesh *m = P(Mesh, 0); if (!m) return INVALIDCALL; return tangents(m, U32(1), U32(2) == ~0u ? ~0u : 6, U32(2), U32(3) == ~0u ? ~0u : 7, U32(3), el_find(m->el, 3, 0) ? 3 : ~0u, 0, U32(4) != 0); }
X(tangent_ex) { // (lưới, texcoord, số, đạo hàm u, số, đạo hàm v, số, pháp tuyến, số, cờ, adj, ba ngưỡng, lưới ra, bảng đỉnh)
    Mesh *m = P(Mesh, 0), *d = m; if (!m || U32(1) != 5) return INVALIDCALL; if (P(void, 14)) { u32 r = clone(m, m->dev, m->opt, m->el, &d); if (r) return r; }
    if (U32(9) & 0x40 && U32(7) == 3) normals(d, P(u32, 10));
    u32 r = tangents(d, U32(2), U32(3), U32(4), U32(5), U32(6), U32(7), U32(8), false);
    if (P(void, 14)) { if (r) { CALL0(d, 2); d = NULL; } *P(void *, 14) = d; } if (!r && P(void, 15)) { void *b = buffer(d->nv * 4); u32 *q = (u32 *)(void *)buf_at(b); for (u32 i = 0; q && i < d->nv; i++) q[i] = i; *P(void *, 15) = b; }
    return r;
}
X(weld) { // (lưới, cờ, ngưỡng, adj vào, adj ra, bảng mặt, bảng đỉnh)
    Mesh *m = P(Mesh, 0); if (!m) return INVALIDCALL; const float *ep = P(float, 2); u32 fl = U32(1); V3 *v = positions(m); u32 *ix = ix_all(m), *rep = v ? weld(v, m->nv, ep ? ep[0] : 0) : NULL, *to = malloc(((size_t)m->nv + 1) * 4); u32 r = E_OUTOFMEMORY; const u8 *p = lock(m->vb, 16);
    if (ix && rep && to && p) { // ngưỡng: vị trí, trọng số, pháp tuyến, cỡ điểm, phản quang, khuếch tán, 8 texcoord, tiếp tuyến, phó pháp tuyến, hệ số
        for (u32 i = 0; i < m->nv; i++) to[i] = i;
        for (u32 i = 0; i < m->nv; i++) { if (rep[i] == i) continue; bool same = true; if (!(fl & 1)) for (int k = 0, n = el_count(m->el); k < n && same; k++) { const El *e = &m->el[k]; float t = 0; if (ep) switch (e->usage) { case 0: t = ep[0]; break; case 1: t = ep[1]; break; case 3: t = ep[2]; break; case 4: t = ep[3]; break; case 10: t = ep[e->index ? 4 : 5]; break; case 5: t = ep[6 + (e->index & 7)]; break; case 6: t = ep[14]; break; case 7: t = ep[15]; break; } V4 a = el_get(e, p + (size_t)i * m->stride), b = el_get(e, p + (size_t)rep[i] * m->stride); same = fabsf(a.x - b.x) <= t && fabsf(a.y - b.y) <= t && fabsf(a.z - b.z) <= t && fabsf(a.w - b.w) <= t; } if (same) to[i] = rep[i]; }
        unlock(m->vb); p = NULL; for (u32 i = 0; i < m->nf * 3; i++) ix[i] = to[ix[i]]; ix_set(m, ix); r = optimize(m, COMPACT, P(u32, 3), P(u32, 4), P(u32, 5), P(void *, 6));
    }
    if (p) unlock(m->vb); free(v); free(ix); free(rep); free(to); return r;
}
X(valid) { Mesh *m = P(Mesh, 0); if (P(void, 2)) *P(void *, 2) = NULL; if (!m || !P(u32, 1)) return INVALIDCALL; if (!adj_ok(P(u32, 1), m->nf)) return INVALIDMESH; const void *p = lock(m->ib, 16); bool ok = p; for (u32 i = 0; ok && i < m->nf * 3; i++) ok = ix_get(m, p, i) < m->nv; if (p) unlock(m->ib); return ok ? 0 : INVALIDMESH; }
X(clean) { Mesh *m = P(Mesh, 1), *d; if (!m || !P(void, 3)) return INVALIDCALL; u32 r = clone(m, m->dev, m->opt, m->el, &d); if (r) return r; if (P(u32, 4) && P(u32, 2)) memcpy(P(void, 4), P(void, 2), (size_t)m->nf * 12); if (P(void, 5)) *P(void *, 5) = NULL; *P(void *, 3) = d; return 0; }
static u64 ray(Cpu *c, bool sub_, int o) { // o: chỗ của hướng tia trong danh sách tham số
    Mesh *m = P(Mesh, 0); if (!m || !P(V3, o - 1) || !P(V3, o)) return INVALIDCALL; V3 *v = positions(m); u32 *ix = ix_all(m), n = 0, want = sub_ ? U32(1) : 0; V3 org = *P(V3, o - 1), dir = *P(V3, o); typedef struct { u32 f; float u, v, d; } Hit; Hit best = { ~0u, 0, 0, INFINITY }, *all = NULL; u32 cap = 0;
    for (u32 f = 0; v && ix && f < m->nf; f++) { if (sub_ && m->attr[f] != want) continue; V3 a = v[ix[f * 3]], e = sub(v[ix[f * 3 + 1]], a), g = sub(v[ix[f * 3 + 2]], a), p = cross(dir, g); float k = d3(e, p); if (k == 0) continue; V3 t = sub(org, a), q = cross(t, e); Hit h = { f, d3(t, p) / k, d3(dir, q) / k, d3(g, q) / k }; if (h.u < 0 || h.v < 0 || h.u + h.v > 1 || h.d < 0) continue; if (h.d < best.d) best = h; if (P(void, o + 6)) { if (n == cap) { Hit *z = realloc(all, (cap = cap * 2 + 16) * sizeof(Hit)); if (!z) break; all = z; } all[n] = h; } n++; }
    if (P(u32, o + 1)) *P(u32, o + 1) = n != 0; if (n) { if (P(u32, o + 2)) *P(u32, o + 2) = best.f; if (P(float, o + 3)) *P(float, o + 3) = best.u; if (P(float, o + 4)) *P(float, o + 4) = best.v; if (P(float, o + 5)) *P(float, o + 5) = best.d; }
    if (P(void, o + 6)) { *P(void *, o + 6) = NULL; if (n && all) { void *b = buffer(n * 16); if (b) memcpy(buf_at(b), all, n * 16); *P(void *, o + 6) = b; } } if (P(u32, o + 7)) *P(u32, o + 7) = n;
    free(all); free(v); free(ix); return 0;
}
X(intersect) { return ray(c, false, 2); }
X(intersect_sub) { return ray(c, true, 3); }

// ======== tệp X ========
// Hai dạng chữ và nhị phân cho cùng một dãy: tên, chuỗi, số, ngoặc. Dấu phẩy và chấm phẩy của dạng chữ bỏ qua được vì thứ tự số trong từng khuôn đã cố định.
typedef struct { const u8 *p, *end; bool bin, wide; int k; char t[256]; double num; u32 left; int run; } Lx; // k: 0 hết, 1 tên, 2 chuỗi, 3 số, 4 {, 5 }, 6 khác. left, run: danh sách số nhị phân đang đọc dở
static u32 le(const u8 *p, int n) { u32 v = 0; memcpy(&v, p, (size_t)n); return v; }
static void lx_next(Lx *x) {
    #define LEFT ((size_t)(x->end - x->p))
    if (x->bin) for (;;) {
        if (x->left) { x->left--; size_t z = x->run == 7 && x->wide ? 8 : 4; if (LEFT < z) break; if (x->run == 6) x->num = (i32)le(x->p, 4); else if (z == 8) memcpy(&x->num, x->p, 8); else { float f; memcpy(&f, x->p, 4); x->num = f; } x->p += z; x->k = 3; return; }
        if (LEFT < 2) break;
        u32 op = le(x->p, 2); x->p += 2;
        if (op == 1 || op == 2) { if (LEFT < 4) break; u32 n = le(x->p, 4); x->p += 4; if (n > LEFT) break; u32 k = n < 255 ? n : 255; memcpy(x->t, x->p, k); x->t[k] = 0; x->p += n; if (op == 2 && LEFT >= 2) x->p += 2; x->k = (int)op; return; }
        if (op == 3) { if (LEFT < 4) break; x->num = (i32)le(x->p, 4); x->p += 4; x->k = 3; return; }
        if (op == 5) { if (LEFT < 16) break; x->p += 16; continue; }
        if (op == 6 || op == 7) { if (LEFT < 4) break; x->left = le(x->p, 4); x->run = (int)op; x->p += 4; continue; }
        if (op == 10 || op == 11) { x->k = op == 10 ? 4 : 5; return; }
        if (op == 31) { strcpy(x->t, "template"); x->k = 1; return; }
        if (op == 19 || op == 20) continue;
        x->k = 6; return;
    } else for (;;) {
        while (x->p < x->end && (isspace(*x->p) || *x->p == ',' || *x->p == ';' || !*x->p)) x->p++;
        if (x->p >= x->end) break;
        if (*x->p == '#' || (*x->p == '/' && LEFT > 1 && x->p[1] == '/')) { while (x->p < x->end && *x->p != '\n') x->p++; continue; }
        if (*x->p == '<') { while (x->p < x->end && *x->p != '>') x->p++; if (x->p < x->end) x->p++; continue; } // GUID
        size_t n = 0; u8 ch = *x->p;
        if (ch == '{' || ch == '}') { x->p++; x->k = ch == '{' ? 4 : 5; return; }
        if (ch == '"') { x->p++; while (x->p < x->end && *x->p != '"') { if (n < 255) x->t[n++] = (char)*x->p; x->p++; } if (x->p < x->end) x->p++; x->t[n] = 0; x->k = 2; return; }
        if (isdigit(ch) || ch == '-' || ch == '+' || ch == '.') { while (x->p < x->end && (isalnum(*x->p) || strchr("+-.#", *x->p))) { if (n < 63) x->t[n++] = (char)*x->p; x->p++; } x->t[n] = 0; x->num = strchr(x->t, '#') ? 0 : strtod(x->t, NULL); x->k = 3; return; } // "-1.#IND00" thành 0
        if (isalpha(ch) || ch == '_') { while (x->p < x->end && (isalnum(*x->p) || strchr("_-.", *x->p))) { if (n < 255) x->t[n++] = (char)*x->p; x->p++; } x->t[n] = 0; x->k = 1; return; }
        x->p++; x->k = 6; return;
    }
    x->k = 0; x->p = x->end;
}
static double lx_num(Lx *x) { while (x->k == 6) lx_next(x); if (x->k != 3) return 0; double v = x->num; lx_next(x); return v; }
static u32 lx_count(Lx *x) { double v = lx_num(x); return v < 0 || v > 1 << 24 ? 0 : (u32)v; }
static float lx_f(Lx *x) { return (float)lx_num(x); }
static bool lx_open(Lx *x, char *name) { lx_next(x); if (name) name[0] = 0; if (x->k == 1) { if (name) snprintf(name, 128, "%.127s", x->t); lx_next(x); } if (x->k != 4) return false; lx_next(x); return true; } // sau tên khuôn: tên riêng rồi dấu mở
static void lx_close(Lx *x) { for (int d = 1; x->k; ) { if (x->k == 4) d++; else if (x->k == 5 && !--d) { lx_next(x); return; } lx_next(x); } }
typedef struct { float diff[4], amb[4], spec[4], emis[4], power; char tex[256], name[128]; } XMat;
typedef struct { char bone[128]; u32 n; u32 *v; float *w; float m[16]; } XBone;
typedef struct { char name[128]; V3 *v, *n; V2 *uv; V4 *col; u32 nv, nn, nf, ni, nuv, ncol, *start, *ix, *nix, *mat; XMat *mats; u32 nmat; XBone *bone; u32 nbone; } XMesh;
typedef struct { float t, v[4]; } Key;
typedef struct { char name[128]; Key *s, *r, *p; u32 ns, nr, np; } XAnim;
typedef struct { char name[128]; XAnim *a; u32 n; } XSet;
typedef struct XFrame { char name[128]; float m[16]; XMesh **mesh; u32 nmesh; struct XFrame **kid; u32 nkid; } XFrame;
typedef struct { XMat *mats; u32 nmat; XFrame root; XSet *set; u32 nset; float ticks; bool bad; } XFile;
#define GROW(a, n) ({ void *z_ = realloc((a), sizeof *(a) * ((size_t)(n) + 1)); if (z_) { (a) = z_; memset(&(a)[n], 0, sizeof *(a)); (n)++; } z_ != NULL; })
static void *xalloc(Lx *x, u32 n, size_t z) { if (n > LEFT * 2 + 64 + x->left) return NULL; return calloc((size_t)n + 1, z); } // số phần tử không thể lớn hơn số byte còn lại
static void x_material(Lx *x, XMat *m) {
    for (int i = 0; i < 4; i++) m->diff[i] = lx_f(x); m->power = lx_f(x); for (int i = 0; i < 3; i++) m->spec[i] = lx_f(x); for (int i = 0; i < 3; i++) m->emis[i] = lx_f(x);
    while (x->k && x->k != 5) { if (x->k == 1 && (!strcasecmp(x->t, "TextureFilename"))) { if (!lx_open(x, NULL)) return; if (x->k == 2) snprintf(m->tex, sizeof m->tex, "%s", x->t); lx_close(x); } else if (x->k == 1) { if (!lx_open(x, NULL)) return; lx_close(x); } else if (x->k == 4) { lx_next(x); lx_close(x); } else lx_next(x); }
    lx_next(x);
}
static void x_mesh_free(XMesh *m) { if (!m) return; free(m->v); free(m->n); free(m->uv); free(m->col); free(m->start); free(m->ix); free(m->nix); free(m->mat); free(m->mats); for (u32 i = 0; i < m->nbone; i++) { free(m->bone[i].v); free(m->bone[i].w); } free(m->bone); free(m); }
static XMesh *x_mesh(Lx *x, XFile *f, const char *name) { // đang đứng ở số đầu tiên của Mesh
    XMesh *m = calloc(1, sizeof *m); if (!m) return NULL; snprintf(m->name, sizeof m->name, "%s", name);
    m->nv = lx_count(x); m->v = xalloc(x, m->nv, 12); if (!m->v) goto bad; for (u32 i = 0; i < m->nv; i++) { m->v[i].x = lx_f(x); m->v[i].y = lx_f(x); m->v[i].z = lx_f(x); }
    m->nf = lx_count(x); m->start = xalloc(x, m->nf + 1, 4); if (!m->start) goto bad; u32 cap = m->nf * 4 + 4; m->ix = malloc((size_t)cap * 4); if (!m->ix) goto bad;
    for (u32 i = 0; i < m->nf; i++) { u32 k = lx_count(x); if (k > 65536 || k > LEFT + x->left) goto bad; if (m->ni + k > cap) { cap = (m->ni + k) * 2; u32 *z = realloc(m->ix, (size_t)cap * 4); if (!z) goto bad; m->ix = z; } for (u32 j = 0; j < k; j++) { u32 v = lx_count(x); m->ix[m->ni++] = v < m->nv ? v : 0; } m->start[i + 1] = m->ni; }
    while (x->k && x->k != 5) {
        if (x->k != 1) { if (x->k == 4) { lx_next(x); lx_close(x); } else lx_next(x); continue; }
        char ty[128]; snprintf(ty, sizeof ty, "%.127s", x->t); if (!lx_open(x, NULL)) goto bad;
        if (!strcasecmp(ty, "MeshNormals") && !m->n) {
            m->nn = lx_count(x); m->n = xalloc(x, m->nn, 12); m->nix = calloc((size_t)m->ni + 1, 4); if (!m->n || !m->nix) goto bad; for (u32 i = 0; i < m->nn; i++) { m->n[i].x = lx_f(x); m->n[i].y = lx_f(x); m->n[i].z = lx_f(x); }
            u32 nf = lx_count(x); for (u32 i = 0; i < nf && x->k == 3; i++) { u32 k = lx_count(x); for (u32 j = 0; j < k && x->k == 3; j++) { u32 v = lx_count(x); if (i < m->nf && m->start[i] + j < m->start[i + 1]) m->nix[m->start[i] + j] = v < m->nn ? v : 0; } }
        } else if (!strcasecmp(ty, "MeshTextureCoords") && !m->uv) { m->nuv = lx_count(x); m->uv = xalloc(x, m->nuv > m->nv ? m->nuv : m->nv, 8); if (!m->uv) goto bad; for (u32 i = 0; i < m->nuv; i++) { m->uv[i].x = lx_f(x); m->uv[i].y = lx_f(x); }
        } else if (!strcasecmp(ty, "MeshVertexColors") && !m->col) { m->ncol = lx_count(x); m->col = calloc((size_t)m->nv + 1, 16); if (!m->col) goto bad; for (u32 i = 0; i < m->nv; i++) m->col[i] = (V4){ 1, 1, 1, 1 }; for (u32 i = 0; i < m->ncol && x->k == 3; i++) { u32 at = lx_count(x); V4 v; v.x = lx_f(x); v.y = lx_f(x); v.z = lx_f(x); v.w = lx_f(x); if (at < m->nv) m->col[at] = v; }
        } else if (!strcasecmp(ty, "MeshMaterialList") && !m->mat) {
            u32 nm = lx_count(x), nf = lx_count(x), last = 0; m->mat = calloc((size_t)m->nf + 1, 4); if (!m->mat) goto bad; for (u32 i = 0; i < nf && x->k == 3; i++) { last = lx_count(x); if (i < m->nf) m->mat[i] = last < nm ? last : 0; } for (u32 i = nf; i < m->nf; i++) m->mat[i] = last < nm ? last : 0;
            while (x->k && x->k != 5) {
                if (x->k == 1 && !strcasecmp(x->t, "Material")) { char nn[128]; if (!lx_open(x, nn)) goto bad; if (!GROW(m->mats, m->nmat)) goto bad; XMat *w = &m->mats[m->nmat - 1]; snprintf(w->name, sizeof w->name, "%s", nn); x_material(x, w); }
                else if (x->k == 4) { lx_next(x); if (x->k == 1 && GROW(m->mats, m->nmat)) for (u32 i = 0; i < f->nmat; i++) if (!strcmp(f->mats[i].name, x->t)) m->mats[m->nmat - 1] = f->mats[i]; lx_close(x); continue; }
                else if (x->k == 1) { char nn[128]; snprintf(nn, sizeof nn, "%.127s", x->t); lx_next(x); if (x->k == 4) { lx_next(x); lx_close(x); } else if (GROW(m->mats, m->nmat)) for (u32 i = 0; i < f->nmat; i++) if (!strcmp(f->mats[i].name, nn)) m->mats[m->nmat - 1] = f->mats[i]; }
                else lx_next(x);
            }
        } else if (!strcasecmp(ty, "SkinWeights")) {
            if (!GROW(m->bone, m->nbone)) goto bad; XBone *b = &m->bone[m->nbone - 1]; if (x->k == 2) { snprintf(b->bone, sizeof b->bone, "%.127s", x->t); lx_next(x); } b->n = lx_count(x); b->v = xalloc(x, b->n, 4); b->w = xalloc(x, b->n, 4); if (!b->v || !b->w) goto bad; for (u32 i = 0; i < b->n; i++) { b->v[i] = lx_count(x); if (b->v[i] >= m->nv) b->v[i] = 0; } for (u32 i = 0; i < b->n; i++) b->w[i] = lx_f(x); for (int i = 0; i < 16; i++) b->m[i] = lx_f(x);
        } else if (!strcasecmp(ty, "DeclData")) { // phần tử đỉnh kiểu mới, xếp liền nhau từng đỉnh
            u32 ne = lx_count(x), off[32], ty_[32], us[32], ui[32], st = 0; if (ne > 32) goto bad; for (u32 i = 0; i < ne; i++) { ty_[i] = lx_count(x); lx_num(x); us[i] = lx_count(x); ui[i] = lx_count(x); off[i] = st; if (ty_[i] < 17) st += esize[ty_[i]] / 4u; }
            u32 nd = lx_count(x); if (!st || nd > LEFT + x->left + 64) goto bad; u32 *d = calloc((size_t)nd + st + 1, 4); if (!d) goto bad; for (u32 i = 0; i < nd; i++) d[i] = (u32)(i64)lx_num(x);
            for (u32 e = 0; e < ne; e++) { if (us[e] == 3 && !ui[e] && ty_[e] == 2 && !m->n) { m->nn = m->nv; m->n = calloc((size_t)m->nv + 1, 12); m->nix = malloc(((size_t)m->ni + 1) * 4); if (!m->n || !m->nix) { free(d); goto bad; } memcpy(m->nix, m->ix, (size_t)m->ni * 4); for (u32 i = 0; i < m->nv && (i + 1) * st <= nd; i++) memcpy(&m->n[i], d + i * st + off[e], 12); } if (us[e] == 5 && !ui[e] && ty_[e] >= 1 && ty_[e] <= 3 && !m->uv) { m->nuv = m->nv; m->uv = calloc((size_t)m->nv + 1, 8); if (!m->uv) { free(d); goto bad; } for (u32 i = 0; i < m->nv && (i + 1) * st <= nd; i++) memcpy(&m->uv[i], d + i * st + off[e], 8); } }
            free(d);
        }
        lx_close(x);
    }
    lx_next(x); return m;
bad:
    x_mesh_free(m); f->bad = true; return NULL;
}
static void x_anim(Lx *x, XAnim *a) {
    while (x->k && x->k != 5) {
        if (x->k == 4) { lx_next(x); if (x->k == 1) snprintf(a->name, sizeof a->name, "%.127s", x->t); lx_close(x); continue; }
        if (x->k != 1) { lx_next(x); continue; }
        bool key = !strcasecmp(x->t, "AnimationKey"); if (!key) { char nn[128]; snprintf(nn, sizeof nn, "%.127s", x->t); lx_next(x); if (x->k == 4) { lx_next(x); lx_close(x); } else snprintf(a->name, sizeof a->name, "%s", nn); continue; }
        if (!lx_open(x, NULL)) return; u32 ty = lx_count(x), n = lx_count(x); Key *k = xalloc(x, n, sizeof(Key)), *s = NULL, *r = NULL; if (!k) return; if (ty > 2) { s = calloc((size_t)n + 1, sizeof(Key)); r = calloc((size_t)n + 1, sizeof(Key)); if (!s || !r) { free(k); free(s); free(r); return; } }
        for (u32 i = 0; i < n; i++) { float t = lx_f(x), v[16] = { 0 }; u32 c = lx_count(x); for (u32 j = 0; j < c && x->k == 3; j++) { float q = lx_f(x); if (j < 16) v[j] = q; } k[i].t = t;
            if (!ty) { k[i].v[0] = -v[1]; k[i].v[1] = -v[2]; k[i].v[2] = -v[3]; k[i].v[3] = v[0]; } // tệp X ghi (w, x, y, z), chiều quay ngược với D3DX
            else if (ty < 3) memcpy(k[i].v, v, 12);
            else { float sc[3]; s[i].t = r[i].t = t; for (int j = 0; j < 3; j++) { sc[j] = sqrtf(v[j * 4] * v[j * 4] + v[j * 4 + 1] * v[j * 4 + 1] + v[j * 4 + 2] * v[j * 4 + 2]); s[i].v[j] = sc[j]; k[i].v[j] = v[12 + j]; if (sc[j] > 0) for (int z = 0; z < 3; z++) v[j * 4 + z] /= sc[j]; } float tr = v[0] + v[5] + v[10], *q = r[i].v; if (tr > 0) { float w = sqrtf(tr + 1) * 2; q[3] = w / 4; q[0] = (v[6] - v[9]) / w; q[1] = (v[8] - v[2]) / w; q[2] = (v[1] - v[4]) / w; } else { int g = v[5] > v[0] ? 1 : 0; if (v[10] > v[g * 5]) g = 2; int h = (g + 1) % 3, l = (g + 2) % 3; float w = sqrtf(v[g * 5] - v[h * 5] - v[l * 5] + 1) * 2; q[g] = w / 4; q[3] = (v[h * 4 + l] - v[l * 4 + h]) / w; q[h] = (v[g * 4 + h] + v[h * 4 + g]) / w; q[l] = (v[g * 4 + l] + v[l * 4 + g]) / w; } } }
        if (!ty) { free(a->r); a->r = k; a->nr = n; } else if (ty == 1) { free(a->s); a->s = k; a->ns = n; } else { free(a->p); a->p = k; a->np = n; } if (ty > 2) { free(a->s); a->s = s; a->ns = n; free(a->r); a->r = r; a->nr = n; }
        lx_close(x);
    }
    lx_next(x);
}
static void x_objects(Lx *x, XFile *f, XFrame *in, int depth) { // tới dấu đóng hoặc hết tệp
    while (x->k && !f->bad) {
        if (x->k == 5) { lx_next(x); return; }
        if (x->k != 1) { if (x->k == 4) { lx_next(x); lx_close(x); } else lx_next(x); continue; }
        char ty[128], nn[128]; snprintf(ty, sizeof ty, "%.127s", x->t);
        if (!strcmp(ty, "template")) { while (x->k && x->k != 4) lx_next(x); lx_next(x); lx_close(x); continue; }
        if (!lx_open(x, nn)) continue;
        if (!strcasecmp(ty, "Frame") && depth < 256) { XFrame *k = calloc(1, sizeof *k); if (!k || !GROW(in->kid, in->nkid)) { free(k); f->bad = true; return; } in->kid[in->nkid - 1] = k; snprintf(k->name, sizeof k->name, "%s", nn); for (int i = 0; i < 16; i += 5) k->m[i] = 1; x_objects(x, f, k, depth + 1); }
        else if (!strcasecmp(ty, "FrameTransformMatrix")) { for (int i = 0; i < 16; i++) in->m[i] = lx_f(x); lx_close(x); }
        else if (!strcasecmp(ty, "Mesh")) { XMesh *m = x_mesh(x, f, nn); if (!m) return; if (GROW(in->mesh, in->nmesh)) in->mesh[in->nmesh - 1] = m; else x_mesh_free(m); }
        else if (!strcasecmp(ty, "Material")) { if (GROW(f->mats, f->nmat)) { XMat *w = &f->mats[f->nmat - 1]; snprintf(w->name, sizeof w->name, "%s", nn); x_material(x, w); } else lx_close(x); }
        else if (!strcasecmp(ty, "AnimTicksPerSecond")) { f->ticks = lx_f(x); lx_close(x); }
        else if (!strcasecmp(ty, "AnimationSet")) { if (!GROW(f->set, f->nset)) return; XSet *s = &f->set[f->nset - 1]; snprintf(s->name, sizeof s->name, "%s", nn); while (x->k && x->k != 5) { if (x->k == 1 && !strcasecmp(x->t, "Animation")) { if (!lx_open(x, NULL) || !GROW(s->a, s->n)) return; x_anim(x, &s->a[s->n - 1]); } else if (x->k == 4) { lx_next(x); lx_close(x); } else lx_next(x); } lx_next(x); }
        else lx_close(x);
    }
}
static void x_frame_free(XFrame *f) { for (u32 i = 0; i < f->nmesh; i++) x_mesh_free(f->mesh[i]); free(f->mesh); for (u32 i = 0; i < f->nkid; i++) { x_frame_free(f->kid[i]); free(f->kid[i]); } free(f->kid); }
static void x_free(XFile *f) { x_frame_free(&f->root); free(f->mats); for (u32 i = 0; i < f->nset; i++) { for (u32 k = 0; k < f->set[i].n; k++) { free(f->set[i].a[k].s); free(f->set[i].a[k].r); free(f->set[i].a[k].p); } free(f->set[i].a); } free(f->set); }
static u32 x_read(const u8 *p, size_t n, XFile *f) {
    memset(f, 0, sizeof *f); for (int i = 0; i < 16; i += 5) f->root.m[i] = 1; f->ticks = 4800;
    if (!p || n < 16 || memcmp(p, "xof ", 4)) return BADDATA;
    Lx x = { .p = p + 16, .end = p + n, .bin = !memcmp(p + 8, "bin ", 4), .wide = !memcmp(p + 12, "0064", 4) }; if (!x.bin && memcmp(p + 8, "txt ", 4)) { log_api("tệp X nén (%.4s) chưa đọc được", (const char *)p + 8); return BADDATA; }
    lx_next(&x); x_objects(&x, f, &f->root, 0); if (f->bad) { x_free(f); return BADDATA; } return 0;
}
static u8 *file_bytes(u64 name, bool w, size_t *n) {
    char s[2048], host[4096]; if (!name) return NULL; if (w) w2a((u16 *)name, -1, s, sizeof s); else snprintf(s, sizeof s, "%s", (char *)name);
    if (!path_host(s, host, sizeof host)) return NULL; FILE *f = fopen(host, "rb"); if (!f) return NULL; struct stat st; u8 *b = NULL; if (!fstat(fileno(f), &st) && st.st_size > 0 && st.st_size < 1 << 30 && (b = malloc((size_t)st.st_size + 1))) *n = fread(b, 1, (size_t)st.st_size, f); fclose(f); return b;
}

// ---- từ dữ liệu tệp thành lưới ----
typedef struct { XMesh **m; u32 n; float (*mat)[16]; } XList;
static void m4_mul(const float *a, const float *b, float *r) { float t[16]; for (int i = 0; i < 4; i++) for (int j = 0; j < 4; j++) t[i * 4 + j] = a[i * 4] * b[j] + a[i * 4 + 1] * b[4 + j] + a[i * 4 + 2] * b[8 + j] + a[i * 4 + 3] * b[12 + j]; memcpy(r, t, 64); }
static V3 m4_pt(const float *m, V3 v, float w) { return (V3){ v.x * m[0] + v.y * m[4] + v.z * m[8] + w * m[12], v.x * m[1] + v.y * m[5] + v.z * m[9] + w * m[13], v.x * m[2] + v.y * m[6] + v.z * m[10] + w * m[14] }; }
static void x_collect(XFrame *f, const float *up, XList *l) { float m[16]; m4_mul(f->m, up, m); for (u32 i = 0; i < f->nmesh; i++) { XMesh **q = realloc(l->m, sizeof *q * (l->n + 1u)); if (!q) return; l->m = q; void *t = realloc(l->mat, 64 * (l->n + 1u)); if (!t) return; l->mat = t; memcpy(l->mat[l->n], m, 64); l->m[l->n++] = f->mesh[i]; } for (u32 i = 0; i < f->nkid; i++) x_collect(f->kid[i], m, l); }
typedef struct { u32 v, n, out; } VKey;
static u32 x_build(const XList *l, void *dev, u32 opt, Mesh **out, XMat **mats, u32 *nmat, u32 **origin) { // origin: đỉnh ra lấy từ đỉnh nào của tệp
    u32 nf = 0, nm = 0, nv = 0, fvf = 2; size_t corners = 0; *out = NULL;
    for (u32 k = 0; k < l->n; k++) { const XMesh *m = l->m[k]; for (u32 i = 0; i < m->nf; i++) { u32 c = m->start[i + 1] - m->start[i]; if (c > 2) nf += c - 2; } corners += m->ni; nm += m->nmat ? m->nmat : 1; if (m->n) fvf |= 16; if (m->uv) fvf |= 0x100; if (m->col) fvf |= 64; nv += m->nv; }
    if (!nf) return BADDATA;
    El el[MAX_EL]; el_from_fvf(fvf, el); u32 st = el_stride(el), used = 0, tri_ = 0, base = 0, r = E_OUTOFMEMORY; size_t most = corners + nv; u8 *vb = malloc(most * st + 1); u32 *ix = malloc((size_t)nf * 12), *at = malloc((size_t)nf * 4), *org = malloc((most + 1) * 4); XMat *ml = calloc((size_t)nm + 1, sizeof(XMat)); u32 cap = 64; while (cap < most * 2) cap *= 2; VKey *h = malloc((size_t)cap * sizeof(VKey));
    const El *en = el_find(el, 3, 0), *et = el_find(el, 5, 0), *ec = el_find(el, 10, 0);
    if (vb && ix && at && org && ml && h) {
        u32 vbase = 0;
        for (u32 k = 0; k < l->n; k++) {
            const XMesh *m = l->m[k]; memset(h, 0xff, (size_t)cap * sizeof(VKey)); u32 first = used;
            #define EMIT(vi, ni) do { u8 *w = vb + (size_t)used * st; memset(w, 0, st); V3 p_ = m4_pt(l->mat[k], m->v[vi], 1); memcpy(w, &p_, 12); if (en && m->n && (ni) != ~0u) { V3 n_ = m4_pt(l->mat[k], m->n[ni], 0); memcpy(w + en->off, &n_, 12); } if (et && m->uv && (vi) < m->nuv) memcpy(w + et->off, &m->uv[vi], 8); if (ec) el_put(ec, w, m->col ? m->col[vi] : (V4){ 1, 1, 1, 1 }); org[used++] = vbase + (vi); } while (0)
            for (u32 i = 0; i < m->nv; i++) { u32 ni = ~0u; if (m->n) ni = ~1u; EMIT(i, ~0u); (void)ni; } // giữ nguyên thứ tự đỉnh của tệp; đỉnh có nhiều pháp tuyến thì thêm bản ở cuối
            u32 *seen = m->n ? malloc(((size_t)m->nv + 1) * 4) : NULL; if (m->n && !seen) goto end; if (seen) memset(seen, 0xff, ((size_t)m->nv + 1) * 4);
            u32 *co = malloc(((size_t)m->ni + 1) * 4); if (!co) { free(seen); goto end; }
            for (u32 q = 0; q < m->ni; q++) {
                u32 v = m->ix[q]; co[q] = first + v; if (!m->n) continue; u32 n = m->nix[q];
                if (seen[v] == ~0u) { seen[v] = n; if (n < m->nn) { V3 z = m4_pt(l->mat[k], m->n[n], 0); memcpy(vb + (size_t)(first + v) * st + en->off, &z, 12); } continue; }
                if (seen[v] == n || !memcmp(&m->n[seen[v]], &m->n[n], 12)) continue;
                u32 z = (v * 2654435761u ^ n * 40503u) & (cap - 1); while (h[z].out != ~0u && (h[z].v != v || h[z].n != n)) z = (z + 1) & (cap - 1); if (h[z].out == ~0u) { h[z] = (VKey){ v, n, used }; EMIT(v, n); } co[q] = h[z].out;
            }
            for (u32 i = 0; i < m->nf; i++) for (u32 j = m->start[i] + 2; j < m->start[i + 1]; j++) { ix[tri_ * 3] = co[m->start[i]]; ix[tri_ * 3 + 1] = co[j - 1]; ix[tri_ * 3 + 2] = co[j]; at[tri_++] = base + (m->mat ? m->mat[i] : 0); }
            free(seen); free(co); if (m->nmat) memcpy(ml + base, m->mats, m->nmat * sizeof(XMat)); else for (int i = 0; i < 4; i++) ml[base].diff[i] = i == 3 ? 1 : 0.5f; base += m->nmat ? m->nmat : 1; vbase += m->nv;
        }
        if (used > 65535) opt |= M_32; Mesh *m = mesh_new(dev, nf, used, opt, el, &r);
        if (m) { void *p = lock(m->vb, 0); if (p) { memcpy(p, vb, (size_t)used * st); unlock(m->vb); } ix_set(m, ix); memcpy(m->attr, at, (size_t)nf * 4); *out = m; if (mats) { *mats = ml; ml = NULL; } if (nmat) *nmat = nm; if (origin) { *origin = org; org = NULL; } }
    }
end:
    free(vb); free(ix); free(at); free(org); free(ml); free(h); return r;
}
static void *mat_buffer(const XMat *m, u32 n) { // D3DXMATERIAL { D3DMATERIAL9, tên ảnh }: 80 byte, chương trình 32 bit là 72; chuỗi nằm sau mảng
    u32 z = wow_on ? 72 : 80, len = z * n; for (u32 i = 0; i < n; i++) len += (u32)strlen(m[i].tex) + 1; void *b = buffer(len); u8 *p = buf_at(b), *s = p + z * n; if (!p) return NULL; memset(p, 0, len);
    for (u32 i = 0; i < n; i++) { u8 *q = p + z * i; memcpy(q, m[i].diff, 16); memcpy(q + 32, m[i].spec, 16); memcpy(q + 48, m[i].emis, 16); memcpy(q + 64, &m[i].power, 4); if (m[i].tex[0]) { size_t k = strlen(m[i].tex) + 1; memcpy(s, m[i].tex, k); u64 at = (u64)s; memcpy(q + (wow_on ? 68 : 72), &at, wow_on ? 4 : 8); s += k; } }
    return b;
}
static u32 x_load(const u8 *p, size_t n, u32 opt, void *dev, void **adj, void **mats, void **eff, u32 *nmat, void **out) {
    if (adj) *adj = NULL; if (mats) *mats = NULL; if (eff) *eff = NULL; if (nmat) *nmat = 0; if (!out || !dev) return INVALIDCALL; *out = NULL;
    XFile f; u32 r = x_read(p, n, &f); if (r) return r; XList l = { 0 }; static const float one[16] = { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 }; x_collect(&f.root, one, &l);
    Mesh *m = NULL; XMat *ml = NULL; u32 nm = 0; r = l.n ? x_build(&l, dev, opt, &m, &ml, &nm, NULL) : BADDATA;
    if (!r) { *out = m; if (nmat) *nmat = nm; if (mats) *mats = mat_buffer(ml, nm); if (adj && (*adj = buffer(m->nf * 12))) adj_of(m, (u32 *)(void *)buf_at(*adj));
        if (eff) { u32 z = wow_on ? 12 : 24; void *b = buffer(z * nm); if (b) memset(buf_at(b), 0, z * nm); *eff = b; } } // D3DXEFFECTINSTANCE rỗng: tệp không kèm effect
    free(ml); free(l.m); free(l.mat); x_free(&f); return r;
}
static u64 x_file(Cpu *c, bool w) { size_t n = 0; u8 *p = file_bytes(arg(c, 0), w, &n); if (!p) return 0x80070002u; u32 r = x_load(p, n, U32(1), P(void, 2), P(void *, 3), P(void *, 4), P(void *, 5), P(u32, 6), P(void *, 7)); free(p); return r; }
X(xfa) { return x_file(c, false); }
X(xfw) { return x_file(c, true); }
X(xmem) { return x_load(P(u8, 0), U32(1), U32(2), P(void, 3), P(void *, 4), P(void *, 5), P(void *, 6), P(u32, 7), P(void *, 8)); }
X(xres) { u32 n; const u8 *p = gui_resource(arg(c, 0), 10, arg(c, 1), false, &n); return p ? x_load(p, n, U32(3), P(void, 4), P(void *, 5), P(void *, 6), P(void *, 7), P(u32, 8), P(void *, 9)) : BADDATA; }

// ======== khung xương và chuyển động ========
static float q_dot(const float *a, const float *b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2] + a[3] * b[3]; }
static void q_slerp(const float *a, const float *b, float t, float *o) { float d = q_dot(a, b), s = d < 0 ? -1 : 1, x = 1 - t, y = t; d = fabsf(d); if (d < 0.9995f) { float g = acosf(d), k = sinf(g); x = sinf((1 - t) * g) / k; y = sinf(t * g) / k; } float r[4]; for (int i = 0; i < 4; i++) r[i] = a[i] * x + b[i] * y * s; memcpy(o, r, 16); }
static void srt_mat(const float *s, const float *q, const float *t, float *m) { // S * R * T, véc tơ hàng
    float x = q[0], y = q[1], z = q[2], w = q[3], r[9] = { 1 - 2 * (y * y + z * z), 2 * (x * y + z * w), 2 * (x * z - y * w), 2 * (x * y - z * w), 1 - 2 * (x * x + z * z), 2 * (y * z + x * w), 2 * (x * z + y * w), 2 * (y * z - x * w), 1 - 2 * (x * x + y * y) };
    for (int i = 0; i < 3; i++) { for (int j = 0; j < 3; j++) m[i * 4 + j] = s[i] * r[i * 3 + j]; m[i * 4 + 3] = 0; m[12 + i] = t[i]; } m[15] = 1;
}
typedef struct { u64 vt; _Atomic int ref; char *name; double tps, period; u32 play; XAnim *a; u32 n, cap; struct { float t; u64 data; } *cb; u32 ncb; } KSet; // play: 0 lặp, 1 một lần, 2 đi rồi về
static double k_pos(const KSet *s, double t) { double p = s->period; if (p <= 0) return 0; if (s->play == 1) return t < 0 ? 0 : t > p ? p : t; if (s->play == 2) { t = fmod(fabs(t), 2 * p); return t > p ? 2 * p - t : t; } t = fmod(t, p); return t < 0 ? t + p : t; }
static void k_at(const Key *k, u32 n, float t, bool rot, float *o) { if (!n) return; u32 lo = 0, hi = n; while (hi - lo > 1) { u32 m = (lo + hi) / 2; if (k[m].t <= t) lo = m; else hi = m; } float u = 0; if (lo + 1 < n && t > k[lo].t && k[lo + 1].t > k[lo].t) u = (t - k[lo].t) / (k[lo + 1].t - k[lo].t); if (u == 0) { memcpy(o, k[lo].v, rot ? 16 : 12); return; } if (rot) q_slerp(k[lo].v, k[lo + 1].v, u, o); else for (int i = 0; i < 3; i++) o[i] = k[lo].v[i] + (k[lo + 1].v[i] - k[lo].v[i]) * u; }
static bool k_srt(const KSet *s, u32 i, double pos, float *sc, float *r, float *t) { if (i >= s->n) return false; const XAnim *a = &s->a[i]; float at = (float)(pos * s->tps); sc[0] = sc[1] = sc[2] = 1; r[0] = r[1] = r[2] = 0; r[3] = 1; t[0] = t[1] = t[2] = 0; k_at(a->s, a->ns, at, false, sc); k_at(a->r, a->nr, at, true, r); k_at(a->p, a->np, at, false, t); return true; }
#define KS KSet *s = P(KSet, 0)
F(ks_qi) { void **o = P(void *, 2); if (!o) return E_INVALIDARG; P(KSet, 0)->ref++; *o = P(void, 0); return 0; }
F(ks_add) { return (u32)++P(KSet, 0)->ref; }
static void anim_free(XAnim *a) { free(a->s); free(a->r); free(a->p); }
F(ks_rel) { KS; int k = --s->ref; if (!k) { for (u32 i = 0; i < s->n; i++) anim_free(&s->a[i]); free(s->a); free(s->cb); free(s->name); free(s); } return (u32)k; }
F(ks_name) { return (u64)P(KSet, 0)->name; }
F(ks_period) { return retd(c, P(KSet, 0)->period); } F(ks_ppos) { double t; memcpy(&t, &c->x[1], 8); return retd(c, k_pos(P(KSet, 0), t)); } F(ks_num) { return P(KSet, 0)->n; }
F(ks_nidx) { KS; if (U32(1) >= s->n || !P(void, 2)) return INVALIDCALL; *P(char *, 2) = s->a[U32(1)].name; return 0; }
static u32 ks_find(const KSet *s, const char *n) { for (u32 i = 0; n && i < s->n; i++) if (!strcmp(s->a[i].name, n)) return i; return ~0u; }
F(ks_byname) { KS; u32 i = ks_find(s, P(char, 1)); if (i == ~0u || !P(u32, 2)) return NOTAVAIL; *P(u32, 2) = i; return 0; }
F(ks_srt) { KS; double t; memcpy(&t, &c->x[1], 8); float a[3], b[4], d[3]; if (!k_srt(s, U32(2), t, a, b, d)) return INVALIDCALL; if (P(void, 3)) memcpy(P(void, 3), a, 12); if (P(void, 4)) memcpy(P(void, 4), b, 16); if (P(void, 5)) memcpy(P(void, 5), d, 12); return 0; }
F(ks_none) { (void)c; return NOTAVAIL; } F(ks_play) { return P(KSet, 0)->play; } F(ks_tps) { return retd(c, P(KSet, 0)->tps); } F(ks_ncb) { return P(KSet, 0)->ncb; }
#define KEYS(nm, K, N, sz) F(ks_n##nm) { KS; return U32(1) < s->n ? s->a[U32(1)].N : 0; } \
    F(ks_g##nm##s) { KS; if (U32(1) >= s->n || !P(void, 2)) return INVALIDCALL; const XAnim *a = &s->a[U32(1)]; for (u32 i = 0; i < a->N; i++) memcpy(P(u8, 2) + (size_t)i * (sz), &a->K[i], sz); return 0; } \
    F(ks_g##nm) { KS; if (U32(1) >= s->n || U32(2) >= s->a[U32(1)].N || !P(void, 3)) return INVALIDCALL; memcpy(P(void, 3), &s->a[U32(1)].K[U32(2)], sz); return 0; } \
    F(ks_s##nm) { KS; if (U32(1) >= s->n || U32(2) >= s->a[U32(1)].N || !P(void, 3)) return INVALIDCALL; memcpy(&s->a[U32(1)].K[U32(2)], P(void, 3), sz); return 0; } \
    F(ks_u##nm) { KS; if (U32(1) >= s->n || U32(2) >= s->a[U32(1)].N) return INVALIDCALL; XAnim *a = &s->a[U32(1)]; memmove(&a->K[U32(2)], &a->K[U32(2) + 1], (size_t)(--a->N - U32(2)) * sizeof(Key)); return 0; }
KEYS(sc, s, ns, 16) KEYS(ro, r, nr, 20) KEYS(tr, p, np, 16)
static Key *keys_in(const u8 *p, u32 n, u32 sz, float *last) { Key *k = calloc((size_t)n + 1, sizeof(Key)); for (u32 i = 0; k && p && i < n; i++) { memcpy(&k[i], p + (size_t)i * sz, sz); if (k[i].t > *last) *last = k[i].t; } return k; }
F(ks_reg) { // (tên, số khoá tỉ lệ, quay, dời, ba mảng, *số thứ tự)
    KS; if (U32(2) > 1u << 24 || U32(3) > 1u << 24 || U32(4) > 1u << 24 || !P(char, 1)) return INVALIDCALL; if (!GROW(s->a, s->n)) return E_OUTOFMEMORY; XAnim *a = &s->a[s->n - 1]; float last = 0; snprintf(a->name, sizeof a->name, "%s", P(char, 1)); a->s = keys_in(P(u8, 5), U32(2), 16, &last); a->r = keys_in(P(u8, 6), U32(3), 20, &last); a->p = keys_in(P(u8, 7), U32(4), 16, &last); a->ns = P(void, 5) && a->s ? U32(2) : 0; a->nr = P(void, 6) && a->r ? U32(3) : 0; a->np = P(void, 7) && a->p ? U32(4) : 0;
    if (last / s->tps > s->period) s->period = last / s->tps; if (P(u32, 8)) *P(u32, 8) = s->n - 1; return 0;
}
F(ks_unreg) { KS; u32 i = U32(1); if (i >= s->n) return INVALIDCALL; anim_free(&s->a[i]); memmove(&s->a[i], &s->a[i + 1], (size_t)(--s->n - i) * sizeof(XAnim)); return 0; }
static KSet *ks_new(const char *name, double tps, u32 play) {
    static const ApiFn f[] = { ks_qi, ks_add, ks_rel, ks_name, ks_period, ks_ppos, ks_num, ks_nidx, ks_byname, ks_srt, ks_none, ks_play, ks_tps, ks_nsc, ks_gscs, ks_gsc, ks_ssc, ks_nro, ks_gros, ks_gro, ks_sro, ks_ntr, ks_gtrs, ks_gtr, ks_str, ks_ncb, ks_none, ks_none, ks_none, ks_usc, ks_uro, ks_utr, ks_reg, ks_none, ks_unreg };
    KSet *s = calloc(1, sizeof *s); if (!s) return NULL; s->vt = com_vtable("ID3DXKeyframedAnimationSet", f, COUNT(f)); s->ref = 1; s->name = strdup(name ? name : ""); s->tps = tps > 0 ? tps : 1; s->play = play; return s;
}
X(keyset) { double t; memcpy(&t, &c->x[1], 8); if (!P(void, 6) || !(t > 0)) return INVALIDCALL; *P(void *, 6) = ks_new(P(char, 0), t, U32(2)); return *P(void *, 6) ? 0 : E_OUTOFMEMORY; } // (tên, nhịp mỗi giây, cách lặp, số chuyển động, số callback, callback, ra)

typedef struct { u32 prio; float weight, speed; double pos; i32 on; } Track;
_Static_assert(sizeof(Track) == 32, "D3DXTRACK_DESC");
typedef struct { u32 id, track, type, trans; double start, len; float from, to; double pos; bool begun; } Ev; // type: 0 tốc độ, 1 trọng số, 2 vị trí, 3 bật tắt, 4 pha trộn hai mức ưu tiên
typedef struct { char *name; float *m, *s, *r, *t; } Out;
typedef struct { u64 vt; _Atomic int ref; u32 mout, mset, mtrk, mev, nout, nset, nev, evid; Out *out; KSet **set; KSet **on; Track *trk; Ev *ev; u32 **map; double now; float blend; bool dirty; } Ctl; // map[track][chuyển động] = đầu ra
#define CT Ctl *a = P(Ctl, 0)
#define TK CT; u32 k = U32(1); if (k >= a->mtrk) return INVALIDCALL
F(cl_qi) { void **o = P(void *, 2); if (!o) return E_INVALIDARG; P(Ctl, 0)->ref++; *o = P(void, 0); return 0; }
F(cl_add) { return (u32)++P(Ctl, 0)->ref; }
F(cl_rel) { CT; int k = --a->ref; if (!k) { for (u32 i = 0; i < a->nout; i++) free(a->out[i].name); for (u32 i = 0; i < a->nset; i++) rel(a->set[i]); for (u32 i = 0; i < a->mtrk; i++) { rel(a->on[i]); free(a->map[i]); } free(a->out); free(a->set); free(a->on); free(a->map); free(a->trk); free(a->ev); free(a); } return (u32)k; }
F(cl_mo) { return P(Ctl, 0)->mout; } F(cl_ms) { return P(Ctl, 0)->mset; } F(cl_mt) { return P(Ctl, 0)->mtrk; } F(cl_me) { return P(Ctl, 0)->mev; } F(cl_ns) { return P(Ctl, 0)->nset; }
static u32 out_put(Ctl *a, const char *n, void *m, void *s, void *r, void *t) { if (!n || !n[0]) return INVALIDCALL; for (u32 i = 0; i < a->nout; i++) if (!strcmp(a->out[i].name, n)) { char *z = a->out[i].name; a->out[i] = (Out){ z, m, s, r, t }; return 0; } if (a->nout >= a->mout) return E_OUTOFMEMORY; a->out[a->nout++] = (Out){ strdup(n), m, s, r, t }; a->dirty = true; return 0; }
F(cl_ro) { return out_put(P(Ctl, 0), P(char, 1), P(void, 2), P(void, 3), P(void, 4), P(void, 5)); }
F(cl_rs) { CT; KSet *s = P(KSet, 1); if (!s) return INVALIDCALL; for (u32 i = 0; i < a->nset; i++) if (a->set[i] == s) return 0; if (a->nset >= a->mset) return E_OUTOFMEMORY; addref(s); a->set[a->nset++] = s; return 0; }
F(cl_us) { CT; for (u32 i = 0; i < a->nset; i++) if (a->set[i] == P(KSet, 1)) { for (u32 k = 0; k < a->mtrk; k++) if (a->on[k] == a->set[i]) { rel(a->on[k]); a->on[k] = NULL; a->trk[k].on = 0; } rel(a->set[i]); memmove(&a->set[i], &a->set[i + 1], (size_t)(--a->nset - i) * 8); return 0; } return INVALIDCALL; }
F(cl_gs) { CT; if (U32(1) >= a->nset || !P(void, 2)) return INVALIDCALL; addref(a->set[U32(1)]); *P(void *, 2) = a->set[U32(1)]; return 0; }
F(cl_gsn) { CT; if (!P(void, 2) || !P(char, 1)) return INVALIDCALL; *P(void *, 2) = NULL; for (u32 i = 0; i < a->nset; i++) { const char *n = a->set[i]->name; if (n && !strcmp(n, P(char, 1))) { addref(a->set[i]); *P(void *, 2) = a->set[i]; return 0; } } return NOTAVAIL; }
static void ev_run(Ctl *a) { for (u32 i = 0; i < a->nev;) { Ev *e = &a->ev[i]; if (a->now < e->start) { i++; continue; } Track *t = e->type < 4 ? &a->trk[e->track] : NULL; float *v = e->type == 0 ? &t->speed : e->type == 1 ? &t->weight : e->type == 4 ? &a->blend : NULL; bool done = !v || a->now >= e->start + e->len; if (!e->begun) { e->begun = true; if (v) e->from = *v; } if (v) { float u = done || e->len <= 0 ? 1 : (float)((a->now - e->start) / e->len); if (e->trans) u = u * u * (3 - 2 * u); *v = e->from + (e->to - e->from) * u; } else if (e->type == 2) t->pos = e->pos; else t->on = e->to != 0; if (done) { memmove(e, e + 1, (size_t)(--a->nev - i) * sizeof(Ev)); } else i++; } }
static void cl_apply(Ctl *a) {
    if (a->dirty) { for (u32 k = 0; k < a->mtrk; k++) { free(a->map[k]); a->map[k] = NULL; } a->dirty = false; }
    typedef struct { float s[3], r[4], t[3], w; } Sum; Sum *z = calloc((size_t)a->nout * 2 + 1, sizeof(Sum)); if (!z) return;
    for (u32 k = 0; k < a->mtrk; k++) { KSet *s = a->on[k]; Track *t = &a->trk[k]; if (!s || !t->on || t->weight <= 0) continue;
        if (!a->map[k]) { if (!(a->map[k] = malloc((size_t)s->n * 4 + 4))) continue; for (u32 i = 0; i < s->n; i++) { a->map[k][i] = ~0u; for (u32 o = 0; o < a->nout; o++) if (!strcmp(a->out[o].name, s->a[i].name)) { a->map[k][i] = o; break; } } }
        double at = k_pos(s, t->pos); for (u32 i = 0; i < s->n; i++) { u32 o = a->map[k][i]; float sc[3], r[4], p[3]; if (o == ~0u || !k_srt(s, i, at, sc, r, p)) continue; Sum *q = &z[o * 2 + (t->prio ? 1 : 0)]; float w = t->weight, u = w / (q->w + w); for (int j = 0; j < 3; j++) { q->s[j] += (sc[j] - q->s[j]) * u; q->t[j] += (p[j] - q->t[j]) * u; } if (q->w == 0) memcpy(q->r, r, 16); else q_slerp(q->r, r, u, q->r); q->w += w; } }
    for (u32 o = 0; o < a->nout; o++) { Sum *lo = &z[o * 2], *hi = lo + 1, *q = hi->w == 0 ? lo : hi; if (q->w == 0) continue; if (lo->w > 0 && hi->w > 0) { float u = a->blend; for (int j = 0; j < 3; j++) { lo->s[j] += (hi->s[j] - lo->s[j]) * u; lo->t[j] += (hi->t[j] - lo->t[j]) * u; } q_slerp(lo->r, hi->r, u, lo->r); q = lo; } Out *d = &a->out[o]; if (d->m) srt_mat(q->s, q->r, q->t, d->m); if (d->s) memcpy(d->s, q->s, 12); if (d->r) memcpy(d->r, q->r, 16); if (d->t) memcpy(d->t, q->t, 12); }
    free(z);
}
F(cl_adv) { CT; double dt; memcpy(&dt, &c->x[1], 8); if (dt < 0) return INVALIDCALL; a->now += dt; ev_run(a); for (u32 k = 0; k < a->mtrk; k++) if (a->trk[k].on) a->trk[k].pos += dt * a->trk[k].speed; cl_apply(a); return 0; }
F(cl_reset) { CT; a->now = 0; return 0; } F(cl_time) { return retd(c, P(Ctl, 0)->now); }
F(cl_sts) { TK; KSet *s = P(KSet, 2); addref(s); rel(a->on[k]); a->on[k] = s; free(a->map[k]); a->map[k] = NULL; return 0; }
F(cl_gts) { TK; if (!P(void, 2)) return INVALIDCALL; addref(a->on[k]); *P(void *, 2) = a->on[k]; return a->on[k] ? 0 : NOTAVAIL; }
F(cl_tp) { TK; a->trk[k].prio = U32(2); return 0; } F(cl_tsp) { TK; a->trk[k].speed = argf(c, 2); return 0; } F(cl_tw) { TK; a->trk[k].weight = argf(c, 2); return 0; } F(cl_tpos) { TK; memcpy(&a->trk[k].pos, &c->x[2], 8); return 0; } F(cl_ten) { TK; a->trk[k].on = I32(2) != 0; return 0; }
F(cl_std) { TK; if (!P(void, 2)) return INVALIDCALL; a->trk[k] = *P(Track, 2); return 0; } F(cl_gtd) { TK; if (!P(void, 2)) return INVALIDCALL; *P(Track, 2) = a->trk[k]; return 0; }
F(cl_spb) { P(Ctl, 0)->blend = argf(c, 1); return 0; } F(cl_gpb) { float v = P(Ctl, 0)->blend; memset(&c->x[0], 0, 16); memcpy(&c->x[0], &v, 4); return 0; }
static u32 ev_put(Ctl *a, Ev e) { if ((e.type < 4 && e.track >= a->mtrk) || a->nev >= a->mev) return 0; e.id = ++a->evid; u32 i = a->nev++; while (i && a->ev[i - 1].start > e.start) { a->ev[i] = a->ev[i - 1]; i--; } a->ev[i] = e; return e.id; }
F(cl_kts) { return ev_put(P(Ctl, 0), (Ev){ .type = 0, .track = U32(1), .to = argf(c, 2), .start = argd(c, 3), .len = argd(c, 4), .trans = U32(5) }); }
F(cl_ktw) { return ev_put(P(Ctl, 0), (Ev){ .type = 1, .track = U32(1), .to = argf(c, 2), .start = argd(c, 3), .len = argd(c, 4), .trans = U32(5) }); }
F(cl_ktp) { return ev_put(P(Ctl, 0), (Ev){ .type = 2, .track = U32(1), .pos = argd(c, 2), .start = argd(c, 3) }); }
F(cl_kte) { return ev_put(P(Ctl, 0), (Ev){ .type = 3, .track = U32(1), .to = U32(2) != 0, .start = argd(c, 3) }); }
F(cl_kpb) { return ev_put(P(Ctl, 0), (Ev){ .type = 4, .to = argf(c, 1), .start = argd(c, 2), .len = argd(c, 3), .trans = U32(4) }); }
static u32 ev_drop(Ctl *a, int how, u32 v) { u32 n = 0, k = 0; for (u32 i = 0; i < a->nev; i++) { Ev *e = &a->ev[i]; if (how == 0 ? e->id == v : how == 1 ? e->type < 4 && e->track == v : e->type == 4) { k++; continue; } a->ev[n++] = *e; } a->nev = n; return k; }
F(cl_ue) { return ev_drop(P(Ctl, 0), 0, U32(1)) ? 0 : INVALIDCALL; } F(cl_uat) { TK; ev_drop(a, 1, k); return 0; } F(cl_uap) { ev_drop(P(Ctl, 0), 2, 0); return 0; }
static u32 ev_look(Ctl *a, u32 track, int type, bool running, u32 after) { bool pass = !after; for (u32 i = 0; i < a->nev; i++) { Ev *e = &a->ev[i]; if (!pass) { pass = e->id == after; continue; } if ((type == 4 ? e->type == 4 : e->type < 4 && e->track == track && (type < 0 || (int)e->type == type)) && e->begun == running) return e->id; } return 0; }
F(cl_ct) { return ev_look(P(Ctl, 0), U32(1), I32(2), true, 0); } F(cl_cp) { return ev_look(P(Ctl, 0), 0, 4, true, 0); } F(cl_nt) { return ev_look(P(Ctl, 0), U32(1), -1, false, U32(2)); } F(cl_np) { return ev_look(P(Ctl, 0), 0, 4, false, U32(1)); }
F(cl_ve) { CT; for (u32 i = 0; i < a->nev; i++) if (a->ev[i].id == U32(1)) return 0; return E_FAIL; }
F(cl_ed) { CT; u8 *o = P(u8, 2); for (u32 i = 0; o && i < a->nev; i++) { Ev *e = &a->ev[i]; if (e->id != U32(1)) continue; memset(o, 0, 40); memcpy(o, &e->type, 4); memcpy(o + 4, &e->track, 4); memcpy(o + 8, &e->start, 8); memcpy(o + 16, &e->len, 8); memcpy(o + 24, &e->trans, 4); if (e->type == 2) memcpy(o + 32, &e->pos, 8); else if (e->type == 3) { u32 v = e->to != 0; memcpy(o + 32, &v, 4); } else memcpy(o + 32, &e->to, 4); return 0; } return INVALIDCALL; }
static Ctl *ctl_new(u32 no, u32 ns, u32 nt, u32 ne);
F(cl_clone) { CT; if (!P(void, 5)) return INVALIDCALL; Ctl *d = ctl_new(U32(1) > a->nout ? U32(1) : a->nout, U32(2) > a->nset ? U32(2) : a->nset, U32(3) > a->mtrk ? U32(3) : a->mtrk, U32(4) > a->nev ? U32(4) : a->nev); *P(void *, 5) = d; if (!d) return E_OUTOFMEMORY; for (u32 i = 0; i < a->nout; i++) out_put(d, a->out[i].name, a->out[i].m, a->out[i].s, a->out[i].r, a->out[i].t); for (u32 i = 0; i < a->nset; i++) { addref(a->set[i]); d->set[d->nset++] = a->set[i]; } for (u32 i = 0; i < a->mtrk; i++) { d->trk[i] = a->trk[i]; addref(a->on[i]); d->on[i] = a->on[i]; } d->now = a->now; d->blend = a->blend; return 0; }
static Ctl *ctl_new(u32 no, u32 ns, u32 nt, u32 ne) {
    static const ApiFn f[] = { cl_qi, cl_add, cl_rel, cl_mo, cl_ms, cl_mt, cl_me, cl_ro, cl_rs, cl_us, cl_ns, cl_gs, cl_gsn, cl_adv, cl_reset, cl_time, cl_sts, cl_gts, cl_tp, cl_tsp, cl_tw, cl_tpos, cl_ten, cl_std, cl_gtd, cl_spb, cl_gpb, cl_kts, cl_ktw, cl_ktp, cl_kte, cl_kpb, cl_ue, cl_uat, cl_uap, cl_ct, cl_cp, cl_nt, cl_np, cl_ve, cl_ed, cl_clone };
    if (no > 1u << 20 || ns > 1u << 16 || nt > 1u << 12 || ne > 1u << 16) return NULL; Ctl *a = calloc(1, sizeof *a); if (!a) return NULL; a->vt = com_vtable("ID3DXAnimationController", f, COUNT(f)); a->ref = 1; a->mout = no; a->mset = ns; a->mtrk = nt; a->mev = ne;
    a->out = calloc(no + 1u, sizeof(Out)); a->set = calloc(ns + 1u, 8); a->on = calloc(nt + 1u, 8); a->map = calloc(nt + 1u, 8); a->trk = calloc(nt + 1u, sizeof(Track)); a->ev = calloc(ne + 1u, sizeof(Ev)); if (!a->out || !a->set || !a->on || !a->map || !a->trk || !a->ev) { free(a->out); free(a->set); free(a->on); free(a->map); free(a->trk); free(a->ev); free(a); return NULL; }
    for (u32 i = 0; i < nt; i++) a->trk[i] = (Track){ 0, 1, 1, 0, 0 }; return a;
}
X(controller) { if (!P(void, 4) || !U32(0) || !U32(1) || !U32(2)) return INVALIDCALL; *P(void *, 4) = ctl_new(U32(0), U32(1), U32(2), U32(3)); return *P(void *, 4) ? 0 : E_OUTOFMEMORY; }

// ---- ID3DXSkinInfo ----
typedef struct { char *name; float m[16]; u32 n, *v; float *w; } Bone;
typedef struct { u64 vt; _Atomic int ref; u32 nv, nb; Bone *b; float least; El el[MAX_EL]; } Skin;
#define SK Skin *s = P(Skin, 0)
#define BN SK; u32 k = U32(1); if (k >= s->nb) return INVALIDCALL
static Skin *skin_new(u32 nv, const El *el, u32 nb);
F(sn_qi) { void **o = P(void *, 2); if (!o) return E_INVALIDARG; P(Skin, 0)->ref++; *o = P(void, 0); return 0; }
F(sn_add) { return (u32)++P(Skin, 0)->ref; }
F(sn_rel) { SK; int k = --s->ref; if (!k) { for (u32 i = 0; i < s->nb; i++) { free(s->b[i].name); free(s->b[i].v); free(s->b[i].w); } free(s->b); free(s); } return (u32)k; }
static u32 bone_put(Bone *b, u32 n, const u32 *v, const float *w) { u32 *q = malloc(((size_t)n + 1) * 4); float *f = malloc(((size_t)n + 1) * 4); if (!q || !f) { free(q); free(f); return E_OUTOFMEMORY; } if (n) { memcpy(q, v, (size_t)n * 4); memcpy(f, w, (size_t)n * 4); } free(b->v); free(b->w); b->v = q; b->w = f; b->n = n; return 0; }
F(sn_sbi) { BN; if (U32(2) && (!P(void, 3) || !P(void, 4))) return INVALIDCALL; return bone_put(&s->b[k], U32(2), P(u32, 3), P(float, 4)); }
F(sn_sbv) { BN; if (U32(2) >= s->b[k].n) return INVALIDCALL; s->b[k].w[U32(2)] = argf(c, 3); return 0; }
F(sn_nbi) { SK; return U32(1) < s->nb ? s->b[U32(1)].n : 0; }
F(sn_gbi) { BN; if (P(void, 2)) memcpy(P(void, 2), s->b[k].v, (size_t)s->b[k].n * 4); if (P(void, 3)) memcpy(P(void, 3), s->b[k].w, (size_t)s->b[k].n * 4); return 0; }
F(sn_gbv) { BN; if (U32(2) >= s->b[k].n) return INVALIDCALL; if (P(float, 3)) *P(float, 3) = s->b[k].w[U32(2)]; if (P(u32, 4)) *P(u32, 4) = s->b[k].v[U32(2)]; return 0; }
static u32 max_infl(const Skin *s) { u8 *n = calloc(1, (size_t)s->nv + 1); u32 m = 0; for (u32 i = 0; n && i < s->nb; i++) for (u32 j = 0; j < s->b[i].n; j++) if (s->b[i].v[j] < s->nv && s->b[i].w[j] > s->least && ++n[s->b[i].v[j]] > m) m = n[s->b[i].v[j]]; free(n); return m; }
F(sn_max) { if (!P(u32, 1)) return INVALIDCALL; *P(u32, 1) = max_infl(P(Skin, 0)); return 0; } F(sn_nb) { return P(Skin, 0)->nb; }
F(sn_find) { BN; if (!P(u32, 3)) return INVALIDCALL; for (u32 i = 0; i < s->b[k].n; i++) if (s->b[k].v[i] == U32(2)) { *P(u32, 3) = i; return 0; } return NOTAVAIL; }
F(sn_bad) { (void)c; return NOTAVAIL; }
F(sn_smin) { P(Skin, 0)->least = argf(c, 1); return 0; } F(sn_gmin) { float v = P(Skin, 0)->least; memset(&c->x[0], 0, 16); memcpy(&c->x[0], &v, 4); return 0; }
F(sn_sn) { BN; free(s->b[k].name); s->b[k].name = P(char, 2) ? strdup(P(char, 2)) : NULL; return 0; } F(sn_gn) { SK; return U32(1) < s->nb ? (u64)s->b[U32(1)].name : 0; }
F(sn_sm) { BN; if (!P(void, 2)) return INVALIDCALL; memcpy(s->b[k].m, P(void, 2), 64); return 0; } F(sn_gm) { SK; return U32(1) < s->nb ? (u64)s->b[U32(1)].m : 0; }
F(sn_clone) { SK; if (!P(void, 1)) return INVALIDCALL; Skin *d = skin_new(s->nv, s->el, s->nb); *P(void *, 1) = d; if (!d) return E_OUTOFMEMORY; for (u32 i = 0; i < s->nb; i++) { d->b[i].name = s->b[i].name ? strdup(s->b[i].name) : NULL; memcpy(d->b[i].m, s->b[i].m, 64); bone_put(&d->b[i], s->b[i].n, s->b[i].v, s->b[i].w); } d->least = s->least; return 0; }
F(sn_remap) { // bảng: đỉnh mới lấy từ đỉnh cũ nào
    SK; u32 n = U32(1); const u32 *m = P(u32, 2); if (!m || n > 1u << 24) return INVALIDCALL; for (u32 i = 0; i < s->nb; i++) { Bone *b = &s->b[i]; float *w = calloc((size_t)s->nv + 1, 4); u32 k = 0; if (!w) return E_OUTOFMEMORY; for (u32 j = 0; j < b->n; j++) if (b->v[j] < s->nv) w[b->v[j]] = b->w[j]; for (u32 j = 0; j < n; j++) if (m[j] < s->nv && w[m[j]] != 0) k++; u32 *v = malloc(((size_t)k + 1) * 4); float *f = malloc(((size_t)k + 1) * 4); if (!v || !f) { free(w); free(v); free(f); return E_OUTOFMEMORY; } k = 0; for (u32 j = 0; j < n; j++) if (m[j] < s->nv && w[m[j]] != 0) { v[k] = j; f[k++] = w[m[j]]; } free(w); free(b->v); free(b->w); b->v = v; b->w = f; b->n = k; } s->nv = n; return 0;
}
F(sn_sfvf) { el_from_fvf(U32(1), P(Skin, 0)->el); return 0; } F(sn_sdec) { if (!P(void, 1)) return INVALIDCALL; memcpy(P(Skin, 0)->el, P(void, 1), (size_t)(el_count(P(El, 1)) + 1) * sizeof(El)); return 0; } F(sn_gfvf) { return fvf_of(P(Skin, 0)->el); } F(sn_gdec) { if (!P(void, 1)) return INVALIDCALL; memcpy(P(void, 1), P(Skin, 0)->el, (size_t)(el_count(P(Skin, 0)->el) + 1) * sizeof(El)); return 0; }
F(sn_update) { // trộn đỉnh trên CPU: (ma trận từng xương, nghịch đảo chuyển vị, đỉnh nguồn, đỉnh đích)
    SK; const float *m = P(float, 1), *it = P(float, 2); const u8 *a = P(u8, 3); u8 *b = P(u8, 4); u32 st = el_stride(s->el); const El *ep = el_find(s->el, 0, 0), *en = el_find(s->el, 3, 0); if (!m || !a || !b || !ep || !st) return INVALIDCALL; V3 *p = calloc((size_t)s->nv + 1, 24); if (!p) return E_OUTOFMEMORY; V3 *n = p + s->nv;
    for (u32 i = 0; i < s->nb; i++) for (u32 j = 0; j < s->b[i].n; j++) { u32 v = s->b[i].v[j]; float w = s->b[i].w[j]; if (v >= s->nv) continue; const u8 *q = a + (size_t)v * st; V4 x = el_get(ep, q); p[v] = add(p[v], mul(m4_pt(m + 16 * i, (V3){ x.x, x.y, x.z }, 1), w)); if (en) { x = el_get(en, q); n[v] = add(n[v], mul(m4_pt((it ? it : m) + 16 * i, (V3){ x.x, x.y, x.z }, 0), w)); } }
    for (u32 v = 0; v < s->nv; v++) { u8 *q = b + (size_t)v * st; if (a != b) memcpy(q, a + (size_t)v * st, st); el_put(ep, q, (V4){ p[v].x, p[v].y, p[v].z, 1 }); if (en) { V3 z = norm(n[v]); el_put(en, q, (V4){ z.x, z.y, z.z, 1 }); } } free(p); return 0;
}
// Đổi sang lưới trộn theo chỉ số: mỗi nhóm mặt dùng tối đa pal xương; đỉnh dùng ở hai nhóm có bảng khác nhau thì tách
static u64 blended(Cpu *c, bool indexed) {
    SK; int o = indexed ? 1 : 0; Mesh *m = P(Mesh, 1); u32 opt = U32(2), pal = indexed ? U32(3) : 0; u32 *aout = P(u32, 4 + o), *fmap = P(u32, 5 + o), *pinf = P(u32, 7 + o), *pn = P(u32, 8 + o); void **vmap = P(void *, 6 + o), **combo = P(void *, 9 + o), **out = P(void *, 10 + o); if (!indexed) return NOTAVAIL;
    if (!m || !out || m->nv != s->nv || !pal) return INVALIDCALL; *out = NULL; u32 inf = max_infl(s); if (inf > 4) inf = 4; if (!inf) inf = 1; if (pal > 256) pal = 256;
    typedef struct { u32 b[4]; float w[4]; } VW; VW *vw = calloc((size_t)m->nv + 1, sizeof(VW)); u32 *ix = ix_all(m), *ord = malloc(((size_t)m->nf + 1) * 4), *group = malloc(((size_t)m->nf + 1) * 4), *slot = malloc(((size_t)s->nb + 1) * 4), *lists = NULL, ng = 0, r = E_OUTOFMEMORY; u32 *nix = malloc(((size_t)m->nf * 3 + 1) * 4), *org = malloc(((size_t)m->nf * 3 + 1) * 4), *og = malloc(((size_t)m->nf * 3 + 1) * 4), *first = NULL, *last = NULL; Mesh *d = NULL;
    if (!vw || !ix || !ord || !group || !slot || !nix || !org || !og) goto end;
    for (u32 i = 0; i < s->nb; i++) for (u32 j = 0; j < s->b[i].n; j++) { u32 v = s->b[i].v[j]; float w = s->b[i].w[j]; if (v >= m->nv || w <= s->least) continue; VW *q = &vw[v]; int k = 0; for (int z = 1; z < 4; z++) if (q->w[z] < q->w[k]) k = z; if (w > q->w[k]) { q->b[k] = i; q->w[k] = w; } } // giữ bốn xương nặng nhất
    for (u32 v = 0; v < m->nv; v++) { VW *q = &vw[v]; for (int a = 0; a < 3; a++) for (int b = a + 1; b < 4; b++) if (q->w[b] > q->w[a]) { float t = q->w[a]; q->w[a] = q->w[b]; q->w[b] = t; u32 e = q->b[a]; q->b[a] = q->b[b]; q->b[b] = e; } float t = q->w[0] + q->w[1] + q->w[2] + q->w[3]; if (t > 0) for (int a = 0; a < 4; a++) q->w[a] /= t; else q->w[0] = 1; }
    for (u32 i = 0; i < m->nf; i++) ord[i] = i; by_at = m->attr; qsort(ord, m->nf, 4, by_attr);
    { u32 at = ~0u, cnt = pal + 1; memset(slot, 0xff, (size_t)s->nb * 4); for (u32 i = 0; i < m->nf; i++) { u32 f = ord[i], need[12], nn = 0; for (u32 k = 0; k < 3; k++) for (u32 z = 0; z < 4; z++) { VW *q = &vw[ix[f * 3 + k]]; if (q->w[z] <= 0 || slot[q->b[z]] != ~0u) continue; u32 e = 0; while (e < nn && need[e] != q->b[z]) e++; if (e == nn) need[nn++] = q->b[z]; }
        if (!ng || m->attr[f] != at || cnt + nn > pal) { at = m->attr[f]; cnt = 0; memset(slot, 0xff, (size_t)s->nb * 4); u32 *q = realloc(lists, (size_t)(ng + 1) * pal * 4); if (!q) goto end; lists = q; memset(lists + (size_t)ng * pal, 0xff, (size_t)pal * 4); ng++; nn = 0; for (u32 k = 0; k < 3; k++) for (u32 z = 0; z < 4; z++) { VW *w = &vw[ix[f * 3 + k]]; if (w->w[z] <= 0) continue; u32 e = 0; while (e < nn && need[e] != w->b[z]) e++; if (e == nn) need[nn++] = w->b[z]; } if (nn > pal) { r = INVALIDCALL; goto end; } }
        for (u32 e = 0; e < nn; e++) { slot[need[e]] = cnt; lists[(size_t)(ng - 1) * pal + cnt++] = need[e]; } group[i] = ng - 1; } }
    u32 nv = 0; first = calloc(ng + 1u, 4); last = malloc(((size_t)m->nv + 1) * 4); if (!first || !last) goto end; { u32 cur = ~0u; for (u32 i = 0; i < m->nf; i++) { if (group[i] != cur) { cur = group[i]; first[cur] = nv; memset(last, 0xff, (size_t)m->nv * 4); } for (u32 k = 0; k < 3; k++) { u32 v = ix[ord[i] * 3 + k]; if (last[v] == ~0u) { last[v] = nv; org[nv] = v; og[nv++] = cur; } nix[i * 3 + k] = last[v]; } } first[ng] = nv; }
    El el[MAX_EL]; { int n = 0; u16 off = 0; for (int i = 0, z = el_count(m->el); i < z; i++) { El e = m->el[i]; if (e.usage == 1 || e.usage == 2) continue; e.off = off; off = (u16)(off + esize[e.type]); el[n++] = e; if (!e.usage && !e.index) { if (inf > 1) { el[n++] = (El){ 0, off, (u8)(inf - 2), 0, 1, 0 }; off = (u16)(off + esize[inf - 2]); } el[n++] = (El){ 0, off, 5, 0, 2, 0 }; off = (u16)(off + 4); } if (n > 60) goto end; } el[n] = EL_END; }
    if (nv > 65535) opt |= M_32; d = mesh_new(m->dev, m->nf, nv, opt & 0xffff, el, &r); if (!d) goto end;
    { const u8 *p = lock(m->vb, 16); u8 *q = p ? lock(d->vb, 0) : NULL; if (!q) { if (p) unlock(m->vb); r = E_FAIL; goto end; } for (int k = 0, z = el_count(el); k < z; k++) { const El *a = &el[k], *b = el_find(m->el, a->usage, a->index); for (u32 i = 0; i < nv; i++) { u8 *w = q + (size_t)i * d->stride + a->off; const VW *g = &vw[org[i]]; if (a->usage == 1 && !a->index) memcpy(w, g->w, esize[a->type]); else if (a->usage == 2 && !a->index) { const u32 *l = lists + (size_t)og[i] * pal; for (int z2 = 0; z2 < 4; z2++) { u32 e = 0; if (g->w[z2] > 0) while (e < pal && l[e] != g->b[z2]) e++; w[z2] = (u8)(e < pal ? e : 0); } } else if (b) memcpy(w, p + (size_t)org[i] * m->stride + b->off, esize[a->type]); } } unlock(d->vb); unlock(m->vb); }
    ix_set(d, nix); for (u32 i = 0; i < m->nf; i++) d->attr[i] = group[i]; free(d->tab); d->tab = calloc(ng, sizeof(ARange)); d->nt = d->tab ? ng : 0; for (u32 i = 0, j; i < m->nf; i = j) { for (j = i; j < m->nf && group[j] == group[i]; j++) ; if (d->tab) d->tab[group[i]] = (ARange){ group[i], i, j - i, first[group[i]], first[group[i] + 1] - first[group[i]] }; }
    if (pinf) *pinf = inf; if (pn) *pn = ng; if (fmap) memcpy(fmap, ord, (size_t)m->nf * 4); if (aout) adj_of(d, aout); if (vmap) { void *b = buffer(nv * 4); if (b) memcpy(buf_at(b), org, (size_t)nv * 4); *vmap = b; }
    if (combo) { u32 z = wow_on ? 24 : 32; void *b = buffer(ng * (z + pal * 4)); u8 *q = buf_at(b); if (q) { memcpy(q + ng * z, lists, (size_t)ng * pal * 4); for (u32 i = 0; i < ng; i++) { u32 h[5] = { m->attr[ord[d->tab ? d->tab[i].face : 0]], d->tab ? d->tab[i].face : 0, d->tab ? d->tab[i].faces : 0, first[i], first[i + 1] - first[i] }; memcpy(q + i * z, h, 20); u64 at = (u64)(q + ng * z + (size_t)i * pal * 4); memcpy(q + i * z + (wow_on ? 20 : 24), &at, wow_on ? 4 : 8); } } *combo = b; }
    *out = d; r = 0;
end:
    free(vw); free(ix); free(ord); free(group); free(slot); free(lists); free(nix); free(org); free(og); free(first); free(last); return r;
}
F(sn_blend) { return blended(c, false); } F(sn_index) { return blended(c, true); }
static Skin *skin_new(u32 nv, const El *el, u32 nb) {
    static const ApiFn f[] = { sn_qi, sn_add, sn_rel, sn_sbi, sn_sbv, sn_nbi, sn_gbi, sn_gbv, sn_max, sn_nb, sn_find, sn_bad, sn_smin, sn_gmin, sn_sn, sn_gn, sn_sm, sn_gm, sn_clone, sn_remap, sn_sfvf, sn_sdec, sn_gfvf, sn_gdec, sn_update, sn_blend, sn_index };
    if (!nv || nv > 1u << 24 || nb > 1u << 16) return NULL; Skin *s = calloc(1, sizeof *s); if (!s) return NULL; s->vt = com_vtable("ID3DXSkinInfo", f, COUNT(f)); s->ref = 1; s->nv = nv; s->nb = nb; s->b = calloc(nb + 1u, sizeof(Bone)); if (!s->b) { free(s); return NULL; } memcpy(s->el, el, (size_t)(el_count(el) + 1) * sizeof(El)); for (u32 i = 0; i < nb; i++) for (int k = 0; k < 16; k += 5) s->b[i].m[k] = 1; return s;
}
X(skin) { if (!P(void, 3) || !P(void, 1)) return INVALIDCALL; *P(void *, 3) = skin_new(U32(0), P(El, 1), U32(2)); return *P(void *, 3) ? 0 : INVALIDCALL; }
X(skin_fvf) { El e[MAX_EL]; if (!P(void, 3)) return INVALIDCALL; el_from_fvf(U32(1), e); *P(void *, 3) = skin_new(U32(0), e, U32(2)); return *P(void *, 3) ? 0 : INVALIDCALL; }

// ---- D3DXFRAME: struct do chương trình cấp, nên bố cục theo chương trình ----
enum { FR_NAME, FR_MTX, FR_MESH, FR_NEXT, FR_KID }; static const u8 fr_off[2][5] = { { 0, 8, 72, 80, 88 }, { 0, 4, 68, 72, 76 } };
static u64 fr_get(u64 f, int k) { u64 v = 0; memcpy(&v, (u8 *)f + fr_off[wow_on][k], wow_on ? 4 : 8); return v; }
static void fr_set(u64 f, int k, u64 v) { memcpy((u8 *)f + fr_off[wow_on][k], &v, wow_on ? 4 : 8); }
u32 wow_wrap_named(u64 real, const char *iface); u32 wow_ptr32(u64 v);
static u32 alloc_call(Cpu *c, void *al, int slot, int n, const u64 *v) { // ID3DXAllocateHierarchy không có IUnknown: 0 CreateFrame, 1 CreateMeshContainer, 2 DestroyFrame, 3 DestroyMeshContainer
    if (!wow_on) return (u32)com_call(al, slot, n, v);
    u32 at = wow_ptr32((u64)al), fn = ((u32 *)(u64)*(u32 *)(u64)at)[slot]; u64 a[12] = { at }; memcpy(a + 1, v, (size_t)n * 8); return (u32)wow_call(c, fn, n + 1, a);
}
static u32 make_frame(Cpu *c, const XFrame *x, u32 opt, void *dev, void *al, u64 *out) {
    u64 *cell = calloc(1, 16), f; char *name = strdup(x->name); if (!cell || !name) return E_OUTOFMEMORY; u32 r = alloc_call(c, al, 0, 2, (u64[]){ x->name[0] ? (u64)name : 0, (u64)cell }); f = *cell; free(cell); free(name); if ((i32)r < 0) return r; if (!f) return E_FAIL; *out = f;
    memcpy((u8 *)f + fr_off[wow_on][FR_MTX], x->m, 64); fr_set(f, FR_KID, 0); fr_set(f, FR_NEXT, 0); fr_set(f, FR_MESH, 0); u64 prev = 0;
    for (u32 i = 0; i < x->nmesh; i++) {
        XMesh *xm = x->mesh[i]; float one[1][16] = { { 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1 } }; XList l = { &xm, 1, one }; Mesh *m = NULL; XMat *ml = NULL; u32 nm = 0, *org = NULL; if (x_build(&l, dev, opt, &m, &ml, &nm, &org)) continue;
        Skin *sk = NULL; if (xm->nbone && (sk = skin_new(m->nv, m->el, xm->nbone))) { float *w = calloc((size_t)xm->nv + 1, 4); u32 *v2 = malloc(((size_t)m->nv + 1) * 4); float *w2 = malloc(((size_t)m->nv + 1) * 4); for (u32 k = 0; w && v2 && w2 && k < xm->nbone; k++) { const XBone *b = &xm->bone[k]; memset(w, 0, ((size_t)xm->nv + 1) * 4); for (u32 j = 0; j < b->n; j++) w[b->v[j]] = b->w[j]; u32 n = 0; for (u32 j = 0; j < m->nv; j++) if (org[j] < xm->nv && w[org[j]] != 0) { v2[n] = j; w2[n++] = w[org[j]]; } bone_put(&sk->b[k], n, v2, w2); sk->b[k].name = strdup(b->bone); memcpy(sk->b[k].m, b->m, 64); } free(w); free(v2); free(w2); }
        void *mb = mat_buffer(ml, nm); u32 ez = wow_on ? 12 : 24, *adj = malloc((size_t)m->nf * 12 + 4); u8 *eff = calloc(nm + 1u, ez); u64 *cont = calloc(1, 16), *md = calloc(1, 16); name = strdup(xm->name); // D3DXMESHDATA { kiểu, đối tượng }
        if (mb && adj && eff && cont && md && name) { adj_of(m, adj); *(u32 *)(void *)md = 1; if (wow_on) ((u32 *)(void *)md)[1] = wow_wrap_named((u64)m, "ID3DXMesh"); else md[1] = (u64)m;
            r = alloc_call(c, al, 1, 8, (u64[]){ name[0] ? (u64)name : 0, (u64)md, (u64)buf_at(mb), (u64)eff, nm, (u64)adj, !sk ? 0 : wow_on ? wow_wrap_named((u64)sk, "ID3DXSkinInfo") : (u64)sk, (u64)cont }); if ((i32)r >= 0 && *cont) { u64 q = *cont; if (!prev) fr_set(f, FR_MESH, q); else memcpy((u8 *)prev + (wow_on ? 32 : 64), &q, wow_on ? 4 : 8); prev = q; } }
        rel(mb); free(adj); free(eff); free(cont); free(md); free(name); free(ml); free(org); if (sk) CALL0(sk, 2); CALL0(m, 2); if ((i32)r < 0) return r;
    }
    prev = 0; for (u32 i = 0; i < x->nkid; i++) { u64 k = 0; r = make_frame(c, x->kid[i], opt, dev, al, &k); if (k) { if (prev) fr_set(prev, FR_NEXT, k); else fr_set(f, FR_KID, k); prev = k; } if ((i32)r < 0) return r; }
    return 0;
}
static void named(u64 f, Ctl *a, u32 *n, int depth) { for (; f && depth < 1024; f = fr_get(f, FR_NEXT)) { const char *s = (const char *)fr_get(f, FR_NAME); if (s && s[0]) { ++*n; if (a) out_put(a, s, (u8 *)f + fr_off[wow_on][FR_MTX], NULL, NULL, NULL); } named(fr_get(f, FR_KID), a, n, depth + 1); if (!depth) break; } }
static u32 frames_free(Cpu *c, u64 f, void *al) { while (f) { u64 next = fr_get(f, FR_NEXT); frames_free(c, fr_get(f, FR_KID), al); for (u64 m = fr_get(f, FR_MESH), z; m; m = z) { z = 0; memcpy(&z, (u8 *)m + (wow_on ? 32 : 64), wow_on ? 4 : 8); alloc_call(c, al, 3, 1, &m); } alloc_call(c, al, 2, 1, &f); f = next; } return 0; }
static u32 hierarchy(Cpu *c, const u8 *p, size_t n, u32 opt, void *dev, void *al, void **root, void **ctl) {
    if (root) *root = NULL; if (ctl) *ctl = NULL; if (!dev || !al || !root) return INVALIDCALL; XFile x; u32 r = x_read(p, n, &x); if (r) return r; u64 f = 0; const XFrame *top = !x.root.nmesh && x.root.nkid == 1 ? x.root.kid[0] : &x.root;
    if (!top->nmesh && !top->nkid && top == &x.root && !x.nset) { x_free(&x); return BADDATA; }
    if (top->nmesh || top->nkid || top != &x.root) r = make_frame(c, top, opt, dev, al, &f); if ((i32)r < 0) { frames_free(c, f, al); x_free(&x); return r; } *root = (void *)f;
    if (ctl && x.nset) { u32 no = 0; named(f, NULL, &no, 0); Ctl *a = ctl_new(no ? no : 1, x.nset, 2, 30); for (u32 i = 0; a && i < x.nset; i++) { KSet *s = ks_new(x.set[i].name, x.ticks, 0); if (!s) break; float last = 0; for (u32 k = 0; k < x.set[i].n; k++) { XAnim *q = &x.set[i].a[k]; for (u32 j = 0; j < q->nr; j++) last = fmaxf(last, q->r[j].t); for (u32 j = 0; j < q->ns; j++) last = fmaxf(last, q->s[j].t); for (u32 j = 0; j < q->np; j++) last = fmaxf(last, q->p[j].t); } s->a = x.set[i].a; s->n = x.set[i].n; x.set[i].a = NULL; x.set[i].n = 0; s->period = last / s->tps; a->set[a->nset++] = s; } if (a) { named(f, a, &no, 0); if (a->nset) { a->on[0] = a->set[a->nset - 1]; addref(a->on[0]); a->trk[0].on = 1; } } *ctl = a; }
    x_free(&x); return 0;
}
static u64 hier_file(Cpu *c, bool w) { size_t n = 0; u8 *p = file_bytes(arg(c, 0), w, &n); if (!p) return 0x80070002u; u32 r = hierarchy(c, p, n, U32(1), P(void, 2), P(void, 3), P(void *, 5), P(void *, 6)); free(p); return r; }
X(hfa) { return hier_file(c, false); }
X(hfw) { return hier_file(c, true); }
X(hmem) { return hierarchy(c, P(u8, 0), U32(1), U32(2), P(void, 3), P(void, 4), P(void *, 6), P(void *, 7)); }
X(fdestroy) { return arg(c, 0) && P(void, 1) ? frames_free(c, arg(c, 0), P(void, 1)) : INVALIDCALL; }
static u64 ffind(u64 f, const char *n) { for (; f; f = fr_get(f, FR_NEXT)) { const char *s = (const char *)fr_get(f, FR_NAME); if (s && n && !strcmp(s, n)) return f; u64 k = ffind(fr_get(f, FR_KID), n); if (k) return k; } return 0; }
X(ffind) { return ffind(arg(c, 0), P(char, 1)); }
X(fappend) { u64 f = arg(c, 0), k; if (!f || !arg(c, 1)) return INVALIDCALL; k = fr_get(f, FR_KID); if (!k) { fr_set(f, FR_KID, arg(c, 1)); return 0; } while (fr_get(k, FR_NEXT)) k = fr_get(k, FR_NEXT); fr_set(k, FR_NEXT, arg(c, 1)); return 0; }
X(fnum) { u32 n = 0; named(arg(c, 0), NULL, &n, 0); return n; }
X(freg) { u32 n = 0; if (!arg(c, 0) || !P(void, 1)) return INVALIDCALL; named(arg(c, 0), P(Ctl, 1), &n, 0); return 0; }
