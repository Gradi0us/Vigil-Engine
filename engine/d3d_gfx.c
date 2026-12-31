// Máy vẽ kiểu "đặt trạng thái rồi vẽ" cho Direct3D 9, 10, 11, chạy trên Vulkan 1.3.
// Đích là GPU chia ô (Mali, Adreno), nên mọi thứ xoay quanh việc giữ pass sống lâu:
//   - Pass chỉ mở khi có lệnh vẽ. Clear chưa làm thì nằm chờ, tới lúc mở pass thành loadOp CLEAR.
//   - Mỗi lô lệnh có hai command buffer: PRE chạy trước, MAIN chạy sau. Upload, copy, đổi layout của thứ chưa dùng trong MAIN thì ghi vào PRE, khỏi phải cắt pass.
//   - Mỗi pass nằm riêng một command buffer. Việc đụng tới thứ mà pass đang mở chưa dùng thì chèn vào BEF, ngay trước pass đó, thay vì cắt nó.
//   - Bớt đích (bỏ depth, bỏ một RT) không đóng pass: vẽ tiếp với mặt nạ ghi bằng 0.
#include <math.h>
#include "d3d_bc.h"
#include "toi_uu.h"
#include "frame_log.h"
#include "d3d_vram.h"
#include "bo_nho.h"
#include <stdatomic.h>
#include <sys/stat.h>
#include <unistd.h>
#include "gpu_compile_stats.h"
#include <time.h>

#define VKS(T, s, ...) (T){ .sType = s, __VA_ARGS__ }
#define COUNT(a) ((int)(sizeof(a) / sizeof(a)[0]))
#define ALIGN(x, a) (((x) + (a) - 1) / (a) * (a))
#define MIN(a, b) ((a) < (b) ? (a) : (b))
#define MAX(a, b) ((a) > (b) ? (a) : (b))
#include "d3d_area.h"
#include "d3d_vs_link.h"
enum { NCB = 16, NSAMP = 16, NSRV = 128, NUAV = 64, SLOTS = NCB + NSAMP + NSRV + NUAV * 2, NVB = 32, NATTR = 32, NSTAGE = 6, NBATCH = 6, NVP = 16, TRIM_EVERY = 32 };
enum { PRE, BEF, MAIN }; // theo thứ tự chạy
#define S_COLOR VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT
#define S_DEPTH (VK_PIPELINE_STAGE_2_EARLY_FRAGMENT_TESTS_BIT | VK_PIPELINE_STAGE_2_LATE_FRAGMENT_TESTS_BIT)
#define S_XFER  VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT
#define A_COLOR (VK_ACCESS_2_COLOR_ATTACHMENT_READ_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT)
#define A_DEPTH (VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT)
#define A_SHREAD (VK_ACCESS_2_SHADER_READ_BIT | VK_ACCESS_2_UNIFORM_READ_BIT)
#define A_WRITES (VK_ACCESS_2_SHADER_WRITE_BIT | VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT | VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_WRITE_BIT | VK_ACCESS_2_TRANSFER_WRITE_BIT | VK_ACCESS_2_HOST_WRITE_BIT | \
                  VK_ACCESS_2_TRANSFORM_FEEDBACK_WRITE_BIT_EXT | VK_ACCESS_2_TRANSFORM_FEEDBACK_COUNTER_WRITE_BIT_EXT)
#define DS_ASPECTS (VK_IMAGE_ASPECT_DEPTH_BIT | VK_IMAGE_ASPECT_STENCIL_BIT)

// ---- dòng thời gian và vòng đời ----
// Mỗi ngữ cảnh một timeline semaphore. Line không bao giờ bị giải phóng, chỉ dùng lại cho ngữ cảnh sau: số vẫn tăng tiếp nên đối tượng cũ còn trỏ tới vẫn đúng.
typedef struct Line { struct Line *next; Dev *d; VkSemaphore sem; _Atomic u64 done; u64 cur, polled; bool busy; } Line;
enum { K_BUF, K_TEX, K_VIEW, K_SAMP, K_SHADER, K_QUERY };
typedef struct GObj { _Atomic int refs; int kind; Line *line; u64 last, main, pid; } GObj; // last: lô cuối có dùng; main: lô cuối dùng trong MAIN; pid: pass cuối có dùng
typedef struct { u64 ws, wa, rs, ra; VkImageLayout lay; } St; // lần ghi cuối, và các tầng đã thấy được lần ghi đó

static pthread_mutex_t life_mu = PTHREAD_MUTEX_INITIALIZER;
static Line *lines; static GObj **trash; static int trash_n, trash_cap;
static struct GBuf **many; static int many_n, many_cap; // buffer có hơn một khối lát, để thu lại khi thừa
static struct GTex **dyn; static int dyn_n, dyn_cap;   // ảnh DYNAMIC đang giữ bản chép CPU
static struct GTex *up_head;                        // ảnh có dữ liệu ban đầu chưa chép lên GPU
static _Atomic u32 next_id = 1, shaders_dead;
static u32 *dead_ids; static int dead_n, dead_cap;

typedef struct { VkBuffer h; GpuMem m; u32 n, first, touched; u64 stride; } Blk;
typedef struct { u32 id; u64 last; Line *line; } Slice;
struct GBuf {
    GObj o; Dev *d; u64 size; u32 use; int usage;
    VkBuffer h; u64 off; u8 *map; GpuMem *mem; u32 slice; // lát đang dùng
    Blk *blk; u32 nblk, nslice; Slice *old; u32 old_at, old_n, old_cap;
    bool rename, listed; u32 renames; u8 *shadow; bool shadow_ok;        // shadow: bản CPU của constant buffer, để cập nhật một phần mà vẫn đổi lát
    St st; u64 last_write; GBuf *init; bool blank; u32 bound; u64 uav_pass, so_bytes; GBuf *so_count; u8 *tmp; int map_mode; u32 ver; // ver tăng mỗi lần nội dung có thể đổi
};
typedef struct { u8 *p; int mode; bool ok, held; u64 at; } Shadow; // held: chương trình đang giữ con trỏ; at: lô lúc trả gần nhất
struct GTex {
    GObj o; Dev *d; GTexDesc t; VkImage h; GpuMem m; u32 bytes, bw, bh; VkImageAspectFlags aspect; int subs;
    bool whole; St *st; u64 last_write; u64 bar_id[3], uav_pass, uav_draw; int clears;
    GBuf *host; u64 *at; Shadow *sh;                // host: ảnh STAGING là một buffer CPU thấy được
    GBuf *init; struct GTex *up_next; bool up_wait, mutable_fmt, blank, packed, listed; u32 gen; VkFormat twin; // packed: ảnh tạo với quyền tối thiểu để GPU giữ được nén; gen tăng mỗi lần đổi VkImage
};
typedef struct { u32 key; VkImageView v; } AltView;
struct GView { // lazy: cần quyền mà ảnh đang nén chưa có
    GObj o; Dev *d; GViewDesc v; u32 use, gen; bool lazy; VkImageView iv, att; VkImageLayout lay; u32 w, h;
    VkBufferView *bv; u32 nbv; AltView *alt; int nalt; GBuf *hidden, *fix; u32 fix_ver; // fix: bản chép căn lề, cho view bắt đầu ở chỗ GPU không nhận
};
struct GSamp { GObj o; Dev *d; VkSampler h; };
typedef struct { u8 cls, dim, comp, dyn; bool written, counter; u16 reg, binding, count; u32 size; VkDescriptorType type; } Bind;
typedef struct {
    u32 max, vertices, stride[4], slots[4], count;
    struct { u8 stream, slot, src, n; u32 off; } field[128];
} SoLayout;
struct GShader { GObj o; Dev *d; struct GShader *peer; u8 gs_arity, sum_kind, sum_slot, tess_activity, tess_lanes; u32 sum_word, sum_value, ticket_word, ticket_bias, ticket_step; u16 tess_triangles, tess_vertices, tess_factor_map; u64 hash; bool listed; int stage; u32 id; VkShaderModule mod; VkDescriptorSetLayout dsl; Bind *b; int nb, ndyn; u32 in_mask, out_mask; u8 in_type[32]; bool xfb, has_pos, sample_rate, vs_uav_compute, replay_stride; u8 fetch_n, fetch_reg[VS_FETCH_MAX], fetch_type[VS_FETCH_MAX]; VsReplayLayout vs_layout; u8 vs_attr; bool vs_has_output; u32 bytes; SoLayout *so; GShader *base; GSpecialize build; void *data; };
typedef struct { // mọi thứ làm nên một pipeline, trừ phần trạng thái động
    u32 sh[5], vi, sample_mask; u8 topo, patch, samples, wire, clamp, a2c, logic, nrt; u32 zero_in; VkFormat rt[8], depth, stencil; struct { u8 on, src, dst, op, srca, dsta, opa, mask; } bl[8];
} PKey;
typedef struct { GAttr a[NATTR]; int n; } Vi;
static void ahead_add(GShader *g); static void ahead_del(GShader *g);
typedef struct Pool { struct Pool *next; VkQueryPool h; int kind, used; _Atomic int live; u64 last; } Pool;
typedef struct Seg { Pool *p; int i; _Atomic int refs; u64 batch; bool read; u64 r[11]; } Seg; // một đoạn query nằm gọn trong một pass
struct GQuery { GObj o; Dev *d; int kind, stream; Seg **seg; int n, cap; bool active, ended; u64 batch, written, needed; };

static u64 now_ns(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (u64)t.tv_sec * 1000000000ull + (u64)t.tv_nsec; }
static u64 hash64(const void *p, size_t n) {
    const u8 *b = p; u64 h = 0x9E3779B97F4A7C15ull ^ n, w;
    for (; n >= 8; b += 8, n -= 8) { memcpy(&w, b, 8); h = (h ^ w) * 0xD6E8FEB86659FD93ull; h ^= h >> 32; }
    if (n) { w = 0; memcpy(&w, b, n); h = (h ^ w) * 0xD6E8FEB86659FD93ull; h ^= h >> 32; }
    return h ^ h >> 29;
}
static void line_poll(Line *l) { u64 v = 0; if (l->d->vkGetSemaphoreCounterValue(l->d->h, l->sem, &v) == VK_SUCCESS && v != ~0ull && v > l->done) l->done = v; }
static bool idle(const GObj *o) { return !o->line || o->last <= o->line->done; }
static bool idle_now(const GObj *o) { if (idle(o)) return true; line_poll(o->line); return idle(o); }
static bool idle_lazy(const GObj *o) { if (idle(o)) return true; if (o->line->polled == o->line->cur) return false; o->line->polled = o->line->cur; line_poll(o->line); return idle(o); } // hỏi driver mỗi lô một lần thôi
static void destroy(GObj *o);
static void drop(void *p) {
    GObj *o = p; if (!o || atomic_fetch_sub(&o->refs, 1) != 1) return;
    if (o->kind == K_BUF) { // lát cũ có thể còn trên GPU: tính theo lát được trả sau cùng
        GBuf *b = p; Slice *z = b->old_n ? &b->old[(b->old_at + b->old_n - 1) % b->old_cap] : NULL; if (z && z->last > o->last) { o->last = z->last; o->line = z->line; }
    }
    if (idle(o)) { destroy(o); return; }
    if (atomic_load_explicit(&ram_stats, memory_order_relaxed)) {
        if (o->kind == K_TEX) gpu_label(&((GTex *)p)->m, LOG_PENDING);
        if (o->kind == K_BUF) {
            GBuf *b = p;
            for (u32 k = 0; k < b->nblk; k++) gpu_label(&b->blk[k].m, LOG_PENDING);
        }
    }
    pthread_mutex_lock(&life_mu);
    if (trash_n == trash_cap) { int cap = trash_cap ? trash_cap * 2 : 256; GObj **t = realloc(trash, (size_t)cap * sizeof *t); if (!t) { pthread_mutex_unlock(&life_mu); return; } trash = t; trash_cap = cap; }
    trash[trash_n++] = o; pthread_mutex_unlock(&life_mu);
}
static void *hold(void *p) { if (p) atomic_fetch_add(&((GObj *)p)->refs, 1); return p; }
static void sweep(void) { // hủy những thứ GPU đã dùng xong
    for (bool more = true; more;) {
        GObj *go[64]; int n = 0; more = false;
        pthread_mutex_lock(&life_mu);
        for (int k = 0; k < trash_n && n < 64;) if (idle(trash[k])) { go[n++] = trash[k]; trash[k] = trash[--trash_n]; } else k++;
        pthread_mutex_unlock(&life_mu);
        for (int k = 0; k < n; k++) destroy(go[k]);
        more = n == 64;
    }
}
static void *obj_new(size_t n, int kind) { GObj *o = calloc(1, n); if (o) { o->refs = 1; o->kind = kind; } return o; }

// ---- định dạng ----
static void fmt_size(VkFormat f, u32 *bytes, u32 *bw, u32 *bh) {
    static const struct { int to; u8 b, w; } t[] = { { 1, 1, 1 }, { 8, 2, 1 }, { 15, 1, 1 }, { 22, 2, 1 }, { 36, 3, 1 }, { 69, 4, 1 }, { 76, 2, 1 }, { 83, 4, 1 }, { 90, 6, 1 }, { 97, 8, 1 }, { 100, 4, 1 }, { 103, 8, 1 },
        { 106, 12, 1 }, { 109, 16, 1 }, { 112, 8, 1 }, { 115, 16, 1 }, { 118, 24, 1 }, { 121, 32, 1 }, { 123, 4, 1 }, { 124, 2, 1 }, { 126, 4, 1 }, { 127, 1, 1 }, { 128, 2, 1 }, { 129, 4, 1 }, { 130, 8, 1 }, { 134, 8, 4 }, { 138, 16, 4 }, { 140, 8, 4 }, { 146, 16, 4 },
        { 150, 8, 4 }, { 152, 16, 4 }, { 154, 8, 4 }, { 156, 16, 4 } };
    *bytes = 4; *bw = *bh = 1;
    if (f == VK_FORMAT_A4R4G4B4_UNORM_PACK16 || f == VK_FORMAT_A4B4G4R4_UNORM_PACK16) *bytes = 2;
    for (int k = 0; k < COUNT(t); k++) if ((int)f <= t[k].to) { *bytes = t[k].b; *bw = *bh = t[k].w; return; }
}
static int fmt_kind(VkFormat f) { // 0 số thực, 1 int, 2 uint
    static const u8 sint[] = { 14, 21, 28, 35, 42, 49, 56, 63, 69, 75, 82, 89, 96, 99, 102, 105, 108, 111, 114 }, uint[] = { 13, 20, 27, 34, 41, 48, 55, 62, 68, 74, 81, 88, 95, 98, 101, 104, 107, 110, 113, 127 };
    for (int k = 0; k < COUNT(sint); k++) if ((int)f == sint[k]) return 1;
    for (int k = 0; k < COUNT(uint); k++) if ((int)f == uint[k]) return 2;
    return 0;
}
static bool fmt_depth(VkFormat f) { return (f >= VK_FORMAT_D16_UNORM && f <= VK_FORMAT_D32_SFLOAT) || (f >= VK_FORMAT_D16_UNORM_S8_UINT && f <= VK_FORMAT_D32_SFLOAT_S8_UINT); }
static bool fmt_stencil(VkFormat f) { return f >= VK_FORMAT_S8_UINT && f <= VK_FORMAT_D32_SFLOAT_S8_UINT; }
static VkImageAspectFlags fmt_aspect(VkFormat f) { VkImageAspectFlags a = (fmt_depth(f) ? VK_IMAGE_ASPECT_DEPTH_BIT : 0) | (fmt_stencil(f) ? VK_IMAGE_ASPECT_STENCIL_BIT : 0); return a ? a : VK_IMAGE_ASPECT_COLOR_BIT; }
static VkFormat fmt_srgb_twin(VkFormat f) { // UNORM <-> SRGB cùng cỡ, 0 nếu không có
    static const u8 p[][2] = { { 9, 15 }, { 16, 22 }, { 23, 29 }, { 30, 36 }, { 37, 43 }, { 44, 50 }, { 51, 57 }, { 131, 132 }, { 133, 134 }, { 135, 136 }, { 137, 138 }, { 145, 146 } };
    for (int k = 0; k < COUNT(p); k++) { if ((int)f == p[k][0]) return (VkFormat)p[k][1]; if ((int)f == p[k][1]) return (VkFormat)p[k][0]; }
    return VK_FORMAT_UNDEFINED;
}
static VkFormatFeatureFlags fmt_feat(Dev *d, VkFormat f) {
    static _Atomic u64 memo[200]; // bit 63: đã hỏi
    if ((u32)f < 200 && memo[f]) return (VkFormatFeatureFlags)memo[f];
    VkFormatProperties2 p = { .sType = VK_STRUCTURE_TYPE_FORMAT_PROPERTIES_2 }; d->vkGetPhysicalDeviceFormatProperties2(d->phys, f, &p);
    if ((u32)f < 200) memo[f] = p.formatProperties.optimalTilingFeatures | 1ull << 63;
    return p.formatProperties.optimalTilingFeatures;
}

// ---- buffer ----
static void host_sync(Dev *d, const GpuMem *m, u64 off, u64 n, bool to_gpu) {
    if (m->coherent || !m->map) return;
    u64 a = d->props.limits.nonCoherentAtomSize, lo = (m->off + off) / a * a, hi = ALIGN(m->off + off + n, a);
    VkMappedMemoryRange r = { VK_STRUCTURE_TYPE_MAPPED_MEMORY_RANGE, NULL, m->mem, lo, hi - lo };
    if (hi > ALIGN(m->off + m->size, a)) r.size = VK_WHOLE_SIZE;
    if (to_gpu) d->vkFlushMappedMemoryRanges(d->h, 1, &r); else d->vkInvalidateMappedMemoryRanges(d->h, 1, &r);
}
static bool raw_buffer(Dev *d, u64 size, VkBufferUsageFlags use, int kind, VkBuffer *h, GpuMem *m) {
    if (!d->bc && (use & VK_BUFFER_USAGE_TRANSFER_SRC_BIT)) use |= VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | (d->f12.bufferDeviceAddress ? VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT : 0); // nguồn chép vào ảnh BC: d3d_bc.c đọc bằng compute
    VkBufferCreateInfo i = { .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO, .size = size, .usage = use }; *h = VK_NULL_HANDLE; memset(m, 0, sizeof *m);
    if (d->vkCreateBuffer(d->h, &i, NULL, h) != VK_SUCCESS) return false;
    VkBufferMemoryRequirementsInfo2 q = { VK_STRUCTURE_TYPE_BUFFER_MEMORY_REQUIREMENTS_INFO_2, NULL, *h }; VkMemoryRequirements2 r = { .sType = VK_STRUCTURE_TYPE_MEMORY_REQUIREMENTS_2 };
    d->vkGetBufferMemoryRequirements2(d->h, &q, &r);
    if (gpu_alloc(d, &r.memoryRequirements, kind, true, false, VK_NULL_HANDLE, *h, m)) {
        VkBindBufferMemoryInfo b = { VK_STRUCTURE_TYPE_BIND_BUFFER_MEMORY_INFO, NULL, *h, m->mem, m->off };
        if (d->vkBindBufferMemory2(d->h, 1, &b) == VK_SUCCESS) return true;
        gpu_free(d, m);
    }
    d->vkDestroyBuffer(d->h, *h, NULL); *h = VK_NULL_HANDLE; return false;
}
static VkBufferUsageFlags buf_usage(const Dev *d, u32 use) {
    VkBufferUsageFlags u = VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    if (use & G_VERTEX) u |= VK_BUFFER_USAGE_VERTEX_BUFFER_BIT | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
    if (use & G_INDEX) u |= VK_BUFFER_USAGE_INDEX_BUFFER_BIT | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
    if (use & G_CONST) u |= VK_BUFFER_USAGE_UNIFORM_BUFFER_BIT | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
    if (use & G_SRV) u |= VK_BUFFER_USAGE_UNIFORM_TEXEL_BUFFER_BIT | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
    if (use & G_UAV) u |= VK_BUFFER_USAGE_STORAGE_TEXEL_BUFFER_BIT | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
    if (use & G_INDIRECT) u |= VK_BUFFER_USAGE_INDIRECT_BUFFER_BIT | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT;
    if ((use & G_SO) && d->xfb) u |= VK_BUFFER_USAGE_TRANSFORM_FEEDBACK_BUFFER_BIT_EXT | VK_BUFFER_USAGE_TRANSFORM_FEEDBACK_COUNTER_BUFFER_BIT_EXT;
    return u;
}
static void many_add(GBuf *b) {
    if (b->listed || (b->use & (G_SRV | G_UAV)) || (!opt_on(OPT_MEM_SINGLE) && !opt_on(OPT_MEM_DYNAMIC))) return; // buffer có view thì view nhớ theo số lát: để yên
    pthread_mutex_lock(&life_mu); if (many_n == many_cap) { int cap = many_cap ? many_cap * 2 : 64; GBuf **t = realloc(many, (size_t)cap * sizeof *t); if (t) { many = t; many_cap = cap; } }
    if (many_n < many_cap) { many[many_n++] = b; b->listed = true; } pthread_mutex_unlock(&life_mu);
}
static void many_del(GBuf *b) { if (!b->listed) return; pthread_mutex_lock(&life_mu); for (int k = 0; k < many_n; k++) if (many[k] == b) { many[k] = many[--many_n]; break; } b->listed = false; pthread_mutex_unlock(&life_mu); }
static void buf_pick(GBuf *b, u32 id) { // chọn lát theo số chung
    for (u32 k = b->nblk; k-- > 0;) if (id >= b->blk[k].first) {
        Blk *q = &b->blk[k];
        if (q->first && opt_on(OPT_MEM_DYNAMIC) && id - q->first >= q->touched) {
            u32 used = id - q->first + 1;
            atomic_fetch_add(&ram_zones[Z_SLICE].used, q->stride * (used - q->touched));
            q->touched = used;
        }
        b->h = q->h; b->off = (id - q->first) * q->stride; b->mem = &q->m; b->map = q->m.map ? (u8 *)q->m.map + b->off : NULL; b->slice = id; return;
    }
}
static bool buf_grow(GBuf *b, u32 n) {
    Blk *t = realloc(b->blk, (b->nblk + 1) * sizeof *t); if (!t) return false;
    b->blk = t;
    if (b->nblk && opt_on(OPT_MEM_DYNAMIC)) buf_pick(b, b->slice);
    Blk q = { .n = n, .first = b->nslice, .stride = ALIGN(MAX(b->size, 4), 256) };
    int kind = b->usage == G_STAGING ? MEM_READBACK : b->usage == G_DYNAMIC || b->shadow ? MEM_UPLOAD : MEM_GPU;
    bool extra = q.first && opt_on(OPT_MEM_DYNAMIC);
    if (extra && !ram_take(Z_SLICE, q.stride * n)) {
        if (n == 1 || !ram_take(Z_SLICE, q.stride)) return false;
        n = q.n = 1;
    }
    if (!raw_buffer(b->d, q.stride * n, buf_usage(b->d, b->use), kind, &q.h, &q.m)) {
        if (extra) ram_give(Z_SLICE, q.stride * n);
        return false;
    }
    if (opt_on(OPT_VRAM_SPLIT) && kind == MEM_GPU && !(b->use & G_CONST)) gpu_group(&q.m, VR_DEFAULT);
    t[b->nblk++] = q; b->nslice += n; return true;
}
static void slice_drop(Blk *q) {
    if (!q->first || !opt_on(OPT_MEM_DYNAMIC)) return;
    atomic_fetch_sub(&ram_zones[Z_SLICE].used, q->stride * q->touched);
    ram_give(Z_SLICE, q->stride * q->n);
}
static bool buf_rename(GBuf *b) { // đổi sang lát GPU không đụng tới. false: hết bộ nhớ, giữ lát cũ
    if (idle(&b->o)) return true;
    b->renames++;
    if (b->old_n == b->old_cap) {
        u32 cap = b->old_cap ? b->old_cap * 2 : 16; Slice *s = malloc(cap * sizeof *s); if (!s) return false;
        for (u32 k = 0; k < b->old_n; k++) s[k] = b->old[(b->old_at + k) % b->old_cap];
        free(b->old); b->old = s; b->old_at = 0; b->old_cap = cap;
    }
    Slice now = { b->slice, b->o.last, b->o.line }; u32 pick;
    Slice *f = b->old_n ? &b->old[b->old_at] : NULL;
    if (f && f->last > f->line->done && f->line->polled != f->line->cur) { f->line->polled = f->line->cur; line_poll(f->line); }
    if (f && f->last <= f->line->done) { pick = f->id; b->old_at = (b->old_at + 1) % b->old_cap; b->old_n--; }
    else {
        u32 n = b->size > 4u << 20 ? 1 : b->size > 64 << 10 ? 2 : MIN(MAX(b->nslice * 2, 4u), 512u); pick = b->nslice;
        if (opt_on(OPT_MEM_DYNAMIC)) n = MIN(n, MAX(1u, MIN(b->nslice, (u32)((256u << 10) / MAX(b->size, 1u)))));
        if (!buf_grow(b, n)) return false;
        n = b->nslice - pick;
        many_add(b);
        for (u32 k = 1; k < n; k++) { // các lát mới chưa ai dùng: xếp lên đầu hàng
            if (b->old_n == b->old_cap) { u32 cap = b->old_cap * 2; Slice *s = malloc(cap * sizeof *s); if (!s) break; for (u32 j = 0; j < b->old_n; j++) s[j] = b->old[(b->old_at + j) % b->old_cap]; free(b->old); b->old = s; b->old_at = 0; b->old_cap = cap; }
            b->old_at = (b->old_at + b->old_cap - 1) % b->old_cap; b->old[b->old_at] = (Slice){ pick + n - k, 0, now.line }; b->old_n++;
        }
        if (b->old_n == b->old_cap) { u32 cap = b->old_cap * 2; Slice *s = malloc(cap * sizeof *s); if (!s) return false; for (u32 j = 0; j < b->old_n; j++) s[j] = b->old[(b->old_at + j) % b->old_cap]; free(b->old); b->old = s; b->old_at = 0; b->old_cap = cap; }
    }
    b->old[(b->old_at + b->old_n++) % b->old_cap] = now;
    buf_pick(b, pick); b->last_write = b->o.last = 0; b->o.main = 0; b->o.pid = 0; memset(&b->st, 0, sizeof b->st); return true;
}
GBuf *gbuf_new(Dev *d, u64 size, u32 use, int usage, const void *init) {
    GBuf *b = size > 1ull << 32 ? NULL : obj_new(sizeof *b, K_BUF); if (!b) return NULL;
    b->d = d; b->size = size; b->use = use; b->usage = usage;
    bool gpu_writes = use & (G_UAV | G_SO);
    if (usage == G_DEFAULT && (use & G_CONST) && !gpu_writes && size <= 65536) b->shadow = calloc(1, size + 1), b->shadow_ok = b->shadow != NULL, ram_add(RAM_BUFFER, b->shadow ? (i64)size : 0);
    if (!buf_grow(b, 1)) { if (b->shadow) ram_add(RAM_BUFFER, -(i64)size);
        free(b->shadow); free(b->blk); free(b); return NULL; }
    buf_pick(b, 0); b->rename = b->map && !gpu_writes && usage != G_STAGING && (usage == G_DYNAMIC || !(use & (G_SRV | G_INDIRECT)));
    if (b->map) { if (init) memcpy(b->map, init, size); else memset(b->map, 0, size); host_sync(d, b->mem, 0, size, true); if (b->shadow && init) memcpy(b->shadow, init, size); }
    else if (!init) b->blank = true;
    else { b->init = gbuf_new(d, size, 0, G_STAGING, init); if (!b->init) { drop(b); return NULL; } }
    return b;
}
void gbuf_free(GBuf *b) { drop(b); }
u64 gbuf_size(const GBuf *b) { return b->size; }

// ---- ảnh ----
static u32 mip(u32 v, u32 l) { v >>= l; return v ? v : 1; }
static u32 host_row(const GTex *t, u32 m) { u32 n = (mip(t->t.w, m) + t->bw - 1) / t->bw * t->bytes; return t->bytes & (t->bytes - 1) ? n : ALIGN(n, 64); }
static u32 host_slice(const GTex *t, u32 m) { return host_row(t, m) * ((mip(t->t.h, m) + t->bh - 1) / t->bh); }
static u64 host_layout(GTex *t, u64 *at) { // vị trí từng mức trong buffer CPU, trả tổng số byte. Ảnh có stencil: phần stencil nằm ngay sau phần depth
    u64 n = 0;
    for (u32 l = 0; l < t->t.layers; l++) for (u32 m = 0; m < t->t.mips; m++) {
        if (at) at[l * t->t.mips + m] = n;
        n += (u64)host_slice(t, m) * mip(t->t.depth, m); n = ALIGN(n, 64);
        if ((t->aspect & DS_ASPECTS) == DS_ASPECTS) n += ALIGN((u64)ALIGN(mip(t->t.w, m), 4) * mip(t->t.h, m), 64);
    }
    return n;
}
static _Atomic i64 up_bytes; static void load_now(GTex *t);
static bool image_make(GTex *t, bool full, VkImage *h, GpuMem *mem, const GInit *init) { // full: đủ mọi quyền chương trình xin
    Dev *d = t->d; const GTexDesc *e = &t->t; VkFormat list[2] = { e->fmt, t->twin }; const u32 use = full ? e->use : e->use & ~(u32)(G_UAV | G_MUTABLE);
    VkImageFormatListCreateInfo fl = { VK_STRUCTURE_TYPE_IMAGE_FORMAT_LIST_CREATE_INFO, NULL, 2, list }; *h = VK_NULL_HANDLE;
    VkImageCreateInfo i = { .sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, .imageType = e->type == 1 ? VK_IMAGE_TYPE_1D : e->type == 3 ? VK_IMAGE_TYPE_3D : VK_IMAGE_TYPE_2D, .format = e->fmt, .extent = { e->w, e->h, e->depth },
        .mipLevels = e->mips, .arrayLayers = e->layers, .samples = (VkSampleCountFlagBits)e->samples, .usage = VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT };
    VkFormatFeatureFlags ff = fmt_feat(d, e->fmt);
    if (ff & VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT) i.usage |= VK_IMAGE_USAGE_SAMPLED_BIT;
    if ((use & G_UAV) && ((use & G_MUTABLE) || (ff & VK_FORMAT_FEATURE_STORAGE_IMAGE_BIT))) i.usage |= VK_IMAGE_USAGE_STORAGE_BIT;
    if ((use & G_RT) && (ff & VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT)) i.usage |= VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT;
    if (t->aspect & DS_ASPECTS) i.usage |= VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT;
    if ((use & G_CUBE) && e->layers >= 6 && e->w == e->h && e->type == 2) i.flags |= VK_IMAGE_CREATE_CUBE_COMPATIBLE_BIT;
    if (e->type == 3 && (use & G_RT)) i.flags |= VK_IMAGE_CREATE_2D_ARRAY_COMPATIBLE_BIT;
    if (!(t->aspect & DS_ASPECTS) && ((use & G_MUTABLE) || t->twin)) {
        i.flags |= VK_IMAGE_CREATE_MUTABLE_FORMAT_BIT | (use & (G_MUTABLE | G_UAV) ? VK_IMAGE_CREATE_EXTENDED_USAGE_BIT : 0); t->mutable_fmt = true;
        if (!(use & G_MUTABLE)) i.pNext = &fl; // chỉ thêm dạng sRGB: nói rõ để driver còn giữ được nén khung
    }
    const bool initial_bc = !d->bc && bc_is(e->fmt) && (e->use & ~(u32)G_CUBE) == G_SRV &&
                            (e->usage == G_IMMUTABLE || e->usage == G_DEFAULT);
    if ((initial_bc ? bc_initial(d, &i, h, e->usage == G_IMMUTABLE, init) :
         d->vkCreateImage(d->h, &i, NULL, h)) != VK_SUCCESS) return false;
    VkMemoryDedicatedRequirements ded = { .sType = VK_STRUCTURE_TYPE_MEMORY_DEDICATED_REQUIREMENTS }; VkMemoryRequirements2 r = { VK_STRUCTURE_TYPE_MEMORY_REQUIREMENTS_2, &ded, { 0, 0, 0 } };
    VkImageMemoryRequirementsInfo2 mi = { VK_STRUCTURE_TYPE_IMAGE_MEMORY_REQUIREMENTS_INFO_2, NULL, *h }; d->vkGetImageMemoryRequirements2(d->h, &mi, &r);
    bool reuse = opt_on(OPT_MEM_RT_POOL) && vram_pool(e->use & (G_RT | G_DEPTH), ded.requiresDedicatedAllocation);
    if (reuse ? gpu_target(d, &r.memoryRequirements, ded.prefersDedicatedAllocation, *h, mem) :
        gpu_alloc(d, &r.memoryRequirements, MEM_GPU, false, ded.requiresDedicatedAllocation || (ded.prefersDedicatedAllocation && (e->use & (G_RT | G_DEPTH))), *h, VK_NULL_HANDLE, mem)) {
        if (e->use & (G_RT | G_DEPTH)) gpu_label(mem, LOG_RT);
        VkBindImageMemoryInfo b = { VK_STRUCTURE_TYPE_BIND_IMAGE_MEMORY_INFO, NULL, *h, mem->mem, mem->off }; if (d->vkBindImageMemory2(d->h, 1, &b) == VK_SUCCESS) return true;
        gpu_free(d, mem);
    }
    d->vkDestroyImage(d->h, *h, NULL); *h = VK_NULL_HANDLE; return false;
}
GTex *gtex_new(Dev *d, const GTexDesc *q, const GInit *init) {
    GTex *t = obj_new(sizeof *t, K_TEX); if (!t) return NULL;
    t->d = d; t->t = *q; GTexDesc *e = &t->t; if (!e->depth) e->depth = 1; if (!e->h) e->h = 1; if (!e->layers) e->layers = 1; if (!e->samples) e->samples = 1;
    if (!e->mips) { e->mips = 1; while ((MAX(MAX(e->w, e->h), e->depth) >> e->mips)) e->mips++; }
    fmt_size(e->fmt, &t->bytes, &t->bw, &t->bh); t->aspect = fmt_aspect(e->fmt); t->subs = (int)(e->layers * e->mips); t->whole = true;
    t->st = calloc((size_t)t->subs, sizeof *t->st); t->sh = calloc((size_t)t->subs, sizeof *t->sh); t->at = calloc((size_t)t->subs, 8);
    if (!t->st || !t->sh || !t->at) { drop(t); return NULL; }
    u64 total = host_layout(t, t->at);
    if (e->usage == G_STAGING) t->host = gbuf_new(d, total, 0, G_STAGING, NULL);
    else {
        VkFormat twin = fmt_srgb_twin(e->fmt); t->twin = twin;
        // Ảnh vẽ được mà xin sẵn quyền UAV hay đổi định dạng thì GPU điện thoại phải tắt nén khung (AFBC, UBWC) ngay từ đầu. Nên lúc đầu không xin; gặp view thật sự cần mới chuyển sang ảnh đủ quyền.
        t->packed = opt_on(OPT_GPU_PACKED) && t->aspect == VK_IMAGE_ASPECT_COLOR_BIT && t->bw == 1 && (e->use & (G_UAV | G_MUTABLE)) && ((e->use & G_RT) || !(e->use & G_UAV));
        if (!image_make(t, !t->packed, &t->h, &t->m, init)) { drop(t); return NULL; }
        if (t->packed) opt_count(OPT_GPU_PACKED, 0);
        if (init) t->init = gbuf_new(d, total, 0, G_STAGING, NULL);
        t->blank = !init && t->aspect == VK_IMAGE_ASPECT_COLOR_BIT && t->bw == 1;
    }
    GBuf *to = t->host ? t->host : t->init;
    if ((init || t->host) && !to) { drop(t); return NULL; }
    if (init) {
        for (int k = 0; k < t->subs; k++) {
            u32 m = (u32)k % e->mips, rows = host_slice(t, m) / host_row(t, m), row = (mip(e->w, m) + t->bw - 1) / t->bw * t->bytes; if (!init[k].p) continue;
            for (u32 z = 0; z < mip(e->depth, m); z++) for (u32 y = 0; y < rows; y++)
                memcpy(to->map + t->at[k] + (u64)z * host_slice(t, m) + (u64)y * host_row(t, m), (const u8 *)init[k].p + (u64)z * init[k].slice + (u64)y * init[k].row, row);
        }
        host_sync(d, to->mem, 0, total, true);
        if (!t->host && up_bytes > (opt_on(OPT_MEM_SINGLE) ? 16 << 20 : 64 << 20)) load_now(t); // chờ chép quá nhiều (màn hình nạp): chép ngay để khỏi giữ hai bản trong bộ nhớ
        else if (!t->host) { up_bytes += (i64)total; pthread_mutex_lock(&life_mu); t->up_next = up_head; up_head = t; t->up_wait = true; pthread_mutex_unlock(&life_mu); }
    }
    return t;
}
void gtex_free(GTex *t) { drop(t); }
void gtex_hold(GTex *t) { hold(t); }
const GTexDesc *gtex_desc(const GTex *t) { return &t->t; }
VkImage gtex_image(GTex *t) { return t->h; } // còn đổi được khi ảnh đang nén (t->packed) mà gặp view UAV: đừng cất lâu

// ---- view ----
static VkImageView image_view(Dev *d, const GViewDesc *v, VkImageViewType type, u32 layers, bool swz, VkImageUsageFlags use, VkImageAspectFlags aspect) {
    VkImageViewUsageCreateInfo u = { VK_STRUCTURE_TYPE_IMAGE_VIEW_USAGE_CREATE_INFO, NULL, use }; VkImageView h = VK_NULL_HANDLE;
    VkImageViewCreateInfo i = { .sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, .pNext = &u, .image = v->tex->h, .viewType = type, .format = v->fmt, .subresourceRange = { aspect, v->mip, v->mips, v->layer, layers } };
    VkImageViewMinLodCreateInfoEXT lod={.sType=VK_STRUCTURE_TYPE_IMAGE_VIEW_MIN_LOD_CREATE_INFO_EXT};
    if (use==VK_IMAGE_USAGE_SAMPLED_BIT && v->min_lod>v->mip) {
        lod.minLod=fminf(v->min_lod,v->mip+v->mips-1);
        if (dev_ext(d,"VK_EXT_image_view_min_lod")) u.pNext=&lod;
        else {
            u32 skip=(u32)lod.minLod-v->mip;
            i.subresourceRange.baseMipLevel+=skip; i.subresourceRange.levelCount-=skip;
        }
    }
    if (swz) i.components = v->map;
    if (type == VK_IMAGE_VIEW_TYPE_3D) i.subresourceRange.baseArrayLayer = 0, i.subresourceRange.layerCount = 1;
    return d->vkCreateImageView(d->h, &i, NULL, &h) == VK_SUCCESS ? h : VK_NULL_HANDLE;
}
static pthread_mutex_t pack_mu = PTHREAD_MUTEX_INITIALIZER; // giữ khi dựng view hoặc đổi VkImage của ảnh
static bool view_build(GView *v) {
    Dev *d = v->d; GViewDesc *e = &v->v; GTex *t = e->tex; const GTexDesc *s = &t->t; const u32 use = v->use; bool ok = true; v->gen = t->gen;
    if (use & (G_SRV | G_UAV)) {
        u32 one = e->type == VK_IMAGE_VIEW_TYPE_1D || e->type == VK_IMAGE_VIEW_TYPE_2D ? 1 : e->type == VK_IMAGE_VIEW_TYPE_CUBE ? 6 : e->type == VK_IMAGE_VIEW_TYPE_CUBE_ARRAY ? e->layers / 6 * 6 : e->layers;
        VkImageUsageFlags u = (use & G_SRV ? VK_IMAGE_USAGE_SAMPLED_BIT : 0) | (use & G_UAV ? VK_IMAGE_USAGE_STORAGE_BIT : 0);
        VkImageAspectFlags a = e->aspect; if ((a & DS_ASPECTS) == DS_ASPECTS) a = VK_IMAGE_ASPECT_DEPTH_BIT;
        if (e->type != VK_IMAGE_VIEW_TYPE_3D) e->layers = one ? one : 1;
        v->iv = image_view(d, e, e->type, e->layers, !(use & G_UAV), u, a); ok = v->iv != VK_NULL_HANDLE;
    }
    if (use & (G_RT | G_DEPTH)) {
        u32 mips = e->mips; e->mips = 1; bool one = s->type == 1;
        v->att = image_view(d, e, one ? e->layers > 1 ? VK_IMAGE_VIEW_TYPE_1D_ARRAY : VK_IMAGE_VIEW_TYPE_1D : e->layers > 1 ? VK_IMAGE_VIEW_TYPE_2D_ARRAY : VK_IMAGE_VIEW_TYPE_2D, e->layers, false,
                            use & G_DEPTH ? VK_IMAGE_USAGE_DEPTH_STENCIL_ATTACHMENT_BIT : VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT, use & G_DEPTH ? t->aspect : VK_IMAGE_ASPECT_COLOR_BIT);
        e->mips = use & (G_SRV | G_UAV) ? mips : 1; ok = ok && v->att;
    }
    return ok;
}
static void view_sync(GView *v) { // ảnh đã đổi VkImage: dựng lại view, view cũ hủy khi GPU dùng xong
    if (!v->v.tex || v->gen == v->v.tex->gen || (v->lazy && v->v.tex->packed)) return;
    GView *old = obj_new(sizeof *old, K_VIEW); if (!old) return;
    old->d = v->d; old->iv = v->iv; old->att = v->att; old->alt = v->alt; old->nalt = v->nalt; old->o.line = v->o.line; old->o.last = v->o.last; v->iv = v->att = VK_NULL_HANDLE; v->alt = NULL; v->nalt = 0; drop(old);
    pthread_mutex_lock(&pack_mu); view_build(v); pthread_mutex_unlock(&pack_mu);
}
GView *gview_new(Dev *d, const GViewDesc *q, u32 use) {
    GView *v = obj_new(sizeof *v, K_VIEW); if (!v) return NULL;
    v->d = d; v->v = *q; v->use = use; GViewDesc *e = &v->v; hold(e->tex); hold(e->buf); hold(e->counter);
    if (e->buf) {
        if (e->off >= e->buf->size) e->off = 0, e->size = 0;
        if (!e->size || e->off + e->size > e->buf->size) e->size = e->buf->size - e->off;
        if (e->fmt) { u32 n, w, h; fmt_size(e->fmt, &n, &w, &h); e->size = MIN(e->size / n, d->props.limits.maxTexelBufferElements) * (u64)n; }
        return v;
    }
    GTex *t = e->tex; if (!t || !t->h) { drop(v); return NULL; }
    const GTexDesc *s = &t->t; u32 deep = s->type == 3 && e->type != VK_IMAGE_VIEW_TYPE_3D ? mip(s->depth, e->mip) : s->layers;
    if (e->mip >= s->mips || e->layer >= deep) { drop(v); return NULL; }
    if (!e->mips || e->mip + e->mips > s->mips) e->mips = s->mips - e->mip;
    if (!e->layers || e->layer + e->layers > deep) e->layers = deep - e->layer;
    if ((t->aspect & DS_ASPECTS) || !e->fmt || (!(s->use & G_MUTABLE) && e->fmt != s->fmt && e->fmt != t->twin)) e->fmt = s->fmt; // depth không đổi định dạng được, chỉ chọn mặt nhìn
    if (!e->aspect) e->aspect = use & G_DEPTH ? t->aspect : t->aspect & VK_IMAGE_ASPECT_DEPTH_BIT ? VK_IMAGE_ASPECT_DEPTH_BIT : t->aspect; else if (!(e->aspect &= t->aspect)) e->aspect = t->aspect;
    v->w = mip(s->w, e->mip); v->h = mip(s->h, e->mip); bool ok = true;
    v->lay = t->aspect & DS_ASPECTS ? VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL : VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
    pthread_mutex_lock(&pack_mu); v->lazy = (use & G_UAV) || (e->fmt != s->fmt && e->fmt != t->twin); v->gen = t->gen;
    if (v->lazy && t->packed) v->gen = ~0u; else ok = view_build(v); // còn nén: để lúc dùng thật mới dựng
    pthread_mutex_unlock(&pack_mu);
    if (!ok) { drop(v); return NULL; }
    return v;
}
void gview_free(GView *v) { drop(v); }
GSamp *gsamp_new(Dev *d, const VkSamplerCreateInfo *i, const float border[4]) {
    GSamp *s = obj_new(sizeof *s, K_SAMP); if (!s) return NULL;
    VkSamplerCreateInfo c = *i; VkSamplerCustomBorderColorCreateInfoEXT cb = { .sType = VK_STRUCTURE_TYPE_SAMPLER_CUSTOM_BORDER_COLOR_CREATE_INFO_EXT }; s->d = d;
    bool uses = c.addressModeU == VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER || c.addressModeV == VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER || c.addressModeW == VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER;
    if (uses && border) {
        bool rgb0 = border[0] == 0 && border[1] == 0 && border[2] == 0, rgb1 = border[0] == 1 && border[1] == 1 && border[2] == 1;
        if (rgb0 && border[3] == 0) c.borderColor = VK_BORDER_COLOR_FLOAT_TRANSPARENT_BLACK;
        else if (rgb0 && border[3] == 1) c.borderColor = VK_BORDER_COLOR_FLOAT_OPAQUE_BLACK;
        else if (rgb1 && border[3] == 1) c.borderColor = VK_BORDER_COLOR_FLOAT_OPAQUE_WHITE;
        else if (d->custom_border) { memcpy(cb.customBorderColor.float32, border, 16); cb.pNext = c.pNext; c.pNext = &cb; c.borderColor = VK_BORDER_COLOR_FLOAT_CUSTOM_EXT; }
        else c.borderColor = border[3] < 0.5f ? VK_BORDER_COLOR_FLOAT_TRANSPARENT_BLACK : border[0] + border[1] + border[2] > 1.5f ? VK_BORDER_COLOR_FLOAT_OPAQUE_WHITE : VK_BORDER_COLOR_FLOAT_OPAQUE_BLACK;
    }
    if (c.anisotropyEnable) { if (!d->f.samplerAnisotropy) c.anisotropyEnable = false; c.maxAnisotropy = MAX(1.0f, MIN(c.maxAnisotropy, d->props.limits.maxSamplerAnisotropy)); }
    float bias = d->props.limits.maxSamplerLodBias; c.mipLodBias = MAX(-bias, MIN(c.mipLodBias, bias)); if (c.maxLod < c.minLod) c.maxLod = c.minLod;
    if (d->vkCreateSampler(d->h, &c, NULL, &s->h) != VK_SUCCESS) { free(s); return NULL; }
    return s;
}
void gsamp_free(GSamp *s) { drop(s); }

// ---- shader ----
// Chỗ đặt: set 0 = PS (hoặc CS), 1 = VS, 2 = GS, 3 = HS rồi DS. Nhiều điện thoại chỉ cho 4 set. Trong set: CBV, sampler, SRV, UAV, bộ đếm.
static const u8 stage_set[SH_STAGES] = { [SH_PS] = 0, [SH_CS] = 0, [SH_VS] = 1, [SH_GS] = 2, [SH_HS] = 3, [SH_DS] = 3 };
enum { RES_LEAN = 5, LEAN_AT = SLOTS * 2 };          // Bind.cls: bảng độ lệch của UAV dạng buffer, một u32 (byte) cho mỗi ô UAV, chỉ có khi shader dùng loại này
static bool gfx_locate(void *who, int stage, const ShRes *r, ShLoc *out) {
    static const u16 base[] = { [RES_CBV] = 0, [RES_SAMPLER] = NCB, [RES_SRV] = NCB + NSAMP, [RES_UAV] = NCB + NSAMP + NSRV }, room[] = { [RES_CBV] = NCB, [RES_SAMPLER] = NSAMP, [RES_SRV] = NSRV, [RES_UAV] = NUAV };
    (void)who; u32 n = r->count ? r->count : 1;
    if (r->cls == RES_VS_BUFFER) {
        if (stage != SH_CS || r->dim != DIM_RAW || r->reg >= VS_BUF_COUNT || r->count != 1 ||
            r->counter || r->space || !!r->written != (r->reg == VS_BUF_OUT)) return false;
        *out = (ShLoc){ .how = LOC_SET, .set = stage_set[SH_CS], .binding = LEAN_AT + 2 + r->reg };
        return true;
    }
    if (r->counter >= 2 && r->dim == DIM_NONE) { // SRV lệch lề thì đã đọc qua bản chép, bộ đếm luôn tròn lề: chỉ UAV cần
        if (r->counter != 2 || r->cls != RES_UAV || stage < 0 || stage >= NSTAGE || r->reg >= NUAV) return false;
        *out = (ShLoc){ .how = LOC_SET, .set = stage_set[stage], .binding = LEAN_AT + (stage == SH_DS), .index = r->reg }; return true;
    }
    if (stage < 0 || stage >= NSTAGE || r->cls > RES_SAMPLER || r->space || r->reg >= room[r->cls] || n > room[r->cls] - r->reg) return false;
    *out = (ShLoc){ .how = LOC_SET, .set = stage_set[stage], .binding = base[r->cls] + r->reg + (stage == SH_DS ? SLOTS : 0), .array = n > 1 };
    if (r->cls == RES_UAV && r->counter && r->dim == DIM_NONE) out->binding += NUAV;
    return true;
}
bool gfx_lean(const Dev *d);
void gfx_opts(Dev *d, ShOpts *o) {
    o->locate = gfx_locate; o->who = d; o->demote = d->f13.shaderDemoteToHelperInvocation; o->point_size = true; o->push_size = 0; o->spec[7] = d->api >= VK_API_VERSION_1_3 ? 0 : d->api >= VK_API_VERSION_1_2 ? 0x10500 : 0x10300;
    o->float_controls = d->props12.shaderSignedZeroInfNanPreserveFloat32; if (!d->xfb) o->xfb = false;
}
bool gfx_lean(const Dev *d) { return d->props.limits.minStorageBufferOffsetAlignment > 4; } // Direct3D 11 đặt spec[2] = gfx_lean(d) cho shader của nó. Không đặt trong gfx_opts, vì spec[2] của shader Direct3D 9 mang nghĩa khác
static VkShaderStageFlagBits stage_bit(int s) { static const u16 b[] = { VK_SHADER_STAGE_VERTEX_BIT, VK_SHADER_STAGE_TESSELLATION_CONTROL_BIT, VK_SHADER_STAGE_TESSELLATION_EVALUATION_BIT, VK_SHADER_STAGE_GEOMETRY_BIT, VK_SHADER_STAGE_FRAGMENT_BIT, VK_SHADER_STAGE_COMPUTE_BIT }; return (VkShaderStageFlagBits)b[s]; }
static u64 stage_pipe(int s) {
    static const u64 b[] = { VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT, VK_PIPELINE_STAGE_2_TESSELLATION_CONTROL_SHADER_BIT, VK_PIPELINE_STAGE_2_TESSELLATION_EVALUATION_SHADER_BIT, VK_PIPELINE_STAGE_2_GEOMETRY_SHADER_BIT, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT };
    return b[s];
}
static struct { u64 key; Dev *d; VkDescriptorSetLayout h; } *dsls; static int dsl_n, dsl_cap; static pthread_mutex_t dsl_mu = PTHREAD_MUTEX_INITIALIZER;
static VkDescriptorSetLayout dsl_get(Dev *d, const VkDescriptorSetLayoutBinding *b, int n) { // layout giống nhau thì dùng chung, để đổi shader không phải gắn lại set
    u64 key = n ? hash64(b, (size_t)n * sizeof *b) : 1; VkDescriptorSetLayout h = VK_NULL_HANDLE;
    pthread_mutex_lock(&dsl_mu);
    for (int k = 0; k < dsl_n && !h; k++) if (dsls[k].key == key && dsls[k].d == d) h = dsls[k].h;
    if (!h) {
        VkDescriptorSetLayoutCreateInfo i = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, NULL, 0, (u32)n, b };
        if (dsl_n == dsl_cap) { int cap = dsl_cap ? dsl_cap * 2 : 64; void *t = realloc(dsls, (size_t)cap * sizeof *dsls); if (t) { dsls = t; dsl_cap = cap; } }
        if (d->vkCreateDescriptorSetLayout(d->h, &i, NULL, &h) == VK_SUCCESS && dsl_n < dsl_cap) { dsls[dsl_n].key = key; dsls[dsl_n].d = d; dsls[dsl_n++].h = h; }
    }
    pthread_mutex_unlock(&dsl_mu); return h;
}
static int bind_list(const GShader *s, VkDescriptorSetLayoutBinding *o, int n) {
    for (int k = 0; k < s->nb; k++) { memset(&o[n], 0, sizeof o[n]); o[n].binding = s->b[k].binding; o[n].descriptorType = s->b[k].type; o[n].descriptorCount = s->b[k].count; o[n++].stageFlags = stage_bit(s->stage); }
    return n;
}
static int bind_cmp(const void *a, const void *b) { return (int)((const Bind *)a)->binding - (int)((const Bind *)b)->binding; }
static void scan_spirv(GShader *g, const u32 *w, size_t n) { // location nào được đọc, được ghi, và có stream output không
    if (n < 5) return;
    u32 bound = MIN(w[3], 1u << 22); u32 *loc = calloc(bound, 4), *type = calloc(bound, 4); // type: loại số | (kiểu trỏ tới << 4)
    if (loc && type) for (size_t k = 5; k < n;) {
        u32 len = w[k] >> 16, op = w[k] & 0xffff; const u32 *a = w + k + 1; if (!len || k + len > n) break; u32 m = len - 1;
        if (op == 17 && m >= 1 && a[0] == 53) g->xfb = true;                                                         // OpCapability TransformFeedback
        else if (op == 71 && m >= 3 && a[1] == 11 && !a[2]) g->has_pos = true;                                        // BuiltIn Position
        else if (op == 71 && m >= 3 && a[1] == 30 && a[0] < bound) loc[a[0]] = a[2] + 1;                              // Location
        else if (op == 21 && m >= 3 && a[0] < bound) type[a[0]] = a[2] ? 2 : 1;                                       // OpTypeInt
        else if (op == 22 && a[0] < bound) type[a[0]] = 3;                                                            // OpTypeFloat
        else if ((op == 23 || op == 28) && m >= 2 && a[0] < bound && a[1] < bound) type[a[0]] = type[a[1]];           // vector, mảng
        else if (op == 32 && m >= 3 && a[0] < bound && a[2] < bound) type[a[0]] = type[a[2]];                         // con trỏ
        else if (op == 59 && m >= 3 && a[0] < bound && a[1] < bound && loc[a[1]] && loc[a[1]] <= 32) {                // OpVariable
            u32 l = loc[a[1]] - 1; if (a[2] == 1) { g->in_mask |= 1u << l; g->in_type[l] = (u8)type[a[0]]; } else if (a[2] == 3) g->out_mask |= 1u << l;
        } else if (op == 54) break;
        k += len;
    }
    free(loc); free(type);
}
static GShader *shader_create(Dev *d, const Shader *s, bool replay) {
    Shader lowered;
    if (s->vs_uav_compute) {
        if (s->stage != SH_VS || s->out_n < 0 || s->replay_regs > 32 || !!s->replay_regs != !!s->out_n || s->res_n < 2 + !!s->out_n || !s->res) return NULL;
        if (s->out_n) {
            const ShRes *pos = &s->res[s->res_n-3];
            if (pos->cls != RES_VS_BUFFER || pos->dim != DIM_RAW || pos->reg != VS_BUF_OUT || !pos->written) return NULL;
        }
        const ShRes *arg = &s->res[s->res_n-2];
        if (arg->cls != RES_VS_BUFFER || arg->dim != DIM_RAW || arg->reg != VS_BUF_ARGS) return NULL;
        const ShRes *ib = &s->res[s->res_n-1];
        if (ib->cls != RES_VS_BUFFER || ib->dim != DIM_RAW || ib->reg != VS_BUF_IB) return NULL;
        lowered = *s;
        lowered.stage = SH_CS;
        s = &lowered;
    }
    if (s->stage < 0 || s->stage >= NSTAGE || !s->code || s->res_n < 0) return NULL;
    GShader *g = obj_new(sizeof *g, K_SHADER); if (!g) return NULL;
    g->d = d; g->stage = s->stage; g->id = next_id++; g->b = calloc((size_t)s->res_n * 2 + 2, sizeof *g->b); if (!g->b) { free(g); return NULL; }
    int room = s->stage == SH_CS ? 8 : s->stage == SH_VS || s->stage == SH_PS ? (int)MIN(d->props.limits.maxDescriptorSetUniformBuffersDynamic / 2, 8u) : 0;
    for (int k = 0; k < s->res_n; k++) {
        const ShRes *r = &s->res[k]; ShLoc l; if (!gfx_locate(d, s->stage, r, &l)) { fprintf(stderr, "vigil-run: shader dùng tài nguyên ngoài tầm (loại %d, số %u)\n", r->cls, r->reg); drop(g); return NULL; }
        bool dup = false; for (int j = 0; j < g->nb; j++) dup |= g->b[j].binding == l.binding;
        if (dup) continue;
        Bind b = { .cls = r->cls, .dim = r->dim, .comp = r->comp, .written = r->written, .reg = (u16)r->reg, .binding = (u16)l.binding, .count = (u16)(r->count ? r->count : 1), .size = r->size };
        bool raw = r->dim == DIM_RAW || r->dim == DIM_STRUCT;
        switch (r->cls) {
        case RES_VS_BUFFER:
            if (!s->vs_uav_compute) { drop(g); return NULL; }
            b.type = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
            break;
        case RES_CBV: b.type = r->size > 4096 ? VK_DESCRIPTOR_TYPE_STORAGE_BUFFER : VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER; break;
        case RES_SRV: b.type = r->dim == DIM_TBUF ? VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER : raw ? VK_DESCRIPTOR_TYPE_STORAGE_BUFFER : VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE; break;
        case RES_UAV: b.type = r->dim == DIM_TBUF ? VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER : raw ? VK_DESCRIPTOR_TYPE_STORAGE_BUFFER : VK_DESCRIPTOR_TYPE_STORAGE_IMAGE; break;
        default: b.type = VK_DESCRIPTOR_TYPE_SAMPLER; }
        g->b[g->nb++] = b;
        if (r->cls == RES_UAV && r->counter) { b.counter = true; b.written = true; b.dim = DIM_NONE; b.type = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER; b.binding = (u16)(b.binding + NUAV); g->b[g->nb++] = b; }
    }
    bool lean = false; for (int k = 0; k < g->nb; k++) lean |= g->b[k].cls == RES_UAV && (g->b[k].dim == DIM_RAW || g->b[k].dim == DIM_STRUCT);
    if (lean && d->props.limits.minStorageBufferOffsetAlignment > 4) g->b[g->nb++] = (Bind){ .cls = RES_LEAN, .dim = DIM_RAW, .count = 1, .binding = (u16)(LEAN_AT + (s->stage == SH_DS)), .type = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER };
    qsort(g->b, (size_t)g->nb, sizeof *g->b, bind_cmp);
    for (int k = 0; k < g->nb; k++) if (g->b[k].type == VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER && g->b[k].count == 1 && g->ndyn < room) { g->b[k].type = VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC; g->b[k].dyn = 1; g->ndyn++; }
    g->sample_rate = s->sample_rate;
    g->replay_stride = replay; // Publish immutable layout metadata before ahead_add.
    g->vs_uav_compute = s->vs_uav_compute;
    if (s->vs_uav_compute) {
        if (s->fetch_n>VS_FETCH_MAX) {
            drop(g); return NULL;
        }
        if (s->out_n && !vs_replay_layout(s,&g->vs_layout)) { drop(g); return NULL; }
        g->fetch_n=s->fetch_n;
        for (int f=0;f<s->fetch_n;f++) {
            g->fetch_reg[f]=s->fetch_reg[f];
            g->fetch_type[f]=s->fetch_type[f];
        }
    }
    g->vs_attr = s->vs_uav_compute && s->replay_regs ? s->replay_regs - 1 : 0;
    g->vs_has_output = s->vs_uav_compute && s->out_n;
    g->tess_activity=s->tess_activity; g->tess_triangles=s->tess_triangles; g->tess_vertices=s->tess_vertices; g->tess_factor_map=s->tess_factor_map;
    g->tess_lanes=s->tess_lanes;
    scan_spirv(g, s->code, s->words);
    VkDescriptorSetLayoutBinding lb[SLOTS + VS_BUF_COUNT + 2];
    // Both gather and texel writes can use one entry per array element.
    // HS and DS share a set, with SLOTS plus one lean table per stage.
    u32 remaining = SLOTS + 1 + (s->vs_uav_compute ? VS_BUF_COUNT : 0);
    for (int k = 0; k < g->nb; k++) {
        if (g->b[k].count > remaining) { drop(g); return NULL; }
        remaining -= g->b[k].count;
    }
    g->dsl = dsl_get(d, lb, bind_list(g, lb, 0));
    VkShaderModuleCreateInfo i = { VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, NULL, 0, s->words * 4, s->code };
    if (!g->dsl || d->vkCreateShaderModule(d->h, &i, NULL, &g->mod) != VK_SUCCESS) { drop(g); return NULL; }
    g->bytes = (u32)s->words * 4; ram_add(RAM_SHADER, g->bytes); // driver giữ một bản trong module
    g->hash = hash64(s->code, s->words * 4) ^ hash64(g->b, (size_t)g->nb * sizeof *g->b) * 3; ahead_add(g); return g;
}
GShader *gshader_split_gs(Dev *d, const Shader *raster) {
    if ((raster->stage != SH_GS && raster->stage != SH_HS && raster->stage != SH_DS) || raster->gs_sum_slot >= NUAV || !raster->gs_sum_kind) return NULL;
    GShader *gs = shader_create(d, raster, false);
    if (!gs) return NULL;
    gs->sum_kind = raster->gs_sum_kind;
    gs->sum_slot = raster->gs_sum_slot;
    gs->sum_word = raster->gs_sum_word;
    gs->ticket_word = raster->ticket_word;
    gs->ticket_bias = raster->ticket_bias;
    gs->ticket_step = raster->ticket_step;
    gs->sum_value = raster->gs_sum_value;
    // D3D_PRIMITIVE_LINE_ADJ và TRIANGLE_ADJ có mã 6, 7 nhưng nhận 4, 6 đỉnh.
    gs->gs_arity = (u8)(raster->stage == SH_HS ? raster->cp_in :
                        raster->gs_in==6 ? 4 : raster->gs_in==7 ? 6 : raster->gs_in);
    return gs;
}
GShader *gshader_new(Dev *d, const Shader *s) { return shader_create(d, s, false); }
bool gshader_is_so(const GShader *s) { return s && s->so; }
GShader *gshader_so(Dev *d, Shader *s, const ShOpts *o) {
    int stage = s->stage;
    s->stage = SH_CS;
    GShader *g = gshader_new(d, s);
    s->stage = stage;
    if (!g || !o->so_count) return g;
    SoLayout *l = g->so = calloc(1, sizeof *l);
    if (!l || o->so_count > 128 || stage != SH_GS) goto bad;
    l->max = s->gs_max;
    l->vertices = s->gs_out == 1 ? 1 : s->gs_out == 3 ? 2 : 3;
    const SoField *a = o->so_decl;
    for (u32 i = 0; i < o->so_count; i++) {
        u32 slot = a[i].slot, stream = a[i].stream, n = a[i].count;
        if (slot >= 4 || stream >= 4 || n > 4) goto bad;
        u32 off = l->stride[slot];
        l->stride[slot] += n * 4;
        l->slots[stream] |= 1u << slot;
        if (!a[i].name || !n) continue;
        const ShElem *e = NULL;
        for (int j = 0; j < s->out_n; j++)
            if (s->out[j].stream == stream && s->out[j].index == a[i].index &&
                !strcasecmp(s->out[j].name, a[i].name)) e = &s->out[j];
        if (!e || !e->mask || e->reg >= 32) goto bad;
        u32 first = __builtin_ctz(e->mask) + a[i].start;
        if (first + n > 4) goto bad;
        l->field[l->count++] = (typeof(l->field[0])){ stream, slot, e->reg * 4 + first, n, off };
    }
    for (int k = 0; k < 4; k++) if (o->so_stride[k]) {
        if (o->so_stride[k] < l->stride[k]) goto bad;
        l->stride[k] = o->so_stride[k];
    }
    return g;
bad:
    drop(g);
    return NULL;
}
// Biến thể giữ khóa riêng, dùng chung module và bố trí tài nguyên.
GShader *gshader_variant(GShader *base, GSpecialize build, const void *data, size_t size) {
    GShader *v = obj_new(sizeof *v, K_SHADER);
    if (!v) return NULL;
    v->data = malloc(size);
    if (!v->data) { free(v); return NULL; }
    memcpy(v->data, data, size);
    v->base = hold(base); v->build = build; v->id = next_id++;
    v->d = base->d; v->stage = base->stage; v->hash = base->hash;
    v->dsl = base->dsl; v->mod = base->mod; v->b = base->b;
    v->nb = base->nb; v->ndyn = base->ndyn;
    v->in_mask = base->in_mask; v->out_mask = base->out_mask; v->sample_rate = base->sample_rate;
    memcpy(v->in_type, base->in_type, sizeof v->in_type);
    return v;
}
void gshader_free(GShader *s) { drop(s); }

static void shadow_ram(GTex *t, int k, int sign) { const u32 m = (u32)k % t->t.mips; ram_add(RAM_TEXTURE, sign * (i64)((u64)host_slice(t, m) * mip(t->t.depth, m))); }
static void seg_drop(Seg *s) { if (s && atomic_fetch_sub(&s->refs, 1) == 1) { s->p->live--; free(s); } }
static void destroy(GObj *o) {
    switch (o->kind) {
    case K_BUF: {
        GBuf *b = (GBuf *)o; many_del(b); for (u32 k = 0; k < b->nblk; k++) { slice_drop(&b->blk[k]); b->d->vkDestroyBuffer(b->d->h, b->blk[k].h, NULL); gpu_free(b->d, &b->blk[k].m); }
        if (b->shadow) ram_add(RAM_BUFFER, -(i64)b->size);
        drop(b->init); drop(b->so_count); free(b->blk); free(b->old); free(b->shadow); free(b->tmp); break; }
    case K_TEX: {
        GTex *t = (GTex *)o;
        if (t->up_wait) { if (t->init) up_bytes -= (i64)t->init->size; pthread_mutex_lock(&life_mu); for (GTex **p = &up_head; *p; p = &(*p)->up_next) if (*p == t) { *p = t->up_next; break; } pthread_mutex_unlock(&life_mu); }
        if (t->h) t->d->vkDestroyImage(t->d->h, t->h, NULL);
        if (t->m.mem) gpu_free(t->d, &t->m);
        if (t->listed) { pthread_mutex_lock(&life_mu); for (int k = 0; k < dyn_n; k++) if (dyn[k] == t) { dyn[k] = dyn[--dyn_n]; break; } pthread_mutex_unlock(&life_mu); }
        if (t->sh) for (int k = 0; k < t->subs; k++) if (t->sh[k].p) { shadow_ram(t, k, -1); free(t->sh[k].p); }
        drop(t->host); drop(t->init); free(t->st); free(t->sh); free(t->at); break; }
    case K_VIEW: {
        GView *v = (GView *)o; Dev *d = v->d; if (v->iv) d->vkDestroyImageView(d->h, v->iv, NULL); if (v->att) d->vkDestroyImageView(d->h, v->att, NULL);
        for (u32 k = 0; k < v->nbv; k++) if (v->bv[k]) d->vkDestroyBufferView(d->h, v->bv[k], NULL);
        for (int k = 0; k < v->nalt; k++) if (v->alt[k].v) d->vkDestroyImageView(d->h, v->alt[k].v, NULL);
        free(v->bv); free(v->alt); drop(v->fix); drop(v->v.tex); drop(v->v.buf); drop(v->v.counter); drop(v->hidden); break; }
    case K_SAMP: ((GSamp *)o)->d->vkDestroySampler(((GSamp *)o)->d->h, ((GSamp *)o)->h, NULL); break;
    case K_SHADER: {
        GShader *s = (GShader *)o; if (s->base) { drop(s->base); free(s->data); } else { ahead_del(s); ram_add(RAM_SHADER, -(i64)s->bytes); if (s->mod) s->d->vkDestroyShaderModule(s->d->h, s->mod, NULL); free(s->b); free(s->so); }
        pthread_mutex_lock(&life_mu); if (dead_n == dead_cap) { int cap = dead_cap ? dead_cap * 2 : 64; u32 *t = realloc(dead_ids, (size_t)cap * 4); if (t) { dead_ids = t; dead_cap = cap; } }
        if (dead_n < dead_cap) { dead_ids[dead_n++] = s->id; } pthread_mutex_unlock(&life_mu); shaders_dead++; break; }
    default: { GQuery *q = (GQuery *)o; for (int k = 0; k < q->n; k++) seg_drop(q->seg[k]); free(q->seg); }
    }
    free(o);
}

// ======== ngữ cảnh ========
typedef struct { VkBuffer h; GpuMem m; u64 size, at, last; } Up; // last: lô cuối có dùng
typedef struct { VkCommandPool pool; VkCommandBuffer pre, main, *all, *seq; int nall, call, used, nseq, cseq; bool ts; u64 val; VkDescriptorPool *dp; int ndp, cdp, dpi; u32 sets; Up *up; int nup, cup; u64 *skey; VkDescriptorSet *sval; u32 scap, sn; } Batch;
typedef struct { GBuf *b; u64 off, size; } CbBind;
typedef struct { GBuf *b; u64 off; u32 stride; } VbBind;
typedef struct {
    GShader *sh[NSTAGE]; CbBind cb[NSTAGE][NCB]; GView *srv[NSTAGE][NSRV], *uav[2][NUAV]; GSamp *samp[NSTAGE][NSAMP]; // uav[0]: đồ hoạ, [1]: compute
    GAttr attr[NATTR]; int nattr; VbBind vb[NVB]; GBuf *ib; u64 ib_off; VkIndexType ib_type; VkPrimitiveTopology topo; u32 patch; bool restart;
    GView *rt[8], *ds; int nrt; VkViewport vp[NVP]; int nvp; VkRect2D sc[NVP]; int nsc; GBlend blend; float bc[4]; GDepth depth; u32 sref; GRaster rs; GBuf *so[4]; u64 so_off[4]; int nso;
} State;
typedef struct Pending {
    _Atomic int refs;
    _Atomic bool done;
    VkPipeline h;
} Pending;
static void pending_drop(Dev *d, Pending *p) {
    if (p && atomic_fetch_sub(&p->refs, 1) == 1) {
        if (p->h) d->vkDestroyPipeline(d->h, p->h, NULL);
        free(p);
    }
}
typedef struct Pipe { Pending *pending; struct Pipe *next; u64 hash; PKey key; VkPipeline h; u64 last; } Pipe;
typedef struct { VkImageMemoryBarrier2 *img; int n, cap; VkMemoryBarrier2 mem; bool any; u64 id; } Bars;
typedef struct { GView *v; VkClearValue c; VkImageAspectFlags a; } Clear;
enum { D_PIPE = 1, D_VP = 2, D_SC = 4, D_BC = 8, D_SREF = 16, D_DEPTH = 32, D_RASTER = 64, D_TOPO = 128, D_VB = 256, D_IB = 512, D_TARGETS = 1024, D_ALL = 0x7ff };
enum { B_CB = 0, B_SRV = 8, B_VB = 16, B_IB = 17 };  // bit trong GBuf.bound
typedef struct { u64 passes, barriers, images, draws, sets, pipes, submits, frames, cuts, loads, stores, load_bytes, store_bytes, bef, hitch, pipe_ns, ready, unpack; } Stats;
typedef struct { u64 key, last; GView *rt[8], *ds; int nrt, score; } Guess; // lượt vẽ có bộ đích `key` lần trước được nối tiếp bằng bộ đích rộng hơn này
struct GList { u8 *p; size_t n, cap; GObj **held; int nh, ch; u8 **mem; int nm, cm; bool bad; };
struct GCtx {
    DrawArea planned; bool narrow;
    GShader *vs_convert, *gs_sum, *patch_sum;
    GView *vs_args, *vs_positions, *vs_fetch_meta;
    GView *const *vs_buffers; // Borrowed from vs_uav_draw during its compute pass.
    u32 vs_fetch_words[4*VS_FETCH_MAX];
    GShader *vs_replay[16];
    struct { GShader *shader; VsReplayLayout layout; bool indirect; } vs_links[16];
    unsigned vs_link_next;
    Dev *d; Line *l; State s; GList *rec; bool dead;
    Batch b[NBATCH]; int bi; bool open, pre_used, main_used; Up *spare; int nspare, cspare;
    Bars bar[3]; u64 bar_next, draw_id;
    u32 dirty, dset; bool vres, host_wr; u8 dres;                       // dset: tầng cần dựng lại descriptor; dres: tầng cần soát rào chắn
    struct { bool open, so, split, zkeep, zblind, zw, grown; GView *rt[8], *ds; int nrt, guess; u64 id, moved; u32 w, h, layers, samples; PKey fm; } pass; // split: có command buffer riêng. zkeep: không lưu depth. zblind: cũng không nạp depth
    VkCommandBuffer bef; bool main_rec, none_op; Guess guess[16]; struct { u64 key; u8 v; } zbad[64]; VkQueryPool ts; u64 ts_sum;
    Clear clr[16]; int nclr;
    bool wait_variant; VkPipeline pipe_now, cs_now; VkPipelineLayout lay_now, cs_lay; u64 set_key[5]; VkDescriptorSet set_h[5]; u32 dyn[5][8]; bool set_on[5]; u32 live_now;
    struct { u32 v[NUAV]; VkBuffer h; u64 at, batch; } lean; // bảng độ lệch UAV ghi gần nhất
    Pipe *pt[1024]; int npipe; u32 dead_seen; bool no_drain; u32 trimmed; Vi *vi; int nvi, cvi; u32 vi_now; bool vi_dirty;
    u32 vb_slots; bool vb_zero; // Logical IA slots, packed in ascending order, then optional zero input.
    struct { u64 key; VkPipelineLayout h; } *pl; int npl, cpl;
    struct { VkPipeline h; u32 id; u64 last; } *cp; int ncp, ccp;
    GTex *flat; GBuf *zero; GView *nil[16][3][2]; GSamp *nil_samp;
    Pool *pools; Seg *seg[7]; GQuery **act[7]; int nact[7], cact[7]; // 0..2: SEG_OCC, SEG_STAT, SEG_SO; 4..6: stream output 1 tới 3
    VkDescriptorSetLayout meta_dsl; VkPipelineLayout meta_pl; VkShaderModule meta_vs, meta_fs[2]; struct { u32 key; VkPipeline h; } meta[32]; int nmeta; VkSampler meta_samp[2];
    Stats st, st0; u32 batch_draws, asked; u64 batch_up;
    struct { GObj *o; u8 *p; } *dmap; int ndmap, cdmap; // ngữ cảnh ghi sau: vùng nhớ đang map
};
static VkCommandBuffer cb_of(GCtx *g, int side); static void renamed(GCtx *g, GBuf *b);
void gfx_discard(GCtx *g, GTex *t, GView *v); void gfx_flush_soft(GCtx *g); void gfx_stats(const GCtx *g, u64 out[20]);
static void sub_dispatch(u32 x, u32 y, u32 z);
static void end_pass(GCtx *g);
static void clear_settle(GCtx *g, GTex *t);

static void mark_at(GCtx *g, GObj *o, int side) { o->line = g->l; o->last = g->l->cur; if (side != PRE) { o->main = g->l->cur; o->pid = side == MAIN ? g->pass.id + !g->pass.open : 0; } }
static void mark(GCtx *g, GObj *o, bool in_main) { mark_at(g, o, in_main ? MAIN : PRE); }
static int side_of(GCtx *g, const GObj *o) { return o->line != g->l || o->main != g->l->cur ? PRE : g->pass.open && g->pass.split && o->pid != g->pass.id ? BEF : MAIN; }
static void wait_for(GCtx *g, Line *l, u64 v) {
    if (l == g->l && v >= l->cur) gfx_flush(g);
    if (v <= l->done) return;
    u64 t = now_ns(); VkSemaphoreWaitInfo i = { VK_STRUCTURE_TYPE_SEMAPHORE_WAIT_INFO, NULL, 0, 1, &l->sem, &v }; g->d->vkWaitSemaphores(g->d->h, &i, ~0ull); line_poll(l); { u64 elapsed = now_ns() - t; timing_wait(elapsed); frame_wait_gpu(elapsed); }
}
// Chỉ nhập kho sau khi GPU xong lô. 0 trống, 1 đang chuyển, 2 sẵn.
typedef struct {
    _Atomic int state;
    Dev *dev;
    Up up;
    VkDescriptorPool pool;
    u64 size;
    unsigned age;
} SpareSlot;
static SpareSlot up_stock[32], dp_stock[64];
static bool stock_move(Dev *dev, Up *up, VkDescriptorPool *pool, u64 size, bool put) {
    SpareSlot *slots = up ? up_stock : dp_stock;
    int count = up ? COUNT(up_stock) : COUNT(dp_stock);
    for (int i = 0; i < count; i++) {
        SpareSlot *s = &slots[i];
        int expect = put ? 0 : 2;
        if (atomic_load_explicit(&s->state, memory_order_relaxed) != expect ||
            !atomic_compare_exchange_strong(&s->state, &expect, 1)) continue;
        if (put) {
            s->dev = dev; s->size = size; s->age = 0;
            if (up) s->up = *up; else s->pool = *pool;
        } else {
            if (s->dev != dev || s->size != size) { atomic_store(&s->state, 2); continue; }
            if (up) { *up = s->up; up->at = 0; } else *pool = s->pool;
        }
        atomic_store(&s->state, put ? 2 : 0);
        return true;
    }
    return false;
}
static void stock_trim(SpareSlot *slots, int count, int level) {
    for (int i = 0; i < count; i++) {
        SpareSlot *s = &slots[i];
        int ready = 2;
        if (!ram_gap()) break;
        if (!atomic_compare_exchange_strong(&s->state, &ready, 1)) continue;
        if (++s->age < (level >= 2 ? 1u : level ? 2u : 4u)) { atomic_store(&s->state, 2); continue; }
        Dev *d = s->dev;
        if (slots == up_stock) {
            d->vkDestroyBuffer(d->h, s->up.h, NULL);
            gpu_free(d, &s->up.m);
            ram_give(Z_UPLOAD, s->size);
        } else {
            d->vkDestroyDescriptorPool(d->h, s->pool, NULL);
            ram_give(Z_DESC, s->size);
        }
        atomic_store(&s->state, 0);
    }
}
static void up_shrink(int level) { stock_trim(up_stock, COUNT(up_stock), level); }
static void dp_shrink(int level) { stock_trim(dp_stock, COUNT(dp_stock), level); }
static u32 dp_size(int index) { return opt_on(OPT_MEM_DYNAMIC) && index < 3 ? 64u << index : 512; }
static void batch_retire(Dev *d, Batch *b, bool reuse) {
    if (!d->bc || atomic_load(&ram_stats)) for (int j = 0; j < b->used; j++) bc_retire(b->all[j]);
    atomic_fetch_sub(&ram_zones[Z_DESC].used, b->sets);
    b->sets = 0;
    for (int j = 0; j < b->ndp; j++) {
        u32 size = dp_size(j);
        if (reuse && !d->vkResetDescriptorPool(d->h, b->dp[j], 0) &&
            stock_move(d, NULL, &b->dp[j], size, true)) continue;
        d->vkDestroyDescriptorPool(d->h, b->dp[j], NULL);
        ram_give(Z_DESC, size);
    }
    b->ndp = 0;
    for (int j = 0; j < b->nup; j++) {
        Up *u = &b->up[j];
        atomic_fetch_sub(&ram_zones[Z_UPLOAD].used, u->at);
        if (reuse && u->size <= MIN(4ull << 20, ram_max(Z_UPLOAD) / 1024) &&
            stock_move(d, u, NULL, u->size, true)) continue;
        d->vkDestroyBuffer(d->h, u->h, NULL);
        gpu_free(d, &u->m);
        ram_give(Z_UPLOAD, u->size);
    }
    b->nup = 0;
}
static bool up_new(GCtx *g, u64 need, Up *u) {
    if (opt_on(OPT_MEM_DYNAMIC)) {
        u64 step = 65536ull << MIN(g->b[g->bi].nup, 6);
        u64 size = need > (4u << 20) ? need : ram_grow(Z_UPLOAD, need, step);
        if (!size) return false;
        if (stock_move(g->d, u, NULL, size, false)) return true;
        if (!ram_take(Z_UPLOAD, size)) return false;
        *u = (Up){ .size = size };
        if (raw_buffer(g->d, size, VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT |
                       VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, MEM_UPLOAD, &u->h, &u->m)) {
            if (u->m.map) return true;
            g->d->vkDestroyBuffer(g->d->h, u->h, NULL);
            gpu_free(g->d, &u->m);
        }
        ram_give(Z_UPLOAD, size);
        return false;
    }
    for (int k = 0; k < g->nspare; k++) if (g->spare[k].size >= need) { *u = g->spare[k]; g->spare[k] = g->spare[--g->nspare]; u->at = 0; return true; }
    memset(u, 0, sizeof *u); u->size = MAX(need, opt_on(OPT_MEM_SINGLE) && !g->b[g->bi].nup ? 1ull << 20 : 4ull << 20); // khối đầu của lô nhỏ thôi: phần lớn lô chỉ ghi vài trăm KB
    return raw_buffer(g->d, u->size, VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, MEM_UPLOAD, &u->h, &u->m) && u->m.map;
}
static void *upload(GCtx *g, u64 n, u32 align, VkBuffer *h, u64 *off, GpuMem **m) { // vùng upload của lô đang ghi
    cb_of(g, PRE); Batch *b = &g->b[g->bi]; Up *u = b->nup ? &b->up[b->nup - 1] : NULL; u64 at = u ? ALIGN(u->at, align) : 0;
    if (!u || at + n > u->size) {
        if (b->nup == b->cup) { int cap = b->cup ? b->cup * 2 : 8; Up *t = realloc(b->up, (size_t)cap * sizeof *t); if (!t) return NULL; b->up = t; b->cup = cap; }
        u = &b->up[b->nup]; if (!up_new(g, n, u)) return NULL;
        b->nup++; at = 0;
    }
    if (opt_on(OPT_MEM_DYNAMIC)) atomic_fetch_add(&ram_zones[Z_UPLOAD].used, at + n - u->at);
    u->at = at + n; *h = u->h; *off = at; *m = &u->m; g->batch_up += n; return (u8 *)u->m.map + at;
}
static void up_done(GCtx *g, GpuMem *m, u64 off, u64 n) { host_sync(g->d, m, off, n, true); }

// ---- lô lệnh ----
static VkCommandBuffer cb_new(GCtx *g) {
    Batch *b = &g->b[g->bi]; Dev *d = g->d;
    if (b->used == b->nall) {
        if (b->nall == b->call) { int cap = b->call ? b->call * 2 : 16; VkCommandBuffer *t = realloc(b->all, (size_t)cap * sizeof *t); if (!t) return b->main; b->all = t; b->call = cap; }
        VkCommandBufferAllocateInfo a = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, NULL, b->pool, VK_COMMAND_BUFFER_LEVEL_PRIMARY, 1 }; if (d->vkAllocateCommandBuffers(d->h, &a, &b->all[b->nall]) != VK_SUCCESS) return b->main;
        b->nall++;
    }
    VkCommandBuffer h = b->all[b->used++]; VkCommandBufferBeginInfo i = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, NULL, VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT, NULL }; d->vkBeginCommandBuffer(h, &i); return h;
}
static bool seq_put(Batch *b, int at, VkCommandBuffer h) {
    if (b->nseq == b->cseq) { int cap = b->cseq ? b->cseq * 2 : 16; VkCommandBuffer *t = realloc(b->seq, (size_t)cap * sizeof *t); if (!t) return false; b->seq = t; b->cseq = cap; }
    for (int k = b->nseq++; k > at; k--) b->seq[k] = b->seq[k - 1];
    b->seq[at] = h; return true;
}
static void ts_read(GCtx *g, Batch *b, int at) { // GPU bận bao lâu cho lô này
    if (!b->ts) return;
    u64 r[2]; b->ts = false; if (g->d->vkGetQueryPoolResults(g->d->h, g->ts, (u32)at * 2, 2, sizeof r, r, 8, VK_QUERY_RESULT_64_BIT) == VK_SUCCESS && r[1] > r[0]) g->ts_sum += (u64)((double)(r[1] - r[0]) * (double)g->d->props.limits.timestampPeriod);
}
static void upload_collect(GCtx *g);
static void cb_open(GCtx *g) {
    Batch *b = &g->b[g->bi]; Dev *d = g->d; if (g->open) return;
    if (b->val > g->l->done) wait_for(g, g->l, b->val);
    if (opt_on(OPT_VRAM_BATCH)) upload_collect(g);
    ts_read(g, b, g->bi);
    if (opt_on(OPT_MEM_DYNAMIC)) batch_retire(d, b, true);
    if (!b->pool) { VkCommandPoolCreateInfo i = { VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, NULL, VK_COMMAND_POOL_CREATE_TRANSIENT_BIT, d->family }; d->vkCreateCommandPool(d->h, &i, NULL, &b->pool); } else d->vkResetCommandPool(d->h, b->pool, opt_on(OPT_MEM_POOL) && ram_guard(0) ? VK_COMMAND_POOL_RESET_RELEASE_RESOURCES_BIT : 0);
    for (int k = 0; k < b->ndp && k <= b->dpi; k++) d->vkResetDescriptorPool(d->h, b->dp[k], 0);
    b->dpi = 0; if (b->skey) memset(b->skey, 0, b->scap * 8); b->sn = 0;
    for (int k = 0; k < b->nup; k++) { // vùng upload trả về kho; chỉ giữ lại một ít
        if (g->nspare == g->cspare) { int cap = g->cspare ? g->cspare * 2 : 16; Up *t = realloc(g->spare, (size_t)cap * sizeof *t); if (t) { g->spare = t; g->cspare = cap; } }
        if (!(opt_on(OPT_MEM_DRAIN) && ram_guard(0)) && g->nspare < g->cspare && g->nspare < 8 && b->up[k].size <= 16u << 20) b->up[k].last = g->l->cur, g->spare[g->nspare++] = b->up[k]; else { d->vkDestroyBuffer(d->h, b->up[k].h, NULL); gpu_free(d, &b->up[k].m); }
    }
    b->nup = 0; b->used = 0; b->nseq = 0; b->pre = cb_new(g); b->main = cb_new(g); seq_put(b, 0, b->main); g->bef = VK_NULL_HANDLE; g->main_rec = false;
    g->open = true; g->pre_used = g->main_used = false; g->dirty = D_ALL; g->dset = 0x3f; g->dres = 0x3f; g->vres = true; g->pipe_now = g->cs_now = VK_NULL_HANDLE; g->lay_now = g->cs_lay = VK_NULL_HANDLE; g->batch_draws = 0; g->batch_up = 0;
    memset(g->set_key, 0, sizeof g->set_key); memset(g->set_on, 0, sizeof g->set_on);
}
static VkCommandBuffer cb_of(GCtx *g, int side) {
    cb_open(g); Batch *b = &g->b[g->bi]; if (side == PRE) { g->pre_used = true; return b->pre; }
    g->main_used = true; if (side == MAIN) { g->main_rec = true; return b->main; }
    if (!g->bef) { VkCommandBuffer h = cb_new(g); if (h != b->main) { g->bef = h; seq_put(b, b->nseq - 1, h); g->st.bef++; } }
    return g->bef;
}
static void main_split(GCtx *g) { // pass sắp mở bắt đầu ở một command buffer mới, để còn chèn được việc vào trước nó
    g->pass.split = false; if (!opt_on(OPT_GPU_MERGE)) return;
    cb_open(g); g->pass.split = true; if (!g->main_rec) return;
    Batch *b = &g->b[g->bi]; VkCommandBuffer h = cb_new(g); if (h == b->main) { g->pass.split = false; return; }
    if (!seq_put(b, b->nseq, h)) { g->pass.split = false; return; }
    g->d->vkEndCommandBuffer(b->main); b->main = h; g->main_rec = false;
    g->dirty |= D_ALL; g->pipe_now = g->cs_now = VK_NULL_HANDLE; g->lay_now = g->cs_lay = VK_NULL_HANDLE; memset(g->set_on, 0, sizeof g->set_on); g->dset = 0x3f; // trạng thái không đi theo sang command buffer khác
}

// ---- rào chắn ----
static bool st_next(St *s, VkImageLayout lay, u64 stage, u64 acc, bool write, u64 *ss, u64 *sa) {
    if (!write && s->lay == lay) {
        bool seen = !s->ws || ((s->rs & stage) == stage && (s->ra & acc) == acc); *ss = s->ws; *sa = s->wa; s->rs |= stage; s->ra |= acc; return !seen;
    }
    bool need = s->ws || s->rs || s->lay != lay; *ss = s->ws | s->rs; *sa = s->wa;
    s->ws = stage; s->wa = write ? acc & A_WRITES : 0; s->rs = write ? 0 : stage; s->ra = write ? 0 : acc; s->lay = lay; return need;
}
static void bars_flush(GCtx *g, int side) {
    Bars *b = &g->bar[side]; if (!b->any && !b->n) return;
    VkDependencyInfo i = { .sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO, .memoryBarrierCount = b->any, .pMemoryBarriers = &b->mem, .imageMemoryBarrierCount = (u32)b->n, .pImageMemoryBarriers = b->img };
    g->d->vkCmdPipelineBarrier2(cb_of(g, side), &i); g->st.barriers++; g->st.images += (u64)b->n; b->n = 0; b->any = false; memset(&b->mem, 0, sizeof b->mem); b->id = ++g->bar_next;
}
static void bar_mem(GCtx *g, int side, u64 ss, u64 sa, u64 ds, u64 da) {
    g->dres = 0x3f; g->vres = true;
    if (side == MAIN && g->pass.open) { end_pass(g); g->st.cuts++; }
    Bars *b = &g->bar[side]; b->any = true; b->mem.sType = VK_STRUCTURE_TYPE_MEMORY_BARRIER_2; b->mem.srcStageMask |= ss; b->mem.srcAccessMask |= sa; b->mem.dstStageMask |= ds; b->mem.dstAccessMask |= da;
}
static void bar_img(GCtx *g, int side, GTex *t, VkImageSubresourceRange r, VkImageLayout from, VkImageLayout to, u64 ss, u64 sa, u64 ds, u64 da) {
    g->dres = 0x3f; g->vres = true;
    if (side == MAIN && g->pass.open) { end_pass(g); g->st.cuts++; }
    Bars *b = &g->bar[side]; if (t->bar_id[side] == b->id && b->n) bars_flush(g, side); // hai lần đổi liên tiếp không được nằm chung một lệnh
    t->bar_id[side] = b->id;
    if (b->n == b->cap) { int cap = b->cap ? b->cap * 2 : 32; VkImageMemoryBarrier2 *p = realloc(b->img, (size_t)cap * sizeof *p); if (!p) return; b->img = p; b->cap = cap; }
    b->img[b->n++] = (VkImageMemoryBarrier2){ VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2, NULL, ss, sa, ds, da, from, to, VK_QUEUE_FAMILY_IGNORED, VK_QUEUE_FAMILY_IGNORED, t->h, r };
}
static void bar_img_more(GCtx *g, int side, GTex *t, VkImageSubresourceRange r, VkImageLayout from, VkImageLayout to, u64 ss, u64 sa, u64 ds, u64 da, bool first) { // các mức khác nhau của cùng ảnh thì chung một lệnh được
    if (!first) t->bar_id[side] = 0;
    bar_img(g, side, t, r, from, to, ss, sa, ds, da);
}
static int side_max(int a, int b) { return a > b ? a : b; }
static void copy_init(GCtx *g, GTex *t);
static void tex_zero(GCtx *g, GTex *t);
static void tex_settle(GCtx *g, GTex *t) { if (t->clears) clear_settle(g, t); if (t->init) copy_init(g, t); if (t->blank) tex_zero(g, t); }
// Khai sắp dùng một dải mức và lớp của ảnh. Trả bên (PRE hay MAIN) mà lệnh phải ghi vào. main: lệnh dùng nó chắc chắn nằm trong MAIN.
static int tex_use(GCtx *g, GTex *t, u32 m0, u32 mips, u32 l0, u32 layers, VkImageLayout lay, u64 stage, u64 acc, bool write, int want) {
    if (opt_on(OPT_MEM_VRAM_LOG)) gpu_touch(&t->m);
    tex_settle(g, t); int side = side_of(g, &t->o); u64 ss, sa; if (want == MAIN && side == PRE && g->bar[MAIN].n + g->bar[MAIN].any && t->bar_id[MAIN] == g->bar[MAIN].id) side = side_max(side, MAIN);
    if (t->t.type == 3) l0 = 0, layers = 1;
    if (write) { t->last_write = g->l->cur; g->dres = 0x3f; g->vres = true; if (t->t.usage == G_DYNAMIC) for (u32 l = l0; l < l0 + layers && l < t->t.layers; l++) for (u32 m = m0; m < m0 + mips && m < t->t.mips; m++) t->sh[l * t->t.mips + m].ok = false; }
    bool all = m0 == 0 && mips >= t->t.mips && l0 == 0 && layers >= t->t.layers;
    if (t->whole && all) {
        VkImageLayout from = t->st[0].lay;
        if (st_next(&t->st[0], lay, stage, acc, write, &ss, &sa)) bar_img(g, side, t, (VkImageSubresourceRange){ t->aspect, 0, VK_REMAINING_MIP_LEVELS, 0, VK_REMAINING_ARRAY_LAYERS }, from, lay, ss, sa, stage, acc);
    } else {
        if (t->whole) { for (int k = 1; k < t->subs; k++) t->st[k] = t->st[0]; t->whole = false; }
        bool first = true;
        for (u32 m = m0; m < m0 + mips && m < t->t.mips; m++) for (u32 l = l0; l < l0 + layers && l < t->t.layers;) { // gộp các lớp liền nhau có cùng trạng thái
            St old = t->st[l * t->t.mips + m]; u32 e = l; bool need = false;
            while (e < l0 + layers && e < t->t.layers && !memcmp(&t->st[e * t->t.mips + m], &old, sizeof old)) need = st_next(&t->st[e++ * t->t.mips + m], lay, stage, acc, write, &ss, &sa);
            if (need) { bar_img_more(g, side, t, (VkImageSubresourceRange){ t->aspect, m, 1, l, e - l }, old.lay, lay, ss, sa, stage, acc, first); first = false; }
            l = e;
        }
        if (all) { bool same = true; for (int k = 1; k < t->subs && same; k++) same = !memcmp(&t->st[k], &t->st[0], sizeof t->st[0]); t->whole = same; }
    }
    if (want != MAIN && side == MAIN && g->pass.open) { end_pass(g); g->st.cuts++; }
    side = side_max(side, want); mark_at(g, &t->o, side); return side;
}
static int buf_use(GCtx *g, GBuf *b, u64 stage, u64 acc, bool write, int want) {
    if (opt_on(OPT_MEM_VRAM_LOG)) gpu_touch(b->mem);
    if (b->init) { // nội dung lúc tạo
        GBuf *s = b->init; b->init = NULL; mark(g, &s->o, false); VkCommandBuffer cb = cb_of(g, PRE);
        VkBufferCopy2 r = { VK_STRUCTURE_TYPE_BUFFER_COPY_2, NULL, s->off, b->off, b->size }; VkCopyBufferInfo2 i = { VK_STRUCTURE_TYPE_COPY_BUFFER_INFO_2, NULL, s->h, b->h, 1, &r }; g->d->vkCmdCopyBuffer2(cb, &i);
        b->st = (St){ .ws = VK_PIPELINE_STAGE_2_COPY_BIT, .wa = VK_ACCESS_2_TRANSFER_WRITE_BIT }; drop(s);
    }
    if (b->blank) { b->blank = false; g->d->vkCmdFillBuffer(cb_of(g, PRE), b->h, b->off, ALIGN(b->size, 4), 0); b->st = (St){ .ws = VK_PIPELINE_STAGE_2_CLEAR_BIT, .wa = VK_ACCESS_2_TRANSFER_WRITE_BIT }; }
    int side = side_of(g, &b->o); u64 ss, sa, bs = stage, ba = acc;
    if (!write && (b->st.wa & VK_ACCESS_2_TRANSFER_WRITE_BIT) && !(b->use & (G_UAV | G_SO))) { // vừa chép xong: một rào chắn cho mọi kiểu đọc về sau
        if (b->use & (G_VERTEX | G_INDEX)) bs |= VK_PIPELINE_STAGE_2_VERTEX_INPUT_BIT, ba |= (b->use & G_VERTEX ? VK_ACCESS_2_VERTEX_ATTRIBUTE_READ_BIT : 0) | (b->use & G_INDEX ? VK_ACCESS_2_INDEX_READ_BIT : 0);
        if (b->use & (G_CONST | G_SRV)) bs |= VK_PIPELINE_STAGE_2_VERTEX_SHADER_BIT | VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, ba |= A_SHREAD;
    }
    if (st_next(&b->st, VK_IMAGE_LAYOUT_UNDEFINED, bs, ba, write, &ss, &sa)) bar_mem(g, side, ss, sa, bs, ba);
    if (write) { b->ver++; b->last_write = g->l->cur; b->shadow_ok = false; g->dres = 0x3f; g->vres = true; g->host_wr |= b->usage == G_STAGING || b->usage == G_DYNAMIC; }
    if (want != MAIN && side == MAIN && g->pass.open) { end_pass(g); g->st.cuts++; }
    side = side_max(side, want); mark_at(g, &b->o, side); return side;
}
static VkCommandBuffer cmd_at(GCtx *g, int side) { // sẵn sàng ghi lệnh ngoài pass
    if (side == MAIN && g->pass.open) { end_pass(g); g->st.cuts++; }
    if (!g->d->bc) bc_lane(0);
    if (side == MAIN && !g->d->bc) { g->cs_now = VK_NULL_HANDLE; g->cs_lay = VK_NULL_HANDLE; g->set_on[4] = false; g->dset |= 0x20; } // lệnh chép vào ảnh BC gắn compute shader của riêng nó
    bars_flush(g, side); return cb_of(g, side);
}

static VkOffset3D off3(u32 z) { return (VkOffset3D){ 0, 0, (i32)z }; }
static void host_regions(GTex *t, int k, VkBufferImageCopy2 *r, int *n, u64 base) { // cả một mức <-> buffer CPU
    u32 m = (u32)k % t->t.mips, l = (u32)k / t->t.mips; VkExtent3D e = { mip(t->t.w, m), mip(t->t.h, m), mip(t->t.depth, m) };
    VkImageAspectFlags main_a = t->aspect & VK_IMAGE_ASPECT_DEPTH_BIT ? VK_IMAGE_ASPECT_DEPTH_BIT : t->aspect;
    r[(*n)++] = (VkBufferImageCopy2){ VK_STRUCTURE_TYPE_BUFFER_IMAGE_COPY_2, NULL, base + t->at[k], host_row(t, m) / t->bytes * t->bw, 0, { main_a, m, l, 1 }, off3(0), e };
    if ((t->aspect & DS_ASPECTS) == DS_ASPECTS) r[(*n)++] = (VkBufferImageCopy2){ VK_STRUCTURE_TYPE_BUFFER_IMAGE_COPY_2, NULL, base + t->at[k] + ALIGN((u64)host_slice(t, m) * e.depth, 64), ALIGN(e.width, 4), 0, { VK_IMAGE_ASPECT_STENCIL_BIT, m, l, 1 }, off3(0), e };
}
static void tex_zero(GCtx *g, GTex *t) { // ảnh mới, chưa có nội dung: Windows cho đọc ra 0
    t->blank = false; int side = tex_use(g, t, 0, t->t.mips, 0, t->t.layers, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_PIPELINE_STAGE_2_CLEAR_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, true, PRE);
    VkClearColorValue c = { 0 }; VkImageSubresourceRange r = { VK_IMAGE_ASPECT_COLOR_BIT, 0, t->t.mips, 0, t->t.layers }; g->d->vkCmdClearColorImage(cmd_at(g, side), t->h, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &c, 1, &r);
}
static void up_unlink(GTex *t) { if (!t->up_wait) return; pthread_mutex_lock(&life_mu); for (GTex **p = &up_head; *p; p = &(*p)->up_next) if (*p == t) { *p = t->up_next; break; } t->up_wait = false; pthread_mutex_unlock(&life_mu); }
static void copy_init(GCtx *g, GTex *t) {
    GBuf *s = t->init; t->init = NULL; if (t->up_wait) { up_bytes -= (i64)s->size; } up_unlink(t); if (t->t.samples > 1) { drop(s); return; }
    int n = 0; VkBufferImageCopy2 *r = malloc((size_t)t->subs * 2 * sizeof *r); if (!r) { drop(s); return; }
    for (int k = 0; k < t->subs; k++) host_regions(t, k, r, &n, s->off);
    int side = tex_use(g, t, 0, t->t.mips, 0, t->t.layers, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, true, PRE); mark(g, &s->o, false);
    VkCopyBufferToImageInfo2 i = { VK_STRUCTURE_TYPE_COPY_BUFFER_TO_IMAGE_INFO_2, NULL, s->h, t->h, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, (u32)n, r }; load_upload(g->d, cmd_at(g, side), &i, t->t.fmt, t->bw, t->bh, t->bytes, g->d->family);
    free(r); drop(s);
}
static void load_now(GTex *t) { // ảnh vừa tạo, chưa giao cho ai: chép bằng một ngữ cảnh riêng
    static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER; static GCtx *own; pthread_mutex_lock(&mu);
    if (own && own->d != t->d) { gfx_free(own); own = NULL; }
    if (!own) own = gfx_new(t->d);
    if (own) {
        static u64 sum, mark; sum += t->init ? t->init->size : 0; copy_init(own, t); own->no_drain = true; gfx_flush(own);
        if ((sum > 16u << 20 && opt_on(OPT_MEM_SINGLE)) || (opt_on(OPT_MEM_DRAIN) && ram_guard(sum) == 2)) { if (!own->dead && mark) wait_for(own, own->l, mark); mark = own->l->cur - 1; sum = 0; sweep(); } // CPU nạp nhanh hơn GPU chép: đứng chờ đợt trước, bản tạm không bao giờ quá hai đợt 16 MB
    }
    pthread_mutex_unlock(&mu);
}
static void drain_uploads(GCtx *g) { // ảnh nạp sẵn nhưng chưa vẽ tới: chép luôn để trả bộ nhớ tạm
    for (;;) {
        pthread_mutex_lock(&life_mu); GTex *t = up_head; while (t && t->d != g->d) t = t->up_next;
        if (t && !atomic_load(&t->o.refs)) t = NULL;
        if (t) hold(t);
        pthread_mutex_unlock(&life_mu); if (!t) return;
        if (t->init) copy_init(g, t); else up_unlink(t);
        drop(t);
    }
}

static void tex_unpack(GCtx *g, GTex *t) { // lần đầu cần quyền UAV hay định dạng khác họ: chuyển nội dung sang ảnh đủ quyền, các view tự dựng lại
    bool empty = t->whole && t->st[0].lay == VK_IMAGE_LAYOUT_UNDEFINED && !t->init && !t->clears; VkImage h; GpuMem m; if (!empty) tex_settle(g, t);
    GTex *old = obj_new(sizeof *old, K_TEX); if (!old || !image_make(t, true, &h, &m, NULL)) { free(old); return; }
    int side = side_of(g, &t->o); if (!empty) { side = tex_use(g, t, 0, t->t.mips, 0, t->t.layers, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, S_XFER, VK_ACCESS_2_TRANSFER_READ_BIT, false, side); cmd_at(g, side); }
    pthread_mutex_lock(&pack_mu); old->d = t->d; old->h = t->h; old->m = t->m; old->o.line = t->o.line; old->o.last = t->o.last; t->h = h; t->m = m; t->packed = false; t->gen++; pthread_mutex_unlock(&pack_mu);
    for (int k = 0; k < t->subs; k++) t->st[k] = (St){ 0 };
    t->whole = true; g->dset |= 0x3f; g->dres = 0x3f; g->st.unpack++;
    if (!empty) {
        side = tex_use(g, t, 0, t->t.mips, 0, t->t.layers, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, S_XFER, VK_ACCESS_2_TRANSFER_WRITE_BIT, true, side); VkImageCopy2 r[16]; u32 n = 0, nl = t->t.type == 3 ? 1 : t->t.layers;
        for (u32 k = 0; k < t->t.mips && k < 16; k++) r[n++] = (VkImageCopy2){ VK_STRUCTURE_TYPE_IMAGE_COPY_2, NULL, { VK_IMAGE_ASPECT_COLOR_BIT, k, 0, nl }, off3(0), { VK_IMAGE_ASPECT_COLOR_BIT, k, 0, nl }, off3(0), { mip(t->t.w, k), mip(t->t.h, k), mip(t->t.depth, k) } };
        VkCopyImageInfo2 i = { VK_STRUCTURE_TYPE_COPY_IMAGE_INFO_2, NULL, old->h, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, t->h, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, n, r }; load_copy(g->d, cmd_at(g, side), &i, t->t.fmt, t->bw, t->bh, t->bytes, g->d->family);
    }
    drop(old);
}
static void view_prep(GCtx *g, GView *v) { if (!v || !v->v.tex) return; if (v->lazy && v->v.tex->packed) tex_unpack(g, v->v.tex); view_sync(v); }

// ---- pass ----
static void seg_end(GCtx *g, int k);
static VkClearValue *clear_take(GCtx *g, GView *v, VkImageAspectFlags a, VkClearValue *out) { // có clear đang chờ đúng view này thì lấy ra
    for (int k = 0; k < g->nclr; k++) {
        Clear *c = &g->clr[k]; const GViewDesc *x = &c->v->v, *y = &v->v;
        if (x->tex != y->tex || x->mip != y->mip || x->layer != y->layer || x->layers != y->layers || x->fmt != y->fmt || !(c->a & a)) continue;
        *out = c->c; c->a &= ~a; if (!c->a) { x->tex->clears--; drop(c->v); g->clr[k] = g->clr[--g->nclr]; }
        return out;
    }
    return NULL;
}
static VkImageLayout ds_layout(const GView *v) {
    bool rd = v->v.read_depth, rs = v->v.read_stencil || !(v->v.tex->aspect & VK_IMAGE_ASPECT_STENCIL_BIT), hd = v->v.tex->aspect & VK_IMAGE_ASPECT_DEPTH_BIT;
    if ((rd || !hd) && rs && (v->v.read_stencil || rd)) return VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL;
    return rd ? VK_IMAGE_LAYOUT_DEPTH_READ_ONLY_STENCIL_ATTACHMENT_OPTIMAL : v->v.read_stencil ? VK_IMAGE_LAYOUT_DEPTH_ATTACHMENT_STENCIL_READ_ONLY_OPTIMAL : VK_IMAGE_LAYOUT_DEPTH_STENCIL_ATTACHMENT_OPTIMAL;
}
static void att_use_at(GCtx *g, GView *v, bool depth, int side) {
    view_prep(g, v);
    if (v->v.tex->t.type != 3 && v->v.tex->t.mips == 1 && v->v.layers == v->v.tex->t.layers) v->v.tex->blank = false; // vẽ lên cả ảnh: loadOp CLEAR lo phần này
    if (!depth) tex_use(g, v->v.tex, v->v.mip, 1, v->v.layer, v->v.layers, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, S_COLOR, A_COLOR, true, side);
    else { VkImageLayout l = ds_layout(v); bool ro = l == VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL; tex_use(g, v->v.tex, v->v.mip, 1, v->v.layer, v->v.layers, l, S_DEPTH, ro ? VK_ACCESS_2_DEPTH_STENCIL_ATTACHMENT_READ_BIT : A_DEPTH, !ro, side); }
    mark(g, &v->o, true);
}
static void att_use(GCtx *g, GView *v, bool depth) { att_use_at(g, v, depth, MAIN); }
static VkRenderingAttachmentInfo att_info(GView *v, bool depth) {
    return (VkRenderingAttachmentInfo){ .sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO, .imageView = v->att, .imageLayout = depth ? ds_layout(v) : VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL, .loadOp = VK_ATTACHMENT_LOAD_OP_LOAD, .storeOp = VK_ATTACHMENT_STORE_OP_STORE };
}
static bool fresh(const GView *v) { // chưa ai ghi vào lớp nào của view
    const GTex *t = v->v.tex; if (t->init || t->t.type == 3) return false;
    if (t->whole) return t->st[0].lay == VK_IMAGE_LAYOUT_UNDEFINED;
    for (u32 l = v->v.layer; l < v->v.layer + v->v.layers; l++) if (t->st[l * t->t.mips + v->v.mip].lay != VK_IMAGE_LAYOUT_UNDEFINED) return false;
    return true;
}
static void count_ops(GCtx *g, const GView *v, VkAttachmentLoadOp l, VkAttachmentStoreOp st, VkAttachmentLoadOp sl, VkAttachmentStoreOp ss, u32 w, u32 h, u32 layers) { // tính băng thông nạp và lưu ô
    const GTex *t = v->v.tex; u64 px = (u64)w * h * layers * t->t.samples; bool two = (t->aspect & DS_ASPECTS) == DS_ASPECTS; u64 n = px * (two ? t->t.fmt == VK_FORMAT_D16_UNORM_S8_UINT ? 2 : t->t.fmt == VK_FORMAT_D24_UNORM_S8_UINT ? 3 : 4 : t->bytes);
    if (l == VK_ATTACHMENT_LOAD_OP_LOAD) { g->st.loads++; g->st.load_bytes += n; }
    if (st == VK_ATTACHMENT_STORE_OP_STORE) { g->st.stores++; g->st.store_bytes += n; }
    if (two && sl == VK_ATTACHMENT_LOAD_OP_LOAD) g->st.load_bytes += px;
    if (two && ss == VK_ATTACHMENT_STORE_OP_STORE) g->st.store_bytes += px;
}
static void clear_run(GCtx *g, Clear c) { // clear không gộp được vào pass nào: một pass riêng, không vẽ gì
    GView *v = c.v; int side = g->pass.open && g->pass.split ? side_of(g, &v->v.tex->o) : MAIN; if (side == MAIN && g->pass.open) end_pass(g); // ảnh mà pass đang mở không dùng: xóa ở trước pass
    bool ds = v->v.tex->aspect & DS_ASPECTS, blank = fresh(v); att_use_at(g, v, ds, side); bars_flush(g, side);
    VkRenderingAttachmentInfo a = att_info(v, ds), s = a; a.loadOp = !ds || (c.a & VK_IMAGE_ASPECT_DEPTH_BIT) ? VK_ATTACHMENT_LOAD_OP_CLEAR : blank ? VK_ATTACHMENT_LOAD_OP_DONT_CARE : VK_ATTACHMENT_LOAD_OP_LOAD; a.clearValue = c.c;
    s.loadOp = c.a & VK_IMAGE_ASPECT_STENCIL_BIT ? VK_ATTACHMENT_LOAD_OP_CLEAR : blank ? VK_ATTACHMENT_LOAD_OP_DONT_CARE : VK_ATTACHMENT_LOAD_OP_LOAD; s.clearValue = c.c;
    VkRenderingInfo i = { .sType = VK_STRUCTURE_TYPE_RENDERING_INFO, .renderArea = { { 0, 0 }, { v->w, v->h } }, .layerCount = v->v.layers, .colorAttachmentCount = !ds, .pColorAttachments = &a,
        .pDepthAttachment = ds && (v->v.tex->aspect & VK_IMAGE_ASPECT_DEPTH_BIT) ? &a : NULL, .pStencilAttachment = ds && (v->v.tex->aspect & VK_IMAGE_ASPECT_STENCIL_BIT) ? &s : NULL };
    count_ops(g, v, a.loadOp, a.storeOp, s.loadOp, s.storeOp, v->w, v->h, v->v.layers);
    VkCommandBuffer cb = cb_of(g, side); g->d->vkCmdBeginRendering(cb, &i); g->d->vkCmdEndRendering(cb); g->st.passes++; g->dres = 0x3f; g->vres = true;
}
static void clear_settle(GCtx *g, GTex *t) {
    for (int k = 0; k < g->nclr;) if (g->clr[k].v->v.tex == t) { Clear c = g->clr[k]; g->clr[k] = g->clr[--g->nclr]; t->clears--; clear_run(g, c); drop(c.v); } else k++;
}
static void clear_all(GCtx *g) { while (g->nclr) clear_settle(g, g->clr[0].v->v.tex); }
static void so_stop(GCtx *g);
static u64 set_key_of(GView *const *rt, int n, const GView *ds) { const void *p[9] = { 0 }; for (int k = 0; k < n; k++) p[k] = rt[k]; p[8] = ds; return hash64(p, sizeof p); }
static void guess_drop(Guess *q) { for (int k = 0; k < 8; k++) drop(q->rt[k]); drop(q->ds); memset(q, 0, sizeof *q); }
static Guess *guess_find(GCtx *g, u64 key) { for (int k = 0; k < COUNT(g->guess); k++) if (g->guess[k].key == key && key) return &g->guess[k]; return NULL; }
static void guess_learn(GCtx *g) { // pass đang mở phải đóng chỉ vì đích rộng ra thêm: lần sau mở sẵn bộ đích rộng
    State *s = &g->s; bool grew = false; if (g->pass.ds && s->ds != g->pass.ds) return;
    if (!g->pass.ds && s->ds) grew = true;
    for (int k = 0; k < 8; k++) { GView *a = g->pass.rt[k], *b = k < s->nrt ? s->rt[k] : NULL; if (a && a != b) return; grew |= !a && b; }
    if (!grew) return;
    u64 key = set_key_of(g->pass.rt, g->pass.nrt, g->pass.ds); Guess *q = guess_find(g, key);
    if (!q) { q = &g->guess[0]; for (int k = 1; k < COUNT(g->guess); k++) if (g->guess[k].last < q->last) q = &g->guess[k]; guess_drop(q); q->key = key; }
    if (q->ds != s->ds || q->nrt != s->nrt || memcmp(q->rt, s->rt, sizeof q->rt)) { int score = q->score; guess_drop(q); q->key = key; q->score = MIN(score, 0); for (int k = 0; k < s->nrt; k++) q->rt[k] = hold(s->rt[k]); q->nrt = s->nrt; q->ds = hold(s->ds); }
    q->last = g->l->cur; q->score = MIN(q->score + 1, 4);
}
static bool z_writes(const GCtx *g) { const GDepth *z = &g->s.depth; const GView *v = g->s.ds; return v && ((z->test && z->write && !v->v.read_depth) || (z->stencil && z->wmask && !v->v.read_stencil && (v->v.tex->aspect & VK_IMAGE_ASPECT_STENCIL_BIT))); }
static bool z_reads(const GCtx *g) { const GDepth *z = &g->s.depth; return g->s.ds && (z->test || z->stencil); }
static u8 *z_note(GCtx *g, u64 key) { int k = (int)(key >> 7 & (COUNT(g->zbad) - 1)); if (g->zbad[k].key != key) { g->zbad[k].key = key; g->zbad[k].v = 0; } return &g->zbad[k].v; }
static void end_pass(GCtx *g) {
    if (!g->pass.open) return;
    if (g->pass.so) so_stop(g);
    for (int k = 0; k < 7; k++) seg_end(g, k);
    g->narrow = false; g->pass.open = false; g->d->vkCmdEndRendering(cb_of(g, MAIN));
    if (opt_on(OPT_GPU_VET)) gpu_mark(g->d, cb_of(g, MAIN), 0, 0, 0);
    g->dres = 0x3f; g->vres = true;
    if (g->pass.split) { bars_flush(g, BEF); if (g->bef) g->d->vkEndCommandBuffer(g->bef); g->bef = VK_NULL_HANDLE; }
    if (g->pass.guess >= 0) { Guess *q = &g->guess[g->pass.guess]; q->last = g->l->cur; if (g->pass.grown) opt_count(OPT_GPU_MERGE, 1); else q->score -= 2; } // đoán trật thì thôi mở sẵn cho tới khi thấy lại vài lần
    for (int k = 0; k < 8; k++) { drop(g->pass.rt[k]); g->pass.rt[k] = NULL; }
    drop(g->pass.ds); g->pass.ds = NULL;
}
// UAV-only D3D11 rasterization truncates the fractional viewport border,
// even with 16 forced samples. Clamp before converting invalid coordinates.
static u32 viewport_bound(float coord, u32 limit) {
    if (!(coord > 0.0f)) return 0;
    return coord >= (float)limit ? limit : (u32)coord;
}
static bool begin_pass(GCtx *g) {
    State *s = &g->s; GView *all[9], *rt[8] = { 0 }, *dv = s->ds; int n = 0, nrt = s->nrt, guess = -1; u32 w = ~0u, h = ~0u, layers = ~0u, samples = 0; PKey fm; memset(&fm, 0, sizeof fm);
    for (int k = 0; k < nrt; k++) rt[k] = s->rt[k];
    Guess *q = opt_on(OPT_GPU_MERGE) && (nrt || dv) ? guess_find(g, set_key_of(rt, nrt, dv)) : NULL;
    if (q && q->score > 0) { // chỉ nhận thêm đích cùng cỡ, cùng số mẫu, và lệnh vẽ này không đọc tới
        const GView *base = dv ? dv : rt[0]; for (int k = 0; k < nrt && !base; k++) base = rt[k];
        bool good = base != NULL; for (int k = 0; k < 9 && good; k++) {
            GView *v = k < 8 ? k < q->nrt ? q->rt[k] : NULL : q->ds; if (!v || v == dv || (k < nrt && v == rt[k])) continue;
            const GObj *o = &v->v.tex->o; good = v->w == base->w && v->h == base->h && v->v.layers == base->v.layers && v->v.tex->t.samples == base->v.tex->t.samples && !(o->line == g->l && o->main == g->l->cur && o->pid == g->pass.id + 1) && !v->v.read_depth && !v->v.read_stencil;
        }
        if (good) { guess = (int)(q - g->guess); nrt = q->nrt; dv = q->ds; for (int k = 0; k < nrt; k++) rt[k] = q->rt[k]; }
    }
    for (int k = 0; k < nrt; k++) if (rt[k]) { all[n++] = rt[k]; }
    int nc = n; if (dv) all[n++] = dv;
    for (int k = 0; k < n; k++) {
        u32 z = all[k]->v.tex->t.samples; w = MIN(w, all[k]->w); h = MIN(h, all[k]->h); layers = MIN(layers, all[k]->v.layers);
        if (samples && z != samples) return false;
        samples = z;
    }
    if (!n) { // không đích nào: kích thước lấy theo viewport
        w = h = 1; layers = 1; samples = s->rs.forced_samples ? s->rs.forced_samples : 1;
        const VkPhysicalDeviceLimits *lim = &g->d->props.limits;
        for (int k = 0; k < s->nvp; ++k) {
            const VkViewport *vp = &s->vp[k];
            u32 right = viewport_bound(vp->x + vp->width, lim->maxFramebufferWidth);
            u32 bottom = viewport_bound(vp->y + vp->height, lim->maxFramebufferHeight);
            w = MAX(w, right); h = MAX(h, bottom);
        }
    }
    VkClearValue cv[10]; bool has[10] = { 0 }, blank[9];
    for (int k = 0; k < n; k++) {
        bool full = all[k]->w == w && all[k]->h == h && all[k]->v.layers == layers; blank[k] = fresh(all[k]);
        if (k == nc && (all[k]->v.read_depth || all[k]->v.read_stencil)) full = false; // DSV chỉ đọc không xóa được trong pass: để clear chạy riêng qua view của nó
        if (full) { has[k] = clear_take(g, all[k], k < nc ? VK_IMAGE_ASPECT_COLOR_BIT : VK_IMAGE_ASPECT_DEPTH_BIT, &cv[k]); if (k == nc) has[9] = clear_take(g, all[k], VK_IMAGE_ASPECT_STENCIL_BIT, &cv[9]); }
        if (all[k]->v.tex->clears) blank[k] = false;
    }
    for (int k = 0; k < n; k++) att_use(g, all[k], k >= nc);
    bars_flush(g, MAIN); main_split(g);
    VkRenderingAttachmentInfo ca[8] = { 0 }, da, sa; int at = 0; memset(&da, 0, sizeof da); memset(&sa, 0, sizeof sa);
    for (int k = 0; k < nrt; k++) {
        ca[k].sType = VK_STRUCTURE_TYPE_RENDERING_ATTACHMENT_INFO; if (!rt[k]) continue;
        ca[k] = att_info(rt[k], false); fm.rt[k] = rt[k]->v.fmt;
        if (has[at] || blank[at]) { ca[k].loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR; if (has[at]) ca[k].clearValue = cv[at]; } // ảnh mới tinh: xóa về 0, trên GPU chia ô không tốn gì
        count_ops(g, rt[k], ca[k].loadOp, ca[k].storeOp, 0, 0, w, h, layers); g->pass.rt[k] = hold(rt[k]); at++;
    }
    VkRenderingInfo i = { .sType = VK_STRUCTURE_TYPE_RENDERING_INFO, .renderArea = { { 0, 0 }, { w, h } }, .layerCount = layers, .colorAttachmentCount = (u32)nrt, .pColorAttachments = ca };
    g->pass.zkeep = g->pass.zblind = g->pass.zw = g->pass.grown = false; g->pass.guess = guess; g->pass.moved = 0;
    if (dv) {
        VkImageAspectFlags a = dv->v.tex->aspect; da = att_info(dv, true); sa = da;
        bool ro = da.imageLayout == VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL; if (ro) da.storeOp = sa.storeOp = VK_ATTACHMENT_STORE_OP_NONE;
        if (!ro && (has[nc] || blank[nc])) { da.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR; if (has[nc]) da.clearValue = cv[nc]; }
        if (!ro && (has[9] || blank[nc])) { sa.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR; if (has[9]) sa.clearValue = cv[9]; }
        // Lệnh vẽ đầu không ghi depth, và lần trước cả pass cũng không: mở pass kiểu không lưu depth. Gặp lệnh cần ghi thì đóng pass mở lại, nên không bao giờ sai.
        if (!ro && !has[nc] && !has[9] && !blank[nc] && opt_on(OPT_GPU_LOAD) && s->ds && !z_writes(g)) {
            u8 bad = *z_note(g, set_key_of(rt, nrt, dv)); u64 saved = (u64)w * h * layers * samples * dv->v.tex->bytes;
            if (!(bad & 1)) { g->pass.zkeep = true; da.storeOp = sa.storeOp = VK_ATTACHMENT_STORE_OP_NONE; if (g->none_op && !(bad & 2) && !z_reads(g)) { g->pass.zblind = true; da.loadOp = sa.loadOp = VK_ATTACHMENT_LOAD_OP_NONE_EXT; saved *= 2; } opt_count(OPT_GPU_LOAD, saved); }
        }
        count_ops(g, dv, da.loadOp, da.storeOp, sa.loadOp, sa.storeOp, w, h, layers);
        if (a & VK_IMAGE_ASPECT_DEPTH_BIT) { i.pDepthAttachment = &da; fm.depth = dv->v.tex->t.fmt; } if (a & VK_IMAGE_ASPECT_STENCIL_BIT) { i.pStencilAttachment = &sa; fm.stencil = dv->v.tex->t.fmt; }
        g->pass.ds = hold(dv);
    }
    fm.nrt = (u8)nrt; fm.samples = (u8)samples;
    if (memcmp(&fm, &g->pass.fm, sizeof fm)) { g->pass.fm = fm; g->dirty |= D_PIPE; }
    if (g->planned.any && samples == 1 && (nrt || dv))
        g->narrow = area_apply(g->d, &i, g->planned, fm.rt, fm.depth, fm.stencil);
    if (opt_on(OPT_GPU_VET)) {
        GShader *sh = g->s.sh[SH_PS] ? g->s.sh[SH_PS] : g->s.sh[SH_VS];
        gpu_mark(g->d, cb_of(g, MAIN), 11, g->st.draws + 1, sh ? sh->hash : 0);
    }
    g->d->vkCmdBeginRendering(cb_of(g, MAIN), &i); g->st.passes++;
    g->pass.open = true; g->pass.nrt = nrt; g->pass.id++; g->pass.w = w; g->pass.h = h; g->pass.layers = layers; g->pass.samples = samples; g->dirty |= D_VP | D_SC | D_DEPTH | D_PIPE; g->dirty &= ~(u32)D_TARGETS;
    return true;
}
static void z_check(GCtx *g) { // pass đang mở mà không lưu (không nạp) depth, còn lệnh sắp tới thì cần
    if (!g->pass.open || !g->pass.zkeep || g->s.ds != g->pass.ds) return;
    bool w = z_writes(g), r = g->pass.zblind && z_reads(g); if (!w && !r) return;
    *z_note(g, set_key_of(g->pass.rt, g->pass.nrt, g->pass.ds)) |= (u8)(w | r << 1); end_pass(g); g->st.cuts++;
}
static bool pass_fits(GCtx *g) { // đích mới là tập con của pass đang mở thì vẽ tiếp được
    State *s = &g->s; if (!g->pass.open || (s->ds && s->ds != g->pass.ds)) return false;
    bool any = s->ds != NULL;
    for (int k = 0; k < 8; k++) { if (k < s->nrt && s->rt[k]) { any = true; if (s->rt[k] != g->pass.rt[k]) return false; } }
    if (!any) {
        if (g->pass.ds || g->pass.nrt || g->pass.samples != (s->rs.forced_samples ? s->rs.forced_samples : 1u)) return false;
        const VkPhysicalDeviceLimits *lim = &g->d->props.limits;
        for (int k = 0; k < s->nvp; k++)
            if (viewport_bound(s->vp[k].x + s->vp[k].width, lim->maxFramebufferWidth) > g->pass.w ||
                viewport_bound(s->vp[k].y + s->vp[k].height, lim->maxFramebufferHeight) > g->pass.h) return false;
        return true;
    }
    for (int k = 0; k < g->nclr; k++) for (int j = 0; j < 9; j++) { GView *v = j < 8 ? j < s->nrt ? s->rt[j] : NULL : s->ds; if (v && v->v.tex == g->clr[k].v->v.tex) return false; }
    return true;
}
static u32 live_mask(const GCtx *g) { u32 m = g->s.ds ? 256 : 0; for (int k = 0; k < g->s.nrt; k++) if (g->s.rt[k]) m |= 1u << k; return m; }

// ---- pipeline ----
static VkPipelineLayout layout_get(GCtx *g, const VkDescriptorSetLayout *set, u32 n, bool replay) {
    for (u32 i = 0; i < n; ++i) if (!set[i]) return VK_NULL_HANDLE;
    u64 key = hash64(set, n * sizeof *set) + n + (replay ? 8u : 0u); VkPipelineLayout h = VK_NULL_HANDLE; for (int k = 0; k < g->npl; k++) if (g->pl[k].key == key) return g->pl[k].h;
    // One descriptor set denotes a compute layout. Keep async and inline layouts compatible.
    VkPushConstantRange pc = replay ? (VkPushConstantRange){ VK_SHADER_STAGE_VERTEX_BIT, 0, 4 }
                                    : (VkPushConstantRange){ VK_SHADER_STAGE_COMPUTE_BIT, 0, 128 };
    VkPipelineLayoutCreateInfo i = { VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, NULL, 0, n, set, n == 1 || replay, (n == 1 || replay) ? &pc : NULL }; if (g->d->vkCreatePipelineLayout(g->d->h, &i, NULL, &h) != VK_SUCCESS) return VK_NULL_HANDLE;
    if (g->npl == g->cpl) { int cap = g->cpl ? g->cpl * 2 : 64; void *t = realloc(g->pl, (size_t)cap * sizeof *g->pl); if (!t) return h; g->pl = t; g->cpl = cap; }
    g->pl[g->npl].key = key; g->pl[g->npl++].h = h; return h;
}
static u32 layout_sets(Dev *d, GShader *const *s, VkDescriptorSetLayout set[4]) {
    VkDescriptorSetLayout none = dsl_get(d, NULL, 0); VkDescriptorSetLayoutBinding lb[SLOTS * 2 + 2]; u32 n = 2;
    set[0] = s[SH_PS] ? s[SH_PS]->dsl : none; set[1] = s[SH_VS]->dsl; set[2] = s[SH_GS] ? s[SH_GS]->dsl : none; set[3] = none;
    if (s[SH_GS]) n = 3;
    if (s[SH_HS] && s[SH_DS]) { n = 4; set[3] = s[SH_HS]->nb && s[SH_DS]->nb ? dsl_get(d, lb, bind_list(s[SH_DS], lb, bind_list(s[SH_HS], lb, 0))) : s[SH_DS]->nb ? s[SH_DS]->dsl : s[SH_HS]->dsl; }
    return n;
}
static VkPipelineLayout gfx_layout(GCtx *g, const PKey *key) {
    // Match the async pipeline. Dormant HS/DS must not keep set 3 live
    // while non-patch draws consume the descriptor dirty bits.
    GShader *active[5];
    for (int i = 0; i < 5; ++i) active[i] = key->sh[i] ? g->s.sh[i] : NULL;
    VkDescriptorSetLayout set[4]; u32 n = layout_sets(g->d, active, set);
    return layout_get(g, set, n, active[SH_VS]->replay_stride);
}
// Derive both async pipeline bindings and draw bindings from the same layout
// and VS. A sparse slot (even 31) costs just one Vulkan binding. Missing
// locations share one extra binding, never a reserved application slot.
typedef struct { u32 attrs, slots, missing; } VertexInputs;
static VertexInputs vertex_inputs(const Vi *vi, u32 mask) {
    VertexInputs v = { .missing = mask };
    for (int j = 0; j < vi->n && j < NATTR && v.missing; j++) {
        const GAttr *a = &vi->a[j];
        if (a->slot >= NVB || a->loc >= 32 || !(v.missing & (1u << a->loc))) continue;
        v.attrs |= 1u << j;
        v.slots |= 1u << a->slot;
        v.missing &= ~(1u << a->loc);
    }
    return v;
}
static VkPipeline pipe_build(Dev *d, GShader *const *s, const Vi *vi, const PKey *k, VkPipelineLayout lay) {
    VkPipelineShaderStageCreateInfo st[5]; u32 ns = 0; VkPipeline h = VK_NULL_HANDLE;
    for (int j = 0; j < 5; j++) if (k->sh[j]) st[ns++] = (VkPipelineShaderStageCreateInfo){ .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = stage_bit(j), .module = s[j]->mod, .pName = "main" };
    u32 mask = s[SH_VS]->in_mask;
    VertexInputs inputs = vertex_inputs(vi, mask);
    u32 nbind = (u32)__builtin_popcount(inputs.slots) + (inputs.missing != 0);
    const VkPhysicalDeviceLimits *limits = &d->props.limits;
    if (inputs.missing != k->zero_in || nbind > NVB || nbind > limits->maxVertexInputBindings ||
        (limits->maxVertexInputAttributes < 32 && (mask >> limits->maxVertexInputAttributes))) return VK_NULL_HANDLE;
    VkVertexInputAttributeDescription at[32]; VkVertexInputBindingDescription bd[NVB]; VkVertexInputBindingDivisorDescriptionEXT dv[NVB]; u32 na = 0, nb = 0, nd = 0, seen = 0;
    for (u32 bits = inputs.attrs; bits; bits &= bits - 1) {
        const GAttr *a = &vi->a[__builtin_ctz(bits)];
        u32 bit = 1u << a->slot, binding = (u32)__builtin_popcount(inputs.slots & (bit - 1));
        at[na++] = (VkVertexInputAttributeDescription){ a->loc, binding, a->fmt, a->off };
        if (seen & bit) continue;
        seen |= bit; bd[nb++] = (VkVertexInputBindingDescription){ binding, 0, a->instance ? VK_VERTEX_INPUT_RATE_INSTANCE : VK_VERTEX_INPUT_RATE_VERTEX };
        if (a->instance && a->step != 1 && d->vertex_divisor) dv[nd++] = (VkVertexInputBindingDivisorDescriptionEXT){ binding, a->step };
    }
    if (inputs.missing) {
        u32 zero = nb;
        bd[nb++] = (VkVertexInputBindingDescription){ zero, 0, VK_VERTEX_INPUT_RATE_VERTEX };
        for (u32 bits = inputs.missing; bits; bits &= bits - 1) {
            u32 l = (u32)__builtin_ctz(bits);
            at[na++] = (VkVertexInputAttributeDescription){ l, zero, s[SH_VS]->in_type[l] == 1 ? VK_FORMAT_R32G32B32A32_UINT : s[SH_VS]->in_type[l] == 2 ? VK_FORMAT_R32G32B32A32_SINT : VK_FORMAT_R32G32B32A32_SFLOAT, 0 };
        }
    }
    VkPipelineVertexInputDivisorStateCreateInfoEXT vd = { VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_DIVISOR_STATE_CREATE_INFO_EXT, NULL, nd, dv };
    VkPipelineVertexInputStateCreateInfo vs = { VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO, nd ? &vd : NULL, 0, nb, bd, na, at };
    static const VkPrimitiveTopology tops[] = { VK_PRIMITIVE_TOPOLOGY_POINT_LIST,
        VK_PRIMITIVE_TOPOLOGY_LINE_LIST, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST, VK_PRIMITIVE_TOPOLOGY_PATCH_LIST,
        VK_PRIMITIVE_TOPOLOGY_LINE_LIST_WITH_ADJACENCY, VK_PRIMITIVE_TOPOLOGY_LINE_STRIP_WITH_ADJACENCY,
        VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST_WITH_ADJACENCY, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP_WITH_ADJACENCY };
    if (k->topo>=COUNT(tops)) return VK_NULL_HANDLE;
    VkPipelineInputAssemblyStateCreateInfo ia = { VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO, NULL, 0, tops[k->topo], false };
    VkPipelineTessellationStateCreateInfo ts = { VK_STRUCTURE_TYPE_PIPELINE_TESSELLATION_STATE_CREATE_INFO, NULL, 0, k->patch ? k->patch : 1 };
    VkPipelineViewportStateCreateInfo vp = { .sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO };
    const GShader *last = s[k->sh[SH_GS] ? SH_GS : k->sh[SH_DS] ? SH_DS : SH_VS]; // SO_NO_RASTERIZED_STREAM: chỉ ghi ra luồng
    VkPipelineRasterizationStateCreateInfo rs = { .sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO, .depthClampEnable = k->clamp, .rasterizerDiscardEnable = last->xfb && !last->has_pos, .polygonMode = k->wire ? VK_POLYGON_MODE_LINE : VK_POLYGON_MODE_FILL, .lineWidth = 1 };
    VkPipelineMultisampleStateCreateInfo ms = { .sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO, .rasterizationSamples = (VkSampleCountFlagBits)k->samples, .pSampleMask = &k->sample_mask, .alphaToCoverageEnable = k->a2c,
        .sampleShadingEnable = k->sh[SH_PS] && s[SH_PS]->sample_rate && d->f.sampleRateShading, .minSampleShading = 1 };
    VkPipelineDepthStencilStateCreateInfo ds = { .sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO }; VkPipelineColorBlendAttachmentState cb[8];
    for (int j = 0; j < k->nrt; j++) cb[j] = (VkPipelineColorBlendAttachmentState){ k->bl[j].on, (VkBlendFactor)k->bl[j].src, (VkBlendFactor)k->bl[j].dst, (VkBlendOp)k->bl[j].op, (VkBlendFactor)k->bl[j].srca, (VkBlendFactor)k->bl[j].dsta, (VkBlendOp)k->bl[j].opa, k->bl[j].mask };
    VkPipelineColorBlendStateCreateInfo bs = { .sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO, .logicOpEnable = k->logic != 0, .logicOp = (VkLogicOp)(k->logic ? k->logic - 1 : 0), .attachmentCount = k->nrt, .pAttachments = cb };
    static const VkDynamicState dy[] = { VK_DYNAMIC_STATE_VIEWPORT_WITH_COUNT, VK_DYNAMIC_STATE_SCISSOR_WITH_COUNT, VK_DYNAMIC_STATE_BLEND_CONSTANTS, VK_DYNAMIC_STATE_STENCIL_REFERENCE, VK_DYNAMIC_STATE_STENCIL_COMPARE_MASK, VK_DYNAMIC_STATE_STENCIL_WRITE_MASK,
        VK_DYNAMIC_STATE_DEPTH_BIAS, VK_DYNAMIC_STATE_CULL_MODE, VK_DYNAMIC_STATE_FRONT_FACE, VK_DYNAMIC_STATE_PRIMITIVE_TOPOLOGY, VK_DYNAMIC_STATE_PRIMITIVE_RESTART_ENABLE, VK_DYNAMIC_STATE_DEPTH_TEST_ENABLE, VK_DYNAMIC_STATE_DEPTH_WRITE_ENABLE,
        VK_DYNAMIC_STATE_DEPTH_COMPARE_OP, VK_DYNAMIC_STATE_STENCIL_TEST_ENABLE, VK_DYNAMIC_STATE_STENCIL_OP, VK_DYNAMIC_STATE_DEPTH_BIAS_ENABLE, VK_DYNAMIC_STATE_VERTEX_INPUT_BINDING_STRIDE };
    VkPipelineDynamicStateCreateInfo di = { VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO, NULL, 0, COUNT(dy), dy };
    VkPipelineRenderingCreateInfo ri = { VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO, NULL, 0, k->nrt, k->rt, k->depth, k->stencil };
    VkGraphicsPipelineCreateInfo i = { .sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, .pNext = &ri, .stageCount = ns, .pStages = st, .pVertexInputState = &vs, .pInputAssemblyState = &ia, .pTessellationState = k->sh[SH_HS] ? &ts : NULL,
        .pViewportState = &vp, .pRasterizationState = &rs, .pMultisampleState = &ms, .pDepthStencilState = &ds, .pColorBlendState = &bs, .pDynamicState = &di, .layout = lay };
    VkResult e = d->vkCreateGraphicsPipelines(d->h, d->cache, 1, &i, NULL, &h); if (e != VK_SUCCESS) { fprintf(stderr, "vigil-run: driver không dựng được pipeline (%d)\n", e); return VK_NULL_HANDLE; }
    return h;
}

// ---- dựng pipeline trước ở luồng nền ----
// Mỗi pipeline từng dựng được ghi lại theo NỘI DUNG shader (không theo con trỏ) cộng trạng thái, cất xuống đĩa. Lần chạy sau, đủ mặt các shader của một bản ghi là dựng luôn ở luồng nền,
// tới lúc vẽ chỉ việc lấy ra. Compute thì chỉ cần shader nên dựng trước được ngay từ lần đầu. Không bao giờ bỏ lệnh vẽ: chưa có thì dựng tại chỗ như cũ.
typedef struct { u64 sh[5]; PKey k; Vi vi; } PRec;
typedef struct { PRec r; u64 key; u32 next[5]; } PRow;
typedef struct Job { Pending *pending; struct Job *next, *same; u64 key; Dev *d; GShader *sh[6]; PKey k; Vi vi; VkPipeline h; int state; bool queued; } Job; // state: 0 chờ, 1 đang dựng, 2 xong, 3 đã lấy (dùng lại được khi shader được tạo lại)
static struct { pthread_mutex_t mu; pthread_cond_t work, done; Job *head, **tail, *by[1024]; GShader *live[1024]; PRow *row; u32 n, cap, first[1024]; FILE *f; int crew; bool tried; struct { u64 key; VkPipelineLayout h; } *lay; int nlay, clay, queued, limit; } ah = { PTHREAD_MUTEX_INITIALIZER, PTHREAD_COND_INITIALIZER, PTHREAD_COND_INITIALIZER, NULL, NULL, { 0 }, { 0 }, NULL, 0, 0, { 0 }, NULL, 0, false, NULL, 0, 0, 0, 0 };
static VkPipeline compute_build(Dev *d, const GShader *h, VkPipelineLayout lay) {
    VkComputePipelineCreateInfo i = { .sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO, .stage = { .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_COMPUTE_BIT, .module = h->mod, .pName = "main" }, .layout = lay };
    VkPipeline p = VK_NULL_HANDLE; if (d->vkCreateComputePipelines(d->h, d->cache, 1, &i, NULL, &p) != VK_SUCCESS) { fprintf(stderr, "vigil-run: driver không dựng được compute pipeline\n"); p = VK_NULL_HANDLE; } return p;
}
static VkPipelineLayout ahead_layout(Dev *d, const VkDescriptorSetLayout *set, u32 n, bool replay) { // giữ ah.mu
    for (u32 i = 0; i < n; ++i) if (!set[i]) return VK_NULL_HANDLE;
    u64 key = hash64(set, n * sizeof *set) + n + (replay ? 8u : 0u); for (int k = 0; k < ah.nlay; k++) if (ah.lay[k].key == key) return ah.lay[k].h;
    // One descriptor set denotes a compute layout. Keep async and inline layouts compatible.
    VkPushConstantRange pc = replay ? (VkPushConstantRange){ VK_SHADER_STAGE_VERTEX_BIT, 0, 4 }
                                    : (VkPushConstantRange){ VK_SHADER_STAGE_COMPUTE_BIT, 0, 128 };
    VkPipelineLayoutCreateInfo i = { VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, NULL, 0, n, set, n == 1 || replay, (n == 1 || replay) ? &pc : NULL }; VkPipelineLayout h = VK_NULL_HANDLE; if (d->vkCreatePipelineLayout(d->h, &i, NULL, &h) != VK_SUCCESS) return VK_NULL_HANDLE;
    if (ah.nlay == ah.clay) { int cap = ah.clay ? ah.clay * 2 : 64; void *t = realloc(ah.lay, (size_t)cap * sizeof *ah.lay); if (!t) return h; ah.lay = t; ah.clay = cap; }
    ah.lay[ah.nlay].key = key; ah.lay[ah.nlay++].h = h; return h;
}
static VkPipeline build_variant(Job *j, VkPipelineLayout lay) {
    GShader tmp[2] = {0}, *sh[6];
    memcpy(sh, j->sh, sizeof sh);
    Dev *d = j->d;
    VkPipeline h = VK_NULL_HANDLE;
    for (int i = 0; i < 2; i++) {
        int stage = i ? SH_PS : SH_VS;
        GShader *v = sh[stage];
        if (!v || !v->base) continue;
        Shader x = {0};
        if (!v->build(d, v->data, &x)) goto end;
        VkShaderModuleCreateInfo ci = { VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, NULL, 0, x.words * 4, x.code };
        VkResult r = d->vkCreateShaderModule(d->h, &ci, NULL, &tmp[i].mod);
        free(x.code); free(x.res);
        if (r != VK_SUCCESS) { tmp[i].mod = VK_NULL_HANDLE; goto end; }
        tmp[i].in_mask = v->in_mask; tmp[i].out_mask = v->out_mask;
        memcpy(tmp[i].in_type, v->in_type, sizeof v->in_type);
        sh[stage] = &tmp[i];
    }
    h = pipe_build(d, sh, &j->vi, &j->k, lay);
end:
    for (int i = 0; i < 2; i++) if (tmp[i].mod) d->vkDestroyShaderModule(d->h, tmp[i].mod, NULL);
    return h;
}
static void *ahead_loop(void *arg) {
    if (opt_on(OPT_GPU_CREW) && nice(5) == -1) { }
    compile_role();
    (void)arg; pthread_mutex_lock(&ah.mu);
    for (;;) {
        Job *j = ah.head; if (!j) { pthread_cond_wait(&ah.work, &ah.mu); continue; }
        ah.queued--; ah.head = j->next; j->next = NULL; j->queued = false; if (!ah.head) ah.tail = &ah.head;
        if (j->state != 0) continue;
        j->state = 1; const bool cs = j->sh[SH_CS] != NULL; VkDescriptorSetLayout set[4]; pthread_mutex_unlock(&ah.mu); u32 n = 1; if (cs) set[0] = j->sh[SH_CS]->dsl; else n = layout_sets(j->d, j->sh, set);
        pthread_mutex_lock(&ah.mu); VkPipelineLayout lay = ahead_layout(j->d, set, n, !cs && j->sh[SH_VS]->replay_stride); pthread_mutex_unlock(&ah.mu);
        VkPipeline h = !lay ? VK_NULL_HANDLE : j->pending ? build_variant(j, lay) : cs ? compute_build(j->d, j->sh[SH_CS], lay) : pipe_build(j->d, j->sh, &j->vi, &j->k, lay);
        for (int k = 0; k < NSTAGE; k++) drop(j->sh[k]); // có thể hủy shader, nên phải nằm ngoài khóa
        if (j->pending) {
            j->pending->h = h;
            atomic_store(&j->pending->done, true);
            pending_drop(j->d, j->pending);
            free(j);
            pthread_mutex_lock(&ah.mu);
            continue;
        }
        pthread_mutex_lock(&ah.mu); memset(j->sh, 0, sizeof j->sh); j->h = h; j->state = 2; pthread_cond_broadcast(&ah.done); opt_count(OPT_GPU_ASYNC, 0);
    }
    return NULL;
}
static bool try_hold(GShader *s) { int n = atomic_load(&s->o.refs); while (n > 0) if (atomic_compare_exchange_weak(&s->o.refs, &n, n + 1)) return true; return false; } // shader đang chờ hủy thì thôi
static bool job_busy(const Job *j) { return j && j->state != 3; }
static Job *job_find(const Dev *d, u64 key) { for (Job *j = ah.by[key & 1023]; j; j = j->same) if (j->key == key && j->d == d) return j; return NULL; }
static void ahead_wake(void) {
    if (!ah.limit)
        ah.limit = compile_workers((int)sysconf(_SC_NPROCESSORS_ONLN), false);
    if (ah.crew < ah.limit && (ah.crew == 0 || ah.queued >= ah.crew)) {
        pthread_t t;
        pthread_attr_t a;
        pthread_attr_init(&a);
        pthread_attr_setstacksize(&a, 4u << 20);
        pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED);
        if (!role_create(&t, &a, ahead_loop, NULL)) compile_peak(VC_THREADS, ++ah.crew);
        pthread_attr_destroy(&a);
    }
    pthread_cond_signal(&ah.work);
}
static Pending *queue_variant(GCtx *g, const PKey *k) {
    Pending *p = calloc(1, sizeof *p);
    Job *j = calloc(1, sizeof *j);
    if (!p || !j) { free(p); free(j); return NULL; }
    atomic_init(&p->refs, 2); atomic_init(&p->done, false);
    j->pending = p; j->d = g->d; j->k = *k; j->vi = g->vi[k->vi];
    for (int i = 0; i < 5; i++) if (k->sh[i]) j->sh[i] = hold(g->s.sh[i]);
    pthread_mutex_lock(&ah.mu);
    ahead_wake();
    if (ah.crew) {
        if (!ah.tail) ah.tail = &ah.head;
        *ah.tail = j; ah.tail = &j->next; ah.queued++;
        compile_peak(VC_QUEUE_PEAK, ah.queued);
        pthread_mutex_unlock(&ah.mu);
        return p;
    }
    pthread_mutex_unlock(&ah.mu);
    for (int i = 0; i < 5; i++) drop(j->sh[i]);
    free(j); free(p); return NULL;
}
static void job_put(Dev *d, u64 key, GShader *const sh[6], const PKey *k, const Vi *vi) { // giữ ah.mu; nhận luôn các lượt giữ shader. Không nhận được thì trả lại ở nơi gọi
    Job *j = job_find(d, key); const bool old = j != NULL; if (!j && !(j = calloc(1, sizeof *j))) return;
    j->key = key; j->d = d; j->state = 0; memcpy(j->sh, sh, sizeof j->sh); if (k) j->k = *k;
    if (vi) j->vi = *vi;
    if (!old) { j->same = ah.by[key & 1023]; ah.by[key & 1023] = j; }
    if (!j->queued) { if (!ah.tail) ah.tail = &ah.head; *ah.tail = j; ah.tail = &j->next; j->queued = true; ah.queued++; }
    compile_peak(VC_QUEUE_PEAK, ah.queued);
    ahead_wake();
}
static void row_put(const PRec *r, u64 key) { // giữ ah.mu
    if (ah.n == ah.cap) { u32 cap = ah.cap ? ah.cap * 2 : 256; PRow *t = realloc(ah.row, cap * sizeof *t); if (!t) return; ah.row = t; ah.cap = cap; }
    PRow *w = &ah.row[ah.n]; w->r = *r; w->key = key; for (int k = 0; k < 5; k++) { u32 *h = &ah.first[(r->sh[k] >> 20 ^ (u64)k) & 1023]; w->next[k] = r->sh[k] ? *h : 0; if (r->sh[k]) *h = (ah.n + 1) << 3 | (u32)k; }
    ah.n++;
}
typedef struct { char magic[8]; u32 size, api; } KeyHead;
static void keys_open(void) { // giữ ah.mu. Tệp theo từng chương trình: [đầu][băm, bản ghi]...
    ah.tried = true; struct stat st; char name[4200] = "", path[1300]; if (!opt_on(OPT_GPU_PCACHE) || !*vg_root || stat(vg_root, &st)) return;
    u64 id = 1; FILE *c = fopen("/proc/self/cmdline", "r"); size_t n = c ? fread(name, 1, sizeof name - 1, c) : 0; if (c) fclose(c);
    for (size_t a = 0; a < n; a += strlen(name + a) + 1) { size_t z = strlen(name + a); if (z > 4 && !strcasecmp(name + a + z - 4, ".exe")) { id = hash64(name + a, z); if (!stat(name + a, &st)) id ^= (u64)st.st_size * 0x9E3779B97F4A7C15ull; break; } }
    snprintf(path, sizeof path, "%s/ProgramData", vg_root); mkdir(path, 0755); snprintf(path, sizeof path, "%s/ProgramData/vigil-khoa-%016llx.bin", vg_root, (unsigned long long)id);
    const KeyHead want = { "VGLKHOA", sizeof(PRec), 1 }; KeyHead h; FILE *f = fopen(path, "rb"); bool ok = f && fread(&h, sizeof h, 1, f) == 1 && !memcmp(&h, &want, sizeof h); long end = sizeof h;
    if (ok) for (PRec r; ah.n < 20000;) { u64 key; if (fread(&key, 8, 1, f) != 1 || fread(&r, sizeof r, 1, f) != 1 || hash64(&r, sizeof r) != key) break; row_put(&r, key); end = ftell(f); }
    if (f) fclose(f);
    if (ok && truncate(path, end)) ok = false; // bỏ phần ghi dở lần trước
    ah.f = fopen(path, ok ? "ab" : "wb"); if (ah.f && !ok) fwrite(&want, sizeof want, 1, ah.f);
}
static u64 cs_key(const GShader *s) { return s->hash * 0xD6E8FEB86659FD93ull | 1; }
static void ahead_add(GShader *g) {
    GShader *give[64][6]; int ng = 0; pthread_mutex_lock(&ah.mu); if (!ah.tried) keys_open();
    g->peer = ah.live[g->hash >> 20 & 1023]; ah.live[g->hash >> 20 & 1023] = g; g->listed = true;
    if (opt_on(OPT_GPU_ASYNC) && g->stage == SH_CS) { if (!job_busy(job_find(g->d, cs_key(g)))) { GShader *sh[6] = { 0 }; sh[SH_CS] = hold(g); job_put(g->d, cs_key(g), sh, NULL, NULL); } }
    else if (opt_on(OPT_GPU_ASYNC)) for (u32 at = ah.first[(g->hash >> 20 ^ (u64)g->stage) & 1023]; at; at = ah.row[(at >> 3) - 1].next[at & 7]) {
        const PRow *w = &ah.row[(at >> 3) - 1]; if ((int)(at & 7) != g->stage || w->r.sh[g->stage] != g->hash || job_busy(job_find(g->d, w->key))) continue;
        GShader *sh[6] = { 0 }; bool all = true;
        for (int k = 0; k < 5 && all; k++) if (w->r.sh[k]) { GShader *p = ah.live[w->r.sh[k] >> 20 & 1023]; while (p && !(p->hash == w->r.sh[k] && p->stage == k && p->d == g->d && try_hold(p))) p = p->peer; sh[k] = p; all = p != NULL; }
        if (all) job_put(g->d, w->key, sh, &w->r.k, &w->r.vi); else if (ng < COUNT(give)) memcpy(give[ng++], sh, sizeof sh);
    }
    pthread_mutex_unlock(&ah.mu); for (int k = 0; k < ng; k++) for (int j = 0; j < 6; j++) drop(give[k][j]);
}
static void ahead_del(GShader *g) { if (!g->listed) return; pthread_mutex_lock(&ah.mu); for (GShader **p = &ah.live[g->hash >> 20 & 1023]; *p; p = &(*p)->peer) if (*p == g) { *p = g->peer; break; } pthread_mutex_unlock(&ah.mu); }
static VkPipeline ahead_take(GCtx *g, u64 key) { // có sẵn, hoặc đang dựng dở thì chờ nốt; còn nằm trong hàng thì tự dựng cho nhanh
    if (!opt_on(OPT_GPU_ASYNC)) return VK_NULL_HANDLE;
    VkPipeline h = VK_NULL_HANDLE; GShader *sh[6] = { 0 }; pthread_mutex_lock(&ah.mu); Job *j = job_find(g->d, key);
    if (j) { while (j->state == 1) pthread_cond_wait(&ah.done, &ah.mu); if (j->state == 2) { h = j->h; j->h = VK_NULL_HANDLE; } else if (j->state == 0) { memcpy(sh, j->sh, sizeof sh); memset(j->sh, 0, sizeof j->sh); } j->state = 3; }
    pthread_mutex_unlock(&ah.mu); for (int k = 0; k < 6; k++) drop(sh[k]);
    if (h) g->st.ready++;
    return h;
}
static void pipe_time(GCtx *g, u64 t0) { u64 t = now_ns() - t0; g->st.pipe_ns += t; if (t > g->st.hitch) g->st.hitch = t; }
static VkPipeline pipe_get(GCtx *g, const PKey *k, VkPipelineLayout lay) {
    PRec r; memset(&r, 0, sizeof r); r.k = *k; r.k.vi = 0; r.vi = g->vi[k->vi]; for (int j = 0; j < 5; j++) if (k->sh[j]) { r.sh[j] = g->s.sh[j]->hash; r.k.sh[j] = 1; }
    u64 key = hash64(&r, sizeof r), t0 = now_ns(); VkPipeline h = ahead_take(g, key); if (h) { pipe_time(g, t0); return h; }
    h = pipe_build(g->d, g->s.sh, &g->vi[k->vi], k, lay); g->st.pipes++; pipe_time(g, t0); if (!h || !opt_on(OPT_GPU_PCACHE)) return h;
    pthread_mutex_lock(&ah.mu); bool have = false; for (int j = 0; j < 5 && !have; j++) if (r.sh[j]) { for (u32 at = ah.first[(r.sh[j] >> 20 ^ (u64)j) & 1023]; at && !have; at = ah.row[(at >> 3) - 1].next[at & 7]) have = ah.row[(at >> 3) - 1].key == key; break; }
    if (!have && ah.n < 20000) { row_put(&r, key); if (ah.f) { fwrite(&key, 8, 1, ah.f); fwrite(&r, sizeof r, 1, ah.f); fflush(ah.f); } }
    pthread_mutex_unlock(&ah.mu); return h;
}
static bool pipe_bind(GCtx *g, const PKey *preview) {
    State *s = &g->s; PKey k = preview ? *preview : g->pass.fm; Dev *d = g->d;
    if (g->vi_dirty) {
        Vi v; memset(&v, 0, sizeof v); v.n = s->nattr; memcpy(v.a, s->attr, (size_t)s->nattr * sizeof *v.a); int j = 0; while (j < g->nvi && memcmp(&g->vi[j], &v, sizeof v)) j++;
        if (j == g->nvi) { if (g->nvi == g->cvi) { int cap = g->cvi ? g->cvi * 2 : 16; Vi *t = realloc(g->vi, (size_t)cap * sizeof *t); if (!t) return false; g->vi = t; g->cvi = cap; } g->vi[g->nvi++] = v; }
        g->vi_now = (u32)j; g->vi_dirty = false;
    }
    for (int j = 0; j < 5; j++) k.sh[j] = s->sh[j] ? s->sh[j]->id : 0;
    k.vi = g->vi_now;
    // Pipeline GS phải giữ đủ đỉnh lân cận ngay lúc biên dịch trên GPU di động.
    if (s->topo>=VK_PRIMITIVE_TOPOLOGY_LINE_LIST_WITH_ADJACENCY &&
        s->topo<=VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP_WITH_ADJACENCY)
        k.topo=(u8)(4+s->topo-VK_PRIMITIVE_TOPOLOGY_LINE_LIST_WITH_ADJACENCY);
    else k.topo = s->topo == VK_PRIMITIVE_TOPOLOGY_POINT_LIST ? 0 :
        s->topo == VK_PRIMITIVE_TOPOLOGY_PATCH_LIST ? 3 :
        s->topo == VK_PRIMITIVE_TOPOLOGY_LINE_LIST || s->topo == VK_PRIMITIVE_TOPOLOGY_LINE_STRIP ? 1 : 2;
    if (k.topo == 3) { if (!s->sh[SH_HS] || !s->sh[SH_DS]) return false; k.patch = (u8)s->patch; } else k.sh[SH_HS] = k.sh[SH_DS] = 0;
    VertexInputs inputs = vertex_inputs(&g->vi[k.vi], s->sh[SH_VS]->in_mask);
    k.zero_in = inputs.missing; k.sample_mask = k.samples > 1 ? s->blend.sample_mask & (u32)((1ull << k.samples) - 1) : s->blend.sample_mask & 1; k.a2c = s->blend.a2c;
    k.wire = s->rs.wire && d->f.fillModeNonSolid; k.clamp = !s->rs.depth_clip && d->f.depthClamp; k.logic = s->blend.logic && d->f.logicOp ? (u8)(s->blend.op + 1) : 0;
    u32 live = live_mask(g), out = s->sh[SH_PS] ? s->sh[SH_PS]->out_mask : 0;
    for (int j = 0; j < k.nrt; j++) {
        int r = s->blend.independent ? j : 0; if (!k.rt[j] || !(live >> j & 1) || !(out >> j & 1)) continue; // PS không ghi, hoặc đích đã bị gỡ: giữ nguyên ảnh
        k.bl[j].mask = s->blend.rt[r].mask;
        if (s->blend.rt[r].on && s->blend.rt[r].mask && (fmt_feat(d, k.rt[j]) & VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BLEND_BIT)) { k.bl[j].on = 1; k.bl[j].src = s->blend.rt[r].src; k.bl[j].dst = s->blend.rt[r].dst; k.bl[j].op = s->blend.rt[r].op; k.bl[j].srca = s->blend.rt[r].srca; k.bl[j].dsta = s->blend.rt[r].dsta; k.bl[j].opa = s->blend.rt[r].opa; }
    }
    g->wait_variant = false;
    // Giữ pipeline chung đến khi GPU dùng xong.
    if (s->sh[SH_VS]->base || (s->sh[SH_PS] && s->sh[SH_PS]->base)) {
        u64 id = hash64(&k, sizeof k);
        Pipe **slot = &g->pt[id & (COUNT(g->pt) - 1)], *v = *slot;
        while (v && (v->hash != id || memcmp(&k, &v->key, sizeof k))) v = v->next;
        if (!v && (v = calloc(1, sizeof *v))) {
            v->hash = id; v->key = k; v->pending = queue_variant(g, &k);
            v->next = *slot; *slot = v; g->npipe++;
        }
        if (v) {
            v->last = g->l->cur;
            if (v->pending && atomic_load(&v->pending->done)) {
                v->h = v->pending->h; v->pending->h = VK_NULL_HANDLE;
                pending_drop(d, v->pending); v->pending = NULL;
            }
        }
        if (!v || !v->h) {
            for (int i = 0; i < 5; i++) if (k.sh[i] && s->sh[i]->base) k.sh[i] = s->sh[i]->base->id;
            g->wait_variant = v && v->pending;
            opt_count(OPT_GPU_COMMON, 0);
        }
    }
    VkPipelineLayout lay = gfx_layout(g, &k); if (!lay) return false;
    u64 h = hash64(&k, sizeof k); Pipe **b = &g->pt[h & (COUNT(g->pt) - 1)], *p = *b; while (p && (p->hash != h || memcmp(&p->key, &k, sizeof k))) p = p->next;
    if (!p) { p = calloc(1, sizeof *p); if (!p) return false; p->hash = h; p->key = k; p->h = lay ? pipe_get(g, &k, lay) : VK_NULL_HANDLE; p->next = *b; *b = p; g->npipe++; }
    p->last = g->l->cur; if (!p->h) return false;
    if (preview) return true;
    // A VS change alone may change which IA slots are fetched. A preview
    // must never replace the binding map of the active command buffer.
    if (g->vb_slots != inputs.slots || g->vb_zero != (inputs.missing != 0)) {
        g->vb_slots = inputs.slots; g->vb_zero = inputs.missing != 0; g->dirty |= D_VB;
    }
    if (p->h != g->pipe_now) { if (g->pass.so) so_stop(g); d->vkCmdBindPipeline(cb_of(g, MAIN), VK_PIPELINE_BIND_POINT_GRAPHICS, p->h); g->pipe_now = p->h; }
    if (lay != g->lay_now) { g->lay_now = lay; memset(g->set_on, 0, 4); g->dset |= 0x1f; } // layout khác thì mọi set coi như chưa gắn
    return true;
}

// ---- descriptor ----
typedef union { VkDescriptorImageInfo i; VkDescriptorBufferInfo b; VkBufferView t; u64 raw[3]; } DInfo;
_Static_assert(sizeof(DInfo) == sizeof(VkDescriptorImageInfo) && sizeof(DInfo) == sizeof(VkDescriptorBufferInfo), "descriptor array stride");
static const VkImageViewType dim_view[] = { [DIM_1D] = VK_IMAGE_VIEW_TYPE_1D, [DIM_1DA] = VK_IMAGE_VIEW_TYPE_1D_ARRAY, [DIM_2D] = VK_IMAGE_VIEW_TYPE_2D, [DIM_2DA] = VK_IMAGE_VIEW_TYPE_2D_ARRAY, [DIM_2DMS] = VK_IMAGE_VIEW_TYPE_2D, [DIM_2DMSA] = VK_IMAGE_VIEW_TYPE_2D_ARRAY,
    [DIM_3D] = VK_IMAGE_VIEW_TYPE_3D, [DIM_CUBE] = VK_IMAGE_VIEW_TYPE_CUBE, [DIM_CUBEA] = VK_IMAGE_VIEW_TYPE_CUBE_ARRAY };
static VkDescriptorSet set_alloc(GCtx *g, VkDescriptorSetLayout dsl) {
    Batch *b = &g->b[g->bi]; Dev *d = g->d; VkDescriptorSet h = VK_NULL_HANDLE;
    for (;; b->dpi++) {
        if (b->dpi == b->ndp) {
            if (b->ndp == b->cdp) { int cap = b->cdp ? b->cdp * 2 : 8; VkDescriptorPool *t = realloc(b->dp, (size_t)cap * sizeof *t); if (!t) return h; b->dp = t; b->cdp = cap; }
            const u32 N = dp_size(b->ndp); const VkDescriptorPoolSize z[] = { { VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER_DYNAMIC, N * 3 }, { VK_DESCRIPTOR_TYPE_UNIFORM_BUFFER, N }, { VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, N * 2 }, { VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE, N * 8 },
                { VK_DESCRIPTOR_TYPE_SAMPLER, N * 6 }, { VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, N }, { VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER, N }, { VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER, N / 2 }, { VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 64 } };
            VkDescriptorPoolCreateInfo i = { VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, NULL, 0, N, COUNT(z), z };
            bool dynamic = opt_on(OPT_MEM_DYNAMIC);
            if (!dynamic || !stock_move(d, NULL, &b->dp[b->ndp], N, false)) {
                if (dynamic && !ram_take(Z_DESC, N)) return VK_NULL_HANDLE;
                if (d->vkCreateDescriptorPool(d->h, &i, NULL, &b->dp[b->ndp]) != VK_SUCCESS) {
                    if (dynamic) ram_give(Z_DESC, N);
                    return VK_NULL_HANDLE;
                }
            }
            b->ndp++;
        }
        VkDescriptorSetAllocateInfo a = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, NULL, b->dp[b->dpi], 1, &dsl };
        if (d->vkAllocateDescriptorSets(d->h, &a, &h) == VK_SUCCESS) {
            if (opt_on(OPT_MEM_DYNAMIC)) { b->sets++; atomic_fetch_add(&ram_zones[Z_DESC].used, 1); }
            return h;
        }
        if (b->dpi > 256) return VK_NULL_HANDLE;
    }
}
static GView *nil_view(GCtx *g, int dim, int comp, bool uav) { // ảnh 1 điểm toàn số 0, thay cho ô trống
    GView **p = &g->nil[dim & 15][comp % 3][uav]; if (*p) return *p;
    bool ms = dim == DIM_2DMS || dim == DIM_2DMSA, cube = dim == DIM_CUBE || dim == DIM_CUBEA; static const VkFormat f[] = { VK_FORMAT_R8G8B8A8_UNORM, VK_FORMAT_R32_SINT, VK_FORMAT_R32_UINT };
    GTexDesc t = { .w = 1, .h = 1, .depth = 1, .layers = cube ? 6 : 1, .mips = 1, .samples = ms ? 4 : 1, .type = dim == DIM_1D || dim == DIM_1DA ? 1 : dim == DIM_3D ? 3 : 2, .fmt = f[comp % 3], .use = G_SRV | (uav ? G_UAV : 0) | (cube ? G_CUBE : 0) | (ms ? G_RT : 0) };
    static const u8 zero[4]; GInit in[6]; for (int k = 0; k < 6; k++) in[k] = (GInit){ zero, 4, 4 };
    GTex *x = gtex_new(g->d, &t, ms ? NULL : in); if (!x) return NULL;
    GViewDesc v = { .tex = x, .type = dim_view[dim], .fmt = t.fmt }; *p = gview_new(g->d, &v, uav ? G_UAV : G_SRV); drop(x); return *p;
}
static VkBufferView texel_view(GView *v) { // buffer đổi lát thì mỗi lát một VkBufferView
    GBuf *b = v->v.buf; if (b->slice >= v->nbv) { u32 n = b->nslice; VkBufferView *t = realloc(v->bv, n * sizeof *t); if (!t) return VK_NULL_HANDLE; memset(t + v->nbv, 0, (n - v->nbv) * sizeof *t); v->bv = t; v->nbv = n; }
    if (!v->bv[b->slice]) { VkBufferViewCreateInfo i = { VK_STRUCTURE_TYPE_BUFFER_VIEW_CREATE_INFO, NULL, 0, b->h, v->v.fmt, b->off + v->v.off, v->v.size }; if (v->v.size) v->d->vkCreateBufferView(v->d->h, &i, NULL, &v->bv[b->slice]); }
    return v->bv[b->slice];
}
static VkImageView view_as(GView *v, VkImageViewType type, bool uav) { // shader khai kiểu ảnh khác với view: dựng thêm view hợp kiểu
    view_sync(v);
    if (v->v.type == type || !v->v.tex) return v->iv;
    int it = v->v.tex->t.type; bool c = type == VK_IMAGE_VIEW_TYPE_CUBE || type == VK_IMAGE_VIEW_TYPE_CUBE_ARRAY;
    if ((it == 3) != (type == VK_IMAGE_VIEW_TYPE_3D) || (it == 1) != (type == VK_IMAGE_VIEW_TYPE_1D || type == VK_IMAGE_VIEW_TYPE_1D_ARRAY) || (c && (!(v->v.tex->t.use & G_CUBE) || v->v.layers < 6))) return VK_NULL_HANDLE;
    for (int k = 0; k < v->nalt; k++) if (v->alt[k].key == (u32)type) return v->alt[k].v;
    AltView *t = realloc(v->alt, (size_t)(v->nalt + 1) * sizeof *t); if (!t) return VK_NULL_HANDLE;
    v->alt = t; u32 n = type == VK_IMAGE_VIEW_TYPE_CUBE ? 6 : c ? v->v.layers / 6 * 6 : type == VK_IMAGE_VIEW_TYPE_1D || type == VK_IMAGE_VIEW_TYPE_2D ? 1 : v->v.layers;
    t[v->nalt].key = type; t[v->nalt].v = image_view(v->d, &v->v, type, n, !uav, uav ? VK_IMAGE_USAGE_STORAGE_BIT : VK_IMAGE_USAGE_SAMPLED_BIT, v->v.aspect); return t[v->nalt++].v;
}
static bool overlap(const GView *a, const GView *b) {
    const GViewDesc *x = &a->v, *y = &b->v; if (!x->tex || x->tex != y->tex) return false;
    return x->mip < y->mip + y->mips && y->mip < x->mip + x->mips && (x->tex->t.type == 3 || (x->layer < y->layer + y->layers && y->layer < x->layer + x->layers));
}
// The draw stamp only proves that some part of the image has a UAV.
// Different mips and array layers may be read and written simultaneously.
// Keep the common, unrelated texture path free of descriptor scans.
static bool uav_overlaps_srv(GCtx *g, int stage, const GView *srv) {
    if (srv->v.tex->uav_draw != g->draw_id) return false;
    GView *const *views = g->s.uav[stage == SH_CS];
    for (int j = 0; j < NUAV; ++j)
        if (views[j] && overlap(views[j], srv)) return true;
    return false;
}
static bool drawn_to(GCtx *g, GView *v) { // view đọc đang trùng với đích vẽ (không tính depth chỉ đọc)
    if (!v->v.tex || !(v->v.tex->t.use & (G_RT | G_DEPTH))) return false;
    for (int k = 0; k < g->s.nrt; k++) if (g->s.rt[k] && overlap(v, g->s.rt[k])) return true;
    return g->s.ds && overlap(v, g->s.ds) && !(g->s.ds->v.read_depth && ds_layout(g->s.ds) == VK_IMAGE_LAYOUT_DEPTH_STENCIL_READ_ONLY_OPTIMAL);
}
static GBuf *view_fix(GCtx *g, GView *v) { // SRV dạng StructuredBuffer hay ByteAddressBuffer bắt đầu ở độ lệch lẻ: đọc qua một bản chép căn lề
    GBuf *b = v->v.buf; const u64 a = g->d->props.limits.minStorageBufferOffsetAlignment; if (!a || v->v.off % a == 0 || v->v.fmt || !v->v.size) return NULL;
    if (v->fix && v->fix_ver == b->ver && !b->init) return v->fix;
    if (!v->fix && !(v->fix = gbuf_new(g->d, ALIGN(v->v.size, 4), G_SRV, G_DEFAULT, NULL))) return NULL;
    v->fix->blank = false; gfx_copy_buf(g, v->fix, 0, b, v->v.off, v->v.size); v->fix_ver = b->ver; return v->fix;
}
static GView **uav_of(GCtx *g, int stage) { return g->s.uav[stage == SH_CS]; }
static void view_use(GCtx *g, GView *v, int stage, bool uav, bool writes) {
    u64 st = stage_pipe(stage); view_prep(g, v); mark(g, &v->o, true);
    if (v->v.buf) {
        GBuf *b = v->v.buf; if (!uav) { GBuf *x = view_fix(g, v); buf_use(g, x ? x : b, st, A_SHREAD, false, MAIN); return; }
        if (stage != SH_CS && g->pass.open && b->uav_pass == g->pass.id && b->o.main == g->l->cur) return; // trong cùng một pass thì không chen rào chắn được
        buf_use(g, b, st, VK_ACCESS_2_SHADER_READ_BIT | (writes ? VK_ACCESS_2_SHADER_WRITE_BIT : 0), writes, MAIN); if (writes) b->uav_pass = g->pass.id + !g->pass.open;
        if (writes && v->v.counter) buf_use(g, v->v.counter, st, VK_ACCESS_2_SHADER_READ_BIT | VK_ACCESS_2_SHADER_WRITE_BIT, true, MAIN);
        return;
    }
    GTex *t = v->v.tex;
    if (!uav) { if (!uav_overlaps_srv(g, stage, v) && !(stage != SH_CS && drawn_to(g, v))) tex_use(g, t, v->v.mip, v->v.mips, v->v.layer, v->v.layers, v->lay, st, VK_ACCESS_2_SHADER_READ_BIT, false, MAIN); return; }
    t->uav_draw = g->draw_id;
    // The whole-image stamp cannot suppress the layout transition of a
    // newly bound mip/layer while rendering to a different subresource.
    if (t->subs == 1 && stage != SH_CS && g->pass.open && t->uav_pass == g->pass.id && t->o.main == g->l->cur) return;
    tex_use(g, t, v->v.mip, 1, v->v.layer, v->v.layers, VK_IMAGE_LAYOUT_GENERAL, st, VK_ACCESS_2_SHADER_READ_BIT | VK_ACCESS_2_SHADER_WRITE_BIT, true, MAIN); t->uav_pass = g->pass.id + !g->pass.open;
}
static GView *stage_view(GCtx *g, int stage, const Bind *b, int j) {
    if (b->cls == RES_VS_BUFFER)
        return stage == SH_CS && g->vs_buffers ? g->vs_buffers[j] : NULL;
    return b->cls == RES_UAV ? uav_of(g, stage)[j] : g->s.srv[stage][j];
}
static bool storage_write(const Bind *b) {
    return b->cls == RES_UAV || (b->cls == RES_VS_BUFFER && b->written);
}
static void stage_use(GCtx *g, int s) { // rào chắn cho mọi thứ shader tầng s đọc ghi. UAV trước, để biết SRV nào đụng nó
    const GShader *h = g->s.sh[s]; if (!h) return;
    for (int uav = 1; uav >= 0; uav--) for (int k = 0; k < h->nb; k++) {
        const Bind *b = &h->b[k]; if (b->cls == RES_SAMPLER || b->cls == RES_LEAN || b->counter || storage_write(b) != uav) continue;
        for (int j = b->reg; j < b->reg + b->count; j++) {
            if (b->cls == RES_CBV) { GBuf *c = g->s.cb[s][j].b; if (c) buf_use(g, c, stage_pipe(s), A_SHREAD, false, MAIN); }
            else { GView *v = stage_view(g, s, b, j); if (v) view_use(g, v, s, uav, uav && (b->written || h->b[k].dim != DIM_TBUF)); }
        }
    }
}
static void buf_info(DInfo *o, VkBuffer h, u64 off, u64 n) { o->b = (VkDescriptorBufferInfo){ h, off, n }; }
static u32 lean_of(const GCtx *g, const GView *v) { return v && v->v.buf && !v->v.fmt && v->v.size ? (u32)((v->v.buf->off + v->v.off) % g->d->props.limits.minStorageBufferOffsetAlignment) : 0; }
static void lean_info(GCtx *g, int s, DInfo *o) { // UAV nào bắt đầu ở chỗ lẻ: descriptor lùi về mốc tròn, shader cộng thêm phần này
    u32 t[NUAV], any = 0; for (int k = 0; k < NUAV; k++) any |= t[k] = lean_of(g, uav_of(g, s)[k]);
    if (!any) { buf_info(o, g->zero->h, 0, sizeof t); return; }
    if (g->lean.batch != g->l->cur || memcmp(g->lean.v, t, sizeof t)) {
        VkBuffer h; u64 at; GpuMem *m; void *p = upload(g, sizeof t, 256, &h, &at, &m); if (!p) { buf_info(o, g->zero->h, 0, sizeof t); return; }
        memcpy(p, t, sizeof t); up_done(g, m, at, sizeof t); memcpy(g->lean.v, t, sizeof t); g->lean.h = h; g->lean.at = at; g->lean.batch = g->l->cur;
    }
    buf_info(o, g->lean.h, g->lean.at, sizeof t);
}
static u32 stage_gather(GCtx *g, int s, DInfo *in, u32 n, u32 *dyn, u32 *nd) {
    const GShader *h = g->s.sh[s]; Dev *d = g->d; if (!h) return n;
    for (int k = 0; k < h->nb; k++) {
        const Bind *b = &h->b[k];
        for (int j = b->reg; j < b->reg + b->count; j++) {
            DInfo *o = &in[n++]; memset(o, 0, sizeof *o);
            switch (b->cls) {
            case RES_CBV: {
                const CbBind *c = &g->s.cb[s][j]; u64 lim = b->type == VK_DESCRIPTOR_TYPE_STORAGE_BUFFER ? 1u << 30 : d->props.limits.maxUniformBufferRange;
                if (!c->b || c->off >= c->b->size) { buf_info(o, g->zero->h, 0, 65536 < lim ? 65536 : lim); if (b->dyn) dyn[(*nd)++] = 0; break; }
                u64 z = ALIGN(MIN(c->size ? c->size : c->b->size, c->b->size - c->off), 16); z = MIN(MIN(z, lim), MAX(b->size, 1u) * 16ull);
                u64 off = c->b->off + c->off;
                if (b->dyn) { dyn[(*nd)++] = (u32)off; off -= (u32)off; }
                buf_info(o, c->b->h, off, z);
                break; }
            case RES_LEAN: lean_info(g, s, o); break;
            case RES_SAMPLER: { GSamp *m = g->s.samp[s][j] ? g->s.samp[s][j] : g->nil_samp; o->i.sampler = m->h; mark(g, &m->o, true); break; }
            default: {
                bool uav = storage_write(b); GView *v = stage_view(g, s, b, j);
                if (b->type == VK_DESCRIPTOR_TYPE_STORAGE_BUFFER) {
                    if (b->counter) { if (v && v->v.counter) buf_info(o, v->v.counter->h, v->v.counter->off + v->v.counter_off, 4); else buf_info(o, g->zero->h, 65536, 4); }
                    else if (v && v->v.buf && v->fix && !uav) buf_info(o, v->fix->h, v->fix->off, v->fix->size);
                    else if (v && v->v.buf && v->v.size) { const u32 q = lean_of(g, v); buf_info(o, v->v.buf->h, v->v.buf->off + v->v.off - q, ALIGN(v->v.size, 4) + q); }
                    else if (d->null_descriptor) buf_info(o, VK_NULL_HANDLE, 0, VK_WHOLE_SIZE);
                    else buf_info(o, g->zero->h, uav ? 65536 : 0, 256);
                } else if (b->type == VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER || b->type == VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER) {
                    if (v && v->v.buf && v->v.fmt) o->t = texel_view(v);
                    if (!o->t && !d->null_descriptor) { GView **z = &g->nil[DIM_TBUF][b->comp % 3][uav]; static const VkFormat f[] = { VK_FORMAT_R32_SFLOAT, VK_FORMAT_R32_SINT, VK_FORMAT_R32_UINT }; if (!*z) { GViewDesc q = { .buf = g->zero, .fmt = f[b->comp % 3], .off = uav ? 65536 : 0, .size = 256 }; *z = gview_new(d, &q, G_SRV); } if (*z) o->t = texel_view(*z); }
                } else {
                    VkImageView iv = VK_NULL_HANDLE; o->i.imageLayout = uav ? VK_IMAGE_LAYOUT_GENERAL : VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL;
                    if (v && v->v.tex && (uav || (!uav_overlaps_srv(g, s, v) && !(s != SH_CS && drawn_to(g, v)))) && (v->v.tex->t.samples > 1) == (b->dim == DIM_2DMS || b->dim == DIM_2DMSA)) { iv = view_as(v, dim_view[b->dim], uav); if (iv && !uav) o->i.imageLayout = v->lay; }
                    if (!iv && !d->null_descriptor) { GView *z = nil_view(g, b->dim, b->comp, uav); if (z) { iv = z->iv; tex_use(g, z->v.tex, 0, 1, 0, 6, uav ? VK_IMAGE_LAYOUT_GENERAL : z->lay, stage_pipe(s), VK_ACCESS_2_SHADER_READ_BIT, false, PRE); mark(g, &z->o, false); } }
                    o->i.imageView = iv;
                } }
            }
        }
    }
    return n;
}
// A cache hit only needs descriptor contents and dynamic offsets. Build Vulkan
// writes on a miss, in the same stage and array order as stage_gather.
static u32 stage_writes(const GShader *h, const DInfo *in, u32 *at, VkWriteDescriptorSet *w, u32 nw, VkDescriptorSet dst) {
    if (!h) return nw;
    for (int k = 0; k < h->nb; k++) {
        const Bind *b = &h->b[k]; u32 first = *at; *at += b->count;
        bool texel = b->type == VK_DESCRIPTOR_TYPE_UNIFORM_TEXEL_BUFFER || b->type == VK_DESCRIPTOR_TYPE_STORAGE_TEXEL_BUFFER;
        for (u32 e = 1; texel && e < b->count; e++) w[nw++] = (VkWriteDescriptorSet){ .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = dst, .dstBinding = b->binding, .dstArrayElement = e, .descriptorCount = 1, .descriptorType = b->type, .pTexelBufferView = &in[first + e].t };
        VkWriteDescriptorSet *q = &w[nw++]; *q = (VkWriteDescriptorSet){ .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = dst, .dstBinding = b->binding, .descriptorCount = texel ? 1 : b->count, .descriptorType = b->type };
        q->pImageInfo = &in[first].i; q->pBufferInfo = &in[first].b; q->pTexelBufferView = &in[first].t;
    }
    return nw;
}
static bool set_bind(GCtx *g, int set, int s0, int s1, VkPipelineLayout lay) { // set: 0..3 đồ hoạ, 4 compute
    DInfo in[SLOTS * 2 + 2]; u32 nd = 0, dyn[16], n; Dev *d = g->d; memset(dyn, 0, sizeof dyn);
    n = stage_gather(g, s0, in, 0, dyn, &nd); if (s1 >= 0) n = stage_gather(g, s1, in, n, dyn, &nd);
    if (!n) return true;
    VkDescriptorSetLayout dsl; if (s1 >= 0 && g->s.sh[s0]->nb && g->s.sh[s1]->nb) { VkDescriptorSetLayoutBinding lb[SLOTS * 2 + 2]; dsl = dsl_get(d, lb, bind_list(g->s.sh[s1], lb, bind_list(g->s.sh[s0], lb, 0))); } else dsl = g->s.sh[s0]->nb || s1 < 0 ? g->s.sh[s0]->dsl : g->s.sh[s1]->dsl;
    if (!dsl) return false;
    u64 key = hash64(in, n * sizeof *in) ^ (hash64(&dsl, sizeof dsl) * 3); key += !key;
    if (g->set_key[set] != key || !g->set_h[set]) {
        Batch *b = &g->b[g->bi]; VkDescriptorSet h = VK_NULL_HANDLE; // trong một lô, cùng nội dung thì dùng lại set cũ
        if (b->sn * 2 >= b->scap) {
            u32 cap = b->scap ? b->scap * 2 : 1024; u64 *nk = calloc(cap, 8); VkDescriptorSet *nv = calloc(cap, sizeof *nv);
            if (nk && nv) { for (u32 k = 0; k < b->scap; k++) if (b->skey[k]) { u32 j = (u32)b->skey[k]; while (nk[j & (cap - 1)]) j++; nk[j & (cap - 1)] = b->skey[k]; nv[j & (cap - 1)] = b->sval[k]; } free(b->skey); free(b->sval); b->skey = nk; b->sval = nv; b->scap = cap; } else { free(nk); free(nv); return false; }
        }
        u32 j = (u32)key; while (b->skey[j & (b->scap - 1)] && b->skey[j & (b->scap - 1)] != key) j++;
        if (b->skey[j & (b->scap - 1)]) h = b->sval[j & (b->scap - 1)];
        else {
            h = set_alloc(g, dsl); if (!h) return false;
            VkWriteDescriptorSet w[SLOTS * 2 + 2]; u32 at = 0;
            u32 nw = stage_writes(g->s.sh[s0], in, &at, w, 0, h);
            if (s1 >= 0) nw = stage_writes(g->s.sh[s1], in, &at, w, nw, h);
            d->vkUpdateDescriptorSets(d->h, nw, w, 0, NULL); g->st.sets++; b->skey[j & (b->scap - 1)] = key; b->sval[j & (b->scap - 1)] = h; b->sn++;
        }
        g->set_key[set] = key; g->set_h[set] = h; g->set_on[set] = false;
    }
    if (!g->set_on[set] || memcmp(g->dyn[set], dyn, nd * 4)) {
        d->vkCmdBindDescriptorSets(cb_of(g, MAIN), set == 4 ? VK_PIPELINE_BIND_POINT_COMPUTE : VK_PIPELINE_BIND_POINT_GRAPHICS, lay, set == 4 ? 0 : (u32)set, 1, &g->set_h[set], nd, dyn); g->set_on[set] = true; memcpy(g->dyn[set], dyn, nd * 4);
    }
    return true;
}

// ---- shader nhỏ để blit khi vkCmdBlitImage2 không làm được (GLSL: tam giác phủ màn hình, lấy mẫu sampler2DArray ở set 0 binding 0) ----
static const u32 meta_vs_code[] = {
    0x7230203, 0x10600, 0x8000b, 0x40, 0, 0x20011, 1, 0x6000b, 1, 0x4c534c47, 0x6474732e, 0x3035342e, 0, 0x3000e, 0, 1, 0x9000f, 0, 4, 0x6e69616d, 0, 0xc, 0x1d, 0x2d,
    0x30, 0x40047, 0xc, 0xb, 0x2a, 0x30047, 0x1b, 2, 0x50048, 0x1b, 0, 0xb, 0, 0x50048, 0x1b, 1, 0xb, 1, 0x50048, 0x1b, 2, 0xb, 3, 0x50048,
    0x1b, 3, 0xb, 4, 0x40047, 0x2d, 0x1e, 0, 0x30047, 0x2e, 2, 0x50048, 0x2e, 0, 0x23, 0, 0x50048, 0x2e, 1, 0x23, 0x10, 0x50048, 0x2e, 2,
    0x23, 0x14, 0x20013, 2, 0x30021, 3, 2, 0x30016, 6, 0x20, 0x40017, 7, 6, 2, 0x40020, 8, 7, 7, 0x40015, 0xa, 0x20, 1, 0x40020, 0xb,
    1, 0xa, 0x4003b, 0xb, 0xc, 1, 0x4002b, 0xa, 0xe, 1, 0x4002b, 0xa, 0x10, 2, 0x40017, 0x17, 6, 4, 0x40015, 0x18, 0x20, 0, 0x4002b, 0x18,
    0x19, 1, 0x4001c, 0x1a, 6, 0x19, 0x6001e, 0x1b, 0x17, 6, 0x1a, 0x1a, 0x40020, 0x1c, 3, 0x1b, 0x4003b, 0x1c, 0x1d, 3, 0x4002b, 0xa, 0x1e, 0,
    0x4002b, 6, 0x20, 0x40000000, 0x4002b, 6, 0x22, 0x3f800000, 0x4002b, 6, 0x25, 0, 0x40020, 0x29, 3, 0x17, 0x40017, 0x2b, 6, 3, 0x40020, 0x2c, 3, 0x2b,
    0x4003b, 0x2c, 0x2d, 3, 0x5001e, 0x2e, 0x17, 6, 6, 0x40020, 0x2f, 9, 0x2e, 0x4003b, 0x2f, 0x30, 9, 0x40020, 0x31, 9, 0x17, 0x40020, 0x3a, 9,
    6, 0x50036, 2, 4, 0, 3, 0x200f8, 5, 0x4003b, 8, 9, 7, 0x4003d, 0xa, 0xd, 0xc, 0x500c4, 0xa, 0xf, 0xd, 0xe, 0x500c7, 0xa, 0x11,
    0xf, 0x10, 0x4006f, 6, 0x12, 0x11, 0x4003d, 0xa, 0x13, 0xc, 0x500c7, 0xa, 0x14, 0x13, 0x10, 0x4006f, 6, 0x15, 0x14, 0x50050, 7, 0x16, 0x12, 0x15,
    0x3003e, 9, 0x16, 0x4003d, 7, 0x1f, 9, 0x5008e, 7, 0x21, 0x1f, 0x20, 0x50050, 7, 0x23, 0x22, 0x22, 0x50083, 7, 0x24, 0x21, 0x23, 0x50051, 6,
    0x26, 0x24, 0, 0x50051, 6, 0x27, 0x24, 1, 0x70050, 0x17, 0x28, 0x26, 0x27, 0x25, 0x22, 0x50041, 0x29, 0x2a, 0x1d, 0x1e, 0x3003e, 0x2a, 0x28, 0x50041,
    0x31, 0x32, 0x30, 0x1e, 0x4003d, 0x17, 0x33, 0x32, 0x7004f, 7, 0x34, 0x33, 0x33, 0, 1, 0x50041, 0x31, 0x35, 0x30, 0x1e, 0x4003d, 0x17, 0x36, 0x35,
    0x7004f, 7, 0x37, 0x36, 0x36, 2, 3, 0x4003d, 7, 0x38, 9, 0x8000c, 7, 0x39, 1, 0x2e, 0x34, 0x37, 0x38, 0x50041, 0x3a, 0x3b, 0x30, 0xe,
    0x4003d, 6, 0x3c, 0x3b, 0x50051, 6, 0x3d, 0x39, 0, 0x50051, 6, 0x3e, 0x39, 1, 0x60050, 0x2b, 0x3f, 0x3d, 0x3e, 0x3c, 0x3003e, 0x2d, 0x3f, 0x100fd,
    0x10038,
};
static const u32 meta_fs0_code[] = {
    0x7230203, 0x10600, 0x8000b, 0x1c, 0, 0x20011, 1, 0x6000b, 1, 0x4c534c47, 0x6474732e, 0x3035342e, 0, 0x3000e, 0, 1, 0x9000f, 4, 4, 0x6e69616d, 0, 9, 0xd, 0x11,
    0x15, 0x30010, 4, 7, 0x40047, 9, 0x1e, 0, 0x40047, 0xd, 0x21, 0, 0x40047, 0xd, 0x22, 0, 0x40047, 0x11, 0x1e, 0, 0x30047, 0x13, 2, 0x50048,
    0x13, 0, 0x23, 0, 0x50048, 0x13, 1, 0x23, 0x10, 0x50048, 0x13, 2, 0x23, 0x14, 0x20013, 2, 0x30021, 3, 2, 0x30016, 6, 0x20, 0x40017, 7,
    6, 4, 0x40020, 8, 3, 7, 0x4003b, 8, 9, 3, 0x90019, 0xa, 6, 1, 0, 1, 0, 1, 0, 0x3001b, 0xb, 0xa, 0x40020, 0xc,
    0, 0xb, 0x4003b, 0xc, 0xd, 0, 0x40017, 0xf, 6, 3, 0x40020, 0x10, 1, 0xf, 0x4003b, 0x10, 0x11, 1, 0x5001e, 0x13, 7, 6, 6, 0x40020,
    0x14, 9, 0x13, 0x4003b, 0x14, 0x15, 9, 0x40015, 0x16, 0x20, 1, 0x4002b, 0x16, 0x17, 2, 0x40020, 0x18, 9, 6, 0x50036, 2, 4, 0, 3,
    0x200f8, 5, 0x4003d, 0xb, 0xe, 0xd, 0x4003d, 0xf, 0x12, 0x11, 0x50041, 0x18, 0x19, 0x15, 0x17, 0x4003d, 6, 0x1a, 0x19, 0x70058, 7, 0x1b, 0xe, 0x12,
    2, 0x1a, 0x3003e, 9, 0x1b, 0x100fd, 0x10038,
};
static const u32 meta_fs1_code[] = {
    0x7230203, 0x10600, 0x8000b, 0x1f, 0, 0x20011, 1, 0x6000b, 1, 0x4c534c47, 0x6474732e, 0x3035342e, 0, 0x3000e, 0, 1, 0x9000f, 4, 4, 0x6e69616d, 0, 8, 0xc, 0x10,
    0x15, 0x30010, 4, 7, 0x30010, 4, 0xc, 0x40047, 8, 0xb, 0x16, 0x40047, 0xc, 0x21, 0, 0x40047, 0xc, 0x22, 0, 0x40047, 0x10, 0x1e, 0, 0x30047,
    0x13, 2, 0x50048, 0x13, 0, 0x23, 0, 0x50048, 0x13, 1, 0x23, 0x10, 0x50048, 0x13, 2, 0x23, 0x14, 0x20013, 2, 0x30021, 3, 2, 0x30016, 6,
    0x20, 0x40020, 7, 3, 6, 0x4003b, 7, 8, 3, 0x90019, 9, 6, 1, 0, 1, 0, 1, 0, 0x3001b, 0xa, 9, 0x40020, 0xb, 0,
    0xa, 0x4003b, 0xb, 0xc, 0, 0x40017, 0xe, 6, 3, 0x40020, 0xf, 1, 0xe, 0x4003b, 0xf, 0x10, 1, 0x40017, 0x12, 6, 4, 0x5001e, 0x13, 0x12,
    6, 6, 0x40020, 0x14, 9, 0x13, 0x4003b, 0x14, 0x15, 9, 0x40015, 0x16, 0x20, 1, 0x4002b, 0x16, 0x17, 2, 0x40020, 0x18, 9, 6, 0x40015, 0x1c,
    0x20, 0, 0x4002b, 0x1c, 0x1d, 0, 0x50036, 2, 4, 0, 3, 0x200f8, 5, 0x4003d, 0xa, 0xd, 0xc, 0x4003d, 0xe, 0x11, 0x10, 0x50041, 0x18, 0x19,
    0x15, 0x17, 0x4003d, 6, 0x1a, 0x19, 0x70058, 0x12, 0x1b, 0xd, 0x11, 2, 0x1a, 0x50051, 6, 0x1e, 0x1b, 0, 0x3003e, 8, 0x1e, 0x100fd, 0x10038,
};

// ---- query ----
enum { SEG_OCC, SEG_STAT, SEG_SO, SEG_TIME, POOL_N = 128 };
static Seg *seg_new(GCtx *g, int kind) {
    Dev *d = g->d; Pool *p; if ((kind == SEG_STAT && !d->f.pipelineStatisticsQuery) || (kind == SEG_SO && !d->xfb)) return NULL;
    for (p = g->pools; p && !(p->kind == kind && (p->used < POOL_N || (!p->live && p->last <= g->l->done))); p = p->next) {}
    if (!p) {
        static const VkQueryType t[] = { VK_QUERY_TYPE_OCCLUSION, VK_QUERY_TYPE_PIPELINE_STATISTICS, VK_QUERY_TYPE_TRANSFORM_FEEDBACK_STREAM_EXT, VK_QUERY_TYPE_TIMESTAMP }; p = calloc(1, sizeof *p); if (!p) return NULL;
        u32 stats = 0x7ff & ~(d->f.geometryShader ? 0u : 0x18u) & ~(d->f.tessellationShader ? 0u : 0x300u);
        VkQueryPoolCreateInfo i = { VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO, NULL, 0, t[kind], POOL_N, kind == SEG_STAT ? stats : 0 };
        if (d->vkCreateQueryPool(d->h, &i, NULL, &p->h) != VK_SUCCESS) { free(p); return NULL; }
        p->kind = kind; p->used = POOL_N; p->next = g->pools; g->pools = p;
    }
    if (p->used == POOL_N) { p->used = 0; d->vkCmdResetQueryPool(cb_of(g, PRE), p->h, 0, POOL_N); }
    Seg *s = calloc(1, sizeof *s); if (!s) return NULL;
    s->p = p; s->i = p->used++; s->refs = 1; s->batch = p->last = g->l->cur; p->live++; return s;
}
static bool seg_add(GQuery *q, Seg *s) {
    if (q->n == q->cap) { int cap = q->cap ? q->cap * 2 : 4; Seg **t = realloc(q->seg, (size_t)cap * sizeof *t); if (!t) return false; q->seg = t; q->cap = cap; }
    q->seg[q->n++] = s; s->refs++; return true;
}
static void seg_begin(GCtx *g, int k) {
    if (!g->nact[k] || g->seg[k]) return;
    const bool so = k == SEG_SO || k > 3; Seg *s = seg_new(g, so ? SEG_SO : k); if (!s) return;
    VkCommandBuffer cb = cb_of(g, MAIN); VkQueryControlFlags f = 0; for (int j = 0; j < g->nact[k]; j++) { seg_add(g->act[k][j], s); if (g->act[k][j]->kind == Q_OCCLUSION && g->d->f.occlusionQueryPrecise) f = VK_QUERY_CONTROL_PRECISE_BIT; }
    if (so) g->d->vkCmdBeginQueryIndexedEXT(cb, s->p->h, (u32)s->i, 0, k > 3 ? (u32)k - 3 : 0); else g->d->vkCmdBeginQuery(cb, s->p->h, (u32)s->i, f);
    g->seg[k] = s;
}
static void seg_end(GCtx *g, int k) {
    Seg *s = g->seg[k]; if (!s) return;
    g->seg[k] = NULL; if (k == SEG_SO || k > 3) g->d->vkCmdEndQueryIndexedEXT(cb_of(g, MAIN), s->p->h, (u32)s->i, k > 3 ? (u32)k - 3 : 0); else g->d->vkCmdEndQuery(cb_of(g, MAIN), s->p->h, (u32)s->i);
    seg_drop(s);
}
bool gfx_so_compute(Dev *d) {
    if (getenv("VIGIL_D11_SO_COMPUTE") || !d->xfb || !d->f.geometryShader) return true;
    VkPhysicalDeviceTransformFeedbackFeaturesEXT xfb = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_TRANSFORM_FEEDBACK_FEATURES_EXT };
    VkPhysicalDeviceFeatures2 features = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, .pNext = &xfb };
    d->vkGetPhysicalDeviceFeatures2(d->phys, &features);
    VkPhysicalDeviceTransformFeedbackPropertiesEXT p = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_TRANSFORM_FEEDBACK_PROPERTIES_EXT };
    VkPhysicalDeviceProperties2 props = { .sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, .pNext = &p };
    d->vkGetPhysicalDeviceProperties2(d->phys, &props);
    return !xfb.transformFeedback || !xfb.geometryStreams || !p.transformFeedbackQueries ||
           p.maxTransformFeedbackStreams < 4 || p.maxTransformFeedbackBuffers < 4;
}
GQuery *gquery_new(Dev *d, int kind) { GQuery *q = obj_new(sizeof *q, K_QUERY); if (q) { q->d = d; q->kind = kind & 255; q->stream = kind >> 8 & 3; } return q; }
void gquery_free(GQuery *q) { drop(q); }
static int q_seg(const GQuery *q) { const int kind = q->kind; return kind == Q_OCCLUSION || kind == Q_OCCLUSION_BOOL ? SEG_OCC : kind == Q_PIPELINE ? SEG_STAT : kind == Q_SO ? q->stream ? 3 + q->stream : SEG_SO : -1; }

// ---- ghi lại lệnh cho ngữ cảnh ghi sau ----
enum { OP_SHADER, OP_CBUF, OP_SRV, OP_UAV, OP_SAMPLER, OP_INPUT, OP_VBUF, OP_IBUF, OP_TOPO, OP_TARGETS, OP_VP, OP_SC, OP_BLEND, OP_BC, OP_DEPTH, OP_SREF, OP_RASTER, OP_SO, OP_DRAW, OP_DRAWI, OP_INDIRECT, OP_AUTO, OP_DISPATCH, OP_DISPATCHI, OP_CLEARC, OP_CLEARD, OP_CLEARU,
       OP_COPYB, OP_COPYT, OP_RESOLVE, OP_BLIT, OP_MIPS, OP_UPB, OP_UPT, OP_FILLB, OP_FILLT, OP_COPYC, OP_SETC, OP_QB, OP_QE, OP_DISCARD, OP_PLAY };
typedef struct { u32 op, size; int stage, n; u32 u[10]; u64 q[4]; void *p[3]; } Op; // rồi tới dữ liệu kèm
static Op *rec(GCtx *g, int op, size_t extra) {
    GList *l = g->rec; size_t n = ALIGN(sizeof(Op) + extra, 16);
    if (l->n + n > l->cap) { size_t cap = MAX(l->cap * 2, l->n + n + 4096); u8 *p = realloc(l->p, cap); if (!p) { l->bad = true; static __thread u8 *waste; static __thread size_t waste_n; if (waste_n < n) { free(waste); waste = calloc(1, n); waste_n = waste ? n : 0; } return (Op *)waste; } l->p = p; l->cap = cap; }
    Op *o = (Op *)(l->p + l->n); memset(o, 0, sizeof *o); o->op = (u32)op; o->size = (u32)n; l->n += n; return o;
}
static void *keep(GCtx *g, void *p) { // danh sách giữ lượt đối tượng tới khi bị hủy
    GList *l = g->rec; if (!p || (l->nh && l->held[l->nh - 1] == p)) return p;
    if (l->nh == l->ch) { int cap = l->ch ? l->ch * 2 : 64; GObj **t = realloc(l->held, (size_t)cap * sizeof *t); if (!t) { l->bad = true; return NULL; } l->held = t; l->ch = cap; }
    l->held[l->nh++] = hold(p); return p;
}

// ---- đặt trạng thái ----
static bool twice(const void *a, const void *b, size_t n) { if (!opt_on(OPT_GPU_DEDUP) || memcmp(a, b, n)) return false; opt_count(OPT_GPU_DEDUP, 1); return true; } // trạng thái đặt lại y như cũ
static bool swap_ref(void *slot, void *v) { void **p = slot, *old = *p; if (old == v) return false; *p = hold(v); drop(old); return true; }
void gfx_shader(GCtx *g, int stage, GShader *s) {
    if (g->rec) { Op *o = rec(g, OP_SHADER, 0); o->stage = stage; o->p[0] = keep(g, s); return; }
    if (stage < 0 || stage >= NSTAGE || !swap_ref(&g->s.sh[stage], s)) return;
    if (stage != SH_CS) g->dirty |= D_PIPE;
    g->dset |= 1u << stage;
}
void gfx_cbuf(GCtx *g, int stage, u32 slot, GBuf *b, u64 off, u64 size) {
    if (g->rec) { Op *o = rec(g, OP_CBUF, 0); o->stage = stage; o->u[0] = slot; o->p[0] = keep(g, b); o->q[0] = off; o->q[1] = size; return; }
    if (stage < 0 || stage >= NSTAGE || slot >= NCB) return;
    CbBind *c = &g->s.cb[stage][slot]; if (c->b == b && c->off == off && c->size == size) return;
    swap_ref(&c->b, b); c->off = off; c->size = size; if (b) { b->bound |= 1u << (B_CB + stage); } g->dset |= 1u << stage;
}
void gfx_srv(GCtx *g, int stage, u32 slot, GView *v) {
    if (g->rec) { Op *o = rec(g, OP_SRV, 0); o->stage = stage; o->u[0] = slot; o->p[0] = keep(g, v); return; }
    if (stage < 0 || stage >= NSTAGE || slot >= NSRV || !swap_ref(&g->s.srv[stage][slot], v)) return;
    if (v && v->v.buf) { v->v.buf->bound |= 1u << (B_SRV + stage); } g->dset |= 1u << stage;
}
void gfx_uav(GCtx *g, int stage, u32 slot, GView *v) {
    if (g->rec) { Op *o = rec(g, OP_UAV, 0); o->stage = stage; o->u[0] = slot; o->p[0] = keep(g, v); return; }
    if (slot >= NUAV || !swap_ref(&g->s.uav[stage == SH_CS][slot], v)) return;
    g->dset |= stage == SH_CS ? 1u << SH_CS : 0x1f;
}
void gfx_sampler(GCtx *g, int stage, u32 slot, GSamp *s) {
    if (g->rec) { Op *o = rec(g, OP_SAMPLER, 0); o->stage = stage; o->u[0] = slot; o->p[0] = keep(g, s); return; }
    if (stage >= 0 && stage < NSTAGE && slot < NSAMP && swap_ref(&g->s.samp[stage][slot], s)) g->dset |= 1u << stage;
}
void gfx_input(GCtx *g, const GAttr *a, int n) {
    n = n < 0 ? 0 : MIN(n, NATTR); if (g->rec) { Op *o = rec(g, OP_INPUT, (size_t)n * sizeof *a); o->n = n; memcpy(o + 1, a, (size_t)n * sizeof *a); return; }
    if (n == g->s.nattr && (!n || !memcmp(g->s.attr, a, (size_t)n * sizeof *a))) return;
    memset(g->s.attr, 0, sizeof g->s.attr); if (n) memcpy(g->s.attr, a, (size_t)n * sizeof *a);
    g->s.nattr = n; g->vi_dirty = true; g->dirty |= D_PIPE;
}
void gfx_vbuf(GCtx *g, u32 slot, GBuf *b, u64 off, u32 stride) {
    if (g->rec) { Op *o = rec(g, OP_VBUF, 0); o->u[0] = slot; o->u[1] = stride; o->p[0] = keep(g, b); o->q[0] = off; return; }
    if (slot >= NVB) return;
    VbBind *v = &g->s.vb[slot]; if (v->b == b && v->off == off && v->stride == stride) return;
    swap_ref(&v->b, b); v->off = off; v->stride = stride; if (b) { b->bound |= 1u << B_VB; } g->dirty |= D_VB;
}
void gfx_ibuf(GCtx *g, GBuf *b, u64 off, VkIndexType t) {
    if (g->rec) { Op *o = rec(g, OP_IBUF, 0); o->u[0] = t; o->p[0] = keep(g, b); o->q[0] = off; return; }
    if (g->s.ib == b && g->s.ib_off == off && g->s.ib_type == t) return;
    swap_ref(&g->s.ib, b); g->s.ib_off = off; g->s.ib_type = t; if (b) { b->bound |= 1u << B_IB; } g->dirty |= D_IB;
}
void gfx_topology(GCtx *g, VkPrimitiveTopology t, u32 patch, bool restart) {
    if (g->rec) { Op *o = rec(g, OP_TOPO, 0); o->u[0] = t; o->u[1] = patch; o->u[2] = restart; return; }
    State *s = &g->s; if (s->topo == t && s->patch == patch && s->restart == restart) return;
    s->topo = t; s->patch = patch; s->restart = restart; g->dirty |= D_TOPO | D_PIPE;
}
void gfx_targets(GCtx *g, GView *const *rt, int n, GView *ds) {
    n = n < 0 ? 0 : MIN(n, 8); if (g->rec) { Op *o = rec(g, OP_TARGETS, sizeof(void *) * 8); o->n = n; o->p[0] = keep(g, ds); for (int k = 0; k < n; k++) { void *p = keep(g, rt[k]); o = NULL; (void)p; } GList *l = g->rec; o = (Op *)(l->p + l->n - ALIGN(sizeof(Op) + sizeof(void *) * 8, 16)); for (int k = 0; k < n; k++) ((void **)(o + 1))[k] = rt[k]; return; }
    while (n && !rt[n - 1]) n--;
    State *s = &g->s; bool ch = swap_ref(&s->ds, ds && (ds->att || ds->lazy) && (ds->use & G_DEPTH) ? ds : NULL);
    for (int k = 0; k < 8; k++) ch |= swap_ref(&s->rt[k], k < n && rt[k] && (rt[k]->att || rt[k]->lazy) && (rt[k]->use & G_RT) && !(rt[k]->use & G_DEPTH) ? rt[k] : NULL);
    if (ch || s->nrt != n) { s->nrt = n; g->dirty |= D_TARGETS; g->dset |= 0x1f; }
}
void gfx_viewports(GCtx *g, const VkViewport *v, int n) {
    n = n < 0 ? 0 : MIN(n, NVP); if (g->rec) { Op *o = rec(g, OP_VP, (size_t)n * sizeof *v); o->n = n; memcpy(o + 1, v, (size_t)n * sizeof *v); return; }
    if (n == g->s.nvp && (!n || !memcmp(g->s.vp, v, (size_t)n * sizeof *v))) return;
    if (!g->s.nrt && !g->s.ds) g->dirty |= D_TARGETS;
    g->s.nvp = n; if (n) memcpy(g->s.vp, v, (size_t)n * sizeof *v);
    g->dirty |= D_VP | D_SC;
}
void gfx_scissors(GCtx *g, const VkRect2D *r, int n) {
    n = n < 0 ? 0 : MIN(n, NVP); if (g->rec) { Op *o = rec(g, OP_SC, (size_t)n * sizeof *r); o->n = n; memcpy(o + 1, r, (size_t)n * sizeof *r); return; }
    if (n == g->s.nsc && (!n || twice(g->s.sc, r, (size_t)n * sizeof *r))) return;
    g->s.nsc = n; if (n) memcpy(g->s.sc, r, (size_t)n * sizeof *r);
    g->dirty |= D_SC;
}
void gfx_blend(GCtx *g, const GBlend *b) { if (g->rec) { memcpy(rec(g, OP_BLEND, sizeof *b) + 1, b, sizeof *b); return; } if (memcmp(&g->s.blend, b, sizeof *b)) { memcpy(&g->s.blend, b, sizeof *b); g->dirty |= D_PIPE; } }
void gfx_blend_color(GCtx *g, const float c[4]) { if (g->rec) { memcpy(rec(g, OP_BC, 16) + 1, c, 16); return; } if (twice(g->s.bc, c, 16)) return; memcpy(g->s.bc, c, 16); g->dirty |= D_BC; }
void gfx_depth(GCtx *g, const GDepth *d) { if (g->rec) { memcpy(rec(g, OP_DEPTH, sizeof *d) + 1, d, sizeof *d); return; } if (twice(&g->s.depth, d, sizeof *d)) return; g->s.depth = *d; g->dirty |= D_DEPTH; }
void gfx_stencil_ref(GCtx *g, u32 ref) { if (g->rec) { rec(g, OP_SREF, 0)->u[0] = ref; return; } if (twice(&g->s.sref, &ref, 4)) return; g->s.sref = ref; g->dirty |= D_SREF; }
void gfx_raster(GCtx *g, const GRaster *r) {
    if (g->rec) { memcpy(rec(g, OP_RASTER, sizeof *r) + 1, r, sizeof *r); return; }
    if (twice(&g->s.rs, r, sizeof *r)) return;
    if (g->s.rs.forced_samples != r->forced_samples) g->dirty |= D_TARGETS | D_PIPE;
    if (g->s.rs.wire != r->wire || g->s.rs.depth_clip != r->depth_clip) g->dirty |= D_PIPE;
    if (g->s.rs.scissor != r->scissor) g->dirty |= D_SC;
    g->s.rs = *r; g->dirty |= D_RASTER;
}
void gfx_so(GCtx *g, GBuf *const *b, const u64 *off, int n) {
    n = n < 0 ? 0 : MIN(n, 4); if (g->rec) { for (int k = 0; k < n; k++) keep(g, b[k]); Op *o = rec(g, OP_SO, 64); o->n = n; for (int k = 0; k < n; k++) { ((void **)(o + 1))[k] = b[k]; ((u64 *)(o + 1))[4 + k] = off ? off[k] : 0; } return; }
    if (g->pass.so) end_pass(g);
    for (int k = 0; k < 4; k++) {
        GBuf *x = k < n ? b[k] : NULL; swap_ref(&g->s.so[k], x);
        if (!x) continue;
        if (!off || off[k] != ~0ull) x->so_bytes = off ? off[k] : 0;
        if (!g->d->xfb) continue;
        if (!x->so_count) { u32 zero[4] = { 0 }; x->so_count = gbuf_new(g->d, 16, G_SO | G_INDIRECT, G_DEFAULT, zero); }
        u32 at = off ? (u32)off[k] : 0; if (off && off[k] == ~0ull) continue;
        if (x->so_count) gfx_update_buf(g, x->so_count, 0, 4, &at);
    }
    g->s.nso = n;
}

// ---- vẽ ----
static const GShader *so_shader(const GCtx *g) { const GShader *h = g->s.sh[SH_GS]; if (!h && g->s.topo == VK_PRIMITIVE_TOPOLOGY_PATCH_LIST) h = g->s.sh[SH_DS]; if (!h) h = g->s.sh[SH_VS]; return h && h->xfb && g->d->xfb && g->s.nso ? h : NULL; }
static u32 so_args(GCtx *g, VkBuffer *cb, VkDeviceSize *zero) { u32 n = 0; for (int k = 0; k < g->s.nso; k++) { zero[k] = 0; cb[k] = g->s.so[k] && g->s.so[k]->so_count ? g->s.so[k]->so_count->h : VK_NULL_HANDLE; if (g->s.so[k]) n = (u32)k + 1; } return n; }
static void so_stop(GCtx *g) { VkBuffer cb[4]; VkDeviceSize z[4]; u32 n = so_args(g, cb, z); seg_end(g, SEG_SO); for (int k = 4; k < 7; k++) seg_end(g, k); g->d->vkCmdEndTransformFeedbackEXT(cb_of(g, MAIN), 0, n, cb, z); g->pass.so = false; }
static void dynamic_state(GCtx *g) {
    Dev *d = g->d; State *s = &g->s; VkCommandBuffer cb = cb_of(g, MAIN); u32 m = g->dirty;
    if (m & (D_VP | D_SC)) {
        VkViewport v[NVP]; VkRect2D r[NVP]; u32 n = (u32)MAX(s->nvp, 1), lim = d->f.multiViewport ? NVP : 1; n = MIN(n, lim); i64 W = g->pass.w, H = g->pass.h;
        for (u32 k = 0; k < n; k++) {
            VkViewport q = (int)k < s->nvp ? s->vp[k] : (VkViewport){ 0 }; bool none = !(q.width > 0) || !(q.height > 0);
            if (none) { q = (VkViewport){ 0, 0, 1, 1, 0, 1 }; }
            v[k] = (VkViewport){ q.x, q.y + q.height, q.width, -q.height, MAX(0.0f, MIN(q.minDepth, 1.0f)), MAX(0.0f, MIN(q.maxDepth, 1.0f)) }; // lật trục y, như Direct3D
            i64 x0 = 0, y0 = 0, x1 = W, y1 = H; if (s->rs.scissor) { VkRect2D c = (int)k < s->nsc ? s->sc[k] : (VkRect2D){ 0 }; x0 = MAX(x0, c.offset.x); y0 = MAX(y0, c.offset.y); x1 = MIN(x1, (i64)c.offset.x + c.extent.width); y1 = MIN(y1, (i64)c.offset.y + c.extent.height); }
            // A smaller UAV-only viewport can reuse a larger open pass.
            // Clamp each viewport separately even when the explicit scissor
            // covers the previous render area.
            if (!s->nrt && !s->ds && x1 > x0 && y1 > y0) {
                u32 left = viewport_bound(q.x, g->pass.w);
                u32 top = viewport_bound(q.y, g->pass.h);
                x0 = MAX(x0, left); y0 = MAX(y0, top);
                x1 = viewport_bound(q.x + q.width, (u32)x1);
                y1 = viewport_bound(q.y + q.height, (u32)y1);
            }
            if (none || x1 <= x0 || y1 <= y0) x0 = y0 = x1 = y1 = 0;
            r[k] = (VkRect2D){ { (i32)x0, (i32)y0 }, { (u32)(x1 - x0), (u32)(y1 - y0) } };
        }
        if (m & D_VP) d->vkCmdSetViewportWithCount(cb, n, v);
        d->vkCmdSetScissorWithCount(cb, n, r);
    }
    if (m & D_BC) d->vkCmdSetBlendConstants(cb, s->bc);
    if (m & D_SREF) d->vkCmdSetStencilReference(cb, VK_STENCIL_FACE_FRONT_AND_BACK, s->sref);
    if (m & D_DEPTH) {
        const GDepth *z = &s->depth; bool hd = s->ds && g->pass.fm.depth, hs = s->ds && g->pass.fm.stencil;
        d->vkCmdSetDepthTestEnable(cb, hd && z->test); d->vkCmdSetDepthWriteEnable(cb, hd && z->test && z->write && !s->ds->v.read_depth); d->vkCmdSetDepthCompareOp(cb, (VkCompareOp)z->cmp);
        d->vkCmdSetStencilTestEnable(cb, hs && z->stencil); d->vkCmdSetStencilCompareMask(cb, VK_STENCIL_FACE_FRONT_AND_BACK, z->rmask); d->vkCmdSetStencilWriteMask(cb, VK_STENCIL_FACE_FRONT_AND_BACK, hs && s->ds->v.read_stencil ? 0 : z->wmask);
        d->vkCmdSetStencilOp(cb, VK_STENCIL_FACE_FRONT_BIT, (VkStencilOp)z->front.fail, (VkStencilOp)z->front.pass, (VkStencilOp)z->front.zfail, (VkCompareOp)z->front.cmp);
        d->vkCmdSetStencilOp(cb, VK_STENCIL_FACE_BACK_BIT, (VkStencilOp)z->back.fail, (VkStencilOp)z->back.pass, (VkStencilOp)z->back.zfail, (VkCompareOp)z->back.cmp);
    }
    if (m & D_RASTER) {
        const GRaster *r = &s->rs; bool bias = r->bias || r->bias_slope != 0; d->vkCmdSetCullMode(cb, r->cull); d->vkCmdSetFrontFace(cb, r->front_ccw ? VK_FRONT_FACE_COUNTER_CLOCKWISE : VK_FRONT_FACE_CLOCKWISE);
        d->vkCmdSetDepthBiasEnable(cb, bias); d->vkCmdSetDepthBias(cb, (float)r->bias, d->f.depthBiasClamp ? r->bias_clamp : 0, r->bias_slope);
    }
    if (m & D_TOPO) {
        VkPrimitiveTopology t = s->topo; bool strip = t == VK_PRIMITIVE_TOPOLOGY_LINE_STRIP || t == VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP || t == VK_PRIMITIVE_TOPOLOGY_TRIANGLE_FAN || t == VK_PRIMITIVE_TOPOLOGY_LINE_STRIP_WITH_ADJACENCY || t == VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP_WITH_ADJACENCY;
        d->vkCmdSetPrimitiveTopology(cb, t); d->vkCmdSetPrimitiveRestartEnable(cb, strip && s->restart);
    }
    if (m & D_VB) {
        VkBuffer h[NVB]; VkDeviceSize off[NVB], size[NVB], st[NVB]; u32 top = 0;
        for (u32 bits = g->vb_slots; bits; bits &= bits - 1) {
            VbBind *v = &s->vb[__builtin_ctz(bits)]; bool ok = v->b && v->off < v->b->size;
            u32 k = top++;
            h[k] = ok ? v->b->h : g->zero->h; off[k] = ok ? v->b->off + v->off : 0; size[k] = ok ? v->b->size - v->off : 65536; st[k] = ok ? v->stride : 0;
        }
        if (g->vb_zero && top < NVB) {
            h[top] = g->zero->h; off[top] = 0; size[top] = 65536; st[top] = 0; top++;
        }
        if (top) d->vkCmdBindVertexBuffers2(cb, 0, top, h, off, size, st);
    }
    g->dirty &= D_IB | D_PIPE | D_TARGETS;
}
static void remark(GCtx *g, GBuf *ind) { // pass bị cắt giữa lúc chuẩn bị lệnh vẽ: thứ đã khai cho pass cũ thì khai lại cho pass sắp mở
    for (int s = 0; s < SH_CS; s++) {
        const GShader *h = g->s.sh[s]; if (h) for (int k = 0; k < h->nb; k++) {
            const Bind *b = &h->b[k]; if (b->cls == RES_SAMPLER || b->cls == RES_LEAN || b->counter) continue;
            for (int j = b->reg; j < b->reg + b->count; j++) {
                if (b->cls == RES_CBV) { GBuf *c = g->s.cb[s][j].b; if (c) mark(g, &c->o, true); continue; }
                GView *v = stage_view(g, s, b, j); if (!v) continue;
                if (v->v.buf) mark(g, &v->v.buf->o, true); else mark(g, &v->v.tex->o, true);
                if (v->fix) mark(g, &v->fix->o, true);
                if (v->v.counter && b->cls == RES_UAV) mark(g, &v->v.counter->o, true);
            }
        }
    }
    for (int k = 0; k < NVB; k++) if (g->s.vb[k].b) mark(g, &g->s.vb[k].b->o, true);
    for (int k = 0; k < g->s.nso; k++) if (g->s.so[k]) { mark(g, &g->s.so[k]->o, true); if (g->s.so[k]->so_count) mark(g, &g->s.so[k]->so_count->o, true); }
    if (g->s.ib) mark(g, &g->s.ib->o, true);
    if (ind) mark(g, &ind->o, true);
}
static bool hungry(GCtx *g) { // GPU đã làm xong mọi lô trước mà lô này đã kha khá: nộp ngay
    if (!opt_on(OPT_SYNC_BATCH) || g->batch_draws < 200 || g->l->cur < 2) return false;
    if (g->batch_draws - g->asked < 100 && g->batch_draws >= g->asked) return false;
    g->asked = g->batch_draws; line_poll(g->l); if (g->l->done < g->l->cur - 1) return false;
    opt_count(OPT_SYNC_BATCH, 0); return true;
}
static bool draw_ready(GCtx *g, bool indexed, GBuf *ind) {
    // Never pass a compute entry point to vkCreateGraphicsPipelines.
    if (g->s.sh[SH_VS] && g->s.sh[SH_VS]->vs_uav_compute) return false;
    State *s = &g->s; if (gshader_is_so(s->sh[SH_GS]) || !s->sh[SH_VS] || g->dead || (indexed && !s->ib)) return false;
    if (g->pass.open && (g->dirty & D_TARGETS)) {
        if (pass_fits(g)) { g->dirty = (g->dirty & ~(u32)D_TARGETS) | D_PIPE | D_DEPTH; if (g->pass.guess >= 0 && !g->pass.grown) { bool same = g->s.ds == g->pass.ds && g->s.nrt == g->pass.nrt; for (int k = 0; k < 8 && same; k++) same = g->s.rt[k] == g->pass.rt[k]; g->pass.grown = same; } }
        else { if (g->pass.split) guess_learn(g); end_pass(g); }
    }
    if (g->pass.zkeep && (g->dirty & (D_DEPTH | D_TARGETS))) z_check(g);
    if (!g->pass.open && g->open && (g->batch_draws > 4000 || hungry(g))) gfx_flush(g); // khung quá dài, hoặc GPU đang ngồi không: đưa bớt cho GPU làm trước
    cb_open(g); const bool was_open = g->pass.open;
    g->draw_id++; g->dres |= (u8)g->dset;
    if (g->dres & 0x1f) { u8 m = g->dres & 0x1f; if (m >> SH_PS & 1) stage_use(g, SH_PS); for (int k = 0; k < SH_PS; k++) if (m >> k & 1) stage_use(g, k); }
    if (g->vres || (g->dirty & (D_VB | D_IB))) {
        for (int k = 0; k < NVB; k++) if (s->vb[k].b) buf_use(g, s->vb[k].b, VK_PIPELINE_STAGE_2_VERTEX_INPUT_BIT, VK_ACCESS_2_VERTEX_ATTRIBUTE_READ_BIT, false, MAIN);
        if (s->ib) buf_use(g, s->ib, VK_PIPELINE_STAGE_2_VERTEX_INPUT_BIT, VK_ACCESS_2_INDEX_READ_BIT, false, MAIN);
    }
    if (ind) buf_use(g, ind, VK_PIPELINE_STAGE_2_DRAW_INDIRECT_BIT, VK_ACCESS_2_INDIRECT_COMMAND_READ_BIT, false, MAIN);
    const GShader *so = so_shader(g);
    if (so && !g->pass.so) for (int k = 0; k < s->nso; k++) if (s->so[k]) {
        buf_use(g, s->so[k], VK_PIPELINE_STAGE_2_TRANSFORM_FEEDBACK_BIT_EXT, VK_ACCESS_2_TRANSFORM_FEEDBACK_WRITE_BIT_EXT, true, MAIN);
        if (s->so[k]->so_count) buf_use(g, s->so[k]->so_count, VK_PIPELINE_STAGE_2_TRANSFORM_FEEDBACK_BIT_EXT | VK_PIPELINE_STAGE_2_DRAW_INDIRECT_BIT, VK_ACCESS_2_TRANSFORM_FEEDBACK_COUNTER_READ_BIT_EXT | VK_ACCESS_2_TRANSFORM_FEEDBACK_COUNTER_WRITE_BIT_EXT, true, MAIN);
    }
    if (!so && g->pass.so) so_stop(g);
    if (was_open && !g->pass.open) remark(g, ind);
    if (!g->pass.open && !begin_pass(g)) return false;
    g->dres &= 0x20; g->vres = false;
    if (g->dirty & D_PIPE) { if (!pipe_bind(g,NULL)) return false; if (!g->wait_variant) g->dirty &= ~(u32)D_PIPE; }
    if (g->dset & 0x1f) {
        bool tess = s->topo == VK_PRIMITIVE_TOPOLOGY_PATCH_LIST, ok = true; u32 m = g->dset; g->dset &= 0x20;
        if (s->sh[SH_PS] && (m >> SH_PS & 1)) ok &= set_bind(g, 0, SH_PS, -1, g->lay_now);
        if (m >> SH_VS & 1) ok &= set_bind(g, 1, SH_VS, -1, g->lay_now);
        if (s->sh[SH_GS] && (m >> SH_GS & 1)) ok &= set_bind(g, 2, SH_GS, -1, g->lay_now);
        if (tess && (m & (1u << SH_HS | 1u << SH_DS))) ok &= set_bind(g, 3, SH_HS, SH_DS, g->lay_now);
        if (!ok) { g->dset |= 0x1f; return false; }
        if (!g->pass.open) return false;
    }
    if (g->dirty & ~(u32)(D_IB | D_PIPE | D_TARGETS)) dynamic_state(g);
    if (indexed && (g->dirty & D_IB)) { g->d->vkCmdBindIndexBuffer(cb_of(g, MAIN), s->ib->h, s->ib->off + MIN(s->ib_off, s->ib->size - 1) / (s->ib_type == VK_INDEX_TYPE_UINT32 ? 4 : 2) * (s->ib_type == VK_INDEX_TYPE_UINT32 ? 4 : 2), s->ib_type); g->dirty &= ~(u32)D_IB; }
    if (so && !g->pass.so) {
        VkBuffer cb[4], bb[4]; VkDeviceSize z[4], sz[4]; u32 n = so_args(g, cb, z); for (u32 k = 0; k < n; k++) { bb[k] = s->so[k] ? s->so[k]->h : g->zero->h; sz[k] = s->so[k] ? s->so[k]->size : 4; }
        g->d->vkCmdBindTransformFeedbackBuffersEXT(cb_of(g, MAIN), 0, n, bb, z, sz); seg_begin(g, SEG_SO); for (int k = 4; k < 7; k++) seg_begin(g, k); g->d->vkCmdBeginTransformFeedbackEXT(cb_of(g, MAIN), 0, n, cb, z); g->pass.so = true;
    }
    if (fl_on()) fl_add(CPU_FRAMELOG_DRAW, 1);
    seg_begin(g, SEG_OCC); seg_begin(g, SEG_STAT); g->st.draws++; g->batch_draws++; return true;
}
// Mỗi điểm có một vùng riêng. Thu theo thứ tự IA vì thứ tự chạy nhóm không cố định.
static void so_collect(GCtx *g, const SoLayout *l, const u32 *row) {
    const u32 *prev[4][2] = { 0 };
    u32 length[4] = { 0 };
    for (u32 i = 0; i < MIN(row[2], l->max); i++) {
        const u32 *v = row + (i + 1) * SO_WORDS;
        u32 stream = v[0] & 3, slots = l->slots[stream];
        if (!slots) continue;
        if (v[0] & 4) length[stream] = 0;
        const u32 *tri[3] = { prev[stream][0], prev[stream][1], v };
        prev[stream][0] = tri[1]; prev[stream][1] = v;
        if (++length[stream] < l->vertices) continue;
        if (l->vertices == 3 && !(length[stream] & 1)) { const u32 *tmp = tri[0]; tri[0] = tri[1]; tri[1] = tmp; }
        bool fits = true;
        for (int k = 0; k < 4; k++) if (slots & (1u << k)) {
            GBuf *b = g->s.so[k];
            if (!b || b->so_bytes + (u64)l->stride[k] * l->vertices > b->size) fits = false;
        }
        int q = stream ? 3 + stream : SEG_SO;
        for (int k = 0; k < g->nact[q]; k++) {
            g->act[q][k]->needed++;
            if (fits) g->act[q][k]->written++;
        }
        if (!fits) continue;
        for (u32 j = 3 - l->vertices; j < 3; j++) {
            for (u32 k = 0; k < l->count; k++) {
                const typeof(l->field[0]) *f = l->field + k;
                if (f->stream != stream) continue;
                GBuf *b = g->s.so[f->slot];
                gfx_update_buf(g, b, b->so_bytes + f->off, f->n * 4, tri[j] + 4 + f->src);
            }
            for (int k = 0; k < 4; k++) if (slots & (1u << k)) g->s.so[k]->so_bytes += l->stride[k];
        }
    }
}
static bool so_inputs(GCtx *g, u32 *data, u32 stride, u32 count, u32 start, u32 instance, u32 first_inst, bool indexed, i32 base) {
    State *s = &g->s;
    void *indices = NULL;
    if (indexed && (!s->ib || !gfx_map_buf(g, s->ib, 0, false, &indices))) return false;
    for (u32 i = 0; i < count; i++) {
        u32 *r = data + 1 + i * stride;
        u32 v = start + i;
        if (indices) {
            u32 size = s->ib_type == VK_INDEX_TYPE_UINT32 ? 4 : 2, index = 0;
            if (s->ib_off <= s->ib->size && v < (s->ib->size - s->ib_off) / size)
                memcpy(&index, (u8 *)indices + s->ib_off + (u64)size * v, size);
            v = index + base;
        }
        r[3] = v;
        if (indices) r[0] = v - base;
    }
    if (indices) gfx_unmap_buf(g, s->ib);
    for (int k = 0; k < s->nattr; k++) {
        GAttr a = s->attr[k];
        if (a.loc >= 32 || a.slot >= NVB) return false;
        VbBind vb = s->vb[a.slot];
        if (!vb.b || vb.off >= vb.b->size) continue;
        void *p;
        if (!gfx_map_buf(g, vb.b, 0, false, &p)) return false;
        for (u32 i = 0; i < count; i++) {
            u32 *r = data + 1 + i * stride;
            u64 off = vb.off + a.off + (u64)vb.stride * (a.instance ? first_inst + (a.step ? instance / a.step : 0) : r[3]);
            u32 *out = r + 4 + 4*a.loc;
            if (a.fmt >= VK_FORMAT_R32_UINT && a.fmt <= VK_FORMAT_R32G32B32A32_SFLOAT) {
                u32 bytes = 4 * (1 + (a.fmt - VK_FORMAT_R32_UINT) / 3);
                out[3] = (a.fmt - VK_FORMAT_R32_UINT) % 3 == 2 ? 0x3f800000 : 1;
                if (off <= vb.b->size && bytes <= vb.b->size - off) memcpy(out, (u8 *)p + off, bytes);
            } else if (a.fmt == VK_FORMAT_R8G8B8A8_UNORM && off <= vb.b->size && vb.b->size - off >= 4) {
                for (int j = 0; j < 4; j++) { float x = ((u8 *)p)[off+j] / 255.f; memcpy(out+j, &x, 4); }
            }
        }
        gfx_unmap_buf(g, vb.b);
    }
    return true;
}
static void so_draw(GCtx *g, u32 n, u32 inst, u32 first, u32 first_inst, bool indexed, i32 base) {
    State *s = &g->s;
    const SoLayout *l = s->sh[SH_GS]->so;
    if (!n || !s->nso || !s->sh[SH_VS] || s->sh[SH_VS]->stage != SH_CS || s->topo != VK_PRIMITIVE_TOPOLOGY_POINT_LIST) return;
    u32 stride = (l->max + 1) * SO_WORDS;
    u32 limit = MIN(8192u, (MIN(8388608u, g->d->props.limits.maxStorageBufferRange) - 4) / (4 * stride));
    if (!limit) return;
    for (u32 j = 0; j < inst; j++) for (u32 at = 0; at < n;) {
        u32 count = MIN(n - at, limit), bytes = 4 * (1 + count * stride);
        u32 *data = calloc(1, bytes);
        if (!data) return;
        data[0] = stride;
        for (u32 i = 0; i < count; i++) {
            u32 *row = data + 1 + i * stride;
            row[0] = at + i; row[1] = j;
        }
        if (!so_inputs(g, data, stride, count, first + at, j, first_inst, indexed, base)) { free(data); return; }
        for (u32 i = 0; i < count; i++) data[1 + i * stride + 3] = at + i;
        GBuf *buf = gbuf_new(g->d, bytes, G_UAV, G_DEFAULT, data);
        free(data);
        if (!buf) return;
        GView *view = gview_new(g->d, &(GViewDesc){ .buf = buf, .size = bytes }, G_UAV);
        if (!view) { drop(buf); return; }
        State saved = *s;
        s->uav[1][0] = view;
        for (int k = 0; k < 2; k++) {
            int stage = k ? SH_GS : SH_VS;
            s->sh[SH_CS] = s->sh[stage];
            memcpy(s->cb[SH_CS], s->cb[stage], sizeof s->cb[stage]);
            memcpy(s->srv[SH_CS], s->srv[stage], sizeof s->srv[stage]);
            memcpy(s->samp[SH_CS], s->samp[stage], sizeof s->samp[stage]);
            g->dset |= 1u << SH_CS;
            gfx_dispatch(g, count, 1, 1);
        }
        *s = saved;
        g->dset |= 1u << SH_CS;
        drop(view);
        void *p;
        if (gfx_map_buf(g, buf, 0, false, &p)) {
            for (u32 i = 0; i < count; i++) so_collect(g, l, (u32 *)p + 1 + i * stride);
            gfx_unmap_buf(g, buf);
        }
        drop(buf);
        at += count;
    }
}
// Replay dispatch uses 64 lanes per workgroup. The translator guards tail lanes.
static bool dispatch_ready(GCtx *g, GBuf *ind);
// Reuse one GPU-only draw/dispatch record per immediate context. stage_use +
// dispatch_ready cover RAW and WAR ordering for both shader and indirect reads.
enum { VS_STRIP_DRAW = 13 * 4, VS_STRIP_SUM = 18 * 4, VS_ARGS_BYTES = 21 * 4 };
// The indirect compute VS places restart indices at word 1 << 22 (d3d_sm5.c).
// A direct draw computes the offset from its actual vertex and instance counts.
enum { VS_INDIRECT_POS_BYTES = 16u << 20, VS_DIRECT_SCRATCH_BYTES = 64u << 20 };
// nt_d3d11 queries this once per device. dev_get() already selects a queue
// family supporting both graphics and compute. Replay runs in the same
// command stream, without a CPU readback or a second queue.
bool gfx_replay_supported(const Dev *d) {
    if (!d || !d->h || !d->queue || !d->vkCreateShaderModule ||
        !d->vkCreateComputePipelines || !d->vkCreateGraphicsPipelines ||
        !d->vkCmdDispatch || !d->vkCmdDispatchIndirect ||
        !d->vkCmdDrawIndirect || !d->vkCmdDrawIndexedIndirect ||
        !d->vkCmdPipelineBarrier2 || !d->vkCmdPushConstants) return false;
    const VkPhysicalDeviceLimits *l=&d->props.limits;
    // u0..u63 can all be structured buffers with independent counters.
    // Reserve the VS inputs, output, indirect args, index, metadata and
    // optional misaligned-view table outside all public register ranges.
    const u32 storage=NSRV + 2u*NUAV + VS_BUF_COUNT + (u32)gfx_lean(d);
    return l->maxComputeWorkGroupInvocations>=64 &&
           l->maxComputeWorkGroupSize[0]>=64 &&
           l->maxComputeWorkGroupCount[0]>=65535 &&
           l->maxComputeWorkGroupCount[1]>=65535 &&
           l->maxComputeWorkGroupCount[2]>=32 &&
           l->maxComputeSharedMemorySize>=64*5*sizeof(u32) &&
           l->maxPushConstantsSize>=16*(1+VS_FETCH_INLINE) &&
           l->maxBoundDescriptorSets>=4 &&
           l->maxPerStageDescriptorStorageBuffers>=storage &&
           l->maxDescriptorSetStorageBuffers>=storage &&
           l->maxPerStageResources>=storage+NCB+NSAMP &&
           l->maxStorageBufferRange>=VS_DIRECT_SCRATCH_BYTES;
}
static bool vs_prepare_args(GCtx *g, GBuf *args, u64 off, u32 capacity) {
    static u32 code[] =
#include "d3d_vs_args.inc"
    ;
    _Static_assert(NCB + NSAMP == 32 && NCB + NSAMP + NSRV == 160, "update VS argument conversion bindings");
    u64 end=off+((capacity&0x7fffffffu)==0x7fffffffu?16:20);
    if (end>args->size || !(args->use & G_INDIRECT) || off % 4 || end > g->d->props.limits.maxStorageBufferRange) return false;
    if (!g->vs_convert) {
        ShRes bindings[] = {
            { .cls = RES_SRV, .dim = DIM_RAW, .count = 1, .read = 1 },
            { .cls = RES_UAV, .dim = DIM_RAW, .count = 1, .written = 1 }
        };
        Shader sh = { .code = code, .words = COUNT(code), .stage = SH_CS, .res = bindings, .res_n = 2 };
        g->vs_convert = gshader_new(g->d, &sh);
        if (!g->vs_convert) return false;
    }
    if (!g->vs_args) {
        GBuf *scratch = gbuf_new(g->d, VS_ARGS_BYTES, G_INDIRECT | G_UAV | G_SRV, G_DEFAULT, NULL);
        if (!scratch) return false;
        g->vs_args = gview_new(g->d, &(GViewDesc){ .buf = scratch, .size = VS_ARGS_BYTES }, G_UAV | G_SRV);
        drop(scratch);
        if (!g->vs_args) return false;
    }
    GView *input = gview_new(g->d, &(GViewDesc){ .buf = args, .size = end }, G_SRV);
    if (!input) return false;
    State *s = &g->s;
    GView *old_in = s->srv[SH_CS][0], *old_out = s->uav[1][0];
    GShader *old_cs = s->sh[SH_CS];
    s->srv[SH_CS][0] = input;
    s->uav[1][0] = g->vs_args;
    s->sh[SH_CS] = g->vs_convert;
    g->dset |= 1u << SH_CS;
    bool ok = dispatch_ready(g, NULL);
    if (ok) {
        u32 pc[] = { (u32)(off / 4), capacity, VS_INDIRECT_POS_BYTES / (16u * (1u + s->sh[SH_VS]->vs_attr)) };
        VkCommandBuffer cb = cb_of(g, MAIN);
        g->d->vkCmdPushConstants(cb, g->cs_lay, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof pc, pc);
        g->d->vkCmdDispatch(cb, 1, 1, 1);
        seg_end(g, SEG_STAT);
    }
    s->srv[SH_CS][0] = old_in;
    s->uav[1][0] = old_out;
    s->sh[SH_CS] = old_cs;
    g->dset |= 1u << SH_CS;
    drop(input);
    return ok;
}
bool spv_version(u32 **code, size_t *words, u32 ver); // d3d_spvopt.c
static bool vs_prepare_positions(GCtx *g, u64 bytes, bool indirect, GShader **replay) {
    static u32 code0[] =
#include "d3d_vs_replay.inc"
    ;
    static u32 code1[] =
#include "d3d_vs_replay_ind.inc"
    ;
    static u32 code2[] =
#include "d3d_vs_replay_attr.inc"
    ;
    static u32 code3[] =
#include "d3d_vs_replay_attr_ind.inc"
    ;
    static u32 code4[] =
#include "d3d_vs_replay_attr2.inc"
    ;
    static u32 code5[] =
#include "d3d_vs_replay_attr2_ind.inc"
    ;
    static u32 code6[] =
#include "d3d_vs_replay_attr3.inc"
    ;
    static u32 code7[] =
#include "d3d_vs_replay_attr3_ind.inc"
    ;
    static u32 code8[] =
#include "d3d_vs_replay_attr4.inc"
    ;
    static u32 code9[] =
#include "d3d_vs_replay_attr4_ind.inc"
    ;
    static u32 code10[] =
#include "d3d_vs_replay_attr5.inc"
    ;
    static u32 code11[] =
#include "d3d_vs_replay_attr5_ind.inc"
    ;
    static u32 code12[] =
#include "d3d_vs_replay_attr6.inc"
    ;
    static u32 code13[] =
#include "d3d_vs_replay_attr6_ind.inc"
    ;
    static u32 code14[] =
#include "d3d_vs_replay_attr7.inc"
    ;
    static u32 code15[] =
#include "d3d_vs_replay_attr7_ind.inc"
    ;
    static const struct { u32 *code; u32 words; } variants[] = {
        { code0, COUNT(code0) }, { code1, COUNT(code1) },
        { code2, COUNT(code2) }, { code3, COUNT(code3) },
        { code4, COUNT(code4) }, { code5, COUNT(code5) },
        { code6, COUNT(code6) }, { code7, COUNT(code7) },
        { code8, COUNT(code8) },
        { code9, COUNT(code9) },
        { code10, COUNT(code10) },
        { code11, COUNT(code11) },
        { code12, COUNT(code12) },
        { code13, COUNT(code13) },
        { code14, COUNT(code14) },
        { code15, COUNT(code15) },
    };
    const VsReplayLayout *l=&g->s.sh[SH_VS]->vs_layout;
    int variant = indirect + 2 * g->s.sh[SH_VS]->vs_attr;
    bool fast=variant<COUNT(variants) && !l->position && !l->count[0] && !l->count[1] &&
              l->mask==((2u<<g->s.sh[SH_VS]->vs_attr)-1u);
    *replay=fast?g->vs_replay[variant]:NULL;
    if (!fast) for (int i=0;i<COUNT(g->vs_links);i++) {
        if (g->vs_links[i].shader && g->vs_links[i].indirect==indirect &&
            !memcmp(l,&g->vs_links[i].layout,sizeof *l)) {
            *replay=g->vs_links[i].shader;
            break;
        }
    }
    if (!*replay) {
        ShRes bindings[] = {
            { .cls = RES_SRV, .dim = DIM_RAW, .count = 1, .read = 1 },
            { .cls = RES_SRV, .dim = DIM_RAW, .count = 1, .read = 1, .reg = 1 }
        };
        Shader sh = { .stage = SH_VS, .res = bindings, .res_n = indirect ? 2 : 1 };
        if (fast) {
            sh.code=variants[variant].code;
            sh.words=variants[variant].words;
        } else {
            sh.code=vs_replay_code(l,indirect,&sh.words);
            if (!sh.code) return false;
            // vs_replay_code emits SPIR-V 1.6, including storage buffers
            // in OpEntryPoint. Use the same downgrade as the writer DXBC
            // on Vulkan 1.1/1.2. The prebuilt fast variants use SPIR-V 1.0.
            if (g->d->api<VK_API_VERSION_1_3) {
                ShOpts opts={0};
                gfx_opts(g->d,&opts);
                if (!spv_version(&sh.code,&sh.words,opts.spec[7])) {
                    free(sh.code);
                    return false;
                }
            }
        }
        *replay=shader_create(g->d,&sh,!indirect);
        if (!fast) free(sh.code);
        if (!*replay) return false;
        if (fast) g->vs_replay[variant]=*replay;
        else {
            unsigned k=g->vs_link_next++%COUNT(g->vs_links);
            drop(g->vs_links[k].shader);
            g->vs_links[k].shader=*replay;
            g->vs_links[k].indirect=indirect;
            g->vs_links[k].layout=*l;
        }
    }
    if (g->vs_positions && g->vs_positions->v.size >= bytes) return true;
    GBuf *b = gbuf_new(g->d, bytes, G_UAV | G_SRV | G_INDEX, G_DEFAULT, NULL);
    if (!b) return false;
    GView *v = gview_new(g->d, &(GViewDesc){ .buf = b, .size = bytes }, G_UAV | G_SRV);
    drop(b);
    if (!v) return false;
    drop(g->vs_positions);
    g->vs_positions = v;
    return true;
}
#ifdef VIGIL_TEST_REPLAY
u64 test_replay_capacity(GCtx *g) { return g->vs_positions ? g->vs_positions->v.size : 0; }
#endif
// A draw has at most three pre-raster reductions. Keep views alive across
// preflight and emission; no per-stage allocation after the first UAV write.
typedef struct {
    GShader *kernel;
    GView *out;
    CbBind factors;
    u32 pc[16];
} AtomicStep;
typedef struct {
    AtomicStep steps[3];
    int count;
    GView *arg, *ib;
} AtomicPlan;
static bool atomic_prepare(GCtx *,AtomicPlan *,u32,u32,GBuf *,u64,bool,u32);
static bool atomic_execute(GCtx *,const AtomicPlan *);
static bool dispatch_bind(GCtx *, GShader *);
static void atomic_release(AtomicPlan *a) { drop(a->arg); drop(a->ib); }
static bool replay_reject(const char *reason) {
    static _Atomic unsigned reports;
    if (atomic_load_explicit(&reports,memory_order_relaxed)<64 &&
        atomic_fetch_add_explicit(&reports,1,memory_order_relaxed)<64)
        fprintf(stderr,"vigil: [R31_REPLAY] %s\n",reason);
    return false;
}
// Build the exact unmerged raster key without opening a render pass or
// consuming pending clears. Do not bind a compute-only VS as a raster stage.
static bool raster_prepare(GCtx *g, GShader *raster) {
    State *s=&g->s;
    if (!raster || raster->vs_uav_compute || g->dead) return false;
    PKey fm={0};
    fm.nrt=(u8)s->nrt;
    for (int j=0;j<=s->nrt;j++) {
        GView *v=j==s->nrt?s->ds:s->rt[j];
        if (!v) continue;
        if (fm.samples && fm.samples!=v->v.tex->t.samples) return false;
        fm.samples=(u8)v->v.tex->t.samples;
        if (j!=s->nrt) fm.rt[j]=v->v.fmt;
        else {
            if (v->v.tex->aspect&VK_IMAGE_ASPECT_DEPTH_BIT) fm.depth=v->v.tex->t.fmt;
            if (v->v.tex->aspect&VK_IMAGE_ASPECT_STENCIL_BIT) fm.stencil=v->v.tex->t.fmt;
        }
    }
    if (!fm.samples) fm.samples=(u8)(s->rs.forced_samples?s->rs.forced_samples:1);
    GShader *vs=s->sh[SH_VS];
    bool wait=g->wait_variant;
    s->sh[SH_VS]=raster;
    bool ok=pipe_bind(g,&fm);
    s->sh[SH_VS]=vs;
    g->wait_variant=wait;
    return ok;
}
// Do not overwrite an in-flight draw's layout. Cache the last immutable
// record per context, independent of VB identity (the SRVs remain per draw).
static bool vs_prepare_fetch_meta(GCtx *g, const u32 *words, u32 count) {
    u32 bytes=count*4*sizeof *words;
    if (g->vs_fetch_meta && g->vs_fetch_meta->v.size==bytes &&
        !memcmp(words,g->vs_fetch_words,bytes)) return true;
    GBuf *b=gbuf_new(g->d,bytes,G_SRV,G_DYNAMIC,words);
    if (!b) return false;
    GView *v=gview_new(g->d,&(GViewDesc){.buf=b,.size=bytes},G_SRV);
    drop(b);
    if (!v) return false;
    drop(g->vs_fetch_meta);
    g->vs_fetch_meta=v;
    memcpy(g->vs_fetch_words,words,bytes);
    return true;
}
static GView *vs_fetch_view(GCtx *g,GShader *vs,int f,u32 *pc,GView **prior) {
    State *s=&g->s;
    static const VkFormat formats[3][4]={
        {VK_FORMAT_R32_UINT,VK_FORMAT_R32G32_UINT,VK_FORMAT_R32G32B32_UINT,VK_FORMAT_R32G32B32A32_UINT},
        {VK_FORMAT_R32_SINT,VK_FORMAT_R32G32_SINT,VK_FORMAT_R32G32B32_SINT,VK_FORMAT_R32G32B32A32_SINT},
        {VK_FORMAT_R32_SFLOAT,VK_FORMAT_R32G32_SFLOAT,VK_FORMAT_R32G32B32_SFLOAT,VK_FORMAT_R32G32B32A32_SFLOAT}
    };
    for (int k=0;k<s->nattr;k++) {
        GAttr a=s->attr[k];
        if (a.loc!=vs->fetch_reg[f]) continue;
        if (a.slot>=NVB) return NULL;
        VbBind vb=s->vb[a.slot];
        // Unbound and wholly out-of-range streams supply zeroes. A zero
        // record count masks every component, including the implicit W.
        if (!vb.b || vb.off>=vb.b->size || a.off>=vb.b->size-vb.off)
            return gview_new(g->d,&(GViewDesc){.buf=g->zero,.size=16},G_SRV);
        if (!(vb.b->use&G_VERTEX) || (vb.stride&3) ||
            vb.b->size>g->d->props.limits.maxStorageBufferRange || (a.instance && a.step==~0u)) return NULL;
        u64 offset=vb.off+a.off;
        if ((offset&3) || offset>=vb.b->size || vs->fetch_type[f]<1 || vs->fetch_type[f]>3) return NULL;
        // Upper stride bits specify a packed format. Width is the number
        // of source words, so the last vertex never needs a speculative tail.
        u32 pack=0;
        if (vs->fetch_type[f]==3) switch (a.fmt) {
            case VK_FORMAT_R16G16_SFLOAT: pack=1; break;
            case VK_FORMAT_R16G16B16A16_SFLOAT: pack=2; break;
            case VK_FORMAT_R8G8B8A8_UNORM: pack=3; break;
            case VK_FORMAT_R8G8B8A8_SNORM: pack=4; break;
            default: break;
        }
        if (vb.stride/4>0x1fffffffu) return NULL;
        for (u32 j=0;j<4;j++) if (pack ? j==(pack==2) : formats[vs->fetch_type[f]-1][j]==a.fmt) {
            u64 bytes=(j+1)*4;
            if (offset+bytes>vb.b->size)
                return gview_new(g->d,&(GViewDesc){.buf=g->zero,.size=16},G_SRV);
            u64 count=vb.stride?1+(vb.b->size-offset-bytes)/vb.stride:1;
            pc[0]=(u32)(offset/4);
            pc[1]=(vb.stride/4)|(pack<<29);
            pc[2]=a.instance?a.step:~0u;
            pc[3]=(u32)MIN(count,0x3fffffffu)|(j<<30);
            // Attribute offsets live in push constants. Identical full-buffer
            // views can share a reference without surviving a later rebind.
            for (int prev=0;prev<f;prev++)
                if (prior[prev]->v.buf==vb.b && prior[prev]->v.size==vb.b->size)
                    return hold(prior[prev]);
            return gview_new(g->d,&(GViewDesc){.buf=vb.b,.size=vb.b->size},G_SRV);
        }
        return NULL;
    }
    // Match vertex_inputs(): an absent IA element is an all-zero register.
    // The zero record count also suppresses implicit .w = 1. A matching
    // element with an unsupported format must still fail, never read zero.
    return gview_new(g->d,&(GViewDesc){.buf=g->zero,.size=16},G_SRV);
}
static void vs_uav_draw(GCtx *g, u32 n, u32 inst, bool indexed, u32 first, GBuf *args, u64 arg_off, u32 base, u32 first_inst) {
    State *s = &g->s;
    // Packed PC[1]: restart [0], index stride [1..2], vertex count [3..24], YZ padding [25..29].
    // All three dimensions stay within Vulkan's portable 65535-group limit.
    u32 groups_z=inst>65535u ? 32u : 1u;
    if (n>65535u*64u || inst>65535u*32u) {
        replay_reject("vertex dispatch exceeds portable grid");
        return;
    }
    u32 groups_y=(inst+groups_z-1u)/groups_z;
    GShader *replay=NULL;
    bool has_output = s->sh[SH_VS]->vs_has_output;
    bool dispatched = false;
    bool tess = s->sh[SH_HS] && s->sh[SH_DS] && s->topo==VK_PRIMITIVE_TOPOLOGY_PATCH_LIST;
    bool chained = tess || s->sh[SH_GS];
    bool cut_stream=false;
    u64 position_bytes=0;
    if (!n || !inst || s->nso || g->dead ||
        (!tess && (s->sh[SH_HS] || s->sh[SH_DS])) ||
        (chained && (!has_output || gshader_is_so(s->sh[SH_GS])))) return;
    if (has_output) {
        // Keep adjacency vertices in the original order. The raster pipeline
        // assembles adjacency and advances triangle strips by two vertices.
        bool adjacent = s->topo >= VK_PRIMITIVE_TOPOLOGY_LINE_LIST_WITH_ADJACENCY &&
                        s->topo <= VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP_WITH_ADJACENCY;
        bool strip = s->topo == VK_PRIMITIVE_TOPOLOGY_LINE_STRIP ||
                     s->topo == VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP ||
                     s->topo == VK_PRIMITIVE_TOPOLOGY_LINE_STRIP_WITH_ADJACENCY ||
                     s->topo == VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP_WITH_ADJACENCY;
        u32 attr = s->sh[SH_VS]->vs_attr;
        cut_stream=strip && indexed && s->restart;
        // n and inst passed the dispatch limits above, and attr is at most 31.
        // Keep the whole primitive stream together, including strip cuts, so
        // replay needs neither overlapping vertices nor duplicated UAV writes.
        u32 stride=16u*(1u+attr);
        position_bytes=args ? VS_INDIRECT_POS_BYTES : (u64)n*inst*stride;
        u32 cuts=cut_stream ? (args ? VS_INDIRECT_POS_BYTES/stride : n) : 0;
        u64 scratch=position_bytes+(u64)cuts*sizeof(u32);
        u32 limit=MIN(VS_DIRECT_SCRATCH_BYTES,g->d->props.limits.maxStorageBufferRange);
        if (scratch>limit) {
            char reason[112];
            snprintf(reason,sizeof reason,"vertex replay needs %llu bytes, limit %u",(unsigned long long)scratch,limit);
            replay_reject(reason);
            return;
        }
        // Kiểm tra vị trí DXBC thật, kể cả khi có lỗ giữa các thanh ghi.
        const VsReplayLayout *layout=&s->sh[SH_VS]->vs_layout;
        GShader *next=s->sh[tess?SH_HS:chained?SH_GS:SH_PS];
        if (next) {
            u32 mask=layout->mask;
            if (!chained) mask&=~(1u<<layout->position);
            if (next->in_mask & ~mask) { replay_reject("missing vertex output"); return; }
            for (u32 bits=next->in_mask;bits;bits&=bits-1)
                if (next->in_type[__builtin_ctz(bits)]!=3) { replay_reject("vertex output type"); return; }
        }
        if (!tess && !strip && !adjacent && s->topo != VK_PRIMITIVE_TOPOLOGY_POINT_LIST &&
            s->topo != VK_PRIMITIVE_TOPOLOGY_LINE_LIST && s->topo != VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST) {
            replay_reject("unsupported vertex replay topology");
            return;
        }
        if (!vs_prepare_positions(g,scratch,args!=NULL,&replay)) {
            char reason[112];
            snprintf(reason,sizeof reason,"vertex replay setup failed for %llu bytes",(unsigned long long)scratch);
            replay_reject(reason);
            return;
        }
    } else if (s->topo != VK_PRIMITIVE_TOPOLOGY_POINT_LIST || s->sh[SH_PS] || s->nrt || s->ds) return;
    GView *index = NULL;
    u32 pc[4+4*VS_FETCH_MAX] = { 0, 0, base, first_inst };
    if (indexed) {
        if (!s->ib || !(s->ib->use & G_INDEX) ||
            (s->ib_type != VK_INDEX_TYPE_UINT16 && s->ib_type != VK_INDEX_TYPE_UINT32)) return;
        u32 stride = s->ib_type == VK_INDEX_TYPE_UINT32 ? 4 : 2;
        u64 offset = s->ib_off + (u64)first * stride;
        u64 end = args ? s->ib->size : offset + (u64)n * stride;
        if (offset >= end || offset % stride || end > s->ib->size || ALIGN(end, 4) > g->d->props.limits.maxStorageBufferRange) return;
        index = gview_new(g->d, &(GViewDesc){ .buf = s->ib, .size = end }, G_SRV);
        if (!index) return;
        pc[0] = (u32)offset; pc[1] = stride;
    }
    GBuf *ind = NULL;
    if (args) {
        u32 capacity = indexed ? (u32)((s->ib->size - pc[0]) / pc[1]) : 0x7fffffffu;
        if (indexed && capacity >= 0x7fffffffu) { drop(index); return; }
        if (has_output) capacity |= 0x80000000u;
        if (!vs_prepare_args(g, args, arg_off, capacity)) { drop(index); return; }
        ind = g->vs_args->v.buf;
    } else {
        pc[1]|=(n<<3)|((groups_y*groups_z-inst)<<25);
    }
    if (cut_stream) pc[1]|=1u; // Only after computing the source IB capacity.
    GView *fetch[VS_FETCH_MAX]={0};
    GShader *writer=s->sh[SH_VS];
    for (int f=0;f<writer->fetch_n;f++) {
        fetch[f]=vs_fetch_view(g,writer,f,pc+4+4*f,fetch);
        if (!fetch[f]) {
            for (int old=0;old<f;old++) drop(fetch[old]);
            drop(index);
            fprintf(stderr,"vigil: unsupported VS fetch input %u\n",writer->fetch_reg[f]);
            return;
        }
    }
    bool wide=writer->fetch_n>VS_FETCH_INLINE;
    if (wide && !vs_prepare_fetch_meta(g,pc+4,writer->fetch_n)) {
        for (int f=0;f<writer->fetch_n;f++) drop(fetch[f]);
        drop(index);
        fprintf(stderr,"vigil: VS fetch metadata allocation failed\n");
        return;
    }
    // Borrow the graphics bindings only until the dispatch has been encoded.
    GShader *cs = s->sh[SH_CS];
    CbBind cb[NCB];
    GView *srv[NSRV], *uav[NUAV];
    GSamp *samp[NSAMP];
    memcpy(cb, s->cb[SH_CS], sizeof cb);
    memcpy(srv, s->srv[SH_CS], sizeof srv);
    memcpy(samp, s->samp[SH_CS], sizeof samp);
    memcpy(uav, s->uav[1], sizeof uav);
    s->sh[SH_CS] = s->sh[SH_VS];
    memcpy(s->cb[SH_CS], s->cb[SH_VS], sizeof cb);
    memcpy(s->srv[SH_CS], s->srv[SH_VS], sizeof srv);
    memcpy(s->samp[SH_CS], s->samp[SH_VS], sizeof samp);
    memcpy(s->uav[1], s->uav[0], sizeof uav);
    g->dset |= 1u << SH_CS;
    // Private descriptors live until recording this compute dispatch finishes.
    GView *internal[VS_BUF_COUNT] = {
        [VS_BUF_OUT] = has_output ? g->vs_positions : NULL,
        [VS_BUF_ARGS] = ind ? g->vs_args : NULL,
        [VS_BUF_IB] = index,
        [VS_BUF_META] = wide ? g->vs_fetch_meta : NULL,
    };
    for (int f=0; f<writer->fetch_n; ++f) internal[VS_BUF_FETCH+f]=fetch[f];
    g->vs_buffers=internal;
    AtomicPlan plan={0};
    bool ready=true;
    if (has_output) {
        // The direct and GPU-generated paths share validation. Neither this
        // preview nor the argument converter writes to application UAVs.
        if (!raster_prepare(g,replay)) ready=replay_reject("preflight: raster pipeline");
        else if (chained && !atomic_prepare(g,&plan,n,inst,ind,cut_stream && ind ? VS_STRIP_SUM : 0,cut_stream,first))
            ready=replay_reject("preflight: downstream UAV chain");
    }
    if (ready && !dispatch_ready(g, ind)) ready=replay_reject("preflight: vertex compute");
    if (ready) {
        dispatched = true;
        VkCommandBuffer cb_main = cb_of(g, MAIN);
        g->d->vkCmdPushConstants(cb_main, g->cs_lay, VK_SHADER_STAGE_COMPUTE_BIT, 0, wide ? 16u : writer->fetch_n ? 16u*(1u+writer->fetch_n) : 8u, pc);
        if (ind) g->d->vkCmdDispatchIndirect(cb_main, ind->h, ind->off+40);
        else g->d->vkCmdDispatch(cb_main, (n+63u)/64u, groups_y, groups_z);
        sub_dispatch(ind ? 0 : n, ind ? 0 : inst, ind ? 0 : 1);
        seg_end(g, SEG_STAT);
    }
    g->vs_buffers=NULL;
    drop(index);
    for (int f=0;f<writer->fetch_n;f++) drop(fetch[f]);
    s->sh[SH_CS] = cs;
    memcpy(s->cb[SH_CS], cb, sizeof cb);
    memcpy(s->srv[SH_CS], srv, sizeof srv);
    memcpy(s->samp[SH_CS], samp, sizeof samp);
    memcpy(s->uav[1], uav, sizeof uav);
    g->dset |= 1u << SH_CS;
    g->dres |= 0x3f;
    if (has_output && dispatched) {
        // Normal descriptor tracking handles compute-write to vertex-read and reuse.
        GShader *vs = s->sh[SH_VS];
        GView *saved = s->srv[SH_VS][0];
        GView *saved_args = s->srv[SH_VS][1];
        if (ind) s->srv[SH_VS][1] = g->vs_args;
        s->sh[SH_VS] = replay;
        s->srv[SH_VS][0] = g->vs_positions;
        g->dirty |= D_PIPE;
        g->dset |= 1u << SH_VS;
        // The converter zeros invalid or over-budget draws. Downstream
        // reductions must use those same counts, not the original request.
        // Reductions consume the original indices. Raster consumes ordinal
        // indices and restart markers generated alongside the positions.
        GBuf *saved_ib=s->ib;
        u64 saved_off=s->ib_off;
        VkIndexType saved_type=s->ib_type;
        bool reduced=atomic_execute(g,&plan);
        if (cut_stream) {
            s->ib=g->vs_positions->v.buf;
            s->ib_off=position_bytes;
            s->ib_type=VK_INDEX_TYPE_UINT32;
            g->dirty|=D_IB;
        }
        if (reduced && draw_ready(g, cut_stream, ind)) {
            // Preserve primitive boundaries, even for incomplete lists. The
            // stride is data, not pipeline state. No per-instance commands.
            VkCommandBuffer cmd = cb_of(g, MAIN);
            if (ind && cut_stream) g->d->vkCmdDrawIndexedIndirect(cmd, ind->h, ind->off + VS_STRIP_DRAW, 1, 20);
            else if (ind) g->d->vkCmdDrawIndirect(cmd, ind->h, ind->off + 16, 1, 16);
            else {
                g->d->vkCmdPushConstants(cmd, g->lay_now, VK_SHADER_STAGE_VERTEX_BIT, 0, sizeof n, &n);
                if (cut_stream) g->d->vkCmdDrawIndexed(cmd, n, inst, 0, 0, 0);
                else g->d->vkCmdDraw(cmd, n, inst, 0, 0);
            }
        } else replay_reject("late raster failure after vertex dispatch");
        if (cut_stream) {
            s->ib=saved_ib;
            s->ib_off=saved_off;
            s->ib_type=saved_type;
            g->dirty|=D_IB;
        }
        s->sh[SH_VS] = vs;
        s->srv[SH_VS][0] = saved;
        s->srv[SH_VS][1] = saved_args;
        g->dirty |= D_PIPE;
        g->dset |= 1u << SH_VS;
        g->dres |= 0x3f;
    }
    atomic_release(&plan);
}
// One workgroup per draw, including GPU-resident indirect arguments.
static bool gs_sum_prepare(GCtx *g, AtomicPlan *plan, GShader *gs, u32 n, u32 inst, GBuf *args, u64 off,
                        bool indexed, u32 first, bool strip) {
    static u32 code[] =
#include "d3d_gs_sum.inc"
    ;
    State *s = &g->s;
    GView *out = s->uav[0][gs->sum_slot];
    if (!out) return true;
    if (!out->v.buf || !out->v.size || gs->sum_word>=out->v.size/4 ||
        (gs->sum_kind==10 && gs->ticket_word>=out->v.size/4)) return false;
    static u32 patch_code[] =
#include "d3d_patch_sum.inc"
    ;
    GShader *hs=s->sh[SH_HS];
    bool dynamic=hs && gs!=hs && hs->tess_activity>=3;
    CbBind factors={0};
    if (dynamic) {
        if (hs->tess_activity>=3+NCB || !hs->tess_lanes || (gs->sum_kind!=4 && !((gs->sum_kind==10 || (gs==s->sh[SH_DS] && gs->sum_kind==1)) && hs->tess_triangles==0xffff))) return false;
        factors=s->cb[SH_HS][hs->tess_activity-3];
        if (!factors.b || factors.off>=factors.b->size) return true;
    }
    GShader **kernel=dynamic ? &g->patch_sum : &g->gs_sum;
    if (!*kernel) {
        ShRes bindings[] = {
            { .cls=RES_SRV, .dim=DIM_RAW, .count=1, .read=1 },
            { .cls=RES_SRV, .dim=DIM_RAW, .count=1, .read=1, .reg=1 },
            { .cls=RES_UAV, .dim=DIM_RAW, .count=1, .read=1, .written=1 },
            { .cls=RES_CBV, .count=1, .read=1, .size=4096 }
        };
        Shader sh = { .code=dynamic?patch_code:code, .words=dynamic?COUNT(patch_code):COUNT(code),
                      .stage=SH_CS, .res=bindings, .res_n=dynamic?4:3 };
        *kernel = gshader_new(g->d,&sh);
        if (!*kernel) return false;
    }
    u32 stride = 0, room = 0, limit = g->d->props.limits.maxStorageBufferRange;
    if (strip && indexed && s->restart) {
        stride = s->ib_type == VK_INDEX_TYPE_UINT16 ? 2 : 4;
        if (!s->ib || s->ib_off >= s->ib->size || s->ib_off % stride ||
            ALIGN(s->ib->size,4) > limit) return false;
        room = (s->ib->size - s->ib_off) / stride;
        plan->ib = gview_new(g->d,&(GViewDesc){.buf=s->ib,.size=s->ib->size},G_SRV);
        if (!plan->ib) return false;
    }
    if (args && !plan->arg) {
        if (!(args->use&G_INDIRECT) || off%4 || off>args->size || args->size-off<12 ||
            off>limit || limit-off<12) return false;
        plan->arg=gview_new(g->d,&(GViewDesc){.buf=args,.size=off+12},G_SRV);
        if (!plan->arg) return false;
    }
    if (dynamic) {
        u64 bytes=factors.b->size-factors.off;
        if (factors.size) bytes=MIN(bytes,factors.size);
        room=(u32)MIN(bytes/16,4096u) | ((u32)hs->tess_lanes<<28);
    }
    if (plan->count>=3) return false;
    u32 bias=lean_of(g,out)/4;
    u32 visits=gs->sum_value;
    u32 factor_map=dynamic?hs->tess_factor_map:0;
    if (hs && gs!=hs && (gs->sum_kind==10 || (gs==s->sh[SH_DS] && gs->sum_kind==1))) {
        // Windows reference with GS consumes three DS results per triangle.
        // Without GS the same pipeline consumes the unique domain points.
        bool domain=gs==s->sh[SH_DS], points=domain && !s->sh[SH_GS];
        if (dynamic && points) factor_map|=8192u;
        u32 per_patch=dynamic?1u:(points?hs->tess_vertices:hs->tess_triangles);
        if (!per_patch) return false;
        visits=per_patch*(domain && !points?3u:1u);
        if (gs->sum_kind==1 || !domain) visits*=gs->sum_value;
    }
    plan->steps[plan->count++]=(AtomicStep){ .kernel=*kernel,.out=out,.factors=factors,
        .pc={n,inst,first,s->topo==VK_PRIMITIVE_TOPOLOGY_PATCH_LIST?s->patch:gs->gs_arity,
             strip,stride,(u32)s->ib_off,args?(u32)(off/4):~0u,
             gs->sum_word+bias,visits,gs->sum_kind,room,gs->ticket_word+bias,gs->ticket_bias,
             gs->ticket_step,factor_map} };
    return true;
}
static bool atomic_steps(GCtx *g,const AtomicPlan *plan,bool emit) {
    if (!plan->count) return true;
    State *s=&g->s;
    GShader *cs=s->sh[SH_CS];
    GView *v0=s->srv[SH_CS][0], *v1=s->srv[SH_CS][1], *u=s->uav[1][0];
    CbBind saved_cb=s->cb[SH_CS][0];
    s->srv[SH_CS][0]=plan->arg; s->srv[SH_CS][1]=plan->ib;
    bool ok=true;
    if (!emit) {
        cb_of(g, MAIN);
        if (g->pass.open) end_pass(g);
    }
    for (int k=0;k<plan->count;k++) {
        const AtomicStep *a=&plan->steps[k];
        s->cb[SH_CS][0]=a->factors;
        s->sh[SH_CS]=a->kernel;
        s->uav[1][0]=a->out;
        g->dset|=1u<<SH_CS; g->dres|=1u<<SH_CS;
        // Warm the batch descriptor cache without marking a resource write.
        if (!emit) {
            if (!dispatch_bind(g,a->kernel)) { ok=false; break; }
            continue;
        }
        if (!dispatch_ready(g,NULL)) { ok=false; break; }
        VkCommandBuffer cb=cb_of(g,MAIN);
        g->d->vkCmdPushConstants(cb,g->cs_lay,VK_SHADER_STAGE_COMPUTE_BIT,0,sizeof a->pc,a->pc);
        g->d->vkCmdDispatch(cb,1,1,1);
        sub_dispatch(1,1,1);
        seg_end(g,SEG_STAT);
    }
    s->sh[SH_CS]=cs;
    s->cb[SH_CS][0]=saved_cb;
    s->srv[SH_CS][0]=v0; s->srv[SH_CS][1]=v1; s->uav[1][0]=u;
    g->dset |= 1u<<SH_CS; g->dres |= 0x3f;
    return ok;
}
static bool atomic_execute(GCtx *g,const AtomicPlan *plan) {
    return atomic_steps(g,plan,true);
}
static bool atomic_collect(GCtx *g, AtomicPlan *plan,u32 n,u32 inst,GBuf *args,u64 off,bool indexed,u32 first) {
    State *s = &g->s;
    GShader *gs = s->sh[SH_GS], *hs = s->sh[SH_HS];
    GShader *ds=s->sh[SH_DS];
    bool post_tess=hs && gs && gs->sum_kind;
    if (post_tess || (hs && hs->sum_kind) || (ds && ds->sum_kind)) {
        if (!hs || !ds || !s->patch || ((ds->sum_kind || post_tess) && !hs->tess_activity)) {
            fprintf(stderr,"vigil: cannot reduce dynamic tessellation UAV write\n");
            return false;
        }
        if (!s->sh[SH_VS] ||
            ((ds->sum_kind==1 || ds->sum_kind==10 || (post_tess && gs->sum_kind==10)) && hs->tess_activity!=1 && !hs->tess_triangles) ||
            (post_tess && gs->sum_kind!=4 && !(gs->sum_kind==10 && gs->gs_arity==3)) || s->nso || s->topo!=VK_PRIMITIVE_TOPOLOGY_PATCH_LIST ||
            (hs->sum_kind && s->patch!=hs->gs_arity)) return false;
        if (hs->sum_kind && !gs_sum_prepare(g,plan,hs,n,inst,args,off,indexed,first,false)) return false;
        if (hs->tess_activity==1) return true;
        if (ds->sum_kind && !gs_sum_prepare(g,plan,ds,n,inst,args,off,indexed,first,false)) return false;
        // A constant OR is invariant to the number of triangles generated.
        return !post_tess || gs_sum_prepare(g,plan,gs,n,inst,args,off,indexed,first,false);
    }
    if (!gs || !gs->sum_kind) return true;
    bool strip = (gs->gs_arity==2 && s->topo==VK_PRIMITIVE_TOPOLOGY_LINE_STRIP) ||
                 (gs->gs_arity==3 && s->topo==VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP) ||
                 (gs->gs_arity==4 && s->topo==VK_PRIMITIVE_TOPOLOGY_LINE_STRIP_WITH_ADJACENCY) ||
                 (gs->gs_arity==6 && s->topo==VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP_WITH_ADJACENCY);
    static const VkPrimitiveTopology topo[] = { VK_PRIMITIVE_TOPOLOGY_MAX_ENUM,
        VK_PRIMITIVE_TOPOLOGY_POINT_LIST, VK_PRIMITIVE_TOPOLOGY_LINE_LIST,
        VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST, VK_PRIMITIVE_TOPOLOGY_LINE_LIST_WITH_ADJACENCY,
        VK_PRIMITIVE_TOPOLOGY_MAX_ENUM, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST_WITH_ADJACENCY };
    if (!s->sh[SH_VS] || !gs->gs_arity || gs->gs_arity>=COUNT(topo) || s->sh[SH_HS] ||
        s->sh[SH_DS] || (!strip && s->topo != topo[gs->gs_arity]) || s->nso) {
        fprintf(stderr, "vigil: unsupported GS atomic draw topology or stage combination\n");
        return false;
    }
    return gs_sum_prepare(g,plan,gs,n,inst,args,off,indexed,first,strip);
}
static bool atomic_prepare(GCtx *g,AtomicPlan *plan,u32 n,u32 inst,GBuf *args,u64 off,bool indexed,u32 first) {
    return atomic_collect(g,plan,n,inst,args,off,indexed,first) && atomic_steps(g,plan,false);
}
static bool gs_atomic_draw(GCtx *g,u32 n,u32 inst,GBuf *args,u64 off,bool indexed,u32 first) {
    State *s=&g->s;
    if ((!s->sh[SH_HS] || !s->sh[SH_HS]->sum_kind) &&
        (!s->sh[SH_DS] || !s->sh[SH_DS]->sum_kind) &&
        (!s->sh[SH_GS] || !s->sh[SH_GS]->sum_kind)) return true;
    AtomicPlan plan={0};
    bool ok=(!indexed || s->ib) && !gshader_is_so(s->sh[SH_GS]) &&
        raster_prepare(g,s->sh[SH_VS]) && atomic_prepare(g,&plan,n,inst,args,off,indexed,first);
    if (!ok) replay_reject("preflight: atomic raster chain");
    else if (!atomic_execute(g,&plan)) ok=replay_reject("late reduction failure");
    atomic_release(&plan);
    return ok;
}
void gfx_draw(GCtx *g, u32 n, u32 inst, u32 first, u32 first_inst) {
    if (g->rec) { Op *o = rec(g, OP_DRAW, 0); o->u[0] = n; o->u[1] = inst; o->u[2] = first; o->u[3] = first_inst; return; }
    if (g->s.sh[SH_VS] && g->s.sh[SH_VS]->vs_uav_compute) { vs_uav_draw(g, n, inst, false, 0, NULL, 0, first, first_inst); return; }
    if (gshader_is_so(g->s.sh[SH_GS])) { so_draw(g, n, inst, first, first_inst, false, 0); return; }
    if (n && inst && gs_atomic_draw(g,n,inst,NULL,0,false,first) && draw_ready(g, false, NULL)) g->d->vkCmdDraw(cb_of(g, MAIN), n, inst, first, first_inst);
}
void gfx_draw_indexed(GCtx *g, u32 n, u32 inst, u32 first, i32 base, u32 first_inst) {
    if (g->rec) { Op *o = rec(g, OP_DRAWI, 0); o->u[0] = n; o->u[1] = inst; o->u[2] = first; o->u[3] = (u32)base; o->u[4] = first_inst; return; }
    if (g->s.ib) { u64 room = g->s.ib->size > g->s.ib_off ? (g->s.ib->size - g->s.ib_off) / (g->s.ib_type == VK_INDEX_TYPE_UINT32 ? 4 : 2) : 0; if (first >= room) return; n = (u32)MIN((u64)n, room - first); }
    if (g->s.sh[SH_VS] && g->s.sh[SH_VS]->vs_uav_compute) { vs_uav_draw(g, n, inst, true, first, NULL, 0, (u32)base, first_inst); return; }
    if (gshader_is_so(g->s.sh[SH_GS])) { so_draw(g, n, inst, first, first_inst, true, base); return; }
    if (n && inst && gs_atomic_draw(g,n,inst,NULL,0,true,first) && draw_ready(g, true, NULL)) g->d->vkCmdDrawIndexed(cb_of(g, MAIN), n, inst, first, base, first_inst);
}
void gfx_draw_indirect(GCtx *g, GBuf *b, u64 off, bool indexed) {
    if (g->rec) { Op *o = rec(g, OP_INDIRECT, 0); o->p[0] = keep(g, b); o->q[0] = off; o->u[0] = indexed; return; }
    if (!b || off > b->size || (indexed ? 20u : 16u) > b->size - off) return;
    if (!(g->s.sh[SH_VS] && g->s.sh[SH_VS]->vs_uav_compute) && !gs_atomic_draw(g,0,0,b,off,indexed,0)) return;
    if (g->s.sh[SH_VS] && g->s.sh[SH_VS]->vs_uav_compute) {
        if (!(b->use & G_INDIRECT) || off % 4) return;
        // An already resident CPU argument record needs neither a GPU size
        // conversion nor the fixed 16 MiB position buffer. Never map,
        // wait for, or read back a buffer that has received a GPU write.
        const u8 *host = b->init ? b->init->map : b->map;
        if (host && !b->last_write && !(b->use & (G_UAV | G_SO)) &&
            g->s.sh[SH_VS]->vs_has_output) {
            u32 record[5];
            memcpy(record, host + off, indexed?20:16);
            vs_uav_draw(g, record[0], record[1], indexed, indexed ? record[2] : 0, NULL, 0, record[indexed?3:2], record[indexed?4:3]);
        } else vs_uav_draw(g, 1, 1, indexed, 0, b, off, 0, 0);
        return;
    }
    if (!draw_ready(g, indexed, b)) return;
    if (indexed) g->d->vkCmdDrawIndexedIndirect(cb_of(g, MAIN), b->h, b->off + off, 1, 20); else g->d->vkCmdDrawIndirect(cb_of(g, MAIN), b->h, b->off + off, 1, 16);
}
void gfx_draw_auto(GCtx *g) {
    if (g->rec) { rec(g, OP_AUTO, 0); return; }
    VbBind *v = &g->s.vb[0]; if (!g->d->xfb || !v->b || !v->b->so_count || !v->stride || !draw_ready(g, false, v->b->so_count)) return;
    g->d->vkCmdDrawIndirectByteCountEXT(cb_of(g, MAIN), 1, 0, v->b->so_count->h, 0, (u32)v->off, v->stride);
}
static bool dispatch_bind(GCtx *g, GShader *h) {
    Dev *d=g->d;
    int k = 0; while (k < g->ncp && g->cp[k].id != h->id) k++;
    VkPipelineLayout lay = layout_get(g, &h->dsl, 1, false);
    if (!lay) return false;
    if (k == g->ncp) {
        if (g->ncp == g->ccp) { int cap = g->ccp ? g->ccp * 2 : 64; void *t = realloc(g->cp, (size_t)cap * sizeof *g->cp); if (!t) return false; g->cp = t; g->ccp = cap; }
        u64 t0 = now_ns(); VkPipeline p = ahead_take(g, cs_key(h)); if (!p) { p = compute_build(d, h, lay); g->st.pipes++; } pipe_time(g, t0);
        g->cp[g->ncp].h = p; g->cp[g->ncp++].id = h->id;
    }
    if (!g->cp[k].h) return false;
    g->cp[k].last = g->l->cur; if (g->cp[k].h != g->cs_now) { d->vkCmdBindPipeline(cb_of(g, MAIN), VK_PIPELINE_BIND_POINT_COMPUTE, g->cp[k].h); g->cs_now = g->cp[k].h; }
    if (lay != g->cs_lay) { g->cs_lay = lay; g->set_on[4] = false; g->dset |= 0x20; }
    if (g->dset & 0x20) { g->dset &= 0x1f; if (!set_bind(g, 4, SH_CS, -1, lay)) { g->dset |= 0x20; return false; } }
    return true;
}
static bool dispatch_ready(GCtx *g, GBuf *ind) {
    GShader *h = g->s.sh[SH_CS]; if (!h || g->dead) return false;
    cb_of(g, MAIN); if (g->pass.open) end_pass(g);
    g->draw_id++; stage_use(g, SH_CS); g->dres &= 0x1f; if (ind) buf_use(g, ind, VK_PIPELINE_STAGE_2_DRAW_INDIRECT_BIT, VK_ACCESS_2_INDIRECT_COMMAND_READ_BIT, false, MAIN);
    if (!dispatch_bind(g,h)) return false;
    bars_flush(g, MAIN); seg_begin(g, SEG_STAT); return true;
}
void gfx_dispatch(GCtx *g, u32 x, u32 y, u32 z) {
    if (g->rec) { Op *o = rec(g, OP_DISPATCH, 0); o->u[0] = x; o->u[1] = y; o->u[2] = z; return; }
    if (x && y && z && dispatch_ready(g, NULL)) { g->d->vkCmdDispatch(cb_of(g, MAIN), x, y, z); sub_dispatch(x, y, z); seg_end(g, SEG_STAT); }
}
void gfx_dispatch_indirect(GCtx *g, GBuf *b, u64 off) {
    if (g->rec) { Op *o = rec(g, OP_DISPATCHI, 0); o->p[0] = keep(g, b); o->q[0] = off; return; }
    if (b && off + 12 <= b->size && dispatch_ready(g, b)) { g->d->vkCmdDispatchIndirect(cb_of(g, MAIN), b->h, b->off + off); sub_dispatch(0, 0, 0); seg_end(g, SEG_STAT); }
}

// ---- xóa ----
static void clear_view(GCtx *g, GView *v, VkImageAspectFlags a, VkClearValue c, const VkRect2D *r, int n) {
    if (v && v->v.read_depth) a &= ~(VkImageAspectFlags)VK_IMAGE_ASPECT_DEPTH_BIT;
    if (v && v->v.read_stencil) a &= ~(VkImageAspectFlags)VK_IMAGE_ASPECT_STENCIL_BIT;
    if (!v || !(v->use & (G_RT | G_DEPTH)) || !a || g->dead) return;
    view_prep(g, v); if (!v->att) return;
    cb_open(g); int at = -1; for (int k = 0; k < 8; k++) if (g->pass.open && g->pass.rt[k] == v) at = k;
    if (g->pass.open && g->pass.ds == v) { if (g->pass.zkeep) { *z_note(g, set_key_of(g->pass.rt, g->pass.nrt, v)) |= 1; end_pass(g); g->dirty |= D_TARGETS; } else at = 8; }
    VkRect2D full = { { 0, 0 }, { v->w, v->h } }; bool whole = n <= 0; for (int k = 0; k < n && !whole; k++) whole = r[k].offset.x <= 0 && r[k].offset.y <= 0 && r[k].offset.x + (i64)r[k].extent.width >= v->w && r[k].offset.y + (i64)r[k].extent.height >= v->h;
    if (at < 0 && whole) { // để dành: gộp vào pass kế tiếp vẽ lên ảnh này
        for (int k = 0; k < g->nclr; k++) if (g->clr[k].v == v) { Clear *o = &g->clr[k]; if (a & VK_IMAGE_ASPECT_STENCIL_BIT) o->c.depthStencil.stencil = c.depthStencil.stencil; if (a & VK_IMAGE_ASPECT_DEPTH_BIT) o->c.depthStencil.depth = c.depthStencil.depth; if (a & VK_IMAGE_ASPECT_COLOR_BIT) o->c = c; o->a |= a; return; }
        if (v->v.tex->clears) clear_settle(g, v->v.tex); // view khác của cùng ảnh: giữ đúng thứ tự
        if (g->pass.open && side_of(g, &v->v.tex->o) == MAIN) for (int k = 0; k < 9; k++) { GView *w = k < 8 ? g->pass.rt[k] : g->pass.ds; if (w && w->v.tex == v->v.tex) { end_pass(g); break; } }
        if (g->nclr == COUNT(g->clr)) clear_settle(g, g->clr[0].v->v.tex);
        g->clr[g->nclr++] = (Clear){ hold(v), c, a }; v->v.tex->clears++; return;
    }
    if (at < 0) { // xóa một phần: mở pass với riêng đích này
        State keep_s = g->s; g->s.nrt = 0; g->s.ds = NULL; memset(g->s.rt, 0, sizeof g->s.rt); if (a & VK_IMAGE_ASPECT_COLOR_BIT) { g->s.rt[0] = v; g->s.nrt = 1; at = 0; } else { g->s.ds = v; at = 8; }
        end_pass(g); g->s.depth.test = g->s.depth.write = true; bool ok = begin_pass(g); g->s = keep_s; g->dirty |= D_TARGETS; if (!ok) return;
    }
    VkClearAttachment ca = { a, at == 8 ? 0 : (u32)at, c }; VkClearRect cr[16]; u32 m = 0;
    for (int k = 0; k < (whole ? 1 : n); k++) {
        VkRect2D q = whole ? full : r[k]; i64 x0 = MAX(q.offset.x, 0), y0 = MAX(q.offset.y, 0), x1 = MIN((i64)q.offset.x + q.extent.width, g->pass.w), y1 = MIN((i64)q.offset.y + q.extent.height, g->pass.h); if (x1 <= x0 || y1 <= y0) continue;
        cr[m++] = (VkClearRect){ { { (i32)x0, (i32)y0 }, { (u32)(x1 - x0), (u32)(y1 - y0) } }, 0, g->pass.layers }; if (m == 16) { g->d->vkCmdClearAttachments(cb_of(g, MAIN), 1, &ca, m, cr); m = 0; }
    }
    if (m) g->d->vkCmdClearAttachments(cb_of(g, MAIN), 1, &ca, m, cr);
}
void gfx_clear_color(GCtx *g, GView *v, const VkClearColorValue *c, const VkRect2D *r, int n) {
    if (g->rec) { n = MAX(n, 0); Op *o = rec(g, OP_CLEARC, sizeof *c + (size_t)n * sizeof *r); o->p[0] = keep(g, v); o->n = n; memcpy(o + 1, c, sizeof *c); if (n) memcpy((u8 *)(o + 1) + sizeof *c, r, (size_t)n * sizeof *r); return; }
    clear_view(g, v, VK_IMAGE_ASPECT_COLOR_BIT, (VkClearValue){ .color = *c }, r, n);
}
void gfx_clear_depth(GCtx *g, GView *v, VkImageAspectFlags a, float z, u32 s, const VkRect2D *r, int n) {
    if (g->rec) { n = MAX(n, 0); Op *o = rec(g, OP_CLEARD, (size_t)n * sizeof *r); o->p[0] = keep(g, v); o->n = n; o->u[0] = a; memcpy(&o->u[1], &z, 4); o->u[2] = s; if (n) memcpy(o + 1, r, (size_t)n * sizeof *r); return; }
    if (v && v->v.tex) clear_view(g, v, a & v->v.tex->aspect, (VkClearValue){ .depthStencil = { MAX(0.0f, MIN(z, 1.0f)), s & 255 } }, r, n);
}

// ---- chép ----
static int pick_side(GCtx *g, GTex *a, GTex *b, GBuf *c, GBuf *e) { // mọi thứ chưa dùng trong MAIN thì chép ở PRE, khỏi cắt pass
    if (a) tex_settle(g, a);
    if (b) tex_settle(g, b);
    cb_open(g); int m = PRE; const GObj *o[4] = { a ? &a->o : NULL, b ? &b->o : NULL, c ? &c->o : NULL, e ? &e->o : NULL };
    for (int k = 0; k < 4; k++) if (o[k]) m = side_max(m, side_of(g, o[k]));
    return m;
}
static void copy_raw(GCtx *g, int side, VkBuffer s, u64 soff, VkBuffer d, u64 doff, u64 n) {
    VkBufferCopy2 r = { VK_STRUCTURE_TYPE_BUFFER_COPY_2, NULL, soff, doff, n }; VkCopyBufferInfo2 i = { VK_STRUCTURE_TYPE_COPY_BUFFER_INFO_2, NULL, s, d, 1, &r }; g->d->vkCmdCopyBuffer2(cmd_at(g, side), &i);
}
void gfx_copy_buf(GCtx *g, GBuf *d, u64 doff, GBuf *s, u64 soff, u64 n) {
    if (g->rec) { Op *o = rec(g, OP_COPYB, 0); o->p[0] = keep(g, d); o->p[1] = keep(g, s); o->q[0] = doff; o->q[1] = soff; o->q[2] = n; return; }
    if (!d || !s || doff >= d->size || soff >= s->size || g->dead) return;
    n = MIN(n, MIN(d->size - doff, s->size - soff)); if (!n || (d == s && doff < soff + n && soff < doff + n)) return;
    int side = pick_side(g, NULL, NULL, d, s); bool self = d == s; if (!self) buf_use(g, s, VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_READ_BIT, false, side);
    buf_use(g, d, VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT | (self ? VK_ACCESS_2_TRANSFER_READ_BIT : 0), true, side); copy_raw(g, side, s->h, s->off + soff, d->h, d->off + doff, n);
}
static void renamed(GCtx *g, GBuf *b) { // buffer đã sang lát mới: chỗ nào đang gắn nó thì gắn lại
    if (b->bound >> B_VB & 1) g->dirty |= D_VB;
    if (b->bound >> B_IB & 1) g->dirty |= D_IB;
    g->dset |= (b->bound >> B_CB & 0x3f) | (b->bound >> B_SRV & 0x3f);
}
static void buf_move(GCtx *g, GBuf *b) { // buffer chỉ đọc mà pass đang mở đã dùng: chuyển sang lát mới mang nội dung cũ, các lệnh vẽ trước vẫn đọc lát cũ, khỏi cắt pass
    if (!opt_on(OPT_GPU_MERGE) || side_of(g, &b->o) != MAIN || !g->pass.open || !g->pass.split || b->usage != G_DEFAULT || (b->use & (G_UAV | G_SO)) || b->init || b->size > 1u << 20 || g->pass.moved + b->size > 8u << 20) return;
    St old = b->st; VkBuffer h = b->h; u64 off = b->off; if (!buf_rename(b)) return;
    if (old.ws) bar_mem(g, BEF, old.ws, old.wa, VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_READ_BIT);
    copy_raw(g, BEF, h, off, b->h, b->off, b->size); b->st = (St){ .ws = VK_PIPELINE_STAGE_2_COPY_BIT, .wa = VK_ACCESS_2_TRANSFER_WRITE_BIT }; mark_at(g, &b->o, BEF); g->pass.moved += b->size; renamed(g, b); opt_count(OPT_GPU_MERGE, 1);
}
void gfx_update_buf(GCtx *g, GBuf *d, u64 off, u64 n, const void *p) {
    if (!d || off >= d->size) return;
    n = MIN(n, d->size - off); if (g->rec) { Op *o = rec(g, OP_UPB, n); o->p[0] = keep(g, d); o->q[0] = off; o->q[1] = n; if (!g->rec->bad) memcpy(o + 1, p, n); return; }
    if (!n || g->dead) return;
    if (fl_on()) fl_add(CPU_FRAMELOG_BUFFER, n);
    d->ver++; if (g->batch_up > 64u << 20 && !g->pass.open) gfx_flush(g); // nạp dồn dập: nộp bớt để vùng upload quay vòng
    if (d->shadow && off == 0 && n == d->size) d->shadow_ok = true;
    if (d->shadow && d->shadow_ok) { memcpy(d->shadow + off, p, n); if (!idle_lazy(&d->o)) { off = 0; n = d->size; p = d->shadow; } }
    // buf_use gỡ init ngay khi ghi lệnh chép đầu tiên. Trước đó chỉ CPU thấy bản này.
    if (d->init && d->init->map && opt_on(OPT_MEM_UP_PATCH)) {
        GBuf *s = d->init;
        memcpy(s->map + off, p, n);
        host_sync(g->d, s->mem, s->off + off, n, true);
        opt_count(OPT_MEM_UP_PATCH, n);
        return;
    }
    if (d->map && !d->init && idle_lazy(&d->o)) { memcpy(d->map + off, p, n); host_sync(g->d, d->mem, d->off + off, n, true); return; }
    if (d->rename && off == 0 && n == d->size && buf_rename(d)) { memcpy(d->map, p, n); host_sync(g->d, d->mem, d->off, n, true); renamed(g, d); return; }
    VkBuffer h; u64 at; GpuMem *m; void *t = upload(g, n, 16, &h, &at, &m); if (!t) return;
    memcpy(t, p, n); up_done(g, m, at, n); buf_move(g, d); int side = pick_side(g, NULL, NULL, d, NULL); buf_use(g, d, VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, true, side); copy_raw(g, side, h, at, d->h, d->off + off, n);
}
static bool clip_box(const GTex *t, u32 m, VkOffset3D *o, VkExtent3D *e) {
    u32 w = mip(t->t.w, m), h = mip(t->t.h, m), z = mip(t->t.depth, m); if (m >= t->t.mips || o->x < 0 || o->y < 0 || o->z < 0 || (u32)o->x >= w || (u32)o->y >= h || (u32)o->z >= z) return false;
    e->width = MIN(e->width, w - (u32)o->x); e->height = MIN(e->height, h - (u32)o->y); e->depth = MIN(e->depth, z - (u32)o->z); return e->width && e->height && e->depth && !((u32)o->x % t->bw) && !((u32)o->y % t->bh);
}
static VkImageAspectFlags main_aspect(const GTex *t) { return t->aspect & VK_IMAGE_ASPECT_DEPTH_BIT ? VK_IMAGE_ASPECT_DEPTH_BIT : t->aspect; }
static u64 box_at(const GTex *t, u32 m, VkOffset3D o) { if (t->t.fmt == VK_FORMAT_D32_SFLOAT_S8_UINT) return ((u64)o.y * (host_row(t, m) / 8) + (u64)o.x) * 4; return (u64)o.z * host_slice(t, m) + (u64)((u32)o.y / t->bh) * host_row(t, m) + (u64)((u32)o.x / t->bw) * t->bytes; }
static void buf_image(GCtx *g, int side, bool to_image, GTex *t, u32 m, u32 l, VkOffset3D o, VkExtent3D e, VkImageAspectFlags a, VkBuffer h, u64 off, u32 row_texels, u32 rows) {
    VkBufferImageCopy2 r = { VK_STRUCTURE_TYPE_BUFFER_IMAGE_COPY_2, NULL, off, row_texels, rows, { a, m, t->t.type == 3 ? 0 : l, 1 }, o, e }; VkCommandBuffer cb = cmd_at(g, side);
    if (to_image) { VkCopyBufferToImageInfo2 i = { VK_STRUCTURE_TYPE_COPY_BUFFER_TO_IMAGE_INFO_2, NULL, h, t->h, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &r }; load_upload(g->d, cb, &i, t->t.fmt, t->bw, t->bh, t->bytes, g->d->family); }
    else { VkCopyImageToBufferInfo2 i = { VK_STRUCTURE_TYPE_COPY_IMAGE_TO_BUFFER_INFO_2, NULL, t->h, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, h, 1, &r }; g->d->vkCmdCopyImageToBuffer2(cb, &i); }
}
static void use_src(GCtx *g, GTex *t, u32 m, u32 l, int side) { tex_use(g, t, m, 1, l, 1, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, S_XFER, VK_ACCESS_2_TRANSFER_READ_BIT, false, side); }
static void use_dst(GCtx *g, GTex *t, u32 m, u32 l, int side) { tex_use(g, t, m, 1, l, 1, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, S_XFER, VK_ACCESS_2_TRANSFER_WRITE_BIT, true, side); }
static u64 stencil_at(const GTex *t, u32 m, u32 k, VkOffset3D o) { return t->at[k] + ALIGN((u64)host_slice(t, m) * mip(t->t.depth, m), 64) + (u64)o.y * ALIGN(mip(t->t.w, m), 4) + (u64)o.x; }
void gfx_copy_tex(GCtx *g, GTex *d, u32 dmip, u32 dlayer, VkOffset3D dat, GTex *s, u32 smip, u32 slayer, VkOffset3D sat, VkExtent3D size) {
    if (g->rec) { Op *o = rec(g, OP_COPYT, sizeof dat * 3); o->p[0] = keep(g, d); o->p[1] = keep(g, s); o->u[0] = dmip; o->u[1] = dlayer; o->u[2] = smip; o->u[3] = slayer; VkOffset3D *q = (VkOffset3D *)(o + 1); q[0] = dat; q[1] = sat; memcpy(q + 2, &size, sizeof size); return; }
    if (!d || !s || g->dead || dlayer >= d->t.layers || slayer >= s->t.layers || !clip_box(s, smip, &sat, &size) || d->bytes != s->bytes) return;
    VkExtent3D e = { ALIGN(size.width, s->bw) / s->bw * d->bw, ALIGN(size.height, s->bh) / s->bh * d->bh, size.depth }; if (!clip_box(d, dmip, &dat, &e)) return;
    size.width = MIN(size.width, ALIGN(e.width, d->bw) / d->bw * s->bw); size.height = MIN(size.height, ALIGN(e.height, d->bh) / d->bh * s->bh); size.depth = MIN(size.depth, e.depth);
    size.width = MIN(size.width, mip(s->t.w, smip) - (u32)sat.x); size.height = MIN(size.height, mip(s->t.h, smip) - (u32)sat.y);
    u32 dk = dlayer * d->t.mips + dmip, sk = slayer * s->t.mips + smip; bool both_ds = (d->aspect & s->aspect & DS_ASPECTS) == DS_ASPECTS;
    if (d->host && s->host) { // hai ảnh CPU: chép bằng CPU sau khi GPU ghi xong
        wait_for(g, g->l, MAX(d->host->o.last, s->host->last_write)); u32 rows = ALIGN(size.height, s->bh) / s->bh, n = ALIGN(size.width, s->bw) / s->bw * s->bytes; host_sync(g->d, s->host->mem, 0, s->host->size, false);
        for (u32 z = 0; z < size.depth; z++) for (u32 y = 0; y < rows; y++) memmove(d->host->map + d->at[dk] + box_at(d, dmip, dat) + (u64)z * host_slice(d, dmip) + (u64)y * host_row(d, dmip), s->host->map + s->at[sk] + box_at(s, smip, sat) + (u64)z * host_slice(s, smip) + (u64)y * host_row(s, smip), n);
        host_sync(g->d, d->host->mem, 0, d->host->size, true); return;
    }
    if (s->host || d->host) {
        GTex *t = s->host ? d : s, *h = s->host ? s : d; u32 tm = s->host ? dmip : smip, tl = s->host ? dlayer : slayer, hm = s->host ? smip : dmip, hk = s->host ? sk : dk; VkOffset3D to = s->host ? dat : sat, ho = s->host ? sat : dat; VkExtent3D te = s->host ? e : size; if (t->t.samples > 1) return;
        int side = pick_side(g, t, NULL, h->host, NULL); buf_use(g, h->host, VK_PIPELINE_STAGE_2_COPY_BIT, s->host ? VK_ACCESS_2_TRANSFER_READ_BIT : VK_ACCESS_2_TRANSFER_WRITE_BIT, !s->host, side); if (s->host) use_dst(g, t, tm, tl, side); else use_src(g, t, tm, tl, side);
        buf_image(g, side, s->host != NULL, t, tm, tl, to, te, main_aspect(t), h->host->h, h->host->off + h->at[hk] + box_at(h, hm, ho), host_row(h, hm) / h->bytes * t->bw, host_slice(h, hm) / host_row(h, hm) * t->bh);
        if (both_ds) buf_image(g, side, s->host != NULL, t, tm, tl, to, te, VK_IMAGE_ASPECT_STENCIL_BIT, h->host->h, h->host->off + stencil_at(h, hm, hk, ho), ALIGN(mip(h->t.w, hm), 4), 0);
        return;
    }
    int side = pick_side(g, d, s, NULL, NULL); bool same = d == s && dmip == smip && (dlayer == slayer || d->t.type == 3);
    if (d->aspect != s->aspect && (d->aspect | s->aspect) != DS_ASPECTS && ((d->aspect | s->aspect) & VK_IMAGE_ASPECT_COLOR_BIT)) { // depth <-> màu: qua buffer tạm
        if (d->t.samples > 1 || s->t.samples > 1) return;
        u64 n = (u64)size.width * size.height * size.depth * s->bytes; GBuf *t = gbuf_new(g->d, n, 0, G_DEFAULT, NULL); if (!t) return;
        use_src(g, s, smip, slayer, side); buf_use(g, t, VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, true, side); buf_image(g, side, false, s, smip, slayer, sat, size, main_aspect(s), t->h, 0, 0, 0);
        use_dst(g, d, dmip, dlayer, side); buf_use(g, t, VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_READ_BIT, false, side); buf_image(g, side, true, d, dmip, dlayer, dat, e, main_aspect(d), t->h, 0, 0, 0); drop(t); return;
    }
    VkImageLayout ls = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, ld = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    if (same) { ls = ld = VK_IMAGE_LAYOUT_GENERAL; tex_use(g, d, dmip, 1, dlayer, 1, ls, S_XFER, VK_ACCESS_2_TRANSFER_READ_BIT | VK_ACCESS_2_TRANSFER_WRITE_BIT, true, side); } else { use_src(g, s, smip, slayer, side); use_dst(g, d, dmip, dlayer, side); }
    VkImageCopy2 r = { VK_STRUCTURE_TYPE_IMAGE_COPY_2, NULL, { d->aspect & s->aspect, smip, s->t.type == 3 ? 0 : slayer, 1 }, sat, { d->aspect & s->aspect, dmip, d->t.type == 3 ? 0 : dlayer, 1 }, dat, size };
    VkCopyImageInfo2 i = { VK_STRUCTURE_TYPE_COPY_IMAGE_INFO_2, NULL, s->h, ls, d->h, ld, 1, &r }; load_copy(g->d, cmd_at(g, side), &i, d->t.fmt, d->bw, d->bh, d->bytes, g->d->family);
}
void gfx_update_tex(GCtx *g, GTex *d, u32 m, u32 layer, const VkOffset3D *at, const VkExtent3D *size, const void *p, u32 row, u32 slice) {
    if (!d || !p) return;
    VkOffset3D o = at ? *at : off3(0); VkExtent3D e = size ? *size : (VkExtent3D){ ~0u, ~0u, ~0u }; if (layer >= d->t.layers || !clip_box(d, m, &o, &e)) return;
    u32 n = ALIGN(e.width, d->bw) / d->bw * d->bytes, rows = ALIGN(e.height, d->bh) / d->bh; u64 total = (u64)n * rows * e.depth;
    if (g->rec) {
        Op *q = rec(g, OP_UPT, total + sizeof o + sizeof e); q->p[0] = keep(g, d); q->u[0] = m; q->u[1] = layer; q->u[2] = n; q->u[3] = n * rows; if (g->rec->bad) return;
        u8 *w = (u8 *)(q + 1); memcpy(w, &o, sizeof o); memcpy(w + sizeof o, &e, sizeof e); w += sizeof o + sizeof e; for (u32 z = 0; z < e.depth; z++) for (u32 y = 0; y < rows; y++, w += n) memcpy(w, (const u8 *)p + (u64)z * slice + (u64)y * row, n);
        return;
    }
    if (g->dead || d->t.samples > 1) return;
    if (g->batch_up > 64u << 20 && !g->pass.open) gfx_flush(g);
    if (d->host) { wait_for(g, g->l, d->host->o.last); for (u32 z = 0; z < e.depth; z++) for (u32 y = 0; y < rows; y++) memcpy(d->host->map + d->at[layer * d->t.mips + m] + box_at(d, m, o) + (u64)z * host_slice(d, m) + (u64)y * host_row(d, m), (const u8 *)p + (u64)z * slice + (u64)y * row, n); host_sync(g->d, d->host->mem, 0, d->host->size, true); return; }
    VkBuffer h; u64 off; GpuMem *gm; const bool d32 = d->t.fmt == VK_FORMAT_D32_SFLOAT_S8_UINT, ds = d32 || d->t.fmt == VK_FORMAT_D24_UNORM_S8_UINT; u64 extra = ds ? (u64)e.width * e.height * e.depth : 0;
    u8 *w = upload(g, total + extra, d->bytes & (d->bytes - 1) ? d->bytes * 16 : 16, &h, &off, &gm); if (!w) return;
    for (u32 z = 0; z < e.depth; z++) for (u32 y = 0; y < rows; y++) memcpy(w + ((u64)z * rows + y) * n, (const u8 *)p + (u64)z * slice + (u64)y * row, n);
    if (d32) for (u64 k = 0; k < extra; k++) { w[total + k] = w[k * 8 + 4]; memmove(w + k * 4, w + k * 8, 4); }
    else if (ds) for (u64 k = 0; k < extra; k++) w[total + k] = w[k * 4 + 3]; // D24S8 của Direct3D gộp stencil ở byte cao
    up_done(g, gm, off, total + extra); int side = pick_side(g, d, NULL, NULL, NULL); use_dst(g, d, m, layer, side); buf_image(g, side, true, d, m, layer, o, e, main_aspect(d), h, off, 0, 0);
    if (ds) buf_image(g, side, true, d, m, layer, o, e, VK_IMAGE_ASPECT_STENCIL_BIT, h, off + total, 0, 0);
}

// ---- map ----
bool gfx_map_buf(GCtx *g, GBuf *b, int mode, bool nowait, void **p) {
    *p = NULL; if (!b) return false;
    if (g->rec) {
        int k = 0; while (k < g->ndmap && g->dmap[k].o != &b->o) k++;
        if (k < g->ndmap && mode != 3) { *p = g->dmap[k].p; return true; }
        if (mode != 3 && mode != 4 && mode != 1) return false;
        GList *l = g->rec; u8 *m = calloc(1, b->size + 64); if (!m) return false;
        if (l->nm == l->cm) { int cap = l->cm ? l->cm * 2 : 32; u8 **t = realloc(l->mem, (size_t)cap * sizeof *t); if (!t) { free(m); return false; } l->mem = t; l->cm = cap; }
        l->mem[l->nm++] = m; if (k == g->ndmap) { if (k == g->cdmap) { int cap = k ? k * 2 : 32; void *t = realloc(g->dmap, (size_t)cap * sizeof *g->dmap); if (!t) return false; g->dmap = t; g->cdmap = cap; } g->ndmap++; }
        g->dmap[k].o = &b->o; g->dmap[k].p = m; *p = m; return true;
    }
    b->map_mode = mode;
    // NO_OVERWRITE bỏ qua lượt đọc nhưng phải đợi GPU ghi xong trước khi x86 lấy bản sao.
    if (b->usage == G_STAGING || (mode == 4 && b->usage == G_DYNAMIC && b->map && !b->init && b->last_write)) {
        u64 v = mode == 0 || b->usage == G_DYNAMIC ? b->last_write : b->o.last; Line *l = b->o.line;
        if (l && v > l->done) { line_poll(l); if (v > l->done) { if (nowait) { if (l == g->l && v >= l->cur) gfx_flush(g); return false; } wait_for(g, l, v); } }
        host_sync(g->d, b->mem, b->off, b->size, false); *p = b->map; return b->map != NULL;
    }
    if (b->map && (b->usage == G_DYNAMIC || (mode == 3 && b->rename) || idle_now(&b->o)) && !b->init) {
        if (mode == 3) { if (!b->rename || !buf_rename(b)) { if (nowait && !idle(&b->o)) return false; wait_for(g, b->o.line ? b->o.line : g->l, b->o.last); } else renamed(g, b); }
        else if (mode != 4 && !idle_now(&b->o)) { if (nowait) { if (b->o.line == g->l && b->o.last >= g->l->cur) gfx_flush(g); return false; } wait_for(g, b->o.line, b->o.last); }
        *p = b->map; return true;
    }
    if (!b->tmp) b->tmp = malloc(b->size + 1); // buffer thường: bản tạm trên CPU, trả về lúc unmap
    if (!b->tmp) return false;
    if (b->shadow && b->shadow_ok) memcpy(b->tmp, b->shadow, b->size);
    else if (mode != 3) {
        GBuf *t = gbuf_new(g->d, b->size, 0, G_STAGING, NULL); if (!t) return false;
        gfx_copy_buf(g, t, 0, b, 0, b->size); wait_for(g, g->l, t->o.last); host_sync(g->d, t->mem, 0, t->size, false); memcpy(b->tmp, t->map, b->size); drop(t);
    }
    *p = b->tmp; return true;
}
void gfx_unmap_buf(GCtx *g, GBuf *b) {
    if (!b) return;
    if (g->rec) { for (int k = 0; k < g->ndmap; k++) if (g->dmap[k].o == &b->o) { Op *o = rec(g, OP_FILLB, 0); o->p[0] = keep(g, b); o->p[1] = g->dmap[k].p; } return; }
    if (b->tmp) { u8 *t = b->tmp; b->tmp = NULL; if (b->map_mode) gfx_update_buf(g, b, 0, b->size, t); free(t); return; }
    if (b->map_mode && b->map) { b->ver++; host_sync(g->d, b->mem, b->off, b->size, true); if (b->bound >> B_SRV & 0x3f) g->dres |= (u8)(b->bound >> B_SRV & 0x3f); }
}
static void ds_merge(GTex *t, u32 k, bool split) { // Direct3D để stencil chung với depth (byte cao của D24S8, từ thứ hai của D32S8X24), Vulkan để riêng từng mặt
    const VkFormat f = t->t.fmt; if (f != VK_FORMAT_D24_UNORM_S8_UINT && f != VK_FORMAT_D32_SFLOAT_S8_UINT) return;
    u32 m = k % t->t.mips, w = mip(t->t.w, m), h = mip(t->t.h, m); u8 *base = t->host->map + t->at[k];
    if (f == VK_FORMAT_D32_SFLOAT_S8_UINT) { // depth của GPU nằm sít 4 byte một điểm; nới ra 8 byte ngay tại chỗ, từ cuối về đầu, rồi gom lại lúc unmap
        if (split == !t->sh[k].ok && !(split && t->sh[k].mode >= 3)) return;
        t->sh[k].ok = !split;
        const u32 pw = host_row(t, m) / 8; for (u64 i = 0, n = (u64)pw * h; i < n; i++) {
            u64 p = split ? i : n - 1 - i; if (p % pw >= w) continue;
            u8 *s = t->host->map + stencil_at(t, m, k, (VkOffset3D){ (i32)(p % pw), (i32)(p / pw), 0 }); u32 v[2]; memcpy(v, base + (split ? p * 8 : p * 4), split ? 8 : 4);
            if (split) { *s = (u8)v[1]; memcpy(base + p * 4, v, 4); } else { v[1] = *s; memcpy(base + p * 8, v, 8); }
        }
        return;
    }
    for (u32 y = 0; y < h; y++) { u8 *d = base + (u64)y * host_row(t, m), *s = t->host->map + stencil_at(t, m, k, (VkOffset3D){ 0, (i32)y, 0 }); for (u32 x = 0; x < w; x++) if (split) s[x] = d[x * 4 + 3]; else d[x * 4 + 3] = s[x]; }
}
bool gfx_map_tex(GCtx *g, GTex *t, u32 m, u32 layer, int mode, bool nowait, void **p, u32 *row, u32 *slice) {
    *p = NULL; if (!t || m >= t->t.mips || layer >= t->t.layers || t->t.samples > 1) return false;
    u32 k = layer * t->t.mips + m; *row = host_row(t, m); *slice = host_slice(t, m); u64 n = (u64)*slice * mip(t->t.depth, m);
    if (g->rec) {
        if (mode != 3) return false;
        GList *l = g->rec; u8 *q = calloc(1, n + 64); if (!q) return false;
        if (l->nm == l->cm) { int cap = l->cm ? l->cm * 2 : 32; u8 **a = realloc(l->mem, (size_t)cap * sizeof *a); if (!a) { free(q); return false; } l->mem = a; l->cm = cap; }
        l->mem[l->nm++] = q; Op *o = rec(g, OP_FILLT, 0); o->p[0] = keep(g, t); o->p[1] = q; o->u[0] = m; o->u[1] = layer; o->u[2] = *row; o->u[3] = *slice; *p = q; return true;
    }
    if (t->host) { void *b; if (!gfx_map_buf(g, t->host, mode == 3 || mode == 4 ? 1 : mode, nowait, &b)) return false; t->sh[k].mode = mode; if (mode != 3 && mode != 4) ds_merge(t, k, false); *p = (u8 *)b + t->at[k]; return true; }
    Shadow *s = &t->sh[k]; bool have = s->ok; if (!s->p) { s->p = calloc(1, n + 64); have = false; if (s->p) shadow_ram(t, (int)k, 1); } if (!s->p) return false;
    if (mode != 3 && !have) { // cần nội dung cũ: chép từ GPU về
        if (nowait && !idle_now(&t->o)) return false;
        GTexDesc q = t->t; q.w = mip(q.w, m); q.h = mip(q.h, m); q.depth = mip(q.depth, m); q.layers = q.mips = 1; q.usage = G_STAGING; GTex *h = gtex_new(g->d, &q, NULL); if (!h) return false;
        gfx_copy_tex(g, h, 0, 0, off3(0), t, m, layer, off3(0), (VkExtent3D){ q.w, q.h, q.depth }); void *b; u32 r2, s2; if (gfx_map_tex(g, h, 0, 0, 0, false, &b, &r2, &s2)) for (u32 z = 0; z < q.depth; z++) for (u32 y = 0; y < *slice / *row; y++) memcpy(s->p + (u64)z * *slice + (u64)y * *row, (u8 *)b + (u64)z * s2 + (u64)y * r2, MIN(*row, r2));
        drop(h); s->ok = true;
    }
    s->mode = mode; s->held = true; *p = s->p; return true;
}
void gfx_unmap_tex(GCtx *g, GTex *t, u32 m, u32 layer) {
    if (g->rec || !t || m >= t->t.mips || layer >= t->t.layers) return;
    u32 k = layer * t->t.mips + m; if (t->host) { if (t->sh[k].mode || t->sh[k].ok) ds_merge(t, k, true); if (t->sh[k].mode) gfx_unmap_buf(g, t->host); return; }
    Shadow *s = &t->sh[k]; if (!s->p) return;
    if (s->mode) gfx_update_tex(g, t, m, layer, NULL, NULL, s->p, host_row(t, m), host_slice(t, m));
    s->ok = t->t.usage == G_DYNAMIC; s->held = false; s->at = g->l->cur; if (!s->ok) { shadow_ram(t, (int)k, -1); free(s->p); s->p = NULL; }
    else if (!t->listed && opt_on(OPT_MEM_SINGLE)) { pthread_mutex_lock(&life_mu); if (dyn_n == dyn_cap) { int cap = dyn_cap ? dyn_cap * 2 : 64; GTex **q = realloc(dyn, (size_t)cap * sizeof *q); if (q) { dyn = q; dyn_cap = cap; } } if (dyn_n < dyn_cap) { dyn[dyn_n++] = t; t->listed = true; } pthread_mutex_unlock(&life_mu); }
}

// ---- nộp lệnh ----
static void sweep_pipes(GCtx *g) { // shader đã chết thì pipeline dựng từ nó cũng bỏ
    pthread_mutex_lock(&life_mu); u32 from = g->dead_seen, to = (u32)dead_n; u32 *ids = to > from ? malloc((to - from) * 4ul) : NULL; if (ids) memcpy(ids, dead_ids + from, (to - from) * 4ul); pthread_mutex_unlock(&life_mu); if (!ids) return;
    for (int b = 0; b < COUNT(g->pt); b++) for (Pipe **p = &g->pt[b]; *p;) {
        Pipe *q = *p; bool hit = false; for (u32 k = 0; k < to - from && !hit; k++) for (int j = 0; j < 5; j++) hit |= q->key.sh[j] == ids[k];
        if (hit && q->last <= g->l->done) { *p = q->next; if (q->h) g->d->vkDestroyPipeline(g->d->h, q->h, NULL); pending_drop(g->d, q->pending); free(q); g->npipe--; } else { if (hit) to = from; p = &q->next; } // còn đang chạy: để lần sau
    }
    if (to > from) for (int c = 0; c < g->ncp;) { bool hit = false; for (u32 k = 0; k < to - from; k++) hit |= g->cp[c].id == ids[k]; if (hit && g->cp[c].last <= g->l->done) { if (g->cp[c].h) g->d->vkDestroyPipeline(g->d->h, g->cp[c].h, NULL); g->cp[c] = g->cp[--g->ncp]; } else { if (hit) to = from; c++; } }
    if (to > from) g->dead_seen = to;
    free(ids);
}
static void buf_trim(GCtx *g) { // buffer đổi tên nhiều lúc nạp cảnh, sau đó hết cần: trả khối lát cuối. Lát cuối đang dùng thì chuyển nội dung về khối trước
    u64 got = 0, moved = 0; pthread_mutex_lock(&life_mu); // giữ khóa để buffer trong bảng không bị hủy giữa chừng
    for (int k = 0; k < many_n; k++) {
        GBuf *b = many[k]; if (b->o.line != g->l || b->nblk < 2 || atomic_load(&b->o.refs) < 1) continue;
        const u32 want = b->renames * NBATCH / TRIM_EVERY * 2 + 4; b->renames = 0;
        while (b->nblk >= 2) {
            Blk *z = &b->blk[b->nblk - 1]; const u32 keep = z->first; if (keep < want && keep < b->nslice / 2) break;
            bool busy = false; int free_at = -1; for (u32 j = 0; j < b->old_n; j++) { const Slice *s = &b->old[(b->old_at + j) % b->old_cap]; const bool done = s->last <= s->line->done; if (s->id >= keep) busy |= !done; else if (done && free_at < 0) free_at = (int)j; }
            if (busy) break;
            if (b->slice >= keep) { // đang đứng ở khối cuối
                if (!idle(&b->o) || free_at < 0 || moved + b->size > 1u << 20 || !b->map) break;
                Slice *s = &b->old[(b->old_at + (u32)free_at) % b->old_cap]; const u8 *from = b->map; const u32 was = b->slice; moved += b->size; host_sync(g->d, b->mem, b->off, b->size, false);
                buf_pick(b, s->id); s->id = was; memcpy(b->map, from, b->size); host_sync(g->d, b->mem, b->off, b->size, true); memset(&b->st, 0, sizeof b->st); renamed(g, b);
            }
            u32 n = 0; for (u32 j = 0; j < b->old_n; j++) { Slice s = b->old[(b->old_at + j) % b->old_cap]; if (s.id < keep) b->old[(b->old_at + n++) % b->old_cap] = s; }
            b->old_n = n; b->nslice = keep; got += z->m.size; slice_drop(z); g->d->vkDestroyBuffer(g->d->h, z->h, NULL); gpu_free(g->d, &z->m); b->nblk--;
        }
    }
    pthread_mutex_unlock(&life_mu); if (got) opt_count(OPT_MEM_SINGLE, got);
}
// Máy thiếu RAM: bo_nho.c gọi từ luồng của nó, còn GCtx thì chỉ luồng chủ được đụng. Nên ở đây chỉ để lại lời nhắn, lần nộp lệnh kế tiếp mới dọn.
static _Atomic u32 trim_ask, trim_level;
static u64 gfx_trimmer(int level, void *who) { (void)who; if (opt_on(OPT_MEM_TRIM)) { atomic_store(&trim_level, (u32)level); atomic_fetch_add(&trim_ask, 1); } return 0; }
static void pools_trim(GCtx *g, u64 old) { // pipeline lâu không dùng (dựng lại được từ cache), descriptor pool thừa
    Dev *d = g->d; int gone = 0;
    for (int b = 0; b < COUNT(g->pt); b++) for (Pipe **p = &g->pt[b]; *p;) { Pipe *q = *p; if (q->last + old < g->l->cur && q->last <= g->l->done) { *p = q->next; if (q->h) d->vkDestroyPipeline(d->h, q->h, NULL); pending_drop(g->d, q->pending); free(q); g->npipe--; gone++; } else p = &q->next; }
    for (int k = 0; k < NBATCH; k++) { Batch *b = &g->b[k]; if ((k == g->bi && g->open) || b->val > g->l->done) continue; while (!opt_on(OPT_MEM_DYNAMIC) && b->ndp > b->dpi + 1) d->vkDestroyDescriptorPool(d->h, b->dp[--b->ndp], NULL), gone++; }
    opt_unit(OPT_MEM_TRIM, "món đã bỏ"); if (gone) opt_count(OPT_MEM_TRIM, (u64)gone);
}
static void shadow_trim(GCtx *g, u64 age) { // ảnh động không ai ghi nữa (bảng chữ, ảnh giao diện): bỏ bản CPU. Lần sau cần nội dung cũ thì chép từ GPU về
    u64 got = 0; pthread_mutex_lock(&life_mu);
    for (int i = 0; i < dyn_n;) {
        GTex *t = dyn[i]; bool left = false; if (t->o.line != g->l || atomic_load(&t->o.refs) < 1) { i++; continue; }
        for (int k = 0; k < t->subs; k++) { Shadow *s = &t->sh[k]; if (!s->p) continue; if (s->held || s->at + age > g->l->cur) { left = true; continue; } shadow_ram(t, k, -1); free(s->p); s->p = NULL; s->ok = false; got += (u64)host_slice(t, (u32)k % t->t.mips) * mip(t->t.depth, (u32)k % t->t.mips); }
        if (left) i++; else { dyn[i] = dyn[--dyn_n]; t->listed = false; }
    }
    pthread_mutex_unlock(&life_mu); if (got) opt_count(OPT_MEM_SINGLE, got);
}
static void spare_trim(GCtx *g, u64 age) { for (int k = 0; k < g->nspare;) if (g->spare[k].last + age <= g->l->cur) { g->d->vkDestroyBuffer(g->d->h, g->spare[k].h, NULL); gpu_free(g->d, &g->spare[k].m); g->spare[k] = g->spare[--g->nspare]; } else k++; } // khối upload không ai lấy lại trong vài khung
// Mười sáu lô nộp gần nhất, để lệnh "xep" cho biết GPU đang dừng ở lô nào và lô đó làm gì
static struct { Line *l; u64 val, draws, passes, bars, imgs, up, at, back; u32 cs, ind, size[3], ncb; } sub_log[16]; static _Atomic u32 sub_at; static _Atomic u32 sub_cs, sub_ind, sub_size[3];
void gfx_report(FILE *f); void gfx_report(FILE *f) {
    for (Line *l = lines; l; l = l->next) { u64 v = 0; l->d->vkGetSemaphoreCounterValue(l->d->h, l->sem, &v); fprintf(f, "gpu: làn %p%s nộp tới %llu, xong tới %llu\n", (void *)l, l->busy ? "" : " (nghỉ)", (unsigned long long)l->cur - 1, (unsigned long long)v); }
    const u64 t = now_ns();
    for (u32 n = atomic_load(&sub_at), k = n > 16 ? n - 16 : 0; k < n; k++) { __typeof__(*sub_log) *q = &sub_log[k & 15]; fprintf(f, "gpu: lô %llu trước đây %.1f ms%s: %u cb, %llu pass, %llu vẽ, %u dispatch (%u gián tiếp, lớn nhất %ux%ux%u), %llu rào, %llu ảnh, %llu KB\n", (unsigned long long)q->val, (double)(t - q->at) / 1e6, q->back ? "" : " CHƯA RA KHỎI vkQueueSubmit2", q->ncb, (unsigned long long)q->passes, (unsigned long long)q->draws, q->cs, q->ind, q->size[0], q->size[1], q->size[2], (unsigned long long)q->bars, (unsigned long long)q->imgs, (unsigned long long)q->up >> 10); }
}
static void sub_dispatch(u32 x, u32 y, u32 z) {
    atomic_fetch_add_explicit(&sub_cs, 1, memory_order_relaxed); if (!x) { atomic_fetch_add_explicit(&sub_ind, 1, memory_order_relaxed); return; }
    if ((u64)x * y * z > (u64)sub_size[0] * sub_size[1] * sub_size[2]) { sub_size[0] = x; sub_size[1] = y; sub_size[2] = z; }
}
// Chỉ thu vùng tạm nội bộ đã qua timeline, không đụng buffer game.
static void upload_collect(GCtx *g) {
    Dev *d = g->d;
    for (int i = 0; i < NBATCH; i++) {
        Batch *b = &g->b[i];
        if (!b->nup || !vram_batch_done(g->dead, g->open && i == g->bi, b->val, g->l->done)) continue;
        for (int j = 0; j < b->nup; j++) {
            Up *u = &b->up[j];
            if (opt_on(OPT_MEM_DYNAMIC)) {
                atomic_fetch_sub(&ram_zones[Z_UPLOAD].used, u->at);
            }
            u64 bytes = u->m.size;
            d->vkDestroyBuffer(d->h, u->h, NULL);
            gpu_free(d, &u->m);
            if (opt_on(OPT_MEM_DYNAMIC)) ram_give(Z_UPLOAD, u->size);
            opt_count(OPT_VRAM_BATCH, bytes);
        }
        b->nup = 0;
    }
}
void gfx_flush(GCtx *g) {
    if (g->rec) return;
    Dev *d = g->d; end_pass(g); clear_all(g); if (g->dead) return;
    if (up_head && !g->no_drain) drain_uploads(g);
    if (!g->open) { line_poll(g->l); if (opt_on(OPT_VRAM_BATCH)) upload_collect(g); sweep(); return; }
    if (g->host_wr) bar_mem(g, MAIN, S_XFER, VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_HOST_BIT, VK_ACCESS_2_HOST_READ_BIT);
    g->host_wr = false; bars_flush(g, PRE); bars_flush(g, MAIN);
    Batch *b = &g->b[g->bi]; VkCommandBufferSubmitInfo few[64], *c = b->nseq < COUNT(few) ? few : malloc(((size_t)b->nseq + 1) * sizeof *c); u32 n = 0; if (!c) return;
    if (g->ts && (g->pre_used || g->main_used)) { // đo GPU bận bao lâu; mốc đầu nằm ở PRE
        d->vkCmdResetQueryPool(b->pre, g->ts, (u32)g->bi * 2, 2); d->vkCmdWriteTimestamp2(b->pre, VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT, g->ts, (u32)g->bi * 2); d->vkCmdWriteTimestamp2(b->main, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, g->ts, (u32)g->bi * 2 + 1); g->pre_used = g->main_used = b->ts = true;
    }
    d->vkEndCommandBuffer(b->pre); d->vkEndCommandBuffer(b->main);
    if (g->pre_used) c[n++] = (VkCommandBufferSubmitInfo){ VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO, NULL, b->pre, 0 };
    if (g->main_used) for (int k = 0; k < b->nseq; k++) c[n++] = (VkCommandBufferSubmitInfo){ VK_STRUCTURE_TYPE_COMMAND_BUFFER_SUBMIT_INFO, NULL, b->seq[k], 0 };
    VkSemaphoreSubmitInfo s = { VK_STRUCTURE_TYPE_SEMAPHORE_SUBMIT_INFO, NULL, g->l->sem, g->l->cur, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, 0 }; VkSubmitInfo2 i = { VK_STRUCTURE_TYPE_SUBMIT_INFO_2, NULL, 0, 0, NULL, n, c, 1, &s };
    static Stats was; const u32 at_ = atomic_fetch_add(&sub_at, 1) & 15; // một ngữ cảnh chính nên was đủ dùng; nhiều ngữ cảnh thì số chỉ gần đúng
    sub_log[at_].l = g->l; sub_log[at_].val = g->l->cur; sub_log[at_].draws = g->st.draws - was.draws; sub_log[at_].passes = g->st.passes - was.passes; sub_log[at_].bars = g->st.barriers - was.barriers; sub_log[at_].imgs = g->st.images - was.images; sub_log[at_].up = g->batch_up; sub_log[at_].ncb = n;
    sub_log[at_].cs = atomic_exchange(&sub_cs, 0); sub_log[at_].ind = atomic_exchange(&sub_ind, 0); for (int k = 0; k < 3; k++) sub_log[at_].size[k] = atomic_exchange(&sub_size[k], 0);
    was = g->st; sub_log[at_].at = now_ns(); sub_log[at_].back = 0;
    pthread_mutex_lock(&d->queue_mu); VkResult e = gpu_submit(d, d->queue, &i, VK_NULL_HANDLE); pthread_mutex_unlock(&d->queue_mu); if (c != few) free(c);
    sub_log[at_].back = 1;
    frame_submit();
    b->val = g->l->cur++; g->bi = (g->bi + 1) % NBATCH; g->open = false; g->asked = 0; g->st.submits++;
    if (e != VK_SUCCESS) { fprintf(stderr, "vigil-run: GPU không nhận lệnh vẽ (%d)\n", e); g->dead = true; g->l->done = b->val; }
    const u32 ask = atomic_load(&trim_ask); if (ask != g->trimmed) { g->trimmed = ask; line_poll(g->l); spare_trim(g, 0); buf_trim(g); shadow_trim(g, 1); pools_trim(g, atomic_load(&trim_level) >= 3 ? 64 : 1024); }
    if (opt_on(OPT_MEM_DRAIN) && ram_guard(0)) spare_trim(g, 0);
    if (opt_on(OPT_MEM_SINGLE) || opt_on(OPT_MEM_DYNAMIC)) { spare_trim(g, NBATCH * 2); if (g->l->cur % TRIM_EVERY == 0) { line_poll(g->l); buf_trim(g); shadow_trim(g, TRIM_EVERY * 4); } }
    line_poll(g->l); if (opt_on(OPT_VRAM_BATCH)) upload_collect(g); sweep(); if (g->dead_seen != (u32)dead_n) sweep_pipes(g);
}
void gfx_flush_soft(GCtx *g) { // chương trình gọi Flush: lô còn quá nhỏ thì để dành, Present, Map và query vẫn nộp như thường
    if (g->rec) return;
    if (opt_on(OPT_SYNC_BATCH) && g->open && g->batch_draws < 50 && g->batch_up < 4u << 20) { opt_count(OPT_SYNC_BATCH, 1); return; }
    gfx_flush(g);
}
void gfx_finish(GCtx *g) { if (g->rec) return; gfx_flush(g); if (!g->dead) wait_for(g, g->l, g->l->cur - 1); if (opt_on(OPT_VRAM_BATCH)) upload_collect(g); sweep(); }
void gfx_stats(const GCtx *g, u64 out[20]) { memset(out, 0, 160); memcpy(out, &g->st, MIN(sizeof g->st, 160)); }
u32 gfx_present(GCtx *g, Swap *s, GTex *back, int interval) {
    if (g->rec || !back || !back->h) return DXGI_ERROR_INVALID_CALL;
    cb_of(g, MAIN); end_pass(g);
    if (back->t.samples > 1) { // swapchain đời cũ có MSAA: gộp mẫu sang ảnh thường trước
        if (g->flat && (g->flat->t.w != back->t.w || g->flat->t.h != back->t.h || g->flat->t.fmt != back->t.fmt)) { drop(g->flat); g->flat = NULL; }
        if (!g->flat) { GTexDesc q = { .w = back->t.w, .h = back->t.h, .type = 2, .fmt = back->t.fmt, .use = G_RT }; g->flat = gtex_new(g->d, &q, NULL); if (!g->flat) return E_OUTOFMEMORY; }
        gfx_resolve(g, g->flat, 0, 0, back, 0, 0, 0); back = g->flat;
    }
    tex_use(g, back, 0, 1, 0, 1, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, S_XFER, VK_ACCESS_2_TRANSFER_READ_BIT, false, MAIN); gfx_flush(g); if (g->dead) return DXGI_ERROR_DEVICE_REMOVED;
    u32 r = s ? swap_present_image(s, back->h, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, back->t.fmt, back->t.w, back->t.h, interval, true, back->t.samples) : D3D_OK; g->st.frames++;
    if (g->ts_sum) { frame_gpu_busy(g->ts_sum); g->ts_sum = 0; }
    if (g->st.frames % 64 == 0) for (int k = 0; k < COUNT(g->guess); k++) if (g->guess[k].key && g->guess[k].last + 256 < g->l->cur) guess_drop(&g->guess[k]); // thôi giữ ảnh của cảnh cũ
    static int show = -1; if (show < 0) { const char *e = getenv("VIGIL_STATS"); show = e && *e && *e != '0'; }
    if (show && g->st.frames % 60 == 0) {
        Stats *a = &g->st, *z = &g->st0; double f = (double)(a->frames - z->frames);
        fprintf(stderr, "vigil-run: mỗi khung %.1f pass, %.1f rào chắn (%.1f ảnh), %.1f lần cắt pass, %.1f lệnh vẽ, %.1f set mới, %.1f lần nộp; %d pipeline\n", (double)(a->passes - z->passes) / f, (double)(a->barriers - z->barriers) / f, (double)(a->images - z->images) / f, (double)(a->cuts - z->cuts) / f,
                (double)(a->draws - z->draws) / f, (double)(a->sets - z->sets) / f, (double)(a->submits - z->submits) / f, g->npipe); *z = *a;
    }
    return r;
}

// ---- resolve, blit, mip ----
static VkDescriptorSetLayout meta_layout(GCtx *g) {
    Dev *d = g->d; if (g->meta_pl) return g->meta_dsl;
    VkDescriptorSetLayoutBinding b = { 0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, NULL }; g->meta_dsl = dsl_get(d, &b, 1); VkPushConstantRange pr = { VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, 24 };
    VkPipelineLayoutCreateInfo i = { VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, NULL, 0, 1, &g->meta_dsl, 1, &pr }; if (d->vkCreatePipelineLayout(d->h, &i, NULL, &g->meta_pl) != VK_SUCCESS) return VK_NULL_HANDLE;
    const u32 *code[3] = { meta_vs_code, meta_fs0_code, meta_fs1_code }; size_t n[3] = { sizeof meta_vs_code, sizeof meta_fs0_code, sizeof meta_fs1_code }; VkShaderModule *m[3] = { &g->meta_vs, &g->meta_fs[0], &g->meta_fs[1] };
    for (int k = 0; k < 3; k++) { VkShaderModuleCreateInfo s = { VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, NULL, 0, n[k], code[k] }; d->vkCreateShaderModule(d->h, &s, NULL, m[k]); }
    for (int k = 0; k < 2; k++) { VkSamplerCreateInfo s = { .sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO, .magFilter = (VkFilter)k, .minFilter = (VkFilter)k, .addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE, .addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE, .addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE, .maxLod = 16 }; d->vkCreateSampler(d->h, &s, NULL, &g->meta_samp[k]); }
    return g->meta_dsl;
}
static VkPipeline meta_pipe(GCtx *g, VkFormat f, bool depth, u32 samples) {
    u32 key = (u32)f << 8 | samples << 1 | depth; for (int k = 0; k < g->nmeta; k++) if (g->meta[k].key == key) return g->meta[k].h;
    if (g->nmeta == COUNT(g->meta)) { gfx_finish(g); for (int k = 0; k < g->nmeta; k++) g->d->vkDestroyPipeline(g->d->h, g->meta[k].h, NULL); g->nmeta = 0; cb_of(g, MAIN); }
    VkPipelineShaderStageCreateInfo st[2] = { { .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_VERTEX_BIT, .module = g->meta_vs, .pName = "main" }, { .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_FRAGMENT_BIT, .module = g->meta_fs[depth], .pName = "main" } };
    VkPipelineVertexInputStateCreateInfo vs = { .sType = VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO }; VkPipelineInputAssemblyStateCreateInfo ia = { .sType = VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO, .topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST };
    VkPipelineViewportStateCreateInfo vp = { .sType = VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO }; VkPipelineRasterizationStateCreateInfo rs = { .sType = VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO, .lineWidth = 1 };
    VkPipelineMultisampleStateCreateInfo ms = { .sType = VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO, .rasterizationSamples = (VkSampleCountFlagBits)samples }; VkPipelineDepthStencilStateCreateInfo ds = { .sType = VK_STRUCTURE_TYPE_PIPELINE_DEPTH_STENCIL_STATE_CREATE_INFO, .depthTestEnable = depth, .depthWriteEnable = depth, .depthCompareOp = VK_COMPARE_OP_ALWAYS };
    VkPipelineColorBlendAttachmentState cb = { .colorWriteMask = 15 }; VkPipelineColorBlendStateCreateInfo bs = { .sType = VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO, .attachmentCount = !depth, .pAttachments = &cb };
    static const VkDynamicState dy[] = { VK_DYNAMIC_STATE_VIEWPORT_WITH_COUNT, VK_DYNAMIC_STATE_SCISSOR_WITH_COUNT }; VkPipelineDynamicStateCreateInfo di = { VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO, NULL, 0, 2, dy };
    VkPipelineRenderingCreateInfo ri = { VK_STRUCTURE_TYPE_PIPELINE_RENDERING_CREATE_INFO, NULL, 0, !depth, &f, depth && fmt_depth(f) ? f : 0, depth && fmt_stencil(f) ? f : 0 }; VkPipeline h = VK_NULL_HANDLE;
    VkGraphicsPipelineCreateInfo i = { .sType = VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, .pNext = &ri, .stageCount = 2, .pStages = st, .pVertexInputState = &vs, .pInputAssemblyState = &ia, .pViewportState = &vp, .pRasterizationState = &rs, .pMultisampleState = &ms, .pDepthStencilState = &ds, .pColorBlendState = &bs, .pDynamicState = &di, .layout = g->meta_pl };
    if (g->d->vkCreateGraphicsPipelines(g->d->h, g->d->cache, 1, &i, NULL, &h) != VK_SUCCESS) return VK_NULL_HANDLE;
    g->meta[g->nmeta].key = key; g->meta[g->nmeta++].h = h; return h;
}
static void blit_draw(GCtx *g, GView *d, const VkRect2D *dr, GView *s, const float uv[4], bool linear) { // d: view RT hoặc DSV, s: view SRV một mức
    if (!meta_layout(g)) return;
    view_prep(g, d); view_prep(g, s);
    bool depth = d->v.tex->aspect & DS_ASPECTS; State keep_s = g->s; g->s.nrt = !depth; memset(g->s.rt, 0, sizeof g->s.rt); g->s.rt[0] = depth ? NULL : d; g->s.ds = depth ? d : NULL;
    cb_of(g, MAIN); if (g->pass.open) end_pass(g);
    VkPipeline p = meta_pipe(g, depth ? d->v.tex->t.fmt : d->v.fmt, depth, d->v.tex->t.samples); VkImageView iv = view_as(s, VK_IMAGE_VIEW_TYPE_2D_ARRAY, false); VkDescriptorSet h = p && iv ? set_alloc(g, g->meta_dsl) : VK_NULL_HANDLE;
    if (h) { mark(g, &s->o, true); tex_use(g, s->v.tex, s->v.mip, s->v.mips, s->v.layer, s->v.layers, s->lay, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, VK_ACCESS_2_SHADER_READ_BIT, false, MAIN); }
    if (h && begin_pass(g)) {
        VkDescriptorImageInfo ii = { g->meta_samp[linear], iv, s->lay }; VkWriteDescriptorSet w = { .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = h, .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, .pImageInfo = &ii }; g->d->vkUpdateDescriptorSets(g->d->h, 1, &w, 0, NULL);
        VkCommandBuffer cb = cb_of(g, MAIN); VkViewport vp = { (float)dr->offset.x, (float)dr->offset.y, (float)dr->extent.width, (float)dr->extent.height, 0, 1 }; struct { float uv[4], layer, lod; } pc = { { uv[0], uv[1], uv[2], uv[3] }, 0, 0 };
        i64 x0 = MAX(dr->offset.x, 0), y0 = MAX(dr->offset.y, 0), x1 = MIN((i64)dr->offset.x + dr->extent.width, d->w), y1 = MIN((i64)dr->offset.y + dr->extent.height, d->h); VkRect2D sc = { { (i32)x0, (i32)y0 }, { (u32)MAX(x1 - x0, 0), (u32)MAX(y1 - y0, 0) } };
        g->d->vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, p); g->d->vkCmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, g->meta_pl, 0, 1, &h, 0, NULL); g->d->vkCmdPushConstants(cb, g->meta_pl, VK_SHADER_STAGE_VERTEX_BIT | VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof pc, &pc);
        g->d->vkCmdSetViewportWithCount(cb, 1, &vp); g->d->vkCmdSetScissorWithCount(cb, 1, &sc); g->d->vkCmdDraw(cb, 3, 1, 0, 0);
    }
    end_pass(g); g->s = keep_s; g->dirty |= D_ALL; g->dset |= 0x1f; g->pipe_now = VK_NULL_HANDLE; g->lay_now = VK_NULL_HANDLE; memset(g->set_on, 0, 4);
}
static GView *sub_view(Dev *d, GTex *t, VkFormat f, u32 m, u32 l, u32 use) { GViewDesc v = { .tex = t, .type = t->t.type == 1 ? VK_IMAGE_VIEW_TYPE_1D : VK_IMAGE_VIEW_TYPE_2D_ARRAY, .fmt = f, .mip = m, .mips = 1, .layer = l, .layers = 1 }; return gview_new(d, &v, use); }
void gfx_resolve(GCtx *g, GTex *d, u32 dmip, u32 dlayer, GTex *s, u32 smip, u32 slayer, VkFormat fmt) {
    if (g->rec) { Op *o = rec(g, OP_RESOLVE, 0); o->p[0] = keep(g, d); o->p[1] = keep(g, s); o->u[0] = dmip; o->u[1] = dlayer; o->u[2] = smip; o->u[3] = slayer; o->u[4] = fmt; return; }
    if (!d || !s || !d->h || !s->h || g->dead || dmip >= d->t.mips || smip >= s->t.mips || dlayer >= d->t.layers || slayer >= s->t.layers) return;
    VkExtent3D e = { MIN(mip(d->t.w, dmip), mip(s->t.w, smip)), MIN(mip(d->t.h, dmip), mip(s->t.h, smip)), 1 };
    if (s->t.samples == 1) { gfx_copy_tex(g, d, dmip, dlayer, off3(0), s, smip, slayer, off3(0), e); return; }
    bool ds = s->aspect & DS_ASPECTS; if (!fmt || ds) fmt = s->t.fmt;
    if (!ds && fmt == s->t.fmt && fmt == d->t.fmt) {
        int side = pick_side(g, d, s, NULL, NULL); use_src(g, s, smip, slayer, side); use_dst(g, d, dmip, dlayer, side);
        VkImageResolve2 r = { VK_STRUCTURE_TYPE_IMAGE_RESOLVE_2, NULL, { VK_IMAGE_ASPECT_COLOR_BIT, smip, slayer, 1 }, off3(0), { VK_IMAGE_ASPECT_COLOR_BIT, dmip, dlayer, 1 }, off3(0), e };
        VkResolveImageInfo2 i = { VK_STRUCTURE_TYPE_RESOLVE_IMAGE_INFO_2, NULL, s->h, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, d->h, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &r }; g->d->vkCmdResolveImage2(cmd_at(g, side), &i); return;
    }
    if (ds && d->t.fmt != s->t.fmt) return;
    GView *a = sub_view(g->d, s, fmt, smip, slayer, ds ? G_DEPTH : G_RT), *b = sub_view(g->d, d, fmt, dmip, dlayer, ds ? G_DEPTH : G_RT); // khác định dạng, hoặc depth: resolve ở cuối một pass rỗng
    if (a && b) {
        cb_of(g, MAIN); if (g->pass.open) end_pass(g);
        att_use(g, a, ds); att_use(g, b, ds); bars_flush(g, MAIN); if (ds) { // resolve depth chạy ở tầng COLOR_ATTACHMENT_OUTPUT
            bar_mem(g, MAIN, S_DEPTH, A_DEPTH & A_WRITES, S_COLOR, A_COLOR); bars_flush(g, MAIN); }
        VkRenderingAttachmentInfo ai = att_info(a, ds); ai.resolveMode = ds ? VK_RESOLVE_MODE_SAMPLE_ZERO_BIT : fmt_kind(fmt) ? VK_RESOLVE_MODE_SAMPLE_ZERO_BIT : VK_RESOLVE_MODE_AVERAGE_BIT; ai.resolveImageView = b->att; ai.resolveImageLayout = ai.imageLayout;
        VkRenderingInfo i = { .sType = VK_STRUCTURE_TYPE_RENDERING_INFO, .renderArea = { { 0, 0 }, { e.width, e.height } }, .layerCount = 1, .colorAttachmentCount = !ds, .pColorAttachments = &ai, .pDepthAttachment = ds && (s->aspect & VK_IMAGE_ASPECT_DEPTH_BIT) ? &ai : NULL, .pStencilAttachment = ds && (s->aspect & VK_IMAGE_ASPECT_STENCIL_BIT) ? &ai : NULL };
        VkCommandBuffer cb = cb_of(g, MAIN); g->d->vkCmdBeginRendering(cb, &i); g->d->vkCmdEndRendering(cb); g->st.passes++; if (ds) bar_mem(g, MAIN, S_COLOR, A_COLOR & A_WRITES, S_DEPTH, A_DEPTH);
    }
    drop(a); drop(b);
}
static bool blit_ok(Dev *d, GTex *s, GTex *t, bool linear) { VkFormatFeatureFlags a = fmt_feat(d, s->t.fmt), b = fmt_feat(d, t->t.fmt); return (a & VK_FORMAT_FEATURE_BLIT_SRC_BIT) && (b & VK_FORMAT_FEATURE_BLIT_DST_BIT) && (!linear || (a & VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT)) && !(s->aspect & DS_ASPECTS) && fmt_kind(s->t.fmt) == fmt_kind(t->t.fmt); }
void gfx_blit(GCtx *g, GView *d, const VkRect2D *dr, GView *s, const VkRect2D *sr, bool linear) {
    if (!d || !s || !d->v.tex || !s->v.tex) return;
    VkRect2D a = dr ? *dr : (VkRect2D){ { 0, 0 }, { d->w, d->h } }, b = sr ? *sr : (VkRect2D){ { 0, 0 }, { s->w, s->h } };
    if (g->rec) { Op *o = rec(g, OP_BLIT, sizeof a * 2); o->p[0] = keep(g, d); o->p[1] = keep(g, s); o->u[0] = linear; memcpy(o + 1, (VkRect2D[]){ a, b }, sizeof a * 2); return; }
    view_prep(g, d); view_prep(g, s); GTex *x = d->v.tex, *y = s->v.tex; if (g->dead || !a.extent.width || !a.extent.height || !b.extent.width || !b.extent.height) return;
    bool same = a.extent.width == b.extent.width && a.extent.height == b.extent.height, twin = x->t.fmt == y->t.fmt || fmt_srgb_twin(x->t.fmt) == y->t.fmt;
    if (y->t.samples > 1) { // ảnh nhiều mẫu: gộp mẫu trước
        if (x->t.samples > 1) { gfx_copy_tex(g, x, d->v.mip, d->v.layer, (VkOffset3D){ a.offset.x, a.offset.y, 0 }, y, s->v.mip, s->v.layer, (VkOffset3D){ b.offset.x, b.offset.y, 0 }, (VkExtent3D){ b.extent.width, b.extent.height, 1 }); return; }
        GTexDesc q = { .w = s->w, .h = s->h, .type = 2, .fmt = y->t.fmt, .use = G_SRV | (y->aspect & DS_ASPECTS ? G_DEPTH : G_RT) }; GTex *t = gtex_new(g->d, &q, NULL); if (!t) return;
        gfx_resolve(g, t, 0, 0, y, s->v.mip, s->v.layer, 0); GViewDesc vd = { .tex = t, .type = VK_IMAGE_VIEW_TYPE_2D, .fmt = s->v.fmt }; GView *v = gview_new(g->d, &vd, G_SRV); drop(t); if (v) gfx_blit(g, d, &a, v, &b, linear);
        drop(v); return;
    }
    i32 sx = s->v.layer, dx = d->v.layer; (void)sx; (void)dx;
    if (same && twin && x->t.samples == y->t.samples && !(x == y && d->v.mip == s->v.mip && d->v.layer == s->v.layer)) { gfx_copy_tex(g, x, d->v.mip, x->t.type == 3 ? 0 : d->v.layer, (VkOffset3D){ a.offset.x, a.offset.y, x->t.type == 3 ? (i32)d->v.layer : 0 }, y, s->v.mip, y->t.type == 3 ? 0 : s->v.layer, (VkOffset3D){ b.offset.x, b.offset.y, y->t.type == 3 ? (i32)s->v.layer : 0 }, (VkExtent3D){ b.extent.width, b.extent.height, 1 }); return; }
    bool inside = a.offset.x >= 0 && a.offset.y >= 0 && a.offset.x + a.extent.width <= d->w && a.offset.y + a.extent.height <= d->h && b.offset.x >= 0 && b.offset.y >= 0 && b.offset.x + b.extent.width <= s->w && b.offset.y + b.extent.height <= s->h;
    if (x != y && inside && x->t.samples == 1 && blit_ok(g->d, y, x, linear) && x->t.type != 3 && y->t.type != 3 && d->v.fmt == x->t.fmt && (s->v.fmt == y->t.fmt || !s->v.fmt)) {
        int side = pick_side(g, x, y, NULL, NULL); use_src(g, y, s->v.mip, s->v.layer, side); use_dst(g, x, d->v.mip, d->v.layer, side);
        VkImageBlit2 r = { VK_STRUCTURE_TYPE_IMAGE_BLIT_2, NULL, { VK_IMAGE_ASPECT_COLOR_BIT, s->v.mip, s->v.layer, 1 }, { { b.offset.x, b.offset.y, 0 }, { b.offset.x + (i32)b.extent.width, b.offset.y + (i32)b.extent.height, 1 } }, { VK_IMAGE_ASPECT_COLOR_BIT, d->v.mip, d->v.layer, 1 }, { { a.offset.x, a.offset.y, 0 }, { a.offset.x + (i32)a.extent.width, a.offset.y + (i32)a.extent.height, 1 } } };
        VkBlitImageInfo2 i = { VK_STRUCTURE_TYPE_BLIT_IMAGE_INFO_2, NULL, y->h, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, x->h, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &r, linear ? VK_FILTER_LINEAR : VK_FILTER_NEAREST }; g->d->vkCmdBlitImage2(cmd_at(g, side), &i); return;
    }
    GView *dv = d->att ? hold(d) : sub_view(g->d, x, d->v.fmt, d->v.mip, d->v.layer, x->aspect & DS_ASPECTS ? G_DEPTH : G_RT), *sv = NULL; GTex *tmp = NULL;
    if (x == y) { // cùng một ảnh: qua bản tạm
        GTexDesc q = { .w = s->w, .h = s->h, .type = 2, .fmt = y->t.fmt, .use = G_SRV }; tmp = gtex_new(g->d, &q, NULL); if (tmp) { gfx_copy_tex(g, tmp, 0, 0, off3(0), y, s->v.mip, s->v.layer, off3(0), (VkExtent3D){ s->w, s->h, 1 }); sv = sub_view(g->d, tmp, s->v.fmt, 0, 0, G_SRV); }
    } else sv = sub_view(g->d, y, s->v.fmt, s->v.mip, s->v.layer, G_SRV);
    view_prep(g, dv); view_prep(g, sv); if (dv && sv && dv->att) { float uv[4] = { (float)b.offset.x / (float)s->w, (float)b.offset.y / (float)s->h, (float)(b.offset.x + (i64)b.extent.width) / (float)s->w, (float)(b.offset.y + (i64)b.extent.height) / (float)s->h }; blit_draw(g, dv, &a, sv, uv, linear && !(y->aspect & DS_ASPECTS)); }
    drop(dv); drop(sv); drop(tmp);
}
void gfx_mips(GCtx *g, GView *v) {
    if (g->rec) { Op *o = rec(g, OP_MIPS, 0); o->p[0] = keep(g, v); return; }
    if (!v || !v->v.tex || v->v.mips < 2 || v->v.tex->t.samples > 1 || g->dead) return;
    GTex *t = v->v.tex; u32 l0 = t->t.type == 3 ? 0 : v->v.layer, nl = t->t.type == 3 ? 1 : v->v.layers;
    if (blit_ok(g->d, t, t, true) && (v->v.fmt == t->t.fmt || t->t.type == 3)) {
        int side = pick_side(g, t, NULL, NULL, NULL);
        for (u32 m = v->v.mip + 1; m < v->v.mip + v->v.mips; m++) {
            tex_use(g, t, m - 1, 1, l0, nl, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, S_XFER, VK_ACCESS_2_TRANSFER_READ_BIT, false, side); tex_use(g, t, m, 1, l0, nl, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, S_XFER, VK_ACCESS_2_TRANSFER_WRITE_BIT, true, side);
            VkImageBlit2 r = { VK_STRUCTURE_TYPE_IMAGE_BLIT_2, NULL, { VK_IMAGE_ASPECT_COLOR_BIT, m - 1, l0, nl }, { { 0, 0, 0 }, { (i32)mip(t->t.w, m - 1), (i32)mip(t->t.h, m - 1), (i32)mip(t->t.depth, m - 1) } }, { VK_IMAGE_ASPECT_COLOR_BIT, m, l0, nl }, { { 0, 0, 0 }, { (i32)mip(t->t.w, m), (i32)mip(t->t.h, m), (i32)mip(t->t.depth, m) } } };
            VkBlitImageInfo2 i = { VK_STRUCTURE_TYPE_BLIT_IMAGE_INFO_2, NULL, t->h, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, t->h, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, 1, &r, VK_FILTER_LINEAR }; g->d->vkCmdBlitImage2(cmd_at(g, side), &i);
        }
        return;
    }
    if (t->t.type != 2 || !(t->t.use & (G_RT | G_DEPTH))) return;
    for (u32 l = l0; l < l0 + nl; l++) for (u32 m = v->v.mip + 1; m < v->v.mip + v->v.mips; m++) { // dạng xem khác dạng ảnh (ví dụ sRGB): vẽ từng mức
        GView *a = sub_view(g->d, t, v->v.fmt, m, l, G_RT), *b = sub_view(g->d, t, v->v.fmt, m - 1, l, G_SRV); float uv[4] = { 0, 0, 1, 1 }; if (a && b) blit_draw(g, a, &(VkRect2D){ { 0, 0 }, { a->w, a->h } }, b, uv, true);
        drop(a); drop(b);
    }
}
void gfx_discard(GCtx *g, GTex *t, GView *v) { // chương trình nói không cần nội dung cũ: lần dùng sau khỏi nạp
    if (g->rec) { Op *o = rec(g, OP_DISCARD, 0); o->p[0] = keep(g, t); o->p[1] = keep(g, v); return; }
    if (v) t = v->v.tex;
    if (!t || !t->h || t->init || t->blank || t->clears || t->t.type == 3 || !opt_on(OPT_GPU_LOAD) || g->dead) return;
    if (g->pass.open) for (int k = 0; k < 9; k++) { GView *a = k < 8 ? g->pass.rt[k] : g->pass.ds; if (a && a->v.tex == t) return; } // còn đang vẽ lên: pass này vẫn phải lưu
    if (v && t->whole && (v->v.mip || v->v.layer || v->v.mips < t->t.mips || v->v.layers < t->t.layers)) { for (int k = 1; k < t->subs; k++) t->st[k] = t->st[0]; t->whole = false; }
    if (t->whole) t->st[0].lay = VK_IMAGE_LAYOUT_UNDEFINED;
    else for (u32 l = v ? v->v.layer : 0; l < (v ? v->v.layer + v->v.layers : t->t.layers); l++) for (u32 m = v ? v->v.mip : 0; m < (v ? v->v.mip + v->v.mips : t->t.mips); m++) t->st[l * t->t.mips + m].lay = VK_IMAGE_LAYOUT_UNDEFINED;
    opt_count(OPT_GPU_LOAD, (u64)t->t.w * t->t.h * t->t.samples * t->bytes / (t->bw * t->bh)); g->dres = 0x3f;
}
static u32 pack_clear(VkFormat f, const VkClearColorValue *c, bool fl, u8 out[16]) { // một phần tử typed buffer
    u32 n, bw, bh; fmt_size(f, &n, &bw, &bh); memset(out, 0, 16); int kind = fmt_kind(f), comps = 1, bits = 32;
    switch (f) { case VK_FORMAT_R32G32B32A32_SFLOAT: case VK_FORMAT_R32G32B32A32_UINT: case VK_FORMAT_R32G32B32A32_SINT: comps = 4; break; case VK_FORMAT_R32G32B32_SFLOAT: case VK_FORMAT_R32G32B32_UINT: case VK_FORMAT_R32G32B32_SINT: comps = 3; break; case VK_FORMAT_R32G32_SFLOAT: case VK_FORMAT_R32G32_UINT: case VK_FORMAT_R32G32_SINT: comps = 2; break;
    default: if (f < VK_FORMAT_R32_UINT) { bits = f >= VK_FORMAT_R16_UNORM ? 16 : f <= VK_FORMAT_A8B8G8R8_SRGB_PACK32 ? 8 : 32; comps = (int)n * 8 / bits; } }
    for (int k = 0; k < comps && k < 4; k++) {
        u32 v = c->uint32[k]; float x = c->float32[k];
        if (kind == 0 && bits < 32) { float y = MAX(-1.0f, MIN(x, 1.0f)); bool half = f == VK_FORMAT_R16_SFLOAT || f == VK_FORMAT_R16G16_SFLOAT || f == VK_FORMAT_R16G16B16A16_SFLOAT;
            if (half) { u32 i; memcpy(&i, &x, 4); i32 e = (i32)(i >> 23 & 255) - 112; v = (i >> 16 & 0x8000) | (e <= 0 ? 0 : e >= 31 ? 0x7c00 : (u32)e << 10 | (i >> 13 & 0x3ff)); } else v = (u32)(MAX(y, 0.0f) * (float)((1u << bits) - 1) + 0.5f); }
        else if (kind && fl) v = (u32)(i64)x;
        memcpy(out + k * bits / 8, &v, (size_t)bits / 8);
    }
    return n;
}
// Mỗi kênh 32 bit giữ nguyên mẫu, kể cả dấu của số 0.
static bool clear_word(VkFormat f, const VkClearColorValue *c, bool fl) {
    if (!f) return true;
    if (f < VK_FORMAT_R32_UINT || f > VK_FORMAT_R32G32B32A32_SFLOAT || (fl && fmt_kind(f))) return false;
    u32 n, bw, bh; fmt_size(f, &n, &bw, &bh);
    for (u32 k = 1; k < n / 4; k++) if (c->uint32[k] != c->uint32[0]) return false;
    return true;
}
static float bits_float(u32 v, int mant) { // số thực 5 bit mũ: 10 bit trị (half), 6 hay 5 bit trị (R11G11B10)
    u32 e = v >> mant & 31, m = v & ((1u << mant) - 1); float f = e == 31 ? (m ? NAN : INFINITY) : e ? ldexpf((float)(m | 1u << mant), (int)e - 15 - mant) : ldexpf((float)m, -14 - mant);
    return mant == 10 && v >> 15 & 1 ? -f : f;
}
// ClearUnorderedAccessViewUint không đổi số: các bit thấp của từng thành phần vào thẳng ảnh.
static void clear_bits(VkFormat f, const u32 in[4], VkClearColorValue *o) {
    const int kind = fmt_kind(f); const bool b16 = f >= VK_FORMAT_R16_UNORM && f <= VK_FORMAT_R16G16B16A16_SFLOAT, b8 = f >= VK_FORMAT_R8_UNORM && f <= VK_FORMAT_A8B8G8R8_SRGB_PACK32, ten = f >= VK_FORMAT_A2R10G10B10_UNORM_PACK32 && f <= VK_FORMAT_A2B10G10R10_SINT_PACK32;
    const bool sn = f == VK_FORMAT_R8_SNORM || f == VK_FORMAT_R8G8_SNORM || f == VK_FORMAT_R8G8B8A8_SNORM || f == VK_FORMAT_R16_SNORM || f == VK_FORMAT_R16G16_SNORM || f == VK_FORMAT_R16G16B16A16_SNORM;
    for (int k = 0; k < 4; k++) {
        const int n = b16 ? 16 : b8 ? 8 : ten ? k == 3 ? 2 : 10 : f == VK_FORMAT_B10G11R11_UFLOAT_PACK32 ? k == 2 ? 10 : 11 : 32; const u32 v = n < 32 ? in[k] & ((1u << n) - 1) : in[k];
        if (kind || n == 32) o->uint32[k] = kind == 1 && n < 32 && v >> (n - 1) ? v | ~0u << n : v;
        else if (f == VK_FORMAT_B10G11R11_UFLOAT_PACK32) o->float32[k] = bits_float(v, n - 5);
        else if (f == VK_FORMAT_R16_SFLOAT || f == VK_FORMAT_R16G16_SFLOAT || f == VK_FORMAT_R16G16B16A16_SFLOAT) o->float32[k] = bits_float(v, 10);
        else if (sn) { const i32 s = (i32)(v << (32 - n)) >> (32 - n); o->float32[k] = MAX((float)s / (float)((1 << (n - 1)) - 1), -1.f); }
        else o->float32[k] = (float)v / (float)((1u << n) - 1);
    }
}
void gfx_clear_uav(GCtx *g, GView *v, const VkClearColorValue *c, bool is_float) {
    if (!v) return;
    if (g->rec) { Op *o = rec(g, OP_CLEARU, sizeof *c); o->p[0] = keep(g, v); o->u[0] = is_float; memcpy(o + 1, c, sizeof *c); return; }
    if (g->dead) return;
    if (v->v.buf) {
        GBuf *b = v->v.buf;
        if (opt_on(OPT_GPU_CLEAR) && v->v.size && !((b->off | v->v.off | v->v.size) & 3) && clear_word(v->v.fmt, c, is_float)) {
            int side = pick_side(g, NULL, NULL, b, NULL);
            buf_use(g, b, VK_PIPELINE_STAGE_2_CLEAR_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, true, side);
            g->d->vkCmdFillBuffer(cmd_at(g, side), b->h, b->off + v->v.off, v->v.size, c->uint32[0]);
            opt_count(OPT_GPU_CLEAR, 0); return;
        }
        u8 e[16]; u32 n = 4; if (v->v.fmt) n = pack_clear(v->v.fmt, c, is_float, e); else memcpy(e, c, 4);
        int side = pick_side(g, NULL, NULL, b, NULL); u32 w; if (n < 4) { for (u32 k = n; k < 4; k++) e[k] = e[k - n]; n = 4; } memcpy(&w, e, 4); bool flat = true; for (u32 k = 4; k < n; k++) flat &= e[k] == e[k - 4];
        if (flat) { buf_use(g, b, VK_PIPELINE_STAGE_2_CLEAR_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, true, side); u64 at = ALIGN(b->off + v->v.off, 4), z = v->v.size / 4 * 4; if (z) g->d->vkCmdFillBuffer(cmd_at(g, side), b->h, at, z, w); return; }
        u8 *p = malloc(v->v.size); if (!p) return;
        for (u64 k = 0; k + n <= v->v.size; k += n) memcpy(p + k, e, n);
        gfx_update_buf(g, b, v->v.off, v->v.size / n * n, p); free(p); return;
    }
    GTex *t = v->v.tex; int side = pick_side(g, t, NULL, NULL, NULL); VkClearColorValue x = *c; int kind = fmt_kind(t->t.fmt); u32 l0 = t->t.type == 3 ? 0 : v->v.layer, nl = t->t.type == 3 ? 1 : v->v.layers;
    // UINT trên nền UNORM: hai đầu 0 và 255 biểu diễn chính xác, khỏi qua buffer tạm.
    if (opt_on(OPT_GPU_CLEAR) && t->t.type != 3 && !is_float && v->v.fmt == VK_FORMAT_R8G8B8A8_UINT && t->t.fmt == VK_FORMAT_R8G8B8A8_UNORM) {
        bool exact = true;
        for (int k = 0; k < 4; k++) { u8 b = (u8)c->uint32[k]; exact &= !b || b == 255; x.float32[k] = b ? 1.f : 0.f; }
        if (exact) {
            tex_use(g, t, v->v.mip, 1, l0, nl, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_PIPELINE_STAGE_2_CLEAR_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, true, side);
            VkImageSubresourceRange range = { VK_IMAGE_ASPECT_COLOR_BIT, v->v.mip, 1, l0, nl };
            g->d->vkCmdClearColorImage(cmd_at(g, side), t->h, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &x, 1, &range);
            opt_count(OPT_GPU_CLEAR, 0); return;
        }
    }
    if (v->v.fmt != t->t.fmt && t->bytes == 4 && t->t.type != 3) { // nhìn ảnh bằng định dạng khác: chép mẫu byte thô vào
        u8 e[16]; pack_clear(v->v.fmt, c, is_float, e); u32 w; memcpy(&w, e, 4); VkExtent3D s = { v->w, v->h, 1 }; GBuf *b = gbuf_new(g->d, (u64)v->w * v->h * 4, 0, G_DEFAULT, NULL); if (!b) return;
        buf_use(g, b, VK_PIPELINE_STAGE_2_CLEAR_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, true, side); g->d->vkCmdFillBuffer(cmd_at(g, side), b->h, 0, VK_WHOLE_SIZE, w); buf_use(g, b, VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_READ_BIT, false, side);
        for (u32 l = 0; l < nl; l++) { use_dst(g, t, v->v.mip, l0 + l, side); buf_image(g, side, true, t, v->v.mip, l0 + l, off3(0), s, VK_IMAGE_ASPECT_COLOR_BIT, b->h, 0, 0, 0); }
        drop(b); return;
    }
    if (!is_float) clear_bits(t->t.fmt, c->uint32, &x);
    else if (kind) for (int k = 0; k < 4; k++) x.int32[k] = (i32)c->float32[k];
    tex_use(g, t, v->v.mip, 1, l0, nl, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, VK_PIPELINE_STAGE_2_CLEAR_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT, true, side);
    VkImageSubresourceRange r = { VK_IMAGE_ASPECT_COLOR_BIT, v->v.mip, 1, l0, nl }; g->d->vkCmdClearColorImage(cmd_at(g, side), t->h, VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL, &x, 1, &r);
}
void gfx_copy_counter(GCtx *g, GBuf *d, u64 off, GView *uav) {
    if (g->rec) { Op *o = rec(g, OP_COPYC, 0); o->p[0] = keep(g, d); o->p[1] = keep(g, uav); o->q[0] = off; return; }
    if (uav && uav->v.counter) gfx_copy_buf(g, d, off, uav->v.counter, uav->v.counter_off, 4);
}
void gfx_set_counter(GCtx *g, GView *uav, u32 v) {
    if (g->rec) { Op *o = rec(g, OP_SETC, 0); o->p[0] = keep(g, uav); o->u[0] = v; return; }
    if (uav && uav->v.counter) gfx_update_buf(g, uav->v.counter, uav->v.counter_off, 4, &v);
}

// ---- query, phần công khai ----
static void act_remove(GCtx *g, GQuery *q, int k) { for (int j = 0; j < g->nact[k]; j++) if (g->act[k][j] == q) { g->act[k][j] = g->act[k][--g->nact[k]]; q->active = false; drop(q); return; } }
void gfx_query_begin(GCtx *g, GQuery *q) {
    if (g->rec) { rec(g, OP_QB, 0)->p[0] = keep(g, q); return; }
    if (!q) return;
    int k = q_seg(q); if (k < 0) return;
    if (q->active) { seg_end(g, k); act_remove(g, q, k); }
    if ((k == SEG_SO || k > 3) && g->pass.so) so_stop(g); // đang ghi stream output: lần vẽ sau mở lại, lúc đó truy vấn mới được bật
    seg_end(g, k); for (int j = 0; j < q->n; j++) seg_drop(q->seg[j]);
    q->written = q->needed = 0;
    q->n = 0; q->ended = false; q->batch = g->l->cur;
    if (g->nact[k] == g->cact[k]) { int cap = g->cact[k] ? g->cact[k] * 2 : 8; GQuery **t = realloc(g->act[k], (size_t)cap * sizeof *t); if (!t) return; g->act[k] = t; g->cact[k] = cap; }
    g->act[k][g->nact[k]++] = hold(q); q->active = true;
}
void gfx_query_end(GCtx *g, GQuery *q) {
    if (g->rec) { rec(g, OP_QE, 0)->p[0] = keep(g, q); return; }
    if (!q) return;
    int k = q_seg(q); q->o.line = g->l;
    if (k >= 0) { if (q->active) { if ((k == SEG_SO || k > 3) && g->pass.so) so_stop(g); seg_end(g, k); act_remove(g, q, k); } }
    else {
        bool keep_pass = opt_on(OPT_GPU_MERGE); if (!keep_pass) { if (g->pass.open) end_pass(g); cb_of(g, MAIN); } else if (g->pass.open) opt_count(OPT_GPU_MERGE, 1); // mốc thời gian và sự kiện không cần đóng pass
        for (int j = 0; j < q->n; j++) seg_drop(q->seg[j]);
        q->n = 0; if (q->kind == Q_TIMESTAMP && g->d->props.limits.timestampComputeAndGraphics) { if (!keep_pass) { clear_all(g); bars_flush(g, MAIN); } Seg *s = seg_new(g, SEG_TIME); if (s) { seg_add(q, s); g->d->vkCmdWriteTimestamp2(cb_of(g, MAIN), VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, s->p->h, (u32)s->i); seg_drop(s); } }
    }
    q->batch = g->open || g->nclr ? g->l->cur : g->l->cur - 1; q->ended = true;
}
bool gfx_query_get(GCtx *g, GQuery *q, bool flush, u64 out[16]) {
    memset(out, 0, 16 * sizeof *out); if (g->rec || !q || !q->ended) return false;
    if (g->dead) return true;
    if (q->batch >= g->l->cur) { if (flush) gfx_flush(g); if (q->batch >= g->l->cur) return q->kind == Q_EVENT && !g->open && !g->nclr; }
    if (q->batch > g->l->done) { line_poll(g->l); if (q->batch > g->l->done) return false; }
    if (q->kind == Q_SO) { out[0] = q->written; out[1] = q->needed; }
    if (q->kind == Q_EVENT) { out[0] = 1; return true; }
    Dev *d = g->d; static const u8 words[] = { 1, 11, 2, 1 };
    for (int j = 0; j < q->n; j++) {
        Seg *s = q->seg[j]; int k = s->p->kind; u32 n = words[k]; u64 r[11] = { 0 };
        if (!s->read) {
            u32 have = k == SEG_STAT ? 0x7ff & ~(d->f.geometryShader ? 0u : 0x18u) & ~(d->f.tessellationShader ? 0u : 0x300u) : (1u << n) - 1; if (s->batch > g->l->done) return false;
            if (d->vkGetQueryPoolResults(d->h, s->p->h, (u32)s->i, 1, sizeof r, r, sizeof r, VK_QUERY_RESULT_64_BIT) != VK_SUCCESS) return false;
            for (u32 b = 0, at = 0; b < n; b++) s->r[b] = have >> b & 1 ? r[at++] : 0;
            s->read = true;
        }
        for (u32 b = 0; b < n; b++) out[b] += s->r[b];
    }
    if (q->kind == Q_OCCLUSION_BOOL) out[0] = out[0] != 0;
    if (q->kind == Q_TIMESTAMP) out[0] = (u64)((double)out[0] * (double)d->props.limits.timestampPeriod); // ra nano giây: tần số trả cho chương trình là 1 tỉ
    return true;
}

// ---- ngữ cảnh ----
static void state_default(State *s) {
    memset(s, 0, sizeof *s); s->topo = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST; s->ib_type = VK_INDEX_TYPE_UINT16; s->blend.sample_mask = ~0u; for (int k = 0; k < 8; k++) { s->blend.rt[k].mask = 15; s->blend.rt[k].src = s->blend.rt[k].srca = VK_BLEND_FACTOR_ONE; }
    for (int k = 0; k < 4; k++) s->bc[k] = 1;
    s->depth = (GDepth){ .test = true, .write = true, .cmp = VK_COMPARE_OP_LESS, .rmask = 255, .wmask = 255, .front.cmp = VK_COMPARE_OP_ALWAYS, .back.cmp = VK_COMPARE_OP_ALWAYS }; s->rs = (GRaster){ .cull = VK_CULL_MODE_BACK_BIT, .depth_clip = 1 };
}
static void state_drop(State *s) {
    for (int k = 0; k < NSTAGE; k++) { drop(s->sh[k]); for (int j = 0; j < NCB; j++) drop(s->cb[k][j].b); for (int j = 0; j < NSRV; j++) drop(s->srv[k][j]); for (int j = 0; j < NSAMP; j++) drop(s->samp[k][j]); }
    for (int k = 0; k < NUAV; k++) { drop(s->uav[0][k]); drop(s->uav[1][k]); }
    for (int k = 0; k < NVB; k++) drop(s->vb[k].b);
    for (int k = 0; k < 8; k++) drop(s->rt[k]);
    for (int k = 0; k < 4; k++) drop(s->so[k]);
    drop(s->ds); drop(s->ib); memset(s, 0, sizeof *s);
}
static void all_dirty(GCtx *g) { g->dirty |= D_ALL; g->dset = 0x3f; g->dres = 0x3f; g->vres = true; g->vi_dirty = true; }

static void scene_restore11(GCtx *g, GTex *src, GTex *dst) {
    use_src(g,src,0,0,MAIN);
    use_dst(g,dst,0,0,MAIN);
    VkImageSubresourceLayers sub = {src->aspect,0,0,1};
    VkImageBlit2 region = {.sType=VK_STRUCTURE_TYPE_IMAGE_BLIT_2,
        .srcSubresource=sub,.dstSubresource=sub,
        .srcOffsets={{0,0,0},{src->t.w,src->t.h,1}},
        .dstOffsets={{0,0,0},{dst->t.w,dst->t.h,1}}};
    VkBlitImageInfo2 b = {.sType=VK_STRUCTURE_TYPE_BLIT_IMAGE_INFO_2,
        .srcImage=src->h,.srcImageLayout=VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
        .dstImage=dst->h,.dstImageLayout=VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL,
        .regionCount=1,.pRegions=&region,.filter=VK_FILTER_NEAREST};
    g->d->vkCmdBlitImage2(cmd_at(g,MAIN),&b);
}

// Chỉ phát dãy tam giác đã biết, sau khi đủ cả hai clear và mọi ảnh phụ.
bool gfx_scene11(GCtx *g, unsigned draws, GView *out, GView *source,
                 GShader *vs, GShader *ps, u32 w, u32 h, int mode) {
    GView *rt = g->s.rt[0], *ds = g->s.ds;
    if (!rt || !ds || !out || !source || !ps || g->dead || g->rec ||
        g->s.nrt != 1 || g->s.nvp != 1 || g->s.nsc != 1 || g->s.srv[SH_PS][0] ||
        source->v.tex != rt->v.tex || rt->v.fmt != VK_FORMAT_R8G8B8A8_UNORM ||
        source->v.fmt != rt->v.fmt || out->v.fmt != rt->v.fmt ||
        ds->v.fmt != VK_FORMAT_D32_SFLOAT || ds->v.read_depth) return false;
    for (int i = 0; i < 7; i++) if (g->nact[i]) return false;
    VkClearValue cc = {0}, cz = {0};
    bool color = false, depth = false;
    for (int i = 0; i < g->nclr; i++) {
        Clear *a = &g->clr[i];
        if (a->v == rt) { cc = a->c; color = true; }
        if (a->v == ds) { cz = a->c; depth = true; }
    }
    if (!color || !depth) return false;
    GTex *full[] = {rt->v.tex,ds->v.tex,out->v.tex};
    GTex *small[3] = {0};
    GView *view[3] = {0}, *srv = NULL;
    Swap *filter = NULL;
    bool ok = false;
    for (int i = 0; i < 3; i++) {
        GTexDesc d = full[i]->t;
        if (!full[i]->h || d.fmt != (i == 1 ? ds->v.fmt : rt->v.fmt) ||
            d.w != out->w || d.h != out->h || d.layers != 1 || d.samples != 1 || d.mips != 1) goto done;
        VkFormatFeatureFlags need = VK_FORMAT_FEATURE_BLIT_SRC_BIT | VK_FORMAT_FEATURE_BLIT_DST_BIT;
        if ((fmt_feat(g->d,d.fmt) & need) != need) goto done;
        d.w = w; d.h = h; d.use = i == 1 ? G_DEPTH : G_RT | G_SRV;
        small[i] = gtex_new(g->d,&d,NULL);
        if (!small[i]) goto done;
        view[i] = sub_view(g->d,small[i],d.fmt,0,0,i == 1 ? G_DEPTH : G_RT);
        if (!view[i]) goto done;
    }
    GViewDesc read = source->v;
    read.tex = small[0];
    srv = gview_new(g->d,&read,G_SRV);
    if (!srv) goto done;
    filter = scene_filter_new(g->d,small[2]->h,full[2]->h,out->v.fmt,out->w,out->h,mode);
    if (!filter) goto done;
    hold(rt); hold(ds);
    GShader *world_vs = hold(g->s.sh[SH_VS]), *world_ps = hold(g->s.sh[SH_PS]);
    VkViewport vp = g->s.vp[0];
    VkRect2D sc = g->s.sc[0];
    gfx_clear_color(g,view[0],&cc.color,NULL,0);
    gfx_clear_depth(g,view[1],VK_IMAGE_ASPECT_DEPTH_BIT,cz.depthStencil.depth,0,NULL,0);
    gfx_targets(g,view,1,view[1]);
    gfx_viewports(g,&(VkViewport){0,0,w,h,0,1},1);
    gfx_scissors(g,&(VkRect2D){{0,0},{w,h}},1);
    for (unsigned i = 0; i < draws; i++) {
        if (!draw_ready(g,false,NULL)) goto restore;
        g->d->vkCmdDraw(cb_of(g,MAIN),3,1,0,0);
    }
    gfx_targets(g,view+2,1,NULL);
    gfx_shader(g,SH_VS,vs); gfx_shader(g,SH_PS,ps);
    gfx_srv(g,SH_PS,0,srv);
    if (!draw_ready(g,false,NULL)) goto restore;
    g->d->vkCmdDraw(cb_of(g,MAIN),3,1,0,0);
    end_pass(g);
    scene_restore11(g,small[0],full[0]);
    scene_restore11(g,small[1],full[1]);
    tex_use(g,small[2],0,1,0,1,VK_IMAGE_LAYOUT_GENERAL,VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
            VK_ACCESS_2_SHADER_READ_BIT,false,MAIN);
    tex_use(g,full[2],0,1,0,1,VK_IMAGE_LAYOUT_GENERAL,VK_PIPELINE_STAGE_2_COLOR_ATTACHMENT_OUTPUT_BIT,
            VK_ACCESS_2_COLOR_ATTACHMENT_WRITE_BIT,true,MAIN);
    scene_filter_draw(filter,cmd_at(g,MAIN),small[2]->h,mode);
    all_dirty(g);
    g->pipe_now = VK_NULL_HANDLE; g->lay_now = VK_NULL_HANDLE;
    memset(g->set_on,0,sizeof g->set_on);
    // Bộ lọc giữ view riêng ngoài danh sách tài nguyên của lô.
    gfx_finish(g);
    ok = true;
restore:
    end_pass(g);
    gfx_srv(g,SH_PS,0,NULL);
    gfx_targets(g,&rt,1,ds);
    gfx_shader(g,SH_VS,world_vs); gfx_shader(g,SH_PS,world_ps);
    gfx_viewports(g,&vp,1); gfx_scissors(g,&sc,1);
    drop(world_vs); drop(world_ps); drop(rt); drop(ds);
done:
    if (filter) scene_filter_free(filter);
    drop(srv);
    for (int i = 0; i < 3; i++) { drop(view[i]); drop(small[i]); }
    return ok;
}
extern void gfx_soat(Dev *d) __attribute__((weak)); // tests/gfx_soat.c: chỉ có mặt trong bản thử
GCtx *gfx_new(Dev *d) {
    if (opt_on(OPT_MEM_DYNAMIC)) {
        atomic_store(&ram_zones[Z_UPLOAD].shrink, up_shrink);
        atomic_store(&ram_zones[Z_DESC].shrink, dp_shrink);
    }
    static _Atomic bool told; if (!atomic_exchange(&told, true)) { ram_trimmer("pipeline, descriptor pool và khối upload của máy vẽ", 30, gfx_trimmer, NULL); opt_unit(OPT_MEM_SINGLE, "byte trả lại"); }
   
    if (d && gfx_soat) gfx_soat(d);
    GCtx *g = d ? calloc(1, sizeof *g) : NULL; if (!g) return NULL;
    g->d = d; pthread_mutex_lock(&life_mu); for (g->l = lines; g->l && (g->l->busy || g->l->d != d); g->l = g->l->next) {}
    if (!g->l && (g->l = calloc(1, sizeof *g->l))) { g->l->d = d; g->l->cur = 1; VkSemaphoreTypeCreateInfo t = { VK_STRUCTURE_TYPE_SEMAPHORE_TYPE_CREATE_INFO, NULL, VK_SEMAPHORE_TYPE_TIMELINE, 0 }; VkSemaphoreCreateInfo i = { VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO, &t, 0 }; d->vkCreateSemaphore(d->h, &i, NULL, &g->l->sem); g->l->next = lines; lines = g->l; }
    if (g->l) g->l->busy = true;
    g->dead_seen = (u32)dead_n; pthread_mutex_unlock(&life_mu); if (!g->l || !g->l->sem) { free(g); return NULL; }
    state_default(&g->s); all_dirty(g); g->bar_next = 3; for (u64 k = 0; k < 3; k++) g->bar[k].id = k + 1;
    g->none_op = dev_ext(d, "VK_EXT_load_store_op_none") || dev_ext(d, "VK_KHR_load_store_op_none"); opt_unit(OPT_GPU_LOAD, "byte nạp/lưu ô"); opt_unit(OPT_GPU_MERGE, "lần cắt pass"); opt_unit(OPT_GPU_DEDUP, "lần đặt lại");
    if (d->props.limits.timestampComputeAndGraphics) { VkQueryPoolCreateInfo q = { .sType = VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO, .queryType = VK_QUERY_TYPE_TIMESTAMP, .queryCount = NBATCH * 2 }; if (d->vkCreateQueryPool(d->h, &q, NULL, &g->ts) != VK_SUCCESS) g->ts = VK_NULL_HANDLE; }
    g->zero = gbuf_new(d, 65536 * 2, G_VERTEX | G_INDEX | G_CONST | G_SRV | G_UAV, G_DYNAMIC, NULL);
    VkSamplerCreateInfo i = { .sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO, .magFilter = VK_FILTER_LINEAR, .minFilter = VK_FILTER_LINEAR, .mipmapMode = VK_SAMPLER_MIPMAP_MODE_LINEAR, .addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE, .addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE, .addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE, .maxLod = VK_LOD_CLAMP_NONE };
    g->nil_samp = gsamp_new(d, &i, NULL); if (!g->zero || !g->nil_samp) { gfx_free(g); return NULL; }
    return g;
}
void glist_free(GList *l) { if (!l) return; for (int k = 0; k < l->nh; k++) drop(l->held[k]); for (int k = 0; k < l->nm; k++) free(l->mem[k]); free(l->held); free(l->mem); free(l->p); free(l); }
void gfx_free(GCtx *g) {
    if (!g) return;
    if (g->rec) { glist_free(g->rec); free(g->dmap); free(g); return; }
    Dev *d = g->d; gfx_finish(g); for (int k = 0; k < 7; k++) { while (g->nact[k]) act_remove(g, g->act[k][0], k); free(g->act[k]); }
    for (int k = 0; k < COUNT(g->guess); k++) guess_drop(&g->guess[k]);
    drop(g->vs_fetch_meta);
    drop(g->vs_positions); for (int k=0; k<COUNT(g->vs_replay); ++k) drop(g->vs_replay[k]);
    for (int k=0;k<COUNT(g->vs_links);k++) drop(g->vs_links[k].shader);
    drop(g->vs_args); drop(g->vs_convert); drop(g->gs_sum); drop(g->patch_sum);
    state_drop(&g->s); drop(g->flat); drop(g->zero); drop(g->nil_samp); for (int a = 0; a < 16; a++) for (int b = 0; b < 3; b++) for (int c = 0; c < 2; c++) drop(g->nil[a][b][c]);
    gfx_finish(g);
    for (int k = 0; k < NBATCH; k++) { Batch *b = &g->b[k]; if (opt_on(OPT_MEM_DYNAMIC)) batch_retire(d, b, false); if (b->pool) d->vkDestroyCommandPool(d->h, b->pool, NULL); for (int j = 0; j < b->ndp; j++) d->vkDestroyDescriptorPool(d->h, b->dp[j], NULL); for (int j = 0; j < b->nup; j++) { d->vkDestroyBuffer(d->h, b->up[j].h, NULL); gpu_free(d, &b->up[j].m); } free(b->dp); free(b->up); free(b->skey); free(b->sval); free(b->all); free(b->seq); }
    if (g->ts) d->vkDestroyQueryPool(d->h, g->ts, NULL);
    for (int k = 0; k < g->nspare; k++) { d->vkDestroyBuffer(d->h, g->spare[k].h, NULL); gpu_free(d, &g->spare[k].m); }
    for (int k = 0; k < COUNT(g->pt); k++) for (Pipe *p = g->pt[k], *n; p; p = n) { n = p->next; if (p->h) d->vkDestroyPipeline(d->h, p->h, NULL); pending_drop(d, p->pending); free(p); }
    for (int k = 0; k < g->ncp; k++) if (g->cp[k].h) d->vkDestroyPipeline(d->h, g->cp[k].h, NULL);
    for (int k = 0; k < g->npl; k++) d->vkDestroyPipelineLayout(d->h, g->pl[k].h, NULL);
    for (int k = 0; k < g->nmeta; k++) d->vkDestroyPipeline(d->h, g->meta[k].h, NULL);
    if (g->meta_pl) { d->vkDestroyPipelineLayout(d->h, g->meta_pl, NULL); d->vkDestroyShaderModule(d->h, g->meta_vs, NULL); for (int k = 0; k < 2; k++) { d->vkDestroyShaderModule(d->h, g->meta_fs[k], NULL); d->vkDestroySampler(d->h, g->meta_samp[k], NULL); } }
    for (Pool *p = g->pools, *n; p; p = n) { n = p->next; if (!p->live) { d->vkDestroyQueryPool(d->h, p->h, NULL); free(p); } } // query chương trình còn giữ thì pool ở lại
    free(g->spare); free(g->cp); free(g->pl); free(g->vi); for (int k = 0; k < 3; k++) free(g->bar[k].img); pthread_mutex_lock(&life_mu); g->l->busy = false; pthread_mutex_unlock(&life_mu); free(g);
}
GCtx *gfx_deferred(Dev *d) { GCtx *g = calloc(1, sizeof *g); if (!g) return NULL; g->d = d; g->rec = calloc(1, sizeof *g->rec); if (!g->rec) { free(g); return NULL; } return g; }
GList *gfx_record_end(GCtx *g) { if (!g->rec) return NULL; GList *l = g->rec, *n = calloc(1, sizeof *n); if (!n) return NULL; g->rec = n; g->ndmap = 0; return l; }
// Đọc trước nhóm lệnh vẽ và đổi trạng thái. Dừng trước xoá, chép, query hay danh sách con.
static size_t plan_draws(GCtx *g, GList *l, size_t at) {
    const VkViewport *vp = g->s.vp; const VkRect2D *sc = g->s.sc;
    int nv = g->s.nvp, ns = g->s.nsc; GRaster rs = g->s.rs;
    VkPrimitiveTopology topo = g->s.topo; bool gs = g->s.sh[SH_GS] != NULL;
    while (at < l->n) {
        const Op *o = (const Op *)(l->p + at); const void *data = o + 1;
        if (o->op > OP_DRAWI || o->op == OP_TARGETS || o->op == OP_SO) break;
        if (o->op == OP_VP) { vp = data; nv = o->n; }
        if (o->op == OP_SC) { sc = data; ns = o->n; }
        if (o->op == OP_RASTER) rs = *(const GRaster *)data;
        if (o->op == OP_TOPO) topo = (VkPrimitiveTopology)o->u[0];
        if (o->op == OP_SHADER && o->stage == SH_GS) gs = o->p[0] != NULL;
        if (o->op == OP_DRAW || o->op == OP_DRAWI) {
            bool tri = !gs && !rs.wire && (topo == VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST || topo == VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP);
            area_add(&g->planned, vp, nv, sc, ns, rs.scissor, tri);
        }
        at += o->size;
    }
    return at;
}
void gfx_play(GCtx *g, GList *l) { // danh sách bắt đầu từ trạng thái mặc định; xong thì trả lại trạng thái cũ của ngữ cảnh
    if (!l) return;
    if (g->rec) { GList *r = g->rec; Op *o = rec(g, OP_PLAY, 0); o->p[0] = l; for (int k = 0; k < l->nh; k++) keep(g, l->held[k]); (void)r; return; }
    State *old = malloc(sizeof *old); if (!old) return;
    if (g->pass.so) end_pass(g);
    *old = g->s; state_default(&g->s); all_dirty(g);
    bool plan = opt_on(OPT_GPU_AREA) && g->d->area_grid;
    size_t until = 0;
    for (size_t at = 0; at + sizeof(Op) <= l->n;) {
        if (plan && at >= until) {
            if (g->narrow) end_pass(g);
            g->planned = (DrawArea){ 0 };
            const Op *next = (const Op *)(l->p + at);
            if ((next->op == OP_DRAW || next->op == OP_DRAWI) && !g->s.nso) until = plan_draws(g, l, at);
        }
        const Op *o = (const Op *)(l->p + at); const void *x = o + 1; const u32 *u = o->u; void *a = o->p[0], *b = o->p[1]; at += o->size;
        switch (o->op) {
        case OP_SHADER: gfx_shader(g, o->stage, a); break;
        case OP_CBUF: gfx_cbuf(g, o->stage, u[0], a, o->q[0], o->q[1]); break;
        case OP_SRV: gfx_srv(g, o->stage, u[0], a); break;
        case OP_UAV: gfx_uav(g, o->stage, u[0], a); break;
        case OP_SAMPLER: gfx_sampler(g, o->stage, u[0], a); break;
        case OP_INPUT: gfx_input(g, x, o->n); break;
        case OP_VBUF: gfx_vbuf(g, u[0], a, o->q[0], u[1]); break;
        case OP_IBUF: gfx_ibuf(g, a, o->q[0], (VkIndexType)u[0]); break;
        case OP_TOPO: gfx_topology(g, (VkPrimitiveTopology)u[0], u[1], u[2]); break;
        case OP_TARGETS: gfx_targets(g, x, o->n, a); break;
        case OP_VP: gfx_viewports(g, x, o->n); break;
        case OP_SC: gfx_scissors(g, x, o->n); break;
        case OP_BLEND: gfx_blend(g, x); break;
        case OP_BC: gfx_blend_color(g, x); break;
        case OP_DEPTH: gfx_depth(g, x); break;
        case OP_SREF: gfx_stencil_ref(g, u[0]); break;
        case OP_RASTER: gfx_raster(g, x); break;
        case OP_SO: gfx_so(g, x, (const u64 *)x + 4, o->n); break;
        case OP_DRAW: gfx_draw(g, u[0], u[1], u[2], u[3]); break;
        case OP_DRAWI: gfx_draw_indexed(g, u[0], u[1], u[2], (i32)u[3], u[4]); break;
        case OP_INDIRECT: gfx_draw_indirect(g, a, o->q[0], u[0]); break;
        case OP_AUTO: gfx_draw_auto(g); break;
        case OP_DISPATCH: gfx_dispatch(g, u[0], u[1], u[2]); break;
        case OP_DISPATCHI: gfx_dispatch_indirect(g, a, o->q[0]); break;
        case OP_CLEARC: gfx_clear_color(g, a, x, (const VkRect2D *)((const u8 *)x + sizeof(VkClearColorValue)), o->n); break;
        case OP_CLEARD: { float z; memcpy(&z, &u[1], 4); gfx_clear_depth(g, a, u[0], z, u[2], x, o->n); break; }
        case OP_CLEARU: gfx_clear_uav(g, a, x, u[0]); break;
        case OP_COPYB: gfx_copy_buf(g, a, o->q[0], b, o->q[1], o->q[2]); break;
        case OP_COPYT: { const VkOffset3D *p = x; VkExtent3D e; memcpy(&e, p + 2, sizeof e); gfx_copy_tex(g, a, u[0], u[1], p[0], b, u[2], u[3], p[1], e); break; }
        case OP_DISCARD: gfx_discard(g, a, b); break;
        case OP_RESOLVE: gfx_resolve(g, a, u[0], u[1], b, u[2], u[3], (VkFormat)u[4]); break;
        case OP_BLIT: gfx_blit(g, a, x, b, (const VkRect2D *)x + 1, u[0]); break;
        case OP_MIPS: gfx_mips(g, a); break;
        case OP_UPB: gfx_update_buf(g, a, o->q[0], o->q[1], x); break;
        case OP_UPT: gfx_update_tex(g, a, u[0], u[1], x, (const VkExtent3D *)((const VkOffset3D *)x + 1), (const u8 *)x + sizeof(VkOffset3D) + sizeof(VkExtent3D), u[2], u[3]); break;
        case OP_FILLB: { void *p; if (gfx_map_buf(g, a, 3, false, &p)) { memcpy(p, b, ((GBuf *)a)->size); gfx_unmap_buf(g, a); } break; }
        case OP_FILLT: gfx_update_tex(g, a, u[0], u[1], NULL, NULL, b, u[2], u[3]); break;
        case OP_COPYC: gfx_copy_counter(g, a, o->q[0], b); break;
        case OP_SETC: gfx_set_counter(g, a, u[0]); break;
        case OP_QB: gfx_query_begin(g, a); break;
        case OP_QE: gfx_query_end(g, a); break;
        case OP_PLAY: gfx_play(g, a); break;
        }
    }
    if (g->pass.so || g->narrow) end_pass(g);
    g->planned = (DrawArea){ 0 };
    state_drop(&g->s); g->s = *old; free(old); all_dirty(g); g->dirty |= D_TARGETS;
}
