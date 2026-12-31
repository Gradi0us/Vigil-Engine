#pragma once
#include <stdint.h>
#include <stdatomic.h>

// Monotonic process counters. Unlike the one-second load report they survive
// snapshots from another reader. Never sample from a draw that is already ready.
enum {
    VC_BUILT, VC_NS, VC_FAILURES, VC_HITS, VC_MISSES, VC_REUSED,
    VC_DEMAND, VC_DEMAND_NS, VC_QUEUE_PEAK, VC_THREADS, VC_SPV_NS, VC_FIELDS
};
extern _Atomic uint64_t vigil_compile[VC_FIELDS];
const char *vigil_compile_gpu(void);
static inline void compile_add(int field, uint64_t amount) {
    atomic_fetch_add_explicit(vigil_compile+field, amount, memory_order_relaxed);
}
static inline void compile_peak(int field, uint64_t n) {
    uint64_t old = atomic_load_explicit(vigil_compile+field, memory_order_relaxed);
    while (n > old && !atomic_compare_exchange_weak_explicit(vigil_compile+field, &old, n,
            memory_order_relaxed, memory_order_relaxed)) {}
}
