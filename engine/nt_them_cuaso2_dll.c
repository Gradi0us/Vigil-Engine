// Những DLL trước đây chưa có bảng nào: dcomp, oleacc, uiautomationcore, riched20, msftedit, oledlg, mscoree, hlink, shdocvw, ieframe, gamingtcui.
#define _GNU_SOURCE
#include "nt_them_cuaso2.h"
#include "nt_wow.h" // wow_library, wow_proc cho chương trình 32 bit
u64 dxgi_chain_window(void *swapchain) __attribute__((weak)); // nt_dxgi.c: cửa sổ ẩn đứng sau chuỗi khung kiểu Composition

// ======== dcomp: cây hình trỏ tới chuỗi khung. Commit đưa cửa sổ ẩn của từng chuỗi khung vào làm con của cửa sổ đích, đúng chỗ, đúng thứ tự ========
typedef struct Visual { Ob o; float x, y, m[6]; void *content; struct Visual **kid; int kids; bool shown; } Visual;
typedef struct Target { Ob o; struct Target *next; u64 hwnd; Visual *root; } Target;
typedef struct { Ob o; float v[16]; } Prop;                                                   // phép dời, co, xoay, cắt: giữ số, trả S_OK
static Target *targets; static pthread_mutex_t dc_mu = PTHREAD_MUTEX_INITIALIZER;
static const Guid ID_VIS[] = { { 0x4d93059d, 0x097b, 0x4651, { 0x9a, 0x60, 0xf0, 0xf2, 0x51, 0x16, 0xe2, 0xf3 } }, { 0xe8de1639, 0x4331, 0x4b26, { 0xbc, 0x5f, 0x6a, 0x32, 0x1d, 0x34, 0x7a, 0x85 } } },
    ID_TGT[] = { { 0xeacdd04c, 0x117e, 0x4e17, { 0x88, 0xf4, 0xd1, 0xb1, 0x2b, 0x0e, 0x3d, 0x89 } } }, ID_DEV1 = { 0xc37ea93a, 0xe7aa, 0x450d, { 0xb1, 0x6f, 0x97, 0x46, 0xcb, 0x04, 0x07, 0xf3 } },
    ID_DEV2[] = { { 0x75f6468d, 0x1b8e, 0x447c, { 0x9b, 0xc6, 0x75, 0xfe, 0xa8, 0x0b, 0x5b, 0x25 } }, { 0x5f4633fe, 0x1e08, 0x4cb8, { 0x8c, 0x75, 0xce, 0x24, 0x33, 0x3f, 0x56, 0x02 } } },
    ID_PROP[] = { { 0xec81b08f, 0xbfcb, 0x4e8d, { 0xb1, 0x93, 0xa9, 0x15, 0x58, 0x79, 0x99, 0xe8 } }, { 0x71185722, 0x246b, 0x41f2, { 0xaa, 0xd1, 0x04, 0x43, 0xf7, 0xf4, 0xbf, 0xc2 } }, { 0xfd55faa7, 0x37e0, 0x4c20, { 0x95, 0xd2, 0x9b, 0xe4, 0x5b, 0xc3, 0x3f, 0x55 } }, { 0x64ac3703, 0x9d3f, 0x45ec, { 0xa1, 0x09, 0x7c, 0xac, 0x0e, 0x7a, 0x13, 0xa7 } } };
M(dc, ok) { return 0; }
static void vis_fin(void *p) { Visual *v = p; com_release(v->content); for (int i = 0; i < v->kids; i++) ob_put(v->kid[i]); free(v->kid); }
M(vis, x) { P(Visual, 0)->x = argf(c, 1); return 0; }
M(vis, y) { P(Visual, 0)->y = argf(c, 1); return 0; }
M(vis, matrix) { if (!P(float, 1)) return E_INVALIDARG; memcpy(P(Visual, 0)->m, P(float, 1), 24); return 0; }
M(vis, content) { Visual *v = P(Visual, 0); void *n = P(void, 1); com_addref(n); com_release(v->content); v->content = n; return 0; }
M(vis, add) { // (con, chèn phía trên, mốc)
    Visual *v = P(Visual, 0), *k = P(Visual, 1), *ref = P(Visual, 3); if (!k || k == v) return E_INVALIDARG;
    pthread_mutex_lock(&dc_mu); int at = U32(2) ? v->kids : 0; if (ref) { for (at = 0; at < v->kids && v->kid[at] != ref; at++) {} if (at == v->kids) { pthread_mutex_unlock(&dc_mu); return E_INVALIDARG; } at += U32(2) != 0; }
    Visual **n = realloc(v->kid, sizeof *n * (size_t)(v->kids + 1)); if (!n) { pthread_mutex_unlock(&dc_mu); return E_OUTOFMEMORY; }
    v->kid = n; memmove(n + at + 1, n + at, sizeof *n * (size_t)(v->kids - at)); n[at] = ob_keep(k); v->kids++; pthread_mutex_unlock(&dc_mu); return 0;
}
M(vis, remove) { Visual *v = P(Visual, 0), *k = P(Visual, 1), *gone = NULL; pthread_mutex_lock(&dc_mu); for (int i = 0; i < v->kids; i++) if (v->kid[i] == k) { gone = k; memmove(v->kid + i, v->kid + i + 1, sizeof *v->kid * (size_t)(v->kids - i - 1)); v->kids--; break; } pthread_mutex_unlock(&dc_mu); if (!gone) return E_INVALIDARG; ob_put(gone); return 0; }
M(vis, clear) { Visual *v = P(Visual, 0); for (int i = 0; i < v->kids; i++) ob_put(v->kid[i]); v->kids = 0; return 0; }
static const ApiFn vt_vis[] = { o_QueryInterface, o_AddRef, o_Release, dc_ok, vis_x, dc_ok, vis_y, dc_ok, vis_matrix, dc_ok, dc_ok, dc_ok, dc_ok, dc_ok, dc_ok, vis_content, vis_add, vis_remove, vis_clear, dc_ok, dc_ok, dc_ok };
M(tgt, root) { Target *t = P(Target, 0); Visual *n = P(Visual, 1); ob_keep(n); ob_put(t->root); t->root = n; return 0; }
static void tgt_fin(void *p) { Target *t = p; pthread_mutex_lock(&dc_mu); for (Target **q = &targets; *q; q = &(*q)->next) if (*q == t) { *q = t->next; break; } pthread_mutex_unlock(&dc_mu); ob_put(t->root); }
static const ApiFn vt_tgt[] = { o_QueryInterface, o_AddRef, o_Release, tgt_root };
// Mặt vẽ riêng: chương trình vẽ vào một ảnh D3D11 giữ nguyên nội dung; EndDraw chép sang khung sau của một chuỗi khung Composition, Commit mới đưa ra màn.
typedef struct DcSurf { Ob o; struct DcSurf *next; void *d3d, *cx, *tex, *chain; u32 w, h, fmt, alpha; bool drawing, dirty; } DcSurf;
typedef struct { Ob o; void *d3d; } Dev;                              // d3d: ID3D11Device đứng sau thiết bị vẽ mà chương trình đưa, có thể NULL
static DcSurf *surfs;                                                   // cùng khoá dc_mu
static const Guid ID_D3D11 = { 0xdb6f6ddb, 0xac77, 0x4e88, { 0x82, 0x53, 0x81, 0x9d, 0xf9, 0xbb, 0xf1, 0x40 } }, ID_DXGIDEV = { 0x54ec77fa, 0x1377, 0x44e6, { 0x8c, 0x32, 0x88, 0xfd, 0x5f, 0x44, 0xc8, 0x4c } },
    ID_FAC2 = { 0x50c83a1c, 0xe072, 0x4c48, { 0x87, 0xb0, 0x36, 0x30, 0xfa, 0x36, 0xa6, 0xd0 } }, ID_TEX2D = { 0x6f15aaf2, 0xd208, 0x4e89, { 0x9a, 0xb4, 0x48, 0x95, 0x35, 0xd3, 0x4f, 0x9c } },
    ID_SURF[] = { { 0xbb8a4953, 0x2c99, 0x4f5a, { 0x96, 0xf5, 0x48, 0x19, 0x02, 0x7f, 0xa3, 0xac } }, { 0xae471c51, 0x5f53, 0x4a24, { 0x8d, 0x3e, 0xd0, 0xc3, 0x9c, 0x30, 0xb3, 0xf0 } } }, ID_SFAC = { 0xe334bc12, 0x3937, 0x4e02, { 0x85, 0xeb, 0xfc, 0xf4, 0xeb, 0x30, 0xd2, 0xc8 } };
static void dcs_drop(DcSurf *f) { com_release(f->tex); com_release(f->chain); f->tex = f->chain = NULL; }
static u32 dcs_make(DcSurf *f) { // ảnh giữ nội dung và chuỗi khung cùng cỡ
    void *dev = NULL, *ad = NULL, *fac = NULL; u32 r = com_qi(f->d3d, &ID_DXGIDEV, &dev);
    const u32 td[11] = { f->w, f->h, 1, 1, f->fmt, 1, 0, 0, 0x28, 0, 0 }, sd[12] = { f->w, f->h, f->fmt, 0, 1, 0, 0x20, 2, 0, 3, f->alpha, 0 };
    const u64 t[3] = { (u64)td, 0, (u64)&f->tex }, a[1] = { (u64)&ad }, g[2] = { (u64)&ID_FAC2, (u64)&fac }, k[4] = { (u64)f->d3d, (u64)sd, 0, (u64)&f->chain };
    if (!(r >> 31)) r = com_call(f->d3d, 5, 3, t);
    if (!(r >> 31)) r = com_call(dev, 7, 1, a);
    if (!(r >> 31)) r = com_call(ad, 6, 2, g);
    if (!(r >> 31)) r = com_call(fac, 24, 4, k);
    com_release(fac); com_release(ad); com_release(dev);
    if (r >> 31) dcs_drop(f);
    return r;
}
static void dcs_fin(void *p) { DcSurf *f = p; pthread_mutex_lock(&dc_mu); for (DcSurf **q = &surfs; *q; q = &(*q)->next) if (*q == f) { *q = f->next; break; } pthread_mutex_unlock(&dc_mu); dcs_drop(f); com_release(f->cx); com_release(f->d3d); }
M(srf, BeginDraw) { // (khung vẽ, iid, ra, lệch)
    DcSurf *f = P(DcSurf, 0); const i32 *r = P(i32, 1); if (!P(void *, 3) || !P(Guid, 2) || !P(i32, 4)) return E_INVALIDARG; *P(void *, 3) = NULL;
    if (r && (r[0] < 0 || r[1] < 0 || r[2] > (i64)f->w || r[3] > (i64)f->h || r[0] >= r[2] || r[1] >= r[3])) return E_INVALIDARG;
    if (f->drawing) return 0x88980801u;                               // DCOMPOSITION_ERROR_SURFACE_BEING_RENDERED
    if (!f->tex) { const u32 e = dcs_make(f); if (e >> 31) return e; }
    const u32 e = com_qi(f->tex, P(Guid, 2), P(void *, 3)); if (e >> 31) return e;
    P(i32, 4)[0] = P(i32, 4)[1] = 0; f->drawing = true; return 0;
}
M(srf, EndDraw) {
    DcSurf *f = P(DcSurf, 0); void *back = NULL; if (!f->drawing) return 0x88980802u; // DCOMPOSITION_ERROR_SURFACE_NOT_BEING_RENDERED
    f->drawing = false; const u64 a[3] = { 0, (u64)&ID_TEX2D, (u64)&back }; const u32 r = com_call(f->chain, 9, 3, a); if (r >> 31) return r;
    const u64 k[2] = { (u64)back, (u64)f->tex }; com_call(f->cx, 47, 2, k); com_release(back); f->dirty = true; return 0;
}
M(srf, SuspendDraw) { return P(DcSurf, 0)->drawing ? 0 : 0x88980802u; }
M(srf, Scroll) { return E_NOTIMPL; }
M(srf, Resize) { DcSurf *f = P(DcSurf, 0); if (f->drawing) return 0x88980801u; if (!U32(1) || !U32(2) || U32(1) > 16384 || U32(2) > 16384) return E_INVALIDARG; if (f->w != U32(1) || f->h != U32(2)) dcs_drop(f), f->w = U32(1), f->h = U32(2), f->dirty = false; return 0; }
static const ApiFn vt_srf[] = { o_QueryInterface, o_AddRef, o_Release, srf_BeginDraw, srf_EndDraw, srf_SuspendDraw, srf_SuspendDraw, srf_Scroll, srf_Resize, dc_ok };
static u32 dcs_new(void *d3d, u32 w, u32 h, u32 fmt, u32 alpha, int kinds, void **out) {
    if (!out) return E_INVALIDARG;
    *out = NULL; if (!d3d) return 0x887A0004u;                        // DXGI_ERROR_UNSUPPORTED: thiết bị vẽ không phải D3D11 (Direct2D chưa vẽ được vào mặt này)
    if (!w || !h || w > 16384 || h > 16384 || alpha > 3 || (fmt != 87 && fmt != 28 && fmt != 10)) return E_INVALIDARG; // BGRA8, RGBA8, RGBA16F
    DcSurf *f = ob_new(sizeof *f, VT(srf, "IDCompositionVirtualSurface"), ID_SURF, kinds, dcs_fin); if (!f) return E_OUTOFMEMORY;
    f->d3d = com_addref(d3d); f->w = w; f->h = h; f->fmt = fmt; f->alpha = alpha == 1 ? 1 : 3; const u64 a[1] = { (u64)&f->cx }; com_call(d3d, 40, 1, a);
    pthread_mutex_lock(&dc_mu); f->next = surfs; surfs = f; pthread_mutex_unlock(&dc_mu); *out = f; return 0;
}
static void dcs_flush(void) { DcSurf *l[64]; int n = 0; pthread_mutex_lock(&dc_mu); for (DcSurf *f = surfs; f && n < 64; f = f->next) if (f->dirty) f->dirty = false, l[n++] = ob_keep(f); pthread_mutex_unlock(&dc_mu); while (n--) { const u64 a[2] = { 0, 0 }; com_call(l[n]->chain, 8, 2, a); ob_put(l[n]); } }
static void dev_fin(void *p) { com_release(((Dev *)p)->d3d); }
static void *d3d_of(void *u) { void *d = NULL; return u && !(com_qi(u, &ID_D3D11, &d) >> 31) ? d : NULL; }
M(dev, surface) { return dcs_new(P(Dev, 0)->d3d, U32(1), U32(2), U32(3), U32(4), 1, P(void *, 5)); }
M(dev, vsurface) { return dcs_new(P(Dev, 0)->d3d, U32(1), U32(2), U32(3), U32(4), 2, P(void *, 5)); }
static const ApiFn vt_sfac[] = { o_QueryInterface, o_AddRef, o_Release, dev_surface, dev_vsurface };
M(dev, factory) { OUT(2); if (!arg(c, 1)) return E_INVALIDARG; Dev *d = ob_new(sizeof *d, VT(sfac, "IDCompositionSurfaceFactory"), &ID_SFAC, 1, dev_fin); if (d) d->d3d = d3d_of(P(void, 1)); GIVE(d); }
static u64 chain_hwnd(void *sc) {
    if (*(u64 *)sc == VT(srf, "IDCompositionVirtualSurface") && !(sc = ((DcSurf *)sc)->chain)) return 0;
     u64 h = 0; if (dxgi_chain_window) return dxgi_chain_window(sc); static const Guid sc1 = { 0x790a45f7, 0x0d42, 0x4876, { 0x98, 0x3a, 0x0a, 0x55, 0xcf, 0xe6, 0xf4, 0xaa } }; void *s = NULL; if (com_qi(sc, &sc1, &s) || !s) return 0; const u64 a[1] = { (u64)&h }; if (com_call(s, 19, 1, a)) h = 0; com_release(s); return h; }
static void vis_place(u64 host, Visual *v, float x, float y, int deep) { // từ dưới lên: hình cha trước, con sau
    x += v->x + v->m[4]; y += v->y + v->m[5];
    const u64 h = v->content ? chain_hwnd(v->content) : 0;
    if (h && h != host) {
        const bool attaching = U32W("GetParent", h) != host;
        if (attaching) { U32W("SetWindowLongPtrW", h, (u64)-16, 0x48000000u); U32W("SetParent", h, host); } // WS_CHILD | WS_DISABLED: chuột vẫn về cửa sổ đích
        U32W("SetWindowPos", h, 0, (u64)(i64)lrintf(x), (u64)(i64)lrintf(y), 0, 0, 0x51); // HWND_TOP, giữ cỡ, không giành tiêu điểm, hiện ra
        if (attaching) history_graphics("dcomp_attach", U32W("GetParent", h) == host ? 0 : 1);
        extern void gui_composition_commit(u64) __attribute__((weak));
        if (gui_composition_commit && attaching && U32W("GetParent", h) == host) gui_composition_commit(h);
    }
    if (deep < 32) for (int i = 0; i < v->kids; i++) vis_place(host, v->kid[i], x, y, deep + 1);
}
M(dev, Commit) { Target *l[64]; int n = 0; pthread_mutex_lock(&dc_mu); for (Target *t = targets; t && n < 64; t = t->next) if (t->root) l[n++] = ob_keep(t); pthread_mutex_unlock(&dc_mu); while (n--) { vis_place(l[n]->hwnd, l[n]->root, 0, 0, 0); ob_put(l[n]); } dcs_flush(); return 0; }
M(dev, stats) { u64 *s = P(u64, 1); if (!s) return E_INVALIDARG; u64 f = 0, now = 0; WIN("kernel32", "QueryPerformanceFrequency", (u64)&f); WIN("kernel32", "QueryPerformanceCounter", (u64)&now); s[0] = now; ((u32 *)s)[2] = 60; ((u32 *)s)[3] = 1; s[2] = now; s[3] = f; s[4] = now + f / 60; return 0; }
static u32 tgt_new(u64 hwnd, void **out) { if (!out) return E_INVALIDARG; *out = NULL; if (!U32W("IsWindow", hwnd)) return E_INVALIDARG; pthread_mutex_lock(&dc_mu); for (Target *t = targets; t; t = t->next) if (t->hwnd == hwnd) { pthread_mutex_unlock(&dc_mu); return 0x88980800u; } pthread_mutex_unlock(&dc_mu); // DCOMPOSITION_ERROR_WINDOW_ALREADY_COMPOSED
    Target *t = ob_new(sizeof *t, VT(tgt, "IDCompositionTarget"), ID_TGT, 1, tgt_fin); if (!t) return E_OUTOFMEMORY; t->hwnd = hwnd; pthread_mutex_lock(&dc_mu); t->next = targets; targets = t; pthread_mutex_unlock(&dc_mu); *out = t; return 0; }
M(dev, target) { return tgt_new(arg(c, 1), P(void *, 3)); }
M(dev, visual) { OUT(1); Visual *v = ob_new(sizeof *v, VT(vis, "IDCompositionVisual2"), ID_VIS, 2, vis_fin); if (v) v->m[0] = v->m[3] = 1; GIVE(v); }
M(dev, no1) { if (P(u64, 1)) *P(u64, 1) = 0; return E_NOTIMPL; }
M(dev, no2) { if (P(u64, 2)) *P(u64, 2) = 0; return E_NOTIMPL; }
static const ApiFn vt_prop[] = { o_QueryInterface, o_AddRef, o_Release, dc_ok, dc_ok, dc_ok, dc_ok, dc_ok, dc_ok, dc_ok, dc_ok, dc_ok, dc_ok, dc_ok, dc_ok, dc_ok, dc_ok, dc_ok, dc_ok, dc_ok, dc_ok, dc_ok, dc_ok, dc_ok, dc_ok, dc_ok, dc_ok };
M(dev, prop) { OUT(1); GIVE(ob_new(sizeof(Prop), VT(prop, "IDCompositionEffect"), ID_PROP, 4, NULL)); }
M(dev, group) { OUT(3); GIVE(ob_new(sizeof(Prop), VT(prop, "IDCompositionEffect"), ID_PROP, 4, NULL)); }
M(dev, state) { if (!P(u32, 1)) return E_INVALIDARG; *P(u32, 1) = 1; return 0; }
static const ApiFn vt_dev1[] = { o_QueryInterface, o_AddRef, o_Release, dev_Commit, dc_ok, dev_stats, dev_target, dev_visual, dev_surface, dev_vsurface, dev_no2, dev_no2, dev_prop, dev_prop, dev_prop, dev_prop, dev_prop, dev_group, dev_prop, dev_prop, dev_prop, dev_prop, dev_group, dev_prop, dev_prop, dev_no1, dev_state },
    vt_dev2[] = { o_QueryInterface, o_AddRef, o_Release, dev_Commit, dc_ok, dev_stats, dev_visual, dev_factory, dev_surface, dev_vsurface, dev_prop, dev_prop, dev_prop, dev_prop, dev_prop, dev_group, dev_prop, dev_prop, dev_prop, dev_prop, dev_group, dev_prop, dev_prop, dev_no1, dev_target, dev_no2, dev_no2 };
static u32 dcomp_new(void *draw, const Guid *iid, void **out) {
    if (!out || !iid) return E_INVALIDARG; *out = NULL;
    if (guid_eq(iid, &ID_DEV1)) *out = ob_new(sizeof(Dev), VT(dev1, "IDCompositionDevice"), &ID_DEV1, 1, dev_fin);
    else if (guid_eq(iid, &ID_DEV2[0]) || guid_eq(iid, &ID_DEV2[1]) || !iid->a) *out = ob_new(sizeof(Dev), VT(dev2, "IDCompositionDesktopDevice"), ID_DEV2, 2, dev_fin);
    else { log_api("dcomp: chưa có giao diện %08x", iid->a); return E_NOINTERFACE; }
    if (!*out) return E_OUTOFMEMORY;
    ((Dev *)*out)->d3d = d3d_of(draw); return 0;
}
W(dcomp, DCompositionCreateDevice) { return dcomp_new(P(void, 0), P(Guid, 1), P(void *, 2)); }
W(dcomp, DCompositionCreateDevice2) { return dcomp_new(P(void, 0), P(Guid, 1), P(void *, 2)); }
W(dcomp, DCompositionCreateDevice3) { return dcomp_new(P(void, 0), P(Guid, 1), P(void *, 2)); }
W(dcomp, DCompositionCreateSurfaceHandle) { if (!P(u64, 2)) return E_INVALIDARG; return (*P(u64, 2) = WIN("kernel32", "CreateEventW", 0, 0, 0, 0)) ? 0 : E_OUTOFMEMORY; }
W(dcomp, DCompositionAttachMouseWheelToHwnd) { return U32W("IsWindow", arg(c, 1)) != 0; }
W(dcomp, DCompositionAttachMouseDragToHwnd) { return U32W("IsWindow", arg(c, 1)) != 0; }
static u64 frame_ms(void) { return (u64)(screen_ms() * 60 / 1000); }
W(dcomp, DCompositionGetFrameId) { if (!P(u64, 1)) return E_INVALIDARG; *P(u64, 1) = frame_ms(); return 0; }
W(dcomp, DCompositionBoostCompositorClock) { return 0; }
W(dcomp, DCompositionWaitForCompositorClock) { // chờ một nhịp màn hình, hoặc một handle của người gọi
    const u32 n = U32(0), ms = MIN(U32(2), 17u); if (n && P(u64, 1)) { const u32 r = (u32)WIN("kernel32", "WaitForMultipleObjects", n, arg(c, 1), 0, ms); return r == 258 ? n : r; } usleep(ms * 1000); return n; }
VAL(dcomp, DllCanUnloadNow, S_FALSE)
VAL(dcomp, DllGetClassObject, 0x80040111u)

// ======== riched20, msftedit: lớp cửa sổ RichEdit đã đăng ký sẵn trong nt_user.c, DLL chỉ cần nạp được ========
W(riched20, CreateTextServices) { if (P(u64, 2)) *P(u64, 2) = 0; return E_NOTIMPL; } // khung chữ không cửa sổ chưa có
W(riched20, ShutdownTextServices) { return 0; }
FWD(riched20, RichEditANSIWndProc, "user32", DefWindowProcA, 4)
FWD(riched20, RichEdit10ANSIWndProc, "user32", DefWindowProcA, 4)
W(riched20, REExtendedRegisterClass) { u8 wc[80] = { 80 }; return U32W("GetClassInfoExW", 0, (u64)u"RichEdit20W", (u64)wc); }
W(msftedit, CreateTextServices) { if (P(u64, 2)) *P(u64, 2) = 0; return E_NOTIMPL; }
W(msftedit, ShutdownTextServices) { return 0; }
FWD(msftedit, RichEditANSIWndProc, "user32", DefWindowProcA, 4)
FWD(msftedit, RichEdit10ANSIWndProc, "user32", DefWindowProcA, 4)
W(msftedit, REExtendedRegisterClass) { u8 wc[80] = { 80 }; return U32W("GetClassInfoExW", 0, (u64)u"RICHEDIT50W", (u64)wc); }
VAL(msftedit, DllGetVersion, E_NOTIMPL)
VAL(riched32, DllGetVersion, E_NOTIMPL)

// ======== oleacc: IAccessible chuẩn cho một cửa sổ ========
typedef struct { Ob o; u64 hwnd; u32 obj; } Acc;
static const Guid ID_ACC[] = { { 0x618736e0, 0x3c3d, 0x11cf, { 0x81, 0x0c, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71 } }, { 0x20400, 0, 0, { 0xC0, 0, 0, 0, 0, 0, 0, 0x46 } } };
#define ACC Acc *t = P(Acc, 0)
static bool acc_self(const Var *v) { return v && v->vt == 3 && v->i4 == 0; }
M(acc, parent) { ACC; if (!P(u64, 1)) return E_INVALIDARG; *P(u64, 1) = 0; const u64 p = t->obj == 0xfffffffcu ? t->hwnd : U32W("GetAncestor", t->hwnd, 1); if (!p) return S_FALSE; return (u32)WIN("oleacc", "CreateStdAccessibleObject", p, t->obj == 0xfffffffcu ? 0 : 0xfffffffcu, (u64)&ID_ACC[1], arg(c, 1)); }
static u64 acc_kid(const Acc *t, u32 want, u32 *count) { u32 n = 0; u64 h = 0, found = 0; if (t->obj == 0xfffffffcu) for (h = U32W("GetWindow", t->hwnd, 5); h; h = U32W("GetWindow", h, 2)) if (++n == want) found = h; if (count) *count = t->obj == 0xfffffffcu ? n : 7; return found; }
M(acc, count) { ACC; if (!P(u32, 1)) return E_INVALIDARG; acc_kid(t, 0, P(u32, 1)); return 0; }
M(acc, child) { ACC; const Var *v = P(Var, 1); if (!P(u64, 2)) return E_INVALIDARG; *P(u64, 2) = 0; if (!v || v->vt != 3) return E_INVALIDARG; const u64 h = acc_kid(t, v->u4, NULL); return h ? (u32)WIN("oleacc", "CreateStdAccessibleObject", h, 0, (u64)&ID_ACC[1], arg(c, 2)) : v->i4 >= 0 && v->i4 <= 7 ? S_FALSE : E_INVALIDARG; }
M(acc, name) { ACC; if (!P(u64, 2)) return E_INVALIDARG; *P(u64, 2) = 0; if (!acc_self(P(Var, 1))) return S_FALSE; u16 b[512] = { 0 }; if (!U32W("GetWindowTextW", t->hwnd, (u64)b, 512)) return S_FALSE; *P(u64, 2) = bstr16(b); return 0; }
M(acc, none) { if (!P(u64, 2)) return E_INVALIDARG; *P(u64, 2) = 0; return 0x80020003u; }     // DISP_E_MEMBERNOTFOUND
M(acc, none1) { if (P(u64, 1)) memset(P(u64, 1), 0, 8); return S_FALSE; }
M(acc, role) { ACC; Var *v = P(Var, 2); if (!v) return E_INVALIDARG; memset(v, 0, 24); v->vt = 3; v->i4 = t->obj == 0xfffffffcu ? 10 : 9; return 0; } // ROLE_SYSTEM_CLIENT, ROLE_SYSTEM_WINDOW
M(acc, state) { ACC; Var *v = P(Var, 2); if (!v) return E_INVALIDARG; memset(v, 0, 24); v->vt = 3; v->i4 = (U32W("IsWindowVisible", t->hwnd) ? 0 : 0x8000) | (U32W("IsWindowEnabled", t->hwnd) ? 0x100000 : 1) | (U32W("GetFocus", 0) == t->hwnd ? 4 : 0); return 0; }
M(acc, focus) { ACC; Var *v = P(Var, 1); if (!v) return E_INVALIDARG; memset(v, 0, 24); if (U32W("GetFocus", 0) != t->hwnd) return S_FALSE; v->vt = 3; return 0; }
M(acc, where) { ACC; Rect r = { 0 }; for (int i = 1; i < 5; i++) if (!P(i32, i)) return E_INVALIDARG; if (t->obj == 0xfffffffcu) { U32W("GetClientRect", t->hwnd, (u64)&r); U32W("MapWindowPoints", t->hwnd, 0, (u64)&r, 2); } else U32W("GetWindowRect", t->hwnd, (u64)&r); *P(i32, 1) = r.l; *P(i32, 2) = r.t; *P(i32, 3) = r.r - r.l; *P(i32, 4) = r.b - r.t; return 0; }
M(acc, hit) { ACC; Var *v = P(Var, 3); if (!v) return E_INVALIDARG; memset(v, 0, 24); Rect r; U32W("GetWindowRect", t->hwnd, (u64)&r); if (!rect_has(r, I32(1), I32(2))) return S_FALSE; v->vt = 3; return 0; }
M(acc, notdisp) { return E_NOTIMPL; }
static const ApiFn vt_acc[] = { o_QueryInterface, o_AddRef, o_Release, acc_none1, acc_notdisp, acc_notdisp, acc_notdisp, acc_parent, acc_count, acc_child, acc_name, acc_none, acc_none, acc_role, acc_state, acc_none, acc_notdisp, acc_none, acc_focus, acc_none1, acc_none, acc_notdisp, acc_where, acc_notdisp, acc_hit, acc_notdisp, acc_notdisp, acc_notdisp };
W(oleacc, CreateStdAccessibleObject) { void **o = P(void *, 3); if (!o) return E_INVALIDARG; *o = NULL; if (!U32W("IsWindow", arg(c, 0))) return E_INVALIDARG; const u32 id = U32(1); if (id && id < 0xfffffff4u) return E_INVALIDARG; Acc *t = ob_new(sizeof *t, VT(acc, "IAccessible"), ID_ACC, 2, NULL); if (!t) return E_OUTOFMEMORY; t->hwnd = arg(c, 0); t->obj = id; const u32 r = com_qi(t, P(Guid, 2), o); ob_put(t); return r; }
FWD(oleacc, CreateStdAccessibleProxyW, "oleacc", CreateStdAccessibleObject, 2)
static u32 acc_from(u64 h, u32 id, const Guid *iid, void **o) { // hỏi chương trình trước bằng WM_GETOBJECT
    if (!o) return E_INVALIDARG; *o = NULL; if (!U32W("IsWindow", h)) return E_INVALIDARG;
    const u64 r = U32W("SendMessageW", h, 0x3d, 0, (u64)(i64)(i32)id); if ((i64)r > 0) { const u64 a[] = { r, (u64)iid, 0, (u64)o }; const u32 e = (u32)win("oleacc", "ObjectFromLresult", 4, a); if (!e) return 0; }
    return (u32)WIN("oleacc", "CreateStdAccessibleObject", h, id, (u64)iid, (u64)o);
}
W(oleacc, AccessibleObjectFromWindow) { return acc_from(arg(c, 0), U32(1), P(Guid, 2), P(void *, 3)); }
W(oleacc, AccessibleObjectFromEvent) { Var *v = P(Var, 4); if (v) { memset(v, 0, 24); v->vt = 3; v->u4 = U32(2); } return acc_from(arg(c, 0), U32(1), &ID_ACC[0], P(void *, 3)); }
W(oleacc, AccessibleObjectFromPoint) { Var *v = P(Var, 2); if (v) { memset(v, 0, 24); v->vt = 3; } const u64 h = U32W("WindowFromPoint", arg(c, 0)); if (!h) { if (P(u64, 1)) *P(u64, 1) = 0; return E_FAIL; } return acc_from(h, 0xfffffffcu, &ID_ACC[0], P(void *, 1)); }
W(oleacc, AccessibleChildren) { Ob *o = P(Ob, 0); Var *v = P(Var, 3); u32 n = 0, k = 0; if (!o || !v || !P(u32, 4)) return E_INVALIDARG; const u64 a[1] = { (u64)&n }; if (com_call(o, 8, 1, a)) return E_FAIL; for (u32 i = U32(1); i < n && k < U32(2); i++, k++) { memset(v + k, 0, 24); v[k].vt = 3; v[k].u4 = i + 1; } *P(u32, 4) = k; return k == U32(2) ? 0 : S_FALSE; }
W(oleacc, WindowFromAccessibleObject) { Ob *o = P(Ob, 0); if (!o || !P(u64, 1)) return E_INVALIDARG; *P(u64, 1) = 0; if (o->ids == ID_ACC) { *P(u64, 1) = ((Acc *)o)->hwnd; return 0; } return E_NOINTERFACE; }
static void *lres[256]; // LresultFromObject: chỉ số vào bảng, dùng một lần, như tài liệu
W(oleacc, LresultFromObject) { void *o = P(void, 2); if (!o) return E_INVALIDARG; pthread_mutex_lock(&dc_mu); int i = 0; while (i < 256 && lres[i]) i++; if (i < 256) lres[i] = com_addref(o); pthread_mutex_unlock(&dc_mu); return i < 256 ? 0xC000u + (u32)i : E_OUTOFMEMORY; }
W(oleacc, ObjectFromLresult) { void **out = P(void *, 3); const u64 r = arg(c, 0); if (!out) return E_INVALIDARG; *out = NULL; if (r < 0xC000 || r >= 0xC100) return E_FAIL; pthread_mutex_lock(&dc_mu); void *o = lres[r - 0xC000]; lres[r - 0xC000] = NULL; pthread_mutex_unlock(&dc_mu); if (!o) return E_FAIL; const u32 e = com_qi(o, P(Guid, 1), out); com_release(o); return e; }
static const char *const role_text[] = { "", "title bar", "menu bar", "scroll bar", "grip", "sound", "cursor", "caret", "alert", "window", "client", "popup menu", "menu item", "tool tip", "application", "document", "pane", "chart", "dialog", "border", "grouping", "separator", "tool bar", "status bar", "table", "column header", "row header", "column", "row", "cell", "link", "help balloon", "character", "list", "list item", "outline", "outline item", "page tab", "property page", "indicator", "graphic", "text", "editable text", "push button", "check box", "radio button", "combo box", "drop down", "progress bar", "dial", "hot key field", "slider", "spin box", "diagram", "animation", "equation", "drop down button", "menu button", "grid drop down button", "white space", "page tab list", "clock", "split button", "IP address", "outline button" };
static const char *const state_text[] = { "unavailable", "selected", "focused", "pressed", "checked", "mixed", "read only", "hot tracked", "default", "expanded", "collapsed", "busy", "floating", "marqueed", "animated", "invisible", "offscreen", "sizeable", "moveable", "self voicing", "focusable", "selectable", "linked", "traversed", "multi selectable", "extended selectable", "alert low", "alert medium", "alert high", "protected", "has popup" };
static u32 text_len(const char *s, void *o, u32 cap, bool w) { const u32 n = (u32)strlen(s); if (!o) return n; if (!cap) return 0; out_aw(o, cap, s, w); return MIN(n, cap - 1); }
static const char *role_of(u32 r) { return r < LEN(role_text) ? role_text[r] : ""; }
static const char *state_of(u32 s) { return s ? __builtin_ctz(s) < LEN(state_text) ? state_text[__builtin_ctz(s)] : "" : "normal"; }
W(oleacc, GetRoleTextA) { return text_len(role_of(U32(0)), P(void, 1), U32(2), false); }
W(oleacc, GetRoleTextW) { return text_len(role_of(U32(0)), P(void, 1), U32(2), true); }
W(oleacc, GetStateTextA) { return text_len(state_of(U32(0)), P(void, 1), U32(2), false); }
W(oleacc, GetStateTextW) { return text_len(state_of(U32(0)), P(void, 1), U32(2), true); }
W(oleacc, GetOleaccVersionInfo) { if (P(u32, 0)) *P(u32, 0) = 7 << 16; if (P(u32, 1)) *P(u32, 1) = 0; return 0; }

// ======== uiautomationcore: không có trình đọc màn hình nào nghe, nên mọi tin báo được nhận rồi thôi ========
static u32 uia_mark(void **o) { static Ob one[2]; static const ApiFn vt_mk[] = { o_QueryInterface, o_AddRef, o_AddRef }; if (!o) return E_INVALIDARG; if (!one[0].vt) one[0].vt = VT(mk, "IUnknown"); *o = &one[0]; return 0; }
VAL(uiautomationcore, UiaClientsAreListening, 0)
VAL(uiautomationcore, UiaRaiseAutomationEvent, 0)
VAL(uiautomationcore, UiaRaiseAutomationPropertyChangedEvent, 0)
VAL(uiautomationcore, UiaRaiseStructureChangedEvent, 0)
VAL(uiautomationcore, UiaRaiseAsyncContentLoadedEvent, 0)
VAL(uiautomationcore, UiaRaiseTextEditTextChangedEvent, 0)
VAL(uiautomationcore, UiaRaiseNotificationEvent, 0)
VAL(uiautomationcore, UiaRaiseActiveTextPositionChangedEvent, 0)
VAL(uiautomationcore, UiaRaiseChangesEvent, 0)
VAL(uiautomationcore, UiaDisconnectProvider, 0)
VAL(uiautomationcore, UiaDisconnectAllProviders, 0)
W(uiautomationcore, UiaReturnRawElementProvider) { return arg(c, 3) ? WIN("oleacc", "LresultFromObject", (u64)&ID_ACC[1], arg(c, 1), arg(c, 3)) : 0; }
typedef struct { Ob o; u64 hwnd; } Uia;
static const Guid ID_UIA[] = { { 0xd6dd68d1, 0x86fd, 0x4332, { 0x86, 0x66, 0x9a, 0xbe, 0xde, 0xa2, 0xd2, 0x4c } } };
M(uia, options) { if (!P(u32, 1)) return E_INVALIDARG; *P(u32, 1) = 0x20 | 1; return 0; }      // ProviderOptions_UseComThreading | ClientSideProvider
M(uia, pattern) { if (!P(u64, 2)) return E_INVALIDARG; *P(u64, 2) = 0; return 0; }
M(uia, property) { Var *v = P(Var, 2); if (!v) return E_INVALIDARG; memset(v, 0, 24); if (U32(1) == 30020) v->vt = 3, v->i4 = (i32)P(Uia, 0)->hwnd; else if (U32(1) == 30005) { u16 b[256] = { 0 }; U32W("GetWindowTextW", P(Uia, 0)->hwnd, (u64)b, 256); v->vt = 8; v->q = bstr16(b); } return 0; }
M(uia, host) { if (!P(u64, 1)) return E_INVALIDARG; *P(u64, 1) = 0; return 0; }
static const ApiFn vt_uia[] = { o_QueryInterface, o_AddRef, o_Release, uia_options, uia_pattern, uia_property, uia_host };
W(uiautomationcore, UiaHostProviderFromHwnd) { OUT(1); if (!U32W("IsWindow", arg(c, 0))) return E_INVALIDARG; Uia *u = ob_new(sizeof *u, VT(uia, "IRawElementProviderSimple"), ID_UIA, 1, NULL); if (u) u->hwnd = arg(c, 0); GIVE(u); }
W(uiautomationcore, UiaGetReservedNotSupportedValue) { return uia_mark(P(void *, 0)); }
W(uiautomationcore, UiaGetReservedMixedAttributeValue) { return uia_mark(P(void *, 0)); }
VAL(uiautomationcore, UiaLookupId, 0)
VAL(uiautomationcore, UiaHasServerSideProvider, 0)
W(uiautomationcore, UiaNodeFromHandle) { if (P(u64, 1)) *P(u64, 1) = 0; return 0x80040201u; } // UIA_E_ELEMENTNOTAVAILABLE
VAL(uiautomationcore, DllGetClassObject, 0x80040111u)
VAL(uiautomationcore, DllCanUnloadNow, S_FALSE)

// ======== mscoree: máy này không có .NET. Báo đúng mã mà Windows báo khi chưa cài, để chương trình đưa ra lời nhắc của nó ========
enum { CLR_NONE = (int)0x80131700 }; // CLR_E_SHIM_RUNTIMELOAD
static u32 no_net(const u16 *ver) { char *t = txt(ver); log_api("mscoree: chưa có .NET%s%s", t ? " " : "", t ? t : ""); fprintf(stderr, "vigil: chương trình cần .NET Framework%s%s, engine chưa có\n", t ? " " : "", t ? t : ""); free(t); return (u32)CLR_NONE; }
W(mscoree, CorBindToRuntime) { if (P(u64, 4)) *P(u64, 4) = 0; return no_net(P(u16, 0)); }
W(mscoree, CorBindToRuntimeEx) { if (P(u64, 5)) *P(u64, 5) = 0; return no_net(P(u16, 0)); }
W(mscoree, CorBindToCurrentRuntime) { if (P(u64, 3)) *P(u64, 3) = 0; return no_net(NULL); }
W(mscoree, CorBindToRuntimeHost) { if (P(u64, 7)) *P(u64, 7) = 0; return no_net(P(u16, 0)); }
W(mscoree, CorBindToRuntimeByCfg) { if (P(u64, 5)) *P(u64, 5) = 0; return no_net(NULL); }
W(mscoree, CLRCreateInstance) { if (P(u64, 2)) *P(u64, 2) = 0; return no_net(NULL); }
W(mscoree, ClrCreateManagedInstance) { if (P(u64, 2)) *P(u64, 2) = 0; return no_net(P(u16, 0)); }
W(mscoree, CreateConfigStream) { return E_NOTIMPL; }
static u32 net_text(u16 *b, u32 cap, u32 *n) { if (n) *n = 0; if (b && cap) *b = 0; return (u32)CLR_NONE; }
W(mscoree, GetCORVersion) { return net_text(P(u16, 0), U32(1), P(u32, 2)); }
W(mscoree, GetCORSystemDirectory) { return net_text(P(u16, 0), U32(1), P(u32, 2)); }
W(mscoree, GetFileVersion) { return net_text(P(u16, 1), U32(2), P(u32, 3)); }
W(mscoree, GetRequestedRuntimeVersion) { return net_text(P(u16, 1), U32(2), P(u32, 3)); }
W(mscoree, GetRequestedRuntimeInfo) { net_text(P(u16, 5), U32(6), P(u32, 7)); return net_text(P(u16, 8), U32(9), P(u32, 10)); }
W(mscoree, GetRequestedRuntimeVersionForCLSID) { return net_text(P(u16, 1), U32(2), P(u32, 3)); }
W(mscoree, GetVersionFromProcess) { return net_text(P(u16, 1), U32(2), P(u32, 3)); }
W(mscoree, GetRealProcAddress) { if (P(u64, 1)) *P(u64, 1) = 0; return (u32)CLR_NONE; }
W(mscoree, LoadLibraryShim) { if (P(u64, 3)) *P(u64, 3) = 0; return no_net(P(u16, 1)); }
W(mscoree, LoadStringRC) { return (u32)CLR_NONE; }
W(mscoree, LoadStringRCEx) { return (u32)CLR_NONE; }
W(mscoree, LockClrVersion) { return arg(c, 0) && arg(c, 1) && arg(c, 2) ? 0 : E_POINTER; }
W(mscoree, CorExitProcess) { process_exit(U32(0)); }
// Có Mono của Wine Mono ở C:\windows\mono\mono-2.0 thì EXE .NET chạy bằng nó: ghi phần chủ nhúng (guest/clr/vgclr.c) ra đĩa rồi gọi vào.
extern const u8 vg_clr64[], vg_clr32[]; extern const u32 vg_clr64_size, vg_clr32_size;
static bool clr_here(void) {
    char host[4096]; struct stat st;
    return path_host(wow_on ? "C:\\windows\\mono\\mono-2.0\\bin\\libmono-2.0-x86.dll" : "C:\\windows\\mono\\mono-2.0\\bin\\libmono-2.0-x86_64.dll", host, sizeof host) && !stat(host, &st);
}
static bool clr_put(const char *win, const u8 *data, u32 size) { // chỉ ghi khi tệp chưa đúng; ghi tệp tạm rồi đổi tên để tiến trình khác không thấy tệp dở
    char host[4096], tmp[4200];
    if (!path_host(win, host, sizeof host)) return false;
    FILE *f = fopen(host, "rb");
    if (f) {
        u8 *old = malloc((size_t)size + 1);
        const bool same = old && fread(old, 1, (size_t)size + 1, f) == size && !memcmp(old, data, size);
        free(old); fclose(f);
        if (same) return true;
    }
    snprintf(tmp, sizeof tmp, "%s.%d", host, (int)getpid());
    if (!(f = fopen(tmp, "wb"))) return false;
    const bool ok = fwrite(data, 1, size, f) == size;
    if (fclose(f) || !ok || rename(tmp, host)) { unlink(tmp); return false; }
    return true;
}
_Noreturn void clr_main(Cpu *c); // clr_core.c: bộ chạy .NET viết riêng, bật bằng VIGIL_CLR=native
void mono_wait(void); // nt_core.c
static _Noreturn void net_main(Cpu *c) {
    if (!clr_here()) mono_wait();
    const char *own = getenv("VIGIL_CLR");
    if (own && !strcmp(own, "native")) clr_main(c);
    if (clr_here()) {
        const char *host = wow_on ? "C:\\windows\\mono\\vgclr-x86.dll" : "C:\\windows\\mono\\vgclr-x64.dll";
        u64 entry = 0; u32 err = 0;
        if (clr_put(host, wow_on ? vg_clr32 : vg_clr64, wow_on ? vg_clr32_size : vg_clr64_size)) {
            if (wow_on) { const u32 h = wow_library(host, &err); if (h) entry = wow_proc(h, "VgCorExeMain", 0); }
            else { Module *m = module_load(host, &err); if (m) entry = module_proc(m, "VgCorExeMain", 0); }
        }
        if (entry) { guest_call(c, entry, 0, NULL); process_exit(0); }
        fprintf(stderr, "vigil: không nạp được phần chạy .NET (mã lỗi %u)\n", err);
    } else {
        log_api("mscoree: chưa có Wine Mono");
        fprintf(stderr, "vigil: chương trình cần .NET Framework: đặt Wine Mono vào C:\\windows\\mono\\mono-2.0 (tools/wine-mono/dung.sh)\n");
    }
    process_exit((u32)CLR_NONE);
}
W(mscoree, _CorExeMain) { net_main(c); }
W(mscoree, _CorExeMain2) { net_main(c); }
VAL(mscoree, _CorDllMain, 1)
VAL(mscoree, _CorValidateImage, 0)
VAL(mscoree, _CorImageUnloading, 0)
VAL(mscoree, CoInitializeCor, 0)
VAL(mscoree, CoInitializeEE, CLR_NONE & 0xffffffffull)
VAL(mscoree, CoUninitializeEE, 0)
VAL(mscoree, CoUninitializeCor, 0)
VAL(mscoree, DllCanUnloadNow, S_FALSE)
VAL(mscoree, DllGetClassObject, 0x80040111u)

// ======== oledlg: không có đối tượng nhúng nào đăng ký, nên hộp thoại không mở được; mã lỗi theo oledlg.h ========
static u32 dlg_fail(const u32 *p) { return !p ? 101 : *p < 32 ? 103 : 111; }                  // STRUCTURENULL, CBSTRUCTINCORRECT, DIALOGFAILURE
W(oledlg, OleUIInsertObjectA) { return dlg_fail(P(u32, 0)); }
W(oledlg, OleUIInsertObjectW) { return dlg_fail(P(u32, 0)); }
W(oledlg, OleUIPasteSpecialA) { return dlg_fail(P(u32, 0)); }
W(oledlg, OleUIPasteSpecialW) { return dlg_fail(P(u32, 0)); }
W(oledlg, OleUIEditLinksA) { return dlg_fail(P(u32, 0)); }
W(oledlg, OleUIEditLinksW) { return dlg_fail(P(u32, 0)); }
W(oledlg, OleUIChangeIconA) { return dlg_fail(P(u32, 0)); }
W(oledlg, OleUIChangeIconW) { return dlg_fail(P(u32, 0)); }
W(oledlg, OleUIConvertA) { return dlg_fail(P(u32, 0)); }
W(oledlg, OleUIConvertW) { return dlg_fail(P(u32, 0)); }
W(oledlg, OleUIBusyA) { return dlg_fail(P(u32, 0)); }
W(oledlg, OleUIBusyW) { return dlg_fail(P(u32, 0)); }
W(oledlg, OleUIChangeSourceA) { return dlg_fail(P(u32, 0)); }
W(oledlg, OleUIChangeSourceW) { return dlg_fail(P(u32, 0)); }
W(oledlg, OleUIObjectPropertiesA) { return dlg_fail(P(u32, 0)); }
W(oledlg, OleUIObjectPropertiesW) { return dlg_fail(P(u32, 0)); }
W(oledlg, OleUICanConvertOrActivateAs) { return 0; }
W(oledlg, OleUIUpdateLinksA) { return I32(3) == 0; }
W(oledlg, OleUIUpdateLinksW) { return I32(3) == 0; }
W(oledlg, OleUIAddVerbMenuA) { if (P(u64, 8)) *P(u64, 8) = 0; return 0; }
W(oledlg, OleUIAddVerbMenuW) { if (P(u64, 8)) *P(u64, 8) = 0; return 0; }
W(oledlg, OleUIPromptUserA) { return 2; }
W(oledlg, OleUIPromptUserW) { return 2; }

// ======== hlink, shdocvw, ieframe: mở địa chỉ web nhờ máy, không có trình duyệt nhúng ========
static u32 open_url(const u16 *u) { if (!u || !*u) return E_INVALIDARG; const u64 r = WIN("shell32", "ShellExecuteW", 0, (u64)u"open", (u64)u, 0, 0, 1); return r > 32 ? 0 : 0x80070000u | (u32)r; }
W(hlink, HlinkNavigateString) { return open_url(P(u16, 1)); }
W(hlink, HlinkSimpleNavigateToString) { return open_url(P(u16, 0)); }
W(hlink, HlinkIsShortcut) { char *t = txt(P(u16, 0)); if (!t) return E_INVALIDARG; const size_t n = strlen(t); const bool y = n > 4 && !strcasecmp(t + n - 4, ".url"); free(t); return y ? 0 : S_FALSE; }
W(hlink, HlinkCreateFromString) { if (P(u64, 7)) *P(u64, 7) = 0; return E_NOTIMPL; }
W(hlink, HlinkCreateFromMoniker) { if (P(u64, 7)) *P(u64, 7) = 0; return E_NOTIMPL; }
W(hlink, HlinkCreateBrowseContext) { if (P(u64, 2)) *P(u64, 2) = 0; return E_NOTIMPL; }
VAL(hlink, HlinkQueryCreateFromData, S_FALSE)
VAL(hlink, DllCanUnloadNow, S_FALSE)
W(shdocvw, DllGetClassObject) { if (P(u64, 2)) *P(u64, 2) = 0; log_api("shdocvw: chưa có trình duyệt nhúng"); return 0x80040111u; }
VAL(shdocvw, DllCanUnloadNow, S_FALSE)
VAL(shdocvw, DllInstall, 0)
VAL(shdocvw, DllRegisterServer, 0)
VAL(shdocvw, DllUnregisterServer, 0)
W(shdocvw, OpenURL) { char *t = txt_aw(P(void, 2), false); if (t) { u16 *w = task_w(t); open_url(w); proc_free(w); free(t); } return 0; }
VAL(shdocvw, ImportPrivacySettings, 0)
W(ieframe, DllGetClassObject) { if (P(u64, 2)) *P(u64, 2) = 0; log_api("ieframe: chưa có trình duyệt nhúng"); return 0x80040111u; }
VAL(ieframe, DllCanUnloadNow, S_FALSE)
VAL(ieframe, IEIsProtectedModeProcess, 0)
W(ieframe, IEIsProtectedModeURL) { return S_FALSE; }
W(ieframe, IELaunchURL) { const u32 r = open_url(P(u16, 0)); return r; }

// ======== gamingtcui: giao diện Xbox chỉ có cho ứng dụng đóng gói ========
enum { NO_PACKAGE = (int)0x80073D54 };                                                        // APPMODEL_ERROR_NO_PACKAGE
VAL(gamingtcui, ShowGameInviteUI, (u32)NO_PACKAGE)
VAL(gamingtcui, ShowPlayerPickerUI, (u32)NO_PACKAGE)
VAL(gamingtcui, ShowProfileCardUI, (u32)NO_PACKAGE)
VAL(gamingtcui, ShowChangeFriendRelationshipUI, (u32)NO_PACKAGE)
VAL(gamingtcui, ShowTitleAchievementsUI, (u32)NO_PACKAGE)
VAL(gamingtcui, CheckGamingPrivilegeWithUI, (u32)NO_PACKAGE)
W(gamingtcui, CheckGamingPrivilegeSilently) { if (P(u32, 3)) *P(u32, 3) = 0; return (u32)NO_PACKAGE; }
VAL(gamingtcui, ProcessPendingGameUI, 0)
VAL(gamingtcui, TryCancelPendingGameUI, 0)
