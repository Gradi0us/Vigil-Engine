// R13 x64 smoke test. Same EXE for both runs, no files, network or drivers.
// Each batch has a fixed reference hash. Compare us_per_batch, not total time.
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

enum { WORDS = 1u << 21, OPS = 1u << 17, LIMIT = 8192 };
static uint32_t *arena;
static volatile uint32_t seed = 123456789u;

static uint32_t step(uint32_t x) {
    x ^= x << 13;
    x ^= x >> 17;
    return x ^ (x << 5);
}

static uint32_t cpu_batch(void) {
    uint32_t x=seed, hash=0;
    for (uint32_t i=0;i<OPS;i++) {
        x=step(x);
        hash=((hash<<7)|(hash>>25)) ^ ((x^i)*0x9e3779b1u);
    }
    return hash;
}

static uint32_t mem_batch(void) {
    uint32_t x=seed, hash=0;
    memset(arena,0,WORDS*sizeof *arena);
    for (uint32_t i=0;i<OPS;i++) {
        x=step(x);
        uint32_t v=(arena[x & (WORDS-1)] += x^i);
        hash=((hash<<7)|(hash>>25)) ^ v;
    }
    return hash;
}

static int measure(const char *name, uint32_t (*batch)(void), uint32_t expected, uint64_t hz) {
    LARGE_INTEGER start,now;
    if (batch()!=expected || !QueryPerformanceCounter(&start)) return 1;
    uint64_t ticks=0;
    unsigned runs=0;
    do {
        if (batch()!=expected || !QueryPerformanceCounter(&now) || now.QuadPart<start.QuadPart)
            return 1;
        runs++;
        ticks=(uint64_t)(now.QuadPart-start.QuadPart);
    } while (ticks<hz*3/4 && runs<LIMIT);
    if (!ticks) return 1;
    printf("R13 %s batches=%u ops_per_batch=%u elapsed_us=%llu us_per_batch=%llu hash=%08x\n",
           name,runs,OPS,(unsigned long long)(ticks*1000000/hz),
           (unsigned long long)(ticks*1000000/hz/runs),expected);
    fflush(stdout);
    return 0;
}

int main(void) {
    LARGE_INTEGER frequency;
    if (!QueryPerformanceFrequency(&frequency) || frequency.QuadPart<=0) return 2;
    arena=VirtualAlloc(NULL,WORDS*sizeof *arena,MEM_COMMIT|MEM_RESERVE,PAGE_READWRITE);
    if (!arena) return 3;
    int failed=measure("cpu",cpu_batch,0xa7e812efu,frequency.QuadPart)
            || measure("mem8MiB",mem_batch,0xf42426c8u,frequency.QuadPart);
    if (!VirtualFree(arena,0,MEM_RELEASE)) failed=1;
    puts(failed ? "R13 FAIL" : "R13 PASS");
    return failed;
}
