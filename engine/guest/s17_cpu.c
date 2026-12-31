// Windows and Vigil, both x86 and x64. Build: cl /W4 /WX /O2 /MT s17_cpu.c
// The scalar reference is deliberately outside the timed section.
#include <windows.h>
#include <intrin.h>
#include <immintrin.h>
#include <stdint.h>
#include <stdio.h>

enum { iterations = 1 << 20, samples = 5 };

static __declspec(noinline) unsigned check_controls(void) {
    unsigned errors = 0;
    for (unsigned control = 0; control < 65536; ++control) {
        unsigned start = control & 255, len = control >> 8;
        uint32_t value = 0x80000001u | (control * 0x9e3779b9u);
        uint32_t expected = start < 32 ? value >> start : 0;
        if (len < 32) expected &= (1u << len) - 1;
        if (_bextr_u32(value, start, len) != expected) ++errors;
        // Pass the packed operand directly to check that only bits 0..15 count.
        if (_bextr2_u32(value, control | 0xffff0000u) != expected) ++errors;
#ifdef _M_X64
        uint64_t wide = ((uint64_t)value << 32) | (value ^ 0x55555555u);
        uint64_t expected64 = start < 64 ? wide >> start : 0;
        if (len < 64) expected64 &= (1ull << len) - 1;
        if (_bextr_u64(wide, start, len) != expected64) ++errors;
        if (_bextr2_u64(wide, control | 0xffffffffffff0000ull) != expected64) ++errors;
#endif
    }
    return errors;
}

static __declspec(noinline) uint32_t loop(unsigned seed) {
    uint32_t x = seed;
    for (unsigned i = 0; i < iterations; ++i) {
        // A changing source and control prevent hoisting or vectorization.
        x = (x * 1664525u + 1013904223u) ^ _bextr_u32(x, i & 31, (x >> 26));
    }
    return x;
}

int main(void) {
    static const uint32_t golden[samples] = { 0x68c22acfu, 0xea5d1c65u, 0x9d2b4f88u, 0x57d89196u, 0x37c1af8du };
    volatile uint32_t seed, result;
    int regs[4];
    LARGE_INTEGER hz, begin, end;
    unsigned errors;
    __cpuidex(regs, 7, 0);
    if (!(regs[1] & 8)) { puts("S17_CPU SKIP BMI1"); return 2; }
    if (!QueryPerformanceFrequency(&hz) || hz.QuadPart <= 0) return 3;
    errors = check_controls();
    printf("S17_CPU width=%u controls=65536 errors=%u\n", (unsigned)(8 * sizeof(void *)), errors);
    for (unsigned i = 0; i < samples; ++i) {
        seed = 0x13579bdfu + i;
        if (!QueryPerformanceCounter(&begin)) return 3;
        // Keep the call between both timer reads even under MSVC /O2.
        result = loop(seed);
        if (!QueryPerformanceCounter(&end) || end.QuadPart <= begin.QuadPart) return 3;
        if (result != golden[i]) ++errors;
        printf("S17_CPU sample=%u iterations=%u hash=%08x us=%lld\n", i, iterations,
               result, (end.QuadPart - begin.QuadPart) * 1000000 / hz.QuadPart);
    }
    printf("S17_CPU DONE errors=%u\n", errors);
    return errors != 0;
}
