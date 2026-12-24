// Vigil Engine 5.0: chạy EXE Windows x64 trên Linux và Android ARM64, không dùng Wine hay Box64.
//
//   decode.c   đọc lệnh x86-64 thành Insn
//   interp.c   chạy từng Insn bằng C. Là chuẩn đúng sai cho bộ dịch, và là đường lùi cho lệnh hiếm
//   x87.c      số thực 80 bit và MMX
//   jit.c      dịch từng khối sang mã ARM64
//   run.c      vòng chạy, bảng khối đã dịch, gọi qua lại giữa mã Windows và mã C
//   pe.c       nạp EXE và DLL
//   nt*.c      Windows API viết bằng C, chạy thẳng trên ARM64
#pragma once
#include <pthread.h>
#include <setjmp.h>
#include <stdatomic.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include <string.h>

typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32; typedef uint64_t u64;
typedef int8_t i8; typedef int16_t i16; typedef int32_t i32; typedef int64_t i64;
typedef unsigned __int128 u128; typedef __int128 i128;

typedef union {
    u8 b[16]; i8 sb[16]; u16 w[8]; i16 sw[8]; u32 d[4]; i32 sd[4]; u64 q[2]; i64 sq[2]; float f[4]; double g[2];
} __attribute__((aligned(16))) V128;

enum { RAX, RCX, RDX, RBX, RSP, RBP, RSI, RDI, R8, R9, R10, R11, R12, R13, R14, R15 };
enum { FN = 1u << 31, FZ = 1u << 30, FC = 1u << 29, FV = 1u << 28 }; // cờ x86 xếp theo kiểu NZCV của ARM, C là CF

typedef struct Cpu {
    u64 r[16];                 // jit.c dựa vào thứ tự các trường tới `stop`
    u64 rip;
    u32 nzcv, pf;              // pf: byte mà số bit 1 chẵn nghĩa là PF = 1
    V128 x[16];
    u64 gs, fs;
    u64 host_sp;
    u32 stop, mxcsr;           // stop: bit 0 vòng chạy trong cùng phải trả về, bit 1 về C để xem poll
    u32 df;
    u32 fcw, fsw, ftop, ftag;
    long double st[8];
    struct Thread *thread;
    sigjmp_buf *unwind;        // RtlUnwindEx nhảy về vòng chạy
    _Atomic u64 native;        // số lần gọi API, để thống kê và để biết trạng thái có đổi không
    _Atomic u32 poll;          // luồng khác muốn luồng này dừng lại ở ranh giới lệnh gần nhất
    V128 yh[16];               // nửa cao của YMM0..15
    _Atomic u32 in_api;        // đang ở trong một hàm C: trạng thái khách nằm yên trong Cpu
} Cpu;

#define OPS(X) \
    X(BAD) X(ADD) X(OR) X(ADC) X(SBB) X(AND) X(SUB) X(XOR) X(CMP) X(TEST) X(MOV) X(LEA) X(XCHG) X(INC) X(DEC) X(NOT) X(NEG) \
    X(MUL) X(IMUL) X(DIV) X(IDIV) X(IMUL2) X(IMUL3) X(ROL) X(ROR) X(RCL) X(RCR) X(SHL) X(SHR) X(SAL) X(SAR) X(SHLD) X(SHRD) \
    X(BT) X(BTS) X(BTR) X(BTC) X(BSF) X(BSR) X(TZCNT) X(LZCNT) X(POPCNT) X(BSWAP) X(MOVBE) X(MOVZX) X(MOVSX) X(CBW) X(CWD) \
    X(PUSH) X(POP) X(PUSHF) X(POPF) X(LAHF) X(SAHF) X(JMP) X(JCC) X(CALL) X(RET) X(LEAVE) X(SETCC) X(CMOV) X(CMPXCHG) X(XADD) \
    X(CMPXCHG16) X(MOVS) X(STOS) X(LODS) X(SCAS) X(CMPS) X(NOP) X(UD2) X(INT3) X(NATIVE) X(CPUID) X(RDTSC) X(RDTSCP) X(CLD) X(STD) \
    X(CLC) X(STC) X(CMC) X(XGETBV) X(JRCXZ) X(LOOP) X(LOOPE) X(LOOPNE) X(FENCE) X(CRC32) X(LDMXCSR) X(STMXCSR) X(FXSAVE) X(FXRSTOR) X(XLAT) X(X87) \
    X(V_MOV) X(V_MOVSS) X(V_MOVSD) X(V_MOVQ) X(V_MOVD) X(V_LOADL) X(V_LOADH) X(V_STOREL) X(V_STOREH) X(V_MOVSLDUP) X(V_MOVSHDUP) X(V_MOVDDUP) X(V_MASKMOV) \
    X(V_ADDPS) X(V_ADDPD) X(V_ADDSS) X(V_ADDSD) X(V_MULPS) X(V_MULPD) X(V_MULSS) X(V_MULSD) X(V_SUBPS) X(V_SUBPD) X(V_SUBSS) X(V_SUBSD) \
    X(V_MINPS) X(V_MINPD) X(V_MINSS) X(V_MINSD) X(V_DIVPS) X(V_DIVPD) X(V_DIVSS) X(V_DIVSD) X(V_MAXPS) X(V_MAXPD) X(V_MAXSS) X(V_MAXSD) \
    X(V_SQRTPS) X(V_SQRTPD) X(V_SQRTSS) X(V_SQRTSD) X(V_CMPPS) X(V_CMPPD) X(V_CMPSS) X(V_CMPSD) X(V_RSQRTPS) X(V_RSQRTSS) X(V_RCPPS) X(V_RCPSS) \
    X(V_AND) X(V_ANDN) X(V_OR) X(V_XOR) X(V_COMISS) X(V_COMISD) X(V_SI2SS) X(V_SI2SD) X(V_TSS2SI) X(V_TSD2SI) X(V_SS2SI) X(V_SD2SI) \
    X(V_PS2PD) X(V_PD2PS) X(V_SS2SD) X(V_SD2SS) X(V_DQ2PS) X(V_PS2DQ) X(V_TPS2DQ) X(V_DQ2PD) X(V_PD2DQ) X(V_TPD2DQ) \
    X(V_SHUFPS) X(V_SHUFPD) X(V_UNPCKLPS) X(V_UNPCKHPS) X(V_UNPCKLQ) X(V_UNPCKHQ) X(V_MOVMSKPS) X(V_MOVMSKPD) X(V_HADDPS) X(V_HADDPD) X(V_HSUBPS) X(V_HSUBPD) X(V_ADDSUBPS) X(V_ADDSUBPD) \
    X(V_PADDB) X(V_PADDW) X(V_PADDD) X(V_PADDQ) X(V_PSUBB) X(V_PSUBW) X(V_PSUBD) X(V_PSUBQ) X(V_PADDSB) X(V_PADDSW) X(V_PADDUSB) X(V_PADDUSW) X(V_PSUBSB) X(V_PSUBSW) X(V_PSUBUSB) X(V_PSUBUSW) \
    X(V_PMULLW) X(V_PMULHW) X(V_PMULHUW) X(V_PMULUDQ) X(V_PMADDWD) X(V_PSADBW) X(V_PAVGB) X(V_PAVGW) X(V_PCMPEQB) X(V_PCMPEQW) X(V_PCMPEQD) X(V_PCMPGTB) X(V_PCMPGTW) X(V_PCMPGTD) \
    X(V_PMINUB) X(V_PMAXUB) X(V_PMINSW) X(V_PMAXSW) X(V_PSRLW) X(V_PSRLD) X(V_PSRLQ) X(V_PSRAW) X(V_PSRAD) X(V_PSLLW) X(V_PSLLD) X(V_PSLLQ) X(V_PSRLDQ) X(V_PSLLDQ) \
    X(V_PACKSSWB) X(V_PACKSSDW) X(V_PACKUSWB) X(V_PUNPCKLBW) X(V_PUNPCKLWD) X(V_PUNPCKHBW) X(V_PUNPCKHWD) X(V_PSHUFD) X(V_PSHUFHW) X(V_PSHUFLW) X(V_PINSRW) X(V_PEXTRW) X(V_PMOVMSKB) \
    X(V_PSHUFB) X(V_PHADDW) X(V_PHADDD) X(V_PHADDSW) X(V_PMADDUBSW) X(V_PHSUBW) X(V_PHSUBD) X(V_PHSUBSW) X(V_PSIGNB) X(V_PSIGNW) X(V_PSIGND) X(V_PMULHRSW) X(V_PABSB) X(V_PABSW) X(V_PABSD) X(V_PALIGNR) \
    X(V_PBLENDVB) X(V_BLENDVPS) X(V_BLENDVPD) X(V_PTEST) X(V_PMOVSXBW) X(V_PMOVSXBD) X(V_PMOVSXBQ) X(V_PMOVSXWD) X(V_PMOVSXWQ) X(V_PMOVSXDQ) X(V_PMOVZXBW) X(V_PMOVZXBD) X(V_PMOVZXBQ) X(V_PMOVZXWD) X(V_PMOVZXWQ) X(V_PMOVZXDQ) \
    X(V_PMULDQ) X(V_PCMPEQQ) X(V_PACKUSDW) X(V_PCMPGTQ) X(V_PMINSB) X(V_PMINSD) X(V_PMINUW) X(V_PMINUD) X(V_PMAXSB) X(V_PMAXSD) X(V_PMAXUW) X(V_PMAXUD) X(V_PMULLD) X(V_PHMINPOSUW) \
    X(V_ROUNDPS) X(V_ROUNDPD) X(V_ROUNDSS) X(V_ROUNDSD) X(V_BLENDPS) X(V_BLENDPD) X(V_PBLENDW) X(V_PEXTRB) X(V_PEXTRD) X(V_EXTRACTPS) X(V_PINSRB) X(V_INSERTPS) X(V_PINSRD) X(V_DPPS) X(V_DPPD) X(V_MPSADBW) \
    X(V_PCMPESTRM) X(V_PCMPESTRI) X(V_PCMPISTRM) X(V_PCMPISTRI)
#define X(n) O_##n,
enum Op { OPS(X) O_COUNT };
#undef X
extern const char *const op_name[];

enum { K_NONE, K_R, K_H, K_M, K_I, K_X }; // không có, thanh ghi, nửa cao AH..BH, bộ nhớ, hằng số, XMM
enum { NOREG = 0xff, SEG_FS = 1, SEG_GS = 2 };

typedef struct {
    u16 op;
    u8 len, size;               // size: cỡ toán hạng tính bằng byte
    u8 dk, d, sk, s;            // đích và nguồn: loại, số thanh ghi
    u8 base, index, scale, seg; // toán hạng bộ nhớ, nếu có. RIP đã cộng sẵn vào disp
    u8 msize, cond, rep, lock;  // msize: số byte đọc hay ghi ở bộ nhớ. rep: 2 là F3, 3 là F2
    u8 a32, modrm, esc;
    u8 v, vex;                  // vex: 1 nếu lệnh có tiền tố VEX. v: toán hạng thứ ba (vvvv), NOREG nếu không có. Cỡ 32 byte là lệnh 256 bit
    i64 disp;
    u64 imm;
} Insn;

void decode_init(void);
bool decode(const u8 *p, u64 rip, Insn *i);           // false và op = O_BAD nếu không hiểu
void execute(Cpu *c, const Insn *i, u64 next);        // chạy một lệnh, đặt c->rip
u32 cpu_eflags(const Cpu *c);
void cpu_set_eflags(Cpu *c, u32 f);
bool cpu_cond(const Cpu *c, int cc);
void set_mxcsr(Cpu *c, u32 v);
void x87_reset(Cpu *c);

// run.c
void run_init(void);
u64 guest_call(Cpu *c, u64 fn, int n, const u64 *arg); // gọi một hàm Windows x64 từ C
void code_changed(u64 at, u64 bytes);                  // vùng mã vừa bị ghi đè hoặc bỏ
void enable_tso(void);                                 // có luồng thứ hai: giữ thứ tự ghi nhớ kiểu x86
extern bool use_jit, tso, trace_api;
extern _Atomic u64 blocks_made, insns_made, host_bytes;

// jit.c
bool jit_init(void);
void *jit_block(u64 rip);                              // NULL: dùng interp
void jit_enter(Cpu *c, void *code);
void jit_link(void);
void jit_flush(void);
void *jit_find(u64 rip);

_Noreturn void die(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
