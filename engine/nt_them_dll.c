// Các DLL hệ thống mà chương trình hay nạp thêm nhưng máy này không có thiết bị hay dịch vụ đứng sau: đầu đọc thẻ, TPM, modem, ODBC, tường lửa...
// Mỗi hàm trả đúng điều Windows trả khi thiết bị hay dịch vụ đó vắng mặt; phần nào không cần thiết bị (kiểu media DMO, dxcore, sensapi) thì làm thật.
#include "nt_them_cuaso2.h"
#include "nt_winver.h"
#include <ifaddrs.h>
#include <net/if.h>
#include <netdb.h>
extern bool wow_on __attribute__((weak));
#define WOW32 (&wow_on && wow_on)
#define D(name) static u64 d_##name(__attribute__((unused)) Cpu *c)
#define K(name, v) D(name) { return v; }
#define TODO(name) D(name) { log_api("%s: chưa làm", #name); return E_NOTIMPL; }
static const Guid ID_UNK = { 0, 0, 0, { 0xc0, 0, 0, 0, 0, 0, 0, 0x46 } };
K(zero, 0) K(bad_handle, 6)

// ======== máy chủ COM: lớp nào engine có thì đi qua ole32 ========
D(class_object) {
    if (!P(u64, 2)) return E_INVALIDARG;
    *P(u64, 2) = 0;
    u32 hr = (u32)WIN("ole32", "CoGetClassObject", arg(c, 0), 1, 0, arg(c, 1), arg(c, 2));
    return hr == 0x80040154u ? 0x80040111u : hr; // chưa đăng ký -> DLL này không có lớp đó
}
K(can_unload, S_FALSE)

// ======== msdmo ========
typedef struct { Guid major, sub; u32 fixed, temporal, sample; Guid format; u64 unk; u32 cb, pad; u64 fmt; } Media;
_Static_assert(sizeof(Media) == 88, "DMO_MEDIA_TYPE");
static u32 media_init(Media *m, u32 cb) { memset(m, 0, sizeof *m); if (cb) { m->fmt = (u64)proc_alloc(cb, true); if (!m->fmt) return E_OUTOFMEMORY; m->cb = cb; } return 0; }
static void media_free(Media *m) { com_release((void *)m->unk); m->unk = 0; proc_free((void *)m->fmt); m->fmt = 0; m->cb = 0; }
static u32 media_copy(Media *to, const Media *from) {
    Media m = *from;
    if (m.fmt && m.cb) { void *p = proc_alloc(m.cb, false); if (!p) return E_OUTOFMEMORY; memcpy(p, (void *)from->fmt, m.cb); m.fmt = (u64)p; } else m.fmt = 0, m.cb = 0;
    com_addref((void *)m.unk); *to = m; return 0;
}
D(MoInitMediaType) { return P(Media, 0) ? media_init(P(Media, 0), U32(1)) : E_POINTER; }
D(MoFreeMediaType) { if (!P(Media, 0)) return E_POINTER; media_free(P(Media, 0)); return 0; }
D(MoCopyMediaType) { return P(Media, 0) && P(Media, 1) ? media_copy(P(Media, 0), P(Media, 1)) : E_POINTER; }
D(MoDeleteMediaType) { if (!P(Media, 0)) return E_POINTER; media_free(P(Media, 0)); proc_free(P(void, 0)); return 0; }
static u32 media_new(u64 *out, const Media *from, u32 cb) {
    if (!out) return E_POINTER;
    Media *m = proc_alloc(sizeof *m, true); if (!m) return E_OUTOFMEMORY;
    u32 hr = from ? media_copy(m, from) : media_init(m, cb);
    if (hr) { proc_free(m); m = NULL; }
    *out = (u64)m; return hr;
}
D(MoCreateMediaType) { return media_new(P(u64, 0), NULL, U32(1)); }
D(MoDuplicateMediaType) { return P(Media, 1) ? media_new(P(u64, 0), P(Media, 1), 0) : E_POINTER; }
// DMO đăng ký dưới HKCR\DirectShow\MediaObjects\{lớp}; máy mới cài không có mục nào
static void dmo_key(const Guid *g, char *o, size_t cap) {
    snprintf(o, cap, "DirectShow\\MediaObjects\\%08x-%04x-%04x-%02x%02x-%02x%02x%02x%02x%02x%02x", g->a, g->b, g->c, g->d[0], g->d[1], g->d[2], g->d[3], g->d[4], g->d[5], g->d[6], g->d[7]);
}
enum { HKCR = 0x80000000u };
D(DMORegister) {
    if (!P(void, 0) || !P(Guid, 1)) return E_INVALIDARG;
    char k[160]; dmo_key(P(Guid, 1), k, sizeof k); u16 w[160]; a2w(k, -1, w, 160);
    u32 e = (u32)WIN("advapi32", "RegSetValueW", HKCR, (u64)w, 1, arg(c, 0), wlen(P(u16, 0)) * 2);
    return e ? 0x80070000u | e : 0;
}
D(DMOUnregister) { if (!P(Guid, 0)) return E_INVALIDARG; char k[160]; dmo_key(P(Guid, 0), k, sizeof k); return WIN("advapi32", "RegDeleteKeyA", HKCR, (u64)k) ? S_FALSE : 0; }
D(DMOGetName) {
    if (!P(Guid, 0) || !P(u16, 1)) return E_INVALIDARG;
    char k[160]; dmo_key(P(Guid, 0), k, sizeof k); u16 w[160]; a2w(k, -1, w, 160); i32 cb = 160;
    *P(u16, 1) = 0;
    return WIN("advapi32", "RegQueryValueW", HKCR, (u64)w, arg(c, 1), (u64)&cb) ? E_FAIL : 0;
}
D(DMOGetTypes) { if (P(u32, 2)) *P(u32, 2) = 0; if (P(u32, 5)) *P(u32, 5) = 0; return E_FAIL; }
M(dmos, Next) { if (!P(u64, 2) && U32(1)) return E_POINTER; if (P(u32, 4)) *P(u32, 4) = 0; return U32(1) ? S_FALSE : 0; }
M(dmos, Skip) { return U32(1) ? S_FALSE : 0; }
M(dmos, Reset) { return 0; }
M(dmos, Clone);
static const Guid ID_DMOS[] = { { 0x2c3cd98a, 0x2bfa, 0x4a53, { 0x9c, 0x27, 0x52, 0x49, 0xba, 0x64, 0xba, 0x0f } } };
static const ApiFn vt_dmos[] = { o_QueryInterface, o_AddRef, o_Release, dmos_Next, dmos_Skip, dmos_Reset, dmos_Clone };
M(dmos, Clone) { OUT(1); GIVE(ob_new(sizeof(Ob), VT(dmos, "IEnumDMO"), ID_DMOS, 1, NULL)); }
D(DMOEnum) { OUT(6); GIVE(ob_new(sizeof(Ob), VT(dmos, "IEnumDMO"), ID_DMOS, 1, NULL)); }

// ======== dxcore: danh sách bộ xử lý đồ họa lấy từ dxgi ========
typedef struct { u16 name[128]; u32 vendor, device, subsys, rev; u64 vram, sysmem, shared; u32 luid[2]; u32 flags, pad; } DxDesc; // DXGI_ADAPTER_DESC1
typedef struct { Ob o; u64 dxgi; DxDesc d; } DxAdapter;
typedef struct { Ob o; int n; DxAdapter *a[16]; } DxList;
static const Guid ID_DXF[] = { { 0x78ee5945, 0xc36e, 0x4b13, { 0xa6, 0x69, 0, 0x5d, 0xd1, 0x1c, 0x0f, 0x06 } } }, ID_DXL[] = { { 0x526c7776, 0x40e9, 0x459b, { 0xb7, 0x11, 0xf3, 0x2a, 0xd7, 0x6d, 0xfc, 0x28 } } },
    ID_DXA[] = { { 0xf0db4c7f, 0xfe5a, 0x42a2, { 0xbd, 0x62, 0xf2, 0xa6, 0xcf, 0x6f, 0xc8, 0x3e } } },
    DX_ATTR[] = { { 0x8c47866b, 0x7583, 0x450d, { 0xf0, 0xf0, 0x6b, 0xad, 0xa8, 0x95, 0xaf, 0x4b } }, { 0x0c9ece4d, 0x2f6e, 0x4f01, { 0x8c, 0x96, 0xe8, 0x9e, 0x33, 0x1b, 0x47, 0xb1 } }, { 0x248e2800, 0xa793, 0x4724, { 0xab, 0xaa, 0x23, 0xa6, 0xde, 0x1b, 0xe0, 0x90 } } };
static Ob dx_factory; // chỉ một cái cho cả tiến trình, sống mãi
static void dxa_fin(void *p) { com_release((void *)((DxAdapter *)p)->dxgi); }
static void dxl_fin(void *p) { DxList *l = p; for (int i = 0; i < l->n; i++) ob_put(l->a[i]); }
static u32 dx_give(void *o, const Guid *iid, void **out) { const u32 hr = o ? ob_qi(o, iid, out) : E_OUTOFMEMORY; ob_put(o); return hr; }
M(dxa, IsValid) { return 1; }
M(dxa, HasAttribute) { for (int i = 0; i < 3 && P(Guid, 1); i++) if (guid_eq(P(Guid, 1), &DX_ATTR[i])) return !(P(DxAdapter, 0)->d.flags & 2) || i; return 0; }
static u32 dx_size(u32 p) { static const u8 z[] = { 8, 8, 0, 16, 4, 2, 2, 8, 8, 8, 1, 1, 1, 1, 20 }; return p < sizeof z ? z[p] : 0; }
static u32 dx_name(const DxAdapter *a, char *b, size_t cap) { w2a(a->d.name, 128, b, cap); return (u32)strlen(b) + 1; }
M(dxa, HasProperty) { return U32(1) < 15; }
M(dxa, GetPropertySize) { char b[400]; if (!P(u64, 2)) return E_POINTER; if (U32(1) > 14) return 0x80070032u; *P(u64, 2) = U32(1) == 2 ? dx_name(P(DxAdapter, 0), b, sizeof b) : dx_size(U32(1)); return 0; }
M(dxa, GetProperty) {
    const DxAdapter *a = P(DxAdapter, 0); const u32 p = U32(1); u8 b[400] = { 0 }; u32 n = dx_size(p);
    if (!P(void, 3)) return E_POINTER;
    if (p > 14) return 0x80070032u;
    const bool soft = a->d.flags & 2;
    switch (p) {
    case 0: memcpy(b, a->d.luid, 8); break;
    case 1: { static const Guid dev = { 0x54ec77fa, 0x1377, 0x44e6, { 0x8c, 0x32, 0x88, 0xfd, 0x5f, 0x44, 0xc8, 0x4c } }; com_call((void *)a->dxgi, 9, 2, (u64[]){ (u64)&dev, (u64)b }); break; }
    case 2: n = dx_name(a, (char *)b, sizeof b); break;
    case 3: memcpy(b, &a->d.vendor, 16); break;
    case 4: b[0] = 0x8c, b[1] = 0x0a; break; // KMT_DRIVERVERSION_WDDM_2_7 = 2700
    case 7: memcpy(b, &a->d.vram, 8); break;
    case 8: memcpy(b, &a->d.sysmem, 8); break;
    case 9: memcpy(b, &a->d.shared, 8); break;
    case 11: b[0] = !soft; break;
    case 12: b[0] = !soft && a->d.vram < 1u << 29; break;
    case 14: memcpy(b, &a->d.vendor, 8); memcpy(b + 8, (u16 *)&a->d.subsys + 1, 2); memcpy(b + 12, &a->d.subsys, 2); memcpy(b + 16, &a->d.rev, 4); break;
    }
    if (arg(c, 2) < n) return E_INVALIDARG;
    memcpy(P(void, 3), b, n); return 0;
}
M(dxa, HasQuery) { return U32(1) == 1; }
M(dxa, QueryState) {
    if (U32(1) != 1) return 0x80070032u;
    if (!P(u32, 3) || !P(u64, 5)) return E_POINTER;
    if (arg(c, 2) < 8 || arg(c, 4) < 32) return E_INVALIDARG;
    static const Guid a3 = { 0x645967a4, 0x1392, 0x4310, { 0xa7, 0x98, 0x80, 0x53, 0xce, 0x3e, 0x93, 0xfd } }; void *v = NULL;
    u32 hr = com_qi((void *)P(DxAdapter, 0)->dxgi, &a3, &v); if (hr) return hr;
    hr = com_call(v, 14, 3, (u64[]){ P(u32, 3)[0], P(u32, 3)[1], arg(c, 5) }); com_release(v); return hr; // QueryVideoMemoryInfo: cùng bốn số, cùng thứ tự
}
M(dxa, HasSet) { return 0; }
M(dxa, SetState) { return 0x80070032u; }
M(dx, GetFactory) { return ob_qi(&dx_factory, P(Guid, 1), P(void *, 2)); }
static const ApiFn vt_dxa[] = { o_QueryInterface, o_AddRef, o_Release, dxa_IsValid, dxa_HasAttribute, dxa_HasProperty, dxa_GetProperty, dxa_GetPropertySize, dxa_HasQuery, dxa_QueryState, dxa_HasSet, dxa_SetState, dx_GetFactory };
static DxList *dx_list(u32 n, const Guid *want, const u32 *luid);
M(dxl, GetAdapter) { DxList *l = P(DxList, 0); if (!P(u64, 3)) return E_POINTER; *P(u64, 3) = 0; return U32(1) < (u32)l->n ? ob_qi(&l->a[U32(1)]->o, P(Guid, 2), P(void *, 3)) : E_INVALIDARG; }
M(dxl, Count) { return (u32)P(DxList, 0)->n; }
M(dxl, IsStale) { return 0; }
static __thread const u32 *dx_prefs; static __thread u32 dx_nprefs;
static u64 dx_rank(const DxAdapter *a, u32 p) { return p == 0 ? !(a->d.flags & 2) : p == 1 ? !(a->d.flags & 2) && a->d.vram < 1u << 29 : a->d.vram; } // Hardware, MinimumPower, HighPerformance
static int dx_order(const void *x, const void *y) { const DxAdapter *a = *(DxAdapter *const *)x, *b = *(DxAdapter *const *)y; for (u32 i = 0; i < dx_nprefs; i++) { const u64 m = dx_rank(a, dx_prefs[i]), n = dx_rank(b, dx_prefs[i]); if (m != n) return m > n ? -1 : 1; } return 0; }
M(dxl, Sort) { DxList *l = P(DxList, 0); if (!U32(1) || !P(u32, 2)) return E_INVALIDARG; dx_nprefs = U32(1); dx_prefs = P(u32, 2); qsort(l->a, (size_t)l->n, sizeof *l->a, dx_order); return 0; }
M(dxl, HasPreference) { return U32(1) < 3; }
static const ApiFn vt_dxl[] = { o_QueryInterface, o_AddRef, o_Release, dxl_GetAdapter, dxl_Count, dxl_IsStale, dx_GetFactory, dxl_Sort, dxl_HasPreference };
static DxList *dx_list(u32 n, const Guid *want, const u32 *luid) {
    static const Guid f1 = { 0x770aae78, 0xf26f, 0x4dba, { 0xa8, 0x29, 0x25, 0x3c, 0x83, 0xd1, 0xb3, 0x87 } };
    DxList *l = ob_new(sizeof *l, VT(dxl, "IDXCoreAdapterList"), ID_DXL, 1, dxl_fin); void *f = NULL;
    if (!l || WIN("dxgi", "CreateDXGIFactory1", (u64)&f1, (u64)&f) || !f) return l;
    for (u32 i = 0; l->n < 16; i++) {
        void *x = NULL; if (com_call(f, 12, 2, (u64[]){ i, (u64)&x }) || !x) break;
        DxAdapter *a = ob_new(sizeof *a, VT(dxa, "IDXCoreAdapter"), ID_DXA, 1, dxa_fin);
        if (!a) { com_release(x); break; }
        a->dxgi = (u64)x; com_call(x, 10, 1, (u64[]){ (u64)&a->d });
        bool ok = !luid || !memcmp(luid, a->d.luid, 8);
        for (u32 k = 0; k < n && ok; k++) { bool has = false; for (int j = 0; j < 3; j++) has |= guid_eq(&want[k], &DX_ATTR[j]); ok = has; }
        if (ok) l->a[l->n++] = a; else ob_put(a);
    }
    com_release(f); return l;
}
M(dxf, CreateList) { if (!P(u64, 4)) return E_POINTER; *P(u64, 4) = 0; if (!U32(1) || !P(Guid, 2)) return E_INVALIDARG; return dx_give(dx_list(U32(1), P(Guid, 2), NULL), P(Guid, 3), P(void *, 4)); }
M(dxf, ByLuid) {
    if (!P(u64, 3)) return E_POINTER;
    *P(u64, 3) = 0; if (!P(u32, 1)) return E_POINTER;
    DxList *l = dx_list(0, NULL, P(u32, 1)); u32 hr = l && l->n ? ob_qi(&l->a[0]->o, P(Guid, 2), P(void *, 3)) : E_INVALIDARG;
    ob_put(l); return hr;
}
M(dxf, HasNotice) { return U32(1) < 4; }
M(dxf, Register) { static _Atomic u32 next; if (!P(u32, 5) || !arg(c, 3)) return E_POINTER; *P(u32, 5) = atomic_fetch_add(&next, 1) + 1; return 0; } // cấu hình đồ họa không đổi khi đang chạy nên không có gì để báo
M(dxf, Unregister) { return 0; }
static const ApiFn vt_dxf[] = { o_QueryInterface, o_AddRef, o_Release, dxf_CreateList, dxf_ByLuid, dxf_HasNotice, dxf_Register, dxf_Unregister };
D(DXCoreCreateAdapterFactory) {
    if (!P(u64, 1)) return E_POINTER;
    *P(u64, 1) = 0;
    if (WOW32) { log_api("dxcore: chưa có bản 32 bit"); return E_NOTIMPL; }
    static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER; pthread_mutex_lock(&mu);
    if (!dx_factory.vt) { dx_factory.ids = ID_DXF; dx_factory.idn = 1; atomic_store(&dx_factory.ref, 1); dx_factory.vt = VT(dxf, "IDXCoreAdapterFactory"); }
    pthread_mutex_unlock(&mu);
    return ob_qi(&dx_factory, P(Guid, 0), P(void *, 1));
}

// ======== d3d11: đưa thiết bị và mặt vẽ dxgi sang WinRT (Windows.Graphics.Capture, Windows.UI.Composition) ========
// Ba giao diện trên một đối tượng: chính nó, IClosable, IDirect3DDxgiInterfaceAccess. Mỗi giao diện một ô bảng hàm.
typedef struct { u64 vt[3]; _Atomic u32 ref; bool surface; void *dxgi; } Rt;
static const Guid ID_RT[] = { { 0xA37624AB, 0x8D5F, 0x4650, { 0x9D, 0x3E, 0x9E, 0xAE, 0x3D, 0x9B, 0xC6, 0x70 } }, { 0x0BF4A146, 0x13C1, 0x4694, { 0xBE, 0xE3, 0x7A, 0xBF, 0x15, 0xEA, 0xF5, 0x86 } }, { 0xAF86E2E0, 0xB12D, 0x4C6A, { 0x9C, 0x5A, 0xD7, 0xAA, 0x65, 0x10, 0x1E, 0x90 } },
    { 0x30D5A829, 0x7FA4, 0x4026, { 0x83, 0xBB, 0xD7, 0x5B, 0xAE, 0x4E, 0xA9, 0x9E } }, { 0xA9B3D012, 0x3DF2, 0x4EE3, { 0xB8, 0xD1, 0x86, 0x95, 0xF4, 0x57, 0xD3, 0xC1 } } };
static Rt *rt_of(u64 at) { for (u64 *p = (u64 *)at;; p--) if (p[-1] == 0x5672) return (Rt *)p; } // ô canh ngay trước vt[0]
M(rt, QueryInterface) {
    Rt *r = rt_of(arg(c, 0)); const Guid *g = P(Guid, 1); u64 *out = P(u64, 2); int at = -1;
    if (!out) return E_POINTER;
    *out = 0; if (!g) return E_INVALIDARG;
    if (guid_eq(g, &ID_UNK) || guid_eq(g, &ID_RT[2]) || guid_eq(g, &ID_RT[r->surface])) at = 0;
    else if (guid_eq(g, &ID_RT[3])) at = 1; else if (guid_eq(g, &ID_RT[4])) at = 2;
    if (at < 0) return E_NOINTERFACE;
    atomic_fetch_add(&r->ref, 1); *out = (u64)&r->vt[at]; return 0;
}
M(rt, AddRef) { return atomic_fetch_add(&rt_of(arg(c, 0))->ref, 1) + 1; }
M(rt, Release) { Rt *r = rt_of(arg(c, 0)); const u32 n = atomic_fetch_sub(&r->ref, 1) - 1; if (!n) { com_release(r->dxgi); free((u64 *)r - 1); } return n; }
M(rt, Iids) { Rt *r = rt_of(arg(c, 0)); if (!P(u32, 1) || !P(u64, 2)) return E_POINTER; Guid *g = proc_alloc(32, false); if (!g) return E_OUTOFMEMORY; g[0] = ID_RT[r->surface]; g[1] = ID_RT[3]; *P(u32, 1) = 2; *P(u64, 2) = (u64)g; return 0; }
M(rt, ClassName) {
    u16 w[80]; a2w(rt_of(arg(c, 0))->surface ? "Windows.Graphics.DirectX.Direct3D11.Direct3DSurface" : "Windows.Graphics.DirectX.Direct3D11.Direct3DDevice", -1, w, 80);
    return (u32)WIN("combase", "WindowsCreateString", (u64)w, wlen(w), arg(c, 1));
}
M(rt, Trust) { if (!P(u32, 1)) return E_POINTER; *P(u32, 1) = 0; return 0; }
M(rt, Close) { Rt *r = rt_of(arg(c, 0)); com_release(r->dxgi); r->dxgi = NULL; return 0; }
enum { RO_E_CLOSED = (int)0x80000013 };
M(rt, Trim) { return rt_of(arg(c, 0))->dxgi ? 0 : (u32)RO_E_CLOSED; } // chỉ là gợi ý giảm bộ nhớ khi ngủ
M(rt, Describe) { Rt *r = rt_of(arg(c, 0)); if (!P(void, 1)) return E_POINTER; return r->dxgi ? com_call(r->dxgi, 8, 1, (u64[]){ arg(c, 1) }) : (u32)RO_E_CLOSED; } // Direct3DSurfaceDescription giống DXGI_SURFACE_DESC
M(rt, GetInterface) { Rt *r = rt_of(arg(c, 0)); if (!P(u64, 2)) return E_POINTER; *P(u64, 2) = 0; return r->dxgi ? com_qi(r->dxgi, P(Guid, 1), P(void *, 2)) : (u32)RO_E_CLOSED; }
#define RT_HEAD rt_QueryInterface, rt_AddRef, rt_Release
static const ApiFn vt_rtdev[] = { RT_HEAD, rt_Iids, rt_ClassName, rt_Trust, rt_Trim }, vt_rtsurf[] = { RT_HEAD, rt_Iids, rt_ClassName, rt_Trust, rt_Describe }, vt_rtclose[] = { RT_HEAD, rt_Iids, rt_ClassName, rt_Trust, rt_Close }, vt_rtaccess[] = { RT_HEAD, rt_GetInterface };
static u32 rt_wrap(void *dxgi, void **out, bool surface) {
    if (!out) return E_POINTER;
    *out = NULL; if (!dxgi) return E_INVALIDARG;
    if (WOW32) { log_api("Direct3D11 WinRT: chưa có bản 32 bit"); return E_NOTIMPL; }
    u64 *p = calloc(1, sizeof(Rt) + 8); if (!p) return E_OUTOFMEMORY;
    Rt *r = (Rt *)(p + 1); p[0] = 0x5672;
    r->vt[0] = surface ? VT(rtsurf, "IDirect3DSurfaceRT") : VT(rtdev, "IDirect3DDeviceRT"); r->vt[1] = VT(rtclose, "IClosable"); r->vt[2] = VT(rtaccess, "IDirect3DDxgiInterfaceAccess");
    atomic_init(&r->ref, 1); r->surface = surface; r->dxgi = com_addref(dxgi); *out = r; return 0;
}
D(CreateDirect3D11DeviceFromDXGIDevice) { return rt_wrap(P(void, 0), P(void *, 1), false); }
D(CreateDirect3D11SurfaceFromDXGISurface) { return rt_wrap(P(void, 0), P(void *, 1), true); }
D(CompatValue) { if (P(u64, 1)) *P(u64, 1) = 0; return 0; }   // không có mục tương thích nào cho chương trình này
D(CompatString) { if (P(u32, 1)) *P(u32, 1) = 0; return 0; }

// ======== winscard: dịch vụ có, đầu đọc thì không ========
enum { SC_HANDLE = 0x80100003u, SC_PARAM = 0x80100004u, SC_TIMEOUT = 0x8010000Au, SC_UNKNOWN = 0x80100009u, SC_CANCELLED = 0x80100002u, SC_NOREADER = 0x8010002Eu };
static struct { u32 h; _Atomic bool stop; } sc[64]; static pthread_mutex_t sc_mu = PTHREAD_MUTEX_INITIALIZER; static u32 sc_next = 0xcd010000u;
static int sc_find(u32 h) { int k = -1; pthread_mutex_lock(&sc_mu); for (int i = 0; i < 64 && h; i++) if (sc[i].h == h) k = i; pthread_mutex_unlock(&sc_mu); return k; }
D(SCardEstablishContext) {
    if (!P(u64, 3) || U32(0) > 2) return SC_PARAM;
    pthread_mutex_lock(&sc_mu); int k = 0; while (k < 64 && sc[k].h) k++;
    if (k < 64) { sc[k].h = ++sc_next; atomic_store(&sc[k].stop, false); *P(u64, 3) = sc[k].h; }
    pthread_mutex_unlock(&sc_mu); return k < 64 ? 0 : 0x80100006u;
}
D(SCardReleaseContext) { int k = sc_find(U32(0)); if (k < 0) return SC_HANDLE; atomic_store(&sc[k].stop, true); pthread_mutex_lock(&sc_mu); sc[k].h = 0; pthread_mutex_unlock(&sc_mu); return 0; }
D(SCardIsValidContext) { return sc_find(U32(0)) < 0 ? SC_HANDLE : 0; }
D(SCardCancel) { int k = sc_find(U32(0)); if (k < 0) return SC_HANDLE; atomic_store(&sc[k].stop, true); return 0; }
D(SCardListReaders) { if (P(u32, 3)) *P(u32, 3) = 0; return U32(0) && sc_find(U32(0)) < 0 ? SC_HANDLE : SC_NOREADER; }
D(SCardConnect) { return sc_find(U32(0)) < 0 ? SC_HANDLE : SC_UNKNOWN; }
D(SCardGetStatusChange) { // không có đầu đọc nào cắm vào: chờ hết giờ hoặc tới khi bị hủy
    int k = sc_find(U32(0)); u32 ms = U32(1); if (k < 0) return SC_HANDLE;
    if (!U32(3)) return 0;
    for (u32 t = 0; ms == ~0u || t < ms; t += 10) { if (atomic_exchange(&sc[k].stop, false) || sc[k].h != U32(0)) return SC_CANCELLED; usleep(10000); }
    return SC_TIMEOUT;
}
D(SCardFreeMemory) { proc_free(P(void, 1)); return 0; }
K(sc_handle, SC_HANDLE)
D(SCardAccessStartedEvent) { static u64 ev; if (!ev) ev = WIN("kernel32", "CreateEventW", 0, 1, 1, 0); return ev; }
static const u32 sc_t0[2] = { 1, 8 }, sc_t1[2] = { 2, 8 }, sc_raw[2] = { 0x10000, 8 };

// ======== tbs: máy không có TPM ========
enum { TBS_PARAM = 0x80284002u, TBS_CONTEXT = 0x80284004u, TBS_NONE = 0x8028400Fu };
D(Tbsi_Context_Create) { if (!P(void, 0) || !P(u64, 1)) return TBS_PARAM; *P(u64, 1) = 0; return TBS_NONE; }
D(Tbsi_GetDeviceInfo) { return U32(0) && P(void, 1) ? TBS_NONE : TBS_PARAM; }
K(tbs_context, TBS_CONTEXT)

// ======== webauthn: không có khóa bảo mật hay Windows Hello ========
enum { NTE_UNSUPPORTED = 0x80090029u };
K(WebAuthNGetApiVersionNumber, 1)
D(WebAuthNIsUserVerifyingPlatformAuthenticatorAvailable) { if (!P(u32, 0)) return E_INVALIDARG; *P(u32, 0) = 0; return 0; }
D(WebAuthNAuthenticatorMakeCredential) { if (P(u64, 6)) *P(u64, 6) = 0; return NTE_UNSUPPORTED; }
D(WebAuthNAuthenticatorGetAssertion) { if (P(u64, 4)) *P(u64, 4) = 0; return NTE_UNSUPPORTED; }
D(WebAuthNGetCancellationId) { return P(void, 0) ? (u32)WIN("ole32", "CoCreateGuid", arg(c, 0)) : E_INVALIDARG; }
D(WebAuthNGetErrorName) {
    static const struct { u32 hr; const char *name; } v[] = { { 0, "Success" }, { 0x8009000F, "InvalidStateError" }, { 0x800704C7, "NotAllowedError" }, { 0x80090029, "ConstraintError" }, { 0x80070032, "NotSupportedError" }, { 0x800705B4, "NotAllowedError" }, { 0x80090011, "NotAllowedError" } };
    static u16 text[8][24]; int k = 0; while (k < 7 && v[k].hr != U32(0)) k++;
    a2w(k < 7 ? v[k].name : "UnknownError", -1, text[k], 24); return (u64)text[k];
}

// ======== odbc32: trình quản lý có, trình điều khiển và nguồn dữ liệu thì không ========
typedef struct Odbc { u32 magic; int kind; struct Odbc *env; char state[6]; const char *text; } Odbc; // kind: 1 môi trường, 2 kết nối
enum { OD_MAGIC = 0x4342444f, OD_ERROR = 0xffff, OD_INVALID = 0xfffe, OD_NONE = 100 };
static Odbc *od(u64 h, int kind) { Odbc *o = (Odbc *)h; return o && !(h & 7) && !WIN("kernel32", "IsBadReadPtr", h, sizeof *o) && o->magic == OD_MAGIC && (!kind || o->kind == kind) ? o : NULL; }
static u32 od_fail(Odbc *o, const char *state, const char *text) { snprintf(o->state, 6, "%s", state); o->text = text; return OD_ERROR; }
static u32 od_new(int kind, u64 from, u64 *out) {
    Odbc *e = kind == 2 ? od(from, 1) : NULL;
    if (kind == 2 && !e) return OD_INVALID;
    if (!out) return e ? od_fail(e, "HY009", "Invalid argument value") : OD_ERROR;
    Odbc *o = proc_alloc(sizeof *o, true); if (!o) return OD_ERROR;
    o->magic = OD_MAGIC; o->kind = kind; o->env = e; *out = (u64)o; return 0;
}
static u32 od_free(u64 h, int kind) { Odbc *o = od(h, kind); if (!o) return OD_INVALID; o->magic = 0; proc_free(o); return 0; }
#define SHORT(i) ((i16)U32(i))
D(SQLAllocHandle) { if (P(u64, 2)) *P(u64, 2) = 0; const int k = SHORT(0); return k == 1 || k == 2 ? od_new(k, arg(c, 1), P(u64, 2)) : OD_INVALID; }
D(SQLAllocEnv) { return od_new(1, 0, P(u64, 0)); }
D(SQLAllocConnect) { return od_new(2, arg(c, 0), P(u64, 1)); }
D(SQLFreeHandle) { return od_free(arg(c, 1), SHORT(0)); }
D(SQLFreeEnv) { return od_free(arg(c, 0), 1); }
D(SQLFreeConnect) { return od_free(arg(c, 0), 2); }
D(SQLSetEnvAttr) { return od(arg(c, 0), 1) ? 0 : OD_INVALID; }
D(SQLSetConnectAttr) { return od(arg(c, 0), 2) ? 0 : OD_INVALID; }
D(SQLConnect) { Odbc *o = od(arg(c, 0), 2); return o ? od_fail(o, "IM002", "[Microsoft][ODBC Driver Manager] Data source name not found and no default driver specified") : OD_INVALID; }
D(SQLDisconnect) { Odbc *o = od(arg(c, 0), 2); return o ? od_fail(o, "08003", "[Microsoft][ODBC Driver Manager] Connection not open") : OD_INVALID; }
D(SQLDataSources) { return od(arg(c, 0), 1) ? OD_NONE : OD_INVALID; }
static u64 od_diag(Cpu *c, bool w) { // loại, handle, số, trạng thái, mã, chữ, cỡ, cỡ ra
    Odbc *o = od(arg(c, 1), SHORT(0)); if (!o) return OD_INVALID;
    if (SHORT(2) < 1) return OD_ERROR;
    if (SHORT(2) > 1 || !o->text) return OD_NONE;
    const i16 cap = SHORT(6), n = (i16)strlen(o->text);
    out_aw(P(void, 3), 6, o->state, w); if (P(u32, 4)) *P(u32, 4) = 0;
    if (cap > 0) out_aw(P(void, 5), (u32)cap, o->text, w);
    if (P(i16, 7)) *P(i16, 7) = n;
    return P(void, 5) && n >= cap; // SQL_SUCCESS_WITH_INFO khi chữ bị cắt
}
D(SQLGetDiagRecA) { return od_diag(c, false); }
D(SQLGetDiagRecW) { return od_diag(c, true); }
K(sql_invalid, OD_INVALID)

// ======== rasapi32, sensapi ========
enum { RAS_ENTRY = 623 };
D(RasEnum) { if (!P(u32, 1)) return 87; *P(u32, 1) = 0; if (P(u32, 2)) *P(u32, 2) = 0; return 0; }          // kết nối, thiết bị: (bảng, cỡ, số)
D(RasEnumEntries) { if (!P(u32, 3)) return 87; *P(u32, 3) = 0; if (P(u32, 4)) *P(u32, 4) = 0; return 0; }
K(ras_entry, RAS_ENTRY)
static u64 ras_text(Cpu *c, bool w) {
    static const struct { u32 e; const char *s; } v[] = { { 600, "An operation is pending." }, { 602, "The specified port is already open." }, { 608, "The device does not exist." }, { 619, "The specified port is not connected." }, { 621, "Cannot open the phone book file." }, { 623, "Cannot find the phone book entry." },
        { 633, "The modem (or other connecting device) is already in use or is not configured properly." }, { 651, "The modem (or other connecting device) has reported an error." }, { 678, "The remote computer did not respond." }, { 691, "Access was denied because the username and/or password was invalid on the domain." }, { 692, "There was a hardware failure in the modem (or other connecting device)." } };
    for (size_t i = 0; i < sizeof v / sizeof *v; i++) if (v[i].e == U32(0)) { if (!P(void, 1)) return 87; if (strlen(v[i].s) >= U32(2)) return 603; out_aw(P(void, 1), U32(2), v[i].s, w); return 0; }
    return 87;
}
D(RasGetErrorStringA) { return ras_text(c, false); }
D(RasGetErrorStringW) { return ras_text(c, true); }
D(IsNetworkAlive) {
    bool up = false; struct ifaddrs *l = NULL;
    if (!getifaddrs(&l)) { for (struct ifaddrs *i = l; i; i = i->ifa_next) up |= i->ifa_addr && (i->ifa_addr->sa_family == 2 || i->ifa_addr->sa_family == 10) && (i->ifa_flags & (IFF_UP | IFF_LOOPBACK)) == IFF_UP; freeifaddrs(l); }
    if (P(u32, 0)) *P(u32, 0) = up ? 1 : 0; // NETWORK_ALIVE_LAN
    set_err(c, 0); return up;
}
static u64 reachable(Cpu *c, bool w) { // tên đổi ra địa chỉ được là coi như tới được; QOCINFO: cỡ, cờ, tốc độ vào, ra
    char *s = txt_aw(P(void, 0), w); struct addrinfo *a = NULL; int e = s ? getaddrinfo(s, NULL, NULL, &a) : -1;
    if (a) freeaddrinfo(a);
    free(s); if (e) { set_err(c, s ? 0 : 87); return 0; }
    u32 *q = P(u32, 1); if (q && q[0] >= 16) q[1] = 1, q[2] = q[3] = 100000000;
    set_err(c, 0); return 1;
}
D(IsDestinationReachableA) { return reachable(c, false); }
D(IsDestinationReachableW) { return reachable(c, true); }

// ======== dịch vụ hệ thống vắng mặt ========
K(no_filter, 1753)                                   // EPT_S_NOT_REGISTERED: dịch vụ lọc gói không chạy
D(FwpmEngineOpen0) { if (P(u64, 4)) *P(u64, 4) = 0; return 1753; }
D(FwpmFreeMemory0) { if (P(u64, 0)) *P(u64, 0) = 0; return 0; }
D(DsBind) { if (P(u64, 2)) *P(u64, 2) = 0; return 1355; } // ERROR_NO_SUCH_DOMAIN: máy không thuộc miền nào
D(SRSetRestorePoint) { u32 *s = P(u32, 1); if (!P(void, 0) || !s) { set_err(c, 87); return 0; } s[0] = 1058; s[1] = s[2] = 0; set_err(c, 1058); return 0; } // khôi phục hệ thống đang tắt
K(SRRemoveRestorePoint, 13)
static u64 ks_fail(u32 e) { set_err(&self->cpu, e); return e; }
D(KsCreate2) { if (P(u64, 2)) *P(u64, 2) = ~0ull; return ks_fail(6); }     // không có bộ lọc kernel streaming nào mở được
D(KsCreate3) { if (P(u64, 3)) *P(u64, 3) = ~0ull; return ks_fail(6); }
static bool inf_there(Cpu *c, u64 path, bool w) { if (!path) { set_err(c, 87); return false; } if ((u32)WIN("kernel32", w ? "GetFileAttributesW" : "GetFileAttributesA", path) != ~0u) return true; set_err(c, 2); return false; }
static u64 drv(Cpu *c, int at, bool w, u32 e) { if (inf_there(c, arg(c, at), w)) set_err(c, e); return 0; }
D(UpdateDriverForPlugAndPlayDevicesA) { return drv(c, 2, false, 0xE000020Bu); }  // ERROR_NO_SUCH_DEVINST
D(UpdateDriverForPlugAndPlayDevicesW) { return drv(c, 2, true, 0xE000020Bu); }
D(DiInstallDriverA) { return drv(c, 1, false, 5); }                               // cài trình điều khiển cần quyền quản trị
D(DiInstallDriverW) { return drv(c, 1, true, 5); }
D(di_denied) { set_err(c, 5); return 0; }
D(CryptRetrieveObjectByUrl) { if (P(u64, 4)) *P(u64, 4) = 0; set_err(c, 2); return 0; } // không có bản lưu sẵn và không tự đi tải
D(CryptGetObjectUrl) { set_err(c, 0x80092004u); return 0; }

// ======== dciman32 ========
D(DCIOpenProvider) { u16 n[] = { 'D', 'I', 'S', 'P', 'L', 'A', 'Y', 0 }; return WIN("gdi32", "CreateDCW", (u64)n, 0, 0, 0); }
D(DCICloseProvider) { WIN("gdi32", "DeleteDC", arg(c, 0)); return 0; }
D(DCICreatePrimary) { if (P(u64, 1)) *P(u64, 1) = 0; return (u32)-4; } // DCI_FAIL_UNSUPPORTED, như mọi Windows có DWM
K(dci_unsupported, (u32)-4)
D(GetDCRegionData) { // (hdc, cỡ, RGNDATA)
    u64 r = WIN("gdi32", "CreateRectRgn", 0, 0, 0, 0); u32 n = 0;
    if ((i32)WIN("gdi32", "GetRandomRgn", arg(c, 0), r, 4) > 0) n = (u32)WIN("gdi32", "GetRegionData", r, U32(1), arg(c, 2));
    WIN("gdi32", "DeleteObject", r); return n;
}

// ======== hộp thoại trò chơi, GameMode, gói ========
D(HasExpandedResources) { if (!P(u32, 0)) return E_POINTER; *P(u32, 0) = 0; return 0; }
D(GetExpandedResourceExclusiveCpuCount) { if (!P(u32, 0)) return E_POINTER; *P(u32, 0) = 0; return 0; }
D(GetGamingDeviceModelInformation) { if (!P(u32, 0)) return E_POINTER; P(u32, 0)[0] = P(u32, 0)[1] = 0; return 0; } // không phải máy Xbox
TODO(game_ui)
D(CheckGamingPrivilegeSilently) { if (P(u32, 3)) *P(u32, 3) = 0; return E_NOTIMPL; }

// ======== wmvcore, mfplay, coremessaging, ninput, msctf ========
D(make0) { if (P(u64, 0)) *P(u64, 0) = 0; log_api("DLL hệ thống: lớp này chưa làm"); return E_NOTIMPL; }
D(make1) { if (P(u64, 1)) *P(u64, 1) = 0; log_api("DLL hệ thống: lớp này chưa làm"); return E_NOTIMPL; }
D(make2) { if (P(u64, 2)) *P(u64, 2) = 0; log_api("DLL hệ thống: lớp này chưa làm"); return E_NOTIMPL; }
D(MFPCreateMediaPlayer) { if (P(u64, 5)) *P(u64, 5) = 0; log_api("MFPlay: chưa làm"); return E_NOTIMPL; }
D(WMIsContentProtected) { if (!P(void, 0) || !P(u32, 1)) return E_INVALIDARG; *P(u32, 1) = 0; return S_FALSE; }
D(WMCheckURLExtension) { char *s = txt(P(u16, 0)), *d = s ? strrchr(s, '.') : NULL; bool ok = d && (!strcasecmp(d, ".wma") || !strcasecmp(d, ".wmv") || !strcasecmp(d, ".asf") || !strcasecmp(d, ".mp3")); free(s); return ok ? 0 : 0xC00D0BB8u; }
D(CreateDispatcherQueueController) { const int at = WOW32 ? 3 : 1; if (P(u64, at)) *P(u64, at) = 0; log_api("DispatcherQueue: chưa làm"); return E_NOTIMPL; }
D(TF_GetThreadMgr) { if (!P(u64, 0)) return E_INVALIDARG; *P(u64, 0) = 0; return S_FALSE; } // luồng này chưa tạo bộ quản lý nào
K(bad_context, E_HANDLE)

D(controls5) { u32 *v = P(u32, 0); if (!v || v[0] < 20) return E_INVALIDARG; v[1] = 5; v[2] = 82; v[3] = WIN_BUILD; v[4] = 2; if (v[0] >= 32) { v[5] = 0; const u64 n = 5ull << 48 | 82ull << 32 | (u64)WIN_BUILD << 16; memcpy(v + 6, &n, 8); } return 0; }

#define R(dll, name) { #dll, #name, d_##name, NULL },
#define R2(dll, name) { #dll, #name "A", d_##name, NULL }, { #dll, #name "W", d_##name, NULL },
#define TO(dll, name, fn) { dll, #name, d_##fn, NULL },
#define TO2(dll, name, fn) { dll, #name "A", d_##fn, NULL }, { dll, #name "W", d_##fn, NULL },
#define COM(dll) TO(dll, DllGetClassObject, class_object) TO(dll, DllCanUnloadNow, can_unload) TO(dll, DllRegisterServer, zero) TO(dll, DllUnregisterServer, zero)
const Api api_dll[] = {
    TO("comctl32v5", DllGetVersion, controls5) // bản trong System32, khi chương trình không xin bản 6
    COM("msxml3") COM("msxml6") COM("jscript9") COM("taskschd") COM("wbemprox") COM("msctf") COM("coremessaging") COM("twinapi.appcore") COM("wmvcore") COM("mfplay") COM("icm32")
    R(msdmo, MoInitMediaType) R(msdmo, MoFreeMediaType) R(msdmo, MoCopyMediaType) R(msdmo, MoCreateMediaType) R(msdmo, MoDeleteMediaType) R(msdmo, MoDuplicateMediaType) R(msdmo, DMOEnum) R(msdmo, DMORegister) R(msdmo, DMOUnregister) R(msdmo, DMOGetName) R(msdmo, DMOGetTypes)
    R(dxcore, DXCoreCreateAdapterFactory) R(d3d11, CreateDirect3D11DeviceFromDXGIDevice) R(d3d11, CreateDirect3D11SurfaceFromDXGISurface) R(dxgi, CompatValue) R(dxgi, CompatString)
    R(winscard, SCardEstablishContext) R(winscard, SCardReleaseContext) R(winscard, SCardIsValidContext) R(winscard, SCardCancel) R2(winscard, SCardListReaders) R2(winscard, SCardConnect) R2(winscard, SCardGetStatusChange) R(winscard, SCardFreeMemory) R(winscard, SCardAccessStartedEvent)
    TO("winscard", SCardReleaseStartedEvent, zero) TO("winscard", SCardDisconnect, sc_handle) TO("winscard", SCardReconnect, sc_handle) TO("winscard", SCardBeginTransaction, sc_handle) TO("winscard", SCardEndTransaction, sc_handle) TO("winscard", SCardTransmit, sc_handle) TO("winscard", SCardControl, sc_handle)
    TO("winscard", SCardGetAttrib, sc_handle) TO("winscard", SCardSetAttrib, sc_handle) TO2("winscard", SCardStatus, sc_handle) { "winscard", "g_rgSCardT0Pci", NULL, (void *)sc_t0 }, { "winscard", "g_rgSCardT1Pci", NULL, (void *)sc_t1 }, { "winscard", "g_rgSCardRawPci", NULL, (void *)sc_raw },
    R(tbs, Tbsi_Context_Create) R(tbs, Tbsi_GetDeviceInfo) TO("tbs", Tbsip_Context_Close, tbs_context) TO("tbs", Tbsip_Submit_Command, tbs_context) TO("tbs", Tbsip_Cancel_Commands, tbs_context) TO("tbs", Tbsi_Get_TCG_Log, tbs_context)
    R(webauthn, WebAuthNGetApiVersionNumber) R(webauthn, WebAuthNIsUserVerifyingPlatformAuthenticatorAvailable) R(webauthn, WebAuthNAuthenticatorMakeCredential) R(webauthn, WebAuthNAuthenticatorGetAssertion) R(webauthn, WebAuthNGetCancellationId) R(webauthn, WebAuthNGetErrorName)
    TO("webauthn", WebAuthNFreeAssertion, zero) TO("webauthn", WebAuthNFreeCredentialAttestation, zero) TO("webauthn", WebAuthNCancelCurrentOperation, zero)
    R(odbc32, SQLAllocHandle) R(odbc32, SQLAllocEnv) R(odbc32, SQLAllocConnect) R(odbc32, SQLFreeHandle) R(odbc32, SQLFreeEnv) R(odbc32, SQLFreeConnect) R(odbc32, SQLSetEnvAttr) R(odbc32, SQLSetConnectAttr) R2(odbc32, SQLSetConnectAttr)
    R(odbc32, SQLConnect) R2(odbc32, SQLConnect) TO("odbc32", SQLDriverConnect, SQLConnect) TO2("odbc32", SQLDriverConnect, SQLConnect) R(odbc32, SQLDisconnect) R(odbc32, SQLDataSources) R2(odbc32, SQLDataSources) TO("odbc32", SQLDrivers, SQLDataSources) TO2("odbc32", SQLDrivers, SQLDataSources)
    TO("odbc32", SQLGetDiagRec, SQLGetDiagRecA) R(odbc32, SQLGetDiagRecA) R(odbc32, SQLGetDiagRecW) TO("odbc32", SQLExecDirect, sql_invalid) TO2("odbc32", SQLExecDirect, sql_invalid) TO("odbc32", SQLPrepare, sql_invalid) TO2("odbc32", SQLPrepare, sql_invalid)
    TO("odbc32", SQLExecute, sql_invalid) TO("odbc32", SQLFetch, sql_invalid) TO("odbc32", SQLGetData, sql_invalid) TO("odbc32", SQLBindCol, sql_invalid) TO("odbc32", SQLBindParameter, sql_invalid) TO("odbc32", SQLNumResultCols, sql_invalid) TO("odbc32", SQLRowCount, sql_invalid)
    TO("odbc32", SQLFreeStmt, sql_invalid) TO("odbc32", SQLCloseCursor, sql_invalid) TO("odbc32", SQLCancel, sql_invalid) TO("odbc32", SQLMoreResults, sql_invalid)
    TO2("rasapi32", RasEnumConnections, RasEnum) TO2("rasapi32", RasEnumDevices, RasEnum) R2(rasapi32, RasEnumEntries) TO2("rasapi32", RasGetConnectStatus, bad_handle) TO2("rasapi32", RasHangUp, bad_handle) TO2("rasapi32", RasDial, ras_entry) TO2("rasapi32", RasGetEntryProperties, ras_entry)
    TO2("rasapi32", RasGetEntryDialParams, ras_entry) TO2("rasapi32", RasDeleteEntry, ras_entry) R(rasapi32, RasGetErrorStringA) R(rasapi32, RasGetErrorStringW)
    R(sensapi, IsNetworkAlive) R(sensapi, IsDestinationReachableA) R(sensapi, IsDestinationReachableW)
    R(fwpuclnt, FwpmEngineOpen0) R(fwpuclnt, FwpmFreeMemory0) TO("fwpuclnt", FwpmEngineClose0, no_filter) TO("fwpuclnt", FwpmFilterAdd0, no_filter) TO("fwpuclnt", FwpmFilterDeleteById0, no_filter) TO("fwpuclnt", FwpmSubLayerAdd0, no_filter) TO("fwpuclnt", FwpmProviderAdd0, no_filter)
    TO("fwpuclnt", FwpmTransactionBegin0, no_filter) TO("fwpuclnt", FwpmTransactionCommit0, no_filter) TO("fwpuclnt", FwpmTransactionAbort0, no_filter) TO("fwpuclnt", FwpmGetAppIdFromFileName0, no_filter)
    R2(ntdsapi, DsBind) TO2("ntdsapi", DsUnBind, bad_handle) TO2("ntdsapi", DsCrackNames, bad_handle) TO2("ntdsapi", DsFreeNameResult, zero)
    R2(srclient, SRSetRestorePoint) R(srclient, SRRemoveRestorePoint)
    TO("ksuser", KsCreateAllocator, KsCreate2) TO("ksuser", KsCreateClock, KsCreate2) TO("ksuser", KsCreatePin, KsCreate3) TO("ksuser", KsCreateTopologyNode, KsCreate3)
    R(newdev, UpdateDriverForPlugAndPlayDevicesA) R(newdev, UpdateDriverForPlugAndPlayDevicesW) R(newdev, DiInstallDriverA) R(newdev, DiInstallDriverW) TO("newdev", DiInstallDevice, di_denied) TO("newdev", DiUninstallDevice, di_denied) TO("newdev", DiRollbackDriver, di_denied) TO("newdev", DiShowUpdateDevice, di_denied)
    R2(cryptnet, CryptRetrieveObjectByUrl) R(cryptnet, CryptGetObjectUrl)
    R(dciman32, DCIOpenProvider) R(dciman32, DCICloseProvider) R(dciman32, DCICreatePrimary) TO("dciman32", DCICreateOffscreen, dci_unsupported) TO("dciman32", DCICreateOverlay, dci_unsupported) TO("dciman32", DCIEnum, dci_unsupported) R(dciman32, GetDCRegionData)
    R(gamemode, HasExpandedResources) R(gamemode, GetExpandedResourceExclusiveCpuCount) TO("gamemode", ReleaseExclusiveCpuSets, zero) R(kernelbase, GetGamingDeviceModelInformation)
    TO("gamingtcui", ShowGameInviteUI, game_ui) TO("gamingtcui", ShowPlayerPickerUI, game_ui) TO("gamingtcui", ShowProfileCardUI, game_ui) TO("gamingtcui", ShowChangeFriendRelationshipUI, game_ui) TO("gamingtcui", ShowTitleAchievementsUI, game_ui) TO("gamingtcui", ProcessPendingGameUI, zero) TO("gamingtcui", TryCancelPendingGameUI, zero) R(gamingtcui, CheckGamingPrivilegeSilently)
    TO("wmvcore", WMCreateReader, make2) TO("wmvcore", WMCreateSyncReader, make2) TO("wmvcore", WMCreateEditor, make0) TO("wmvcore", WMCreateWriter, make1) TO("wmvcore", WMCreateProfileManager, make0) R(wmvcore, WMIsContentProtected) R(wmvcore, WMCheckURLExtension)
    R(mfplay, MFPCreateMediaPlayer) R(coremessaging, CreateDispatcherQueueController)
    TO("ninput", CreateInteractionContext, make0) TO("ninput", DestroyInteractionContext, bad_context) TO("msctf", TF_CreateThreadMgr, make0) TO("msctf", TF_CreateInputProcessorProfiles, make0) TO("msctf", TF_CreateCategoryMgr, make0) R(msctf, TF_GetThreadMgr) TO("msctf", SetInputScopes, zero)
    // chỉ để nạp được: chưa có hàm nào
    { "d3dscache", "", NULL, NULL }, { "resourcepolicyclient", "", NULL, NULL }, { "inputhost", "", NULL, NULL }, { "wdigest", "", NULL, NULL }, { 0 }
};
