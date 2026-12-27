#pragma once
#include "vigil_android.h"
#include "../engine/tap.h"
#include <string.h>

typedef struct {
    bool on;
    u32 packet, first, count;
    VigilPad p, next[64];
    TapHold held[18];
} TapPad;
static inline u32 tap_bits(VigilPad p) {
    return p.buttons | (p.left > 30 ? 65536u : 0) | (p.right > 30 ? 131072u : 0);
}
static inline bool tap_pad_apply(TapPad *pad, VigilPad p, u64 frame, u64 now) {
    u32 old = pad->on ? tap_bits(pad->p) : 0, bits = tap_bits(p);
    for (u32 m = old & ~bits; m; m &= m-1)
        if (tap_wait(pad->held[__builtin_ctz(m)], frame, now)) return false;
    for (u32 m = bits & ~old; m; m &= m-1)
        pad->held[__builtin_ctz(m)] = tap_start(frame, now);
    if (!pad->on || memcmp(&pad->p, &p, sizeof p)) {
        pad->on = true;
        pad->p = p;
        pad->packet++;
    }
    return true;
}
static inline void tap_pad_poll(TapPad *pad, u64 frame, u64 now) {
    while (pad->count && tap_pad_apply(pad, pad->next[pad->first], frame, now)) {
        pad->first = (pad->first + 1) % 64;
        pad->count--;
    }
}
static inline void tap_pad_send(TapPad *pad, const VigilPad *p, u64 frame, u64 now) {
    if (!p) { pad->on = false; pad->count = 0; return; }
    tap_pad_poll(pad, frame, now);
    if (!pad->count && tap_pad_apply(pad, *p, frame, now)) return;
    u32 tail = (pad->first + pad->count) % 64;
    u32 last = (tail + 63) % 64;
    if (pad->count && (pad->count == 64 || tap_bits(pad->next[last]) == tap_bits(*p)))
        pad->next[last] = *p;
    else { pad->next[tail] = *p; pad->count++; }
}
