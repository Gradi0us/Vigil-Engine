#pragma once
#include <stdint.h>

// Một danh sách không thể ngắt giữa lệnh. Cho phép một danh sách quá cỡ đi riêng.
enum { LOAD_LISTS = 4, LOAD_PIXELS = 2 << 20 };
// Khi game dừng Present để chờ fence, vẫn nộp từng lô nhỏ.
enum { LOAD_IDLE_NS = 50000000, LOAD_TICK_NS = 16666667 };
typedef struct { unsigned lists; uint64_t pixels; } LoadBudget;
static inline unsigned load_take(LoadBudget *b, const uint64_t *cost, unsigned n) {
    unsigned i = 0;
    for (; i < n; i++) {
        if (!cost[i]) continue;
        if (b->lists && (b->lists >= LOAD_LISTS || cost[i] > LOAD_PIXELS - b->pixels)) break;
        b->lists++;
        b->pixels += cost[i] > LOAD_PIXELS ? LOAD_PIXELS : cost[i];
    }
    return i;
}
