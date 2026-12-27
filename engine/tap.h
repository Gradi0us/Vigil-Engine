#pragma once
#include "screen.h"
#include <stdatomic.h>

// Mốc Present bằng 0 khi chương trình chưa từng trình khung.
extern _Atomic u64 tap_frames, tap_reads;
void vigil_pad_seen(int index, u32 packet) __attribute__((weak));
static inline void tap_pad_seen(int index, u32 packet) {
    if (vigil_pad_seen) vigil_pad_seen(index, packet);
}
static inline void tap_read(void) { atomic_fetch_add_explicit(&tap_reads, 1, memory_order_relaxed); }
typedef struct { u64 frame, until, reads; } TapHold;
static inline TapHold tap_start(u64 frame, u64 now) {
    return frame && now - frame < 500000000 ? (TapHold){atomic_load(&tap_frames), now + 150000000, atomic_load(&tap_reads)} : (TapHold){0};
}
static inline bool tap_wait(TapHold h, u64 reads, u64 now) {
    return now < h.until && (atomic_load(&tap_frames) - h.frame < 2 || (h.reads && reads == h.reads));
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
        if (tap_wait(*h, atomic_load(&tap_reads), now)) {
            q->head = *e;
            q->pending = true;
            return false;
        }
        *h = (TapHold){0};
        q->pending = false;
    }
    return true;
}
