#pragma once
#include <stdint.h>
#include <stdlib.h>

typedef struct { uint64_t last, refresh; uint32_t id; } Man;
typedef struct { uint64_t gaps[1024], n, repeats; } ManStats;

static inline void man_add(ManStats *s, uint64_t gap, uint64_t period) {
    s->gaps[s->n++ % 1024] = gap;
    uint64_t ticks = (gap + period / 2) / period;
    if (ticks > 1) s->repeats += ticks - 1;
}
static inline int man_cmp(const void *a, const void *b) {
    uint64_t x = *(const uint64_t *)a, y = *(const uint64_t *)b;
    return (x > y) - (x < y);
}
static inline uint64_t man_pct(const ManStats *s, unsigned pct) {
    uint64_t v[1024];
    size_t n = s->n < 1024 ? (size_t)s->n : 1024;
    for (size_t i = 0; i < n; ++i) v[i] = s->gaps[i];
    qsort(v, n, sizeof *v, man_cmp);
    return n ? v[(n * pct - 1) / 100] : 0;
}
// Hẹn trước lần quét gần nhất nửa chu kỳ, không giữ lâu hơn nhip.deu.
static inline uint64_t man_target(const Man *m, uint64_t now, uint64_t at) {
    if (at <= now || at - now >= 1000000000) return 0;
    if (!m->last || m->last > now || now - m->last > 1000000000 || !m->refresh) return at;
    uint64_t half = m->refresh / 2;
    uint64_t scan = at + half - (at + half - m->last) % m->refresh;
    return scan > now + half ? scan - half : 0;
}
