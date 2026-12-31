// d3d11.dll, d3d10.dll, d3d10_1.dll, d3d10core.dll của engine: phần COM, kiểm tham số, trạng thái và đếm lượt giữ. Việc vẽ nằm ở d3d_gfx.c.
// Mỗi đối tượng có hai bộ đếm: lượt giữ của chương trình và lượt gắn trong ngữ cảnh. Hết lượt của chương trình mà còn gắn thì vẫn sống, GetX trả lại đúng con trỏ cũ.
// D3D10 dùng chung lõi: đối tượng của thiết bị D3D10 chỉ khác bảng hàm; hàm nào cùng tham số thì dùng chung.
#include "metric_api.h"
#include "d3d.h"
#include "toi_uu.h"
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

static _Atomic u32 scene_serial11 = 1;
#include "d3d_bc.h"
#include "nt_obj.h"
#include <math.h>
#include <sched.h>
#include <unistd.h>
#include <stddef.h>
#include <time.h>
#include <errno.h>
#include <limits.h>
#include <linux/futex.h>
#include <signal.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <sys/syscall.h>

#define F(n) static u64 n(__attribute__((unused)) Cpu *c)
#define HOLD (1ull << 32)
u64 kcall(const char *name, int n, ...); // nt_user.c
// d3d_gfx.c, d3d_vk.c: phần không khai trong d3d.h
void gfx_discard(GCtx *g, GTex *t, GView *v); void gfx_flush_soft(GCtx *g);
bool spv_cache_get(const void *blob, size_t n, u64 salt, Shader *out) __attribute__((weak)); void spv_cache_put(const void *blob, size_t n, u64 salt, const Shader *in) __attribute__((weak)); u64 spv_opts_key(const ShOpts *o) __attribute__((weak));
enum { K_DEV = 1, K_CTX, K_BUF, K_TEX1, K_TEX2, K_TEX3, K_SRV, K_UAV, K_RTV, K_DSV, K_SHADER, K_LAYOUT, K_BLEND, K_DEPTH, K_RASTER, K_SAMP, K_QUERY, K_PRED, K_COUNTER, K_LIST, K_LINK, K_CSTATE, K_FENCE, K_INSTANCE, K_KINDS };
enum { ANY = 0xff, CBS = 14, SRVS = 128, SAMPS = 16, UAVS = 64, VBS = 32, VPS = 16 };
enum { B_VERTEX = 1, B_INDEX = 2, B_CONST = 4, B_SRV = 8, B_SO = 0x10, B_RT = 0x20, B_DS = 0x40, B_UAV = 0x80 };
enum { U_DEFAULT, U_IMMUTABLE, U_DYNAMIC, U_STAGING };
enum { CPU_WRITE = 0x10000, CPU_READ = 0x20000 };
enum { M_MIPS = 1, M_SHARED = 2, M_CUBE = 4, M_INDIRECT = 0x10, M_RAW = 0x20, M_STRUCT = 0x40, M_CLAMP = 0x80, M_KEYED = 0x100, M_NT = 0x800, M_TILED = 0x40000 };

typedef struct Dv Dv; typedef struct Cx Cx; typedef struct Gam Gam;
typedef struct Priv { struct Priv *next; Guid id; u32 size, low; _Atomic u32 refs; bool unk; u8 data[]; } Priv;
typedef struct Ob { u64 vt; _Atomic u64 ref; Dv *dev; Priv *priv; struct Ob *next; u8 kind, sub; } Ob; // ref: 32 bit thấp là lượt của chương trình, 32 bit cao là lượt gắn. next: danh sách gộp trùng
typedef struct { u64 vt; Ob *own; } Sub;            // giao diện phụ, cùng đời với đối tượng chính
// Shared memory contains no process-local pointers. Ownership protects the pixel
// payload. The monotonically changing serial is also a process-shared futex.
typedef struct {
    u32 version, w, h, fmt, bind;
    _Atomic u32 owner, serial;
    _Atomic u64 key;
    u8 pixels[];
} Shared11;
typedef struct {
    _Atomic int ref; pthread_mutex_t mu; pthread_cond_t cv; u64 key; Dv *who;
    Shared11 *ipc; size_t bytes; u32 serial;
} Keyed;
typedef struct Res Res;
struct Res {
    Ob o; u32 generation; Sub surf, dxres, km; Keyed *key; Res *from; u64 share; GBuf *b; GTex *t; const DxFmt *f;
    u32 w, h, d, layers, mips, fmt, samples, quality, usage, bind, cpu, misc, stride, layout, evict; float min_lod; bool chain; // chain: ảnh nền của swap chain
    _Atomic u32 nsrv, nout;                         // đang gắn làm đầu vào, đầu ra ở mọi ngữ cảnh: 0 thì khỏi dò xung đột
    _Atomic u32 nview;                              // số view chương trình còn cầm: ResizeBuffers phải từ chối
    Res *uv; u8 *flat; u32 flat_row, flat_how;      // NV12, P010: ảnh thật là hai ảnh thường, Y ở đây và UV (nửa cỡ) ở uv. flat: vùng liền cả hai lớp đưa cho chương trình lúc Map
}; // from: bản gốc khi mở bằng OpenSharedResource. share: handle đã phát
typedef struct { Ob o; Res *res; GView *v; GViewDesc view; u32 desc[8]; u32 mip, mips, layer, layers; bool rd, rs; GBuf *counter; } View;
typedef struct { u32 mask; GShader *shader; } Linear11;
typedef struct SoVar { struct SoVar *next; u32 from; GShader *shader; } SoVar;
typedef struct { SoField *decl; u32 n, stride[4]; int raster; SoVar *_Atomic made; } SoPass; // stream output đặt lên mã VS hay DS: ghi ra từ chính tầng đứng trước GS
typedef struct Sha { Ob o; u32 linear; Linear11 *_Atomic variant; u32 hints, serial; GShader *s, *_Atomic two, *_Atomic ms[6]; void *blob; size_t size; bool uav, dual, count; void *link; SoPass *pass; u32 uid; struct Sha *original; u32 nc; void *ci[]; } Sha; // ms: bản cho đích 2, 4, 8, 16, 32 mẫu khi shader hỏi số mẫu (count). two: bản trộn hai nguồn, dịch lúc cần; blob giữ lại cho việc đó
typedef struct {
    ScenePlan plan;
    unsigned draws;
    Sha *vs, *ps;
    View *out, *source;
    u32 back;
} ScenePending11;
typedef struct { Ob o; GAttr at[32]; int n; } Lay;
typedef struct { Ob o; u32 desc[82]; int words; GBlend b; GDepth d; GRaster r; GSamp *s; } State;
typedef struct { Ob o; GQuery *q; u32 type, misc, ctx; bool ended; } Qry;
typedef struct { GList *l; Qry *pred; bool val; } Part; // một đoạn của danh sách lệnh; pred: chỉ phát khi truy vấn không ra val
typedef struct { Ob o; Part *p; int n; Ob **kid; int nkid; u32 flags; } Lst; // kid: danh sách con phát trong danh sách này
typedef struct Wait { struct Wait *next; u64 value, event; } Wait;
typedef struct { u64 serial, value; } Sig;
typedef struct { Ob o; pthread_mutex_t mu; pthread_cond_t cv; u64 value; Wait *wait; u32 flags; VkSemaphore sem; u64 serial; Sig *sig; int nsig, csig; bool watched; Dev *vk; } Fen; // vk: hàng rào còn sống ở luồng canh sau khi thiết bị đã hủy, nên không đi qua o.dev. sem đếm theo số thứ tự của Signal; sig: các Signal GPU chưa chạy tới
typedef struct { Res *b; u32 first, num; } Cb;
typedef struct {
    Sha *sh[SH_CS + 1]; Cb cb[6][CBS]; View *srv[6][SRVS]; State *samp[6][SAMPS]; View *uav[2][UAVS]; // uav[0]: tầng vẽ, uav[1]: compute
    View *rtv[8], *dsv; u32 nrtv; Lay *il; struct { Res *b; u32 stride, off; } vb[VBS]; Res *ib; u32 ibfmt, iboff, topo; Res *so[4];
    State *bs, *ds, *rs; float bf[4]; u32 mask, sref; VkViewport vp[VPS]; u32 nvp; i32 sc[VPS][4]; u32 nsc; Qry *pred; bool predv;
} St;
enum { D_IL = 1, D_IB = 2, D_TOPO = 4, D_RT = 8, D_BLEND = 0x10, D_BF = 0x20, D_DS = 0x40, D_SREF = 0x80, D_RS = 0x100, D_VP = 0x200, D_SC = 0x400, D_SO = 0x800, D_ALL = 0xfff };
struct Cx {
    Ob o; Sub mt, note; GCtx *g; bool deferred, two, paired; u32 flags, samples; // two: đang dùng bản shader trộn hai nguồn
    u32 dirty, dvb, dsh, dcb[6], dsamp[6]; u64 dsrv[6][2], duav[2]; u8 hi_srv[6], hi_uav[2]; u64 so_off[4]; // hi: số ô đầu từng được dùng
    St s; Lst *build; Qry *cut; bool cutv, asked;    // ngữ cảnh ghi sau: danh sách đang ghép, truy vấn của đoạn đang ghi. asked: có truy vấn vừa đóng, Flush phải nộp thật
    struct DrawQueue *draws;
    SceneHistory *scene;
    ScenePending11 pending;
};
_Static_assert(offsetof(Cx, o) == 0, "Cx must start with the COM object");
typedef struct Removal11 { struct Removal11 *next; u64 event; u32 cookie; } Removal11;
enum { CAP_LOGIC11 = 1, CAP_VERTEX_STORE11 = 2, CAP_FRAGMENT_STORE11 = 4,
       CAP_SAMPLES11 = 8, CAP_UAV64_11 = 16, CAP_CB11 = 32,
       CAP_BGR11 = 64, CAP_TYPED11 = 128, CAP_LIMIT11 = 256, CAP_REQUIRED11 = 511 };
typedef struct { u32 missing, emulated, sample_mask, format_missing; bool cb_offset; } D3D11Capabilities;
static D3D11Capabilities caps11(const Dev *dev) {
    const VkPhysicalDeviceLimits *l = &dev->props.limits;
    D3D11Capabilities c = { .sample_mask = l->framebufferNoAttachmentsSampleCounts,
        .cb_offset = l->maxUniformBufferRange >= 65536 && l->minUniformBufferOffsetAlignment <= 256 };
    if (!dev->f.logicOp) c.missing |= CAP_LOGIC11;
    if (!dev->f.vertexPipelineStoresAndAtomics) c.missing |= CAP_VERTEX_STORE11;
    if (!dev->f.fragmentStoresAndAtomics) c.missing |= CAP_FRAGMENT_STORE11;
    if ((c.sample_mask & 29u) != 29u) c.missing |= CAP_SAMPLES11;
    if (l->maxPerStageDescriptorStorageBuffers < UAVS || l->maxPerStageDescriptorStorageImages < UAVS ||
        l->maxDescriptorSetStorageBuffers < UAVS || l->maxDescriptorSetStorageImages < UAVS ||
        l->maxFragmentCombinedOutputResources < UAVS) c.missing |= CAP_UAV64_11;
    if (!c.cb_offset) c.missing |= CAP_CB11;
    if (l->maxImageDimension1D < 16384 || l->maxImageDimension3D < 2048 ||
        l->maxImageArrayLayers < 2048 || l->maxColorAttachments < 8 ||
        l->maxComputeWorkGroupInvocations < 1024) c.missing |= CAP_LIMIT11;
    // Only queried during device creation. R32 integer images also require atomics.
    static const u32 formats[] = {85,86,115,41,42,43};
    for (u32 i = 0; i < 6; ++i) {
        const DxFmt *fmt = dx_format(formats[i]);
        VkFormatProperties2 props = { .sType = VK_STRUCTURE_TYPE_FORMAT_PROPERTIES_2 };
        if (fmt && fmt->vk) dev->vkGetPhysicalDeviceFormatProperties2(dev->phys, fmt->vk, &props);
        VkFormatFeatureFlags need = i < 3 ? VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT |
            VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT : VK_FORMAT_FEATURE_STORAGE_IMAGE_BIT;
        if (i >= 4) need |= VK_FORMAT_FEATURE_STORAGE_IMAGE_ATOMIC_BIT;
        if ((props.formatProperties.optimalTilingFeatures & need) != need) {
            c.format_missing |= 1u << i;
            c.missing |= i < 3 ? CAP_BGR11 : CAP_TYPED11;
        }
    }
    return c;
}
struct Dv { Ob o; D3D11Capabilities caps; Gam *gam; Sub mt, note, video; Dev *d; Cx *imm; u32 level, flags, except; bool d10, prot; pthread_mutex_t mu, ctx_mu; Ob *states[256]; bool so_compute; Removal11 *removed; u32 last_cookie; };
typedef struct { u32 left, top, front, right, bottom, back; } Box;
typedef struct { u64 p; u32 row, slice; } Mapped;

static u64 vtables[2][K_KINDS][6], vt_dev[2][2], vt_ctx[2], vt_mt, vt_note, vt_surf, vt_dxres, vt_km, vt_video; // [0] D3D11, [1] D3D10
static const Guid IID_Unknown = { 0, 0, 0, { 0xc0, 0, 0, 0, 0, 0, 0, 0x46 } };
static const Guid IID_D3D11Device = { 0xdb6f6ddb, 0xac77, 0x4e88, { 0x82, 0x53, 0x81, 0x9d, 0xf9, 0xbb, 0xf1, 0x40 } }, IID_D3D11Multithread = { 0x9b7e4e00, 0x342c, 0x4106, { 0xa1, 0x9f, 0x4f, 0x27, 0x04, 0xf6, 0x89, 0xf0 } };
static const Guid IID_D3D10Multithread = { 0x9b7e4e00, 0x342c, 0x4106, { 0xa1, 0x9f, 0x4f, 0x27, 0x04, 0xf6, 0x89, 0xf0 } }, IID_Annotation = { 0xb2daad8b, 0x03d4, 0x4dbf, { 0x95, 0xeb, 0x32, 0xab, 0x4b, 0x63, 0xd0, 0xab } }, IID_Factory = { 0x7b7166ec, 0x21c7, 0x44ae, { 0xb2, 0x1a, 0xc9, 0xae, 0x32, 0x1a, 0xe3, 0x69 } };
#define DXGI_ERROR_NAME_ALREADY_EXISTS 0x887A002Cu
static const Guid IID_Keyed = { 0x9d8e1289, 0xd7b3, 0x465f, { 0x81, 0x26, 0x25, 0x0e, 0x34, 0x9a, 0xf8, 0x5d } }, IID_Video = { 0x10ec4d5b, 0x975a, 0x4689, { 0xb9, 0xe4, 0xd0, 0xaa, 0xc3, 0x0f, 0xe3, 0x33 } };
static const Guid IID_surf[3] = { { 0xcafcb56c, 0x6ac3, 0x4889, { 0xbf, 0x47, 0x9e, 0x23, 0xbb, 0xd2, 0x60, 0xec } }, { 0x4ae63092, 0x6327, 0x4c1b, { 0x80, 0xae, 0xbf, 0xe1, 0x2e, 0xa3, 0x2b, 0x86 } }, { 0xaba496dd, 0xb617, 0x4cb8, { 0xa8, 0x66, 0xbc, 0x44, 0xd7, 0xeb, 0x1f, 0xa2 } } };
static const Guid IID_dxres[4] = { { 0x035f3ab4, 0x482e, 0x4e50, { 0xb4, 0x1f, 0x8a, 0x7f, 0x8b, 0xd8, 0x96, 0x0b } }, { 0x30961379, 0x4609, 0x4a41, { 0x99, 0x8e, 0x54, 0xfe, 0x56, 0x7e, 0xe0, 0xc1 } }, { 0x3d3e0379, 0xf9de, 0x4d58, { 0xbb, 0x6c, 0x18, 0xd6, 0x29, 0x92, 0xf1, 0xa6 } }, { 0xaec22fb8, 0x76f3, 0x4639, { 0x9b, 0xe0, 0x28, 0xeb, 0x43, 0xa6, 0x7a, 0x2e } } };
static const Guid dxgi_dev[6] = { { 0xaec22fb8, 0x76f3, 0x4639, { 0x9b, 0xe0, 0x28, 0xeb, 0x43, 0xa6, 0x7a, 0x2e } }, { 0x54ec77fa, 0x1377, 0x44e6, { 0x8c, 0x32, 0x88, 0xfd, 0x5f, 0x44, 0xc8, 0x4c } }, { 0x77db970f, 0x6276, 0x48ba, { 0xba, 0x28, 0x07, 0x01, 0x43, 0xb4, 0x39, 0x2c } }, { 0x05008617, 0xfbfd, 0x4051, { 0xa7, 0x90, 0x14, 0x48, 0x84, 0xb4, 0xf6, 0xa9 } }, { 0x6007896c, 0x3244, 0x4afd, { 0xbf, 0x18, 0xa6, 0xd3, 0xbe, 0xda, 0x50, 0x23 } }, { 0x95b4f95f, 0xd8da, 0x4ca4, { 0x9e, 0xe6, 0x3b, 0x76, 0xd5, 0x96, 0x8a, 0x10 } } };

// ======== đếm lượt giữ ========
static void ob_destroy(Ob *o);
static inline void ob_hold(void *p) { if (p) atomic_fetch_add_explicit(&((Ob *)p)->ref, HOLD, memory_order_relaxed); }
static inline void ob_drop(void *p) { if (p && atomic_fetch_sub_explicit(&((Ob *)p)->ref, HOLD, memory_order_acq_rel) == HOLD) ob_destroy(p); }
static inline void view_count(Ob *o, int by) { if (o->kind >= K_SRV && o->kind <= K_DSV && ((View *)o)->res) atomic_fetch_add_explicit(&((View *)o)->res->nview, (u32)by, memory_order_relaxed); }
static u32 ob_add(void *p) {
    Ob *o = p; if (!o) return 0;
    u64 was = atomic_fetch_add_explicit(&o->ref, 1, memory_order_relaxed);
    if (__builtin_expect(!(u32)was && o->kind != K_DEV, 0)) { ob_add(o->dev); view_count(o, 1); } // sống lại từ chỗ gắn: giữ thiết bị như lúc đầu
    return (u32)was + 1;
}
static u32 ob_rel(void *p) {
    Ob *o = p; if (!o) return 0;
    u64 was = atomic_load_explicit(&o->ref, memory_order_relaxed);
    do { if (!(u32)was) return 0; } while (!atomic_compare_exchange_weak_explicit(&o->ref, &was, was - 1 + ((u32)was == 1 ? HOLD : 0), memory_order_acq_rel, memory_order_relaxed)); // chương trình thả thừa: bỏ qua
    // lượt cuối đổi thành một lượt giữ trong: luồng khác (fence_thread, context khác) có thể thả nốt lượt của nó và free(o) khi ta còn đang đọc o
    if ((u32)was == 1) { view_count(o, -1); Dv *d = o->kind == K_DEV ? NULL : o->dev; ob_drop(o); if (d) ob_rel(d); }
    return (u32)was - 1;
}
static void *ob_new(Dv *d, size_t size, int kind, int sub) {
    Ob *o = calloc(1, size); if (!o) return NULL;
    o->kind = (u8)kind; o->sub = (u8)sub; o->dev = d; atomic_init(&o->ref, 1); o->vt = vtables[d->d10][kind][kind == K_SHADER ? sub : 0]; ob_add(d);
    return o;
}
static inline u64 give(void **out, void *o) { *out = o; return D3D_OK; }
#define SLOT(dst, val) do { __typeof__(dst) *d_ = &(dst); __typeof__(dst) v_ = (val); ob_hold(v_); ob_drop(*d_); *d_ = v_; } while (0)

static inline Dv *dv_of(Cpu *c) { return P(Dv, 0); }
static void draw_wait(Cx *x);
static inline Cx *raw_ctx(Cpu *c) { Ob *o = P(Ob, 0); return o->kind == K_DEV ? ((Dv *)o)->imm : (Cx *)o; } // hàm vẽ của D3D10 nằm trên thiết bị

// ======== IUnknown, private data ========
static u32 ob_qi(Ob *o, const Guid *id, void **out);
F(o_qi) { return P(void, 2) ? ob_qi(P(Ob, 0), P(Guid, 1), P(void *, 2)) : E_POINTER; }
F(o_addref) { return ob_add(P(Ob, 0)); }
F(o_release) { return ob_rel(P(Ob, 0)); }
F(s_qi) { return P(void, 2) ? ob_qi(P(Sub, 0)->own, P(Guid, 1), P(void *, 2)) : E_POINTER; }
F(s_addref) { return ob_add(P(Sub, 0)->own); }
F(s_release) { return ob_rel(P(Sub, 0)->own); }
F(o_GetDevice) { Dv *d = P(Ob, 0)->dev; if (P(void *, 1)) { ob_add(d); *P(void *, 1) = d; } return 0; }

static inline Cx *cx_of(Cpu *c) {
    Cx *x = raw_ctx(c);
    if (x->draws) draw_wait(x);
    return x;
}
// Gi? b?n ghi khi g?i AddRef ngo?i kh?a, k? c? khi b? thay th? ??ng th?i.
static void priv_free(Priv *p) {
    if (atomic_fetch_sub_explicit(&p->refs, 1, memory_order_acq_rel) != 1) return;
    if (p->unk && self) { void *u; memcpy(&u, p->data, sizeof u); com_call(u, 2, 0, NULL); }
    free(p);
}
static u32 priv_set(Ob *o, const Guid *id, u32 size, const void *data, bool unk, u32 low) { // low: con trỏ 32 bit mà chương trình đưa vào
    Priv *n = NULL;
    if (!id) return E_INVALIDARG;
    if (data) {
        if (!(n = malloc(sizeof *n + size))) return E_OUTOFMEMORY;
        atomic_init(&n->refs, 1); n->id = *id; n->size = size; n->unk = unk; n->low = low; memcpy(n->data, data, size);
        if (unk) { void *u; memcpy(&u, data, sizeof u); com_call(u, 1, 0, NULL); }
    }
    Dv *d = o->dev; Priv *old = NULL;
    pthread_mutex_lock(&d->mu);
    for (Priv **p = &o->priv; *p; p = &(*p)->next) if (guid_eq(&(*p)->id, id)) { old = *p; *p = old->next; break; }
    if (n) { n->next = o->priv; o->priv = n; }
    pthread_mutex_unlock(&d->mu);
    if (old) priv_free(old);
    return n || old ? D3D_OK : D3D_FALSE;
}
static u32 priv_get(Ob *o, const Guid *id, u32 *size, void *data, bool narrow) {
    if (!size || !id) return E_INVALIDARG;
    Dv *d = o->dev; u32 r = DXGI_ERROR_NOT_FOUND; void *unk = NULL;
    pthread_mutex_lock(&d->mu);
    Priv *p = o->priv; while (p && !guid_eq(&p->id, id)) p = p->next;
    if (!p) *size = 0;
    else if (narrow && p->low) { u32 have = *size; *size = 4; r = !data || have >= 4 ? D3D_OK : DXGI_ERROR_MORE_DATA; if (!r && data) { memcpy(data, &p->low, 4); atomic_fetch_add_explicit(&p->refs, 1, memory_order_relaxed); memcpy(&unk, p->data, sizeof unk); } }
    else if (!data) { *size = p->size; r = D3D_OK; }
    else if (*size < p->size) { *size = p->size; r = DXGI_ERROR_MORE_DATA; }
    else { memcpy(data, p->data, p->size); *size = p->size; r = D3D_OK; if (p->unk) { atomic_fetch_add_explicit(&p->refs, 1, memory_order_relaxed); memcpy(&unk, p->data, sizeof unk); } }
    pthread_mutex_unlock(&d->mu);
    if (unk) { com_call(unk, 1, 0, NULL); priv_free(p); }
    return r;
}
F(o_GetPrivateData) { return priv_get(P(Ob, 0), P(Guid, 1), P(u32, 2), P(void, 3), false); }
F(o_SetPrivateData) { return priv_set(P(Ob, 0), P(Guid, 1), U32(2), P(void, 3), false, 0); }
F(o_SetPrivateDataInterface) { u64 u = arg(c, 2); return priv_set(P(Ob, 0), P(Guid, 1), 8, u ? &u : NULL, u != 0, 0); }
// Mã 32 bit: con trỏ lưu bằng SetPrivateDataInterface đọc lại chỉ dài 4 byte
bool d3d11_private32(ApiFn fn, u32 *a, u64 *out);
bool d3d11_private32(ApiFn fn, u32 *a, u64 *out) {
    extern u64 wow_ptr64(u32), wow_obj64(u32, u32);
    if (fn != o_SetPrivateDataInterface && fn != o_GetPrivateData) return false;
    Ob *o = (Ob *)wow_ptr64(a[0]); const Guid *id = (const Guid *)(u64)a[1];
    if (fn == o_GetPrivateData) *out = priv_get(o, id, (u32 *)(u64)a[2], (void *)(u64)a[3], true);
    else { u64 u = wow_obj64(a[2], 0); *out = priv_set(o, id, 8, u ? &u : NULL, u != 0, a[2]); }
    return true;
}

// ======== tài nguyên ========
F(r_GetType) { if (P(u32, 1)) *P(u32, 1) = P(Ob, 0)->kind - K_BUF + 1u; return 0; }
F(r_SetEviction) { P(Res, 0)->evict = U32(1); return 0; }
F(r_GetEviction) { return P(Res, 0)->evict; }
// D3D10 đánh số cờ khác: KEYEDMUTEX 0x10, GDI 0x20
static u32 misc_in(const Dv *d, u32 m) { return !d->d10 ? m : m & ~0x37u ? M_TILED : (m & 7) | (m & 0x30) << 4; }
static u32 misc_out(const Res *r) { return r->o.dev->d10 ? (r->misc & 7) | (r->misc >> 4 & 0x30) : r->misc; }
F(b_GetDesc) { Res *r = P(Res, 0); u32 *d = P(u32, 1); d[0] = r->w; d[1] = r->usage; d[2] = r->bind; d[3] = r->cpu; d[4] = misc_out(r); if (!r->o.dev->d10) d[5] = r->stride; return 0; }
F(t1_GetDesc) { Res *r = P(Res, 0); u32 v[8] = { r->w, r->mips, r->layers, r->fmt, r->usage, r->bind, r->cpu, misc_out(r) }; memcpy(P(void, 1), v, sizeof v); return 0; }
static u64 t2_desc(Cpu *c, int n) { Res *r = P(Res, 0); u32 v[12] = { r->w, r->h, r->mips, r->layers, r->fmt, r->samples, r->quality, r->usage, r->bind, r->cpu, misc_out(r), r->layout }; memcpy(P(void, 1), v, (size_t)n * 4); return 0; }
F(t2_GetDesc) { return t2_desc(c, 11); }
F(t2_GetDesc1) { return t2_desc(c, 12); }
static u64 t3_desc(Cpu *c, int n) { Res *r = P(Res, 0); u32 v[10] = { r->w, r->h, r->d, r->mips, r->fmt, r->usage, r->bind, r->cpu, misc_out(r), r->layout }; memcpy(P(void, 1), v, (size_t)n * 4); return 0; }
F(t3_GetDesc) { return t3_desc(c, 9); }
F(t3_GetDesc1) { return t3_desc(c, 10); }

static u32 sub_mip(const Res *r, u32 s) { return r->mips ? s % r->mips : 0; }
static u32 sub_layer(const Res *r, u32 s) { return r->mips ? s / r->mips : 0; }
static inline u32 mip_of(u32 v, u32 m) { v = m < 32 ? v >> m : 0; return v ? v : 1; }
typedef struct { u64 p; u32 row, slice; } Init11;

static bool usage_ok(u32 usage, u32 bind, u32 cpu, bool has_init) { // luật của CreateBuffer và CreateTexture trên Windows
    if (usage > U_STAGING || cpu & ~(u32)(CPU_READ | CPU_WRITE)) return false;
    if (usage == U_IMMUTABLE && (!has_init || cpu || bind & ~(u32)(B_VERTEX | B_INDEX | B_CONST | B_SRV) || !bind)) return false;
    if (usage == U_DYNAMIC && (cpu != CPU_WRITE || !bind || bind & ~(u32)(B_VERTEX | B_INDEX | B_CONST | B_SRV))) return false;
    if (usage == U_STAGING && (bind || !cpu)) return false;
    if (usage == U_DEFAULT && cpu) return false;
    return !(bind & ~0x6ffu);
}
static u32 g_use(u32 bind, u32 misc) {
    static const u16 m[8] = { G_VERTEX, G_INDEX, G_CONST, G_SRV, G_SO, G_RT, G_DEPTH, G_UAV };
    u32 u = 0; for (int k = 0; k < 8; k++) if (bind >> k & 1) u |= m[k];
    return u | (misc & M_INDIRECT ? G_INDIRECT : 0u) | (misc & M_CUBE ? G_CUBE : 0u);
}
static u32 make_buffer(Dv *d, u32 size, u32 usage, u32 bind, u32 cpu, u32 misc, u32 stride, const Init11 *init, void **out) {
    if (out) *out = NULL;
    if (!size || (bind & B_DS) || (init && !init->p) || !usage_ok(usage, bind, cpu, init != NULL)) return E_INVALIDARG;
    if (bind & B_CONST && (bind != B_CONST || (size & 15) || (size > 65536 && !d->caps.cb_offset))) return E_INVALIDARG;
    if (misc & M_STRUCT && (!stride || stride & 3 || stride > 2048 || size % stride || misc & (M_RAW | M_INDIRECT) || bind & (B_VERTEX | B_INDEX | B_CONST))) return E_INVALIDARG;
    if (misc & M_RAW && bind && !(bind & (B_SRV | B_UAV))) return E_INVALIDARG;
    if (misc & (M_MIPS | M_CUBE | M_TILED) || (d->d10 && bind & B_UAV)) return E_INVALIDARG;
    if (!out) return D3D_FALSE;
    Res *r = ob_new(d, sizeof *r, K_BUF, 0); if (!r) return E_OUTOFMEMORY;
    r->evict = 0x78000000; r->w = size; r->h = r->d = r->layers = r->mips = r->samples = 1; r->usage = usage; r->bind = bind; r->cpu = cpu; r->misc = misc; r->stride = misc & M_STRUCT ? stride : 0;
    r->surf = (Sub){ vt_surf, &r->o }; r->dxres = (Sub){ vt_dxres, &r->o };
    r->b = gbuf_new(d->d, size, g_use(bind, misc), usage == U_STAGING ? G_STAGING : usage == U_DYNAMIC ? G_DYNAMIC : G_DEFAULT, init ? (const void *)init->p : NULL);
    if (!r->b) { ob_rel(r); return E_OUTOFMEMORY; }
    return (u32)give(out, r);
}
static Keyed *keyed_new(void);
static u32 make_tex(Dv *d, int kind, Res t, const Init11 *init, void **out);
enum { NV12 = 103, P010 = 104, P016 = 105 };
static inline bool planar(u32 fmt) { return fmt >= NV12 && fmt <= P016; }
static u32 make_planar(Dv *d, int kind, Res t, const Init11 *init, void **out) {
    if (kind != K_TEX2 || !t.w || !t.h || (t.w | t.h) & 1 || t.mips > 1 || t.samples != 1 || t.layers > 2048 || t.bind & ~(u32)(B_SRV | B_RT | B_UAV) || t.misc) return E_INVALIDARG;
    bool ten = t.fmt != NV12; u32 fmt = t.fmt; t.mips = 1; t.fmt = ten ? 56 : 61; Res c = t; c.fmt = ten ? 35 : 49; c.w /= 2; c.h /= 2; void *y = NULL, *uv = NULL; Init11 *two = NULL; // R16_UNORM và R16G16_UNORM, hay R8_UNORM và R8G8_UNORM
    if (init && !(two = malloc(2ul * t.layers * sizeof *two + 1))) return E_OUTOFMEMORY;
    if (init) for (u32 k = 0; k < t.layers; k++) { two[k] = two[t.layers + k] = init[k]; if (init[k].p) two[t.layers + k].p += (u64)init[k].row * t.h; } // lớp UV nằm ngay sau lớp Y, cùng số byte mỗi hàng
    u32 e = make_tex(d, kind, t, two, out ? &y : NULL); if (!e) e = make_tex(d, kind, c, two ? two + t.layers : NULL, &uv); free(two);
    if (e || !out) { ob_rel(y); return e; }
    ob_hold(uv); ob_rel(uv); Res *r = y; r->uv = uv; r->fmt = fmt; return (u32)give(out, r); // uv chỉ sống theo ảnh Y, không giữ thiết bị
}
// Cùng VkFormat không có nghĩa là cùng quyền ghi của view DXGI.
// Tài nguyên typeless được phép mang B_UAV, tên view phải có kiểu.
static bool typed_uav11(u32 fmt) {
    switch (fmt) {
    case 2: case 3: case 4: case 10: case 11: case 12: case 13: case 14:
    case 16: case 17: case 18: case 24: case 25: case 26: case 28:
    case 30: case 31: case 32: case 34: case 35: case 36: case 37: case 38:
    case 41: case 42: case 43: case 49: case 50: case 51: case 52: case 54:
    case 56: case 57: case 58: case 59: case 61: case 62: case 63: case 64:
    case 65: case 85: case 86: case 87: case 115:
        return true;
    default: return false;
    }
}
static u32 ms_levels(const Dv *d, const Res *t);
static u32 make_tex(Dv *d, int kind, Res t, const Init11 *init, void **out) { // t: chỉ các trường mô tả
    if (out) *out = NULL;
    if (planar(t.fmt)) return make_planar(d, kind, t, init, out);
    u32 most = t.w > t.h ? t.w : t.h, full = 1; if (kind == K_TEX3 && t.d > most) most = t.d;
    while (full < 32 && most >> full) full++;
    if (!t.mips) t.mips = full;
    if (!(t.f = dx_format(t.fmt)) || !t.w || !t.h || !t.d || !t.layers || !t.samples || t.mips > full) return E_INVALIDARG;
    const VkPhysicalDeviceLimits *lim = &d->d->props.limits;
    if (kind == K_TEX1 ? t.w > lim->maxImageDimension1D : kind == K_TEX2 ? most > lim->maxImageDimension2D : most > lim->maxImageDimension3D) return E_INVALIDARG;
    if (t.layers > 2048 || t.samples > 32 || t.samples & (t.samples - 1) || (t.samples > 1 && (t.mips > 1 || t.usage != U_DEFAULT || t.bind & B_UAV || init))) return E_INVALIDARG;
    if (t.quality && (t.samples < 2 || (t.quality < 0xfffffffeu && t.quality >= ms_levels(d, &t)))) return E_INVALIDARG; // 0xffffffff, 0xfffffffe: mẫu chuẩn và mẫu tâm
    if (t.misc & (M_INDIRECT | M_RAW | M_STRUCT) || (t.misc & (M_SHARED | M_KEYED)) == (M_SHARED | M_KEYED)) return E_INVALIDARG;
    const bool zfmt = t.fmt == 20 || t.fmt == 40 || t.fmt == 45 || t.fmt == 55, zpart = t.fmt == 21 || t.fmt == 22 || t.fmt == 46 || t.fmt == 47; // đã chốt kiểu D*: chỉ làm chiều sâu. Muốn đọc thì tạo typeless
    if ((zfmt && t.bind & ~(u32)B_DS) || (zpart && t.bind & (B_RT | B_DS)) || (t.bind & B_DS && !zfmt && t.fmt != t.f->typeless)) return E_INVALIDARG;
    if (kind == K_TEX3 && most > 2048) return E_INVALIDARG;
    if (!usage_ok(t.usage, t.bind, t.cpu, init != NULL) || t.bind & (B_VERTEX | B_INDEX | B_CONST | B_SO)) return E_INVALIDARG;
    if (t.bind & B_DS && (!t.f->depth || t.bind & (B_RT | B_UAV) || kind == K_TEX3)) return E_INVALIDARG;
    // Windows cho phép tạo ảnh sRGB với B_UAV nhưng không tạo UAV mang kiểu sRGB.
    if ((t.bind & B_UAV) && !typed_uav11(t.fmt)) {
        if (t.fmt == t.f->typeless) {
            if (t.fmt == 5 || t.fmt == 19 || t.fmt == 44) return E_INVALIDARG;
        } else if (t.fmt != 29 && t.fmt != 89 && t.fmt != 91) return E_INVALIDARG;
    }
    if (t.misc & M_CUBE && (kind != K_TEX2 || t.layers % 6 || t.w != t.h || t.samples > 1)) return E_INVALIDARG;
    if (t.misc & M_MIPS && (t.bind & (B_RT | B_SRV)) != (B_RT | B_SRV)) return E_INVALIDARG;
    if (t.usage == U_DYNAMIC && (t.mips > 1 || t.layers > 1)) return E_INVALIDARG;
    if (t.misc & M_TILED) return E_INVALIDARG;
    if (t.f->bw > 1 && (t.w % t.f->bw || t.h % t.f->bh || t.bind & (B_RT | B_DS | B_UAV))) return E_INVALIDARG;
    VkFormat fmt = t.bind & B_DS ? t.f->depth : t.f->vk;
    if (!fmt) return E_INVALIDARG;
    u32 n = t.layers * t.mips; GInit *gi = NULL;
    if (init) { for (u32 k = 0; k < n; k++) if (!init[k].p) return E_INVALIDARG; }
    if (!out) return D3D_FALSE;
    if (init) { if (!(gi = malloc(n * sizeof *gi))) return E_OUTOFMEMORY; for (u32 k = 0; k < n; k++) gi[k] = (GInit){ (const void *)init[k].p, init[k].row, init[k].slice }; }
    Res *r = ob_new(d, sizeof *r, kind, 0); if (!r) { free(gi); return E_OUTOFMEMORY; }
    Ob o = r->o; *r = t; r->o = o; r->evict = 0x78000000;
    if (scene_enabled()) r->generation = atomic_fetch_add(&scene_serial11,1);
    r->surf = (Sub){ vt_surf, &r->o }; r->dxres = (Sub){ vt_dxres, &r->o };
    // Định dạng typeless, hay ảnh vừa vẽ vừa đọc theo sRGB, thì view được đổi định dạng
    bool cast = t.f->typeless || t.f->srgb || t.bind & B_UAV;
    // Họ BC có mã typeless cả khi tài nguyên đã chốt kiểu.
    if (!d->d->bc && opt_compression() && bc_is(fmt) && t.fmt != t.f->typeless) cast = false;
    GTexDesc td = { t.w, t.h, t.d, t.layers, t.mips, t.samples, kind - K_TEX1 + 1, fmt, g_use(t.bind, t.misc) | (cast && !(t.bind & B_DS) ? G_MUTABLE : 0u), t.usage == U_STAGING ? G_STAGING : t.usage == U_DYNAMIC ? G_DYNAMIC : t.usage == U_IMMUTABLE ? G_IMMUTABLE : G_DEFAULT };
    if (t.misc & M_MIPS) td.use |= G_RT | G_SRV;
    r->t = gtex_new(d->d, &td, gi); free(gi);
    r->km = (Sub){ vt_km, &r->o };
    if (!r->t || (t.misc & M_KEYED && !(r->key = keyed_new()))) { ob_rel(r); return E_OUTOFMEMORY; }
    return (u32)give(out, r);
}
F(d_CreateBuffer) { u32 *p = P(u32, 1); return p ? make_buffer(dv_of(c), p[0], p[1], p[2], p[3], misc_in(dv_of(c), p[4]), dv_of(c)->d10 ? 0 : p[5], P(Init11, 2), P(void *, 3)) : E_INVALIDARG; }
F(d_CreateTexture1D) { u32 *p = P(u32, 1); if (!p) return E_INVALIDARG; return make_tex(dv_of(c), K_TEX1, (Res){ .w = p[0], .h = 1, .d = 1, .mips = p[1], .layers = p[2], .samples = 1, .fmt = p[3], .usage = p[4], .bind = p[5], .cpu = p[6], .misc = misc_in(dv_of(c), p[7]) }, P(Init11, 2), P(void *, 3)); }
static void gpu_trace(const char *op, u32 hr, u64 value, u32 detail);
static u32 tex2(Cpu *c, u32 layout) { u32 *p = P(u32, 1); u32 hr = make_tex(dv_of(c), K_TEX2, (Res){ .w = p[0], .h = p[1], .d = 1, .mips = p[2], .layers = p[3], .fmt = p[4], .samples = p[5], .quality = p[6], .usage = p[7], .bind = p[8], .cpu = p[9], .misc = misc_in(dv_of(c), p[10]), .layout = layout }, P(Init11, 2), P(void *, 3));
    if (hr >> 31 || (p[10] & (M_SHARED | M_NT | M_KEYED)))
        gpu_trace("CreateTexture2D", hr, ((u64)p[0] << 32) | p[1], (p[4] << 16) | (p[10] & 0xffff));
    return hr;
}
F(d_CreateTexture2D) { return P(u32, 1) ? tex2(c, 0) : E_INVALIDARG; }
F(d_CreateTexture2D1) { u32 *p = P(u32, 1); return !p || p[11] ? E_INVALIDARG : tex2(c, p[11]); }
static u32 tex3(Cpu *c) { u32 *p = P(u32, 1); return make_tex(dv_of(c), K_TEX3, (Res){ .w = p[0], .h = p[1], .d = p[2], .mips = p[3], .layers = 1, .samples = 1, .fmt = p[4], .usage = p[5], .bind = p[6], .cpu = p[7], .misc = misc_in(dv_of(c), p[8]) }, P(Init11, 2), P(void *, 3)); }
F(d_CreateTexture3D) { return P(u32, 1) ? tex3(c) : E_INVALIDARG; }
F(d_CreateTexture3D1) { u32 *p = P(u32, 1); return !p || p[9] ? E_INVALIDARG : tex3(c); }

// ======== view ========
enum { V_BUF = 1, V_1D, V_1DA, V_2D, V_2DA, V_2DMS, V_2DMSA, V_3D, V_CUBE, V_CUBEA, V_BUFEX }; // số của D3D11_SRV_DIMENSION; RTV và UAV cùng số tới 3D
F(v_GetResource) { View *v = P(View, 0); ob_add(v->res); *P(void *, 1) = v->res; return 0; }
F(v_GetDesc) { View *v = P(View, 0); memcpy(P(void, 1), v->desc, v->o.kind == K_SRV || (v->o.kind == K_DSV && !v->o.dev->d10) ? 24 : 20); return 0; }
F(v_GetDesc1) { View *v = P(View, 0); memcpy(P(void, 1), v->desc, v->o.kind == K_SRV ? 28 : 24); return 0; }
F(v10_GetDsvDesc) { View *v = P(View, 0); u32 *d = P(u32, 1); d[0] = v->desc[0]; d[1] = v->desc[1]; memcpy(d + 2, v->desc + 3, 12); return 0; }

static bool stencil_view(u32 f) { return f == 22 || f == 47; } // X32_TYPELESS_G8X24_UINT, X24_TYPELESS_G8_UINT
static u32 family(u32 f);
static Res *plane_of(Res *r, u32 fmt) { if (!r->uv) return r; bool ten = r->fmt != 103; u32 f = family(fmt); return f == family(ten ? 56 : 61) ? r : f == family(ten ? 35 : 49) ? r->uv : NULL; } // định dạng của view chọn lớp, đúng như Windows
static u32 family(u32 f) { const DxFmt *x = dx_format(f); return x && x->typeless ? x->typeless : f; }
// Tài nguyên typeless: view nào cùng họ cũng được, miễn đã chốt kiểu và hợp vai trò. Tài nguyên đã chốt kiểu: view phải đúng kiểu đó, trừ ảnh nền được vẽ bằng bản sRGB.
static bool view_fits(const Res *r, int kind, u32 f) {
    const bool z = f == 20 || f == 40 || f == 45 || f == 55; const u32 all = r->f->typeless;
    if (r->fmt != all) return f == r->fmt || (r->chain && kind == K_RTV && family(f) == family(r->fmt));
    if (f == all) return false;
    if (kind == K_UAV && r->f->bytes == 4 && r->f->bw == 1 && f >= 41 && f <= 43) return true; // R32_* đọc ghi được mọi họ 32 bit
    return family(f) == all && z == (kind == K_DSV);
}
static u32 make_view(Dv *d, Res *r, int kind, const u32 *in, int words, void **out) {
    static const u32 need[4] = { B_SRV, B_UAV, B_RT, B_DS }, use[4] = { G_SRV, G_UAV, G_RT, G_DEPTH };
    if (out) *out = NULL;
    if (!r || r->o.dev != d || !(r->bind & need[kind - K_SRV])) return E_INVALIDARG;
    u32 v[8] = { 0 }; if (in) memcpy(v, in, (size_t)words * 4);
    if (kind == K_DSV && in) { static const u8 m[7] = { 0, V_1D, V_1DA, V_2D, V_2DA, V_2DMS, V_2DMSA }; if (v[1] > 6 || !v[1]) return E_INVALIDARG; v[1] = m[v[1]]; }
    if (in && !v[1]) return E_INVALIDARG;
    u32 flags = kind == K_DSV ? v[2] : 0, *u = kind == K_DSV ? v + 3 : v + 2;
    if (!v[0]) v[0] = r->fmt;
    bool ms = r->samples > 1, arr = r->layers > 1, whole = !in;
    if (whole) { // không có mô tả: nhìn cả tài nguyên
        memset(u, 0, 5 * 4 - (kind == K_DSV ? 4 : 0));
        bool srv = kind == K_SRV; u32 mips = srv ? ~0u : 0;
        if (r->o.kind == K_BUF) { v[1] = V_BUF; u32 el = r->stride; if (!el) { const DxFmt *f = dx_format(v[0]); if (!f || !v[0]) return E_INVALIDARG; el = f->bytes; } u[1] = r->w / el; }
        else if (r->o.kind == K_TEX3) { v[1] = V_3D; if (srv) u[1] = mips; else u[2] = ~0u; }
        else if (r->o.kind == K_TEX2 && r->misc & M_CUBE && srv) { v[1] = r->layers > 6 ? V_CUBEA : V_CUBE; u[1] = mips; u[3] = r->layers / 6; }
        else {
            bool one = r->o.kind == K_TEX1;
            v[1] = one ? (arr ? V_1DA : V_1D) : ms ? (arr ? V_2DMSA : V_2DMS) : arr ? V_2DA : V_2D;
            if (ms) { if (arr) u[1] = r->layers; } else if (srv) { u[1] = mips; if (arr) u[3] = r->layers; } else if (arr) u[2] = r->layers;
        }
    }
    View t = { .res = r, .mips = 1, .layers = 1 }; u32 dim = v[1]; VkImageViewType vt = VK_IMAGE_VIEW_TYPE_2D;
    GViewDesc g = { .tex = r->t };
    const DxFmt *f = dx_format(v[0]);
    if (dim == V_BUF || (dim == V_BUFEX && kind == K_SRV)) {
        if (r->o.kind != K_BUF || kind == K_DSV) return E_INVALIDARG;
        bool raw = kind != K_RTV && (kind == K_UAV || dim == V_BUFEX) && u[2] & 1; u32 el;
        if (raw) { if (!(r->misc & M_RAW) || v[0] != 39 || u[0] & 3) return E_INVALIDARG; el = 4; }
        else if (r->stride && v[0] && kind != K_RTV) return E_INVALIDARG; // StructuredBuffer không có định dạng
        else if (r->stride && !v[0]) el = r->stride;
        else { if (!f || f->bw > 1 || !v[0] || (kind == K_UAV && !typed_uav11(v[0]))) return E_INVALIDARG; el = f->bytes; g.fmt = f->vk; }
        if (!u[1] || (u64)(u[0] + (u64)u[1]) * el > r->w) return E_INVALIDARG;
        g.tex = NULL; g.buf = r->b; g.off = (u64)u[0] * el; g.size = (u64)u[1] * el; g.stride = r->stride && !v[0] ? el : 0;
        if (kind == K_UAV && u[2] & 6) { if (!g.stride || (u[2] & 6) == 6) return E_INVALIDARG; u32 zero = 0; if (!(t.counter = gbuf_new(d->d, 4, G_UAV | G_INDIRECT, G_DEFAULT, &zero))) return E_OUTOFMEMORY; g.counter = t.counter; }
    } else {
        if (r->o.kind == K_BUF || !f || (kind == K_UAV && !typed_uav11(v[0]))) return E_INVALIDARG;
        bool srv = kind == K_SRV; int k = r->o.kind;
        switch (dim) {
        case V_1D: case V_2D: if ((dim == V_1D) != (k == K_TEX1) || k == K_TEX3 || ms) return E_INVALIDARG; t.mip = u[0]; t.mips = srv ? u[1] : 1; vt = dim == V_1D ? VK_IMAGE_VIEW_TYPE_1D : VK_IMAGE_VIEW_TYPE_2D; break;
        case V_1DA: case V_2DA: { if ((dim == V_1DA) != (k == K_TEX1) || k == K_TEX3 || ms) return E_INVALIDARG; t.mip = u[0]; u32 *l = u + 1; if (srv) { t.mips = u[1]; l++; } t.layer = l[0]; t.layers = l[1]; vt = dim == V_1DA ? VK_IMAGE_VIEW_TYPE_1D_ARRAY : VK_IMAGE_VIEW_TYPE_2D_ARRAY; break; }
        case V_2DMS: if (k != K_TEX2 || kind == K_UAV) return E_INVALIDARG; break;
        case V_2DMSA: if (k != K_TEX2 || kind == K_UAV) return E_INVALIDARG; t.layer = u[0]; t.layers = u[1]; vt = VK_IMAGE_VIEW_TYPE_2D_ARRAY; break;
        case V_3D: if (k != K_TEX3 || kind == K_DSV) return E_INVALIDARG; t.mip = u[0]; if (srv) t.mips = u[1]; vt = VK_IMAGE_VIEW_TYPE_3D;
            if (!srv && t.mip < r->mips) {
                u32 z = mip_of(r->d, t.mip);
                if (u[1] >= z || !u[2] || (u[2] != ~0u && u[2] > z - u[1])) return E_INVALIDARG;
                if (u[2] == ~0u) u[2] = z - u[1];
                if (kind == K_RTV) { t.layer = u[1]; t.layers = u[2]; vt = VK_IMAGE_VIEW_TYPE_2D_ARRAY; }
            }
            break;
        case V_CUBE: case V_CUBEA: if (!srv || !(r->misc & M_CUBE)) return E_INVALIDARG; t.mip = u[0]; t.mips = u[1]; t.layers = 6; vt = VK_IMAGE_VIEW_TYPE_CUBE; if (dim == V_CUBEA) { t.layer = u[2]; if (u[3] != ~0u && u[3] > 341) return E_INVALIDARG; t.layers = u[3] == ~0u ? r->layers - t.layer : u[3] * 6; vt = VK_IMAGE_VIEW_TYPE_CUBE_ARRAY; } break;
        default: return E_INVALIDARG;
        }
        if (t.mip >= r->mips) return E_INVALIDARG;
        if (t.mips > r->mips - t.mip) { if (t.mips != ~0u) return E_INVALIDARG; t.mips = r->mips - t.mip; }
        if (k != K_TEX3) { if (t.layer >= r->layers) return E_INVALIDARG; if (t.layers > r->layers - t.layer) { if (t.layers != ~0u) return E_INVALIDARG; t.layers = r->layers - t.layer; } }
        if (!t.mips || !t.layers) return E_INVALIDARG;
        Res *pl = plane_of(r, v[0]); if (!pl || (!r->uv && !view_fits(r, kind, v[0]))) return E_INVALIDARG;
        if (kind == K_DSV && (flags > 3 || (flags & 2 && v[0] != 45 && v[0] != 20))) return E_INVALIDARG;
        g.tex = pl->t;
        g.map = (VkComponentMapping){ 0, 0, 0, 0 };
        if (r->bind & B_DS) { // ảnh chiều sâu: Vulkan bắt view cùng định dạng, chọn mặt bằng aspect
            g.fmt = r->f->depth;
            if (srv) {
                bool st = stencil_view(v[0]); g.aspect = st ? VK_IMAGE_ASPECT_STENCIL_BIT : VK_IMAGE_ASPECT_DEPTH_BIT;
                g.map = st ? (VkComponentMapping){ VK_COMPONENT_SWIZZLE_ZERO, VK_COMPONENT_SWIZZLE_R, VK_COMPONENT_SWIZZLE_ZERO, VK_COMPONENT_SWIZZLE_ONE } : (VkComponentMapping){ VK_COMPONENT_SWIZZLE_R, VK_COMPONENT_SWIZZLE_ZERO, VK_COMPONENT_SWIZZLE_ZERO, VK_COMPONENT_SWIZZLE_ONE };
            }
        } else { g.fmt = f->vk; if (srv) g.map = (VkComponentMapping){ f->swizzle[0], f->swizzle[1], f->swizzle[2], f->swizzle[3] }; }
        if (!g.fmt) return E_INVALIDARG;
        g.type = vt; g.mip = t.mip; g.mips = t.mips; g.layer = t.layer; g.layers = t.layers; g.read_depth = t.rd = flags & 1; g.read_stencil = t.rs = flags >> 1 & 1;
        // GetDesc trả số thật, không trả -1
        if (srv && dim != V_2DMS && dim != V_2DMSA) u[1] = t.mips;
        if (dim == V_1DA || dim == V_2DA) u[srv ? 3 : 2] = t.layers; else if (dim == V_2DMSA) u[1] = t.layers; else if (dim == V_CUBEA) u[3] = t.layers / 6;
    }
    if (!out) { if (t.counter) gbuf_free(t.counter); return D3D_FALSE; }
    View *w = ob_new(d, sizeof *w, kind, 0); if (!w) { if (t.counter) gbuf_free(t.counter); return E_OUTOFMEMORY; }
    Ob o = w->o; *w = t; w->o = o; ob_hold(r); atomic_fetch_add(&r->nview, 1); memcpy(w->desc, v, sizeof w->desc);
    if (kind == K_DSV) { static const u8 m[8] = { 0, 0, 1, 2, 3, 4, 5, 6 }; w->desc[1] = m[v[1]]; }
    w->view=g;
    if (!(w->v = gview_new(d->d, &g, use[kind - K_SRV]))) { ob_rel(w); return E_FAIL; }
    return (u32)give(out, w);
}
F(d_CreateSRV) { return make_view(dv_of(c), P(Res, 1), K_SRV, P(u32, 2), 6, P(void *, 3)); }
F(d_CreateUAV) { return make_view(dv_of(c), P(Res, 1), K_UAV, P(u32, 2), 5, P(void *, 3)); }
F(d_CreateRTV) { return make_view(dv_of(c), P(Res, 1), K_RTV, P(u32, 2), 5, P(void *, 3)); }
F(d_CreateDSV) { return make_view(dv_of(c), P(Res, 1), K_DSV, P(u32, 2), 6, P(void *, 3)); }
F(d_CreateSRV1) { return make_view(dv_of(c), P(Res, 1), K_SRV, P(u32, 2), 7, P(void *, 3)); }
F(d_CreateUAV1) { return make_view(dv_of(c), P(Res, 1), K_UAV, P(u32, 2), 6, P(void *, 3)); }
F(d_CreateRTV1) { return make_view(dv_of(c), P(Res, 1), K_RTV, P(u32, 2), 6, P(void *, 3)); }
F(d10_CreateDSV) { u32 *p = P(u32, 2), v[6]; if (p) { v[0] = p[0]; v[1] = p[1]; v[2] = 0; memcpy(v + 3, p + 2, 12); } return make_view(dv_of(c), P(Res, 1), K_DSV, p ? v : NULL, 6, P(void *, 3)); }

// ======== shader, input layout ========
// spec[2]: buffer có thể bắt đầu ở chỗ driver không nhận, shader phải cộng độ lệch. spec[3]: số mẫu của đích vẽ, cho GetRenderTargetSampleCount
bool gfx_lean(const Dev *d) __attribute__((weak));
static void opts_for(Dv *d, ShOpts *o) {
    *o = (ShOpts){ 0 }; gfx_opts(d->d, o);
    // d3d_sm5 có thể đọc UAV R32 bằng định dạng tường minh trên GPU thiếu đọc không kiểu.
    o->spec[1] = !d->d->f.shaderStorageImageReadWithoutFormat;
    if (gfx_lean) o->spec[2] = gfx_lean(d->d);
}
static bool translate(const void *code, size_t n, const ShOpts *o, Shader *s) { // qua kho trên đĩa nếu có
    u64 salt = spv_opts_key && spv_cache_get && spv_cache_put ? spv_opts_key(o) : 0; if (salt) { salt = (salt ^ 0x11d42) * 1099511628211ull | 1; if (spv_cache_get(code, n, salt, s)) return true; }
    if (!shader_dxbc(code, n, o, s)) return false;
    if (salt) spv_cache_put(code, n, salt, s);
    return true;
}
// Both initial creation and IFCE rebinding must validate stores after specialization.
// The caller owns s (including on error) and uses o->gs_split for the final pipeline.
static u32 translate_stage11(Dv *d, int stage, const void *code, size_t size, ShOpts *o, Shader *s) {
    bool native_stores = d->d->f.vertexPipelineStoresAndAtomics;
    o->vs_uav_compute = stage == SH_VS && !native_stores;
    // The disk cache key does not include the selected interface function tables.
    bool ok = o->class_tables ? shader_dxbc(code, size, o, s) : translate(code, size, o, s);
    if (!ok) return E_INVALIDARG;
    if (s->stage != stage && !(o->so_count && stage == SH_GS && (s->stage == SH_VS || s->stage == SH_DS)))
        return E_INVALIDARG;
    if (s->stage > SH_GS || native_stores || s->vs_uav_compute || o->so_compute) return 0;
    for (int k = 0; k < s->res_n; ++k) {
        // Read-only UAVs are decorated NonWritable by the SM5 translator.
        if (s->res[k].cls != RES_UAV || !(s->res[k].written || s->res[k].counter)) continue;
        if ((stage != SH_GS && stage != SH_HS && stage != SH_DS) || o->so_count || dxbc_chunk(code, size, "DXIL", NULL))
            return E_NOTIMPL;
        shader_free(s);
        o->gs_split = true;
        if (!shader_dxbc(code, size, o, s) || s->stage != stage) return E_NOTIMPL;
        break;
    }
    return 0;
}
static bool shader_uses_uav11(const Shader *s, const ShOpts *o) {
    if (o->gs_split) return true;
    for (int k = 0; k < s->res_n; ++k) if (s->res[k].cls == RES_UAV) return true;
    return false;
}
#include "d3d11_class.h"
bool dxbc_asks_samples(const void *blob, size_t size); // d3d_sm5.c
static u32 dxbc_version(const void *code, u64 size) { // từ đầu của mã shader: tầng << 16 | bản chính << 4 | bản phụ. 0 khi không thấy
    u32 n = 0, v = 0; const u8 *p = dxbc_chunk(code, size, "SHEX", &n); if (!p) p = dxbc_chunk(code, size, "SHDR", &n);
    if (p && n >= 8) memcpy(&v, p, 4);
    return v;
}
static int dxbc_stage(const void *code, u64 size) { // tầng ghi trong mã, -1 khi không thấy
    static const i8 m[6] = { SH_PS, SH_VS, SH_GS, SH_HS, SH_DS, SH_CS };
    const u32 v = dxbc_version(code, size); return v && v >> 16 < 6 ? m[v >> 16] : -1;
}
bool dxbc_intact(const void *blob, size_t size); // nt_d3dc.c: đúng độ dài và tổng kiểm
static void so_free(SoPass *p) {
    if (!p) return;
    for (SoVar *v = p->made, *n; v; v = n) { n = v->next; gshader_free(v->shader); free(v); }
    for (u32 k = 0; k < p->n; k++) free((char *)p->decl[k].name);
    free(p->decl); free(p);
}
static SoPass *so_keep(const SoField *f, u32 n, const u32 stride[4], int raster) {
    SoPass *p = calloc(1, sizeof *p); if (!p || !(p->decl = calloc(n, sizeof *p->decl))) { free(p); return NULL; }
    memcpy(p->stride, stride, sizeof p->stride); p->raster = raster;
    for (; p->n < n; p->n++) { p->decl[p->n] = f[p->n]; if (f[p->n].name && !(p->decl[p->n].name = strdup(f[p->n].name))) { so_free(p); return NULL; } }
    return p;
}
static u32 make_shader(Dv *d, int stage, const void *code, u64 size, const void *so, u32 so_n, const u32 *strides, u32 nstride, u32 raster, void **out) {
    if (out) *out = NULL;
    if (!code || size < 32 || size > 1u << 30 || !dxbc_intact(code, size)) return E_INVALIDARG;
    const u32 model = dxbc_version(code, size) & 255; // mức tính năng nào nhận tới Shader Model nào
    static const u8 unsigned_[16]; const bool hand = !memcmp((const u8 *)code + 4, unsigned_, 16); // shader ghép tay để trống tổng kiểm: không xét mức
    if (!hand && model > (d->level >= 0xb000 ? 0x5fu : d->level >= 0xa100 ? 0x41u : 0x40u)) return E_INVALIDARG;
    ShOpts o; opts_for(d, &o);
    if (so_n) {
        const SoField *f = so; u32 room[4] = { 0 };
        for (u32 k = 0; k < so_n; k++) if (f[k].slot < 4) room[f[k].slot] += f[k].count * 4u;
        for (u32 k = 0; k < nstride && strides; k++) if (k > 3 || strides[k] & 3 || strides[k] > 2048 || (room[k] && strides[k] < room[k])) return E_INVALIDARG;
        if (raster > 3 && raster != ~0u) return E_INVALIDARG;
        o.so_compute = raster == ~0u && d->so_compute && (!d->d->xfb || dxbc_stage(code, size) == SH_GS); // không qua GS thì chỉ có một luồng, driver nào có xfb cũng ghi được
        if (!o.so_compute && !d->d->xfb) return E_NOTIMPL;
        o.xfb = true; o.so_decl = so; o.so_count = so_n; o.so_raster = (int)raster;
        for (u32 k = 0; k < 4 && k < nstride && strides; k++) o.so_stride[k] = strides[k];
    }
    Shader s = { 0 };
    u32 hr = translate_stage11(d, stage, code, size, &o, &s);
    if (hr) {
        if (s.err[0]) fprintf(stderr, "vigil: d3d11: shader kh?ng d?ch ???c: %s\n", s.err);
        shader_free(&s); return hr;
    }
    if (!out) { shader_free(&s); return D3D_FALSE; }
    Sha *h = ob_new(d, sizeof *h, K_SHADER, stage); if (!h) { shader_free(&s); return E_OUTOFMEMORY; }
    static _Atomic u32 uid; h->uid = atomic_fetch_add(&uid, 1) + 1;
    h->uav = shader_uses_uav11(&s, &o);
    if (stage == SH_PS) { for (int k = 0; k < s.out_n; k++) h->dual |= s.out[k].reg == 1 && !strncasecmp(s.out[k].name, "SV_Target", 9); h->count = dxbc_asks_samples(code, size); }
    if (scene_enabled() && (stage == SH_VS || stage == SH_PS)) {
        h->hints = scene_code(code,size);
        h->serial = atomic_fetch_add(&scene_serial11,1);
    }
    if (stage == SH_PS) h->linear = dxbc_linear_mask(code,size);
    bool varying = false;
    if (stage == SH_VS && !dxbc_chunk(code,size,"DXIL",NULL))
        for (int i=0; i<s.out_n; i++) if (!s.out[i].sysval) varying = true;
    if (so_n && s.stage != SH_GS && !o.so_compute && !(h->pass = so_keep(so, so_n, o.so_stride, (int)raster))) { shader_free(&s); ob_rel(h); return E_OUTOFMEMORY; }
    if (h->dual || h->count || h->linear || varying || h->pass || stage == SH_DS || (stage == SH_VS && d->so_compute) ||
        (stage == SH_PS && h->hints == (SC_DIMENSIONS|SC_LOAD))) {
        if ((h->blob = malloc(size))) { memcpy(h->blob, code, size); h->size = size; }
        else h->dual = h->count = false;
    }
    h->s = o.gs_split ? gshader_split_gs(d->d, &s) : o.so_compute ? gshader_so(d->d, &s, &o) : gshader_new(d->d, &s); shader_free(&s);
    if (!h->s) { ob_rel(h); return E_FAIL; }
    return (u32)give(out, h);
}
static u64 shader_fn(Cpu *c,int stage,bool link) {
    Link *l=link?P(Link,3):NULL; void **out=P(void *,link?4:3);
    if (l && (l->o.kind!=K_LINK || l->o.dev!=dv_of(c))) return E_INVALIDARG;
    u32 n=0; const u8 *data=P(void,1)?dxbc_chunk(P(void,1),arg(c,2),"IFCE",&n):NULL;
    if (data && !l) { if (out) *out=NULL; return E_INVALIDARG; }
    u32 hr=make_shader(dv_of(c),stage,P(void,1),arg(c,2),NULL,0,NULL,0,0,out);
    if (!hr && data && out && *out) {
        Sha *h=*out;
        if (!class_register(l,data,n)) { ob_rel(h); *out=NULL; return E_INVALIDARG; }
        if (!h->blob) {
            h->size=arg(c,2); h->blob=malloc(h->size);
            if (!h->blob) { ob_rel(h); *out=NULL; return E_OUTOFMEMORY; }
            memcpy(h->blob,P(void,1),h->size);
        }
        h->link=l; ob_hold(l);
    }
    return hr;
}
F(d_CreateVS) { return shader_fn(c, SH_VS, true); } F(d_CreateGS) { return shader_fn(c, SH_GS, true); } F(d_CreatePS) { return shader_fn(c, SH_PS, true); }
F(d_CreateHS) { return shader_fn(c, SH_HS, true); } F(d_CreateDS) { return shader_fn(c, SH_DS, true); } F(d_CreateCS) { return shader_fn(c, SH_CS, true); }
F(d10_CreateVS) { return shader_fn(c, SH_VS, false); } F(d10_CreateGS) { return shader_fn(c, SH_GS, false); } F(d10_CreatePS) { return shader_fn(c, SH_PS, false); }
F(d_CreateGSSO) { return !P(void, 3) && U32(4) ? E_INVALIDARG : make_shader(dv_of(c), SH_GS, P(void, 1), arg(c, 2), P(void, 3), U32(4), P(u32, 5), U32(6), U32(7), P(void *, 9)); }
typedef struct { u32 stream; u32 pad; const char *name; u32 index; u8 start, count, slot, pad2; } SoDecl;
F(d10_CreateGSSO) { // bản D3D10: không có stream, chỉ một bước nhảy
    const struct { const char *name; u32 index; u8 start, count, slot, pad; } *in = P(void, 3); u32 n = U32(4), st[4] = { U32(5) };
    if (n > 64 || (n && !in)) return E_INVALIDARG;
    SoDecl s[64]; for (u32 k = 0; k < n; k++) s[k] = (SoDecl){ 0, 0, in[k].name, in[k].index, in[k].start, in[k].count, in[k].slot, 0 };
    if (n && !st[0]) for (u32 k = 0; k < n; k++) if (s[k].slot < 4) st[s[k].slot] += s[k].count * 4u;
    return make_shader(dv_of(c), SH_GS, P(void, 1), arg(c, 2), s, n, st, 4, 0, P(void *, 6));
}
typedef struct { const char *name; u32 index, fmt, slot, off, cls, step; } Elem; // D3D11_INPUT_ELEMENT_DESC
static bool vertex_format(u32 f) { return (f != 65 && f != 115 && typed_uav11(f)) || (f >= 6 && f <= 8) || (f >= 85 && f <= 88); }
F(d_CreateInputLayout) {
    Dv *d = dv_of(c); const Elem *e = P(Elem, 1); u32 n = U32(2); void **out = P(void *, 5); if (out) *out = NULL;
    if ((n && !e) || n > 32 || !P(void, 3)) return E_INVALIDARG;
    u32 len = 0; const char *tag = "ISGN"; const u8 *ch = dxbc_chunk(P(void, 3), arg(c, 4), tag, &len);
    if (!ch) ch = dxbc_chunk(P(void, 3), arg(c, 4), tag = "ISG1", &len);
    ShElem in[32]; int in_n = ch ? dxbc_signature(ch, len, tag, in, 32) : -1;
    if (in_n < 0) return E_INVALIDARG;
    Lay l = { 0 }; u32 next[VBS] = { 0 }; i8 cls[VBS]; memset(cls, -1, sizeof cls); u32 step[VBS] = { 0 };
    for (u32 k = 0; k < n; k++) {
        const DxFmt *f = dx_format(e[k].fmt);
        if (!e[k].name || !f || !vertex_format(e[k].fmt) || e[k].slot >= VBS || e[k].cls > 1 || (!e[k].cls && e[k].step)) return E_INVALIDARG;
        u32 al = f->bytes < 4 ? f->bytes : 4, off = e[k].off == ~0u ? (next[e[k].slot] + al - 1) & ~(al - 1) : e[k].off;
        if (off & (al - 1)) return E_INVALIDARG;
        if (cls[e[k].slot] >= 0 && (cls[e[k].slot] != (i8)e[k].cls || step[e[k].slot] != e[k].step)) return E_INVALIDARG; // một khe chỉ có một nhịp đọc
        cls[e[k].slot] = (i8)e[k].cls; step[e[k].slot] = e[k].step;
        for (u32 j = 0; j < k; j++) if (e[j].index == e[k].index && !strcasecmp(e[j].name, e[k].name)) return E_INVALIDARG;
        next[e[k].slot] = off + f->bytes;
        for (int j = 0; j < in_n; j++) if (in[j].index == e[k].index && !strcasecmp(in[j].name, e[k].name)) { l.at[l.n++] = (GAttr){ in[j].reg, e[k].slot, off, f->vk, e[k].cls != 0, e[k].step }; break; }
    }
    for (int j = 0; j < in_n; j++) { // mọi đầu vào của VS phải có nguồn, trừ giá trị hệ thống
        if (in[j].sysval == 6 || in[j].sysval == 7 || in[j].sysval == 8 || !strncasecmp(in[j].name, "SV_VertexID", 11) || !strncasecmp(in[j].name, "SV_InstanceID", 13)) continue;
        bool hit = false; for (u32 k = 0; k < n; k++) hit |= in[j].index == e[k].index && !strcasecmp(in[j].name, e[k].name);
        if (!hit) return E_INVALIDARG;
    }
    if (!out) return D3D_FALSE;
    Lay *o = ob_new(d, sizeof *o, K_LAYOUT, 0); if (!o) return E_OUTOFMEMORY;
    memcpy(o->at, l.at, sizeof l.at); o->n = l.n;
    return give(out, o);
}

// ======== đối tượng trạng thái: cùng mô tả thì trả cùng đối tượng, như Windows ========
static bool raster_fill(const u32 *d, GRaster *r) {
    if (d[0] != 2 && d[0] != 3) return false;
    if (d[1] < 1 || d[1] > 3) return false;
    float cl, sl; memcpy(&cl, d + 4, 4); memcpy(&sl, d + 5, 4); if (isnan(cl) || isnan(sl)) return false;
    *r = (GRaster){ .cull = (u8)(d[1] - 1), .front_ccw = !!d[2], .wire = d[0] == 2, .depth_clip = !!d[6], .scissor = !!d[7], .msaa = !!d[8], .line_aa = !!d[9], .bias = (i32)d[3], .bias_clamp = cl, .bias_slope = sl };
    return true;
}
static bool depth_fill(const u32 *d, GDepth *g) {
    *g = (GDepth){ .test = !!d[0], .write = d[0] && d[1], .stencil = !!d[3], .rmask = (u8)d[4], .wmask = (u8)(d[4] >> 8) };
    if (d[0] && (d[2] < 1 || d[2] > 8 || d[1] > 1)) return false;
    g->cmp = d[2] >= 1 && d[2] <= 8 ? (u8)(d[2] - 1) : VK_COMPARE_OP_ALWAYS;
    for (int k = 0; k < 2; k++) {
        const u32 *s = d + 5 + 4 * k; u8 v[4];
        for (int j = 0; j < 4; j++) { if (s[j] < 1 || s[j] > 8) { if (d[3]) return false; v[j] = 0; } else v[j] = (u8)(s[j] - 1); }
        if (k) memcpy(&g->back, v, 4); else memcpy(&g->front, v, 4);
    }
    return true;
}
static int blend_factor(u32 v, bool alpha) {
    static const u8 m[20] = { 255, VK_BLEND_FACTOR_ZERO, VK_BLEND_FACTOR_ONE, VK_BLEND_FACTOR_SRC_COLOR, VK_BLEND_FACTOR_ONE_MINUS_SRC_COLOR, VK_BLEND_FACTOR_SRC_ALPHA, VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA, VK_BLEND_FACTOR_DST_ALPHA, VK_BLEND_FACTOR_ONE_MINUS_DST_ALPHA,
        VK_BLEND_FACTOR_DST_COLOR, VK_BLEND_FACTOR_ONE_MINUS_DST_COLOR, VK_BLEND_FACTOR_SRC_ALPHA_SATURATE, 255, 255, VK_BLEND_FACTOR_CONSTANT_COLOR, VK_BLEND_FACTOR_ONE_MINUS_CONSTANT_COLOR, VK_BLEND_FACTOR_SRC1_COLOR, VK_BLEND_FACTOR_ONE_MINUS_SRC1_COLOR, VK_BLEND_FACTOR_SRC1_ALPHA, VK_BLEND_FACTOR_ONE_MINUS_SRC1_ALPHA };
    if (v > 19 || m[v] == 255) return -1;
    if (alpha) { if (v == 3 || v == 4 || v == 9 || v == 10 || v == 16 || v == 17) return -1; if (v == 14) return VK_BLEND_FACTOR_CONSTANT_ALPHA; if (v == 15) return VK_BLEND_FACTOR_ONE_MINUS_CONSTANT_ALPHA; }
    return m[v];
}
static bool blend_fill(const u32 *d, GBlend *b) { // d: D3D11_BLEND_DESC1
    static const u8 lop[16] = { VK_LOGIC_OP_CLEAR, VK_LOGIC_OP_SET, VK_LOGIC_OP_COPY, VK_LOGIC_OP_COPY_INVERTED, VK_LOGIC_OP_NO_OP, VK_LOGIC_OP_INVERT, VK_LOGIC_OP_AND, VK_LOGIC_OP_NAND, VK_LOGIC_OP_OR, VK_LOGIC_OP_NOR, VK_LOGIC_OP_XOR, VK_LOGIC_OP_EQUIVALENT, VK_LOGIC_OP_AND_REVERSE, VK_LOGIC_OP_AND_INVERTED, VK_LOGIC_OP_OR_REVERSE, VK_LOGIC_OP_OR_INVERTED };
    *b = (GBlend){ .a2c = !!d[0], .independent = !!d[1], .sample_mask = ~0u };
    for (int k = 0; k < 8; k++) {
        const u32 *r = d + 2 + 10 * (d[1] ? k : 0);
        b->rt[k].mask = (u8)(r[9] & 15); b->rt[k].on = !!r[0]; b->on |= !!r[0];
        if (r[1]) { if (r[8] > 15 || r[0] || d[1]) return false; b->logic = true; b->op = lop[r[8]]; }
        if (!r[0]) continue;
        int s = blend_factor(r[2], false), t = blend_factor(r[3], false), sa = blend_factor(r[5], true), ta = blend_factor(r[6], true);
        if (s < 0 || t < 0 || sa < 0 || ta < 0 || r[4] < 1 || r[4] > 5 || r[7] < 1 || r[7] > 5) return false;
        b->rt[k].src = (u8)s; b->rt[k].dst = (u8)t; b->rt[k].op = (u8)(r[4] - 1); b->rt[k].srca = (u8)sa; b->rt[k].dsta = (u8)ta; b->rt[k].opa = (u8)(r[7] - 1);
    }
    return true;
}
static GSamp *samp_make(Dev *d, const u32 *s) {
    u32 f = s[0]; float v[13]; memcpy(v, s, sizeof v); bool aniso = f >> 6 & 1; u32 red = f >> 7 & 3;
    static const u8 ad[6] = { 0, VK_SAMPLER_ADDRESS_MODE_REPEAT, VK_SAMPLER_ADDRESS_MODE_MIRRORED_REPEAT, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE, VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER, VK_SAMPLER_ADDRESS_MODE_MIRROR_CLAMP_TO_EDGE };
    VkSamplerReductionModeCreateInfo rm = { .sType = VK_STRUCTURE_TYPE_SAMPLER_REDUCTION_MODE_CREATE_INFO, .reductionMode = red == 2 ? VK_SAMPLER_REDUCTION_MODE_MIN : VK_SAMPLER_REDUCTION_MODE_MAX };
    float lim = d->props.limits.maxSamplerLodBias, bias = v[4] < -lim ? -lim : v[4] > lim ? lim : v[4];
    VkSamplerCreateInfo i = { .sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO, .pNext = red >= 2 && d->f12.samplerFilterMinmax ? &rm : NULL, .magFilter = f >> 2 & 1, .minFilter = f >> 4 & 1, .mipmapMode = f & 1,
        .addressModeU = ad[s[1]], .addressModeV = ad[s[2]], .addressModeW = ad[s[3]], .mipLodBias = bias, .anisotropyEnable = aniso && d->f.samplerAnisotropy && s[5] > 1, .maxAnisotropy = s[5] > 1 ? (float)s[5] : 1,
        .compareEnable = red == 1, .compareOp = red == 1 ? (VkCompareOp)(s[6] - 1) : VK_COMPARE_OP_NEVER, .minLod = v[11], .maxLod = v[12] < v[11] ? v[11] : v[12], .borderColor = VK_BORDER_COLOR_FLOAT_TRANSPARENT_BLACK };
    if (i.maxAnisotropy > d->props.limits.maxSamplerAnisotropy) i.maxAnisotropy = d->props.limits.maxSamplerAnisotropy;
    return gsamp_new(d, &i, v + 7);
}
// Normalize the public descriptor before hashing. GetDesc1 returns the
// effective target descriptors, including replicated non-independent slots.
static bool canonical_blend11(u32 *desc) {
    for (int k = 0; k < 8; ++k) {
        u32 *rt = desc + 2 + 10 * k;
        if (!desc[1] && k) { memcpy(rt, desc + 2, 10 * sizeof *rt); continue; }
        if (rt[9] & ~15u) return false;
        rt[0] = !!rt[0]; rt[1] = !!rt[1];
        if (!rt[0]) {
            rt[2] = rt[5] = 2; // ONE
            rt[3] = rt[6] = 1; // ZERO
            rt[4] = rt[7] = 1; // ADD
        }
        if (!rt[1]) rt[8] = 4; // NOOP
    }
    return true;
}
static bool uav_forced_samples11(const Dv *d) {
    // The optional FL11_0 path needs 1/4/8. FL11_1 additionally needs 16.
    u32 required = 1u | 4u | 8u | (d->level >= 0xb100 ? 16u : 0u);
    return d->level >= 0xb000 && (d->caps.sample_mask & required) == required &&
           !(d->caps.missing & CAP_FRAGMENT_STORE11);
}
static u32 make_state(Dv *d, int kind, const u32 *desc, int words, void **out) {
    if (out) *out = NULL;
    State t = { .words = words }; memcpy(t.desc, desc, (size_t)words * 4);
    if (kind == K_BLEND && !canonical_blend11(t.desc)) return E_INVALIDARG;
    if (kind == K_RASTER) {
        t.desc[2] = !!t.desc[2];
        for (int i = 6; i <= 9; ++i) t.desc[i] = !!t.desc[i];
    }
    if (kind == K_DEPTH) { // phần tắt đưa về mặc định: trạng thái như nhau thì cùng đối tượng
        u32 *q = t.desc; q[0] = !!q[0]; q[3] = !!q[3];
        if (!q[0]) { q[1] = 1; q[2] = 2; }
        if (!q[3]) { q[4] = 0xffff; for (int i = 0; i < 2; i++) { q[5 + 4 * i] = q[6 + 4 * i] = q[7 + 4 * i] = 1; q[8 + 4 * i] = 8; } }
    }
    if (kind == K_SAMP) {
        u32 *q = t.desc, f = q[0] & ~0x180u; float bias; memcpy(&bias, q + 4, 4);
        if (q[0] & ~0x1d5u || (f & 0x40 && f != 0x55 && f != 0x54) || q[1] - 1 > 4 || q[2] - 1 > 4 || q[3] - 1 > 4 || q[5] > 16 || !(bias >= -16 && bias <= 15.99f) || ((q[0] >> 7 & 3) == 1 && q[6] - 1 > 7)) return E_INVALIDARG;
        if (!(f & 0x40)) q[5] = 0;
        if ((q[0] >> 7 & 3) != 1) q[6] = 1;
        if (q[1] != 4 && q[2] != 4 && q[3] != 4) memset(q + 7, 0, 16);
    }
    desc = t.desc;
    if (kind == K_RASTER ? !raster_fill(desc, &t.r) : kind == K_DEPTH ? !depth_fill(desc, &t.d) : kind == K_BLEND ? !blend_fill(desc, &t.b) : false) return E_INVALIDARG;
    if (kind == K_BLEND && t.b.logic && (d->caps.missing & CAP_LOGIC11)) return E_INVALIDARG;
    if (kind == K_RASTER) {
        u32 samples = desc[10];
        if (samples && samples != 1 && samples != 4 && samples != 8 && samples != 16) return E_INVALIDARG;
        if (samples && !(d->caps.sample_mask & samples)) return E_INVALIDARG;
        if (samples > 1 && !uav_forced_samples11(d)) return E_INVALIDARG;
        if (samples == 1 && desc[8] && d->level < 0xb100) return E_INVALIDARG;
        if (samples == 16 && d->level < 0xb100) {
            // Opt-in isolated QA path only. Keep public FL and capability probes intact.
            const char *diag = getenv("VIGIL_R31_RASTER16");
            if (!diag || strcmp(diag,"1") || !getenv("VIGIL_HISTORY") ||
                d->level != 0xb000 || (d->caps.missing & (CAP_FRAGMENT_STORE11 | CAP_SAMPLES11)))
                return E_INVALIDARG;
            fprintf(stderr,"[R31_RASTER16] diagnostic UAV raster test, FL=%x\n",d->level);
        }
        t.r.forced_samples = (u8)samples;
    }
    if (!out) return D3D_FALSE;
    u32 h = 2166136261u + (u32)kind; for (int k = 0; k < words; k++) h = (h ^ desc[k]) * 16777619u;
    Ob **head = &d->states[(h ^ h >> 13) & 255];
    pthread_mutex_lock(&d->mu);
    for (Ob *o = *head; o; o = o->next) { State *s = (State *)o; if (o->kind == kind && s->words == words && !memcmp(s->desc, desc, (size_t)words * 4)) { ob_add(o); pthread_mutex_unlock(&d->mu); return (u32)give(out, o); } }
    State *n = ob_new(d, sizeof *n, kind, 0);
    if (n) {
        Ob o = n->o; *n = t; n->o = o; n->o.sub = (u8)((h ^ h >> 13) & 255);
        n->o.next = *head; *head = &n->o; // vào danh sách ngay để lần hủy nào cũng gỡ được
        if (kind == K_SAMP && !(n->s = samp_make(d->d, desc))) { pthread_mutex_unlock(&d->mu); ob_rel(n); return E_FAIL; }
    }
    pthread_mutex_unlock(&d->mu);
    return n ? (u32)give(out, n) : E_OUTOFMEMORY;
}
F(d_CreateBlend1) { u32 *p = P(u32, 1), d[82]; if (!p) return E_INVALIDARG; memcpy(d, p, sizeof d); d[0] = !!d[0]; d[1] = !!d[1]; for (int k = 0; k < 8; k++) d[11 + 10 * k] &= 255; return make_state(dv_of(c), K_BLEND, d, 82, P(void *, 2)); }
F(d_CreateBlend) { // D3D11_BLEND_DESC, cũng là D3D10_BLEND_DESC1
    u32 *p = P(u32, 1), d[82]; if (!p) return E_INVALIDARG;
    d[0] = !!p[0]; d[1] = !!p[1];
    for (int k = 0; k < 8; k++) { u32 *t = d + 2 + 10 * k; const u32 *s = p + 2 + 8 * k; t[0] = !!s[0]; t[1] = 0; memcpy(t + 2, s + 1, 24); t[8] = 4; t[9] = s[7] & 255; }
    return make_state(dv_of(c), K_BLEND, d, 82, P(void *, 2));
}
F(d10_CreateBlend) { // { a2c, on[8], src, dst, op, srca, dsta, opa, mask[8] }
    u32 *p = P(u32, 1), d[82]; if (!p) return E_INVALIDARG;
    const u8 *mask = (u8 *)(p + 15); d[0] = !!p[0]; d[1] = 1;
    for (int k = 0; k < 8; k++) { u32 *t = d + 2 + 10 * k; t[0] = !!p[1 + k]; t[1] = 0; memcpy(t + 2, p + 9, 24); t[8] = 4; t[9] = mask[k]; }
    return make_state(dv_of(c), K_BLEND, d, 82, P(void *, 2));
}
F(d_CreateDepth) { u32 *p = P(u32, 1), d[13]; if (!p) return E_INVALIDARG; memcpy(d, p, sizeof d); d[4] &= 0xffff; return make_state(dv_of(c), K_DEPTH, d, 13, P(void *, 2)); }
static u64 raster_new(Cpu *c, int n) { u32 *p = P(u32, 1), d[12] = { 0 }; if (!p) return E_INVALIDARG; memcpy(d, p, (size_t)n * 4); return make_state(dv_of(c), K_RASTER, d, 12, P(void *, 2)); }
F(d_CreateRaster) { return raster_new(c, 10); }
F(d_CreateRaster1) { return raster_new(c, 11); }
F(d_CreateRaster2) { return raster_new(c, 12); }
F(d_CreateSampler) { return P(u32, 1) ? make_state(dv_of(c), K_SAMP, P(u32, 1), 13, P(void *, 2)) : E_INVALIDARG; }
static u64 state_desc(Cpu *c, size_t n) { memcpy(P(void, 1), P(State, 0)->desc, n * 4); return 0; }
F(st_blend1) { return state_desc(c, 82); }
F(st_blend) { u32 *s = P(State, 0)->desc, *p = P(u32, 1); p[0] = s[0]; p[1] = s[1]; for (int k = 0; k < 8; k++) { p[2 + 8 * k] = s[2 + 10 * k]; memcpy(p + 3 + 8 * k, s + 4 + 10 * k, 24); p[9 + 8 * k] = s[11 + 10 * k]; } return 0; }
F(st10_blend) { u32 *s = P(State, 0)->desc, *p = P(u32, 1); u8 m[8]; p[0] = s[0]; for (int k = 0; k < 8; k++) { u32 *r = s + 2 + 10 * (s[1] ? k : 0); p[1 + k] = r[0]; m[k] = (u8)r[9]; } memcpy(p + 9, s + 4, 24); memcpy(p + 15, m, 8); return 0; }
F(st_depth) { return state_desc(c, 13); } F(st_raster) { return state_desc(c, 10); } F(st_raster1) { return state_desc(c, 11); } F(st_raster2) { return state_desc(c, 12); } F(st_samp) { return state_desc(c, 13); }

// ======== truy vấn ========
enum { QT_EVENT, QT_OCCLUSION, QT_TIMESTAMP, QT_DISJOINT, QT_PIPELINE, QT_PREDICATE, QT_SO, QT_SO_OVER };
static void part_to(Cx *x, Qry *q, bool v);

static u32 make_query(Dv *d, u32 type, u32 misc, u32 cx, bool pred, void **out) {
    static const u8 kind[8] = { Q_EVENT, Q_OCCLUSION, Q_TIMESTAMP, Q_EVENT, Q_PIPELINE, Q_OCCLUSION_BOOL, Q_SO, Q_SO };
    if (out) *out = NULL;
    if (type > 15 || misc > 1 || (misc && type != QT_PREDICATE && type != QT_SO_OVER && type < 8) || (pred && type != QT_PREDICATE && type != QT_SO_OVER && type < 8)) return E_INVALIDARG;
    u32 t = type;
    if (type >= 8) t = 6 + (type & 1);              // truy vấn riêng từng stream
    // Bộ đếm không có trên GPU: vẫn giữ Begin/End, không phát lệnh Vulkan.
    bool zero = t == QT_PIPELINE && !d->d->f.pipelineStatisticsQuery;
    if (!out) return D3D_FALSE;
    Qry *q = ob_new(d, sizeof *q, pred || type == QT_PREDICATE || t == QT_SO_OVER ? K_PRED : K_QUERY, 0); if (!q) return E_OUTOFMEMORY;
    q->type = type; q->misc = misc; q->ctx = cx;
    if (!zero && t != QT_DISJOINT && !(q->q = gquery_new(d->d, kind[t] | (type >= 10 ? (int)(type - 8) / 2 << 8 : 0)))) { ob_rel(q); return E_OUTOFMEMORY; }
    return (u32)give(out, q);
}
F(d_CreateQuery) { u32 *p = P(u32, 1); return p ? make_query(dv_of(c), p[0], p[1], 0, false, P(void *, 2)) : E_INVALIDARG; }
F(d_CreateQuery1) { u32 *p = P(u32, 1); return p ? make_query(dv_of(c), p[0], p[1], p[2], false, P(void *, 2)) : E_INVALIDARG; }
F(d_CreatePredicate) { u32 *p = P(u32, 1); return p ? make_query(dv_of(c), p[0], p[1], 0, true, P(void *, 2)) : E_INVALIDARG; }
F(d_CreateCounter) { if (P(void *, 2)) *P(void *, 2) = NULL; return E_INVALIDARG; } // không có bộ đếm phần cứng, đúng như CheckCounterInfo báo
F(d_CheckCounterInfo) { u32 *p = P(u32, 1); if (p) { p[0] = p[1] = 0; *(u8 *)(p + 2) = 0; } return 0; }
F(d_CheckCounter) { return E_INVALIDARG; }
static u32 query_size(const Qry *q) { u32 t = q->type >= 8 ? 6 + (q->type & 1) : q->type; static const u8 n[8] = { 4, 8, 8, 16, 88, 4, 16, 4 }; return t == QT_PIPELINE && q->o.dev->d10 ? 64 : n[t]; }
F(q_GetDataSize) { return query_size(P(Qry, 0)); }
F(q_GetDesc) { Qry *q = P(Qry, 0); u32 *p = P(u32, 1); p[0] = q->type; p[1] = q->misc; return 0; }
F(q_GetDesc1) { Qry *q = P(Qry, 0); u32 *p = P(u32, 1); p[0] = q->type; p[1] = q->misc; p[2] = q->ctx; return 0; }
static u32 query_data(Cx *x, Qry *q, void *out, u32 size, u32 flags) {
    if (!q || (out && size != query_size(q)) || (!out && size)) return E_INVALIDARG;
    u64 v[16] = { 0 }; u32 t = q->type >= 8 ? 6 + (q->type & 1) : q->type;
    if (x->deferred || !q->ended) return DXGI_ERROR_INVALID_CALL;
    if (t == QT_DISJOINT) { v[0] = 1000000000; v[1] = 0; } // máy vẽ đã đổi mốc giờ ra nano giây
    else if (q->q && !gfx_query_get(x->g, q->q, !(flags & 1), v)) return D3D_FALSE;
    if (!out) return D3D_OK;
    if (t == QT_EVENT) *(u32 *)out = 1;
    else if (t == QT_PREDICATE) *(u32 *)out = v[0] != 0;
    else if (t == QT_SO_OVER) *(u32 *)out = v[0] < v[1];
    else memcpy(out, v, size);
    return D3D_OK;
}
static void query_edge(Cx *x, Qry *q, bool end) {
    if (!q) return;
    u32 t = q->type >= 8 ? 6 : q->type; if (x->deferred) part_to(x, NULL, false); // truy vấn không chịu SetPredication
    if (end) { x->asked = true; q->ended = true; if (q->q) gfx_query_end(x->g, q->q); }
    else if (t != QT_EVENT && t != QT_TIMESTAMP) { q->ended = false; if (q->q) gfx_query_begin(x->g, q->q); }
}
F(c_Begin) { query_edge(cx_of(c), P(Qry, 1), false); return 0; }
F(c_End) { query_edge(cx_of(c), P(Qry, 1), true); return 0; }
F(c_GetData) { return query_data(cx_of(c), P(Qry, 1), P(void, 2), U32(3), U32(4)); }
F(q10_Begin) { Qry *q = P(Qry, 0); query_edge(q->o.dev->imm, q, false); return 0; }
F(q10_End) { Qry *q = P(Qry, 0); query_edge(q->o.dev->imm, q, true); return 0; }
F(q10_GetData) { Qry *q = P(Qry, 0); return query_data(q->o.dev->imm, q, P(void, 1), U32(2), U32(3)); }

// ======== hàng rào (ID3D11Fence) ========
static void fence_reach(Fen *f, u64 v) { // giữ f->mu
    f->value = v; pthread_cond_broadcast(&f->cv);
    for (Wait **p = &f->wait; *p; ) { Wait *w = *p; if (w->value <= v) { *p = w->next; signal_handle(w->event); free(w); } else p = &w->next; }
}
static void fence_poll(Fen *f) { // giữ f->mu: GPU đã chạy tới đâu
    u64 done = 0; int k = 0; if (!f->nsig || f->vk->vkGetSemaphoreCounterValue(f->vk->h, f->sem, &done) != VK_SUCCESS) return;
    while (k < f->nsig && f->sig[k].serial <= done) fence_reach(f, f->sig[k++].value);
    if (k) memmove(f->sig, f->sig + k, (size_t)(f->nsig -= k) * sizeof *f->sig);
}
static void fence_sleep(Fen *f, u64 serial, u64 ns) { VkSemaphoreWaitInfo w = { .sType = VK_STRUCTURE_TYPE_SEMAPHORE_WAIT_INFO, .semaphoreCount = 1, .pSemaphores = &f->sem, .pValues = &serial }; f->vk->vkWaitSemaphores(f->vk->h, &w, ns); }
static void *fence_thread(void *p) {
    extern void role_worker(void) __attribute__((weak)); if (role_worker) role_worker(); // chỉ sống khi có sự kiện đang chờ một Signal đã nộp
    Fen *f = p; pthread_mutex_lock(&f->mu); fence_poll(f);
    while (f->nsig && f->wait) { u64 at = f->sig[0].serial; pthread_mutex_unlock(&f->mu); fence_sleep(f, at, 1000000000); pthread_mutex_lock(&f->mu); fence_poll(f); }
    f->watched = false; pthread_mutex_unlock(&f->mu); ob_drop(f); return NULL;
}
static void fence_watch(Fen *f) { // giữ f->mu
    if (f->watched || !f->nsig || !f->wait) return;
    pthread_t t; pthread_attr_t a; pthread_attr_init(&a); pthread_attr_setstacksize(&a, 256 << 10); pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED); f->watched = true; ob_hold(f);
    if (role_create(&t, &a, fence_thread, f)) { f->watched = false; atomic_fetch_sub(&f->o.ref, HOLD); while (f->nsig) { fence_sleep(f, f->sig[f->nsig - 1].serial, ~0ull); fence_poll(f); } } // không mở được luồng: chờ tại chỗ
    pthread_attr_destroy(&a);
}
static Fen *fence_new(Dv *d, u64 v, u32 flags) {
    Fen *f = ob_new(d, sizeof *f, K_FENCE, 0); if (!f) return NULL;
    pthread_mutex_init(&f->mu, NULL); pthread_cond_init(&f->cv, NULL); f->value = v; f->flags = flags; f->vk = d->d;
    VkSemaphoreTypeCreateInfo t = { .sType = VK_STRUCTURE_TYPE_SEMAPHORE_TYPE_CREATE_INFO, .semaphoreType = VK_SEMAPHORE_TYPE_TIMELINE }; VkSemaphoreCreateInfo i = { .sType = VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO, .pNext = &t };
    if (d->d->vkCreateSemaphore(d->d->h, &i, NULL, &f->sem) != VK_SUCCESS) { f->sem = VK_NULL_HANDLE; ob_rel(f); return NULL; }
    return f;
}
static void fence_signal(Cx *x, Fen *f, u64 v) { // đặt mốc sau mọi lệnh đã ghi, không chờ GPU
    Dev *d = x->o.dev->d; gfx_flush(x->g); x->asked = false; pthread_mutex_lock(&f->mu);
    if (f->nsig == f->csig) { int cap = f->csig ? f->csig * 2 : 8; Sig *t = realloc(f->sig, (size_t)cap * sizeof *t); if (t) { f->sig = t; f->csig = cap; } }
    VkSemaphoreSubmitInfo g = { .sType = VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO, .semaphore = f->sem, .value = f->serial + 1, .stageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT }; VkSubmitInfo2 i = { .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO_2, .signalSemaphoreInfoCount = 1, .pSignalSemaphoreInfos = &g };
    bool ok = f->nsig < f->csig; if (ok) { pthread_mutex_lock(&d->queue_mu); ok = d->vkQueueSubmit2(d->queue, 1, &i, VK_NULL_HANDLE) == VK_SUCCESS; pthread_mutex_unlock(&d->queue_mu); }
    if (ok) { f->sig[f->nsig++] = (Sig){ ++f->serial, v }; pthread_cond_broadcast(&f->cv); fence_poll(f); fence_watch(f); pthread_mutex_unlock(&f->mu); return; }
    pthread_mutex_unlock(&f->mu); gfx_finish(x->g); pthread_mutex_lock(&f->mu); fence_reach(f, v); pthread_mutex_unlock(&f->mu); // hết bộ nhớ hay mất GPU: chờ thật
}
static u32 fence_event(Fen *f, u64 v, u64 e) { // giữ f->mu
    Wait *w = malloc(sizeof *w); if (!w) return E_OUTOFMEMORY;
    *w = (Wait){ f->wait, v, e }; f->wait = w; fence_watch(f); return D3D_OK;
}
F(d_CreateFence) {
    void **out = P(void *, 4); if (!out) return E_POINTER; *out = NULL; if (!P(Guid, 3)) return E_INVALIDARG;
    Fen *f = fence_new(dv_of(c), arg(c, 1), U32(2)); if (!f) return E_OUTOFMEMORY;
    u32 r = ob_qi(&f->o, P(Guid, 3), out); ob_rel(f); return r;
}
F(f_GetCompleted) { Fen *f = P(Fen, 0); pthread_mutex_lock(&f->mu); fence_poll(f); u64 v = f->value; pthread_mutex_unlock(&f->mu); return v; }
F(f_SetEvent) {
    Fen *f = P(Fen, 0); u64 v = arg(c, 1), e = arg(c, 2); u32 r = D3D_OK;
    pthread_mutex_lock(&f->mu); fence_poll(f);
    if (f->value >= v) { if (e) signal_handle(e); }
    else if (e) r = fence_event(f, v, e);
    else while (f->value < v) { // không có event: Windows chờ ngay tại đây
        if (!f->nsig) { pthread_cond_wait(&f->cv, &f->mu); continue; }
        u64 at = f->sig[0].serial; pthread_mutex_unlock(&f->mu); fence_sleep(f, at, ~0ull); pthread_mutex_lock(&f->mu); fence_poll(f);
    }
    pthread_mutex_unlock(&f->mu);
    return r;
}
F(c_Signal) { Cx *x = cx_of(c); Fen *f = P(Fen, 1); if (!f || f->o.kind != K_FENCE || x->deferred) return E_INVALIDARG; fence_signal(x, f, arg(c, 2)); return D3D_OK; }
F(c_Wait) { // mọi thiết bị chung một hàng đợi GPU, nên Signal đã nộp thì chắc chắn chạy trước phần sau: chỉ phải đứng chờ khi chưa ai Signal tới v
    Fen *f = P(Fen, 1); u64 v = arg(c, 2); if (!f || f->o.kind != K_FENCE || cx_of(c)->deferred) return E_INVALIDARG;
    pthread_mutex_lock(&f->mu);
    for (;;) { bool hit = f->value >= v; for (int k = 0; k < f->nsig && !hit; k++) hit = f->sig[k].value >= v; if (hit) break; pthread_cond_wait(&f->cv, &f->mu); }
    pthread_mutex_unlock(&f->mu); return D3D_OK;
}

// ======== tài nguyên dùng chung giữa các thiết bị trong tiến trình ========
// Legacy handles are opaque values. NT handles can be closed, duplicated
// and recycled, so match the underlying object instead of its slot number.
typedef struct { u64 h; Ob *o; Obj *token; char name[96]; } Share;
static void gpu_trace(const char *op, u32 hr, u64 value, u32 detail) {
    static _Atomic u32 rows;
    if (!trace_api || atomic_fetch_add_explicit(&rows, 1, memory_order_relaxed) >= 128) return;
    log_api("GPU11 pid=%d op=%s hr=%08x value=%llx detail=%08x", (int)getpid(), op, hr, (unsigned long long)value, detail);
}
static Share *shares; static int nshare, cshare; static pthread_mutex_t share_mu = PTHREAD_MUTEX_INITIALIZER;
static bool share_put(u64 h, Ob *o, const u16 *name, Obj *token) {
    char b[96] = ""; if (name) w2a(name, -1, b, sizeof b);
    pthread_mutex_lock(&share_mu); bool ok = true; for (int k = 0; *b && k < nshare; k++) ok &= strcasecmp(shares[k].name, b) != 0;
    if (ok && nshare == cshare) { int cap = cshare ? cshare * 2 : 16; Share *t = realloc(shares, (size_t)cap * sizeof *t); if (t) { shares = t; cshare = cap; } else ok = false; }
    if (ok) {
        shares[nshare].h = h;
        shares[nshare].o = o;
        shares[nshare].token = token;
        memcpy(shares[nshare++].name, b, sizeof b);
    }
    pthread_mutex_unlock(&share_mu); return ok;
}
static void share_gone(const Ob *o) {
    pthread_mutex_lock(&share_mu);
    for (int k = 0; k < nshare;) {
        if (shares[k].o != o) { k++; continue; }
        Obj *token = shares[k].token;
        shares[k] = shares[--nshare];
        obj_put(token);
    }
    pthread_mutex_unlock(&share_mu);
}
static Ob *share_find(u64 h, const char *name) {
    bool legacy = !name && (h & 0x3f) == 2 && h >= 0x40000002u;
    Obj *token = name || legacy ? NULL : handle_get(h, OBJ_ANY);
    if (!name && !legacy && !token) return NULL;
    if (token && token->type == OBJ_MAPPING && ((Mapping *)token)->gpu_shared &&
        (mapping_rights(h, token) & 6u) != 6u) { obj_put(token); return NULL; }
    Ob *o = NULL;
    pthread_mutex_lock(&share_mu);
    for (int k = 0; k < nshare && !o; k++) {
        Share *slot = &shares[k];
        if (name ? !*slot->name || strcasecmp(slot->name, name) :
            legacy ? slot->token || slot->h != h : slot->token != token) continue;
        o = slot->o;
        u64 was = atomic_load(&o->ref);
        do if (!was) { o = NULL; break; }
        while (!atomic_compare_exchange_weak(&o->ref, &was, was + HOLD));
    }
    pthread_mutex_unlock(&share_mu);
    obj_put(token);
    return o;
}
static u32 share_new(Ob *o, const u16 *name, u64 *out) { // handle kiểu NT: chương trình tự CloseHandle
    u64 h = kcall("CreateEventW", 4, (u64)0, (u64)1, (u64)0, (u64)0); if (!h) return E_OUTOFMEMORY;
    Obj *token = handle_get(h, OBJ_ANY);
    if (!token || !share_put(h, o, name, token)) { obj_put(token); handle_close(h); return name ? DXGI_ERROR_NAME_ALREADY_EXISTS : E_OUTOFMEMORY; }
    *out = h; return D3D_OK;
}
static u32 share_open(Dv *d, Ob *o, const Guid *id, void **out) { // o đã được giữ một lượt gắn, trả lại ở đây
    if (!o) return E_INVALIDARG;
    u32 e; if (o->kind == K_FENCE) { e = ob_qi(o, id, out); ob_drop(o); return e; }
    Res *s = (Res *)o, *r = ob_new(d, sizeof *r, o->kind, 0); if (!r) { ob_drop(o); return E_OUTOFMEMORY; }
    Ob keep = r->o; *r = *s; r->o = keep; r->surf.own = r->dxres.own = r->km.own = &r->o; r->from = s->from ? s->from : s; ob_hold(r->from); r->share = 0; atomic_init(&r->nsrv, 0); atomic_init(&r->nout, 0); atomic_init(&r->nview, 0);
    if (r->key) atomic_fetch_add(&r->key->ref, 1);
    ob_drop(o); e = ob_qi(&r->o, id, out); ob_rel(r); return e;
}
static Keyed *keyed_new(void) { Keyed *k = calloc(1, sizeof *k); if (k) { atomic_init(&k->ref, 1); pthread_mutex_init(&k->mu, NULL); pthread_cond_init(&k->cv, NULL); } return k; }
#include "d3d11_ipc.inc"
F(km_Acquire) {
    Ob *o = P(Sub, 0)->own; Keyed *k = ((Res *)o)->key; u64 key = arg(c, 1); u32 ms = U32(2), r = D3D_OK; struct timespec t; clock_gettime(CLOCK_REALTIME, &t); t.tv_sec += ms / 1000; t.tv_nsec += (long)(ms % 1000) * 1000000; if (t.tv_nsec >= 1000000000) { t.tv_nsec -= 1000000000; t.tv_sec++; }
    pthread_mutex_lock(&k->mu); if (k->who == o->dev) r = DXGI_ERROR_INVALID_CALL;
    while (!r && !k->ipc && (k->who || k->key != key)) if (ms == ~0u) pthread_cond_wait(&k->cv, &k->mu); else if (pthread_cond_timedwait(&k->cv, &k->mu, &t)) r = 0x102; // WAIT_TIMEOUT
    if (!r && k->ipc) r = shared11_acquire((Res *)o, key, ms, t);
    else if (!r) k->who = o->dev;
    pthread_mutex_unlock(&k->mu); return r;
}
F(km_Release) {
    Ob *o = P(Sub, 0)->own; Keyed *k = ((Res *)o)->key; if (o->dev->imm) { draw_wait(o->dev->imm); gfx_flush(o->dev->imm->g); } // lệnh của thiết bị này phải vào hàng đợi trước lệnh của thiết bị kế tiếp
    pthread_mutex_lock(&k->mu); u32 r = k->who == o->dev ? D3D_OK : DXGI_ERROR_INVALID_CALL; if (!r && k->ipc) {
        Shared11 *s = k->ipc;
        if (!shared11_pixels((Res *)o, s, false)) r = E_OUTOFMEMORY;
        else {
            k->who = NULL;
            atomic_store(&s->key, arg(c, 1));
            k->serial = atomic_fetch_add(&s->serial, 1) + 1;
            atomic_store(&s->owner, 0); shared11_wake(s);
        }
    } else if (!r) { k->who = NULL; k->key = arg(c, 1); pthread_cond_broadcast(&k->cv); } pthread_mutex_unlock(&k->mu); return r;
}
F(f_CreateShared) { u64 *o = P(u64, 4); if (!o) return E_INVALIDARG; *o = 0; return P(Fen, 0)->flags & 2 ? share_new(P(Ob, 0), P(u16, 3), o) : E_INVALIDARG; } // D3D11_FENCE_FLAG_SHARED

// ======== ngữ cảnh: gắn trạng thái ========
static void cx_dirty_all(Cx *x) {
    x->dirty = D_ALL; x->dvb = ~0u; x->dsh = 0x3f;
    for (int s = 0; s < 6; s++) { x->dcb[s] = (1u << CBS) - 1; x->dsamp[s] = 0xffff; for (int w = 0; w < 2; w++) { int n = x->hi_srv[s] - 64 * w; x->dsrv[s][w] = n >= 64 ? ~0ull : n > 0 ? (1ull << n) - 1 : 0; } }
    for (int k = 0; k < 2; k++) x->duav[k] = x->hi_uav[k] >= 64 ? ~0ull : (1ull << x->hi_uav[k]) - 1;
}
static bool overlap(const View *a, const View *b) {
    if (a->res != b->res) return false;
    if (a->res->b || a->res->o.kind == K_TEX3) return a->res->b || (a->mip < b->mip + b->mips && b->mip < a->mip + a->mips);
    return a->mip < b->mip + b->mips && b->mip < a->mip + a->mips && a->layer < b->layer + b->layers && b->layer < a->layer + a->layers;
}
static void srv_put(Cx *x, int s, u32 k, View *v) {
    View *old = x->s.srv[s][k]; if (old == v) return;
    if (v) atomic_fetch_add_explicit(&v->res->nsrv, 1, memory_order_relaxed);
    if (old) atomic_fetch_sub_explicit(&old->res->nsrv, 1, memory_order_relaxed);
    SLOT(x->s.srv[s][k], v); x->dsrv[s][k >> 6] |= 1ull << (k & 63); if (k >= x->hi_srv[s]) x->hi_srv[s] = (u8)(k + 1);
}
static void out_count(View *old, View *v) {
    if (v) atomic_fetch_add_explicit(&v->res->nout, 1, memory_order_relaxed);
    if (old) atomic_fetch_sub_explicit(&old->res->nout, 1, memory_order_relaxed);
}
static void uav_put(Cx *x, int w, u32 k, View *v) {
    if (x->s.uav[w][k] == v) return;
    out_count(x->s.uav[w][k], v); SLOT(x->s.uav[w][k], v); x->duav[w] |= 1ull << k; if (k >= x->hi_uav[w]) x->hi_uav[w] = (u8)(k + 1);
}
static void rtv_put(Cx *x, u32 k, View *v) { if (x->s.rtv[k] == v) return; out_count(x->s.rtv[k], v); SLOT(x->s.rtv[k], v); x->dirty |= D_RT; }
static void dsv_put(Cx *x, View *v) { if (x->s.dsv == v) return; out_count(x->s.dsv, v); SLOT(x->s.dsv, v); x->dirty |= D_RT; }
// Windows: gắn làm đầu ra thì mọi chỗ đang đọc phần đó bị gỡ; gắn để đọc thứ đang là đầu ra thì ô đó thành NULL
static void unbind_reads(Cx *x, const View *v) {
    if (!v || !atomic_load_explicit(&v->res->nsrv, memory_order_relaxed)) return;
    for (int s = 0; s < 6; s++) for (u32 k = 0; k < x->hi_srv[s]; k++) { View *r = x->s.srv[s][k]; if (r && r->res == v->res && overlap(r, v) && !(v->o.kind == K_DSV && (stencil_view(r->desc[0]) ? v->rs : v->rd))) srv_put(x, s, k, NULL); }
}
static void unbind_outputs(Cx *x, const View *v, int skip) { // skip: 1 giữ RTV, 2 giữ UAV vẽ, 4 giữ UAV compute
    if (!v || !atomic_load_explicit(&v->res->nout, memory_order_relaxed)) return;
    if (!(skip & 1)) { for (u32 k = 0; k < 8; k++) if (x->s.rtv[k] && overlap(x->s.rtv[k], v)) rtv_put(x, k, NULL); if (x->s.dsv && overlap(x->s.dsv, v)) dsv_put(x, NULL); }
    for (int w = 0; w < 2; w++) if (!(skip & (w ? 4 : 2))) for (u32 k = 0; k < x->hi_uav[w]; k++) if (x->s.uav[w][k] && overlap(x->s.uav[w][k], v)) uav_put(x, w, k, NULL);
}
static bool is_output(Cx *x, const View *v) {
    if (!atomic_load_explicit(&v->res->nout, memory_order_relaxed)) return false;
    for (u32 k = 0; k < 8; k++) if (x->s.rtv[k] && overlap(x->s.rtv[k], v)) return true;
    const View *d = x->s.dsv; if (d && overlap(d, v) && !(stencil_view(v->desc[0]) ? d->rs : d->rd)) return true;
    for (int w = 0; w < 2; w++) for (u32 k = 0; k < x->hi_uav[w]; k++) if (x->s.uav[w][k] && overlap(x->s.uav[w][k], v)) return true;
    return false;
}

static void set_cb(Cpu *c, int s, bool one) {
    Cx *x = cx_of(c); u32 at = U32(1), n = U32(2); Res *const *b = P(Res *, 3); const u32 *f = one ? P(u32, 4) : NULL, *m = one ? P(u32, 5) : NULL;
    if (at >= CBS || n > CBS - at || !!f != !!m) return;
    if (f) {
        if (!x->o.dev->caps.cb_offset) return;
        for (u32 k = 0; k < n; k++) if (((f[k] | m[k]) & 15u) || m[k] > 4096) return;
    }
    for (u32 k = 0; k < n; k++) {
        Cb *t = &x->s.cb[s][at + k]; Res *r = b ? b[k] : NULL; if (r && r->o.kind != K_BUF) r = NULL;
        /* Windows exposes the logical window. Clip to physical bytes only at bind time. */
        u32 first = r && f ? f[k] : 0, num = r && m ? m[k] : 4096u;
        if (t->b == r && t->first == first && t->num == num) continue;
        SLOT(t->b, r); t->first = first; t->num = num; x->dcb[s] |= 1u << (at + k);
    }
}
static void get_cb(Cpu *c, int s, bool one) {
    Cx *x = cx_of(c); u32 at = U32(1), n = U32(2); Res **b = P(Res *, 3); u32 *f = one ? P(u32, 4) : NULL, *m = one ? P(u32, 5) : NULL;
    for (u32 k = 0; k < n && at + k < CBS; k++) { Cb *t = &x->s.cb[s][at + k]; if (b) { ob_add(t->b); b[k] = t->b; } if (f) f[k] = t->first; if (m) m[k] = t->b ? t->num : 4096u; }
}
static void set_srv(Cpu *c, int s) {
    Cx *x = cx_of(c); u32 at = U32(1), n = U32(2); View *const *v = P(View *, 3);
    if (at >= SRVS || n > SRVS - at) return;
    for (u32 k = 0; k < n; k++) { View *w = v ? v[k] : NULL; if (w == x->s.srv[s][at + k]) continue; if (w && (w->o.kind != K_SRV || is_output(x, w))) w = NULL; srv_put(x, s, at + k, w); }
}
static void get_srv(Cpu *c, int s) { Cx *x = cx_of(c); u32 at = U32(1), n = U32(2); View **v = P(View *, 3); for (u32 k = 0; v && k < n && at + k < SRVS; k++) { ob_add(x->s.srv[s][at + k]); v[k] = x->s.srv[s][at + k]; } }
static void set_samp(Cpu *c, int s) { Cx *x = cx_of(c); u32 at = U32(1), n = U32(2); State *const *v = P(State *, 3); if (at >= SAMPS || n > SAMPS - at) return; for (u32 k = 0; k < n; k++) { State *w = v ? v[k] : NULL; if (w == x->s.samp[s][at + k]) continue; SLOT(x->s.samp[s][at + k], w); x->dsamp[s] |= 1u << (at + k); } }
static void get_samp(Cpu *c, int s) { Cx *x = cx_of(c); u32 at = U32(1), n = U32(2); State **v = P(State *, 3); for (u32 k = 0; v && k < n && at + k < SAMPS; k++) { ob_add(x->s.samp[s][at + k]); v[k] = x->s.samp[s][at + k]; } }
static void set_sh(Cpu *c, int s) { Cx *x = cx_of(c); Sha *h = P(Sha, 1); if (h && (h->o.kind!=K_SHADER || h->o.sub!=s)) return;
    if (h && h->link) {
        h=class_shader(h,P(Instance *,2),U32(3));
        if (!h) log_api("D3D11: không gắn được class instance");
    }
    if (h==x->s.sh[s]) return;
    SLOT(x->s.sh[s],h); if (h && h->original) ob_rel(h); x->dsh |= 1u << s; if (h && h->uav && s != SH_CS) x->duav[0] = x->hi_uav[0] >= 64 ? ~0ull : (1ull << x->hi_uav[0]) - 1; }
static void get_sh(Cpu *c,int s,bool ci) {
    Sha *v=cx_of(c)->s.sh[s], *h=v && v->original?v->original:v;
    if (P(void *,1)) { ob_add(h); *P(void *,1)=h; }
    if (ci && P(u32,3)) {
        u32 count=v?v->nc:0;
        if (P(void *,2)) for (u32 i=0;i<count && i<*P(u32,3);i++) { ob_add(v->ci[i]); P(void *,2)[i]=v->ci[i]; }
        *P(u32,3)=count;
    }
}
#define STAGE(p, s) F(c_##p##SetCB) { set_cb(c, s, false); return 0; } F(c_##p##GetCB) { get_cb(c, s, false); return 0; } F(c_##p##SetCB1) { set_cb(c, s, true); return 0; } F(c_##p##GetCB1) { get_cb(c, s, true); return 0; } \
    F(c_##p##SetSRV) { set_srv(c, s); return 0; } F(c_##p##GetSRV) { get_srv(c, s); return 0; } F(c_##p##SetSamp) { set_samp(c, s); return 0; } F(c_##p##GetSamp) { get_samp(c, s); return 0; } \
    F(c_##p##Set) { set_sh(c, s); return 0; } F(c_##p##Get) { get_sh(c, s, true); return 0; }
STAGE(VS, SH_VS) STAGE(HS, SH_HS) STAGE(DS, SH_DS) STAGE(GS, SH_GS) STAGE(PS, SH_PS) STAGE(CS, SH_CS)
F(c10_VSGet) { get_sh(c, SH_VS, false); return 0; } F(c10_GSGet) { get_sh(c, SH_GS, false); return 0; } F(c10_PSGet) { get_sh(c, SH_PS, false); return 0; }

F(c_IASetInputLayout) { Cx *x = cx_of(c); Lay *l = P(Lay, 1); if (l != x->s.il) { SLOT(x->s.il, l); x->dirty |= D_IL; } return 0; }
F(c_IAGetInputLayout) { Cx *x = cx_of(c); ob_add(x->s.il); *P(void *, 1) = x->s.il; return 0; }
F(c_IASetVB) {
    Cx *x = cx_of(c); u32 at = U32(1), n = U32(2); Res *const *b = P(Res *, 3); const u32 *st = P(u32, 4), *of = P(u32, 5);
    if (at >= VBS || n > VBS - at) return 0;
    for (u32 k = 0; k < n; k++) {
        Res *r = b ? b[k] : NULL; u32 s = st ? st[k] : 0, o = of ? of[k] : 0; __typeof__(x->s.vb[0]) *t = &x->s.vb[at + k];
        if (t->b == r && t->stride == s && t->off == o) continue;
        SLOT(t->b, r); t->stride = s; t->off = o; x->dvb |= 1u << (at + k);
    }
    return 0;
}
F(c_IAGetVB) { Cx *x = cx_of(c); u32 at = U32(1), n = U32(2); Res **b = P(Res *, 3); u32 *st = P(u32, 4), *of = P(u32, 5); for (u32 k = 0; k < n && at + k < VBS; k++) { if (b) { ob_add(x->s.vb[at + k].b); b[k] = x->s.vb[at + k].b; } if (st) st[k] = x->s.vb[at + k].stride; if (of) of[k] = x->s.vb[at + k].off; } return 0; }
F(c_IASetIB) { Cx *x = cx_of(c); Res *r = P(Res, 1); if (r != x->s.ib || x->s.ibfmt != U32(2) || x->s.iboff != U32(3)) { SLOT(x->s.ib, r); x->s.ibfmt = U32(2); x->s.iboff = U32(3); x->dirty |= D_IB; } return 0; }
F(c_IAGetIB) { Cx *x = cx_of(c); if (P(void *, 1)) { ob_add(x->s.ib); *P(void *, 1) = x->s.ib; } if (P(u32, 2)) *P(u32, 2) = x->s.ibfmt; if (P(u32, 3)) *P(u32, 3) = x->s.iboff; return 0; }
F(c_IASetTopo) { Cx *x = cx_of(c); if (x->s.topo != U32(1)) { x->s.topo = U32(1); x->dirty |= D_TOPO; } return 0; }
F(c_IAGetTopo) { *P(u32, 1) = cx_of(c)->s.topo; return 0; }

static void set_targets(Cx *x, u32 n, View *const *v, View *ds) {
    if (n > 8) return;
    for (u32 k = 0; k < 8; k++) { View *w = k < n && v ? v[k] : NULL; if (w && w->o.kind != K_RTV) w = NULL; if (w == x->s.rtv[k]) continue; if (w) { unbind_reads(x, w); unbind_outputs(x, w, 1); } rtv_put(x, k, w); }
    if (ds && ds->o.kind != K_DSV) ds = NULL;
    if (ds != x->s.dsv) { if (ds) { unbind_reads(x, ds); unbind_outputs(x, ds, 1); } dsv_put(x, ds); }
    if (x->s.nrtv != n) { x->s.nrtv = n; x->dirty |= D_RT; }
}
static void set_uavs(Cx *x, int w, u32 at, u32 n, View *const *v, const u32 *init) {
    if (at >= UAVS || n > UAVS - at) return;
    for (u32 k = 0; k < n; k++) {
        View *u = v ? v[k] : NULL; if (u && u->o.kind != K_UAV) u = NULL;
        if (u && init && init[k] != ~0u && u->counter) gfx_set_counter(x->g, u->v, init[k]);
        if (u == x->s.uav[w][at + k]) continue;
        if (u) { unbind_reads(x, u); unbind_outputs(x, u, w ? 0 : 1); }
        uav_put(x, w, at + k, u);
    }
}
static bool outputs_valid11(u32 n, View *const *v, u32 kind, u32 nr, View *const *rt) {
    for (u32 k = 0; v && k < n; k++) {
        if (!v[k]) continue;
        if (v[k]->o.kind != kind) return false;
        if (kind == K_RTV) for (u32 j = 0; j < k; j++) if (v[j]) { // mọi đích phải cùng cỡ, cùng số mẫu
            const View *a = v[k], *b = v[j]; if (a->res->b || b->res->b) break;
            if (mip_of(a->res->w, a->mip) != mip_of(b->res->w, b->mip) || mip_of(a->res->h, a->mip) != mip_of(b->res->h, b->mip) || a->res->samples != b->res->samples) return false;
            break;
        }
        for (u32 j = 0; j < k; j++) if (v[j] && overlap(v[k], v[j])) return false;
        for (u32 j = 0; rt && j < nr; j++) if (rt[j] && overlap(v[k], rt[j])) return false;
    }
    return true;
}
F(c_OMSetRT) { Cx *x = cx_of(c); if (U32(1) > 8 || !outputs_valid11(U32(1), P(View *, 2), K_RTV, 0, NULL)) return 0; set_targets(x, U32(1), P(View *, 2), P(View, 3)); for (u32 k = 0; k < x->hi_uav[0]; k++) uav_put(x, 0, k, NULL); return 0; }
F(c_OMSetRTUAV) {
    Cx *x = cx_of(c); u32 n = U32(1), at = U32(4), m = U32(5);
    bool keep_rt = n == ~0u, keep_uav = m == ~0u;
    if (keep_rt && keep_uav) return 0;
    View **rt = keep_rt ? NULL : P(View *, 2);
    View **u = keep_uav ? NULL : P(View *, 6);
    // Validate all ranges before releasing existing views or resetting counters.
    if (!keep_rt && (n > 8 || !outputs_valid11(n, rt, K_RTV, 0, NULL))) return 0;
    if (!keep_uav && (at > UAVS || m > UAVS - at || (!keep_rt && m && at < n) ||
        !outputs_valid11(m, u, K_UAV, keep_rt ? 0 : n, rt))) return 0;
    if (!keep_rt) set_targets(x, n, rt, P(View, 3));
    else if (m) {
        // With KEEP_RENDER_TARGETS and zero UAVs Windows clears only the UAVs.
        // A nonempty range reserves output slots starting at UAVStartSlot.
        for (u32 k = 0; k < 8; k++) {
            View *v = x->s.rtv[k];
            if (!v) continue;
            if (k >= at) { rtv_put(x, k, NULL); continue; }
            for (u32 j = 0; u && j < m; j++) if (u[j] && overlap(v, u[j])) { rtv_put(x, k, NULL); break; }
        }
        if (x->s.nrtv > at) x->s.nrtv = at;
    }
    if (keep_uav) {
        for (u32 k = 0; k < n; k++) uav_put(x, 0, k, NULL);
    } else {
        for (u32 k = 0; k < x->hi_uav[0]; k++) if (k < at || k >= at + m) uav_put(x, 0, k, NULL);
        set_uavs(x, 0, at, m, u, P(u32, 7));
    }
    return 0;
}
static void get_targets(Cx *x, u32 n, View **v, View **ds) { for (u32 k = 0; v && k < n; k++) { v[k] = k < 8 ? x->s.rtv[k] : NULL; ob_add(v[k]); } if (ds) { ob_add(x->s.dsv); *ds = x->s.dsv; } }
F(c_OMGetRT) { get_targets(cx_of(c), U32(1), P(View *, 2), P(View *, 3)); return 0; }
F(c_OMGetRTUAV) { Cx *x = cx_of(c); get_targets(x, U32(1), P(View *, 2), P(View *, 3)); u32 at = U32(4), n = U32(5); View **v = P(View *, 6); for (u32 k = 0; v && k < n && at + k < UAVS; k++) { ob_add(x->s.uav[0][at + k]); v[k] = x->s.uav[0][at + k]; } return 0; }
F(c_CSSetUAV) {
    if (U32(1) >= UAVS || U32(2) > UAVS - U32(1) ||
        !outputs_valid11(U32(2), P(View *, 3), K_UAV, 0, NULL)) return 0;
    set_uavs(cx_of(c), 1, U32(1), U32(2), P(View *, 3), P(u32, 4)); return 0; }
F(c_CSGetUAV) { Cx *x = cx_of(c); u32 at = U32(1), n = U32(2); View **v = P(View *, 3); for (u32 k = 0; v && k < n && at + k < UAVS; k++) { ob_add(x->s.uav[1][at + k]); v[k] = x->s.uav[1][at + k]; } return 0; }
F(c_OMSetBlend) {
    static const float one[4] = { 1, 1, 1, 1 }; Cx *x = cx_of(c); State *b = P(State, 1); const float *f = P(float, 2) ? P(float, 2) : one; u32 m = U32(3);
    if (b != x->s.bs || m != x->s.mask) { SLOT(x->s.bs, b); x->s.mask = m; x->dirty |= D_BLEND; }
    if (memcmp(f, x->s.bf, 16)) { memcpy(x->s.bf, f, 16); x->dirty |= D_BF; }
    return 0;
}
F(c_OMGetBlend) { Cx *x = cx_of(c); if (P(void *, 1)) { ob_add(x->s.bs); *P(void *, 1) = x->s.bs; } if (P(float, 2)) memcpy(P(float, 2), x->s.bf, 16); if (P(u32, 3)) *P(u32, 3) = x->s.mask; return 0; }
F(c_OMSetDepth) { Cx *x = cx_of(c); State *d = P(State, 1); if (d != x->s.ds) { SLOT(x->s.ds, d); x->dirty |= D_DS; } if (x->s.sref != U32(2)) { x->s.sref = U32(2); x->dirty |= D_SREF; } return 0; }
F(c_OMGetDepth) { Cx *x = cx_of(c); if (P(void *, 1)) { ob_add(x->s.ds); *P(void *, 1) = x->s.ds; } if (P(u32, 2)) *P(u32, 2) = x->s.sref; return 0; }
F(c_RSSetState) { Cx *x = cx_of(c); State *r = P(State, 1); if (r != x->s.rs) { SLOT(x->s.rs, r); x->dirty |= D_RS; } return 0; }
F(c_RSGetState) { Cx *x = cx_of(c); ob_add(x->s.rs); *P(void *, 1) = x->s.rs; return 0; }
static bool viewports_ok(const VkViewport *v, u32 n) { // một khung sai thì Windows bỏ cả lời gọi
    for (u32 k = 0; k < n; k++) if (!(v[k].width >= 0 && v[k].height >= 0 && v[k].minDepth >= 0 && v[k].minDepth <= 1 && v[k].maxDepth >= 0 && v[k].maxDepth <= 1)) return false;
    return true;
}
F(c_RSSetVP) { Cx *x = cx_of(c); u32 n = U32(1); if (n > VPS || (n && !P(void, 2)) || !viewports_ok(P(VkViewport, 2), n)) return 0; if (n != x->s.nvp || memcmp(x->s.vp, P(void, 2), n * sizeof(VkViewport))) { x->s.nvp = n; if (n) memcpy(x->s.vp, P(void, 2), n * sizeof(VkViewport)); x->dirty |= D_VP; } return 0; }
F(c_RSGetVP) { Cx *x = cx_of(c); u32 *n = P(u32, 1); VkViewport *v = P(VkViewport, 2); if (v) for (u32 k = 0; k < *n; k++) v[k] = k < x->s.nvp ? x->s.vp[k] : (VkViewport){ 0 }; if (!v || *n > x->s.nvp) *n = x->s.nvp; return 0; }
typedef struct { i32 x, y; u32 w, h; float n, f; } Vp10;
F(c10_RSSetVP) { Cx *x = cx_of(c); u32 n = U32(1); const Vp10 *v = P(Vp10, 2); if (n > VPS || (n && !v)) return 0; x->s.nvp = n; for (u32 k = 0; k < n; k++) x->s.vp[k] = (VkViewport){ (float)v[k].x, (float)v[k].y, (float)v[k].w, (float)v[k].h, v[k].n, v[k].f }; x->dirty |= D_VP; return 0; }
F(c10_RSGetVP) { Cx *x = cx_of(c); u32 *n = P(u32, 1); Vp10 *v = P(Vp10, 2); if (v) for (u32 k = 0; k < *n; k++) { VkViewport s = k < x->s.nvp ? x->s.vp[k] : (VkViewport){ 0 }; v[k] = (Vp10){ (i32)s.x, (i32)s.y, (u32)s.width, (u32)s.height, s.minDepth, s.maxDepth }; } else *n = x->s.nvp; return 0; }
F(c_RSSetSc) { Cx *x = cx_of(c); u32 n = U32(1); if (n > VPS || (n && !P(void, 2))) return 0; if (n != x->s.nsc || memcmp(x->s.sc, P(void, 2), n * 16)) { x->s.nsc = n; if (n) memcpy(x->s.sc, P(void, 2), n * 16); x->dirty |= D_SC; } return 0; }
F(c_RSGetSc) { Cx *x = cx_of(c); u32 *n = P(u32, 1); i32 (*r)[4] = P(void, 2); if (r) for (u32 k = 0; k < *n; k++) { if (k < x->s.nsc) memcpy(r[k], x->s.sc[k], 16); else memset(r[k], 0, 16); } if (!r || *n > x->s.nsc) *n = x->s.nsc; return 0; }
F(c_SOSet) {
    Cx *x = cx_of(c); u32 n = U32(1); Res *const *b = P(Res *, 2); const u32 *o = P(u32, 3); if (n > 4) return 0;
    for (u32 k = 0; k < 4; k++) { Res *r = k < n && b ? b[k] : NULL; if (r != x->s.so[k]) SLOT(x->s.so[k], r); x->so_off[k] = !o || k >= n ? 0 : o[k] == ~0u ? ~0ull : o[k]; }
    x->dirty |= D_SO; return 0;
}
F(c_SOGet) { Cx *x = cx_of(c); for (u32 k = 0; k < U32(1) && P(void, 2); k++) { Res *r = k < 4 ? x->s.so[k] : NULL; ob_add(r); P(void *, 2)[k] = r; } return 0; }
F(c10_SOGet) { Cx *x = cx_of(c); for (u32 k = 0; k < U32(1); k++) { Res *r = k < 4 ? x->s.so[k] : NULL; if (P(void, 2)) { ob_add(r); P(void *, 2)[k] = r; } if (P(u32, 3)) P(u32, 3)[k] = 0; } return 0; }
F(c_SetPred) { Cx *x = cx_of(c); SLOT(x->s.pred, P(Qry, 1)); x->s.predv = U32(2) != 0; if (x->deferred && !x->s.pred) part_to(x, NULL, false); return 0; }
F(c_GetPred) { Cx *x = cx_of(c); if (P(void *, 1)) { ob_add(x->s.pred); *P(void *, 1) = x->s.pred; } if (P(u32, 2)) *P(u32, 2) = x->s.predv; return 0; }

// ======== dọn, đổi cả bộ trạng thái ========
typedef struct { Ob o; St s; bool live; } CSt;       // live: đang nằm trong ngữ cảnh
static void st_default(St *s) {
    memset(s, 0, sizeof *s); s->mask = ~0u; for (int k = 0; k < 4; k++) s->bf[k] = 1;
}
static void st_release(St *s) {
    for (int k = 0; k < 6; k++) {
        ob_drop(s->sh[k]);
        for (int j = 0; j < CBS; j++) ob_drop(s->cb[k][j].b);
        for (int j = 0; j < SAMPS; j++) ob_drop(s->samp[k][j]);
        for (int j = 0; j < SRVS; j++) if (s->srv[k][j]) { atomic_fetch_sub(&s->srv[k][j]->res->nsrv, 1); ob_drop(s->srv[k][j]); }
    }
    for (int w = 0; w < 2; w++) for (int k = 0; k < UAVS; k++) if (s->uav[w][k]) { out_count(s->uav[w][k], NULL); ob_drop(s->uav[w][k]); }
    for (int k = 0; k < 8; k++) if (s->rtv[k]) { out_count(s->rtv[k], NULL); ob_drop(s->rtv[k]); }
    if (s->dsv) { out_count(s->dsv, NULL); ob_drop(s->dsv); }
    for (int k = 0; k < VBS; k++) ob_drop(s->vb[k].b);
    for (int k = 0; k < 4; k++) ob_drop(s->so[k]);
    ob_drop(s->il); ob_drop(s->ib); ob_drop(s->bs); ob_drop(s->ds); ob_drop(s->rs); ob_drop(s->pred);
    st_default(s);
}
static void clear_state(Cx *x) { if (x->deferred) part_to(x, NULL, false); st_release(&x->s); memset(x->so_off, 0, sizeof x->so_off); cx_dirty_all(x); }
F(c_ClearState) { clear_state(cx_of(c)); return 0; }
F(d_CreateCState) { // Flags, levels, n, SDK, riid, pChosen, pp
    Dv *d = dv_of(c); const u32 *lv = P(u32, 2); u32 n = U32(3), hit = 0; void **out = P(void *, 7); if (out) *out = NULL;
    const Guid *g = P(Guid, 5); if (U32(4) != 7 || !g || (g->a != 0xdb6f6ddb && g->a != 0xa04bfb29 && g->a != 0x9b7e4c0f && g->a != 0x9b7e4c8f)) return E_INVALIDARG; // ID3D11Device, 11Device1, 10Device, 10Device1
    for (u32 k = 0; lv && k < n && !hit; k++) if (lv[k] <= d->level) hit = lv[k];
    if (!hit) return E_INVALIDARG;
    if (P(u32, 6)) *P(u32, 6) = hit;
    if (!out) return D3D_FALSE;
    CSt *s = ob_new(d, sizeof *s, K_CSTATE, 0); if (!s) return E_OUTOFMEMORY;
    st_default(&s->s); return give(out, s);
}
static CSt *cx_state(Cx *x) { return (CSt *)x->o.next; } // ô next của ngữ cảnh giữ bộ trạng thái đang nạp
F(c_SwapState) {
    Cx *x = cx_of(c); CSt *n = P(CSt, 1), *old = cx_state(x); void **prev = P(void *, 2); if (prev) *prev = NULL;
    if (!n || n->o.kind != K_CSTATE || x->deferred) return 0;
    if (!old) { if (!(old = ob_new(x->o.dev, sizeof *old, K_CSTATE, 0))) return 0; st_default(&old->s); old->live = true; ob_hold(old); ob_rel(old); x->o.next = &old->o; }
    if (prev) { ob_add(old); *prev = old; }
    if (n == old) return 0;
    old->s = x->s; old->live = false; x->s = n->s; st_default(&n->s); n->live = true;
    ob_hold(n); x->o.next = &n->o; ob_drop(old);
    for (int k = 0; k < 6; k++) x->hi_srv[k] = SRVS;
    x->hi_uav[0] = x->hi_uav[1] = UAVS; memset(x->so_off, 0xff, sizeof x->so_off);
    cx_dirty_all(x); return 0;
}

// ======== ngữ cảnh ghi sau: danh sách lệnh chia đoạn theo SetPredication ========
static Lst *list_of(Cx *x) { if (!x->build) x->build = ob_new(x->o.dev, sizeof *x->build, K_LIST, 0); return x->build; }
static bool part_end(Cx *x) {
    Lst *l = list_of(x); if (!l) return false;
    if (l->n % 8 == 0) { Part *t = realloc(l->p, (size_t)(l->n + 8) * sizeof *t); if (!t) return false; l->p = t; }
    GList *g = gfx_record_end(x->g); if (!g) return false;
    l->p[l->n++] = (Part){ g, x->cut, x->cutv }; x->cut = NULL; return true; // lượt gắn của cut chuyển sang đoạn
}
static void part_to(Cx *x, Qry *q, bool v) { // lệnh sắp ghi thuộc truy vấn q (NULL: luôn chạy). Đoạn sau phải tự đặt lại mọi trạng thái, vì đoạn trước có thể bị bỏ
    if (q == x->cut && (!q || v == x->cutv)) return;
    if (part_end(x)) { x->cut = q; x->cutv = v; ob_hold(q); cx_dirty_all(x); }
}

// ======== đẩy phần đã đổi xuống máy vẽ, ngay trước khi vẽ ========
static void push_stage(Cx *x, int s, int w) { // w: nhóm UAV
    St *t = &x->s; GCtx *g = x->g;
    for (u32 m = x->dcb[s]; m; m &= m - 1) {
        u32 k = (u32)__builtin_ctz(m); Cb *b = &t->cb[s][k]; u64 off = (u64)b->first * 16, sz = (u64)b->num * 16;
        if (!b->b || !(b->b->bind & B_CONST) || !sz || off >= b->b->w) gfx_cbuf(g, s, k, NULL, 0, 0); else gfx_cbuf(g, s, k, b->b->b, off, sz > b->b->w - off ? b->b->w - off : sz);
    }
    x->dcb[s] = 0;
    for (int j = 0; j < 2; j++) { for (u64 m = x->dsrv[s][j]; m; m &= m - 1) { u32 k = (u32)__builtin_ctzll(m) + 64u * (u32)j; View *v=t->srv[s][k];
        if (v && v->view.tex && v->res->min_lod>v->view.mip) {
            GViewDesc q=v->view; q.min_lod=v->res->min_lod;
            GView *clamped=gview_new(v->o.dev->d,&q,G_SRV);
            gfx_srv(g,s,k,clamped);
            if (clamped) gview_free(clamped); else log_api("D3D11: không tạo được view giới hạn LOD");
        } else gfx_srv(g,s,k,v?v->v:NULL); } x->dsrv[s][j] = 0; }
    for (u32 m = x->dsamp[s]; m; m &= m - 1) { u32 k = (u32)__builtin_ctz(m); gfx_sampler(g, s, k, t->samp[s][k] ? t->samp[s][k]->s : NULL); }
    x->dsamp[s] = 0;
    if (x->duav[w] && (s == SH_PS || s == SH_CS || (t->sh[s] && t->sh[s]->uav))) for (u64 m = x->duav[w]; m; m &= m - 1) { u32 k = (u32)__builtin_ctzll(m); gfx_uav(g, s, k, t->uav[w][k] ? t->uav[w][k]->v : NULL); }
}
static bool uses_src1(const State *b) { for (int k = 0; k < 2 && b; k++) { u8 v[4] = { b->b.rt[0].src, b->b.rt[0].dst, b->b.rt[0].srca, b->b.rt[0].dsta }; for (int j = 0; j < 4 && b->b.rt[0].on; j++) if (v[j] >= VK_BLEND_FACTOR_SRC1_COLOR) return true; } return false; }
static GShader *ps_variant(Sha *h, bool two, u32 samples) { // hiếm: trộn hai nguồn, hoặc shader hỏi số mẫu của đích
    int n = h->count && samples > 1 ? __builtin_ctz(samples) : 0; if (n > 5) n = 5;
    if (!two && !n) return h->s;
    GShader *_Atomic *at = n ? &h->ms[n] : &h->two; GShader *g = atomic_load(at); if (g) return g;
    ShOpts o; opts_for(h->o.dev, &o); o.spec[0] = two; o.spec[3] = n ? 1u << n : 0; Shader s = { 0 }; // hẹn với d3d_sm5.c: spec[0] = 1 thì SV_Target1 thành nguồn thứ hai của ô 0
    if (translate(h->blob, h->size, &o, &s)) g = gshader_new(h->o.dev->d, &s);
    shader_free(&s); if (!g) return h->s;
    GShader *none = NULL; if (!atomic_compare_exchange_strong(at, &none, g)) { gshader_free(g); g = none; }
    return g;
}
// GS tạo từ mã VS hay DS chỉ chuyển tiếp: thứ chạy là tầng đang gắn trước nó, ghi thêm theo khai báo của GS.
static GShader *so_pass(Sha *gs, Sha *from) {
    if (!from) return NULL;
    if (!from->blob || !gs->blob || (from->size == gs->size && !memcmp(from->blob, gs->blob, gs->size))) return gs->s;
    SoPass *p = gs->pass;
    for (SoVar *v = atomic_load(&p->made); v; v = v->next) if (v->from == from->uid) return v->shader;
    ShOpts o; opts_for(gs->o.dev, &o); o.xfb = true; o.so_decl = p->decl; o.so_count = p->n; o.so_raster = p->raster; memcpy(o.so_stride, p->stride, sizeof o.so_stride);
    Shader s = { 0 }; GShader *g = shader_dxbc(from->blob, from->size, &o, &s) ? gshader_new(gs->o.dev->d, &s) : NULL; shader_free(&s);
    SoVar *v = g ? malloc(sizeof *v) : NULL; if (!v) { if (g) gshader_free(g); return gs->s; }
    v->from = from->uid; v->shader = g; v->next = atomic_load(&p->made);
    while (!atomic_compare_exchange_weak(&p->made, &v->next, v)) ;
    return g;
}
static GShader *vs_compute(Sha *h) {
    GShader *g = atomic_load(&h->two);
    if (g || !h->blob) return g;
    ShOpts o; opts_for(h->o.dev, &o); o.so_compute = true;
    Shader s = { 0 };
    if (shader_dxbc(h->blob, h->size, &o, &s)) g = gshader_so(h->o.dev->d, &s, &o);
    shader_free(&s);
    GShader *none = NULL;
    if (g && !atomic_compare_exchange_strong(&h->two, &none, g)) { gshader_free(g); g = none; }
    return g;
}
// Giữ tối đa một biến thể cho mỗi shader. Nếu không ghép được thì dùng cả cặp gốc.
static GShader *linear_shader11(Sha *h, u32 mask) {
    Linear11 *v = atomic_load(&h->variant);
    if (!v) {
        ShOpts o; opts_for(h->o.dev, &o); o.spec[6] = mask;
        Shader s = {0};
        if (!translate(h->blob,h->size,&o,&s)) { shader_free(&s); return NULL; }
        Linear11 *a = malloc(sizeof *a);
        if (a) { a->mask = mask; a->shader = gshader_new(h->o.dev->d,&s); }
        shader_free(&s);
        if (!a || !a->shader) { free(a); return NULL; }
        if (atomic_compare_exchange_strong(&h->variant,&v,a)) v = a;
        else { gshader_free(a->shader); free(a); }
    }
    return v->mask == mask ? v->shader : NULL;
}
static void push(Cx *x) {
    St *t = &x->s; GCtx *g = x->g; u32 d = x->dirty;
    if (d & D_BLEND || x->dsh >> SH_PS & 1) { // trộn hai nguồn cần bản shader khác: SV_Target1 thành nguồn thứ hai của ô 0
        bool want = uses_src1(t->bs) && t->sh[SH_PS] && t->sh[SH_PS]->dual; if (want != x->two) { x->two = want; x->dsh |= 1u << SH_PS; }
    }
    bool samples_changed = false;
    if (d & (D_RT | D_RS)) {
        u32 n = t->dsv ? t->dsv->res->samples : t->rs && t->rs->r.forced_samples ? t->rs->r.forced_samples : 1;
        for (int k = 0; k < 8; k++) if (t->rtv[k]) { n = t->rtv[k]->res->samples; break; }
        if (n != x->samples) {
            x->samples = n;
            samples_changed = true;
            if (t->sh[SH_PS] && t->sh[SH_PS]->count) x->dsh |= 1u << SH_PS;
        }
    }
    const Sha *pass = t->sh[SH_GS] && t->sh[SH_GS]->pass ? t->sh[SH_GS] : NULL; int tail = t->sh[SH_DS] && t->topo >= 33 ? SH_DS : SH_VS;
    if (x->dsh & (1u << SH_GS)) x->dsh |= 1u << SH_VS | 1u << SH_DS;
    else if (pass && (d & D_TOPO)) x->dsh |= 1u << SH_VS | 1u << SH_DS;
    bool compute = t->sh[SH_GS] && gshader_is_so(t->sh[SH_GS]->s);
    Sha *vs = t->sh[SH_VS], *ps = t->sh[SH_PS];
    // RSSetState alone can switch to forced MSAA without rebinding shaders.
    if (((x->dsh & 31) || (d & D_RT) || samples_changed) && (x->paired || (ps && ps->linear))) {
        GShader *a = NULL, *b = NULL;
        if (vs && vs->blob && ps && ps->blob && ps->linear && !x->two && x->samples == 1 &&
            !t->sh[SH_GS] && !t->sh[SH_HS] && !t->sh[SH_DS] && !vs->link && !ps->link &&
            dxbc_linear_pair(vs->blob,vs->size,ps->blob,ps->size,ps->linear)) {
            // Biến thể tuyến tính dịch lại VS không qua compute. Giữ cặp gốc nếu VS cần ghi UAV qua replay.
            if (!vs->uav || x->o.dev->d->f.vertexPipelineStoresAndAtomics)
                a = linear_shader11(vs,ps->linear);
            if (a) b = linear_shader11(ps,ps->linear);
        }
        u32 pair = (1u << SH_VS) | (1u << SH_PS);
        if (a && b) {
            gfx_shader(g,SH_VS,a); gfx_shader(g,SH_PS,b);
            x->dsh &= ~pair; x->paired = true;
        } else if (x->paired) { x->dsh |= pair; x->paired = false; }
    }
    for (u32 m = x->dsh & 0x1f; m; m &= m - 1) { int s = __builtin_ctz(m); Sha *h = t->sh[s]; gfx_shader(g, s, !h || (pass && s == SH_GS) ? NULL : pass && s == tail ? so_pass(t->sh[SH_GS], h) : s == SH_VS && compute ? vs_compute(h) : s == SH_PS && (x->two || h->count) ? ps_variant(h, x->two, x->samples) : h->s); }
    x->dsh &= 0x20;
    for (int s = SH_VS; s <= SH_PS; s++) if (x->dcb[s] | x->dsamp[s] | x->dsrv[s][0] | x->dsrv[s][1] | x->duav[0]) push_stage(x, s, 0);
    x->duav[0] = 0;
    for (u32 m = x->dvb; m; m &= m - 1) { u32 k = (u32)__builtin_ctz(m); gfx_vbuf(g, k, t->vb[k].b ? t->vb[k].b->b : NULL, t->vb[k].off, t->vb[k].stride); }
    x->dvb = 0;
    if (!d) return;
    if (d & D_IL) gfx_input(g, t->il ? t->il->at : NULL, t->il ? t->il->n : 0);
    if (d & D_IB) gfx_ibuf(g, t->ib ? t->ib->b : NULL, t->iboff, t->ibfmt == 57 ? VK_INDEX_TYPE_UINT16 : VK_INDEX_TYPE_UINT32); // 57: R16_UINT
    if (d & D_TOPO) {
        static const u8 m[14] = { 0, VK_PRIMITIVE_TOPOLOGY_POINT_LIST, VK_PRIMITIVE_TOPOLOGY_LINE_LIST, VK_PRIMITIVE_TOPOLOGY_LINE_STRIP, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP, 0, 0, 0, 0,
            VK_PRIMITIVE_TOPOLOGY_LINE_LIST_WITH_ADJACENCY, VK_PRIMITIVE_TOPOLOGY_LINE_STRIP_WITH_ADJACENCY, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST_WITH_ADJACENCY, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP_WITH_ADJACENCY };
        u32 p = t->topo; if (p >= 33 && p <= 64) gfx_topology(g, VK_PRIMITIVE_TOPOLOGY_PATCH_LIST, p - 32, false); else if (p < 14) gfx_topology(g, m[p], 0, p == 3 || p == 5 || p == 11 || p == 13);
    }
    if (d & D_RT) { GView *v[8]; int n = 0; for (int k = 0; k < 8; k++) { v[k] = t->rtv[k] ? t->rtv[k]->v : NULL; if (v[k]) n = k + 1; } gfx_targets(g, v, n, t->dsv ? t->dsv->v : NULL); }
    if ((d & D_BLEND) || (!(t->mask & 1u) && (d & (D_RT | D_RS)))) {
        GBlend b;
        if (t->bs) b = t->bs->b;
        else { b = (GBlend){ 0 }; for (int k = 0; k < 8; k++) b.rt[k].mask = 15; }
        b.sample_mask = t->mask;
        // A single-sample UAV-only draw still executes pixel shader side
        // effects at mask=0. Keep the user mask for actual RTV/DSV and MSAA.
        if (!(t->mask & 1u) && x->samples == 1 && !t->dsv) {
            int k = 0; while (k < 8 && !t->rtv[k]) ++k;
            if (k == 8) b.sample_mask = 1;
        }
        gfx_blend(g, &b);
    }
    if (d & D_BF) gfx_blend_color(g, t->bf);
    if (d & D_DS) { static const GDepth def = { .test = true, .write = true, .cmp = VK_COMPARE_OP_LESS, .rmask = 255, .wmask = 255, .front = { 0, 0, 0, 7 }, .back = { 0, 0, 0, 7 } }; gfx_depth(g, t->ds ? &t->ds->d : &def); }
    if (d & D_SREF) gfx_stencil_ref(g, t->sref);
    if (d & D_RS) { static const GRaster def = { .cull = VK_CULL_MODE_BACK_BIT, .depth_clip = 1 }; gfx_raster(g, t->rs ? &t->rs->r : &def); }
    if (d & D_VP) { static const VkViewport none = { -8000, -8000, 1, 1, 0, 1 }; /* không có khung nhìn: không vẽ gì, đẩy ra ngoài đích */ gfx_viewports(g, t->nvp ? t->vp : &none, t->nvp ? (int)t->nvp : 1); }
    if (d & (D_SC | D_VP)) {
        VkRect2D r[VPS]; u32 n = t->nvp ? t->nvp : 1;
        for (u32 k = 0; k < n; k++) {
            i32 l = 0, u = 0, a = 0, b = 0; if (k < t->nsc) { l = t->sc[k][0]; u = t->sc[k][1]; a = t->sc[k][2]; b = t->sc[k][3]; }
            l = l < 0 ? 0 : l; u = u < 0 ? 0 : u; a = a < l ? l : a; b = b < u ? u : b;
            r[k] = (VkRect2D){ { l, u }, { (u32)(a - l), (u32)(b - u) } };
        }
        gfx_scissors(g, r, (int)n);
    }
    if (d & D_SO) { GBuf *b[4]; int n = 0; for (int k = 0; k < 4; k++) { b[k] = t->so[k] ? t->so[k]->b : NULL; if (b[k]) n = k + 1; } gfx_so(g, b, x->so_off, n); memset(x->so_off, 0xff, sizeof x->so_off); }
    x->dirty = 0;
}
static bool pred_hit(Cx *x, const Qry *q, bool val) { // đúng khi phải bỏ lệnh
    u64 v[16] = { 0 }; if (!q->ended) return false;
    struct timespec a, b; clock_gettime(CLOCK_MONOTONIC, &a);
    for (u32 n = 0; !gfx_query_get(x->g, q->q, true, v); n++) { sched_yield(); if (n % 1024 == 1023) { clock_gettime(CLOCK_MONOTONIC, &b); if (b.tv_sec - a.tv_sec > 5) return false; } } // truy vấn đóng trong danh sách chưa bao giờ phát: đừng đứng mãi
    return (q->type == QT_PREDICATE ? v[0] != 0 : v[0] < v[1]) == val;
}
static bool skipped(Cx *x) { // SetPredication: bỏ lệnh khi kết quả đúng bằng giá trị đã đặt
    const Qry *q = x->s.pred; bool hint = !q || q->misc & 1; // bản gợi ý: Windows cho phép cứ vẽ
    if (x->deferred) { part_to(x, hint ? NULL : x->s.pred, x->s.predv); return false; } // lúc phát danh sách mới biết kết quả
    if (!hint && !q->q) return !x->s.predv; // GPU không có bộ đếm: coi như chưa tràn
    return !hint && pred_hit(x, q, x->s.predv);
}
static bool ready(Cx *x) {
    if (!x->s.sh[SH_VS] || !x->s.topo || (x->s.pred && skipped(x))) return false;
    if (x->dirty | x->dvb | x->dsh) push(x);
    else { bool any = x->duav[0] != 0; for (int s = 0; s < 5 && !any; s++) any = x->dcb[s] | x->dsamp[s] || x->dsrv[s][0] | x->dsrv[s][1]; if (any) push(x); }
    return true;
}
static bool ready_cs(Cx *x) {
    if (!x->s.sh[SH_CS] || (x->s.pred && skipped(x))) return false;
    if (x->dsh >> SH_CS & 1) { gfx_shader(x->g, SH_CS, x->s.sh[SH_CS]->s); x->dsh &= ~(1u << SH_CS); }
    push_stage(x, SH_CS, 1); x->duav[1] = 0; return true;
}
// Giữ nguyên trạng thái và tài nguyên cho đến khi hoàn tất cả dãy Draw.
typedef struct { u32 count, instances, first, start; i32 base; bool indexed; } DrawJob;
enum { DRAW_CAP = 128 };
typedef struct DrawQueue {
    pthread_mutex_t mu;
    pthread_cond_t wake, done;
    pthread_t worker;
    DrawJob jobs[DRAW_CAP];
    unsigned head, count;
    bool stop, warm;
} DrawQueue;
static void draw_run(Cx *x, DrawJob j) {
    if (j.indexed) gfx_draw_indexed(x->g, j.count, j.instances, j.first, j.base, j.start);
    else gfx_draw(x->g, j.count, j.instances, j.first, j.start);
}
static void *draw_main(void *arg) {
    role_auxiliary();
    Cx *x = arg;
    DrawQueue *q = x->draws;
    pthread_mutex_lock(&q->mu);
    for (;;) {
        while (!q->count && !q->stop) pthread_cond_wait(&q->wake, &q->mu);
        if (!q->count) break;
        DrawJob j = q->jobs[q->head];
        pthread_mutex_unlock(&q->mu);
        draw_run(x, j);
        pthread_mutex_lock(&q->mu);
        q->head = (q->head + 1) % DRAW_CAP;
        if (!--q->count) q->warm = false;
        pthread_cond_broadcast(&q->done);
    }
    pthread_mutex_unlock(&q->mu);
    return NULL;
}
static void draw_wait(Cx *x) {
    DrawQueue *q = x->draws;
    if (!q) return;
    pthread_mutex_lock(&q->mu);
    while (q->count) pthread_cond_wait(&q->done, &q->mu);
    q->warm = false;
    pthread_mutex_unlock(&q->mu);
}
static void draw_close(Cx *x) {
    DrawQueue *q = x->draws;
    if (!q) return;
    pthread_mutex_lock(&q->mu);
    q->stop = true;
    pthread_cond_signal(&q->wake);
    pthread_mutex_unlock(&q->mu);
    pthread_join(q->worker, NULL);
    pthread_cond_destroy(&q->done);
    pthread_cond_destroy(&q->wake);
    pthread_mutex_destroy(&q->mu);
    free(q); x->draws = NULL;
}
static void draw_open(Cx *x) {
    DrawQueue *q = calloc(1, sizeof *q);
    if (!q) return;
    if (pthread_mutex_init(&q->mu, NULL)) goto fail;
    if (pthread_cond_init(&q->wake, NULL)) goto mutex;
    if (pthread_cond_init(&q->done, NULL)) goto wake;
    x->draws = q;
    if (!role_create(&q->worker, NULL, draw_main, x)) return;
    x->draws = NULL;
    pthread_cond_destroy(&q->done);
wake:
    pthread_cond_destroy(&q->wake);
mutex:
    pthread_mutex_destroy(&q->mu);
fail:
    free(q);
}
static SceneImage scene_view11(const View *v, SceneDraw *d) {
    if (!v) return (SceneImage){0};
    const Res *r = v->res;
    if (!r || !r->generation || r->o.kind != K_TEX2 || r->samples != 1 ||
        r->layers != 1 || r->mips != 1 || r->share || r->from || r->uv || r->cpu) {
        d->flags |= SC_UNSAFE;
        return (SceneImage){0};
    }
    return (SceneImage){r->generation,v->mip,v->layer,r->w,r->h};
}

static void scene_draw11(Cx *x, u32 count, u32 first, bool ordinary) {
    SceneLog *g = &x->scene->frame;
    SceneCounts *c = &x->scene->counts;
    c->draws++;
    St *s = &x->s;
    if (!c->passes || x->scene->rt != (uintptr_t)s->rtv[0] || x->scene->ds != (uintptr_t)s->dsv) {
        c->passes++;
        x->scene->rt = (uintptr_t)s->rtv[0];
        x->scene->ds = (uintptr_t)s->dsv;
        for (int j = -1; j < (int)s->nrtv; j++) {
            View *v = j < 0 ? s->dsv : s->rtv[j];
            if (v && v->res) scene_size_add(c,v->res->w,v->res->h);
        }
    }
    if (g->error) return;
    SceneDraw d = {0};
    d.vertices = count; d.first_vertex = first; d.topology = s->topo;
    if (!ordinary) d.flags |= SC_UNSAFE;
    if (s->sh[SH_VS]) d.pipeline = s->sh[SH_VS]->serial;
    if (s->sh[SH_PS]) d.pixel_shader = s->sh[SH_PS]->serial;
    d.instances = 1;
    if (s->sh[SH_VS] && !s->sh[SH_GS] && !s->sh[SH_DS]) d.flags |= s->sh[SH_VS]->hints;
    if (s->sh[SH_PS]) d.shader = s->sh[SH_PS]->hints;
    if (s->nsc == 1 && s->rs && s->rs->r.scissor) {
        d.clip_w = (u32)s->sc[0][2] - (u32)s->sc[0][0];
        d.clip_h = (u32)s->sc[0][3] - (u32)s->sc[0][1];
    }
    d.color = scene_view11(s->rtv[0],&d);
    d.depth = scene_view11(s->dsv,&d);
    if (s->nrtv > SCENE_EXTRA+1) { g->error = "quá giới hạn MRT"; return; }
    for (unsigned k = 1; k < (unsigned)s->nrtv; k++)
        d.extra[d.n_extra++] = scene_view11(s->rtv[k],&d);
    if (s->pred || s->so[0]) d.flags |= SC_UNSAFE;
    if (s->bs && s->bs->b.rt[0].on) d.flags |= SC_BLEND;
    if (s->nvp == 1 && !s->vp[0].x && !s->vp[0].y &&
        s->vp[0].width == d.color.w && s->vp[0].height == d.color.h) d.flags |= SC_FULL;
    for (int k = 0; k < x->hi_uav[0]; k++) if (s->uav[0][k]) d.flags |= SC_UNSAFE;
    for (int stage = 0; stage < SH_CS; stage++) {
        if (!s->sh[stage]) continue;
        for (int k = 0; k < x->hi_srv[stage]; k++) {
            View *v = s->srv[stage][k];
            if (!v) continue;
            if (d.count == SCENE_INPUTS) { g->error = "quá nhiều SRV"; return; }
            d.input[d.count++] = scene_view11(v,&d);
        }
    }
    scene_classify(&d);
    scene_add(g,d);
}

#include "canh_d11.inc"
static u64 submit_draw(Cpu *c, bool indexed, bool instanced) {
    Cx *x = raw_ctx(c);
    u32 count = U32(1), instances = instanced ? U32(2) : 1;
    if (!count || !instances || (indexed && !x->s.ib)) return 0;
    DrawJob j = { count, instances, U32(2 + instanced), instanced ? U32(4 + indexed) : 0,
                  indexed ? I32(3 + instanced) : 0, indexed };
    DrawQueue *q = x->draws;
    if (!q || x->s.pred) {
        if (ready(x)) draw_run(x, j);
        return 0;
    }
    pthread_mutex_lock(&q->mu);
    while (q->count == DRAW_CAP) pthread_cond_wait(&q->done, &q->mu);
    if (!q->warm) {
        pthread_mutex_unlock(&q->mu);
        if (!ready(x)) return 0;
        draw_run(x, j);
        pthread_mutex_lock(&q->mu);
        q->warm = true;
        opt_count(OPT_GPU_THREAD, 0);
    } else {
        q->jobs[(q->head + q->count) % DRAW_CAP] = j;
        if (!q->count++) pthread_cond_signal(&q->wake);
        opt_count(OPT_GPU_THREAD, 1);
    }
    pthread_mutex_unlock(&q->mu);
    return 0;
}
F(c_Draw) { return submit_draw(c, false, false); }
F(c_DrawIndexed) { return submit_draw(c, true, false); }
F(c_DrawInst) { return submit_draw(c, false, true); }
F(c_DrawIndexedInst) { return submit_draw(c, true, true); }
F(c_DrawAuto) { Cx *x = cx_of(c); if (x->scene) x->scene->frame.error = "DrawAuto"; if (x->s.vb[0].b && ready(x)) gfx_draw_auto(x->g); return 0; }
static u64 draw_ind(Cpu *c, bool idx) { Cx *x = cx_of(c); if (x->scene) x->scene->frame.error = "draw indirect"; Res *r = P(Res, 1); u32 off = U32(2); if (r && r->b && !(off & 3) && (u64)off + (idx ? 20 : 16) <= r->w && (!idx || x->s.ib) && ready(x)) gfx_draw_indirect(x->g, r->b, off, idx); return 0; }
F(c_DrawInd) { return draw_ind(c, false); }
F(c_DrawIndexedInd) { return draw_ind(c, true); }
F(c_Dispatch) { Cx *x = cx_of(c); if (x->scene) x->scene->frame.error = "dispatch"; if (U32(1) && U32(2) && U32(3) && U32(1) <= 65535 && U32(2) <= 65535 && U32(3) <= 65535 && ready_cs(x)) gfx_dispatch(x->g, U32(1), U32(2), U32(3)); return 0; }
F(c_DispatchInd) { Cx *x = cx_of(c); if (x->scene) x->scene->frame.error = "dispatch indirect"; Res *r = P(Res, 1); u32 off = U32(2); if (r && r->b && !(off & 3) && (u64)off + 12 <= r->w && ready_cs(x)) gfx_dispatch_indirect(x->g, r->b, off); return 0; }

// ======== Map, chép, xóa ========
static u32 map_res(Cx *x, Res *r, u32 sub, u32 type, u32 flags, Mapped *m) {
    if (x->scene && r && r->t) x->scene->frame.error = "Map ảnh";
    if (x->draws) draw_wait(x);
    if (m) *m = (Mapped){ 0 };
    if (!r || !m || type < 1 || type > 5 || flags & ~0x100000u || (type > 3 && flags) || sub >= r->mips * r->layers) return E_INVALIDARG;
    if (r->usage == U_DYNAMIC) { if (type < 4 || (type == 5 && r->t)) return E_INVALIDARG; }
    else if (r->usage != U_STAGING || type > 3 || x->deferred || (type != 2 && !(r->cpu & CPU_READ)) || (type != 1 && !(r->cpu & CPU_WRITE))) return E_INVALIDARG;
    void *p = NULL; if (x->deferred) part_to(x, NULL, false); // Map không chịu SetPredication
    if (r->uv) { // hai lớp nằm ở hai ảnh: đưa một vùng liền, Unmap thì trả về từng lớp
        u32 bpp = r->f->bytes, row = (r->w * bpp + 255) & ~255u, wait = 0; if (!r->flat && !(r->flat = calloc(r->layers, (size_t)row * r->h / 2 * 3))) return E_OUTOFMEMORY;
        u8 *to = r->flat + (size_t)row * r->h / 2 * 3 * sub; r->flat_row = row; r->flat_how = type;
        if (type < 4) for (int k = 0; k < 2; k++) { Res *q = k ? r->uv : r; u32 a, b; if (!gfx_map_tex(x->g, q->t, 0, sub, 0, flags != 0, &p, &a, &b) || !p) { wait = 1; break; } for (u32 h = 0; h < q->h; h++) memcpy(to + (size_t)row * (h + (k ? r->h : 0)), (u8 *)p + (size_t)a * h, (size_t)q->w * q->f->bytes); gfx_unmap_tex(x->g, q->t, 0, sub); }
        if (wait) return flags ? DXGI_ERROR_WAS_STILL_DRAWING : E_OUTOFMEMORY;
        *m = (Mapped){ (u64)to, row, row * r->h / 2 * 3 }; return D3D_OK;
    }
    if (r->b) { if (!gfx_map_buf(x->g, r->b, (int)type - 1, flags != 0, &p)) return flags ? DXGI_ERROR_WAS_STILL_DRAWING : E_OUTOFMEMORY; m->row = m->slice = r->w; }
    else if (!gfx_map_tex(x->g, r->t, sub_mip(r, sub), sub_layer(r, sub), (int)type - 1, flags != 0, &p, &m->row, &m->slice)) return flags ? DXGI_ERROR_WAS_STILL_DRAWING : E_OUTOFMEMORY;
    if (!p) return E_OUTOFMEMORY;
    m->p = (u64)p; return D3D_OK;
}
static void unmap_res(Cx *x, Res *r, u32 sub) {
    if (x->draws) draw_wait(x);
    if (!r || (r->usage != U_DYNAMIC && r->usage != U_STAGING) || sub >= r->mips * r->layers) return;
    if (r->uv) {
        if (!r->flat || r->flat_how == 1) return;
        const u8 *from = r->flat + (size_t)r->flat_row * r->h / 2 * 3 * sub; for (int k = 0; k < 2; k++) { Res *q = k ? r->uv : r; void *p; u32 a, b; if (!gfx_map_tex(x->g, q->t, 0, sub, r->usage == U_DYNAMIC ? 3 : 1, false, &p, &a, &b) || !p) return; for (u32 h = 0; h < q->h; h++) memcpy((u8 *)p + (size_t)a * h, from + (size_t)r->flat_row * (h + (k ? r->h : 0)), (size_t)q->w * q->f->bytes); gfx_unmap_tex(x->g, q->t, 0, sub); }
        return;
    }
    if (r->b) gfx_unmap_buf(x->g, r->b); else gfx_unmap_tex(x->g, r->t, sub_mip(r, sub), sub_layer(r, sub)); }
F(c_Map) { return map_res(raw_ctx(c), P(Res, 1), U32(2), U32(3), U32(4), P(Mapped, 5)); }
F(c_Unmap) { unmap_res(raw_ctx(c), P(Res, 1), U32(2)); return 0; }
F(b10_Map) { Mapped m; u32 r = map_res(P(Ob, 0)->dev->imm, P(Res, 0), 0, U32(1), U32(2), &m); if (P(u64, 3)) *P(u64, 3) = m.p; return r; }
F(b10_Unmap) { unmap_res(P(Ob, 0)->dev->imm, P(Res, 0), 0); return 0; }
F(t10_Unmap) { unmap_res(P(Ob, 0)->dev->imm, P(Res, 0), U32(1)); return 0; }
F(t110_Map) { Mapped m; u32 r = map_res(P(Ob, 0)->dev->imm, P(Res, 0), U32(1), U32(2), U32(3), &m); if (P(u64, 4)) *P(u64, 4) = m.p; return r; }
F(t210_Map) { Mapped m; u32 r = map_res(P(Ob, 0)->dev->imm, P(Res, 0), U32(1), U32(2), U32(3), &m); if (P(void, 4)) memcpy(P(void, 4), &m, 12); return r; } // {pData, RowPitch}
F(t310_Map) { return map_res(P(Ob, 0)->dev->imm, P(Res, 0), U32(1), U32(2), U32(3), P(Mapped, 4)); }

static Box half(const Box *b) { return (Box){ b->left / 2, b->top / 2, b->front, (b->right + 1) / 2, (b->bottom + 1) / 2, b->back }; }
static bool copy_fits(const Res *s, const Res *d) { // cùng họ, hoặc khối nén <-> số nguyên cùng cỡ khối, hoặc R32 <-> R9G9B9E5
    if (s->fmt == d->fmt || (s->f->typeless && s->f->typeless == d->f->typeless)) return true;
    if ((s->f->bw > 1) != (d->f->bw > 1)) return s->f->bytes == d->f->bytes;
    return (s->fmt == 67 && d->f->typeless == 39) || (d->fmt == 67 && s->f->typeless == 39);
}
static void copy_region(Cx *x, Res *d, u32 ds, u32 dx, u32 dy, u32 dz, Res *s, u32 ss, const Box *b) {
    if (x->scene && s && s->t) x->scene->frame.error = "copy hoặc readback";
    if (d && s && (d->uv || s->uv)) { if (!d->uv || !s->uv || d->fmt != s->fmt) return; if (d->usage != U_IMMUTABLE) { Box h; if (b) h = half(b); copy_region(x, d->uv, ds, dx / 2, dy / 2, dz, s->uv, ss, b ? &h : NULL); } }
    if (!d || !s || d->usage == U_IMMUTABLE || ds >= d->mips * d->layers || ss >= s->mips * s->layers || (d->b != NULL) != (s->b != NULL)) return;
    if (b && (b->left >= b->right || b->top >= b->bottom || b->front >= b->back)) return;
    if (d->b) {
        u32 a = b ? b->left : 0, e = b ? b->right : s->w; if (e > s->w) e = s->w; if (a >= e || dx >= d->w) return;
        u32 n = e - a; if (n > d->w - dx) return; // tràn đích: Windows bỏ cả lệnh
        gfx_copy_buf(x->g, d->b, dx, s->b, a, n); return;
    }
    u32 sm = sub_mip(s, ss), dm = sub_mip(d, ds), sw = mip_of(s->w, sm), sh = mip_of(s->h, sm), sd = mip_of(s->d, sm), dw = mip_of(d->w, dm), dh = mip_of(d->h, dm), dd = mip_of(d->d, dm);
    u32 l = b ? b->left : 0, t = b ? b->top : 0, f = b ? b->front : 0, r = b && b->right < sw ? b->right : sw, o = b && b->bottom < sh ? b->bottom : sh, k = b && b->back < sd ? b->back : sd;
    if (l >= r || t >= o || f >= k || dx >= dw || dy >= dh || dz >= dd) return;
    if (l % s->f->bw || t % s->f->bh || dx % d->f->bw || dy % d->f->bh || s->samples != d->samples || !copy_fits(s, d)) return;
    // tính theo khối, để chép được giữa định dạng nén và không nén cùng cỡ khối
    u32 w = (r - l + s->f->bw - 1) / s->f->bw, h = (o - t + s->f->bh - 1) / s->f->bh, z = k - f;
    u32 mw = (dw - dx + d->f->bw - 1) / d->f->bw, mh = (dh - dy + d->f->bh - 1) / d->f->bh; if (w > mw || h > mh || z > dd - dz) return;
    VkExtent3D e = { w * s->f->bw, h * s->f->bh, z }; if (e.width > sw - l) e.width = sw - l; if (e.height > sh - t) e.height = sh - t;
    gfx_copy_tex(x->g, d->t, dm, sub_layer(d, ds), (VkOffset3D){ (i32)dx, (i32)dy, (i32)dz }, s->t, sm, sub_layer(s, ss), (VkOffset3D){ (i32)l, (i32)t, (i32)f }, e);
}
F(c_CopyRegion) { Cx *x = cx_of(c); if (!(x->s.pred && skipped(x))) copy_region(x, P(Res, 1), U32(2), U32(3), U32(4), U32(5), P(Res, 6), U32(7), P(Box, 8)); return 0; }
F(c_CopyResource) {
    Cx *x = cx_of(c); Res *d = P(Res, 1), *s = P(Res, 2);
    if (!d || !s || d == s || d->o.kind != s->o.kind || d->w != s->w || d->h != s->h || d->d != s->d || d->layers != s->layers || d->mips != s->mips || (x->s.pred && skipped(x))) return 0;
    for (u32 k = 0; k < d->layers * d->mips; k++) copy_region(x, d, k, 0, 0, 0, s, k, NULL);
    return 0;
}
static u64 update(Cx *x, Res *d, u32 sub, const Box *b, const void *p, u32 row, u32 slice) {
    if (!d || !p || d->usage == U_IMMUTABLE || d->usage == U_DYNAMIC || sub >= d->mips * d->layers || (b && (b->left >= b->right || b->top >= b->bottom || b->front >= b->back))) return 0;
    if (d->b) {
        if ((d->bind & B_CONST) && b && (((b->left | b->right) & 15u) || b->right > d->w)) return 0;
        u32 a = b ? b->left : 0, e = b && b->right < d->w ? b->right : d->w; if (a < e) gfx_update_buf(x->g, d->b, a, e - a, p); return 0; }
    if (d->samples > 1 || d->bind & B_DS) return 0;
    if (d->uv) { Box h; if (b) h = half(b); u32 n = b ? (b->bottom < d->h ? b->bottom : d->h) - (b->top < d->h ? b->top : d->h) : d->h; update(x, d->uv, sub, b ? &h : NULL, (const u8 *)p + (size_t)row * n, row, slice); }
    u32 m = sub_mip(d, sub), w = mip_of(d->w, m), h = mip_of(d->h, m), z = mip_of(d->d, m);
    VkOffset3D at = { 0, 0, 0 }; VkExtent3D e = { w, h, z };
    if (b) { if (b->left >= w || b->top >= h || b->front >= z || b->left % d->f->bw || b->top % d->f->bh) return 0; at = (VkOffset3D){ (i32)b->left, (i32)b->top, (i32)b->front }; e = (VkExtent3D){ (b->right < w ? b->right : w) - b->left, (b->bottom < h ? b->bottom : h) - b->top, (b->back < z ? b->back : z) - b->front }; }
    gfx_update_tex(x->g, d->t, m, sub_layer(d, sub), &at, &e, p, row, slice);
    return 0;
}
F(c_Update) { Cx *x = cx_of(c); return x->s.pred && skipped(x) ? 0 : update(x, P(Res, 1), U32(2), P(Box, 3), P(void, 4), U32(5), U32(6)); } // dst, sub, box, data, row, slice
F(d_WriteSub) { Dv *d = dv_of(c); if (d->prot) pthread_mutex_lock(&d->ctx_mu); draw_wait(d->imm); update(d->imm, P(Res, 1), U32(2), P(Box, 3), P(void, 4), U32(5), U32(6)); if (d->prot) pthread_mutex_unlock(&d->ctx_mu); return 0; }
static void read_sub(Cx *x, u8 *to, u32 row, u32 slice, Res *s, u32 sub, const Box *b) {
    if (!to || !s || !s->t || s->samples > 1 || s->bind & B_DS || sub >= s->mips * s->layers) return;
    u32 m = sub_mip(s, sub), w = mip_of(s->w, m), h = mip_of(s->h, m), z = mip_of(s->d, m), bw = s->f->bw, bh = s->f->bh; VkOffset3D at = { 0, 0, 0 }; VkExtent3D e = { w, h, z };
    if (b) { if (b->left >= b->right || b->top >= b->bottom || b->front >= b->back || b->left >= w || b->top >= h || b->front >= z || b->left % bw || b->top % bh) return; at = (VkOffset3D){ (i32)b->left, (i32)b->top, (i32)b->front }; e = (VkExtent3D){ (b->right < w ? b->right : w) - b->left, (b->bottom < h ? b->bottom : h) - b->top, (b->back < z ? b->back : z) - b->front }; }
    GTexDesc td = { (e.width + bw - 1) / bw * bw, (e.height + bh - 1) / bh * bh, e.depth, 1, 1, 1, s->o.kind - K_TEX1 + 1, gtex_desc(s->t)->fmt, 0, G_STAGING }; GTex *t = gtex_new(x->o.dev->d, &td, NULL); if (!t) return;
    void *p = NULL; u32 r = 0, sl = 0; gfx_copy_tex(x->g, t, 0, 0, (VkOffset3D){ 0, 0, 0 }, s->t, m, sub_layer(s, sub), at, e);
    if (gfx_map_tex(x->g, t, 0, 0, 0, false, &p, &r, &sl) && p) { u32 n = (e.width + bw - 1) / bw * s->f->bytes; for (u32 k = 0; k < e.depth; k++) for (u32 y = 0; y < (e.height + bh - 1) / bh; y++) memcpy(to + (u64)k * slice + (u64)y * row, (u8 *)p + (u64)k * sl + (u64)y * r, n); gfx_unmap_tex(x->g, t, 0, 0); }
    gtex_free(t);
}
F(d_ReadSub) { Dv *d = dv_of(c); if (d->prot) pthread_mutex_lock(&d->ctx_mu); draw_wait(d->imm); read_sub(d->imm, P(u8, 1), U32(2), U32(3), P(Res, 4), U32(5), P(Box, 6)); if (d->prot) pthread_mutex_unlock(&d->ctx_mu); return 0; } // dst, row, slice, src, sub, box
F(c_DiscardRes) { Res *r = P(Res, 1); if (r && r->t) gfx_discard(cx_of(c)->g, r->t, NULL); return 0; }
F(c_DiscardView) { View *v = P(View, 1); if (v && v->res->t) gfx_discard(cx_of(c)->g, NULL, v->v); return 0; }
F(c_DiscardView1) { View *v = P(View, 1); if (v && v->res->t && !U32(3)) gfx_discard(cx_of(c)->g, NULL, v->v); return 0; } // có khung: chỉ bỏ một phần, giữ cả ảnh là đúng
F(c_CopyCount) { Res *d = P(Res, 1); View *v = P(View, 3); if (d && d->b && v && v->counter && !(U32(2) & 3) && (u64)U32(2) + 4 <= d->w) gfx_copy_counter(cx_of(c)->g, d->b, U32(2), v->v); return 0; }
static VkClearColorValue color_for(const View *v, const float *f) { // định dạng số nguyên: Windows cắt số thực thành số nguyên
    const DxFmt *q = dx_format(v->desc[0]); VkClearColorValue o = { 0 };
    for (int k = 0; k < 4; k++) if (q && q->kind == 1) o.int32[k] = (i32)f[k]; else if (q && q->kind == 2) o.uint32[k] = f[k] > 0 ? f[k] >= 4294967295.f ? ~0u : (u32)f[k] : 0; else o.float32[k] = f[k];
    return o;
}
F(c_ClearRTV) { Cx *x = cx_of(c); View *v = P(View, 1); if (!v || v->o.kind != K_RTV || !P(float, 2) || (x->s.pred && skipped(x))) return 0; VkClearColorValue k = color_for(v, P(float, 2)); gfx_clear_color(x->g, v->v, &k, NULL, 0); return 0; }
F(c_ClearDSV) {
    Cx *x = cx_of(c); View *v = P(View, 1); u32 f = U32(2); if (!v || v->o.kind != K_DSV || (x->s.pred && skipped(x))) return 0;
    VkFormat df = v->res->f->depth; bool st = df == VK_FORMAT_D24_UNORM_S8_UINT || df == VK_FORMAT_D32_SFLOAT_S8_UINT || df == VK_FORMAT_D16_UNORM_S8_UINT; float z = argf(c, 3); z = z > 0 ? z < 1 ? z : 1 : 0;
    VkImageAspectFlags a = (f & 1 ? VK_IMAGE_ASPECT_DEPTH_BIT : 0u) | (f & 2 && st ? VK_IMAGE_ASPECT_STENCIL_BIT : 0u);
    if (a) gfx_clear_depth(x->g, v->v, a, z, U32(4) & 255, NULL, 0);
    return 0;
}
static void clear_uav_part(Cx *x, View *v, const VkClearColorValue *k, bool fl, const VkRect2D *q, u32 n) { // xóa một mảnh nhỏ cùng định dạng rồi chép vào từng khung
    const DxFmt *f = dx_format(v->desc[0]); Res *r = v->res; Dev *d = x->o.dev->d; if (!f || !f->vk || !n) return;
    u32 w = 1, h = 1; for (u32 j = 0; j < n; j++) { if (q[j].extent.width > w) w = q[j].extent.width; if (q[j].extent.height > h) h = q[j].extent.height; }
    if (r->b) {
        GBuf *b = gbuf_new(d, (u64)w * f->bytes, G_UAV, G_DEFAULT, NULL); if (!b) return;
        GView *t = gview_new(d, &(GViewDesc){ .buf = b, .size = (u64)w * f->bytes, .fmt = f->vk }, G_UAV);
        if (t) { gfx_clear_uav(x->g, t, k, fl); for (u32 j = 0; j < n; j++) gfx_copy_buf(x->g, r->b, ((u64)v->desc[2] + (u32)q[j].offset.x) * f->bytes, b, 0, (u64)q[j].extent.width * f->bytes); gview_free(t); }
        gbuf_free(b); return;
    }
    static const u8 vt[3] = { VK_IMAGE_VIEW_TYPE_1D, VK_IMAGE_VIEW_TYPE_2D, VK_IMAGE_VIEW_TYPE_3D }; int kind = r->o.kind - K_TEX1; GTex *b = gtex_new(d, &(GTexDesc){ w, h, 1, 1, 1, 1, kind + 1, f->vk, G_UAV, G_DEFAULT }, NULL); if (!b) return;
    GView *t = gview_new(d, &(GViewDesc){ .tex = b, .type = vt[kind], .fmt = f->vk, .mips = 1, .layers = 1 }, G_UAV);
    if (t) {
        gfx_clear_uav(x->g, t, k, fl); u32 z0 = kind == 2 ? v->desc[3] : v->layer, zn = kind == 2 ? v->desc[4] : v->layers, zm = kind == 2 ? mip_of(r->d, v->mip) : r->layers;
        for (u32 z = z0; z < zm && z - z0 < zn; z++) for (u32 j = 0; j < n; j++) gfx_copy_tex(x->g, r->t, v->mip, kind == 2 ? 0 : z, (VkOffset3D){ q[j].offset.x, q[j].offset.y, kind == 2 ? (i32)z : 0 }, b, 0, 0, (VkOffset3D){ 0, 0, 0 }, (VkExtent3D){ q[j].extent.width, q[j].extent.height, 1 });
        gview_free(t);
    }
    gtex_free(b);
}
static void clear_uav_view(Cx *x, View *v, const VkClearColorValue *k, bool fl) {
    // Vulkan clears a whole 3D mip. Copy a cleared plane for a restricted W range.
    Res *r = v->res;
    if (r->o.kind == K_TEX3 && v->desc[4] != mip_of(r->d, v->mip)) {
        VkRect2D plane = { { 0, 0 }, { mip_of(r->w, v->mip), mip_of(r->h, v->mip) } };
        clear_uav_part(x, v, k, fl, &plane, 1);
    } else gfx_clear_uav(x->g, v->v, k, fl);
}
static u64 clear_uav(Cpu *c, bool flt) { Cx *x = cx_of(c); View *v = P(View, 1); if (!v || v->o.kind != K_UAV || !P(u32, 2) || (x->s.pred && skipped(x))) return 0; VkClearColorValue k; memcpy(&k, P(u32, 2), 16); clear_uav_view(x, v, &k, flt); return 0; }
F(c_ClearUAVu) { return clear_uav(c, false); }
F(c_ClearUAVf) { return clear_uav(c, true); }
F(c_ClearView) { // view, color, rect, n
    Cx *x = cx_of(c); View *v = P(View, 1); const float *f = P(float, 2); const i32 (*r)[4] = P(void, 3); u32 n = U32(4); if (!v || !f || (x->s.pred && skipped(x)) || (r && !n)) return 0;
    VkRect2D q[64]; u32 w = 0;
    if (v->res->b && v->o.kind != K_UAV) return 0;
    const DxFmt *vf = dx_format(v->desc[0]); bool fl = !vf || !vf->kind; u32 mw = v->res->b ? v->desc[3] : mip_of(v->res->w, v->mip), mh = v->res->b ? 1 : mip_of(v->res->h, v->mip);
    for (u32 k = 0; ; k++) {
        bool last = !r || k >= n;
        if (w == 64 || (last && (w || !r))) {
            if (v->o.kind == K_RTV) { VkClearColorValue t = color_for(v, f); gfx_clear_color(x->g, v->v, &t, r ? q : NULL, (int)w); }
            else if (v->o.kind == K_DSV) gfx_clear_depth(x->g, v->v, VK_IMAGE_ASPECT_DEPTH_BIT, f[0], 0, r ? q : NULL, (int)w);
            else if (v->o.kind == K_UAV) { VkClearColorValue t = color_for(v, f); if (r) clear_uav_part(x, v, &t, fl, q, w); else clear_uav_view(x, v, &t, fl); }
            w = 0;
        }
        if (last) break;
        i32 a = r[k][0] < 0 ? 0 : r[k][0], b = r[k][1] < 0 ? 0 : r[k][1], e = r[k][2] > (i32)mw ? (i32)mw : r[k][2], g = r[k][3] > (i32)mh ? (i32)mh : r[k][3];
        if (a < e && b < g) q[w++] = (VkRect2D){ { a, b }, { (u32)(e - a), (u32)(g - b) } };
    }
    return 0;
}
F(c_GenMips) { Cx *x = cx_of(c); View *v = P(View, 1); if (v && v->o.kind == K_SRV && v->res->misc & M_MIPS && v->mips > 1 && !(x->s.pred && skipped(x))) gfx_mips(x->g, v->v); return 0; }
F(c_SetMinLOD) { Res *r = P(Res, 1); if (!r || !r->t || !(r->misc & M_CLAMP)) return 0; float v = argf(c, 2); r->min_lod = v > 0 ? v : 0; Cx *x=cx_of(c);
    for (int stage=0;stage<6;stage++) for (int k=0;k<x->hi_srv[stage];k++) {
        View *view=x->s.srv[stage][k];
        if (view && view->res==r) x->dsrv[stage][k/64]|=1ull<<(k%64);
    }
    return 0; } // chỉ có nghĩa với tài nguyên tạo kèm RESOURCE_CLAMP
F(c_GetMinLOD) { Res *r = P(Res, 1); return retf(c, r ? r->min_lod : 0); }
F(c_Resolve) {
    Cx *x = cx_of(c);
    if (x->scene) x->scene->frame.error = "resolve";
    Res *d = P(Res, 1), *s = P(Res, 3); u32 ds = U32(2), ss = U32(4); const DxFmt *f = dx_format(U32(5));
    if (!d || !s || !d->t || !s->t || ds >= d->mips * d->layers || ss >= s->mips * s->layers || d->samples > 1 || (x->s.pred && skipped(x))) return 0;
    if (s->samples < 2) { copy_region(x, d, ds, 0, 0, 0, s, ss, NULL); return 0; }
    gfx_resolve(x->g, d->t, sub_mip(d, ds), sub_layer(d, ds), s->t, sub_mip(s, ss), sub_layer(s, ss), f && f->vk ? f->vk : d->f->vk); return 0;
}
F(c_Nop) { (void)c; return 0; }
F(c_BadCall) { (void)c; return DXGI_ERROR_INVALID_CALL; }
F(c_Flush) { Cx *x = cx_of(c); if (x->deferred) return 0; if (x->asked) { x->asked = false; gfx_flush(x->g); } else gfx_flush_soft(x->g); return 0; } // còn truy vấn chờ thì nộp thật: chương trình có thể hỏi bằng DONOTFLUSH mãi
F(c_Flush1) { // kiểu ngữ cảnh, sự kiện bật khi GPU xong
    Cx *x = cx_of(c); if (x->deferred) return 0;
    if (!arg(c, 2)) return c_Flush(c);
    Fen *f = fence_new(x->o.dev, 0, 0); if (!f) { gfx_finish(x->g); signal_handle(arg(c, 2)); return 0; }
    fence_signal(x, f, 1); pthread_mutex_lock(&f->mu); if (f->value >= 1 || fence_event(f, 1, arg(c, 2))) signal_handle(arg(c, 2)); pthread_mutex_unlock(&f->mu); ob_rel(f); return 0;
}
F(c_GetProt) { if (P(u32, 1)) *P(u32, 1) = 0; return 0; }
F(c_GetType) { return cx_of(c)->deferred; }
F(c_GetFlags) { return cx_of(c)->flags; }

// ======== ngữ cảnh ghi sau ========
F(c_Finish) {
    Cx *x = cx_of(c); void **out = P(void *, 2); if (out) *out = NULL;
    if (!x->deferred) return DXGI_ERROR_INVALID_CALL;
    if (!part_end(x)) return E_OUTOFMEMORY;
    Lst *o = x->build; x->build = NULL;
    if (U32(1)) cx_dirty_all(x); else clear_state(x);
    if (!out) { ob_rel(o); return D3D_OK; }
    return give(out, o);
}
static void list_play(Cx *x, Lst *l) {
    if (x->deferred) { // danh sách trong danh sách: giữ con sống cùng cha
        Lst *b = list_of(x); Ob **t = b ? realloc(b->kid, (size_t)(b->nkid + 1) * sizeof *t) : NULL; if (!t) return;
        b->kid = t; t[b->nkid++] = &l->o; ob_hold(l);
    }
    for (int k = 0; k < l->n; k++) {
        const Part *p = &l->p[k]; if (x->deferred) part_to(x, p->pred, p->val); else if (p->pred && pred_hit(x, p->pred, p->val)) continue;
        gfx_play(x->g, p->l);
    }
}
F(c_Execute) { Cx *x = cx_of(c); if (x->scene) x->scene->frame.error = "danh sách ghi sau"; Lst *l = P(Lst, 1); if (!l || l->o.kind != K_LIST) return 0; if (!(x->s.pred && !x->deferred && skipped(x))) list_play(x, l); if (U32(2)) cx_dirty_all(x); else clear_state(x); return 0; }
F(l_GetFlags) { return P(Lst, 0)->flags; }
static Cx *make_ctx(Dv *d, bool deferred, u32 flags) {
    Cx *x = ob_new(d, sizeof *x, K_CTX, deferred); if (!x) return NULL;
    x->mt = (Sub){ vt_mt, &x->o }; x->note = (Sub){ vt_note, &x->o }; x->deferred = deferred; x->flags = flags; st_default(&x->s);
    if (!(x->g = deferred ? gfx_deferred(d->d) : gfx_new(d->d))) { ob_rel(x); return NULL; }
    if (!deferred && !d->d10 && scene_enabled()) x->scene = calloc(1,sizeof *x->scene);
    if (!deferred && !d->d10 && !x->scene && opt_on(OPT_GPU_THREAD)) draw_open(x);
    x->o.vt = vt_ctx[d->prot && !deferred]; cx_dirty_all(x); return x;
}
F(d_CreateDeferred) { void **out = P(void *, 2); if (out) *out = NULL; if (U32(1)) return E_INVALIDARG; if (dv_of(c)->flags & 1) return DXGI_ERROR_INVALID_CALL; if (!out) return D3D_FALSE; return (*out = make_ctx(dv_of(c), true, 0)) ? D3D_OK : E_OUTOFMEMORY; }
F(d_GetImmediate) { Dv *d = dv_of(c); if (P(void *, 1)) { ob_add(d->imm); *P(void *, 1) = d->imm; } return 0; }

// ======== thiết bị ========
F(d_OpenShared) { void **o = P(void *, 3); if (!o) return E_INVALIDARG; *o = NULL; const Guid *iid = P(Guid, 2);
    Ob *source = iid ? share_find(arg(c, 1), NULL) : NULL;
    bool found = source != NULL;
    u32 hr = !iid ? E_INVALIDARG : source ? share_open(dv_of(c), source, iid, o) :
        shared11_import(dv_of(c), arg(c, 1), iid, o);
    if (!hr) found = true;
    gpu_trace(found ? "OpenShared" : "OpenSharedMiss", hr, arg(c, 1), iid ? iid->a : 0);
    return hr; }
F(d_OpenSharedName) { void **o = P(void *, 4); char b[96]; if (!o) return E_INVALIDARG; *o = NULL; if (!P(u16, 1) || !P(Guid, 3)) return E_INVALIDARG; w2a(P(u16, 1), -1, b, sizeof b); Ob *r = share_find(0, b); return r ? share_open(dv_of(c), r, P(Guid, 3), o) : 0x80070002u; }
static bool samples_ok(Dv *d, const DxFmt *f, u32 n) {
    if (!f || !n || n > 32 || n & (n - 1) || f->bw > 1) return false;
    if (n == 1) return true;
    bool ds = f->depth && f->depth == f->vk; VkFormat vf = f->vk; if (!vf) return false;
    VkPhysicalDeviceImageFormatInfo2 i = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_IMAGE_FORMAT_INFO_2, .format = vf, .type = VK_IMAGE_TYPE_2D, .tiling = VK_IMAGE_TILING_OPTIMAL, .usage = ds ? VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT : VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT };
    VkImageFormatProperties2 p = { .sType = VK_STRUCTURE_TYPE_IMAGE_FORMAT_PROPERTIES_2 };
    return d->d->vkGetPhysicalDeviceImageFormatProperties2(d->d->phys, &i, &p) == VK_SUCCESS && p.imageFormatProperties.sampleCounts & n;
}
static u32 ms_levels(const Dv *d, const Res *t) { return samples_ok((Dv *)d, t->f, t->samples); }
F(d_CheckMS) { u32 *q = P(u32, 3); if (!q) return E_INVALIDARG; *q = 0; const DxFmt *f = dx_format(U32(1)); if (!f || !U32(2) || U32(2) > 32) return !f && U32(2) - 1 < 32 ? E_INVALIDARG : E_FAIL; *q = samples_ok(dv_of(c), f, U32(2)); return D3D_OK; }
F(d_CheckMS1) { u32 *q = P(u32, 4); if (!q) return E_INVALIDARG; *q = 0; const DxFmt *f = dx_format(U32(1)); if (!f || !U32(2) || U32(2) > 32) return !f && U32(2) - 1 < 32 ? E_INVALIDARG : E_FAIL; *q = !(U32(3) & 1) && samples_ok(dv_of(c), f, U32(2)); return D3D_OK; }

enum { FS_BUFFER = 1, FS_VB = 2, FS_IB = 4, FS_SO = 8, FS_1D = 0x10, FS_2D = 0x20, FS_3D = 0x40, FS_CUBE = 0x80, FS_LOAD = 0x100, FS_SAMPLE = 0x200, FS_CMP = 0x400, FS_MIP = 0x1000, FS_AUTOGEN = 0x2000, FS_RT = 0x4000, FS_BLEND = 0x8000, FS_DS = 0x10000,
    FS_LOCK = 0x20000, FS_RESOLVE = 0x40000, FS_DISPLAY = 0x80000, FS_CAST = 0x100000, FS_MSRT = 0x200000, FS_MSLOAD = 0x400000, FS_GATHER = 0x800000, FS_BBCAST = 0x1000000, FS_UAV = 0x2000000, FS_GATHERCMP = 0x4000000 };
static u32 format_support(Dv *d, u32 fmt, u32 *two) {
    if (!fmt) { *two = 0; return FS_BUFFER | FS_LOCK; }
    if (planar(fmt)) { *two = 0; return FS_2D | FS_LOAD | FS_SAMPLE | FS_RT | FS_LOCK; } // mỗi lớp nhìn qua một view
    const DxFmt *f = dx_format(fmt); *two = 0; if (!f || !fmt) return 0;
    VkFormatProperties3 p3 = { .sType = VK_STRUCTURE_TYPE_FORMAT_PROPERTIES_3 }; VkFormatProperties2 p = { .sType = VK_STRUCTURE_TYPE_FORMAT_PROPERTIES_2, .pNext = &p3 };
    u32 s = 0; bool typeless = f->typeless == fmt;
    if (f->vk) {
        d->d->vkGetPhysicalDeviceFormatProperties2(d->d->phys, f->vk, &p); u64 o = p3.optimalTilingFeatures ? p3.optimalTilingFeatures : p.formatProperties.optimalTilingFeatures, b = p3.bufferFeatures ? p3.bufferFeatures : p.formatProperties.bufferFeatures;
        if (o & VK_FORMAT_FEATURE_2_SAMPLED_IMAGE_BIT || f->bw > 1) {
            s |= FS_2D | FS_CUBE | FS_MIP | FS_LOCK;
            if (f->typeless) s |= FS_CAST;
            if (f->bw == 1) s |= FS_1D;
            // R32 và R16 có thể dùng cho depth, nhưng dạng màu vẫn tạo được ảnh 3D.
            if (!f->depth || f->depth != f->vk) s |= FS_3D;
            if (!typeless) { s |= FS_LOAD; if (!f->kind) s |= FS_SAMPLE | FS_GATHER; }
        }
        if (!typeless && f->bw == 1) {
            if (o & VK_FORMAT_FEATURE_2_COLOR_ATTACHMENT_BIT && !(f->depth && f->depth == f->vk)) { s |= FS_RT; if (o & VK_FORMAT_FEATURE_2_COLOR_ATTACHMENT_BLEND_BIT) s |= FS_BLEND; if (s & FS_SAMPLE) s |= FS_AUTOGEN; if (samples_ok(d, f, 4)) { s |= FS_MSRT | FS_MSLOAD; if (!f->kind) s |= FS_RESOLVE; } }
            if (typed_uav11(fmt) && (o & VK_FORMAT_FEATURE_2_STORAGE_IMAGE_BIT)) {
                bool r32 = fmt >= 41 && fmt <= 43;
                bool read = d->d->f.shaderStorageImageReadWithoutFormat ?
                    (!p3.optimalTilingFeatures || (o & VK_FORMAT_FEATURE_2_STORAGE_READ_WITHOUT_FORMAT_BIT)) : r32;
                bool write = p3.optimalTilingFeatures ? (o & VK_FORMAT_FEATURE_2_STORAGE_WRITE_WITHOUT_FORMAT_BIT) != 0 :
                    d->d->f.shaderStorageImageWriteWithoutFormat;
                if (write) { s |= FS_UAV; *two |= 0x80u | (read ? 0x40u : 0u); }
            }
            if (fmt != 65 && fmt != 67 && fmt != 89 && f->vk != f->srgb) {
                if (b & VK_FORMAT_FEATURE_2_VERTEX_BUFFER_BIT) s |= FS_VB | FS_BUFFER;
                if (b & VK_FORMAT_FEATURE_2_UNIFORM_TEXEL_BUFFER_BIT) s |= FS_BUFFER;
            }
        }
    }
    if (fmt == 57 || fmt == 42) s |= FS_IB | FS_BUFFER;                                     // R16_UINT, R32_UINT
    if ((fmt >= 1 && fmt <= 8 && fmt != 1 && fmt != 5) || (fmt >= 16 && fmt <= 18) || (fmt >= 41 && fmt <= 43)) s |= FS_SO; // các dạng 32 bit ghi ra stream được
    if (fmt >= 41 && fmt <= 43 && (s & FS_UAV)) {
        // DXBC chọn signed/unsigned bằng opcode, không giới hạn theo dấu của view.
        if (fmt == 41) *two |= 8u;
        else if ((p3.optimalTilingFeatures ? p3.optimalTilingFeatures : p.formatProperties.optimalTilingFeatures)
                 & VK_FORMAT_FEATURE_2_STORAGE_IMAGE_ATOMIC_BIT)
            *two |= 0x3fu;
    }
    if (fmt == 40 || fmt == 55 || fmt == 45 || fmt == 20) { s &= ~(u32)(FS_UAV | FS_RT | FS_BLEND | FS_LOAD | FS_SAMPLE | FS_GATHER | FS_AUTOGEN | FS_3D | FS_RESOLVE | FS_VB | FS_BUFFER); s |= FS_DS | FS_2D | FS_1D | FS_CUBE | FS_MIP | FS_MSRT; *two = 0; }
    if (fmt == 41 || fmt == 56 || fmt == 46 || fmt == 21) s |= FS_CMP | FS_GATHERCMP;       // đọc bóng đổ
    if ((fmt == 21 || fmt == 22 || fmt == 46 || fmt == 47) && (s & FS_LOAD) && samples_ok(d, f, 4)) s |= FS_MSLOAD;
    if (fmt == 28 || fmt == 29 || fmt == 87 || fmt == 91 || fmt == 24) s |= FS_DISPLAY | FS_BBCAST;
    if (fmt == 10) s |= FS_DISPLAY;
    if (s & FS_RT && d->d->f.logicOp && f->kind == 2) *two |= 0x100;
    return s;
}
F(d_CheckFormat) { u32 *o = P(u32, 2), two; if (!o) return E_INVALIDARG; if (dv_of(c)->level < 0xb000 && U32(1) >= 94 && U32(1) <= 99) { *o = 0; return E_FAIL; } /* BC6H, BC7: từ 11_0 */ *o = format_support(dv_of(c), U32(1), &two); return *o ? D3D_OK : E_FAIL; }
F(d_CheckFeature) {
    Dv *d = dv_of(c); Dev *v = d->d; u32 f = U32(1), *o = P(u32, 2), n = U32(3);
    static const u8 want[] = { 8, 4, 8, 8, 4, 56, 4, 4, 8, 4, 16, 4, 4, 16, 32, 4, 8, 4, 4, 4, 8 };
    if (f >= sizeof(want)/sizeof(want[0]) || !o || n != want[f]) return E_INVALIDARG;
    if (f != 2 && f != 3) memset(o, 0, n);
    switch (f) {
    case 0: o[0] = 1; o[1] = 1; break;
    case 1: o[0] = v->f.shaderFloat64; break;
    case 2: { u32 two; o[1] = format_support(d, o[0], &two); return o[1] ? D3D_OK : E_FAIL; }
    case 3: { if (!o[0]) { o[1] = 0; return E_FAIL; } u32 two; u32 s = format_support(d, o[0], &two); o[1] = two; return s ? D3D_OK : E_FAIL; }
    case 4: o[0] = 1; break;
    case 5: // logic op, UAV-only, Discard, cờ chép, ClearView, chép chồng, sửa một phần CB, CB có độ lệch, NoOverwrite cho CB và SRV, RTV ép một mẫu, SAD4, double mở rộng, chia sẻ
        o[0] = !(d->caps.missing & CAP_LOGIC11);
        o[1] = uav_forced_samples11(d);
        o[2] = o[3] = o[4] = 1; o[5] = 0; o[6] = 1; o[7] = d->caps.cb_offset;
        // Dynamic buffer NO_OVERWRITE is implemented by map_res for both CBs and SRVs.
        o[8] = o[9] = 1; o[11] = d->level >= 0xb000; o[12] = v->f.shaderFloat64; break;
    case 6: { u32 t = v->props.vendorID; o[0] = t == 0x5143 || t == 0x13b5 || t == 0x1010; break; } // Adreno, Mali, PowerVR vẽ theo ô
    case 7: o[0] = 1; break;
    case 9: o[0] = 1; break;
    case 10: o[1] = v->f12.samplerFilterMinmax; o[2] = 1; break;
    case 11: o[0] = 1; break;
    case 13: o[0] = o[1] = o[2] = o[3] = 1; break;
    case 14: o[1] = v->f.shaderStorageImageReadWithoutFormat; o[7] = v->props.deviceType == VK_PHYSICAL_DEVICE_TYPE_INTEGRATED_GPU; break;
    case 15: o[0] = v->f12.shaderOutputLayer && v->f12.shaderOutputViewportIndex; break;
    case 16: o[0] = 32; o[1] = 40; break;
    case 20: break; // DISPLAYABLE: no scanout texture, shared tier 0 as in OPTIONS5.
    }
    return D3D_OK;
}
F(d_GetLevel) { return dv_of(c)->level; }
F(d_GetFlags) { return dv_of(c)->flags; }
F(d_Removed) { (void)c; return D3D_OK; }
F(d_SetExcept) { if (U32(1) & ~1u) return E_INVALIDARG; dv_of(c)->except = U32(1); return D3D_OK; }
F(d_GetExcept) { return dv_of(c)->except; }
F(d_GetTiling) { if (P(u32, 2)) *P(u32, 2) = 0; if (P(void, 3)) memset(P(void, 3), 0, 12); if (P(void, 4)) memset(P(void, 4), 0, 12); if (P(u32, 5)) *P(u32, 5) = 0; return 0; }
F(d_RegRemoved) {
    Dv *d = dv_of(c); u64 event = arg(c, 1); u32 *out = P(u32, 2);
    if (!event || !out) return DXGI_ERROR_INVALID_CALL;
    pthread_mutex_lock(&d->mu);
    for (Removal11 *r = d->removed; r; r = r->next) {
        if (r->event == event) { pthread_mutex_unlock(&d->mu); return DXGI_ERROR_INVALID_CALL; }
    }
    Removal11 *n = malloc(sizeof *n);
    if (!n) { pthread_mutex_unlock(&d->mu); return E_OUTOFMEMORY; }
    for (;;) {
        if (!++d->last_cookie) ++d->last_cookie;
        Removal11 *r = d->removed;
        while (r && r->cookie != d->last_cookie) r = r->next;
        if (!r) break;
    }
    *n = (Removal11){ d->removed, event, d->last_cookie };
    d->removed = n;
    *out = n->cookie;
    pthread_mutex_unlock(&d->mu);
    return D3D_OK;
}
F(d_UnregRemoved) {
    Dv *d = dv_of(c); u32 cookie = U32(1);
    pthread_mutex_lock(&d->mu);
    Removal11 **p = &d->removed;
    while (*p && (*p)->cookie != cookie) p = &(*p)->next;
    if (*p) { Removal11 *r = *p; *p = r->next; free(r); }
    pthread_mutex_unlock(&d->mu);
    return 0;
}
F(d_CreateLinkage) { void **o = P(void *, 1); if (!o) return E_INVALIDARG; return (*o = ob_new(dv_of(c), sizeof(Link), K_LINK, 0)) ? D3D_OK : E_OUTOFMEMORY; }
F(d10_SetText) { (void)c; return 0; }
F(d10_GetText) { if (P(u32, 1)) *P(u32, 1) = 0; if (P(u32, 2)) *P(u32, 2) = 0; return 0; }

// ======== giao diện phụ: khóa nhiều luồng, đánh dấu, DXGI ========
#define LOCK_MU(d) pthread_mutex_lock(&(d)->ctx_mu)
F(m_Enter) { LOCK_MU(P(Sub, 0)->own->dev); return 0; }
F(m_Leave) { pthread_mutex_unlock(&P(Sub, 0)->own->dev->ctx_mu); return 0; }
F(m_SetProt) { Dv *d = P(Sub, 0)->own->dev; bool was = d->prot; d->prot = U32(1) != 0; if (d->imm) d->imm->o.vt = vt_ctx[d->prot]; if (d->d10) d->o.vt = vt_dev[1][d->prot]; return was; }
F(m_GetProt) { return P(Sub, 0)->own->dev->prot; }
F(n_Event) { (void)c; return (u64)(u32)-1; } // không có công cụ nào đang nghe
F(n_Zero) { (void)c; return 0; }
F(s_SetPrivateData) { return priv_set(P(Sub, 0)->own, P(Guid, 1), U32(2), P(void, 3), false, 0); }
F(s_SetPrivateDataInterface) { u64 u = arg(c, 2); return priv_set(P(Sub, 0)->own, P(Guid, 1), 8, u ? &u : NULL, u != 0, 0); }
F(s_GetPrivateData) { return priv_get(P(Sub, 0)->own, P(Guid, 1), P(u32, 2), P(void, 3), false); }
F(s_GetDevice) { return P(void, 2) ? ob_qi(&P(Sub, 0)->own->dev->o, P(Guid, 1), P(void *, 2)) : E_POINTER; }
F(s_GetParent) { return s_GetDevice(c); }
F(sf_GetDesc) { Res *r = (Res *)P(Sub, 0)->own; u32 *d = P(u32, 1); d[0] = r->w; d[1] = r->h; d[2] = r->fmt; d[3] = r->samples; d[4] = r->quality; return 0; }
F(sf_Map) { // DXGI_MAPPED_RECT { int Pitch; BYTE *pBits; }, cờ 1 đọc, 2 ghi, 4 discard
    Res *r = (Res *)P(Sub, 0)->own; u32 f = U32(2); u64 *o = P(u64, 1); Mapped m;
    u32 e = map_res(r->o.dev->imm, r, 0, f & 4 ? 4 : (f & 3) == 3 ? 3 : f & 2 ? 2 : 1, 0, &m); if (o) { o[0] = m.row; o[1] = m.p; } return e;
}
F(sf_Unmap) { Res *r = (Res *)P(Sub, 0)->own; unmap_res(r->o.dev->imm, r, 0); return 0; }
F(sf_GetDC) { if (P(void *, 2)) *P(void *, 2) = NULL; return DXGI_ERROR_INVALID_CALL; }
F(sf_ReleaseDC) { (void)c; return DXGI_ERROR_INVALID_CALL; }
F(sf_GetResource) { u32 r = P(void, 2) ? ob_qi(P(Sub, 0)->own, P(Guid, 1), P(void *, 2)) : E_POINTER; if (P(u32, 3)) *P(u32, 3) = 0; return r; }
F(rs_SharedHandle) { // handle kiểu cũ: một số, sống cùng tài nguyên, không CloseHandle
    static _Atomic u32 next; u64 *o = P(u64, 1); Res *r = (Res *)P(Sub, 0)->own; if (!o) return E_INVALIDARG; *o = 0; if (!(r->misc & (M_SHARED | M_KEYED)) || r->misc & M_NT) return E_INVALIDARG;
    if (r->from) r = r->from;
    static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER; // không khóa thiết bị của bản gốc: nó có thể đã hủy
    pthread_mutex_lock(&mu); u32 e = D3D_OK; if (!r->share) { u64 h = 0x40000002u + (atomic_fetch_add(&next, 1) << 6); if (share_put(h, &r->o, NULL, NULL)) r->share = h; else e = E_OUTOFMEMORY; } *o = r->share; pthread_mutex_unlock(&mu); return e;
}
F(rs_GetUsage) { Res *r = (Res *)P(Sub, 0)->own; if (P(u32, 1)) *P(u32, 1) = (r->bind & B_SRV ? 0x10u : 0u) | (r->bind & B_RT ? 0x20u : 0u) | (r->bind & B_UAV ? 0x400u : 0u) | (r->misc & (M_SHARED | M_KEYED) ? 0x80u : 0u); return 0; }
F(rs_SetEvict) { ((Res *)P(Sub, 0)->own)->evict = U32(1); return 0; }
F(rs_GetEvict) { if (P(u32, 1)) *P(u32, 1) = ((Res *)P(Sub, 0)->own)->evict; return 0; }
F(rs_SubSurface) { if (P(void *, 2)) *P(void *, 2) = NULL; return E_NOTIMPL; }
F(rs_CreateShared) {
    u64 *o = P(u64, 4); Res *r = (Res *)P(Sub, 0)->own;
    if (!o) return E_INVALIDARG;
    *o = 0;
    if (!(r->misc & M_NT)) return E_INVALIDARG;
    if (r->from) r = r->from;
    if (!r->share) r->share = 1;
    if (U32(2) == 0x80000001u && r->key && r->o.kind == K_TEX2 &&
        r->mips == 1 && r->samples == 1 && r->layers == 1 && r->usage == U_DEFAULT &&
        r->misc == (M_NT | M_KEYED) && shared11_desc(r->w, r->h, r->fmt, r->bind)) {
        u32 hr = shared11_export(r, P(u16, 3), o);
        gpu_trace("ExportShared11", hr, *o, r->fmt);
        return hr;
    }
    return share_new(&r->o, P(u16, 3), o);
}

// ID3D11VideoDevice: có mặt để chương trình hỏi được, và trả lời thật là không có bộ giải mã nào bằng GPU
F(vd_None3) { if (P(void *, 3)) *P(void *, 3) = NULL; return DXGI_ERROR_UNSUPPORTED; }
F(vd_None2) { if (P(void *, 2)) *P(void *, 2) = NULL; return DXGI_ERROR_UNSUPPORTED; }
F(vd_None4) { if (P(void *, 4)) *P(void *, 4) = NULL; return DXGI_ERROR_UNSUPPORTED; }
F(vd_Zero) { (void)c; return 0; }
F(vd_Bad) { (void)c; return E_INVALIDARG; }
F(vd_Format) { if (!P(u32, 3)) return E_INVALIDARG; *P(u32, 3) = 0; return D3D_OK; }
F(vd_Configs) { if (!P(u32, 2)) return E_INVALIDARG; *P(u32, 2) = 0; return D3D_OK; }
F(vd_Caps) { if (!P(void, 3)) return E_INVALIDARG; memset(P(void, 3), 0, 24); return DXGI_ERROR_UNSUPPORTED; }

// ======== bảng hàm, đúng thứ tự trong SDK ========
static const ApiFn vf_video[] = { s_qi, s_addref, s_release, vd_None3, vd_None3, vd_None2, vd_None4, vd_None4, vd_None4, vd_None4, vd_None2, vd_Zero, vd_Bad, vd_Format, vd_Configs, vd_Bad, vd_Caps, vd_Bad, s_SetPrivateData, s_SetPrivateDataInterface };
static const ApiFn vf_km[] = { s_qi, s_addref, s_release, s_SetPrivateData, s_SetPrivateDataInterface, s_GetPrivateData, s_GetParent, s_GetDevice, km_Acquire, km_Release };
static const ApiFn vf_buf[] = { o_qi, o_addref, o_release, o_GetDevice, o_GetPrivateData, o_SetPrivateData, o_SetPrivateDataInterface, r_GetType, r_SetEviction, r_GetEviction, b_GetDesc };
static const ApiFn vf_t1[] = { o_qi, o_addref, o_release, o_GetDevice, o_GetPrivateData, o_SetPrivateData, o_SetPrivateDataInterface, r_GetType, r_SetEviction, r_GetEviction, t1_GetDesc };
static const ApiFn vf_t2[] = { o_qi, o_addref, o_release, o_GetDevice, o_GetPrivateData, o_SetPrivateData, o_SetPrivateDataInterface, r_GetType, r_SetEviction, r_GetEviction, t2_GetDesc, t2_GetDesc1 };
static const ApiFn vf_t3[] = { o_qi, o_addref, o_release, o_GetDevice, o_GetPrivateData, o_SetPrivateData, o_SetPrivateDataInterface, r_GetType, r_SetEviction, r_GetEviction, t3_GetDesc, t3_GetDesc1 };
static const ApiFn vf_view[] = { o_qi, o_addref, o_release, o_GetDevice, o_GetPrivateData, o_SetPrivateData, o_SetPrivateDataInterface, v_GetResource, v_GetDesc, v_GetDesc1 };
static const ApiFn vf_dsv[] = { o_qi, o_addref, o_release, o_GetDevice, o_GetPrivateData, o_SetPrivateData, o_SetPrivateDataInterface, v_GetResource, v_GetDesc };
static const ApiFn vf_child[] = { o_qi, o_addref, o_release, o_GetDevice, o_GetPrivateData, o_SetPrivateData, o_SetPrivateDataInterface };
static const ApiFn vf_blend[] = { o_qi, o_addref, o_release, o_GetDevice, o_GetPrivateData, o_SetPrivateData, o_SetPrivateDataInterface, st_blend, st_blend1 };
static const ApiFn vf_depth[] = { o_qi, o_addref, o_release, o_GetDevice, o_GetPrivateData, o_SetPrivateData, o_SetPrivateDataInterface, st_depth };
static const ApiFn vf_raster[] = { o_qi, o_addref, o_release, o_GetDevice, o_GetPrivateData, o_SetPrivateData, o_SetPrivateDataInterface, st_raster, st_raster1, st_raster2 };
static const ApiFn vf_samp[] = { o_qi, o_addref, o_release, o_GetDevice, o_GetPrivateData, o_SetPrivateData, o_SetPrivateDataInterface, st_samp };
static const ApiFn vf_query[] = { o_qi, o_addref, o_release, o_GetDevice, o_GetPrivateData, o_SetPrivateData, o_SetPrivateDataInterface, q_GetDataSize, q_GetDesc, q_GetDesc1 };
static const ApiFn vf_list[] = { o_qi, o_addref, o_release, o_GetDevice, o_GetPrivateData, o_SetPrivateData, o_SetPrivateDataInterface, l_GetFlags };
static const ApiFn vf_instance[]={o_qi,o_addref,o_release,o_GetDevice,o_GetPrivateData,o_SetPrivateData,o_SetPrivateDataInterface,ci_link,ci_desc,ci_name,ci_type};
static const ApiFn vf_link[] = { o_qi, o_addref, o_release, o_GetDevice, o_GetPrivateData, o_SetPrivateData, o_SetPrivateDataInterface, link_Get, link_Create };
static const ApiFn vf_fence[] = { o_qi, o_addref, o_release, o_GetDevice, o_GetPrivateData, o_SetPrivateData, o_SetPrivateDataInterface, f_CreateShared, f_GetCompleted, f_SetEvent };
static const ApiFn vf10_buf[] = {
    o_qi, o_addref, o_release, o_GetDevice, o_GetPrivateData, o_SetPrivateData, o_SetPrivateDataInterface, r_GetType, r_SetEviction, r_GetEviction, b10_Map, b10_Unmap, b_GetDesc,
};
static const ApiFn vf10_t1[] = {
    o_qi, o_addref, o_release, o_GetDevice, o_GetPrivateData, o_SetPrivateData, o_SetPrivateDataInterface, r_GetType, r_SetEviction, r_GetEviction, t110_Map, t10_Unmap, t1_GetDesc,
};
static const ApiFn vf10_t2[] = {
    o_qi, o_addref, o_release, o_GetDevice, o_GetPrivateData, o_SetPrivateData, o_SetPrivateDataInterface, r_GetType, r_SetEviction, r_GetEviction, t210_Map, t10_Unmap, t2_GetDesc,
};
static const ApiFn vf10_t3[] = {
    o_qi, o_addref, o_release, o_GetDevice, o_GetPrivateData, o_SetPrivateData, o_SetPrivateDataInterface, r_GetType, r_SetEviction, r_GetEviction, t310_Map, t10_Unmap, t3_GetDesc,
};
static const ApiFn vf10_srv[] = { o_qi, o_addref, o_release, o_GetDevice, o_GetPrivateData, o_SetPrivateData, o_SetPrivateDataInterface, v_GetResource, v_GetDesc, v_GetDesc };
static const ApiFn vf10_dsv[] = { o_qi, o_addref, o_release, o_GetDevice, o_GetPrivateData, o_SetPrivateData, o_SetPrivateDataInterface, v_GetResource, v10_GetDsvDesc };
static const ApiFn vf10_blend[] = { o_qi, o_addref, o_release, o_GetDevice, o_GetPrivateData, o_SetPrivateData, o_SetPrivateDataInterface, st10_blend, st_blend };
static const ApiFn vf10_query[] = { o_qi, o_addref, o_release, o_GetDevice, o_GetPrivateData, o_SetPrivateData, o_SetPrivateDataInterface, q10_Begin, q10_End, q10_GetData, q_GetDataSize, q_GetDesc };
static const ApiFn vf_dev[] = {
    o_qi, o_addref, o_release, d_CreateBuffer, d_CreateTexture1D, d_CreateTexture2D, d_CreateTexture3D, d_CreateSRV, d_CreateUAV, d_CreateRTV, d_CreateDSV, d_CreateInputLayout, d_CreateVS, d_CreateGS,
    d_CreateGSSO, d_CreatePS, d_CreateHS, d_CreateDS, d_CreateCS, d_CreateLinkage, d_CreateBlend, d_CreateDepth, d_CreateRaster, d_CreateSampler, d_CreateQuery, d_CreatePredicate, d_CreateCounter,
    d_CreateDeferred, d_OpenShared, d_CheckFormat, d_CheckMS, d_CheckCounterInfo, d_CheckCounter, d_CheckFeature, o_GetPrivateData, o_SetPrivateData, o_SetPrivateDataInterface, d_GetLevel, d_GetFlags,
    d_Removed, d_GetImmediate, d_SetExcept, d_GetExcept, d_GetImmediate, d_CreateDeferred, d_CreateBlend1, d_CreateRaster1, d_CreateCState, d_OpenShared, d_OpenSharedName, d_GetImmediate, d_CreateDeferred,
    d_GetTiling, d_CheckMS1, d_CreateTexture2D1, d_CreateTexture3D1, d_CreateRaster2, d_CreateSRV1, d_CreateUAV1, d_CreateRTV1, d_CreateQuery1, d_GetImmediate, d_CreateDeferred, d_WriteSub, d_ReadSub, d_RegRemoved,
    d_UnregRemoved, d_OpenShared, d_CreateFence,
};
static const ApiFn vf_mt[] = { s_qi, s_addref, s_release, m_Enter, m_Leave, m_SetProt, m_GetProt };
static const ApiFn vf_note[] = { s_qi, s_addref, s_release, n_Event, n_Event, n_Zero, n_Zero };
static const ApiFn vf_surf[] = {
    s_qi, s_addref, s_release, s_SetPrivateData, s_SetPrivateDataInterface, s_GetPrivateData, s_GetParent, s_GetDevice, sf_GetDesc, sf_Map, sf_Unmap, sf_GetDC, sf_ReleaseDC, sf_GetResource,
};
static const ApiFn vf_dxres[] = {
    s_qi, s_addref, s_release, s_SetPrivateData, s_SetPrivateDataInterface, s_GetPrivateData, s_GetParent, s_GetDevice, rs_SharedHandle, rs_GetUsage, rs_SetEvict, rs_GetEvict, rs_SubSurface, rs_CreateShared,
};
// Bản có khóa dùng khi SetMultithreadProtected(TRUE), và mặc định ở D3D10. Bản thường không tốn gì.
#define CTX_FNS \
    X(o_qi) X(o_addref) X(o_release) X(o_GetDevice) X(o_GetPrivateData) X(o_SetPrivateData) X(o_SetPrivateDataInterface) X(c_VSSetCB) X(c_PSSetSRV) \
    X(c_PSSet) X(c_PSSetSamp) X(c_VSSet) X(c_DrawIndexed) X(c_Draw) X(c_Map) X(c_Unmap) X(c_PSSetCB) X(c_IASetInputLayout) \
    X(c_IASetVB) X(c_IASetIB) X(c_DrawIndexedInst) X(c_DrawInst) X(c_GSSetCB) X(c_GSSet) X(c_IASetTopo) X(c_VSSetSRV) X(c_VSSetSamp) \
    X(c_Begin) X(c_End) X(c_GetData) X(c_SetPred) X(c_GSSetSRV) X(c_GSSetSamp) X(c_OMSetRT) X(c_OMSetRTUAV) X(c_OMSetBlend) \
    X(c_OMSetDepth) X(c_SOSet) X(c_DrawAuto) X(c_DrawIndexedInd) X(c_DrawInd) X(c_Dispatch) X(c_DispatchInd) X(c_RSSetState) X(c_RSSetVP) \
    X(c_RSSetSc) X(c_CopyRegion) X(c_CopyResource) X(c_Update) X(c_CopyCount) X(c_ClearRTV) X(c_ClearUAVu) X(c_ClearUAVf) X(c_ClearDSV) \
    X(c_GenMips) X(c_SetMinLOD) X(c_GetMinLOD) X(c_Resolve) X(c_Execute) X(c_HSSetSRV) X(c_HSSet) X(c_HSSetSamp) X(c_HSSetCB) \
    X(c_DSSetSRV) X(c_DSSet) X(c_DSSetSamp) X(c_DSSetCB) X(c_CSSetSRV) X(c_CSSetUAV) X(c_CSSet) X(c_CSSetSamp) X(c_CSSetCB) \
    X(c_VSGetCB) X(c_PSGetSRV) X(c_PSGet) X(c_PSGetSamp) X(c_VSGet) X(c_PSGetCB) X(c_IAGetInputLayout) X(c_IAGetVB) X(c_IAGetIB) \
    X(c_GSGetCB) X(c_GSGet) X(c_IAGetTopo) X(c_VSGetSRV) X(c_VSGetSamp) X(c_GetPred) X(c_GSGetSRV) X(c_GSGetSamp) X(c_OMGetRT) \
    X(c_OMGetRTUAV) X(c_OMGetBlend) X(c_OMGetDepth) X(c_SOGet) X(c_RSGetState) X(c_RSGetVP) X(c_RSGetSc) X(c_HSGetSRV) X(c_HSGet) \
    X(c_HSGetSamp) X(c_HSGetCB) X(c_DSGetSRV) X(c_DSGet) X(c_DSGetSamp) X(c_DSGetCB) X(c_CSGetSRV) X(c_CSGetUAV) X(c_CSGet) \
    X(c_CSGetSamp) X(c_CSGetCB) X(c_ClearState) X(c_Flush) X(c_GetType) X(c_GetFlags) X(c_Finish) X(c_CopyRegion) X(c_Update) \
    X(c_DiscardRes) X(c_DiscardView) X(c_VSSetCB1) X(c_HSSetCB1) X(c_DSSetCB1) X(c_GSSetCB1) X(c_PSSetCB1) X(c_CSSetCB1) X(c_VSGetCB1) \
    X(c_HSGetCB1) X(c_DSGetCB1) X(c_GSGetCB1) X(c_PSGetCB1) X(c_CSGetCB1) X(c_SwapState) X(c_ClearView) X(c_DiscardView1) X(c_BadCall) \
    X(c_BadCall) X(c_Nop) X(c_Nop) X(c_BadCall) X(c_Nop) X(c_Nop) X(c_Nop) X(c_Nop) X(c_Nop) \
    X(c_Flush1) X(c_Nop) X(c_GetProt) X(c_Signal) X(c_Wait)
#define D10_FNS \
    X(o_qi) X(o_addref) X(o_release) X(c_VSSetCB) X(c_PSSetSRV) X(c_PSSet) X(c_PSSetSamp) X(c_VSSet) X(c_DrawIndexed) \
    X(c_Draw) X(c_PSSetCB) X(c_IASetInputLayout) X(c_IASetVB) X(c_IASetIB) X(c_DrawIndexedInst) X(c_DrawInst) X(c_GSSetCB) X(c_GSSet) \
    X(c_IASetTopo) X(c_VSSetSRV) X(c_VSSetSamp) X(c_SetPred) X(c_GSSetSRV) X(c_GSSetSamp) X(c_OMSetRT) X(c_OMSetBlend) X(c_OMSetDepth) \
    X(c_SOSet) X(c_DrawAuto) X(c_RSSetState) X(c10_RSSetVP) X(c_RSSetSc) X(c_CopyRegion) X(c_CopyResource) X(c_Update) X(c_ClearRTV) \
    X(c_ClearDSV) X(c_GenMips) X(c_Resolve) X(c_VSGetCB) X(c_PSGetSRV) X(c10_PSGet) X(c_PSGetSamp) X(c10_VSGet) X(c_PSGetCB) \
    X(c_IAGetInputLayout) X(c_IAGetVB) X(c_IAGetIB) X(c_GSGetCB) X(c10_GSGet) X(c_IAGetTopo) X(c_VSGetSRV) X(c_VSGetSamp) X(c_GetPred) \
    X(c_GSGetSRV) X(c_GSGetSamp) X(c_OMGetRT) X(c_OMGetBlend) X(c_OMGetDepth) X(c10_SOGet) X(c_RSGetState) X(c10_RSGetVP) X(c_RSGetSc) \
    X(d_Removed) X(d_SetExcept) X(d_GetExcept) X(o_GetPrivateData) X(o_SetPrivateData) X(o_SetPrivateDataInterface) X(c_ClearState) X(c_Flush) X(d_CreateBuffer) \
    X(d_CreateTexture1D) X(d_CreateTexture2D) X(d_CreateTexture3D) X(d_CreateSRV) X(d_CreateRTV) X(d10_CreateDSV) X(d_CreateInputLayout) X(d10_CreateVS) X(d10_CreateGS) \
    X(d10_CreateGSSO) X(d10_CreatePS) X(d10_CreateBlend) X(d_CreateDepth) X(d_CreateRaster) X(d_CreateSampler) X(d_CreateQuery) X(d_CreatePredicate) X(d_CreateCounter) \
    X(d_CheckFormat) X(d_CheckMS) X(d_CheckCounterInfo) X(d_CheckCounter) X(d_GetFlags) X(d_OpenShared) X(d10_SetText) X(d10_GetText) X(d_CreateSRV) \
    X(d_CreateBlend) X(d_GetLevel)
static inline Dv *lock_dev(Cpu *c) { Dv *d = P(Ob, 0)->dev; pthread_mutex_lock(&d->ctx_mu); return d; }
#define X(f) static u64 L_##f(Cpu *c) { Dv *d = lock_dev(c); u64 r = f(c); pthread_mutex_unlock(&d->ctx_mu); return r; }
X(o_GetDevice) X(o_GetPrivateData) X(o_SetPrivateData) X(o_SetPrivateDataInterface) X(c_VSSetCB) X(c_PSSetSRV) X(c_PSSet) X(c_PSSetSamp) X(c_VSSet) X(c_DrawIndexed)
X(c_Draw) X(c_Map) X(c_Unmap) X(c_PSSetCB) X(c_IASetInputLayout) X(c_IASetVB) X(c_IASetIB) X(c_DrawIndexedInst) X(c_DrawInst) X(c_GSSetCB)
X(c_GSSet) X(c_IASetTopo) X(c_VSSetSRV) X(c_VSSetSamp) X(c_Begin) X(c_End) X(c_GetData) X(c_SetPred) X(c_GSSetSRV) X(c_GSSetSamp)
X(c_OMSetRT) X(c_OMSetRTUAV) X(c_OMSetBlend) X(c_OMSetDepth) X(c_SOSet) X(c_DrawAuto) X(c_DrawIndexedInd) X(c_DrawInd) X(c_Dispatch) X(c_DispatchInd)
X(c_RSSetState) X(c_RSSetVP) X(c_RSSetSc) X(c_CopyRegion) X(c_CopyResource) X(c_Update) X(c_CopyCount) X(c_ClearRTV) X(c_ClearUAVu) X(c_ClearUAVf)
X(c_ClearDSV) X(c_GenMips) X(c_SetMinLOD) X(c_GetMinLOD) X(c_Resolve) X(c_Execute) X(c_HSSetSRV) X(c_HSSet) X(c_HSSetSamp) X(c_HSSetCB)
X(c_DSSetSRV) X(c_DSSet) X(c_DSSetSamp) X(c_DSSetCB) X(c_CSSetSRV) X(c_CSSetUAV) X(c_CSSet) X(c_CSSetSamp) X(c_CSSetCB) X(c_VSGetCB)
X(c_PSGetSRV) X(c_PSGet) X(c_PSGetSamp) X(c_VSGet) X(c_PSGetCB) X(c_IAGetInputLayout) X(c_IAGetVB) X(c_IAGetIB) X(c_GSGetCB) X(c_GSGet)
X(c_IAGetTopo) X(c_VSGetSRV) X(c_VSGetSamp) X(c_GetPred) X(c_GSGetSRV) X(c_GSGetSamp) X(c_OMGetRT) X(c_OMGetRTUAV) X(c_OMGetBlend) X(c_OMGetDepth)
X(c_SOGet) X(c_RSGetState) X(c_RSGetVP) X(c_RSGetSc) X(c_HSGetSRV) X(c_HSGet) X(c_HSGetSamp) X(c_HSGetCB) X(c_DSGetSRV) X(c_DSGet)
X(c_DSGetSamp) X(c_DSGetCB) X(c_CSGetSRV) X(c_CSGetUAV) X(c_CSGet) X(c_CSGetSamp) X(c_CSGetCB) X(c_ClearState) X(c_Flush) X(c_GetType)
X(c_GetFlags) X(c_Finish) X(c_Nop) X(c_VSSetCB1) X(c_HSSetCB1) X(c_DSSetCB1) X(c_GSSetCB1) X(c_PSSetCB1) X(c_CSSetCB1) X(c_VSGetCB1)
X(c_HSGetCB1) X(c_DSGetCB1) X(c_GSGetCB1) X(c_PSGetCB1) X(c_CSGetCB1) X(c_SwapState) X(c_ClearView) X(c_BadCall) X(c_Flush1) X(c_GetProt)
X(c_DiscardRes) X(c_DiscardView) X(c_DiscardView1) X(c_Signal) X(c_Wait) X(c10_RSSetVP) X(c10_PSGet) X(c10_VSGet) X(c10_GSGet) X(c10_SOGet) X(c10_RSGetVP) X(d_Removed) X(d_SetExcept)
X(d_GetExcept) X(d_CreateBuffer) X(d_CreateTexture1D) X(d_CreateTexture2D) X(d_CreateTexture3D) X(d_CreateSRV) X(d_CreateRTV) X(d10_CreateDSV) X(d_CreateInputLayout) X(d10_CreateVS)
X(d10_CreateGS) X(d10_CreateGSSO) X(d10_CreatePS) X(d10_CreateBlend) X(d_CreateDepth) X(d_CreateRaster) X(d_CreateSampler) X(d_CreateQuery) X(d_CreatePredicate) X(d_CreateCounter)
X(d_CheckFormat) X(d_CheckMS) X(d_CheckCounterInfo) X(d_CheckCounter) X(d_GetFlags) X(d_OpenShared) X(d10_SetText) X(d10_GetText) X(d_CreateBlend) X(d_GetLevel)
#undef X
#define L_o_qi o_qi
#define L_o_addref o_addref
#define L_o_release o_release // thả lượt cuối thì khóa cũng mất, nên ba hàm này không khóa
#define X(f) f,
static ApiFn vf_ctx[] = { CTX_FNS };
static const ApiFn vf10_dev[] = { D10_FNS };
#undef X
#define X(f) L_##f,
static ApiFn vf_ctx_l[] = { CTX_FNS };
static const ApiFn vf10_dev_l[] = { D10_FNS };
#undef X
#define TAB(name, t) com_vtable(name, t, (int)(sizeof t / sizeof *t))
// Chọn hàm một lần khi dựng bảng COM, giữ nguyên Draw khi tắt.
#define SCENE_DRAWS(X) X(c_Draw) X(c_DrawIndexed) X(c_DrawInst) X(c_DrawIndexedInst) \
    X(c_Map) X(c_Unmap) X(c_Begin) X(c_End) X(c_GetData) X(c_SetPred) X(c_OMSetRTUAV) \
    X(c_SOSet) X(c_DrawAuto) X(c_DrawIndexedInd) X(c_DrawInd) X(c_Dispatch) X(c_DispatchInd) \
    X(c_CopyRegion) X(c_CopyResource) X(c_Update) X(c_CopyCount) X(c_ClearRTV) X(c_ClearDSV) \
    X(c_ClearUAVu) X(c_ClearUAVf) X(c_GenMips) X(c_SetMinLOD) X(c_Resolve) X(c_Execute) \
    X(c_CSSetUAV) X(c_ClearState) X(c_Flush) X(c_Flush1) X(c_Finish) X(c_SwapState) \
    X(c_ClearView) X(c_DiscardRes) X(c_DiscardView) X(c_DiscardView1) X(c_Signal) X(c_Wait)
static bool scene_call11(Cpu *c, ApiFn fn) {
    Cx *x = raw_ctx(c);
    if (!x->scene) return false;
    if (fn == c_Execute) x->scene->counts.lists++;
    if (fn == c_Draw || fn == c_DrawIndexed || fn == c_DrawInst || fn == c_DrawIndexedInst) {
        scene_draw11(x,U32(1),U32(2),fn == c_Draw);
        if (fn == c_Draw && scene_delay11(x)) return true;
    }
    scene_flush11(x,false);
    return false;
}
#define X(f) static u64 trace_##f(Cpu *c) { \
    if (scene_call11(c,f)) return 0; \
    return f(c); \
} \
static u64 locked_trace_##f(Cpu *c) { \
    Dv *d = lock_dev(c); \
    u64 r = trace_##f(c); \
    pthread_mutex_unlock(&d->ctx_mu); \
    return r; \
}
SCENE_DRAWS(X)
#undef X
static void tables_make(void) {
    if (scene_enabled()) for (size_t i = 0; i < sizeof vf_ctx/sizeof *vf_ctx; i++) {
#define X(f) if (vf_ctx[i] == f) { vf_ctx[i] = trace_##f; vf_ctx_l[i] = locked_trace_##f; }
        SCENE_DRAWS(X)
#undef X
    }
#undef SCENE_DRAWS
    static const struct { u8 kind; const char *name; const ApiFn *f; int n; } k11[] = {
#define R(k, nm, t) { k, nm, t, sizeof t / sizeof *t }
        R(K_BUF, "ID3D11Buffer", vf_buf), R(K_TEX1, "ID3D11Texture1D", vf_t1), R(K_TEX2, "ID3D11Texture2D1", vf_t2), R(K_TEX3, "ID3D11Texture3D1", vf_t3), R(K_SRV, "ID3D11ShaderResourceView1", vf_view), R(K_UAV, "ID3D11UnorderedAccessView1", vf_view),
        R(K_RTV, "ID3D11RenderTargetView1", vf_view), R(K_DSV, "ID3D11DepthStencilView", vf_dsv), R(K_SHADER, "ID3D11Shader", vf_child), R(K_LAYOUT, "ID3D11InputLayout", vf_child), R(K_BLEND, "ID3D11BlendState1", vf_blend), R(K_DEPTH, "ID3D11DepthStencilState", vf_depth),
        R(K_RASTER, "ID3D11RasterizerState2", vf_raster), R(K_SAMP, "ID3D11SamplerState", vf_samp), R(K_QUERY, "ID3D11Query1", vf_query), R(K_PRED, "ID3D11Predicate", vf_query), R(K_LIST, "ID3D11CommandList", vf_list), R(K_LINK, "ID3D11ClassLinkage", vf_link), R(K_INSTANCE, "ID3D11ClassInstance", vf_instance),
        R(K_CSTATE, "ID3DDeviceContextState", vf_child), R(K_FENCE, "ID3D11Fence", vf_fence),
    }, k10[] = {
        R(K_BUF, "ID3D10Buffer", vf10_buf), R(K_TEX1, "ID3D10Texture1D", vf10_t1), R(K_TEX2, "ID3D10Texture2D", vf10_t2), R(K_TEX3, "ID3D10Texture3D", vf10_t3), R(K_SRV, "ID3D10ShaderResourceView1", vf10_srv), R(K_RTV, "ID3D10RenderTargetView", vf_dsv),
        R(K_DSV, "ID3D10DepthStencilView", vf10_dsv), R(K_BLEND, "ID3D10BlendState1", vf10_blend), R(K_QUERY, "ID3D10Query", vf10_query), R(K_PRED, "ID3D10Predicate", vf10_query),
#undef R
    };
    for (int d = 0; d < 2; d++) for (size_t k = 0; k < sizeof k11 / sizeof *k11; k++) for (int s = 0; s < 6; s++) vtables[d][k11[k].kind][s] = com_vtable(k11[k].name, k11[k].f, k11[k].n);
    for (size_t k = 0; k < sizeof k10 / sizeof *k10; k++) vtables[1][k10[k].kind][0] = com_vtable(k10[k].name, k10[k].f, k10[k].n);
    vt_dev[0][0] = vt_dev[0][1] = TAB("ID3D11Device5", vf_dev); vt_dev[1][0] = TAB("ID3D10Device1", vf10_dev); vt_dev[1][1] = TAB("ID3D10Device1", vf10_dev_l);
    vt_ctx[0] = TAB("ID3D11DeviceContext4", vf_ctx); vt_ctx[1] = TAB("ID3D11DeviceContext4", vf_ctx_l);
    vt_mt = TAB("ID3D11Multithread", vf_mt); vt_note = TAB("ID3DUserDefinedAnnotation", vf_note); vt_surf = TAB("IDXGISurface2", vf_surf); vt_dxres = TAB("IDXGIResource1", vf_dxres); vt_km = TAB("IDXGIKeyedMutex", vf_km); vt_video = TAB("ID3D11VideoDevice", vf_video);
}
static void tables_init(void) { static pthread_once_t once = PTHREAD_ONCE_INIT; pthread_once(&once, tables_make); }

// ======== QueryInterface ========
static const struct { u8 kind, sub; bool d10; Guid id; } iids[] = {
    { K_BUF, ANY, false, { 0x1841e5c8, 0x16b0, 0x489b, { 0xbc, 0xc8, 0x44, 0xcf, 0xb0, 0xd5, 0xde, 0xae } } }, // ID3D11DeviceChild
    { K_BUF, ANY, false, { 0xdc8e63f3, 0xd12b, 0x4952, { 0xb4, 0x7b, 0x5e, 0x45, 0x02, 0x6a, 0x86, 0x2d } } }, // ID3D11Resource
    { K_BUF, ANY, false, { 0x48570b85, 0xd1ee, 0x4fcd, { 0xa2, 0x50, 0xeb, 0x35, 0x07, 0x22, 0xb0, 0x37 } } }, // ID3D11Buffer
    { K_TEX1, ANY, false, { 0x1841e5c8, 0x16b0, 0x489b, { 0xbc, 0xc8, 0x44, 0xcf, 0xb0, 0xd5, 0xde, 0xae } } }, // ID3D11DeviceChild
    { K_TEX1, ANY, false, { 0xdc8e63f3, 0xd12b, 0x4952, { 0xb4, 0x7b, 0x5e, 0x45, 0x02, 0x6a, 0x86, 0x2d } } }, // ID3D11Resource
    { K_TEX1, ANY, false, { 0xf8fb5c27, 0xc6b3, 0x4f75, { 0xa4, 0xc8, 0x43, 0x9a, 0xf2, 0xef, 0x56, 0x4c } } }, // ID3D11Texture1D
    { K_TEX2, ANY, false, { 0x1841e5c8, 0x16b0, 0x489b, { 0xbc, 0xc8, 0x44, 0xcf, 0xb0, 0xd5, 0xde, 0xae } } }, // ID3D11DeviceChild
    { K_TEX2, ANY, false, { 0xdc8e63f3, 0xd12b, 0x4952, { 0xb4, 0x7b, 0x5e, 0x45, 0x02, 0x6a, 0x86, 0x2d } } }, // ID3D11Resource
    { K_TEX2, ANY, false, { 0x6f15aaf2, 0xd208, 0x4e89, { 0x9a, 0xb4, 0x48, 0x95, 0x35, 0xd3, 0x4f, 0x9c } } }, // ID3D11Texture2D
    { K_TEX2, ANY, false, { 0x51218251, 0x1e33, 0x4617, { 0x9c, 0xcb, 0x4d, 0x3a, 0x43, 0x67, 0xe7, 0xbb } } }, // ID3D11Texture2D1
    { K_TEX3, ANY, false, { 0x1841e5c8, 0x16b0, 0x489b, { 0xbc, 0xc8, 0x44, 0xcf, 0xb0, 0xd5, 0xde, 0xae } } }, // ID3D11DeviceChild
    { K_TEX3, ANY, false, { 0xdc8e63f3, 0xd12b, 0x4952, { 0xb4, 0x7b, 0x5e, 0x45, 0x02, 0x6a, 0x86, 0x2d } } }, // ID3D11Resource
    { K_TEX3, ANY, false, { 0x037e866e, 0xf56d, 0x4357, { 0xa8, 0xaf, 0x9d, 0xab, 0xbe, 0x6e, 0x25, 0x0e } } }, // ID3D11Texture3D
    { K_TEX3, ANY, false, { 0x0c711683, 0x2853, 0x4846, { 0x9b, 0xb0, 0xf3, 0xe6, 0x06, 0x39, 0xe4, 0x6a } } }, // ID3D11Texture3D1
    { K_SRV, ANY, false, { 0x1841e5c8, 0x16b0, 0x489b, { 0xbc, 0xc8, 0x44, 0xcf, 0xb0, 0xd5, 0xde, 0xae } } }, // ID3D11DeviceChild
    { K_SRV, ANY, false, { 0x839d1216, 0xbb2e, 0x412b, { 0xb7, 0xf4, 0xa9, 0xdb, 0xeb, 0xe0, 0x8e, 0xd1 } } }, // ID3D11View
    { K_SRV, ANY, false, { 0xb0e06fe0, 0x8192, 0x4e1a, { 0xb1, 0xca, 0x36, 0xd7, 0x41, 0x47, 0x10, 0xb2 } } }, // ID3D11ShaderResourceView
    { K_SRV, ANY, false, { 0x91308b87, 0x9040, 0x411d, { 0x8c, 0x67, 0xc3, 0x92, 0x53, 0xce, 0x38, 0x02 } } }, // ID3D11ShaderResourceView1
    { K_RTV, ANY, false, { 0x1841e5c8, 0x16b0, 0x489b, { 0xbc, 0xc8, 0x44, 0xcf, 0xb0, 0xd5, 0xde, 0xae } } }, // ID3D11DeviceChild
    { K_RTV, ANY, false, { 0x839d1216, 0xbb2e, 0x412b, { 0xb7, 0xf4, 0xa9, 0xdb, 0xeb, 0xe0, 0x8e, 0xd1 } } }, // ID3D11View
    { K_RTV, ANY, false, { 0xdfdba067, 0x0b8d, 0x4865, { 0x87, 0x5b, 0xd7, 0xb4, 0x51, 0x6c, 0xc1, 0x64 } } }, // ID3D11RenderTargetView
    { K_RTV, ANY, false, { 0xffbe2e23, 0xf011, 0x418a, { 0xac, 0x56, 0x5c, 0xee, 0xd7, 0xc5, 0xb9, 0x4b } } }, // ID3D11RenderTargetView1
    { K_DSV, ANY, false, { 0x1841e5c8, 0x16b0, 0x489b, { 0xbc, 0xc8, 0x44, 0xcf, 0xb0, 0xd5, 0xde, 0xae } } }, // ID3D11DeviceChild
    { K_DSV, ANY, false, { 0x839d1216, 0xbb2e, 0x412b, { 0xb7, 0xf4, 0xa9, 0xdb, 0xeb, 0xe0, 0x8e, 0xd1 } } }, // ID3D11View
    { K_DSV, ANY, false, { 0x9fdac92a, 0x1876, 0x48c3, { 0xaf, 0xad, 0x25, 0xb9, 0x4f, 0x84, 0xa9, 0xb6 } } }, // ID3D11DepthStencilView
    { K_UAV, ANY, false, { 0x1841e5c8, 0x16b0, 0x489b, { 0xbc, 0xc8, 0x44, 0xcf, 0xb0, 0xd5, 0xde, 0xae } } }, // ID3D11DeviceChild
    { K_UAV, ANY, false, { 0x839d1216, 0xbb2e, 0x412b, { 0xb7, 0xf4, 0xa9, 0xdb, 0xeb, 0xe0, 0x8e, 0xd1 } } }, // ID3D11View
    { K_UAV, ANY, false, { 0x28acf509, 0x7f5c, 0x48f6, { 0x86, 0x11, 0xf3, 0x16, 0x01, 0x0a, 0x63, 0x80 } } }, // ID3D11UnorderedAccessView
    { K_UAV, ANY, false, { 0x7b3b6153, 0xa886, 0x4544, { 0xab, 0x37, 0x65, 0x37, 0xc8, 0x50, 0x04, 0x03 } } }, // ID3D11UnorderedAccessView1
    { K_SHADER, SH_VS, false, { 0x1841e5c8, 0x16b0, 0x489b, { 0xbc, 0xc8, 0x44, 0xcf, 0xb0, 0xd5, 0xde, 0xae } } }, // ID3D11DeviceChild
    { K_SHADER, SH_VS, false, { 0x3b301d64, 0xd678, 0x4289, { 0x88, 0x97, 0x22, 0xf8, 0x92, 0x8b, 0x72, 0xf3 } } }, // ID3D11VertexShader
    { K_SHADER, SH_GS, false, { 0x1841e5c8, 0x16b0, 0x489b, { 0xbc, 0xc8, 0x44, 0xcf, 0xb0, 0xd5, 0xde, 0xae } } }, // ID3D11DeviceChild
    { K_SHADER, SH_GS, false, { 0x38325b96, 0xeffb, 0x4022, { 0xba, 0x02, 0x2e, 0x79, 0x5b, 0x70, 0x27, 0x5c } } }, // ID3D11GeometryShader
    { K_SHADER, SH_PS, false, { 0x1841e5c8, 0x16b0, 0x489b, { 0xbc, 0xc8, 0x44, 0xcf, 0xb0, 0xd5, 0xde, 0xae } } }, // ID3D11DeviceChild
    { K_SHADER, SH_PS, false, { 0xea82e40d, 0x51dc, 0x4f33, { 0x93, 0xd4, 0xdb, 0x7c, 0x91, 0x25, 0xae, 0x8c } } }, // ID3D11PixelShader
    { K_SHADER, SH_HS, false, { 0x1841e5c8, 0x16b0, 0x489b, { 0xbc, 0xc8, 0x44, 0xcf, 0xb0, 0xd5, 0xde, 0xae } } }, // ID3D11DeviceChild
    { K_SHADER, SH_HS, false, { 0x8e5c6061, 0x628a, 0x4c8e, { 0x82, 0x64, 0xbb, 0xe4, 0x5c, 0xb3, 0xd5, 0xdd } } }, // ID3D11HullShader
    { K_SHADER, SH_DS, false, { 0x1841e5c8, 0x16b0, 0x489b, { 0xbc, 0xc8, 0x44, 0xcf, 0xb0, 0xd5, 0xde, 0xae } } }, // ID3D11DeviceChild
    { K_SHADER, SH_DS, false, { 0xf582c508, 0x0f36, 0x490c, { 0x99, 0x77, 0x31, 0xee, 0xce, 0x26, 0x8c, 0xfa } } }, // ID3D11DomainShader
    { K_SHADER, SH_CS, false, { 0x1841e5c8, 0x16b0, 0x489b, { 0xbc, 0xc8, 0x44, 0xcf, 0xb0, 0xd5, 0xde, 0xae } } }, // ID3D11DeviceChild
    { K_SHADER, SH_CS, false, { 0x4f5b196e, 0xc2bd, 0x495e, { 0xbd, 0x01, 0x1f, 0xde, 0xd3, 0x8e, 0x49, 0x69 } } }, // ID3D11ComputeShader
    { K_LAYOUT, ANY, false, { 0x1841e5c8, 0x16b0, 0x489b, { 0xbc, 0xc8, 0x44, 0xcf, 0xb0, 0xd5, 0xde, 0xae } } }, // ID3D11DeviceChild
    { K_LAYOUT, ANY, false, { 0xe4819ddc, 0x4cf0, 0x4025, { 0xbd, 0x26, 0x5d, 0xe8, 0x2a, 0x3e, 0x07, 0xb7 } } }, // ID3D11InputLayout
    { K_BLEND, ANY, false, { 0x1841e5c8, 0x16b0, 0x489b, { 0xbc, 0xc8, 0x44, 0xcf, 0xb0, 0xd5, 0xde, 0xae } } }, // ID3D11DeviceChild
    { K_BLEND, ANY, false, { 0x75b68faa, 0x347d, 0x4159, { 0x8f, 0x45, 0xa0, 0x64, 0x0f, 0x01, 0xcd, 0x9a } } }, // ID3D11BlendState
    { K_BLEND, ANY, false, { 0xcc86fabe, 0xda55, 0x401d, { 0x85, 0xe7, 0xe3, 0xc9, 0xde, 0x28, 0x77, 0xe9 } } }, // ID3D11BlendState1
    { K_DEPTH, ANY, false, { 0x1841e5c8, 0x16b0, 0x489b, { 0xbc, 0xc8, 0x44, 0xcf, 0xb0, 0xd5, 0xde, 0xae } } }, // ID3D11DeviceChild
    { K_DEPTH, ANY, false, { 0x03823efb, 0x8d8f, 0x4e1c, { 0x9a, 0xa2, 0xf6, 0x4b, 0xb2, 0xcb, 0xfd, 0xf1 } } }, // ID3D11DepthStencilState
    { K_RASTER, ANY, false, { 0x1841e5c8, 0x16b0, 0x489b, { 0xbc, 0xc8, 0x44, 0xcf, 0xb0, 0xd5, 0xde, 0xae } } }, // ID3D11DeviceChild
    { K_RASTER, ANY, false, { 0x9bb4ab81, 0xab1a, 0x4d8f, { 0xb5, 0x06, 0xfc, 0x04, 0x20, 0x0b, 0x6e, 0xe7 } } }, // ID3D11RasterizerState
    { K_RASTER, ANY, false, { 0x1217d7a6, 0x5039, 0x418c, { 0xb0, 0x42, 0x9c, 0xbe, 0x25, 0x6a, 0xfd, 0x6e } } }, // ID3D11RasterizerState1
    { K_RASTER, ANY, false, { 0x6fbd02fb, 0x209f, 0x46c4, { 0xb0, 0x59, 0x2e, 0xd1, 0x55, 0x86, 0xa6, 0xac } } }, // ID3D11RasterizerState2
    { K_SAMP, ANY, false, { 0x1841e5c8, 0x16b0, 0x489b, { 0xbc, 0xc8, 0x44, 0xcf, 0xb0, 0xd5, 0xde, 0xae } } }, // ID3D11DeviceChild
    { K_SAMP, ANY, false, { 0xda6fea51, 0x564c, 0x4487, { 0x98, 0x10, 0xf0, 0xd0, 0xf9, 0xb4, 0xe3, 0xa5 } } }, // ID3D11SamplerState
    { K_QUERY, ANY, false, { 0x1841e5c8, 0x16b0, 0x489b, { 0xbc, 0xc8, 0x44, 0xcf, 0xb0, 0xd5, 0xde, 0xae } } }, // ID3D11DeviceChild
    { K_QUERY, ANY, false, { 0x4b35d0cd, 0x1e15, 0x4258, { 0x9c, 0x98, 0x1b, 0x13, 0x33, 0xf6, 0xdd, 0x3b } } }, // ID3D11Asynchronous
    { K_QUERY, ANY, false, { 0xd6c00747, 0x87b7, 0x425e, { 0xb8, 0x4d, 0x44, 0xd1, 0x08, 0x56, 0x0a, 0xfd } } }, // ID3D11Query
    { K_QUERY, ANY, false, { 0x631b4766, 0x36dc, 0x461d, { 0x8d, 0xb6, 0xc4, 0x7e, 0x13, 0xe6, 0x09, 0x16 } } }, // ID3D11Query1
    { K_PRED, ANY, false, { 0x1841e5c8, 0x16b0, 0x489b, { 0xbc, 0xc8, 0x44, 0xcf, 0xb0, 0xd5, 0xde, 0xae } } }, // ID3D11DeviceChild
    { K_PRED, ANY, false, { 0x4b35d0cd, 0x1e15, 0x4258, { 0x9c, 0x98, 0x1b, 0x13, 0x33, 0xf6, 0xdd, 0x3b } } }, // ID3D11Asynchronous
    { K_PRED, ANY, false, { 0xd6c00747, 0x87b7, 0x425e, { 0xb8, 0x4d, 0x44, 0xd1, 0x08, 0x56, 0x0a, 0xfd } } }, // ID3D11Query
    { K_PRED, ANY, false, { 0x9eb576dd, 0x9f77, 0x4d86, { 0x81, 0xaa, 0x8b, 0xab, 0x5f, 0xe4, 0x90, 0xe2 } } }, // ID3D11Predicate
    { K_PRED, ANY, false, { 0x631b4766, 0x36dc, 0x461d, { 0x8d, 0xb6, 0xc4, 0x7e, 0x13, 0xe6, 0x09, 0x16 } } }, // ID3D11Query1
    { K_LIST, ANY, false, { 0x1841e5c8, 0x16b0, 0x489b, { 0xbc, 0xc8, 0x44, 0xcf, 0xb0, 0xd5, 0xde, 0xae } } }, // ID3D11DeviceChild
    { K_LIST, ANY, false, { 0xa24bc4d1, 0x769e, 0x43f7, { 0x80, 0x13, 0x98, 0xff, 0x56, 0x6c, 0x18, 0xe2 } } }, // ID3D11CommandList
    { K_INSTANCE, ANY, false, { 0x1841e5c8,0x16b0,0x489b,{0xbc,0xc8,0x44,0xcf,0xb0,0xd5,0xde,0xae} } },
    { K_INSTANCE, ANY, false, { 0xa6cd7faa,0xb0b7,0x4a2f,{0x94,0x36,0x86,0x62,0xa6,0x57,0x97,0xcb} } },
    { K_LINK, ANY, false, { 0x1841e5c8, 0x16b0, 0x489b, { 0xbc, 0xc8, 0x44, 0xcf, 0xb0, 0xd5, 0xde, 0xae } } }, // ID3D11DeviceChild
    { K_LINK, ANY, false, { 0xddf57cba, 0x9543, 0x46e4, { 0xa1, 0x2b, 0xf2, 0x07, 0xa0, 0xfe, 0x7f, 0xed } } }, // ID3D11ClassLinkage
    { K_CSTATE, ANY, false, { 0x1841e5c8, 0x16b0, 0x489b, { 0xbc, 0xc8, 0x44, 0xcf, 0xb0, 0xd5, 0xde, 0xae } } }, // ID3D11DeviceChild
    { K_CSTATE, ANY, false, { 0x5c1e0d8a, 0x7c23, 0x48f9, { 0x8c, 0x59, 0xa9, 0x29, 0x58, 0xce, 0xff, 0x11 } } }, // ID3DDeviceContextState
    { K_FENCE, ANY, false, { 0x1841e5c8, 0x16b0, 0x489b, { 0xbc, 0xc8, 0x44, 0xcf, 0xb0, 0xd5, 0xde, 0xae } } }, // ID3D11DeviceChild
    { K_FENCE, ANY, false, { 0xaffde9d1, 0x1df7, 0x4bb7, { 0x8a, 0x34, 0x0f, 0x46, 0x25, 0x1d, 0xab, 0x80 } } }, // ID3D11Fence
    { K_CTX, ANY, false, { 0x1841e5c8, 0x16b0, 0x489b, { 0xbc, 0xc8, 0x44, 0xcf, 0xb0, 0xd5, 0xde, 0xae } } }, // ID3D11DeviceChild
    { K_CTX, ANY, false, { 0xc0bfa96c, 0xe089, 0x44fb, { 0x8e, 0xaf, 0x26, 0xf8, 0x79, 0x61, 0x90, 0xda } } }, // ID3D11DeviceContext
    { K_CTX, ANY, false, { 0xbb2c6faa, 0xb5fb, 0x4082, { 0x8e, 0x6b, 0x38, 0x8b, 0x8c, 0xfa, 0x90, 0xe1 } } }, // ID3D11DeviceContext1
    { K_CTX, ANY, false, { 0x420d5b32, 0xb90c, 0x4da4, { 0xbe, 0xf0, 0x35, 0x9f, 0x6a, 0x24, 0xa8, 0x3a } } }, // ID3D11DeviceContext2
    { K_CTX, ANY, false, { 0xb4e3c01d, 0xe79e, 0x4637, { 0x91, 0xb2, 0x51, 0x0e, 0x9f, 0x4c, 0x9b, 0x8f } } }, // ID3D11DeviceContext3
    { K_CTX, ANY, false, { 0x917600da, 0xf58c, 0x4c33, { 0x98, 0xd8, 0x3e, 0x15, 0xb3, 0x90, 0xfa, 0x24 } } }, // ID3D11DeviceContext4
    { K_DEV, ANY, false, { 0xdb6f6ddb, 0xac77, 0x4e88, { 0x82, 0x53, 0x81, 0x9d, 0xf9, 0xbb, 0xf1, 0x40 } } }, // ID3D11Device
    { K_DEV, ANY, false, { 0xa04bfb29, 0x08ef, 0x43d6, { 0xa4, 0x9c, 0xa9, 0xbd, 0xbd, 0xcb, 0xe6, 0x86 } } }, // ID3D11Device1
    { K_DEV, ANY, false, { 0x9d06dffa, 0xd1e5, 0x4d07, { 0x83, 0xa8, 0x1b, 0xb1, 0x23, 0xf2, 0xf8, 0x41 } } }, // ID3D11Device2
    { K_DEV, ANY, false, { 0xa05c8c37, 0xd2c6, 0x4732, { 0xb3, 0xa0, 0x9c, 0xe0, 0xb0, 0xdc, 0x9a, 0xe6 } } }, // ID3D11Device3
    { K_DEV, ANY, false, { 0x8992ab71, 0x02e6, 0x4b8d, { 0xba, 0x48, 0xb0, 0x56, 0xdc, 0xda, 0x42, 0xc4 } } }, // ID3D11Device4
    { K_DEV, ANY, false, { 0x8ffde202, 0xa0e7, 0x45df, { 0x9e, 0x01, 0xe8, 0x37, 0x80, 0x1b, 0x5e, 0xa0 } } }, // ID3D11Device5
    { K_BUF, ANY, true, { 0x9b7e4c00, 0x342c, 0x4106, { 0xa1, 0x9f, 0x4f, 0x27, 0x04, 0xf6, 0x89, 0xf0 } } }, // ID3D10DeviceChild
    { K_BUF, ANY, true, { 0x9b7e4c01, 0x342c, 0x4106, { 0xa1, 0x9f, 0x4f, 0x27, 0x04, 0xf6, 0x89, 0xf0 } } }, // ID3D10Resource
    { K_BUF, ANY, true, { 0x9b7e4c02, 0x342c, 0x4106, { 0xa1, 0x9f, 0x4f, 0x27, 0x04, 0xf6, 0x89, 0xf0 } } }, // ID3D10Buffer
    { K_TEX1, ANY, true, { 0x9b7e4c00, 0x342c, 0x4106, { 0xa1, 0x9f, 0x4f, 0x27, 0x04, 0xf6, 0x89, 0xf0 } } }, // ID3D10DeviceChild
    { K_TEX1, ANY, true, { 0x9b7e4c01, 0x342c, 0x4106, { 0xa1, 0x9f, 0x4f, 0x27, 0x04, 0xf6, 0x89, 0xf0 } } }, // ID3D10Resource
    { K_TEX1, ANY, true, { 0x9b7e4c03, 0x342c, 0x4106, { 0xa1, 0x9f, 0x4f, 0x27, 0x04, 0xf6, 0x89, 0xf0 } } }, // ID3D10Texture1D
    { K_TEX2, ANY, true, { 0x9b7e4c00, 0x342c, 0x4106, { 0xa1, 0x9f, 0x4f, 0x27, 0x04, 0xf6, 0x89, 0xf0 } } }, // ID3D10DeviceChild
    { K_TEX2, ANY, true, { 0x9b7e4c01, 0x342c, 0x4106, { 0xa1, 0x9f, 0x4f, 0x27, 0x04, 0xf6, 0x89, 0xf0 } } }, // ID3D10Resource
    { K_TEX2, ANY, true, { 0x9b7e4c04, 0x342c, 0x4106, { 0xa1, 0x9f, 0x4f, 0x27, 0x04, 0xf6, 0x89, 0xf0 } } }, // ID3D10Texture2D
    { K_TEX3, ANY, true, { 0x9b7e4c00, 0x342c, 0x4106, { 0xa1, 0x9f, 0x4f, 0x27, 0x04, 0xf6, 0x89, 0xf0 } } }, // ID3D10DeviceChild
    { K_TEX3, ANY, true, { 0x9b7e4c01, 0x342c, 0x4106, { 0xa1, 0x9f, 0x4f, 0x27, 0x04, 0xf6, 0x89, 0xf0 } } }, // ID3D10Resource
    { K_TEX3, ANY, true, { 0x9b7e4c05, 0x342c, 0x4106, { 0xa1, 0x9f, 0x4f, 0x27, 0x04, 0xf6, 0x89, 0xf0 } } }, // ID3D10Texture3D
    { K_SRV, ANY, true, { 0x9b7e4c00, 0x342c, 0x4106, { 0xa1, 0x9f, 0x4f, 0x27, 0x04, 0xf6, 0x89, 0xf0 } } }, // ID3D10DeviceChild
    { K_SRV, ANY, true, { 0xc902b03f, 0x60a7, 0x49ba, { 0x99, 0x36, 0x2a, 0x3a, 0xb3, 0x7a, 0x7e, 0x33 } } }, // ID3D10View
    { K_SRV, ANY, true, { 0x9b7e4c07, 0x342c, 0x4106, { 0xa1, 0x9f, 0x4f, 0x27, 0x04, 0xf6, 0x89, 0xf0 } } }, // ID3D10ShaderResourceView
    { K_SRV, ANY, true, { 0x9b7e4c87, 0x342c, 0x4106, { 0xa1, 0x9f, 0x4f, 0x27, 0x04, 0xf6, 0x89, 0xf0 } } }, // ID3D10ShaderResourceView1
    { K_RTV, ANY, true, { 0x9b7e4c00, 0x342c, 0x4106, { 0xa1, 0x9f, 0x4f, 0x27, 0x04, 0xf6, 0x89, 0xf0 } } }, // ID3D10DeviceChild
    { K_RTV, ANY, true, { 0xc902b03f, 0x60a7, 0x49ba, { 0x99, 0x36, 0x2a, 0x3a, 0xb3, 0x7a, 0x7e, 0x33 } } }, // ID3D10View
    { K_RTV, ANY, true, { 0x9b7e4c08, 0x342c, 0x4106, { 0xa1, 0x9f, 0x4f, 0x27, 0x04, 0xf6, 0x89, 0xf0 } } }, // ID3D10RenderTargetView
    { K_DSV, ANY, true, { 0x9b7e4c00, 0x342c, 0x4106, { 0xa1, 0x9f, 0x4f, 0x27, 0x04, 0xf6, 0x89, 0xf0 } } }, // ID3D10DeviceChild
    { K_DSV, ANY, true, { 0xc902b03f, 0x60a7, 0x49ba, { 0x99, 0x36, 0x2a, 0x3a, 0xb3, 0x7a, 0x7e, 0x33 } } }, // ID3D10View
    { K_DSV, ANY, true, { 0x9b7e4c09, 0x342c, 0x4106, { 0xa1, 0x9f, 0x4f, 0x27, 0x04, 0xf6, 0x89, 0xf0 } } }, // ID3D10DepthStencilView
    { K_SHADER, SH_VS, true, { 0x9b7e4c00, 0x342c, 0x4106, { 0xa1, 0x9f, 0x4f, 0x27, 0x04, 0xf6, 0x89, 0xf0 } } }, // ID3D10DeviceChild
    { K_SHADER, SH_VS, true, { 0x9b7e4c0a, 0x342c, 0x4106, { 0xa1, 0x9f, 0x4f, 0x27, 0x04, 0xf6, 0x89, 0xf0 } } }, // ID3D10VertexShader
    { K_SHADER, SH_GS, true, { 0x9b7e4c00, 0x342c, 0x4106, { 0xa1, 0x9f, 0x4f, 0x27, 0x04, 0xf6, 0x89, 0xf0 } } }, // ID3D10DeviceChild
    { K_SHADER, SH_GS, true, { 0x6316be88, 0x54cd, 0x4040, { 0xab, 0x44, 0x20, 0x46, 0x1b, 0xc8, 0x1f, 0x68 } } }, // ID3D10GeometryShader
    { K_SHADER, SH_PS, true, { 0x9b7e4c00, 0x342c, 0x4106, { 0xa1, 0x9f, 0x4f, 0x27, 0x04, 0xf6, 0x89, 0xf0 } } }, // ID3D10DeviceChild
    { K_SHADER, SH_PS, true, { 0x4968b601, 0x9d00, 0x4cde, { 0x83, 0x46, 0x8e, 0x7f, 0x67, 0x58, 0x19, 0xb6 } } }, // ID3D10PixelShader
    { K_LAYOUT, ANY, true, { 0x9b7e4c00, 0x342c, 0x4106, { 0xa1, 0x9f, 0x4f, 0x27, 0x04, 0xf6, 0x89, 0xf0 } } }, // ID3D10DeviceChild
    { K_LAYOUT, ANY, true, { 0x9b7e4c0b, 0x342c, 0x4106, { 0xa1, 0x9f, 0x4f, 0x27, 0x04, 0xf6, 0x89, 0xf0 } } }, // ID3D10InputLayout
    { K_BLEND, ANY, true, { 0x9b7e4c00, 0x342c, 0x4106, { 0xa1, 0x9f, 0x4f, 0x27, 0x04, 0xf6, 0x89, 0xf0 } } }, // ID3D10DeviceChild
    { K_BLEND, ANY, true, { 0xedad8d19, 0x8a35, 0x4d6d, { 0x85, 0x66, 0x2e, 0xa2, 0x76, 0xcd, 0xe1, 0x61 } } }, // ID3D10BlendState
    { K_BLEND, ANY, true, { 0xedad8d99, 0x8a35, 0x4d6d, { 0x85, 0x66, 0x2e, 0xa2, 0x76, 0xcd, 0xe1, 0x61 } } }, // ID3D10BlendState1
    { K_DEPTH, ANY, true, { 0x9b7e4c00, 0x342c, 0x4106, { 0xa1, 0x9f, 0x4f, 0x27, 0x04, 0xf6, 0x89, 0xf0 } } }, // ID3D10DeviceChild
    { K_DEPTH, ANY, true, { 0x2b4b1cc8, 0xa4ad, 0x41f8, { 0x83, 0x22, 0xca, 0x86, 0xfc, 0x3e, 0xc6, 0x75 } } }, // ID3D10DepthStencilState
    { K_RASTER, ANY, true, { 0x9b7e4c00, 0x342c, 0x4106, { 0xa1, 0x9f, 0x4f, 0x27, 0x04, 0xf6, 0x89, 0xf0 } } }, // ID3D10DeviceChild
    { K_RASTER, ANY, true, { 0xa2a07292, 0x89af, 0x4345, { 0xbe, 0x2e, 0xc5, 0x3d, 0x9f, 0xbb, 0x6e, 0x9f } } }, // ID3D10RasterizerState
    { K_SAMP, ANY, true, { 0x9b7e4c00, 0x342c, 0x4106, { 0xa1, 0x9f, 0x4f, 0x27, 0x04, 0xf6, 0x89, 0xf0 } } }, // ID3D10DeviceChild
    { K_SAMP, ANY, true, { 0x9b7e4c0c, 0x342c, 0x4106, { 0xa1, 0x9f, 0x4f, 0x27, 0x04, 0xf6, 0x89, 0xf0 } } }, // ID3D10SamplerState
    { K_QUERY, ANY, true, { 0x9b7e4c00, 0x342c, 0x4106, { 0xa1, 0x9f, 0x4f, 0x27, 0x04, 0xf6, 0x89, 0xf0 } } }, // ID3D10DeviceChild
    { K_QUERY, ANY, true, { 0x9b7e4c0d, 0x342c, 0x4106, { 0xa1, 0x9f, 0x4f, 0x27, 0x04, 0xf6, 0x89, 0xf0 } } }, // ID3D10Asynchronous
    { K_QUERY, ANY, true, { 0x9b7e4c0e, 0x342c, 0x4106, { 0xa1, 0x9f, 0x4f, 0x27, 0x04, 0xf6, 0x89, 0xf0 } } }, // ID3D10Query
    { K_PRED, ANY, true, { 0x9b7e4c00, 0x342c, 0x4106, { 0xa1, 0x9f, 0x4f, 0x27, 0x04, 0xf6, 0x89, 0xf0 } } }, // ID3D10DeviceChild
    { K_PRED, ANY, true, { 0x9b7e4c0d, 0x342c, 0x4106, { 0xa1, 0x9f, 0x4f, 0x27, 0x04, 0xf6, 0x89, 0xf0 } } }, // ID3D10Asynchronous
    { K_PRED, ANY, true, { 0x9b7e4c0e, 0x342c, 0x4106, { 0xa1, 0x9f, 0x4f, 0x27, 0x04, 0xf6, 0x89, 0xf0 } } }, // ID3D10Query
    { K_PRED, ANY, true, { 0x9b7e4c10, 0x342c, 0x4106, { 0xa1, 0x9f, 0x4f, 0x27, 0x04, 0xf6, 0x89, 0xf0 } } }, // ID3D10Predicate
    { K_DEV, ANY, true, { 0x9b7e4c0f, 0x342c, 0x4106, { 0xa1, 0x9f, 0x4f, 0x27, 0x04, 0xf6, 0x89, 0xf0 } } }, // ID3D10Device
    { K_DEV, ANY, true, { 0x9b7e4c8f, 0x342c, 0x4106, { 0xa1, 0x9f, 0x4f, 0x27, 0x04, 0xf6, 0x89, 0xf0 } } }, // ID3D10Device1
};
static u32 ob_qi(Ob *o, const Guid *id, void **out) {
    *out = NULL; if (!id) return E_INVALIDARG;
    Dv *d = o->dev; bool dev = o->kind == K_DEV, res = o->kind >= K_BUF && o->kind <= K_TEX3;
    if (guid_eq(id, &IID_Unknown)) { ob_add(o); *out = o; return D3D_OK; }
    if (dev && d->d10 && guid_eq(id, &IID_D3D11Device)) return E_NOINTERFACE;
    for (size_t k = 0; k < sizeof iids / sizeof *iids; k++) if (iids[k].kind == o->kind && iids[k].d10 == d->d10 && (iids[k].sub == ANY || iids[k].sub == o->sub) && guid_eq(id, &iids[k].id)) { ob_add(o); *out = o; return D3D_OK; }
    Sub *s = NULL;
    if (dev || o->kind == K_CTX) {
        if (guid_eq(id, &IID_D3D11Multithread) || guid_eq(id, &IID_D3D10Multithread)) s = dev ? &d->mt : &((Cx *)o)->mt;
        else if (guid_eq(id, &IID_Annotation) && o->kind == K_CTX) s = &((Cx *)o)->note;
        else if (dev && !d->d10 && guid_eq(id, &IID_Video)) s = &d->video;
        else if (dev) for (size_t k = 0; k < sizeof dxgi_dev / sizeof *dxgi_dev; k++) if (guid_eq(id, &dxgi_dev[k])) return dxgi_wrap_device(o, id, out);
    } else if (res) {
        Res *r = (Res *)o; bool flat = o->kind != K_BUF && o->kind != K_TEX3 && r->layers == 1 && r->mips == 1;
        for (int k = 0; k < 3; k++) if (guid_eq(id, &IID_surf[k])) { if (!flat && !(o->kind == K_BUF && !k)) return E_NOINTERFACE; s = &r->surf; }
        for (int k = 0; k < 4; k++) if (guid_eq(id, &IID_dxres[k])) s = &r->dxres;
        if (r->key && guid_eq(id, &IID_Keyed)) s = &r->km;
    }
    if (!s) { gpu_trace("QueryInterface", E_NOINTERFACE, id->a, (u32)o->kind); return E_NOINTERFACE; }
    ob_add(o); *out = s; return D3D_OK;
}

static void dv_free(Dv *d); static void gam_free(Gam *g);
static void ob_destroy(Ob *o) {
    Dv *d = o->dev;
    if (o->kind >= K_BLEND && o->kind <= K_SAMP) { // có thể vừa được ai đó tìm thấy trong danh sách gộp trùng
        pthread_mutex_lock(&d->mu);
        if (atomic_load(&o->ref)) { pthread_mutex_unlock(&d->mu); return; }
        for (Ob **p = &d->states[o->sub]; *p; p = &(*p)->next) if (*p == o) { *p = o->next; break; }
        pthread_mutex_unlock(&d->mu);
    }
    while (o->priv) { Priv *p = o->priv; o->priv = p->next; priv_free(p); }
    switch (o->kind) {
    case K_DEV: dv_free((Dv *)o); return;
    case K_CTX: { Cx *x = (Cx *)o; draw_close(x); scene_flush11(x,false); free(x->scene); st_release(&x->s); ob_drop(x->cut); if (x->build) ob_rel(x->build); if (o->next) ob_drop(o->next); if (x->g) { if (!x->deferred) gfx_finish(x->g); gfx_free(x->g); } break; }
    case K_BUF: case K_TEX1: case K_TEX2: case K_TEX3: { Res *r = (Res *)o; if (r->share) share_gone(o); if (r->from) ob_drop(r->from); else { if (r->b) gbuf_free(r->b); if (r->t) gtex_free(r->t); free(r->flat); if (r->uv) ob_drop(r->uv); } keyed_free(r->key); break; }
    case K_SRV: case K_UAV: case K_RTV: case K_DSV: { View *v = (View *)o; if (v->v) gview_free(v->v); if (v->counter) gbuf_free(v->counter); ob_drop(v->res); break; }
    case K_LINK: class_free(((Link *)o)->info); break;
    case K_INSTANCE: ob_drop(((Instance *)o)->link); break;
    case K_SHADER: { Sha *s = (Sha *)o;
        for (u32 i=0;i<s->nc;i++) ob_drop(s->ci[i]);
        Linear11 *v = atomic_load(&s->variant);
        if (v) { gshader_free(v->shader); free(v); }
        ob_drop(s->link); ob_drop(s->original); if (s->s) gshader_free(s->s); if (s->two) gshader_free(s->two); for (int k = 0; k < 6; k++) if (s->ms[k]) gshader_free(s->ms[k]); so_free(s->pass); free(s->blob); break; }
    case K_SAMP: if (((State *)o)->s) gsamp_free(((State *)o)->s); break;
    case K_QUERY: case K_PRED: if (((Qry *)o)->q) gquery_free(((Qry *)o)->q); break;
    case K_LIST: { Lst *l = (Lst *)o; for (int k = 0; k < l->n; k++) { glist_free(l->p[k].l); ob_drop(l->p[k].pred); } for (int k = 0; k < l->nkid; k++) ob_drop(l->kid[k]); free(l->p); free(l->kid); break; }
    case K_CSTATE: st_release(&((CSt *)o)->s); break;
    case K_FENCE: { Fen *f = (Fen *)o; share_gone(o); if (f->nsig) fence_sleep(f, f->sig[f->nsig - 1].serial, ~0ull); if (f->sem) f->vk->vkDestroySemaphore(f->vk->h, f->sem, NULL); free(f->sig); while (f->wait) { Wait *w = f->wait; f->wait = w->next; free(w); } pthread_mutex_destroy(&f->mu); pthread_cond_destroy(&f->cv); break; }
    }
    free(o);
}

// ======== mở thiết bị ========
static Dv *devs[64]; static pthread_mutex_t devs_mu = PTHREAD_MUTEX_INITIALIZER; // để nhận ra con trỏ của mình khi DXGI hỏi
extern void dxgi_unwrap_device(void *d3d_device) __attribute__((weak)); // nt_dxgi.c: bỏ IDXGIDevice đi kèm
static void dv_free(Dv *d) {
    if (dxgi_unwrap_device) dxgi_unwrap_device(d);
    if (d->imm) draw_close(d->imm);
    gam_free(d->gam); if (d->imm) { Cx *x = d->imm; d->imm = NULL; ob_drop(x); }
    pthread_mutex_lock(&devs_mu); for (int k = 0; k < 64; k++) if (devs[k] == d) devs[k] = NULL; pthread_mutex_unlock(&devs_mu);
    while (d->removed) { Removal11 *r = d->removed; d->removed = r->next; free(r); }
    pthread_mutex_destroy(&d->mu); pthread_mutex_destroy(&d->ctx_mu); free(d);
}
#include "r39_caps.h"
static u32 top_level(const Dev *d, const D3D11Capabilities *caps) {
    const VkPhysicalDeviceFeatures *f = &d->f; const VkPhysicalDeviceLimits *l = &d->props.limits;
    if (!f->geometryShader || !f->independentBlend || !f->occlusionQueryPrecise || l->maxImageDimension2D < 8192) return 0x9300;
    if (!f->imageCubeArray || !f->sampleRateShading) return 0xa000;
    if (!f->tessellationShader || !f->drawIndirectFirstInstance || !f->shaderStorageImageWriteWithoutFormat || l->maxImageDimension2D < 16384) return 0xa100;
    return caps->missing ? 0xb000 : 0xb100;
}
static u32 make_device(bool d10, u32 flags, const u32 *levels, u32 n, Dv **out) {
    static const u32 def[6] = { 0xb000, 0xa100, 0xa000, 0x9300, 0x9200, 0x9100 };
    *out = NULL; if (!levels || !n) { levels = def; n = 6; }
    Dev *g = dev_get(); if (!g) return DXGI_ERROR_UNSUPPORTED;
    D3D11Capabilities caps = caps11(g);
    u32 top = top_level(g, &caps), lv = 0;
    // Preserve D3D request order, in particular the default list starts at 11.0.
    // The adapter's validated maximum also applies to lower requests. Only
    // reaching an explicit 11.1 candidate can start or wait for a replay draw.
    bool tried = false;
    for (u32 k = 0; k < n && !lv; k++) {
        if (!d10 && !tried && levels[k] <= 0xb100 && top == 0xb000 &&
            caps.missing == CAP_VERTEX_STORE11) {
            tried = true;
            if (replay_ready11(g, levels[k] == 0xb100)) {
                caps.emulated = CAP_VERTEX_STORE11;
                caps.missing &= ~caps.emulated;
                top = top_level(g, &caps);
            }
        }
        if (levels[k] <= top) lv = levels[k];
    }
    if (!d10) {
        if (getenv("VIGIL_HISTORY")) {
            const VkPhysicalDeviceProperties *p = &g->props;
            const VkPhysicalDeviceLimits *l = &p->limits;
            char uuid[33];
            for (int i = 0; i < 16; ++i) snprintf(uuid + i * 2, 3, "%02x", p->pipelineCacheUUID[i]);
            fprintf(stderr, "[R31CAP] vendor=%u device=%u driver=%u api=%u uuid=%s top=%u selected=%u "
                "required=%u native=%u partial=%u missing=%u formats_missing=%u samples=%u "
                "emulated=%u selftest=%u "
                "stage_buffers=%u stage_images=%u set_buffers=%u set_images=%u outputs=%u "
                "cb_range=%u cb_alignment=%llu dim1=%u dim2=%u dim3=%u layers=%u mrt=%u threads=%u\n",
                p->vendorID,p->deviceID,p->driverVersion,p->apiVersion,uuid,top,lv,
                CAP_REQUIRED11,CAP_REQUIRED11 & ~(caps.missing | caps.emulated),caps.missing & CAP_VERTEX_STORE11,
                caps.missing,caps.format_missing,caps.sample_mask,caps.emulated,(u32)!!caps.emulated,
                l->maxPerStageDescriptorStorageBuffers,
                l->maxPerStageDescriptorStorageImages,l->maxDescriptorSetStorageBuffers,
                l->maxDescriptorSetStorageImages,l->maxFragmentCombinedOutputResources,
                l->maxUniformBufferRange,(unsigned long long)l->minUniformBufferOffsetAlignment,
                l->maxImageDimension1D,l->maxImageDimension2D,l->maxImageDimension3D,
                l->maxImageArrayLayers,l->maxColorAttachments,l->maxComputeWorkGroupInvocations);
        }
        history_graphics("d3d11_top", top);
        history_graphics("d3d11_missing", caps.missing);
        if (caps.emulated) history_graphics("d3d11_emulated", caps.emulated);
        history_graphics("d3d11_forced_samples", caps.sample_mask);
    }
    if (!lv) return DXGI_ERROR_UNSUPPORTED;
    Dv *d = calloc(1, sizeof *d); if (!d) return E_OUTOFMEMORY;
    tables_init();
    d->caps = caps; d->o.kind = K_DEV; d->o.dev = d; atomic_init(&d->o.ref, 1); d->d10 = d10; d->prot = d10 && !(flags & 1); d->o.vt = vt_dev[d10][d->prot && d10]; d->mt = (Sub){ vt_mt, &d->o }; d->video = (Sub){ vt_video, &d->o }; d->d = g; d->so_compute = gfx_so_compute(g); d->level = lv; d->flags = flags;
    pthread_mutexattr_t a; pthread_mutexattr_init(&a); pthread_mutexattr_settype(&a, PTHREAD_MUTEX_RECURSIVE); pthread_mutex_init(&d->mu, &a); pthread_mutex_init(&d->ctx_mu, &a); pthread_mutexattr_destroy(&a);
    if (!(d->imm = make_ctx(d, false, 0))) { ob_rel(d); return E_OUTOFMEMORY; }
    ob_hold(d->imm); ob_rel(d->imm); // chỉ thiết bị giữ ngữ cảnh; chương trình lấy qua GetImmediateContext
    pthread_mutex_lock(&devs_mu); for (int k = 0; k < 64; k++) if (!devs[k]) { devs[k] = d; break; } pthread_mutex_unlock(&devs_mu);
    *out = d; return D3D_OK;
}
static u32 make_chain(Dv *d, void *adapter, void *desc, void **out) { // xưởng DXGI của đúng adapter đó
    void *ad = adapter ? adapter : dxgi_default_adapter(), *fac = NULL; *out = NULL; if (!ad) return E_FAIL;
    u64 a[2] = { (u64)&IID_Factory, (u64)&fac }; u32 r = com_call(ad, 6, 2, a); // IDXGIObject::GetParent
    if (!(r >> 31) && fac) { u64 b[3] = { (u64)d, (u64)desc, (u64)out }; r = com_call(fac, 10, 3, b); com_call(fac, 2, 0, NULL); } // IDXGIFactory::CreateSwapChain
    if (!adapter) com_call(ad, 2, 0, NULL);
    return r;
}
void dxgi_device_warp(void *device) __attribute__((weak)); bool dxgi_adapter_warp(void *adapter) __attribute__((weak)); // nt_dxgi.c
static void mark_warp(Dv *d, void *adapter, u32 type) {
    void *w = NULL; if (!dxgi_device_warp || !(adapter ? dxgi_adapter_warp(adapter) : type == 5)) return;
    if (!dxgi_wrap_device(d, &dxgi_dev[0], &w)) { dxgi_device_warp(d); ob_rel(d); }
}
u32 d3d11_surface(void *device, const u32 *desc, u32 usage, void **out);
u32 d3d11_surface(void *device, const u32 *desc, u32 usage, void **out) { // IDXGIDevice::CreateSurface
    static const u32 all = 0x10 | 0x20 | 0x80 | 0x400; void *t = NULL; if (!(usage & all)) return E_INVALIDARG;
    Res q = { .w = desc[0], .h = desc[1], .d = 1, .mips = 1, .layers = 1, .fmt = desc[2], .samples = desc[3], .quality = desc[4], .bind = (usage & 0x10 ? B_SRV : 0u) | (usage & 0x20 ? B_RT : 0u) | (usage & 0x400 ? B_UAV : 0u), .misc = usage & 0x80 ? M_SHARED : 0u };
    u32 r = make_tex(device, K_TEX2, q, NULL, &t); if (!r) { r = ob_qi(t, &IID_surf[0], out); ob_rel(t); }
    return r;
}
static u32 open11_impl(void *adapter, u32 type, bool software, u32 flags, const u32 *lv, u32 n, u32 sdk, void *desc, void **chain, void **dev, u32 *level, void **ctx) {
    void *none; if (!chain) chain = &none;
    *chain = NULL; if (dev) *dev = NULL;
    if (level) *level = 0;
    if (ctx) *ctx = NULL;
    if (sdk != 7 || (adapter && type != 0) || (!adapter && type == 0) || type > 5) return E_INVALIDARG; // D3D_DRIVER_TYPE_UNKNOWN chỉ đi với adapter cụ thể
    if ((type == 4) != software) return E_INVALIDARG; // module dựng hình chỉ đi với SOFTWARE
    if (type == 3 || type == 4) return DXGI_ERROR_UNSUPPORTED; // NULL cần bộ gỡ lỗi của SDK; SOFTWARE cần DLL dựng hình ngoài
    // Validate the requested enum list before allocating a Vulkan device.
    if (!lv && n) return E_INVALIDARG;
    if (lv && !n) return DXGI_ERROR_UNSUPPORTED;
    for (u32 i=0; i<n; ++i) {
        switch (lv[i]) {
        case 0x9100: case 0x9200: case 0x9300: case 0xa000: case 0xa100:
        case 0xb000: case 0xb100: case 0xc000: case 0xc100: case 0xc200: break;
        default: return E_INVALIDARG;
        }
    }
    Dv *d; u32 r = make_device(false, flags, lv, n, &d);
    gpu_trace("MakeDevice", r, r ? 0 : d->level, flags);
    if (!r) history_graphics("d3d11_selected", d->level);
    if (r) return r;
    mark_warp(d, adapter, type);
    if (desc && chain != &none) { if ((r = make_chain(d, adapter, desc, chain)) >> 31) { ob_rel(d); return r; } }
    // A failed swap-chain creation must leave all creation outputs cleared.
    if (level) *level = d->level;
    if (ctx) { ob_add(d->imm); *ctx = d->imm; }
    if (dev) *dev = d; else ob_rel(d);
    return dev || ctx ? D3D_OK : D3D_FALSE;
}
static u32 open11(void *adapter, u32 type, bool software, u32 flags, const u32 *lv, u32 n, u32 sdk, void *desc, void **chain, void **dev, u32 *level, void **ctx) {
    history_graphics("d3d11_begin", n);
    u32 hr = open11_impl(adapter,type,software,flags,lv,n,sdk,desc,chain,dev,level,ctx);
    history_graphics(desc && chain ? "d3d11_with_chain" : "d3d11_result", hr);
    return hr;
}
F(D3D11CreateDevice) { return open11(P(void, 0), U32(1), arg(c, 2) != 0, U32(3), P(u32, 4), U32(5), U32(6), NULL, NULL, P(void *, 7), P(u32, 8), P(void *, 9)); }
F(D3D11CreateDeviceAndSwapChain) { return open11(P(void, 0), U32(1), arg(c, 2) != 0, U32(3), P(u32, 4), U32(5), U32(6), P(void, 7), P(void *, 8), P(void *, 9), P(u32, 10), P(void *, 11)); }
F(D3D11On12CreateDevice) { if (P(void *, 7)) *P(void *, 7) = NULL; if (P(void *, 8)) *P(void *, 8) = NULL; if (P(u32, 9)) *P(u32, 9) = 0; return !P(void, 0) || !P(void *, 7) || !U32(5) || !P(void, 4) ? E_INVALIDARG : DXGI_ERROR_UNSUPPORTED; } // chưa dựng được D3D11 trên thiết bị D3D12
F(D3D11CoreCreateDevice) { (void)c; return E_NOTIMPL; }

static u32 open10(void *adapter, u32 type, u32 flags, u32 level, u32 sdk, void *desc, void **chain, void **dev) {
    if (chain) *chain = NULL;
    if (dev) *dev = NULL;
    if ((sdk != 29 && sdk != 32) || !dev) return E_INVALIDARG; // D3D10_SDK_VERSION, D3D10_1_SDK_VERSION
    if (level != 0x9100 && level != 0x9200 && level != 0x9300 && level != 0xa000 && level != 0xa100) return E_INVALIDARG;
    if (type > 1 && type != 5) return DXGI_ERROR_UNSUPPORTED;
    Dv *d; u32 r = make_device(true, flags, &level, 1, &d); if (r) return r;
    if (desc && chain) if ((r = make_chain(d, adapter, desc, chain)) >> 31) { ob_rel(d); return r; }
    mark_warp(d, adapter, type);
    *dev = d; return D3D_OK;
}
u32 d10_shader_level(void *device) { return ((Dv *)device)->level; }
F(D3D10CreateDevice) { return open10(P(void, 0), U32(1), U32(3), 0xa000, U32(4), NULL, NULL, P(void *, 5)); }
F(D3D10CreateDeviceAndSwapChain) { return open10(P(void, 0), U32(1), U32(3), 0xa000, U32(4), P(void, 5), P(void *, 6), P(void *, 7)); }
F(D3D10CreateDevice1) { return open10(P(void, 0), U32(1), U32(3), U32(4), U32(5), NULL, NULL, P(void *, 6)); }
F(D3D10CreateDeviceAndSwapChain1) { return open10(P(void, 0), U32(1), U32(3), U32(4), U32(5), P(void, 6), P(void *, 7), P(void *, 8)); }
F(D3D10CoreCreateDevice) { return open10(P(void, 1), 0, U32(2), 0xa000, 29, NULL, NULL, P(void *, 4)); }

// ======== DXGI hỏi sang ========
static void *px_back(void *device, u32 w, u32 h, u32 fmt, u32 usage, u32 index, u32 flags) {
    (void)index; (void)flags; void *t = NULL; // byte cao của usage: số mẫu MSAA, theo hẹn với nt_dxgi.c
    Res r = { .w = w, .h = h, .d = 1, .mips = 1, .layers = 1, .samples = usage >> 24 ? usage >> 24 : 1, .fmt = fmt, .bind = B_RT | (usage & 0x10 ? B_SRV : 0u) | (usage & 0x400 ? B_UAV : 0u) };
    if (make_tex(device, K_TEX2, r, NULL, &t)) return NULL;
    ((Res *)t)->chain = true; return t;
}
// Gamma của màn hình (IDXGIOutput::SetGammaControl): vẽ ảnh nền qua bảng 256 điểm có nội suy, ngay trước lúc trình
const float *dxgi_gamma(u32 *serial) __attribute__((weak)); // nt_dxgi.c
struct Gam { GShader *vs, *ps; GTex *lut, *src, *dst; GView *lutv, *srcv, *dstv; u32 serial, w, h; VkFormat fmt; bool bad; };
static GShader *own_shader(Dv *d, const char *src, const char *target) {
    void *blob = NULL; size_t n = 0; char *msg = NULL; GShader *g = NULL; ShOpts o; opts_for(d, &o); Shader s = { 0 };
    if (!hlsl_compile(src, strlen(src), "gamma", "main", target, 0, &blob, &n, &msg) && blob && translate(blob, n, &o, &s)) g = gshader_new(d->d, &s);
    shader_free(&s); free(blob); free(msg); return g;
}
static void gam_size(Gam *g) { if (g->srcv) gview_free(g->srcv); if (g->dstv) gview_free(g->dstv); if (g->src) gtex_free(g->src); if (g->dst) gtex_free(g->dst); g->srcv = g->dstv = NULL; g->src = g->dst = NULL; g->w = g->h = 0; }
static void gam_free(Gam *g) { if (!g) return; gam_size(g); if (g->lutv) gview_free(g->lutv); if (g->lut) gtex_free(g->lut); if (g->vs) gshader_free(g->vs); if (g->ps) gshader_free(g->ps); free(g); }
static GTex *gamma_pass(Dv *d, Res *r, const float *lut, u32 serial) { // NULL: trình thẳng
    Gam *m = d->gam ? d->gam : (d->gam = calloc(1, sizeof *m)); Cx *x = d->imm; GCtx *g = x->g; if (!m || m->bad) return NULL;
    if (!m->vs) {
        m->vs = own_shader(d, "float4 main(uint i : SV_VertexID) : SV_Position { return float4(i == 1 ? 3.0 : -1.0, i == 2 ? -3.0 : 1.0, 0, 1); }", "vs_5_0");
        m->ps = own_shader(d, "Texture2D<float4> t : register(t0); Texture2D<float4> l : register(t1); float at(float v, uint c) { float x = saturate(v) * 255.0; uint i = min((uint)x, 254u); return lerp(l.Load(int3(i, 0, 0))[c], l.Load(int3(i + 1, 0, 0))[c], x - i); } float4 main(float4 p : SV_Position) : SV_Target { float4 c = t.Load(int3(p.xy, 0)); return float4(at(c.r, 0), at(c.g, 1), at(c.b, 2), c.a); }", "ps_5_0");
        m->lut = gtex_new(d->d, &(GTexDesc){ 256, 1, 1, 1, 1, 1, 2, VK_FORMAT_R32G32B32A32_SFLOAT, G_SRV, G_DEFAULT }, NULL); if (m->lut) m->lutv = gview_new(d->d, &(GViewDesc){ .tex = m->lut, .type = VK_IMAGE_VIEW_TYPE_2D, .fmt = VK_FORMAT_R32G32B32A32_SFLOAT, .mips = 1, .layers = 1 }, G_SRV);
        if (!m->vs || !m->ps || !m->lutv) { m->bad = true; return NULL; }
    }
    if (m->serial != serial) { float (*p)[4] = malloc(256 * 16); if (!p) return NULL; for (int k = 0; k < 256; k++) { memcpy(p[k], lut + 3 * k, 12); p[k][3] = 1; } gfx_update_tex(g, m->lut, 0, 0, &(VkOffset3D){ 0, 0, 0 }, &(VkExtent3D){ 256, 1, 1 }, p, 4096, 4096); free(p); m->serial = serial; }
    VkFormat own = gtex_desc(r->t)->fmt, flat = dx_format(r->fmt == 29 ? 28 : r->fmt == 91 ? 87 : r->fmt)->vk; // gamma áp lên số đã mã hóa, không phải ánh sáng tuyến tính
    if (m->w != r->w || m->h != r->h || m->fmt != own) {
        gam_size(m); GTexDesc t = { r->w, r->h, 1, 1, 1, 1, 2, own, G_SRV | G_RT | G_MUTABLE, G_DEFAULT }; m->src = gtex_new(d->d, &t, NULL); m->dst = gtex_new(d->d, &t, NULL); if (!m->src || !m->dst) return NULL;
        GViewDesc v = { .tex = m->src, .type = VK_IMAGE_VIEW_TYPE_2D, .fmt = flat, .mips = 1, .layers = 1 }; m->srcv = gview_new(d->d, &v, G_SRV); v.tex = m->dst; m->dstv = gview_new(d->d, &v, G_RT); if (!m->srcv || !m->dstv) return NULL;
        m->w = r->w; m->h = r->h; m->fmt = own;
    }
    const VkOffset3D z = { 0, 0, 0 }; if (r->samples > 1) gfx_resolve(g, m->src, 0, 0, r->t, 0, 0, own); else gfx_copy_tex(g, m->src, 0, 0, z, r->t, 0, 0, z, (VkExtent3D){ r->w, r->h, 1 });
    GBlend b = { .sample_mask = ~0u }; b.rt[0].mask = 15; const GDepth off = { .cmp = VK_COMPARE_OP_ALWAYS, .front.cmp = VK_COMPARE_OP_ALWAYS, .back.cmp = VK_COMPARE_OP_ALWAYS }; const GRaster rs = { .depth_clip = 1 }; GBuf *none[4] = { 0 };
    for (int s = 0; s <= SH_PS; s++) gfx_shader(g, s, s == SH_VS ? m->vs : s == SH_PS ? m->ps : NULL);
    gfx_so(g, none, (const u64[4]){ 0 }, 0); gfx_input(g, NULL, 0); gfx_topology(g, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST, 0, false); gfx_blend(g, &b); gfx_depth(g, &off); gfx_raster(g, &rs); gfx_targets(g, &m->dstv, 1, NULL);
    gfx_viewports(g, &(VkViewport){ 0, 0, (float)r->w, (float)r->h, 0, 1 }, 1); gfx_scissors(g, &(VkRect2D){ { 0, 0 }, { r->w, r->h } }, 1); gfx_srv(g, SH_PS, 0, m->srcv); gfx_srv(g, SH_PS, 1, m->lutv); gfx_draw(g, 3, 1, 0, 0);
    if (x->hi_srv[SH_PS] < 2) x->hi_srv[SH_PS] = 2;
    cx_dirty_all(x); return m->dst;
}
static u32 px_present(void *device, void *back, Swap *s, int interval, u32 flags) {
    Dv *d = device; Res *r = back; if (!r || !r->t || flags & 1) return 0; // cờ TEST: chỉ hỏi thử
    if (d->prot) LOCK_MU(d);
    draw_wait(d->imm);
    SceneReport report = {0};
    bool filtered = false;
    if (d->imm->scene) {
        scene_flush11(d->imm,false);
        filtered = d->imm->scene->filtered == r->generation && r->generation;
        if (scene_enabled()) report = scene_present(d->imm->scene,(SceneImage){r->generation,0,0,r->w,r->h},screen_w,screen_h,"D11");
        else { free(d->imm->scene); d->imm->scene = NULL; }
        d->imm->pending.plan = report.plan;
        d->imm->pending.back = r->generation;
    }
    u32 serial = 0; const float *lut = dxgi_gamma ? dxgi_gamma(&serial) : NULL; GTex *t = lut ? gamma_pass(d, r, lut, serial) : NULL;
    if (filtered && s) swap_filtered(s,true);
    u32 e = gfx_present(d->imm->g, s, t ? t : r->t, interval); if (!e) METRIC_API(11);
    if (filtered && s) swap_filtered(s,false);
    if (d->prot) pthread_mutex_unlock(&d->ctx_mu);
    if (report.plan.reason) scene_report(report,"D11");
    return e;
}
// Chương trình chỉ chạm được buffer 0, và Present chép nó ra màn hình, nên không cần đổi vòng.
static const DxPresent presenter = { px_back, px_present, NULL };
bool d3d11_back_busy(void *back);
bool d3d11_back_busy(void *back) { Res *r = back; return (u32)atomic_load(&r->o.ref) > 1 || atomic_load(&r->nview); } // chương trình còn cầm ảnh nền hoặc một view của nó
const DxPresent *d3d11_presenter(void *unknown) {
    bool hit = false; pthread_mutex_lock(&devs_mu); for (int k = 0; k < 64; k++) hit |= unknown && devs[k] == unknown; pthread_mutex_unlock(&devs_mu);
    return hit ? &presenter : NULL;
}

// ======== phần chỉ có ở d3d10.dll: blob, bộ chụp trạng thái ========
typedef struct { u64 vt; _Atomic u32 ref; u64 size; void *p; } Blob;
F(bl_qi) { if (!P(void *, 2)) return E_POINTER; *P(void *, 2) = NULL; static const Guid me = { 0x8ba5fb08, 0x5195, 0x40e2, { 0xac, 0x58, 0x0d, 0x98, 0x9c, 0x3a, 0x01, 0x02 } }; if (!guid_eq(P(Guid, 1), &me) && !guid_eq(P(Guid, 1), &IID_Unknown)) return E_NOINTERFACE; atomic_fetch_add(&P(Blob, 0)->ref, 1); *P(void *, 2) = P(void, 0); return D3D_OK; }
F(bl_addref) { return atomic_fetch_add(&P(Blob, 0)->ref, 1) + 1; }
F(bl_release) { Blob *b = P(Blob, 0); u32 n = atomic_fetch_sub(&b->ref, 1) - 1; if (!n) { free(b->p); free(b); } return n; }
F(bl_ptr) { return (u64)P(Blob, 0)->p; }
F(bl_size) { return P(Blob, 0)->size; }
F(D3D10CreateBlob) {
    static const ApiFn f[] = { bl_qi, bl_addref, bl_release, bl_ptr, bl_size }; void **out = P(void *, 1); if (!out) return E_INVALIDARG; *out = NULL;
    Blob *b = calloc(1, sizeof *b); void *p = calloc(1, arg(c, 0) ? arg(c, 0) : 1); if (!b || !p) { free(b); free(p); return E_OUTOFMEMORY; }
    b->vt = TAB("ID3D10Blob", f); atomic_init(&b->ref, 1); b->size = arg(c, 0); b->p = p; return give(out, b);
}
// D3D10_STATE_BLOCK_MASK: 76 byte cờ, mỗi loại trạng thái một đoạn bit; bảng theo thứ tự D3D10_DEVICE_STATE_TYPES (từ 1)
enum { SBM = 76 };
static const struct { u8 at, bits; } sb_part[25] = { { 0, 0 }, { 74, 1 }, { 68, 1 }, { 69, 1 }, { 70, 1 }, { 0, 1 }, { 1, 16 }, { 3, 128 }, { 19, 14 }, { 21, 1 }, { 22, 16 }, { 24, 128 }, { 40, 14 }, { 42, 1 }, { 43, 16 }, { 45, 128 }, { 61, 14 },
    { 63, 16 }, { 65, 1 }, { 66, 1 }, { 67, 1 }, { 71, 1 }, { 72, 1 }, { 73, 1 }, { 75, 1 } };
#define SB_OP(name, op) F(name) { const u8 *a = P(u8, 0), *b = P(u8, 1); u8 *o = P(u8, 2); if (!a || !b || !o) return E_INVALIDARG; for (int k = 0; k < SBM; k++) o[k] = (u8)(op); return D3D_OK; }
SB_OP(D3D10StateBlockMaskUnion, a[k] | b[k]) SB_OP(D3D10StateBlockMaskIntersect, a[k] & b[k]) SB_OP(D3D10StateBlockMaskDifference, a[k] ^ b[k])
static u32 sb_mark(u8 *m, u32 type, u32 at, u32 n, bool on) {
    if (!m || type < 1 || type > 24 || at >= sb_part[type].bits || n > sb_part[type].bits - at || !n) return E_INVALIDARG;
    for (u32 k = at; k < at + n; k++) { u8 *p = m + sb_part[type].at + k / 8, b = (u8)(1u << (k & 7)); *p = on ? *p | b : *p & (u8)~b; }
    return D3D_OK;
}
F(D3D10StateBlockMaskEnableCapture) { return sb_mark(P(u8, 0), U32(1), U32(2), U32(3), true); }
F(D3D10StateBlockMaskDisableCapture) { return sb_mark(P(u8, 0), U32(1), U32(2), U32(3), false); }
F(D3D10StateBlockMaskEnableAll) { if (!P(u8, 0)) return E_INVALIDARG; memset(P(u8, 0), 0xff, SBM); return D3D_OK; }
F(D3D10StateBlockMaskDisableAll) { if (!P(u8, 0)) return E_INVALIDARG; memset(P(u8, 0), 0, SBM); return D3D_OK; }
static bool sb_on(const u8 *m, u32 type, u32 k) { return m && type >= 1 && type <= 24 && k < sb_part[type].bits && m[sb_part[type].at + k / 8] >> (k & 7) & 1; }
F(D3D10StateBlockMaskGetSetting) { return sb_on(P(u8, 0), U32(1), U32(2)); }

typedef struct { u64 vt; _Atomic u32 ref; Dv *dev; u8 m[SBM]; St s; } SBlock;
F(sb_qi) { static const Guid me = { 0x0803425a, 0x57f5, 0x4dd6, { 0x94, 0x65, 0xa8, 0x75, 0x70, 0x83, 0x4a, 0x08 } }; if (!P(void *, 2)) return E_POINTER; *P(void *, 2) = NULL; if (!guid_eq(P(Guid, 1), &me) && !guid_eq(P(Guid, 1), &IID_Unknown)) return E_NOINTERFACE; atomic_fetch_add(&P(SBlock, 0)->ref, 1); *P(void *, 2) = P(void, 0); return D3D_OK; }
F(sb_addref) { return atomic_fetch_add(&P(SBlock, 0)->ref, 1) + 1; }
F(sb_release) { SBlock *b = P(SBlock, 0); u32 n = atomic_fetch_sub(&b->ref, 1) - 1; if (!n) { st_release(&b->s); ob_rel(b->dev); free(b); } return n; }
F(sb_drop) { st_release(&P(SBlock, 0)->s); return D3D_OK; }
F(sb_dev) { if (!P(void *, 1)) return E_INVALIDARG; ob_add(P(SBlock, 0)->dev); *P(void *, 1) = P(SBlock, 0)->dev; return D3D_OK; }
F(sb_capture) {
    SBlock *b = P(SBlock, 0); const St *t = &b->dev->imm->s; St *s = &b->s; const u8 *m = b->m; st_release(s);
    static const u8 stage[3] = { SH_VS, SH_GS, SH_PS };
    for (u32 j = 0; j < 3; j++) {
        int g = stage[j]; u32 b0 = 5 + 4 * j;
        if (sb_on(m, b0, 0)) SLOT(s->sh[g], t->sh[g]);
        for (u32 k = 0; k < SAMPS; k++) if (sb_on(m, b0 + 1, k)) SLOT(s->samp[g][k], t->samp[g][k]);
        for (u32 k = 0; k < SRVS; k++) if (sb_on(m, b0 + 2, k) && t->srv[g][k]) { atomic_fetch_add(&t->srv[g][k]->res->nsrv, 1); SLOT(s->srv[g][k], t->srv[g][k]); }
        for (u32 k = 0; k < CBS; k++) if (sb_on(m, b0 + 3, k)) { SLOT(s->cb[g][k].b, t->cb[g][k].b); s->cb[g][k].first = t->cb[g][k].first; s->cb[g][k].num = t->cb[g][k].num; }
    }
    if (sb_on(m, 1, 0)) for (int k = 0; k < 4; k++) SLOT(s->so[k], t->so[k]);
    if (sb_on(m, 2, 0)) { for (int k = 0; k < 8; k++) { out_count(NULL, t->rtv[k]); SLOT(s->rtv[k], t->rtv[k]); } out_count(NULL, t->dsv); SLOT(s->dsv, t->dsv); s->nrtv = t->nrtv; }
    if (sb_on(m, 3, 0)) { SLOT(s->ds, t->ds); s->sref = t->sref; }
    if (sb_on(m, 4, 0)) { SLOT(s->bs, t->bs); memcpy(s->bf, t->bf, 16); s->mask = t->mask; }
    for (u32 k = 0; k < 16; k++) if (sb_on(m, 17, k)) { SLOT(s->vb[k].b, t->vb[k].b); s->vb[k].stride = t->vb[k].stride; s->vb[k].off = t->vb[k].off; }
    if (sb_on(m, 18, 0)) { SLOT(s->ib, t->ib); s->ibfmt = t->ibfmt; s->iboff = t->iboff; }
    if (sb_on(m, 19, 0)) SLOT(s->il, t->il);
    if (sb_on(m, 20, 0)) s->topo = t->topo;
    if (sb_on(m, 21, 0)) { memcpy(s->vp, t->vp, sizeof s->vp); s->nvp = t->nvp; }
    if (sb_on(m, 22, 0)) { memcpy(s->sc, t->sc, sizeof s->sc); s->nsc = t->nsc; }
    if (sb_on(m, 23, 0)) SLOT(s->rs, t->rs);
    if (sb_on(m, 24, 0)) { SLOT(s->pred, t->pred); s->predv = t->predv; }
    return D3D_OK;
}
F(sb_apply) {
    SBlock *b = P(SBlock, 0); Cx *x = b->dev->imm; St *t = &x->s, *s = &b->s; const u8 *m = b->m;
    static const u8 stage[3] = { SH_VS, SH_GS, SH_PS };
    if (sb_on(m, 2, 0)) set_targets(x, s->nrtv, s->rtv, s->dsv);
    for (u32 j = 0; j < 3; j++) {
        int g = stage[j]; u32 b0 = 5 + 4 * j;
        if (sb_on(m, b0, 0)) SLOT(t->sh[g], s->sh[g]);
        for (u32 k = 0; k < SAMPS; k++) if (sb_on(m, b0 + 1, k)) SLOT(t->samp[g][k], s->samp[g][k]);
        for (u32 k = 0; k < SRVS; k++) if (sb_on(m, b0 + 2, k)) srv_put(x, g, k, s->srv[g][k] && is_output(x, s->srv[g][k]) ? NULL : s->srv[g][k]);
        for (u32 k = 0; k < CBS; k++) if (sb_on(m, b0 + 3, k)) { SLOT(t->cb[g][k].b, s->cb[g][k].b); t->cb[g][k].first = s->cb[g][k].first; t->cb[g][k].num = s->cb[g][k].num; }
    }
    if (sb_on(m, 1, 0)) for (int k = 0; k < 4; k++) SLOT(t->so[k], s->so[k]);
    if (sb_on(m, 3, 0)) { SLOT(t->ds, s->ds); t->sref = s->sref; }
    if (sb_on(m, 4, 0)) { SLOT(t->bs, s->bs); memcpy(t->bf, s->bf, 16); t->mask = s->mask; }
    for (u32 k = 0; k < 16; k++) if (sb_on(m, 17, k)) { SLOT(t->vb[k].b, s->vb[k].b); t->vb[k].stride = s->vb[k].stride; t->vb[k].off = s->vb[k].off; }
    if (sb_on(m, 18, 0)) { SLOT(t->ib, s->ib); t->ibfmt = s->ibfmt; t->iboff = s->iboff; }
    if (sb_on(m, 19, 0)) SLOT(t->il, s->il);
    if (sb_on(m, 20, 0)) t->topo = s->topo;
    if (sb_on(m, 21, 0)) { memcpy(t->vp, s->vp, sizeof s->vp); t->nvp = s->nvp; }
    if (sb_on(m, 22, 0)) { memcpy(t->sc, s->sc, sizeof s->sc); t->nsc = s->nsc; }
    if (sb_on(m, 23, 0)) SLOT(t->rs, s->rs);
    if (sb_on(m, 24, 0)) { SLOT(t->pred, s->pred); t->predv = s->predv; }
    memset(x->so_off, 0xff, sizeof x->so_off); cx_dirty_all(x); return D3D_OK;
}
F(D3D10CreateStateBlock) {
    static const ApiFn f[] = { sb_qi, sb_addref, sb_release, sb_capture, sb_apply, sb_drop, sb_dev }; Dv *d = P(Dv, 0); void **out = P(void *, 2);
    if (!d || !P(u8, 1) || !out) return E_INVALIDARG;
    *out = NULL; if (d->o.kind != K_DEV || !d->d10) return E_INVALIDARG;
    SBlock *b = calloc(1, sizeof *b); if (!b) return E_OUTOFMEMORY;
    b->vt = TAB("ID3D10StateBlock", f); atomic_init(&b->ref, 1); b->dev = d; ob_add(d); memcpy(b->m, P(u8, 1), SBM); st_default(&b->s); return give(out, b);
}
u64 D3D10CreateEffectFromMemory(Cpu *c); // nt_d3d10fx.c
u64 D3D10CreateEffectPoolFromMemory(Cpu *c); // nt_d3d10fx.c
u64 D3D10CompileEffectFromMemory(Cpu *c); // nt_d3d10fx.c

#define E(d, n) { d, #n, n, NULL }
const Api api_d3d11[] = {
    E("d3d11", D3D11CreateDevice), E("d3d11", D3D11CreateDeviceAndSwapChain), E("d3d11", D3D11On12CreateDevice), E("d3d11", D3D11CoreCreateDevice),
    E("d3d10", D3D10CreateDevice), E("d3d10", D3D10CreateDeviceAndSwapChain), E("d3d10", D3D10CreateBlob),
    E("d3d10_1", D3D10CreateDevice1), E("d3d10_1", D3D10CreateDeviceAndSwapChain1), E("d3d10_1", D3D10CreateBlob), E("d3d10core", D3D10CoreCreateDevice),
#define SB(d) E(d, D3D10StateBlockMaskUnion), E(d, D3D10StateBlockMaskIntersect), E(d, D3D10StateBlockMaskDifference), E(d, D3D10StateBlockMaskEnableCapture), E(d, D3D10StateBlockMaskDisableCapture), E(d, D3D10StateBlockMaskEnableAll), \
    E(d, D3D10StateBlockMaskDisableAll), E(d, D3D10StateBlockMaskGetSetting), E(d, D3D10CreateStateBlock), E(d, D3D10CreateEffectFromMemory), E(d, D3D10CreateEffectPoolFromMemory), E(d, D3D10CompileEffectFromMemory)
    SB("d3d10"), SB("d3d10_1"),
    { 0 }
};
