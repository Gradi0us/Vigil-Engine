// Dịch khối mã x86-64 sang ARM64. Địa chỉ của mã Windows cũng là địa chỉ của máy, nên lệnh nạp và cất dùng thẳng.
//
// Trong mã đã dịch: RAX..R11 ở x4..x15, R12..R15 ở x19..x22, XMM0..15 ở v16..v31. x28 = Cpu, w26 = cờ theo kiểu c->nzcv, w27 = c->pf.
// x25 = bảng tra khối, x24 = hằng số địa chỉ dùng lại trong khối, x23 = đỉnh ngăn trả về. Nháp: x0..x3, x16, x17, x30, v0..v7. Không đụng x18 và v8..v15.
// Lệnh chưa dịch riêng thì gọi execute() của interp.c qua một đoạn chung, nên khối nào cũng chạy được.
//
// Ngăn trả về: mỗi CALL phát BL và cất cặp (rip trả về, địa chỉ máy ngay sau BL). RET so rip vừa lấy ở ngăn xếp khách với cặp trên đỉnh:
// khớp thì RET của ARM, nên bộ đoán của chip đoán trúng. Ngăn này chỉ là bộ nhớ đệm: cặp nào cũng đúng ở mọi lúc, nên longjmp, fiber, ngoại lệ
// hay mã tự sửa ngăn xếp không làm sai, chỉ làm trượt. Trượt thì dò vài ô trên đỉnh rồi mới tra bảng.
//
// Bỏ mã: vùng mã là một dải liền chia thành miếng. Bỏ một khối là gỡ nó khỏi bảng, vá mọi chỗ nối tới nó, tăng `epoch` và bật poll của mọi luồng.
// Luồng đi qua jit_run() thì xoá ngăn trả về của mình và ghi epoch vừa thấy. Miếng đã bỏ chỉ dùng lại khi mọi luồng đã thấy epoch đó, hoặc đang ở
// ngoài mã dịch (in_api, out): khi trở lại, chúng gặp poll trước khi đụng tới mã.
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#define VG_PLAIN_MALLOC                                                 // bảng của bộ dịch và vùng mã ở đâu cũng được: không lấy 2 GB dưới của tiến trình 32 bit
#include "nt.h"
#include "toi_uu.h"
#include "frame_log.h"
#include "bo_nho.h"
#include "jit_cache.h"
#include "danhdau.h"
#pragma weak pe_mark
#include "smc.h"
#pragma weak vm_smc_code
#pragma weak vm_smc_watch
#pragma weak vm_smc_report
#pragma weak vm_jit_pin
#pragma weak vm_jit_try_pin
#pragma weak vm_jit_page
#pragma weak pe_mark_drop

#ifndef __aarch64__
bool jit_init(void) { return false; }
void *jit_block(u64 rip) { (void)rip; return NULL; }
void jit_enter(Cpu *c, void *code) { (void)c; (void)code; }
void jit_link(void) {}
void jit_flush(void) {}
void *jit_find(u64 rip) { (void)rip; return NULL; }
int jit_sync(Cpu *c, void *ucontext);
int jit_sync(Cpu *c, void *ucontext) { (void)c; (void)ucontext; return 0; }
bool jit_run(Cpu *c, bool call);
bool jit_run(Cpu *c, bool call) { (void)c; (void)call; return false; }
void jit_drop(u64 at, u64 bytes);
void jit_drop(u64 at, u64 bytes) { (void)at; (void)bytes; }
void jit_out(Cpu *c, bool out);
void jit_out(Cpu *c, bool out) { (void)c; (void)out; }
void jit_thread_free(Cpu *c);
void jit_thread_free(Cpu *c) { (void)c; }
void jit_help_print(void);
void jit_help_print(void) {}
#else
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdlib.h>
#include "arm_caps.h"
#include "ram_v2.h"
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

enum { TA = 16, TB = 17, RK = 24, RLOOK = 25, RNZ = 26, RPF = 27, RCPU = 28, ZR = 31, SLOT = 96, LOCK_SLOT = 112, FRAME = 128, RAS = 23 };
enum { EQ, NE, CS, CC, MI, PL, VS, VC, HI, LS, GE, LT, GT, LE, AL };
enum { LSL, LSR, ASR, ROR };
static inline int G(int r) { return r < 12 ? 4 + r : 7 + r; }
static inline int VR(int x) { return 16 + x; }
static inline int LG(int size) { return __builtin_ctz(size | 32); }
#define SF(sz) ((sz) == 8 ? 1u << 31 : 0u)

// ---- vùng mã ----
#ifndef JIT_SPACE
#define JIT_SPACE (128u << 20)                                          // B của ARM với tới 128 MB: cả dải nằm gọn trong tầm đó
#endif
enum { STUBS = 1 << 16, FIXES = 1 << 20, MAXI = 128, ROOM = 128 << 10, LOOK_BITS = 17, LOOK = 1 << LOOK_BITS, HASH = 1 << 16, PAGES = 1 << 14, CHUNKS = 256 };
typedef struct Block {                                                  // đứng ngay trước mã của khối
    u32 size, slots, n;                                                 // size: tới khối kế trong miếng; slots: chỗ của bảng Slot
    u32 in, out, pages;                                                 // danh sách chỗ nối tới khối này, chỗ nối từ khối này, các trang khách mà khối chạm vào
    struct Block *next;                                                 // trong hash
    void *code;
    u32 chunk;
    u16 dead, ahead;
    u32 hot, nhot;                                                      // cpu.tach: chỗ và số byte của đường chính. 0: mã nằm liền sau đầu khối. Cũng để tròn 64 byte
    u64 rip;                                                            // phải đứng cuối: indirect() so lại chỗ này
} Block;
typedef struct { u16 host; u8 nat, len; i32 guest; } Slot;              // từ địa chỉ trong mã đã dịch tìm ngược ra lệnh khách, cho jit_sync
typedef struct { u64 rip; u32 at, site, from, to, next, prev, onext; bool loop, hot; } Link; // at: B ở lối phụ; site: lệnh nhảy trên đường chính; hot: site đang trỏ thẳng tới đích. Chỗ nằm tính từ đầu dải, 0 là không có
typedef struct { u64 page; u32 block, next, prev, more; } Node;         // khối nào chạm vào trang khách nào
typedef struct { u32 used, cold, live; u64 epoch, seq; enum { K_FREE, K_OPEN, K_FULL, K_LIMBO } state; } Chunk;
typedef struct Jt { struct Jt *next; Cpu *c; _Atomic u64 seen; _Atomic u32 out; void *map; } Jt; // một luồng, nằm ở cuối vùng ngăn trả về của nó
_Static_assert(sizeof(Block) == 64, "rip phải đứng ngay trước mã");
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static bool ahead_on, jit_detail, spin_light;
static _Atomic unsigned ahead_waiters;
static u64 ahead_pending;
static void jit_lock(void) {
    if (ahead_on) atomic_fetch_add(&ahead_waiters, 1);
    if (fl_detail()) {
        if (pthread_mutex_trylock(&mu)) {
            u64 start = fl_now();
            pthread_mutex_lock(&mu);
            fl_local[CPU_FRAMELOG_MU] += fl_now() - start;
        }
    } else pthread_mutex_lock(&mu);
    if (ahead_on) atomic_fetch_sub(&ahead_waiters, 1);
}
static u32 *ep;                                                // chỗ ghi tiếp
// cpu.tach: trong mỗi miếng, đường chính của các khối nằm sát nhau từ đầu miếng đi lên; đầu khối, lối phụ, hằng số và bảng Slot nằm từ cuối miếng đi xuống.
// Khối được dựng liền một dải ở chỗ nháp (scratch) rồi place() chép từng nửa về chỗ của nó. Bản lưu trên đĩa cũng là dải liền ấy.
static u32 map_page;
static bool split; static u32 *ct, *hot_end; static bool too_many;     // ct: đáy phần nguội của miếng đang ghi. hot_end: chỗ hết đường chính của khối đang dựng, NULL khi chưa tới
static u8 *space; static u32 chunk_size, nchunk;               // địa chỉ ghi của cả dải
static i64 rx;                                                 // địa chỉ chạy trừ địa chỉ ghi
static Chunk chunk[CHUNKS]; static u32 open_chunk; static u64 chunk_seq;
static bool smc_on;
static u64 st_stale;
static _Atomic u64 byte_drops;
static void stale_block(u64 rip, void *entry, unsigned mismatch);
static u64 st_exit, st_look, st_help, st_helpx, st_miss, st_full, st_native, st_native_d3d, st_return; // các đoạn dùng chung
static bool (*enter)(Cpu *, void *, FlLocks *), (*enter_call)(Cpu *, void *, FlLocks *); // luôn trả về true
static _Atomic(void *) look[LOOK];                             // bảng tra trực tiếp: các bit thấp của rip -> mã
static _Atomic(Block *) hash[HASH];
static _Atomic u64 gen, epoch;                                 // gen: lẻ là đang gỡ khối. epoch: số lần đã bỏ mã
static Jt *threads;
static void *nowhere;                                          // khối giả cho ô trống
static Link *links; static u32 nlinks, caplinks, freelink, *waiting; // ô 0 không dùng. waiting: chỗ nối đang chờ, theo băm của rip
static Node *nodes; static u32 nnodes, capnodes, freenode, *page_head;
static _Atomic u64 ram_pool_bytes, ram_ras_bytes;
static void ram_pool_update(void) {
    if (opt_on(OPT_RAM_AUDIT))
        ram_pool_bytes = caplinks * sizeof *links + capnodes * sizeof *nodes;
}
static bool lse, crc, aes, pmull, sha2, can_rcpc3;
// Giữ thứ tự đọc ghi kiểu x86 (TSO) khi có hơn một luồng. Biến môi trường VG_TSO_MODE ép kiểu:
//   dmb   đọc rồi DMB ISHLD, DMB ISHST rồi ghi. Đúng trên mọi chip.
//   rcpc  đọc bằng LDAPR, LDAPUR; ghi vẫn DMB ISHST rồi STR. Dùng khi cpu.nha=0.
//   stlr  ghi bằng STLR, STLUR; đọc bằng LDAPR không kèm độ lệch. Mặc định khi chip có LRCPC (cpu.nha).
// Số đo vì sao (chu kỳ mỗi lượt, X925 và X4 / A725): DMB ISHST rồi STR 6 / 5, STLR 1 / 1. LDAPUR đứng sau STLR phải đợi 16 trên X925 và X4, còn LDAPR
// không kèm độ lệch thì 1,3 tới 1,7, nên kiểu stlr luôn cộng địa chỉ trước rồi mới LDAPR. DMB ISHLD sau mỗi lượt đọc 8 / 14: chỉ dùng khi không có LDAPR.
// LDAPR báo lỗi khi địa chỉ vắt qua mốc 16 byte (chip không có LSE2 thì khi lệch hàng): on_bus() vá riêng chỗ đó thành bản dùng rào.
// Véc tơ 16 byte không có dạng LDAPR trước LRCPC3: đọc thường rồi để DMB ISHLD dồn tới ngay trước lượt đọc ghi kế tiếp mà luồng khác thấy được, hay trước khi
// ra khỏi khối. Có LRCPC3 (cpu.l3) thì LDAPUR và STLUR nhận thẳng thanh ghi véc tơ: không cần rào nào, mà vẫn đúng thứ tự của x86. Ngăn xếp chỉ khỏi rào khi chắc chắn là của riêng luồng: xem private_at(). VG_TSO_STRICT=1 rào mọi chỗ.
enum { TSO_DMB, TSO_RCPC, TSO_STLR };
static bool ret_guess = true, fuse = true, idiom = true;                // công tắc cpu.ve, cpu.gop, cpu.chep
static bool tidy = true;                                                // VG_TIDY=0: tắt việc xếp lại lệnh, để tìm lỗi
static int tso_mode, low_off; static bool rcpc, rcpc2, rcpc3, strict;              // low_off: số âm nhỏ nhất mà LDAPUR nhận
bool jit_run(Cpu *c, bool call);
void jit_drop(u64 at, u64 bytes);
void jit_out(Cpu *c, bool out);
void jit_thread_free(Cpu *c);
int native_getter(void *fn) __attribute__((weak));                   // nt_d3d12.c: hàm chỉ trả một ô 8 byte của đối tượng thì cho biết ô đó ở đâu, 0 là không phải
static bool tsc_self;                                                   // chip có CNTVCTSS: đọc đồng hồ mà tự giữ thứ tự
bool native_draw(u32 k) __attribute__((weak));                     // run.c: cửa của danh sách lệnh vẽ. Phép thử riêng bộ dịch không có run.c
const char *native_info(u32 k, void **fn);                      // run.c: tên và hàm C của một cửa API, NULL nếu phải đi đường chậm

static u64 here(void) { return (u64)ep + rx; }
static void w(u32 x) { *ep++ = x; }
// Chỉ luồng khởi tạo JIT. Chuyển mục khi lồng nhau để không cộng trùng.
static __thread bool jtime_main, jtime_active;
static __thread u64 jtime_from;
static __thread int jtime_stage = JT_COUNT;
static inline int jtime_switch(int next) {
    int prev = jtime_stage;
    if (jtime_active) {
        u64 now;
        __asm__ volatile("isb; mrs %0, cntvct_el0" : "=r"(now) :: "memory");
        if (prev != JT_COUNT) atomic_fetch_add_explicit(&jit_ticks[prev], now - jtime_from, memory_order_relaxed);
        jtime_stage = next;
        jtime_from = now;
    }
    return prev;
}
// Linux trả về IminLine và DminLine nhỏ nhất trên các nhân. Dùng bước chung cho cả hai.
// Khi ánh xạ kép, dọn dữ liệu qua địa chỉ ghi và bỏ lệnh cũ qua địa chỉ chạy.
static ArmCodeCache code_cache;
static void clear_cache(u64 at, u64 n) {
    if (!n) return;
    int prev = jtime_switch(JT_CLEAR);
    arm_publish_code(code_cache, at - (u64)rx, at, n);
    jtime_switch(prev);
}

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
enum { C_EXIT, C_JUMP, C_SLOW, C_POLL, C_FULL, C_DMB, C_XOUT, C_XZERO, C_XIN };                 // C_JUMP: nhảy tới đoạn chung `to`
enum { CPU_X15_OR32 = 64, CPU_X15_OR64 = 80 };
typedef struct { u32 *site, *back; u64 rip, to; u8 what, nat, recover; bool loop; const Insn *i; u64 next, cell; } Cold;
typedef struct { u32 *site; u64 v[2]; bool q; u64 cell; } Lit;            // cell: giá trị lấy từ ô nhớ này của chương trình lúc dịch; bản lưu trên đĩa phải đọc lại ô đó
typedef struct { u32 *site; Insn i; u64 rip, next; } Rec;             // theo sau khối: bản sao lệnh cho execute()
static Insn in[MAXI]; static u64 at[MAXI + 1]; static u8 lo[MAXI], taken[MAXI]; static int n_in, cur;
static Cold cold[MAXI * 6]; static int ncold;
static Lit lit[MAXI * 8]; static int nlit;
static Rec rec[MAXI * 5]; static int nrec;
static int nat, freg, fbit, fsz; static bool canon, fflip;                    // canon: w26 và w27 đang đúng
static u8 LO, TH;                                                      // cờ còn cần sau lệnh, và phần trong đó lệnh này không ghi
static u64 k24, NEXT, block_rip, block_code; static bool k24ok;
static Slot slot[MAXI * (4 + 2 * 6)]; static int nslot; static u32 *start; static Block *made_block; // thêm tối đa hai mốc mỗi lối phụ
// Những gì phải nhớ để cất khối ra đĩa
enum { NFIX = MAXI * 50 };
static bool caching, nosave; static CacheFix cfix[NFIX]; static CacheLink clink[MAXI * 6]; static CacheSpan cspan[64]; static u32 ncfix, nclink, ncspan;
static int src1 = -1, src1sz;                                                    // MOV d, src1 ngay trước đã được gộp: lệnh này đọc đích cũ của nó ở src1
// Vòng lặp tự quay về đầu khối: dịch thử một lượt để biết hằng số nào phải dựng lại mỗi vòng, rồi đặt sẵn vài cái vào thanh ghi trước vòng lặp
typedef struct { u64 v; int n; } Want;
static Want want[24]; static int nwant; static bool scout, used_bl;
static struct { u64 v; int reg; } pin[2]; static int npin; static bool k24pin;
static int loop_last;                                                    // nhánh cuối cùng quay về đầu khối: sau nó thì hết vòng lặp, hằng số đặt sẵn không còn dùng. -1: không có vòng
extern u32 jit_loop_words;
static u64 loop_code;                                                   // đầu vòng lặp, sau phần đặt sẵn. 0: không có
static bool vloose, vrun, vtouch;                                       // cpu.vecto. vrun: từ rào ghi gần nhất tới giờ chỉ có lượt ghi véc tơ. vtouch: lệnh đang dịch vừa đọc ghi véc tơ
static u32 vrk, vwk; static i64 vrd, vwd;                                // địa chỉ gốc và độ dời của lượt đọc, lượt ghi véc tơ đầu dãy. NOKEY: chưa có
#define NOKEY 0xffffffffu
static bool marks_on, marked_block;
static u8 policy[MAXI], order_now;
static bool vpend;                                                      // có lượt đọc véc tơ chưa được rào
static bool own;                                                        // lệnh này đã ghi cờ của chính nó
static u8 gap;                                                          // lệnh bị gộp kế tiếp để lại số bit trên bằng 0 từ đâu, như gz
static int skip;                                                       // số lệnh sau đã được gộp vào lệnh này
static u8 gz[16], gnew;                                                // gz[r] = 8 hoặc 16: mọi bit từ đó lên của thanh ghi khách r đang bằng 0. gnew: giá trị mới cho đích của lệnh này
static u16 used[MAXI]; static u32 UR;                                   // thanh ghi thường còn được đọc sau mỗi lệnh. Trước lệnh có thể vấp lỗi thì coi là còn cả
static u16 ulo[MAXI], uhi[MAXI]; static u32 UP, UQ;                     // sau mỗi lệnh, XMM nào còn có người đọc bit 32..63 (ulo) và 64..127 (uhi)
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
    lit[nlit++] = (Lit){ ep, { a, b }, q, 0 };
    w((q ? A_LDRQ_LIT : A_LDRX_LIT) | (u32)d);
}
static void wish(u64 v) {
    if (!scout || cur > loop_last) return;
    for (int k = 0; k < nwant; k++) if (want[k].v == v) { want[k].n++; return; }
    if (nwant < 24) want[nwant++] = (Want){ v, 1 };
}
static void mov_imm(int sz, int d, u64 v) {
    if (sz != 8) v = (u32)v;
    u32 e;
    for (int k = 0; k < npin; k++) if ((sz == 8 ? pin[k].v : (u32)pin[k].v) == v) { mov(sz, d, pin[k].reg); return; }
    if (!(v >> 32)) {
        u32 l = v & 0xffff, h = v >> 16;
        if (!h) w(A_MOVZ | l << 5 | d);
        else if (!l) w(A_MOVZ | 1u << 21 | h << 5 | d);
        else if (h == 0xffff) w(A_MOVN | (~l & 0xffff) << 5 | d);
        else if (l == 0xffff) w(A_MOVN | 1u << 21 | (~h & 0xffff) << 5 | d);
        else if (bitmask(v, 4, &e)) r2(A_ANDI | 1u << 29 | e, d, ZR);
        else { w(A_MOVZ | l << 5 | d); w(A_MOVK | 1u << 21 | h << 5 | d); wish(v); }
        return;
    }
    if (k24ok && addi(8, false, false, d, RK, (i64)(v - k24))) return;
    if (bitmask(v, 8, &e)) { r2(A_ANDI | SF(8) | 1u << 29 | e, d, ZR); return; }
    int nz = 0, nf = 0;
    for (int k = 0; k < 4; k++) { u32 h = v >> 16 * k & 0xffff; nz += h != 0; nf += h != 0xffff; }
    if (nz > 1 && nf > 1) wish(v);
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
static int konst(int sz, u64 v, int t) { // hằng số trong một thanh ghi: cái đã ghim, hoặc dựng vào t
    for (int k = 0; k < npin; k++) if ((sz == 8 ? pin[k].v : (u32)pin[k].v) == (sz == 8 ? v : (u32)v)) return pin[k].reg;
    mov_imm(sz, t, v);
    return t;
}
static void add_const(int sz, int d, int n, i64 v) { // không đụng cờ. d không được là x17 khi hằng số lớn
    if (sz == 4) v = (i32)v;
    if (!v) { mov(sz, d, n); return; }
    if (addi(sz, false, false, d, n, v)) return;
    i64 a = v < 0 ? -v : v;
    if (a > 0 && a < 1 << 24) { addi(sz, v < 0, false, d, n, a & ~4095ll); addi(sz, v < 0, false, d, d, a & 4095); return; }
    r3(A_ADD | SF(sz), d, n, konst(sz, (u64)v, TB));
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
    return (Ea){ n, konst(8, (u64)d, t), 0, 0, stk };
}
static Ea ea_const(u64 a, int lg) { // địa chỉ biết trước: giữ một mốc trong x24 cho cả khối
    if (k24ok && fits((i64)(a - k24), lg)) return (Ea){ RK, -1, 0, (int)(i64)(a - k24), false };
    wish(a);
    for (int k = 0; k < npin; k++) if (fits((i64)(a - pin[k].v), lg)) return (Ea){ pin[k].reg, -1, 0, (int)(i64)(a - pin[k].v), false };
    if (k24pin) { mov_imm(8, TA, a); return (Ea){ TA, -1, 0, 0, false }; }
    mov_imm(8, RK, a);
    k24 = a; k24ok = true;
    return (Ea){ RK, -1, 0, 0, false };
}
static bool private_at(const Insn *i);
static Ea ea(const Insn *i, int lg) {
    bool stk = private_at(i);
    i64 d = i->disp;
    int c = i->base == NOREG ? -1 : G(i->base), x = i->index == NOREG ? -1 : G(i->index);
    if (i->a32) {
        if (x >= 0) { r3s(A_ADD, TA, c < 0 ? ZR : c, x, LSL, i->scale); c = TA; }
        if (c < 0) d = i->a32 == 2 ? (u16)d : (u32)d;
        else if (i->a32 == 2) { add_const(4, TA, c, d); ubfx(TA, TA, 0, 16); c = TA; d = 0; }
        else if (wow_on && !i->seg) { // cộng số nhỏ thì khỏi cắt về 32 bit: chỉ khác ở 4 KB sát hai đầu của 4 GB, nơi luôn là trang cấm
            i64 l = d & 4095;
            if (d >= -256 && d < 4096 && fits(d, lg)) ;
            else if (d > -(1 << 24) && d < 1 << 24 && fits(l, lg)) { addi(4, false, false, TA, c, d - l); c = TA; d = l; }
            else { add_const(4, TA, c, d); c = TA; d = 0; }
        } else { add_const(4, TA, c, d); c = TA; d = 0; }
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
static void mark(void) { // lệnh này có thể vấp trang cấm: ghi lại lúc này cờ cũ đang nằm ở đâu
    u8 n = (u8)(canon ? N_NONE : nat);
    if (!own && nslot && slot[nslot - 1].nat != n && nslot < MAXI * 4) { slot[nslot] = slot[nslot - 1]; slot[nslot].host = (u16)(ep - start); slot[nslot].len = 0; slot[nslot++].nat = n; }
}
static void mem(int v, u32 opc, int lg, int t, Ea e) { // opc: 0 cất, 1 nạp, 2 nạp mở dấu tới 64 bit, 3 tới 32 bit
    if (e.n != RCPU) mark();
    u32 x = (lg < 4 ? (u32)lg << 30 : 0) | (u32)v << 26 | (lg == 4 ? opc | 2 : opc) << 22 | (u32)t | (u32)e.n << 5;
    if (e.m >= 0) w(A_LDST_R | x | (u32)e.m << 16 | (u32)e.sh << 12);
    else if (e.off >= 0 && !(e.off & ((1 << lg) - 1)) && e.off >> lg < 4096) w(A_LDST_U | x | (u32)(e.off >> lg) << 10);
    else w(A_LDST_S | x | ((u32)e.off & 0x1ff) << 12);
}
static u32 ordered_load(u32 opc, int lg, int t, int n, int off) { return 0x19000000u | (u32)lg << 30 | opc << 22 | ((u32)off & 0x1ff) << 12 | (u32)n << 5 | (u32)t; } // LDAPUR*, opc 0 là STLUR
static void one_reg(int lg, bool small) { // đưa E về dạng [thanh ghi], hoặc [thanh ghi + số nhỏ] nếu máy có LRCPC2
    if (E.m >= 0) { r3s(A_ADD | SF(8), TA, E.n, E.m, LSL, E.sh ? lg : 0); E = (Ea){ TA, -1, 0, 0, false }; }
    else if (E.off && !(small && rcpc2 && E.off >= low_off && E.off < 256)) { add_const(8, TA, E.n, E.off); E = (Ea){ TA, -1, 0, 0, false }; }
}
static bool odd_place(void);                                            // chỗ này đã từng đọc lệch qua mốc 16 byte
static bool plain_access(void) {
    if (order_now != MARK_PLAIN) return false;
    if (!scout && tso && !E.stk) opt_count(OPT_CPU_MARK, 0);
    return true;
}
static void ldx(u32 opc, int lg, int t) {
    if (plain_access() || !tso || E.stk) { mem(0, opc, lg, t, E); return; }
    if (tso_mode == TSO_DMB || odd_place()) { mem(0, opc, lg, t, E); w(A_DMB_ISHLD); return; }
    const bool near_ = rcpc2 && tso_mode != TSO_STLR;                       // nhân lớn của Arm (đo trên X4, X925): LDAPUR sau STLR phải đợi 16 chu kỳ, LDAPR thì không
    one_reg(lg, near_); mark();
    if (near_) { w(ordered_load(opc, lg, t, E.n, E.off)); return; }
    w(0x38bfc000u | (u32)lg << 30 | (u32)E.n << 5 | (u32)t);                // LDAPR
    if (opc > 1) bf(A_SBFM, opc == 2 ? 8 : 4, t, t, 0, (8 << lg) - 1);
}
static void ld(int lg, int t) { ldx(1, lg, t); }
static void st(int lg, int t) {
    if (plain_access()) { mem(0, 0, lg, t, E); return; }
    if (tso && !E.stk && tso_mode == TSO_STLR && !odd_place()) {
        one_reg(lg, true); mark();
        w(rcpc2 ? ordered_load(0, lg, t, E.n, E.off) : 0x089ffc00u | (u32)lg << 30 | (u32)E.n << 5 | (u32)t);
        vrun = false;
        return;
    }
    if (tso && !E.stk) w(order_now ? A_DMB_ISH : A_DMB_ISHST);
    vrun = false;
    mem(0, 0, lg, t, E);
}
static u32 ordered_vec(bool load, int lg, int t, int n, int off) { return 0x1d000800u | (lg < 4 ? (u32)lg << 30 : 1u << 23) | (u32)load << 22 | ((u32)off & 0x1ff) << 12 | (u32)n << 5 | (u32)t; } // LDAPUR, STLUR của thanh ghi véc tơ
static bool vec_acq(void) { return order_now != MARK_PLAIN && rcpc3 && tso && !E.stk && tso_mode != TSO_DMB && !odd_place(); }
static void vld(int lg, int t) {
    if (plain_access()) { mem(1, 1, lg, t, E); return; }
    vtouch = true;
    if (vec_acq()) { one_reg(lg, true); mark(); w(ordered_vec(true, lg, t, E.n, E.off)); return; }
    if (tso && !E.stk && lg < 4 && tso_mode != TSO_DMB && !odd_place()) { ldx(1, lg, 0); r2(lg == 3 ? A_FMOV_DX : A_FMOV_SW, t, 0); return; }
    mem(1, 1, lg, t, E);
    if (tso && !E.stk) { if (strict || order_now) w(A_DMB_ISHLD); else vpend = true; }
}
static void vst_rail(void) { // rào trước một lượt ghi véc tơ. Lượt ghi thường luôn tự rào trước nó, nên chỉ cần rào ở lượt véc tơ đầu của mỗi dãy
    if (plain_access()) return;
    if (tso && !E.stk && (order_now || !(vloose && vrun))) w(order_now ? A_DMB_ISH : A_DMB_ISHST);
    if (!E.stk) vrun = true;
    vtouch = true;
}
static void vst(int lg, int t) {
    if (vec_acq()) { one_reg(lg, true); mark(); w(ordered_vec(false, lg, t, E.n, E.off)); vrun = false; vtouch = true; return; } // lượt ghi thường ngay sau vẫn phải tự rào
    vst_rail(); mem(1, 0, lg, t, E); }
static void cpu_ld(int lg, int t, size_t o) { mem(0, 1, lg, t, (Ea){ RCPU, -1, 0, (int)o, true }); }
static void cpu_st(int lg, int t, size_t o) { mem(0, 0, lg, t, (Ea){ RCPU, -1, 0, (int)o, true }); }

// ---- cờ ----
static const u8 cc_use[16] = { LV, LV, LC, LC, LZ, LZ, LC | LZ, LC | LZ, LN, LN, LP, LP, LN | LV, LN | LV, LZ | LN | LV, LZ | LN | LV };
static bool x87_flags(const Insn *i) { return i->modrm >= 0xc0 && (i->esc == 0xda || i->esc == 0xdb || i->esc == 0xdf); }
static u8 flag_use(const Insn *i) {
    switch (i->op) {
    case O_ADC: case O_SBB: case O_RCL: case O_RCR: case O_CMC: case O_ADCX: return LC;
    case O_ADOX: case O_INTO: return LV;
    case O_BCD: return LC;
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
    case O_CMPXCHG: case O_XADD: case O_V_COMISS: case O_V_COMISD: case O_V_PTEST: case O_POPF: case O_V_TESTPS: case O_V_TESTPD:
    case O_ANDN: case O_BEXTR: case O_BLSI: case O_BLSMSK: case O_BLSR: case O_BZHI: case O_RDRAND: case O_RDSEED:
    case O_V_PCMPESTRM: case O_V_PCMPESTRI: case O_V_PCMPISTRM: case O_V_PCMPISTRI: return LALL;
    case O_INC: case O_DEC: return LALL & ~LC;
    case O_BT: case O_BTS: case O_BTR: case O_BTC: return LALL & ~LZ;
    case O_SAHF: return LALL & ~LV;
    case O_CLC: case O_STC: case O_CMC: case O_ADCX: return LC;
    case O_ADOX: return LV;
    case O_CMPXCHG16: case O_LAR: return LZ;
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
static void made(int kind) { nat = kind; canon = false; own = true; }
static void set_pf(int r) { if (LO & LP && r != RPF) mov(4, RPF, r); }
static void put_cf(int r) { bfi(4, RNZ, r, 29, 1); own = true; }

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
static u32 where(const void *p) { return (u32)((const u8 *)p - space); }
static u32 *word(u32 o) { return (u32 *)(space + o); }
static u32 bucket(u64 rip) { return (rip ^ rip >> 16) & (HASH - 1); }
static u32 pool(void *array, u32 *n, u32 *cap, u32 *spare, size_t size) { // lấy một ô trong mảng tự lớn; 0: hết bộ nhớ. Ô trống nối nhau bằng u32 ở byte 12
    u8 *p; memcpy(&p, array, sizeof p);
    if (*spare) { u32 k = *spare; memcpy(spare, p + k * size + 12, 4); return k; }
    if (*n == *cap) {
        u32 c = opt_on(OPT_RAM_POOL) ? ram_pool_next(*cap, size) : (*cap ? *cap * 2 : 4096);
        if (!c) return 0;
        if (!(p = realloc(p, c * size))) return 0;
        memcpy(array, &p, sizeof p); *cap = c; ram_pool_update(); if (!*n) *n = 1;
    }
    return (*n)++;
}
static void link_free(u32 k) { memcpy((u8 *)&links[k] + 12, &freelink, 4); freelink = k; }
static u32 *link_head(const Link *l) { return l->to ? &((Block *)word(l->to))->in : &waiting[bucket(l->rip)]; }
static void link_list(u32 k) { Link *l = &links[k]; u32 *h = link_head(l); l->prev = 0; l->next = *h; if (*h) links[*h].prev = k; *h = k; }
static void link_unlist(u32 k) { Link *l = &links[k]; if (l->prev) links[l->prev].next = l->next; else *link_head(l) = l->next; if (l->next) links[l->next].prev = l->prev; }
static void patch(u32 *site, u64 to, bool fresh) { set_at(site, to); if (!fresh) clear_cache((u64)site + rx, 4); }
// Vá lệnh nhảy trong mã có thể đang chạy ở luồng khác: chỉ đổi đích, không đổi loại hay điều kiện, nên luồng kia thấy đích cũ hoặc đích mới
static void link_tie(u32 k, Block *b, bool fresh) {
    Link *l = &links[k];
    u64 to = (u64)b->code - 8 * l->loop;
    l->to = where(b); link_list(k);
    patch(word(l->at), to, fresh);
    if ((l->hot = l->site && reach(word(l->site), rx, to))) patch(word(l->site), to, fresh);
}
static void link_wait(u32 k, bool back) { // đứng chờ khối đích; back: vừa bị gỡ, trả lệnh nhảy về lối phụ
    Link *l = &links[k];
    if (back) { patch(word(l->at), (u64)word(l->at) + 4 + rx, false); if (l->hot) patch(word(l->site), (u64)word(l->at) + rx, false); }
    l->to = 0; l->hot = false; link_list(k);
}
static void link_new(u64 rip, u32 *at_, u32 *site, bool loop) {
    int prev = jtime_switch(JT_LINK);
    u32 k = pool(&links, &nlinks, &caplinks, &freelink, sizeof *links);
    if (!k) { jtime_switch(prev); return; }                             // không nối được thì tra bảng mỗi lần
    links[k] = (Link){ .rip = rip, .at = where(at_), .site = site ? where(site) : 0, .from = where(made_block), .onext = made_block->out, .loop = loop };
    made_block->out = k;
    Block *b = find(rip);
    if (b && !b->ahead) link_tie(k, b, true); else link_wait(k, false);
    jtime_switch(prev);
}

static bool loop_ok(void);
// x là lệnh nhảy (có hoặc không điều kiện) chưa có đích. spill: ở đích cần cờ chuẩn mà ở đây chưa có
static void branch(u32 x, u64 rip, bool spill) {
    bool loop = rip <= at[cur] && in[cur].op != O_CALL;                 // nhảy ngược: vào khối đích bằng lối có dò dừng
    u32 *s = fwd(x);
    if (rip == block_rip && !spill && reach(s, rx, block_code - 8)) { u64 to = loop_code && loop_ok() ? loop_code : block_code - 8 * loop; set_at(s, to); jit_loop_words = (u32)((here() - to) / 4); return; } // không cần gỡ: vòng lặp nào cũng qua chỗ dò
    cold[ncold++] = (Cold){ .site = s, .rip = rip, .what = C_EXIT, .nat = spill ? nat : N_NONE, .loop = loop };
}
static void jump_cold(u32 x, u64 to) { cold[ncold++] = (Cold){ .site = fwd(x), .what = C_JUMP, .to = to }; }
enum { LOOK_SHIFT = 19 }; // tests/tra_map.py
static bool hash_look, dead_reg, sse_logic, iat_guess;
static bool edge_flags, zero_branch, pair_look;
static int joined_at;
static u32 look_slot(u64 rip) { return (hash_look ? rip ^ (rip >> LOOK_SHIFT) : rip) & (LOOK - 1); }
static void lookup_way(bool second) { // mã của rip trong x16 -> x17
    if (hash_look) r3s(A_EOR | SF(8), TB, TA, TA, LSR, LOOK_SHIFT);
    bf(A_UBFM, 4, TB, hash_look ? TB : TA, 0, LOOK_BITS - 1);
    if (second) logi(4, 2, TB, TB, LOOK / 2);
    w(A_LDST_R | 3u << 30 | 1u << 22 | 1u << 12 | TB << 16 | RLOOK << 5 | TB);
    w(A_LDST_S | 3u << 30 | 1u << 22 | (0x1f0u) << 12 | TB << 5);
    r3(A_SUBS | SF(8), ZR, 0, TA);
}
static void lookup(void) { lookup_way(false); }
static void indirect(void) { // tới rip trong x16. Cờ đã ở w26 hoặc không cần nữa
    if (in[cur].op == O_JMP) {                                          // vòng lặp khép bằng nhảy gián tiếp, như bảng rẽ của trình thông dịch
        cpu_ld(2, TB, offsetof(Cpu, poll));
        jump_cold(cbz(4, true, TB), st_exit);
    }
    lookup(); jump_cold(bcond(NE), st_look);
    r2(A_BR, 0, TB);
}
static void ret_host(void) { // rip trả về ở x16: so với đỉnh ngăn trả về
    if (!ret_guess) { lookup(); jump_cold(bcond(NE), st_look); r2(A_BR, 0, TB); return; }
    w(A_LDPX_POST | 2u << 15 | 30u << 10 | RAS << 5);
    r3(A_SUBS | SF(8), ZR, 0, TA);
    jump_cold(bcond(NE), st_miss);
    w(A_RET);
}
#define WORD (wow_on ? 4u : 8u)                                         // cỡ một ô ngăn xếp
static void push(int r);
static u32 *call_push(void) { // cất địa chỉ về lên ngăn xếp khách và ngăn trả về. Trả về chỗ ADR để nối tới ngay sau BL
    mov_imm(8, 0, NEXT); push(0);
    if (!ret_guess) return NULL;
    u32 *a = fwd(A_ADR | 1);
    w(A_STPX_PRE | 0x7eu << 15 | 1u << 10 | RAS << 5);
    return a;
}
static void hc_forget(void);
static void after_call(u32 *a) { set_at(a, here()); nat = N_NONE; canon = true; k24ok = false; hc_forget(); memset(gz, 0, sizeof gz); memset(vz, 0, sizeof vz); }
static void rec_ref(const Insn *i, u64 next) { rec[nrec++] = (Rec){ ep, *i, next - i->len, next }; w(A_ADR | 1); }
static void slow(u32 x) { // nhánh hiếm: x nhảy sang đoạn gọi execute() rồi về ngay sau lệnh này. Nối `back` bằng slow_done
    hc_forget();                                                        // đường đó phá v4..v6
    cold[ncold++] = (Cold){ .site = fwd(x), .what = C_SLOW, .i = &in[cur], .next = NEXT };
}
static void slow_done(int from) { for (int k = from; k < ncold; k++) if (cold[k].what == C_SLOW) cold[k].back = ep, cold[k].nat = nat; }
static void fix_note(const u32 *site, u32 to) { if (ncfix < NFIX) cfix[ncfix++] = (CacheFix){ (u32)((const u8 *)site - (const u8 *)start), to }; else nosave = too_many = true; }
static void cross(const u32 *site, u64 to) { // lệnh trỏ từ nửa này sang nửa kia của khối: phải tính lại khi hai nửa về chỗ
    const u32 *t = (const u32 *)(to - (u64)rx);
    if (t >= start && t <= ep && (site < hot_end) != (t < hot_end)) fix_note(site, FIX_IN | (u32)((const u8 *)t - (const u8 *)start));
}
static void tie(u32 *site, u64 to) { set_at(site, to); if (hot_end) cross(site, to); }
static u32 branch_to(u32 op, u64 to) {
    u64 o = to - (u64)space - (u64)rx;
    if ((caching || split) && o < STUBS && start) fix_note(ep, (u32)o);
    if (hot_end) cross(ep, to);
    return op | ((u32)((i64)(to - here()) >> 2) & 0x3ffffff);
}

static void settle(void) { if (vpend) w(A_DMB_ISHLD); vpend = false; }
static bool in_order(const Insn *i) { // lệnh phải đứng sau mọi lượt đọc véc tơ trước nó
    switch (i->op) {
    case O_JMP: case O_CALL: case O_RET: case O_JCC: case O_JRCXZ: case O_LOOP: case O_NATIVE: return true;
    case O_LEA: case O_NOP: case O_PUSH: case O_POP: return false;
    }
    if (i->dk != K_M && i->sk != K_M) return false;
    return !private_at(i);                                              // kể cả một lượt đọc véc tơ khác: x86 giữ thứ tự giữa hai lượt đó
}
static void hc_forget(void);
static void x_flush(void);
static void call_helper(const Insn *i, bool leave) {
    x_flush();
    settle(); hc_forget();
    if (flag_use(i) | TH) to_canon();
    used_bl = true;
    rec_ref(i, NEXT);
    w(branch_to(leave ? A_B : A_BL, leave ? st_helpx : st_help));
    nat = N_NONE; canon = true;
}
static u64 xslow_at;                                                    // bản chậm của khối: mỗi lệnh x87 gọi một hàm C
static void cold_slot(const Cold *c) {
    // Dùng mốc của nhánh gốc, kể cả khi đi qua cầu B của TBZ.
    int lo_ = 0, hi = nslot;
    while (lo_ + 1 < hi) {
        int mid = (lo_ + hi) / 2;
        if (slot[mid].host <= c->site - start) lo_ = mid; else hi = mid;
    }
    Slot s = c->what == C_POLL || c->what == C_XIN ? (Slot){0} : slot[lo_];
    s.host = (u16)(ep - start); s.len = 0;
    slot[nslot++] = s;
}
static void finish_cold(void) {
    for (int k = 0; k < ncold; k++) {
        Cold *c = &cold[k];
        if (split) cold_slot(c);
        tie(c->site, here());
        switch (c->what) {
        case C_JUMP: w(branch_to(A_B, c->to)); continue;
        case C_FULL: if (c->rip) lit_load(TA, c->rip, 0, false); w(branch_to(A_B, st_full)); continue;
        case C_POLL: lit_load(TA, c->rip, 0, false); w(branch_to(A_B, st_exit)); continue;
        case C_XZERO: { // số mũ kết quả là 0 hoặc lớn nhất: số 0 thật thì đi tiếp, còn lại để đường C làm
            u32 kind = (u32)(c->to >> 16), *ok = NULL, *ok2 = NULL;
            if (kind == 1) { r3s(A_ADD | SF(8), 1, ZR, 0, LSL, 1); ok = fwd(cbz(8, false, 1)); }                    // x0 là dữ liệu vừa đọc, hay kết quả cộng trừ
            else if (kind == 2) { // nhân: có thừa số bằng 0; căn, cắt về float: nguồn bằng 0
                r2(A_FMOV_XD, 1, (int)(c->to & 31)); r3s(A_ADD | SF(8), 1, ZR, 1, LSL, 1); ok = fwd(cbz(8, false, 1));
                r2(A_FMOV_XD, 1, (int)(c->to >> 8 & 31)); r3s(A_ADD | SF(8), 1, ZR, 1, LSL, 1); ok2 = fwd(cbz(8, false, 1));
            }
            u32 *no_ = fwd(A_B);
            if (ok) bind(ok);
            if (ok2) bind(ok2);
            if (kind == 1 || kind == 2) w(branch_to(A_B, (u64)c->back + rx));
            bind(no_);
        } // fall through
        case C_XOUT: // trả trạng thái x87 lúc trước lệnh này về Cpu, chạy lệnh bằng C rồi rời khối
            if (c->nat) canon_from(c->nat);
            mov_imm(4, 1, (u32)c->rip); cpu_st(2, 1, offsetof(Cpu, ftop)); mov_imm(4, 1, c->rip >> 32); cpu_st(2, 1, offsetof(Cpu, ftag));
            used_bl = true; rec_ref(c->i, c->next); w(branch_to(A_B, st_helpx));
            continue;
        case C_XIN: { // cùng ngăn xếp nhưng các ô còn ở dạng 80 bit: đổi sang double rồi vào lại khối
            static const Insn turn = { .op = O_X87, .esc = 0xff, .base = NOREG, .index = NOREG, .v = NOREG };
            logi(4, 2, 1, 1, 0x100); tie(fwd(cbz(4, true, 1)), xslow_at);
            used_bl = true; rec_ref(&turn, c->rip); w(branch_to(A_B, st_helpx));
            continue;
        }
        case C_DMB: w(A_DMB_ISH); w(branch_to(A_B, (u64)c->back + rx)); continue;
        case C_SLOW:
            used_bl = true;
            rec_ref(c->i, c->next); w(branch_to(A_BL, st_help));
            if (c->nat == N_SUB) { logi(4, 2, 0, RNZ, FC); w(A_MSR_NZCV); } else if (c->nat) w(A_MSR_NZCV | RNZ); // về đúng trạng thái NZCV của đường chính
            w(branch_to(A_B, (u64)c->back + rx));
            continue;
        }
        if (c->nat) canon_from(c->nat);
        u32 *b = fwd(A_B | 1);                                          // chỗ vá: khi chưa có đích thì nhảy sang lệnh kế
        // Chỉ dựng cờ khi cạnh chưa nối hoặc đã bị gỡ, trước khi st_look có thể trả về C.
        if (c->recover >= CPU_X15_OR32) {
            int r = G(c->recover & 15);
            r3(A_ANDS | SF(c->recover >= CPU_X15_OR64 ? 8 : 4), ZR, r, r);
            canon_from(N_LOGIC);
            mov(4, RPF, r);
        } else if (c->recover) canon_from(c->recover);
        lit_load(TA, c->rip, 0, false); lit[nlit - 1].cell = c->cell;    // đích đoán theo bảng nhập đổi theo từng lần chạy
        w(branch_to(A_B, st_look));
        if (!split) link_new(c->rip, b, c->nat ? NULL : c->site, c->loop);
        if (nclink < MAXI * 6) clink[nclink++] = (CacheLink){ c->rip, (u32)((u8 *)b - (u8 *)start), c->nat ? 0 : (u32)((u8 *)c->site - (u8 *)start), c->loop, 0, c->cell }; else nosave = too_many = true;
    }
}
static void finish_data(void) {
    for (int q = 1; q >= 0; q--) {
        for (int k = 0; k < nlit; k++) {
            if (lit[k].q != q) continue;
            int j = 0;
            while (j < k && (lit[j].q != q || lit[j].v[0] != lit[k].v[0] || lit[j].v[1] != lit[k].v[1] || lit[j].cell != lit[k].cell)) j++;
            if (j < k) { tie(lit[k].site, (u64)lit[j].site + (u64)rx + (u64)((i64)((i32)(*lit[j].site << 8) >> 13) * 4)); continue; }
            while (here() & (q ? 15 : 7)) w(0);
            tie(lit[k].site, here());
            if (lit[k].cell) {
                u32 j = 0; while (j < nclink && clink[j].cell != lit[k].cell) j++;
                if (j < nclink) fix_note(ep, FIX_CELL | j); else nosave = true;
            }
            memcpy(ep, lit[k].v, q ? 16 : 8); ep += q ? 4 : 2;
        }
    }
    while (here() & 7) w(0);
    for (int k = 0; k < nrec; k++) {
        tie(rec[k].site, here());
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
    if (i->sk == K_I) return konst(i->size, i->imm, t);
    return get(i->sk, i->s, i->size, t);
}
static int dst(const Insn *i, int t) { return src1 >= 0 ? G(src1) : get(i->dk, i->d, i->size, t); }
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
                if (b < 0) b = konst(sz, (u64)v, 1);
                r3((sub ? fl ? A_SUBS : A_SUB : fl ? A_ADDS : A_ADD) | SF(sz), d, a, b);
            }
            if (fl) made(sub ? N_SUB : N_ADD);
        } else {
            int opc = op == O_OR ? 1 : op == O_XOR ? 2 : fl ? 3 : 0;
            static const u32 ops[4] = { A_AND, A_ORR, A_EOR, A_ANDS };
            if (d == ZR && opc != 3) d = 2;
            if (b >= 0 || !logi(sz, opc, d, a, (u64)v)) {
                if (b < 0) b = konst(sz, (u64)v, 1);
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

static bool pure(const Insn *i, u32 *rd, u32 *wr);
static bool zero_edge(const Insn *i);
static void alu(const Insn *i) {
    int op = i->op == O_TEST ? O_AND : i->op, sz = i->size;
    bool keep = i->op != O_CMP && i->op != O_TEST, same = i->dk == i->sk && i->d == i->s && i->dk != K_M;
    if (has_mem(i)) E = ea(i, LG(sz));
    if (op == O_XOR && same && i->dk == K_R && sz >= 4) {
        if (!LO) for (int k = cur + 1; k < n_in && k < cur + 6; k++) {         // XOR r, r; so sánh; SETcc r: SETcc ghi cả thanh ghi nên số 0 này không ai đọc
            u32 rd, wr;
            if (in[k].op == O_SETCC && in[k].dk == K_R && in[k].d == i->d) { gnew = 8; return; }
            if (!pure(&in[k], &rd, &wr) || (rd | wr) >> i->d & 1) break;
        }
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
        if (zero && (z || s)) { nat = z ? N_REG : N_BIT; canon = false; freg = a; fsz = sz == 8 ? 8 : 4; fbit = sz * 8 - 1; fflip = false; return; }
        u64 v = sz == 8 ? i->imm : i->imm & ((1ull << sz * 8) - 1);
        if (i->op == O_TEST && i->sk == K_I && v && !(v & (v - 1)) && cc >> 1 == 2) { nat = N_BIT; canon = false; freg = a; fbit = __builtin_ctzll(v); fflip = true; return; }
        // tbz nhảy khi bit bằng 0, tức ZF = 1: đảo điều kiện để dùng chung cách hiểu "bit bằng 1 thì nhảy" với S
    }
    if (op == O_AND && keep && !LO && i->sk == K_I && i->imm == 1 && sz >= 4 && i->dk == K_R && cur + 1 < n_in && !lo[cur + 1]) { // AND r, 1 rồi NEG r: 0 hoặc -1
        const Insn *n = i + 1;
        if (n->op == O_NEG && n->dk == K_R && n->d == i->d && n->size == sz) { bf(A_SBFM, sz, G(i->d), a, 0, 0); skip = 1; return; }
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
    if (zero_branch && (op == O_OR || op == O_XOR) && zero_edge(i)) {
        r3((op == O_OR ? A_ORR : A_EOR) | SF(sz), d, a, b);
        freg = d; fsz = sz; nat = N_REG; canon = false;
        return;
    }
    int sh = arith(op, sz, d, a, b, (i64)i->imm);
    if (keep && d == 2 && sh >= 0) put_sh(i, d, sh);                           // sh < 0: AND với chính nó, đích không đổi
    if (keep && op == O_AND && i->sk == K_I && sz >= 4 && i->imm < 256) gnew = 8;
}

// Đưa CF vào cờ C của ARM. inv: cần C = !CF (cho SBC)
static void load_carry(bool inv) {
    if (!inv && (nat == N_ADD || nat == N_LOGIC)) return;
    if (inv && nat == N_SUB) return;
    to_canon();
    if (inv) { logi(4, 2, 3, RNZ, FC); w(A_MSR_NZCV | 3); nat = N_SUB; } else { w(A_MSR_NZCV | RNZ); nat = N_ADD; }
}
static bool direct;                                                     // công tắc cpu.goc
static bool adc(const Insn *i) {
    int sz = i->size;
    if (i->lock || (sz < 4 && !direct)) return false;
    if (has_mem(i)) E = ea(i, LG(sz));
    int a = dst(i, 0), b = src(i, 1), d = i->dk == K_R ? G(i->d) : 2;
    bool sub = i->op == O_SBB;
    load_carry(sub);
    if (sz < 4) { // tính hai lần: một lần lấy kết quả, một lần dời lên đỉnh thanh ghi để lấy cờ
        int n = sz * 8;
        if (LO) { bf(A_UBFM, 4, 2, a, n, n - 1); bf(A_UBFM, 4, 3, b, n, n - 1); if (!sub) logi(4, 1, 3, 3, (1u << (32 - n)) - 1); } // cộng: lấp đầy 1 cho nhớ chạy qua
        r3(sub ? A_SBC : A_ADC, 0, a, b); put(i, 0);
        if (!LO) return true;
        r3(sub ? A_SBCS : A_ADCS, 2, 2, 3); made(sub ? N_SUB : N_ADD); set_pf(0);
        if (LO & LZ) { to_canon(); nat = N_NONE; r3s(A_ADDS, ZR, ZR, 0, LSL, 32 - n); cset(3, EQ); bfi(4, RNZ, 3, 30, 1); } // phần thấp có thể còn 1
        return true;
    }
    if (d == 2) { // ghi trước rồi mới đặt cờ: lượt ghi vấp trang cấm thì CF cũ phải còn để chạy lại
        r3((sub ? A_SBC : A_ADC) | SF(sz), 2, a, b); put(i, 2);
        if (LO) { r3((sub ? A_SBCS : A_ADCS) | SF(sz), LO & LP ? RPF : ZR, a, b); made(sub ? N_SUB : N_ADD); }
        return true;
    }
    r3((sub ? LO ? A_SBCS : A_SBC : LO ? A_ADCS : A_ADC) | SF(sz), d, a, b);
    if (LO) made(sub ? N_SUB : N_ADD);
    set_pf(d);
    return true;
}
static void incdec(const Insn *i, int a) { // phần tính của INC, DEC: giữ nguyên CF. a: giá trị cũ, kết quả ghi vào đích
    int sz = i->size, d = sz >= 4 && i->dk == K_R ? G(i->d) : 2, op = i->op == O_INC ? O_ADD : O_SUB;
    if (LO & LC) to_canon();
    if (LO & LC && i->dk == K_M && !i->lock) { // CF cũ phải còn nguyên tới khi ghi xong
        addi(4 + (sz == 8 ? 4 : 0), op == O_SUB, false, 2, a, 1); put(i, 2);
    }
    int sh = arith(op, sz, d, a, -1, 1);
    if (LO & LC) { ubfx(3, RNZ, 29, 1); w(A_MRS_NZCV | RNZ); put_cf(3); canon = true; nat = N_NONE; }
    if (d == 2 && !i->lock && !(LO & LC && i->dk == K_M)) put_sh(i, d, sh);
}

// x2, x3 là tạm. Không đổi NZCV, không dùng phép cộng nguyên tử chung.
static void count_lock(int k) {
    u32 op = A_LDST_U | 3u << 30;
    w(op | 1u << 22 | (LOCK_SLOT / 8) << 10 | ZR << 5 | 3);
    w(op | 1u << 22 | (u32)k << 10 | 3u << 5 | 2);
    addi(8, false, false, 2, 2, 1);
    w(op | (u32)k << 10 | 3u << 5 | 2);
}
// Chỉ nhận một ô và PAUSE, trước khi bung vòng làm đảo điều kiện nhảy.
static int spin_index;
static int spin_body(void) {
    int m = -1;
    for (int k = 0; k < n_in - 1; k++) {
        const Insn *i = &in[k];
        if (i->op == O_NOP && i->rep == 2 && i->len == 2) continue;
        if (m >= 0 || i->dk != K_M || (i->size != 4 && i->size != 8)) return -1;
        int cc = in[n_in-1].cond;
        if (i->lock) {
            if (!((i->op == O_BTS && i->sk == K_I && cc == 2) ||
                  (i->op == O_CMPXCHG && cc == 5))) return -1;
        } else if ((i->op != O_CMP && i->op != O_TEST) || i->sk != K_I || (cc != 4 && cc != 5)) return -1;
        m = k;
    }
    return m;
}
// Không thay RMW bằng đọc. Hết ngân sách hoặc có poll thì chạy lệnh gốc ngay.
static void spin_probe(const Insn *i, int p) {
    if (cur != spin_index) return;
    u32 *out[10];
    int n = 0;
    bool read_only = !i->lock;
    if (read_only || !lse) {
        ubfx(3, p, 0, LG(i->size));
        out[n++] = fwd(cbz(4, true, 3));
        if (read_only) mov_imm(i->size, 1, i->imm);
    }
    mark(); // LDAR có thể chạm trang cấm trước lệnh gốc.
    for (int j = 0; j < 4; j++) {
        r2(i->size == 4 ? 0x88dffc00u : 0xc8dffc00u, 3, p); // LDAR
        if (i->op == O_BTS) out[n++] = fwd(tbz(false, 3, (int)i->imm & (i->size * 8 - 1)));
        else {
            r3((i->op == O_TEST ? A_AND : A_EOR) | SF(i->size), 3, 3, read_only ? 1 : G(RAX));
            out[n++] = fwd(cbz(i->size, read_only && in[n_in-1].cond == 4, 3));
        }
        cpu_ld(2, 3, offsetof(Cpu, poll));
        out[n++] = fwd(cbz(4, true, 3));
        for (int t = 0; t < (1 << j); t++) w(0xd503203f); // YIELD, WFE có thể ngủ vô hạn
    }
    while (n) bind(out[--n]);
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
        if (lse) { // CASAL so hụt thì không ghi, nên không còn là rào đầy đủ như LOCK CMPXCHG
            if (sz < 4) { r3s(A_EOR, 3, 0, acc, LSL, 0); logi(4, 0, 3, 3, (1u << sz * 8) - 1); }
            cold[ncold++] = (Cold){ .site = fwd(sz < 4 ? cbz(4, true, 3) : bcond(NE)), .what = C_DMB };
            cold[ncold - 1].back = ep;
        }
        if (jit_detail && i->lock) {
            if (sz < 4) { r3(A_EOR, 3, acc, 1); ubfx(3, 3, 0, sz * 8); }
            u32 *ok = fwd(sz < 4 ? cbz(4, false, 3) : bcond(EQ));
            count_lock(FL_RMW);
            bind(ok);
        }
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
    spin_probe(i, p);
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
    if (kind == LSR && sz >= 4 && i->dk == K_R && !LO && cur + 1 < n_in) { // rồi lấy vài bit thấp: một UBFX
        const Insn *n = i + 1; int keep = 0;
        if (n->op == O_MOVZX && n->sk == K_R && n->s == i->d && n->d == i->d && n->size >= 4) keep = 8 * n->msize;
        if (n->op == O_AND && n->dk == K_R && n->d == i->d && n->sk == K_I && n->size >= 4 && n->size <= sz && !lo[cur + 1] && n->imm && !(n->imm & (n->imm + 1)) && n->imm < 1ull << 31) keep = __builtin_popcountll(n->imm);
        if (keep) { ubfx(d, a, c, keep < bits - c ? keep : bits - c); gap = keep <= 8 ? 8 : keep <= 16 ? 16 : 0; skip = 1; return true; }
    }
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
        int a = op == O_IMUL2 ? src1 >= 0 ? G(src1) : G(i->d) : konst(sz, i->imm, 1), b = get(i->sk, i->s, sz, 0), d = G(i->d);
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
        r3(sg ? A_SMULL : A_UMULL, 2, A, s); if (UR & 1) mov(4, A, 2);
        if (UR >> RDX & 1) shi(8, LSR, D, 2, 32);
        if (LO) { r3(A_SUBS | SF(8) | 1u << 21 | (sg ? 6u : 2u) << 13, ZR, 2, 2); mul_flags(); }
    } else {
        bool lo_ = UR & 1 || LO;                                             // phép chia cho hằng số chỉ cần nửa cao
        if (lo_) r3(A_MADD | SF(8) | ZR << 10, 2, A, s);
        r3(sg ? A_SMULH : A_UMULH, D, A, s);
        if (lo_) mov(8, A, 2);
        if (LO) { if (sg) r3s(A_SUBS | SF(8), ZR, D, A, ASR, 63); else r3(A_ANDS | SF(8), ZR, D, D); mul_flags(); }
    }
    return true;
}
static u32 gpr_writes(const Insn *i);
static int rdx_known(int sz) { // trước DIV: 1 nếu chắc chắn RDX = 0 (XOR edx, edx), 2 nếu RDX là dấu của RAX (CDQ, CQO), 0 là không biết
    bool rax = false;                                                   // RAX có bị ghi từ chỗ đó tới đây không
    for (int k = cur - 1; k >= 0 && k > cur - 12; k--) {
        const Insn *p = &in[k];
        if (gpr_writes(p) >> RDX & 1 || p->op == O_CWD) {
            if (p->op == O_XOR && p->dk == K_R && p->sk == K_R && p->d == RDX && p->s == RDX && p->size >= 4) return 1;
            if (p->op == O_MOV && p->dk == K_R && p->d == RDX && p->sk == K_I && !p->imm && p->size >= 4) return 1;
            return p->op == O_CWD && p->size == sz && !rax ? 2 : 0;
        }
        rax |= gpr_writes(p) & 1;
    }
    return 0;
}
static bool divs(const Insn *i) {
    int sz = i->size, A = G(RAX), D = G(RDX);
    if (sz < 4) return false;
    int known = i->dk == K_R && (i->d == RDX) ? 0 : rdx_known(sz);
    if (known == (i->op == O_IDIV ? 2 : 1)) { // số bị chia vừa một thanh ghi: không cần nửa cao, và thương không thể tràn trừ số nhỏ nhất chia -1
        clobber(); canon = true;
        int from = ncold;
        if (has_mem(i)) E = ea(i, LG(sz));
        int s = dst(i, 0);
        slow(cbz(sz, false, s));
        if (i->op == O_IDIV) { addi(sz, false, true, ZR, s, 1); slow(bcond(EQ)); }
        r3((i->op == O_IDIV ? A_SDIV : A_UDIV) | SF(sz), 2, A, s);
        if (UR >> RDX & 1) r3(A_MSUB | SF(sz) | (u32)A << 10, D, 2, s);
        mov(sz, A, 2);
        slow_done(from);
        return true;
    }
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
// BT, BTS, BTR, BTC trên bộ nhớ khi có LOCK, hoặc khi chỉ số bit nằm trong thanh ghi: chỉ số có dấu và trỏ được ra ngoài ô
static bool bit_mem(const Insn *i) {
    int sz = i->size, lg = LG(sz), op = i->op, from = ncold, c = (int)i->imm & (sz * 8 - 1); bool reg = i->sk == K_R;
    if (sz < 4 || i->dk != K_M || (i->lock && !lse) || (reg && i->a32)) return false;
    if (TH) to_canon();
    E = ea(i, 0); int at_ = ea_reg(E);
    if (reg) {
        shi(sz, ASR, 3, G(i->s), lg + 3);
        if (sz == 8) r3s(A_ADD | SF(8), TA, at_, 3, LSL, 3); else r3(A_ADD | SF(8) | 1u << 21 | 6u << 13 | 2u << 10, TA, at_, 3); // add x16, at, w3, sxtw #2
        at_ = TA;
    }
    if (op != O_BT) { if (reg) { mov_imm(4, 1, 1); r3(A_LSLV | SF(sz), 1, 1, G(i->s)); } else mov_imm(sz, 1, 1ull << c); }
    if (i->lock) {
        ubfx(3, at_, 0, lg); slow(cbz(4, true, 3));                      // lệch hàng: để execute() lo
        spin_probe(i, at_);
        r3((op == O_BTS ? A_LDSETAL : op == O_BTR ? A_LDCLRAL : A_LDEORAL) | (u32)lg << 30, 0, at_, 1);
        if (jit_detail && op == O_BTS) {
            if (reg) r3(A_AND | SF(sz), 3, 0, 1);
            u32 *ok = fwd(reg ? cbz(sz, false, 3) : tbz(false, 0, c));
            count_lock(FL_RMW);
            bind(ok);
        }
    } else {
        E = (Ea){ at_, -1, 0, 0, false }; ld(lg, 0);
        if (op != O_BT) { r3((op == O_BTS ? A_ORR : op == O_BTR ? A_BIC : A_EOR) | SF(sz), 2, 0, 1); st(lg, 2); }
    }
    if (LO) {
        if (reg) r3(A_LSRV | SF(sz), 3, 0, G(i->s)); else ubfx(3, 0, c, 1);
        if (TH) put_cf(3); else bf(A_UBFM, 4, RNZ, 3, 3, 0);
        canon = true; nat = N_NONE;
    }
    slow_done(from);
    return true;
}
static bool bits(const Insn *i) {
    int sz = i->size, op = i->op;
    switch (op) {
    case O_BT: case O_BTS: case O_BTR: case O_BTC: {
        if (i->lock || (i->dk == K_M && i->sk != K_I)) return (direct || cur == spin_index) && bit_mem(i);
        if (sz < 4 && (op != O_BT || i->sk != K_I)) return false;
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
        if (has_mem(i)) E = ea(i, LG(sz));
        int s = get(i->sk, i->s, sz, 0), d = sz == 2 ? 2 : G(i->d);
        if (sz == 2) {
            // TZCNT dừng ở bit 16 kể cả khi nửa trên còn rác. LZCNT trừ 16 số 0 đã thêm.
            if (op == O_TZCNT) logi(4, 1, 1, s, 1u << 16);
            else ubfx(1, s, 0, 16);
            s = 1;
        }
        if (op == O_TZCNT) { r2(A_RBIT | SF(sz), 1, s); s = 1; }
        r2(A_CLZ | SF(sz), d, s);
        if (sz == 2) {
            if (op == O_LZCNT) addi(4, true, false, d, d, 16);
            put(i, d);
        }
        if (LO) {
            // CF khi đếm đủ độ rộng (nguồn bằng 0). Các trường hợp khác cộng 0 để lấy ZF và xoá CF.
            if (LO & LC) {
                addi(4, true, true, ZR, d, sz * 8);
                r2(A_CCMNI | NE << 12, 2, d); // ccmn Wd, #0, #2, ne
            } else r3(A_ANDS, ZR, d, d);
            made(N_ADD);
            if (LO & LP) mov_imm(4, RPF, 1);
        }
        return true;
    }
    case O_POPCNT: {
        if (has_mem(i)) E = ea(i, LG(sz));
        int s = get(i->sk, i->s, sz, 0), d = sz < 4 ? 2 : G(i->d);
        if (sz < 4) { ubfx(2, s, 0, 16); s = 2; }
        r2(sz == 8 ? A_FMOV_DX : A_FMOV_SW, 0, s); r2(A_VCNT, 0, 0); r2(A_VADDV, 0, 0); r2(A_FMOV_WS, d, 0);
        if (sz < 4) put(i, d);
        if (LO) { r3(A_ANDS, ZR, d, d); made(N_LOGIC); if (LO & LP) mov_imm(4, RPF, 1); }
        return true;
    }
    }
    return false;
}

// REP MOVS, REP STOS đi tới: đoạn chung chép 32 byte một lượt và giữ RSI, RDI, RCX đúng tiến độ, nên vấp lỗi giữa chừng vẫn chạy tiếp được
static u64 st_string[2][4], st_strings_end;
static bool string(const Insn *i) {
    if (!idiom || !i->rep || (i->a32 && !(wow_on && i->a32 == 1)) || i->seg) return false;
    if (TH) to_canon();
    int from = ncold; bool movs = i->op == O_MOVS;
    cpu_ld(2, 0, offsetof(Cpu, df)); slow(cbz(4, true, 0));
    if (movs) { r3(A_SUB | SF(8), 0, G(RDI), G(RSI)); shi(8, LSR, 0, 0, 5); slow(cbz(8, false, 0)); } // đích đi trước nguồn dưới 32 byte là cách lặp mẫu: phải chép từng phần tử
    used_bl = true; settle();
    w(branch_to(A_BL, st_string[!movs][LG(i->size)]));
    nat = N_NONE; canon = true;
    slow_done(from);
    return true;
}
static void push(int r) { // r khác RSP
    w(A_LDST_PRE | (wow_on ? 2u : 3u) << 30 | (wow_on ? 0x1fcu : 0x1f8u) << 12 | (u32)G(RSP) << 5 | (u32)r);
}
static void pop(int r) { w(A_LDST_POST | (wow_on ? 2u : 3u) << 30 | 1u << 22 | WORD << 12 | (u32)G(RSP) << 5 | (u32)r); }
static bool pair(int op) { // lệnh kế cũng là PUSH hay POP một thanh ghi thường
    const Insn *a = &in[cur], *b = a + 1;
    return cur + 1 < n_in && b->op == op && b->dk == K_R && b->size == WORD && a->d != RSP && b->d != RSP && a->d != b->d;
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
    int first_exit = ncold;
    u8 recover = cur == joined_at && !LO && !canon ? (u8)nat : N_NONE;
    if (last && LO) to_canon();
    if (nat == N_REG) {
        // Ngắt ngay tại CBZ sau OR/XOR phải dựng lại cả SF, ZF và PF từ kết quả.
        if (zero_branch && cur && (i[-1].op == O_OR || i[-1].op == O_XOR))
            slot[nslot - 1].nat = recover = (u8)((fsz == 8 ? CPU_X15_OR64 : CPU_X15_OR32) + i[-1].d);
        branch(cbz(fsz, cc & 1, freg), i->imm, false);
    } else if (nat == N_BIT) branch(tbz(!(cc & 1) ^ fflip, freg, fbit), i->imm, false);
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
    if (recover) for (int k = first_exit; k < ncold; k++) cold[k].recover = recover;
}

static bool bmi(const Insn *i) {
    int sz = i->size, op = i->op, d = G(i->d), v = i->v == NOREG ? -1 : G(i->v); bool cf = LO & LC;
    if (sz < 4) return false;
    if (has_mem(i)) E = ea(i, LG(sz));
    int s = get(i->sk, i->s, sz, 0);
    switch (op) {
    case O_RORX: shi(sz, ROR, d, s, (int)i->imm & (sz * 8 - 1)); return true;
    case O_SARX: r3(A_ASRV | SF(sz), d, s, v); return true;
    case O_SHLX: r3(A_LSLV | SF(sz), d, s, v); return true;
    case O_SHRX: r3(A_LSRV | SF(sz), d, s, v); return true;
    case O_MULX: // v nhận nửa thấp, d nửa cao; trùng nhau thì nửa cao thắng
        if (sz == 8) { r3(A_UMULH, 3, G(RDX), s); r3(A_MADD | SF(8) | ZR << 10, 2, G(RDX), s); mov(8, v, 2); mov(8, d, 3); }
        else { r3(A_UMULL, 2, G(RDX), s); mov(4, v, 2); shi(8, LSR, d, 2, 32); }
        return true;
    case O_ADCX: case O_ADOX: { // hai chuỗi nhớ riêng: ADCX chỉ dùng CF, ADOX chỉ dùng OF
        bool cx = op == O_ADCX;
        if (TH) to_canon();
        if (cx) load_carry(false); else { to_canon(); ubfx(3, RNZ, 28, 1); addi(4, true, true, ZR, 3, 1); }
        if (!(LO & (cx ? LC : LV))) { r3(A_ADC | SF(sz), d, d, s); if (!cx) nat = N_NONE; return true; }
        r3(A_ADCS | SF(sz), d, d, s); cset(3, CS); bfi(4, RNZ, 3, cx ? 29 : 28, 1);
        canon = true; nat = N_NONE; own = true;
        return true;
    }
    case O_ANDN: r3((LO ? 0x6a200000u : A_BIC) | SF(sz), d, s, v); cf = false; break;
    case O_BEXTR: {
        // ARM shifts wrap modulo width. x86 instead returns zero for a large
        // start and keeps all remaining bits for a large length. Read both
        // control bytes before writing d, which may alias either operand.
        ubfx(1, v, 0, 8); ubfx(2, v, 8, 8);
        r3(A_LSRV | SF(sz), 3, s, 1);
        addi(4, true, true, ZR, 1, sz * 8);
        csel(A_CSEL, sz, 3, 3, ZR, CC);
        w(A_MOVN | SF(sz) | 1);
        r3(A_LSLV | SF(sz), 1, 1, 2);
        addi(4, true, true, ZR, 2, sz * 8);
        csel(A_CSEL, sz, 1, 1, ZR, CC);
        r3((LO ? 0x6a200000u : A_BIC) | SF(sz), d, 3, 1);
        if (LO) {
            made(N_LOGIC); set_pf(d);
            if (LO & LN) { // Preserve the interpreter's choice of zero for undefined SF.
                cset(1, EQ); shi(4, LSL, RNZ, 1, 30); canon = true; nat = N_NONE;
            }
        } else nat = N_NONE;
        return true;
    }
    case O_BZHI: // giữ v bit thấp; v từ cỡ toán hạng trở lên thì giữ hết và CF = 1
        ubfx(1, v, 0, 8); w(A_MOVN | SF(8) | 2);
        r3(A_LSLV | SF(sz), 2, 2, 1); addi(4, true, true, ZR, 1, sz * 8 - 1);
        csel(A_CSEL, 8, 2, 2, ZR, LS); if (cf) cset(3, HI);
        r3((LO ? 0x6a200000u : A_BIC) | SF(sz), d, s, 2);
        break;
    default: // BLSI: s & -s, CF = s khác 0. BLSR: s & (s - 1), BLSMSK: s ^ (s - 1), CF = s bằng 0
        if (cf) { addi(sz, true, true, ZR, s, 0); cset(3, op == O_BLSI ? NE : EQ); }
        if (op == O_BLSI) r3(A_SUB | SF(sz), 1, ZR, s); else addi(sz, true, false, 1, s, 1);
        if (op == O_BLSMSK) { r3(A_EOR | SF(sz), d, s, 1); if (LO) r3(A_ANDS | SF(sz), ZR, d, d); } else r3((LO ? A_ANDS : A_AND) | SF(sz), d, s, 1);
    }
    if (LO) { made(N_LOGIC); set_pf(d); if (cf) { to_canon(); nat = N_NONE; put_cf(3); } } else if (op == O_BZHI) nat = N_NONE;
    return true;
}
static u64 cell_read(u64 a) { u64 v = 0; memcpy(&v, (void *)a, WORD); return v; } // ô của bảng nhập
// Lấy và nhả khóa ngay trong mã dịch, đúng bố cục và giá trị của nt_thread.c. Tắc khóa hay có người chờ thì mới gọi hàm C.
// CASAL và SWPAL giữ thứ tự hai phía như lệnh LOCK của x86, nên không cần rào ở cửa.
u64 api_cs_wake(Cpu *) __attribute__((weak)); u64 api_srw_wake(Cpu *) __attribute__((weak));
static bool lock_inline;
static u64 inline_gate;
static u32 *inline_done[2];
static int inline_count;
extern int native_group(u32 k) __attribute__((weak));
static void gate_to(void *fn) {
    if (jit_detail) {
        int group = inline_gate ? CPU_FRAMELOG_NT : native_group ? native_group((u32)in[cur].imm) : CPU_FRAMELOG_OTHER;
        w(A_MOVZ | (u32)group << 5 | 2);
    }
    lit_load(TB, (u64)fn, 0, false); lit_load(TA, inline_gate ? inline_gate : at[cur], 0, false); w(branch_to(A_B, st_native)); }
static void gate_back(void) {
    w(A_MOVZ | (u32)G(RAX));
    if (inline_gate) inline_done[inline_count++] = fwd(A_B);
    else { pop(TA); ret_host(); }
}
#define AT(n, d) (Ea){ n, -1, 0, d, true }
u64 api_cs_missed(Cpu *) __attribute__((weak));
u64 api_cs_trace(Cpu *) __attribute__((weak));
static bool lock_light;
static void sample_enter(bool nested) {
    if (!cs_samples) return;
    _Static_assert(sizeof(CsSample) == 32 && CS_BUCKETS == 16384, "CS hash");
    const int p = G(RCX);
    lit_load(0, (u64)cs_samples, 0, false);
    r3s(A_EOR | SF(8), 1, p, p, LSR, 17); ubfx(1, 1, 3, 14);
    r3s(A_ADD | SF(8), 0, 0, 1, LSL, 5);
    w(A_MOVZ | CS_PROBES << 5 | 2);
    u64 loop = here();
    mem(0, 1, 3, 1, AT(0, 0));
    u32 *full = fwd(cbz(8, true, 1));
    r3(0xc8a07c00u, p, 0, 1); // CAS x1, p, [x0]
    u32 *fresh = fwd(cbz(8, false, 1));
    bind(full); r3(A_SUBS | SF(8), ZR, 1, p);
    u32 *same = fwd(bcond(EQ));
    addi(8, false, false, 0, 0, 32); addi(4, true, true, 2, 2, 1);
    u32 *again = fwd(bcond(NE)); set_at(again, loop);
    lit_load(0, (u64)&cs_samples[CS_BUCKETS + CS_PROBES - 1], 0, false);
    bind(same); bind(fresh);
    w(A_MOVZ | 1u << 5 | 1);
    addi(8, false, false, 0, 0, 8);
    r3(0xf8200000u, ZR, 0, 1); // STADD x1, [x0]
    if (nested) { addi(8, false, false, 0, 0, 16); r3(0xf8200000u, ZR, 0, 1); }
}
static void acquired(bool attempt, bool nested) {
    if (!attempt) { sample_enter(nested); gate_back(); return; }
    w(A_MOVZ | 1u << 5 | (u32)G(RAX)); pop(TA); ret_host();
}
static bool lock_fast;                                                  // công tắc cpu.khoa
static bool lock_api(const char *name, void *fn) {
    if (!lse || !api_cs_wake || !lock_fast) return false;
    if (!strncmp(name, "Rtl", 3)) name += 3;
    const int p = G(RCX);
    bool attempt = lock_light && !strcmp(name, "TryEnterCriticalSection");
    if (attempt || !strcmp(name, "EnterCriticalSection")) {
        if (!attempt && lock_trace && api_cs_trace) {
            lit_load(0, (u64)&lock_serial, 0, false);
            w(A_MOVZ | 1u << 5 | 1);
            r3(0xb8200000u, 2, 0, 1); // LDADD w1,w2,[x0]
            r3s(A_EOR, 2, 2, 2, LSR, 10); // đổi vị trí mẫu giữa các nhóm 1024 lượt
            ubfx(2, 2, 0, 10);
            u32 *skip_trace = fwd(cbz(4, true, 2));
            gate_to((void *)api_cs_trace);
            bind(skip_trace);
        }
        if (jit_detail) count_lock(FL_ENTER);
        cpu_ld(3, 1, offsetof(Cpu, gs)); mem(0, 1, 2, 1, AT(1, 0x48));
        addi(8, false, false, 3, p, 8); w(A_MOVN | 0u << 5 | 0);    // -1 trống, -2 đang giữ
        u32 *busy = NULL;
        if (lock_light && rcpc && !attempt) {
            w(0xb8bfc000u | 3u << 5 | 2); // LDAPR w2, [x3]
            addi(4, false, true, ZR, 2, 1); busy = fwd(bcond(NE));
        }
        w(A_MOVN | 1u << 5 | 2);
        r3(A_CASAL | 2u << 30, 2, 3, 0); addi(4, false, true, ZR, 0, 1); u32 *held = fwd(bcond(NE));
        mem(0, 0, 3, 1, AT(p, 16)); w(A_MOVZ | 1u << 5 | 2); mem(0, 0, 2, 2, AT(p, 12)); acquired(attempt, false);
        if (busy) { bind(busy); w(A_DMB_ISH); }
        bind(held); mem(0, 1, 3, 0, AT(p, 16)); r3(A_SUBS | SF(8), ZR, 0, 1); u32 *other = fwd(bcond(NE));
        mem(0, 1, 2, 0, AT(p, 12)); addi(4, false, false, 0, 0, 1); mem(0, 0, 2, 0, AT(p, 12)); acquired(attempt, true);
        bind(other);
        if (jit_detail) count_lock(FL_BUSY);
        if (attempt) gate_back();
        else gate_to((jit_detail || cs_samples) && api_cs_missed ? (void *)api_cs_missed : fn);
        return true;
    }
    if (!strcmp(name, "LeaveCriticalSection")) {
        if (lock_release) {
            mem(0, 1, 2, 2, AT(p, 36));
            u32 *cold_lock = fwd(tbz(false, 2, 0)), *pending = fwd(tbz(false, 2, 1));
            addi(4, true, true, ZR, 2, 1023); u32 *ready = fwd(bcond(CC));
            bind(pending);
            gate_to(fn); // xác nhận hoặc làm nguội ở lần thứ 256, trước khi đổi depth
            bind(cold_lock); bind(ready);
        }
        mem(0, 1, 2, 0, AT(p, 12)); addi(4, true, true, 0, 0, 1); mem(0, 0, 2, 0, AT(p, 12)); u32 *still = fwd(bcond(GT));
        mem(0, 0, 3, ZR, AT(p, 16)); addi(8, false, false, 3, p, 8); w(A_MOVN | 0u << 5 | 1);
        u32 *released = NULL;
        if (lock_release) {
            u32 *hot = fwd(tbz(true, 2, 0));
            w(0x889ffc00u | 3u << 5 | 1); // STLR: không có rào ghi → đọc sau Leave
            released = fwd(A_B);
            bind(hot);
            // Như cs_leave: chỉ chủ ghi bộ đếm, CAS trượt vì -6 thì đặt lại.
            // STRH giữ nguyên số người đang đặt -6 ở nửa cao.
            addi(4, false, false, 2, 2, 4); mem(0, 0, 1, 2, AT(p, 36));
            w(A_MOVN | 1u << 5 | 0);
            r3(A_CASAL | 2u << 30, 1, 3, 0);
            addi(4, false, true, ZR, 0, 2); u32 *busy = fwd(bcond(NE));
            gate_back();
            bind(busy);
            w(A_MOVZ | 3u << 5 | 2); mem(0, 0, 1, 2, AT(p, 36));
        }
        r3(A_SWPAL | 2u << 30, 0, 3, 1); addi(4, false, true, ZR, 0, 6); u32 *wake = fwd(bcond(EQ));    // -6: có người ngủ chờ
        if (released) bind(released);
        bind(still); gate_back();
        bind(wake); gate_to((void *)api_cs_wake);
        return true;
    }
    if (!strcmp(name, "AcquireSRWLockExclusive")) {
        u32 *busy = NULL;
        if (lock_light && rcpc) {
            w(0xb8bfc000u | (u32)p << 5); busy = fwd(cbz(4, true, 0));
        }
        mov(4, 0, ZR); w(A_MOVN | 1u << 21 | 0xc000u << 5 | 2);                             // 0x3fffffff
        r3(A_CASAL | 2u << 30, 2, p, 0); u32 *held = fwd(cbz(4, true, 0)); gate_back();
        if (busy) { bind(busy); w(A_DMB_ISH); }
        bind(held); gate_to(fn);
        return true;
    }
    if (!strcmp(name, "ReleaseSRWLockExclusive")) {
        if (lock_release) {
            mem(0, 1, 2, 0, AT(p, 4));
            u32 *pending = fwd(tbz(true, 0, 0));
            w(0x889ffc00u | (u32)p << 5 | ZR);
            gate_back();
            bind(pending);
            // CASAL cả tám byte như srw_unlock. C xử lý mọi trường hợp có chờ.
            u32 *request = fwd(tbz(false, 0, 1));
            ubfx(1, 0, 0, 10); addi(4, true, true, ZR, 1, 1023); u32 *cool = fwd(bcond(EQ));
            w(A_MOVN | 1u << 21 | 0xc000u << 5 | 2);
            r3s(A_ORR | SF(8), 2, 2, 0, LSL, 32);
            addi(4, false, false, 1, 0, 4);
            r3s(A_ORR | SF(8), 1, ZR, 1, LSL, 32);
            mov(8, 0, 2); r3(A_CASAL | 3u << 30, 1, p, 0);
            r3(A_SUBS | SF(8), ZR, 0, 2); u32 *retry = fwd(bcond(NE));
            gate_back();
            bind(request); bind(cool); bind(retry);
            gate_to(fn);
            return true;
        }
        w(A_MOVN | 1u << 21 | 0xc000u << 5 | 2); r3(A_SUB, 1, ZR, 2); r3(A_LDADDAL | 2u << 30, 0, p, 1);
        r3(A_SUBS, ZR, 0, 2); u32 *wake = fwd(bcond(NE)); gate_back();
        bind(wake); gate_to((void *)api_srw_wake);
        return true;
    }
    return false;
}
#undef AT
static bool native(const Insn *i) { // cửa API: gọi thẳng hàm C, không qua execute()
    nosave = true;                                                      // địa chỉ hàm C đổi theo từng lần chạy
    if (wow_on) return false;                                           // tham số phải đổi từ khung 32 bit: nt_wow.c lo
    if ((u32)i->imm == 0xffffffffu) { w(branch_to(A_B, st_return)); return true; }
    void *fn = NULL;
    if (opt_on(OPT_API_ERRORS)) return false;
    const char *name = native_info((u32)i->imm, &fn);
    if (!name || !fn) return false;
    if (!strcmp(name, "GetLastError") || !strcmp(name, "GetCurrentThreadId")) { // chỉ đọc TEB
        cpu_ld(3, 1, offsetof(Cpu, gs)); mem(0, 1, 2, G(RAX), (Ea){ 1, -1, 0, name[3] == 'L' ? 0x68 : 0x48, true });
        pop(TA); ret_host();
        return true;
    }
    if (direct && !strcmp(name, "TlsGetValue")) {                       // như nt_thread.c: 64 ô đầu nằm ngay trong TEB, và xoá lỗi cũ
        const int ix = G(RCX);
        addi(4, true, true, ZR, ix, 64); u32 *far_ = fwd(bcond(CS));
        cpu_ld(3, 1, offsetof(Cpu, gs)); mem(0, 0, 2, ZR, (Ea){ 1, -1, 0, 0x68, true });
        r3(A_ADD | SF(8) | 1u << 21 | 2u << 13 | 3u << 10, 1, 1, ix); mem(0, 1, 3, G(RAX), (Ea){ 1, -1, 0, 0x1480, true }); // add x1, x1, w, uxtw #3
        pop(TA); ret_host(); bind(far_);
    }
    int field = direct && native_getter ? native_getter(fn) : 0;
    if (field) { mem(0, 1, 3, G(RAX), (Ea){ G(RCX), -1, 0, field, true }); pop(TA); ret_host(); return true; }
    if (lock_api(name, fn)) return true;
    if (st_native_d3d != st_native && native_draw && native_draw((u32)i->imm)) { u64 was = st_native; st_native = st_native_d3d; gate_to(fn); st_native = was; return true; }
    gate_to(fn);
    return true;
}
static u32 venc[O_COUNT];
static bool in_lane(int op);
// Chỉ nhớ trong lượt giữ vm_mu, sau khi cache_find đã có thể nhả khóa.
static u64 smc_page = ~0ull;
static bool smc_writable;
static bool mutable_code(u64 a) {
    if (!smc_on || !jit_pinned) return false;
    if (smc_page != a >> 12) {
        smc_page = a >> 12;
        smc_writable = vm_smc_code(a);
    }
    return smc_writable;
}
static bool readable(u64 a);
static u64 probe_cell(u64 a);
// CALL đã đẩy cả hai địa chỉ về. Giữ TA là RIP cửa cho tới POP,
// kể cả khi cửa cách khối quá 2 GiB (guest trong Slot chỉ có 32 bit).
enum { INLINE_SLOT = 255 };
static bool inline_cs(u64 target) {
    if (!lock_inline || !lse || !api_cs_wake || wow_on || target < stub_low || target >= stub_high ||
        (target & 4095) > 4086 || mutable_code(target)) return false;
    // Cửa trong DLL của engine có NOP 5 byte đứng trước (chỗ cho phần mềm móc hàm), cửa trần thì không.
    static const u8 nop5[5] = { 0x0f, 0x1f, 0x44, 0, 0 };
    u64 body; memcpy(&body, (const void *)target, sizeof body);
    int lead = memcmp(&body, nop5, sizeof nop5) ? 0 : 5;
    if (((const u8 *)target)[lead] != 0xf4) return false;
    u32 id;
    memcpy(&id, (const void *)(target + (u64)lead + 1), sizeof id);
    void *fn = NULL;
    if (opt_on(OPT_API_ERRORS)) return false;
    const char *name = native_info(id, &fn);
    if (!fn || !name) return false;
    if (!strncmp(name, "Rtl", 3)) name += 3;
    if (strcmp(name, "EnterCriticalSection") && strcmp(name, "LeaveCriticalSection")) return false;
    nosave = true;
    opt_count(OPT_CPU_INLINELOCK, 0);
    cpu_ld(2, TB, offsetof(Cpu, poll));
    jump_cold(cbz(4, true, TB), st_look);
    nat = N_NONE; canon = true; own = true;
    slot[nslot++] = (Slot){ (u16)(ep - start), INLINE_SLOT, 0, (i32)(at[cur] - block_rip) };
    // Cửa có thể bị vá ngay cả khi IAT chưa đổi.
    if (lead) { // cửa thẳng hàng 16: một lượt đọc 8 byte, một lượt 2 byte cho nửa cao của số hiệu
        mem(0, 1, 3, 0, ((Ea){ TA, -1, 0, 0, true }));
        mov_imm(8, 1, body);
        r3(A_SUBS | SF(8), ZR, 0, 1); jump_cold(bcond(NE), st_look);
        mem(0, 1, 1, 0, ((Ea){ TA, -1, 0, 8, true }));
        mov_imm(4, 1, id >> 16);
        r3(A_SUBS, ZR, 0, 1); jump_cold(bcond(NE), st_look);
    } else {
        mem(0, 1, 2, 0, ((Ea){ TA, -1, 0, 0, true }));
        mov_imm(4, 1, (id << 8) | 0xf4u);
        r3(A_SUBS, ZR, 0, 1); jump_cold(bcond(NE), st_look);
        mem(0, 1, 0, 0, ((Ea){ TA, -1, 0, 4, true }));
        addi(4, true, true, ZR, 0, id >> 24); jump_cold(bcond(NE), st_look);
    }
    inline_gate = target + (u64)lead; inline_count = 0;
    lock_api(name, fn);
    inline_gate = 0;
    for (int k = 0; k < inline_count; k++) bind(inline_done[k]);
    pop(TA);
    addi(8, false, false, RAS, RAS, 16);
    lit_load(1, NEXT, 0, false);
    r3(A_SUBS | SF(8), ZR, TA, 1); jump_cold(bcond(NE), st_look);
    cpu_ld(2, TB, offsetof(Cpu, poll));
    jump_cold(cbz(4, true, TB), st_look);
    return true;
}
// MOV d, s rồi một phép tính trên d: ARM làm được bằng một lệnh ba toán hạng. Lệnh kế không được chạm bộ nhớ, vì nếu nó vấp lỗi thì d phải có giá trị mới
static bool fuse_mov(const Insn *i) {
    const Insn *n = i + 1;
    if (!fuse) return false;
    if (cur + 1 >= n_in || i->sk != i->dk || n->dk != i->dk || n->d != i->d || i->s == i->d || (n->sk == i->sk && n->s == i->d)) return false;
    if (i->dk == K_X) {
        bool one = n->op >= O_V_ADDPS && n->op <= O_V_MAXSD && !(n->op >= O_V_SQRTPS && n->op <= O_V_SQRTSD);
        if (sse_logic && n->sk == K_X && (n->op == O_V_AND || n->op == O_V_ANDN ||
                n->op == O_V_OR || n->op == O_V_XOR)) one = true;
        if (n->vex || (n->sk != K_X && n->sk != K_I) || !(one || n->op == O_V_CMPSS || n->op == O_V_CMPSD || in_lane(n->op))) return false;
    } else {
        if (i->size < 4 || n->size < 4 || n->size > i->size || n->lock || (n->sk != K_R && n->sk != K_I && n->sk != K_NONE)) return false;
        switch (n->op) {
        case O_ADD: case O_SUB: case O_AND: case O_OR: case O_XOR: case O_INC: case O_DEC: case O_NEG: case O_NOT: case O_IMUL2: break;
        case O_SHL: case O_SAL: case O_SHR: case O_SAR: case O_ROL: case O_ROR: if (n->sk == K_I) break; return false;
        default: return false;
        }
    }
    src1 = i->s; src1sz = i->size;
    return true;
}
// Hai lượt đọc hoặc ghi liền nhau ở hai ô kề nhau: LDP, STP. ARM không hứa thứ tự giữa hai nửa, nên khi giữ TSO chỉ làm với ngăn xếp
static bool pair_mem(const Insn *i, int lg, bool vec) {
    const Insn *n = i + 1;                                                // i phải trỏ vào in[]
    if (!fuse || cur + 1 >= n_in || n->op != i->op || n->size != i->size || n->dk != i->dk || n->sk != i->sk || n->vex || i->vex) return false;
    if (i->base == NOREG || i->index != NOREG || n->index != NOREG || n->base != i->base || i->seg || n->seg || (!wow_on && (i->a32 || n->a32)) || i->a32 == 2 || n->a32 == 2) return false;
    if (marked_block || (tso && !(private_at(i) && private_at(n)))) return false;
    bool load = i->sk == K_M; int a = load ? i->d : i->s, b = load ? n->d : n->s;
    if (load && (a == b || (!vec && (a == i->base || b == i->base)))) return false;
    i64 lo_ = i->disp, d = n->disp - i->disp;
    if (d == -(1 << lg)) { lo_ = n->disp; int t = a; a = b; b = t; } else if (d != 1 << lg) return false;
    if (lo_ & ((1 << lg) - 1) || lo_ >> lg < -64 || lo_ >> lg > 63) return false;
    u32 op = vec ? load ? A_LDPQ : A_STPQ : lg == 3 ? load ? A_LDPX : A_STPX : load ? A_LDPW : A_STPW;
    mark();
    w(op | ((u32)(lo_ >> lg) & 0x7f) << 15 | (u32)(vec ? VR(b) : G(b)) << 10 | (u32)G(i->base) << 5 | (u32)(vec ? VR(a) : G(a)));
    skip = 1;
    return true;
}
// ---- x87 bằng double của ARM (cpu.x87) ----
// Chỉ trong tiến trình 32 bit, khi từ điều khiển đặt 53 hoặc 24 bit và làm tròn tới số gần nhất. XMM8..15 không có ở mã 32 bit nên thanh vật lý r của x87 nằm
// luôn trong v(24 + r), sống qua các khối. Bit 8 của Cpu.ftag báo đang ở dạng này; bit 9: đã thử đổi mà không được. x87.c đổi về 80 bit trước khi đụng tới.
// Mỗi khối dịch cho đúng đỉnh ngăn xếp, các ô đang dùng và từ điều khiển lúc dịch, và kiểm lại ở đầu khối; khác thì chạy bản chậm nằm ngay sau trong cùng khối.
// Double có 53 bit như x87 ở chế độ 53 bit, nhưng số mũ hẹp hơn: kết quả tràn, quá nhỏ, vô cực hay NaN thì bỏ kết quả đó và để hàm C làm lại đúng lệnh này.
// Khác bản C ở đúng hai chỗ: cờ PE và C1 của FSW (kết quả có bị làm tròn không, tròn lên hay xuống) không được ghi.
static bool xfast, xdead; static u32 xtop, xtag, mtop, mtag, xsgl, xpc, xfcw, xtop0, xtag0; // m*: bản đang nằm trong Cpu. xsgl: ô chắc chắn vừa trong 24 bit
static u32 *xslow[2]; static __thread const Cpu *hint;
enum { D_ = 1 << 22, A_FNEG_D = 0x1e614000, A_FABS_D = 0x1e60c000, A_SCVTF_DW = 0x1e620000, A_SCVTF_DX = 0x9e620000, A_FCVTNS_XD = 0x9e600000, A_FCVTZS_XD = 0x9e780000 };
static int XR(u32 k) { return VR(8 + (int)((xtop + k) & 7)); }
static u32 XB(u32 k) { return 1u << ((xtop + k) & 7); }
static bool xfull(u32 k) { return xtag & XB(k); }
static void x_flush(void) {
    if (!xfast) return;
    if (xtop != mtop) { mov_imm(4, 3, xtop); cpu_st(2, 3, offsetof(Cpu, ftop)); }
    if (xtag != mtag) { mov_imm(4, 3, xtag | 0x100); cpu_st(2, 3, offsetof(Cpu, ftag)); }
    mtop = xtop; mtag = xtag;
}
static void x_cold(u32 x, int what, u64 to) { cold[ncold++] = (Cold){ .site = fwd(x), .back = ep, .what = (u8)what, .to = to, .i = &in[cur], .next = NEXT, .nat = (u8)(canon ? N_NONE : nat), .rip = xtop | (u64)(xtag | 0x100) << 32 }; }
static void x_exp(int lg, u32 kind, int a, int b) { // x0 là mẫu bit của float hay double: số mũ phải ở giữa
    ubfx(1, 0, lg == 3 ? 52 : 23, lg == 3 ? 11 : 8); addi(4, false, false, 1, 1, 1); ubfx(1, 1, 1, lg == 3 ? 10 : 7);
    if (lg == 2 && kind == 1) { shi(8, LSL, 2, 0, 32); }
    x_cold(cbz(4, false, 1), C_XZERO, (u64)a | (u64)b << 8 | (u64)kind << 16);
}
static void x_push(int from, bool sgl) { xtop = (xtop - 1) & 7; xtag |= XB(0); r2(A_FMOV_D, XR(0), from); if (sgl) xsgl |= XB(0); else xsgl &= ~XB(0); }
static void x_pop(void) { xtag &= ~XB(0); xtop = (xtop + 1) & 7; }
static void x_round(u32 kind, int a, int b, bool sgl) { // d0: kết quả tính bằng double
    if (xpc) { r2(A_FMOV_XD, 0, 0); x_exp(3, kind, a, b); return; }
    if (!sgl) { r2(A_FMOV_XD, 0, 0); logi(8, 2, 0, 0, 0x10000000); ubfx(0, 0, 0, 29); x_cold(cbz(8, false, 0), C_XOUT, 0); } // đúng giữa hai số 24 bit: không biết trước đó đã tròn về phía nào
    r2(A_FCVT_SD, 0, 0); r2(A_FMOV_WS, 0, 0); x_exp(2, kind == 1 ? 3 : kind, a, b); r2(A_FCVT_DS, 0, 0);
}
static void x_arith(int g, int a, int b, bool sgl) { // a là ST0. Kết quả ở d0
    static const u32 op[8] = { A_FADD_S, A_FMUL_S, 0, 0, A_FSUB_S, A_FSUB_S, A_FDIV_S, A_FDIV_S };
    if (g & 1 && g > 4) r3(op[g] | D_, 0, b, a); else r3(op[g] | D_, 0, a, b);
    x_round(g == 1 ? 2 : g >= 6 ? 3 : 1, a, b, sgl);
}
static void x_compare(int a, int b) {
    r3(0x7ee0e400, 0, b, a); r3(0x5e60e400, 1, a, b); cpu_ld(2, 0, offsetof(Cpu, fsw));
    r2(A_FMOV_XD, 1, 0); bfi(4, 0, 1, 8, 1); bfi(4, 0, ZR, 9, 2); r2(A_FMOV_XD, 1, 1); bfi(4, 0, 1, 14, 1);
    cpu_st(2, 0, offsetof(Cpu, fsw));
}
static bool x_load(const Insn *i, int esc, bool *sgl) { // toán hạng bộ nhớ của D8, DA, DC, DE vào d1
    *sgl = esc != 4 && esc != 2;
    int lg = esc == 0 || esc == 2 ? 2 : esc == 4 ? 3 : 1;
    E = ea(i, lg);
    if (esc == 6) { ldx(3, 1, 0); r2(A_SCVTF_DW, 1, 0); return true; }
    ld(lg, 0);
    if (esc == 2) { r2(A_SCVTF_DW, 1, 0); return true; }
    x_exp(lg, 1, 0, 0);
    if (esc == 0) { r2(A_FMOV_SW, 1, 0); r2(A_FCVT_DS, 1, 1); } else r2(A_FMOV_DX, 1, 0);
    return true;
}
static bool x_known(const Insn *i) { // lệnh mà x87_op làm được khi các ô nó cần đều đang đầy
    int g = i->modrm >> 3 & 7, e = i->esc & 7;
    if (i->dk == K_M) return !(e & 1) || (e == 1 && g != 1 && g != 4 && g != 5 && g != 6) || (e == 5 && g != 4 && g != 6) || (e == 3 && g < 4) || (e == 7 && (g == 0 || g == 5 || g == 7));
    int m = i->esc << 8 | i->modrm;
    if (e == 0 || e == 4 || e == 6) return (e == 0 || (g != 2 && g != 3)) || m == 0xded9;
    if (e == 1) return g < 2 || m == 0xd9d0 || m == 0xd9e0 || m == 0xd9e1 || m == 0xd9e4 || m == 0xd9e8 || m == 0xd9ee || m == 0xd9fa;
    return m == 0xdae9 || m == 0xdfe0 || (e == 5 && g >= 2 && g <= 5) || ((e == 3 || e == 7) && (g == 5 || g == 6));
}
static bool x87_op(const Insn *i) {
    int g = i->modrm >> 3 & 7, k = i->modrm & 7, e = i->esc & 7, m = i->esc << 8 | i->modrm; bool sgl;
    if (!x_known(i)) return false;
    if (i->dk == K_M) {
        if (!(e & 1)) {
            if (!xfull(0)) return false;
            x_load(i, e, &sgl);
            if (g == 2 || g == 3) { x_compare(XR(0), 1); if (g == 3) x_pop(); return true; }
            x_arith(g, XR(0), 1, sgl && xsgl & XB(0)); r2(A_FMOV_D, XR(0), 0);
            if (xpc) xsgl &= ~XB(0); else xsgl |= XB(0);
            return true;
        }
        if (e == 1 && g == 7) { E = ea(i, 1); cpu_ld(2, 0, offsetof(Cpu, fcw)); st(1, 0); return true; }
        if (e == 5 && g == 7) { E = ea(i, 1); cpu_ld(2, 0, offsetof(Cpu, fsw)); if (xtop) mov_imm(4, 1, xtop << 11), r3(A_ORR, 0, 0, 1); st(1, 0); return true; }
        if (g == 0 || (e == 7 && g == 5)) { // FLD, FILD
            if (xtag & XB(7)) return false;
            if (e == 1 || e == 5) { x_load(i, e - 1, &sgl); x_push(1, sgl); }
            else if (e == 3 || g == 0) { x_load(i, e - 1, &sgl); x_push(1, sgl); }
            else { E = ea(i, 3); ld(3, 0); w(A_MOVZ | SF(8) | 3u << 21 | 0x20u << 5 | 1); r3(A_ADD | SF(8), 1, 1, 0); shi(8, LSR, 1, 1, 54); x_cold(cbz(8, true, 1), C_XOUT, 0); r2(A_SCVTF_DX, 1, 0); x_push(1, false); }
            return true;
        }
        if (!xfull(0)) return false;
        if (e == 1 && (g == 2 || g == 3)) { r2(A_FCVT_SD, 0, XR(0)); r2(A_FMOV_WS, 0, 0); x_exp(2, 2, XR(0), XR(0)); r2(A_FMOV_WS, 0, 0); E = ea(i, 2); st(2, 0); }
        else if (e == 5 && (g == 2 || g == 3)) { r2(A_FMOV_XD, 0, XR(0)); E = ea(i, 3); st(3, 0); }
        else if (e == 3 && g) { r2(g == 1 ? A_FCVTZS_XD : A_FCVTNS_XD, 0, XR(0)); bf(A_SBFM, 8, 1, 0, 0, 31); r3(A_SUB | SF(8), 1, 1, 0); x_cold(cbz(8, true, 1), C_XOUT, 0); E = ea(i, 2); st(2, 0); }
        else if ((e == 7 && g == 7) || (e == 5 && g == 1)) { r2(A_FMOV_XD, 1, XR(0)); ubfx(1, 1, 52, 11); addi(4, true, false, 1, 1, 1086); x_cold(tbz(false, 1, 31), C_XOUT, 0); r2(e == 5 ? A_FCVTZS_XD : A_FCVTNS_XD, 0, XR(0)); E = ea(i, 3); st(3, 0); }
        else return false;
        if (g != 2) x_pop();
        return true;
    }
    if (m == 0xd9d0) return true;
    if (m == 0xdfe0) { cpu_ld(2, 0, offsetof(Cpu, fsw)); if (xtop) mov_imm(4, 1, xtop << 11), r3(A_ORR, 0, 0, 1); bfi(8, G(RAX), 0, 0, 16); return true; }
    if (m == 0xd9e8 || m == 0xd9ee) { if (xtag & XB(7)) return false; if (m == 0xd9e8) w(0x1e6e1000 | 1); else r2(A_FMOV_DX, 1, ZR); x_push(1, true); return true; }
    if (e == 1 && g == 0) { if (!xfull((u32)k) || xtag & XB(7)) return false; int f = XR((u32)k); x_push(f, xsgl & XB((u32)k)); return true; }
    if (!xfull(0)) return false;
    if (m == 0xd9e0 || m == 0xd9e1) { r2(m == 0xd9e0 ? A_FNEG_D : A_FABS_D, XR(0), XR(0)); return true; }
    if (m == 0xd9e4) { r2(A_FMOV_DX, 2, ZR); x_compare(XR(0), 2); return true; }
    if (m == 0xd9fa) { r2(A_FSQRT_S | D_, 0, XR(0)); x_round(2, XR(0), XR(0), xsgl & XB(0)); r2(A_FMOV_D, XR(0), 0); if (!xpc) xsgl |= XB(0); else xsgl &= ~XB(0); return true; }
    if (m == 0xded9 || m == 0xdae9) { if (!xfull(1)) return false; x_compare(XR(0), XR(1)); x_pop(); x_pop(); return true; }
    if (e == 5 && (g == 2 || g == 3)) { // FST, FSTP ST(i)
        if (k) r2(A_FMOV_D, XR((u32)k), XR(0));
        xtag |= XB((u32)k); if (xsgl & XB(0)) xsgl |= XB((u32)k); else xsgl &= ~XB((u32)k);
        if (g == 3) x_pop();
        return true;
    }
    if (!xfull((u32)k)) return false;
    if (e == 1) { // FXCH
        if (!k) return true;
        int a = XR(0), b = XR((u32)k); u32 sa = xsgl & XB(0), sb = xsgl & XB((u32)k);
        r2(A_FMOV_D, 0, a); r2(A_FMOV_D, a, b); r2(A_FMOV_D, b, 0);
        xsgl &= ~(XB(0) | XB((u32)k)); if (sb) xsgl |= XB(0);
        if (sa) xsgl |= XB((u32)k);
        return true;
    }
    if (e == 3 || e == 7) { if (LO) { r3(A_FCMP_S | D_, 0, XR(0), XR((u32)k)); made(N_FCMP); } if (e == 7) x_pop(); return true; } // F(U)COMI(P)
    if (e == 5 || g == 2 || g == 3) { x_compare(XR(0), XR((u32)k)); if (e == 5 ? g == 5 : g == 3) x_pop(); return true; }
    sgl = xsgl & XB(0) && xsgl & XB((u32)k);
    x_arith(g, XR(0), XR((u32)k), sgl);
    u32 to = e ? (u32)k : 0; r2(A_FMOV_D, XR(to), 0); if (xpc) xsgl &= ~XB(to); else xsgl |= XB(to);
    if (e == 6) x_pop();
    return true;
}
static bool x_wanted(void) { // khối này có đáng dịch hai bản không
    static int on = -1; if (on < 0) on = opt_on(OPT_CPU_X87);
    if (!on || !wow_on || !hint || hint->fcw & 0xc00 || hint->fcw >> 8 & 1 || (hint->fcw & 0x3f) != 0x3f || hint->mxcsr & 0xe040) return false;
    int n = 0;
    for (int k = 0; k < n_in; k++) {
        int op = in[k].op;
        if (op == O_X87) { if (!n && !x_known(&in[k])) return false; n++; }
        if (op == O_MMX || op == O_EMMS || op == O_FXSAVE || op == O_FXRSTOR || op == O_XSAVE || op == O_XRSTOR || op == O_LDMXCSR || op == O_V_ZEROALL) return false;
    }
    xfcw = hint->fcw; xpc = xfcw >> 8 & 2; xtop0 = hint->ftop; xtag0 = hint->ftag & 0xff;
    return n > 0;
}
static void x_guard(u64 rip) {
    cpu_ld(2, 0, offsetof(Cpu, fcw)); mov_imm(4, 1, xfcw); r3(A_EOR, 0, 0, 1); // đúng từng bit của từ điều khiển, gồm cả mặt nạ ngoại lệ
    cpu_ld(2, 1, offsetof(Cpu, mxcsr)); logi(4, 0, 2, 1, 0xe000); logi(4, 0, 1, 1, 0x40); r3(A_ORR, 0, 0, 2); r3(A_ORR, 0, 0, 1);
    cpu_ld(2, 1, offsetof(Cpu, ftop)); if (xtop0) addi(4, true, false, 1, 1, xtop0);
    r3(A_ORR, 0, 0, 1); xslow[0] = fwd(cbz(4, true, 0));
    cpu_ld(2, 1, offsetof(Cpu, ftag)); mov_imm(4, 2, xtag0 | 0x100); r3(A_EOR, 1, 1, 2);
    cold[ncold++] = (Cold){ .site = fwd(cbz(4, true, 1)), .rip = rip, .what = C_XIN };
    xtop = mtop = xtop0; xtag = mtag = xtag0; xsgl = 0; xdead = false;
}
// Lệnh hệ thống mà chương trình thường gọi nhiều lần mỗi khung: đúng từng bước như execute() ở interp.c
u64 tsc_step(void);                                                     // interp.c
static bool system_op(const Insn *i) {
    if (!direct) return false;
    int sz = i->size, from = ncold;
    switch (i->op) {
    case O_RDTSC: case O_RDTSCP:
        if (tsc_self) w(0xd53be0c0); else { w(0xd5033fdf); w(0xd53be040); }  // CNTVCTSS, hoặc ISB rồi CNTVCT: không đọc giờ sớm hơn lệnh trước
        lit_load(1, tsc_step(), 0, false);
        r3(A_MADD | SF(8) | ZR << 10, 2, 0, 1); r3(A_UMULH, 3, 0, 1); r3(A_EXTR | SF(8) | 1u << 22 | 32u << 10, 0, 3, 2);
        mov(4, G(RAX), 0); shi(8, LSR, G(RDX), 0, 32); if (i->op == O_RDTSCP) mov(4, G(RCX), ZR);
        return true;
    case O_STMXCSR: // cờ ngoại lệ của máy: IOC DZC OFC UFC IXC ở bit 0..4; của x86: IE DE ZE OE UE PE
        E = ea(i, 2);
        w(0xd53b4420); logi(4, 0, 1, 0, 0x1e); ubfx(0, 0, 0, 1); r3s(A_ORR, 0, 0, 1, LSL, 1);
        cpu_ld(2, 1, offsetof(Cpu, mxcsr)); r3(A_ORR, 0, 0, 1); cpu_st(2, 0, offsetof(Cpu, mxcsr));
        st(2, 0);
        return true;
    case O_LDMXCSR: // chỉ khi cách làm tròn, FTZ và DAZ vẫn như đang đặt; đổi thì execute() lo FPCR
        if (TH) to_canon();
        if (nat == N_FCMP) nat = N_NONE;                                  // lối phụ không dựng lại được NZCV kiểu so số thực
        E = ea(i, 2); ld(2, 0);
        cpu_ld(2, 1, offsetof(Cpu, mxcsr)); r3(A_EOR, 1, 0, 1); logi(4, 0, 2, 1, 0xe000); logi(4, 0, 1, 1, 0x40); r3(A_ORR, 1, 1, 2);
        slow(cbz(4, true, 1));
        ubfx(0, 0, 0, 16); cpu_st(2, 0, offsetof(Cpu, mxcsr)); w(0xd51b4420 | ZR);
        slow_done(from);
        return true;
    case O_PUSHF:
        if (sz != (int)WORD) return false;
        to_canon();
        mov_imm(4, 1, 0x202); ubfx(3, RNZ, 29, 1); bfi(4, 1, 3, 0, 1);
        parity(0); logi(4, 2, 0, 0, 1); bfi(4, 1, 0, 2, 1);
        ubfx(3, RNZ, 30, 2); bfi(4, 1, 3, 6, 2); ubfx(3, RNZ, 28, 1); bfi(4, 1, 3, 11, 1);
        cpu_ld(2, 3, offsetof(Cpu, df)); bfi(4, 1, 3, 10, 1);
        cpu_ld(2, 3, offsetof(Cpu, ef_id)); bfi(4, 1, 3, 18, 1); ubfx(3, 3, 1, 1); bfi(4, 1, 3, 21, 1);
        cpu_ld(2, 3, offsetof(Cpu, af)); bfi(4, 1, 3, 4, 1);
        push(1);
        return true;
    case O_POPF:
        if (sz != (int)WORD) return false;
        nat = N_NONE; canon = true;
        w(0xb9400000 | (u32)G(RSP) << 5 | 1); slow(tbz(true, 1, 8));      // bật cờ TF: execute() chạy lệnh kế rồi báo bẫy
        pop(0);
        if (LO) {
            ubfx(1, 0, 6, 2); bf(A_UBFM, 4, RNZ, 1, 2, 1); bfi(4, RNZ, 0, 29, 1); ubfx(1, 0, 11, 1); bfi(4, RNZ, 1, 28, 1);
            ubfx(1, 0, 2, 1); logi(4, 2, RPF, 1, 1);
        }
        nat = N_NONE; canon = true;
        ubfx(1, 0, 10, 1); cpu_st(2, 1, offsetof(Cpu, df)); ubfx(1, 0, 4, 1); cpu_st(2, 1, offsetof(Cpu, af));
        ubfx(1, 0, 18, 1); ubfx(3, 0, 21, 1); bfi(4, 1, 3, 1, 1); cpu_st(2, 1, offsetof(Cpu, ef_id));
        slow_done(from);
        return true;
    }
    return false;
}
static u8 af_need[MAXI];                                                // PUSHF hay LAHF sau đó đọc AF do lệnh này đặt
static bool fp_traps;                                                   // luồng đang để hở ngoại lệ số thực SSE: phép chia phải dừng đúng chỗ
static void af_scan(void) {
    memset(af_need, 0, sizeof af_need);
    for (int k = 1; k < n_in; k++) if (in[k].op == O_PUSHF || in[k].op == O_LAHF)
        for (int j = k - 1; j >= 0; j--) if ((flag_def(&in[j]) | LC) == LALL) { af_need[j] = 1; break; }
}
static bool af_emit(const Insn *i) { // tính AF từ toán hạng trước khi làm phép tính. false: để execute() làm cả hai
    if (i->lock || i->dk != K_R || (i->sk != K_R && i->sk != K_I && i->sk != K_NONE)) return false;
    bool sub = true;
    switch (i->op) {
    case O_AND: case O_OR: case O_XOR: case O_TEST: cpu_st(2, ZR, offsetof(Cpu, af)); return true;
    case O_ADD: case O_INC: sub = false; break;
    case O_SUB: case O_CMP: case O_DEC: break;
    case O_NEG: ubfx(2, dst(i, 0), 0, 4); r3(A_SUB, 2, ZR, 2); goto put;
    default: return false;
    }
    if (i->op == O_INC || i->op == O_DEC) mov_imm(4, 3, 1); else if (i->sk == K_I) mov_imm(4, 3, i->imm & 15); else ubfx(3, G(i->s), 0, 4);
    ubfx(2, dst(i, 0), 0, 4); r3(sub ? A_SUB : A_ADD, 2, 2, 3);
put:
    ubfx(2, 2, 4, 1); cpu_st(2, 2, offsetof(Cpu, af));
    return true;
}
static bool bcd_near;                                                   // khối có DAA, AAA...: các phép tính byte phải để lại AF, việc của execute32()
static bool integer(const Insn *i) {
    int sz = i->size, lg = LG(sz);
    if (af_need[cur] && !af_emit(i)) return false;
    if (bcd_near && sz == 1 && i->dk == K_R && (i->op == O_ADD || i->op == O_ADC || i->op == O_SUB || i->op == O_SBB || i->op == O_CMP)) return false;
    switch (i->op) {
    case O_ADD: case O_SUB: case O_AND: case O_OR: case O_XOR: case O_CMP: case O_TEST:
        if (i->lock && i->dk == K_M && i->op != O_CMP && i->op != O_TEST) return atomic(i);
        if (dead_reg && !LO && !i->lock && !has_mem(i) && i->dk == K_R &&
                sz >= 4 && !(UR >> i->d & 1) && src1 < 0) return true;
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
        if (dead_reg && i->dk == K_R && i->sk == K_I && sz >= 4 && !(UR >> i->d & 1)) return true;
        if (i->dk == K_R && i->sk == K_R && sz >= 4 && !(UR >> i->d & 1)) return true; // không ai đọc
        if (i->dk == K_R && i->sk == K_R && fuse_mov(i)) return true;
        if (sz >= 4 && ((i->dk == K_R && i->sk == K_M) || (i->dk == K_M && i->sk == K_R)) && pair_mem(i, lg, false)) return true;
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
        if (i->a32 == 2) return false;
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
    case O_ANDN: case O_BEXTR: case O_BLSI: case O_BLSR: case O_BLSMSK: case O_BZHI: case O_MULX: case O_RORX: case O_SARX: case O_SHLX: case O_SHRX: case O_ADCX: case O_ADOX: return bmi(i);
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
        if (sz != (int)WORD) return false;
        if (i->dk == K_R && pair(O_PUSH)) { w((A_STPX_PRE ^ (wow_on ? 1u << 31 : 0)) | (0x7eu) << 15 | (u32)G(i->d) << 10 | (u32)G(RSP) << 5 | (u32)G(i[1].d)); skip = 1; return true; }
        if (i->dk == K_I) mov_imm(8, 0, i->imm);
        else if (i->dk == K_M) { E = ea(i, lg); ld(lg, 0); }
        else if (i->d == RSP) mov(8, 0, G(RSP));
        else { push(G(i->d)); return true; }
        push(0);
        return true;
    case O_POP:
        if (sz != (int)WORD || i->dk != K_R) return false;
        if (pair(O_POP)) { w((A_LDPX_POST ^ (wow_on ? 1u << 31 : 0)) | 2u << 15 | (u32)G(i[1].d) << 10 | (u32)G(RSP) << 5 | (u32)G(i->d)); skip = 1; return true; }
        if (i->d == RSP) { w(A_LDST_U | (u32)lg << 30 | 1u << 22 | (u32)G(RSP) << 5 | (u32)G(RSP)); return true; }
        pop(G(i->d));
        return true;
    case O_LEAVE: if (sz != (int)WORD) return false; w(A_LDST_U | (u32)lg << 30 | 1u << 22 | (u32)G(RBP) << 5); addi(sz, false, false, G(RSP), G(RBP), sz); mov(8, G(RBP), 0); return true;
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
    case O_RDTSC: case O_RDTSCP: case O_STMXCSR: case O_LDMXCSR: case O_PUSHF: case O_POPF: return system_op(i);
    case O_MOVS: case O_STOS: return string(i);
    case O_NOP: // PAUSE: ISB làm chip nghỉ vài chục nhịp, YIELD thì phần lớn chip bỏ qua. Cứ 64 lần thì vào execute() để báo spin_pause()
        if (i->rep == 2 && i->len == 2) {
            int from = ncold;
            if (LO) to_canon();
            w(0xd5033fdf); cpu_ld(2, 0, offsetof(Cpu, pauses)); slow(cbz(4, false, 0));
            addi(4, true, false, 0, 0, 1); cpu_st(2, 0, offsetof(Cpu, pauses));
            slow_done(from);
        }
        return true;
    case O_FENCE: w(A_DMB_ISH); vpend = false; return true;

    case O_JMP: case O_CALL: {
        bool call = i->op == O_CALL; u32 *a = NULL;
        if (!call && cur + 1 < n_in) return true;                               // khối đi tiếp ở đích
        if (i->sk == K_I) {
            if (LO) to_canon();
            if (call && i->imm == NEXT) { mov_imm(8, 0, NEXT); push(0); return true; } // call tới lệnh kế: chỉ để lấy rip
            if (call) { a = call_push(); if (a) cold[ncold++] = (Cold){ .site = fwd(tbz(false, RAS, 14)), .rip = i->imm, .what = C_FULL }; }
            branch(a ? A_BL : A_B, i->imm, false);
        } else {
            u64 guess = 0;
            if (i->sk == K_M) {
                int cell = wow_on ? 2 : 3;
                E = ea(i, cell);
                u64 addr = i->a32 ? (u32)i->disp : (u64)i->disp;
                bool aligned = !(addr & (WORD - 1));
                if (i->base == NOREG && i->index == NOREG && !i->seg && (aligned || (call && iat_guess)))
                    guess = probe_cell(addr);
                // Ô lệch vẫn đi qua đường đọc có thứ tự và vá SIGBUS như khi không đoán.
                if (aligned && guess) mem(0, 1, cell, TA, E); else ld(cell, TA);
            } else mov(8, TA, G(i->s));
            if (LO) to_canon();
            if (call) { a = call_push(); if (a) cold[ncold++] = (Cold){ .site = fwd(tbz(false, RAS, 14)), .what = C_FULL }; }
            if (guess) {
                lit_load(1, guess, 0, false); lit[nlit - 1].cell = i->a32 ? (u32)i->disp : (u64)i->disp; r3(A_SUBS | SF(8), ZR, TA, 1); jump_cold(bcond(NE), st_look);
                if (a && inline_cs(guess)) {
                    after_call(a);
                    if (cur + 1 == n_in) branch(A_B, NEXT, false);
                    return true;
                }
                branch(a ? A_BL : A_B, guess, false);
                if (cold[ncold - 1].what == C_EXIT && cold[ncold - 1].rip == guess) cold[ncold - 1].cell = i->a32 ? (u32)i->disp : (u64)i->disp; else nosave = true;
            } else if (call) { lookup(); jump_cold(bcond(NE), st_look); r2(a ? A_BLR : A_BR, 0, TB); }
            else indirect();
        }
        if (a) { after_call(a); if (cur + 1 == n_in) branch(A_B, NEXT, false); }
        return true;
    }
    case O_X87: if (!xfast) return false; if (x87_op(i)) { opt_count(OPT_CPU_X87, 1); return true; } call_helper(i, true); xdead = true; return true;
    case O_NATIVE:
        if (wow_on && opt_on(OPT_CPU_X87)) { // hàm C đọc x87 ở dạng 80 bit
            static const Insn turn = { .op = O_X87, .esc = 0xfe, .base = NOREG, .index = NOREG, .v = NOREG };
            to_canon(); nat = N_NONE; cpu_ld(2, 0, offsetof(Cpu, ftag)); u32 *none = fwd(tbz(false, 0, 8));
            hc_forget(); used_bl = true; k24ok = false; rec_ref(&turn, at[cur]); w(branch_to(A_BL, st_help)); bind(none);
        }
        return native(i);
    case O_RET: if (LO) to_canon(); pop(TA); if (i->imm) add_const((int)WORD, G(RSP), G(RSP), (i64)i->imm); ret_host(); return true;
    case O_JCC: jcc(i, cur == n_in - 1); return true;
    case O_JRCXZ:
        if (LO) to_canon();
        if (i->a32 == 2) ubfx(0, G(RCX), 0, 16);
        branch(cbz(i->a32 ? 4 : 8, false, i->a32 == 2 ? 0 : G(RCX)), i->imm, false); branch(A_B, NEXT, false);
        return true;
    case O_LOOP:
        if (i->a32 && !(wow_on && i->a32 == 1)) return false;
        if (LO) to_canon();
        addi((int)WORD, true, false, G(RCX), G(RCX), 1);
        branch(cbz((int)WORD, true, G(RCX)), i->imm, false); branch(A_B, NEXT, false);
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
static void tbl(int d, int n, const u8 *sel, bool two) { // two: bảng là hai thanh ghi liền nhau từ n
    u64 q[2]; memcpy(q, sel, 16);
    lit_load(7, q[0], q[1], true);
    r3(two ? A_VTBL2 : A_VTBL1, d, n, 7);
}
// Nguồn thứ nhất của phép tính, a: với SSE kiểu cũ là chính đích, với AVX là toán hạng v, và khi MOVAPS ngay trước đã được gộp thì là nguồn của nó.
// Mọi nhánh trong sse() vì thế chỉ ghi d sau khi đã đọc xong a và s.
static int upper = -1;                                                  // đang phát nửa cao của YMM: đích là thanh ghi này
static int DR(const Insn *i) { return upper >= 0 ? upper : VR(i->d); }
static bool vtest(const Insn *i);
static int asrc = -1, xsrc = -1;                                        // số thanh ghi ARM; xsrc: nguồn thứ hai đã nằm sẵn trong đó
static int xs(const Insn *i, int lg) { if (xsrc >= 0) return xsrc; if (i->sk == K_X) return VR(i->s); E = ea(i, lg); vld(lg, 1); return 1; }
static int xsm(const Insn *i) { return xs(i, LG(i->msize ? i->msize : 16)); }
static void choose(int d, int m, int t, int f) { // d = m ? t : f theo từng bit. m là nháp
    if (d == f) r3(A_VBIT, d, t, m); else if (d == t) r3(A_VBIF, d, f, m); else { r3(A_VBSL, m, t, f); vmov(d, m); }
}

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
static void fcmpv(u32 t, bool scalar, int d, int a, int b, int p) { // mặt nạ so sánh vào d. p: 5 bit như VCMPPS, bit 4 chỉ đổi việc báo ngoại lệ
    u32 eq = (scalar ? A_FCMEQ_S : A_FCMEQ) | t, gt = (scalar ? A_FCMGT_S : A_FCMGT) | t, ge = (scalar ? A_FCMGE_S : A_FCMGE) | t;
    bool no = p >> 2 & 1;                                                // 4..7 là đảo của 0..3
    switch (p & 15) {
    case 0: case 4: r3(eq, d, a, b); break;
    case 1: case 5: r3(gt, d, b, a); break;
    case 2: case 6: r3(ge, d, b, a); break;
    case 3: case 7: r3(eq, 2, a, a); r3(eq, d, b, b); r3(A_VAND, d, d, 2); no = !no; break; // có thứ tự khi cả hai bằng chính nó
    case 8: case 12: r3(gt, 2, a, b); r3(gt, d, b, a); r3(A_VORR, d, d, 2); no = (p & 15) == 8; break; // khác nhau và có thứ tự
    case 9: case 13: r3(ge, d, a, b); no = (p & 15) == 9; break;
    case 10: case 14: r3(gt, d, a, b); no = (p & 15) == 10; break;
    default: vzero(d); no = (p & 15) == 15;
    }
    if (no) r2(A_VNOT, d, d);
}
static bool vshift(const Insn *i, u32 imm_op, int lg, int kind) {
    int d = DR(i), a = asrc >= 0 ? asrc : d, bits_ = 8 << lg;
    if (i->sk == K_I) {
        int c = (int)i->imm;
        if (kind == ASR && c >= bits_) c = bits_ - 1;
        if (c >= bits_) vzero(d);
        else if (!c) vmov(d, a);
        else if (kind == LSL) vshl(imm_op, lg, d, a, c); else vshr(imm_op, lg, d, a, c);
        return true;
    }
    int s = xs(i, 4); // số bit là 64 bit thấp, không dấu; ép về tối đa 127 cho vừa một byte có dấu
    r2(A_VUQXTN | vs(2), 0, s); r2(A_VUQXTN | vs(1), 0, 0); r2(A_VUQXTN, 0, 0);
    r2((A_VMOVI & ~Q0) | 3u << 16 | 31u << 5, 2, 0); r3(A_VUMIN & ~Q0, 0, 0, 2);
    if (kind != LSL) r2(A_VNEG & ~Q0, 0, 0);
    vdup(0, 0, 0, 0);
    r3((kind == ASR ? A_VSSHL : A_VUSHL) | vs(lg), d, a, 0);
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
static bool vswap[O_COUNT];                                            // venc khai ở trên

// Kết quả một làn: các làn trên của đích lấy từ a, mà lệnh ARM lại xoá chúng. Biết chắc chúng đang bằng 0 thì ghi thẳng.
// Với AVX, vex() đã đặt vz của đích theo a trước khi vào đây.
// Các làn trên mà không ai đọc nữa trước khi bị ghi đè (UP, UQ, tính ngược trong build) thì cũng ghi thẳng.
static int lane(const Insn *i, bool dbl) {
    bool dead = !((dbl ? UQ : UP | UQ) >> i->d & 1);
    return dead || vz[i->d] == 1 || (dbl && vz[i->d]) ? VR(i->d) : 0;
}
static void lane_done(const Insn *i, bool dbl, int t) { // t: nơi kết quả đang nằm
    int d = VR(i->d);
    if (t != d && lane(i, dbl)) { r2(dbl ? A_FMOV_D : 0x1e204000u, d, t); t = d; }
    if (t == d) { vnew = dbl ? 2 : 1; return; }
    if (asrc >= 0) vmov(d, asrc);
    ins(dbl ? 3 : 2, d, 0, t, 0);
    vnew = dbl && vz[i->d] ? 2 : vz[i->d];
}
static bool scalar(const Insn *i, u32 op, bool dbl) { // d.lane0 = a op s
    int s = xs(i, dbl ? 3 : 2), t = lane(i, dbl);
    r3(op | (dbl ? D22 : 0), t, asrc >= 0 ? asrc : VR(i->d), s);
    lane_done(i, dbl, t);
    return true;
}
static void scalar1(const Insn *i, u32 op, bool dbl, int n) { int t = lane(i, dbl); r2(op, t, n); lane_done(i, dbl, t); } // d.lane0 = op n
static bool sse(const Insn *i) {
    int op = i->op, d = DR(i), a = asrc >= 0 ? asrc : d, s, k = (int)i->imm;
    if (venc[op]) {
        if (sse_logic && !i->vex && (op == O_V_OR || op == O_V_AND) &&
                i->sk == K_X && xsrc < 0 && i->s == i->d && a == d) {
            vnew = vz[i->d]; return true;
        }
        if (op == O_V_XOR && i->sk == K_X && xsrc < 0 && i->s == i->d && a == d) { vzero(d); vnew = 1; return true; }
        s = xs(i, 4);
        if (op == O_V_AND) vnew = i->sk == K_X && vz[i->s] && (!vz[i->d] || vz[i->s] < vz[i->d]) ? vz[i->s] : vz[i->d];
        r3(venc[op], d, vswap[op] ? s : a, vswap[op] ? a : s);
        return true;
    }
    switch (op) {
    // chép
    case O_V_MOV: case O_V_MOVSS: case O_V_MOVSD: case O_V_MOVQ: {
        int lg = op == O_V_MOV ? 4 : op == O_V_MOVSS ? 2 : 3;
        if (op == O_V_MOV && i->dk == K_X && i->sk == K_X && !i->vex && fuse_mov(i)) { vnew = vz[i->s]; return true; }
        if (op == O_V_MOV && i->dk != i->sk && !i->vex && pair_mem(i, 4, true)) return true;
        if (i->dk == K_M) { E = ea(i, lg); vst(lg, VR(i->s)); return true; }
        if (i->sk == K_M) { E = ea(i, lg); vld(lg, d); vnew = (u8)(lg == 4 ? 0 : lg - 1); return true; }
        s = VR(i->s);
        if (op == O_V_MOV) { vmov(d, s); vnew = vz[i->s]; }
        else if (op == O_V_MOVQ) { r2(A_FMOV_D, d, s); vnew = vz[i->s] == 1 ? 1 : 2; }
        else {
            if (a == d && s == d) { vnew = vz[i->d]; return true; }          // không đổi gì, các làn trên cũng vậy
            if (s == d) { vmov(0, s); s = 0; }
            lane_done(i, lg == 3, s);
        }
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
    case O_V_LOADL: s = xs(i, 3); if (i->sk == K_X) r3(A_VZIP2 | vs(3), d, s, a); else { vmov(d, a); ins(3, d, 0, s, 0); } return true;
    case O_V_LOADH: s = xs(i, 3); r3(A_VZIP1 | vs(3), d, a, s); return true;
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
        r3(A_FCMGT | t, 0, mn ? s : a, mn ? a : s); choose(d, 0, a, s);
        return true;
    }
    case O_V_MINSS: case O_V_MINSD: case O_V_MAXSS: case O_V_MAXSD: {
        bool mn = op == O_V_MINSS || op == O_V_MINSD, db = op == O_V_MINSD || op == O_V_MAXSD;
        s = xs(i, db ? 3 : 2);
        r3(A_FCMGT_S | (db ? D22 : 0), 0, mn ? s : a, mn ? a : s); r3(A_VBSL, 0, a, s);
        lane_done(i, db, 0);
        return true;
    }
    case O_V_SQRTPS: case O_V_SQRTPD: s = xs(i, 4); r2(A_FSQRT | (op == O_V_SQRTPD ? D22 : 0), d, s); return true;
    case O_V_SQRTSS: case O_V_SQRTSD: { bool db = op == O_V_SQRTSD; s = xs(i, db ? 3 : 2); scalar1(i, A_FSQRT_S | (db ? D22 : 0), db, s); return true; }
    case O_V_RCPPS: s = xs(i, 4); r2(A_FMOV_ONE, 0, 0); r3(A_FDIV, d, 0, s); return true;
    case O_V_RCPSS: s = xs(i, 2); r2(A_FMOV_S1, 0, 0); r3(A_FDIV_S, 0, 0, s); lane_done(i, false, 0); return true;
    case O_V_RSQRTPS: s = xs(i, 4); r2(A_FSQRT, 2, s); r2(A_FMOV_ONE, 0, 0); r3(A_FDIV, d, 0, 2); return true;
    case O_V_RSQRTSS: s = xs(i, 2); r2(A_FSQRT_S, 2, s); r2(A_FMOV_S1, 0, 0); r3(A_FDIV_S, 0, 0, 2); lane_done(i, false, 0); return true;
    case O_V_CMPPS: case O_V_CMPPD: s = xs(i, 4); fcmpv(op == O_V_CMPPD ? D22 : 0, false, 0, a, s, i->vex ? k : k & 7); vmov(d, 0); return true;
    case O_V_CMPSS: case O_V_CMPSD: { bool db = op == O_V_CMPSD; s = xs(i, db ? 3 : 2); fcmpv(db ? D22 : 0, true, 0, a, s, i->vex ? k : k & 7); lane_done(i, db, 0); return true; }
    case O_V_COMISS: case O_V_COMISD: {
        bool db = op == O_V_COMISD; s = xs(i, db ? 3 : 2);
        if (LO) { r3(A_FCMP_S | (db ? D22 : 0), 0, d, s); made(N_FCMP); }
        return true;
    }
    case O_V_HSUBPS: case O_V_HSUBPD: {
        bool db = op == O_V_HSUBPD; int lg = db ? 3 : 2; s = xs(i, 4);
        r3(A_VUZP1 | vs(lg), 0, a, s); r3(A_VUZP2 | vs(lg), 2, a, s); r3(A_FSUB | (db ? D22 : 0), d, 0, 2);
        return true;
    }
    case O_V_ADDSUBPS: case O_V_ADDSUBPD: { // làn chẵn trừ, làn lẻ cộng
        bool db = op == O_V_ADDSUBPD; u32 t = db ? D22 : 0; s = xs(i, 4);
        r3(A_FSUB | t, 0, a, s); r3(A_FADD | t, 2, a, s);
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
    case O_V_PS2DQ: s = xs(i, 4); r2(A_FRINTI, 0, s); ps2dq(d, 0); return true;
    case O_V_TPD2DQ: s = xs(i, 4); pd2dq(d, s); return true;
    case O_V_PD2DQ: s = xs(i, 4); r2(A_FRINTI | D22, 0, s); pd2dq(d, 0); return true;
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
        if (s == a) { u8 l[4] = { k & 3, k >> 2 & 3, k >> 4 & 3, k >> 6 & 3 }; shuf(d, a, l); return true; }
        switch (k & 255) {
        case 0x44: r3(A_VZIP1 | vs(3), d, a, s); return true;
        case 0xee: r3(A_VZIP2 | vs(3), d, a, s); return true;
        case 0x4e: ext(d, a, s, 8); return true;
        case 0x88: r3(A_VUZP1 | vs(2), d, a, s); return true;
        case 0xdd: r3(A_VUZP2 | vs(2), d, a, s); return true;
        case 0xe4: if (s == d) ins(3, d, 0, a, 0); else { vmov(d, a); ins(3, d, 1, s, 1); } return true;
        }
        // Nửa thấp là hai làn của a, nửa cao là hai làn của s. Mỗi nửa thường là một lệnh, rồi ghép: không phải nạp bảng TBL
        int lo_ = k & 15, hi_ = k >> 4 & 15; int half_n[2] = { a, s }, sel[2] = { lo_, hi_ }, got[2]; bool one = true;
        for (int h = 0; h < 2; h++) one &= sel[h] == 0x4 || sel[h] == 0xe || (sel[h] & 3) == sel[h] >> 2 || sel[h] == 0x1 || sel[h] == 0xb || sel[h] == 0x8 || sel[h] == 0xd;
        if (one) {
            for (int h = 0; h < 2; h++) { // làn thấp của got[h] là cặp cần
                int t = h ? 2 : 0, n = half_n[h], q = sel[h]; got[h] = t;
                if (q == 0x4) got[h] = n;
                else if (q == 0xe) ext(t, n, n, 8);
                else if ((q & 3) == q >> 2) vdup(2, t, n, q & 3);
                else if (q == 0x1) r2(A_VREV64 | vs(2), t, n);
                else if (q == 0xb) { r2(A_VREV64 | vs(2), t, n); vdup(3, t, t, 1); }
                else if (q == 0x8) r3(A_VUZP1 | vs(2), t, n, n);
                else r3(A_VUZP2 | vs(2), t, n, n);
            }
            r3(A_VZIP1 | vs(3), d, got[0], got[1]);
            return true;
        }
        u8 q[16];
        for (int j = 0; j < 16; j++) q[j] = (k >> (j >> 2) * 2 & 3) * 4 + (j & 3) + (j >= 8 ? 16 : 0);
        vmov(2, a); vmov(3, s);                                             // không đụng v1: với lệnh 256 bit, nửa thấp của nguồn còn nằm đó
        tbl(d, 2, q, true);
        return true;
    }
    case O_V_SHUFPD: {
        s = xs(i, 4);
        if ((k & 3) == 0) r3(A_VZIP1 | vs(3), d, a, s); else if ((k & 3) == 3) r3(A_VZIP2 | vs(3), d, a, s);
        else if ((k & 3) == 1) ext(d, a, s, 8); else if (s == d) ins(3, d, 0, a, 0); else { vmov(d, a); ins(3, d, 1, s, 1); }
        return true;
    }
    case O_V_PSHUFHW: case O_V_PSHUFLW: {
        s = xs(i, 4); u8 q[16];
        for (int j = 0; j < 16; j++) { bool in_ = (j >= 8) == (op == O_V_PSHUFHW); q[j] = in_ ? (j & 8) + (k >> ((j >> 1) & 3) * 2 & 3) * 2 + (j & 1) : j; }
        tbl(d, s, q, false);
        return true;
    }
    case O_V_PSHUFB: s = xs(i, 4); r2(A_VMOVI | 4u << 16 | 15u << 5, 2, 0); r3(A_VAND, 2, s, 2); r3(A_VTBL1, d, a, 2); return true; // 0x8f: bit 7 đặt thì vượt bảng, ra 0
    case O_V_PALIGNR:
        s = xs(i, 4);
        if (k >= 32) vzero(d); else if (k > 16) { vzero(0); ext(d, a, 0, k - 16); } else if (k == 16) vmov(d, a); else if (k) ext(d, s, a, k); else vmov(d, s);
        return true;
    case O_V_PSLLDQ: if (k > 15) vzero(d); else if (k) { vzero(0); ext(d, 0, a, 16 - k); } else vmov(d, a); return true;
    case O_V_PSRLDQ: if (k > 15) vzero(d); else if (k) { vzero(0); ext(d, a, 0, k); } else vmov(d, a); return true;
    case O_V_BLENDPS: case O_V_BLENDPD: case O_V_PBLENDW: {
        int lg = op == O_V_BLENDPS ? 2 : op == O_V_BLENDPD ? 3 : 1, nl = 16 >> lg, m = k & ((1 << nl) - 1);
        s = xs(i, 4);
        if (m == (1 << nl) - 1) { vmov(d, s); return true; }
        if (!m) { vmov(d, a); return true; }
        while (lg < 3 && !((m ^ m >> 1) & 0x55 & ((1 << nl) - 1))) { int h = 0; for (int j = 0; j < nl; j += 2) h |= (m >> j & 1) << (j / 2); m = h; lg++; nl /= 2; } // gộp cặp làn
        if (s == d && a != d) { int t = a; a = s; s = t; m ^= (1 << nl) - 1; }
        if (__builtin_popcount(m) <= 2) { vmov(d, a); for (int j = 0; j < nl; j++) if (m >> j & 1) ins(lg, d, j, s, j); return true; }
        u8 q[16]; for (int j = 0; j < 16; j++) q[j] = m >> (j >> lg) & 1 ? 255 : 0;
        u64 z[2]; memcpy(z, q, 16); lit_load(7, z[0], z[1], true); choose(d, 7, s, a);
        return true;
    }
    case O_V_PBLENDVB: case O_V_BLENDVPS: case O_V_BLENDVPD: s = xs(i, 4); r2(A_VCMLT0 | vs(op == O_V_PBLENDVB ? 0 : op == O_V_BLENDVPS ? 2 : 3), 0, 16); choose(d, 0, s, a); return true;
    case O_V_PINSRW: case O_V_PINSRB: case O_V_PINSRD: {
        int lg = op == O_V_PINSRW ? 1 : op == O_V_PINSRB ? 0 : i->size == 8 ? 3 : 2, g = 0;
        if (i->sk == K_M) { E = ea(i, lg); ld(lg, 0); } else g = G(i->s);
        vmov(d, a);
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
        if (s == d && a != d) { vmov(1, s); s = 1; }
        vmov(d, a);
        ins(2, d, k >> 4 & 3, s, i->sk == K_X ? k >> 6 & 3 : 0);
        if (k & 15) { vzero(0); for (int j = 0; j < 4; j++) if (k >> j & 1) ins(2, d, j, 0, j); }
        return true;
    }
    case O_V_MOVMSKPS: if (i->sk == K_M) return false; movmsk(G(i->d), xs(i, 4), 2); return true;
    case O_V_MOVMSKPD: if (i->sk == K_M) return false; movmsk(G(i->d), xs(i, 4), 3); return true;
    case O_V_PMOVMSKB: if (i->sk == K_M) return false; movmsk(G(i->d), xs(i, 4), 0); return true;
    case O_V_DPPS: case O_V_DPPD: {
        bool db = op == O_V_DPPD; int lg = db ? 3 : 2, nl = 16 >> lg, all = (1 << nl) - 1; u32 t = db ? D22 : 0;
        s = xs(i, 4);
        r3(A_FMUL | t, 0, a, s);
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
    case O_V_PMULHW: case O_V_PMULHUW: { u32 m = (op == O_V_PMULHW ? A_VSMULL : A_VUMULL) | vs(1); s = xs(i, 4); r3(m, 0, a, s); r3(m | Q0, 2, a, s); r3(A_VUZP2 | vs(1), d, 0, 2); return true; }
    case O_V_PMULHRSW: s = xs(i, 4); r3(A_VSMULL | vs(1), 0, a, s); r3(A_VSMULL | vs(1) | Q0, 2, a, s); vshr(A_VRSHRN, 1, 0, 0, 15); vshr(A_VRSHRN | Q0, 1, 0, 2, 15); vmov(d, 0); return true;
    case O_V_PMULUDQ: case O_V_PMULDQ: s = xs(i, 4); r2(A_VXTN | vs(2), 0, a); r2(A_VXTN | vs(2), 2, s); r3((op == O_V_PMULUDQ ? A_VUMULL : A_VSMULL) | vs(2), d, 0, 2); return true;
    case O_V_PMADDWD: s = xs(i, 4); r3(A_VSMULL | vs(1), 0, a, s); r3(A_VSMULL | vs(1) | Q0, 2, a, s); r3(A_VADDP | vs(2), d, 0, 2); return true;
    case O_V_PMADDUBSW: // không dấu nhân có dấu, rồi cộng cặp có bão hoà
        s = xs(i, 4);
        vshl(A_VUSHLL, 0, 0, a, 0); vshl(A_VSSHLL, 0, 2, s, 0); r3(A_VMUL | vs(1), 0, 0, 2);
        vshl(A_VUSHLL | Q0, 0, 2, a, 0); vshl(A_VSSHLL | Q0, 0, 3, s, 0); r3(A_VMUL | vs(1), 2, 2, 3);
        r3(A_VUZP1 | vs(1), 3, 0, 2); r3(A_VUZP2 | vs(1), 0, 0, 2); r3(A_VSQADD | vs(1), d, 3, 0);
        return true;
    case O_V_PHADDSW: case O_V_PHSUBSW: case O_V_PHSUBW: case O_V_PHSUBD: {
        int lg = op == O_V_PHSUBD ? 2 : 1; s = xs(i, 4);
        r3(A_VUZP1 | vs(lg), 0, a, s); r3(A_VUZP2 | vs(lg), 2, a, s);
        r3((op == O_V_PHADDSW ? A_VSQADD : op == O_V_PHSUBSW ? A_VSQSUB : A_VSUB) | vs(lg), d, 0, 2);
        return true;
    }
    case O_V_PHMINPOSUW:
        // Lần một tìm min, lần hai tìm chỉ số nhỏ nhất trong các làn bằng min.
        s = xs(i, 4);
        r2(0x6e71a800u, 0, s); // UMINV H0, Vs.8H
        vdup(1, 2, 0, 0);
        r3(A_VCMEQ | vs(1), 2, s, 2);
        lit_load(7, 0x0003000200010000ull, 0x0007000600050004ull, true);
        r3(0x4ee01c00u, 2, 7, 2); // ORN: làn không khớp nhận 0xffff
        r2(0x6e71a800u, 2, 2);
        ins(1, 0, 1, 2, 0); vmov(d, 0);
        return true;
    case O_V_MPSADBW: {
        // Accumulate directly unless the destination aliases a live source.
        s = xs(i, 4);
        int acc = (d == a || d == s) ? 0 : d;
        for (int j = 0; j < 4; j++) {
            int off = (k & 4) + j;
            if (off) ext(3, a, a, off);
            vdup(0, 2, s, (k & 3) * 4 + j);
            r3(j ? 0x2e205000u : 0x2e207000u, acc, off ? 3 : a, 2); // UABAL / UABDL
        }
        vmov(d, acc);
        return true;
    }
    case O_V_PSADBW: s = xs(i, 4); r3(A_VUABD, 0, a, s); r2(A_VUADDLP, 0, 0); r2(A_VUADDLP | vs(1), 0, 0); r2(A_VUADDLP | vs(2), d, 0); return true;
    case O_V_PSIGNB: case O_V_PSIGNW: case O_V_PSIGND: {
        u32 z = vs(op - O_V_PSIGNB); s = xs(i, 4);
        r2(A_VCMLT0 | z, 0, s); r2(A_VCMEQ0 | z, 2, s); r3(A_VEOR, 3, a, 0); r3(A_VSUB | z, 3, 3, 0); r3(A_VBIC, d, 3, 2);
        return true;
    }
    case O_V_PABSB: case O_V_PABSW: case O_V_PABSD: s = xs(i, 4); r2(A_VABS | vs(op - O_V_PABSB), d, s); return true;
    case O_V_PACKSSWB: case O_V_PACKSSDW: case O_V_PACKUSWB: case O_V_PACKUSDW: {
        u32 e = (op == O_V_PACKSSWB || op == O_V_PACKSSDW ? A_VSQXTN : A_VSQXTUN) | vs(op == O_V_PACKSSDW || op == O_V_PACKUSDW);
        s = xs(i, 4);
        if (s == d) { r2(e, 0, a); r2(e | Q0, 0, s); vmov(d, 0); } else { r2(e, d, a); r2(e | Q0, d, s); }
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
    case O_V_PTEST: return vtest(i);

    // mật mã
    case O_V_AESENC: case O_V_AESENCLAST: case O_V_AESDEC: case O_V_AESDECLAST: {
        bool dec = op == O_V_AESDEC || op == O_V_AESDECLAST;
        if (!aes) return false;
        s = xs(i, 4); vmov(0, a); vzero(2);
        r2(dec ? 0x4e285800u : 0x4e284800u, 0, 2);                          // AESD, AESE với khoá 0
        if (op == O_V_AESENC || op == O_V_AESDEC) r2(dec ? 0x4e287800u : 0x4e286800u, 0, 0); // AESIMC, AESMC
        r3(A_VEOR, d, 0, s);
        return true;
    }
    case O_V_AESIMC: if (!aes) return false; s = xs(i, 4); r2(0x4e287800u, d, s); return true;
    case O_V_PCLMULQDQ:
        if (!pmull) return false;
        s = xs(i, 4);
        if ((k & 0x11) == 0x11) r3(0x4ee0e000u, d, a, s);
        else { if (k & 1) { vdup(3, 0, a, 1); a = 0; } if (k & 16) { vdup(3, 0, s, 1); s = 0; } r3(0x0ee0e000u, d, a, s); }
        return true;
    case O_V_SHA256MSG1: if (!sha2) return false; s = xs(i, 4); if (s == d && a != d) return false; vmov(d, a); r2(0x5e282800u, d, s); return true;
    case O_V_SHA256MSG2: // SHA256SU1 còn cộng thêm bảy từ trước đó; x86 để phần ấy cho lệnh khác, nên đưa vào số 0
        if (!sha2 || a != d) return false;
        s = xs(i, 4); vzero(2); vmov(0, s); ins(2, 0, 0, 2, 0); r3(0x5e006000u, d, 2, 0);
        return true;
    }
    return false;
}

// ---- AVX ----
// Nửa cao của YMM nằm ở c->yh. Trong khối, v4..v6 giữ vài nửa cao vừa dùng để khỏi nạp lại; mọi lượt ghi đi thẳng xuống bộ nhớ, nên c->yh lúc nào cũng đúng.
static int hc[3] = { -1, -1, -1 }; static u32 hc_age[3], hc_clock; static u8 hc_hold; // hc[k]: v(4 + k) đang giữ nửa cao của YMM nào; hc_hold: lệnh này đang dùng
static u16 yzero;                                                       // những nửa cao chắc chắn đang bằng 0 trong bộ nhớ
static void hc_forget(void) { hc[0] = hc[1] = hc[2] = -1; yzero = 0; }
static void hi_mem(bool load, int v, int x) { mem(1, load, 4, v, (Ea){ RCPU, -1, 0, (int)(offsetof(Cpu, yh) + 16 * (size_t)x), true }); }
static int hi_tmp(void) {
    int k = -1;
    for (int j = 0; j < 3; j++) if (!(hc_hold >> j & 1) && (k < 0 || hc_age[j] < hc_age[k])) k = j;
    hc[k] = -1; hc_hold |= (u8)(1 << k); hc_age[k] = ++hc_clock;
    return 4 + k;
}
static int hi_get(int x) {
    for (int k = 0; k < 3; k++) if (hc[k] == x) { hc_hold |= (u8)(1 << k); hc_age[k] = ++hc_clock; return 4 + k; }
    int v = hi_tmp();
    hi_mem(true, v, x); hc[v - 4] = x;
    return v;
}
static void hi_put(int x, int v) { // nửa cao của YMM x = thanh ghi v
    for (int k = 0; k < 3; k++) if (hc[k] == x) hc[k] = -1;
    if (v >= 4 && v < 7) hc[v - 4] = x;
    hi_mem(false, v, x); yzero &= (u16)~(1 << x);
}
static void hi_zero(int x) {
    for (int k = 0; k < 3; k++) if (hc[k] == x) hc[k] = -1;
    if (yzero >> x & 1) return;
    vzero(0); hi_mem(false, 0, x); yzero |= (u16)(1 << x);
}
static void pair_place(void) { // E về dạng mà LDP, STP của NEON nhận
    if (E.m >= 0 || E.off & 15 || E.off < -1024 || E.off > 1008) one_reg(4, false);
}
static u32 pair_off(void) { return ((u32)(E.off >> 4) & 0x7f) << 15; }
static void vec_two(bool load, int lo_, int hi_) { // hai nửa của lệnh 32 byte. Nạp nửa cao trước: vấp trang cấm thì thanh ghi đích còn nguyên
    if (E.off < low_off || E.off + 16 > 255) one_reg(4, false);
    mark(); if (load) w(ordered_vec(true, 4, hi_, E.n, E.off + 16)); w(ordered_vec(load, 4, lo_, E.n, E.off)); if (!load) w(ordered_vec(false, 4, hi_, E.n, E.off + 16));
    vrun = false; vtouch = true;
}
static void ymm_load(int lo_, int hi_) { if (vec_acq()) { vec_two(true, lo_, hi_); return; } w(A_LDPQ | pair_off() | (u32)hi_ << 10 | (u32)E.n << 5 | (u32)lo_); if (!plain_access() && tso && !E.stk) { if (strict || order_now) w(A_DMB_ISHLD); else vpend = true; } vtouch = true; }
static int two_src(const Insn *i, int *shi) { // nguồn thứ hai của lệnh 256 bit: trả về nửa thấp, *shi là nửa cao
    if (i->sk == K_X) { *shi = hi_get(i->s); return VR(i->s); }
    E = ea(i, 4); pair_place();
    *shi = hi_tmp(); mark(); ymm_load(1, *shi);
    return 1;
}
static void test_flags(bool sign, u32 z) { // v0 = s & a, v2 = s & ~a
    if (sign) { if (LO & LC) r2(A_VCMLT0 | z, 2, 2); if (LO & ~LC) r2(A_VCMLT0 | z, 0, 0); }
    if (LO & LC) { r3(A_VUMAXP | vs(2), 2, 2, 2); r2(A_FMOV_XD, 1, 2); }
    if (LO & ~LC) { r3(A_VUMAXP | vs(2), 0, 0, 0); r2(A_FMOV_XD, 0, 0); }
    if (LO & ~LC) addi(8, true, true, ZR, 0, 0);
    if (LO & (LC | LN)) {                                                   // SF luôn bằng 0, nên không dùng thẳng N của ARM được
        if (LO & ~LC) { cset(0, EQ); bf(A_UBFM, 4, RNZ, 0, 2, 0); } else w(A_MOVZ | RNZ); // ubfiz w26, w0, #30, #1
        if (LO & LC) { addi(8, true, true, ZR, 1, 0); cset(1, EQ); put_cf(1); }
        canon = true; nat = N_NONE;
    } else made(N_SUB);
    if (LO & LP) mov_imm(4, RPF, 1);
}
static bool vtest(const Insn *i) { // PTEST, VTESTPS, VTESTPD
    bool y = i->size == 32 && i->vex; int hs = -1, s = y ? two_src(i, &hs) : xs(i, 4), a = VR(i->d);
    if (!LO) return true;
    int ha = y ? hi_get(i->d) : -1;
    if (LO & LC) { r3(A_VBIC, 2, s, a); if (y) { r3(A_VBIC, 3, hs, ha); r3(A_VORR, 2, 2, 3); } }
    if (LO & ~LC) { r3(A_VAND, 0, s, a); if (y) { r3(A_VAND, 3, hs, ha); r3(A_VORR, 0, 0, 3); } }
    test_flags(i->op != O_V_PTEST, vs(i->op == O_V_TESTPD ? 3 : 2));
    return true;
}
static bool in_lane(int op) { // lệnh 256 bit chỉ là hai lệnh 128 bit giống nhau cho hai nửa
    if (venc[op]) return true;
    switch (op) {
    case O_V_MOVSLDUP: case O_V_MOVSHDUP: case O_V_MOVDDUP: case O_V_MINPS: case O_V_MINPD: case O_V_MAXPS: case O_V_MAXPD: case O_V_SQRTPS: case O_V_SQRTPD: case O_V_RCPPS: case O_V_RSQRTPS:
    case O_V_CMPPS: case O_V_CMPPD: case O_V_HSUBPS: case O_V_HSUBPD: case O_V_ADDSUBPS: case O_V_ADDSUBPD: case O_V_DQ2PS: case O_V_TPS2DQ: case O_V_PS2DQ: case O_V_ROUNDPS: case O_V_ROUNDPD:
    case O_V_PSHUFD: case O_V_SHUFPS: case O_V_SHUFPD: case O_V_PSHUFHW: case O_V_PSHUFLW: case O_V_PSHUFB: case O_V_PALIGNR: case O_V_PSLLDQ: case O_V_PSRLDQ:
    case O_V_BLENDPS: case O_V_BLENDPD: case O_V_PBLENDW: case O_V_DPPS: case O_V_PSRLW: case O_V_PSRLD: case O_V_PSRLQ: case O_V_PSRAW: case O_V_PSRAD: case O_V_PSLLW: case O_V_PSLLD: case O_V_PSLLQ:
    case O_V_PMULHW: case O_V_PMULHUW: case O_V_PMULHRSW: case O_V_PMULUDQ: case O_V_PMULDQ: case O_V_PMADDWD: case O_V_PMADDUBSW: case O_V_PHADDSW: case O_V_PHSUBSW: case O_V_PHSUBW: case O_V_PHSUBD:
    case O_V_MPSADBW: case O_V_PSADBW: case O_V_PSIGNB: case O_V_PSIGNW: case O_V_PSIGND: case O_V_PABSB: case O_V_PABSW: case O_V_PABSD: case O_V_PACKSSWB: case O_V_PACKSSDW: case O_V_PACKUSWB: case O_V_PACKUSDW:
    case O_V_AESENC: case O_V_AESENCLAST: case O_V_AESDEC: case O_V_AESDECLAST: case O_V_PCLMULQDQ: return true;
    }
    return false;
}
static bool lanes(const Insn *i) { // dùng lại sse() cho cả hai nửa
    Insn t = *i;
    bool y = i->size == 32, by_reg = i->op >= O_V_PSRLW && i->op <= O_V_PSLLQ && i->sk != K_I;
    int d = i->d, hs = -1, ha = -1;
    if (y && !in_lane(i->op)) return false;
    if (y && by_reg) { xsrc = xs(i, 4); hs = xsrc; } // số bit chung cho hai nửa
    else if (y && i->sk != K_I) { int s = two_src(i, &hs); xsrc = s; }
    if (y && i->v != NOREG) ha = hi_get(i->v);
    if (y) t.sk = i->sk == K_I ? K_I : K_X;
    if (i->v != NOREG) { asrc = VR(i->v); vz[d] = vz[i->v]; }
    // Nửa cao trước: nó đọc nửa cao cũ của các nguồn, còn nửa thấp thì chưa bị ghi
    if (y) {
        int keep_a = asrc, keep_s = xsrc, r = hi_tmp();
        upper = r; asrc = ha; xsrc = hs;
        switch (i->op) { case O_V_MPSADBW: t.imm >>= 3; break; case O_V_SHUFPD: case O_V_BLENDPD: t.imm >>= 2; break; case O_V_BLENDPS: t.imm >>= 4; break; }
        bool ok = sse(&t);
        upper = -1; asrc = keep_a; xsrc = keep_s; t.imm = i->imm;
        if (!ok) { asrc = xsrc = -1; return false; }
        hi_put(d, r);
        vnew = 0;
    }
    bool ok = sse(&t);
    asrc = xsrc = -1;
    if (ok && !y && i->dk == K_X) hi_zero(d);
    if (y) vnew = 0;
    return ok;
}
static void vdup_g(int lg, int d, int g) { r2((A_VDUP_G & ~(31u << 16)) | (lg == 3 ? 1u << 30 : 0) | (1u << lg) << 16, d, g); }
static int part(const Insn *i, int which, int s, int shi) { return which == 0 ? VR(i->v) : which == 1 ? hi_get(i->v) : which == 2 ? s : shi; }
static void index_table(int d, int idx, int mask) { // chỉ số dword trong idx (chỉ xét các bit của mask) -> chỉ số byte cho TBL
    r2((A_VMOVI_SL24 & ~0x6000u) | (u32)mask << 5, 7, 0);                  // movi v7.4s, #mask
    r3(A_VAND, d, idx, 7);
    lit_load(7, 0x0404040404040404ull, 0x0404040404040404ull, true); r3(A_VMUL | vs(2), d, d, 7);
    lit_load(7, 0x0302010003020100ull, 0x0302010003020100ull, true); r3(A_VADD | vs(2), d, d, 7);
}
static void var_shift(int op, int d, int a, int s) { // d = a dịch từng làn theo s
    bool q = op == O_V_SLLVQ || op == O_V_SRLVQ, left = op == O_V_SLLVD || op == O_V_SLLVQ; u32 z = vs(q ? 3 : 2);
    if (!q) { // từ 32 trở lên ra 0 (hoặc bit dấu): USHL chỉ xem byte thấp có dấu, nên ép số bit về tối đa 63
        r2((A_VMOVI_SL24 & ~0x6000u) | 1u << 16 | 31u << 5, 2, 0);             // movi v2.4s, #63
        r3(A_VUMIN | z, 0, s, 2);
        if (!left) r2(A_VNEG | z, 0, 0);
        r3((op == O_V_SRAVD ? A_VSSHL : A_VUSHL) | z, d, a, 0);
        return;
    }
    mov_imm(4, 0, 63); vdup_g(3, 2, 0);
    r3(0x6e203400u | z, 2, s, 2);                                           // cmhi: số bit lớn hơn 63
    if (!left) { r2(A_VNEG | z, 0, s); s = 0; }
    r3(A_VUSHL | z, 0, a, s); r3(A_VBIC, d, 0, 2);
}
static bool vex(const Insn *i) {
    int op = i->op, d = VR(i->d), k = (int)i->imm, s, hs = -1; bool y = i->size == 32;
    hc_hold = 0;
    switch (op) {
    case O_V_ZEROUPPER: case O_V_ZEROALL:
        if (op == O_V_ZEROALL) for (int j = 0; j < 16; j++) vzero(VR(j));
        if (yzero == 0xffff) return true;
        vzero(0);
        addi(8, false, false, 0, RCPU, (i64)offsetof(Cpu, yh));
        for (int j = 0; j < 16; j += 2) if ((yzero >> j & 3) != 3) w(A_STPQ | (u32)j << 15);
        hc_forget(); yzero = 0xffff;
        return true;
    case O_V_MOV:
        if (!y) break;
        if (i->dk == K_X && i->sk == K_X) { if (i->d == i->s) return true; hi_put(i->d, hi_get(i->s)); vmov(d, VR(i->s)); vnew = vz[i->s]; return true; }
        if (i->sk == K_M) { E = ea(i, 4); pair_place(); hs = hi_tmp(); mark(); ymm_load(d, hs); hi_put(i->d, hs); return true; }
        { int t = hi_get(i->s); E = ea(i, 4); pair_place(); if (vec_acq()) { vec_two(false, VR(i->s), t); return true; } vst_rail(); mark(); w(A_STPQ | pair_off() | (u32)t << 10 | (u32)E.n << 5 | (u32)VR(i->s)); }
        return true;
    case O_V_XOR: if (i->sk == K_X && i->s == i->v) { hi_zero(i->d); vzero(d); vnew = 1; return true; } break;
    case O_V_PCMPEQB: case O_V_PCMPEQW: case O_V_PCMPEQD: if (y && i->sk == K_X && i->s == i->v) { r3(venc[op], d, 0, 0); hi_put(i->d, d); return true; } break;
    case O_V_PTEST: case O_V_TESTPS: case O_V_TESTPD: return vtest(i);
    case O_V_MOVMSKPS: case O_V_MOVMSKPD: case O_V_PMOVMSKB: {
        if (!y) break;
        int lg = op == O_V_MOVMSKPS ? 2 : op == O_V_MOVMSKPD ? 3 : 0;
        movmsk(2, hi_get(i->s), lg); movmsk(3, VR(i->s), lg);
        r3s(A_ORR, G(i->d), 3, 2, LSL, 16 >> lg);
        return true;
    }
    case O_V_PBLENDVB: case O_V_BLENDVPS: case O_V_BLENDVPD: {
        u32 z = vs(op == O_V_PBLENDVB ? 0 : op == O_V_BLENDVPS ? 2 : 3); int m = k & 15;
        if (y) {
            s = two_src(i, &hs);
            r2(A_VCMLT0 | z, 0, hi_get(m)); int hv = hi_get(i->v);
            r3(A_VBSL, 0, hs, hv); hi_put(i->d, 0);
        } else s = xs(i, 4);
        r2(A_VCMLT0 | z, 0, VR(m)); choose(d, 0, s, VR(i->v));
        if (!y) hi_zero(i->d);
        return true;
    }
    case O_V_BROADCASTB: case O_V_BROADCASTW: case O_V_BROADCASTD: case O_V_BROADCASTQ: {
        int lg = op - O_V_BROADCASTB;
        if (i->sk == K_M) { E = ea(i, lg); ld(lg, 0); vdup_g(lg, d, 0); } else vdup(lg, d, VR(i->s), 0);
        if (y) hi_put(i->d, d); else hi_zero(i->d);
        return true;
    }
    case O_V_BROADCASTF128: E = ea(i, 4); vld(4, d); hi_put(i->d, d); return true;
    case O_V_PERM2F128: {
        s = two_src(i, &hs);
        int a = k & 8 ? -1 : part(i, k & 3, s, hs), b = k & 128 ? -1 : part(i, k >> 4 & 3, s, hs);
        if (b < 0) hi_zero(i->d); else hi_put(i->d, b);                       // chỉ ghi bộ nhớ, thanh ghi a vẫn nguyên
        if (a < 0) vzero(d); else vmov(d, a);
        return true;
    }
    case O_V_INSERTF128: {
        s = xs(i, 4);
        int hv = k & 1 ? -1 : hi_get(i->v);
        if (k & 1) { hi_put(i->d, s); vmov(d, VR(i->v)); } else { hi_put(i->d, hv); vmov(d, s); }
        return true;
    }
    case O_V_EXTRACTF128:
        s = k & 1 ? hi_get(i->s) : VR(i->s);
        if (i->dk == K_M) { E = ea(i, 4); vst(4, s); return true; }
        vmov(d, s); hi_zero(i->d);
        return true;
    case O_V_PERMILPS: case O_V_PERMILPD: {
        bool pd = op == O_V_PERMILPD;
        if (y) s = two_src(i, &hs); else s = xs(i, 4);
        for (int h = y; h >= 0; h--) {
            int src = h ? hs : s, dst_ = h ? hi_tmp() : d;
            if (i->v == NOREG) {
                int m = pd ? k >> 2 * h & 3 : 0; u8 l[4] = { k & 3, k >> 2 & 3, k >> 4 & 3, k >> 6 & 3 };
                if (pd) for (int j = 0; j < 4; j++) l[j] = (u8)((m >> (j >> 1) & 1) * 2 + (j & 1));
                shuf(dst_, src, l);
            } else {
                int data = h ? hi_get(i->v) : VR(i->v);
                if (pd) { vshl(A_VSHL, 3, 0, src, 62); r2(A_VCMLT0 | vs(3), 0, 0); vdup(3, 2, data, 1); vdup(3, 3, data, 0); r3(A_VBSL, 0, 2, 3); vmov(dst_, 0); }
                else { index_table(0, src, 3); r3(A_VTBL1, dst_, data, 0); }
            }
            if (h) hi_put(i->d, dst_);
        }
        if (!y) hi_zero(i->d);
        return true;
    }
    case O_V_PERMQ: {
        s = two_src(i, &hs);
        for (int h = 1; h >= 0; h--) { int p = k >> 4 * h & 3, q = k >> (4 * h + 2) & 3, t = h ? 2 : 0; vdup(3, t, p & 2 ? hs : s, p & 1); if (q != p) ins(3, t, 1, q & 2 ? hs : s, q & 1); }
        hi_put(i->d, 2); vmov(d, 0);
        return true;
    }
    case O_V_PERMD: {
        s = two_src(i, &hs); int hv = hi_get(i->v);
        index_table(2, hv, 7); index_table(3, VR(i->v), 7);
        if (s != 1) vmov(1, s);
        vmov(0, 1); vmov(1, hs);
        r3(A_VTBL2, 2, 0, 2); r3(A_VTBL2, d, 0, 3); hi_put(i->d, 2);
        return true;
    }
    case O_V_SLLVD: case O_V_SLLVQ: case O_V_SRLVD: case O_V_SRLVQ: case O_V_SRAVD:
        if (y) { s = two_src(i, &hs); int ha = hi_get(i->v), r = hi_tmp(); var_shift(op, r, ha, hs); hi_put(i->d, r); } else s = xs(i, 4);
        var_shift(op, d, VR(i->v), s);
        if (!y) hi_zero(i->d);
        return true;
    case O_V_FMADD: case O_V_FMSUB: case O_V_FNMADD: case O_V_FNMSUB: case O_V_FMADDSUB: case O_V_FMSUBADD: {
        bool db = i->esc & 1; u32 t = db ? D22 : 0;
        if (i->esc & 2) { // một làn: các làn trên của đích giữ nguyên
            static const u32 f[4] = { 0x1f000000, 0x1f208000, 0x1f008000, 0x1f200000 }; // FMADD, FNMSUB, FMSUB, FNMADD: cộng trừ theo nghĩa của x86
            s = xs(i, db ? 3 : 2); int v = VR(i->v), m1 = i->cond == 0 ? d : v, m2 = i->cond == 1 ? d : s, ad = i->cond == 0 ? v : i->cond == 1 ? s : d;
            int r = lane(i, db);
            r3(f[op - O_V_FMADD] | t | (u32)ad << 10, r, m1, m2);
            lane_done(i, db, r); hi_zero(i->d);
            return true;
        }
        if (y) s = two_src(i, &hs); else s = xs(i, 4);
        for (int h = y; h >= 0; h--) {
            int D = h ? hi_get(i->d) : d, V = h ? hi_get(i->v) : VR(i->v), S = h ? hs : s;
            int m1 = i->cond == 0 ? D : V, m2 = i->cond == 1 ? D : S, ad = i->cond == 0 ? V : i->cond == 1 ? S : D;
            bool neg_m = op == O_V_FNMADD || op == O_V_FNMSUB, neg_a = op == O_V_FMSUB || op == O_V_FNMSUB;
            int acc = !neg_a && ad == D && op < O_V_FMADDSUB && m1 != D && m2 != D ? D : 0;
            if (op >= O_V_FMADDSUB) { // làn chẵn trừ, làn lẻ cộng; FMSUBADD thì ngược lại
                u64 e = db ? 1ull << 63 : 0x80000000ull, o = db ? 1ull << 63 : 0x8000000000000000ull; bool sub_even = op == O_V_FMADDSUB;
                if (db) lit_load(7, sub_even ? e : 0, sub_even ? 0 : o, true); else lit_load(7, sub_even ? e : o, sub_even ? e : o, true);
                r3(A_VEOR, 0, ad, 7);
            } else if (neg_a) r2(A_FNEG | t, 0, ad); else if (acc != D) vmov(0, ad);
            r3((neg_m ? 0x4ea0cc00u : 0x4e20cc00u) | t, acc, m1, m2);          // FMLS, FMLA
            if (h) hi_put(i->d, acc); else vmov(d, acc);
        }
        if (!y) hi_zero(i->d);
        return true;
    }
    case O_V_PS2PD: case O_V_CVTPH2PS: {
        u32 e = op == O_V_PS2PD ? A_FCVTL : 0x0e217800u;
        s = xs(i, y ? 4 : 3);
        if (y) { int r = hi_tmp(); r2(e | Q0, r, s); hi_put(i->d, r); }
        r2(e, d, s);
        if (!y) hi_zero(i->d);
        return true;
    }
    case O_V_DQ2PD:
        if (!y) break;
        s = xs(i, 4); { int r = hi_tmp(); vshl(A_VSSHLL | Q0, 2, r, s, 0); r2(A_SCVTF | D22, r, r); hi_put(i->d, r); }
        vshl(A_VSSHLL, 2, d, s, 0); r2(A_SCVTF | D22, d, d);
        return true;
    case O_V_PD2PS: if (!y) break; s = two_src(i, &hs); r2(A_FCVTN, 0, s); r2(A_FCVTN | Q0, 0, hs); vmov(d, 0); hi_zero(i->d); return true;
    case O_V_TPD2DQ: case O_V_PD2DQ: {
        if (!y) break;
        s = two_src(i, &hs); int r = hi_tmp();
        if (op == O_V_PD2DQ) { r2(A_FRINTI | D22, r, hs); hs = r; }
        pd2dq(r, hs);
        if (op == O_V_PD2DQ) { r2(A_FRINTI | D22, 1, s); s = 1; }
        pd2dq(d, s); ins(3, d, 1, r, 0); hi_zero(i->d);
        return true;
    }
    case O_V_PMOVSXBW: case O_V_PMOVSXBD: case O_V_PMOVSXBQ: case O_V_PMOVSXWD: case O_V_PMOVSXWQ: case O_V_PMOVSXDQ:
    case O_V_PMOVZXBW: case O_V_PMOVZXBD: case O_V_PMOVZXBQ: case O_V_PMOVZXWD: case O_V_PMOVZXWQ: case O_V_PMOVZXDQ: {
        static const u8 from[6] = { 0, 0, 0, 1, 1, 2 }, to[6] = { 1, 2, 3, 2, 3, 3 };
        if (!y) break;
        bool z = op >= O_V_PMOVZXBW; int q = op - (z ? O_V_PMOVZXBW : O_V_PMOVSXBW); u32 e = z ? A_VUSHLL : A_VSSHLL;
        s = xsm(i); int r = hi_tmp(), n = s;
        ext(r, s, s, 16 >> (to[q] - from[q])); n = r;
        for (int lg = from[q]; lg < to[q]; lg++, n = r) vshl(e, lg, r, n, 0);
        hi_put(i->d, r);
        for (int lg = from[q]; lg < to[q]; lg++, s = d) vshl(e, lg, d, s, 0);
        return true;
    }
    case O_V_COMISS: case O_V_COMISD: case O_V_TSS2SI: case O_V_TSD2SI: case O_V_SS2SI: case O_V_SD2SI: return sse(i);
    case O_V_MASKMOVD: case O_V_MASKMOVQ: case O_V_GATHER: case O_V_CVTPS2PH: case O_V_AESKEYGEN: case O_V_MASKMOV:
    case O_V_PCMPESTRM: case O_V_PCMPESTRI: case O_V_PCMPISTRM: case O_V_PCMPISTRI: return false;
    }
    if (i->dk != K_X) return y ? false : sse(i);
    return lanes(i);
}

// ---- đọc mã khách ----
static u64 page_ok[16]; static int probe_fd[2];                         // chỉ nhớ trong một lần dịch: trang có thể bị gỡ bất cứ lúc nào
static void source_pin(void) {
    jit_pinned = vm_jit_pin && (smc_on || opt_on(OPT_CPU_PAGEVM) || opt_on(OPT_CPU_PAGEHASH));
    if (jit_pinned) vm_jit_pin(true);
}
static void source_unpin(void) {
    if (jit_pinned) vm_jit_pin(false);
    jit_pinned = false;
}
static bool readable(u64 a) {
    u64 p = a >> 12; u8 b;
    if (page_ok[p & 15] == p + 1) return true;
    if (jit_pinned && opt_on(OPT_CPU_PAGEVM) && vm_jit_page) {
        int access = vm_jit_page(a);
        if (!access) { jit_note(JR_DENY); return false; }
        if (access > 0) { jit_note(JR_VM); page_ok[p & 15] = p + 1; return true; }
    }
    jit_note(JR_PROBE);
    if (write(probe_fd[1], (void *)a, 1) != 1) return false;
    if (read(probe_fd[0], &b, 1) != 1) return false;
    page_ok[p & 15] = p + 1;
    return true;
}
static u64 probe_cell(u64 a) {
    u64 v = 0;
    if (a & (WORD - 1)) {
        // Chỉ lấy gợi ý trong một trang. Nhờ nhân đọc để lỗi trang không văng ra lúc dịch.
        if (!iat_guess || (a & 4095) > 4096 - WORD || !readable(a)) return 0;
        if (write(probe_fd[1], (void *)a, WORD) != WORD || read(probe_fd[0], &v, WORD) != WORD) return 0;
    } else if (readable(a)) v = cell_read(a);
    return v && readable(v) ? v : 0;
}
static bool seen_bytes(u64 a, u32 n) { // bộ dịch vừa đọc n byte mã ở a
    for (u32 k = 0; k < ncspan; k++) {
        CacheSpan *s = &cspan[k];
        if (a >= s->at && a + n <= s->at + s->len) return true;
        if (a == s->at + s->len) { s->len += n; return true; }
    }
    if (ncspan < 64) cspan[ncspan++] = (CacheSpan){ a, n, 0 }; else nosave = true;
    return true;
}
// ---- chỗ không cần rào (cpu.rao) ----
// Rào chỉ để luồng khác thấy đúng thứ tự, nên hai loại chỗ sau thì khỏi: ngăn xếp của chính luồng này, và dữ liệu không ai ghi được (.rdata, .text).
// RBP là con trỏ khung khi bảng .pdata của chính module nói vậy (UWOP_SET_FPREG): từ hết phần mở đầu của hàm, RBP = RSP lúc đó cộng một hằng số.
#pragma weak module_at
#include "jit_ahead.h"
#pragma weak pe_dir
static struct { u64 lo, hi, at; bool yes; } frame_last, data_last;           // câu trả lời gần nhất và khoảng địa chỉ mà nó đúng. jit_drop() xóa
static u32 rd32_(u64 a) { u32 v; memcpy(&v, (void *)a, 4); return v; }
static bool rbp_frame(u64 rip) {
    if (rip - frame_last.lo < frame_last.hi - frame_last.lo) return frame_last.yes;
    frame_last.lo = frame_last.hi = 0;
    Module *m = module_at && pe_dir ? module_at(rip) : NULL; u32 n = 0;
    if (!m || m->builtin) return false;
    u64 t = (u64)pe_dir(m, 3, &n), r = rip - m->base; u32 a = 0, b = n / 12;
    if (!t) return false;
    while (a < b) { u32 k = (a + b) / 2; if (!readable(t + 12 * k) || !readable(t + 12 * k + 11)) return false; if (r >= rd32_(t + 12 * k + 4)) a = k + 1; else b = k; }
    u64 f = t + 12 * a; if (a >= n / 12 || !readable(f) || !readable(f + 11)) return false;
    if (r < rd32_(f)) { // hàm lá không có trong bảng: cả khoảng trống giữa hai hàm đều vậy
        frame_last.lo = m->base + (a && readable(f - 12) ? rd32_(f - 8) : r); frame_last.hi = m->base + rd32_(f); frame_last.yes = false;
        return false;
    }
    u64 lo_ = m->base + rd32_(f), hi = m->base + rd32_(f + 4); bool first = true;
    for (int depth = 0; depth < 8; depth++) {
        u64 u = m->base + rd32_(f + 8);
        if (u & 1 || u - m->base >= m->size - 4 || !readable(u) || !readable(u + 3)) return false;
        const u8 *h = (const u8 *)u;
        seen_bytes(f, 12); seen_bytes(u, 4);
        if (first && rip - lo_ < h[1]) return false;                    // còn trong phần mở đầu
        if (first) lo_ += h[1];
        first = false;
        if (!(h[0] >> 3 & 4)) { frame_last.yes = (h[3] & 15) == RBP; frame_last.lo = lo_; frame_last.hi = hi; return frame_last.yes; }
        f = u + 4 + 2 * ((h[2] + 1u) & ~1u);                             // khúc tách rời của một hàm: hỏi khúc cha
        if (f - m->base >= m->size - 12 || !readable(f) || !readable(f + 11)) return false;
    }
    return false;
}
static bool fixed_data(u64 a) { // địa chỉ nằm trong đoạn không ghi được của một module
    if (a - data_last.lo < data_last.hi - data_last.lo) return data_last.yes && seen_bytes(data_last.at, 40);
    Module *m = module_at ? module_at(a) : NULL;
    if (!m || m->builtin || !readable(m->base) || rd32_(m->base) << 16 != 0x5a4d0000u) return false;
    u64 h = m->base + rd32_(m->base + 0x3c);
    if (h - m->base > 4096 - 512 || !readable(h + 24)) return false;
    u32 n = rd32_(h + 4) >> 16; u64 s = h + 24 + (rd32_(h + 20) & 0xffff);
    for (u32 k = 0; k < n && s + 40 * k + 40 <= m->base + 4096; k++) {
        u64 q = s + 40 * k, v = m->base + rd32_(q + 12); u32 fl = rd32_(q + 36);
        if (a - v >= rd32_(q + 8)) continue;
        data_last.lo = v; data_last.hi = v + rd32_(q + 8); data_last.at = q; data_last.yes = !(fl >> 31) && fl >> 30 & 1;
        if (!data_last.yes) return false;
        seen_bytes(q, 40);
        return true;
    }
    return false;
}
// Một hàm "kín" khi không lệnh nào của nó lấy địa chỉ một ô trên ngăn xếp (LEA từ RSP hay con trỏ khung, MOV r, RSP, PUSH RSP...): không luồng nào khác biết
// các ô đó ở đâu. Hàm không kín thì biến cục bộ của nó có thể là cờ mà luồng khác bật (Event, WaitGroup trên ngăn xếp), nên đọc ghi vẫn phải giữ thứ tự.
typedef struct { u64 lo, hi, unwind; u32 prolog; bool leaf, fp, odd; } Fn;    // odd: khúc tách rời hoặc có bộ xử lý ngoại lệ, tức là còn mã khác dùng chung khung
static Fn fn_last; static struct { u64 lo; u32 len; bool calm; } calm_memo[1024]; static u64 calm_hits;
static const Fn *fn_at(u64 rip) {
    if (rip - fn_last.lo < fn_last.hi - fn_last.lo) return &fn_last;
    Module *m = module_at && pe_dir ? module_at(rip) : NULL; u32 n = 0;
    fn_last = (Fn){ 0 };
    if (!m || m->builtin) return NULL;
    u64 t = (u64)pe_dir(m, 3, &n), r = rip - m->base; u32 a = 0, b = n / 12;
    if (!t || !b) return NULL;
    while (a < b) { u32 k = (a + b) / 2; if (!readable(t + 12 * k) || !readable(t + 12 * k + 11)) return NULL; if (r >= rd32_(t + 12 * k + 4)) a = k + 1; else b = k; }
    u64 f = t + 12 * a; if (a >= n / 12 || !readable(f) || !readable(f + 11)) return NULL;
    if (r < rd32_(f)) { // khoảng trống giữa hai hàm: hàm lá
        if (!a || !readable(f - 12)) return NULL;
        fn_last = (Fn){ .lo = m->base + rd32_(f - 8), .hi = m->base + rd32_(f), .leaf = true };
        return &fn_last;
    }
    u64 u = m->base + rd32_(f + 8); if (u & 1 || u - m->base >= m->size - 4 || !readable(u) || !readable(u + 3)) return NULL;
    const u8 *h = (const u8 *)u;
    fn_last = (Fn){ .lo = m->base + rd32_(f), .hi = m->base + rd32_(f + 4), .unwind = u, .prolog = h[1], .fp = (h[3] & 15) == RBP, .odd = (h[0] >> 3) != 0 };
    return &fn_last;
}
static bool only_restores(u64 p, u64 hi) { // sau LEA r11, [rsp + n]: r11 chỉ để nạp lại thanh ghi đã cất rồi trả RSP về
    Insn i;
    for (int k = 0; k < 24 && p < hi && decode((void *)p, p, &i); k++, p += i.len) {
        if (i.op == O_RET || i.op == O_JMP) return true;
        if (i.op == O_CALL || i.op == O_JCC || i.op == O_LEA || i.index == R11 || (i.dk == K_M && i.base == R11)) return false;
        if (i.sk == K_R && i.s == R11 && !(i.op == O_MOV && i.dk == K_R && i.d == RSP)) return false;
        if (i.op == O_PUSH) return false;
    }
    return false;
}
static bool scan_calm(const Fn *f) {
    if (f->odd || f->hi - f->lo > 16384) return false;
    for (u64 p = f->lo & ~4095ull; p < f->hi + 16; p += 4096) if (mutable_code(p) || !readable(p)) return false;
    bool freed = false; Insn i;
    for (u64 p = f->lo; p < f->hi; p += i.len) {
        if (*(const u8 *)p == 0xcc) { i.len = 1; continue; }
        if (!decode((void *)p, p, &i)) return false;
        bool pro = p - f->lo < f->prolog, fp = f->fp && !pro;
        #define HOT(r) ((r) == RSP || (fp && (r) == RBP))
        if (i.op == O_LEA) {
            if (HOT(i.index) || (HOT(i.base) && i.d != RSP && !(f->fp && pro && i.d == RBP) && !(i.d == R11 && only_restores(p + i.len, f->hi)))) return false;
        } else {
            if (i.sk == K_R && HOT(i.s) && !(i.op == O_MOV && i.dk == K_R && (i.d == RSP || (f->fp && pro && i.d == RBP)))) return false;
            if (i.v == RSP && i.vex) return false;
            if (i.dk == K_R && HOT(i.d) && (i.op == O_PUSH || i.op == O_XCHG || i.op == O_XADD || i.op == O_CMPXCHG)) return false;
            if (i.op == O_ENTER) return false;
        }
        #undef HOT
        if ((i.op == O_JCC || i.op == O_JRCXZ || i.op == O_LOOP || i.op == O_LOOPE || i.op == O_LOOPNE) && i.imm - f->lo >= f->hi - f->lo) return false; // khúc lạnh nằm ở nơi khác
        if (i.op == O_JMP && i.sk == K_I && i.imm - f->lo >= f->hi - f->lo && !freed && f->prolog) return false;
        freed = i.op == O_POP || (i.dk == K_R && i.d == RSP);
    }
    return true;
}
static bool fn_calm(const Fn *f) {
    u32 k = (u32)((f->lo * 0x9e3779b97f4a7c15ull) >> 54), len = (u32)(f->hi - f->lo);
    if (calm_memo[k].lo != f->lo || calm_memo[k].len != len) { bool y = scan_calm(f); calm_memo[k].lo = f->lo; calm_memo[k].len = len; calm_memo[k].calm = y; }
    return calm_memo[k].calm;
}
static bool saved_slot(const Fn *f, const Insn *i) { // nạp lại thanh ghi từ đúng ô mà phần mở đầu đã cất (UWOP_SAVE_NONVOL, UWOP_SAVE_XMM128)
    if (i->sk != K_M || i->index != NOREG || i->base != RSP || !(i->dk == K_R ? i->op == O_MOV && i->size == 8 : i->dk == K_X && i->op == O_V_MOV && i->size == 16)) return false;
    const u8 *h = (const u8 *)f->unwind; if (f->leaf || h[3] & 15 || !readable(f->unwind + 4 + 2 * h[2])) return false;
    for (u32 k = 0; k < h[2]; ) {
        const u8 *q = h + 4 + 2 * k; u32 op = q[1] & 15, info = q[1] >> 4, w1 = 0; bool more = op == 4 || op == 8 || op == 1;
        if (more && k + 1 < h[2]) w1 = q[2] | (u32)q[3] << 8;
        if (((op == 4 && i->dk == K_R && (u64)i->disp == 8ull * w1) || (op == 8 && i->dk == K_X && (u64)i->disp == 16ull * w1)) && info == i->d) { seen_bytes(f->unwind, 4 + 2u * h[2]); return true; }
        k += op == 1 ? 2 + (info != 0) : op == 4 || op == 8 || op == 6 ? 2 : op == 5 || op == 9 ? 3 : 1;
    }
    return false;
}
// Những ô mà chính khối này vừa đẩy xuống bằng PUSH hay CALL, tính tới khi có lệnh lấy địa chỉ ngăn xếp: tham số của hàm vừa gọi, địa chỉ về...
static u8 fresh[MAXI];
static void find_fresh(void) {
    i64 sp = 0, top = 0, bp = 0; bool have = true, bp_ok = false;            // [sp, top) là phần vừa đẩy
    for (int k = 0; k < n_in; k++) {
        const Insn *i = &in[k]; bool m = i->dk == K_M || (i->sk == K_M && i->op != O_LEA); u32 wr = gpr_writes(i);
        int b = i->base == RSP ? 1 : i->base == RBP && bp_ok ? 2 : 0;
        fresh[k] = 0;
        if (m && have && b && i->index == NOREG && !i->seg && i->a32 < 2) { i64 a = (b == 1 ? sp : bp) + i->disp; fresh[k] = a >= sp && a + (i->msize ? i->msize : i->size) <= top; }
        bool link = i->op == O_MOV && i->dk == K_R && i->d == RBP && i->sk == K_R && i->s == RSP && i->size == WORD;
        if ((i->op == O_LEA && (b || i->index == RSP || i->index == RBP) && i->d != RSP) || (i->sk == K_R && (i->s == RSP || (i->s == RBP && bp_ok)) && !link && !(i->dk == K_R && i->d == RSP)) || i->op == O_NATIVE || i->op == O_PUSHA || i->op == O_ENTER) have = false;
        if (i->op == O_PUSH) { if (i->dk == K_R && (i->d == RSP || (i->d == RBP && bp_ok))) have = false; sp -= i->size; if (i->size != (int)WORD) have = false; }
        else if (i->op == O_CALL) sp -= (i64)WORD;
        else if (i->op == O_POP) { if (i->dk == K_M || i->d == RSP || i->size != (int)WORD) have = false; sp += i->size; if (top < sp) top = sp; }
        else if (i->dk == K_R && i->d == RSP && (i->op == O_ADD || i->op == O_SUB) && i->sk == K_I) { sp += i->op == O_ADD ? (i64)i->imm : -(i64)i->imm; if (i->op == O_SUB || top < sp) top = sp; }
        else if (wr >> RSP & 1) have = false;
        if (link) bp = sp, bp_ok = true; else if (wr >> RBP & 1) bp_ok = false;
    }
}
static bool private_at(const Insn *i) {
    if (order_now == MARK_ORDERED || strict || i->seg) return false;
    if (!tso) return i->base == RSP;
    if (i >= in && i < in + n_in && fresh[i - in]) { calm_hits++; return true; }
    if (i->a32) return false;
    if (i->base == RSP || i->base == RBP) {
        u64 pc = at[i >= in && i < in + n_in ? i - in : cur]; const Fn *f = fn_at(pc);
        if (!f || (i->base == RBP && !rbp_frame(pc))) return false;
        if (pc - f->lo >= f->prolog || f->leaf) {
            if (fn_calm(f)) { if (!seen_bytes(f->lo, (u32)(f->hi - f->lo))) return false; }
            else if (f->leaf || !saved_slot(f, i)) return false;
        }
        calm_hits++;
        return true;
    }
    if (i->base == NOREG && i->index == NOREG && i->dk != K_M && !i->lock && fixed_data((u64)i->disp)) { calm_hits++; return true; }
    return false;
}
// Không suy cờ hay làn chết từ mã có thể thay đổi sau khi dịch.
static bool mutable_window(u64 a) {
    return mutable_code(a) || ((a & 4095) > 4080 && mutable_code(a + 15));
}
static bool fetch(u64 a, Insn *i) {
    if (mutable_window(a)) return false;
    if (!readable(a)) { nosave = true; return false; }
    if ((a & 4095) <= 4096 - 16 || readable(a + 16)) { if (decode((void *)a, a, i)) return seen_bytes(a, i->len); nosave = true; return false; }
    nosave = true;
    u8 t[32] = { 0 }; u64 left = 4096 - (a & 4095);                     // lệnh nằm sát trang không đọc được
    memcpy(t, (void *)a, left);
    return decode(t, a, i) && i->len <= left;
}

// Chỉ thay ANDS + B.cond bằng CBZ/CBNZ khi cả hai đường ghi cờ ngay.
static bool kills_flags(u64 pc, Slot *dep) {
    Insn i;
    if (block_rip + (u64)(i64)(i32)(pc - block_rip) != pc ||
        !fetch(pc, &i) || i.lock || i.rep || i.vex || i.dk != K_R ||
        (i.sk != K_R && i.sk != K_I) || i.size < 4) return false;
    *dep = (Slot){ (u16)(ep - start + 1), N_NONE, i.len, (i32)(pc - block_rip) };
    switch (i.op) {
    case O_ADD: case O_SUB: case O_CMP: case O_TEST: case O_OR: case O_AND: case O_XOR: return true;
    default: return false;
    }
}
static bool zero_edge(const Insn *i) {
    if (wow_on || i->lock || i->dk != K_R || i->sk != K_R || i->size < 4 ||
        LO != LZ || !next_jcc() || in[cur + 1].cond >> 1 != 2) return false;
    const Insn *j = &in[cur + 1];
    Slot a, b;
    if (j->imm <= at[cur + 1] || nslot + 2 >= MAXI * 4 ||
        !kills_flags(j->imm, &a) || !kills_flags(at[cur + 1] + j->len, &b)) return false;
    // jit_drop xét cả hai lệnh đã dùng để chứng minh. Mốc Jcc cùng host sẽ đứng cuối cho find_slot.
    slot[nslot++] = a;
    slot[nslot++] = b;
    return true;
}

// Khối động chỉ có một dải liên tiếp. Chụp trước khi giải mã để không
// bao giờ gắn bản dịch của bộ byte này với phép kiểm của bộ byte khác.
static struct {
    _Atomic u64 *stamp[2];
    u64 version[2], base;
    u8 bytes[144];
    unsigned count, len;
    bool compare;
} smc;
static bool fetch_body(u64 a, Insn *i) {
    if (!smc.count && !mutable_window(a)) return fetch(a, i);
    if (!smc.count && !mutable_code(a) && readable(a)) {
        // Đuôi trang RX sát RWX nhưng lệnh vẫn nằm trọn trong RX.
        u8 tail[32] = {0};
        unsigned avail = 4096 - (unsigned)(a & 4095);
        memcpy(tail, (void *)a, avail);
        if (decode(tail, a, i) && i->len <= avail) return seen_bytes(a, i->len);
    }
    if (!smc.count && n_in) return false;
    if (smc.len >= 128 || (smc.count && (a >> 12) != (smc.base >> 12))) return false;
    if (!readable(a)) return false;
    unsigned left = 4096 - (unsigned)(a & 4095);
    unsigned n = left >= 16 || readable(a + left) ? 16 : left;
    if (!smc.count) smc.base = a;
    // Chỉ chạm trang kế khi bản chụp thực sự cần byte ở đó.
    u8 buf[32] = {0};
    for (u64 p = a >> 12; p <= (a + n - 1) >> 12; p++) {
        if (p != a >> 12) {
            memcpy(buf, (void *)a, left);
            if (decode(buf, a, i) && i->len <= left) {
                n = left;
                break;
            }
        }
        if (!mutable_code(p << 12)) continue;
        if (smc.count && p == smc.base >> 12) continue;
        bool compare;
        unsigned k = smc.count;
        if (k >= 2) break;
        smc.stamp[k] = vm_smc_watch(p << 12, &smc.version[k], &compare);
        if (!smc.stamp[k]) return false;
        smc.compare |= compare;
        smc.count++;
    }
    if (!smc.count) return fetch(a, i);
    nosave = true;
    memcpy(buf, (void *)a, n);
    if (!decode(buf, a, i) || i->len > n || !i->len) return false;
    memcpy(smc.bytes + smc.len, buf, i->len);
    smc.len += i->len;
    return true;
}

// x0..x3 là thanh ghi tạm. ADR trỏ vào chính đầu khối kể cả khi cpu.tach di chuyển nó.
static void smc_guard(void) {
    if (!smc.count) return;
    w(A_ADR | 1);
    lit_load(0, smc.base, 0, false);
    w(A_MOVZ | 2);
    for (unsigned k = 0; k < smc.count; k++) {
        lit_load(TA, (u64)smc.stamp[k], 0, false);
        r2(0xc8dffc00u, TB, TA); // LDAR X17,[X16]
        lit_load(TA, smc.version[k], 0, false);
        r3(A_SUBS | SF(8), ZR, TA, TB);
        jump_cold(bcond(NE), st_stale);
    }
    if (!smc.compare) return;
    w(A_MOVZ | 1u << 5 | 2);
    for (unsigned off = 0; off < smc.len; ) {
        unsigned left = smc.len - off;
        unsigned lg = left >= 8 ? 3 : left >= 4 ? 2 : left >= 2 ? 1 : 0;
        u64 expected = 0;
        memcpy(&expected, smc.bytes + off, 1u << lg);
        w(A_LDST_U | lg << 30 | 1u << 22 | (off >> lg) << 10 | TB);
        lit_load(TA, expected, 0, false);
        r3(A_SUBS | SF(8), ZR, TA, TB);
        jump_cold(bcond(NE), st_stale);
        off += 1u << lg;
    }
}

static bool ends(const Insn *i);
// Cờ mà mã ở rip chắc chắn đọc trước khi ghi. Ngược với live_at(): không chắc thì coi là không
static u8 asks_at(u64 rip) {
    u8 ask = 0, open = LALL;
    Insn i;
    for (int k = 0; k < 8 && open; k++) {
        if (mutable_window(rip)) return ask | open;
        if (!fetch(rip, &i)) break;
        ask |= flag_use(&i) & open; open &= ~flag_def(&i);
        rip += i.len;
        if (i.op == O_JMP && i.sk == K_I) rip = i.imm; else if (ends(&i) || i.op == O_JCC) break;
    }
    return ask;
}
static bool ret_flags, ret_flags_new;                                   // có mã nhận kết quả của hàm qua cờ (hợp ngữ, bộ giải nén): RET phải giữ cờ. new: vừa thấy, cần bỏ mã đã dịch

// Cờ nào còn được đọc nếu chạy tiếp từ rip. Chỉ nhìn vài lệnh; không chắc thì coi là còn.
static u8 live_at(u64 rip, int depth) {
    u8 live = 0, open = LALL;
    Insn i;
    for (int k = 0; k < 16 && open; k++) {
        if (!fetch(rip, &i)) return live | open;
        live |= flag_use(&i) & open; open &= ~flag_def(&i);
        rip += i.len;
        switch (i.op) {
        case O_RET: return ret_flags ? live | open : live;
        case O_CALL: return i.sk == K_I ? live | (asks_at(i.imm) & open) : live;
        case O_NATIVE: case O_UD2: case O_INT3: case O_RETF: return live;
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
    case O_JMP: case O_CALL: case O_RET: case O_NATIVE: case O_UD2: case O_INT3: case O_JRCXZ: case O_LOOP: case O_LOOPE: case O_LOOPNE: case O_RETF: return true;
    default: return false;
    }
}

// Từ những làn còn sống sau lệnh i (p: bit 32..63, q: bit 64..127) suy ra trước lệnh đó. Không chắc thì coi là còn sống.
static void lanes_before(const Insn *i, u32 *p, u32 *q) {
    u32 d = i->dk == K_X ? 1u << i->d : 0, s = i->sk == K_X ? 1u << i->s : 0, tp = *p & d, tq = *q & d;
    int op = i->op;
    if (!op_is_vec(op)) {
        switch (op) {
        case O_FXSAVE: case O_FXRSTOR: case O_XSAVE: case O_XRSTOR: case O_DIV: case O_IDIV: case O_CPUID: case O_XGETBV: case O_MMX: *p = *q = 0xffff;
        }
        return;
    }
    if (i->vex) { *p = *q = 0xffff; return; }
#define KEEP(b, m) (b) = ((b) & ~d) | (m)
    switch (op) {
    case O_V_ADDSS: case O_V_SUBSS: case O_V_MULSS: case O_V_DIVSS: case O_V_MINSS: case O_V_MAXSS: case O_V_SQRTSS: case O_V_RCPSS: case O_V_RSQRTSS: case O_V_CMPSS: case O_V_ROUNDSS:
    case O_V_COMISS: case O_V_TSS2SI: case O_V_SS2SI: case O_V_SI2SS: return; // chỉ đụng làn 0
    case O_V_ADDSD: case O_V_SUBSD: case O_V_MULSD: case O_V_DIVSD: case O_V_MINSD: case O_V_MAXSD: case O_V_CMPSD: case O_V_COMISD: case O_V_TSD2SI: case O_V_SD2SI: *p |= d | s; return;
    case O_V_SQRTSD: case O_V_ROUNDSD: KEEP(*p, s); return;
    case O_V_SS2SD: case O_V_SI2SD: KEEP(*p, 0); return;
    case O_V_SD2SS: *p |= s; return;
    case O_V_MOVSS: if (i->sk == K_M) { KEEP(*p, 0); KEEP(*q, 0); } return;
    case O_V_MOVSD: if (i->dk == K_M) *p |= s; else { KEEP(*p, tp ? s : 0); if (i->sk == K_M) KEEP(*q, 0); } return;
    case O_V_MOVQ: if (i->dk == K_M) *p |= s; else { KEEP(*p, tp ? s : 0); KEEP(*q, 0); } return;
    case O_V_MOVD: if (i->sk == K_X) { if (i->size == 8) *p |= s; } else { KEEP(*p, 0); KEEP(*q, 0); } return;
    case O_V_MOV: if (i->dk == K_M) *p |= s, *q |= s; else { KEEP(*p, tp ? s : 0); KEEP(*q, tq ? s : 0); } return;
    case O_V_SQRTPS: case O_V_DQ2PS: case O_V_TPS2DQ: case O_V_PS2DQ: KEEP(*p, tp ? s : 0); KEEP(*q, tq ? s : 0); return;
    case O_V_XOR: if (i->sk == K_X && i->s == i->d) { KEEP(*p, 0); KEEP(*q, 0); return; } // fall through
    case O_V_AND: case O_V_ANDN: case O_V_OR: case O_V_ADDPS: case O_V_SUBPS: case O_V_MULPS: case O_V_DIVPS: case O_V_MINPS: case O_V_MAXPS: case O_V_CMPPS:
    case O_V_PADDD: case O_V_PSUBD: case O_V_PCMPEQD: case O_V_PCMPGTD: if (tp) *p |= s; if (tq) *q |= s; return;
    case O_V_PSHUFD: case O_V_PD2PS: KEEP(*p, s); KEEP(*q, s); return;
    case O_V_PS2PD: case O_V_DQ2PD: KEEP(*p, s); KEEP(*q, 0); return;
    case O_V_UNPCKLPS: case O_V_UNPCKLQ: *p |= d | s; KEEP(*q, 0); return;
    }
#undef KEEP
    *p |= d | s | 1; *q |= d | s | 1;                                       // vài lệnh đọc ngầm XMM0
}

// XMM nào còn bị đọc bit 32..127 nếu chạy tiếp từ rip (mặt nạ như lanes_before). Đi theo mọi nhánh trong tầm `lane_budget` lệnh; quá tầm, gặp lời gọi hay RET
// thì coi là còn. Quay lại một đoạn đang xét dở thì đường đó không đọc thêm gì mới, nên tính là không.
static u64 lane_path[8]; static int lane_budget;
static void lanes_from(u64 rip, int depth, u32 *p, u32 *q) {
    Insn b[20]; int n = 0; u32 P = 0xffff, Q = 0xffff;
    for (int k = 0; k < depth; k++) if (lane_path[k] == rip) { *p = *q = 0; return; }
    *p = *q = 0xffff;
    if (depth == 8) return;
    lane_path[depth] = rip;
    for (;;) {
        if (n == 20) { lanes_from(rip, depth + 1, &P, &Q); break; }
        if (lane_budget-- <= 0 || !fetch(rip, &b[n])) return;
        const Insn *i = &b[n]; rip += i->len;
        if (i->op == O_JMP && i->sk == K_I) { rip = i->imm; continue; }
        if (i->op == O_JCC) {
            u32 a, c;
            lanes_from(i->imm, depth + 1, &P, &Q);
            if ((P & Q) == 0xffff) break;
            lanes_from(rip, depth + 1, &a, &c); P |= a; Q |= c;
            break;
        }
        if (ends(i)) break;
        n++;
    }
    while (n--) lanes_before(&b[n], &P, &Q);
    *p = P; *q = Q;
}
static u32 regs_before(const Insn *i, u32 live) { // thanh ghi thường còn sống trước lệnh i, khi sau nó còn `live`
    if (i->dk == K_M || (i->sk == K_M && i->op != O_LEA) || i->lock || i->rep) return 0xffff;
    u32 s = i->sk == K_R || i->sk == K_H ? 1u << i->s : 0, d = i->dk == K_R || i->dk == K_H ? 1u << i->d : 0, full = i->dk == K_R && i->size >= 4 ? d : 0;
    switch (i->op) {
    case O_MOV: case O_MOVZX: case O_MOVSX: return (live & ~full) | s | (d & ~full);
    case O_LEA: return (live & ~full) | (d & ~full) | (i->base == NOREG ? 0 : 1u << i->base) | (i->index == NOREG ? 0 : 1u << i->index);
    case O_ADD: case O_OR: case O_AND: case O_SUB: case O_XOR: case O_CMP: case O_TEST: case O_INC: case O_DEC: case O_NOT: case O_NEG: case O_IMUL2: case O_CMOV: case O_SETCC: case O_BSWAP: return live | s | d;
    case O_IMUL3: return (live & ~full) | s | (d & ~full);
    case O_SHL: case O_SAL: case O_SHR: case O_SAR: case O_ROL: case O_ROR: return live | s | d;
    case O_MUL: case O_IMUL: return i->size < 4 ? live | s | d | 5 : (live & ~5u) | d | 1; // d là số nhân; RAX vào, RDX:RAX ra
    case O_CWD: case O_CBW: return live | 5;
    case O_NOP: return live;
    }
    return op_is_vec(i->op) ? live | s | d : 0xffff;
}

// ---- dịch một khối ----
u32 jit_loop_words;                                                     // số lệnh của một vòng lặp quay về đầu khối, kể cả hai lệnh dò dừng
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
    case O_ANDN: case O_BEXTR: case O_BLSI: case O_BLSMSK: case O_BLSR: case O_BZHI: case O_PDEP: case O_PEXT: case O_RORX: case O_SARX: case O_SHLX: case O_SHRX: case O_ADCX: case O_ADOX: return 1u << i->d;
    case O_MULX: return 1u << i->d | 1u << i->v;
    default: return !op_is_vec(i->op) ? 0xffff : i->dk == K_R ? 1u << i->d : 0;
    }
}
static void track(const Insn *i) { // cập nhật gz, vz sau một lệnh
    u32 m = gpr_writes(i);
    for (; m; m &= m - 1) gz[__builtin_ctz(m)] = 0;
    if (gnew && i->dk == K_R) gz[i->d] = gnew;
    if (i->op == O_FXRSTOR || i->op == O_XRSTOR || i->op == O_MMX || i->op == O_V_PCMPESTRM || i->op == O_V_PCMPISTRM || i->op == O_V_GATHER || i->op == O_V_ZEROALL) memset(vz, 0, sizeof vz);
    else if (op_is_vec(i->op) && i->dk == K_X) vz[i->d] = vnew;
    gnew = vnew = 0;
}
static bool leaves(int op) { return op == O_NATIVE || op == O_UD2 || op == O_INT3 || op == O_RETF || op == O_LOOP || op == O_LOOPE || op == O_LOOPNE; }
// Phát mã cho các lệnh trong in[]. Với vòng lặp thì chạy hai lượt: lượt đầu (scout) chỉ để đếm
// ---- vòng chép, xóa, dò bộ nhớ viết trong chương trình (cpu.chep) ----
// Nhận theo hình dạng: một vòng tự quay về đầu, chỉ gồm một lượt đọc và/hoặc một lượt ghi với bước bằng đúng cỡ phần tử, vài biến đếm cộng hằng số, và một
// phép so để thoát. Trước vòng ấy đặt một đoạn làm phần lớn số lượt bằng NEON rồi để vòng gốc làm nốt ít nhất một lượt cuối. Nhờ vậy cờ, thanh ghi tạm và
// mọi giá trị lúc ra khỏi vòng do chính vòng gốc sinh ra.
//   - Mỗi miếng nằm trọn trong một trang ở cả hai phía, nên nếu vấp trang cấm thì vấp ở đúng phần tử đầu miếng, và các biến đếm lúc đó đúng bằng số lượt đã xong.
//   - Đích đi trước nguồn dưới 32 byte là cách lặp mẫu: để nguyên vòng gốc.
//   - Khi giữ TSO: miếng 8 byte thẳng hàng, mỗi miếng là một lượt đọc ghi nguyên vẹn và có rào giữa các miếng, nên luồng khác chỉ thấy những thứ tự mà x86 cho phép.
typedef struct { int kind, e, ld, st, flag, a, asz, cc; i64 as, ab; bool bi; u64 b; int n; struct { u8 r, sz, at; i64 step; } ind[4]; } Bulk; // kind: 1 chép, 2 đổ đầy, 3 dò
static Bulk bulk;
static i64 bulk_step(const Bulk *q, int r) { for (int k = 0; k < q->n; k++) if (q->ind[k].r == r) return q->ind[k].step; return 0; }
static bool bulk_line(const Bulk *q, const Insn *i) { // địa chỉ của i tiến đúng e byte mỗi vòng
    if (i->seg || i->a32 || i->base == NOREG) return false;
    for (int k = 0; k < q->n; k++) if ((q->ind[k].r == i->base || q->ind[k].r == i->index) && q->ind[k].sz != 8) return false;
    i64 t = bulk_step(q, i->base); if (i->index != NOREG) t += bulk_step(q, i->index) << i->scale;
    return t == q->e;
}
static bool bulk_match(int n, int cc) { // in[0..n-1] là thân vòng, lệnh cuối là nhánh quay về đầu
    Bulk q = { .ld = -1, .st = -1, .flag = -1 };
    if (!idiom || strict || n < 3 || n > 9) return false;
    int cmp = -1; u32 wrote = 0;
    for (int k = 0; k < n - 1; k++) {
        const Insn *i = &in[k]; i64 step = 0; bool mem = i->dk == K_M || (i->sk == K_M && i->op != O_LEA);
        if (i->lock || i->vex || i->rep > 1 + 2 * (i->op == O_V_MOV)) return false;
        if (i->op == O_NOP) continue;
        if (!mem && i->dk == K_R && i->size >= 4 && ((i->sk == K_I && (i->op == O_ADD || i->op == O_SUB)) || i->op == O_INC || i->op == O_DEC || (i->op == O_LEA && i->base == i->d && i->index == NOREG && !i->a32 && !i->seg))) {
            step = i->op == O_INC ? 1 : i->op == O_DEC ? -1 : i->op == O_LEA ? i->disp : i->op == O_SUB ? -(i64)i->imm : (i64)i->imm;
            if (!step || step > 64 || step < -64 || q.n == 4 || wrote >> i->d & 1 || i->d == RSP) return false;
            q.ind[q.n].r = i->d; q.ind[q.n].sz = i->size; q.ind[q.n].at = (u8)k; q.ind[q.n++].step = step; wrote |= 1u << i->d;
            if (i->op != O_LEA) q.flag = k;
        } else if (i->op == O_CMP) { if (cmp >= 0) return false; cmp = q.flag = k; }
        else if (i->sk == K_M && q.ld < 0 && q.st < 0 && ((i->dk == K_R && (i->op == O_MOVZX || (i->op == O_MOV && i->size >= 4))) || (i->dk == K_X && i->op == O_V_MOV && i->size == 16))) {
            if (i->dk == K_R) { if (wrote >> i->d & 1 || i->d == RSP) return false; wrote |= 1u << i->d; }
            q.ld = k;
        } else if (i->dk == K_M && q.st < 0 && ((i->op == O_MOV && (i->sk == K_R || i->sk == K_I)) || (i->op == O_V_MOV && i->sk == K_X && i->size == 16))) q.st = k;
        else return false;
    }
    const Insn *l = q.ld < 0 ? NULL : &in[q.ld], *t = q.st < 0 ? NULL : &in[q.st], *c = cmp < 0 ? NULL : &in[cmp];
    q.cc = cc;                                                          // nhánh cuối thân có thể đã bị đổi chiều khi chép thân thêm vài lần
    if (q.flag < 0) return false;
    if (t) {
        q.e = t->msize; if (q.e != 1 && q.e != 2 && q.e != 4 && q.e != 8 && q.e != 16) return false;
        q.kind = l ? 1 : 2;
        if (l && (l->msize != q.e || t->sk != l->dk || t->s != l->d || !bulk_line(&q, l) || (l->dk == K_R && (l->d == l->base || l->d == l->index || l->d == t->base || l->d == t->index)))) return false;
        if (!l && t->sk == K_R && wrote >> t->s & 1) return false;
        if (!bulk_line(&q, t)) return false;
    } else {
        return false;                                                       // vòng dò (strlen) để tắt: jit_diff đạt, nhưng chưa chạy lại đủ phép thử với chương trình thật
        if (l || !c || (c->dk != K_M && c->sk != K_M)) return false;
        q.kind = 3; q.e = c->msize; q.ld = cmp;
        if ((q.e != 1 && q.e != 2 && q.e != 4) || c->size != q.e || q.flag != cmp || q.cc != 5 || c->dk == K_H || c->sk == K_H || !bulk_line(&q, c)) return false;
        int r = c->dk == K_R ? c->d : c->sk == K_R ? c->s : -1;
        if (r >= 0 && wrote >> r & 1) return false;
    }
    if (tso && q.e >= 8) return false;
    for (int k = 0; k < q.n; k++) if (q.ind[k].step * (32 / q.e) > 4095 || q.ind[k].step * (32 / q.e) < -4095) return false;
    if (q.kind != 3) { // số lượt còn lại
        const Insn *f = &in[q.flag];
        if (f->op == O_CMP) {
            if (f->dk != K_R || (f->sk != K_R && f->sk != K_I) || f->size < 4) return false;
            int a = f->d; bool swap = false;
            if (!bulk_step(&q, a)) { if (f->sk != K_R || q.cc != 5) return false; a = f->s; swap = true; }
            q.a = a; q.asz = f->size; q.bi = !swap && f->sk == K_I; q.b = swap ? f->d : f->sk == K_I ? f->imm : f->s;
            if (!q.bi && wrote >> q.b & 1) return false;
        } else { if (q.cc != 5) return false; q.a = f->d; q.asz = f->size; q.bi = true; q.b = 0; }
        q.as = bulk_step(&q, q.a);
        i64 m = q.as < 0 ? -q.as : q.as;
        if (!m || m & (m - 1) || (q.cc != 5 && ((q.cc != 2 && q.cc != 12) || q.as < 0))) return false;
        for (int k = 0; k < q.n; k++) if (q.ind[k].r == q.a) { if (q.ind[k].at <= q.flag) q.ab = q.as; if (q.ind[k].sz != q.asz && q.ind[k].sz != 8) return false; }
    }
    bulk = q;
    return true;
}
static void bulk_addr(int d, const Insn *i, int k) { // địa chỉ mà lệnh thứ k của thân sẽ dùng ở lượt sắp tới
    i64 off = i->disp;
    for (int j = 0; j < bulk.n; j++) if (bulk.ind[j].at < k) { if (bulk.ind[j].r == i->base) off += bulk.ind[j].step; if (bulk.ind[j].r == i->index) off += bulk.ind[j].step << i->scale; }
    if (i->index != NOREG) r3s(A_ADD | SF(8), d, G(i->base), G(i->index), LSL, i->scale); else mov(8, d, G(i->base));
    if (off) add_const(8, d, d, off);
}
static void bulk_slot(int k) { // lỗi trang ở đây là của lệnh thứ k; nếu biến đếm đã đổi trước lệnh đó thì báo ở đầu vòng, nơi trạng thái vẫn đúng để chạy lại
    bool early = false; for (int j = 0; j < bulk.n; j++) early |= bulk.ind[j].at < k;
    if (k == bulk.st && bulk.ld >= 0 && in[bulk.ld].dk == K_R && in[bulk.ld].op == O_MOV && in[bulk.ld].size < 4) early = true;
    slot[nslot++] = (Slot){ (u16)(ep - start), N_NONE, in[early ? 0 : k].len, early ? 0 : (i32)(at[k] - block_rip) };
}
static void bulk_count(int times) { for (int j = 0; j < bulk.n; j++) { i64 v = bulk.ind[j].step * times; addi(bulk.ind[j].sz, v < 0, false, G(bulk.ind[j].r), G(bulk.ind[j].r), v < 0 ? -v : v); } }
static void bulk_step_emit(int c, int e) { // một lượt đọc ghi c byte rồi tiến các con trỏ
    const Insn *l = bulk.ld < 0 ? NULL : &in[bulk.ld]; int lg = __builtin_ctz((u32)c); (void)e;
    u32 v = 1u << 26, q = lg == 4 ? 1u << 23 : 0, sz = lg < 4 ? (u32)lg << 30 : 0, post = A_LDST_POST | v | q | sz | (u32)(c & 0x1ff) << 12;
    if (bulk.kind == 1) {
        bulk_slot(bulk.ld);
        if (c == 32) w((A_LDPQ & ~0x01800000u) | 0x00800000u | 2u << 15 | 1u << 10 | 1u << 5); else w(post | 1u << 22 | 1u << 5);
        if (tso) w(A_DMB_ISHLD);
        if (l->dk == K_X) vmov(VR(l->d), 0); else umov(__builtin_ctz((u32)bulk.e), G(l->d), 0, 0);
    }
    if (bulk.kind != 3) {
        bulk_slot(bulk.st);
        if (tso) w(A_DMB_ISHST);
        if (c == 32) w(0xac800000u | 2u << 15 | (bulk.kind == 1 ? 1u : 0) << 10); else w(post);
    } else {
        bulk_slot(bulk.ld);
        w(post | 1u << 22 | 1u << 5 | 1);
        if (tso) w(A_DMB_ISHLD);
    }
}
static void bulk_emit(void) {
    const Insn *l = bulk.ld < 0 ? NULL : &in[bulk.ld], *t = bulk.st < 0 ? NULL : &in[bulk.st]; int le = __builtin_ctz((u32)bulk.e), c = tso ? 8 : bulk.kind == 3 ? 16 : 32;
    u32 *out[12]; int no = 0;
    if (bulk.kind != 3) { // x2 = số byte mà đoạn này được phép làm
        int z = bulk.asz, b = 3; i64 m = bulk.as < 0 ? -bulk.as : bulk.as;
        add_const(z, 2, G(bulk.a), bulk.ab); if (!bulk.ab) mov(z, 2, G(bulk.a));
        if (bulk.bi) mov_imm(z, 3, bulk.b); else b = G((int)bulk.b);
        if (bulk.cc != 5) { r3(A_SUBS | SF(z), ZR, 2, b); out[no++] = fwd(bcond(bulk.cc == 2 ? CS : GE)); }
        if (bulk.as > 0) r3(A_SUB | SF(z), 2, b, 2); else r3(A_SUB | SF(z), 2, 2, b);
        if (m > 1) {
            if (bulk.cc == 5) { logi(z, 3, ZR, 2, (u64)m - 1); out[no++] = fwd(bcond(NE)); shi(z, LSR, 2, 2, __builtin_ctzll((u64)m)); }
            else { shi(z, LSR, 3, 2, __builtin_ctzll((u64)m)); logi(z, 3, ZR, 2, (u64)m - 1); csel(A_CSINC, z, 2, 3, 3, EQ); }
        }
        shi(8, LSR, 3, 2, 40); out[no++] = fwd(cbz(8, true, 3));
        if (le) shi(8, LSL, 2, 2, le);
        addi(8, true, true, ZR, 2, 64); out[no++] = fwd(bcond(CC));             // ít quá thì không bõ
        bulk_addr(0, t, bulk.st);
    } else w(A_MOVZ | SF(8) | 2u << 21 | 256u << 5 | 2);
    if (l) bulk_addr(1, l, bulk.ld); else mov(8, 1, 0);
    if (!t) mov(8, 0, 1);
    if (bulk.kind == 1) {
        r3(A_SUB | SF(8), 3, 0, 1); addi(8, true, true, ZR, 3, 32); out[no++] = fwd(bcond(CC));
        if (tso) { logi(8, 3, ZR, 3, 7); out[no++] = fwd(bcond(NE)); }
    } else {
        const Insn *f = t ? t : l; int r = f->sk == K_M ? f->d : f->s; bool im = f->sk == K_I;
        if (bulk.e == 16) vmov(0, VR(r));
        else { if (im) mov_imm(8, 3, f->imm); int g = im ? 3 : G(r); if (le == 3) r2(A_VDUP_GX, 0, g); else r2((A_VDUP_G & ~(31u << 16)) | (1u << le) << 16, 0, g); }
    }
    u32 *outer = ep;
    cpu_ld(2, TB, offsetof(Cpu, poll)); out[no++] = fwd(cbz(4, true, TB));
    addi(8, true, true, ZR, 2, c); out[no++] = fwd(bcond(CC));
    logi(8, 0, TA, 0, 4095);
    if (bulk.kind == 1) { logi(8, 0, TB, 1, 4095); r3(A_SUBS | SF(8), ZR, TA, TB); csel(A_CSEL, 8, TA, TA, TB, HI); }
    w(A_MOVZ | SF(8) | 4096u << 5 | 3); r3(A_SUB | SF(8), 3, 3, TA);
    addi(8, true, true, ZR, 3, c); u32 *one = fwd(bcond(CC)), *one2 = NULL;
    if (tso) { logi(8, 3, ZR, 0, 7); one2 = fwd(bcond(NE)); }
    r3(A_SUBS | SF(8), ZR, 3, 2); csel(A_CSEL, 8, 3, 3, 2, CC); logi(8, 0, 3, 3, ~(u64)(c - 1)); r3(A_SUB | SF(8), 2, 2, 3);
    u32 *top = ep;
    if (bulk.kind == 3) { bulk_slot(bulk.ld); w(A_LDST_U | 1u << 26 | (c == 16 ? 3u << 22 : 3u << 30 | 1u << 22) | 1u << 5 | 1); if (tso) w(A_DMB_ISHLD); r3(A_VCMEQ | vs(le), 1, 1, 0); r3(A_VUMAXP, 1, 1, 1); r2(A_FMOV_XD, TB, 1); if (c == 8) mov(4, TB, TB); out[no++] = fwd(cbz(8, true, TB)); addi(8, false, false, 1, 1, c); addi(8, false, false, 0, 0, c); }
    else bulk_step_emit(c, bulk.e);
    bulk_count(c / bulk.e);
    addi(8, true, true, 3, 3, c); set_at(fwd(bcond(NE)), (u64)top + rx);
    set_at(fwd(A_B), (u64)outer + rx);
    bind(one); if (one2) bind(one2);                                    // sát mép trang, hoặc chưa thẳng hàng: làm một phần tử
    if (bulk.kind == 3) {
        bulk_slot(bulk.ld); w(A_LDST_U | 1u << 26 | (u32)le << 30 | 1u << 22 | 1u << 5 | 1); if (tso) w(A_DMB_ISHLD);
        r3(A_VCMEQ | vs(le), 1, 1, 0); umov(le, TB, 1, 0); out[no++] = fwd(cbz(4, true, TB)); addi(8, false, false, 1, 1, bulk.e); addi(8, false, false, 0, 0, bulk.e);
    } else bulk_step_emit(bulk.e, bulk.e);
    bulk_count(1); addi(8, true, false, 2, 2, bulk.e);
    set_at(fwd(A_B), (u64)outer + rx);
    while (no) bind(out[--no]);
}
static bool loop_ok(void) { return !xfast || (xtop == xtop0 && xtag == xtag0); } // về đầu vòng lặp thì ngăn xếp x87 phải như lúc vào
static void emit(u64 rip, u64 pc, bool cut, bool again) { // again: bản chậm, nối sau bản dùng double
    if (again) { loop_code = 0; npin = 0; k24pin = false; k24ok = false; goto body; }
    ncold = nlit = nrec = nslot = 0; ncfix = nclink = 0;
    cpu_ld(2, TB, offsetof(Cpu, poll));                                 // lối vào dành cho nhánh nhảy ngược: vòng lặp nào cũng đi qua đây
    cold[ncold++] = (Cold){ .site = fwd(cbz(4, true, TB)), .rip = rip, .what = C_POLL };
    block_code = here();
    made_block->code = (void *)block_code;
    smc_guard();
    k24ok = false;
    if (xfast) x_guard(rip);
    if (npin || bulk.kind || xfast) {
        int n = npin; npin = 0;                                             // trong lúc dựng thì chưa có gì để mượn
        if (bulk.kind) { canon = true; nat = N_NONE; bulk_emit(); }
        for (int k = 0; k < n; k++) mov_imm(8, pin[k].reg, pin[k].v);
        if (n) { npin = n; k24 = pin[0].v; k24ok = k24pin = true; }
        while (here() & 15) w(0xd503201f);
        loop_code = here();
        cpu_ld(2, TB, offsetof(Cpu, poll));
        cold[ncold++] = (Cold){ .site = fwd(cbz(4, true, TB)), .rip = rip, .what = C_POLL };
    }
body:
    nat = N_NONE; canon = true; vpend = vrun = false; vrk = vwk = NOKEY; skip = 0; gap = 0; gnew = vnew = 0; src1 = -1; hc_forget();
    memset(gz, 0, sizeof gz); memset(vz, 0, sizeof vz);
    for (cur = 0; cur < n_in; cur++) {
        const Insn *i = &in[cur];
        if (cur == loop_last + 1 && loop_last >= 0) { npin = 0; k24pin = false; if (scout) return; } // lượt đo chỉ cần tới đây
        slot[nslot++] = (Slot){ (u16)(ep - start), (u8)(canon ? N_NONE : nat), i->len, (i32)(at[cur] - rip) };
        if (skip) { skip--; if (i->op == O_MOVZX) gnew = 8; if (gap) gnew = gap; gap = 0; track(i); continue; }
        LO = lo[cur]; TH = LO & ~flag_def(i); NEXT = at[cur] + i->len; own = false; UP = ulo[cur]; UQ = uhi[cur]; UR = used[cur];
        order_now = policy[cur];
        // Không nối dãy véc tơ qua điểm đổi chính sách, kể cả khi địa chỉ cùng gốc.
        if (order_now) { settle(); vrun = false; vrk = vwk = NOKEY; }
        const bool ord = in_order(i); bool copy = !order_now && vloose && ord && op_is_vec(i->op) && (i->dk == K_X || i->sk == K_X) && (i->dk == K_M || i->sk == K_M);
        if (vloose && (!op_is_vec(i->op) || i->dk == K_R)) vrk = vwk = NOKEY; // lệnh thường xen giữa có thể đổi địa chỉ gốc hay thử một cờ vừa đọc: hết dãy
        if (copy) { // chỉ bỏ rào trong một dãy chép: cùng địa chỉ gốc, cách lượt đầu dưới 128 byte. Hai nơi khác nhau có thể là dữ liệu và cờ báo (tso_thu: CoRR véc tơ)
            const u32 key = i->base | (u32)i->index << 8 | (u32)i->scale << 16 | (u32)i->seg << 24; const i64 d = (i64)i->disp;
            if (i->sk == K_M) { copy = vrk == key && d - vrd < 128 && vrd - d < 128; if (!copy) { vrk = key; vrd = d; } }
            else { copy = vrk != NOKEY; if (vwk != key || d - vwd >= 128 || vwd - d >= 128) { vrun = false; vwk = key; vwd = d; } }
        }
        if (vpend && ord && !copy) settle();
        vtouch = false;
        if (xfast && (i->dk == K_M || i->sk == K_M || ends(i) || i->op == O_JCC || i->op == O_DIV || i->op == O_IDIV)) x_flush(); // lệnh có thể vấp lỗi hay rời khối
        bool moved = src1 >= 0;
        if (moved && i->dk == K_X) asrc = VR(src1);
        if (cur == spin_index && (!i->lock || (i->op == O_BTS && !lse))) spin_probe(i, ea_reg(ea(i, 0)));
        const int from = ncold; bool checked = false, risky = fp_traps && ((i->op >= O_V_DIVPS && i->op <= O_V_DIVSD) || (i->op >= O_V_SQRTPS && i->op <= O_V_SQRTSD));
        if (risky && (i->op == O_V_DIVSS || i->op == O_V_DIVSD) && i->sk == K_X && !i->vex && !moved) { // số chia bằng 0 thì để execute() báo lỗi đúng lệnh này
            const bool db = i->op == O_V_DIVSD;
            umov(db ? 3 : 2, 0, VR(i->s), 0); ubfx(0, 0, 0, db ? 63 : 31); slow(cbz(8, false, 0)); checked = true; risky = false;
        }
        bool done = risky ? false : !op_is_vec(i->op) ? integer(i) : i->vex ? vex(i) : sse(i);
        if (checked) slow_done(from);
        asrc = -1;
        if (order_now) vrun = false;
        if (!done) {
            if (order_now == MARK_ORDERED) w(A_DMB_ISH);
            if (moved) { if (i->dk == K_X) vmov(VR(i->d), VR(src1)); else mov(src1sz, G(i->d), G(src1)); } // lệnh trước đã được gộp mà lệnh này lại đi đường C
#ifdef JIT_STATS
            jit_fallback[i->op]++;
#endif
            call_helper(i, leaves(i->op));
            if (order_now == MARK_ORDERED) w(A_DMB_ISH);
        }
        order_now = 0;
        if (moved) src1 = -1;
        if (ord && !vtouch) vrun = false;                               // đọc ghi thường, gọi hàm, rẽ nhánh: lượt ghi véc tơ sau đó phải rào lại
        track(i);
        if (xfast && xdead) return;
        if (xfast && i->op == O_CALL && cur + 1 < n_in) { to_canon(); branch(A_B, NEXT, false); return; } // hàm được gọi có thể để lại kết quả trên ngăn xếp x87: phần sau là khối khác, tự kiểm lại
    }
    if (cut) { x_flush(); settle(); cur = n_in - 1; LO = live_at(pc, 2); if (LO) to_canon(); branch(A_B, pc, false); }
}

// ---- dọn dãy lệnh trước khi dịch ----
// Đọc lại một ô ngăn xếp vừa ghi hay vừa đọc: lấy thẳng thanh ghi còn giữ giá trị đó. Mọi lượt ghi không rõ chỗ thì quên hết.
static bool plain_op(int op) { return op == O_MOV || op == O_ADD || op == O_SUB || op == O_AND || op == O_OR || op == O_XOR || op == O_CMP || op == O_TEST || op == O_IMUL2 || op == O_IMUL3; }
static bool on_stack(const Insn *i) { return i->base == RSP && i->index == NOREG && !i->seg && (!i->a32 || (wow_on && i->a32 == 1)) && !i->lock; }
static void forward(void) {
    struct { i64 at; u8 size, reg; bool st; } t[8]; int n = 0;                // st: giá trị do chính luồng này ghi, chứ không phải đọc được
    u32 low = 0;                                                        // thanh ghi mà nửa trên chắc chắn bằng 0
    for (int k = 0; k < n_in; k++) {
        Insn *i = &in[k];
        bool mem = i->dk == K_M || (i->sk == K_M && i->op != O_LEA), store = i->dk == K_M && i->op != O_CMP && i->op != O_TEST;
        if (mem && !store && on_stack(i) && plain_op(i->op) && i->size >= 4 && i->msize == i->size) {
            for (int j = 0; j < n; j++) if (t[j].at == i->disp && t[j].size == i->size) {
                if (i->sk == K_M) i->sk = K_R, i->s = t[j].reg; else i->dk = K_R, i->d = t[j].reg;
                i->base = NOREG; i->disp = 0; mem = false;
                if (i->op == O_MOV && i->d == i->s && (i->size == 8 || low >> i->d & 1)) { i->op = O_NOP; i->dk = i->sk = K_NONE; i->rep = 0; }
                break;
            }
        }
        if (store || i->lock) {
            if (!on_stack(i) || i->op != O_MOV) n = 0;
            else for (int j = 0; j < n; j++) if (t[j].at < i->disp + i->size && i->disp < t[j].at + t[j].size) t[j--] = t[--n];
        }
        if (i->op == O_FENCE || (tso && mem && !(i->base == RSP && !i->seg))) n = 0; // giữ thứ tự đọc với ô mà luồng khác có thể ghi
        else if (tso && mem && !store && !private_at(i)) for (int j = 0; j < n; j++) if (!t[j].st) t[j--] = t[--n]; // đọc a, đọc b, đọc lại a: lần sau không được thấy giá trị cũ hơn b
        u32 wr = gpr_writes(i);
        if (!plain_op(i->op) && i->op != O_LEA && i->op != O_NOP && i->op != O_JCC && !op_is_vec(i->op) && regs_before(i, 0) == 0xffff && !(i->op == O_MOVZX || i->op == O_MOVSX)) wr = 0xffff;
        if (op_is_vec(i->op) && (store || i->op == O_V_MASKMOV || i->op == O_V_MASKMOVD || i->op == O_V_MASKMOVQ)) n = 0;
        if (wr >> RSP & 1) n = 0;
        for (int j = 0; j < n; j++) if (wr >> t[j].reg & 1) t[j--] = t[--n];
        low &= ~wr;
        if (i->dk == K_R && i->size == 4 && (plain_op(i->op) || i->op == O_LEA || i->op == O_MOVZX || i->op == O_MOVSX) && wr) low |= 1u << i->d;
        if (i->op == O_MOV && mem && on_stack(i) && i->size >= 4 && n < 8 && (store ? i->sk == K_R : i->dk == K_R && i->d != RSP)) { t[n].at = i->disp; t[n].size = i->size; t[n].st = store; t[n++].reg = store ? i->s : i->d; }
    }
}
// Thanh ghi mà một lệnh thuần thanh ghi đọc và ghi: 16 bit thấp là thanh ghi thường, 16 bit cao là XMM. false: lệnh có thể vấp lỗi, đổi luồng chạy, hay lạ
static bool pure(const Insn *i, u32 *rd, u32 *wr) {
    if (i->lock || i->rep || i->vex || i->dk == K_M || (i->sk == K_M && i->op != O_LEA)) return false;
    u32 s = i->sk == K_R || i->sk == K_H ? 1u << i->s : i->sk == K_X ? 1u << 16 << i->s : 0, d = i->dk == K_R || i->dk == K_H ? 1u << i->d : i->dk == K_X ? 1u << 16 << i->d : 0;
    *rd = s | d; *wr = d;
    switch (i->op) {
    case O_MOV: case O_MOVZX: case O_MOVSX: if (i->dk == K_R && i->size >= 4) *rd = s; return true;
    case O_LEA: *rd = (i->size < 4 ? d : 0) | (i->base == NOREG ? 0 : 1u << i->base) | (i->index == NOREG ? 0 : 1u << i->index); return true;
    case O_CMP: case O_TEST: *wr = 0; return true;
    case O_ADD: case O_SUB: case O_AND: case O_OR: case O_XOR: case O_INC: case O_DEC: case O_NEG: case O_NOT: case O_IMUL2: case O_BSWAP: case O_CMOV: case O_SETCC:
    case O_SHL: case O_SAL: case O_SHR: case O_SAR: case O_ROL: case O_ROR: return true;
    case O_IMUL3: *rd = s | (i->size < 4 ? d : 0); return true;
    case O_NOP: *rd = *wr = 0; return true;
    case O_V_MOV: *rd = s; return true;
    }
    return i->dk == K_X && ((i->op >= O_V_ADDPS && i->op <= O_V_MAXSD) || i->op == O_V_SI2SD || i->op == O_V_SI2SS || (i->op >= O_V_AND && i->op <= O_V_XOR) || in_lane(i->op));
}
static void shift_insn(int from, int to) { // dời lệnh ở from tới chỗ to
    Insn i = in[from]; u64 a = at[from]; u8 l = lo[from];
    for (; from > to; from--) in[from] = in[from - 1], at[from] = at[from - 1], lo[from] = lo[from - 1];
    for (; from < to; from++) in[from] = in[from + 1], at[from] = at[from + 1], lo[from] = lo[from + 1];
    in[to] = i; at[to] = a; lo[to] = l;
}
// MOV d, s ... op d: đưa hai lệnh về cạnh nhau để fuse_mov gộp. Chỉ đi qua lệnh thuần thanh ghi, nên không lỗi nào nhìn thấy thứ tự mới
static void gather_moves(void) {
    for (int k = 0; k + 2 < n_in; k++) {
        const Insn *m = &in[k];
        u32 rd, wr, d, s, touched = 0, all = 0; bool flags = false;
        if (!((m->op == O_MOV && m->dk == K_R && m->sk == K_R && m->size >= 4 && m->d != RSP) || (m->op == O_V_MOV && !m->vex && m->dk == K_X && m->sk == K_X)) || m->d == m->s) continue;
        if (!pure(m, &s, &d)) continue;
        for (int j = k + 1; j < n_in && j < k + 24; j++) {
            const Insn *n = &in[j];
            bool ok = pure(n, &rd, &wr);
            if (ok && !((rd | wr) & d)) { touched |= wr; all |= rd; flags |= flag_use(n) != 0; continue; }
            if (!ok || j == k + 1 || !(wr & d) || !(rd & d)) break;
            int was = cur; cur = 0; Insn two[2] = { *m, *n }, keep[2] = { in[0], in[1] };
            in[0] = two[0]; in[1] = two[1]; bool fits_ = fuse_mov(&in[0]); src1 = -1; in[0] = keep[0]; in[1] = keep[1]; cur = was;
            if (!fits_) break;
            if (!(touched & s)) { shift_insn(k, j - 1); k--; }              // MOV đi xuống. Xét lại chỗ k vì giờ là lệnh khác
            else if (!lo[j] && !flags && !(touched & rd) && !(all & wr)) shift_insn(j, k + 1); // phép tính đi lên
            break;
        }
    }
}
static int turns_max(int body) { return body <= 6 ? 4 : body <= 12 ? 3 : body <= 24 ? 2 : 1; }
u32 jit_loop_turns;                                                     // khối vừa dịch chép thân vòng lặp mấy lần
void x87_slow(Cpu *c);
static Block *build(u64 rip) {
    spin_index = -1;
    n_in = 0; ncspan = 0; nosave = false; joined_at = -1;
    memset(&smc, 0, sizeof smc);
    u64 pc = rip;
    int side = 0, turns = 1, ringed = 0, ring_cc = 0;                                // ringed: số lệnh của thân, khi cả khối là một vòng lặp gọn
    bool cut = false;
    for (;;) {
        if (ahead_work && atomic_load(&ahead_waiters)) return NULL;
        Insn *i = &in[n_in];
        if (n_in == MAXI) { cut = true; break; }
        if (!fetch_body(pc, i)) { if (!n_in) return NULL; cut = true; break; }
        at[n_in++] = pc; pc += i->len;
        if (smc.count) {
            // RET dự đoán chỉ trở về nhánh tới đầu khối kế, không vào giữa mã động.
            if (i->op == O_CALL && i->sk == K_I && i->imm == pc) { cut = true; break; }
            if (ends(i) || i->op == O_JCC) break;
            continue;
        }
        bool more = n_in < MAXI / 2 && side < 8 && !find(pc);
        // Đi tiếp trong cùng khối qua nhánh có điều kiện (nhảy ra bằng lối phụ), qua lời gọi (cửa trả về nằm ngay sau BL), và theo lệnh nhảy tới ở gần
        if (spin_light && i->op == O_JCC && i->imm == rip && !side && turns == 1 && (spin_index = spin_body()) >= 0) {
            opt_count(OPT_CPU_X15_SPIN, 0);
            break;
        }
        if (i->op == O_JCC && i->imm == rip && !side && turns == 1) ringed = n_in, ring_cc = i->cond;
        if (i->op == O_JCC && i->imm == rip && !side && turns < turns_max(n_in / turns)) {
            // Vòng lặp ngắn: chép thân thêm vài lần, để bớt lệnh dò dừng và lệnh nhảy ngược trên mỗi vòng. Nhánh ở giữa đổi thành nhánh thoát
            turns++; i->cond ^= 1; i->imm = pc; pc = rip;
            continue;
        }
        if (i->op == O_JCC) { if (!more) break; side++; continue; }
        if (i->op == O_CALL && more && (ret_guess || i->imm == pc) && (ret_guess || i->sk == K_I)) { side++; continue; }
        if (i->op == O_JMP && i->sk == K_I && n_in < MAXI / 4 && side < 8 && i->imm >= pc && i->imm - pc < 4096) {
            if (!find(i->imm)) { side++; pc = i->imm; continue; }
            // Chép đúng một Jcc ở đích đã dịch. Lối vào riêng của đích vẫn dùng cờ chuẩn.
            if (edge_flags && !wow_on && n_in >= 2 && (in[n_in - 2].op == O_CMP || in[n_in - 2].op == O_TEST) &&
                fetch(i->imm, &in[n_in]) && in[n_in].op == O_JCC && !in[n_in].lock && in[n_in].imm > i->imm) {
                joined_at = n_in;
                at[n_in] = i->imm;
                pc = i->imm + in[n_in].len;
                n_in++;
            }
        }
        if (ends(i)) break;
    }
    at[n_in] = pc;
    memset(policy, 0, (size_t)n_in);
    const Insn *last = &in[n_in - 1];
    u8 live;
    if (cut) live = live_at(pc, 2);
    else switch (last->op) {
    case O_JMP: live = last->sk == K_I ? live_at(last->imm, 2) : LALL; break;
    case O_JCC: case O_JRCXZ: case O_LOOP: case O_LOOPE: case O_LOOPNE: live = live_at(pc, 2); break; // nhánh nhảy được cộng ở dưới
    case O_RET: live = ret_flags ? LALL : 0; break;
    default: live = 0;
    }
    u8 cut_live = live;
    static u8 into[MAXI];                                               // cờ mà hàm được gọi đọc của bên gọi
    for (int k = 0; k < n_in; k++) if (in[k].op == O_CALL) {
        into[k] = in[k].sk == K_I ? asks_at(in[k].imm) : 0;
        if (!asks_at(at[k] + in[k].len)) continue;
        if (!ret_flags) nosave = ret_flags = ret_flags_new = true;      // bản lưu trên đĩa không nhắc lại được chuyện này, nên lần chạy nào cũng phải tự thấy một lần
    }
    if (tso) find_fresh(); else memset(fresh, 0, sizeof fresh);
    marked_block = false;
    if (marks_on && tso && !strict && !wow_on && pe_mark) {
        u64 page = ~0ull, key = 0;
        for (int k = 0; k < n_in; k++) {
            const Insn *i = &in[k];
            if (i->lock || i->op == O_FENCE || i->op == O_XCHG || i->op == O_LEA ||
                i->op == O_NOP || (i->dk != K_M && i->sk != K_M)) continue;
            if (page != at[k] >> 12) { page = at[k] >> 12; key = pe_mark(at[k], 0); }
            if (!key || ((at[k] & 4095) + i->len > 4096 && pe_mark(at[k] + i->len - 1, 0) != key)) continue;
            policy[k] = (u8)pe_mark(at[k], i->len);
            marked_block |= policy[k] != 0;
        }
    }
    if (tidy && !strict && !marked_block) forward();
    for (int k = n_in - 1; k >= 0; k--) {
        const Insn *i = &in[k];
        taken[k] = i->op == O_JCC || i->op == O_JRCXZ || i->op == O_LOOP || i->op == O_LOOPE || i->op == O_LOOPNE ? live_at(i->imm, 2) : 0;
        if (i->op == O_CALL) live = into[k];                                // cờ không sống qua lời gọi hàm, trừ khi hàm đó đọc ngay
        lo[k] = live | taken[k];
        live = (lo[k] & ~flag_def(i)) | flag_use(i);
    }
    if (tidy && !marked_block) { gather_moves(); live = cut_live; if (tso) find_fresh(); }
    for (int k = n_in - 1; tidy && k >= 0; k--) { // thứ tự mới: tính lại
        const Insn *i = &in[k];
        if (i->op == O_CALL) live = into[k];
        lo[k] = live | taken[k];
        live = (lo[k] & ~flag_def(i)) | flag_use(i);
    }

    static u32 exit_p[MAXI + 1], exit_q[MAXI + 1];                       // làn còn sống ở lối ra của từng nhánh, và ở cuối khối
    bool scalar = false;
    for (int k = 0; k < n_in; k++) scalar |= !in[k].vex && ((in[k].op >= O_V_ADDPS && in[k].op <= O_V_RCPSS) || (in[k].op >= O_V_SI2SS && in[k].op <= O_V_SD2SS)); // chỉ những lệnh này mới khác đi
    for (int k = 0; k <= n_in; k++) exit_p[k] = exit_q[k] = 0xffff;
    if (scalar && tidy) {
        int left = 6;                                                       // số lối ra được xét kỹ
        for (int k = 0; k < n_in; k++) if (in[k].op == O_JCC && in[k].imm != rip && left) { left--; lane_budget = 96; lanes_from(in[k].imm, 0, &exit_p[k], &exit_q[k]); }
        lane_budget = 96;
        if (cut || last->op == O_JCC) lanes_from(pc, 0, &exit_p[n_in], &exit_q[n_in]);
        else if (last->op == O_JMP && last->sk == K_I) lanes_from(last->imm, 0, &exit_p[n_in], &exit_q[n_in]);
    }
    u32 back = 0, back_hi = 0;                                          // làn còn sống ở đầu khối, cho nhánh quay về chính nó: lặp tới khi không đổi
    for (int turn = 0; turn < 8; turn++) {
        u32 p = exit_p[n_in], q = exit_q[n_in], r = 0xffff;
        for (int k = n_in - 1; k >= 0; k--) {
            const Insn *i = &in[k];
            ulo[k] = (u16)p; uhi[k] = (u16)q; used[k] = (u16)r;
            r = regs_before(i, r);
            if (i->op == O_JCC && i->imm == rip) p |= back, q |= back_hi;
            else if (i->op == O_JCC) p |= exit_p[k], q |= exit_q[k];
            else if (i->op == O_JMP && i->sk == K_I) { if (i->imm == rip && k + 1 == n_in) p |= back, q |= back_hi; }
            else if (ends(i)) p = q = 0xffff;
            else lanes_before(i, &p, &q);
        }
        if (p == back && q == back_hi) break;
        back |= p; back_hi |= q;
        if (turn == 6) back = back_hi = 0xffff;
    }

    bcd_near = false;
    for (int k = 0; wow_on && k < n_in; k++) bcd_near |= in[k].op == O_BCD;
    af_scan();
    fp_traps = hint && ~hint->mxcsr & 0x1f80; bool x87_open = hint && ~hint->fcw & 0x3f;
    for (int k = 0; k < n_in; k++) { // từ điều khiển có thể đổi ngay trong khối
        fp_traps |= in[k].op == O_LDMXCSR;
        x87_open |= in[k].op == O_X87 && in[k].esc == 0xd9 && in[k].modrm < 0xc0 && (in[k].modrm >> 3 & 6) == 4;
    }
    if (x87_open) for (int k = 0; k < n_in; k++) if (in[k].op == O_NOP && in[k].cond == 1) { in[k].op = O_X87; in[k].esc = 0xd9; in[k].modrm = 0xd0; } // FWAIT như FNOP: có xét lỗi treo

    if (ahead_work && atomic_load(&ahead_waiters)) return NULL;
    jit_loop_turns = (u32)turns;
    Block *b = made_block = (Block *)ep;
    *b = (Block){ .n = (u32)n_in, .chunk = open_chunk, .rip = rip };
    ep += sizeof(Block) / 4;
    if (split) ep += 2;                                                 // ở chỗ thật, rip chiếm 8 byte trước đó: xem place()
    start = ep; hot_end = NULL; too_many = false;
    block_rip = rip;
    bool loops = false, calls = false;                                  // khối có nhánh quay về đúng đầu nó
    loop_last = -1;
    for (int k = 0; k < n_in; k++) if ((in[k].op == O_JCC || in[k].op == O_JMP) && in[k].sk != K_M && in[k].sk != K_R && in[k].imm == rip) loops = true, loop_last = k;
    for (int k = 0; k < loop_last; k++) calls |= in[k].op == O_CALL;
    npin = 0; k24pin = false; loop_code = 0; bulk.kind = 0;
    if (!marked_block && ringed && bulk_match(ringed, ring_cc)) opt_count(OPT_CPU_IDIOM, 0);
    xfast = !smc.count && x_wanted(); bool twice = xfast;
    if (loops && !calls && !smc.count) {
        scout = true; nwant = 0; used_bl = false;
        emit(rip, pc, cut, false);
        for (int k = 0; k < ncold; k++) used_bl |= cold[k].what == C_SLOW;
        scout = false; ep = start;
        const int spare[2] = { RK, 30 };                                    // x30 chỉ rảnh khi trong vòng không có lời gọi nào vào các đoạn chung
        while (npin < (used_bl ? 1 : 2)) {
            int best = -1;
            for (int k = 0; k < nwant; k++) if (want[k].n && (best < 0 || want[k].n > want[best].n)) best = k;
            if (best < 0) break;
            pin[npin].v = want[best].v; pin[npin].reg = spare[npin]; npin++;
            for (int k = 0; k < nwant; k++) if (want[k].v - want[best].v + 256 < 4096 && want[best].v >> 32) want[k].n = k == best ? 0 : want[k].n; // địa chỉ ở gần thì dùng chung mốc
            want[best].n = 0;
        }
    }
    emit(rip, pc, cut, false);
    jit_hot_words = (u32)(ep - start);
    if (twice) { xslow_at = here(); set_at(xslow[0], xslow_at); xfast = false; emit(rip, pc, cut, true); }
    if (split) {
        for (int k = 0; k < ncold; k++) if ((*cold[k].site & 0x7e000000) == 0x36000000) {
            if (!reach(cold[k].site, rx, here())) return NULL;
            cold_slot(&cold[k]);
            set_at(cold[k].site, here()); cold[k].site = fwd(A_B);
        }
        while (here() & 15) w(0);
        hot_end = ep;
    }
    finish_cold();
    finish_data();
    while (here() & 7) w(0);
    b->slots = (u32)((u8 *)ep - (u8 *)b); b->n = (u32)nslot;
    memcpy(ep, slot, (size_t)nslot * sizeof(Slot));
    ep += (size_t)nslot * sizeof(Slot) / 4;
    while (here() & 15) w(0);
    b->size = (u32)((u8 *)ep - (u8 *)b);
    if (split) b->nhot = (u32)((u8 *)hot_end - (u8 *)start);
    hot_end = NULL;
    if (too_many && split) return NULL;
    blocks_made++; insns_made += n_in; host_bytes += (u64)(ep - start) * 4;
    return b;
}

static void save_state(void) {
    for (int k = 0; k < 16; k += 2) w(A_STPX | (u32)k << 15 | (u32)G(k + 1) << 10 | RCPU << 5 | (u32)G(k));
    w(A_STPW | (u32)(offsetof(Cpu, nzcv) / 4) << 15 | RPF << 10 | RCPU << 5 | RNZ);
    for (int k = 0; k < 16; k += 2) w(A_STPQ | (u32)(offsetof(Cpu, x) / 16 + k) << 15 | (u32)VR(k + 1) << 10 | RCPU << 5 | (u32)VR(k));
    cpu_st(3, RAS, offsetof(Cpu, host_sp));
}
static void load_state(void) {
    for (int k = 0; k < 16; k += 2) w(A_LDPX | (u32)k << 15 | (u32)G(k + 1) << 10 | RCPU << 5 | (u32)G(k));
    w(A_LDPW | (u32)(offsetof(Cpu, nzcv) / 4) << 15 | RPF << 10 | RCPU << 5 | RNZ);
    for (int k = 0; k < 16; k += 2) w(A_LDPQ | (u32)(offsetof(Cpu, x) / 16 + k) << 15 | (u32)VR(k + 1) << 10 | RCPU << 5 | (u32)VR(k));
}
static void sp_pair(bool load, int a, int b, int off) { w((load ? A_LDPX : A_STPX) | (u32)(off / 8) << 15 | (u32)b << 10 | ZR << 5 | (u32)a); }
// --stats: đếm lệnh nào đang phải nhờ C lúc chạy thật. Thường thì không đi qua đây
extern bool opt_stats __attribute__((weak));                              // bài thử riêng bộ dịch không có nt_proc.c
static _Atomic u64 help_n[O_COUNT], help_at[O_COUNT];
static void execute_count(Cpu *c, const Insn *i, u64 next) {
    atomic_fetch_add_explicit(&help_n[i->op], 1, memory_order_relaxed);
    atomic_store_explicit(&help_at[i->op], next - i->len, memory_order_relaxed);
    execute(c, i, next);
}
static _Atomic u64 bus_n;                                                // số lần chip báo đọc ghi lệch hàng
void jit_help_print(void) {
    static bool shown[O_COUNT];
    if (smc_on && vm_smc_report) vm_smc_report(atomic_load(&byte_drops));
    fprintf(stderr, "  mã lưu: dùng lại %llu khối, ghi thêm %llu; %llu lần vá chỗ đọc ghi lệch hàng\n", (unsigned long long)cache_hits, (unsigned long long)cache_saved, (unsigned long long)bus_n);
    for (int k = 0; k < 12; k++) {
        int best = 0;
        for (int o = 1; o < O_COUNT; o++) if (!shown[o] && help_n[o] > help_n[best]) best = o;
        if (shown[best] || !help_n[best]) break;
        shown[best] = true;
        fprintf(stderr, "  nhờ C: %-12s %12llu lần, ví dụ ở %llx\n", op_name[best], (unsigned long long)help_n[best], (unsigned long long)help_at[best]);
    }
}
static void call_execute(void) { // x1 = bản sao lệnh, sau nó là rip của lệnh và rip kế
    w(A_LDST_U | 3u << 30 | (u32)(SLOT / 8 + 1) << 10 | ZR << 5 | 1); mov(8, 0, RCPU);
    w(A_LDPX | 5u << 15 | 2u << 10 | 1u << 5 | 3);
    cpu_st(3, 3, offsetof(Cpu, rip));                                   // đang chạy lệnh nào, để SIGSEGV và ngoại lệ biết chỗ
    k24ok = false;
    lit_load(TA, (u64)(&opt_stats && opt_stats ? execute_count : execute), 0, false); r2(A_BLR, 0, TA);        // hằng số nằm riêng: các đoạn chung dài như nhau ở mọi lần chạy, nên bản lưu trên đĩa trỏ tới được
    cpu_ld(3, TA, offsetof(Cpu, rip)); cpu_ld(2, TB, offsetof(Cpu, stop));
}
// Vùng ngăn trả về của một luồng: canh theo 64 KB. Nửa trên dùng 16 KB cuối (bit 14 của con trỏ bằng 1), 16 KB ngay dưới là chỗ trượt trước khi bị thấy
enum { RAS_AREA = 1 << 16, RAS_BASE = RAS_AREA - 512, RAS_JT = RAS_AREA - 256 };
static void enter_frame(void) {
    w(A_STPX_PRE | ((u32)(-FRAME / 8) & 0x7f) << 15 | 30u << 10 | ZR << 5 | 29);
    addi(8, false, false, 29, ZR, 0);
    for (int k = 0; k < 5; k++) sp_pair(false, 19 + 2 * k, 20 + 2 * k, 16 + 16 * k);
    if (jit_detail) w(A_LDST_U | 3u << 30 | (LOCK_SLOT / 8) << 10 | ZR << 5 | 2);
    mov(8, RCPU, 0); mov(8, TA, 1);
    lit_load(RLOOK, (u64)look, 0, false);
    cpu_ld(3, RAS, offsetof(Cpu, host_sp));
}
static void vec_pair(bool load, int k) { w((load ? A_LDPQ : A_STPQ) | (u32)(offsetof(Cpu, x) / 16 + (size_t)k) << 15 | (u32)VR(k + 1) << 10 | RCPU << 5 | (u32)VR(k)); }
static void ordered(bool load, int t, size_t o) { addi(8, false, false, 1, RCPU, (i64)o); r2(load ? 0x88dffc00u : 0x889ffc00u, t, 1); } // LDAR, STLR 32 bit
static void look_clear(void) { void **p = (void **)look; for (int k = 0; k < LOOK; k++) p[k] = nowhere; } // mỗi ô là một lượt ghi 8 byte thẳng hàng nên luồng khác không thấy ô dở
static void fl_look_miss(void) { fl_local[CPU_FRAMELOG_MISS]++; }
static void stubs(void) { // các đoạn dùng chung, không bao giờ bị bỏ: khung ngăn xếp của máy chỉ giữ địa chỉ về trong này
    ncold = nlit = nrec = 0; k24ok = false; nslot = 0;
    enter = (bool (*)(Cpu *, void *, FlLocks *))here();
    enter_frame();
    load_state();
    r2(A_BR, 0, TA);

    enter_call = (bool (*)(Cpu *, void *, FlLocks *))here();                       // vào một hàm khách từ guest_call: [rsp] là cửa về
    enter_frame();
    load_state();
    w(A_LDST_U | (wow_on ? 2u : 3u) << 30 | 1u << 22 | (u32)G(RSP) << 5);
    u32 *back = fwd(A_ADR | 1);
    w(A_STPX_PRE | 0x7eu << 15 | 1u << 10 | RAS << 5);
    r2(A_BLR, 0, TA);
    bind(back);
    st_return = here();                                                 // hàm khách đã về: chỉ còn kết quả và XMM6..15 là đáng cất
    cpu_st(3, G(RAX), 8 * RAX); cpu_st(3, G(RDX), 8 * RDX); mem(1, 0, 4, VR(0), (Ea){ RCPU, -1, 0, (int)offsetof(Cpu, x), true });
    for (int k = 6; k < 16; k += 2) vec_pair(false, k);
    cpu_st(3, RAS, offsetof(Cpu, host_sp));
    w(A_MOVZ | 1u << 5); cpu_st(2, 0, offsetof(Cpu, stop));
    for (int k = 0; k < 5; k++) sp_pair(true, 19 + 2 * k, 20 + 2 * k, 16 + 16 * k);
    w(A_LDPX_POST | (u32)(FRAME / 8) << 15 | 30u << 10 | ZR << 5 | 29);
    w(A_RET);

    st_full = here();                                                   // ngăn trả về đầy: bỏ hết, đi tiếp
    w(A_MOVK | SF(8) | (u32)RAS_BASE << 5 | RAS);
    st_look = here();                                                   // tới rip trong x16
    cpu_ld(2, TB, offsetof(Cpu, poll));
    u32 *poll = fwd(cbz(4, true, TB));
    lookup();
    if (pair_look) {
        u32 *other = fwd(bcond(NE));
        r2(A_BR, 0, TB);
        bind(other);
        lookup_way(true);
    }
    u32 *miss = fwd(bcond(NE));
    r2(A_BR, 0, TB);

    st_miss = here();                                                   // RET không khớp đỉnh: dò thêm vài ô phía trên, vì có thể vừa bỏ qua mấy khung
    addi(8, true, false, RAS, RAS, 16);
    mov(8, 1, RAS); w(A_MOVZ | 8u << 5 | 2);
    u32 *again = ep;
    w(A_LDPX_POST | 2u << 15 | 30u << 10 | 1u << 5);
    r3(A_SUBS | SF(8), ZR, 0, TA);
    u32 *hit = fwd(bcond(EQ));
    addi(4, true, false, 2, 2, 1);
    u32 *more = fwd(cbz(4, true, 2)); set_at(more, (u64)again + rx);
    w(branch_to(A_B, st_look));
    bind(hit); mov(8, RAS, 1); w(A_RET);

    bind(miss);
    u32 *logged = NULL;
    if (jit_detail) {
        save_state();
        cpu_st(3, TA, offsetof(Cpu, rip));
        lit_load(TA, (u64)fl_look_miss, 0, false);
        r2(A_BLR, 0, TA);
        logged = fwd(A_B);
    }
    bind(poll);
    st_exit = here();
    save_state();
    cpu_st(3, TA, offsetof(Cpu, rip));
    if (logged) bind(logged);
    u64 st_leave = here();
    w(A_MOVZ | 1u << 5);
    for (int k = 0; k < 5; k++) sp_pair(true, 19 + 2 * k, 20 + 2 * k, 16 + 16 * k);
    w(A_LDPX_POST | (u32)(FRAME / 8) << 15 | 30u << 10 | ZR << 5 | 29);
    w(A_RET);

    // Cửa API: x17 = hàm C, x16 = rip của cửa. Làm đúng những gì native_call của run.c làm
    const bool draw = gate_light && rcpc && opt_on(OPT_CPU_D3DGATE);     // bản thứ hai cho hàm ghi lệnh vẽ (native_draw ở run.c)
    for (int way = 0; way <= draw; way++) {
    *(way ? &st_native_d3d : &st_native) = here(); if (!way) st_native_d3d = st_native;
    save_state();
    cpu_st(3, TA, offsetof(Cpu, rip));
    cpu_ld(3, 0, offsetof(Cpu, native)); addi(8, false, false, 0, 0, 1); cpu_st(3, 0, offsetof(Cpu, native));
    w(A_MOVZ | 1u << 5); ordered(false, 0, offsetof(Cpu, in_api));
    if (jit_detail) {
        mov(8, 1, TB);
        lit_load(TB, (u64)fl_api, 0, false);
    }
    mov(8, 0, RCPU); r2(A_BLR, 0, TB);
    cpu_st(3, 0, 0);
    if (way) { cpu_st(2, ZR, offsetof(Cpu, in_api)); addi(8, false, false, 1, RCPU, offsetof(Cpu, poll)); r2(0xb8bfc000u, 0, 1); } // LDAPR: các lần đọc sau đứng sau cờ dừng, còn các lần đọc trước thì khỏi đợi
    else if (gate_light) { cpu_st(2, ZR, offsetof(Cpu, in_api)); cpu_ld(2, 0, offsetof(Cpu, poll)); w(A_DMB_ISHLD); w(0xd503201f); } // bên muốn dừng đã gọi stop_fence. NOP cho đủ bốn lệnh như nhánh kia
    else { ordered(false, ZR, offsetof(Cpu, in_api)); ordered(true, 0, offsetof(Cpu, poll)); } // tắt in_api rồi mới xem poll, không được đảo
    u32 *stopped = fwd(cbz(4, true, 0));
    load_state();
    pop(TA);
    w(A_LDPX_POST | 2u << 15 | 30u << 10 | RAS << 5);
    r3(A_SUBS | SF(8), ZR, 0, TA);
    u32 *other = fwd(bcond(NE)); set_at(other, st_miss);
    w(A_RET);
    bind(stopped);                                                      // có bên muốn dừng luồng này: trả về như hàm C rồi ra ngoài
    w(A_DMB_ISH);
    cpu_ld(3, 1, 8 * RSP); w(A_LDST_POST | 3u << 30 | 1u << 22 | 8u << 12 | 1u << 5);
    cpu_st(3, 1, 8 * RSP); cpu_st(3, 0, offsetof(Cpu, rip));
    w(branch_to(A_B, st_leave));
    }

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
    w(A_LDST_U | 3u << 30 | 1u << 22 | (u32)(SLOT / 8 + 1) << 10 | ZR << 5 | 1);
    w(A_LDPX | 5u << 15 | 2u << 10 | 1u << 5 | 3);
    r3(A_SUB | SF(8), 2, 2, TA); r3(A_ORR | SF(8), 2, 2, TB);
    u32 *odd = fwd(cbz(8, true, 2));                                    // ngoại lệ hoặc có yêu cầu dừng
    load_state();
    w(A_LDST_U | 3u << 30 | 1u << 22 | (u32)(SLOT / 8) << 10 | ZR << 5 | 30);
    w(A_RET);
    set_at(odd, out);

    if (smc_on) {
        st_stale = here();
        save_state();
        cpu_st(3, 0, offsetof(Cpu, rip));
        lit_load(TA, (u64)stale_block, 0, false);
        r2(A_BLR, 0, TA);
        w(branch_to(A_B, st_leave));
    }
    finish_data();

    for (int stos = 0; stos < 2; stos++) for (int lg = 0; lg < 4; lg++) {
        int C = G(RCX), S = G(RSI), T = G(RDI), A = G(RAX);
        while (here() & 15) w(0);
        st_string[stos][lg] = here();
        w(A_DMB_ISHST);
        if (stos) r2((A_VDUP_G & ~(31u << 16)) | (1u << lg) << 16, 0, A);
        shi(8, LSL, 2, C, lg);                                          // x2: số byte còn lại
        if (!lg) mov(8, 2, C);
        addi(8, true, true, ZR, 2, 32);
        u32 *tail = fwd(bcond(CC)), *top = ep;
        if (stos) w(0xac800000u | 2u << 15 | (u32)T << 5);               // stp q0, q0, [rdi], #32
        else { w(A_LDPQ | 1u << 10 | (u32)S << 5); w(0xac800000u | 2u << 15 | 1u << 10 | (u32)T << 5); addi(8, false, false, S, S, 32); }
        addi(8, true, false, 2, 2, 32); addi(8, true, false, C, C, 32 >> lg);
        addi(8, true, true, ZR, 2, 32); u32 *more_ = fwd(bcond(CS)); set_at(more_, (u64)top + rx);
        bind(tail);
        for (int k = 4; k >= lg; k--) {
            u32 *none = fwd(tbz(false, 2, k)), sz = k == 4 ? 0 : (u32)k << 30, q = k == 4 ? 1u << 23 : 0, v = 1u << 26, post = A_LDST_POST | sz | q | v | (1u << k) << 12 | (u32)T << 5;
            if (!stos) { w(A_LDST_U | sz | q | v | 1u << 22 | (u32)S << 5 | 1); w(post | 1); addi(8, false, false, S, S, 1 << k); } else w(post);
            addi(8, true, false, C, C, 1 << (k - lg));
            bind(none);
        }
        if (!stos) w(A_DMB_ISHLD);
        w(A_RET);
    }
    st_strings_end = here();

    while (here() & 7) w(0);
    w(~0u); w(~0u); w(0); w(0); nowhere = (void *)here();
    w(branch_to(A_B, st_exit));
    look_clear();
}

// ---- miếng vùng mã ----
static u32 first = STUBS;                                               // miếng đầu tiên bắt đầu từ đây. cpu.tach: chỗ nháp nằm trước nó
static u8 *chunk_at(u32 k) { return space + first + (size_t)k * chunk_size; }
static u32 filled(const Chunk *c) { return c->used + c->cold; }
// Các đầu khối của một miếng nằm liền nhau trong đoạn này
static u8 *list_lo(u32 k) { return split ? chunk_at(k) + chunk_size - __atomic_load_n(&chunk[k].cold, __ATOMIC_ACQUIRE) : chunk_at(k); }
static u8 *list_hi(u32 k) { return split ? chunk_at(k) + chunk_size : chunk_at(k) + chunk[k].used; }
static void count_used(u32 k) { // ep và ct đang ở miếng k
    // Trình xử lý tín hiệu có thể duyệt miếng ngay khi đang thêm khối.
    __atomic_store_n(&chunk[k].used, (u32)((u8 *)ep - chunk_at(k)), __ATOMIC_RELEASE);
    if (split) __atomic_store_n(&chunk[k].cold, (u32)(chunk_at(k) + chunk_size - (u8 *)ct), __ATOMIC_RELEASE);
}
#pragma weak ram_max
static bool map_space(void) {
    const char *mb = getenv("VG_JIT_MB");
    size_t n = mb && atoi(mb) > 0 && (u32)atoi(mb) << 20 < JIT_SPACE ? (size_t)atoi(mb) << 20 : JIT_SPACE;
    if (opt_on(OPT_MEM_DYNAMIC) && ram_max) {
        size_t cap = ram_max(Z_CODE) & ~(size_t)((1 << 20) - 1);
        if (n > cap) n = cap;
    }
    if (n < 2 << 20) n = 2 << 20;                                           // ít hơn thì không còn miếng nào ngoài vùng vá
    u8 *p = mmap(NULL, n, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0), *x = p;
    if (p != MAP_FAILED && getenv("VG_JIT_DUAL")) { munmap(p, n); p = MAP_FAILED; } // để thử đường lùi bên dưới
    if (p == MAP_FAILED) { // máy cấm trang vừa ghi vừa chạy: ánh xạ một tệp trong RAM hai lần
        int fd = (int)syscall(SYS_memfd_create, "vigil-jit", 1u);
        if (fd < 0) return false;
        bool ok = !ftruncate(fd, (off_t)n);
        p = ok ? mmap(NULL, n, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0) : MAP_FAILED;
        x = ok ? mmap(NULL, n, PROT_READ | PROT_EXEC, MAP_SHARED, fd, 0) : MAP_FAILED;
        close(fd);
        if (p == MAP_FAILED || x == MAP_FAILED) return false;
    }
    if (opt_on(OPT_MEM_HUGE)) { madvise(p, n, MADV_HUGEPAGE); if (x != p) madvise(x, n, MADV_HUGEPAGE); } // khối nóng nằm rải rác: một trang 2 MB thay cho 512 ô TLB lệnh
    space = p; rx = x - p;
    split = opt_on(OPT_CPU_SPLIT);
    if (split) first = STUBS + ROOM;
    chunk_size = n <= 16u << 20 ? 256 << 10 : split ? 1 << 20 : 4 << 20;    // cpu.tach: lệnh rẽ có điều kiện với tới 1 MB, nên hai nửa của khối phải ở trong cùng 1 MB
    nchunk = (u32)((n - first - FIXES) / chunk_size);
    ep = (u32 *)space;
    stubs();
    clear_cache((u64)x, STUBS);
    ep = (u32 *)chunk_at(0); ct = (u32 *)(chunk_at(0) + chunk_size);
    chunk[0].state = K_OPEN;
    return true;
}
// ---- đọc lệch qua mốc 16 byte bằng LDAPR ----
static u32 fix_used; static u32 odd_rip[1 << 16], odd_n;                          // băm của những lệnh khách đã vấp, để lần dịch sau dùng rào ngay
static u32 odd_hash(u64 rip) { return (u32)((rip * 0x9e3779b97f4a7c15ull) >> 32) | 1; }
static bool odd_known(u64 rip) { u32 h = odd_hash(rip); return odd_rip[h >> 16] == h; }
static bool odd_place(void) { return odd_n && odd_known(at[cur]); }
void jit_odd(u64 rip) { u32 h = odd_hash(rip); odd_n += odd_rip[h >> 16] != h; odd_rip[h >> 16] = h; } // cũng do jit_cache.c gọi, với những chỗ mà lần chạy trước đã vấp
static u32 odd_count(u64 rip, const Slot *s, u32 n) { u32 c = 0; for (u32 k = 0; odd_n && k < n; k++) c += odd_known(rip + (u64)(i64)s[k].guest); return c; }
// Khối đầu tiên (cpu.tach: cuối cùng) bắt đầu trong mỗi phần 1/128 của miếng, để tìm khối của một địa chỉ mà không dò cả miếng. Cất chỗ của đầu khối, 0 là chưa có
static u32 head_in[CHUNKS][128];
void ram_jit_inventory(u64 *lookup, u64 *ras) {
    *lookup = sizeof look + sizeof hash + sizeof head_in + sizeof odd_rip +
              (HASH + PAGES) * sizeof(u32) + ram_pool_bytes;
    *ras = ram_ras_bytes;
}
static void mark_block(const Block *b) {
    u32 k = b->chunk, *m = &head_in[k][((split ? b->hot : where(b)) - where(chunk_at(k))) / (chunk_size / 128)];
    if (split || !*m) __atomic_store_n(m, where(b), __ATOMIC_RELEASE);
}
static bool find_slot(u64 o, const Block **block, u32 *n) { // lệnh khách của địa chỉ mã nằm ở o byte tính từ đầu dải
    if (o < first || o >= first + (u64)nchunk * chunk_size) return false;
    u32 k = (u32)((o - first) / chunk_size);
    const u8 *p = space + o; bool main_ = split && p < chunk_at(k) + __atomic_load_n(&chunk[k].used, __ATOMIC_ACQUIRE);
    const u8 *from = list_lo(k);
    if (main_ || !split) for (int j = (int)((u32)(p - chunk_at(k)) / (chunk_size / 128)); j >= 0; j--) {
        const u32 m = __atomic_load_n(&head_in[k][j], __ATOMIC_ACQUIRE);
        if (m && (split || m <= o)) { from = space + m; break; }
    }
    for (const u8 *a = from, *end = list_hi(k); a < end; ) {
        const Block *b = (const Block *)a;
        if (main_ ? o - b->hot >= b->nhot : p >= a + b->size) { a += b->size; continue; }
        if (!main_ && p < a + sizeof(Block)) return false;
        const Slot *s = (const Slot *)(a + b->slots);
        u32 at_ = (u32)(main_ ? o - b->hot : (u64)(p - a) - sizeof(Block) + b->nhot) / 4, i = 0; // Slot đếm theo dải liền: đường chính rồi tới phần nguội
        while (i + 1 < b->n && s[i + 1].host <= at_) i++;
        *block = b; *n = i;
        return true;
    }
    return false;
}
static u64 fixes(void) { return first + (u64)nchunk * chunk_size; }        // chỗ của vùng chứa các mẩu vá, sau miếng cuối
static u64 fix_home(u64 o) { // o nằm trong một mẩu vá: nơi mẩu đó thay cho
    u32 *f = word((u32)(o & ~15ull));
    return where(f + 2) + (u64)((i64)((i32)(f[2] << 6) >> 6) * 4) - 4;
}
static struct sigaction old_bus;
static void on_bus(int sig, siginfo_t *si, void *uc) {
    mcontext_t *m = &((ucontext_t *)uc)->uc_mcontext;
    u64 o = m->pc - (u64)space - (u64)rx;
    if (o >= first && o < fixes()) {
        u32 *p = word((u32)o), x = *p, size = x >> 30, plain, store = 0, vec = 0;
        if ((x & 0x3f200c00) == 0x19000000) plain = A_LDST_S | (x & 0xc0dff3ff), store = !(x >> 22 & 3); // LDAPUR, STLUR
        else if ((x & 0x3f200c00) == 0x1d000800) plain = 0x3c000000u | (x & 0xc0dff3ff), store = !(x >> 22 & 1), size = x >> 23 & 1 ? 4 : size, vec = 1; // bản véc tơ của LRCPC3
        else if ((x & 0x3ffffc00) == 0x38bfc000) plain = A_LDST_S | size << 30 | 1u << 22 | (x & 1023); // LDAPR
        else if ((x & 0x3ffffc00) == 0x089ffc00) plain = A_LDST_S | size << 30 | (x & 1023), store = 1; // STLR
        else if ((x & 0xfc000000) == A_B) return;                           // lệnh nhảy không vấp lỗi căn hàng: luồng khác vừa vá xong chỗ này, chạy lại là qua
        else goto other;
        atomic_fetch_add_explicit(&bus_n, 1, memory_order_relaxed);
        jit_lock();                                            // luồng này đang đứng trong mã dịch nên không giữ khoá
        const Block *b; u32 n;
        if (find_slot(o, &b, &n)) { const Slot *s = (const Slot *)((const u8 *)b + b->slots) + n; u64 g = b->rip + (u64)(i64)s->guest; jit_odd(g);
            if (caching) {
                source_pin();
                if (!jit_pinned || (vm_jit_page && vm_jit_page(g) > 0)) cache_odd(g);
                source_unpin();
            }
        }
        if (*p != x) { pthread_mutex_unlock(&mu); return; }                  // luồng khác vừa vá rồi
        if (fix_used + 16 <= FIXES) {
            u32 *f = word((u32)fixes() + fix_used); fix_used += 16;
            f[0] = store ? (marks_on ? A_DMB_ISH : A_DMB_ISHST) : plain; f[1] = store ? plain : A_DMB_ISHLD;
            f[2] = A_B | ((u32)(p + 1 - (f + 2)) & 0x3ffffff);
            clear_cache((u64)f + rx, 12);
            __atomic_store_n(p, A_B | ((u32)(f - p) & 0x3ffffff), __ATOMIC_RELEASE);
            clear_cache((u64)p + rx, 4);
            pthread_mutex_unlock(&mu);
            return;
        }
        pthread_mutex_unlock(&mu);
        // Hết chỗ vá: làm hộ lượt đọc ghi này rồi đi tiếp
        u32 rt = x & 31, rn = x >> 5 & 31; i64 off = vec || (x & 0x3f200c00) == 0x19000000 ? (i64)((i32)(x << 11) >> 23) : 0; u32 opc = plain >> 22 & 3;
        if (vec) {
            struct fpsimd_context *fp = NULL; for (struct _aarch64_ctx *h = (void *)m->__reserved; h->magic; h = (void *)((u8 *)h + h->size)) if (h->magic == FPSIMD_MAGIC) fp = (void *)h;
            if (!fp) goto other;
            __asm__ volatile("dmb ish" ::: "memory");
            if (store) memcpy((void *)(m->regs[rn] + (u64)off), &fp->vregs[rt], 1u << size); else { fp->vregs[rt] = 0; memcpy(&fp->vregs[rt], (void *)(m->regs[rn] + (u64)off), 1u << size); }
            __asm__ volatile("dmb ish" ::: "memory"); m->pc += 4; return;
        }
        u8 *a = (u8 *)(m->regs[rn] + (u64)off); u64 v = rt == 31 ? 0 : m->regs[rt];
        __asm__ volatile("dmb ish" ::: "memory");
        if (store) memcpy(a, &v, 1u << size);
        else {
            v = 0; memcpy(&v, a, 1u << size);
            if (opc > 1) { int z = 64 - (8 << size); v = (u64)((i64)(v << z) >> z); if (opc == 3) v = (u32)v; }
            if (rt != 31) m->regs[rt] = v;
        }
        __asm__ volatile("dmb ish" ::: "memory");
        m->pc += 4;
        return;
    }
other:
    if (old_bus.sa_flags & SA_SIGINFO) old_bus.sa_sigaction(sig, si, uc);
    else if (old_bus.sa_handler != SIG_DFL && old_bus.sa_handler != SIG_IGN) old_bus.sa_handler(sig);
    else { signal(sig, SIG_DFL); raise(sig); }
}

static bool left_code(u64 e) { // mọi luồng đều đã xoá sạch dấu vết của mã bỏ ở kỷ nguyên e, hoặc đang ở ngoài và sẽ xoá trước khi vào lại
    for (Jt *j = threads; j; j = j->next) if (atomic_load(&j->seen) < e && !atomic_load(&j->c->in_api) && !atomic_load(&j->out)) return false;
    return true;
}
static u64 retire(void) { // gọi sau khi đã gỡ khối: báo cho mọi luồng
    u64 e = atomic_fetch_add(&epoch, 1) + 1;
    for (Jt *j = threads; j; j = j->next) atomic_store(&j->c->poll, 1);
    stop_fence();                                                       // sau đây in_api mới tin được
    return e;
}
static void unhash(Block *b) {
    _Atomic(Block *) *h = &hash[bucket(b->rip)];
    Block *p = atomic_load_explicit(h, memory_order_relaxed);
    if (p == b) atomic_store_explicit(h, b->next, memory_order_release);
    else { while (p->next != b) p = p->next; __atomic_store_n(&p->next, b->next, __ATOMIC_RELEASE); }
    void *was = b->code;
    atomic_compare_exchange_strong(&look[look_slot(b->rip)], &was, nowhere);
    if (pair_look) {
        was = b->code;
        atomic_compare_exchange_strong(&look[look_slot(b->rip) ^ (LOOK / 2)], &was, nowhere);
    }
}
static void discard_block(Block *b) {
    if (b->ahead) {
        ahead_pending--;
        atomic_fetch_add(&cpu_ahead_wasted, 1);
    }
    b->dead = 1;
    for (u32 k = b->out, n; k; k = n) { n = links[k].onext; link_unlist(k); link_free(k); }
    for (u32 k = b->in, n; k; k = n) { n = links[k].next; link_wait(k, true); }
    for (u32 k = b->pages, n; k; k = n) {
        Node *d = &nodes[k]; n = d->more;
        if (d->prev) nodes[d->prev].next = d->next; else page_head[(d->page ^ d->page >> 14) & (PAGES - 1)] = d->next;
        if (d->next) nodes[d->next].prev = d->prev;
        memcpy((u8 *)d + 12, &freenode, 4); freenode = k;
    }
    b->in = b->out = b->pages = 0;
    chunk[b->chunk].live -= b->size;
}
static void drop_block(Block *b) { unhash(b); discard_block(b); }
// Chạy sau khi đã cất trạng thái, ngoài tín hiệu. Luồng khác có thể vừa dịch lại.
static void stale_block(u64 rip, void *entry, unsigned mismatch) {
    jit_lock();
    Block *b = find(rip);
    if (b && b->code == entry) {
        atomic_fetch_add(&gen, 1);
        drop_block(b);
        atomic_fetch_add(&gen, 1);
        if (mismatch) atomic_fetch_add(&byte_drops, 1);
        retire();
    }
    pthread_mutex_unlock(&mu);
}
#pragma weak ram_add
static u32 held[CHUNKS];                                                // số byte đầu miếng đã từng ghi, tức là đang chiếm RAM
static void hold(u32 k) { // khai với sổ RAM
    u32 n = filled(&chunk[k]);
    if (n <= held[k]) return;
    if (ram_add) ram_add(RAM_CODE, n - held[k]);
    held[k] = n;
}
static void give_back(u32 keep) { // miếng trống không luồng nào còn đứng trong: trả RAM cho máy, thay vì để mã chết bị đẩy ra swap
    // Hai ánh xạ dùng cùng memfd. Chỉ đục lỗ từ phía ghi khi mọi luồng đã rời mã.
    if (rx ? !opt_on(OPT_RAM_DUAL) : !opt_on(OPT_MEM_BACK)) return;
    for (u32 k = 0; k < nchunk; k++) {
        if (k == keep || chunk[k].state != K_FREE || !held[k]) continue;
        if (rx) {
            if (ram_dual_drop(chunk_at(k), chunk_size)) return;
            opt_count(OPT_RAM_DUAL, held[k]);
        } else {
            if (madvise(chunk_at(k), chunk_size, MADV_DONTNEED)) continue;
            opt_count(OPT_MEM_BACK, held[k]);
        }
        if (ram_add) ram_add(RAM_CODE, -(i64)held[k]);
        held[k] = chunk[k].used = chunk[k].cold = 0;
    }
}
static void open_next(void) { // miếng đang ghi đã đầy: tìm miếng khác, và bỏ trước vài miếng cũ để lần sau có sẵn chỗ
    Chunk *c = &chunk[open_chunk];
    if (c->state == K_OPEN) { c->state = K_FULL; if (ep) count_used(open_chunk); c->seq = ++chunk_seq; }
    u32 spare = 0, got = CHUNKS;
    for (u32 k = 0; k < nchunk; k++) {
        if (chunk[k].state == K_FULL && !chunk[k].live) { chunk[k].state = K_LIMBO; chunk[k].epoch = atomic_load(&epoch); }
        if (chunk[k].state == K_LIMBO && left_code(chunk[k].epoch)) chunk[k].state = K_FREE;
        spare += chunk[k].state == K_FREE || chunk[k].state == K_LIMBO;
    }
    for (; spare < 2; spare++) {
        u32 old = CHUNKS;
        for (u32 k = 0; k < nchunk; k++) if (chunk[k].state == K_FULL && (old == CHUNKS || chunk[k].seq < chunk[old].seq)) old = k;
        if (old == CHUNKS) break;
        atomic_fetch_add(&gen, 1);
        for (u8 *p = list_lo(old), *end = list_hi(old); p < end; p += ((Block *)p)->size) if (!((Block *)p)->dead) { jit_note(JR_EVICT); drop_block((Block *)p); }
        atomic_fetch_add(&gen, 1);
        chunk[old].epoch = retire(); chunk[old].state = left_code(chunk[old].epoch) ? K_FREE : K_LIMBO;
    }
    for (u32 k = 0; k < nchunk && got == CHUNKS; k++) if (chunk[k].state == K_FREE) got = k;
    if (got == CHUNKS) { ep = NULL; return; }                              // chờ các luồng rời mã cũ; trong lúc đó run.c chạy từng lệnh
    give_back(got);
    chunk[got] = (Chunk){ .state = K_OPEN }; open_chunk = got; memset(head_in[got], 0, sizeof head_in[got]);
    ep = (u32 *)chunk_at(got); ct = (u32 *)(chunk_at(got) + chunk_size);
}

// Khối chưa có mã chạy phải chờ công bố. Không để con trỏ Cpu tồn tại sau khi trả lời.
typedef struct Translation {
    struct Translation *next;
    pthread_cond_t ready;
    const Cpu *cpu;
    u64 rip;
    void *code;
    bool done;
    u64 built;
    u64 mu_ns;
    FlBuild log;
} Translation;
static pthread_mutex_t jobs_mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t jobs_wait = PTHREAD_COND_INITIALIZER;
static Translation *jobs, **jobs_tail = &jobs;
static bool jobs_on;
static void *ahead_loop(void *);
#pragma weak ram_pressure
#pragma weak pe_jit_prot
static void *translate_loop(void *unused) {
    role_auxiliary();
    (void)unused;
    pthread_mutex_lock(&jobs_mu);
    for (;;) {
        while (!jobs) pthread_cond_wait(&jobs_wait, &jobs_mu);
        Translation *job = jobs;
        jobs = job->next;
        if (!jobs) jobs_tail = &jobs;
        pthread_mutex_unlock(&jobs_mu);
        hint = job->cpu;
        void *code = jit_block(job->rip);
        hint = NULL;
        pthread_mutex_lock(&jobs_mu);
        if (fl_on()) {
            job->built = fl_blocks;
            job->mu_ns = fl_local[CPU_FRAMELOG_MU];
            job->log = fl_build;
            fl_blocks = fl_local[CPU_FRAMELOG_MU] = 0;
            fl_build = (FlBuild){0};
        }
        job->code = code;
        job->done = true;
        pthread_cond_signal(&job->ready);
    }
    return NULL;
}
bool vm_noexec(u64 at) __attribute__((weak));
static void *translate_request(Cpu *c, u64 rip) {
    if (vm_noexec && vm_noexec(rip)) return NULL;                       // để step() báo lỗi
    if (!jobs_on) { hint = c; return jit_block(rip); }
    Translation job = { .ready = PTHREAD_COND_INITIALIZER, .cpu = c, .rip = rip };
    jit_note(JR_QUEUE);
    pthread_mutex_lock(&jobs_mu);
    *jobs_tail = &job;
    jobs_tail = &job.next;
    pthread_cond_signal(&jobs_wait);
    while (!job.done) pthread_cond_wait(&job.ready, &jobs_mu);
    pthread_mutex_unlock(&jobs_mu);
    pthread_cond_destroy(&job.ready);
    __asm__ volatile("isb" ::: "memory");
    if (fl_on()) {
        if (!fl_build.first[0]) memcpy(fl_build.first, job.log.first, sizeof fl_build.first);
        fl_build.restored += job.log.restored;
        fl_blocks += job.built;
        fl_local[CPU_FRAMELOG_MU] += job.mu_ns;
    }
    return job.code;
}
bool jit_init(void) {
    if (enter) return true;
    smc_on = opt_on(OPT_CPU_SMC) && vm_jit_pin && vm_smc_code && vm_smc_watch;
    const char *dem = cs_samples ? getenv("VIGIL_DEM") : NULL;
    // Startup-only QA can end before the first Present. Reuse the existing
    // initializer-thread timers without enabling address/lock tracing.
    const char *startup = getenv("VIGIL_HISTORY");
    if ((startup && !strcmp(startup, "1")) ||
        (dem && !strcmp(dem, "1") && opt_on(OPT_CPU_JTIME))) {
        u64 freq;
        __asm__ volatile("mrs %0, cntfrq_el0" : "=r"(freq));
        atomic_store(&jit_freq, freq);
        jtime_main = true;
    }
    ArmCaps caps = host_caps();
    unsigned long ctr = 0;
    if (!getenv("VG_NO_CTR_EL0")) __asm__ volatile("mrs %0, ctr_el0" : "=r"(ctr));
    code_cache = arm_code_cache(ctr, getenv("VG_FULL_CACHE_SYNC") != NULL);
    lse = caps.lse; crc = caps.crc; aes = caps.aes; pmull = caps.pmull; sha2 = caps.sha2;
    const char *mode = getenv("VG_TSO_MODE");
    rcpc = caps.rcpc;
    rcpc2 = caps.rcpc2;
    can_rcpc3 = caps.rcpc3;
    if (rcpc2) { // qemu 8.2 hiểu số âm trong LDAPUR thành số dương: thử thật rồi mới dùng
        u64 v[66]; memset(v, 0, sizeof v); v[0] = 1;
        register u64 *p __asm__("x1") = v + 1; register u64 got __asm__("x0");
        __asm__ volatile(".inst 0xd95f8020" : "=r"(got) : "r"(p) : "memory"); // ldapur x0, [x1, #-8]
        low_off = got == 1 ? -256 : 0;
    }
    dead_reg = opt_on(OPT_CPU_DEADREG); sse_logic = opt_on(OPT_CPU_SSELOGIC);
    hash_look = opt_on(OPT_CPU_LOOKHASH);
    edge_flags = opt_on(OPT_CPU_X15_EDGE);
    zero_branch = opt_on(OPT_CPU_X15_ZERO);
    pair_look = opt_on(OPT_CPU_X15_PAIR);
    iat_guess = opt_on(OPT_CPU_IAT);
    lock_light = opt_on(OPT_CPU_LIGHTLOCK);
    lock_inline = opt_on(OPT_CPU_INLINELOCK);
    lock_fast = lock_inline || lock_release || lock_light || opt_on(OPT_CPU_LOCK);
    direct = opt_on(OPT_CPU_DIRECT); tsc_self = caps.ecv; // HWCAP2_ECV
    rcpc3 = can_rcpc3 && opt_on(OPT_CPU_L3); // HWCAP2_LRCPC3
    tso_mode = !rcpc || (mode && !strcmp(mode, "dmb")) ? TSO_DMB : mode && !strcmp(mode, "stlr") ? TSO_STLR : !mode && opt_on(OPT_CPU_RELEASE) ? TSO_STLR : TSO_RCPC;
    marks_on = opt_on(OPT_CPU_MARK);
    strict = getenv("VG_TSO_STRICT") != NULL || !opt_on(OPT_CPU_FENCE); vloose = opt_on(OPT_CPU_VEC) && !strict;
    ret_guess = opt_on(OPT_CPU_RET); fuse = opt_on(OPT_CPU_FUSE); idiom = opt_on(OPT_CPU_IDIOM);
    tidy = fuse && (!getenv("VG_TIDY") || atoi(getenv("VG_TIDY")));
    for (size_t k = 0; k < sizeof vops / sizeof *vops; k++) venc[vops[k].op] = vops[k].enc, vswap[vops[k].op] = vops[k].swap;
    waiting = calloc(HASH, sizeof *waiting); page_head = calloc(PAGES, sizeof *page_head);
    if (!waiting || !page_head || pipe2(probe_fd, O_CLOEXEC | O_NONBLOCK)) return false;
    jit_detail = fl_detail();
    spin_light = opt_on(OPT_CPU_X15_SPIN);
    if (!map_space()) return false;
    if (opt_on(OPT_CPU_CACHE) && !opt_on(OPT_API_ERRORS)) {
        if (!split && !rx && opt_on(OPT_CPU_MAP)) {
            long page = sysconf(_SC_PAGESIZE);
            if (page >= 4096 && page <= 65536) map_page = (u32)page;
            opt_unit(OPT_CPU_MAP, "byte ánh xạ");
        }
        u64 o[] = { split, gate_light, vloose, lse, crc, aes, pmull, sha2, rcpc, (u64)tso_mode, (u64)low_off, rcpc2, rcpc3, strict, tidy, cpu_avx, vg_cpu_disable, wow_on, opt_on(OPT_CPU_FENCE), opt_on(OPT_CPU_RET), opt_on(OPT_CPU_FUSE), opt_on(OPT_CPU_IDIOM), opt_on(OPT_CPU_X87), direct, tsc_self,
                    st_exit - (u64)space - (u64)rx, st_look - st_exit, st_help - st_exit, st_helpx - st_exit, st_miss - st_exit, st_full - st_exit, st_native - st_exit, st_native_d3d - st_exit, st_return - st_exit, st_strings_end - st_exit, marks_on, hash_look, dead_reg, sse_logic, iat_guess, lock_release, lock_inline,
                    edge_flags, zero_branch, pair_look, jit_detail, spin_light, lock_fast, lock_light, FRAME };
        cache_start(cache_hash(sizeof(Block) + sizeof(Slot) + split, o, sizeof o)); // bản tách cũ thiếu mốc lối phụ
        caching = true; opt_unit(OPT_CPU_CACHE, "lệnh x86");
    }
    if (startup && !strcmp(startup, "1"))
        fprintf(stderr, "[R315CPU] cache=%d strict=%d tso=%d\n",
                (int)caching, (int)strict, (int)tso);
    if (opt_on(OPT_CPU_AHEAD_ENABLE) && module_at) {
        opt_unit(OPT_CPU_AHEAD_ENABLE, "khối đã dùng");
        pthread_t worker;
        if (!role_create(&worker, NULL, ahead_loop, NULL)) {
            pthread_detach(worker);
            ahead_on = true;
        }
    }
    if (opt_on(OPT_CPU_BUILDTHREAD)) {
        pthread_t worker;
        if (!role_create(&worker, NULL, translate_loop, NULL)) {
            pthread_detach(worker);
            jobs_on = true;
        }
    }
    return true;
}
static void remember(const Block *b, u64 g) { // đưa vào bảng tra; nếu vừa có người gỡ khối thì rút lại
    void *was = b->code;
    if (g & 1) return;
    u32 pos = look_slot(b->rip);
    if (pair_look) {
        void *first = atomic_load(&look[pos]);
        if (first != nowhere && first != was) pos ^= LOOK / 2;
    }
    atomic_store(&look[pos], b->code);
    if (atomic_load(&gen) != g) atomic_compare_exchange_strong(&look[pos], &was, nowhere);
}
// Chỉ nối cạnh vào khối dự đoán khi luồng chạy thật sự cần nó.
static void publish_edges(Block *b) {
    if (b->ahead) {
        b->ahead = 0;
        ahead_pending--;
        atomic_fetch_add(&vg_opt_gain[OPT_CPU_AHEAD_ENABLE], 1);
    }
    remember(b, atomic_load(&gen));
    jtime_switch(JT_LINK);
    for (u32 k = waiting[bucket(b->rip)], n; k; k = n) {
        n = links[k].next;
        if (links[k].rip == b->rip) { link_unlist(k); link_tie(k, b, false); }
    }
}
void *jit_find(u64 rip) {
    // Với mã tách, không cho gỡ khối giữa lúc tìm và lúc ghi look.
    if (split || ahead_on) jit_lock();
    u64 g = atomic_load(&gen);
    Block *b = find(rip);
    if (b && b->ahead) publish_edges(b);
    else if (b) remember(b, g);
    void *code = b ? b->code : NULL;
    if (split || ahead_on) pthread_mutex_unlock(&mu);
    return code;
}
static bool page_note(Block *b) { // ghi khối vào danh sách của mọi trang mà nó đọc mã
    u64 last = ~0ull; const Slot *s = (const Slot *)((const u8 *)b + b->slots);
    for (u32 k = 0; k < b->n; k++) for (u64 a = b->rip + (u64)(i64)s[k].guest, p = a >> 12; s[k].len && p <= (a + s[k].len - 1) >> 12; p++) {
        if (p == last) continue;
        last = p;
        bool had = false;
        for (u32 j = b->pages; j; j = nodes[j].more) had |= nodes[j].page == p;
        if (had) continue;
        u32 j = pool(&nodes, &nnodes, &capnodes, &freenode, sizeof *nodes), *h = &page_head[(p ^ p >> 14) & (PAGES - 1)];
        if (!j) return false;
        nodes[j] = (Node){ p, where(b), *h, 0, b->pages };
        if (*h) nodes[*h].prev = j;
        *h = j; b->pages = j;
    }
    return true;
}
// cpu.tach: đưa một dải liền (đường chính `hot` byte, rồi phần nguội) về hai đầu miếng đang mở, rồi nối lại những chỗ phụ thuộc vào nơi nằm
static Block *place(const Cached *c, const u64 *to, bool fresh_) { // fresh_: vừa dịch xong, các ô đích đang đúng sẵn
    const u32 nc = c->bytes - c->hot, size = nc + (u32)sizeof(Block);
    if (!ep || (u64)((u8 *)ct - (u8 *)ep) < 8 + (u64)c->hot + size) open_next();
    if (!ep) return NULL;
    Block *b = made_block = (Block *)((u8 *)ct - size); u8 *q = (u8 *)ep + 8, *cold_ = (u8 *)(b + 1);
    memcpy(ep, &c->rip, 8);                                             // lookup() và jit_run so rip ở 16 byte trước mã
    memcpy(q, c->code, c->hot); memcpy(cold_, c->code + c->hot, nc);
    *b = (Block){ .size = size, .slots = c->slots - c->hot + (u32)sizeof(Block), .n = c->nslot, .chunk = open_chunk, .rip = c->rip, .hot = where(q), .nhot = c->hot, .code = q + rx + 8 };
    ep = (u32 *)(q + c->hot); ct = (u32 *)b;
#define PUT(o) ((o) < c->hot ? q + (o) : cold_ + ((o) - c->hot))
    for (u32 k = 0; k < c->nfix; k++) {
        const u32 t = c->fix[k].to & ~(FIX_CELL | FIX_IN); u8 *p = PUT(c->fix[k].at);
        if (c->fix[k].to & FIX_CELL) { if (!fresh_) memcpy(p, &to[t], 8); }
        else set_at((u32 *)p, c->fix[k].to & FIX_IN ? (u64)PUT(t) + (u64)rx : (u64)space + (u64)rx + t);
    }
    for (u32 k = 0; k < c->nlink; k++) {
        const CacheLink *l = &c->link[k];
        u32 *a = (u32 *)PUT(l->at), *s = l->site ? (u32 *)PUT(l->site) : NULL;
        set_at(a, (u64)(a + 1) + (u64)rx); if (s) set_at(s, (u64)a + (u64)rx);
        link_new(to[k], a, s, l->loop);
    }
#undef PUT
    clear_cache((u64)q + (u64)rx, c->hot); clear_cache((u64)cold_ + (u64)rx, nc);
    return b;
}
static u32 kind(void) { return (u32)tso | (u32)ret_flags << 1; }          // hai cách dịch khác nhau của cùng một khối có hai bản lưu
// Chỉ thay trang chưa công bố. MAP_PRIVATE để bản vá SIGBUS không đổi tệp.
static u32 map_prefix(const Cached *c) {
    if (!map_page || c->slots < map_page || (c->offset & (map_page - 1))) return 0;
    u32 n = c->slots;
    for (u32 k = 0; k < c->nfix; k++) if (c->fix[k].at < n) n = c->fix[k].at;
    for (u32 k = 0; k < c->nlink; k++) {
        const CacheLink *l = &c->link[k];
        if (l->at < n) n = l->at;
        if (l->site && l->site < n) n = l->site;
    }
    n &= ~(map_page - 1);
    if (!n) return 0;
    u8 *base = (u8 *)ep;
    u32 gap = (u32)(0ull - (u64)base - sizeof(Block)) & (map_page - 1);
    if (gap && gap < sizeof(Block)) gap += map_page;
    if (base + gap + sizeof(Block) + c->bytes > chunk_at(open_chunk) + chunk_size) return 0;
    u8 *dst = base + gap + sizeof(Block);
    int prot = PROT_READ | PROT_WRITE | PROT_EXEC;
    // Thử quyền thực thi trước khi thay phần đã dành trong dải JIT.
    void *test = mmap(NULL, n, prot, MAP_PRIVATE, c->fd, c->offset);
    if (test == MAP_FAILED) { map_page = 0; return 0; }
    munmap(test, n);
    if (mmap(dst, n, prot, MAP_PRIVATE | MAP_FIXED, c->fd, c->offset) == MAP_FAILED) {
        map_page = 0;
        return 0;
    }
    if (gap) *(Block *)base = (Block){ .size = gap, .dead = 1 };
    ep = (u32 *)(base + gap);
    opt_count(OPT_CPU_MAP, n);
    return n;
}
enum { BATCH_LIMIT = 8 };
typedef struct { u64 target[BATCH_LIMIT]; u32 n; } RestoreBatch;
static void queue_edges(RestoreBatch *batch, const Cached *c) {
    if (ahead_on) {
        ahead_begin(c->rip);
        for (u32 i = 0; i < c->nlink; i++) if (!c->link[i].cell) ahead_edge(c->link[i].rip);
    }
    if (!batch) return;
    for (u32 i = 0; i < c->nlink && batch->n < BATCH_LIMIT; i++) {
        u64 rip = c->link[i].rip;
        if (!rip || c->link[i].cell || find(rip)) continue;
        u32 k = 0;
        while (k < batch->n && batch->target[k] != rip) k++;
        if (k == batch->n) batch->target[batch->n++] = rip;
    }
}
static Block *revive(u64 rip, RestoreBatch *batch) { // dựng lại khối từ bản lưu trên đĩa: chép, sửa những chỗ trỏ ra ngoài khối
    Cached c; u64 to[MAXI * 6];
    if (mutable_code(rip)) return NULL;
    bool found = cache_find(rip, kind(), readable, &c);
    smc_page = ~0ull;
    if (!found) return NULL;
    if (smc_on) for (u32 k = 0; k < c.nspan; k++) {
        u64 a = c.span[k].at;
        for (u64 p = a & ~4095ull; p < a + c.span[k].len; p += 4096)
            if (mutable_code(p)) return NULL;
    }
    if ((c.bytes - c.hot) & 15 || (split ? c.hot < 16 || c.hot >= c.bytes || (c.hot & 15) != 8 || c.slots < c.hot : c.hot != 0) || c.bytes > ROOM - 256 || (u64)c.slots + (u64)c.nslot * sizeof(Slot) > c.bytes || c.nlink > MAXI * 6 || !c.nslot) return NULL;
    for (u32 k = 0; k < c.nlink; k++) {
        const CacheLink *l = &c.link[k];
        if ((u64)l->at + 4 >= c.bytes || (u64)l->site + 4 >= c.bytes || (l->at | l->site) & 3) return NULL;
        to[k] = l->rip;
        if (l->cell) {
            // FIX_CELL dùng lần xuất hiện đầu. Mọi nhánh cùng ô phải dùng đúng giá trị đó.
            u32 j = 0;
            while (j < k && c.link[j].cell != l->cell) j++;
            to[k] = j < k ? to[j] : probe_cell(l->cell);
            if (!to[k]) return NULL;
        }
    }
    for (u32 k = 0; k < c.nfix; k++) if ((u64)c.fix[k].at + 8 > c.bytes || c.fix[k].at & 3 || (c.fix[k].to & FIX_CELL ? (c.fix[k].to & ~FIX_CELL) >= c.nlink : c.fix[k].to & FIX_IN ? !split || (c.fix[k].to & ~FIX_IN) >= c.bytes : c.fix[k].to >= STUBS)) return NULL;
    if (odd_count(rip, (const Slot *)(c.code + c.slots), c.nslot) > c.odd) return NULL; // lưu rồi mới biết có chỗ lệch hàng: dịch lại, lần này dùng rào ngay
    if (split) {
        Block *b = place(&c, to, false);
        if (b) { opt_count(OPT_CPU_CACHE, c.nslot); queue_edges(batch, &c); }
        return b;
    }
    u32 mapped = map_page ? map_prefix(&c) : 0;
    Block *b = made_block = (Block *)ep;
    *b = (Block){ .size = c.bytes + (u32)sizeof(Block), .slots = c.slots + (u32)sizeof(Block), .n = c.nslot, .chunk = open_chunk, .rip = rip };
    u8 *q = (u8 *)(b + 1);
    memcpy(q + mapped, c.code + mapped, c.bytes - mapped);
    b->code = q + rx + 8;
    ep = (u32 *)(q + c.bytes);
    for (u32 k = 0; k < c.nfix; k++) {
        if (c.fix[k].to & FIX_CELL) memcpy(q + c.fix[k].at, &to[c.fix[k].to & ~FIX_CELL], 8);
        else set_at((u32 *)(q + c.fix[k].at), (u64)space + (u64)rx + c.fix[k].to);
    }
    for (u32 k = 0; k < c.nlink; k++) {
        u32 *a = (u32 *)(q + c.link[k].at), *s = c.link[k].site ? (u32 *)(q + c.link[k].site) : NULL;
        set_at(a, (u64)(a + 1) + (u64)rx); if (s) set_at(s, (u64)a + (u64)rx);
        link_new(to[k], a, s, c.link[k].loop);
    }
    opt_count(OPT_CPU_CACHE, c.nslot);
    queue_edges(batch, &c);
    return b;
}
static Block *build_split(u64 rip) { // dựng ở chỗ nháp rồi đưa về chỗ
    static u64 to[MAXI * 6];
    u32 *keep = ep; ep = (u32 *)(space + STUBS);
    Block *b = build(rip); ep = keep;
    if (!b) return NULL;
    const u32 bytes = b->size - (u32)sizeof(Block) - 8;
    for (u32 k = 0; k < nclink; k++) to[k] = clink[k].rip;
    return place(&(Cached){ .rip = rip, .code = (u8 *)start, .bytes = bytes, .hot = b->nhot, .slots = b->slots - (u32)sizeof(Block) - 8, .nslot = b->n, .fix = cfix, .link = clink, .nfix = (u16)ncfix, .nlink = (u16)nclink }, to, true);
}
// Đang giữ mu, cả mã vừa dịch lẫn khối lấy từ bộ lưu đều qua đây.
extern bool native_label(u32, char *, size_t) __attribute__((weak));
static void perf_label(const Block *b, bool restored, char *out, size_t cap) {
    // Dùng số hiệu đã giải mã, không đọc lại trang khách. Không dùng in[] khi phục hồi.
    if (!restored) {
        int k = 0;
        while (k < n_in && in[k].op == O_NOP && !in[k].rep) k++;
        if (k < n_in && in[k].op == O_NATIVE) {
            u32 id = (u32)in[k].imm;
            if (native_label && native_label(id, out, cap)) return;
            void *fn = NULL;
            const char *name = native_info(id, &fn);
            if (name && *name) { snprintf(out, cap, "stub.%s", name); return; }
            snprintf(out, cap, "stub_%x", id);
            return;
        }
    }
    Module *m = module_at ? module_at(b->rip) : NULL;
    if (m && m->name[0]) snprintf(out, cap, "%.64s+0x%llx", m->name, (unsigned long long)(b->rip - m->base));
    else snprintf(out, cap, "guest_%llx", (unsigned long long)b->rip);
}
static void perf_block(const Block *b, bool restored) {
    static FILE *out;
    static bool tried;
    if (!tried) {
        tried = true;
        const char *s = getenv("VIGIL_PERFMAP");
        if (!s || *s != '1') return;
        const char *dir = getenv("TMPDIR");
        char path[4096];
        int len = snprintf(path, sizeof path, "%s/perf-%d.map", dir && *dir ? dir : "/tmp", getpid());
        if (len < 0 || (size_t)len >= sizeof path) return;
        int fd = open(path, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC | O_NOFOLLOW, 0600);
        if (fd < 0) return;
        out = fdopen(fd, "w");
        if (!out) { close(fd); return; }
        fprintf(stderr, "VIGIL_PERFMAP %s\n", path);
    }
    if (!out) return;
    char name[256];
    perf_label(b, restored, name, sizeof name);
    for (char *p = name; *p; p++) if ((unsigned char)*p <= 32) *p = '_';
    if (split) fprintf(out, "%llx %x %s_hot\n", (unsigned long long)b->code - 8, (unsigned)b->nhot, name);
    fprintf(out, "%llx %llx %s\n", (unsigned long long)(b + 1) + rx,
        (unsigned long long)(b->size - sizeof *b), name);
    fflush(out);
}
static Block *load_block(u64 rip, bool extra, RestoreBatch *batch) {
    Block *b = find(rip);
    if (b) {
        if (b->ahead && !extra && !ahead_work) publish_edges(b);
        jit_note(JR_RACE);
    }
    if (!b) {
        // Không mở miếng mới khi đọc trước: không được đẩy chính khối gốc ra.
        if (extra && (!ep || (split ? (size_t)((u8 *)ct - (u8 *)ep) :
                chunk_size - (size_t)((u8 *)ep - chunk_at(open_chunk))) < ROOM)) return NULL;
        if (!ep || (!split && chunk_size - (u32)((u8 *)ep - chunk_at(open_chunk)) < ROOM)) open_next();
        u32 *from = ep;
        memset(page_ok, 0, sizeof page_ok);
        smc_page = ~0ull;
        if (caching && ep) jtime_switch(JT_RESTORE);
        bool old = caching && ep && (b = revive(rip, batch));
        if (!old && (extra || (ahead_work && atomic_load(&ahead_waiters)))) { jtime_switch(JT_COUNT); return NULL; }
        if (!old) jtime_switch(JT_BUILD);
        jit_note(old ? JR_RESTORE : ep ? JR_BUILD : JR_NOSPACE);
        if (old || (ep && (b = split ? build_split(rip) : build(rip)))) {
            if (!split) clear_cache((u64)from + rx, (u64)(ep - from) * 4);
            mark_block(b); chunk[b->chunk].live += b->size; count_used(b->chunk); hold(b->chunk);
            u32 h = bucket(rip);
            b->next = atomic_load(&hash[h]);
            atomic_store_explicit(&hash[h], b, memory_order_release);
            if (!page_note(b)) { drop_block(b); chunk[b->chunk].epoch = retire(); b = NULL; }
            else {
                if (!ahead_work && fl_on()) {
                    if (!fl_build.first[0]) {
                        Module *m = module_at ? module_at(rip) : NULL;
                        snprintf(fl_build.first, sizeof fl_build.first, "%.63s+0x%llx",
                            m ? m->name : "guest", (unsigned long long)(m ? rip - m->base : rip));
                        for (char *q = fl_build.first; *q; q++)
                            if (*q == ',' || *q == '"' || (unsigned char)*q < 32) *q = '_';
                    }
                    if (old) fl_build.restored++; else fl_blocks++;
                }
                if (ahead_on && !old) {
                    ahead_begin(rip);
                    for (int i = 0; i < n_in; i++)
                        if (in[i].op == O_JCC || ((in[i].op == O_JMP || in[i].op == O_CALL) && in[i].sk == K_I))
                            ahead_edge(in[i].imm);
                }
                perf_block(b, old);
                if (!ahead_work && caching && !old && !nosave) cache_add(&(Cached){ .rip = rip, .code = split ? space + b->hot : (u8 *)(b + 1), .cold = (u8 *)(b + 1), .hot = b->nhot, .bytes = b->size - (u32)sizeof(Block) + b->nhot, .slots = b->slots - (u32)sizeof(Block) + b->nhot, .nslot = b->n,
                    .span = cspan, .fix = cfix, .link = clink, .nspan = (u16)ncspan, .nfix = (u16)ncfix, .nlink = (u16)nclink, .tso = (u16)kind(), .odd = odd_count(rip, (const Slot *)((const u8 *)b + b->slots), b->n) });
                if (ahead_work) {
                    b->ahead = 1;
                    ahead_pending++;
                    opt_count(OPT_CPU_AHEAD_ENABLE, 0);
                } else {
                    publish_edges(b);
                    if (ahead_on) ahead_send();
                }
            }
        }
    }
    jtime_switch(JT_COUNT);
    return b;
}
static void *ahead_loop(void *unused) {
    role_auxiliary();
    (void)unused;
    for (;;) {
        AheadBatch batch;
        ahead_receive(&batch);
        for (unsigned i = 0; i < batch.n; i++) {
            if (batch.generation != atomic_load(&gen) || (ram_pressure && ram_pressure() >= 2)) break;
            if (atomic_load(&ahead_waiters)) break;
            if (pthread_mutex_trylock(&mu)) {
                usleep(100);
                if (atomic_load(&ahead_waiters) || pthread_mutex_trylock(&mu)) break;
            }
            u64 rip = batch.target[i];
            bool cancel = atomic_load(&ahead_waiters) || batch.generation != atomic_load(&gen) ||
                !ep || (split ? (size_t)((u8 *)ct - (u8 *)ep) :
                    chunk_size - (size_t)((u8 *)ep - chunk_at(open_chunk))) < ROOM;
            if (!cancel && !find(rip)) {
                if (vm_jit_pin && (!vm_jit_try_pin || !vm_jit_try_pin())) {
                    pthread_mutex_unlock(&mu);
                    break;
                }
                jit_pinned = vm_jit_pin != NULL;
                Module *m = module_at(rip);
                if (m && m->base == batch.base && !m->builtin && !atomic_load(&ahead_waiters) &&
                    (!pe_jit_prot || pe_jit_prot(rip) == 0x20) && (!vm_jit_page || vm_jit_page(rip) > 0)) {
                    ahead_work = &batch;
                    ahead_depth = batch.depth[i];
                    load_block(rip, false, NULL);
                    ahead_work = NULL;
                }
                source_unpin();
            }
            bool again = ret_flags_new;
            ret_flags_new = false;
            pthread_mutex_unlock(&mu);
            if (again) { jit_flush(); break; }
            if (cancel) break;
        }
    }
    return NULL;
}
void *jit_block(u64 rip) {
    jit_lock();
    jtime_active = jtime_main;
    RestoreBatch batch = { .target = { rip }, .n = 1 };
    bool group = caching && opt_on(OPT_CPU_CLUSTER);
    source_pin();
    Block *b = load_block(rip, false, group ? &batch : NULL);
    for (u32 i = 1; b && i < batch.n; i++)
        if (load_block(batch.target[i], true, &batch)) jit_note(JR_EXTRA);
    source_unpin();
    jtime_active = false;
    void *code = b ? b->code : NULL;
    bool again = ret_flags_new; ret_flags_new = false;
    pthread_mutex_unlock(&mu);
    if (again) jit_flush();                                             // hàm dịch trước lúc này không giữ cờ. find_code() thấy epoch đổi sẽ dịch lại
    return code;
}
void jit_enter(Cpu *c, void *code) { enter(c, code, jit_detail ? fl_locks() : NULL); }

// ---- luồng ----
static Jt *jt(const Cpu *c) { return (Jt *)((c->host_sp & ~(u64)(RAS_AREA - 1)) + RAS_JT); }
static void forget_returns(const Jt *j) { u8 *a = (u8 *)((u64)j & ~(u64)(RAS_AREA - 1)); memset(a + RAS_AREA / 2, 0xff, RAS_JT - RAS_AREA / 2); }
static Jt *attach(Cpu *c) {
    u8 *m = mmap(NULL, 2 * RAS_AREA, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    if (m == MAP_FAILED) return NULL;
    u64 a = ((u64)m + RAS_AREA - 1) & ~(u64)(RAS_AREA - 1);
    Jt *j = (Jt *)(a + RAS_JT);
    memset((void *)(a + RAS_BASE), 0xff, RAS_JT - RAS_BASE);            // đáy: những cặp không bao giờ khớp
    j->c = c; j->map = m;
    if (opt_on(OPT_RAM_AUDIT)) atomic_fetch_add(&ram_ras_bytes, 2 * RAS_AREA);
    jit_lock();
    if (!threads && !old_bus.sa_flags) { // tới lúc này nt_seh.c đã đặt bộ xử lý của nó; mình đứng trước, việc không phải của mình thì chuyển cho nó
        struct sigaction a = { .sa_sigaction = on_bus, .sa_flags = SA_SIGINFO | SA_ONSTACK };
        sigemptyset(&a.sa_mask); sigaction(SIGBUS, &a, &old_bus); old_bus.sa_flags |= 1 << 30;
    }
    atomic_store(&j->seen, atomic_load(&epoch));
    j->next = threads; threads = j;
    pthread_mutex_unlock(&mu);
    c->host_sp = a + RAS_BASE;
    return j;
}
void jit_thread_free(Cpu *c) {
    if (!c->host_sp) return;
    Jt *j = jt(c);
    jit_lock();
    for (Jt **p = &threads; *p; p = &(*p)->next) if (*p == j) { *p = j->next; break; }
    pthread_mutex_unlock(&mu);
    c->host_sp = 0;
    munmap(j->map, 2 * RAS_AREA);
    if (opt_on(OPT_RAM_AUDIT)) atomic_fetch_sub(&ram_ras_bytes, 2 * RAS_AREA);
}
void jit_out(Cpu *c, bool out) { if (c->host_sp) atomic_store(&jt(c)->out, out); } // quanh những chỗ luồng có thể đứng lâu ngoài mã dịch
static __attribute__((noinline)) void *find_code(Cpu *c) { // đường chậm của jit_run
    Jt *j = c->host_sp ? jt(c) : attach(c);
    if (!j) return NULL;
    for (u64 rip = c->rip;;) {
        u64 e = atomic_load(&epoch);
        if (atomic_load_explicit(&j->seen, memory_order_relaxed) != e) { forget_returns(j); __asm__ volatile("isb"); atomic_store(&j->seen, e); }
        void *slot = cs_samples ? atomic_load_explicit(&look[look_slot(rip)], memory_order_acquire) : NULL;
        u64 miss_at = fl_on() ? fl_now() : 0;
        void *p = jit_find(rip);
        if (p) {
            if (miss_at) fl_jit += fl_now() - miss_at;
            jit_note(JR_HASH);
            if (slot && slot != nowhere && slot != p) jit_note(JR_COLLISION);
            return p;
        }
        atomic_store(&j->out, 1);
        p = translate_request(c, rip);
        if (miss_at) fl_jit += fl_now() - miss_at;
        atomic_store(&j->out, 0);
        if (!p || atomic_load(&epoch) == e) return p;                       // khác: có thể chính khối vừa dịch đã bị bỏ
    }
}
static __attribute__((noinline)) bool run_slow(Cpu *c, bool call) { void *p = find_code(c); return p && (call ? enter_call : enter)(c, p, jit_detail ? fl_locks() : NULL); }
// Chạy tiếp từ c->rip tới khi có việc phải về C. call: vào từ guest_call. false: không dịch được lệnh ở đó
bool jit_run(Cpu *c, bool call) {
    if (__builtin_expect(c->host_sp != 0, 1) && __builtin_expect(atomic_load_explicit(&jt(c)->seen, memory_order_relaxed) == atomic_load(&epoch), 1)) {
        void *p = atomic_load_explicit(&look[look_slot(c->rip)], memory_order_acquire);
        if (__builtin_expect(((const u64 *)p)[-2] == c->rip, 1)) return (call ? enter_call : enter)(c, p, jit_detail ? fl_locks() : NULL);
    }
    return run_slow(c, call);
}

int jit_sync(Cpu *c, void *ucontext);                                    // nt_seh.c dùng, khai ở đó
// Gọi từ signal handler. Lỗi nằm trong mã đã dịch thì chép trạng thái khách từ thanh ghi máy về c, c->rip là lệnh gây lỗi.
// Trả về 1: đã chép; 0: không phải mã đã dịch (nếu là C do mã đã dịch gọi thì c vốn đã đúng); -1: là mã đã dịch nhưng không rõ lệnh nào.
// Cờ có thể đã là của chính lệnh gây lỗi, nếu lệnh đó vừa tính vừa ghi bộ nhớ.
static const Slot *context_slot(const Cpu *c, void *ucontext, const Block **block) {
    mcontext_t *m = &((ucontext_t *)ucontext)->uc_mcontext;
    u64 o = m->pc - (u64)space - (u64)rx;
    const Block *b; u32 n;
    if (o >= fixes() + FIXES) return NULL;
    if (m->regs[RCPU] != (u64)c) return NULL;
    if (o >= fixes()) o = fix_home(o);
    if (m->pc >= st_string[0][0] && m->pc < st_strings_end) o = m->regs[30] - 4 - (u64)space - (u64)rx; // trong REP MOVS, STOS: lệnh khách là nơi đã gọi vào đây
    if (!find_slot(o, &b, &n)) return NULL;
    *block = b;
    return (const Slot *)((const u8 *)b + b->slots) + n;
}
// Chỉ đọc. Không ghi thanh ghi, cờ, x87 hoặc ucontext.
bool jit_sample(const Cpu *c, void *ctx, u64 *rip, u64 *rsp);
bool jit_sample(const Cpu *c, void *ctx, u64 *rip, u64 *rsp) {
    const mcontext_t *m = &((ucontext_t *)ctx)->uc_mcontext;
    if (m->pc - (u64)space - (u64)rx >= fixes() + FIXES) return false;
    const Block *b;
    const Slot *s = context_slot(c, ctx, &b);
    if (!s) return false;
    *rip = s->nat == INLINE_SLOT ? m->regs[TA] : b->rip + (u64)(i64)s->guest;
    *rsp = m->regs[G(RSP)];
    return true;
}
int jit_sync(Cpu *c, void *ucontext) {
    mcontext_t *m = &((ucontext_t *)ucontext)->uc_mcontext;
    if (m->pc - (u64)space - (u64)rx >= fixes() + FIXES) return 0;
    const Block *b;
    const Slot *s = context_slot(c, ucontext, &b);
    if (!s) return -1;
    for (int g = 0; g < 16; g++) c->r[g] = m->regs[G(g)];
    c->pf = (u32)m->regs[RPF]; c->nzcv = (u32)m->regs[RNZ];
    c->host_sp = m->regs[RAS];
    u32 f = (u32)m->pstate & 0xf0000000u;
    switch (s->nat) {
    case N_ADD: case N_LOGIC: c->nzcv = f; break;
    case N_SUB: c->nzcv = f ^ FC; break;
    case N_FCMP: c->nzcv = f & FV ? FZ | FC : f & FZ ? FZ : f & FN ? FC : 0; c->pf = !(f & FV); break;
    }
    if (s->nat >= CPU_X15_OR32 && s->nat < CPU_X15_OR64 + 16) {
        u64 v = c->r[s->nat & 15];
        bool wide = s->nat >= CPU_X15_OR64;
        if (!wide) v = (u32)v;
        c->nzcv = !v ? FZ : (u32)(v >> (wide ? 32 : 0)) & FN;
        c->pf = (u8)v;
    }
    c->rip = s->nat == INLINE_SLOT ? m->regs[TA] : b->rip + (u64)(i64)s->guest;
    for (const u32 *q = (const u32 *)m->__reserved; q[0] && q[1]; q += q[1] / 4) // các bản ghi {số hiệu, cỡ}; FPSIMD là fpsr, fpcr, v0..v31
        if (q[0] == 0x46508001) { memcpy(c->x, q + 4 + 16 * 4, sizeof c->x); x87_slow(c); return 1; }
    return -1;
}
void jit_try(const char *how);
void jit_try(const char *how) { // để đo: đổi cách giữ thứ tự ngay lúc đang chạy rồi dịch lại tất cả. "none" là không giữ gì, chỉ để biết trần
    if (*how == '?') { // miếng mã đang ở trạng thái nào, và luồng nào chưa rời mã cũ
        jit_lock();
        if (ahead_on) cpu_ahead_report(stderr);
        fprintf(stderr, "mã dịch: kỷ nguyên %llu, %s chỗ ghi, %u miếng %zu KB:", (unsigned long long)atomic_load(&epoch), ep ? "còn" : "HẾT", nchunk, (size_t)chunk_size >> 10);
        for (u32 k = 0; k < nchunk; k++) fprintf(stderr, " %d", (int)chunk[k].state);
        fprintf(stderr, "\n");
        for (Jt *j = threads; j; j = j->next) if (atomic_load(&j->seen) < atomic_load(&epoch)) fprintf(stderr, "  luồng %u thấy %llu, trong API %u, ở ngoài %d, poll %u, dừng %u, rip %llx\n", ((Thread *)j->c)->id, (unsigned long long)atomic_load(&j->seen), atomic_load(&j->c->in_api), (int)atomic_load(&j->out), atomic_load(&j->c->poll), j->c->stop, (unsigned long long)j->c->rip);
        pthread_mutex_unlock(&mu); return;
    }
    jit_lock(); caching = false;
    if (!strncmp(how, "vecto=", 6)) vloose = how[6] == '1';
    else if (!strncmp(how, "l3=", 3)) rcpc3 = how[3] == '1' && can_rcpc3;
    else if (!strncmp(how, "goc=", 4)) direct = how[4] == '1';
    else if (!strncmp(how, "khoa=", 5)) lock_fast = how[5] == '1';
    else {
        tso = strcmp(how, "none");
        tso_mode = !rcpc || !strcmp(how, "dmb") ? TSO_DMB : !strcmp(how, "stlr") ? TSO_STLR : TSO_RCPC;
    }
    pthread_mutex_unlock(&mu); jit_flush();
}
void jit_map(FILE *f);
void jit_map(FILE *f) { // để đo: mỗi khối gồm chỗ thật, số byte, địa chỉ khách, rồi mã
    jit_lock();
    for (u32 h = 0; h < sizeof hash / sizeof *hash; h++) for (Block *b = atomic_load(&hash[h]); b; b = b->next) {
        const u64 n = b->size - (u32)sizeof(Block), row[3] = { (u64)(b + 1) + (u64)rx, n, b->rip }, main_[3] = { (u64)b->code - 8, b->nhot, b->rip };
        if (split) { fwrite(main_, sizeof main_, 1, f); fwrite(space + b->hot, 1, b->nhot, f); }
        fwrite(row, sizeof row, 1, f); fwrite(b + 1, 1, n, f);
    }
    pthread_mutex_unlock(&mu);
}
void jit_link(void) {}                                                  // việc nối khối nằm trong jit_block
void jit_flush(void) { // bỏ tất cả
    jit_lock();
    if (ep == (u32 *)chunk_at(open_chunk) && chunk[open_chunk].state == K_OPEN && !chunk_seq) { pthread_mutex_unlock(&mu); return; } // chưa dịch gì
    atomic_fetch_add(&gen, 1);
    for (int k = 0; k < HASH; k++) atomic_store_explicit(&hash[k], NULL, memory_order_relaxed);
    atomic_fetch_add(&cpu_ahead_wasted, ahead_pending);
    ahead_pending = 0;
    jit_note(JR_FLUSH); look_clear();
    memset(waiting, 0, HASH * sizeof *waiting); memset(page_head, 0, PAGES * sizeof *page_head);
    freelink = freenode = nlinks = nnodes = 0;
    if (opt_on(OPT_RAM_POOL)) {
        u64 bytes = caplinks * sizeof *links + capnodes * sizeof *nodes;
        free(links); links = NULL; caplinks = 0;
        free(nodes); nodes = NULL; capnodes = 0;
        ram_pool_update();
        if (bytes) opt_count(OPT_RAM_POOL, bytes);
    }
    if (links) nlinks = 1;
    if (nodes) nnodes = 1;
    if (ep) { chunk[open_chunk].state = K_FULL; count_used(open_chunk); }
    ep = NULL;
    atomic_fetch_add(&gen, 1);
    u64 e = retire();
    for (u32 k = 0; k < nchunk; k++) if (chunk[k].state == K_FULL) { chunk[k].state = K_LIMBO; chunk[k].epoch = e; chunk[k].live = 0; }
    pthread_mutex_unlock(&mu);
}
static bool touches(const Block *b, u64 lo_, u64 hi) {
    const Slot *s = (const Slot *)((const u8 *)b + b->slots);
    for (u32 k = 0; k < b->n; k++) { u64 a = b->rip + (u64)(i64)s[k].guest; if (a < hi && a + s[k].len > lo_) return true; }
    return false;
}
void jit_drop(u64 lo_, u64 bytes) { // mã khách ở [lo_, lo_ + bytes) vừa đổi hoặc mất: chỉ bỏ những khối đọc từ đó
    if (!page_head || !bytes) return;
    u64 hi = lo_ + bytes < lo_ ? ~0ull : lo_ + bytes, first = lo_ >> 12, last = (hi - 1) >> 12;
    bool any = false;
    jit_lock();
    if (marks_on && !wow_on && pe_mark_drop) {
        pe_mark_drop(first, last);
        lo_ = first << 12;
        hi = last == (~0ull >> 12) ? ~0ull : (last + 1) << 12;
    }
    memset(&frame_last, 0, sizeof frame_last); memset(&data_last, 0, sizeof data_last); memset(&fn_last, 0, sizeof fn_last); memset(calm_memo, 0, sizeof calm_memo); // module ở đó có thể vừa bị gỡ
    atomic_fetch_add(&gen, 1);
    for (u64 q = 0; q < PAGES && q <= last - first; q++) {
        u32 h = last - first >= PAGES ? (u32)q : (u32)(((first + q) ^ (first + q) >> 14) & (PAGES - 1));
        for (u32 k = page_head[h]; k; ) {
            Block *b = (Block *)word(nodes[k].block);
            if (nodes[k].page < first || nodes[k].page > last || !touches(b, lo_, hi)) { k = nodes[k].next; continue; }
            jit_note(JR_DROP); drop_block(b); any = true;
            k = page_head[h];                                               // danh sách vừa bị sửa
        }
    }
    atomic_fetch_add(&gen, 1);
    if (any) retire();
    pthread_mutex_unlock(&mu);
}
#endif
