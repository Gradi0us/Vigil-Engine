#include "nap.h"
// Mỗi kho truy vấn đi theo vòng đời bản lệnh, không chờ GPU.
enum { LOAD_BUCKETS = 256, LOAD_KEYS = 256 };
static unsigned load_slot(VkCommandBuffer cb) {
    return ((uintptr_t)cb >> 5) % LOAD_BUCKETS;
}
enum { LOAD_PAIRS = 32, LOAD_POOLS = 1024 };
typedef struct LoadPool {
    struct LoadPool *next;
    VkCommandBuffer cb;
    VkQueryPool pool;
    u32 n, done;
    bool submitted;
    u8 key[LOAD_PAIRS];
    u64 pixels[LOAD_PAIRS];
} LoadPool;
static struct {
    pthread_mutex_t mu;
    LoadPool *head[LOAD_BUCKETS];
    LoadRate rate[LOAD_KEYS];
    Dev *dev;
    u64 mask, ns[2];
    unsigned pools;
    _Atomic u64 peak, slices;
    _Atomic u64 images, src, dst, pipes, build, rd, wr, missed;
} loads = {.mu = PTHREAD_MUTEX_INITIALIZER};

void load_peak(unsigned lists, unsigned added) {
    if (!added) return;
    u64 peak = atomic_load(&loads.peak);
    while (peak < lists && !atomic_compare_exchange_weak(&loads.peak,&peak,lists)) {}
    atomic_fetch_add(&loads.slices,added);
}
void load_bytes(u64 src, u64 dst, bool image) {
    if (image) atomic_fetch_add(&loads.images, 1);
    atomic_fetch_add(&loads.src, src);
    atomic_fetch_add(&loads.dst, dst);
}
void load_io(u64 rd, u64 wr) {
    atomic_fetch_add(&loads.rd, rd);
    atomic_fetch_add(&loads.wr, wr);
}
LoadStamp load_begin(VkCommandBuffer cb, unsigned key, u64 pixels) {
    LoadStamp s = {0};
    bool pace = pixels && opt_on(OPT_GPU_SMOOTH);
    if (!pace && !atomic_load_explicit(&ram_stats, memory_order_relaxed)) return s;
    LoadPool **head = &loads.head[load_slot(cb)];
    pthread_mutex_lock(&loads.mu);
    Dev *d = loads.dev;
    if (d && (loads.mask || pace)) {
        LoadPool *p = *head;
        while (p && p->cb != cb) p = p->next;
        if (!p || p->n == LOAD_PAIRS) {
            p = pace || loads.pools < LOAD_POOLS ? calloc(1, sizeof *p) : NULL;
            VkQueryPoolCreateInfo i = {.sType=VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO,
                .queryType=VK_QUERY_TYPE_TIMESTAMP, .queryCount=2*LOAD_PAIRS};
            if (p && loads.mask && loads.pools < LOAD_POOLS &&
                !d->vkCreateQueryPool(d->h,&i,NULL,&p->pool)) {
                d->vkResetQueryPool(d->h,p->pool,0,2*LOAD_PAIRS);
                loads.pools++;
            } else if (p) {
                p->pool = VK_NULL_HANDLE;
                if (!pace) { free(p); p = NULL; }
            }
            if (p) {
                p->cb = cb;
                p->next = *head;
                *head = p;
            }
        }
        if (p) {
            p->key[p->n] = (u8)key;
            p->pixels[p->n] = pixels;
            s = (LoadStamp){p->pool,2*p->n++};
        }
    }
    pthread_mutex_unlock(&loads.mu);
    if (s.pool) {
        d->vkCmdResetQueryPool(cb,s.pool,s.at,2);
        d->vkCmdWriteTimestamp2(cb,VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,s.pool,s.at);
    } else atomic_fetch_add(&loads.missed,1);
    return s;
}
void load_end(VkCommandBuffer cb, LoadStamp s) {
    if (s.pool) loads.dev->vkCmdWriteTimestamp2(cb,VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,s.pool,s.at+1);
}
static void load_collect(LoadPool *p, bool last) {
    Dev *d = loads.dev;
    u32 all = UINT32_MAX >> (32-p->n);
    if (!p->pool || p->done == all) return;
    u64 v[LOAD_PAIRS*2][2] = {{0}};
    VkResult r = d->vkGetQueryPoolResults(d->h,p->pool,0,2*p->n,sizeof v,v,sizeof v[0],
        VK_QUERY_RESULT_64_BIT | VK_QUERY_RESULT_WITH_AVAILABILITY_BIT);
    for (u32 i = 0; i < p->n; i++) {
        if (p->done & (1u << i)) continue;
        if ((r != VK_SUCCESS && r != VK_NOT_READY) || !v[2*i][1] || !v[2*i+1][1]) {
            if (last) atomic_fetch_add(&loads.missed,1);
            continue;
        }
        u64 ticks = (v[2*i+1][0]-v[2*i][0]) & loads.mask;
        u64 ns = (u64)((double)ticks*d->props.limits.timestampPeriod);
        loads.ns[p->pixels[i] != 0] += ns;
        if (p->pixels[i]) load_learn(&loads.rate[p->key[i]],p->pixels[i],ns);
        p->done |= 1u << i;
    }
}
// Định giá ngay trước khi nộp để phần còn lại dùng được mẫu của khung trước.
u64 load_cost(VkCommandBuffer cb) {
    u64 total = 0;
    pthread_mutex_lock(&loads.mu);
    for (LoadPool *p = loads.head[load_slot(cb)]; p; p = p->next) {
        if (p->cb != cb) continue;
        p->submitted = true;
        for (u32 i = 0; i < p->n; i++) {
            u64 ns = load_estimate(loads.rate[p->key[i]],p->pixels[i]);
            total = ns > UINT64_MAX-total ? UINT64_MAX : total+ns;
        }
    }
    pthread_mutex_unlock(&loads.mu);
    return total;
}
void load_sample(void) {
    pthread_mutex_lock(&loads.mu);
    for (unsigned k = 0; k < LOAD_BUCKETS; k++)
        for (LoadPool *p = loads.head[k]; p; p = p->next)
            if (p->submitted) load_collect(p,false);
    pthread_mutex_unlock(&loads.mu);
}
void load_retire(VkCommandBuffer cb) {
    pthread_mutex_lock(&loads.mu);
    LoadPool **link = &loads.head[load_slot(cb)];
    while (*link) {
        LoadPool *p = *link;
        if (p->cb != cb) { link = &p->next; continue; }
        load_collect(p,true);
        *link = p->next;
        if (p->pool) {
            loads.dev->vkDestroyQueryPool(loads.dev->h,p->pool,NULL);
            loads.pools--;
        }
        free(p);
    }
    pthread_mutex_unlock(&loads.mu);
}
// Số kernel tính cho cả tiến trình, tách khỏi byte logic qua ánh xạ tệp BC.
static void load_disk(double *rd, double *wr) {
    static unsigned long long last_r, last_w;
    static bool have;
    *rd = *wr = -1;
    FILE *f = fopen("/proc/self/io","r");
    if (!f) return;
    unsigned long long r = 0, w = 0;
    bool got_r = false, got_w = false;
    char line[128];
    while (fgets(line,sizeof line,f)) {
        if (sscanf(line,"read_bytes: %llu",&r) == 1) got_r = true;
        if (sscanf(line,"write_bytes: %llu",&w) == 1) got_w = true;
    }
    fclose(f);
    if (!got_r || !got_w) return;
    if (have && r >= last_r && w >= last_w) {
        *rd = (r-last_r)/1e6;
        *wr = (w-last_w)/1e6;
    }
    last_r = r;
    last_w = w;
    have = true;
}
void load_report(FILE *out) {
    pthread_mutex_lock(&loads.mu);
    if (!loads.dev) { pthread_mutex_unlock(&loads.mu); return; }
    for (unsigned k = 0; k < LOAD_BUCKETS; k++)
        for (LoadPool *p = loads.head[k]; p; p = p->next) load_collect(p,false);
    u64 copy = loads.ns[0], compute = loads.ns[1];
    loads.ns[0] = loads.ns[1] = 0;
    pthread_mutex_unlock(&loads.mu);
    double rd, wr;
    load_disk(&rd,&wr);
#define LOAD_SUM(k) ((unsigned long long)atomic_exchange(&loads.k,0))
    fprintf(out,"nap/s gpu_nen_ms=%.3f gpu_chep_ms=%.3f anh=%llu nguon_MB=%.3f dich_MB=%.3f pipeline=%llu pipeline_ms=%.3f bc_doc_MB=%.3f bc_ghi_MB=%.3f dia_doc_MB=%.3f dia_ghi_MB=%.3f thieu=%llu copy_ds=%llu copy_dinh=%llu\n",
        compute/1e6,copy/1e6,LOAD_SUM(images),LOAD_SUM(src)/1e6,LOAD_SUM(dst)/1e6,
        LOAD_SUM(pipes),LOAD_SUM(build)/1e6,LOAD_SUM(rd)/1e6,LOAD_SUM(wr)/1e6,rd,wr,LOAD_SUM(missed),
        LOAD_SUM(slices),LOAD_SUM(peak));
#undef LOAD_SUM
}
void load_upload(Dev *d, VkCommandBuffer cb, const VkCopyBufferToImageInfo2 *i,
                 VkFormat fmt, u32 bw, u32 bh, u32 bytes, u32 family) {
    LoadStamp s = {0};
    if (fl_on() || (atomic_load_explicit(&ram_stats,memory_order_relaxed) && (d->bc || !bc_is(fmt)))) {
        u64 total = 0;
        for (u32 k = 0; k < i->regionCount; k++) {
            const VkBufferImageCopy2 *r = &i->pRegions[k];
            VkExtent3D e = r->imageExtent;
            u32 b = r->imageSubresource.aspectMask == VK_IMAGE_ASPECT_STENCIL_BIT ? 1 : bytes;
            total += (u64)((e.width+bw-1)/bw)*((e.height+bh-1)/bh)*e.depth*r->imageSubresource.layerCount*b;
        }
        if (fl_on()) fl_add(CPU_FRAMELOG_IMAGE, total);
        if (atomic_load_explicit(&ram_stats,memory_order_relaxed) && (d->bc || !bc_is(fmt))) {
            load_bytes(total,total,true);
            if (family == d->family) s = load_begin(cb,0,0);
            else atomic_fetch_add(&loads.missed,1);
        }
    }
    d->vkCmdCopyBufferToImage2(cb,i);
    load_end(cb,s);
}
void load_copy(Dev *d, VkCommandBuffer cb, const VkCopyImageInfo2 *i,
               VkFormat fmt, u32 bw, u32 bh, u32 bytes, u32 family) {
    LoadStamp s = {0};
    if (atomic_load_explicit(&ram_stats,memory_order_relaxed) && (d->bc || !bc_is(fmt))) {
        u64 total = 0;
        for (u32 k = 0; k < i->regionCount; k++) {
            const VkImageCopy2 *r = &i->pRegions[k];
            VkExtent3D e = r->extent;
            u32 b = r->dstSubresource.aspectMask == VK_IMAGE_ASPECT_STENCIL_BIT ? 1 : bytes;
            total += (u64)((e.width+bw-1)/bw)*((e.height+bh-1)/bh)*e.depth*r->dstSubresource.layerCount*b;
        }
        load_bytes(total,total,true);
        // Họ chỉ transfer có thể không cho reset truy vấn trong lệnh.
        if (family == d->family) s = load_begin(cb,0,0);
        else atomic_fetch_add(&loads.missed,1);
    }
    d->vkCmdCopyImage2(cb,i);
    load_end(cb,s);
}
