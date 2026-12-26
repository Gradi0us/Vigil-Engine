// Đo trên ARM64 thật. Mỗi luồng có vùng ghi riêng.
#define _GNU_SOURCE
#include <pthread.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include "../arm_caps.h"

enum { N = 100000 };
typedef struct { _Alignas(128) _Atomic int word; } Lock;
static Lock locks[2];
static _Alignas(128) unsigned data[2][32][32];
static pthread_barrier_t bar;
static int mode, shared, stores, rcpc, lse;
static uint64_t ns(void) {
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000000000 + t.tv_nsec;
}
static void *run(void *arg) {
    int id = (int)(intptr_t)arg;
    _Atomic int *p = &locks[shared ? 0 : id].word;
    pthread_barrier_wait(&bar);
    uint64_t begin = ns();
    for (unsigned i = 0; i < N; i++) {
        for (int j = 0; j < stores; j++)
            __asm__ volatile("stlr %w0,[%1]" :: "r"(i), "r"(data[id][j]) : "memory");
        if (!mode) continue;
        if (mode == 1 || !lse) {
            int v;
            if (mode == 1) {
                do { v = -1; } while (!atomic_compare_exchange_strong_explicit(p, &v, -2, memory_order_acquire, memory_order_relaxed));
                atomic_exchange_explicit(p, -1, memory_order_release);
            } else {
                do { v = -1; } while (!atomic_compare_exchange_strong(p, &v, -2));
                atomic_exchange(p, -1);
            }
            continue;
        }
        int old;
        do {
            if (mode == 3) {
                __asm__ volatile(".arch_extension rcpc\nldapr %w0,[%1]" : "=r"(old) : "r"(p) : "memory");
                if (old != -1) { __asm__ volatile("dmb ish" ::: "memory"); continue; }
            }
            old = -1;
            __asm__ volatile(".arch_extension lse\ncasal %w0,%w1,[%2]" : "+&r"(old) : "r"(-2), "r"(p) : "memory");
        } while (old != -1);
        if (mode == 4) atomic_store_explicit(p, -1, memory_order_release);
        else __asm__ volatile(".arch_extension lse\nswpal %w1,%w0,[%2]" : "=&r"(old) : "r"(-1), "r"(p) : "memory");
    }
    return (void *)(uintptr_t)(ns() - begin);
}
int main(void) {
    ArmCaps caps = host_caps();
    lse = caps.lse;
    rcpc = lse && caps.rcpc;
    const char *names[] = {"stores", "acq-rel", lse ? "casal-swpal" : "seq-cst", "probe", "casal-stlr"};
    puts("threads,shared,stlr,mode,ns_per_pair");
    for (int config = 0; config < 3; config++) {
        int n = config ? 2 : 1;
        shared = config == 2;
        if (pthread_barrier_init(&bar, NULL, n)) return 1;
        for (stores = 0; stores <= 32; stores++)
            for (mode = 0; mode <= (lse ? 4 : 2); mode++) {
                if (mode == 3 && !rcpc) continue;
                pthread_t t[2];
                locks[0].word = locks[1].word = -1;
                for (int k = 0; k < n; k++)
                    if (pthread_create(&t[k], NULL, run, (void *)(intptr_t)k)) return 1;
                double sum = 0;
                for (int k = 0; k < n; k++) {
                    void *v;
                    if (pthread_join(t[k], &v)) return 1;
                    sum += (double)(uintptr_t)v;
                }
                printf("%d,%d,%d,%s,%.2f\n", n, shared, stores, names[mode], sum / (n * N));
            }
        pthread_barrier_destroy(&bar);
    }
    return 0;
}
