#pragma once
#include <string.h>
static inline bool disk_zram_line(const char *line) {
    const char *p = !strncmp(line, "/dev/block/", 11) ? line + 11 :
                    !strncmp(line, "/dev/", 5) ? line + 5 : NULL;
    if (!p || strncmp(p, "zram", 4)) return false;
    p += 4;
    size_t n = strspn(p, "0123456789");
    return n && (p[n] == ' ' || p[n] == '\t');
}
typedef struct { u64 at; u32 age, swapped, probe, count; } DiskCandidate;
static inline int disk_order(const void *x, const void *y) {
    const DiskCandidate *a = x, *b = y;
    if (a->swapped != b->swapped) return a->swapped > b->swapped ? -1 : 1;
    if (a->age != b->age) return a->age > b->age ? -1 : 1;
    return (a->at > b->at) - (a->at < b->at);
}
static inline int disk_ram_order(const void *x, const void *y) {
    const DiskCandidate *a = x, *b = y;
    if (a->swapped != b->swapped) return a->swapped < b->swapped ? -1 : 1;
    return disk_order(x, y);
}

typedef struct { u32 second, count; } DiskSamples;
static inline bool disk_sample_due(DiskSamples *s, u32 now, const DiskCandidate *d, u64 free_swap) {
    if (d->swapped || d->age >= 30 || free_swap <= (64ull << 20)) return false;
    if (s->second != now) *s = (DiskSamples){.second = now};
    if (s->count >= 32) return false;
    s->count++;
    return true;
}
// Mỗi chuỗi gồm một từ và một byte độ dài. Không nối hai mẫu cách xa nhau.
static inline unsigned disk_rle_bytes(const u32 words[256]) {
    unsigned runs = 0;
    for (unsigned i = 0; i < 256; i++)
        if (!(i % 64) || words[i] != words[i-1]) runs++;
    return runs * 5;
}
