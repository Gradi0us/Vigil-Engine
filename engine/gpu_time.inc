// Chỉ dùng khi đo. Mỗi cặp lệnh thuộc một họ hàng đợi, chỉ dùng lại sau fence.
// Giữ thứ tự khung, bỏ mẫu thiếu thay vì bắt luồng vẽ chờ số đo.
#include "gpu_sample.h"
static u64 dem_busy, dem_samples;
enum { TIME_SLOTS = 128, TIME_FRAMES = 16 };
typedef struct {
    VkFence fence;
    VkCommandBuffer cb[2];
    VkQueryPool query;
    u32 family;
    bool busy, failed;
} TimeSlot;
typedef struct {
    u64 stamp;
    GpuSpan spans[TIME_SLOTS];
    int n, pending;
    unsigned weight;
    bool missing;
} TimeFrame;
static struct {
    pthread_mutex_t mu;
    TimeSlot slots[TIME_SLOTS];
    u64 owners[TIME_SLOTS], current, first;
    TimeFrame frames[TIME_FRAMES];
    VkCommandPool pool[16];
    VkQueueFamilyProperties props[16];
    u32 count, bits;
} meter = { .mu = PTHREAD_MUTEX_INITIALIZER };

void gpu_dem_read(u64 *busy, u64 *samples) {
    pthread_mutex_lock(&meter.mu);
    *busy = dem_busy; *samples = dem_samples;
    dem_busy = dem_samples = 0;
    pthread_mutex_unlock(&meter.mu);
}

static bool time_init(Dev *d, TimeSlot *s, u32 f) {
    if (s->failed) return false;
    if (s->fence) return true;
    s->failed = true;
    s->family = f;
    if (!meter.pool[f]) {
        VkCommandPoolCreateInfo p = { .sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, .queueFamilyIndex = f };
        if (d->vkCreateCommandPool(d->h, &p, NULL, &meter.pool[f])) return false;
    }
    VkQueryPoolCreateInfo qi = { .sType = VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO, .queryType = VK_QUERY_TYPE_TIMESTAMP, .queryCount = 2 };
    VkCommandBufferAllocateInfo a = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, .commandPool = meter.pool[f], .commandBufferCount = 2 };
    VkCommandBufferBeginInfo b = { .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };
    VkFenceCreateInfo fi = { .sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO };
    if (d->vkCreateQueryPool(d->h, &qi, NULL, &s->query) || d->vkAllocateCommandBuffers(d->h, &a, s->cb)) return false;
    for (u32 j = 0; j < 2; j++) {
        if (d->vkBeginCommandBuffer(s->cb[j], &b)) return false;
        d->vkCmdWriteTimestamp2(s->cb[j], j ? VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT : VK_PIPELINE_STAGE_2_TOP_OF_PIPE_BIT, s->query, j);
        if (d->vkEndCommandBuffer(s->cb[j])) return false;
    }
    if (d->vkCreateFence(d->h, &fi, NULL, &s->fence)) return false;
    s->failed = false;
    return true;
}
static void time_poll(Dev *d) {
    for (int k = 0; k < TIME_SLOTS; k++) {
        TimeSlot *s = &meter.slots[k];
        if (!s->busy || d->vkGetFenceStatus(d->h, s->fence) != VK_SUCCESS) continue;
        u64 id = meter.owners[k], v[2];
        TimeFrame *f = &meter.frames[id % TIME_FRAMES];
        if (id >= meter.first) {
            f->pending--;
            if (f->n == TIME_SLOTS || d->vkGetQueryPoolResults(d->h, s->query, 0, 2, sizeof v, v, 8, VK_QUERY_RESULT_64_BIT)) f->missing = true;
            else f->spans[f->n++] = (GpuSpan){ v[0], v[1] };
        }
        if (d->vkResetFences(d->h, 1, &s->fence)) s->failed = true;
        s->busy = false;
    }
}
static void time_close(Dev *d) {
    pthread_mutex_lock(&meter.mu);
    time_poll(d);
    if (fl_on()) meter.frames[meter.current % TIME_FRAMES].stamp = atomic_load(&fl_present_at) ? atomic_load(&fl_serial) + 1 : 0;
    meter.current++;
    while (meter.first < meter.current) {
        TimeFrame *f = &meter.frames[meter.first % TIME_FRAMES];
        if (f->pending && meter.current - meter.first < TIME_FRAMES) break;
        if (!f->pending && !f->missing && f->n) {
            // Lấy mốc giữa miền để xử lý cả lúc bộ đếm ít bit quay vòng.
            u64 half = 1ull << (meter.bits - 1), mask = half | (half - 1);
            u64 base = f->spans[0].start - half;
            for (int k = 0; k < f->n; k++) {
                GpuSpan *r = &f->spans[k];
                r->start = (r->start - base) & mask;
                r->end = (r->end - base) & mask;
                if (r->end < r->start) f->missing = true;
            }
            if (!f->missing) {
                u64 ns = (u64)((double)timing_union(f->spans, f->n) * d->props.limits.timestampPeriod);
                if (fl_on() && fl_gpu) fl_gpu(f->stamp, ns);
                if (gpu_dem) { dem_busy += ns; dem_samples++; }
                // Only the background memory policy uses the time estimate.
                // HUD and logs always use actual query durations.
                if (opt_on(OPT_MEM_PREPARE)) atomic_fetch_add(&ram_wave.gpu_ns, ns * f->weight);
                if (atomic_load(&ram_stats)) timing_gpu(ns);
            }
        }
        memset(f, 0, sizeof *f);
        meter.first++;
    }
    pthread_mutex_unlock(&meter.mu);
}
VkResult gpu_submit(Dev *d, VkQueue q, const VkSubmitInfo2 *i, VkFence fence) {
    if ((!fl_on() && !gpu_dem && !atomic_load_explicit(&ram_stats, memory_order_relaxed) && !opt_on(OPT_MEM_PREPARE)) || fence || !i->commandBufferInfoCount)
        return submit_parts(d, q, i, fence, NULL);
    u32 family = d->family;
    for (int k = 1; k < 3; k++) if (side_q[k].q == q) family = side_q[k].family;
    pthread_mutex_lock(&meter.mu);
    TimeFrame *f = &meter.frames[meter.current % TIME_FRAMES];
    unsigned weight = gpu_sample_weight(meter.current, opt_on(OPT_GPU_SAMPLE), fl_on() || gpu_dem);
    if (!weight) {
        pthread_mutex_unlock(&meter.mu);
        return submit_parts(d, q, i, fence, NULL);
    }
    f->weight = weight;
    if (!meter.count) {
        meter.count = 16; meter.bits = 64;
        d->vkGetPhysicalDeviceQueueFamilyProperties(d->phys, &meter.count, meter.props);
        for (u32 k = 0; k < meter.count; k++) {
            u32 bits = meter.props[k].timestampValidBits;
            if (bits && bits < meter.bits) meter.bits = bits;
        }
    }
    TimeSlot *s = NULL;
    if (family < meter.count && meter.props[family].timestampValidBits) {
        for (int pass = 0; !s && pass < 2; pass++) {
            for (int k = 0; k < TIME_SLOTS; k++) {
                TimeSlot *t = &meter.slots[k];
                if (t->failed || t->busy || (t->fence && t->family != family)) continue;
                if (time_init(d, t, family)) { s = t; meter.owners[k] = meter.current; }
                break;
            }
            if (!s) time_poll(d);
        }
    }
    if (!s) {
        f->missing = true;
        pthread_mutex_unlock(&meter.mu);
        return submit_parts(d, q, i, fence, NULL);
    }
    d->vkResetQueryPool(d->h, s->query, 0, 2);
    VkResult result = submit_parts(d, q, i, s->fence, s->cb);
    if (!result) { s->busy = true; f->pending++; }
    else { s->failed = true; f->missing = true; }
    pthread_mutex_unlock(&meter.mu);
    return result;
}
