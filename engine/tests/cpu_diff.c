// So interp.c với CPU x86-64 thật: sinh lệnh ngẫu nhiên hợp lệ, chạy cả hai nơi rồi so thanh ghi, bộ nhớ, cờ, XMM, x87.
//
//   gcc -std=gnu11 -O2 -Wall -Wextra -o /tmp/cpu_diff tests/cpu_diff.c interp.c decode.c x87.c -lm && /tmp/cpu_diff
//
//   cpu_diff [số vòng] [hạt giống]          so với CPU thật (chỉ trên x86-64)
//   cpu_diff --x87 [số vòng] [hạt giống]    chỉ thử x87
//   cpu_diff --hash [số vòng] [hạt giống]   chỉ chạy interp rồi in mã băm từng lệnh: chạy trên hai loại máy rồi diff
#include "../vg.h"
#include <math.h>
#include <setjmp.h>
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <sys/syscall.h>
#include <unistd.h>

// ---- phần thay cho run.c ----
bool tso;
static sigjmp_buf trap_jb;
static volatile int trap_on, died, natives;
static char die_msg[256];
_Noreturn void die(const char *fmt, ...) {
    va_list ap; va_start(ap, fmt); vsnprintf(die_msg, sizeof die_msg, fmt, ap); va_end(ap);
    died++;
    if (trap_on) siglongjmp(trap_jb, 2);
    printf("die: %s\n", die_msg); exit(1);
}
void native_call(Cpu *c, u32 index) { natives = (int)index; c->rip += 5; }

// ---- vùng nhớ cố định, dưới 2 GB để thử được cả địa chỉ 32 bit và RIP ----
#define CODE 0x20000000ull   // lệnh cần thử, hai bệ đáp
#define CELL 0x20001000ull   // ô ghi nơi đáp, địa chỉ lối ra
#define AREA 0x30000000ull
#define WIN (AREA + 0x4000)  // khung nhớ được so
#define WINSZ 1024
#define GSBASE 0x1230ull
#define INSN (CODE + 0x100)
static u64 fsbase = 0x5000;

typedef struct { u64 r[16], flags, code, host_rsp, pad; u8 fx[512]; V128 ymm[32]; } Native; // ymm: xen kẽ nửa thấp, nửa cao
Native nc __attribute__((aligned(64)));
_Static_assert(offsetof(Native, flags) == 128 && offsetof(Native, code) == 136 && offsetof(Native, host_rsp) == 144 && offsetof(Native, fx) == 160 && offsetof(Native, ymm) == 672, "khớp với đoạn asm");
_Static_assert(sizeof(Native) % 16 == 0, "");
static bool hash_mode;
bool has_avx; // đoạn asm đọc

#ifdef __x86_64__
void native_run(void);
void native_exit(void);
#define EACH_REG(op) op(rax,0) op(rcx,8) op(rdx,16) op(rbx,24) op(rbp,40) op(rsi,48) op(rdi,56) op(r8,64) op(r9,72) op(r10,80) op(r11,88) op(r12,96) op(r13,104) op(r14,112) op(r15,120) op(rsp,32)
#define LOADR(r, o) "mov nc+" #o "(%rip), %" #r "\n"
#define EACH_YMM(op) op(0,672) op(1,704) op(2,736) op(3,768) op(4,800) op(5,832) op(6,864) op(7,896) op(8,928) op(9,960) op(10,992) op(11,1024) op(12,1056) op(13,1088) op(14,1120) op(15,1152)
#define LOADY(r, o) "vmovdqu nc+" #o "(%rip), %ymm" #r "\n"
#define SAVEY(r, o) "vmovdqu %ymm" #r ", nc+" #o "(%rip)\n"
#define SAVER(r, o) "mov %" #r ", nc+" #o "(%rip)\n"
__asm__(".text\n.globl native_run\nnative_run:\n"
        "push %rbx\npush %rbp\npush %r12\npush %r13\npush %r14\npush %r15\nsub $8, %rsp\n"
        "mov %rsp, nc+144(%rip)\nfxrstor64 nc+160(%rip)\ncmpb $0, has_avx(%rip)\nje 1f\n"
        EACH_YMM(LOADY)
        "1: push nc+128(%rip)\npopfq\n"
        EACH_REG(LOADR)
        "jmp *nc+136(%rip)\n"
        ".globl native_exit\nnative_exit:\n"
        EACH_REG(SAVER)
        "mov nc+144(%rip), %rsp\npushfq\npop nc+128(%rip)\ncld\nfxsave64 nc+160(%rip)\ncmpb $0, has_avx(%rip)\nje 1f\n"
        EACH_YMM(SAVEY)
        "vzeroupper\n1: fninit\nldmxcsr def_mxcsr(%rip)\n"
        "add $8, %rsp\npop %r15\npop %r14\npop %r13\npop %r12\npop %rbp\npop %rbx\nret\n"
        ".section .rodata\n.align 4\ndef_mxcsr: .long 0x1f80\n.text\n");
#endif

// ---- số ngẫu nhiên và giá trị hay gây lỗi ----
static u64 seed = 1;
static u64 rnd(void) { u64 z = (seed += 0x9e3779b97f4a7c15ull); z = (z ^ z >> 30) * 0xbf58476d1ce4e5b9ull; z = (z ^ z >> 27) * 0x94d049bb133111ebull; return z ^ z >> 31; }
static int below(int n) { return (int)(rnd() % (u64)n); }
static bool chance(int pct) { return below(100) < pct; }

static u64 rnd_int(void) {
    static const u64 t[] = { 0, 1, 2, 3, 7, 8, 15, 16, 31, 32, 63, 64, 0x7f, 0x80, 0xff, 0x100, 0x7fff, 0x8000, 0xffff, 0x10000, 0x7fffffff, 0x80000000, 0xffffffff, 0x100000000,
                             0x7fffffffffffffff, 0x8000000000000000, 0xffffffffffffffff, 0xfffffffffffffffe, 0xffffffff80000000, 0xffffffff7fffffff, 0x0101010101010101, 0x8080808080808080 };
    switch (below(6)) {
    case 0: case 1: return t[below(sizeof t / sizeof *t)];
    case 2: return rnd() >> below(64);
    case 3: return (u64)((i64)rnd() >> below(64));
    default: return rnd();
    }
}
static u32 rnd_f32(void) {
    static const u32 t[] = { 0, 0x80000000, 0x3f800000, 0xbf800000, 0x7f800000, 0xff800000, 0x7fc00000, 0xffc00000, 0x7f800001, 0xff812345, 0x7fc12345, 1, 0x80000001, 0x7fffff, 0x800000, 0x807fffff,
                             0x7f7fffff, 0xff7fffff, 0x3f000000, 0xbf000000, 0x3fc00000, 0x40200000, 0xc0200000, 0x4f000000, 0xcf000000, 0x4effffff, 0x4f800000, 0x5f000000, 0xdf000000, 0x5effffff, 0x4b000000, 0x4affffff, 0x3effffff, 0x3f000001 };
    switch (below(5)) {
    case 0: case 1: return t[below(sizeof t / sizeof *t)];
    case 2: return (u32)rnd();
    default: return (u32)(rnd() & 0x807fffff) | (u32)(127 - 8 + below(40)) << 23;
    }
}
static u64 rnd_f64(void) {
    static const u64 t[] = { 0, 1ull << 63, 0x3ff0000000000000, 0xbff0000000000000, 0x7ff0000000000000, 0xfff0000000000000, 0x7ff8000000000000, 0xfff8000000000000, 0x7ff0000000000001, 0xfff0123456789abc, 0x7ff8123456789abc,
                             1, 0x8000000000000001, 0xfffffffffffff, 0x10000000000000, 0x7fefffffffffffff, 0xffefffffffffffff, 0x3fe0000000000000, 0xbfe0000000000000, 0x3ff8000000000000, 0x4004000000000000, 0xc004000000000000,
                             0x41e0000000000000, 0xc1e0000000000000, 0x41dfffffffc00000, 0x41dfffffffe00000, 0xc1e0000000100000, 0xc1e0000000200000, 0x43e0000000000000, 0xc3e0000000000000, 0x43dfffffffffffff, 0x47efffffe0000000, 0x47effffff0000000, 0x36a0000000000000, 0x3690000000000000, 0x380fffffe0000000, 0x3fdfffffffffffff };
    switch (below(6)) {
    case 0: case 1: return t[below(sizeof t / sizeof *t)];
    case 2: return rnd();
    case 3: return (rnd() & 0x800fffffffffffff) | (u64)(1023 - 160 + below(320)) << 52; // quanh khoảng của float
    default: return (rnd() & 0x800fffffffffffff) | (u64)(1023 - 8 + below(75)) << 52;
    }
}
typedef struct { u64 m; u16 se; } F80;
static F80 rnd_f80(void) {
    static const F80 t[] = { { 0, 0 }, { 0, 0x8000 }, { 1ull << 63, 0x3fff }, { 1ull << 63, 0xbfff }, { 1ull << 63, 0x7fff }, { 1ull << 63, 0xffff }, { 0xc000000000000000, 0x7fff }, { 0xc000000000000000, 0xffff },
                             { 0xa000000000000001, 0x7fff }, { 0xc000000012345678, 0xffff }, { 1, 0 }, { 0x7fffffffffffffff, 0x8000 }, { 1ull << 63, 1 }, { ~0ull, 0x7ffe }, { ~0ull, 0xfffe }, { 1ull << 63, 0x3ffe }, { 0xc000000000000000, 0x3fff },
                             { 0xa000000000000000, 0x4000 }, { 0xa000000000000000, 0xc000 }, { ~0ull, 0x3ffe }, { 1ull << 63, 0x403e }, { 1ull << 63, 0xc03e }, { ~0ull, 0x403d }, { 0xfffffffffffffc00, 0x43fe }, { 0xffffffffffffff00, 0x407e } };
    F80 f;
    switch (below(6)) {
    case 0: case 1: return t[below(sizeof t / sizeof *t)];
    case 2: { i64 v = (i64)rnd_int(); if (!v) return t[0]; u64 m = v < 0 ? -(u64)v : (u64)v; int z = __builtin_clzll(m); f.m = m << z; f.se = (v < 0) << 15 | (16383 + 63 - z); return f; }
    case 3: f.m = rnd() | 1ull << 63; f.se = (rnd() & 0x8000) | (1 + below(0x7ffe)); return f;
    case 4: f.m = (rnd() & ~0ull << below(64)) | 1ull << 63; f.se = (rnd() & 0x8000) | (16383 - 4 + below(72)); return f;
    default: f.m = rnd() | 1ull << 63; f.se = (rnd() & 0x8000) | (16383 - 20 + below(40)); return f;
    }
}
static V128 rnd_v(int op) {
    V128 v;
    if (op >= O_V_PCMPESTRM && op <= O_V_PCMPISTRI) { // chữ cái ít, có số 0, để các phép so chuỗi có cái mà khớp
        if (chance(50)) for (int k = 0; k < 16; k++) v.b[k] = chance(8) ? 0 : 'a' + below(4) + (chance(5) ? 0x80 : 0);
        else for (int k = 0; k < 8; k++) v.w[k] = chance(10) ? 0 : 'a' + below(3) + (chance(5) ? 0x8000 : 0);
        return v;
    }
    int kind = below(4);
    if (kind == 0) for (int k = 0; k < 4; k++) v.d[k] = rnd_f32();
    else if (kind == 1) for (int k = 0; k < 2; k++) v.q[k] = rnd_f64();
    else if (kind == 2) for (int k = 0; k < 2; k++) v.q[k] = rnd_int();
    else for (int k = 0; k < 8; k++) v.w[k] = (u16)rnd_int();
    return v;
}

// ---- bảng cách viết lệnh ----
enum { B = 1, V = 2, W = 4, MO = 8, RO = 16, LK = 32, PLUS = 64, NOMOD = 128, A16 = 256, STK = 512, REP = 1024, D64 = 2048 };
// B cỡ byte, V cỡ 16/32/64, W chỉ 32/64, MO/RO chỉ bộ nhớ/thanh ghi, LK cho phép lock, PLUS số thanh ghi nằm trong mã lệnh,
// A16 bộ nhớ phải thẳng hàng 16, STK dùng ngăn xếp, D64 cỡ mặc định 64 (66 thành 16)
enum { IZ = 8, IOS = 9, REL8 = 10, REL32 = 11, MOFF = 12, ENT = 13 };
typedef struct { u16 op; u8 map, pfx, opc; i8 dig; u8 imm; u16 fl; u8 vex, L, W, nds; } Enc; // vex: 1 VEX thường, 2 gather
static Enc enc[3200];
static int encs;
static void e(int op, int map, int pfx, int opc, int dig, int imm, int fl) { if (encs == 3200) die("bảng lệnh đầy"); enc[encs++] = (Enc){ op, map, pfx, opc, dig, imm, fl, 0, 0, 0, 0 }; }

static void make_table(void) {
    for (int g = 0; g < 8; g++) {
        int op = O_ADD + g, lk = g == 7 ? 0 : LK;
        e(op, 0, 0, g * 8, -1, 0, B | lk); e(op, 0, 0, g * 8 + 1, -1, 0, V | lk); e(op, 0, 0, g * 8 + 2, -1, 0, B); e(op, 0, 0, g * 8 + 3, -1, 0, V);
        e(op, 0, 0, g * 8 + 4, -1, 1, B | NOMOD); e(op, 0, 0, g * 8 + 5, -1, IZ, V | NOMOD);
        e(op, 0, 0, 0x80, g, 1, B | lk); e(op, 0, 0, 0x81, g, IZ, V | lk); e(op, 0, 0, 0x83, g, 1, V | lk);
        e(O_ROL + g, 0, 0, 0xc0, g, 1, B); e(O_ROL + g, 0, 0, 0xc1, g, 1, V); e(O_ROL + g, 0, 0, 0xd0, g, 0, B); e(O_ROL + g, 0, 0, 0xd1, g, 0, V); e(O_ROL + g, 0, 0, 0xd2, g, 0, B); e(O_ROL + g, 0, 0, 0xd3, g, 0, V);
    }
    e(O_TEST, 0, 0, 0x84, -1, 0, B); e(O_TEST, 0, 0, 0x85, -1, 0, V); e(O_TEST, 0, 0, 0xa8, -1, 1, B | NOMOD); e(O_TEST, 0, 0, 0xa9, -1, IZ, V | NOMOD); e(O_TEST, 0, 0, 0xf6, 0, 1, B); e(O_TEST, 0, 0, 0xf7, 0, IZ, V);
    e(O_XCHG, 0, 0, 0x86, -1, 0, B); e(O_XCHG, 0, 0, 0x87, -1, 0, V); e(O_XCHG, 0, 0, 0x90, -1, 0, V | PLUS);
    e(O_MOV, 0, 0, 0x88, -1, 0, B); e(O_MOV, 0, 0, 0x89, -1, 0, V); e(O_MOV, 0, 0, 0x8a, -1, 0, B); e(O_MOV, 0, 0, 0x8b, -1, 0, V); e(O_MOV, 0, 0, 0xc6, 0, 1, B); e(O_MOV, 0, 0, 0xc7, 0, IZ, V);
    e(O_MOV, 0, 0, 0xb0, -1, 1, B | PLUS); e(O_MOV, 0, 0, 0xb8, -1, IOS, V | PLUS);
    e(O_MOV, 0, 0, 0xa0, -1, MOFF, B | NOMOD); e(O_MOV, 0, 0, 0xa1, -1, MOFF, V | NOMOD); e(O_MOV, 0, 0, 0xa2, -1, MOFF, B | NOMOD); e(O_MOV, 0, 0, 0xa3, -1, MOFF, V | NOMOD);
    e(O_LEA, 0, 0, 0x8d, -1, 0, V | MO); e(O_MOVSX, 0, 0, 0x63, -1, 0, V);
    e(O_INC, 0, 0, 0xfe, 0, 0, B | LK); e(O_INC, 0, 0, 0xff, 0, 0, V | LK); e(O_DEC, 0, 0, 0xfe, 1, 0, B | LK); e(O_DEC, 0, 0, 0xff, 1, 0, V | LK);
    for (int g = 2; g < 8; g++) { static const u16 t[8] = { 0, 0, O_NOT, O_NEG, O_MUL, O_IMUL, O_DIV, O_IDIV }; e(t[g], 0, 0, 0xf6, g, 0, B | (g < 4 ? LK : 0)); e(t[g], 0, 0, 0xf7, g, 0, V | (g < 4 ? LK : 0)); }
    e(O_IMUL2, 1, 0, 0xaf, -1, 0, V); e(O_IMUL3, 0, 0, 0x69, -1, IZ, V); e(O_IMUL3, 0, 0, 0x6b, -1, 1, V);
    e(O_SHLD, 1, 0, 0xa4, -1, 1, V); e(O_SHLD, 1, 0, 0xa5, -1, 0, V); e(O_SHRD, 1, 0, 0xac, -1, 1, V); e(O_SHRD, 1, 0, 0xad, -1, 0, V);
    for (int k = 0; k < 4; k++) { e(O_BT + k, 1, 0, 0xa3 + 8 * k, -1, 0, V | (k ? LK : 0)); e(O_BT + k, 1, 0, 0xba, 4 + k, 1, V | (k ? LK : 0)); }
    e(O_BSF, 1, 0, 0xbc, -1, 0, V); e(O_BSR, 1, 0, 0xbd, -1, 0, V); e(O_TZCNT, 1, 0xf3, 0xbc, -1, 0, V); e(O_LZCNT, 1, 0xf3, 0xbd, -1, 0, V); e(O_POPCNT, 1, 0xf3, 0xb8, -1, 0, V);
    e(O_BSWAP, 1, 0, 0xc8, -1, 0, W | PLUS); e(O_MOVBE, 2, 0, 0xf0, -1, 0, V | MO); e(O_MOVBE, 2, 0, 0xf1, -1, 0, V | MO); e(O_CRC32, 2, 0xf2, 0xf0, -1, 0, B | W); e(O_CRC32, 2, 0xf2, 0xf1, -1, 0, V);
    e(O_MOVZX, 1, 0, 0xb6, -1, 0, V | B); e(O_MOVZX, 1, 0, 0xb7, -1, 0, V); e(O_MOVSX, 1, 0, 0xbe, -1, 0, V | B); e(O_MOVSX, 1, 0, 0xbf, -1, 0, V);
    e(O_CBW, 0, 0, 0x98, -1, 0, V | NOMOD); e(O_CWD, 0, 0, 0x99, -1, 0, V | NOMOD);
    e(O_PUSH, 0, 0, 0x50, -1, 0, D64 | PLUS | STK); e(O_PUSH, 0, 0, 0xff, 6, 0, D64 | STK); e(O_PUSH, 0, 0, 0x68, -1, IZ, D64 | NOMOD | STK); e(O_PUSH, 0, 0, 0x6a, -1, 1, D64 | NOMOD | STK);
    e(O_POP, 0, 0, 0x58, -1, 0, D64 | PLUS | STK); e(O_POP, 0, 0, 0x8f, 0, 0, D64 | STK); e(O_PUSHF, 0, 0, 0x9c, -1, 0, D64 | NOMOD | STK); e(O_POPF, 0, 0, 0x9d, -1, 0, D64 | NOMOD | STK);
    e(O_LAHF, 0, 0, 0x9f, -1, 0, NOMOD); e(O_SAHF, 0, 0, 0x9e, -1, 0, NOMOD); e(O_LEAVE, 0, 0, 0xc9, -1, 0, D64 | NOMOD | STK); e(O_ENTER, 0, 0, 0xc8, -1, ENT, D64 | NOMOD | STK);
    e(O_RETF, 0, 0, 0xcb, -1, 0, W | NOMOD | STK); e(O_RETF, 0, 0, 0xca, -1, 2, W | NOMOD | STK); e(O_RETF, 0, 0, 0xcf, -1, 0, W | NOMOD | STK);
    e(O_ADCX, 2, 0x66, 0xf6, -1, 0, W); e(O_ADOX, 2, 0xf3, 0xf6, -1, 0, W); e(O_NOP, 1, 0xf3, 0x1e, 1, 0, RO | W); e(O_NOP, 1, 0x66, 0xae, 7, 0, MO); e(O_NOP, 1, 0x66, 0xae, 6, 0, MO);
    e(O_JMP, 0, 0, 0xeb, -1, REL8, NOMOD); e(O_JMP, 0, 0, 0xe9, -1, REL32, NOMOD); e(O_JMP, 0, 0, 0xff, 4, 0, 0); e(O_CALL, 0, 0, 0xe8, -1, REL32, NOMOD | STK); e(O_CALL, 0, 0, 0xff, 2, 0, STK);
    e(O_RET, 0, 0, 0xc3, -1, 0, NOMOD | STK); e(O_RET, 0, 0, 0xc2, -1, 2, NOMOD | STK);
    for (int k = 0; k < 16; k++) { e(O_JCC, 0, 0, 0x70 + k, -1, REL8, NOMOD); e(O_JCC, 1, 0, 0x80 + k, -1, REL32, NOMOD); e(O_SETCC, 1, 0, 0x90 + k, 0, 0, B); e(O_CMOV, 1, 0, 0x40 + k, -1, 0, V); }
    e(O_LOOPNE, 0, 0, 0xe0, -1, REL8, NOMOD); e(O_LOOPE, 0, 0, 0xe1, -1, REL8, NOMOD); e(O_LOOP, 0, 0, 0xe2, -1, REL8, NOMOD); e(O_JRCXZ, 0, 0, 0xe3, -1, REL8, NOMOD);
    e(O_CMPXCHG, 1, 0, 0xb0, -1, 0, B | LK); e(O_CMPXCHG, 1, 0, 0xb1, -1, 0, V | LK); e(O_XADD, 1, 0, 0xc0, -1, 0, B | LK); e(O_XADD, 1, 0, 0xc1, -1, 0, V | LK); e(O_CMPXCHG16, 1, 0, 0xc7, 1, 0, W | MO | LK | A16);
    for (int k = 0; k < 2; k++) {
        int f = NOMOD | REP | (k ? V : B);
        e(O_MOVS, 0, 0, 0xa4 + k, -1, 0, f); e(O_CMPS, 0, 0, 0xa6 + k, -1, 0, f); e(O_STOS, 0, 0, 0xaa + k, -1, 0, f); e(O_LODS, 0, 0, 0xac + k, -1, 0, f); e(O_SCAS, 0, 0, 0xae + k, -1, 0, f);
    }
    e(O_NOP, 0, 0, 0x90, -1, 0, NOMOD); e(O_NOP, 0, 0xf3, 0x90, -1, 0, NOMOD); e(O_NOP, 1, 0, 0x1f, 0, 0, V); e(O_NOP, 1, 0xf3, 0x1e, 7, 0, RO); e(O_NOP, 1, 0, 0x18, 1, 0, MO); e(O_NOP, 1, 0, 0x0d, 1, 0, MO); e(O_NOP, 0, 0, 0x9b, -1, 0, NOMOD); e(O_NOP, 1, 0, 0xae, 7, 0, MO); e(O_MOV, 1, 0, 0xc3, -1, 0, W | MO);
    e(O_CLD, 0, 0, 0xfc, -1, 0, NOMOD); e(O_STD, 0, 0, 0xfd, -1, 0, NOMOD); e(O_CLC, 0, 0, 0xf8, -1, 0, NOMOD); e(O_STC, 0, 0, 0xf9, -1, 0, NOMOD); e(O_CMC, 0, 0, 0xf5, -1, 0, NOMOD); e(O_XLAT, 0, 0, 0xd7, -1, 0, NOMOD);
    for (int g = 5; g < 8; g++) e(O_FENCE, 1, 0, 0xae, g, 0, RO);
    e(O_LDMXCSR, 1, 0, 0xae, 2, 0, MO); e(O_STMXCSR, 1, 0, 0xae, 3, 0, MO); e(O_FXSAVE, 1, 0, 0xae, 0, 0, MO | A16 | W); e(O_FXRSTOR, 1, 0, 0xae, 1, 0, MO | A16 | W);
#define S(n, p, o) e(O_V_##n, 1, p, o, -1, 0, A16);
#define U(n, p, o) e(O_V_##n, 1, p, o, -1, 0, 0);
#define SI(n, p, o) e(O_V_##n, 1, p, o, -1, 1, A16);
    U(MOV,0,0x10) U(MOV,0x66,0x10) U(MOVSS,0xf3,0x10) U(MOVSD,0xf2,0x10) U(MOV,0,0x11) U(MOV,0x66,0x11) U(MOVSS,0xf3,0x11) U(MOVSD,0xf2,0x11)
    U(LOADL,0,0x12) e(O_V_LOADL,1,0x66,0x12,-1,0,MO); S(MOVSLDUP,0xf3,0x12) U(MOVDDUP,0xf2,0x12) e(O_V_STOREL,1,0,0x13,-1,0,MO); e(O_V_STOREL,1,0x66,0x13,-1,0,MO);
    S(UNPCKLPS,0,0x14) S(UNPCKLQ,0x66,0x14) S(UNPCKHPS,0,0x15) S(UNPCKHQ,0x66,0x15) U(LOADH,0,0x16) e(O_V_LOADH,1,0x66,0x16,-1,0,MO); S(MOVSHDUP,0xf3,0x16) e(O_V_STOREH,1,0,0x17,-1,0,MO); e(O_V_STOREH,1,0x66,0x17,-1,0,MO);
    S(MOV,0,0x28) S(MOV,0x66,0x28) S(MOV,0,0x29) S(MOV,0x66,0x29) e(O_V_SI2SS,1,0xf3,0x2a,-1,0,W); e(O_V_SI2SD,1,0xf2,0x2a,-1,0,W); e(O_V_MOV,1,0,0x2b,-1,0,MO|A16); e(O_V_MOV,1,0x66,0x2b,-1,0,MO|A16);
    e(O_V_TSS2SI,1,0xf3,0x2c,-1,0,W); e(O_V_TSD2SI,1,0xf2,0x2c,-1,0,W); e(O_V_SS2SI,1,0xf3,0x2d,-1,0,W); e(O_V_SD2SI,1,0xf2,0x2d,-1,0,W); U(COMISS,0,0x2e) U(COMISD,0x66,0x2e) U(COMISS,0,0x2f) U(COMISD,0x66,0x2f)
    e(O_V_MOVMSKPS,1,0,0x50,-1,0,RO); e(O_V_MOVMSKPD,1,0x66,0x50,-1,0,RO); S(RSQRTPS,0,0x52) U(RSQRTSS,0xf3,0x52) S(RCPPS,0,0x53) U(RCPSS,0xf3,0x53)
    S(AND,0,0x54) S(AND,0x66,0x54) S(ANDN,0,0x55) S(ANDN,0x66,0x55) S(OR,0,0x56) S(OR,0x66,0x56) S(XOR,0,0x57) S(XOR,0x66,0x57)
#define F4(n, o) S(n##PS,0,o) S(n##PD,0x66,o) U(n##SS,0xf3,o) U(n##SD,0xf2,o)
    F4(SQRT,0x51) F4(ADD,0x58) F4(MUL,0x59) F4(SUB,0x5c) F4(MIN,0x5d) F4(DIV,0x5e) F4(MAX,0x5f)
    U(PS2PD,0,0x5a) S(PD2PS,0x66,0x5a) U(SS2SD,0xf3,0x5a) U(SD2SS,0xf2,0x5a) S(DQ2PS,0,0x5b) S(PS2DQ,0x66,0x5b) S(TPS2DQ,0xf3,0x5b)
    S(PUNPCKLBW,0x66,0x60) S(PUNPCKLWD,0x66,0x61) S(UNPCKLPS,0x66,0x62) S(PACKSSWB,0x66,0x63) S(PCMPGTB,0x66,0x64) S(PCMPGTW,0x66,0x65) S(PCMPGTD,0x66,0x66) S(PACKUSWB,0x66,0x67)
    S(PUNPCKHBW,0x66,0x68) S(PUNPCKHWD,0x66,0x69) S(UNPCKHPS,0x66,0x6a) S(PACKSSDW,0x66,0x6b) S(UNPCKLQ,0x66,0x6c) S(UNPCKHQ,0x66,0x6d) e(O_V_MOVD,1,0x66,0x6e,-1,0,W); S(MOV,0x66,0x6f) U(MOV,0xf3,0x6f)
    SI(PSHUFD,0x66,0x70) SI(PSHUFHW,0xf3,0x70) SI(PSHUFLW,0xf2,0x70)
#define SH(n, o, g) e(O_V_##n, 1, 0x66, o, g, 1, RO);
    SH(PSRLW,0x71,2) SH(PSRAW,0x71,4) SH(PSLLW,0x71,6) SH(PSRLD,0x72,2) SH(PSRAD,0x72,4) SH(PSLLD,0x72,6) SH(PSRLQ,0x73,2) SH(PSRLDQ,0x73,3) SH(PSLLQ,0x73,6) SH(PSLLDQ,0x73,7)
    S(PCMPEQB,0x66,0x74) S(PCMPEQW,0x66,0x75) S(PCMPEQD,0x66,0x76) S(HADDPD,0x66,0x7c) S(HADDPS,0xf2,0x7c) S(HSUBPD,0x66,0x7d) S(HSUBPS,0xf2,0x7d) e(O_V_MOVD,1,0x66,0x7e,-1,0,W); U(MOVQ,0xf3,0x7e) S(MOV,0x66,0x7f) U(MOV,0xf3,0x7f)
    SI(CMPPS,0,0xc2) SI(CMPPD,0x66,0xc2) SI(CMPSS,0xf3,0xc2) SI(CMPSD,0xf2,0xc2) SI(PINSRW,0x66,0xc4) e(O_V_PEXTRW,1,0x66,0xc5,-1,1,RO); SI(SHUFPS,0,0xc6) SI(SHUFPD,0x66,0xc6)
    S(ADDSUBPD,0x66,0xd0) S(ADDSUBPS,0xf2,0xd0) S(PSRLW,0x66,0xd1) S(PSRLD,0x66,0xd2) S(PSRLQ,0x66,0xd3) S(PADDQ,0x66,0xd4) S(PMULLW,0x66,0xd5) U(MOVQ,0x66,0xd6) e(O_V_PMOVMSKB,1,0x66,0xd7,-1,0,RO);
    S(PSUBUSB,0x66,0xd8) S(PSUBUSW,0x66,0xd9) S(PMINUB,0x66,0xda) S(AND,0x66,0xdb) S(PADDUSB,0x66,0xdc) S(PADDUSW,0x66,0xdd) S(PMAXUB,0x66,0xde) S(ANDN,0x66,0xdf)
    S(PAVGB,0x66,0xe0) S(PSRAW,0x66,0xe1) S(PSRAD,0x66,0xe2) S(PAVGW,0x66,0xe3) S(PMULHUW,0x66,0xe4) S(PMULHW,0x66,0xe5) S(TPD2DQ,0x66,0xe6) U(DQ2PD,0xf3,0xe6) S(PD2DQ,0xf2,0xe6) e(O_V_MOV,1,0x66,0xe7,-1,0,MO|A16);
    S(PSUBSB,0x66,0xe8) S(PSUBSW,0x66,0xe9) S(PMINSW,0x66,0xea) S(OR,0x66,0xeb) S(PADDSB,0x66,0xec) S(PADDSW,0x66,0xed) S(PMAXSW,0x66,0xee) S(XOR,0x66,0xef)
    e(O_V_MOV,1,0xf2,0xf0,-1,0,MO); S(PSLLW,0x66,0xf1) S(PSLLD,0x66,0xf2) S(PSLLQ,0x66,0xf3) S(PMULUDQ,0x66,0xf4) S(PMADDWD,0x66,0xf5) S(PSADBW,0x66,0xf6) e(O_V_MASKMOV,1,0x66,0xf7,-1,0,RO);
    S(PSUBB,0x66,0xf8) S(PSUBW,0x66,0xf9) S(PSUBD,0x66,0xfa) S(PSUBQ,0x66,0xfb) S(PADDB,0x66,0xfc) S(PADDW,0x66,0xfd) S(PADDD,0x66,0xfe)
#define X8(n, o) e(O_V_##n, 2, 0x66, o, -1, 0, A16);
    X8(PSHUFB,0) X8(PHADDW,1) X8(PHADDD,2) X8(PHADDSW,3) X8(PMADDUBSW,4) X8(PHSUBW,5) X8(PHSUBD,6) X8(PHSUBSW,7) X8(PSIGNB,8) X8(PSIGNW,9) X8(PSIGND,10) X8(PMULHRSW,11)
    X8(PBLENDVB,0x10) X8(BLENDVPS,0x14) X8(BLENDVPD,0x15) X8(PTEST,0x17) X8(PABSB,0x1c) X8(PABSW,0x1d) X8(PABSD,0x1e)
    X8(PMOVSXBW,0x20) X8(PMOVSXBD,0x21) X8(PMOVSXBQ,0x22) X8(PMOVSXWD,0x23) X8(PMOVSXWQ,0x24) X8(PMOVSXDQ,0x25) X8(PMULDQ,0x28) X8(PCMPEQQ,0x29) e(O_V_MOV,2,0x66,0x2a,-1,0,A16|MO); X8(PACKUSDW,0x2b)
    X8(PMOVZXBW,0x30) X8(PMOVZXBD,0x31) X8(PMOVZXBQ,0x32) X8(PMOVZXWD,0x33) X8(PMOVZXWQ,0x34) X8(PMOVZXDQ,0x35) X8(PCMPGTQ,0x37)
    X8(PMINSB,0x38) X8(PMINSD,0x39) X8(PMINUW,0x3a) X8(PMINUD,0x3b) X8(PMAXSB,0x3c) X8(PMAXSD,0x3d) X8(PMAXUW,0x3e) X8(PMAXUD,0x3f) X8(PMULLD,0x40) X8(PHMINPOSUW,0x41)
#define X3(n, o, f) e(O_V_##n, 3, 0x66, o, -1, 1, f);
    X3(ROUNDPS,8,A16) X3(ROUNDPD,9,A16) X3(ROUNDSS,10,0) X3(ROUNDSD,11,0) X3(BLENDPS,12,A16) X3(BLENDPD,13,A16) X3(PBLENDW,14,A16) X3(PALIGNR,15,A16)
    X3(PEXTRB,0x14,0) X3(PEXTRW,0x15,0) X3(PEXTRD,0x16,W) X3(EXTRACTPS,0x17,0) X3(PINSRB,0x20,0) X3(INSERTPS,0x21,0) X3(PINSRD,0x22,W) X3(DPPS,0x40,A16) X3(DPPD,0x41,A16) X3(MPSADBW,0x42,A16)
    X3(PCMPESTRM,0x60,W) X3(PCMPESTRI,0x61,W) X3(PCMPISTRM,0x62,0) X3(PCMPISTRI,0x63,0)
    X8(AESIMC,0xdb) X8(AESENC,0xdc) X8(AESENCLAST,0xdd) X8(AESDEC,0xde) X8(AESDECLAST,0xdf) X3(AESKEYGEN,0xdf,A16) X3(PCLMULQDQ,0x44,A16)
#define X9(n, o) e(O_V_##n, 2, 0, o, -1, 0, A16);
    X9(SHA1NEXTE,0xc8) X9(SHA1MSG1,0xc9) X9(SHA1MSG2,0xca) X9(SHA256RNDS2,0xcb) X9(SHA256MSG1,0xcc) X9(SHA256MSG2,0xcd) e(O_V_SHA1RNDS4,3,0,0xcc,-1,1,A16);
    // MMX: hỏi decode xem byte nào là lệnh, dạng nào hợp lệ
    static const u8 mmx_pfx[4] = { 0, 0x66, 0xf3, 0xf2 };
    for (int k = 0; k < 3 * 4 * 256; k++) {
        int map = k / 1024 + 1, pp = k / 256 % 4, opc = k % 256;
        if (map == 1 && (opc == 0x38 || opc == 0x3a)) continue; // hai byte này mở bảng kế
        bool group = map == 1 && opc >= 0x71 && opc <= 0x73;
        for (int g = 0; g < (group ? 8 : 1); g++) {
            Insn i[2]; bool ok[2];
            for (int t = 0; t < 2; t++) {
                u8 b[16] = { 0 }; int n = 0;
                if (pp) b[n++] = mmx_pfx[pp];
                b[n++] = 0x0f; if (map > 1) b[n++] = map == 2 ? 0x38 : 0x3a;
                b[n++] = (u8)opc; b[n++] = (u8)((t ? 0xc1 : 0x01) | g << 3);
                ok[t] = decode(b, 0, &i[t]) && i[t].op == O_MMX;
                if (ok[t]) i[t].len -= n;
            }
            if (!ok[0] && !ok[1]) continue;
            bool wide = map == 1 && !pp && (opc == 0x6e || opc == 0x7e);
            e(O_MMX, map, mmx_pfx[pp], opc, group ? g : -1, i[ok[1]].len > 0, (!ok[0] ? RO : !ok[1] ? MO : 0) | (wide ? W : 0) | (opc == 0x2c || opc == 0x2d ? A16 : 0));
        }
    }
    e(O_EMMS, 1, 0, 0x77, -1, 0, NOMOD);
    if (!has_avx) return;
    // Mọi lệnh VEX mà decode nhận: thử từng tổ hợp bảng mã, tiền tố, W, L rồi xem nó cần những toán hạng nào
    for (int k = 0; k < 3 * 4 * 256 * 4; k++) {
        int map = k / 4096 + 1, pp = k / 1024 % 4, opc = k / 4 % 256, W1 = k & 1, L = k >> 1 & 1;
        bool group = (map == 1 && opc >= 0x71 && opc <= 0x73) || (map == 1 && opc == 0xae) || (map == 2 && opc == 0xf3);
        for (int g = 0; g < (group ? 8 : 1); g++) {
            Insn i[3]; bool ok[3]; // bộ nhớ, thanh ghi, và có dùng vvvv
            for (int t = 0; t < 3; t++) {
                u8 b[16] = { 0xc4, (u8)(0xe0 | map), (u8)(W1 << 7 | 0x78 | L << 2 | pp), (u8)opc, (u8)((t && (t == 1 || ok[1]) ? 0xc1 : 0x04) | (group ? g : 2) << 3), 0x0f };
                if (t == 2) b[2] ^= 0x18;
                ok[t] = decode(b, 0, &i[t]);
            }
            if (!ok[0] && !ok[1] && !ok[2]) continue;
            const Insn *x = ok[1] ? &i[1] : ok[0] ? &i[0] : &i[2];
            bool single = x->op == O_V_ZEROUPPER || x->op == O_V_ZEROALL;
            int fl = single ? NOMOD : ok[1] && !ok[0] ? RO : ok[1] ? 0 : MO, imm = x->len - (ok[1] ? 5 : 6) + single;
            if (x->op == O_V_GATHER) { fl = MO; imm = 0; }
            int pfx[4] = { 0, 0x66, 0xf3, 0xf2 };
            e(x->op, map, pfx[pp], opc, group ? g : -1, imm > 0, fl);
            Enc *n = &enc[encs - 1];
            if (x->op == O_V_MOV && (map == 2 || opc == 0x28 || opc == 0x29 || opc == 0x2b || opc == 0xe7 || ((opc & 0xef) == 0x6f && pp == 1))) n->fl |= A16;
            n->vex = x->op == O_V_GATHER ? 2 : 1; n->L = L; n->W = W1;
            n->nds = !ok[2] ? 0 : x->op == O_V_MOVSS || x->op == O_V_MOVSD ? 2 : 1; // 2: chỉ dạng thanh ghi có vvvv
        }
    }
}

// ---- sinh một lệnh ----
typedef struct { bool mem, a32, rip, lock; int seg, base, index, scale, reg, rm, os, rex, v; i64 disp; u64 target; } Gen; // gather: rm là thanh ghi chỉ số
static u8 code[1024];
static int code_len;
static void byte(int b) { code[code_len++] = (u8)b; }
static void bytes(u64 v, int n) { for (int k = 0; k < n; k++) byte((int)(v >> 8 * k)); }

static void gen(const Enc *t, Gen *g) {
    *g = (Gen){ .base = NOREG, .index = NOREG, .reg = below(16), .rm = below(16), .os = 4 };
    bool o16 = false; int rexw = 0;
    if (t->fl & (V | D64)) { int z = below(t->fl & D64 ? 2 : 3); if (t->fl & D64) { g->os = z ? 2 : 8; o16 = z; } else { g->os = 2 << z; o16 = z == 0; rexw = z == 2; } }
    if (t->fl & W) { rexw = below(2); g->os = rexw ? 8 : 4; }
    if (t->fl & STK && !(t->fl & (D64 | W))) g->os = 8;
    if (t->op == O_XCHG && t->fl & PLUS) g->rm = 1 + below(15); // 90 là NOP
    if (t->vex) { g->os = t->W ? 8 : 4; g->v = t->nds ? below(16) : 0; }
    if (t->vex == 2) while (g->rm == g->reg || g->rm == g->v || g->reg == g->v) { g->rm = below(16); g->v = below(16); }
    int msize = t->fl & B ? 1 : g->os;
    bool mod = !(t->fl & (NOMOD | PLUS));
    if (t->dig >= 0) g->reg = t->dig;
    g->mem = mod && (t->fl & MO || (!(t->fl & RO) && chance(50)));
    g->a32 = (g->mem || t->fl & REP || t->imm == MOFF || t->op == O_JRCXZ || t->op == O_LOOP || t->op == O_LOOPE || t->op == O_LOOPNE || t->op == O_XLAT || t->op == O_V_MASKMOV || (t->op == O_MMX && t->opc == 0xf7)) && chance(12);
    bool addr = g->mem || t->fl & REP || t->imm == MOFF || t->op == O_XLAT || t->op == O_V_MASKMOV || (t->op == O_MMX && t->opc == 0xf7);
    if (addr && chance(12)) g->seg = g->a32 ? SEG_GS : 1 + below(2);
    u64 sb = !g->seg ? 0 : g->seg == SEG_FS ? fsbase : GSBASE;
    int modrm = 0, sib = -1, dsz = 0;
    if (g->mem) {
        bool bt = t->op >= O_BT && t->op <= O_BTC && t->dig < 0;
        g->target = WIN + 256 + below(384);
        g->lock = t->fl & LK && chance(30);
        if (t->fl & A16) g->target &= t->vex ? ~31ull : ~15ull; else if (g->lock || t->op == O_XCHG) g->target &= ~(u64)(msize - 1);
        if (t->op == O_FXSAVE || t->op == O_FXRSTOR) g->target = WIN + 16 * below(16);
        int form = below(10);
        if (t->nds == 2) g->v = 0;
        if (t->vex == 2) { g->base = below(16); g->scale = below(4); g->target = WIN + 512; }
        else if (form == 0 && !g->seg) g->rip = true;                                       // [rip + disp32]
        else if (form == 1 && (i64)(g->target - sb) == (i32)(g->target - sb)) { }       // [disp32]
        else {
            if (form == 2 && !(t->fl & STK)) { g->target &= ~15ull; }                   // chỉ có chỉ số
            else do g->base = below(16); while (bt && g->base == g->reg);
            if (form == 2 || form > 5) do g->index = below(16); while (g->index == RSP || g->index == g->base || (bt && g->index == g->reg));
            if (t->fl & STK && (g->base == RSP || g->index == NOREG)) g->index = NOREG;
            g->scale = below(4);
        }
        if (g->base == NOREG && g->index == NOREG) g->disp = (i64)(g->target - sb);
        else if (g->base == NOREG) { g->disp = (i32)rnd_int() & ~15; g->target += sb & 15; if (t->fl & A16) g->target = (g->target - (sb & 15)); }
        else { int z = below(3); g->disp = z == 0 ? 0 : z == 1 ? (i8)rnd() : (i32)rnd_int(); }
        if (t->fl & STK && g->base == RSP) { g->disp = 8 * (below(16) - 8); g->seg = 0; }
        if (g->rip) { modrm = 5; dsz = 4; }
        else {
            int b = g->base;
            int x = t->vex == 2 ? g->rm : g->index;
            bool need = b == NOREG || x != NOREG || (b & 7) == RSP || chance(10);
            if (b == NOREG) { modrm = 4; dsz = 4; }
            else if (g->disp == 0 && (b & 7) != RBP) modrm = 0;
            else if (g->disp == (i8)g->disp && chance(80)) { modrm = 0x40; dsz = 1; }
            else { modrm = 0x80; dsz = 4; }
            if (need) { modrm |= 4; sib = g->scale << 6 | (x == NOREG ? 4 : x & 7) << 3 | (b == NOREG ? 5 : b & 7); }
            else modrm |= b & 7;
            g->rex |= (b != NOREG && b & 8 ? 1 : 0) | (x != NOREG && x & 8 ? 2 : 0);
        }
        if (t->dig < 0 && g->reg & 8) g->rex |= 4;
        modrm |= (g->reg & 7) << 3;
    } else if (mod) {
        modrm = 0xc0 | (g->reg & 7) << 3 | (g->rm & 7);
        g->rex |= (t->dig < 0 && g->reg & 8 ? 4 : 0) | (g->rm & 8 ? 1 : 0);
    } else if (t->fl & PLUS) g->rex |= g->rm & 8 ? 1 : 0;
    if (t->op == O_NOP && !(mod)) g->rex = 0;
    if (rexw) g->rex |= 8;
    if (!t->vex) if (g->rex || (chance(30) && !(t->op == O_NOP && !mod))) g->rex |= 0x40;

    int rep = t->fl & REP ? below(3) : 0;
    if (rep && (t->op == O_CMPS || t->op == O_SCAS)) rep = 1 + below(2);
    if (g->lock) byte(0xf0);
    if (g->seg) byte(g->seg == SEG_FS ? 0x64 : 0x65);
    if (g->a32) byte(0x67);
    if (o16) byte(0x66);
    if (rep) byte(rep == 1 ? 0xf3 : 0xf2);
    if (t->vex) {
        int pp = t->pfx == 0x66 ? 1 : t->pfx == 0xf3 ? 2 : t->pfx ? 3 : 0, tail = (~g->v & 15) << 3 | t->L << 2 | pp, inv = ~g->rex;
        if (t->map == 1 && !t->W && !(g->rex & 3) && chance(50)) { byte(0xc5); byte((inv & 4) << 5 | tail); }
        else { byte(0xc4); byte((inv & 7) << 5 | t->map); byte(t->W << 7 | tail); }
        g->rex |= 0x40;
    } else {
        if (t->pfx) byte(t->pfx);
        if (g->rex) byte(g->rex);
        if (t->map) byte(0x0f);
        if (t->map == 2) byte(0x38);
        if (t->map == 3) byte(0x3a);
    }
    byte(t->fl & PLUS ? t->opc | (g->rm & 7) : t->opc);
    int patch = 0;
    if (mod) { byte(modrm); if (sib >= 0) byte(sib); patch = code_len; if (dsz) bytes((u64)g->disp, dsz); }
    int iz = g->os == 8 ? 4 : g->os;
    switch (t->imm) {
    case 1: byte(t->op >= O_ROL && t->op <= O_SHRD && chance(20) ? 1 : t->op == O_V_PSLLDQ || t->op == O_V_PSRLDQ || t->op == O_V_PALIGNR || (t->op == O_MMX && t->opc != 0x70 && t->opc != 0xc4 && t->opc != 0xc5) || (t->op >= O_V_PSRLW && t->op <= O_V_PSLLQ) ? below(70) : (int)rnd()); break;
    case 2: bytes((u64)below(200), 2); break;
    case ENT: bytes((u64)below(100), 2); byte(chance(60) ? 0 : below(5)); break;
    case IZ: bytes(rnd_int(), iz); break;
    case IOS: bytes(rnd_int(), g->os); break;
    case REL8: byte(64 - (code_len + 1)); break;
    case REL32: bytes((u64)(64 - (code_len + 4)), 4); break;
    case MOFF: g->target = WIN + 256 + below(256); bytes(g->target - sb, g->a32 ? 4 : 8); break;
    }
    if (g->rip) { i32 d = (i32)(g->target - (INSN + code_len)); memcpy(code + patch, &d, 4); }
}

// ---- trạng thái đầu ----
static u8 win0[WINSZ], win1[WINSZ], win2[WINSZ];
static u32 mx_now = 0x1f80;
static bool is_fp(int op) { return (op >= O_V_ADDPS && op <= O_V_RCPSS) || (op >= O_V_COMISS && op <= O_V_TPD2DQ) || (op >= O_V_HADDPS && op <= O_V_ADDSUBPD) || (op >= O_V_ROUNDPS && op <= O_V_ROUNDSD) || op == O_V_DPPS || op == O_V_DPPD || (op >= O_V_FMADD && op <= O_V_CVTPS2PH); }

static bool mmx_fp(const Enc *t) { return t->op == O_MMX && t->map == 1 && (t->opc == 0x2a || t->opc == 0x2c || t->opc == 0x2d); }
static void rnd_x87(Cpu *c) {
    static const u8 pc[4] = { 0, 2, 3, 3 };
    c->fcw = chance(60) ? 0x37f : 0x7f | pc[below(4)] << 8 | (u32)below(4) << 10;
    c->fsw = rnd() & 0x4700; c->ftop = below(8); c->ftag = chance(70) ? 0x7e : (u8)rnd();
    c->ftag = (u8)(c->ftag << c->ftop | c->ftag >> (8 - c->ftop));
}
static F80 st_of(const Cpu *c, int r) {
    F80 f = { 0, 0 };
#if __LDBL_MANT_DIG__ == 64
    memcpy(&f.m, &c->st[r], 8); memcpy(&f.se, (const u8 *)&c->st[r] + 8, 2);
#else
    u128 q; memcpy(&q, &c->st[r], 16);
    f.se = q >> 112; f.m = ((u64)(q >> 49) & ~(1ull << 63)) | (f.se & 0x7fff ? 1ull << 63 : 0);
#endif
    return f;
}
static void st_set(Cpu *c, int r, F80 f) {
#if __LDBL_MANT_DIG__ == 64
    memset(&c->st[r], 0, sizeof c->st[r]); memcpy(&c->st[r], &f.m, 8); memcpy((u8 *)&c->st[r] + 8, &f.se, 2);
#else
    u128 q = (u128)f.se << 112 | (u128)(f.m & ~(1ull << 63)) << 49; memcpy(&c->st[r], &q, 16);
#endif
}

static bool prep(const Enc *t, const Gen *g, Cpu *c) {
    int op = t->op, n = t->fl & B ? 1 : g->os;
    memset(c, 0, sizeof *c);
    for (int k = 0; k < 16; k++) c->r[k] = rnd_int();
    for (int k = 0; k < 16; k++) { c->x[k] = rnd_v(op); if (chance(80)) c->yh[k] = rnd_v(op); }
    c->nzcv = (u32)rnd() & 0xf0000000u; c->pf = (u8)rnd(); c->gs = GSBASE; c->fs = fsbase; c->rip = INSN;
    c->fcw = 0x37f;
    c->mxcsr = 0x1f80;
    if ((is_fp(op) || mmx_fp(t)) && chance(35)) c->mxcsr |= (u32)below(4) << 13 | (chance(20) ? 0x8000 : 0) | (chance(20) ? 0x40 : 0);
    if (hash_mode && c->mxcsr & 0x8040) c->mxcsr |= 0x8040; // ARM chỉ có một công tắc cho cả FTZ lẫn DAZ
    for (int k = 0; k < WINSZ / 16; k++) { V128 v = rnd_v(op); memcpy(win0 + 16 * k, &v, 16); }
    u8 *at = win0 + (g->target - WIN);
    u64 sb = !g->seg ? 0 : g->seg == SEG_FS ? fsbase : GSBASE, hi = g->a32 ? rnd() << 32 : 0;
    if (op == O_BT || op == O_BTS || op == O_BTR || op == O_BTC) if (t->dig < 0) { i64 k = below(3000) - 1500; c->r[g->reg] = n == 8 ? (u64)k : n == 4 ? (u32)k | rnd() << 32 : (u16)k | rnd() << 16; }
    if (g->mem) {
        u64 off = g->target - sb - (u64)g->disp;
        if (t->fl & STK) c->r[RSP] = WIN + 512;
        if (g->base != NOREG && !(t->fl & STK && g->base == RSP)) c->r[g->base] = (off - (g->index == NOREG ? 0 : c->r[g->index] << g->scale)) + hi;
        else if (g->base == NOREG && g->index != NOREG) { if (off & ((1u << g->scale) - 1)) return false; c->r[g->index] = (off >> g->scale) + (g->a32 ? hi << (rnd() & 1) : g->scale ? rnd() << (64 - g->scale) : 0); if (g->a32) c->r[g->index] = (u32)(off) >> g->scale | hi; }
    }
    if (t->fl & STK && !g->mem) c->r[RSP] = WIN + 512;
    if (op == O_ENTER) c->r[RBP] = WIN + 64 + 8 * below(40);
    if (op == O_RETF) {
        u64 v[5] = { INSN + 64, 0x33, (rnd() & 0xcd5) | 0x202, WIN + 8 * below(100), 0x2b };
        for (int k = 0; k < 5; k++) memcpy(win0 + 512 + n * k, &v[k], n);
    }
    if (t->vex && !(g->mem && (g->base == g->v || g->index == g->v)) && (op == O_BEXTR || op == O_BZHI) && chance(70)) c->r[g->v] = (u64)below(70) | (u64)below(70) << 8 | (rnd() & 3) << 16;
    if (t->vex == 2) {
        V128 *m[2] = { &c->x[g->rm], &c->yh[g->rm] };
        for (int k = 0; k < 2; k++) { if (t->opc & 1) for (int j = 0; j < 2; j++) m[k]->sq[j] = below(50) - 25; else for (int j = 0; j < 4; j++) m[k]->sd[j] = below(50) - 25; }
    }
    if (op >= O_V_SLLVD && op <= O_V_SRAVD && chance(80)) { // độ dịch nhỏ
        u8 lo[32]; for (int k = 0; k < 8; k++) { u32 v = (u32)below(op == O_V_SLLVQ || op == O_V_SRLVQ ? 70 : 36); if ((op == O_V_SLLVQ || op == O_V_SRLVQ) && k & 1) v = 0; memcpy(lo + 4 * k, &v, 4); }
        if (g->mem) memcpy(at, lo, 32); else { memcpy(&c->x[g->rm], lo, 16); memcpy(&c->yh[g->rm], lo + 16, 16); }
    }
    if (op == O_LEAVE) c->r[RBP] = WIN + 8 * below(100);
    if (op == O_RET) { u64 v = INSN + 64; memcpy(win0 + 512, &v, 8); }
    if ((op == O_JMP || op == O_CALL) && t->dig >= 0) {
        u64 v = INSN + 64;
        if (!g->mem) { if (op == O_CALL && g->rm == RSP) return false; c->r[g->rm] = v; }
        else {
            u64 a = t->fl & STK && g->base == RSP ? c->r[RSP] + (u64)g->disp : g->target;
            if (a < WIN || a + 8 > WIN + WINSZ) return false;
            memcpy(win0 + (a - WIN), &v, 8);
        }
    }
    if (op == O_POPF) { u64 v = (rnd() & 0xcd5) | 0x202; memcpy(win0 + 512, &v, 8); }
    if (op == O_JRCXZ || (op >= O_LOOP && op <= O_LOOPNE)) { static const u64 v[] = { 0, 1, 2, 1ull << 32, (1ull << 32) + 1, ~0ull, 5 }; c->r[RCX] = v[below(7)]; }
    if (op == O_XLAT) c->r[RBX] = WIN + 256 - sb + hi;
    if (op == O_V_MASKMOV) c->r[RDI] = WIN + 256 + below(256) - sb + hi;
    if (t->fl & REP) {
        c->df = chance(30);
        c->r[RSI] = WIN + 300 + below(200) - sb + hi; c->r[RDI] = WIN + 300 + below(200) + hi; c->r[RCX] = below(22) + hi;
        if (chance(30)) c->r[RDI] = c->r[RSI] + sb + below(17) - 8;
        if (op == O_CMPS) for (int k = 0; k < WINSZ; k++) win0[k] = chance(97) ? 7 : 9;
        if (op == O_SCAS) { bool same = chance(50); for (int k = 0; k < WINSZ; k++) win0[k] = chance(95) ? (same ? 7 : 5) : 0x09; if (chance(80)) c->r[RAX] = 0x0707070707070707ull; if (!c->df && !g->a32 && chance(20)) { c->r[RAX] = 0; c->r[RCX] = ~0ull; if (code[0] == 0xf3 || code[1] == 0xf3 || code[2] == 0xf3) c->r[RCX] = 9; } }
    }
    if (op == O_CMPXCHG && chance(50)) {
        if (g->mem) memcpy(at, &c->r[RAX], n);
        else if (n > 1) c->r[RAX] = c->r[g->rm] ^ (chance(50) ? 0 : rnd() << 32);
        else c->r[g->rm] = c->r[RAX];
        if (!g->mem && (g->rm == RSP) && t->fl & STK) return false;
    }
    if (op == O_CMPXCHG16 && chance(50)) { if (n == 8) { memcpy(at, &c->r[RAX], 8); memcpy(at + 8, &c->r[RDX], 8); } else { memcpy(at, &c->r[RAX], 4); memcpy(at + 4, &c->r[RDX], 4); } }
    if (op >= O_V_PCMPESTRM && op <= O_V_PCMPISTRI) { if (!(g->mem && (g->base == RAX || g->index == RAX))) c->r[RAX] = chance(90) ? (u64)(i64)(below(44) - 22) : rnd_int(); if (!(g->mem && (g->base == RDX || g->index == RDX))) c->r[RDX] = chance(90) ? (u64)(i64)(below(44) - 22) : rnd_int(); }
    if (op >= O_V_PSRLW && op <= O_V_PSLLQ && t->dig < 0 && chance(80)) { // số bit dịch nhỏ thì mới thử được gì
        u64 k = below(70);
        if (g->mem) { memcpy(at, &k, 8); } else c->x[g->rm].q[0] = k;
    }
    if (op == O_LDMXCSR) { u32 v = (0x1f80 | ((u32)rnd() & 0xe07f)); memcpy(at, &v, 4); }
    if (op == O_FXRSTOR) {
        u16 cw = 0x37f | (u16)below(4) << 10, st = rnd() & 0x7f00; u32 mx = 0x1f80 | ((u32)below(4) << 13); u8 tag = (u8)rnd();
        memset(at, 0, 32); memcpy(at, &cw, 2); memcpy(at + 2, &st, 2); at[4] = tag; memcpy(at + 24, &mx, 4);
        for (int k = 0; k < 8; k++) { F80 f = rnd_f80(); memset(at + 32 + 16 * k, 0, 16); memcpy(at + 32 + 16 * k, &f.m, 8); memcpy(at + 40 + 16 * k, &f.se, 2); }
    }
    if (op == O_MMX || op == O_EMMS) {
        rnd_x87(c); c->fcw = 0x37f;
        for (int k = 0; k < 8; k++) { V128 v = rnd_v(op); st_set(c, k, (F80){ v.q[0], (u16)rnd() }); }
        int o = t->opc; u64 n_ = (u64)below(70);
        if (t->map == 1 && ((o >= 0xd1 && o <= 0xd3) || o == 0xe1 || o == 0xe2 || (o >= 0xf1 && o <= 0xf3)) && chance(85)) { if (g->mem) memcpy(at, &n_, 8); else st_set(c, g->rm & 7, (F80){ n_, 0xffff }); }
        if (t->map == 1 && o == 0xf7) c->r[RDI] = WIN + 256 + below(256) - sb + hi;
    }
    if (op == O_FXSAVE || op == O_FXRSTOR) { rnd_x87(c); for (int k = 0; k < 8; k++) st_set(c, k, rnd_f80()); }
    if (op == O_DIV || op == O_IDIV) { // bỏ trường hợp #DE, phần đó thử riêng
        bool s = op == O_IDIV;
        if (!(g->mem && (g->base == RDX || g->index == RDX)) && chance(70) && n > 1) c->r[RDX] = s ? (u64)((i64)(c->r[RAX] << (64 - 8 * n)) >> 63) : (u64)below(3);
        u64 d = 0; bool hb = n == 1 && !g->rex && g->rm >= 4 && !g->mem;
        if (g->mem) memcpy(&d, at, n); else memcpy(&d, (u8 *)&c->r[hb ? g->rm - 4 : g->rm] + hb, n);
        int bits = 8 * n;
        u128 m = bits == 64 ? ~(u128)0 : ((u128)1 << 2 * bits) - 1, a = n == 1 ? (u16)c->r[RAX] : n == 8 ? (u128)c->r[RDX] << 64 | c->r[RAX] : ((u128)(c->r[RDX] & (u64)(m >> bits)) << bits | (c->r[RAX] & (u64)(m >> bits)));
        if (!d) return false;
        if (!s) { if (a / d >> bits) return false; }
        else {
            i128 x = (i128)(a << (128 - 2 * bits)) >> (128 - 2 * bits), y = (i64)(d << (64 - bits)) >> (64 - bits);
            if (y == -1 && (a << (128 - 2 * bits)) == (u128)1 << 127) return false;
            i128 q = x / y; if (q != (i64)((u64)q << (64 - bits)) >> (64 - bits)) return false;
        }
    }
    return true;
}
static u32 undef_flags(const Insn *i, const Cpu *c) { // cờ mà tài liệu Intel để ngỏ
    enum { CF = 1, PF = 4, AF = 0x10, ZF = 0x40, SF = 0x80, OF = 0x800 };
    int bits = 8 * i->size;
    switch (i->op) {
    case O_BSF: case O_BSR: return CF | OF | SF | AF | PF;
    case O_TZCNT: case O_LZCNT: return OF | SF | AF | PF;
    case O_MUL: case O_IMUL: case O_IMUL2: case O_IMUL3: return SF | ZF | AF | PF;
    case O_DIV: case O_IDIV: return CF | OF | SF | ZF | AF | PF;
    case O_BT: case O_BTS: case O_BTR: case O_BTC: return OF | SF | AF | PF;
    case O_BEXTR: return SF | AF | PF;
    case O_ANDN: case O_BLSI: case O_BLSMSK: case O_BLSR: case O_BZHI: return AF | PF;
    case O_ROL: case O_ROR: case O_RCL: case O_RCR: case O_SHL: case O_SHR: case O_SAL: case O_SAR: case O_SHLD: case O_SHRD: {
        bool cl = i->op == O_SHLD || i->op == O_SHRD ? i->cond : i->sk != K_I;
        int k = (int)(cl ? c->r[RCX] : i->imm) & (i->size == 8 ? 63 : 31);
        u32 u = AF | (k > 1 ? OF : 0);
        if ((i->op == O_SHL || i->op == O_SHR || i->op == O_SAL) && k >= bits) u |= CF;
        if ((i->op == O_SHLD || i->op == O_SHRD) && k > bits) return CF | OF | SF | ZF | AF | PF;
        return u;
    }
    }
    return AF;
}

// ---- chạy và so ----
static long runs, bad, tested[O_COUNT], failed[O_COUNT];
// Count only completed one() comparisons, not hash mode, x87 or manual assertions.
static long compared[O_COUNT], skipped_prep[O_COUNT], undefined_result[O_COUNT], compared32[O_COUNT];
static void show_code(void) { for (int k = 0; k < code_len; k++) printf("%02x ", code[k]); }
static bool report(int op, const char *what) {
    failed[op]++;
    if (failed[op] > (op == O_X87 || op == O_MMX ? 12 : 3)) return false;
    printf("SAI %-10s ", op_name[op]); show_code(); printf(": %s\n", what);
    return true;
}
static void place_code(void) { // lệnh, rồi bệ đáp 1 ngay sau, bệ đáp 2 ở INSN + 64
    u8 *p = (u8 *)INSN;
    memcpy(p, code, code_len);
    if (hash_mode) return;
    for (int k = 1; k <= 2; k++) {
        if (k == 2 && code_len > 48) break;
        u8 *q = k == 1 ? p + code_len : p + 64;
        i32 d = (i32)(CELL - ((u64)q + 10)); u32 v = (u32)k;
        q[0] = 0xc7; q[1] = 0x05; memcpy(q + 2, &d, 4); memcpy(q + 6, &v, 4);
        d = (i32)(CELL + 8 - ((u64)q + 16));
        q[10] = 0xff; q[11] = 0x25; memcpy(q + 12, &d, 4);
    }
}
#ifdef __x86_64__
static void to_native(const Cpu *c) {
    memcpy(nc.r, c->r, 128); nc.flags = cpu_eflags(c); nc.code = INSN;
    memset(nc.fx, 0, 160);
    u16 h[2] = { c->fcw, (u16)((c->fsw & 0x477f) | c->ftop << 11) }; u32 m = c->mxcsr;
    memcpy(nc.fx, h, 4); nc.fx[4] = c->ftag; memcpy(nc.fx + 24, &m, 4);
    for (int k = 0; k < 8; k++) { F80 f = st_of(c, (c->ftop + k) & 7); memcpy(nc.fx + 32 + 16 * k, &f.m, 8); memcpy(nc.fx + 40 + 16 * k, &f.se, 2); }
    memcpy(nc.fx + 160, c->x, 256);
    for (int k = 0; k < 16; k++) { nc.ymm[2 * k] = c->x[k]; nc.ymm[2 * k + 1] = c->yh[k]; }
}
#endif
static void run_native(const Cpu *c) {
#ifdef __x86_64__
    to_native(c); native_run();
#else
    (void)c;
#endif
}
static bool interp_run(Cpu *c, Insn *i, u64 end) { // chạy tới end; false nếu decode không hiểu
    for (;;) {
        if (!decode((const u8 *)c->rip, c->rip, i)) return false;
        u64 next = c->rip + i->len;
        execute(c, i, next);
        if (next >= end || c->rip != next) return true;
    }
}
static u64 mixh(u64 h, const void *p, size_t n) { const u8 *b = p; for (size_t k = 0; k < n; k++) h = (h ^ b[k]) * 0x100000001b3ull; return h; }
static void print_hash(long id, int op, const Cpu *c) {
    static u64 h = 0xcbf29ce484222325ull; static int in;
    u32 f = cpu_eflags(c), t[4] = { c->fcw, c->fsw, c->ftop, c->ftag };
    h = mixh(h, c->r, 128); h = mixh(h, &c->rip, 8); h = mixh(h, &f, 4); h = mixh(h, c->x, 256); h = mixh(h, c->yh, 256); h = mixh(h, (void *)WIN, WINSZ); h = mixh(h, t, 16);
    for (int k = 0; k < 8; k++) if (c->ftag >> k & 1) { F80 v = st_of(c, k); h = mixh(h, &v.m, 8); h = mixh(h, &v.se, 2); }
    if (++in == 8) { printf("%ld %s ", id, op_name[op]); show_code(); printf("%016llx\n", (unsigned long long)h); in = 0; h = 0xcbf29ce484222325ull; }
}
static void use_mxcsr(Cpu *c) { if (c->mxcsr != mx_now || is_fp(O_V_ADDPS)) { u32 v = c->mxcsr; set_mxcsr(c, v); mx_now = v; } }
static void rest_mxcsr(void) { static Cpu z; set_mxcsr(&z, 0x1f80); mx_now = 0x1f80; }
static bool near32(u32 a, u32 b) { // RCP và RSQRT chỉ là gần đúng
    if (a == b) return true;
    float x, y; memcpy(&x, &a, 4); memcpy(&y, &b, 4);
    if (fabsf(x) < 1.2e-38f && fabsf(y) < 1.3e-38f) return true; // quanh ngưỡng số bé nhất, Intel cho hai cách
    return fabsf(x - y) <= 0.0004f * fabsf(y);
}

// Engine theo Intel. AMD khác ở ba chỗ: rep với ECX = 0 không xóa nửa cao RCX, RSI, RDI, DPPS/DPPD chọn NaN khác, và MXCSR_MASK có bit MISALIGNSSE
static bool host_amd(void) { static int v = -1; if (v < 0) { v = 0;
#ifdef __x86_64__
    u32 a = 0, b, c, d; __asm__("cpuid" : "+a"(a), "=b"(b), "=c"(c), "=d"(d)); v = b == 0x68747541 || b == 0x6f677948;
#endif
    } return v; }
static bool nan_swap(int op, const V128 *a, const V128 *b) {
    if (op == O_V_DPPS) { for (int l = 0; l < 4; l++) if (a->d[l] != b->d[l] && ((a->d[l] & 0x7fffffff) <= 0x7f800000 || (b->d[l] & 0x7fffffff) <= 0x7f800000)) return false; return true; }
    if (op == O_V_DPPD) { for (int l = 0; l < 2; l++) if (a->q[l] != b->q[l] && (a->q[l] << 1 <= 0xffe0000000000000ull || b->q[l] << 1 <= 0xffe0000000000000ull)) return false; return true; }
    return false;
}
static void one(const Enc *t) {
    Gen g; Insn in; Cpu c, s;
    char msg[256];
    code_len = 0;
    gen(t, &g);
    place_code();
    bool ok = decode((const u8 *)INSN, INSN, &in);
    if (!ok || in.len != code_len || in.op != t->op) { runs++; tested[t->op]++; bad++; snprintf(msg, sizeof msg, "decode %s, dài %d thay vì %d, op %s", ok ? "được" : "hỏng", in.len, code_len, op_name[in.op]); report(t->op, msg); return; }
    for (int k = 0; k < 8; k++) {
        if (!prep(t, &g, &s)) { skipped_prep[t->op]++; continue; }
        c = s;
        runs++; tested[t->op]++;
        if (hash_mode) {
            memcpy((void *)WIN, win0, WINSZ);
            use_mxcsr(&c);
            execute(&c, &in, INSN + in.len);
            rest_mxcsr();
            if (t->op == O_FXSAVE) { u8 *m = (u8 *)g.target + 24; memset(m, 0, 4); }
            if (t->op == O_STMXCSR) memset((u8 *)g.target, 0, 4);
            print_hash(runs, t->op, &c);
            continue;
        }
        memcpy((void *)WIN, win0, WINSZ);
        *(u32 *)CELL = 0;
        run_native(&s);
        memcpy(win1, (void *)WIN, WINSZ);
        memcpy((void *)WIN, win0, WINSZ);
        bool fpu = is_fp(t->op) || mmx_fp(t);
        if (fpu) use_mxcsr(&c);
        execute(&c, &in, INSN + in.len);
        if (fpu || t->op == O_LDMXCSR || t->op == O_FXRSTOR) rest_mxcsr();
        memcpy(win2, (void *)WIN, WINSZ);
        // Chỗ được phép khác
        if (t->op == O_FXSAVE) { u8 *a = win1 + (g.target - WIN), *b = win2 + (g.target - WIN); memset(a + 5, 0, 19); memset(b + 5, 0, 19); memset(a + 24, 0, 4); memset(b + 24, 0, 4); memcpy(a + 416, b + 416, 96); if (host_amd()) a[30] &= ~2; }
        if (host_amd() && (t->op == O_STOS || t->op == O_LODS || t->op == O_SCAS || t->op == O_CMPS || t->op == O_MOVS) && !(u32)s.r[1]) { static const int rr[3] = { 1, 6, 7 }; for (int k = 0; k < 3; k++) if (nc.r[rr[k]] == s.r[rr[k]] && c.r[rr[k]] == (u32)s.r[rr[k]]) nc.r[rr[k]] = c.r[rr[k]]; }
        if (t->op == O_STMXCSR) { win1[g.target - WIN] &= 0xc0; win2[g.target - WIN] &= 0xc0; }
        u32 um = undef_flags(&in, &s) | 0x10;
        if ((in.op == O_SHLD || in.op == O_SHRD) && in.size == 2 && ((in.cond ? s.r[RCX] : in.imm) & 31) > 16) { undefined_result[t->op]++; continue; } // kết quả không được định nghĩa
        const char *what = NULL;
        u64 rip = *(u32 *)CELL == 2 ? INSN + 64 : INSN + code_len;
        if (c.rip != rip) { what = "rip"; snprintf(msg, sizeof msg, "rip %#llx, CPU %#llx", (unsigned long long)c.rip, (unsigned long long)rip); }
        for (int r = 0; r < 16 && !what; r++) if (c.r[r] != nc.r[r]) {
            if ((in.op == O_BSF || in.op == O_BSR) && !(nc.flags & 0x40 ? 0 : 1)) continue;
            what = msg; snprintf(msg, sizeof msg, "r%d = %016llx, CPU %016llx (trước %016llx; rax %llx rcx %llx rdx %llx)", r, (unsigned long long)c.r[r], (unsigned long long)nc.r[r], (unsigned long long)s.r[r], (unsigned long long)s.r[0], (unsigned long long)s.r[1], (unsigned long long)s.r[2]);
        }
        u32 f1 = (cpu_eflags(&c) ^ (u32)nc.flags) & 0xcd5 & ~um;
        if (!what && f1) { what = msg; snprintf(msg, sizeof msg, "cờ %x, CPU %x, khác %x (trước %x, rcx %llx)", cpu_eflags(&c), (u32)nc.flags, f1, cpu_eflags(&s), (unsigned long long)s.r[1]); }
        bool approx = t->op == O_V_RCPPS || t->op == O_V_RCPSS || t->op == O_V_RSQRTPS || t->op == O_V_RSQRTSS;
        for (int r = 0; r < 16 && !what; r++) {
            V128 v; memcpy(&v, nc.fx + 160 + 16 * r, 16);
            if (approx) { bool all = true; for (int l = 0; l < 4; l++) all &= near32(c.x[r].d[l], v.d[l]); if (all) continue; }
            if (memcmp(&v, &c.x[r], 16) && !(host_amd() && nan_swap(t->op, &v, &c.x[r]))) { V128 a = s.x[in.d & 15], b = s.x[in.s & 15]; if (in.sk == K_M) memcpy(&b, win0 + (g.target - WIN), 16); what = msg;
                snprintf(msg, sizeof msg, "xmm%d = %016llx %016llx, CPU %016llx %016llx (đích %016llx %016llx, nguồn %016llx %016llx, mxcsr %x)", r, (unsigned long long)c.x[r].q[1], (unsigned long long)c.x[r].q[0], (unsigned long long)v.q[1], (unsigned long long)v.q[0], (unsigned long long)a.q[1], (unsigned long long)a.q[0], (unsigned long long)b.q[1], (unsigned long long)b.q[0], s.mxcsr); }
        }
        for (int r = 0; r < 16 && !what && has_avx; r++) {
            const V128 *v = &nc.ymm[2 * r + 1];
            if (approx) { bool all = true; for (int l = 0; l < 4; l++) all &= near32(c.yh[r].d[l], v->d[l]); if (all) continue; }
            if (memcmp(v, &c.yh[r], 16) && !(host_amd() && nan_swap(t->op, v, &c.yh[r]))) { what = msg; snprintf(msg, sizeof msg, "nửa cao ymm%d = %016llx %016llx, CPU %016llx %016llx", r, (unsigned long long)c.yh[r].q[1], (unsigned long long)c.yh[r].q[0], (unsigned long long)v->q[1], (unsigned long long)v->q[0]); }
        }
        if (!what && memcmp(win1, win2, WINSZ)) { int o = 0; while (win1[o] == win2[o]) o++; what = msg; snprintf(msg, sizeof msg, "bộ nhớ lệch ở +%d: %02x, CPU %02x (đích +%d)", o, win2[o], win1[o], (int)(g.target - WIN)); }
        if (!what && (t->op == O_LDMXCSR || t->op == O_FXRSTOR)) { u32 m; memcpy(&m, nc.fx + 24, 4); if ((m ^ c.mxcsr) & 0xffff) { what = msg; snprintf(msg, sizeof msg, "mxcsr %x, CPU %x", c.mxcsr, m); } }
        if (!what && t->op == O_FXRSTOR) {
            for (int r = 0; r < 8 && !what; r++) { F80 v = st_of(&c, (c.ftop + r) & 7); if (memcmp(&v.m, nc.fx + 32 + 16 * r, 8) || memcmp(&v.se, nc.fx + 40 + 16 * r, 2)) { what = msg; snprintf(msg, sizeof msg, "st%d sau FXRSTOR", r); } }
            u16 h[2]; memcpy(h, nc.fx, 4);
            if (!what && (h[0] != c.fcw || h[1] != ((c.fsw & 0x477f) | c.ftop << 11) || nc.fx[4] != c.ftag)) { what = msg; snprintf(msg, sizeof msg, "fcw/fsw/ftag sau FXRSTOR"); }
        }
        if (!what && (t->op == O_MMX || t->op == O_EMMS)) {
            u16 h[2]; memcpy(h, nc.fx, 4);
            for (int r = 0; r < 8 && !what; r++) { F80 v = st_of(&c, (c.ftop + r) & 7); if (memcmp(&v.m, nc.fx + 32 + 16 * r, 8) || memcmp(&v.se, nc.fx + 40 + 16 * r, 2)) { u64 m; memcpy(&m, nc.fx + 32 + 16 * r, 8); what = msg; snprintf(msg, sizeof msg, "mm%d = %016llx, CPU %016llx (mã %02x)", r, (unsigned long long)v.m, (unsigned long long)m, t->opc); } }
            if (!what && (h[0] != c.fcw || h[1] != ((c.fsw & 0x477f) | c.ftop << 11) || nc.fx[4] != c.ftag)) { what = msg; snprintf(msg, sizeof msg, "fsw %x tag %x, CPU %x %x (mã %02x, trước %x %x)", (c.fsw & 0x477f) | c.ftop << 11, c.ftag, h[1], nc.fx[4], t->opc, (s.fsw & 0x477f) | s.ftop << 11, s.ftag); }
        }
        compared[t->op]++;
        if (what) { bad++; report(t->op, msg); }
    }
}

// ---- x87 ----
static bool x87_ok(int esc, int m) { // các cách viết hợp lệ và có định nghĩa
    int g = m >> 3 & 7;
    if (m < 0xc0) return !((esc == 0xd9 && g == 1) || (esc == 0xdb && (g == 4 || g == 6)) || (esc == 0xdd && g == 5));
    if (esc == 0xd9) return m < 0xd1 || (m >= 0xe0 && m != 0xe2 && m != 0xe3 && m != 0xe6 && m != 0xe7 && m != 0xef);
    if (esc == 0xda) return m < 0xe0 || m == 0xe9;
    if (esc == 0xdb) return m < 0xe0 || m == 0xe2 || m == 0xe3 || (m >= 0xe8 && m < 0xf8);
    if (esc == 0xdc) return true;
    if (esc == 0xdd) return m < 0xf0;
    if (esc == 0xde) return m < 0xd0 || m == 0xd9 || m >= 0xe0;
    if (esc == 0xdf) return m < 0xc8 || m == 0xe0 || (m >= 0xe8 && m < 0xf8);
    return true;
}
static bool is_trans(int esc, int m) { return esc == 0xd9 && (m == 0xf0 || m == 0xf1 || m == 0xf2 || m == 0xf3 || m == 0xf9 || m == 0xfb || m == 0xfe || m == 0xff); }
static u64 x87_mem_at(int k) { return WIN + 64 + 112 * (u64)k; }
static int x87_gen(int k, bool last) { // thêm một lệnh vào code; bộ nhớ của lệnh thứ k ở ô riêng, trỏ bằng [disp32]
    int esc, m;
    for (;;) {
        esc = 0xd8 + below(8); m = chance(50) ? 0xc0 + below(64) : below(8) << 3 | 4;
        if (!x87_ok(esc, m) || (!last && is_trans(esc, m))) continue;
        if (m >= 0xc0 && esc == 0xd9 && (m == 0xf5 || m == 0xf8) && !last) continue;
        if (esc == 0xdb && m == 0xe3 && chance(80)) continue;
        break;
    }
    byte(esc); byte(m);
    if (m >= 0xc0) return esc << 8 | m;
    u64 a = x87_mem_at(k);
    byte(0x25); bytes(a, 4);
    u8 *p = win0 + (a - WIN);
    int g = m >> 3 & 7;
    memset(p, 0, 112);
    F80 x = rnd_f80(); u64 v = 0; int n = 8;
    if (esc == 0xd8 || (esc == 0xd9 && g < 4)) v = rnd_f32(), n = 4;
    else if (esc == 0xdc || (esc == 0xdd && g < 4)) v = rnd_f64();
    else v = rnd_int();
    memcpy(p, &v, n);
    static const u8 pc[3] = { 0, 2, 3 };
    if (esc == 0xdb && g >= 5) { memcpy(p, &x.m, 8); memcpy(p + 8, &x.se, 2); }
    if ((esc == 0xd9 && g == 5) || (esc == 0xd9 && g == 4) || (esc == 0xdd && g == 4)) {
        u32 w[7] = { 0x7f | (u32)pc[below(3)] << 8 | (u32)below(4) << 10, (u32)rnd() & 0x7f00, (u16)rnd(), 0, 0, 0, 0 };
        memcpy(p, w, esc == 0xd9 && g == 5 ? 2 : 28);
        if (esc == 0xdd) for (int r = 0; r < 8; r++) { x = rnd_f80(); memcpy(p + 28 + 10 * r, &x.m, 8); memcpy(p + 36 + 10 * r, &x.se, 2); }
    }
    if (esc == 0xdf && g == 4) { for (int r = 0; r < 9; r++) p[r] = (u8)(below(10) << 4 | below(10)); if (chance(40)) memset(p + 3, 0, 6); p[9] = chance(50) ? 0x80 : 0; }
    return esc << 8 | g << 3;
}
static bool special(F80 f) { int x = f.se & 0x7fff; return x == 0x7fff || (!x && !f.m); }
static bool close80(F80 a, F80 b, int what) {
    if (a.m == b.m && a.se == b.se) return true;
    if (special(a) || special(b)) return false;
#if __LDBL_MANT_DIG__ == 64
    long double x = 0, y = 0; memcpy(&x, &a.m, 8); memcpy((u8 *)&x + 8, &a.se, 2); memcpy(&y, &b.m, 8); memcpy((u8 *)&y + 8, &b.se, 2);
    bool trig = what == 0xd9f2 || what == 0xd9fb || what == 0xd9fe || what == 0xd9ff;
    return fabsl(x - y) <= 6e-19L * fabsl(y) + (trig ? 2e-18L * (1 + (what == 0xd9f2 ? y * y : 0)) : 0);
#else
    (void)what; return false;
#endif
}
static void x87_one(bool alone) {
    Cpu c, s; Insn in; char msg[256]; static int kinds[8];
    memset(&s, 0, sizeof s);
    for (int k = 0; k < 16; k++) s.r[k] = rnd_int();
    s.nzcv = (u32)rnd() & 0xf0000000u; s.pf = (u8)rnd(); s.mxcsr = 0x1f80; s.gs = GSBASE; s.fs = fsbase; s.rip = INSN;
    for (int k = 0; k < WINSZ; k++) win0[k] = 0;
    rnd_x87(&s);
    code_len = 0;
    int n = alone ? 1 : 1 + below(6), last = 0;
    for (int k = 0; k < n; k++) { last = kinds[k] = x87_gen(k, alone); }
    bool trans = alone && is_trans(last >> 8, last & 255);
    for (int k = 0; k < 8; k++) st_set(&s, k, rnd_f80());
    if (trans) { // giữ đối số trong miền mà Intel hứa độ chính xác
        F80 x = st_of(&s, s.ftop); int lo = 16383 - 30, m = last & 255;
        s.fcw = 0x37f;
        if ((x.se & 0x7fff) && (x.se & 0x7fff) != 0x7fff) {
            int span = m == 0xf0 ? 30 : m == 0xf9 ? 28 : m == 0xf1 || m == 0xf3 ? 60 : 32;
            x.se = (x.se & 0x8000) | (lo + below(span)); x.m |= 1ull << 63;
            if (m == 0xf1) x.se &= 0x7fff;
            if (m == 0xf0 && (x.se & 0x7fff) == 16383) x.m = 1ull << 63;
            st_set(&s, s.ftop, x);
        } else if (!(x.se & 0x7fff) && x.m) { x.m = 0; st_set(&s, s.ftop, x); }
        F80 y = st_of(&s, (s.ftop + 1) & 7);
        if ((y.se & 0x7fff) && (y.se & 0x7fff) != 0x7fff) { y.se = (y.se & 0x8000) | (lo + below(60)); st_set(&s, (s.ftop + 1) & 7, y); }
        else if (!(y.se & 0x7fff) && y.m) { y.m = 0; st_set(&s, (s.ftop + 1) & 7, y); }
    }
    bool rem = alone && last >> 8 == 0xd9 && ((last & 255) == 0xf5 || (last & 255) == 0xf8);
    place_code();
    c = s; runs++; tested[O_X87]++;
    memcpy((void *)WIN, win0, WINSZ);
    if (hash_mode) { if (trans) return; if (!interp_run(&c, &in, INSN + code_len)) { printf("decode hỏng "); show_code(); printf("\n"); return; } print_hash(runs, O_X87, &c); return; }
    run_native(&s);
    if (rem) for (int k = 0; k < 2000 && nc.fx[3] & 4; k++) { // CPU làm từng đoạn, interp làm một lần
        Cpu t = s; u16 sw_; memcpy(&sw_, nc.fx + 2, 2);
        t.fsw = sw_ & 0x477f; t.ftop = sw_ >> 11 & 7; t.ftag = nc.fx[4];
        for (int r = 0; r < 8; r++) { F80 f; memcpy(&f.m, nc.fx + 32 + 16 * r, 8); memcpy(&f.se, nc.fx + 40 + 16 * r, 2); st_set(&t, (t.ftop + r) & 7, f); }
        run_native(&t);
    }
    memcpy(win1, (void *)WIN, WINSZ);
    memcpy((void *)WIN, win0, WINSZ);
    if (!interp_run(&c, &in, INSN + code_len)) { bad++; report(O_X87, "decode hỏng"); return; }
    memcpy(win2, (void *)WIN, WINSZ);
    for (int k = 0; k < n; k++) if (kinds[k] == 0xd930 || kinds[k] == 0xdd30) { memset(win1 + 64 + 112 * k + 12, 0, 16); memset(win2 + 64 + 112 * k + 12, 0, 16); } // địa chỉ lệnh và dữ liệu lần cuối: không giữ
    u16 cw, sw_; memcpy(&cw, nc.fx, 2); memcpy(&sw_, nc.fx + 2, 2);
    u32 mine = (c.fsw & 0x477f) | c.ftop << 11, mask = trans ? 0x3c5f & ~0x3au : 0x7f7f;
    if (trans) mask |= 0x4500 & (((last & 255) == 0xf2 || (last & 255) >= 0xfb) ? 0x400 : 0);
    const char *what = NULL;
    if (c.rip != INSN + code_len) { what = msg; snprintf(msg, sizeof msg, "rip"); }
    if (!what && (cw != c.fcw || nc.fx[4] != c.ftag || (mine ^ sw_) & mask)) { what = msg; snprintf(msg, sizeof msg, "fcw %x fsw %x tag %x, CPU %x %x %x (trước %x %x %x)", c.fcw, mine, c.ftag, cw, sw_, nc.fx[4], s.fcw, (s.fsw & 0x477f) | s.ftop << 11, s.ftag); }
    for (int r = 0; r < 8 && !what; r++) {
        int ph = (c.ftop + r) & 7; F80 a = st_of(&c, ph), b = { 0, 0 };
        if (!(c.ftag >> ph & 1)) continue;
        memcpy(&b.m, nc.fx + 32 + 16 * r, 8); memcpy(&b.se, nc.fx + 40 + 16 * r, 2);
        if (trans ? !close80(a, b, last) : a.m != b.m || a.se != b.se) {
            F80 x = st_of(&s, s.ftop), y = st_of(&s, (s.ftop + 1) & 7);
            what = msg; snprintf(msg, sizeof msg, "st%d = %04x:%016llx, CPU %04x:%016llx (st0 %04x:%016llx, st1 %04x:%016llx, fcw %x)", r, a.se, (unsigned long long)a.m, b.se, (unsigned long long)b.m, x.se, (unsigned long long)x.m, y.se, (unsigned long long)y.m, s.fcw);
        }
    }
    if (!what && memcmp(c.r, nc.r, 128)) { what = msg; snprintf(msg, sizeof msg, "thanh ghi thường"); }
    if (!what && (cpu_eflags(&c) ^ nc.flags) & 0xcc5) { what = msg; snprintf(msg, sizeof msg, "cờ %x, CPU %llx", cpu_eflags(&c), (unsigned long long)nc.flags); }
    if (!what && memcmp(win1, win2, WINSZ)) {
        int o = 0; while (win1[o] == win2[o]) o++;
        o &= ~7; F80 x = st_of(&s, s.ftop); u64 a, b; memcpy(&a, win2 + o, 8); memcpy(&b, win1 + o, 8);
        what = msg; snprintf(msg, sizeof msg, "bộ nhớ +%d (lệnh %d): %016llx, CPU %016llx (st0 %04x:%016llx, fcw %x)", o - 64, (o - 64) / 112, (unsigned long long)a, (unsigned long long)b, x.se, (unsigned long long)x.m, s.fcw);
    }
    if (what) { bad++; report(O_X87, msg); }
}

// ---- lệnh không so được với CPU: kiểm bằng tay ----
static void on_trap(int sig) { siglongjmp(trap_jb, 100 + sig); }
static void expect(int op, bool ok, const char *what) { runs++; tested[op]++; if (!ok) { bad++; report(op, what); } }
static int run_bytes(Cpu *c, const char *hex) { // 0 xong, 2 die, 100 + tín hiệu
    code_len = 0; for (; *hex; hex += 2) { char t[3] = { hex[0], hex[1], 0 }; byte((int)strtol(t, NULL, 16)); }
    memset((void *)(INSN + code_len), 0xcc, 16);
    memcpy((void *)INSN, code, code_len);
    c->rip = INSN;
    Insn in; int r;
    trap_on = 1;
    if (!(r = sigsetjmp(trap_jb, 1))) { decode((const u8 *)INSN, INSN, &in); execute(c, &in, INSN + in.len); }
    trap_on = 0;
    return r;
}
static void by_hand(void) {
    Cpu c; memset(&c, 0, sizeof c);
    struct sigaction sa; memset(&sa, 0, sizeof sa); sa.sa_handler = on_trap; sa.sa_flags = SA_NODEFER;
    sigaction(SIGFPE, &sa, NULL); sigaction(SIGTRAP, &sa, NULL); sigaction(SIGILL, &sa, NULL);
    c.r[RAX] = 5; c.r[RDX] = 0; c.r[RCX] = 0;
    expect(O_DIV, run_bytes(&c, "f7f1") == 100 + SIGFPE && c.rip == INSN && c.r[RAX] == 5, "chia 0 phải báo SIGFPE và giữ nguyên thanh ghi");
    c.r[RDX] = 9; c.r[RCX] = 9;
    expect(O_DIV, run_bytes(&c, "48f7f1") == 100 + SIGFPE, "tràn thương 128/64");
    c.r[RAX] = 0x80000000; c.r[RDX] = 0xffffffff; c.r[RCX] = 0xffffffff;
    expect(O_IDIV, run_bytes(&c, "f7f9") == 100 + SIGFPE, "INT_MIN / -1");
    c.r[RAX] = 1ull << 63; c.r[RDX] = ~0ull; c.r[RCX] = ~0ull;
    expect(O_IDIV, run_bytes(&c, "48f7f9") == 100 + SIGFPE, "INT64_MIN / -1");
    c.r[RAX] = 0; c.r[RDX] = 1ull << 63;
    expect(O_IDIV, run_bytes(&c, "48f7f9") == 100 + SIGFPE, "-2^127 / -1");
    c.r[RAX] = 0x8000; expect(O_IDIV, run_bytes(&c, "f6f9") == 100 + SIGFPE, "AX = -32768 / CL = -1");
    c.r[RAX] = 0; c.r[RDX] = 0x80000000; expect(O_IDIV, run_bytes(&c, "f7f9") == 100 + SIGFPE, "-2^63 / -1 cỡ 32 bit");
    expect(O_INT3, run_bytes(&c, "cc") == 100 + SIGTRAP && c.rip == INSN, "INT3 phải báo SIGTRAP tại chính lệnh đó");
    expect(O_UD2, run_bytes(&c, "0f0b") == 100 + SIGILL && c.rip == INSN && c.trap == 0xC000001D, "UD2 phải báo SIGILL");
    expect(O_BAD, run_bytes(&c, "06") == 100 + SIGILL && c.rip == INSN && c.trap == 0xC000001D, "lệnh lạ phải báo SIGILL");
    expect(O_NATIVE, run_bytes(&c, "f478563412") == 0 && natives == 0x12345678 && c.rip == INSN + 5, "HLT phải gọi native_call với đúng số");
    c.r[RAX] = 0; expect(O_CPUID, run_bytes(&c, "0fa2") == 0 && c.r[RAX] >= 1 && (u32)c.r[RBX] == 0x756e6547 && c.rip == INSN + 2, "lá 0");
    for (int on = 1; on >= 0; on--) { // VG_AVX=0 phải giấu hết những gì cần hệ điều hành lưu YMM
        bool was = cpu_avx; cpu_avx = on;
        c.r[RAX] = 1; run_bytes(&c, "0fa2");
        u32 avx = 1u << 12 | 1u << 26 | 1u << 27 | 1u << 28 | 1u << 29, yes = 1u << 0 | 1u << 1 | 1u << 9 | 1u << 13 | 1u << 19 | 1u << 20 | 1u << 22 | 1u << 23 | 1u << 25 | 1u << 30;
        expect(O_CPUID, (c.r[RCX] & avx) == (on ? avx : 0) && (c.r[RCX] & yes) == yes && (c.r[RDX] & 0x7008100) == 0x7008100, "lá 1");
        c.r[RAX] = 7; c.r[RCX] = 0; run_bytes(&c, "0fa2"); expect(O_CPUID, !(c.r[RBX] & 0xdc230000) && (c.r[RBX] >> 5 & 1) == (u64)on && (c.r[RBX] & 0x20040108) == 0x20040108 && !(c.r[RCX] & 0x700), "lá 7");
        c.r[RAX] = 13; c.r[RCX] = 0; run_bytes(&c, "0fa2"); expect(O_CPUID, on ? c.r[RAX] == 7 && c.r[RBX] == 832 && c.r[RCX] == 832 : !c.r[RAX], "lá 13");
        c.r[RAX] = 13; c.r[RCX] = 2; run_bytes(&c, "0fa2"); expect(O_CPUID, on ? c.r[RAX] == 256 && c.r[RBX] == 576 : !c.r[RAX], "lá 13, phần 2");
        c.r[RAX] = 13; c.r[RCX] = 1; run_bytes(&c, "0fa2");
        expect(O_CPUID, (c.r[RAX] & 4) == (on ? 4u : 0u), "CPUID XGETBV(1)");
        c.r[RDI] = WIN;
        if (on) {
            c.r[RCX] = 1ull << 32;
            expect(O_XGETBV, !run_bytes(&c, "0f01d0") && c.r[RAX] == 7 && !c.r[RDX], "XCR0 ignores high RCX");
            c.fcw = 0x37f;
            for (int high = 0; high < 2; high++) {
                c.yh[15].q[1] = high;
                c.r[RCX] = 1;
                expect(O_XGETBV, !run_bytes(&c, "0f01d0") && c.r[RAX] == (high ? 6u : 2u) && !c.r[RDX], "XINUSE YMM");
                u64 in_use = c.r[RAX];
                memset((void *)WIN, 0, 832); c.r[RAX] = 7;
                expect(O_XSAVE, !run_bytes(&c, "0fae27") && *(u64 *)(WIN + 512) == in_use, "XINUSE vs XSAVE");
            }
            c.yh[15].q[1] = 0;
        } else {
            const char *illegal[] = { "0f01d0", "0fae27", "0fae2f", "0fae37", "0fc727", "c5f877", "c5fc1007", "c5f8ae17" };
            c.r[RCX] = 0;
            for (size_t k = 0; k < sizeof illegal / sizeof *illegal; k++)
                expect(O_UD2, run_bytes(&c, illegal[k]) == 100 + SIGILL && c.trap == 0xC000001D && c.rip == INSN, illegal[k]);
            c.r[RAX] = 0xf0; c.r[RCX] = 0xff;
            expect(O_ANDN, !run_bytes(&c, "c4e278f2c1") && c.r[RAX] == 15, "BMI remains available without AVX");
        }
        c.r[RCX] = 2; c.r[RAX] = 123; c.r[RDX] = 456;
        expect(O_XGETBV, run_bytes(&c, "0f01d0") == 100 + SIGILL && c.trap == (on ? 0xC0000005 : 0xC000001D)
            && c.rip == INSN && c.r[RAX] == 123 && c.r[RDX] == 456, "XGETBV fault preserves registers");
        cpu_avx = was;
    }
    c.r[RAX] = 0x80000001; run_bytes(&c, "0fa2"); expect(O_CPUID, (c.r[RCX] & 1) && (c.r[RDX] >> 29 & 1), "lá 80000001");
    run_bytes(&c, "0f31"); u64 t0 = c.r[RDX] << 32 | c.r[RAX]; usleep(20000); c.r[RCX] = 99; run_bytes(&c, "0f01f9"); u64 t1 = c.r[RDX] << 32 | c.r[RAX];
    expect(O_RDTSC, t1 > t0 && t1 - t0 > 40000000 && t1 - t0 < 1000000000, "chạy cỡ 2,5 GHz"); expect(O_RDTSCP, c.r[RCX] == 0 && c.rip == INSN + 3, "ecx");
    // Lệnh phải thành ngoại lệ: mã Windows, và rip so với đầu lệnh
    static const struct { const char *hex; u32 code; int at; } traps[] = {
        { "cd29", 0xC0000409, 0 }, { "cd2d", 0x80000003, 2 }, { "cd03", 0x80000003, 1 }, { "cd80", 0xC0000005, 0 }, { "f1", 0x80000004, 1 }, { "0f05", 0xC000001D, 0 },
        { "fa", 0xC0000096, 0 }, { "0f32", 0xC0000096, 0 }, { "ec", 0xC0000096, 0 }, { "0f22c0", 0xC0000096, 0 }, { "0f0117", 0xC0000096, 0 },
        { "f090", 0xC000001E, 0 }, { "f001c0", 0xC000001E, 0 }, { "f08907", 0xC000001E, 0 }, { "f03907", 0xC000001E, 0 }, { "f00fa307", 0xC000001E, 0 },
        { "8fe878c0c001", 0xC000001D, 0 }, { "0f5007", 0xC000001D, 0 }, { "660fd707", 0xC000001D, 0 }, { "660fc50701", 0xC000001D, 0 }, { "0fb9c0", 0xC000001D, 0 }, { "66c5f877", 0xC000001D, 0 }, { "c5fc1007", 0, 0 },
        { "6666666666666666666666666666666690", 0xC0000005, 0 }, { "2e2e2e2e2e2e2e2e2e2e2e2e0f1f4000", 0xC0000005, 0 }, { "2e2e2e2e2e2e2e2e2e2e2e0f1f4000", 0, 0 } };
    c.r[RDI] = c.r[RAX] = WIN;
    for (size_t k = 0; k < sizeof traps / sizeof *traps; k++) {
        c.trap = 0; int r = run_bytes(&c, traps[k].hex);
        expect(O_UD2, traps[k].code ? r == 100 + SIGILL && c.trap == traps[k].code && c.rip == INSN + (u64)traps[k].at : r == 0, traps[k].hex);
    }
    stub_low = INSN + 1; expect(O_UD2, run_bytes(&c, "f4") == 100 + SIGILL && c.trap == 0xC0000096, "HLT ngoài vùng cửa API"); stub_low = 0;
    // Thanh ghi đoạn: giá trị của Windows
    c.r[RAX] = c.r[RCX] = ~0ull; run_bytes(&c, "8cc8"); expect(O_MOV, c.r[RAX] == 0x33, "mov eax, cs"); run_bytes(&c, "668ce1"); expect(O_MOV, c.r[RCX] == 0xffffffffffff0053, "mov cx, fs");
    memset((void *)WIN, 0xff, 64); run_bytes(&c, "488c1f"); expect(O_MOV, *(u32 *)WIN == 0xffff002b, "mov [rdi], ds chỉ ghi 2 byte");
    expect(O_NOP, run_bytes(&c, "8ed8") == 0 && run_bytes(&c, "8ec8") == 100 + SIGILL, "mov ds, eax được; mov cs, eax thì không");
    c.r[RSP] = WIN + 64; run_bytes(&c, "0fa8"); expect(O_PUSH, c.r[RSP] == WIN + 56 && *(u64 *)(WIN + 56) == 0x2b, "push gs"); run_bytes(&c, "0fa1"); expect(O_LEA, c.r[RSP] == WIN + 64, "pop fs");
    c.r[RCX] = 0x53; run_bytes(&c, "0f03c1"); expect(O_LAR, (c.nzcv & FZ) && c.r[RAX] == 0x3c00, "lsl"); run_bytes(&c, "0f02c1"); expect(O_LAR, c.r[RAX] == 0x40f300, "lar");
    c.r[RCX] = 0x33; run_bytes(&c, "0f00e9"); expect(O_LAR, !(c.nzcv & FZ), "verw trên đoạn mã"); run_bytes(&c, "0f00e1"); expect(O_LAR, c.nzcv & FZ, "verr"); c.r[RCX] = 0x77; run_bytes(&c, "0f02c1"); expect(O_LAR, !(c.nzcv & FZ), "selector lạ");
    c.ftag = 0xff; run_bytes(&c, "0f77"); expect(O_EMMS, !c.ftag, "emms");
    u64 any = 0; for (int k = 0; k < 40; k++) { run_bytes(&c, k & 1 ? "480fc7f0" : "480fc7f8"); expect(k & 1 ? O_RDRAND : O_RDSEED, (c.nzcv & FC) && c.r[RAX] != any, "phải khác lần trước và CF = 1"); any = c.r[RAX]; }
    // Vấp trang cấm: trạng thái phải còn nguyên như trước lệnh
    sigaction(SIGSEGV, &sa, NULL);
    u8 *ro = (u8 *)(AREA + 0xf000); memset(ro - 64, 0x11, 128); mprotect(ro, 0x1000, PROT_READ);
    static const char *const rmw[] = { "8317ff", "831fff", "d117", "fe07", "f0ff07", "f04883170f", "0fa50f", "0fc107", "8f07", "f00fb10f", "0fab07", "f7df", "f71f" };
    for (int k = 0; k < 13; k++) {
        Cpu b = { .r = { [RAX] = 3, [RCX] = 5, [RDI] = (u64)ro, [RSP] = WIN + 64, [RSI] = WIN }, .nzcv = FC | FV, .pf = 1, .fcw = 0x37f, .mxcsr = 0x1f80 }, a = b;
        if (k == 11) continue; // neg edi: không chạm bộ nhớ
        int r = run_bytes(&a, rmw[k]);
        expect(O_ADC, r == 100 + SIGSEGV && !memcmp(a.r, b.r, 128) && a.nzcv == b.nzcv && a.pf == b.pf && a.rip == INSN, rmw[k]);
    }
    c.r[RDI] = (u64)ro - 1; expect(O_INC, run_bytes(&c, "f0ff07") == 100 + SIGSEGV && ro[-1] == 0x11, "lock inc vắt sang trang cấm");
    alarm(5); c.r[RDI] = AREA + 0x9000 + 15; expect(O_INC, run_bytes(&c, "f0ff07") == 0, "khoá chung không được kẹt lại sau lỗi"); alarm(0);
    c.r[RDI] = (u64)ro - 40; c.r[RSI] = WIN; c.r[RCX] = 100; c.df = 0; run_bytes(&c, "f3a4"); expect(O_MOVS, c.r[RCX] == 60 && c.r[RDI] == (u64)ro && c.r[RSI] == WIN + 40, "rep movsb dừng đúng ở mép trang");
    c.r[RDI] = (u64)ro - 40; c.r[RCX] = 100; run_bytes(&c, "f3aa"); expect(O_STOS, c.r[RCX] == 60 && c.r[RDI] == (u64)ro, "rep stosb dừng đúng ở mép trang");
    { // REP MOVS mà đích gối sau nguồn, và REPE CMPS: so với cách làm từng phần tử một
        static u8 want[9000]; static const char *mv[4] = { "f3a4", "f366a5", "f3a5", "f348a5" }, *cp[4] = { "f3a6", "f366a7", "f3a7", "f348a7" };
        u8 *w = (u8 *)ro - 12000; bool same = true, stop = true;
        for (int t = 0; t < 4000; t++) {
            u32 q = (u32)t * 2654435761u; int lg = t & 3, n = 1 << lg, dist = 1 + (int)(q >> 8) % (t & 4 ? 40 : 5000), cnt = (int)(q >> 20) % (3000 / n) + 1, off = (int)(q >> 4) % 1000;
            for (int k = 0; k < 9000; k++) want[k] = w[k] = (u8)(k * 7 + (k >> 8) + t);
            for (int k = 0; k < cnt; k++) { u64 v = 0; memcpy(&v, want + off + k * n, (size_t)n); memcpy(want + off + dist + k * n, &v, (size_t)n); }
            c.r[RSI] = (u64)w + (u64)off; c.r[RDI] = c.r[RSI] + (u64)dist; c.r[RCX] = (u64)cnt; c.df = 0; run_bytes(&c, mv[lg]);
            same &= !c.r[RCX] && c.r[RSI] == (u64)w + (u64)(off + cnt * n) && !memcmp(w, want, 9000);
            int at = (int)(q >> 12) % cnt, len = cnt > 1500 / n ? 1500 / n : cnt; at %= len;
            memcpy(w + 4000, w + off, 1600); bool cut = t & 8; if (cut) w[4000 + at * n] ^= 0x55;
            c.r[RSI] = (u64)w + 4000; c.r[RDI] = (u64)want; memcpy(want, w + 4000, 1600); if (cut) want[at * n] ^= 0x55;
            c.r[RCX] = (u64)len; run_bytes(&c, cp[lg]);
            stop &= c.r[RCX] == (u64)(cut ? len - at - 1 : 0) && c.r[RSI] - (u64)w - 4000 == (u64)((cut ? at + 1 : len) * n) && !(c.nzcv >> 30 & 1) == cut;
        }
        expect(O_MOVS, same, "rep movs với đích gối sau nguồn"); expect(O_CMPS, stop, "repe cmps dừng đúng chỗ khác nhau đầu tiên");
    }
    mprotect(ro, 0x1000, PROT_NONE);
    *(u16 *)(ro - 2) = 0x8001; c.r[RDI] = (u64)ro - 2; expect(O_MOVSX, run_bytes(&c, "666307") == 0 && (u16)c.r[RAX] == 0x8001, "66 63 chỉ đọc 2 byte");
    c.x[1].q[0] = 0x80000000; c.x[1].q[1] = 0; c.r[RDI] = (u64)ro - 4; *(u32 *)(ro - 4) = 77; expect(O_V_MASKMOVD, run_bytes(&c, "c4e2712c07") == 0 && c.x[0].d[0] == 77 && !c.x[0].d[1], "vmaskmovps bỏ qua làn nằm ở trang cấm");
    for (int k = 0; k < 4; k++) c.x[1].d[k] = 1u << 31, c.x[2].d[k] = (u32)k;
    c.r[RDI] = (u64)ro - 8; memset(&c.x[0], 0, 16); *(u32 *)(ro - 8) = 5;
    expect(O_V_GATHER, run_bytes(&c, "c4e271900497") == 100 + SIGSEGV && c.x[0].d[0] == 5 && c.x[0].d[1] == 77 && !c.x[1].d[0] && !c.x[1].d[1] && c.x[1].d[2] >> 31, "gather vấp lỗi giữa chừng phải để lại phần đã làm");
    mprotect(ro, 0x1000, PROT_READ | PROT_WRITE);
    c.r[RDI] = WIN + 8; c.r[RAX] = 7; c.r[RDX] = 0; c.trap = 0; expect(O_XSAVE, run_bytes(&c, "0fae27") == 100 + SIGILL && c.trap == 0xC0000005, "XSAVE lệch hàng");
    memset((void *)WIN, 0, 1024); *(u64 *)(WIN + 512) = 1ull << 40; c.r[RDI] = WIN; expect(O_XRSTOR, run_bytes(&c, "0fae2f") == 100 + SIGILL && c.trap == 0xC0000005, "XRSTOR gặp phần không có");
    u8 *odd = (u8 *)(AREA + 0x9101); memcpy(odd, "\xff\xff\x00\x00", 5); c.r[RDI] = (u64)odd; // khoá lệch hàng
    run_bytes(&c, "f0ff07"); expect(O_INC, !memcmp(odd, "\x00\x00\x01\x00", 4), "lock inc lệch hàng");
    signal(SIGFPE, SIG_DFL); signal(SIGTRAP, SIG_DFL); signal(SIGILL, SIG_DFL); signal(SIGSEGV, SIG_DFL);
}

// XSAVE, XSAVEC so từng byte với CPU thật; XRSTOR đọc lại vùng do interp ghi, cả ở CPU thật lẫn ở interp
static void xsave_test(void) {
    Cpu s, c, d; Insn in; u8 *m = (u8 *)(WIN + 64);
    for (int round = 0; round < 600; round++) {
        memset(&s, 0, sizeof s);
        for (int k = 0; k < 16; k++) { s.r[k] = rnd_int(); s.x[k] = rnd_v(O_V_MOV); if (chance(70)) s.yh[k] = rnd_v(O_V_MOV); }
        rnd_x87(&s); for (int k = 0; k < 8; k++) st_set(&s, k, rnd_f80());
        s.mxcsr = 0x1f80 | (u32)below(4) << 13; s.gs = GSBASE; s.fs = fsbase; s.rip = INSN;
        s.r[RDI] = (u64)m; s.r[RAX] = (u64)below(8); s.r[RDX] = 0;
        bool packed = round & 1; u32 want = (u32)s.r[RAX];
        code_len = 0; if (packed) { byte(0x0f); byte(0xc7); byte(0x27); } else { byte(0x0f); byte(0xae); byte(0x27); }
        for (int k = 0; k < WINSZ; k++) win0[k] = (u8)rnd();
        memset(win0 + 64 + 512, 0, 64);
        { u32 mx = 0x1f80; memcpy(win0 + 64 + 24, &mx, 4); }
        place_code();
        c = s; runs++; tested[O_XSAVE]++; tested[O_XRSTOR]++;
        memcpy((void *)WIN, win0, WINSZ); interp_run(&c, &in, INSN + code_len); memcpy(win2, (void *)WIN, WINSZ);
        const char *what = NULL;
        u8 *b = win2 + 64;
        if (!hash_mode && has_avx) {
            memcpy((void *)WIN, win0, WINSZ); run_native(&s); memcpy(win1, (void *)WIN, WINSZ);
            u8 *a = win1 + 64; u32 bv = a[512] & b[512] & want;
            memcpy(a + 5, b + 5, 19); memcpy(a + 28, b + 28, 4); // địa chỉ lệnh cuối của x87, mặt nạ MXCSR
            if ((a[512] ^ b[512]) & 4) what = "bit AVX trong XSTATE_BV";
            if (packed && !(bv & 1)) memcpy(a, b, 24), memcpy(a + 32, b + 32, 128);
            a[512] = b[512];
            if (!what && memcmp(win1, win2, WINSZ)) { static char t[64]; int o = 0; while (win1[o] == win2[o]) o++; snprintf(t, sizeof t, "vùng XSAVE lệch ở +%d (rfbm %d)", o - 64, want); what = t; }
        }
        // Nạp lại vào một trạng thái khác
        for (int k = 0; k < 16; k++) { s.x[k] = rnd_v(O_V_MOV); s.yh[k] = rnd_v(O_V_MOV); }
        rnd_x87(&s); s.mxcsr = 0x1f80; s.r[RAX] = (u64)below(8); want = (u32)s.r[RAX];
        code_len = 0; byte(0x0f); byte(0xae); byte(0x2f); place_code();
        d = s; memcpy((void *)WIN, win2, WINSZ); interp_run(&d, &in, INSN + code_len); rest_mxcsr();
        if (!hash_mode && has_avx && !what) {
            memcpy((void *)WIN, win2, WINSZ); run_native(&s);
            u16 cw, sw_; memcpy(&cw, nc.fx, 2); memcpy(&sw_, nc.fx + 2, 2); u32 mx; memcpy(&mx, nc.fx + 24, 4);
            for (int k = 0; k < 16; k++) if (memcmp(&nc.ymm[2 * k], &d.x[k], 16) || memcmp(&nc.ymm[2 * k + 1], &d.yh[k], 16)) what = "YMM sau XRSTOR";
            if (cw != d.fcw || (sw_ & 0x7f7f) != ((d.fsw & 0x477f) | d.ftop << 11) || nc.fx[4] != d.ftag) what = "x87 sau XRSTOR";
            if ((mx ^ d.mxcsr) & 0xffff) what = "mxcsr sau XRSTOR";
        }
        if (what) { bad++; report(packed ? O_XSAVE : O_XRSTOR, what); }
        if (hash_mode) { memset(win2 + 64 + 5, 0, 27); d.mxcsr = 0; memcpy((void *)WIN, win2, WINSZ); print_hash(runs, O_XSAVE, &d); }
    }
}

// lock phải nguyên tử thật: nhiều luồng cùng đụng một ô
static void *hammer(void *arg) {
    (void)arg;
    Cpu c; memset(&c, 0, sizeof c);
    static const u8 t[6][8] = { { 0xf0, 0xff, 0x06 }, { 0xf0, 0x48, 0x0f, 0xc1, 0x4e, 0x08 }, { 0xf0, 0x66, 0x83, 0x46, 0x10, 0x01 }, { 0xf0, 0x48, 0x0f, 0xc7, 0x4e, 0x20 }, { 0xf0, 0x48, 0x0f, 0xc1, 0x4e, 0x30 }, { 0xf0, 0xff, 0x46, 0x31 } };
    Insn in[6];
    for (int k = 0; k < 6; k++) decode(t[k], (u64)t[k], &in[k]);
    c.r[RSI] = AREA + 0x9000;
    for (int k = 0; k < 40000; k++) {
        execute(&c, &in[0], 0);
        c.r[RCX] = 3; execute(&c, &in[1], 0);
        execute(&c, &in[2], 0);
        c.r[RCX] = 1ull << 40; execute(&c, &in[4], 0); execute(&c, &in[5], 0); // một lệnh thẳng hàng và một lệnh lệch hàng đè lên nhau
        do { c.r[RBX] = c.r[RAX] + 1; c.r[RCX] = c.r[RDX] - 1; execute(&c, &in[3], 0); } while (!(c.nzcv & FZ));
    }
    return NULL;
}
static void atomics(void) {
    pthread_t t[4]; u64 *m = (u64 *)(AREA + 0x9000);
    memset(m, 0, 64);
    tso = true; // đi luôn qua các rào thứ tự
    for (int k = 0; k < 4; k++) pthread_create(&t[k], NULL, hammer, NULL);
    for (int k = 0; k < 4; k++) pthread_join(t[k], NULL);
    code_len = 0;
    expect(O_INC, m[0] == 160000, "lock inc từ 4 luồng"); expect(O_XADD, m[1] == 480000, "lock xadd từ 4 luồng");
    expect(O_ADD, (m[2] & 0xffff) == (160000 & 0xffff) && !(m[2] >> 16), "lock add 16 bit từ 4 luồng"); expect(O_XADD, m[6] == (160000ull << 8) + (160000ull << 40), "lock thẳng hàng xen với lock lệch hàng"); expect(O_CMPXCHG16, m[4] == 160000 && m[5] == (u64)-160000, "lock cmpxchg16b từ 4 luồng");
}

static void crash(int sig, siginfo_t *si, void *u) {
    (void)u;
    char b[256]; int n = snprintf(b, sizeof b, "tín hiệu %d tại %p khi thử: ", sig, si->si_addr);
    for (int k = 0; k < code_len && n < 240; k++) n += snprintf(b + n, sizeof b - n, "%02x ", code[k]);
    b[n++] = '\n';
    if (write(1, b, n) < 0) _exit(3);
    _exit(2);
}

// ---- mã 32 bit: chạy lệnh ở chế độ tương thích của CPU thật (đoạn mã 0x23) rồi so với decode() và execute() khi wow_on bật ----
#ifdef __x86_64__
enum { S32 = 0x20001200, BACK64 = 0x20001300, IN32 = 0x20001340, INSN32 = 0x20001400 }; // S32: 8 thanh ghi, cờ; +0x40: kết quả; +0x80: rsp của máy; +0xc0: ngăn xếp tạm
void enter32(void); void exit32(void);
__asm__(".text\n.globl enter32\nenter32:\npush %rbx\npush %rbp\npush %r12\npush %r13\npush %r14\npush %r15\npushfq\n"
        "mov $0x20001280, %eax\nmov %rsp, (%rax)\nmov $0x2b, %ecx\nmov %ecx, %ds\nmov %ecx, %es\nmovl $0x20001340, 16(%rax)\nmovl $0x23, 20(%rax)\nljmpl *16(%rax)\n"
        ".globl exit32\nexit32:\nmov $0x20001280, %eax\nmov (%rax), %rsp\nxor %ecx, %ecx\nmov %ecx, %ds\nmov %ecx, %es\ncld\npopfq\npop %r15\npop %r14\npop %r13\npop %r12\npop %rbp\npop %rbx\nret\n");
static u8 *put32(u8 *p, const char *op, int n, u32 v) { memcpy(p, op, (size_t)n); memcpy(p + n, &v, 4); return p + n + 4; }
static const u8 modop[8] = { 0x05, 0x0d, 0x15, 0x1d, 0x25, 0x2d, 0x35, 0x3d }; // ModRM của [địa chỉ tuyệt đối] với từng thanh ghi
static u32 r32_(void) { u64 v = rnd(); switch (v >> 60) { case 0: return 0; case 1: return ~0u; case 2: return 0x80000000u; case 3: return (u32)v & 0xff; case 4: return 0x7fffffff; default: return (u32)v; } }
// {mã, có ModRM: 1 thanh ghi hay bộ nhớ, 2 chỉ bộ nhớ, 3 chỉ thanh ghi; nhóm /x cho phép (bit), cỡ hằng số: 9 là theo cỡ toán hạng, cờ không xác định}
typedef struct { const char *name; u8 n, op[2], rm, grp, imm; u32 undef; } Enc32;
static void by_mode32(long rounds) {
    static Enc32 t[600]; int n = 0;
    #define E(nm, ...) t[n++] = (Enc32){ nm, __VA_ARGS__ }
    for (int k = 0; k < 8; k++) { for (int j = 0; j < 4; j++) E("ALU", 1, { (u8)(k * 8 + j) }, 1, 0xff, 0, 0); E("ALU", 1, { (u8)(k * 8 + 4) }, 0, 0, 1, 0); E("ALU", 1, { (u8)(k * 8 + 5) }, 0, 0, 9, 0); }
    for (int k = 0; k < 8; k++) { E("INC", 1, { (u8)(0x40 + k) }, 0, 0, 0, 0); E("DEC", 1, { (u8)(0x48 + k) }, 0, 0, 0, 0); E("PUSH", 1, { (u8)(0x50 + k) }, 0, 0, 0, 0); E("POP", 1, { (u8)(0x58 + k) }, 0, 0, 0, 0); E("MOV", 1, { (u8)(0xb0 + k) }, 0, 0, 1, 0); E("MOV", 1, { (u8)(0xb8 + k) }, 0, 0, 9, 0); E("BSWAP", 2, { 0x0f, (u8)(0xc8 + k) }, 0, 0, 0, 0); }
    for (int k = 1; k < 8; k++) E("XCHG", 1, { (u8)(0x90 + k) }, 0, 0, 0, 0);
    static const u8 seg[4] = { 0x06, 0x0e, 0x16, 0x1e }; for (int k = 0; k < 4; k++) E("PUSH đoạn", 1, { seg[k] }, 0, 0, 0, 0);
    E("PUSHA", 1, { 0x60 }, 0, 0, 0, 0); E("POPA", 1, { 0x61 }, 0, 0, 0, 0); E("ARPL", 1, { 0x63 }, 1, 0xff, 0, 0); E("PUSH", 1, { 0x68 }, 0, 0, 9, 0); E("PUSH", 1, { 0x6a }, 0, 0, 1, 0);
    E("IMUL3", 1, { 0x69 }, 1, 0xff, 9, 0xd4); E("IMUL3", 1, { 0x6b }, 1, 0xff, 1, 0xd4);
    E("NHÓM1", 1, { 0x80 }, 1, 0xff, 1, 0); E("NHÓM1", 1, { 0x81 }, 1, 0xff, 9, 0); E("NHÓM1 82", 1, { 0x82 }, 1, 0xff, 1, 0); E("NHÓM1", 1, { 0x83 }, 1, 0xff, 1, 0);
    for (int k = 0x84; k < 0x8c; k++) E("MOV", 1, { (u8)k }, 1, 0xff, 0, 0);
    E("LEA", 1, { 0x8d }, 2, 0xff, 0, 0); E("POP m", 1, { 0x8f }, 2, 1, 0, 0); E("CBW", 1, { 0x98 }, 0, 0, 0, 0); E("CWD", 1, { 0x99 }, 0, 0, 0, 0); E("SAHF", 1, { 0x9e }, 0, 0, 0, 0);
    for (int k = 0xa0; k < 0xa4; k++) E("MOV moffs", 1, { (u8)k }, 0, 0, 8, 0);
    static const u8 str[] = { 0xa4, 0xa5, 0xa6, 0xa7, 0xaa, 0xab, 0xac, 0xad, 0xae, 0xaf }; for (size_t k = 0; k < sizeof str; k++) E("CHUỖI", 1, { str[k] }, 0, 0, 0, 0);
    E("TEST", 1, { 0xa8 }, 0, 0, 1, 0); E("TEST", 1, { 0xa9 }, 0, 0, 9, 0); E("DỊCH", 1, { 0xc0 }, 1, 0xff, 1, 0x800); E("DỊCH", 1, { 0xc1 }, 1, 0xff, 1, 0x800); for (int k = 0xd0; k < 0xd4; k++) E("DỊCH", 1, { (u8)k }, 1, 0xff, 0, 0x800);
    E("MOV", 1, { 0xc6 }, 1, 1, 1, 0); E("MOV", 1, { 0xc7 }, 1, 1, 9, 0); E("LEAVE", 1, { 0xc9 }, 0, 0, 0, 0); E("AAM", 1, { 0xd4 }, 0, 0, 1, 0x801); E("AAD", 1, { 0xd5 }, 0, 0, 1, 0x801); E("SALC", 1, { 0xd6 }, 0, 0, 0, 0); E("XLAT", 1, { 0xd7 }, 0, 0, 0, 0);
    E("DAA", 1, { 0x27 }, 0, 0, 0, 0x800); E("DAS", 1, { 0x2f }, 0, 0, 0, 0x800); E("AAA", 1, { 0x37 }, 0, 0, 0, 0x8c4); E("AAS", 1, { 0x3f }, 0, 0, 0, 0x8c4);
    E("TEST", 1, { 0xf6 }, 1, 3, 1, 0); E("TEST", 1, { 0xf7 }, 1, 3, 9, 0); E("NOT, MUL", 1, { 0xf6 }, 1, 0x3c, 0, 0xd4); E("NOT, MUL", 1, { 0xf7 }, 1, 0x3c, 0, 0xd4); E("INC", 1, { 0xfe }, 1, 3, 0, 0); E("INC, PUSH", 1, { 0xff }, 1, 0x43, 0, 0);
    for (int k = 0; k < 16; k++) { E("CMOV", 2, { 0x0f, (u8)(0x40 + k) }, 1, 0xff, 0, 0); E("SETCC", 2, { 0x0f, (u8)(0x90 + k) }, 1, 0xff, 0, 0); }
    static const u8 bt[4] = { 0xa3, 0xab, 0xb3, 0xbb }; for (int k = 0; k < 4; k++) E("BT", 2, { 0x0f, bt[k] }, 3, 0xff, 0, 0x8d4);
    E("BT", 2, { 0x0f, 0xba }, 1, 0xf0, 1, 0x8d4); E("SHLD", 2, { 0x0f, 0xa4 }, 1, 0xff, 1, 0x800); E("SHRD", 2, { 0x0f, 0xac }, 1, 0xff, 1, 0x800); E("IMUL2", 2, { 0x0f, 0xaf }, 1, 0xff, 0, 0xd4);
    static const u8 mv[] = { 0xb0, 0xb1, 0xb6, 0xb7, 0xbe, 0xbf, 0xc0, 0xc1 }; for (size_t k = 0; k < sizeof mv; k++) E("MOVZX, XADD", 2, { 0x0f, mv[k] }, 1, 0xff, 0, 0);
    E("CMPXCHG8B", 2, { 0x0f, 0xc7 }, 2, 2, 0, 0); E("BSF", 2, { 0x0f, 0xbc }, 1, 0xff, 0, 0x895); E("BSR", 2, { 0x0f, 0xbd }, 1, 0xff, 0, 0x895);
    E("RET", 1, { 0xc3 }, 0, 0, 0, 0); E("CALL", 1, { 0xe8 }, 0, 0, 7, 0); E("ENTER", 1, { 0xc8 }, 0, 0, 6, 0);
    #undef E
    if (!hash_mode) { u8 *b = (u8 *)(u64)BACK64; b[0] = 0x48; b[1] = 0xb8; u64 x = (u64)exit32; memcpy(b + 2, &x, 8); b[10] = 0xff; b[11] = 0xe0; }
    u8 *e = (u8 *)(u64)IN32; // vào: nạp cờ rồi 8 thanh ghi
    e = put32(e, "\xbc", 1, S32 + 0x20); *e++ = 0x9d;
    for (int k = 0; k < 8; k++) if (k != 4) { u8 o[2] = { 0x8b, modop[k] }; e = put32(e, (char *)o, 2, S32 + 4 * (u32)k); }
    e = put32(e, "\x8b\x25", 2, S32 + 16); e = put32(e, "\xe9", 1, INSN32 - ((u32)(u64)e + 5));
    wow_on = true;
    long done = 0, wrong = 0;
    for (long r = 0; r < rounds; r++) for (int k = 0; k < n; k++) {
        const Enc32 *q = &t[k]; u8 ins[24], *p = ins; u64 z = rnd(); u32 in[9], *io = (u32 *)(u64)S32, un = q->undef; static u8 m0[WINSZ], m1[WINSZ];
        bool o16 = z & 7 ? false : true, str_ = !strcmp(q->name, "CHUỖI"), rep = str_ && (z >> 3 & 1); int mem_reg = -1, idx = -1;
        if (!strcmp(q->name, "RET") || !strcmp(q->name, "CALL")) o16 = false;
        for (int j = 0; j < 8; j++) in[j] = r32_();
        in[4] = (u32)WIN + 512 + 4 * (z >> 8 & 15); in[8] = 0x202 | (u32)(z >> 16 & 0x8d5);
        for (int j = 0; j < WINSZ; j += 8) { u64 v = rnd(); memcpy(m0 + j, &v, 8); }
        if (o16) *p++ = 0x66;
        if (rep) *p++ = z >> 4 & 1 ? 0xf3 : 0xf2;
        bool a16 = !strcmp(q->name, "LEA") && (z >> 5 & 3) == 0; if (a16) *p++ = 0x67;
        memcpy(p, q->op, q->n); p += q->n;
        if (q->rm) {
            bool mem = q->rm == 2 || (q->rm == 1 && z >> 24 & 1); int g; do g = (int)(rnd() >> 40 & 7); while (!(q->grp >> g & 1));
            if (!mem) *p++ = (u8)(0xc0 | g << 3 | (rnd() >> 40 & 7));
            else if (a16) { int mod = (int)(rnd() >> 40) % 3, rm = (int)(rnd() >> 40 & 7); *p++ = (u8)(mod << 6 | g << 3 | rm); u64 d = rnd(); int dn = mod == 0 ? rm == 6 ? 2 : 0 : mod; memcpy(p, &d, 8); p += dn; }
            else { // [địa chỉ], [gốc + 8 bit], [gốc + chỉ số * hệ số + 32 bit]; tổng quấn vòng 32 bit
                u32 at = (u32)WIN + 256 + (u32)(rnd() >> 40 & 127), kind = (u32)(rnd() >> 40) % 3;
                do mem_reg = (int)(rnd() >> 40 & 7); while (mem_reg == 4);
                do idx = (int)(rnd() >> 40 & 7); while (idx == 4 || idx == mem_reg);
                if (kind == 0) { *p++ = (u8)(g << 3 | 5); memcpy(p, &at, 4); p += 4; mem_reg = idx = -1; }
                else if (kind == 1) { i8 d = (i8)(rnd() >> 40); in[mem_reg] = at - (u32)(i32)d; *p++ = (u8)(0x40 | g << 3 | mem_reg); *p++ = (u8)d; idx = -1; }
                else { int sc = (int)(rnd() >> 40 & 3); u32 d = r32_(); in[mem_reg] = at - d - (in[idx] << sc); *p++ = (u8)(0x80 | g << 3 | 4); *p++ = (u8)(sc << 6 | idx << 3 | mem_reg); memcpy(p, &d, 4); p += 4; }
            }
        }
        if (str_ || !strcmp(q->name, "XLAT")) { in[6] = (u32)WIN + 300; in[7] = (u32)WIN + 640; in[1] = (u32)(rnd() >> 40 & 15); in[3] = (u32)WIN; if (in[8] & 0x400 && rnd() >> 63) in[8] &= ~0x400u; }
        if (!strcmp(q->name, "LEAVE")) in[5] = (u32)WIN + 700;
        if (!strcmp(q->name, "ENTER")) in[5] = (u32)WIN + 700;
        u64 im = rnd(); int ni = q->imm == 9 ? o16 ? 2 : 4 : q->imm == 8 ? 4 : q->imm == 7 ? 4 : q->imm == 6 ? 3 : q->imm;
        if (q->imm == 8) im = WIN + 100;
        if (q->imm == 7) im = 0;
        if (q->imm == 6) im = (im & 0x7f) | (im >> 40 & 3) << 16;
        if (!strcmp(q->name, "AAM") && !(im & 0xff)) im = 10;
        memcpy(p, &im, 8); p += ni;
        int len = (int)(p - ins); u8 *c0 = (u8 *)(u64)INSN32; memcpy(c0, ins, (size_t)len);
        u32 land = INSN32 + (u32)len;
        if (!strcmp(q->name, "PUSH đoạn")) memset(m0 + in[4] - WIN - 4, 0, 4); // CPU đời mới chỉ ghi 2 byte, đời cũ ghi cả 4
        if (!strcmp(q->name, "RET")) memcpy(m0 + in[4] - WIN, &land, 4);
        u8 *a = c0 + len; // ra: cất thanh ghi, cờ, rồi nhảy xa về mã 64 bit
        for (int j = 0; j < 8; j++) { u8 o[2] = { 0x89, modop[j] }; a = put32(a, (char *)o, 2, S32 + 0x40 + 4 * (u32)j); }
        a = put32(a, "\xbc", 1, S32 + 0xf0); *a++ = 0x9c; a = put32(a, "\x8f\x05", 2, S32 + 0x60); a = put32(a, "\xea", 1, BACK64); *a++ = 0x33; *a++ = 0;
        memcpy((void *)WIN, m0, WINSZ); memcpy(io, in, 36);
        enter32();
        u32 out[9]; memcpy(out, io + 16, 36); memcpy(m1, (void *)WIN, WINSZ);
        memcpy((void *)WIN, m0, WINSZ);
        Cpu c; memset(&c, 0, sizeof c); x87_reset(&c); for (int j = 0; j < 8; j++) c.r[j] = in[j];
        c.mxcsr = 0x1f80; cpu_set_eflags(&c, in[8]); c.af = in[8] >> 4 & 1; c.rip = INSN32;
        Insn i; bool ok = decode(c0, INSN32, &i); const char *what = NULL; char msg[120];
        if (!ok || i.len != len) { what = msg; snprintf(msg, sizeof msg, "giải mã %d, dài %d thay vì %d", ok, i.len, len); }
        else {
            for (int guard_ = 0; guard_ < 40 && c.rip == INSN32; guard_++) execute(&c, &i, land);
            if (c.rip != land) what = "sai chỗ đáp";
            for (int j = 0; j < 8 && !what; j++) if (c.r[j] != out[j]) { what = msg; snprintf(msg, sizeof msg, "r%d = %llx, CPU %x (trước %x, eax %x, cờ %x)", j, (unsigned long long)c.r[j], out[j], in[j], in[0], in[8]); }
            if (i.op >= O_ROL && i.op <= O_SAR) { u32 cnt = (i.sk == K_I ? (u32)i.imm : in[1]) & 31; if (cnt == 1 || !cnt) un = 0; if (cnt >= 8u * i.size) un |= 1; }
            if ((i.op == O_SHLD || i.op == O_SHRD)) { u32 cnt = (u32)i.imm & 31; if (cnt > 8u * i.size) continue; if (!cnt) un = 0; }
            if (i.op == O_NOT || i.op == O_NEG) un = 0;
            u32 f = (cpu_eflags(&c) ^ out[8]) & 0xcc5 & ~un;
            if (!what && f) { what = msg; snprintf(msg, sizeof msg, "cờ %x, CPU %x (trước %x, eax %x, ecx %x)", cpu_eflags(&c), out[8], in[8], in[0], in[1]); }
            if (!what && memcmp((void *)WIN, m1, WINSZ)) what = "bộ nhớ";
        }
        done++; runs++; tested[i.op]++; compared32[i.op]++;
        if (what) { bad++; failed[i.op]++; if (wrong++ < 12) { printf("SAI 32 bit %s [", q->name); for (int j = 0; j < len; j++) printf("%02x ", ins[j]); printf("]: %s\n", what); } }
    }
    wow_on = false;
    printf("mã 32 bit: %ld lệnh, %ld sai\n", done, wrong);
}
#endif

int main(int argc, char **argv) {
    bool only87 = false;
    if (argc > 1 && !strcmp(argv[1], "--hash")) { hash_mode = true; argc--; argv++; }
    if (argc > 1 && !strcmp(argv[1], "--x87")) { only87 = true; argc--; argv++; }
    long rounds = argc > 1 ? atol(argv[1]) : 0;
    if (argc > 2) seed = strtoull(argv[2], NULL, 0);
#ifndef __x86_64__
    hash_mode = true;
#endif
    if (!rounds) rounds = hash_mode ? 40 : 200;
#ifdef __x86_64__
    has_avx = __builtin_cpu_supports("avx2") && __builtin_cpu_supports("fma") && __builtin_cpu_supports("bmi2");
#else
    has_avx = true;
#endif
    decode_init(); make_table();
    int fl = MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED;
    if (mmap((void *)CODE, 0x2000, PROT_READ | PROT_WRITE | PROT_EXEC, fl, -1, 0) == MAP_FAILED || mmap((void *)AREA, 0x10000, PROT_READ | PROT_WRITE, fl, -1, 0) == MAP_FAILED) { perror("mmap"); return 1; }
    static u8 alt[65536]; stack_t ss = { .ss_sp = alt, .ss_size = sizeof alt }; sigaltstack(&ss, NULL);
    struct sigaction sa; memset(&sa, 0, sizeof sa); sa.sa_sigaction = crash; sa.sa_flags = SA_SIGINFO | SA_ONSTACK;
    sigaction(SIGSEGV, &sa, NULL); sigaction(SIGILL, &sa, NULL); sigaction(SIGBUS, &sa, NULL);
#ifdef __x86_64__
    if (!hash_mode) {
        sigaction(SIGFPE, &sa, NULL); sigaction(SIGTRAP, &sa, NULL); sigaction(SIGILL, &sa, NULL);
        syscall(SYS_arch_prctl, 0x1001 /* ARCH_SET_GS */, GSBASE); syscall(SYS_arch_prctl, 0x1003 /* ARCH_GET_FS */, &fsbase);
        *(u64 *)(CELL + 8) = (u64)native_exit;
    }
#endif
    for (long r = 0; r < rounds; r++) {
        for (int k = 0; k < encs && !only87; k++) one(&enc[k]);
        for (int k = 0; k < (hash_mode ? 100 : 200); k++) x87_one(k & 1);
    }
    if (!only87) xsave_test();
    by_hand();
    atomics();
    if (hash_mode) { if (bad) fprintf(stderr, "cpu_diff: phần kiểm bằng tay sai %ld\n", bad); return bad != 0; }
#ifdef __x86_64__
    if (!only87) by_mode32(rounds);
#endif
    const char *csv = getenv("VG_CPU_COVERAGE");
    if (csv && *csv) {
        FILE *f = fopen(csv, "w");
        if (!f) { perror(csv); return 2; }
        fprintf(f, "op,observed,compared64,compared32,skipped_prep64,skipped_undefined64,failed\n");
        for (int k = 0; k < O_COUNT; k++)
            fprintf(f, "%s,%ld,%ld,%ld,%ld,%ld,%ld\n", op_name[k], tested[k], compared[k], compared32[k], skipped_prep[k], undefined_result[k], failed[k]);
        int err = ferror(f);
        if (fclose(f) || err) { perror(csv); return 2; }
    }
    int n = 0;
    for (int k = 0; k < O_COUNT; k++) if (!tested[k]) printf("%s%s", n++ ? " " : "chưa thử: ", op_name[k]);
    if (n) printf("\n");
    n = 0;
    for (int k = 0; k < O_COUNT; k++) if (failed[k]) { if (!n++) printf("%-12s %10s %10s\n", "lệnh", "đã thử", "sai"); printf("%-12s %10ld %10ld\n", op_name[k], tested[k], failed[k]); }
    printf("cpu_diff: %ld lệnh, %ld sai\n", runs, bad);
    return bad != 0;
}
