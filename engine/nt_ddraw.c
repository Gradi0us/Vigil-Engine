#include "metric_api.h"
#include "gpu_profile.h"
// ddraw.dll của engine: DirectDraw 1, 2, 4, 7 và mặt ảnh 1 tới 7 làm trên CPU, đưa ra cửa sổ bằng gui_present_image; Direct3D 7 đứng trên máy vẽ của nt_d3d9.c.
// Tệp này được nt_d3d9.c gộp vào (cùng đơn vị dịch). Phần 2D không cần Vulkan.
// Mỗi đối tượng có một con trỏ giao diện cho từng đời; nội dung mặt ảnh nằm ở bộ nhớ CPU, bản trên GPU chỉ có khi Direct3D dùng tới.
#ifndef VIGIL_D3D9_INNER
typedef int ddraw_in_d3d9;
#else
#define DDE(n) (0x88760000u | (n))
enum { DC_ALPHA = 2, DC_BACK = 4, DC_COMPLEX = 8, DC_FLIP = 0x10, DC_FRONT = 0x20, DC_PLAIN = 0x40, DC_OVERLAY = 0x80, DC_PRIMARY = 0x200, DC_SYSMEM = 0x800, DC_TEXTURE = 0x1000, DC_3D = 0x2000, DC_VIDMEM = 0x4000, DC_VISIBLE = 0x8000, DC_Z = 0x20000, DC_MIPMAP = 0x400000, DC_LOCAL = 0x10000000 };
enum { PF_ALPHAPIXELS = 1, PF_ALPHA = 2, PF_FOURCC = 4, PF_PAL4 = 8, PF_PAL8 = 0x20, PF_PAL1 = 0x800, PF_PAL2 = 0x1000, PF_PAL = PF_PAL8 | PF_PAL4 | PF_PAL2 | PF_PAL1, PF_RGB = 0x40, PF_Z = 0x400, PF_STENCIL = 0x4000, PF_LUM = 0x20000 };
typedef struct { u32 size, flags, fourcc, bits, r, g, b, a; } Pf;                                  // DDPIXELFORMAT; Z: bits = số bit chiều sâu, r = bit stencil, g = mặt nạ z
typedef struct { u32 size, flags, h, w; i32 pitch; u32 backs, mips, alpha, res; u8 *mem; u32 ck[4][2]; Pf pf; u32 caps[4], stage; } Desc; // DDSURFACEDESC2 bản 64 bit; bản 1 dài 120 byte
typedef struct DIfc { u64 vt; void *o; } DIfc;
typedef struct DSrf DSrf; typedef struct DDraw DDraw;
typedef struct { DIfc i; _Atomic int ref; u32 caps; u32 e[256]; DDraw *dd; } DPal;                 // e: PALETTEENTRY
typedef struct { DIfc i; _Atomic int ref; u64 hwnd; Rect *r; u32 n; } DClip;
struct DSrf {
    DIfc i[5]; _Atomic int ref; DDraw *dd; Res bag; u32 w, h, pitch, mips, backs; Pf pf; u8 *mem; u32 caps[4], ck[4][2]; u8 ck_on; DSrf *att[16]; int natt; DSrf *next, *root; DPal *pal; DClip *clip; // next: buffer kế tiếp trong chuỗi lật
    u64 dc, bmp, oldbmp; u8 *dib; int locks; Rect lock_r[8]; DIfc gam; /* IDirectDrawGammaControl */ u32 uniq, stage; Tex *tex; bool cpu_new, gpu_new; DSrf *link, *dc_next;
};
struct DDraw { DIfc i[4], d3; _Atomic int ref; pthread_mutex_t mu; u64 hwnd; u32 coop, mw, mh, mbpp; bool mode_set, fresh; /* fresh: từ CoCreateInstance, chưa Initialize */ DSrf *primary, *all; u16 ramp[768]; bool ramp_on; };
extern void frame_present(void) __attribute__((weak));
ID(DD1, 0x6C14DB80, 0xA733, 0x11CE, 0xA5, 0x21, 0, 0x20, 0xAF, 0x0B, 0xE5, 0x60) ID(DD2, 0xB3A6F3E0, 0x2B43, 0x11CF, 0xA2, 0xDE, 0, 0xAA, 0, 0xB9, 0x33, 0x56) ID(DD4, 0x9c59509a, 0x39bd, 0x11d1, 0x8c, 0x4a, 0, 0xc0, 0x4f, 0xd9, 0x30, 0xc5) ID(DD7, 0x15e65ec0, 0x3b9c, 0x11d2, 0xb9, 0x2f, 0, 0x60, 0x97, 0x97, 0xea, 0x5b)
ID(DS1, 0x6C14DB81, 0xA733, 0x11CE, 0xA5, 0x21, 0, 0x20, 0xAF, 0x0B, 0xE5, 0x60) ID(DS2, 0x57805885, 0x6eec, 0x11cf, 0x94, 0x41, 0xa8, 0x23, 3, 0xc1, 0x0e, 0x27) ID(DS3, 0xDA044E00, 0x69B2, 0x11D0, 0xA1, 0xD5, 0, 0xAA, 0, 0xB8, 0xDF, 0xBB) ID(DS4, 0x0B2B8630, 0xAD35, 0x11D0, 0x8E, 0xA6, 0, 0x60, 0x97, 0x97, 0xEA, 0x5B) ID(DS7, 0x06675a80, 0x3b9b, 0x11d2, 0xb9, 0x2f, 0, 0x60, 0x97, 0x97, 0xea, 0x5b)
ID(DGamma, 0x69c11c3e, 0xb46b, 0x11d1, 0xad, 0x7a, 0, 0xc0, 0x4f, 0xc2, 0x9b, 0x4e) ID(DPalI, 0x6C14DB84, 0xA733, 0x11CE, 0xA5, 0x21, 0, 0x20, 0xAF, 0x0B, 0xE5, 0x60) ID(DClipI, 0x6C14DB85, 0xA733, 0x11CE, 0xA5, 0x21, 0, 0x20, 0xAF, 0x0B, 0xE5, 0x60) ID(D3D7, 0xf5049e77, 0x4861, 0x11d2, 0xa4, 7, 0, 0xa0, 0xc9, 6, 0x29, 0xa8)
static bool srf_from_gpu(DSrf *s); static void srf_gone(DSrf *s); static u32 d7_iface(DDraw *dd, void **o); // phần Direct3D 7 ở cuối tệp

// ---- điểm ảnh ----
static u32 px_get(const u8 *p, u32 bytes) { return bytes == 1 ? *p : bytes == 2 ? (u32)p[0] | (u32)p[1] << 8 : bytes == 3 ? (u32)p[0] | (u32)p[1] << 8 | (u32)p[2] << 16 : (u32)p[0] | (u32)p[1] << 8 | (u32)p[2] << 16 | (u32)p[3] << 24; }
static void px_set(u8 *p, u32 bytes, u32 v) { p[0] = (u8)v; if (bytes > 1) p[1] = (u8)(v >> 8); if (bytes > 2) p[2] = (u8)(v >> 16); if (bytes > 3) p[3] = (u8)(v >> 24); }
// Điểm ảnh thứ x của một hàng; dưới 8 bit thì điểm bên trái nằm ở bit cao
static u32 row_get(const u8 *p, u32 x, u32 bits) { if (bits >= 8) return px_get(p + (size_t)x * (bits / 8), bits / 8); u32 k = 8 / bits; return p[x / k] >> (8 - bits * (x % k + 1)) & ((1u << bits) - 1); }
static void row_set(u8 *p, u32 x, u32 bits, u32 v) { if (bits >= 8) { px_set(p + (size_t)x * (bits / 8), bits / 8, v); return; } u32 k = 8 / bits, sh = 8 - bits * (x % k + 1), m = (1u << bits) - 1; p[x / k] = (u8)((p[x / k] & ~(m << sh)) | (v & m) << sh); }
static u32 chan(u32 v, u32 m) { if (!m) return 0; int sh = __builtin_ctz(m); u32 mx = m >> sh; return (((v & m) >> sh) * 255 + mx / 2) / mx; }
static u32 unchan(u32 c, u32 m) { if (!m) return 0; int sh = __builtin_ctz(m); u32 mx = m >> sh; return ((c * mx + 127) / 255) << sh & m; }
static u32 pal_bgrx(u32 e) { return 0xff000000u | (e & 0xff00) | (e & 255) << 16 | (e >> 16 & 255); }
static const u32 *srf_pal(const DSrf *s) { if (s->pal) return s->pal->e; return s->dd->primary && s->dd->primary->pal ? s->dd->primary->pal->e : NULL; }
static u32 to_argb(const Pf *f, const u32 *pal, u32 v) { if (f->flags & PF_PAL) return pal ? pal_bgrx(pal[v & 255]) : 0xff000000u | (v & 255) * 0x10101u; if (f->flags & PF_LUM) { u32 l = chan(v, f->r); return (f->flags & PF_ALPHAPIXELS ? chan(v, f->a) << 24 : 0xff000000u) | l * 0x10101u; } return (f->flags & (PF_ALPHAPIXELS | PF_ALPHA) ? chan(v, f->a) << 24 : 0xff000000u) | chan(v, f->r) << 16 | chan(v, f->g) << 8 | chan(v, f->b); }
static u32 from_argb(const Pf *f, const u32 *pal, u32 c) {
    if (f->flags & PF_PAL) { u32 best = 0, bd = ~0u; if (pal) for (u32 k = 0; k < 1u << f->bits; k++) { u32 q = pal_bgrx(pal[k]); i32 r = (i32)(q >> 16 & 255) - (i32)(c >> 16 & 255), g = (i32)(q >> 8 & 255) - (i32)(c >> 8 & 255), b = (i32)(q & 255) - (i32)(c & 255); u32 d = (u32)(r * r + g * g + b * b); if (d < bd) { bd = d; best = k; } } return best; }
    return unchan(c >> 16 & 255, f->r) | unchan(c >> 8 & 255, f->g) | unchan(c & 255, f->b) | (f->flags & PF_ALPHAPIXELS ? unchan(c >> 24, f->a) : 0);
}
static bool pf_same(const Pf *a, const Pf *b) { u32 k = PF_FOURCC | PF_PAL | PF_RGB | PF_Z | PF_LUM; return (a->flags & k) == (b->flags & k) && a->bits == b->bits && a->fourcc == b->fourcc && a->r == b->r && a->g == b->g && a->b == b->b; }
static Pf pf_mode(u32 bpp) { return bpp == 8 ? (Pf){ 32, PF_PAL8 | PF_RGB, 0, 8, 0, 0, 0, 0 } : bpp == 16 ? (Pf){ 32, PF_RGB, 0, 16, 0xf800, 0x7e0, 31, 0 } : bpp == 24 ? (Pf){ 32, PF_RGB, 0, 24, 0xff0000, 0xff00, 255, 0 } : (Pf){ 32, PF_RGB, 0, 32, 0xff0000, 0xff00, 255, 0 }; }

// ---- đưa mặt chính ra cửa sổ ----
static void srf_show(DSrf *s, bool frame) {
    DDraw *dd = s->dd; u64 w = s->clip && s->clip->hwnd ? s->clip->hwnd : dd->hwnd; if (!w) return; if (s->gpu_new) srf_from_gpu(s); Rect r = { 0, 0, (i32)s->w, (i32)s->h };
    if (!(dd->coop & 0x10)) { int cw = 0, ch = 0; gui_client_size(w, &cw, &ch); i32 *pt = proc_alloc(16, true); if (!pt || cw < 1 || ch < 1) { proc_free(pt); return; } GC("user32", "ClientToScreen", w, (u64)pt); r = (Rect){ pt[0], pt[1], pt[0] + cw, pt[1] + ch }; proc_free(pt); } // không độc chiếm: mặt chính là cả màn hình, cửa sổ thấy phần của nó
    i32 W = r.r - r.l, H = r.b - r.t; if (W < 1 || H < 1) return; u32 *px = calloc((size_t)W * (size_t)H, 4), by = s->pf.bits / 8, lut[256]; if (!px) return; const u32 *pal = srf_pal(s); if (by == 1) for (u32 k = 0; k < 256; k++) lut[k] = to_argb(&s->pf, pal, k);
    bool raw = by == 4 && s->pf.r == 0xff0000 && s->pf.b == 255;
    for (i32 y = 0; y < H; y++) { i32 sy = y + r.t; if (sy < 0 || sy >= (i32)s->h) continue; i32 x0 = r.l < 0 ? -r.l : 0, x1 = r.r > (i32)s->w ? W - (r.r - (i32)s->w) : W; if (x1 <= x0) continue; const u8 *q = s->mem + (size_t)s->pitch * (size_t)sy + (size_t)(r.l + x0) * by; u32 *o = px + (size_t)W * (size_t)y + x0; i32 n = x1 - x0;
        if (raw) memcpy(o, q, (size_t)n * 4); else if (by == 1) for (i32 x = 0; x < n; x++) o[x] = lut[q[x]]; else if (by == 2 && s->pf.r == 0xf800) for (i32 x = 0; x < n; x++) { u32 v = (u32)q[2 * x] | (u32)q[2 * x + 1] << 8, R_ = v >> 11, G_ = v >> 5 & 63, B_ = v & 31; o[x] = 0xff000000u | (R_ << 3 | R_ >> 2) << 16 | (G_ << 2 | G_ >> 4) << 8 | (B_ << 3 | B_ >> 2); } else for (i32 x = 0; x < n; x++) o[x] = to_argb(&s->pf, pal, px_get(q + (size_t)x * by, by)); }
    if (dd->ramp_on && dd->coop & 0x10) for (size_t k = 0; k < (size_t)W * (size_t)H; k++) px[k] = 0xff000000u | (u32)(dd->ramp[px[k] >> 16 & 255] >> 8) << 16 | (u32)(dd->ramp[256 + (px[k] >> 8 & 255)] & 0xff00) | dd->ramp[512 + (px[k] & 255)] >> 8; // chỉ khi độc chiếm màn hình
    gui_present_image(w, px, W, H, W * 4); free(px); if (frame && frame_present) frame_present(); if (frame) METRIC_API(1);
}

// ---- bảng màu ----
#define DR(name) static u64 name(Cpu *c)
#define OBJ(T, v) T *v = P(DIfc, 0)->o
DR(p_qi) { OBJ(DPal, p); void **o = P(void *, 2); if (!o) return E_POINTER; *o = NULL; if (!guid_eq(P(Guid, 1), &IID_UNK) && !guid_eq(P(Guid, 1), &IID_DPalI)) return E_NOINTERFACE; atomic_fetch_add(&p->ref, 1); *o = &p->i; return 0; }
DR(p_add) { OBJ(DPal, p); return (u64)atomic_fetch_add(&p->ref, 1) + 1; }
static u32 pal_drop(DPal *p) { int n = atomic_fetch_sub(&p->ref, 1) - 1; if (!n) free(p); return (u32)n; }
DR(p_rel) { OBJ(DPal, p); return pal_drop(p); }
DR(p_caps) { OBJ(DPal, p); if (!arg(c, 1)) return E_INVALIDARG; *P(u32, 1) = p->caps & ~8u; return 0; }
static u32 pal_len(u32 caps) { return caps & 4 ? 256 : caps & 1 ? 16 : caps & 0x200 ? 4 : 2; }
DR(p_get) { OBJ(DPal, p); u32 a = U32(2), n = U32(3), all = pal_len(p->caps); if (!arg(c, 4) || a > all || n > all - a) return E_INVALIDARG; memcpy(P(void, 4), p->e + a, 4 * (size_t)n); return 0; }
DR(p_init) { (void)c; return DDE(5); }
DR(dd_init) { OBJ(DDraw, d); if (!d->fresh) return DDE(5); d->fresh = false; return 0; }
DR(p_set) { OBJ(DPal, p); u32 a = U32(2), n = U32(3), all = pal_len(p->caps); const u32 *e = P(u32, 4); if (!e || a > all || n > all - a) return E_INVALIDARG; DDraw *d = p->dd; pthread_mutex_lock(&d->mu); for (u32 k = 0; k < n; k++) if (p->caps & 0x40 || all < 256 || (a + k && a + k < 255)) p->e[a + k] = e[k]; // không có ALLOW256: ô 0 và 255 giữ đen, trắng
    for (DSrf *s = d->all; s; s = s->link) if (s->pal == p) s->cpu_new = true; if (d->primary && d->primary->pal == p) srf_show(d->primary, false); pthread_mutex_unlock(&d->mu); return 0; }
static const ApiFn v_pal[] = { p_qi, p_add, p_rel, p_caps, p_get, p_init, p_set };

// ---- vùng cắt ----
DR(k_qi) { OBJ(DClip, k); void **o = P(void *, 2); if (!o) return E_POINTER; *o = NULL; if (!guid_eq(P(Guid, 1), &IID_UNK) && !guid_eq(P(Guid, 1), &IID_DClipI)) return E_NOINTERFACE; atomic_fetch_add(&k->ref, 1); *o = &k->i; return 0; }
DR(k_add) { OBJ(DClip, k); return (u64)atomic_fetch_add(&k->ref, 1) + 1; }
static u32 clip_drop(DClip *k) { int n = atomic_fetch_sub(&k->ref, 1) - 1; if (!n) { free(k->r); free(k); } return (u32)n; }
DR(k_rel) { OBJ(DClip, k); return clip_drop(k); }
static bool client_rect(u64 w, Rect *r) { int cw = 0, ch = 0; if (!gui_client_size(w, &cw, &ch)) return false; i32 *pt = proc_alloc(16, true); if (!pt) return false; GC("user32", "ClientToScreen", w, (u64)pt); *r = (Rect){ pt[0], pt[1], pt[0] + cw, pt[1] + ch }; proc_free(pt); return true; }
DR(k_list) { OBJ(DClip, k); const Rect *lim = P(Rect, 1); u8 *o = P(u8, 2); u32 *n = P(u32, 3); if (!n) return E_INVALIDARG; Rect one; const Rect *r = k->r; u32 cnt = k->n; if (k->hwnd) { if (!client_rect(k->hwnd, &one)) return DDE(569); r = &one; cnt = 1; } if (!cnt) return DDE(205);
    u32 need = 32 + 16 * cnt; if (!o) { *n = need; return 0; } if (*n < need) { *n = need; return DDE(254); } Rect box = { 0x7fffffff, 0x7fffffff, -0x7fffffff, -0x7fffffff }; u32 m = 0; for (u32 j = 0; j < cnt; j++) { Rect q = r[j]; if (lim) clip_rect(&q, *lim); if (q.r <= q.l || q.b <= q.t) continue; memcpy(o + 32 + 16 * m++, &q, 16); if (q.l < box.l) box.l = q.l; if (q.t < box.t) box.t = q.t; if (q.r > box.r) box.r = q.r; if (q.b > box.b) box.b = q.b; }
    u32 hd[4] = { 32, 1, m, 16 * m }; memcpy(o, hd, 16); if (!m) box = (Rect){ 0, 0, 0, 0 }; memcpy(o + 16, &box, 16); *n = need; return 0; }
DR(k_hwnd) { OBJ(DClip, k); if (!arg(c, 1)) return E_INVALIDARG; *P(u64, 1) = k->hwnd; return 0; }
DR(k_changed) { if (!arg(c, 1)) return E_INVALIDARG; *P(u32, 1) = 0; return 0; }
DR(k_setlist) { OBJ(DClip, k); const u8 *p = P(u8, 1); if (k->hwnd) return DDE(0x237); if (!p) { free(k->r); k->r = NULL; k->n = 0; return 0; } u32 hd[4]; memcpy(hd, p, 16); if (hd[0] < 32 || hd[2] > 1u << 20) return DDE(110); Rect *r = malloc(16 * (size_t)hd[2] + 16); if (!r) return E_OUTOFMEMORY; memcpy(r, p + hd[0], 16 * (size_t)hd[2]); free(k->r); k->r = r; k->n = hd[2]; return 0; }
DR(k_sethwnd) { OBJ(DClip, k); k->hwnd = arg(c, 2); return 0; }
static const ApiFn v_clip[] = { k_qi, k_add, k_rel, k_list, k_hwnd, p_init, k_changed, k_setlist, k_sethwnd };
static u32 clip_new(void **o) { if (!o) return E_INVALIDARG; DClip *k = calloc(1, sizeof *k); if (!k) return E_OUTOFMEMORY; k->i = (DIfc){ com_vtable("IDirectDrawClipper", v_clip, COUNT(v_clip)), k }; atomic_init(&k->ref, 1); *o = &k->i; return 0; }

// ---- mặt ảnh ----
static const ApiFn v_srf[]; enum { SRF_N = 49 }; static const u8 srf_len[5] = { 36, 39, 40, 45, 49 };
static u32 dd_release(DDraw *d); static void dc_note(DSrf *s, bool on);
static DSrf *srf_of(void *p) { return p ? ((DIfc *)p)->o : NULL; }
static DSrf *srf_new(DDraw *d, u32 w, u32 h, const Pf *pf, const u32 caps[4]) {
    u32 row; if (pf->flags & PF_FOURCC) row = (w + 3) / 4 * (pf->fourcc == FOURCC('D','X','T','1') ? 8 : 16); else row = ((w * pf->bits + 7) / 8 + (wow_on ? 7 : 3)) & (wow_on ? ~7u : ~3u); /* ddraw.dll 32 bit canh hàng 8 byte, bản 64 bit 4 byte */ u32 rows = pf->flags & PF_FOURCC ? (h + 3) / 4 : h; if (!w || !h || w > 16384 || h > 16384 || !row) return NULL;
    DSrf *s = calloc(1, sizeof *s); if (!s) return NULL; s->mem = proc_alloc((size_t)row * rows + 64, true); if (!s->mem) { free(s); return NULL; }
    static const char *const nm[5] = { "IDirectDrawSurface", "IDirectDrawSurface2", "IDirectDrawSurface3", "IDirectDrawSurface4", "IDirectDrawSurface7" }; for (int k = 0; k < 5; k++) s->i[k] = (DIfc){ com_vtable(nm[k], v_srf, srf_len[k]), s };
    atomic_init(&s->ref, 1); s->dd = d; s->w = w; s->h = h; s->pitch = row; s->pf = *pf; s->mips = 1; memcpy(s->caps, caps, 16); if (!(s->caps[0] & (DC_SYSMEM | DC_VIDMEM))) s->caps[0] |= DC_VIDMEM | DC_LOCAL; s->cpu_new = true; atomic_fetch_add(&d->ref, 1); s->link = d->all; d->all = s; return s;
}
static u32 srf_drop(DSrf *s);
static void srf_free(DSrf *s) {
    DDraw *d = s->dd; for (DSrf **p = &d->all; *p; p = &(*p)->link) if (*p == s) { *p = s->link; break; } if (d->primary == s) d->primary = NULL; srf_gone(s); priv_free(&s->bag); if (s->pal) pal_drop(s->pal); if (s->clip) clip_drop(s->clip);
    for (int k = 0; k < s->natt; k++) { DSrf *a = s->att[k]; if (a->root == s) srf_free(a); else if (!a->root && a != s->root) srf_drop(a); } // chuỗi lật và mip chết cùng gốc
    if (s->dc) { dc_note(s, false); GC("gdi32", "SelectObject", s->dc, s->oldbmp); GC("gdi32", "DeleteDC", s->dc); GC("gdi32", "DeleteObject", s->bmp); } proc_free(s->mem); free(s); dd_release(d);
}
static u32 srf_drop(DSrf *s) { DDraw *d = s->dd; atomic_fetch_add(&d->ref, 1); pthread_mutex_lock(&d->mu); int n = atomic_fetch_sub(&s->ref, 1) - 1; if (n <= 0 && !s->root) srf_free(s); pthread_mutex_unlock(&d->mu); dd_release(d); return n > 0 ? (u32)n : 0; }
#define SV OBJ(DSrf, s); DDraw *d UN = s->dd; int ver UN = (int)(P(DIfc, 0) - s->i)
#define SLOCK pthread_mutex_lock(&d->mu)
#define SRET(x) do { u32 r_ = (x); pthread_mutex_unlock(&d->mu); return r_; } while (0)
static u32 d7_from_surface(DSrf *s, const Guid *g, void **o);
static u64 with_this(Cpu *c, void *obj, ApiFn fn) { u64 keep = c->r[RCX]; c->r[RCX] = (u64)obj; u64 r = fn(c); c->r[RCX] = keep; return r; }
DR(s_qi); DR(s_add); DR(s_rel);
DR(g_qi) { OBJ(DSrf, s); return with_this(c, &s->i[4], s_qi); }
DR(g_add) { OBJ(DSrf, s); return with_this(c, &s->i[4], s_add); }
DR(g_rel) { OBJ(DSrf, s); return with_this(c, &s->i[4], s_rel); }
static void ramp_plain(DDraw *d) { for (int k = 0; k < 768; k++) d->ramp[k] = (u16)((k & 255) * 257); }
DR(g_get) { OBJ(DSrf, s); if (!arg(c, 2)) return E_INVALIDARG; if (s != s->dd->primary) return DDE(100); memcpy(P(void, 2), s->dd->ramp, sizeof s->dd->ramp); return 0; }
DR(g_set) { OBJ(DSrf, s); DDraw *d = s->dd; if (!arg(c, 2)) return E_INVALIDARG; if (s != d->primary) return DDE(100); SLOCK; memcpy(d->ramp, P(void, 2), sizeof d->ramp); d->ramp_on = false; for (int k = 0; k < 768; k++) if (abs((int)d->ramp[k] - (k & 255) * 257) > 257) d->ramp_on = true; if (d->coop & 0x10) srf_show(s, false); SRET(0); }
static const ApiFn v_gamma[] = { g_qi, g_add, g_rel, g_get, g_set };
DR(s_qi) { SV; const Guid *g = P(Guid, 1); void **o = P(void *, 2); if (!o) return E_POINTER; *o = NULL; static const Guid *const id[5] = { &IID_DS1, &IID_DS2, &IID_DS3, &IID_DS4, &IID_DS7 }; int k = guid_eq(g, &IID_UNK) ? ver : -1; for (int j = 0; j < 5; j++) if (guid_eq(g, id[j])) k = j; if (guid_eq(g, &IID_DGamma)) { s->gam = (DIfc){ com_vtable("IDirectDrawGammaControl", v_gamma, COUNT(v_gamma)), s }; atomic_fetch_add(&s->ref, 1); *o = &s->gam; return 0; } if (k < 0) return d7_from_surface(s, g, o); atomic_fetch_add(&s->ref, 1); *o = &s->i[k]; return 0; }
DR(s_add) { SV; return (u64)atomic_fetch_add(&s->ref, 1) + 1; }
DR(s_rel) { SV; return srf_drop(s); }
static bool att_far(const DSrf *s, const DSrf *a) { return a->root == s && s->next && a != s->next && !(a->caps[0] & DC_MIPMAP); } // buffer sâu hơn trong chuỗi lật: mặt đầu giữ để giải phóng, chương trình chỉ thấy cái kế tiếp
DR(s_attach) { SV; DSrf *a = srf_of(P(void, 1)); if (!a || a == s || !(a->caps[0] & (DC_Z | DC_ALPHA | DC_FLIP | DC_BACK | DC_MIPMAP | DC_TEXTURE))) return DDE(10); /* mặt thường không gắn được */ SLOCK; for (int k = 0; k < s->natt; k++) if (s->att[k] == a) SRET(DDE(0x23c)); if (s->natt == 16) SRET(DDE(10)); s->att[s->natt++] = a; atomic_fetch_add(&a->ref, 1); SRET(0); }
DR(s_detach) { SV; DSrf *a = srf_of(P(void, 2)); SLOCK; for (int k = s->natt - 1; k >= 0; k--) if ((!a || s->att[k] == a) && s->att[k]->root != s && !(s->att[k]->root && s->att[k]->root == s->root)) { DSrf *q = s->att[k]; memmove(&s->att[k], &s->att[k + 1], (size_t)(s->natt - k - 1) * sizeof *s->att); s->natt--; srf_drop(q); if (a) SRET(0); } SRET(a ? DDE(460) : 0); }
DR(s_unsup) { (void)c; return E_NOTIMPL; }
DR(s_notover) { (void)c; return DDE(580); }
DR(s_zero) { (void)c; return 0; }
static bool keyed(u32 v, const u32 k[2]) { return v >= k[0] && v <= (k[1] < k[0] ? k[0] : k[1]); }
typedef struct { bool fill; u32 color; const u32 *skey, *dkey; bool fx, fy; } BltOp;
static void blt_px(DSrf *s, Rect dr, DSrf *a, Rect sr, Rect lim, const BltOp *o) { // lim đã nằm trong mặt đích
    u32 by = s->pf.bits / 8, sb = a ? a->pf.bits / 8 : 0, dm = s->pf.flags & PF_RGB && by == 4 ? s->pf.r | s->pf.g | s->pf.b : ~0u, sm = a && a->pf.flags & PF_RGB && sb == 4 ? a->pf.r | a->pf.g | a->pf.b : ~0u; clip_rect(&lim, dr); if (lim.r <= lim.l || lim.b <= lim.t) return; i32 dw = dr.r - dr.l, dh = dr.b - dr.t, n = lim.r - lim.l;
    if (s->pf.bits < 8 || (a && a->pf.bits < 8)) { // có mặt dưới 8 bit: từng điểm một
        const u32 *sp = a ? srf_pal(a) : NULL, *dp = srf_pal(s); i32 sw = sr.r - sr.l, sh = sr.b - sr.t; bool same = a && pf_same(&a->pf, &s->pf); size_t row = a ? a->pitch : 0; u8 *tmp = a == s ? malloc(row * a->h) : NULL; if (a == s) { if (!tmp) return; memcpy(tmp, a->mem, row * a->h); } const u8 *base = !a ? NULL : tmp ? tmp : a->mem;
        for (i32 y = lim.t; y < lim.b; y++) for (i32 x = lim.l; x < lim.r; x++) { u8 *q = s->mem + (size_t)s->pitch * (size_t)y; u32 v = o->color; if (o->dkey && !keyed(row_get(q, (u32)x, s->pf.bits) & dm, o->dkey)) continue;
            if (a) { i32 k = (i32)((2 * (i64)(x - dr.l) + 1) * sw / (2 * dw)), j = (i32)((2 * (i64)(y - dr.t) + 1) * sh / (2 * dh)); if (o->fx) k = sw - 1 - k; if (o->fy) j = sh - 1 - j; v = row_get(base + row * (size_t)(sr.t + j), (u32)(sr.l + k), a->pf.bits); if (o->skey && keyed(v & sm, o->skey)) continue; if (!same) v = from_argb(&s->pf, dp, to_argb(&a->pf, sp, v)); }
            row_set(q, (u32)x, s->pf.bits, v); }
        free(tmp); return;
    }
    if (!a) { for (i32 y = lim.t; y < lim.b; y++) { u8 *q = s->mem + (size_t)s->pitch * (size_t)y + (size_t)lim.l * by; if (o->dkey) { for (i32 x = 0; x < n; x++) if (keyed(px_get(q + (size_t)x * by, by) & dm, o->dkey)) px_set(q + (size_t)x * by, by, o->color); } else if (by == 1) memset(q, (int)o->color, (size_t)n); else if (y == lim.t) for (i32 x = 0; x < n; x++) px_set(q + (size_t)x * by, by, o->color); else memcpy(q, q - s->pitch, (size_t)n * by); } return; }
    i32 sw = sr.r - sr.l, sh = sr.b - sr.t; bool same = pf_same(&a->pf, &s->pf), flat = sw == dw && !o->fx; const u32 *sp = srf_pal(a), *dp = srf_pal(s); u8 *tmp = NULL; u32 *map = NULL;
    if (a == s) { size_t row = (size_t)sw * sb; tmp = malloc(row * (size_t)sh + 16); if (!tmp) return; for (i32 y = 0; y < sh; y++) memcpy(tmp + row * (size_t)y, a->mem + (size_t)a->pitch * (size_t)(sr.t + y) + (size_t)sr.l * sb, row); } // chồng lên nhau: chép ra trước
    if (!flat) { map = malloc((size_t)n * 4); if (!map) { free(tmp); return; } for (i32 x = 0; x < n; x++) { i32 k = (i32)((2 * (i64)(x + lim.l - dr.l) + 1) * sw / (2 * dw)); if (o->fx) k = sw - 1 - k; map[x] = (u32)k * sb; } }
    u32 last = ~0u, lastc = 0;
    for (i32 y = lim.t; y < lim.b; y++) {
        i32 k = (i32)((2 * (i64)(y - dr.t) + 1) * sh / (2 * dh)); /* lấy mẫu ở tâm điểm ảnh */ if (o->fy) k = sh - 1 - k; const u8 *p = tmp ? tmp + (size_t)sw * sb * (size_t)k : a->mem + (size_t)a->pitch * (size_t)(sr.t + k) + (size_t)sr.l * sb; u8 *q = s->mem + (size_t)s->pitch * (size_t)y + (size_t)lim.l * by;
        if (flat) p += (size_t)(lim.l - dr.l) * sb;
        if (flat && same && !o->skey && !o->dkey) { memcpy(q, p, (size_t)n * by); continue; }
        for (i32 x = 0; x < n; x++) { u32 v = px_get(flat ? p + (size_t)x * sb : p + map[x], sb); if (o->skey && keyed(v & sm, o->skey)) continue; if (o->dkey && !keyed(px_get(q + (size_t)x * by, by) & dm, o->dkey)) continue; if (!same) { if (v != last) { last = v; lastc = from_argb(&s->pf, dp, to_argb(&a->pf, sp, v)); } v = lastc; } px_set(q + (size_t)x * by, by, v); }
    }
    free(tmp); free(map);
}
static u32 blt(DSrf *s, const Rect *drp, DSrf *a, const Rect *srp, BltOp *o, bool clipped) {
    DDraw *d = s->dd; if (s->locks || (a && a->locks)) return DDE(430); if (s->gpu_new) srf_from_gpu(s); if (a && a->gpu_new) srf_from_gpu(a);
    Rect dr = drp ? *drp : (Rect){ 0, 0, (i32)s->w, (i32)s->h }, sr = a ? srp ? *srp : (Rect){ 0, 0, (i32)a->w, (i32)a->h } : dr; if (dr.r <= dr.l || dr.b <= dr.t || sr.r <= sr.l || sr.b <= sr.t) return DDE(150);
    if (a && (sr.l < 0 || sr.t < 0 || sr.r > (i32)a->w || sr.b > (i32)a->h)) return DDE(150); if (!s->clip && !clipped && (dr.l < 0 || dr.t < 0 || dr.r > (i32)s->w || dr.b > (i32)s->h) && s != d->primary) return DDE(150);
    if ((s->pf.flags | (a ? a->pf.flags : 0)) & PF_FOURCC) { if (!a || s->pf.fourcc != a->pf.fourcc || dr.r - dr.l != sr.r - sr.l || dr.b - dr.t != sr.b - sr.t || ((dr.l | dr.t | sr.l | sr.t) & 3)) return DDE(145); u32 b = s->pf.fourcc == FOURCC('D','X','T','1') ? 8 : 16, n = ((u32)(dr.r - dr.l) + 3) / 4 * b; for (i32 y = 0; y < (dr.b - dr.t + 3) / 4; y++) memmove(s->mem + (size_t)s->pitch * (size_t)(dr.t / 4 + y) + (size_t)(dr.l / 4) * b, a->mem + (size_t)a->pitch * (size_t)(sr.t / 4 + y) + (size_t)(sr.l / 4) * b, n); s->cpu_new = true; return 0; }
    Rect lim = { 0, 0, (i32)s->w, (i32)s->h };
    if (s->clip && !s->clip->hwnd && s->clip->n) for (u32 k = 0; k < s->clip->n; k++) { Rect q = lim; clip_rect(&q, s->clip->r[k]); blt_px(s, dr, a, sr, q, o); } else blt_px(s, dr, a, sr, lim, o);
    s->cpu_new = true; if (s == d->primary) srf_show(s, true); return 0;
}
static bool no_conv(const DSrf *a, const DSrf *s) { return (a->caps[0] | s->caps[0]) & DC_SYSMEM && !((a->pf.flags | s->pf.flags) & (PF_PAL | PF_FOURCC)) && !pf_same(&a->pf, &s->pf); } // mặt ở RAM: Windows chép bằng CPU và không đổi định dạng
DR(s_blt) {
    SV; DSrf *a = srf_of(P(void, 2)); u32 f = U32(4); const u32 *fx = P(u32, 5); if (f & (0x400 | 0x02000000 | 0x20000 | 0x800 | 0x4000 | 0x10000) && !fx) return E_INVALIDARG; BltOp o = { 0 }; u32 k1[2], k2[2];
    if (f & 0x02000400) { o.fill = true; o.color = fx[26]; if (f & 0x02000000 && s->pf.flags & PF_STENCIL && s->pf.bits == 32) o.color &= 0xffffff; a = NULL; }
    if (f & 0x20000) { u32 rop = fx[2]; if (rop == 0x42) { o.fill = true; o.color = 0; a = NULL; } else if (rop == 0xff0062) { o.fill = true; o.color = ~0u; a = NULL; } else if (rop != 0xcc0020) return DDE(280); } // các phép trộn khác không card nào còn làm
    if (!o.fill && !a) return E_INVALIDARG; if (f & 0x10000) { memcpy(k1, fx + 30, 8); o.skey = k1; } else if (f & 0x8000) { if (!a || !(a->ck_on & 8)) return E_INVALIDARG; o.skey = a->ck[3]; } if (a && f & 0x6000) return DDE(220); if (f & 0x4000) { memcpy(k2, fx + 28, 8); o.dkey = k2; } else if (f & 0x2000) { if (!(s->ck_on & 2)) return DDE(215); o.dkey = s->ck[1]; } // khoá màu đích khi chép ảnh: Windows không làm
    if (f & 0x800) { if (fx[1] & 0x70) return DDE(290); o.fx = fx[1] & 2; o.fy = fx[1] & 4; } if (a && no_conv(a, s)) return E_NOTIMPL; SLOCK; SRET(blt(s, P(Rect, 1), a, P(Rect, 3), &o, false));
}
DR(s_bltfast) { SV; DSrf *a = srf_of(P(void, 3)); const Rect *r = P(Rect, 4); u32 f = U32(5); if (!a) return E_INVALIDARG; if (s->clip) return DDE(0x237); BltOp o = { 0 }; if (f & 1) { if (!(a->ck_on & 8)) return DDE(215); o.skey = a->ck[3]; } if (f & 2) { if (!(s->ck_on & 2)) return DDE(215); o.dkey = s->ck[1]; }
    i32 x = I32(1), y = I32(2); Rect sr = r ? *r : (Rect){ 0, 0, (i32)a->w, (i32)a->h }, dr = { x, y, x + sr.r - sr.l, y + sr.b - sr.t }; if (x < 0 || y < 0 || dr.r > (i32)s->w || dr.b > (i32)s->h) return DDE(150); SLOCK; SRET(blt(s, &dr, a, &sr, &o, false)); }
static void srf_desc(const DSrf *s, void *out, bool v2) { // giữ nguyên dwSize của chương trình
    Desc o; memset(&o, 0, sizeof o); u32 sz; memcpy(&sz, out, 4); o.size = sz; o.flags = 1 | 2 | 4 | 0x1000 | (s->pf.flags & PF_FOURCC ? 0x80000u : 8u); o.w = s->w; o.h = s->h; o.pitch = s->pf.flags & PF_FOURCC ? (i32)(s->pitch * ((s->h + 3) / 4)) : (i32)s->pitch; if (s->backs) { o.flags |= 0x20; o.backs = s->backs; } if (s->caps[0] & DC_MIPMAP) { o.flags |= 0x20000; o.mips = s->mips; }
    for (int k = 0; k < 4; k++) if (s->ck_on >> k & 1) { static const u32 fl[4] = { 0x2000, 0x4000, 0x8000, 0x10000 }; o.flags |= fl[k]; memcpy(o.ck[k], s->ck[k], 8); } o.pf = s->pf; o.pf.size = 32; memcpy(o.caps, s->caps, 16); o.stage = s->stage; if (s->pf.flags & PF_Z) { o.flags |= 0x40; o.mips = s->pf.bits; } u32 lim = v2 ? 136 : 120; if (!v2) o.caps[1] = 0; memcpy(out, &o, sz && sz < lim ? sz : lim); }
static bool cap_hit(const DSrf *a, const u32 *w, bool v2) { return (a->caps[0] & w[0]) == w[0] && (!v2 || (a->caps[1] & w[1]) == w[1]); }
DR(s_getatt) { SV; const u32 *w = P(u32, 1); void **o = P(void *, 2); if (!w || !o) return E_INVALIDARG; *o = NULL; SLOCK; for (int k = 0; k < s->natt; k++) if (!att_far(s, s->att[k]) && cap_hit(s->att[k], w, ver >= 3)) { atomic_fetch_add(&s->att[k]->ref, 1); *o = &s->att[k]->i[ver]; SRET(0); } SRET(DDE(255)); }
DR(s_enumatt) { SV; u64 ctx = arg(c, 1), fn = arg(c, 2); if (!fn) return E_INVALIDARG; DSrf *l[16]; int n; SLOCK; n = 0; for (int k = 0; k < s->natt; k++) if (!att_far(s, s->att[k])) l[n++] = s->att[k]; pthread_mutex_unlock(&d->mu); for (int k = 0; k < n; k++) { Desc q; memset(&q, 0, sizeof q); q.size = ver >= 3 ? 136 : 120; srf_desc(l[k], &q, ver >= 3); atomic_fetch_add(&l[k]->ref, 1); if (!(u32)guest_call(c, fn, 3, (u64[]){ (u64)&l[k]->i[ver], (u64)&q, ctx })) break; } return 0; }
DR(s_flip) {
    SV; DSrf *to = srf_of(P(void, 1)); u32 f = U32(2); if (!(s->caps[0] & (DC_FRONT | DC_PRIMARY)) || !s->next) return DDE(582); SLOCK; if (s->locks) SRET(DDE(430)); DSrf *l[16]; int n = 0; for (DSrf *q = s; q && n < 16; q = q->next) { if (n && q == s) break; l[n++] = q; } if (n < 2) SRET(DDE(582));
#define FSWAP(x, y) do { SWP((x)->mem, (y)->mem); SWP((x)->tex, (y)->tex); SWP((x)->cpu_new, (y)->cpu_new); SWP((x)->gpu_new, (y)->gpu_new); } while (0)
    if (to) { int k = 1; while (k < n && l[k] != to) k++; if (k == n) SRET(DDE(582)); FSWAP(s, to); } else for (int k = 0; k + 1 < n; k++) FSWAP(l[k], l[k + 1]); // nội dung dồn lên một nấc, đối tượng đứng yên
    for (int k = 0; k < n; k++) l[k]->uniq++; if (s == d->primary) srf_show(s, true); pthread_mutex_unlock(&d->mu); if (!(f & 8)) { int iv = (int)(f >> 24 & 15); for (int k = 0; k < (iv > 1 && iv <= 4 ? iv : 1); k++) vblank(); } return 0;
}
DR(s_caps) { SV; if (!arg(c, 1)) return E_INVALIDARG; memcpy(P(void, 1), s->caps, ver >= 3 ? 16 : 4); return 0; }
DR(s_getclip) { SV; void **o = P(void *, 1); if (!o) return E_INVALIDARG; *o = NULL; if (!s->clip) return DDE(568); atomic_fetch_add(&s->clip->ref, 1); *o = &s->clip->i; return 0; }
static int ck_slot(u32 f) { f &= ~1u; return f == 4 ? 0 : f == 2 ? 1 : f == 0x10 ? 2 : f == 8 ? 3 : -1; }
DR(s_getck) { SV; int k = ck_slot(U32(1)); if (k < 0 || !arg(c, 2)) return E_INVALIDARG; if (!(s->ck_on >> k & 1)) return DDE(215); memcpy(P(void, 2), s->ck[k], 8); return 0; }
DR(s_setck) { SV; int k = ck_slot(U32(1)); const u32 *v = P(u32, 2); if (k < 0) return E_INVALIDARG; if (!v) s->ck_on &= (u8)~(1 << k); else { s->ck[k][0] = v[0]; s->ck[k][1] = U32(1) & 1 ? v[1] : v[0]; s->ck_on |= (u8)(1 << k); } s->cpu_new = true; return 0; }
static DSrf *dc_open; static pthread_mutex_t dc_mu = PTHREAD_MUTEX_INITIALIZER; // mọi mặt đang mở DC
static void dc_note(DSrf *s, bool on) { pthread_mutex_lock(&dc_mu); if (on) { s->dc_next = dc_open; dc_open = s; } else for (DSrf **p = &dc_open; *p; p = &(*p)->dc_next) if (*p == s) { *p = s->dc_next; break; } pthread_mutex_unlock(&dc_mu); }
DR(s_getdc7) {
    SV; u64 *o = P(u64, 1); if (!o) return E_INVALIDARG; if (s->pf.flags & (PF_FOURCC | PF_Z)) return DDE(586); SLOCK; if (s->dc) SRET(DDE(620)); if (s->locks) SRET(DDE(430)); if (s->gpu_new) srf_from_gpu(s);
    struct { u32 size; i32 w, h; u16 planes, bits; u32 comp, img; i32 x, y; u32 used, imp, pal[256]; } *bi = proc_alloc(sizeof *bi, true); u64 *bits = proc_alloc(16, true); if (!bi || !bits) SRET(E_OUTOFMEMORY); bi->size = 40; bi->w = (i32)s->w; bi->h = -(i32)s->h; bi->planes = 1; bi->bits = (u16)s->pf.bits; const u32 *pal = srf_pal(s);
    if (s->pf.bits < 8) { for (u32 k = 0; k < 1u << s->pf.bits; k++) bi->pal[k] = (pal ? pal_bgrx(pal[k]) : k * (0xffffffu / ((1u << s->pf.bits) - 1))) & 0xffffff; bi->used = 1u << s->pf.bits; } else if (s->pf.bits == 8) { for (int k = 0; k < 256; k++) bi->pal[k] = (pal ? pal_bgrx(pal[k]) : (u32)k * 0x10101) & 0xffffff; bi->used = 256; } else if (s->pf.bits != 24) { bi->comp = 3; bi->pal[0] = s->pf.r; bi->pal[1] = s->pf.g; bi->pal[2] = s->pf.b; }
    s->dc = GC("gdi32", "CreateCompatibleDC", 0); s->bmp = GC("gdi32", "CreateDIBSection", s->dc, (u64)bi, 0, (u64)bits, 0, 0); s->dib = (u8 *)bits[0]; proc_free(bi); proc_free(bits); if (!s->dc || !s->bmp || !s->dib) { s->dc = 0; SRET(DDE(586)); }
    u32 n = (s->w * s->pf.bits + 7) / 8, dp = (n + 3) & ~3u; for (u32 y = 0; y < s->h; y++) memcpy(s->dib + (size_t)dp * y, s->mem + (size_t)s->pitch * y, n); s->oldbmp = GC("gdi32", "SelectObject", s->dc, s->bmp); dc_note(s, true); *o = s->dc; SRET(0);
}
DR(s_reldc7) { SV; if (!s->dc || arg(c, 1) != s->dc) return DDE(586); SLOCK; GC("gdi32", "GdiFlush", 0); u32 n = (s->w * s->pf.bits + 7) / 8, dp = (n + 3) & ~3u; for (u32 y = 0; y < s->h; y++) memcpy(s->mem + (size_t)s->pitch * y, s->dib + (size_t)dp * y, n); GC("gdi32", "SelectObject", s->dc, s->oldbmp); GC("gdi32", "DeleteDC", s->dc); GC("gdi32", "DeleteObject", s->bmp); dc_note(s, false); s->dc = 0; s->dib = NULL; s->cpu_new = true; s->uniq++; if (s == d->primary) srf_show(s, true); SRET(0); }
DR(s_getpal) { SV; void **o = P(void *, 1); if (!o) return E_INVALIDARG; *o = NULL; if (!s->pal) return DDE(572); atomic_fetch_add(&s->pal->ref, 1); *o = &s->pal->i; return 0; }
DR(s_pf) { SV; if (!arg(c, 1)) return E_INVALIDARG; Pf f = s->pf; f.size = 32; memcpy(P(void, 1), &f, 32); return 0; }
DR(s_desc7) { SV; if (!arg(c, 1)) return E_INVALIDARG; srf_desc(s, P(void, 1), ver >= 3); return 0; }
DR(s_lock7) {
    SV; const Rect *r = P(Rect, 1); Desc *o = P(Desc, 2); u32 f = U32(3); if (!o || (o->size != 120 && o->size != 136)) return E_INVALIDARG; if (r && (r->l < 0 || r->t < 0 || r->r > (i32)s->w || r->b > (i32)s->h || r->r <= r->l || r->b <= r->t)) return E_INVALIDARG; SLOCK; if (s->dc || s->locks == COUNT(s->lock_r)) SRET(DDE(430)); Rect whole = { 0, 0, (i32)s->w, (i32)s->h }, want = r ? *r : whole;
    for (int k = 0; k < s->locks; k++) { Rect q = s->lock_r[k]; clip_rect(&q, want); if (q.r > q.l && q.b > q.t) SRET(DDE(430)); } s->lock_r[s->locks] = want; // nhiều ô cùng lúc được, miễn không chồng nhau
    if (s->gpu_new && !(f & 0x2000)) srf_from_gpu(s); s->gpu_new = false;
    srf_desc(s, o, ver >= 3); u32 bw = s->pf.flags & PF_FOURCC ? 4 : 1, by = bw == 4 ? s->pf.fourcc == FOURCC('D','X','T','1') ? 8 : 16 : s->pf.bits / 8; if (s->pf.bits < 8 && bw == 1) by = 0; o->mem = s->mem + (r ? (size_t)s->pitch * ((u32)r->t / bw) + (by ? (size_t)((u32)r->l / bw) * by : (size_t)(u32)r->l * s->pf.bits / 8) : 0); s->locks++; if (!(f & 0x10)) { s->cpu_new = true; s->uniq++; } SRET(0);
}
DR(s_unlock7) { SV; const Rect *r = ver >= 3 && s->locks > 1 ? P(Rect, 1) : NULL; SLOCK; if (!s->locks) SRET(DDE(584)); int k = s->locks - 1; if (r) for (int j = 0; j < s->locks; j++) if (!memcmp(&s->lock_r[j], r, sizeof *r)) k = j; s->lock_r[k] = s->lock_r[--s->locks]; if (!s->locks && s == d->primary) srf_show(s, true); SRET(0); }
DR(s_setclip) { SV; DClip *k = arg(c, 1) ? P(DIfc, 1)->o : NULL; SLOCK; if (k) atomic_fetch_add(&k->ref, 1); if (s->clip) clip_drop(s->clip); s->clip = k; SRET(0); }
DR(s_setpal) { SV; DPal *p = arg(c, 1) ? P(DIfc, 1)->o : NULL; if (!(s->pf.flags & PF_PAL)) return DDE(145); if (p && pal_len(p->caps) != 1u << s->pf.bits) return DDE(145); SLOCK; if (p) atomic_fetch_add(&p->ref, 1); if (s->pal) pal_drop(s->pal); s->pal = p; s->cpu_new = true; if (s == d->primary) { for (DSrf *q = s->next; q && q != s; q = q->next) { if (p) atomic_fetch_add(&p->ref, 1); if (q->pal) pal_drop(q->pal); q->pal = p; } srf_show(s, false); } SRET(0); }
DR(s_getdd) { SV; void **o = P(void *, 1); if (!o) return E_INVALIDARG; atomic_fetch_add(&d->ref, 1); *o = &d->i[ver >= 4 ? 3 : ver == 3 ? 2 : 0]; return 0; }
DR(s_setdesc) { SV; const Desc *q = P(Desc, 1); if (!q || !(q->flags & 0x800) || !q->mem) return E_INVALIDARG; if (s->pf.flags & PF_FOURCC) return E_NOTIMPL; u32 p = q->flags & 8 ? (u32)q->pitch : s->pitch; SLOCK; for (u32 y = 0; y < s->h; y++) memcpy(s->mem + (size_t)s->pitch * y, q->mem + (size_t)p * y, (s->w * s->pf.bits + 7) / 8); s->cpu_new = true; SRET(0); }
DR(s_uniq) { SV; if (!arg(c, 1)) return E_INVALIDARG; *P(u32, 1) = s->uniq + 1; return 0; }
DR(s_chuniq) { SV; s->uniq++; return 0; }
DR(s_prio) { if (!arg(c, 1)) return E_INVALIDARG; *P(u32, 1) = 0; return 0; }
#define BAG(fn) { SV; u64 keep_ = c->r[RCX]; c->r[RCX] = (u64)&s->bag; u64 r = fn(c); c->r[RCX] = keep_; return r == NOTFOUND ? DDE(255) : r == MOREDATA ? DDE(254) : r; }
DR(s_pset) BAG(r_priv_set) DR(s_pget) BAG(r_priv_get) DR(s_pfree) BAG(r_priv_free)
static const ApiFn v_srf[] = { s_qi, s_add, s_rel, s_attach, s_unsup, s_blt, s_unsup, s_bltfast, s_detach, s_enumatt, s_zero, s_flip, s_getatt, s_zero, s_caps, s_getclip, s_getck, s_getdc7, s_zero, s_notover, s_getpal, s_pf, s_desc7, p_init, s_zero, s_lock7, s_reldc7, s_zero, s_setclip, s_setck, s_notover, s_setpal, s_unlock7, s_notover, s_notover, s_notover,
    s_getdd, s_zero, s_zero, s_setdesc, s_pset, s_pget, s_pfree, s_uniq, s_chuniq, s_zero, s_prio, s_zero, s_prio };
_Static_assert(sizeof v_srf / sizeof *v_srf == SRF_N, "bảng IDirectDrawSurface7 lệch");

// ---- DirectDraw ----
static const ApiFn v_dd[]; static const u8 dd_len[4] = { 23, 24, 28, 30 };
static DDraw *dd_new(void) {
    DDraw *d = calloc(1, sizeof *d); if (!d) return NULL; static const char *const nm[4] = { "IDirectDraw", "IDirectDraw2", "IDirectDraw4", "IDirectDraw7" }; for (int k = 0; k < 4; k++) d->i[k] = (DIfc){ com_vtable(nm[k], v_dd, dd_len[k]), d };
    atomic_init(&d->ref, 1); pthread_mutexattr_t a; pthread_mutexattr_init(&a); pthread_mutexattr_settype(&a, PTHREAD_MUTEX_RECURSIVE); pthread_mutex_init(&d->mu, &a); pthread_mutexattr_destroy(&a); u32 m[4]; mode_now(m); d->mw = m[0]; d->mh = m[1]; d->mbpp = 32; ramp_plain(d); return d; }
static u32 dd_release(DDraw *d) { int n = atomic_fetch_sub(&d->ref, 1) - 1; if (!n) { pthread_mutex_destroy(&d->mu); free(d); } return (u32)n; }
#define DV OBJ(DDraw, d); int ver UN = (int)(P(DIfc, 0) - d->i)
DR(dd_qi) { DV; const Guid *g = P(Guid, 1); void **o = P(void *, 2); if (!o) return E_POINTER; *o = NULL; static const Guid *const id[4] = { &IID_DD1, &IID_DD2, &IID_DD4, &IID_DD7 }; int k = guid_eq(g, &IID_UNK) ? ver : -1; for (int j = 0; j < 4; j++) if (guid_eq(g, id[j])) k = j; if (guid_eq(g, &IID_D3D7)) return d7_iface(d, o); if (k < 0) return E_NOINTERFACE; atomic_fetch_add(&d->ref, 1); *o = &d->i[k]; return 0; }
DR(dd_add) { DV; return (u64)atomic_fetch_add(&d->ref, 1) + 1; }
DR(dd_rel) { DV; return dd_release(d); }
DR(dd_clip) { return clip_new(P(void *, 2)); }
DR(dd_pal) { DV; u32 f = U32(1); const u32 *e = P(u32, 2); void **o = P(void *, 3); if (!o || !e) return E_INVALIDARG; if (!(f & (1 | 4 | 0x100 | 0x200)) || f & 2) return f & 2 ? E_NOTIMPL : E_INVALIDARG; DPal *p = calloc(1, sizeof *p); if (!p) return E_OUTOFMEMORY; p->i = (DIfc){ com_vtable("IDirectDrawPalette", v_pal, COUNT(v_pal)), p }; atomic_init(&p->ref, 1); p->caps = f; p->dd = d; memcpy(p->e, e, 4 * (size_t)pal_len(f)); if (!(f & 0x40) && f & 4) { p->e[0] = 0; p->e[255] = 0xffffff; } *o = &p->i; return 0; }
static void link_up(DSrf *a, DSrf *b) { if (a->natt < 16) a->att[a->natt++] = b; }
DR(dd_mksrf) {
    DV; const u8 *in = P(u8, 1); void **o = P(void *, 2); if (!in || !o) return E_INVALIDARG; *o = NULL; if (!d->coop) return DDE(212); bool v2 = ver >= 2; Desc q; memset(&q, 0, sizeof q); u32 sz; memcpy(&sz, in, 4); u32 lim = v2 ? 136 : 120; memcpy(&q, in, sz && sz < lim ? sz : lim); if (!v2) q.caps[1] = q.caps[2] = q.caps[3] = 0;
    if (!(q.flags & 1)) return E_INVALIDARG; if (!(q.flags & 0x1000)) memset(&q.pf, 0, 32); int sv = v2 ? ver == 3 ? 4 : 3 : 0; SLOCK; Pf mode = pf_mode(d->mbpp); u32 cap = q.caps[0];
    if (cap & DC_PRIMARY) {
        if (q.flags & (2 | 4)) SRET(E_INVALIDARG); u32 n = q.flags & 0x20 ? q.backs : 0; if (n > 8) SRET(E_INVALIDARG); if (n && (!(cap & DC_FLIP) || !(cap & DC_COMPLEX))) SRET(DDE(100)); if (n && !(d->coop & 0x10)) SRET(DDE(225)); if (d->primary) SRET(DDE(564));
        u32 cp[4] = { (cap | DC_VISIBLE | DC_FRONT * (n != 0)) & ~(u32)DC_BACK, q.caps[1], 0, 0 }; DSrf *f = srf_new(d, d->mw, d->mh, &mode, cp); if (!f) SRET(DDE(380)); f->backs = n; DSrf *prev = f;
        for (u32 k = 0; k < n; k++) { u32 bc[4] = { (cap & ~(u32)(DC_PRIMARY | DC_VISIBLE | DC_FRONT)) | (k ? 0u : (u32)DC_BACK), 0, 0, 0 }; DSrf *b = srf_new(d, d->mw, d->mh, &mode, bc); if (!b) { srf_free(f); SRET(DDE(380)); } b->root = f; atomic_store(&b->ref, 0); prev->next = b; link_up(prev, b); prev = b; if (k) { /* gốc giữ mọi buffer để giải phóng, nhưng GetAttachedSurface(BACKBUFFER) phải trúng cái đầu */ f->att[f->natt++] = b; } }
        if (n) { prev->next = f; if (n > 1) link_up(prev, f); else link_up(prev, f); } d->primary = f; *o = &f->i[sv]; SRET(0);
    }
    u32 w = q.w, h = q.h; if (!(q.flags & 2) || !(q.flags & 4) || !w || !h) SRET(E_INVALIDARG); Pf pf = q.flags & 0x1000 ? q.pf : mode; pf.size = 32; u32 pc = cap;
    if (cap & DC_Z && !(q.flags & 0x1000)) { u32 z = q.flags & 0x40 ? q.mips : 16; pf = (Pf){ 32, PF_Z, 0, z, 0, z == 16 ? 0xffff : 0xffffff, 0, 0 }; }
    if (pf.flags & PF_FOURCC) { u32 cc = pf.fourcc; if (cc != FOURCC('D','X','T','1') && cc != FOURCC('D','X','T','2') && cc != FOURCC('D','X','T','3') && cc != FOURCC('D','X','T','4') && cc != FOURCC('D','X','T','5')) SRET(DDE(145)); } else if (pf.bits < 8 ? pf.flags & (PF_PAL4 | PF_PAL2 | PF_PAL1) ? pf.bits != 4 && pf.bits != 2 && pf.bits != 1 : true : pf.bits != 8 && pf.bits != 16 && pf.bits != 24 && pf.bits != 32) SRET(DDE(145));
    if ((cap & (DC_SYSMEM | DC_VIDMEM)) == (DC_SYSMEM | DC_VIDMEM) || (cap & DC_FLIP && !(cap & DC_COMPLEX))) SRET(DDE(100));
    if (!(pc & (DC_TEXTURE | DC_Z | DC_3D | DC_OVERLAY | DC_PLAIN | DC_ALPHA))) pc |= DC_PLAIN; if (pc & DC_OVERLAY) SRET(DDE(0x64)); u32 cp[4] = { pc, q.caps[1], 0, 0 }; if (q.caps[1] & 0x200) SRET(DDE(100)); // cube map của DX7: chưa làm
    u32 mips = 1, full = 1; for (u32 m = w > h ? w : h; m >> full; full++) { } if (pc & DC_MIPMAP) { mips = q.flags & 0x20000 && q.mips ? q.mips : pc & DC_COMPLEX ? full : 1; if (mips > full) SRET(E_INVALIDARG); }
    DSrf *f = srf_new(d, w, h, &pf, cp); if (!f) SRET(DDE(380)); f->mips = mips; f->stage = q.stage; for (int k = 0; k < 4; k++) { static const u32 fl[4] = { 0x2000, 0x4000, 0x8000, 0x10000 }; if (q.flags & fl[k]) { memcpy(f->ck[k], q.ck[k], 8); f->ck_on |= (u8)(1 << k); } }
    DSrf *prev = f; for (u32 l = 1; l < mips; l++) { DSrf *b = srf_new(d, dim(w, l), dim(h, l), &pf, cp); if (!b) { srf_free(f); SRET(DDE(380)); } b->mips = mips - l; b->root = prev; b->caps[1] |= 0; atomic_store(&b->ref, 0); prev->att[prev->natt++] = b; prev = b; }
    if (pc & DC_FLIP && q.flags & 0x20 && q.backs) { DSrf *pv = f; f->backs = q.backs; f->caps[0] |= DC_FRONT; for (u32 k = 0; k < q.backs && k < 8; k++) { u32 bc[4] = { (pc & ~(u32)DC_FRONT) | (k ? 0u : (u32)DC_BACK), 0, 0, 0 }; DSrf *b = srf_new(d, w, h, &pf, bc); if (!b) { srf_free(f); SRET(DDE(380)); } b->root = f; atomic_store(&b->ref, 0); pv->next = b; link_up(pv, b); if (k) link_up(f, b); pv = b; } pv->next = f; link_up(pv, f); }
    *o = &f->i[sv]; SRET(0);
}
DR(dd_dup) { DV; DSrf *a = srf_of(P(void, 1)); void **o = P(void *, 2); if (!a || !o) return E_INVALIDARG; if (a == d->primary) return DDE(0x23f); SLOCK; DSrf *s = srf_new(d, a->w, a->h, &a->pf, a->caps); if (!s) SRET(DDE(380)); memcpy(s->mem, a->mem, (size_t)a->pitch * (a->pf.flags & PF_FOURCC ? (a->h + 3) / 4 : a->h)); *o = &s->i[ver == 3 ? 4 : ver == 2 ? 3 : 0]; SRET(0); }
static void mode_desc(Desc *q, u32 w, u32 h, u32 bpp, bool v2) { memset(q, 0, sizeof *q); q->size = v2 ? 136 : 120; q->flags = 2 | 4 | 8 | 0x1000 | 0x40000; q->w = w; q->h = h; q->pitch = (i32)(w * bpp / 8); q->mips = 60; q->pf = pf_mode(bpp); }
DR(dd_enummodes) {
    DV; const Desc *want = P(Desc, 2); u64 ctx = arg(c, 3), fn = arg(c, 4); if (!fn) return E_INVALIDARG; static const u16 old[][2] = { { 320, 200 }, { 320, 240 }, { 400, 300 }, { 512, 384 }, { 640, 400 }, { 640, 480 } }; static const u8 bp[] = { 8, 16, 32 };
    for (int b = 0; b < 3; b++) for (int k = 0; k < COUNT(old) + 64; k++) { u32 m[4]; if (k < COUNT(old)) { m[0] = old[k][0]; m[1] = old[k][1]; } else { if (k - COUNT(old) >= mode_list(~0u, NULL)) break; mode_list((u32)(k - COUNT(old)), m); if (m[0] == 640 && m[1] == 480) continue; }
        if (want && ((want->flags & 4 && want->w != m[0]) || (want->flags & 2 && want->h != m[1]) || (want->flags & 0x1000 && want->pf.bits != bp[b]))) continue; Desc q; mode_desc(&q, m[0], m[1], bp[b], ver >= 2); if (!(u32)guest_call(c, fn, 2, (u64[]){ (u64)&q, ctx })) return 0; }
    return 0;
}
DR(dd_enumsrf) { DV; u32 f = U32(1); u64 ctx = arg(c, 3), fn = arg(c, 4); if (!fn) return E_INVALIDARG; if (!(f & 2)) return E_INVALIDARG; int v = ver == 3 ? 4 : ver == 2 ? 3 : 0; DSrf *l[256]; int n = 0; SLOCK; for (DSrf *s = d->all; s && n < 256; s = s->link) { atomic_fetch_add(&s->ref, 1); l[n++] = s; } pthread_mutex_unlock(&d->mu); int k = 0; for (; k < n; k++) { Desc q; memset(&q, 0, sizeof q); q.size = v >= 3 ? 136 : 120; srf_desc(l[k], &q, v >= 3); if (!(u32)guest_call(c, fn, 3, (u64[]){ (u64)&l[k]->i[v], (u64)&q, ctx })) { k++; break; } } for (; k < n; k++) srf_drop(l[k]); return 0; }
DR(dd_caps) {
    if (!arg(c, 1) && !arg(c, 2)) return E_INVALIDARG; for (int k = 1; k <= 2; k++) { u32 *o = P(u32, k), q[95] = { 0 }; if (!o) continue; u32 sz = o[0]; if (sz < 100 || sz > sizeof q || sz & 3) return E_INVALIDARG; // các đời DDCAPS dài khác nhau
        Dev *v = dev_get(); u32 mb = v ? (u32)v->gpu_memory_mb : 256; if (mb > 1024) mb = 1024; // nhiều game cũ hỏng khi thấy số quá lớn
        q[0] = sz; q[1] = 0x40 | 0x200 | (v ? 1u : 0) | 0x400000 | 0x4000000 | 0x8000000 | 0x80 | 0x200000 | 0x2000 | 0x10000000 | 0x20000000; q[2] = 0x8 | 0x20000 | 0x80000 | 0x20000000; q[3] = 0x200 | 0x1 | 0x400; q[4] = 0x800000 | 0x20 | 0x40 | 0x200 | 0x400 | 0x800000 | 0x1000000; q[6] = 4 | 0x40; q[14] = 0x400 | 0x200 | 0x100; q[15] = q[16] = mb << 20; q[25 + 6] = 1u << 12; u32 dc = DC_BACK | DC_COMPLEX | DC_FLIP | DC_FRONT | DC_PLAIN | 0x100 | DC_PRIMARY | DC_SYSMEM | DC_VIDMEM | DC_VISIBLE | (v ? DC_TEXTURE | DC_3D | DC_Z | DC_MIPMAP : 0) | DC_LOCAL; q[33] = dc; q[91] = dc; memcpy(o, q, sz < sizeof q ? sz : sizeof q); }
    return 0;
}
DR(dd_mode) { DV; if (!arg(c, 1)) return E_INVALIDARG; Desc q; mode_desc(&q, d->mw, d->mh, d->mbpp, ver >= 2); u32 sz = *P(u32, 1), lim = ver >= 2 ? 136 : 120; q.size = sz; memcpy(P(void, 1), &q, sz && sz < lim ? sz : lim); return 0; }
DR(dd_fourcc) { u32 *n = P(u32, 1), *o = P(u32, 2); if (!n) return E_INVALIDARG; static const u32 cc[5] = { FOURCC('D','X','T','1'), FOURCC('D','X','T','2'), FOURCC('D','X','T','3'), FOURCC('D','X','T','4'), FOURCC('D','X','T','5') }; if (o) memcpy(o, cc, 4 * (size_t)(*n < 5 ? *n : 5)); *n = 5; return 0; }
DR(dd_gdisrf) { DV; void **o = P(void *, 1); if (!o) return E_INVALIDARG; *o = NULL; if (!d->primary) return DDE(255); atomic_fetch_add(&d->primary->ref, 1); *o = &d->primary->i[ver == 3 ? 4 : ver == 2 ? 3 : 0]; return 0; }
DR(dd_hz) { if (!arg(c, 1)) return E_INVALIDARG; *P(u32, 1) = 60; return 0; }
DR(dd_scan) { if (!arg(c, 1)) return E_INVALIDARG; u32 o[2]; raster(o); *P(u32, 1) = o[1]; return o[0] ? DDE(0x219) : 0; }
DR(dd_vb) { if (!arg(c, 1)) return E_INVALIDARG; u32 o[2]; raster(o); *P(u32, 1) = o[0]; return 0; }
DR(dd_restore) { DV; SLOCK; u32 m[4]; mode_now(m); d->mw = m[0]; d->mh = m[1]; d->mbpp = 32; d->mode_set = false; SRET(0); }
DR(dd_coop) { DV; u64 w = arg(c, 1); u32 f = U32(2); if (!(f & (8 | 0x10)) && !(f & 0x180)) return E_INVALIDARG; if (f & 0x10 && !(f & 1)) return E_INVALIDARG; if ((f & 0x11 && !w) || (w && !GC("user32", "IsWindow", w))) return E_INVALIDARG; SLOCK; d->coop = f | 0x80000000u; if (w || f & 8) d->hwnd = w; SRET(0); }
DR(dd_setmode) { DV; u32 w = U32(1), h = U32(2), b = U32(3); if (!d->coop) return DDE(212); if (!w || !h || w > 8192 || h > 8192 || (b != 8 && b != 16 && b != 24 && b != 32)) return DDE(120); if (!mode_has(w, h)) return E_NOTIMPL; SLOCK; d->mw = w; d->mh = h; d->mbpp = b; d->mode_set = true; u64 wnd = d->hwnd; bool ex = d->coop & 0x10; pthread_mutex_unlock(&d->mu); if (ex && wnd) { GC("user32", "SetWindowLongPtrA", wnd, (u64)-16, 0x90000000u); GC("user32", "SetWindowPos", wnd, 0, 0, 0, w, h, 0x60); GC("user32", "PostMessageA", wnd, 0x7e, b, (u64)h << 16 | w); } return 0; }
DR(dd_wait) { u32 f = U32(1); if (f == 1 || f == 4) return vblank(); return E_NOTIMPL; }
DR(dd_mem) { Dev *v = dev_get(); u32 mb = v ? (u32)v->gpu_memory_mb : 256; if (mb > 1024) mb = 1024; if (arg(c, 2)) *P(u32, 2) = mb << 20; if (arg(c, 3)) *P(u32, 3) = mb << 20; return 0; }
DR(dd_fromdc) { DV; u64 dc = arg(c, 1); void **o = P(void *, 2); if (!o) return E_INVALIDARG; *o = NULL; SLOCK; for (DSrf *s = d->all; s; s = s->link) if (dc && s->dc == dc) { atomic_fetch_add(&s->ref, 1); *o = &s->i[ver == 3 ? 4 : 3]; SRET(0); } SRET(DDE(255)); }
DR(dd_ident) { DV; u8 *o = P(u8, 1); if (!o) return E_INVALIDARG; Dev *v = dev_get(); memset(o, 0, ver == 3 ? 1072 : 1064); const VigilGpuProfile *g = vigil_gpu_profile(); snprintf((char *)o, 512, "vigil7.dll"); snprintf((char *)o + 512, 512, "%s", g->name); u32 q[6] = { VIGIL_DISPLAY_VERSION_LOW, VIGIL_DISPLAY_VERSION_HIGH, g->vendor, g->device, 0, 0 }; memcpy(o + 1024, q, 24); if (v) memcpy(o + 1048, v->props.pipelineCacheUUID, 16); return 0; }
static const ApiFn v_dd[] = { dd_qi, dd_add, dd_rel, s_zero, dd_clip, dd_pal, dd_mksrf, dd_dup, dd_enummodes, dd_enumsrf, s_zero, dd_caps, dd_mode, dd_fourcc, dd_gdisrf, dd_hz, dd_scan, dd_vb, dd_init, dd_restore, dd_coop, dd_setmode, dd_wait, dd_mem, dd_fromdc, s_zero, s_zero, dd_ident, s_unsup, s_unsup };
_Static_assert(sizeof v_dd / sizeof *v_dd == 30, "bảng IDirectDraw7 lệch");
DR(f_DirectDrawCreate) { void **o = P(void *, 1); if (!o) return E_INVALIDARG; *o = NULL; if (arg(c, 2)) return 0x80040110u; DDraw *d = dd_new(); if (!d) return E_OUTOFMEMORY; *o = &d->i[0]; return 0; }
DR(f_DirectDrawCreateEx) { void **o = P(void *, 1); if (!o) return E_INVALIDARG; *o = NULL; if (!arg(c, 2) || !guid_eq(P(Guid, 2), &IID_DD7)) return E_INVALIDARG; DDraw *d = dd_new(); if (!d) return E_OUTOFMEMORY; *o = &d->i[3]; return 0; }
DR(f_DirectDrawCreateClipper) { return clip_new(P(void *, 1)); }
static u64 dd_enum(Cpu *c, bool wide, bool ex) { u64 fn = arg(c, 0), ctx = arg(c, 1); if (!fn) return E_INVALIDARG; u8 *t = proc_alloc(256, true); if (!t) return E_OUTOFMEMORY; const char *a = "Primary Display Driver", *b = "display"; for (int k = 0; a[k]; k++) if (wide) t[2 * k] = (u8)a[k]; else t[k] = (u8)a[k]; for (int k = 0; b[k]; k++) if (wide) t[128 + 2 * k] = (u8)b[k]; else t[128 + k] = (u8)b[k]; guest_call(c, fn, ex ? 5 : 4, (u64[]){ 0, (u64)t, (u64)t + 128, ctx, 0 }); proc_free(t); return 0; }
DR(f_DirectDrawEnumerateA) { return dd_enum(c, false, false); }
DR(f_DirectDrawEnumerateW) { return dd_enum(c, true, false); }
DR(f_DirectDrawEnumerateExA) { return dd_enum(c, false, true); }
DR(f_DirectDrawEnumerateExW) { return dd_enum(c, true, true); }
// CoCreateInstance: đối tượng chưa Initialize; engine cho gọi ngay các hàm khác nhưng Initialize lần đầu phải thành công
static const Guid CLSID_DD = { 0xD7B70EE0, 0x4340, 0x11CF, { 0xB0, 0x63, 0, 0x20, 0xAF, 0xC2, 0xCD, 0x35 } }, CLSID_DD7 = { 0x3c305196, 0x50db, 0x11d3, { 0x9c, 0xfe, 0, 0xc0, 0x4f, 0xd9, 0x30, 0xc5 } }, CLSID_DDClip = { 0x593817A0, 0x7DB3, 0x11CF, { 0xA2, 0xDE, 0, 0xAA, 0, 0xb9, 0x33, 0x56 } };
static u32 qi_drop(void *o, const Guid *iid, void **out) { u32 r = com_call(o, 0, 2, (u64[]){ (u64)iid, (u64)out }); com_call(o, 2, 0, NULL); return r; }
static u32 dd_make(const Guid *iid, void **out) { DDraw *d = dd_new(); if (!d) return E_OUTOFMEMORY; d->fresh = true; return qi_drop(&d->i[0], iid, out); }
static u32 clip_make(const Guid *iid, void **out) { void *k = NULL; u32 r = clip_new(&k); return r ? r : qi_drop(k, iid, out); }
static pthread_mutex_t dd_thread_mu; // khoá chung mà mã hỗ trợ cũ xin trước khi đụng tới DirectDraw
__attribute__((constructor)) static void dd_classes(void) { pthread_mutexattr_t a; pthread_mutexattr_init(&a); pthread_mutexattr_settype(&a, PTHREAD_MUTEX_RECURSIVE); pthread_mutex_init(&dd_thread_mu, &a); pthread_mutexattr_destroy(&a); com_register(&CLSID_DD, dd_make); com_register(&CLSID_DD7, dd_make); com_register(&CLSID_DDClip, clip_make); }
DR(f_DllGetClassObject) { const u64 a[5] = { arg(c, 0), 1, 0, arg(c, 1), arg(c, 2) }; return gcall("ole32", "CoGetClassObject", 5, a); }
DR(f_DllCanUnloadNow) { (void)c; return 1; }
DR(f_AcquireDDThreadLock) { (void)c; pthread_mutex_lock(&dd_thread_mu); return 0; }
DR(f_ReleaseDDThreadLock) { (void)c; pthread_mutex_unlock(&dd_thread_mu); return 0; }
DR(f_GetSurfaceFromDC) { u64 dc = arg(c, 0); void **o = P(void *, 1); if (!o) return E_INVALIDARG; *o = NULL; if (arg(c, 2)) *P(u64, 2) = 0; pthread_mutex_lock(&dc_mu); DSrf *s = dc_open; while (s && s->dc != dc) s = s->dc_next; if (s && dc) { atomic_fetch_add(&s->ref, 1); *o = &s->i[0]; if (arg(c, 2)) *P(u64, 2) = dc; } pthread_mutex_unlock(&dc_mu); return *o ? 0 : DDE(255); }
DR(f_nothing) { (void)c; return E_FAIL; }
const Api api_ddraw[] = {
    { "ddraw", "DllGetClassObject", f_DllGetClassObject, NULL }, { "ddraw", "DllCanUnloadNow", f_DllCanUnloadNow, NULL }, { "ddraw", "AcquireDDThreadLock", f_AcquireDDThreadLock, NULL }, { "ddraw", "ReleaseDDThreadLock", f_ReleaseDDThreadLock, NULL }, { "ddraw", "GetSurfaceFromDC", f_GetSurfaceFromDC, NULL }, { "ddraw", "GetDDSurfaceLocal", f_nothing, NULL }, { "ddraw", "D3DParseUnknownCommand", f_nothing, NULL },
    { "ddraw", "DirectDrawCreate", f_DirectDrawCreate, NULL }, { "ddraw", "DirectDrawCreateEx", f_DirectDrawCreateEx, NULL }, { "ddraw", "DirectDrawCreateClipper", f_DirectDrawCreateClipper, NULL }, { "ddraw", "DirectDrawEnumerateA", f_DirectDrawEnumerateA, NULL }, { "ddraw", "DirectDrawEnumerateW", f_DirectDrawEnumerateW, NULL },
    { "ddraw", "DirectDrawEnumerateExA", f_DirectDrawEnumerateExA, NULL }, { "ddraw", "DirectDrawEnumerateExW", f_DirectDrawEnumerateExW, NULL }, { 0 } };
// ======== Direct3D 7 ========
// Thiết bị là một Dev9 không có chuỗi hoán đổi, đeo bảng hàm của IDirect3DDevice7. Mặt ảnh có thêm bản trên GPU: cpu_new là CPU vừa ghi, gpu_new là GPU vừa vẽ.
ID(D3DDev7, 0xf5049e79, 0x4861, 0x11d2, 0xa4, 7, 0, 0xa0, 0xc9, 6, 0x29, 0xa8) ID(HAL7, 0x84E63dE0, 0x46AA, 0x11CF, 0x81, 0x6F, 0, 0, 0xC0, 0x20, 0x15, 0x6E) ID(TNL7, 0xf5049e78, 0x4861, 0x11d2, 0xa4, 7, 0, 0xa0, 0xc9, 6, 0x29, 0xa8) ID(VB7, 0xf5049e7d, 0x4861, 0x11d2, 0xa4, 7, 0, 0xa0, 0xc9, 6, 0x29, 0xa8)
static void srf_gone(DSrf *s) { if (!s->tex) return; Dev9 *d = s->tex->r.dev; lock(d); for (int k = 0; k < 8; k++) if (d->tex7[k] == s) { d->tex7[k] = NULL; set_ref(&d->st.tex[k], NULL); d->dirty |= DI_ALL; } if (d->rt7 == s) { d->rt7 = NULL; set_ref(&d->rt[0], NULL); } if (d->ds7 == s) { d->ds7 = NULL; set_ref(&d->ds, NULL); } unhold(s->tex); s->tex = NULL; unlock(d); }
static bool srf_from_gpu(DSrf *s) { s->gpu_new = false; if (!s->tex || s->tex->f->depth) return false; Dev9 *d = s->tex->r.dev; lock(d); bool ok = tex_read(s->tex, 0, s->mem, s->pitch, false); d->dirty |= DI_RT; unlock(d); return ok; }
static u32 pf_d3d(const Pf *f) {
    if (f->flags & PF_FOURCC) return f->fourcc; if (f->flags & PF_Z) return f->bits == 16 ? 80 : f->flags & PF_STENCIL ? 75 : 77; bool a = f->flags & PF_ALPHAPIXELS && f->a; if (f->flags & PF_PAL) return 21; if (f->flags & PF_LUM) return f->bits == 8 ? 50 : 51;
    if (f->bits == 32) return a ? 21 : 22; if (f->bits == 24) return 20; if (f->bits == 16) return f->g == 0x7e0 ? 23 : f->r == 0xf00 ? a ? 26 : 30 : a ? 25 : 24; return 0; }
static DSrf *mip_next(DSrf *s) { for (int k = 0; k < s->natt; k++) if (s->att[k]->root == s && s->att[k]->caps[0] & DC_MIPMAP) return s->att[k]; return NULL; }
static bool srf_tex(Dev9 *d, DSrf *s, u32 use) { // có bản GPU và đưa nội dung CPU mới nhất lên; gọi khi đã giữ khóa của cả hai bên
    bool soft = s->pf.flags & PF_PAL || s->ck_on & 8; if (s->tex && (s->tex->r.dev != d || (soft && !use && s->tex->f->d3d != 21))) { if (s->gpu_new) srf_from_gpu(s); if (s->tex->r.dev != d) return false; for (int k = 0; k < 8; k++) if (d->st.tex[k] == s->tex) set_ref(&d->st.tex[k], NULL); unhold(s->tex); s->tex = NULL; d->dirty |= DI_ALL; } // đổi kiểu bản GPU, vẫn gắn ở tầng cũ
    u32 lv = 0; for (DSrf *q = s; q; q = mip_next(q)) lv++; if (use) lv = 1; if (s->caps[0] & DC_3D) use = USE_RT;
    if (!s->tex) { u32 f = soft && !use ? 21 : pf_d3d(&s->pf); Tex *t; if (tex_new(d, s->caps[0] & DC_TEXTURE ? K_TEX : K_BARE, s->w, s->h, 1, lv, use, f, POOL_DEFAULT, 0, false, false, &t)) return false; s->tex = t; for (DSrf *q = s; q; q = mip_next(q)) q->cpu_new = true; }
    Tex *t = s->tex; u32 l = 0; for (DSrf *q = s; q && l < t->levels; q = mip_next(q), l++) if (q->cpu_new) {
        q->cpu_new = false; if (t->f->depth) { u32 v = px_get(q->mem, q->pf.bits / 8), m = q->pf.g ? q->pf.g : q->pf.bits == 16 ? 0xffff : 0xffffff; GView *w = surf_dsv(&t->subs[0]); int sh = __builtin_ctz(m); if (w) gfx_clear_depth(d->g, w, VK_IMAGE_ASPECT_DEPTH_BIT, (float)((v & m) >> sh) / (float)(m >> sh), 0, NULL, 0); d->dirty |= DI_RT; continue; } // ghi Z bằng CPU hầu như chỉ là xóa đều một giá trị
        Box b = { 0, 0, q->w, q->h, 0, 1 }; if (!soft || t->f->d3d != 21 || q->pf.flags & PF_FOURCC) { tex_put(t, 0, l, &b, q->mem, q->pitch, (size_t)q->pitch * q->h); continue; }
        u32 *px = malloc((size_t)q->w * q->h * 4); if (!px) return false; const u32 *pal = srf_pal(s); for (u32 y = 0; y < q->h; y++) for (u32 x = 0; x < q->w; x++) { u32 v = row_get(q->mem + (size_t)q->pitch * y, x, q->pf.bits), c = to_argb(&q->pf, pal, v); if (s->ck_on & 8 && keyed(v, s->ck[3])) c &= 0xffffff; px[(size_t)y * q->w + x] = c; } tex_put(t, 0, l, &b, (u8 *)px, q->w * 4, (size_t)q->w * 4 * q->h); free(px); // khóa màu thành alpha 0
    }
    return true;
}
static bool sync7(Dev9 *d) { // trước mỗi lệnh vẽ hay xóa
    if (!d->rt7 || !srf_tex(d, d->rt7, USE_RT)) return false; if (d->rt[0] != &d->rt7->tex->subs[0]) { set_ref(&d->rt[0], &d->rt7->tex->subs[0]); d->dirty |= DI_RT | DI_BLEND; } if (d->ds7 && srf_tex(d, d->ds7, USE_DS)) { if (d->ds != &d->ds7->tex->subs[0]) { set_ref(&d->ds, &d->ds7->tex->subs[0]); d->dirty |= DI_RT | DI_DEPTH; } } else if (d->ds) { set_ref(&d->ds, NULL); d->dirty |= DI_RT | DI_DEPTH; }
    bool key = false; for (int k = 0; k < 8; k++) { DSrf *q = d->tex7[k]; Tex *t = NULL; if (q) { if (q->gpu_new && q->ck_on & 8) srf_from_gpu(q); t = srf_tex(d, q, 0) ? q->tex : NULL; key |= q->ck_on & 8 && d->ck7; } if (d->st.tex[k] != t) { set_ref(&d->st.tex[k], t); d->tex_new |= 1u << k; d->dirty |= DI_TEX | DI_SHADER | DI_FF; } }
    u32 want = key ? 1 : d->at7; if (d->st.rs[15] != want) { d->st.rs[15] = want; d->dirty |= DI_SHADER; } if (key && !d->at7) { if (d->st.rs[24] || d->st.rs[25] != 5) { d->st.rs[24] = 0; d->st.rs[25] = 5; d->dirty |= DI_SHADER | DI_SYS; } } d->rt7->gpu_new = true; return true;
}
#define D7(name) static u32 name##_(Dev9 *d UN, Cpu *c UN); static u64 name(Cpu *c) { Dev9 *d = P(Dev9, 0); DDraw *w = d->dd7; pthread_mutex_lock(&w->mu); lock(d); u32 r = name##_(d, c); unlock(d); pthread_mutex_unlock(&w->mu); return r; } static u32 name##_(Dev9 *d UN, Cpu *c UN)
R(d7_qi) { Dev9 *d = P(Dev9, 0); void **o = P(void *, 2); const Guid *g = P(Guid, 1); if (!o) return E_POINTER; *o = NULL; if (!guid_eq(g, &IID_UNK) && !guid_eq(g, &IID_D3DDev7)) return E_NOINTERFACE; atomic_fetch_add(&d->ref, 1); *o = d; return 0; }
R(d7_rel) { Dev9 *d = P(Dev9, 0); DDraw *w = d->dd7; if (atomic_load(&d->ref) > 1) return dev_release(d); pthread_mutex_lock(&w->mu); DSrf *t = d->rt7, *z = d->ds7, *x[8]; memcpy(x, d->tex7, sizeof x); for (DSrf *s = w->all; s; s = s->link) if (s->tex && s->tex->r.dev == d) { if (s->gpu_new) srf_from_gpu(s); srf_gone(s); } u32 r = dev_release(d); if (t) srf_drop(t); if (z) srf_drop(z); for (int k = 0; k < 8; k++) if (x[k]) srf_drop(x[k]); pthread_mutex_unlock(&w->mu); dd_release(w); return r; }
static void desc7(u32 *o, const Guid *g, Dev *v) { u32 q[76]; caps_fill(v, 0, q); memset(o, 0, 236); o[0] = 0x10 | 0x20 | 0x40 | 0x80 | 0x100 | 0x200 | 0x400 | 0x800 | 0x2000 | 0x8000 | 1 | 2 | 4 | 8 | (guid_eq(g, &IID_TNL7) ? 0x80000 | 0x10000 : 0); for (int k = 0; k < 2; k++) { u32 *p = o + 1 + 14 * k; p[0] = 56; p[1] = 0x2 | 0x10 | 0x20 | 0x40; p[2] = q[9] | 0x40; p[3] = 0xff; p[4] = q[11]; p[5] = q[12]; p[6] = 0xff; p[7] = q[14]; p[8] = 1 | 4 | 8 | 0x10 | 0x80 | 0x400; p[9] = 0x3f | 0x3030700; p[10] = 0xff; p[11] = 0x1f; }
    o[29] = 0x400 | 0x100; o[30] = 0x400 | 0x200 | 0x100; o[31] = o[32] = 1; o[33] = o[34] = 4096; o[35] = 8192; o[36] = 4096; o[37] = 16; float f[4] = { -32768, -32768, 32768, 32768 }; memcpy(o + 38, f, 16); o[43] = 0xff; o[44] = 8 | 0x80000; o[45] = q[36]; u16 st[2] = { 8, 8 }; memcpy(o + 46, st, 4); o[47] = 8; f[0] = 1e10f; memcpy(o + 48, f, 4); memcpy(o + 49, g, 16); st[0] = 6; st[1] = 4; memcpy(o + 53, st, 4); o[54] = 0x1 | 0x2 | 0x8 | 0x10 | 0x20; }
D7(d7_caps) { if (!arg(c, 1)) return E_INVALIDARG; desc7(P(u32, 1), &IID_TNL7, d->v); return 0; }
static const Pf tex_pf[] = { { 32, PF_RGB | PF_ALPHAPIXELS, 0, 32, 0xff0000, 0xff00, 255, 0xff000000 }, { 32, PF_RGB, 0, 32, 0xff0000, 0xff00, 255, 0 }, { 32, PF_RGB, 0, 16, 0xf800, 0x7e0, 31, 0 }, { 32, PF_RGB | PF_ALPHAPIXELS, 0, 16, 0x7c00, 0x3e0, 31, 0x8000 }, { 32, PF_RGB | PF_ALPHAPIXELS, 0, 16, 0xf00, 0xf0, 15, 0xf000 }, { 32, PF_RGB | PF_PAL8, 0, 8, 0, 0, 0, 0 }, { 32, PF_FOURCC, FOURCC('D','X','T','1'), 0, 0, 0, 0, 0 }, { 32, PF_FOURCC, FOURCC('D','X','T','3'), 0, 0, 0, 0, 0 }, { 32, PF_FOURCC, FOURCC('D','X','T','5'), 0, 0, 0, 0, 0 } };
static const Pf z_pf[] = { { 32, PF_Z, 0, 16, 0, 0xffff, 0, 0 }, { 32, PF_Z, 0, 32, 0, 0xffffff, 0, 0 }, { 32, PF_Z | PF_STENCIL, 0, 32, 8, 0xffffff, 0xff000000, 0 } };
static u64 enum_pf(Cpu *c, const Pf *l, int n, u64 fn, u64 ctx) { if (!fn) return E_INVALIDARG; for (int k = 0; k < n; k++) { Pf f = l[k]; if (!(u32)guest_call(c, fn, 2, (u64[]){ (u64)&f, ctx })) break; } return 0; }
R(d7_enumtex) { return enum_pf(c, tex_pf, COUNT(tex_pf), arg(c, 1), arg(c, 2)); }
D7(d7_getd3d) { if (!arg(c, 1)) return E_INVALIDARG; DDraw *w = d->dd7; atomic_fetch_add(&w->ref, 1); *P(void *, 1) = &w->d3; return 0; }
static DSrf *z_of(DSrf *s) { for (int k = 0; k < s->natt; k++) if (s->att[k]->caps[0] & DC_Z) return s->att[k]; return NULL; }
static void set_rt7(Dev9 *d, DSrf *s) { DSrf *a = d->rt7, *b = d->ds7, *z = z_of(s); atomic_fetch_add(&s->ref, 1); if (z) atomic_fetch_add(&z->ref, 1); d->rt7 = s; d->ds7 = z; if (a) srf_drop(a); if (b) srf_drop(b); d->st.vp[0] = d->st.vp[1] = 0; d->st.vp[2] = s->w; d->st.vp[3] = s->h; d->dirty |= DI_ALL; }
D7(d7_setrt) { DSrf *s = srf_of(P(void, 1)); if (!s || !(s->caps[0] & DC_3D)) return DDE(100); set_rt7(d, s); return 0; }
D7(d7_getrt) { void **o = P(void *, 1); if (!o) return E_INVALIDARG; *o = &d->rt7->i[4]; atomic_fetch_add(&d->rt7->ref, 1); return 0; }
D7(d7_clear) { if (!sync7(d)) return DDE(450); return d_clear_(d, c); }
static u64 with(Cpu *c, int reg, u64 v, ApiFn fn) { u64 o = c->r[reg]; c->r[reg] = v; u64 r = fn(c); c->r[reg] = o; return r; }
static u32 mat7(u32 t) { return t == 1 ? 256 : t >= 4 && t <= 6 ? 253 + t : t; }
R(d7_setmat) { return with(c, RDX, mat7(U32(1)), d_setmat); }
R(d7_getmat) { return with(c, RDX, mat7(U32(1)), d_getmat); }
R(d7_mulmat) { return with(c, RDX, mat7(U32(1)), d_mulmat); }
R(d7_setrs) { Dev9 *d = P(Dev9, 0); u32 r = U32(1); if (r == 41) { d->ck7 = U32(2); return 0; } if (r == 15 && !d->rec) d->at7 = U32(2); if (r == 1 || r == 2 || r == 4 || r == 26 || r == 40 || r == 138 || (r >= 144 && r < 145)) return 0; return d8_setrs(c); }
R(d7_getrs) { Dev9 *d = P(Dev9, 0); u32 r = U32(1); if (r == 41 && arg(c, 2)) { *P(u32, 2) = d->ck7; return 0; } if (r == 15 && arg(c, 2)) { *P(u32, 2) = d->at7; return 0; } return d8_getrs(c); }
R(d7_settss) { u32 t = U32(2), v = U32(3); if (t == 12) { with(c, R8, 13, d8_settss); return with(c, R8, 14, d8_settss); } if (t == 18) return with(c, R9, v ? v - 1 : 0, d8_settss); if (t == 16) return with(c, R9, v == 5 ? 3 : v > 2 ? 2 : v, d8_settss); return d8_settss(c); } // MIPFILTER đời 7: 1 không, 2 điểm, 3 tuyến tính
R(d7_gettss) { u64 r = with(c, R8, U32(2) == 12 ? 13 : U32(2), d8_gettss); if (!r && U32(2) == 18) ++*P(u32, 3); return r; }
D7(d7_settex) { u32 k = U32(1); DSrf *s = srf_of(P(void, 2)); if (k >= 8) return E_INVALIDARG; if (s && !(s->caps[0] & DC_TEXTURE)) return DDE(100); if (s) atomic_fetch_add(&s->ref, 1); DSrf *o = d->tex7[k]; d->tex7[k] = s; if (!s) { set_ref(&d->st.tex[k], NULL); d->dirty |= DI_TEX | DI_SHADER | DI_FF; } if (o) srf_drop(o); return 0; }
D7(d7_gettex) { u32 k = U32(1); void **o = P(void *, 2); if (k >= 8 || !o) return E_INVALIDARG; *o = NULL; if (d->tex7[k]) { atomic_fetch_add(&d->tex7[k]->ref, 1); *o = &d->tex7[k]->i[4]; } return 0; }
static u32 prims7(u32 p, u32 n) { return p == 1 ? n : p == 2 ? n / 2 : p == 3 ? n ? n - 1 : 0 : p == 4 ? n / 3 : n > 2 ? n - 2 : 0; }
static u32 fvf_size(u32 f) { Elem e[20]; u32 st; fvf_decl(f, e, &st); return st; }
static u32 draw7(Dev9 *d, u32 prim, u32 fvf, const u8 *v, u32 n, const u16 *ix, u32 ni) { u32 cnt = prims7(prim, ix ? ni : n); if (!v || prim < 1 || prim > 6) return E_INVALIDARG; if (!cnt) return 0; if (!sync7(d)) return DDE(450); u32 e = fvf_use(d, fvf); if (e) return E_INVALIDARG; u32 st = fvf_size(fvf); return (ix ? draw_ixup(d, prim, 0, n, cnt, (const u8 *)ix, 101, v, st) : draw_up(d, prim, cnt, v, st)) ? E_INVALIDARG : 0; }
D7(d7_draw) { return draw7(d, U32(1), U32(2), P(u8, 3), U32(4), NULL, 0); }
D7(d7_drawix) { return arg(c, 5) ? draw7(d, U32(1), U32(2), P(u8, 3), U32(4), P(u16, 5), U32(6)) : E_INVALIDARG; }
static u8 *unstride(u32 fvf, const u64 *q, u32 n) { // D3DDRAWPRIMITIVESTRIDEDDATA: vị trí, pháp tuyến, màu, màu phụ, 8 tọa độ; mỗi mục {con trỏ, bước}
    Elem e[20]; u32 st; int m = fvf_decl(fvf, e, &st) - 1; if (n > 1u << 24) return NULL; u8 *o = calloc((size_t)n + 1, st ? st : 1); if (!o) return NULL;
    for (int k = 0; k < m; k++) { int j = e[k].usage == 0 || e[k].usage == 9 ? 0 : e[k].usage == 3 ? 1 : e[k].usage == 10 ? 2 + e[k].index : e[k].usage == 5 ? 4 + e[k].index : -1; if (j < 0 || !q[2 * j]) continue; const u8 *p = (const u8 *)q[2 * j]; u32 s = (u32)q[2 * j + 1], z = decl_size(e[k].type); for (u32 i = 0; i < n; i++) memcpy(o + (size_t)i * st + e[k].off, p + (size_t)i * s, z); } return o; }
D7(d7_drawst) { if (!arg(c, 3)) return E_INVALIDARG; u8 *v = unstride(U32(2), P(u64, 3), U32(4)); if (!v) return E_OUTOFMEMORY; u32 r = draw7(d, U32(1), U32(2), v, U32(4), NULL, 0); free(v); return r; }
D7(d7_drawixst) { if (!arg(c, 3) || !arg(c, 5)) return E_INVALIDARG; u8 *v = unstride(U32(2), P(u64, 3), U32(4)); if (!v) return E_OUTOFMEMORY; u32 r = draw7(d, U32(1), U32(2), v, U32(4), P(u16, 5), U32(6)); free(v); return r; }
typedef struct { DIfc i; _Atomic int ref; u32 caps, fvf, n, st; u8 *mem; } VB7;
D7(d7_drawvb) { VB7 *b = arg(c, 2) ? P(DIfc, 2)->o : NULL; u32 a = U32(3), n = U32(4); return b && a <= b->n && n <= b->n - a ? draw7(d, U32(1), b->fvf, b->mem + (size_t)a * b->st, n, NULL, 0) : E_INVALIDARG; }
D7(d7_drawixvb) { VB7 *b = arg(c, 2) ? P(DIfc, 2)->o : NULL; u32 a = U32(3), n = U32(4); return b && arg(c, 5) && a <= b->n && n <= b->n - a ? draw7(d, U32(1), b->fvf, b->mem + (size_t)a * b->st, n, P(u16, 5), U32(6)) : E_INVALIDARG; }
R(d7_sphere) { u32 n = U32(3), *o = P(u32, 5); if (!o) return E_INVALIDARG; memset(o, 0, 4 * (size_t)(n < 1u << 20 ? n : 0)); return 0; } // 0: thấy hết; chỉ làm chương trình vẽ thừa chứ không mất hình
R(d7_load) { DSrf *a = srf_of(P(void, 1)), *b = srf_of(P(void, 3)); const i32 *pt = P(i32, 2); const Rect *r = P(Rect, 4); if (!a || !b) return E_INVALIDARG; pthread_mutex_lock(&a->dd->mu); Rect s = r ? *r : (Rect){ 0, 0, (i32)b->w, (i32)b->h }; i32 x = pt ? pt[0] : 0, y = pt ? pt[1] : 0; u32 e = 0; while (b && b->w > a->w && !r) b = mip_next(b); if (!r && b) s = (Rect){ 0, 0, (i32)b->w, (i32)b->h };
    for (; a && b && !e; a = mip_next(a), b = mip_next(b)) { Rect q = { x, y, x + s.r - s.l, y + s.b - s.t }; BltOp o = { 0 }; e = blt(a, &q, b, &s, &o, false); s = (Rect){ s.l / 2, s.t / 2, s.r > 1 ? s.r / 2 : 1, s.b > 1 ? s.b / 2 : 1 }; x /= 2; y /= 2; } pthread_mutex_unlock(&srf_of(P(void, 1))->dd->mu); return e; }
static const ApiFn v7_dev[] = { d7_qi, d_add, d7_rel, d7_caps, d7_enumtex, d_begin, d_end, d7_getd3d, d7_setrt, d7_getrt, d7_clear, d7_setmat, d7_getmat, d_setvp, d7_mulmat, d_getvp, d_setmtl, d_getmtl, d_setlight, d_getlight, d7_setrs, d7_getrs, d_beginsb, d8_endsb, d_ok, d7_draw, d7_drawix, d_ok, d_getclipst, d7_drawst, d7_drawixst, d7_drawvb, d7_drawixvb, d7_sphere,
    d7_gettex, d7_settex, d7_gettss, d7_settss, d_validate, d8_applysb, d8_capsb, d8_delsb, d8_newsb, d7_load, d_lighton, d_getlighton, d_setclip, d_getclip, d8_info };
_Static_assert(sizeof v7_dev / sizeof *v7_dev == 49, "bảng IDirect3DDevice7 lệch");
// ---- vertex buffer ----
R(vb7_qi) { OBJ(VB7, b); void **o = P(void *, 2); if (!o) return E_POINTER; *o = NULL; if (!guid_eq(P(Guid, 1), &IID_UNK) && !guid_eq(P(Guid, 1), &IID_VB7)) return E_NOINTERFACE; atomic_fetch_add(&b->ref, 1); *o = &b->i; return 0; }
R(vb7_add) { OBJ(VB7, b); return (u64)atomic_fetch_add(&b->ref, 1) + 1; }
R(vb7_rel) { OBJ(VB7, b); int n = atomic_fetch_sub(&b->ref, 1) - 1; if (!n) { proc_free(b->mem); free(b); } return (u64)n; }
R(vb7_lock) { OBJ(VB7, b); if (!arg(c, 2)) return E_INVALIDARG; *P(void *, 2) = b->mem; if (arg(c, 3)) *P(u32, 3) = b->n * b->st; return 0; }
R(vb7_desc) { OBJ(VB7, b); u32 *o = P(u32, 1); if (!o) return E_INVALIDARG; o[1] = b->caps; o[2] = b->fvf; o[3] = b->n; return 0; }
static const ApiFn v7_vb[] = { vb7_qi, vb7_add, vb7_rel, vb7_lock, s_zero, s_unsup, vb7_desc, s_zero, s_unsup };
// ---- IDirect3D7 ----
#define D3 OBJ(DDraw, w)
R(d37_qi) { D3; const Guid *g = P(Guid, 1); void **o = P(void *, 2); if (!o) return E_POINTER; *o = NULL; if (guid_eq(g, &IID_D3D7) || guid_eq(g, &IID_UNK)) *o = &w->d3; else { static const Guid *const id[4] = { &IID_DD1, &IID_DD2, &IID_DD4, &IID_DD7 }; for (int k = 0; k < 4; k++) if (guid_eq(g, id[k])) *o = &w->i[k]; } if (!*o) return E_NOINTERFACE; atomic_fetch_add(&w->ref, 1); return 0; }
R(d37_add) { D3; return (u64)atomic_fetch_add(&w->ref, 1) + 1; }
R(d37_rel) { D3; return dd_release(w); }
R(d37_enum) { u64 fn = arg(c, 1), ctx = arg(c, 2); Dev *v = dev_get(); if (!fn) return E_INVALIDARG; if (!v) return 0; static const Guid *const g[2] = { &IID_HAL7, &IID_TNL7 }; static const char *const nm[2] = { "Direct3D HAL", "Direct3D T&L HAL" }; char *t = proc_alloc(512, true); if (!t) return E_OUTOFMEMORY; for (int k = 0; k < 2; k++) { u32 q[59]; desc7(q, g[k], v); snprintf(t, 256, "Vigil %s", nm[k]); snprintf(t + 256, 256, "%s", nm[k]); if (!(u32)guest_call(c, fn, 4, (u64[]){ (u64)t, (u64)t + 256, (u64)q, ctx })) break; } proc_free(t); return 0; }
R(d37_dev) {
    D3; DSrf *s = srf_of(P(void, 2)); void **o = P(void *, 3); if (!o || !s) return E_INVALIDARG; *o = NULL; if (!(s->caps[0] & DC_3D)) return DDE(100); Dev *v = dev_get(); if (!v) return DDE(170); if (s->pf.bits < 16) return DDE(145); Dev9 *d = calloc(1, sizeof *d); D3D *root = calloc(1, sizeof *root); if (!d || !root) { free(d); free(root); return E_OUTOFMEMORY; }
    atomic_init(&root->ref, 1); atomic_init(&d->ref, 1); d->v = v; d->d8 = true; d->d3d = root; d->dd7 = w; d->vt = com_vtable("IDirect3DDevice7", v7_dev, COUNT(v7_dev)); pthread_mutexattr_t a; pthread_mutexattr_init(&a); pthread_mutexattr_settype(&a, PTHREAD_MUTEX_RECURSIVE); pthread_mutex_init(&d->mu, &a); pthread_mutexattr_destroy(&a); d->g = gfx_new(v); if (!d->g) { free(d); free(root); return E_OUTOFMEMORY; }
    pthread_mutex_lock(&w->mu); st_defaults(&d->st, z_of(s) != NULL, s->w, s->h); d->st.rs[26] = 0; vsc_all(d); set_rt7(d, s); atomic_fetch_add(&w->ref, 1); pthread_mutex_unlock(&w->mu); *o = d; return 0;
}
R(d37_vb) { const u32 *q = P(u32, 1); void **o = P(void *, 2); if (!q || !o) return E_INVALIDARG; *o = NULL; u32 st = fvf_size(q[2]); if (!st || !q[3] || q[3] > 1u << 24) return E_INVALIDARG; VB7 *b = calloc(1, sizeof *b); if (!b) return E_OUTOFMEMORY; b->mem = proc_alloc((size_t)st * q[3], true); if (!b->mem) { free(b); return E_OUTOFMEMORY; } b->i = (DIfc){ com_vtable("IDirect3DVertexBuffer7", v7_vb, COUNT(v7_vb)), b }; atomic_init(&b->ref, 1); b->caps = q[1]; b->fvf = q[2]; b->n = q[3]; b->st = st; *o = &b->i; return 0; }
R(d37_zfmt) { return enum_pf(c, z_pf, COUNT(z_pf), arg(c, 2), arg(c, 3)); }
static const ApiFn v7_d3d[] = { d37_qi, d37_add, d37_rel, d37_enum, d37_dev, d37_vb, d37_zfmt, s_zero };
static u32 d7_iface(DDraw *w, void **o) { w->d3 = (DIfc){ com_vtable("IDirect3D7", v7_d3d, COUNT(v7_d3d)), w }; atomic_fetch_add(&w->ref, 1); *o = &w->d3; return 0; }
static u32 d7_from_surface(DSrf *s, const Guid *g, void **o) { (void)s; (void)g; (void)o; return E_NOINTERFACE; } // IDirect3DDevice, IDirect3DTexture của đời 5, 6: chưa viết
#endif
