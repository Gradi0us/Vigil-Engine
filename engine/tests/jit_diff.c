// So bộ dịch ARM64 (jit.c) với bộ chạy từng lệnh (interp.c): sinh mã x86-64 ngẫu nhiên, chạy hai cách từ cùng trạng thái rồi so mọi thứ.
//
//   jit_diff              chạy hết
//   jit_diff one TT HẠT [LỆCH]   chạy lại một ca, in từng lệnh (TT là số tiến trình, HẠT là số in ở dòng lỗi, LỆCH là chỗ đặt mã)
//   jit_diff bench        số lệnh ARM trên mỗi lệnh x86 ở vài vòng lặp nóng
//   jit_diff iat          gọi qua ô lệch hàng, đổi đích, gỡ mã và lỗi trang
//   jit_diff x15          vi sai và số từ ARM64 trên các cạnh R15
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "../nt.h"
#include "../toi_uu.h"
#include "../frame_log.h"
#include "../arm_caps.h"
#include <signal.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <time.h>
#include <ucontext.h>
#include <unistd.h>

bool use_jit = true, tso, trace_api;
_Atomic u64 blocks_made, insns_made, host_bytes;
extern u32 jit_loop_turns, jit_loop_words; // jit.c: số lệnh ARM của một vòng lặp
extern u32 jit_hot_words; // jit.c: số lệnh trên đường chính của khối vừa dịch
void native_call(Cpu *c, u32 k) { (void)k; c->rip = *(u64 *)c->r[RSP]; c->r[RSP] += 8; c->r[RAX] += 7; c->native++; }
static u64 plus_seven(Cpu *c) { // như native_call ở trên nhưng theo kiểu hàm API: jit gọi thẳng. Phá mọi thanh ghi mà C được phép phá
#ifdef __aarch64__
    __asm__ volatile("mov x4, #1\nmov x5, #2\nmov x9, #3\nmov x15, #4\nmov x16, #5\nmov x17, #6\nmovi v16.16b, #7\nmovi v23.16b, #8\nmovi v31.16b, #9\n" ::: "x4", "x5", "x9", "x15", "x16", "x17", "v16", "v23", "v31");
#endif
    return c->r[RAX] + 7;
}
void wow_native(Cpu *c, u32 k) { (void)k; c->rip = *(u32 *)c->r[RSP]; c->r[RSP] += 4; c->r[RAX] = (u32)(c->r[RAX] + 7); c->native++; }
const char *native_info(u32 k, void **fn);
const char *native_info(u32 k, void **fn) { u64 (*f)(Cpu *) = plus_seven; memcpy(fn, &f, sizeof f); return k == 2 ? "plus_seven" : k == 3 ? "EnterCriticalSection" : k == 4 ? "TryEnterCriticalSection" : NULL; }
bool jit_run(Cpu *c, bool call);
void jit_drop(u64 at, u64 bytes);
void jit_thread_free(Cpu *c);
_Noreturn void die(const char *f, ...) { va_list a; va_start(a, f); vprintf(f, a); va_end(a); printf("\n"); fflush(stdout); _exit(3); }

enum { DATA = 8192, CODE = 1 << 20, MID = DATA / 2 };
static u8 *arena, *data, *code; // cùng một vùng: mã đi trước, dữ liệu theo sau, nên địa chỉ tính theo RIP với tới
static u8 init[DATA], after[DATA];
// Để thử việc lưu mã ra đĩa (VIGIL_OPT=cpu.cache=1): cả vùng mã đóng vai một module. Chạy hai lần liền thì lần sau dùng lại khối của lần trước
extern _Atomic u64 cache_hits, cache_saved;
char vg_root[1024];
static Module fixture = { .name = "fixture.exe", .size = CODE };
Module *module_at(u64 a) { return a - fixture.base < fixture.size ? &fixture : NULL; }
static u64 END;
static u64 rng;
static u32 rnd(u32 n) { rng ^= rng << 13; rng ^= rng >> 7; rng ^= rng << 17; return (u32)((rng * 0x2545f4914f6cdd1dull) >> 33) % n; }
static u64 rnd64(void) { return (u64)rnd(1u << 31) << 40 ^ (u64)rnd(1u << 31) << 20 ^ rnd(1u << 31); }
static sigjmp_buf jb;
static u64 fault_at, fault_word;
static void on_signal(int s, siginfo_t *si, void *u) {
    (void)si;
    fault_at = ((ucontext_t *)u)->uc_mcontext.pc; fault_word = s == SIGILL ? *(u32 *)fault_at : 0;
    siglongjmp(jb, s);
}

// ---- cờ ----
enum { C_ = 1, Z_ = 2, S_ = 4, O_ = 8, P_ = 16, ALL = 31 };
static int uses(const Insn *i) {
    static const u8 cc[8] = { O_, C_, Z_, C_ | Z_, S_, P_, S_ | O_, Z_ | S_ | O_ };
    switch (i->op) {
    case O_ADC: case O_SBB: case O_RCL: case O_RCR: case O_CMC: case O_ADCX: return C_;
    case O_ADOX: return O_;
    case O_JCC: case O_SETCC: case O_CMOV: return cc[i->cond >> 1];
    case O_PUSHF: return ALL;
    case O_LAHF: return ALL & ~O_;
    case O_X87: return i->modrm >= 0xc0 ? ALL : 0;
    default: return 0;
    }
}
static int sets(const Insn *i) { // cờ có giá trị xác định sau lệnh
    int m = i->size == 8 ? 63 : 31;
    switch (i->op) {
    case O_ADD: case O_OR: case O_ADC: case O_SBB: case O_AND: case O_SUB: case O_XOR: case O_CMP: case O_TEST: case O_NEG: case O_CMPXCHG: case O_XADD:
    case O_TZCNT: case O_LZCNT: case O_POPCNT: case O_V_COMISS: case O_V_COMISD: case O_V_PTEST: case O_V_TESTPS: case O_V_TESTPD: return ALL;
    case O_ANDN: case O_BLSI: case O_BLSMSK: case O_BLSR: case O_BZHI: return ALL & ~P_;
    case O_BEXTR: return Z_ | C_ | O_;
    case O_ADCX: return C_;
    case O_ADOX: return O_;
    case O_LAR: return Z_;
    case O_V_PCMPESTRM: case O_V_PCMPESTRI: case O_V_PCMPISTRM: case O_V_PCMPISTRI: return ALL;
    case O_CMPS: case O_SCAS: return i->rep ? 0 : ALL;
    case O_INC: case O_DEC: return ALL & ~C_;
    case O_MUL: case O_IMUL: case O_IMUL2: case O_IMUL3: return C_ | O_;
    case O_BSF: case O_BSR: return Z_;
    case O_BT: case O_BTS: case O_BTR: case O_BTC: case O_CLC: case O_STC: case O_CMC: return C_;
    case O_SAHF: return ALL & ~O_;
    case O_SHL: case O_SAL: case O_SHR: case O_SAR: return i->sk != K_I || !(i->imm & m) ? 0 : (i->imm & m) == 1 ? ALL : ALL & ~O_;
    case O_SHLD: case O_SHRD: return i->cond || !(i->imm & m) ? 0 : ALL & ~O_;
    default: return 0;
    }
}
static int spoils(const Insn *i) { // cờ không xác định sau lệnh
    int m = i->size == 8 ? 63 : 31;
    switch (i->op) {
    case O_MUL: case O_IMUL: case O_IMUL2: case O_IMUL3: return Z_ | S_ | P_;
    case O_DIV: case O_IDIV: return ALL;
    case O_BSF: case O_BSR: return ALL & ~Z_;
    case O_ANDN: case O_BLSI: case O_BLSMSK: case O_BLSR: case O_BZHI: return P_;
    case O_BEXTR: return S_ | P_;
    case O_BT: case O_BTS: case O_BTR: case O_BTC: return S_ | O_ | P_;
    case O_SHL: case O_SAL: case O_SHR: case O_SAR: return i->sk == K_I && (i->imm & m) > 1 ? O_ : 0;
    case O_SHLD: case O_SHRD: return !i->cond && (i->imm & m) ? O_ : 0;
    default: return 0;
    }
}

// ---- sinh mã ----
typedef struct { _Atomic u64 cases, bad, blocks, insns, bytes, hits, saved, seen[O_COUNT];  _Atomic u64 low; } Sum;
static Sum *sum; // dùng chung giữa các tiến trình
static u8 *p; static int taint; static bool fp, overflow, daz;
static u32 vex_share = 35; // phần trăm lệnh mang tiền tố VEX
static int fpt; // ca số thực: 0 chỉ số đơn, 1 chỉ số kép, 2 một lệnh bất kỳ. Trộn hai kiểu thì dấu của NaN thành khác giá trị

static void b1(int v) { *p++ = (u8)v; }
static void b4(i64 v) { i32 x = (i32)v; memcpy(p, &x, 4); p += 4; }
static void bytes(const char *s, int n) { memcpy(p, s, n); p += n; }
#define B(s) bytes(s, sizeof(s) - 1)
static bool reserved(int r) { if (wow_on) return r == RSP || r == RBX || r == RBP || r == RSI || r == RDI; return r == RSP || r == RBX || r == RBP || r == R12 || r == R13 || r == R14 || r == R15; }

static bool fp_op(int op) { // phép số thực: NaN có thể khác dấu
    switch (op) {
    case O_V_CMPPS: case O_V_CMPPD: case O_V_CMPSS: case O_V_CMPSD: case O_V_COMISS: case O_V_COMISD:
    case O_V_TSS2SI: case O_V_TSD2SI: case O_V_SS2SI: case O_V_SD2SI: case O_V_PS2PD: case O_V_PD2PS: case O_V_SS2SD: case O_V_SD2SS:
    case O_V_PS2DQ: case O_V_TPS2DQ: case O_V_PD2DQ: case O_V_TPD2DQ: case O_V_HADDPS: case O_V_HADDPD: case O_V_HSUBPS: case O_V_HSUBPD: case O_V_ADDSUBPS: case O_V_ADDSUBPD:
    case O_V_ROUNDPS: case O_V_ROUNDPD: case O_V_ROUNDSS: case O_V_ROUNDSD: case O_V_DPPS: case O_V_DPPD: case O_V_CVTPH2PS: case O_V_CVTPS2PH: return true;
    default: return (op >= O_V_FMADD && op <= O_V_FMSUBADD) || (op >= O_V_ADDPS && op <= O_V_SQRTSD);
    }
}
static bool fp_move(int op) {
    switch (op) {
    case O_V_MOV: case O_V_MOVSS: case O_V_MOVSD: case O_V_MOVQ: case O_V_LOADL: case O_V_LOADH: case O_V_MOVSLDUP: case O_V_MOVSHDUP: case O_V_MOVDDUP:
    case O_V_SHUFPS: case O_V_SHUFPD: case O_V_UNPCKLPS: case O_V_UNPCKHPS: case O_V_UNPCKLQ: case O_V_UNPCKHQ: case O_V_PSHUFD: case O_V_BLENDPS: case O_V_BLENDPD: case O_V_INSERTPS:
    case O_V_BROADCASTD: case O_V_BROADCASTQ: case O_V_BROADCASTF128: case O_V_PERM2F128: case O_V_INSERTF128: case O_V_EXTRACTF128: case O_V_PERMILPS: case O_V_PERMILPD: case O_V_PERMQ: case O_V_PERMD:
    case O_V_ZEROUPPER: case O_V_ZEROALL: return true;
    default: return false;
    }
}
static bool type_ok(const Insn *i) {
    int op = i->op;
    if (op >= O_V_FMADD && op <= O_V_FMSUBADD) return fpt == 2 || fpt == (i->esc & 1);
    switch (op) {
    case O_V_CMPPD: case O_V_CMPSD: case O_V_COMISD: case O_V_TSD2SI: case O_V_SD2SI: case O_V_PD2DQ: case O_V_TPD2DQ: case O_V_HADDPD: case O_V_HSUBPD: case O_V_ADDSUBPD:
    case O_V_ROUNDPD: case O_V_ROUNDSD: case O_V_DPPD: case O_V_SHUFPD: case O_V_BLENDPD: return fpt;
    case O_V_PD2PS: case O_V_SD2SS: return fpt == 2;
    case O_V_CMPPS: case O_V_CMPSS: case O_V_COMISS: case O_V_TSS2SI: case O_V_SS2SI: case O_V_PS2DQ: case O_V_TPS2DQ: case O_V_HADDPS: case O_V_HSUBPS: case O_V_ADDSUBPS:
    case O_V_BROADCASTD: case O_V_PERMILPS: case O_V_PERMD: case O_V_CVTPH2PS: case O_V_CVTPS2PH:
    case O_V_ROUNDPS: case O_V_ROUNDSS: case O_V_DPPS: case O_V_PS2PD: case O_V_SS2SD:
    case O_V_MOVSS: case O_V_MOVSLDUP: case O_V_MOVSHDUP: case O_V_SHUFPS: case O_V_UNPCKLPS: case O_V_UNPCKHPS: case O_V_PSHUFD: case O_V_BLENDPS: case O_V_INSERTPS: return fpt != 1;
    }
    if (op >= O_V_ADDPS && op <= O_V_SQRTSD) return fpt == 2 || fpt == ((op - O_V_ADDPS) & 1); // bốn dạng PS PD SS SD xen kẽ
    return true;
}
static bool accept(const Insn *i, int only) {
    int op = i->op;
    if (daz && op >= O_V_MINPS && op <= O_V_MAXSD && !(op >= O_V_DIVPS && op <= O_V_DIVSD)) return false; // DAZ: jit trả lại nguyên số quá nhỏ, interp trả 0
    if (op == only) return i->sk == K_X;
    switch (op) {
    case O_BAD: case O_JMP: case O_JCC: case O_CALL: case O_RET: case O_NATIVE: case O_UD2: case O_INT3: case O_JRCXZ: case O_LOOP: case O_LOOPE: case O_LOOPNE:
    case O_CPUID: case O_RDTSC: case O_RDTSCP: case O_LDMXCSR: case O_STMXCSR: case O_FXSAVE: case O_FXRSTOR: case O_POPF: case O_STD: case O_LEAVE:
    case O_MOVS: case O_STOS: case O_LODS: case O_SCAS: case O_CMPS: case O_DIV: case O_IDIV: case O_V_MASKMOV:
    case O_V_RCPPS: case O_V_RCPSS: case O_V_RSQRTPS: case O_V_RSQRTSS: return false;
    case O_X87: return !(uses(i) & taint) && ((i->esc == 0xda && i->modrm >= 0xc0 && i->modrm < 0xe0) || (i->esc == 0xdb && i->modrm >= 0xe8 && i->modrm < 0xf8)); // FCMOV, FCOMI
    case O_MMX: return !fp && (i->cond || (i->esc != 0xf7 && i->esc != 0x2a && !((i->esc == 0x7e && i->sk != K_M && reserved(i->s)) || ((i->esc == 0xc5 || i->esc == 0xd7) && reserved(i->d)))));
    case O_XLAT: case O_RDRAND: case O_RDSEED: case O_ENTER: case O_RETF: case O_XSAVE: case O_XRSTOR: case O_EMMS: case O_XGETBV: case O_V_GATHER: return false;
    case O_POPA: case O_BOUND: case O_INTO: case O_BCD: return false;
    }
    if (uses(i) & taint) return false;
    bool wr = op != O_CMP && op != O_TEST && op != O_BT && op != O_PUSH && op != O_NOP;
    if (wr && (i->dk == K_R || i->dk == K_H) && reserved(i->d)) return false;
    if (op == O_MULX && reserved(i->v)) return false;
    if ((op == O_XCHG || op == O_XADD) && (i->sk == K_R || i->sk == K_H) && reserved(i->s)) return false;
    if (op >= O_BT && op <= O_BTC && i->dk == K_M && i->sk == K_R) return false;
    if (i->lock && op != O_XCHG) {
        bool ok = i->dk == K_M && ((op >= O_ADD && op <= O_XOR) || op == O_INC || op == O_DEC || op == O_NOT || op == O_NEG || op == O_XADD || op == O_CMPXCHG || op == O_BTS || op == O_BTR || op == O_BTC);
        if (!ok) return false;
    }
    if (op_is_vec(op)) {
        if (fp && i->v != NOREG && (op == O_V_PERMILPS || op == O_V_PERMILPD || op == O_V_PERMD)) return false; // số điều khiển là NaN thì hai bên khác nhau
        if (fp) return (fp_op(op) || fp_move(op)) && type_ok(i) && i->dk != K_M;
        return !fp_op(op);
    }
    return true;
}
static u64 odd_value(void) {
    static const u64 t[] = { 0, 1, 2, 7, 0x7f, 0x80, 0xff, 0x7fff, 0x8000, 0xffff, 0x7fffffff, 0x80000000, 0xffffffff, 0x100000000, 0x7fffffffffffffff, 0x8000000000000000, ~0ull, ~1ull, 0xffffffff80000000, 0x00ff00ff00ff00ff };
    switch (rnd(4)) { case 0: return t[rnd(sizeof t / 8)]; case 1: return rnd(256); case 2: return rnd64() >> rnd(64); default: return rnd64(); }
}

// Một lệnh ngẫu nhiên. only >= 0: chỉ nhận lệnh này
static void gen_insn(int only) {
    static const u8 ptr[] = { RBX, RBX, RBP, R12, R13, RSP }, ptr32[] = { RBX, RBX, RBX, RBP, RBP, RSP };
    for (;;) {
        u8 *s = p;
        int pick = rnd(100), map = pick < 45 ? 0 : pick < 78 ? 1 : pick < 90 ? 2 : 3, opc = rnd(256), rex = !wow_on && rnd(2) ? 0x40 | rnd(16) : 0, pre = rnd(100);
        bool lock = false; u8 *fix = NULL;
        if (fp && pick < 60) map = rnd(5) ? 1 : 3;
        if (map == 1 && rnd(3) && (fp || rnd(2))) { opc = fp ? (rnd(4) ? 0x50 + rnd(16) : 0x10 + rnd(32)) : 0x60 + rnd(16) + (rnd(2) ? 0x70 + rnd(32) : 0); if (opc > 255) opc = 0xff; }
        if (map >= 2) pre = rnd(10) ? 0 : pre;
        if (only < 0 && rnd(7) == 0) { map = rnd(3) ? 1 : 0; opc = map ? (rnd(2) ? 0x40 : 0x90) + rnd(16) : 0x10 + rnd(16); }
        if (pre < 25) b1(0x66); else if (pre < 38) b1(0xf2); else if (pre < 51) b1(0xf3); else if (pre < 58) { b1(0xf0); lock = true; if (!map && rnd(2)) opc = rnd(0x34); if (map == 1 && rnd(2)) opc = 0xb0 + rnd(2) + rnd(2) * 16; }
        int seg = !rnd(40);
        if (seg) b1(wow_on ? 0x64 : 0x65);
        bool a32 = !wow_on && !seg && (u64)arena < 1ull << 32 && !rnd(30);
        if (a32) b1(0x67);
        int reg = rnd(8), mod = lock || seg || rnd(100) < 50 ? rnd(3) : 3, base = (wow_on ? ptr32 : ptr)[rnd(6)], rm = rnd(8), idx = -1, sc = rnd(4);
        bool rip = false, none = false;
        if (mod != 3) {
            if (seg) none = true, mod = 0; else if (!rnd(6)) rip = true, mod = 0;
            if (!rip && !none) {
                if (rnd(3) == 0) idx = wow_on ? RSI : R14;
                if ((base & 7) == 5 && !mod) mod = 1;
                if (!wow_on) rex = (rex & ~3) | base >> 3 | (idx >= 0 ? 2 : 0) | (rex || base > 7 || idx >= 0 ? 0x40 : 0);
            } else rex &= ~3;
        }
        if (only < 0 && !lock && pre >= 58 && rnd(100) < vex_share) { // tiền tố VEX: AVX, AVX2, FMA, BMI
            static const u8 lim[4][6] = { { 0 }, { 0x10, 8, 0x28, 8, 0x50, 176 }, { 0x00, 0x48, 0x58, 3, 0x8c, 0x34 }, { 0x00, 0x23, 0x38, 2, 0x40, 13 } };
            map = 1 + (rnd(100) > 45) + (rnd(100) > 80); int k = rnd(4) ? map == 2 ? rnd(2) * 2 : map == 1 ? 2 : 0 : rnd(3);
            opc = lim[map][2 * k] + rnd(lim[map][2 * k + 1]);
            int pp = rnd(3) ? 1 : rnd(4), W = rnd(3) == 0, L = rnd(2), vv = rnd(2) ? 0 : rnd(wow_on ? 8 : 16);
            if (map == 2 && rnd(5) == 0) opc = rnd(2) ? 0xf2 + rnd(6) : 0xdb + rnd(5); else if (map == 2 && rnd(12) == 0) opc = 0x78 + rnd(2);
            if (map == 2 && opc >= 0xf2) { L = 0; pp = rnd(4); if (rnd(2)) vv = rnd(wow_on ? 8 : 16); }
            if (map == 3 && rnd(12) == 0) { opc = 0xf0; pp = 3; L = 0; vv = 0; }
            if (map == 1 && rnd(40) == 0) { opc = 0x77; pp = 0; vv = 0; }
            if (map == 1 && !W && !(rex & 3) && rnd(2)) { b1(0xc5); b1((rex & 4 ? 0 : 0x80) | (~vv & 15) << 3 | L << 2 | pp); }
            else { b1(0xc4); b1((rex & 4 ? 0 : 0x80) | (rex & 2 ? 0 : 0x40) | (rex & 1 ? 0 : 0x20) | map); b1(W << 7 | (~vv & 15) << 3 | L << 2 | pp); }
            b1(opc);
            if (opc == 0x77 && map == 1) goto done;
            goto operand;
        }
        if (rex) b1(rex);
        if (!map && (opc == 0x0f || (!wow_on && opc >> 4 == 4) || opc >> 2 == 0x19 || (opc & 0xe7) == 0x26 || opc >> 2 == 0x3c)) opc = 0x8b; // các byte này là tiền tố, không phải mã lệnh
        if (map) b1(0x0f);
        if (map == 2) b1(0x38);
        if (map == 3) b1(0x3a);
        b1(opc);
    operand:
        if (mod == 3) b1(0xc0 | reg << 3 | rm);
        else if (rip) { b1(reg << 3 | 5); fix = p; b4(0); }
        else if (none) { b1(reg << 3 | 4); b1(0x25); b4((i32)rnd(256) - 128); }
        else {
            bool sib = idx >= 0 || (base & 7) == 4 || !rnd(10);
            b1(mod << 6 | reg << 3 | (sib ? 4 : base & 7));
            if (sib) b1((idx >= 0 ? sc << 6 | (idx & 7) << 3 : 4 << 3) | (base & 7));
            if (mod == 1) b1(rnd(32) * 8 - 128 + (rnd(4) ? 0 : rnd(8)));
            if (mod == 2) b4((i32)rnd(512) * 4 - 1024 + (rnd(4) ? 0 : rnd(8)));
        }
    done:;
        u64 im = odd_value(); memcpy(p, &im, 8);
        Insn i;
        if (decode(s, (u64)s, &i) && accept(&i, only) && (only < 0 || i.op == only)) {
            p = s + i.len;
            if (fix && fix + 4 <= p) { i64 d = (i64)(data + MID + (i32)rnd(1024) - 512) - (wow_on ? 0 : (i64)p); i32 x = (i32)d; memcpy(fix, &x, 4); }
            taint = (taint & ~sets(&i)) | spoils(&i);
            sum->seen[i.op]++;
            return;
        }
        p = s;
    }
}
static void lea(int r, int off) { b1(0x48 | (r > 7 ? 4 : 0)); b1(0x8d); b1(0x80 | (r & 7) << 3 | RBX); b4(off); } // lea r, [rbx + off]
static void movi(int r, u32 v) { if (r > 7) b1(0x41); b1(0xb8 | (r & 7)); b4(v); }

static Cpu base;
static void sys_case(void) { // các lệnh của công tắc cpu.goc
    switch (rnd(4)) {
    case 0: { // lệnh bit trên bộ nhớ, chỉ số trong thanh ghi hay hằng số, có và không có LOCK
        int w = rnd(2), op = 4 + rnd(4), lk = op != 4 && rnd(2), off = rnd(4) ? rnd(16) * 8 : rnd(128);
        if (rnd(3)) { // chỉ số có dấu từ -512 tới 511
            b1(0x81); b1(0xe1); b4(1023); B("\x48\x81\xe9"); b4(512); // and ecx, 1023; sub rcx, 512
            if (lk) b1(0xf0);
            if (w) b1(0x48);
            b1(0x0f); b1(0x83 | op << 3); b1(0x80 | RCX << 3 | RBX); b4(off);
        } else { if (lk) b1(0xf0); if (w) b1(0x48); b1(0x0f); b1(0xba); b1(0x80 | op << 3 | RBX); b4(off); b1(rnd(256)); }
        taint = (taint & Z_) | S_ | O_ | P_;
        break;
    }
    case 1: lea(RSP, 0); b1(0x25); b4((i32)0xfffffbff); if (rnd(8) == 0) { b1(0x0d); b4(0x400); } B("\x50\x9d"); // and eax, bỏ DF; push rax; popf
        if (rnd(2)) B("\x9c\x5a"); else { B("\x0f\x92\xc2\x9c\x5a"); }  // pushf; pop rdx
        b1(0xfc); taint = 0;
        break;
    case 2: { // stmxcsr và ldmxcsr quanh một giá trị khác, có khi đổi cả cách làm tròn
        u32 v = 0x1f80 | rnd(64) | (rnd(3) ? base.mxcsr & 0xe040 : rnd(4) << 13 | (rnd(2) ? 0x8040 : 0));
        b1(0xc7); b1(0x83); b4(256); b4((i32)v); B("\x0f\xae\x93"); b4(256); B("\x0f\xae\x9b"); b4(260); // mov [rbx+256], v; ldmxcsr; stmxcsr [rbx+260]
        b1(0xc7); b1(0x83); b4(264); b4((i32)(base.mxcsr & 0xffff)); B("\x0f\xae\x93"); b4(264);
        break;
    }
    case 3: { // sbb, adc cỡ nhỏ, cờ dùng ngay
        int sbb = rnd(2) * 8, sz = rnd(2), m = 0xc0 | (int)rnd(3) << 3 | (int)rnd(3); b1(0x01); b1(0xc8);
        if (sz) b1(0x66);
        b1(0x10 | sbb | sz); b1(rnd(3) ? m : 0x43 | (m & 0x38)); if (p[-1] < 0xc0) b1(rnd(64));
        b1(0x0f); b1(0x90 | rnd(16)); b1(0xc2); taint = 0;
        break;
    }
    }
}
static void gen_special(void) {
    if (!rnd(4)) { sys_case(); return; }
    switch (rnd(fp ? 10 : 12)) {
    case 0: { // lệnh chuỗi
        static const u8 o[] = { 0xa4, 0xaa, 0xac, 0xa6, 0xae };
        lea(RSI, (int)rnd(256) - 600); lea(RDI, (int)rnd(256) + 200); movi(RCX, rnd(5) ? rnd(40) : 0);
        int r = rnd(3); if (r) b1(r == 1 ? 0xf3 : 0xf2);
        if (rnd(3) == 0) b1(0x66); else if (rnd(2)) b1(0x48);
        int k = rnd(5); b1(o[k] | rnd(2));
        if (k > 2) taint = r ? ALL : 0; // rep với rcx = 0 giữ cờ cũ, có thể là cờ không xác định
        break;
    }
    case 1: case 2: { // chia
        int w = rnd(2);
        if (rnd(4)) { if (rnd(2)) B("\x31\xd2"); else { if (w) b1(0x48); b1(0x99); } }
        taint = ALL;
        if (rnd(5) == 0) b1(0x66); else if (w) b1(0x48);
        int sz = rnd(8) != 0, r = rnd(3) ? RCX : RSI; b1(0xf6 | sz); b1(0xc0 | (6 + rnd(2)) << 3 | r);
        break;
    }
    case 3: lea(RBP, (int)rnd(64) * 8 - 256); b1(0xc9); lea(RBP, 64); lea(RSP, 16); break; // leave
    case 4: { // gọi hàm: call f; jmp qua; f: ...; ret
        b1(0xe8); b4(5); b1(0xe9); u8 *f = p; b4(0);
        taint = ALL;
        for (int k = rnd(4); k >= 0; k--) gen_insn(-1);
        lea(RSP, 0); // cân lại ngăn xếp: thân hàm có thể đã push, pop
        u64 back = (u64)f + 4 - 5;
        b1(0x49); b1(0xb8); memcpy(p, &back, 8); p += 8;  // mov r8, chỗ về
        B("\x41\x50"); if (rnd(4)) b1(0xc3); else { b1(0xc2); b1(8 * rnd(3)); b1(0); }
        i32 d = (i32)(p - f - 4); memcpy(f, &d, 4);
        taint = ALL;
        break;
    }
    case 5: { // gọi qua thanh ghi, qua bộ nhớ, và NATIVE
        lea(RSP, 0);
        u8 *s = p; u64 to = (u64)s + 10 + 2 + 5;
        b1(0x48); b1(0xb8); memcpy(p, &to, 8); p += 8;   // mov rax, đích
        B("\xff\xd0"); b1(0xe9); b4(5);                  // call rax; jmp qua
        b1(0xf4); b4(1 + (int)rnd(2)); taint = ALL;      // HLT + số: hàm C trả về ngay sau call, qua execute() hoặc gọi thẳng
        break;
    }
    case 7: { // chuỗi ghi một phần thanh ghi: bộ dịch có theo dõi các bit cao đang bằng 0
        int r = rnd(3), m = 0xc0 | r << 3 | r; // rax, rcx, rdx: có tên byte thấp mà không cần REX
        for (int k = 2 + rnd(5); k; k--) {
            Insn i = { .op = O_SETCC, .cond = rnd(16) };
            switch (rnd(10)) {
            case 0: b1(0x31); b1(m); taint = 0; break;                                    // xor r, r
            case 1: movi(r, rnd(2) ? rnd(600) : (u32)odd_value()); break;
            case 2: b1(0x81); b1(0xe0 | r); b4(rnd(2) ? rnd(600) : 0x7fffffff); taint = 0; break; // and r, hằng
            case 3: b1(0x0f); b1(0xb6 | rnd(2)); b1(0x43 | r << 3); b1(rnd(64)); break;     // movzx r, [rbx+x]
            case 4: b1(0x8a); b1(0x43 | r << 3); b1(rnd(64)); break;                       // mov r8, [rbx+x]
            case 5: b1(0xb0 | r | (rnd(4) ? 0 : 4)); b1(rnd(256)); break;                  // mov r8 hoặc nửa cao, hằng
            case 6: case 7: if (!(uses(&i) & taint)) { b1(0x0f); b1(0x90 | i.cond); b1(0xc0 | r); } break;
            case 8: b1(0x0f); b1(0xb6 | rnd(2)); b1(0xc0 | r << 3 | (rnd(3) ? r : (int)rnd(3))); break; // movzx r, r8
            case 9: b1(0x80); b1(0xc0 | r); b1(rnd(256)); taint = 0; break;                // add r8, hằng
            }
        }
        break;
    }
    case 8: { // LOOP, LOOPE, LOOPNE, JRCXZ
        movi(RCX, rnd(6)); if (rnd(3) == 0) b1(0x67);
        b1(0xe3); b1(2 + 2); u8 *h = p; b1(0x01); b1(0xc8 | (rnd(2) ? RDX : RAX)); taint = 0; // jrcxz qua; đầu: add r, ecx; loop đầu
        if (rnd(4) == 0) { p = h; B("\x01\xca"); }
        b1(0xe0 + rnd(3)); b1((int)(h - p - 1));
        taint = ALL;
        break;
    }
    case 9: // nhảy và gọi qua thanh ghi, qua bộ nhớ
        if (rnd(2)) { B("\x48\x8d\x05\x05\x00\x00\x00\xff\xe0\x31\xc0\x90"); } // lea rax,[rip+5]; jmp rax; (bị nhảy qua: xor eax,eax; nop)
        else {
            lea(RSP, 0); B("\xff\x15\x02\x00\x00\x00\xeb\x0d"); u64 to = (u64)p + 8; memcpy(p, &to, 8); p += 8; b1(0xf4); b4(1 + (int)rnd(2)); taint = ALL; // call [rip+2]; jmp qua; địa chỉ; HLT
        }
        break;
    case 10: case 11: // như ca 7 nhưng cho phần trên của XMM, với phép cho kết quả đúng từng bit
        for (int k = 2 + rnd(4); k; k--) {
            int d = rnd(2), m = 0xc0 | d << 3 | (3 - d), mm = 0x43 | d << 3;
            switch (rnd(11)) {
            case 0: B("\xf3\x0f\x10"); b1(mm); b1(4 * rnd(16)); break;                    // movss, movsd từ bộ nhớ
            case 1: B("\xf2\x0f\x10"); b1(mm); b1(4 * rnd(16)); break;
            case 2: B("\xf3\x0f\x7e"); b1(m); break;                                    // movq x, x
            case 3: B("\x0f\x28"); b1(m); break;                                        // movaps
            case 4: B("\x0f\x57"); b1(0xc0 | d << 3 | d); break;                        // xorps x, x
            case 5: b1(rnd(2) ? 0xf3 : 0xf2); if (rnd(2)) b1(0x48); B("\x0f\x2a"); b1(0xc0 | d << 3 | rnd(3)); break; // cvtsi2ss, cvtsi2sd
            case 6: b1(rnd(2) ? 0xf3 : 0xf2); B("\x0f\x10"); b1(m); break;               // movss, movsd x, x
            case 7: B("\x66\x0f\xdb"); b1(m); break;                                    // pand
            case 8: b1(0x66); if (rnd(2)) b1(0x48); B("\x0f\x6e"); b1(0xc0 | d << 3 | rnd(3)); break; // movd, movq từ thanh ghi
            case 9: B("\x66\x0f\x6f"); b1(0xc0 | d << 3 | (4 + rnd(4))); break;           // movdqa từ thanh ghi đầy
            case 10: B("\x0f\x16"); b1(0xc0 | d << 3 | (4 + rnd(4))); break;             // movlhps: nửa trên khác 0
            }
        }
        break;
    case 6: b1(0x50 | (rnd(2) ? RAX : RDX)); b1(0x50 | RCX); b1(0x58 | RSI); b1(0x58 | RDI); break;
    }
}

typedef struct { u8 *at; int left, taint; bool near_; } Join;
static void lea32(int r, int off) { b1(0x8d); b1(0x80 | r << 3 | RBX); b4(off); }
static void gen_special32(void) { // ngăn xếp 4 byte, gọi và về, lệnh chỉ có ở mã 32 bit
    int n = (int)rnd(40); u8 *a;
    switch (rnd(16)) {
    case 0: B("\xe8\x02\x00\x00\x00\xeb\x02\x40\xc3"); taint = ALL; break;                                    // call f; jmp xong; f: inc eax; ret
    case 1: b1(0x68); b4((i32)rnd64()); B("\xe8\x02\x00\x00\x00\xeb\x04\x41\xc2\x04\x00"); taint = ALL; break;  // push; call f; jmp; f: inc ecx; ret 4
    case 2: b1(0xb8); a = p; b4(0); B("\xff\xd0\xeb\x03\x31\xd2\xc3"); { i32 at = (i32)(u64)(a + 8); memcpy(a, &at, 4); } taint = ALL; break; // mov eax, f; call eax; jmp; f: xor edx,edx; ret
    case 3: B("\xff\x15"); a = p; b4(0); B("\xeb\x09"); b4(0); B("\x83\xc2\x05\xc3\x90"); { i32 at = (i32)(u64)(a + 6); memcpy(a, &at, 4); at += 4; memcpy(a + 6, &at, 4); } taint = ALL; break; // call [ô]
    case 4: B("\xe8\x02\x00\x00\x00\xeb\x05\xf4\x02\x00\x00\x00"); taint = ALL; break;                         // gọi một cửa API
    case 5: B("\x55\x89\xe5\x50\x51\xc9"); break;                                                              // push ebp; mov ebp,esp; push eax; push ecx; leave
    case 6: B("\x00\xc8\x27"); taint = O_; break;                                                              // add al,cl; daa
    case 7: B("\x28\xc8\x2f"); taint = O_; break;                                                              // sub al,cl; das
    case 8: b1(rnd(2) ? 0xd4 : 0xd5); b1(1 + (int)rnd(30)); taint = O_ | C_; break;                            // aam, aad
    case 9: B("\x04\x09"); b1(rnd(2) ? 0x37 : 0x3f); taint = ALL & ~C_; break;                                 // add al,9; aaa hoặc aas
    case 10: B("\xe3\x02\x89\xc8\x40"); taint |= 0; taint = (taint & C_); break;                               // jecxz; mov eax,ecx; inc eax
    case 11: B("\xb9"); b4(1 + n % 7); B("\x01\xd0\xe2\xfc"); taint = 0; break;                               // mov ecx,n; add eax,edx; loop
    case 14: case 15: // chia
        if (rnd(4)) { if (rnd(2)) B("\x31\xd2"); else b1(0x99); }
        taint = ALL; b1(0xf6 | (rnd(8) != 0)); b1(0xc0 | (6 + (int)rnd(2)) << 3 | (rnd(3) ? RCX : RSI));
        break;
    case 12: case 13:                                                                                          // rep movs, stos
        B("\x56\x57"); lea32(RSI, (int)rnd(200) - 400); lea32(RDI, (int)rnd(200) - 400); b1(0xb9); b4(n);
        b1(0xf3); { static const u8 op[4] = { 0xa4, 0xa5, 0xaa, 0xab }; b1(op[rnd(4)]); }
        B("\x5f\x5e");
        break;
    }
    if (rnd(3) == 0) { b1(0x50 | (int)rnd(3)); if (rnd(2)) b1(0x50 | (int)rnd(3)); if (rnd(2)) b1(0x58 | (int)rnd(3)); }
    if (rnd(12) == 0) B("\x60\x83\xc4\x20");                                                                   // pusha; add esp,32
    else return;
    taint = 0;
}
static u8 *start_at, *code_at;
static void gen_case(void) {
    if (code_at > code + CODE - 4096) { code_at = code; jit_flush(); }
    start_at = p = code_at; taint = 0; overflow = false;
    fp = rnd(3) == 0; fpt = rnd(3);
    int n = fp && fpt == 2 ? 1 : 1 + rnd(12), nj = 0, loop = rnd(5) == 0 ? (int)rnd(n) : -1; Join j[16]; u8 *head = NULL;
    for (int k = 0; k < n; k++) {
        for (int q = 0; q < nj; q++) if (j[q].left-- == 0) {
            i64 d = p - j[q].at - (j[q].near_ ? 1 : 4);
            if (j[q].near_) { if (d > 127) overflow = true; *j[q].at = (u8)d; } else { i32 x = (i32)d; memcpy(j[q].at, &x, 4); }
            taint |= j[q].taint;
        }
        if (k == loop) { taint = ALL; head = p; }
        int r = rnd(100);
        if (r < 14 && nj < 16) {
            Insn i = { .op = O_JCC, .cond = rnd(16) };
            if (!(uses(&i) & taint)) {
                bool nr = rnd(3) != 0;
                if (nr) b1(0x70 | i.cond), b1(0); else b1(0x0f), b1(0x80 | i.cond), b4(0);
                j[nj++] = (Join){ p - (nr ? 1 : 4), 1 + rnd(3), taint, nr };
                continue;
            }
        }
        if (r >= 14 && r < 19) { if (wow_on) gen_special32(); else gen_special(); } else gen_insn(-1);
    }
    for (int q = 0; q < nj; q++) if (j[q].left >= 0) {
        i64 d = p - j[q].at - (j[q].near_ ? 1 : 4);
        if (j[q].near_) { if (d > 127) overflow = true; *j[q].at = (u8)d; } else { i32 x = (i32)d; memcpy(j[q].at, &x, 4); }
        taint |= j[q].taint;
    }
    if (head) { // dec r15d; jnz đầu vòng
        if (wow_on) B("\x4f\x0f\x85"); else B("\x41\xff\xcf\x0f\x85"); b4(0); // 32 bit: dec edi
        i32 d = (i32)(head - p); memcpy(p - 4, &d, 4);
        taint &= C_;
    }
    if (rnd(10) < 7) { B("\xff\x25"); b4(wow_on ? (i64)p + 4 : 0); } // jmp [rip]: cờ vẫn còn cần
    else { B("\xff\x35"); b4(wow_on ? (i64)p + 5 : 1); b1(0xc3); taint = ALL; }
    memcpy(p, &END, 8); p += 8;
    code_at = p + rnd(16);
}

static float f32s[] = { 0, -0.0f, 1, -1, 0.5f, 1.5f, 2.5f, -2.5f, 3.1415927f, 1e10f, -1e10f, 2147483648.0f, -2147483648.0f, 2147483520.0f, 1e-40f, 1e38f, 1e-38f, 9.3e18f, __builtin_inff(), -__builtin_inff(), 16777217, 0.1f };
static double f64s[] = { 0, -0.0, 1, -1, 0.5, 1.5, 2.5, -3.5, 2147483647.0, 2147483647.5, 2147483648.0, -2147483648.0, -2147483648.5, -2147483649.0, 9.3e18, -9.223372036854775808e18, 1e300, 1e-300, 4e-310, 1e40, 3.25, __builtin_inf(), -__builtin_inf(), 65536.75 };
static void fill(void *q, int n, bool tame) { // 16 byte một lần
    for (int k = 0; k < n; k++) {
        V128 v;
        int t = fp ? fpt == 2 ? (int)rnd(2) : fpt : 2 + (int)rnd(3);
        for (int l = 0; l < 4; l++) {
            if (t == 0) { v.f[l] = tame ? (float)(1 + rnd(100000)) / 64 : f32s[rnd(sizeof f32s / 4)]; if (!tame && !rnd(12)) v.d[l] = 0x7fc00000u | rnd(2) << 31 | rnd(1 << 20); }
            else if (t == 1) { if (l < 2) { v.g[l] = f64s[rnd(sizeof f64s / 8)]; if (!rnd(12)) v.q[l] = 0x7ff8000000000000ull | (u64)rnd(2) << 63; } }
            else if (t == 2) { if (l < 2) v.q[l] = odd_value(); }
            else v.d[l] = (u32)odd_value();
        }
        memcpy((u8 *)q + 16 * k, &v, 16);
    }
}
static Cpu base;
static void gen_state(void) {
    fill(init, DATA / 16, false);
    fill(base.x, 16, false); fill(base.yh, 16, false);
    for (int k = 0; k < 16; k++) base.r[k] = odd_value();
    u64 m = (u64)data + MID;
    int skew = rnd(4) ? 0 : rnd(16);
    base.r[RBX] = m + 16 * rnd(8) + skew; base.r[RBP] = m + 64; base.r[R12] = m - 16 * rnd(8); base.r[R13] = m + 8 * rnd(8); base.r[RSP] = m + 8 * rnd(8);
    base.r[R14] = rnd(16); base.r[R15] = 1 + rnd(6);
    if (rnd(2)) base.r[RCX] = rnd(70);
    if (rnd(2)) base.r[RDX] = base.r[RAX] = rnd(2) ? base.r[RAX] : base.r[RCX];
    if (!rnd(20)) { base.r[RAX] = rnd(2) ? 1ull << 63 : 0x80000000; base.r[RCX] = base.r[RSI] = ~0ull; } // thương tràn
    base.nzcv = rnd(16) << 28; base.pf = rnd(256); base.gs = m; base.fs = m;
    if (wow_on) {
        for (int k = 0; k < 16; k++) base.r[k] = k < 8 ? (u32)base.r[k] : 0;
        base.r[RSI] = rnd(2) ? (u32)(rnd(16) - 8) : rnd(16); base.r[RDI] = 1 + rnd(6);
    }
    base.rip = (u64)start_at; base.stop = 0; base.df = 0;
}

static bool same_v(const V128 *a, const V128 *b) {
    for (int h = 0; h < 2; h++) {
        if (a->q[h] == b->q[h]) continue;
        if (!fp) return false;
        if (a->g[h] != a->g[h] && b->g[h] != b->g[h]) continue;
        for (int l = 2 * h; l < 2 * h + 2; l++) if (a->d[l] != b->d[l] && !(a->f[l] != a->f[l] && b->f[l] != b->f[l])) return false;
    }
    return true;
}
static int flags_of(const Cpu *c) {
    u32 f = c->nzcv;
    return (f & FC ? C_ : 0) | (f & FZ ? Z_ : 0) | (f & FN ? S_ : 0) | (f & FV ? O_ : 0) | (__builtin_parity(c->pf & 255) ? 0 : P_);
}
static void run_interp(Cpu *c) { Insn i; for (int k = 0; k < 5000 && c->rip != END; k++) { decode((void *)c->rip, c->rip, &i); execute(c, &i, c->rip + i.len); } }
static Cpu live; // jit nhớ mỗi luồng theo địa chỉ của Cpu, nên mọi ca chạy trên cùng một Cpu
static void run_jit(Cpu *out) {
    u64 keep = live.host_sp;
    live = *out; live.host_sp = keep;
    for (int k = 0; k < 5000 && live.rip != END; k++) {
        atomic_store(&live.poll, 0);
        if (!jit_run(&live, false)) { Insn i; decode((void *)live.rip, live.rip, &i); execute(&live, &i, live.rip + i.len); }
    }
    *out = live;
}
static void show(void) {
    for (u8 *q = start_at; q < p - 8; ) {
        Insn i; decode(q, (u64)q, &i);
        printf("    %p %-12s cỡ %d  ", (void *)q, op_name[i.op], i.size);
        for (int k = 0; k < i.len; k++) printf(" %02x", q[k]);
        printf("\n");
        q += i.len ? i.len : 1;
        if (i.op == O_RET || (i.op == O_JMP && i.sk == K_M)) { if (q >= p - 8) break; }
    }
}
static bool compare(const Cpu *a, const Cpu *b, bool loud) { // a: interp, b: jit
    bool ok = a->rip == b->rip && a->native == b->native;
    if (!ok && loud) printf("    rip %#llx / %#llx\n", (long long)a->rip, (long long)b->rip);
    for (int k = 0; k < 16; k++) if (a->r[k] != b->r[k]) { ok = false; if (loud) printf("    r%d %016llx / %016llx\n", k, (long long)a->r[k], (long long)b->r[k]); }
    for (int k = 0; k < 16; k++) if (!same_v(&a->x[k], &b->x[k])) { ok = false; if (loud) printf("    xmm%d %016llx%016llx / %016llx%016llx\n", k, (long long)a->x[k].q[1], (long long)a->x[k].q[0], (long long)b->x[k].q[1], (long long)b->x[k].q[0]); }
    for (int k = 0; k < 16; k++) if (!same_v(&a->yh[k], &b->yh[k])) { ok = false; if (loud) printf("    nửa cao ymm%d %016llx%016llx / %016llx%016llx\n", k, (long long)a->yh[k].q[1], (long long)a->yh[k].q[0], (long long)b->yh[k].q[1], (long long)b->yh[k].q[0]); }
    int f = (flags_of(a) ^ flags_of(b)) & ~taint;
    if (f) { ok = false; if (loud) printf("    cờ khác (C1 Z2 S4 O8 P16): %d, interp %d, jit %d, không xét %d\n", f, flags_of(a), flags_of(b), taint); }
    if (memcmp(after, data, DATA)) { ok = false; if (loud) for (int k = 0; k < DATA; k++) if (after[k] != data[k]) { printf("    bộ nhớ +%d: %02x / %02x\n", k - MID, after[k], data[k]); break; } }
    return ok;
}

// Trả về 1 đúng, 0 sai, -1 bỏ ca này (interp gặp tín hiệu)
static Cpu last_a, last_b;
static int one(u64 seed, bool loud) {
#define a last_a
#define b last_b
    rng = seed * 0x9e3779b97f4a7c15ull + 12345;
    for (int k = 0; k < 4; k++) rnd(2);
    set_mxcsr(&base, rnd(6) ? 0x1f80 : 0x1f80 | rnd(4) << 13 | (rnd(3) ? 0 : 0x8040));
    daz = base.mxcsr & 0x40;
    do gen_case(); while (overflow);
    gen_state();
    if (loud) { show(); printf("mxcsr %x\n", base.mxcsr); for (int k = 0; k < 16; k++) printf("    vào: r%d %016llx xmm%d %016llx%016llx  %016llx%016llx\n", k, (long long)base.r[k], k, (long long)base.x[k].q[1], (long long)base.x[k].q[0], (long long)base.yh[k].q[1], (long long)base.yh[k].q[0]); }
    a = b = base;
    memcpy(data, init, DATA);
    int de = sigsetjmp(jb, 1);
    if (de && de != SIGFPE) return -1;
    if (!de) run_interp(&a);
    if (!de && a.rip != END) return -1;
    memcpy(after, data, DATA); memcpy(data, init, DATA);
    int s = sigsetjmp(jb, 1);
    if (de) { // chia cho 0 hoặc tràn thương: mã đã dịch cũng phải báo, ở đúng lệnh đó
        if (!s) run_jit(&b); else b = live;
        taint = ALL;
        if (s != SIGFPE && loud) printf("    không báo lỗi chia\n");
        return compare(&a, &b, loud) && s == SIGFPE;
    }
    if (s) { b = live; printf("  tín hiệu %d trong mã đã dịch, rip %#llx, pc %#llx, lệnh %08llx\n", s, (long long)b.rip, (long long)fault_at, (long long)fault_word); show(); fflush(stdout); _exit(1); }
    run_jit(&b);
    const char *dump = loud ? getenv("DUMP") : NULL; // mã ARM của khối đầu, để đưa cho objdump
    if (dump) { FILE *f = fopen(dump, "wb"); void *q = jit_find((u64)start_at); if (f && q) fwrite(q, 4, 200, f); if (f) fclose(f); }
    return compare(&a, &b, loud);
#undef a
#undef b
}

// ---- các bài riêng ----
static void put_end(void) { B("\xff\x25"); b4(0); memcpy(p, &END, 8); p += 8; code_at = p; }
static u32 x15_words(u8 *pc) {
    const u32 *w = jit_block((u64)pc);
    if (!w || jit_hot_words < 2) die("R15 không dịch được");
    u32 n = jit_hot_words - 2;
    printf("R15 +%lx %u", (unsigned long)(pc - code), n);
    for (u32 k = 0; k < n; k++) printf(" %08x", w[k]);
    puts("");
    return n;
}
static int x15_check(u64 a, u64 c, int *exits) {
    static Cpu ref, got;
    gen_state();
    base.r[RAX] = a; base.r[RCX] = c; base.r[RDX] = END;
    ref = got = base;
    memcpy(data, init, DATA); run_interp(&ref);
    memcpy(after, data, DATA); memcpy(data, init, DATA);
    if (exits) {
        u64 sp = live.host_sp;
        live = got; live.host_sp = sp;
        for (int k = 0; k < 4 && live.rip != END; k++) {
            atomic_store(&live.poll, 0);
            if (!jit_run(&live, false)) return 1;
            if (live.rip != END) (*exits)++;
        }
        got = live;
    } else run_jit(&got);
    return got.rip != END || !compare(&ref, &got, true);
}
static int simd639_test(void) {
    static Cpu ref;
    int count = 0;
    tso = true; taint = 0; fp = false;
    set_mxcsr(&base, 0x1f80);
    jit_flush();
    // Đích x0, x1 hoặc x2. VEX đọc nguồn đầu x1. Nguồn sau x2 hoặc [rbx].
    for (int kind = 0; kind < 5; ++kind) for (int mem = 0; mem <= 1; ++mem)
    for (int dst = 0; dst < 3; ++dst) for (int imm = 0; imm < (kind < 3 ? 256 : 16); ++imm) {
        p = start_at = code + count * 16;
        if (kind == 0) B("\x66\x0f\x3a\x42");
        else if (kind == 1) B("\xc4\xe3\x71\x42");
        else if (kind == 2) B("\xc4\xe3\x75\x42");
        else if (kind == 3) B("\x66\x0f\x38\x41");
        else B("\xc4\xe2\x79\x41");
        b1((mem ? 3 : 0xc2) | dst << 3);
        if (kind < 3) b1(imm);
        B("\xff\xe2");
        Insn i;
        decode(start_at, (u64)start_at, &i);
        if (i.op != (kind < 3 ? O_V_MPSADBW : O_V_PHMINPOSUW)) return 2;
        gen_state();
        base.r[RBX] = (u64)data + MID;
        base.r[RDX] = END;
        if (kind >= 3) {
            V128 v;
            memset(&v, 0xff, sizeof v);
            v.w[imm & 7] = 0x8000;
            if (imm & 8) v.w[2] = 0x8000;
            if (mem) memcpy(init + MID, &v, 16); else base.x[2] = v;
        }
        ref = base; memcpy(data, init, DATA); run_interp(&ref);
        memcpy(after, data, DATA); memcpy(data, init, DATA);
        u64 sp = live.host_sp; live = base; live.host_sp = sp;
        atomic_store(&live.poll, 0);
        if (!jit_run(&live, false) || live.rip != END || !compare(&ref, &live, true)) {
            printf("SIMD639 fail kind=%d mem=%d dst=%d imm=%d\n", kind, mem, dst, imm);
            return 1;
        }
        ++count;
    }
    printf("SIMD639 pass=%d\n", count);
    return 0;
}
static int x15_test(void) {
    int bad = 0;
    tso = true; taint = 0; fp = false; start_at = code;
    set_mxcsr(&base, 0x1f80);
    for (int test = 0; test < 4; test++) {
        jit_flush();
        p = code;
        if (!test) { B("\x39\xc8\xeb\x3c"); p = code + 64; } // cmp eax,ecx / jmp +64
        else if (test == 1) B("\x09\xc8"); // or eax,ecx
        else B("\x48\x31\xc8"); // xor rax,rcx
        u8 *j = p;
        b1(test == 2 ? 0x75 : 0x74); b1((int)(code + 96 - j - 2));
        u8 *fall = p;
        B("\x83\xc0\x01\xff\xe2"); // add eax,1 / jmp rdx
        p = code + 96;
        if (test == 3) B("\x83\xd0\x02"); // adc đọc CF, phải giữ cờ
        else B("\x83\xe8\x02");
        B("\xff\xe2");
        x15_words(fall); x15_words(code + 96);
        u32 extra = test ? 0 : x15_words(j);
        u32 n = x15_words(code);
        if (!test && !opt_on(OPT_CPU_X15_EDGE)) n += extra;
        u32 expect = !test ? (opt_on(OPT_CPU_X15_EDGE) ? 3u : 6u) :
                     test == 3 ? 5u : opt_on(OPT_CPU_X15_ZERO) ? 3u : 4u;
        printf("R15 ca %d đường chính %u, dự kiến %u\n", test, n, expect);
        if (n != expect) bad++;
        for (int k = 0; k < 16; k++)
            bad += x15_check(k & 1 ? ~0ull : 0, k & 2 ? ~0ull : k & 4 ? 1ull << 32 : 0, NULL);
        if (!test) {
            *j ^= 1; jit_drop((u64)j, 1);
            bad += x15_check(1, 1, NULL);
        } else if (test == 1 && opt_on(OPT_CPU_X15_ZERO)) {
            code[97] = 0xd0; // sub thành adc
            jit_drop((u64)code + 97, 1);
            if (jit_find((u64)code)) bad++;
            bad += x15_check(0, 0, NULL);
        }
    }
    jit_flush();
    u8 *a = code + 4096, *b = a + (1 << 17);
    p = code; B("\xff\xe0"); // jmp rax
    p = a; B("\x83\xc1\x03\xff\xe2");
    p = b; B("\x83\xc1\x04\xff\xe2");
    x15_words(code); x15_words(a); x15_words(b);
    int exits = 0;
    for (int k = 0; k < 16; k++)
        bad += x15_check((u64)(k & 1 ? a : b), k, &exits);
    printf("R15 16 lần nhảy, %d lần ra C trước END\n", exits);
    if (exits != (opt_on(OPT_CPU_X15_PAIR) ? 0 : 15)) bad++;
    b[2]++; jit_drop((u64)b, 5);
    bad += x15_check((u64)b, 9, NULL);
    jit_flush();
    bad += x15_check((u64)a, 7, NULL);
    jit_flush();
    p = code;
    B("\x48\x8b\x05"); b4((i32)(code + 768 - p - 4)); // mov rax,[rip+disp]
    B("\x48\x8b\x48\x08\xff\xe2"); // mov rcx,[rax+8] / jmp rdx
    u64 ptr = (u64)data;
    memcpy(code + 768, &ptr, 8);
    x15_words(code);
    bad += x15_check(0, 0, NULL);
    p = code + 512; B("\x0f\x1f\x44\x00\x00\xf4\x02\x00\x00\x00");
    x15_words(code + 512);
    printf("R15 %d sai\n", bad);
    return bad != 0;
}
static int approx_ops(void) { // RCP, RSQRT: chỉ với số bình thường, vì với số quá nhỏ hai bên được phép khác nhau
    static const int op[] = { O_V_RCPPS, O_V_RCPSS, O_V_RSQRTPS, O_V_RSQRTSS };
    int bad = 0;
    for (int k = 0; k < 200; k++) {
        static Cpu a, b;
        jit_flush(); code_at = start_at = p = code; taint = ALL; fp = false; set_mxcsr(&base, 0x1f80);
        gen_insn(op[k & 3]); put_end();
        gen_state(); fp = true; fpt = 0;
        for (int j = 0; j < DATA; j += 4) { float f = (float)(1 + rnd(100000)) / 64; memcpy(init + j, &f, 4); }
        memcpy(base.x, init, 256); memcpy(data, init, DATA); memcpy(after, init, DATA);
        a = b = base; run_interp(&a); run_jit(&b);
        if (!compare(&a, &b, false)) { bad++; show(); compare(&a, &b, true); }
        fp = false;
    }
    return bad;
}
static int count_word(const u32 *w, u32 mask, u32 x) { int n = 0; for (u32 k = 0; k + 2 < jit_hot_words; k++) n += (w[k] & mask) == x; return n; } // jit_hot_words tính cả hai lệnh dò dừng đứng trước w
static int barriers(void) { // có giữ thứ tự khi bật TSO, không có khi tắt. Đoạn mã này không thuộc hàm nào trong .pdata nên đi qua RSP cũng phải rào
    int bad = 0;
    for (int on = 0; on < 2; on++) for (int sp = 0; sp < 2; sp++) {
        tso = on; jit_flush();
        code_at = start_at = p = code;
        if (sp) B("\x48\x8b\x44\x24\x08\x48\x89\x44\x24\x10"); else B("\x48\x8b\x43\x08\x48\x89\x43\x10"); // mov rax,[..+8]; mov [..+16],rax
        while (((u64)p + 6) & 7) b1(0x90);
        put_end();
        const u32 *w = jit_block((u64)code);
        int l = count_word(w, ~0u, 0xd50339bf) + count_word(w, 0xffe00c00, 0xd9400000) + count_word(w, 0xfffffc00, 0xf8bfc000), s = count_word(w, ~0u, 0xd5033abf) + count_word(w, 0xffe00c00, 0xd9000000), want = on;
        if (s != want || l != want) { printf("  rào sai: tso %d, rsp %d: đọc có thứ tự %d, ghi có thứ tự %d\n", on, sp, l, s); bad++; } // jmp [rip] đoán được đích nên không cần rào
    }
    tso = false; jit_flush();
    return bad;
}
// Đọc ghi vắt qua mốc 16 byte: LDAPR báo lỗi, on_bus vá. Cả khi cùng một chỗ gặp lại, và khi trang bên kia cấm đọc
static int crossing(void) {
    static Cpu c; int bad = 0;
    tso = true; jit_flush();
    for (int off = 0; off < 40; off++) {
        code_at = start_at = p = code;
        B("\x48\x8b\x06\x48\x89\x47\x03\x8b\x4e\x05\x66\x89\x4f\x0d\x48\x0f\xbf\x56\x07\xf3\x0f\x10\x46\x01\xf3\x0f\x11\x47\x21"); // mov rax,[rsi]; mov [rdi+3],rax; mov ecx,[rsi+5]; mov [rdi+13],cx; movsx rdx,word [rsi+7]; movss xmm0,[rsi+1]; movss [rdi+33],xmm0
        put_end();
        for (int k = 0; k < DATA; k++) data[k] = (u8)(k * 37 + 11);
        c = base; c.rip = (u64)code; c.r[RSI] = (u64)data + 64 + off; c.r[RDI] = (u64)data + 256 + off; c.r[RSP] = (u64)data + 4096;
        for (int again = 0; again < 2; again++) { c.rip = (u64)code; run_jit(&c); }
        u64 a; u32 b, f; i16 w; memcpy(&a, data + 64 + off, 8); memcpy(&b, data + 69 + off, 4); memcpy(&w, data + 71 + off, 2); memcpy(&f, data + 65 + off, 4);
        if (c.r[RAX] != a || c.r[RCX] != b || c.r[RDX] != (u64)(i64)w || c.x[0].d[0] != f || memcmp(data + 259 + off, &a, 8) || memcmp(data + 269 + off, &b, 2) || memcmp(data + 289 + off, &f, 4)) { printf("  đọc lệch %d sai\n", off); bad++; }
    }
    tso = false; jit_flush();
    return bad;
}
static int self_move(void) { // MOVSD x, x không đổi gì: các làn trên phải còn nguyên sau phép tính một làn kế tiếp
    static const char *const text[2] = { "\xf2\x0f\x10\xed\xf2\x0f\x51\xe8", "\xf3\x0f\x10\xed\xf3\x0f\x51\xe8" }; // movsd xmm5,xmm5; sqrtsd xmm5,xmm0, rồi bản ss
    static Cpu c; int bad = 0;
    for (int k = 0; k < 2; k++) {
        code_at = start_at = p = code; jit_flush();
        bytes(text[k], 8); put_end();
        c = base; c.rip = (u64)code; c.x[5].q[0] = 0x1111222233334444ull; c.x[5].q[1] = 0x3ff0000000000000ull; c.x[0].q[0] = k ? 0x40800000 : 0x4010000000000000ull;
        run_jit(&c);
        if (c.x[5].q[1] != 0x3ff0000000000000ull || c.x[5].q[0] != (k ? 0x1111222240000000ull : 0x4000000000000000ull)) { printf("  chép vào chính nó: %016llx %016llx\n", (long long)c.x[5].q[1], (long long)c.x[5].q[0]); bad++; }
    }
    return bad;
}
static u64 thread_code;
static void *worker(void *arg) {
    Cpu *c = aligned_alloc(16, sizeof *c); memset(c, 0, sizeof *c);
    c->r[RBX] = (u64)data; c->r[RSP] = (u64)data + 2048 + 512 * (u64)arg; c->rip = thread_code; c->r[RCX] = 20000; c->r[RSI] = (u64)arg;
    set_mxcsr(c, 0x1f80);
    while (c->rip != END) { atomic_store(&c->poll, 0); if (!jit_run(c, false)) die("không dịch được"); if ((u64)arg == 3) { if (!(c->r[RCX] & 1023)) jit_flush(); else if (!(c->r[RCX] & 15)) jit_drop(thread_code + (c->r[RCX] >> 4) % 64, 1); } }
    jit_thread_free(c);
    free(c);
    return NULL;
}
// Nhiều luồng cùng vấp một chỗ đọc lệch chưa vá: một luồng vá, các luồng tới sau thấy lệnh đã đổi và phải chạy lại chứ không được báo lỗi cho chương trình
enum { RACES = 400, RACERS = 4 };
static _Atomic int race_in[RACES]; static u64 race_at[RACES]; static _Atomic int race_bad;
static void *racer(void *arg) {
    Cpu *c = aligned_alloc(16, sizeof *c); memset(c, 0, sizeof *c);
    for (int k = 0; k < RACES; k++) {
        c->rip = race_at[k]; c->r[RSI] = (u64)data + 13; c->r[RSP] = (u64)data + 2048 + 512 * (u64)arg; c->r[RAX] = 0; set_mxcsr(c, 0x1f80);
        atomic_fetch_add(&race_in[k], 1); for (int spin = 0; atomic_load(&race_in[k]) < RACERS; spin++) if (spin > 2000) sched_yield();
        while (c->rip != END) { atomic_store(&c->poll, 0); if (!jit_run(c, false)) die("không dịch được"); }
        u64 want; memcpy(&want, data + 13, 8); if (c->r[RAX] != want) atomic_fetch_add(&race_bad, 1);
    }
    jit_thread_free(c); free(c);
    return NULL;
}
static int bus_race(void) {
    pthread_t t[RACERS];
    tso = true; jit_flush(); p = code;
    for (int k = 0; k < DATA; k++) data[k] = (u8)(k * 37 + 11);
    for (int k = 0; k < RACES; k++) { while ((u64)p & 15) b1(0x90); race_at[k] = (u64)p; atomic_store(&race_in[k], 0); B("\x48\x8b\x06"); while (((u64)p + 6) & 7) b1(0x90); put_end(); } // mov rax,[rsi]
    atomic_store(&race_bad, 0);
    for (u64 k = 0; k < RACERS; k++) pthread_create(&t[k], NULL, racer, (void *)k);
    for (int k = 0; k < RACERS; k++) pthread_join(t[k], NULL);
    if (atomic_load(&race_bad)) printf("  cùng vấp một chỗ: %d lượt đọc sai\n", atomic_load(&race_bad));
    tso = false; jit_flush(); code_at = code;
    return atomic_load(&race_bad) != 0;
}
static int threads(void) { // 4 luồng vừa dịch vừa chạy vừa tăng chung mấy bộ đếm
    tso = true; jit_flush();
    memset(data, 0, DATA);
    code_at = start_at = p = code;
    thread_code = (u64)p;
    u8 *head = p;
    B("\xf0\xff\x03");                                   // lock inc dword [rbx]
    B("\x48\xc7\xc0\x03\x00\x00\x00\xf0\x48\x0f\xc1\x43\x08"); // mov rax,3; lock xadd [rbx+8],rax
    u8 *again = p;
    B("\x8b\x43\x10\x8d\x50\x05\xf0\x0f\xb1\x53\x10\x75"); b1((int)(again - p - 1)); // mov eax,[rbx+16]; lea edx,[rax+5]; lock cmpxchg [rbx+16],edx; jnz lại
    u8 *spin = p;
    B("\xb8\x01\x00\x00\x00\x87\x43\x20\x85\xc0\x75"); b1((int)(spin - p - 1)); // khoá: mov eax,1; xchg [rbx+32],eax; test eax,eax; jnz lại
    B("\x48\xff\x43\x28\xc7\x43\x20\x00\x00\x00\x00");   // inc qword [rbx+40]; mov dword [rbx+32],0
    B("\xf0\xfe\x43\x30\x66\xf0\x83\x6b\x32\x01");       // lock inc byte [rbx+48]; lock sub word [rbx+50],1
    B("\x48\xff\xc9\x0f\x85"); b4(head - p - 4);
    put_end();
    pthread_t t[4];
    for (u64 k = 0; k < 4; k++) pthread_create(&t[k], NULL, worker, (void *)k);
    for (int k = 0; k < 4; k++) pthread_join(t[k], NULL);
    u32 n = 80000;
    bool ok = *(u32 *)data == n && *(u64 *)(data + 8) == 3ull * n && *(u32 *)(data + 16) == 5 * n && *(u64 *)(data + 40) == n && data[48] == (u8)n && *(u16 *)(data + 50) == (u16)-n;
    if (!ok) printf("  luồng: %u %llu %u %llu %u %u\n", *(u32 *)data, (long long)*(u64 *)(data + 8), *(u32 *)(data + 16), (long long)*(u64 *)(data + 40), data[48], *(u16 *)(data + 50));
    tso = false; jit_flush();
    return !ok;
}

// Bỏ đúng chỗ: ba hàm ở ba trang, f gọi g, g nhảy tới h. Sửa h rồi báo: chỉ h được dịch lại, và lối nối cũ từ g phải thấy mã mới
static int drops(void) {
    int bad = 0;
    jit_flush();
    u8 *f = code + 4096, *g = code + 8192, *h = code + 12288;
    p = f; B("\x31\xc0\xe8"); b4((i64)(g - p) - 4); B("\xff\xc0"); put_end();    // xor eax,eax; call g; inc eax; hết
    p = g; B("\xe9"); b4((i64)(h - p) - 4);                                       // jmp h
    p = h; B("\x05"); b4(10); b1(0xc3);                                          // add eax,10; ret
    static Cpu c;
    for (int k = 0; k < 40; k++) {
        c = base; c.rip = (u64)f; c.r[RSP] = (u64)data + 4096; i32 v = 10 + k;
        if (k) { memcpy(h + 1, &v, 4); jit_drop((u64)h + 1, 4); }
        u64 was = blocks_made;
        for (int j = 0; j < 3; j++) { c.rip = (u64)f; run_jit(&c); if (c.r[RAX] != (u64)v + 1) { printf("  bỏ mã: lần %d, eax %llu, cần %d\n", k, (long long)c.r[RAX], v + 1); bad++; } }
        if (k && blocks_made - was > 2) { printf("  bỏ mã: dịch lại %llu khối\n", (long long)(blocks_made - was)); bad++; }
        jit_drop((u64)h + 100, 4000); jit_drop((u64)code + 100, 3000);               // không khối nào ở đó
        if (blocks_made - was > 2u + !opt_on(OPT_CPU_RET)) bad++;
    }
    return bad;
}

typedef struct { const char *name; int n; const char *b; int len; } Loop;
#define L(name, n, s) { name, n, s, sizeof(s) - 1 }
static const Loop loops[] = { // mỗi vòng kết thúc bằng một lệnh nhảy ngược về đầu
    L("cộng mảng int", 4, "\x03\x04\x8b\x48\xff\xc1\x48\x39\xd1\x75\xf5"),                                             // add eax,[rbx+rcx*4]; inc rcx; cmp rcx,rdx; jne
    L("chép byte tới số 0", 6, "\x0f\xb6\x06\x88\x07\x48\xff\xc6\x48\xff\xc7\x84\xc0\x75\xf1"),                         // movzx eax,[rsi]; mov [rdi],al; inc; inc; test al,al; jne
    L("băm FNV", 5, "\x0f\xb6\x16\x31\xd0\x69\xc0\x93\x01\x00\x01\x48\xff\xc6\x48\x39\xce\x75\xed"),                      // movzx edx,[rsi]; xor eax,edx; imul eax,eax,p; inc rsi; cmp rsi,rcx; jne (6 lệnh)
    L("nhân cộng float", 7, "\xf3\x0f\x10\x04\x8e\xf3\x0f\x59\x04\x8f\xf3\x0f\x58\xc8\x48\xff\xc1\x48\x39\xd1\x75\xea"), // movss; mulss; addss; inc; cmp; jne
    L("nhân ma trận SSE", 9, "\x0f\x28\x04\x0e\x0f\x59\xc2\x0f\x58\x04\x0f\x0f\x29\x04\x0f\x48\x83\xc1\x10\x48\x39\xd1\x75\xe9"), // movaps; mulps; addps; movaps; add; cmp; jne
    L("danh sách liên kết", 4, "\x48\x8b\x00\x48\xff\xc1\x48\x85\xc0\x75\xf5"),                                         // mov rax,[rax]; inc rcx; test rax,rax; jne
    L("lăn dịch bit", 7, "\x89\xc2\xc1\xe2\x0d\x31\xd0\x89\xc2\xc1\xea\x11\x31\xd0\x89\xc2\xc1\xe2\x05\x31\xd0\xff\xc9\x75\xe7"),
    L("so byte, đếm", 6, "\x31\xd2\x80\x3c\x0e\x20\x0f\x94\xc2\x01\xd0\x48\xff\xc1\x4c\x39\xc1\x75\xee"),               // xor edx,edx; cmp byte [rsi+rcx],32; sete dl; add eax,edx; inc; cmp; jne
};
static void bench(void) {
    printf("%-22s %6s %6s %s\n", "vòng lặp", "x86", "ARM", "ARM mỗi lệnh x86");
    double all_a = 0, all_x = 0;
    for (size_t k = 0; k < sizeof loops / sizeof *loops; k++) for (int t = 0; t < 2; t++) {
        tso = t; jit_flush();
        start_at = p = code; bytes(loops[k].b, loops[k].len);
        int n = 0; for (u8 *q = code; q < p; n++) { Insn i; decode(q, (u64)q, &i); if (i.op == O_JCC) *(p - 1) = (u8)(code - p); q += i.len; }
        b1(0xc3);
        jit_block((u64)code);
        double each = (double)jit_loop_words / jit_loop_turns;                    // thân vòng lặp ngắn được chép vài lần
        printf("%-22s %6d %6.1f %.2f%s\n", loops[k].name, n, each, each / n, t ? "  (TSO)" : "");
        if (!t) all_a += each, all_x += n;
    }
    printf("trung bình khi không TSO: %.2f\n", all_a / all_x);
}

// Lỗi bộ nhớ giữa khối: jit_sync phải trả lại đúng thanh ghi và rip của lệnh gây lỗi
int jit_sync(Cpu *c, void *ucontext);
static Cpu *sync_cpu; static int sync_got;
static void on_fault(int s, siginfo_t *si, void *u) { (void)s; (void)si; sync_got = jit_sync(sync_cpu, u); siglongjmp(jb, 1); }
// Vòng chép, xóa, dò: mọi kiểu chồng lấn, lệch hàng, đủ độ dài, và trang cấm ở mọi chỗ. So thanh ghi, bộ nhớ và nơi vấp lỗi với bộ chạy từng lệnh
static const Loop copies[] = {
    L("chép byte", 0, "\x0f\xb6\x0c\x06\x88\x0c\x07\x48\x83\xc0\x01\x48\x39\xd0\x75\xf0"),              // movzx ecx,[rsi+rax]; mov [rdi+rax],cl; add rax,1; cmp rax,rdx; jne
    L("chép byte hai con trỏ", 0, "\x0f\xb6\x0e\x48\xff\xc6\x88\x0f\x48\xff\xc7\x48\xff\xca\x75\xf0"),      // movzx ecx,[rsi]; inc rsi; mov [rdi],cl; inc rdi; dec rdx; jne
    L("chép dword, jb", 0, "\x8b\x0c\x86\x89\x0c\x87\x48\xff\xc0\x48\x39\xd0\x72\xf2"),                     // mov ecx,[rsi+rax*4]; mov [rdi+rax*4],ecx; inc rax; cmp rax,rdx; jb
    L("chép qword, jl", 0, "\x48\x8b\x0c\x06\x48\x89\x0c\x07\x48\x83\xc0\x08\x48\x39\xd0\x7c\xef"),
    L("chép SSE", 0, "\x0f\x10\x04\x06\x0f\x11\x04\x07\x48\x83\xc0\x10\x48\x39\xd0\x72\xef"),               // movups; movups; add rax,16; cmp; jb
    L("xóa byte", 0, "\xc6\x04\x07\x00\x48\xff\xc0\x48\x39\xd0\x75\xf4"),                                   // mov byte [rdi+rax],0; inc rax; cmp; jne
    L("đổ word", 0, "\x66\x89\x1f\x48\x83\xc7\x02\x48\xff\xca\x75\xf4"),                                      // mov [rdi],bx; add rdi,2; dec rdx; jne
    L("đổ SSE", 0, "\x0f\x11\x0c\x07\x48\x83\xc0\x10\x48\x39\xd0\x72\xf3"),
    L("strlen", 0, "\x48\xff\xc0\x80\x3c\x06\x00\x75\xf7"),                                                    // inc rax; cmp byte [rsi+rax],0; jne
    L("tìm word", 0, "\x48\x83\xc6\x02\x66\x39\x1e\x75\xf7"),                                                  // add rsi,2; cmp [rsi],bx; jne
};
static __attribute__((noinline)) int attempt(Cpu *x, bool jit, u8 *hole, int prot, int page) { // 1: vấp trang cấm. x là trạng thái lúc xong hoặc lúc vấp
    struct sigaction old, sa = { .sa_sigaction = on_fault, .sa_flags = SA_SIGINFO | SA_NODEFER };
    volatile int got = 0;
    if (hole && mprotect(hole, page, prot)) die("không cấm được trang");
    sync_cpu = jit ? &live : x;
    sigaction(SIGSEGV, &sa, &old);
    if (sigsetjmp(jb, 1)) { got = 1; if (jit) *x = live; }
    else if (jit) run_jit(x);
    else { Insn i; while (x->rip != END) { decode((void *)x->rip, x->rip, &i); execute(x, &i, x->rip + i.len); } }
    sigaction(SIGSEGV, &old, NULL);
    if (hole && mprotect(hole, page, PROT_READ | PROT_WRITE)) die("không mở lại được trang");
    return got;
}
static int iat_calls(void) {
    int bad = 0, page = getpagesize();
    u8 *table = code + 65536, *first = code + 3 * 65536, *second = first + 64;
    static Cpu ref, got;
    const int offsets[] = { 4, 12, page - 4 };
    for (size_t i = 0; i < sizeof offsets / sizeof *offsets; i++) {
        int off = offsets[i];
        jit_flush(); tso = true;
        u8 *cell = table + off;
        p = first; B("\xb8\x11\x00\x00\x00\xc3");
        p = second; B("\xb8\x22\x00\x00\x00\xc3");
        start_at = p = code;
        B("\xff\x15"); b4((i32)(cell - p - 4)); // call [rip+disp]
        B("\x83\xc0\x01\x90"); put_end();
        gen_state(); taint = 0; fp = false;
        base.r[RSP] = (u64)data + MID; set_mxcsr(&base, 0x1f80);
        for (int k = 0; k < 6; k++) {
            u64 target = (u64)(k == 2 || k == 3 || k == 5 ? second : first);
            memcpy(cell, &target, sizeof target);
            if (k == 3) jit_flush(); // nếu có bản lưu, dựng lại khi ô đã đổi
            if (k == 5) { second[1]++; jit_drop((u64)second, 6); }
            ref = got = base;
            memcpy(data, init, DATA); run_interp(&ref);
            memcpy(after, data, DATA); memcpy(data, init, DATA);
            run_jit(&got);
            if (got.rip != END || got.mxcsr != ref.mxcsr || memcmp(got.x, ref.x, sizeof got.x) ||
                !compare(&ref, &got, true)) {
                printf("  IAT lệch %d, lượt %d sai\n", off, k); bad++;
            }
        }
        // Đã nối đích nhưng ô bị cấm đọc: phải vấp ngay tại CALL, trước khi đẩy RIP.
        got = base; sync_got = -1;
        u8 *hole = off == page - 4 ? table + page : table;
        if (!attempt(&got, true, hole, PROT_NONE, page) || sync_got != 1 ||
            got.rip != base.rip || got.r[RSP] != base.r[RSP] || flags_of(&got) != flags_of(&base)) {
            printf("  IAT lệch %d sai khi cấm đọc\n", off); bad++;
        }
    }
    tso = false; jit_flush(); code_at = code;
    return bad;
}
static int fill_loops(void) {
    int page = getpagesize();
    if (page < 16384 && getenv("VG_TEST_16K")) page = 16384;
    const int AREA = 7 * page;
    u8 *m = mmap(NULL, 3 * AREA, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (m == MAP_FAILED) die("không xin được vùng thử trang");
    u8 *was = m + AREA, *want = m + 2 * AREA;
    int bad = 0; u64 used_ = vg_opt_hits[OPT_CPU_IDIOM];
    static Cpu a, b;
    for (int on = 0; on < 2; on++) {
        tso = on; jit_flush();
        for (size_t kind = 0; kind < sizeof copies / sizeof *copies; kind++) {
            code_at = start_at = p = code + 64 * kind; bytes(copies[kind].b, copies[kind].len); put_end();
            for (int k = 0; k < 60; k++) {
                u64 s = page * (1 + rnd(3)) - rnd(700), d = rnd(3) ? s + rnd(200) - 100 : page * (1 + rnd(3)) - rnd(700), n = rnd(k & 1 ? 150 : 1500); int hole = (int)rnd(9), prot = k & 1 ? PROT_NONE : PROT_READ;
                if (kind == 4 || kind == 7) { n = (n | 15) + 1; if (hole >= 1 && hole <= 5) d &= ~15ull; } // một lượt ghi 16 byte vắt qua trang cấm: bản C ghi được một phần
                if (kind == 3) n = (n | 7) + 1;
                if (kind == 2) n = n / 4 + 1;
                if (kind == 6) n = n / 2 + 1;
                if (!n) n = 1;
                for (int j = 0; j < AREA; j++) was[j] = (u8)(j * 131 + (j >> 7) + 1) | 1;
                was[s + n] = 0; was[(s + n) | 1] = 0; was[(s + n) & ~1ull] = 0;
                Cpu *c[2] = { &a, &b }; int got[2]; u64 rip[2];
                for (int j = 0; j < 2; j++) {
                    memcpy(m, was, AREA);
                    Cpu *x = c[j]; *x = base; x->rip = (u64)start_at; x->r[RSI] = (u64)m + s; x->r[RDI] = (u64)m + d; x->r[RAX] = 0; x->r[RDX] = n; x->r[RBX] = 0; x->r[RCX] = 5; x->r[RSP] = (u64)data + 4096;
                    if (kind == 9) x->r[RSI] &= ~1ull;
                    got[j] = attempt(x, j, hole >= 1 && hole <= 5 ? m + page * hole : NULL, prot, page); rip[j] = x->rip;
                    if (!j) memcpy(want, m, AREA);
                }
                bool ok = got[0] == got[1] && !memcmp(want, m, AREA), early = rip[1] == (u64)start_at && rip[0] != rip[1]; // báo ở đầu vòng: các biến đếm là của đầu lượt đó
                if (ok && !(got[0] && early)) ok = !memcmp(a.r, b.r, sizeof a.r) && !memcmp(a.x, b.x, sizeof a.x) && rip[0] == rip[1];
                else if (ok) { // chạy tiếp bằng bộ chạy từng lệnh từ trạng thái đó thì phải vấp đúng chỗ kia
                    attempt(&b, false, m + page * hole, prot, page);
                    ok = !memcmp(a.r, b.r, sizeof a.r) && a.rip == b.rip;
                }
                if (!ok && bad++ < 6) printf("  vòng \"%s\" tso %d: nguồn %llu đích %llu dài %llu trang cấm %d: vấp %d/%d rip %llx/%llx rax %llx/%llx rcx %llx/%llx nhớ %s\n", copies[kind].name, on, (long long)s, (long long)d, (long long)n, hole, got[0], got[1],
                    (long long)(rip[0] - (u64)start_at), (long long)(rip[1] - (u64)start_at), (long long)a.r[RAX], (long long)b.r[RAX], (long long)a.r[RCX], (long long)b.r[RCX], memcmp(want, m, AREA) ? "khác" : "giống");
            }
        }
    }
    if (opt_on(OPT_CPU_IDIOM) && opt_on(OPT_CPU_FENCE) && !opt_on(OPT_CPU_CACHE) && vg_opt_hits[OPT_CPU_IDIOM] - used_ < 10) { printf("  chỉ nhận ra %d vòng\n", (int)(vg_opt_hits[OPT_CPU_IDIOM] - used_)); bad++; }
    tso = false; jit_flush(); munmap(m, 3 * AREA);
    return bad;
}
static int faults(void) {
    static const struct { const char *b; int len, at; } t[] = {
#define F(s, a) { s, sizeof(s) - 1, a }
        F("\x48\xff\xc0\x0f\x28\xca\x48\x8b\x0e\x48\xff\xc0", 6),               // inc rax; movaps xmm1,xmm2; mov rcx,[rsi]; inc rax
        F("\x48\xff\xc0\x52\x51\x89\x06\x58", 5),                                 // inc rax; push rdx; push rcx; mov [rsi],eax; pop rax
        F("\x31\xc0\x48\xff\xc2\xf0\x48\x0f\xc1\x16\x90", 5),                   // xor eax,eax; inc rdx; lock xadd [rsi],rdx
        F("\x48\xff\xc2\xf3\x0f\x58\x06\x48\xff\xc2", 3),                       // inc rdx; addss xmm0,[rsi]; inc rdx
        F("\x48\xff\xc2\xd8\x06\x48\xff\xc2", 3),                               // inc rdx; fadd dword [rsi] (qua execute); inc rdx
    };
    struct sigaction sa = { .sa_sigaction = on_fault, .sa_flags = SA_NODEFER | SA_SIGINFO }, old;
    sigaction(SIGSEGV, &sa, &old);
    static int bad; static size_t k;
    for (k = 0; k < sizeof t / sizeof *t; k++) {
        static Cpu a, b;
        jit_flush(); start_at = p = code; bytes(t[k].b, t[k].len); put_end();
        fp = false; taint = ALL; gen_state(); base.r[RSI] = 8; memcpy(data, init, DATA);
        a = b = base; Insn i;
        while (a.rip != (u64)code + t[k].at) { decode((void *)a.rip, a.rip, &i); execute(&a, &i, a.rip + i.len); }
        memcpy(after, data, DATA); memcpy(data, init, DATA);
        sync_cpu = &live; sync_got = -5;
        if (!sigsetjmp(jb, 1)) run_jit(&b); else b = live;
        if (sync_got != (k == 4 ? 0 : 1) || !compare(&a, &b, false)) { printf("  jit_sync sai ở ca %zu, trả về %d\n", k, sync_got); show(); compare(&a, &b, true); bad++; }
    }
    sigaction(SIGSEGV, &old, NULL);
    return bad;
}

// x87 bằng double (cpu.x87): dãy lệnh x87 ngẫu nhiên, so từng bit mọi ô đang đầy, bộ nhớ, đỉnh ngăn xếp và FSW trừ PE, C1 (bản double không ghi hai cờ đó)
void x87_slow(Cpu *c);
static void x_mem(int esc, int g, int at_) { b1(esc); b1(0x83 | g << 3); b4(at_); }
static int x_gen(int depth) { // phát một lệnh, trả về độ sâu ngăn xếp sau đó
    static const u8 rarely[] = { 0xeb, 0xfe, 0xfc, 0xf2, 0xe5, 0xec };
    int a = (int)rnd(120) * 8, r = (int)rnd(100), k = depth ? (int)rnd((u32)depth) : 0;
    if (depth < 1 || (depth < 7 && r < 24)) {
        static const u8 op[] = { 0xd9, 0, 0xd9, 0, 0xdd, 0, 0xdd, 0, 0xdb, 0, 0xdf, 0, 0xdf, 5 };
        int q = (int)rnd(9);
        if (q < 7) x_mem(op[2 * q], op[2 * q + 1], op[2 * q] == 0xdd ? 2048 + a : op[2 * q] == 0xd9 ? a : 1024 + a); else { b1(0xd9); b1(q == 7 ? 0xe8 : depth ? 0xc0 + k : 0xee); }
        return depth + 1;
    }
    if (r < 44) { static const u8 e[] = { 0xd8, 0xd8, 0xdc, 0xdc, 0xda, 0xde }; int q = (int)rnd(6), g = (int)rnd(8); x_mem(e[q], g, e[q] == 0xd8 ? a : e[q] == 0xdc ? 2048 + a : 1024 + a); return depth - (g == 3); }
    if (r < 60) { int g = (int)rnd(8), e = (int)rnd(3); if (e && (g == 2 || g == 3)) g = 0; if (e == 2 && !k) e = 0; b1(e == 0 ? 0xd8 : e == 1 ? 0xdc : 0xde); b1(0xc0 | g << 3 | k); return depth - (e == 2) - (!e && g == 3); }
    if (r < 72) { static const u8 op[] = { 0xd9, 2, 0xd9, 3, 0xdd, 2, 0xdd, 3, 0xdb, 3, 0xdb, 1, 0xdf, 7, 0xdb, 2, 0xd9, 7 }; int q = (int)rnd(9); x_mem(op[2 * q], op[2 * q + 1], 3072 + a); return depth - (op[2 * q + 1] == 3 || op[2 * q + 1] == 1 || op[2 * q] == 0xdf); }
    if (r < 78) { b1(0xd9); b1(0xc8 | k); return depth; }
    if (r < 86) { static const u8 op[] = { 0xe0, 0xe1, 0xe4, 0xfa, 0xd0 }; b1(0xd9); b1(op[rnd(5)]); return depth; }
    if (r < 90) { B("\xdf\xe0\x25\xdf\xfd\xff\xff"); return depth; }                    // fnstsw ax; and eax: bỏ PE và C1
    if (r < 94) { int g = (int)rnd(4); b1(0xdd); b1((g < 2 ? 0xd0 : 0xe0) | (g & 1) << 3 | k); return depth - (g & 1); }
    if (r < 96) { int e = (int)rnd(2); b1(e ? 0xdf : 0xdb); b1((rnd(2) ? 0xe8 : 0xf0) | k); B("\x0f\x92\xc1\x0f\x94\xc5"); return depth - e; }   // fcomi; setb cl; sete ch
    if (r < 98 && depth > 1) { B("\xde\xd9"); return depth - 2; }
    if (r < 99) { if (rnd(2)) { x_mem(0xdb, 7, 3072 + 960); x_mem(0xdb, 5, 3072 + 960); return depth; } B("\x8b\x43\x10\x01\xc2"); return depth; }
    if (depth < 7 && rnd(2)) { B("\xe8\x02\x00\x00\x00\xeb\x07"); x_mem(0xd9, 0, a); b1(0xc3); return depth + 1; } // gọi hàm trả về float ở ST0
    if (depth < 7) { int q = (int)rnd(6); b1(0xd9); b1(rarely[q]); return depth + (rarely[q] == 0xeb || rarely[q] == 0xec || rarely[q] == 0xf2); }
    return depth;
}
static u64 x_number(bool db) {
    int q = (int)rnd(40); double v;
    if (q < 3) return db ? (u64)rnd(2) << 63 : (u64)rnd(2) << 31;
    if (q == 3) { static const u64 odd64[] = { 0x7ff0000000000000, 0xfff8000000000001, 0x7ff0000000000001, 1, 0x7fefffffffffffff, 0x0010000000000000, 0x8000000000000005 }; static const u32 odd32[] = { 0x7f800000, 0xffc00001, 0x7f800001, 1, 0x7f7fffff, 0x00800000, 0x80000005 }; return db ? odd64[rnd(7)] : odd32[rnd(7)]; }
    if (q < 14) v = (int)rnd(64) - 32; else if (q < 20) v = ((int)rnd(4096) - 2048) / 64.0;
    else if (db) { u64 x = rnd64() << 12 >> 12 | (u64)(1023 - 30 + rnd(60)) << 52 | (u64)rnd(2) << 63; if (q < 24) x = (x & ~(0x7ffull << 52)) | (u64)(1 + rnd(2046)) << 52; return x; }
    else { u32 x = rnd(1u << 23) | (127 - 30 + rnd(60)) << 23 | rnd(2) << 31; if (q < 24) x = (x & ~(255u << 23)) | (1 + rnd(254)) << 23; return x; }
    if (db) { u64 x; memcpy(&x, &v, 8); return x; }
    float f = (float)v; u32 x; memcpy(&x, &f, 4); return x;
}
static int x87_one(u64 seed, bool loud) {
    static Cpu a, b; int depth = 0;
    rng = seed * 0x9e3779b97f4a7c15ull + 99; for (int k = 0; k < 4; k++) rnd(2);
    if (code_at + 1024 > arena + CODE) { code_at = code; jit_flush(); }
    memset(&base, 0, sizeof base); base.mxcsr = 0x1f80; x87_reset(&base);
    static const u32 cw[] = { 0x27f, 0x07f, 0x27f, 0x07f, 0x37f, 0x67f }; base.fcw = cw[rnd(6)];
    start_at = p = code_at; taint = 0;
    bool loop = rnd(3) == 0; u8 *top = p; if (loop) { B("\xbf\x03\x00\x00\x00"); top = p; }
    if (rnd(4) == 0) for (int k = 0; k < 4; k++) { int g = (int)rnd(8); if (g == 2 || g == 3) g = 0; x_mem(0xdd, 0, 2048 + 8 * (int)rnd(5)); x_mem(0xdc, g, 2048 + 8 * (int)rnd(5)); x_mem(0xdd, 3, 3072 + 960 + 8 * k); }
    for (int k = 0, n = 3 + (int)rnd(20); k < n; k++) depth = x_gen(depth);
    while (loop && depth > 0) { b1(0xdd); b1(0xd8); depth--; }
    if (loop) { B("\x4f\x0f\x85"); b4((int)(top - (p + 4))); }
    B("\xff\x25"); b4((i64)p + 4); memcpy(p, &END, 8); p += 8; code_at = p;
    for (int k = 0; k < 256; k++) { u32 v = (u32)x_number(false); memcpy(init + MID + 4 * k, &v, 4); }
    for (int k = 0; k < 256; k++) { i32 v = rnd(2) ? (i32)rnd(2000) - 1000 : (i32)rnd64(); if (k & 1) v = -(k >> 1 & 1); memcpy(init + MID + 1024 + 4 * k, &v, 4); }
    for (int k = 0; k < 128; k++) { u64 v = x_number(true); memcpy(init + MID + 2048 + 8 * k, &v, 8); }
    for (int k = 0; k < 5; k++) { static const u64 mid[] = { 0x3ff0000010000000, 0x3b90000000000000, 0x3ff0000030000000, 0xbb90000000000000, 0x4000000050000000 }; memcpy(init + MID + 2048 + 8 * k, &mid[k], 8); } // đúng giữa hai số 24 bit, và số rất nhỏ kéo nó về một phía
    base.rip = (u64)start_at; base.r[RBX] = (u64)data + MID; base.r[RSP] = (u64)data + 512;
    a = b = base; memcpy(data, init, DATA); run_interp(&a); memcpy(after, data, DATA); memcpy(data, init, DATA); run_jit(&b); x87_slow(&b);
    bool ok = !memcmp(after, data, DATA) && !memcmp(a.r, b.r, sizeof a.r) && a.rip == b.rip && a.ftop == b.ftop && a.ftag == b.ftag && !((a.fsw ^ b.fsw) & ~(u32)0x220);
    for (int r = 0; r < 8; r++) if (a.ftag >> r & 1 && memcmp(&a.st[r], &b.st[r], sizeof(long double))) ok = false;
    if (loud || !ok) if (loud) {
        printf("  fcw %#x: top %u/%u tag %#x/%#x fsw %#x/%#x rip %#llx/%#llx\n", base.fcw, a.ftop, b.ftop, a.ftag, b.ftag, a.fsw, b.fsw, (long long)a.rip, (long long)b.rip);
        for (int r = 0; r < 8; r++) if (a.ftag >> r & 1) printf("    st %d: %.20Lg / %.20Lg\n", r, a.st[r], b.st[r]);
        for (int r = 0; r < 8; r++) if (a.r[r] != b.r[r]) printf("    r%d %llx / %llx\n", r, (long long)a.r[r], (long long)b.r[r]);
        for (int k = 0; k < DATA; k++) if (after[k] != data[k]) { printf("    bộ nhớ +%d: %02x / %02x\n", k - MID, after[k], data[k]); break; }
    }
    return ok;
}
// FNOP dịch thẳng, FNCLEX đi qua C nhưng chỉ xóa cờ.
static int bench_x87(void) {
    static const char *const names[] = {"fnop", "fnclex", "fsin", "fcos", "fpatan"};
    static const int ops[] = {0xd9d0, 0xdbe2, 0xd9fe, 0xd9ff, 0xd9f3};
    static Cpu a, b;
    const double xy[] = {0.625, 0.375};
    enum { UNROLL = 32, RUNS = 256 };
    double ns[5];
    for (int k = 0; k < 5; k++) {
        start_at = p = code_at;
        for (int i = 0; i < UNROLL; i++) {
            x_mem(0xdd, 0, 8);
            x_mem(0xdd, 0, 0);
            b1(ops[k] >> 8); b1(ops[k] & 255);
            x_mem(0xdd, 3, 32 + 8 * i);
            if (k != 4) B("\xdd\xd8");
        }
        B("\xff\x25"); b4((i64)p + 4); memcpy(p, &END, 8); p += 8; code_at = p;
        memset(&base, 0, sizeof base); x87_reset(&base);
        base.fcw = 0x27f; base.mxcsr = 0x1f80; base.rip = (u64)start_at;
        base.r[RBX] = (u64)data + MID; base.r[RSP] = (u64)data + 512;
        memcpy(data + MID, xy, sizeof xy);
        a = b = base;
        run_interp(&a);
        memcpy(after, data + MID + 32, 8 * UNROLL);
        memset(data + MID + 32, 0, 8 * UNROLL);
        run_jit(&b); x87_slow(&b);
        if (a.rip != END || b.rip != END || a.ftop != b.ftop || a.ftag != b.ftag ||
            memcmp(after, data + MID + 32, 8 * UNROLL)) return 1;
        ns[k] = 1e30;
        for (int j = 0; j < 5; j++) {
            struct timespec t, u;
            clock_gettime(CLOCK_MONOTONIC, &t);
            for (int i = 0; i < RUNS; i++) { b = base; run_jit(&b); }
            clock_gettime(CLOCK_MONOTONIC, &u);
            double dt = ((u.tv_sec - t.tv_sec) * 1e9 + (u.tv_nsec - t.tv_nsec)) / (RUNS * UNROLL);
            if (dt < ns[k]) ns[k] = dt;
        }
        printf("%s %.2f ns\n", names[k], ns[k]);
    }
    printf("x87 C (FNCLEX - FNOP) ~%.2f ns\n", ns[1] - ns[0]);
    return 0;
}
u64 api_cs_wake(Cpu *c);
u64 api_cs_wake(Cpu *c) { (void)c; return 0; }
static int spin_fast_cs(void) {
    if (!host_caps().lse) return 0;
    u64 teb[16] = { [9] = 42 }, cs[5] = { [1] = 0xffffffffu };
    FlLocks *counts = fl_locks();
    for (int k = 0; k < 3; k++) {
        p = code + 512 + k*64;
        Cpu c = { .rip = (u64)p, .gs = (u64)teb };
        c.r[RSP] = (u64)data + 1024;
        c.r[RCX] = (u64)cs;
        memcpy(data+1024, &END, 8);
        b1(0xf4); b4(k ? 4 : 3);
        if (k == 2) cs[2] = 43;
        run_jit(&c);
        if (c.rip != END || c.r[RAX] != (u64)(k == 1) || cs[1] >> 32 != (k ? 2u : 1u)) return 9;
    }
    return atomic_load(&counts->n[FL_ENTER]) != 3 || atomic_load(&counts->n[FL_BUSY]) != 1;
}
static _Atomic u32 spin_word;
static _Atomic int spin_stage;
static void *spin_release(void *unused) {
    (void)unused;
    while (!atomic_load(&spin_stage)) sched_yield();
    usleep(2000);
    atomic_store(&live.poll, 1);
    while (atomic_load(&spin_stage) == 1) sched_yield();
    atomic_store_explicit(&spin_word, 0x80, memory_order_release);
    return NULL;
}
// Bốn Cpu cùng giành bit 0. Luồng thắng nhả bằng store-release.
static _Atomic int spin_inside, spin_total, spin_bad;
static void *spin_racer(void *arg) {
    Cpu c = {0};
    c.r[RCX] = (u64)&spin_word;
    c.r[RDX] = END;
    c.r[RSP] = (u64)data + 2048 + 512*(u64)arg;
    set_mxcsr(&c, 0x1f80);
    for (int j = 0; j < 256; j++) {
        c.rip = (u64)code;
        while (c.rip != END) {
            atomic_store(&c.poll, 0);
            if (!jit_run(&c, false)) die("không dịch được lock bts");
        }
        if (atomic_exchange(&spin_inside, 1) || (c.nzcv & FC) || atomic_load(&spin_word) != 0x81)
            atomic_store(&spin_bad, 1);
        if (!(j % 16)) sched_yield();
        atomic_fetch_add(&spin_total, 1);
        atomic_store(&spin_inside, 0);
        atomic_store_explicit(&spin_word, 0x80, memory_order_release);
    }
    jit_thread_free(&c);
    return NULL;
}
static int spin_test(void) {
    tso = true;
    for (int k = 0; k < 3; k++) {
        p = code + 128*k;
        u64 rip = (u64)p;
        if (!k) B("\xf0\x0f\xba\x29\x00\x72\xf9"); // lock bts [rcx],0 / jb
        if (k == 1) B("\xf3\x90\xf7\x01\x01\x00\x00\x00\x75\xf6"); // pause / test / jne
        if (k == 2) B("\xf0\x0f\xb1\x19\x75\xfa"); // cmpxchg [rcx],ebx / jne
        B("\xff\xe2");
        if (!jit_block(rip)) return 1;
        live.rip = rip; live.r[RCX] = (u64)&spin_word; live.r[RDX] = END;
        live.r[RSP] = (u64)data + 1024; live.r[RAX] = 0x80; live.r[RBX] = 0x84;
        live.stop = 0; live.pauses = 63; live.poll = 0;
        set_mxcsr(&live, 0x1f80);
        atomic_store(&spin_word, 0x81);
        u64 failures = atomic_load(&fl_locks()->n[FL_RMW]);
        pthread_t t;
        if (k != 2) {
            atomic_store(&spin_stage, 0);
            if (pthread_create(&t, NULL, spin_release, NULL)) return 2;
            atomic_store(&spin_stage, 1);
            do {
                if (!jit_run(&live, false) || live.rip == END) return 3;
            } while (!atomic_load(&live.poll));
            atomic_store(&spin_stage, 2);
            pthread_join(t, NULL);
        }
        for (int j = 0; j < 100 && live.rip != END; j++) {
            atomic_store(&live.poll, 0);
            if (!jit_run(&live, false)) return 4;
        }
        if (live.rip != END || atomic_load(&spin_word) != (k == 2 ? 0x84u : k ? 0x80u : 0x81u)) return 5;
        if ((!k && (live.nzcv & FC)) || (k && !(live.nzcv & FZ))) return 6;
        if (k == 2 && (live.r[RAX] != 0x81 || atomic_load(&fl_locks()->n[FL_RMW]) != failures + 1)) return 7;
    }
    if (opt_on(OPT_CPU_X15_SPIN) != (vg_opt_hits[OPT_CPU_X15_SPIN] >= 3)) return 8;
    // Kiểm tra bit cao, độ dời và vòng có tác dụng phụ không được nhận nhầm.
    for (int k = 0; k < 2; k++) {
        u64 pair[2] = { 17, 3 }, hits = atomic_load(&vg_opt_hits[OPT_CPU_X15_SPIN]);
        p = code + 768 + k*64;
        Cpu c = { .rip = (u64)p };
        c.r[RCX] = (u64)pair;
        c.r[RDX] = END;
        c.r[RSP] = (u64)data + 1024;
        set_mxcsr(&c, 0x1f80);
        if (k) B("\xff\xc3"); // inc ebx
        B("\xf0\x48\x0f\xba\x69\x08\x3f\x72"); b1(k ? -11 : -9);
        B("\xff\xe2");
        run_jit(&c);
        if (c.rip != END || pair[0] != 17 || pair[1] != ((1ull << 63) | 3) ||
            (c.nzcv & FC) || c.r[RBX] != (u64)k) return 11;
        if ((atomic_load(&vg_opt_hits[OPT_CPU_X15_SPIN]) != hits) !=
            (!k && opt_on(OPT_CPU_X15_SPIN))) return 12;
    }
    if (spin_fast_cs()) return 9;
    pthread_t racers[4];
    atomic_store(&spin_word, 0x80);
    for (u64 k = 0; k < 4; k++) if (pthread_create(&racers[k], NULL, spin_racer, (void *)k)) return 10;
    for (int k = 0; k < 4; k++) pthread_join(racers[k], NULL);
    return atomic_load(&spin_bad) || atomic_load(&spin_total) != 1024 || atomic_load(&spin_word) != 0x80;
}
static void *ahead_race(void *unused) {
    (void)unused;
    for (int i = 0; i < 160; i++) {
        jit_drop((u64)code, 512);
        if (!(i % 16)) jit_flush();
        jit_block((u64)code);
    }
    return NULL;
}
static int ahead_test(void) {
    tso = true; fp = false; taint = 0; start_at = code;
    set_mxcsr(&base, 0x1f80);
    // Bốn JZ liên tiếp, cách 64 byte. Mỗi nhánh không nhảy thoát qua RDX.
    for (int i = 0; i < 4; i++) {
        p = code + i*64;
        B("\x85\xc0\x74\x3c\xff\xe2");
    }
    p = code + 256; B("\x83\xc0\x07\xff\xe2");
    if (!jit_block((u64)code)) return 1;
    for (int i = 0; i < 2000 && vg_opt_hits[OPT_CPU_AHEAD_ENABLE] < 3; i++) usleep(1000);
    if (vg_opt_hits[OPT_CPU_AHEAD_ENABLE] != 3 || jit_find((u64)code+256)) return 2;
    if (x15_check(0, 0, NULL) || x15_check(1, 0, NULL) || vg_opt_gain[OPT_CPU_AHEAD_ENABLE] != 3) return 3;
    jit_drop((u64)code, 512);
    if (!jit_block((u64)code)) return 6;
    for (int i = 0; i < 2000 && vg_opt_hits[OPT_CPU_AHEAD_ENABLE] < 6; i++) usleep(1000);
    jit_drop((u64)code, 512);
    if (cpu_ahead_wasted != 3) return 7;
    pthread_t t;
    if (pthread_create(&t, NULL, ahead_race, NULL)) return 4;
    int bad = 0;
    for (int i = 0; i < 160; i++) bad += x15_check(i & 1, 0, NULL);
    pthread_join(t, NULL);
    jit_drop((u64)code, 512);
    if (jit_find((u64)code+64)) return 5;
    return bad != 0;
}
int main(int argc, char **argv) {
    decode_init(); rng = 88172645463325252ull;
    snprintf(vg_root, sizeof vg_root, "%s", getenv("VIGIL_ROOT") ? getenv("VIGIL_ROOT") : "/tmp");
    int proc = argc > 2 && !strcmp(argv[1], "one") ? atoi(argv[2]) : 0;
    sum = mmap(NULL, sizeof *sum, PROT_READ | PROT_WRITE, MAP_SHARED | MAP_ANONYMOUS, -1, 0);
    struct sigaction sa = { .sa_sigaction = on_signal, .sa_flags = SA_NODEFER | SA_SIGINFO };
    static const int sig[] = { SIGSEGV, SIGBUS, SIGFPE, SIGILL, SIGTRAP };
    for (int k = 0; k < 5; k++) sigaction(sig[k], &sa, NULL);
    bool single = argc > 1;
    int kids = single ? 1 : 7;                                              // tiến trình 4 và 5: mã 32 bit; 6: x87 bằng double
    bool force_no_lse = getenv("VG_NO_LSE") != NULL;
    double limit = getenv("SECS") ? atof(getenv("SECS")) : 28;
    fflush(stdout);
    for (int k = 0; k < kids; k++) {
        if (!single && fork()) continue;
        if (!single) proc = k;
        wow_on = proc >= 4;
        if (wow_on && !single) rng += (u64)proc;
        u64 want = proc & 1 && !wow_on ? 0x140000000 : 0x10000000;
        arena = mmap((void *)want, CODE + DATA + 8192, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED_NOREPLACE, -1, 0);
        if (arena == MAP_FAILED) die("không xin được vùng nhớ ở %#llx", (long long)want);
        fixture.base = (u64)arena;
        code = arena; data = arena + CODE + 4096; END = (u64)arena + CODE + 64; code_at = code;
        if (proc >= 2) setenv("VG_NO_LSE", "1", 1);          // máy không có lệnh nguyên tử LSE
        if (proc == 6) atomic_store(&vg_opt[OPT_CPU_X87], 1);
        if ((proc == 4 || proc == 6) && !force_no_lse) unsetenv("VG_NO_LSE");
        if (proc == 3) setenv("VG_JIT_DUAL", "1", 1);        // máy cấm trang vừa ghi vừa chạy
        if (proc == 1) setenv("VG_TSO_MODE", "dmb", 1);
        if (proc == 3) setenv("VG_TSO_MODE", opt_on(OPT_CPU_RELEASE) ? "rcpc" : "stlr", 1); // luôn thử cả hai cách ghi
        if (proc == 2) setenv("VG_NO_LRCPC2", "1", 1);
        if (proc) setenv("VG_JIT_MB", "4", 1);               // vùng mã bé: miếng cũ bị bỏ và dùng lại liên tục
        if (getenv("TACH")) atomic_store(&vg_opt[OPT_CPU_SPLIT], 1);
        if (!jit_init()) die("jit_init hỏng");
        if (single) {
            if (!strcmp(argv[1], "spin")) return spin_test();
            if (!strcmp(argv[1], "ahead")) return ahead_test();
            if (!strcmp(argv[1], "simd639")) return simd639_test();
            if (!strcmp(argv[1], "x15")) return x15_test();
            if (!strcmp(argv[1], "iat")) return iat_calls() != 0;
            if (proc == 6 && argc == 4 && !strcmp(argv[3], "trig")) return bench_x87();
            if (!strcmp(argv[1], "bench")) { bench(); return 0; }
            if (argc > 4) code_at += strtoull(argv[4], NULL, 0); // độ lệch của mã trong vùng, khi lỗi phụ thuộc địa chỉ
            if (argc > 3) { u64 seed = strtoull(argv[3], NULL, 0); tso = seed >> 10 & 1; int r = proc == 6 ? x87_one(seed, true) : one(seed, true); if (proc == 6) show(); printf("%s\n", r < 0 ? "bỏ" : r ? "đúng" : "SAI"); return r == 0; }
            return 2;
        }
        int bad = 0; u64 n = 0;
        if (proc == 0) bad += iat_calls();
        if (proc == 0) bad += approx_ops() + barriers() + faults() + fill_loops() + drops() + self_move();
        if (proc < 4) bad += crossing();
        if (proc == 0 || proc == 2) bad += threads();
        if (proc < 4 && proc != 1) bad += bus_race();
        code_at = code; jit_flush();
        struct timespec t0, t; clock_gettime(CLOCK_MONOTONIC, &t0);
        for (u64 seed = (u64)proc << 40 | 1; ; seed++) {
            if (!(seed & 1023)) { tso = seed >> 10 & 1; code_at = code; jit_flush(); }
            int r = proc == 6 ? x87_one(seed, false) : one(seed, false);
            if (r >= 0) n++;
            if (!r && proc == 6) { if (++bad <= 6) { printf("SAI x87 hạt %#llx\n", (long long)seed); x87_one(seed, true); show(); fflush(stdout); } continue; }
            if (r == 0 && ++bad <= 6) { printf("SAI tiến trình %d hạt %#llx\n", proc, (long long)seed); show(); compare(&last_a, &last_b, true); fflush(stdout); }
            if (!(seed & 63)) { clock_gettime(CLOCK_MONOTONIC, &t); if ((double)(t.tv_sec - t0.tv_sec) + (double)(t.tv_nsec - t0.tv_nsec) * 1e-9 > limit) break; }
        }
        if (proc == 6) printf("x87: %llu dãy lệnh, %llu lệnh x87 đã dịch thẳng, %d sai\n", (long long)n, (long long)vg_opt_hits[OPT_CPU_X87], bad);
        if (wow_on) sum->low += n;
        sum->cases += n; sum->bad += (u64)bad; sum->blocks += blocks_made; sum->insns += insns_made; sum->bytes += host_bytes; sum->hits += cache_hits; sum->saved += cache_saved;
        fflush(stdout);
        _exit(0);
    }
    int bad = 0, st;
    while (wait(&st) > 0) if (!WIFEXITED(st) || WEXITSTATUS(st)) bad++;
    bad += (int)sum->bad;
    int none = 0;
    if (getenv("COVER")) for (int k = 1; k < O_COUNT; k++) if (!sum->seen[k]) { printf("%s ", op_name[k]); none++; }
    if (none) printf("\n%d lệnh chưa gặp trong phần ngẫu nhiên\n", none);
    printf("đã dịch %llu khối, %llu lệnh x86, %.1f byte ARM mỗi lệnh (kể cả lối phụ, hằng số và bản sao lệnh)\n", (long long)sum->blocks, (long long)sum->insns, sum->insns ? (double)sum->bytes / (double)sum->insns : 0);
    if (opt_on(OPT_CPU_CACHE)) printf("lưu mã: ghi %llu khối, dùng lại %llu khối\n", (long long)sum->saved, (long long)sum->hits);
    printf("trong đó mã 32 bit: %llu khối\n", (long long)sum->low);
    printf("jit_diff: %llu khối, %d sai\n", (long long)sum->cases, bad);
    return bad != 0;
}
