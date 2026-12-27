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
