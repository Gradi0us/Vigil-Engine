// cl /W4 /WX /O2 /MT r32_cpu.c in either x86 or x64 Native Tools.
#include <intrin.h>
#include <stdint.h>
#include <stdio.h>

typedef struct {
    uint64_t input, output;
    unsigned char carry, zero;
} Sample;
typedef void (__fastcall *Probe)(Sample *);

// Capture both flags before any compiler-generated instruction can change them.
// ECX/RCX points to Sample. Load EAX/RAX, scan itself or [ECX/RCX], store
// the entire register (including untouched high bits), then SETC and SETZ.
#pragma section(".r32cpu", read, execute)
#ifdef _M_X64
#define WIDE 0x48,
#else
#define WIDE
#endif
#define PROBE(name, opcode, source, ...) \
    __declspec(allocate(".r32cpu")) static const unsigned char name[] = { \
        WIDE 0x8b, 0x01, __VA_ARGS__ 0x0f, opcode, source, WIDE 0x89, 0x41, 8, \
        0x0f, 0x92, 0x41, 16, 0x0f, 0x94, 0x41, 17, 0xc3 }
#define PAIR(name, opcode, ...) \
    PROBE(name##_reg, opcode, 0xc0, __VA_ARGS__); \
    PROBE(name##_mem, opcode, 0x01, __VA_ARGS__)
PAIR(tz16, 0xbc, 0x66, 0xf3,);
PAIR(lz16, 0xbd, 0x66, 0xf3,);
PAIR(tz32, 0xbc, 0xf3,);
PAIR(lz32, 0xbd, 0xf3,);
#ifdef _M_X64
PAIR(tz64, 0xbc, 0xf3, 0x48,);
PAIR(lz64, 0xbd, 0xf3, 0x48,);
#endif

static unsigned checks, errors;
static void check(uint64_t input, unsigned width, unsigned leading,
                  const unsigned char *reg, const unsigned char *mem) {
    uint64_t mask = UINT64_MAX >> (64 - width);
    uint64_t value = input & mask;
    unsigned count = 0;
    while (count < width && !(value >> (leading ? width - count - 1 : count) & 1)) ++count;
    uint64_t expected = count;
    if (width == 16) expected |= input & ~mask & UINTPTR_MAX;
    for (unsigned m = 0; m < 2; ++m) {
        Sample s = { input, 0, 2, 2 };
        union { const unsigned char *code; Probe run; } probe = { m ? mem : reg };
        probe.run(&s);
        ++checks;
        if (s.output != expected || s.carry != (value == 0) || s.zero != (count == 0)) {
            if (!errors) printf("R32_CPU FAIL %czcnt%u mem=%u input=%llx got=%llx cf=%d zf=%d expected=%llx\n",
                                leading ? 'l' : 't', width, m, input, s.output, s.carry, s.zero, expected);
            ++errors;
        }
    }
}
static void wide(uint64_t input) {
    check(input, 32, 0, tz32_reg, tz32_mem);
    check(input, 32, 1, lz32_reg, lz32_mem);
#ifdef _M_X64
    check(input, 64, 0, tz64_reg, tz64_mem);
    check(input, 64, 1, lz64_reg, lz64_mem);
#endif
}
int main(void) {
    int regs[4];
    __cpuidex(regs, 7, 0);
    int bmi1 = regs[1] & 8;
    __cpuid(regs, (int)0x80000001u);
    if (!bmi1 || !(regs[2] & 32)) { puts("R32_CPU SKIP requires BMI1 and LZCNT"); return 2; }
    for (unsigned i = 0; i < 65536; ++i) {
        uint64_t input = 0xd34dbeef55aa0000ull | i;
        check(input, 16, 0, tz16_reg, tz16_mem);
        check(input, 16, 1, lz16_reg, lz16_mem);
    }
    wide(0);
    wide(UINT64_MAX);
    for (unsigned i = 0; i < 64; ++i) {
        wide(1ull << i);
        wide(~(1ull << i));
    }
    printf("R32_CPU width=%u checks=%u errors=%u\n", (unsigned)(8 * sizeof(void *)), checks, errors);
    return errors != 0;
}
