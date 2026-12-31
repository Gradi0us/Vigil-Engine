// opengl32.dll của engine: OpenGL 1.1 tới 3.3 (core và compatibility) trên máy vẽ d3d_gfx.c.
// Mọi ảnh, kể cả ảnh cửa sổ, nằm trong bộ nhớ theo đúng OpenGL: hàng 0 là đáy. Chỉ lúc đưa ra màn hình mới lật lại, nên glReadPixels, FBO, gl_FragCoord không cần xử lý riêng.
// Hàm 1.1 xuất từ dll "opengl32"; hàm mở rộng nằm ở tên giả "vigl", chỉ lấy được qua wglGetProcAddress.
#include "metric_api.h"
#include "gl_slang.h"
#include "gl_fmt.h"
#include "toi_uu.h"
#include <math.h>
#include <stdatomic.h>
#include <time.h>
#pragma GCC diagnostic ignored "-Wmisleading-indentation"
#define MIN(a, b) ((a) < (b) ? (a) : (b))
#define MAX(a, b) ((a) > (b) ? (a) : (b))
u32 gdi_dc_window(u64 dc); bool gdi_dc_pixels(u64 dc, int *w, int *h, const u32 *px);

enum { A_POS = 16, A_NORMAL, A_COLOR, A_SEC, A_FOG, A_EDGE, A_TEX = 24, NATT = 32, NUNIT = 48 }; // 0..15: thuộc tính đánh số; 16 trở lên: kiểu cũ
typedef struct { u32 name; u8 *data; u64 size; GBuf *g; u32 use; u64 lo, hi; bool dyn, mapped, gpu; u32 ver; u64 map_off, map_len; u32 map_acc; } Buf; // data: bản CPU, luôn đúng trừ khi gpu; [lo, hi) chưa đưa lên GPU
typedef struct { u32 w, h, d; const GlFmt *f; u8 *px; bool def; } Lv;
typedef struct { GView *v; int lv, layer; } RView;
typedef struct { float border[4], lod_min, lod_max, bias, aniso; u32 min, mag, s, t, r, cmp_mode, cmp; } Smp;
typedef struct { u32 name; Smp s; } SmpObj;
typedef struct { u32 name, target; Lv lv[16]; GTex *g; bool dirty, automip, bc_soft; int base, max, mips, samples; bool immut; float prio; u8 swz[4]; u32 depth_mode; Smp s; GView *view; RView *rv; int nrv; Buf *buf; u32 vk_w, vk_h, vk_d; const GlFmt *vkf; } Tex;
typedef struct { bool on, norm, integer; int size; u32 type, stride, div; u64 ptr; Buf *buf; } Arr;
typedef struct { u32 name; Arr a[NATT]; Buf *ibo; } Vao;
typedef struct { Tex *t; int level, layer; } Att;
typedef struct { u32 name; Att c[8], z, s; u32 draw[8]; int ndraw; u32 read; u32 w, h; } Fbo;
typedef struct { u32 name, type; char *src; size_t n; GUnit u; bool compiled, del; int refs; } Sh;
typedef struct { char *name; GTy *t; int n, off, loc, stride; i32 *samp; u32 glt; bool gl; struct { u8 st, reg; } at[3]; int nat; } Uni;
typedef struct { const char *name; int bind, size, reg[3], count; GTy *t; bool ssbo; } UBlk;
typedef struct { char *name; int loc; } Bnd;
typedef struct { char *name; int loc, slots; GTy *t; } VLoc;
typedef struct { int alpha; bool flat; GShader *s; } Var;
typedef struct { u32 name; Sh *sh[8]; int nsh; bool linked, del, flat, frag_color; char *log; Uni *u; int nu, *locs, nlocs; UBlk *b; int nb; Bnd *ab, *fb; int nab, nfb; VLoc *vl; int nvl; int asrc[32], abase[32]; Sh *st[3]; GUnit us[3]; bool own[3];
    GShader *vs, *gs; Var fs[12]; int nfs; u8 *data; u32 size, ver, ffver, stipv; bool uses_gl; char **xv; int nxv; u32 xmode; int attr_n; struct { char name[64]; GTy *t; int loc; } attr[32]; int stage_now; Buf ubuf; u64 upl_off; GBuf *upl; u32 upl_ver; } Prog;
typedef struct { u32 name, target; GQuery *q; bool active, ended, done; u64 val; } Qry;
typedef struct { void **p; int n; u32 next; } Names;
typedef struct { int refs; Names tex, buf, smp, prog, rbo, list; Tex *def[12]; } Share;
typedef struct { float m[32][16]; int n; } Stk;
typedef struct { float amb[4], dif[4], spec[4], pos[4], dir[3], exp, cut, att[3]; } Light;
typedef struct { float amb[4], dif[4], spec[4], emi[4], shin; } Mat;
typedef struct { u32 mode, csrc[3], asrc[3], cop[3], aop[3], crgb, ca; float color[4], rgbs, as; u32 gen; u32 gmode[4]; float obj[4][4], eye[4][4]; bool on[4]; } Env; // on: 1D 2D 3D CUBE
typedef struct Node Node;
typedef struct { u8 key[256]; Prog *p; } FFP;
typedef struct { int a,b,n; double range[4], *points; bool on; } LegacyMap;
static int map_index(u32 p);
typedef struct { u32 lstip, lrep, lcount, pmb, hint[8]; float ps[4], pb[4], zs, zb; int ish, iof; bool mapc, maps; float zx, zy; float rwin[4], rcol[4], rsec[4], rtex[8][4], rdist; bool rok; } Leg; // pmb: glPolygonMode mặt sau; ps, pb: glPixelTransfer; r*: vị trí raster
typedef struct GL {
    Leg leg; bool xf, softing, lines_; int soft_sum; struct { float *v; int n; } pmap[10]; u32 pmap_n[10]; Tex *pix; Prog *ppix, *pdep, *psten, *pclr; Lv proxy[7][16];
    u32 rmode, *sel; int sel_n, sel_at, hits, names, name[64]; bool sel_over, hit; float hz[2]; float *fbk; int fbk_n, fbk_at; u32 fbk_ty; bool fbk_over; void *sbuf; int sbn, sbc; u8 sbk; int fmt; u64 mdc; bool fronted; struct GL *next_live; _Atomic bool busy;
    LegacyMap maps[18];
    double grid[2][2][2];
    float *acc,acc_clear[4]; u32 aw,ah;
    u64 index_ptr; u32 index_stride,index_type; u8 stipple[128]; u32 stipv,imask,gseg[2][2]; float cidx,iclear;
    Dev *d; GCtx *g; Share *sh; u64 hwnd; Swap *swap; int major, minor, profile, samples, interval; u32 err;
    GTex *col, *dep, *back; GView *vcol, *vdep, *vback; u32 w, h; bool sized;
    Buf *bind[16]; struct { Buf *b; u64 off, size; } ub[84], xb[4], sb[16]; Tex *unit[NUNIT][12]; SmpObj *smp[NUNIT]; int act, cact; Vao *vao, vao0; Names vaos, fbos, qrys; Fbo *dfb, *rfb, fb0; Tex *rb; Prog *prog;
    float cur[NATT][4]; u8 curi[NATT]; float clear[4], cz; int cs; float vp[4]; double zr[2]; int sc[4]; u32 en; bool blend[8]; u8 mask[8][4]; bool zmask; struct { u32 s, d, sa, da, op, opa; } bl[8]; float bc[4]; u32 zfunc, cull, front, pmode, prov, lop; float poff[3], lw, psz;
    struct { u32 func, ref, rm, wm, sf, zf, zp; } st[2]; u32 restart; int pack[8], unpack[8]; bool xon, xpause; u32 xprim; Prog *xprog; bool xfresh; u32 hint;
    GBuf *stm; u64 stm_at, stm_size; struct { u64 h; VkSamplerCreateInfo i; float b[4]; GSamp *s; } sc_[128]; int nsc; Prog *flip; GSamp *sflip;
    Stk mv, pj, tx[8]; u32 mm; u32 ffver; Light li[8]; Mat mat[2]; float lamb[4]; bool lview, ltwo; u32 lsep, cmat_f, cmat_m, shade; u32 fogm; float fogc[4], fogd, fogs, foge; u32 afunc; float aref; double clip[8][4]; u32 lights, clips; Env env[8]; FFP *ffp; int nffp; u32 fogsrc;
    bool in, anorm; u32 prim; float *im; int im_n, im_cap, im_st; u32 im_mask; u32 list, lmode, lbase; Node *lhead, *ltail; u32 ltouch; int ldepth; struct { u32 mask; void *p; } push[16], cpush[16]; int npush, ncpush; double tick; u64 frames;
} GL;
enum { E_BLEND = 1, E_CULL = 2, E_DEPTH = 4, E_STENCIL = 8, E_SCISSOR = 16, E_POFF = 32, E_DITHER = 64, E_MSAA = 128, E_A2C = 256, E_LOGIC = 512, E_RESTART = 1024, E_SRGB = 2048, E_CLAMP = 4096, E_PSIZE = 8192, E_ALPHA = 1 << 14, E_LIGHT = 1 << 15, E_FOG = 1 << 16, E_CMAT = 1 << 17, E_NORM = 1 << 18, E_RESC = 1 << 19, E_SMOOTHL = 1 << 20, E_SMOOTHP = 1 << 21, E_STIPL = 1 << 22, E_STIPP = 1 << 23, E_CSUM = 1 << 24, E_RDISC = 1 << 25, E_RESTARTF = 1 << 26, E_SEAM = 1 << 27, E_SPRITE = 1 << 28, E_PSMOOTH = 1 << 29 };
static __thread GL *cur; static float sat(float v); static pthread_mutex_t gl_mu = PTHREAD_MUTEX_INITIALIZER; static _Atomic bool many; static _Atomic int live;
static void err(GL *g, u32 e) { if (!g->err) g->err = e; }
static bool record(GL *g, Cpu *c, ApiFn fn);
#define LV(n, i, bytes) DEF_(n, if (g->list && record_v(g, c, n, i, (size_t)(bytes))) return 0;, OUTSIDE_)
#define LVI(n, i, bytes) DEF_(n, if (g->list && record_v(g, c, n, i, (size_t)(bytes))) return 0;, )
static bool record_v(GL *g, Cpu *c, ApiFn fn, int arg_, size_t bytes);
// Giữa glBegin và glEnd chỉ được gọi hàm về đỉnh: G, L báo GL_INVALID_OPERATION, còn GI, LI thì cho qua. L, LI ghi được vào display list.
#define RUN_(n) if (many) { pthread_mutex_lock(&gl_mu); u64 r = b_##n(c, g); pthread_mutex_unlock(&gl_mu); return r; } return b_##n(c, g);
#define OUTSIDE_ if (__builtin_expect(g->in, 0)) { err(g, 0x502); return 0; }
#define DEF_(n, rec, chk) static u64 b_##n(Cpu *c, GL *g); static u64 n(Cpu *c) { GL *g = cur; if (!g) return 0; rec chk RUN_(n) } static u64 b_##n(Cpu *c __attribute__((unused)), GL *g __attribute__((unused)))
#define G(n) DEF_(n, , OUTSIDE_)
#define GI(n) DEF_(n, , )
#define L(n) DEF_(n, if (g->list && record(g, c, n)) return 0;, OUTSIDE_)
#define LI(n) DEF_(n, if (g->list && record(g, c, n)) return 0;, )
#define CHK(ok, e) if (!(ok)) { err(g, e); return 0; }
static bool among(u32 v, const u16 *a, size_t n) { for (size_t k = 0; k < n; k++) if (a[k] == v) return true; return false; }
#define AMONG(v, ...) among(v, (const u16[]){ __VA_ARGS__ }, sizeof((const u16[]){ __VA_ARGS__ }) / 2)

// ======== tên đối tượng ========
static void *nm_get(const Names *n, u32 i) { return i && i < (u32)n->n ? n->p[i] : NULL; }
static bool nm_set(Names *n, u32 i, void *p) { if (i >= 1u << 22) return false; if (i >= (u32)n->n) { int c = MAX(64, (int)i + 1 + n->n / 2); void **q = realloc(n->p, (size_t)c * sizeof *q); if (!q) return false; memset(q + n->n, 0, (size_t)(c - n->n) * sizeof *q); n->p = q; n->n = c; } n->p[i] = p; if (p && i >= n->next) n->next = i + 1; return true; }
static u32 nm_new(Names *n) { if (!n->next) n->next = 1; return n->next++; }
static void gen(Cpu *c, Names *n) { if (I32(0) < 0) { err(cur, 0x501); return; } u32 *o = P(u32, 1); for (int k = 0; k < I32(0); k++) o[k] = nm_new(n); }

// ======== buffer ========
static Buf *buf_get(GL *g, u32 i) { if (!i) return NULL; Buf *b = nm_get(&g->sh->buf, i); if (!b && (b = calloc(1, sizeof *b))) { b->name = i; if (!nm_set(&g->sh->buf, i, b)) { free(b); return NULL; } } return b; }
static int bt(u32 t) { static const u32 k[] = { 0x8892, 0x8893, 0x8A11, 0x88EB, 0x88EC, 0x8C8E, 0x8C2A, 0x8F36, 0x8F37, 0x8F3F, 0x90D2, 0x90EE, 0x9192, 0x92C0 }; for (int j = 0; j < 14; j++) if (k[j] == t) return j; return -1; } // 0 ARRAY, 1 ELEMENT, 2 UNIFORM, 3 PACK, 4 UNPACK, 5 XFB, 6 TEXBUF, 7 COPY_R, 8 COPY_W, 9 INDIRECT, 10 SSBO
static Buf *bt_buf(GL *g, u32 t) { int k = bt(t); if (k < 0) { err(g, 0x500); return NULL; } Buf *b = k == 1 ? g->vao->ibo : g->bind[k]; if (!b) err(g, 0x502); return b; }
static void buf_cpu(GL *g, Buf *b) { if (!b->gpu || !b->g) return; b->gpu = false; GBuf *t = gbuf_new(g->d, b->size, 0, G_STAGING, NULL); void *p; if (!t) return; gfx_copy_buf(g->g, t, 0, b->g, 0, b->size); if (gfx_map_buf(g->g, t, 0, false, &p)) { memcpy(b->data, p, b->size); gfx_unmap_buf(g->g, t); } gbuf_free(t); }
static void buf_mark(Buf *b, u64 lo, u64 n) { if (!n) return; if (b->lo == b->hi) { b->lo = lo; b->hi = lo + n; } else { b->lo = MIN(b->lo, lo); b->hi = MAX(b->hi, lo + n); } b->ver++; }
static GBuf *buf_gpu(GL *g, Buf *b, u32 use) {
    if (!b || !b->size) return NULL;
    if (b->g && ((b->use & use) != use || gbuf_size(b->g) != b->size)) { buf_cpu(g, b); gbuf_free(b->g); b->g = NULL; }
    if (!b->g) { b->use |= use; b->g = gbuf_new(g->d, b->size, b->use, b->dyn ? G_DYNAMIC : G_DEFAULT, b->data); b->lo = b->hi = 0; }
    else if (b->hi > b->lo) { gfx_update_buf(g->g, b->g, b->lo, b->hi - b->lo, b->data + b->lo); b->lo = b->hi = 0; } return b->g;
}
static void buf_data(GL *g, Buf *b, u64 n, const void *p, u32 usage) {
    if (n > 1ull << 31) { err(g, 0x505); return; } bool dyn = usage != 0x88E4 && usage != 0x88E5 && usage != 0x88E6; if (n != b->size || dyn != b->dyn) { u8 *q = realloc(b->data, n + 16); if (!q) { err(g, 0x505); return; } b->data = q; if (b->g) gbuf_free(b->g); b->g = NULL; b->size = n; b->dyn = dyn; }
    b->mapped = b->gpu = false; b->lo = b->hi = 0; if (p) { memcpy(b->data, p, n); } b->ver++; if (b->g && p) buf_mark(b, 0, n);
}
G(glGenBuffers) { gen(c, &g->sh->buf); return 0; }
static void unbind_buf(GL *g, Buf *b) { for (int k = 0; k < 16; k++) if (g->bind[k] == b) g->bind[k] = NULL; for (int k = 0; k < 84; k++) if (g->ub[k].b == b) g->ub[k].b = NULL; for (int k = 0; k < 4; k++) if (g->xb[k].b == b) g->xb[k].b = NULL; for (int j = -1; j < g->vaos.n; j++) { Vao *v = j < 0 ? &g->vao0 : g->vaos.p[j]; if (!v) continue; if (v->ibo == b) v->ibo = NULL; for (int k = 0; k < NATT; k++) if (v->a[k].buf == b) { v->a[k].buf = NULL; v->a[k].ptr = 0; v->a[k].on = false; } } }
G(glDeleteBuffers) { const u32 *n = P(u32, 1); CHK(I32(0) >= 0, 0x501) for (int k = 0; k < I32(0); k++) { Buf *b = nm_get(&g->sh->buf, n[k]); if (!b) continue; unbind_buf(g, b); nm_set(&g->sh->buf, n[k], NULL); if (b->g) gbuf_free(b->g); free(b->data); free(b); } return 0; }
G(glIsBuffer) { return nm_get(&g->sh->buf, U32(0)) != NULL; }
G(glBindBuffer) { int k = bt(U32(0)); if (k < 0) { err(g, 0x500); return 0; } Buf *b = buf_get(g, U32(1)); if (k == 1) g->vao->ibo = b; else g->bind[k] = b; return 0; }
static void bind_range(GL *g, u32 t, u32 i, u32 n, u64 off, u64 size) { Buf *b = buf_get(g, n); if (t == 0x8A11 && i < 84) { g->ub[i].b = b; g->ub[i].off = off; g->ub[i].size = size; g->bind[2] = b; } else if (t == 0x8C8E && i < 4) { g->xb[i].b = b; g->xb[i].off = off; g->xb[i].size = size; g->bind[5] = b; } else if (t == 0x90D2 && i < 16) { g->sb[i].b = b; g->sb[i].off = off; g->sb[i].size = size; g->bind[10] = b; } else err(g, 0x501); }
G(glBindBufferBase) { bind_range(g, U32(0), U32(1), U32(2), 0, 0); return 0; }
G(glBindBufferRange) { bind_range(g, U32(0), U32(1), U32(2), arg(c, 3), arg(c, 4)); return 0; }
G(glBufferData) { Buf *b = bt_buf(g, U32(0)); if (b) buf_data(g, b, arg(c, 1), P(void, 2), U32(3)); return 0; }
G(glBufferSubData) { Buf *b = bt_buf(g, U32(0)); u64 o = arg(c, 1), n = arg(c, 2); if (!b) return 0; if (o > b->size || n > b->size - o) { err(g, 0x501); return 0; } buf_cpu(g, b); if (n) memcpy(b->data + o, P(void, 3), n); buf_mark(b, o, n); return 0; }
G(glGetBufferSubData) { Buf *b = bt_buf(g, U32(0)); u64 o = arg(c, 1), n = arg(c, 2); if (!b) return 0; if (o > b->size || n > b->size - o) { err(g, 0x501); return 0; } buf_cpu(g, b); memcpy(P(void, 3), b->data + o, n); return 0; }
G(glCopyBufferSubData) { Buf *a = bt_buf(g, U32(0)), *b = bt_buf(g, U32(1)); u64 ro = arg(c, 2), wo = arg(c, 3), n = arg(c, 4); if (!a || !b) return 0; if (ro > a->size || n > a->size - ro || wo > b->size || n > b->size - wo) { err(g, 0x501); return 0; } buf_cpu(g, a); buf_cpu(g, b); memmove(b->data + wo, a->data + ro, n); buf_mark(b, wo, n); return 0; }
static u64 map_buf(GL *g, Buf *b, u64 o, u64 n, u32 acc) { if (!b) return 0; if (o > b->size || n > b->size - o || b->mapped) { err(g, b->mapped ? 0x502 : 0x501); return 0; } if (!(acc & 0xC)) buf_cpu(g, b); b->gpu = false; b->mapped = true; b->map_off = o; b->map_len = n; b->map_acc = acc; return (u64)(b->data + o); }
G(glMapBuffer) { Buf *b = bt_buf(g, U32(0)); u32 a = U32(1); return b ? map_buf(g, b, 0, b->size, a == 0x88B8 ? 1 : a == 0x88B9 ? 2 : 3) : 0; }
G(glMapBufferRange) { return map_buf(g, bt_buf(g, U32(0)), arg(c, 1), arg(c, 2), U32(3)); }
G(glFlushMappedBufferRange) { Buf *b = bt_buf(g, U32(0)); if (b && b->mapped) buf_mark(b, b->map_off + arg(c, 1), MIN(arg(c, 2), b->map_len)); return 0; }
G(glUnmapBuffer) { Buf *b = bt_buf(g, U32(0)); if (!b) return 0; if (!b->mapped) { err(g, 0x502); return 0; } b->mapped = false; if ((b->map_acc & 2) && !(b->map_acc & 0x10)) buf_mark(b, b->map_off, b->map_len); return 1; }
G(glGetBufferParameteriv) { Buf *b = bt_buf(g, U32(0)); if (!b) return 0; u32 p = U32(1); *P(i32, 2) = p == 0x8764 ? (i32)b->size : p == 0x8765 ? b->dyn ? 0x88E8 : 0x88E4 : p == 0x88BC ? b->mapped : p == 0x88BB ? 0x88BA : 0; return 0; }
G(glGetBufferPointerv) { Buf *b = bt_buf(g, U32(0)); *P(u64, 2) = b && b->mapped ? (u64)(b->data + b->map_off) : 0; return 0; }
static u8 *stream(GL *g, u64 n, u32 align, u64 *off) { // vùng ghi nối tiếp cho dữ liệu dùng một lần: đỉnh từ bộ nhớ chương trình, uniform, chỉ số
    g->stm_at = (g->stm_at + align - 1) / align * align; if (!g->stm || g->stm_at + n > g->stm_size) { if (g->stm) gbuf_free(g->stm); g->stm_size = MAX(n + 256, 4ull << 20); g->stm_at = 0; g->stm = gbuf_new(g->d, g->stm_size, G_VERTEX | G_INDEX | G_CONST, G_DYNAMIC, NULL); if (!g->stm) return NULL; }
    void *p; if (!gfx_map_buf(g->g, g->stm, 4, false, &p)) return NULL; *off = g->stm_at; g->stm_at += n; return (u8 *)p + *off;
}
static void stream_end(GL *g) { gfx_unmap_buf(g->g, g->stm); }

// ======== ảnh ========
static int tt(u32 t) { switch (t) { case 0x0DE0: case 0x8063: return 0; case 0x0DE1: case 0x8064: return 1; case 0x806F: case 0x8070: return 2; case 0x8513: case 0x851B: return 3; case 0x8C18: case 0x8C19: return 4; case 0x8C1A: case 0x8C1B: return 5; case 0x84F5: case 0x84F7: return 6; case 0x8C2A: return 7; case 0x9100: case 0x9101: return 8; case 0x9102: case 0x9103: return 9; case 0x9009: return 10; default: return t >= 0x8515 && t <= 0x851A ? 3 : -1; } }
static void smp_def(Smp *s, u32 t) { *s = (Smp){ .lod_min = -1000, .lod_max = 1000, .aniso = 1, .min = t == 0x84F5 ? 0x2601 : 0x2702, .mag = 0x2601, .s = t == 0x84F5 ? 0x812F : 0x2901, .t = t == 0x84F5 ? 0x812F : 0x2901, .r = 0x2901, .cmp = 0x203 }; }
static Tex *tex_new(u32 name, u32 target) { Tex *t = calloc(1, sizeof *t); if (!t) return NULL; t->name = name; t->target = target; t->max = 1000; for (int k = 0; k < 4; k++) t->swz[k] = (u8)k; t->depth_mode = 0x1909; t->prio = 1; smp_def(&t->s, target); return t; }
static Tex *tex_def(GL *g, int k) { static const u32 tg[] = { 0x0DE0, 0x0DE1, 0x806F, 0x8513, 0x8C18, 0x8C1A, 0x84F5, 0x8C2A, 0x9100, 0x9102, 0x9009 }; if (!g->sh->def[k]) g->sh->def[k] = tex_new(0, tg[k]); return g->sh->def[k]; }
static Tex *tex_cur(GL *g, u32 target) { int k = tt(target); if (k < 0) { err(g, 0x500); return NULL; } Tex *t = g->unit[g->act][k]; return t ? t : tex_def(g, k); }
static void tex_views(Tex *t) { if (t->view) gview_free(t->view); t->view = NULL; for (int k = 0; k < t->nrv; k++) gview_free(t->rv[k].v); free(t->rv); t->rv = NULL; t->nrv = 0; }
static void tex_free(Tex *t) { tex_views(t); if (t->g) gtex_free(t->g); for (int k = 0; k < 16; k++) free(t->lv[k].px); free(t); }
static u64 lv_row(const GlFmt *f, u32 w) { return (u64)((w + f->block - 1) / f->block) * f->bytes; }
static u64 lv_size(const Lv *l) { return lv_row(l->f, l->w) * ((l->h + l->f->block - 1) / l->f->block) * l->d; }
static bool is_layered(const Tex *t) { int k = tt(t->target); return k == 3 || k == 4 || k == 5 || k == 9 || k == 10; }
static VkFormat tex_vk(GL *g, const GlFmt *f, u32 *use) {
    *use = G_SRV; if (f->block > 1) return g->d->bc ? f->vk : VK_FORMAT_R8G8B8A8_UNORM; if (f->base == GF_DEPTH || f->base == GF_DS) { *use |= G_DEPTH; return f->vk; }
    VkFormatProperties2 p = { .sType = VK_STRUCTURE_TYPE_FORMAT_PROPERTIES_2 }; g->d->vkGetPhysicalDeviceFormatProperties2(g->d->phys, f->vk, &p); if (p.formatProperties.optimalTilingFeatures & VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT) *use |= G_RT; return f->vk;
}
static void tex_put(GL *g, Tex *t, int m, u32 x, u32 y, u32 z, u32 w, u32 h, u32 d, const u8 *p, u64 row, u64 slice) { // dữ liệu đã ở dạng của ảnh
    const GlFmt *f = t->lv[m].f; u8 *soft = NULL; if (f->block > 1 && !g->d->bc) { u32 bw = (w + 3) / 4, bh = (h + 3) / 4; soft = malloc((size_t)bw * bh * 64 * d); if (!soft) return; for (u32 k = 0; k < d; k++) for (u32 j = 0; j < bh; j++) for (u32 i = 0; i < bw; i++) { u8 o[64]; gl_bc_decode(f->ifmt, p + k * slice + j * row + i * f->bytes, o); for (int q = 0; q < 4; q++) memcpy(soft + ((size_t)k * bh * 4 + j * 4 + (size_t)q) * bw * 16 + i * 16, o + q * 16, 16); } p = soft; row = bw * 16ull; slice = row * bh * 4; }
    if (is_layered(t)) for (u32 k = 0; k < d; k++) { VkOffset3D at = { (i32)x, (i32)y, 0 }; VkExtent3D e = { w, h, 1 }; gfx_update_tex(g->g, t->g, (u32)m, z + k, &at, &e, p + k * slice, (u32)row, (u32)slice); } else { VkOffset3D at = { (i32)x, (i32)y, (i32)z }; VkExtent3D e = { w, h, d }; gfx_update_tex(g->g, t->g, (u32)m, 0, &at, &e, p, (u32)row, (u32)slice); } free(soft);
}
static bool tex_ready(GL *g, Tex *t) { // dựng ảnh thật khi các mức đã đủ
    if (!t->dirty) return t->g != NULL; t->dirty = false; int b = MIN(MAX(t->base, 0), 15); while (b < 15 && !t->lv[b].def) b++; const Lv *l = &t->lv[b]; if (!l->def || !l->w || !l->h || !l->d) return false; int k = tt(t->target); bool lay = is_layered(t);
    u32 W = l->w << b, H = k == 0 || k == 4 ? l->h : l->h << b, D = lay || k != 2 ? l->d : l->d << b; if (b && (l->w == 1 || l->h == 1)) for (int j = 0; j < b; j++) if (t->lv[j].def) W = t->lv[j].w, H = t->lv[j].h; int n = b + 1; while (n < 16 && t->lv[n].def && t->lv[n].f == l->f && t->lv[n].w == MAX(W >> n, 1u) && (k == 4 || t->lv[n].h == MAX(H >> n, 1u))) n++;
    u32 use; GTexDesc q = { .w = W, .h = k == 0 || k == 4 ? 1 : H, .depth = k == 2 ? D : 1, .layers = lay ? D : 1, .mips = (u32)n, .samples = t->samples ? (u32)t->samples : 1, .type = k == 0 || k == 4 ? 1 : k == 2 ? 3 : 2, .usage = G_DEFAULT }; q.fmt = tex_vk(g, l->f, &use); q.use = use | (k == 3 || k == 10 ? G_CUBE : 0); if (q.samples > 1) q.use &= ~(u32)0;
    GTex *old = t->g, *nw = gtex_new(g->d, &q, NULL); if (!nw) { err(g, 0x505); return old != NULL; } tex_views(t); int om = t->mips; bool fits = old && t->vk_w == W && t->vk_h == H && t->vk_d == D && t->vkf == l->f; t->g = nw; t->mips = n; t->vk_w = W; t->vk_h = H; t->vk_d = D; t->vkf = l->f;
    for (int m = 0; m < n; m++) { Lv *v = &t->lv[m]; if (v->px && v->def) { u64 row = lv_row(v->f, v->w), sl = row * ((v->h + v->f->block - 1) / v->f->block); if (k == 4) tex_put(g, t, m, 0, 0, 0, v->w, 1, v->d, v->px, row, row); else tex_put(g, t, m, 0, 0, 0, v->w, v->h, v->d, v->px, row, sl); } else if (fits && m < om && q.samples == 1) for (u32 a = 0; a < q.layers; a++) gfx_copy_tex(g->g, nw, (u32)m, a, (VkOffset3D){ 0 }, old, (u32)m, a, (VkOffset3D){ 0 }, (VkExtent3D){ v->w, q.type == 1 ? 1 : v->h, lay ? 1 : v->d }); free(v->px); v->px = NULL; }
    if (old) gtex_free(old); return true;
}
static VkImageViewType view_type(int k) { static const u8 v[] = { VK_IMAGE_VIEW_TYPE_1D, VK_IMAGE_VIEW_TYPE_2D, VK_IMAGE_VIEW_TYPE_3D, VK_IMAGE_VIEW_TYPE_CUBE, VK_IMAGE_VIEW_TYPE_1D_ARRAY, VK_IMAGE_VIEW_TYPE_2D_ARRAY, VK_IMAGE_VIEW_TYPE_2D, 0, VK_IMAGE_VIEW_TYPE_2D, VK_IMAGE_VIEW_TYPE_2D_ARRAY, VK_IMAGE_VIEW_TYPE_CUBE_ARRAY }; return (VkImageViewType)v[k]; }
static GView *tex_view(GL *g, Tex *t) {
    if (t->target == 0x8C2A) { if (t->view) { gview_free(t->view); t->view = NULL; } GBuf *b = t->buf ? buf_gpu(g, t->buf, G_SRV) : NULL; if (!b || !t->lv[0].f) return NULL; GViewDesc q = { .buf = b, .size = t->buf->size, .fmt = t->lv[0].f->vk }; return t->view = gview_new(g->d, &q, G_SRV); }
    if (!tex_ready(g, t)) return NULL; if (t->view) return t->view;
    static const u8 Z = VK_COMPONENT_SWIZZLE_ZERO, O = VK_COMPONENT_SWIZZLE_ONE, R = VK_COMPONENT_SWIZZLE_R; u8 s[6] = { R, VK_COMPONENT_SWIZZLE_G, VK_COMPONENT_SWIZZLE_B, VK_COMPONENT_SWIZZLE_A, Z, O }; const GlFmt *f = t->vkf; bool core = g->profile == 1;
    switch (f->base) { case GF_RGB: s[3] = O; break; case GF_RG: s[2] = Z; s[3] = O; break; case GF_R: s[1] = s[2] = Z; s[3] = O; break; case GF_A: s[3] = R; s[0] = s[1] = s[2] = Z; break; case GF_L: s[1] = s[2] = R; s[3] = O; break; case GF_LA: s[3] = s[1]; s[1] = s[2] = R; break; case GF_I: s[1] = s[2] = s[3] = R; break; case GF_DEPTH: case GF_DS: if (core || t->depth_mode == 0x1903) { s[1] = s[2] = Z; s[3] = O; } else if (t->depth_mode == 0x1906) { s[3] = R; s[0] = s[1] = s[2] = Z; } else { s[1] = s[2] = R; s[3] = t->depth_mode == 0x8049 ? R : O; } break; default: break; }
    int b = MIN(MAX(t->base, 0), t->mips - 1), n = MIN(t->max, t->mips - 1) - b + 1; if (n < 1) n = 1; const GTexDesc *q = gtex_desc(t->g); GViewDesc v = { .tex = t->g, .type = view_type(tt(t->target)), .fmt = q->fmt, .map = { s[t->swz[0]], s[t->swz[1]], s[t->swz[2]], s[t->swz[3]] }, .mip = (u32)b, .mips = (u32)n, .layers = q->layers, .aspect = f->base == GF_DEPTH || f->base == GF_DS ? VK_IMAGE_ASPECT_DEPTH_BIT : 0 }; return t->view = gview_new(g->d, &v, G_SRV);
}
static GView *tex_rt(GL *g, Tex *t, int m, int layer) { // view để vẽ vào. layer < 0: mọi lớp
    if (!tex_ready(g, t) || m >= t->mips) return NULL; for (int k = 0; k < t->nrv; k++) if (t->rv[k].lv == m && t->rv[k].layer == layer) return t->rv[k].v;
    const GTexDesc *q = gtex_desc(t->g); bool z = t->vkf->base == GF_DEPTH || t->vkf->base == GF_DS; if (!(q->use & (z ? G_DEPTH : G_RT))) return NULL; u32 n = q->type == 3 ? MAX(q->depth >> m, 1u) : q->layers; GViewDesc v = { .tex = t->g, .type = q->type == 1 ? VK_IMAGE_VIEW_TYPE_1D : layer < 0 || q->layers > 1 || q->type == 3 ? VK_IMAGE_VIEW_TYPE_2D_ARRAY : VK_IMAGE_VIEW_TYPE_2D, .fmt = q->fmt, .mip = (u32)m, .mips = 1, .layer = layer > 0 ? (u32)layer : 0, .layers = layer < 0 ? n : 1 };
    GView *r = gview_new(g->d, &v, z ? G_DEPTH : G_RT); if (!r) return NULL; RView *a = realloc(t->rv, (size_t)(t->nrv + 1) * sizeof *a); if (!a) { gview_free(r); return NULL; } t->rv = a; a[t->nrv++] = (RView){ r, m, layer }; return r;
}
static void lv_def(Tex *t, int m, u32 w, u32 h, u32 d, const GlFmt *f) { // khai lại một mức; giữ ảnh cũ nếu y hệt
    Lv *l = &t->lv[m]; if (l->def && l->w == w && l->h == h && l->d == d && l->f == f) return; free(l->px); *l = (Lv){ .w = w, .h = h, .d = d, .f = f, .def = w && h && d }; t->dirty = true;
}
static const u8 *src_ptr(GL *g, u64 p) { Buf *b = g->bind[4]; if (!b) return (const u8 *)p; buf_cpu(g, b); return p < b->size ? b->data + p : NULL; }
static bool xf_for(GL *g, u32 fm) { return fm == 0x1902 ? g->leg.zs != 1 || g->leg.zb != 0 : fm != 0x1901 && fm != 0x84F9 && (fm < 0x8D94 || fm > 0x8D9B) && g->xf; } // có phép đổi nào của glPixelTransfer áp vào dạng này
static void store_x(GL *g, Tex *t, int m, u32 x, u32 y, u32 z, u32 w, u32 h, u32 d, u32 fm, u32 ty, const u8 *s);
static void tex_store(GL *g, Tex *t, int m, u32 x, u32 y, u32 z, u32 w, u32 h, u32 d, u32 fm, u32 ty, const u8 *s) { // chép vào một mức, đổi dạng điểm ảnh
    Lv *l = &t->lv[m]; if (!l->def || x > l->w || w > l->w - x || y > l->h || h > l->h - y || z > l->d || d > l->d - z) { err(g, 0x501); return; } if (!w || !h || !d) return; if (fm == 0x1900 || xf_for(g, fm)) { store_x(g, t, m, x, y, z, w, h, d, fm, ty, s); return; } int ps = gl_px_size(fm, ty); if (!ps) { err(g, 0x500); return; }
    if (l->f->block > 1) { err(g, 0x502); return; } const int *u = g->unpack; u64 row = (u64)(u[1] ? u[1] : (int)w) * (u64)ps, al = (u64)u[0]; row = (row + al - 1) / al * al; u64 sl = row * (u64)(u[4] ? u[4] : (int)h); s += (u64)u[3] * (u64)ps + (u64)u[2] * row + (u64)u[5] * sl;
    bool live_ = t->g && !t->dirty && m < t->mips && !l->px; u64 dr = lv_row(l->f, l->w), ds = dr * l->h; u8 *o; u64 or_, os; if (live_) { or_ = lv_row(l->f, w); os = or_ * h; o = malloc(os * d); } else { if (!l->px) { l->px = calloc(1, ds * l->d + 16); if (l->px && t->g && !t->dirty) t->dirty = true; t->dirty = true; } o = l->px ? l->px + z * ds + y * dr + x * l->f->bytes : NULL; or_ = dr; os = ds; } if (!o) { err(g, 0x505); return; }
    for (u32 k = 0; k < d; k++) for (u32 j = 0; j < h; j++) if (!gl_px_in(l->f, fm, ty, s + k * sl + j * row, o + k * os + j * or_, w)) { err(g, 0x502); k = d; break; }
    if (live_) { if (tt(t->target) == 4) tex_put(g, t, m, x, 0, y, w, 1, h, o, or_, or_); else tex_put(g, t, m, x, y, z, w, h, d, o, or_, os); free(o); }
}
static void gen_mips(GL *g, Tex *t) {
    int b = MIN(MAX(t->base, 0), 15); Lv *l = &t->lv[b]; if (!l->def) return; u32 w = l->w, h = l->h, d = l->d; int k = tt(t->target); if (l->f->block > 1) return;
    for (int m = b + 1; m < 16 && (w > 1 || (h > 1 && k != 4) || (k == 2 && d > 1)); m++) { w = MAX(w / 2, 1u); if (k != 4) h = MAX(h / 2, 1u); if (k == 2) d = MAX(d / 2, 1u); lv_def(t, m, w, h, d, l->f); }
    if (!tex_ready(g, t)) return; const GTexDesc *q = gtex_desc(t->g); if (!(q->use & G_RT)) return; GViewDesc v = { .tex = t->g, .type = q->type == 1 ? VK_IMAGE_VIEW_TYPE_1D : q->type == 3 ? VK_IMAGE_VIEW_TYPE_3D : VK_IMAGE_VIEW_TYPE_2D_ARRAY, .fmt = q->fmt, .mip = (u32)b, .mips = q->mips - (u32)b, .layers = q->layers }; GView *x = gview_new(g->d, &v, G_SRV); if (x) { gfx_mips(g->g, x); gview_free(x); }
}
static int proxy_ix(u32 t) { static const u16 k[] = { 0x8063, 0x8064, 0x8070, 0x851B, 0x8C19, 0x8C1B, 0x84F7 }; for (int j = 0; j < 7; j++) if (k[j] == t) return j; return -1; }
static bool px_type_ok(u32 fm, u32 ty) { return fm == 0x1900 ? AMONG(ty, 0x1400, 0x1401, 0x1402, 0x1403, 0x1404, 0x1405, 0x1406, 0x1A00) : gl_px_size(fm, ty) != 0; }
static void tex_image(GL *g, int dims, u32 target, int m, u32 ifmt, u32 w, u32 h, u32 d, u32 border, u32 fm, u32 ty, u64 px) {
    static const u8 dim[] = { 1, 2, 3, 2, 2, 3, 2, 0, 0, 0, 3 }; int pr = proxy_ix(target), k = pr >= 0 ? pr : tt(target); if (k < 0 || k > 10 || dim[k] != dims || (k == 3 && target == 0x8513)) { err(g, 0x500); return; }
    if (!px_type_ok(fm, ty)) { err(g, 0x500); return; } const GlFmt *f = gl_fmt(g->d, ifmt, fm, ty); if (!f) { err(g, 0x500); return; } if (f->block > 1) f = gl_fmt(g->d, f->base == GF_RGB ? 0x8051 : f->base == GF_RG ? 0x822B : f->base == GF_R ? 0x8229 : 0x8058, 0, 0); // chương trình nhờ driver nén: giữ nguyên không nén
    if (border > 1 || (border && (g->profile == 1 || k == 6))) { err(g, 0x501); return; } u32 b2 = border * 2; if ((i32)w < 0 || (i32)h < 0 || (i32)d < 0 || m < 0 || (w && w < b2) || (dims > 1 && h && h < b2)) { err(g, 0x501); return; }
    if (b2) { w = w ? w - b2 : 0; if (dims > 1) h = h ? h - b2 : 0; if (dims > 2) d = d ? d - b2 : 0; } // viền: engine chỉ giữ phần trong
    u32 lim = MIN(g->d->props.limits.maxImageDimension2D, 16384u), l3 = MIN(g->d->props.limits.maxImageDimension3D, 2048u); bool big = m > 15 || w > (k == 2 ? l3 : lim) >> MIN(m, 15) || h > (k == 2 ? l3 : lim) >> (k == 4 ? 0 : MIN(m, 15)) || d > 2048;
    if (pr >= 0) { if (m <= 15) g->proxy[pr][m] = big ? (Lv){ 0 } : (Lv){ .w = w + b2, .h = h + (dims > 1 ? b2 : 0), .d = d, .f = f, .def = true }; return; } if (big) { err(g, 0x501); return; } Tex *t = tex_cur(g, target); if (!t) return; if (t->immut) { err(g, 0x502); return; }
    int un[8]; memcpy(un, g->unpack, sizeof un); if (b2) { if (!g->unpack[1]) g->unpack[1] = (int)(w + b2); if (!g->unpack[4]) g->unpack[4] = (int)(h + b2); g->unpack[3] += 1; if (dims > 1) g->unpack[2] += 1; if (dims > 2) g->unpack[5] += 1; }
    bool cube = target >= 0x8515 && target <= 0x851A; u32 face = cube ? target - 0x8515 : 0; lv_def(t, m, w, h, cube ? 6 : d, f); const u8 *s = src_ptr(g, px); if ((px || g->bind[4]) && s) tex_store(g, t, m, 0, 0, face, w, h, d, fm, ty, s); memcpy(g->unpack, un, sizeof un); if (t->automip && m == t->base && (!cube || face == 5)) gen_mips(g, t);
}
G(glTexImage3D) { tex_image(g, 3, U32(0), I32(1), U32(2), U32(3), U32(4), U32(5), U32(6), U32(7), U32(8), arg(c, 9)); return 0; }
static void tex_sub(GL *g, u32 tg, int m, int x, int y, int z, u32 w, u32 h, u32 d, u32 fm, u32 ty, u64 px) { Tex *t = tex_cur(g, tg); const u8 *s = src_ptr(g, px); if (!t) return; if (m < 0 || m > 15 || x < 0 || y < 0 || z < 0) { err(g, 0x501); return; } if (tg >= 0x8515 && tg <= 0x851A) z = (int)(tg - 0x8515); if (s) tex_store(g, t, m, (u32)x, (u32)y, (u32)z, w, h, d, fm, ty, s); if (t->automip && m == t->base) gen_mips(g, t); }
G(glTexSubImage3D) { tex_sub(g, U32(0), I32(1), I32(2), I32(3), I32(4), U32(5), U32(6), U32(7), U32(8), U32(9), arg(c, 10)); return 0; }
static void tex_storage(GL *g, u32 tg, int n, u32 ifmt, u32 w, u32 h, u32 d) { Tex *t = tex_cur(g, tg); if (!t) return; const GlFmt *f = gl_fmt(g->d, ifmt, 0, 0); if (!f || n < 1 || n > 16) { err(g, f ? 0x501 : 0x500); return; } int k = tt(tg); if (k == 3) d = 6; for (int m = 0; m < n; m++) { lv_def(t, m, w, h, d, f); w = MAX(w / 2, 1u); if (k != 4) h = MAX(h / 2, 1u); if (k == 2) d = MAX(d / 2, 1u); } for (int m = n; m < 16; m++) t->lv[m].def = false; t->immut = true; t->dirty = true; }
G(glTexStorage1D) { tex_storage(g, U32(0), I32(1), U32(2), U32(3), 1, 1); return 0; }
G(glTexStorage2D) { tex_storage(g, U32(0), I32(1), U32(2), U32(3), U32(4), 1); return 0; }
G(glTexStorage3D) { tex_storage(g, U32(0), I32(1), U32(2), U32(3), U32(4), U32(5)); return 0; }
static void tex_ms(GL *g, u32 tg, u32 s, u32 ifmt, u32 w, u32 h, u32 d) { Tex *t = tex_cur(g, tg); const GlFmt *f = gl_fmt(g->d, ifmt, 0, 0); if (!t) return; if (!f) { err(g, 0x500); return; } t->samples = s > 1 ? 4 : 1; lv_def(t, 0, w, h, d, f); t->dirty = true; }
G(glTexImage2DMultisample) { tex_ms(g, U32(0), U32(1), U32(2), U32(3), U32(4), 1); return 0; }
G(glTexImage3DMultisample) { tex_ms(g, U32(0), U32(1), U32(2), U32(3), U32(4), U32(5)); return 0; }
static void tex_comp(GL *g, u32 tg, int m, u32 ifmt, u32 x, u32 y, u32 z, u32 w, u32 h, u32 d, u32 n, u64 px, bool sub) {
    Tex *t = tex_cur(g, tg); const GlFmt *f = gl_fmt(g->d, ifmt, 0, 0); const u8 *s = src_ptr(g, px); if (!t) return; if (!f || f->block < 2 || m < 0 || m > 15) { err(g, 0x500); return; } bool cube = tg >= 0x8515 && tg <= 0x851A; if (cube) z = tg - 0x8515; u64 row = lv_row(f, w), sl = row * ((h + 3) / 4); if (n < sl * d) { err(g, 0x501); return; }
    if (!sub) lv_def(t, m, w, h, cube ? 6 : d, f); Lv *l = &t->lv[m]; if (!l->def || l->f != f || x + w > l->w + 3 || y + h > l->h + 3 || z + d > l->d) { err(g, 0x501); return; } if (!s) return; if (t->g && !t->dirty && m < t->mips && !l->px) { tex_put(g, t, m, x, y, z, w, h, d, s, row, sl); return; }
    u64 dr = lv_row(f, l->w), ds = dr * ((l->h + 3) / 4); if (!l->px) l->px = calloc(1, lv_size(l) + 16); if (!l->px) return; t->dirty = true; for (u32 k = 0; k < d; k++) for (u32 j = 0; j < (h + 3) / 4; j++) if (y / 4 + j < (l->h + 3) / 4) memcpy(l->px + (z + k) * ds + (y / 4 + j) * dr + x / 4 * f->bytes, s + k * sl + j * row, MIN(row, dr - x / 4 * f->bytes));
}
G(glCompressedTexImage2D) { tex_comp(g, U32(0), I32(1), U32(2), 0, 0, 0, U32(3), U32(4), 1, U32(6), arg(c, 7), false); return 0; }
G(glCompressedTexImage3D) { tex_comp(g, U32(0), I32(1), U32(2), 0, 0, 0, U32(3), U32(4), U32(5), U32(7), arg(c, 8), false); return 0; }
G(glCompressedTexSubImage2D) { tex_comp(g, U32(0), I32(1), U32(6), U32(2), U32(3), 0, U32(4), U32(5), 1, U32(7), arg(c, 8), true); return 0; }
G(glCompressedTexSubImage3D) { tex_comp(g, U32(0), I32(1), U32(8), U32(2), U32(3), U32(4), U32(5), U32(6), U32(7), U32(9), arg(c, 10), true); return 0; }
G(glGenTextures) { gen(c, &g->sh->tex); return 0; }
G(glDeleteTextures) { const u32 *n = P(u32, 1); CHK(I32(0) >= 0, 0x501) for (int k = 0; k < I32(0); k++) { Tex *t = nm_get(&g->sh->tex, n[k]); if (!t) continue; for (int u = 0; u < NUNIT; u++) for (int j = 0; j < 12; j++) if (g->unit[u][j] == t) g->unit[u][j] = NULL; for (int j = 0; j < g->fbos.n; j++) { Fbo *f = g->fbos.p[j]; if (!f) continue; for (int q = 0; q < 8; q++) if (f->c[q].t == t) f->c[q].t = NULL; if (f->z.t == t) f->z.t = NULL; if (f->s.t == t) f->s.t = NULL; } nm_set(&g->sh->tex, n[k], NULL); tex_free(t); } return 0; }
G(glIsTexture) { return nm_get(&g->sh->tex, U32(0)) != NULL; }
L(glBindTexture) { int k = tt(U32(0)); u32 n = U32(1); if (k < 0) { err(g, 0x500); return 0; } Tex *t = NULL; if (n) { t = nm_get(&g->sh->tex, n); if (!t) { t = tex_new(n, U32(0)); if (!t || !nm_set(&g->sh->tex, n, t)) return 0; } else if (tt(t->target) != k) { err(g, 0x502); return 0; } } g->unit[g->act][k] = t; return 0; }
L(glActiveTexture) { u32 k = U32(0) - 0x84C0; if (k >= NUNIT) err(g, 0x500); else g->act = (int)k; return 0; }
L(glGenerateMipmap) { Tex *t = tex_cur(g, U32(0)); if (t) gen_mips(g, t); return 0; }
G(glTexBuffer) { Tex *t = tex_cur(g, 0x8C2A); if (t) { t->buf = buf_get(g, U32(2)); t->lv[0].f = gl_fmt(g->d, U32(1), 0, 0); } return 0; }
static bool is_wrap(u32 w) { return AMONG(w, 0x2900, 0x2901, 0x812F, 0x812D, 0x8370, 0x8742, 0x8743); }
static bool smp_set(Smp *s, u32 p, const float *f, u32 v) { if ((p == 0x2800 && v != 0x2600 && v != 0x2601) || (p == 0x2801 && !AMONG(v, 0x2600, 0x2601, 0x2700, 0x2701, 0x2702, 0x2703)) || ((p == 0x2802 || p == 0x2803 || p == 0x8072) && !is_wrap(v))) return false; switch (p) { case 0x2800: s->mag = v; break; case 0x2801: s->min = v; break; case 0x2802: s->s = v; break; case 0x2803: s->t = v; break; case 0x8072: s->r = v; break; case 0x813A: s->lod_min = f[0]; break; case 0x813B: s->lod_max = f[0]; break; case 0x8501: s->bias = f[0]; break; case 0x84FE: s->aniso = f[0]; break; case 0x884C: s->cmp_mode = v; break; case 0x884D: s->cmp = v; break; case 0x1004: memcpy(s->border, f, 16); break; default: return false; } return true; }
static void tex_param(GL *g, u32 tg, u32 p, const float *f, const i32 *iv) {
    Tex *t = tex_cur(g, tg); if (!t) return; float tmp[4]; if (!f) { bool b = p == 0x1004 || p == 0x8E46; for (int k = 0; k < (b ? 4 : 1); k++) tmp[k] = p == 0x1004 ? (float)((double)iv[k] / 2147483647.0) : (float)iv[k]; f = tmp; } u32 v = iv ? (u32)iv[0] : (u32)(i32)f[0]; if (smp_set(&t->s, p, f, v)) return;
    static const u16 sw[] = { 0x1903, 0x1904, 0x1905, 0x1906, 0, 1 }; switch (p) { case 0x813C: t->base = (int)v; t->dirty = t->dirty || !t->g; break; case 0x813D: t->max = (int)v; break; case 0x8191: t->automip = v != 0; if (v && t->lv[0].def) gen_mips(g, t); break; case 0x884B: t->depth_mode = v; break;
        case 0x8E42: case 0x8E43: case 0x8E44: case 0x8E45: for (u8 k = 0; k < 6; k++) if (sw[k] == v) t->swz[p - 0x8E42] = k; break; case 0x8E46: for (int j = 0; j < 4; j++) for (u8 k = 0; k < 6; k++) if (sw[k] == (iv ? (u32)iv[j] : (u32)f[j])) t->swz[j] = k; break; case 0x8066: t->prio = sat(f[0]); break; default: err(g, 0x500); return; } if (t->view) { gview_free(t->view); t->view = NULL; }
}
L(glTexParameteri) { i32 v[4] = { I32(2) }; tex_param(g, U32(0), U32(1), NULL, v); return 0; }
L(glTexParameterf) { float v[4] = { argf(c, 2) }; tex_param(g, U32(0), U32(1), v, NULL); return 0; }
LV(glTexParameteriv, 2, U32(1) == 0x1004 || U32(1) == 0x8E46 ? 16 : 4) { tex_param(g, U32(0), U32(1), NULL, P(i32, 2)); return 0; }
LV(glTexParameterfv, 2, U32(1) == 0x1004 || U32(1) == 0x8E46 ? 16 : 4) { tex_param(g, U32(0), U32(1), P(float, 2), NULL); return 0; }
enum { COL_INT = 2147482496 }; // opengl32 của Windows đổi 1.0 thành số này khi trả màu dạng số nguyên
static double tex_getp(GL *g, Tex *t, u32 p) { static const u16 sw[] = { 0x1903, 0x1904, 0x1905, 0x1906, 0, 1 }; switch (p) { case 0x2800: return t->s.mag; case 0x2801: return t->s.min; case 0x2802: return t->s.s; case 0x2803: return t->s.t; case 0x8072: return t->s.r; case 0x813A: return t->s.lod_min; case 0x813B: return t->s.lod_max; case 0x813C: return t->base; case 0x813D: return t->max; case 0x884C: return t->s.cmp_mode; case 0x884D: return t->s.cmp; case 0x84FE: return t->s.aniso; case 0x8501: return t->s.bias; case 0x8066: return t->prio; case 0x8067: return 1; case 0x884B: return t->depth_mode; case 0x8191: return t->automip; case 0x912F: return t->immut; case 0x8E42: case 0x8E43: case 0x8E44: case 0x8E45: return sw[t->swz[p - 0x8E42]]; default: err(g, 0x500); return 0; } }
G(glGetTexParameteriv) { Tex *t = tex_cur(g, U32(0)); if (t && U32(1) == 0x1004) for (int k = 0; k < 4; k++) P(i32, 2)[k] = (i32)((double)sat(t->s.border[k]) * COL_INT); else if (t) *P(i32, 2) = (i32)tex_getp(g, t, U32(1)); return 0; }
G(glGetTexParameterfv) { Tex *t = tex_cur(g, U32(0)); if (t && U32(1) == 0x1004) memcpy(P(float, 2), t->s.border, 16); else if (t) *P(float, 2) = (float)tex_getp(g, t, U32(1)); return 0; }
static double lv_get(GL *g, u32 tg, int m, u32 p) { int pr = proxy_ix(tg); Tex *t = pr < 0 ? tex_cur(g, tg) : NULL; if (m < 0 || m > 15) { err(g, 0x501); return 0; } if (!t && pr < 0) return 0; const Lv *l = t ? &t->lv[m] : &g->proxy[pr][m]; if (!l->def) return 0; switch (p) { case 0x1000: return l->w; case 0x1001: return l->h; case 0x8071: return l->d; case 0x1003: return l->f->ifmt; case 0x805C: case 0x805D: case 0x805E: case 0x805F: return l->f->bits[p - 0x805C]; case 0x884A: return l->f->bits[4]; case 0x88F1: return l->f->bits[5]; case 0x8060: return l->f->base == GF_L || l->f->base == GF_LA ? l->f->bits[0] : 0; case 0x8061: return l->f->base == GF_I ? l->f->bits[0] : 0; case 0x86A1: return l->f->block > 1; case 0x86A0: return (double)lv_size(l); default: return 0; } }
G(glGetTexLevelParameteriv) { *P(i32, 3) = (i32)lv_get(g, U32(0), I32(1), U32(2)); return 0; }
G(glGetTexLevelParameterfv) { *P(float, 3) = (float)lv_get(g, U32(0), I32(1), U32(2)); return 0; }
G(glGenSamplers) { gen(c, &g->sh->smp); return 0; }
static SmpObj *smp_get(GL *g, u32 n) { if (!n) return NULL; SmpObj *s = nm_get(&g->sh->smp, n); if (!s && (s = calloc(1, sizeof *s))) { s->name = n; smp_def(&s->s, 0); nm_set(&g->sh->smp, n, s); } return s; }
G(glBindSampler) { if (U32(0) < NUNIT) g->smp[U32(0)] = smp_get(g, U32(1)); return 0; }
G(glDeleteSamplers) { const u32 *n = P(u32, 1); for (int k = 0; k < I32(0); k++) { SmpObj *s = nm_get(&g->sh->smp, n[k]); if (!s) continue; for (int u = 0; u < NUNIT; u++) if (g->smp[u] == s) g->smp[u] = NULL; nm_set(&g->sh->smp, n[k], NULL); free(s); } return 0; }
G(glSamplerParameteri) { SmpObj *s = smp_get(g, U32(0)); float f[4] = { (float)I32(2) }; if (s && !smp_set(&s->s, U32(1), f, U32(2))) err(g, 0x500); return 0; }
G(glSamplerParameterf) { SmpObj *s = smp_get(g, U32(0)); float f[4] = { argf(c, 2) }; if (s && !smp_set(&s->s, U32(1), f, (u32)(i32)f[0])) err(g, 0x500); return 0; }
G(glSamplerParameterfv) { SmpObj *s = smp_get(g, U32(0)); const float *f = P(float, 2); if (s && !smp_set(&s->s, U32(1), f, (u32)(i32)f[0])) err(g, 0x500); return 0; }
G(glSamplerParameteriv) { SmpObj *s = smp_get(g, U32(0)); const i32 *v = P(i32, 2); float f[4] = { (float)v[0] }; if (U32(1) == 0x1004) for (int k = 0; k < 4; k++) f[k] = (float)((double)v[k] / 2147483647.0); if (s && !smp_set(&s->s, U32(1), f, (u32)v[0])) err(g, 0x500); return 0; }
static VkSamplerAddressMode wrap(u32 w) { return w == 0x2901 ? VK_SAMPLER_ADDRESS_MODE_REPEAT : w == 0x8370 ? VK_SAMPLER_ADDRESS_MODE_MIRRORED_REPEAT : w == 0x812D ? VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER : VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE; }
static GSamp *samp_get(GL *g, const Smp *s) {
    VkSamplerCreateInfo i; memset(&i, 0, sizeof i); i.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO; i.magFilter = s->mag == 0x2600 ? VK_FILTER_NEAREST : VK_FILTER_LINEAR; i.minFilter = s->min == 0x2600 || s->min == 0x2700 || s->min == 0x2702 ? VK_FILTER_NEAREST : VK_FILTER_LINEAR; i.mipmapMode = s->min == 0x2702 || s->min == 0x2703 ? VK_SAMPLER_MIPMAP_MODE_LINEAR : VK_SAMPLER_MIPMAP_MODE_NEAREST; bool mip = s->min >= 0x2700; i.addressModeU = wrap(s->s); i.addressModeV = wrap(s->t); i.addressModeW = wrap(s->r); i.mipLodBias = s->bias; i.minLod = mip ? MAX(s->lod_min, 0) : 0; i.maxLod = mip ? MAX(s->lod_max, i.minLod) : 0.25f; if (s->aniso > 1 && g->d->f.samplerAnisotropy && mip) { i.anisotropyEnable = 1; i.maxAnisotropy = MIN(s->aniso, g->d->props.limits.maxSamplerAnisotropy); } i.compareEnable = s->cmp_mode == 0x884E; i.compareOp = i.compareEnable ? (VkCompareOp)(s->cmp - 0x200) : 0; i.borderColor = VK_BORDER_COLOR_FLOAT_TRANSPARENT_BLACK;
    for (int k = 0; k < g->nsc; k++) if (!memcmp(&g->sc_[k].i, &i, sizeof i) && !memcmp(g->sc_[k].b, s->border, 16)) return g->sc_[k].s; if (g->nsc == 128) { for (int k = 0; k < 128; k++) gsamp_free(g->sc_[k].s); g->nsc = 0; } int k = g->nsc++; g->sc_[k].i = i; memcpy(g->sc_[k].b, s->border, 16); return g->sc_[k].s = gsamp_new(g->d, &i, s->border);
}

// ======== đích vẽ ========
static bool fb_size(GL *g) { // ảnh của cửa sổ, đổi cỡ theo cửa sổ
    int w = 0, h = 0; if (g->mdc ? !gdi_dc_pixels(g->mdc, &w, &h, NULL) : !g->hwnd || !gui_client_size(g->hwnd, &w, &h)) { w = (int)g->w; h = (int)g->h; } w = MAX(w, 1); h = MAX(h, 1); if (g->col && g->w == (u32)w && g->h == (u32)h) return true;
    if (g->vcol) gview_free(g->vcol); if (g->vdep) gview_free(g->vdep); if (g->vback) gview_free(g->vback); if (g->col) gtex_free(g->col); if (g->dep) gtex_free(g->dep); if (g->back) gtex_free(g->back); g->col = g->dep = g->back = NULL; g->vcol = g->vdep = g->vback = NULL; g->w = (u32)w; g->h = (u32)h;
    GTexDesc q = { .w = g->w, .h = g->h, .depth = 1, .layers = 1, .mips = 1, .samples = g->samples > 1 ? (u32)g->samples : 1, .type = 2, .fmt = VK_FORMAT_R8G8B8A8_UNORM, .use = G_RT | G_SRV }; g->col = gtex_new(g->d, &q, NULL); q.fmt = VK_FORMAT_D32_SFLOAT_S8_UINT; q.use = G_DEPTH; g->dep = gtex_new(g->d, &q, NULL);
    q.samples = 1; q.fmt = VK_FORMAT_B8G8R8A8_UNORM; q.use = G_RT | G_SRV; g->back = gtex_new(g->d, &q, NULL); if (!g->col || !g->dep || !g->back) return false; GViewDesc v = { .tex = g->col, .type = VK_IMAGE_VIEW_TYPE_2D, .fmt = VK_FORMAT_R8G8B8A8_UNORM, .mips = 1, .layers = 1 }; g->vcol = gview_new(g->d, &v, G_RT); v.tex = g->dep; v.fmt = VK_FORMAT_D32_SFLOAT_S8_UINT; g->vdep = gview_new(g->d, &v, G_DEPTH); v.tex = g->back; v.fmt = VK_FORMAT_B8G8R8A8_UNORM; g->vback = gview_new(g->d, &v, G_RT);
    if (!g->sized) { g->sized = true; g->vp[2] = (float)w; g->vp[3] = (float)h; g->sc[2] = w; g->sc[3] = h; } VkClearColorValue z = { { 0, 0, 0, 0 } }; gfx_clear_color(g->g, g->vcol, &z, NULL, 0); gfx_clear_depth(g->g, g->vdep, VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT, 1, 0, NULL, 0); return true;
}
static GView *att_view(GL *g, const Att *a) { return a->t ? tex_rt(g, a->t, a->level, a->layer) : NULL; }
static int fb_views(GL *g, Fbo *f, GView **rt, GView **ds, u32 *w, u32 *h, bool *noa) { // các đích đang vẽ; trả số đích màu
    for (int k = 0; k < 8; k++) { rt[k] = NULL; noa[k] = false; } *ds = NULL; *w = *h = 0;
    if (!f) { if (!fb_size(g)) return -1; rt[0] = g->fb0.draw[0] ? g->vcol : NULL; *ds = g->vdep; *w = g->w; *h = g->h; return 1; }
    int n = 0; Lv *l = NULL; int lv = 0; for (int k = 0; k < f->ndraw && k < 8; k++) { u32 a = f->draw[k] - 0x8CE0; if (a >= 8 || !f->c[a].t) continue; rt[k] = att_view(g, &f->c[a]); if (rt[k]) { n = k + 1; l = &f->c[a].t->lv[f->c[a].level]; noa[k] = l->f->base == GF_RGB; } } const Att *z = f->z.t ? &f->z : &f->s; if (z->t) { *ds = att_view(g, z); if (!l) { l = &z->t->lv[z->level]; } } (void)lv; if (l) { *w = l->w; *h = tt(f->c[0].t ? f->c[0].t->target : 0) == 4 ? 1 : l->h; } else { *w = *h = 1; } return n;
}
G(glGenFramebuffers) { gen(c, &g->fbos); return 0; }
static Fbo *fbo_get(GL *g, u32 n) { if (!n) return NULL; Fbo *f = nm_get(&g->fbos, n); if (!f && (f = calloc(1, sizeof *f))) { f->name = n; f->ndraw = 1; f->draw[0] = f->read = 0x8CE0; nm_set(&g->fbos, n, f); } return f; }
G(glBindFramebuffer) { u32 t = U32(0); Fbo *f = fbo_get(g, U32(1)); if (t != 0x8CA8) g->dfb = f; if (t != 0x8CA9) g->rfb = f; return 0; }
G(glDeleteFramebuffers) { const u32 *n = P(u32, 1); for (int k = 0; k < I32(0); k++) { Fbo *f = nm_get(&g->fbos, n[k]); if (!f) continue; if (g->dfb == f) g->dfb = NULL; if (g->rfb == f) g->rfb = NULL; nm_set(&g->fbos, n[k], NULL); free(f); } return 0; }
G(glIsFramebuffer) { return nm_get(&g->fbos, U32(0)) != NULL; }
static void attach(GL *g, u32 tg, u32 at, Tex *t, int m, int layer) { Fbo *f = tg == 0x8CA8 ? g->rfb : g->dfb; if (!f) { err(g, 0x502); return; } Att a = { t, m, layer }; if (at >= 0x8CE0 && at < 0x8CE8) f->c[at - 0x8CE0] = a; else if (at == 0x8D00) f->z = a; else if (at == 0x8D20) f->s = a; else if (at == 0x821A) f->z = f->s = a; else err(g, 0x500); }
static int face_of(u32 t) { return t >= 0x8515 && t <= 0x851A ? (int)(t - 0x8515) : 0; }
G(glFramebufferTexture2D) { attach(g, U32(0), U32(1), nm_get(&g->sh->tex, U32(3)), I32(4), face_of(U32(2))); return 0; }
G(glFramebufferTexture1D) { attach(g, U32(0), U32(1), nm_get(&g->sh->tex, U32(3)), I32(4), 0); return 0; }
G(glFramebufferTexture) { Tex *t = nm_get(&g->sh->tex, U32(2)); int k = t ? tt(t->target) : 0; attach(g, U32(0), U32(1), t, I32(3), k >= 2 && k <= 5 ? -1 : 0); return 0; }
G(glFramebufferTextureLayer) { attach(g, U32(0), U32(1), nm_get(&g->sh->tex, U32(2)), I32(3), I32(4)); return 0; }
G(glFramebufferTexture3D) { attach(g, U32(0), U32(1), nm_get(&g->sh->tex, U32(3)), I32(4), I32(5)); return 0; }
G(glGenRenderbuffers) { gen(c, &g->sh->rbo); return 0; }
static Tex *rb_get(GL *g, u32 n) { if (!n) return NULL; Tex *t = nm_get(&g->sh->rbo, n); if (!t && (t = tex_new(n, 0x0DE1))) nm_set(&g->sh->rbo, n, t); return t; }
G(glBindRenderbuffer) { g->rb = rb_get(g, U32(1)); return 0; }
G(glDeleteRenderbuffers) { const u32 *n = P(u32, 1); for (int k = 0; k < I32(0); k++) { Tex *t = nm_get(&g->sh->rbo, n[k]); if (!t) continue; if (g->rb == t) g->rb = NULL; for (int j = 0; j < g->fbos.n; j++) { Fbo *f = g->fbos.p[j]; if (!f) continue; for (int q = 0; q < 8; q++) if (f->c[q].t == t) f->c[q].t = NULL; if (f->z.t == t) f->z.t = NULL; if (f->s.t == t) f->s.t = NULL; } nm_set(&g->sh->rbo, n[k], NULL); tex_free(t); } return 0; }
static void rb_store(GL *g, u32 s, u32 f, u32 w, u32 h) { const GlFmt *q = gl_fmt(g->d, f, 0, 0); if (!g->rb) { err(g, 0x502); return; } if (!q || q->block > 1) { err(g, 0x500); return; } g->rb->samples = s > 1 ? 4 : 1; g->rb->target = s > 1 ? 0x9100 : 0x0DE1; lv_def(g->rb, 0, w, h, 1, q); g->rb->dirty = true; }
G(glRenderbufferStorage) { rb_store(g, 1, U32(1), U32(2), U32(3)); return 0; }
G(glRenderbufferStorageMultisample) { rb_store(g, U32(1), U32(2), U32(3), U32(4)); return 0; }
G(glFramebufferRenderbuffer) { attach(g, U32(0), U32(1), nm_get(&g->sh->rbo, U32(3)), 0, 0); return 0; }
G(glGetRenderbufferParameteriv) { Tex *t = g->rb; u32 p = U32(1); i32 *o = P(i32, 2); if (!t || !t->lv[0].def) { *o = 0; return 0; } const Lv *l = &t->lv[0]; *o = p == 0x8D42 ? (i32)l->w : p == 0x8D43 ? (i32)l->h : p == 0x8D44 ? (i32)l->f->ifmt : p == 0x8CAB ? t->samples > 1 ? t->samples : 0 : p >= 0x8D50 && p <= 0x8D55 ? l->f->bits[p - 0x8D50] : 0; return 0; }
G(glCheckFramebufferStatus) { Fbo *f = U32(0) == 0x8CA8 ? g->rfb : g->dfb; if (!f) return 0x8CD5; bool any = false; for (int k = 0; k < 10; k++) { Att *a = k < 8 ? &f->c[k] : k == 8 ? &f->z : &f->s; if (!a->t) continue; if (!a->t->lv[a->level & 15].def || !att_view(g, a)) return 0x8CD6; any = true; } return any ? 0x8CD5 : 0x8CD7; }
G(glGetFramebufferAttachmentParameteriv) { Fbo *f = U32(0) == 0x8CA8 ? g->rfb : g->dfb; u32 a = U32(1), p = U32(2); i32 *o = P(i32, 3); if (!f) { *o = p == 0x8CD0 ? 0x8218 : p >= 0x8212 && p <= 0x8215 ? 8 : p == 0x8216 ? 24 : p == 0x8217 ? 8 : p == 0x8210 ? 0x2601 : 0; return 0; } Att *t = a >= 0x8CE0 && a < 0x8CE8 ? &f->c[a - 0x8CE0] : a == 0x8D20 ? &f->s : &f->z; *o = !t->t ? 0 : p == 0x8CD0 ? nm_get(&g->sh->rbo, t->t->name) == t->t ? 0x8D41 : 0x1702 : p == 0x8CD1 ? (i32)t->t->name : p == 0x8CD2 ? t->level : p == 0x8210 && t->t->lv[t->level].f && (t->t->lv[t->level].f->vk == VK_FORMAT_R8G8B8A8_SRGB) ? 0x8C40 : p == 0x8210 ? 0x2601 : p >= 0x8212 && p <= 0x8217 && t->t->lv[t->level].f ? t->t->lv[t->level].f->bits[p - 0x8212] : 0; return 0; }
static u32 buf_bad(u32 b, bool fbo) { // mã lỗi khi chọn b làm đích hay nguồn; 0 là được
    if (!b) return 0; if (b >= 0x8CE0 && b < 0x8CF0) return fbo && b < 0x8CE8 ? 0 : 0x502; if (b < 0x400 || b > 0x40C) return 0x500; return fbo || b == 0x401 || b == 0x403 || b == 0x407 || b > 0x408 ? 0x502 : 0; } // không có stereo, không có AUX
static bool to_front(const GL *g) { u32 b = g->fb0.draw[0]; return !g->dfb && (b == 0x404 || b == 0x400 || b == 0x406 || b == 0x408); }
L(glDrawBuffer) { u32 bad = buf_bad(U32(0), g->dfb != NULL); CHK(!bad, bad)  if (g->dfb) { g->dfb->ndraw = 1; g->dfb->draw[0] = U32(0); } else { g->fb0.draw[0] = U32(0); g->fronted |= to_front(g); } return 0; }
G(glDrawBuffers) { int n = MIN(I32(0), 8); const u32 *b = P(u32, 1); if (g->dfb) { g->dfb->ndraw = n; for (int k = 0; k < n; k++) g->dfb->draw[k] = b[k]; } else g->fb0.draw[0] = n > 0 ? b[0] : 0; return 0; }
L(glReadBuffer) { u32 bad = buf_bad(U32(0), g->rfb != NULL); CHK(!bad, bad) if (g->rfb) g->rfb->read = U32(0); else g->fb0.read = U32(0); return 0; }
static u32 rmask(const u8 m[4]) { return (u32)(m[0] | m[1] << 1 | m[2] << 2 | m[3] << 3); }
static void clear_quad(GL *g, GView *rt, GView *ds, u32 w, u32 h, const VkRect2D *r, const float *c, u32 mask, int s, u32 smask); // xóa khi mặt nạ chỉ cho ghi một phần
static void clear(GL *g, u32 bits, int only, const VkClearColorValue *cv, float z, int s) { // only < 0: mọi đích
    GView *rt[8], *ds; u32 w, h; bool noa[8]; int n = fb_views(g, g->dfb, rt, &ds, &w, &h, noa); if (n < 0) return; if (g->rmode != 0x1C00) return; VkRect2D r = { { 0, 0 }, { w, h } }; bool part = g->en & E_SCISSOR; if (part) { int x0 = MAX(g->sc[0], 0), y0 = MAX(g->sc[1], 0), x1 = MIN(g->sc[0] + g->sc[2], (int)w), y1 = MIN(g->sc[1] + g->sc[3], (int)h); if (x1 <= x0 || y1 <= y0) return; r = (VkRect2D){ { x0, y0 }, { (u32)(x1 - x0), (u32)(y1 - y0) } }; }
    if (bits & 0x4000) for (int k = 0; k < n; k++) if (rt[k] && (only < 0 || only == k) && rmask(g->mask[k])) { VkClearColorValue v = *cv; if (noa[k]) v.float32[3] = 1; if (rmask(g->mask[k]) == 15 || (noa[k] && (rmask(g->mask[k]) & 7) == 7)) gfx_clear_color(g->g, rt[k], &v, part ? &r : NULL, part); else clear_quad(g, rt[k], NULL, w, h, part ? &r : NULL, v.float32, rmask(g->mask[k]) & (noa[k] ? 7 : 15), 0, 0); }
    VkImageAspectFlags a = (bits & 0x100 && g->zmask ? VK_IMAGE_ASPECT_DEPTH_BIT : 0) | (bits & 0x400 && g->st[0].wm & 255 ? VK_IMAGE_ASPECT_STENCIL_BIT : 0); if (ds && a) { Fbo *f = g->dfb; const Tex *t = f ? f->z.t ? f->z.t : f->s.t : NULL; if (t && t->vkf && t->vkf->base == GF_DEPTH) a &= VK_IMAGE_ASPECT_DEPTH_BIT; if (a & VK_IMAGE_ASPECT_STENCIL_BIT && (g->st[0].wm & 255) != 255) { a &= ~(VkImageAspectFlags)VK_IMAGE_ASPECT_STENCIL_BIT; clear_quad(g, NULL, ds, w, h, part ? &r : NULL, cv->float32, 0, s, g->st[0].wm & 255); } if (a) gfx_clear_depth(g->g, ds, a, z, (u32)s & 255, part ? &r : NULL, part); }
}
static void accumulate(GL *g,u32 op,float factor);
L(glClear) { CHK(!(U32(0) & ~0x4700u), 0x501) if (U32(0)&0x200) accumulate(g,0,0); VkClearColorValue v; memcpy(v.float32, g->clear, 16); clear(g, U32(0), -1, &v, g->cz, g->cs); return 0; }
G(glClearBufferfv) { VkClearColorValue v = { { 0 } }; const float *p = P(float, 2); if (U32(0) == 0x1800) { memcpy(v.float32, p, 16); clear(g, 0x4000, I32(1), &v, 0, 0); } else clear(g, 0x100, -1, &v, p[0], 0); return 0; }
G(glClearBufferiv) { VkClearColorValue v = { { 0 } }; const i32 *p = P(i32, 2); if (U32(0) == 0x1800) { memcpy(v.int32, p, 16); clear(g, 0x4000, I32(1), &v, 0, 0); } else clear(g, 0x400, -1, &v, 0, p[0]); return 0; }
G(glClearBufferuiv) { VkClearColorValue v; memcpy(v.uint32, P(u32, 2), 16); clear(g, 0x4000, I32(1), &v, 0, 0); return 0; }
G(glClearBufferfi) { VkClearColorValue v = { { 0 } }; clear(g, 0x500, -1, &v, argf(c, 2), I32(3)); return 0; }
static float sat(float v) { return v > 0 ? v < 1 ? v : 1 : 0; }
L(glClearColor) { for (int k = 0; k < 4; k++) g->clear[k] = argf(c, k); return 0; }
L(glClearDepth) { g->cz = sat((float)argd(c, 0)); return 0; } G(glClearDepthf) { g->cz = sat(argf(c, 0)); return 0; } L(glClearStencil) { g->cs = I32(0); return 0; }
static GTex *read_tex(GL *g, u32 bits, int *mip, int *layer, const GlFmt **f) { // ảnh đang đọc
    static GlFmt def, defz; def = *gl_fmt(g->d, 0x8058, 0, 0); defz = *gl_fmt(g->d, 0x88F0, 0, 0); *mip = *layer = 0; if (!g->rfb) { if (!fb_size(g)) return NULL; *f = bits == 0x4000 ? &def : &defz; return bits == 0x4000 ? g->col : g->dep; }
    Att *a = bits == 0x4000 ? g->rfb->read - 0x8CE0 < 8 ? &g->rfb->c[g->rfb->read - 0x8CE0] : NULL : bits == 0x100 ? &g->rfb->z : &g->rfb->s; if (!a || !a->t || !tex_ready(g, a->t)) return NULL; *mip = a->level; *layer = MAX(a->layer, 0); *f = a->t->vkf; return a->t->g;
}
static bool grab(GL *g, GTex *t, const GlFmt *f, int m, int layer, int x, int y, u32 w, u32 h, u32 fm, u32 ty, u8 *dst, u64 row) { // chép một vùng ảnh về CPU
    const GTexDesc *q = gtex_desc(t); GTex *tmp = NULL; if (q->samples > 1) { GTexDesc r = *q; r.samples = 1; r.use = G_RT | G_SRV; if (!(tmp = gtex_new(g->d, &r, NULL))) return false; gfx_resolve(g->g, tmp, 0, 0, t, 0, (u32)layer, q->fmt); t = tmp; m = layer = 0; }
    int W = (int)MAX(q->w >> m, 1u), H = (int)MAX(q->h >> m, 1u), x0 = MAX(x, 0), y0 = MAX(y, 0), x1 = MIN(x + (int)w, W), y1 = MIN(y + (int)h, H); if (x1 <= x0 || y1 <= y0) { if (tmp) gtex_free(tmp); return true; }
    GTexDesc s = { .w = (u32)(x1 - x0), .h = (u32)(y1 - y0), .depth = 1, .layers = 1, .mips = 1, .samples = 1, .type = 2, .fmt = q->fmt, .usage = G_STAGING }; GTex *st = gtex_new(g->d, &s, NULL); bool ok = false; void *p; u32 r, sl; int ps = gl_px_size(fm, ty);
    if (st) { bool d3 = q->type == 3; gfx_copy_tex(g->g, st, 0, 0, (VkOffset3D){ 0 }, t, (u32)m, d3 ? 0 : (u32)layer, (VkOffset3D){ x0, y0, d3 ? layer : 0 }, (VkExtent3D){ s.w, s.h, 1 }); if (gfx_map_tex(g->g, st, 0, 0, 0, false, &p, &r, &sl)) { ok = true; u8 *line = f->base == GF_DS ? malloc(s.w * 8ul) : NULL; for (u32 j = 0; ok && j < s.h; j++) { const u8 *src = (u8 *)p + (u64)j * r; if (line) { for (u32 i = 0; i < s.w; i++) { memset(line + i * 8, 0, 8); if (r >= s.w * 8) memcpy(line + i * 8, src + i * 8, 5); else memcpy(line + i * 8, src + i * 4, 4); } src = line; } ok = gl_px_out(f, fm, ty, src, dst + ((u64)(y0 - y) + j) * row + (u64)(x0 - x) * (u64)ps, s.w); } free(line); gfx_unmap_tex(g->g, st, 0, 0); } gtex_free(st); } if (tmp) gtex_free(tmp); return ok;
}
static bool grab_x(GL *g, GTex *t, const GlFmt *f, int m, int layer, int x, int y, u32 w, u32 h, u32 fm, u32 ty, u8 *dst, u64 row); // như grab, thêm glPixelTransfer và glPixelMap
static u8 *pack_ptr(GL *g, u64 p, u32 w, u32 h, u32 d, int ps, u64 *row, u64 *sl) { const int *u = g->pack; u64 r = (u64)(u[1] ? u[1] : (int)w) * (u64)ps, al = (u64)u[0]; r = (r + al - 1) / al * al; *row = r; *sl = r * (u64)(u[4] ? u[4] : (int)h); u64 skip = (u64)u[3] * (u64)ps + (u64)u[2] * r; Buf *b = g->bind[3]; if (!b) return p ? (u8 *)p + skip : NULL; buf_cpu(g, b); if (p + skip + *sl * d > b->size + r || p + skip + *sl * (d - 1) + r * (h - 1) + w * (u64)ps > b->size) { err(g, 0x502); return NULL; } buf_mark(b, p, MIN(skip + *sl * d, b->size - p)); return b->data + p + skip; }
G(glReadPixels) { u32 w = U32(2), h = U32(3), fm = U32(4), ty = U32(5); int ps = gl_px_size(fm, ty), m, l; const GlFmt *f; CHK((i32)w >= 0 && (i32)h >= 0, 0x501) CHK(fm != 0x1900, 0x502) if (!ps) { err(g, 0x500); return 0; } if (!w || !h || w > 65536 || h > 65536) return 0; GTex *t = read_tex(g, fm == 0x1902 || fm == 0x84F9 ? 0x100 : fm == 0x1901 ? 0x400 : 0x4000, &m, &l, &f); if (!t) { err(g, 0x502); return 0; } u64 row, sl; u8 *o = pack_ptr(g, arg(c, 6), w, h, 1, ps, &row, &sl); if (o && !grab_x(g, t, f, m, l, I32(0), I32(1), w, h, fm, ty, o, row)) err(g, 0x502); return 0; }
G(glGetTexImage) { u32 tg = U32(0), fm = U32(2), ty = U32(3); int m = I32(1), ps = gl_px_size(fm, ty); Tex *t = tex_cur(g, tg); if (!t || !ps || m < 0 || m > 15 || !t->lv[m].def || !tex_ready(g, t)) { err(g, 0x502); return 0; } const Lv *v = &t->lv[m]; u32 d = tt(tg) == 3 ? 1 : v->d; u64 row, sl; u8 *o = pack_ptr(g, arg(c, 4), v->w, v->h, d, ps, &row, &sl); if (o) for (u32 k = 0; k < d; k++) if (!grab_x(g, t->g, v->f, m, (int)k + face_of(tg), 0, 0, v->w, v->h, fm, ty, o + k * sl, row)) err(g, 0x502); return 0; }
static void copy_tex(GL *g, u32 tg, int m, int dx, int dy, int dz, int x, int y, u32 w, u32 h) { Tex *t = tex_cur(g, tg); int sm, sl; const GlFmt *f; GTex *s = read_tex(g, t && t->lv[m].f && t->lv[m].f->base == GF_DEPTH ? 0x100 : 0x4000, &sm, &sl, &f); if (!t || !s || !tex_ready(g, t)) { err(g, 0x502); return; } const GTexDesc *a = gtex_desc(s), *b = gtex_desc(t->g); if (x < 0) { dx -= x; w += (u32)x; x = 0; } if (y < 0) { dy -= y; h += (u32)y; y = 0; } if ((i32)w <= 0 || (i32)h <= 0) return; if (tg >= 0x8515 && tg <= 0x851A) dz = (int)(tg - 0x8515); bool d3 = b->type == 3;
    if (a->fmt == b->fmt && a->samples == 1) gfx_copy_tex(g->g, t->g, (u32)m, d3 ? 0 : (u32)dz, (VkOffset3D){ dx, dy, d3 ? dz : 0 }, s, (u32)sm, (u32)sl, (VkOffset3D){ x, y, 0 }, (VkExtent3D){ w, h, 1 });
    else { u8 *p = calloc((size_t)w * h, 16); if (!p) return; int un[8]; memcpy(un, g->unpack, sizeof un); memset(g->unpack, 0, sizeof un); g->unpack[0] = 1; bool z = f->base == GF_DEPTH || f->base == GF_DS; u32 fm = z ? 0x1902 : 0x1908; if (grab(g, s, f, sm, sl, x, y, w, h, fm, 0x1406, p, w * (z ? 4ull : 16ull))) tex_store(g, t, m, (u32)dx, (u32)dy, (u32)dz, w, h, 1, fm, 0x1406, p); memcpy(g->unpack, un, sizeof un); free(p); } }
L(glCopyTexImage2D) { u32 tg = U32(0); int m = I32(1); Tex *t = tex_cur(g, tg); const GlFmt *f = gl_fmt(g->d, U32(2), 0, 0); if (!t || !f || m < 0 || m > 15) { err(g, 0x501); return 0; } lv_def(t, m, U32(5), U32(6), tg >= 0x8515 && tg <= 0x851A ? 6 : 1, f); copy_tex(g, tg, m, 0, 0, 0, I32(3), I32(4), U32(5), U32(6)); if (t->automip) gen_mips(g, t); return 0; }
L(glCopyTexSubImage2D) { copy_tex(g, U32(0), I32(1) & 15, I32(2), I32(3), 0, I32(4), I32(5), U32(6), U32(7)); return 0; }
L(glCopyTexSubImage3D) { copy_tex(g, U32(0), I32(1) & 15, I32(2), I32(3), I32(4), I32(5), I32(6), U32(7), U32(8)); return 0; }
static GView *plain_view(GL *g, GTex *t, u32 m, u32 l, u32 use) { const GTexDesc *q = gtex_desc(t); GViewDesc v = { .tex = t, .type = q->layers > 1 ? VK_IMAGE_VIEW_TYPE_2D_ARRAY : VK_IMAGE_VIEW_TYPE_2D, .fmt = q->fmt, .mip = m, .mips = 1, .layer = l, .layers = 1 }; return gview_new(g->d, &v, use); }
G(glBlitFramebuffer) {
    int sx0 = I32(0), sy0 = I32(1), sx1 = I32(2), sy1 = I32(3), dx0 = I32(4), dy0 = I32(5), dx1 = I32(6), dy1 = I32(7); u32 bits = U32(8); bool lin = U32(9) == 0x2601; GView *rt[8], *ds; u32 w, h; bool noa[8]; int n = fb_views(g, g->dfb, rt, &ds, &w, &h, noa); if (n < 0) return 0; if ((sx1 < sx0) != (dx1 < dx0) || (sy1 < sy0) != (dy1 < dy0)) log_api("glBlitFramebuffer: lật ảnh chưa làm");
#define SWP(a, b) if (a > b) { int q_ = a; a = b; b = q_; }
    SWP(sx0, sx1) SWP(sy0, sy1) SWP(dx0, dx1) SWP(dy0, dy1) int m, l; const GlFmt *f;
    for (u32 bit = 0x4000; bit; bit = bit == 0x4000 ? 0x100 : 0) { if (!(bits & (bit == 0x100 ? 0x500 : bit))) continue; GTex *s = read_tex(g, bit, &m, &l, &f); if (!s) continue; const GTexDesc *q = gtex_desc(s); GTex *tmp = NULL; if (q->samples > 1) { GTexDesc r = *q; r.samples = 1; r.layers = 1; r.use = (bit == 0x100 ? G_DEPTH : G_RT) | G_SRV; tmp = gtex_new(g->d, &r, NULL); if (!tmp) continue; gfx_resolve(g->g, tmp, 0, 0, s, 0, (u32)l, q->fmt); s = tmp; m = l = 0; q = gtex_desc(s); }
        VkRect2D sr = { { MAX(sx0, 0), MAX(sy0, 0) }, { 0, 0 } }, dr = { { dx0, dy0 }, { (u32)(dx1 - dx0), (u32)(dy1 - dy0) } }; sr.extent.width = (u32)MAX(MIN(sx1, (int)MAX(q->w >> m, 1u)) - sr.offset.x, 0); sr.extent.height = (u32)MAX(MIN(sy1, (int)MAX(q->h >> m, 1u)) - sr.offset.y, 0); if ((int)sr.extent.width < sx1 - sx0 && dx1 - dx0 == sx1 - sx0) { dr.offset.x += sr.offset.x - sx0; dr.extent.width = sr.extent.width; } if ((int)sr.extent.height < sy1 - sy0 && dy1 - dy0 == sy1 - sy0) { dr.offset.y += sr.offset.y - sy0; dr.extent.height = sr.extent.height; }
        GView *sv = plain_view(g, s, (u32)m, (u32)l, G_SRV); if (sv && sr.extent.width && sr.extent.height) { if (bit == 0x100) { if (ds) gfx_blit(g->g, ds, &dr, sv, &sr, false); } else for (int k = 0; k < n; k++) if (rt[k]) gfx_blit(g->g, rt[k], &dr, sv, &sr, lin); } if (sv) gview_free(sv); if (tmp) gtex_free(tmp); }
    return 0;
}

// ======== shader và chương trình ========
static Sh *sh_get(GL *g, u32 n) { u32 *p = nm_get(&g->sh->prog, n); return p && p[0] == n && p[1] ? (Sh *)p : NULL; } // Sh và Prog chung một dãy tên; Prog có ô thứ hai bằng 0
typedef struct { u32 name, zero; Prog p; } PBox;
static Prog *pr_get(GL *g, u32 n) { u32 *p = nm_get(&g->sh->prog, n); return p && !p[1] ? &((PBox *)p)->p : NULL; }
G(glCreateShader) { u32 t = U32(0); if (t != 0x8B30 && t != 0x8B31 && t != 0x8DD9) { err(g, 0x500); return 0; } Sh *s = calloc(1, sizeof *s); if (!s) return 0; s->name = nm_new(&g->sh->prog); s->type = t; s->refs = 1; nm_set(&g->sh->prog, s->name, s); return s->name; }
static void sh_put(GL *g, Sh *s) { if (--s->refs) return; if (nm_get(&g->sh->prog, s->name) == s) nm_set(&g->sh->prog, s->name, NULL); gsl_free(&s->u); free(s->src); free(s); }
G(glShaderSource) { Sh *s = sh_get(g, U32(0)); int n = I32(1); const char *const *p = P(const char *const, 2); const i32 *l = P(i32, 3); if (!s) { err(g, 0x501); return 0; } size_t z = 0; for (int k = 0; k < n; k++) z += l && l[k] >= 0 ? (size_t)l[k] : strlen(p[k]); char *q = malloc(z + 1); if (!q) return 0; size_t at = 0; for (int k = 0; k < n; k++) { size_t m = l && l[k] >= 0 ? strnlen(p[k], (size_t)l[k]) : strlen(p[k]); memcpy(q + at, p[k], m); at += m; } q[at] = 0; free(s->src); s->src = q; s->n = at; return 0; }
static int sh_stage(u32 t) { return t == 0x8B31 ? SH_VS : t == 0x8DD9 ? SH_GS : SH_PS; }
G(glCompileShader) { Sh *s = sh_get(g, U32(0)); if (!s) { err(g, 0x501); return 0; } gsl_free(&s->u); s->compiled = gsl_compile(s->src ? s->src : "", s->n, sh_stage(s->type), NULL, &s->u); if (!s->compiled) log_api("shader %u: %s", s->name, s->u.log ? s->u.log : ""); return 0; }
static void put_log(const char *s, i32 cap, i32 *len, char *o) { int n = s ? (int)strlen(s) : 0; if (cap <= 0) { if (len) *len = 0; return; } n = MIN(n, cap - 1); if (o) { if (n) memcpy(o, s, (size_t)n); o[n] = 0; } if (len) *len = n; }
G(glGetShaderiv) { Sh *s = sh_get(g, U32(0)); i32 *o = P(i32, 2); if (!s) { err(g, 0x501); return 0; } switch (U32(1)) { case 0x8B4F: *o = (i32)s->type; break; case 0x8B80: *o = s->del; break; case 0x8B81: *o = s->compiled; break; case 0x8B84: *o = s->u.log ? (i32)strlen(s->u.log) + 1 : 0; break; case 0x8B88: *o = s->src ? (i32)s->n + 1 : 0; break; default: err(g, 0x500); } return 0; }
G(glGetShaderInfoLog) { Sh *s = sh_get(g, U32(0)); if (s) put_log(s->u.log, I32(1), P(i32, 2), P(char, 3)); return 0; }
G(glGetShaderSource) { Sh *s = sh_get(g, U32(0)); if (s) put_log(s->src, I32(1), P(i32, 2), P(char, 3)); return 0; }
G(glDeleteShader) { Sh *s = sh_get(g, U32(0)); if (s && !s->del) { s->del = true; sh_put(g, s); } return 0; }
G(glIsShader) { return sh_get(g, U32(0)) != NULL; } G(glIsProgram) { return pr_get(g, U32(0)) != NULL; }
G(glCreateProgram) { PBox *p = calloc(1, sizeof *p); if (!p) return 0; p->name = p->p.name = nm_new(&g->sh->prog); nm_set(&g->sh->prog, p->name, p); return p->name; }
G(glAttachShader) { Prog *p = pr_get(g, U32(0)); Sh *s = sh_get(g, U32(1)); if (!p || !s) { err(g, 0x501); return 0; } if (p->nsh == 8) { err(g, 0x502); return 0; } p->sh[p->nsh++] = s; s->refs++; return 0; }
G(glDetachShader) { Prog *p = pr_get(g, U32(0)); u32 n = U32(1); if (p) for (int k = 0; k < p->nsh; k++) if (p->sh[k]->name == n) { Sh *s = p->sh[k]; memmove(p->sh + k, p->sh + k + 1, (size_t)(--p->nsh - k) * sizeof *p->sh); sh_put(g, s); break; } return 0; }
static void bnd_add(Bnd **a, int *n, const char *s, int loc) { for (int k = 0; k < *n; k++) if (!strcmp((*a)[k].name, s)) { (*a)[k].loc = loc; return; } Bnd *b = realloc(*a, (size_t)(*n + 1) * sizeof *b); if (!b) return; *a = b; b[(*n)++] = (Bnd){ strdup(s), loc }; }
static int bnd_get(const Bnd *a, int n, const char *s) { for (int k = 0; k < n; k++) if (!strcmp(a[k].name, s)) return a[k].loc; return -1; }
G(glBindAttribLocation) { Prog *p = pr_get(g, U32(0)); if (p) bnd_add(&p->ab, &p->nab, P(char, 2), I32(1)); return 0; }
G(glBindFragDataLocation) { Prog *p = pr_get(g, U32(0)); if (p) bnd_add(&p->fb, &p->nfb, P(char, 2), I32(1)); return 0; }
G(glTransformFeedbackVaryings) { Prog *p = pr_get(g, U32(0)); if (!p) return 0; for (int k = 0; k < p->nxv; k++) free(p->xv[k]); p->nxv = MIN(I32(1), 64); p->xv = realloc(p->xv, 64 * sizeof(char *)); for (int k = 0; k < p->nxv; k++) p->xv[k] = strdup(P(char *, 2)[k]); p->xmode = U32(3); return 0; }
static void unlink_prog(Prog *p) { if (p->vs) gshader_free(p->vs); if (p->gs) gshader_free(p->gs); for (int k = 0; k < p->nfs; k++) if (p->fs[k].s) gshader_free(p->fs[k].s); p->vs = p->gs = NULL; p->nfs = 0; for (int k = 0; k < p->nu; k++) { free(p->u[k].name); free(p->u[k].samp); } free(p->u); free(p->b); free(p->locs); free(p->log); free(p->data); for (int k = 0; k < p->nvl; k++) free(p->vl[k].name); free(p->vl); p->vl = NULL; p->nvl = 0; p->u = NULL; p->b = NULL; p->locs = NULL; p->log = NULL; p->data = NULL; p->nu = p->nb = p->nlocs = 0; p->size = 0; p->linked = false; for (int k = 0; k < 3; k++) if (p->own[k]) { gsl_free(&p->us[k]); p->own[k] = false; } p->attr_n = 0; p->uses_gl = false; p->ver++; }
static void link_log(Prog *p, const char *s) { size_t a = p->log ? strlen(p->log) : 0, n = strlen(s); char *q = realloc(p->log, a + n + 1); if (q) { p->log = q; memcpy(q + a, s, n + 1); } }
static const int st_of[3] = { SH_VS, SH_GS, SH_PS };
static int loc_cb(void *who, int kind, const char *name) {
    Prog *p = who; int st = p->stage_now; // 0 VS, 1 GS, 2 PS
    if (kind == GV_IN && st == 0) { for (int k = 0; k < p->attr_n; k++) if (!strcmp(p->attr[k].name, name)) { for (int j = 0; j < 32; j++) if (p->asrc[j] == p->attr[k].loc + 1 && !p->abase[j]) return j; } return 31; }
    if (kind == GV_OUT && st == 2) { for (int k = 0; k < p->nvl; k++) if (p->vl[k].name[0] == '>' && !strcmp(p->vl[k].name + 1, name)) return p->vl[k].loc; return 0; }
    if (kind == GV_IN || kind == GV_OUT) { for (int k = 0; k < p->nvl; k++) if (!strcmp(p->vl[k].name, name)) return p->vl[k].loc; return 31; }
    if (kind == GV_UNIFORM) { for (int k = 0; k < p->nvl; k++) if (p->vl[k].name[0] == '$' && !strcmp(p->vl[k].name + 1, name)) return p->vl[k].loc; if (!strcmp(name, "gl_vgAlphaRef")) return (int)p->size - 16; return -1; }
    if (kind == GV_SAMPLER) { char b[300]; snprintf(b, sizeof b, "%c%s", '1' + st, name); for (int k = 0; k < p->nvl; k++) if (!strcmp(p->vl[k].name, b)) return p->vl[k].loc; return -1; }
    for (int k = 0; k < p->nb; k++) if (p->b[k].ssbo == (kind == GV_SSBO) && !strcmp(p->b[k].name, name)) return p->b[k].reg[st]; return -1;
}
static int xfb_cb(void *who, const char *name, u32 *buffer, u32 *stride) { Prog *p = who; u32 at = 0, tot = 0; int hit = -1, hb = 0; bool sep = p->xmode == 0x8C8D; for (int k = 0; k < p->nxv; k++) { u32 n = 16; for (int s = 0; s < 2; s++) if (p->st[s]) { const GUnit *u = &p->st[s]->u; for (int j = 0; j < u->nv; j++) if (u->v[j].kind == GV_OUT) { const char *b = p->xv[k]; size_t z = strcspn(b, "["); if (!strncmp(u->v[j].name, b, z) && !u->v[j].name[z]) { const GTy *t = u->v[j].t; u32 a = 1; while (t->b == GB_ARRAY) { a *= (u32)t->len; t = t->el; } n = a * t->r * t->c * 4u; } } } if (!strcmp(p->xv[k], name)) { hit = sep ? 0 : (int)at; hb = sep ? k : 0; if (sep) tot = n; } if (!sep) tot += n; at += n; } *buffer = (u32)hb; *stride = tot; return hit; }
static VLoc *vl_add(Prog *p, const char *pre, const char *name, int loc, int slots) { char b[320]; snprintf(b, sizeof b, "%s%s", pre, name); for (int k = 0; k < p->nvl; k++) if (!strcmp(p->vl[k].name, b)) { p->vl[k].slots = MAX(p->vl[k].slots, slots); return &p->vl[k]; } VLoc *v = realloc(p->vl, (size_t)(p->nvl + 1) * sizeof *v); if (!v) return NULL; p->vl = v; v[p->nvl] = (VLoc){ .name = strdup(b), .loc = loc, .slots = slots }; return &v[p->nvl++]; }
static u32 gl_type(const GTy *t) { static const u16 f[] = { 0x1406, 0x8B50, 0x8B51, 0x8B52 }, i[] = { 0x1404, 0x8B53, 0x8B54, 0x8B55 }, u[] = { 0x1405, 0x8DC6, 0x8DC7, 0x8DC8 }, b[] = { 0x8B56, 0x8B57, 0x8B58, 0x8B59 }, m[3][3] = { { 0x8B5A, 0x8B65, 0x8B66 }, { 0x8B67, 0x8B5B, 0x8B68 }, { 0x8B69, 0x8B6A, 0x8B5C } }; if (t->b == GB_SAMPLER) { static const u16 s[] = { [DIM_1D] = 0x8B5D, [DIM_2D] = 0x8B5E, [DIM_3D] = 0x8B5F, [DIM_CUBE] = 0x8B60, [DIM_1DA] = 0x8DC0, [DIM_2DA] = 0x8DC1, [DIM_TBUF] = 0x8DC2, [DIM_2DMS] = 0x9108, [DIM_2DMSA] = 0x910B, [DIM_CUBEA] = 0x900C }, h[] = { [DIM_1D] = 0x8B61, [DIM_2D] = 0x8B62, [DIM_CUBE] = 0x8DC5, [DIM_1DA] = 0x8DC3, [DIM_2DA] = 0x8DC4, [DIM_CUBEA] = 0x900D }; if (t->rect) return t->shadow ? 0x8B64 : 0x8B63; if (t->shadow) return h[t->dim]; if (t->comp && t->dim >= DIM_1D && t->dim != DIM_2DMS) { static const u8 o[] = { [DIM_1D] = 0, [DIM_2D] = 1, [DIM_3D] = 2, [DIM_CUBE] = 3, [DIM_1DA] = 5, [DIM_2DA] = 6 }; return (t->comp == 1 ? 0x8DC9u : 0x8DD1u) + (t->dim < 12 ? o[t->dim] : 0u); } return s[t->dim]; } if (t->c > 1) return m[t->c - 2][t->r - 2]; return t->b == GB_FLOAT ? f[t->r - 1] : t->b == GB_INT ? i[t->r - 1] : t->b == GB_UINT ? u[t->r - 1] : b[t->r - 1]; }
static void uni_leaf(Prog *p, const char *name, GTy *t, u32 off) { // trải uniform thành từng lá như glGetActiveUniform kể
    if (t->b == GB_STRUCT) { u32 at = 0; for (int k = 0; k < t->nf; k++) { GTy *f = t->f[k].t; u32 a = gsl_align(f, false, false); at = (at + a - 1) / a * a; char b[256]; snprintf(b, sizeof b, "%s.%s", name, t->f[k].name); GTy *e = f; while (e->b == GB_ARRAY) e = e->el; if (e->b != GB_SAMPLER) uni_leaf(p, b, f, off + at); at += gsl_size(f, false, false); } return; }
    if (t->b == GB_ARRAY && (t->el->b == GB_STRUCT || t->el->b == GB_ARRAY)) { for (int k = 0; k < t->len; k++) { char b[256]; snprintf(b, sizeof b, "%s[%d]", name, k); uni_leaf(p, b, t->el, off + (u32)k * gsl_stride(t, false, false)); } return; }
    for (int k = 0; k < p->nu; k++) if (!strcmp(p->u[k].name, name)) return; Uni *u = realloc(p->u, (size_t)(p->nu + 1) * sizeof *u); if (!u) return; p->u = u; u += p->nu++; memset(u, 0, sizeof *u); u->name = strdup(name); u->t = t->b == GB_ARRAY ? t->el : t; u->n = t->b == GB_ARRAY ? t->len : 1; u->off = (int)off; u->stride = t->b == GB_ARRAY ? (int)gsl_stride(t, false, false) : 0; u->loc = -1; u->glt = gl_type(u->t); u->gl = !strncmp(name, "gl_", 3);
    if (u->t->b == GB_SAMPLER) u->samp = calloc((size_t)u->n, 4);
}
static void log_free(GUnit *u) { free(u->log); u->log = NULL; u->log_n = 0; }
static GShader *build(GL *g, Prog *p, int st, const GLink *ln, char **why) { GUnit u; p->stage_now = st; GShader *s = NULL; if (gsl_compile(p->st[st]->src, p->st[st]->n, st_of[st], ln, &u) && u.sh.code) s = gshader_new(g->d, &u.sh); if (!s && why) { *why = u.log; u.log = NULL; } gsl_free(&u); return s; }
static GShader *fs_get(GL *g, Prog *p, int alpha, bool flat) { for (int k = 0; k < p->nfs; k++) if (p->fs[k].alpha == alpha && p->fs[k].flat == flat) return p->fs[k].s; if (!p->st[2] || p->nfs == 12) return p->nfs ? p->fs[0].s : NULL; GLink ln = { .who = p, .loc = loc_cb, .alpha = alpha, .flat = flat }; char *why = NULL; GShader *s = build(g, p, 2, &ln, &why); if (!s) { link_log(p, why ? why : "fragment shader failed to link\n"); free(why); } p->fs[p->nfs++] = (Var){ alpha, flat, s }; return s; }
static bool link_prog(GL *g, Prog *p) {
    unlink_prog(p); p->st[0] = p->st[1] = p->st[2] = NULL; for (int k = 0; k < p->nsh; k++) { Sh *s = p->sh[k]; if (!s->compiled) { link_log(p, "ERROR: an attached shader is not compiled\n"); return false; } int j = s->type == 0x8B31 ? 0 : s->type == 0x8DD9 ? 1 : 2; if (!p->st[j] || strstr(s->src, "main")) p->st[j] = s; }
    if (!p->st[0]) { link_log(p, "ERROR: no vertex shader\n"); return false; } u32 at = 0; int ul = 0; memset(p->asrc, 0, sizeof p->asrc); memset(p->abase, 0, sizeof p->abase);
    for (int s = 0; s < 3; s++) if (p->st[s]) { const GUnit *u = &p->st[s]->u; int reg = 0, breg = 1, sreg = 0;
        for (int k = 0; k < u->nv; k++) { const GVar *v = &u->v[k]; char pre[2] = { (char)('1' + s), 0 };
            if (v->kind == GV_UNIFORM) { bool have = false; for (int j = 0; j < p->nvl; j++) have |= p->vl[j].name[0] == '$' && !strcmp(p->vl[j].name + 1, v->name); if (have) continue; u32 a = gsl_align(v->t, false, false); at = (at + a - 1) / a * a; vl_add(p, "$", v->name, (int)at, 0); int n0 = p->nu; uni_leaf(p, v->name, v->t, at); at += MAX(gsl_size(v->t, false, false), 4u); if (v->loc >= 0) for (int j = n0, l = v->loc; j < p->nu; j++) { p->u[j].loc = l; l += p->u[j].n; } p->uses_gl |= !strncmp(v->name, "gl_", 3); }
            else if (v->kind == GV_SAMPLER) { if (v->reg < 0 && k) {} GTy *e = v->t; int n = 1; while (e->b == GB_ARRAY) { n *= e->len; e = e->el; } vl_add(p, pre, v->name, reg, 0); uni_leaf(p, v->name, v->t, 0); for (int j = 0; j < p->nu; j++) if (!strcmp(p->u[j].name, v->name) && p->u[j].nat < 3) { p->u[j].at[p->u[j].nat].st = (u8)s; p->u[j].at[p->u[j].nat++].reg = (u8)reg; if (v->binding >= 0) for (int q = 0; q < n; q++) p->u[j].samp[q] = v->binding + q; } reg += n; }
            else if (v->kind == GV_UBO || v->kind == GV_SSBO) { bool ss = v->kind == GV_SSBO; int j = 0, n = v->t->b == GB_ARRAY ? v->t->len : 1; while (j < p->nb && (strcmp(p->b[j].name, v->name) || p->b[j].ssbo != ss)) j++; if (j == p->nb) { UBlk *b = realloc(p->b, (size_t)(p->nb + 1) * sizeof *b); if (!b) return false; p->b = b; b[p->nb++] = (UBlk){ .name = v->name, .bind = MAX(v->binding, 0), .size = (int)v->size, .reg = { -1, -1, -1 }, .count = n, .t = v->t, .ssbo = ss }; } p->b[j].reg[s] = ss ? sreg : breg; if (ss) sreg += n; else breg += n; }
            else if (v->kind == GV_OUT && s < 2) { (void)ul; vl_add(p, "", v->name, -1, gsl_slots(v->t)); } else if (v->kind == GV_IN && s == 2) vl_add(p, "", v->name, -1, gsl_slots(v->t)); else if (v->kind == GV_IN && s == 1) vl_add(p, "", v->name, -1, gsl_slots(v->t->b == GB_ARRAY ? v->t->el : v->t)); } }
    int next = 0; for (int s = 0; s < 3; s++) if (p->st[s]) for (int k = 0; k < p->st[s]->u.nv; k++) { const GVar *v = &p->st[s]->u.v[k]; if ((v->kind == GV_OUT && s < 2) || (v->kind == GV_IN && s)) { for (int j = 0; j < p->nvl; j++) if (!strcmp(p->vl[j].name, v->name) && p->vl[j].loc < 0) { p->vl[j].loc = next; next += p->vl[j].slots; } } } if (next > 32) { link_log(p, "ERROR: too many varyings\n"); return false; }
    // vị trí thuộc tính: shader tự ghi, rồi glBindAttribLocation, rồi chỗ trống đầu tiên
    static const char *const old[] = { "gl_Vertex", "gl_Normal", "gl_Color", "gl_SecondaryColor", "gl_FogCoord" }; u32 used = 0; const GUnit *vu = &p->st[0]->u; for (int pass = 0; pass < 2; pass++) for (int k = 0; k < vu->nv; k++) { const GVar *v = &vu->v[k]; if (v->kind != GV_IN || p->attr_n == 32) continue; int loc = -1, n = gsl_slots(v->t); for (int j = 0; j < 5; j++) if (!strcmp(v->name, old[j])) loc = A_POS + j; if (!strncmp(v->name, "gl_MultiTexCoord", 16)) loc = A_TEX + (v->name[16] - '0'); if (loc < 0) loc = v->loc >= 0 ? v->loc : bnd_get(p->ab, p->nab, v->name); if ((loc >= 0) != !pass) continue; if (loc < 0) { for (loc = 0; loc + n <= 16 && (used >> loc & ((1u << n) - 1)); loc++) {} if (loc + n > 16) { link_log(p, "ERROR: too many attributes\n"); return false; } } used |= ((1u << n) - 1) << loc; snprintf(p->attr[p->attr_n].name, 64, "%s", v->name); p->attr[p->attr_n].t = v->t; p->attr[p->attr_n++].loc = loc; }
    int vk = 0; for (int k = 0; k < p->attr_n; k++) for (int j = 0; j < gsl_slots(p->attr[k].t) && vk < 31; j++) { p->abase[vk] = j; p->asrc[vk++] = p->attr[k].loc + 1; }
    if (p->st[2]) { const GUnit *u = &p->st[2]->u; u32 o = 0; p->frag_color = u->frag_color; for (int pass = 0; pass < 2; pass++) for (int k = 0; k < u->nv; k++) { const GVar *v = &u->v[k]; if (v->kind != GV_OUT) continue; int loc = v->loc >= 0 ? v->loc : bnd_get(p->fb, p->nfb, v->name); if (v->builtin) loc = 0; if ((loc >= 0) != !pass) continue; if (loc < 0) for (loc = 0; o >> loc & 1; loc++) {} o |= 1u << loc; vl_add(p, ">", v->name, loc, 0); } }
    p->size = (at + 31) & ~15u; p->data = calloc(1, p->size); if (!p->data) return false; for (int s = 0; s < 3; s++) if (p->st[s]) for (int k = 0; k < p->st[s]->u.nv; k++) { const GVar *v = &p->st[s]->u.v[k]; if (v->kind == GV_UNIFORM && v->init) for (int j = 0; j < p->nu; j++) if (!strcmp(p->u[j].name, v->name)) for (int q = 0; q < v->t->c; q++) memcpy(p->data + p->u[j].off + q * 16, v->init + q * v->t->r, v->t->r * 4u); }
    int hi = 0; for (int k = 0; k < p->nu; k++) if (p->u[k].loc >= 0) hi = MAX(hi, p->u[k].loc + p->u[k].n); for (int k = 0; k < p->nu; k++) if (p->u[k].loc < 0 && !p->u[k].gl) { p->u[k].loc = hi; hi += p->u[k].n; } p->locs = malloc((size_t)(hi + 1) * 4); if (!p->locs) return false; p->nlocs = hi; for (int k = 0; k < hi; k++) p->locs[k] = -1; for (int k = 0; k < p->nu; k++) if (p->u[k].loc >= 0) for (int q = 0; q < p->u[k].n; q++) p->locs[p->u[k].loc + q] = k;
    GLink ln = { .who = p, .loc = loc_cb, .last = !p->st[1], .xfb = p->nxv && !p->st[1] ? xfb_cb : NULL }; char *why = NULL; p->vs = build(g, p, 0, &ln, &why); if (p->vs && p->st[1]) { ln.last = true; ln.xfb = p->nxv ? xfb_cb : NULL; p->gs = build(g, p, 1, &ln, &why); } if (!p->vs || (p->st[1] && !p->gs)) { link_log(p, why ? why : "ERROR: link failed\n"); free(why); return false; }
    if (p->st[2] && !fs_get(g, p, 0, false)) return false; p->ffver = 0; p->ver++; return p->linked = true;
}
G(glLinkProgram) { Prog *p = pr_get(g, U32(0)); if (!p) { err(g, 0x501); return 0; } if (!link_prog(g, p)) log_api("nối chương trình %u: %s", p->name, p->log ? p->log : ""); return 0; }
G(glUseProgram) { u32 n = U32(0); Prog *p = pr_get(g, n); if (n && !p) { err(g, 0x501); return 0; } if (p && !p->linked) { err(g, 0x502); return 0; } g->prog = p; return 0; }
G(glDeleteProgram) { Prog *p = pr_get(g, U32(0)); if (!p || g->prog == p) return 0; PBox *b = nm_get(&g->sh->prog, U32(0)); unlink_prog(p); for (int k = 0; k < p->nsh; k++) sh_put(g, p->sh[k]); nm_set(&g->sh->prog, U32(0), NULL); if (p->upl) gbuf_free(p->upl); free(b); return 0; }
G(glValidateProgram) { return 0; }
G(glGetProgramiv) { Prog *p = pr_get(g, U32(0)); i32 *o = P(i32, 2); if (!p) { err(g, 0x501); return 0; } int n = 0, m = 0; for (int k = 0; k < p->nu; k++) if (!p->u[k].gl) { n++; m = MAX(m, (int)strlen(p->u[k].name) + 4); } switch (U32(1)) { case 0x8B80: *o = p->del; break; case 0x8B82: *o = p->linked; break; case 0x8B83: *o = 1; break; case 0x8B84: *o = p->log ? (i32)strlen(p->log) + 1 : 0; break; case 0x8B85: *o = p->nsh; break; case 0x8B86: *o = n; break; case 0x8B87: *o = m; break; case 0x8B89: *o = p->attr_n; break; case 0x8B8A: *o = 64; break; case 0x8A36: *o = 0; for (int k = 0; k < p->nb; k++) *o += !p->b[k].ssbo; break; case 0x8A35: *o = 128; break; case 0x8C83: *o = p->nxv; break; case 0x8C7F: *o = (i32)p->xmode; break; case 0x8916: *o = p->st[1] ? p->st[1]->u.gs_max : 0; break; default: *o = 0; } return 0; }
G(glGetProgramInfoLog) { Prog *p = pr_get(g, U32(0)); if (p) put_log(p->log, I32(1), P(i32, 2), P(char, 3)); return 0; }
G(glGetAttachedShaders) { Prog *p = pr_get(g, U32(0)); if (!p) return 0; int n = MIN(I32(1), p->nsh); if (P(i32, 2)) *P(i32, 2) = n; for (int k = 0; k < n; k++) P(u32, 3)[k] = p->sh[k]->name; return 0; }
G(glGetAttribLocation) { Prog *p = pr_get(g, U32(0)); const char *s = P(char, 1); if (p) for (int k = 0; k < p->attr_n; k++) if (!strcmp(p->attr[k].name, s) && p->attr[k].loc < 16) return (u64)(u32)p->attr[k].loc; return (u32)-1; }
G(glGetFragDataLocation) { Prog *p = pr_get(g, U32(0)); const char *s = P(char, 1); if (p) for (int k = 0; k < p->nvl; k++) if (p->vl[k].name[0] == '>' && !strcmp(p->vl[k].name + 1, s)) return (u64)(u32)p->vl[k].loc; return (u32)-1; }
G(glGetUniformLocation) { Prog *p = pr_get(g, U32(0)); const char *s = P(char, 1); if (!p || !p->linked) { err(g, p ? 0x502 : 0x501); return (u32)-1; } size_t n = strlen(s); int idx = 0; const char *b = strrchr(s, '['); bool tail = b && s[n - 1] == ']'; if (tail) idx = atoi(b + 1); for (int k = 0; k < p->nu; k++) { const Uni *u = &p->u[k]; if (u->gl) continue; if (!strcmp(u->name, s)) return (u32)u->loc; if (tail && strlen(u->name) == (size_t)(b - s) && !strncmp(u->name, s, (size_t)(b - s)) && u->stride + (u->samp ? 1 : 0) && idx < u->n) return (u32)(u->loc + idx); } return (u32)-1; }
G(glGetActiveUniform) { Prog *p = pr_get(g, U32(0)); u32 i = U32(1); if (!p) return 0; for (int k = 0; k < p->nu; k++) { Uni *u = &p->u[k]; if (u->gl || i--) continue; char b[300]; snprintf(b, sizeof b, "%s%s", u->name, u->n > 1 || u->stride ? "[0]" : ""); if (P(i32, 4)) *P(i32, 4) = u->n; if (P(u32, 5)) *P(u32, 5) = u->glt; put_log(b, I32(2), P(i32, 3), P(char, 6)); return 0; } err(g, 0x501); return 0; }
G(glGetActiveAttrib) { Prog *p = pr_get(g, U32(0)); u32 i = U32(1); if (!p || i >= (u32)p->attr_n) { err(g, 0x501); return 0; } if (P(i32, 4)) *P(i32, 4) = 1; if (P(u32, 5)) *P(u32, 5) = gl_type(p->attr[i].t->b == GB_ARRAY ? p->attr[i].t->el : p->attr[i].t); put_log(p->attr[i].name, I32(2), P(i32, 3), P(char, 6)); return 0; }
G(glGetUniformBlockIndex) { Prog *p = pr_get(g, U32(0)); const char *s = P(char, 1); int i = 0; if (p) for (int k = 0; k < p->nb; k++) { if (p->b[k].ssbo) continue; if (!strcmp(p->b[k].name, s)) return (u64)i; i++; } return 0xffffffffu; }
G(glUniformBlockBinding) { Prog *p = pr_get(g, U32(0)); u32 i = U32(1); if (p) for (int k = 0; k < p->nb; k++) if (!p->b[k].ssbo && !i--) { p->b[k].bind = I32(2); return 0; } err(g, 0x501); return 0; }
G(glGetActiveUniformBlockiv) { Prog *p = pr_get(g, U32(0)); u32 i = U32(1); i32 *o = P(i32, 3); if (p) for (int k = 0; k < p->nb; k++) if (!p->b[k].ssbo && !i--) { UBlk *b = &p->b[k]; GTy *t = b->t->b == GB_ARRAY ? b->t->el : b->t; switch (U32(2)) { case 0x8A3F: *o = b->bind; break; case 0x8A40: *o = b->size; break; case 0x8A41: *o = (i32)strlen(b->name) + 1; break; case 0x8A42: *o = t->nf; break; default: *o = 1; } return 0; } err(g, 0x501); return 0; }
G(glGetActiveUniformBlockName) { Prog *p = pr_get(g, U32(0)); u32 i = U32(1); if (p) for (int k = 0; k < p->nb; k++) if (!p->b[k].ssbo && !i--) { put_log(p->b[k].name, I32(2), P(i32, 3), P(char, 4)); return 0; } return 0; }
static void uni_set(GL *g, Prog *p, int loc, int n, const void *v, int kind, int comps, int cols, bool tr) { // kind: GB_FLOAT, GB_INT, GB_UINT
    if (loc < 0) return; if (!p || !p->linked) { err(g, 0x502); return; } if (loc >= p->nlocs || p->locs[loc] < 0) { err(g, 0x502); return; } Uni *u = &p->u[p->locs[loc]]; int e = loc - u->loc; if (n < 0) { err(g, 0x501); return; } n = MIN(n, u->n - e);
    if (u->samp) { if (kind == GB_FLOAT) { err(g, 0x502); return; } memcpy(u->samp + e, v, (size_t)n * 4); return; } const GTy *t = u->t; if (t->r * t->c != comps * cols || t->c != cols) { err(g, 0x502); return; } p->ver++; const u32 *s = v; for (int k = 0; k < n; k++, s += comps * cols) { u8 *d = p->data + u->off + (e + k) * u->stride; if (cols > 1) { for (int x = 0; x < cols; x++) for (int y = 0; y < comps; y++) memcpy(d + x * 16 + y * 4, tr ? s + y * cols + x : s + x * comps + y, 4); continue; } for (int j = 0; j < comps; j++) { u32 w = s[j]; float f; memcpy(&f, &w, 4); if (t->b == GB_BOOL) w = kind == GB_FLOAT ? f != 0 : w != 0; else if (t->b == GB_FLOAT && kind != GB_FLOAT) { f = kind == GB_INT ? (float)(i32)w : (float)w; memcpy(&w, &f, 4); } else if (t->b != GB_FLOAT && kind == GB_FLOAT) w = (u32)(i32)f; memcpy(d + j * 4, &w, 4); } }
}
#define UNI(n) G(glUniform##n##f) { float v[4] = { 0 }; for (int k = 0; k < n; k++) v[k] = argf(c, 1 + k); uni_set(g, g->prog, I32(0), 1, v, GB_FLOAT, n, 1, false); return 0; } G(glUniform##n##i) { u32 v[4] = { 0 }; for (int k = 0; k < n; k++) v[k] = U32(1 + k); uni_set(g, g->prog, I32(0), 1, v, GB_INT, n, 1, false); return 0; } G(glUniform##n##ui) { u32 v[4] = { 0 }; for (int k = 0; k < n; k++) v[k] = U32(1 + k); uni_set(g, g->prog, I32(0), 1, v, GB_UINT, n, 1, false); return 0; } \
    G(glUniform##n##fv) { uni_set(g, g->prog, I32(0), I32(1), P(void, 2), GB_FLOAT, n, 1, false); return 0; } G(glUniform##n##iv) { uni_set(g, g->prog, I32(0), I32(1), P(void, 2), GB_INT, n, 1, false); return 0; } G(glUniform##n##uiv) { uni_set(g, g->prog, I32(0), I32(1), P(void, 2), GB_UINT, n, 1, false); return 0; }
UNI(1) UNI(2) UNI(3) UNI(4)
#define UNM(n, col, row) G(glUniformMatrix##n##fv) { uni_set(g, g->prog, I32(0), I32(1), P(void, 3), GB_FLOAT, row, col, U32(2) & 255); return 0; }
UNM(2, 2, 2) UNM(3, 3, 3) UNM(4, 4, 4) UNM(2x3, 2, 3) UNM(3x2, 3, 2) UNM(2x4, 2, 4) UNM(4x2, 4, 2) UNM(3x4, 3, 4) UNM(4x3, 4, 3)
G(glGetUniformfv) { Prog *p = pr_get(g, U32(0)); int l = I32(1); float *o = P(float, 2); if (!p || l < 0 || l >= p->nlocs || p->locs[l] < 0) { err(g, 0x502); return 0; } Uni *u = &p->u[p->locs[l]]; if (u->samp) { o[0] = (float)u->samp[l - u->loc]; return 0; } const u8 *d = p->data + u->off + (l - u->loc) * u->stride; for (int x = 0; x < u->t->c; x++) for (int y = 0; y < u->t->r; y++) { u32 w; memcpy(&w, d + x * 16 + y * 4, 4); if (u->t->b == GB_FLOAT) memcpy(o++, &w, 4); else *o++ = (float)(i32)w; } return 0; }
G(glGetUniformiv) { Prog *p = pr_get(g, U32(0)); int l = I32(1); i32 *o = P(i32, 2); if (!p || l < 0 || l >= p->nlocs || p->locs[l] < 0) { err(g, 0x502); return 0; } Uni *u = &p->u[p->locs[l]]; if (u->samp) { o[0] = u->samp[l - u->loc]; return 0; } const u8 *d = p->data + u->off + (l - u->loc) * u->stride; for (int y = 0; y < u->t->r; y++) { u32 w; memcpy(&w, d + y * 4, 4); float f; memcpy(&f, &w, 4); o[y] = u->t->b == GB_FLOAT ? (i32)f : (i32)w; } return 0; }

// ======== ma trận ========
static void m_id(float *m) { memset(m, 0, 64); m[0] = m[5] = m[10] = m[15] = 1; }
static void m_mul(float *o, const float *a, const float *b) { float r[16]; for (int c = 0; c < 4; c++) for (int j = 0; j < 4; j++) r[c * 4 + j] = a[j] * b[c * 4] + a[4 + j] * b[c * 4 + 1] + a[8 + j] * b[c * 4 + 2] + a[12 + j] * b[c * 4 + 3]; memcpy(o, r, 64); }
// Nửa trái chứa ma trận theo hàng. Khi thành công, nửa phải chứa nghịch đảo.
// GLU cần phân biệt ma trận suy biến với ma trận đơn vị và giữ độ chính xác double.
static bool m_inverse_rows(double a[4][8]) {
    for (int i = 0; i < 4; i++) for (int j = 0; j < 4; j++) a[i][4 + j] = i == j;
    for (int i = 0; i < 4; i++) {
        int p = i;
        for (int k = i + 1; k < 4; k++) if (fabs(a[k][i]) > fabs(a[p][i])) p = k;
        if (a[p][i] == 0) return false;
        if (p != i) for (int j = 0; j < 8; j++) {
            double t = a[i][j]; a[i][j] = a[p][j]; a[p][j] = t;
        }
        double q = 1 / a[i][i];
        for (int j = 0; j < 8; j++) a[i][j] *= q;
        for (int k = 0; k < 4; k++) if (k != i) {
            double f = a[k][i];
            for (int j = 0; j < 8; j++) a[k][j] -= f * a[i][j];
        }
    }
    return true;
}
static void m_inv(float *o, const float *m) {
    double a[4][8];
    for (int i = 0; i < 4; i++) for (int j = 0; j < 4; j++) a[i][j] = m[j * 4 + i];
    if (!m_inverse_rows(a)) { m_id(o); return; }
    for (int i = 0; i < 4; i++) for (int j = 0; j < 4; j++) o[j * 4 + i] = (float)a[i][4 + j];
}
static void m_vec(float *o, const float *m, const float *v) { float r[4]; for (int j = 0; j < 4; j++) r[j] = m[j] * v[0] + m[4 + j] * v[1] + m[8 + j] * v[2] + m[12 + j] * v[3]; memcpy(o, r, 16); }
static Stk *stk(GL *g) { return g->mm == 0x1701 ? &g->pj : g->mm == 0x1702 ? &g->tx[g->act & 7] : &g->mv; }
static float *top(Stk *s) { return s->m[s->n]; }
static void gl_state(GL *g, Prog *p) { // điền các uniform gl_* từ trạng thái kiểu cũ
    if (!p->uses_gl || p->ffver == g->ffver) return; p->ffver = g->ffver; p->ver++; float mvp[16], *mv = top(&g->mv), *pj = top(&g->pj); m_mul(mvp, pj, mv); u32 none = 0;
    for (int k = 0; k < p->nu; k++) { Uni *u = &p->u[k]; if (!u->gl) continue; u8 *d = p->data + u->off; const char *n = u->name + 3; int i = 0; { const char *b = strchr(n, '['); if (b) i = atoi(b + 1) & 7; }
#define PUT(v, z) memcpy(d, v, z)
        if (!strncmp(n, "ModelView", 9) || !strncmp(n, "Projection", 10) || !strncmp(n, "TextureMatrix", 13)) { bool tex = n[0] == 'T'; for (int j = 0; j < (tex ? u->n : 1); j++) { float a[16], b[16]; memcpy(a, tex ? top(&g->tx[j]) : !strncmp(n, "ModelViewP", 10) ? mvp : n[0] == 'M' ? mv : pj, 64); if (strstr(n, "Inverse")) { m_inv(b, a); memcpy(a, b, 64); } if (strstr(n, "Transpose")) { for (int x = 0; x < 16; x++) b[x] = a[x % 4 * 4 + x / 4]; memcpy(a, b, 64); } memcpy(d + j * 64, a, 64); } }
        else if (!strcmp(n, "NormalMatrix")) { float b[16]; m_inv(b, mv); for (int x = 0; x < 3; x++) for (int y = 0; y < 3; y++) memcpy(d + x * 16 + y * 4, &b[y * 4 + x], 4); } else if (!strcmp(n, "NormalScale")) { float b[16]; m_inv(b, mv); float s = 1 / sqrtf(b[2] * b[2] + b[6] * b[6] + b[10] * b[10]); PUT(&s, 4); }
        else if (!strncmp(n, "LightSource", 11)) { const Light *l = &g->li[i]; const char *f = strchr(n, '.') + 1; float cc = l->cut == 180 ? -1 : cosf(l->cut * 0.017453292f), hv[4] = { l->pos[0], l->pos[1], l->pos[2], 0 }, z = sqrtf(hv[0] * hv[0] + hv[1] * hv[1] + hv[2] * hv[2]); if (z > 0) for (int j = 0; j < 3; j++) hv[j] /= z; hv[2] += 1; z = sqrtf(hv[0] * hv[0] + hv[1] * hv[1] + hv[2] * hv[2]); if (z > 0) for (int j = 0; j < 3; j++) hv[j] /= z; if (!strcmp(f, "ambient")) PUT(l->amb, 16); else if (!strcmp(f, "diffuse")) PUT(l->dif, 16); else if (!strcmp(f, "specular")) PUT(l->spec, 16); else if (!strcmp(f, "position")) PUT(l->pos, 16); else if (!strcmp(f, "halfVector")) PUT(hv, 16); else if (!strcmp(f, "spotDirection")) PUT(l->dir, 12); else if (!strcmp(f, "spotExponent")) PUT(&l->exp, 4); else if (!strcmp(f, "spotCutoff")) PUT(&l->cut, 4); else if (!strcmp(f, "spotCosCutoff")) PUT(&cc, 4); else if (f[0] == 'c') PUT(&l->att[0], 4); else if (f[0] == 'l') PUT(&l->att[1], 4); else PUT(&l->att[2], 4); }
        else if (!strncmp(n, "FrontMaterial", 13) || !strncmp(n, "BackMaterial", 12)) { const Mat *m = &g->mat[n[0] == 'B']; const char *f = strchr(n, '.') + 1; if (f[0] == 'e') PUT(m->emi, 16); else if (f[0] == 'a') PUT(m->amb, 16); else if (f[0] == 'd') PUT(m->dif, 16); else if (!strcmp(f, "specular")) PUT(m->spec, 16); else PUT(&m->shin, 4); }
        else if (strstr(n, "LightModelProduct")) { const Mat *m = &g->mat[n[0] == 'B']; float v[4]; for (int j = 0; j < 4; j++) v[j] = m->emi[j] + m->amb[j] * g->lamb[j]; v[3] = m->dif[3]; PUT(v, 16); } else if (strstr(n, "LightProduct")) { const Mat *m = &g->mat[n[0] == 'B']; const Light *l = &g->li[i]; const char *f = strchr(n, '.') + 1; const float *a = f[0] == 'a' ? m->amb : f[0] == 'd' ? m->dif : m->spec, *b = f[0] == 'a' ? l->amb : f[0] == 'd' ? l->dif : l->spec; float v[4]; for (int j = 0; j < 4; j++) v[j] = a[j] * b[j]; PUT(v, 16); }
        else if (!strncmp(n, "LightModel", 10)) PUT(g->lamb, 16); else if (!strncmp(n, "Fog", 3)) { const char *f = n + 4; float s = g->foge != g->fogs ? 1 / (g->foge - g->fogs) : 1; if (f[0] == 'c') PUT(g->fogc, 16); else if (f[0] == 'd') PUT(&g->fogd, 4); else if (!strcmp(f, "start")) PUT(&g->fogs, 4); else if (f[0] == 'e') PUT(&g->foge, 4); else PUT(&s, 4); }
        else if (!strncmp(n, "TextureEnvColor", 15)) for (int j = 0; j < u->n; j++) memcpy(d + j * 16, g->env[j].color, 16); else if (!strncmp(n, "ClipPlane", 9)) for (int j = 0; j < u->n; j++) { float v[4]; for (int q = 0; q < 4; q++) v[q] = (float)g->clip[j][q]; memcpy(d + j * 16, v, 16); }
        else if (!strncmp(n, "EyePlane", 8) || !strncmp(n, "ObjectPlane", 11)) { bool e = n[0] == 'E'; int q = (int)(strchr("STRQ", n[e ? 8 : 11]) - "STRQ") & 3; for (int j = 0; j < u->n; j++) memcpy(d + j * 16, e ? g->env[j].eye[q] : g->env[j].obj[q], 16); }
        else if (!strncmp(n, "Point.size", 11)) PUT(&g->psz, 4); else if (!strncmp(n, "DepthRange", 10)) { float v = n[11] == 'n' ? (float)g->zr[0] : n[11] == 'f' ? (float)g->zr[1] : (float)(g->zr[1] - g->zr[0]); PUT(&v, 4); } else if (!strcmp(n, "vgAlphaRef")) PUT(&g->aref, 4); (void)none; }
}
// ---- phần cố định: sinh GLSL từ trạng thái, dùng chung đường dịch với shader của chương trình ----
static Prog *prog_from(GL *g, const char *vs, const char *fs) {
    PBox *b = calloc(1, sizeof *b); Sh *s[2]; if (!b) return NULL; for (int k = 0; k < 2; k++) { s[k] = calloc(1, sizeof **s); if (!s[k]) return NULL; s[k]->name = ~0u; s[k]->type = k ? 0x8B30 : 0x8B31; s[k]->src = strdup(k ? fs : vs); s[k]->n = strlen(s[k]->src); s[k]->refs = 1; s[k]->compiled = gsl_compile(s[k]->src, s[k]->n, k ? SH_PS : SH_VS, NULL, &s[k]->u); if (!s[k]->compiled) fprintf(stderr, "vigil-run: opengl: %s%s\n", s[k]->u.log ? s[k]->u.log : "", s[k]->src); log_free(&s[k]->u); b->p.sh[b->p.nsh++] = s[k]; }
    if (!link_prog(g, &b->p)) { fprintf(stderr, "vigil-run: opengl: %s\n", b->p.log ? b->p.log : ""); return NULL; } for (int k = 0; k < b->p.nu; k++) if (b->p.u[k].samp && b->p.u[k].name[1] >= '0') b->p.u[k].samp[0] = b->p.u[k].name[1] - '0'; return &b->p;
}
static const int env_tg[4] = { 0, 1, 2, 3 };
static bool tex_full(const GL *g, int u, const Tex *t) { // bộ lọc cần mipmap mà thiếu mức thì đơn vị ảnh coi như tắt
    int b = MIN(MAX(t->base, 0), 15); if ((g->smp[u] ? g->smp[u]->s.min : t->s.min) < 0x2700 || t->immut) return true; const Lv *l = &t->lv[b]; u32 w = l->w, h = l->h, d = l->d; int k = tt(t->target);
    for (int m = b + 1; m < 16 && m <= t->max && (w > 1 || h > 1 || (k == 2 && d > 1)); m++) { const Lv *q = &t->lv[m]; w = MAX(w / 2, 1u); h = MAX(h / 2, 1u); if (k == 2) d = MAX(d / 2, 1u); if (!q->def || q->f != l->f || q->w != w || q->h != h || q->d != d) return false; } return true;
}
static int unit_tex(GL *g, int u) { static const u8 pr[] = { 3, 2, 1, 0 }; for (int k = 0; k < 4; k++) if (g->env[u].on[pr[k]]) { int j = env_tg[pr[k]]; Tex *t = g->unit[u][j] ? g->unit[u][j] : tex_def(g, j); if ((t->lv[MIN(MAX(t->base, 0), 15)].def || t->g) && tex_full(g, u, t)) return pr[k]; } return -1; }
#define ADD(...) do { n += (size_t)snprintf(o + n, cap - n, __VA_ARGS__); if (n >= cap) n = cap - 1; } while (0)
static bool stip_on(const GL *g, u32 mode) { return g->en & E_STIPP && mode >= 4 && mode <= 9 && !g->lines_; }
static Prog *ff_make(GL *g, u32 mode) {
    u8 key[256]; memset(key, 0, sizeof key); int kn = 0; u32 e = g->en; bool lit = e & E_LIGHT, fog = e & E_FOG, soft = g->softing, stip = stip_on(g, mode), two = lit && g->ltwo && !soft; key[kn++] = (u8)(soft | stip << 1 | (g->cmat_f == 0x404 ? 4 : g->cmat_f == 0x405 ? 8 : 0)); key[kn++] = (u8)(lit | fog << 1 | (e & E_NORM ? 4 : 0) | (e & E_RESC ? 8 : 0) | (e & E_CMAT && lit ? 16 : 0) | (g->lview ? 32 : 0) | (g->ltwo && lit ? 64 : 0) | (mode == 0 ? 128 : 0)); key[kn++] = lit ? (u8)g->lights : 0; key[kn++] = (u8)(g->fogm == 0x2601 ? 0 : g->fogm == 0x800 ? 1 : 2); key[kn++] = (u8)(g->cmat_m & 255); key[kn++] = (u8)((g->cmat_m >> 8) | (g->lsep == 0x81FA ? 32 : 0) | (e & E_CSUM ? 64 : 0)); key[kn++] = (u8)g->clips; if (lit) for (int k = 0; k < 8; k++) key[kn++] = (u8)((g->li[k].pos[3] != 0) | (g->li[k].cut != 180) << 1); int tg[8]; bool any = false;
    for (int u = 0; u < 8; u++) { tg[u] = unit_tex(g, u); if (tg[u] < 0) { key[kn++] = 255; continue; } any = true; const Env *v = &g->env[u]; Tex *t = g->unit[u][env_tg[tg[u]]]; if (!t) t = tex_def(g, env_tg[tg[u]]); const GlFmt *f = t->lv[MIN(MAX(t->base, 0), 15)].f; key[kn++] = (u8)(tg[u] | (f ? f->base : 0) << 2 | (t->s.cmp_mode ? 64 : 0)); key[kn++] = (u8)(v->mode & 255); key[kn++] = (u8)(v->mode >> 8); key[kn++] = (u8)v->gen; for (int k = 0; k < 4; k++) if (v->gen >> k & 1) key[kn++] = (u8)v->gmode[k]; if (v->mode == 0x8570) { memcpy(key + kn, (u8[]){ (u8)v->crgb, (u8)(v->crgb >> 8), (u8)v->ca, (u8)(v->ca >> 8), (u8)(v->rgbs * 4 + v->as) }, 5); kn += 5; for (int k = 0; k < 3 && kn < 248; k++) { key[kn++] = (u8)((v->csrc[k] & 15) | (v->csrc[k] >> 4 & 15) << 4); key[kn++] = (u8)((v->asrc[k] & 15) | (v->asrc[k] >> 4 & 15) << 4); key[kn++] = (u8)((v->cop[k] & 3) | (v->aop[k] & 3) << 2); } } }
    (void)any; for (int k = 0; k < g->nffp; k++) if (!memcmp(g->ffp[k].key, key, sizeof key)) { if (k) { FFP t = g->ffp[k]; memmove(g->ffp + 1, g->ffp, (size_t)k * sizeof t); g->ffp[0] = t; } return g->ffp[0].p; }
    size_t cap = 32768, n = 0; char *o = malloc(cap * 2), *fs = o + cap; if (!o) return NULL; bool sec = (lit && g->lsep == 0x81FA) || (!lit && (e & E_CSUM));
    if (soft) { // đỉnh đã biến đổi và chiếu sáng trên CPU (gl_soft.h)
        ADD("#version 120\nvoid main(){gl_Position=gl_Vertex;gl_FrontColor=gl_Color;"); if (mode == 0) ADD("gl_PointSize=gl_Point.size;"); if (sec) ADD("gl_FrontSecondaryColor=gl_SecondaryColor;"); if (fog) ADD("gl_FogFragCoord=gl_FogCoord;"); for (int u = 0; u < 8; u++) if (tg[u] >= 0) ADD("gl_TexCoord[%d]=gl_MultiTexCoord%d;", u, u); ADD("}"); goto frag; }
    ADD("#version 120\nvoid main(){vec4 ep=gl_ModelViewMatrix*gl_Vertex;gl_Position=gl_ModelViewProjectionMatrix*gl_Vertex;vec4 C=gl_Color;vec3 S=vec3(0.0);"); if (mode == 0) ADD("gl_PointSize=gl_Point.size;"); if (g->clips) for (int k = 0; k < 8; k++) if (g->clips >> k & 1) ADD("gl_ClipDistance[%d]=dot(gl_ClipPlane[%d],ep);", k, k);
    bool gn = lit; for (int u = 0; u < 8; u++) if (tg[u] >= 0) for (int k = 0; k < 4; k++) if ((g->env[u].gen >> k & 1) && g->env[u].gmode[k] >= 0x2402) gn = true; if (gn) { ADD("vec3 N=gl_NormalMatrix*gl_Normal;"); if (e & E_NORM) ADD("N=normalize(N);"); else if (e & E_RESC) ADD("N*=gl_NormalScale;"); }
    if (lit) { ADD("vec3 V=ep.xyz/ep.w;"); for (int f = 0; f <= two; f++) { // mặt sau: pháp tuyến ngược lại và vật liệu của mặt sau
        u32 cm = e & E_CMAT && (g->cmat_f == 0x408 || g->cmat_f == (f ? 0x405u : 0x404u)) ? g->cmat_m : 0; const char *mt = f ? "gl_BackMaterial" : "gl_FrontMaterial"; char am[40], di[40], sp[40], em[40]; snprintf(am, 40, cm == 0x1200 || cm == 0x1602 ? "gl_Color" : "%s.ambient", mt); snprintf(di, 40, cm == 0x1201 || cm == 0x1602 ? "gl_Color" : "%s.diffuse", mt); snprintf(sp, 40, cm == 0x1202 ? "gl_Color" : "%s.specular", mt); snprintf(em, 40, cm == 0x1600 ? "gl_Color" : "%s.emission", mt);
        if (f) ADD("vec4 FC=C;vec3 FS=S;S=vec3(0.0);N=-N;"); ADD("C.rgb=%s.rgb+%s.rgb*gl_LightModel.ambient.rgb;C.a=%s.a;", em, am, di);
        for (int k = 0; k < 8; k++) if (g->lights >> k & 1) { const Light *l = &g->li[k]; ADD("{float at=1.0;vec3 L=gl_LightSource[%d].position.xyz;", k); if (l->pos[3] != 0) ADD("L=L/gl_LightSource[%d].position.w-V;float d=length(L);at=1.0/(gl_LightSource[%d].constantAttenuation+d*(gl_LightSource[%d].linearAttenuation+d*gl_LightSource[%d].quadraticAttenuation));", k, k, k, k); ADD("L=normalize(L);"); if (l->cut != 180) ADD("float sd=dot(-L,normalize(gl_LightSource[%d].spotDirection));at*=sd<gl_LightSource[%d].spotCosCutoff?0.0:pow(max(sd,0.00001),gl_LightSource[%d].spotExponent);", k, k, k); ADD("float nl=max(dot(N,L),0.0);vec3 H=normalize(L+%s);float nh=max(dot(N,H),0.0);C.rgb+=at*(gl_LightSource[%d].ambient.rgb*%s.rgb+nl*gl_LightSource[%d].diffuse.rgb*%s.rgb);if(nl>0.0)S+=at*pow(max(nh,0.00001),%s.shininess)*gl_LightSource[%d].specular.rgb*%s.rgb;}", g->lview ? "normalize(-V)" : "vec3(0.0,0.0,1.0)", k, am, k, di, mt, k, sp); }
        if (g->lsep != 0x81FA) ADD("C.rgb+=S;S=vec3(0.0);"); if (f) { ADD("gl_BackColor=clamp(C,0.0,1.0);"); if (sec) ADD("gl_BackSecondaryColor=vec4(clamp(S,0.0,1.0),1.0);"); ADD("C=FC;S=FS;"); } } }
    else if (e & E_CSUM) ADD("S=gl_SecondaryColor.rgb;"); ADD("gl_FrontColor=clamp(C,0.0,1.0);"); if (sec) ADD("gl_FrontSecondaryColor=vec4(clamp(S,0.0,1.0),1.0);"); if (fog) ADD("gl_FogFragCoord=%s;", g->fogsrc == 0x8451 ? "gl_FogCoord" : "abs(ep.z)");
    for (int u = 0; u < 8; u++) if (tg[u] >= 0) { const Env *v = &g->env[u]; ADD("{vec4 t=gl_MultiTexCoord%d;", u); for (int k = 0; k < 4; k++) if (v->gen >> k & 1) { char q = "STRQ"[k], w = "xyzw"[k]; switch (v->gmode[k]) { case 0x2401: ADD("t.%c=dot(gl_Vertex,gl_ObjectPlane%c[%d]);", w, q, u); break; case 0x2400: ADD("t.%c=dot(ep,gl_EyePlane%c[%d]);", w, q, u); break; case 0x2402: ADD("{vec3 r=reflect(normalize(ep.xyz),N);float m=2.0*sqrt(r.x*r.x+r.y*r.y+(r.z+1.0)*(r.z+1.0));t.%c=r.%c/m+0.5;}", w, w); break; case 0x8512: ADD("t.%c=reflect(normalize(ep.xyz),N).%c;", w, w); break; default: ADD("t.%c=N.%c;", w, k < 3 ? w : 'x'); } } ADD("gl_TexCoord[%d]=gl_TextureMatrix[%d]*t;}", u, u); } ADD("}");
frag:; char *vs = o; o = fs; n = 0; ADD("#version 120\n"); if (stip) ADD("uniform float vgP[64];"); for (int u = 0; u < 8; u++) if (tg[u] >= 0) { static const char *const sn[] = { "1D", "2D", "3D", "Cube" }; Tex *t = g->unit[u][env_tg[tg[u]]]; bool sh = t && t->s.cmp_mode && t->lv[0].f && t->lv[0].f->base >= GF_DEPTH; ADD("uniform sampler%s%s t%d;", sn[tg[u]], sh ? "Shadow" : "", u); }
    ADD("void main(){"); if (stip) ADD("{vec2 q=mod(floor(gl_FragCoord.xy),32.0);int i=int(q.y)*2+int(q.x/16.0);if(mod(floor((vgP[i]+0.5)/exp2(15.0-mod(q.x,16.0))),2.0)<0.5)discard;}"); ADD(two ? "vec4 P=gl_FrontFacing?gl_Color:gl_BackColor;vec4 c=P;" : "vec4 P=gl_Color;vec4 c=P;"); for (int u = 0; u < 8; u++) if (tg[u] >= 0) { Tex *t = g->unit[u][env_tg[tg[u]]]; bool sh = t && t->s.cmp_mode && t->lv[0].f && t->lv[0].f->base >= GF_DEPTH; if (sh) ADD("vec4 T%d=shadow2DProj(t%d,gl_TexCoord[%d]);", u, u, u); else if (tg[u] == 3) ADD("vec4 T%d=textureCube(t%d,gl_TexCoord[%d].xyz);", u, u, u); else ADD("vec4 T%d=texture%dDProj(t%d,gl_TexCoord[%d]);", u, tg[u] + 1, u, u); }
    for (int u = 0; u < 8; u++) if (tg[u] >= 0) { const Env *v = &g->env[u]; Tex *t = g->unit[u][env_tg[tg[u]]]; if (!t) t = tex_def(g, env_tg[tg[u]]); int b = t->lv[MIN(MAX(t->base, 0), 15)].f ? t->lv[MIN(MAX(t->base, 0), 15)].f->base : GF_RGBA; bool na = b == GF_RGB || b == GF_L || b == GF_RG || b == GF_R || b >= GF_DEPTH, nc = b == GF_A; char T[8]; snprintf(T, sizeof T, "T%d", u);
        switch (v->mode) { case 0x1E01: if (!nc) ADD("c.rgb=%s.rgb;", T); if (!na) ADD("c.a=%s.a;", T); break; case 0x2101: ADD("c.rgb=mix(c.rgb,%s.rgb,%s.a);", T, na ? "vec4(1.0)" : T); break; case 0x0BE2: ADD("c.rgb=mix(c.rgb,gl_TextureEnvColor[%d].rgb,%s.rgb);", u, T); if (!na) ADD("c.a*=%s.a;", T); break; case 0x0104: if (!nc) ADD("c.rgb+=%s.rgb;", T); if (!na) ADD("c.a*=%s.a;", T); break;
        case 0x8570: { char a[3][64], al[3][64]; for (int k = 0; k < 3; k++) for (int z = 0; z < 2; z++) { u32 s = z ? v->asrc[k] : v->csrc[k], op = z ? v->aop[k] : v->cop[k]; char src[40]; if (s == 0x1702) snprintf(src, sizeof src, "%s", T); else if (s == 0x8576) snprintf(src, sizeof src, "gl_TextureEnvColor[%d]", u); else if (s == 0x8577) snprintf(src, sizeof src, "P"); else if (s >= 0x84C0 && s < 0x84C8 && tg[s - 0x84C0] >= 0) snprintf(src, sizeof src, "T%d", (int)(s - 0x84C0)); else snprintf(src, sizeof src, "c"); if (z) snprintf(al[k], 64, op == 0x303 ? "(1.0-%s.a)" : "%s.a", src); else snprintf(a[k], 64, op == 0x301 ? "(vec3(1.0)-%s.rgb)" : op == 0x302 ? "vec3(%s.a)" : op == 0x303 ? "vec3(1.0-%s.a)" : "%s.rgb", src); }
            ADD("{vec3 q;float w;"); for (int z = 0; z < 2; z++) { u32 cb = z ? v->ca : v->crgb; char (*x)[64] = z ? al : a; const char *d = z ? "w" : "q", *h = z ? "0.5" : "vec3(0.5)"; switch (cb) { case 0x1E01: ADD("%s=%s;", d, x[0]); break; case 0x0104: ADD("%s=%s+%s;", d, x[0], x[1]); break; case 0x8574: ADD("%s=%s+%s-%s;", d, x[0], x[1], h); break; case 0x8575: ADD("%s=mix(%s,%s,%s);", d, x[1], x[0], x[2]); break; case 0x84E7: ADD("%s=%s-%s;", d, x[0], x[1]); break; case 0x86AE: case 0x86AF: ADD("q=vec3(4.0*dot(%s-vec3(0.5),%s-vec3(0.5)));", a[0], a[1]); if (z) ADD("w=c.a;"); break; default: ADD("%s=%s*%s;", d, x[0], x[1]); } } ADD("c=clamp(vec4(q*%.1f,w*%.1f),0.0,1.0);}", (double)v->rgbs, (double)v->as); break; }
        default: if (!nc) ADD("c.rgb*=%s.rgb;", T); if (!na) ADD("c.a*=%s.a;", T); } }
    if (sec) ADD(two ? "c.rgb=min(c.rgb+(gl_FrontFacing?gl_SecondaryColor.rgb:gl_BackSecondaryColor.rgb),vec3(1.0));" : "c.rgb=min(c.rgb+gl_SecondaryColor.rgb,vec3(1.0));"); if (fog) ADD("float f=%s;c.rgb=mix(gl_Fog.color.rgb,c.rgb,clamp(f,0.0,1.0));", g->fogm == 0x2601 ? "(gl_Fog.end-gl_FogFragCoord)*gl_Fog.scale" : g->fogm == 0x800 ? "exp(-gl_Fog.density*gl_FogFragCoord)" : "exp(-gl_Fog.density*gl_Fog.density*gl_FogFragCoord*gl_FogFragCoord)"); ADD("gl_FragColor=c;}");
    Prog *p = prog_from(g, vs, fs); free(vs); FFP *a = realloc(g->ffp, (size_t)(g->nffp + 1) * sizeof *a); if (!a || !p) return p; g->ffp = a; memcpy(a[g->nffp].key, key, sizeof key); a[g->nffp++].p = p; return p;
}
static Prog *ff_prog(GL *g, u32 mode) {
    Prog *p = ff_make(g, mode); if (!p || !stip_on(g, mode) || p->stipv == g->stipv) return p; p->stipv = g->stipv;
    float v[64]; for (int k = 0; k < 64; k++) v[k] = (float)(g->stipple[k * 2] << 8 | g->stipple[k * 2 + 1]); for (int k = 0; k < p->nu; k++) if (!strcmp(p->u[k].name, "vgP")) uni_set(g, p, p->u[k].loc, 64, v, GB_FLOAT, 1, 1, false);
    return p;
}

// ======== vẽ ========
static u8 blend_f(u32 f) { switch (f) { case 0: return VK_BLEND_FACTOR_ZERO; case 1: return VK_BLEND_FACTOR_ONE; case 0x300: return VK_BLEND_FACTOR_SRC_COLOR; case 0x301: return VK_BLEND_FACTOR_ONE_MINUS_SRC_COLOR; case 0x302: return VK_BLEND_FACTOR_SRC_ALPHA; case 0x303: return VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA; case 0x304: return VK_BLEND_FACTOR_DST_ALPHA; case 0x305: return VK_BLEND_FACTOR_ONE_MINUS_DST_ALPHA; case 0x306: return VK_BLEND_FACTOR_DST_COLOR; case 0x307: return VK_BLEND_FACTOR_ONE_MINUS_DST_COLOR; case 0x308: return VK_BLEND_FACTOR_SRC_ALPHA_SATURATE; case 0x8001: return VK_BLEND_FACTOR_CONSTANT_COLOR; case 0x8002: return VK_BLEND_FACTOR_ONE_MINUS_CONSTANT_COLOR; case 0x8003: return VK_BLEND_FACTOR_CONSTANT_ALPHA; case 0x8004: return VK_BLEND_FACTOR_ONE_MINUS_CONSTANT_ALPHA; default: return VK_BLEND_FACTOR_ONE; } }
static u8 blend_o(u32 o) { return o == 0x800A ? VK_BLEND_OP_SUBTRACT : o == 0x800B ? VK_BLEND_OP_REVERSE_SUBTRACT : o == 0x8007 ? VK_BLEND_OP_MIN : o == 0x8008 ? VK_BLEND_OP_MAX : VK_BLEND_OP_ADD; }
static u8 sten_o(u32 o) { return o == 0 ? VK_STENCIL_OP_ZERO : o == 0x1E01 ? VK_STENCIL_OP_REPLACE : o == 0x1E02 ? VK_STENCIL_OP_INCREMENT_AND_CLAMP : o == 0x1E03 ? VK_STENCIL_OP_DECREMENT_AND_CLAMP : o == 0x150A ? VK_STENCIL_OP_INVERT : o == 0x8507 ? VK_STENCIL_OP_INCREMENT_AND_WRAP : o == 0x8508 ? VK_STENCIL_OP_DECREMENT_AND_WRAP : VK_STENCIL_OP_KEEP; }
static bool raster_state(GL *g) {
    GView *rt[8], *ds; u32 w, h; bool noa[8]; int n = fb_views(g, g->dfb, rt, &ds, &w, &h, noa); if (n < 0) return false; gfx_targets(g->g, rt, n, ds); u32 e = g->en; VkViewport v = { g->vp[0], g->vp[1], g->vp[2], g->vp[3], (float)MIN(g->zr[0], g->zr[1]), (float)MAX(g->zr[0], g->zr[1]) }; if (g->zr[0] > g->zr[1]) { v.minDepth = (float)g->zr[0]; v.maxDepth = (float)g->zr[1]; } gfx_viewports(g->g, &v, 1);
    if (e & E_SCISSOR) { int x0 = MAX(g->sc[0], 0), y0 = MAX(g->sc[1], 0), x1 = MAX(g->sc[0] + g->sc[2], x0), y1 = MAX(g->sc[1] + g->sc[3], y0); VkRect2D r = { { x0, y0 }, { (u32)(x1 - x0), (u32)(y1 - y0) } }; gfx_scissors(g->g, &r, 1); }
    GBlend b; memset(&b, 0, sizeof b); b.sample_mask = ~0u; b.a2c = e & E_A2C; b.independent = true; if (e & E_LOGIC) { static const u8 lo[] = { VK_LOGIC_OP_CLEAR, VK_LOGIC_OP_AND, VK_LOGIC_OP_AND_REVERSE, VK_LOGIC_OP_COPY, VK_LOGIC_OP_AND_INVERTED, VK_LOGIC_OP_NO_OP, VK_LOGIC_OP_XOR, VK_LOGIC_OP_OR, VK_LOGIC_OP_NOR, VK_LOGIC_OP_EQUIVALENT, VK_LOGIC_OP_INVERT, VK_LOGIC_OP_OR_REVERSE, VK_LOGIC_OP_COPY_INVERTED, VK_LOGIC_OP_OR_INVERTED, VK_LOGIC_OP_NAND, VK_LOGIC_OP_SET }; b.logic = true; b.op = lo[g->lop & 15]; }
    for (int k = 0; k < 8; k++) { b.rt[k].on = g->blend[k]; b.rt[k].src = blend_f(g->bl[k].s); b.rt[k].dst = blend_f(g->bl[k].d); b.rt[k].srca = blend_f(g->bl[k].sa); b.rt[k].dsta = blend_f(g->bl[k].da); b.rt[k].op = blend_o(g->bl[k].op); b.rt[k].opa = blend_o(g->bl[k].opa); b.rt[k].mask = (u8)rmask(g->mask[k]); if (noa[k]) { b.rt[k].mask &= 7; u8 *q[4] = { &b.rt[k].src, &b.rt[k].dst, &b.rt[k].srca, &b.rt[k].dsta }; for (int j = 0; j < 4; j++) if (*q[j] == VK_BLEND_FACTOR_DST_ALPHA) *q[j] = VK_BLEND_FACTOR_ONE; else if (*q[j] == VK_BLEND_FACTOR_ONE_MINUS_DST_ALPHA) *q[j] = VK_BLEND_FACTOR_ZERO; } } gfx_blend(g->g, &b); gfx_blend_color(g->g, g->bc);
    GDepth d; memset(&d, 0, sizeof d); d.test = e & E_DEPTH; d.write = g->zmask; d.cmp = (u8)(g->zfunc - 0x200); d.stencil = e & E_STENCIL; d.rmask = (u8)g->st[0].rm; d.wmask = (u8)g->st[0].wm; d.front.fail = sten_o(g->st[0].sf); d.front.zfail = sten_o(g->st[0].zf); d.front.pass = sten_o(g->st[0].zp); d.front.cmp = (u8)(g->st[0].func - 0x200); d.back.fail = sten_o(g->st[1].sf); d.back.zfail = sten_o(g->st[1].zf); d.back.pass = sten_o(g->st[1].zp); d.back.cmp = (u8)(g->st[1].func - 0x200); gfx_depth(g->g, &d); gfx_stencil_ref(g->g, g->st[0].ref & 255);
    GRaster r; memset(&r, 0, sizeof r); r.cull = e & E_CULL ? g->cull == 0x404 ? VK_CULL_MODE_FRONT_BIT : g->cull == 0x405 ? VK_CULL_MODE_BACK_BIT : VK_CULL_MODE_FRONT_AND_BACK : 0; r.front_ccw = g->front == 0x900; r.wire = g->pmode == 0x1B01; r.depth_clip = !(e & E_CLAMP); r.scissor = (e & E_SCISSOR) != 0; r.msaa = 1; if (e & E_POFF) { r.bias = (i32)g->poff[1]; r.bias_slope = g->poff[0]; r.bias_clamp = g->poff[2]; } gfx_raster(g->g, &r); return true;
}
static VkFormat attr_fmt(GL *g, const Arr *a, int *size) { // định dạng đỉnh của Vulkan; UNDEFINED: phải đổi sang float bằng CPU
    int n = a->size; static const u8 z[] = { 1, 1, 2, 2, 4, 4, 4, 0, 0, 0, 8, 2, 4 }; bool bgra = n == 0x80E1; if (bgra) n = 4; u32 t = a->type - 0x1400; if (a->type == 0x8368 || a->type == 0x8D9F) { *size = 4; return a->type == 0x8368 ? a->norm ? bgra ? VK_FORMAT_A2R10G10B10_UNORM_PACK32 : VK_FORMAT_A2B10G10R10_UNORM_PACK32 : 0 : a->norm && !bgra ? VK_FORMAT_A2B10G10R10_SNORM_PACK32 : 0; } if (t > 12 || n < 1 || n > 4) { *size = 0; return 0; } *size = z[t] * n; if (bgra) return t == 1 ? VK_FORMAT_B8G8R8A8_UNORM : 0;
    static const VkFormat f32[] = { VK_FORMAT_R32_SFLOAT, VK_FORMAT_R32G32_SFLOAT, VK_FORMAT_R32G32B32_SFLOAT, VK_FORMAT_R32G32B32A32_SFLOAT }, f16[] = { VK_FORMAT_R16_SFLOAT, VK_FORMAT_R16G16_SFLOAT, 0, VK_FORMAT_R16G16B16A16_SFLOAT }; if (t == 6) return f32[n - 1]; if (t == 11) return f16[n - 1]; if (t > 5 || n == 3) return t < 6 && t > 3 && a->integer ? t == 4 ? VK_FORMAT_R32G32B32_SINT : VK_FORMAT_R32G32B32_UINT : 0;
    static const VkFormat un[4][3] = { { VK_FORMAT_R8_SNORM, VK_FORMAT_R8G8_SNORM, VK_FORMAT_R8G8B8A8_SNORM }, { VK_FORMAT_R8_UNORM, VK_FORMAT_R8G8_UNORM, VK_FORMAT_R8G8B8A8_UNORM }, { VK_FORMAT_R16_SNORM, VK_FORMAT_R16G16_SNORM, VK_FORMAT_R16G16B16A16_SNORM }, { VK_FORMAT_R16_UNORM, VK_FORMAT_R16G16_UNORM, VK_FORMAT_R16G16B16A16_UNORM } }, in[6][3] = { { VK_FORMAT_R8_SINT, VK_FORMAT_R8G8_SINT, VK_FORMAT_R8G8B8A8_SINT }, { VK_FORMAT_R8_UINT, VK_FORMAT_R8G8_UINT, VK_FORMAT_R8G8B8A8_UINT }, { VK_FORMAT_R16_SINT, VK_FORMAT_R16G16_SINT, VK_FORMAT_R16G16B16A16_SINT }, { VK_FORMAT_R16_UINT, VK_FORMAT_R16G16_UINT, VK_FORMAT_R16G16B16A16_UINT }, { VK_FORMAT_R32_SINT, VK_FORMAT_R32G32_SINT, VK_FORMAT_R32G32B32A32_SINT }, { VK_FORMAT_R32_UINT, VK_FORMAT_R32G32_UINT, VK_FORMAT_R32G32B32A32_UINT } };
    int j = n == 4 ? 2 : n - 1; (void)g; return a->integer ? in[t][j] : a->norm && t < 4 ? un[t][j] : 0;
}
static void attr_float(const Arr *a, const u8 *s, float o[4]) { // một đỉnh -> 4 số thực
    int n = a->size == 0x80E1 ? 4 : a->size; o[0] = o[1] = o[2] = 0; o[3] = 1; if (a->type == 0x8368 || a->type == 0x8D9F) { u32 v; memcpy(&v, s, 4); for (int k = 0; k < 4; k++) { int b = k < 3 ? 10 : 2; u32 x = v >> (k * 10) & ((1u << b) - 1); if (a->type == 0x8368) o[k] = a->norm ? (float)x / (float)((1u << b) - 1) : (float)x; else { i32 y = (i32)(x << (32 - b)) >> (32 - b); o[k] = a->norm ? MAX((float)y / (float)((1 << (b - 1)) - 1), -1.0f) : (float)y; } } return; }
    for (int k = 0; k < n && k < 4; k++) switch (a->type) { case 0x1400: { i8 v = (i8)s[k]; o[k] = a->norm ? MAX((float)v / 127, -1.0f) : (float)v; break; } case 0x1401: o[k] = a->norm ? (float)s[k] / 255 : (float)s[k]; break; case 0x1402: { i16 v; memcpy(&v, s + k * 2, 2); o[k] = a->norm ? MAX((float)v / 32767, -1.0f) : (float)v; break; } case 0x1403: { u16 v; memcpy(&v, s + k * 2, 2); o[k] = a->norm ? (float)v / 65535 : (float)v; break; } case 0x1404: { i32 v; memcpy(&v, s + k * 4, 4); o[k] = a->norm ? (float)((double)v / 2147483647.0) : (float)v; break; } case 0x1405: { u32 v; memcpy(&v, s + k * 4, 4); o[k] = a->norm ? (float)((double)v / 4294967295.0) : (float)v; break; } case 0x1406: memcpy(&o[k], s + k * 4, 4); break; case 0x140A: { double v; memcpy(&v, s + k * 8, 8); o[k] = (float)v; break; } case 0x140C: { i32 v; memcpy(&v, s + k * 4, 4); o[k] = (float)v / 65536; break; } default: break; }
    if (a->size == 0x80E1) { float t = o[0]; o[0] = o[2]; o[2] = t; }
}
static bool bind_uniforms(GL *g, Prog *p) {
    gl_state(g, p); if (p->uses_gl || p->st[2]) for (int k = 0; k < p->nvl; k++) if (0) {} if (p->size >= 16) memcpy(p->data + p->size - 16, &g->aref, 4);
    if (p->upl_ver != p->ver || p->upl != g->stm) { u8 *d = stream(g, p->size, 256, &p->upl_off); if (!d) return false; memcpy(d, p->data, p->size); stream_end(g); p->upl = g->stm; p->upl_ver = p->ver; } gfx_cbuf(g->g, SH_VS, 0, p->upl, p->upl_off, p->size); if (p->gs) gfx_cbuf(g->g, SH_GS, 0, p->upl, p->upl_off, p->size); gfx_cbuf(g->g, SH_PS, 0, p->upl, p->upl_off, p->size);
    for (int k = 0; k < p->nb; k++) for (int j = 0; j < p->b[k].count; j++) { int bi = p->b[k].bind + j; if (p->b[k].ssbo || bi >= 84) continue; GBuf *b = g->ub[bi].b ? buf_gpu(g, g->ub[bi].b, G_CONST) : NULL; for (int s = 0; s < 3; s++) if (p->b[k].reg[s] >= 0) gfx_cbuf(g->g, st_of[s], (u32)(p->b[k].reg[s] + j), b, g->ub[bi].off, g->ub[bi].size ? g->ub[bi].size : b ? gbuf_size(b) - MIN(g->ub[bi].off, gbuf_size(b)) : 0); }
    for (int k = 0; k < p->nu; k++) { Uni *u = &p->u[k]; if (!u->samp) continue; const GTy *t = u->t; static const u8 slot[] = { [DIM_1D] = 0, [DIM_2D] = 1, [DIM_3D] = 2, [DIM_CUBE] = 3, [DIM_1DA] = 4, [DIM_2DA] = 5, [DIM_TBUF] = 7, [DIM_2DMS] = 8, [DIM_2DMSA] = 9, [DIM_CUBEA] = 10 }; int tk = t->rect ? 6 : slot[t->dim]; for (int j = 0; j < u->n; j++) { int un = u->samp[j]; if (un < 0 || un >= NUNIT) continue; Tex *x = g->unit[un][tk]; if (!x) x = tex_def(g, tk); GView *v = tex_view(g, x); GSamp *s = samp_get(g, g->smp[un] ? &g->smp[un]->s : &x->s); for (int q = 0; q < u->nat; q++) { int st = st_of[u->at[q].st]; gfx_srv(g->g, st, (u32)(u->at[q].reg + j), v); gfx_sampler(g->g, st, (u32)(u->at[q].reg + j), s); } } }
    return true;
}
static bool prim_mode_xfb(GL *g) { return g->xon && !g->xpause; }
static bool soft_need(GL *g, u32 mode); static void soft_draw(GL *g, u32 mode, i64 first, i64 n, u32 it, u64 ip, int base, const Arr *arr, Buf *ibo);
static void draw(GL *g, u32 mode, i64 first, i64 count, int inst, u32 it, u64 ip, int base, u32 binst, const Arr *arr, Buf *ibo) {
    if (mode > 13) { err(g, 0x500); return; } if (count < 0) { err(g, 0x501); return; } if (it && it != 0x1401 && it != 0x1403 && it != 0x1405) { err(g, 0x500); return; } if (count && soft_need(g, mode)) { soft_draw(g, mode, first, count, it, ip, base, arr, ibo); return; }
    if (count <= 0 || inst <= 0 || (g->en & E_RDISC && !prim_mode_xfb(g))) return; if (mode > 13) { err(g, 0x500); return; } Prog *p = g->prog; if (!p) { if (g->profile == 1) { err(g, 0x502); return; } p = ff_prog(g, mode); if (!p) return; }
    if (!raster_state(g)) return; if (g->en & E_RDISC) { gfx_targets(g->g, NULL, 0, NULL); }
    // chỉ số
    int isz = it == 0x1401 ? 1 : it == 0x1403 ? 2 : it ? 4 : 0; const u8 *ix = NULL; bool restart = it && (g->en & (E_RESTART | E_RESTARTF)); u32 rv_ = g->en & E_RESTARTF ? isz == 1 ? 255 : isz == 2 ? 65535 : ~0u : g->restart; if (it) { if (ibo) { buf_cpu(g, ibo); if (ip >= ibo->size || (u64)count * (u64)isz > ibo->size - ip) { if (ip >= ibo->size) return; count = (i64)((ibo->size - ip) / (u64)isz); } ix = ibo->data + ip; } else ix = (const u8 *)ip; if (!ix) return; }
#define IX(k) (it ? isz == 1 ? ix[k] : isz == 2 ? ((const u16 *)(const void *)ix)[k] : ((const u32 *)(const void *)ix)[k] : (u32)(k))
    bool client = false, conv = false; for (int k = 0; k < 32; k++) { int s = p->asrc[k] - 1; if (s < 0) continue; if (s == A_POS && !arr[A_POS].on && arr[0].on) s = 0; int z; if (arr[s].on && !arr[s].div) { client |= !arr[s].buf; conv |= !attr_fmt(g, &arr[s], &z); } }
    u32 lo = 0, hi = 0; if (client || conv) { if (!it) { lo = (u32)first; hi = (u32)(first + count - 1); } else { lo = ~0u; for (i64 k = 0; k < count; k++) { u32 v = IX(k); if (restart && v == rv_) continue; lo = MIN(lo, v); hi = MAX(hi, v); } if (lo > hi) return; lo += (u32)base; hi += (u32)base; } } i64 shift = client || conv ? (i64)lo : 0;
    static const u8 tops[] = { VK_PRIMITIVE_TOPOLOGY_POINT_LIST, VK_PRIMITIVE_TOPOLOGY_LINE_LIST, 0, VK_PRIMITIVE_TOPOLOGY_LINE_STRIP, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_FAN, 0, 0, 0, VK_PRIMITIVE_TOPOLOGY_LINE_LIST_WITH_ADJACENCY, VK_PRIMITIVE_TOPOLOGY_LINE_STRIP_WITH_ADJACENCY, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST_WITH_ADJACENCY, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP_WITH_ADJACENCY };
    bool flat = g->shade == 0x1D00 && g->profile != 1 && !g->softing; bool pf = flat; if (p->st[2]) for (int k = 0; k < p->st[2]->u.nv && !pf; k++) pf |= p->st[2]->u.v[k].kind == GV_IN && p->st[2]->u.v[k].flat; pf &= g->prov != 0x8E4D && mode != 0 && mode < 10 && !p->gs;
    int top_ = tops[mode]; GBuf *ib = NULL; u64 ioff = 0; VkIndexType ity = isz == 4 ? VK_INDEX_TYPE_UINT32 : VK_INDEX_TYPE_UINT16; i64 n = count; bool idx = it != 0, odd_restart = restart && isz > 1 && rv_ != (isz == 2 ? 65535u : ~0u), rst = restart;
    if (mode == 2 || (mode >= 7 && mode <= 9) || pf || (it && (isz == 1 || !ibo)) || odd_restart || (restart && (mode == 1 || mode == 4))) { // dựng lại danh sách chỉ số
        u64 cap = (u64)count * 3 + 8, z = 0; u32 *o = malloc(cap * 4); if (!o) return; i64 a = 0; bool line = mode >= 1 && mode <= 3; if (mode == 2 || mode == 3) top_ = VK_PRIMITIVE_TOPOLOGY_LINE_LIST; else if (mode >= 4 && mode <= 9) top_ = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
        while (a < count) { i64 e = a; while (e < count && !(restart && IX(e) == rv_)) e++; i64 m = e - a;
#define V(k) (IX(a + (k)))
#define TRI(x, y, w) do { u32 t0 = V(x), t1 = V(y), t2 = V(w); if (z + 3 <= cap) { if (pf) { o[z++] = t2; o[z++] = t0; o[z++] = t1; } else { o[z++] = t0; o[z++] = t1; o[z++] = t2; } } } while (0)
#define LIN(x, y) do { u32 t0 = V(x), t1 = V(y); if (z + 2 <= cap) { o[z++] = pf ? t1 : t0; o[z++] = pf ? t0 : t1; } } while (0)
            switch (mode) { case 1: for (i64 k = 0; k + 1 < m; k += 2) LIN(k, k + 1); break; case 2: case 3: for (i64 k = 0; k + 1 < m; k++) LIN(k, k + 1); if (mode == 2 && m > 1) LIN(m - 1, 0); break; case 4: for (i64 k = 0; k + 2 < m; k += 3) TRI(k, k + 1, k + 2); break; case 5: for (i64 k = 0; k + 2 < m; k++) { if (k & 1) TRI(k + 1, k, k + 2); else TRI(k, k + 1, k + 2); } break; case 6: for (i64 k = 1; k + 1 < m; k++) TRI(0, k, k + 1); break; case 9: for (i64 k = 1; k + 1 < m; k++) { if (pf) TRI(k, k + 1, 0); else TRI(0, k, k + 1); } break; case 7: for (i64 k = 0; k + 3 < m; k += 4) { TRI(k, k + 1, k + 3); TRI(k + 1, k + 2, k + 3); } break; case 8: for (i64 k = 0; k + 3 < m; k += 2) { TRI(k, k + 1, k + 3); TRI(k + 2, k, k + 3); } break; default: for (i64 k = 0; k < m && z < cap; k++) o[z++] = V(k); if (e < count && z < cap) o[z++] = ~0u; break; } a = e + 1; } (void)line;
        if (!z) { free(o); return; } u8 *d = stream(g, z * 4, 4, &ioff); if (d) { memcpy(d, o, z * 4); stream_end(g); ib = g->stm; } free(o); if (!ib) return; if (!it) base = (int)first; n = (i64)z; idx = true; ity = VK_INDEX_TYPE_UINT32; if (mode >= 1 && mode <= 9) rst = false; first = 0;
    } else if (it) { ib = buf_gpu(g, ibo, G_INDEX); ioff = ip; if (!ib) return; }
    if (ib && ib == g->stm) gfx_ibuf(g->g, ib, ioff, ity); // giữ trước khi vùng ghi có thể đổi
    // thuộc tính
    GAttr at[32]; int na = 0; for (int k = 0; k < 31; k++) {
        int s = p->asrc[k] - 1; if (s < 0) continue; s += p->abase[k]; if (s == A_POS && !arr[A_POS].on && arr[0].on) s = 0; if (s >= NATT) continue; const Arr *a = &arr[s]; const GTy *ty = NULL; for (int j = 0; j < p->attr_n; j++) if (p->attr[j].loc == p->asrc[k] - 1) ty = p->attr[j].t; int want = ty ? ty->b == GB_ARRAY ? ty->el->b : ty->b : GB_FLOAT; GAttr q = { .loc = (u32)k, .slot = (u32)k };
        if (!a->on) { u64 off; u8 *d = stream(g, 16, 16, &off); if (!d) return; memcpy(d, g->cur[s == 0 && p->asrc[k] - 1 == A_POS ? A_POS : s], 16); stream_end(g); q.fmt = want == GB_INT ? VK_FORMAT_R32G32B32A32_SINT : want == GB_UINT ? VK_FORMAT_R32G32B32A32_UINT : VK_FORMAT_R32G32B32A32_SFLOAT; gfx_vbuf(g->g, (u32)k, g->stm, off, 0); at[na++] = q; continue; }
        int z; VkFormat f = attr_fmt(g, a, &z); u32 st = a->stride ? a->stride : (u32)z; q.instance = a->div != 0; q.step = a->div; u64 lo_ = a->div ? binst / a->div : lo, cnt = a->div ? (u64)(inst - 1) / a->div + 1 : (u64)hi - lo + 1; const u8 *src = NULL; if (a->buf) { if (!f) { buf_cpu(g, a->buf); u64 nd = a->ptr + (lo_ + cnt - 1) * st + (u64)z; if (nd > a->buf->size) continue; src = a->buf->data + a->ptr; } } else { src = (const u8 *)a->ptr; if (!src) continue; }
        if (!f) { u64 off; float *d = (float *)(void *)stream(g, cnt * 16, 16, &off); if (!d) return; for (u64 j = 0; j < cnt; j++) attr_float(a, src + (lo_ + j) * st, d + j * 4); stream_end(g); q.fmt = VK_FORMAT_R32G32B32A32_SFLOAT; gfx_vbuf(g->g, (u32)k, g->stm, off, 16); at[na++] = q; continue; }
        q.fmt = f; if (a->buf) { GBuf *b = buf_gpu(g, a->buf, G_VERTEX); if (!b) continue; gfx_vbuf(g->g, (u32)k, b, a->ptr + (u64)(a->div ? 0 : shift) * st, st); }
        else { u64 off, len = (cnt - 1) * st + (u64)z; int same_ = -1; for (int j = 0; j < k; j++) { int s2 = p->asrc[j] - 1; if (s2 >= 0 && arr[s2].on && !arr[s2].buf && !a->div && arr[s2].stride == st && a->ptr > arr[s2].ptr && a->ptr + (u64)z <= arr[s2].ptr + st) same_ = j; } (void)same_; u8 *d = stream(g, len, 16, &off); if (!d) return; memcpy(d, src + lo_ * st, len); stream_end(g); gfx_vbuf(g->g, (u32)k, g->stm, off, st); } at[na++] = q;
    }
    gfx_input(g->g, at, na); if (!bind_uniforms(g, p)) return; int al = g->en & E_ALPHA && g->profile != 1 ? (int)g->afunc : 0; if (al == 0x207) al = 0; if (al && !p->st[2]) al = 0; gfx_shader(g->g, SH_VS, p->vs); gfx_shader(g->g, SH_GS, p->gs); gfx_shader(g->g, SH_PS, p->st[2] && !(g->en & E_RDISC) ? fs_get(g, p, al, flat) : NULL); gfx_topology(g->g, (VkPrimitiveTopology)top_, 0, rst);
    if (prim_mode_xfb(g)) { GBuf *b[4] = { 0 }; u64 o[4]; int nb = 0; for (int k = 0; k < 4; k++) if (g->xb[k].b) { b[k] = buf_gpu(g, g->xb[k].b, G_SO); g->xb[k].b->gpu = true; o[k] = g->xfresh ? g->xb[k].off : ~0ull; nb = k + 1; } gfx_so(g->g, b, o, nb); g->xfresh = false; }
    if (idx) { if (ib != g->stm || !ib) gfx_ibuf(g->g, ib, ioff, ity); gfx_draw_indexed(g->g, (u32)n, (u32)inst, (u32)first * (it ? 0u : 0u), (i32)(base - shift), binst); } else gfx_draw(g->g, (u32)n, (u32)inst, (u32)(first - shift), binst); if (prim_mode_xfb(g)) gfx_so(g->g, NULL, NULL, 0);
}
static void draw_vao(GL *g, u32 mode, i64 first, i64 n, int inst, u32 it, u64 ip, int base, u32 bi) { draw(g, mode, first, n, inst, it, ip, base, bi, g->vao->a, g->vao->ibo); }
L(glDrawArrays) { draw_vao(g, U32(0), I32(1), I32(2), 1, 0, 0, 0, 0); return 0; }
L(glDrawElements) { draw_vao(g, U32(0), 0, I32(1), 1, U32(2), arg(c, 3), 0, 0); return 0; }
L(glDrawRangeElements) { draw_vao(g, U32(0), 0, I32(3), 1, U32(4), arg(c, 5), 0, 0); return 0; }
G(glDrawArraysInstanced) { draw_vao(g, U32(0), I32(1), I32(2), I32(3), 0, 0, 0, 0); return 0; }
G(glDrawArraysInstancedBaseInstance) { draw_vao(g, U32(0), I32(1), I32(2), I32(3), 0, 0, 0, U32(4)); return 0; }
G(glDrawElementsInstanced) { draw_vao(g, U32(0), 0, I32(1), I32(4), U32(2), arg(c, 3), 0, 0); return 0; }
G(glDrawElementsBaseVertex) { draw_vao(g, U32(0), 0, I32(1), 1, U32(2), arg(c, 3), I32(4), 0); return 0; }
G(glDrawRangeElementsBaseVertex) { draw_vao(g, U32(0), 0, I32(3), 1, U32(4), arg(c, 5), I32(6), 0); return 0; }
G(glDrawElementsInstancedBaseVertex) { draw_vao(g, U32(0), 0, I32(1), I32(4), U32(2), arg(c, 3), I32(5), 0); return 0; }
G(glDrawElementsInstancedBaseVertexBaseInstance) { draw_vao(g, U32(0), 0, I32(1), I32(4), U32(2), arg(c, 3), I32(5), U32(6)); return 0; }
G(glMultiDrawArrays) { for (int k = 0; k < I32(3); k++) draw_vao(g, U32(0), P(i32, 1)[k], P(i32, 2)[k], 1, 0, 0, 0, 0); return 0; }
G(glMultiDrawElements) { for (int k = 0; k < I32(4); k++) draw_vao(g, U32(0), 0, P(i32, 1)[k], 1, U32(2), P(u64, 3)[k], 0, 0); return 0; }
G(glMultiDrawElementsBaseVertex) { for (int k = 0; k < I32(4); k++) draw_vao(g, U32(0), 0, P(i32, 1)[k], 1, U32(2), P(u64, 3)[k], P(i32, 5)[k], 0); return 0; }
static void draw_ind(GL *g, u32 mode, u32 it, u64 off, int n, u32 st) { Buf *b = g->bind[9]; if (b) buf_cpu(g, b); u32 z = it ? 20 : 16; if (!st) st = z; for (int k = 0; k < n; k++, off += st) { if (b && (off > b->size || z > b->size - off)) { err(g, 0x502); return; } u32 a[5]; memcpy(a, b ? b->data + off : (u8 *)off, z); int isz = it == 0x1401 ? 1 : it == 0x1403 ? 2 : 4; if (it) draw_vao(g, mode, 0, a[0], (int)a[1], it, (u64)a[2] * (u64)isz, (int)a[3], a[4]); else draw_vao(g, mode, a[2], a[0], (int)a[1], 0, 0, 0, a[3]); } }
G(glDrawArraysIndirect) { draw_ind(g, U32(0), 0, arg(c, 1), 1, 0); return 0; } G(glDrawElementsIndirect) { draw_ind(g, U32(0), U32(1), arg(c, 2), 1, 0); return 0; } G(glMultiDrawArraysIndirect) { draw_ind(g, U32(0), 0, arg(c, 1), I32(2), U32(3)); return 0; } G(glMultiDrawElementsIndirect) { draw_ind(g, U32(0), U32(1), arg(c, 2), I32(3), U32(4)); return 0; }

// ---- mảng đỉnh ----
static void arr_set(GL *g, int k, int size, u32 type, bool norm, bool in, u32 stride, u64 p) { if (k < 0 || k >= NATT) { err(g, 0x501); return; } Arr *a = &g->vao->a[k]; a->size = size; a->type = type; a->norm = norm; a->integer = in; a->stride = stride; a->ptr = p; a->buf = g->bind[0]; }
G(glVertexAttribPointer) { arr_set(g, U32(0) < 16 ? I32(0) : -1, I32(1), U32(2), U32(3) & 255, false, U32(4), arg(c, 5)); return 0; }
G(glVertexAttribIPointer) { arr_set(g, U32(0) < 16 ? I32(0) : -1, I32(1), U32(2), false, true, U32(3), arg(c, 4)); return 0; }
G(glEnableVertexAttribArray) { if (U32(0) < 16) g->vao->a[U32(0)].on = true; else err(g, 0x501); return 0; } G(glDisableVertexAttribArray) { if (U32(0) < 16) g->vao->a[U32(0)].on = false; else err(g, 0x501); return 0; }
G(glVertexAttribDivisor) { if (U32(0) < 16) g->vao->a[U32(0)].div = U32(1); return 0; }
GI(glVertexPointer) { CHK(I32(0) >= 2 && I32(0) <= 4 && I32(2) >= 0, 0x501) CHK(AMONG(U32(1), 0x1402, 0x1404, 0x1406, 0x140A, 0x140B, 0x140C, 0x8368, 0x8D9F), 0x500) arr_set(g, A_POS, I32(0), U32(1), false, false, U32(2), arg(c, 3)); return 0; } GI(glNormalPointer) { CHK(I32(1) >= 0, 0x501) CHK(AMONG(U32(0), 0x1400, 0x1402, 0x1404, 0x1406, 0x140A, 0x140B, 0x140C, 0x8368, 0x8D9F), 0x500) arr_set(g, A_NORMAL, 3, U32(0), true, false, U32(1), arg(c, 2)); return 0; } GI(glColorPointer) { CHK((I32(0) == 3 || I32(0) == 4 || I32(0) == 0x80E1) && I32(2) >= 0, 0x501) CHK(AMONG(U32(1), 0x1400, 0x1401, 0x1403, 0x1405, 0x1402, 0x1404, 0x1406, 0x140A, 0x140B, 0x140C, 0x8368, 0x8D9F), 0x500) arr_set(g, A_COLOR, I32(0), U32(1), true, false, U32(2), arg(c, 3)); return 0; } GI(glSecondaryColorPointer) { arr_set(g, A_SEC, I32(0), U32(1), true, false, U32(2), arg(c, 3)); return 0; } GI(glFogCoordPointer) { arr_set(g, A_FOG, 1, U32(0), false, false, U32(1), arg(c, 2)); return 0; } GI(glTexCoordPointer) { CHK(I32(0) >= 1 && I32(0) <= 4 && I32(2) >= 0, 0x501) CHK(AMONG(U32(1), 0x1402, 0x1404, 0x1406, 0x140A, 0x140B, 0x140C, 0x8368, 0x8D9F), 0x500) arr_set(g, A_TEX + (g->cact & 7), I32(0), U32(1), false, false, U32(2), arg(c, 3)); return 0; }
GI(glClientActiveTexture) { g->cact = (int)(U32(0) - 0x84C0) & 7; return 0; }
static int cl_slot(GL *g, u32 a);
static void cl_state(GL *g, u32 a, bool on) { int k = cl_slot(g, a); if (k >= 0) g->vao->a[k].on = on; }
GI(glEnableClientState) { cl_state(g, U32(0), true); return 0; } GI(glDisableClientState) { cl_state(g, U32(0), false); return 0; }
G(glInterleavedArrays) { static const struct { u8 t, c, ct, n, v, tn, st; u8 pt, pc, pn, pv; } f[] = { { 0, 0, 0, 0, 2, 0, 8, 0, 0, 0, 0 }, { 0, 0, 0, 0, 3, 0, 12, 0, 0, 0, 0 }, { 0, 4, 1, 0, 2, 0, 12, 0, 0, 0, 4 }, { 0, 4, 1, 0, 3, 0, 16, 0, 0, 0, 4 }, { 0, 3, 6, 0, 3, 0, 24, 0, 0, 0, 12 }, { 0, 0, 0, 1, 3, 0, 24, 0, 0, 0, 12 }, { 0, 4, 6, 1, 3, 0, 40, 0, 0, 16, 28 }, { 2, 0, 0, 0, 3, 2, 20, 0, 0, 0, 8 }, { 4, 0, 0, 0, 4, 4, 32, 0, 0, 0, 16 }, { 2, 4, 1, 0, 3, 2, 24, 0, 8, 0, 12 }, { 2, 3, 6, 0, 3, 2, 32, 0, 8, 0, 20 }, { 2, 0, 0, 1, 3, 2, 32, 0, 0, 8, 20 }, { 2, 4, 6, 1, 3, 2, 48, 0, 8, 24, 36 }, { 4, 4, 6, 1, 4, 4, 60, 0, 16, 32, 44 } }; u32 k = U32(0) - 0x2A20; if (k > 13) { err(g, 0x500); return 0; } u64 p = arg(c, 2); u32 st = U32(1) ? U32(1) : f[k].st; Arr *a = g->vao->a; a[A_POS].on = true; arr_set(g, A_POS, f[k].v, 0x1406, false, false, st, p + f[k].pv); a[A_NORMAL].on = f[k].n; if (f[k].n) arr_set(g, A_NORMAL, 3, 0x1406, true, false, st, p + f[k].pn); a[A_COLOR].on = f[k].c; if (f[k].c) arr_set(g, A_COLOR, f[k].c, 0x1400u + f[k].ct, true, false, st, p + f[k].pc); a[A_TEX + g->cact].on = f[k].t; if (f[k].t) arr_set(g, A_TEX + g->cact, f[k].t, 0x1406, false, false, st, p); return 0; }
G(glGenVertexArrays) { gen(c, &g->vaos); return 0; } G(glIsVertexArray) { return nm_get(&g->vaos, U32(0)) != NULL; }
G(glBindVertexArray) { u32 n = U32(0); Vao *v = n ? nm_get(&g->vaos, n) : &g->vao0; if (!v && (v = calloc(1, sizeof *v))) { v->name = n; nm_set(&g->vaos, n, v); } if (v) g->vao = v; return 0; }
G(glDeleteVertexArrays) { const u32 *n = P(u32, 1); for (int k = 0; k < I32(0); k++) { Vao *v = nm_get(&g->vaos, n[k]); if (!v) continue; if (g->vao == v) g->vao = &g->vao0; nm_set(&g->vaos, n[k], NULL); free(v); } return 0; }
G(glGetVertexAttribiv) { const Arr *a = &g->vao->a[U32(0) & 15]; i32 *o = P(i32, 2); switch (U32(1)) { case 0x8622: *o = a->on; break; case 0x8623: *o = a->size; break; case 0x8624: *o = (i32)a->stride; break; case 0x8625: *o = (i32)a->type; break; case 0x886A: *o = a->norm; break; case 0x889F: *o = a->buf ? (i32)a->buf->name : 0; break; case 0x88FE: *o = (i32)a->div; break; case 0x8626: for (int k = 0; k < 4; k++) o[k] = (i32)g->cur[U32(0) & 15][k]; break; default: *o = 0; } return 0; }
G(glGetVertexAttribPointerv) { *P(u64, 2) = g->vao->a[U32(0) & 15].ptr; return 0; }

// ======== glBegin, glEnd ========
static void im_flush(GL *g) {
    int st = g->im_st; if (!g->im_n || !st) return; u64 off; Arr a[NATT]; memset(a, 0, sizeof a); u64 z = (u64)g->im_n * (u64)st * 4; u8 *d = stream(g, z, 16, &off); (void)off; if (!d) return; stream_end(g); int at = 0; for (int k = 0; k < NATT; k++) if (g->im_mask >> k & 1) { a[k].on = true; a[k].size = 4; a[k].type = 0x1406; a[k].stride = (u32)st * 4; a[k].ptr = (u64)(g->im + at); at += 4; }
    int n = g->im_n; g->im_n = 0; draw(g, g->prim, 0, n, 1, 0, 0, 0, 0, a, NULL);
}
static void attr(GL *g, int k, float x, float y, float z, float w) {
    float *v = g->cur[k]; v[0] = x; v[1] = y; v[2] = z; v[3] = w; if (k != A_POS && k) { if (g->in && !(g->im_mask >> k & 1)) { // thuộc tính mới xuất hiện giữa chừng: xếp lại các đỉnh đã có
            u32 om = g->im_mask, nm = om | 1u << k; int os = g->im_st, ns = os + 4; int cap = MAX(g->im_n + 64, g->im_cap); float *q = malloc((size_t)cap * (size_t)ns * 4), *old = g->im; if (!q) return; for (int i = 0; i < g->im_n; i++) { int a = 0, b = 0; for (int j = 0; j < NATT; j++) if (nm >> j & 1) { if (om >> j & 1) { memcpy(q + i * ns + b, old + i * os + a, 16); a += 4; } else memcpy(q + i * ns + b, v, 16); b += 4; } } free(old); g->im = q; g->im_cap = cap; g->im_mask = nm; g->im_st = ns; } if (k == A_COLOR && !g->in && g->en & E_CMAT) g->ffver++; return; }
    if (!g->in) return; if (g->im_n == g->im_cap || !g->im) { int cap = g->im_cap ? g->im_cap * 2 : 1024; float *q = realloc(g->im, (size_t)cap * (size_t)g->im_st * 4); if (!q) return; g->im = q; g->im_cap = cap; } float *d = g->im + (size_t)g->im_n++ * (size_t)g->im_st; if (!k) memcpy(g->cur[A_POS], v, 16); for (u32 m = g->im_mask; m; m &= m - 1, d += 4) memcpy(d, g->cur[__builtin_ctz(m)], 16);
}
LI(glBegin) { CHK(U32(0) <= 13, 0x500) CHK(!g->in, 0x502) g->in = true; g->prim = U32(0); g->im_n = 0; g->leg.lcount = 0; if (!g->im_mask) { g->im_mask = 1u << A_POS | 1u << A_NORMAL | 1u << A_COLOR | 1u << A_TEX; g->im_st = 16; } return 0; }
LI(glEnd) { if (!g->in) { err(g, 0x502); return 0; } g->in = false; im_flush(g); return 0; }
#define N_(v, T, D) ((float)((double)(v) / D))
#define VX(name, A, D2, T, S, d, ARG) LI(name##2##S) { attr(g, A, d(ARG(c, 0)), d(ARG(c, 1)), 0, 1); return 0; } LI(name##3##S) { attr(g, A, d(ARG(c, 0)), d(ARG(c, 1)), d(ARG(c, 2)), 1); return 0; } LVI(name##2##S##v, 0, 2 * sizeof(T)) { const T *v = P(T, 0); attr(g, A, d(v[0]), d(v[1]), 0, 1); return 0; } LVI(name##3##S##v, 0, 3 * sizeof(T)) { const T *v = P(T, 0); attr(g, A, d(v[0]), d(v[1]), d(v[2]), 1); return 0; }
#define V4(name, A, T, S, d, ARG) LI(name##4##S) { attr(g, A, d(ARG(c, 0)), d(ARG(c, 1)), d(ARG(c, 2)), d(ARG(c, 3))); return 0; } LVI(name##4##S##v, 0, 4 * sizeof(T)) { const T *v = P(T, 0); attr(g, A, d(v[0]), d(v[1]), d(v[2]), d(v[3])); return 0; }
#define AI(c, i) ((i32)arg(c, i))
#define AS(c, i) ((i16)arg(c, i))
#define AB(c, i) ((i8)arg(c, i))
#define AUB(c, i) ((u8)arg(c, i))
#define AUS(c, i) ((u16)arg(c, i))
#define AUI(c, i) ((u32)arg(c, i))
#define FL(x) ((float)(x))
#define NB(x) ((float)(2 * (x) + 1) / 255)
#define NUB(x) ((float)(x) / 255)
#define NS(x) ((float)(2 * (x) + 1) / 65535)
#define NUS(x) ((float)(x) / 65535)
#define NI(x) ((float)((2.0 * (x) + 1) / 4294967295.0))
#define NUI(x) ((float)((double)(x) / 4294967295.0))
VX(glVertex, A_POS, 0, float, f, FL, argf) VX(glVertex, A_POS, 0, double, d, FL, argd) VX(glVertex, A_POS, 0, i32, i, FL, AI) VX(glVertex, A_POS, 0, i16, s, FL, AS) V4(glVertex, A_POS, float, f, FL, argf) V4(glVertex, A_POS, double, d, FL, argd) V4(glVertex, A_POS, i32, i, FL, AI) V4(glVertex, A_POS, i16, s, FL, AS)
VX(glTexCoord, A_TEX, 0, float, f, FL, argf) VX(glTexCoord, A_TEX, 0, double, d, FL, argd) VX(glTexCoord, A_TEX, 0, i32, i, FL, AI) VX(glTexCoord, A_TEX, 0, i16, s, FL, AS) V4(glTexCoord, A_TEX, float, f, FL, argf) V4(glTexCoord, A_TEX, double, d, FL, argd) V4(glTexCoord, A_TEX, i32, i, FL, AI) V4(glTexCoord, A_TEX, i16, s, FL, AS)
LI(glTexCoord1f) { attr(g, A_TEX, argf(c, 0), 0, 0, 1); return 0; } LI(glTexCoord1d) { attr(g, A_TEX, (float)argd(c, 0), 0, 0, 1); return 0; }
#define C3(S, T, d, ARG) LI(glColor3##S) { attr(g, A_COLOR, d(ARG(c, 0)), d(ARG(c, 1)), d(ARG(c, 2)), 1); return 0; } LVI(glColor3##S##v, 0, 3 * sizeof(T)) { const T *v = P(T, 0); attr(g, A_COLOR, d(v[0]), d(v[1]), d(v[2]), 1); return 0; } V4(glColor, A_COLOR, T, S, d, ARG)
C3(f, float, FL, argf) C3(d, double, FL, argd) C3(b, i8, NB, AB) C3(ub, u8, NUB, AUB) C3(s, i16, NS, AS) C3(us, u16, NUS, AUS) C3(i, i32, NI, AI) C3(ui, u32, NUI, AUI)
#define N3(S, T, d, ARG) LI(glNormal3##S) { attr(g, A_NORMAL, d(ARG(c, 0)), d(ARG(c, 1)), d(ARG(c, 2)), 0); return 0; } LVI(glNormal3##S##v, 0, 3 * sizeof(T)) { const T *v = P(T, 0); attr(g, A_NORMAL, d(v[0]), d(v[1]), d(v[2]), 0); return 0; }
N3(f, float, FL, argf) N3(d, double, FL, argd) N3(b, i8, NB, AB) N3(s, i16, NS, AS) N3(i, i32, NI, AI)
#define MT (A_TEX + ((int)(U32(0) - 0x84C0) & 7))
LI(glMultiTexCoord1f) { attr(g, MT, argf(c, 1), 0, 0, 1); return 0; } LI(glMultiTexCoord2f) { attr(g, MT, argf(c, 1), argf(c, 2), 0, 1); return 0; } LI(glMultiTexCoord3f) { attr(g, MT, argf(c, 1), argf(c, 2), argf(c, 3), 1); return 0; } LI(glMultiTexCoord4f) { attr(g, MT, argf(c, 1), argf(c, 2), argf(c, 3), argf(c, 4)); return 0; } LVI(glMultiTexCoord2fv, 1, 8) { const float *v = P(float, 1); attr(g, MT, v[0], v[1], 0, 1); return 0; } LVI(glMultiTexCoord3fv, 1, 12) { const float *v = P(float, 1); attr(g, MT, v[0], v[1], v[2], 1); return 0; } LVI(glMultiTexCoord4fv, 1, 16) { const float *v = P(float, 1); attr(g, MT, v[0], v[1], v[2], v[3]); return 0; }
LI(glSecondaryColor3f) { attr(g, A_SEC, argf(c, 0), argf(c, 1), argf(c, 2), 1); return 0; } LVI(glSecondaryColor3fv, 0, 12) { const float *v = P(float, 0); attr(g, A_SEC, v[0], v[1], v[2], 1); return 0; } LI(glSecondaryColor3ub) { attr(g, A_SEC, NUB(AUB(c, 0)), NUB(AUB(c, 1)), NUB(AUB(c, 2)), 1); return 0; } LI(glFogCoordf) { attr(g, A_FOG, argf(c, 0), 0, 0, 1); return 0; }
#define VAI ((int)(U32(0) & 15))
LI(glVertexAttrib1f) { attr(g, VAI, argf(c, 1), 0, 0, 1); return 0; } LI(glVertexAttrib2f) { attr(g, VAI, argf(c, 1), argf(c, 2), 0, 1); return 0; } LI(glVertexAttrib3f) { attr(g, VAI, argf(c, 1), argf(c, 2), argf(c, 3), 1); return 0; } LI(glVertexAttrib4f) { attr(g, VAI, argf(c, 1), argf(c, 2), argf(c, 3), argf(c, 4)); return 0; } LVI(glVertexAttrib1fv, 1, 4) { attr(g, VAI, P(float, 1)[0], 0, 0, 1); return 0; } LVI(glVertexAttrib2fv, 1, 8) { const float *v = P(float, 1); attr(g, VAI, v[0], v[1], 0, 1); return 0; } LVI(glVertexAttrib3fv, 1, 12) { const float *v = P(float, 1); attr(g, VAI, v[0], v[1], v[2], 1); return 0; } LVI(glVertexAttrib4fv, 1, 16) { const float *v = P(float, 1); attr(g, VAI, v[0], v[1], v[2], v[3]); return 0; } LI(glVertexAttrib4Nub) { attr(g, VAI, NUB(AUB(c, 1)), NUB(AUB(c, 2)), NUB(AUB(c, 3)), NUB(AUB(c, 4))); return 0; }
GI(glVertexAttribI4i) { for (int k = 0; k < 4; k++) memcpy(&g->cur[VAI][k], (u32[]){ U32(k + 1) }, 4); return 0; } GI(glVertexAttribI4ui) { for (int k = 0; k < 4; k++) memcpy(&g->cur[VAI][k], (u32[]){ U32(k + 1) }, 4); return 0; }
static void elem(GL *g, u32 i) { const Vao *v = g->vao; float p[4] = { 0 }; int pk = -1; for (int k = NATT - 1; k >= 0; k--) { const Arr *a = &v->a[k]; if (!a->on) continue; int z; attr_fmt(g, a, &z); if (!z) z = 16; u32 st = a->stride ? a->stride : (u32)z; const u8 *s = (const u8 *)a->ptr; if (a->buf) { buf_cpu(g, a->buf); if (a->ptr + (u64)i * st + (u64)z > a->buf->size) continue; s = a->buf->data + a->ptr; } float f[4]; attr_float(a, s + (u64)i * st, f); if (k == A_POS || !k) { memcpy(p, f, 16); pk = k; } else attr(g, k, f[0], f[1], f[2], f[3]); } if (pk >= 0) attr(g, pk, p[0], p[1], p[2], p[3]); }
GI(glArrayElement) { elem(g, U32(0)); return 0; }

// ======== display list: ghi lại từng lời gọi rồi gọi lại ========
struct Node { struct Node *next; ApiFn fn; int parg; u64 a[11]; double x[4]; u8 blob[]; };
typedef struct { Node *head; } List;
static u64 p_attr(Cpu *c) { GL *g = cur; attr(g, (int)arg(c, 4), argf(c, 0), argf(c, 1), argf(c, 2), argf(c, 3)); return 0; }
static Node *node(GL *g, ApiFn fn, size_t blob) { Node *n = calloc(1, sizeof *n + blob); if (!n) return NULL; n->fn = fn; n->parg = -1; if (g->ltail) g->ltail->next = n; else g->lhead = n; g->ltail = n; return n; }
static bool record_v(GL *g, Cpu *c, ApiFn fn, int pa, size_t bytes) {
    if (g->ldepth) return false; Node *n = node(g, fn, bytes); if (!n) return false; for (int k = 0; k < 4; k++) { n->a[k] = arg(c, k); memcpy(&n->x[k], &c->x[k], 8); } for (int k = 4; k < 11; k++) n->a[k] = arg(c, k); if (pa >= 0 && n->a[pa] && bytes) { memcpy(n->blob, (void *)n->a[pa], bytes); n->parg = pa; } return g->lmode == 0x1300;
}
static void call_node(Cpu *c, Node *n) { u64 st[16], r[5] = { c->r[RCX], c->r[RDX], c->r[R8], c->r[R9], c->r[RSP] }; u8 x[4][16]; for (int k = 0; k < 4; k++) memcpy(x[k], &c->x[k], 16); st[0] = 0; for (int k = 0; k < 11; k++) st[k + 1] = n->parg == k ? (u64)n->blob : n->a[k]; c->r[RCX] = st[1]; c->r[RDX] = st[2]; c->r[R8] = st[3]; c->r[R9] = st[4]; c->r[RSP] = (u64)st; for (int k = 0; k < 4; k++) memcpy(&c->x[k], &n->x[k], 8); n->fn(c); c->r[RCX] = r[0]; c->r[RDX] = r[1]; c->r[R8] = r[2]; c->r[R9] = r[3]; c->r[RSP] = r[4]; for (int k = 0; k < 4; k++) memcpy(&c->x[k], x[k], 16); }
static void rec_vertex(GL *g, u32 i) { const Vao *v = g->vao; for (int q = 0; q < 2; q++) for (int k = 0; k < NATT; k++) { const Arr *a = &v->a[k]; bool pos = k == A_POS || !k; if (!a->on || pos != (q == 1) || (!k && v->a[A_POS].on)) continue; int z; attr_fmt(g, a, &z); if (!z) z = 16; u32 st = a->stride ? a->stride : (u32)z; const u8 *s = a->buf ? a->buf->data + a->ptr : (const u8 *)a->ptr; if (a->buf && a->ptr + (u64)i * st + (u64)z > a->buf->size) continue; float f[4]; attr_float(a, s + (u64)i * st, f); Node *n = node(g, p_attr, 0); if (!n) return; for (int j = 0; j < 4; j++) { float t[2] = { f[j], 0 }; memcpy(&n->x[j], t, 8); } n->a[4] = (u64)k; } }
static bool record(GL *g, Cpu *c, ApiFn fn) {
    if (g->ldepth) return false; if (fn == glDrawArrays || fn == glDrawElements || fn == glDrawRangeElements) { // dữ liệu mảng được đọc ngay lúc ghi
        u32 mode = U32(0); i64 n = fn == glDrawArrays ? I32(2) : fn == glDrawElements ? I32(1) : I32(3); int o = fn == glDrawRangeElements ? 4 : 2; u32 it = U32(o); u64 p = arg(c, o + 1); const u8 *ix = fn == glDrawArrays ? NULL : g->vao->ibo ? g->vao->ibo->data + p : (const u8 *)p; Node *b = node(g, glBegin, 0); if (b) b->a[0] = mode; for (i64 k = 0; k < n; k++) rec_vertex(g, fn == glDrawArrays ? (u32)(I32(1) + k) : it == 0x1401 ? ix[k] : it == 0x1403 ? ((const u16 *)(const void *)ix)[k] : ((const u32 *)(const void *)ix)[k]); node(g, glEnd, 0); return g->lmode == 0x1300; }
    return record_v(g, c, fn, -1, 0);
}
static void list_free(List *l) { for (Node *n = l->head; n;) { Node *m = n->next; free(n); n = m; } free(l); }
G(glGenLists) { CHK(I32(0) >= 0, 0x501) if (!I32(0)) return 0; u32 b = g->sh->list.next ? g->sh->list.next : 1; for (int k = 0; k < I32(0); k++) { u32 i = nm_new(&g->sh->list); List *l = calloc(1, sizeof *l); if (!l || !nm_set(&g->sh->list, i, l)) { free(l); err(g, 0x505); return 0; } } return b; }
G(glNewList) { CHK(U32(0), 0x501) CHK(U32(1) == 0x1300 || U32(1) == 0x1301, 0x500) CHK(!g->list, 0x502) g->list = U32(0); g->lmode = U32(1); g->lhead = g->ltail = NULL; return 0; }
G(glEndList) { if (!g->list) { err(g, 0x502); return 0; } List *l = calloc(1, sizeof *l), *o = nm_get(&g->sh->list, g->list); if (l) l->head = g->lhead; if (o) list_free(o); nm_set(&g->sh->list, g->list, l); g->list = 0; g->lhead = g->ltail = NULL; return 0; }
static void run_list(Cpu *c, GL *g, u32 n) { List *l = nm_get(&g->sh->list, n); if (!l || g->ldepth > 60) return; g->ldepth++; for (Node *k = l->head; k; k = k->next) call_node(c, k); g->ldepth--; }
LI(glCallList) { run_list(c, g, U32(0)); return 0; }
static size_t lists_bytes(u32 t, i64 n) { return (size_t)MAX(n, 0) * (t == 0x1400 || t == 0x1401 ? 1u : t == 0x1402 || t == 0x1403 || t == 0x1407 ? 2u : t == 0x1408 ? 3u : 4u); }
LVI(glCallLists, 2, lists_bytes(U32(1), I32(0))) { const u8 *p = P(u8, 2); u32 t = U32(1), base = g->lbase; int n = I32(0); CHK(n >= 0, 0x501) CHK(t >= 0x1400 && t <= 0x1409, 0x500) for (int k = 0; k < n; k++) { u32 v = 0; switch (t) { case 0x1400: v = (u32)(i32)(i8)p[k]; break; case 0x1401: v = p[k]; break; case 0x1402: v = (u32)(i32)((const i16 *)(const void *)p)[k]; break; case 0x1403: v = ((const u16 *)(const void *)p)[k]; break; case 0x1406: v = (u32)(i32)((const float *)(const void *)p)[k]; break; case 0x1407: v = (u32)p[k * 2] << 8 | p[k * 2 + 1]; break; case 0x1408: v = (u32)p[k * 3] << 16 | (u32)p[k * 3 + 1] << 8 | p[k * 3 + 2]; break; case 0x1409: v = (u32)p[k * 4] << 24 | (u32)p[k * 4 + 1] << 16 | (u32)p[k * 4 + 2] << 8 | p[k * 4 + 3]; break; default: v = ((const u32 *)(const void *)p)[k]; } run_list(c, g, base + v); } return 0; }
L(glListBase) { g->lbase = U32(0); return 0; } G(glIsList) { return nm_get(&g->sh->list, U32(0)) != NULL; } G(glDeleteLists) { CHK(I32(1) >= 0, 0x501) for (u32 k = 0; k < U32(1) && k < 1u << 20; k++) { List *l = nm_get(&g->sh->list, U32(0) + k); if (l) { list_free(l); nm_set(&g->sh->list, U32(0) + k, NULL); } } return 0; }

// ======== trạng thái ========
static u32 cap_bit(u32 p) { switch (p) { case 0xBE2: return E_BLEND; case 0xB44: return E_CULL; case 0xB71: return E_DEPTH; case 0xB90: return E_STENCIL; case 0xC11: return E_SCISSOR; case 0x8037: return E_POFF; case 0xBD0: return E_DITHER; case 0x809D: return E_MSAA; case 0x809E: return E_A2C; case 0xBF2: return E_LOGIC; case 0x8F9D: return E_RESTART; case 0x8D69: return E_RESTARTF; case 0x8DB9: return E_SRGB; case 0x864F: return E_CLAMP; case 0x8642: return E_PSIZE; case 0xBC0: return E_ALPHA; case 0xB50: return E_LIGHT; case 0xB60: return E_FOG; case 0xB57: return E_CMAT; case 0xBA1: return E_NORM; case 0x803A: return E_RESC; case 0xB20: return E_SMOOTHL; case 0xB10: return E_PSMOOTH; case 0xB41: return E_SMOOTHP; case 0xB24: return E_STIPL; case 0xB42: return E_STIPP; case 0x8458: return E_CSUM; case 0x8C89: return E_RDISC; case 0x884F: return E_SEAM; case 0x8861: return E_SPRITE; default: return 0; } }
static bool cap_known(u32 p) { // những tên mà OpenGL có nhưng engine không phải làm gì
    return cap_bit(p) || map_index(p) >= 0 || (p >= 0xC60 && p <= 0xC63) || (p >= 0x4000 && p < 0x4008) || (p >= 0x3000 && p < 0x3008) || AMONG(p, 0xDE0, 0xDE1, 0x806F, 0x8513, 0x84F5, 0xD80, 0xBF1, 0x809F, 0x80A0, 0x8E51, 0x8C36, 0x92E0, 0x8242, 0x2A01, 0x2A02, 0x8643);
}
static void cmat_sync(GL *g) { if (g->en & E_CMAT) for (int k = 0; k < 2; k++) if (g->cmat_f == 0x408 || g->cmat_f == (k ? 0x405u : 0x404u)) { Mat *m = &g->mat[k]; const float *v = g->cur[A_COLOR]; u32 p = g->cmat_m; if (p == 0x1200 || p == 0x1602) memcpy(m->amb, v, 16); if (p == 0x1201 || p == 0x1602) memcpy(m->dif, v, 16); if (p == 0x1202) memcpy(m->spec, v, 16); if (p == 0x1600) memcpy(m->emi, v, 16); g->ffver++; } } // màu hiện hành ghi vào vật liệu, và ở lại khi tắt GL_COLOR_MATERIAL
static void cap_set(GL *g, u32 p, bool on) { if (!cap_known(p)) { log_api("glEnable %#x: lạ", p); err(g, 0x500); return; } if (p == 0xB57 && !on) cmat_sync(g); int mi=map_index(p); if (mi>=0) { g->maps[mi].on=on; return; } static const u16 tg[] = { 0xDE0, 0xDE1, 0x806F, 0x8513 }; for (int k = 0; k < 4; k++) if (p == tg[k]) { g->env[g->act & 7].on[k] = on; return; } if (p >= 0xC60 && p <= 0xC63) { Env *e = &g->env[g->act & 7]; e->gen = on ? e->gen | 1u << (p - 0xC60) : e->gen & ~(1u << (p - 0xC60)); return; } if (p >= 0x4000 && p < 0x4008) { g->lights = on ? g->lights | 1u << (p - 0x4000) : g->lights & ~(1u << (p - 0x4000)); return; } if (p >= 0x3000 && p < 0x3008) { g->clips = on ? g->clips | 1u << (p - 0x3000) : g->clips & ~(1u << (p - 0x3000)); return; } if (p == 0xD80) { g->anorm = on; return; } if (p == 0x3000 || p == 0xB57) g->ffver++; u32 b = cap_bit(p); if (b) g->en = on ? g->en | b : g->en & ~b; if (b == E_BLEND) for (int k = 0; k < 8; k++) g->blend[k] = on; }
static bool cap_get(GL *g, u32 p) { int mi=map_index(p); if (mi>=0) return g->maps[mi].on; static const u16 tg[] = { 0xDE0, 0xDE1, 0x806F, 0x8513 }; for (int k = 0; k < 4; k++) if (p == tg[k]) return g->env[g->act & 7].on[k]; if (p >= 0xC60 && p <= 0xC63) return g->env[g->act & 7].gen >> (p - 0xC60) & 1; if (p >= 0x4000 && p < 0x4008) return g->lights >> (p - 0x4000) & 1; if (p >= 0x3000 && p < 0x3008) return g->clips >> (p - 0x3000) & 1; if (p == 0xD80) return g->anorm; return (g->en & cap_bit(p)) != 0; }
static int cl_slot(GL *g, u32 a) { return a == 0x8074 ? A_POS : a == 0x8075 ? A_NORMAL : a == 0x8076 ? A_COLOR : a == 0x8078 ? A_TEX + g->cact : a == 0x8079 ? A_EDGE : a == 0x845E ? A_SEC : a == 0x8457 ? A_FOG : -1; }
L(glEnable) { cap_set(g, U32(0), true); return 0; } L(glDisable) { cap_set(g, U32(0), false); return 0; } G(glIsEnabled) { u32 p = U32(0); int k = cl_slot(g, p); if (k >= 0) return g->vao->a[k].on; if (p == 0x8077) return 0; CHK(cap_known(p), 0x500) return cap_get(g, p); } G(glEnablei) { if (U32(0) == 0xBE2 && U32(1) < 8) g->blend[U32(1)] = true; return 0; } G(glDisablei) { if (U32(0) == 0xBE2 && U32(1) < 8) g->blend[U32(1)] = false; return 0; } G(glIsEnabledi) { return U32(1) < 8 && g->blend[U32(1)]; }
static bool is_func(u32 f) { return f >= 0x200 && f <= 0x207; }
static bool is_face(u32 f) { return f == 0x404 || f == 0x405 || f == 0x408; }
static bool is_factor(u32 f) { return f < 2 || (f >= 0x300 && f <= 0x308) || (f >= 0x8001 && f <= 0x8004) || f == 0x8589 || (f >= 0x88F9 && f <= 0x88FB); }
static bool is_blend_op(u32 o) { return AMONG(o, 0x8006, 0x8007, 0x8008, 0x800A, 0x800B); }
static bool is_sten_op(u32 o) { return AMONG(o, 0, 0x1E00, 0x1E01, 0x1E02, 0x1E03, 0x150A, 0x8507, 0x8508); }
static void bl_set(GL *g, int a, int b, u32 s, u32 d, u32 sa, u32 da) { for (int k = a; k < b; k++) { g->bl[k].s = s; g->bl[k].d = d; g->bl[k].sa = sa; g->bl[k].da = da; } } static void be_set(GL *g, int a, int b, u32 o, u32 oa) { for (int k = a; k < b; k++) { g->bl[k].op = o; g->bl[k].opa = oa; } }
L(glBlendFunc) { CHK(is_factor(U32(0)) && is_factor(U32(1)), 0x500) bl_set(g, 0, 8, U32(0), U32(1), U32(0), U32(1)); return 0; } L(glBlendFuncSeparate) { CHK(is_factor(U32(0)) && is_factor(U32(1)) && is_factor(U32(2)) && is_factor(U32(3)), 0x500) bl_set(g, 0, 8, U32(0), U32(1), U32(2), U32(3)); return 0; } L(glBlendEquation) { CHK(is_blend_op(U32(0)), 0x500) be_set(g, 0, 8, U32(0), U32(0)); return 0; } L(glBlendEquationSeparate) { CHK(is_blend_op(U32(0)) && is_blend_op(U32(1)), 0x500) be_set(g, 0, 8, U32(0), U32(1)); return 0; } G(glBlendFunci) { int k = I32(0) & 7; bl_set(g, k, k + 1, U32(1), U32(2), U32(1), U32(2)); return 0; } G(glBlendFuncSeparatei) { int k = I32(0) & 7; bl_set(g, k, k + 1, U32(1), U32(2), U32(3), U32(4)); return 0; } G(glBlendEquationi) { int k = I32(0) & 7; be_set(g, k, k + 1, U32(1), U32(1)); return 0; } L(glBlendColor) { for (int k = 0; k < 4; k++) g->bc[k] = argf(c, k); return 0; }
L(glColorMask) { for (int k = 0; k < 8; k++) for (int j = 0; j < 4; j++) g->mask[k][j] = (arg(c, j) & 255) != 0; return 0; } G(glColorMaski) { for (int j = 0; j < 4; j++) g->mask[I32(0) & 7][j] = (arg(c, j + 1) & 255) != 0; return 0; } L(glDepthMask) { g->zmask = arg(c, 0) & 255; return 0; } L(glDepthFunc) { CHK(is_func(U32(0)), 0x500) g->zfunc = U32(0); return 0; } L(glDepthRange) { for (int k = 0; k < 2; k++) g->zr[k] = fmin(fmax(argd(c, k), 0), 1); return 0; } G(glDepthRangef) { g->zr[0] = argf(c, 0); g->zr[1] = argf(c, 1); return 0; }
L(glViewport) { if (I32(2) < 0 || I32(3) < 0) { err(g, 0x501); return 0; } g->sized = true; for (int k = 0; k < 4; k++) g->vp[k] = (float)I32(k); return 0; } L(glScissor) { CHK(I32(2) >= 0 && I32(3) >= 0, 0x501) g->sized = true; for (int k = 0; k < 4; k++) g->sc[k] = I32(k); return 0; } L(glCullFace) { CHK(is_face(U32(0)), 0x500) g->cull = U32(0); return 0; } L(glFrontFace) { CHK(U32(0) == 0x900 || U32(0) == 0x901, 0x500) g->front = U32(0); return 0; } L(glPolygonMode) { u32 f = U32(0), m = U32(1); CHK(is_face(f) && m >= 0x1B00 && m <= 0x1B02, 0x500) if (f != 0x405) g->pmode = m; if (f != 0x404) g->leg.pmb = m; return 0; } L(glPolygonOffset) { g->poff[0] = argf(c, 0); g->poff[1] = argf(c, 1); g->poff[2] = 0; return 0; } L(glLineWidth) { CHK(argf(c, 0) > 0, 0x501) g->lw = argf(c, 0); return 0; } L(glPointSize) { CHK(argf(c, 0) > 0, 0x501) g->psz = argf(c, 0); g->ffver++; return 0; } L(glLogicOp) { CHK(U32(0) - 0x1500 < 16, 0x500) g->lop = U32(0); return 0; } G(glProvokingVertex) { g->prov = U32(0); return 0; } G(glPrimitiveRestartIndex) { g->restart = U32(0); return 0; } L(glShadeModel) { CHK(U32(0) == 0x1D00 || U32(0) == 0x1D01, 0x500) g->shade = U32(0); return 0; } L(glAlphaFunc) { CHK(is_func(U32(0)), 0x500) g->afunc = U32(0); g->aref = sat(argf(c, 1)); g->ffver++; return 0; }
static void st_f(GL *g, u32 f, u32 fn, u32 r, u32 m) { for (int k = 0; k < 2; k++) if (f == 0x408 || f == (k ? 0x405u : 0x404u)) { g->st[k].func = fn; g->st[k].ref = r; g->st[k].rm = m; } } static void st_o(GL *g, u32 f, u32 a, u32 b, u32 d) { for (int k = 0; k < 2; k++) if (f == 0x408 || f == (k ? 0x405u : 0x404u)) { g->st[k].sf = a; g->st[k].zf = b; g->st[k].zp = d; } }
L(glStencilFunc) { CHK(is_func(U32(0)), 0x500) st_f(g, 0x408, U32(0), U32(1), U32(2)); return 0; } L(glStencilFuncSeparate) { CHK(is_face(U32(0)) && is_func(U32(1)), 0x500) st_f(g, U32(0), U32(1), U32(2), U32(3)); return 0; } L(glStencilOp) { CHK(is_sten_op(U32(0)) && is_sten_op(U32(1)) && is_sten_op(U32(2)), 0x500) st_o(g, 0x408, U32(0), U32(1), U32(2)); return 0; } L(glStencilOpSeparate) { CHK(is_face(U32(0)) && is_sten_op(U32(1)) && is_sten_op(U32(2)) && is_sten_op(U32(3)), 0x500) st_o(g, U32(0), U32(1), U32(2), U32(3)); return 0; } L(glStencilMask) { g->st[0].wm = g->st[1].wm = U32(0); return 0; } L(glStencilMaskSeparate) { for (int k = 0; k < 2; k++) if (U32(0) == 0x408 || U32(0) == (k ? 0x405u : 0x404u)) g->st[k].wm = U32(1); return 0; }
static void pixst(GL *g, u32 p, int v) { // ô 0: ALIGNMENT, 1..5: ROW_LENGTH, SKIP_ROWS, SKIP_PIXELS, IMAGE_HEIGHT, SKIP_IMAGES, 6: LSB_FIRST, 7: SWAP_BYTES
    static const u16 k[2][8] = { { 0xD05, 0xD02, 0xD03, 0xD04, 0x806C, 0x806B, 0xD01, 0xD00 }, { 0xCF5, 0xCF2, 0xCF3, 0xCF4, 0x806E, 0x806D, 0xCF1, 0xCF0 } };
    for (int u = 0; u < 2; u++) for (int j = 0; j < 8; j++) if (p == k[u][j]) { if (j < 6 && (v < 0 || (!j && v != 1 && v != 2 && v != 4 && v != 8))) { err(g, 0x501); return; } (u ? g->unpack : g->pack)[j] = j > 5 ? v != 0 : v; return; }
    if (!AMONG(p, 0x9127, 0x9128, 0x9129, 0x912A, 0x912B, 0x912C, 0x912D, 0x912E)) err(g, 0x500); // ARB_compressed_texture_pixel_storage: nhận mà không dùng
}
G(glPixelStorei) { pixst(g, U32(0), I32(1)); return 0; } G(glPixelStoref) { pixst(g, U32(0), (int)floorf(argf(c, 1) + 0.5f)); return 0; }
static int hint_ix(u32 p) { static const u16 k[] = { 0xC50, 0xC51, 0xC52, 0xC53, 0xC54, 0x84EF, 0x8192, 0x8B8B }; for (int j = 0; j < 8; j++) if (k[j] == p) return j; return -1; }
L(glHint) { int k = hint_ix(U32(0)); CHK(k >= 0 && U32(1) >= 0x1100 && U32(1) <= 0x1102, 0x500) g->leg.hint[k] = U32(1); return 0; } static void show_front(GL *g); G(glFlush) { show_front(g); gfx_flush(g->g); return 0; } G(glFinish) { show_front(g); gfx_finish(g->g); return 0; }
static u64 glGetError(Cpu *c) { (void)c; GL *g = cur; if (!g) return 0x502; if (g->in) { err(g, 0x502); return 0x502; } u32 e = g->err; g->err = 0; return e; } /* không có ngữ cảnh, hay giữa glBegin và glEnd: Windows trả GL_INVALID_OPERATION */ G(glPointParameterf) { return 0; } G(glPointParameteri) { return 0; } G(glSampleCoverage) { return 0; } G(glClampColor) { return 0; } L(glLineStipple) { g->leg.lrep = (u32)MIN(MAX(I32(0), 1), 256); g->leg.lstip = U32(1) & 0xffff; return 0; } LV(glPolygonStipple, 0, 128) { memcpy(g->stipple, P(void, 0), 128); g->stipv++; return 0; }
G(glPrioritizeTextures) { CHK(I32(0) >= 0, 0x501) for (int k = 0; k < I32(0); k++) { Tex *t = nm_get(&g->sh->tex, P(u32, 1)[k]); if (t) t->prio = sat(P(float, 2)[k]); } return 0; } G(glInvalidateFramebuffer) { return 0; }
// ---- ma trận, đèn, sương ----
L(glMatrixMode) { CHK(U32(0) >= 0x1700 && U32(0) <= 0x1702, 0x500) g->mm = U32(0); return 0; } L(glLoadIdentity) { m_id(top(stk(g))); g->ffver++; return 0; } LV(glLoadMatrixf, 0, 64) { memcpy(top(stk(g)), P(void, 0), 64); g->ffver++; return 0; } LV(glLoadMatrixd, 0, 128) { float *m = top(stk(g)); for (int k = 0; k < 16; k++) m[k] = (float)P(double, 0)[k]; g->ffver++; return 0; } static void mulm(GL *g, const float *m) { float *t = top(stk(g)); m_mul(t, t, m); g->ffver++; }
LV(glMultMatrixf, 0, 64) { mulm(g, P(float, 0)); return 0; } LV(glMultMatrixd, 0, 128) { float m[16]; for (int k = 0; k < 16; k++) m[k] = (float)P(double, 0)[k]; mulm(g, m); return 0; } L(glPushMatrix) { Stk *s = stk(g); if (s->n >= 31) { err(g, 0x503); return 0; } memcpy(s->m[s->n + 1], s->m[s->n], 64); s->n++; return 0; } L(glPopMatrix) { Stk *s = stk(g); if (!s->n) { err(g, 0x504); return 0; } s->n--; g->ffver++; return 0; }
static void transl(GL *g, float x, float y, float z) { float m[16]; m_id(m); m[12] = x; m[13] = y; m[14] = z; mulm(g, m); } static void scale(GL *g, float x, float y, float z) { float m[16]; m_id(m); m[0] = x; m[5] = y; m[10] = z; mulm(g, m); } static void rot(GL *g, float a, float x, float y, float z) { float l = sqrtf(x * x + y * y + z * z), m[16]; if (l != 0) { x /= l; y /= l; z /= l; } float s = sinf(a * 0.017453292f), k = cosf(a * 0.017453292f), q = 1 - k; m_id(m); m[0] = x * x * q + k; m[1] = y * x * q + z * s; m[2] = x * z * q - y * s; m[4] = x * y * q - z * s; m[5] = y * y * q + k; m[6] = y * z * q + x * s; m[8] = x * z * q + y * s; m[9] = y * z * q - x * s; m[10] = z * z * q + k; mulm(g, m); }
L(glTranslatef) { transl(g, argf(c, 0), argf(c, 1), argf(c, 2)); return 0; } L(glTranslated) { transl(g, (float)argd(c, 0), (float)argd(c, 1), (float)argd(c, 2)); return 0; } L(glScalef) { scale(g, argf(c, 0), argf(c, 1), argf(c, 2)); return 0; } L(glScaled) { scale(g, (float)argd(c, 0), (float)argd(c, 1), (float)argd(c, 2)); return 0; } L(glRotatef) { rot(g, argf(c, 0), argf(c, 1), argf(c, 2), argf(c, 3)); return 0; } L(glRotated) { rot(g, (float)argd(c, 0), (float)argd(c, 1), (float)argd(c, 2), (float)argd(c, 3)); return 0; }
L(glOrtho) { double l = argd(c, 0), r = argd(c, 1), b = argd(c, 2), t = argd(c, 3), n = argd(c, 4), f = argd(c, 5); if (l == r || b == t || n == f) { err(g, 0x501); return 0; } float m[16]; m_id(m); m[0] = (float)(2 / (r - l)); m[5] = (float)(2 / (t - b)); m[10] = (float)(-2 / (f - n)); m[12] = (float)(-(r + l) / (r - l)); m[13] = (float)(-(t + b) / (t - b)); m[14] = (float)(-(f + n) / (f - n)); mulm(g, m); return 0; }
L(glFrustum) { double l = argd(c, 0), r = argd(c, 1), b = argd(c, 2), t = argd(c, 3), n = argd(c, 4), f = argd(c, 5); if (l == r || b == t || n == f || n <= 0 || f <= 0) { err(g, 0x501); return 0; } float m[16] = { 0 }; m[0] = (float)(2 * n / (r - l)); m[5] = (float)(2 * n / (t - b)); m[8] = (float)((r + l) / (r - l)); m[9] = (float)((t + b) / (t - b)); m[10] = (float)(-(f + n) / (f - n)); m[11] = -1; m[14] = (float)(-2 * f * n / (f - n)); mulm(g, m); return 0; }
static int plen(u32 p) { return p == 0x1200 || p == 0x1201 || p == 0x1202 || p == 0x1203 || p == 0x1600 || p == 0x1602 || p == 0xB53 || p == 0xB66 || p == 0x2201 || p == 0x2501 || p == 0x2502 ? 4 : p == 0x1204 ? 3 : 1; }
static void light(GL *g, u32 i, u32 p, const float *v, int n) { // n: 1 nếu gọi bằng hàm nhận một số
    i -= 0x4000; if (i > 7 || p < 0x1200 || p > 0x1209 || (n == 1 && plen(p) > 1)) { err(g, 0x500); return; } if ((p == 0x1205 && !(v[0] >= 0 && v[0] <= 128)) || (p == 0x1206 && !(v[0] >= 0 && v[0] <= 90) && v[0] != 180) || (p >= 0x1207 && !(v[0] >= 0))) { err(g, 0x501); return; }
    Light *l = &g->li[i]; g->ffver++; switch (p) { case 0x1200: memcpy(l->amb, v, 16); break; case 0x1201: memcpy(l->dif, v, 16); break; case 0x1202: memcpy(l->spec, v, 16); break; case 0x1203: m_vec(l->pos, top(&g->mv), v); break; case 0x1204: { float q[4] = { v[0], v[1], v[2], 0 }, r[4]; m_vec(r, top(&g->mv), q); memcpy(l->dir, r, 12); break; } case 0x1205: l->exp = v[0]; break; case 0x1206: l->cut = v[0]; break; default: l->att[p - 0x1207] = v[0]; } }
LV(glLightfv, 2, plen(U32(1)) * 4) { light(g, U32(0), U32(1), P(float, 2), 4); return 0; } L(glLightf) { float v[4] = { argf(c, 2) }; light(g, U32(0), U32(1), v, 1); return 0; } L(glLighti) { float v[4] = { (float)I32(2) }; light(g, U32(0), U32(1), v, 1); return 0; } LV(glLightiv, 2, plen(U32(1)) * 4) { float v[4]; for (int k = 0; k < plen(U32(1)); k++) v[k] = U32(1) <= 0x1202 ? NI(P(i32, 2)[k]) : (float)P(i32, 2)[k]; light(g, U32(0), U32(1), v, 4); return 0; }
static void lmodel(GL *g, u32 p, const float *v) { if (p != 0xB53 && p != 0xB51 && p != 0xB52 && p != 0x81F8) { err(g, 0x500); return; } g->ffver++; if (p == 0xB53) memcpy(g->lamb, v, 16); else if (p == 0xB51) g->lview = v[0] != 0; else if (p == 0xB52) g->ltwo = v[0] != 0; else if (p == 0x81F8) g->lsep = (u32)v[0]; } LV(glLightModelfv, 1, plen(U32(0)) * 4) { lmodel(g, U32(0), P(float, 1)); return 0; } L(glLightModelf) { float v[4] = { argf(c, 1) }; lmodel(g, U32(0), v); return 0; } L(glLightModeli) { float v[4] = { (float)I32(1) }; lmodel(g, U32(0), v); return 0; }
static void material(GL *g, u32 f, u32 p, const float *v, int n) { if (!is_face(f) || (p != 0x1601 && p != 0x1603 && plen(p) != 4) || (n == 1 && p != 0x1601)) { err(g, 0x500); return; } if (p == 0x1601 && !(v[0] >= 0 && v[0] <= 128)) { err(g, 0x501); return; } g->ffver++; for (int k = 0; k < 2; k++) if (f == 0x408 || f == (k ? 0x405u : 0x404u)) { Mat *m = &g->mat[k]; if (p == 0x1200 || p == 0x1602) memcpy(m->amb, v, 16); if (p == 0x1201 || p == 0x1602) memcpy(m->dif, v, 16); if (p == 0x1202) memcpy(m->spec, v, 16); if (p == 0x1600) memcpy(m->emi, v, 16); if (p == 0x1601) m->shin = v[0]; } } LVI(glMaterialfv, 2, plen(U32(1)) * 4) { material(g, U32(0), U32(1), P(float, 2), 4); return 0; } LI(glMaterialf) { float v[4] = { argf(c, 2) }; material(g, U32(0), U32(1), v, 1); return 0; } LI(glMateriali) { float v[4] = { (float)I32(2) }; material(g, U32(0), U32(1), v, 1); return 0; } L(glColorMaterial) { CHK(is_face(U32(0)) && (U32(1) == 0x1600 || (U32(1) >= 0x1200 && U32(1) <= 0x1202) || U32(1) == 0x1602), 0x500) cmat_sync(g); g->ffver++; g->cmat_f = U32(0); g->cmat_m = U32(1); return 0; }
static void fogp(GL *g, u32 p, const float *v) { if ((p < 0xB61 || p > 0xB66) && p != 0x8450) { err(g, 0x500); return; } if (p == 0xB65 && v[0] != 0x2601 && v[0] != 0x800 && v[0] != 0x801) { err(g, 0x500); return; } if (p == 0xB62 && !(v[0] >= 0)) { err(g, 0x501); return; } g->ffver++; if (p == 0xB65) g->fogm = (u32)v[0]; else if (p == 0xB62) g->fogd = v[0]; else if (p == 0xB63) g->fogs = v[0]; else if (p == 0xB64) g->foge = v[0]; else if (p == 0xB66) memcpy(g->fogc, v, 16); else if (p == 0x8450) g->fogsrc = (u32)v[0]; } LV(glFogfv, 1, plen(U32(0)) * 4) { fogp(g, U32(0), P(float, 1)); return 0; } L(glFogf) { float v[4] = { argf(c, 1) }; fogp(g, U32(0), v); return 0; } L(glFogi) { float v[4] = { (float)I32(1) }; fogp(g, U32(0), v); return 0; } LV(glFogiv, 1, plen(U32(0)) * 4) { float v[4]; for (int k = 0; k < plen(U32(0)); k++) v[k] = U32(0) == 0xB66 ? NI(P(i32, 1)[k]) : (float)P(i32, 1)[k]; fogp(g, U32(0), v); return 0; }
static void texenv(GL *g, u32 tg, u32 p, const float *v) { Env *e = &g->env[g->act & 7]; g->ffver++; u32 u = (u32)v[0]; if (tg == 0x8500 || tg == 0x8861) return; if (tg != 0x2300 || !(p == 0x2200 || p == 0x2201 || p == 0xD1C || (p >= 0x8571 && p <= 0x8573) || (p >= 0x8580 && p <= 0x8582) || (p >= 0x8588 && p <= 0x858A) || (p >= 0x8590 && p <= 0x8592) || (p >= 0x8598 && p <= 0x859A)) || (p == 0x2200 && !AMONG(u, 0x2100, 0x2101, 0xBE2, 0x1E01, 0x104, 0x8570))) { err(g, 0x500); return; } if (p == 0x2200) e->mode = u; else if (p == 0x2201) memcpy(e->color, v, 16); else if (p == 0x8571) e->crgb = u; else if (p == 0x8572) e->ca = u; else if (p == 0x8573) e->rgbs = v[0]; else if (p == 0xD1C) e->as = v[0]; else if (p >= 0x8580 && p <= 0x8582) e->csrc[p - 0x8580] = u; else if (p >= 0x8588 && p <= 0x858A) e->asrc[p - 0x8588] = u; else if (p >= 0x8590 && p <= 0x8592) e->cop[p - 0x8590] = u; else if (p >= 0x8598 && p <= 0x859A) e->aop[p - 0x8598] = u; }
L(glTexEnvi) { float v[4] = { (float)I32(2) }; texenv(g, U32(0), U32(1), v); return 0; } L(glTexEnvf) { float v[4] = { argf(c, 2) }; texenv(g, U32(0), U32(1), v); return 0; } LV(glTexEnvfv, 2, plen(U32(1)) * 4) { texenv(g, U32(0), U32(1), P(float, 2)); return 0; } LV(glTexEnviv, 2, plen(U32(1)) * 4) { float v[4]; for (int k = 0; k < plen(U32(1)); k++) v[k] = U32(1) == 0x2201 ? NI(P(i32, 2)[k]) : (float)P(i32, 2)[k]; texenv(g, U32(0), U32(1), v); return 0; }
static void texgen(GL *g, u32 co, u32 p, const float *v) { co -= 0x2000; if (co > 3) { err(g, 0x500); return; } if (p < 0x2500 || p > 0x2502 || (p == 0x2500 && !(v[0] == 0x2400 || v[0] == 0x2401 || (v[0] == 0x2402 && co < 2) || ((v[0] == 0x8511 || v[0] == 0x8512) && co < 3)))) { err(g, 0x500); return; } Env *e = &g->env[g->act & 7]; g->ffver++; if (p == 0x2500) e->gmode[co] = (u32)v[0]; else if (p == 0x2501) memcpy(e->obj[co], v, 16); else if (p == 0x2502) { float i[16]; m_inv(i, top(&g->mv)); for (int k = 0; k < 4; k++) e->eye[co][k] = v[0] * i[k * 4] + v[1] * i[k * 4 + 1] + v[2] * i[k * 4 + 2] + v[3] * i[k * 4 + 3]; } } L(glTexGeni) { float v[4] = { (float)I32(2) }; texgen(g, U32(0), U32(1), v); return 0; } L(glTexGenf) { float v[4] = { argf(c, 2) }; texgen(g, U32(0), U32(1), v); return 0; } LV(glTexGenfv, 2, plen(U32(1)) * 4) { texgen(g, U32(0), U32(1), P(float, 2)); return 0; }
LV(glClipPlane, 1, 32) { u32 k = U32(0) - 0x3000; CHK(k < 8, 0x500) float i[16]; m_inv(i, top(&g->mv)); const double *v = P(double, 1); for (int j = 0; j < 4; j++) g->clip[k][j] = v[0] * i[j * 4] + v[1] * i[j * 4 + 1] + v[2] * i[j * 4 + 2] + v[3] * i[j * 4 + 3]; g->ffver++; return 0; }
static void xf_note(GL *g);
typedef struct { u32 en, lights, clips, zfunc, cull, front, pmode, afunc, shade, fogm, mm; float aref, clear[4], cz, cur[NATT][4], vp[4], poff[3], lw, psz, fogc[4], fogd, fogs, foge, bc[4]; int sc[4], act; bool blend[8], zmask; u8 mask[8][4], bl[sizeof(((GL *)0)->bl)], st[sizeof(((GL *)0)->st)]; Mat mat[2]; Light li[8]; Env env[8]; Tex *unit[8][12]; u32 bits; float lamb[4]; u32 cmat_f, cmat_m, lbase; Leg leg; u8 stipple[128]; u32 lop, lsep, draw0, read0; int cs; double zr[2], grid[2][2][2]; bool lview, ltwo, anorm, maps[18]; float acc[4]; } Push;
#define PP(d, s) d->en = s->en; d->lights = s->lights; d->clips = s->clips; d->zfunc = s->zfunc; d->cull = s->cull; d->front = s->front; d->pmode = s->pmode; d->afunc = s->afunc; d->shade = s->shade; d->fogm = s->fogm; d->mm = s->mm; d->aref = s->aref; d->cz = s->cz; d->lw = s->lw; d->psz = s->psz; d->fogd = s->fogd; d->fogs = s->fogs; d->foge = s->foge; d->act = s->act; d->zmask = s->zmask; d->cmat_f = s->cmat_f; d->cmat_m = s->cmat_m; d->lbase = s->lbase; memcpy(d->clear, s->clear, 16); memcpy(d->vp, s->vp, 16); memcpy(d->poff, s->poff, 12); memcpy(d->fogc, s->fogc, 16); memcpy(d->bc, s->bc, 16); memcpy(d->sc, s->sc, 16); memcpy(d->blend, s->blend, 8); memcpy(d->mask, s->mask, 32); memcpy(d->bl, s->bl, sizeof d->bl); memcpy(d->st, s->st, sizeof d->st); memcpy(d->mat, s->mat, sizeof d->mat); memcpy(d->li, s->li, sizeof d->li); memcpy(d->env, s->env, sizeof d->env); memcpy(d->lamb, s->lamb, 16)
static void push_more(GL *g, Push *p) { p->leg = g->leg; memcpy(p->stipple, g->stipple, 128); p->lop = g->lop; p->lsep = g->lsep; p->draw0 = g->fb0.draw[0]; p->read0 = g->fb0.read; p->cs = g->cs; memcpy(p->zr, g->zr, 16); memcpy(p->grid, g->grid, sizeof p->grid); p->lview = g->lview; p->ltwo = g->ltwo; p->anorm = g->anorm; for (int k = 0; k < 18; k++) p->maps[k] = g->maps[k].on; memcpy(p->acc, g->acc_clear, 16); }
static void pop_more(GL *g, const Push *p) { // các nhóm ngoài PP
    u32 b = p->bits; Leg *l = &g->leg; const Leg *o = &p->leg; if (b & 1) { memcpy(l->rwin, o->rwin, 16); memcpy(l->rcol, o->rcol, 16); memcpy(l->rsec, o->rsec, 16); memcpy(l->rtex, o->rtex, sizeof l->rtex); l->rdist = o->rdist; l->rok = o->rok; } if (b & 4) { l->lstip = o->lstip; l->lrep = o->lrep; } if (b & 8) l->pmb = o->pmb; if (b & 0x10) { memcpy(g->stipple, p->stipple, 128); g->stipv++; }
    if (b & 0x20) { memcpy(l->ps, o->ps, 16); memcpy(l->pb, o->pb, 16); l->zs = o->zs; l->zb = o->zb; l->ish = o->ish; l->iof = o->iof; l->mapc = o->mapc; l->maps = o->maps; l->zx = o->zx; l->zy = o->zy; g->fb0.read = p->read0; xf_note(g); } if (b & 0x40) { g->lview = p->lview; g->ltwo = p->ltwo; g->lsep = p->lsep; g->cmat_f = p->cmat_f; } if (b & 0x200) memcpy(g->acc_clear, p->acc, 16); if (b & 0x400) g->cs = p->cs; if (b & 0x800) memcpy(g->zr, p->zr, 16); if (b & 0x4000) { g->lop = p->lop; g->fb0.draw[0] = p->draw0; } if (b & 0x8000) memcpy(l->hint, o->hint, sizeof l->hint);
    if (b & 0x10000) memcpy(g->grid, p->grid, sizeof g->grid); if (b & 0x12000) { for (int k = 0; k < 18; k++) g->maps[k].on = p->maps[k]; g->anorm = p->anorm; }
}
L(glPushAttrib) { cmat_sync(g); if (g->npush == 16) { err(g, 0x503); return 0; } Push *p = malloc(sizeof *p); if (!p) return 0; PP(p, g); push_more(g, p); memcpy(p->cur, g->cur, sizeof p->cur); memcpy(p->unit, g->unit, sizeof p->unit); p->bits = U32(0); g->push[g->npush++].p = p; return 0; }
L(glPopAttrib) { // bit nào không được cất thì giữ trạng thái đang có; chia theo nhóm hay dùng
    if (!g->npush) { err(g, 0x504); return 0; } Push *p = g->push[--g->npush].p, now; Push *n = &now; PP(n, g); u32 b = p->bits; PP(g, p); g->cmat_f = n->cmat_f; pop_more(g, p); memcpy(g->bl, b & 0x4000 ? (void *)p->bl : (void *)n->bl, sizeof g->bl); if (!(b & 0x4000)) { memcpy(g->mask, n->mask, 32); g->afunc = n->afunc; g->aref = n->aref; memcpy(g->clear, n->clear, 16); memcpy(g->bc, n->bc, 16); if (!(b & 0x2000)) memcpy(g->blend, n->blend, 8); } if (!(b & 0x100)) { g->zfunc = n->zfunc; g->zmask = n->zmask; g->cz = n->cz; } if (!(b & 0x400)) memcpy(g->st, n->st, sizeof g->st); if (!(b & 0x800)) { memcpy(g->vp, n->vp, 16); } if (!(b & 0x80000)) memcpy(g->sc, n->sc, 16); if (!(b & 0x1000)) g->mm = n->mm; if (!(b & 0x80)) { g->fogm = n->fogm; g->fogd = n->fogd; g->fogs = n->fogs; g->foge = n->foge; memcpy(g->fogc, n->fogc, 16); } if (!(b & 0x40)) { memcpy(g->mat, n->mat, sizeof g->mat); memcpy(g->li, n->li, sizeof g->li); memcpy(g->lamb, n->lamb, 16); g->shade = n->shade; g->cmat_m = n->cmat_m; if (!(b & 0x2000)) g->lights = n->lights; } if (!(b & 0x40000)) { memcpy(g->env, n->env, sizeof g->env); g->act = n->act; if (b & 0x2000) for (int k = 0; k < 8; k++) { memcpy(g->env[k].on, p->env[k].on, sizeof g->env[k].on); g->env[k].gen = p->env[k].gen; } } else memcpy(g->unit, p->unit, sizeof p->unit); if (!(b & 8)) { g->cull = n->cull; g->front = n->front; g->pmode = n->pmode; memcpy(g->poff, n->poff, 12); } if (b & 1) memcpy(g->cur, p->cur, sizeof g->cur); if (!(b & 4)) g->lw = n->lw; if (!(b & 2)) g->psz = n->psz; if (!(b & 0x20000)) g->lbase = n->lbase;
    if (!(b & 0x2000)) { u32 k = (b & 0x4000 ? E_BLEND | E_ALPHA | E_LOGIC | E_DITHER : 0) | (b & 0x100 ? E_DEPTH : 0) | (b & 0x400 ? E_STENCIL : 0) | (b & 0x80000 ? E_SCISSOR : 0) | (b & 8 ? E_CULL | E_POFF | E_SMOOTHP | E_STIPP : 0) | (b & 4 ? E_SMOOTHL | E_STIPL : 0) | (b & 2 ? E_PSMOOTH : 0) | (b & 0x40 ? E_LIGHT | E_CMAT : 0) | (b & 0x80 ? E_FOG : 0) | (b & 0x1000 ? E_NORM | E_RESC : 0); g->en = (p->en & k) | (n->en & ~k); if (!(b & 0x1000)) g->clips = n->clips; } g->ffver++; free(p); return 0; }
G(glPushClientAttrib) { if (g->ncpush == 16) { err(g, 0x503); return 0; } struct { Vao v; int p[8], u[8]; } *s = malloc(sizeof *s); if (!s) return 0; s->v = *g->vao; memcpy(s->p, g->pack, 32); memcpy(s->u, g->unpack, 32); g->cpush[g->ncpush].mask = U32(0); g->cpush[g->ncpush++].p = s; return 0; } G(glPopClientAttrib) { if (!g->ncpush) { err(g, 0x504); return 0; } struct { Vao v; int p[8], u[8]; } *s = g->cpush[--g->ncpush].p; u32 m = g->cpush[g->ncpush].mask; if (m & 2) memcpy(g->vao->a, s->v.a, sizeof s->v.a); if (m & 1) { memcpy(g->pack, s->p, 32); memcpy(g->unpack, s->u, 32); } free(s); return 0; }

// ======== query, sync, transform feedback ========
G(glGenQueries) { gen(c, &g->qrys); return 0; } G(glIsQuery) { return nm_get(&g->qrys, U32(0)) != NULL; }
static Qry *q_get(GL *g, u32 n, u32 t) { if (!n) return NULL; Qry *q = nm_get(&g->qrys, n); if (!q && (q = calloc(1, sizeof *q))) { q->name = n; q->target = t; nm_set(&g->qrys, n, q); } return q; }
static u64 now_ns(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (u64)t.tv_sec * 1000000000ull + (u64)t.tv_nsec; }
G(glBeginQuery) { u32 t = U32(0); Qry *q = q_get(g, U32(1), t); if (!q || q->active) { err(g, 0x502); return 0; } q->target = t; if (q->q) gquery_free(q->q); q->q = NULL; q->done = false; q->active = true; q->val = now_ns(); int k = t == 0x8914 ? Q_OCCLUSION : t == 0x8C2F || t == 0x8D6A ? Q_OCCLUSION_BOOL : t == 0x8C87 || t == 0x8C88 ? Q_SO : -1; if (k >= 0 && (q->q = gquery_new(g->d, k))) gfx_query_begin(g->g, q->q); return 0; }
G(glEndQuery) { u32 t = U32(0); for (int k = 1; k < g->qrys.n; k++) { Qry *q = g->qrys.p[k]; if (!q || !q->active || q->target != t) continue; q->active = false; if (q->q) gfx_query_end(g->g, q->q); else { q->val = now_ns() - q->val; q->done = true; } return 0; } err(g, 0x502); return 0; }
G(glQueryCounter) { Qry *q = q_get(g, U32(0), 0x8E28); if (!q) return 0; if (q->q) gquery_free(q->q); q->done = false; q->q = gquery_new(g->d, Q_TIMESTAMP); if (q->q) gfx_query_end(g->g, q->q); return 0; }
static u64 q_res(GL *g, u32 n, u32 p) { Qry *q = nm_get(&g->qrys, n); if (!q || q->active) { err(g, 0x502); return 0; } u64 r[16] = { 0 }; if (!q->done && q->q) { while (!gfx_query_get(g->g, q->q, true, r)) { if (p == 0x8867) return 0; gfx_finish(g->g); if (gfx_query_get(g->g, q->q, true, r)) break; sched_yield(); } q->val = q->target == 0x8C87 ? r[1] : q->target == 0x8C2F || q->target == 0x8D6A ? r[0] != 0 : r[0]; q->done = true; } return p == 0x8867 ? 1 : q->val; }
G(glGetQueryObjectiv) { *P(i32, 2) = (i32)MIN(q_res(g, U32(0), U32(1)), 0x7fffffffull); return 0; } G(glGetQueryObjectuiv) { *P(u32, 2) = (u32)MIN(q_res(g, U32(0), U32(1)), 0xffffffffull); return 0; } G(glGetQueryObjecti64v) { *P(u64, 2) = q_res(g, U32(0), U32(1)); return 0; } G(glGetQueryObjectui64v) { *P(u64, 2) = q_res(g, U32(0), U32(1)); return 0; } G(glGetQueryiv) { *P(i32, 2) = U32(1) == 0x8864 ? 64 : 0; return 0; }
G(glDeleteQueries) { const u32 *n = P(u32, 1); for (int k = 0; k < I32(0); k++) { Qry *q = nm_get(&g->qrys, n[k]); if (!q) continue; if (q->q) gquery_free(q->q); nm_set(&g->qrys, n[k], NULL); free(q); } return 0; } G(glBeginConditionalRender) { return 0; } G(glEndConditionalRender) { return 0; }
typedef struct { u32 magic; GQuery *q; bool done; } Sync;
G(glFenceSync) { Sync *s = calloc(1, sizeof *s); if (!s) return 0; s->magic = 0x53594e43; s->q = gquery_new(g->d, Q_EVENT); if (s->q) gfx_query_end(g->g, s->q); return (u64)s; } G(glIsSync) { Sync *s = P(Sync, 0); return s && s->magic == 0x53594e43; }
static bool sync_ok(GL *g, Sync *s, bool fl) { u64 r[16]; if (!s->done) s->done = !s->q || gfx_query_get(g->g, s->q, fl, r); return s->done; }
G(glClientWaitSync) { Sync *s = P(Sync, 0); u64 t = arg(c, 2), a = now_ns(); if (!s || s->magic != 0x53594e43) { err(g, 0x501); return 0x911D; } if (sync_ok(g, s, U32(1) & 1)) return 0x911A; if (!t) return 0x911B; gfx_flush(g->g); while (!sync_ok(g, s, true)) { if (now_ns() - a > t) return 0x911B; struct timespec z = { 0, 50000 }; nanosleep(&z, NULL); } return 0x911C; } G(glWaitSync) { return 0; } G(glDeleteSync) { Sync *s = P(Sync, 0); if (s && s->magic == 0x53594e43) { if (s->q) gquery_free(s->q); s->magic = 0; free(s); } return 0; } G(glGetSynciv) { Sync *s = P(Sync, 0); i32 *o = P(i32, 4); u32 p = U32(1); if (P(i32, 3)) *P(i32, 3) = 1; *o = p == 0x9112 ? 0x9116 : p == 0x9113 ? 0x9117 : p == 0x9114 ? sync_ok(g, s, false) ? 0x9119 : 0x9118 : 0; return 0; }
G(glBeginTransformFeedback) { if (g->xon) { err(g, 0x502); return 0; } g->xon = true; g->xpause = false; g->xprim = U32(0); g->xfresh = true; return 0; } G(glEndTransformFeedback) { if (!g->xon) err(g, 0x502); g->xon = false; return 0; } G(glPauseTransformFeedback) { g->xpause = true; return 0; } G(glResumeTransformFeedback) { g->xpause = false; return 0; } G(glGenTransformFeedbacks) { for (int k = 0; k < I32(0); k++) P(u32, 1)[k] = (u32)k + 1; return 0; } G(glBindTransformFeedback) { return 0; } G(glDeleteTransformFeedbacks) { return 0; }

// ======== hỏi trạng thái ========
static const char *const exts[] = { "GL_ARB_multitexture", "GL_ARB_vertex_buffer_object", "GL_ARB_vertex_program_no", "GL_EXT_texture_compression_s3tc", "GL_ARB_texture_compression", "GL_ARB_framebuffer_object", "GL_EXT_framebuffer_object", "GL_EXT_framebuffer_blit", "GL_ARB_vertex_array_object", "GL_ARB_texture_non_power_of_two", "GL_EXT_texture_filter_anisotropic", "GL_ARB_shader_objects_no", "GL_ARB_shading_language_100", "GL_ARB_vertex_shader", "GL_ARB_fragment_shader", "GL_ARB_texture_float", "GL_ARB_half_float_pixel", "GL_ARB_half_float_vertex", "GL_ARB_depth_texture", "GL_ARB_shadow", "GL_ARB_occlusion_query", "GL_ARB_occlusion_query2", "GL_ARB_draw_buffers", "GL_ARB_texture_rg", "GL_ARB_map_buffer_range", "GL_ARB_copy_buffer", "GL_ARB_uniform_buffer_object", "GL_ARB_draw_elements_base_vertex", "GL_ARB_draw_instanced", "GL_ARB_instanced_arrays", "GL_ARB_sampler_objects", "GL_ARB_sync", "GL_ARB_texture_storage", "GL_ARB_texture_swizzle", "GL_ARB_texture_cube_map", "GL_ARB_texture_env_combine", "GL_ARB_texture_env_add", "GL_EXT_texture_env_combine", "GL_ARB_texture_rectangle", "GL_ARB_pixel_buffer_object", "GL_ARB_framebuffer_sRGB", "GL_EXT_texture_sRGB", "GL_ARB_explicit_attrib_location", "GL_ARB_seamless_cube_map", "GL_ARB_timer_query", "GL_ARB_texture_compression_rgtc", "GL_ARB_texture_compression_bptc", "GL_EXT_blend_func_separate", "GL_EXT_blend_minmax", "GL_EXT_blend_subtract", "GL_EXT_bgra", "GL_EXT_packed_pixels", "GL_EXT_texture_lod_bias", "GL_SGIS_generate_mipmap", "GL_SGIS_texture_edge_clamp", "GL_EXT_texture_edge_clamp", "GL_EXT_stencil_wrap", "GL_ARB_vertex_type_2_10_10_10_rev", "GL_ARB_multi_draw_indirect", "GL_ARB_draw_indirect", "GL_ARB_base_instance" };
enum { NEXT = sizeof exts / sizeof *exts }; static bool ext_ok(GL *g, int k) { return !strstr(exts[k], "_no") && (g->d->bc || !strstr(exts[k], "_bptc")); }
static bool win_double(GL *g);
static char ver_s[64], glsl_s[64], ren_s[320], *ext_s; static pthread_once_t ext_once = PTHREAD_ONCE_INIT; static void ext_build(void) { size_t n = 1; for (int k = 0; k < NEXT; k++) n += strlen(exts[k]) + 1; ext_s = calloc(1, n); for (int k = 0; ext_s && k < NEXT; k++) if (!strstr(exts[k], "_no")) { strcat(ext_s, exts[k]); strcat(ext_s, " "); } }
G(glGetString) { switch (U32(0)) { case 0x1F00: return (u64)"Vigil"; case 0x1F01: snprintf(ren_s, sizeof ren_s, "Vigil OpenGL (%s)", g->d->name[0] ? g->d->name : g->d->props.deviceName); return (u64)ren_s; case 0x1F02: snprintf(ver_s, sizeof ver_s, g->profile == 1 ? "%d.%d.0 Core Profile Vigil 5.0" : "%d.%d.0 Compatibility Profile Vigil 5.0", 3, 3); return (u64)ver_s; case 0x8B8C: snprintf(glsl_s, sizeof glsl_s, "3.30 Vigil"); return (u64)glsl_s; case 0x1F03: if (g->profile == 1) { err(g, 0x500); return 0; } pthread_once(&ext_once, ext_build); return (u64)ext_s; default: err(g, 0x500); return 0; } }
G(glGetStringi) { u32 i = U32(1); if (U32(0) != 0x1F03) { err(g, 0x500); return 0; } for (int k = 0; k < NEXT; k++) if (ext_ok(g, k) && !i--) return (u64)exts[k]; err(g, 0x501); return 0; }
static int getv_old(GL *g, u32 p, double *o); // nt_legacy_gl.h: các tên của OpenGL 1.1
static int getv(GL *g, u32 p, double *o) {
    { int n = getv_old(g, p, o); if (n) return n; }
    if (p==0xb80) { for (int i=0;i<4;i++) o[i]=g->acc_clear[i]; return 4; }
    if (p>=0xd58 && p<=0xd5b) { *o=16; return 1; } // trả số phần tử, 0 nếu lạ; âm: số thực chuẩn hóa (màu)
    const VkPhysicalDeviceLimits *l = &g->d->props.limits;
#define R1(v) do { o[0] = (double)(v); return 1; } while (0)
#define RV(a, n) do { for (int k = 0; k < n; k++) o[k] = (double)(a)[k]; return n; } while (0)
    if (cap_bit(p) || (p >= 0x4000 && p < 0x4008) || (p >= 0x3000 && p < 0x3008) || p == 0xDE0 || p == 0xDE1 || p == 0x806F || p == 0x8513) R1(cap_get(g, p));
    switch (p) {
    case 0x821B: case 0x821C: R1(3); case 0x821D: { int n = 0; for (int k = 0; k < NEXT; k++) n += ext_ok(g, k); R1(n); } case 0x9126: R1(g->profile == 1 ? 1 : 2); case 0x821E: R1(0); case 0xD33: R1(MIN(l->maxImageDimension2D, 16384u)); case 0x8073: R1(MIN(l->maxImageDimension3D, 2048u)); case 0x851C: R1(MIN(l->maxImageDimensionCube, 16384u)); case 0x88FF: R1(MIN(l->maxImageArrayLayers, 2048u)); case 0x84F8: R1(16384); case 0x84E8: R1(16384); case 0xD3A: o[0] = o[1] = 16384; return 2; case 0x8869: R1(16); case 0x8872: case 0x8B4C: case 0x8C29: R1(16); case 0x8B4D: R1(48); case 0x84E2: R1(8); case 0x8871: R1(8); case 0x8B4A: case 0x8B49: case 0x8DDF: R1(4096); case 0x8DFB: case 0x8DFD: R1(1024); case 0x8B4B: case 0x9122: case 0x9125: R1(64); case 0x8DFC: R1(16); case 0x8824: R1(8); case 0x8CDF: R1(8); case 0x8D57: R1(4); case 0x80E9: case 0x80E8: R1(1048576); case 0x84FF: R1(g->d->f.samplerAnisotropy ? l->maxSamplerAnisotropy : 1); case 0x84FD: R1(15); case 0x8A2F: R1(42); case 0x8A30: R1(65536); case 0x8A2B: case 0x8A2D: case 0x8A2C: R1(14); case 0x8A2E: R1(42); case 0x8A34: R1(MAX(l->minUniformBufferOffsetAlignment, 16)); case 0x8C2B: R1(MIN(l->maxTexelBufferElements, 134217728u)); case 0x8904: R1(-8); case 0x8905: R1(7); case 0x9111: R1(1e18); case 0xD31: case 0xD32: case 0xD39: R1(p == 0xD39 ? 4 : 8); case 0xD36: case 0xD38: R1(32); case 0xD35: case 0xD3B: R1(16); case 0xB31: R1(64); case 0x8C8A: case 0x8C80: R1(64); case 0x8C8B: R1(4); case 0x8DE0: R1(256); case 0x8DE1: R1(1024); case 0x82E8: R1(256); case 0x8E59: case 0x910E: case 0x910F: case 0x9110: R1(p == 0x8E59 ? 1 : 4);
    case 0xB12: case 0xB22: o[0] = l->pointSizeRange[0]; o[1] = l->pointSizeRange[1]; return 2; case 0x846D: case 0x846E: o[0] = 1; o[1] = p == 0x846D ? 64 : 1; return 2; case 0xD50: R1(4); case 0xBA2: RV(g->vp, 4); case 0xC10: RV(g->sc, 4); case 0xB70: RV(g->zr, 2); case 0xC22: RV(g->clear, -(-4)); case 0xB73: R1(g->cz); case 0xB91: R1(g->cs); case 0xC23: for (int k = 0; k < 4; k++) o[k] = g->mask[0][k]; return 4; case 0xB72: R1(g->zmask); case 0xB74: R1(g->zfunc); case 0xB45: R1(g->cull); case 0xB46: R1(g->front); case 0xB40: o[0] = o[1] = g->pmode; return 2; case 0xB21: R1(g->lw); case 0xB11: R1(g->psz); case 0x8038: R1(g->poff[0]); case 0x2A00: R1(g->poff[1]); case 0xBE1: case 0x80C9: R1(g->bl[0].s); case 0xBE0: case 0x80C8: R1(g->bl[0].d); case 0x80CB: R1(g->bl[0].sa); case 0x80CA: R1(g->bl[0].da); case 0x8009: R1(g->bl[0].op); case 0x883D: R1(g->bl[0].opa); case 0x8005: RV(g->bc, 4);
    case 0xB92: R1(g->st[0].func); case 0xB97: R1(g->st[0].ref); case 0xB93: R1(g->st[0].rm); case 0xB98: R1(g->st[0].wm); case 0xB94: R1(g->st[0].sf); case 0xB95: R1(g->st[0].zf); case 0xB96: R1(g->st[0].zp); case 0x8800: R1(g->st[1].func); case 0x8801: R1(g->st[1].sf); case 0x8802: R1(g->st[1].zf); case 0x8803: R1(g->st[1].zp); case 0x8CA3: R1(g->st[1].ref); case 0x8CA4: R1(g->st[1].rm); case 0x8CA5: R1(g->st[1].wm); case 0xBC1: R1(g->afunc); case 0xBC2: R1(g->aref); case 0xB54: R1(g->shade); case 0xCF5: R1(g->unpack[0]); case 0xCF2: R1(g->unpack[1]); case 0xCF3: R1(g->unpack[2]); case 0xCF4: R1(g->unpack[3]); case 0xD05: R1(g->pack[0]); case 0xD02: R1(g->pack[1]); case 0xD03: R1(g->pack[2]); case 0xD04: R1(g->pack[3]);
    case 0x84E0: R1(0x84C0 + g->act); case 0x84E1: R1(0x84C0 + g->cact); case 0x8069: case 0x8068: case 0x806A: case 0x8514: case 0x8C1D: case 0x8C1C: case 0x84F6: { static const u16 t[][2] = { { 0x8068, 0 }, { 0x8069, 1 }, { 0x806A, 2 }, { 0x8514, 3 }, { 0x8C1C, 4 }, { 0x8C1D, 5 }, { 0x84F6, 6 } }; for (int k = 0; k < 7; k++) if (t[k][0] == p) { Tex *x = g->unit[g->act][t[k][1]]; R1(x ? x->name : 0); } return 0; } case 0x8894: R1(g->bind[0] ? g->bind[0]->name : 0); case 0x8895: R1(g->vao->ibo ? g->vao->ibo->name : 0); case 0x8A28: R1(g->bind[2] ? g->bind[2]->name : 0); case 0x88ED: R1(g->bind[3] ? g->bind[3]->name : 0); case 0x88EF: R1(g->bind[4] ? g->bind[4]->name : 0); case 0x85B5: R1(g->vao->name); case 0x8CA6: R1(g->dfb ? g->dfb->name : 0); case 0x8CAA: R1(g->rfb ? g->rfb->name : 0); case 0x8CA7: R1(g->rb ? g->rb->name : 0); case 0x8B8D: R1(g->prog ? g->prog->name : 0); case 0x8919: R1(g->smp[g->act] ? g->smp[g->act]->name : 0); case 0xC01: R1(g->dfb ? g->dfb->draw[0] : g->fb0.draw[0]); case 0xC02: R1(g->rfb ? g->rfb->read : g->fb0.read);
    case 0xBA0: R1(g->mm); case 0xBA6: RV(top(&g->mv), 16); case 0xBA7: RV(top(&g->pj), 16); case 0xBA8: RV(top(&g->tx[g->act & 7]), 16); case 0xBA3: R1(g->mv.n + 1); case 0xBA4: R1(g->pj.n + 1); case 0xBA5: R1(g->tx[g->act & 7].n + 1); case 0xB00: RV(g->cur[A_COLOR], 4); case 0xB02: RV(g->cur[A_NORMAL], 3); case 0xB03: RV(g->cur[A_TEX + (g->act & 7)], 4); case 0xB53: RV(g->lamb, 4); case 0xB65: R1(g->fogm); case 0xB62: R1(g->fogd); case 0xB63: R1(g->fogs); case 0xB64: R1(g->foge); case 0xB66: RV(g->fogc, 4); case 0xB32: R1(g->lbase); case 0xB33: R1(g->list);
    case 0xD52: case 0xD53: case 0xD54: case 0xD55: R1(8); case 0xD56: R1(24); case 0xD57: R1(8); case 0xD58: case 0xD59: case 0xD5A: case 0xD5B: R1(0); case 0xC32: R1(win_double(g)); case 0xC33: case 0xC30: R1(0); case 0xC31: R1(1); case 0x80A8: R1(g->samples > 1); case 0x80A9: R1(g->samples > 1 ? g->samples : 0); case 0x8B9A: R1(0x1401); case 0x8B9B: R1(0x1908); case 0x86A2: R1(4); case 0x86A3: o[0] = 0x83F0; o[1] = 0x83F1; o[2] = 0x83F2; o[3] = 0x83F3; return 4; case 0x8DFA: R1(1); case 0x8DFE: case 0x8DF8: case 0x8DF9: R1(0); case 0x8E4F: R1(g->prov ? g->prov : 0x8E4E); case 0x8F9E: R1(g->restart); case 0x8E28: R1(now_ns()); case 0x8C85: case 0x8C8F: R1(g->bind[5] ? g->bind[5]->name : 0); default: log_api("glGet %#x: lạ", p); err(g, 0x500); return 0; }
}
static bool is_col(u32 p) { return p == 0xC22 || p == 0x8005 || p == 0xB00 || p == 0xB66 || p == 0xB53 || p == 0xB73 || p == 0xB70 || p == 0xBC2 || p == 0xB02 || p == 0xB80 || p == 0xB04; }
G(glGetIntegerv) { double v[16]; int n = getv(g, U32(0), v); for (int k = 0; k < n; k++) P(i32, 1)[k] = is_col(U32(0)) ? (i32)fmin(fmax(v[k] * COL_INT, -2147483648.0), 2147483647.0) : v[k] >= 2147483647.0 ? 0x7fffffff : (i32)floor(v[k] + 0.5); return 0; } G(glGetFloatv) { double v[16]; int n = getv(g, U32(0), v); for (int k = 0; k < n; k++) P(float, 1)[k] = (float)v[k]; return 0; } G(glGetDoublev) { double v[16]; int n = getv(g, U32(0), v); for (int k = 0; k < n; k++) P(double, 1)[k] = v[k]; return 0; } G(glGetBooleanv) { double v[16]; int n = getv(g, U32(0), v); for (int k = 0; k < n; k++) P(u8, 1)[k] = v[k] != 0; return 0; } G(glGetInteger64v) { double v[16]; int n = getv(g, U32(0), v); for (int k = 0; k < n; k++) P(i64, 1)[k] = (i64)v[k]; return 0; }
G(glGetIntegeri_v) { u32 p = U32(0), i = U32(1); i32 *o = P(i32, 2); if (p == 0x8A28 && i < 84) *o = g->ub[i].b ? (i32)g->ub[i].b->name : 0; else if (p == 0x8C8F && i < 4) *o = g->xb[i].b ? (i32)g->xb[i].b->name : 0; else { double v[16]; if (getv(g, p, v)) *o = (i32)v[0]; } return 0; }
G(glGetLightfv) { u32 i = U32(0) - 0x4000, p = U32(1); CHK(i < 8 && p >= 0x1200 && p <= 0x1209, 0x500) const Light *l = &g->li[i]; float *o = P(float, 2); if (p == 0x1200) memcpy(o, l->amb, 16); else if (p == 0x1201) memcpy(o, l->dif, 16); else if (p == 0x1202) memcpy(o, l->spec, 16); else if (p == 0x1203) memcpy(o, l->pos, 16); else if (p == 0x1204) memcpy(o, l->dir, 12); else if (p == 0x1205) *o = l->exp; else if (p == 0x1206) *o = l->cut; else *o = l->att[p - 0x1207]; return 0; } G(glGetMaterialfv) { CHK((U32(0) == 0x404 || U32(0) == 0x405) && (U32(1) == 0x1600 || U32(1) == 0x1601 || (U32(1) >= 0x1200 && U32(1) <= 0x1202)), 0x500) cmat_sync(g); const Mat *m = &g->mat[U32(0) == 0x405]; u32 p = U32(1); float *o = P(float, 2); if (p == 0x1200) memcpy(o, m->amb, 16); else if (p == 0x1201) memcpy(o, m->dif, 16); else if (p == 0x1202) memcpy(o, m->spec, 16); else if (p == 0x1600) memcpy(o, m->emi, 16); else *o = m->shin; return 0; }
#include "nt_legacy_gl.h"
#include "gl_soft.h"

// ======== WGL ========
#include "gl_wgl.h"
static u64 wgl_none(Cpu *c) { (void)c; return 0; }
// Bảng xuất: hàm 1.1 ở "opengl32"; phần còn lại ở "vigl", chỉ wglGetProcAddress thấy.
#define O(n) { "opengl32", #n, n, NULL },
#define X(n) { "vigl", #n, n, NULL },
#define W(n, f) { "opengl32", n, f, NULL },
// GLU nhân ma trận hiện hành, cùng thứ tự cột và cơ chế display list với OpenGL.
L(gluPerspective) {
    double angle = argd(c, 0) * (3.14159265358979323846 / 360.0);
    double aspect = argd(c, 1), near_z = argd(c, 2), far_z = argd(c, 3);
    if (!aspect || near_z == far_z || !sin(angle)) return 0;
    double cot = cos(angle) / sin(angle);
    float m[16] = { 0 };
    m[0] = (float)(cot / aspect);
    m[5] = (float)cot;
    m[10] = (float)((far_z + near_z) / (near_z - far_z));
    m[11] = -1;
    m[14] = (float)(2 * near_z * far_z / (near_z - far_z));
    mulm(g, m);
    return 0;
}
L(gluOrtho2D) {
    double l = argd(c, 0), r = argd(c, 1), b = argd(c, 2), t = argd(c, 3);
    if (l == r || b == t) { err(g, 0x501); return 0; }
    float m[16]; m_id(m);
    m[0] = (float)(2 / (r - l)); m[5] = (float)(2 / (t - b)); m[10] = -1;
    m[12] = (float)(-(r + l) / (r - l)); m[13] = (float)(-(t + b) / (t - b));
    mulm(g, m);
    return 0;
}
// Không cần ngữ cảnh WGL. Đọc dữ liệu của chương trình trước khi ghi ba kết quả.
static void glu_vec(double *out, const double *m, const double *v) {
    for (int i = 0; i < 4; i++)
        out[i] = m[i]*v[0] + m[i+4]*v[1] + m[i+8]*v[2] + m[i+12]*v[3];
}
static u64 glu_coords(Cpu *c, bool inverse) {
    const double *model = P(double, 3), *proj = P(double, 4);
    const i32 *vp = P(i32, 5);
    double *x = P(double, 6), *y = P(double, 7), *z = P(double, 8);
    if (!model || !proj || !vp || !x || !y || !z) return 0;
    double v[4] = { argd(c, 0), argd(c, 1), argd(c, 2), 1 }, out[4];
    if (inverse) {
        double a[4][8], col[4];
        for (int j = 0; j < 4; j++) {
            glu_vec(col, proj, model + 4*j);
            for (int i = 0; i < 4; i++) a[i][j] = col[i];
        }
        if (!m_inverse_rows(a)) return 0;
        v[0] = 2 * ((v[0] - vp[0]) / vp[2]) - 1;
        v[1] = 2 * ((v[1] - vp[1]) / vp[3]) - 1;
        v[2] = 2 * v[2] - 1;
        for (int i = 0; i < 4; i++)
            out[i] = a[i][4]*v[0] + a[i][5]*v[1] + a[i][6]*v[2] + a[i][7];
    } else {
        double eye[4];
        glu_vec(eye, model, v);
        glu_vec(out, proj, eye);
    }
    if (out[3] == 0) return 0;
    for (int i = 0; i < 3; i++) out[i] /= out[3];
    if (!inverse) {
        out[0] = vp[0] + vp[2] * ((out[0] + 1) * 0.5);
        out[1] = vp[1] + vp[3] * ((out[1] + 1) * 0.5);
        out[2] = (out[2] + 1) * 0.5;
    }
    *x = out[0]; *y = out[1]; *z = out[2];
    return 1;
}
static u64 gluProject(Cpu *c) { return glu_coords(c, false); }
static u64 gluUnProject(Cpu *c) { return glu_coords(c, true); }
static u64 gluGetString(Cpu *c) {
    switch (U32(0)) {
    case 100800: return (u64)"1.2.2.0 Vigil";
    case 100801: return (u64)"";
    default: return 0;
    }
}

static void glu_cross(double *out, const double *a, const double *b) {
    out[0] = a[1]*b[2] - a[2]*b[1];
    out[1] = a[2]*b[0] - a[0]*b[2];
    out[2] = a[0]*b[1] - a[1]*b[0];
}
static void glu_normalize(double *v) {
    double length = hypot(hypot(v[0], v[1]), v[2]);
    if (length != 0) for (int i = 0; i < 3; i++) v[i] /= length;
}
L(gluLookAt) {
    if (g->in) { err(g, 0x502); return 0; }
    double eye[3], back[3], up[3], right[3];
    for (int i = 0; i < 3; i++) {
        eye[i] = argd(c, i);
        back[i] = eye[i] - argd(c, i+3);
        up[i] = argd(c, i+6);
    }
    glu_normalize(back);
    glu_cross(right, up, back);
    glu_normalize(right);
    glu_cross(up, back, right);
    float m[16]; m_id(m);
    for (int i = 0; i < 3; i++) {
        m[4*i] = (float)right[i];
        m[4*i+1] = (float)up[i];
        m[4*i+2] = (float)back[i];
    }
    mulm(g, m);
    transl(g, (float)-eye[0], (float)-eye[1], (float)-eye[2]);
    return 0;
}
// LV sao chép viewport khi biên dịch display list, kể cả khi chương trình đổi mảng sau đó.
LV(gluPickMatrix, 4, 4 * sizeof(i32)) {
    const i32 *vp = P(i32, 4);
    double x = argd(c, 0), y = argd(c, 1), w = argd(c, 2), h = argd(c, 3);
    if (!vp || w <= 0 || h <= 0) return 0;
    if (g->in) { err(g, 0x502); return 0; }
    transl(g, (float)((vp[2] - 2*(x - vp[0])) / w), (float)((vp[3] - 2*(y - vp[1])) / h), 0);
    scale(g, (float)(vp[2] / w), (float)(vp[3] / h), 1);
    return 0;
}
static u64 gluErrorString(Cpu *c) {
    static const char *const errors[] = { "invalid enumerant", "invalid value", "invalid operation",
        "stack overflow", "stack underflow", "out of memory" };
    u32 code = U32(0);
    if (!code) return (u64)"no error";
    if (code >= 0x500 && code <= 0x505) return (u64)errors[code - 0x500];
    if (code == 100900) return (u64)errors[0];
    if (code == 100901) return (u64)errors[1];
    if (code == 100902) return (u64)errors[5];
    return 0;
}
const Api api_gl[] = {
    { "glu32", "gluGetString", gluGetString, NULL },
    { "glu32", "gluLookAt", gluLookAt, NULL },
    { "glu32", "gluPickMatrix", gluPickMatrix, NULL },
    { "glu32", "gluProject", gluProject, NULL },
    { "glu32", "gluUnProject", gluUnProject, NULL },
    { "glu32", "gluPerspective", gluPerspective, NULL },
    { "glu32", "gluOrtho2D", gluOrtho2D, NULL },
    { "glu32", "gluErrorString", gluErrorString, NULL },
    X(glGenBuffers) X(glDeleteBuffers) X(glIsBuffer) X(glBindBuffer) X(glBindBufferBase) X(glBindBufferRange) X(glBufferData) X(glBufferSubData) X(glGetBufferSubData) X(glCopyBufferSubData)
    X(glMapBuffer) X(glMapBufferRange) X(glFlushMappedBufferRange) X(glUnmapBuffer) X(glGetBufferParameteriv) X(glGetBufferPointerv) O(glTexImage1D) O(glTexImage2D) X(glTexImage3D) O(glTexSubImage1D)
    O(glTexSubImage2D) X(glTexSubImage3D) X(glTexStorage1D) X(glTexStorage2D) X(glTexStorage3D) X(glTexImage2DMultisample) X(glTexImage3DMultisample) X(glCompressedTexImage2D)
    X(glCompressedTexImage3D) X(glCompressedTexSubImage2D) X(glCompressedTexSubImage3D) O(glGenTextures) O(glDeleteTextures) O(glIsTexture) O(glBindTexture) X(glActiveTexture) X(glGenerateMipmap)
    X(glTexBuffer) O(glTexParameteri) O(glTexParameterf) O(glTexParameteriv) O(glTexParameterfv) O(glGetTexParameteriv) O(glGetTexParameterfv) O(glGetTexLevelParameteriv) O(glGetTexLevelParameterfv)
    X(glGenSamplers) X(glBindSampler) X(glDeleteSamplers) X(glSamplerParameteri) X(glSamplerParameterf) X(glSamplerParameterfv) X(glSamplerParameteriv) X(glGenFramebuffers) X(glBindFramebuffer)
    X(glDeleteFramebuffers) X(glIsFramebuffer) X(glFramebufferTexture2D) X(glFramebufferTexture1D) X(glFramebufferTexture) X(glFramebufferTextureLayer) X(glFramebufferTexture3D) X(glGenRenderbuffers)
    X(glBindRenderbuffer) X(glDeleteRenderbuffers) X(glRenderbufferStorage) X(glRenderbufferStorageMultisample) X(glFramebufferRenderbuffer) X(glGetRenderbufferParameteriv) X(glCheckFramebufferStatus)
    X(glGetFramebufferAttachmentParameteriv) O(glDrawBuffer) X(glDrawBuffers) O(glReadBuffer) O(glClear) X(glClearBufferfv) X(glClearBufferiv) X(glClearBufferuiv) X(glClearBufferfi) O(glClearColor)
    O(glClearAccum) O(glAccum) O(glCopyPixels) O(glCopyTexImage1D) O(glCopyTexSubImage1D) O(glEdgeFlag) O(glEdgeFlagv) O(glEdgeFlagPointer) O(glIndexPointer) O(glGetPointerv) O(glGetClipPlane) O(glGetPolygonStipple) O(glGetTexEnvfv) O(glGetTexGendv) O(glGetTexGenfv) O(glGetTexGeniv) O(glGetLightiv) O(glGetMaterialiv) O(glMap1f) O(glMap1d) O(glMap2f) O(glMap2d) O(glGetMapdv) O(glGetMapfv) O(glGetMapiv) O(glMapGrid1d) O(glMapGrid1f) O(glMapGrid2d) O(glMapGrid2f) O(glEvalCoord1f) O(glEvalCoord1d) O(glEvalCoord2f) O(glEvalCoord2d) O(glEvalCoord1fv) O(glEvalCoord1dv) O(glEvalCoord2fv) O(glEvalCoord2dv) O(glEvalPoint1) O(glEvalPoint2) O(glEvalMesh1) O(glEvalMesh2)
    O(glClearDepth) X(glClearDepthf) O(glClearStencil) O(glReadPixels) O(glGetTexImage) O(glCopyTexImage2D) O(glCopyTexSubImage2D) X(glCopyTexSubImage3D) X(glBlitFramebuffer) X(glCreateShader)
    X(glShaderSource) X(glCompileShader) X(glGetShaderiv) X(glGetShaderInfoLog) X(glGetShaderSource) X(glDeleteShader) X(glIsShader) X(glIsProgram) X(glCreateProgram) X(glAttachShader)
    X(glDetachShader) X(glBindAttribLocation) X(glBindFragDataLocation) X(glTransformFeedbackVaryings) X(glLinkProgram) X(glUseProgram) X(glDeleteProgram) X(glValidateProgram) X(glGetProgramiv)
    X(glGetProgramInfoLog) X(glGetAttachedShaders) X(glGetAttribLocation) X(glGetFragDataLocation) X(glGetUniformLocation) X(glGetActiveUniform) X(glGetActiveAttrib) X(glGetUniformBlockIndex)
    X(glUniformBlockBinding) X(glGetActiveUniformBlockiv) X(glGetActiveUniformBlockName) X(glGetUniformfv) X(glGetUniformiv) O(glDrawArrays) O(glDrawElements) X(glDrawRangeElements)
    X(glDrawArraysInstanced) X(glDrawArraysInstancedBaseInstance) X(glDrawElementsInstanced) X(glDrawElementsBaseVertex) X(glDrawRangeElementsBaseVertex) X(glDrawElementsInstancedBaseVertex)
    X(glDrawElementsInstancedBaseVertexBaseInstance) X(glMultiDrawArrays) X(glMultiDrawElements) X(glMultiDrawElementsBaseVertex) X(glDrawArraysIndirect) X(glDrawElementsIndirect)
    X(glMultiDrawArraysIndirect) X(glMultiDrawElementsIndirect) X(glVertexAttribPointer) X(glVertexAttribIPointer) X(glEnableVertexAttribArray) X(glDisableVertexAttribArray) X(glVertexAttribDivisor)
    O(glVertexPointer) O(glNormalPointer) O(glColorPointer) X(glSecondaryColorPointer) X(glFogCoordPointer) O(glTexCoordPointer) X(glClientActiveTexture) O(glEnableClientState) O(glDisableClientState)
    O(glInterleavedArrays) X(glGenVertexArrays) X(glIsVertexArray) X(glBindVertexArray) X(glDeleteVertexArrays) X(glGetVertexAttribiv) X(glGetVertexAttribPointerv) O(glBegin) O(glEnd) O(glTexCoord1f)
    O(glTexCoord1d) X(glMultiTexCoord1f) X(glMultiTexCoord2f) X(glMultiTexCoord3f) X(glMultiTexCoord4f) X(glMultiTexCoord2fv) X(glMultiTexCoord3fv) X(glMultiTexCoord4fv) X(glSecondaryColor3f)
    X(glSecondaryColor3fv) X(glSecondaryColor3ub) X(glFogCoordf) X(glVertexAttrib1f) X(glVertexAttrib2f) X(glVertexAttrib3f) X(glVertexAttrib4f) X(glVertexAttrib1fv) X(glVertexAttrib2fv)
    X(glVertexAttrib3fv) X(glVertexAttrib4fv) X(glVertexAttrib4Nub) X(glVertexAttribI4i) X(glVertexAttribI4ui) O(glArrayElement) O(glGenLists) O(glNewList) O(glEndList) O(glCallList)
    O(glCallLists) O(glListBase) O(glIsList) O(glDeleteLists) O(glEnable) O(glDisable) O(glIsEnabled) X(glEnablei) X(glDisablei) X(glIsEnabledi) O(glBlendFunc) X(glBlendFuncSeparate)
    X(glBlendEquation) X(glBlendEquationSeparate) X(glBlendFunci) X(glBlendFuncSeparatei) X(glBlendEquationi) X(glBlendColor) O(glColorMask) X(glColorMaski) O(glDepthMask) O(glDepthFunc)
    O(glDepthRange) X(glDepthRangef) O(glViewport) O(glScissor) O(glCullFace) O(glFrontFace) O(glPolygonMode) O(glPolygonOffset) O(glLineWidth) O(glPointSize) O(glLogicOp) X(glProvokingVertex)
    X(glPrimitiveRestartIndex) O(glShadeModel) O(glAlphaFunc) O(glStencilFunc) X(glStencilFuncSeparate) O(glStencilOp) X(glStencilOpSeparate) O(glStencilMask) X(glStencilMaskSeparate) O(glPixelStorei)
    O(glPixelStoref) O(glHint) O(glFlush) O(glFinish) O(glGetError) X(glPointParameterf) X(glPointParameteri) X(glSampleCoverage) X(glClampColor) O(glPrioritizeTextures) O(glLineStipple)
    O(glPolygonStipple) X(glInvalidateFramebuffer) O(glMatrixMode) O(glLoadIdentity) O(glLoadMatrixf) O(glLoadMatrixd) O(glMultMatrixf) O(glMultMatrixd) O(glPushMatrix) O(glPopMatrix) O(glTranslatef)
    O(glTranslated) O(glScalef) O(glScaled) O(glRotatef) O(glRotated) O(glOrtho) O(glFrustum) O(glLightfv) O(glLightf) O(glLighti) O(glLightiv) O(glLightModelfv) O(glLightModelf) O(glLightModeli)
    O(glMaterialfv) O(glMaterialf) O(glMateriali) O(glColorMaterial) O(glFogfv) O(glFogf) O(glFogi) O(glFogiv) O(glTexEnvi) O(glTexEnvf) O(glTexEnvfv) O(glTexEnviv) O(glTexGeni) O(glTexGenf)
    O(glTexGenfv) O(glClipPlane) O(glPushAttrib) O(glPopAttrib) O(glPushClientAttrib) O(glPopClientAttrib) X(glGenQueries) X(glIsQuery) X(glBeginQuery) X(glEndQuery) X(glQueryCounter)
    X(glGetQueryObjectiv) X(glGetQueryObjectuiv) X(glGetQueryObjecti64v) X(glGetQueryObjectui64v) X(glGetQueryiv) X(glDeleteQueries) X(glBeginConditionalRender) X(glEndConditionalRender)
    X(glFenceSync) X(glIsSync) X(glClientWaitSync) X(glWaitSync) X(glDeleteSync) X(glGetSynciv) X(glBeginTransformFeedback) X(glEndTransformFeedback) X(glPauseTransformFeedback)
    X(glResumeTransformFeedback) X(glGenTransformFeedbacks) X(glBindTransformFeedback) X(glDeleteTransformFeedbacks) O(glGetString) X(glGetStringi) O(glGetIntegerv) O(glGetFloatv) O(glGetDoublev)
    O(glGetBooleanv) X(glGetInteger64v) X(glGetIntegeri_v) O(glGetLightfv) O(glGetMaterialfv) O(glGetTexEnviv)
    X(glDebugMessageCallback) X(glDebugMessageControl) X(glObjectLabel) X(glLockArraysEXT) X(glUnlockArraysEXT) X(glUniform1f) X(glUniform1i) X(glUniform1ui) X(glUniform1fv)
    X(glUniform1iv) X(glUniform1uiv) X(glUniform2f) X(glUniform2i) X(glUniform2ui) X(glUniform2fv) X(glUniform2iv) X(glUniform2uiv) X(glUniform3f) X(glUniform3i) X(glUniform3ui) X(glUniform3fv)
    X(glUniform3iv) X(glUniform3uiv) X(glUniform4f) X(glUniform4i) X(glUniform4ui) X(glUniform4fv) X(glUniform4iv) X(glUniform4uiv) X(glUniformMatrix2fv) X(glUniformMatrix3fv) X(glUniformMatrix4fv)
    X(glUniformMatrix2x3fv) X(glUniformMatrix3x2fv) X(glUniformMatrix2x4fv) X(glUniformMatrix4x2fv) X(glUniformMatrix3x4fv) X(glUniformMatrix4x3fv) O(glVertex2f) O(glVertex2fv) O(glVertex3f)
    O(glVertex3fv) O(glVertex4f) O(glVertex4fv) O(glVertex2d) O(glVertex2dv) O(glVertex3d) O(glVertex3dv) O(glVertex4d) O(glVertex4dv) O(glVertex2i) O(glVertex2iv) O(glVertex3i) O(glVertex3iv)
    O(glVertex4i) O(glVertex4iv) O(glVertex2s) O(glVertex2sv) O(glVertex3s) O(glVertex3sv) O(glVertex4s) O(glVertex4sv) O(glTexCoord2f) O(glTexCoord2fv) O(glTexCoord3f) O(glTexCoord3fv)
    O(glTexCoord4f) O(glTexCoord4fv) O(glTexCoord2d) O(glTexCoord2dv) O(glTexCoord3d) O(glTexCoord3dv) O(glTexCoord4d) O(glTexCoord4dv) O(glTexCoord2i) O(glTexCoord2iv) O(glTexCoord3i)
    O(glTexCoord3iv) O(glTexCoord4i) O(glTexCoord4iv) O(glTexCoord2s) O(glTexCoord2sv) O(glTexCoord3s) O(glTexCoord3sv) O(glTexCoord4s) O(glTexCoord4sv) O(glColor3f) O(glColor3fv) O(glColor4f)
    O(glColor4fv) O(glColor3d) O(glColor3dv) O(glColor4d) O(glColor4dv) O(glColor3b) O(glColor3bv) O(glColor4b) O(glColor4bv) O(glColor3ub) O(glColor3ubv) O(glColor4ub) O(glColor4ubv) O(glColor3s)
    O(glColor3sv) O(glColor4s) O(glColor4sv) O(glColor3us) O(glColor3usv) O(glColor4us) O(glColor4usv) O(glColor3i) O(glColor3iv) O(glColor4i) O(glColor4iv) O(glColor3ui) O(glColor3uiv) O(glColor4ui)
    O(glColor4uiv) O(glNormal3f) O(glNormal3fv) O(glNormal3d) O(glNormal3dv) O(glNormal3b) O(glNormal3bv) O(glNormal3s) O(glNormal3sv) O(glNormal3i) O(glNormal3iv)
    O(glRasterPos2f) O(glRasterPos2fv) O(glRasterPos2d) O(glRasterPos2dv) O(glRasterPos2i) O(glRasterPos2iv) O(glRasterPos2s) O(glRasterPos2sv) O(glRasterPos3f) O(glRasterPos3fv) O(glRasterPos3d) O(glRasterPos3dv) O(glRasterPos3i) O(glRasterPos3iv) O(glRasterPos3s) O(glRasterPos3sv) O(glRasterPos4f) O(glRasterPos4fv) O(glRasterPos4d) O(glRasterPos4dv) O(glRasterPos4i) O(glRasterPos4iv) O(glRasterPos4s) O(glRasterPos4sv) O(glRectf) O(glRectfv) O(glRectd) O(glRectdv) O(glRecti) O(glRectiv) O(glRects) O(glRectsv) O(glPixelTransferf) O(glPixelTransferi) O(glPixelZoom) O(glPixelMapfv) O(glPixelMapuiv) O(glPixelMapusv) O(glGetPixelMapfv) O(glGetPixelMapuiv) O(glGetPixelMapusv) O(glSelectBuffer) O(glFeedbackBuffer) O(glRenderMode) O(glInitNames) O(glPushName) O(glPopName) O(glLoadName) O(glPassThrough) O(glDrawPixels) O(glBitmap) O(glAreTexturesResident) O(glIndexMask) O(glClearIndex) O(glIndexf) O(glIndexfv) O(glIndexd) O(glIndexdv) O(glIndexi) O(glIndexiv) O(glIndexs) O(glIndexsv) O(glIndexub) O(glIndexubv)
    X(glWindowPos2f) X(glWindowPos2d) X(glWindowPos2i) X(glWindowPos2s) X(glWindowPos3f) X(glWindowPos3d) X(glWindowPos3i) X(glWindowPos3s)
    W("wglCreateContext", wgl_create)
    W("wglDeleteContext", wgl_delete)
    W("wglMakeCurrent", wgl_make)
    W("wglGetCurrentContext", wgl_cur)
    W("wglGetCurrentDC", wgl_curdc)
    W("wglShareLists", wgl_share)
    W("wglGetProcAddress", wgl_proc)
    W("wglSwapBuffers", wgl_swap)
    W("wglChoosePixelFormat", wgl_choose)
    W("wglSetPixelFormat", wgl_setfmt)
    W("wglGetPixelFormat", wgl_getfmt)
    W("wglDescribePixelFormat", wgl_describe)
    W("wglSwapLayerBuffers", wgl_swap_layer) W("wglSwapMultipleBuffers", wgl_swap_many)
    W("glDebugEntry", wgl_none) W("GlmfInitPlayback", wgl_none) W("GlmfBeginGlsBlock", wgl_none) W("GlmfPlayGlsRecord", wgl_none) W("GlmfEndGlsBlock", wgl_none) W("GlmfEndPlayback", wgl_none) W("GlmfCloseMetaFile", wgl_none) // metafile có lệnh OpenGL: engine không ghi loại này
    W("wglCopyContext", wgl_copy)
    W("wglCreateLayerContext", wgl_create_layer)
    W("wglUseFontBitmapsA", wgl_fb_a)
    W("wglUseFontBitmapsW", wgl_fb_w)
    W("wglUseFontOutlinesA", wgl_fo_a)
    W("wglUseFontOutlinesW", wgl_fo_w)
    { "vigl", "wglCreateContextAttribsARB", wgl_create_attr, NULL },
    { "vigl", "wglChoosePixelFormatARB", wgl_choose_arb, NULL },
    { "vigl", "wglChoosePixelFormatEXT", wgl_choose_arb, NULL },
    { "vigl", "wglGetPixelFormatAttribivARB", wgl_attriv, NULL },
    { "vigl", "wglGetPixelFormatAttribfvARB", wgl_attrfv, NULL },
    { "vigl", "wglSwapIntervalEXT", wgl_interval, NULL },
    { "vigl", "wglGetSwapIntervalEXT", wgl_getint, NULL },
    { "vigl", "wglGetExtensionsStringARB", wgl_exts, NULL },
    { "vigl", "wglGetExtensionsStringEXT", wgl_exts, NULL },
    { "gdi32", "SwapBuffers", wgl_swap, NULL }, { "gdi32", "ChoosePixelFormat", wgl_choose, NULL }, { "gdi32", "SetPixelFormat", wgl_setfmt, NULL }, { "gdi32", "GetPixelFormat", wgl_getfmt, NULL }, { "gdi32", "DescribePixelFormat", wgl_describe, NULL },
    { 0 } };
