// d3d12.dll, d3d12core.dll của riêng engine: Direct3D 12 đi thẳng xuống Vulkan.
//
// Vài quyết định chính:
// - Mọi ảnh luôn ở layout GENERAL. Trạng thái tài nguyên của D3D12 chỉ còn là rào bộ nhớ, nên thăng cấp ngầm, rào tách đôi,
//   và nhiều danh sách ghi song song đều đúng mà không phải theo dõi layout.
// - Descriptor heap là descriptor set lớn cập nhật sau khi gắn; bảng descriptor chỉ là một chỉ số 32 bit trong push constant.
// - Ba làn: đồ hoạ, compute, chép. Driver có hàng đợi riêng thì mỗi làn một hàng đợi, không thì chung một. Mỗi làn một timeline semaphore;
//   fence của D3D12 (được phép đi lùi) suy từ số thứ tự lần nộp của làn đã báo nó. Wait trên fence chưa ai báo thì giữ việc lại trong danh sách của hàng đợi đó.
#define _GNU_SOURCE
#include "metric_api.h"
#include "d3d_bc.h"
#include "d3d_vram.h"
#include "d3d_vrs.h"
#include "gpu_compile_stats.h"
#include "nap.h"
#include "toi_uu.h"
#include "frame_log.h"
#include "canh.h"
extern int screen_w, screen_h;
static u32 scene_code(const void *blob, size_t size) {
    if (!blob || !size) return 0;
    u32 bytes = 0;
    const u8 *p = dxbc_chunk(blob,size,"SHEX",&bytes);
    if (!p) p = dxbc_chunk(blob,size,"SHDR",&bytes);
    if (!p || ((uintptr_t)p & 3) || bytes%4) return 0;
    return scene_shader((const u32 *)p,bytes/4);
}

#include "bo_nho.h"
#include <errno.h>
#include <math.h>
#include <signal.h>
#include <stdarg.h>
#include <stddef.h>
#include <strings.h>
#include <time.h>
#include <unistd.h>

#define UNUSED __attribute__((unused))
#define F(n) static u64 f_##n(Cpu *c UNUSED)
#define LOCK(m) pthread_mutex_lock(&(m))
#define UNLOCK(m) pthread_mutex_unlock(&(m))
#define COUNT(a) ((int)(sizeof(a) / sizeof *(a)))
#define MIN(a, b) ((a) < (b) ? (a) : (b))
#define MAX(a, b) ((a) > (b) ? (a) : (b))
#include "d3d_area.h"
#define VKS(T, s) (T){ .sType = VK_STRUCTURE_TYPE_##s
#define DXGI_ERROR_SDK_COMPONENT_MISSING 0x887A002Du
// Chương trình 32 bit: descriptor heap phải nằm dưới 2 GB, và dữ liệu đọc về phải tới nơi trước khi nó được đánh thức (nt_wow_d3d12.c)
int wow_memalign(void **out, size_t align, size_t n) __attribute__((weak)); void wow12_fence(void) __attribute__((weak));
#define posix_memalign(out, align, n) (wow_on ? wow_memalign(out, align, n) : posix_memalign(out, align, n))
#define signal_handle(h) do { if (wow_on && wow12_fence) wow12_fence(); signal_handle(h); } while (0)
static u64 align_up(u64 v, u64 a) { return (v + a - 1) / a * a; }
static void warn(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void warn(const char *fmt, ...) { // mỗi câu chỉ in một lần, tránh ngập màn hình
    static const char *seen[64]; static _Atomic int n; int k = atomic_load(&n); for (int i = 0; i < k && i < 64; i++) if (seen[i] == fmt) return;
    k = atomic_fetch_add(&n, 1); if (k < 64) seen[k] = fmt; else return;
    va_list v; va_start(v, fmt); fputs("d3d12: ", stderr); vfprintf(stderr, fmt, v); fputc('\n', stderr); va_end(v);
}

// ======== cấu trúc của Direct3D 12 (đúng cách xếp của Windows x64) ========
typedef struct { u32 dim; u64 align, w; u32 h; u16 layers, mips; u32 fmt, samples, quality, layout, flags; u32 region[3]; } ResDesc; // 56 byte đầu là D3D12_RESOURCE_DESC, thêm region là DESC1
_Static_assert(offsetof(ResDesc, region) == 52, "D3D12_RESOURCE_DESC");
typedef struct { u32 type, page, pool, create, visible; } HeapProps;
typedef struct { u64 size; HeapProps p; u64 align; u32 flags; } HeapDesc;
typedef struct { u32 type, n, flags, node; } DHeapDesc;
typedef struct { const void *p; u64 n; } Code;
typedef struct { u32 on, logic, src, dst, op, srca, dsta, opa, lop; u8 mask; } RtBlend;
typedef struct { u32 a2c, indep; RtBlend rt[8]; } BlendDesc;
typedef struct { u32 fill, cull, ccw; i32 bias; float clamp, slope; u32 clip, msaa, aaline, forced, conserv; } RasterDesc;
typedef struct { u32 fail, zfail, pass, func; } StencilSide;
typedef struct { u32 depth, write, func, stencil; u8 rmask, wmask; StencilSide f, b; u32 bounds; } DepthDesc; // DESC1 thêm bounds
typedef struct { const char *name; u32 index, fmt, slot, off, cls, step; } InputElem;
typedef struct { const InputElem *e; u32 n; } InputLayout;
typedef struct { const void *decl; u32 n; const u32 *stride; u32 ns, raster; } SoDesc;
typedef struct { void *root; Code vs, ps, ds, hs, gs; SoDesc so; BlendDesc blend; u32 mask; RasterDesc rs; struct { u32 v[5]; StencilSide f, b; } dsd; InputLayout il; u32 cut, topo, nrt, rtv[8], dsv, samples, quality, node; Code cached; u32 flags; } GfxDesc;
_Static_assert(sizeof(GfxDesc) == 656 && offsetof(GfxDesc, il) == 552, "D3D12_GRAPHICS_PIPELINE_STATE_DESC");
typedef struct { void *root; Code cs; u32 node; Code cached; u32 flags; } CompDesc;
typedef struct { u32 fmt, dim, map, pad; union { struct { u64 first; u32 n, stride, flags; } buf; u32 u[6]; } x; } SrvDesc;
typedef struct { u32 fmt, dim; union { struct { u64 first; u32 n, stride; u64 counter; u32 flags; } buf; u32 u[8]; } x; } UavDesc;
typedef struct { u32 fmt, dim; union { u64 first; u32 u[4]; } x; } RtvDesc;
typedef struct { u32 fmt, dim, flags, u[3]; } DsvDesc;
typedef struct { u32 filter, u, v, w; float bias; u32 aniso, cmp; float border[4], minlod, maxlod; } SampDesc;
typedef struct { u32 fmt, w, h, d, pitch; } Footprint;
typedef struct { u64 off; Footprint f; } Placed;
typedef struct { void *res; u32 type; union { Placed p; u32 sub; } u; } TexLoc;
typedef struct { u32 l, t, f, r, b, k; } Box;
typedef struct { i32 l, t, r, b; } Rect;

// ======== đối tượng COM ========
enum { K_DEVICE = 0xD12000, K_QUEUE, K_ALLOC, K_LIST, K_FENCE, K_HEAP, K_RES, K_DHEAP, K_QHEAP, K_ROOT, K_PSO, K_SIG, K_LIB, K_BLOB, K_DESER, K_VDESER, K_DREDSET, K_DRED, K_KINDS };
typedef struct Priv { struct Priv *next; Guid id; u32 n; _Atomic u32 refs; void *unk; u8 d[]; } Priv;
typedef struct Device Device;
typedef struct Com { u64 vt; _Atomic u64 ref; u32 kind; bool inner; Device *dev; Priv *priv; } Com;
#define G(a, b, c, ...) { a, b, c, { __VA_ARGS__ } }
typedef struct { u32 kind; Guid id; } Iface;
static const Iface ifaces[] = {
    { 0, G(0x00000000, 0, 0, 0xC0, 0, 0, 0, 0, 0, 0, 0x46) }, // IUnknown
    { 1, G(0xc4fec28f, 0x7966, 0x4e95, 0x9f, 0x94, 0xf4, 0x31, 0xcb, 0x56, 0xc3, 0xb8) }, // ID3D12Object: mọi đối tượng trừ blob, deserializer
    { 2, G(0x905db94b, 0xa00c, 0x4140, 0x9d, 0xf5, 0x2b, 0x64, 0xca, 0x9e, 0xa3, 0x57) }, // ID3D12DeviceChild
    { 3, G(0x63ee58fb, 0x1268, 0x4835, 0x86, 0xda, 0xf0, 0x08, 0xce, 0x62, 0xf0, 0xd6) }, // ID3D12Pageable
    { K_DEVICE, G(0x189819f1, 0x1db6, 0x4b57, 0xbe, 0x54, 0x18, 0x21, 0x33, 0x9b, 0x85, 0xf7) }, { K_DEVICE, G(0x77acce80, 0x638e, 0x4e65, 0x88, 0x95, 0xc1, 0xf2, 0x33, 0x86, 0x86, 0x3e) },
    { K_DEVICE, G(0x30baa41e, 0xb15b, 0x475c, 0xa0, 0xbb, 0x1a, 0xf5, 0xc5, 0xb6, 0x43, 0x28) }, { K_DEVICE, G(0x81dadc15, 0x2bad, 0x4392, 0x93, 0xc5, 0x10, 0x13, 0x45, 0xc4, 0xaa, 0x98) },
    { K_DEVICE, G(0xe865df17, 0xa9ee, 0x46f9, 0xa4, 0x63, 0x30, 0x98, 0x31, 0x5a, 0xa2, 0xe5) }, { K_DEVICE, G(0x8b4f173b, 0x2fea, 0x4b80, 0x8f, 0x58, 0x43, 0x07, 0x19, 0x1a, 0xb9, 0x5d) },
    { K_DEVICE, G(0xc70b221b, 0x40e4, 0x4a17, 0x89, 0xaf, 0x02, 0x5a, 0x07, 0x27, 0xa6, 0xdc) }, { K_DEVICE, G(0x5c014b53, 0x68a1, 0x4b9b, 0x8b, 0xd1, 0xdd, 0x60, 0x46, 0xb9, 0x35, 0x8b) },
    { K_DEVICE, G(0x9218e6bb, 0xf944, 0x4f7e, 0xa7, 0x5c, 0xb1, 0xb2, 0xc7, 0xb7, 0x01, 0xf3) }, { K_DEVICE, G(0x4c80e962, 0xf032, 0x4f60, 0xbc, 0x9e, 0xeb, 0xc2, 0xcf, 0xa1, 0xd8, 0x3c) }, { K_DEVICE, G(0x517f8718, 0xaa66, 0x49f9, 0xb0, 0x2b, 0xa7, 0xab, 0x89, 0xc0, 0x60, 0x31) },
    { K_QUEUE, G(0x0ec870a6, 0x5d7e, 0x4c22, 0x8c, 0xfc, 0x5b, 0xaa, 0xe0, 0x76, 0x16, 0xed) }, { K_ALLOC, G(0x6102dee4, 0xaf59, 0x4b09, 0xb9, 0x99, 0xb4, 0x4d, 0x73, 0xf0, 0x9b, 0x24) },
    { K_LIST, G(0x7116d91c, 0xe7e4, 0x47ce, 0xb8, 0xc6, 0xec, 0x81, 0x68, 0xf4, 0x37, 0xe5) }, { K_LIST, G(0x5b160d0f, 0xac1b, 0x4185, 0x8b, 0xa8, 0xb3, 0xae, 0x42, 0xa5, 0xa4, 0x55) },
    { K_LIST, G(0x553103fb, 0x1fe7, 0x4557, 0xbb, 0x38, 0x94, 0x6d, 0x7d, 0x0e, 0x7c, 0xa7) }, { K_LIST, G(0x38c3e585, 0xff17, 0x412c, 0x91, 0x50, 0x4f, 0xc6, 0xf9, 0xd7, 0x2a, 0x28) },
    { K_LIST, G(0x6fda83a7, 0xb84c, 0x4e38, 0x9a, 0xc8, 0xc7, 0xbd, 0x22, 0x01, 0x6b, 0x3d) }, { K_LIST, G(0x8754318e, 0xd3a9, 0x4541, 0x98, 0xcf, 0x64, 0x5b, 0x50, 0xdc, 0x48, 0x74) },
    { K_LIST, G(0x55050859, 0x4024, 0x474c, 0x87, 0xf5, 0x64, 0x72, 0xea, 0xee, 0x44, 0xea) }, { K_LIST, G(0xc3827890, 0xe548, 0x4cfa, 0x96, 0xcf, 0x56, 0x89, 0xa9, 0x37, 0x0f, 0x80) },
    { K_LIST, G(0xdd171223, 0x8b61, 0x4769, 0x90, 0xe3, 0x16, 0x0c, 0xcd, 0xe4, 0xe2, 0xc1) }, { K_LIST, G(0xee936ef9, 0x599d, 0x4d28, 0x93, 0x8e, 0x23, 0xc4, 0xad, 0x05, 0xce, 0x51) },
    { K_FENCE, G(0x0a753dcf, 0xc4d8, 0x4b91, 0xad, 0xf6, 0xbe, 0x5a, 0x60, 0xd9, 0x5a, 0x76) }, { K_FENCE, G(0x433685fe, 0xe22b, 0x4ca0, 0xa8, 0xdb, 0xb5, 0xb4, 0xf4, 0xdd, 0x0e, 0x4a) },
    { K_HEAP, G(0x6b3b2502, 0x6e51, 0x45b3, 0x90, 0xee, 0x98, 0x84, 0x26, 0x5e, 0x8d, 0xf3) }, { K_HEAP, G(0x572f7389, 0x2168, 0x49e3, 0x96, 0x93, 0xd6, 0xdf, 0x58, 0x71, 0xbf, 0x6d) },
    { K_RES, G(0x696442be, 0xa72e, 0x4059, 0xbc, 0x79, 0x5b, 0x5c, 0x98, 0x04, 0x0f, 0xad) }, { K_RES, G(0x9d5e227a, 0x4430, 0x4161, 0x88, 0xb3, 0x3e, 0xca, 0x6b, 0xb1, 0x6e, 0x19) }, { K_RES, G(0xbe36ec3b, 0xea85, 0x4aeb, 0xa4, 0x5a, 0xe9, 0xd7, 0x64, 0x04, 0xa4, 0x95) },
    { K_DHEAP, G(0x8efb471d, 0x616c, 0x4f49, 0x90, 0xf7, 0x12, 0x7b, 0xb7, 0x63, 0xfa, 0x51) }, { K_QHEAP, G(0x0d9658ae, 0xed45, 0x469e, 0xa6, 0x1d, 0x97, 0x0e, 0xc5, 0x83, 0xca, 0xb4) },
    { K_ROOT, G(0xc54a6b66, 0x72df, 0x4ee8, 0x8b, 0xe5, 0xa9, 0x46, 0xa1, 0x42, 0x92, 0x14) }, { K_PSO, G(0x765a30f3, 0xf624, 0x4c6f, 0xa8, 0x28, 0xac, 0xe9, 0x48, 0x62, 0x24, 0x45) },
    { K_SIG, G(0xc36a797c, 0xec80, 0x4f0a, 0x89, 0x85, 0xa7, 0xb2, 0x47, 0x50, 0x82, 0xd1) },
    { K_LIB, G(0xc64226a8, 0x9201, 0x46af, 0xb4, 0xcc, 0x53, 0xfb, 0x9f, 0xf7, 0x41, 0x4f) }, { K_LIB, G(0x80eabf42, 0x2568, 0x4e5e, 0xbd, 0x82, 0xc3, 0x7f, 0x86, 0x96, 0x1d, 0xc3) },
    { K_BLOB, G(0x8ba5fb08, 0x5195, 0x40e2, 0xac, 0x58, 0x0d, 0x98, 0x9c, 0x3a, 0x01, 0x02) }, // ID3DBlob
    { K_DESER, G(0x34ab647b, 0x3cc8, 0x46ac, 0x84, 0x1b, 0xc0, 0x96, 0x56, 0x45, 0xc0, 0x46) }, { K_VDESER, G(0x7f91ce67, 0x090c, 0x4bb7, 0xb7, 0x8e, 0xed, 0x8f, 0xf2, 0xe3, 0x1d, 0xa0) },
    { K_DREDSET, G(0x82bc481c, 0x6b9b, 0x4030, 0xae, 0xdb, 0x7e, 0xe3, 0xd1, 0xdf, 0x1e, 0x63) }, { K_DREDSET, G(0xdbd5ae51, 0x3317, 0x4f0a, 0xad, 0xf9, 0x1d, 0x7c, 0xed, 0xca, 0xae, 0x0b) }, { K_DREDSET, G(0x61552388, 0x01ab, 0x4008, 0xa4, 0x36, 0x83, 0xdb, 0x18, 0x95, 0x66, 0xea) }, // ID3D12DeviceRemovedExtendedDataSettings, 1, 2
    { K_DRED, G(0x98931d33, 0x5ae8, 0x4791, 0xaa, 0x3c, 0x1a, 0x73, 0xa2, 0x93, 0x4e, 0x71) }, { K_DRED, G(0x9727a022, 0xcf1d, 0x4dda, 0x9e, 0xba, 0xef, 0xfa, 0x65, 0x3f, 0xc5, 0x06) }, { K_DRED, G(0x67fc5816, 0xe4ca, 0x4915, 0xbf, 0x18, 0x42, 0x54, 0x12, 0x72, 0xda, 0x54) }, // ID3D12DeviceRemovedExtendedData, 1, 2
};
static bool kind_has(u32 kind, const Guid *id) {
    for (int i = 0; i < COUNT(ifaces); i++) if (guid_eq(&ifaces[i].id, id)) {
        u32 k = ifaces[i].kind; if (k == kind || !k) return true; if (kind >= K_BLOB) return false;
        return k == 1 || (k == 2 && kind != K_DEVICE) || (k == 3 && (kind == K_HEAP || kind == K_RES || kind == K_DHEAP || kind == K_QHEAP || kind == K_PSO || kind == K_QUEUE || kind == K_ALLOC || kind == K_FENCE || kind == K_SIG));
    }
    return false;
}
static u64 vtable_of(u32 kind); static void com_kill(Com *o);
static void *com_new(size_t size, u32 kind, Device *dev);
// Nửa thấp của ref là lượt giữ của chương trình, nửa cao là của engine
static u32 com_ref(void *p) { return (u32)atomic_fetch_add(&((Com *)p)->ref, 1) + 1; }
static u32 com_put(void *p) { if (!p) return 0; u64 n = atomic_fetch_sub(&((Com *)p)->ref, 1) - 1; if (!n) com_kill(p); return (u32)n; }
static void com_unhold(void *p) { if (atomic_fetch_sub(&((Com *)p)->ref, 1ull << 32) == 1ull << 32) com_kill(p); }
static u32 com_give(void *p, const Guid *iid, void **out) { // trả đối tượng vừa tạo (một lượt giữ) theo iid
    Com *o = p; if (out) *out = NULL;
    if (!out || !iid || !kind_has(o->kind, iid)) { com_put(o); return !out ? E_POINTER : E_NOINTERFACE; }
    *out = o; return D3D_OK;
}
static void *as(void *p, u32 kind) { return p && !((u64)p & 7) && ((Com *)p)->vt == vtable_of(kind) ? p : NULL; } // con trỏ từ chương trình: đúng loại mới dùng
static pthread_mutex_t priv_mu = PTHREAD_MUTEX_INITIALIZER;

F(qi) { Com *o = P(Com, 0); void **out = P(void *, 2); if (!out) return E_POINTER; if (arg(c, 1) && o->kind == K_DEVICE && kind_has(K_DRED, P(Guid, 1)) && !kind_has(K_DEVICE, P(Guid, 1))) { *out = com_new(sizeof(Com), K_DRED, (Device *)o); return *out ? D3D_OK : E_OUTOFMEMORY; } if (!arg(c, 1) || !kind_has(o->kind, P(Guid, 1))) { *out = NULL; return E_NOINTERFACE; } com_ref(o); *out = o; return D3D_OK; }
F(addref) { return com_ref(P(void, 0)); }
F(release) { return com_put(P(void, 0)); }
// Gi? b?n ghi ??n khi AddRef ho?n t?t ngo?i kh?a.
static void priv_free(Priv *p) {
    if (atomic_fetch_sub_explicit(&p->refs, 1, memory_order_acq_rel) != 1) return;
    if (p->unk) com_call(p->unk, 2, 0, NULL);
    free(p);
}
F(GetPrivateData) {
    Com *o = P(Com, 0); u32 *n = P(u32, 2); void *d = P(void, 3); if (!n || !arg(c, 1)) return E_INVALIDARG;
    u32 r = DXGI_ERROR_NOT_FOUND; Priv *pin = NULL; LOCK(priv_mu);
    for (Priv *p = o->priv; p; p = p->next) if (guid_eq(&p->id, P(Guid, 1))) {
        u32 cap = *n; *n = p->n; r = !d ? D3D_OK : cap < p->n ? DXGI_ERROR_MORE_DATA : D3D_OK;
        if (d && !r) { if (p->unk) { memcpy(d, &p->unk, 8); atomic_fetch_add_explicit(&p->refs, 1, memory_order_relaxed); pin = p; } else memcpy(d, p->d, p->n); }
        break;
    }
    if (r == DXGI_ERROR_NOT_FOUND) *n = 0;
    UNLOCK(priv_mu); if (pin) { com_call(pin->unk, 1, 0, NULL); priv_free(pin); } return r;
}
static u32 priv_set(Com *o, const Guid *id, u32 n, const void *d, void *unk) {
    Priv *add = NULL, *old = NULL; if (!id) return E_INVALIDARG;
    if (d || unk) { add = calloc(1, sizeof *add + n); if (!add) return E_OUTOFMEMORY; atomic_init(&add->refs, 1); if (unk) com_call(unk, 1, 0, NULL); add->id = *id; add->n = unk ? 8 : n; add->unk = unk; if (d) memcpy(add->d, d, n); }
    LOCK(priv_mu); for (Priv **p = &o->priv; *p; p = &(*p)->next) if (guid_eq(&(*p)->id, id)) { old = *p; *p = old->next; break; }
    if (add) { add->next = o->priv; o->priv = add; } UNLOCK(priv_mu);
    if (!old && !add) return 1; // S_FALSE
    if (old) priv_free(old);
    return D3D_OK;
}
F(SetPrivateData) { return priv_set(P(Com, 0), P(Guid, 1), U32(2), P(void, 3), NULL); }
F(SetPrivateDataInterface) { void *u = P(void, 2); return priv_set(P(Com, 0), P(Guid, 1), u ? 0 : sizeof u, u ? NULL : &u, u); }
F(SetName) { static const Guid name = G(0x4cca5fd8, 0x921f, 0x42c8, 0x85, 0x66, 0x70, 0xca, 0xf2, 0xa9, 0xb7, 0x41); const u16 *s = P(u16, 1); return priv_set(P(Com, 0), &name, s ? (u32)wlen(s) * 2 + 2 : 0, s, NULL); } // WKPDID_D3DDebugObjectNameW
F(GetDevice) { Com *o = P(Com, 0); void **out = P(void *, 2); if (!out) return E_POINTER; com_ref(o->dev); return com_give(o->dev, P(Guid, 1), out); }
F(ok) { return D3D_OK; }
F(nop) { return 0; }

// ======== đối tượng ========
bool dev_queue(Dev *d, int kind, VkQueue *q, u32 *family, pthread_mutex_t **mu); void gpu_priority(GpuMem *m, float p); // d3d_vk.c: hàng đợi compute (1), chép (2) riêng nếu driver có; mức ưu tiên ở lại bộ nhớ GPU
static u32 fam[3], nfam; // các họ hàng đợi khác nhau mà tài nguyên phải dùng chung được. Direct3D 12 không báo tài nguyên đổi hàng đợi, nên khai CONCURRENT thay vì chuyển quyền sở hữu
static _Atomic u32 serials = 1;
typedef struct View { struct View *next; u32 serial; float min_lod; u64 cut; VkImageViewCreateInfo ci; VkImageUsageFlags usage; VkImageView iv; VkBufferView bv; } View;
typedef struct Res {
    Com o; ResDesc d; HeapProps hp; u32 hflags; VkBuffer buf; VkImage img; GpuMem mem; bool own; _Atomic bool unbound; struct MemHeap *heap; u64 heap_off;
    u32 serial; void *map; u64 va, size; const DxFmt *f; VkFormat fmt; VkImageAspectFlags aspect; View *views; bool fresh; // fresh: chưa chuyển sang GENERAL
    struct RamItem *detail;
    ScenePlan approved; int approved_draws; float prio; struct Res *init_next, *vram_next; struct Tiles *tiles;     // tiles: tài nguyên dành chỗ (reserved)
} Res;
typedef struct Tiles { u32 w, h, d, std, packed, per_layer, total; u64 tail_off, tail_step; bool one_tail; struct { u32 first, w, h, d; } mip[16]; struct { struct MemHeap *heap; u32 at; } *map; } Tiles; // w, h, d: một ô 64 KB tính bằng điểm ảnh. std: số mip đứng riêng; packed: số ô của phần mip gộp. map: ô nào đang trỏ vào đâu
typedef struct MemHeap { Com o; struct RamItem *detail; HeapDesc d; GpuMem mem, *pages; struct HeapChunk *chunks; int kind; VkMemoryRequirements need; bool only_buf, compact, fine; float prio; u32 grain, pad; } MemHeap; // need: bộ nhớ sẽ xin ở lần đặt tài nguyên đầu tiên; heap chưa ai dùng thì chưa tốn gì
enum { D_NONE, D_BUF, D_TEXEL, D_IMAGE, D_SAMPLER, D_RTV, D_DSV };
typedef struct Desc { u8 kind, ro; u16 layers; u32 type; Res *res; u64 h, off, size, counter; u32 counter_at, serial; u32 fmt; u16 mip, layer; } Desc; // một ô descriptor, CPU handle trỏ thẳng vào đây. counter_at: đơn vị 4 byte. serial: số hiệu của view hay buffer Vulkan, không bao giờ dùng lại
_Static_assert(sizeof(Desc) == 64, "cỡ một ô descriptor");
enum { SETS_MAX = 9 };
// Set phụ: bảng số đi kèm từng ô, view R64 của ảnh UAV 64 bit, bộ đếm UAV, và typed UAV khi driver chỉ có 8 set. Mảng dài theo heap phải đứng cuối
enum { B_SLOT, B_IMG64, B_COUNTER, B_TEXEL, IMG64_MOST = 1024 };
typedef struct Wide { pthread_mutex_t mu; u16 *of; u32 n; struct { u32 serial, refs; } e[IMG64_MOST]; } Wide; // of: ô descriptor -> 1 + chỗ của view R64
typedef struct DHeap { Com o; DHeapDesc d; Desc *at; _Atomic u32 *image_ids; VkDescriptorPool pool; VkDescriptorSet set[SETS_MAX]; Res *lean; Wide *wide; } DHeap; // lean: mỗi ô một u32, số byte mà buffer của ô đó lệch khỏi mốc tròn của driver (shader tự cộng)
typedef struct QHeap { Com o; u32 type, n; VkQueryPool pool; VkQueryType vk; u8 *used; Res *sum; } QHeap;
typedef struct { QHeap *q; u32 at,type; Res *part; } ActiveQuery;
typedef struct Multi { _Atomic int left, refs; u64 ev; } Multi; // một event chờ nhiều fence: left về 0 thì báo
typedef struct Waiter { struct Waiter *next; u64 v, ev; _Atomic int *done; Multi *multi; i64 from; } Waiter;
typedef struct Fence { Com o; struct Fence *next; u64 value, sent; u32 flags; Waiter *wait; int lane; u64 at; } Fence; // lane, at: lần nộp đứng trước tín hiệu mới nhất
typedef struct Bind { VkBuffer buf; VkImage img; u32 nb, no, ni; VkSparseMemoryBind *mem; VkSparseImageMemoryBind *tex; } Bind; // nb: ô của buffer, no: ô của phần mip gộp, ni: ô của ảnh
typedef struct QOp { struct QOp *next; int kind; Fence *f; u64 v; Bind *bind; struct Hole *hole; u64 order; bool paced, polled; u32 cursor, n; VkCommandBuffer cb[]; } QOp;
enum { OP_RUN, OP_SIGNAL, OP_WAIT, OP_BIND, OP_HOLE }; // OP_HOLE: ExecuteIndirect phải đọc tham số bằng CPU ngay trước lúc chạy
typedef struct Queue { Com o; SceneHistory *scene; u32 type; i32 prio; u32 flags, node; QOp *head, **tail; struct Queue *next; int lane; } Queue;
typedef struct { struct Res *r; bool busy; u32 type; } Tmp; enum { TMP_IMAGE = 99 };
// Một command buffer cùng pool của riêng nó, dùng lại được khắp thiết bị. life chẵn: đang thuộc một bản ghi; lẻ: đã trả. Ai cầm Hold cũ hơn life thì hết quyền, nên danh sách lệnh và bộ cấp cùng trả một cái cũng không hỏng
typedef struct Unit { struct Unit *next; VkCommandPool pool; VkCommandBuffer cb; _Atomic u32 life; u32 lane; u64 at[4]; } Unit;
typedef struct { Unit *u; u32 life; } Hold;
typedef struct SceneGpu {
    struct SceneGpu *next;
    Swap *filter;
    Res *color, *depth, *post, *extra[SCENE_EXTRA];
    DHeap *heap;
} SceneGpu;
typedef struct Alloc { Com o; SceneGpu *scene; _Atomic(struct List *) user; u32 type; Hold *cb; int n, cap; Tmp *tmp; int ntmp; u32 ring_at, ring_end; struct { u32 at, n; } *ring; int nring; } Alloc; // tmp: buffer tạm của lệnh. ring: phần đã xin trong vòng uniform của thiết bị

typedef struct { u64 a, b; } Key;                    // băm 128 bit
typedef struct { u32 type, n, base, space, flags, off; } RsRange;
typedef struct { u32 type, vis, a, b, n; u32 r0, nr; u32 push; u32 spill, at; } RsParam; // a: thanh ghi, b: space, n: số hằng hoặc cờ. push: chỗ trong push constant. spill: 0, hoặc 1 + số thứ tự uniform buffer khi hằng số không nằm trong push constant; at: chỗ của nó trong khối uniform
typedef struct { u32 ver, flags; u32 np, nr, ns; RsParam *p; RsRange *r; u32 (*s)[13]; } RootDesc;
typedef struct Root { Com o; struct Root *next; Key id, key; RootDesc d; u32 want, nspill, block; _Atomic int used; u32 push_size; VkPipelineLayout layout; VkDescriptorSetLayout statics; VkDescriptorPool pool; VkDescriptorSet set; } Root;
typedef struct Pipe { struct Pipe *next; Key key; Dev *owner; pthread_cond_t done; unsigned waiting; VkPipeline h; _Atomic int refs, state; struct Build *job; } Pipe; // pipeline Vulkan thật; nhiều PSO giống hệt nhau dùng chung một cái. state: xem P_*
enum { P_WAIT, P_BUSY, P_READY, P_BAD };
typedef struct Pso { Com o; struct Pso *small; SceneImage logical; u32 scene_ratio, sources, tx, ty; u64 vet_shader; Root *root; Pipe *pp; bool compute, uav, mesh, solid, alpha, writes_depth, opaque; u32 projection, reads; u32 local_reg, stages; u32 nrt; bool depth; u32 topo_type, patch; bool cut, bounds, so; u32 so_stride[4]; VkFormat rt[8], ds; u32 threads; bool discard; } Pso;
typedef struct Sig { Com o; u32 stride, kind, off; Root *root; u32 npat, pat[16][4]; bool wide; u64 generated; u32 stages, nargs, args[32][4]; } Sig; // wide: có đổi vertex, index buffer hay địa chỉ root: CPU tự đọc tham số rồi gọi từng lệnh. // pat: {chỗ trong tham số gián tiếp, tham số root, ô đầu, số ô} tính bằng dword
typedef struct Blob { Com o; u64 n; u8 *p; } Blob;
typedef struct Deser { Com o; void *d[4]; u32 ver; } Deser; // d[1..3]: bản 1.0, 1.1, 1.2
typedef struct LibItem { struct LibItem *next; Pso *pso; Key key; u32 len; u16 name[]; } LibItem; // len: số byte của tên, kể cả số 0 cuối
typedef struct Lib { Com o; LibItem *items; u8 *save; size_t save_n; } Lib;
enum { LANES = 3 };
typedef struct Done { struct Done *next; int lane; u64 at; Fence *f; u64 v; } Done;
typedef struct Junk { struct Junk *next; u64 order, at[LANES]; int kind; u64 h; GpuMem mem; } Junk;
typedef struct Lane { // một dòng việc của GPU
    VkQueue q; u32 family; pthread_mutex_t *mu; VkSemaphore tl; u64 sent, seen, wait[LANES]; i64 idle_from; // wait: phải chờ làn kia tới đâu ở lần nộp kế tiếp. seen: chỗ GPU đã xong lần xem gần nhất
    VkCommandPool pool; struct { VkCommandBuffer cb; u64 at; } pro[64]; int pro_n; VkCommandBuffer full; pthread_t reaper; struct Device *dev; i64 sent_at[64];
} Lane;
enum { J_BUFFER, J_IMAGE, J_VIEW, J_BVIEW, J_MEM, J_POOL_DESC, J_POOL_QUERY, J_GENERATED, J_PIPE, J_FILTER };
typedef struct Smp { struct Smp *next; SampDesc d; VkSampler h; } Smp;
typedef struct { _Atomic u64 lo, n; _Atomic(struct Res *) r; } VaEnt; // một buffer trong sổ địa chỉ GPU
typedef struct VaTab { struct VaTab *old; int cap; VaEnt e[]; } VaTab;
enum { CUT_BARRIER, CUT_TARGET, CUT_COPY, CUT_DISPATCH, CUT_QUERY, CUT_OTHER, CUT_N };
typedef struct { u64 cuts[CUT_N], load, store, skip_load, skip_store, can_load, can_store, local; } TileStats;
enum { DISPATCH_MAX = 32, BATCH_US = 250 };
typedef struct {
    VkCommandBuffer cb;
    bool pass;
    u32 n;
    struct { bool indexed; u32 a[5]; } draw[8];
} RecordEnd;
struct Device {
    Com o;
    RecordEnd ends[DISPATCH_MAX];
    unsigned nends;
    bool record;
    Dev *d; pthread_mutex_t mu; pthread_cond_t cv, work;
    pthread_cond_t dispatch;
    bool threaded, early, urgent, measuring;
    _Atomic bool lost; bool dead; u32 reason; // dead: GPU thật đã mất, không dựng lại được. lost mà không dead: chương trình tự gỡ, hoặc nộp lệnh sai
    unsigned pending, threshold, queued_buffers;
    LoadBudget load;
    u64 order;
    Junk *unstamped;
    i64 load_deadline;
    bool paced, deferred, drain_load, early_poll;
    i64 queued_at, first_submit;
    u64 batches, buffers, full_count;
    _Atomic u64 execute_ns, close_ns, present_ns;
    i64 window, frame_start;
    u64 first_ns, first_n, period_n;
    bool stats; TileStats frame; u64 frames;
    Lane lane[LANES]; int lane_of[4], nlane; int held; pthread_mutex_t unit_mu; Unit *spare[4], *husk, *orphan, *limbo, **limbo_tail; u32 nspare, spare_n[4], spare_low[4]; u64 busy_ns, busy_all; // lane_of: loại command list -> làn. held: số danh sách lệnh còn giữ lại để gộp
    Done *done, **done_tail; Junk *junk, **junk_tail; Queue *queues; Res *init;
    bool mut, tail, img64; int nsets, set_counter, set_samp, set_static; u32 lean, texel; VkDescriptorSetLayout layout[SETS_MAX]; u32 cap_view, cap_samp;
    Smp *samplers; pthread_rwlock_t va_mu; _Atomic(struct VaTab *) va; _Atomic int va_n; _Atomic u32 va_seq;
    Res *ring; u64 ring_used[8]; u32 ring_n; struct { VkPipelineLayout layout; VkPipeline pipe, sum; } help; bool sparse_buf, sparse_img; PFN_vkCmdDrawMeshTasksEXT mesh_draw; PFN_vkCmdDrawMeshTasksIndirectEXT mesh_indirect; PFN_vkCmdDrawMeshTasksIndirectCountEXT mesh_count; PFN_vkQueueBindSparse bind_sparse; PFN_vkGetImageSparseMemoryRequirements2 sparse_req; // ring: 32 MB chia 512 khúc 64 KB
    PFN_vkGetDeviceBufferMemoryRequirements buf_req; PFN_vkGetDeviceImageMemoryRequirements img_req;
};
typedef struct Mod { u32 bytes; struct Mod *next; Dev *owner; Key key; VkShaderModule m; Shader s; bool uav, again, coarse_color; int use; u64 idle; } Mod; // shader đã dịch
static Key hash_of(const void *p, size_t n, Key k) { // hai dòng nhân-xoay độc lập, đủ để coi trùng băm là trùng nội dung
    const u8 *b = p; k.a ^= n * 0x9E3779B97F4A7C15ull; k.b += n;
    while (n) { u64 x = 0; size_t t = MIN(n, (size_t)8); memcpy(&x, b, t); b += t; n -= t; k.a = (k.a ^ x) * 0xff51afd7ed558ccdull; k.a ^= k.a >> 32; k.b = (k.b + x) * 0xc4ceb9fe1a85ec53ull; k.b = (k.b << 31 | k.b >> 33) + k.a; }
    return k;
}
static bool key_eq(Key x, Key y) { return x.a == y.a && x.b == y.b; }
static Device *the_dev; static pthread_mutex_t dev_mu = PTHREAD_MUTEX_INITIALIZER;
_Static_assert(offsetof(Device, o) == 0, "Device phải bắt đầu bằng Com");
#define VKD Dev *v = dev->d
_Static_assert(offsetof(Device, o) == 0, "Device COM");
static void *com_new(size_t size, u32 kind, Device *dev) { Com *o = calloc(1, size); if (!o) return NULL; o->vt = vtable_of(kind); atomic_init(&o->ref, 1); o->kind = kind; o->dev = dev; if (dev) com_ref(dev); return o; }

// ======== nộp lệnh, fence ========
static i64 now_ns(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000000000ll + t.tv_nsec; }
// Dòng thời gian: lệnh "luot N" của VIGIL_LIVE ghi N việc kế tiếp rồi in ra, để thấy CPU với GPU chồng nhau hay chờ nhau
typedef struct { i64 t; u32 id; const char *what; u64 a, b; } Mark; enum { MARKS = 65536 };
static Mark *marks; static _Atomic u32 mark_n; _Atomic u32 mark_end;
void mark_put(const char *what, u64 a, u64 b); __attribute__((noinline)) void mark_put(const char *what, u64 a, u64 b) { const u32 k = atomic_fetch_add(&mark_n, 1); if (k < MARKS) marks[k] = (Mark){ now_ns(), self ? self->id : 0, what, a, b }; if (k + 1 >= atomic_load(&mark_end)) atomic_store(&mark_end, 0); }
#define MARK(what, a, b) do { if (__builtin_expect(atomic_load_explicit(&mark_end, memory_order_relaxed) != 0, 0)) mark_put(what, (u64)(a), (u64)(b)); } while (0)
void d12_line(u32 n); void d12_line(u32 n) {
    if (!marks && !(marks = calloc(MARKS, sizeof *marks))) return;
    atomic_store(&mark_n, 0); atomic_store(&mark_end, MIN(n, (u32)MARKS)); for (int k = 0; k < 300 && atomic_load(&mark_end); k++) usleep(10000);
    atomic_store(&mark_end, 0); usleep(1000); const u32 have = MIN(atomic_load(&mark_n), MIN(n, (u32)MARKS));
    const char *live = getenv("VIGIL_LIVE"); char p[1024]; FILE *f = live && snprintf(p, sizeof p, "%s.luot", live) < (int)sizeof p ? fopen(p, "we") : NULL; if (!f) f = stderr; // trong app không ai đọc stderr
    for (u32 k = 0; k < have; k++) fprintf(f, "luot %8.2f [%u] %s %llu %llu\n", (double)(marks[k].t - marks[0].t) / 1e6, marks[k].id, marks[k].what, (unsigned long long)marks[k].a, (unsigned long long)marks[k].b);
    if (f != stderr) fclose(f);
}
static _Atomic i64 up_n, up_bytes, junk_n, junk_bytes; // buffer tải lên game còn giữ; bộ nhớ đã bỏ mà còn chờ GPU
void d12_ram_report(FILE *f) { fprintf(f, "  Direct3D 12: game còn giữ %lld buffer tải lên, %.1f MB; đã bỏ mà chờ GPU %lld khối, %.1f MB\n", (long long)atomic_load(&up_n), (double)atomic_load(&up_bytes) / 1048576.0, (long long)atomic_load(&junk_n), (double)atomic_load(&junk_bytes) / 1048576.0);
    if (!the_dev) return;
    static u64 last_busy; static i64 last_t; struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); const i64 now = t.tv_sec * 1000000000ll + t.tv_nsec; LOCK(the_dev->mu); const u64 busy = the_dev->busy_all; UNLOCK(the_dev->mu);
    if (last_t && now > last_t) fprintf(f, "  GPU bận %.1f%% trong %.1f giây từ lần in trước\n", 100.0 * (double)(busy - last_busy) / (double)(now - last_t), (double)(now - last_t) / 1e9);
    last_busy = busy; last_t = now; }
static void drain_submit(Device *dev);
static void junk_add(Device *dev, int kind, u64 h, const GpuMem *m) { // hủy sau khi GPU xong mọi việc đã nộp
    Junk *j = calloc(1, sizeof *j); if (!j || (!h && !m)) { free(j); return; } j->kind = kind; j->h = h; if (m) { j->mem = *m; gpu_label(m, LOG_PENDING); atomic_fetch_add(&junk_n, 1); atomic_fetch_add(&junk_bytes, (i64)m->size); }
    LOCK(dev->mu); drain_submit(dev); for (int k = 0; k < dev->nlane; k++) j->at[k] = dev->lane[k].sent + (dev->held && !opt_on(OPT_MEM_JUNK));
    if (dev->threaded || opt_on(OPT_MEM_JUNK)) for (Queue *q = dev->queues; q; q = q->next) if (q->head) j->at[q->lane] = dev->lane[q->lane].sent + 1; // chỉ làn còn việc chưa nộp mới phải đợi thêm một lần: làn rảnh có khi rất lâu mới nộp tiếp, bắt đợi nó là giữ bộ nhớ vô cớ
    if (dev->paced) {
        j->order = dev->order;
        if (!dev->unstamped) dev->unstamped = j;
    }
    bool wake = !dev->junk && (opt_on(OPT_MEM_DRAIN) || opt_on(OPT_VRAM_FENCE));
    *dev->junk_tail = j; dev->junk_tail = &j->next;
    if (wake) pthread_cond_broadcast(&dev->work);
    UNLOCK(dev->mu);
}
static void junk_free(Device *dev, Junk *j) {
    VKD;
    switch (j->kind) {
    case J_BUFFER: v->vkDestroyBuffer(v->h, (VkBuffer)j->h, NULL); break;
    case J_IMAGE: v->vkDestroyImage(v->h, (VkImage)j->h, NULL); break;
    case J_VIEW: v->vkDestroyImageView(v->h, (VkImageView)j->h, NULL); break;
    case J_BVIEW: v->vkDestroyBufferView(v->h, (VkBufferView)j->h, NULL); break;
    case J_MEM: if (dev->early_poll) opt_count(OPT_VRAM_FENCE, j->mem.size); atomic_fetch_sub(&junk_n, 1); atomic_fetch_sub(&junk_bytes, (i64)j->mem.size); gpu_free(v, &j->mem); break;
    case J_FILTER: scene_filter_free((Swap *)j->h); break;
    case J_POOL_DESC: v->vkDestroyDescriptorPool(v->h, (VkDescriptorPool)j->h, NULL); break;
    case J_GENERATED: {
        typedef void (VKAPI_PTR *DestroyLayout)(VkDevice,u64,const VkAllocationCallbacks *);
        DestroyLayout drop=(DestroyLayout)v->vkGetDeviceProcAddr(v->h,"vkDestroyIndirectCommandsLayoutEXT");
        if (drop) drop(v->h,j->h,NULL);
        break;
    }
    case J_POOL_QUERY: v->vkDestroyQueryPool(v->h, (VkQueryPool)j->h, NULL); break;
    case J_PIPE: v->vkDestroyPipeline(v->h, (VkPipeline)j->h, NULL); break;
    }
    free(j);
}
static void multi_drop(Multi *m, int n) { if (atomic_fetch_sub(&m->refs, n) == n) free(m); }
static void waiter_fire(Waiter *w) {
    if (w->done) atomic_fetch_sub(w->done, 1);
    else if (w->multi) { if (atomic_fetch_sub(&w->multi->left, 1) == 1) signal_handle(w->multi->ev); multi_drop(w->multi, 1); }
    else if (w->ev) signal_handle(w->ev);
}
static void fence_set(Fence *f, u64 v) { // dev->mu đang giữ
    f->value = v; MARK("fence toi", (u64)f >> 4 & 0xffff, v);
    for (Waiter **p = &f->wait; *p;) { Waiter *w = *p; if (w->v > v) { p = &w->next; continue; } *p = w->next; if (w->from) frame_wait_gpu((u64)(now_ns() - w->from)); waiter_fire(w); free(w); }
}
static pthread_mutex_t fence_mu = PTHREAD_MUTEX_INITIALIZER;
static Fence *fences;
#define LOST(dev, out) if ((dev)->lost) { if (out) *(void **)(out) = NULL; return DXGI_ERROR_DEVICE_REMOVED; }
static void device_lost_why(Device *dev, u32 reason) {
    if (atomic_exchange(&dev->lost, true)) return;
    dev->reason = reason;
    LOCK(fence_mu);
    for (Fence *f = fences; f; f = f->next) if (f->o.dev == dev) fence_set(f, UINT64_MAX);
    UNLOCK(fence_mu);
    pthread_cond_broadcast(&dev->cv);
    pthread_cond_broadcast(&dev->work);
}
static void device_lost(Device *dev) { if (!dev->lost) dev->dead = true; device_lost_why(dev, DXGI_ERROR_DEVICE_REMOVED); }
static void pump(Device *dev);
static void drain_submit(Device *dev) {
    if (dev->threaded && dev->pending) {
        dev->urgent = true;
        pthread_cond_signal(&dev->dispatch);
        while (dev->pending) pthread_cond_wait(&dev->cv, &dev->mu);
    }
}
static void drain_copy(Device *dev) {
    if (dev->paced) {
        dev->drain_load = true;
        if (dev->deferred && !dev->pending) dev->pending = 1;
    }
    drain_submit(dev);
    dev->drain_load = false;
}
#include "ram_d12.inc"
#include "d3d12_rules.inc"
#include "d3d_bound.inc"
static void unit_tidy(Device *dev);
_Atomic u64 d12_busy; // tổng ns GPU bận ở làn đồ hoạ, lệnh "frames" in ra
static bool lane_seen(Device *dev, Lane *l) { // cập nhật chỗ GPU đã xong; cộng thời gian GPU bận
    u64 at = 0;
    if (dev->lost) return false;
    VkResult status = dev->d->vkGetSemaphoreCounterValue(dev->d->h, l->tl, &at);
    if (status == VK_ERROR_DEVICE_LOST) device_lost(dev);
    if (status || at <= l->seen) return false;
    i64 t = now_ns(), from = MAX(l->sent_at[(l->seen + 1) & 63], l->idle_from); if (t > from && from && l == dev->lane) dev->busy_ns += (u64)(t - from), dev->busy_all += (u64)(t - from), atomic_fetch_add(&d12_busy, (u64)(t - from)); l->idle_from = t; MARK("GPU xong", l - dev->lane, at); l->seen = at; return true;
}
static void settle(Device *dev) { // xử lý mọi việc GPU đã xong. dev->mu đang giữ
    bool any = false; for (int k = 0; k < dev->nlane; k++) lane_seen(dev, &dev->lane[k]);
    for (Done **p = &dev->done; *p;) { // tín hiệu của cùng một fence phải theo thứ tự; khác fence thì làn nào xong trước báo trước
        Done *d = *p; bool ok = dev->lost || d->at <= dev->lane[d->lane].seen; if (ok && dev->nlane > 1) for (Done *e = dev->done; e != d && ok; e = e->next) ok = e->f != d->f;
        if (!ok) { if (dev->nlane == 1) break; p = &d->next; continue; }
        *p = d->next; if (!*p) dev->done_tail = p; if (!dev->lost) fence_set(d->f, d->v); any = true; com_unhold(d->f); free(d);
    }
    // Một Execute có thể trải nhiều lần nộp. Chỉ chốt timeline sau phần cuối.
    if (dev->unstamped) {
        u64 limit = dev->order;
        if (!dev->lost) for (Queue *q = dev->queues; q; q = q->next)
            if (q->head && q->head->order <= limit) limit = q->head->order - 1;
        while (dev->unstamped && dev->unstamped->order <= limit) {
            Junk *j = dev->unstamped;
            for (int k = 0; k < dev->nlane; k++) j->at[k] = dev->lane[k].sent;
            dev->unstamped = j->next;
        }
    }
    for (Junk *j; (j = dev->junk) && j != dev->unstamped;) { bool ok = true; for (int k = 0; k < dev->nlane; k++) ok &= j->at[k] <= dev->lane[k].seen; if (!ok && !dev->lost) break; dev->junk = j->next; if (!dev->junk) dev->junk_tail = &dev->junk; junk_free(dev, j); }
    if (any) pthread_cond_broadcast(&dev->cv);
}
static void *reaper_main(void *p) {
    extern void role_worker(void) __attribute__((weak)); if (role_worker) role_worker();
    Lane *ln = p; Device *dev = ln->dev; int me = (int)(ln - dev->lane); VKD; sigset_t all; sigfillset(&all); pthread_sigmask(SIG_BLOCK, &all, NULL);
    LOCK(dev->mu);
    for (;;) {
        Done *d = dev->done; while (d && d->lane != me) d = d->next;
        if (!d) {
            if ((dev->junk || dev->held) && !me) {
                struct timespec t;
                clock_gettime(CLOCK_REALTIME, &t);
                bool early = !dev->held && opt_on(OPT_VRAM_FENCE);
                if (dev->held) t.tv_nsec += 1000000;
                else if (early) t.tv_nsec += vram_poll_ns(atomic_load(&junk_bytes));
                else if (opt_on(OPT_MEM_DRAIN) && ram_guard(0)) t.tv_nsec += 10000000;
                else t.tv_sec++;
                if (t.tv_nsec >= 1000000000) { t.tv_nsec -= 1000000000; t.tv_sec++; }
                int result = pthread_cond_timedwait(&dev->work, &dev->mu, &t);
                if (dev->held) pump(dev);
                else {
                    dev->early_poll = early && result == ETIMEDOUT;
                    settle(dev);
                    dev->early_poll = false;
                }
            }
            else pthread_cond_wait(&dev->work, &dev->mu);
            continue;
        }
        u64 at = d->at; UNLOCK(dev->mu);
        VkSemaphoreWaitInfo w = VKS(VkSemaphoreWaitInfo, SEMAPHORE_WAIT_INFO), .semaphoreCount = 1, .pSemaphores = &ln->tl, .pValues = &at }; VkResult r = v->vkWaitSemaphores(v->h, &w, 1000000000ull);
        if (r != VK_SUCCESS && r != VK_TIMEOUT) { struct timespec t = { 0, 10000000 }; nanosleep(&t, NULL); }
        LOCK(dev->mu); if (r == VK_ERROR_DEVICE_LOST) device_lost(dev); if (dev->held) pump(dev); else settle(dev);
    }
    return NULL;
}
static void full_barrier(Dev *v, VkCommandBuffer cb) {
    VkMemoryBarrier2 m = VKS(VkMemoryBarrier2, MEMORY_BARRIER_2), .srcStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, .srcAccessMask = VK_ACCESS_2_MEMORY_WRITE_BIT, .dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, .dstAccessMask = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT };
    VkDependencyInfo d = VKS(VkDependencyInfo, DEPENDENCY_INFO), .memoryBarrierCount = 1, .pMemoryBarriers = &m }; v->vkCmdPipelineBarrier2(cb, &d);
}
static void image_general(Dev *v, VkCommandBuffer cb, const Res *r) { // nội dung cũ bỏ
    VkImageMemoryBarrier2 m = VKS(VkImageMemoryBarrier2, IMAGE_MEMORY_BARRIER_2), .srcStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, .srcAccessMask = VK_ACCESS_2_MEMORY_WRITE_BIT, .dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, .dstAccessMask = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT,
        .oldLayout = VK_IMAGE_LAYOUT_UNDEFINED, .newLayout = VK_IMAGE_LAYOUT_GENERAL, .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .image = r->img, .subresourceRange = { r->aspect, 0, VK_REMAINING_MIP_LEVELS, 0, VK_REMAINING_ARRAY_LAYERS } };
    VkDependencyInfo d = VKS(VkDependencyInfo, DEPENDENCY_INFO), .imageMemoryBarrierCount = 1, .pImageMemoryBarriers = &m }; v->vkCmdPipelineBarrier2(cb, &d);
}
static VkResult wait_timeline(Dev *v, const VkSemaphoreWaitInfo *w) {
    if (!atomic_load_explicit(&ram_stats, memory_order_relaxed)) return v->vkWaitSemaphores(v->h, w, ~0ull);
    i64 t = now_ns();
    VkResult r = v->vkWaitSemaphores(v->h, w, ~0ull);
    timing_wait((u64)(now_ns() - t));
    return r;
}
static VkCommandBuffer prologue(Device *dev, Lane *l) { // lệnh đứng đầu mỗi lần nộp: rào toàn phần, và đưa tài nguyên mới về trạng thái dùng được
    VKD; if (!dev->init) return l->full;
    u64 now = 0; v->vkGetSemaphoreCounterValue(v->h, l->tl, &now); int k = 0; while (k < l->pro_n && l->pro[k].at > now) k++;
    if (k == l->pro_n) {
        if (k == COUNT(l->pro)) { u64 at = l->pro[k = 0].at; for (int i = 1; i < l->pro_n; i++) if (l->pro[i].at < at) at = l->pro[k = i].at; VkSemaphoreWaitInfo w = VKS(VkSemaphoreWaitInfo, SEMAPHORE_WAIT_INFO), .semaphoreCount = 1, .pSemaphores = &l->tl, .pValues = &at }; wait_timeline(v, &w); }
        else { VkCommandBufferAllocateInfo a = VKS(VkCommandBufferAllocateInfo, COMMAND_BUFFER_ALLOCATE_INFO), .commandPool = l->pool, .commandBufferCount = 1 }; if (v->vkAllocateCommandBuffers(v->h, &a, &l->pro[k].cb)) return l->full; l->pro_n++; }
    }
    VkCommandBuffer cb = l->pro[k].cb; l->pro[k].at = l->sent + 1; VkCommandBufferBeginInfo b = VKS(VkCommandBufferBeginInfo, COMMAND_BUFFER_BEGIN_INFO), .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT }; v->vkBeginCommandBuffer(cb, &b);
    for (Res *r = dev->init; r; r = r->init_next) { r->fresh = false; if (r->img) image_general(v, cb, r); else v->vkCmdFillBuffer(cb, r->buf, 0, VK_WHOLE_SIZE, 0); }
    dev->init = NULL; full_barrier(v, cb); v->vkEndCommandBuffer(cb); for (int i = 0; i < dev->nlane; i++) if (&dev->lane[i] != l) dev->lane[i].wait[l - dev->lane] = l->sent + 1; return cb; // làn khác dùng tài nguyên mới thì phải sau chỗ này
}
static void submit(Device *dev, Lane *ln, const VkCommandBuffer *cb, u32 n) { // dev->mu đang giữ
    VKD; VkCommandBufferSubmitInfo one[64], *l = n + 1 > 64 ? malloc((n + 1) * sizeof *l) : one; if (!l) { device_lost(dev); return; }
    l[0] = VKS(VkCommandBufferSubmitInfo, COMMAND_BUFFER_SUBMIT_INFO), .commandBuffer = prologue(dev, ln) }; for (u32 i = 0; i < n; i++) { l[i + 1] = l[0]; l[i + 1].commandBuffer = cb[i]; }
    VkSemaphoreSubmitInfo s = VKS(VkSemaphoreSubmitInfo, SEMAPHORE_SUBMIT_INFO), .semaphore = ln->tl, .value = ln->sent + 1, .stageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT }, w[LANES]; u32 nw = 0;
    for (int k = 0; k < dev->nlane; k++) if (ln->wait[k] > dev->lane[k].seen) { w[nw] = s; w[nw].semaphore = dev->lane[k].tl; w[nw++].value = ln->wait[k]; }
    memset(ln->wait, 0, sizeof ln->wait);
    VkSubmitInfo2 q = VKS(VkSubmitInfo2, SUBMIT_INFO_2), .waitSemaphoreInfoCount = nw, .pWaitSemaphoreInfos = w, .commandBufferInfoCount = n + 1, .pCommandBufferInfos = l, .signalSemaphoreInfoCount = 1, .pSignalSemaphoreInfos = &s };
    if (dev->measuring && n && !dev->first_submit) dev->first_submit = now_ns();
    if (n && (dev->early || dev->measuring)) { dev->batches++; dev->buffers += n; }
    pthread_mutex_lock(ln->mu); VkResult r = gpu_submit(v, ln->q, &q, VK_NULL_HANDLE); pthread_mutex_unlock(ln->mu); frame_submit();
    if (r) { warn("vkQueueSubmit2 trả %d", r); device_lost(dev); } else ln->sent_at[++ln->sent & 63] = now_ns();
    MARK("nop", (ln - dev->lane) * 1000 + n, ln->sent);
    if (l != one) free(l);
}
static void bind_run(Device *dev, Lane *ln, Bind *b) { // gắn ô nhớ, xếp giữa các lần nộp của làn
    VkSemaphore ws[LANES + 1], ss = ln->tl; u64 wv[LANES + 1], sv = ln->sent + 1; u32 nw = 0; ln->wait[ln - dev->lane] = ln->sent; for (int k = 0; k < dev->nlane; k++) if (ln->wait[k] > dev->lane[k].seen) { ws[nw] = dev->lane[k].tl; wv[nw++] = ln->wait[k]; }
    memset(ln->wait, 0, sizeof ln->wait);
    VkTimelineSemaphoreSubmitInfo t = VKS(VkTimelineSemaphoreSubmitInfo, TIMELINE_SEMAPHORE_SUBMIT_INFO), .waitSemaphoreValueCount = nw, .pWaitSemaphoreValues = wv, .signalSemaphoreValueCount = 1, .pSignalSemaphoreValues = &sv }; VkSparseBufferMemoryBindInfo bi = { b->buf, b->nb, b->mem }; VkSparseImageOpaqueMemoryBindInfo oi = { b->img, b->no, b->mem }; VkSparseImageMemoryBindInfo ii = { b->img, b->ni, b->tex };
    VkBindSparseInfo i = VKS(VkBindSparseInfo, BIND_SPARSE_INFO), .pNext = &t, .waitSemaphoreCount = nw, .pWaitSemaphores = ws, .bufferBindCount = b->nb != 0, .pBufferBinds = &bi, .imageOpaqueBindCount = b->no != 0, .pImageOpaqueBinds = &oi, .imageBindCount = b->ni != 0, .pImageBinds = &ii, .signalSemaphoreCount = 1, .pSignalSemaphores = &ss };
    pthread_mutex_lock(ln->mu); VkResult r = dev->bind_sparse(ln->q, 1, &i, VK_NULL_HANDLE); pthread_mutex_unlock(ln->mu); if (r) { warn("vkQueueBindSparse trả %d", r); device_lost(dev); } else { ln->sent_at[++ln->sent & 63] = now_ns(); ln->wait[ln - dev->lane] = ln->sent; } // lần nộp sau phải chờ việc gắn
    free(b->mem); free(b->tex); free(b);
}
static VkCommandBuffer hole_make(Device *dev, Lane *ln, struct Hole *h); static void hole_put(struct Hole *h);
// Không giữ List hay địa chỉ khách sau Close. Mỗi cb có pool riêng.
static void record_ends(Device *dev) {
    VKD;
    for (unsigned i = 0; i < dev->nends && !dev->lost; i++) {
        RecordEnd *r = &dev->ends[i];
        for (u32 j = 0; j < r->n; j++) {
            const u32 *a = r->draw[j].a;
            if (r->draw[j].indexed) v->vkCmdDrawIndexed(r->cb, a[0], a[1], a[2], (i32)a[3], a[4]);
            else v->vkCmdDraw(r->cb, a[0], a[1], a[2], a[3]);
        }
        if (r->pass) v->vkCmdEndRendering(r->cb);
        if (v->vkEndCommandBuffer(r->cb)) device_lost(dev);
    }
    dev->nends = 0;
}
// Chỉ mở tới Signal cần thiết của chính hàng COPY. Wait có thể đến trước Signal.
static bool copy_waited(Device *dev, QOp *first) {
    for (QOp *s = first; s; s = s->next) {
        if (s->kind != OP_SIGNAL) continue;
        if (s->polled) return true;
        Fence *f = s->f;
        for (Waiter *w = f->wait; w; w = w->next)
            if (w->v <= s->v && w->v > f->sent) return true;
        for (Queue *q = dev->queues; q; q = q->next) {
            QOp *w = q->head;
            if (w && w->kind == OP_WAIT && w->f == f && w->v <= s->v &&
                w->v > f->sent && w->v > f->value) return true;
        }
    }
    return false;
}
static u32 copy_slice(Device *dev, QOp *o, u64 now) {
    bool free_run = load_unlimited(&dev->load,now,dev->drain_load);
    u32 take = 0;
    while (o->cursor + take < o->n) {
        u64 ns = load_cost(o->cb[o->cursor + take]);
        if (!load_take(&dev->load,ns,free_run)) {
            if (!copy_waited(dev,o)) break;
            free_run = true;
            load_take(&dev->load,ns,true);
        }
        take++;
    }
    return take;
}
static void pump(Device *dev) { // chạy việc của mọi hàng đợi tới khi ai cũng xong hoặc đang chờ. dev->mu đang giữ
    if (dev->nends) record_ends(dev);
    dev->held = 0;
    dev->deferred = false;
    dev->pending = dev->queued_buffers = 0; dev->urgent = false;
    for (bool more = true; more;) {
        more = false;
        for (Queue *q = dev->queues; q; q = q->next) while (q->head) {
            QOp *o = q->head; Lane *ln = &dev->lane[q->lane];
            if (dev->lost) {
                q->head = o->next;
                if (!q->head) q->tail = &q->head;
                if (o->f) com_unhold(o->f);
                if (o->hole) hole_put(o->hole);
                if (o->bind) { free(o->bind->mem); free(o->bind->tex); free(o->bind); }
                free(o);
                continue;
            }
            if (o->kind == OP_WAIT && o->f->sent < o->v && o->f->value < o->v) break;
            if (o->kind == OP_RUN) { // các lần nộp liền nhau, không có tín hiệu ở giữa thì chương trình không phân biệt được: nộp một lần
                if (o->paced) {
                    // Để nguyên đầu FIFO, kể cả Signal và Wait phía sau phần chưa nộp.
                    u32 left = o->n - o->cursor;
                    unsigned before = dev->load.lists;
                    u32 take = copy_slice(dev,o,now_ns());
                    if (take) submit(dev, ln, o->cb + o->cursor, take);
                    if (!dev->lost && atomic_load_explicit(&ram_stats,memory_order_relaxed))
                        load_peak(dev->load.lists,dev->load.lists-before);
                    o->cursor += take;
                    if (dev->lost) continue;
                    if (take < left) { dev->deferred = true; break; }
                    goto consumed;
                }
                u32 n = 0, k = 0; QOp *e = o; for (; e && !e->paced && e->kind == OP_RUN; e = e->next) { n += e->n; k++; if (!(dev->early || opt_on(OPT_SYNC_BATCH)) || (dev->early && n >= dev->threshold)) break; }
                if (k > 1) { VkCommandBuffer *all = malloc((n + 1) * sizeof *all); if (all) { n = 0; for (u32 i = 0; i < k; i++) { QOp *x = q->head; memcpy(all + n, x->cb, x->n * sizeof *all); n += x->n; q->head = x->next; free(x); } if (!q->head) q->tail = &q->head; submit(dev, ln, all, n); free(all); opt_count(OPT_SYNC_BATCH, k - 1); more = true; continue; } }
                submit(dev, ln, o->cb, o->n);
            }
            if (o->kind == OP_BIND) bind_run(dev, ln, o->bind);
            if (o->kind == OP_HOLE) { VkCommandBuffer cb = hole_make(dev, ln, o->hole); if (cb) submit(dev, ln, &cb, 1); hole_put(o->hole); }
            if (o->kind == OP_SIGNAL) {
                o->f->sent = o->v; o->f->lane = q->lane; o->f->at = ln->sent; Done *d = calloc(1, sizeof *d);
                if (!d) { device_lost(dev); com_unhold(o->f); }
                else { d->lane = q->lane; d->at = ln->sent; d->f = o->f; d->v = o->v; *dev->done_tail = d; dev->done_tail = &d->next; } // lượt giữ chuyển sang Done
                for (int k = 0; k < dev->nlane && d; k++) if (ln->wait[k] > dev->lane[k].seen && (k != q->lane || ln->wait[k] < ln->sent)) { submit(dev, ln, NULL, 0); d->at = o->f->at = ln->sent; } // Wait rồi Signal mà không có việc ở giữa: tín hiệu vẫn phải sau làn kia
            }
            if (o->kind == OP_WAIT) { if (o->f->lane != q->lane && o->f->sent >= o->v) ln->wait[o->f->lane] = MAX(ln->wait[o->f->lane], o->f->at); com_unhold(o->f); }
consumed:
            q->head = o->next; if (!q->head) q->tail = &q->head; free(o); more = true;
        }
    }
    unit_tidy(dev); settle(dev); pthread_cond_broadcast(&dev->work); pthread_cond_broadcast(&dev->cv);
}
static void flush_submit(Device *dev) {
    if (dev->threaded) drain_copy(dev);
    else pump(dev);
}
// Tín hiệu CPU có thể mở một hàng đang kẹt dù không còn lệnh mới.
static void resume_queues(Device *dev) {
    if (!dev->threaded) { pump(dev); return; }
    if (!dev->pending) dev->pending = 1;
    dev->urgent = true;
    pthread_cond_signal(&dev->dispatch);
}
static void *submit_main(void *arg) {
    Device *dev = arg;
    extern void role_submit(void) __attribute__((weak));
    if (role_submit) role_submit();
    sigset_t all; sigfillset(&all); pthread_sigmask(SIG_BLOCK, &all, NULL);
    LOCK(dev->mu);
    for (;;) {
        while (!dev->pending) {
            if (!dev->deferred) pthread_cond_wait(&dev->dispatch, &dev->mu);
            else {
                i64 end = dev->load_deadline;
                if (now_ns() >= end) break;
                struct timespec t = {end / 1000000000, end % 1000000000};
                pthread_cond_timedwait(&dev->dispatch, &dev->mu, &t);
            }
        }
        // Chỉ gom khi mọi làn có việc mới đều còn bận.
        if (dev->early && !dev->urgent && dev->queued_buffers < dev->threshold) {
            bool busy = true;
            for (Queue *q = dev->queues; q && busy; q = q->next) if (q->head && q->head->kind == OP_RUN) {
                Lane *l = dev->lane + q->lane;
                if (l->sent != l->seen) lane_seen(dev, l);
                busy = l->sent != l->seen;
            }
            i64 end = dev->queued_at + BATCH_US * 1000;
            if (busy && now_ns() < end) {
                struct timespec t = {end / 1000000000, end % 1000000000};
                pthread_cond_timedwait(&dev->dispatch, &dev->mu, &t);
                continue;
            }
        }
        pump(dev);
    }
    return NULL;
}
static void dispatch_init(Device *dev) {
    const char *dem = getenv("VIGIL_DEM"), *limit = getenv("VIGIL_GPU_BATCH");
    dev->measuring = dem && !strcmp(dem, "1");
    dev->early = opt_on(OPT_GPU_EARLY);
    long n = limit ? strtol(limit, NULL, 10) : 0;
    dev->threshold = n > 0 && n <= DISPATCH_MAX ? (unsigned)n : 8;
    if (dev->measuring) dev->window = dev->frame_start = now_ns();
    if (!dev->early && !opt_on(OPT_GPU_THREAD) && !opt_on(OPT_GPU_SMOOTH)) return;
    pthread_condattr_t attr;
    if (pthread_condattr_init(&attr)) return;
    int err = pthread_condattr_setclock(&attr, CLOCK_MONOTONIC);
    if (!err) err = pthread_cond_init(&dev->dispatch, &attr);
    pthread_condattr_destroy(&attr);
    if (err) return;
    pthread_t thread;
    if (!role_create(&thread, NULL, submit_main, dev)) {
        pthread_detach(thread);
        dev->threaded = true;
        dev->paced = opt_on(OPT_GPU_SMOOTH);
        dev->record = opt_on(OPT_GPU_THREAD);
    } else pthread_cond_destroy(&dev->dispatch);
}
static void queue_batch(Queue *q, QOp *o, void **lists, u32 count);
static void queue_push(Queue *q, QOp *o) { queue_batch(q,o,NULL,0); }
static void scene_batch12(Queue *q, QOp *op, void **lists, u32 count);
static void dispatch_reserve(Device *dev) {
    if (dev->pending < DISPATCH_MAX) return;
    dev->full_count++;
    drain_submit(dev);
}
static void dispatch_append(Device *dev, Queue *q, QOp *o) {
    if (dev->paced) o->order = ++dev->order;
    *q->tail = o;
    q->tail = &o->next;
    if (!dev->threaded) return;
    if (!dev->pending++) dev->queued_at = now_ns();
    dev->queued_buffers += o->n;
    bool wake = !dev->urgent && (o->kind != OP_RUN || dev->queued_buffers >= dev->threshold);
    dev->urgent |= wake;
    if (dev->pending == 1 || wake) pthread_cond_signal(&dev->dispatch);
}
static void queue_batch(Queue *q, QOp *o, void **lists, u32 count) {
    Device *dev = q->o.dev; LOCK(dev->mu);
    if (dev->threaded) dispatch_reserve(dev);
    if (lists && q->scene) scene_batch12(q,o,lists,count);
    dispatch_append(dev, q, o);
    Lane *ln = &dev->lane[q->lane];
    if (dev->threaded) {
        if (o->kind == OP_RUN) opt_count(dev->early ? OPT_GPU_EARLY : OPT_GPU_THREAD, o->n);
        UNLOCK(dev->mu);
        return;
    }
    // GPU còn đang bận thì chưa vội nộp: đợi lần nộp kế, tín hiệu, Present, hoặc 1 ms
    bool hold = o->kind == OP_RUN && opt_on(OPT_SYNC_BATCH) && dev->held < 32 && (ln->seen < ln->sent && (lane_seen(dev, ln), ln->seen < ln->sent));
    if (hold) { if (!dev->held) pthread_cond_broadcast(&dev->work); dev->held += (int)MAX(o->n, 1u); } else pump(dev);
    UNLOCK(dev->mu);
}

// ======== tài nguyên ========
// Sổ địa chỉ GPU: bên đọc (mỗi hằng số, mỗi vertex buffer một lượt) không lấy khoá, chỉ đọc lại nếu va_seq đổi giữa chừng. Bên ghi giữ va_mu.
// Bảng cũ không giải phóng vì có thể còn người đọc; mỗi bảng gấp đôi bảng trước nên tổng phần bỏ lại nhỏ hơn bảng đang dùng.
static void va_open(Device *dev) { pthread_rwlock_wrlock(&dev->va_mu); atomic_store_explicit(&dev->va_seq, dev->va_seq + 1, memory_order_relaxed); atomic_thread_fence(memory_order_release); }
static void va_close(Device *dev) { atomic_fetch_add_explicit(&dev->va_seq, 1, memory_order_release); pthread_rwlock_unlock(&dev->va_mu); }
static void va_set(VaEnt *e, u64 lo, u64 n, Res *r) { atomic_store_explicit(&e->lo, lo, memory_order_relaxed); atomic_store_explicit(&e->n, n, memory_order_relaxed); atomic_store_explicit(&e->r, r, memory_order_relaxed); }
static void va_add(Res *r) {
    Device *dev = r->o.dev; va_open(dev); VaTab *t = dev->va; int n = dev->va_n;
    if (!t || n == t->cap) {
        int cap = t ? t->cap * 2 : 256; VaTab *b = calloc(1, sizeof *b + (size_t)cap * sizeof(VaEnt)); if (!b) { va_close(dev); return; }
        b->cap = cap; if (t) memcpy(b->e, t->e, (size_t)n * sizeof(VaEnt)); b->old = t; atomic_store_explicit(&dev->va, b, memory_order_release); t = b;
    }
    int i = n; for (; i > 0 && t->e[i - 1].lo > r->va; i--) va_set(&t->e[i], t->e[i - 1].lo, t->e[i - 1].n, t->e[i - 1].r);
    va_set(&t->e[i], r->va, r->size, r); atomic_store_explicit(&dev->va_n, n + 1, memory_order_relaxed); va_close(dev);
}
static void va_del(Res *r) {
    Device *dev = r->o.dev; va_open(dev); VaTab *t = dev->va; int i = 0, n = dev->va_n; while (i < n && t->e[i].r != r) i++;
    if (i < n) { for (; i + 1 < n; i++) va_set(&t->e[i], t->e[i + 1].lo, t->e[i + 1].n, t->e[i + 1].r); atomic_store_explicit(&dev->va_n, n - 1, memory_order_relaxed); }
    va_close(dev);
}
#define RLX(x) atomic_load_explicit(&(x), memory_order_relaxed)
static Res *va_look(Device *dev, u64 va, u64 *off) {
    VaTab *t = RLX(dev->va); if (!t) return NULL; int lo = 0, hi = MIN(RLX(dev->va_n), t->cap);
    while (lo < hi) { int m = (lo + hi) / 2; if (RLX(t->e[m].lo) <= va) lo = m + 1; else hi = m; }
    for (int i = lo - 1; i >= 0 && i >= lo - 8; i--) { u64 at = RLX(t->e[i].lo); if (va - at < RLX(t->e[i].n)) { *off = va - at; return RLX(t->e[i].r); } } // buffer đặt chồng lên nhau: lấy cái gần nhất còn chứa được
    return NULL;
}
// Mỗi luồng nhớ vài buffer vừa tra cùng số hiệu của sổ lúc đó: số hiệu chưa đổi thì câu trả lời cũ còn đúng, khỏi rào. Chỉ nhớ khi buffer tìm được là
// buffer bắt đầu gần va nhất, và chỉ trong khoảng tới buffer kế: có buffer đặt chồng thì vẫn ra đúng cái như khi tra sổ.
typedef struct { Device *dev; u32 seq; u64 lo, n; Res *r; } VaNear; static _Thread_local VaNear va_near[64];
static void va_keep(Device *dev, u64 va, u32 s, VaNear *q) {
    VaTab *t = RLX(dev->va); if (!t) return; int lo = 0, n = MIN(RLX(dev->va_n), t->cap), hi = n;
    while (lo < hi) { int m = (lo + hi) / 2; if (RLX(t->e[m].lo) <= va) lo = m + 1; else hi = m; }
    if (!lo) return;
    VaNear a = { dev, s, RLX(t->e[lo - 1].lo), RLX(t->e[lo - 1].n), RLX(t->e[lo - 1].r) }; if (va - a.lo >= a.n) return;
    if (lo < n) a.n = MIN(a.n, RLX(t->e[lo].lo) - a.lo);
    atomic_thread_fence(memory_order_acquire); if (RLX(dev->va_seq) == s) *q = a;
}
static Res *va_find(Device *dev, u64 va, u64 *off) { // địa chỉ GPU -> buffer chứa nó
    if (!va) return NULL;
    const bool near = opt_on(OPT_GPU_NEAR); VaNear *q = &va_near[(va >> 16 ^ va >> 22) & 63];
    if (near) { const u32 s = RLX(dev->va_seq); if (q->dev == dev && q->seq == s && va - q->lo < q->n) { *off = va - q->lo; return q->r; } atomic_thread_fence(memory_order_acquire); if (!(s & 1)) va_keep(dev, va, s, q); }
    for (int k = opt_on(OPT_GPU_LOOK) ? 64 : 0; k > 0; k--) {
        u32 s = RLX(dev->va_seq); atomic_thread_fence(memory_order_acquire); if (s & 1) continue; // không dùng nạp-acquire: LDAR phải đợi mọi lần ghi STLR trước đó xả hết
        u64 o = 0; Res *r = va_look(dev, va, &o); atomic_thread_fence(memory_order_acquire);
        if (RLX(dev->va_seq) == s) { if (r) *off = o; return r; }
    }
    pthread_rwlock_rdlock(&dev->va_mu); Res *r = va_look(dev, va, off); pthread_rwlock_unlock(&dev->va_mu); return r;
}
static int heap_kind(const HeapProps *p) { switch (p->type) { case 2: return MEM_UPLOAD; case 3: return MEM_LIVE; case 4: return p->page == 2 ? MEM_UPLOAD : p->page == 3 ? MEM_LIVE : MEM_GPU; case 5: return MEM_UPLOAD; } return MEM_GPU; }
static u32 max_mips(const ResDesc *d) { u64 m = MAX(d->w, d->dim == 2 ? 1 : d->h); if (d->dim == 4) m = MAX(m, d->layers); u32 n = 1; while (m > 1) { m >>= 1; n++; } return n; }
static u32 res_check(ResDesc *d) { // điền các ô 0 theo Windows, và chặn số vô lý
    if (!d->samples) return E_INVALIDARG;
    if (d->dim == 1) return !d->w || d->w > 1ull << 40 || d->h != 1 || d->layers != 1 || d->mips != 1 || d->fmt || d->samples != 1 || d->layout != 1 ? E_INVALIDARG : 0;
    if (d->dim < 2 || d->dim > 4 || !d->w || !d->h || !d->layers || d->w > 16384 || d->h > 16384 || d->layers > 2048 || d->samples > 32 || (d->samples & (d->samples - 1))) return E_INVALIDARG;
    if (d->dim == 2 && d->h != 1) return E_INVALIDARG;
    u32 m = max_mips(d); if (!d->mips) d->mips = (u16)m; if (d->mips > m || (d->samples > 1 && d->mips > 1) || !dx_format(d->fmt)) return E_INVALIDARG;
    return 0;
}
static VkBufferCreateInfo buf_info(Dev *v, u64 size) {
    VkBufferCreateInfo b = VKS(VkBufferCreateInfo, BUFFER_CREATE_INFO), .size = align_up(size, 16), .usage = VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_UNIFORM_TEXEL_BUFFER_BIT | VK_BUFFER_USAGE_STORAGE_TEXEL_BUFFER_BIT | VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT
        | VK_BUFFER_USAGE_INDEX_BUFFER_BIT | VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT };
    if (nfam > 1) { b.sharingMode = VK_SHARING_MODE_CONCURRENT; b.queueFamilyIndexCount = nfam; b.pQueueFamilyIndices = fam; }
    if (v->xfb) b.usage |= VK_BUFFER_USAGE_TRANSFORM_FEEDBACK_BUFFER_BIT_EXT | VK_BUFFER_USAGE_TRANSFORM_FEEDBACK_COUNTER_BUFFER_BIT_EXT;
    if (v->conditional) b.usage |= VK_BUFFER_USAGE_CONDITIONAL_RENDERING_BIT_EXT;
    return b;
}
static bool wide_ready(Dev *v) { // driver làm được phép nguyên tử 64 bit trên ảnh R64: điều kiện để Unreal 5 chạy Shader Model 6
    static _Atomic int know; int k = atomic_load(&know); if (k) return k > 1;
    VkFormatProperties3 q = VKS(VkFormatProperties3, FORMAT_PROPERTIES_3) }; VkFormatProperties2 p = VKS(VkFormatProperties2, FORMAT_PROPERTIES_2), .pNext = &q }; v->vkGetPhysicalDeviceFormatProperties2(v->phys, VK_FORMAT_R64_UINT, &p);
    const bool ok = dev_ext(v, "VK_EXT_shader_image_atomic_int64") && v->f.shaderInt64 && v->f12.shaderBufferInt64Atomics && q.optimalTilingFeatures & VK_FORMAT_FEATURE_2_STORAGE_IMAGE_ATOMIC_BIT; atomic_store(&know, ok ? 2 : 1); return ok;
}
static VkFormat img_format(const ResDesc *d, const DxFmt *f) { return (d->flags & 2) && f->depth ? f->depth : f->vk; }
static VkImageAspectFlags fmt_aspect(VkFormat f) {
    switch (f) { case VK_FORMAT_D16_UNORM: case VK_FORMAT_D32_SFLOAT: case VK_FORMAT_X8_D24_UNORM_PACK32: return VK_IMAGE_ASPECT_DEPTH_BIT;
    case VK_FORMAT_D24_UNORM_S8_UINT: case VK_FORMAT_D32_SFLOAT_S8_UINT: case VK_FORMAT_D16_UNORM_S8_UINT: return VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT; case VK_FORMAT_S8_UINT: return VK_IMAGE_ASPECT_STENCIL_BIT; default: return VK_IMAGE_ASPECT_COLOR_BIT; }
}
typedef struct { VkImageFormatListCreateInfo i; VkFormat f[12]; bool limited; } FmtList;
static void fmt_family(const DxFmt *f, FmtList *o) { // mọi định dạng mà view được phép nhìn ảnh này: cùng họ typeless. Có danh sách thì driver giữ được nén dù ảnh cho đổi định dạng
    o->i = VKS(VkImageFormatListCreateInfo, IMAGE_FORMAT_LIST_CREATE_INFO), .pViewFormats = o->f }; u32 n = 0; o->f[n++] = f->vk;
    for (u32 k = 1; k < 116; k++) { const DxFmt *x = dx_format(k); if (!x || !(x == f || (f->typeless && x->typeless == f->typeless) || dx_format(f->typeless) == x)) continue; const VkFormat v[3] = { x->vk, x->srgb, x->uint }; for (int j = 0; j < 3; j++) { bool have = !v[j]; for (u32 q = 0; q < n; q++) have |= o->f[q] == v[j]; if (!have) { if (n == COUNT(o->f)) { o->i.viewFormatCount = 0; return; } o->f[n++] = v[j]; } } }
    o->i.viewFormatCount = n;
}
#include "d3d_fixed.inc"
#include "d3d_rt.inc"
static VkImageCreateInfo img_info(const ResDesc *d, const DxFmt *f, FmtList *fl, bool soft_bc,
                                  Dev *device, const char **reason) {
    if (fl) fl->limited = false;
    VkFormat vf = img_format(d, f); bool ds = fmt_aspect(vf) != VK_IMAGE_ASPECT_COLOR_BIT;
    VkImageCreateInfo i = VKS(VkImageCreateInfo, IMAGE_CREATE_INFO), .imageType = d->dim == 2 ? VK_IMAGE_TYPE_1D : d->dim == 3 ? VK_IMAGE_TYPE_2D : VK_IMAGE_TYPE_3D, .format = vf, .extent = { (u32)d->w, d->h, d->dim == 4 ? d->layers : 1 }, .mipLevels = d->mips, .arrayLayers = d->dim == 4 ? 1 : d->layers,
        .samples = (VkSampleCountFlagBits)d->samples, .usage = VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT, .sharingMode = nfam > 1 ? VK_SHARING_MODE_CONCURRENT : VK_SHARING_MODE_EXCLUSIVE, .queueFamilyIndexCount = nfam > 1 ? nfam : 0, .pQueueFamilyIndices = fam };
    if (!(d->flags & 8)) i.usage |= VK_IMAGE_USAGE_SAMPLED_BIT;
    if ((d->flags & 1) && !ds) i.usage |= VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    if (ds) i.usage |= VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
    if ((d->flags & 4) && !ds) i.usage |= VK_IMAGE_USAGE_STORAGE_BIT;
    if (!ds) i.flags |= VK_IMAGE_CREATE_MUTABLE_FORMAT_BIT | VK_IMAGE_CREATE_EXTENDED_USAGE_BIT;
    if (d->dim == 3 && d->w == d->h && d->layers >= 6 && d->samples == 1) i.flags |= VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT;
    if (d->dim == 4 && (d->flags & 1)) i.flags |= VK_IMAGE_CREATE_2D_ARRAY_COMPATIBLE_BIT;
    if (d->flags & 0x20) i.flags |= VK_IMAGE_CREATE_ALIAS_BIT;
    // Cùng điều kiện khi hỏi kích thước và tạo ảnh. UINT chỉ dùng khi chép khối.
    if (soft_bc && bc_is(vf) && opt_compression() && d->fmt != f->typeless && !(d->flags & 7)) {
        i.flags &= ~(VkImageCreateFlags)(VK_IMAGE_CREATE_MUTABLE_FORMAT_BIT | VK_IMAGE_CREATE_EXTENDED_USAGE_BIT);
        return i;
    }
    if (d->flags & 4 && f->typeless == 15 && wide_ready(dev_get())) return i; // còn phải nhìn được bằng R64: không khai danh sách định dạng, không cố định
    if (fl && !ds && opt_on(OPT_GPU_PACKED)) { fmt_family(f, fl); if (fl->i.viewFormatCount) { i.pNext = &fl->i; } }
    if (device && fl && opt_on(OPT_GPU_RT_LIST) && rt_views(device, &i, fl, d->fmt != f->typeless) && reason)
        *reason = "cặp UNORM/sRGB";
    if (device && !ds && opt_on(OPT_GPU_FIXED_FMT)) {
        const char *why = fixed_format(device, &i, f, d->fmt);
        if (reason) *reason = why;
    }
    return i;
}
static bool res_req(Device *dev, const ResDesc *d, VkMemoryRequirements *q) {
    VKD; VkMemoryRequirements2 r = VKS(VkMemoryRequirements2, MEMORY_REQUIREMENTS_2) };
    if (d->dim == 1) { VkBufferCreateInfo b = buf_info(v, d->w); VkDeviceBufferMemoryRequirements i = VKS(VkDeviceBufferMemoryRequirements, DEVICE_BUFFER_MEMORY_REQUIREMENTS), .pCreateInfo = &b }; dev->buf_req(v->h, &i, &r); }
    else {
        const DxFmt *f = dx_format(d->fmt); if (!f || !img_format(d, f)) return false;
        FmtList fl; VkImageCreateInfo m = img_info(d, f, &fl, !v->bc, v, NULL); VkDeviceImageMemoryRequirements i = VKS(VkDeviceImageMemoryRequirements, DEVICE_IMAGE_MEMORY_REQUIREMENTS), .pCreateInfo = &m, .planeAspect = VK_IMAGE_ASPECT_COLOR_BIT }; BcList bl; bc_image_info(v, &m, &bl); dev->img_req(v->h, &i, &r);
    }
    *q = r.memoryRequirements; return true;
}
static void unit_tidy(Device *dev);
static void drain_before(Device *dev, u64 bytes) {
    if (!opt_on(OPT_MEM_DRAIN) || !atomic_load(&junk_n) || !ram_guard(bytes)) return;
    VKD;
    if (pthread_mutex_trylock(&dev->mu)) return;
    settle(dev);
    // Chỉ chờ giá trị đã nộp. Không chờ tín hiệu tương lai mà chính game phải phát.
    if (dev->junk && ram_guard(bytes) == 2) {
        VkSemaphore sem[LANES]; u64 value[LANES]; u32 n = 0;
        for (int k = 0; k < dev->nlane; k++) {
            Lane *l = &dev->lane[k];
            u64 at = MIN(dev->junk->at[k], l->sent);
            if (at > l->seen) { sem[n] = l->tl; value[n++] = at; }
        }
        if (n) {
            VkSemaphoreWaitInfo w = VKS(VkSemaphoreWaitInfo, SEMAPHORE_WAIT_INFO), .semaphoreCount=n, .pSemaphores=sem, .pValues=value };
            UNLOCK(dev->mu);
            u64 start = now_ns();
            v->vkWaitSemaphores(v->h, &w, 100000000ull);
            { u64 elapsed = now_ns() - start; timing_wait(elapsed); frame_wait_gpu(elapsed); }
            LOCK(dev->mu);
            settle(dev);
        }
    }
    unit_tidy(dev);
    UNLOCK(dev->mu);
    opt_count(OPT_MEM_DRAIN, 1);
}
// Windows luôn đặt heap ở địa chỉ GPU chia hết 64 KB, và Unreal tính chỗ đặt tài nguyên theo địa chỉ đó. Driver chỉ hứa bội của 4 KB: lệch thì xin dư rồi bỏ khúc đầu
static u32 heap_skew(MemHeap *h) {
    Device *dev = h->o.dev; VKD; VkBufferCreateInfo b = buf_info(v, 65536); VkBuffer x; if (v->vkCreateBuffer(v->h, &b, NULL, &x)) return 0;
    VkBindBufferMemoryInfo i = VKS(VkBindBufferMemoryInfo, BIND_BUFFER_MEMORY_INFO), .buffer = x, .memory = h->mem.mem, .memoryOffset = h->mem.off }; VkBufferDeviceAddressInfo a = VKS(VkBufferDeviceAddressInfo, BUFFER_DEVICE_ADDRESS_INFO), .buffer = x };
    u64 va = v->vkBindBufferMemory2(v->h, 1, &i) ? 0 : v->vkGetBufferDeviceAddress(v->h, &a); v->vkDestroyBuffer(v->h, x, NULL); return (u32)(-va & 65535);
}
static bool heap_take(MemHeap *h) {
    Dev *v = h->o.dev->d; if (!gpu_alloc(v, &h->need, h->kind, h->only_buf, false, VK_NULL_HANDLE, VK_NULL_HANDLE, &h->mem)) return false;
    if (h->d.flags & 4 || !heap_skew(h)) return true;
    VkMemoryRequirements more = h->need; more.size += 65536; GpuMem m = h->mem, big; if (!gpu_alloc(v, &more, h->kind, h->only_buf, false, VK_NULL_HANDLE, VK_NULL_HANDLE, &big)) return true;
    h->mem = big; const u32 pad = heap_skew(h); if (pad % MAX(h->grain, 256u)) { gpu_free(v, &big); h->mem = m; return true; }
    gpu_free(v, &m); h->pad = pad; h->mem.off += pad; h->mem.size -= pad; if (h->mem.map) h->mem.map = (u8 *)h->mem.map + pad; return true;
}
static bool heap_ready(MemHeap *h) { // xin bộ nhớ thật cho heap, một lần
    drain_before(h->o.dev, h->need.size);
    static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER; LOCK(mu); bool ok = h->mem.mem || heap_take(h);
    if (ok && h->only_buf && opt_on(OPT_VRAM_SPLIT))
        gpu_group(&h->mem, h->kind == MEM_GPU ? VR_DEFAULT : h->kind == MEM_UPLOAD ? VR_UPLOAD : VR_READ);
    if (ok && h->kind == MEM_GPU && opt_on(OPT_MEM_VRAM_LOG)) gpu_heap_kind(&h->mem, h->d.flags);
    if (ok && h->detail) atomic_store(&h->detail->allocated, h->mem.size);
    if (ok && h->prio > 0) gpu_priority(&h->mem, h->prio);
    UNLOCK(mu); return ok;
}
// Bộ nhớ có đệm mà không tự đồng bộ (loại đọc về của Mali): CPU ghi xong phải đẩy xuống, kể cả khi chỉ ghi số 0 lúc tạo. Nếu không, dòng đệm bẩn
// về sau chép đè lên thứ GPU vừa ghi. Chỉ đụng đúng phần của tài nguyên này: cùng khối còn có tài nguyên khác đang dùng.
static void res_sync(Res *r, bool to_gpu) {
    if (!r || !r->map || r->mem.coherent) return;
    Dev *v = r->o.dev->d; const u64 a = MAX(v->props.limits.nonCoherentAtomSize, 1ull), end = r->heap ? r->heap->mem.off + r->heap->mem.size : r->mem.off + r->mem.size, lo = r->mem.off / a * a; u64 hi = r->buf ? r->mem.off + r->d.w : end;
    hi = (hi + a - 1) / a * a; VkMappedMemoryRange m = VKS(VkMappedMemoryRange, MAPPED_MEMORY_RANGE), .memory = r->mem.mem, .offset = lo, .size = hi > (end + a - 1) / a * a ? VK_WHOLE_SIZE : hi - lo };
    VkResult e = to_gpu ? v->vkFlushMappedMemoryRanges(v->h, 1, &m) : v->vkInvalidateMappedMemoryRanges(v->h, 1, &m); if (e) warn("đồng bộ bộ nhớ trả %d", e);
}
#include "heap_pages.inc"
#include "heap_chunks.inc"
#include "d3d_compact.inc"
static u32 res_create(Device *dev, const ResDesc *desc, const HeapProps *hp, u32 hflags, MemHeap *heap, u64 heap_off, Res **out, bool scratch) {
    VKD; ResDesc d = *desc; u32 e = res_check(&d); if (e) return e;
    if (d.layout == 2 || d.layout == 3) return E_NOTIMPL; // ô 64 KB (tiled resource)
    Res *r = com_new(sizeof *r, K_RES, dev); if (!r) return E_OUTOFMEMORY;
    r->serial = atomic_fetch_add(&serials, 1);
    r->hp = heap ? heap->d.p : *hp; r->hflags = hflags; r->own = !heap; r->heap_off = heap_off; int kind = heap_kind(&r->hp);
    if (!d.align) d.align = d.samples > 1 ? 4 << 20 : 65536;
    VkMemoryDedicatedRequirements ded = { .sType = VK_STRUCTURE_TYPE_MEMORY_DEDICATED_REQUIREMENTS };
    bool pool_rt = opt_on(OPT_MEM_RT_POOL) && !heap && d.dim != 1 && (d.flags & 3);
    r->d = d; VkMemoryRequirements2 q = VKS(VkMemoryRequirements2, MEMORY_REQUIREMENTS_2) };
    if (d.dim == 1) {
        VkBufferCreateInfo b = buf_info(v, d.w);
        if (heap && heap->pages) b.flags = VK_BUFFER_CREATE_SPARSE_BINDING_BIT | VK_BUFFER_CREATE_SPARSE_RESIDENCY_BIT | VK_BUFFER_CREATE_SPARSE_ALIASED_BIT;
        struct { u32 tag; void *next; u64 flags; } usage={1000470006,NULL,b.usage|0x80000000ull};
        if (scratch) b.pNext=&usage;
        if (v->vkCreateBuffer(v->h, &b, NULL, &r->buf)) { com_put(r); return E_OUTOFMEMORY; }
        VkBufferMemoryRequirementsInfo2 i = VKS(VkBufferMemoryRequirementsInfo2, BUFFER_MEMORY_REQUIREMENTS_INFO_2), .buffer = r->buf }; v->vkGetBufferMemoryRequirements2(v->h, &i, &q); r->size = d.w;
    } else {
        r->f = dx_format(d.fmt); if (!r->f || !(r->fmt = img_format(&d, r->f))) { com_put(r); return E_INVALIDARG; }
        if (kind != MEM_GPU && r->hp.type != 4) { com_put(r); return E_INVALIDARG; } // heap UPLOAD, READBACK chỉ chứa buffer
        r->aspect = fmt_aspect(r->fmt); FmtList fl;
        const char *reason = "đã cố định";
        VkImageCreateInfo i = img_info(&d, r->f, &fl, !v->bc, v, &reason); VkResult vr = bc_image12(v, &i, &r->img);
        if (vr) { warn("vkCreateImage định dạng %s trả %d", r->f->name, vr); com_put(r); return vr == VK_ERROR_FORMAT_NOT_SUPPORTED ? E_INVALIDARG : E_OUTOFMEMORY; }
        if (opt_on(OPT_GPU_RT_LIST) && fl.limited && i.pNext == &fl.i)
            opt_count(OPT_GPU_RT_LIST, 1);
        if (opt_on(OPT_GPU_FIXED_FMT)) {
            if (!reason) opt_count(OPT_GPU_FIXED_FMT, 1);
            if (atomic_load_explicit(&ram_stats, memory_order_relaxed) &&
                (!opt_on(OPT_GPU_SAMPLE) || opt_on(OPT_CPU_FRAMELOG) || dev->measuring))
                fprintf(stderr, "gpu.donfmt id=%llu fmt=%s %ux%u usage=%x mutable=%u lý_do=%s nén=chưa_đo\n",
                        (unsigned long long)r->serial, r->f->name, i.extent.width, i.extent.height,
                        i.usage, (unsigned)!!(i.flags & VK_IMAGE_CREATE_MUTABLE_FORMAT_BIT),
                        reason ? reason : "view cùng format");
        }
        if (pool_rt) q.pNext = &ded;
        VkImageMemoryRequirementsInfo2 m = VKS(VkImageMemoryRequirementsInfo2, IMAGE_MEMORY_REQUIREMENTS_INFO_2), .image = r->img }; v->vkGetImageMemoryRequirements2(v->h, &m, &q); kind = MEM_GPU;
    }
    if (heap && heap->chunks) {
        VkMemoryRequirements req=q.memoryRequirements;
        if (!r->buf || heap_off >= heap->d.size || heap_off % req.alignment ||
            heap->need.alignment % req.alignment || req.size > heap->need.size-heap_off) {
            com_put(r); return E_INVALIDARG;
        }
        drain_before(dev,req.size);
        LOCK(chunk_mu);
        bool ok=heap->compact ? compact_place(heap,heap_off,req) : chunk_place(heap,heap_off,req);
        UNLOCK(chunk_mu);
        if (!ok) { com_put(r); return E_OUTOFMEMORY; }
        r->heap=heap;
        atomic_fetch_add(&heap->o.ref,1ull<<32);
        atomic_store(&r->unbound,true);
        detail_res(r,req.size);
        *out=r;
        return D3D_OK;
    }
    if (heap && heap->pages) {
        if (!r->buf || heap_off >= heap->d.size || heap_off % q.memoryRequirements.alignment ||
            q.memoryRequirements.size > heap->need.size - heap_off) { com_put(r); return E_INVALIDARG; }
        if (!page_bind(heap, heap_off, r->buf, q.memoryRequirements)) {
            com_put(r);
            return E_OUTOFMEMORY;
        }
        r->heap = heap;
        atomic_fetch_add(&heap->o.ref, 1ull << 32);
    } else if (heap) {
        if (!heap_ready(heap)) { com_put(r); return E_OUTOFMEMORY; }
        if (heap_off > heap->d.size || q.memoryRequirements.size > align_up(heap->d.size, 65536) - heap_off || heap_off % q.memoryRequirements.alignment || !(q.memoryRequirements.memoryTypeBits >> heap->mem.type & 1)) { warn("CreatePlacedResource: tài nguyên không vừa chỗ trong heap"); com_put(r); return E_INVALIDARG; }
        r->heap = heap; atomic_fetch_add(&heap->o.ref, 1ull << 32); r->mem = heap->mem; r->mem.off += heap_off; if (r->mem.map) r->mem.map = (u8 *)heap->mem.map + heap_off;
    } else {
        drain_before(dev, q.memoryRequirements.size);
        bool separate = d.dim != 1 && (d.flags & 3) && q.memoryRequirements.size > 1 << 20;
        bool ok = vram_pool(pool_rt, ded.requiresDedicatedAllocation)
            ? gpu_target(v, &q.memoryRequirements, separate || ded.prefersDedicatedAllocation, r->img, &r->mem)
            : gpu_alloc(v, &q.memoryRequirements, kind, d.dim == 1, separate || ded.requiresDedicatedAllocation, r->img, r->buf, &r->mem);
        if (!ok) { r->own = false; com_put(r); return E_OUTOFMEMORY; }
        if (r->buf && opt_on(OPT_VRAM_SPLIT))
            gpu_group(&r->mem, kind == MEM_GPU ? VR_DEFAULT : kind == MEM_UPLOAD ? VR_UPLOAD : VR_READ);
        if (r->img && (d.flags & 3)) gpu_label(&r->mem, LOG_RT);
        if (heap_kind(&r->hp) != MEM_GPU) { atomic_fetch_add(&up_n, 1); atomic_fetch_add(&up_bytes, (i64)r->mem.size); }
    }
    VkResult vr;
    if (heap && heap->pages) vr = VK_SUCCESS;
    else if (r->buf) { VkBindBufferMemoryInfo b = VKS(VkBindBufferMemoryInfo, BIND_BUFFER_MEMORY_INFO), .buffer = r->buf, .memory = r->mem.mem, .memoryOffset = r->mem.off }; vr = v->vkBindBufferMemory2(v->h, 1, &b); }
    else { VkBindImageMemoryInfo b = VKS(VkBindImageMemoryInfo, BIND_IMAGE_MEMORY_INFO), .image = r->img, .memory = r->mem.mem, .memoryOffset = r->mem.off }; vr = v->vkBindImageMemory2(v->h, 1, &b); }
    if (vr) { com_put(r); return E_OUTOFMEMORY; }
    if (r->buf) {
        VkBufferDeviceAddressInfo a = VKS(VkBufferDeviceAddressInfo, BUFFER_DEVICE_ADDRESS_INFO), .buffer = r->buf }; r->va = v->vkGetBufferDeviceAddress(v->h, &a); r->map = kind != MEM_GPU ? r->mem.map : NULL; va_add(r);
        if (!heap && r->map) { memset(r->map, 0, d.w); res_sync(r, true); } // Windows đưa bộ nhớ trắng
    }
    if (r->img || (!heap && !r->map && !(hflags & 0x1000))) { r->fresh = true; LOCK(dev->mu); r->init_next = dev->init; dev->init = r; UNLOCK(dev->mu); } // 0x1000: CREATE_NOT_ZEROED
    if (r->img && r->mem.block && opt_on(OPT_MEM_VRAM_LOG)) vram_image(r, true);
    detail_res(r, q.memoryRequirements.size);
    *out = r; return D3D_OK;
}
static u32 res_new(Device *dev,const ResDesc *d,const HeapProps *hp,u32 flags,MemHeap *heap,u64 off,Res **out) {
    return res_create(dev,d,hp,flags,heap,off,out,false);
}

static void res_kill(Res *r) {
    Device *dev = r->o.dev;
    if (r->img && r->mem.block && opt_on(OPT_MEM_VRAM_LOG)) vram_image(r, false);
    detail_drop(r->detail);
    if (r->va) va_del(r);
    LOCK(dev->mu); drain_submit(dev); for (Res **p = &dev->init; r->fresh && *p; p = &(*p)->init_next) if (*p == r) { *p = r->init_next; break; } UNLOCK(dev->mu);
    for (View *w = r->views, *n; w; w = n) { n = w->next; junk_add(dev, J_VIEW, (u64)w->iv, NULL); junk_add(dev, J_BVIEW, (u64)w->bv, NULL); free(w); }
    junk_add(dev, J_BUFFER, (u64)r->buf, NULL); junk_add(dev, J_IMAGE, (u64)r->img, NULL);
    if (r->tiles) { free(r->tiles->map); free(r->tiles); }
    if (r->own && r->mem.mem) { if (heap_kind(&r->hp) != MEM_GPU) { atomic_fetch_sub(&up_n, 1); atomic_fetch_sub(&up_bytes, (i64)r->mem.size); } junk_add(dev, J_MEM, 0, &r->mem); }
    if (r->heap) com_unhold(r->heap);
}
static u32 res_subs(const Res *r) { return (u32)r->d.mips * (r->d.dim == 4 ? 1 : r->d.layers) * (r->aspect == 6 ? 2 : 1); }
static VkImageSubresourceLayers sub_layers(const Res *r, u32 s) { u32 L = r->d.dim == 4 ? 1 : r->d.layers, per = r->d.mips * L; return (VkImageSubresourceLayers){ r->aspect == 6 ? (s / per ? VK_IMAGE_ASPECT_STENCIL_BIT : VK_IMAGE_ASPECT_DEPTH_BIT) : r->aspect, s % r->d.mips, s / r->d.mips % L, 1 }; }
static VkExtent3D mip_size(const Res *r, u32 mip) { return (VkExtent3D){ MAX((u32)r->d.w >> mip, 1u), MAX(r->d.h >> mip, 1u), r->d.dim == 4 ? MAX((u32)r->d.layers >> mip, 1u) : 1 }; }

F(res_Map) {
    Res *r = P(Res, 0); void **out = P(void *, 3); if (U32(1) >= (r->buf ? 1 : res_subs(r))) return E_INVALIDARG;
    if (r->o.dev->lost) { if (out) *out = NULL; return DXGI_ERROR_DEVICE_REMOVED; }
    if (r->img && !out && r->hp.type == 4 && r->hp.page >= 2) return D3D_OK; // ảnh xếp kiểu riêng của GPU: Map chỉ để dùng WriteToSubresource
    if (!r->map) { if (out) *out = NULL; return E_INVALIDARG; }
    res_sync(r, false);
    if (out) *out = r->map;
    return D3D_OK;
}
void *d3d12_direct(void *resource, u64 *size);
void *d3d12_direct(void *resource, u64 *size) { // con trỏ CPU ghi thẳng vào buffer heap DEFAULT khi máy dùng chung bộ nhớ. NULL: phải chép qua buffer tạm
    Res *r = ready_res(resource); if (size) *size = 0; if (!r || !r->buf || !r->mem.map || !r->mem.coherent || (r->hp.type != 1 && r->hp.type != 2)) return NULL;
    Device *dev = r->o.dev; if (r->fresh) { LOCK(dev->mu); if (r->fresh) { for (Res **p = &dev->init; *p; p = &(*p)->init_next) if (*p == r) { *p = r->init_next; break; } r->fresh = false; memset(r->mem.map, 0, r->d.w); } UNLOCK(dev->mu); } // khỏi để lượt xóa trắng của GPU đè lên thứ CPU sắp ghi
    if (size) *size = r->d.w;
    return r->mem.map;
}
F(res_Unmap) { Res *r = P(Res, 0); res_sync(r, true); return 0; }
F(res_GetDesc) { memcpy(P(void, 1), &P(Res, 0)->d, 56); return arg(c, 1); }
F(res_GetDesc1) { memset(P(void, 1), 0, 72); memcpy(P(void, 1), &P(Res, 0)->d, 64); return arg(c, 1); }
F(res_GetGPUVirtualAddress) { Res *r = ready_res(P(void, 0)); return r ? r->va : 0; }
int native_getter(void *fn);
int native_getter(void *fn) { u64 (*f)(Cpu *) = f_res_GetGPUVirtualAddress; return !memcmp(&f, &fn, sizeof fn) ? (int)offsetof(Res, va) : 0; } // jit.c đọc thẳng ô này
F(res_GetHeapProperties) { Res *r = P(Res, 0); if (r->tiles) return E_INVALIDARG; if (P(void, 1)) { memcpy(P(void, 1), &r->hp, 20); P(HeapProps, 1)->create = P(HeapProps, 1)->visible = 1; } if (P(u32, 2)) *P(u32, 2) = r->hflags; return D3D_OK; }
F(heap_GetDesc) { memcpy(P(void, 1), &P(MemHeap, 0)->d, sizeof(HeapDesc)); return arg(c, 1); }
F(notimpl) { return E_NOTIMPL; }

// ======== view và descriptor ========
static View *view_get(Res *r, const VkImageViewCreateInfo *ci, VkImageUsageFlags usage, const VkBufferViewCreateInfo *bi) { // mỗi cách nhìn tạo một lần, sống theo tài nguyên
    Device *dev = r->o.dev; VKD; VkImageViewCreateInfo key; memset(&key, 0, sizeof key);
    if (ci) { key.viewType = ci->viewType; key.format = ci->format; key.components = ci->components; key.subresourceRange = ci->subresourceRange; }
    else { key.format = bi->format; key.subresourceRange = (VkImageSubresourceRange){ 0, (u32)bi->offset, (u32)(bi->offset >> 32), (u32)bi->range, (u32)(bi->range >> 32) }; }
    static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER; LOCK(mu);
    const VkBaseInStructure *more = ci ? ci->pNext : NULL; float min_lod = 0; u64 cut = 0;
    if (more && more->sType == VK_STRUCTURE_TYPE_IMAGE_VIEW_MIN_LOD_CREATE_INFO_EXT) min_lod = ((const VkImageViewMinLodCreateInfoEXT *)more)->minLod;
    if (more && more->sType == VK_STRUCTURE_TYPE_IMAGE_VIEW_SLICED_CREATE_INFO_EXT) cut = (u64)((const VkImageViewSlicedCreateInfoEXT *)more)->sliceOffset << 32 | ((const VkImageViewSlicedCreateInfoEXT *)more)->sliceCount;
    View *w = r->views; while (w && (w->min_lod!=min_lod || w->cut != cut || w->usage != usage || memcmp(&w->ci, &key, sizeof key))) w = w->next;
    if (!w && (w = calloc(1, sizeof *w))) {
        VkResult e; w->ci = key; w->min_lod=min_lod; w->cut = cut; w->usage = usage; w->serial = atomic_fetch_add(&serials, 1);
        if (ci) { VkImageViewUsageCreateInfo u = VKS(VkImageViewUsageCreateInfo, IMAGE_VIEW_USAGE_CREATE_INFO), .usage = usage }; u.pNext=ci->pNext; VkImageViewCreateInfo i = *ci; i.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO; i.pNext = &u; i.image = r->img; e = v->vkCreateImageView(v->h, &i, NULL, &w->iv); }
        else { VkBufferViewCreateInfo b = *bi; b.sType = VK_STRUCTURE_TYPE_BUFFER_VIEW_CREATE_INFO; b.buffer = r->buf; e = v->vkCreateBufferView(v->h, &b, NULL, &w->bv); }
        if (e) { warn("tạo view trả %d", e); free(w); w = NULL; } else { w->next = r->views; r->views = w; }
    }
    UNLOCK(mu); return w;
}
static u32 clamp_n(u32 first, u32 n, u32 total) { return first >= total ? 0 : MIN(n, total - first); }
static VkComponentMapping mapping(u32 m, const DxFmt *f, bool stencil) {
    if (!(m & 0x1000)) m = 0x1688; // mặc định
    VkComponentSwizzle s[4]; for (int k = 0; k < 4; k++) { u32 a = m >> 3 * k & 7; s[k] = a == 4 ? VK_COMPONENT_SWIZZLE_ZERO : a >= 5 ? VK_COMPONENT_SWIZZLE_ONE : stencil ? (a == 1 ? VK_COMPONENT_SWIZZLE_R : VK_COMPONENT_SWIZZLE_ZERO) : f && f->swizzle[a] ? (VkComponentSwizzle)f->swizzle[a] : (VkComponentSwizzle)(VK_COMPONENT_SWIZZLE_R + a); }
    return (VkComponentMapping){ s[0], s[1], s[2], s[3] };
}
static VkFormat view_format(const Res *r, u32 fmt, const DxFmt **f) { *f = dx_format(fmt ? fmt : r->d.fmt); return *f ? (*f)->vk : VK_FORMAT_UNDEFINED; }
static bool stencil_view(u32 f) { return f == 47 || f == 22; } // X24_TYPELESS_G8_UINT, X32_TYPELESS_G8X24_UINT
static Desc buffer_desc(Device *dev, Res *r, bool uav, u32 fmt, u64 first, u32 n, u32 stride, u32 flags) {
    VKD; Desc d = { .kind = D_BUF, .type = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, .res = r }; u32 one = flags & 1 ? 4 : stride; const DxFmt *f = NULL;
    if (!(flags & 1) && fmt) { f = dx_format(fmt); one = f ? f->bytes : 4; d.kind = D_TEXEL; d.type = uav ? VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER : VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER; }
    if (!one || !r) return d;
    d.off = first * one; if (d.off >= r->d.w || first > r->d.w) { d.off = 0; return d; } d.size = MIN((u64)n * one, r->d.w - d.off); if (d.kind == D_TEXEL) d.size -= d.size % one; d.fmt = fmt;
    if (!d.size) return d;
    if (d.kind == D_TEXEL) {
        u64 most = (u64)v->props.limits.maxTexelBufferElements * one; VkBufferViewCreateInfo b = { .format = f ? f->vk : VK_FORMAT_R32_UINT, .offset = d.off, .range = MIN(d.size, most) };
        const u64 al = v->props.limits.minTexelBufferOffsetAlignment; if (d.off % al) { u64 step = al; while (step % one) step += al; const u64 lo = d.off / step * step; d.mip = (u16)((d.off - lo) / one); b.offset = lo; b.range = MIN(d.size + d.off - lo, most); } // driver không nhận chỗ bắt đầu này: view lùi về mốc tròn, số phần tử thừa nằm trong bảng độ lệch, shader tự cộng
        View *w = view_get(r, NULL, 0, &b); d.h = w ? (u64)w->bv : 0; d.serial = w ? w->serial : 0;
    } else {
        d.h = (u64)r->buf; d.serial = r->serial; d.size = MIN(d.size, v->props.limits.maxStorageBufferRange - dev->lean);
    }
    return d;
}
static Desc srv_desc(Device *dev, Res *r, const SrvDesc *in) {
    SrvDesc s = { 0 };
    if (in) s = *in; else if (r) { s.fmt = r->d.fmt; s.map = 0x1688; s.dim = r->buf ? 1 : r->d.dim == 2 ? (r->d.layers > 1 ? 3 : 2) : r->d.dim == 4 ? 8 : r->d.samples > 1 ? (r->d.layers > 1 ? 7 : 6) : r->d.layers > 1 ? 5 : 4; if (s.dim == 3 || s.dim == 5) s.x.u[1] = s.x.u[3] = ~0u; else if (s.dim == 7) s.x.u[1] = ~0u; else s.x.u[1] = ~0u; }
    if (s.dim == 1) { if (r && !r->buf) r = NULL; return buffer_desc(dev, r, false, s.fmt, s.x.buf.first, s.x.buf.n, s.x.buf.stride, s.x.buf.flags); }
    Desc d = { .kind = D_IMAGE, .type = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, .res = r }; if (!r || !r->img) return d;
    const DxFmt *f; VkFormat vf = view_format(r, s.fmt, &f); u32 L = r->d.dim == 4 ? 1 : r->d.layers; VkImageViewCreateInfo i = { .format = vf }; VkImageSubresourceRange *q = &i.subresourceRange;
    q->baseMipLevel = s.x.u[0]; q->levelCount = s.x.u[1]; q->layerCount = 1;
    switch (s.dim) {
    case 2: i.viewType = VK_IMAGE_VIEW_TYPE_1D; break;
    case 3: i.viewType = VK_IMAGE_VIEW_TYPE_1D_ARRAY; q->baseArrayLayer = s.x.u[2]; q->layerCount = s.x.u[3]; break;
    case 4: i.viewType = VK_IMAGE_VIEW_TYPE_2D; break;
    case 5: i.viewType = VK_IMAGE_VIEW_TYPE_2D_ARRAY; q->baseArrayLayer = s.x.u[2]; q->layerCount = s.x.u[3]; break;
    case 6: i.viewType = VK_IMAGE_VIEW_TYPE_2D; q->baseMipLevel = 0; q->levelCount = 1; break;
    case 7: i.viewType = VK_IMAGE_VIEW_TYPE_2D_ARRAY; q->baseMipLevel = 0; q->levelCount = 1; q->baseArrayLayer = s.x.u[0]; q->layerCount = s.x.u[1]; break;
    case 8: i.viewType = VK_IMAGE_VIEW_TYPE_3D; break;
    case 9: i.viewType = VK_IMAGE_VIEW_TYPE_CUBE; q->layerCount = 6; break;
    case 10: i.viewType = VK_IMAGE_VIEW_TYPE_CUBE_ARRAY; q->baseArrayLayer = s.x.u[2]; q->layerCount = s.x.u[3] > L / 6 ? L / 6 * 6 : s.x.u[3] * 6; break;
    default: return d;
    }
    q->levelCount = clamp_n(q->baseMipLevel, q->levelCount, r->d.mips); q->layerCount = clamp_n(q->baseArrayLayer, q->layerCount, L); if (!q->levelCount || !q->layerCount) return d;
    if (s.dim >= 9 && (q->layerCount % 6 || !q->layerCount)) return d;
    if (r->aspect != VK_IMAGE_ASPECT_COLOR_BIT) { bool st = stencil_view(s.fmt) && (r->aspect & VK_IMAGE_ASPECT_STENCIL_BIT); q->aspectMask = st ? VK_IMAGE_ASPECT_STENCIL_BIT : VK_IMAGE_ASPECT_DEPTH_BIT; i.format = r->fmt; i.components = mapping(s.map, NULL, st); }
    else { q->aspectMask = VK_IMAGE_ASPECT_COLOR_BIT; i.components = mapping(s.map, f, false); }
    if ((dev->stats || scene_enabled()) && s.dim == 4 && r->d.mips == 1 && r->d.layers == 1) {
        d.off = r->serial;
        d.size = r->d.w | ((u64)r->d.h << 32);
    }
    static const u8 clamp_at[]={0,0,2,4,3,5,0,0,2,2,4};
    VkImageViewMinLodCreateInfoEXT lod={.sType=VK_STRUCTURE_TYPE_IMAGE_VIEW_MIN_LOD_CREATE_INFO_EXT};
    if (in && clamp_at[s.dim]) memcpy(&lod.minLod,s.x.u+clamp_at[s.dim],4);
    if (lod.minLod>q->baseMipLevel) {
        lod.minLod=fminf(lod.minLod,q->baseMipLevel+q->levelCount-1);
        if (dev_ext(dev->d,"VK_EXT_image_view_min_lod")) i.pNext=&lod;
        else { u32 skip=(u32)lod.minLod-q->baseMipLevel; q->baseMipLevel+=skip; q->levelCount-=skip; }
    }
    View *w = view_get(r, &i, VK_IMAGE_USAGE_SAMPLED_BIT, NULL); if (w) { detail_touch(r, 4); if (opt_on(OPT_MEM_STALE) || opt_on(OPT_MEM_VRAM_LOG)) d.counter_at = r->serial; } d.h = w ? (u64)w->iv : 0; d.serial = w ? w->serial : 0; return d;
}
static Desc uav_desc(Device *dev, Res *r, Res *counter, const UavDesc *in) {
    UavDesc s = { 0 };
    if (in) s = *in; else if (r) { s.fmt = r->d.fmt; s.dim = r->buf ? 1 : r->d.dim == 2 ? (r->d.layers > 1 ? 3 : 2) : r->d.dim == 4 ? 8 : r->d.layers > 1 ? 5 : 4; s.x.u[2] = ~0u; }
    if (s.dim == 1) {
        if (r && !r->buf) r = NULL;
        Desc d = buffer_desc(dev, r, true, s.fmt, s.x.buf.first, s.x.buf.n, s.x.buf.stride, s.x.buf.flags);
        if (counter && counter->buf && s.x.buf.counter < counter->d.w && counter->d.w - s.x.buf.counter >= 4) { d.counter = (u64)counter->buf; d.counter_at = (u32)(s.x.buf.counter / 4); d.serial = d.serial * 0x9E3779B1u ^ counter->serial; }
        return d;
    }
    Desc d = { .kind = D_IMAGE, .type = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, .res = r }; if (!r || !r->img || r->aspect != VK_IMAGE_ASPECT_COLOR_BIT) return d;
    const DxFmt *f; VkFormat vf = view_format(r, s.fmt, &f); u32 L = r->d.dim == 4 ? 1 : r->d.layers; VkImageViewCreateInfo i = { .format = vf, .subresourceRange = { VK_IMAGE_ASPECT_COLOR_BIT, s.x.u[0], 1, 0, 1 } }; VkImageSubresourceRange *q = &i.subresourceRange;
    switch (s.dim) {
    case 2: i.viewType = VK_IMAGE_VIEW_TYPE_1D; break;
    case 4: i.viewType = VK_IMAGE_VIEW_TYPE_2D; break;
    case 3: i.viewType = VK_IMAGE_VIEW_TYPE_1D_ARRAY; q->baseArrayLayer = s.x.u[1]; q->layerCount = s.x.u[2]; break;
    case 5: i.viewType = VK_IMAGE_VIEW_TYPE_2D_ARRAY; q->baseArrayLayer = s.x.u[1]; q->layerCount = s.x.u[2]; break;
    case 8: i.viewType = VK_IMAGE_VIEW_TYPE_3D; break;
    default: return d;
    }
    VkImageViewSlicedCreateInfoEXT cut = { .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_SLICED_CREATE_INFO_EXT };
    q->layerCount = clamp_n(q->baseArrayLayer, q->layerCount, L); if (q->baseMipLevel >= r->d.mips || !q->layerCount) return d;
    d.mip = (u16)q->baseMipLevel; d.layer = (u16)q->baseArrayLayer; d.layers = (u16)q->layerCount; d.fmt = s.fmt ? s.fmt : r->d.fmt;
    if (s.dim == 8) { // chỉ một khúc W của ảnh khối
        const u32 depth = mip_size(r, q->baseMipLevel).depth; d.layer = (u16)MIN(s.x.u[1], depth); d.layers = (u16)clamp_n(s.x.u[1], in ? s.x.u[2] : ~0u, depth); if (!d.layers) return d;
        if (d.layer || d.layers < depth) { if (dev_ext(dev->d, "VK_EXT_image_sliced_view_of_3d")) { cut.sliceOffset = d.layer; cut.sliceCount = d.layers; i.pNext = &cut; } else warn("UAV nhìn một khúc của ảnh khối: driver không có VK_EXT_image_sliced_view_of_3d"); }
    }
    if (scene_enabled() && s.dim == 4 && r->d.mips == 1 && r->d.layers == 1) {
        d.off = r->serial;
        d.size = r->d.w | ((u64)r->d.h << 32);
    }
    View *w = view_get(r, &i, VK_IMAGE_USAGE_STORAGE_BIT, NULL); if (w) { detail_touch(r, 4); if (opt_on(OPT_MEM_STALE) || opt_on(OPT_MEM_VRAM_LOG)) d.counter_at = r->serial; } d.h = w ? (u64)w->iv : 0; d.serial = w ? w->serial : 0;
    if (w && dev->img64 && (d.fmt == 17 || d.fmt == 15)) { i.format = VK_FORMAT_R64_UINT; View *big = view_get(r, &i, VK_IMAGE_USAGE_STORAGE_BIT, NULL); if (big) d.counter = (u64)big->iv; } // shader khai uint64_t dùng view này
    return d;
}
static Desc target_desc(Res *r, u32 fmt, u32 dim, const u32 *u, bool ds, u32 flags) { // RTV, DSV. dim theo số của RTV
    Desc d = { .kind = ds ? D_DSV : D_RTV, .res = r, .ro = (u8)flags }; if (!r || !r->img) return d;
    const DxFmt *f = dx_format(fmt ? fmt : r->d.fmt); VkFormat vf = ds ? r->fmt : f ? f->vk : VK_FORMAT_UNDEFINED; bool vol = r->d.dim == 4; u32 mip = u ? u[0] : 0, first = 0, n = 1, L;
    if (!vf || (ds && r->aspect == VK_IMAGE_ASPECT_COLOR_BIT) || (!ds && r->aspect != VK_IMAGE_ASPECT_COLOR_BIT)) return d;
    if (dim == 3 || dim == 5 || dim == 8) { first = u[1]; n = u[2]; } else if (dim == 7) { mip = 0; first = u[0]; n = u[1]; } else if (dim == 6) mip = 0; else if (!dim) n = ~0u;
    if (mip >= r->d.mips) return d;
    L = vol ? MAX((u32)r->d.layers >> mip, 1u) : r->d.layers; n = clamp_n(first, n, L); if (!n) return d;
    VkImageViewCreateInfo i = { .viewType = r->d.dim == 2 ? VK_IMAGE_VIEW_TYPE_1D_ARRAY : VK_IMAGE_VIEW_TYPE_2D_ARRAY, .format = vf, .subresourceRange = { r->aspect, mip, 1, first, n } };
    View *w = view_get(r, &i, ds ? VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT : VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT, NULL); if (!w) return d;
    VkExtent3D x = mip_size(r, mip); d.h = (u64)w->iv; d.fmt = (u32)vf; d.mip = (u16)mip; d.layer = (u16)first; d.layers = (u16)n; d.off = x.width; d.size = x.height; return d;
}
static VkSampler sampler_get(Device *dev, const SampDesc *s) {
    VKD; LOCK(dev->mu); Smp *p = dev->samplers; while (p && memcmp(&p->d, s, sizeof *s)) p = p->next;
    if (!p && (p = calloc(1, sizeof *p))) {
        p->d = *s; static const VkSamplerAddressMode am[8] = { 0, VK_SAMPLER_ADDRESS_MODE_REPEAT, VK_SAMPLER_ADDRESS_MODE_MIRRORED_REPEAT, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER, VK_SAMPLER_ADDRESS_MODE_MIRROR_CLAMP_TO_EDGE };
        u32 red = s->filter >> 7 & 3; bool an = (s->filter & 0x40) && v->f.samplerAnisotropy;
        VkSamplerCreateInfo i = VKS(VkSamplerCreateInfo, SAMPLER_CREATE_INFO), .magFilter = s->filter >> 2 & 1, .minFilter = s->filter >> 4 & 1, .mipmapMode = s->filter & 1, .addressModeU = am[s->u & 7], .addressModeV = am[s->v & 7], .addressModeW = am[s->w & 7], .mipLodBias = MIN(MAX(s->bias, -v->props.limits.maxSamplerLodBias), v->props.limits.maxSamplerLodBias),
            .anisotropyEnable = an, .maxAnisotropy = an ? MIN((float)MAX(s->aniso, 1u), v->props.limits.maxSamplerAnisotropy) : 1, .compareEnable = red == 1, .compareOp = red == 1 && s->cmp ? (VkCompareOp)((s->cmp - 1) & 7) : VK_COMPARE_OP_NEVER, .minLod = s->minlod, .maxLod = MAX(s->maxlod, s->minlod) };
        if (!v->f12.samplerMirrorClampToEdge) { if (s->u == 5) i.addressModeU = VK_SAMPLER_ADDRESS_MODE_MIRRORED_REPEAT; if (s->v == 5) i.addressModeV = VK_SAMPLER_ADDRESS_MODE_MIRRORED_REPEAT; if (s->w == 5) i.addressModeW = VK_SAMPLER_ADDRESS_MODE_MIRRORED_REPEAT; }
        VkSamplerReductionModeCreateInfo rm = VKS(VkSamplerReductionModeCreateInfo, SAMPLER_REDUCTION_MODE_CREATE_INFO), .reductionMode = red == 2 ? VK_SAMPLER_REDUCTION_MODE_MIN : VK_SAMPLER_REDUCTION_MODE_MAX }; if (red >= 2 && v->f12.samplerFilterMinmax) i.pNext = &rm;
        VkSamplerCustomBorderColorCreateInfoEXT bc = VKS(VkSamplerCustomBorderColorCreateInfoEXT, SAMPLER_CUSTOM_BORDER_COLOR_CREATE_INFO_EXT) };
        if (s->u == 4 || s->v == 4 || s->w == 4) {
            const float *b = s->border; bool zero = !b[0] && !b[1] && !b[2], one = b[0] == 1 && b[1] == 1 && b[2] == 1;
            if (zero && !b[3]) i.borderColor = VK_BORDER_COLOR_FLOAT_TRANSPARENT_BLACK; else if (zero && b[3] == 1) i.borderColor = VK_BORDER_COLOR_FLOAT_OPAQUE_BLACK; else if (one && b[3] == 1) i.borderColor = VK_BORDER_COLOR_FLOAT_OPAQUE_WHITE;
            else if (v->custom_border) { memcpy(bc.customBorderColor.float32, b, 16); bc.pNext = i.pNext; i.pNext = &bc; i.borderColor = VK_BORDER_COLOR_FLOAT_CUSTOM_EXT; } else i.borderColor = b[3] > 0.5f ? (b[0] > 0.5f ? VK_BORDER_COLOR_FLOAT_OPAQUE_WHITE : VK_BORDER_COLOR_FLOAT_OPAQUE_BLACK) : VK_BORDER_COLOR_FLOAT_TRANSPARENT_BLACK;
        }
        if (v->vkCreateSampler(v->h, &i, NULL, &p->h)) { warn("tạo sampler hỏng"); free(p); p = NULL; } else { p->next = dev->samplers; dev->samplers = p; }
    }
    VkSampler h = p ? p->h : VK_NULL_HANDLE; UNLOCK(dev->mu); return h;
}
static int set_index(const Device *dev, u32 type) { // descriptor loại này nằm ở set nào
    if (type == VK_DESCRIPTOR_TYPE_SAMPLER) return dev->set_samp;
    if (dev->mut) return 0;
    switch (type) { case VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER: return 0; case VK_DESCRIPTOR_TYPE_STORAGE_BUFFER: return 1; case VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE: return 2; case VK_DESCRIPTOR_TYPE_STORAGE_IMAGE: return 3; case VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER: return 4; } return 5;
}
enum { TAIL_COUNTERS = 65536 }; // driver chỉ có 8 set: bộ đếm nằm nhờ trong set của typed UAV, số ô cố định
typedef struct { DHeap *h; int n; VkWriteDescriptorSet w[64]; union { VkDescriptorBufferInfo b; VkDescriptorImageInfo i; VkBufferView t; } u[64]; } Batch;
static void batch_flush(Batch *b) { if (b->n) { Dev *v = b->h->o.dev->d; v->vkUpdateDescriptorSets(v->h, (u32)b->n, b->w, 0, NULL); } b->n = 0; }
static u32 wide_slot(Batch *b, u32 at, const Desc *d) { // giữ chỗ cho view R64 của ô này, trả chỉ số. Nhiều ô cùng một view thì chung một chỗ
    DHeap *h = b->h; const bool want = d->kind == D_IMAGE && d->type == VK_DESCRIPTOR_TYPE_STORAGE_IMAGE && d->counter; static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER; if (!want && !h->wide) return 0;
    if (!h->wide) { LOCK(mu); if (!h->wide) { Wide *w = calloc(1, sizeof *w); if (w && (w->of = calloc(h->d.n, sizeof *w->of))) { pthread_mutex_init(&w->mu, NULL); h->wide = w; } else free(w); } UNLOCK(mu); if (!h->wide) return 0; }
    Wide *w = h->wide; if (!want && !w->of[at]) return 0;
    LOCK(w->mu); if (w->of[at]) w->e[w->of[at] - 1].refs--; w->of[at] = 0; if (!want) { UNLOCK(w->mu); return 0; }
    u32 k = 0, room = ~0u; for (; k < w->n; k++) { if (w->e[k].refs && w->e[k].serial == d->serial) break; if (!w->e[k].refs && room == ~0u) room = k; }
    bool fresh = k == w->n; if (fresh) { if (room != ~0u) k = room; else if (w->n < IMG64_MOST) w->n++; else { UNLOCK(w->mu); warn("quá %u ảnh UAV 64 bit trong một heap", (u32)IMG64_MOST); return 0; } w->e[k].serial = d->serial; w->e[k].refs = 0; }
    w->e[k].refs++; w->of[at] = (u16)(k + 1); UNLOCK(w->mu);
    if (fresh) { int j = b->n++; b->w[j] = VKS(VkWriteDescriptorSet, WRITE_DESCRIPTOR_SET), .dstSet = h->set[h->o.dev->set_counter], .dstBinding = B_IMG64, .dstArrayElement = k, .descriptorCount = 1, .descriptorType = d->type, .pImageInfo = &b->u[j].i }; b->u[j].i = (VkDescriptorImageInfo){ VK_NULL_HANDLE, (VkImageView)d->counter, VK_IMAGE_LAYOUT_GENERAL }; }
    return k;
}
static void batch_put(Batch *b, u32 at, const Desc *d) {
    if (b->h->image_ids) atomic_store(&b->h->image_ids[at], d->kind == D_IMAGE ? d->counter_at : 0);
    Device *dev = b->h->o.dev; VKD; if (d->kind == D_NONE || d->kind >= D_RTV) return;
    const u32 lean = d->kind == D_BUF && d->type == VK_DESCRIPTOR_TYPE_STORAGE_BUFFER && d->h ? (u32)(d->off & (dev->lean - 1)) : d->kind == D_TEXEL && d->h ? d->mip * 4u : 0; if (b->n > 60) batch_flush(b); const u32 wide = dev->img64 && b->h->d.type == 0 ? wide_slot(b, at, d) : 0; if (wide && b->h->lean) ((u32 *)b->h->lean->map)[at] = wide; else if (b->h->lean) ((u32 *)b->h->lean->map)[at] = lean; // descriptor bắt đầu ở mốc tròn, phần lẻ nằm trong bảng
    if (!d->h && (d->kind == D_SAMPLER || !v->null_descriptor)) return;
    if (b->n > 62) batch_flush(b);
    int k = b->n++; b->w[k] = VKS(VkWriteDescriptorSet, WRITE_DESCRIPTOR_SET), .dstSet = b->h->set[set_index(dev, d->type)], .dstBinding = dev->tail && d->type == VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER ? B_TEXEL : 0, .dstArrayElement = at, .descriptorCount = 1, .descriptorType = d->type, .pBufferInfo = &b->u[k].b, .pImageInfo = &b->u[k].i, .pTexelBufferView = &b->u[k].t };
    if (d->kind == D_BUF) b->u[k].b = (VkDescriptorBufferInfo){ (VkBuffer)d->h, d->h ? d->off - lean : 0, d->h ? d->size + lean : VK_WHOLE_SIZE }; else if (d->kind == D_TEXEL) b->u[k].t = (VkBufferView)d->h;
    else b->u[k].i = (VkDescriptorImageInfo){ d->kind == D_SAMPLER ? (VkSampler)d->h : VK_NULL_HANDLE, d->kind == D_SAMPLER ? VK_NULL_HANDLE : (VkImageView)d->h, VK_IMAGE_LAYOUT_GENERAL };
    if (d->type == VK_DESCRIPTOR_TYPE_STORAGE_BUFFER && d->counter) {
        if (dev->tail && at >= TAIL_COUNTERS) { warn("bộ đếm UAV ở ô %u: driver này chỉ cho dùng %u ô đầu", at, (u32)TAIL_COUNTERS); return; }
        k = b->n++; b->w[k] = b->w[k - 1]; b->w[k].dstSet = b->h->set[dev->set_counter]; b->w[k].dstBinding = B_COUNTER; b->w[k].pBufferInfo = &b->u[k].b; b->u[k].b = (VkDescriptorBufferInfo){ (VkBuffer)d->counter, d->counter_at * 4ull, 4 };
    }
}
static pthread_rwlock_t dheap_mu = PTHREAD_RWLOCK_INITIALIZER; static DHeap *visible[256]; static int visible_n; static _Atomic u32 dheap_seq; static struct { _Atomic u64 lo, hi; _Atomic(DHeap *) h; } span[256]; static _Atomic int span_n; // heap shader thấy được: tra từ CPU handle ra heap
static void spans(void) { // gọi khi đang giữ dheap_mu để ghi: chép visible sang bảng đọc không khoá
    atomic_store_explicit(&dheap_seq, dheap_seq + 1, memory_order_relaxed); atomic_thread_fence(memory_order_release);
    for (int i = 0; i < visible_n; i++) { atomic_store_explicit(&span[i].lo, (u64)visible[i]->at, memory_order_relaxed); atomic_store_explicit(&span[i].hi, (u64)(visible[i]->at + visible[i]->d.n), memory_order_relaxed); atomic_store_explicit(&span[i].h, visible[i], memory_order_relaxed); }
    atomic_store_explicit(&span_n, visible_n, memory_order_relaxed); atomic_fetch_add_explicit(&dheap_seq, 1, memory_order_release);
}
// Như va_near: nhớ khoảng địa chỉ vừa tra và ngăn chứa nó (NULL là khoảng trống giữa các ngăn), dùng lại khi bảng chưa đổi
static _Thread_local struct { u64 lo, hi; DHeap *h; u32 seq; } heap_near[4];
static DHeap *heap_of(const Desc *d) {
    if (opt_on(OPT_GPU_NEAR)) {
        const u32 s = RLX(dheap_seq); for (int i = 0; i < 4; i++) if ((u64)d - heap_near[i].lo < heap_near[i].hi - heap_near[i].lo && heap_near[i].seq == s) return heap_near[i].h;
        atomic_thread_fence(memory_order_acquire);
        if (!(s & 1)) {
            u64 lo = 0, hi = ~0ull; DHeap *h = NULL; int n = RLX(span_n);
            for (int i = 0; i < n; i++) { u64 a = RLX(span[i].lo), b = RLX(span[i].hi); if ((u64)d >= a && (u64)d < b) { lo = a; hi = b; h = RLX(span[i].h); break; } if (b <= (u64)d) lo = MAX(lo, b); else hi = MIN(hi, a); }
            atomic_thread_fence(memory_order_acquire);
            if (RLX(dheap_seq) == s) { static _Thread_local u32 turn; const u32 k = turn++ & 3; heap_near[k].lo = lo; heap_near[k].hi = hi; heap_near[k].h = h; heap_near[k].seq = s; return h; }
        }
    }
    for (int k = opt_on(OPT_GPU_LOOK) ? 64 : 0; k > 0; k--) {
        u32 s = RLX(dheap_seq); atomic_thread_fence(memory_order_acquire); if (s & 1) continue;
        DHeap *h = NULL; int n = RLX(span_n); for (int i = 0; i < n && !h; i++) if ((u64)d >= RLX(span[i].lo) && (u64)d < RLX(span[i].hi)) h = RLX(span[i].h);
        atomic_thread_fence(memory_order_acquire); if (RLX(dheap_seq) == s) return h;
    }
    DHeap *h = NULL; pthread_rwlock_rdlock(&dheap_mu); for (int i = 0; i < visible_n && !h; i++) if (d >= visible[i]->at && d < visible[i]->at + visible[i]->d.n) h = visible[i]; pthread_rwlock_unlock(&dheap_mu); return h; }
static _Thread_local u32 desc_same; // số ô trùng, dồn lại rồi mới báo
static void desc_dup(u32 n) { desc_same += n; if (desc_same >= 256) { opt_count(OPT_GPU_DEDUP, desc_same); desc_same = 0; } }
static void desc_put(u64 handle, const Desc *d) { Desc *at = (Desc *)handle; if (!at || (handle & 63)) return; if (d->serial && !memcmp(at, d, sizeof *d) && opt_on(OPT_GPU_DEDUP)) { desc_dup(1); return; } *at = *d; DHeap *h = d->kind < D_RTV ? heap_of(at) : NULL; if (h) { Batch b; b.n = 0; b.h = h; batch_put(&b, (u32)(at - h->at), d); batch_flush(&b); } }
static void desc_copy_in(Batch *b, Desc *to, const Desc *from, u32 n) { // b giữ các lần ghi lại để nộp một lần cho cả chuỗi dải
    if (!to || !from || ((u64)to & 63) || ((u64)from & 63)) return;
    bool same = opt_on(OPT_GPU_DEDUP); DHeap *h = b->h && to >= b->h->at && to < b->h->at + b->h->d.n ? b->h : heap_of(to); if (!h) { memmove(to, from, (size_t)n * sizeof *to); return; }
    if (h != b->h) { if (b->h) batch_flush(b); b->h = h; b->n = 0; }
    u32 at = (u32)(to - h->at), dup = 0; n = MIN(n, h->d.n - at); if (from < to && from + n > to) { memmove(to, from, (size_t)n * sizeof *to); for (u32 i = 0; i < n; i++) batch_put(b, at + i, to + i); return; }
    for (u32 i = 0; i < n; i++) { if (same && from[i].serial && !memcmp(&to[i], &from[i], sizeof *to)) { dup++; continue; } to[i] = from[i]; batch_put(b, at + i, to + i); } if (dup) desc_dup(dup);
}
static void desc_copy(Desc *to, const Desc *from, u32 n) { Batch b; b.n = 0; b.h = NULL; desc_copy_in(&b, to, from, n); if (b.h) batch_flush(&b); }
F(dev_CreateConstantBufferView) {
    Device *dev = P(Device, 0); VKD; const struct { u64 at; u32 size; } *d = P(void, 1); Desc o = { .kind = D_BUF, .type = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER }; u64 off; Res *r = d ? va_find(dev, d->at, &off) : NULL;
    if (r) { o.res = r; o.h = (u64)r->buf; o.serial = r->serial; o.off = off; o.size = MIN(MIN(d->size ? d->size : 65536, r->size - off), v->props.limits.maxUniformBufferRange); } desc_put(arg(c, 2), &o); return 0;
}
F(dev_CreateShaderResourceView) { Desc d = srv_desc(P(Device, 0), ready_res(P(void, 1)), P(SrvDesc, 2)); desc_put(arg(c, 3), &d); return 0; }
F(dev_CreateUnorderedAccessView) { Desc d = uav_desc(P(Device, 0), ready_res(P(void, 1)), ready_res(P(void, 2)), P(UavDesc, 3)); desc_put(arg(c, 4), &d); return 0; }
F(dev_CreateRenderTargetView) { RtvDesc *s = P(RtvDesc, 2); Desc d = target_desc(ready_res(P(void, 1)), s ? s->fmt : 0, s ? s->dim : 0, s ? s->x.u : NULL, false, 0); desc_put(arg(c, 3), &d); return 0; }
F(dev_CreateDepthStencilView) { static const u32 dim[8] = { 0, 2, 3, 4, 5, 6, 7 }; DsvDesc *s = P(DsvDesc, 2); Desc d = target_desc(ready_res(P(void, 1)), s ? s->fmt : 0, s ? dim[s->dim & 7] : 0, s ? s->u : NULL, true, s ? s->flags : 0); desc_put(arg(c, 3), &d); return 0; }
F(dev_CreateSampler) { if (!P(void, 1)) return 0; Desc d = { .kind = D_SAMPLER, .type = VK_DESCRIPTOR_TYPE_SAMPLER, .h = (u64)sampler_get(P(Device, 0), P(SampDesc, 1)) }; desc_put(arg(c, 2), &d); return 0; }
F(dev_CopyDescriptorsSimple) { desc_copy(P(Desc, 2), P(Desc, 3), U32(1)); return 0; }
F(dev_CopyDescriptors) {
    u32 dn = U32(1), sn = U32(4), di = 0, si = 0, dat = 0, sat = 0; u64 *ds = P(u64, 2), *ss = P(u64, 5); u32 *dc = P(u32, 3), *sc = P(u32, 6); if (!ds || !ss) return 0;
    Batch bt; bt.n = 0; bt.h = NULL;
    while (di < dn && si < sn) {
        u32 a = (dc ? dc[di] : 1) - dat, b = (sc ? sc[si] : 1) - sat, n = MIN(a, b);
        if (n) desc_copy_in(&bt, (Desc *)ds[di] + dat, (Desc *)ss[si] + sat, n);
        dat += n; sat += n; if (n == a) { di++; dat = 0; } if (n == b) { si++; sat = 0; }
    }
    if (bt.h) batch_flush(&bt);
    return 0;
}
static Res *buf_make(Device *dev, u64 n, u32 type);
static u32 heap_create12(Device *dev, DHeapDesc *d, DHeap **out) {
    VKD; if (!d || d->n > 1 << 24 || d->flags & ~1u || NODE_BAD(d->node)) return E_INVALIDARG; bool vis = d->flags & 1, samp = d->type == 1;
    if (vis && (d->type > 1 || d->n > (samp ? dev->cap_samp : dev->cap_view))) { warn("descriptor heap %u ô: quá sức driver", d->n); return E_INVALIDARG; }
    DHeap *h = com_new(sizeof *h, K_DHEAP, dev); if (!h) return E_OUTOFMEMORY; h->d = *d; h->d.node = 1; vis = vis && d->n;
    if (posix_memalign((void **)&h->at, 64, (size_t)MAX(d->n, 1u) * sizeof(Desc))) { h->at = NULL; com_put(h); return E_OUTOFMEMORY; } memset(h->at, 0, (size_t)d->n * sizeof(Desc));
    if (vis) {
        if (!samp && ((opt_on(OPT_MEM_STALE) && atomic_load(&ram_stats)) || opt_on(OPT_MEM_VRAM_LOG)))
            h->image_ids = calloc(d->n, sizeof *h->image_ids);
        static const VkDescriptorType one[6] = { VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER, VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER };
        VkDescriptorPoolSize s[8]; u32 ns = 0; VkDescriptorSetLayout l[SETS_MAX]; u32 cnt[SETS_MAX]; int which[SETS_MAX], n = 0;
        if (samp) { s[ns++] = (VkDescriptorPoolSize){ VK_DESCRIPTOR_TYPE_SAMPLER, d->n }; which[n++] = dev->set_samp; }
        else {
            if (dev->mut) { s[ns++] = (VkDescriptorPoolSize){ VK_DESCRIPTOR_TYPE_MUTABLE_EXT, d->n }; which[n++] = 0; } else for (int k = 0; k < 6; k++) { s[ns++] = (VkDescriptorPoolSize){ one[k], d->n }; which[n++] = k; }
            s[ns++] = (VkDescriptorPoolSize){ VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1 + (dev->tail ? TAIL_COUNTERS : d->n) }; if (dev->img64) s[ns++] = (VkDescriptorPoolSize){ VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, IMG64_MOST }; if (!dev->tail) which[n++] = dev->set_counter;
        }
        VkMutableDescriptorTypeListEXT ml[8] = { 0 }; ml[0] = (VkMutableDescriptorTypeListEXT){ 6, one }; VkMutableDescriptorTypeCreateInfoEXT mi = VKS(VkMutableDescriptorTypeCreateInfoEXT, MUTABLE_DESCRIPTOR_TYPE_CREATE_INFO_EXT), .mutableDescriptorTypeListCount = ns, .pMutableDescriptorTypeLists = ml };
        VkDescriptorPoolCreateInfo pi = VKS(VkDescriptorPoolCreateInfo, DESCRIPTOR_POOL_CREATE_INFO), .pNext = dev->mut && !samp ? &mi : NULL, .flags = VK_DESCRIPTOR_POOL_CREATE_UPDATE_AFTER_BIND_BIT, .maxSets = (u32)n, .poolSizeCount = ns, .pPoolSizes = s };
        if (v->vkCreateDescriptorPool(v->h, &pi, NULL, &h->pool)) { com_put(h); return E_OUTOFMEMORY; }
        for (int k = 0; k < n; k++) { l[k] = dev->layout[which[k]]; cnt[k] = d->n; }
        VkDescriptorSetVariableDescriptorCountAllocateInfo vc = VKS(VkDescriptorSetVariableDescriptorCountAllocateInfo, DESCRIPTOR_SET_VARIABLE_DESCRIPTOR_COUNT_ALLOCATE_INFO), .descriptorSetCount = (u32)n, .pDescriptorCounts = cnt };
        VkDescriptorSetAllocateInfo ai = VKS(VkDescriptorSetAllocateInfo, DESCRIPTOR_SET_ALLOCATE_INFO), .pNext = &vc, .descriptorPool = h->pool, .descriptorSetCount = (u32)n, .pSetLayouts = l }; VkDescriptorSet out[SETS_MAX];
        if (v->vkAllocateDescriptorSets(v->h, &ai, out)) { com_put(h); return E_OUTOFMEMORY; } for (int k = 0; k < n; k++) h->set[which[k]] = out[k];
        if (!samp && (dev->lean > 1 || dev->texel > 1 || dev->img64)) {
            h->lean = buf_make(dev, d->n * 4ull, 2); if (!h->lean || !h->lean->map) { com_put(h); return E_OUTOFMEMORY; } memset(h->lean->map, 0, d->n * 4ull);
            VkDescriptorBufferInfo bi = { h->lean->buf, 0, d->n * 4ull }; VkWriteDescriptorSet w = VKS(VkWriteDescriptorSet, WRITE_DESCRIPTOR_SET), .dstSet = h->set[dev->set_counter], .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, .pBufferInfo = &bi }; v->vkUpdateDescriptorSets(v->h, 1, &w, 0, NULL);
        }
        pthread_rwlock_wrlock(&dheap_mu); bool room = visible_n < COUNT(visible); if (room) { visible[visible_n++] = h; spans(); } pthread_rwlock_unlock(&dheap_mu); if (!room) { com_put(h); return E_OUTOFMEMORY; }
    }
    *out = h;
    return D3D_OK;
}
F(dev_CreateDescriptorHeap) {
    DHeap *h = NULL; LOST(P(Device, 0), P(void *, 3));
    u32 e = heap_create12(P(Device,0),P(DHeapDesc,1),&h);
    return e ? e : com_give(h,P(Guid,2),P(void *,3));
}
static void dheap_kill(DHeap *h) {
    pthread_rwlock_wrlock(&dheap_mu); for (int i = 0; i < visible_n; i++) if (visible[i] == h) { visible[i] = visible[--visible_n]; spans(); break; } pthread_rwlock_unlock(&dheap_mu);
    junk_add(h->o.dev, J_POOL_DESC, (u64)h->pool, NULL); if (h->wide) { pthread_mutex_destroy(&h->wide->mu); free(h->wide->of); free(h->wide); } free(h->image_ids); free(h->at); com_put(h->lean);
}
F(dh_GetDesc) { *P(DHeapDesc, 1) = P(DHeap, 0)->d; return arg(c, 1); }
F(dh_GetCPU) { *P(u64, 1) = (u64)P(DHeap, 0)->at; return arg(c, 1); }
F(dh_GetGPU) { DHeap *h = P(DHeap, 0); *P(u64, 1) = h->d.flags & 1 ? (u64)h->at : 0; return arg(c, 1); }

// ======== root signature: đọc, ghi đoạn RTS0 ========
static u32 rd(const u8 *p, u32 len, u32 at) { u32 v = 0; if (at <= len && len - at >= 4) memcpy(&v, p + at, 4); return v; }
static void rs_free(RootDesc *d) { free(d->p); free(d->r); free(d->s); memset(d, 0, sizeof *d); }
static bool rs_room(RootDesc *d, u32 np, u32 nr, u32 ns) { d->p = calloc(np + 1, sizeof *d->p); d->r = calloc(nr + 1, sizeof *d->r); d->s = calloc(ns + 1, sizeof *d->s); return d->p && d->r && d->s; }
static bool rs_parse(const void *blob, size_t size, RootDesc *d) {
    memset(d, 0, sizeof *d); u32 n = 0; const u8 *b = blob; if (!b || size < 4) return false;
    if (!memcmp(b, "DXBC", 4)) { b = dxbc_chunk(blob, size, "RTS0", &n); if (!b) return false; } else n = (u32)size;
    u32 ver = rd(b, n, 0), np = rd(b, n, 4), pat = rd(b, n, 8), ns = rd(b, n, 12), sat = rd(b, n, 16), sstep = ver >= 3 ? 56 : 52, rstep = ver >= 2 ? 24 : 20, nr = 0;
    if (n < 24 || !ver || ver > 3 || np > 64 || ns > 2032 || (np && (pat > n || (u64)np * 12 > n - pat)) || (ns && (sat > n || (u64)ns * sstep > n - sat))) return false;
    for (u32 i = 0; i < np; i++) if (!rd(b, n, pat + 12 * i)) { u32 k = rd(b, n, rd(b, n, pat + 12 * i + 8)); if (k > n / rstep) return false; nr += k; }
    if (nr > 65536 || !rs_room(d, np, nr, ns)) { rs_free(d); return false; }
    d->ver = ver; d->flags = rd(b, n, 20); d->np = np; d->ns = ns;
    for (u32 i = 0; i < np; i++) {
        RsParam *p = &d->p[i]; p->type = rd(b, n, pat + 12 * i); p->vis = rd(b, n, pat + 12 * i + 4); u32 at = rd(b, n, pat + 12 * i + 8); if (p->type > 4 || at > n) { rs_free(d); return false; }
        if (p->type) { p->a = rd(b, n, at); p->b = rd(b, n, at + 4); p->n = p->type == 1 || ver >= 2 ? rd(b, n, at + 8) : 0; continue; }
        p->nr = rd(b, n, at); p->r0 = d->nr; u32 r = rd(b, n, at + 4); if (r > n || (u64)p->nr * rstep > n - r) { rs_free(d); return false; }
        for (u32 k = 0; k < p->nr; k++, r += rstep) d->r[d->nr++] = (RsRange){ rd(b, n, r), rd(b, n, r + 4), rd(b, n, r + 8), rd(b, n, r + 12), ver >= 2 ? rd(b, n, r + 16) : 0, rd(b, n, r + rstep - 4) };
    }
    for (u32 i = 0; i < ns; i++) memcpy(d->s[i], b + sat + sstep * i, 52);
    return true;
}
// Cấu trúc mà chương trình đưa vào: D3D12_ROOT_SIGNATURE_DESC (ver 1) hoặc DESC1 (ver 2)
typedef struct { u32 np; const u8 *p; u32 ns; const u8 *s; u32 flags; } GuestRoot; // mỗi tham số 32 byte, mỗi sampler 52 (56 ở bản 1.2)
static bool rs_from_guest(const GuestRoot *g, u32 ver, RootDesc *d) {
    memset(d, 0, sizeof *d); if (!g || !ver || ver > 3 || g->np > 64 || g->ns > 2032 || (g->np && !g->p) || (g->ns && !g->s)) return false;
    u32 nr = 0, rstep = ver >= 2 ? 24 : 20; for (u32 i = 0; i < g->np; i++) { const u8 *p = g->p + 32 * i; if (!*(const u32 *)p) { u32 k = *(const u32 *)(p + 8); if (k > 65536) return false; nr += k; } }
    if (nr > 65536 || !rs_room(d, g->np, nr, g->ns)) { rs_free(d); return false; }
    d->ver = ver; d->flags = g->flags; d->np = g->np; d->ns = g->ns;
    for (u32 i = 0; i < g->np; i++) {
        const u8 *q = g->p + 32 * i; const u32 *u = (const u32 *)(q + 8); RsParam *p = &d->p[i]; p->type = *(const u32 *)q; p->vis = *(const u32 *)(q + 24); if (p->type > 4) { rs_free(d); return false; }
        if (p->type) { p->a = u[0]; p->b = u[1]; p->n = p->type == 1 || ver >= 2 ? u[2] : 0; continue; }
        const u8 *r = *(const u8 *const *)(q + 16); p->nr = u[0]; p->r0 = d->nr; if (p->nr && !r) { rs_free(d); return false; }
        for (u32 k = 0; k < p->nr; k++, r += rstep) { const u32 *w = (const u32 *)r; d->r[d->nr++] = (RsRange){ w[0], w[1], w[2], w[3], ver >= 2 ? w[4] : 0, ver >= 2 ? w[5] : w[4] }; }
    }
    for (u32 i = 0; i < g->ns; i++) memcpy(d->s[i], g->s + (ver >= 3 ? 56 : 52) * i, 52);
    return true;
}
typedef struct { u8 *b; size_t n, cap; } Out;
static void put32(Out *o, u32 v) { if (o->n + 4 > o->cap) { size_t cap = o->cap ? o->cap * 2 : 512; u8 *b = realloc(o->b, cap); if (!b) return; o->b = b; o->cap = cap; } memcpy(o->b + o->n, &v, 4); o->n += 4; }
static Blob *blob_new(const void *p, size_t n) { Blob *b = com_new(sizeof *b, K_BLOB, NULL); if (!b) return NULL; b->p = malloc(n ? n : 1); if (!b->p) { com_put(b); return NULL; } if (p) memcpy(b->p, p, n); b->n = n; return b; }
F(blob_ptr) { return (u64)P(Blob, 0)->p; }
F(blob_size) { return P(Blob, 0)->n; }
static Blob *rs_blob(const RootDesc *d) {
    Out o = { 0 }; static const char tag[4] = "DXBC"; u32 t; memcpy(&t, tag, 4); put32(&o, t); for (int k = 0; k < 4; k++) put32(&o, 0); put32(&o, 1); put32(&o, 0); put32(&o, 1); put32(&o, 36); memcpy(&t, "RTS0", 4); put32(&o, t); put32(&o, 0);
    u32 base = (u32)o.n, at = 24 + 12 * d->np, two = d->ver >= 2; bool three = d->ver >= 3; // chỗ của từng tham số nối sau bảng tham số
    put32(&o, d->ver); put32(&o, d->np); put32(&o, 24); put32(&o, d->ns); u32 sat = at; for (u32 i = 0; i < d->np; i++) sat += d->p[i].type == 0 ? 8 + d->p[i].nr * (two ? 24 : 20) : d->p[i].type == 1 || two ? 12 : 8; put32(&o, sat); put32(&o, d->flags);
    for (u32 i = 0; i < d->np; i++) { put32(&o, d->p[i].type); put32(&o, d->p[i].vis); put32(&o, at); at += d->p[i].type == 0 ? 8 + d->p[i].nr * (two ? 24 : 20) : d->p[i].type == 1 || two ? 12 : 8; }
    for (u32 i = 0; i < d->np; i++) {
        const RsParam *p = &d->p[i];
        if (p->type) { put32(&o, p->a); put32(&o, p->b); if (p->type == 1 || two) put32(&o, p->n); continue; }
        put32(&o, p->nr); put32(&o, (u32)o.n + 4 - base);
        for (u32 k = 0; k < p->nr; k++) { const RsRange *r = &d->r[p->r0 + k]; put32(&o, r->type); put32(&o, r->n); put32(&o, r->base); put32(&o, r->space); if (two) put32(&o, r->flags); put32(&o, r->off); }
    }
    for (u32 i = 0; i < d->ns; i++) { for (int k = 0; k < 13; k++) put32(&o, d->s[i][k]); if (three) put32(&o, 0); }
    if (!o.b) return NULL;
    u32 v = (u32)o.n; memcpy(o.b + 24, &v, 4); v -= base; memcpy(o.b + 40, &v, 4); if (dxbc_digest) { u32 h[4]; dxbc_digest(o.b, o.n, h); memcpy(o.b + 4, h, 16); } Blob *b = blob_new(o.b, o.n); free(o.b); return b;
}
static u32 serialize(const void *g, u32 ver, void **out, void **err) {
    if (err) *err = NULL;
    if (!out) return E_INVALIDARG;
    *out = NULL;
    RootDesc d; if (!rs_from_guest(g, ver, &d)) return E_INVALIDARG;
    const char *why = rs_rules(&d); bool empty = false; for (u32 i = 0; i < d.np; i++) empty |= d.p[i].type == 1 && !d.p[i].n; // 0 hằng: chỉ nhắc
    if ((why || empty) && err) { char m[160]; int n = snprintf(m, sizeof m, "Root signature: %s.\n", why ? why : "a parameter has no constants"); *err = blob_new(m, (size_t)n + 1); }
    if (why) { rs_free(&d); return E_INVALIDARG; }
    Blob *b = rs_blob(&d); rs_free(&d); if (!b) return E_OUTOFMEMORY; *out = b; return D3D_OK;
}
F(D3D12SerializeRootSignature) {
    if (P(void *, 2) && U32(1) != 1) { static const char m[] = "Root signature: this call only takes version 1.0.\n"; *P(void *, 2) = NULL; if (P(void *, 3)) *P(void *, 3) = blob_new(m, sizeof m); return E_INVALIDARG; }
    return serialize(P(void, 0), U32(1), P(void *, 2), P(void *, 3)); }
F(D3D12SerializeVersionedRootSignature) { const u32 *v = P(u32, 0); if (!v) return E_INVALIDARG; return serialize(v + 2, *v, P(void *, 1), P(void *, 2)); }
static void *rs_to_guest(const RootDesc *d, u32 ver) { // một khối duy nhất: VERSIONED_DESC, tham số, dải, sampler
    size_t rstep = ver >= 2 ? 24 : 20, pa = 48, ra = pa + 32 * (size_t)d->np, sa = ra + rstep * d->nr, sstep = ver >= 3 ? 56 : 52; u8 *b = calloc(1, sa + sstep * d->ns + 8); if (!b) return NULL;
    *(u32 *)b = ver; GuestRoot *g = (GuestRoot *)(b + 8); g->np = d->np; g->p = d->np ? b + pa : NULL; g->ns = d->ns; g->s = d->ns ? b + sa : NULL; g->flags = d->flags;
    for (u32 i = 0; i < d->np; i++) { u8 *q = b + pa + 32 * i; const RsParam *p = &d->p[i]; u32 *u = (u32 *)(q + 8); *(u32 *)q = p->type; *(u32 *)(q + 24) = p->vis; if (p->type) { u[0] = p->a; u[1] = p->b; if (p->type == 1 || ver >= 2) u[2] = p->n; } else { u[0] = p->nr; *(u8 **)(q + 16) = b + ra + rstep * p->r0; } }
    for (u32 i = 0; i < d->nr; i++) { u32 *w = (u32 *)(b + ra + rstep * i); const RsRange *r = &d->r[i]; w[0] = r->type; w[1] = r->n; w[2] = r->base; w[3] = r->space; if (ver >= 2) { w[4] = r->flags; w[5] = r->off; } else w[4] = r->off; }
    for (u32 i = 0; i < d->ns; i++) memcpy(b + sa + sstep * i, d->s[i], 52);
    return b;
}
static u32 deser_new(const void *blob, size_t n, u32 kind, const Guid *iid, void **out) {
    if (!out) return E_POINTER;
    *out = NULL; RootDesc d; if (!rs_parse(blob, n, &d)) return E_INVALIDARG;
    Deser *o = com_new(sizeof *o, kind, NULL); if (o) { o->ver = d.ver; o->d[1] = rs_to_guest(&d, 1);
        if (d.ver == 1) { // bản 1.0 không có cờ: nghĩa là descriptor và dữ liệu đều có thể đổi
            for (u32 i = 0; i < d.nr; i++) d.r[i].flags = d.r[i].type == 3 ? 1 : 3;
            for (u32 i = 0; i < d.np; i++) if (d.p[i].type >= 2) d.p[i].n = 2;
        }
        o->d[2] = rs_to_guest(&d, 2); o->d[3] = rs_to_guest(&d, 3); } rs_free(&d); if (!o || !o->d[1] || !o->d[2] || !o->d[3]) { com_put(o); return E_OUTOFMEMORY; } return com_give(o, iid, out);
}
F(D3D12CreateRootSignatureDeserializer) { return deser_new(P(void, 0), arg(c, 1), K_DESER, P(Guid, 2), P(void *, 3)); }
F(D3D12CreateVersionedRootSignatureDeserializer) { return deser_new(P(void, 0), arg(c, 1), K_VDESER, P(Guid, 2), P(void *, 3)); }
F(deser_get) { return (u64)P(Deser, 0)->d[1] + 8; }
F(vdeser_at) { Deser *d = P(Deser, 0); u64 *o = P(u64, 2); if (!o) return E_INVALIDARG; u32 v = U32(1); if (!v || v > 3) { *o = 0; return E_FAIL; } *o = (u64)d->d[v]; return D3D_OK; }
F(vdeser_raw) { Deser *d = P(Deser, 0); return (u64)d->d[d->ver]; }

// ======== root signature: chỗ đặt tài nguyên ========
enum { RING_CHUNK = 65536, RING_CHUNKS = 512 };
static u32 res_new(Device *dev, const ResDesc *desc, const HeapProps *hp, u32 hflags, struct MemHeap *heap, u64 heap_off, Res **out);
static Res *buf_make(Device *dev, u64 n, u32 type) { ResDesc d = { .dim = 1, .w = MAX(n, 16ull), .h = 1, .layers = 1, .mips = 1, .samples = 1, .layout = 1, .flags = 4 }; HeapProps hp = { .type = type==5?1:type, .create = 1, .visible = 1 }; Res *r = NULL;
    if (res_create(dev, &d, &hp, 0x1000, NULL, 0, &r, type == 5)) return NULL;
    r->o.inner = true; atomic_fetch_add(&dev->o.ref, (1ull << 32) - 1); // đồ của engine: chương trình không thấy lượt giữ này trên thiết bị
    if (opt_on(OPT_VRAM_SPLIT)) gpu_group(&r->mem, VR_INTERNAL);
    return r;
}
static bool ring_open(Device *dev) { static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER; LOCK(mu); if (!dev->ring) { dev->ring = buf_make(dev, RING_CHUNK * RING_CHUNKS, 2); if (dev->ring && !dev->ring->map) { com_put(dev->ring); dev->ring = NULL; } } UNLOCK(mu); return dev->ring != NULL; }
static u32 root_layout(Root *r) { // chia chỗ cho tham số root rồi tạo pipeline layout. Gọi lại được khi chưa có pipeline nào dùng
    Device *dev = r->o.dev; VKD; RootDesc d = r->d; const char *few = getenv("VIGIL_D3D12_PUSH"); u32 most = MIN(v->props.limits.maxPushConstantsSize, few ? (u32)atoi(few) : 256u); // biến này chỉ để thử đường tràn
    u32 fixed = 0, room, al = (u32)MAX(v->props.limits.minUniformBufferOffsetAlignment, 16ull); r->nspill = r->block = 0;
    for (u32 i = 0; i < d.np; i++) { fixed += d.p[i].type >= 2 ? 8 : d.p[i].type ? d.p[i].n * 4 : 4; d.p[i].spill = 0; }
    if (fixed > 256) return E_INVALIDARG; // quá 64 DWORD
    room = fixed;
    for (;;) { // hằng số nào to nhất, hoặc bị command signature đổi, thì chuyển sang uniform buffer
        int pick = -1; for (u32 i = 0; i < d.np; i++) if (d.p[i].type == 1 && !d.p[i].spill && d.p[i].n) { if (i < 32 && r->want >> i & 1) { pick = (int)i; break; } if (room > most && (pick < 0 || d.p[i].n > d.p[pick].n)) pick = (int)i; }
        if (pick < 0) break;
        d.p[pick].spill = ++r->nspill; d.p[pick].at = r->block; r->block += (u32)align_up(d.p[pick].n * 4, al); room -= d.p[pick].n * 4;
    }
    if (room > most || r->block > 4096 || r->nspill > v->props.limits.maxDescriptorSetUniformBuffersDynamic) { warn("root signature dài %u byte, driver chỉ có %u byte push constant", fixed, most); return E_NOTIMPL; }
    if (r->nspill && !ring_open(dev)) return E_OUTOFMEMORY;
    u32 at = 0; for (u32 i = 0; i < d.np; i++) if (d.p[i].type >= 2) { d.p[i].push = at; at += 8; } // địa chỉ 8 byte đứng trước để khỏi lệch
    for (u32 i = 0; i < d.np; i++) if (d.p[i].type < 2 && !d.p[i].spill) { d.p[i].push = at; at += d.p[i].type ? d.p[i].n * 4 : 4; }
    r->push_size = at; u32 z[2] = { r->want, most }; r->key = hash_of(z, 8, hash_of(d.s, d.ns * sizeof *d.s, hash_of(d.r, d.nr * sizeof *d.r, hash_of(d.p, d.np * sizeof *d.p, (Key){ d.np, d.nr }))));
    if (r->layout) v->vkDestroyPipelineLayout(v->h, r->layout, NULL);
    if (r->statics) v->vkDestroyDescriptorSetLayout(v->h, r->statics, NULL);
    if (r->pool) v->vkDestroyDescriptorPool(v->h, r->pool, NULL);
    r->layout = VK_NULL_HANDLE; r->statics = VK_NULL_HANDLE; r->pool = VK_NULL_HANDLE; r->set = VK_NULL_HANDLE;
    u32 nb = d.ns + r->nspill; VkDescriptorSetLayoutBinding *b = calloc(nb + 1, sizeof *b); VkSampler *sm = calloc(d.ns + 1, sizeof *sm); if (!b || !sm) { free(b); free(sm); return E_OUTOFMEMORY; }
    bool bad = false;
    for (u32 i = 0; i < d.ns; i++) {
        const u32 *s = d.s[i]; SampDesc q; memcpy(&q, s, 28); static const float bc[3][4] = { { 0, 0, 0, 0 }, { 0, 0, 0, 1 }, { 1, 1, 1, 1 } }; memcpy(q.border, bc[MIN(s[7], 2u)], 16); memcpy(&q.minlod, s + 8, 8);
        sm[i] = sampler_get(dev, &q); bad |= !sm[i]; b[i] = (VkDescriptorSetLayoutBinding){ i, VK_DESCRIPTOR_TYPE_SAMPLER, 1, VK_SHADER_STAGE_ALL, &sm[i] };
    }
    for (u32 i = 0; i < r->nspill; i++) b[d.ns + i] = (VkDescriptorSetLayoutBinding){ d.ns + i, VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, 1, VK_SHADER_STAGE_ALL, NULL };
    VkDescriptorSetLayoutCreateInfo li = VKS(VkDescriptorSetLayoutCreateInfo, DESCRIPTOR_SET_LAYOUT_CREATE_INFO), .bindingCount = nb, .pBindings = b }; if (!bad) bad = v->vkCreateDescriptorSetLayout(v->h, &li, NULL, &r->statics); free(b); free(sm);
    VkDescriptorSetLayout l[SETS_MAX]; memcpy(l, dev->layout, sizeof l); l[dev->set_static] = r->statics;
    VkPushConstantRange pr = { VK_SHADER_STAGE_ALL, 0, at }; VkPipelineLayoutCreateInfo pi = VKS(VkPipelineLayoutCreateInfo, PIPELINE_LAYOUT_CREATE_INFO), .setLayoutCount = (u32)dev->nsets, .pSetLayouts = l, .pushConstantRangeCount = at > 0, .pPushConstantRanges = &pr };
    if (!bad) bad = v->vkCreatePipelineLayout(v->h, &pi, NULL, &r->layout);
    if (!bad && nb) {
        VkDescriptorPoolSize s[2] = { { VK_DESCRIPTOR_TYPE_SAMPLER, MAX(d.ns, 1u) }, { VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, MAX(r->nspill, 1u) } }; VkDescriptorPoolCreateInfo q = VKS(VkDescriptorPoolCreateInfo, DESCRIPTOR_POOL_CREATE_INFO), .maxSets = 1, .poolSizeCount = 2, .pPoolSizes = s }; bad = v->vkCreateDescriptorPool(v->h, &q, NULL, &r->pool);
        VkDescriptorSetAllocateInfo a = VKS(VkDescriptorSetAllocateInfo, DESCRIPTOR_SET_ALLOCATE_INFO), .descriptorPool = r->pool, .descriptorSetCount = 1, .pSetLayouts = &r->statics }; if (!bad) bad = v->vkAllocateDescriptorSets(v->h, &a, &r->set);
        for (u32 i = 0; i < d.np && !bad; i++) if (d.p[i].spill) { VkDescriptorBufferInfo bi = { dev->ring->buf, 0, align_up(d.p[i].n * 4, 16) }; VkWriteDescriptorSet w = VKS(VkWriteDescriptorSet, WRITE_DESCRIPTOR_SET), .dstSet = r->set, .dstBinding = d.ns + d.p[i].spill - 1, .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, .pBufferInfo = &bi }; v->vkUpdateDescriptorSets(v->h, 1, &w, 0, NULL); }
    }
    return bad ? E_OUTOFMEMORY : 0;
}
// Cùng một root signature thì trả cùng một đối tượng, như Windows: command signature và pipeline tạo từ hai lần gọi vẫn khớp nhau.
static pthread_mutex_t root_mu = PTHREAD_MUTEX_INITIALIZER; static Root *roots[256];
static bool com_revive(Com *o) { u64 n = atomic_load(&o->ref); while (n) if (atomic_compare_exchange_weak(&o->ref, &n, n + 1)) return true; return false; } // về 0 là đang bị hủy
static void root_forget(Root *r) { LOCK(root_mu); for (Root **p = &roots[r->id.a & 255]; *p; p = &(*p)->next) if (*p == r) { *p = r->next; break; } UNLOCK(root_mu); }
static u32 root_new(Device *dev, const void *blob, size_t n, Root **out) {
    RootDesc d; if (!rs_parse(blob, n, &d)) return E_INVALIDARG;
    u32 head[4] = { d.ver, d.flags, d.np, d.ns }; Key id = hash_of(head, sizeof head, hash_of(d.p, d.np * sizeof *d.p, hash_of(d.r, d.nr * sizeof *d.r, hash_of(d.s, d.ns * sizeof *d.s, (Key){ 7, 8 }))));
    LOCK(root_mu); for (Root *r = roots[id.a & 255]; r; r = r->next) if (r->o.dev == dev && key_eq(r->id, id) && com_revive(&r->o)) { UNLOCK(root_mu); rs_free(&d); *out = r; return D3D_OK; } UNLOCK(root_mu);
    if (rs_rules(&d)) { rs_free(&d); return E_INVALIDARG; } if (rs_reserved(&d)) { rs_free(&d); return E_FAIL; }
    Root *r = com_new(sizeof *r, K_ROOT, dev); if (!r) { rs_free(&d); return E_OUTOFMEMORY; } r->d = d; r->id = id;
    for (u32 i = 0; i < d.np; i++) if (d.p[i].type == 1 && d.p[i].n > 64) { com_put(r); return E_INVALIDARG; }
    for (u32 i = 0; i < d.np; i++) { u32 next = 0; for (u32 k = 0; k < d.p[i].nr; k++) { RsRange *g = &d.r[d.p[i].r0 + k]; if (g->off == ~0u) g->off = next; next = g->off + g->n; } } // nối tiếp dải trước
    u32 e = root_layout(r); if (e) { com_put(r); return e; }
    LOCK(root_mu); r->next = roots[id.a & 255]; roots[id.a & 255] = r; UNLOCK(root_mu); *out = r; return D3D_OK;
}
F(dev_CreateRootSignature) { Root *r = NULL; void **out = P(void *, 5); LOST(P(Device, 0), out); u32 e = NODE_BAD(U32(1)) ? E_INVALIDARG : root_new(P(Device, 0), P(void, 2), arg(c, 3), &r); if (e) { if (out) *out = NULL; return e; } return com_give(r, P(Guid, 4), out); }
typedef struct { const Root *root; int stage; } Where;
// SM4/5.0: chỉ nhận chuỗi thẳng đổi Position.xy sang số nguyên, đặt mip 0 rồi Load.
static u32 tile_shader(const u32 *w, u32 n) {
    if (n < 2 || w[1] != n || w[0] > 0x50) return 0;
    u32 pos = ~0u, temp = ~0u, textures = 0; bool zero = false;
    for (u32 at = 2; at < n; ) {
        const u32 *p = w + at; u32 op = p[0] & 2047, len = p[0] >> 24 & 127;
        if (!len || len > n - at) return 0;
        if ((p[0] >> 31) && op != 45) return 0;
        at += len;
        if (op == 100 && len == 4 && (p[1] & ~0xf0u) == 0x101002 && (p[1] & 0x30) == 0x30 && p[3] == 1) pos = p[2];
        if (op == 88 && len == 4 && ((p[0] >> 11) & 31) == 3 && p[2] < 32) textures |= 1u << p[2];
        if ((op == 27 || op == 28) && len == 5 && p[1] == 0x100032 && (p[3] & ~0xf00u) == 0x101046 && p[4] == pos) {
            temp = p[2]; zero = false;
        } else if (temp != ~0u && op == 54 && (len == 5 || len == 8) && (p[1] & ~0x40u) == 0x100082 && p[2] == temp) {
            zero = len == 5 ? p[3] == 0x4001 && !p[4] : p[3] == 0x4002 && !p[7];
        } else {
            // Hai từ mở rộng chỉ tả loại ảnh và kiểu số, không nhận lệch tọa độ.
            if (zero && op == 45 && (len == 7 || (len == 9 && p[1] == 0x800000c2 && (p[2] & 0x8000003fu) == 3))) {
                const u32 *a = p + len - 4;
                if ((a[0] & ~0x300u) == 0x100c46 && a[1] == temp && (a[2] & ~0xfffu) == 0x107000 &&
                    a[3] < 32 && (textures & (1u << a[3]))) return a[3] + 1;
            }
            temp = ~0u; zero = false;
        }
    }
    return 0;
}
static u32 desc_type(const ShRes *r) { // loại descriptor mà bộ dịch shader khai cho tài nguyên này (d3d.h)
    bool buf = r->dim == DIM_RAW || r->dim == DIM_STRUCT; if (r->cls == RES_SAMPLER) return VK_DESCRIPTOR_TYPE_SAMPLER;
    if (r->cls == RES_CBV) return r->size > 4096 ? VK_DESCRIPTOR_TYPE_STORAGE_BUFFER : VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER;
    if (r->cls == RES_SRV) return r->dim == DIM_TBUF ? VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER : buf ? VK_DESCRIPTOR_TYPE_STORAGE_BUFFER : VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
    return r->dim == DIM_TBUF ? VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER : buf ? VK_DESCRIPTOR_TYPE_STORAGE_BUFFER : VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
}
static bool locate(void *who, int stage, const ShRes *r, ShLoc *o) {
    const Where *w = who; const Root *root = w->root; Device *dev = root->o.dev; static const u8 vis_of[SH_STAGES] = { [SH_VS] = 1, [SH_HS] = 2, [SH_DS] = 3, [SH_GS] = 4, [SH_PS] = 5, [SH_CS] = 0, [SH_AS] = 6, [SH_MS] = 7 };
    u32 vis = stage >= 0 && stage < SH_STAGES ? vis_of[stage] : 0; *o = (ShLoc){ 0 }; if (r->cls > RES_SAMPLER) return false;
    if (r->counter == 4) { // ảnh UAV 64 bit: mảng view R64, chỉ số lấy từ bảng
        ShRes q = *r; q.counter = 0; if (!dev->img64 || !locate(who, stage, &q, o) || o->how != LOC_SET) return false;
        o->set = (u32)dev->set_counter; o->binding = B_IMG64; o->array = true; return true;
    }
    if (r->counter >= 2 && r->dim == DIM_NONE) { // bảng độ lệch: chỉ số y như chỉ số descriptor. counter 3 (độ lệch của bộ đếm): Windows bắt đặt tròn 4 KB nên không có
        if (r->counter != 2 || (dev->lean <= 1 && dev->texel <= 1 && !dev->img64)) return false;
        ShRes q = *r; q.dim = DIM_RAW; q.counter = 0; if (!locate(who, stage, &q, o) || o->how != LOC_SET) return false;
        o->set = (u32)dev->set_counter; o->binding = B_SLOT; o->array = false; return true;
    }
    if (r->space == ~0u) { // ResourceDescriptorHeap, SamplerDescriptorHeap (6.6): chỉ số tính thẳng từ đầu heap
        u32 t = r->cls == RES_SAMPLER ? VK_DESCRIPTOR_TYPE_SAMPLER : desc_type(r); const bool cnt = r->cls == RES_UAV && r->dim == DIM_NONE && r->counter;
        *o = (ShLoc){ .how = LOC_SET, .set = (u32)(cnt ? dev->set_counter : set_index(dev, t)), .binding = cnt ? B_COUNTER : dev->tail && t == VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER ? B_TEXEL : 0, .array = true }; return true;
    }
    static const u8 range_of[4] = { [RES_CBV] = 2, [RES_SRV] = 0, [RES_UAV] = 1, [RES_SAMPLER] = 3 }, param_of[4] = { [RES_CBV] = 2, [RES_SRV] = 3, [RES_UAV] = 4, [RES_SAMPLER] = 9 };
    if (r->cls == RES_SAMPLER) for (u32 i = 0; i < root->d.ns; i++) { const u32 *s = root->d.s[i]; if (s[10] == r->reg && s[11] == r->space && (!s[12] || s[12] == vis || stage == SH_CS)) { *o = (ShLoc){ .how = LOC_SET, .set = (u32)dev->set_static, .binding = i }; return true; } }
    for (u32 i = 0; i < root->d.np; i++) {
        const RsParam *p = &root->d.p[i]; if (p->vis && p->vis != vis && stage != SH_CS) continue;
        if (p->type == param_of[r->cls] && p->a == r->reg && p->b == r->space) { if (r->counter && r->dim == DIM_NONE) return false; *o = (ShLoc){ .how = LOC_ADDR, .offset = p->push }; return true; }
        if (p->type == 1 && r->cls == RES_CBV && p->a == r->reg && p->b == r->space && p->spill) { *o = (ShLoc){ .how = LOC_SET, .set = (u32)dev->set_static, .binding = root->d.ns + p->spill - 1 }; return true; }
        if (p->type == 1 && r->cls == RES_CBV && p->a == r->reg && p->b == r->space) { *o = (ShLoc){ .how = LOC_PUSH, .offset = p->push }; return true; }
        if (p->type) continue;
        for (u32 k = 0; k < p->nr; k++) {
            const RsRange *g = &root->d.r[p->r0 + k]; if (g->type != range_of[r->cls] || g->space != r->space || r->reg < g->base || (g->n != ~0u && r->reg - g->base >= g->n)) continue;
            u32 t = desc_type(r);
            const bool cnt = r->cls == RES_UAV && r->dim == DIM_NONE && r->counter;
            *o = (ShLoc){ .how = LOC_SET, .set = (u32)(cnt ? dev->set_counter : set_index(dev, t)), .binding = cnt ? B_COUNTER : dev->tail && t == VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER ? B_TEXEL : 0, .index = g->off + (r->reg - g->base), .offset = p->push | 0x80000000u, .array = true }; return true;
        }
    }
    warn("shader dùng tài nguyên không có trong root signature: loại %u, thanh ghi %u, space %u", r->cls, r->reg, r->space); return false;
}

// ======== pipeline ========
// Kho SPIR-V trên đĩa nằm ở d3d_vk.c, dùng chung với Direct3D 9 và 11
extern bool spv_cache_get(const void *blob, size_t n, u64 salt, Shader *out) __attribute__((weak)); extern void spv_cache_put(const void *blob, size_t n, u64 salt, const Shader *in) __attribute__((weak)); extern u64 spv_opts_key(const ShOpts *o) __attribute__((weak));
// Jobs are stack-owned. Only the owner translates, reads the cache or calls
// Vulkan. Waiters recheck the table under mu after both success and failure.
typedef struct Translation { struct Translation *next; Key key; bool waited; } Translation;
static struct {
    pthread_mutex_t mu;
    pthread_cond_t changed;
    Translation *building[128];
    Mod *tab[1024];
    bool set;
} mods = { .mu = PTHREAD_MUTEX_INITIALIZER, .changed = PTHREAD_COND_INITIALIZER };

static Mod *mod_acquire(Translation *ticket) {
    const Key k = ticket->key;
    Translation **slot = &mods.building[k.a & 127];
    LOCK(mods.mu);
    for (;;) {
        for (Mod *m = mods.tab[k.a & 1023]; m; m = m->next)
            if (m->m && key_eq(m->key, k)) {
                m->use++;
                UNLOCK(mods.mu);
                opt_count(OPT_GPU_DEDUP, 1);
                return m;
            }
        Translation *x = *slot;
        while (x && !key_eq(x->key, k)) x = x->next;
        if (!x) break;
        x->waited = true;
        pthread_cond_wait(&mods.changed, &mods.mu);
    }
    ticket->next = *slot;
    *slot = ticket;
    UNLOCK(mods.mu);
    return NULL;
}
static void mod_publish(Translation *ticket) { // mods.mu held
    Translation **p = &mods.building[ticket->key.a & 127];
    while (*p != ticket) p = &(*p)->next;
    *p = ticket->next;
    if (ticket->waited) pthread_cond_broadcast(&mods.changed);
}
static void mod_free(Dev *v, Mod *m) { if (!m) return; ram_add(RAM_SHADER, -(i64)m->bytes); if (m->m) v->vkDestroyShaderModule(v->h, m->m, NULL); shader_free(&m->s); free(m); }
// mem.shaderxong: pipeline dựng xong thì driver không còn cần module, mà module chiếm cả trăm MB trong game lớn. Nghỉ quá một giây thì trả; pipeline sau có cần
// thì nạp lại từ kho trên đĩa. Shader không vào được kho (again tắt) thì giữ, vì dựng lại phải dịch từ đầu.
static void mods_done(Dev *v, bool own, Mod **m, int n) {
    if (own) { for (int k = 0; k < n; k++) mod_free(v, m[k]); return; }
    const u64 t = now_ns(); LOCK(mods.mu); for (int k = 0; k < n; k++) { m[k]->use--; m[k]->idle = t; } UNLOCK(mods.mu);
}
static u64 mods_tidy(int level) {
    if (!opt_on(OPT_MEM_SHADER)) return 0;
    const u64 t = now_ns(), old = level > 1 ? 200000000ull : 1000000000ull; u64 sum = 0;
    for (u32 at = 0; at < 1024;) {
        VkShaderModule out[32]; Dev *owner[32]; u32 n = 0; ram_hurry(1); LOCK(mods.mu); ram_hurry(-1);
        for (const u32 end = at + 32; at < end; at++) for (Mod *m = mods.tab[at]; m && n < 32; m = m->next) if (m->m && !m->use && m->again && t > m->idle + old) { owner[n] = m->owner; out[n++] = m->m; m->m = VK_NULL_HANDLE; sum += m->bytes; ram_add(RAM_SHADER, -(i64)m->bytes); }
        UNLOCK(mods.mu); for (u32 k = 0; k < n; k++) owner[k]->vkDestroyShaderModule(owner[k]->h, out[k], NULL);
        ram_yield();
    }
    if (sum) opt_count(OPT_MEM_SHADER, sum);
    return sum;
}
extern u32 dxil_prim_mask(const void *ps, size_t n, const Shader *mesh) __attribute__((weak));
static Mod *shader_make(Device *dev, const Code *code, const Root *root, const SoDesc *so, bool dual, int want, u32 samples, u32 prim, u32 linear, Key *mix) { // prim: hàng đầu vào của PS mà mesh shader phát theo từng hình // NULL: hỏng. GPU_DEDUP bật thì trả bản dùng chung, đừng hủy
    VKD; Where w = { root, want }; ShOpts o = { .who = &w, .locate = locate, .push_size = root->push_size, .demote = v->f13.shaderDemoteToHelperInvocation, .point_size = true, .float_controls = v->props12.shaderSignedZeroInfNanPreserveFloat32, .spec = { dual, !v->f.shaderStorageImageReadWithoutFormat, (dev->lean > 1) | (dev->texel > 1) << 1, samples, prim, 0, linear } };
    if (so && so->n && so->decl && v->xfb) { o.xfb = true; o.so_decl = so->decl; o.so_count = MIN(so->n, 512u); for (u32 k = 0; k < 4 && k < so->ns && so->stride; k++) o.so_stride[k] = so->stride[k]; o.so_raster = (int)so->raster; }
    u32 flags[8] = { dual | samples << 8, (u32)want, dev->mut | (u32)dev->nsets << 4 | dev->lean << 8, opt_on(OPT_GPU_SPV), o.demote, o.push_size, prim, linear }; Key k = hash_of(flags, sizeof flags, hash_of(code->p, code->n, root->key));
    if (o.xfb) { const struct { u32 stream; u32 pad; const char *name; u32 index; u8 b[4]; } *e = so->decl; for (u32 i = 0; i < o.so_count; i++) { if (e[i].name) k = hash_of(e[i].name, strlen(e[i].name), k); u32 x[2] = { e[i].stream, e[i].index }; k = hash_of(e[i].b, 3, hash_of(x, 8, k)); } k = hash_of(o.so_stride, 16, hash_of(&o.so_raster, 4, k)); }
    // Module handles belong to the Vulkan device. Never include a process
    // address in the persistent cache salt.
    // The PSO key is also serialized by GetCachedBlob and pipeline libraries.
    if (dev->texel > 1) k = hash_of(&o.spec[2], sizeof o.spec[2], k);
    *mix = hash_of(&k, sizeof k, *mix);
    u64 local[] = { (u64)(uintptr_t)v, opt_on(OPT_GPU_VRS) };
    k = hash_of(local, sizeof local, k);
    bool share = opt_on(OPT_GPU_DEDUP);
    Translation ticket = { .key = k };
    Mod *m = share ? mod_acquire(&ticket) : NULL;
    if (m) return m;
    m = calloc(1, sizeof *m);
    if (!m) goto failed;
    m->owner = v;
    u64 salt = opt_on(OPT_GPU_PCACHE) && spv_opts_key && spv_cache_get && spv_cache_put ? spv_opts_key(&o) : 0; if (salt) { u64 x[4] = { salt, root->key.a, root->key.b, (u64)want | (u64)dev->mut << 8 | (u64)opt_on(OPT_GPU_SPV) << 9 | (u64)dev->nsets << 12 | (u64)dev->lean << 16 | (u64)dev->texel << 32 | (u64)(prim != 0) << 48 | (u64)dev->img64 << 49 }; salt = hash_of(x, sizeof x, (Key){ 5, 7 }).a | 1; }
    bool hit = salt && spv_cache_get(code->p, code->n, salt, &m->s);
    m->key = k; Shader *s = &m->s;
    if (code_check(code, true)) { warn("shader sai tổng kiểm"); goto failed; }
    if (!hit) {
        const u64 start = now_ns();
        bool ok = shader_dxbc(code->p, code->n, &o, s);
        compile_add(VC_SPV_NS, now_ns() - start);
        if (!ok) {
            const char *dir = getenv("VIGIL_SPV"); if (dir) { char f[600]; snprintf(f, sizeof f, "%s/hong_%016llx.dxbc", dir, (unsigned long long)hash_of(code->p, code->n, (Key){ 1, 2 }).a); FILE *h = fopen(f, "wb"); if (h) { fwrite(code->p, 1, code->n, h); fclose(h); } }
            warn("dịch shader hỏng: %s", s->err[0] ? s->err : "không rõ"); goto failed;
        }
    }
    if (s->stage != want) { warn("shader đặt sai tầng"); goto failed; }
    for (int i = 0; i < s->res_n; i++) m->uav |= s->res[i].cls == RES_UAV;
    if (want == SH_PS && opt_on(OPT_GPU_VRS) && !m->uav && !s->sample_rate && s->out_n > 0) {
        m->coarse_color = vrs_color_only(s->code, s->words);
        for (int i = 0; i < s->out_n; i++)
            if (s->out[i].sysval != 64 || s->out[i].type != 3) m->coarse_color = false;
    }
    m->again = salt != 0; if (salt && !hit) spv_cache_put(code->p, code->n, salt, s);
    const char *dump = getenv("VIGIL_SPV"); if (dump) { static _Atomic int n; char f[600]; snprintf(f, sizeof f, "%s/d12_%03d_%d.spv", dump, atomic_fetch_add(&n, 1), want); FILE *h = fopen(f, "wb"); if (h) { fwrite(s->code, 4, s->words, h); fclose(h); } }
    VkShaderModuleCreateInfo i = VKS(VkShaderModuleCreateInfo, SHADER_MODULE_CREATE_INFO), .codeSize = s->words * 4, .pCode = s->code };
    if (v->vkCreateShaderModule(v->h, &i, NULL, &m->m)) { m->m = VK_NULL_HANDLE; goto failed; }
    m->bytes = (u32)s->words * 4; ram_add(RAM_SHADER, m->bytes);
    if (!share) return m;
    m->use = 1;
    free(s->code); s->code = NULL;
    free(s->res); s->res = NULL; s->res_n = 0;
    LOCK(mods.mu);
    Mod **slot = &mods.tab[k.a & 1023];
    while (*slot && !key_eq((*slot)->key, k)) slot = &(*slot)->next;
    Mod *retired = *slot; // only an evicted entry can still exist for this key
    m->next = retired ? retired->next : NULL;
    *slot = m;
    mod_publish(&ticket);
    bool first = !mods.set;
    mods.set = true;
    UNLOCK(mods.mu);
    free(retired);
    if (first) { opt_unit(OPT_MEM_SHADER, "byte"); ram_tidy(mods_tidy); ram_start(); }
    return m;
failed:
    if (share) { LOCK(mods.mu); mod_publish(&ticket); UNLOCK(mods.mu); }
    mod_free(v, m);
    return NULL;
}
static Root *root_for(Device *dev, void *given, const Code *code) { // PSO không kèm root signature thì lấy trong shader. Trả một lượt giữ
    Root *r = as(given, K_ROOT); if (r) { atomic_store(&r->used, 1); com_ref(r); return r; } r = NULL; if (code->p) root_new(dev, code->p, code->n, &r); return r;
}
static const u8 v_blend[32] = { [1] = VK_BLEND_FACTOR_ZERO, [2] = VK_BLEND_FACTOR_ONE, [3] = VK_BLEND_FACTOR_SRC_COLOR, [4] = VK_BLEND_FACTOR_ONE_MINUS_SRC_COLOR, [5] = VK_BLEND_FACTOR_SRC_ALPHA, [6] = VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA, [7] = VK_BLEND_FACTOR_DST_ALPHA, [8] = VK_BLEND_FACTOR_ONE_MINUS_DST_ALPHA, [9] = VK_BLEND_FACTOR_DST_COLOR, [10] = VK_BLEND_FACTOR_ONE_MINUS_DST_COLOR,
    [11] = VK_BLEND_FACTOR_SRC_ALPHA_SATURATE, [14] = VK_BLEND_FACTOR_CONSTANT_COLOR, [15] = VK_BLEND_FACTOR_ONE_MINUS_CONSTANT_COLOR, [16] = VK_BLEND_FACTOR_SRC1_COLOR, [17] = VK_BLEND_FACTOR_ONE_MINUS_SRC1_COLOR, [18] = VK_BLEND_FACTOR_SRC1_ALPHA, [19] = VK_BLEND_FACTOR_ONE_MINUS_SRC1_ALPHA, [20] = VK_BLEND_FACTOR_CONSTANT_ALPHA, [21] = VK_BLEND_FACTOR_ONE_MINUS_CONSTANT_ALPHA };
static u8 alpha_factor(u8 f) { switch (f) { case VK_BLEND_FACTOR_CONSTANT_COLOR: return VK_BLEND_FACTOR_CONSTANT_ALPHA; case VK_BLEND_FACTOR_ONE_MINUS_CONSTANT_COLOR: return VK_BLEND_FACTOR_ONE_MINUS_CONSTANT_ALPHA; default: return f; } }
static const u8 v_logic[16] = { VK_LOGIC_OP_CLEAR, VK_LOGIC_OP_SET, VK_LOGIC_OP_COPY, VK_LOGIC_OP_COPY_INVERTED, VK_LOGIC_OP_NO_OP, VK_LOGIC_OP_INVERT, VK_LOGIC_OP_AND, VK_LOGIC_OP_NAND, VK_LOGIC_OP_OR, VK_LOGIC_OP_NOR, VK_LOGIC_OP_XOR, VK_LOGIC_OP_EQUIVALENT, VK_LOGIC_OP_AND_REVERSE, VK_LOGIC_OP_AND_INVERTED, VK_LOGIC_OP_OR_REVERSE, VK_LOGIC_OP_OR_INVERTED };
static VkCompareOp cmp_of(u32 f) { return f ? (VkCompareOp)((f - 1) & 7) : VK_COMPARE_OP_ALWAYS; }
static VkStencilOpState stencil_of(const StencilSide *s, u8 rm, u8 wm) { return (VkStencilOpState){ (VkStencilOp)((s->fail - 1) & 7), (VkStencilOp)((s->pass - 1) & 7), (VkStencilOp)((s->zfail - 1) & 7), cmp_of(s->func), rm, wm, 0 }; }
typedef struct { GfxDesc g; Code cs, as, ms; u32 bounds; bool compute; } PsoDesc;
static u32 cached_check(Device *dev, const Code *c);
// Mọi thứ vkCreate*Pipelines cần, gom vào một khối trên heap để dựng được ở luồng nền sau khi hàm tạo đã trả về
typedef struct Build {
    struct Build *next, **link; Device *dev; Pso *pso; Pipe *pp; bool own; Mod *mod[8]; int nmod;
    VkPipelineShaderStageCreateInfo si[5]; VkVertexInputAttributeDescription at[32]; VkVertexInputBindingDescription bd[32]; VkVertexInputBindingDivisorDescriptionEXT dv[32]; VkPipelineVertexInputDivisorStateCreateInfoEXT di; VkPipelineVertexInputStateCreateInfo vi;
    VkPipelineInputAssemblyStateCreateInfo ia; VkPipelineTessellationStateCreateInfo ts; VkPipelineTessellationDomainOriginStateCreateInfo origin; VkPipelineViewportStateCreateInfo vp; VkPipelineRasterizationDepthClipStateCreateInfoEXT dc; VkPipelineRasterizationStateCreateInfo rs;
    VkSampleMask mask[1]; VkPipelineMultisampleStateCreateInfo ms; VkPipelineDepthStencilStateCreateInfo ds; VkPipelineColorBlendAttachmentState ba[8]; VkFormat cf[8]; VkPipelineColorBlendStateCreateInfo cb; VkPipelineDynamicStateCreateInfo dn; VkPipelineRenderingCreateInfo ri;
    VkGraphicsPipelineCreateInfo gi; VkComputePipelineCreateInfo ci;
    VkPipelineFragmentShadingRateStateCreateInfoKHR rate;
} Build;
static struct {
    pthread_mutex_t mu;
    pthread_cond_t work;
    Build *head, **tail;
    int threads, queued, limit;
    Pipe *tab[4096];
} pipes = { .mu = PTHREAD_MUTEX_INITIALIZER, .work = PTHREAD_COND_INITIALIZER };
static Build *pipe_claim(Build *b) { // pipes.mu; render demand and normal dequeue use the same unlink
    *b->link = b->next;
    if (b->next) b->next->link = b->link;
    else pipes.tail = b->link;
    b->link = NULL;
    pipes.queued--;
    atomic_store(&b->pp->state, P_BUSY);
    return b;
}
static void pipe_build(Build *b) { // không giữ khóa nào
    Device *dev = b->dev; VKD; VkResult q = b->pso->compute ? v->vkCreateComputePipelines(v->h, v->cache, 1, &b->ci, NULL, &b->pp->h) : v->vkCreateGraphicsPipelines(v->h, v->cache, 1, &b->gi, NULL, &b->pp->h);
    if (b->ri.pNext == &b->rate) {
        static atomic_flag noted = ATOMIC_FLAG_INIT;
        if (q == VK_SUCCESS) {
            if (!atomic_flag_test_and_set(&noted)) fprintf(stderr, "vigil: D3D12 MRT VRS 2x2 active\n");
            opt_count(OPT_GPU_VRS, 1);
        } else if (q != VK_ERROR_DEVICE_LOST && q != VK_ERROR_OUT_OF_HOST_MEMORY && q != VK_ERROR_OUT_OF_DEVICE_MEMORY) {
            b->ri.pNext = NULL;
            q = v->vkCreateGraphicsPipelines(v->h, v->cache, 1, &b->gi, NULL, &b->pp->h);
        }
    }
    if (q) { warn("driver dựng pipeline trả %d", q); b->pp->h = VK_NULL_HANDLE; }
    mods_done(v, b->own, b->mod, b->nmod);
    LOCK(pipes.mu);
    b->pp->job = NULL;
    atomic_store_explicit(&b->pp->state, q ? P_BAD : P_READY, memory_order_release);
    if (b->pp->waiting) pthread_cond_broadcast(&b->pp->done);
    UNLOCK(pipes.mu);
    com_unhold(b->pso);
    free(b);
}
static void *pipe_main(void *p UNUSED) {
    sigset_t all; sigfillset(&all); pthread_sigmask(SIG_BLOCK, &all, NULL);
    if (nice(5) == -1) { }
    compile_role();
    for (;;) {
        LOCK(pipes.mu);
        while (!pipes.head) pthread_cond_wait(&pipes.work, &pipes.mu);
        Build *b = pipe_claim(pipes.head);
        UNLOCK(pipes.mu);
        pipe_build(b);
    }
    return NULL;
}
static VkPipeline pipe_get(Pipe *pp) {
    if (atomic_load_explicit(&pp->state, memory_order_acquire) == P_READY) return pp->h;
    const u64 start = now_ns();
    compile_add(VC_DEMAND, 1);
    LOCK(pipes.mu);
    if (atomic_load(&pp->state) == P_WAIT && pp->job) {
        Build *b = pipe_claim(pp->job);
        UNLOCK(pipes.mu);
        pipe_build(b);
        compile_add(VC_DEMAND_NS, now_ns() - start);
        return pp->h;
    }
    pp->waiting++;
    while (atomic_load(&pp->state) < P_READY) pthread_cond_wait(&pp->done, &pipes.mu);
    pp->waiting--;
    UNLOCK(pipes.mu);
    compile_add(VC_DEMAND_NS, now_ns() - start);
    return pp->h;
}
static void pipe_put(Device *dev, Pipe *pp) {
    if (!pp) return;
    LOCK(pipes.mu);
    bool last = atomic_fetch_sub(&pp->refs, 1) == 1;
    if (last) for (Pipe **q = &pipes.tab[pp->key.a & 4095]; *q; q = &(*q)->next)
        if (*q == pp) { *q = pp->next; break; }
    UNLOCK(pipes.mu);
    if (last) {
        pthread_cond_destroy(&pp->done);
        if (pp->h) junk_add(dev, J_PIPE, (u64)pp->h, NULL);
        free(pp);
    }
}
static void pipe_workers(void) { // pipes.mu; failed spawn falls back to caller or existing workers
    if (!pipes.limit) {
        pipes.limit = compile_workers((int)sysconf(_SC_NPROCESSORS_ONLN), true);
        pipes.tail = &pipes.head;
        opt_unit(OPT_GPU_ASYNC, "pipeline");
    }
    if (pipes.threads >= pipes.limit || pipes.queued < pipes.threads) return;
    pthread_t h;
    pthread_attr_t a;
    pthread_attr_init(&a);
    pthread_attr_setstacksize(&a, 4 << 20);
    pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED);
    if (!role_create(&h, &a, pipe_main, NULL)) compile_peak(VC_THREADS, ++pipes.threads);
    pthread_attr_destroy(&a);
}
static u32 pso_finish(Build *b, Key key, Pso **out) {
    Pso *p = b->pso;
    bool share = !b->own, later = opt_on(OPT_GPU_ASYNC);
    LOCK(pipes.mu);
    Pipe **bucket = &pipes.tab[key.a & 4095];
    Pipe *t = share ? *bucket : NULL;
    while (t && (t->owner != b->dev->d || !key_eq(t->key, key) || atomic_load(&t->state) == P_BAD))
        t = t->next;
    if (t) {
        atomic_fetch_add(&t->refs, 1);
        UNLOCK(pipes.mu);
        p->pp = t;
        opt_count(OPT_GPU_DEDUP, 1);
        mods_done(b->dev->d, b->own, b->mod, b->nmod);
        free(b);
        // A matching PSO is already being built. Like the async path the
        // first bind is its join point. Waiting here serializes same-order
        // loading threads, even when the original builder is synchronous.
        compile_add(VC_REUSED, 1);
        *out = p;
        return D3D_OK;
    }
    // Keep lookup and publication indivisible. Only allocate the small
    // placeholder here. No driver call or shader destruction under the lock.
    t = calloc(1, sizeof *t);
    if (!t || pthread_cond_init(&t->done, NULL)) {
        UNLOCK(pipes.mu);
        free(t);
        mods_done(b->dev->d, b->own, b->mod, b->nmod);
        free(b); com_put(p);
        return E_OUTOFMEMORY;
    }
    t->key = key; t->owner = b->dev->d;
    atomic_init(&t->refs, 1); atomic_init(&t->state, P_WAIT);
    b->pp = p->pp = t;
    atomic_fetch_add(&p->o.ref, 1ull << 32);
    if (share) { t->next = *bucket; *bucket = t; }
    if (later) pipe_workers();
    if (later && pipes.threads) {
        t->job = b;
        b->link = pipes.tail;
        *pipes.tail = b;
        pipes.tail = &b->next;
        pipes.queued++;
        compile_peak(VC_QUEUE_PEAK, pipes.queued);
        pthread_cond_signal(&pipes.work);
        UNLOCK(pipes.mu);
        opt_count(OPT_GPU_ASYNC, 1);
        *out = p;
        return D3D_OK;
    }
    atomic_store(&t->state, P_BUSY);
    UNLOCK(pipes.mu);
    pipe_build(b);
    if (atomic_load(&t->state) == P_BAD) { com_put(p); return E_INVALIDARG; }
    *out = p;
    return D3D_OK;
}

static bool mesh_ok(Device *dev) { extern bool dxil_mesh_ready(void) __attribute__((weak)); VKD; return dxil_mesh_ready && dxil_mesh_ready() && dev_ext(v, "VK_EXT_mesh_shader") && dev->mesh_draw && dev->mesh_indirect; } // cần cả driver lẫn bộ dịch AS, MS
static u32 pso_build12(Device *dev, const PsoDesc *in, Pso **out) {
    VKD; const GfxDesc *g = &in->g; bool mesh = in->ms.p && in->ms.n; if (mesh && !mesh_ok(dev)) return E_NOTIMPL;
    const Code *lead = mesh ? &in->ms : &g->vs; if (!lead->p || !lead->n || g->nrt > 8 || !g->samples || g->samples > 32) return E_INVALIDARG;
    const Code *all[7] = { &g->vs, &g->ps, &g->ds, &g->hs, &g->gs, &in->as, &in->ms }; for (int k = 0; k < 7; k++) { u32 e = code_check(all[k], false); if (e) return e; }
    { u32 e = gfx_rules(g, mesh); if (!e) e = cached_check(dev, &g->cached); if (e) return e; }
    Pso *p = com_new(sizeof *p, K_PSO, dev); if (!p) return E_OUTOFMEMORY; p->root = root_for(dev, g->root, lead); p->mesh = mesh; if (!p->root) { com_put(p); return E_INVALIDARG; }
    bool dual = false; for (int k = 0; k < 1; k++) { const RtBlend *b = &g->blend.rt[k]; if (b->on) dual = (b->src >= 16 && b->src <= 19) || (b->dst >= 16 && b->dst <= 19) || (b->srca >= 16 && b->srca <= 19) || (b->dsta >= 16 && b->dsta <= 19); }
    static const u8 st_v[5] = { SH_VS, SH_HS, SH_DS, SH_GS, SH_PS }, st_m[5] = { SH_AS, SH_MS, SH_DS, SH_GS, SH_PS }; const u8 *st = mesh ? st_m : st_v; static const VkShaderStageFlagBits vs_m[5] = { VK_SHADER_STAGE_TASK_BIT_EXT, VK_SHADER_STAGE_MESH_BIT_EXT, 0, 0, VK_SHADER_STAGE_FRAGMENT_BIT }, vs_v[5] = { VK_SHADER_STAGE_VERTEX_BIT, VK_SHADER_STAGE_TESSELLATION_CONTROL_BIT, VK_SHADER_STAGE_TESSELLATION_EVALUATION_BIT, VK_SHADER_STAGE_GEOMETRY_BIT, VK_SHADER_STAGE_FRAGMENT_BIT };
    const VkShaderStageFlagBits *vs = mesh ? vs_m : vs_v; static const Code none_c; const Code *code[5] = { mesh ? &in->as : &g->vs, mesh ? &in->ms : &g->hs, mesh ? &none_c : &g->ds, mesh ? &none_c : &g->gs, &g->ps }; static const Shader none; const Shader *sh[5] = { &none, &none, &none, &none, &none }; Mod *mod[5] = { 0 }; u32 n = 0; bool good = true; Build *B = calloc(1, sizeof *B); if (!B) { com_put(p); return E_OUTOFMEMORY; } B->dev = dev; B->pso = p; B->own = !opt_on(OPT_GPU_DEDUP); Key key = p->root->key;
    int last = g->gs.n && g->gs.p ? 3 : g->ds.n && g->ds.p ? 2 : 0;
    if (scene_enabled() && !mesh && !last) {
        p->projection = scene_code(g->vs.p,g->vs.n);
        p->reads = scene_code(g->ps.p,g->ps.n);
    }
    if (dev->stats && g->ps.p) {
        u32 bytes; const u8 *w = dxbc_chunk(g->ps.p, g->ps.n, "SHEX", &bytes);
        if (!w) w = dxbc_chunk(g->ps.p, g->ps.n, "SHDR", &bytes);
        if (w && !((uintptr_t)w & 3)) p->local_reg = tile_shader((const u32 *)w, bytes / 4);
    }
    u32 linear = !mesh && !last && !g->so.n && g->samples == 1
        ? dxbc_linear_mask(g->ps.p,g->ps.n) : 0;
    if (linear && !dxbc_linear_pair(g->vs.p,g->vs.n,g->ps.p,g->ps.n,linear)) linear = 0;
    int mesh_at = -1; for (int k = 0; k < 5 && good; k++) { if (!code[k]->p || !code[k]->n) continue; key.a += (u64)k + 1; mod[k] = shader_make(dev, code[k], p->root, k == last ? &g->so : NULL, k == 4 && dual, st[k], k == 4 && g->samples > 1 ? g->samples : 0, k == 4 && p->mesh && mesh_at >= 0 && dxil_prim_mask ? dxil_prim_mask(code[k]->p, code[k]->n, &mod[mesh_at]->s) : 0, linear, &key); if (mod[k] && st[k] == SH_MS) mesh_at = k; if (!mod[k]) { good = false; break; } if (opt_on(OPT_GPU_VET) && (!p->vet_shader || k == 4)) p->vet_shader = mod[k]->key.a; B->mod[B->nmod++] = mod[k]; sh[k] = &mod[k]->s; p->uav |= mod[k]->uav; B->si[n++] = VKS(VkPipelineShaderStageCreateInfo, PIPELINE_SHADER_STAGE_CREATE_INFO), .stage = vs[k], .module = mod[k]->m, .pName = "main" }; }

    if (good && !mesh && (layout_rules(g, p->root, sh[0]) || !stage_links(sh[last], sh[4], &g->ps))) good = false;
    // Đầu vào đỉnh: khớp tên và số ngữ nghĩa với chữ ký của VS
    VkVertexInputAttributeDescription *at = B->at; VkVertexInputBindingDescription *bd = B->bd; VkVertexInputBindingDivisorDescriptionEXT *dv = B->dv; u32 na = 0, nb = 0, ndv = 0, next[32] = { 0 };
    for (u32 i = 0; good && !mesh && g->il.e && i < g->il.n && i < 32; i++) {
        const InputElem *e = &g->il.e[i]; const DxFmt *f = dx_format(e->fmt); if (!e->name || !f || e->slot >= 32) { good = false; break; }
        u32 off = e->off == ~0u ? (u32)align_up(next[e->slot], MIN(4, f->bytes)) : e->off; next[e->slot] = off + f->bytes;
                const ShElem *hit = NULL; for (int k = 0; k < sh[0]->in_n; k++) if (!strcasecmp(sh[0]->in[k].name, e->name) && sh[0]->in[k].index == e->index) hit = &sh[0]->in[k];
        u32 b = 0; while (b < nb && bd[b].binding != e->slot) b++;
        if (b == nb) { bd[nb++] = (VkVertexInputBindingDescription){ e->slot, 0, e->cls ? VK_VERTEX_INPUT_RATE_INSTANCE : VK_VERTEX_INPUT_RATE_VERTEX }; if (e->cls && e->step != 1 && v->vertex_divisor) dv[ndv++] = (VkVertexInputBindingDivisorDescriptionEXT){ e->slot, e->step }; }
        if (hit) { bool twice = false; for (u32 k = 0; k < na; k++) twice |= at[k].location == hit->reg; if (!twice) at[na++] = (VkVertexInputAttributeDescription){ hit->reg, e->slot, f->vk, off }; }
    }
    B->di = VKS(VkPipelineVertexInputDivisorStateCreateInfoEXT, PIPELINE_VERTEX_INPUT_DIVISOR_STATE_CREATE_INFO_EXT), .vertexBindingDivisorCount = ndv, .pVertexBindingDivisors = dv };
    B->vi = VKS(VkPipelineVertexInputStateCreateInfo, PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO), .pNext = ndv ? &B->di : NULL, .vertexBindingDescriptionCount = nb, .pVertexBindingDescriptions = bd, .vertexAttributeDescriptionCount = na, .pVertexAttributeDescriptions = at };
    static const VkPrimitiveTopology topo[5] = { VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST, VK_PRIMITIVE_TOPOLOGY_POINT_LIST, VK_PRIMITIVE_TOPOLOGY_LINE_LIST, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST, VK_PRIMITIVE_TOPOLOGY_PATCH_LIST };
    bool tess = mod[1] && mod[2]; p->topo_type = tess ? 4 : g->topo <= 4 ? g->topo : 3; p->patch = tess ? MAX(sh[1]->cp_in, 1u) : 0; p->cut = g->cut != 0; p->so = g->so.n && v->xfb; p->discard = p->so && g->so.raster == ~0u; for (u32 k = 0; k < 4 && k < g->so.ns && g->so.stride; k++) p->so_stride[k] = g->so.stride[k];
    B->ia = VKS(VkPipelineInputAssemblyStateCreateInfo, PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO), .topology = topo[p->topo_type] };
    B->ts = VKS(VkPipelineTessellationStateCreateInfo, PIPELINE_TESSELLATION_STATE_CREATE_INFO), .patchControlPoints = MAX(p->patch, 1u) };
    B->origin = VKS(VkPipelineTessellationDomainOriginStateCreateInfo, PIPELINE_TESSELLATION_DOMAIN_ORIGIN_STATE_CREATE_INFO), .domainOrigin = VK_TESSELLATION_DOMAIN_ORIGIN_UPPER_LEFT }; B->ts.pNext = &B->origin;
    B->vp = VKS(VkPipelineViewportStateCreateInfo, PIPELINE_VIEWPORT_STATE_CREATE_INFO) };
    const RasterDesc *r = &g->rs;
    B->dc = VKS(VkPipelineRasterizationDepthClipStateCreateInfoEXT, PIPELINE_RASTERIZATION_DEPTH_CLIP_STATE_CREATE_INFO_EXT), .depthClipEnable = r->clip != 0 };
    B->rs = VKS(VkPipelineRasterizationStateCreateInfo, PIPELINE_RASTERIZATION_STATE_CREATE_INFO), .pNext = v->depth_clip ? &B->dc : NULL, .depthClampEnable = v->f.depthClamp && (v->depth_clip || !r->clip), .rasterizerDiscardEnable = p->discard, .polygonMode = r->fill == 2 && v->f.fillModeNonSolid ? VK_POLYGON_MODE_LINE : VK_POLYGON_MODE_FILL,
        .cullMode = r->cull == 2 ? VK_CULL_MODE_FRONT_BIT : r->cull == 3 ? VK_CULL_MODE_BACK_BIT : VK_CULL_MODE_NONE, .frontFace = r->ccw ? VK_FRONT_FACE_COUNTER_CLOCKWISE : VK_FRONT_FACE_CLOCKWISE, .depthBiasEnable = r->bias || r->slope != 0, .depthBiasConstantFactor = (float)r->bias, .depthBiasClamp = v->f.depthBiasClamp ? r->clamp : 0, .depthBiasSlopeFactor = r->slope, .lineWidth = 1 };
    B->mask[0] = g->mask; B->ms = VKS(VkPipelineMultisampleStateCreateInfo, PIPELINE_MULTISAMPLE_STATE_CREATE_INFO), .rasterizationSamples = (VkSampleCountFlagBits)g->samples, .pSampleMask = B->mask, .alphaToCoverageEnable = g->blend.a2c != 0, .sampleShadingEnable = sh[4]->sample_rate && v->f.sampleRateShading, .minSampleShading = 1 };
    const DxFmt *zf = g->dsv ? dx_format(g->dsv) : NULL; VkFormat zv = zf ? (zf->depth ? zf->depth : zf->vk) : VK_FORMAT_UNDEFINED; VkImageAspectFlags za = zv ? fmt_aspect(zv) : 0; if (za & VK_IMAGE_ASPECT_COLOR_BIT) { zv = VK_FORMAT_UNDEFINED; za = 0; }
    const u32 *z = g->dsd.v; u8 rm = (u8)z[4], wm = (u8)(z[4] >> 8); p->bounds = in->bounds && v->f.depthBounds && zv;
    B->ds = VKS(VkPipelineDepthStencilStateCreateInfo, PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO), .depthTestEnable = z[0] && zv, .depthWriteEnable = z[0] && z[1] && zv, .depthCompareOp = cmp_of(z[2]), .stencilTestEnable = z[3] && (za & VK_IMAGE_ASPECT_STENCIL_BIT), .depthBoundsTestEnable = p->bounds, .front = stencil_of(&g->dsd.f, rm, wm), .back = stencil_of(&g->dsd.b, rm, wm), .maxDepthBounds = 1 };
    VkPipelineColorBlendAttachmentState *ba = B->ba; VkFormat *cf = B->cf;
    for (u32 k = 0; k < g->nrt; k++) {
        const RtBlend *b = &g->blend.rt[g->blend.indep ? k : 0]; const DxFmt *f = g->rtv[k] ? dx_format(g->rtv[k]) : NULL; cf[k] = f ? f->vk : VK_FORMAT_UNDEFINED; p->rt[k] = cf[k]; bool in_ps = false; for (int e = 0; e < sh[4]->out_n; e++) in_ps |= sh[4]->out[e].sysval == 64 && (sh[4]->out[e].index == k || sh[4]->out[e].reg == k); if (!sh[4]->out_n) in_ps = true;
        ba[k] = (VkPipelineColorBlendAttachmentState){ .blendEnable = b->on && f && f->kind == 0, .srcColorBlendFactor = v_blend[b->src & 31], .dstColorBlendFactor = v_blend[b->dst & 31], .colorBlendOp = (VkBlendOp)((b->op - 1) & 7), .srcAlphaBlendFactor = alpha_factor(v_blend[b->srca & 31]), .dstAlphaBlendFactor = alpha_factor(v_blend[b->dsta & 31]), .alphaBlendOp = (VkBlendOp)((b->opa - 1) & 7), .colorWriteMask = in_ps && f ? b->mask & 15u : 0 };
        if (!b->on) { ba[k].colorBlendOp = ba[k].alphaBlendOp = VK_BLEND_OP_ADD; } if (ba[k].colorBlendOp > 4 || ba[k].alphaBlendOp > 4) good = false;
    }
    p->writes_depth = B->ds.depthTestEnable && B->ds.depthWriteEnable;
    p->opaque = g->nrt && !g->blend.rt[0].logic;
    for (u32 j = 0; j < g->nrt; j++) if (ba[j].blendEnable || ba[j].colorWriteMask != 15) p->opaque = false;
    p->alpha = g->nrt && ba[0].blendEnable;
    p->solid = B->rs.polygonMode == VK_POLYGON_MODE_FILL;
    p->nrt = g->nrt; p->depth = zv != 0; p->ds = zv;
    B->cb = VKS(VkPipelineColorBlendStateCreateInfo, PIPELINE_COLOR_BLEND_STATE_CREATE_INFO), .logicOpEnable = g->blend.rt[0].logic && v->f.logicOp, .logicOp = (VkLogicOp)v_logic[g->blend.rt[0].lop & 15], .attachmentCount = g->nrt, .pAttachments = ba };
    static const VkDynamicState dy[] = { VK_DYNAMIC_STATE_VIEWPORT_WITH_COUNT, VK_DYNAMIC_STATE_SCISSOR_WITH_COUNT, VK_DYNAMIC_STATE_BLEND_CONSTANTS, VK_DYNAMIC_STATE_STENCIL_REFERENCE, VK_DYNAMIC_STATE_DEPTH_BOUNDS, VK_DYNAMIC_STATE_PRIMITIVE_TOPOLOGY, VK_DYNAMIC_STATE_PRIMITIVE_RESTART_ENABLE, VK_DYNAMIC_STATE_VERTEX_INPUT_BINDING_STRIDE }; // mesh shader không có ba cái cuối
    B->dn = VKS(VkPipelineDynamicStateCreateInfo, PIPELINE_DYNAMIC_STATE_CREATE_INFO), .dynamicStateCount = mesh ? 5 : COUNT(dy), .pDynamicStates = dy };
    B->ri = VKS(VkPipelineRenderingCreateInfo, PIPELINE_RENDERING_CREATE_INFO), .colorAttachmentCount = g->nrt, .pColorAttachmentFormats = cf, .depthAttachmentFormat = za & VK_IMAGE_ASPECT_DEPTH_BIT ? zv : VK_FORMAT_UNDEFINED, .stencilAttachmentFormat = za & VK_IMAGE_ASPECT_STENCIL_BIT ? zv : VK_FORMAT_UNDEFINED };
    for (u32 j=0;j<(u32)n;j++) p->stages|=B->si[j].stage;
    B->gi = VKS(VkGraphicsPipelineCreateInfo, GRAPHICS_PIPELINE_CREATE_INFO), .pNext = &B->ri, .stageCount = n, .pStages = B->si, .pVertexInputState = mesh ? NULL : &B->vi, .pInputAssemblyState = mesh ? NULL : &B->ia, .pTessellationState = tess ? &B->ts : NULL, .pViewportState = &B->vp, .pRasterizationState = &B->rs, .pMultisampleState = &B->ms, .pDepthStencilState = &B->ds, .pColorBlendState = &B->cb, .pDynamicState = &B->dn, .layout = p->root->layout };
    if (!good) { mods_done(v, B->own, B->mod, B->nmod); free(B); com_put(p); return E_INVALIDARG; }
    // Khóa của pipeline: mọi trạng thái đã đổi sang Vulkan (không có con trỏ), cộng băm của shader và root signature
    key = hash_of(at, na * sizeof *at, hash_of(bd, nb * sizeof *bd, hash_of(dv, ndv * sizeof *dv, key))); key = hash_of(ba, g->nrt * sizeof *ba, hash_of(cf, sizeof B->cf, key)); key = hash_of(&B->ds.flags, sizeof B->ds - offsetof(VkPipelineDepthStencilStateCreateInfo, flags), key);
    key = hash_of(&B->rs.flags, sizeof B->rs - offsetof(VkPipelineRasterizationStateCreateInfo, flags), key); u32 rest[12] = { p->topo_type, p->patch, B->ms.rasterizationSamples, B->ms.alphaToCoverageEnable, B->ms.sampleShadingEnable, B->mask[0], zv, B->cb.logicOpEnable, B->cb.logicOp, B->dc.depthClipEnable, g->nrt, n }; key = hash_of(rest, sizeof rest, key);
    // Không tác động HUD, hình trong suốt, depth-only, MSAA, UAV hay mesh.
    // Build sở hữu cả chuỗi pNext vì driver có thể chỉ nhận nó ở luồng khác.
    if (opt_on(OPT_GPU_VRS) && mod[4] && mod[4]->coarse_color &&
        !p->mesh && !p->so && !p->uav && !p->discard && p->solid && p->opaque &&
        p->writes_depth && p->topo_type == 3 && g->nrt >= 2 && g->samples == 1 &&
        !B->ms.alphaToCoverageEnable && !B->ms.sampleShadingEnable && (B->mask[0] & 1) &&
        dev_ext(v, VK_KHR_FRAGMENT_SHADING_RATE_EXTENSION_NAME)) {
        B->rate = VKS(VkPipelineFragmentShadingRateStateCreateInfoKHR, PIPELINE_FRAGMENT_SHADING_RATE_STATE_CREATE_INFO_KHR),
            .fragmentSize = {2, 2}, .combinerOps = {VK_FRAGMENT_SHADING_RATE_COMBINER_OP_KEEP_KHR,
                                                  VK_FRAGMENT_SHADING_RATE_COMBINER_OP_KEEP_KHR} };
        B->ri.pNext = &B->rate;
        key = hash_of(&B->rate.fragmentSize, sizeof B->rate.fragmentSize, key);
    }
    return pso_finish(B, key, out);
}
static u32 pso_graphics(Device *dev, const PsoDesc *in, Pso **out) {
    u32 hr = pso_build12(dev,in,out);
    if (hr || (*out)->reads != (SC_DIMENSIONS|SC_LOAD) || (*out)->projection != SC_FLAT) return hr;
    Pso *p = *out;
    PsoDesc alt = *in;
    u8 *copy = malloc(in->g.ps.n);
    if (!copy) return hr;
    memcpy(copy,in->g.ps.p,in->g.ps.n);
    alt.g.ps.p = copy;
    u32 bytes = 0;
    const u8 *chunk = dxbc_chunk(copy,in->g.ps.n,"SHEX",&bytes);
    p->scene_ratio = image_level[IMAGE_TILE];
    if (chunk && !((uintptr_t)chunk & 3) && !(bytes & 3) &&
        scene_patch_post((u32 *)chunk,bytes/4,image_level[IMAGE_OPTICS],p->scene_ratio,&p->logical,&p->sources)) {
        Pso *variant = NULL;
        if (!pso_build12(dev,&alt,&variant)) p->small = variant;
    }
    free(copy);
    return hr;
}
static u32 pso_compute(Device *dev, void *root, const Code *cs, Pso **out) {
    if (!cs->p || !cs->n) return E_INVALIDARG;
    { u32 e = code_check(cs, false); if (e) return e; }
    Pso *p = com_new(sizeof *p, K_PSO, dev); if (!p) return E_OUTOFMEMORY;
    p->compute = true; p->root = root_for(dev, root, cs); if (!p->root) { com_put(p); return E_INVALIDARG; }
    Build *b = calloc(1, sizeof *b); if (!b) { com_put(p); return E_OUTOFMEMORY; } b->dev = dev; b->pso = p; b->own = !opt_on(OPT_GPU_DEDUP); Key key = p->root->key; key.b ^= 0xC5; Mod *m = shader_make(dev, cs, p->root, NULL, false, SH_CS, 0, 0, 0, &key); if (!m) { free(b); com_put(p); return E_INVALIDARG; }
    if (scene_enabled()) {
        u32 bytes = 0;
        const u8 *chunk = dxbc_chunk(cs->p,cs->n,"SHEX",&bytes);
        if (chunk && !((uintptr_t)chunk & 3) && !(bytes & 3) &&
            scene_compute((const u32 *)chunk,bytes/4,&p->tx,&p->ty)) p->sources = 1;
    }
    p->threads = m->s.local[0] * m->s.local[1] * m->s.local[2];
    b->mod[b->nmod++] = m; b->ci = VKS(VkComputePipelineCreateInfo, COMPUTE_PIPELINE_CREATE_INFO), .stage = VKS(VkPipelineShaderStageCreateInfo, PIPELINE_SHADER_STAGE_CREATE_INFO), .stage = VK_SHADER_STAGE_COMPUTE_BIT, .module = m->m, .pName = "main" }, .layout = p->root->layout }; return pso_finish(b, key, out);
}
static u32 pso_give(u32 e, Pso *p, const Guid *iid, void **out) { if (e) { if (out) *out = NULL; return e; } if (!out) { com_put(p); return 1; } return com_give(p, iid, out); } // out NULL: chỉ kiểm, S_FALSE
F(dev_CreateGraphicsPipelineState) { const GfxDesc *g = P(GfxDesc, 1); if (!g) return E_INVALIDARG; PsoDesc d; memset(&d, 0, sizeof d); d.g = *g; Pso *p = NULL; u32 e = pso_graphics(P(Device, 0), &d, &p); return pso_give(e, p, P(Guid, 2), P(void *, 3)); }
F(dev_CreateComputePipelineState) { const CompDesc *g = P(CompDesc, 1); if (!g) return E_INVALIDARG; Pso *p = NULL; u32 e = NODE_BAD(g->node) || g->flags & ~0xfu ? E_INVALIDARG : cached_check(P(Device, 0), &g->cached); if (!e) e = pso_compute(P(Device, 0), g->root, &g->cs, &p); return pso_give(e, p, P(Guid, 2), P(void *, 3)); }
static u32 pso_stream(Device *dev, const u8 *b, u64 n, Pso **out) { // D3D12_PIPELINE_STATE_STREAM_DESC: từng mảnh, mỗi mảnh bắt đầu ở bội của 8
    static const struct { u16 size, align; } part[29] = { [0] = { 8, 8 }, [1 ... 6] = { 16, 8 }, [7] = { 32, 8 }, [8] = { 328, 4 }, [9] = { 4, 4 }, [10] = { 44, 4 }, [11] = { 52, 4 }, [12] = { 16, 8 }, [13] = { 4, 4 }, [14] = { 4, 4 }, [15] = { 36, 4 }, [16] = { 4, 4 }, [17] = { 8, 4 }, [18] = { 4, 4 }, [19] = { 16, 8 }, [20] = { 4, 4 }, [21] = { 56, 4 }, [22] = { 24, 8 }, [24] = { 16, 8 }, [25] = { 16, 8 }, [26] = { 60, 4 }, [27] = { 44, 4 }, [28] = { 44, 4 } };
    PsoDesc d; memset(&d, 0, sizeof d); GfxDesc *g = &d.g; if (!b) return E_INVALIDARG;
    g->mask = ~0u; g->samples = 1; g->topo = 3; g->rs = (RasterDesc){ .fill = 3, .cull = 3, .clip = 1 }; for (int k = 0; k < 8; k++) g->blend.rt[k] = (RtBlend){ 0, 0, 2, 1, 1, 2, 1, 1, 4, 15 };
    static const StencilSide keep = { 1, 1, 1, 8 }; g->dsd.v[0] = 1; g->dsd.v[1] = 1; g->dsd.v[2] = 2; g->dsd.v[4] = 0xffff; g->dsd.f = g->dsd.b = keep;
    for (u64 at = 0, seen = 0; at + 4 <= n;) {
        u32 t; memcpy(&t, b + at, 4); if (t >= COUNT(part) || !part[t].size) return E_INVALIDARG; u64 q = align_up(at + 4, part[t].align); if (q >= n || seen >> t & 1) return E_INVALIDARG; seen |= 1ull << t; /* mảnh cuối thiếu đuôi: Windows không xét cỡ, vẫn đọc trọn mảnh */ const u8 *p = b + q; at = align_up(q + part[t].size, 8);
        switch (t) {
        case 0: memcpy(&g->root, p, 8); break; case 1: memcpy(&g->vs, p, 16); break; case 2: memcpy(&g->ps, p, 16); break; case 3: memcpy(&g->ds, p, 16); break; case 4: memcpy(&g->hs, p, 16); break; case 5: memcpy(&g->gs, p, 16); break;
        case 6: memcpy(&d.cs, p, 16); d.compute = true; break; case 7: memcpy(&g->so, p, 32); break; case 8: memcpy(&g->blend, p, 328); break; case 9: memcpy(&g->mask, p, 4); break; case 10: case 27: case 28: { memcpy(&g->rs, p, 44); if (t != 10) { float f; memcpy(&f, p + 12, 4); g->rs.bias = (i32)f; } break; }
        case 11: memcpy(&g->dsd, p, 52); break; case 21: memcpy(&g->dsd, p, 52); memcpy(&d.bounds, p + 52, 4); break;
        case 26: { const u32 *u = (const u32 *)p; memcpy(g->dsd.v, u, 16); memcpy(&g->dsd.f, u + 4, 16); g->dsd.v[4] = p[32] | (u32)p[33] << 8; memcpy(&g->dsd.b, p + 36, 16); memcpy(&d.bounds, p + 56, 4); break; } // DESC2: mỗi mặt có mặt nạ riêng, lấy mặt nạ của mặt trước
        case 12: memcpy(&g->il, p, 16); break; case 13: memcpy(&g->cut, p, 4); break; case 14: memcpy(&g->topo, p, 4); break; case 15: memcpy(g->rtv, p, 32); memcpy(&g->nrt, p + 32, 4); break; case 16: memcpy(&g->dsv, p, 4); break; case 17: memcpy(&g->samples, p, 8); break;
        case 24: memcpy(&d.as, p, 16); break; case 25: memcpy(&d.ms, p, 16); break;
        }
    }
    return d.compute ? pso_compute(dev, g->root, &d.cs, out) : pso_graphics(dev, &d, out);
}
F(dev_CreatePipelineState) { const struct { u64 n; const u8 *p; } *s = P(void, 1); if (!s) return E_INVALIDARG; Pso *p = NULL; u32 e = pso_stream(P(Device, 0), s->p, s->n, &p); return pso_give(e, p, P(Guid, 2), P(void *, 3)); }
#define D3D12_ERROR_ADAPTER_NOT_FOUND 0x887E0001u
#define D3D12_ERROR_DRIVER_VERSION_MISMATCH 0x887E0002u
typedef struct { char tag[16]; u8 uuid[16]; u32 vendor, device, driver, n; Key sum; u64 cache; } LibHead; // theo sau: n mục {khóa, số byte tên, tên}, rồi tới VkPipelineCache
static void lib_head(Device *dev, LibHead *h, const char *tag) { VKD; memset(h, 0, sizeof *h); memcpy(h->tag, tag, strlen(tag)); memcpy(h->uuid, v->props.pipelineCacheUUID, 16); h->vendor = v->props.vendorID; h->device = v->props.deviceID; h->driver = v->props.driverVersion; }
static u32 cached_check(Device *dev, const Code *c) { // CachedPSO: của máy khác hay driver khác thì báo để game tạo lại từ đầu
    if (!c->p && !c->n) return 0;
    LibHead h, own; if (!c->p || c->n < sizeof h) return E_INVALIDARG;
    memcpy(&h, c->p, sizeof h); lib_head(dev, &own, "VigilD3D12PSO2"); if (memcmp(h.tag, own.tag, 16)) return E_INVALIDARG;
    if (h.vendor != own.vendor || h.device != own.device) return D3D12_ERROR_ADAPTER_NOT_FOUND;
    return h.driver != own.driver || memcmp(h.uuid, own.uuid, 16) ? D3D12_ERROR_DRIVER_VERSION_MISMATCH : 0;
}
F(pso_GetCachedBlob) { Pso *p = P(Pso, 0); if (!P(void *, 1)) return E_POINTER; struct { LibHead h; Key k; } b; lib_head(p->o.dev, &b.h, "VigilD3D12PSO2"); b.k = p->pp->key; return (*P(void *, 1) = blob_new(&b, sizeof b)) ? D3D_OK : E_OUTOFMEMORY; } // mã máy nằm trong cache pipeline chung; blob mang khóa của PSO

// Thư viện pipeline. Lưu ra: tên, khóa của từng PSO, và cả VkPipelineCache để lần sau driver khỏi dịch lại
static LibItem *lib_find(Lib *l, const u16 *name) { u32 len = (u32)wlen(name) * 2 + 2; for (LibItem *i = l->items; i; i = i->next) if (i->len == len && !memcmp(i->name, name, len)) return i; return NULL; }
static bool lib_add(Lib *l, const void *name, u32 len, Key key, Pso *p) { LibItem *i = malloc(sizeof *i + len); if (!i) return false; memcpy(i->name, name, len); i->len = len; i->key = key; i->pso = p; if (p) atomic_fetch_add(&p->o.ref, 1ull << 32); i->next = l->items; l->items = i; return true; }
static u32 lib_read(Lib *l, const u8 *b, size_t n) {
    Device *dev = l->o.dev; VKD; LibHead h, own; if (n < sizeof h) return E_INVALIDARG; memcpy(&h, b, sizeof h); lib_head(dev, &own, "VigilD3D12Lib2"); if (memcmp(h.tag, own.tag, 16)) return E_INVALIDARG; if (h.vendor != own.vendor || h.device != own.device) return D3D12_ERROR_ADAPTER_NOT_FOUND; if (h.driver != own.driver || memcmp(h.uuid, own.uuid, 16)) return D3D12_ERROR_DRIVER_VERSION_MISMATCH;
    if (h.cache > n - sizeof h || !key_eq(h.sum, hash_of(b + sizeof h, n - sizeof h, (Key){ 3, 4 }))) return E_INVALIDARG;
    size_t at = sizeof h, end = n - h.cache; for (u32 i = 0; i < h.n; i++) { Key k; u32 len; if (end - at < sizeof k + 4) return E_INVALIDARG; memcpy(&k, b + at, sizeof k); memcpy(&len, b + at + sizeof k, 4); at += sizeof k + 4; if (len < 2 || len & 1 || len > end - at || b[at + len - 1] || b[at + len - 2]) return E_INVALIDARG; if (!lib_add(l, b + at, len, k, NULL)) return E_OUTOFMEMORY; at += len; }
    PFN_vkMergePipelineCaches merge = (PFN_vkMergePipelineCaches)v->vkGetDeviceProcAddr(v->h, "vkMergePipelineCaches"); VkPipelineCacheCreateInfo ci = VKS(VkPipelineCacheCreateInfo, PIPELINE_CACHE_CREATE_INFO), .initialDataSize = h.cache, .pInitialData = b + end }; VkPipelineCache pc;
    if (h.cache && merge && v->cache && !v->vkCreatePipelineCache(v->h, &ci, NULL, &pc)) { merge(v->h, v->cache, 1, &pc); v->vkDestroyPipelineCache(v->h, pc, NULL); }
    return D3D_OK;
}
F(dev_CreatePipelineLibrary) {
    void **out = P(void *, 4); if (out) *out = NULL; Lib *l = com_new(sizeof *l, K_LIB, P(Device, 0)); if (!l) return E_OUTOFMEMORY; u32 e = P(void, 1) && arg(c, 2) ? lib_read(l, P(u8, 1), arg(c, 2)) : 0; if (e) { com_put(l); return e; } if (!out) { com_put(l); return 1; } return com_give(l, P(Guid, 3), out);
}
F(lib_Store) {
    Lib *l = P(Lib, 0); u16 *n = P(u16, 1); Pso *p = as(P(void, 2), K_PSO); if (!n || !p) return E_INVALIDARG; LOCK(priv_mu); u32 e = lib_find(l, n) ? E_INVALIDARG : lib_add(l, n, (u32)wlen(n) * 2 + 2, p->pp->key, p) ? 0 : E_OUTOFMEMORY; UNLOCK(priv_mu); return e;
}
static u32 lib_load(Cpu *c, int kind) { // tên có trong thư viện mà mô tả lại khác thì từ chối, đúng như Windows
    Lib *l = P(Lib, 0); void **out = P(void *, 4); if (out) *out = NULL; if (!P(u16, 1) || !P(void, 2)) return E_INVALIDARG;
    LOCK(priv_mu); LibItem *i = lib_find(l, P(u16, 1)); Pso *had = i ? i->pso : NULL; Key key = i ? i->key : (Key){ 0 }; if (had) atomic_fetch_add(&had->o.ref, 1ull << 32); UNLOCK(priv_mu); if (!i) return E_INVALIDARG;
    Pso *p = NULL; u32 e; if (kind == 0) { PsoDesc d; memset(&d, 0, sizeof d); d.g = *P(GfxDesc, 2); e = pso_graphics(l->o.dev, &d, &p); } else if (kind == 1) { const CompDesc *g = P(CompDesc, 2); e = pso_compute(l->o.dev, g->root, &g->cs, &p); } else { const struct { u64 n; const u8 *p; } *s = P(void, 2); e = pso_stream(l->o.dev, s->p, s->n, &p); }
    if (!e && !key_eq(p->pp->key, key)) { com_put(p); e = E_INVALIDARG; } if (had) { if (!e) { com_put(p); com_ref(had); p = had; } com_unhold(had); } return e ? e : pso_give(0, p, P(Guid, 3), out);
}
F(lib_LoadG) { return lib_load(c, 0); }
F(lib_LoadC) { return lib_load(c, 1); }
F(lib_LoadS) { return lib_load(c, 2); }
static void lib_snap(Lib *l) { // priv_mu đang giữ. Chụp một bản để cỡ báo ra và nội dung ghi ra khớp nhau
    Device *dev = l->o.dev; VKD; Out o = { 0 }; LibHead h; lib_head(dev, &h, "VigilD3D12Lib2"); for (size_t k = 0; k < sizeof h; k += 4) put32(&o, 0);
    for (LibItem *i = l->items; i; i = i->next) { u32 w[4]; memcpy(w, &i->key, 16); for (int k = 0; k < 4; k++) put32(&o, w[k]); put32(&o, i->len); h.n++; size_t at = o.n; for (u32 k = 0; k < i->len; k += 4) put32(&o, 0); if (o.n - at >= i->len) { memcpy(o.b + at, i->name, i->len); o.n = at + i->len; } }
    size_t n = 0, end = o.n; if (v->cache && !v->vkGetPipelineCacheData(v->h, v->cache, &n, NULL) && n) { u8 *b = realloc(o.b, o.n + n); if (b) { o.b = b; VkResult r = v->vkGetPipelineCacheData(v->h, v->cache, &n, b + o.n); if (r == VK_SUCCESS) { h.cache = n; o.n += n; } } }
    if (!o.b || end < sizeof h) { free(o.b); return; } h.sum = hash_of(o.b + sizeof h, o.n - sizeof h, (Key){ 3, 4 }); memcpy(o.b, &h, sizeof h); free(l->save); l->save = o.b; l->save_n = o.n;
}
F(lib_Size) { Lib *l = P(Lib, 0); LOCK(priv_mu); lib_snap(l); u64 n = l->save_n; UNLOCK(priv_mu); return n; }
F(lib_Serialize) { Lib *l = P(Lib, 0); LOCK(priv_mu); if (!l->save) lib_snap(l); u32 e = !P(void, 1) || !l->save || arg(c, 2) < l->save_n ? E_INVALIDARG : 0; if (!e) memcpy(P(void, 1), l->save, l->save_n); UNLOCK(priv_mu); return e; }

// ======== danh sách lệnh ========
typedef struct { u64 buf, off; u32 size, stride; bool set; } Vb;
typedef struct Rec { struct Rec *next; int op; u64 a[8]; u32 n; u8 data[]; } Rec; // một lệnh của bundle
typedef struct { Desc d; VkClearValue v; VkImageAspectFlags aspect; } Pend;       // clear còn hoãn, để gộp vào loadOp
typedef struct {
    Desc rt, ds, extra[SCENE_EXTRA];
    Pso *pso;
    Root *root;
    DHeap *heap[2];
    VkViewport vp;
    VkRect2D sc;
    u32 push[64], args[5], topo, sref;
    Vb vb[32], ib;
    VkIndexType ib_type;
    bool indexed;
    float blend[4], zmin, zmax;
} SceneState;
typedef struct {
    SceneLog log;
    SceneCounts counts;
    SceneState *state;
    int cap, clears;
    struct { Pend p; int before; u32 n; Rect rect[8]; } clear[32];
    Res *readback, *copy_src, *copy_dst;
    int copy_before;
    SceneRect from, to;
    VkBufferImageCopy2 region;
    VkBuffer destination;
    int after;
    VkCommandBuffer variant;
    int mode, post;
    u32 width, height, depth_w, depth_h;
    u64 expected[1+SCENE_EXTRA], expected_uav;
    const Desc *uav;
    const char *fallback;
    const Desc *slots[SCENE_LIMIT][SCENE_INPUTS];
} SceneList;

typedef struct List {
    Com o; SceneList *scene; u32 type, err; bool open, bad, bundle; Alloc *al; Hold *mine; int nmine, cmine; VkCommandBuffer cb; Rec *rec, **rec_tail; struct Hole *hole, **hole_tail; int asking; // hole: những chỗ command buffer bị cắt ra. asking: số query đang mở
    ActiveQuery active[16]; VkConditionalRenderingBeginInfoEXT predicate;
    struct QHeap *ask; u32 ask_at; bool ask_exact; struct { struct QHeap *q; u32 at, n; bool front; } seen[1024]; int nseen; bool ask_off; VkCommandBuffer front; struct { struct QHeap *q; u32 at, n; Res *r; u64 off; } late[256]; int nlate; // gpu.hoi: việc rơi vào giữa pass, làm khi pass tự hết: mốc giờ (n = 0), chép kết quả về CPU, và dấu 4 byte (q rỗng, at là giá trị). ask là query đang giữ lại chờ EndQuery, lệnh của nó nằm ở rec. seen: ô query danh sách này đã đụng tới. front: chạy trước cb, đặt lại các ô có front
    bool defer_draw;
    bool joinable; VkRenderingFlags join_flags;
    VkCommandBuffer suspend_cb, resume_cb, middle_cb;
    bool area, narrow; DrawArea planned;
    struct { VkRect2D sc[16]; u32 n; } clips[8];
    bool stats, tile; TileStats tally;
    u32 previous[8], source[8], prev_w, prev_h; u64 stored[10]; u32 saved_id[10]; bool counted;
    u64 vet_draw;
    struct { int op; u64 a[8]; } draws[8]; u32 ndraw;
    Desc next_rt[8], next_ds; u32 next_n; bool change;
    Res *discard, *kill; u64 kill_view; u32 kill_aspect;
    Pso *pso; bool pso_dirty[2]; Pso *bound[2]; Root *root[2]; u32 push[2][64]; u32 over_at[2]; bool over_dirty[2]; int push_owner; bool push_dirty[2], set_dirty[2]; u32 set_ok[2]; DHeap *heap[2];
    VkViewport vp[16]; VkRect2D sc[16]; u32 nvp, nsc; float blend[4], zmin, zmax; u32 sref, sback, topo; bool dyn_dirty;
    Vb vb[32]; u32 vb_lo, vb_hi; Vb ib; VkIndexType ib_type; bool ib_dirty;
    Desc rt[8], ds; u32 nrt; bool in_pass, pass_ds, att_dirty; u32 pass_nrt; Pend pend[9]; int npend;
    struct { u64 buf, off, size, cbuf, coff; } so[4]; u32 nso; bool xfb_on, cond; Res *xd[16]; int nxd;
    VkPipelineStageFlags2 bss, bds, rss; VkAccessFlags2 bsa, bda; // rào còn hoãn; rss: tầng đọc của các rào đọc-sang-đọc đã bỏ, rào sau phải chờ thay
    Res *cp[32], *hz[32]; int ncp, nhz; Res *gone[8]; int ngone; bool pass_uav; u32 dup; struct { u64 at; u32 size, stride; } vraw[32]; struct { u64 at; u32 size, fmt; } iraw; u32 push_lo[2], push_hi[2]; // cp: vừa chép vào, chưa có rào. hz: đã có rào sẵn cho mọi kiểu đọc. gone: vừa DiscardResource
   
    u8 *rp_rt; u32 rp_n; struct { u32 type; Res *src, *dst; u32 mode, n; struct { u32 s, d, x, y; Rect r; } sub[16]; } rp_end[10]; // BeginRenderPass
    u32 over[2][1024]; // giá trị của hằng root tràn
    struct { QHeap *q; u32 at; u64 value[11]; } soft_stat[16];
    // Giữ một lần thử ở đầu count_draw cả khi tắt ghi cảnh.
    union { u64 observing; struct { u32 nstats, tracing; }; };
} List;
// ExecuteIndirect đổi vertex, index buffer hay địa chỉ root: Vulkan không có lệnh nào như vậy. Cắt command buffer tại đó; tới lượt chạy thì nộp phần trước, chờ GPU nếu tham số do GPU ghi, đọc tham số, ghi các lệnh vào một command buffer riêng rồi mới nộp phần sau.
typedef struct Hole { struct Hole *next; _Atomic int refs; VkCommandBuffer before; Sig *sig; u32 most; Res *b, *cr; u64 off, coff; bool wait; List s; } Hole; // s: trạng thái của danh sách lúc gọi
#define VKL Dev *v = l->o.dev->d
static void mem_barrier(List *l, VkPipelineStageFlags2 ss, VkAccessFlags2 sa, VkPipelineStageFlags2 ds, VkAccessFlags2 da) {
    VKL; VkMemoryBarrier2 m = VKS(VkMemoryBarrier2, MEMORY_BARRIER_2), .srcStageMask = ss, .srcAccessMask = sa, .dstStageMask = ds, .dstAccessMask = da }; VkDependencyInfo d = VKS(VkDependencyInfo, DEPENDENCY_INFO), .memoryBarrierCount = 1, .pMemoryBarriers = &m }; v->vkCmdPipelineBarrier2(l->cb, &d);
}
static Res *tmp_get(List *l, u64 n, u32 type) { // buffer tạm, sống tới khi bộ cấp lệnh Reset; dùng lại qua các khung
    Alloc *a = l->al; Res *hit = NULL; if (!a) return NULL; LOCK(priv_mu); int best = -1; for (int k = 0; k < a->ntmp; k++) if (!a->tmp[k].busy && a->tmp[k].type == type && a->tmp[k].r->d.w >= n && a->tmp[k].r->d.w <= n * 4 + 65536 && (best < 0 || a->tmp[k].r->d.w < a->tmp[best].r->d.w)) best = k;
    if (best >= 0) { a->tmp[best].busy = true; hit = a->tmp[best].r; } UNLOCK(priv_mu); if (hit) return hit;
    hit = buf_make(l->o.dev, align_up(n, 4096), type); if (!hit) return NULL; LOCK(priv_mu); Tmp *t = realloc(a->tmp, (size_t)(a->ntmp + 1) * sizeof *t); if (t) { a->tmp = t; t[a->ntmp].type=type; t[a->ntmp].r = hit; t[a->ntmp++].busy = true; } UNLOCK(priv_mu); if (!t) { com_put(hit); return NULL; } return hit;
}
static Res *tmp_image(List *l, const ResDesc *d) { // ảnh tạm, bỏ khi bộ cấp lệnh Reset
    Alloc *a = l->al; HeapProps hp = { .type = 1, .create = 1, .visible = 1 }; Res *r = NULL; if (!a || res_new(l->o.dev, d, &hp, 0x1000, NULL, 0, &r)) return NULL;
    r->o.inner = true; atomic_fetch_add(&l->o.dev->o.ref, (1ull << 32) - 1);
    LOCK(priv_mu); Tmp *t = realloc(a->tmp, (size_t)(a->ntmp + 1) * sizeof *t); if (t) { a->tmp = t; t[a->ntmp++] = (Tmp){ r, true, TMP_IMAGE }; } UNLOCK(priv_mu); if (!t) { com_put(r); return NULL; } return r;
}
static u32 ring_get(List *l, u32 n) { // byte đầu của một khúc trong vòng uniform, ~0 nếu hết
    Alloc *a = l->al; Device *dev = l->o.dev; u32 al = (u32)MAX(dev->d->props.limits.minUniformBufferOffsetAlignment, 256ull); n = (u32)align_up(n, al); LOCK(priv_mu); u32 at = a->ring_at; if (at + n <= a->ring_end && a->ring_end) { a->ring_at += n; UNLOCK(priv_mu); return at; }
    u32 want = (n + RING_CHUNK - 1) / RING_CHUNK, run = 0, k = 0; for (; k < RING_CHUNKS && run < want; k++) run = dev->ring_used[k / 64] >> (k % 64) & 1 ? 0 : run + 1; void *g = run == want ? realloc(a->ring, (size_t)(a->nring + 1) * sizeof *a->ring) : NULL; at = ~0u;
    if (g) { a->ring = g; k -= want; a->ring[a->nring].at = k; a->ring[a->nring++].n = want; for (u32 i = k; i < k + want; i++) dev->ring_used[i / 64] |= 1ull << (i % 64); at = k * RING_CHUNK; a->ring_at = at + n; a->ring_end = at + want * RING_CHUNK; } else warn("hết chỗ cho hằng số root tràn (32 MB)");
    UNLOCK(priv_mu); return at;
}
static void alloc_clear(Alloc *a, bool dying) { // GPU đã xong mọi lệnh của bộ cấp này
    while (a->scene) {
        SceneGpu *g = a->scene;
        a->scene = g->next;
        if (g->filter) junk_add(a->o.dev,J_FILTER,(u64)g->filter,NULL);
        for (int j = 0; j < SCENE_EXTRA; j++) com_put(g->extra[j]);
        com_put(g->heap); com_put(g->post); com_put(g->depth); com_put(g->color);
        free(g);
    }
    LOCK(priv_mu); for (int k = 0; k < a->nring; k++) for (u32 i = 0; i < a->ring[k].n; i++) { u32 b = a->ring[k].at + i; a->o.dev->ring_used[b / 64] &= ~(1ull << (b % 64)); } a->nring = 0; a->ring_at = a->ring_end = 0; for (int k = 0; k < a->ntmp; k++) a->tmp[k].busy = false; UNLOCK(priv_mu);
    if (!dying) { int n = 0; for (int k = 0; k < a->ntmp; k++) if (a->tmp[k].type == TMP_IMAGE) com_put(a->tmp[k].r); else a->tmp[n++] = a->tmp[k]; a->ntmp = n; }
    if (dying) { for (int k = 0; k < a->ntmp; k++) com_put(a->tmp[k].r); free(a->tmp); free(a->ring); a->tmp = NULL; a->ntmp = 0; }
}
// Chương trình compute phụ, viết riêng cho engine (GLSL: xem docs của lớp này). Việc 0: chép tham số gián tiếp từng lệnh, quá bộ đếm thì ghi 0; trải khối hằng root cho từng lệnh. Việc 1: gộp vị ngữ 64 bit thành 32 bit
typedef struct { u64 src, dst, cnt, root, base, pat; u32 n, stride, words, mode, skip, step, rwords, npat; } Help;
static const u32 help_code[] = {
    0x7230203,67072,0x8000b,265,0,0x20011,1,0x20011,5347,0x6000b,1,0x4c534c47,0x6474732e,0x3035342e,0,0x3000e,5348,1,0x7000f,5,4,0x6e69616d,0,11,19,0x60010,4,17,64,1,1,0x40047,11,11,28,0x30047,17,2,0x50048,17,0,35,0,0x50048,17,1,35,8,0x50048,17,2,35,16,
    0x50048,17,3,35,24,0x50048,17,4,35,32,0x50048,17,5,35,40,0x50048,17,6,35,48,0x50048,17,7,35,52,0x50048,17,8,35,56,0x50048,17,9,35,60,0x50048,17,10,35,64,0x50048,17,11,35,68,0x50048,17,12,35,72,0x50048,17,13,35,76,0x40047,39,6,4,0x30047,40,2,0x50048,
    40,0,35,0,0x20013,2,0x30021,3,2,0x40015,6,32,0,0x40017,9,6,3,0x40020,10,1,9,0x4003b,10,11,1,0x4002b,6,12,0,0x40020,13,1,6,0x40017,16,6,2,0x10001e,17,16,16,16,16,16,16,6,6,6,6,6,6,6,6,0x40020,18,9,17,0x4003b,18,19,9,0x40015,20,32,1,0x4002b,20,21,9,
    0x40020,22,9,6,0x4002b,6,25,1,0x20014,26,0x4002b,20,34,1,0x40020,35,9,16,0x30027,38,5349,0x3001d,39,6,0x3001e,40,39,0x40020,38,5349,40,0x4002b,20,42,0,0x40020,46,5349,6,0x4002b,20,60,6,0x4002b,20,68,2,0x4002b,20,94,8,0x4002b,20,117,7,0x4002b,20,121,
    10,0x4002b,20,134,12,0x4002b,20,151,3,0x4002b,20,156,11,0x4002b,20,162,4,0x4002b,20,179,13,0x4002b,20,184,5,0x4002b,6,189,3,0x4002b,6,208,2,0x50036,2,4,0,3,0x200f8,5,0x300f7,252,0,0x300fb,12,253,0x200f8,253,0x50041,13,14,11,12,0x4003d,6,15,14,
    0x50041,22,23,19,21,0x4003d,6,24,23,0x500aa,26,27,24,25,0x300f7,29,0,0x400fa,27,28,29,0x200f8,28,0x500aa,26,31,15,12,0x300f7,33,0,0x400fa,31,32,33,0x200f8,32,0x50041,35,36,19,34,0x4003d,16,37,36,0x4007c,38,41,37,0x50041,35,43,19,42,0x4003d,16,44,43,
    0x4007c,38,45,44,0x60041,46,47,45,42,42,0x6003d,6,48,47,2,4,0x60041,46,52,45,42,34,0x6003d,6,53,52,2,4,0x500c5,6,54,48,53,0x500ab,26,55,54,12,0x600a9,6,56,55,25,12,0x60041,46,57,41,42,42,0x5003e,57,56,2,4,0x200f9,33,0x200f8,33,0x200f9,252,0x200f8,29,
    0x50041,22,61,19,60,0x4003d,6,62,61,0x500ae,26,63,15,62,0x300f7,65,0,0x400fa,63,64,65,0x200f8,64,0x200f9,252,0x200f8,65,0x60041,22,69,19,68,12,0x4003d,6,70,69,0x60041,22,71,19,68,25,0x4003d,6,72,71,0x500c5,6,73,70,72,0x500ab,26,74,73,12,0x300f7,77,0,
    0x400fa,74,76,83,0x200f8,76,0x50041,35,78,19,68,0x4003d,16,79,78,0x4007c,38,80,79,0x60041,46,81,80,42,42,0x6003d,6,82,81,2,4,0x200f9,77,0x200f8,83,0x200f9,77,0x200f8,77,0x700f5,6,258,82,76,62,83,0x200f9,88,0x200f8,88,0x700f5,6,259,12,77,133,91,
    0x50041,22,95,19,94,0x4003d,6,96,95,0x500b0,26,97,259,96,0x400f6,90,91,0,0x400fa,97,89,90,0x200f8,89,0x50041,35,98,19,34,0x4003d,16,99,98,0x4007c,38,100,99,0x50084,6,104,15,96,0x50080,6,106,104,259,0x500b0,26,109,15,258,0x300f7,112,0,0x400fa,109,111,
    129,0x200f8,111,0x50041,35,113,19,42,0x4003d,16,114,113,0x4007c,38,115,114,0x50041,22,118,19,117,0x4003d,6,119,118,0x50084,6,120,15,119,0x50041,22,122,19,121,0x4003d,6,123,122,0x50080,6,124,120,123,0x50080,6,126,124,259,0x60041,46,127,115,42,126,
    0x6003d,6,128,127,2,4,0x200f9,112,0x200f8,129,0x200f9,112,0x200f8,112,0x700f5,6,264,128,111,12,129,0x60041,46,131,100,42,106,0x5003e,131,264,2,4,0x200f9,91,0x200f8,91,0x50080,6,133,259,34,0x200f9,88,0x200f8,90,0x50041,22,135,19,134,0x4003d,6,136,135,
    0x500aa,26,137,136,12,0x300f7,139,0,0x400fa,137,138,139,0x200f8,138,0x200f9,252,0x200f8,139,0x200f9,142,0x200f8,142,0x700f5,6,260,12,139,171,143,0x500b0,26,150,260,136,0x400f6,144,143,0,0x400fa,150,143,144,0x200f8,143,0x50041,35,152,19,151,0x4003d,
    16,153,152,0x4007c,38,154,153,0x50041,22,157,19,156,0x4003d,6,158,157,0x50084,6,159,15,158,0x50080,6,161,159,260,0x50041,35,163,19,162,0x4003d,16,164,163,0x4007c,38,165,164,0x60041,46,167,165,42,260,0x6003d,6,168,167,2,4,0x60041,46,169,154,42,161,
    0x5003e,169,168,2,4,0x50080,6,171,260,34,0x200f9,142,0x200f8,144,0x200f9,173,0x200f8,173,0x700f5,6,261,12,144,249,176,0x50041,22,180,19,179,0x4003d,6,181,180,0x500b0,26,182,261,181,0x400f6,175,176,0,0x400fa,182,174,175,0x200f8,174,0x50041,35,185,19,
    184,0x4003d,16,186,185,0x4007c,38,187,186,0x50084,6,190,261,189,0x60041,46,191,187,42,190,0x6003d,6,192,191,2,4,0x50080,6,199,190,25,0x60041,46,200,187,42,199,0x6003d,6,201,200,2,4,0x50080,6,209,190,208,0x60041,46,210,187,42,209,0x6003d,6,211,210,2,
    4,0x200f9,213,0x200f8,213,0x700f5,6,262,12,174,247,214,0x500b0,26,220,262,211,0x400f6,215,214,0,0x400fa,220,214,215,0x200f8,214,0x50041,35,221,19,151,0x4003d,16,222,221,0x4007c,38,223,222,0x50041,22,225,19,156,0x4003d,6,226,225,0x50084,6,227,15,226,
    0x50080,6,229,227,201,0x50080,6,231,229,262,0x50041,35,232,19,42,0x4003d,16,233,232,0x4007c,38,234,233,0x50041,22,236,19,117,0x4003d,6,237,236,0x50084,6,238,15,237,0x50080,6,240,238,192,0x50080,6,242,240,262,0x60041,46,243,234,42,242,0x6003d,6,244,
    243,2,4,0x60041,46,245,223,42,231,0x5003e,245,244,2,4,0x50080,6,247,262,34,0x200f9,213,0x200f8,215,0x200f9,176,0x200f8,176,0x50080,6,249,261,34,0x200f9,173,0x200f8,175,0x200f9,252,0x200f8,252,65789,65592,
};
#include "d3d12_sum.h"
static bool helper_open(Device *dev,bool sum) {
    VkPipeline *pipe=sum?&dev->help.sum:&dev->help.pipe;
    VKD; static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER; LOCK(mu); if (*pipe) { UNLOCK(mu); return true; }
    VkPushConstantRange pr = { VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(Help) }; VkPipelineLayoutCreateInfo pi = VKS(VkPipelineLayoutCreateInfo, PIPELINE_LAYOUT_CREATE_INFO), .pushConstantRangeCount = 1, .pPushConstantRanges = &pr }; VkShaderModuleCreateInfo mi = VKS(VkShaderModuleCreateInfo, SHADER_MODULE_CREATE_INFO), .codeSize = sum?sizeof sum_code:sizeof help_code, .pCode = sum?sum_code:help_code }; VkShaderModule m = VK_NULL_HANDLE;
    bool ok = (dev->help.layout || !v->vkCreatePipelineLayout(v->h, &pi, NULL, &dev->help.layout)) && !v->vkCreateShaderModule(v->h, &mi, NULL, &m);
    VkComputePipelineCreateInfo ci = VKS(VkComputePipelineCreateInfo, COMPUTE_PIPELINE_CREATE_INFO), .stage = VKS(VkPipelineShaderStageCreateInfo, PIPELINE_SHADER_STAGE_CREATE_INFO), .stage = VK_SHADER_STAGE_COMPUTE_BIT, .module = m, .pName = "main" }, .layout = dev->help.layout };
    VkPipeline h = VK_NULL_HANDLE; if (ok && v->vkCreateComputePipelines(v->h, v->cache, 1, &ci, NULL, &h)) { warn("dựng chương trình phụ hỏng"); ok = false; } *pipe = h; if (m) v->vkDestroyShaderModule(v->h, m, NULL); UNLOCK(mu); return ok;
}
static bool help_open(Device *dev) { return helper_open(dev,false); }
static void help_run(List *l, const Help *h, u32 n, VkPipelineStageFlags2 ds, VkAccessFlags2 da) { // đang ở ngoài pass. Xong thì trạng thái compute của danh sách phải gắn lại
    VKL; Device *dev = l->o.dev; mem_barrier(l, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_WRITE_BIT, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT | VK_ACCESS_2_SHADER_WRITE_BIT); v->vkCmdBindPipeline(l->cb, VK_PIPELINE_BIND_POINT_COMPUTE, h->mode==2?dev->help.sum:dev->help.pipe); v->vkCmdPushConstants(l->cb, dev->help.layout, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof *h, h);
    v->vkCmdDispatch(l->cb, (n + 63) / 64, 1, 1); mem_barrier(l, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_SHADER_WRITE_BIT, ds, da); l->bound[1] = NULL; l->push_owner = -1; l->set_dirty[1] = l->set_dirty[0] = true;
}
static void bar_flush(List *l) { // phát rào còn hoãn. Chỉ gọi khi đang ở ngoài pass
    if (!l->bss && !l->rss) return;
    if (!l->bss) return; // chỉ có rào đọc-sang-đọc đã bỏ: để dành tới rào thật kế tiếp
    mem_barrier(l, l->bss | l->rss, l->bsa, l->bds, l->bda); l->bss = l->bds = l->rss = 0; l->bsa = l->bda = 0;
}
static void stamp(List *l, QHeap *q, u32 i) { VKL; v->vkCmdResetQueryPool(l->cb, q->pool, i, 1); v->vkCmdWriteTimestamp2(l->cb, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, q->pool, i); }
static void late_run(List *l);
static void tile_attachment(List *l, int k, const Desc *d, const VkRenderingAttachmentInfo *a, u64 pixels, u32 bytes) {
    if (!a || !a->imageView) return;
    u64 size = pixels * bytes * d->res->d.samples;
    if (a->loadOp == VK_ATTACHMENT_LOAD_OP_LOAD) l->tally.load += size;
    else l->tally.skip_load++;
    if (a->storeOp == VK_ATTACHMENT_STORE_OP_STORE) l->tally.store += size;
    else l->tally.skip_store++;
    if (k < 8 && d->res->own && d->res->d.samples == 1 && d->res->d.layers == 1 && d->res->d.mips == 1)
        l->previous[k] = d->res->serial;
    if (a->storeOp == VK_ATTACHMENT_STORE_OP_STORE && d->res->own) { l->stored[k] = d->h; l->saved_id[k] = d->res->serial; }
}
static void tile_pass(List *l, const VkRenderingInfo *i, const Desc *rt, const Desc *ds, int cut) {
    if (cut < 0 && l->prev_w == i->renderArea.extent.width && l->prev_h == i->renderArea.extent.height && i->layerCount == 1)
        memcpy(l->source, l->previous, sizeof l->source);
    else memset(l->source, 0, sizeof l->source);
    memset(l->stored, 0, sizeof l->stored); memset(l->previous, 0, sizeof l->previous);
    l->prev_w = i->renderArea.extent.width; l->prev_h = i->renderArea.extent.height;
    u64 pixels = (u64)l->prev_w * l->prev_h * i->layerCount;
    for (u32 k = 0; k < i->colorAttachmentCount; k++) if (i->pColorAttachments[k].imageView)
        tile_attachment(l, k, rt + k, i->pColorAttachments + k, pixels, rt[k].res->f->bytes);
    if (i->pDepthAttachment || i->pStencilAttachment) {
        u32 bytes = ds->res->f->bytes;
        tile_attachment(l, 8, ds, i->pDepthAttachment, pixels, bytes - !!i->pStencilAttachment);
        tile_attachment(l, 9, ds, i->pStencilAttachment, pixels, 1);
    }
    if (cut >= 0) l->tally.cuts[cut]++;
}
static void end_pass_at(List *l, int line, int cut) { // line: chỗ gọi, để "luot" chỉ ra ai cắt pass
    if (!l->in_pass) return;
    if (l->stats) l->tally.cuts[cut]++;
    MARK("het pass", line, 0);
    VKL;
    if (l->xfb_on) { VkBuffer b[4]; VkDeviceSize o[4]; u32 n = 0; for (; n < l->nso; n++) { b[n] = (VkBuffer)l->so[n].cbuf; o[n] = l->so[n].coff; } v->vkCmdEndTransformFeedbackEXT(l->cb, 0, n, b, o); l->xfb_on = false; }
    v->vkCmdEndRendering(l->cb);
    if (opt_on(OPT_GPU_VET)) gpu_mark(v, l->cb, 0, 0, 0);
    l->narrow = false; l->in_pass = false; l->att_dirty = true; if (l->tile && l->bss) bar_flush(l); if (l->nlate) late_run(l);
}
static VkRenderingAttachmentInfo attach(const Desc *d, VkAttachmentLoadOp load, const VkClearValue *cv) {
    if (d->h && d->res && opt_on(OPT_MEM_VRAM_LOG)) gpu_touch(&d->res->mem);
    if (d->h) detail_touch(d->res, 2);
    VkRenderingAttachmentInfo a = VKS(VkRenderingAttachmentInfo, RENDERING_ATTACHMENT_INFO), .imageView = (VkImageView)d->h, .imageLayout = VK_IMAGE_LAYOUT_GENERAL, .loadOp = load, .storeOp = VK_ATTACHMENT_STORE_OP_STORE }; if (cv) a.clearValue = *cv; return a;
}
#define ATT_STAGES (VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT | VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT)
#define ATT_WRITE (VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT)
#define ATT_READ (VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT)
#define READ_STAGES (VK_PIPELINE_STAGE_2_ALL_GRAPHICS_BIT | VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT)
#define READ_ACCESS (VK_ACCESS_2_VERTEX_ATTRIBUTE_READ_BIT | VK_ACCESS_2_INDEX_READ_BIT | VK_ACCESS_2_UNIFORM_READ_BIT | VK_ACCESS_2_SHADER_READ_BIT | VK_ACCESS_2_INDIRECT_COMMAND_READ_BIT | VK_ACCESS_2_TRANSFER_READ_BIT)
static bool res_take(Res **a, int *n, Res *r) { for (int k = 0; k < *n; k++) if (a[k] == r) { a[k] = a[--*n]; return true; } return false; }
static void att_order(List *l) { bar_flush(l); if (l->att_dirty) mem_barrier(l, ATT_STAGES, ATT_WRITE, ATT_STAGES, ATT_WRITE | ATT_READ); l->att_dirty = false; }
static void tile_ops(List *l, const Desc *d, VkRenderingAttachmentInfo *a, u32 aspect) {
    if (!a->imageView) return;
    if (l->discard == d->res && a->loadOp == VK_ATTACHMENT_LOAD_OP_LOAD) {
        if (l->tile) { a->loadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE; opt_count(OPT_GPU_TILE, 1); }
        else if (l->stats) l->tally.can_load++;
    }
    if (l->kill == d->res && (!l->kill_view || l->kill_view == d->h) && (l->kill_aspect & aspect)) {
        a->storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE; opt_count(OPT_GPU_TILE, 1);
    }
}
static void tile_overwrite(List *l, Res *r, u64 view, u32 aspect) {
    if (!l->stats || !r || !r->own) return;
    for (int k = 0; k < 10; k++) {
        u32 bit = k < 8 ? VK_IMAGE_ASPECT_COLOR_BIT : k == 8 ? VK_IMAGE_ASPECT_DEPTH_BIT : VK_IMAGE_ASPECT_STENCIL_BIT;
        if ((aspect & bit) && l->stored[k] && l->saved_id[k] == r->serial && (!view || view == l->stored[k])) {
            l->tally.can_store++; l->stored[k] = 0;
        }
    }
}
static void pass_one(List *l, const Desc *d, const Pend *p) { // mở pass chỉ có một đích. p: xóa ngay lúc nạp
    VKL; att_order(l); VkImageAspectFlags as = d->kind == D_DSV ? d->res->aspect : VK_IMAGE_ASPECT_COLOR_BIT, on = p ? p->aspect : 0;
    VkRenderingAttachmentInfo c = attach(d, on & VK_IMAGE_ASPECT_COLOR_BIT ? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_LOAD, p ? &p->v : NULL), z = attach(d, on & VK_IMAGE_ASPECT_DEPTH_BIT ? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_LOAD, p ? &p->v : NULL), s = attach(d, on & VK_IMAGE_ASPECT_STENCIL_BIT ? VK_ATTACHMENT_LOAD_OP_CLEAR : VK_ATTACHMENT_LOAD_OP_LOAD, p ? &p->v : NULL);
    VkRenderingInfo i = VKS(VkRenderingInfo, RENDERING_INFO), .renderArea = { { 0, 0 }, { (u32)d->off, (u32)d->size } }, .layerCount = d->layers, .colorAttachmentCount = d->kind == D_RTV, .pColorAttachments = d->kind == D_RTV ? &c : NULL, .pDepthAttachment = as & VK_IMAGE_ASPECT_DEPTH_BIT ? &z : NULL, .pStencilAttachment = as & VK_IMAGE_ASPECT_STENCIL_BIT ? &s : NULL };
    if (l->discard || l->kill) {
        if (as & VK_IMAGE_ASPECT_COLOR_BIT) tile_ops(l, d, &c, VK_IMAGE_ASPECT_COLOR_BIT);
        if (as & VK_IMAGE_ASPECT_DEPTH_BIT) tile_ops(l, d, &z, VK_IMAGE_ASPECT_DEPTH_BIT);
        if (as & VK_IMAGE_ASPECT_STENCIL_BIT) tile_ops(l, d, &s, VK_IMAGE_ASPECT_STENCIL_BIT);
        if (l->discard == d->res) l->discard = NULL;
    }
    if (l->tile && l->ngone) res_take(l->gone, &l->ngone, d->res);
    if (l->stats) tile_pass(l, &i, d, d, CUT_OTHER);
    if (l->scene) {
        l->scene->counts.passes++;
        scene_size_add(&l->scene->counts,d->off,d->size);
    }
    v->vkCmdBeginRendering(l->cb, &i);
}
#define end_pass(l) end_pass_at(l, __LINE__, CUT_OTHER)
static void outside_at(List *l, int line, int cut) { // về ngoài pass, làm hết các clear còn hoãn, phát rào còn hoãn
    end_pass_at(l, line, cut); VKL; bar_flush(l); for (int k = 0; k < l->npend; k++) { pass_one(l, &l->pend[k].d, &l->pend[k]); v->vkCmdEndRendering(l->cb); l->att_dirty = true; } l->npend = 0;
}
#define outside(l) outside_at(l, __LINE__, CUT_OTHER)
static Pend *pend_of(List *l, const Desc *d) { for (int k = 0; k < l->npend; k++) if (l->pend[k].d.h == d->h) return &l->pend[k]; return NULL; }
static void begin_pass(List *l, u32 nrt, bool depth) {
    if (l->narrow && !l->planned.any) end_pass(l);
    if (l->in_pass && l->pass_nrt == nrt && l->pass_ds == depth) return;
    end_pass_at(l, __LINE__, CUT_TARGET); VKL; Res *kill = l->kill; l->kill = NULL; Pend keep[9]; int nk = 0; // clear của đích sắp gắn thì gộp, còn lại làm trước
    for (int k = 0; k < l->npend; k++) { bool here = depth && l->ds.h == l->pend[k].d.h; for (u32 i = 0; i < nrt && i < l->nrt; i++) here |= l->rt[i].h == l->pend[k].d.h; if (here) keep[nk++] = l->pend[k]; else { pass_one(l, &l->pend[k].d, &l->pend[k]); v->vkCmdEndRendering(l->cb); l->att_dirty = true; } }
    l->kill = kill; memcpy(l->pend, keep, sizeof keep); l->npend = nk;
    if (l->ncp && opt_on(OPT_GPU_MERGE)) { // có bản chép chưa rào: rào luôn bây giờ, để rào của chương trình tới giữa pass thì khỏi cắt pass
        l->bss |= VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT; l->bsa |= VK_ACCESS_2_TRANSFER_WRITE_BIT; l->bds |= READ_STAGES; l->bda |= READ_ACCESS; for (int k = 0; k < l->ncp; k++) if (l->nhz < COUNT(l->hz)) l->hz[l->nhz++] = l->cp[k]; l->ncp = 0; }
    att_order(l); l->pass_uav = false;
    VkRenderingAttachmentInfo c[8], z = { 0 }, s = { 0 }; u32 w = ~0u, h = ~0u, layers = ~0u; Desc none = { 0 };
    for (u32 i = 0; i < nrt; i++) { const Desc *d = i < l->nrt ? &l->rt[i] : &none; Pend *p = d->h ? pend_of(l, d) : NULL; bool gone = d->h && l->ngone && res_take(l->gone, &l->ngone, d->res); c[i] = attach(d, p ? VK_ATTACHMENT_LOAD_OP_CLEAR : d->h && !gone ? VK_ATTACHMENT_LOAD_OP_LOAD : VK_ATTACHMENT_LOAD_OP_DONT_CARE, p ? &p->v : NULL); if (gone && !p) opt_count(OPT_GPU_LOAD, d->off * d->size * 4); if (d->h) { w = MIN(w, (u32)d->off); h = MIN(h, (u32)d->size); layers = MIN(layers, d->layers); } else c[i].storeOp = VK_ATTACHMENT_STORE_OP_DONT_CARE; }
    bool hz = depth && l->ds.h, hs = hz && (l->ds.res->aspect & VK_IMAGE_ASPECT_STENCIL_BIT);
    if (hz) { Pend *p = pend_of(l, &l->ds); VkImageAspectFlags on = p ? p->aspect : 0; VkAttachmentLoadOp keep_op = l->ngone && res_take(l->gone, &l->ngone, l->ds.res) ? VK_ATTACHMENT_LOAD_OP_DONT_CARE : VK_ATTACHMENT_LOAD_OP_LOAD; if (keep_op) opt_count(OPT_GPU_LOAD, l->ds.off * l->ds.size * 4); z = attach(&l->ds, on & VK_IMAGE_ASPECT_DEPTH_BIT ? VK_ATTACHMENT_LOAD_OP_CLEAR : keep_op, p ? &p->v : NULL); s = attach(&l->ds, on & VK_IMAGE_ASPECT_STENCIL_BIT ? VK_ATTACHMENT_LOAD_OP_CLEAR : keep_op, p ? &p->v : NULL); w = MIN(w, (u32)l->ds.off); h = MIN(h, (u32)l->ds.size); layers = MIN(layers, l->ds.layers); }
    if (w == ~0u) { w = v->props.limits.maxFramebufferWidth; h = v->props.limits.maxFramebufferHeight; layers = 1; }
    if (l->nso) mem_barrier(l, VK_PIPELINE_STAGE_2_TRANSFORM_FEEDBACK_BIT_EXT, VK_ACCESS_2_TRANSFORM_FEEDBACK_WRITE_BIT_EXT | VK_ACCESS_2_TRANSFORM_FEEDBACK_COUNTER_WRITE_BIT_EXT, VK_PIPELINE_STAGE_2_TRANSFORM_FEEDBACK_BIT_EXT | VK_PIPELINE_STAGE_2_DRAW_INDIRECT_BIT, VK_ACCESS_2_TRANSFORM_FEEDBACK_WRITE_BIT_EXT | VK_ACCESS_2_TRANSFORM_FEEDBACK_COUNTER_READ_BIT_EXT);
    VkRenderingInfo i = VKS(VkRenderingInfo, RENDERING_INFO), .renderArea = { { 0, 0 }, { w, h } }, .layerCount = layers, .colorAttachmentCount = nrt, .pColorAttachments = c, .pDepthAttachment = hz && (l->ds.res->aspect & VK_IMAGE_ASPECT_DEPTH_BIT) ? &z : NULL, .pStencilAttachment = hs ? &s : NULL };
    if (l->discard || l->kill) {
        for (u32 k = 0; k < nrt && k < l->nrt; k++) tile_ops(l, &l->rt[k], &c[k], VK_IMAGE_ASPECT_COLOR_BIT);
        if (hz) tile_ops(l, &l->ds, &z, VK_IMAGE_ASPECT_DEPTH_BIT);
        if (hs) tile_ops(l, &l->ds, &s, VK_IMAGE_ASPECT_STENCIL_BIT);
        l->discard = NULL;
    }
    if (__builtin_expect(atomic_load_explicit(&mark_end, memory_order_relaxed) != 0, 0)) { // cho "luot": cỡ đích, và từng đích nạp hay không (0 nạp, 1 xoá, 2 bỏ)
        MARK("pass", (u64)w << 32 | h, nrt << 1 | hz); for (u32 k = 0; k < nrt; k++) if (k < l->nrt && l->rt[k].h) MARK("dich", l->rt[k].res->serial, (u64)c[k].loadOp << 32 | (u32)l->rt[k].res->fmt);
        if (hz) MARK("dich", l->ds.res->serial, (u64)z.loadOp << 32 | (u32)l->ds.res->fmt); }
    if (l->planned.any && nrt <= l->nrt && (nrt || hz) && !l->rp_n) {
        VkFormat formats[8] = { 0 };
        bool single = !hz || l->ds.res->d.samples == 1;
        for (u32 k = 0; k < nrt; k++) {
            formats[k] = (VkFormat)l->rt[k].fmt;
            single &= l->rt[k].h && l->rt[k].res->d.samples == 1;
        }
        if (single) l->narrow = area_apply(v, &i, l->planned, formats,
            i.pDepthAttachment ? (VkFormat)l->ds.fmt : 0, hs ? (VkFormat)l->ds.fmt : 0);
    }
    if (l->stats) { tile_pass(l, &i, l->rt, &l->ds, -1); l->counted = false; }
    i.flags = l->join_flags;
    if (l->scene) {
        SceneCounts *c = &l->scene->counts;
        c->passes++;
        for (u32 k = 0; k < nrt; k++) if (l->rt[k].h) scene_size_add(c,l->rt[k].off,l->rt[k].size);
        if (depth && l->ds.h) scene_size_add(c,l->ds.off,l->ds.size);
    }
    if (opt_on(OPT_GPU_VET)) gpu_mark(v, l->cb, 12, l->vet_draw + 1, l->pso ? l->pso->vet_shader : 0);
    v->vkCmdBeginRendering(l->cb, &i); l->npend = 0; l->in_pass = true; l->pass_nrt = nrt; l->pass_ds = depth;
}
static void bind_static(List *l, int comp, u32 at) {
    Root *r = l->root[comp]; VKL; u32 dyn[64], n = 0; for (u32 k = 1; k <= r->nspill && k <= 64; k++) for (u32 i = 0; i < r->d.np; i++) if (r->d.p[i].spill == k) dyn[n++] = at + r->d.p[i].at;
    v->vkCmdBindDescriptorSets(l->cb, comp ? VK_PIPELINE_BIND_POINT_COMPUTE : VK_PIPELINE_BIND_POINT_GRAPHICS, r->layout, (u32)l->o.dev->set_static, 1, &r->set, n, dyn);
}
static void push_flush(List *l, int comp) {
    Root *r = l->root[comp]; VKL; if (!r) return;
    if (l->push_owner != comp || !opt_on(OPT_GPU_DEDUP)) { l->push_lo[comp] = 0; l->push_hi[comp] = r->push_size; l->push_dirty[comp] = true; }
    if (l->push_dirty[comp] && l->push_lo[comp] < l->push_hi[comp]) v->vkCmdPushConstants(l->cb, r->layout, VK_SHADER_STAGE_ALL, l->push_lo[comp], l->push_hi[comp] - l->push_lo[comp], (u8 *)l->push[comp] + l->push_lo[comp]);
    l->push_dirty[comp] = false; l->push_lo[comp] = 256; l->push_hi[comp] = 0; l->push_owner = comp;
    if (r->nspill && l->over_dirty[comp]) { // hằng tràn đổi giá trị: khối mới trong vòng uniform, chỉ đổi độ lệch động
        u32 at = ring_get(l, r->block); if (at == ~0u) return;
        u8 *to = (u8 *)l->o.dev->ring->map + at; for (u32 i = 0; i < r->d.np; i++) if (r->d.p[i].spill) memcpy(to + r->d.p[i].at, (u8 *)l->over[comp] + r->d.p[i].at, r->d.p[i].n * 4);
        l->over_at[comp] = at; l->over_dirty[comp] = false; if (!l->set_dirty[comp]) bind_static(l, comp, at);
    }
    if (!l->set_dirty[comp]) return;
    l->set_dirty[comp] = false; VkPipelineBindPoint bp = comp ? VK_PIPELINE_BIND_POINT_COMPUTE : VK_PIPELINE_BIND_POINT_GRAPHICS;
    for (int k = 0; k < l->o.dev->nsets; k++) { if (k == l->o.dev->set_static && r->nspill) { bind_static(l, comp, l->over_at[comp]); continue; } VkDescriptorSet s = k == l->o.dev->set_static ? r->set : k == l->o.dev->set_samp ? (l->heap[1] ? l->heap[1]->set[k] : VK_NULL_HANDLE) : l->heap[0] ? l->heap[0]->set[k] : VK_NULL_HANDLE; if (s) v->vkCmdBindDescriptorSets(l->cb, bp, r->layout, (u32)k, 1, &s, 0, NULL); }
}
static bool strip(u32 t) { return t == 3 || t == 5 || t == 11 || t == 13 || t == 6; }
static void tile_local(List *l, Pso *p) {
    ShLoc loc; Where w = { l->root[0], SH_PS }; DHeap *heap = l->heap[0];
    ShRes srv = { .cls = RES_SRV, .dim = DIM_2D, .reg = p->local_reg - 1, .count = 1 };
    if (!heap || !locate(&w, SH_PS, &srv, &loc) || loc.how != LOC_SET || !(loc.offset & 0x80000000u)) return;
    u32 slot = (loc.offset & 0x7fffffffu) / 4; if (slot >= 64) return;
    u64 ix = (u64)l->push[0][slot] + loc.index; if (ix >= heap->d.n) return;
    const Desc *d = heap->at + ix;
    if (d->kind != D_IMAGE || d->type != VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE || !d->h || !d->off) return;
    for (int k = 0; k < 8; k++) if (d->off == l->source[k]) { l->counted = true; l->tally.local++; break; }
}
static bool prep_draw(List *l, bool indexed) {
    VKL; Pso *p = l->pso; if (!p || p->compute || !l->root[0]) { warn("lệnh vẽ khi chưa đặt pipeline hoặc root signature"); return false; } if (!p->mesh && (!l->topo || (indexed && !l->ib.buf))) return false;
    begin_pass(l, p->nrt, p->depth);
    if (l->bound[0] != p) { if (!l->bound[0] || l->bound[0]->topo_type != p->topo_type || l->bound[0]->cut != p->cut) l->dyn_dirty = true; bool same = l->bound[0] && l->bound[0]->pp == p->pp; l->bound[0] = p; VkPipeline h = pipe_get(p->pp); if (!h) { l->bound[0] = NULL; return false; } if (!same) v->vkCmdBindPipeline(l->cb, VK_PIPELINE_BIND_POINT_GRAPHICS, h); } if (p->uav) { l->pass_uav = true; l->ngone = 0; }
    push_flush(l, 0);
    if (l->dyn_dirty) {
        l->dyn_dirty = false; VkViewport vp[16]; VkRect2D sc[16]; u32 n = MAX(l->nvp, 1u); if (!v->f.multiViewport) n = 1; memset(vp, 0, sizeof vp); memset(sc, 0, sizeof sc);
        for (u32 k = 0; k < n; k++) { vp[k] = k < l->nvp ? l->vp[k] : (VkViewport){ 0, 0, 1, 1, 0, 1 }; if (!(vp[k].width > 0)) vp[k].width = 1; vp[k].y += vp[k].height; vp[k].height = -vp[k].height; if (k < l->nsc) sc[k] = l->sc[k]; }
        v->vkCmdSetViewportWithCount(l->cb, n, vp); v->vkCmdSetScissorWithCount(l->cb, n, sc); v->vkCmdSetBlendConstants(l->cb, l->blend); v->vkCmdSetStencilReference(l->cb, l->sref == l->sback ? VK_STENCIL_FACE_FRONT_AND_BACK : VK_STENCIL_FACE_FRONT_BIT, l->sref); if (l->sref != l->sback) v->vkCmdSetStencilReference(l->cb, VK_STENCIL_FACE_BACK_BIT, l->sback); v->vkCmdSetDepthBounds(l->cb, l->zmin, l->zmax);
        static const u8 topo[14] = { [1] = VK_PRIMITIVE_TOPOLOGY_POINT_LIST, [2] = VK_PRIMITIVE_TOPOLOGY_LINE_LIST, [3] = VK_PRIMITIVE_TOPOLOGY_LINE_STRIP, [4] = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST, [5] = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP, [6] = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_FAN, [10] = VK_PRIMITIVE_TOPOLOGY_LINE_LIST_WITH_ADJACENCY, [11] = VK_PRIMITIVE_TOPOLOGY_LINE_STRIP_WITH_ADJACENCY, [12] = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST_WITH_ADJACENCY, [13] = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP_WITH_ADJACENCY };
        if (!p->mesh) { v->vkCmdSetPrimitiveTopology(l->cb, p->topo_type == 4 ? VK_PRIMITIVE_TOPOLOGY_PATCH_LIST : l->topo < 14 ? (VkPrimitiveTopology)topo[l->topo] : VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST); v->vkCmdSetPrimitiveRestartEnable(l->cb, p->cut && strip(l->topo)); }
    }
    if (l->vb_lo < l->vb_hi) {
        u32 most = MIN(32u, v->props.limits.maxVertexInputBindings);
        for (u32 k = l->vb_lo; k < l->vb_hi && k < most;) {
            if (!l->vb[k].buf && !v->null_descriptor) { k++; continue; }
            VkBuffer b[32]; VkDeviceSize o[32], z[32], s[32]; u32 n = 0; for (; k + n < l->vb_hi && k + n < most && (l->vb[k + n].buf || v->null_descriptor); n++) { Vb *x = &l->vb[k + n]; b[n] = (VkBuffer)x->buf; o[n] = x->buf ? x->off : 0; z[n] = x->buf ? x->size : VK_WHOLE_SIZE; s[n] = MIN(x->stride, v->props.limits.maxVertexInputBindingStride); }
            v->vkCmdBindVertexBuffers2(l->cb, k, n, b, o, z, s); k += n;
        }
        l->vb_lo = 32; l->vb_hi = 0;
    }
    if (indexed && l->ib_dirty) { v->vkCmdBindIndexBuffer(l->cb, (VkBuffer)l->ib.buf, l->ib.off, l->ib_type); l->ib_dirty = false; }
    if (p->so && l->nso && !l->xfb_on) {
        VkBuffer b[4], cb[4]; VkDeviceSize o[4], z[4], co[4]; u32 n = 0; for (; n < l->nso; n++) { b[n] = (VkBuffer)l->so[n].buf; o[n] = l->so[n].off; z[n] = l->so[n].size; cb[n] = (VkBuffer)l->so[n].cbuf; co[n] = l->so[n].coff; }
        v->vkCmdBindTransformFeedbackBuffersEXT(l->cb, 0, n, b, o, z); v->vkCmdBeginTransformFeedbackEXT(l->cb, 0, n, cb, co); l->xfb_on = true;
    }
    if (l->stats && p->local_reg && !l->counted) tile_local(l, p);
    if (fl_on()) fl_add(CPU_FRAMELOG_DRAW, 1);
    if (opt_on(OPT_GPU_VET)) l->vet_draw++;
    return true;
}
static bool prep_dispatch(List *l) {
    VKL; Pso *p = l->pso; if (!p || !p->compute || !l->root[1]) { warn("Dispatch khi chưa đặt pipeline compute hoặc root signature"); return false; }
    outside_at(l, __LINE__, CUT_DISPATCH);
    if (l->stats) { memset(l->previous, 0, sizeof l->previous); memset(l->stored, 0, sizeof l->stored); }
    l->discard = NULL; l->ngone = 0; if (l->bound[1] != p) { VkPipeline h = pipe_get(p->pp); if (!h) return false; l->bound[1] = p; v->vkCmdBindPipeline(l->cb, VK_PIPELINE_BIND_POINT_COMPUTE, h); } push_flush(l, 1); return true;
}
// Lệnh được phép nằm trong bundle đi qua một chỗ: danh sách thường thì làm ngay, bundle thì ghi lại để phát sau
enum { C_PSO, C_TOPO, C_VB, C_IB, C_ROOT, C_TABLE, C_CONST, C_ADDR, C_DRAW, C_DRAWI, C_DISPATCH, C_INDIRECT, C_HEAPS, C_BLEND, C_SREF, C_BOUNDS, C_MESH };
static void exec(List *l, int op, const u64 *a, const void *data, u32 n);
static u32 query_size(const QHeap *q);
static void query_start(List *l,ActiveQuery a) {
    VKL; v->vkCmdResetQueryPool(l->cb,a.q->pool,a.at,1);
    if (a.q->vk==VK_QUERY_TYPE_TRANSFORM_FEEDBACK_STREAM_EXT)
        v->vkCmdBeginQueryIndexedEXT(l->cb,a.q->pool,a.at,0,a.type>=4 && a.type<8?a.type-4:0);
    else v->vkCmdBeginQuery(l->cb,a.q->pool,a.at,!a.type && v->f.occlusionQueryPrecise?VK_QUERY_CONTROL_PRECISE_BIT:0);
}
static void query_stop(List *l,ActiveQuery a) {
    VKL;
    if (a.q->vk==VK_QUERY_TYPE_TRANSFORM_FEEDBACK_STREAM_EXT) v->vkCmdEndQueryIndexedEXT(l->cb,a.q->pool,a.at,a.type>=4 && a.type<8?a.type-4:0);
    else v->vkCmdEndQuery(l->cb,a.q->pool,a.at);
}
// Mỗi đoạn kết thúc trong cùng command buffer. Cộng từng cặp DWORD có nhớ.
static void query_accum(List *l,ActiveQuery a,bool first) {
    VKL; u32 bytes=query_size(a.q); Res *sum=a.q->sum;
    u64 offset=(u64)a.at*bytes;
    full_barrier(v,l->cb);
    v->vkCmdCopyQueryPoolResults(l->cb,a.q->pool,a.at,1,first?sum->buf:a.part->buf,first?offset:0,bytes,VK_QUERY_RESULT_WAIT_BIT|VK_QUERY_RESULT_64_BIT);
    if (!first) {
        Help h={.src=a.part->va,.dst=sum->va+offset,.cnt=(bytes/8u)|((u64)(a.type==1)<<32),.mode=2};
        help_run(l,&h,1,VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,VK_ACCESS_2_MEMORY_READ_BIT|VK_ACCESS_2_MEMORY_WRITE_BIT);
    }
    full_barrier(v,l->cb);
}
static bool query_pause(List *l,bool prepare) {
    VKL;
    if (l->cond) v->vkCmdEndConditionalRenderingEXT(l->cb);
    for (int i=0;i<l->asking;i++) query_stop(l,l->active[i]);
    for (int i=0;i<l->asking;i++) {
        ActiveQuery *a=l->active+i; bool first=!a->part;
        if (first) {
            if (!prepare || !helper_open(l->o.dev,true)) return false;
            static pthread_mutex_t mu=PTHREAD_MUTEX_INITIALIZER;
            LOCK(mu);
            if (!a->q->sum) a->q->sum=buf_make(l->o.dev,(u64)query_size(a->q)*a->q->n,1);
            UNLOCK(mu);
            if (!a->q->sum || !(a->part=tmp_get(l,query_size(a->q),1))) return false;
        }
        query_accum(l,*a,first);
    }
    return true;
}
static void query_resume(List *l) {
    VKL;
    for (int i=0;i<l->asking;i++) query_start(l,l->active[i]);
    if (l->cond) v->vkCmdBeginConditionalRenderingEXT(l->cb,&l->predicate);
}
static void wide_run(List *l, const Sig *s, u32 most, const Res *b, u64 off, const Res *cr, u64 coff) { // đọc tham số bằng CPU rồi gọi từng lệnh
    const bool comp = s->kind == 2; if (cr && cr->map) { u32 n; memcpy(&n, (const u8 *)cr->map + coff, 4); most = MIN(most, n); }
    for (u32 i = 0; i < most; i++) {
        const u8 *p = (const u8 *)b->map + off + (u64)i * s->stride;
        for (u32 k = 0; k < s->nargs; k++) {
            const u32 *g = s->args[k]; u64 at; u32 w[5]; memcpy(&at, p, 8); memcpy(w, p, g[0] == 1 ? 20 : g[0] == 5 || (g[0] >= 6 && g[0] <= 8) ? 0 : g[0] == 2 || g[0] == 10 ? 12 : 16);
            if (cr && !cr->map && g[0]<=1) {
                VKL;
                if (prep_draw(l,g[0]==1)) {
                    if (g[0]) v->vkCmdDrawIndexedIndirectCount(l->cb,b->buf,off+s->off,cr->buf,coff,1,s->stride);
                    else v->vkCmdDrawIndirectCount(l->cb,b->buf,off+s->off,cr->buf,coff,1,s->stride);
                    opt_count(OPT_GPU_INDIRECT,1);
                }
                break;
            }
            switch (g[0]) {
            case 0: exec(l, C_DRAW, (u64[]){ w[0], w[1], w[2], w[3] }, NULL, 0); break;
            case 1: exec(l, C_DRAWI, (u64[]){ w[0], w[1], w[2], (u64)(i64)(i32)w[3], w[4] }, NULL, 0); break;
            case 2: exec(l, C_DISPATCH, (u64[]){ w[0], w[1], w[2] }, NULL, 0); p += 12; break;
            case 10: exec(l, C_MESH, (u64[]){ w[0], w[1], w[2] }, NULL, 0); p += 12; break;
            case 3: { const struct { u64 at; u32 size, stride; } vb = { at, w[2], w[3] }; exec(l, C_VB, (u64[]){ g[1], 1 }, &vb, 16); p += 16; break; }
            case 4: exec(l, C_IB, (u64[]){ at, w[2], w[3] }, NULL, 0); p += 16; break;
            case 5: { u32 c[64]; memcpy(c, p, g[3] * 4ul); exec(l, C_CONST, (u64[]){ comp, g[1], g[2] }, c, g[3] * 4); p += 4 * g[3]; break; }
            default: exec(l, C_ADDR, (u64[]){ comp, g[1], at }, NULL, 0); p += 8;
            }
        }
    }
}
// ---- kho command buffer ----
// Direct3D 12 cho ghi lại danh sách ngay sau khi nộp, và chương trình có thể giữ hàng nghìn bộ cấp lệnh mà lâu không Reset. Nếu mỗi bản ghi giữ command buffer riêng tới lúc bộ cấp Reset
// thì driver giữ vài chục KB RAM và bộ nhớ GPU không tráo được cho từng cái. Bản ghi đã bị thay thì không ai nộp lại được nữa: GPU chạy xong là dùng lại.
static void unit_husk(Device *dev, Unit *u) { if (u->pool) dev->d->vkDestroyCommandPool(dev->d->h, u->pool, NULL); u->pool = VK_NULL_HANDLE; u->cb = VK_NULL_HANDLE; LOCK(dev->unit_mu); u->next = dev->husk; dev->husk = u; UNLOCK(dev->unit_mu); } // chỉ bỏ phần của driver: Hold cũ còn có thể nhìn vào life, nên vỏ không bao giờ free
static void unit_shrink(int level) {
    Device *dev = the_dev;
    for (int i = 0; i < (level >= 2 ? 256 : 8) && ram_gap(); i++) {
        if (!dev || pthread_mutex_trylock(&dev->unit_mu)) return;
        Unit *u = NULL;
        for (int k = 0; k < 4; k++) if ((u = dev->spare[k])) {
            dev->spare[k] = u->next;
            dev->spare_n[k]--; dev->nspare--;
            dev->spare_low[k] = MIN(dev->spare_low[k], dev->spare_n[k]);
            ram_give(Z_UNIT, 1);
            break;
        }
        UNLOCK(dev->unit_mu);
        if (!u) return;
        unit_husk(dev, u);
    }
}
static void unit_spare(Device *dev, Unit *u) {
    bc_retire(u->cb);
    LOCK(dev->unit_mu);
    bool dynamic = opt_on(OPT_MEM_DYNAMIC);
    bool keep = dynamic ? ram_take(Z_UNIT, 1) : dev->nspare < 256 && !(opt_on(OPT_MEM_POOL) && ram_guard(0));
    if (keep) {
        u->next = dev->spare[u->lane]; dev->spare[u->lane] = u;
        dev->nspare++; dev->spare_n[u->lane]++;
        if (dynamic) atomic_store(&ram_zones[Z_UNIT].shrink, unit_shrink);
    }
    UNLOCK(dev->unit_mu);
    if (!keep) unit_husk(dev, u);
}
static bool hold_end(Hold *h) { u32 was = h->life; return atomic_compare_exchange_strong(&h->u->life, &was, was + 1); } // đúng một bên được trả
static void unit_orphan(Device *dev, Hold *h, int n) { for (int k = 0; k < n; k++) if (hold_end(&h[k])) { Unit *u = h[k].u; LOCK(dev->unit_mu); u->next = dev->orphan; dev->orphan = u; UNLOCK(dev->unit_mu); } } // có thể còn nằm trong hàng đợi hay trên GPU
static void unit_tidy(Device *dev) { // dev->mu đang giữ
    LOCK(dev->unit_mu); Unit *o = dev->orphan; bool wait = dev->held != 0 || dev->nends != 0; for (Queue *q = dev->queues; q && !wait; q = q->next) wait = q->head != NULL; if (wait) o = NULL; else dev->orphan = NULL; UNLOCK(dev->unit_mu);
    for (Unit *n; o; o = n) { n = o->next; o->next = NULL; for (int k = 0; k < dev->nlane; k++) o->at[k] = dev->lane[k].sent; if (!dev->limbo) dev->limbo_tail = &dev->limbo; *dev->limbo_tail = o; dev->limbo_tail = &o->next; } // hàng đợi rỗng: mọi lần dùng đều đã nộp, chậm nhất là lần nộp cuối
    if (dev->limbo) for (int k = 0; k < dev->nlane; k++) lane_seen(dev, &dev->lane[k]);
    for (Unit *u; (u = dev->limbo);) { bool done = true; for (int k = 0; k < dev->nlane; k++) done &= u->at[k] <= dev->lane[k].seen; if (!done) break; dev->limbo = u->next; unit_spare(dev, u); }
}
// Mỗi bản nghỉ vẫn giữ RAM của driver bằng danh sách lớn nhất nó từng ghi (đo trên Mali: vài MB), Reset thường không trả lại. Lúc nạp màn cần cả trăm bản, lúc chơi chỉ cần vài chục:
// số bản nằm không suốt nửa giây là số thừa, hủy dần những bản nguội nhất, mỗi lượt lấy hủy nhiều nhất hai để không khựng. Bản dùng lại cũng trả hết RAM cũ trước khi ghi.
static u64 coarse_ns(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC_COARSE, &t); return (u64)t.tv_sec * 1000000000ull + (u64)t.tv_nsec; }
static void unit_lean(Device *dev) {
    static _Atomic u64 due; Unit *out[2]; int n = 0; u64 t = coarse_ns(); if (t < atomic_load_explicit(&due, memory_order_relaxed)) return;
    LOCK(dev->unit_mu); bool more = false;
    for (int k = 0; k < 4; k++) {
        int extra = (int)MIN(dev->spare_low[k], dev->spare_n[k]) - 2;
        for (; extra > 0 && n < 2; extra--) { Unit **q = &dev->spare[k]; while ((*q)->next) q = &(*q)->next; out[n++] = *q; *q = NULL; dev->spare_n[k]--; dev->spare_low[k]--; dev->nspare--; }
        more |= extra > 0;
    }
    if (!more) { memcpy(dev->spare_low, dev->spare_n, sizeof dev->spare_low); atomic_store_explicit(&due, t + 500000000ull, memory_order_relaxed); }
    UNLOCK(dev->unit_mu); for (int k = 0; k < n; k++) { opt_count(OPT_MEM_LEAN, 1); unit_husk(dev, out[k]); }
}
static Unit *unit_take(Device *dev, u32 lane) {
    VKD; if (!pthread_mutex_trylock(&dev->mu)) { unit_tidy(dev); UNLOCK(dev->mu); } // luồng khác đang nộp thì thôi, không đứng chờ
    if (!opt_on(OPT_MEM_DYNAMIC) && opt_on(OPT_MEM_POOL) && ram_guard(0)) {
        LOCK(dev->unit_mu);
        Unit *old = dev->spare[lane]; dev->spare[lane] = NULL;
        dev->nspare -= dev->spare_n[lane]; dev->spare_low[lane] = dev->spare_n[lane] = 0;
        UNLOCK(dev->unit_mu);
        while (old) { Unit *next = old->next; unit_husk(dev, old); old = next; }
    } else if (!opt_on(OPT_MEM_DYNAMIC) && opt_on(OPT_MEM_LEAN)) unit_lean(dev);
    LOCK(dev->unit_mu); Unit *u = dev->spare[lane]; if (u) { if (opt_on(OPT_MEM_DYNAMIC)) ram_give(Z_UNIT, 1); dev->spare[lane] = u->next; dev->nspare--; dev->spare_n[lane]--; } dev->spare_low[lane] = MIN(dev->spare_low[lane], dev->spare_n[lane]); UNLOCK(dev->unit_mu);
    if (u) { if (!v->vkResetCommandPool(v->h, u->pool, opt_on(OPT_MEM_LEAN) ? VK_COMMAND_POOL_RESET_RELEASE_RESOURCES_BIT : 0)) { atomic_fetch_add(&u->life, 1); opt_count(OPT_MEM_CMD, 1); return u; } unit_husk(dev, u); }
    LOCK(dev->unit_mu); u = dev->husk; if (u) dev->husk = u->next; UNLOCK(dev->unit_mu); if (!u) { if (!(u = calloc(1, sizeof *u))) return NULL; atomic_init(&u->life, 1); }
    u->lane = lane; VkCommandPoolCreateInfo i = VKS(VkCommandPoolCreateInfo, COMMAND_POOL_CREATE_INFO), .queueFamilyIndex = dev->lane[lane].family }; if (v->vkCreateCommandPool(v->h, &i, NULL, &u->pool)) { u->pool = VK_NULL_HANDLE; unit_husk(dev, u); return NULL; }
    VkCommandBufferAllocateInfo a = VKS(VkCommandBufferAllocateInfo, COMMAND_BUFFER_ALLOCATE_INFO), .commandPool = u->pool, .commandBufferCount = 1 }; if (v->vkAllocateCommandBuffers(v->h, &a, &u->cb)) { unit_husk(dev, u); return NULL; } atomic_fetch_add(&u->life, 1);
    return u;
}
static bool hold_add(Hold **h, int *n, int *cap, Hold x) { if (*n == *cap) { int c = *cap ? *cap * 2 : 2; Hold *p = realloc(*h, (size_t)c * sizeof *p); if (!p) return false; *h = p; *cap = c; } (*h)[(*n)++] = x; return true; }
static bool cb_next(List *l) { // command buffer kế tiếp của bản ghi, đã mở. Mỗi bộ cấp chỉ một luồng dùng (luật của Direct3D 12) nên không cần khóa
    VKL; Alloc *a = l->al; Device *dev = l->o.dev; l->cb = VK_NULL_HANDLE; if (a->n >= 64 && a->n == a->cap) { int k = 0; for (int i = 0; i < a->n; i++) if (atomic_load(&a->cb[i].u->life) == a->cb[i].life) a->cb[k++] = a->cb[i]; a->n = k; } // bộ cấp không Reset: bỏ các dòng đã trả
    Unit *u = unit_take(dev, (u32)dev->lane_of[a->type & 3]); if (!u) return false;
    Hold h = { u, atomic_load(&u->life) }; if (!hold_add(&a->cb, &a->n, &a->cap, h)) { if (hold_end(&h)) unit_spare(dev, u); return false; } if (opt_on(OPT_MEM_CMD)) hold_add(&l->mine, &l->nmine, &l->cmine, h);
    l->cb = u->cb; VkCommandBufferBeginInfo b = VKS(VkCommandBufferBeginInfo, COMMAND_BUFFER_BEGIN_INFO) }; return !v->vkBeginCommandBuffer(l->cb, &b);
}
static void cb_fresh(List *l) { // trạng thái Vulkan không đi theo sang command buffer mới: gắn lại hết
    l->bound[0] = l->bound[1] = NULL; l->push_owner = -1; l->dyn_dirty = l->ib_dirty = l->set_dirty[0] = l->set_dirty[1] = l->att_dirty = true; l->vb_lo = 0; l->vb_hi = 32; l->in_pass = false; l->npend = l->nxd = l->ncp = l->nhz = l->ngone = 0; l->bss = l->bds = l->rss = 0; l->bsa = l->bda = 0;
}
static Hole *hole_dead; // bỏ lượt giữ tài nguyên có thể cần dev->mu, mà pump thì đang giữ khóa đó: để dành cho lần mở danh sách kế
static void hole_put(Hole *h) { if (atomic_fetch_sub(&h->refs, 1) == 1) { LOCK(priv_mu); h->next = hole_dead; hole_dead = h; UNLOCK(priv_mu); } }
static void holes_drop(List *l) {
    LOCK(priv_mu); Hole *d = hole_dead; hole_dead = NULL; UNLOCK(priv_mu); for (Hole *n; d; d = n) { n = d->next; com_unhold(d->sig); com_unhold(d->b); if (d->cr) com_unhold(d->cr); free(d); }
    for (Hole *h = l->hole, *n; h; h = n) { n = h->next; hole_put(h); }
    l->hole = NULL; l->hole_tail = &l->hole;
}
static void res_fresh(Res *r) { res_sync(r, false); }
static VkCommandBuffer hole_make(Device *dev, Lane *ln, Hole *h) { // dev->mu đang giữ; mọi phần trước đã nộp
    static struct { VkCommandPool pool; VkCommandBuffer cb; Lane *ln; u64 at, used; Device *dev; } *old; static int nold; VKD; int k = 0; // dùng lại khi GPU đã xong
    if (h->wait) { VkSemaphoreWaitInfo w = VKS(VkSemaphoreWaitInfo, SEMAPHORE_WAIT_INFO), .semaphoreCount = 1, .pSemaphores = &ln->tl, .pValues = &ln->sent }; if (wait_timeline(v, &w)) return VK_NULL_HANDLE; static _Atomic u64 count; if (atomic_fetch_add(&count, 1) == 0) warn("ExecuteIndirect đổi buffer mà tham số do GPU ghi: phải chờ GPU rồi mới ghi được lệnh, đúng nhưng chậm"); }
    lane_seen(dev, ln); while (k < nold && !(old[k].dev == dev && old[k].ln == ln && old[k].at <= ln->seen)) k++;
    u64 now = coarse_ns(); if (opt_on(OPT_MEM_LEAN) && nold > 4 && k < nold - 1 && old[nold - 1].dev == dev && old[nold - 1].at <= old[nold - 1].ln->seen && now - old[nold - 1].used > 1000000000ull) { v->vkDestroyCommandPool(v->h, old[--nold].pool, NULL); opt_count(OPT_MEM_LEAN, 1); } // bản cuối nguội cả giây: thừa
    if (k == nold) {
        void *t = realloc(old, (size_t)(nold + 1) * sizeof *old); if (!t) return VK_NULL_HANDLE;
        old = t; VkCommandPoolCreateInfo pi = VKS(VkCommandPoolCreateInfo, COMMAND_POOL_CREATE_INFO), .queueFamilyIndex = ln->family }; VkCommandPool pool; if (v->vkCreateCommandPool(v->h, &pi, NULL, &pool)) return VK_NULL_HANDLE;
        VkCommandBufferAllocateInfo ai = VKS(VkCommandBufferAllocateInfo, COMMAND_BUFFER_ALLOCATE_INFO), .commandPool = pool, .commandBufferCount = 1 }; VkCommandBuffer cb; if (v->vkAllocateCommandBuffers(v->h, &ai, &cb)) { v->vkDestroyCommandPool(v->h, pool, NULL); return VK_NULL_HANDLE; }
        old[k].pool = pool; old[k].cb = cb; old[k].ln = ln; old[k].dev = dev; nold++;
    } else v->vkResetCommandPool(v->h, old[k].pool, opt_on(OPT_MEM_LEAN) ? VK_COMMAND_POOL_RESET_RELEASE_RESOURCES_BIT : 0);
    old[k].at = ln->sent + 1; old[k].used = now; List *l = malloc(sizeof *l); if (!l) return VK_NULL_HANDLE;
    memcpy(l, &h->s, sizeof *l); l->cb = old[k].cb; VkCommandBufferBeginInfo b = VKS(VkCommandBufferBeginInfo, COMMAND_BUFFER_BEGIN_INFO), .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT }; bool ok = !v->vkBeginCommandBuffer(l->cb, &b);
    if (ok) { full_barrier(v,l->cb); query_resume(l); res_fresh(h->b); res_fresh(h->cr); wide_run(l, h->sig, h->most, h->b, h->off, h->cr, h->coff); outside(l); if (!query_pause(l,false)) ok=false; full_barrier(v, l->cb); ok = !v->vkEndCommandBuffer(l->cb) && ok; }
    VkCommandBuffer cb = l->cb; free(l); return ok ? cb : VK_NULL_HANDLE;
}
static void indirect_wide(List *l, Sig *s, u32 most, Res *b, u64 off, Res *cr, u64 coff) {
    Dev *driver=l->o.dev->d;
    bool gpu_count=opt_on(OPT_GPU_INDIRECT) && b->hp.type==2 && b->map && cr && !cr->map && most==1 &&
        s->kind<=1 && driver->f12.drawIndirectCount && driver->vkCmdDrawIndirectCount && driver->vkCmdDrawIndexedIndirectCount;
    const bool mapped = b->map && (!cr || cr->map || gpu_count);
    VKL; outside(l); Hole *h=calloc(1,sizeof *h);
    if (!h || !query_pause(l,true)) { free(h); l->bad=true; warn("không tách được query"); return; }
    if (!mapped) { // mang tham số về chỗ CPU đọc được
        u64 n = MIN(b->d.w - off, (u64)most * s->stride); Res *t = tmp_get(l, n + 16, 3); if (!t || !t->map) { free(h); l->bad=true; return; }
        mem_barrier(l, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_WRITE_BIT, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_READ_BIT); VkBufferCopy2 r = VKS(VkBufferCopy2, BUFFER_COPY_2), .srcOffset = off, .dstOffset = 16, .size = n }; VkCopyBufferInfo2 i = VKS(VkCopyBufferInfo2, COPY_BUFFER_INFO_2), .srcBuffer = b->buf, .dstBuffer = t->buf, .regionCount = 1, .pRegions = &r }; v->vkCmdCopyBuffer2(l->cb, &i);
        if (cr) { r.srcOffset = coff; r.dstOffset = 0; r.size = 4; i.srcBuffer = cr->buf; v->vkCmdCopyBuffer2(l->cb, &i); cr = t; coff = 0; }
        mem_barrier(l, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_HOST_BIT, VK_ACCESS_2_HOST_READ_BIT); b = t; off = 16; h->wait = true;
    }
    if (l->rss) mem_barrier(l, l->rss, 0, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, 0);
    full_barrier(v, l->cb); if (v->vkEndCommandBuffer(l->cb)) l->bad = true;
    h->before = l->cb; atomic_init(&h->refs, 1); h->sig = s; h->b = b; h->cr = cr; h->most = most; h->off = off; h->coff = coff; atomic_fetch_add(&s->o.ref, 1ull << 32); atomic_fetch_add(&b->o.ref, 1ull << 32); if (cr) atomic_fetch_add(&cr->o.ref, 1ull << 32);
    cb_fresh(l); h->s = *l; h->s.scene = NULL; h->s.tracing = 0; h->s.hole = NULL; h->s.rec = NULL; h->s.dup = 0; *l->hole_tail = h; l->hole_tail = &h->next; if (!cb_next(l)) l->bad = true; else { full_barrier(v,l->cb); query_resume(l); }
}
#include "d3d12_generated.h"
static void indirect(List *l, const u64 *a) {
    VKL; Device *dev = l->o.dev; Sig *s = (Sig *)a[0]; u32 most = (u32)a[1]; Res *b = (Res *)a[2], *cr = (Res *)a[4]; u64 off = a[3], coff = a[5]; u32 need = s->kind == 0 ? 16 : s->kind == 1 ? 20 : 12; bool comp = s->kind == 2;
    if (!most || off >= b->d.w || b->d.w - off < s->off + need) return;
    most = (u32)MIN((u64)most, (b->d.w - off - s->off - need) / s->stride + 1); if (cr && (coff >= cr->d.w || cr->d.w - coff < 4)) return;
    if (s->wide) { if (s->root && l->root[comp] && s->root->d.np != l->root[comp]->d.np) { warn("ExecuteIndirect: root signature đang gắn khác với command signature"); return; } if (!generated_draw(l,s,most,b,off,cr,coff)) indirect_wide(l, s, most, b, off, cr, coff); return; }
    Root *rt = l->root[comp]; bool zero = cr && s->kind != 10 && (comp || !v->f12.drawIndirectCount || !v->vkCmdDrawIndirectCount || !v->vkCmdDrawIndexedIndirectCount || most>v->props.limits.maxDrawIndirectCount || (most>1 && !v->f.multiDrawIndirect)), per = s->npat != 0; if (per && (!s->root || !rt || rt->want != s->root->want || rt->d.np != s->root->d.np)) { warn("ExecuteIndirect: root signature đang gắn khác với command signature"); return; }
    if (per && s->kind == 10) { warn("ExecuteIndirect mesh đổi hằng root: chưa làm"); return; }
    if (zero || per) { // chép tham số ra chỗ tạm bằng compute: lệnh vượt bộ đếm thành lệnh rỗng, hằng root trải riêng cho từng lệnh
        if (most > 65536) { warn("ExecuteIndirect tối đa %u lệnh: chỉ chạy 65536", most); most = 65536; } if ((s->off + need + off) & 3 || !help_open(dev)) return;
        Pso *p = l->pso; if (!p || p->compute != comp || !rt) return;
        outside(l); Res *t = tmp_get(l, (u64)most * need, 1); if (!t) return;
        Help h = { .src = b->va + off, .dst = t->va, .cnt = cr ? cr->va + coff : 0, .n = most, .stride = s->stride / 4, .words = need / 4, .skip = s->off / 4 }; h.root = h.base = h.pat = h.src; u32 ring = 0, step = (u32)align_up(rt->block, 256);
        if (per) {
            u32 np = 0, pat[256][3]; for (u32 k = 0; k < s->npat; k++) { const RsParam *q = &rt->d.p[s->pat[k][1]]; pat[np][0] = s->pat[k][0]; pat[np][1] = q->at / 4 + s->pat[k][2]; pat[np++][2] = s->pat[k][3]; }
            ring = ring_get(l, step * most); Res *up = tmp_get(l, 8192, 2); if (ring == ~0u || !up || !up->map) return;
            memcpy(up->map, pat, np * 12); memcpy((u8 *)up->map + 4096, l->over[comp], rt->block); memcpy((u8 *)up->map + 4092, &most, 4); if (!cr) h.cnt = up->va + 4092; h.root = dev->ring->va + ring; h.base = up->va + 4096; h.pat = up->va; h.step = step / 4; h.rwords = rt->block / 4; h.npat = np;
        }
        help_run(l, &h, most, VK_PIPELINE_STAGE_2_DRAW_INDIRECT_BIT | VK_PIPELINE_STAGE_2_ALL_GRAPHICS_BIT | VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, VK_ACCESS_2_INDIRECT_COMMAND_READ_BIT | VK_ACCESS_2_UNIFORM_READ_BIT);
        if (comp ? !prep_dispatch(l) : !prep_draw(l, s->kind == 1)) return;
        if (!per && !comp) { cr = NULL; b = t; off = 0; u32 st = need, one = v->f.multiDrawIndirect ? MIN(most, v->props.limits.maxDrawIndirectCount) : 1; for (u32 k = 0; k < most; k += one) { u32 n = MIN(one, most - k); if (s->kind) v->vkCmdDrawIndexedIndirect(l->cb, b->buf, (u64)k * st, n, st); else v->vkCmdDrawIndirect(l->cb, b->buf, (u64)k * st, n, st); } return; }
        for (u32 k = 0; k < most; k++) { if (per) bind_static(l, comp, ring + k * step); if (comp) v->vkCmdDispatchIndirect(l->cb, t->buf, (u64)k * need); else if (s->kind) v->vkCmdDrawIndexedIndirect(l->cb, t->buf, (u64)k * need, 1, need); else v->vkCmdDrawIndirect(l->cb, t->buf, (u64)k * need, 1, need); }
        if (per) l->over_dirty[comp] = true; // Windows trả các hằng về giá trị trước lệnh; khối cũ đã bị thay nên gắn lại
        return;
    }
    off += s->off;
    if (comp) { if (!prep_dispatch(l)) return; for (u32 k = 0; k < most; k++) v->vkCmdDispatchIndirect(l->cb, b->buf, off + (u64)k * s->stride); return; }
    if (!prep_draw(l, s->kind == 1)) return;
    if (s->kind == 10) { if (cr && dev->mesh_count) dev->mesh_count(l->cb, b->buf, off, cr->buf, coff, most, s->stride); else dev->mesh_indirect(l->cb, b->buf, off, most, s->stride); return; }
    if (cr) { if (s->kind) v->vkCmdDrawIndexedIndirectCount(l->cb, b->buf, off, cr->buf, coff, most, s->stride); else v->vkCmdDrawIndirectCount(l->cb, b->buf, off, cr->buf, coff, most, s->stride); return; }
    u32 step = v->f.multiDrawIndirect ? MIN(most, v->props.limits.maxDrawIndirectCount) : 1; for (u32 k = 0; k < most; k += step) { u32 n = MIN(step, most - k); if (s->kind) v->vkCmdDrawIndexedIndirect(l->cb, b->buf, off + (u64)k * s->stride, n, s->stride); else v->vkCmdDrawIndirect(l->cb, b->buf, off + (u64)k * s->stride, n, s->stride); }
}
static void push_set(List *l, int k, u32 at, const void *p, u32 n) { // at: byte trong khối push constant
    u8 *to = (u8 *)l->push[k] + at; if (l->push_owner == k && !memcmp(to, p, n) && opt_on(OPT_GPU_DEDUP)) { l->dup++; return; }
    memcpy(to, p, n); l->push_lo[k] = MIN(l->push_lo[k], at); l->push_hi[k] = MAX(l->push_hi[k], at + n); l->push_dirty[k] = true;
}
static void set_vb(List *l, Vb *x, u64 va, u32 size, u32 stride) { u64 off = 0; Res *r = va_find(l->o.dev, va, &off); *x = (Vb){ r ? (u64)r->buf : 0, off, r ? (u32)MIN((u64)size, r->size - off) : 0, stride, r != NULL }; }
static u32 ia_primitives(u32 topo, u32 n) {
    switch (topo) {
    case 1: return n;
    case 2: return n / 2;
    case 3: return n ? n - 1 : 0;
    case 4: return n / 3;
    case 5: return n > 2 ? n - 2 : 0;
    case 10: return n / 4;
    case 11: return n > 3 ? n - 3 : 0;
    case 12: return n / 6;
    case 13: return n >= 6 ? n / 2 - 2 : 0;
    default: return topo >= 33 && topo <= 64 ? n / (topo - 32) : 0;
    }
}
static void count_dispatch(List *l, u64 x, u64 y, u64 z) {
    if (!l->cond) for (u32 k = 0; k < l->nstats; k++) l->soft_stat[k].value[10] += x * y * z * l->pso->threads;
}
static SceneImage scene_target12(const Desc *view, SceneDraw *d) {
    const Res *r = view->res;
    if (!view->h || !r) return (SceneImage){0};
    if (r->d.dim != 3 || r->d.samples != 1 || r->d.mips != 1 || r->d.layers != 1 ||
        r->heap || r->tiles) d->flags |= SC_UNSAFE;
    return (SceneImage){r->serial,view->mip,view->layer,view->off,view->size};
}

static SceneState *scene_state12(SceneList *s) {
    SceneLog *g = &s->log;
    if (g->n >= SCENE_LIMIT || g->n > s->cap) { g->error = "thiếu trạng thái draw"; return NULL; }
    if (g->n == s->cap) {
        int cap = s->cap ? 2*s->cap : 16;
        SceneState *a = realloc(s->state,cap*sizeof *a);
        if (!a) { g->error = "hết bộ nhớ ghi draw"; return NULL; }
        s->state = a; s->cap = cap;
    }
    return &s->state[g->n];
}

static void scene_dispatch12(List *l, const u64 *args) {
    SceneList *s = l->scene;
    SceneLog *g = &s->log;
    if (g->error) return;
    Root *r = l->root[1];
    DHeap *heap = l->heap[0];
    if (s->fallback || g->n == SCENE_LIMIT || s->uav || s->readback || s->copy_src || l->cond || l->asking ||
        !l->pso->tx || args[2] != 1 || !heap || r->d.np != 1 || r->d.nr != 2 ||
        r->d.p[0].type || r->d.p[0].push >= sizeof l->push[1]) {
        g->error = "dispatch chưa xác minh"; return;
    }
    for (u32 j = 0; j < 2; j++) {
        const RsRange *a = &r->d.r[j];
        if (a->type != j || a->n != 1 || a->off != j || a->base || a->space) {
            g->error = "bảng compute khác t0/u0"; return;
        }
    }
    u32 at = l->push[1][r->d.p[0].push/4];
    if ((u64)at+2 > heap->d.n) { g->error = "compute ngoài heap"; return; }
    SceneState *t = scene_state12(s);
    if (!t) return;
    *t = (SceneState){ .pso=l->pso, .root=r, .heap={heap,NULL}, .args={args[0],args[1],1,0} };
    s->slots[g->n][0] = &heap->at[at]; s->uav = &heap->at[at+1];
    scene_add(g,(SceneDraw){.flags=SC_COMPUTE,.count=1,.shader=SC_DIMENSIONS|SC_LOAD,
        .pipeline=(u32)l->pso->pp->key.a,.vertices=args[0],.instances=args[1]});
}

static void scene_draw12(List *l, const u64 *args, bool indexed) {
    SceneList *s = l->scene;
    s->counts.draws++;
    SceneLog *g = &s->log;
    if (g->error) return;
    if (s->readback) { g->error = "đọc lại trước cuối khung"; return; }
    if (g->n == SCENE_LIMIT) { g->error = "quá nhiều draw"; return; }
    if (l->nrt > SCENE_EXTRA+1) { g->error = "quá giới hạn MRT"; return; }
    if (l->nvp != 1 || l->nsc != 1 || l->root[0]->nspill || l->pso->so ||
        l->nrt != l->pso->nrt || l->nso || l->asking || l->pso->uav) s->fallback = "trạng thái draw chưa hỗ trợ";
    if (!s->fallback) {
        SceneState *t = scene_state12(s);
        if (!t) return;
        *t = (SceneState){ .rt = l->nrt ? l->rt[0] : (Desc){0}, .ds = l->ds,
            .pso = l->pso, .root = l->root[0], .heap = {l->heap[0],l->heap[1]},
            .vp = l->vp[0], .sc = l->sc[0], .topo = l->topo, .sref = l->sref,
            .zmin = l->zmin, .zmax = l->zmax };
        for (u32 j = 1; j < l->nrt; j++) t->extra[j-1] = l->rt[j];
        memcpy(t->push,l->push[0],sizeof t->push);
        memcpy(t->blend,l->blend,sizeof t->blend);
        memcpy(t->vb,l->vb,sizeof t->vb);
        t->ib = l->ib; t->ib_type = l->ib_type; t->indexed = indexed;
        for (int j = 0; j < (indexed ? 5 : 4); j++) t->args[j] = args[j];
    }
    SceneDraw d = {0};
    if (l->nrt) d.color = scene_target12(&l->rt[0],&d);
    d.depth = scene_target12(&l->ds,&d);
    for (u32 j = 1; j < l->nrt; j++) d.extra[d.n_extra++] = scene_target12(&l->rt[j],&d);
    if (l->pso->uav || l->cond || l->nso || l->asking) d.flags |= SC_UNSAFE;
    d.flags |= l->pso->projection;
    if (s->copy_src && g->n == s->copy_before) {
        d.copy_src = s->copy_src->serial; d.copy_dst = s->copy_dst->serial;
        d.copy_x = s->from.left; d.copy_y = s->from.top;
        d.copy_to_x = s->to.left; d.copy_to_y = s->to.top;
        d.copy_w = s->from.right-s->from.left; d.copy_h = s->from.bottom-s->from.top;
    }
    d.shader = l->pso->reads;
    d.pipeline = (u32)l->pso->pp->key.a;
    d.vertices = args[0]; d.instances = args[1];
    d.first_vertex = args[2]; d.first_instance = args[indexed ? 4 : 3];
    d.indexed = indexed; d.base_vertex = indexed ? args[3] : 0; d.topology = l->topo;
    if (l->nsc == 1) { d.clip_w = l->sc[0].extent.width; d.clip_h = l->sc[0].extent.height; }
    if (l->pso->alpha) d.flags |= SC_BLEND;
    if (l->nvp == 1 && !l->vp[0].x && !l->vp[0].y &&
        l->vp[0].width == d.color.w && l->vp[0].height == d.color.h) d.flags |= SC_FULL;
    // Chỉ giữ vị trí ô. Game có thể điền descriptor sau Close.
    Root *root = l->root[0];
    DHeap *heap = l->heap[0];
    if (root) for (u32 i = 0; i < root->d.np; i++) {
        const RsParam *p = &root->d.p[i];
        if (p->type) continue;
        for (u32 j = 0; j < p->nr; j++) {
            const RsRange *r = &root->d.r[p->r0+j];
            if (r->type == 3 || r->type == 2) continue;
            if (r->type || !heap || p->push >= sizeof l->push[0] || r->n > SCENE_INPUTS-d.count) {
                g->error = "UAV hoặc bảng SRV chưa biết"; return;
            }
            u64 at = (u64)l->push[0][p->push/4] + r->off;
            if (at + r->n > heap->d.n) { g->error = "SRV ngoài heap"; return; }
            for (u32 k = 0; k < r->n; k++) s->slots[g->n][d.count++] = &heap->at[at+k];
        }
    }
    scene_add(g,d);
}

static void scene_submit12(SceneLog *g, const List *l) {
    const SceneList *s = l->scene;
    if (!s || l->hole) { g->error = "thiếu danh sách hoặc indirect"; return; }
    if (s->log.error) { g->error = s->log.error; return; }
    if (s->copy_src && s->copy_before >= s->log.n) { g->error = "copy sau lượt cuối"; return; }
    for (int i = 0; i < s->log.n; i++) {
        SceneDraw d = s->log.draws[i];
        if (d.flags == SC_COMPUTE) {
            const Desc *v = s->uav;
            if (!v || v->kind != D_IMAGE || v->type != VK_DESCRIPTOR_TYPE_STORAGE_IMAGE ||
                !v->h || !v->off || !v->size) { g->error = "UAV chưa rõ thế hệ"; return; }
            d.color = (SceneImage){v->off,0,0,(u32)v->size,v->size >> 32};
        }
        for (u32 j = 0; j < d.count; j++) {
            const Desc *v = s->slots[i][j];
            if (v->kind != D_IMAGE || v->type != VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE ||
                !v->h || !v->off || !v->size) { g->error = "SRV chưa rõ thế hệ"; return; }
            d.input[j] = (SceneImage){v->off,0,0,(u32)v->size,v->size >> 32};
        }
        scene_classify(&d);
        scene_add(g,d);
    }
}

static void count_draw(List *l, const u64 *args, bool indexed) {
    if (!l->observing || l->cond) return;
    if (l->tracing) scene_draw12(l,args,indexed);
    if (!l->nstats) return;
    u32 n = args[0]; u64 instances = args[1];
    const u64 prim = ia_primitives(l->topo, n) * instances;
    for (u32 k = 0; k < l->nstats; k++) {
        u64 *v = l->soft_stat[k].value;
        v[0] += n * instances;
        v[1] += prim;
        v[2] += n * instances;
        if (!(l->pso->stages & VK_SHADER_STAGE_TESSELLATION_CONTROL_BIT)) {
            if (l->pso->stages & VK_SHADER_STAGE_GEOMETRY_BIT) v[3] += prim;
            else if (!l->pso->discard) v[5] += prim;
        }
    }
}
static void exec(List *l, int op, const u64 *a, const void *data, u32 n) {
    VKL;
    switch (op) {
    case C_PSO: if (l->pso == (Pso *)a[0]) l->dup++; l->pso = (Pso *)a[0]; break;
    case C_TOPO: if (l->topo != (u32)a[0]) { l->topo = (u32)a[0]; l->dyn_dirty = true; } break;
    case C_VB: { const struct { u64 at; u32 size, stride; } *w = data; u32 at = (u32)a[0], k = (u32)a[1]; if (opt_on(OPT_GPU_DEDUP)) { if (w && !memcmp(&l->vraw[at], w, k * sizeof *w)) { l->dup++; break; } if (w) memcpy(&l->vraw[at], w, k * sizeof *w); else memset(&l->vraw[at], 0, k * sizeof *w); }
        for (u32 i = 0; i < k; i++) { if (w) set_vb(l, &l->vb[at + i], w[i].at, w[i].size, w[i].stride); else memset(&l->vb[at + i], 0, sizeof(Vb)); } l->vb_lo = MIN(l->vb_lo, at); l->vb_hi = MAX(l->vb_hi, at + k); break; }
    case C_IB: if (opt_on(OPT_GPU_DEDUP) && l->iraw.at && l->iraw.at == a[0] && l->iraw.size == (u32)a[1] && l->iraw.fmt == (u32)a[2]) { l->dup++; break; } l->iraw.at = a[0]; l->iraw.size = (u32)a[1]; l->iraw.fmt = (u32)a[2]; set_vb(l, &l->ib, a[0], (u32)a[1], 0); l->ib_type = a[2] == 57 ? VK_INDEX_TYPE_UINT16 : VK_INDEX_TYPE_UINT32; l->ib_dirty = true; break;
    case C_ROOT: { int k = (int)a[0]; if (l->root[k] == (Root *)a[1]) { l->dup++; break; } l->root[k] = (Root *)a[1]; memset(l->push[k], 0, sizeof l->push[k]); l->push_lo[k] = 0; l->push_hi[k] = l->root[k]->push_size; l->push_dirty[k] = l->set_dirty[k] = l->over_dirty[k] = true; memset(l->over[k], 0, l->root[k]->block); break; }
    case C_TABLE: case C_ADDR: case C_CONST: {
        int k = (int)a[0]; Root *r = l->root[k]; u32 i = (u32)a[1]; if (!r || i >= r->d.np) { warn("tham số root %u không có", i); break; } const RsParam *p = &r->d.p[i];
        if (op == C_TABLE && !p->type) { u32 ix = 0; bool samp = p->nr && r->d.r[p->r0].type == 3; DHeap *h = l->heap[samp]; if (h && a[2] >= (u64)h->at && a[2] < (u64)(h->at + h->d.n)) {
            ix = (u32)((a[2] - (u64)h->at) / sizeof(Desc));
            if (h->image_ids && opt_on(OPT_MEM_STALE)) detail_table(h, ix, &r->d, p);
            if (h->image_ids && opt_on(OPT_MEM_VRAM_LOG)) vram_table(h, ix, &r->d, p);
        } else warn("bảng descriptor nằm ngoài heap đang gắn"); push_set(l, k, p->push, &ix, 4); }
        else if (op == C_ADDR && p->type >= 2) push_set(l, k, p->push, &a[2], 8);
        else if (op == C_CONST && p->type == 1 && a[2] <= p->n && n / 4 <= p->n - a[2]) { if (p->spill) { u8 *to = (u8 *)l->over[k] + p->at + 4 * a[2]; if (!opt_on(OPT_GPU_DEDUP) || l->over_dirty[k] || memcmp(to, data, n)) { memcpy(to, data, n); l->over_dirty[k] = true; } else l->dup++; } else push_set(l, k, p->push + 4 * (u32)a[2], data, n); }
        else warn("đặt tham số root %u sai loại hoặc quá cỡ", i);
        break;
    }
    case C_DRAW: if (a[0] && a[1] && prep_draw(l, false)) { count_draw(l, a, false); v->vkCmdDraw(l->cb, (u32)a[0], (u32)a[1], (u32)a[2], (u32)a[3]); } break;
    case C_DRAWI: if (a[0] && a[1] && prep_draw(l, true)) { count_draw(l, a, true); v->vkCmdDrawIndexed(l->cb, (u32)a[0], (u32)a[1], (u32)a[2], (i32)a[3], (u32)a[4]); } break;
    case C_DISPATCH: { MARK("tinh", 0, 0); const u32 *m = v->props.limits.maxComputeWorkGroupCount; if (a[0] && a[1] && a[2] && a[0] <= m[0] && a[1] <= m[1] && a[2] <= m[2] && prep_dispatch(l)) {
        if (l->scene) scene_dispatch12(l,a);
        count_dispatch(l, a[0], a[1], a[2]);
        v->vkCmdDispatch(l->cb, (u32)a[0], (u32)a[1], (u32)a[2]); } break; }
    case C_INDIRECT: if (l->scene) l->scene->log.error = "indirect"; indirect(l, a); break;
    case C_MESH: if (l->scene) l->scene->log.error = "mesh"; if (a[0] && a[1] && a[2] && l->pso && l->pso->mesh && prep_draw(l, false)) l->o.dev->mesh_draw(l->cb, (u32)a[0], (u32)a[1], (u32)a[2]); break;
    case C_HEAPS: if (l->heap[0] == (DHeap *)a[0] && l->heap[1] == (DHeap *)a[1] && opt_on(OPT_GPU_DEDUP)) { l->dup++; break; } l->heap[0] = (DHeap *)a[0]; l->heap[1] = (DHeap *)a[1]; l->set_dirty[0] = l->set_dirty[1] = true; break;
    case C_BLEND: memcpy(l->blend, data, 16); l->dyn_dirty = true; break;
    case C_SREF: l->sref = (u32)a[0]; l->sback = (u32)a[1]; l->dyn_dirty = true; break;
    case C_BOUNDS: memcpy(&l->zmin, &a[0], 4); memcpy(&l->zmax, &a[1], 4); l->dyn_dirty = true; break;
    }
}
// ---- đếm điểm che khuất ngay trong pass (gpu.hoi) ----
// Vulkan bắt một query mở và đóng trong cùng một pass, hoặc cả hai ở ngoài; lại chỉ cho đặt lại ô query ở ngoài pass. Làm thẳng tay thì mỗi query cắt pass hai lần, GPU theo ô phải ghi ra và nạp lại cả
// đích. Nên: giữ các lệnh từ BeginQuery lại, tới EndQuery mới biết chúng có nằm gọn trong một pass không. Gọn thì mở query trong pass, việc đặt lại dồn về front. Không gọn thì làm như cũ.
static bool ask_seen(List *l, QHeap *q, u32 at, u32 n) { for (int k = 0; k < l->nseen; k++) if (l->seen[k].q == q && at < l->seen[k].at + l->seen[k].n && l->seen[k].at < at + n) return true; return false; }
static bool ask_note(List *l, QHeap *q, u32 at, u32 n, bool front) { // false: hết chỗ ghi, từ đây không dồn được nữa
    if (l->ask_off) return false;
    if (l->nseen && l->seen[l->nseen - 1].q == q && l->seen[l->nseen - 1].front == front && l->seen[l->nseen - 1].at + l->seen[l->nseen - 1].n == at) { l->seen[l->nseen - 1].n += n; return true; }
    if (l->nseen == (int)COUNT(l->seen)) { l->ask_off = true; return false; }
    l->seen[l->nseen].q = q; l->seen[l->nseen].at = at; l->seen[l->nseen].n = n; l->seen[l->nseen++].front = front; return true;
}
static void ask_play(List *l, Rec *r) { for (Rec *n; r; r = n) { n = r->next; exec(l, r->op, r->a, r->n ? r->data : NULL, r->n); free(r); } }
static Rec *ask_take(List *l) { Rec *r = l->rec; l->rec = NULL; l->rec_tail = &l->rec; l->ask = NULL; return r; }
static void ask_cut_at(List *l, int line) { // có việc không nằm trong pass được: mở query ở ngoài
    MARK("hoi ngoai", line, l->nseen); VKL; QHeap *q = l->ask; Rec *r = ask_take(l); ask_note(l, q, l->ask_at, 1, false); outside_at(l, __LINE__, CUT_QUERY); if (l->asking>=COUNT(l->active)) { l->bad=true; ask_play(l,r); return; }
    l->active[l->asking++]=(ActiveQuery){q,l->ask_at,!l->ask_exact,NULL}; v->vkCmdResetQueryPool(l->cb, q->pool, l->ask_at, 1); v->vkCmdBeginQuery(l->cb, q->pool, l->ask_at, l->ask_exact ? VK_QUERY_CONTROL_PRECISE_BIT : 0); ask_play(l, r);
}
#define ask_cut(l) ask_cut_at(l, __LINE__)
static bool ask_end(List *l) { // false: đã mở ở ngoài, đóng như cũ
    VKL; Pso *p = l->pso, *use = NULL; bool one = !l->nso; for (Rec *r = l->rec; r; r = r->next) { if (r->op == C_PSO) p = (Pso *)r->a[0]; else if ((r->op == C_DRAW || r->op == C_DRAWI || r->op == C_MESH) && p && !p->compute) { if (use && (use->nrt != p->nrt || use->depth != p->depth)) one = false; use = p; } }
    if (!use && !l->in_pass) one = false;
    if (!one || !ask_note(l, l->ask, l->ask_at, 1, true)) { ask_cut(l); return false; }
    QHeap *q = l->ask; Rec *r = ask_take(l); if (use) begin_pass(l, use->nrt, use->depth);
    v->vkCmdBeginQuery(l->cb, q->pool, l->ask_at, l->ask_exact ? VK_QUERY_CONTROL_PRECISE_BIT : 0); ask_play(l, r); v->vkCmdEndQuery(l->cb, q->pool, l->ask_at); opt_count(OPT_GPU_ASK, 1); return true;
}
static void ask_front(List *l) { // lúc đóng danh sách
    VKL; l->front = VK_NULL_HANDLE; int k = 0; while (k < l->nseen && !l->seen[k].front) k++; if (k == l->nseen) return;
    VkCommandBuffer main = l->cb; if (cb_next(l)) { for (; k < l->nseen; k++) if (l->seen[k].front) v->vkCmdResetQueryPool(l->cb, l->seen[k].q->pool, l->seen[k].at, l->seen[k].n); if (v->vkEndCommandBuffer(l->cb)) l->bad = true; l->front = l->cb; } else l->bad = true; l->cb = main;
}
static void set_targets(List *l, u32 n, const Desc *rt, Desc ds);
// STORE đã chốt khi mở pass. Giữ các draw liên tiếp và một lần đổi đích để nhìn trước.
static void tile_flush(List *l, Res *kill, u64 view, u32 aspect) {
    l->joinable = false;
    if (l->tile && kill && kill->own && !l->cond && (!view || l->change)) {
        l->kill = kill; l->kill_view = view; l->kill_aspect = aspect;
    }
    // Viewport cố định trong nhóm. Mỗi lần vẽ giữ riêng các scissor lúc ghi.
    VkRect2D last[16]; u32 ns = l->nsc; const bool plan = l->area;
    if (plan) {
        memcpy(last, l->sc, sizeof last);
        const Pso *p = l->pso;
        bool tri = p && p->solid && !p->mesh && p->topo_type == 3 && (l->topo == 4 || l->topo == 5) &&
            !(p->stages & (VK_SHADER_STAGE_GEOMETRY_BIT | VK_SHADER_STAGE_TESSELLATION_EVALUATION_BIT));
        for (u32 k = 0; k < l->ndraw; k++)
            area_add(&l->planned, l->vp, (int)l->nvp, l->clips[k].sc, (int)l->clips[k].n, true, tri);
    }
    for (u32 k = 0; k < l->ndraw; k++) {
        if (plan) {
            l->nsc = l->clips[k].n; memcpy(l->sc, l->clips[k].sc, sizeof last); l->dyn_dirty = true;
        }
        exec(l, l->draws[k].op, l->draws[k].a, NULL, 0);
    }
    if (plan) {
        l->nsc = ns; memcpy(l->sc, last, sizeof last); l->dyn_dirty = true;
        l->planned = (DrawArea){ 0 };
    }
    l->ndraw = 0; l->kill = NULL;
    if (l->change) { l->change = false; set_targets(l, l->next_n, l->next_rt, l->next_ds); }
}
// Lệnh sai: runtime của Windows nhớ lỗi đầu tiên rồi trả ở Close
static void list_fault(List *l, u32 e) { if (!l->err) l->err = e; l->bad = true; }
static void cmd_(List *l, int op, const u64 *a, int na, const void *data, u32 n) {
    if (!l->open) { warn("ghi lệnh vào danh sách đã đóng"); return; }
    if (l->type >= 2 && (op == C_DRAW || op == C_DRAWI || op == C_MESH || (l->type == 3 && (op == C_DISPATCH || op == C_INDIRECT)))) { list_fault(l, E_FAIL); return; } // danh sách compute không vẽ, danh sách chép thì chỉ chép
    u64 w[8] = { 0 }; memcpy(w, a, (size_t)na * 8);
    if (l->ask && (op == C_DISPATCH || op == C_INDIRECT)) ask_cut(l);
    if (!l->bundle && !l->ask) {
        if (op == C_DISPATCH || op == C_INDIRECT || op == C_MESH) l->joinable = false;
        if (l->tile || l->area || l->joinable || l->ndraw || l->defer_draw) {
            if (l->change) tile_flush(l, NULL, 0, 0);
            if ((op == C_DRAW || op == C_DRAWI) && (!l->in_pass || l->defer_draw) && !l->asking && !l->cond && !l->nso && l->ndraw < COUNT(l->draws)) {
                if (l->area) {
                    l->clips[l->ndraw].n = l->nsc;
                    memcpy(l->clips[l->ndraw].sc, l->sc, sizeof l->sc);
                }
                l->draws[l->ndraw].op = op; memcpy(l->draws[l->ndraw++].a, w, sizeof w); return;
            }
            if (l->ndraw) tile_flush(l, NULL, 0, 0);
            if (op == C_DRAW || op == C_DRAWI) l->joinable = false;
        }
        exec(l, op, w, data, n); return;
    }
    Rec *r = malloc(sizeof *r + n); if (!r) { l->bad = true; return; } r->next = NULL; r->op = op; memcpy(r->a, w, 64); r->n = n; if (n) memcpy(r->data, data, n); *l->rec_tail = r; l->rec_tail = &r->next;
}
#define CMD(l, op, data, n, ...) cmd_(l, op, (u64[]){ __VA_ARGS__ }, COUNT(((u64[]){ __VA_ARGS__ })), data, n)
#define L P(List, 0)
#define STATE_START if (!L->open || L->bundle) { if (L->open) list_fault(L, E_FAIL); else L->bad = true; return 0; } if (L->ask) ask_cut(L);
#define DIRECT_START STATE_START L->joinable = false;
#define DIRECT_FLUSH DIRECT_START if (L->ndraw) tile_flush(L, NULL, 0, 0);
#define DIRECT DIRECT_FLUSH if (L->scene) L->scene->fallback = "lệnh ngoài bản ghi vẽ";
F(cl_SetPipelineState) { Pso *p = as(P(void, 1), K_PSO); if (p) CMD(L, C_PSO, NULL, 0, (u64)p); return 0; }
F(cl_IASetPrimitiveTopology) { CMD(L, C_TOPO, NULL, 0, U32(1)); return 0; }
F(cl_IASetVertexBuffers) { u32 at = U32(1), n = U32(2); if (at < 32 && n <= 32 - at && n) CMD(L, C_VB, P(void, 3), P(void, 3) ? n * 16 : 0, at, n); return 0; }
F(cl_IASetIndexBuffer) { const struct { u64 at; u32 size, fmt; } *w = P(void, 1); if (w) CMD(L, C_IB, NULL, 0, w->at, w->size, w->fmt); else CMD(L, C_IB, NULL, 0, 0, 0, 0); return 0; }
F(cl_SetComputeRootSignature) { Root *r = as(P(void, 1), K_ROOT); if (r) CMD(L, C_ROOT, NULL, 0, 1, (u64)r); return 0; }
F(cl_SetGraphicsRootSignature) { Root *r = as(P(void, 1), K_ROOT); if (r) CMD(L, C_ROOT, NULL, 0, 0, (u64)r); return 0; }
F(cl_SetComputeRootDescriptorTable) { CMD(L, C_TABLE, NULL, 0, 1, U32(1), arg(c, 2)); return 0; }
F(cl_SetGraphicsRootDescriptorTable) { CMD(L, C_TABLE, NULL, 0, 0, U32(1), arg(c, 2)); return 0; }
F(cl_SetComputeRoot32BitConstant) { u32 x = U32(2); CMD(L, C_CONST, &x, 4, 1, U32(1), U32(3)); return 0; }
F(cl_SetGraphicsRoot32BitConstant) { u32 x = U32(2); CMD(L, C_CONST, &x, 4, 0, U32(1), U32(3)); return 0; }
F(cl_SetComputeRoot32BitConstants) { if (U32(2) <= 64 && P(void, 3)) CMD(L, C_CONST, P(void, 3), U32(2) * 4, 1, U32(1), U32(4)); return 0; }
F(cl_SetGraphicsRoot32BitConstants) { if (U32(2) <= 64 && P(void, 3)) CMD(L, C_CONST, P(void, 3), U32(2) * 4, 0, U32(1), U32(4)); return 0; }
F(cl_SetComputeRootAddress) { CMD(L, C_ADDR, NULL, 0, 1, U32(1), arg(c, 2)); return 0; }
F(cl_SetGraphicsRootAddress) { CMD(L, C_ADDR, NULL, 0, 0, U32(1), arg(c, 2)); return 0; }
F(cl_DrawInstanced) { CMD(L, C_DRAW, NULL, 0, U32(1), U32(2), U32(3), U32(4)); return 0; }
F(cl_DrawIndexedInstanced) { CMD(L, C_DRAWI, NULL, 0, U32(1), U32(2), U32(3), (u64)I32(4), U32(5)); return 0; }
F(cl_Dispatch) { CMD(L, C_DISPATCH, NULL, 0, U32(1), U32(2), U32(3)); return 0; }
F(cl_ExecuteIndirect) { Sig *s = as(P(void, 1), K_SIG); Res *b = ready_res(P(void, 3)), *n = ready_res(P(void, 5)); if (s && b && b->buf && (!n || n->buf)) CMD(L, C_INDIRECT, NULL, 0, (u64)s, U32(2), (u64)b, arg(c, 4), (u64)n, arg(c, 6)); return 0; }
F(cl_SetDescriptorHeaps) { u64 h[2] = { 0, 0 }; void **p = P(void *, 2); for (u32 k = 0; p && k < U32(1) && k < 2; k++) { DHeap *x = as(p[k], K_DHEAP); if (x && x->pool) h[x->d.type == 1] = (u64)x; } CMD(L, C_HEAPS, NULL, 0, h[0], h[1]); return 0; }
F(cl_OMSetBlendFactor) { static const float one[4] = { 1, 1, 1, 1 }; CMD(L, C_BLEND, P(void, 1) ? P(void, 1) : one, 16, 0); return 0; }
F(cl_OMSetStencilRef) { CMD(L, C_SREF, NULL, 0, U32(1), U32(1)); return 0; }
F(cl_OMSetFrontAndBackStencilRef) { CMD(L, C_SREF, NULL, 0, U32(1), U32(2)); return 0; }
F(cl_OMSetDepthBounds) { float a = argf(c, 1), b = argf(c, 2); u64 x = 0, y = 0; memcpy(&x, &a, 4); memcpy(&y, &b, 4); CMD(L, C_BOUNDS, NULL, 0, x, y); return 0; }
F(cl_ExecuteBundle) { DIRECT; List *b = as(P(void, 1), K_LIST); if (!b || !b->bundle || b->open) return 0; for (Rec *r = b->rec; r; r = r->next) exec(L, r->op, r->a, r->n ? r->data : NULL, r->n); return 0; }
F(cl_RSSetViewports) { STATE_START if (L->ndraw) tile_flush(L, NULL, 0, 0); u32 n = MIN(U32(1), 16u); if (!P(void, 2)) return 0; if (n == L->nvp && !memcmp(L->vp, P(void, 2), n * sizeof(VkViewport)) && opt_on(OPT_GPU_DEDUP)) { L->dup++; return 0; } memcpy(L->vp, P(void, 2), n * sizeof(VkViewport)); L->nvp = n; L->dyn_dirty = true; return 0; }
F(cl_RSSetScissorRects) { STATE_START if (L->ndraw && (!L->area || L->change)) tile_flush(L, NULL, 0, 0); u32 n = MIN(U32(1), 16u); const Rect *r = P(Rect, 2); if (!r) return 0; bool same = n == L->nsc && opt_on(OPT_GPU_DEDUP); for (u32 k = 0; k < n; k++) { i32 x = MAX(r[k].l, 0), y = MAX(r[k].t, 0); VkRect2D q = { { x, y }, { r[k].r > x ? (u32)(r[k].r - x) : 0, r[k].b > y ? (u32)(r[k].b - y) : 0 } }; same = same && !memcmp(&q, &L->sc[k], sizeof q); L->sc[k] = q; } if (same) { L->dup++; return 0; } L->nsc = n; L->dyn_dirty = true; return 0; }
static Desc target_at(u64 h) { Desc d = { 0 }; if (h && !(h & 63)) d = *(Desc *)h; if (d.kind != D_RTV && d.kind != D_DSV) memset(&d, 0, sizeof d); return d; }
static void set_targets(List *l, u32 n, const Desc *rt, Desc ds) {
    if (ds.kind != D_DSV) memset(&ds, 0, sizeof ds);
    bool same = n == l->nrt && ds.h == l->ds.h; for (u32 k = 0; k < n && same; k++) same = rt[k].h == l->rt[k].h; if (same) return;
    end_pass_at(l, __LINE__, CUT_TARGET); for (u32 k = 0; k < n; k++) { l->rt[k] = rt[k]; if (rt[k].kind != D_RTV) memset(&l->rt[k], 0, sizeof(Desc)); } l->nrt = n; l->ds = ds;
}
F(cl_OMSetRenderTargets) { STATE_START; u32 n = MIN(U32(1), 8u); u64 *h = P(u64, 2), *z = P(u64, 4); Desc rt[8] = { 0 }; if (!h) n = 0; for (u32 k = 0; k < n; k++) rt[k] = target_at(U32(3) ? h[0] + k * sizeof(Desc) : h[k]);
    List *l = L; Desc ds = z ? target_at(*z) : (Desc){ 0 };
    if (l->ndraw && l->change) tile_flush(l, NULL, 0, 0);
    if (l->ndraw) {
        bool same = n == l->nrt && ds.h == l->ds.h;
        for (u32 k = 0; same && k < n; k++) same = rt[k].h == l->rt[k].h;
        if (!same) { l->change = true; l->next_n = n; l->next_ds = ds; memcpy(l->next_rt, rt, sizeof rt); }
    } else set_targets(l, n, rt, ds);
    return 0;
}
static void clear_target(List *l, const Desc *d, VkClearValue cv, VkImageAspectFlags aspect, u32 n, const Rect *r) {
    if (l->scene) {
        SceneList *s = l->scene;
        if (n > 8 || (n && !r) || s->clears >= COUNT(s->clear) || !aspect || !d->h)
            s->fallback = "clear không hợp lệ hoặc quá giới hạn";
        else {
            int k = s->clears++;
            s->clear[k].p = (Pend){*d,cv,aspect};
            s->clear[k].before = s->log.n;
            s->clear[k].n = n;
            if (n) memcpy(s->clear[k].rect,r,n*sizeof *r);
        }
    }
    bool full = !n || (n == 1 && r && !r->l && !r->t && r->r == (i32)d->off && r->b == (i32)d->size);
    bool overwrite = l->tile && l->ndraw && l->change && full && d->h && d->res->own && !l->cond;
    if (overwrite) {
        bool bound = l->ds.h == d->h;
        for (u32 k = 0; k < l->nrt; k++) bound |= l->rt[k].h == d->h;
        overwrite = bound;
    }
    if (l->ndraw) tile_flush(l, overwrite ? d->res : NULL, d->h, aspect);
    if (l->narrow) end_pass(l);
    VKL; if (!d->h || !aspect) return; int slot = -1; if (d->kind == D_DSV) slot = l->in_pass && l->pass_ds && l->ds.h == d->h ? 8 : -1; else for (u32 k = 0; l->in_pass && k < l->pass_nrt && k < l->nrt; k++) if (l->rt[k].h == d->h) slot = (int)k;
    if (slot < 0 && full && !l->cond) {
        tile_overwrite(l, d->res, d->h, aspect);
        if ((n && l->tile) || overwrite) {
            outside(l); Pend p = { *d, cv, aspect }; pass_one(l, d, &p);
            v->vkCmdEndRendering(l->cb); l->att_dirty = true; opt_count(OPT_GPU_TILE, 1); return;
        }
        else if (n && l->stats && l->discard != d->res) l->tally.can_load += (u32)__builtin_popcount(aspect);
    }
    if (slot < 0 && !n && !l->cond) { // hoãn lại, gộp vào loadOp của pass kế tiếp
        end_pass(l); Pend *p = pend_of(l, d); if (p) { if (aspect & VK_IMAGE_ASPECT_STENCIL_BIT) p->v.depthStencil.stencil = cv.depthStencil.stencil; if (aspect & VK_IMAGE_ASPECT_DEPTH_BIT) p->v.depthStencil.depth = cv.depthStencil.depth; if (d->kind == D_RTV) p->v = cv; p->aspect |= aspect; return; }
        if (l->npend == 9) outside(l);
        l->pend[l->npend++] = (Pend){ *d, cv, aspect }; return;
    }
    if (slot < 0) { outside(l); pass_one(l, d, NULL); }
    VkClearAttachment a = { aspect, slot > 0 && slot < 8 ? (u32)slot : 0, cv }; u32 w = (u32)d->off, h = (u32)d->size, k = 0;
    do { VkClearRect q = { { { 0, 0 }, { w, h } }, 0, d->layers }; if (n && r) { i32 x = MAX(r[k].l, 0), y = MAX(r[k].t, 0), x2 = MIN(r[k].r, (i32)w), y2 = MIN(r[k].b, (i32)h); if (x2 <= x || y2 <= y) continue; q.rect = (VkRect2D){ { x, y }, { (u32)(x2 - x), (u32)(y2 - y) } }; } v->vkCmdClearAttachments(l->cb, 1, &a, 1, &q); } while (++k < n);
    if (slot < 0) { v->vkCmdEndRendering(l->cb); l->att_dirty = true; }
}
static VkClearValue color_value(const Desc *d, const float *f) { VkClearValue cv; memset(&cv, 0, sizeof cv); const DxFmt *x = dx_format(dx_format_of((VkFormat)d->fmt)); for (int k = 0; k < 4; k++) { if (x && x->kind == 1) cv.color.int32[k] = (i32)f[k]; else if (x && x->kind == 2) cv.color.uint32[k] = f[k] > 0 ? (u32)f[k] : 0; else cv.color.float32[k] = f[k]; } return cv; }
F(cl_ClearRenderTargetView) { DIRECT_START; Desc d = target_at(arg(c, 1)); const float *f = P(float, 2); if (d.kind != D_RTV || !f) return 0; clear_target(L, &d, color_value(&d, f), VK_IMAGE_ASPECT_COLOR_BIT, P(void, 4) ? U32(3) : 0, P(Rect, 4)); return 0; }
F(cl_ClearDepthStencilView) { DIRECT_START; Desc d = target_at(arg(c, 1)); if (d.kind != D_DSV || !d.h) return 0; VkClearValue cv = { .depthStencil = { argf(c, 3), (u8)arg(c, 4) } }; clear_target(L, &d, cv, d.res->aspect & ((U32(2) & 1 ? VK_IMAGE_ASPECT_DEPTH_BIT : 0) | (U32(2) & 2 ? VK_IMAGE_ASPECT_STENCIL_BIT : 0)), P(void, 6) ? U32(5) : 0, P(Rect, 6)); return 0; }

// ---- chép ----
static void xfer_at(List *l, Res *to, int cut) { // đứng trước mỗi lệnh chép: hai lần ghi liền nhau vào cùng tài nguyên phải đúng thứ tự
    if (!l->o.dev->d->bc) { bc_lane(l->o.dev->lane_of[l->type & 3]); l->bound[1] = NULL; l->push_owner = -1; l->set_dirty[1] = l->set_dirty[0] = true; } // chép vào ảnh BC gắn compute shader của riêng nó
    outside_at(l, __LINE__, cut);
    if (l->stats) { memset(l->previous, 0, sizeof l->previous); memset(l->stored, 0, sizeof l->stored); }
    l->discard = NULL; if (l->nhz) res_take(l->hz, &l->nhz, to); if (l->ngone) res_take(l->gone, &l->ngone, to); int have = 0; while (have < l->ncp && l->cp[have] != to) have++; if (have == l->ncp && l->ncp < COUNT(l->cp)) l->cp[l->ncp++] = to;
    bool again = l->nxd == COUNT(l->xd); for (int k = 0; k < l->nxd; k++) again |= l->xd[k] == to;
    if (again) { mem_barrier(l, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT | VK_ACCESS_2_TRANSFER_READ_BIT); l->nxd = 0; } l->xd[l->nxd++] = to;
}
static void xfer(List *l, Res *to) { xfer_at(l, to, CUT_COPY); }
static void copy_buf(List *l, Res *d, u64 doff, Res *s, u64 soff, u64 n) {
    VKL; if (l->bad) return;
    if (!d || !s || !d->buf || !s->buf || doff > d->d.w || soff > s->d.w || n > d->d.w - doff || n > s->d.w - soff) { warn("chép buffer ra ngoài biên"); return; } if (!n) return;
    if (opt_on(OPT_MEM_VRAM_LOG)) { gpu_touch(&s->mem); gpu_touch(&d->mem); }
    if (fl_on() && (s->hp.type == 2 || s->hp.type == 5)) fl_add(CPU_FRAMELOG_BUFFER, n);
    xfer(l, d); VkBufferCopy2 r = VKS(VkBufferCopy2, BUFFER_COPY_2), .srcOffset = soff, .dstOffset = doff, .size = n }; VkCopyBufferInfo2 i = VKS(VkCopyBufferInfo2, COPY_BUFFER_INFO_2), .srcBuffer = s->buf, .dstBuffer = d->buf, .regionCount = 1, .pRegions = &r }; v->vkCmdCopyBuffer2(l->cb, &i);
}
F(cl_CopyBufferRegion) {
    DIRECT; Res *d = ready_res(P(void, 1)), *s = ready_res(P(void, 3)); u64 at = arg(c, 2), from = arg(c, 4), n = arg(c, 5);
    if (!d || !s || !d->buf || !s->buf || at > d->d.w || from > s->d.w || n > d->d.w - at || n > s->d.w - from) { warn("chép buffer ra ngoài biên"); list_fault(L, E_INVALIDARG); return 0; }
    copy_buf(L, d, at, s, from, n); return 0;
}
static bool plane_foot(const Res *r, u32 sub, const DxFmt *f, u32 *bytes) { VkImageAspectFlags a = sub_layers(r, sub).aspectMask; if (a == VK_IMAGE_ASPECT_STENCIL_BIT) { *bytes = 1; return true; } if (a == VK_IMAGE_ASPECT_DEPTH_BIT) { *bytes = r->fmt == VK_FORMAT_D16_UNORM ? 2 : 4; return true; } *bytes = f->bytes; return f->bytes != 0; }
static u32 list_family(List *l) {
    return l->o.dev->lane[l->o.dev->lane_of[l->type & 3]].family;
}
static void copy_img(List *l, Res *d, u32 ds, VkOffset3D at, Res *s, u32 ss, VkOffset3D from, VkExtent3D x) {
    if (opt_on(OPT_MEM_VRAM_LOG)) { gpu_touch(&s->mem); gpu_touch(&d->mem); }
    detail_touch(s, 2); detail_touch(d, 1);
    VKL; VkImageCopy2 r = VKS(VkImageCopy2, IMAGE_COPY_2), .srcSubresource = sub_layers(s, ss), .dstSubresource = sub_layers(d, ds), .srcOffset = from, .dstOffset = at, .extent = x };
    if (r.srcSubresource.aspectMask != r.dstSubresource.aspectMask) { // Vulkan không cho chép thẳng giữa màu và chiều sâu: đi qua một buffer tạm
        u32 bs = 0, bd = 0; if (!plane_foot(s, ss, s->f, &bs) || !plane_foot(d, ds, d->f, &bd) || bs != bd || s->d.samples > 1) { warn("chép giữa ảnh màu và chiều sâu khác cỡ ô"); return; }
        Res *t = tmp_get(l, (u64)x.width * x.height * x.depth * bs, 1); if (!t) return;
        VkBufferImageCopy2 q = VKS(VkBufferImageCopy2, BUFFER_IMAGE_COPY_2), .imageSubresource = r.srcSubresource, .imageOffset = from, .imageExtent = x }; VkCopyImageToBufferInfo2 o = VKS(VkCopyImageToBufferInfo2, COPY_IMAGE_TO_BUFFER_INFO_2), .srcImage = s->img, .srcImageLayout = VK_IMAGE_LAYOUT_GENERAL, .dstBuffer = t->buf, .regionCount = 1, .pRegions = &q }; v->vkCmdCopyImageToBuffer2(l->cb, &o);
        mem_barrier(l, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_READ_BIT); q.imageSubresource = r.dstSubresource; q.imageOffset = at;
        VkCopyBufferToImageInfo2 e = VKS(VkCopyBufferToImageInfo2, COPY_BUFFER_TO_IMAGE_INFO_2), .srcBuffer = t->buf, .dstImage = d->img, .dstImageLayout = VK_IMAGE_LAYOUT_GENERAL, .regionCount = 1, .pRegions = &q }; load_upload(v,l->cb,&e,d->fmt,1,1,bd,list_family(l)); return;
    }
    VkCopyImageInfo2 i = VKS(VkCopyImageInfo2, COPY_IMAGE_INFO_2), .srcImage = s->img, .srcImageLayout = VK_IMAGE_LAYOUT_GENERAL, .dstImage = d->img, .dstImageLayout = VK_IMAGE_LAYOUT_GENERAL, .regionCount = 1, .pRegions = &r }; load_copy(v,l->cb,&i,d->fmt,MAX(d->f->bw,1u),MAX(d->f->bh,1u),d->f->bytes,list_family(l));
}
static bool scene_copy12(SceneList *s, Res *dst, Res *src, VkOffset3D to, VkOffset3D from, VkExtent3D size) {
    if (s->copy_src || s->readback || dst == src || !src->img || !dst->img ||
        src->fmt != dst->fmt || src->aspect != VK_IMAGE_ASPECT_COLOR_BIT ||
        src->d.w != dst->d.w || src->d.h != dst->d.h || src->d.samples != 1 ||
        dst->d.samples != 1 || src->d.layers != 1 || dst->d.layers != 1 ||
        src->d.mips != 1 || dst->d.mips != 1 || size.depth != 1 || from.z || to.z ||
        src->heap || dst->heap || src->tiles || dst->tiles) return false;
    s->copy_before = s->log.n; s->copy_src = src; s->copy_dst = dst;
    s->from = (SceneRect){from.x,from.y,from.x+size.width,from.y+size.height};
    s->to = (SceneRect){to.x,to.y,to.x+size.width,to.y+size.height};
    return true;
}

F(cl_CopyTextureRegion) {
    DIRECT_FLUSH; List *l = L;
    bool eligible = l->scene && !l->scene->log.error;
    if (eligible) l->scene->log.error = "copy hoặc readback";
    VKL; const TexLoc *d = P(TexLoc, 1), *s = P(TexLoc, 5); const Box *b = P(Box, 6); if (!d || !s) return 0; Res *dr = ready_res(d->res), *sr = ready_res(s->res); if (!dr || !sr) return 0; u32 x = U32(2), y = U32(3), z = U32(4);
    if (b && (b->r <= b->l || b->b <= b->t || b->k <= b->f)) return 0;
    if (dr->img && sr->img) {
        if (d->type || s->type || d->u.sub >= res_subs(dr) || s->u.sub >= res_subs(sr)) return 0;
        VkExtent3D sx = mip_size(sr, s->u.sub % sr->d.mips), dx = mip_size(dr, d->u.sub % dr->d.mips); VkOffset3D from = { 0, 0, 0 };
        if (b) { if (b->r > align_up(sx.width, sr->f->bw) || b->b > align_up(sx.height, sr->f->bh) || b->k > sx.depth) { warn("CopyTextureRegion ra ngoài ảnh nguồn"); return 0; } from = (VkOffset3D){ (i32)b->l, (i32)b->t, (i32)b->f }; sx = (VkExtent3D){ MIN(b->r, sx.width) - b->l, MIN(b->b, sx.height) - b->t, b->k - b->f }; }
        const u64 tw = align_up(sx.width, sr->f->bw) / sr->f->bw * dr->f->bw, th = align_up(sx.height, sr->f->bh) / sr->f->bh * dr->f->bh; // ảnh nén <-> ảnh UINT: mỗi khối 4x4 là một điểm
        if (x >= dx.width || y >= dx.height || z >= dx.depth || tw > align_up(dx.width, dr->f->bw) - x || th > align_up(dx.height, dr->f->bh) - y || sx.depth > dx.depth - z) { warn("CopyTextureRegion ra ngoài ảnh đích"); return 0; }
        if (eligible && !d->u.sub && !s->u.sub &&
            scene_copy12(l->scene,dr,sr,(VkOffset3D){x,y,z},from,sx)) l->scene->log.error = NULL;
        xfer(l, dr); copy_img(l, dr, d->u.sub, (VkOffset3D){ (i32)x, (i32)y, (i32)z }, sr, s->u.sub, from, sx); return 0;
    }
    if (dr->buf && sr->buf) { // hai footprint: chép từng hàng
        if (d->type != 1 || s->type != 1) return 0;
        const Footprint *fs = &s->u.p.f, *fd = &d->u.p.f; const DxFmt *q = dx_format(fs->fmt); if (!q || !q->bytes) return 0; u32 bw = MAX(q->bw, 1u), bh = MAX(q->bh, 1u); Box all = { 0, 0, 0, fs->w, fs->h, fs->d }; if (!b) b = &all; u64 n = (u64)((b->r - b->l + bw - 1) / bw) * q->bytes; if ((u64)(b->b - b->t) * (b->k - b->f) > 1 << 20) return 0;
        for (u32 w = 0; w < b->k - b->f; w++) for (u32 h = 0; h < (b->b - b->t + bh - 1) / bh; h++) copy_buf(l, dr, d->u.p.off + (u64)(z + w) * fd->pitch * ((fd->h + bh - 1) / bh) + (u64)(y / bh + h) * fd->pitch + (u64)(x / bw) * q->bytes, sr, s->u.p.off + (u64)(b->f + w) * fs->pitch * ((fs->h + bh - 1) / bh) + (u64)(b->t / bh + h) * fs->pitch + (u64)(b->l / bw) * q->bytes, n);
        return 0;
    }
    bool up = dr->img != VK_NULL_HANDLE; Res *img = up ? dr : sr, *buf = up ? sr : dr; const TexLoc *it = up ? d : s, *bt = up ? s : d; if (it->type || bt->type != 1 || it->u.sub >= res_subs(img)) return 0;
    const Footprint *f = &bt->u.p.f; const DxFmt *ff = dx_format(f->fmt); u32 bytes; if (!ff || !plane_foot(img, it->u.sub, ff, &bytes) || f->pitch % bytes) { warn("footprint sai"); return 0; } bool depth = img->aspect != VK_IMAGE_ASPECT_COLOR_BIT; u32 bw = depth ? 1 : MAX(ff->bw, 1u), bh = depth ? 1 : MAX(ff->bh, 1u);
    VkExtent3D mx = mip_size(img, it->u.sub % img->d.mips), size; VkOffset3D io; u64 bo = bt->u.p.off;
    if (up) { size = b ? (VkExtent3D){ b->r - b->l, b->b - b->t, b->k - b->f } : (VkExtent3D){ f->w, f->h, f->d }; io = (VkOffset3D){ (i32)x, (i32)y, (i32)z }; if (b) bo += (u64)b->f * f->pitch * ((f->h + bh - 1) / bh) + (u64)(b->t / bh) * f->pitch + (u64)(b->l / bw) * bytes; }
    else { size = b ? (VkExtent3D){ b->r - b->l, b->b - b->t, b->k - b->f } : mx; io = b ? (VkOffset3D){ (i32)b->l, (i32)b->t, (i32)b->f } : (VkOffset3D){ 0, 0, 0 }; bo += (u64)z * f->pitch * ((f->h + bh - 1) / bh) + (u64)(y / bh) * f->pitch + (u64)(x / bw) * bytes; }
    if ((u32)io.x >= mx.width || (u32)io.y >= mx.height || (u32)io.z >= mx.depth) return 0;
    size.width = MIN(size.width, mx.width - (u32)io.x); size.height = MIN(size.height, mx.height - (u32)io.y); size.depth = MIN(size.depth, mx.depth - (u32)io.z); if (!size.width || !size.height || !size.depth) return 0;
    u32 rows = (size.height + bh - 1) / bh, slice = f->pitch * ((f->h + bh - 1) / bh); u64 end = bo + (u64)(size.depth - 1) * slice + (u64)(rows - 1) * f->pitch + (u64)((size.width + bw - 1) / bw) * bytes; if (end > buf->d.w || f->pitch / bytes * bw < size.width) { warn("CopyTextureRegion ra ngoài buffer"); return 0; }
    if (opt_on(OPT_MEM_VRAM_LOG)) { gpu_touch(&img->mem); gpu_touch(&buf->mem); }
    detail_touch(img, up ? 1 : 2);
    xfer(l, dr); VkBufferImageCopy2 r = VKS(VkBufferImageCopy2, BUFFER_IMAGE_COPY_2), .bufferOffset = bo, .bufferRowLength = f->pitch / bytes * bw, .bufferImageHeight = (u32)MAX(align_up(f->h, bh), align_up(size.height, bh)), .imageSubresource = sub_layers(img, it->u.sub), .imageOffset = io, .imageExtent = size };
    if (eligible && !up && !l->scene->readback && !it->u.sub &&
        !l->scene->fallback && !img->heap && !buf->heap && buf->hp.type == 3) {
        SceneList *trace = l->scene;
        trace->log.error = NULL;
        trace->region = r; trace->destination = buf->buf; trace->readback = img;
        trace->after = trace->log.n;
    }
    if (up) { VkCopyBufferToImageInfo2 i = VKS(VkCopyBufferToImageInfo2, COPY_BUFFER_TO_IMAGE_INFO_2), .srcBuffer = buf->buf, .dstImage = img->img, .dstImageLayout = VK_IMAGE_LAYOUT_GENERAL, .regionCount = 1, .pRegions = &r }; load_upload(v, l->cb, &i, img->fmt, bw, bh, bytes, list_family(l)); }
    else { VkCopyImageToBufferInfo2 i = VKS(VkCopyImageToBufferInfo2, COPY_IMAGE_TO_BUFFER_INFO_2), .srcImage = img->img, .srcImageLayout = VK_IMAGE_LAYOUT_GENERAL, .dstBuffer = buf->buf, .regionCount = 1, .pRegions = &r }; v->vkCmdCopyImageToBuffer2(l->cb, &i); }
    return 0;
}
F(cl_CopyResource) {
    DIRECT_FLUSH; Res *d = ready_res(P(void, 1)), *s = ready_res(P(void, 2)); if (!d || !s || d == s) return 0; if (d->buf && s->buf) { if (L->scene) L->scene->fallback = "copy buffer"; copy_buf(L, d, 0, s, 0, MIN(d->d.w, s->d.w)); return 0; }
    if (L->scene && !scene_copy12(L->scene,d,s,(VkOffset3D){0},(VkOffset3D){0},
                                   (VkExtent3D){s->d.w,s->d.h,1})) L->scene->log.error = "copy ảnh";
    if (!d->img || !s->img || res_subs(d) != res_subs(s) || d->d.w != s->d.w || d->d.h != s->d.h || d->d.samples != s->d.samples) { warn("CopyResource giữa hai tài nguyên khác cỡ"); return 0; } xfer(L, d); for (u32 k = 0; k < res_subs(d); k++) copy_img(L, d, k, (VkOffset3D){ 0, 0, 0 }, s, k, (VkOffset3D){ 0, 0, 0 }, mip_size(d, k % d->d.mips)); return 0;
}
static void resolve(List *l, Res *d, u32 ds, i32 dx, i32 dy, Res *s, u32 ss, const Rect *q, u32 mode) { // mode: D3D12_RESOLVE_MODE
    VKL; if (l->scene) l->scene->log.error = "resolve";
    if (!d || !s || !d->img || !s->img || ds >= res_subs(d) || ss >= res_subs(s)) return;
    VkExtent3D x = mip_size(s, ss % s->d.mips), y = mip_size(d, ds % d->d.mips); VkOffset3D o = { 0, 0, 0 };
    if (s->aspect != d->aspect) { warn("resolve giữa ảnh màu và ảnh chiều sâu: định dạng không khớp"); return; }
    if (q && q->r > q->l && q->b > q->t) { o.x = MAX(q->l, 0); o.y = MAX(q->t, 0); x.width = MIN((u32)q->r, x.width) - (u32)MIN((u32)o.x, x.width); x.height = MIN((u32)q->b, x.height) - (u32)MIN((u32)o.y, x.height); } if (dx < 0 || dy < 0 || (u32)dx >= y.width || (u32)dy >= y.height) return;
    x.width = MIN(x.width, y.width - (u32)dx); x.height = MIN(x.height, y.height - (u32)dy); if (!x.width || !x.height) return;
    if (opt_on(OPT_MEM_VRAM_LOG)) { gpu_touch(&s->mem); gpu_touch(&d->mem); }
    detail_touch(s, 2); detail_touch(d, 1);
    xfer(l, d); VkImageResolve2 r = VKS(VkImageResolve2, IMAGE_RESOLVE_2), .srcSubresource = sub_layers(s, ss), .srcOffset = o, .dstSubresource = sub_layers(d, ds), .dstOffset = { dx, dy, 0 }, .extent = x }; if (s->d.samples == 1) { copy_img(l, d, ds, r.dstOffset, s, ss, o, x); return; }
    if (s->aspect != VK_IMAGE_ASPECT_COLOR_BIT) { // chiều sâu: driver gộp mẫu lúc đóng pass
        if (dx != o.x || dy != o.y) { warn("resolve chiều sâu sang chỗ khác trong ảnh: chưa làm"); return; }
        VkImageAspectFlags as = r.srcSubresource.aspectMask; VkImageViewCreateInfo vi = { .viewType = VK_IMAGE_VIEW_TYPE_2D_ARRAY, .format = s->fmt, .subresourceRange = { s->aspect, r.srcSubresource.mipLevel, 1, r.srcSubresource.baseArrayLayer, 1 } }, vo = vi; vo.subresourceRange.baseMipLevel = r.dstSubresource.mipLevel; vo.subresourceRange.baseArrayLayer = r.dstSubresource.baseArrayLayer;
        View *a = view_get(s, &vi, VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT, NULL), *b = view_get(d, &vo, VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT, NULL); if (!a || !b) return; VkResolveModeFlags can = as & VK_IMAGE_ASPECT_STENCIL_BIT ? v->props12.supportedStencilResolveModes : v->props12.supportedDepthResolveModes; VkResolveModeFlagBits m = mode == 1 ? VK_RESOLVE_MODE_MIN_BIT : mode == 2 ? VK_RESOLVE_MODE_MAX_BIT : VK_RESOLVE_MODE_AVERAGE_BIT; if (!(can & m)) { warn("driver không gộp mẫu chiều sâu kiểu %u: lấy mẫu số 0", mode); m = VK_RESOLVE_MODE_SAMPLE_ZERO_BIT; }
        mem_barrier(l, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_WRITE_BIT, ATT_STAGES, ATT_READ | ATT_WRITE); VkRenderingAttachmentInfo z = VKS(VkRenderingAttachmentInfo, RENDERING_ATTACHMENT_INFO), .imageView = a->iv, .imageLayout = VK_IMAGE_LAYOUT_GENERAL, .resolveMode = m, .resolveImageView = b->iv, .resolveImageLayout = VK_IMAGE_LAYOUT_GENERAL, .loadOp = VK_ATTACHMENT_LOAD_OP_LOAD, .storeOp = VK_ATTACHMENT_STORE_OP_STORE };
        VkRenderingInfo ri = VKS(VkRenderingInfo, RENDERING_INFO), .renderArea = { { o.x, o.y }, { x.width, x.height } }, .layerCount = 1, .pDepthAttachment = as & VK_IMAGE_ASPECT_DEPTH_BIT ? &z : NULL, .pStencilAttachment = as & VK_IMAGE_ASPECT_STENCIL_BIT ? &z : NULL };
        if (l->stats) tile_pass(l, &ri, NULL, &(Desc){ .res = s }, CUT_COPY);
        v->vkCmdBeginRendering(l->cb, &ri); v->vkCmdEndRendering(l->cb); mem_barrier(l, ATT_STAGES, ATT_WRITE, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT); return;
    }
    if (mode == 1 || mode == 2) warn("gộp mẫu màu kiểu nhỏ nhất, lớn nhất: dùng trung bình");
    VkResolveImageInfo2 i = VKS(VkResolveImageInfo2, RESOLVE_IMAGE_INFO_2), .srcImage = s->img, .srcImageLayout = VK_IMAGE_LAYOUT_GENERAL, .dstImage = d->img, .dstImageLayout = VK_IMAGE_LAYOUT_GENERAL, .regionCount = 1, .pRegions = &r }; v->vkCmdResolveImage2(l->cb, &i);
}
F(cl_ResolveSubresource) { DIRECT; resolve(L, ready_res(P(void, 1)), U32(2), 0, 0, ready_res(P(void, 3)), U32(4), NULL, 3); return 0; }
F(cl_ResolveSubresourceRegion) { DIRECT; resolve(L, ready_res(P(void, 1)), U32(2), I32(3), I32(4), ready_res(P(void, 5)), U32(6), P(Rect, 7), U32(9)); return 0; }
F(cl_AtomicCopy32) { DIRECT; copy_buf(L, ready_res(P(void, 1)), arg(c, 2), ready_res(P(void, 3)), arg(c, 4), 4); return 0; }
F(cl_AtomicCopy64) { DIRECT; copy_buf(L, ready_res(P(void, 1)), arg(c, 2), ready_res(P(void, 3)), arg(c, 4), 8); return 0; }
static void mark_order(List *l) { mem_barrier(l, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT); } // CPU thấy dấu thì phải thấy cả thứ đã chép trước nó
F(cl_WriteBufferImmediate) {
    DIRECT; List *l = L; VKL; const struct { u64 at; u32 val; u32 pad; } *w = P(void, 2); bool first = true;
    for (u32 k = 0; w && k < U32(1); k++) {
        u64 off; Res *r = va_find(l->o.dev, w[k].at, &off); if (!r || (off & 3) || r->d.w - off < 4) continue;
        if (l->in_pass && !l->asking && r->hp.type == 3 && l->nlate < (int)COUNT(l->late) && opt_on(OPT_GPU_ASK)) { l->late[l->nlate].q = NULL; l->late[l->nlate].at = w[k].val; l->late[l->nlate].r = r; l->late[l->nlate++].off = off; opt_count(OPT_GPU_ASK, 1); continue; }
        outside(l); if (first) mark_order(l); first = false; v->vkCmdUpdateBuffer(l->cb, r->buf, off, 4, &w[k].val);
    }
    return 0;
}
static float half_float(u16 h) { u32 s = (u32)(h >> 15) << 31, e = h >> 10 & 31, m = h & 1023; float f; u32 b; if (!e) { f = (float)m / 16777216.f; memcpy(&b, &f, 4); b |= s; } else b = s | (e == 31 ? 255u : e + 112u) << 23 | m << 13; memcpy(&f, &b, 4); return f; }
// Vulkan không xóa được một phần ảnh storage: xóa một ảnh tạm cùng định dạng với view rồi chép từng ô chữ nhật sang
static void clear_part(List *l, const Desc *d, Res *r, const VkClearColorValue *cv, const Rect *q, u32 n) {
    VKL; const VkExtent3D x = mip_size(r, d->mip); const Rect whole = { 0, 0, (i32)x.width, (i32)x.height }; if (!n) { q = &whole; n = 1; }
    const u32 lay = MAX(d->layers, (u16)1); u32 w = 0, h = 0, k = 0; VkImageCopy2 *c = n <= 65536 ? malloc((size_t)n * lay * sizeof *c) : NULL; if (!c) return;
    for (u32 i = 0; i < n; i++) {
        const i32 x0 = MAX(q[i].l, 0), y0 = MAX(q[i].t, 0), x1 = MIN(q[i].r, whole.r), y1 = MIN(q[i].b, whole.b); if (x1 <= x0 || y1 <= y0) continue; w = MAX(w, (u32)(x1 - x0)); h = MAX(h, (u32)(y1 - y0));
        for (u32 j = 0; j < lay; j++) { const u32 z = d->layer + j; const bool vol = r->d.dim == 4; c[k++] = VKS(VkImageCopy2, IMAGE_COPY_2), .srcSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1 }, .dstSubresource = { VK_IMAGE_ASPECT_COLOR_BIT, d->mip, vol ? 0 : z, 1 }, .dstOffset = { x0, y0, vol ? (i32)z : 0 }, .extent = { (u32)(x1 - x0), (u32)(y1 - y0), 1 } }; }
    }
    const ResDesc t = { .dim = r->d.dim == 2 ? 2 : 3, .w = w, .h = h, .layers = 1, .mips = 1, .fmt = d->fmt, .samples = 1 }; Res *s = k ? tmp_image(l, &t) : NULL;
    if (s) {
        const VkImageSubresourceRange all = { VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1 }; xfer(l, r); v->vkCmdClearColorImage(l->cb, s->img, VK_IMAGE_LAYOUT_GENERAL, cv, 1, &all);
        mem_barrier(l, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_READ_BIT);
        VkCopyImageInfo2 i = VKS(VkCopyImageInfo2, COPY_IMAGE_INFO_2), .srcImage = s->img, .srcImageLayout = VK_IMAGE_LAYOUT_GENERAL, .dstImage = r->img, .dstImageLayout = VK_IMAGE_LAYOUT_GENERAL, .regionCount = k, .pRegions = c }; v->vkCmdCopyImage2(l->cb, &i);
    }
    free(c);
}
static u64 clear_uav(List *l, const Desc *d, Res *r, const u32 *val, bool is_float, u32 rects, const Rect *rc) {
    if (r && opt_on(OPT_MEM_VRAM_LOG)) gpu_touch(&r->mem);
    detail_touch(r, 2);
    VKL; if (!d || !r || !val || !d->h) return 0; if (!rc) rects = 0; const DxFmt *f = d->fmt ? dx_format(d->fmt) : NULL;
    if (opt_on(OPT_GPU_CLEAR) && !rects && !l->cond && d->res == r) {
        // Raw/structured dùng từ đầu tiên. Typed chỉ lặp nếu các kênh giống từng bit.
        bool word = d->kind == D_BUF;
        if (d->kind == D_TEXEL && f && f->comps && f->bytes == 4 * f->comps && (!is_float || !f->kind)) {
            word = true;
            for (u32 k = 1; k < f->comps; k++) word &= val[k] == val[0];
        }
        if (word && r->buf && d->size && !((d->off | d->size) & 3)) {
            xfer(l, r); v->vkCmdFillBuffer(l->cb, r->buf, d->off, d->size, val[0]);
            opt_count(OPT_GPU_CLEAR, 0); return 0;
        }
        if (d->kind == D_IMAGE && r->img && r->d.dim != 4 && d->fmt == r->d.fmt && f && is_float == !f->kind && d->layers) {
            VkClearColorValue cv; memcpy(&cv, val, sizeof cv);
            VkImageSubresourceRange range = { VK_IMAGE_ASPECT_COLOR_BIT, d->mip, 1, d->layer, d->layers };
            xfer(l, r); v->vkCmdClearColorImage(l->cb, r->img, VK_IMAGE_LAYOUT_GENERAL, &cv, 1, &range);
            opt_count(OPT_GPU_CLEAR, 0); return 0;
        }
    }
    if (d->kind == D_IMAGE && r->img) {
        VkClearColorValue cv; memcpy(&cv, val, 16); u32 bits = f && f->comps ? f->bytes * 8u / f->comps : 32;
        if (!is_float && f && f->kind == 0) for (int k = 0; k < 4; k++) cv.float32[k] = bits == 32 ? cv.float32[k] : bits == 16 && strstr(f->name, "FLOAT") ? half_float((u16)val[k]) : (float)((double)(val[k] & ((1ull << bits) - 1)) / (double)((1ull << bits) - 1)); // giá trị nguyên ghi thẳng vào bit của ô
        if (is_float && f && f->kind) for (int k = 0; k < 4; k++) { float x; memcpy(&x, &val[k], 4); if (f->kind == 1) cv.int32[k] = (i32)x; else cv.uint32[k] = x > 0 ? (u32)x : 0; }
        const DxFmt *own = dx_format(r->d.fmt); const bool slab = r->d.dim == 4 && (d->layer || d->layers < mip_size(r, d->mip).depth);
        if (rects || slab || (own && f && (own->kind != f->kind || own->comps != f->comps))) { clear_part(l, d, r, &cv, rc, rects); return 0; } // ảnh TYPELESS nhìn bằng định dạng khác loại: giá trị phải đổi theo view
        xfer(l, r); VkImageSubresourceRange q = { VK_IMAGE_ASPECT_COLOR_BIT, d->mip, 1, r->d.dim == 4 ? 0 : d->layer, r->d.dim == 4 ? 1 : MAX(d->layers, (u16)1) }; v->vkCmdClearColorImage(l->cb, r->img, VK_IMAGE_LAYOUT_GENERAL, &cv, 1, &q); return 0;
    }
    if (!r->buf || (d->kind != D_BUF && d->kind != D_TEXEL)) return 0;
    if (rects) { // buffer: hình chữ nhật chỉ còn khoảng phần tử [l, r)
        const u32 one = d->kind == D_TEXEL && f ? f->bytes : 4;
        for (u32 k = 0; k < rects; k++) { const u64 a = (u64)MAX(rc[k].l, 0) * one, b = MIN((u64)MAX(rc[k].r, 0) * one, d->size); if (a >= b || rc[k].t > 0 || rc[k].b < 1) continue; Desc part = *d; part.off += a; part.size = b - a; clear_uav(l, &part, r, val, is_float, 0, NULL); } return 0; }
    u8 px[16]; u32 bytes = 4; memcpy(px, val, 4);
    if (d->kind == D_TEXEL && f) { bytes = f->bytes; u32 per = f->comps ? bytes / f->comps : 4; for (u32 k = 0; k < f->comps && per && per <= 4; k++) { u32 x = val[k]; if (is_float) { float y; memcpy(&y, &x, 4); if (f->kind == 0 && per < 4) x = (u32)lroundf(MIN(MAX(y, 0.f), 1.f) * (float)((1u << 8 * per) - 1)); else if (f->kind) x = (u32)(i32)y; } memcpy(px + k * per, &x, per); } }
    u32 pat; if (bytes == 1) memset(&pat, px[0], 4); else if (bytes == 2) { memcpy(&pat, px, 2); memcpy((u8 *)&pat + 2, px, 2); } else memcpy(&pat, px, 4); bool flat = true; for (u32 k = 4; k + 4 <= bytes; k += 4) flat &= !memcmp(px + k, &pat, 4);
    xfer(l, r); if (flat) { v->vkCmdFillBuffer(l->cb, r->buf, d->off & ~3ull, d->size & ~3ull, pat); return 0; }
    u8 block[4096]; u32 n = (u32)(sizeof block / bytes * bytes); for (u32 k = 0; k < n; k += bytes) memcpy(block + k, px, bytes); for (u64 at = 0; at < d->size; at += n) v->vkCmdUpdateBuffer(l->cb, r->buf, d->off + at, MIN((u64)n, d->size - at) & ~3ull, block);
    return 0;
}
F(cl_ClearUnorderedAccessViewUint) { DIRECT; return arg(c, 2) & 63 ? 0 : clear_uav(L, P(Desc, 2), ready_res(P(void, 3)), P(u32, 4), false, U32(5), P(Rect, 6)); }
F(cl_ClearUnorderedAccessViewFloat) { DIRECT; return arg(c, 2) & 63 ? 0 : clear_uav(L, P(Desc, 2), ready_res(P(void, 3)), P(u32, 4), true, U32(5), P(Rect, 6)); }
F(cl_DiscardResource) { DIRECT_START; if (L->scene) L->scene->fallback = "discard"; Res *r = ready_res(P(void, 1)); bool full = r && r->img && !P(void, 2);
    if (L->ndraw) tile_flush(L, full ? r : NULL, 0, ~0u);
    if (full) {
        if (L->tile && r->own && !L->cond) { L->kill = r; L->kill_view = 0; L->kill_aspect = ~0u; }
        outside(L); L->kill = NULL; tile_overwrite(L, r, 0, ~0u);
        image_general(L->o.dev->d, L->cb, r);
        if (L->stats) for (int k = 0; k < 8; k++) if (L->previous[k] == r->serial) L->previous[k] = 0;
        if ((L->stats || L->tile) && r->own) L->discard = r;
        if (opt_on(OPT_GPU_LOAD)) { res_take(L->gone, &L->ngone, r); if (L->ngone < COUNT(L->gone)) L->gone[L->ngone++] = r; }
    }
    return 0;
}

// ---- rào ----
#include "d3d_scope.inc"
static bool pend_has(const List *l, const Res *r) { for (int k = 0; k < l->npend; k++) if (l->pend[k].d.res == r) return true; return false; }
// Đích rào chỉ chạy ở tầng chép. Không có lệnh chép trong pass, nên dời rào ra cuối.
static bool tile_barrier(const List *l, const Res *r, u32 from, u32 to) {
    const u32 reads = 1 | 2 | 0x40 | 0x80 | 0x200 | 0x800;
    if (!r || !r->own || !from || (from & ~reads) || to != 0x400 || l->xfb_on) return false;
    if (l->pass_ds && l->ds.res == r) return false;
    for (u32 k = 0; k < l->nrt && k < l->pass_nrt; k++) if (l->rt[k].res == r) return false;
    return true;
}
static bool harmless(List *l, Res *r, u32 before, u32 after, bool in_pass) { // rào này bỏ được mà vẫn đúng
    const u32 reads = 0x1 | 0x2 | 0x20 | 0x40 | 0x80 | 0x200 | 0x800, draw = 0x1 | 0x2 | 0x40 | 0x80 | 0x200;
    if (before && !(before & ~reads) && after && !(after & ~before)) { VkAccessFlags2 none = 0; state_masks(before, true, &l->rss, &none); return true; } // đọc sang đọc hẹp hơn: ai đọc sau đều đã thấy rồi. Rào ghi về sau vẫn phải chờ các tầng đọc cũ, nên nhớ lại
    if (in_pass && before == 0x400 && after && !(after & ~draw)) for (int k = 0; k < l->nhz; k++) if (l->hz[k] == r) return true; // bản chép xong trước pass, và đã rào ở đầu pass
    return false;
}
F(cl_ResourceBarrier) {
    DIRECT_FLUSH; List *l = L; VKL; const struct { u32 type, flags; Res *a; union { Res *b; struct { u32 sub, before; } t; } u; u32 after, pad; } *b = P(void, 2); VkPipelineStageFlags2 ss = 0, ds = 0; VkAccessFlags2 sa = 0, da = 0; Res *alias[64]; int na = 0; bool all = false, defer = opt_on(OPT_GPU_BARRIER), merge = opt_on(OPT_GPU_MERGE); u32 cut = 0;
    bool keep = l->tile && l->in_pass;
    _Static_assert(sizeof *b == 32, "D3D12_RESOURCE_BARRIER"); if (!b) return 0;
    for (u32 k = 0; k < U32(1); k++) {
        if (b[k].flags || b[k].type) keep = false;
        if (l->scene && (b[k].type || b[k].flags)) l->scene->log.error = "alias hoặc UAV";
        if (b[k].flags & 1) continue; // nửa đầu của rào tách đôi: nửa sau làm trọn
        if (b[k].type == 0) {
            u32 from = b[k].u.t.before, to = b[k].after; if (b[k].a) MARK("rao", b[k].a->serial, (u64)from << 32 | to); if (merge && harmless(l, b[k].a, from, to, l->in_pass)) { cut++; continue; }
            if (keep && !tile_barrier(l, b[k].a, from, to)) keep = false;
            state_masks(from, true, &ss, &sa); state_masks(to, false, &ds, &da); if (!l->in_pass && from == 0x400) res_take(l->cp, &l->ncp, b[k].a); all |= pend_has(l, b[k].a);
        }
        else if (b[k].type == 2) { state_masks(8, true, &ss, &sa); state_masks(8, false, &ds, &da); all |= !b[k].a; }
        else if (b[k].type == 1) { state_masks(0, true, &ss, &sa); state_masks(0, false, &ds, &da); all = true; Res *r = as(b[k].u.b, K_RES); if (r && r->img && na < 64) alias[na++] = r; }
    }
    if (cut) opt_count(OPT_GPU_MERGE, cut);
    if (!ss) return 0;
    if (!v->xfb) { VkAccessFlags2 x = VK_ACCESS_2_TRANSFORM_FEEDBACK_WRITE_BIT_EXT | VK_ACCESS_2_TRANSFORM_FEEDBACK_COUNTER_WRITE_BIT_EXT | VK_ACCESS_2_TRANSFORM_FEEDBACK_COUNTER_READ_BIT_EXT; ss &= ~VK_PIPELINE_STAGE_2_TRANSFORM_FEEDBACK_BIT_EXT; ds &= ~VK_PIPELINE_STAGE_2_TRANSFORM_FEEDBACK_BIT_EXT; sa &= ~x; da &= ~x; }
    if (!v->conditional) { ss &= ~VK_PIPELINE_STAGE_2_CONDITIONAL_RENDERING_BIT_EXT; ds &= ~VK_PIPELINE_STAGE_2_CONDITIONAL_RENDERING_BIT_EXT; sa &= ~VK_ACCESS_2_CONDITIONAL_RENDERING_READ_BIT_EXT; da &= ~VK_ACCESS_2_CONDITIONAL_RENDERING_READ_BIT_EXT; }
    const VkAccessFlags2 writes = VK_ACCESS_2_MEMORY_WRITE_BIT | VK_ACCESS_2_SHADER_WRITE_BIT | VK_ACCESS_2_TRANSFER_WRITE_BIT | ATT_WRITE | VK_ACCESS_2_TRANSFORM_FEEDBACK_WRITE_BIT_EXT | VK_ACCESS_2_TRANSFORM_FEEDBACK_COUNTER_WRITE_BIT_EXT;
    if (keep) {
        l->bss |= ss; l->bsa |= sa & writes; l->bds |= ds; l->bda |= da;
        opt_count(OPT_GPU_TILE, 1); return 0;
    }
    if (defer && !na) { // hoãn: rào liền nhau gộp làm một. Clear còn hoãn mà không dính tới tài nguyên này thì để yên, nó đổi chỗ với rào được
        if (all) outside_at(l, __LINE__, CUT_BARRIER); else end_pass_at(l, __LINE__, CUT_BARRIER);
        if (l->bss) opt_count(OPT_GPU_BARRIER, 1);
        l->bss |= ss; l->bsa |= sa & writes; l->bds |= ds; l->bda |= da;
    } else { outside_at(l, __LINE__, CUT_BARRIER); mem_barrier(l, ss | l->rss, sa & writes, ds, da); l->rss = 0; }
    if (ss & VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT) { l->nxd = 0; l->att_dirty = false; } for (int k = 0; k < na; k++) image_general(v, l->cb, alias[k]);
    return 0;
}

// ---- truy vấn, vị ngữ, stream output, render pass ----
static bool query_ok(QHeap *q, u32 i) { return q && (q->pool || q->sum) && i < q->n; }
F(cl_BeginQuery) {
    DIRECT; List *l = L; VKL; QHeap *q = as(P(void, 1), K_QHEAP); u32 t = U32(2), i = U32(3); if (!query_ok(q, i) || t == 2) return 0;
    if (!q->pool) {
        if (l->nstats == COUNT(l->soft_stat)) { l->bad = true; return 0; }
        l->soft_stat[l->nstats++] = (typeof(l->soft_stat[0])){ .q = q, .at = i };
        return 0;
    }
    if (t < 2 && q->vk == VK_QUERY_TYPE_OCCLUSION) { bool old = ask_seen(l, q, i, 1); MARK("hoi mo", i, (u32)old << 1 | l->ask_off); if (!old && !l->ask_off && opt_on(OPT_GPU_ASK)) { l->ask = q; l->ask_at = i; l->ask_exact = t == 0 && v->f.occlusionQueryPrecise; return 0; } if (!old) ask_note(l, q, i, 1, false); }
    outside_at(l, __LINE__, CUT_QUERY); if (l->asking>=COUNT(l->active)) { l->bad=true; return 0; }
    l->active[l->asking++]=(ActiveQuery){q,i,t,NULL}; v->vkCmdResetQueryPool(l->cb, q->pool, i, 1);
    if (q->vk == VK_QUERY_TYPE_TRANSFORM_FEEDBACK_STREAM_EXT) v->vkCmdBeginQueryIndexedEXT(l->cb, q->pool, i, 0, t >= 4 && t < 8 ? t - 4 : 0); else v->vkCmdBeginQuery(l->cb, q->pool, i, t == 0 && v->f.occlusionQueryPrecise ? VK_QUERY_CONTROL_PRECISE_BIT : 0); return 0;
}
F(cl_EndQuery) {
    if (L->ask && L->ask == as(P(void, 1), K_QHEAP) && L->ask_at == U32(3)) { QHeap *w = L->ask; w->used[L->ask_at] = 1; if (ask_end(L)) return 0; }
    DIRECT; List *l = L; QHeap *q = as(P(void, 1), K_QHEAP); u32 i = U32(3); if (!query_ok(q, i)) return 0; MARK("hoi", q->vk, l->in_pass);
    if (!q->pool) {
        VKL;
        for (u32 k = 0; k < l->nstats; k++) if (l->soft_stat[k].q == q && l->soft_stat[k].at == i) {
            outside_at(l, __LINE__, CUT_QUERY);
            full_barrier(v, l->cb);
            v->vkCmdUpdateBuffer(l->cb, q->sum->buf, (u64)i * 88, 88, l->soft_stat[k].value);
            full_barrier(v, l->cb);
            l->soft_stat[k] = l->soft_stat[--l->nstats];
            return 0;
        }
        l->bad = true;
        return 0;
    }
    if (q->vk == VK_QUERY_TYPE_TIMESTAMP && opt_on(OPT_GPU_ASK)) { // GPU theo ô làm cả pass một lượt nên mốc giữa pass cũng chỉ có nghĩa là "lúc pass xong"; cắt pass để lấy nó thì phải ghi ra và nạp lại cả đích
        q->used[i] = 1; if (l->in_pass && l->nlate == (int)COUNT(l->late)) end_pass_at(l, __LINE__, CUT_QUERY); if (!l->in_pass) { stamp(l, q, i); return 0; } l->late[l->nlate].q = q; l->late[l->nlate].n = 0; l->late[l->nlate++].at = i; opt_count(OPT_GPU_ASK, 1); return 0; }
    outside_at(l, __LINE__, CUT_QUERY); q->used[i] = 1;
    if (q->vk==VK_QUERY_TYPE_TIMESTAMP) stamp(l,q,i);
    else {
        int k=0; while (k<l->asking && (l->active[k].q!=q || l->active[k].at!=i)) k++;
        if (k==l->asking) { l->bad=true; return 0; }
        ActiveQuery a=l->active[k]; l->active[k]=l->active[--l->asking];
        query_stop(l,a);
        if (a.part) { query_accum(l,a,false); q->used[i]=2; }
    }
    return 0;
}
static u32 query_size(const QHeap *q) { return q->vk == VK_QUERY_TYPE_PIPELINE_STATISTICS ? 88 : q->vk == VK_QUERY_TYPE_TRANSFORM_FEEDBACK_STREAM_EXT ? 16 : 8; }
static void query_copy(List *l, QHeap *q, u32 at, u32 n, Res *r, u64 off) {
    VKL; const u32 one = query_size(q); xfer_at(l, r, CUT_QUERY);
    for (u32 k = 0; k < n;) { u32 m = k; u8 u = q->used[at + k]; while (m < n && q->used[at + m] == u) m++;
        if (u==2) {
            VkBufferCopy2 range=VKS(VkBufferCopy2,BUFFER_COPY_2),.srcOffset=(u64)(at+k)*one,.dstOffset=off+(u64)k*one,.size=(u64)(m-k)*one };
            VkCopyBufferInfo2 info=VKS(VkCopyBufferInfo2,COPY_BUFFER_INFO_2),.srcBuffer=q->sum->buf,.dstBuffer=r->buf,.regionCount=1,.pRegions=&range };
            v->vkCmdCopyBuffer2(l->cb,&info);
        } else if (u) v->vkCmdCopyQueryPoolResults(l->cb, q->pool, at + k, m - k, r->buf, off + (u64)k * one, one, VK_QUERY_RESULT_64_BIT | VK_QUERY_RESULT_WAIT_BIT); else v->vkCmdFillBuffer(l->cb, r->buf, off + (u64)k * one, (u64)(m - k) * one, 0); k = m; } // ô chưa từng ghi thì chờ sẽ treo
}
static void late_run(List *l) { // vừa ra khỏi pass. query_copy có thể gọi lại end_pass: xoá sổ trước
    const int n = l->nlate; int mark = 0; l->nlate = 0; for (int k = 0; k < n; k++) if (!l->late[k].q) mark++; else if (l->late[k].n) query_copy(l, l->late[k].q, l->late[k].at, l->late[k].n, l->late[k].r, l->late[k].off); else stamp(l, l->late[k].q, l->late[k].at);
    if (!mark) return;
    VKL; mark_order(l); for (int k = 0; k < n; k++) if (!l->late[k].q) v->vkCmdUpdateBuffer(l->cb, l->late[k].r->buf, l->late[k].off, 4, &l->late[k].at); // dấu báo "xong rồi" đứng sau dữ liệu
}
static bool query_binary(List *l, QHeap *q, u32 at, u32 n, Res *r, u64 off) { // BINARY_OCCLUSION: Windows chỉ trả 0 hoặc 1, driver có thể trả số điểm ảnh
    if (!helper_open(l->o.dev, true)) return false;
    Res *t = tmp_get(l, n * 8ull, 1); if (!t) return false;
    query_copy(l, q, at, n, t, 0); VKL; v->vkCmdFillBuffer(l->cb, r->buf, off, n * 8ull, 0); full_barrier(v, l->cb);
    for (u32 k = 0; k < n; k += 16) { Help h = { .src = t->va + k * 8ull, .dst = r->va + off + k * 8ull, .cnt = MIN(n - k, 16u) | 1ull << 32, .mode = 2 }; help_run(l, &h, 1, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT); }
    return true;
}
F(cl_ResolveQueryData) {
    DIRECT; List *l = L; QHeap *q = as(P(void, 1), K_QHEAP); u32 at = U32(3), n = U32(4); Res *r = ready_res(P(void, 5)); u64 off = arg(c, 6); if (!q || !r || !r->buf || at >= q->n || n > q->n - at || (off & 7)) return 0; MARK("hoi chep", (u64)at << 32 | n, r->hp.type << 8 | l->in_pass << 1 | (l->asking != 0)); if (q->vk == VK_QUERY_TYPE_OCCLUSION && n && !ask_seen(l, q, at, n)) ask_note(l, q, at, n, false);
    u32 one = query_size(q); if (off > r->d.w || (u64)n * one > r->d.w - off) return 0;
    if (U32(2) == 1 && q->vk == VK_QUERY_TYPE_OCCLUSION && n && !l->asking && l->type != 3) { outside_at(l, __LINE__, CUT_QUERY); if (query_binary(l, q, at, n, r, off)) return 0; }
    if (l->in_pass && !l->asking && r->hp.type == 3 && n && n <= 64 && l->nlate < (int)COUNT(l->late) && opt_on(OPT_GPU_ASK)) { // buffer đọc về CPU luôn ở trạng thái đích chép: không lệnh vẽ nào trong pass đọc được nó
        bool all = true; for (u32 k = 0; k < n; k++) all &= q->used[at + k] != 0; for (int k = 0; k < l->nlate; k++) all &= l->late[k].q || l->late[k].r != r || l->late[k].off + 4 <= off || l->late[k].off >= off + (u64)n * one; // dấu chạy sau cùng: đừng để nó đè lên kết quả chép sau nó. Ô chưa ghi mà để tới sau thì có thể thành đã ghi, chờ sẽ treo
        if (all) { l->late[l->nlate].q = q; l->late[l->nlate].at = at; l->late[l->nlate].n = n; l->late[l->nlate].r = r; l->late[l->nlate++].off = off; opt_count(OPT_GPU_ASK, 1); return 0; } }
    query_copy(l, q, at, n, r, off); return 0;
}
static void cond_end(List *l) { if (l->cond) { outside(l); l->o.dev->d->vkCmdEndConditionalRenderingEXT(l->cb); l->cond = false; } }
F(cl_SetPredication) {
    DIRECT; List *l = L; VKL; Res *r = ready_res(P(void, 1)); u64 off = arg(c, 2); if (!v->conditional) { if (r) warn("SetPredication: driver không có conditional rendering"); return 0; } cond_end(l); if (!r || !r->buf || (off & 7) || off + 8 > r->d.w) return 0;
    outside(l); VkBuffer pb = r->buf; Res *t = help_open(l->o.dev) ? tmp_get(l, 16, 1) : NULL; // Vulkan chỉ xét 32 bit thấp: gộp hai nửa trước
    if (t) { Help h = { .src = r->va + off, .dst = t->va, .mode = 1, .n = 1 }; h.cnt = h.root = h.base = h.pat = h.src; // mọi con trỏ đều phải đọc được: có driver chạy cả hai nhánh rồi mới chọn
        help_run(l, &h, 1, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT); /* rào chỉ có tầng CONDITIONAL_RENDERING thì Mali vẫn đọc vị ngữ cũ */ pb = t->buf; off = 0; }
    VkConditionalRenderingBeginInfoEXT i = VKS(VkConditionalRenderingBeginInfoEXT, CONDITIONAL_RENDERING_BEGIN_INFO_EXT), .buffer = pb, .offset = off, .flags = U32(3) ? VK_CONDITIONAL_RENDERING_INVERTED_BIT_EXT : 0 }; v->vkCmdBeginConditionalRenderingEXT(l->cb, &i); l->predicate=i; l->cond = true; return 0;
}
F(cl_SOSetTargets) {
    DIRECT; List *l = L; u32 at = U32(1), n = U32(2); const struct { u64 at, size, filled; } *w = P(void, 3); if (at >= 4 || n > 4 - at) return 0; end_pass(l);
    for (u32 k = 0; k < n; k++) { u64 a = 0, b = 0; Res *r = w ? va_find(l->o.dev, w[k].at, &a) : NULL, *f = w ? va_find(l->o.dev, w[k].filled, &b) : NULL; memset(&l->so[at + k], 0, sizeof l->so[0]); if (r && f) { l->so[at + k].buf = (u64)r->buf; l->so[at + k].off = a; l->so[at + k].size = MIN(w[k].size, r->size - a); l->so[at + k].cbuf = (u64)f->buf; l->so[at + k].coff = b; } }
    l->nso = 0; while (l->nso < 4 && l->so[l->nso].buf) l->nso++; return 0;
}
static void pass_end_keep(List *l, u32 k, const u8 *p) { // D3D12_RENDER_PASS_ENDING_ACCESS
    l->rp_end[k].type = *(const u32 *)p; l->rp_end[k].src = l->rp_end[k].dst = NULL; l->rp_end[k].n = 0; if (l->rp_end[k].type != 2) return;
    const struct { void *s, *d; u32 n, pad; const void *p; u32 fmt, mode; } *e = (const void *)(p + 8); l->rp_end[k].src = as(e->s, K_RES); l->rp_end[k].dst = as(e->d, K_RES); l->rp_end[k].mode = e->mode; l->rp_end[k].n = e->p ? MIN(e->n, 16u) : 0;
    _Static_assert(sizeof l->rp_end[k].sub[0] == 32, "RESOLVE_SUBRESOURCE_PARAMETERS"); if (l->rp_end[k].n) memcpy(l->rp_end[k].sub, e->p, l->rp_end[k].n * 32ul);
}
F(cl_BeginRenderPass) { // RENDER_PASS_RENDER_TARGET_DESC 88 byte: handle, cách mở (24), cách đóng
    DIRECT; List *l = L; u32 n = MIN(U32(1), 8u); const u8 *r = P(u8, 2), *z = P(u8, 3); Desc rt[8] = { 0 }, ds = z ? target_at(*(const u64 *)z) : (Desc){ 0 }; if (!r) n = 0; for (u32 k = 0; k < n; k++) rt[k] = target_at(*(const u64 *)(r + 88 * k)); set_targets(l, n, rt, ds); l->rp_n = n; for (u32 k = 8; k < 10; k++) { l->rp_end[k].type = 0; if (z && ds.h) pass_end_keep(l, k, z + (k == 8 ? 56 : 112)); }
    for (u32 k = 0; k < n; k++) {
        const u8 *p = r + 88 * k; if (!*(const u32 *)(p + 8) && rt[k].h && opt_on(OPT_GPU_LOAD) && l->ngone < COUNT(l->gone)) l->gone[l->ngone++] = rt[k].res;
        if (*(const u32 *)(p + 8) == 2 && rt[k].h) clear_target(l, &rt[k], color_value(&rt[k], (const float *)(p + 16)), VK_IMAGE_ASPECT_COLOR_BIT, 0, NULL);
        pass_end_keep(l, k, p + 32);
    }
    if (z && ds.h && !*(const u32 *)(z + 8) && (!*(const u32 *)(z + 32) || !(ds.res->aspect & VK_IMAGE_ASPECT_STENCIL_BIT)) && opt_on(OPT_GPU_LOAD) && l->ngone < COUNT(l->gone)) l->gone[l->ngone++] = ds.res;
    if (z && ds.h) { VkClearValue cv = { 0 }; VkImageAspectFlags a = 0; if (*(const u32 *)(z + 8) == 2) { cv.depthStencil.depth = *(const float *)(z + 16); a |= VK_IMAGE_ASPECT_DEPTH_BIT; } if (*(const u32 *)(z + 32) == 2) { cv.depthStencil.stencil = z[44]; a |= VK_IMAGE_ASPECT_STENCIL_BIT; } clear_target(l, &ds, cv, a & ds.res->aspect, 0, NULL); }
    return 0;
}
F(cl_EndRenderPass) {
    DIRECT; List *l = L; l->ngone = 0;
    for (u32 k = 0; k < 10; k++) if ((k < l->rp_n || k >= 8) && l->rp_end[k].type == 2) {
        for (u32 i = 0; i < l->rp_end[k].n; i++) { outside(l); mem_barrier(l, ATT_STAGES, ATT_WRITE, VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT, VK_ACCESS_2_TRANSFER_READ_BIT); resolve(l, l->rp_end[k].dst, l->rp_end[k].sub[i].d, (i32)l->rp_end[k].sub[i].x, (i32)l->rp_end[k].sub[i].y, l->rp_end[k].src, l->rp_end[k].sub[i].s, &l->rp_end[k].sub[i].r, l->rp_end[k].mode); }
        l->rp_end[k].type = 0;
    }
    l->rp_n = 0; return 0;
}
F(cl_DispatchMesh) { CMD(L, C_MESH, NULL, 0, U32(1), U32(2), U32(3)); return 0; }
// ID3D12GraphicsCommandList7::Barrier. Layout không theo dõi (mọi ảnh ở GENERAL) nên mỗi lượt gọi là một rào bộ nhớ chung; bỏ nội dung cũ thì đặt lại layout
F(cl_Barrier) {
    DIRECT; List *l = L; VKL; const struct { u32 type, n; const void *p; } *g = P(void, 2); typedef struct { u32 sync[2], access[2], layout[2]; void *res; u32 range[6], flags; } Tex; _Static_assert(sizeof(Tex) == 64, "D3D12_TEXTURE_BARRIER");
    if (l->scene) l->scene->log.error = "rào kiểu mới";
    bool any = false; for (u32 i = 0; g && i < U32(1); i++) any |= g[i].n && g[i].p; if (!any) return 0;
    outside(l); full_barrier(v, l->cb); l->bss = l->bds = l->rss = 0; l->bsa = l->bda = 0; l->nxd = l->ncp = l->nhz = 0; l->att_dirty = false;
    for (u32 i = 0; i < U32(1); i++) if (g[i].type == 1) for (u32 k = 0; g[i].p && k < g[i].n; k++) { const Tex *t = (const Tex *)g[i].p + k; Res *r = ready_res(t->res); if (r && r->img && t->flags & 1 && t->layout[0] == ~0u) image_general(v, l->cb, r); }
    return 0;
}
F(cl_unsupported) { if (L->scene) L->scene->fallback = "lệnh chưa hỗ trợ"; warn("lệnh dò tia hay meta command: chưa làm"); return 0; }

// ---- đời của danh sách ----
static void list_state(List *l, Pso *pso) {
    l->discard = l->kill = NULL; l->ndraw = 0; l->change = false;
    memset(&l->pso, 0, offsetof(List, rp_rt) - offsetof(List, pso)); l->pso = pso; l->push_owner = -1; l->dyn_dirty = l->ib_dirty = l->set_dirty[0] = l->set_dirty[1] = true; l->vb_lo = 0; l->vb_hi = 32; for (int k = 0; k < 4; k++) l->blend[k] = 1; l->push_lo[0] = l->push_lo[1] = 256; l->zmax = 1; l->rp_n = 0; l->bad = false; l->err = 0;
}
static void rec_free(List *l) { for (Rec *r = l->rec, *n; r; r = n) { n = r->next; free(r); } l->rec = NULL; l->rec_tail = &l->rec; }
static void list_let(List *l) { Alloc *a = l->al; List *me = l; if (a && atomic_compare_exchange_strong(&a->user, &me, NULL)) com_unhold(a); } // thôi dùng bộ cấp: danh sách khác mở được
static u32 list_open(List *l, Alloc *a, Pso *pso) {
    List *none = NULL; if (!atomic_compare_exchange_strong(&a->user, &none, l)) return E_INVALIDARG; // mỗi bộ cấp chỉ một danh sách đang ghi
    atomic_fetch_add(&a->o.ref, 1ull << 32);
    if (!l->type && scene_enabled()) {
        if (!l->scene) l->scene = calloc(1,sizeof *l->scene);
        if (l->scene) {
            SceneList *s = l->scene;
            s->log.n = s->clears = 0; s->log.error = s->fallback = NULL;
            s->counts = (SceneCounts){0};
            s->variant = VK_NULL_HANDLE; s->readback = s->copy_src = NULL; s->uav = NULL;
        }
    } else if (l->scene) { free(l->scene->state); free(l->scene); l->scene = NULL; }
    l->defer_draw = l->o.dev->record && !l->type && !l->scene && !opt_on(OPT_GPU_VET)
        && !opt_on(OPT_GPU_AREA) && !opt_on(OPT_GPU_TILE) && !opt_on(OPT_GPU_JOIN);
    l->joinable = !l->type && opt_on(OPT_GPU_JOIN) && !opt_on(OPT_GPU_VET);
    l->suspend_cb = l->resume_cb = l->middle_cb = VK_NULL_HANDLE;
    l->area = opt_on(OPT_GPU_AREA) && l->o.dev->d->area_grid;
    l->planned = (DrawArea){ 0 }; l->narrow = false;
    l->stats = l->o.dev->stats; l->tile = opt_on(OPT_GPU_TILE);
    if (l->stats) { l->prev_w = l->prev_h = 0; l->tally = (TileStats){ 0 }; memset(l->previous, 0, sizeof l->previous); memset(l->stored, 0, sizeof l->stored); }
    // Ghi theo thứ tự API, tránh dời clear qua draw đang hoãn.
    if (l->scene) l->area = l->tile = l->joinable = false;
    list_state(l, pso); l->al = a; rec_free(l); holes_drop(l); unit_orphan(l->o.dev, l->mine, l->nmine); l->nmine = 0; l->nstats = 0; l->tracing = l->scene != NULL; l->asking = 0; l->ask = NULL; l->nseen = l->nlate = 0; l->ask_off = false; l->front = VK_NULL_HANDLE; l->bundle = l->type == 1; if (l->bundle) { l->open = true; if (pso) CMD(l, C_PSO, NULL, 0, (u64)pso); return D3D_OK; }
    if (!cb_next(l)) { list_let(l); return E_OUTOFMEMORY; }
    l->open = true; return D3D_OK;
}
// Chỉ ghi biến thể cho danh sách thuần vẽ. Mỗi bản dùng Unit riêng của cùng allocator.
// Đầu và cuối không có rào, query hay action nào ngoài cặp Begin/EndRendering.
static VkCommandBuffer join_variant(List *l, List *tmp, VkRenderingFlags flags) {
    VkCommandBuffer main = l->cb;
    bool ok = cb_next(l);
    VkCommandBuffer cb = l->cb; l->cb = main;
    if (!ok) return VK_NULL_HANDLE;
    *tmp = *l; tmp->scene = NULL; tmp->tracing = 0; tmp->cb = cb; tmp->stats = false; tmp->join_flags = flags;
    // Dùng cả ảnh để hai danh sách có scissor khác nhau vẫn cùng renderArea.
    tmp->area = false;
    for (u32 k = 0; k < tmp->ndraw; k++) {
        if (l->area) {
            tmp->nsc = l->clips[k].n; memcpy(tmp->sc, l->clips[k].sc, sizeof tmp->sc);
            tmp->dyn_dirty = true;
        }
        exec(tmp, tmp->draws[k].op, tmp->draws[k].a, NULL, 0);
    }
    ok = tmp->in_pass && tmp->bound[0] && !tmp->bad;
    end_pass(tmp);
    if (l->o.dev->d->vkEndCommandBuffer(cb) || !ok) return VK_NULL_HANDLE;
    return cb;
}
static void join_record(List *l) {
    Pso *p = l->pso;
    if (!l->joinable || !l->ndraw || l->change || l->in_pass || l->att_dirty || l->npend ||
        l->bss || l->rss || l->ncp || l->ngone || l->discard || l->kill || l->nso || l->cond ||
        l->asking || l->ask || l->nseen || l->nlate || l->front || l->hole || l->rp_n ||
        !p || p->compute || p->mesh || p->so || p->uav || p->depth || p->nrt != 1 || l->nrt != 1 ||
        l->ds.h || !l->rt[0].h || l->rt[0].res->d.samples != 1 || !l->root[0] || l->root[0]->nspill ||
        !l->topo || !pipe_get(p->pp)) return;
    List *tmp = malloc(sizeof *tmp); if (!tmp) return;
    l->suspend_cb = join_variant(l, tmp, VK_RENDERING_SUSPENDING_BIT);
    l->resume_cb = join_variant(l, tmp, VK_RENDERING_RESUMING_BIT);
    l->middle_cb = join_variant(l, tmp, VK_RENDERING_RESUMING_BIT | VK_RENDERING_SUSPENDING_BIT);
    free(tmp);
}
#include "canh_d12.inc"
static bool close_async(List *l) {
    Device *dev = l->o.dev;
    if (!dev->record || dev->lost || !l->cb || l->bad || l->bundle || l->scene || l->ask || l->asking || l->nseen ||
        l->nlate || l->hole || l->change || l->cond || l->nso || l->xfb_on || l->joinable ||
        l->stats || l->suspend_cb || l->bss || l->rss || l->npend || opt_on(OPT_GPU_VET)) return false;
    RecordEnd r = { .cb = l->cb };
    if (l->ndraw) {
        if (!l->defer_draw || !l->pso || l->pso->so || l->pso->uav || l->observing) return false;
        // Cùng trạng thái trong cả nhóm. Chỉ gửi giá trị số sau khi đã gắn tài nguyên.
        bool indexed = false;
        for (u32 k = 0; k < l->ndraw; k++) {
            const u64 *a = l->draws[k].a;
            if (!a[0] || !a[1]) continue;
            r.draw[r.n].indexed = l->draws[k].op == C_DRAWI;
            indexed |= r.draw[r.n].indexed;
            for (int i = 0; i < 5; i++) r.draw[r.n].a[i] = (u32)a[i];
            r.n++;
        }
        if (r.n && !prep_draw(l, indexed)) return false;
        if (l->bad || l->bss || l->rss || l->npend || l->nlate) return false;
    }
    r.pass = l->in_pass;
    LOCK(dev->mu);
    dispatch_reserve(dev);
    dev->ends[dev->nends++] = r;
    if (!dev->pending++) dev->queued_at = now_ns();
    if (!dev->urgent) pthread_cond_signal(&dev->dispatch);
    dev->urgent = true;
    UNLOCK(dev->mu);
    l->open = l->in_pass = false;
    l->ndraw = 0;
    if (l->dup) opt_count(OPT_GPU_DEDUP, l->dup);
    l->dup = 0; list_let(l);
    return true;
}
F(close_body) { MARK("ghi xong", 0, 0); List *l = L; if (!l->open) return E_FAIL; if (l->ask || l->asking || l->nstats) list_fault(l, E_FAIL); /* còn query đang mở */ if (close_async(l)) return D3D_OK; if (!l->bundle) { if (l->joinable) join_record(l); if (l->ndraw) tile_flush(l, NULL, 0, 0); if (l->ask) ask_cut(l); cond_end(l); outside(l); if (l->rss) mem_barrier(l, l->rss, 0, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, 0); l->rss = 0; if (l->dup) opt_count(OPT_GPU_DEDUP, l->dup); l->dup = 0; if (l->o.dev->d->vkEndCommandBuffer(l->cb)) l->bad = true; ask_front(l); if (l->scene && !l->bad) scene_record12(l); } l->open = false; list_let(l); if (l->bad && !l->err) l->err = E_INVALIDARG; return l->err; }
static i64 main_start(Device *dev) {
    return dev->measuring && self && self->id == 0x100 ? now_ns() : 0;
}
F(cl_Close) {
    Device *dev = L->o.dev;
    i64 start = main_start(dev);
    u64 result = f_close_body(c);
    if (start) atomic_fetch_add(&dev->close_ns, now_ns() - start);
    return result;
}
F(cl_Reset) { MARK("bat dau ghi", 0, 0); List *l = L; Alloc *a = as(P(void, 1), K_ALLOC); if (!a) return E_INVALIDARG; if (l->open) return E_FAIL; if (l->err) { u32 e = l->err; l->err = 0; return e; } /* lần Close trước hỏng: Windows trả lại lỗi đó */ if (a->type != l->type) return E_INVALIDARG; return list_open(l, a, as(P(void, 2), K_PSO)); }
F(cl_ClearState) { DIRECT; List *l = L; cond_end(l); outside(l); list_state(l, as(P(void, 1), K_PSO)); return 0; }
F(cl_GetType) { return P(List, 0)->type; }
F(alloc_Reset) { Alloc *a = P(Alloc, 0); if (atomic_load(&a->user)) return E_FAIL; // còn danh sách đang ghi vào đây
    if (a->o.dev->threaded) { Device *dev = a->o.dev; LOCK(dev->mu); drain_submit(dev); UNLOCK(dev->mu); } for (int k = 0; k < a->n; k++) if (hold_end(&a->cb[k])) unit_spare(a->o.dev, a->cb[k].u); a->n = 0; alloc_clear(a, false); return D3D_OK; }
F(dev_CreateCommandAllocator) {
    Device *dev = P(Device, 0); LOST(dev, P(void *, 3)); if (U32(1) > 6) return E_INVALIDARG; Alloc *a = com_new(sizeof *a, K_ALLOC, dev); if (!a) return E_OUTOFMEMORY; a->type = U32(1);
    return com_give(a, P(Guid, 2), P(void *, 3));
}
static List *list_new(Device *dev, u32 type) { List *l = com_new(sizeof *l, K_LIST, dev); if (l) { l->type = type; l->rec_tail = &l->rec; l->bundle = type == 1; } return l; }
F(dev_CreateCommandList) { Alloc *a = as(P(void, 3), K_ALLOC); if (!a || U32(2) > 3 || a->type != U32(2) || NODE_BAD(U32(1))) return E_INVALIDARG; List *l = list_new(P(Device, 0), U32(2)); if (!l) return E_OUTOFMEMORY; u32 e = list_open(l, a, as(P(void, 4), K_PSO)); if (e) { com_put(l); return e; } return com_give(l, P(Guid, 5), P(void *, 6)); }
F(dev_CreateCommandList1) { if (U32(2) > 3 || NODE_BAD(U32(1))) return E_INVALIDARG; List *l = list_new(P(Device, 0), U32(2)); return l ? com_give(l, P(Guid, 4), P(void *, 5)) : E_OUTOFMEMORY; }

static u32 sub_move(Res *r, u32 sub, const Box *b, u8 *p, u32 row, u32 slice, bool write) { // WriteToSubresource, ReadFromSubresource: đi qua buffer tạm và chờ xong ngay tại đây
    Device *dev = r->o.dev; VKD; if (!r->img || r->hp.type != 4 || r->hp.page < 2 || sub >= res_subs(r) || !p) return E_INVALIDARG; u32 bytes; if (!plane_foot(r, sub, r->f, &bytes)) return E_INVALIDARG; VkExtent3D x = mip_size(r, sub % r->d.mips); Box all = { 0, 0, 0, x.width, x.height, x.depth }; if (!b) b = &all; if (b->r <= b->l || b->b <= b->t || b->k <= b->f) return D3D_OK; if (b->r > align_up(x.width, r->f->bw) || b->b > align_up(x.height, r->f->bh) || b->k > x.depth) return E_INVALIDARG;
    bool z = r->aspect != VK_IMAGE_ASPECT_COLOR_BIT; u32 bw = z ? 1 : MAX(r->f->bw, 1u), bh = z ? 1 : MAX(r->f->bh, 1u), w = b->r - b->l, h = b->b - b->t, d = b->k - b->f, nx = (w + bw - 1) / bw, ny = (h + bh - 1) / bh; u64 line = (u64)nx * bytes; Res *t = buf_make(dev, line * ny * d, write ? 2 : 3); if (!t || !t->map) { com_put(t); return E_OUTOFMEMORY; }
    if (write) { for (u32 k = 0; k < d; k++) for (u32 y = 0; y < ny; y++) memcpy((u8 *)t->map + line * (k * (u64)ny + y), p + (u64)k * slice + (u64)y * row, line); res_sync(t, true); }
    Lane *ln = &dev->lane[0]; bc_lane(0); LOCK(dev->mu); flush_submit(dev); VkCommandBufferAllocateInfo a = VKS(VkCommandBufferAllocateInfo, COMMAND_BUFFER_ALLOCATE_INFO), .commandPool = ln->pool, .commandBufferCount = 1 }; VkCommandBuffer cb; bool ok = !v->vkAllocateCommandBuffers(v->h, &a, &cb); u64 at = 0;
    if (ok) {
        VkCommandBufferBeginInfo bi = VKS(VkCommandBufferBeginInfo, COMMAND_BUFFER_BEGIN_INFO) }; v->vkBeginCommandBuffer(cb, &bi); VkBufferImageCopy2 q = VKS(VkBufferImageCopy2, BUFFER_IMAGE_COPY_2), .bufferRowLength = nx * bw, .bufferImageHeight = ny * bh, .imageSubresource = sub_layers(r, sub), .imageOffset = { (i32)b->l, (i32)b->t, (i32)b->f }, .imageExtent = { MIN(w, x.width - b->l), MIN(h, x.height - b->t), d } };
        if (write) { VkCopyBufferToImageInfo2 i = VKS(VkCopyBufferToImageInfo2, COPY_BUFFER_TO_IMAGE_INFO_2), .srcBuffer = t->buf, .dstImage = r->img, .dstImageLayout = VK_IMAGE_LAYOUT_GENERAL, .regionCount = 1, .pRegions = &q }; load_upload(v,cb,&i,r->fmt,bw,bh,bytes,v->family); }
        else { VkCopyImageToBufferInfo2 i = VKS(VkCopyImageToBufferInfo2, COPY_IMAGE_TO_BUFFER_INFO_2), .srcImage = r->img, .srcImageLayout = VK_IMAGE_LAYOUT_GENERAL, .dstBuffer = t->buf, .regionCount = 1, .pRegions = &q }; v->vkCmdCopyImageToBuffer2(cb, &i); }
        full_barrier(v, cb); v->vkEndCommandBuffer(cb); submit(dev, ln, &cb, 1); at = ln->sent;
    }
    UNLOCK(dev->mu); if (!ok) { com_put(t); return E_OUTOFMEMORY; }
    VkSemaphoreWaitInfo wi = VKS(VkSemaphoreWaitInfo, SEMAPHORE_WAIT_INFO), .semaphoreCount = 1, .pSemaphores = &ln->tl, .pValues = &at }; wait_timeline(v, &wi); bc_retire(cb); LOCK(dev->mu); v->vkFreeCommandBuffers(v->h, ln->pool, 1, &cb); UNLOCK(dev->mu);
    detail_touch(r, write ? 1 : 2);
    if (!write) { res_sync(t, false); for (u32 k = 0; k < d; k++) for (u32 y = 0; y < ny; y++) memcpy(p + (u64)k * slice + (u64)y * row, (u8 *)t->map + line * (k * (u64)ny + y), line); }
    com_put(t); return D3D_OK;
}
F(res_WriteToSubresource) { return sub_move(P(Res, 0), U32(1), P(Box, 2), P(u8, 3), U32(4), U32(5), true); }
F(res_ReadFromSubresource) { return sub_move(P(Res, 0), U32(4), P(Box, 5), P(u8, 1), U32(2), U32(3), false); }

// ======== tài nguyên dành chỗ (tiled) ========
enum { TILE = 65536 };
static u32 tier_of(Device *dev) { VKD; const VkPhysicalDeviceSparseProperties *p = &v->props.sparseProperties; if (!dev->sparse_buf || !dev->sparse_img || !p->residencyStandard2DBlockShape) return 0; return p->residencyNonResidentStrict && v->f.shaderResourceMinLod && v->f.shaderResourceResidency ? 2 : 1; }
static u32 res_reserve(Device *dev, const ResDesc *desc, Res **out) {
    VKD; if (dev->lost) return DXGI_ERROR_DEVICE_REMOVED; ResDesc d = *desc; u32 e = res_check(&d); if (!e) e = res_rules(&d); if (e) return e; if (!tier_of(dev)) return E_NOTIMPL; if (d.dim != 1 && d.layout != 2) return E_INVALIDARG; if (d.dim != 1 && (d.dim != 3 || d.samples > 1 || (d.flags & 2))) return E_INVALIDARG;
    Res *r = com_new(sizeof *r, K_RES, dev); Tiles *t = calloc(1, sizeof *t); if (!r || !t) { free(t); com_put(r); return E_OUTOFMEMORY; } r->tiles = t; r->serial = atomic_fetch_add(&serials, 1); r->hp = (HeapProps){ .type = 1, .create = 1, .visible = 1 }; if (!d.align) d.align = TILE;
    if (d.dim == 1) {
        r->d = d; VkBufferCreateInfo b = buf_info(v, align_up(d.w, TILE)); b.flags = VK_BUFFER_CREATE_SPARSE_BINDING_BIT | VK_BUFFER_CREATE_SPARSE_RESIDENCY_BIT; if (v->vkCreateBuffer(v->h, &b, NULL, &r->buf)) { com_put(r); return E_OUTOFMEMORY; } r->size = d.w; *t = (Tiles){ .w = TILE, .h = 1, .d = 1, .std = 1, .per_layer = (u32)align_up(d.w, TILE) / TILE }; t->per_layer = (u32)(align_up(d.w, TILE) / TILE); t->total = t->per_layer; t->mip[0].w = t->total; t->mip[0].h = t->mip[0].d = 1;
        VkBufferDeviceAddressInfo a = VKS(VkBufferDeviceAddressInfo, BUFFER_DEVICE_ADDRESS_INFO), .buffer = r->buf }; r->va = v->vkGetBufferDeviceAddress(v->h, &a); va_add(r);
    } else {
        r->f = dx_format(d.fmt); if (!r->f || !(r->fmt = img_format(&d, r->f))) { com_put(r); return E_INVALIDARG; } r->aspect = fmt_aspect(r->fmt); r->d = d; FmtList fl; VkImageCreateInfo i = img_info(&d, r->f, &fl, false, NULL, NULL); i.flags |= VK_IMAGE_CREATE_SPARSE_BINDING_BIT | VK_IMAGE_CREATE_SPARSE_RESIDENCY_BIT; if (v->vkCreateImage(v->h, &i, NULL, &r->img)) { com_put(r); return E_INVALIDARG; }
        VkImageSparseMemoryRequirementsInfo2 q = VKS(VkImageSparseMemoryRequirementsInfo2, IMAGE_SPARSE_MEMORY_REQUIREMENTS_INFO_2), .image = r->img }; VkSparseImageMemoryRequirements2 m[4]; for (int k = 0; k < 4; k++) m[k] = VKS(VkSparseImageMemoryRequirements2, SPARSE_IMAGE_MEMORY_REQUIREMENTS_2) }; u32 n = 4; dev->sparse_req(v->h, &q, &n, m); if (!n || !m[0].memoryRequirements.formatProperties.imageGranularity.width) { com_put(r); return E_INVALIDARG; }
        const VkSparseImageMemoryRequirements *k = &m[0].memoryRequirements; VkExtent3D g = k->formatProperties.imageGranularity; t->w = g.width; t->h = g.height; t->d = g.depth; t->std = MIN(k->imageMipTailFirstLod, (u32)d.mips); t->packed = t->std < d.mips ? (u32)(align_up(k->imageMipTailSize, TILE) / TILE) : 0; t->tail_off = k->imageMipTailOffset; t->tail_step = k->imageMipTailStride; t->one_tail = k->formatProperties.flags & VK_SPARSE_IMAGE_FORMAT_SINGLE_MIPTAIL_BIT;
        u32 at = 0; for (u32 j = 0; j < t->std && j < 16; j++) { VkExtent3D x = mip_size(r, j); t->mip[j].first = at; t->mip[j].w = (x.width + t->w - 1) / t->w; t->mip[j].h = (x.height + t->h - 1) / t->h; t->mip[j].d = 1; at += t->mip[j].w * t->mip[j].h; } t->per_layer = at + t->packed; t->total = t->per_layer * d.layers;
        r->fresh = true; LOCK(dev->mu); r->init_next = dev->init; dev->init = r; UNLOCK(dev->mu);
    }
    t->map = calloc(t->total + 1, sizeof *t->map); if (!t->map) { com_put(r); return E_OUTOFMEMORY; } detail_res(r, (u64)t->total * TILE); *out = r; return D3D_OK;
}
static u32 reserved_open(Cpu *c, int clear, int at) { // at: chỗ của riid, con trỏ ra đứng ngay sau. Hàm này không có kiểu gọi thử với con trỏ ra NULL
    void **o = P(void *, at + 1); if (!o) return 0x8000ffffu; *o = NULL; if (!P(void, 1)) return E_INVALIDARG; ResDesc d = { 0 }; memcpy(&d, P(void, 1), 52);
    Res *r = NULL; u32 e = clear_check(&d, P(ClearValue, clear)); if (!e) e = res_reserve(P(Device, 0), &d, &r); return e ? e : com_give(r, P(Guid, at), o);
}
F(dev_CreateReservedResource) { return reserved_open(c, 3, 4); }
F(dev_CreateReservedResource1) { return reserved_open(c, 3, 5); }
F(dev_CreateReservedResource2) { return reserved_open(c, 3, 7); }
F(dev_GetResourceTiling) {
    Res *r = ready_res(P(void, 1)); u32 *total = P(u32, 2), *shape = P(u32, 4), *cnt = P(u32, 5), first = U32(6); struct { u8 std, packed; u16 pad; u32 tiles, start; } *pk = P(void, 3); struct { u32 w; u16 h, d; u32 at; } *o = P(void, 7); const Tiles *t = r ? r->tiles : NULL;
    if (!t) { if (total) *total = 0; if (cnt) *cnt = 0; if (pk) memset(pk, 0, 12); if (shape) memset(shape, 0, 12); return 0; }
    if (total) *total = t->total;
    if (shape) { bool only = !t->std; shape[0] = only ? 0 : t->w; shape[1] = only ? 0 : t->h; shape[2] = only ? 0 : t->d; } u32 mips = r->buf ? 1 : r->d.mips; if (pk) { memset(pk, 0, 12); if (!r->buf) { pk->std = (u8)t->std; pk->packed = (u8)(mips - t->std); pk->tiles = t->packed; pk->start = t->packed ? t->per_layer - t->packed : 0; } }
    u32 subs = r->buf ? 1 : mips * r->d.layers; if (cnt) { u32 n = first < subs ? MIN(*cnt, subs - first) : 0; for (u32 k = 0; k < n && o; k++) { u32 m = (first + k) % mips, lay = (first + k) / mips; if (m < t->std) { o[k].w = t->mip[m].w; o[k].h = (u16)t->mip[m].h; o[k].d = (u16)t->mip[m].d; o[k].at = lay * t->per_layer + t->mip[m].first; } else { o[k].w = 0; o[k].h = o[k].d = 0; o[k].at = ~0u; } } *cnt = n; }
    return 0;
}
typedef struct { u32 x, y, z, sub; } TileAt; typedef struct { u32 n, box, w; u16 h, d; } TileSize;
static u32 tile_index(const Res *r, const TileAt *a, const TileSize *s, u32 k) { // ô thứ k của một vùng -> số thứ tự trong cả tài nguyên, ~0 nếu ra ngoài
    const Tiles *t = r->tiles; u32 mips = r->buf ? 1 : r->d.mips, m = a->sub % mips, lay = a->sub / mips; if (a->sub >= mips * (r->buf ? 1 : r->d.layers)) return ~0u;
    if (m >= t->std) { u32 i = a->x + k; return i < t->packed ? lay * t->per_layer + t->per_layer - t->packed + i : ~0u; }
    if (s && s->box) { if (!s->w || !s->h) return ~0u; u32 x = a->x + k % s->w, y = a->y + k / s->w % s->h; return x < t->mip[m].w && y < t->mip[m].h && !(k / s->w / s->h) ? lay * t->per_layer + t->mip[m].first + y * t->mip[m].w + x : ~0u; }
    u64 i = (u64)lay * t->per_layer + t->mip[m].first + (u64)a->y * t->mip[m].w + a->x + k; return i < t->total ? (u32)i : ~0u;
}
static bool tile_where(const Res *r, u32 i, VkSparseImageMemoryBind *b, u64 *opaque) { // ô thứ i nằm đâu trong ảnh. false: thuộc phần mip gộp, *opaque là byte
    const Tiles *t = r->tiles; u32 lay = i / t->per_layer, q = i % t->per_layer; if (q >= t->per_layer - t->packed) { *opaque = t->tail_off + (t->one_tail ? 0 : lay * t->tail_step) + (u64)(q - (t->per_layer - t->packed)) * TILE; return false; }
    u32 m = 0; while (m + 1 < t->std && q >= t->mip[m + 1].first) m++; q -= t->mip[m].first; VkExtent3D x = mip_size(r, m); b->subresource = (VkImageSubresource){ r->aspect, m, lay }; b->offset = (VkOffset3D){ (i32)(q % t->mip[m].w * t->w), (i32)(q / t->mip[m].w * t->h), 0 }; b->extent = (VkExtent3D){ MIN(t->w, x.width - (u32)b->offset.x), MIN(t->h, x.height - (u32)b->offset.y), 1 }; return true;
}
static Bind *bind_new(Res *r, u32 n) { Bind *b = calloc(1, sizeof *b); if (!b) return NULL; b->buf = r->buf; b->img = r->img; b->mem = calloc(n + 1, sizeof *b->mem); b->tex = calloc(n + 1, sizeof *b->tex); if (!b->mem || !b->tex) { free(b->mem); free(b->tex); free(b); return NULL; } return b; }
static void bind_tile(Bind *b, Res *r, u32 i, MemHeap *h, u32 at) {
    if (h && ((u64)at + 1) * TILE > align_up(h->d.size, TILE)) { warn("UpdateTileMappings: ô %u nằm ngoài heap", at); return; } r->tiles->map[i].heap = h; r->tiles->map[i].at = at; VkDeviceMemory mem = h ? h->mem.mem : VK_NULL_HANDLE; u64 off = h ? h->mem.off + (u64)at * TILE : 0, res_at = (u64)i * TILE;
    if (r->img) { VkSparseImageMemoryBind *t = &b->tex[b->ni]; if (tile_where(r, i, t, &res_at)) { t->memory = mem; t->memoryOffset = off; b->ni++; return; } b->mem[b->no++] = (VkSparseMemoryBind){ res_at, TILE, mem, off, 0 }; return; }
    VkSparseMemoryBind *p = b->nb ? &b->mem[b->nb - 1] : NULL; if (p && p->resourceOffset + p->size == res_at && p->memory == mem && (!mem || p->memoryOffset + p->size == off)) { p->size += TILE; return; } b->mem[b->nb++] = (VkSparseMemoryBind){ res_at, TILE, mem, off, 0 };
}
static void bind_push(Queue *q, Bind *b) { QOp *o = b->nb + b->no + b->ni ? calloc(1, sizeof *o) : NULL; if (!o) { free(b->mem); free(b->tex); free(b); return; } o->kind = OP_BIND; o->bind = b; queue_push(q, o); }
F(q_UpdateTileMappings) {
    Queue *q = P(Queue, 0); Res *r = ready_res(P(void, 1)); u32 nr = U32(2), ng = U32(6); const TileAt *at = P(TileAt, 3); const TileSize *sz = P(TileSize, 4); MemHeap *h = as(P(void, 5), K_HEAP); const u32 *fl = P(u32, 7), *off = P(u32, 8), *cnt = P(u32, 9); if (!r || !r->tiles || !nr) return 0; if (h && !heap_ready(h)) { warn("UpdateTileMappings: hết bộ nhớ cho heap"); return 0; } u64 all = 0; static const TileAt zero; const TileSize whole = { r->tiles->total, 0, 0, 0, 0 }, one = { 1, 0, 0, 0, 0 };
    for (u32 i = 0; i < nr; i++) all += sz ? sz[i].n : at ? 1 : r->tiles->total;
    if (all > 1 << 24) return 0;
    Bind *b = bind_new(r, (u32)all); if (!b) return 0; u32 g = 0, used = 0;
    for (u32 i = 0; i < nr; i++) { const TileAt *a = at ? &at[i] : &zero; const TileSize *s = sz ? &sz[i] : at ? &one : &whole; for (u32 k = 0; k < s->n; k++) {
        while (ng && g + 1 < ng && cnt && used >= cnt[g]) { g++; used = 0; } u32 f = fl && ng ? fl[g] : 0, t = tile_index(r, a, s, k), src = off && ng ? off[g] + (f & 4 ? 0 : used) : used; used++; if (t == ~0u || f & 2) continue; bind_tile(b, r, t, f & 1 ? NULL : h, src); } }
    bind_push(q, b); return 0;
}
F(q_CopyTileMappings) {
    Queue *q = P(Queue, 0); Res *d = ready_res(P(void, 1)), *s = ready_res(P(void, 3)); const TileAt *da = P(TileAt, 2), *sa = P(TileAt, 4); const TileSize *z = P(TileSize, 5); if (!d || !s || !d->tiles || !s->tiles || !da || !sa || !z || z->n > 1 << 24) return 0; Bind *b = bind_new(d, z->n); if (!b) return 0;
    for (u32 k = 0; k < z->n; k++) { u32 i = tile_index(d, da, z, k), j = tile_index(s, sa, z, k); if (i != ~0u && j != ~0u) bind_tile(b, d, i, s->tiles->map[j].heap, s->tiles->map[j].at); } bind_push(q, b); return 0;
}
F(cl_CopyTiles) {
    DIRECT; List *l = L; VKL; Res *r = ready_res(P(void, 1)), *b = ready_res(P(void, 4)); const TileAt *a = P(TileAt, 2); const TileSize *z = P(TileSize, 3); u64 off = arg(c, 5); u32 fl = U32(6); if (!r || !r->tiles || !b || !b->buf || !a || !z || !(fl & 6)) return 0; bool in = fl & 2;
    for (u32 k = 0; k < z->n && off + (k + 1ull) * TILE <= b->d.w; k++) {
        u32 i = tile_index(r, a, z, k); if (i == ~0u) continue; u64 bo = off + (u64)k * TILE, x = 0; if (r->buf) { u64 at = (u64)i * TILE, n = MIN((u64)TILE, r->d.w - at); if (in) copy_buf(l, r, at, b, bo, n); else copy_buf(l, b, bo, r, at, n); continue; }
        VkSparseImageMemoryBind w; if (!tile_where(r, i, &w, &x)) { warn("CopyTiles với phần mip gộp: Windows cũng không cho"); continue; } xfer(l, in ? r : b);
        VkBufferImageCopy2 q = VKS(VkBufferImageCopy2, BUFFER_IMAGE_COPY_2), .bufferOffset = bo, .bufferRowLength = r->tiles->w, .bufferImageHeight = r->tiles->h, .imageSubresource = { w.subresource.aspectMask, w.subresource.mipLevel, w.subresource.arrayLayer, 1 }, .imageOffset = w.offset, .imageExtent = w.extent };
        detail_touch(r, in ? 1 : 2);
        if (in) { VkCopyBufferToImageInfo2 e = VKS(VkCopyBufferToImageInfo2, COPY_BUFFER_TO_IMAGE_INFO_2), .srcBuffer = b->buf, .dstImage = r->img, .dstImageLayout = VK_IMAGE_LAYOUT_GENERAL, .regionCount = 1, .pRegions = &q }; 
            load_upload(v,l->cb,&e,r->fmt,MAX(r->f->bw,1u),MAX(r->f->bh,1u),r->f->bytes,list_family(l));
        }
        else { VkCopyImageToBufferInfo2 e = VKS(VkCopyImageToBufferInfo2, COPY_IMAGE_TO_BUFFER_INFO_2), .srcImage = r->img, .srcImageLayout = VK_IMAGE_LAYOUT_GENERAL, .dstBuffer = b->buf, .regionCount = 1, .pRegions = &q }; v->vkCmdCopyImageToBuffer2(l->cb, &e); }
    }
    return 0;
}

// ======== hàng đợi và fence ========
// Một màu, GENERAL, LOAD/STORE, không resolve, viewMask 0, cả mip. So nốt các trường thay đổi.
static bool join_match(const List *a, const List *b) {
    const Desc *x = a->rt, *y = b->rt;
    return a != b && a->o.dev == b->o.dev && x->h == y->h && x->res == y->res &&
        x->fmt == y->fmt && x->off == y->off && x->size == y->size &&
        x->layers == y->layers && x->layer == y->layer && x->mip == y->mip;
}
static void scene_batch12(Queue *q, QOp *op, void **lists, u32 count) {
    SceneHistory *h = q->scene;
    SceneLog *log = &h->frame;
    h->counts.lists += count;
    for (u32 i = 0; i < count; i++) {
        List *l = as(lists[i],K_LIST);
        if (l && l->scene) scene_count_add(&h->counts,&l->scene->counts);
        if (log->error) continue;
        if (!l || l->open || l->bundle || !l->cb || l->bad) log->error = "danh sách không hợp lệ";
        else scene_submit12(log,l);
    }
    if (log->error || !scene_enabled()) return;
    // Các danh sách phụ giữ nguyên. Cảnh, hậu kỳ và HUD phải cùng nằm ở cuối.
    if (!count || op->n != count) { h->fallback = "lô có lệnh phụ"; return; }
    List *l = lists[count-1];
    SceneList *s = l->scene;
    if (!s->variant) { h->fallback = s->fallback; return; }
    SceneImage back = log->draws[log->n-1].color;
    if (s->width != (u32)optics_size(back.w,s->mode,image_level[IMAGE_TILE]) ||
        s->height != (u32)optics_size(back.h,s->mode,image_level[IMAGE_TILE]) ||
        s->mode != image_level[IMAGE_OPTICS] ||
        !scene_matches(h,back,screen_w,screen_h,s->mode,image_level[IMAGE_TILE])) {
        h->fallback = "mẫu đã đổi"; return;
    }
    for (u32 j = 0; j < s->log.draws[s->post].count; j++) {
        const Desc *srv = s->slots[s->post][j];
        if (srv->h != s->expected[j]) { h->fallback = "SRV đã đổi"; return; }
    }
    if (s->uav && s->uav->h != s->expected_uav) { h->fallback = "UAV đã đổi"; return; }
    if (op->cb[count-1] != l->cb) { h->fallback = "danh sách đã ghép"; return; }
    op->cb[count-1] = s->variant;
    if (h->samples < 9 || s->readback || h->summary.frames == 299)
        fprintf(stderr,"tachcanh D12 physical=%ux%u depth=%ux%u post=%d hud=%d compute=%d readback=%d\n",
            s->width,s->height,s->depth_w,s->depth_h,s->post,s->post+1,!!s->uav,!!s->readback);
    h->filtered = back.generation;
}
F(execute_body) {
    List *prev = NULL; bool resumed = false;
    Queue *q = P(Queue, 0); void **p = P(void *, 2); u32 n = U32(1); if (!p || !n || n > 65536) return 0;
    bool pace = q->type == 3 && q->o.dev->paced;
    QOp *o = calloc(1, sizeof *o + 2ul * n * sizeof(VkCommandBuffer));
    if (!o) return 0;
    o->kind = OP_RUN;
    o->paced = pace;
    for (u32 i = 0; i < n; i++) { List *l = as(p[i], K_LIST); if (l && l->open) { warn("ExecuteCommandLists: danh sách còn đang ghi"); free(o); Device *dev = q->o.dev; LOCK(dev->mu); device_lost_why(dev, DXGI_ERROR_INVALID_CALL); resume_queues(dev); UNLOCK(dev->mu); return 0; } if (!l || l->open || l->bundle || !l->cb || l->bad) { warn("ExecuteCommandLists: danh sách chưa đóng hoặc hỏng"); prev = NULL; continue; } 
        if (l->stats) {
            Device *dev = q->o.dev; LOCK(dev->mu); TileStats *f = &dev->frame;
            for (int j = 0; j < CUT_N; j++) f->cuts[j] += l->tally.cuts[j];
            f->load += l->tally.load; f->store += l->tally.store; f->local += l->tally.local;
            f->can_load += l->tally.can_load; f->can_store += l->tally.can_store;
            f->skip_load += l->tally.skip_load; f->skip_store += l->tally.skip_store; UNLOCK(dev->mu);
        }
        if (l->front || l->hole || l->suspend_cb) o->paced = false;
        if (l->front) o->cb[o->n++] = l->front;
        for (Hole *h = l->hole; h; h = h->next) {
            QOp *e = calloc(1, sizeof *e), *m = calloc(1, sizeof *m + 2ul * n * sizeof(VkCommandBuffer)); if (!e || !m) { free(e); free(m); break; }
            o->cb[o->n++] = h->before; queue_push(q, o); atomic_fetch_add(&h->refs, 1); e->kind = OP_HOLE; e->hole = h; queue_push(q, e); m->kind = OP_RUN; o = m;
        }
        // Cả chuỗi nằm trong một QOp, submit() chỉ chèn prologue trước cả lô.
        bool ready = l->suspend_cb && l->resume_cb && l->middle_cb && !l->hole && !l->front && l->o.dev == q->o.dev;
        bool link = ready && prev && join_match(prev, l);
        if (link) {
            o->cb[o->n - 1] = resumed ? prev->middle_cb : prev->suspend_cb;
            opt_count(OPT_GPU_JOIN, 0);
        }
        o->cb[o->n++] = link ? l->resume_cb : l->cb;
        prev = ready ? l : NULL; resumed = link;
    }
    MARK("game nop lenh", q->lane, n); queue_batch(q, o, p, n); return 0;
}
F(q_ExecuteCommandLists) {
    Device *dev = P(Queue, 0)->o.dev;
    if (dev->lost) return 0;
    i64 start = main_start(dev);
    u64 result = f_execute_body(c);
    if (start) atomic_fetch_add(&dev->execute_ns, now_ns() - start);
    return result;
}
static u32 queue_fence(Queue *q, Fence *f, u64 v, int kind) { if (!f) return E_INVALIDARG; if (q->o.dev->lost) return D3D_OK; QOp *o = calloc(1, sizeof *o); if (!o) return E_OUTOFMEMORY; o->kind = kind; o->f = f; o->v = v; MARK(kind == OP_WAIT ? "hang doi cho fence" : "hang doi bao fence", (u64)f >> 4 & 0xffff, v); atomic_fetch_add(&f->o.ref, 1ull << 32); queue_push(q, o); return D3D_OK; }
F(q_Signal) { return queue_fence(P(Queue, 0), as(P(void, 1), K_FENCE), arg(c, 2), OP_SIGNAL); }
F(q_Wait) { return queue_fence(P(Queue, 0), as(P(void, 1), K_FENCE), arg(c, 2), OP_WAIT); }
F(q_GetTimestampFrequency) { if (!P(u64, 1)) return E_INVALIDARG; *P(u64, 1) = (u64)(1e9 / (double)P(Queue, 0)->o.dev->d->props.limits.timestampPeriod + 0.5); return D3D_OK; }
F(q_GetClockCalibration) { // đọc giờ GPU bằng một lệnh ngắn, giờ CPU theo QueryPerformanceCounter
    Queue *q = P(Queue, 0); Device *dev = q->o.dev; VKD; u64 *g = P(u64, 1), *t = P(u64, 2); if (!g || !t) return E_INVALIDARG; *g = *t = 0;
    VkQueryPoolCreateInfo qi = VKS(VkQueryPoolCreateInfo, QUERY_POOL_CREATE_INFO), .queryType = VK_QUERY_TYPE_TIMESTAMP, .queryCount = 1 }; VkQueryPool qp; if (v->vkCreateQueryPool(v->h, &qi, NULL, &qp)) return E_FAIL;
    Lane *ln = &dev->lane[0]; bc_lane(0); LOCK(dev->mu); flush_submit(dev); VkCommandBufferAllocateInfo a = VKS(VkCommandBufferAllocateInfo, COMMAND_BUFFER_ALLOCATE_INFO), .commandPool = ln->pool, .commandBufferCount = 1 }; VkCommandBuffer cb; bool ok = !v->vkAllocateCommandBuffers(v->h, &a, &cb); u64 at = 0;
    if (ok) { VkCommandBufferBeginInfo b = VKS(VkCommandBufferBeginInfo, COMMAND_BUFFER_BEGIN_INFO) }; v->vkBeginCommandBuffer(cb, &b); v->vkCmdResetQueryPool(cb, qp, 0, 1); v->vkCmdWriteTimestamp2(cb, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, qp, 0); v->vkEndCommandBuffer(cb); submit(dev, ln, &cb, 1); at = ln->sent; } UNLOCK(dev->mu);
    if (ok) { VkSemaphoreWaitInfo w = VKS(VkSemaphoreWaitInfo, SEMAPHORE_WAIT_INFO), .semaphoreCount = 1, .pSemaphores = &ln->tl, .pValues = &at }; wait_timeline(v, &w); v->vkGetQueryPoolResults(v->h, qp, 0, 1, 8, g, 8, VK_QUERY_RESULT_64_BIT | VK_QUERY_RESULT_WAIT_BIT); LOCK(dev->mu); v->vkFreeCommandBuffers(v->h, ln->pool, 1, &cb); UNLOCK(dev->mu); }
    v->vkDestroyQueryPool(v->h, qp, NULL); u64 fn = api_address("kernel32", "QueryPerformanceCounter"); if (fn && self) { u64 r[1] = { (u64)t }; guest_call(&self->cpu, fn, 1, r); } return ok ? D3D_OK : E_FAIL;
}
F(q_GetDesc) { Queue *q = P(Queue, 0); u32 *o = P(u32, 1); o[0] = q->type; o[1] = (u32)q->prio; o[2] = q->flags; o[3] = q->node; return arg(c, 1); }
static u32 queue_new(Cpu *c, const Guid *iid, void **out) {
    Device *dev = P(Device, 0); const u32 *d = P(u32, 1); LOST(dev, out); if (out) *out = NULL; if (!d || d[0] > 6 || d[0] == 1 || (d[1] && d[1] != 100 && d[1] != 10000) || d[2] & ~3u || NODE_BAD(d[3])) return E_INVALIDARG; Queue *q = com_new(sizeof *q, K_QUEUE, dev); if (!q) return E_OUTOFMEMORY; q->type = d[0]; q->prio = (i32)d[1]; q->flags = d[2]; q->node = d[3] ? d[3] : 1; q->tail = &q->head; q->lane = dev->lane_of[q->type & 3];
    if (!q->type && scene_enabled()) q->scene = calloc(1,sizeof *q->scene);
    LOCK(dev->mu); q->next = dev->queues; dev->queues = q; UNLOCK(dev->mu); return com_give(q, iid, out);
}
F(dev_CreateCommandQueue) { return queue_new(c, P(Guid, 2), P(void *, 3)); }
F(dev_CreateCommandQueue1) { return queue_new(c, P(Guid, 3), P(void *, 4)); }
F(dev_CreateShaderCacheSession) { if (P(void *, 3)) *P(void *, 3) = NULL; return DXGI_ERROR_UNSUPPORTED; } // khớp với cờ 0 ở D3D12_FEATURE_SHADER_CACHE
F(dev_ShaderCacheControl) { (void)c; return DXGI_ERROR_UNSUPPORTED; }
// Chưa hỗ trợ khôi phục cấu trúc DXR hoặc trạng thái driver đã tuần tự hóa.
F(dev_CheckDriverMatchingIdentifier) {
    (void)c;
    return 1; // D3D12_DRIVER_MATCHING_IDENTIFIER_UNSUPPORTED_TYPE
}
F(dev_EnumerateMetaCommands) {
    u32 *count = P(u32, 1);
    if (!count) return E_INVALIDARG;
    *count = 0;
    return D3D_OK;
}
// Không có meta command. Windows giữ nguyên các đầu ra khi không tìm được GUID.
F(dev_EnumerateMetaCommandParameters) {
    (void)c;
    return DXGI_ERROR_UNSUPPORTED;
}
F(dev_CreateMetaCommand) {
    (void)c;
    return DXGI_ERROR_UNSUPPORTED;
}
F(child_GetProtectedResourceSession) {
    void **out = P(void *, 2);
    if (!out) return E_POINTER;
    *out = NULL;
    return DXGI_ERROR_NOT_FOUND;
}
F(dev_Removed) { Device *dev = P(Device, 0); return dev->lost ? dev->reason : D3D_OK; }
F(dev_RemoveDevice) { Device *dev = P(Device, 0); LOCK(dev->mu); device_lost_why(dev, DXGI_ERROR_DEVICE_REMOVED); resume_queues(dev); UNLOCK(dev->mu); return 0; }
// Game có thể tự quay hỏi fence thay vì đăng ký event.
static void poll_copy(Fence *f, u64 target) {
    Device *dev = f->o.dev;
    if (!dev->paced || dev->lost || f->sent >= target || f->value >= target) return;
    for (Queue *q = dev->queues; q; q = q->next) {
        if (q->type != 3) continue;
        for (QOp *s = q->head; s; s = s->next) {
            if (s->kind != OP_SIGNAL || s->f != f || s->v < target) continue;
            if (!s->polled) {
                s->polled = true;
                resume_queues(dev);
            }
            return;
        }
    }
}
F(f_GetCompletedValue) { Fence *f = P(Fence, 0); Device *dev = f->o.dev; LOCK(dev->mu); if (dev->done) settle(dev); u64 v = dev->lost ? ~0ull : f->value; if (dev->paced) poll_copy(f,v+1); UNLOCK(dev->mu); if (atomic_load_explicit(&mark_end, memory_order_relaxed)) { static __thread u64 was; if (was != ((u64)f ^ v)) { was = (u64)f ^ v; MARK("game hoi fence", (u64)f >> 4 & 0xffff, v); } } return v; }
static void wait_done(Device *dev, _Atomic int *left) { LOCK(dev->mu); while (atomic_load(left) > 0) { settle(dev); if (atomic_load(left) <= 0) break; pthread_cond_wait(&dev->cv, &dev->mu); } UNLOCK(dev->mu); }
static u32 fence_watch(Fence *f, u64 v, u64 ev, _Atomic int *done, Multi *multi) { // báo event, hoặc giảm bộ đếm, khi fence tới v
    Device *dev = f->o.dev; LOCK(dev->mu); if (dev->done) settle(dev); bool now = dev->lost || f->value >= v; Waiter *w = now ? NULL : calloc(1, sizeof *w); if (w) { w->v = v; w->ev = ev; w->done = done; w->multi = multi; w->from = now_ns(); MARK(ev ? "game cho fence bang event" : "game ngu cho fence", (u64)f >> 4 & 0xffff, v); w->next = f->wait; f->wait = w; if (dev->paced && dev->deferred) resume_queues(dev); else if (dev->held) pump(dev); } UNLOCK(dev->mu);
    if (now) waiter_fire(&(Waiter){ .ev = ev, .done = done, .multi = multi });
    return now || w ? D3D_OK : E_OUTOFMEMORY;
}
F(f_SetEventOnCompletion) { Fence *f = P(Fence, 0); if (arg(c, 2)) return fence_watch(f, arg(c, 1), arg(c, 2), NULL, NULL); _Atomic int left = 1; u32 e = fence_watch(f, arg(c, 1), 0, &left, NULL); if (!e) wait_done(f->o.dev, &left); return e; }
F(f_Signal) { Fence *f = P(Fence, 0); Device *dev = f->o.dev; LOCK(dev->mu); if (dev->lost) { UNLOCK(dev->mu); return D3D_OK; } fence_set(f, arg(c, 1)); f->sent = f->value; f->at = 0; resume_queues(dev); pthread_cond_broadcast(&dev->cv); UNLOCK(dev->mu); return D3D_OK; }
F(f_GetCreationFlags) { return P(Fence, 0)->flags; }
F(dev_CreateFence) { void **out = P(void *, 4); LOST(P(Device, 0), out); if (U32(2) & ~7u) { if (out) *out = NULL; return E_INVALIDARG; } Fence *f = com_new(sizeof *f, K_FENCE, P(Device, 0)); if (!f) return E_OUTOFMEMORY; f->value = f->sent = arg(c, 1); f->flags = U32(2); LOCK(fence_mu); f->next = fences; fences = f; UNLOCK(fence_mu); return com_give(f, P(Guid, 3), P(void *, 4)); }
F(dev_SetEventOnMultipleFenceCompletion) { // flags 1: chỉ cần một fence. Có event thì trả về ngay, không thì chờ tại đây
    void **p = P(void *, 1); u64 *v = P(u64, 2), ev = arg(c, 5); u32 n = U32(3); const bool any = U32(4) & 1; if (!p || !v || !n || U32(4) > 1) return E_INVALIDARG; for (u32 i = 0; i < n; i++) if (!as(p[i], K_FENCE)) return E_INVALIDARG;
    if (ev) {
        Multi *m = calloc(1, sizeof *m); if (!m) return E_OUTOFMEMORY; atomic_init(&m->left, any ? 1 : (int)n); atomic_init(&m->refs, (int)n); m->ev = ev;
        for (u32 i = 0; i < n; i++) { u32 e = fence_watch(p[i], v[i], 0, NULL, m); if (e) { multi_drop(m, (int)(n - i)); return e; } } return D3D_OK;
    }
    while (any && n > 1) { for (u32 i = 0; i < n; i++) { Fence *f = p[i]; LOCK(f->o.dev->mu); settle(f->o.dev); poll_copy(f,v[i]); bool ok = f->value >= v[i] || f->o.dev->lost; UNLOCK(f->o.dev->mu); if (ok) return D3D_OK; } struct timespec t = { 0, 500000 }; nanosleep(&t, NULL); }
    _Atomic int left = 0; for (u32 i = 0; i < n; i++) { atomic_fetch_add(&left, 1); u32 e = fence_watch(p[i], v[i], 0, &left, NULL); if (e) return e; } wait_done(P(Device, 0), &left); return D3D_OK;
}

// ======== thiết bị ========
F(dev_GetNodeCount) { return 1; }
F(dev_GetIncrement) { return sizeof(Desc); }
F(dev_GetAdapterLuid) { *P(u64, 1) = 0x5647; return arg(c, 1); } // cùng số với DXGI_ADAPTER_DESC trong nt_dxgi.c
F(dev_GetCustomHeapProperties) { static const u32 page[4] = { 0, 1, 2, 3 }; HeapProps *o = P(HeapProps, 1); u32 t = U32(3); *o = (HeapProps){ 4, page[t & 3], 1, 1, 1 }; return arg(c, 1); }
// Tạo tài nguyên theo đúng luật của Windows. heap NULL: committed. state: trạng thái đầu, ~0 khi chương trình đưa layout kiểu mới
static u32 res_open(Device *dev, const void *desc, const HeapProps *hp, u32 hflags, MemHeap *heap, u64 off, u32 state, const ClearValue *clear, Res **out) {
    *out = NULL; if (dev->lost) return DXGI_ERROR_DEVICE_REMOVED; if (!desc) return E_INVALIDARG;
    ResDesc d = { 0 }; memcpy(&d, desc, 52); if (heap) hp = &heap->d.p; else if (heap_props_check(hp) || hflags & ~0x1fefu) return E_INVALIDARG;
    u32 e = res_check(&d); if (!e) e = res_rules(&d); if (!e) e = clear_check(&d, clear); if (!e && state != ~0u) e = state_check(hp, state); if (e) return e;
    if (d.dim != 1 && d.layout && !(d.layout == 1 && d.flags & 0x10)) return E_INVALIDARG; // xếp theo hàng chỉ dành cho ảnh dùng chung giữa hai GPU
    if (d.flags & 4 && (hp->type == 2 || hp->type == 3)) return E_INVALIDARG;
    if (heap) { const u64 al = d.align ? d.align : d.samples > 1 ? 4 << 20 : 65536; if (off % al || heap->d.align < al || !heap_allows(heap->d.flags, &d)) return E_INVALIDARG; }
    e = res_new(dev, &d, heap ? NULL : hp, heap ? heap->d.flags : hflags, heap, off, out); if (e) return e;
    if (!heap) (*out)->hflags = (hflags & ~(0x1000u | HF_NO_BUFFER | HF_NO_TARGET | HF_NO_PLAIN)) | heap_flags_of(&d);
    return D3D_OK;
}
static u32 res_give(u32 e, Res *r, const Guid *iid, void **out) { if (e) { if (out) *out = NULL; return e; } if (!out) { com_put(r); return 1; } return com_give(r, iid, out); } // out NULL: chỉ kiểm, S_FALSE
F(dev_CreateCommittedResource) { Res *r; u32 e = res_open(P(Device, 0), P(void, 3), P(HeapProps, 1), U32(2), NULL, 0, U32(4), P(ClearValue, 5), &r); return res_give(e, r, P(Guid, 6), P(void *, 7)); }
F(dev_CreateCommittedResource1) { Res *r; u32 e = res_open(P(Device, 0), P(void, 3), P(HeapProps, 1), U32(2), NULL, 0, U32(4), P(ClearValue, 5), &r); return res_give(e, r, P(Guid, 7), P(void *, 8)); } // tham số của CreateCommittedResource2 xếp y như vậy
F(dev_CreateCommittedResource3) { Res *r; u32 e = res_open(P(Device, 0), P(void, 3), P(HeapProps, 1), U32(2), NULL, 0, ~0u, P(ClearValue, 5), &r); return res_give(e, r, P(Guid, 9), P(void *, 10)); } // layout đầu không cần nhớ: ảnh nào cũng ở GENERAL
static MemHeap *heap_new(Device *dev, const HeapDesc *d, u32 *e) {
    VKD; if (dev->lost) { *e = DXGI_ERROR_DEVICE_REMOVED; return NULL; } if ((*e = heap_check(d))) return NULL; MemHeap *h = com_new(sizeof *h, K_HEAP, dev); if (!h) { *e = E_OUTOFMEMORY; return NULL; } h->d = *d; if (!h->d.align) h->d.align = 65536; h->d.p.create = h->d.p.visible = 1; h->kind = heap_kind(&d->p);
    // Loại bộ nhớ hợp với cả buffer lẫn ảnh thường, ảnh đích vẽ, ảnh chiều sâu; thiếu thì bỏ bớt theo cờ của heap
    VkMemoryRequirements q = { align_up(d->size, 65536), MAX(h->d.align, 65536u), ~0u }, r; ResDesc b = { .dim = 1, .w = 65536, .h = 1, .layers = 1, .mips = 1, .samples = 1, .layout = 1 }; bool only_buf = (d->flags & 0xC4) == 0xC0 || h->kind != MEM_GPU; // DENY_RT_DS_TEXTURES 0x40, DENY_NON_RT_DS_TEXTURES 0x80, DENY_BUFFERS 4
    if (!(d->flags & 4) && res_req(dev, &b, &r)) q.memoryTypeBits &= r.memoryTypeBits;
    if (!only_buf) for (int k = 0; k < 3; k++) { if (k < 2 ? d->flags & 0x40 : d->flags & 0x80) continue; ResDesc t = { .dim = 3, .w = 256, .h = 256, .layers = 1, .mips = 1, .samples = 1, .fmt = k == 1 ? 40 : 28, .flags = k == 0 ? 1 : k == 1 ? 2 : 0 }; if (!res_req(dev, &t, &r)) continue; h->grain = MAX(h->grain, (u32)r.alignment); if (q.memoryTypeBits & r.memoryTypeBits) q.memoryTypeBits &= r.memoryTypeBits; }
    h->need = q; h->only_buf = only_buf; detail_heap(h);
    h->fine = opt_on(OPT_VRAM_FINE) && vram_buffer_heap(d->p.type, d->flags, tier_of(dev));
    bool compact = h->fine || (opt_on(OPT_VRAM_HEAP) && vram_buffer_heap(d->p.type, d->flags, tier_of(dev)));
    if ((compact || ((opt_on(OPT_MEM_PAGES) || opt_on(OPT_MEM_DYNAMIC)) && only_buf && d->p.type == 1 && d->flags == 0xc0)) &&
        dev->sparse_buf && !tier_of(dev) && v->f.sparseResidencyAliased &&
        q.size >= ((compact ? 4ull : 16ull) << 20) && q.size <= v->props.limits.sparseAddressSpaceSize &&
        q.size <= (u64)v->gpu_memory_mb << 20)
        h->pages = calloc(page_count(h), sizeof *h->pages);
    if (!h->pages && (compact || ((opt_on(OPT_MEM_CHUNK) || opt_on(OPT_MEM_DYNAMIC)) && d->p.type == 1 && d->flags == 0xc0)) &&
        !tier_of(dev) && q.size > BUFFER_CHUNK && q.size <= (u64)v->gpu_memory_mb << 20 &&
        q.alignment && !(BUFFER_CHUNK % q.alignment))
        h->chunks = calloc(chunk_count(h),sizeof *h->chunks);
    h->compact = compact && (h->pages || h->chunks);
    if (!h->fine && !h->pages && !h->chunks && !opt_on(OPT_MEM_DYNAMIC) && !opt_on(OPT_MEM_SINGLE) && !heap_ready(h)) { com_put(h); *e = E_OUTOFMEMORY; return NULL; } if (q.size > (u64)v->gpu_memory_mb << 20) { com_put(h); *e = E_OUTOFMEMORY; return NULL; } return h;
}
F(dev_CreateHeap) { u32 e = 0; MemHeap *h = heap_new(P(Device, 0), P(HeapDesc, 1), &e); if (!h) { if (P(void *, 3)) *P(void *, 3) = NULL; return e; } return com_give(h, P(Guid, 2), P(void *, 3)); }
F(dev_CreateHeap1) { u32 e = 0; MemHeap *h = heap_new(P(Device, 0), P(HeapDesc, 1), &e); if (!h) { if (P(void *, 4)) *P(void *, 4) = NULL; return e; } return com_give(h, P(Guid, 3), P(void *, 4)); }
F(dev_CreatePlacedResource) { MemHeap *h = as(P(void, 1), K_HEAP); Res *r = NULL; u32 e = h ? res_open(P(Device, 0), P(void, 3), NULL, 0, h, arg(c, 2), U32(4), P(ClearValue, 5), &r) : E_INVALIDARG; return res_give(e, r, P(Guid, 6), P(void *, 7)); } // tham số của CreatePlacedResource1 xếp y như vậy
F(dev_CreatePlacedResource2) { MemHeap *h = as(P(void, 1), K_HEAP); Res *r = NULL; u32 e = h ? res_open(P(Device, 0), P(void, 3), NULL, 0, h, arg(c, 2), ~0u, P(ClearValue, 5), &r) : E_INVALIDARG; return res_give(e, r, P(Guid, 8), P(void *, 9)); }
static bool alloc_one(Device *dev, const void *desc, u64 *al, u64 *size) {
    ResDesc r = { 0 }; memcpy(&r, desc, 52); if (r.dim >= 2 && r.dim <= 4 && r.w && r.h && r.layers) { u32 m = max_mips(&r); if (r.mips > m) r.mips = (u16)m; } // số mip thừa không làm Windows báo sai
    VkMemoryRequirements q; if (res_check(&r) || res_rules(&r) || r.layout == 2 || r.layout == 3 || !res_req(dev, &r, &q)) return false;
    u64 a = r.samples > 1 && r.align != 65536 ? 4 << 20 : 65536; if (r.align == 4096 && q.alignment <= 4096) a = 4096;
    if (r.samples > 1 && r.align == 65536 && (q.alignment > 65536 || q.size > 4 << 20)) return false;
    *al = MAX(a, q.alignment); *size = align_up(q.size, *al); return true;
}
static void alloc_info(Device *dev, const u8 *d, u32 n, size_t step, u64 *out, u64 *each) { // out: tổng, căn lề. each: {lệch, căn lề, cỡ} từng cái
    u64 at = 0, al = n == 1 ? 0 : 65536; bool bad = !d;
    for (u32 i = 0; i < n && !bad; i++) { u64 a, z; if (!alloc_one(dev, d + step * i, &a, &z)) { bad = true; break; } at = align_up(at, a); if (each) { each[3 * i] = at; each[3 * i + 1] = a; each[3 * i + 2] = z; } at += z; al = MAX(al, a); }
    out[0] = bad ? ~0ull : at; out[1] = bad ? 65536 : al;
}
F(dev_GetResourceAllocationInfo) { alloc_info(P(Device, 0), P(u8, 4), U32(3), 56, P(u64, 1), NULL); return arg(c, 1); }
F(dev_GetResourceAllocationInfo1) { alloc_info(P(Device, 0), P(u8, 4), U32(3), 56, P(u64, 1), P(u64, 5)); return arg(c, 1); }
F(dev_GetResourceAllocationInfo2) { alloc_info(P(Device, 0), P(u8, 4), U32(3), 72, P(u64, 1), P(u64, 5)); return arg(c, 1); }
// Ảnh video: mỗi mặt phẳng một định dạng, mặt màu nhỏ bằng nửa
static bool video_format(u32 f, u32 *planes, u32 fmt[2], u32 bytes[2]) {
    static const struct { u8 f, planes, fmt[2], bytes[2]; } t[] = { { 100, 1, { 100 }, { 4 } }, { 101, 1, { 101 }, { 4 } }, { 102, 1, { 102 }, { 8 } }, { 103, 2, { 60, 48 }, { 1, 2 } }, { 104, 2, { 53, 33 }, { 2, 4 } }, { 105, 2, { 53, 33 }, { 2, 4 } }, { 106, 2, { 60, 48 }, { 1, 2 } }, { 107, 1, { 107 }, { 2 } }, { 108, 1, { 108 }, { 4 } }, { 109, 1, { 109 }, { 4 } } };
    for (int i = 0; i < COUNT(t); i++) if (t[i].f == f) { *planes = t[i].planes; for (int k = 0; k < 2; k++) { fmt[k] = t[i].fmt[k]; bytes[k] = t[i].bytes[k]; } return true; }
    return false;
}
F(dev_GetCopyableFootprints) {
    ResDesc d = { 0 }; Placed *p = P(Placed, 5); u32 *rows = P(u32, 6); u64 *rs = P(u64, 7), *total = P(u64, 8), base = arg(c, 4), at = 0, end = 0; u32 first = U32(2), n = U32(3), planes = 1, vf[2], vb[2]; bool bad = !P(void, 1), video = false;
    if (!bad) {
        memcpy(&d, P(void, 1), 52); video = d.dim == 3 && video_format(d.fmt, &planes, vf, vb);
        if (video) bad = !d.w || !d.h || !d.layers || d.w > 16384 || d.h > 16384 || (planes > 1 && (d.w | d.h) & 1) || !d.samples || d.mips > max_mips(&d);
        else { u32 m = d.dim >= 2 && d.dim <= 4 && d.w && d.h && d.layers ? max_mips(&d) : 0, ask = d.mips; if (m && d.mips > m) d.mips = (u16)m; bad = res_check(&d) != 0; if (ask > m && m) d.mips = (u16)ask; }
    }
    const DxFmt *f = bad || d.dim == 1 || video ? NULL : dx_format(d.fmt); const bool ds = f && f->depth && fmt_aspect(f->depth) == 6; if (ds) planes = 2;
    const u32 nl = d.dim == 4 ? 1 : d.layers, all = bad ? 0 : d.dim == 1 ? 1 : (u32)d.mips * nl * planes; if (first >= all || n > all - first || (d.dim != 1 && !f && !video)) bad = true;
    if (bad) { if (p) memset(p, 0xff, n * sizeof *p); if (rows) memset(rows, 0xff, n * 4ul); if (rs) memset(rs, 0xff, n * 8ul); if (total) *total = ~0ull; return 0; }
    for (u32 i = 0; i < n; i++) {
        const u32 s = first + i, mip = s % d.mips, plane = s / (d.mips * nl); Footprint o = { 0, (u32)d.w, 1, 1, 0 }; u64 row = d.w; u32 r = 1; const u32 bw = f ? MAX(f->bw, 1u) : 1, bh = f ? MAX(f->bh, 1u) : 1;
        if (d.dim != 1) {
            u32 w = MAX((u32)(d.w >> MIN(mip, 31u)), 1u), h = MAX(d.h >> MIN(mip, 31u), 1u), one = video ? vb[plane] : ds ? plane ? 1 : 4 : f->bytes; if (video && plane) { w = (w + 1) / 2; h = (h + 1) / 2; }
            o.fmt = video ? vf[plane] : ds ? plane ? 60 : 39 : d.fmt; o.w = (u32)align_up(w, bw); o.h = (u32)align_up(h, bh); o.d = d.dim == 4 ? MAX((u32)d.layers >> MIN(mip, 31u), 1u) : 1; row = (u64)(o.w / bw) * one; r = o.h / bh;
        }
        o.pitch = (u32)align_up(row, planes > 1 ? 512 : 256); at = align_up(at, 512); if (p) p[i] = (Placed){ base + at, o }; if (rows) rows[i] = r; if (rs) rs[i] = row; end = at + (u64)o.pitch * ((u64)r * o.d - 1) + row; at += (u64)o.pitch * r * o.d; // chỗ đầu tiên là base đúng như chương trình đưa, dù lẻ
    }
    if (total) *total = end;
    return 0;
}
F(dev_CreateQueryHeap) {
    Device *dev = P(Device, 0); VKD; const u32 *d = P(u32, 1); LOST(dev, P(void *, 3)); if (!d || !d[1] || d[1] > 1 << 20 || NODE_BAD(d[2])) return E_INVALIDARG; static const u8 kind[6] = { 0, 1, 2, 3, 0, 1 }; if (d[0] > 5 || d[0] == 4) return E_INVALIDARG; int k = kind[d[0]]; bool blind = (k == 2 && (!v->f.pipelineStatisticsQuery || getenv("VIGIL_D12_CPU_STATS"))) || (k == 3 && !v->xfb);
    QHeap *q = com_new(sizeof *q, K_QHEAP, dev); if (!q) return E_OUTOFMEMORY; q->type = d[0]; q->n = d[1]; q->used = calloc(1, q->n); q->vk = k == 0 ? VK_QUERY_TYPE_OCCLUSION : k == 1 ? VK_QUERY_TYPE_TIMESTAMP : k == 2 ? VK_QUERY_TYPE_PIPELINE_STATISTICS : VK_QUERY_TYPE_TRANSFORM_FEEDBACK_STREAM_EXT;
    if (blind && k == 2) {
        q->sum = buf_make(dev, (u64)q->n * 88, 1);
        if (!q->sum || !q->used) { com_put(q); return E_OUTOFMEMORY; }
        memset(q->used, 2, q->n);
    }
    VkQueryPoolCreateInfo i = VKS(VkQueryPoolCreateInfo, QUERY_POOL_CREATE_INFO), .queryType = q->vk, .queryCount = q->n, .pipelineStatistics = k == 2 ? 0x7FF : 0 }; if (!q->used || (!blind && v->vkCreateQueryPool(v->h, &i, NULL, &q->pool))) { com_put(q); return E_OUTOFMEMORY; } return com_give(q, P(Guid, 2), P(void *, 3));
}
F(dev_CreateCommandSignature) {
    const struct { u32 stride, n; const u32 *a; u32 node; } *d = P(void, 1); void **out = P(void *, 4); if (!out) return 0x8000ffffu; *out = NULL; if (!d || !d->n || !d->a || d->stride & 3 || d->n > 32 || NODE_BAD(d->node)) return E_INVALIDARG;
    Root *root = as(P(void, 2), K_ROOT); u32 pat[16][4], np = 0, at = 0, kind = ~0u, off = 0, want = 0; bool wide = false;
    for (u32 i = 0; i < d->n; i++) {
        const u32 *g = d->a + 4 * i; if (kind != ~0u) return E_INVALIDARG; // lệnh vẽ phải đứng cuối
        if (g[0] <= 2 || (g[0] == 10 && mesh_ok(P(Device, 0)))) { kind = g[0]; off = at; at += g[0] == 0 ? 16 : g[0] == 1 ? 20 : 12; }
        else if (g[0] == 3) { if (g[1] >= 32) return E_INVALIDARG; at += 16; wide = true; } else if (g[0] == 4) { at += 16; wide = true; }
        else if (g[0] >= 6 && g[0] <= 8) { if (!root || g[1] >= root->d.np || root->d.p[g[1]].type != g[0] - 4) return E_INVALIDARG; at += 8; wide = true; }
        else if (g[0] == 5) { if (!root || g[1] >= root->d.np || g[1] >= 32 || root->d.p[g[1]].type != 1 || !g[3] || g[2] > root->d.p[g[1]].n || g[3] > root->d.p[g[1]].n - g[2] || np == 16) return E_INVALIDARG; for (u32 k = 0; k < np; k++) if (pat[k][1] == g[1] && pat[k][2] < g[2] + g[3] && g[2] < pat[k][2] + pat[k][3]) return E_INVALIDARG; pat[np][0] = at / 4; pat[np][1] = g[1]; pat[np][2] = g[2]; pat[np++][3] = g[3]; want |= 1u << g[1]; at += 4 * g[3]; }
        else { warn("command signature có mesh hoặc dò tia mà máy không làm được (loại %u)", g[0]); return g[0] > 10 ? E_INVALIDARG : E_NOTIMPL; }
    }
    if (kind == ~0u || d->stride < at) return E_INVALIDARG;
    bool rooted = false; for (u32 i = 0; i < d->n; i++) rooted |= d->a[4 * i] >= 5 && d->a[4 * i] <= 8; if (rooted != (P(void, 2) != NULL)) return E_INVALIDARG; // root signature đi kèm khi và chỉ khi có đổi tham số root
    if (!wide && want & ~(root ? root->want : 0)) { // các hằng bị đổi phải nằm ở uniform buffer: chia lại chỗ, chỉ được khi root signature này chưa có pipeline
        if (atomic_load(&root->used)) wide = true; // đã có pipeline theo cách chia chỗ cũ: CPU đọc tham số rồi gọi từng lệnh
        else { u32 old = root->want; root->want |= want; u32 e = root_layout(root); if (e) { root->want = old; root_layout(root); return e; } }
    }
    Sig *s = com_new(sizeof *s, K_SIG, P(Device, 0)); if (!s) return E_OUTOFMEMORY;
    s->stride = d->stride; s->kind = kind; s->off = off; s->npat = np; memcpy(s->pat, pat, sizeof pat); if (np || (wide && root)) { s->root = root; com_ref(root); } s->wide = wide; s->nargs = d->n; memcpy(s->args, d->a, d->n * 16ul); return com_give(s, P(Guid, 3), out);
}
// Handle dùng chung: chỉ trong một tiến trình. Handle là một event thật để CloseHandle chạy đúng; bảng nhớ nó trỏ tới đối tượng nào
static struct { u64 h; Com *o; u16 name[128]; } shared[64]; static int shared_n;
F(dev_CreateSharedHandle) {
    Com *o = P(Com, 1); u64 *out = P(u64, 5); const u16 *name = P(u16, 4); if (!out) return E_INVALIDARG; *out = 0; if (!as(o, K_RES) && !as(o, K_HEAP) && !as(o, K_FENCE)) return E_INVALIDARG;
    bool ok = o->kind == K_FENCE ? ((Fence *)o)->flags & 1 : o->kind == K_HEAP ? ((MemHeap *)o)->d.flags & 1 : ((Res *)o)->hflags & 1; if (!ok) return E_INVALIDARG; // phải tạo với cờ SHARED
    u64 fn = api_address("kernel32", "CreateEventA"), a[4] = { 0, 1, 0, 0 }, h = fn && self ? guest_call(&self->cpu, fn, 4, a) : 0; if (!h) return E_OUTOFMEMORY;
    LOCK(priv_mu); int k = 0; while (k < shared_n && shared[k].h != h) k++; if (k == COUNT(shared)) { UNLOCK(priv_mu); return E_OUTOFMEMORY; } Com *old = k < shared_n ? shared[k].o : NULL; if (k == shared_n) shared_n++;
    shared[k].h = h; shared[k].o = o; atomic_fetch_add(&o->ref, 1ull << 32); memset(shared[k].name, 0, sizeof shared[k].name); for (int i = 0; name && name[i] && i < 127; i++) shared[k].name[i] = name[i]; UNLOCK(priv_mu); if (old) com_unhold(old); *out = h; return D3D_OK;
}
F(dev_OpenSharedHandle) { void **out = P(void *, 3); if (out) *out = NULL; Com *o = NULL; LOCK(priv_mu); for (int k = 0; k < shared_n; k++) if (shared[k].h == arg(c, 1)) { o = shared[k].o; com_ref(o); } UNLOCK(priv_mu); return !o ? E_INVALIDARG : com_give(o, P(Guid, 2), out); }
F(dev_OpenSharedHandleByName) {
    const u16 *n = P(u16, 1); u64 *out = P(u64, 3); if (!n || !out) return E_INVALIDARG; *out = 0; LOCK(priv_mu); for (int k = 0; k < shared_n; k++) { int i = 0; while (shared[k].name[i] && shared[k].name[i] == n[i]) i++; if (i && !shared[k].name[i] && !n[i]) *out = shared[k].h; } UNLOCK(priv_mu); return *out ? D3D_OK : 0x80070006u;
}
// Cư trú: driver có VK_EXT_pageable_device_local_memory thì Evict hạ mức ưu tiên của khối nhớ, máy thiếu chỗ sẽ đẩy nó ra trước. Chỉ đổi được khối riêng (heap, hoặc tài nguyên lớn); đồ nhỏ nằm chung khối thì chỉ ghi nhận.
static u32 resident(void *const *o, u32 n, int how, const u32 *prio) { // how: 0 Evict, 1 MakeResident, 2 đặt mức
    if (n && !o) return E_INVALIDARG;
    for (u32 i = 0; i < n; i++) {
        Res *r = as(o[i], K_RES); MemHeap *h = as(o[i], K_HEAP); GpuMem *m = r ? r->own ? &r->mem : NULL : h ? &h->mem : NULL; float *keep = r ? &r->prio : h ? &h->prio : NULL; if (!keep) continue; // descriptor heap, query heap: luôn ở trong RAM
        if (h && h->chunks) LOCK(chunk_mu);
        if (how == 2) *keep = MIN((float)(prio ? prio[i] : 0x78000000u) / (float)0xc8000000u, 1.f); // MINIMUM 0x28000000 .. MAXIMUM 0xc8000000
        if (h && h->chunks) {
            float priority = how ? *keep > 0 ? *keep : .6f : 0.f;
            if (m->mem) gpu_priority(m, priority);
            for (u32 j=0; j<chunk_count(h); j++)
                if (h->chunks[j].mem.mem) gpu_priority(&h->chunks[j].mem,priority);
            UNLOCK(chunk_mu);
        } else if (m && m->mem) gpu_priority(m, how ? *keep > 0 ? *keep : .6f : 0.f);
    }
    return D3D_OK;
}
F(dev_MakeResident) { return resident(P(void *, 2), U32(1), 1, NULL); }
F(dev_Evict) { return resident(P(void *, 2), U32(1), 0, NULL); }
F(dev_SetResidencyPriority) { return P(u32, 3) ? resident(P(void *, 2), U32(1), 2, P(u32, 3)) : E_INVALIDARG; }
F(dev_EnqueueMakeResident) { Fence *f = as(P(void, 4), K_FENCE); if (!f || resident(P(void *, 3), U32(2), 1, NULL)) return E_INVALIDARG; Device *dev = P(Device, 0); LOCK(dev->mu); fence_set(f, arg(c, 5)); f->sent = f->value; f->at = 0; resume_queues(dev); UNLOCK(dev->mu); return D3D_OK; }

#ifndef D12_MAX_SM
#define D12_MAX_SM 0x66 // mức shader cao nhất mà bộ dịch DXIL nhận
#endif
// GPU điện thoại hay thiếu khung dây (fillModeNonSolid) và ô rời (tiled): khai riêng qua CheckFeatureSupport hoặc vẽ đặc thay, không vì thế mà hạ cả mức
static u32 level_of(Device *dev) { VKD; const VkPhysicalDeviceLimits *l = &v->props.limits; bool big = dev->cap_view >= 1000000 || v->props12.maxPerStageDescriptorUpdateAfterBindSampledImages >= 500000; return v->f.geometryShader && v->f.tessellationShader && big && l->maxImageDimension2D >= 16384 && v->f.shaderStorageImageReadWithoutFormat ? 0xc000 : 0xb000; }
static VkFormatFeatureFlags2 feat(Dev *v, VkFormat f, VkFormatFeatureFlags2 *buf) { if (buf) *buf = 0; if (!f) return 0; VkFormatProperties3 q = VKS(VkFormatProperties3, FORMAT_PROPERTIES_3) }; VkFormatProperties2 p = VKS(VkFormatProperties2, FORMAT_PROPERTIES_2), .pNext = &q }; v->vkGetPhysicalDeviceFormatProperties2(v->phys, f, &p); if (buf) *buf = q.bufferFeatures; return q.optimalTilingFeatures; }
static u32 samples_ok(Dev *v, u32 fmt) { // các cỡ MSAA dùng được
    const DxFmt *f = dx_format(fmt); if (!f) return 0; VkFormat vf = f->depth && fmt_aspect(f->vk) != VK_IMAGE_ASPECT_COLOR_BIT ? f->depth : f->vk; bool z = fmt_aspect(vf) != VK_IMAGE_ASPECT_COLOR_BIT; VkFormatFeatureFlags2 t = feat(v, vf, NULL); if (!(t & (z ? VK_FORMAT_FEATURE_2_DEPTH_STENCIL_ATTACHMENT_BIT : VK_FORMAT_FEATURE_2_COLOR_ATTACHMENT_BIT))) return 1;
    VkPhysicalDeviceImageFormatInfo2 i = VKS(VkPhysicalDeviceImageFormatInfo2, PHYSICAL_DEVICE_IMAGE_FORMAT_INFO_2), .format = vf, .type = VK_IMAGE_TYPE_2D, .usage = z ? VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT : VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT }; VkImageFormatProperties2 p = VKS(VkImageFormatProperties2, IMAGE_FORMAT_PROPERTIES_2) }; return v->vkGetPhysicalDeviceImageFormatProperties2(v->phys, &i, &p) ? 1 : p.imageFormatProperties.sampleCounts;
}
static u32 format_support(Dev *v, u32 *o, bool tiled) {
    const DxFmt *f = dx_format(o[0]); o[1] = o[2] = 0; if (!o[0]) { o[1] = 1; return D3D_OK; } if (!f) return E_FAIL; VkFormatFeatureFlags2 b, t = feat(v, f->vk, &b), z = f->depth ? feat(v, f->depth, NULL) : 0; u32 s = 0, q = 0; bool atom = o[0] == 42 || o[0] == 43 || o[0] == 41;
    if (b & VK_FORMAT_FEATURE_2_UNIFORM_TEXEL_BUFFER_BIT) s |= 1;
    if (b & VK_FORMAT_FEATURE_2_VERTEX_BUFFER_BIT) s |= 2 | 8;
    if (o[0] == 42 || o[0] == 57) s |= 4;
    if (t & VK_FORMAT_FEATURE_2_SAMPLED_IMAGE_BIT) { s |= 0x20 | 0x80 | 0x100 | 0x1000 | 0x100000 | 0x800000; if (f->bw <= 1) s |= 0x10; s |= 0x40; if (t & VK_FORMAT_FEATURE_2_SAMPLED_IMAGE_FILTER_LINEAR_BIT) s |= 0x200; }
    if (t & VK_FORMAT_FEATURE_2_COLOR_ATTACHMENT_BIT) { s |= 0x4000; if (t & VK_FORMAT_FEATURE_2_COLOR_ATTACHMENT_BLEND_BIT) s |= 0x8000; if (samples_ok(v, o[0]) & ~1u) s |= 0x200000 | 0x400000 | (f->kind ? 0 : 0x40000); if (v->f.logicOp && f->kind == 2) q |= 0x100; }
    if (z & VK_FORMAT_FEATURE_2_DEPTH_STENCIL_ATTACHMENT_BIT && !f->typeless) s |= 0x10000 | 0x20; else if (z & VK_FORMAT_FEATURE_2_DEPTH_STENCIL_ATTACHMENT_BIT && (o[0] == 40 || o[0] == 45 || o[0] == 55 || o[0] == 20)) s |= 0x10000 | 0x20 | 0x200000;
    if (o[0] == 41 || o[0] == 56 || o[0] == 46 || o[0] == 21) s |= 0x400 | 0x4000000;
    if (t & VK_FORMAT_FEATURE_2_STORAGE_IMAGE_BIT) { s |= 0x2000000; if (v->f.shaderStorageImageReadWithoutFormat || atom) q |= 0x40; if (v->f.shaderStorageImageWriteWithoutFormat || atom) q |= 0x80; if (atom && t & VK_FORMAT_FEATURE_2_STORAGE_IMAGE_ATOMIC_BIT) q |= o[0] == 41 ? 8 : 0x3f; }
    if (o[0] == 28 || o[0] == 29 || o[0] == 87 || o[0] == 91 || o[0] == 24 || o[0] == 10) s |= 0x80000 | 0x1000000;
    if (tiled && t & VK_FORMAT_FEATURE_2_SAMPLED_IMAGE_BIT) q |= 0x200;
    if (f->typeless == o[0] || o[0] == 20 || o[0] == 40 || o[0] == 45 || o[0] == 55) s &= ~0x700u; // typeless và D*: lấy mẫu qua view định dạng màu
    o[1] = s; o[2] = q; return D3D_OK;
}
F(dev_CheckFeatureSupport) {
    Device *dev = P(Device, 0); VKD; u32 id = U32(1), n = U32(3), *o = P(u32, 2); if (!o) return E_INVALIDARG; bool vert_layer = v->f12.shaderOutputLayer && v->f12.shaderOutputViewportIndex, uma = v->props.deviceType != VK_PHYSICAL_DEVICE_TYPE_DISCRETE_GPU; bool f16 = v->f12.shaderFloat16 && v->f11.storageBuffer16BitAccess && v->f.shaderInt16;
#define NEED(z) if (n != (z)) return E_INVALIDARG
#define ZERO(z) NEED(z); memset(o, 0, z)
    if ((id == 1 || id == 16 || id == 24 || id == 33 || id == 10) && n >= 4 && o[0]) return E_INVALIDARG; // số thứ tự GPU: chỉ có 0
    switch (id) {
    case 0: ZERO(60); o[0] = v->f.shaderFloat64; o[1] = v->f.logicOp; o[2] = v->f12.shaderFloat16 ? 2 : 0; o[3] = tier_of(dev); o[4] = dev->cap_view >= 1000000 ? 3 : 2; o[5] = dev_ext(v, "VK_EXT_shader_stencil_export"); o[6] = v->f.shaderStorageImageReadWithoutFormat; o[9] = 40; o[13] = vert_layer; o[14] = 2; return D3D_OK;
    case 1: NEED(16); o[1] = 0; o[2] = o[3] = uma; return D3D_OK;
    case 16: NEED(20); o[1] = 0; o[2] = o[3] = uma; o[4] = 0; return D3D_OK;
    case 2: { NEED(24); u32 cnt = o[0], top = level_of(dev), best = 0; const u32 *l = *(const u32 **)(o + 2); if (!cnt || !l) return E_INVALIDARG; for (u32 i = 0; i < cnt; i++) if (l[i] <= top && l[i] > best) best = l[i]; if (!best) return E_INVALIDARG; o[4] = best; return D3D_OK; }
    case 3: NEED(12); return format_support(v, o, tier_of(dev) > 0);
    case 4: { NEED(16); if (!o[1] || o[1] > 32 || (o[0] && !dx_format(o[0]))) { o[3] = 0; return E_FAIL; } if (!o[0]) { o[3] = o[1] == 1; return D3D_OK; } o[3] = o[1] <= 32 && !(o[1] & (o[1] - 1)) && (samples_ok(v, o[0]) & o[1]) ? 1 : 0; return D3D_OK; }
    case 5: { NEED(8); u32 pl, vf[2], vb[2]; if (video_format(o[0], &pl, vf, vb)) { ((u8 *)o)[4] = (u8)pl; return D3D_OK; } const DxFmt *f = dx_format(o[0]); if (!f && o[0]) return E_INVALIDARG; ((u8 *)o)[4] = f && f->depth && fmt_aspect(f->depth) == 6 ? 2 : 1; return D3D_OK; }
    case 6: NEED(8); o[0] = o[1] = 40; return D3D_OK;
    case 7: NEED(4); if (o[0] < 0x51 || o[0] > 0x6f || (o[0] > 0x51 && o[0] < 0x60)) return E_INVALIDARG; o[0] = MIN(o[0], (u32)D12_MAX_SM); return D3D_OK;
    case 8: ZERO(24); { VkPhysicalDeviceSubgroupProperties g = VKS(VkPhysicalDeviceSubgroupProperties, PHYSICAL_DEVICE_SUBGROUP_PROPERTIES) }; VkPhysicalDeviceProperties2 p = VKS(VkPhysicalDeviceProperties2, PHYSICAL_DEVICE_PROPERTIES_2), .pNext = &g }; v->vkGetPhysicalDeviceProperties2(v->phys, &p); o[0] = D12_MAX_SM >= 0x60 && (g.supportedOperations & 0x9f) == 0x9f && (g.supportedStages & VK_SHADER_STAGE_COMPUTE_BIT); o[1] = g.subgroupSize; } o[2] = o[1]; o[3] = o[1] * 64; o[4] = 1; o[5] = v->f.shaderInt64; return D3D_OK;
    case 10: NEED(8); o[1] = 0; return D3D_OK;
    case 12: NEED(4); if (!o[0] || o[0] > 3) return E_INVALIDARG; o[0] = MIN(MAX(o[0], 1u), 2u); return D3D_OK;
    case 18: ZERO(8); o[0] = v->f.depthBounds; return D3D_OK;
    case 19: ZERO(4); return D3D_OK;
    case 20: NEED(12); if (o[0] > 6 || o[0] == 1 || (o[1] && o[1] != 100 && o[1] != 10000)) return E_INVALIDARG; o[2] = o[0] <= 3 && o[1] <= 100; return D3D_OK;
    case 21: ZERO(20); o[0] = 1; o[1] = 0; o[2] = 0xF; o[3] = 0; return D3D_OK;
    case 22: ZERO(4); return D3D_OK;
    case 23: ZERO(12); o[2] = f16 && D12_MAX_SM >= 0x62; return D3D_OK;
    case 24: NEED(8); o[1] = 0; return D3D_OK;
    case 25: ZERO(8); return D3D_OK;
    case 27: ZERO(12); return D3D_OK;
    case 30: ZERO(20); return D3D_OK;
    case 32: ZERO(8); o[0] = mesh_ok(dev) ? 10 : 0; return D3D_OK;
    case 33: NEED(8); o[1] = 0; return D3D_OK;
    case 36: ZERO(4); return D3D_OK;
    case 37: ZERO(24); o[2] = dev->img64; o[3] = v->f12.shaderSharedInt64Atomics; return D3D_OK;
    case 39: ZERO(8); return D3D_OK;
    case 40: ZERO(4); o[0] = dev->img64; return D3D_OK;
    case 41: ZERO(12); return D3D_OK;
    case 42: ZERO(24); return D3D_OK;
    case 43: ZERO(12); return D3D_OK;
    case 44: ZERO(8); o[0] = 1; return D3D_OK;
    case 45: ZERO(8); return D3D_OK;
    }
    return E_INVALIDARG;
}

static bool dev_layouts(Device *dev) {
    VKD; const VkPhysicalDeviceVulkan12Properties *p = &v->props12; static const VkDescriptorType one[6] = { VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER, VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER };
    u32 most = v->props.limits.maxBoundDescriptorSets; dev->mut = v->mutable_desc && !getenv("VIGIL_D3D12_NOMUTABLE"); // biến này chỉ để thử đường dự phòng
    if (dev->mut) { dev->set_counter = 1; dev->set_samp = 2; dev->set_static = 3; dev->nsets = 4; } else if (most >= 9) { dev->set_counter = 6; dev->set_samp = 7; dev->set_static = 8; dev->nsets = 9; } else { dev->tail = true; dev->set_counter = 5; dev->set_samp = 6; dev->set_static = 7; dev->nsets = 8; }
    dev->img64 = wide_ready(v); dev->lean = (u32)MAX(v->props.limits.minStorageBufferOffsetAlignment, 1ull); dev->texel = (u32)MAX(v->props.limits.minTexelBufferOffsetAlignment, 1ull);
    if (most < (u32)dev->nsets) { warn("driver chỉ gắn được %u descriptor set, cần %d", most, dev->nsets); return false; }
    u32 lim[7] = { MIN(p->maxPerStageDescriptorUpdateAfterBindUniformBuffers, p->maxDescriptorSetUpdateAfterBindUniformBuffers), MIN(p->maxPerStageDescriptorUpdateAfterBindStorageBuffers, p->maxDescriptorSetUpdateAfterBindStorageBuffers), MIN(p->maxPerStageDescriptorUpdateAfterBindSampledImages, p->maxDescriptorSetUpdateAfterBindSampledImages), MIN(p->maxPerStageDescriptorUpdateAfterBindStorageImages, p->maxDescriptorSetUpdateAfterBindStorageImages), 0, 0, MIN(p->maxPerStageDescriptorUpdateAfterBindSamplers, p->maxDescriptorSetUpdateAfterBindSamplers) };
    lim[4] = lim[2]; lim[5] = lim[3]; dev->cap_view = 1000000; if (dev->mut) for (int k = 0; k < 6; k++) dev->cap_view = MIN(dev->cap_view, lim[k]); else { dev->cap_view = MIN(lim[1], lim[2]); dev->cap_view = MIN(dev->cap_view, 1000000u); } dev->cap_samp = MIN(lim[6], 4000u);
    for (int k = 0; k < dev->nsets; k++) {
        if (k == dev->set_static) continue;
        bool m = dev->mut && k == 0; VkDescriptorType t = k == dev->set_samp ? VK_DESCRIPTOR_TYPE_SAMPLER : k == dev->set_counter ? VK_DESCRIPTOR_TYPE_STORAGE_BUFFER : m ? VK_DESCRIPTOR_TYPE_MUTABLE_EXT : one[k]; u32 cnt = k == dev->set_samp ? dev->cap_samp : k == dev->set_counter ? MIN(dev->cap_view, lim[1] / 2) : m ? dev->cap_view : MIN(dev->cap_view, k == 1 ? lim[1] / 2 : lim[k]); const bool aux = k == dev->set_counter; if (aux && !dev->tail) cnt = MIN(cnt, lim[1] / 2 - 1);
        // Chỉ mảng cuối được dài tùy heap.
        const VkDescriptorBindingFlags late = VK_DESCRIPTOR_BINDING_UPDATE_AFTER_BIND_BIT | VK_DESCRIPTOR_BINDING_PARTIALLY_BOUND_BIT | VK_DESCRIPTOR_BINDING_UPDATE_UNUSED_WHILE_PENDING_BIT; VkDescriptorBindingFlags f[4] = { late, late, late, late };
        VkDescriptorSetLayoutBinding b[4] = { { 0, t, cnt, VK_SHADER_STAGE_ALL, NULL } }; u32 nb = 1;
        if (aux) {
            b[0] = (VkDescriptorSetLayoutBinding){ B_SLOT, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_ALL, NULL }; if (dev->img64) b[nb++] = (VkDescriptorSetLayoutBinding){ B_IMG64, VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, IMG64_MOST, VK_SHADER_STAGE_ALL, NULL };
            b[nb++] = (VkDescriptorSetLayoutBinding){ B_COUNTER, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, dev->tail ? TAIL_COUNTERS : cnt, VK_SHADER_STAGE_ALL, NULL }; if (dev->tail) b[nb++] = (VkDescriptorSetLayoutBinding){ B_TEXEL, VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER, cnt, VK_SHADER_STAGE_ALL, NULL };
        }
        f[nb - 1] |= VK_DESCRIPTOR_BINDING_VARIABLE_DESCRIPTOR_COUNT_BIT;
        VkMutableDescriptorTypeListEXT ml = { 6, one }; VkMutableDescriptorTypeCreateInfoEXT mi = VKS(VkMutableDescriptorTypeCreateInfoEXT, MUTABLE_DESCRIPTOR_TYPE_CREATE_INFO_EXT), .mutableDescriptorTypeListCount = 1, .pMutableDescriptorTypeLists = &ml };
        VkDescriptorSetLayoutBindingFlagsCreateInfo fi = VKS(VkDescriptorSetLayoutBindingFlagsCreateInfo, DESCRIPTOR_SET_LAYOUT_BINDING_FLAGS_CREATE_INFO), .pNext = m ? &mi : NULL, .bindingCount = nb, .pBindingFlags = f }; VkDescriptorSetLayoutCreateInfo i = VKS(VkDescriptorSetLayoutCreateInfo, DESCRIPTOR_SET_LAYOUT_CREATE_INFO), .pNext = &fi, .flags = VK_DESCRIPTOR_SET_LAYOUT_CREATE_UPDATE_AFTER_BIND_POOL_BIT, .bindingCount = nb, .pBindings = b };
        VkResult r = v->vkCreateDescriptorSetLayout(v->h, &i, NULL, &dev->layout[k]); if (r) { warn("tạo descriptor set layout %d trả %d", k, r); return false; }
    }
    return true;
}
static void lanes_find(Device *dev) {
    VKD; const char *fake = getenv("VIGIL_D3D12_LAN"); dev->nlane = 1; dev->lane[0] = (Lane){ .q = v->queue, .family = v->family, .mu = &v->queue_mu, .dev = dev }; // VIGIL_D3D12_LAN=1: tách làn trên cùng một hàng đợi, để thử đồng bộ chéo trên máy chỉ có một
    for (int k = 1; k < 3; k++) {
        Lane l = { .dev = dev }; bool ok = dev_queue(v, k, &l.q, &l.family, &l.mu); if (!ok && fake && *fake == '1') { l = dev->lane[0]; ok = true; }
        if (ok && !v->bc && l.family != v->family) ok = false; // mở ảnh BC cần compute, và vùng tạm của nó không chia được giữa hai họ hàng đợi
        if (ok) { dev->lane[dev->nlane] = l; dev->lane_of[k + 1] = dev->nlane++; }
    }
    for (int k = 0; k < dev->nlane; k++) { bool had = false; for (u32 j = 0; j < nfam; j++) had |= fam[j] == dev->lane[k].family; if (!had) fam[nfam++] = dev->lane[k].family; }
    opt_unit(OPT_SYNC_BATCH, "lần nộp");
}
static Device *device_get(void) { // một ID3D12Device cho mỗi GPU, như Windows. Trả một lượt giữ
    LOCK(dev_mu); Device *dev = the_dev; if (dev && dev->lost && !dev->dead && !(u32)atomic_load(&dev->o.ref)) dev = the_dev = NULL; // chương trình đã bỏ hết đồ của thiết bị bị gỡ: dựng cái mới
    if (dev) { com_ref(dev); UNLOCK(dev_mu); return dev; } Dev *v = dev_get();
    if (v && v->f12.timelineSemaphore && v->f12.bufferDeviceAddress && v->f12.descriptorIndexing && v->f13.dynamicRendering && v->f13.synchronization2 && (dev = com_new(sizeof *dev, K_DEVICE, NULL))) {
        const char *stats = getenv("VIGIL_STATS");
        // Tile tracing walks attachments per pass and prevents close_async.
        // Keep timestamps and memory metrics in light mode, plus all counters
        // for explicit frame captures or VIGIL_DEM.
        const char *measure = getenv("VIGIL_DEM");
        dev->stats = stats && *stats && *stats != '0' &&
            (!opt_on(OPT_GPU_SAMPLE) || opt_on(OPT_CPU_FRAMELOG) || (measure && !strcmp(measure, "1")));
        dev->d = v; { static _Atomic u32 nth; atomic_store(&dev->va_seq, atomic_fetch_add(&nth, 1u << 20)); } pthread_mutex_init(&dev->mu, NULL); pthread_mutex_init(&dev->unit_mu, NULL); pthread_cond_init(&dev->cv, NULL); pthread_cond_init(&dev->work, NULL); pthread_rwlock_init(&dev->va_mu, NULL); dev->done_tail = &dev->done; dev->junk_tail = &dev->junk; dev->o.dev = dev; // va_seq khác nhau từng thiết bị: thiết bị mới trùng địa chỉ cũ không ăn nhầm va_near
        dev->buf_req = (PFN_vkGetDeviceBufferMemoryRequirements)v->vkGetDeviceProcAddr(v->h, "vkGetDeviceBufferMemoryRequirements"); dev->img_req = (PFN_vkGetDeviceImageMemoryRequirements)v->vkGetDeviceProcAddr(v->h, "vkGetDeviceImageMemoryRequirements");
        if (!dev->buf_req) dev->buf_req = (PFN_vkGetDeviceBufferMemoryRequirements)v->vkGetDeviceProcAddr(v->h, "vkGetDeviceBufferMemoryRequirementsKHR");
        if (!dev->img_req) dev->img_req = (PFN_vkGetDeviceImageMemoryRequirements)v->vkGetDeviceProcAddr(v->h, "vkGetDeviceImageMemoryRequirementsKHR");
        dev->mesh_draw = (PFN_vkCmdDrawMeshTasksEXT)v->vkGetDeviceProcAddr(v->h, "vkCmdDrawMeshTasksEXT"); dev->mesh_indirect = (PFN_vkCmdDrawMeshTasksIndirectEXT)v->vkGetDeviceProcAddr(v->h, "vkCmdDrawMeshTasksIndirectEXT"); dev->mesh_count = (PFN_vkCmdDrawMeshTasksIndirectCountEXT)v->vkGetDeviceProcAddr(v->h, "vkCmdDrawMeshTasksIndirectCountEXT");
        VkQueueFamilyProperties qf[16]; u32 qn = 16; v->vkGetPhysicalDeviceQueueFamilyProperties(v->phys, &qn, qf); dev->bind_sparse = (PFN_vkQueueBindSparse)v->vkGetDeviceProcAddr(v->h, "vkQueueBindSparse"); dev->sparse_req = (PFN_vkGetImageSparseMemoryRequirements2)v->vkGetDeviceProcAddr(v->h, "vkGetImageSparseMemoryRequirements2");
        bool sp = v->f.sparseBinding && v->family < qn && qf[v->family].queueFlags & VK_QUEUE_SPARSE_BINDING_BIT && dev->bind_sparse && dev->sparse_req; dev->sparse_buf = sp && v->f.sparseResidencyBuffer; dev->sparse_img = sp && v->f.sparseResidencyImage2D && v->bc; // GPU không có BC: ô 64 KB của ảnh BC không khớp với ảnh đã mở nén, nên báo là không có ảnh chia ô
       
        VkSemaphoreTypeCreateInfo t = VKS(VkSemaphoreTypeCreateInfo, SEMAPHORE_TYPE_CREATE_INFO), .semaphoreType = VK_SEMAPHORE_TYPE_TIMELINE }; VkSemaphoreCreateInfo s = VKS(VkSemaphoreCreateInfo, SEMAPHORE_CREATE_INFO), .pNext = &t }; lanes_find(dev); VkCommandPoolCreateInfo p = VKS(VkCommandPoolCreateInfo, COMMAND_POOL_CREATE_INFO), .flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT, .queueFamilyIndex = v->family };
        VkCommandBufferAllocateInfo a = VKS(VkCommandBufferAllocateInfo, COMMAND_BUFFER_ALLOCATE_INFO), .commandBufferCount = 1 }; VkCommandBufferBeginInfo b = VKS(VkCommandBufferBeginInfo, COMMAND_BUFFER_BEGIN_INFO), .flags = VK_COMMAND_BUFFER_USAGE_SIMULTANEOUS_USE_BIT };
        bool ok = dev->buf_req && dev->img_req;
        for (int k = 0; k < dev->nlane && ok; k++) {
            Lane *l = &dev->lane[k]; p.queueFamilyIndex = l->family; ok = !v->vkCreateSemaphore(v->h, &s, NULL, &l->tl) && !v->vkCreateCommandPool(v->h, &p, NULL, &l->pool) && (a.commandPool = l->pool, !v->vkAllocateCommandBuffers(v->h, &a, &l->full));
            if (ok) { v->vkBeginCommandBuffer(l->full, &b); full_barrier(v, l->full); v->vkEndCommandBuffer(l->full); }
        }
        ok = ok && dev_layouts(dev); for (int k = 0; k < dev->nlane && ok; k++) ok = !role_create(&dev->lane[k].reaper, NULL, reaper_main, &dev->lane[k]);
        if (ok) { dispatch_init(dev); the_dev = dev; } else dev = NULL; // hỏng thì bỏ luôn: chỉ xảy ra khi driver quá thiếu
    } else { if (v) warn("driver thiếu tính năng cần cho Direct3D 12"); dev = NULL; }
    UNLOCK(dev_mu); return dev;
}
F(D3D12CreateDevice) { u32 want = U32(1); void **out = P(void *, 3); if (out) *out = NULL; Device *dev = device_get(); if (!dev) return DXGI_ERROR_UNSUPPORTED; if (want < 0xb000 || want > 0xc200 || want & 0xff || want == 0xb200) { com_put(dev); return E_INVALIDARG; } if (want > level_of(dev)) { com_put(dev); return DXGI_ERROR_UNSUPPORTED; } if (dev->lost) { com_put(dev); return DXGI_ERROR_DEVICE_REMOVED; } if (!out) { com_put(dev); return 1; } return com_give(dev, P(Guid, 2), out); }
// Lớp gỡ lỗi (ID3D12Debug) là phần cài thêm, máy thường không có. Bộ cài đặt DRED thì Windows nào cũng có; Unreal bật nó trước khi tạo thiết bị.
static u32 debug_interface(const Guid *id, void **out) {
    if (out) *out = NULL;
    if (!id || !kind_has(K_DREDSET, id)) return DXGI_ERROR_SDK_COMPONENT_MISSING;
    if (!out) return 1;
    Com *o = com_new(sizeof *o, K_DREDSET, NULL); return o ? com_give(o, id, out) : E_OUTOFMEMORY;
}
F(D3D12GetDebugInterface) { return debug_interface(P(Guid, 0), P(void *, 1)); }
F(dred_none) { if (P(void, 1)) *P(void *, 1) = NULL; return DXGI_ERROR_UNSUPPORTED; } // không ghi lại vết lệnh, cũng không biết địa chỉ lỗi
F(dred_state) { return P(Com, 0)->dev->lost ? 4 : 0; } // D3D12_DRED_DEVICE_STATE: 4 là FAULT
F(D3D12EnableExperimentalFeatures) { return U32(0) ? E_NOINTERFACE : D3D_OK; }
F(D3D12GetInterface) { static const Guid dred = G(0x4a75bbc4, 0x9ff4, 0x4ad8, 0x9f, 0x18, 0xab, 0xae, 0x84, 0xdc, 0x5f, 0xf2); if (P(void, 0) && guid_eq(P(Guid, 0), &dred)) return debug_interface(P(Guid, 1), P(void *, 2)); if (P(void *, 2)) *P(void *, 2) = NULL; return E_NOINTERFACE; }

static void com_kill(Com *o) {
    Device *dev = o->dev; if (o->kind == K_DEVICE) return; // thiết bị giữ lại để lần tạo sau dùng tiếp
    Dev *v = dev ? dev->d : NULL;
    switch (o->kind) {
    case K_QUEUE: { Queue *q = (Queue *)o; LOCK(dev->mu); flush_submit(dev); free(q->scene); for (Queue **p = &dev->queues; *p; p = &(*p)->next) if (*p == q) { *p = q->next; break; } UNLOCK(dev->mu); for (QOp *a = q->head, *n; a; a = n) { n = a->next; if (a->f) com_unhold(a->f); if (a->hole) hole_put(a->hole); if (a->bind) { free(a->bind->mem); free(a->bind->tex); free(a->bind); } free(a); } break; }
    case K_ALLOC: alloc_clear((Alloc *)o, true); unit_orphan(dev, ((Alloc *)o)->cb, ((Alloc *)o)->n); free(((Alloc *)o)->cb); break;
    case K_LIST: if (((List *)o)->open) list_let((List *)o); if (((List *)o)->scene) free(((List *)o)->scene->state); free(((List *)o)->scene); rec_free((List *)o); holes_drop((List *)o); unit_orphan(dev, ((List *)o)->mine, ((List *)o)->nmine); free(((List *)o)->mine); break;
    case K_SIG: if (((Sig *)o)->generated) junk_add(dev,J_GENERATED,((Sig *)o)->generated,NULL); com_put(((Sig *)o)->root); break;
    case K_FENCE:
        LOCK(fence_mu);
        for (Fence **p = &fences; *p; p = &(*p)->next) if (*p == (Fence *)o) { *p = (*p)->next; break; }
        UNLOCK(fence_mu);
        for (Waiter *w = ((Fence *)o)->wait, *n; w; w = n) { n = w->next; waiter_fire(w); free(w); } break; // như Windows: bỏ fence thì ai đang chờ nó được thả
    case K_HEAP: compact_report((MemHeap *)o); chunk_drop((MemHeap *)o); page_drop((MemHeap *)o); detail_drop(((MemHeap *)o)->detail); if (((MemHeap *)o)->mem.mem) { GpuMem m = ((MemHeap *)o)->mem; const u32 pad = ((MemHeap *)o)->pad; m.off -= pad; m.size += pad; if (m.map) m.map = (u8 *)m.map - pad; junk_add(dev, J_MEM, 0, &m); } break;
    case K_RES: res_kill((Res *)o); break;
    case K_DHEAP: dheap_kill((DHeap *)o); break;
    case K_QHEAP: if (((QHeap *)o)->sum) com_put(((QHeap *)o)->sum); junk_add(dev, J_POOL_QUERY, (u64)((QHeap *)o)->pool, NULL); free(((QHeap *)o)->used); break;
    case K_ROOT: { Root *r = (Root *)o; root_forget(r); rs_free(&r->d); if (r->pool) junk_add(dev, J_POOL_DESC, (u64)r->pool, NULL); v->vkDestroyPipelineLayout(v->h, r->layout, NULL); v->vkDestroyDescriptorSetLayout(v->h, r->statics, NULL); break; }
    case K_PSO: com_put(((Pso *)o)->small); pipe_put(dev, ((Pso *)o)->pp); com_put(((Pso *)o)->root); break;
    case K_LIB: for (LibItem *i = ((Lib *)o)->items, *n; i; i = n) { n = i->next; if (i->pso) com_unhold(i->pso); free(i); } free(((Lib *)o)->save); break;
    case K_BLOB: free(((Blob *)o)->p); break;
    case K_DESER: case K_VDESER: for (int i = 1; i < 4; i++) free(((Deser *)o)->d[i]); break;
    }
    for (Priv *p = o->priv, *n; p; p = n) { n = p->next; priv_free(p); } const bool inner = o->inner; free(o); if (dev) { if (inner) com_unhold(dev); else com_put(dev); }
}

// ======== bảng hàm, đúng thứ tự trong d3d12.h ========
#define OBJ f_qi, f_addref, f_release, f_GetPrivateData, f_SetPrivateData, f_SetPrivateDataInterface, f_SetName
#define CHILD OBJ, f_GetDevice
static const ApiFn v_device[] = { OBJ, f_dev_GetNodeCount, f_dev_CreateCommandQueue, f_dev_CreateCommandAllocator, f_dev_CreateGraphicsPipelineState, f_dev_CreateComputePipelineState, f_dev_CreateCommandList, f_dev_CheckFeatureSupport, f_dev_CreateDescriptorHeap, f_dev_GetIncrement, f_dev_CreateRootSignature,
    f_dev_CreateConstantBufferView, f_dev_CreateShaderResourceView, f_dev_CreateUnorderedAccessView, f_dev_CreateRenderTargetView, f_dev_CreateDepthStencilView, f_dev_CreateSampler, f_dev_CopyDescriptors, f_dev_CopyDescriptorsSimple, f_dev_GetResourceAllocationInfo, f_dev_GetCustomHeapProperties, f_dev_CreateCommittedResource, f_dev_CreateHeap,
    f_dev_CreatePlacedResource, f_dev_CreateReservedResource, f_dev_CreateSharedHandle, f_dev_OpenSharedHandle, f_dev_OpenSharedHandleByName, f_dev_MakeResident, f_dev_Evict, f_dev_CreateFence, f_dev_Removed /* GetDeviceRemovedReason */, f_dev_GetCopyableFootprints, f_dev_CreateQueryHeap, f_ok /* SetStablePowerState */, f_dev_CreateCommandSignature, f_dev_GetResourceTiling, f_dev_GetAdapterLuid,
    f_dev_CreatePipelineLibrary, f_dev_SetEventOnMultipleFenceCompletion, f_dev_SetResidencyPriority, f_dev_CreatePipelineState, f_notimpl, f_notimpl, f_dev_EnqueueMakeResident, f_dev_CreateCommandList1, f_notimpl, f_dev_CreateCommittedResource1, f_dev_CreateHeap1, f_dev_CreateReservedResource1, f_dev_GetResourceAllocationInfo1,
    f_notimpl, f_dev_RemoveDevice, f_dev_EnumerateMetaCommands, f_dev_EnumerateMetaCommandParameters, f_dev_CreateMetaCommand, f_notimpl /* CreateStateObject */, f_nop, f_dev_CheckDriverMatchingIdentifier, f_notimpl, f_notimpl, f_notimpl, f_dev_GetResourceAllocationInfo2, f_dev_CreateCommittedResource1, f_dev_CreatePlacedResource, f_nop, f_dev_GetCopyableFootprints,
    f_dev_CreateShaderCacheSession, f_dev_ShaderCacheControl, f_dev_CreateCommandQueue1, f_dev_CreateCommittedResource3, f_dev_CreatePlacedResource2, f_dev_CreateReservedResource2 };
static const ApiFn v_queue[] = { CHILD, f_q_UpdateTileMappings, f_q_CopyTileMappings, f_q_ExecuteCommandLists, f_nop, f_nop, f_nop, f_q_Signal, f_q_Wait, f_q_GetTimestampFrequency, f_q_GetClockCalibration, f_q_GetDesc };
static const ApiFn v_alloc[] = { CHILD, f_alloc_Reset };
static const ApiFn v_fence[] = { CHILD, f_f_GetCompletedValue, f_f_SetEventOnCompletion, f_f_Signal, f_f_GetCreationFlags };
static const ApiFn v_heap[] = { CHILD, f_heap_GetDesc, f_child_GetProtectedResourceSession };
static const ApiFn v_res[] = { CHILD, f_res_Map, f_res_Unmap, f_res_GetDesc, f_res_GetGPUVirtualAddress, f_res_WriteToSubresource, f_res_ReadFromSubresource, f_res_GetHeapProperties, f_child_GetProtectedResourceSession, f_res_GetDesc1 };
static const ApiFn v_dheap[] = { CHILD, f_dh_GetDesc, f_dh_GetCPU, f_dh_GetGPU };
static const ApiFn v_child[] = { CHILD };
static const ApiFn v_pso[] = { CHILD, f_pso_GetCachedBlob };
static const ApiFn v_lib[] = { CHILD, f_lib_Store, f_lib_LoadG, f_lib_LoadC, f_lib_Size, f_lib_Serialize, f_lib_LoadS };
static const ApiFn v_blob[] = { f_qi, f_addref, f_release, f_blob_ptr, f_blob_size };
static const ApiFn v_deser[] = { f_qi, f_addref, f_release, f_deser_get };
static const ApiFn v_vdeser[] = { f_qi, f_addref, f_release, f_vdeser_at, f_vdeser_raw };
static const ApiFn v_dredset[] = { f_qi, f_addref, f_release, f_nop, f_nop, f_nop, f_nop, f_nop }; // chỉ có các hàm bật tắt
static const ApiFn v_dred[] = { f_qi, f_addref, f_release, f_dred_none, f_dred_none, f_dred_none, f_dred_none, f_dred_none, f_dred_state };
static const ApiFn v_list[] = { CHILD, f_cl_GetType, f_cl_Close, f_cl_Reset, f_cl_ClearState, f_cl_DrawInstanced, f_cl_DrawIndexedInstanced, f_cl_Dispatch, f_cl_CopyBufferRegion, f_cl_CopyTextureRegion, f_cl_CopyResource, f_cl_CopyTiles, f_cl_ResolveSubresource, f_cl_IASetPrimitiveTopology, f_cl_RSSetViewports, f_cl_RSSetScissorRects,
    f_cl_OMSetBlendFactor, f_cl_OMSetStencilRef, f_cl_SetPipelineState, f_cl_ResourceBarrier, f_cl_ExecuteBundle, f_cl_SetDescriptorHeaps, f_cl_SetComputeRootSignature, f_cl_SetGraphicsRootSignature, f_cl_SetComputeRootDescriptorTable, f_cl_SetGraphicsRootDescriptorTable, f_cl_SetComputeRoot32BitConstant, f_cl_SetGraphicsRoot32BitConstant,
    f_cl_SetComputeRoot32BitConstants, f_cl_SetGraphicsRoot32BitConstants, f_cl_SetComputeRootAddress, f_cl_SetGraphicsRootAddress, f_cl_SetComputeRootAddress, f_cl_SetGraphicsRootAddress, f_cl_SetComputeRootAddress, f_cl_SetGraphicsRootAddress, f_cl_IASetIndexBuffer, f_cl_IASetVertexBuffers, f_cl_SOSetTargets, f_cl_OMSetRenderTargets,
    f_cl_ClearDepthStencilView, f_cl_ClearRenderTargetView, f_cl_ClearUnorderedAccessViewUint, f_cl_ClearUnorderedAccessViewFloat, f_cl_DiscardResource, f_cl_BeginQuery, f_cl_EndQuery, f_cl_ResolveQueryData, f_cl_SetPredication, f_nop, f_nop, f_nop, f_cl_ExecuteIndirect,
    f_cl_AtomicCopy32, f_cl_AtomicCopy64, f_cl_OMSetDepthBounds, f_nop /* SetSamplePositions */, f_cl_ResolveSubresourceRegion, f_nop /* SetViewInstanceMask */, f_cl_WriteBufferImmediate, f_nop, f_cl_BeginRenderPass, f_cl_EndRenderPass, f_cl_unsupported, f_cl_unsupported, f_cl_unsupported, f_cl_unsupported, f_cl_unsupported, f_cl_unsupported, f_cl_unsupported, f_nop, f_nop, f_cl_DispatchMesh, f_cl_Barrier, f_cl_OMSetFrontAndBackStencilRef };
_Static_assert(COUNT(v_device) == 79 && COUNT(v_list) == 82, "số hàm của ID3D12Device10, ID3D12GraphicsCommandList8");
static u64 vtable_of(u32 kind) {
    static _Atomic u64 vt[K_KINDS - K_DEVICE]; int k = (int)(kind - K_DEVICE); u64 at = atomic_load_explicit(&vt[k], memory_order_acquire); if (at) return at;
#define T(kd, name, t) case kd: at = com_vtable(name, t, COUNT(t)); break;
    switch (kind) { T(K_DEVICE, "ID3D12Device", v_device) T(K_QUEUE, "ID3D12CommandQueue", v_queue) T(K_ALLOC, "ID3D12CommandAllocator", v_alloc) T(K_LIST, "ID3D12GraphicsCommandList", v_list) T(K_FENCE, "ID3D12Fence", v_fence) T(K_HEAP, "ID3D12Heap", v_heap) T(K_RES, "ID3D12Resource", v_res) T(K_DHEAP, "ID3D12DescriptorHeap", v_dheap)
        T(K_QHEAP, "ID3D12QueryHeap", v_child) T(K_ROOT, "ID3D12RootSignature", v_child) T(K_PSO, "ID3D12PipelineState", v_pso) T(K_SIG, "ID3D12CommandSignature", v_child) T(K_LIB, "ID3D12PipelineLibrary", v_lib) T(K_BLOB, "ID3DBlob", v_blob) T(K_DESER, "ID3D12RootSignatureDeserializer", v_deser) T(K_VDESER, "ID3D12VersionedRootSignatureDeserializer", v_vdeser)
        T(K_DREDSET, "ID3D12DeviceRemovedExtendedDataSettings", v_dredset) T(K_DRED, "ID3D12DeviceRemovedExtendedData", v_dred) }
    atomic_store_explicit(&vt[k], at, memory_order_release); return at;
}

// ======== nối với DXGI ========
static u32 back_flags12(u32 usage) {
    // DXGI_USAGE_UNORDERED_ACCESS cho phép tạo view storage ngay từ khung đầu.
    return 1 | (usage & 0x400 ? 4u : 0);
}
static void *pr_backbuffer(void *device, u32 w, u32 h, u32 fmt, u32 usage, u32 index UNUSED, u32 flags UNUSED) {
    Queue *q = as(device, K_QUEUE);
    if (!q) return NULL;
    ResDesc d = { .dim = 3, .w = w, .h = h, .layers = 1, .mips = 1, .samples = 1,
                  .fmt = fmt, .flags = back_flags12(usage) };
    HeapProps hp = { .type = 1, .create = 1, .visible = 1 };
    Res *r = NULL;
    if (res_new(q->o.dev, &d, &hp, 0, NULL, 0, &r)) return NULL;
    r->hflags = 1 | 8 | HF_NO_BUFFER | HF_NO_PLAIN; return r; // SHARED, ALLOW_DISPLAY
}
static void report_frame(Device *dev, i64 start, i64 first) {
    extern void wait_report12(char *, size_t) __attribute__((weak));
    extern void gpu_dem_read(u64 *, u64 *) __attribute__((weak));
    i64 end = now_ns();
    LOCK(dev->mu);
    if (start) dev->present_ns += end - start;
    if (first >= dev->frame_start) { dev->first_ns += first - dev->frame_start; dev->first_n++; }
    dev->frame_start = end;
    if (++dev->period_n % 120) { UNLOCK(dev->mu); return; }
    double frame = (end - dev->window) / 120e6;
    double first_ms = dev->first_n ? dev->first_ns / (dev->first_n * 1e6) : -1;
    dev->first_n = dev->first_ns = 0;
    dev->window = end;
    u64 batches = dev->batches, buffers = dev->buffers, full = dev->full_count;
    dev->batches = dev->buffers = dev->full_count = 0;
    double execute = atomic_exchange(&dev->execute_ns, 0) / 120e6;
    double close_ms = atomic_exchange(&dev->close_ns, 0) / 120e6;
    double present = atomic_exchange(&dev->present_ns, 0) / 120e6;
    UNLOCK(dev->mu);
    char waits[1024] = {0};
    if (wait_report12) wait_report12(waits, sizeof waits);
    u64 ns = 0, samples = 0;
    if (gpu_dem_read) gpu_dem_read(&ns, &samples);
    double busy = samples ? ns / (samples * 1e6) : -1;
    fprintf(stderr, "D12 frames=120 frame_ms=%.3f execute_ms=%.3f close_ms=%.3f present_ms=%.3f gpu_busy_ms=%.3f gpu_idle_ms=%.3f samples=%llu first_ms=%.3f limit=%u batch_us=%u batches=%llu buffers=%llu full=%llu waits[pc/type/tid/ms]=%s\n",
        frame, execute, close_ms, present, busy, samples ? fmax(0., frame - busy) : -1.,
        (unsigned long long)samples, first_ms, dev->threshold, dev->early ? BATCH_US : 0u,
        (unsigned long long)batches, (unsigned long long)buffers, (unsigned long long)full, waits);
}
static u32 pr_present(void *device, void *backbuffer, Swap *s, int interval, u32 flags UNUSED) {
    Queue *q = as(device, K_QUEUE); Res *r = as(backbuffer, K_RES); if (!q || !r || !r->img) return DXGI_ERROR_INVALID_CALL; Device *dev = q->o.dev; i64 start = main_start(dev); MARK("trinh: vao", interval, 0);
    LOCK(dev->mu);
    if (dev->paced) {
        drain_submit(dev);
        // Nếu chính Present đang chờ, không thể trông vào khung kế để mở hàng.
        if (q->head && dev->deferred) drain_copy(dev);
    } else flush_submit(dev);
    while (q->head && !dev->lost) pthread_cond_wait(&dev->cv, &dev->mu);
    if (dev->lost) { UNLOCK(dev->mu); return DXGI_ERROR_DEVICE_REMOVED; } Lane *ln = &dev->lane[q->lane]; bool need = r->fresh; for (int k = 0; k < LANES; k++) need |= ln->wait[k] != 0; if (need) submit(dev, ln, NULL, 0); if (dev->lost) { UNLOCK(dev->mu); return DXGI_ERROR_DEVICE_REMOVED; } i64 first = dev->first_submit; dev->first_submit = 0; u64 busy = dev->busy_ns; dev->busy_ns = 0;
    TileStats f = { 0 }; u64 frame = 0;
    SceneReport report = {0};
    bool filtered = q->scene && q->scene->filtered == r->serial;
    if (q->scene) {
        if (scene_enabled()) report = scene_present(q->scene,(SceneImage){r->serial,0,0,r->d.w,r->d.h},screen_w,screen_h,"D12");
        else { free(q->scene); q->scene = NULL; }
    }
    if (q->scene) { r->approved = report.plan; r->approved_draws = report.draws; }
    if (dev->stats) { f = dev->frame; dev->frame = (TileStats){ 0 }; frame = ++dev->frames; }
    UNLOCK(dev->mu); if (busy) frame_gpu_busy(busy); // việc của hàng đợi phải vào GPU trước khi đưa ảnh ra
    if (report.plan.reason) scene_report(report,"D12");
    if (dev->stats && frame % 60 == 0) {
        u64 passes = 0; for (int k = 0; k < CUT_N; k++) passes += f.cuts[k];
        fprintf(stderr, "tile frame=%llu pass=%llu barrier=%llu target=%llu copy=%llu dispatch=%llu query=%llu other=%llu LOAD_MB=%.3f STORE_MB=%.3f skip_LOAD=%llu skip_STORE=%llu can_LOAD=%llu can_STORE=%llu local_read=%llu\n",
            (unsigned long long)frame, (unsigned long long)passes, (unsigned long long)f.cuts[0], (unsigned long long)f.cuts[1],
            (unsigned long long)f.cuts[2], (unsigned long long)f.cuts[3], (unsigned long long)f.cuts[4], (unsigned long long)f.cuts[5],
            f.load / 1e6, f.store / 1e6, (unsigned long long)f.skip_load, (unsigned long long)f.skip_store,
            (unsigned long long)f.can_load, (unsigned long long)f.can_store, (unsigned long long)f.local);
    }
    if (filtered) swap_filtered(s,true);
    detail_touch(r, 2);
    MARK("trinh: hang doi rong", busy / 1000, 0); const u32 e = swap_present_image(s, r->img, VK_IMAGE_LAYOUT_GENERAL, r->fmt, (u32)r->d.w, r->d.h, interval, !(r->d.flags & 8), r->d.samples); if (filtered) swap_filtered(s,false); MARK("trinh: ra", e, 0); if (!e) METRIC_API(12); if (e == DXGI_ERROR_DEVICE_REMOVED) { LOCK(dev->mu); device_lost(dev); resume_queues(dev); UNLOCK(dev->mu); }
    if (dev->paced && e != DXGI_ERROR_DEVICE_REMOVED) {
        load_sample();
        // Đưa khung cũ vào hàng trước khi cấp hạn mức mới.
        LOCK(dev->mu);
        load_frame(&dev->load,now_ns());
        dev->load_deadline = dev->load.last + load_idle(&dev->load);
        if (dev->deferred) resume_queues(dev);
        UNLOCK(dev->mu);
    }
    if (dev->measuring) report_frame(dev, start, first);
    return e;
}
const DxPresent *d3d12_presenter(void *unknown) { static const DxPresent p = { pr_backbuffer, pr_present, NULL }; return as(unknown, K_QUEUE) ? &p : NULL; }

int d3d12_swap_kind(void *unknown); void *d3d12_queue_device(void *queue); bool d3d12_back_busy(void *back);
int d3d12_swap_kind(void *unknown) { Queue *q = as(unknown, K_QUEUE); return q ? q->type ? 2 : 1 : as(unknown, K_DEVICE) ? 2 : 0; } // 1: hàng đợi đồ hoạ, 2: đối tượng Direct3D 12 không trình được ảnh
void *d3d12_queue_device(void *queue) { return ((Queue *)queue)->o.dev; }
bool d3d12_back_busy(void *back) { return (u32)atomic_load(&((Com *)back)->ref) > 1; } // chương trình còn cầm ảnh nền
#define E(n) { "d3d12", #n, f_##n, NULL }, { "d3d12core", #n, f_##n, NULL }
const Api api_d3d12[] = { E(D3D12CreateDevice), E(D3D12GetDebugInterface), E(D3D12SerializeRootSignature), E(D3D12SerializeVersionedRootSignature), E(D3D12CreateRootSignatureDeserializer), E(D3D12CreateVersionedRootSignatureDeserializer), E(D3D12EnableExperimentalFeatures), E(D3D12GetInterface), { 0 } };
