#pragma once
#include <stdbool.h>
#include <stdint.h>

enum { LOAD_IDLE_NS = 50000000, LOAD_TICK_NS = 16666667, LOAD_FLOOR_NS = 500000 };
typedef struct { double ns, pixels; } LoadRate;
typedef struct { uint64_t last, period, limit, spent; unsigned lists; } LoadBudget;

// Tính theo tổng thời gian và diện tích để mip nhỏ không lấn át mẫu lớn.
static inline void load_learn(LoadRate *r, uint64_t pixels, uint64_t ns) {
    if (!pixels || !ns) return;
    r->ns = r->ns * .875 + ns;
    r->pixels = r->pixels * .875 + pixels;
}
static inline uint64_t load_estimate(LoadRate r, uint64_t pixels) {
    if (!pixels) return 0;
    if (!r.pixels) return UINT64_MAX; // Chưa đo được thì thử một danh sách.
    double ns = r.ns / r.pixels * pixels;
    return ns >= (double)UINT64_MAX ? UINT64_MAX : ns < 1 ? 1 : (uint64_t)ns;
}
static inline uint64_t load_idle(const LoadBudget *b) {
    return b->period * 2 > LOAD_IDLE_NS ? b->period * 2 : LOAD_IDLE_NS;
}
static inline void load_frame(LoadBudget *b, uint64_t now) {
    uint64_t dt = now - b->last;
    if (!b->last || !dt || dt > 4 * load_idle(b)) b->period = LOAD_TICK_NS;
    else b->period = (3 * b->period + dt) / 4;
    b->last = now;
    b->limit = b->period / 8;
    if (b->limit < LOAD_FLOOR_NS) b->limit = LOAD_FLOOR_NS;
    b->spent = b->lists = 0;
}
static inline bool load_unlimited(const LoadBudget *b, uint64_t now, bool waiting) {
    return waiting || !b->last || now - b->last >= load_idle(b);
}
// Không cắt giữa danh sách. Một danh sách quá cỡ vẫn đi được ở đầu khung.
static inline bool load_take(LoadBudget *b, uint64_t ns, bool unlimited) {
    if (!ns) return true;
    if (!unlimited && b->lists && ns > b->limit - b->spent) return false;
    b->spent += ns > b->limit - b->spent ? b->limit - b->spent : ns;
    b->lists++;
    return true;
}
