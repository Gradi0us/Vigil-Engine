#pragma once
#include "toi_uu.h"
#include <time.h>

enum {
    CPU_FRAMELOG_FRAME, CPU_FRAMELOG_CPU, CPU_FRAMELOG_RUNQ, CPU_FRAMELOG_SYNC,
    CPU_FRAMELOG_GPU, CPU_FRAMELOG_JIT, CPU_FRAMELOG_BLOCKS, CPU_FRAMELOG_PIPE,
    CPU_FRAMELOG_PIPES, CPU_FRAMELOG_DRAW, CPU_FRAMELOG_IMAGE, CPU_FRAMELOG_BUFFER,
    CPU_FRAMELOG_FAULT, CPU_FRAMELOG_READ, CPU_FRAMELOG_MOUSE, CPU_FRAMELOG_KEY,
    CPU_FRAMELOG_AUDIO, CPU_FRAMELOG_COUNT
};
extern _Atomic u64 fl_counts[CPU_FRAMELOG_COUNT], fl_mouse_at, fl_present_at, fl_serial;
extern _Thread_local u64 fl_sync, fl_jit, fl_blocks;
static inline u64 fl_clock(clockid_t id) {
    struct timespec t;
    return clock_gettime(id, &t) ? 0 : (u64)t.tv_sec * 1000000000 + t.tv_nsec;
}
static inline u64 fl_now(void) { return fl_clock(CLOCK_MONOTONIC); }
static inline bool fl_on(void) { return __builtin_expect(opt_on(OPT_CPU_FRAMELOG), 0); }
static inline void fl_add(int k, u64 n) { atomic_fetch_add_explicit(&fl_counts[k], n, memory_order_relaxed); }
void fl_finish(FILE *out);
void fl_gpu(u64 stamp, u64 ns) __attribute__((weak));
