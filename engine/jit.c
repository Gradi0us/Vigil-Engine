// Dịch khối mã x86-64 sang ARM64. Địa chỉ của mã Windows cũng là địa chỉ của máy, nên lệnh nạp và cất dùng thẳng.
//
// Trong mã đã dịch: RAX..R11 ở x4..x15, R12..R15 ở x19..x22, XMM0..15 ở v16..v31. x28 = Cpu, w26 = cờ theo kiểu c->nzcv, w27 = c->pf.
// x25 = bảng tra khối, x24 = hằng số địa chỉ dùng lại trong khối. Còn lại là nháp: x0..x3, x16, x17, x23, v0..v7. Không đụng x18 và v8..v15.
// Lệnh chưa dịch riêng thì gọi execute() của interp.c qua một đoạn chung, nên khối nào cũng chạy được.
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "vg.h"

#ifndef __aarch64__
bool jit_init(void) { return false; }
void *jit_block(u64 rip) { (void)rip; return NULL; }
void jit_enter(Cpu *c, void *code) { (void)c; (void)code; }
void jit_link(void) {}
void jit_flush(void) {}
void *jit_find(u64 rip) { (void)rip; return NULL; }
int jit_sync(Cpu *c, void *ucontext);
int jit_sync(Cpu *c, void *ucontext) { (void)c; (void)ucontext; return 0; }
#else
#include <errno.h>
#include <fcntl.h>
#include <stdlib.h>
#include <sys/auxv.h>
#include <sys/mman.h>
#include <sys/syscall.h>
#include <ucontext.h>
#include <unistd.h>

// Mã gốc của từng lệnh ARM với mọi thanh ghi bằng 0, lấy từ trình hợp ngữ. Lệnh NEON là cỡ byte hoặc 4s, cỡ khác cộng thêm bit.
enum {
    A_ADD = 0x0b000000, A_ADDS = 0x2b000000, A_SUB = 0x4b000000, A_SUBS = 0x6b000000, A_ADDI = 0x11000000, A_SUBSX = 0x6b200000, A_ADC = 0x1a000000,
    A_ADCS = 0x3a000000, A_SBC = 0x5a000000, A_SBCS = 0x7a000000, A_AND = 0x0a000000, A_ANDS = 0x6a000000, A_ORR = 0x2a000000, A_EOR = 0x4a000000,
    A_BIC = 0x0a200000, A_ORN = 0x2a200000, A_ANDI = 0x12000000, A_SBFM = 0x13000000, A_BFM = 0x33000000, A_UBFM = 0x53000000, A_EXTR = 0x13800000,
    A_UDIV = 0x1ac00800, A_SDIV = 0x1ac00c00, A_LSLV = 0x1ac02000, A_LSRV = 0x1ac02400, A_ASRV = 0x1ac02800, A_RORV = 0x1ac02c00, A_RBIT = 0x5ac00000,
    A_REV16 = 0x5ac00400, A_REVW = 0x5ac00800, A_REVX = 0xdac00c00, A_CLZ = 0x5ac01000, A_MADD = 0x1b000000, A_MSUB = 0x1b008000,
    A_SMULL = 0x9b207c00, A_UMULL = 0x9ba07c00, A_SMULH = 0x9b407c00, A_UMULH = 0x9bc07c00, A_CSEL = 0x1a800000, A_CSINC = 0x1a800400,
    A_CCMP = 0x7a400000, A_CCMNI = 0x3a400800, A_MOVZ = 0x52800000, A_MOVN = 0x12800000, A_MOVK = 0x72800000, A_CRC32CB = 0x1ac05000,
    A_CRC32CX = 0x9ac05c00, A_MRS_NZCV = 0xd53b4200, A_MSR_NZCV = 0xd51b4200, A_DMB_ISH = 0xd5033bbf, A_DMB_ISHLD = 0xd50339bf,
    A_DMB_ISHST = 0xd5033abf, A_LDADDAL = 0x38e00000, A_LDCLRAL = 0x38e01000, A_LDEORAL = 0x38e02000, A_LDSETAL = 0x38e03000, A_SWPAL = 0x38e08000,
    A_CASAL = 0x08e0fc00, A_LDAXR = 0x085ffc00, A_STLXR = 0x0800fc00, A_LDST_U = 0x39000000, A_LDST_S = 0x38000000, A_LDST_POST = 0x38000400,
    A_LDST_PRE = 0x38000c00, A_LDST_R = 0x38206800, A_STPX = 0xa9000000, A_LDPX = 0xa9400000, A_STPW = 0x29000000, A_LDPW = 0x29400000,
    A_STPQ = 0xad000000, A_LDPQ = 0xad400000, A_STPX_PRE = 0xa9800000, A_LDPX_POST = 0xa8c00000, A_LDRX_LIT = 0x58000000, A_LDRQ_LIT = 0x9c000000,
    A_ADR = 0x10000000, A_B = 0x14000000, A_BL = 0x94000000, A_BCOND = 0x54000000, A_CBZ = 0x34000000, A_CBNZ = 0x35000000, A_TBZ = 0x36000000,
    A_TBNZ = 0x37000000, A_BR = 0xd61f0000, A_BLR = 0xd63f0000, A_RET = 0xd65f03c0, A_BRK = 0xd4200000, A_FMOV_WS = 0x1e260000,
    A_FMOV_XD = 0x9e660000, A_FMOV_SW = 0x1e270000, A_FMOV_DX = 0x9e670000, A_FMOV_D = 0x1e604000, A_FADD_S = 0x1e202800, A_FMUL_S = 0x1e200800,
    A_FSUB_S = 0x1e203800, A_FDIV_S = 0x1e201800, A_FSQRT_S = 0x1e21c000, A_FCMP_S = 0x1e202000, A_FCVT_DS = 0x1e22c000, A_FCVT_SD = 0x1e624000,
    A_FRINTI_S = 0x1e27c000, A_FRINTN_S = 0x1e244000, A_FRINTM_S = 0x1e254000, A_FRINTP_S = 0x1e24c000, A_FRINTZ_S = 0x1e25c000,
    A_SCVTF_SW = 0x1e220000, A_FCVTZS_WS = 0x1e380000, A_FCMGT_S = 0x7ea0e400, A_FCMGE_S = 0x7e20e400, A_FCMEQ_S = 0x5e20e400, A_VAND = 0x4e201c00,
    A_VBIC = 0x4e601c00, A_VORR = 0x4ea01c00, A_VEOR = 0x6e201c00, A_VBSL = 0x6e601c00, A_VBIT = 0x6ea01c00, A_VBIF = 0x6ee01c00, A_VNOT = 0x6e205800,
    A_VADD = 0x4e208400, A_VSUB = 0x6e208400, A_VSQADD = 0x4e200c00, A_VUQADD = 0x6e200c00, A_VSQSUB = 0x4e202c00, A_VUQSUB = 0x6e202c00,
    A_VMUL = 0x4e209c00, A_VCMEQ = 0x6e208c00, A_VCMGT = 0x4e203400, A_VUMIN = 0x6e206c00, A_VUMAX = 0x6e206400, A_VSMIN = 0x4e206c00,
    A_VSMAX = 0x4e206400, A_VURHADD = 0x6e201400, A_VADDP = 0x4e20bc00, A_VUMAXP = 0x6e20a400, A_VUSHL = 0x6e204400, A_VSSHL = 0x4e204400,
    A_VABS = 0x4e20b800, A_VNEG = 0x6e20b800, A_VCMEQ0 = 0x4e209800, A_VCMLT0 = 0x4e20a800, A_VCNT = 0x0e205800, A_VADDV = 0x0e31b800,
    A_VUABD = 0x6e207400, A_VUADDLP = 0x6e202800, A_VZIP1 = 0x4e003800, A_VZIP2 = 0x4e007800, A_VUZP1 = 0x4e001800, A_VUZP2 = 0x4e005800,
    A_VTRN1 = 0x4e002800, A_VTRN2 = 0x4e006800, A_VREV64 = 0x4e200800, A_VSMULL = 0x0e20c000, A_VUMULL = 0x2e20c000, A_VXTN = 0x0e212800,
    A_VSQXTN = 0x0e214800, A_VUQXTN = 0x2e214800, A_VSQXTUN = 0x2e212800, A_VRSHRN = 0x0f088c00, A_VUSHR = 0x6f080400, A_VSSHR = 0x4f080400,
    A_VUSRA = 0x6f081400, A_VSHL = 0x4f085400, A_VSSHLL = 0x0f08a400, A_VUSHLL = 0x2f08a400, A_VEXT = 0x6e000000, A_VTBL1 = 0x4e000000,
    A_VTBL2 = 0x4e002000, A_VDUP_E = 0x4e010400, A_VDUP_G = 0x4e010c00, A_VDUP_GX = 0x4e080c00, A_VINS_E = 0x6e010400, A_VINS_G = 0x4e011c00,
    A_VUMOV = 0x0e013c00, A_VSMOV = 0x0e012c00, A_VMOVI = 0x4f00e400, A_VMOVI_SL24 = 0x4f006400, A_FADD = 0x4e20d400, A_FMUL = 0x6e20dc00,
    A_FSUB = 0x4ea0d400, A_FDIV = 0x6e20fc00, A_FSQRT = 0x6ea1f800, A_FADDP = 0x6e20d400, A_FCMEQ = 0x4e20e400, A_FCMGE = 0x6e20e400,
    A_FCMGT = 0x6ea0e400, A_FNEG = 0x6ea0f800, A_FRINTI = 0x6ea19800, A_FRINTN = 0x4e218800, A_FRINTM = 0x4e219800, A_FRINTP = 0x4ea18800,
    A_FRINTZ = 0x4ea19800, A_FCVTZS = 0x4ea1b800, A_SCVTF = 0x4e21d800, A_FCVTL = 0x0e617800, A_FCVTN = 0x0e616800, A_FMOV_ONE = 0x4f03f600,
    A_FMOV_S1 = 0x1e2e1000,
};

enum { TA = 16, TB = 17, RK = 24, RLOOK = 25, RNZ = 26, RPF = 27, RCPU = 28, ZR = 31, SLOT = 96, FRAME = 112 };
enum { EQ, NE, CS, CC, MI, PL, VS, VC, HI, LS, GE, LT, GT, LE, AL };
enum { LSL, LSR, ASR, ROR };
static inline int G(int r) { return r < 12 ? 4 + r : 7 + r; }
static inline int VR(int x) { return 16 + x; }
static inline int LG(int size) { return __builtin_ctz(size | 32); }
#define SF(sz) ((sz) == 8 ? 1u << 31 : 0u)

// ---- vùng mã ----
#ifndef JIT_REGION
#define JIT_REGION (64 << 20)                                           // bài kiểm thu nhỏ lại để thử chuyện hết vùng
#endif
enum { REGION = JIT_REGION, MAXI = 128, ROOM = 128 << 10, LOOK_BITS = 17, LOOK = 1 << LOOK_BITS, HASH = 1 << 16 };
typedef struct Block { u64 rip; void *code; struct Block *next; } Block;
typedef struct { u64 rip; u32 *at; i64 rx; int next; bool loop; } Link; // chỗ nhảy đang chờ khối đích; loop: vào bằng lối có dò dừng
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static u32 *ep, *ep_end;                                       // chỗ ghi tiếp
static i64 rx;                                                 // địa chỉ chạy trừ địa chỉ ghi
static u64 st_exit, st_look, st_help, st_helpx;                // các đoạn chung của vùng hiện tại
static void (*enter)(Cpu *, void *);
static _Atomic(void *) look[LOOK];                             // bảng tra trực tiếp: các bit thấp của rip -> mã. Ngay trước mã là rip của khối
static _Atomic(Block *) hash[HASH];
static _Atomic u64 gen;
static void *nowhere;                                          // khối giả cho ô trống
static Link *links; static int nlinks, caplinks, *linkhead;
static bool lse, crc;

static u64 here(void) { return (u64)ep + rx; }
static void w(u32 x) { *ep++ = x; }
static void clear_cache(u64 at, u64 n) { __builtin___clear_cache((char *)at, (char *)at + n); }

// ---- bộ phát lệnh ----
static void r3(u32 op, int d, int n, int m) { w(op | (u32)m << 16 | (u32)n << 5 | (u32)d); }
static void r2(u32 op, int d, int n) { w(op | (u32)n << 5 | (u32)d); }
static void r3s(u32 op, int d, int n, int m, int sh, int amt) { r3(op | (u32)sh << 22 | (u32)amt << 10, d, n, m); }
static void bf(u32 op, int sz, int d, int n, int immr, int imms) { r2(op | SF(sz) | (sz == 8 ? 1u << 22 : 0) | (u32)immr << 16 | (u32)imms << 10, d, n); }
static void mov(int sz, int d, int n) { if (d != n || sz != 8) r3(A_ORR | SF(sz), d, ZR, n); }
static void ubfx(int d, int n, int at, int bits) { bf(A_UBFM, 8, d, n, at, at + bits - 1); }
static void bfi(int sz, int d, int n, int at, int bits) { int z = sz * 8; bf(A_BFM, sz, d, n, (z - at) & (z - 1), bits - 1); }
static void shi(int sz, int kind, int d, int n, int c) { // dịch bằng hằng số, 0 <= c < số bit
    int z = sz * 8;
    if (kind == LSL) bf(A_UBFM, sz, d, n, (z - c) & (z - 1), z - 1 - c);
    else if (kind == ROR) r3(A_EXTR | SF(sz) | (sz == 8 ? 1u << 22 : 0) | (u32)c << 10, d, n, n);
    else bf(kind == LSR ? A_UBFM : A_SBFM, sz, d, n, c, z - 1);
}
static void csel(u32 op, int sz, int d, int n, int m, int cond) { r3(op | SF(sz) | (u32)cond << 12, d, n, m); }
static void cset(int d, int cond) { csel(A_CSINC, 4, d, ZR, ZR, cond ^ 1); }

// Hằng số cho lệnh logic: một dãy bit 1 quay vòng, lặp lại đều
static bool bitmask(u64 v, int sz, u32 *enc) {
    if (sz != 8) v = (u32)v | v << 32;
    if (!v || !~v) return false;
    int size = 64;
    while (size > 2) { int h = size / 2; u64 m = (1ull << h) - 1; if ((v & m) != (v >> h & m)) break; size = h; }
    u64 m = size == 64 ? ~0ull : (1ull << size) - 1;
    v &= m;
    int ones = __builtin_popcountll(v), at = v & 1 ? 64 - __builtin_clzll(~v & m) : __builtin_ctzll(v);
    at %= size;
    u64 r = at ? (v >> at | v << (size - at)) & m : v;
    if (r != (1ull << ones) - 1) return false;
    *enc = (u32)(size == 64) << 22 | (u32)((size - at) % size) << 16 | (u32)((-(size << 1) & 0x3f) | (ones - 1)) << 10;
    return true;
}
static bool logi(int sz, int opc, int d, int n, u64 v) { // opc: 0 and, 1 orr, 2 eor, 3 ands
    u32 e;
    if (!bitmask(v, sz, &e)) return false;
    r2(A_ANDI | SF(sz) | (u32)opc << 29 | e, d, n);
    return true;
}
static bool addi(int sz, bool sub, bool fl, int d, int n, i64 v) {
    if (v < 0 && v != INT64_MIN) v = -v, sub = !sub;
    u32 op = A_ADDI | SF(sz) | (u32)sub << 30 | (u32)fl << 29;
    if (v >= 0 && v < 4096) r2(op | (u32)v << 10, d, n);
    else if (v > 0 && !(v & 4095) && v < 1 << 24) r2(op | 1u << 22 | (u32)(v >> 12) << 10, d, n);
    else return false;
    return true;
}

// ---- trạng thái khi dịch một khối ----
enum { LC = 1, LZ = 2, LN = 4, LV = 8, LP = 16, LALL = 31 };          // CF ZF SF OF PF
enum { N_NONE, N_ADD, N_SUB, N_LOGIC, N_FCMP, N_REG, N_BIT };         // NZCV của ARM đang giữ cờ kiểu gì
enum { C_EXIT, C_MISS, C_SLOW, C_POLL };
typedef struct { u32 *site, *back; u64 rip; u8 what, nat; bool loop; const Insn *i; u64 next; } Cold;
typedef struct { u32 *site; u64 v[2]; bool q; } Lit;
typedef struct { u32 *site; Insn i; u64 rip, next; } Rec;             // theo sau khối: bản sao lệnh cho execute()
static Insn in[MAXI]; static u64 at[MAXI + 1]; static u8 lo[MAXI], taken[MAXI]; static int n_in, cur;
static Cold cold[MAXI * 5]; static int ncold;
static Lit lit[MAXI * 5]; static int nlit;
static Rec rec[MAXI * 5]; static int nrec;
static int nat, freg, fbit, fsz; static bool canon;                    // canon: w26 và w27 đang đúng
static u8 LO, TH;                                                      // cờ còn cần sau lệnh, và phần trong đó lệnh này không ghi
static u64 k24, NEXT, block_rip, block_code; static bool k24ok;
static int skip;                                                       // số lệnh sau đã được gộp vào lệnh này
static u8 gz[16], gnew;                                                // gz[r] = 8 hoặc 16: mọi bit từ đó lên của thanh ghi khách r đang bằng 0. gnew: giá trị mới cho đích của lệnh này
static u8 vz[16], vnew;                                                // tương tự cho XMM: 1 là chỉ 32 bit thấp khác 0, 2 là chỉ 64 bit thấp, 0 là không biết

static void set_at(u32 *site, u64 to) { // nối lệnh nhảy ở site tới địa chỉ chạy `to`
    i64 d = (i64)(to - ((u64)site + rx)) >> 2;
    u32 x = *site;
    if ((x & 0x7c000000) == 0x14000000) x = (x & 0xfc000000) | ((u32)d & 0x3ffffff);
    else if ((x & 0x7e000000) == 0x36000000) x = (x & ~(0x3fffu << 5)) | ((u32)d & 0x3fff) << 5;
    else x = (x & ~(0x7ffffu << 5)) | ((u32)d & 0x7ffff) << 5;
    __atomic_store_n(site, x, __ATOMIC_RELEASE);
}
static bool reach(const u32 *site, i64 rx_, u64 to) {
    i64 d = (i64)(to - ((u64)site + rx_)) >> 2;
    int bits = (*site & 0x7c000000) == 0x14000000 ? 26 : (*site & 0x7e000000) == 0x36000000 ? 14 : 19;
    return d >= -(1ll << (bits - 1)) && d < 1ll << (bits - 1);
}
static u32 *fwd(u32 x) { u32 *s = ep; w(x); return s; }                // nhảy tới, nối sau bằng bind
static void bind(u32 *s) { set_at(s, here()); }
static u32 bcond(int c) { return A_BCOND | (u32)c; }
static u32 cbz(int sz, bool nz, int r) { return (nz ? A_CBNZ : A_CBZ) | SF(sz) | (u32)r; }
static u32 tbz(bool nz, int r, int bit) { return (nz ? A_TBNZ : A_TBZ) | (u32)(bit >> 5) << 31 | (u32)(bit & 31) << 19 | (u32)r; }

static void lit_load(int d, u64 a, u64 b, bool q) {
    lit[nlit++] = (Lit){ ep, { a, b }, q };
    w((q ? A_LDRQ_LIT : A_LDRX_LIT) | (u32)d);
}
static void mov_imm(int sz, int d, u64 v) {
    if (sz != 8) v = (u32)v;
    u32 e;
    if (!(v >> 32)) {
        u32 l = v & 0xffff, h = v >> 16;
        if (!h) w(A_MOVZ | l << 5 | d);
        else if (!l) w(A_MOVZ | 1u << 21 | h << 5 | d);
        else if (h == 0xffff) w(A_MOVN | (~l & 0xffff) << 5 | d);
        else if (l == 0xffff) w(A_MOVN | 1u << 21 | (~h & 0xffff) << 5 | d);
        else if (bitmask(v, 4, &e)) r2(A_ANDI | 1u << 29 | e, d, ZR);
        else w(A_MOVZ | l << 5 | d), w(A_MOVK | 1u << 21 | h << 5 | d);
        return;
    }
    if (k24ok && addi(8, false, false, d, RK, (i64)(v - k24))) return;
    if (bitmask(v, 8, &e)) { r2(A_ANDI | SF(8) | 1u << 29 | e, d, ZR); return; }
    int nz = 0, nf = 0;
    for (int k = 0; k < 4; k++) { u32 h = v >> 16 * k & 0xffff; nz += h != 0; nf += h != 0xffff; }
    if (nz > 2 && nf > 2) { lit_load(d, v, 0, false); return; }
    bool neg = nf < nz, first = true;
    for (u32 k = 0; k < 4; k++) {
        u32 h = v >> 16 * k & 0xffff;
        if (h == (neg ? 0xffff : 0)) continue;
        w((first ? neg ? A_MOVN : A_MOVZ : A_MOVK) | SF(8) | k << 21 | (first && neg ? ~h & 0xffff : h) << 5 | d);
        first = false;
    }
    if (first) w(A_MOVN | SF(8) | d);
}
static void add_const(int sz, int d, int n, i64 v) { // không đụng cờ. d không được là x17 khi hằng số lớn
    if (sz == 4) v = (i32)v;
    if (!v) { mov(sz, d, n); return; }
    if (addi(sz, false, false, d, n, v)) return;
    i64 a = v < 0 ? -v : v;
    if (a > 0 && a < 1 << 24) { addi(sz, v < 0, false, d, n, a & ~4095ll); addi(sz, v < 0, false, d, d, a & 4095); return; }
    mov_imm(sz, TB, v);
    r3(A_ADD | SF(sz), d, n, TB);
}

// ---- địa chỉ bộ nhớ ----
typedef struct { int n, m, sh, off; bool stk; } Ea; // [n + off] hoặc [n + m << sh]. stk: qua RSP, không cần rào TSO
static Ea E;                                        // toán hạng bộ nhớ của lệnh đang dịch
static bool fits(i64 d, int lg) { return (d >= 0 && !(d & ((1 << lg) - 1)) && d >> lg < 4096) || (d >= -256 && d < 256); }
static Ea ea_off(int n, i64 d, int lg, bool stk) {
    if (fits(d, lg)) return (Ea){ n, -1, 0, (int)d, stk };
    int t = n == TA ? TB : TA;
    if (d > -(1 << 24) && d < 1 << 24) {
        i64 l = d & 4095;
        if (d - l > -(1 << 24) && fits(l, lg)) { addi(8, false, false, t, n, d - l); return (Ea){ t, -1, 0, (int)l, stk }; }
    }
    mov_imm(8, t, (u64)d);
    return (Ea){ n, t, 0, 0, stk };
}
static Ea ea_const(u64 a, int lg) { // địa chỉ biết trước: giữ một mốc trong x24 cho cả khối
    if (k24ok && fits((i64)(a - k24), lg)) return (Ea){ RK, -1, 0, (int)(i64)(a - k24), false };
    mov_imm(8, RK, a);
    k24 = a; k24ok = true;
    return (Ea){ RK, -1, 0, 0, false };
}
static Ea ea(const Insn *i, int lg) {
    bool stk = i->base == RSP && !i->seg;
    i64 d = i->disp;
    int c = i->base == NOREG ? -1 : G(i->base), x = i->index == NOREG ? -1 : G(i->index);
    if (i->a32) {
        if (x >= 0) { r3s(A_ADD, TA, c < 0 ? ZR : c, x, LSL, i->scale); c = TA; }
        if (c < 0) d = (u32)d;
        else { add_const(4, TA, c, d); c = TA; d = 0; }
    } else if (x >= 0) {
        if (c >= 0 && !d && !i->seg && (!i->scale || i->scale == lg)) return (Ea){ c, x, i->scale != 0, 0, stk };
        if (c < 0 && !i->scale) c = x;
        else { r3s(A_ADD | SF(8), TA, c < 0 ? ZR : c, x, LSL, i->scale); c = TA; }
    }
    if (i->seg) {
        size_t o = i->seg == SEG_GS ? offsetof(Cpu, gs) : offsetof(Cpu, fs);
        w(A_LDST_U | 3u << 30 | 1u << 22 | (u32)(o >> 3) << 10 | RCPU << 5 | TB);
        if (c < 0) c = TB; else { r3(A_ADD | SF(8), TA, TB, c); c = TA; }
    }
    return c < 0 ? ea_const((u64)d, lg) : ea_off(c, d, lg, stk);
}
static int ea_reg(Ea e) { // gộp thành một thanh ghi, cho lệnh nguyên tử
    if (e.m >= 0) { r3s(A_ADD | SF(8), TA, e.n, e.m, LSL, e.sh); return TA; } // sh chỉ là 0 hoặc 1: lệnh nguyên tử luôn gọi ea() với lg = 0
    if (!e.off) return e.n;
    add_const(8, TA, e.n, e.off);
    return TA;
}
static void mem(int v, u32 opc, int lg, int t, Ea e) { // opc: 0 cất, 1 nạp, 2 nạp mở dấu tới 64 bit, 3 tới 32 bit
    u32 x = (lg < 4 ? (u32)lg << 30 : 0) | (u32)v << 26 | (lg == 4 ? opc | 2 : opc) << 22 | (u32)t | (u32)e.n << 5;
    if (e.m >= 0) w(A_LDST_R | x | (u32)e.m << 16 | (u32)e.sh << 12);
    else if (e.off >= 0 && !(e.off & ((1 << lg) - 1)) && e.off >> lg < 4096) w(A_LDST_U | x | (u32)(e.off >> lg) << 10);
    else w(A_LDST_S | x | ((u32)e.off & 0x1ff) << 12);
}
static void after_load(void) { if (tso && !E.stk) w(A_DMB_ISHLD); }
static void ldx(u32 opc, int lg, int t) { mem(0, opc, lg, t, E); after_load(); }
static void ld(int lg, int t) { ldx(1, lg, t); }
static void st(int lg, int t) { if (tso && !E.stk) w(A_DMB_ISHST); mem(0, 0, lg, t, E); }
static void vld(int lg, int t) { mem(1, 1, lg, t, E); after_load(); }
static void vst(int lg, int t) { if (tso && !E.stk) w(A_DMB_ISHST); mem(1, 0, lg, t, E); }
static void cpu_ld(int lg, int t, size_t o) { mem(0, 1, lg, t, (Ea){ RCPU, -1, 0, (int)o, true }); }
static void cpu_st(int lg, int t, size_t o) { mem(0, 0, lg, t, (Ea){ RCPU, -1, 0, (int)o, true }); }

// ---- cờ ----
static const u8 cc_use[16] = { LV, LV, LC, LC, LZ, LZ, LC | LZ, LC | LZ, LN, LN, LP, LP, LN | LV, LN | LV, LZ | LN | LV, LZ | LN | LV };
static bool x87_flags(const Insn *i) { return i->modrm >= 0xc0 && (i->esc == 0xda || i->esc == 0xdb || i->esc == 0xdf); }
static u8 flag_use(const Insn *i) {
    switch (i->op) {
    case O_ADC: case O_SBB: case O_RCL: case O_RCR: case O_CMC: return LC;
    case O_JCC: case O_SETCC: case O_CMOV: return cc_use[i->cond];
    case O_PUSHF: return LALL;
    case O_LAHF: return LALL & ~LV;
    case O_LOOPE: case O_LOOPNE: return LZ;
    case O_X87: return x87_flags(i) ? LALL : 0;
    default: return 0;
    }
}
static u8 flag_def(const Insn *i) { // cờ chắc chắn bị ghi đè. Cờ mà Intel nói là không xác định cũng tính là đã ghi đè
    switch (i->op) {
    case O_ADD: case O_OR: case O_ADC: case O_SBB: case O_AND: case O_SUB: case O_XOR: case O_CMP: case O_TEST: case O_NEG:
    case O_MUL: case O_IMUL: case O_IMUL2: case O_IMUL3: case O_DIV: case O_IDIV: case O_BSF: case O_BSR: case O_TZCNT: case O_LZCNT: case O_POPCNT:
    case O_CMPXCHG: case O_XADD: case O_V_COMISS: case O_V_COMISD: case O_V_PTEST: case O_POPF:
    case O_V_PCMPESTRM: case O_V_PCMPESTRI: case O_V_PCMPISTRM: case O_V_PCMPISTRI: return LALL;
    case O_INC: case O_DEC: return LALL & ~LC;
    case O_BT: case O_BTS: case O_BTR: case O_BTC: return LALL & ~LZ;
    case O_SAHF: return LALL & ~LV;
    case O_CLC: case O_STC: case O_CMC: return LC;
    case O_CMPXCHG16: return LZ;
    case O_CMPS: case O_SCAS: return i->rep ? 0 : LALL;
    case O_SHL: case O_SHR: case O_SAL: case O_SAR: return i->sk == K_I && i->imm & (i->size == 8 ? 63 : 31) ? LALL : 0;
    case O_SHLD: case O_SHRD: return !i->cond && i->imm & (i->size == 8 ? 63 : 31) ? LALL : 0;
    case O_ROL: case O_ROR: return i->sk == K_I && i->imm & (i->size == 8 ? 63 : 31) ? LC | LV : 0;
    default: return 0;
    }
}
static void parity(int d) { // bit 0 của d = 1 khi số bit 1 của w27 là lẻ, tức PF = 0
    r3s(A_EOR, d, RPF, RPF, LSR, 4); r3s(A_EOR, d, d, d, LSR, 2); r3s(A_EOR, d, d, d, LSR, 1);
}
static void canon_from(int kind) { // NZCV của máy -> w26, w27
    switch (kind) {
    case N_ADD: case N_LOGIC: w(A_MRS_NZCV | RNZ); break;
    case N_SUB: w(A_MRS_NZCV | RNZ); logi(4, 2, RNZ, RNZ, FC); break;
    case N_FCMP: // lớn hơn: không cờ nào; nhỏ hơn: CF; bằng: ZF; có NaN: ZF PF CF
        mov_imm(4, RNZ, FC); csel(A_CSEL, 4, RNZ, RNZ, ZR, LT);
        mov_imm(4, 3, FZ); csel(A_CSEL, 4, RNZ, 3, RNZ, EQ);
        mov_imm(4, 3, FZ | FC); csel(A_CSEL, 4, RNZ, 3, RNZ, VS);
        cset(RPF, VC);
        break;
    }
}
static void to_canon(void) { if (!canon) canon_from(nat); canon = true; }
static void clobber(void) { if (TH) to_canon(); nat = N_NONE; }          // gọi trước khi phát lệnh làm hỏng NZCV
static void made(int kind) { nat = kind; canon = false; }
static void set_pf(int r) { if (LO & LP && r != RPF) mov(4, RPF, r); }
static void put_cf(int r) { bfi(4, RNZ, r, 29, 1); }

// Đưa điều kiện x86 về một điều kiện ARM. Với so sánh số thực, E và NE cần hai điều kiện: trả về mã riêng.
enum { FP_E = 16, FP_NE };
static int cond(int cc) {
    static const u8 sub[16] = { VS, VC, CC, CS, EQ, NE, LS, HI, MI, PL, 0, 0, LT, GE, LE, GT };
    static const u8 fcm[16] = { AL, AL, LT, GE, FP_E, FP_NE, LE, GT, AL, AL, VS, VC, AL, AL, AL, AL };
    if (nat == N_FCMP && fcm[cc] != AL) return fcm[cc];
    if (cc >> 1 == 5) {
        if (LO || nat == N_FCMP) to_canon();
        nat = N_NONE;
        parity(0);
        logi(4, 3, ZR, 0, 1);
        return cc & 1 ? NE : EQ;
    }
    if (nat == N_SUB) return sub[cc];
    if (nat == N_LOGIC && cc >> 1 == 3) return cc & 1 ? NE : EQ;
    if ((nat == N_ADD || nat == N_LOGIC) && cc >> 1 != 3) return cc >> 1 == 1 ? sub[cc] ^ 1 : sub[cc];
    to_canon();
    if (cc >> 1 == 3) { logi(4, 2, 3, RNZ, FC); w(A_MSR_NZCV | 3); nat = N_SUB; return sub[cc]; }
    w(A_MSR_NZCV | RNZ); nat = N_ADD;
    return cc >> 1 == 1 ? sub[cc] ^ 1 : sub[cc];
}

// ---- ra khỏi khối ----
static Block *find(u64 rip) {
    for (Block *b = atomic_load_explicit(&hash[(rip ^ rip >> 16) & (HASH - 1)], memory_order_acquire); b; b = b->next) if (b->rip == rip) return b;
    return NULL;
}
static void wait_link(u64 rip, u32 *site, bool loop) {
    if (nlinks == caplinks) {
        int cap = caplinks ? caplinks * 2 : 1024;
        Link *p = realloc(links, cap * sizeof *p);
        if (!p) return;
        links = p; caplinks = cap;
    }
    int h = (rip ^ rip >> 16) & (HASH - 1);
    links[nlinks] = (Link){ rip, site, rx, linkhead[h], loop };
    linkhead[h] = ++nlinks;
}
static u64 target_code(u64 rip) { if (rip == block_rip) return block_code; Block *b = find(rip); return b ? (u64)b->code : 0; }
// x là lệnh nhảy (có hoặc không điều kiện) chưa có đích. spill: ở đích cần cờ chuẩn mà ở đây chưa có
static void branch(u32 x, u64 rip, bool spill) {
    bool loop = cur < n_in && rip <= at[cur] && in[cur].op != O_CALL;   // nhảy ngược: vào khối đích bằng lối có dò dừng
    u32 *s = fwd(x);
    u64 to = target_code(rip);
    if (to && !spill && reach(s, rx, to)) { set_at(s, to - 8 * loop); return; }
    cold[ncold++] = (Cold){ .site = s, .rip = rip, .what = C_EXIT, .nat = spill ? nat : N_NONE, .loop = loop };
}
static void indirect(void) { // tới rip trong x16
    if (in[cur].op == O_JMP) {                                          // vòng lặp khép bằng nhảy gián tiếp, như bảng rẽ của trình thông dịch
        cpu_ld(2, TB, offsetof(Cpu, poll));
        cold[ncold++] = (Cold){ .site = fwd(cbz(4, true, TB)), .what = C_MISS };
    }
    bf(A_UBFM, 4, TB, TA, 0, LOOK_BITS - 1);
    w(A_LDST_R | 3u << 30 | 1u << 22 | 1u << 12 | TB << 16 | RLOOK << 5 | TB);
    w(A_LDST_S | 3u << 30 | 1u << 22 | (0x1f0u) << 12 | TB << 5);
    r3(A_SUB | SF(8), 0, 0, TA);
    cold[ncold++] = (Cold){ .site = fwd(cbz(8, true, 0)), .what = C_MISS };
    r2(A_BR, 0, TB);
}
static void rec_ref(const Insn *i, u64 next) { rec[nrec++] = (Rec){ ep, *i, next - i->len, next }; w(A_ADR | 1); }
static void slow(u32 x) { // nhánh hiếm: x nhảy sang đoạn gọi execute() rồi về ngay sau lệnh này. Nối `back` bằng slow_done
    cold[ncold++] = (Cold){ .site = fwd(x), .what = C_SLOW, .i = &in[cur], .next = NEXT };
}
static void slow_done(int from) { for (int k = from; k < ncold; k++) cold[k].back = ep, cold[k].nat = nat; }
static u32 branch_to(u32 op, u64 to) { return op | ((u32)((i64)(to - here()) >> 2) & 0x3ffffff); }

static void call_helper(const Insn *i, bool leave) {
    if (flag_use(i) | TH) to_canon();
    rec_ref(i, NEXT);
    w(branch_to(leave ? A_B : A_BL, leave ? st_helpx : st_help));
    nat = N_NONE; canon = true;
}
static void finish_cold(void) {
    for (int k = 0; k < ncold; k++) {
        Cold *c = &cold[k];
        set_at(c->site, here());
        if (c->what == C_MISS) { w(branch_to(A_B, st_exit)); continue; }
        if (c->what == C_POLL) { lit_load(TA, c->rip, 0, false); w(branch_to(A_B, st_exit)); continue; }
        if (c->what == C_SLOW) {
            rec_ref(c->i, c->next); w(branch_to(A_BL, st_help));
            if (c->nat == N_SUB) { logi(4, 2, 0, RNZ, FC); w(A_MSR_NZCV); } else if (c->nat) w(A_MSR_NZCV | RNZ); // về đúng trạng thái NZCV của đường chính
            w(branch_to(A_B, (u64)c->back + rx));
            continue;
        }
        if (c->nat) canon_from(c->nat);
        u64 to = target_code(c->rip);
        u32 *b = fwd(A_B | 1);                                          // chỗ vá: lúc đầu nhảy sang lệnh kế
        if (to && reach(b, rx, to)) { set_at(b, to - 8 * c->loop); continue; }
        if (!to) { wait_link(c->rip, b, c->loop); if (!c->nat) wait_link(c->rip, c->site, c->loop); }
        lit_load(TA, c->rip, 0, false);
        w(branch_to(A_B, st_look));
    }
}
static void finish_data(void) {
    for (int q = 1; q >= 0; q--) {
        for (int k = 0; k < nlit; k++) {
            if (lit[k].q != q) continue;
            int j = 0;
            while (j < k && (lit[j].q != q || lit[j].v[0] != lit[k].v[0] || lit[j].v[1] != lit[k].v[1])) j++;
            if (j < k) { *lit[k].site |= ((((*lit[j].site >> 5) & 0x7ffff) + (u32)(lit[j].site - lit[k].site)) & 0x7ffff) << 5; continue; }
            while (here() & (q ? 15 : 7)) w(0);
            set_at(lit[k].site, here());
            memcpy(ep, lit[k].v, q ? 16 : 8); ep += q ? 4 : 2;
        }
    }
    while (here() & 7) w(0);
    for (int k = 0; k < nrec; k++) {
        set_at(rec[k].site, here());
        memcpy(ep, &rec[k].i, sizeof(Rec) - offsetof(Rec, i));
        ep += (sizeof(Rec) - offsetof(Rec, i)) / 4;
    }
}

// ---- toán hạng ----
static bool has_mem(const Insn *i) { return i->dk == K_M || i->sk == K_M; }
static int get(int kind, int r, int sz, int t) { // về một thanh ghi. Với cỡ 1 và 2, thanh ghi khách có thể còn rác ở bit cao
    if (kind == K_R) return G(r);
    if (kind == K_H) ubfx(t, G(r), 8, 8); else ld(LG(sz), t);
    return t;
}
static int src(const Insn *i, int t) {
    if (i->sk == K_I) { mov_imm(i->size, t, i->imm); return t; }
    return get(i->sk, i->s, i->size, t);
}
static int dst(const Insn *i, int t) { return get(i->dk, i->d, i->size, t); }
static void put_to(int kind, int r, int sz, int v) {
    if (kind == K_M) st(LG(sz), v);
    else if (kind == K_H) bfi(8, G(r), v, 8, 8);
    else if (sz >= 4) mov(sz, G(r), v);
    else bfi(8, G(r), v, 0, sz * 8);
}
static void put(const Insn *i, int v) { put_to(i->dk, i->d, i->size, v); }

static bool next_jcc(void) { return cur + 1 < n_in && in[cur + 1].op == O_JCC && !lo[cur + 1]; } // cờ chỉ để cho lệnh nhảy kế tiếp

// Một phép tính hai toán hạng kèm cờ. b < 0: dùng hằng số v. d: đích khi cỡ là 4, 8. Trả về số bit mà kết quả cỡ 1, 2 đang bị dời lên trong d
static int arith(int op, int sz, int d, int a, int b, i64 v) {
    bool fl = LO != 0, sub = op == O_SUB || op == O_CMP, add = op == O_ADD;
    if (sz >= 4) {
        if (d == ZR && LO & LP) d = RPF;
        if (add || sub) {
            if (b >= 0 || !addi(sz, sub, fl, d, a, sz == 4 ? (i32)v : v)) {
                if (b < 0) mov_imm(sz, b = 1, (u64)v);
                r3((sub ? fl ? A_SUBS : A_SUB : fl ? A_ADDS : A_ADD) | SF(sz), d, a, b);
            }
            if (fl) made(sub ? N_SUB : N_ADD);
        } else {
            int opc = op == O_OR ? 1 : op == O_XOR ? 2 : fl ? 3 : 0;
            static const u32 ops[4] = { A_AND, A_ORR, A_EOR, A_ANDS };
            if (d == ZR && opc != 3) d = 2;
            if (b >= 0 || !logi(sz, opc, d, a, (u64)v)) {
                if (b < 0) mov_imm(sz, b = 1, (u64)v);
                r3(ops[opc] | SF(sz), d, a, b);
            }
            if (fl && opc != 3) r3(A_ANDS | SF(sz), ZR, d, d);
            if (fl) made(N_LOGIC);
        }
        if (d != ZR) set_pf(d);
        return 0;
    }
    int bits = sz * 8, sh = 32 - bits;
    u32 iv = (u32)v & ((1u << bits) - 1);
    if (add || sub) {
        if (!fl) {
            if (b >= 0 || !addi(4, sub, false, d, a, sz == 1 ? (i8)v : (i16)v)) { if (b < 0) mov_imm(4, b = 1, iv); r3(sub ? A_SUB : A_ADD, d, a, b); }
            return 0;
        }
        shi(4, LSL, 0, a, sh);
        if (b < 0) { if (!addi(4, sub, true, d, 0, (i32)(iv << sh))) mov_imm(4, 1, iv << sh), r3(sub ? A_SUBS : A_ADDS, d, 0, 1); }
        else r3s(sub ? A_SUBS : A_ADDS, d, 0, b, LSL, sh);
        made(sub ? N_SUB : N_ADD);
        if (LO & LP) shi(4, LSR, RPF, d, sh);
        return sh;
    }
    if (op == O_AND && fl && a == b) {                                         // TEST al, al
        if (LO & LN || !logi(4, 3, ZR, a, (1u << bits) - 1)) r3s(A_ADDS, ZR, ZR, a, LSL, sh);
        made(N_LOGIC); set_pf(a);
        return -1;
    }
    int opc = op == O_OR ? 1 : op == O_XOR ? 2 : 0;
    static const u32 ops[3] = { A_AND, A_ORR, A_EOR };
    if (!opc && fl && !(LO & LN) && b < 0 && logi(4, 3, d, a, iv)) { made(N_LOGIC); set_pf(d); return 0; }
    if (b >= 0 || !logi(4, opc, d, a, iv)) { if (b < 0) mov_imm(4, b = 1, iv); r3(ops[opc], d, a, b); }
    if (fl) { r3s(A_ADDS, ZR, ZR, d, LSL, sh); made(N_LOGIC); set_pf(d); }
    return 0;
}
static void put_sh(const Insn *i, int v, int sh) { // cất kết quả đang nằm ở bit cao
    if (sh && i->dk == K_R) { bf(A_BFM, 8, G(i->d), v, sh, 31); return; }
    if (sh) shi(4, LSR, v, v, sh);
    put(i, v);
}

static void alu(const Insn *i) {
    int op = i->op == O_TEST ? O_AND : i->op, sz = i->size;
    bool keep = i->op != O_CMP && i->op != O_TEST, same = i->dk == i->sk && i->d == i->s && i->dk != K_M;
    if (has_mem(i)) E = ea(i, LG(sz));
    if (op == O_XOR && same && i->dk == K_R && sz >= 4) {
        w(A_MOVZ | (u32)G(i->d)); gnew = 8;
        if (LO) { r3(A_ANDS, ZR, ZR, ZR); made(N_LOGIC); if (LO & LP) w(A_MOVZ | RPF); }
        return;
    }
    if (!keep && !LO) { if (has_mem(i)) ld(LG(sz), 0); return; }               // vẫn phải chạm bộ nhớ: mã dò trang ngăn xếp dựa vào đó
    int a = dst(i, 0);
    if (!keep && next_jcc()) {                                                 // gộp với lệnh nhảy: cbz, tbz
        int cc = in[cur + 1].cond;
        bool zero = (i->op == O_TEST && same) || (i->op == O_CMP && i->sk == K_I && !i->imm), wide = sz >= 4 || i->dk != K_R;
        bool z = (cc >> 1 == 2 || cc >> 1 == 3) && wide, s = cc >> 1 == 4 || cc >> 1 == 6;
        if (zero && (z || s)) { nat = z ? N_REG : N_BIT; canon = false; freg = a; fsz = sz == 8 ? 8 : 4; fbit = sz * 8 - 1; return; }
        u64 v = sz == 8 ? i->imm : i->imm & ((1ull << sz * 8) - 1);
        if (i->op == O_TEST && i->sk == K_I && v && !(v & (v - 1)) && cc >> 1 == 2) { nat = N_BIT; canon = false; freg = a; fbit = __builtin_ctzll(v); in[cur + 1].cond ^= 1; return; }
        // tbz nhảy khi bit bằng 0, tức ZF = 1: đảo điều kiện để dùng chung cách hiểu "bit bằng 1 thì nhảy" với S
    }
    int b = i->sk == K_I ? -1 : src(i, 1);
    if (i->op == O_CMP && sz < 4 && !(LO & (LN | LV))) {                       // chỉ cần CF, ZF: mở rộng bằng 0 rồi so thẳng
        if (i->dk == K_R) { ubfx(0, a, 0, sz * 8); a = 0; }
        i64 v = i->imm & ((1u << sz * 8) - 1);
        int d = LO & LP ? RPF : ZR;
        if (b >= 0) r3(A_SUBSX | (u32)(sz - 1) << 13, d, a, b);
        else if (!addi(4, true, true, d, a, v)) mov_imm(4, 1, (u64)v), r3(A_SUBS, d, a, 1);
        made(N_SUB);
        return;
    }
    int d = sz >= 4 ? !keep ? ZR : i->dk == K_R ? G(i->d) : 2 : 2;
    int sh = arith(op, sz, d, a, b, (i64)i->imm);
    if (keep && d == 2 && sh >= 0) put_sh(i, d, sh);                           // sh < 0: AND với chính nó, đích không đổi
    if (keep && op == O_AND && i->sk == K_I && sz >= 4 && i->imm < 256) gnew = 8;
}

// Đưa CF vào cờ C của ARM. inv: cần C = !CF (cho SBC)
static void load_carry(bool inv) {
    if (!inv && (nat == N_ADD || nat == N_LOGIC)) return;
    if (inv && nat == N_SUB) return;
    to_canon();
    if (inv) { logi(4, 2, 3, RNZ, FC); w(A_MSR_NZCV | 3); } else w(A_MSR_NZCV | RNZ);
}
static bool adc(const Insn *i) {
    int sz = i->size;
    if (sz < 4 || i->lock) return false;
    if (has_mem(i)) E = ea(i, LG(sz));
    int a = dst(i, 0), b = src(i, 1), d = i->dk == K_R ? G(i->d) : 2;
    bool sub = i->op == O_SBB;
    load_carry(sub);
    r3((sub ? LO ? A_SBCS : A_SBC : LO ? A_ADCS : A_ADC) | SF(sz), d, a, b);
    if (LO) made(sub ? N_SUB : N_ADD);
    set_pf(d);
    if (d == 2) put(i, d);
    return true;
}
static void incdec(const Insn *i, int a) { // phần tính của INC, DEC: giữ nguyên CF. a: giá trị cũ, kết quả ghi vào đích
    int sz = i->size, d = sz >= 4 && i->dk == K_R ? G(i->d) : 2, op = i->op == O_INC ? O_ADD : O_SUB;
    if (LO & LC) to_canon();
    int sh = arith(op, sz, d, a, -1, 1);
    if (LO & LC) { ubfx(3, RNZ, 29, 1); w(A_MRS_NZCV | RNZ); put_cf(3); canon = true; nat = N_NONE; }
    if (d == 2 && !i->lock) put_sh(i, d, sh);
}

// Lệnh nguyên tử trên bộ nhớ
static void atomic_at(const Insn *i, int p) { // p: thanh ghi giữ địa chỉ
    int sz = i->size, lg = LG(sz), op = i->op, x = 1;
    u32 S = (u32)lg << 30;
    if (op == O_INC || op == O_DEC) mov_imm(8, 1, 1); else x = src(i, 1);
    if (op == O_CMPXCHG) {
        int acc = G(RAX);
        if (lse) { mov(8, 0, acc); r3(A_CASAL | S, x, p, 0); }
        else {
            u32 *l = ep; r2(A_LDAXR | S, 0, p); r3(A_EOR | SF(sz), 2, 0, acc);
            if (sz < 4) ubfx(2, 2, 0, sz * 8);
            u32 *out = fwd(cbz(sz, true, 2)); r3(A_STLXR | S, x, p, 3); u32 *b = fwd(cbz(4, true, 3)); set_at(b, (u64)l + rx); bind(out); w(A_DMB_ISH);
        }
        u8 keep = LO; if (sz >= 4) LO |= LZ;
        arith(O_CMP, sz, sz >= 4 ? ZR : 2, acc, 0 + (sz < 4 ? (mov(4, 1, 0), 1) : 0), 0);
        LO = keep;
        if (sz >= 4) csel(A_CSEL, 8, acc, acc, 0, EQ); else bfi(8, acc, 1, 0, sz * 8);
        return;
    }
    bool sub = op == O_SUB || op == O_DEC, add = op == O_ADD || op == O_INC || op == O_XADD;
    if (lse) {
        int v = x;
        if (sub) r3(A_SUB | SF(8), v = 2, ZR, x);
        if (op == O_AND) r3(A_ORN | SF(8), v = 2, ZR, x);
        u32 o = add || sub ? A_LDADDAL : op == O_AND ? A_LDCLRAL : op == O_OR ? A_LDSETAL : op == O_XOR ? A_LDEORAL : A_SWPAL;
        r3(o | S, 0, p, v);
    } else {
        u32 *l = ep; r2(A_LDAXR | S, 0, p);
        int v = x;
        if (op != O_XCHG) r3((add ? A_ADD : sub ? A_SUB : op == O_AND ? A_AND : op == O_OR ? A_ORR : A_EOR) | SF(sz), v = 2, 0, x);
        r3(A_STLXR | S, v, p, 3); u32 *b = fwd(cbz(4, true, 3)); set_at(b, (u64)l + rx); w(A_DMB_ISH);
    }
    if (op == O_XCHG) { put_to(i->sk, i->s, sz, 0); return; }
    if (op == O_INC || op == O_DEC) { if (LO) incdec(i, 0); return; }
    if (LO) {
        int a = 0;
        if (sz < 4 && (add || sub)) { mov(4, 3, 0); a = 3; }                   // arith dùng x0 làm nháp cho cỡ nhỏ
        arith(op == O_XADD ? O_ADD : op, sz, sz >= 4 ? op == O_XADD ? 2 : ZR : 2, a, x, 0);
        if (a == 3 && op == O_XADD) { put_to(i->sk, i->s, sz, 3); return; }
    }
    if (op == O_XADD) put_to(i->sk, i->s, sz, 0);
}
static bool atomic(const Insn *i) {
    if (i->op == O_ADC || i->op == O_SBB || i->dk != K_M) return false;
    if (TH) to_canon();
    E = ea(i, 0);
    int p = ea_reg(E), from = ncold;
    if (i->size > 1) { ubfx(3, p, 0, LG(i->size)); slow(cbz(4, true, 3)); }     // ARM không cho lệch hàng: để execute() lo
    atomic_at(i, p);
    slow_done(from);
    return true;
}

static bool shift(const Insn *i) {
    int sz = i->size, bits = sz * 8, op = i->op, m = sz == 8 ? 63 : 31;
    bool imm = i->sk == K_I, rot = op == O_ROL || op == O_ROR;
    int c = (int)i->imm & m, kind = op == O_SHR ? LSR : op == O_SAR ? ASR : op == O_ROL || op == O_ROR ? ROR : LSL;
    if (op == O_RCL || op == O_RCR) return false;
    if (!imm && LO & (rot ? LC | LV : LALL)) return false;
    if (rot && LO & (LC | LV)) return false;
    if (rot && sz < 4 && !imm) return false;
    if (imm && !c && sz < 4) return true;
    if (has_mem(i)) E = ea(i, LG(sz));
    int a = dst(i, 0), d = sz >= 4 && i->dk == K_R ? G(i->d) : 2;
    if (!imm) {
        int cl = G(RCX);
        if (sz < 4) {
            ubfx(1, cl, 0, 5); cl = 1;
            if (kind == LSR) ubfx(0, a, 0, bits), a = 0;
            if (kind == ASR) bf(A_SBFM, 4, 0, a, 0, bits - 1), a = 0;
        }
        if (op == O_ROL) { r3(A_SUB, 1, ZR, cl); cl = 1; }
        r3((kind == LSL ? A_LSLV : kind == LSR ? A_LSRV : kind == ASR ? A_ASRV : A_RORV) | SF(sz), d, a, cl);
        if (d == 2) put(i, d);
        return true;
    }
    if (rot) {
        c &= bits - 1;
        if (op == O_ROL) c = (bits - c) & (bits - 1);
        if (sz >= 4) shi(sz, ROR, d, a, c);
        else { ubfx(0, a, 0, bits); r3s(A_ORR, 0, 0, 0, LSL, bits); shi(4, LSR, d, 0, c); }
        if (d == 2) put(i, d);
        return true;
    }
    if (!c) { if (i->dk == K_R) mov(sz, d, a); else st(LG(sz), a); return true; }
    bool cf = LO & (LC | LV);
    if (sz < 4 && kind != LSL) { bf(kind == LSR ? A_UBFM : A_SBFM, 4, 0, a, 0, bits - 1); a = 0; }
    if (cf) { // CF là bit cuối cùng bị đẩy ra; OF chỉ có nghĩa khi dịch 1 bit
        int p = kind == LSL ? bits - c : c - 1;
        if (p < 0) mov_imm(4, 3, 0); else ubfx(3, a, p, 1);
        if (c == 1 && kind == LSR && LO & LV) ubfx(1, a, bits - 1, 1);
    }
    shi(sz == 8 ? 8 : 4, kind, d, a, c);
    if (LO) {
        if (sz >= 4) r3(A_ANDS | SF(sz), ZR, d, d); else r3s(A_ADDS, ZR, ZR, d, LSL, 32 - bits);
        made(N_LOGIC);
        set_pf(d);
        if (cf) {
            to_canon(); nat = N_NONE; put_cf(3);
            if (c == 1 && LO & LV && kind != ASR) {
                if (kind == LSL) { ubfx(1, d, bits - 1, 1); r3(A_EOR, 1, 1, 3); }
                bfi(4, RNZ, 1, 28, 1);
            }
        }
    }
    if (d == 2) put(i, d);
    return true;
}
static bool shiftd(const Insn *i) { // SHLD, SHRD
    int sz = i->size, bits = sz * 8, c = (int)i->imm & (bits - 1);
    if (LO || i->cond || sz < 4 || !c) return false;
    if (has_mem(i)) E = ea(i, LG(sz));
    int a = dst(i, 0), b = G(i->s), d = i->dk == K_R ? G(i->d) : 2;
    bool l = i->op == O_SHLD;
    r3(A_EXTR | SF(sz) | (sz == 8 ? 1u << 22 : 0) | (u32)(l ? bits - c : c) << 10, d, l ? a : b, l ? b : a);
    if (d == 2) put(i, d);
    return true;
}
static void mul_flags(void) { // CF = OF = tràn; NZCV của máy đang có NE khi tràn. ZF SF PF không xác định
    mov_imm(4, RNZ, FC | FV); csel(A_CSEL, 4, RNZ, RNZ, ZR, NE);
    mov_imm(4, RPF, 1);
    nat = N_NONE; canon = true;
}
static bool muls(const Insn *i) {
    int sz = i->size, op = i->op;
    if (op == O_IMUL2 || op == O_IMUL3) {
        if (sz < 4 && LO) return false;
        if (has_mem(i)) E = ea(i, LG(sz));
        int a = op == O_IMUL2 ? G(i->d) : (mov_imm(sz, 1, i->imm), 1), b = get(i->sk, i->s, sz, 0), d = G(i->d);
        if (sz < 4) { r3(A_MADD | ZR << 10, 2, a, b); put(i, 2); return true; }
        if (!LO) { r3(A_MADD | SF(sz) | ZR << 10, d, a, b); return true; }
        if (sz == 4) { r3(A_SMULL, 2, a, b); mov(4, d, 2); r3(A_SUBS | SF(8) | 1u << 21 | 6u << 13, ZR, 2, 2); } // cmp x2, w2, sxtw
        else { r3(A_SMULH, 3, a, b); r3(A_MADD | SF(8) | ZR << 10, d, a, b); r3s(A_SUBS | SF(8), ZR, 3, d, ASR, 63); }
        mul_flags();
        return true;
    }
    if (sz == 2) return false;
    if (has_mem(i)) E = ea(i, LG(sz));
    int s = dst(i, 0), A = G(RAX), D = G(RDX);
    bool sg = op == O_IMUL;
    if (sz == 1) {
        bf(sg ? A_SBFM : A_UBFM, 4, 0, s, 0, 7); bf(sg ? A_SBFM : A_UBFM, 4, 1, A, 0, 7);
        r3(A_MADD | ZR << 10, 2, 0, 1); bfi(8, A, 2, 0, 16);
        if (LO) { r3(A_SUBS | 1u << 21 | (sg ? 4u : 0u) << 13, ZR, 2, 2); mul_flags(); }
    } else if (sz == 4) {
        r3(sg ? A_SMULL : A_UMULL, 2, A, s); mov(4, A, 2); shi(8, LSR, D, 2, 32);
        if (LO) { r3(A_SUBS | SF(8) | 1u << 21 | (sg ? 6u : 2u) << 13, ZR, 2, 2); mul_flags(); }
    } else {
        r3(A_MADD | SF(8) | ZR << 10, 2, A, s); r3(sg ? A_SMULH : A_UMULH, D, A, s); mov(8, A, 2);
        if (LO) { if (sg) r3s(A_SUBS | SF(8), ZR, D, A, ASR, 63); else r3(A_ANDS | SF(8), ZR, D, D); mul_flags(); }
    }
    return true;
}
static bool divs(const Insn *i) {
    int sz = i->size, A = G(RAX), D = G(RDX);
    if (sz < 4) return false;
    clobber(); canon = true;
    int from = ncold;
    if (has_mem(i)) E = ea(i, LG(sz));
    int s = dst(i, 0);
    bool sg = i->op == O_IDIV;
    slow(cbz(sz, false, s));
    if (sz == 4) { // số bị chia 64 bit; thương phải vừa 32 bit
        r3s(A_ORR | SF(8), 1, ZR, D, LSL, 32); bfi(8, 1, A, 0, 32);
        if (sg) bf(A_SBFM, 8, 0, s, 0, 31); else mov(4, 0, s);
        r3((sg ? A_SDIV : A_UDIV) | SF(8), 2, 1, 0);
        if (sg) { bf(A_SBFM, 8, 3, 2, 0, 31); r3(A_EOR | SF(8), 3, 3, 2); } else shi(8, LSR, 3, 2, 32);
        slow(cbz(8, true, 3));
        r3(A_MSUB | (u32)1 << 10, D, 2, 0); mov(4, A, 2);
    } else {
        if (sg) { r3s(A_EOR | SF(8), 3, D, A, ASR, 63); slow(cbz(8, true, 3)); } else slow(cbz(8, true, D));
        r3((sg ? A_SDIV : A_UDIV) | SF(8), 2, A, s);
        if (sg) { logi(8, 2, 3, 2, 1ull << 63); slow(cbz(8, false, 3)); }
        r3(A_MSUB | SF(8) | (u32)A << 10, D, 2, s); mov(8, A, 2);
    }
    slow_done(from);
    return true;
}
static bool bits(const Insn *i) {
    int sz = i->size, op = i->op;
    switch (op) {
    case O_BT: case O_BTS: case O_BTR: case O_BTC: {
        if (i->lock || sz < 4 || (i->dk == K_M && i->sk != K_I)) return false;
        if (LO) { if (TH) to_canon(); }
        if (has_mem(i)) E = ea(i, LG(sz));
        int a = dst(i, 0), c = (int)i->imm & (sz * 8 - 1);
        if (LO) {
            if (i->sk == K_I) ubfx(3, a, c, 1); else r3(A_LSRV | SF(sz), 3, a, G(i->s));
            if (TH) put_cf(3); else bf(A_UBFM, 4, RNZ, 3, 3, 0);                  // ubfiz w26, w3, #29, #1
            canon = true; nat = N_NONE;
        }
        if (op == O_BT) return true;
        int d = i->dk == K_R ? G(i->d) : 2;
        if (i->sk == K_I) mov_imm(sz, 1, 1ull << c); else { mov_imm(4, 1, 1); r3(A_LSLV | SF(sz), 1, 1, G(i->s)); }
        r3((op == O_BTS ? A_ORR : op == O_BTR ? A_BIC : A_EOR) | SF(sz), d, a, 1);
        if (d == 2) put(i, d);
        return true;
    }
    case O_BSF: case O_BSR: {
        if (sz < 4) return false;
        if (has_mem(i)) E = ea(i, LG(sz));
        int s = get(i->sk, i->s, sz, 0), d = G(i->d);
        if (op == O_BSF) { r2(A_RBIT | SF(sz), 1, s); r2(A_CLZ | SF(sz), 1, 1); }
        else { r2(A_CLZ | SF(sz), 1, s); logi(4, 2, 1, 1, sz == 8 ? 63 : 31); }
        addi(sz, true, true, ZR, s, 0);
        csel(A_CSEL, 8, d, 1, d, NE);
        made(N_SUB);
        if (LO & LP) mov_imm(4, RPF, 1);
        return true;
    }
    case O_TZCNT: case O_LZCNT: {
        if (sz < 4 || LO) return false;
        if (has_mem(i)) E = ea(i, LG(sz));
        int s = get(i->sk, i->s, sz, 0), d = G(i->d);
        if (op == O_TZCNT) { r2(A_RBIT | SF(sz), 1, s); s = 1; }
        r2(A_CLZ | SF(sz), d, s);
        return true;
    }
    case O_POPCNT: {
        if (sz < 4) return false;
        if (has_mem(i)) E = ea(i, LG(sz));
        int s = get(i->sk, i->s, sz, 0), d = G(i->d);
        r2(sz == 8 ? A_FMOV_DX : A_FMOV_SW, 0, s); r2(A_VCNT, 0, 0); r2(A_VADDV, 0, 0); r2(A_FMOV_WS, d, 0);
        if (LO) { r3(A_ANDS, ZR, d, d); made(N_LOGIC); if (LO & LP) mov_imm(4, RPF, 1); }
        return true;
    }
    }
    return false;
}

static void push(int r) { // r khác RSP
    w(A_LDST_PRE | 3u << 30 | (0x1f8u) << 12 | (u32)G(RSP) << 5 | (u32)r);
}
static void pop(int r) { w(A_LDST_POST | 3u << 30 | 1u << 22 | 8u << 12 | (u32)G(RSP) << 5 | (u32)r); }
static bool pair(int op) { // lệnh kế cũng là PUSH hay POP một thanh ghi thường
    const Insn *a = &in[cur], *b = a + 1;
    return cur + 1 < n_in && b->op == op && b->dk == K_R && b->size == 8 && a->d != RSP && b->d != RSP && a->d != b->d;
}
static void set_cc(int d, int cc) { // d = điều kiện ? 1 : 0
    int c = cond(cc);
    if (c == FP_E) { cset(d, EQ); csel(A_CSINC, 4, d, d, ZR, VC); }
    else if (c == FP_NE) { cset(d, NE); csel(A_CSEL, 4, d, d, ZR, VC); }
    else cset(d, c);
}
static void jcc(const Insn *i, bool last) {
    u8 t = taken[cur];
    int cc = i->cond;
    if (last && LO) to_canon();
    if (nat == N_REG) branch(cbz(fsz, cc & 1, freg), i->imm, false);
    else if (nat == N_BIT) branch(tbz(!(cc & 1), freg, fbit), i->imm, false);
    else if (nat == N_NONE && canon && cc >> 1 != 3 && cc >> 1 != 5 && cc < 12) {
        static const u8 bit[5] = { 28, 29, 30, 0, 31 };
        branch(tbz(!(cc & 1), RNZ, bit[cc >> 1]), i->imm, false);
    } else {
        int c = cond(cc);
        bool sp = t && !canon;
        if (c == FP_E) { branch(bcond(EQ), i->imm, sp); branch(bcond(VS), i->imm, sp); }
        else if (c == FP_NE) { u32 *s = fwd(bcond(VS)); branch(bcond(NE), i->imm, sp); bind(s); }
        else branch(bcond(c), i->imm, sp);
    }
    if (last) branch(A_B, NEXT, false);
}

static bool integer(const Insn *i) {
    int sz = i->size, lg = LG(sz);
    switch (i->op) {
    case O_ADD: case O_SUB: case O_AND: case O_OR: case O_XOR: case O_CMP: case O_TEST:
        if (i->lock && i->dk == K_M && i->op != O_CMP && i->op != O_TEST) return atomic(i);
        alu(i);
        return true;
    case O_ADC: case O_SBB: return adc(i);
    case O_INC: case O_DEC:
        if (i->lock && i->dk == K_M) return atomic(i);
        if (has_mem(i)) E = ea(i, lg);
        incdec(i, dst(i, 0));
        return true;
    case O_NEG: case O_NOT: {
        if (i->lock) return false;
        if (has_mem(i)) E = ea(i, lg);
        int a = dst(i, 0), d = sz >= 4 && i->dk == K_R ? G(i->d) : 2, sh = 0;
        if (i->op == O_NOT) r3(A_ORN | SF(sz), d, ZR, a);
        else if (sz >= 4 || !LO) r3((LO ? A_SUBS : A_SUB) | SF(sz), d, ZR, a);
        else { sh = 32 - sz * 8; r3s(A_SUBS, d, ZR, a, LSL, sh); }
        if (i->op == O_NEG && LO) { made(N_SUB); if (LO & LP) { if (sh) shi(4, LSR, RPF, d, sh); else set_pf(d); } }
        if (d == 2) put_sh(i, d, sh);
        return true;
    }
    case O_XADD: case O_CMPXCHG: return i->dk == K_M && atomic(i);
    case O_XCHG: {
        if (i->dk == K_M) return atomic(i);
        if (i->dk == K_R && i->sk == K_R && sz >= 4) { int a = G(i->d), b = G(i->s); mov(8, 0, a); mov(sz, a, b); mov(sz, b, 0); return true; }
        if (i->dk == K_H) ubfx(0, G(i->d), 8, 8); else mov(8, 0, G(i->d));
        if (i->sk == K_H) ubfx(1, G(i->s), 8, 8); else mov(8, 1, G(i->s));
        put(i, 1); put_to(i->sk, i->s, sz, 0);
        return true;
    }
    case O_MOV:
        if (has_mem(i)) E = ea(i, lg);
        if (i->dk == K_R && (sz >= 4 || (sz == 1 && gz[i->d] == 8)) && i->sk != K_H) { // cỡ 1 mà các bit trên đã bằng 0 thì ghi cả thanh ghi được
            if (sz == 1) gnew = 8;
            if (i->sk == K_I) { u64 v = sz == 1 ? i->imm & 255 : i->imm; mov_imm(sz, G(i->d), v); if (v < 256) gnew = 8; return true; }
            if (i->sk == K_M) { ld(lg, G(i->d)); return true; }
            if (sz == 1) { ubfx(G(i->d), G(i->s), 0, 8); return true; }
        }
        if (i->sk == K_I && i->dk == K_M && !(sz == 8 ? i->imm : i->imm & ((1ull << sz * 8) - 1))) { st(lg, ZR); return true; }
        if (i->sk == K_I && sz < 4) { mov_imm(4, 0, i->imm & ((1u << sz * 8) - 1)); put(i, 0); return true; }
        put(i, src(i, 0));
        return true;
    case O_MOVZX: case O_MOVSX: {
        int from = i->msize ? i->msize : 4, fl = LG(from), d = sz >= 4 ? G(i->d) : 0;
        bool sg = i->op == O_MOVSX;
        if (!sg && sz >= 4 && from < 4) gnew = (u8)(from * 8);
        if (!sg && i->sk == K_R && sz >= 4 && gz[i->s] && gz[i->s] <= from * 8) { gnew = gz[i->s]; if (i->d != i->s) mov(8, d, G(i->s)); return true; }
        if (i->sk == K_M) { E = ea(i, fl); ldx(!sg || from >= sz ? 1 : sz == 8 ? 2 : 3, fl, d); }
        else if (i->sk == K_H) bf(sg ? A_SBFM : A_UBFM, 8, d, G(i->s), 8, 15);
        else bf(sg ? A_SBFM : A_UBFM, sz == 8 ? 8 : 4, d, G(i->s), 0, from * 8 - 1);
        if (i->sk == K_H && sg && sz == 4) mov(4, d, d);
        if (sz < 4) put(i, 0);
        return true;
    }
    case O_LEA: {
        int d = sz >= 4 ? G(i->d) : 0, b = i->base == NOREG ? -1 : G(i->base), x = i->index == NOREG ? -1 : G(i->index), z = i->a32 ? 4 : sz == 8 ? 8 : 4;
        if (b < 0 && x < 0) mov_imm(z, d, (u64)i->disp);
        else {
            if (x >= 0) {
                if (b < 0) { if (i->scale) shi(z, LSL, 0, x, i->scale); else mov(8, 0, x); b = 0; }
                else if (!i->disp) { r3s(A_ADD | SF(z), d, b, x, LSL, i->scale); b = -1; }
                else { r3s(A_ADD | SF(z), 0, b, x, LSL, i->scale); b = 0; }
            }
            if (b >= 0) add_const(z, d, b, i->disp);
        }
        if (sz < 4) put(i, 0);
        return true;
    }
    case O_SHL: case O_SAL: case O_SHR: case O_SAR: case O_ROL: case O_ROR: return shift(i);
    case O_SHLD: case O_SHRD: return shiftd(i);
    case O_MUL: case O_IMUL: case O_IMUL2: case O_IMUL3: return muls(i);
    case O_DIV: case O_IDIV: return divs(i);
    case O_BT: case O_BTS: case O_BTR: case O_BTC: case O_BSF: case O_BSR: case O_TZCNT: case O_LZCNT: case O_POPCNT: return bits(i);
    case O_BSWAP: if (sz < 4) return false; r2(sz == 8 ? A_REVX : A_REVW, G(i->d), G(i->d)); return true;
    case O_MOVBE: {
        E = ea(i, lg);
        int s = i->sk == K_M ? 0 : G(i->s), d = i->dk == K_R && sz >= 4 ? G(i->d) : 0;
        if (i->sk == K_M) ld(lg, 0);
        r2(sz == 8 ? A_REVX : sz == 4 ? A_REVW : A_REV16, d, s);
        if (d == 0) put(i, 0);
        return true;
    }
    case O_CBW: { int a = G(RAX); if (sz == 2) { bf(A_SBFM, 4, 0, a, 0, 7); bfi(8, a, 0, 0, 16); } else bf(A_SBFM, sz, a, a, 0, sz * 4 - 1); return true; }
    case O_CWD: { int a = G(RAX), d = G(RDX); if (sz == 2) { bf(A_SBFM, 4, 0, a, 15, 15); bfi(8, d, 0, 0, 16); } else shi(sz, ASR, d, a, sz * 8 - 1); return true; }
    case O_PUSH:
        if (sz != 8) return false;
        if (i->dk == K_R && pair(O_PUSH)) { w(A_STPX_PRE | (0x7eu) << 15 | (u32)G(i->d) << 10 | (u32)G(RSP) << 5 | (u32)G(i[1].d)); skip = 1; return true; }
        if (i->dk == K_I) mov_imm(8, 0, i->imm);
        else if (i->dk == K_M) { E = ea(i, 3); ld(3, 0); }
        else if (i->d == RSP) mov(8, 0, G(RSP));
        else { push(G(i->d)); return true; }
        push(0);
        return true;
    case O_POP:
        if (sz != 8 || i->dk != K_R) return false;
        if (pair(O_POP)) { w(A_LDPX_POST | 2u << 15 | (u32)G(i[1].d) << 10 | (u32)G(RSP) << 5 | (u32)G(i->d)); skip = 1; return true; }
        if (i->d == RSP) { w(A_LDST_U | 3u << 30 | 1u << 22 | (u32)G(RSP) << 5 | (u32)G(RSP)); return true; }
        pop(G(i->d));
        return true;
    case O_LEAVE: if (sz == 2) return false; w(A_LDST_U | 3u << 30 | 1u << 22 | (u32)G(RBP) << 5); addi(8, false, false, G(RSP), G(RBP), 8); mov(8, G(RBP), 0); return true;
    case O_SETCC: {
        const Insn *z = i + 1;
        bool wide = cur + 1 < n_in && z->op == O_MOVZX && z->sk == K_R && z->msize == 1 && z->size >= 4 && z->s == i->d && z->d == i->d; // setcc al; movzx eax, al
        if (i->dk == K_R && (wide || gz[i->d] == 8)) { set_cc(G(i->d), i->cond); gnew = 8; skip = wide; return true; }
        set_cc(1, i->cond);
        if (i->dk == K_M) E = ea(i, 0);
        put(i, 1);
        return true;
    }
    case O_CMOV: {
        int d = G(i->d), z = sz == 8 ? 8 : 4, t = sz < 4 ? 2 : d;
        if (i->sk == K_M) E = ea(i, lg);
        int s = get(i->sk, i->s, sz, 1), c = cond(i->cond);
        if (c == FP_E) { csel(A_CSEL, z, 2, s, d, EQ); csel(A_CSEL, z, t, 2, s, VC); }
        else if (c == FP_NE) { csel(A_CSEL, z, 2, s, d, NE); csel(A_CSEL, z, t, 2, d, VC); }
        else csel(A_CSEL, z, t, s, d, c);
        if (sz < 4) put(i, 2);
        return true;
    }
    case O_CRC32: {
        if (!crc) return false;
        if (has_mem(i)) E = ea(i, lg);
        int s = get(i->sk, i->s, sz, 0);
        r3((sz == 8 ? A_CRC32CX : A_CRC32CB) | (u32)lg << 10, G(i->d), G(i->d), s);
        return true;
    }
    case O_CLC: case O_STC: case O_CMC:
        if (!(LO & LC)) return true;
        to_canon(); nat = N_NONE;
        if (i->op == O_CLC) logi(4, 0, RNZ, RNZ, ~(u32)FC); else logi(4, i->op == O_STC ? 1 : 2, RNZ, RNZ, FC);
        return true;
    case O_CLD: cpu_st(2, ZR, offsetof(Cpu, df)); return true;
    case O_NOP: return true;
    case O_FENCE: w(A_DMB_ISH); return true;

    case O_JMP: case O_CALL: {
        bool call = i->op == O_CALL;
        if (i->sk != K_I) {
            if (i->sk == K_M) { E = ea(i, 3); ld(3, TA); } else mov(8, TA, G(i->s));
            if (LO) to_canon();
            if (call) { mov_imm(8, 0, NEXT); push(0); }
            indirect();
            return true;
        }
        if (LO) to_canon();
        if (call) { mov_imm(8, 0, NEXT); push(0); }
        branch(A_B, i->imm, false);
        return true;
    }
    case O_RET: pop(TA); if (i->imm) add_const(8, G(RSP), G(RSP), (i64)i->imm); indirect(); return true;
    case O_JCC: jcc(i, cur == n_in - 1); return true;
    case O_JRCXZ:
        if (LO) to_canon();
        branch(cbz(i->a32 ? 4 : 8, false, G(RCX)), i->imm, false); branch(A_B, NEXT, false);
        return true;
    case O_LOOP:
        if (i->a32) return false;
        if (LO) to_canon();
        addi(8, true, false, G(RCX), G(RCX), 1);
        branch(cbz(8, true, G(RCX)), i->imm, false); branch(A_B, NEXT, false);
        return true;
    }
    return false;
}

// ---- SSE ----
enum { Q0 = 1 << 30, D22 = 1 << 22 };                                  // bỏ Q: chỉ 64 bit thấp; D22: số thực kép
static u32 vs(int lg) { return (u32)lg << 22; }                        // cỡ phần tử của lệnh NEON
static u32 im5(int lg, int k) { return ((u32)k << (lg + 1) | 1u << lg) << 16; }
static void vmov(int d, int n) { if (d != n) r3(A_VORR, d, n, n); }
static void vzero(int d) { r2(A_VMOVI, d, 0); }
static void ins(int lg, int d, int k, int n, int j) { r2((A_VINS_E & ~(31u << 16)) | im5(lg, k) | (u32)(j << lg) << 11, d, n); }
static void ins_g(int lg, int d, int k, int g) { r2((A_VINS_G & ~(31u << 16)) | im5(lg, k), d, g); }
static void vdup(int lg, int d, int n, int k) { r2((A_VDUP_E & ~(31u << 16)) | im5(lg, k), d, n); }
static void umov(int lg, int d, int n, int k) { r2((A_VUMOV & ~(31u << 16)) | im5(lg, k) | (lg == 3 ? Q0 : 0), d, n); }
static void vshr(u32 op, int lg, int d, int n, int c) { r2((op & ~(0x7fu << 16)) | (u32)((16 << lg) - c) << 16, d, n); } // 1 <= c <= số bit
static void vshl(u32 op, int lg, int d, int n, int c) { r2((op & ~(0x7fu << 16)) | (u32)((8 << lg) + c) << 16, d, n); }
static void ext(int d, int n, int m, int k) { r3(A_VEXT | (u32)k << 11, d, n, m); }
static void tbl(int d, int n, const u8 *sel, bool two) { // two: bảng là v0 và v1
    u64 q[2]; memcpy(q, sel, 16);
    lit_load(7, q[0], q[1], true);
    r3(two ? A_VTBL2 : A_VTBL1, d, n, 7);
}
static int xs(const Insn *i, int lg) { if (i->sk == K_X) return VR(i->s); E = ea(i, lg); vld(lg, 1); return 1; }
static int xsm(const Insn *i) { return xs(i, LG(i->msize ? i->msize : 16)); }

static void shuf(int d, int s, const u8 *l) { // PSHUFD: l[k] là làn nguồn của làn k
    int v = l[0] | l[1] << 2 | l[2] << 4 | l[3] << 6;
    u32 z = vs(2);
    switch (v) {
    case 0x00: case 0x55: case 0xaa: case 0xff: vdup(2, d, s, v & 3); return;
    case 0xe4: vmov(d, s); return;
    case 0x4e: ext(d, s, s, 8); return;
    case 0x39: ext(d, s, s, 4); return;
    case 0x93: ext(d, s, s, 12); return;
    case 0x44: r3(A_VZIP1 | vs(3), d, s, s); return;
    case 0xee: r3(A_VZIP2 | vs(3), d, s, s); return;
    case 0xb1: r2(A_VREV64 | z, d, s); return;
    case 0x50: r3(A_VZIP1 | z, d, s, s); return;
    case 0xfa: r3(A_VZIP2 | z, d, s, s); return;
    case 0xa0: r3(A_VTRN1 | z, d, s, s); return;
    case 0xf5: r3(A_VTRN2 | z, d, s, s); return;
    case 0x88: r3(A_VUZP1 | z, d, s, s); return;
    case 0xdd: r3(A_VUZP2 | z, d, s, s); return;
    }
    u8 q[16];
    for (int k = 0; k < 16; k++) q[k] = l[k >> 2] * 4 + (k & 3);
    tbl(d, s, q, false);
}
static void to_gpr(const Insn *i, int s, bool dbl, bool trunc_) { // số thực sang số nguyên; tràn hoặc NaN ra 0x80000000...
    u32 t = dbl ? D22 : 0;
    int d = G(i->d);
    clobber();
    if (!trunc_) { r2(A_FRINTI_S | t, 0, s); s = 0; }
    r2(A_FCVTZS_WS | t | SF(8), 0, s);
    if (i->size == 8) { // INT64_MAX không phải là một double, nên thấy nó tức là đã tràn
        r3(A_FCMP_S | t, 0, s, s);
        w(A_CCMNI | SF(8) | 1u << 16 | VC << 12 | 1); mov_imm(8, 1, 1ull << 63);
        csel(A_CSEL, 8, d, 0, 1, VC);
    } else {
        bf(A_SBFM, 8, 1, 0, 0, 31);
        r3(A_FCMP_S | t, 0, s, s);
        r3(A_CCMP | SF(8) | VC << 12, 0, 0, 1); mov_imm(4, 1, 1u << 31);
        csel(A_CSEL, 4, d, 0, 1, EQ);
    }
}
static void ps2dq(int d, int s) {
    r2(A_VMOVI_SL24 | 2u << 16 | 0xfu << 5, 2, 0);                      // 0x4f000000 = 2^31
    r3(A_FCMGT, 2, 2, s);
    r2(A_FCVTZS, 0, s);
    r2(A_VMOVI_SL24 | 4u << 16, 3, 0);                                  // 0x80000000
    r3(A_VBIF, 0, 3, 2);
    vmov(d, 0);
}
static void pd2dq(int d, int s) {
    mov_imm(8, 0, 0x41e0000000000000ull); r2(A_VDUP_GX, 2, 0);
    r3(A_FCMGT | D22, 2, 2, s);
    r2(A_FCVTZS | D22, 0, s);
    r2(A_VSQXTN | vs(2), 0, 0); r2(A_VXTN | vs(2), 2, 2);
    r2(A_VMOVI_SL24 | 4u << 16, 3, 0);
    r3(A_VBIF & ~Q0, 0, 3, 2);
    vmov(d, 0);
}
static void movmsk(int d, int s, int lg) { // gom bit dấu
    vshr(A_VUSHR, lg, 0, s, (8 << lg) - 1);
    if (lg == 3) { umov(3, 0, 0, 0); umov(3, 1, 0, 1); r3s(A_ORR, d, 0, 1, LSL, 1); return; }
    if (lg == 2) { vshr(A_VUSRA, 3, 0, 0, 31); umov(0, 0, 0, 0); umov(0, 1, 0, 8); r3s(A_ORR, d, 0, 1, LSL, 2); return; }
    vshr(A_VUSRA, 1, 0, 0, 7); vshr(A_VUSRA, 2, 0, 0, 14); vshr(A_VUSRA, 3, 0, 0, 28);
    umov(0, 0, 0, 0); umov(0, 1, 0, 8); r3s(A_ORR, d, 0, 1, LSL, 8);
}
static void fcmpv(u32 t, bool scalar, int d, int a, int b, int p) { // mặt nạ so sánh vào d
    u32 eq = (scalar ? A_FCMEQ_S : A_FCMEQ) | t, gt = (scalar ? A_FCMGT_S : A_FCMGT) | t, ge = (scalar ? A_FCMGE_S : A_FCMGE) | t;
    switch (p & 3) {
    case 0: r3(eq, d, a, b); break;
    case 1: r3(gt, d, b, a); break;
    case 2: r3(ge, d, b, a); break;
    default: r3(eq, 2, a, a); r3(eq, d, b, b); r3(A_VAND, d, d, 2); p ^= 4; // có thứ tự khi cả hai bằng chính nó
    }
    if (p & 4) r2(A_VNOT, d, d);
}
static bool vshift(const Insn *i, u32 imm_op, int lg, int kind) {
    int d = VR(i->d), bits_ = 8 << lg;
    if (i->sk == K_I) {
        int c = (int)i->imm;
        if (kind == ASR && c >= bits_) c = bits_ - 1;
        if (c >= bits_) vzero(d);
        else if (c) { if (kind == LSL) vshl(imm_op, lg, d, d, c); else vshr(imm_op, lg, d, d, c); }
        return true;
    }
    int s = xs(i, 4); // số bit là 64 bit thấp, không dấu; ép về tối đa 127 cho vừa một byte có dấu
    r2(A_VUQXTN | vs(2), 0, s); r2(A_VUQXTN | vs(1), 0, 0); r2(A_VUQXTN, 0, 0);
    r2((A_VMOVI & ~Q0) | 3u << 16 | 31u << 5, 2, 0); r3(A_VUMIN & ~Q0, 0, 0, 2);
    if (kind != LSL) r2(A_VNEG & ~Q0, 0, 0);
    vdup(0, 0, 0, 0);
    r3((kind == ASR ? A_VSSHL : A_VUSHL) | vs(lg), d, d, 0);
    return true;
}

typedef struct { u16 op; u8 swap; u32 enc; } Vop;                      // lệnh ba toán hạng khớp một đổi một. swap: ARM đảo thứ tự
static const Vop vops[] = {
    {O_V_AND,0,A_VAND},{O_V_ANDN,1,A_VBIC},{O_V_OR,0,A_VORR},{O_V_XOR,0,A_VEOR},
    {O_V_ADDPS,0,A_FADD},{O_V_ADDPD,0,A_FADD|D22},{O_V_MULPS,0,A_FMUL},{O_V_MULPD,0,A_FMUL|D22},{O_V_SUBPS,0,A_FSUB},{O_V_SUBPD,0,A_FSUB|D22},{O_V_DIVPS,0,A_FDIV},{O_V_DIVPD,0,A_FDIV|D22},
    {O_V_HADDPS,0,A_FADDP},{O_V_HADDPD,0,A_FADDP|D22},
#define V4(n, a) {O_V_##n##B,0,a},{O_V_##n##W,0,a|1<<22},{O_V_##n##D,0,a|2<<22}
#define V2(n, a) {O_V_##n##B,0,a},{O_V_##n##W,0,a|1<<22}
    V4(PADD,A_VADD),{O_V_PADDQ,0,A_VADD|3<<22},V4(PSUB,A_VSUB),{O_V_PSUBQ,0,A_VSUB|3<<22},V2(PADDS,A_VSQADD),V2(PADDUS,A_VUQADD),V2(PSUBS,A_VSQSUB),V2(PSUBUS,A_VUQSUB),
    {O_V_PMULLW,0,A_VMUL|1<<22},{O_V_PMULLD,0,A_VMUL|2<<22},V2(PAVG,A_VURHADD),V4(PCMPEQ,A_VCMEQ),{O_V_PCMPEQQ,0,A_VCMEQ|3<<22},V4(PCMPGT,A_VCMGT),{O_V_PCMPGTQ,0,A_VCMGT|3u<<22},
    {O_V_PMINUB,0,A_VUMIN},{O_V_PMINUW,0,A_VUMIN|1<<22},{O_V_PMINUD,0,A_VUMIN|2<<22},{O_V_PMAXUB,0,A_VUMAX},{O_V_PMAXUW,0,A_VUMAX|1<<22},{O_V_PMAXUD,0,A_VUMAX|2<<22},
    {O_V_PMINSB,0,A_VSMIN},{O_V_PMINSW,0,A_VSMIN|1<<22},{O_V_PMINSD,0,A_VSMIN|2<<22},{O_V_PMAXSB,0,A_VSMAX},{O_V_PMAXSW,0,A_VSMAX|1<<22},{O_V_PMAXSD,0,A_VSMAX|2<<22},
    {O_V_PUNPCKLBW,0,A_VZIP1},{O_V_PUNPCKLWD,0,A_VZIP1|1<<22},{O_V_UNPCKLPS,0,A_VZIP1|2<<22},{O_V_UNPCKLQ,0,A_VZIP1|3<<22},
    {O_V_PUNPCKHBW,0,A_VZIP2},{O_V_PUNPCKHWD,0,A_VZIP2|1<<22},{O_V_UNPCKHPS,0,A_VZIP2|2<<22},{O_V_UNPCKHQ,0,A_VZIP2|3<<22},
    {O_V_PHADDW,0,A_VADDP|1<<22},{O_V_PHADDD,0,A_VADDP|2<<22},
};
static u32 venc[O_COUNT]; static bool vswap[O_COUNT];

// Kết quả một làn: các làn trên của đích phải giữ nguyên, mà lệnh ARM lại xoá chúng. Biết chắc chúng đang bằng 0 thì ghi thẳng.
static int lane(const Insn *i, bool dbl) { return vz[i->d] == 1 || (dbl && vz[i->d]) ? VR(i->d) : 0; }
static void lane_done(const Insn *i, bool dbl, int t) {
    if (!t) ins(dbl ? 3 : 2, VR(i->d), 0, 0, 0);
    vnew = dbl && vz[i->d] ? 2 : vz[i->d];
}
static bool scalar(const Insn *i, u32 op, bool dbl) { // d.lane0 = d op s
    int d = VR(i->d), s = xs(i, dbl ? 3 : 2), t = lane(i, dbl);
    r3(op | (dbl ? D22 : 0), t, d, s);
    lane_done(i, dbl, t);
    return true;
}
static void scalar1(const Insn *i, u32 op, bool dbl, int n) { int t = lane(i, dbl); r2(op, t, n); lane_done(i, dbl, t); } // d.lane0 = op n
static bool sse(const Insn *i) {
    int op = i->op, d = VR(i->d), s, k = (int)i->imm;
    if (venc[op]) {
        if (op == O_V_XOR && i->sk == K_X && i->s == i->d) { vzero(d); vnew = 1; return true; }
        s = xs(i, 4);
        if (op == O_V_AND) vnew = i->sk == K_X && vz[i->s] && (!vz[i->d] || vz[i->s] < vz[i->d]) ? vz[i->s] : vz[i->d];
        r3(venc[op], d, vswap[op] ? s : d, vswap[op] ? d : s);
        return true;
    }
    switch (op) {
    // chép
    case O_V_MOV: case O_V_MOVSS: case O_V_MOVSD: case O_V_MOVQ: {
        int lg = op == O_V_MOV ? 4 : op == O_V_MOVSS ? 2 : 3;
        if (i->dk == K_M) { E = ea(i, lg); vst(lg, VR(i->s)); return true; }
        if (i->sk == K_M) { E = ea(i, lg); vld(lg, d); vnew = (u8)(lg == 4 ? 0 : lg - 1); return true; }
        s = VR(i->s);
        if (op == O_V_MOV) { vmov(d, s); vnew = vz[i->s]; }
        else if (op == O_V_MOVQ) { r2(A_FMOV_D, d, s); vnew = vz[i->s] == 1 ? 1 : 2; }
        else { ins(lg, d, 0, s, 0); vnew = lg == 3 && vz[i->d] ? 2 : vz[i->d]; }
        return true;
    }
    case O_V_MOVD: {
        int lg = i->size == 8 ? 3 : 2;
        vnew = (u8)(lg - 1);
        if (i->dk == K_M) { E = ea(i, lg); vst(lg, VR(i->s)); }
        else if (i->sk == K_M) { E = ea(i, lg); vld(lg, d); }
        else if (i->dk == K_R) r2(lg == 3 ? A_FMOV_XD : A_FMOV_WS, G(i->d), VR(i->s));
        else r2(lg == 3 ? A_FMOV_DX : A_FMOV_SW, d, G(i->s));
        return true;
    }
    case O_V_LOADL: s = xs(i, 3); ins(3, d, 0, s, i->sk == K_X); return true;
    case O_V_LOADH: s = xs(i, 3); ins(3, d, 1, s, 0); return true;
    case O_V_STOREL: if (i->dk != K_M) return false; E = ea(i, 3); vst(3, VR(i->s)); return true;
    case O_V_STOREH: if (i->dk != K_M) return false; E = ea(i, 3); vdup(3, 0, VR(i->s), 1); vst(3, 0); return true;
    case O_V_MOVSLDUP: s = xs(i, 4); r3(A_VTRN1 | vs(2), d, s, s); return true;
    case O_V_MOVSHDUP: s = xs(i, 4); r3(A_VTRN2 | vs(2), d, s, s); return true;
    case O_V_MOVDDUP: s = xs(i, 3); vdup(3, d, s, 0); return true;

    // số thực một làn
    case O_V_ADDSS: case O_V_ADDSD: return scalar(i, A_FADD_S, op == O_V_ADDSD);
    case O_V_SUBSS: case O_V_SUBSD: return scalar(i, A_FSUB_S, op == O_V_SUBSD);
    case O_V_MULSS: case O_V_MULSD: return scalar(i, A_FMUL_S, op == O_V_MULSD);
    case O_V_DIVSS: case O_V_DIVSD: return scalar(i, A_FDIV_S, op == O_V_DIVSD);
    case O_V_MINPS: case O_V_MINPD: case O_V_MAXPS: case O_V_MAXPD: {   // a < b ? a : b, nên NaN và hai số 0 trả về b
        bool mn = op == O_V_MINPS || op == O_V_MINPD; u32 t = op == O_V_MINPD || op == O_V_MAXPD ? D22 : 0;
        s = xs(i, 4);
        r3(A_FCMGT | t, 0, mn ? s : d, mn ? d : s); r3(A_VBIF, d, s, 0);
        return true;
    }
    case O_V_MINSS: case O_V_MINSD: case O_V_MAXSS: case O_V_MAXSD: {
        bool mn = op == O_V_MINSS || op == O_V_MINSD, db = op == O_V_MINSD || op == O_V_MAXSD;
        s = xs(i, db ? 3 : 2);
        r3(A_FCMGT_S | (db ? D22 : 0), 0, mn ? s : d, mn ? d : s); r3(A_VBSL, 0, d, s);
        lane_done(i, db, 0);
        return true;
    }
    case O_V_SQRTPS: case O_V_SQRTPD: s = xs(i, 4); r2(A_FSQRT | (op == O_V_SQRTPD ? D22 : 0), d, s); return true;
    case O_V_SQRTSS: case O_V_SQRTSD: { bool db = op == O_V_SQRTSD; s = xs(i, db ? 3 : 2); scalar1(i, A_FSQRT_S | (db ? D22 : 0), db, s); return true; }
    case O_V_RCPPS: s = xs(i, 4); r2(A_FMOV_ONE, 0, 0); r3(A_FDIV, d, 0, s); return true;
    case O_V_RCPSS: s = xs(i, 2); r2(A_FMOV_S1, 0, 0); r3(A_FDIV_S, 0, 0, s); ins(2, d, 0, 0, 0); return true;
    case O_V_RSQRTPS: s = xs(i, 4); r2(A_FSQRT, 2, s); r2(A_FMOV_ONE, 0, 0); r3(A_FDIV, d, 0, 2); return true;
    case O_V_RSQRTSS: s = xs(i, 2); r2(A_FSQRT_S, 2, s); r2(A_FMOV_S1, 0, 0); r3(A_FDIV_S, 0, 0, 2); ins(2, d, 0, 0, 0); return true;
    case O_V_CMPPS: case O_V_CMPPD: s = xs(i, 4); fcmpv(op == O_V_CMPPD ? D22 : 0, false, 0, d, s, k); vmov(d, 0); return true;
    case O_V_CMPSS: case O_V_CMPSD: { bool db = op == O_V_CMPSD; s = xs(i, db ? 3 : 2); fcmpv(db ? D22 : 0, true, 0, d, s, k); lane_done(i, db, 0); return true; }
    case O_V_COMISS: case O_V_COMISD: {
        bool db = op == O_V_COMISD; s = xs(i, db ? 3 : 2);
        if (LO) { r3(A_FCMP_S | (db ? D22 : 0), 0, d, s); made(N_FCMP); }
        return true;
    }
    case O_V_HSUBPS: case O_V_HSUBPD: {
        bool db = op == O_V_HSUBPD; int lg = db ? 3 : 2; s = xs(i, 4);
        r3(A_VUZP1 | vs(lg), 0, d, s); r3(A_VUZP2 | vs(lg), 2, d, s); r3(A_FSUB | (db ? D22 : 0), d, 0, 2);
        return true;
    }
    case O_V_ADDSUBPS: case O_V_ADDSUBPD: { // làn chẵn trừ, làn lẻ cộng
        bool db = op == O_V_ADDSUBPD; u32 t = db ? D22 : 0; s = xs(i, 4);
        r3(A_FSUB | t, 0, d, s); r3(A_FADD | t, 2, d, s);
        if (db) { ins(3, 0, 1, 2, 1); vmov(d, 0); } else { r2(A_VREV64 | vs(2), 2, 2); r3(A_VTRN1 | vs(2), d, 0, 2); }
        return true;
    }

    // đổi kiểu
    case O_V_SI2SS: case O_V_SI2SD: {
        bool db = op == O_V_SI2SD; int g;
        if (i->sk == K_M) { E = ea(i, LG(i->size)); ld(LG(i->size), 0); g = 0; } else g = G(i->s);
        scalar1(i, A_SCVTF_SW | SF(i->size) | (db ? D22 : 0), db, g);
        return true;
    }
    case O_V_TSS2SI: case O_V_SS2SI: s = xs(i, 2); to_gpr(i, s, false, op == O_V_TSS2SI); return true;
    case O_V_TSD2SI: case O_V_SD2SI: s = xs(i, 3); to_gpr(i, s, true, op == O_V_TSD2SI); return true;
    case O_V_PS2PD: s = xs(i, 3); r2(A_FCVTL, d, s); return true;
    case O_V_PD2PS: s = xs(i, 4); r2(A_FCVTN, d, s); vnew = 2; return true;
    case O_V_SS2SD: s = xs(i, 2); scalar1(i, A_FCVT_DS, true, s); return true;
    case O_V_SD2SS: s = xs(i, 3); scalar1(i, A_FCVT_SD, false, s); return true;
    case O_V_DQ2PS: s = xs(i, 4); r2(A_SCVTF, d, s); return true;
    case O_V_DQ2PD: s = xs(i, 3); vshl(A_VSSHLL, 2, d, s, 0); r2(A_SCVTF | D22, d, d); return true;
    case O_V_TPS2DQ: s = xs(i, 4); ps2dq(d, s); return true;
    case O_V_PS2DQ: s = xs(i, 4); r2(A_FRINTI, 1, s); ps2dq(d, 1); return true;
    case O_V_TPD2DQ: s = xs(i, 4); pd2dq(d, s); return true;
    case O_V_PD2DQ: s = xs(i, 4); r2(A_FRINTI | D22, 1, s); pd2dq(d, 1); return true;
    case O_V_ROUNDPS: case O_V_ROUNDPD: case O_V_ROUNDSS: case O_V_ROUNDSD: {
        static const u32 v[5] = { A_FRINTN, A_FRINTM, A_FRINTP, A_FRINTZ, A_FRINTI }, f[5] = { A_FRINTN_S, A_FRINTM_S, A_FRINTP_S, A_FRINTZ_S, A_FRINTI_S };
        int m = k & 4 ? 4 : k & 3; u32 t = op == O_V_ROUNDPD || op == O_V_ROUNDSD ? D22 : 0;
        if (op == O_V_ROUNDPS || op == O_V_ROUNDPD) { s = xs(i, 4); r2(v[m] | t, d, s); }
        else { s = xs(i, t ? 3 : 2); scalar1(i, f[m] | t, t != 0, s); }
        return true;
    }

    // xáo trộn
    case O_V_PSHUFD: { s = xs(i, 4); u8 l[4] = { k & 3, k >> 2 & 3, k >> 4 & 3, k >> 6 & 3 }; shuf(d, s, l); return true; }
    case O_V_SHUFPS: {
        s = xs(i, 4);
        if (s == d) { u8 l[4] = { k & 3, k >> 2 & 3, k >> 4 & 3, k >> 6 & 3 }; shuf(d, d, l); return true; }
        switch (k & 255) {
        case 0x44: r3(A_VZIP1 | vs(3), d, d, s); return true;
        case 0xee: r3(A_VZIP2 | vs(3), d, d, s); return true;
        case 0x4e: ext(d, d, s, 8); return true;
        case 0x88: r3(A_VUZP1 | vs(2), d, d, s); return true;
        case 0xdd: r3(A_VUZP2 | vs(2), d, d, s); return true;
        case 0xe4: ins(3, d, 1, s, 1); return true;
        }
        u8 q[16];
        for (int j = 0; j < 16; j++) q[j] = (k >> (j >> 2) * 2 & 3) * 4 + (j & 3) + (j >= 8 ? 16 : 0);
        vmov(0, d); if (s != 1) vmov(1, s);
        tbl(d, 0, q, true);
        return true;
    }
    case O_V_SHUFPD: {
        s = xs(i, 4);
        if ((k & 3) == 0) r3(A_VZIP1 | vs(3), d, d, s); else if ((k & 3) == 3) r3(A_VZIP2 | vs(3), d, d, s);
        else if ((k & 3) == 1) ext(d, d, s, 8); else ins(3, d, 1, s, 1);
        return true;
    }
    case O_V_PSHUFHW: case O_V_PSHUFLW: {
        s = xs(i, 4); u8 q[16];
        for (int j = 0; j < 16; j++) { bool in_ = (j >= 8) == (op == O_V_PSHUFHW); q[j] = in_ ? (j & 8) + (k >> ((j >> 1) & 3) * 2 & 3) * 2 + (j & 1) : j; }
        tbl(d, s, q, false);
        return true;
    }
    case O_V_PSHUFB: s = xs(i, 4); r2(A_VMOVI | 4u << 16 | 15u << 5, 2, 0); r3(A_VAND, 2, s, 2); r3(A_VTBL1, d, d, 2); return true; // 0x8f: bit 7 đặt thì vượt bảng, ra 0
    case O_V_PALIGNR:
        s = xs(i, 4);
        if (k >= 32) vzero(d); else if (k > 16) { vzero(0); ext(d, d, 0, k - 16); } else if (k == 16) ; else if (k) ext(d, s, d, k); else vmov(d, s);
        return true;
    case O_V_PSLLDQ: if (k > 15) vzero(d); else if (k) { vzero(0); ext(d, 0, d, 16 - k); } return true;
    case O_V_PSRLDQ: if (k > 15) vzero(d); else if (k) { vzero(0); ext(d, d, 0, k); } return true;
    case O_V_BLENDPS: case O_V_BLENDPD: case O_V_PBLENDW: {
        int lg = op == O_V_BLENDPS ? 2 : op == O_V_BLENDPD ? 3 : 1, nl = 16 >> lg, m = k & ((1 << nl) - 1);
        s = xs(i, 4);
        if (m == (1 << nl) - 1) { vmov(d, s); return true; }
        while (lg < 3 && !((m ^ m >> 1) & 0x55 & ((1 << nl) - 1))) { int h = 0; for (int j = 0; j < nl; j += 2) h |= (m >> j & 1) << (j / 2); m = h; lg++; nl /= 2; } // gộp cặp làn
        if (__builtin_popcount(m) <= 2) { for (int j = 0; j < nl; j++) if (m >> j & 1) ins(lg, d, j, s, j); return true; }
        u8 q[16]; for (int j = 0; j < 16; j++) q[j] = m >> (j >> lg) & 1 ? 255 : 0;
        u64 a[2]; memcpy(a, q, 16); lit_load(7, a[0], a[1], true); r3(A_VBIT, d, s, 7);
        return true;
    }
    case O_V_PBLENDVB: case O_V_BLENDVPS: case O_V_BLENDVPD: s = xs(i, 4); r2(A_VCMLT0 | vs(op == O_V_PBLENDVB ? 0 : op == O_V_BLENDVPS ? 2 : 3), 0, VR(0)); r3(A_VBIT, d, s, 0); return true;
    case O_V_PINSRW: case O_V_PINSRB: case O_V_PINSRD: {
        int lg = op == O_V_PINSRW ? 1 : op == O_V_PINSRB ? 0 : i->size == 8 ? 3 : 2, g = 0;
        if (i->sk == K_M) { E = ea(i, lg); ld(lg, 0); } else g = G(i->s);
        ins_g(lg, d, k & ((16 >> lg) - 1), g);
        return true;
    }
    case O_V_PEXTRW: case O_V_PEXTRB: case O_V_PEXTRD: case O_V_EXTRACTPS: {
        int lg = op == O_V_PEXTRW ? 1 : op == O_V_PEXTRB ? 0 : op == O_V_PEXTRD && i->size == 8 ? 3 : 2, r = i->dk == K_R ? G(i->d) : 0;
        if (i->sk == K_M) return false;
        if (i->dk == K_M) E = ea(i, lg);
        umov(lg, r, VR(i->s), k & ((16 >> lg) - 1));
        if (i->dk == K_M) st(lg, 0);
        return true;
    }
    case O_V_INSERTPS: {
        s = xs(i, 2);
        ins(2, d, k >> 4 & 3, s, i->sk == K_X ? k >> 6 & 3 : 0);
        if (k & 15) { vzero(0); for (int j = 0; j < 4; j++) if (k >> j & 1) ins(2, d, j, 0, j); }
        return true;
    }
    case O_V_MOVMSKPS: if (i->sk == K_M) return false; movmsk(G(i->d), VR(i->s), 2); return true;
    case O_V_MOVMSKPD: if (i->sk == K_M) return false; movmsk(G(i->d), VR(i->s), 3); return true;
    case O_V_PMOVMSKB: if (i->sk == K_M) return false; movmsk(G(i->d), VR(i->s), 0); return true;
    case O_V_DPPS: case O_V_DPPD: {
        bool db = op == O_V_DPPD; int lg = db ? 3 : 2, nl = 16 >> lg, all = (1 << nl) - 1; u32 t = db ? D22 : 0;
        s = xs(i, 4);
        r3(A_FMUL | t, 0, d, s);
        if ((k >> 4 & all) != all || (k & all) != all) vzero(2);
        for (int j = 0; j < nl; j++) if (!(k >> (4 + j) & 1)) ins(lg, 0, j, 2, j);
        r3(A_FADDP | t, 0, 0, 0); if (!db) r3(A_FADDP, 0, 0, 0);
        for (int j = 0; j < nl; j++) if (!(k >> j & 1)) ins(lg, 0, j, 2, j);
        vmov(d, 0);
        return true;
    }

    // số nguyên
    case O_V_PSRLW: case O_V_PSRLD: case O_V_PSRLQ: return vshift(i, A_VUSHR, 1 + op - O_V_PSRLW, LSR);
    case O_V_PSRAW: case O_V_PSRAD: return vshift(i, A_VSSHR, 1 + op - O_V_PSRAW, ASR);
    case O_V_PSLLW: case O_V_PSLLD: case O_V_PSLLQ: return vshift(i, A_VSHL, 1 + op - O_V_PSLLW, LSL);
    case O_V_PMULHW: case O_V_PMULHUW: { u32 m = (op == O_V_PMULHW ? A_VSMULL : A_VUMULL) | vs(1); s = xs(i, 4); r3(m, 0, d, s); r3(m | Q0, 2, d, s); r3(A_VUZP2 | vs(1), d, 0, 2); return true; }
    case O_V_PMULHRSW: s = xs(i, 4); r3(A_VSMULL | vs(1), 0, d, s); r3(A_VSMULL | vs(1) | Q0, 2, d, s); vshr(A_VRSHRN, 1, 0, 0, 15); vshr(A_VRSHRN | Q0, 1, 0, 2, 15); vmov(d, 0); return true;
    case O_V_PMULUDQ: case O_V_PMULDQ: s = xs(i, 4); r2(A_VXTN | vs(2), 0, d); r2(A_VXTN | vs(2), 2, s); r3((op == O_V_PMULUDQ ? A_VUMULL : A_VSMULL) | vs(2), d, 0, 2); return true;
    case O_V_PMADDWD: s = xs(i, 4); r3(A_VSMULL | vs(1), 0, d, s); r3(A_VSMULL | vs(1) | Q0, 2, d, s); r3(A_VADDP | vs(2), d, 0, 2); return true;
    case O_V_PMADDUBSW: // không dấu nhân có dấu, rồi cộng cặp có bão hoà
        s = xs(i, 4);
        vshl(A_VUSHLL, 0, 0, d, 0); vshl(A_VSSHLL, 0, 2, s, 0); r3(A_VMUL | vs(1), 0, 0, 2);
        vshl(A_VUSHLL | Q0, 0, 2, d, 0); vshl(A_VSSHLL | Q0, 0, 3, s, 0); r3(A_VMUL | vs(1), 2, 2, 3);
        r3(A_VUZP1 | vs(1), 3, 0, 2); r3(A_VUZP2 | vs(1), 0, 0, 2); r3(A_VSQADD | vs(1), d, 3, 0);
        return true;
    case O_V_PHADDSW: case O_V_PHSUBSW: case O_V_PHSUBW: case O_V_PHSUBD: {
        int lg = op == O_V_PHSUBD ? 2 : 1; s = xs(i, 4);
        r3(A_VUZP1 | vs(lg), 0, d, s); r3(A_VUZP2 | vs(lg), 2, d, s);
        r3((op == O_V_PHADDSW ? A_VSQADD : op == O_V_PHSUBSW ? A_VSQSUB : A_VSUB) | vs(lg), d, 0, 2);
        return true;
    }
    case O_V_PSADBW: s = xs(i, 4); r3(A_VUABD, 0, d, s); r2(A_VUADDLP, 0, 0); r2(A_VUADDLP | vs(1), 0, 0); r2(A_VUADDLP | vs(2), d, 0); return true;
    case O_V_PSIGNB: case O_V_PSIGNW: case O_V_PSIGND: {
        u32 z = vs(op - O_V_PSIGNB); s = xs(i, 4);
        r2(A_VCMLT0 | z, 0, s); r2(A_VCMEQ0 | z, 2, s); r3(A_VEOR, 3, d, 0); r3(A_VSUB | z, 3, 3, 0); r3(A_VBIC, d, 3, 2);
        return true;
    }
    case O_V_PABSB: case O_V_PABSW: case O_V_PABSD: s = xs(i, 4); r2(A_VABS | vs(op - O_V_PABSB), d, s); return true;
    case O_V_PACKSSWB: case O_V_PACKSSDW: case O_V_PACKUSWB: case O_V_PACKUSDW: {
        u32 e = (op == O_V_PACKSSWB || op == O_V_PACKSSDW ? A_VSQXTN : A_VSQXTUN) | vs(op == O_V_PACKSSDW || op == O_V_PACKUSDW);
        s = xs(i, 4);
        if (s == d) { r2(e, 0, d); r2(e | Q0, 0, d); vmov(d, 0); } else { r2(e, d, d); r2(e | Q0, d, s); }
        return true;
    }
    case O_V_PMOVSXBW: case O_V_PMOVSXBD: case O_V_PMOVSXBQ: case O_V_PMOVSXWD: case O_V_PMOVSXWQ: case O_V_PMOVSXDQ:
    case O_V_PMOVZXBW: case O_V_PMOVZXBD: case O_V_PMOVZXBQ: case O_V_PMOVZXWD: case O_V_PMOVZXWQ: case O_V_PMOVZXDQ: {
        static const u8 from[6] = { 0, 0, 0, 1, 1, 2 }, to[6] = { 1, 2, 3, 2, 3, 3 };
        bool z = op >= O_V_PMOVZXBW; int q = op - (z ? O_V_PMOVZXBW : O_V_PMOVSXBW);
        s = xsm(i);
        for (int lg = from[q]; lg < to[q]; lg++, s = d) vshl(z ? A_VUSHLL : A_VSSHLL, lg, d, s, 0);
        return true;
    }
    case O_V_PTEST: {
        s = xs(i, 4);
        if (!LO) return true;
        if (LO & LC) { r3(A_VBIC, 2, s, d); r3(A_VUMAXP | vs(2), 2, 2, 2); r2(A_FMOV_XD, 1, 2); }
        if (LO & ~LC) { r3(A_VAND, 0, s, d); r3(A_VUMAXP | vs(2), 0, 0, 0); r2(A_FMOV_XD, 0, 0); }
        if (LO & ~LC) addi(8, true, true, ZR, 0, 0);
        if (LO & (LC | LN)) {                                               // SF luôn bằng 0, nên không dùng thẳng N của ARM được
            if (LO & ~LC) { cset(0, EQ); bf(A_UBFM, 4, RNZ, 0, 2, 0); } else w(A_MOVZ | RNZ); // ubfiz w26, w0, #30, #1
            if (LO & LC) { addi(8, true, true, ZR, 1, 0); cset(1, EQ); put_cf(1); }
            canon = true; nat = N_NONE;
        } else made(N_SUB);
        if (LO & LP) mov_imm(4, RPF, 1);
        return true;
    }
    }
    return false;
}

// ---- đọc mã khách ----
static u64 page_ok[16]; static int probe_fd[2];                         // chỉ nhớ trong một lần dịch: trang có thể bị gỡ bất cứ lúc nào
static bool readable(u64 a) { // hỏi hệ điều hành bằng cách cho nó đọc một byte
    u64 p = a >> 12; u8 b;
    if (page_ok[p & 15] == p + 1) return true;
    if (write(probe_fd[1], (void *)a, 1) != 1) return false;
    if (read(probe_fd[0], &b, 1) != 1) return false;
    page_ok[p & 15] = p + 1;
    return true;
}
static bool fetch(u64 a, Insn *i) {
    if (!readable(a)) return false;
    if ((a & 4095) <= 4096 - 16 || readable(a + 16)) return decode((void *)a, a, i);
    u8 t[32] = { 0 }; u64 left = 4096 - (a & 4095);                     // lệnh nằm sát trang không đọc được
    memcpy(t, (void *)a, left);
    return decode(t, a, i) && i->len <= left;
}

// Cờ nào còn được đọc nếu chạy tiếp từ rip. Chỉ nhìn vài lệnh; không chắc thì coi là còn.
static u8 live_at(u64 rip, int depth) {
    u8 live = 0, open = LALL;
    Insn i;
    for (int k = 0; k < 16 && open; k++) {
        if (!fetch(rip, &i)) return live | open;
        live |= flag_use(&i) & open; open &= ~flag_def(&i);
        rip += i.len;
        switch (i.op) {
        case O_CALL: case O_RET: case O_NATIVE: case O_UD2: case O_INT3: return live;
        case O_JMP: if (i.sk != K_I) return live | open; rip = i.imm; break;
        case O_JCC:
            if (!open) return live;
            if (!depth) return live | open;
            return live | ((live_at(i.imm, depth - 1) | live_at(rip, depth - 1)) & open);
        case O_LOOP: case O_LOOPE: case O_LOOPNE: case O_JRCXZ: return live | open;
        }
    }
    return live | open;
}
static bool ends(const Insn *i) {
    switch (i->op) {
    case O_JMP: case O_CALL: case O_RET: case O_NATIVE: case O_UD2: case O_INT3: case O_JRCXZ: case O_LOOP: case O_LOOPE: case O_LOOPNE: return true;
    default: return false;
    }
}

// ---- dịch một khối ----
u32 jit_hot_words;                                                      // số lệnh trên đường chính của khối vừa dịch, cho bài đo
#ifdef JIT_STATS
u32 jit_fallback[O_COUNT];
#endif
static u32 gpr_writes(const Insn *i) { // các thanh ghi khách mà lệnh có thể ghi
    switch (i->op) {
    case O_CMP: case O_TEST: case O_BT: case O_JCC: case O_NOP: case O_FENCE: return 0;
    case O_ADD: case O_OR: case O_ADC: case O_SBB: case O_AND: case O_SUB: case O_XOR: case O_MOV: case O_LEA: case O_INC: case O_DEC: case O_NOT: case O_NEG:
    case O_IMUL2: case O_IMUL3: case O_ROL: case O_ROR: case O_SHL: case O_SAL: case O_SHR: case O_SAR: case O_MOVZX: case O_MOVSX: case O_SETCC: case O_CMOV: case O_BSWAP:
        return i->dk == K_R || i->dk == K_H ? 1u << i->d : 0;
    case O_PUSH: return 1u << RSP;
    case O_V_PCMPESTRI: case O_V_PCMPISTRI: return 1u << RCX;
    default: return i->op < O_V_MOV ? 0xffff : i->dk == K_R ? 1u << i->d : 0;
    }
}
static void track(const Insn *i) { // cập nhật gz, vz sau một lệnh
    u32 m = gpr_writes(i);
    for (int r = 0; r < 16; r++) if (m >> r & 1) gz[r] = 0;
    if (gnew && i->dk == K_R) gz[i->d] = gnew;
    if (i->op == O_FXRSTOR || i->op == O_V_PCMPESTRM || i->op == O_V_PCMPISTRM) memset(vz, 0, sizeof vz);
    else if (i->op >= O_V_MOV && i->dk == K_X) vz[i->d] = vnew;
    gnew = vnew = 0;
}
// Trước mã là Head, cuối khối là bảng Slot: từ địa chỉ trong mã đã dịch tìm ngược ra lệnh khách, cho jit_sync
typedef struct { u32 size, slots, n, pad; u64 rip; } Head;            // size: tới Head kế; slots: chỗ của bảng
typedef struct { u16 host, guest, nat; } Slot;
static bool leaves(int op) { return op == O_NATIVE || op == O_UD2 || op == O_INT3 || op == O_LOOP || op == O_LOOPE || op == O_LOOPNE; }
static void *build(u64 rip) {
    n_in = ncold = nlit = nrec = 0;
    u64 pc = rip;
    int side = 0;
    bool cut = false;                                                   // khối dừng giữa chừng, chạy tiếp ở pc
    for (;;) {
        Insn *i = &in[n_in];
        if (n_in == MAXI) { cut = true; break; }
        if (!fetch(pc, i)) { if (!n_in) return NULL; cut = true; break; }
        at[n_in++] = pc; pc += i->len;
        if (ends(i)) break;
        // Nhảy có điều kiện về phía trước thường không xảy ra: đi tiếp trong cùng khối, nhánh nhảy ra bằng lối phụ
        if (i->op == O_JCC && (i->imm <= at[n_in - 1] || ++side > 4 || n_in > MAXI - 16 || find(pc))) break;
    }
    at[n_in] = pc;
    const Insn *last = &in[n_in - 1];
    u8 live;
    if (cut) live = live_at(pc, 2);
    else switch (last->op) {
    case O_JMP: live = last->sk == K_I ? live_at(last->imm, 2) : LALL; break;
    case O_JCC: case O_JRCXZ: case O_LOOP: case O_LOOPE: case O_LOOPNE: live = live_at(pc, 2); break; // nhánh nhảy được cộng ở dưới
    default: live = 0;
    }
    for (int k = n_in - 1; k >= 0; k--) {
        const Insn *i = &in[k];
        taken[k] = i->op == O_JCC || i->op == O_JRCXZ || i->op == O_LOOP || i->op == O_LOOPE || i->op == O_LOOPNE ? live_at(i->imm, 2) : 0;
        lo[k] = live | taken[k];
        live = (lo[k] & ~flag_def(i)) | flag_use(i);
    }

    static Slot slot[MAXI];
    Head *head = (Head *)ep;
    *head = (Head){ 0, 0, (u32)n_in, 0, rip };                                // rip đứng ngay trước mã: indirect() so lại chỗ này
    ep += sizeof(Head) / 4;
    u32 *start = ep;
    block_rip = rip;
    cpu_ld(2, TB, offsetof(Cpu, poll));                                 // lối vào dành cho nhánh nhảy ngược: vòng lặp nào cũng đi qua đây
    cold[ncold++] = (Cold){ .site = fwd(cbz(4, true, TB)), .rip = rip, .what = C_POLL };
    block_code = here();
    nat = N_NONE; canon = true; k24ok = false; skip = 0; gnew = vnew = 0;
    memset(gz, 0, sizeof gz); memset(vz, 0, sizeof vz);
    for (cur = 0; cur < n_in; cur++) {
        const Insn *i = &in[cur];
        slot[cur] = (Slot){ (u16)(ep - start), (u16)(at[cur] - rip), (u16)(canon ? N_NONE : nat) };
        if (skip) { skip--; if (i->op == O_MOVZX) gnew = 8; track(i); continue; }
        LO = lo[cur]; TH = LO & ~flag_def(i); NEXT = at[cur + 1];
        if (!(i->op >= O_V_MOV ? sse(i) : integer(i))) {
#ifdef JIT_STATS
            jit_fallback[i->op]++;
#endif
            call_helper(i, leaves(i->op));
        }
        track(i);
    }
    if (cut) { LO = live_at(pc, 2); if (LO) to_canon(); branch(A_B, pc, false); }
    jit_hot_words = (u32)(ep - start);
    finish_cold();
    finish_data();
    head->slots = (u32)((u8 *)ep - (u8 *)head);
    memcpy(ep, slot, (size_t)n_in * sizeof(Slot));
    ep += ((size_t)n_in * sizeof(Slot) + 3) / 4;
    while (here() & 15) w(0);
    head->size = (u32)((u8 *)ep - (u8 *)head);
    blocks_made++; insns_made += n_in; host_bytes += (u64)(ep - start) * 4;
    return (void *)block_code;
}

static void save_state(void) {
    for (int k = 0; k < 16; k += 2) w(A_STPX | (u32)k << 15 | (u32)G(k + 1) << 10 | RCPU << 5 | (u32)G(k));
    w(A_STPW | (u32)(offsetof(Cpu, nzcv) / 4) << 15 | RPF << 10 | RCPU << 5 | RNZ);
    for (int k = 0; k < 16; k += 2) w(A_STPQ | (u32)(offsetof(Cpu, x) / 16 + k) << 15 | (u32)VR(k + 1) << 10 | RCPU << 5 | (u32)VR(k));
}
static void load_state(void) {
    for (int k = 0; k < 16; k += 2) w(A_LDPX | (u32)k << 15 | (u32)G(k + 1) << 10 | RCPU << 5 | (u32)G(k));
    w(A_LDPW | (u32)(offsetof(Cpu, nzcv) / 4) << 15 | RPF << 10 | RCPU << 5 | RNZ);
    for (int k = 0; k < 16; k += 2) w(A_LDPQ | (u32)(offsetof(Cpu, x) / 16 + k) << 15 | (u32)VR(k + 1) << 10 | RCPU << 5 | (u32)VR(k));
}
static void sp_pair(bool load, int a, int b, int off) { w((load ? A_LDPX : A_STPX) | (u32)(off / 8) << 15 | (u32)b << 10 | ZR << 5 | (u32)a); }
static void call_execute(void) { // x1 = bản sao lệnh, sau nó là rip của lệnh và rip kế
    mov(8, 23, 1); mov(8, 0, RCPU);
    w(A_LDPX | 5u << 15 | 2u << 10 | 1u << 5 | 3);
    cpu_st(3, 3, offsetof(Cpu, rip));                                   // đang chạy lệnh nào, để SIGSEGV và ngoại lệ biết chỗ
    k24ok = false;
    mov_imm(8, TA, (u64)execute); r2(A_BLR, 0, TA);
    cpu_ld(3, TA, offsetof(Cpu, rip)); cpu_ld(2, TB, offsetof(Cpu, stop));
}
static void stubs(void) { // các đoạn dùng chung, mỗi vùng mã một bộ để lệnh nhảy với tới
    nlit = nrec = ncold = 0; k24ok = false;
    void *first = (void *)here();                                       // enter(cpu, code)
    w(A_STPX_PRE | ((u32)(-FRAME / 8) & 0x7f) << 15 | 30u << 10 | ZR << 5 | 29);
    addi(8, false, false, 29, ZR, 0);
    for (int k = 0; k < 5; k++) sp_pair(false, 19 + 2 * k, 20 + 2 * k, 16 + 16 * k);
    mov(8, RCPU, 0); mov(8, 23, 1);
    mov_imm(8, RLOOK, (u64)look);
    load_state();
    r2(A_BR, 0, 23);

    st_look = here();                                                   // tới rip trong x16
    cpu_ld(2, TB, offsetof(Cpu, poll));
    u32 *poll = fwd(cbz(4, true, TB));
    bf(A_UBFM, 4, TB, TA, 0, LOOK_BITS - 1);
    w(A_LDST_R | 3u << 30 | 1u << 22 | 1u << 12 | TB << 16 | RLOOK << 5 | TB);
    w(A_LDST_S | 3u << 30 | 1u << 22 | 0x1f0u << 12 | TB << 5);
    r3(A_SUB | SF(8), 0, 0, TA);
    u32 *miss = fwd(cbz(8, true, 0));
    r2(A_BR, 0, TB);

    bind(miss); bind(poll);
    st_exit = here();
    save_state();
    cpu_st(3, TA, offsetof(Cpu, rip));
    u64 st_leave = here();
    for (int k = 0; k < 5; k++) sp_pair(true, 19 + 2 * k, 20 + 2 * k, 16 + 16 * k);
    w(A_LDPX_POST | (u32)(FRAME / 8) << 15 | 30u << 10 | ZR << 5 | 29);
    w(A_RET);

    st_helpx = here();                                                  // lệnh có thể đổi rip
    save_state();
    call_execute();
    u64 out = here();
    u32 *stop = fwd(cbz(4, true, TB));
    load_state();
    w(branch_to(A_B, st_look));
    set_at(stop, st_leave);

    st_help = here();                                                   // lệnh thường, gọi bằng BL
    w(A_LDST_U | 3u << 30 | (u32)(SLOT / 8) << 10 | ZR << 5 | 30);
    save_state();
    call_execute();
    w(A_LDPX | 5u << 15 | 2u << 10 | 23u << 5 | 3);
    r3(A_SUB | SF(8), 2, 2, TA); r3(A_ORR | SF(8), 2, 2, TB);
    u32 *odd = fwd(cbz(8, true, 2));                                    // ngoại lệ hoặc có yêu cầu dừng
    load_state();
    w(A_LDST_U | 3u << 30 | 1u << 22 | (u32)(SLOT / 8) << 10 | ZR << 5 | 30);
    w(A_RET);
    set_at(odd, out);
    finish_data();
    if (!enter) enter = (void (*)(Cpu *, void *))first;
}

static struct { u64 lo, first; _Atomic u64 end; } region[256];           // địa chỉ chạy: đầu vùng, khối đầu tiên, hết khối cuối
static _Atomic int nregion;
static bool new_region(void) {
    static u8 *hint;
    int r = atomic_load(&nregion);
    if (r == 256) return false;
    u8 *p = mmap(hint, REGION, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0), *x = p;
    if (p != MAP_FAILED && getenv("VG_JIT_DUAL")) { munmap(p, REGION); p = MAP_FAILED; } // để thử đường lùi bên dưới
    if (p == MAP_FAILED) { // máy cấm trang vừa ghi vừa chạy: ánh xạ một tệp trong RAM hai lần
        int fd = (int)syscall(SYS_memfd_create, "vigil-jit", 1u);
        if (fd < 0) return false;
        bool ok = !ftruncate(fd, REGION);
        p = ok ? mmap(NULL, REGION, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0) : MAP_FAILED;
        x = ok ? mmap(hint, REGION, PROT_READ | PROT_EXEC, MAP_SHARED, fd, 0) : MAP_FAILED;
        close(fd);
        if (p == MAP_FAILED || x == MAP_FAILED) return false;
    }
    hint = x + REGION;
    ep = (u32 *)p; ep_end = (u32 *)(p + REGION); rx = x - p;
    u32 *from = ep;
    stubs();
    if (!nowhere) {
        while (here() & 7) w(0);
        w(~0u); w(~0u); w(0); w(0); nowhere = (void *)here();
        w(branch_to(A_B, st_exit));
        for (int k = 0; k < LOOK; k++) atomic_store_explicit(&look[k], nowhere, memory_order_relaxed);
    }
    while (here() & 15) w(0);
    clear_cache((u64)from + rx, (u64)(ep - from) * 4);
    region[r].lo = (u64)x; region[r].first = here(); atomic_store(&region[r].end, here());
    atomic_store(&nregion, r + 1);
    return true;
}

bool jit_init(void) {
    if (enter) return true;
    unsigned long h = getauxval(AT_HWCAP);
    lse = h >> 8 & 1; crc = h >> 7 & 1;
    if (getenv("VG_NO_LSE")) lse = false;
    for (size_t k = 0; k < sizeof vops / sizeof *vops; k++) venc[vops[k].op] = vops[k].enc, vswap[vops[k].op] = vops[k].swap;
    linkhead = calloc(HASH, sizeof *linkhead);
    if (!linkhead || pipe2(probe_fd, O_CLOEXEC | O_NONBLOCK)) return false;
    return new_region();
}
static void remember(const Block *b, u64 g) { // đưa vào bảng tra; nếu vừa có người xoá bảng thì rút lại
    void *was = b->code;
    atomic_store(&look[b->rip & (LOOK - 1)], b->code);
    if (atomic_load(&gen) != g) atomic_compare_exchange_strong(&look[b->rip & (LOOK - 1)], &was, nowhere);
}
void *jit_find(u64 rip) {
    u64 g = atomic_load(&gen);
    Block *b = find(rip);
    if (!b) return NULL;
    remember(b, g);
    return b->code;
}
void *jit_block(u64 rip) {
    pthread_mutex_lock(&mu);
    Block *b = find(rip);
    void *code = b ? b->code : NULL;
    if (!b && (ep_end - ep > ROOM / 4 || new_region())) {
        u32 *from = ep;
        memset(page_ok, 0, sizeof page_ok);
        if ((code = build(rip)) && (b = malloc(sizeof *b))) {
            clear_cache((u64)from + rx, (u64)(ep - from) * 4);
            atomic_store(&region[atomic_load(&nregion) - 1].end, here());
            int h = (rip ^ rip >> 16) & (HASH - 1);
            *b = (Block){ rip, code, atomic_load(&hash[h]) };
            atomic_store_explicit(&hash[h], b, memory_order_release);
            remember(b, atomic_load(&gen));
            for (int *p = &linkhead[h]; *p; ) {                         // nối các chỗ đang chờ khối này
                Link *l = &links[*p - 1];
                if (l->rip != rip) { p = &l->next; continue; }
                if (reach(l->at, l->rx, (u64)code)) { i64 keep = rx; rx = l->rx; set_at(l->at, (u64)code - 8 * l->loop); clear_cache((u64)l->at + rx, 4); rx = keep; }
                *p = l->next;
            }
        }
    }
    pthread_mutex_unlock(&mu);
    return code;
}
void jit_enter(Cpu *c, void *code) { enter(c, code); }

int jit_sync(Cpu *c, void *ucontext);                                    // nt_seh.c dùng, khai ở đó
// Gọi từ signal handler. Lỗi nằm trong mã đã dịch thì chép trạng thái khách từ thanh ghi máy về c, c->rip là lệnh gây lỗi.
// Trả về 1: đã chép; 0: không phải mã đã dịch (nếu là C do mã đã dịch gọi thì c vốn đã đúng); -1: là mã đã dịch nhưng không rõ lệnh nào.
// Cờ có thể đã là của chính lệnh gây lỗi, nếu lệnh đó vừa tính vừa ghi bộ nhớ.
int jit_sync(Cpu *c, void *ucontext) {
    mcontext_t *m = &((ucontext_t *)ucontext)->uc_mcontext;
    u64 pc = m->pc;
    int r = 0, nr = atomic_load(&nregion);
    while (r < nr && (pc < region[r].lo || pc >= region[r].lo + REGION)) r++;
    if (r == nr) return 0;
    if (m->regs[RCPU] != (u64)c) return -1;
    for (u64 a = region[r].first, end = atomic_load(&region[r].end); a < end; ) {
        const Head *h = (const Head *)a;
        if (pc >= a + h->size) { a += h->size; continue; }
        const Slot *s = (const Slot *)(a + h->slots);
        u32 at_ = (u32)((pc - a - sizeof(Head)) / 4), k = 0;
        if (pc < a + sizeof(Head)) return -1;
        while (k + 1 < h->n && s[k + 1].host <= at_) k++;
        for (int g = 0; g < 16; g++) c->r[g] = m->regs[G(g)];
        c->pf = (u32)m->regs[RPF]; c->nzcv = (u32)m->regs[RNZ];
        if (s[k].nat == N_ADD || s[k].nat == N_SUB || s[k].nat == N_LOGIC) c->nzcv = ((u32)m->pstate & 0xf0000000u) ^ (s[k].nat == N_SUB ? FC : 0);
        c->rip = h->rip + s[k].guest;
        for (const u32 *p = (const u32 *)m->__reserved; p[0] && p[1]; p += p[1] / 4) // các bản ghi {số hiệu, cỡ}; FPSIMD là fpsr, fpcr, v0..v31
            if (p[0] == 0x46508001) { memcpy(c->x, p + 4 + 16 * 4, sizeof c->x); return 1; }
        return -1;
    }
    return -1;
}
void jit_link(void) {}                                                  // việc nối khối nằm trong jit_block
void jit_flush(void) { // mã cũ vẫn nằm đó vì có thể có luồng đang đứng trong; chỉ quên đường vào
    pthread_mutex_lock(&mu);
    atomic_fetch_add(&gen, 1);
    for (int k = 0; k < HASH; k++) atomic_store_explicit(&hash[k], NULL, memory_order_relaxed);
    for (int k = 0; k < LOOK; k++) atomic_store(&look[k], nowhere);
    if (linkhead) memset(linkhead, 0, HASH * sizeof *linkhead);
    nlinks = 0;
    pthread_mutex_unlock(&mu);
}
#endif
