#pragma once
#include "screen.h"

// Mốc Present bằng 0 khi chương trình chưa từng trình khung.
typedef struct { u64 frame, until; } TapHold;
static inline TapHold tap_start(u64 frame, u64 now) {
    return frame && now - frame < 500000000 ? (TapHold){frame, now + 60000000} : (TapHold){0};
}
static inline bool tap_wait(TapHold h, u64 frame, u64 now) {
    return h.frame == frame && now < h.until;
}
typedef struct {
    TapHold keys[261];
    ScreenEvent head;
    bool pending;
} TapQueue;
// Chặn ở đầu hàng đợi để lần nhấn kế không vượt lần nhả.
static inline bool tap_event(TapQueue *q, ScreenEvent *e, u64 frame, u64 now) {
    if (q->pending) *e = q->head;
    if (e->type != SE_KEY && e->type != SE_BUTTON) return true;
    unsigned i = e->type == SE_KEY ? e->key & 255 : 256 + (e->button < 5 ? e->button : 4);
    TapHold *h = &q->keys[i];
    if (e->down) {
        if (!h->until) *h = tap_start(frame, now);
    } else {
        if (tap_wait(*h, frame, now)) {
            q->head = *e;
            q->pending = true;
            return false;
        }
        *h = (TapHold){0};
        q->pending = false;
    }
    return true;
}
