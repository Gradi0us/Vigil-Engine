#pragma once
#include <stdint.h>

typedef struct { int x, y, w, h, width, height; } Picture;
enum { FRAME_FIT, FRAME_STRETCH, FRAME_16_9 };

static inline Picture picture_fit(int w, int h, int width, int height, int mode) {
    Picture p = { 0, 0, width, height, width, height };
    if (mode == FRAME_STRETCH || w <= 0 || h <= 0) return p;
    if (mode == FRAME_16_9) { w = 16; h = 9; }
    int64_t a = (int64_t)width * h, b = (int64_t)height * w;
    if (a > b) p.w = (int)((b + h / 2) / h);
    else p.h = (int)((a + w / 2) / w);
    if (!p.w) p.w = 1;
    if (!p.h) p.h = 1;
    p.x = (width - p.w) / 2;
    p.y = (height - p.h) / 2;
    return p;
}

// Tọa độ đầu vào đã trừ lề ngoài SurfaceView.
static inline int picture_axis(float v, int extent, int offset, int span, int size) {
    if (span && span != extent) v = (v * extent - offset) / span;
    int pos = (int)(v * size);
    return pos < 0 ? 0 : pos >= size ? size - 1 : pos;
}
