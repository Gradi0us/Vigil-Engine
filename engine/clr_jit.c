// Dịch mã trong (Ins) của phương thức chạy nhiều sang lệnh ARM64.
//
// Ý chính: khung .NET, ngoại lệ và GC vẫn y như khi thông dịch, nên mã máy có thể trả quyền về vòng thông dịch ở bất kỳ Ins nào và được gọi
// lại ở bất kỳ "cửa vào" nào (đầu khối cơ bản, sau lời gọi, sau lệnh nhường). Lệnh lạ hay lỗi (con trỏ rỗng, quá mảng, chia 0) đều nhường:
// ghi các thanh ghi đang bẩn về khung rồi để vòng thông dịch chạy lại đúng Ins đó.
//
// Mỗi ô 8 byte của khung được dùng nhiều thì ở hẳn trong một thanh ghi suốt phương thức (chọn theo số lần dùng nhân độ sâu vòng lặp).
// Quanh lời gọi: ghi ra những ô bẩn còn sống, gọi xong nạp lại những ô còn sống. Nhờ vậy khung luôn đủ cho GC và cho khung gọi mình.
//   x19 fp, x20 Frame *, x21 ClrThread *; x22..x28, x5..x15 và v8..v31: ô của khung; x0..x4, x16, x17, v0..v7: tạm. x18 để yên cho hệ điều hành.
#include "clr.h"
#include "clr_ops.h"
#include <math.h>
#include <sys/mman.h>
#include <sys/syscall.h>
#include <unistd.h>

bool clr_jit_on, clr_jit_prof; u32 clr_jit_div = 1;
#ifndef __aarch64__
void clr_jit_init(void) {}
void clr_jit_count(Method *m, const Ins *ip, bool raw) { (void)m; (void)ip; (void)raw; }
void clr_jit_report(void) {}
void *clr_jit_entry(const Method *m, const Ins *ip) { (void)m; (void)ip; return NULL; }
u64 clr_jit_go(ClrThread *t, Frame *fr, u8 *fp, void *code) { (void)t; (void)fr; (void)fp; (void)code; return 0; }
bool clr_jit_compile(Method *m) { (void)m; return false; }
#else

enum { NG = 18, NF = 24, SPACE = 64 << 20 };
static const u8 greg[NG] = { 22, 23, 24, 25, 26, 27, 28, 9, 10, 11, 12, 13, 14, 15, 5, 6, 7, 8 };
enum { FP = 19, FR = 20, TH = 21, ZR = 31, NRET = offsetof(Frame, nret), FRS = sizeof(Frame) };
static u8 *space; static i64 rx; static u32 *ep, *ep_end; // rx: địa chỉ chạy trừ địa chỉ ghi
static u32 *st_raw, *st_go, *st_enter, *st_ret, *st_retv;  // đoạn dùng chung
static bool loud;

// ---- phát lệnh ----
static inline void w(u32 x) { if (ep < ep_end) *ep = x; ep++; }
static inline void r3(u32 op, int d, int n, int m) { w(op | (u32)m << 16 | (u32)n << 5 | (u32)d); }
#define SF(z) ((z) == 8 ? 0x80000000u : 0)
enum { EQ, NE, CS, CC, MI, PL, VS, VC, HI, LS, GE, LT, GT, LE };
typedef struct { u32 *site; u64 v; u8 k; } Lit; static Lit *lit; static u32 nlit, clit;
static void lit_ref(int k, int r, u64 v) { if (nlit == clit) { clit = clit * 2 + 64; lit = realloc(lit, clit * sizeof *lit); } lit[nlit++] = (Lit){ ep, v, (u8)k }; w((k == 0 ? 0x58000000u : k == 1 ? 0x5c000000u : 0x1c000000u) | (u32)r); } // 0: x, 1: d, 2: s
static void mov(int z, int d, int n) { if (d != n || z == 4) r3(0x2a0003e0 | SF(z), d, 0, n); }
static void movi(int d, u64 v) {
    int nz = 0, nf = 0; for (int i = 0; i < 4; i++) { const u16 h = (u16)(v >> 16 * i); nz += h != 0; nf += h != 0xffff; }
    if (v <= 0xffffffff && (u32)~v <= 0xffff) { w(0x12800000 | (u32)(u16)~v << 5 | (u32)d); return; } // movn w
    if (nf < nz && nf <= 2) { bool f = true; for (int i = 0; i < 4; i++) { const u16 h = (u16)(v >> 16 * i); if (h == 0xffff && !(f && i == 3)) continue; w((f ? 0x92800000u : 0xf2800000u) | (u32)i << 21 | (u32)(f ? (u16)~h : h) << 5 | (u32)d); f = false; } return; }
    if (nz > 2) { lit_ref(0, d, v); return; }
    bool f = true; for (int i = 0; i < 4; i++) { const u16 h = (u16)(v >> 16 * i); if (!h && !(f && i == 3)) continue; w((f ? 0xd2800000u : 0xf2800000u) | (u32)i << 21 | (u32)h << 5 | (u32)d); f = false; }
}
static void movp(int d, const void *p) { movi(d, (u64)p); }
static void addi(int z, int d, int n, i64 v) { // qua x16 khi hằng quá lớn; n khác 16
    const bool neg = v < 0; const u64 u = neg ? 0 - (u64)v : (u64)v; const u32 op = (neg ? 0x51000000u : 0x11000000u) | SF(z);
    if (u < 4096) w(op | (u32)u << 10 | (u32)n << 5 | (u32)d);
    else if (u < 1 << 24) { int s = n; w(op | 1u << 22 | (u32)(u >> 12) << 10 | (u32)s << 5 | (u32)d); if (u & 4095) w(op | (u32)(u & 4095) << 10 | (u32)d << 5 | (u32)d); }
    else { movi(16, z == 8 ? (u64)v : (u32)v); r3(0x0b000000 | SF(z), d, n, 16); }
}
static bool bitmask(u64 v, int z, u32 *enc) {
    if (z != 8) v = (u32)v | v << 32;
    if (!v || !~v) return false;
    int size = 64; while (size > 2) { const int h = size / 2; const u64 m = (1ull << h) - 1; if ((v & m) != (v >> h & m)) break; size = h; }
    const u64 m = size == 64 ? ~0ull : (1ull << size) - 1; v &= m;
    const int ones = __builtin_popcountll(v); int at = v & 1 ? 64 - __builtin_clzll(~v & m) : __builtin_ctzll(v); at %= size;
    const u64 r = at ? (v >> at | v << (size - at)) & m : v; if (r != (1ull << ones) - 1) return false;
    *enc = (u32)(size == 64) << 22 | (u32)((size - at) % size) << 16 | (u32)((-(size << 1) & 0x3f) | (ones - 1)) << 10; return true;
}
static void cmpi(int z, int n, i64 v) {
    const bool neg = v < 0; const u64 u = neg ? 0 - (u64)v : (u64)v; const u32 op = (neg ? 0x3100001fu : 0x7100001fu) | SF(z);
    if (u < 4096) w(op | (u32)u << 10 | (u32)n << 5); else if (u < 1 << 24 && !(u & 4095)) w(op | 1u << 22 | (u32)(u >> 12) << 10 | (u32)n << 5);
    else { movi(16, z == 8 ? (u64)v : (u32)v); r3(0x6b00001f | SF(z), 0, n, 16); }
}
static void shi(int z, int kind, int d, int n, int c) { // 0 trái, 1 phải không dấu, 2 phải có dấu
    const int b = z * 8; const u32 op = (kind == 2 ? 0x13000000u : 0x53000000u) | (z == 8 ? 0x80400000u : 0);
    if (kind == 0) w(op | (u32)((b - c) & (b - 1)) << 16 | (u32)(b - 1 - c) << 10 | (u32)n << 5 | (u32)d); else w(op | (u32)c << 16 | (u32)(b - 1) << 10 | (u32)n << 5 | (u32)d);
}
static void cset(int d, int c) { w(0x1a9f07e0 | (u32)(c ^ 1) << 12 | (u32)d); }
// đọc ghi: k 0: x, 1: d, 2: w, 3: s, 4: sb->w, 5: b, 6: sh->w, 7: h, 8: q
static const struct { u32 ld, st; u8 sh; } MK[] = { { 0xf9400000, 0xf9000000, 3 }, { 0xfd400000, 0xfd000000, 3 }, { 0xb9400000, 0xb9000000, 2 }, { 0xbd400000, 0xbd000000, 2 }, { 0x39c00000, 0x39000000, 0 }, { 0x39400000, 0x39000000, 0 }, { 0x79c00000, 0x79000000, 1 }, { 0x79400000, 0x79000000, 1 }, { 0x3dc00000, 0x3d800000, 4 } };
static void mem(int k, bool ld, int r, int n, i64 off) {
    const u32 op = ld ? MK[k].ld : MK[k].st; const int sh = MK[k].sh;
    if (off >= 0 && !(off & ((1 << sh) - 1)) && off >> sh < 4096) w(op | (u32)(off >> sh) << 10 | (u32)n << 5 | (u32)r);
    else if (off >= -256 && off < 256) w((op & ~0x01000000u) | ((u32)off & 0x1ff) << 12 | (u32)n << 5 | (u32)r);
    else { movi(17, (u64)off); w((op & ~0x01000000u) | 0x00200800u | 3u << 13 | 17u << 16 | (u32)n << 5 | (u32)r); }
}
static void memx(int k, bool ld, int r, int n, int idx, bool sx) { // [n, w idx mở rộng, lsl sh]
    w(((ld ? MK[k].ld : MK[k].st) & ~0x01000000u) | 0x00200800u | (sx ? 6u : 2u) << 13 | (MK[k].sh ? 1u << 12 : 0) | (u32)idx << 16 | (u32)n << 5 | (u32)r); }
static void set_at(u32 *s, const u32 *to) {
    if (s >= ep_end) return;
    const i64 d = to - s; u32 x = *s;
    if ((x & 0x7c000000) == 0x14000000) x = (x & 0xfc000000) | ((u32)d & 0x3ffffff);
    else x = (x & ~(0x7ffffu << 5)) | ((u32)d & 0x7ffff) << 5;
    *s = x;
}
static void b_to(const u32 *to) { u32 *s = ep; w(0x14000000); set_at(s, to); }
static void bl_to(const u32 *to) { u32 *s = ep; w(0x94000000); set_at(s, to); }
static u32 *bc(int c) { u32 *s = ep; w(0x54000000 | (u32)c); return s; }
static u32 *cb(int z, bool nz, int r) { u32 *s = ep; w((nz ? 0x35000000u : 0x34000000u) | SF(z) | (u32)r); return s; }
static u32 *jmp(void) { u32 *s = ep; w(0x14000000); return s; }
#define here(s) set_at(s, ep)

// ---- trạng thái khi dịch một phương thức ----
enum { AR = 1, AW = 2, AG = 4, AF = 8, APART = 16 };     // đọc, ghi, thích thanh ghi thường, thích thanh ghi thực
typedef struct { i32 off; u32 n; u8 k; } Acc;             // n: số byte khi là dải (0: một ô)
enum { X_NONE, X_YIELD, X_CCALL, X_CALL, X_END };         // sau lệnh: thanh ghi còn nguyên; đã nhường; đã gọi C; đã gọi .NET; không chạy tiếp
typedef struct { Acc a[6]; u8 n, x; bool all; } Scan;
enum { C_RAW, C_ALLOC, C_PARK, C_ADJ, C_FIND, C_ISINST };
enum { VMAX = 256 }; // khối tới cỡ này thì chép ngay trong mã, lớn hơn thì gọi hàm C
typedef struct { u32 *site, *back; u32 k; u8 what; i32 r; u64 dirty; } Cold;
static Method *M; static const Ins *I; static u16 *opc; static u32 N; static u8 *gf; static i8 *greg_of; static u32 ngr; // gf: 1 không cho vào thanh ghi, 2 ghi 4 byte là ghi một phần
static i32 gran_of[NG + NF]; static u64 *lv, *dr0, exc_live, cur_dirty; static u32 *lab; static u32 cur_k;
static Cold *cold; static u32 ncold, ccold; typedef struct { u32 *site; u32 to; } Fw; static Fw *fw; static u32 nfw, cfw;
static u32 *fc, nfc; // các FINCALL của phương thức
static u32 nop_of(u32 h) { static u32 *map; static u32 lo, n; if (!map) { u32 hi = 0; lo = ~0u; for (int i = 0; i < OP_COUNT; i++) { if ((i32)op_table[i] < (i32)lo || lo == ~0u) lo = op_table[i]; } for (int i = 0; i < OP_COUNT; i++) if (op_table[i] - lo > hi) hi = op_table[i] - lo; n = hi + 1; map = malloc(n * 4); memset(map, 0xff, n * 4); for (int i = OP_COUNT; i--;) map[op_table[i] - lo] = (u32)i; } return h - lo < n ? map[h - lo] : ~0u; }

static bool is_md(const Method *m) { return m->wrap >= 10 && m->wrap <= 12 && m->cls->kind == K_MDARRAY && m->cls->rank <= 4 && m->cls->rank >= 1 && !(m->cls->elem->st == S_VT && (m->cls->elem->vsize > VMAX || !m->cls->elem->vsize)) && m->cls->elem->st != S_IP && !(m->wrap == 11 && m->cls->elem->st == S_REF); }
#define ACC(o, kk) s->a[s->n++] = (Acc){ (o), 0, (kk) }
#define RNG(o, nn, kk) s->a[s->n++] = (Acc){ (o), (nn), (kk) }
static void scan(const Ins *q, u32 op, Scan *s) {
    s->n = 0; s->x = X_NONE; s->all = false; const i32 d = q->d, a = q->a, b = q->b;
    if ((op >= OP_ADD4 && op <= OP_SHRU4) || (op >= OP_ADD8 && op <= OP_SHRU8) || (op >= OP_ADDO4 && op <= OP_MULOU8) || (op >= OP_CEQ4 && op <= OP_CGEU8) || op == OP_MIN4 || op == OP_MAX4) { ACC(a, AR | AG); ACC(b, AR | AG); ACC(d, AW | AG); return; }
    if ((op >= OP_ADD4I && op <= OP_SHRU4I) || (op >= OP_ADD8I && op <= OP_SHRU8I) || (op >= OP_NEG4 && op <= OP_NOT8) || (op >= OP_CEQ4I && op <= OP_CGEU8I)) { ACC(a, AR | AG); ACC(d, AW | AG); return; }
    if ((op >= OP_ADDF && op <= OP_REMF) || (op >= OP_ADDD && op <= OP_REMD)) { ACC(a, AR | AF); ACC(b, AR | AF); ACC(d, AW | AF); if (op == OP_REMF || op == OP_REMD) s->x = X_CCALL; return; }
    if (op >= OP_CEQF && op <= OP_CGEUD) { ACC(a, AR | AF); ACC(b, AR | AF); ACC(d, AW | AG); return; }
    if ((op >= OP_BEQ4 && op <= OP_BGEU8)) { ACC(a, AR | AG); ACC(b, AR | AG); return; }
    if ((op >= OP_BEQ4I && op <= OP_BGEU8I) || (op >= OP_BT4 && op <= OP_BF8) || op == OP_SWITCH || op == OP_NULLCK) { ACC(a, AR | AG); return; }
    if (op >= OP_BEQF && op <= OP_BGEUD) { ACC(a, AR | AF); ACC(b, AR | AF); return; }
    if ((op >= OP_I4F && op <= OP_U8D)) { ACC(a, AR | AG); ACC(d, AW | AF); return; }
    if (op == OP_FD || op == OP_DF || op == OP_NEGF || op == OP_NEGD || op == OP_CKFIN || op == OP_SQRTD || op == OP_ABSD || op == OP_ABSF || op == OP_FLOORD || op == OP_CEILD) { ACC(a, AR | AF); ACC(d, AW | AF); return; }
    if ((op >= OP_LD_I1 && op <= OP_LD8) || op == OP_LDFLDA || op == OP_LDLEN || op == OP_STRLEN) { ACC(a, AR | AG); ACC(d, op == OP_LD4 || op == OP_LD8 ? AW : AW | AG); return; }
    if (op >= OP_LDE_I1 && op <= OP_LDE8) { ACC(a, AR | AG); ACC(b, AR | AG); ACC(d, op == OP_LDE4 || op == OP_LDE8 ? AW : AW | AG); return; }
    if ((op >= OP_ST1 && op <= OP_ST8) || op == OP_STREF) { ACC(a, AR | AG); ACC(b, op == OP_ST4 || op == OP_ST8 ? AR : AR | AG); return; }
    if ((op >= OP_STE1 && op <= OP_STE8) || op == OP_STEREF) { ACC(d, AR | AG); ACC(a, AR | AG); ACC(b, op == OP_STE4 || op == OP_STE8 ? AR : AR | AG); return; }
    switch (op) {
    case OP_PXCK: ACC(0, AR | AG); return;
    case OP_DCINIT: return;
    case OP_NOP: case OP_BR: case OP_FENCE: case OP_HOT: case OP_ABORTCK: return;
    case OP_CINIT: return;
    case OP_MOV_I1: case OP_MOV_U1: case OP_MOV_I2: case OP_MOV_U2: case OP_SX48: case OP_ZX48: ACC(a, AR | AG); ACC(d, AW | AG); return;
    case OP_IDX8: ACC(a, AR | AG); ACC(d, AW | AG); return;
    case OP_MOV4: case OP_MOV8: ACC(a, AR); ACC(d, AW); return;
    case OP_LDC4: case OP_LDC8: case OP_ZERO8: ACC(d, AW); return;
    case OP_PUT1: case OP_PUT2: ACC(a, AR | AG); ACC(d, AR | AW | AG | APART); return;
    case OP_LEA: ACC(d, AW | AG); return;
    case OP_MOV16: RNG(a, 16, AR); RNG(d, 16, AW); return;
    case OP_MOVV: RNG(a, (u32)b, AR); RNG(d, (u32)b, AW); if ((u32)b > VMAX) s->x = X_CCALL; return;
    case OP_ZERO: RNG(d, (u32)b, AW); if ((u32)b > VMAX) s->x = X_CCALL; return;
    case OP_MADDD: case OP_MADDF: ACC(a, AR | AF); ACC(b, AR | AF); ACC((i32)q->i, AR | AF); ACC(d, AW | AF); return;
    case OP_DI4: case OP_DI8: case OP_DU4: case OP_FI4: ACC(a, AR | AF); ACC(d, AW | AG); return;
    case OP_DU8: ACC(a, AR | AF); ACC(d, AW | AG); return;
    case OP_CONVO: ACC(a, AR); ACC(d, AW | AG); if (!((q->b & 0xff) == ET_I4 && q->b >> 9 == 1 && !(q->b >> 8 & 1)) && !((q->b & 0xff) == ET_I8 && q->b >> 9 == 0)) s->x = X_CCALL; return;
    case OP_LD16: ACC(a, AR | AG); RNG(d, 16, AW); return;
    case OP_LDV: ACC(a, AR | AG); RNG(d, (u32)q->u, AW); if (q->u > VMAX) s->x = X_CCALL; return;
    case OP_ST16: ACC(a, AR | AG); RNG(b, 16, AR); return;
    case OP_STV: ACC(a, AR | AG); RNG(b, (u32)q->u, AR); if (q->u > VMAX) s->x = X_CCALL; return;
    case OP_LDS_I1: case OP_LDS_U1: case OP_LDS_I2: case OP_LDS_U2: ACC(d, AW | AG); return;
    case OP_LDS4: case OP_LDS8: ACC(d, AW); return;
    case OP_LDSV: RNG(d, (u32)b, AW); if ((u32)b > VMAX) s->x = X_CCALL; return;
    case OP_LDIP: ACC(a, AR | AG); ACC(d, AW | AG); return; case OP_LDSIP: ACC(d, AW | AG); return; case OP_LDEIP: ACC(a, AR | AG); ACC(b, AR | AG); ACC(d, AW | AG); return;
    case OP_STS1: case OP_STS2: ACC(a, AR | AG); return;
    case OP_STS4: case OP_STS8: ACC(a, AR); return;
    case OP_STSV: RNG(a, (u32)b, AR); if ((u32)b > VMAX) s->x = X_CCALL; return;
    case OP_LDEV: ACC(a, AR | AG); ACC(b, AR | AG); RNG(d, (u32)q->u, AW); if (q->u > VMAX) s->x = X_CCALL; return;
    case OP_STEV: ACC(d, AR | AG); ACC(a, AR | AG); RNG(b, (u32)q->u, AR); if (q->u > VMAX) s->x = X_CCALL; return;
    case OP_LDELEMA: case OP_LDELEMAC: case OP_STRCH: ACC(a, AR | AG); ACC(b, AR | AG); ACC(d, AW | AG); return;
    case OP_TLSADDR: ACC(d, AW | AG); s->x = X_CCALL; return;
    case OP_CALL: case OP_CALLN: case OP_CALLV: case OP_CALLC: case OP_DLGINV: case OP_CALLIC: case OP_CALLPTR: case OP_NEWOBJ: {
        Method *m = op == OP_CALLC ? ((CallCache *)q->p)->decl : q->p; mth_sig(m);
        if (op == OP_CALL && is_md(m)) { ACC(a, AR | AG); for (int i = 0; i < m->cls->rank; i++) ACC(a + 8 + 8 * i, AR | AG); if (m->wrap == 11) { if (m->cls->rank > 3) { s->all = true; s->x = X_YIELD; return; } if (m->cls->elem->st == S_VT) RNG(a + 8 + 8 * m->cls->rank, m->cls->elem->vsize, AR); else ACC(a + 8 + 8 * m->cls->rank, AR); } else if (m->wrap == 10 && m->cls->elem->st == S_VT) RNG(d, m->cls->elem->vsize, AW); else ACC(d, m->wrap == 12 ? AW | AG : AW); return; }
        // CALLV của phương thức abstract hay generic: chữ ký đã thay kiểu nên cỡ tham số đúng
        if (op == OP_NEWOBJ) { if (m->argsize > 8) RNG(a + 8, m->argsize - 8, AR); s->a[s->n++] = (Acc){ d, 0, AW }; }
        else { if (m->argsize) RNG(a, m->argsize, AR); if (op == OP_CALLPTR) ACC(b, AR | AG); if (m->ret->st != S_VOID) { if (m->rsize == 8) ACC(d, AW); else RNG(d, m->rsize, AW); } }
        s->x = op == OP_CALLIC ? X_CCALL : op == OP_CALLPTR && m->is_pinvoke ? X_YIELD : X_CALL; return; }
    case OP_NEWALLOC: ACC(d, AW | AG); return;
    case OP_NEWARR: ACC(a, AR | AG); ACC(d, AW | AG); s->x = X_CCALL; return;
    case OP_NEWDLG: ACC(a, AR | AG); ACC(b, AR | AG); ACC(d, AW | AG); s->x = X_CCALL; return;
    case OP_BOX: RNG(a, ((Class *)q->p)->vsize, AR); ACC(d, AW | AG); s->x = X_CCALL; return;
    case OP_UNBOX: case OP_CAST: case OP_ISINST: case OP_GETTYPE: ACC(a, AR | AG); ACC(d, AW | AG); return;
    case OP_LDFTNV: ACC(a, AR); ACC(d, AW); s->x = X_CCALL; return;
    case OP_UNBOXN: ACC(a, AR); RNG(d, (((Class *)q->p)->vsize + 7) & ~7u, AW); s->x = X_CCALL; return;
    case OP_SYNCENTER: case OP_SYNCEXIT: if (((Method *)q->p)->hasthis) ACC(0, AR); s->x = X_CCALL; return;
    case OP_ZEROM: ACC(a, AR | AG); if ((u32)b > VMAX) s->x = X_CCALL; return;
    case OP_CPBLK: case OP_INITBLK: ACC(a, AR); ACC(b, AR); ACC(d, AR); s->x = X_CCALL; return;
    case OP_LOCALLOC: ACC(a, AR); ACC(d, AW); s->x = X_CCALL; return;
    case OP_THROW: case OP_RETHROW: ACC(a, AR); s->x = X_END; return;
    case OP_ENDFIN: case OP_ENDFILTER: ACC(a, AR); s->x = X_END; return;
    case OP_FINCALL: ACC(a, AW); return;
    case OP_RET: s->x = X_END; return;
    case OP_TAIL: s->all = true; s->x = X_END; return;
    case OP_RET8: ACC(a, AR); s->x = X_END; return;
    case OP_RETV: RNG(a, (u32)b, AR); s->x = X_END; return;
    case OP_XADD4: case OP_XADD8: case OP_XCHG4: case OP_XCHG8: ACC(a, AR | AG); ACC(b, AR | AG); ACC(d, AW | AG); return;
    case OP_CMPXCHG4: case OP_CMPXCHG8: ACC(a, AR | AG); ACC(b, AR | AG); ACC((i32)q->i, AR | AG); ACC(d, AW | AG); return;
    default: s->all = true; s->x = X_YIELD; return; // không rõ đọc ghi gì: coi như đọc hết
    }
}
#define w4 clr_writes4
#define EACH(ac, g) for (i32 g = (ac)->off >> 3; g <= ((ac)->off + (i32)((ac)->n ? (ac)->n : 1) - 1) >> 3; g++)
static inline u64 bit_of(i32 g) { const int r = greg_of[g]; return r < 0 ? 0 : 1ull << r; }
static inline bool partial(const Acc *ac, u32 op, i32 g) { return (ac->k & APART) || (!ac->n && (gf[g] & 2) && w4(op)); }

// ---- ô của khung ----
static inline int reg_of(i32 off) { return greg_of[off >> 3]; }
static int useg(int z, i32 off, int tmp) { const int r = reg_of(off); if (r < 0) { mem(z == 8 ? 0 : 2, true, tmp, FP, off); return tmp; } if (r < NG) return greg[r]; w((z == 8 ? 0x9e660000u : 0x1e260000u) | (u32)(r - NG + 8) << 5 | (u32)tmp); return tmp; }
static int usef(int z, i32 off, int tmp) { const int r = reg_of(off); if (r < 0) { mem(z == 8 ? 1 : 3, true, tmp, FP, off); return tmp; } if (r >= NG) return r - NG + 8; w((z == 8 ? 0x9e670000u : 0x1e270000u) | (u32)greg[r] << 5 | (u32)tmp); return tmp; }
static bool part4(i32 off) { return gf[off >> 3] & 2; }
static int defg(int z, i32 off, int tmp) { const int r = reg_of(off); return r >= 0 && r < NG && !(z == 4 && part4(off)) ? greg[r] : tmp; }
static int deff(int z, i32 off, int tmp) { const int r = reg_of(off); return r >= NG && !(z == 4 && part4(off)) ? r - NG + 8 : tmp; }
static void fing(int z, i32 off, int r0) { // giá trị đã ở r0
    const int r = reg_of(off); if (r < 0) { mem(z == 8 ? 0 : 2, false, r0, FP, off); return; }
    cur_dirty |= 1ull << r; const bool p = z == 4 && part4(off);
    if (r < NG) { if (p) w(0xb3407c00 | (u32)r0 << 5 | greg[r]); else if (greg[r] != r0) mov(z, greg[r], r0); } // bfi x, x, 0, 32
    else if (p) w(0x4e041c00 | (u32)r0 << 5 | (u32)(r - NG + 8)); // ins v.s[0], w
    else w((z == 8 ? 0x9e670000u : 0x1e270000u) | (u32)r0 << 5 | (u32)(r - NG + 8));
}
static void finf(int z, i32 off, int f0) {
    const int r = reg_of(off); if (r < 0) { mem(z == 8 ? 1 : 3, false, f0, FP, off); return; }
    cur_dirty |= 1ull << r; const bool p = z == 4 && part4(off);
    if (r >= NG) { const int q = r - NG + 8; if (p) w(0x6e040400 | (u32)f0 << 5 | (u32)q); else if (q != f0) w((z == 8 ? 0x1e604000u : 0x1e204000u) | (u32)f0 << 5 | (u32)q); } // ins v.s[0], v.s[0]
    else if (p) { w(0x1e260000u | (u32)f0 << 5 | 17); w(0xb3407c00 | 17u << 5 | greg[r]); }
    else w((z == 8 ? 0x9e660000u : 0x1e260000u) | (u32)f0 << 5 | greg[r]);
}
static void copy(int z, i32 d, i32 a) { // ô -> ô
    const int rd = reg_of(d), ra = reg_of(a); if (d == a) return;
    if (rd >= NG || (rd < 0 && ra >= NG)) { const int t = deff(z, d, 0), s = usef(z, a, t); finf(z, d, s); }
    else { const int t = defg(z, d, 0), s = useg(z, a, t); fing(z, d, s); }
}
static void xfer(bool ld, u64 mask) { // nạp hay cất các thanh ghi trong mask, ghép cặp ô liền nhau
    int l[NG + NF], n = 0; for (u64 q = mask; q; q &= q - 1) { const int r = __builtin_ctzll(q); int i = n++; while (i && gran_of[l[i - 1]] > gran_of[r]) { l[i] = l[i - 1]; i--; } l[i] = r; }
    for (int i = 0; i < n; i++) {
        const int r = l[i], f = r >= NG, a = f ? r - NG + 8 : greg[r]; const i32 g = gran_of[r];
        if (i + 1 < n && gran_of[l[i + 1]] == g + 1 && (l[i + 1] >= NG) == f && g < 64) { const int r2 = l[i + 1], c = f ? r2 - NG + 8 : greg[r2]; w((f ? 0x6d000000u : 0xa9000000u) | (ld ? 1u << 22 : 0) | (u32)g << 15 | (u32)c << 10 | (u32)FP << 5 | (u32)a); i++; }
        else mem(f, ld, a, FP, g * 8);
    }
}
static void sync_all(void) { xfer(false, cur_dirty); cur_dirty = 0; }
static void add_cold(u32 *site, int what, i32 r) { if (ncold == ccold) { ccold = ccold * 2 + 64; cold = realloc(cold, ccold * sizeof *cold); } cold[ncold++] = (Cold){ site, ep, cur_k, (u8)what, r, cur_dirty }; }
static void raw(u32 *site) { add_cold(site, C_RAW, 0); }
static void yield_to(u32 *stub, u32 k) { movp(0, &I[k]); b_to(stub); }
static void jump_to(u32 *site, u32 k) { if (nfw == cfw) { cfw = cfw * 2 + 64; fw = realloc(fw, cfw * sizeof *fw); } fw[nfw++] = (Fw){ site, k }; }
static void save_ip(u32 k) { movp(16, &I[k]); mem(0, false, 16, FR, offsetof(Frame, ip)); }
static void ccall(const void *f) { movp(16, f); w(0xd63f0000 | 16u << 5); }
static void rawptr(int x) { shi(8, 1, 3, x, 16); raw(cb(8, false, 3)); } // con trỏ rỗng hay nằm trong 64 KB đầu (p[2].b với p rỗng): nhường để ném NullReferenceException, như BASE của vòng thông dịch
static void lda(int d, i32 off) { addi(8, d, FP, off); }

// ---- hàm C phụ ----
static void h_newarr(ClrThread *t, Class *c, i64 n, u8 *d) { *(ALIAS(Object *) *)d = (Object *)arr_new(t, c, n); }
static void h_box(ClrThread *t, Class *c, u8 *a, u8 *d) { *(ALIAS(Object *) *)d = obj_box(t, c, a); }
static void h_newdlg(ClrThread *t, Class *c, Object *o, Method *m, u8 *d) { extern void dlg_null(ClrThread *, Class *, Method *); if (!o) dlg_null(t, c, m); if (unlikely(m->flags & M_ABSTRACT)) m = vt_find(o->cls, m); *(ALIAS(Object *) *)d = dlg_new(t, c, o, m); }
static void h_convo(ClrThread *t, u64 v, int code, u8 *d) { extern u64 conv_ovf(ClrThread *, u64, int); *(ALIAS(u64) *)d = conv_ovf(t, v, code); }
static void h_tls(ClrThread *t, Field *f, u8 *d) { *(ALIAS(void *) *)d = static_addr(t, f); }
extern void jx_unboxn(ClrThread *, Class *, Object *, u8 *), jx_ldftnv(ClrThread *, Method *, Object *, u8 *), jx_sync(ClrThread *, Method *, u8 *, int), jx_localloc(ClrThread *, Frame *, u64, u8 *), jx_cpblk(ClrThread *, u8 *, const u8 *, u32), jx_initblk(ClrThread *, u8 *, u8, u32); // clr_exec.c
extern u64 jx_icall(ClrThread *, Method *, u8 *); extern Method *jx_find(ClrThread *, void *, Object *); extern int jx_isinst(CastCache *, Class *);
extern void gc_park_now(ClrThread *t); extern _Noreturn void overflow(ClrThread *t);

// ---- từng lệnh ----
#define TOFF(f) offsetof(ClrThread, f)
static void to_enter(i32 a) { lda(1, a); bl_to(st_enter); } // x0: Method *. Args đã nằm trong khung, fr->ip đã đặt
static void elem_addr_check(int arr, int idx) { raw(cb(8, false, arr)); mem(2, true, 3, arr, offsetof(Array, len)); r3(0x6b00001f, 0, idx, 3); raw(bc(CS)); }
static bool qok(i64 o) { return o >= 0 && (!(o & 15) || o < 256) && o < 32768; }
static void copy_out(int base, i64 off, i32 slot, u32 n, bool to_slot) { // khung <-> bộ nhớ, đúng n byte. base không phải x2, x17
    u32 i = 0;
    for (; i + 8 <= n; i += 8) { const i32 so = slot + (i32)i; if (i + 16 <= n && reg_of(so) < 0 && reg_of(so + 8) < 0 && qok(off + i) && qok(so)) { mem(8, true, 0, to_slot ? base : FP, to_slot ? off + i : so); mem(8, false, 0, to_slot ? FP : base, to_slot ? so : off + i); i += 8; continue; } const int r = reg_of(so); if (to_slot) { if (r >= NG) { const int f = r - NG + 8; mem(1, true, f, base, off + i); finf(8, slot + (i32)i, f); } else { const int g = defg(8, slot + (i32)i, 2); mem(0, true, g, base, off + i); fing(8, slot + (i32)i, g); } } else if (r >= NG) mem(1, false, r - NG + 8, base, off + i); else mem(0, false, useg(8, slot + (i32)i, 2), base, off + i); }
    for (; i < n;) { const u32 q = n - i >= 4 ? 4 : n - i >= 2 ? 2 : 1; const int k = q == 4 ? 2 : q == 2 ? 7 : 5; if (to_slot) { mem(k, true, 2, base, off + i); mem(k, false, 2, FP, slot + (i32)i); } else { mem(k, true, 2, FP, slot + (i32)i); mem(k, false, 2, base, off + i); } i += q; }
}
static void slots_copy(i32 d, i32 a, u32 n) { // hai dải trong khung; có thể chồng nhau
    if (d == a) return;
    u32 i = 0; const u32 q8 = n / 8 * 8;
    if (d > a && d < a + (i32)n) { if (n & 7) { lda(1, a); copy_out(1, q8, d + (i32)q8, n - q8, true); } for (u32 k = q8; k; k -= 8) { copy(8, d + (i32)k - 8, a + (i32)k - 8); } return; } // chép từ cuối
    else for (; i < q8; i += 8) { const i32 x = a + (i32)i, y = d + (i32)i; if (i + 16 <= q8 && reg_of(x) < 0 && reg_of(x + 8) < 0 && reg_of(y) < 0 && reg_of(y + 8) < 0 && qok(x) && qok(y)) { mem(8, true, 0, FP, x); mem(8, false, 0, FP, y); i += 8; } else copy(8, y, x); }
    if (n & 7) { lda(1, a); copy_out(1, q8, d + (i32)q8, n - q8, true); }
}
static const u8 F_COND[10] = { EQ, NE, MI, LS, GT, GE, LT, LE, HI, PL }, I_COND[10] = { EQ, NE, LT, LE, GT, GE, CC, LS, HI, CS };
static int cmp_op(const Ins *q, u32 rel) { // rel: khoảng cách từ CEQ4 hay BEQ4 trong bảng họ (10 lệnh mỗi họ). trả về điều kiện
    const u32 fam = rel / 10, c = rel % 10;
    if (fam < 2) { const int z = fam ? 8 : 4, x = useg(z, q->a, 0), y = useg(z, q->b, 1); r3(0x6b00001f | SF(z), 0, x, y); return I_COND[c]; }
    if (fam < 4) { const int z = fam == 3 ? 8 : 4; cmpi(z, useg(z, q->a, 0), q->b); return I_COND[c]; }
    const int z = fam == 5 ? 8 : 4, x = usef(z, q->a, 0), y = usef(z, q->b, 1); w((z == 8 ? 0x1e602000u : 0x1e202000u) | (u32)y << 16 | (u32)x << 5); return F_COND[c];
}
static void logic(int z, int k, int d, int n, i64 v) { // k: 0 and, 1 orr, 2 eor
    u32 e; if (z == 4) v = (i64)(u32)v; if (bitmask((u64)v, z, &e)) { w(0x12000000 | SF(z) | (u32)k << 29 | e | (u32)n << 5 | (u32)d); return; }
    movi(16, (u64)v); r3((k == 0 ? 0x0a000000u : k == 1 ? 0x2a000000u : 0x4a000000u) | SF(z), d, n, 16);
}
static void alloc(Class *c, int d) { // d: thanh ghi nhận đối tượng (khác x1..x4, x16)
    const i64 cu = (i64)TOFF(cache) + c->sc * (i64)sizeof(Cache) + (i64)offsetof(Cache, cur), en = cu + (i64)(offsetof(Cache, end) - offsetof(Cache, cur));
    if (c->sc == 0xff || c->has_final) { u32 *s = jmp(); add_cold(s, C_ALLOC, d); return; }
    movi(4, 1); mem(2, false, 4, TH, TOFF(in_alloc)); mem(0, true, 1, TH, cu); mem(0, true, 2, TH, en); r3(0xeb00001f, 0, 1, 2); u32 *s = bc(CS);
    movp(3, c); addi(8, 2, 1, gc_scsize[c->sc]); mem(0, false, 2, TH, cu); mem(0, false, 3, 1, 0); mem(2, false, ZR, TH, TOFF(in_alloc));
    mem(2, true, 3, TH, TOFF(park_req)); mov(8, d, 1); u32 *p = cb(4, true, 3); add_cold(s, C_ALLOC, d); add_cold(p, C_PARK, d);
}
static void emit_one(u32 k, const Scan *sc) {
    const Ins *q = &I[k]; const u32 op = opc[k]; const i32 d = q->d, a = q->a, b = q->b;
    if (sc->x == X_YIELD) { sync_all(); yield_to(st_raw, k); return; }
    if ((op >= OP_ADD4 && op <= OP_SHRU4) || (op >= OP_ADD8 && op <= OP_SHRU8)) {
        const int z = op >= OP_ADD8 ? 8 : 4; const u32 f = SF(z); const int x = useg(z, a, 0), y = useg(z, b, 1), r = defg(z, d, 2);
        switch (op - (z == 8 ? OP_ADD8 : OP_ADD4)) {
        case 0: r3(0x0b000000 | f, r, x, y); break; case 1: r3(0x4b000000 | f, r, x, y); break; case 2: r3(0x1b007c00 | f, r, x, y); break;
        case 3: case 5: { raw(cb(z, false, y)); w(0x3100041fu | f | (u32)y << 5); raw(bc(EQ)); if (op == OP_DIV4 || op == OP_DIV8) r3(0x1ac00c00 | f, r, x, y); else { r3(0x1ac00c00 | f, 3, x, y); w(0x1b008000 | f | (u32)y << 16 | (u32)x << 10 | 3u << 5 | (u32)r); } break; }
        case 4: raw(cb(z, false, y)); r3(0x1ac00800 | f, r, x, y); break;
        case 6: raw(cb(z, false, y)); r3(0x1ac00800 | f, 3, x, y); w(0x1b008000 | f | (u32)y << 16 | (u32)x << 10 | 3u << 5 | (u32)r); break;
        case 7: r3(0x0a000000 | f, r, x, y); break; case 8: r3(0x2a000000 | f, r, x, y); break; case 9: r3(0x4a000000 | f, r, x, y); break;
        case 10: r3(0x1ac02000 | f, r, x, y); break; case 11: r3(0x1ac02800 | f, r, x, y); break; case 12: r3(0x1ac02400 | f, r, x, y); break;
        }
        fing(z, d, r); return;
    }
    if ((op >= OP_ADD4I && op <= OP_SHRU4I) || (op >= OP_ADD8I && op <= OP_SHRU8I)) {
        const int z = op >= OP_ADD8I ? 8 : 4; const u32 f = SF(z); const int x = useg(z, a, 0), r = defg(z, d, 2); const u64 u = z == 8 ? (u64)(i64)b : (u32)b;
        switch (op - (z == 8 ? OP_ADD8I : OP_ADD4I)) {
        case 0: if (r == x || (b < 1 << 24 && b > -(1 << 24)) ) addi(z, r, x, b); else { movi(16, u); r3(0x0b000000 | f, r, x, 16); } break;
        case 1: movi(16, u); r3(0x4b000000 | f, r, 16, x); break;
        case 2: if (b > 0 && !(b & (b - 1))) shi(z, 0, r, x, __builtin_ctz((u32)b)); else { movi(16, u); r3(0x1b007c00 | f, r, x, 16); } break;
        case 3: case 5: { const bool rem = op == OP_REM4I || op == OP_REM8I;
            if (b > 1 && !(b & (b - 1))) { const int s = __builtin_ctz((u32)b); shi(z, 2, 3, x, z * 8 - 1); r3(0x0b400000 | f | (u32)(z * 8 - s) << 10, 3, x, 3); if (!rem) shi(z, 2, r, 3, s); else { logic(z, 0, 3, 3, -(i64)b); r3(0x4b000000 | f, r, x, 3); } } // x + ((x >> n-1) >>> n-s)
            else if (z == 4 && (b > 2 || b < -2)) { // nhân với nghịch đảo
                const i64 ab = b < 0 ? -(i64)b : b; int p = 31; const u64 two31 = 1ull << 31, t0 = two31 + ((u32)b >> 31), anc = t0 - 1 - t0 % (u64)ab; u64 q1 = two31 / anc, r1 = two31 - q1 * anc, q2 = two31 / (u64)ab, r2 = two31 - q2 * (u64)ab, dl;
                do { p++; q1 *= 2; r1 *= 2; if (r1 >= anc) { q1++; r1 -= anc; } q2 *= 2; r2 *= 2; if (r2 >= (u64)ab) { q2++; r2 -= (u64)ab; } dl = (u64)ab - r2; } while (q1 < dl || (q1 == dl && !r1));
                i32 mg = (i32)(q2 + 1); if (b < 0) mg = -mg; const int s = p - 32;
                movi(16, (u32)mg); w(0x9b207c00 | 16u << 16 | (u32)x << 5 | 3); w(0x9360fc63); // smull x3; asr x3, x3, 32
                if (b > 0 && mg < 0) r3(0x0b000000, 3, 3, x); else if (b < 0 && mg > 0) r3(0x4b000000, 3, 3, x);
                if (s) shi(4, 2, 3, 3, s); const int o = rem ? 3 : r; r3(0x0b400000 | 31u << 10, o, 3, 3); // += dấu
                if (rem) { movi(16, (u32)b); w(0x1b008000 | 16u << 16 | (u32)x << 10 | 3u << 5 | (u32)r); }
            } else { movi(16, u); if (!rem) r3(0x1ac00c00 | f, r, x, 16); else { r3(0x1ac00c00 | f, 3, x, 16); w(0x1b008000 | f | 16u << 16 | (u32)x << 10 | 3u << 5 | (u32)r); } }
            break; }
        case 4: if (!(b & (b - 1))) { if (b == 1) mov(z, r, x); else shi(z, 1, r, x, __builtin_ctz((u32)b)); } else { movi(16, u); r3(0x1ac00800 | f, r, x, 16); } break;
        case 6: if (!(b & (b - 1))) { if (b == 1) mov(z, r, ZR); else logic(z, 0, r, x, b - 1); } else { movi(16, u); r3(0x1ac00800 | f, 3, x, 16); w(0x1b008000 | f | 16u << 16 | (u32)x << 10 | 3u << 5 | (u32)r); } break;
        case 7: logic(z, 0, r, x, b); break; case 8: logic(z, 1, r, x, b); break; case 9: logic(z, 2, r, x, b); break;
        case 10: shi(z, 0, r, x, b & (z * 8 - 1)); break; case 11: shi(z, 2, r, x, b & (z * 8 - 1)); break; case 12: shi(z, 1, r, x, b & (z * 8 - 1)); break;
        }
        fing(z, d, r); return;
    }
    if (op >= OP_CEQ4 && op <= OP_CGEUD) { const int c = cmp_op(q, op - OP_CEQ4), r = defg(4, d, 2); cset(r, c); fing(4, d, r); return; }
    if (op >= OP_BEQ4 && op <= OP_BGEUD) {
        const u32 rel = op - OP_BEQ4, fam = rel / 10, c = rel % 10; const u32 to = (u32)((const Ins *)q->p - I);
        if ((fam == 2 || fam == 3) && !b && c < 2) { jump_to(cb(fam == 3 ? 8 : 4, c == 1, useg(fam == 3 ? 8 : 4, a, 0)), to); return; }
        jump_to(bc(cmp_op(q, rel)), to); return;
    }
    if ((op >= OP_ADDF && op <= OP_DIVF) || (op >= OP_ADDD && op <= OP_DIVD)) { const int z = op >= OP_ADDD ? 8 : 4; static const u32 o[4] = { 0x1e202800, 0x1e203800, 0x1e200800, 0x1e201800 }; const int x = usef(z, a, 0), y = usef(z, b, 1), r = deff(z, d, 2); r3(o[op - (z == 8 ? OP_ADDD : OP_ADDF)] | (z == 8 ? 1u << 22 : 0), r, x, y); finf(z, d, r); return; }
    const int zf = op == OP_NEGD || op == OP_SQRTD || op == OP_ABSD || op == OP_FLOORD || op == OP_CEILD ? 8 : 4;
#define F1(o) do { const int x = usef(zf, a, 0), r = deff(zf, d, 2); w((o) | (zf == 8 ? 1u << 22 : 0) | (u32)x << 5 | (u32)r); finf(zf, d, r); } while (0)
#define LDX(kg, kf, zz, addr, off) do { if (reg_of(d) >= NG && (kf) >= 0) { const int r = deff(zz, d, 2); mem(kf, true, r, addr, off); finf(zz, d, r); } else { const int r = defg(zz, d, 2); mem(kg, true, r, addr, off); fing(zz, d, r); } } while (0)
    switch (op) {
    case OP_NOP: return;
    case OP_PXCK: { const int x = useg(8, 0, 0); raw(cb(8, false, x)); mem(0, true, 3, x, 0); mem(0, true, 2, 3, offsetof(Class, proxy_of)); raw(cb(8, true, 2)); return; }
    case OP_HOT: case OP_ABORTCK: if (op == OP_ABORTCK || b) { mem(2, true, 0, TH, op == OP_HOT ? TOFF(pend) : TOFF(aborting)); raw(cb(4, true, 0)); } return;
    case OP_DCINIT: mem(0, true, 2, TH, TOFF(dom)); raw(cb(8, true, 2)); movp(1, &((Class *)q->p)->init); w(0x08dffc20u); w(0x7100081fu); raw(bc(NE)); return;
    case OP_CINIT: if (atomic_load(&((Class *)q->p)->init) != 2) { movp(1, &((Class *)q->p)->init); w(0x08dffc20u); w(0x7100081fu); raw(bc(NE)); } return; // ldarb w0, [x1]; cmp w0, #2
    case OP_BR: { const u32 to = (u32)((const Ins *)q->p - I); if (to != k + 1) jump_to(jmp(), to); return; }
    case OP_BT4: case OP_BF4: case OP_BT8: case OP_BF8: { const int z = op >= OP_BT8 ? 8 : 4; jump_to(cb(z, op == OP_BT4 || op == OP_BT8, useg(z, a, 0)), (u32)((const Ins *)q->p - I)); return; }
    case OP_SWITCH: { const int x = useg(4, a, 0); if ((u32)b < 4096) w(0x7100001fu | (u32)b << 10 | (u32)x << 5); else { movi(16, (u32)b); r3(0x6b00001f, 0, x, 16); } u32 *s = bc(CS); w(0x10000000u | 4u << 5 | 1); r3(0x8b204800, 1, 1, x); w(0xd61f0000 | 1u << 5); w(0xd503201f); for (i32 i = 0; i < b; i++) jump_to(jmp(), (u32)(((Ins **)q->p)[i] - I)); here(s); return; } // adr x1, bảng; mỗi mục một lệnh b
    case OP_MOV4: copy(4, d, a); return; case OP_MOV8: copy(8, d, a); return;
    case OP_MOV_I1: case OP_MOV_U1: case OP_MOV_I2: case OP_MOV_U2: { const int ra = reg_of(a), r = defg(4, d, 2); if (ra < 0) mem(op == OP_MOV_I1 ? 4 : op == OP_MOV_U1 ? 5 : op == OP_MOV_I2 ? 6 : 7, true, r, FP, a); else { const int x = useg(4, a, 0); w((op == OP_MOV_I1 ? 0x13001c00u : op == OP_MOV_U1 ? 0x53001c00u : op == OP_MOV_I2 ? 0x13003c00u : 0x53003c00u) | (u32)x << 5 | (u32)r); } fing(4, d, r); return; }
    case OP_MOV16: slots_copy(d, a, 16); return; case OP_MOVV: if (sc->x == X_CCALL) { sync_all(); lda(0, d); lda(1, a); movi(2, (u32)b); ccall(memmove); return; } slots_copy(d, a, (u32)b); return;
    case OP_ZERO: { if (sc->x == X_CCALL) { sync_all(); lda(0, d); movi(1, 0); movi(2, (u32)b); ccall(memset); return; } u32 i = 0; for (; i + 8 <= (u32)b; i += 8) { if (reg_of(d + (i32)i) >= NG) { w(0x2f00e400); finf(8, d + (i32)i, 0); } else fing(8, d + (i32)i, ZR); } for (; i < (u32)b; i++) mem(5, false, ZR, FP, d + (i32)i); return; }
    case OP_ZERO8: if (reg_of(d) >= NG) { w(0x2f00e400u | (u32)(reg_of(d) - NG + 8)); cur_dirty |= 1ull << reg_of(d); } else fing(8, d, ZR); return;
    case OP_LDC4: if (reg_of(d) >= NG) { const int r = deff(4, d, 2); if (!a) w(0x2f00e400u | (u32)r); else lit_ref(2, r, (u32)a); finf(4, d, r); } else { if (!a) { fing(4, d, ZR); return; } const int r = defg(4, d, 2); movi(r, (u32)a); fing(4, d, r); } return;
    case OP_LDC8: if (reg_of(d) >= NG) { const int r = deff(8, d, 2); if (!q->u) w(0x2f00e400u | (u32)r); else lit_ref(1, r, q->u); finf(8, d, r); } else { if (!q->u) { fing(8, d, ZR); return; } const int r = defg(8, d, 2); movi(r, q->u); fing(8, d, r); } return;
    case OP_LEA: { const int r = defg(8, d, 2); lda(r, a); fing(8, d, r); return; }
    case OP_PUT1: case OP_PUT2: { const int x = useg(4, a, 0), r = reg_of(d); if (r < 0) mem(op == OP_PUT1 ? 5 : 7, false, x, FP, d); else if (r < NG) { w((op == OP_PUT1 ? 0xb3401c00u : 0xb3403c00u) | (u32)x << 5 | greg[r]); cur_dirty |= 1ull << r; } else { w((op == OP_PUT1 ? 0x4e011c00u : 0x4e021c00u) | (u32)x << 5 | (u32)(r - NG + 8)); cur_dirty |= 1ull << r; } return; }
    case OP_NEG4: case OP_NEG8: case OP_NOT4: case OP_NOT8: { const int z = op == OP_NEG8 || op == OP_NOT8 ? 8 : 4, x = useg(z, a, 0), r = defg(z, d, 2); r3((op == OP_NEG4 || op == OP_NEG8 ? 0x4b000000u : 0x2a200000u) | SF(z), r, ZR, x); fing(z, d, r); return; }
    case OP_NEGF: case OP_NEGD: F1(0x1e214000); return; case OP_ABSD: case OP_ABSF: F1(0x1e20c000); return; case OP_SQRTD: F1(0x1e21c000); return; case OP_FLOORD: F1(0x1e254000); return; case OP_CEILD: F1(0x1e24c000); return;
    case OP_MADDD: case OP_MADDF: { const int z = op == OP_MADDD ? 8 : 4; const u32 f = z == 8 ? 1u << 22 : 0; const int x = usef(z, a, 0), y = usef(z, b, 1); r3(0x1e200800 | f, 3, x, y); const int v = usef(z, (i32)q->i, 1), r = deff(z, d, 2); r3(0x1e202800 | f, r, 3, v); finf(z, d, r); return; }
    case OP_REMF: case OP_REMD: { const int z = op == OP_REMD ? 8 : 4, x = usef(z, a, 0), y = usef(z, b, 1); if (x != 0) w((z == 8 ? 0x1e604000u : 0x1e204000u) | (u32)x << 5); if (y != 1) w((z == 8 ? 0x1e604000u : 0x1e204000u) | (u32)y << 5 | 1); sync_all(); ccall(z == 8 ? (void *)fmod : (void *)fmodf); mem(z == 8 ? 1 : 3, false, 0, FP, d); return; }
    case OP_ADDO4: case OP_ADDO8: case OP_ADDOU4: case OP_ADDOU8: case OP_SUBO4: case OP_SUBO8: case OP_SUBOU4: case OP_SUBOU8: { const int z = op >= OP_ADDO8 ? 8 : 4; const u32 e = op - (z == 8 ? OP_ADDO8 : OP_ADDO4); const int x = useg(z, a, 0), y = useg(z, b, 1); r3((e < 2 ? 0x2b000000u : 0x6b000000u) | SF(z), 2, x, y); raw(bc(e == 1 ? CS : e == 3 ? CC : VS)); fing(z, d, 2); return; }
    case OP_MULO4: case OP_MULOU4: { const int x = useg(4, a, 0), y = useg(4, b, 1); if (op == OP_MULO4) { w(0x9b207c00u | (u32)y << 16 | (u32)x << 5 | 2); w(0xeb22c05fu); raw(bc(NE)); } else { w(0x9ba07c00u | (u32)y << 16 | (u32)x << 5 | 2); w(0xd360fc43u); raw(cb(8, true, 3)); } fing(4, d, 2); return; }
    case OP_MULO8: case OP_MULOU8: { const int x = useg(8, a, 0), y = useg(8, b, 1); r3(0x9b007c00, 2, x, y); if (op == OP_MULO8) { r3(0x9b407c00, 3, x, y); w(0xeb82fc7fu); raw(bc(NE)); } else { r3(0x9bc07c00, 3, x, y); raw(cb(8, true, 3)); } fing(8, d, 2); return; }
    case OP_SX48: { const int x = useg(4, a, 0), r = defg(8, d, 2); w(0x93407c00u | (u32)x << 5 | (u32)r); fing(8, d, r); return; } case OP_ZX48: { const int x = useg(4, a, 0), r = defg(8, d, 2); mov(4, r, x); fing(8, d, r); return; }
    case OP_I4F: case OP_I4D: case OP_I8F: case OP_I8D: case OP_U4F: case OP_U4D: case OP_U8F: case OP_U8D: { static const u32 o[8] = { 0x1e220000, 0x1e620000, 0x9e220000, 0x9e620000, 0x1e230000, 0x1e630000, 0x9e230000, 0x9e630000 }; const u32 e = op - OP_I4F; const int x = useg(e & 2 ? 8 : 4, a, 0), z = e & 1 ? 8 : 4, r = deff(z, d, 2); w(o[e] | (u32)x << 5 | (u32)r); finf(z, d, r); return; }
    case OP_FD: { const int x = usef(4, a, 0), r = deff(8, d, 2); w(0x1e22c000u | (u32)x << 5 | (u32)r); finf(8, d, r); return; } case OP_DF: { const int x = usef(8, a, 0), r = deff(4, d, 2); w(0x1e624000u | (u32)x << 5 | (u32)r); finf(4, d, r); return; }
    case OP_CKFIN: { const int x = usef(8, a, 0); w(0x9e660000u | (u32)x << 5 | 0); w(0xd374f800u); movi(1, 2046); r3(0xeb00001f, 0, 0, 1); raw(bc(HI)); const int r = deff(8, d, 2); if (r != x) w(0x1e604000u | (u32)x << 5 | (u32)r); finf(8, d, r); return; } // ubfx x0, x0, 52, 11
    case OP_DI4: case OP_FI4: case OP_DI8: case OP_DU4: { // như x86: ngoài tầm hay NaN cho 0x80000000...
        const bool f4 = op == OP_FI4; const int x = usef(f4 ? 4 : 8, a, 0); w((f4 ? 0x9e380000u : 0x9e780000u) | (u32)x << 5 | 0); w((f4 ? 0x1e202000u : 0x1e602000u) | (u32)x << 16 | (u32)x << 5);
        if (op == OP_DI4 || f4) { w(0x93407c01u); w(0xfa417000u | 0); movi(2, 0x80000000u); const int r = defg(4, d, 3); w(0x1a820000u | 0u << 12 | (u32)r); fing(4, d, r); } // sxtw x1, w0; ccmp x0, x1, #0, vc; csel r, w0, w2, eq
        else { movi(1, 0x7fffffffffffffffull); w(0xfa417004u); movi(2, 1ull << 63); const int z = op == OP_DI8 ? 8 : 4, r = defg(z, d, 3); w(0x9a800040u | 0u << 12 | (u32)r); if (z == 4) mov(4, r, r); fing(z, d, r); } // csel r, x2, x0, eq
        return; }
    case OP_CONVO: if (sc->x == X_NONE) { if ((b & 0xff) == ET_I4) { const int x = useg(8, a, 0); w(0xeb20c01fu | (u32)x << 16 | (u32)x << 5); raw(bc(NE)); const int r = defg(8, d, 2); mov(4, r, x); fing(8, d, r); } else { const int x = useg(4, a, 0), r = defg(8, d, 2); if (b >> 8 & 1) mov(4, r, x); else w(0x93407c00u | (u32)x << 5 | (u32)r); fing(8, d, r); } return; }
        { const int x = useg(8, a, 1); mov(8, 1, x); sync_all(); save_ip(k); movi(2, (u32)b); lda(3, d); mov(8, 0, TH); ccall(h_convo); return; }
    case OP_IDX8: { const int x = useg(8, a, 0); movi(1, 0x7fffffff); r3(0xeb00001f, 0, x, 1); const int r = defg(4, d, 2); w(0x5a9f0000u | (u32)LS << 12 | (u32)x << 5 | (u32)r); fing(4, d, r); return; } // csinv r, x, wzr, ls
    case OP_LD_I1: case OP_LD_U1: case OP_LD_I2: case OP_LD_U2: { const int x = useg(8, a, 0); rawptr(x); const int r = defg(4, d, 2); mem(op == OP_LD_I1 ? 4 : op == OP_LD_U1 ? 5 : op == OP_LD_I2 ? 6 : 7, true, r, x, b); fing(4, d, r); return; }
    case OP_LD4: { const int x = useg(8, a, 0); rawptr(x); LDX(2, 3, 4, x, b); return; } case OP_LD8: { const int x = useg(8, a, 0); rawptr(x); LDX(0, 1, 8, x, b); return; }
    case OP_LDIP: case OP_LDSIP: case OP_LDEIP: { // con trỏ 4 byte của chương trình 32 bit: ldr w, rồi sxtw
        int r; if (op == OP_LDSIP) { movp(1, q->p); r = defg(8, d, 2); mem(2, true, r, 1, 0); } else if (op == OP_LDIP) { const int x = useg(8, a, 0); rawptr(x); r = defg(8, d, 2); mem(2, true, r, x, b); } else { const int x = useg(8, a, 0), y = useg(4, b, 1); elem_addr_check(x, y); addi(8, 4, x, ARR_DATA); r = defg(8, d, 2); memx(2, true, r, 4, y, false); }
        w(0x93407c00u | (u32)r << 5 | (u32)r); fing(8, d, r); return; }
    case OP_LDLEN: case OP_STRLEN: { const int x = useg(8, a, 0); raw(cb(8, false, x)); const int r = defg(4, d, 2); mem(2, true, r, x, 16); fing(4, d, r); return; }
    case OP_LD16: case OP_LDV: { int x = useg(8, a, 0); rawptr(x); if (sc->x == X_CCALL) { addi(8, 1, x, b); sync_all(); lda(0, d); movi(2, q->u); ccall(memmove); return; } if (x != 0) { mov(8, 0, x); x = 0; } copy_out(x, b, d, op == OP_LD16 ? 16 : (u32)q->u, true); return; }
    case OP_ST1: case OP_ST2: { const int x = useg(8, a, 0), y = useg(4, b, 1); rawptr(x); mem(op == OP_ST1 ? 5 : 7, false, y, x, d); return; }
    case OP_ST4: case OP_ST8: { const int x = useg(8, a, 0), z = op == OP_ST8 ? 8 : 4; rawptr(x); if (reg_of(b) >= NG) mem(z == 8 ? 1 : 3, false, usef(z, b, 1), x, d); else mem(z == 8 ? 0 : 2, false, useg(z, b, 1), x, d); return; }
    case OP_STREF: { const int x = useg(8, a, 0), y = useg(8, b, 1); rawptr(x); int r = x; if (d) { addi(8, 2, x, d); r = 2; } w(0xc89ffc00u | (u32)r << 5 | (u32)y); return; }
    case OP_ST16: case OP_STV: { const int x = useg(8, a, 0); rawptr(x); if (sc->x == X_CCALL) { addi(8, 0, x, d); sync_all(); lda(1, b); movi(2, q->u); ccall(memmove); return; } copy_out(x, d, b, op == OP_ST16 ? 16 : (u32)q->u, false); return; }
    case OP_ZEROM: { const int x = useg(8, a, 0); rawptr(x); if (sc->x == X_CCALL) { mov(8, 0, x); sync_all(); movi(1, 0); movi(2, (u32)b); ccall(memset); return; } u32 i = 0; for (; i + 8 <= (u32)b; i += 8) mem(0, false, ZR, x, i); for (; i < (u32)b; i++) mem(5, false, ZR, x, i); return; }
    case OP_LDFLDA: { const int x = useg(8, a, 0); rawptr(x); const int r = defg(8, d, 2); addi(8, r, x, b); fing(8, d, r); return; }
    case OP_LDS_I1: case OP_LDS_U1: case OP_LDS_I2: case OP_LDS_U2: { movp(1, q->p); const int r = defg(4, d, 2); mem(op == OP_LDS_I1 ? 4 : op == OP_LDS_U1 ? 5 : op == OP_LDS_I2 ? 6 : 7, true, r, 1, 0); fing(4, d, r); return; }
    case OP_LDS4: movp(1, q->p); LDX(2, 3, 4, 1, 0); return; case OP_LDS8: movp(1, q->p); LDX(0, 1, 8, 1, 0); return;
    case OP_STS1: case OP_STS2: { const int x = useg(4, a, 0); movp(1, q->p); mem(op == OP_STS1 ? 5 : 7, false, x, 1, 0); return; } case OP_STS4: movp(1, q->p); if (reg_of(a) >= NG) mem(3, false, usef(4, a, 0), 1, 0); else mem(2, false, useg(4, a, 0), 1, 0); return;
    case OP_LDSV: if (sc->x == X_CCALL) { sync_all(); lda(0, d); movp(1, q->p); movi(2, (u32)b); ccall(memcpy); return; } movp(1, q->p); copy_out(1, 0, d, (u32)b, true); return;
    case OP_STSV: if (sc->x == X_CCALL) { sync_all(); movp(0, q->p); lda(1, a); movi(2, (u32)b); ccall(memcpy); return; } movp(1, q->p); copy_out(1, 0, a, (u32)b, false); return;
    case OP_DU8: { const int x = usef(8, a, 0); w(0x1e602008u | (u32)x << 5); raw(bc(LT)); w(0x9e790000u | (u32)x << 5); w(0xb100041fu); raw(bc(EQ)); fing(8, d, 0); return; } // fcmp x, #0.0; fcvtzu x0; cmn x0, #1. Âm, NaN, quá lớn: để vòng thông dịch
    case OP_UNBOXN: sync_all(); save_ip(k); mov(8, 0, TH); movp(1, q->p); mem(0, true, 2, FP, a); lda(3, d); ccall(jx_unboxn); return;
    case OP_LDFTNV: sync_all(); save_ip(k); mov(8, 0, TH); movp(1, q->p); mem(0, true, 2, FP, a); lda(3, d); ccall(jx_ldftnv); return;
    case OP_SYNCENTER: case OP_SYNCEXIT: sync_all(); save_ip(k); mov(8, 0, TH); movp(1, q->p); mov(8, 2, FP); movi(3, op == OP_SYNCENTER); ccall(jx_sync); return;
    case OP_LOCALLOC: sync_all(); save_ip(k); mov(8, 0, TH); mov(8, 1, FR); mem(0, true, 2, FP, a); lda(3, d); ccall(jx_localloc); return;
    case OP_CPBLK: case OP_INITBLK: sync_all(); save_ip(k); mov(8, 0, TH); mem(0, true, 1, FP, a); mem(op == OP_CPBLK ? 0 : 5, true, 2, FP, b); mem(2, true, 3, FP, d); ccall(op == OP_CPBLK ? (void *)jx_cpblk : (void *)jx_initblk); return;
    case OP_STS8: { const int x = useg(8, a, 0); movp(1, q->p); w(0xc89ffc00u | 1u << 5 | (u32)x); return; }
    case OP_LDE_I1: case OP_LDE_U1: case OP_LDE_I2: case OP_LDE_U2: case OP_LDE4: case OP_LDE8: {
        const int x = useg(8, a, 0), y = useg(4, b, 1); elem_addr_check(x, y); addi(8, 4, x, ARR_DATA);
        if ((op == OP_LDE4 || op == OP_LDE8) && reg_of(d) >= NG) { const int z = op == OP_LDE8 ? 8 : 4, r = deff(z, d, 2); memx(z == 8 ? 1 : 3, true, r, 4, y, false); finf(z, d, r); return; }
        const int z = op == OP_LDE8 ? 8 : 4, r = defg(z, d, 2); static const u8 mk[] = { 4, 5, 6, 7, 2, 0 }; memx(mk[op - OP_LDE_I1], true, r, 4, y, false); fing(z, d, r); return; }
    case OP_STE1: case OP_STE2: case OP_STE4: case OP_STE8: { const int x = useg(8, d, 0), y = useg(4, a, 1); elem_addr_check(x, y); addi(8, 4, x, ARR_DATA); static const u8 mk[] = { 5, 7, 2, 0 }; if (op >= OP_STE4 && reg_of(b) >= NG) memx(op == OP_STE8 ? 1 : 3, false, usef(op == OP_STE8 ? 8 : 4, b, 2), 4, y, false); else memx(mk[op - OP_STE1], false, useg(op == OP_STE8 ? 8 : 4, b, 2), 4, y, false); return; }
    case OP_STEREF: { const int x = useg(8, d, 0), y = useg(4, a, 1); elem_addr_check(x, y); const int v = useg(8, b, 2); u32 *z = cb(8, false, v); mem(0, true, 3, x, 0); mem(0, true, 3, 3, offsetof(Class, elem)); mem(0, true, 4, v, 0); r3(0xeb00001f, 0, 3, 4); u32 *e = bc(EQ); movp(16, K.object); r3(0xeb00001f, 0, 3, 16); raw(bc(NE)); here(z); here(e); addi(8, 4, x, ARR_DATA); w(0x8b204c00u | (u32)y << 16 | 4u << 5 | 4); w(0xc89ffc00u | 4u << 5 | (u32)v); return; } // add x4, x4, w y, uxtw 3; stlr
    case OP_LDELEMAC: case OP_LDELEMA: case OP_LDEV: case OP_STEV: {
        const bool st = op == OP_STEV; const int x = useg(8, st ? d : a, 0), y = useg(4, st ? a : b, 1); elem_addr_check(x, y);
        if (op == OP_LDELEMAC) { mem(0, true, 3, x, 0); mem(0, true, 3, 3, offsetof(Class, elem)); movp(16, ((Class *)q->p)->elem); r3(0xeb00001f, 0, 3, 16); raw(bc(NE)); addi(8, 4, x, ARR_DATA); const int r = defg(8, d, 2); w(0x8b204c00u | (u32)y << 16 | 4u << 5 | (u32)r); fing(8, d, r); return; }
        const u64 sz = q->u; if (sz && !(sz & (sz - 1))) { const int s = __builtin_ctzll(sz); if (s <= 4) { addi(8, 4, x, ARR_DATA); w(0x8b204000u | (u32)s << 10 | (u32)y << 16 | 4u << 5 | 4); } else { mov(4, 3, y); r3(0x8b000000u | (u32)s << 10, 4, x, 3); addi(8, 4, 4, ARR_DATA); } }
        else { movi(3, sz); w(0x9ba00000u | 3u << 16 | (u32)x << 10 | (u32)y << 5 | 4); addi(8, 4, 4, ARR_DATA); } // umaddl x4, w y, w3, x
        if (sc->x == X_CCALL) { sync_all(); if (st) { mov(8, 0, 4); lda(1, b); } else { mov(8, 1, 4); lda(0, d); } movi(2, sz); ccall(memcpy); return; }
        if (op == OP_LDELEMA) fing(8, d, 4); else if (st) copy_out(4, 0, b, (u32)sz, false); else copy_out(4, 0, d, (u32)sz, true);
        return; }
    case OP_STRCH: { const int x = useg(8, a, 0), y = useg(4, b, 1); elem_addr_check(x, y); addi(8, 4, x, STR_CHARS); const int r = defg(4, d, 2); memx(7, true, r, 4, y, false); fing(4, d, r); return; }
    case OP_TLSADDR: sync_all(); save_ip(k); mov(8, 0, TH); movp(1, q->p); lda(2, d); ccall(h_tls); return;
    case OP_NULLCK: raw(cb(8, false, useg(8, a, 0))); return;
    case OP_FENCE: w(b ? 0xd5033abf : 0xd5033bbf); return; // dmb ishst, dmb ish
    case OP_MIN4: case OP_MAX4: { const int x = useg(4, a, 0), y = useg(4, b, 1), r = defg(4, d, 2); r3(0x6b00001f, 0, x, y); w(0x1a800000u | (u32)y << 16 | (u32)(op == OP_MIN4 ? LT : GT) << 12 | (u32)x << 5 | (u32)r); fing(4, d, r); return; }
    case OP_XADD4: case OP_XADD8: case OP_XCHG4: case OP_XCHG8: case OP_CMPXCHG4: case OP_CMPXCHG8: { // ldaxr, stlxr; dmb cho đúng thứ tự như lệnh LOCK
        const int z = op == OP_XADD8 || op == OP_XCHG8 || op == OP_CMPXCHG8 ? 8 : 4; const u32 s8 = z == 8 ? 1u << 30 : 0; const bool cx = op == OP_CMPXCHG4 || op == OP_CMPXCHG8; const int x = useg(8, a, 0), y = useg(z, b, 1), c = cx ? useg(z, (i32)q->i, 4) : 0; rawptr(x);
        u32 *top = ep; w(0x885ffc00u | s8 | (u32)x << 5 | 2); int v = y; u32 *out = NULL; if (cx) { r3(0x6b00001f | SF(z), 0, 2, c); out = bc(NE); } else if (op == OP_XADD4 || op == OP_XADD8) { r3(0x0b000000 | SF(z), 3, 2, y); v = 3; }
        w(0x8800fc00u | s8 | 16u << 16 | (u32)x << 5 | (u32)v); set_at(cb(4, true, 16), top); if (out) here(out); w(0xd5033bbf); fing(z, d, v == 3 ? 3 : 2); return; }
    case OP_GETTYPE: { const int x = useg(8, a, 0); raw(cb(8, false, x)); mem(0, true, 3, x, 0); mem(0, true, 3, 3, offsetof(Class, type_obj)); raw(cb(8, false, 3)); fing(8, d, 3); return; }
    case OP_UNBOX: { const int x = useg(8, a, 0); raw(cb(8, false, x)); mem(0, true, 3, x, 0); movp(16, q->p); r3(0xeb00001f, 0, 3, 16); raw(bc(NE)); const int r = defg(8, d, 2); addi(8, r, x, OBJ_HDR); fing(8, d, r); return; }
    case OP_CAST: case OP_ISINST: { const CastCache *c = q->p; const int x = useg(8, a, 0); u32 *z = cb(8, false, x); mem(0, true, 3, x, 0); u32 *e = NULL; if (!c->to->is_iface && !c->to->is_abstract) { movp(16, c->to); r3(0xeb00001f, 0, 3, 16); e = bc(EQ); } movp(4, c); mem(0, true, 2, 4, offsetof(CastCache, yes)); r3(0xeb00001f, 0, 3, 2);
        if (op == OP_CAST) { u32 *s = bc(NE); const u64 dk = cur_dirty; here(z); if (e) here(e); copy(8, d, a); add_cold(s, C_ISINST, 0); cold[ncold - 1].dirty = dk; return; }
        u32 *y = bc(EQ); mem(0, true, 2, 4, offsetof(CastCache, no)); r3(0xeb00001f, 0, 3, 2); u32 *s = bc(NE); mov(8, 2, ZR); u32 *o = jmp(); here(z); here(y); if (e) here(e); mov(8, 2, x); here(o); add_cold(s, C_ISINST, 0); fing(8, d, 2); return; }
    case OP_NEWALLOC: { Class *c = q->p; if (!c->alloc_info) { extern void cls_ready(Class *); cls_ready(c); } int r = defg(8, d, 0); alloc(c, r); fing(8, d, r); return; }
    case OP_NEWARR: { const int x = useg(8, a, 2); mov(8, 2, x); sync_all(); save_ip(k); mov(8, 0, TH); movp(1, q->p); lda(3, d); ccall(h_newarr); return; }
    case OP_BOX: sync_all(); save_ip(k); mov(8, 0, TH); movp(1, q->p); lda(2, a); lda(3, d); ccall(h_box); return;
    case OP_NEWDLG: { mov(8, 2, useg(8, a, 2)); mov(8, 3, useg(8, b, 3)); sync_all(); save_ip(k); mov(8, 0, TH); movp(1, q->p); lda(4, d); ccall(h_newdlg); return; }
    case OP_CALLIC: sync_all(); save_ip(k); mov(8, 0, TH); lda(1, a); lda(2, d); ccall((void *)((Method *)q->p)->icall); return;
    case OP_FINCALL: movp(2, &I[k + 1]); fing(8, a, 2); jump_to(jmp(), (u32)((const Ins *)q->p - I)); return;
    case OP_ENDFIN: { // nhảy thẳng về sau FINCALL đã gọi khối này; 0: đang xử lý ngoại lệ
        const int x = useg(8, a, 0); u32 n = 0; for (u32 i = 0; i < nfc; i++) n += I[fc[i]].a == a; if (!n || n > 8) { sync_all(); yield_to(st_raw, k); return; }
        raw(cb(8, false, x)); for (u32 i = 0; i < nfc; i++) if (I[fc[i]].a == a) { if (!--n) { jump_to(jmp(), fc[i] + 1); return; } movp(1, &I[fc[i] + 1]); r3(0xeb00001f, 0, x, 1); jump_to(bc(EQ), fc[i] + 1); }
        return; }
    case OP_THROW: case OP_RETHROW: case OP_ENDFILTER: case OP_TAIL: sync_all(); yield_to(st_raw, k); return;
    case OP_RET: b_to(st_ret); return;
    case OP_RET8: mov(8, 0, useg(8, a, 0)); b_to(st_ret); return;
    case OP_RETV: sync_all(); lda(1, a); movi(2, (u32)b); b_to(st_retv); return;
    case OP_CALL: case OP_CALLN: case OP_CALLV: case OP_CALLC: case OP_DLGINV: case OP_NEWOBJ: case OP_CALLPTR: {
        Method *m = q->p;
        if (op == OP_CALL && is_md(m)) { // ô của mảng nhiều chiều
            const int rk = m->cls->rank, x = useg(8, a, 0); Class *e = m->cls->elem; raw(cb(8, false, x)); mem(0, true, 1, x, offsetof(Array, bounds)); raw(cb(8, false, 1));
            for (int i = 0; i < rk; i++) { const int y = useg(4, a + 8 + 8 * i, 2); mem(2, true, 3, 1, 4 * (rk + i)); r3(0x4b000000, 2, y, 3); mem(2, true, 3, 1, 4 * i); r3(0x6b00001f, 0, 2, 3); raw(bc(CS)); if (!i) mov(8, 4, 2); else w(0x1b000000u | 3u << 16 | 2u << 10 | 4u << 5 | 4); } // madd w4, w4, w3, w2
            addi(8, 1, x, ARR_DATA);
            if (e->vsize & (e->vsize - 1) || e->st == S_VT) { movi(3, e->vsize); w(0x9ba00000u | 3u << 16 | 1u << 10 | 4u << 5 | 1); if (m->wrap == 12) fing(8, d, 1); else copy_out(1, 0, m->wrap == 10 ? d : a + 8 + 8 * rk, e->vsize, m->wrap == 10); return; } // umaddl x1, w4, w3, x1
            const int sh = __builtin_ctz(e->vsize); if (m->wrap == 12) { w(0x8b204000u | (u32)sh << 10 | 4u << 16 | 1u << 5 | 2); fing(8, d, 2); return; }
            static const u8 mkl[] = { [S_I1] = 4, [S_U1] = 5, [S_I2] = 6, [S_U2] = 7, [S_I4] = 2, [S_U4] = 2, [S_I8] = 0, [S_R4] = 2, [S_R8] = 0, [S_REF] = 0 }; int mk = mkl[e->st]; const int z = mk ? 4 : 8;
            if (m->wrap == 10) { if (mk == 2 || !mk) { if (reg_of(d) >= NG) { const int r = deff(z, d, 2); memx(mk ? 3 : 1, true, r, 1, 4, false); finf(z, d, r); return; } } const int r = defg(z, d, 2); memx(mk, true, r, 1, 4, false); fing(z, d, r); return; }
            const i32 v = a + 8 + 8 * rk; if (mk == 4) mk = 5; if (mk == 6) mk = 7; if ((mk == 2 || !mk) && reg_of(v) >= NG) memx(mk ? 3 : 1, false, usef(z, v, 2), 1, 4, false); else memx(mk, false, useg(z, v, 2), 1, 4, false); return;
        }
        // cất ô bẩn còn cần: còn sống sau lời gọi, hay là tham số
        const u64 need = lv[k + 1] | exc_live; u64 args = 0; for (int i = 0; i < sc->n; i++) if (sc->a[i].k & AR) EACH(&sc->a[i], g) args |= bit_of(g);
        if (op == OP_CALLN) raw(cb(8, false, useg(8, a, 0)));
        const u64 all = cur_dirty; xfer(false, cur_dirty & (need | args)); cur_dirty = 0; (void)all;
        // ctor chưa có mã máy thì nhường trước khi cấp phát: nhường sau đó thì vòng thông dịch cấp phát lần nữa, đối tượng đầu chưa dựng mà vẫn bị gọi Finalize
        if (op == OP_NEWOBJ) { Class *c = m->cls; if (!c->alloc_info) { extern void cls_ready(Class *); cls_ready(c); } movp(0, m); mem(0, true, 4, 0, offsetof(Method, jcode)); raw(cb(8, false, 4)); save_ip(k); alloc(c, 0); mem(0, false, 0, FP, d); if (d != a) mem(0, false, 0, FP, a); movp(0, m); to_enter(a); return; }
        if (op == OP_CALLPTR) { mem(0, true, 0, FP, b); raw(cb(8, false, 0)); save_ip(k); to_enter(a); return; }
        if (op == OP_CALL || op == OP_CALLN) { save_ip(k); movp(0, m); to_enter(a); return; }
        if (op == OP_DLGINV) {
            mem(0, true, 3, FP, a); raw(cb(8, false, 3)); mem(0, true, 0, 3, K.d_list); raw(cb(8, true, 0)); mem(0, true, 0, 3, K.d_impl); w(0x7100041fu); u32 *m2 = bc(NE); mem(0, true, 0, 3, K.d_method); raw(cb(8, false, 0)); mem(0, true, 2, 3, K.d_target); mem(2, true, 1, 0, offsetof(Method, thisadj)); raw(cb(4, true, 1));
            save_ip(k); mem(0, true, 4, 0, offsetof(Method, jcode)); raw(cb(8, false, 4)); mem(0, false, 2, FP, a); to_enter(a); u32 *o = jmp(); here(m2); w(0x7100081fu); raw(bc(NE)); mem(0, true, 0, 3, K.d_method); raw(cb(8, false, 0)); save_ip(k); mem(0, true, 4, 0, offsetof(Method, jcode)); raw(cb(8, false, 4)); to_enter(a + 8); here(o); return; } // 2: phương thức tĩnh, bỏ ô delegate
        mem(0, true, 3, FP, a); raw(cb(8, false, 3)); mem(0, true, 3, 3, 0);
        if (op == OP_CALLV) { mem(0, true, 0, 3, offsetof(Class, vt)); mem(0, true, 0, 0, 8 * (i64)b); }
        // m đọc sớm hơn cls thì có thể còn NULL (ARM64): cả trượt lẫn NULL đều đi đường tìm phương thức
        else { movp(4, q->p); mem(0, true, 1, 4, offsetof(CallCache, cls)); mem(0, true, 0, 4, offsetof(CallCache, m)); r3(0xeb00001f, 0, 1, 3); u32 *e = bc(EQ); mem(0, true, 1, 4, offsetof(CallCache, cls2)); mem(0, true, 0, 4, offsetof(CallCache, m2)); r3(0xeb00001f, 0, 1, 3); u32 *s = bc(NE); here(e); add_cold(s, C_FIND, a); u32 *z = cb(8, false, 0); add_cold(z, C_FIND, a); }
        save_ip(k); mem(2, true, 2, 0, offsetof(Method, thisadj)); u32 *s = cb(4, true, 2); add_cold(s, C_ADJ, a); to_enter(a); return; }
    default: die("clr jit: %s", clr_op_name[op]);
    }
}
static void stubs(void) {
    // u64 clr_jit_go(ClrThread *, Frame *, u8 *fp, void *code): trả về Ins * cần thông dịch; bit 0 = 1: chạy bản gốc của Ins đó
    w(0xa9b57bfd); w(0x910003fd); for (int i = 0; i < 5; i++) w(0xa9000000u | (u32)(2 + 2 * i) << 15 | (u32)(20 + 2 * i) << 10 | 31u << 5 | (u32)(19 + 2 * i)); // stp x29, x30, [sp, #-176]!; stp x19...x28
    for (int i = 0; i < 4; i++) w(0x6d000000u | (u32)(12 + 2 * i) << 15 | (u32)(9 + 2 * i) << 10 | 31u << 5 | (u32)(8 + 2 * i));
    mov(8, TH, 0); mov(8, FR, 1); mov(8, FP, 2); w(0xd61f0000 | 3u << 5);
    st_raw = ep; w(0xb2400000u); // orr x0, x0, #1
    st_go = ep; for (int i = 0; i < 5; i++) w(0xa9400000u | (u32)(2 + 2 * i) << 15 | (u32)(20 + 2 * i) << 10 | 31u << 5 | (u32)(19 + 2 * i));
    for (int i = 0; i < 4; i++) w(0x6d400000u | (u32)(12 + 2 * i) << 15 | (u32)(9 + 2 * i) << 10 | 31u << 5 | (u32)(8 + 2 * i));
    w(0xa8cb7bfd); w(0xd65f03c0);
    // vào phương thức x0 với khung ở x1; x30: chỗ quay lại
    st_enter = ep; addi(8, 2, 0, offsetof(Method, jcode)); w(0xc8dffc42u); /* ldar x2, [x2]: thấy mã thì phải thấy frame */ u32 *s1 = cb(8, false, 2); mem(2, true, 3, 0, offsetof(Method, frame)); r3(0x8b000000, 3, 1, 3); mem(0, true, 4, TH, TOFF(stack_end)); r3(0xeb00001f, 0, 3, 4); u32 *s2 = bc(HI);
    addi(8, 5, FR, 2 * FRS); mem(0, true, 4, TH, TOFF(frames_end)); r3(0xeb00001f, 0, 5, 4); u32 *s3 = bc(CS);
    mem(0, true, 6, FR, offsetof(Frame, asp)); mem(0, false, 30, FR, NRET); mem(0, false, 0, FR, FRS + offsetof(Frame, m)); mem(0, false, 1, FR, FRS + offsetof(Frame, fp)); mem(0, false, 6, FR, FRS + offsetof(Frame, asp));
    addi(8, FR, FR, FRS); mem(0, false, FR, TH, TOFF(fr)); mov(8, FP, 1); w(0xd61f0000 | 2u << 5);
    u32 *s7 = jmp(); here(s2); here(s3); mov(8, 0, TH); { const u64 f = (u64)overflow; for (int i = 0; i < 4; i++) w((i ? 0xf2800000u : 0xd2800000u) | (u32)i << 21 | (u32)(u16)(f >> 16 * i) << 5 | 16); } w(0xd61f0000 | 16u << 5);
    here(s1); mem(0, true, 2, 0, 0); u32 *s8 = cb(8, false, 2); mem(2, true, 3, 2, 0); { const u32 h = op_table[OP_ICBODY]; w(0x52800000u | (h & 0xffff) << 5 | 16); w(0x72a00000u | (h >> 16) << 5 | 16); } r3(0x6b00001f, 0, 3, 16); u32 *s9 = bc(NE); // hàm nội bộ, P/Invoke: gọi thẳng. Mọi thanh ghi đã cất nên x22 dùng được
    mov(8, 22, 30); mov(8, 2, 1); mov(8, 1, 0); mov(8, 0, TH); { const u64 f = (u64)jx_icall; for (int i = 0; i < 4; i++) w((i ? 0xf2800000u : 0xd2800000u) | (u32)i << 21 | (u32)(u16)(f >> 16 * i) << 5 | 16); } w(0xd63f0000 | 16u << 5); w(0xd65f0000u | 22u << 5);
    here(s8); here(s9); here(s7); mem(0, true, 0, FR, offsetof(Frame, ip)); b_to(st_raw); // để vòng thông dịch gọi: nó tự dịch phương thức và báo tràn ngăn xếp
    // về khung gọi, x0: kết quả 8 byte
    st_ret = ep; addi(8, FR, FR, -(i64)FRS); mem(0, false, FR, TH, TOFF(fr)); mem(0, true, 30, FR, NRET); mem(0, true, FP, FR, offsetof(Frame, fp)); u32 *s4 = cb(8, false, 30); w(0xd65f03c0);
    here(s4); mem(0, true, 1, FR, FRS + offsetof(Frame, m)); mem(0, true, 3, FR, offsetof(Frame, ip)); mem(2, true, 2, 1, offsetof(Method, rsize)); w(0x7100205fu); u32 *s5 = bc(NE); w(0xb9800000u | 1u << 10 | 3u << 5 | 2); w(0xf8206800u | 2u << 16 | (u32)FP << 5); here(s5); addi(8, 0, 3, sizeof(Ins)); b_to(st_go); // ldrsw x2, [x3, #4]
    // kết quả là khối x2 byte ở x1
    st_retv = ep; addi(8, FR, FR, -(i64)FRS); mem(0, false, FR, TH, TOFF(fr)); mem(0, true, FP, FR, offsetof(Frame, fp)); mem(0, true, 3, FR, offsetof(Frame, ip)); w(0xb9800000u | 1u << 10 | 3u << 5 | 0); r3(0x8b000000, 0, FP, 0);
    r3(0xeb00001f, 0, 0, 1); u32 *up = bc(HI); u32 *l1 = ep; w(0xf8408424u); w(0xf8008404u); w(0xf1002042u); set_at(bc(NE), l1); u32 *l2 = ep; mem(0, true, 30, FR, NRET); u32 *s6 = cb(8, false, 30); w(0xd65f03c0); here(s6); addi(8, 0, 3, sizeof(Ins)); b_to(st_go); // ldr x4, [x1], #8; str x4, [x0], #8; subs x2, x2, #8
    here(up); u32 *l3 = ep; w(0xf1002042u); w(0xf8626824u); w(0xf8226804u); set_at(cb(8, true, 2), l3); b_to(l2); // chép từ cuối: subs x2, x2, #8; ldr x4, [x1, x2]; str x4, [x0, x2]
}
static void sync_cores(void) { // nhân khác có thể đã nạp trước lệnh cũ ở vùng này: MEMBARRIER_CMD_PRIVATE_EXPEDITED_SYNC_CORE bắt chúng chạy một isb. Nhân Linux quá cũ hoặc qemu không có thì thôi
    static int st; if (!st) st = syscall(SYS_membarrier, 64, 0, 0) ? -1 : 1; if (st > 0) syscall(SYS_membarrier, 32, 0, 0);
}
static void publish(u32 *from, u32 *to) { __builtin___clear_cache((char *)from, (char *)to); if (rx) __builtin___clear_cache((char *)from + rx, (char *)to + rx); sync_cores(); }
static struct { Method *m; u32 ip; bool raw; u64 n; } prof[8192]; // VIGIL_CLR_JIT=3: đếm chỗ mã máy phải nhường
void clr_jit_count(Method *m, const Ins *ip, bool raw) { const u32 k = (u32)(ip - m->ins); u32 h = (u32)(((u64)m >> 4) * 31 + k * 7 + raw) & 8191; for (int i = 0; i < 64; i++, h = (h + 1) & 8191) { if (!prof[h].m) { prof[h].ip = k; prof[h].raw = raw; prof[h].m = m; } if (prof[h].m == m && prof[h].ip == k && prof[h].raw == raw) { prof[h].n++; return; } } }
static int prof_cmp(const void *a, const void *b) { const u64 x = *(const u64 *)((const u8 *)a + 16), y = *(const u64 *)((const u8 *)b + 16); return x < y ? 1 : x > y ? -1 : 0; }
void clr_jit_report(void) { if (!clr_jit_prof) return; qsort(prof, 8192, sizeof *prof, prof_cmp); for (int i = 0; i < 40 && prof[i].m; i++) { char b[600]; const Method *m = prof[i].m; const u32 h = m->jorig ? m->jorig[prof[i].ip] : m->ins[prof[i].ip].h; const u32 o = nop_of(h); fprintf(stderr, "%10llu %s %s @%u %s\n", (unsigned long long)prof[i].n, prof[i].raw ? "lệnh" : "tiếp", o < OP_COUNT ? clr_op_name[o] : "?", prof[i].ip, mth_signame((Method *)m, b, sizeof b)); } }
void clr_jit_init(void) {
    const char *e = getenv("VIGIL_CLR_JIT"); if (e && *e == '0') return; loud = e && (*e == '2' || getenv("VIGIL_CLR_JITMAP")); clr_jit_prof = e && *e == '3'; if (e && *e == '9') clr_jit_div = 1000; // 9: dịch ngay lần chạy đầu, để thử
    u8 *p = mmap(NULL, SPACE, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0), *x = p;
    if (p == MAP_FAILED || getenv("VG_JIT_DUAL")) { // máy cấm trang vừa ghi vừa chạy
        const int fd = (int)syscall(SYS_memfd_create, "vigil-clr", 1u); if (fd < 0) return;
        const bool ok = !ftruncate(fd, SPACE); p = ok ? mmap(NULL, SPACE, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0) : MAP_FAILED; x = ok ? mmap(NULL, SPACE, PROT_READ | PROT_EXEC, MAP_SHARED, fd, 0) : MAP_FAILED; close(fd); if (p == MAP_FAILED || x == MAP_FAILED) return;
    }
    space = p; rx = x - p; ep = (u32 *)p; ep_end = (u32 *)(p + SPACE); stubs();
    for (u32 i = 0; i < nlit; i++) die("clr jit: hằng trong đoạn chung");
    publish((u32 *)p, ep); ep = (u32 *)(((u64)ep + 63) & ~63ull); clr_jit_on = true;
}
u64 clr_jit_go(ClrThread *t, Frame *fr, u8 *fp, void *code) { return ((u64 (*)(ClrThread *, Frame *, u8 *, void *))(space + rx))(t, fr, fp, code); }

// ---- cả phương thức ----
bool clr_jit_compile(Method *m) { // gọi khi đang giữ clr_lock
    if (m->jcode || m->jbad || !clr_jit_on) return m->jcode != NULL;
    m->jbad = 1; if (m->nins > 12000 || m->frame > 16000 || m->frame & 7 || ep + m->nins * 40 + 4096 > ep_end) return false;
    M = m; I = m->ins; N = m->nins; ngr = m->frame / 8 + 1; gf = calloc(ngr + 40, 1); greg_of = malloc(ngr + 40); memset(greg_of, -1, ngr + 40); opc = calloc(N + 1, 2);
    u8 *lead = calloc(N + 2, 1); u32 *dep = calloc(N + 2, 4); bool ok = false; u32 *const start = ep; Scan s; u32 *entry = NULL; float *wg = calloc(ngr + 40, 4), *wf = calloc(ngr + 40, 4); lv = NULL; dr0 = NULL; lab = NULL; nlit = ncold = nfw = nfc = 0; fc = NULL; const i32 lim = (i32)ngr + 32;
    for (u32 i = 0; i < N; i++) { const u32 o = nop_of(I[i].h); if (o == ~0u) goto out; opc[i] = (u16)o; if (o == OP_FINCALL) { if (!(nfc & (nfc - 1))) fc = realloc(fc, (nfc ? nfc * 2 : 1) * sizeof *fc); fc[nfc++] = i; } }
    // khối cơ bản và độ sâu vòng lặp
    lead[0] = 1;
    for (u32 i = 0; i < N; i++) {
        const u32 op = opc[i]; const bool br = op >= OP_BR && op <= OP_BGEUD;
        if (br || op == OP_FINCALL) { const u32 to = (u32)((Ins *)I[i].p - I); if (to >= N) goto out; lead[to] = 1; if (i + 1 < N) lead[i + 1] = 1; if (to <= i) { dep[to]++; dep[i + 1]--; } }
        else if (op == OP_SWITCH) { for (i32 k = 0; k < I[i].b; k++) { const u32 to = (u32)(((Ins **)I[i].p)[k] - I); if (to >= N) goto out; lead[to] = 1; if (to <= i) { dep[to]++; dep[i + 1]--; } } if (i + 1 < N) lead[i + 1] = 1; }
        else if (op == OP_THROW || op == OP_RETHROW || op == OP_TAIL || (op >= OP_ENDFIN && op <= OP_RETV)) { if (i + 1 < N) lead[i + 1] = 1; }
    }
    for (u32 i = 0; i < m->ncl; i++) { const Clause *c = &m->cl[i]; lead[c->from] = 1; if (c->to < N) lead[c->to] = 1; lead[c->handler] = 1; if (c->hend < N) lead[c->hend] = 1; if (c->kind == 1) lead[c->filter] = 1; }
    for (u32 i = 1; i <= N; i++) dep[i] += dep[i - 1];
    // ô nào vào thanh ghi được
    for (u32 i = 0; i < m->njn; i++) { const JNote *n = &m->jn[i]; if (n->size) { bool used = false; for (u32 k = 0; k < N && !used; k++) used = opc[k] == OP_LEA && I[k].a >= n->off && I[k].a < n->off + (i32)n->size; if (used) for (i32 g = n->off >> 3; g <= (n->off + (i32)n->size - 1) >> 3 && g < lim; g++) gf[g] |= 1; } else if (n->off >> 3 < lim) gf[n->off >> 3] |= 2; }
    for (u32 i = 0; i < N; i++) {
        if (opc[i] == OP_LEA) gf[I[i].a >> 3] |= 1; // phòng khi địa chỉ không nằm trong vùng đã ghi
        scan(&I[i], opc[i], &s); float wt = 1; for (u32 k = 0; k < dep[i] && k < 6; k++) wt *= 8;
        for (int k = 0; k < s.n; k++) { const Acc *a = &s.a[k]; if (a->off < 0 || (a->off + (i32)a->n) >> 3 >= lim) goto out; if (a->off & 7) { EACH(a, g) gf[g] |= 1; continue; } if (a->n & 7 && (s.x == X_NONE || a->k & AW)) gf[(a->off + (i32)a->n) >> 3] |= 1;
            EACH(a, g) { if (a->k & AG) wg[g] += wt; else if (a->k & AF) wf[g] += wt; else { wg[g] += wt * 0.01f; } if (a->n && s.x == X_CALL) wg[g] -= wt * 0.3f; } }
    }
    for (int r = 0; r < 4; r++) for (u32 i = 0; i < N; i++) if (opc[i] == OP_MOV8 || opc[i] == OP_MOV4) { // MOV theo loại của vế kia
        const i32 a = I[i].a >> 3, d = I[i].d >> 3; const bool fa = wf[a] > wg[a], fd = wf[d] > wg[d]; if (fa == fd) continue; float wt = 1; for (u32 k = 0; k < dep[i] && k < 6; k++) wt *= 8; if (fa && wg[d] < wt) wf[d] += wg[d] + wt * 0.5f; else if (fd && wg[a] < wt) wf[a] += wg[a] + wt * 0.5f; }
    for (int cl = 0; cl < 2; cl++) for (int r = 0; r < (cl ? NF : NG); r++) { i32 best = -1; float bw = 1.5f; for (i32 g = 0; g < lim; g++) { if (gf[g] & 1 || greg_of[g] >= 0 || (wf[g] > wg[g]) != cl) continue; const float v = wf[g] + wg[g]; if (v > bw) { bw = v; best = g; } } if (best < 0) break; greg_of[best] = (i8)(r + (cl ? NG : 0)); gran_of[r + (cl ? NG : 0)] = best; }
    // ô nào còn được đọc về sau. Trong khối bảo vệ, ô mà phần xử lý đọc thì luôn sống
    lv = calloc(N + 2, 8); exc_live = 0; u64 fin_live = 0; const u64 mask_all = ~0ull; bool more = true; u64 used = 0; for (i32 g = 0; g < lim; g++) used |= bit_of(g); (void)mask_all;
    while (more) {
        more = false; u64 el = 0, fl = 0; for (u32 i = 0; i < m->ncl; i++) { const Clause *c = &m->cl[i]; el |= lv[c->handler]; if (c->kind == 1) el |= lv[c->filter]; }
        for (u32 i = N; i--;) {
            const u32 op = opc[i]; scan(&I[i], op, &s); u64 l = lv[i + 1];
            if (op == OP_BR) l = lv[(Ins *)I[i].p - I]; else if (op > OP_BR && op <= OP_BGEUD) l |= lv[(Ins *)I[i].p - I]; else if (op == OP_SWITCH) { for (i32 k = 0; k < I[i].b; k++) l |= lv[((Ins **)I[i].p)[k] - I]; }
            else if (op == OP_FINCALL) { fl |= l; l = lv[(Ins *)I[i].p - I]; } else if (op == OP_ENDFIN) l = fin_live; else if (s.x == X_END) l = 0;
            if (s.all) l = used;
            for (int k = 0; k < s.n; k++) if (s.a[k].k & AW) EACH(&s.a[k], g) if (!partial(&s.a[k], op, g)) l &= ~bit_of(g);
            for (int k = 0; k < s.n; k++) if (s.a[k].k & (AR | APART)) EACH(&s.a[k], g) l |= bit_of(g);
            for (int k = 0; k < s.n; k++) if (s.a[k].k & AW) EACH(&s.a[k], g) if (partial(&s.a[k], op, g)) l |= bit_of(g);
            l |= el; if (l != lv[i]) { lv[i] = l; more = true; }
        }
        if (fl != fin_live || el != exc_live) { fin_live = fl; exc_live = el; more = true; }
    }
    // ô nào có thể đang bẩn ở đầu mỗi khối
    dr0 = calloc(N + 2, 8); more = true;
    while (more) {
        more = false; u64 dd = 0; bool dead = true;
#define FLOW(to) do { const u32 to_ = (u32)(to); if ((dr0[to_] | dd) != dr0[to_]) { dr0[to_] |= dd; if (to_ <= i) more = true; } } while (0)
        for (u32 i = 0; i < N; i++) {
            const u32 op = opc[i]; if (lead[i]) { if (!dead) { u64 o = dr0[i]; dr0[i] |= dd; (void)o; } dd = dr0[i]; } scan(&I[i], op, &s); dead = false;
            if (s.x == X_CCALL || s.x == X_YIELD || s.x == X_CALL) dd = 0;
            if (s.x == X_NONE || (s.x == X_CALL && opc[i] != OP_NEWOBJ && I[i].p)) for (int k = 0; k < s.n; k++) if (s.a[k].k & AW && (s.x == X_NONE || !s.a[k].n)) EACH(&s.a[k], g) dd |= bit_of(g);
            if (op == OP_ENDFIN) { for (u32 c = 0; c < nfc; c++) if (I[fc[c]].a == I[i].a) FLOW(fc[c] + 1); }
            if (op == OP_BR || op == OP_FINCALL) { FLOW((Ins *)I[i].p - I); dead = true; } else if (op > OP_BR && op <= OP_BGEUD) FLOW((Ins *)I[i].p - I); else if (op == OP_SWITCH) { for (i32 k = 0; k < I[i].b; k++) FLOW(((Ins **)I[i].p)[k] - I); } else if (s.x == X_END) dead = true;
        }
    }
    // phát mã
    lab = calloc(N + 2, 4); entry = calloc(N + 2, 4); bool *want = calloc(N + 2, 1);
#define POS ((u32)(ep - (u32 *)space))
    const u32 *main_entry = ep;
    { // cửa vào từ mã máy: khung vừa tạo, phải xoá biến cục bộ
        const u32 z0 = m->zoff, zn = m->zsize; if (zn) { u32 i = 0; if (zn <= 128) { for (; i + 16 <= zn && z0 + i < 500; i += 16) w(0xa9007c00u | 0x1fu | (u32)((z0 + i) / 8) << 15 | (u32)FP << 5); for (; i < zn; i += 8) mem(0, false, ZR, FP, z0 + i); } else { lda(0, (i32)z0); movi(1, zn / 8); u32 *l = ep; w(0xf800841fu); w(0xf1000421u); set_at(bc(NE), l); } } // str xzr, [x0], #8; subs x1, x1, #1
        u64 l = lv[0], z = 0; for (i32 g = (i32)z0 >> 3; g < (i32)(z0 + zn) >> 3; g++) z |= bit_of(g) & l; xfer(true, l & ~z); for (; z; z &= z - 1) { const int r = __builtin_ctzll(z); if (r < NG) mov(8, greg[r], ZR); else w(0x2f00e400u | (u32)(r - NG + 8)); }
    }
    for (u32 i = 0; i < N; i++) {
        if (lead[i]) { cur_dirty = dr0[i]; want[i] = true; } cur_k = i; lab[i] = POS; const u32 op = opc[i]; scan(&I[i], op, &s);
        if (loud && getenv("VIGIL_CLR_JITMAP")) fprintf(stderr, "  %4u %-8s @%p\n", i, clr_op_name[op], (void *)((u8 *)ep + rx));
        emit_one(i, &s);
        if (s.x == X_YIELD || s.x == X_CCALL) { if (s.x == X_YIELD) { entry[i + 1] = POS; want[i + 1] = false; } xfer(true, lv[i + 1]); cur_dirty = 0; }
        else if (s.x == X_CALL) {
            want[i + 1] = true; u64 l = lv[i + 1]; const Acc *r = NULL; if (op != OP_NEWOBJ) for (int k = 0; k < s.n; k++) if (s.a[k].k & AW && !s.a[k].n) r = &s.a[k];
            if (r) { fing(8, r->off, 0); l &= ~bit_of(r->off >> 3); } xfer(true, l); }
        if (ep >= ep_end - 4096) goto out;
    }
    movp(0, &I[N]); b_to(st_raw);
    for (u32 i = 0; i < N; i++) if (want[i] && !entry[i]) { entry[i] = POS; xfer(true, lv[i]); u32 *j = jmp(); set_at(j, (u32 *)space + lab[i]); }
    for (u32 i = 0; i < ncold; i++) {
        const Cold c = cold[i]; here(c.site); const u32 k = c.k; if (ep >= ep_end - 4096) goto out;
        switch (c.what) {
        case C_RAW: xfer(false, c.dirty); yield_to(st_raw, k); break;
        case C_ALLOC: { mem(2, false, ZR, TH, TOFF(in_alloc)); Class *cc = opc[k] == OP_NEWOBJ ? ((Method *)I[k].p)->cls : I[k].p; xfer(false, c.dirty); save_ip(k); mov(8, 0, TH); movp(1, cc); ccall(obj_new); if (opc[k] == OP_NEWOBJ) { b_to(c.back); break; } mov(8, 17, 0); const u64 own = reg_of(I[k].d) >= 0 ? 1ull << reg_of(I[k].d) : 0; xfer(true, (lv[k + 1] | c.dirty) & ~own); mov(8, c.r, 17); b_to(c.back); break; }
        case C_PARK: xfer(false, c.dirty); mov(8, 0, c.r); w(0xa9bf03e0u); w(0xa9007fe0u); mov(8, 0, TH); ccall(gc_park_now); if (opc[k] == OP_NEWOBJ) { w(0xf84107e0u); b_to(c.back); break; } { const u64 own = reg_of(I[k].d) >= 0 ? 1ull << reg_of(I[k].d) : 0; xfer(true, (lv[k + 1] | c.dirty) & ~own); w(0xf84107e0u | (u32)c.r); b_to(c.back); break; } // cất đối tượng ở ngăn xếp C: GC quét ở đó
        case C_FIND: save_ip(k); mov(8, 0, TH); movp(1, I[k].p); mem(0, true, 2, FP, c.r); ccall(jx_find); b_to(c.back); break; // x0: phương thức; các ô đều đã cất
        case C_ISINST: { // x3: lớp của đối tượng
            const i32 od = I[k].d; const u64 own = bit_of(od >> 3), keep = (lv[k + 1] | c.dirty) & ~own; xfer(false, c.dirty); mov(8, 1, 3); movp(0, I[k].p); ccall(jx_isinst); w(opc[k] == OP_CAST ? 0x7100041fu : 0x7100081fu); u32 *y = bc(opc[k] == OP_CAST ? NE : EQ);
            if (opc[k] == OP_ISINST) w(0x7100001fu); mem(0, true, 2, FP, I[k].a); if (opc[k] == OP_ISINST) w(0x9a9f1042u); // csel x2, x2, xzr, ne
            xfer(true, keep); if (opc[k] == OP_CAST) fing(8, od, 2); b_to(c.back); here(y); yield_to(st_raw, k); break; }
        case C_ADJ: { mem(0, true, 1, 0, offsetof(Method, jcode)); u32 *n = cb(8, false, 1); mem(0, true, 3, FP, c.r); r3(0x8b000000, 3, 3, 2); mem(0, false, 3, FP, c.r); b_to(c.back); here(n); yield_to(st_raw, k); break; }
        }
    }
    for (u32 i = 0; i < nfw; i++) set_at(fw[i].site, (u32 *)space + lab[fw[i].to]);
    if ((u64)ep & 4) w(0xd503201f);
    for (u32 i = 0; i < nlit; i++) { u32 k = 0; const u32 lim2 = i > 64 ? i - 64 : 0; bool dup = false; for (k = i; k-- > lim2;) if (lit[k].v == lit[i].v) { dup = true; break; } u32 *at; if (dup) { const u32 x = *lit[k].site; at = lit[k].site + (x >> 5 & 0x7ffff); } else { at = ep; w((u32)lit[i].v); w((u32)(lit[i].v >> 32)); } set_at(lit[i].site, at); }
    if ((ep - start) * 4 > 1 << 20) goto out;
    publish(start, ep);
    m->jorig = perm((N + 1) * 4); m->jent = perm((N + 1) * 4); for (u32 i = 0; i <= N; i++) { m->jorig[i] = m->ins[i].h; m->jent[i] = i < N ? entry[i] : 0; }
    atomic_thread_fence(memory_order_release);
    for (u32 i = 0; i < N; i++) if (entry[i]) __atomic_store_n(&m->ins[i].h, op_table[OP_JIT], __ATOMIC_RELEASE);
    __atomic_store_n(&m->jcode, (u8 *)main_entry + rx, __ATOMIC_RELEASE);
    if (loud) { char b[600]; fprintf(stderr, "jit %s: %u lệnh, %ld byte @%p\n", mth_signame(m, b, sizeof b), N, (long)((ep - start) * 4), (void *)((u8 *)start + rx)); }
    ep = (u32 *)(((u64)ep + 15) & ~15ull); ok = true; m->jbad = 0; free(want);
out:
    if (!ok) { ep = start; if (loud) fprintf(stderr, "jit bỏ %s\n", m->name); }
    free(gf); free(greg_of); free(opc); free(lead); free(dep); free(wg); free(wf); free(lv); free(dr0); free(lab); free(entry); free(fc);
    return ok;
}
void *clr_jit_entry(const Method *m, const Ins *ip) { return (u32 *)(space + rx) + m->jent[ip - m->ins]; }
#endif
