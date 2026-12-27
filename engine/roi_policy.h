#pragma once

#include <stdbool.h>
#include <stdint.h>

// Single owner on the render/control thread. A worker posts a completion back
// to that owner. This is scheduling metadata, never a substitute for fences.
// Zero-initialize once. Times are monotonic microseconds. Generation identifies
// the current scene, extent, ROI coordinates, colour space and filter settings.
enum {
    ROI_PERIOD_US = (1000000 + 14) / 15,
    ROI_MISS_LIMIT = 3,
    ROI_COOLDOWN_US = 1000000
};

typedef struct {
    uint64_t ticket, generation, started_us, budget_us, cooldown_start_us;
    unsigned misses;
    bool pending, invalidated, ready, cooling;
} RoiPolicy;

static inline void roi_invalidate(RoiPolicy *p) {
    // Invalidation revokes the result, not ownership of outstanding buffers.
    p->invalidated = true;
    p->ready = false;
}

static inline bool roi_timely(const RoiPolicy *p, uint64_t now_us) {
    return now_us >= p->started_us && now_us - p->started_us <= p->budget_us;
}

// Zero means render with the GPU. A ticket reserves the only worker slot.
// The caller must separately verify that previous GPU consumers have retired.
static inline uint64_t roi_begin(RoiPolicy *p, uint64_t now_us, uint64_t generation,
                                 uint64_t budget_us) {
    if (p->generation != generation) roi_invalidate(p);
    if (p->pending || !budget_us || p->ticket == UINT64_MAX) return 0;
    if (p->ticket && (now_us < p->started_us || now_us - p->started_us < ROI_PERIOD_US))
        return 0;
    if (p->cooling) {
        if (now_us < p->cooldown_start_us ||
            now_us - p->cooldown_start_us < ROI_COOLDOWN_US) return 0;
        p->cooling = false;
    }
    p->started_us = now_us;
    p->generation = generation;
    p->budget_us = budget_us < ROI_PERIOD_US ? budget_us : ROI_PERIOD_US;
    p->pending = true;
    p->ready = p->invalidated = false;
    return ++p->ticket;
}

// Call only after hardware completion or if submission itself failed. A
// timeout with work still in flight must leave the slot pending, even on cut.
static inline bool roi_complete(RoiPolicy *p, uint64_t ticket, uint64_t now_us,
                                uint64_t generation, bool success) {
    if (!ticket || ticket != p->ticket || !p->pending) return false;
    p->pending = false;
    if (p->generation != generation) roi_invalidate(p);
    if (p->invalidated) return false;
    if (!success || !roi_timely(p, now_us)) {
        if (++p->misses >= ROI_MISS_LIMIT) {
            p->cooling = true;
            p->cooldown_start_us = now_us;
            p->misses = 0;
        }
        return false;
    }
    p->misses = 0;
    p->ready = true;
    return true;
}

// Call for every composite. tile_valid must be independently established for
// this ticket and current frame. A matching generation alone cannot prove it.
static inline bool roi_usable(RoiPolicy *p, uint64_t ticket, uint64_t now_us,
                              uint64_t generation, bool tile_valid) {
    if (p->generation != generation || !roi_timely(p, now_us)) roi_invalidate(p);
    return tile_valid && ticket && ticket == p->ticket && p->ready;
}

enum { ROI_TILE=256, ROI_HALO=8, ROI_CORE=ROI_TILE-2*ROI_HALO, ROI_MIN_SCORE=8 };
typedef struct { uint32_t x,y,score; } RoiTile;
typedef struct {
    uint32_t samples, gpu_us, total_us, peak_us;
    bool verified;
} RoiCost;

// Chi phí cùng bộ lọc và kích thước. Dùng đỉnh đã đo để giới hạn số ô.
static inline unsigned npu_capacity(const RoiCost *cost,uint32_t budget_us,unsigned slots) {
    if (!cost || !cost->verified || cost->samples<12 || !cost->total_us ||
        cost->peak_us<cost->total_us || (uint64_t)cost->total_us*ROI_TILE*ROI_TILE >=
            (uint64_t)cost->gpu_us*ROI_CORE*ROI_CORE) return 0;
    if (budget_us>ROI_PERIOD_US) budget_us=ROI_PERIOD_US;
    unsigned cap=budget_us/cost->peak_us;
    return cap<slots ? cap : slots;
}

static inline unsigned npu_plan(const RoiCost *cost, uint32_t budget_us,
                                uint32_t w, uint32_t h, const uint32_t *scores,
                                unsigned count, RoiTile *out, unsigned slots) {
    unsigned cap=npu_capacity(cost,budget_us,slots);
    if (!cap || !w || !h || w>16384 || h>16384 || !scores || !out) return 0;
    unsigned nx=(w+ROI_CORE-1)/ROI_CORE, ny=(h+ROI_CORE-1)/ROI_CORE;
    if (count!=nx*ny) return 0;
    unsigned used=0;
    for (unsigned i=0;i<count;i++) {
        uint32_t x=i%nx*ROI_CORE,y=i/nx*ROI_CORE;
        if (scores[i]<ROI_MIN_SCORE || scores[i]>255) continue;
        // Ô cuối có thể rất nhỏ, chỉ tính phần GPU tiết kiệm được.
        uint32_t dx=w-x<ROI_CORE?w-x:ROI_CORE,dy=h-y<ROI_CORE?h-y:ROI_CORE;
        if ((uint64_t)cost->gpu_us*dx*dy <= (uint64_t)cost->total_us*ROI_TILE*ROI_TILE) continue;
        unsigned j=used;
        while (j && scores[i]>out[j-1].score) {
            if (j<cap) out[j]=out[j-1];
            --j;
        }
        if (j<cap) out[j]=(RoiTile){x,y,scores[i]};
        if (used<cap) ++used;
    }
    return used;
}
