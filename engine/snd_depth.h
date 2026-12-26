#pragma once
#include <stdbool.h>

// Chỉ luồng đọc đệm cập nhật. Mỗi đợt hụt tính một lần như voice_pull.
typedef struct { unsigned depth, steady; bool full; } SoundDepth;
static inline bool sound_step(SoundDepth *s, unsigned got, unsigned wanted, unsigned rate) {
    if (!wanted) return false;
    bool miss = s->full && got < wanted;
    s->full = got == wanted;
    if (!s->full) {
        s->steady = 0;
        if (miss && s->depth < 4) s->depth++;
    } else if (s->depth > 2) {
        s->steady += got;
        if (s->steady >= 5u * rate) {
            s->depth--;
            s->steady = 0;
        }
    }
    return miss;
}
