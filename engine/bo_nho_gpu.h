#pragma once
#include <stdbool.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stddef.h>

enum { VR_TEXTURE, VR_TARGET, VR_BUFFER, VR_STAGE, VR_MIXED, VR_COUNT };
typedef struct VramEntry {
    struct VramEntry *next, **link;
    uint64_t bytes;
    _Atomic uint64_t at, bound;
    unsigned kind;
} VramEntry;
typedef struct { uint64_t bytes[VR_COUNT], recent, bound; } VramTotals;

// D3D12 có thể đặt nhiều loại tài nguyên chồng lên cùng một heap.
static inline unsigned vram_heap_kind(unsigned flags) {
    switch (flags & 0xc4) {
    case 0x84: return VR_TARGET;
    case 0x44: return VR_TEXTURE;
    case 0xc0: return VR_BUFFER;
    default: return VR_MIXED;
    }
}
static inline bool vram_pool(bool target, bool required) { return target && !required; }
static inline bool vram_views(bool target, bool typed, bool storage, bool alias) {
    return target && typed && !storage && !alias;
}
static inline bool vram_pressure(bool prev, uint64_t budget, uint64_t usage, bool guard) {
    return guard || (budget && usage >= budget - budget / (prev ? 5 : 10));
}
static inline bool vram_idle(uint64_t now, uint64_t at, unsigned pins) {
    return at && now >= at && now - at >= 5000000000ull && !pins;
}
static inline void vram_add(VramEntry **head, VramEntry *e, uint64_t bytes, unsigned kind) {
    e->bytes = bytes;
    e->kind = kind;
    atomic_init(&e->at, 0);
    atomic_init(&e->bound, 0);
    e->link = head;
    e->next = *head;
    if (*head) (*head)->link = &e->next;
    *head = e;
}
static inline void vram_remove(VramEntry *e) {
    if (!e->link) return;
    *e->link = e->next;
    if (e->next) e->next->link = e->link;
    e->link = NULL;
}
static inline VramTotals vram_total(VramEntry *head, uint64_t now) {
    VramTotals t = {0};
    for (VramEntry *e = head; e; e = e->next) {
        uint64_t at = atomic_load_explicit(&e->at, memory_order_relaxed);
        uint64_t bound = atomic_load_explicit(&e->bound, memory_order_relaxed);
        t.bytes[e->kind] += e->bytes;
        if (bound && now >= bound && now - bound < 5000000000ull) t.bound += e->bytes;
        if (at && now >= at && now - at < 5000000000ull) t.recent += e->bytes;
    }
    return t;
}

typedef struct { uint64_t time, bytes, until; } VramRate;

// Tăng ròng ít nhất 128 MiB/s, giữ tín hiệu thêm hai giây.
static inline bool vram_rising(VramRate *r, uint64_t now, uint64_t used) {
    if (!r->time || now < r->time || now - r->time > 2000000000ull) {
        *r = (VramRate){now, used, 0};
        return false;
    }
    uint64_t dt = now - r->time;
    if (dt >= 250000000ull) {
        if (used > r->bytes && (used - r->bytes) >= (dt * (128ull << 20)) / 1000000000ull)
            r->until = now + 2000000000ull;
        r->bytes = used;
        r->time = now;
    }
    return now < r->until;
}
static inline bool vram_batch_done(bool dead, bool open, uint64_t value, uint64_t done) {
    return !dead && !open && value && value <= done;
}
static inline long vram_poll_ns(int64_t pending) {
    return pending >= (16ll << 20) ? 4000000L : 16000000L;
}
static inline bool vram_buffer_heap(unsigned type, unsigned flags, unsigned tier) {
    return type == 1 && (flags & ~0x1000u) == 0xc0 && !tier;
}
static inline uint64_t vram_span_size(uint64_t base, uint64_t end, uint64_t limit, uint64_t heap) {
    // chunk_whole có thể dùng lại khoảng phủ đủ mọi khúc.
    if (!base && limit == heap) return heap;
    uint64_t size = (end - base + 1048575) & ~1048575ull;
    return size < limit - base ? size : limit - base;
}
