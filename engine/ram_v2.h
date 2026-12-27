// Dùng chung với bài thử độc lập.
#ifndef VG_RAM_V2_H
#define VG_RAM_V2_H
#include <stdint.h>
#include <stddef.h>
#include <string.h>
#include <sys/mman.h>

static inline int ram_dual_drop(void *base, size_t length) {
#ifdef MADV_REMOVE
    return madvise(base, length, MADV_REMOVE);
#else
    (void)base;
    (void)length;
    return -1;
#endif
}

static inline uint32_t ram_pool_next(uint32_t cap, size_t stride) {
    if (!cap) return 256;
    uint32_t step = cap / 4, limit = (4u << 20) / stride;
    if (step > limit) step = limit;
    return step > UINT32_MAX - cap ? 0 : cap + step;
}

// Chỉ chọn một dãy dài để giới hạn thời gian khóa ghi.
typedef struct { size_t offset, size; } RamZeroRun;
static inline RamZeroRun ram_zero_run(const unsigned char *p, size_t n, size_t page) {
    RamZeroRun best = {0, 0};
    if (!page || n % page) return best;
    size_t run = 0;
    for (size_t i = 0; i < n; i += page) {
        if (p[i] || memcmp(p + i, p + i + 1, page - 1)) run = 0;
        else run += page;
        if (run > best.size) best = (RamZeroRun){i + page - run, run};
    }
    return best;
}

static inline int ram_idle_due(uint32_t last, uint32_t now) {
    return last && now - last >= 2;
}

// Bit present hoặc swap áp dụng cho cả trang máy, chỉ cộng phần đã commit.
static inline uint64_t ram_absent(const uint64_t *entries, const uint8_t *counts, size_t n) {
    uint64_t bytes = 0;
    for (size_t i = 0; i < n; i++)
        if (!(entries[i] >> 62)) bytes += counts[i] * 4096ull;
    return bytes;
}
#endif
