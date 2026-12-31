// dxgi.dll: danh sách GPU, màn hình, và swapchain. Ảnh nền của swapchain do lớp Direct3D của thiết bị cấp (DxPresent), hình ra cửa sổ qua swap_* của d3d_vk.c.
#include "d3d.h"
#include <math.h>
#include <stdarg.h>
#include <stddef.h>
#include <time.h>
#include "bo_nho.h"
#include "toi_uu.h"
#define MIN(a, b) ((a) < (b) ? (a) : (b))
static bool tight(const Dev *d) { return d && opt_on(OPT_MEM_BUDGET) && d->props.deviceType != VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU; } // GPU ăn chung RAM với game: ngân sách phải theo RAM thật

#define LEN(a) ((int)(sizeof(a) / sizeof(*(a))))
#define M(cls, n) static u64 cls##_##n(__attribute__((unused)) Cpu *c)
#define DXGI_STATUS_OCCLUDED 0x087A0001u
#define DXGI_ERROR_NOT_CURRENTLY_AVAILABLE 0x887A0022u
#define DXGI_ERROR_ALREADY_EXISTS 0x887A0036u
#define DXGI_ERROR_WAIT_TIMEOUT 0x887A0027u

const DxPresent *d3d11_presenter(void *unknown) __attribute__((weak));
const DxPresent *d3d12_presenter(void *unknown) __attribute__((weak));
int d3d12_swap_kind(void *unknown) __attribute__((weak)); void *d3d12_queue_device(void *queue) __attribute__((weak)); bool d3d12_back_busy(void *back) __attribute__((weak)); // nt_d3d12.c
bool d3d11_back_busy(void *back) __attribute__((weak));    // nt_d3d11.c: chương trình còn cầm ảnh nền hoặc view của nó
u64 screen_frames(void);                                   // screen.c: số khung màn hình đã nhận
const float *dxgi_gamma(u32 *serial);                      // nt_d3d11.c hỏi lúc trình khung: 256 x 3 số, NULL nếu gamma thẳng
u64 dvk_memory_used(void);
void swap_notify(Swap *s, void (*fn)(void *), void *who); // d3d_vk.c: gọi mỗi khi một khung đã lên màn hình
extern int screen_w, screen_h; void screen_init(void);     // screen.c
u64 kcall(const char *name, int n, ...); u64 gcall(u64 fn, int n, ...); // nt_user.c
#define user(name, n, ...) gcall(api_address("user32", name), n, __VA_ARGS__)

typedef struct { i32 l, t, r, b; } Rect;
typedef struct { u32 w, h, num, den, fmt, scan, scaling; } Mode;
typedef struct { u32 w, h, num, den, fmt, scan, scaling, stereo; } Mode1;
typedef struct { Mode mode; u32 samples, quality, usage, count; u64 hwnd; u32 windowed, effect, flags; } Desc0;
typedef struct { u32 w, h, fmt, stereo, samples, quality, usage, count, scaling, effect, alpha, flags; } Desc1;
typedef struct { u32 num, den, scan, scaling, windowed; } DescFull;
_Static_assert(sizeof(Desc0) == 72 && offsetof(Desc0, hwnd) == 48 && sizeof(Desc1) == 48 && sizeof(DescFull) == 20 && sizeof(Mode) == 28, "bố cục DXGI");
enum { FX_DISCARD, FX_SEQUENTIAL, FX_FLIP_SEQUENTIAL = 3, FX_FLIP_DISCARD };
enum { SC_MODE_SWITCH = 2, SC_WAITABLE = 64, SC_TEARING = 2048 };
enum { LUID_LOW = 0x5647, LUID_HIGH = 0, LUID_WARP = 0x5648 };

static const Guid
    IID_Unknown = { 0, 0, 0, { 0xc0, 0, 0, 0, 0, 0, 0, 0x46 } }, IID_Object = { 0xaec22fb8, 0x76f3, 0x4639, { 0x9b, 0xe0, 0x28, 0xeb, 0x43, 0xa6, 0x7a, 0x2e } }, IID_SubObject = { 0x3d3e0379, 0xf9de, 0x4d58, { 0xbb, 0x6c, 0x18, 0xd6, 0x29, 0x92, 0xf1, 0xa6 } },
    IID_D3D10 = { 0x9b7e4c0f, 0x342c, 0x4106, { 0xa1, 0x9f, 0x4f, 0x27, 0x04, 0xf6, 0x89, 0xf0 } }, IID_D3D10_1 = { 0x9b7e4c8f, 0x342c, 0x4106, { 0xa1, 0x9f, 0x4f, 0x27, 0x04, 0xf6, 0x89, 0xf0 } },
    iid_factory[] = { { 0x7b7166ec, 0x21c7, 0x44ae, { 0xb2, 0x1a, 0xc9, 0xae, 0x32, 0x1a, 0xe3, 0x69 } }, { 0x770aae78, 0xf26f, 0x4dba, { 0xa8, 0x29, 0x25, 0x3c, 0x83, 0xd1, 0xb3, 0x87 } }, { 0x50c83a1c, 0xe072, 0x4c48, { 0x87, 0xb0, 0x36, 0x30, 0xfa, 0x36, 0xa6, 0xd0 } },
        { 0x25483823, 0xcd46, 0x4c7d, { 0x86, 0xca, 0x47, 0xaa, 0x95, 0xb8, 0x37, 0xbd } }, { 0x1bc6ea02, 0xef36, 0x464f, { 0xbf, 0x0c, 0x21, 0xca, 0x39, 0xe5, 0x16, 0x8a } }, { 0x7632e1f5, 0xee65, 0x4dca, { 0x87, 0xfd, 0x84, 0xcd, 0x75, 0xf8, 0x83, 0x8d } },
        { 0xc1b6694f, 0xff09, 0x44a9, { 0xb0, 0x3c, 0x77, 0x90, 0x0a, 0x0a, 0x1d, 0x17 } }, { 0xa4966eed, 0x76db, 0x44da, { 0x84, 0xc1, 0xee, 0x9a, 0x7a, 0xfb, 0x20, 0xa8 } } },
    iid_adapter[] = { { 0x2411e7e1, 0x12ac, 0x4ccf, { 0xbd, 0x14, 0x97, 0x98, 0xe8, 0x53, 0x4d, 0xc0 } }, { 0x29038f61, 0x3839, 0x4626, { 0x91, 0xfd, 0x08, 0x68, 0x79, 0x01, 0x1a, 0x05 } }, { 0x0aa1ae0a, 0xfa0e, 0x4b84, { 0x86, 0x44, 0xe0, 0x5f, 0xf8, 0xe5, 0xac, 0xb5 } },
        { 0x645967a4, 0x1392, 0x4310, { 0xa7, 0x98, 0x80, 0x53, 0xce, 0x3e, 0x93, 0xfd } }, { 0x3c8d99d1, 0x4fbf, 0x4181, { 0xa8, 0x2c, 0xaf, 0x66, 0xbf, 0x7b, 0xd2, 0x4e } } },
    iid_output[] = { { 0xae02eedb, 0xc735, 0x4690, { 0x8d, 0x52, 0x5a, 0x8d, 0xc2, 0x02, 0x13, 0xaa } }, { 0x00cddea8, 0x939b, 0x4b83, { 0xa3, 0x40, 0xa6, 0x85, 0x22, 0x66, 0x66, 0xcc } }, { 0x595e39d1, 0x2724, 0x4663, { 0x99, 0xb1, 0xda, 0x96, 0x9d, 0xe2, 0x83, 0x64 } },
        { 0x8a6bb301, 0x7e7e, 0x41f4, { 0xa8, 0xe0, 0x5b, 0x32, 0xf7, 0xf9, 0x9b, 0x18 } }, { 0xdc7dca35, 0x2196, 0x414d, { 0x9f, 0x53, 0x61, 0x78, 0x84, 0x03, 0x2a, 0x60 } }, { 0x80a07424, 0xab52, 0x42eb, { 0x83, 0x3c, 0x0c, 0x42, 0xfd, 0x28, 0x2d, 0x98 } },
        { 0x068346e8, 0xaaec, 0x4b84, { 0xad, 0xd7, 0x13, 0x7f, 0x51, 0x3f, 0x77, 0xa1 } } },
    iid_chain[] = { { 0x310d36a0, 0xd2e7, 0x4c0a, { 0xaa, 0x04, 0x6a, 0x9d, 0x23, 0xb8, 0x88, 0x6a } }, { 0x790a45f7, 0x0d42, 0x4876, { 0x98, 0x3a, 0x0a, 0x55, 0xcf, 0xe6, 0xf4, 0xaa } }, { 0xa8be2ac4, 0x199f, 0x4946, { 0xb3, 0x31, 0x79, 0x59, 0x9f, 0xb9, 0x8d, 0xe7 } },
        { 0x94d99bdb, 0xf1f8, 0x4ab0, { 0xb2, 0x36, 0x7d, 0xa0, 0x17, 0x0e, 0xda, 0xb1 } }, { 0x3d585d5a, 0xbd4a, 0x489e, { 0xb1, 0xf4, 0x3d, 0xbc, 0xb6, 0x45, 0x2f, 0xfb } } },
    iid_device[] = { { 0x54ec77fa, 0x1377, 0x44e6, { 0x8c, 0x32, 0x88, 0xfd, 0x5f, 0x44, 0xc8, 0x4c } }, { 0x77db970f, 0x6276, 0x48ba, { 0xba, 0x28, 0x07, 0x01, 0x43, 0xb4, 0x39, 0x2c } }, { 0x05008617, 0xfbfd, 0x4051, { 0xa7, 0x90, 0x14, 0x48, 0x84, 0xb4, 0xf6, 0xa9 } },
        { 0x6007896c, 0x3244, 0x4afd, { 0xbf, 0x18, 0xa6, 0xd3, 0xbe, 0xda, 0x50, 0x23 } }, { 0x95b4f95f, 0xd8da, 0x4ca4, { 0x9e, 0xe6, 0x3b, 0x76, 0xd5, 0x96, 0x8a, 0x10 } } };

static u64 now_ns(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (u64)t.tv_sec * 1000000000ull + (u64)t.tv_nsec; }
static u32 com_qi(void *o, const Guid *iid, void **out) { u64 a[2] = { (u64)iid, (u64)out }; return com_call(o, 0, 2, a); }
static u32 com_addref(void *o) { return o ? com_call(o, 1, 0, NULL) : 0; }
static u32 com_release(void *o) { return o ? com_call(o, 2, 0, NULL) : 0; }

// ==== phần chung của mọi đối tượng DXGI ====
typedef struct Priv { struct Priv *next; Guid id; u32 size, proxy; void *iface; u8 data[]; } Priv; // iface khác NULL: giữ một đối tượng COM
typedef struct Base { u64 vt; _Atomic u32 ref; const Guid *iid; int iid_n; bool sub; void *parent; Priv *priv; void (*destroy)(struct Base *); } Base;
static pthread_mutex_t priv_mu = PTHREAD_MUTEX_INITIALIZER;

static void base_init(Base *b, u64 vt, const Guid *iid, int n, void *parent, void (*destroy)(Base *)) { b->vt = vt; atomic_init(&b->ref, 1); b->iid = iid; b->iid_n = n; b->parent = parent; b->destroy = destroy; }
static u32 base_addref(Base *b) { return atomic_fetch_add(&b->ref, 1) + 1; }
static void priv_drop(Priv *p) { if (p) { com_release(p->iface); free(p); } }
static void priv_clear(Base *b) { while (b->priv) { Priv *p = b->priv; b->priv = p->next; priv_drop(p); } }
static u32 base_release(Base *b) {
    const u32 n = atomic_fetch_sub(&b->ref, 1) - 1;
    if (n) return n;
    Base *up = b->parent;
    if (b->destroy) b->destroy(b);
    priv_clear(b);
    free(b);
    if (up) base_release(up);
    return 0;
}
static u32 base_query(Base *b, const Guid *iid, void **out) {
    if (!out) return E_POINTER;
    *out = NULL;
    if (!iid) return E_INVALIDARG;
    bool ok = guid_eq(iid, &IID_Unknown) || guid_eq(iid, &IID_Object) || (b->sub && guid_eq(iid, &IID_SubObject));
    for (int i = 0; i < b->iid_n && !ok; i++) ok = guid_eq(iid, &b->iid[i]);
    if (!ok) { log_api("dxgi: không có giao diện %08x", iid->a); return E_NOINTERFACE; }
    base_addref(b); *out = b;
    return 0;
}
static u32 priv_set(Base *b, const Guid *id, u32 size, const void *data, void *iface, u32 proxy) {
    Priv *n = NULL, *old = NULL;
    if (!id) return E_INVALIDARG;
    if (data || iface) {
        if (!(n = calloc(1, sizeof(*n) + size))) return E_OUTOFMEMORY;
        n->id = *id; n->size = iface ? 8 : size; n->iface = iface; n->proxy = proxy;
        if (data) memcpy(n->data, data, size);
        com_addref(iface);
    }
    pthread_mutex_lock(&priv_mu);
    for (Priv **p = &b->priv; *p; p = &(*p)->next) if (guid_eq(&(*p)->id, id)) { old = *p; *p = old->next; break; }
    if (n) { n->next = b->priv; b->priv = n; }
    pthread_mutex_unlock(&priv_mu);
    priv_drop(old); // gọi mã Windows: phải ở ngoài khóa
    return n || old ? D3D_OK : D3D_FALSE;
}
static u32 priv_get(Base *b, const Guid *id, u32 *size, void *data, bool low) {
    u32 proxy = 0;
    if (!id || !size) return E_INVALIDARG;
    u32 r = DXGI_ERROR_NOT_FOUND, have = 0; void *iface = NULL;
    pthread_mutex_lock(&priv_mu);
    for (Priv *p = b->priv; p; p = p->next) if (guid_eq(&p->id, id)) {
        proxy = low ? p->proxy : 0;
        have = proxy ? 4 : p->size;
        r = !data ? D3D_OK : *size < have ? DXGI_ERROR_MORE_DATA : D3D_OK;
        if (!r && data) { if (p->iface) iface = p->iface; else memcpy(data, p->data, have); }
        break;
    }
    pthread_mutex_unlock(&priv_mu);
    if (iface) { com_addref(iface); if (proxy) memcpy(data, &proxy, 4); else memcpy(data, &iface, 8); }
    *size = have;
    return r;
}
M(o, qi) { return base_query(P(Base, 0), P(Guid, 1), P(void *, 2)); }
M(o, addref) { return base_addref(P(Base, 0)); }
M(o, release) { return base_release(P(Base, 0)); }
M(o, set_priv) { return priv_set(P(Base, 0), P(Guid, 1), U32(2), P(void, 3), NULL, 0); }
M(o, set_priv_iface) { return priv_set(P(Base, 0), P(Guid, 1), 0, NULL, P(void, 2), 0); }
M(o, get_priv) { return priv_get(P(Base, 0), P(Guid, 1), P(u32, 2), P(void, 3), false); }
// Giữ nguyên con trỏ của khách, kể cả khi dữ liệu thô cũng dài 8 byte.
bool dxgi_private32(ApiFn fn, u32 *a, u64 *out);
bool dxgi_private32(ApiFn fn, u32 *a, u64 *out) {
    extern u64 wow_ptr64(u32), wow_obj64(u32, u32);
    if (fn != o_set_priv_iface && fn != o_get_priv) return false;
    Base *b = (Base *)wow_ptr64(a[0]);
    Guid *id = (Guid *)(u64)a[1];
    if (fn == o_set_priv_iface) *out = priv_set(b,id,0,NULL,(void *)wow_obj64(a[2],0),a[2]);
    else *out = priv_get(b,id,(u32 *)(u64)a[2],(void *)(u64)a[3],true);
    return true;
}
M(o, get_parent) { Base *b = P(Base, 0); if (!b->parent) { if (P(void *, 2)) *P(void *, 2) = NULL; return E_NOINTERFACE; } return base_query(b->parent, P(Guid, 1), P(void *, 2)); }
#define OBJECT_ROWS o_qi, o_addref, o_release, o_set_priv, o_set_priv_iface, o_get_priv, o_get_parent
M(all, ok) { return D3D_OK; }
M(all, unsupported) { return DXGI_ERROR_UNSUPPORTED; }
M(all, zero) { return 0; }
M(all, cookie2) { static _Atomic u32 next = 1; if (!P(u32, 2)) return E_INVALIDARG; *P(u32, 2) = atomic_fetch_add(&next, 1); return D3D_OK; } // (handle, cookie*): màn hình và GPU ở đây không bao giờ đổi, nên không có gì để báo
M(all, cookie3) { static _Atomic u32 next = 1; if (!P(u32, 3)) return E_INVALIDARG; *P(u32, 3) = atomic_fetch_add(&next, 1); return D3D_OK; } // (hwnd, msg, cookie*)

typedef Base Factory, Output; typedef struct { Base b; bool warp; u64 reserve; } Adapter; // warp: EnumWarpAdapter, vẫn là GPU thật nhưng khai như bộ vẽ mềm của Windows
static Factory *factory_new(void); static Adapter *adapter_new(Factory *f, bool warp); static Output *output_new(Adapter *a);

// ==== màn hình ====
static u32 mode_format(u32 f) { return f == 28 || f == 29 || f == 87 || f == 91 || f == 24 || f == 10 || f == 88; }
static int modes(Mode1 *o, int max, u32 fmt) { // theo EnumDisplaySettings, tăng dần, không trùng
    u8 dm[256]; int n = 0;
    screen_init();
    for (u32 i = 0; n < max; i++) {
        u32 w, h; int at = 0; u16 size = 220;
        memset(dm, 0, sizeof(dm)); memcpy(dm + 68, &size, 2);
        if (!user("EnumDisplaySettingsW", 3, (u64)0, (u64)i, (u64)dm)) break;
        memcpy(&w, dm + 172, 4); memcpy(&h, dm + 176, 4);
        while (at < n && (o[at].w < w || (o[at].w == w && o[at].h < h))) at++;
        if (at < n && o[at].w == w && o[at].h == h) continue;
        memmove(o + at + 1, o + at, (size_t)(n - at) * sizeof(*o));
        o[at] = (Mode1){ w, h, 60, 1, fmt, 1, 0, 0 };
        n++;
    }
    return n;
}
static u32 mode_list(u32 fmt, u32 *count, void *out, size_t each) {
    Mode1 all[33]; const int n = mode_format(fmt) ? modes(all, 32, fmt) : 0;
    if (!count) return E_INVALIDARG;
    if (!out) { *count = (u32)n; return D3D_OK; }
    const u32 room = *count, k = room < (u32)n ? room : (u32)n;
    for (u32 i = 0; i < k; i++) memcpy((u8 *)out + i * each, &all[i], each);
    *count = k;
    return k < (u32)n ? DXGI_ERROR_MORE_DATA : D3D_OK;
}
static bool oversized(u32 w, u32 h) {
    if (!image_level[IMAGE_OPTICS]) return false;
    u8 dm[220] = { 0 };
    u32 x, y;
    if (!user("EnumDisplaySettingsW", 3, (u64)0, (u64)~1u, (u64)dm)) return false;
    memcpy(&x, dm + 172, 4); memcpy(&y, dm + 176, 4);
    return w > x || h > y;
}
static u32 mode_closest(const Mode1 *want, Mode1 *out, void *device) {
    if (!want->fmt && !device) return DXGI_ERROR_INVALID_CALL;
    if (!want->w != !want->h) return DXGI_ERROR_INVALID_CALL;
    Mode1 all[33]; const u32 fmt = want->fmt ? want->fmt : 28; const int n = mode_format(fmt) ? modes(all, 32, fmt) : 0;
    if (!n) return DXGI_ERROR_NOT_FOUND;
    const i64 w = want->w ? want->w : (u32)screen_w, h = want->h ? want->h : (u32)screen_h; i64 best = -1; int at = 0;
    const bool fit = oversized(want->w, want->h);
    for (int i = 0; i < n; i++) {
        i64 a = llabs(all[i].w - w) + llabs(all[i].h - h);
        if (fit && (i64)all[i].w * h != (i64)all[i].h * w) a += 32768;
        if (best < 0 || a < best) best = a, at = i;
    }
    *out = all[at];
    out->scaling = want->scaling;
    return D3D_OK;
}
static void output_desc(u8 *o) { // DXGI_OUTPUT_DESC, 96 byte
    static const char name[] = "\\\\.\\DISPLAY1"; const u32 one = 1; const u64 mon = user("MonitorFromWindow", 2, (u64)0, (u64)1);
    screen_init();
    const Rect r = { 0, 0, screen_w, screen_h };
    memset(o, 0, 96);
    for (int i = 0; name[i]; i++) o[i * 2] = (u8)name[i];
    memcpy(o + 64, &r, 16); memcpy(o + 80, &one, 4); memcpy(o + 84, &one, 4); memcpy(o + 88, &mon, 8);
}
static const u64 REFRESH = 16666667;
M(out, GetDesc) { if (!arg(c, 1)) return E_INVALIDARG; output_desc(P(u8, 1)); return D3D_OK; }
M(out, GetDisplayModeList) { return mode_list(U32(1), P(u32, 3), P(void, 4), sizeof(Mode)); }
M(out, GetDisplayModeList1) { return mode_list(U32(1), P(u32, 3), P(void, 4), sizeof(Mode1)); }
M(out, FindClosestMatchingMode) { Mode1 w = { 0 }, o; if (!arg(c, 1) || !arg(c, 2)) return E_INVALIDARG; memcpy(&w, P(void, 1), sizeof(Mode)); u32 r = mode_closest(&w, &o, P(void, 3)); if (!r) memcpy(P(void, 2), &o, sizeof(Mode)); return r; }
M(out, FindClosestMatchingMode1) { Mode1 o; if (!arg(c, 1) || !arg(c, 2)) return E_INVALIDARG; u32 r = mode_closest(P(Mode1, 1), &o, P(void, 3)); if (!r) *P(Mode1, 2) = o; return r; }
M(out, WaitForVBlank) { const u64 t = (now_ns() / REFRESH + 1) * REFRESH; struct timespec w = { (time_t)(t / 1000000000), (long)(t % 1000000000) }; clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &w, NULL); return D3D_OK; }
// Gamma của màn hình: chỉ có tác dụng khi có swapchain toàn màn hình, như Windows. Lớp Direct3D 10, 11 áp bảng này lúc trình khung.
typedef struct { float scale[3], offset[3], curve[1025][3]; } Gamma; _Static_assert(sizeof(Gamma) == 24 + 1025 * 12, "DXGI_GAMMA_CONTROL");
static Gamma gamma_now; static float gamma_lut[256][3]; static _Atomic u32 gamma_serial, gamma_on; static _Atomic int full_n; static pthread_mutex_t gamma_mu = PTHREAD_MUTEX_INITIALIZER;
static void gamma_line(Gamma *g) { for (int j = 0; j < 3; j++) { g->scale[j] = 1; g->offset[j] = 0; for (int i = 0; i < 1025; i++) g->curve[i][j] = (float)i / 1024; } }
const float *dxgi_gamma(u32 *serial) { if (!atomic_load(&gamma_on) || atomic_load(&full_n) <= 0) return NULL; *serial = atomic_load(&gamma_serial); return gamma_lut[0]; }
M(out, GetGammaControlCapabilities) { // có scale và offset, giá trị 0 tới 1, 1025 điểm cách đều
    u8 *o = P(u8, 1); const u32 yes = 1, n = 1025; const float r[2] = { 1, 0 }; if (!o) return E_INVALIDARG;
    memcpy(o, &yes, 4); memcpy(o + 4, r, 8); memcpy(o + 12, &n, 4); for (int i = 0; i < 1025; i++) { const float x = (float)i / 1024; memcpy(o + 16 + i * 4, &x, 4); }
    return D3D_OK;
}
M(out, SetGammaControl) {
    const Gamma *g = P(Gamma, 1); if (!g) return E_INVALIDARG;
    if (atomic_load(&full_n) <= 0) return DXGI_ERROR_NOT_CURRENTLY_AVAILABLE;
    pthread_mutex_lock(&gamma_mu); gamma_now = *g; bool line = true;
    for (int i = 0; i < 256; i++) for (int j = 0; j < 3; j++) { // như phần cứng: đường cong rồi scale, offset
        const float at = (float)i / 255 * 1024; const int k = at >= 1023 ? 1023 : (int)at; const float a = g->curve[k][j], b = g->curve[k + 1][j]; float v = (a + (b - a) * (at - (float)k)) * g->scale[j] + g->offset[j]; v = v > 0 ? v < 1 ? v : 1 : 0; gamma_lut[i][j] = v; line &= fabsf(v - (float)i / 255) < 1.0f / 1024;
    }
    atomic_fetch_add(&gamma_serial, 1); atomic_store(&gamma_on, !line); pthread_mutex_unlock(&gamma_mu); return D3D_OK;
}
M(out, GetGammaControl) { if (!arg(c, 1)) return E_INVALIDARG; if (atomic_load(&full_n) <= 0) return DXGI_ERROR_NOT_CURRENTLY_AVAILABLE; pthread_mutex_lock(&gamma_mu); if (!atomic_load(&gamma_serial)) gamma_line(&gamma_now); *P(Gamma, 1) = gamma_now; pthread_mutex_unlock(&gamma_mu); return D3D_OK; }

// Chụp màn hình (IDXGIOutputDuplication): lấy điểm ảnh từ màn hình của engine qua GDI, đưa vào một ảnh của thiết bị D3D11 đã gọi
static const Guid iid_dupl[] = { { 0x191cfac3, 0xa341, 0x470d, { 0xb2, 0x6e, 0xa8, 0x64, 0xf4, 0x28, 0x31, 0x9c } } };
typedef struct { Base b; void *device, *tex; u64 dc, bmp; u32 *px; int w, h; u64 seen; bool held, first; } Dupl;
#define gdi(name, n, ...) gcall(api_address("gdi32", name), n, __VA_ARGS__)
static void dupl_destroy(Base *b) { Dupl *d = (Dupl *)b; com_release(d->tex); if (d->dc) gdi("DeleteDC", 1, d->dc); if (d->bmp) gdi("DeleteObject", 1, d->bmp); com_release(d->device); }
M(dup, GetDesc) { const Dupl *d = P(Dupl, 0); u32 v[9] = { (u32)d->w, (u32)d->h, 60, 1, 87, 1, 0, 1, 0 }; if (arg(c, 1)) memcpy(P(void, 1), v, 36); return 0; }
M(dup, AcquireNextFrame) { // timeout, DXGI_OUTDUPL_FRAME_INFO *, IDXGIResource **
    static const Guid res = { 0x035f3ab4, 0x482e, 0x4e50, { 0xb4, 0x1f, 0x8a, 0x7f, 0x8b, 0xd8, 0x96, 0x0b } };
    Dupl *d = P(Dupl, 0); void **o = P(void *, 3); u8 *info = P(u8, 2); const u64 end = now_ns() + (u64)U32(1) * 1000000; u64 f; if (!o || !info) return E_INVALIDARG; *o = NULL; if (d->held) return DXGI_ERROR_INVALID_CALL;
    if (screen_w != d->w || screen_h != d->h) return 0x887A0026u; // DXGI_ERROR_ACCESS_LOST: màn hình đổi chế độ, phải DuplicateOutput lại
    while ((f = screen_frames()) == d->seen && !d->first) { if (now_ns() >= end) return DXGI_ERROR_WAIT_TIMEOUT; nanosleep(&(struct timespec){ 0, 1000000 }, NULL); }
    const u64 screen = user("GetDC", 1, (u64)0); gdi("BitBlt", 9, d->dc, (u64)0, (u64)0, (u64)d->w, (u64)d->h, screen, (u64)0, (u64)0, (u64)0xcc0020); gdi("GdiFlush", 0, (u64)0); user("ReleaseDC", 2, (u64)0, screen);
    for (i64 k = 0; k < (i64)d->w * d->h; k++) d->px[k] |= 0xff000000u;
    void *ctx = NULL; com_call(d->device, 40, 1, (u64[]){ (u64)&ctx }); if (!ctx) return E_FAIL; // GetImmediateContext, rồi UpdateSubresource
    com_call(ctx, 48, 6, (u64[]){ (u64)d->tex, 0, 0, (u64)d->px, (u64)d->w * 4, 0 }); com_release(ctx);
    const u32 r = com_qi(d->tex, &res, o); if (r) return r;
    i32 pt[2] = { 0, 0 }; u64 qpc = 0; kcall("QueryPerformanceCounter", 1, (u64)&qpc); user("GetCursorPos", 1, (u64)pt); const u32 n = d->first ? 1 : (u32)(f - d->seen), tail[8] = { n, n > 1, 0, (u32)pt[0], (u32)pt[1], 1, 16, 0 };
    memcpy(info, &qpc, 8); memcpy(info + 8, &qpc, 8); memcpy(info + 16, tail, 32); d->seen = f; d->first = false; d->held = true; return D3D_OK;
}
M(dup, Dirty) { const Dupl *d = P(Dupl, 0); if (!P(u32, 3)) return E_INVALIDARG; *P(u32, 3) = d->held ? 16 : 0; if (!d->held) return DXGI_ERROR_INVALID_CALL; if (U32(1) < 16) return DXGI_ERROR_MORE_DATA; const Rect r = { 0, 0, d->w, d->h }; memcpy(P(void, 2), &r, 16); return D3D_OK; } // coi như cả màn hình đổi
M(dup, Moves) { if (!P(u32, 3)) return E_INVALIDARG; *P(u32, 3) = 0; return P(Dupl, 0)->held ? D3D_OK : DXGI_ERROR_INVALID_CALL; }
M(dup, Pointer) { if (!P(u32, 3)) return E_INVALIDARG; *P(u32, 3) = 0; return P(Dupl, 0)->held ? D3D_OK : DXGI_ERROR_INVALID_CALL; }
M(dup, Map) { return DXGI_ERROR_UNSUPPORTED; } // ảnh nằm ở GPU: DesktopImageInSystemMemory = FALSE
M(dup, Release) { Dupl *d = P(Dupl, 0); if (!d->held) return DXGI_ERROR_INVALID_CALL; d->held = false; return D3D_OK; }
static u32 duplicate(Output *o, void *device, void **out) {
    static const ApiFn fn[] = { OBJECT_ROWS, dup_GetDesc, dup_AcquireNextFrame, dup_Dirty, dup_Moves, dup_Pointer, dup_Map, dup_Map, dup_Release };
    if (!out) return E_INVALIDARG;
    *out = NULL; void *dev11 = NULL; static const Guid d3d11 = { 0xdb6f6ddb, 0xac77, 0x4e88, { 0x82, 0x53, 0x81, 0x9d, 0xf9, 0xbb, 0xf1, 0x40 } };
    if (!device || com_qi(device, &d3d11, &dev11) || !dev11) return E_INVALIDARG;
    const DxPresent *dp = d3d11_presenter ? d3d11_presenter(dev11) : NULL; Dupl *d = dp ? calloc(1, sizeof *d) : NULL; if (!d) { com_release(dev11); return dp ? E_OUTOFMEMORY : DXGI_ERROR_UNSUPPORTED; }
    screen_init(); d->device = dev11; d->w = screen_w; d->h = screen_h; d->first = true; void *bits = NULL; const i32 bi[10] = { 40, d->w, -d->h, 1 | 32 << 16, 0, 0, 0, 0, 0, 0 };
    d->dc = gdi("CreateCompatibleDC", 1, (u64)0); d->bmp = gdi("CreateDIBSection", 6, d->dc, (u64)bi, (u64)0, (u64)&bits, (u64)0, (u64)0); d->px = bits; d->tex = dp->backbuffer(dev11, (u32)d->w, (u32)d->h, 87, 0x30, 0, 0);
    if (!d->dc || !d->bmp || !bits || !d->tex) { dupl_destroy(&d->b); free(d); return E_OUTOFMEMORY; }
    gdi("SelectObject", 2, d->dc, d->bmp); base_addref(o); base_init(&d->b, com_vtable("IDXGIOutputDuplication", fn, LEN(fn)), iid_dupl, 1, o, dupl_destroy); *out = d; return D3D_OK;
}
M(out, DuplicateOutput) { return duplicate(P(Output, 0), P(void, 1), P(void *, 2)); }
M(out, DuplicateOutput1) { const u32 n = U32(3), *f = P(u32, 4); bool ok = false; if (P(void *, 5)) *P(void *, 5) = NULL; for (u32 i = 0; f && i < n; i++) ok |= f[i] == 87; return !n || !f ? E_INVALIDARG : ok ? duplicate(P(Output, 0), P(void, 1), P(void *, 5)) : DXGI_ERROR_UNSUPPORTED; }
static u32 frame_stats(void *o, u32 shown) { // DXGI_FRAME_STATISTICS
    if (!o) return E_INVALIDARG;
    u64 qpc = 0; const u64 t = now_ns(); const u32 tick = (u32)(t / REFRESH);
    kcall("QueryPerformanceCounter", 1, (u64)&qpc);
    memset(o, 0, 32); memcpy(o, (u32[]){ shown, tick, tick }, 12); memcpy((u8 *)o + 16, &qpc, 8);
    return D3D_OK;
}
M(out, GetFrameStatistics) { return frame_stats(P(void, 1), 0); }
M(out, Overlay) { if (P(u32, 3)) *P(u32, 3) = 0; return D3D_OK; }
M(out, OverlayColor) { if (P(u32, 4)) *P(u32, 4) = 0; return D3D_OK; }
M(out, GetDesc1) { // SDR: 8 bit, Rec.709, 80 tới 300 nit
    u8 *o = P(u8, 1); const u32 v[2] = { 8, 0 }; static const float f[11] = { .640f, .330f, .300f, .600f, .150f, .060f, .3127f, .3290f, .5f, 270, 270 };
    if (!o) return E_INVALIDARG;
    memset(o, 0, 152); output_desc(o); memcpy(o + 96, v, 8); memcpy(o + 104, f, 44);
    return D3D_OK;
}
M(out, HardwareComposition) { if (!P(u32, 1)) return E_INVALIDARG; *P(u32, 1) = 0; return D3D_OK; }
static Output *output_new(Adapter *a) {
    static const ApiFn fn[] = { OBJECT_ROWS, out_GetDesc, out_GetDisplayModeList, out_FindClosestMatchingMode, out_WaitForVBlank, all_ok, all_zero, out_GetGammaControlCapabilities, out_SetGammaControl, out_GetGammaControl, all_unsupported, all_unsupported, out_GetFrameStatistics,
        out_GetDisplayModeList1, out_FindClosestMatchingMode1, all_unsupported, out_DuplicateOutput, all_zero, out_Overlay, out_OverlayColor, out_DuplicateOutput1, out_GetDesc1, out_HardwareComposition };
    Output *o = calloc(1, sizeof(*o));
    if (o) { base_addref(&a->b); base_init(o, com_vtable("IDXGIOutput6", fn, LEN(fn)), iid_output, LEN(iid_output), &a->b, NULL); }
    return o;
}

// ==== GPU ====
#include "gpu_profile.h"
static VigilGpuProfile adapter_profile;
static void gpu_profile_init(void) {
    VigilGpuProfile d = { .vendor = 0x5647, .device = 0x500 };
    const Dev *v = dev_get();
    if (v) {
        const bool own = v->props.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU; const u64 heap = (u64)v->gpu_memory_mb << 20; // GPU chung RAM với CPU: chia đôi, nửa coi như bộ nhớ riêng
        d.name = v->name;
        d.vendor = v->props.vendorID; d.device = v->props.deviceID; d.vram = own ? heap : heap / 2; d.shared = own ? 0 : heap / 2;
        if (tight(v)) { RamInfo r; ram_info(&r); if (r.total / 4 && d.vram > r.total / 4) d.vram = r.total / 4; }
        for (u32 i = 0; own && i < v->mem.memoryHeapCount; i++) if (!(v->mem.memoryHeaps[i].flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT)) d.shared += v->mem.memoryHeaps[i].size;
    } else { d.name = "Vigil Basic Display"; d.flags = 2; }
    if (ram_limit()) { d.vram = MIN(d.vram, ram_limit() / 2); d.shared = MIN(d.shared, ram_limit() / 2); }
    const char *mode = getenv("VG_GPU_PROFILE");
    if (v && mode && (!strcmp(mode, "virtual") || !strcmp(mode, "compat"))) {
        bool compat = !strcmp(mode, "compat");
        d.name = compat ? "Vigil Compatibility GPU" : "Vigil Virtual GPU";
        d.vendor = 0x5647;
        d.device = compat ? 0x502 : 0x501;
    }
    switch (d.vendor) {
    case 0x5647: d.provider = "Vigil"; break;
    case 0x10de: d.provider = "NVIDIA"; break;
    case 0x1002: d.provider = "Advanced Micro Devices, Inc."; break;
    case 0x8086: d.provider = "Intel Corporation"; break;
    case 0x13b5: d.provider = "ARM"; break;
    case 0x5143: d.provider = "Qualcomm"; break;
    case VK_VENDOR_ID_MESA: d.provider = "Mesa"; break;
    default: d.provider = "Unknown"; break;
    }
    // DXGI uses full IDs. PCI fields are 16-bit.
    snprintf(d.hardware, sizeof d.hardware, "PCI\\VEN_%04X&DEV_%04X&SUBSYS_00000000&REV_00", d.vendor & 65535, d.device & 65535);
    snprintf(d.instance, sizeof d.instance, "%s\\3&11583659&0&10", d.hardware);
    adapter_profile = d;
}
const VigilGpuProfile *vigil_gpu_profile(void) {
    static pthread_once_t once = PTHREAD_ONCE_INIT;
    pthread_once(&once, gpu_profile_init);
    return &adapter_profile;
}

static void adapter_desc(const Adapter *a, void *out, int ver) { // DXGI_ADAPTER_DESC, DESC1, DESC2, DESC3 chung phần đầu
    struct { u16 name[128]; u32 vendor, device, subsys, rev; u64 vram, sys, shared; u32 low, high, flags, gfx, compute; } d = { .vendor = 0x5647, .device = 0x500, .low = LUID_LOW, .high = LUID_HIGH };
    const VigilGpuProfile *profile = vigil_gpu_profile();
    a2w(profile->name, -1, d.name, 128);
    d.vendor = profile->vendor; d.device = profile->device; d.flags = profile->flags;
    d.vram = profile->vram; d.shared = profile->shared;
    if (a->warp) { d.vram = 0; memset(d.name, 0, sizeof d.name); a2w("Microsoft Basic Render Driver", -1, d.name, 128); d.vendor = 0x1414; d.device = 0x8c; d.low = LUID_WARP; d.flags = 2; } // DXGI_ADAPTER_FLAG_SOFTWARE: chương trình nhận ra bằng các số này
    memcpy(out, &d, ver == 0 ? 304 : ver == 1 ? 312 : 320);
}
M(adp, EnumOutputs) { void **o = P(void *, 2); if (!o) return E_INVALIDARG; *o = NULL; if (U32(1) || P(Adapter, 0)->warp) return DXGI_ERROR_NOT_FOUND; *o = output_new(P(Adapter, 0)); return *o ? D3D_OK : E_OUTOFMEMORY; }
M(adp, GetDesc) { if (!arg(c, 1)) return E_INVALIDARG; adapter_desc(P(Adapter, 0), P(void, 1), 0); return D3D_OK; }
M(adp, GetDesc1) { if (!arg(c, 1)) return E_INVALIDARG; adapter_desc(P(Adapter, 0), P(void, 1), 1); return D3D_OK; }
M(adp, GetDesc2) { if (!arg(c, 1)) return E_INVALIDARG; adapter_desc(P(Adapter, 0), P(void, 1), 2); return D3D_OK; }
M(adp, CheckInterfaceSupport) {
    const Guid *g = P(Guid, 1);
    if (!g) return E_INVALIDARG;
    if (!guid_eq(g, &IID_D3D10) && !guid_eq(g, &IID_D3D10_1) && !guid_eq(g, &iid_device[0])) return DXGI_ERROR_UNSUPPORTED; // như Windows: chỉ hỏi được về D3D10
    if (P(u64, 2)) *P(u64, 2) = (u64)VIGIL_DISPLAY_VERSION_HIGH << 32 | VIGIL_DISPLAY_VERSION_LOW;
    return D3D_OK;
}
static u64 local_budget(Dev *d) { // máy có VK_EXT_memory_budget thì hỏi thật: phần các app khác đang chiếm đã bị trừ
    if (!d) return 0;
    u64 budget = ((u64)d->gpu_memory_mb << 20) / 10 * 8;
    if (d->mem_budget) {
        VkPhysicalDeviceMemoryBudgetPropertiesEXT b = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_BUDGET_PROPERTIES_EXT }; VkPhysicalDeviceMemoryProperties2 m = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_MEMORY_PROPERTIES_2, .pNext = &b }; u32 at = 0;
        d->vkGetPhysicalDeviceMemoryProperties2(d->phys, &m);
        for (u32 i = 0; i < d->mem.memoryHeapCount; i++) if (d->mem.memoryHeaps[i].flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT && d->mem.memoryHeaps[i].size > (d->mem.memoryHeaps[at].flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT ? d->mem.memoryHeaps[at].size : 0)) at = i;
        if (b.heapBudget[at]) budget = b.heapBudget[at];
    }
    if (tight(d)) { RamInfo r; ram_info(&r); const u64 room = dvk_memory_used() + r.avail / 2, most = r.total / 4; if (r.total) { budget = MIN(budget, MIN(room, most)); opt_count(OPT_MEM_BUDGET, 0); } }
    if (opt_on(OPT_MEM_ROOM) && d->props.deviceType != VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU) {
        RamInfo r; ram_info(&r);
        u64 allowed = dvk_memory_used() + ram_room(&r) / 2;
        if (r.total && allowed < budget) budget = allowed;
    }
    return ram_gpu_budget(budget);
}
M(adp, QueryVideoMemoryInfo) {
    u64 *o = P(u64, 3); Dev *d = dev_get(); u64 budget = 0, used = 0;
    if (!o || U32(1) || U32(2) > 1) return E_INVALIDARG;
    if (d && U32(2) == 0) { budget = local_budget(d); used = dvk_memory_used(); }
    else if (d) for (u32 i = 0; i < d->mem.memoryHeapCount; i++) if (!(d->mem.memoryHeaps[i].flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT)) budget += d->mem.memoryHeaps[i].size / 2;
    if (U32(2) && opt_on(OPT_MEM_ROOM)) {
        RamInfo r; ram_info(&r); u64 cap = ram_room(&r) / 2;
        if (cap < budget) budget = cap;
    }
    if (U32(2)) budget = ram_gpu_budget(budget);
    o[0] = budget; o[1] = used; o[2] = budget / 2; o[3] = U32(2) ? 0 : P(Adapter, 0)->reserve;
    return D3D_OK;
}
// Ngân sách đổi quá 1/16 thì bật sự kiện đã đăng ký; hỏi mỗi giây một lần từ present
typedef struct { u64 event; u32 cookie; } Watch; static Watch watch[16]; static u32 watch_next; static u64 budget_was; static pthread_mutex_t watch_mu = PTHREAD_MUTEX_INITIALIZER;
static void budget_tick(void) {
    static _Atomic u64 next; const u64 t = now_ns(); if (t < atomic_load_explicit(&next, memory_order_relaxed)) return;
    atomic_store(&next, t + 1000000000ull); pthread_mutex_lock(&watch_mu); bool any = false; for (int i = 0; i < 16; i++) any |= watch[i].cookie != 0;
    if (any) { const u64 b = local_budget(dev_get()), gap = b > budget_was ? b - budget_was : budget_was - b; if (!budget_was && !opt_on(OPT_MEM_ROOM)) budget_was = b; else if (gap > budget_was / 16) { budget_was = b; for (int i = 0; i < 16; i++) if (watch[i].cookie) signal_handle(watch[i].event); } }
    pthread_mutex_unlock(&watch_mu);
}
// Khi nạp bản đồ có thể không hề Present trong nhiều giây.
void dxgi_budget_poll(void);
void dxgi_budget_poll(void) { budget_tick(); }
M(adp, WatchBudget) { u32 *o = P(u32, 2); if (!arg(c, 1) || !o) return DXGI_ERROR_INVALID_CALL; *o = 0; pthread_mutex_lock(&watch_mu); for (int i = 0; i < 16 && !*o; i++) if (!watch[i].cookie) watch[i] = (Watch){ arg(c, 1), *o = ++watch_next }; budget_was = local_budget(dev_get()); pthread_mutex_unlock(&watch_mu); if (*o && opt_on(OPT_MEM_ROOM)) ram_start(); return *o ? D3D_OK : E_OUTOFMEMORY; }
M(adp, UnwatchBudget) { pthread_mutex_lock(&watch_mu); for (int i = 0; i < 16; i++) if (watch[i].cookie && watch[i].cookie == U32(1)) watch[i].cookie = 0; pthread_mutex_unlock(&watch_mu); return 0; }
M(adp, SetVideoMemoryReservation) { if (U32(1) || U32(2) > 1 || P(Adapter, 0)->warp) return E_INVALIDARG; if (U32(2) == 0) { if (arg(c, 3) > local_budget(dev_get()) / 2) return E_INVALIDARG; P(Adapter, 0)->reserve = arg(c, 3); } return D3D_OK; }
static _Atomic u64 adapter_vt;
static Adapter *adapter_new(Factory *f, bool warp) {
    static const ApiFn fn[] = { OBJECT_ROWS, adp_EnumOutputs, adp_GetDesc, adp_CheckInterfaceSupport, adp_GetDesc1, adp_GetDesc2, all_cookie2, all_ok, adp_QueryVideoMemoryInfo, adp_SetVideoMemoryReservation, adp_WatchBudget, adp_UnwatchBudget, adp_GetDesc2 };
    Adapter *a = calloc(1, sizeof(*a));
    if (a) { a->warp = warp; base_addref(f); base_init(&a->b, com_vtable("IDXGIAdapter4", fn, LEN(fn)), iid_adapter, LEN(iid_adapter), f, NULL); atomic_store(&adapter_vt, a->b.vt); }
    return a;
}
void *dxgi_default_adapter(void) {
    Factory *f = factory_new(); Adapter *a = f ? adapter_new(f, false) : NULL;
    if (f) base_release(f); // adapter giữ factory
    return a;
}

// ==== IDXGIDevice cho thiết bị D3D11 ====
// Số đếm và QueryInterface là của thiết bị ngoài. Lớp vỏ gắn theo địa chỉ thiết bị và giữ lại dùng lại, nên không có lúc nào phải hủy.
typedef struct Wrap { Base b; struct Wrap *next; void *outer; u32 latency; i32 priority; bool warp; Adapter *adapter; } Wrap; // latency 0: theo mặc định, 3 khung
static Wrap *wraps; static pthread_mutex_t wrap_mu = PTHREAD_MUTEX_INITIALIZER;
static Wrap *wrap_find(void *outer) { Wrap *w = wraps; while (w && w->outer != outer) w = w->next; return w; }
static u32 wrap_latency(void *outer) { pthread_mutex_lock(&wrap_mu); Wrap *w = wrap_find(outer); const u32 n = w && w->latency ? w->latency : 3; pthread_mutex_unlock(&wrap_mu); return n; }
static bool wrap_iid(const Guid *iid) { bool ok = guid_eq(iid, &IID_Object); for (int i = 0; i < LEN(iid_device); i++) ok |= guid_eq(iid, &iid_device[i]); return ok; }
M(dev, qi) { Wrap *w = P(Wrap, 0); void **o = P(void *, 2); if (!o) return E_POINTER; if (wrap_iid(P(Guid, 1))) { com_addref(w->outer); *o = w; return D3D_OK; } return com_qi(w->outer, P(Guid, 1), o); }
M(dev, addref) { return com_addref(P(Wrap, 0)->outer); }
M(dev, release) { return com_release(P(Wrap, 0)->outer); }
static void wrap_forget(Base *b) { pthread_mutex_lock(&wrap_mu); for (Wrap *w = wraps; w; w = w->next) if (w->adapter == (Adapter *)b) w->adapter = NULL; pthread_mutex_unlock(&wrap_mu); }
static Adapter *wrap_adapter(Wrap *w) { // còn ai cầm thì lần nào hỏi cũng là một đối tượng; thiết bị không giữ nó
    pthread_mutex_lock(&wrap_mu);
    Adapter *a = w->adapter; u32 n = a ? atomic_load(&a->b.ref) : 0; while (n && !atomic_compare_exchange_weak(&a->b.ref, &n, n + 1)) {}
    if (!n) { Factory *f = factory_new(); a = w->adapter = f ? adapter_new(f, w->warp) : NULL; if (a) a->b.destroy = wrap_forget; if (f) base_release(f); }
    pthread_mutex_unlock(&wrap_mu); return a;
}
M(dev, get_parent) { Adapter *a = wrap_adapter(P(Wrap, 0)); if (!a) return E_FAIL; u32 r = base_query(&a->b, P(Guid, 1), P(void *, 2)); base_release(&a->b); return r; }
M(dev, GetAdapter) { if (!P(void *, 1)) return E_INVALIDARG; *P(void *, 1) = wrap_adapter(P(Wrap, 0)); return *P(void *, 1) ? D3D_OK : E_FAIL; }
u32 d3d11_surface(void *device, const u32 *desc, u32 usage, void **out) __attribute__((weak)); // nt_d3d11.c
M(dev, CreateSurface) { // DXGI_SURFACE_DESC, số ảnh, DXGI_USAGE, handle chung, IDXGISurface **
    void **o = P(void *, 5); const u32 n = U32(2); if (!P(u32, 1) || !o || !n || !d3d11_surface) return E_INVALIDARG;
    for (u32 i = 0; i < n; i++) o[i] = NULL;
    for (u32 i = 0; i < n; i++) { const u32 r = d3d11_surface(P(Wrap, 0)->outer, P(u32, 1), U32(3), o + i); if (r) { while (i--) { com_release(o[i]); o[i] = NULL; } return r; } }
    return D3D_OK;
}
M(dev, QueryResourceResidency) { if (!P(u32, 2)) return E_INVALIDARG; for (u32 i = 0; i < U32(3); i++) P(u32, 2)[i] = 1; return D3D_OK; } // 1: nằm hẳn trong bộ nhớ GPU
M(dev, SetGPUThreadPriority) { const i32 p = I32(1); if (p < -7 || p > 7) return E_INVALIDARG; P(Wrap, 0)->priority = p; return D3D_OK; }
M(dev, GetGPUThreadPriority) { if (!P(i32, 1)) return E_INVALIDARG; *P(i32, 1) = P(Wrap, 0)->priority; return D3D_OK; }
M(dev, SetMaximumFrameLatency) { if (U32(1) > 16) return DXGI_ERROR_INVALID_CALL; P(Wrap, 0)->latency = U32(1); return D3D_OK; }
M(dev, GetMaximumFrameLatency) { if (!P(u32, 1)) return DXGI_ERROR_INVALID_CALL; *P(u32, 1) = P(Wrap, 0)->latency; return D3D_OK; }
M(dev, ReclaimResources) { if (P(u32, 3)) memset(P(u32, 3), 0, U32(1) * 4ull); return D3D_OK; } // không bao giờ bỏ nội dung nào
M(dev, EnqueueSetEvent) { Dev *d = dev_get(); if (!d || !arg(c, 1)) return E_INVALIDARG; pthread_mutex_lock(&d->queue_mu); d->vkQueueWaitIdle(d->queue); pthread_mutex_unlock(&d->queue_mu); signal_handle(arg(c, 1)); return D3D_OK; }
void dxgi_unwrap_device(void *d3d_device); // lớp Direct3D gọi lúc hủy thiết bị; không gọi thì vỏ được giữ lại và dùng cho thiết bị sau ở cùng địa chỉ
void dxgi_unwrap_device(void *d3d_device) {
    pthread_mutex_lock(&wrap_mu);
    Wrap *w = NULL;
    for (Wrap **p = &wraps; *p; p = &(*p)->next) if ((*p)->outer == d3d_device) { w = *p; *p = w->next; break; }
    pthread_mutex_unlock(&wrap_mu);
    if (w) { priv_clear(&w->b); free(w); }
}
void dxgi_device_warp(void *d3d_device); bool dxgi_adapter_warp(void *adapter);
bool dxgi_adapter_warp(void *adapter) { const u64 vt = atomic_load(&adapter_vt); return vt && *(u64 *)adapter == vt && ((Adapter *)adapter)->warp; }
void dxgi_device_warp(void *d3d_device) { pthread_mutex_lock(&wrap_mu); Wrap *w = wrap_find(d3d_device); if (w) w->warp = true; pthread_mutex_unlock(&wrap_mu); } // thiết bị xin D3D_DRIVER_TYPE_WARP: khai đúng tên bộ vẽ mềm
u32 dxgi_wrap_device(void *d3d_device, const Guid *iid, void **out) {
    static const ApiFn fn[] = { dev_qi, dev_addref, dev_release, o_set_priv, o_set_priv_iface, o_get_priv, dev_get_parent, dev_GetAdapter, dev_CreateSurface, dev_QueryResourceResidency, dev_SetGPUThreadPriority, dev_GetGPUThreadPriority, dev_SetMaximumFrameLatency, dev_GetMaximumFrameLatency,
        all_ok, dev_ReclaimResources, dev_EnqueueSetEvent, all_ok, all_ok, dev_ReclaimResources };
    if (!out) return E_POINTER;
    *out = NULL;
    if (!d3d_device || !iid) return E_INVALIDARG;
    if (!wrap_iid(iid)) return E_NOINTERFACE;
    pthread_mutex_lock(&wrap_mu);
    Wrap *w = wrap_find(d3d_device);
    if (!w && (w = calloc(1, sizeof(*w)))) { base_init(&w->b, com_vtable("IDXGIDevice4", fn, LEN(fn)), iid_device, LEN(iid_device), NULL, NULL); w->outer = d3d_device; w->latency = 3; w->next = wraps; wraps = w; }
    pthread_mutex_unlock(&wrap_mu);
    if (!w) return E_OUTOFMEMORY;
    com_addref(d3d_device);
    *out = w;
    return D3D_OK;
}

// ==== swapchain ====
typedef struct Chain {
    Base b; struct Chain *claim; void *device; const DxPresent *dp; Swap *swap; u64 hwnd; Desc1 d; DescFull full;
    void *buf[16]; u32 made, cur; bool cycle; _Atomic u32 count; // made: số ảnh có thật. cycle: kiểu D3D12, chương trình tự đi lần lượt qua từng ảnh
    u32 latency; u64 sem; u32 src_w, src_h, rotation; float color[4], matrix[6]; u32 space;
    u64 style, ex_style; Rect place; bool covering, switched, keyed;   // cách cửa sổ trước khi phủ màn hình. keyed: Alt+Enter đang được giữ
    bool composition;
    _Atomic bool presented;
} Chain;
static Chain *claims; static pthread_mutex_t claim_mu = PTHREAD_MUTEX_INITIALIZER;
static _Atomic u64 chain_vt;
// DirectComposition Commit uses the private window; never expose it via GetHwnd.
u64 dxgi_chain_window(void *obj) {
    u64 vt = atomic_load(&chain_vt);
    return obj && vt && *(u64 *)obj == vt ? ((Chain *)obj)->hwnd : 0;
}

static bool flip(const Chain *s) { return s->d.effect >= FX_FLIP_SEQUENTIAL; }
static bool chain_format(u32 fmt, bool flips) {
    const DxFmt *df = dx_format(fmt);
    if (!df || df->typeless == fmt || df->bw > 1 || df->depth) return false;
    return !flips || fmt == 28 || fmt == 87 || fmt == 24 || fmt == 10;
}
static void shown(void *who) { Chain *s = who; if (s->sem) kcall("ReleaseSemaphore", 3, s->sem, (u64)1, (u64)0); }
static void buffers_drop(Chain *s) { for (u32 i = 0; i < s->made; i++) { const u32 left = com_release(s->buf[i]); if (left) log_api("dxgi: ảnh nền %u còn %u lượt giữ lúc đổi cỡ", i, left); s->buf[i] = NULL; } s->made = 0; s->cur = 0; }
static u32 buffers_make(Chain *s) {
    const u32 n = flip(s) && (s->cycle || s->dp->rotate) ? s->d.count : 1; // D3D11 không xoay ảnh thì một ảnh là đủ: lúc trình đã chép ra rồi
    const u32 usage = (s->d.usage & 0xffffff) | (s->d.samples > 1 ? s->d.samples << 24 : 0); // khử răng cưa kiểu bitblt: số mẫu đi nhờ trong byte cao
    for (; s->made < n; s->made++) if (!(s->buf[s->made] = s->dp->backbuffer(s->device, s->d.w, s->d.h, s->d.fmt, usage, s->made, s->d.flags))) { buffers_drop(s); return E_OUTOFMEMORY; }
    return D3D_OK;
}
static void fill_size(const Chain *s, u32 *w, u32 *h) { // 0: lấy theo cửa sổ. Hỏi GetClientRect vì cửa sổ còn ẩn cũng phải có cỡ
    Rect r = { 0 };
    if (*w && *h) return;
    user("GetClientRect", 2, s->hwnd, (u64)&r);
    if (!*w) *w = r.r > 0 ? (u32)r.r : 8;
    if (!*h) *h = r.b > 0 ? (u32)r.b : 8;
}

// Phủ kín màn hình: bỏ khung viền, đặt trên cùng. Cho đổi chế độ thì màn hình ảo đổi theo cỡ ảnh, không thì ảnh được giãn ra.
static void display_mode(Chain *s, u32 w, u32 h) {
    u8 dm[256] = { 0 }; const u16 size = 220; const u32 fields = 0x180000; Mode1 m; const Mode1 want = { .w = w, .h = h, .fmt = 28 };
    if (mode_closest(&want, &m, NULL) || (m.w == (u32)screen_w && m.h == (u32)screen_h)) return;
    memcpy(dm + 68, &size, 2); memcpy(dm + 72, &fields, 4); memcpy(dm + 172, &m.w, 4); memcpy(dm + 176, &m.h, 4);
    if (!user("ChangeDisplaySettingsW", 2, (u64)dm, (u64)4)) s->switched = true; // 4: CDS_FULLSCREEN
}
static void cover(Chain *s) { screen_init(); user("SetWindowPos", 7, s->hwnd, ~0ull, (u64)0, (u64)0, (u64)(u32)screen_w, (u64)(u32)screen_h, (u64)0x0060); } // HWND_TOPMOST, FRAMECHANGED | SHOWWINDOW
static void full_enter(Chain *s) {
    if (s->covering) return;
    s->covering = true; atomic_fetch_add(&full_n, 1);
    s->style = user("GetWindowLongPtrW", 2, s->hwnd, (u64)-16); s->ex_style = user("GetWindowLongPtrW", 2, s->hwnd, (u64)-20);
    user("GetWindowRect", 2, s->hwnd, (u64)&s->place);
    if (s->d.flags & SC_MODE_SWITCH) display_mode(s, s->d.w, s->d.h);
    user("SetWindowLongPtrW", 3, s->hwnd, (u64)-16, (s->style & ~0x00cf0000ull) | 0x80000000ull); // bỏ WS_OVERLAPPEDWINDOW, thêm WS_POPUP
    user("SetWindowLongPtrW", 3, s->hwnd, (u64)-20, s->ex_style & ~0x301ull);
    cover(s);
}
static void full_leave(Chain *s) {
    if (!s->covering) return;
    s->covering = false; atomic_fetch_sub(&full_n, 1);
    if (s->switched) { s->switched = false; user("ChangeDisplaySettingsW", 2, (u64)0, (u64)0); }
    if (!user("IsWindow", 1, s->hwnd)) return;
    user("SetWindowLongPtrW", 3, s->hwnd, (u64)-16, s->style); user("SetWindowLongPtrW", 3, s->hwnd, (u64)-20, s->ex_style);
    user("SetWindowPos", 7, s->hwnd, s->ex_style & 8 ? ~0ull : ~0ull - 1, (u64)(i64)s->place.l, (u64)(i64)s->place.t, (u64)(u32)(s->place.r - s->place.l), (u64)(u32)(s->place.b - s->place.t), (u64)0x0070); // NOACTIVATE | FRAMECHANGED | SHOWWINDOW
}
static bool hidden(const Chain *s) { int w = 0, h = 0; return !gui_client_size(s->hwnd, &w, &h) || w <= 0 || h <= 0 || user("IsIconic", 1, s->hwnd); }

static u64 main_hwnd; static u32 main_flags; // MakeWindowAssociation
static void alt_enter(Chain *s) { // Windows tự đổi qua lại toàn màn hình khi bấm Alt+Enter, trừ khi chương trình bảo đừng. Xem phím ngay trước lúc trình khung
    const bool down = user("GetAsyncKeyState", 1, (u64)0x0d) >> 15 & 1 && user("GetAsyncKeyState", 1, (u64)0x12) >> 15 & 1;
    if (down == s->keyed) return;
    s->keyed = down; if (!down || (main_hwnd == s->hwnd && main_flags & 3) || user("GetForegroundWindow", 0, (u64)0) != s->hwnd) return; // DXGI_MWA_NO_WINDOW_CHANGES, NO_ALT_ENTER
    if (s->full.windowed && oversized(s->d.w, s->d.h)) return;
    s->full.windowed = !s->full.windowed; if (s->full.windowed) full_leave(s); else full_enter(s);
}
bool gui_native_occluded(void) __attribute__((weak));
static u32 present_impl(Chain *s, u32 interval, u32 flags) {
    if (!s->made) return E_OUTOFMEMORY; // Resize and its rollback both failed.
    if (interval > 4) return DXGI_ERROR_INVALID_CALL;
    if (flags & 0x200 && (interval || !(s->d.flags & SC_TEARING) || !s->full.windowed)) return DXGI_ERROR_INVALID_CALL;
    const bool out = hidden(s);
    // Visibility probes must not acquire a buffer or alter the chain. The
    // Windows HWND can still have a size while its Android surface is gone.
    if (flags & 1) return out || (gui_native_occluded && gui_native_occluded()) ? DXGI_STATUS_OCCLUDED : D3D_OK;
    if (!s->composition) alt_enter(s);
    budget_tick();
    u32 r = out ? DXGI_STATUS_OCCLUDED : s->dp->present(s->device, s->buf[s->cur], s->swap, (int)interval, flags);
    if (r & 0x80000000u) return r;
    atomic_fetch_add(&s->count, 1);
    if (r == DXGI_STATUS_OCCLUDED) { shown(s); if (interval) { struct timespec w = { 0, REFRESH * interval }; nanosleep(&w, NULL); } } // không ai đưa hình lên: vẫn giữ nhịp để chương trình không quay hết tốc lực
    if (s->made > 1) { if (!s->cycle) s->dp->rotate(s->device, s->buf, (int)s->made); else s->cur = (s->cur + 1) % s->made; }
    if (!s->sem && r != DXGI_STATUS_OCCLUDED) { const u32 n = s->latency ? s->latency : wrap_latency(s->device); if (n < 3) swap_wait_latency(s->swap, (int)n); }
    return r;
}
static u32 present(Chain *s, u32 interval, u32 flags) {
    u32 hr = present_impl(s, interval, flags);
    // Never log every frame or count a visibility probe as a displayed frame.
    if (hr >> 31) history_graphics("dxgi_present_error", hr);
    else if (!(flags & 1) && atomic_load(&s->count) == 1)
        history_graphics("dxgi_first_present", hr);
    if (!(flags & 1) && hr == D3D_OK &&
        !atomic_load_explicit(&s->presented, memory_order_relaxed) &&
        !atomic_exchange_explicit(&s->presented, true, memory_order_relaxed))
        history_graphics("dxgi_present_ok", hr);
    return hr;
}
static u32 resize_impl(Chain *s, u32 count, u32 w, u32 h, u32 fmt, u32 flags) {
    if (s->composition && (!w || !h)) return DXGI_ERROR_INVALID_CALL;
    if (count > 16 || (count == 1 && flip(s))) return E_INVALIDARG;
    if ((flags ^ s->d.flags) & SC_WAITABLE) return E_INVALIDARG;
    if ((flags ^ s->d.flags) & SC_TEARING) return E_INVALIDARG;
    // UNKNOWN keeps the existing format. Reject bad replacements before dropping the buffers.
    if (fmt && !chain_format(fmt, flip(s))) return E_INVALIDARG;
    fill_size(s, &w, &h);
    if (w > 16384 || h > 16384) return DXGI_ERROR_INVALID_CALL;
    if (!s->cycle && d3d11_back_busy) for (u32 i = 0; i < s->made; i++) if (d3d11_back_busy(s->buf[i])) { log_api("dxgi: ResizeBuffers khi chương trình còn giữ ảnh nền %u", i); return DXGI_ERROR_INVALID_CALL; }
    if (s->cycle && d3d12_back_busy) for (u32 i = 0; i < s->made; i++) if (d3d12_back_busy(s->buf[i])) { log_api("dxgi: ResizeBuffers khi chương trình còn giữ ảnh nền %u", i); return DXGI_ERROR_INVALID_CALL; }
    const Desc1 old = s->d;
    const u32 old_src_w = s->src_w, old_src_h = s->src_h;
    swap_wait_latency(s->swap, 0);
    buffers_drop(s);
    s->d.w = w; s->d.h = h; s->d.flags = flags;
    if (count) s->d.count = count;
    if (fmt) s->d.fmt = fmt;
    s->src_w = w; s->src_h = h;
    const u32 r = buffers_make(s);
    if (r) {
        s->d = old;
        s->src_w = old_src_w;
        s->src_h = old_src_h;
        u32 rollback = buffers_make(s);
        history_graphics("dxgi_resize_rollback", rollback);
    }
    else if (s->composition)
        user("SetWindowPos", 7, s->hwnd, (u64)0, (u64)0, (u64)0, (u64)w, (u64)h, (u64)0x16);
    else if (oversized(w, h)) fprintf(stderr, "Vigil Optics: ResizeBuffers %ux%u vượt màn hình ảo\n", w, h);
    log_api("dxgi: đổi cỡ ảnh nền %ux%u, dạng %u, %u ảnh: %08x", w, h, s->d.fmt, s->d.count, r);
    return r;
}
static u32 resize(Chain *s, u32 count, u32 w, u32 h, u32 fmt, u32 flags) {
    u32 hr = resize_impl(s, count, w, h, fmt, flags);
    if (hr) history_graphics("dxgi_resize_error", hr);
    return hr;
}
// Mỗi cửa sổ chỉ nhận một swapchain kiểu flip một lúc
static bool chain_claim(Chain *s) {
    pthread_mutex_lock(&claim_mu); Chain *o = claims; while (o && o->hwnd != s->hwnd) o = o->claim;
    if (!o) { s->claim = claims; claims = s; }
    pthread_mutex_unlock(&claim_mu); return !o;
}
static void chain_unclaim(Chain *s) { pthread_mutex_lock(&claim_mu); for (Chain **p = &claims; *p; p = &(*p)->claim) if (*p == s) { *p = s->claim; break; } pthread_mutex_unlock(&claim_mu); }
static void chain_destroy(Base *b) {
    Chain *s = (Chain *)b;
    full_leave(s);
    swap_free(s->swap); // chờ khung cuối lên màn hình
    chain_unclaim(s);
    buffers_drop(s);
    if (s->sem) handle_close(s->sem);
    if (s->composition && user("IsWindow", 1, s->hwnd))
        user("DestroyWindow", 1, s->hwnd);
    com_release(s->device);
}
static Output *chain_output(void) { Adapter *a = dxgi_default_adapter(); Output *o = a ? output_new(a) : NULL; if (a) base_release(&a->b); return o; }
#define S Chain *s = P(Chain, 0)
M(sc, GetDevice) { S; return com_qi(s->cycle && d3d12_queue_device ? d3d12_queue_device(s->device) : s->device, P(Guid, 1), P(void *, 2)); } // Direct3D 12: trả thiết bị, không phải hàng đợi
M(sc, Present) { S; return present(s, U32(1), U32(2)); }
M(sc, Present1) { S; return present(s, U32(1), U32(2)); } // vùng bẩn và vùng cuộn chỉ là gợi ý: luôn đưa cả ảnh
M(sc, GetBuffer) {
    S;
    if (!P(void *, 3)) return DXGI_ERROR_INVALID_CALL;
    *P(void *, 3) = NULL;
    const u32 i = U32(1);
    // D3D11: kiểu DISCARD chỉ cho cầm ảnh 0, kiểu tuần tự cho xem mọi ảnh. D3D12: mọi ảnh.
    u32 hr = i >= (s->cycle || s->d.effect == FX_FLIP_SEQUENTIAL || s->d.effect == 1 ? s->d.count : 1) ? DXGI_ERROR_INVALID_CALL :
        !s->made ? E_OUTOFMEMORY : com_qi(s->buf[i < s->made ? i : 0], P(Guid, 2), P(void *, 3));
    if (hr) history_graphics("dxgi_get_buffer_error", hr);
    return hr;
}
M(sc, SetFullscreenState) {
    S;
    if (s->composition) return DXGI_ERROR_INVALID_CALL;
    if (!U32(1) && arg(c, 2)) return DXGI_ERROR_INVALID_CALL;
    if (U32(1) && (oversized(s->d.w, s->d.h) || user("IsIconic", 1, s->hwnd)))
        return DXGI_ERROR_NOT_CURRENTLY_AVAILABLE;
    s->full.windowed = !U32(1);
    if (U32(1)) full_enter(s); else full_leave(s);
    return D3D_OK;
}
M(sc, GetFullscreenState) { S; if (P(u32, 1)) *P(u32, 1) = !s->full.windowed; if (P(void *, 2)) *P(void *, 2) = s->full.windowed ? NULL : chain_output(); return D3D_OK; }
M(sc, GetDesc) { S; if (!arg(c, 1)) return E_INVALIDARG; *P(Desc0, 1) = (Desc0){ { s->d.w, s->d.h, s->full.num, s->full.den, s->d.fmt, s->full.scan, s->full.scaling }, s->d.samples, s->d.quality, s->d.usage, s->d.count, s->hwnd, s->full.windowed, s->d.effect, s->d.flags }; return D3D_OK; }
M(sc, GetDesc1) { S; if (!arg(c, 1)) return E_INVALIDARG; *P(Desc1, 1) = s->d; return D3D_OK; }
M(sc, GetFullscreenDesc) { S; if (!arg(c, 1)) return E_INVALIDARG; *P(DescFull, 1) = s->full; return D3D_OK; }
M(sc, ResizeBuffers) { S; return resize(s, U32(1), U32(2), U32(3), U32(4), U32(5)); }
M(sc, ResizeBuffers1) { S; return resize(s, U32(1), U32(2), U32(3), U32(4), U32(5)); } // một GPU, một hàng đợi: mặt nạ và danh sách hàng đợi không đổi gì
M(sc, ResizeTarget) {
    S; const Mode *m = P(Mode, 1);
    if (s->composition) return DXGI_ERROR_INVALID_CALL;
    if (!m || oversized(m->w, m->h)) return DXGI_ERROR_INVALID_CALL;
    if (!s->full.windowed) { if (s->d.flags & SC_MODE_SWITCH && m->w && m->h) display_mode(s, m->w, m->h); cover(s); return D3D_OK; }
    if (!m->w || !m->h) return D3D_OK;
    Rect r = { 0, 0, (i32)m->w, (i32)m->h };
    user("AdjustWindowRectEx", 4, (u64)&r, user("GetWindowLongPtrW", 2, s->hwnd, (u64)-16), user("GetMenu", 1, s->hwnd) != 0 ? (u64)1 : (u64)0, user("GetWindowLongPtrW", 2, s->hwnd, (u64)-20));
    user("SetWindowPos", 7, s->hwnd, (u64)0, (u64)0, (u64)0, (u64)(u32)(r.r - r.l), (u64)(u32)(r.b - r.t), (u64)0x0016); // NOMOVE | NOZORDER | NOACTIVATE
    return D3D_OK;
}
M(sc, GetContainingOutput) { if (!P(void *, 1)) return E_INVALIDARG; *P(void *, 1) = chain_output(); return *P(void *, 1) ? D3D_OK : E_OUTOFMEMORY; }
M(sc, GetFrameStatistics) { S; return frame_stats(P(void, 1), atomic_load(&s->count)); }
M(sc, GetLastPresentCount) { S; if (!P(u32, 1)) return E_INVALIDARG; *P(u32, 1) = atomic_load(&s->count); return D3D_OK; }
M(sc, GetHwnd) { S; if (!P(u64, 1)) return E_INVALIDARG; *P(u64, 1) = s->composition ? 0 : s->hwnd; return s->composition ? DXGI_ERROR_INVALID_CALL : D3D_OK; }
M(sc, GetCoreWindow) { if (P(void *, 2)) *P(void *, 2) = NULL; return DXGI_ERROR_INVALID_CALL; }
M(sc, GetRestrictToOutput) { if (!P(void *, 1)) return E_INVALIDARG; *P(void *, 1) = NULL; return D3D_OK; }
M(sc, SetBackgroundColor) { S; if (!arg(c, 1)) return E_INVALIDARG; memcpy(s->color, P(void, 1), 16); return D3D_OK; }
M(sc, GetBackgroundColor) { S; if (!arg(c, 1)) return E_INVALIDARG; memcpy(P(void, 1), s->color, 16); return D3D_OK; }
M(sc, SetRotation) { S; if (!flip(s) || U32(1) < 1 || U32(1) > 4) return DXGI_ERROR_INVALID_CALL; if (U32(1) != 1) return DXGI_ERROR_UNSUPPORTED; s->rotation = 1; return D3D_OK; }
M(sc, GetRotation) { S; if (!P(u32, 1)) return E_INVALIDARG; if (!flip(s)) return DXGI_ERROR_INVALID_CALL; *P(u32, 1) = s->rotation; return D3D_OK; }
M(sc, SetSourceSize) { S; if (!U32(1) || !U32(2) || U32(1) > s->d.w || U32(2) > s->d.h) return DXGI_ERROR_INVALID_CALL; s->src_w = U32(1); s->src_h = U32(2); return D3D_OK; }
M(sc, GetSourceSize) { S; if (!P(u32, 1) || !P(u32, 2)) return E_INVALIDARG; *P(u32, 1) = s->src_w; *P(u32, 2) = s->src_h; return D3D_OK; }
M(sc, SetMaximumFrameLatency) {
    S; const u32 n = U32(1);
    if (!s->sem) return DXGI_ERROR_INVALID_CALL; // chỉ swapchain có đối tượng chờ mới chỉnh riêng được
    if (!n || n > 4096) return DXGI_ERROR_INVALID_CALL;
    if (n > s->latency) kcall("ReleaseSemaphore", 3, s->sem, (u64)(n - s->latency), (u64)0);
    for (u32 i = n; i < s->latency; i++) kcall("WaitForSingleObject", 2, s->sem, (u64)0);
    s->latency = n;
    return D3D_OK;
}
M(sc, GetMaximumFrameLatency) { S; if (!P(u32, 1)) return E_INVALIDARG; if (!s->sem) return DXGI_ERROR_INVALID_CALL; *P(u32, 1) = s->latency; return D3D_OK; }
M(sc, GetFrameLatencyWaitableObject) { S; Obj *o = s->sem ? handle_get(s->sem, OBJ_SEMAPHORE) : NULL; if (!o) return 0; const u64 h = handle_new(o); if (!h) obj_put(o); return h; } // chương trình tự đóng handle của nó
M(sc, SetMatrixTransform) { S; if (!arg(c, 1)) return E_INVALIDARG; if (!s->composition) return DXGI_ERROR_INVALID_CALL; memcpy(s->matrix, P(void, 1), 24); return D3D_OK; }
M(sc, GetMatrixTransform) { S; if (!arg(c, 1)) return E_INVALIDARG; memcpy(P(void, 1), s->matrix, 24); return D3D_OK; }
M(sc, GetCurrentBackBufferIndex) { S; return s->cur; }
static bool space_ok(const Chain *s, u32 cs) { return s->d.fmt == 10 ? cs == 1 || cs == 0 : cs == 0; } // SDR: RGB gamma 2.2, và scRGB cho ảnh số thực
M(sc, CheckColorSpaceSupport) { S; if (!P(u32, 2)) return E_INVALIDARG; *P(u32, 2) = space_ok(s, U32(1)); return D3D_OK; }
M(sc, SetColorSpace1) { S; if (!space_ok(s, U32(1))) return E_INVALIDARG; s->space = U32(1); swap_scrgb(s->swap, s->space == 1); return D3D_OK; }
M(sc, SetHDRMetaData) { const u32 t = U32(1); if (t > 2 || (t && !arg(c, 3))) return E_INVALIDARG; return D3D_OK; } // màn hình SDR: nhận rồi bỏ qua như Windows

static u32 chain_new_impl(Factory *f, void *device, u64 hwnd, const Desc1 *d, const DescFull *full, Chain **out) {
    static const ApiFn fn[] = { OBJECT_ROWS, sc_GetDevice, sc_Present, sc_GetBuffer, sc_SetFullscreenState, sc_GetFullscreenState, sc_GetDesc, sc_ResizeBuffers, sc_ResizeTarget, sc_GetContainingOutput, sc_GetFrameStatistics, sc_GetLastPresentCount,
        sc_GetDesc1, sc_GetFullscreenDesc, sc_GetHwnd, sc_GetCoreWindow, sc_Present1, all_zero, sc_GetRestrictToOutput, sc_SetBackgroundColor, sc_GetBackgroundColor, sc_SetRotation, sc_GetRotation,
        sc_SetSourceSize, sc_GetSourceSize, sc_SetMaximumFrameLatency, sc_GetMaximumFrameLatency, sc_GetFrameLatencyWaitableObject, sc_SetMatrixTransform, sc_GetMatrixTransform,
        sc_GetCurrentBackBufferIndex, sc_CheckColorSpaceSupport, sc_SetColorSpace1, sc_ResizeBuffers1, sc_SetHDRMetaData };
    int w, h; u32 r;
    *out = NULL;
    if (!device || !d) return DXGI_ERROR_INVALID_CALL;
    if (!hwnd || !gui_client_size(hwnd, &w, &h)) return DXGI_ERROR_INVALID_CALL;
    const bool flips = d->effect >= FX_FLIP_SEQUENTIAL;
    if (d->effect > FX_FLIP_DISCARD || d->effect == 2 || !d->count || d->count > 16) return DXGI_ERROR_INVALID_CALL;
    if (!d->samples || !chain_format(d->fmt, false)) return E_INVALIDARG;
    if (d->samples > 32 || !chain_format(d->fmt, flips) || d->w > 16384 || d->h > 16384) return DXGI_ERROR_INVALID_CALL;
    if (flips && (d->count < 2 || d->samples > 1)) return DXGI_ERROR_INVALID_CALL;
    if (!flips && d->flags & (SC_WAITABLE | SC_TEARING)) return DXGI_ERROR_INVALID_CALL;
    pthread_mutex_lock(&wrap_mu); // con trỏ IDXGIDevice cũng được nhận: đổi về thiết bị thật
    for (Wrap *x = wraps; x; x = x->next) if ((void *)x == device) { device = x->outer; break; }
    pthread_mutex_unlock(&wrap_mu);
    const DxPresent *dp = d3d11_presenter ? d3d11_presenter(device) : NULL; bool twelve = false;
    if (!dp && d3d12_presenter && (dp = d3d12_presenter(device))) twelve = true;
    if (!dp) { log_api("dxgi: %p không phải thiết bị Direct3D 10, 11 hay hàng đợi Direct3D 12", device); return E_NOINTERFACE; }
    if (twelve && !flips) return DXGI_ERROR_INVALID_CALL;
    Dev *v = dev_get(); Chain *s = v ? calloc(1, sizeof(*s)) : NULL;
    if (!s) return E_OUTOFMEMORY;
    s->dp = dp; s->cycle = twelve; s->device = device; s->hwnd = hwnd; s->d = *d; s->rotation = 1; s->matrix[0] = s->matrix[3] = 1;
    s->full = full ? *full : (DescFull){ .windowed = 1 };
    fill_size(s, &s->d.w, &s->d.h); s->src_w = s->d.w; s->src_h = s->d.h;
    if (flips && !chain_claim(s)) { log_api("dxgi: cửa sổ đã có swapchain kiểu flip"); free(s); return 0x80070005; } // E_ACCESSDENIED
    if (!(s->swap = swap_new(v, hwnd))) { chain_unclaim(s); free(s); return E_OUTOFMEMORY; }
    if ((r = buffers_make(s))) { swap_free(s->swap); chain_unclaim(s); free(s); return r; }
    if (d->flags & SC_WAITABLE) { s->latency = 1; s->sem = kcall("CreateSemaphoreW", 4, (u64)0, (u64)1, (u64)4097, (u64)0); swap_notify(s->swap, shown, s); }
    com_addref(device);
    base_addref(f);
    base_init(&s->b, com_vtable("IDXGISwapChain4", fn, LEN(fn)), iid_chain, LEN(iid_chain), f, chain_destroy); s->b.sub = true;
    atomic_store(&chain_vt, s->b.vt);
    log_api("dxgi: swapchain %ux%u, dạng %u, %u ảnh, kiểu %u, cờ %x", s->d.w, s->d.h, s->d.fmt, s->d.count, s->d.effect, s->d.flags);
    if (oversized(s->d.w, s->d.h)) {
        fprintf(stderr, "Vigil Optics: swapchain %ux%u vượt màn hình ảo, giữ cửa sổ\n", s->d.w, s->d.h);
        s->full.windowed = 1;
    }
    if (!s->full.windowed) full_enter(s);
    *out = s;
    return D3D_OK;
}

static u32 chain_new(Factory *f, void *device, u64 hwnd, const Desc1 *d, const DescFull *full, Chain **out) {
    const int kind = device && d3d12_swap_kind ? d3d12_swap_kind(device) : 0; i32 w, h; u32 hr; // Direct3D 12: chỉ nhận hàng đợi đồ hoạ, và mọi mô tả sai đều cùng một mã lỗi
    if (kind == 2) hr = DXGI_ERROR_INVALID_CALL; else if (kind && hwnd && !gui_client_size(hwnd, &w, &h)) hr = 0x80070005u; else hr = chain_new_impl(f, device, hwnd, d, full, out);
    if (kind && hr == E_INVALIDARG) hr = DXGI_ERROR_INVALID_CALL;
    history_graphics("dxgi_create_chain", hr);
    return hr;
}

// ==== factory ====
static u32 enum_adapter(Factory *f, u32 i, bool warp, const Guid *iid, void **out) {
    if (!out) return DXGI_ERROR_INVALID_CALL;
    *out = NULL;
    if (i) return DXGI_ERROR_NOT_FOUND; // Windows còn liệt kê bộ vẽ mềm sau GPU; ở đây chỉ lấy được qua EnumWarpAdapter
    Adapter *a = adapter_new(f, warp);
    if (!a) return E_OUTOFMEMORY;
    if (!iid) { *out = a; return D3D_OK; }
    const u32 r = base_query(&a->b, iid, out);
    base_release(&a->b);
    return r;
}
M(fac, EnumAdapters) { return enum_adapter(P(Factory, 0), U32(1), false, NULL, P(void *, 2)); }
M(fac, MakeWindowAssociation) { if (U32(2) > 7) return DXGI_ERROR_INVALID_CALL; main_hwnd = arg(c, 1); main_flags = U32(2); return D3D_OK; }
M(fac, GetWindowAssociation) { if (!P(u64, 1)) return DXGI_ERROR_INVALID_CALL; *P(u64, 1) = main_hwnd; return D3D_OK; }
M(fac, CreateSwapChain) {
    const Desc0 *d = P(Desc0, 2); Chain **o = P(Chain *, 3);
    if (!d || !o) return DXGI_ERROR_INVALID_CALL;
    const Desc1 n = { d->mode.w, d->mode.h, d->mode.fmt, 0, d->samples, d->quality, d->usage, d->count, 0, d->effect, 3, d->flags }; const DescFull f = { d->mode.num, d->mode.den, d->mode.scan, d->mode.scaling, d->windowed != 0 };
    return chain_new(P(Factory, 0), P(void, 1), d->hwnd, &n, &f, o);
}
M(fac, CreateSwapChainForHwnd) { Chain **o = P(Chain *, 6); return !o || !arg(c, 3) ? DXGI_ERROR_INVALID_CALL : chain_new(P(Factory, 0), P(void, 1), arg(c, 2), P(Desc1, 3), P(DescFull, 4), o); }
M(fac, CreateSwapChainForCoreWindow) { if (!P(void *, 5) || !arg(c, 1) || !arg(c, 2) || !arg(c, 3)) return DXGI_ERROR_INVALID_CALL; *P(void *, 5) = NULL; return E_NOINTERFACE; } // không có CoreWindow nào trong engine: đối tượng đưa vào chắc chắn không phải
M(fac, CreateSwapChainForComposition) {
    if (!P(void *, 4) || !arg(c, 1) || !arg(c, 2)) return DXGI_ERROR_INVALID_CALL;
    *P(void *, 4) = NULL;
    const Desc1 *d = P(Desc1, 2);
    if (!d->w || !d->h || d->w > 16384 || d->h > 16384 || d->scaling ||
        (d->effect != FX_FLIP_SEQUENTIAL && d->effect != FX_FLIP_DISCARD) || d->samples != 1 || d->quality ||
        d->alpha > 3 || d->stereo || arg(c, 3)) {
        history_graphics("dxgi_composition_invalid", d->effect);
        return DXGI_ERROR_INVALID_CALL;
    }
    // Hidden WS_POPUP | WS_DISABLED. DirectComposition reparents and shows
    // it at Commit. Present still goes through the real Vulkan presenter.
    static const u16 cls[] = { 'S','T','A','T','I','C',0 };
    const u64 h = user("CreateWindowExW", 12, (u64)0x08000080, (u64)cls,
        (u64)0, (u64)0x88000000, (u64)0, (u64)0, (u64)d->w, (u64)d->h,
        (u64)0, (u64)0, (u64)0, (u64)0);
    if (!h) {
        history_graphics("dxgi_composition_window_failed", E_FAIL);
        return E_FAIL;
    }
    Chain **out = P(Chain *, 4);
    u32 hr = chain_new(P(Factory, 0), P(void, 1), h, d, NULL, out);
    if (hr) user("DestroyWindow", 1, h);
    else {
        (*out)->composition = true;
        extern void gui_composition_window(u64) __attribute__((weak));
        if (gui_composition_window) gui_composition_window(h);
    }
    history_graphics("dxgi_composition", hr);
    return hr;
}
M(fac, CreateSoftwareAdapter) { if (P(void *, 2)) *P(void *, 2) = NULL; return arg(c, 1) ? DXGI_ERROR_UNSUPPORTED : DXGI_ERROR_INVALID_CALL; }
M(fac, IsCurrent) { return 1; }
M(fac, GetSharedResourceAdapterLuid) { if (!P(u32, 2)) return E_INVALIDARG; P(u32, 2)[0] = LUID_LOW; P(u32, 2)[1] = LUID_HIGH; return D3D_OK; }
M(fac, EnumAdapterByLuid) { return enum_adapter(P(Factory, 0), (U32(1) != LUID_LOW && U32(1) != LUID_WARP) || arg(c, 1) >> 32 != LUID_HIGH ? ~0u : 0, U32(1) == LUID_WARP, P(Guid, 2), P(void *, 3)); }
M(fac, EnumWarpAdapter) { return enum_adapter(P(Factory, 0), 0, true, P(Guid, 1), P(void *, 2)); } // không có bộ vẽ mềm riêng: vẽ bằng GPU thật, khai tên và số như Windows
M(fac, EnumAdapterByGpuPreference) { return enum_adapter(P(Factory, 0), U32(1), false, P(Guid, 3), P(void *, 4)); }
M(fac, CheckFeatureSupport) { if (U32(1) || !P(u32, 2) || U32(3) != 4) return DXGI_ERROR_INVALID_CALL; *P(u32, 2) = 1; return D3D_OK; } // 0: PRESENT_ALLOW_TEARING
M(fac, Register2) { return all_cookie2(c); }
static Factory *factory_new(void) {
    static const ApiFn fn[] = { OBJECT_ROWS, fac_EnumAdapters, fac_MakeWindowAssociation, fac_GetWindowAssociation, fac_CreateSwapChain, fac_CreateSoftwareAdapter, fac_EnumAdapters, fac_IsCurrent,
        all_zero, fac_CreateSwapChainForHwnd, fac_CreateSwapChainForCoreWindow, fac_GetSharedResourceAdapterLuid, all_cookie3, fac_Register2, all_ok, all_cookie3, fac_Register2, all_ok, fac_CreateSwapChainForComposition,
        all_zero, fac_EnumAdapterByLuid, fac_EnumWarpAdapter, fac_CheckFeatureSupport, fac_EnumAdapterByGpuPreference, fac_Register2, all_ok };
    Factory *f = calloc(1, sizeof(*f));
    if (f) base_init(f, com_vtable("IDXGIFactory7", fn, LEN(fn)), iid_factory, LEN(iid_factory), NULL, NULL);
    return f;
}
static u32 factory_make(const Guid *iid, void **out) {
    if (!out) return E_POINTER;
    Factory *f = factory_new();
    if (!f) return E_OUTOFMEMORY;
    const u32 r = base_query(f, iid, out);
    base_release(f);
    return r;
}
M(f, CreateDXGIFactory) { return factory_make(P(Guid, 0), P(void *, 1)); }
M(f, CreateDXGIFactory2) { return factory_make(P(Guid, 1), P(void *, 2)); }
M(f, DXGIGetDebugInterface1) { if (P(void *, 2)) *P(void *, 2) = NULL; return E_NOINTERFACE; } // như máy không cài Graphics Tools
M(f, DXGIDeclareAdapterRemovalSupport) { static _Atomic u32 said; return atomic_exchange(&said, 1) ? DXGI_ERROR_ALREADY_EXISTS : D3D_OK; }

const Api api_dxgi[] = {
    { "dxgi", "CreateDXGIFactory", f_CreateDXGIFactory, NULL }, { "dxgi", "CreateDXGIFactory1", f_CreateDXGIFactory, NULL }, { "dxgi", "CreateDXGIFactory2", f_CreateDXGIFactory2, NULL },
    { "dxgi", "DXGIGetDebugInterface1", f_DXGIGetDebugInterface1, NULL }, { "dxgi", "DXGIDeclareAdapterRemovalSupport", f_DXGIDeclareAdapterRemovalSupport, NULL }, { "dxgi", "DXGIDisableVBlankVirtualization", all_ok, NULL },
    { NULL, NULL, NULL, NULL }
};
