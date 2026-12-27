#pragma once
#include <stdint.h>
enum { VR_OTHER, VR_RAW, VR_DEFAULT, VR_UPLOAD, VR_READ, VR_INTERNAL, VR_GROUPS };
typedef struct { uint64_t bytes, top[5]; unsigned count; } VramGroup;

static inline void vram_record(VramGroup *g, uint64_t n) {
    g->bytes += n;
    g->count++;
    for (unsigned j = 0; j < 5; j++) if (n > g->top[j]) {
        uint64_t old = g->top[j];
        g->top[j] = n;
        n = old;
    }
}
