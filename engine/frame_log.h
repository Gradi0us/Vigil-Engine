#pragma once
#include "toi_uu.h"
#include <time.h>

enum {
    CPU_FRAMELOG_FRAME, CPU_FRAMELOG_CPU, CPU_FRAMELOG_RUNQ, CPU_FRAMELOG_SYNC,
    CPU_FRAMELOG_GPU, CPU_FRAMELOG_JIT, CPU_FRAMELOG_BLOCKS, CPU_FRAMELOG_PIPE,
    CPU_FRAMELOG_PIPES, CPU_FRAMELOG_DRAW, CPU_FRAMELOG_IMAGE, CPU_FRAMELOG_BUFFER,
    CPU_FRAMELOG_FAULT, CPU_FRAMELOG_READ, CPU_FRAMELOG_MOUSE, CPU_FRAMELOG_KEY,
    CPU_FRAMELOG_AUDIO, CPU_FRAMELOG_USER, CPU_FRAMELOG_SYS, CPU_FRAMELOG_MINOR,
    CPU_FRAMELOG_SUBMIT, CPU_FRAMELOG_WAIT, CPU_FRAMELOG_CORE, CPU_FRAMELOG_KHZ,
    CPU_FRAMELOG_RESTORED, CPU_FRAMELOG_SIGNALS, CPU_FRAMELOG_SIGNAL_NS,
    CPU_FRAMELOG_SPIN, CPU_FRAMELOG_NT, CPU_FRAMELOG_D3D, CPU_FRAMELOG_GUI,
    CPU_FRAMELOG_OTHER, CPU_FRAMELOG_D3D_NS, CPU_FRAMELOG_MISS, CPU_FRAMELOG_MU,
    CPU_FRAMELOG_ENTER, CPU_FRAMELOG_BUSY, CPU_FRAMELOG_RMW,
    CPU_FRAMELOG_ENTER_OTHER, CPU_FRAMELOG_BUSY_OTHER, CPU_FRAMELOG_RMW_OTHER, CPU_FRAMELOG_COUNT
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
typedef struct {
    u64 restored;
    char first[96];
} FlBuild;
extern _Thread_local FlBuild fl_build;
extern _Thread_local u64 fl_local[CPU_FRAMELOG_COUNT];
extern _Thread_local _Atomic u64 fl_signals, fl_signal_ns;
extern _Atomic u64 tap_frames, tap_reads;
static inline bool fl_detail(void) { return atomic_load_explicit(&vg_opt[OPT_CPU_FRAMELOG], memory_order_relaxed) == 2; }
static inline void fl_spin(u64 start) { if (start) fl_local[CPU_FRAMELOG_SPIN] += fl_now() - start; }
extern _Thread_local u64 fl_d3d_start;
int fl_group(const char *dll);
static inline bool fl_begin(int group) {
    fl_local[group]++;
    if (group != CPU_FRAMELOG_D3D || fl_d3d_start) return false;
    fl_d3d_start = fl_now();
    return true;
}
static inline void fl_end(bool outer) {
    if (outer) {
        fl_local[CPU_FRAMELOG_D3D_NS] += fl_now() - fl_d3d_start;
        fl_d3d_start = 0;
    }
}
static inline u64 fl_api(Cpu *c, u64 (*fn)(Cpu *), int group) {
    bool outer = fl_begin(group);
    u64 result = fn(c);
    fl_end(outer);
    return result;
}
enum { FL_ENTER, FL_BUSY, FL_RMW, FL_LOCKS };
typedef struct FlLocks {
    _Atomic u64 n[FL_LOCKS];
    struct FlLocks *next;
} FlLocks;
extern _Thread_local FlLocks *fl_tls;
FlLocks *fl_register(void);
static inline FlLocks *fl_locks(void) { return fl_tls ? fl_tls : fl_register(); }
static inline void fl_inc(int k) {
    _Atomic u64 *v = &fl_locks()->n[k];
    atomic_store_explicit(v, atomic_load_explicit(v, memory_order_relaxed) + 1, memory_order_relaxed);
}
void fl_collect(u64 *v);
void fl_summary(void);
void fl_finish(FILE *out);
void fl_gpu(u64 stamp, u64 ns) __attribute__((weak));
