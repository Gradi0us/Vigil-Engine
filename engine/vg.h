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
    u32 pauses;                // còn bấy nhiêu lệnh PAUSE nữa thì báo spin_pause(). Nằm trong chỗ đệm trước st: không trường nào dời chỗ
    long double st[8];
    struct Thread *thread;
    sigjmp_buf *unwind;        // RtlUnwindEx nhảy về vòng chạy
    _Atomic u64 native;        // số lần gọi API, để thống kê và để biết trạng thái có đổi không
    _Atomic u32 poll;          // luồng khác muốn luồng này dừng lại ở ranh giới lệnh gần nhất
    V128 yh[16];               // nửa cao của YMM0..15
    _Atomic u32 in_api;        // đang ở trong một hàm C: trạng thái khách nằm yên trong Cpu
    u32 trap;                  // execute() ghi mã ngoại lệ Windows vào đây ngay trước raise(SIGILL): C000001D, C0000096, C000001E, C0000005, C0000409, 80000003, 80000004
    u32 af;                    // chỉ ở chế độ 32 bit: cờ AF của phép tính byte gần nhất, cho DAA, AAA...
    u32 ef_id;                 // bit 0: cờ AC, bit 1: cờ ID của EFLAGS. Không tác dụng gì, nhưng Java và nhiều chương trình lật thử hai cờ này để biết CPU có CPUID không
} Cpu;

// Quy ước của Insn cho lệnh AVX và lệnh mới (decode.c điền, interp.c và jit.c đọc)
//   - Dạng VEX của lệnh SSE dùng lại đúng tên O_V_* cũ, thêm vex = 1. Kết quả là đích = op(v, nguồn). v = NOREG: lệnh không có toán hạng vvvv,
//     tức là lệnh một nguồn (V_MOV, V_SQRTPS, V_PSHUFD...). Lệnh SSE kiểu cũ luôn có vex = 0, v = NOREG, và đích = op(đích, nguồn).
//   - size: 16 hoặc 32 là độ dài véc tơ. Riêng lệnh vô hướng (..SS, ..SD), lệnh có thanh ghi thường (V_MOVD, V_SI2SS, V_TSS2SI, V_PINSR*, V_PEXTR*, V_EXTRACTPS)
//     và V_PCMPESTR* vẫn là 4 hoặc 8 theo bit W như bản SSE. V_MOVMSKPS, V_MOVMSKPD, V_PMOVMSKB là độ dài véc tơ, vì đích luôn xoá tới bit 63.
//   - msize: số byte thật sự đọc hay ghi ở bộ nhớ. Dạng VEX 128 bit và vô hướng xoá yh của đích; lệnh SSE kiểu cũ giữ nguyên yh.
//   - Lệnh đổi cỡ: size vẫn là độ dài véc tơ L. V_PD2PS, V_PD2DQ, V_TPD2DQ cỡ 32 đọc 32 byte, đích chỉ 16 byte. V_PS2PD, V_DQ2PD, V_PMOVSX/ZX* cỡ 32 đọc nửa hay ít hơn.
//   - Dịch bit theo hằng số: sk = K_I, đích d, nguồn v. Dịch bit theo thanh ghi (V_PSRLW...): số bit luôn lấy ở 64 bit thấp của nguồn 16 byte, dùng chung cho cả hai nửa.
//   - V_PBLENDVB, V_BLENDVPS, V_BLENDVPD dạng VEX: imm là số thanh ghi XMM/YMM làm mặt nạ (bản cũ dùng XMM0). V_CMP* dạng VEX dùng đủ 5 bit của imm.
//   - VMOVSS/VMOVSD thanh ghi với thanh ghi: các ô trên lấy từ v. Dạng bộ nhớ: v = NOREG, các ô trên bằng 0. V_LOADL, V_LOADH, V_PINSR*, V_INSERTPS, V_SI2SS, V_SQRTSS...: phần còn lại lấy từ v.
//   Lệnh chỉ có ở AVX (luôn vex = 1):
//   - V_BROADCASTB/W/D/Q/F128: VBROADCASTSS và VPBROADCASTD là một, SD và Q là một, F128 và I128 là một.
//   - V_PERM2F128, V_INSERTF128, V_EXTRACTF128: gồm cả bản I128. V_PERMILPS/PD: v = NOREG thì theo imm, không thì dữ liệu ở v, điều khiển ở nguồn.
//   - V_PERMQ (cả VPERMPD): imm. V_PERMD (cả VPERMPS): chỉ số ở v, dữ liệu ở nguồn. VPBLENDD dùng chung V_BLENDPS.
//   - V_MASKMOVD/Q (cả VMASKMOVPS/PD): mặt nạ ở v. sk = K_M là đọc, dk = K_M là ghi. Làn bị che không được chạm bộ nhớ.
//   - V_GATHER: đích d, mặt nạ v, s = số thanh ghi XMM/YMM chứa chỉ số (index luôn là NOREG, địa chỉ nền là base + disp), scale như thường,
//     msize = cỡ một phần tử (4, 8), cond = cỡ một chỉ số (4, 8). size là L; số phần tử là size / max(msize, cond).
//   - V_SLLVD.. V_SRAVD: dữ liệu ở v, số bit ở nguồn.
//   - V_FMADD, V_FMSUB, V_FNMADD, V_FNMSUB, V_FMADDSUB, V_FMSUBADD: cond 0 là 132 (d*s+v), 1 là 213 (v*d+s), 2 là 231 (v*s+d). esc bit 0: double, bit 1: vô hướng.
//   - V_CVTPS2PH: imm chọn cách làm tròn (bit 2: theo MXCSR). V_CVTPH2PS cỡ L đọc L/2 byte.
//   - V_AES*, V_PCLMULQDQ có cả dạng cũ lẫn VEX (cỡ 32 làm từng nửa). V_SHA* chỉ có dạng cũ; V_SHA256RNDS2 đọc thêm XMM0.
//   Từ O_ANDN trở đi không phải lệnh véc tơ, dù số thứ tự lớn hơn O_V_MOV: dùng op_is_vec().
//   - ANDN d = ~v & s. BEXTR, BZHI, SARX, SHLX, SHRX: d = op(s, điều khiển v). PDEP, PEXT: d = op(v, mặt nạ s). MULX: v = nửa thấp, d = nửa cao của rdx * s.
//     BLSI, BLSMSK, BLSR: d là đích (đã lấy từ vvvv), nguồn s, v = NOREG. RORX: imm. ADCX, ADOX: d += s + cờ. RDRAND, RDSEED: đích d, cỡ size.
//   - XSAVE: cond 0 XSAVE, 1 XSAVEOPT, 2 XSAVEC. ENTER: imm = cỡ | mức << 16. LAR: cond 0 LAR, 1 LSL, 2 VERR, 3 VERW. RETF: cond 1 là IRET. EMMS.
//   - O_UD2 gồm mọi lệnh luôn sinh ngoại lệ: cond là một giá trị T_* dưới đây, imm là số của INT n. O_BAD (decode trả false) là byte không phải lệnh.
//   - MOV r, <thanh ghi đoạn> thành O_MOV với hằng số; PUSH FS/GS thành O_PUSH hằng số; POP FS/GS thành O_LEA rsp.
//   Cờ: ADCX chỉ đọc và ghi CF, ADOX chỉ OF. MULX, PDEP, PEXT, RORX, SARX, SHLX, SHRX, ENTER, XSAVE, XRSTOR, EMMS không đụng cờ. LAR chỉ ghi ZF.
//     ANDN, BEXTR, BLS*, BZHI, RDRAND, RDSEED, V_PTEST, V_TESTPS/PD ghi hết. RETF có cond = 1 nạp lại mọi cờ.
//   Thanh ghi thường bị ghi ngoài d: MULX cả v, ENTER rsp và rbp, RETF rsp, V_PCMP*STRI rcx. Ghi XMM ngoài d: V_GATHER xoá v, V_PCMP*STRM ghi XMM0,
//     V_ZEROALL, V_ZEROUPPER, XRSTOR ghi tất cả.
//   Khối phải dừng sau: O_UD2, O_BAD, O_RETF.
//   - MMX: mọi lệnh có thanh ghi mm, kể cả EMMS dạng cũ vẫn là O_EMMS. Quy ước nằm ngay trên mmx_exec() trong x87.c. sk = K_M cả khi lệnh ghi ra bộ nhớ
//     (7E, 7F, E7); esc và cond cho biết lệnh nào. Có thể ghi r[d] (C5, D7), r[s] (7E) hoặc x[d] (2A, D6 với F3).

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
    X(V_PCMPESTRM) X(V_PCMPESTRI) X(V_PCMPISTRM) X(V_PCMPISTRI) \
    X(V_BROADCASTB) X(V_BROADCASTW) X(V_BROADCASTD) X(V_BROADCASTQ) X(V_BROADCASTF128) X(V_PERM2F128) X(V_INSERTF128) X(V_EXTRACTF128) \
    X(V_PERMILPS) X(V_PERMILPD) X(V_PERMQ) X(V_PERMD) X(V_MASKMOVD) X(V_MASKMOVQ) X(V_GATHER) X(V_SLLVD) X(V_SLLVQ) X(V_SRLVD) X(V_SRLVQ) X(V_SRAVD) \
    X(V_FMADD) X(V_FMSUB) X(V_FNMADD) X(V_FNMSUB) X(V_FMADDSUB) X(V_FMSUBADD) X(V_CVTPH2PS) X(V_CVTPS2PH) X(V_TESTPS) X(V_TESTPD) X(V_ZEROUPPER) X(V_ZEROALL) \
    X(V_AESENC) X(V_AESENCLAST) X(V_AESDEC) X(V_AESDECLAST) X(V_AESIMC) X(V_AESKEYGEN) X(V_PCLMULQDQ) \
    X(V_SHA1RNDS4) X(V_SHA1NEXTE) X(V_SHA1MSG1) X(V_SHA1MSG2) X(V_SHA256RNDS2) X(V_SHA256MSG1) X(V_SHA256MSG2) \
    X(ANDN) X(BEXTR) X(BLSI) X(BLSMSK) X(BLSR) X(BZHI) X(MULX) X(PDEP) X(PEXT) X(RORX) X(SARX) X(SHLX) X(SHRX) X(ADCX) X(ADOX) X(RDRAND) X(RDSEED) \
    X(XSAVE) X(XRSTOR) X(ENTER) X(LAR) X(RETF) X(EMMS) X(MMX) \
    X(PUSHA) X(POPA) X(BOUND) X(ARPL) X(BCD) X(INTO)
#define X(n) O_##n,
enum Op { OPS(X) O_COUNT };
#undef X
extern const char *const op_name[];

enum { K_NONE, K_R, K_H, K_M, K_I, K_X }; // không có, thanh ghi, nửa cao AH..BH, bộ nhớ, hằng số, XMM
enum { NOREG = 0xff, SEG_FS = 1, SEG_GS = 2 };
enum { T_ILLEGAL, T_PRIV, T_LOCK, T_INT, T_ICEBP, T_SYSCALL, T_LONG }; // cond của O_UD2: UD2, lệnh đặc quyền, LOCK sai chỗ, INT n, F1, SYSCALL, dài quá 15 byte
static inline bool op_is_vec(int op) { return op >= O_V_MOV && op < O_ANDN; }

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

// Chế độ 32 bit (WOW64): cả tiến trình chạy mã 32 bit khi wow_on bật. Mặc định tắt, đường 64 bit chỉ thêm một lượt so cờ.
//   - decode() tự hiểu mã i386: mọi địa chỉ có a32 = 1 (cắt về 32 bit), tiền tố 67 cho a32 = 2 (cắt về 16 bit). PUSH, POP, CALL, RET cỡ 4 (hoặc 2).
//   - PUSHA, POPA, BOUND, ARPL, INTO và BCD (cond: 0 DAA, 1 DAS, 2 AAA, 3 AAS, 4 AAM imm, 5 AAD imm, 6 SALC) chỉ có ở mã 32 bit. x86_32.c chạy chúng.
//   - Bộ dịch chưa hiểu chế độ này: khi wow_on bật thì luôn chạy bằng thông dịch.
extern bool wow_on;                                   // decode.c
extern u64 wow_stub_low, wow_stub_high;               // cửa API của tiến trình 32 bit
bool execute32(Cpu *c, const Insn *i, u64 next);      // x86_32.c: false là lệnh chạy như ở mã 64 bit
void wow_native(Cpu *c, u32 index);                   // nt_wow.c
u64 wow_call(Cpu *c, u64 fn, int n, const u64 *arg);  // nt_wow.c: guest_call() cho mã 32 bit
extern u64 stub_low, stub_high;                       // vùng cửa API của run.c: chỉ ở đó F4 mới là O_NATIVE, nơi khác là HLT. Chưa đặt thì mọi F4 là cửa API
enum { VG_NO_FMA=1, VG_NO_F16C=2, VG_NO_BMI1=4, VG_NO_BMI2=8 };
extern unsigned vg_cpu_disable;
extern bool cpu_avx;                                  // interp.c: khai AVX, AVX2, FMA, F16C trong CPUID. VG_AVX=0 tắt
void decode_init(void);
bool decode(const u8 *p, u64 rip, Insn *i);           // false và op = O_BAD nếu không hiểu. execute() một O_BAD sẽ báo SIGILL
void execute(Cpu *c, const Insn *i, u64 next);        // chạy một lệnh, đặt c->rip
u32 cpu_eflags(const Cpu *c);
void cpu_set_eflags(Cpu *c, u32 f);
bool cpu_cond(const Cpu *c, int cc);
void set_mxcsr(Cpu *c, u32 v);
void x87_reset(Cpu *c);
void mmx_exec(Cpu *c, const Insn *i, u64 at);         // x87.c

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

// ---- bộ nhớ của tiến trình 32 bit ----
// Mã 32 bit chỉ thấy được địa chỉ dưới 2 GB. Khi wow_on bật, mọi vùng mà engine tự xin (malloc, mmap không nêu địa chỉ) đều nằm dưới đó. Tắt thì là hàm của libc như thường.
#include <malloc.h>
#include <stdlib.h>
#include <sys/mman.h>
void *wow_malloc(size_t n) __attribute__((weak)); void *wow_calloc(size_t n, size_t k) __attribute__((weak)); void *wow_realloc(void *p, size_t n) __attribute__((weak)); void wow_free(void *p) __attribute__((weak));
size_t wow_usable(void *p) __attribute__((weak)); char *wow_strdup(const char *s) __attribute__((weak)); void *wow_mmap(size_t n, int prot, int flags, int fd, off_t off) __attribute__((weak));
void wow_unmapped(const void *p, size_t n) __attribute__((weak)); // vùng thấp vừa trả lại: lần xin sau dùng ngay chỗ đó
#ifndef VG_PLAIN_MALLOC
static inline void *vg_malloc(size_t n) { return __builtin_expect(wow_on, 0) ? wow_malloc(n) : malloc(n); }
static inline void *vg_calloc(size_t n, size_t k) { return __builtin_expect(wow_on, 0) ? wow_calloc(n, k) : calloc(n, k); }
static inline void *vg_realloc(void *p, size_t n) { return __builtin_expect(wow_on, 0) ? wow_realloc(p, n) : realloc(p, n); }
static inline void vg_free(void *p) { if (__builtin_expect(wow_on, 0)) wow_free(p); else free(p); }
static inline size_t vg_usable(void *p) { return __builtin_expect(wow_on, 0) ? wow_usable(p) : malloc_usable_size(p); }
static inline char *vg_strdup(const char *s) { return __builtin_expect(wow_on, 0) ? wow_strdup(s) : strdup(s); }
static inline void *vg_mmap(void *at, size_t n, int prot, int flags, int fd, off_t off) { return __builtin_expect(wow_on, 0) && !at ? wow_mmap(n, prot, flags, fd, off) : mmap(at, n, prot, flags, fd, off); }
static inline int vg_munmap(void *p, size_t n) { int r = munmap(p, n); if (__builtin_expect(wow_on, 0) && !r) wow_unmapped(p, n); return r; }
#define malloc(n) vg_malloc(n)
#define calloc(n, k) vg_calloc(n, k)
#define realloc(p, n) vg_realloc(p, n)
#define free(p) vg_free(p)
#undef strdup
#define strdup(s) vg_strdup(s)
#define malloc_usable_size(p) vg_usable(p)
#define mmap(a, n, p, f, d, o) vg_mmap(a, n, p, f, d, o)
#define munmap(p, n) vg_munmap(p, n)
#endif
