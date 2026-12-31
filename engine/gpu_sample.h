#pragma once
#include <stdbool.h>
#include <stdint.h>

// Decide once per presented frame. The four samples per 16 frames cover
// both parities and all offsets modulo 4. Never sample a partial frame.
static inline unsigned gpu_sample_weight(uint64_t frame, bool light, bool trace) {
    if (!light || trace || frame < 16) return 1;
    const unsigned position = frame & 15;
    return (position == 0 || position == 5 || position == 10 || position == 15) ? 4 : 0;
}
