// Chạy từng lệnh x86-64 bằng C thường. Đây là chuẩn đúng sai cho bộ dịch ARM64 và là đường lùi cho lệnh hiếm.
//
// Quy ước với phần còn lại của engine:
//   - Trong lúc chạy, c->rip vẫn trỏ vào chính lệnh đó; chỉ khi xong mới sang lệnh sau. Nhờ vậy SIGSEGV biết đúng chỗ lỗi.
//   - Chia cho 0 hoặc tràn thương: raise(SIGFPE). INT3: raise(SIGTRAP). Ai muốn đổi thành ngoại lệ Windows thì bắt hai tín hiệu đó.
//   - x87: st[] đánh số theo thanh ghi vật lý, ST(i) = st[(ftop + i) & 7]. ftag: bit n = 1 nghĩa là st[n] đang có giá trị.
//     TOP nằm ở ftop, không nằm trong fsw.
#include "vg.h"
#include <fenv.h>
#include <math.h>
#include <signal.h>
#include <time.h>
#include <unistd.h>

void native_call(Cpu *c, u32 index); // run.c

// ---------------------------------------------------------------- bộ nhớ

typedef volatile u16 __attribute__((aligned(1), may_alias)) M16;
typedef volatile u32 __attribute__((aligned(1), may_alias)) M32;
typedef volatile u64 __attribute__((aligned(1), may_alias)) M64;
typedef volatile u8 __attribute__((may_alias)) M8;

// x86 giữ thứ tự đọc-đọc, đọc-ghi, ghi-ghi. ARM thì không, nên khi có luồng thứ hai phải tự rào.
#ifdef __aarch64__
static inline void after_load(void) { if (__builtin_expect(tso, 0)) __asm__ volatile("dmb ishld" ::: "memory"); }
static inline void before_store(void) { if (__builtin_expect(tso, 0)) __asm__ volatile("dmb ishst" ::: "memory"); }
static inline void full_fence(void) { __asm__ volatile("dmb ish" ::: "memory"); }
#else
static inline void after_load(void) { __asm__ volatile("" ::: "memory"); }
static inline void before_store(void) { __asm__ volatile("" ::: "memory"); }
static inline void full_fence(void) { __sync_synchronize(); }
#endif

static inline u64 ld(u64 p, int n) {
    u64 v;
    switch (n) { case 1: v = *(M8 *)p; break; case 2: v = *(M16 *)p; break; case 4: v = *(M32 *)p; break; default: v = *(M64 *)p; }
    after_load();
    return v;
}
static inline void sto(u64 p, int n, u64 v) {
    before_store();
    switch (n) { case 1: *(M8 *)p = v; break; case 2: *(M16 *)p = v; break; case 4: *(M32 *)p = v; break; default: *(M64 *)p = v; }
}
static inline V128 ld16(u64 p) { V128 v; memcpy(&v, (void *)p, 16); after_load(); return v; }
static inline void sto16(u64 p, const V128 *v) { before_store(); memcpy((void *)p, v, 16); }

// So sánh rồi ghi, nguyên tử. Sai thì *old nhận giá trị đang có.
static int odd_lock; // ARM không có lệnh nguyên tử lệch hàng: dùng chung một khoá cho trường hợp hiếm này
static bool cas(u64 p, int n, u64 *old, u64 v) {
#ifdef __aarch64__
    if (__builtin_expect(p & (n - 1), 0)) {
        while (__atomic_exchange_n(&odd_lock, 1, __ATOMIC_ACQUIRE)) ;
        u64 now = ld(p, n);
        bool ok = now == *old;
        if (ok) sto(p, n, v);
        *old = now;
        __atomic_store_n(&odd_lock, 0, __ATOMIC_RELEASE);
        return ok;
    }
#endif
    (void)odd_lock;
#define CAS(T) { T o = *old; bool ok = __atomic_compare_exchange_n((T *)p, &o, (T)v, false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST); *old = o; return ok; }
    switch (n) { case 1: CAS(u8) case 2: CAS(u16) case 4: CAS(u32) default: CAS(u64) }
#undef CAS
}
static bool cas16(u64 p, V128 *old, const V128 *v) {
#ifdef __aarch64__
    u64 lo, hi; u32 fail;
    do {
        __asm__ volatile("ldaxp %0, %1, [%2]" : "=&r"(lo), "=&r"(hi) : "r"(p) : "memory");
        if (lo != old->q[0] || hi != old->q[1]) {
            // Ghi lại đúng giá trị cũ thì cặp đọc mới chắc chắn không bị xé đôi.
            __asm__ volatile("stlxp %w0, %1, %2, [%3]" : "=&r"(fail) : "r"(lo), "r"(hi), "r"(p) : "memory");
            if (fail) continue;
            old->q[0] = lo; old->q[1] = hi;
            return false;
        }
        __asm__ volatile("stlxp %w0, %1, %2, [%3]" : "=&r"(fail) : "r"(v->q[0]), "r"(v->q[1]), "r"(p) : "memory");
    } while (fail);
    return true;
#elif defined(__x86_64__)
    bool ok;
    __asm__ volatile("lock cmpxchg16b %1" : "=@ccz"(ok), "+m"(*(V128 *)p), "+a"(old->q[0]), "+d"(old->q[1]) : "b"(v->q[0]), "c"(v->q[1]) : "memory");
    return ok;
#else
#error "chưa hỗ trợ máy này"
#endif
}

// ---------------------------------------------------------------- toán hạng

static inline u64 ea(const Cpu *c, const Insn *i) {
    u64 a = i->disp;
    if (i->base != NOREG) a += c->r[i->base];
    if (i->index != NOREG) a += c->r[i->index] << i->scale;
    if (i->a32) a = (u32)a;
    if (__builtin_expect(i->seg, 0)) a += i->seg == SEG_FS ? c->fs : c->gs;
    return a;
}
static inline u64 seg_base(const Cpu *c, const Insn *i) { return !i->seg ? 0 : i->seg == SEG_FS ? c->fs : c->gs; }
static inline u64 rr(const Cpu *c, int k, int r, int n) {
    u64 v = c->r[r];
    if (k == K_H) return (u8)(v >> 8);
    switch (n) { case 1: return (u8)v; case 2: return (u16)v; case 4: return (u32)v; default: return v; }
}
static inline void wr(Cpu *c, int k, int r, int n, u64 v) { // cỡ 4 xoá nửa trên, cỡ 1 và 2 giữ phần còn lại
    u64 *q = &c->r[r];
    if (k == K_H) { *q = (*q & ~0xff00ull) | (u64)(u8)v << 8; return; }
    switch (n) { case 1: *q = (*q & ~0xffull) | (u8)v; break; case 2: *q = (*q & ~0xffffull) | (u16)v; break; case 4: *q = (u32)v; break; default: *q = v; }
}
static inline i64 sx(u64 v, int n) { int s = 64 - 8 * n; return (i64)(v << s) >> s; }
static inline u64 zx(u64 v, int n) { int s = 64 - 8 * n; return v << s >> s; }

// ---------------------------------------------------------------- cờ

static inline bool cf(const Cpu *c) { return c->nzcv >> 29 & 1; }
static inline void set_cf(Cpu *c, bool v) { c->nzcv = (c->nzcv & ~FC) | (u32)v << 29; }
static inline bool parity(const Cpu *c) { return !__builtin_parity(c->pf & 0xff); }
static inline void put_flags(Cpu *c, bool n, bool z, bool cy, bool v, u8 pf) { c->nzcv = (u32)n << 31 | (u32)z << 30 | (u32)cy << 29 | (u32)v << 28; c->pf = pf; }

u32 cpu_eflags(const Cpu *c) {
    u32 f = c->nzcv;
    return 0x202 | (f >> 29 & 1) | (u32)parity(c) << 2 | (f >> 30 & 1) << 6 | (f >> 31) << 7 | (c->df & 1) << 10 | (f >> 28 & 1) << 11;
}
void cpu_set_eflags(Cpu *c, u32 f) {
    put_flags(c, f >> 7 & 1, f >> 6 & 1, f & 1, f >> 11 & 1, !(f >> 2 & 1));
    c->df = f >> 10 & 1;
}
bool cpu_cond(const Cpu *c, int cc) {
    u32 f = c->nzcv;
    bool n = f >> 31, z = f >> 30 & 1, cy = f >> 29 & 1, v = f >> 28 & 1, r;
    switch (cc >> 1 & 7) {
    case 0: r = v; break;
    case 1: r = cy; break;
    case 2: r = z; break;
    case 3: r = cy || z; break;
    case 4: r = n; break;
    case 5: r = parity(c); break;
    case 6: r = n != v; break;
    default: r = z || n != v;
    }
    return r ^ (cc & 1);
}

// Số học làm trên giá trị đẩy sát bit 63, nên một công thức dùng cho cả bốn cỡ.
static inline u64 f_add(Cpu *c, u64 a, u64 b, bool in, int n) {
    int s = 64 - 8 * n; u64 x = a << s, y = b << s, t, r;
    bool k = __builtin_add_overflow(x, y, &t); k |= __builtin_add_overflow(t, (u64)in << s, &r);
    put_flags(c, r >> 63, !r, k, ((x ^ r) & (y ^ r)) >> 63, r >> s);
    return r >> s;
}
static inline u64 f_sub(Cpu *c, u64 a, u64 b, bool in, int n) {
    int s = 64 - 8 * n; u64 x = a << s, y = b << s, t, r;
    bool k = __builtin_sub_overflow(x, y, &t); k |= __builtin_sub_overflow(t, (u64)in << s, &r);
    put_flags(c, r >> 63, !r, k, ((x ^ y) & (x ^ r)) >> 63, r >> s);
    return r >> s;
}
static inline u64 f_log(Cpu *c, u64 r, int n) { r <<= 64 - 8 * n; put_flags(c, r >> 63, !r, 0, 0, r >> (64 - 8 * n)); return r >> (64 - 8 * n); }

static u64 alu(Cpu *c, int op, u64 a, u64 b, int n) {
    switch (op) {
    case O_ADD: return f_add(c, a, b, 0, n);
    case O_OR: return f_log(c, a | b, n);
    case O_ADC: return f_add(c, a, b, cf(c), n);
    case O_SBB: return f_sub(c, a, b, cf(c), n);
    case O_AND: return f_log(c, a & b, n);
    case O_SUB: return f_sub(c, a, b, 0, n);
    default: return f_log(c, a ^ b, n);
    }
}

static u64 shift(Cpu *c, int op, u64 a, u64 count, int n) {
    int bits = 8 * n, k = count & (n == 8 ? 63 : 31);
    if (!k) return a;
    u64 r; bool cy, v, top;
    switch (op) {
    case O_ROL: case O_ROR: {
        int m = k % bits;
        if (op == O_ROR) m = (bits - m) % bits;
        r = m ? zx(a << m | a >> (bits - m), n) : a;
        top = r >> (bits - 1) & 1;
        cy = op == O_ROL ? r & 1 : top;
        v = op == O_ROL ? top ^ cy : top ^ (r >> (bits - 2) & 1);
        c->nzcv = (c->nzcv & (FN | FZ)) | (u32)cy << 29 | (u32)v << 28;
        return r;
    }
    case O_RCL: case O_RCR: {
        k %= bits + 1;
        if (!k) return a;
        u128 w = (u128)a | (u128)cf(c) << bits, all = ((u128)1 << (bits + 1)) - 1; // vòng bits + 1 bit, CF ở trên cùng
        int m = op == O_RCL ? k : bits + 1 - k;
        w = (w << m | w >> (bits + 1 - m)) & all;
        r = zx((u64)w, n); cy = w >> bits & 1; top = r >> (bits - 1) & 1;
        v = op == O_RCL ? top ^ cy : top ^ (r >> (bits - 2) & 1);
        c->nzcv = (c->nzcv & (FN | FZ)) | (u32)cy << 29 | (u32)v << 28;
        return r;
    }
    case O_SHL: case O_SAL:
        r = zx(k < 64 ? a << k : 0, n); cy = k <= bits && (a >> (bits - k) & 1); v = (r >> (bits - 1) & 1) ^ cy; break;
    case O_SHR: r = a >> k; cy = a >> (k - 1) & 1; v = a >> (bits - 1) & 1; break;
    default: { i64 s = sx(a, n); r = zx(s >> k, n); cy = s >> (k - 1) & 1; v = 0; }
    }
    f_log(c, r, n);
    c->nzcv |= (u32)cy << 29 | (u32)v << 28;
    return r;
}
static u64 shift2(Cpu *c, bool left, u64 a, u64 b, u64 count, int n) { // SHLD, SHRD
    int bits = 8 * n, k = count & (n == 8 ? 63 : 31);
    if (!k) return a;
    u128 w; u64 r; bool cy;
    if (n == 2) { // đếm quá 16 thì Intel không định nghĩa; cách này giống CPU thật nhất: nối a:b:a
        u64 t = left ? a << 32 | b << 16 | a : a << 32 | b << 16 | a;
        if (left) { r = (u16)(t >> (32 - k)); cy = t >> (48 - k) & 1; } else { r = (u16)(t >> k); cy = t >> (k - 1) & 1; }
    } else if (left) {
        w = (u128)a << bits | b; r = zx((u64)(w >> (bits - k)), n); cy = a >> (bits - k) & 1;
    } else {
        w = (u128)b << bits | a; r = zx((u64)(w >> k), n); cy = a >> (k - 1) & 1;
    }
    f_log(c, r, n);
    c->nzcv |= (u32)cy << 29 | (u32)((r ^ a) >> (bits - 1) & 1) << 28;
    return r;
}

static void fault(Cpu *c, const Insn *i, u64 next, int sig, const char *what) {
    c->rip = next - i->len;
    raise(sig);
    die("%s tại %#llx mà không ai xử lý", what, (unsigned long long)c->rip);
}
static _Noreturn void bad_insn(Cpu *c, const Insn *i, u64 next) {
    const u8 *b = (const u8 *)(next - i->len);
    c->rip = (u64)b;
    die("%s tại rip %#llx, byte: %02x %02x %02x %02x %02x %02x %02x %02x %02x %02x", i->op == O_UD2 ? (i->imm ? "INT của Windows" : "UD2") : "lệnh chưa hỗ trợ",
        (unsigned long long)b, b[0], b[1], b[2], b[3], b[4], b[5], b[6], b[7], b[8], b[9]);
}

static void mul(Cpu *c, u64 b, int n, bool sign) {
    u64 a = rr(c, K_R, RAX, n);
    bool over;
    if (n == 8) {
        u128 r = sign ? (u128)((i128)(i64)a * (i64)b) : (u128)a * b;
        c->r[RAX] = (u64)r; c->r[RDX] = r >> 64;
        over = sign ? (i128)r != (i64)r : r >> 64 != 0;
        put_flags(c, (u64)r >> 63, !(u64)r, over, over, (u8)r);
        return;
    }
    u64 r = sign ? (u64)(sx(a, n) * sx(b, n)) : a * b, lo = zx(r, n);
    over = sign ? sx(lo, n) != (i64)r : r != lo;
    if (n == 1) wr(c, K_R, RAX, 2, r); else { wr(c, K_R, RAX, n, r); wr(c, K_R, RDX, n, r >> 8 * n); }
    put_flags(c, lo >> (8 * n - 1), !lo, over, over, (u8)r);
}
static bool divide(Cpu *c, u64 b, int n, bool sign) { // false: #DE
    if (!b) return false;
    u64 q, m;
    if (n == 8) {
        u64 lo = c->r[RAX], hi = c->r[RDX];
        if (!sign) {
            if (hi >= b) return false;
            if (!hi) { q = lo / b; m = lo % b; } else { u128 a = (u128)hi << 64 | lo; q = (u64)(a / b); m = (u64)(a % b); }
        } else if ((i64)hi == (i64)lo >> 63) {
            if ((i64)b == -1) { if (lo == 1ull << 63) return false; q = -lo; m = 0; }
            else { q = (i64)lo / (i64)b; m = (i64)lo % (i64)b; }
        } else {
            i128 a = (i128)((u128)hi << 64 | lo), t;
            if (a == (i128)((u128)1 << 127)) return false; // |a| = 2^127 chia cho số nào vừa 64 bit cũng tràn
            t = a / (i64)b;
            if (t != (i64)t) return false;
            q = (u64)t; m = (u64)(a % (i64)b);
        }
        c->r[RAX] = q; c->r[RDX] = m;
        return true;
    }
    u64 a = n == 1 ? (u16)c->r[RAX] : rr(c, K_R, RDX, n) << 8 * n | rr(c, K_R, RAX, n);
    if (sign) {
        i64 x = n == 4 ? (i64)a : sx(a, 2 * n), y = sx(b, n);
        if (y == -1 && x == INT64_MIN) return false;
        i64 t = x / y;
        if (t != sx(t, n)) return false;
        q = t; m = x % y;
    } else { q = a / b; m = a % b; if (q != zx(q, n)) return false; }
    if (n == 1) wr(c, K_R, RAX, 2, (m & 0xff) << 8 | (q & 0xff)); else { wr(c, K_R, RAX, n, q); wr(c, K_R, RDX, n, m); }
    return true;
}

// ---------------------------------------------------------------- lệnh chuỗi

static void string_op(Cpu *c, const Insn *i) {
    int n = i->size, op = i->op;
    u64 am = i->a32 ? 0xffffffffull : ~0ull, seg = seg_base(c, i);
    u64 si = c->r[RSI] & am, di = c->r[RDI] & am, left = i->rep ? c->r[RCX] & am : 1;
    i64 step = c->df ? -n : n;
    bool to_si = op == O_MOVS || op == O_LODS || op == O_CMPS, to_di = op != O_LODS;
    if (!left) { if (i->a32) { c->r[RCX] = 0; if (op == O_MOVS || op == O_STOS) c->r[RDI] = di; if (op == O_MOVS) c->r[RSI] = si; } return; }
    // Đường nhanh: đi tới, không quấn địa chỉ, không vượt quá không gian người dùng.
    bool flat = !c->df && !i->a32 && left < 1ull << 40;
    if (tso) full_fence();
    switch (op) {
    case O_MOVS: {
        u64 s = si + seg, bytes = left * n;
        if (flat && left > 1 && (di <= s || di >= s + bytes)) { memmove((void *)di, (void *)s, bytes); si += bytes; di += bytes; left = 0; break; }
        for (; left; left--) { sto(di, n, ld(si + seg, n)); si = (si + step) & am; di = (di + step) & am; }
        break;
    }
    case O_STOS: {
        u64 v = rr(c, K_R, RAX, n);
        if (flat && left > 4 && (n == 1 || v == zx((v & 0xff) * 0x0101010101010101ull, n))) { memset((void *)di, (int)(v & 0xff), left * n); di += left * n; left = 0; break; }
        for (; left; left--) { sto(di, n, v); di = (di + step) & am; }
        break;
    }
    case O_LODS: {
        u64 v = 0;
        for (; left; left--) { v = ld(si + seg, n); si = (si + step) & am; }
        wr(c, K_R, RAX, n, v);
        break;
    }
    case O_SCAS: {
        u64 v = rr(c, K_R, RAX, n), m = 0;
        if (n == 1 && !c->df && !i->a32 && i->rep == 3) { // strlen kiểu cũ: rcx thường là -1
            u64 room = left < (1ull << 47) ? left : (1ull << 47);
            u8 *hit = memchr((void *)di, (int)v, room);
            u64 k = hit ? (u64)(hit - (u8 *)di) + 1 : room;
            m = *(u8 *)(di + k - 1); di += k; left -= k;
        } else
            while (left) { m = ld(di, n); di = (di + step) & am; left--; if (i->rep && (m == v) != (i->rep == 2)) break; }
        f_sub(c, v, m, 0, n);
        break;
    }
    default: { // CMPS
        u64 x = 0, y = 0;
        while (left) { x = ld(si + seg, n); y = ld(di, n); si = (si + step) & am; di = (di + step) & am; left--; if (i->rep && (x == y) != (i->rep == 2)) break; }
        f_sub(c, x, y, 0, n);
    }
    }
    if (tso) full_fence();
    if (to_si) c->r[RSI] = si;
    if (to_di) c->r[RDI] = di;
    if (i->rep) c->r[RCX] = left;
}

// ---------------------------------------------------------------- CPUID, đồng hồ

static void cpuid(Cpu *c) {
    static const char brand[49] = "Vigil Engine Virtual CPU @ 2.50GHz";
    u32 leaf = (u32)c->r[RAX], sub = (u32)c->r[RCX], a = 0, b = 0, x = 0, d = 0;
    long cpus = sysconf(_SC_NPROCESSORS_ONLN);
    if (cpus < 1) cpus = 1;
    if (cpus > 64) cpus = 64;
    u32 lg = 0;
    while (1l << lg < cpus) lg++;
    switch (leaf) {
    case 0: a = 0x16; b = 0x756e6547; d = 0x49656e69; x = 0x6c65746e; break; // GenuineIntel
    case 1:
        a = 0x000106a5; b = 8 << 8 | (u32)cpus << 16;
        x = 1u << 0 | 1u << 9 | 1u << 13 | 1u << 19 | 1u << 20 | 1u << 22 | 1u << 23; // SSE3 SSSE3 CX16 SSE4.1 SSE4.2 MOVBE POPCNT
        d = 1u << 0 | 1u << 4 | 1u << 8 | 1u << 15 | 1u << 19 | 1u << 24 | 1u << 25 | 1u << 26 | 1u << 28; // FPU TSC CX8 CMOV CLFSH FXSR SSE SSE2 HTT
        break;
    case 4: // bộ đệm: 32K, 32K, 1M, 8M
        if (sub < 4) {
            static const u32 t[4][2] = { { 0x21, 63 }, { 0x22, 63 }, { 0x43, 2047 }, { 0x63, 8191 } }, way[4] = { 8, 8, 8, 16 };
            a = t[sub][0] | 1u << 8 | (u32)(cpus - 1) << 26 | (sub == 3 ? (u32)(cpus - 1) << 14 : 0); b = 63 | (way[sub] - 1) << 22; x = t[sub][1];
        }
        break;
    case 0xb: x = sub; if (sub == 0) a = 0, b = 1, x |= 1 << 8; else if (sub == 1) a = lg, b = (u32)cpus, x |= 2 << 8; break;
    case 0x15: a = 1; b = 100; x = 25000000; break;
    case 0x16: a = 2500; b = 2500; x = 100; break;
    case 0x80000000: a = 0x80000008; break;
    case 0x80000001: x = 1; d = 1u << 11 | 1u << 20 | 1u << 27 | 1u << 29; break; // LAHF; SYSCALL NX RDTSCP LM
    case 0x80000002: case 0x80000003: case 0x80000004: {
        u32 w[4]; memcpy(w, brand + 16 * (leaf - 0x80000002), 16);
        a = w[0]; b = w[1]; x = w[2]; d = w[3]; break;
    }
    case 0x80000006: x = 1024u << 16 | 6 << 12 | 1 << 8 | 64; break;
    case 0x80000007: d = 1 << 8; break; // TSC chạy đều
    case 0x80000008: a = 0x3030; break;
    }
    c->r[RAX] = a; c->r[RBX] = b; c->r[RCX] = x; c->r[RDX] = d;
}
static u64 tsc(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); u64 ns = (u64)t.tv_sec * 1000000000ull + (u64)t.tv_nsec; return ns * 5 / 2; }

static u32 crc32c(u32 crc, u64 v, int n) {
    static const u32 t[16] = { 0x00000000, 0x105ec76f, 0x20bd8ede, 0x30e349b1, 0x417b1dbc, 0x5125dad3, 0x61c69362, 0x7198540d,
                               0x82f63b78, 0x92a8fc17, 0xa24bb5a6, 0xb21572c9, 0xc38d26c4, 0xd3d3e1ab, 0xe330a81a, 0xf36e6f75 };
    for (int k = 0; k < n; k++) { crc ^= (u8)(v >> 8 * k); crc = crc >> 4 ^ t[crc & 15]; crc = crc >> 4 ^ t[crc & 15]; }
    return crc;
}

// ---------------------------------------------------------------- số thực SSE

void set_mxcsr(Cpu *c, u32 v) {
    static const int mode[4] = { FE_TONEAREST, FE_DOWNWARD, FE_UPWARD, FE_TOWARDZERO };
    c->mxcsr = v & 0xffff;
    feclearexcept(FE_ALL_EXCEPT);
    fesetround(mode[v >> 13 & 3]);
#ifdef __aarch64__
    u64 f;
    __asm__ volatile("mrs %0, fpcr" : "=r"(f));
    f = (v & 0x8040) ? f | 1u << 24 : f & ~(u64)(1u << 24);
    __asm__ volatile("msr fpcr, %0" :: "r"(f));
#elif defined(__x86_64__)
    __builtin_ia32_ldmxcsr((v & 0xe040) | 0x1f80);
#endif
}
static u32 get_mxcsr(Cpu *c) { // cờ ngoại lệ cộng dồn nằm ở FPU của máy, chỉ gom lại khi có người hỏi
    int e = fetestexcept(FE_ALL_EXCEPT);
    c->mxcsr |= (e & FE_INVALID ? 1 : 0) | (e & FE_DIVBYZERO ? 4 : 0) | (e & FE_OVERFLOW ? 8 : 0) | (e & FE_UNDERFLOW ? 16 : 0) | (e & FE_INEXACT ? 32 : 0);
    return c->mxcsr;
}

static inline float mkf(u32 v) { float f; memcpy(&f, &v, 4); return f; }
static inline double mkd(u64 v) { double f; memcpy(&f, &v, 8); return f; }
static inline u32 fbits(float f) { u32 v; memcpy(&v, &f, 4); return v; }
static inline u64 dbits(double f) { u64 v; memcpy(&v, &f, 8); return v; }
static inline bool nan32(u32 v) { return (v & 0x7fffffff) > 0x7f800000; }
static inline bool nan64(u64 v) { return (v & 0x7fffffffffffffffull) > 0x7ff0000000000000ull; }
#define QS 0x400000u
#define QD 0x8000000000000ull
#ifdef __aarch64__ // không cho gộp nhân với cộng thành FMA: x86 làm tròn hai lần
#define NOFUSE(x) __asm__("" : "+w"(x))
#else
#define NOFUSE(x) __asm__("" : "+x"(x))
#endif
#define ARITH(name, OP) \
    static inline u32 name##32(u32 a, u32 b) { \
        if (nan32(a)) return a | QS; \
        if (nan32(b)) return b | QS; \
        float r = mkf(a) OP mkf(b); NOFUSE(r); u32 v = fbits(r); return nan32(v) ? 0xffc00000u : v; } \
    static inline u64 name##64(u64 a, u64 b) { \
        if (nan64(a)) return a | QD; \
        if (nan64(b)) return b | QD; \
        double r = mkd(a) OP mkd(b); NOFUSE(r); u64 v = dbits(r); return nan64(v) ? 0xfff8000000000000ull : v; }
ARITH(add, +) ARITH(sub, -) ARITH(mul, *) ARITH(div, /)
#undef ARITH
// Có NaN hoặc cả hai là 0 thì lấy toán hạng thứ hai, đúng như x86.
static inline u32 min32(u32 a, u32 b) { return mkf(a) < mkf(b) ? a : b; }
static inline u32 max32(u32 a, u32 b) { return mkf(a) > mkf(b) ? a : b; }
static inline u64 min64(u64 a, u64 b) { return mkd(a) < mkd(b) ? a : b; }
static inline u64 max64(u64 a, u64 b) { return mkd(a) > mkd(b) ? a : b; }
static inline u32 daz32(const Cpu *c, u32 v) { return c->mxcsr & 0x40 && !(v & 0x7f800000) ? v & 0x80000000u : v; }
static inline u64 daz64(const Cpu *c, u64 v) { return c->mxcsr & 0x40 && !(v >> 52 & 0x7ff) ? v & 1ull << 63 : v; }
static inline u32 sqrt32(u32 a, u32 b) { (void)a; if (nan32(b)) return b | QS; u32 v = fbits(sqrtf(mkf(b))); return nan32(v) ? 0xffc00000u : v; }
static inline u64 sqrt64(u64 a, u64 b) { (void)a; if (nan64(b)) return b | QD; u64 v = dbits(sqrt(mkd(b))); return nan64(v) ? 0xfff8000000000000ull : v; }
static bool cmp_ok(bool lt, bool eq, bool un, int p) {
    bool r;
    switch (p & 3) { case 0: r = eq; break; case 1: r = lt; break; case 2: r = lt || eq; break; default: r = un; }
    return r ^ (p >> 2 & 1);
}
static inline u32 cmp32(u32 a, u32 b, int p) { float x = mkf(a), y = mkf(b); return cmp_ok(x < y, x == y, x != x || y != y, p) ? ~0u : 0; }
static inline u64 cmp64(u64 a, u64 b, int p) { double x = mkd(a), y = mkd(b); return cmp_ok(x < y, x == y, x != x || y != y, p) ? ~0ull : 0; }
static u32 rcp32(u32 a, u32 b) {
    (void)a;
    if (nan32(b)) return b | QS;
    if (!(b & 0x7f800000)) return (b & 0x80000000u) | 0x7f800000;
    u32 v = fbits(1.0f / mkf(b));
    return v & 0x7f800000 ? v : v & 0x80000000u;
}
static u32 rsqrt32(u32 a, u32 b) {
    (void)a;
    if (nan32(b)) return b | QS;
    if (!(b & 0x7f800000)) return (b & 0x80000000u) | 0x7f800000;
    if (b >> 31) return 0xffc00000u;
    return fbits(1.0f / sqrtf(mkf(b)));
}
static void comis(Cpu *c, bool lt, bool eq, bool un) { put_flags(c, 0, eq || un, lt || un, 0, !un); }

// Đổi sang số nguyên. trunc: cắt phần lẻ; không thì theo chế độ làm tròn đang đặt.
static u64 d2i(double x, int n, bool cut) {
    if (!(x >= -9223372036854775808.0 && x < 9223372036854775808.0)) return 1ull << (8 * n - 1);
    i64 v = cut ? (i64)x : llrint(x);
    return n == 8 ? (u64)v : v == (i32)v ? (u32)v : 0x80000000u;
}
static double round_to(double x, int mode) { // 0 gần nhất về chẵn, 1 xuống, 2 lên, 3 cắt
    double r;
    switch (mode) {
    case 1: r = floor(x); break;
    case 2: r = ceil(x); break;
    case 3: r = trunc(x); break;
    default: {
        r = floor(x);
        double f = x - r;
        if (f > 0.5 || (f == 0.5 && floor(r * 0.5) != r * 0.5)) r += 1;
    }
    }
    return copysign(r, x);
}
static u32 round32(Cpu *c, u32 v, int imm) {
    if (nan32(v)) return v | QS;
    v = daz32(c, v);
    if ((v & 0x7fffffff) >= 0x4b000000) return v;
    return fbits((float)round_to(mkf(v), imm & 4 ? c->mxcsr >> 13 & 3 : imm & 3));
}
static u64 round64(Cpu *c, u64 v, int imm) {
    if (nan64(v)) return v | QD;
    v = daz64(c, v);
    if ((v & 0x7fffffffffffffffull) >= 0x4330000000000000ull) return v;
    return dbits(round_to(mkd(v), imm & 4 ? c->mxcsr >> 13 & 3 : imm & 3));
}

// ---------------------------------------------------------------- số nguyên SSE

static inline i8 sb(int v) { return v > 127 ? 127 : v < -128 ? -128 : v; }
static inline u8 ub(int v) { return v > 255 ? 255 : v < 0 ? 0 : v; }
static inline i16 sw(int v) { return v > 32767 ? 32767 : v < -32768 ? -32768 : v; }
static inline u16 uw(int v) { return v > 65535 ? 65535 : v < 0 ? 0 : v; }

static void pcmpstr(Cpu *c, const Insn *i, const V128 *a, const V128 *b) {
    int imm = i->imm, wide = imm & 1, N = wide ? 8 : 16, la, lb;
    i32 x[16], y[16];
    for (int k = 0; k < N; k++) {
        x[k] = wide ? (imm & 2 ? a->sw[k] : a->w[k]) : (imm & 2 ? a->sb[k] : a->b[k]);
        y[k] = wide ? (imm & 2 ? b->sw[k] : b->w[k]) : (imm & 2 ? b->sb[k] : b->b[k]);
    }
    if (i->op == O_V_PCMPESTRI || i->op == O_V_PCMPESTRM) {
        i64 p = i->size == 8 ? (i64)c->r[RAX] : (i32)c->r[RAX], q = i->size == 8 ? (i64)c->r[RDX] : (i32)c->r[RDX];
        la = p > N || p < -N ? N : p < 0 ? -p : p;
        lb = q > N || q < -N ? N : q < 0 ? -q : q;
    } else {
        for (la = 0; la < N && x[la]; la++) ;
        for (lb = 0; lb < N && y[lb]; lb++) ;
    }
    u32 r = 0, all = (1u << N) - 1;
    for (int j = 0; j < N; j++) {
        bool hit;
        switch (imm >> 2 & 3) {
        case 0: hit = false; for (int k = 0; k < la; k++) hit |= j < lb && x[k] == y[j]; break;
        case 1: hit = false; for (int k = 0; k + 1 < la; k += 2) hit |= j < lb && y[j] >= x[k] && y[j] <= x[k + 1]; break;
        case 2: hit = j < la && j < lb ? x[j] == y[j] : j >= la && j >= lb; break;
        default: hit = true; for (int k = 0; k < la && j + k < N; k++) hit &= j + k < lb && x[k] == y[j + k];
        }
        r |= (u32)hit << j;
    }
    if (imm & 0x10) r ^= imm & 0x20 ? (1u << lb) - 1 : all;
    if (i->op == O_V_PCMPESTRI || i->op == O_V_PCMPISTRI) c->r[RCX] = !r ? N : imm & 0x40 ? 31 - __builtin_clz(r) : __builtin_ctz(r);
    else {
        V128 m = { .q = { 0, 0 } };
        if (!(imm & 0x40)) m.d[0] = r;
        else for (int k = 0; k < N; k++) if (r >> k & 1) { if (wide) m.w[k] = 0xffff; else m.b[k] = 0xff; }
        c->x[0] = m;
    }
    put_flags(c, la < N, lb < N, r != 0, r & 1, 1);
}

// ---------------------------------------------------------------- x87
// Tính bằng số nguyên để hai loại máy cho cùng kết quả: long double của ARM64 là 128 bit, của x86 là 80 bit.

typedef struct { u64 m; u16 se; } F80;                       // đúng như 10 byte trong bộ nhớ
typedef struct { u64 m; i32 e; u8 s, k; bool den; } Fx;      // giá trị = m / 2^63 * 2^e, bit 63 của m luôn là 1
enum { ZERO, NUM, INF, QNAN, SNAN, JUNK };                   // JUNK: mẫu bit mà 387 không nhận
enum { XIE = 1, XDE = 2, XZE = 4, XOE = 8, XUE = 16, XPE = 32, XSF = 64, C0 = 0x100, C1 = 0x200, C2 = 0x400, C3 = 0x4000 };
#define TOPBIT (1ull << 63)
static const F80 indef = { 0xc000000000000000ull, 0xffff };

static F80 f80_get(const Cpu *c, int r) {
    F80 f = { 0, 0 };
#if __LDBL_MANT_DIG__ == 64
    memcpy(&f.m, &c->st[r], 8); memcpy(&f.se, (const u8 *)&c->st[r] + 8, 2);
#else
    u128 q; memcpy(&q, &c->st[r], 16);
    f.se = q >> 112;
    f.m = ((u64)(q >> 49) & ~TOPBIT) | (f.se & 0x7fff ? TOPBIT : 0);
#endif
    return f;
}
static long double f80_ld(F80 f) {
    long double v = 0;
#if __LDBL_MANT_DIG__ == 64
    memcpy(&v, &f.m, 8); memcpy((u8 *)&v + 8, &f.se, 2);
#else
    int e = f.se & 0x7fff;
    if (e && !(f.m >> 63)) f = indef;                        // không có chỗ cho mẫu bit lạ
    if (!e && f.m >> 63) f.se |= 1;                          // số bé nhất dạng chuẩn viết kiểu lạ
    u128 q = (u128)f.se << 112 | (u128)(f.m & ~TOPBIT) << 49;
    memcpy(&v, &q, 16);
#endif
    return v;
}
static F80 ld_f80(long double v) { // kết quả từ libm: làm tròn về 64 bit
    F80 f = { 0, 0 };
#if __LDBL_MANT_DIG__ == 64
    memcpy(&f.m, &v, 8); memcpy(&f.se, (u8 *)&v + 8, 2);
#else
    u128 q, low, half = (u128)1 << 48; memcpy(&q, &v, 16);
    low = q & (((u128)1 << 49) - 1); q -= low;
    if (low > half || (low == half && (q >> 49 & 1))) q += (u128)1 << 49;
    f.se = q >> 112;
    f.m = ((u64)(q >> 49) & ~TOPBIT) | (f.se & 0x7fff ? TOPBIT : 0);
#endif
    return f;
}
static Fx unpack(F80 f) {
    Fx r = { f.m, (f.se & 0x7fff) - 16383, f.se >> 15, NUM, false };
    int e = f.se & 0x7fff;
    if (e == 0x7fff) r.k = !(f.m >> 63) ? JUNK : f.m == TOPBIT ? INF : f.m >> 62 & 1 ? QNAN : SNAN;
    else if (!e) {
        if (!f.m) r.k = ZERO;
        else { int z = __builtin_clzll(f.m); r.m <<= z; r.e = -16382 - z; r.den = true; }
    } else if (!(f.m >> 63)) r.k = JUNK;
    return r;
}
static inline F80 mk80(int s, int be, u64 m) { return (F80){ m, (u16)(s << 15 | be) }; }
static inline F80 x_zero(int s) { return mk80(s, 0, 0); }
static inline F80 x_inf(int s) { return mk80(s, 0x7fff, TOPBIT); }
static inline bool is_nan(int k) { return k >= QNAN; }

// Làm tròn m (bit 127 là 1) về prec bit theo FCW rồi đóng gói. bias quyết định khoảng số mũ. Trả về số mũ có bias.
static int round_x(Cpu *c, int s, int e, u128 m, int prec, int bias, u64 *out) {
    int rc = c->fcw >> 10 & 3, drop = 128 - prec, emin = 1 - bias;
    u128 unit = (u128)1 << drop, low, half = unit >> 1;
    bool tiny = e < emin;
#define UP(l, odd) (rc == 0 ? (l) > half || ((l) == half && (odd)) : (l) && rc == (s ? 1 : 2))
    if (tiny) { // tràn dưới tính sau khi làm tròn với số mũ không giới hạn
        low = m & (unit - 1);
        if (e == emin - 1 && UP(low, m >> drop & 1) && (m | (unit - 1)) == ~(u128)0) tiny = false;
        int k = emin - e;
        m = k > 127 ? 1 : m >> k | ((m << (128 - k)) != 0);
        e = emin;
    }
    low = m & (unit - 1); m -= low;
    bool up = UP(low, m >> drop & 1);
#undef UP
    if (low) c->fsw |= XPE | (tiny ? XUE : 0);
    if (up) { c->fsw |= C1; m += unit; if (!m) { m = (u128)1 << 127; e++; } }
    int be = e + bias, top = 2 * bias + 1;
    if (!(m >> 127)) be = 0;
    if (be >= top) {
        c->fsw |= XOE | XPE;
        bool inf = rc == 0 || rc == (s ? 1 : 2);
        if (inf) { c->fsw |= C1; *out = TOPBIT; return top; }
        c->fsw &= ~(u32)C1;
        *out = prec == 64 ? ~0ull : ~0ull << (64 - prec);
        return top - 1;
    }
    *out = (u64)(m >> 64);
    return be;
}
static F80 pack(Cpu *c, int s, int e, u128 m) { // m khác 0
    int hi = m >> 64 ? __builtin_clzll((u64)(m >> 64)) : 64 + __builtin_clzll((u64)m);
    static const u8 prec[4] = { 24, 64, 53, 64 };
    u64 out;
    int be = round_x(c, s, e - hi, m << hi, prec[c->fcw >> 8 & 3], 16383, &out);
    return mk80(s, be, out);
}
static F80 pack64(Cpu *c, int s, int e, u128 m) { // luôn 64 bit, bỏ qua PC của FCW
    u32 f = c->fcw; c->fcw |= 0x300; F80 r = pack(c, s, e, m); c->fcw = f; return r;
}
static F80 pick_nan(Cpu *c, F80 a, F80 b) { // ít nhất một bên là NaN
    int x = unpack(a).k, y = unpack(b).k;
    if (x == SNAN || y == SNAN || x == JUNK || y == JUNK) c->fsw |= XIE;
    if (x == JUNK || y == JUNK) return indef;
    F80 r;
    if (!is_nan(y)) r = a;
    else if (!is_nan(x)) r = b;
    else if (x != y) r = x == QNAN ? a : b;
    else if (a.m != b.m) r = a.m > b.m ? a : b;
    else r = a.se >> 15 ? b : a;
    r.m |= 1ull << 62;
    return r;
}
static F80 invalid(Cpu *c) { c->fsw |= XIE; return indef; }

static F80 x_add(Cpu *c, F80 a, F80 b, bool neg) { // a + b hoặc a - b
    Fx x = unpack(a), y = unpack(b);
    if (is_nan(x.k) || is_nan(y.k)) return pick_nan(c, a, b);
    if (x.den || y.den) c->fsw |= XDE;
    y.s ^= neg;
    if (x.k == INF || y.k == INF) return x.k == y.k && x.s != y.s ? invalid(c) : x_inf(x.k == INF ? x.s : y.s);
    int down = (c->fcw >> 10 & 3) == 1;
    if (x.k == ZERO && y.k == ZERO) return x_zero(x.s == y.s ? x.s : down);
    if (x.k == ZERO) return pack(c, y.s, y.e, (u128)y.m << 64);
    if (y.k == ZERO) return pack(c, x.s, x.e, (u128)x.m << 64);
    if (y.e > x.e || (y.e == x.e && y.m > x.m)) { Fx t = x; x = y; y = t; }
    u128 p = (u128)x.m << 63, q = (u128)y.m << 63;
    int d = x.e - y.e;
    if (d) q = d > 126 ? 1 : q >> d | ((q << (128 - d)) != 0);
    p = x.s == y.s ? p + q : p - q;
    if (!p) return x_zero(down);
    return pack(c, x.s, x.e + 1, p);
}
static F80 x_mul(Cpu *c, F80 a, F80 b) {
    Fx x = unpack(a), y = unpack(b);
    if (is_nan(x.k) || is_nan(y.k)) return pick_nan(c, a, b);
    int s = x.s ^ y.s;
    if ((x.k == INF && y.k == ZERO) || (x.k == ZERO && y.k == INF)) return invalid(c);
    if (x.den || y.den) c->fsw |= XDE;
    if (x.k == INF || y.k == INF) return x_inf(s);
    if (x.k == ZERO || y.k == ZERO) return x_zero(s);
    return pack(c, s, x.e + y.e + 1, (u128)x.m * y.m);
}
static F80 x_div(Cpu *c, F80 a, F80 b) {
    Fx x = unpack(a), y = unpack(b);
    if (is_nan(x.k) || is_nan(y.k)) return pick_nan(c, a, b);
    int s = x.s ^ y.s;
    if ((x.k == INF && y.k == INF) || (x.k == ZERO && y.k == ZERO)) return invalid(c);
    if (y.k == ZERO && x.k != INF) { c->fsw |= XZE; return x_inf(s); }
    if (x.den || y.den) c->fsw |= XDE;
    if (x.k == INF) return x_inf(s);
    if (x.k == ZERO || y.k == INF) return x_zero(s);
    bool lt = x.m < y.m;
    u128 num = (u128)x.m << (lt ? 64 : 63);
    u64 q = (u64)(num / y.m), r = (u64)(num % y.m);
    u128 more = (u128)r << 64;
    u64 q2 = (u64)(more / y.m);
    return pack(c, s, x.e - y.e - lt, (u128)q << 64 | q2 | (more % y.m != 0));
}
static F80 x_sqrt(Cpu *c, F80 a) {
    Fx x = unpack(a);
    if (is_nan(x.k)) return pick_nan(c, a, a);
    if (x.k == ZERO) return a;
    if (x.s) return invalid(c);
    if (x.den) c->fsw |= XDE;
    if (x.k == INF) return a;
    int odd = x.e & 1, e = (x.e - odd) / 2;
    u128 n = (u128)x.m << (63 + odd), rem = n, root = 0, bit = (u128)1 << 126;
    while (bit) { if (rem >= root + bit) { rem -= root + bit; root = (root >> 1) + bit; } else root >>= 1; bit >>= 2; }
    return pack(c, 0, e, root << 64 | (u128)(rem > root) << 63 | (rem != 0));
}
static F80 x_arith(Cpu *c, int op, F80 a, F80 b) { // op: số trong ModRM. a là ST0
    switch (op) {
    case 0: return x_add(c, a, b, false);
    case 1: return x_mul(c, a, b);
    case 4: return x_add(c, a, b, true);
    case 5: return x_add(c, b, a, true);
    case 6: return x_div(c, a, b);
    default: return x_div(c, b, a);
    }
}
static int x_cmp(Cpu *c, F80 a, F80 b, bool quiet) { // 0 lớn hơn, 1 nhỏ hơn, 2 bằng, 3 không so được
    Fx x = unpack(a), y = unpack(b);
    if (is_nan(x.k) || is_nan(y.k)) { if (!quiet || x.k > QNAN || y.k > QNAN) c->fsw |= XIE; return 3; }
    if (x.den || y.den) c->fsw |= XDE;
    if (x.k == ZERO && y.k == ZERO) return 2;
    int sx_ = x.k == ZERO ? 0 : x.s ? -1 : 1, sy = y.k == ZERO ? 0 : y.s ? -1 : 1;
    if (sx_ != sy) return sx_ < sy;
    if (x.k == INF || y.k == INF) { if (x.k == y.k) return 2; return (y.k == INF) ^ (sx_ < 0); }
    if (x.e == y.e && x.m == y.m) return 2;
    return (x.e < y.e || (x.e == y.e && x.m < y.m)) ^ (sx_ < 0);
}

// Phần nguyên sau khi làm tròn. Trả về false nếu vượt 64 bit.
static bool x_int(Cpu *c, const Fx *x, int rc, u64 *out) {
    if (x->e > 63) return false;
    u128 v = (u128)x->m << 64, ip = 0, frac = 1, half = 2;
    if (x->e >= 0) { ip = v >> (127 - x->e); frac = v & (((u128)1 << (127 - x->e)) - 1); half = (u128)1 << (126 - x->e); }
    else if (x->e == -1) { frac = v; half = (u128)1 << 127; }
    bool up = rc == 0 ? frac > half || (frac == half && (ip & 1)) : frac && rc == (x->s ? 1 : 2);
    if (frac) c->fsw |= XPE;
    if (up) { ip++; c->fsw |= C1; }
    *out = (u64)ip;
    return ip >> 64 == 0;
}
static u64 x_to_int(Cpu *c, F80 a, int n, bool cut) {
    Fx x = unpack(a);
    u64 v = 0, lim = 1ull << (8 * n - 1), bad = lim;
    u32 keep = c->fsw;
    if (x.k == ZERO) return 0;
    if (x.k != NUM || !x_int(c, &x, cut ? 3 : c->fcw >> 10 & 3, &v) || v > lim - (x.s ? 0 : 1)) { c->fsw = keep | XIE; return n == 8 ? bad : (u64)sx(bad, n); }
    return x.s ? -v : v;
}
static F80 int_x(i64 v) {
    if (!v) return x_zero(0);
    u64 m = v < 0 ? -(u64)v : (u64)v; int z = __builtin_clzll(m);
    return mk80(v < 0, 16383 + 63 - z, m << z);
}
static F80 x_rndint(Cpu *c, F80 a) {
    Fx x = unpack(a);
    if (is_nan(x.k)) return pick_nan(c, a, a);
    if (x.k != NUM || x.e >= 63) return a;
    if (x.den) c->fsw |= XDE;
    u64 v; x_int(c, &x, c->fcw >> 10 & 3, &v);
    F80 r = int_x((i64)v); // v <= 2^63
    if (v >> 63) r = mk80(0, 16383 + 63, v);
    r.se |= x.s << 15;
    return r;
}
static F80 wide(Cpu *c, u64 bits, int n, bool load) { // float hoặc double sang 80 bit, luôn đúng tuyệt đối
    int fb = n == 4 ? 23 : 52, bias = n == 4 ? 127 : 1023, top = 2 * bias + 1;
    int s = bits >> (8 * n - 1) & 1, be = bits >> fb & top;
    u64 fr = bits & ((1ull << fb) - 1), m = fr << (63 - fb);
    if (be == top) {
        if (!fr) return x_inf(s);
        if (load && !(m >> 62 & 1)) { c->fsw |= XIE; m |= 1ull << 62; }
        return mk80(s, 0x7fff, m | TOPBIT);
    }
    if (be) return mk80(s, be - bias + 16383, m | TOPBIT);
    if (!fr) return x_zero(s);
    int z = __builtin_clzll(m);
    c->fsw |= XDE;
    return mk80(s, 1 - bias - z + 16383, m << z);
}
static u64 narrow(Cpu *c, F80 a, int n) { // chiều ngược lại, có làm tròn
    Fx x = unpack(a);
    int fb = n == 4 ? 23 : 52, bias = n == 4 ? 127 : 1023, be;
    u64 m = 0;
    if (x.k == JUNK) { c->fsw |= XIE; a = indef; x.s = 1; }
    if (is_nan(x.k)) { if (x.k == SNAN) c->fsw |= XIE; be = 2 * bias + 1; m = a.m | 1ull << 62; }
    else if (x.k == ZERO) be = 0;
    else if (x.k == INF) be = 2 * bias + 1;
    else be = round_x(c, x.s, x.e, (u128)x.m << 64, fb + 1, bias, &m);
    return (u64)x.s << (8 * n - 1) | (u64)be << fb | (m & ~TOPBIT) >> (63 - fb);
}
static F80 ld80(u64 p) { F80 f; f.m = ld(p, 8); f.se = ld(p + 8, 2); return f; }
static void sto80(u64 p, F80 f) { sto(p, 8, f.m); sto(p + 8, 2, f.se); }

void x87_reset(Cpu *c) { c->fcw = 0x37f; c->fsw = 0; c->ftop = 0; c->ftag = 0; }

static inline int phys(const Cpu *c, int i) { return (c->ftop + i) & 7; }
static inline bool full(const Cpu *c, int i) { return c->ftag >> phys(c, i) & 1; }
static F80 get(Cpu *c, int i) { return f80_get(c, phys(c, i)); }
static void put(Cpu *c, int i, F80 v) { int r = phys(c, i); c->st[r] = f80_ld(v); c->ftag |= 1u << r; }
static void pop(Cpu *c) { c->ftag &= ~(1u << c->ftop); c->ftop = (c->ftop + 1) & 7; }
static void push(Cpu *c, F80 v) {
    c->ftop = (c->ftop - 1) & 7;
    if (full(c, 0)) { c->fsw |= XIE | XSF | C1; v = indef; }
    put(c, 0, v);
}
static bool empty(Cpu *c, int i) { if (full(c, i)) return false; c->fsw = (c->fsw & ~(u32)C1) | XIE | XSF; return true; }
static u32 status(const Cpu *c) {
    u32 s = (c->fsw & 0x477f) | c->ftop << 11;
    return s & ~c->fcw & 0x3f ? s | 0x8080 : s;
}
static void set_status(Cpu *c, u32 v) { c->fsw = v & 0x477f; c->ftop = v >> 11 & 7; }
static u32 full_tags(const Cpu *c) { // mỗi thanh 2 bit: 0 thường, 1 số 0, 2 đặc biệt, 3 trống
    u32 t = 0;
    for (int r = 0; r < 8; r++) {
        F80 f = f80_get(c, r); int e = f.se & 0x7fff;
        u32 k = !(c->ftag >> r & 1) ? 3 : !e && !f.m ? 1 : !e || e == 0x7fff || !(f.m >> 63) ? 2 : 0;
        t |= k << 2 * r;
    }
    return t;
}
static void store_env(Cpu *c, u64 p) {
    u32 w[7] = { c->fcw | 0xffff0000u, status(c) | 0xffff0000u, full_tags(c) | 0xffff0000u, 0, 0, 0, 0xffff0000u };
    for (int k = 0; k < 7; k++) sto(p + 4 * k, 4, w[k]);
    c->fcw |= 0x3f;
}
static void load_env(Cpu *c, u64 p) {
    c->fcw = (ld(p, 2) & 0x1f7f) | 0x40; set_status(c, ld(p + 4, 2));
    u32 t = ld(p + 8, 2);
    c->ftag = 0;
    for (int r = 0; r < 8; r++) if ((t >> 2 * r & 3) != 3) c->ftag |= 1u << r;
}
static void fxsave(Cpu *c, u64 p) {
    u8 b[512] = { 0 };
    u16 h[2] = { c->fcw, status(c) }; u32 mx[2] = { get_mxcsr(c), 0xffff };
    memcpy(b, h, 4); b[4] = c->ftag; memcpy(b + 24, mx, 8);
    for (int k = 0; k < 8; k++) { F80 f = get(c, k); memcpy(b + 32 + 16 * k, &f.m, 8); memcpy(b + 40 + 16 * k, &f.se, 2); }
    memcpy(b + 160, c->x, 256);
    memcpy((void *)p, b, 416); // 96 byte cuối dành cho hệ điều hành, CPU không ghi
}
static void fxrstor(Cpu *c, u64 p) {
    c->fcw = (ld(p, 2) & 0x1f7f) | 0x40; set_status(c, ld(p + 2, 2));
    for (int k = 0; k < 8; k++) put(c, k, ld80(p + 32 + 16 * k));
    c->ftag = ld(p + 4, 1);
    memcpy(c->x, (void *)(p + 160), 256);
    set_mxcsr(c, ld(p + 24, 4));
}
static void set_cc(Cpu *c, int r) { static const u16 t[4] = { 0, C0, C3, C0 | C2 | C3 }; c->fsw = (c->fsw & ~(u32)(C0 | C1 | C2 | C3)) | t[r]; }

static F80 x_math(Cpu *c, long double v, bool in_nan) { // kết quả của libm
    if (v != v && !in_nan) return invalid(c);
    F80 r = ld_f80(v);
    c->fsw |= XPE;
    return r;
}
static F80 x_prem(Cpu *c, F80 a, F80 b, bool nearest) {
    Fx x = unpack(a), y = unpack(b);
    c->fsw &= ~(u32)(C1 | C2);
    if (is_nan(x.k) || is_nan(y.k)) return pick_nan(c, a, b);
    if (x.k == INF || y.k == ZERO) return invalid(c);
    if (x.den || y.den) c->fsw |= XDE;
    c->fsw &= ~(u32)(C0 | C3);
    if (x.k == ZERO || y.k == INF) return a;
    int d = x.e - y.e;
    u64 q, r; int e = y.e;
    if (d < 0) {
        if (!nearest || d < -1 || x.m <= y.m) return a;       // |x| <= |y| / 2: thương làm tròn bằng 0
        c->fsw |= C1;                                         // thương bằng 1: x - y, tính ở số mũ của x
        return pack64(c, !x.s, x.e, (((u128)y.m << 1) - x.m) << 64);
    }
    q = x.m >= y.m; r = q ? x.m - y.m : x.m;
    while (d) { int k = d > 64 ? 64 : d; u128 t = (u128)r << k; q = (u64)(t / y.m) | (k < 64 ? q << k : 0); r = (u64)(t % y.m); d -= k; }
    int s = x.s;
    if (nearest && r) {
        u128 two = (u128)r << 1;
        if (two > y.m || (two == y.m && (q & 1))) { r = y.m - r; s = !s; q++; }
    }
    c->fsw |= (q & 1 ? C1 : 0) | (q & 2 ? C3 : 0) | (q & 4 ? C0 : 0);
    if (!r) return x_zero(x.s);
    return pack64(c, s, e, (u128)r << 64);
}
static F80 x_scale(Cpu *c, F80 a, F80 b) {
    Fx x = unpack(a), y = unpack(b);
    if (is_nan(x.k) || is_nan(y.k)) return pick_nan(c, a, b);
    if (y.k == INF) {
        if (y.s ? x.k == INF : x.k == ZERO) return invalid(c);
        return y.s ? x_zero(x.s) : x_inf(x.s);
    }
    if (x.den || y.den) c->fsw |= XDE;
    if (x.k != NUM || y.k == ZERO || y.e < 0) return a;
    int n = y.e > 16 ? 1 << 17 : (int)(y.m >> (63 - y.e));
    return pack64(c, x.s, x.e + (y.s ? -n : n), (u128)x.m << 64);
}

static void x87_reg(Cpu *c, const Insn *i) {
    int g = i->modrm >> 3 & 7, k = i->modrm & 7, esc = i->esc & 7;
    F80 a, b;
    // Số học hai thanh ghi: D8 ghi ST0, DC ghi ST(i), DE ghi ST(i) rồi bỏ ST0. Phép so sánh cũng nằm ở đây.
    if (esc == 0 || esc == 4 || (esc == 6 && g != 2 && g != 3)) {
        if (g == 2 || g == 3) goto compare;
        c->fsw &= ~(u32)C1;
        F80 r = indef;
        bool e0 = empty(c, 0), ek = empty(c, k);
        if (!e0 && !ek) r = x_arith(c, g, get(c, 0), get(c, k));
        put(c, esc ? k : 0, r);
        if (esc == 6) pop(c);
        return;
    }
    if (0) {
    compare:
        c->fsw &= ~(u32)C1;
        { bool e0 = empty(c, 0), ek = empty(c, k); set_cc(c, e0 || ek ? 3 : x_cmp(c, get(c, 0), get(c, k), false)); }
        if (g == 3) pop(c);
        return;
    }
    switch (i->esc << 8 | i->modrm) {
    case 0xd9d0: return;                                                                            // FNOP
    case 0xd9e0: case 0xd9e1: c->fsw &= ~(u32)C1; if (empty(c, 0)) { put(c, 0, indef); return; } a = get(c, 0); a.se = i->modrm == 0xe0 ? a.se ^ 0x8000 : a.se & 0x7fff; put(c, 0, a); return;
    case 0xd9e4: set_cc(c, empty(c, 0) ? 3 : x_cmp(c, get(c, 0), x_zero(0), false)); return;        // FTST
    case 0xd9e5: { // FXAM
        a = get(c, 0); Fx x = unpack(a); int e = a.se & 0x7fff;
        u32 t = !full(c, 0) ? C3 | C0 : x.k == JUNK ? 0 : x.k == ZERO ? C3 : x.k == INF ? C2 | C0 : is_nan(x.k) ? C0 : !e ? C3 | C2 : C2;
        c->fsw = (c->fsw & ~(u32)(C0 | C1 | C2 | C3)) | t | (a.se >> 15 ? C1 : 0);
        return;
    }
    case 0xd9e8: case 0xd9e9: case 0xd9ea: case 0xd9eb: case 0xd9ec: case 0xd9ed: case 0xd9ee: { // hằng số, làm tròn theo RC
        static const struct { u64 m; u16 se; u8 up; } t[7] = { // m cắt cụt; up: phần bỏ đi lớn hơn nửa đơn vị
            { TOPBIT, 0x3fff, 2 }, { 0xd49a784bcd1b8afeull, 0x4000, 0 }, { 0xb8aa3b295c17f0bbull, 0x3fff, 1 }, { 0xc90fdaa22168c234ull, 0x4000, 1 },
            { 0x9a209a84fbcff798ull, 0x3ffd, 1 }, { 0xb17217f7d1cf79abull, 0x3ffe, 1 }, { 0, 0, 2 } };
        int n = k, rc = c->fcw >> 10 & 3;
        c->fsw &= ~(u32)C1;
        push(c, (F80){ t[n].m + (t[n].up == 2 ? 0 : rc == 0 ? t[n].up : rc == 2), t[n].se });
        return;
    }
    case 0xd9f6: c->fsw &= ~(u32)C1; c->ftop = (c->ftop - 1) & 7; return;
    case 0xd9f7: c->fsw &= ~(u32)C1; c->ftop = (c->ftop + 1) & 7; return;
    case 0xdbe2: c->fsw &= ~0xffu; return;                                                          // FNCLEX
    case 0xdbe3: x87_reset(c); return;                                                              // FNINIT
    case 0xdbe0: case 0xdbe1: case 0xdbe4: return;                                                  // lệnh thời 8087 và 287, nay không làm gì
    case 0xdfe0: wr(c, K_R, RAX, 2, status(c)); return;
    case 0xdae9: case 0xded9: { bool q = i->esc == 0xda; c->fsw &= ~(u32)C1; bool e0 = empty(c, 0), e1 = empty(c, 1); set_cc(c, e0 || e1 ? 3 : x_cmp(c, get(c, 0), get(c, 1), q)); pop(c); pop(c); return; }
    }
    if (i->esc == 0xd9 && i->modrm >= 0xf0) {
        c->fsw &= ~(u32)C1;
        int op = i->modrm & 15;
        bool two = op == 1 || op == 3 || op == 5 || op == 8 || op == 9 || op == 13, pops = op == 1 || op == 3 || op == 9;
        bool e0 = empty(c, 0), e1 = two && empty(c, 1);
        a = get(c, 0); b = get(c, 1);
        F80 r = indef, r2 = indef;
        bool trig = op == 2 || op == 11 || op == 14 || op == 15, extra = op == 2 || op == 4 || op == 11;
        if (e0 || e1) { if (trig || op == 5 || op == 8) c->fsw &= ~(u32)C2; }
        else if (extra && full(c, 7)) { if (trig) c->fsw &= ~(u32)C2; }                             // hết chỗ cho kết quả thứ hai: cả hai đều hỏng
        else {
            Fx x = unpack(a), y = unpack(b);
            long double lx = f80_ld(a), ly = f80_ld(b);
            bool n1 = is_nan(x.k), n2 = two && is_nan(y.k);
            if (trig) {
                if (x.k == NUM && x.e >= 63) { c->fsw |= C2; return; } // quá lớn: để nguyên, báo C2
                c->fsw &= ~(u32)C2;
            }
            if (op == 5) r = x_prem(c, a, b, true);
            else if (op == 8) r = x_prem(c, a, b, false);
            else if (op == 10) r = x_sqrt(c, a);
            else if (op == 12) r = x_rndint(c, a);
            else if (op == 13) r = x_scale(c, a, b);
            else if (n1 || n2) r = r2 = pick_nan(c, a, two ? b : a);
            else if (op == 4) { // FXTRACT
                if (x.den) c->fsw |= XDE;
                if (x.k == ZERO) { c->fsw |= XZE; r = x_inf(1); r2 = a; }
                else if (x.k == INF) { r = x_inf(0); r2 = a; }
                else { r = int_x(x.e); r2 = mk80(x.s, 16383, x.m); }
            } else {
                if (x.den || (two && y.den)) c->fsw |= XDE;
                switch (op) {
                case 0: r = x.k == ZERO ? a : x_math(c, expm1l(lx * 0.693147180559945309417232121458176568L), false); break;
                case 1:
                    if (x.k == ZERO && y.k != ZERO && y.k != INF) c->fsw |= XZE;
                    if (x.k != ZERO && x.s) r = invalid(c);
                    else r = x_math(c, ly * log2l(lx), false);
                    break;
                case 9: r = x_math(c, ly * (log1pl(lx) * 1.442695040888963407359924681001892137L), false); break;
                case 3: r = x_math(c, atan2l(ly, lx), false); break;
                case 2: r = x.k == INF ? invalid(c) : x.k == ZERO ? a : x_math(c, tanl(lx), false); r2 = x.k == INF ? indef : mk80(0, 0x3fff, TOPBIT); break;
                case 14: r = x.k == INF ? invalid(c) : x.k == ZERO ? a : x_math(c, sinl(lx), false); break;
                case 15: r = x.k == INF ? invalid(c) : x_math(c, cosl(lx), false); break;
                case 11: r = x.k == INF ? invalid(c) : x.k == ZERO ? a : x_math(c, sinl(lx), false); r2 = x.k == INF ? indef : x_math(c, cosl(lx), false); break;
                }
            }
        }
        if (pops) { put(c, 1, r); pop(c); }
        else { put(c, 0, r); if (extra) push(c, r2); if (e0) c->fsw &= ~(u32)C1; }
        return;
    }
    switch (esc << 3 | g) {
    case 010: c->fsw &= ~(u32)C1; { bool e = empty(c, k); push(c, e ? indef : get(c, k)); if (e) c->fsw &= ~(u32)C1; } return; // FLD ST(i)
    case 011: case 051: case 071: // FXCH
        c->fsw &= ~(u32)C1;
        a = empty(c, 0) ? indef : get(c, 0); b = empty(c, k) ? indef : get(c, k);
        put(c, 0, b); put(c, k, a); if (!k) put(c, 0, a);
        return;
    case 020: case 021: case 022: case 023: case 030: case 031: case 032: case 033: { // FCMOVcc
        static const u8 cc[4] = { 2, 4, 6, 10 };
        bool e0 = empty(c, 0), ek = empty(c, k), take = cpu_cond(c, cc[g] ^ (esc == 3));
        if (e0 || ek) put(c, 0, indef); else if (take) put(c, 0, get(c, k));
        return;
    }
    case 035: case 036: case 075: case 076: { // F(U)COMI(P)
        bool e0 = empty(c, 0), ek = empty(c, k);
        int r = e0 || ek ? 3 : x_cmp(c, get(c, 0), get(c, k), g == 5);
        comis(c, r == 1, r == 2, r == 3);
        if (esc == 7) pop(c);
        return;
    }
    case 050: c->fsw &= ~(u32)C1; c->ftag &= ~(1u << phys(c, k)); return;                 // FFREE
    case 070: c->fsw &= ~(u32)C1; c->ftag &= ~(1u << phys(c, k)); pop(c); return;         // FFREEP
    case 013: case 052: case 053: case 072: case 073:                 // FST, FSTP ST(i)
        c->fsw &= ~(u32)C1;
        put(c, k, empty(c, 0) ? indef : get(c, 0));
        if (esc << 3 != 050 || g == 3) pop(c);
        return;
    case 054: case 055: case 062: case 063: { // FUCOM(P), và FCOMP viết kiểu DE
        c->fsw &= ~(u32)C1;
        bool e0 = empty(c, 0), ek = empty(c, k);
        set_cc(c, e0 || ek ? 3 : x_cmp(c, get(c, 0), get(c, k), esc == 5));
        if ((esc << 3 | g) != 054) pop(c);
        return;
    }
    }
    die("lệnh x87 chưa hỗ trợ: %02x %02x tại %#llx", i->esc, i->modrm, (unsigned long long)c->rip);
}

static void x87_mem(Cpu *c, const Insn *i, u64 p) {
    int g = i->modrm >> 3 & 7, esc = i->esc & 7;
    F80 a;
    if (!(esc & 1)) { // số học với bộ nhớ: float, int32, double, int16
        c->fsw &= ~(u32)C1;
        bool e = empty(c, 0);
        F80 b;
        u32 keep = c->fsw;
        switch (esc) { case 0: b = wide(c, ld(p, 4), 4, false); break; case 2: b = int_x((i32)ld(p, 4)); break; case 4: b = wide(c, ld(p, 8), 8, false); break; default: b = int_x((i16)ld(p, 2)); }
        bool den = (c->fsw & ~keep & XDE) || (esc != 2 && esc != 6 && unpack(b).k == NUM && (esc == 0 ? !(ld(p, 4) & 0x7f800000) : !(ld(p, 8) >> 52 & 0x7ff)));
        c->fsw = keep;
        a = get(c, 0);
        int ka = unpack(a).k, kb = unpack(b).k;
        if (g == 2 || g == 3) {
            if (den && !e && !is_nan(ka)) c->fsw |= XDE;
            set_cc(c, e ? 3 : x_cmp(c, a, b, false));
            if (g == 3) pop(c);
            return;
        }
        F80 r = e ? indef : x_arith(c, g, a, b);
        if (den && !e && !is_nan(ka) && !is_nan(kb) && !(c->fsw & ~keep & (XIE | XZE))) c->fsw |= XDE;
        put(c, 0, r);
        return;
    }
    switch (esc << 3 | g) {
    case 010: case 050: { int n = esc == 1 ? 4 : 8; u64 v = ld(p, n); c->fsw &= ~(u32)C1; u32 f = c->fsw; a = wide(c, v, n, true); if (full(c, 7)) c->fsw = f; push(c, a); return; }
    case 012: case 013: case 052: case 053: {
        int n = esc == 1 ? 4 : 8;
        c->fsw &= ~(u32)C1;
        sto(p, n, narrow(c, empty(c, 0) ? indef : get(c, 0), n));
        if (g == 3) pop(c);
        return;
    }
    case 014: load_env(c, p); return;
    case 015: c->fcw = (ld(p, 2) & 0x1f7f) | 0x40; return;
    case 016: store_env(c, p); return;
    case 017: sto(p, 2, c->fcw); return;
    case 030: case 070: case 075: a = int_x(esc == 3 ? (i32)ld(p, 4) : g ? (i64)ld(p, 8) : (i16)ld(p, 2)); c->fsw &= ~(u32)C1; push(c, a); return;
    case 031: case 032: case 033: case 051: case 071: case 072: case 073: case 077: { // FISTTP, FIST, FISTP
        int n = esc == 3 ? 4 : esc == 5 || g == 7 ? 8 : 2;
        c->fsw &= ~(u32)C1;
        u64 v = empty(c, 0) ? 1ull << (8 * n - 1) : x_to_int(c, get(c, 0), n, g == 1);
        sto(p, n, v);
        if (g != 2) pop(c);
        return;
    }
    case 035: a = ld80(p); c->fsw &= ~(u32)C1; push(c, a); return;
    case 037: c->fsw &= ~(u32)C1; sto80(p, empty(c, 0) ? indef : get(c, 0)); pop(c); return;
    case 054: { load_env(c, p); u32 t = c->ftag; for (int k = 0; k < 8; k++) put(c, k, ld80(p + 28 + 10 * k)); c->ftag = t; return; }
    case 056: store_env(c, p); for (int k = 0; k < 8; k++) sto80(p + 28 + 10 * k, get(c, k)); x87_reset(c); return;
    case 057: sto(p, 2, status(c)); return;
    case 074: { // FBLD: 18 chữ số BCD
        u64 v = 0;
        for (int k = 8; k >= 0; k--) { u8 b = ld(p + k, 1); v = v * 100 + (b >> 4) * 10 + (b & 15); }
        a = int_x((i64)v); a.se |= (ld(p + 9, 1) >> 7) << 15;
        c->fsw &= ~(u32)C1; push(c, a);
        return;
    }
    case 076: { // FBSTP
        c->fsw &= ~(u32)C1;
        u64 v = 0; bool e = empty(c, 0); a = get(c, 0); Fx x = unpack(a);
        u32 keep = c->fsw;
        bool ok = !e && (x.k == ZERO || (x.k == NUM && x_int(c, &x, c->fcw >> 10 & 3, &v) && v < 1000000000000000000ull));
        if (!ok) { c->fsw = keep | XIE; sto(p, 8, 0xc000000000000000ull); sto(p + 8, 2, 0xffff); }
        else { for (int k = 0; k < 9; k++) { sto(p + k, 1, v / 10 % 10 << 4 | v % 10); v /= 100; } sto(p + 9, 1, x.s << 7); }
        pop(c);
        return;
    }
    }
    die("lệnh x87 chưa hỗ trợ: %02x /%d tại %#llx", i->esc, g, (unsigned long long)c->rip);
}

// ---------------------------------------------------------------- SSE

static void sse(Cpu *c, const Insn *i, u64 p) {
    V128 s, *D = &c->x[i->d];
    int op = i->op, n = i->size;
    // Nguồn: XMM, bộ nhớ (thiếu thì bù 0), hoặc hằng số của lệnh dịch bit.
    if (i->sk == K_X) s = c->x[i->s];
    else {
        s = (V128){ .q = { 0, 0 } };
        if (i->sk == K_M) { if (i->msize == 16) s = ld16(p); else s.q[0] = ld(p, i->msize); }
        else if (i->sk == K_R) s.q[0] = rr(c, K_R, i->s, n);
        else if (i->sk == K_I) s.q[0] = i->imm;
    }
    V128 d = i->dk == K_X ? *D : (V128){ .q = { 0, 0 } }, r = d;
    u32 imm = i->imm;
#define EACH(F, N, E) do { for (int k = 0; k < (N); k++) r.F[k] = (E); } while (0)
    switch (op) {
    // ---- chép
    case O_V_MOV: if (i->dk == K_M) { sto16(p, &s); return; } r = s; break;
    case O_V_MOVSS: if (i->dk == K_M) { sto(p, 4, s.d[0]); return; } if (i->sk == K_M) r = s; else r.d[0] = s.d[0]; break;
    case O_V_MOVSD: if (i->dk == K_M) { sto(p, 8, s.q[0]); return; } if (i->sk == K_M) r = s; else r.q[0] = s.q[0]; break;
    case O_V_MOVQ: if (i->dk == K_M) { sto(p, 8, s.q[0]); return; } r.q[0] = s.q[0]; r.q[1] = 0; break;
    case O_V_MOVD:
        if (i->dk == K_M) { sto(p, n, s.q[0]); return; }
        if (i->dk == K_R) { wr(c, K_R, i->d, n, s.q[0]); return; }
        r.q[0] = zx(s.q[0], n); r.q[1] = 0; break;
    case O_V_LOADL: r.q[0] = i->sk == K_M ? s.q[0] : s.q[1]; break; // dạng thanh ghi là MOVHLPS
    case O_V_LOADH: r.q[1] = s.q[0]; break;
    case O_V_STOREL: sto(p, 8, s.q[0]); return;
    case O_V_STOREH: sto(p, 8, s.q[1]); return;
    case O_V_MOVSLDUP: EACH(d, 4, s.d[k & 2]); break;
    case O_V_MOVSHDUP: EACH(d, 4, s.d[k | 1]); break;
    case O_V_MOVDDUP: r.q[0] = r.q[1] = s.q[0]; break;
    case O_V_MASKMOV: { u64 a = (i->a32 ? (u32)c->r[RDI] : c->r[RDI]) + seg_base(c, i); for (int k = 0; k < 16; k++) if (s.b[k] >> 7) sto(a + k, 1, d.b[k]); return; }

    // ---- số thực
#define FP(N, f) \
    case O_V_##N##PS: EACH(d, 4, f##32(d.d[k], s.d[k])); break; \
    case O_V_##N##PD: EACH(q, 2, f##64(d.q[k], s.q[k])); break; \
    case O_V_##N##SS: r.d[0] = f##32(d.d[0], s.d[0]); break; \
    case O_V_##N##SD: r.q[0] = f##64(d.q[0], s.q[0]); break;
    FP(ADD, add) FP(MUL, mul) FP(SUB, sub) FP(DIV, div) FP(SQRT, sqrt)
#undef FP
// DAZ: số chưa chuẩn hoá được coi là 0, nên MIN và MAX cũng trả về 0 chứ không trả lại mẫu bit cũ.
#define FP(N, f) \
    case O_V_##N##PS: EACH(d, 4, daz32(c, f##32(d.d[k], s.d[k]))); break; \
    case O_V_##N##PD: EACH(q, 2, daz64(c, f##64(d.q[k], s.q[k]))); break; \
    case O_V_##N##SS: r.d[0] = daz32(c, f##32(d.d[0], s.d[0])); break; \
    case O_V_##N##SD: r.q[0] = daz64(c, f##64(d.q[0], s.q[0])); break;
    FP(MIN, min) FP(MAX, max)
#undef FP
    case O_V_CMPPS: EACH(d, 4, cmp32(d.d[k], s.d[k], imm)); break;
    case O_V_CMPPD: EACH(q, 2, cmp64(d.q[k], s.q[k], imm)); break;
    case O_V_CMPSS: r.d[0] = cmp32(d.d[0], s.d[0], imm); break;
    case O_V_CMPSD: r.q[0] = cmp64(d.q[0], s.q[0], imm); break;
    case O_V_RSQRTPS: EACH(d, 4, rsqrt32(0, s.d[k])); break;
    case O_V_RSQRTSS: r.d[0] = rsqrt32(0, s.d[0]); break;
    case O_V_RCPPS: EACH(d, 4, rcp32(0, s.d[k])); break;
    case O_V_RCPSS: r.d[0] = rcp32(0, s.d[0]); break;
    case O_V_AND: EACH(q, 2, d.q[k] & s.q[k]); break;
    case O_V_ANDN: EACH(q, 2, ~d.q[k] & s.q[k]); break;
    case O_V_OR: EACH(q, 2, d.q[k] | s.q[k]); break;
    case O_V_XOR: EACH(q, 2, d.q[k] ^ s.q[k]); break;
    case O_V_COMISS: { float a = d.f[0], b = s.f[0]; comis(c, a < b, a == b, a != a || b != b); return; }
    case O_V_COMISD: { double a = d.g[0], b = s.g[0]; comis(c, a < b, a == b, a != a || b != b); return; }
    case O_V_SI2SS: r.f[0] = n == 8 ? (float)s.sq[0] : (float)s.sd[0]; break;
    case O_V_SI2SD: r.g[0] = n == 8 ? (double)s.sq[0] : (double)s.sd[0]; break;
    case O_V_TSS2SI: wr(c, K_R, i->d, n, d2i(s.f[0], n, true)); return;
    case O_V_TSD2SI: wr(c, K_R, i->d, n, d2i(s.g[0], n, true)); return;
    case O_V_SS2SI: wr(c, K_R, i->d, n, d2i(s.f[0], n, false)); return;
    case O_V_SD2SI: wr(c, K_R, i->d, n, d2i(s.g[0], n, false)); return;
    case O_V_PS2PD: { double a = s.f[0], b = s.f[1]; r.g[0] = a; r.g[1] = b; break; }
    case O_V_PD2PS: r.f[0] = (float)s.g[0]; r.f[1] = (float)s.g[1]; r.q[1] = 0; break;
    case O_V_SS2SD: r.g[0] = s.f[0]; break;
    case O_V_SD2SS: r.f[0] = (float)s.g[0]; break;
    case O_V_DQ2PS: EACH(f, 4, (float)s.sd[k]); break;
    case O_V_PS2DQ: EACH(d, 4, d2i(s.f[k], 4, false)); break;
    case O_V_TPS2DQ: EACH(d, 4, d2i(s.f[k], 4, true)); break;
    case O_V_DQ2PD: r.g[0] = s.sd[0]; r.g[1] = s.sd[1]; break;
    case O_V_PD2DQ: case O_V_TPD2DQ: r.d[0] = d2i(s.g[0], 4, op == O_V_TPD2DQ); r.d[1] = d2i(s.g[1], 4, op == O_V_TPD2DQ); r.q[1] = 0; break;
    case O_V_HADDPS: EACH(d, 4, k < 2 ? add32(d.d[2 * k], d.d[2 * k + 1]) : add32(s.d[2 * k - 4], s.d[2 * k - 3])); break;
    case O_V_HSUBPS: EACH(d, 4, k < 2 ? sub32(d.d[2 * k], d.d[2 * k + 1]) : sub32(s.d[2 * k - 4], s.d[2 * k - 3])); break;
    case O_V_HADDPD: r.q[0] = add64(d.q[0], d.q[1]); r.q[1] = add64(s.q[0], s.q[1]); break;
    case O_V_HSUBPD: r.q[0] = sub64(d.q[0], d.q[1]); r.q[1] = sub64(s.q[0], s.q[1]); break;
    case O_V_ADDSUBPS: EACH(d, 4, k & 1 ? add32(d.d[k], s.d[k]) : sub32(d.d[k], s.d[k])); break;
    case O_V_ADDSUBPD: r.q[0] = sub64(d.q[0], s.q[0]); r.q[1] = add64(d.q[1], s.q[1]); break;
    case O_V_ROUNDPS: EACH(d, 4, round32(c, s.d[k], imm)); break;
    case O_V_ROUNDPD: EACH(q, 2, round64(c, s.q[k], imm)); break;
    case O_V_ROUNDSS: r.d[0] = round32(c, s.d[0], imm); break;
    case O_V_ROUNDSD: r.q[0] = round64(c, s.q[0], imm); break;
    case O_V_DPPS: {
        u32 t[4];
        for (int k = 0; k < 4; k++) t[k] = imm >> (4 + k) & 1 ? mul32(d.d[k], s.d[k]) : 0;
        // Bốn ô chỉ khác nhau khi có nhiều NaN: mỗi ô cộng theo một thứ tự riêng.
        EACH(d, 4, imm >> k & 1 ? add32(add32(t[k ^ 1], t[k]), add32(t[k ^ 3], t[k ^ 2])) : 0);
        break;
    }
    case O_V_DPPD: { u64 t[2] = { imm & 0x10 ? mul64(d.q[0], s.q[0]) : 0, imm & 0x20 ? mul64(d.q[1], s.q[1]) : 0 }; EACH(q, 2, imm >> k & 1 ? add64(t[k], t[k ^ 1]) : 0); break; }

    // ---- xáo trộn
    case O_V_SHUFPS: r.d[0] = d.d[imm & 3]; r.d[1] = d.d[imm >> 2 & 3]; r.d[2] = s.d[imm >> 4 & 3]; r.d[3] = s.d[imm >> 6 & 3]; break;
    case O_V_SHUFPD: r.q[0] = d.q[imm & 1]; r.q[1] = s.q[imm >> 1 & 1]; break;
    case O_V_UNPCKLPS: EACH(d, 4, k & 1 ? s.d[k / 2] : d.d[k / 2]); break;
    case O_V_UNPCKHPS: EACH(d, 4, k & 1 ? s.d[2 + k / 2] : d.d[2 + k / 2]); break;
    case O_V_UNPCKLQ: r.q[1] = s.q[0]; break;
    case O_V_UNPCKHQ: r.q[0] = d.q[1]; r.q[1] = s.q[1]; break;
    case O_V_PUNPCKLBW: EACH(b, 16, k & 1 ? s.b[k / 2] : d.b[k / 2]); break;
    case O_V_PUNPCKHBW: EACH(b, 16, k & 1 ? s.b[8 + k / 2] : d.b[8 + k / 2]); break;
    case O_V_PUNPCKLWD: EACH(w, 8, k & 1 ? s.w[k / 2] : d.w[k / 2]); break;
    case O_V_PUNPCKHWD: EACH(w, 8, k & 1 ? s.w[4 + k / 2] : d.w[4 + k / 2]); break;
    case O_V_PSHUFD: EACH(d, 4, s.d[imm >> 2 * k & 3]); break;
    case O_V_PSHUFLW: r.q[1] = s.q[1]; EACH(w, 4, s.w[imm >> 2 * k & 3]); break;
    case O_V_PSHUFHW: r.q[0] = s.q[0]; for (int k = 0; k < 4; k++) r.w[4 + k] = s.w[4 + (imm >> 2 * k & 3)]; break;
    case O_V_PSHUFB: EACH(b, 16, s.b[k] >> 7 ? 0 : d.b[s.b[k] & 15]); break;
    case O_V_PALIGNR: { u8 t[48] = { 0 }; memcpy(t, &s, 16); memcpy(t + 16, &d, 16); if (imm >= 32) r = (V128){ .q = { 0, 0 } }; else memcpy(&r, t + imm, 16); break; }
    case O_V_BLENDPS: EACH(d, 4, imm >> k & 1 ? s.d[k] : d.d[k]); break;
    case O_V_BLENDPD: EACH(q, 2, imm >> k & 1 ? s.q[k] : d.q[k]); break;
    case O_V_PBLENDW: EACH(w, 8, imm >> k & 1 ? s.w[k] : d.w[k]); break;
    case O_V_PBLENDVB: EACH(b, 16, c->x[0].b[k] >> 7 ? s.b[k] : d.b[k]); break;
    case O_V_BLENDVPS: EACH(d, 4, c->x[0].d[k] >> 31 ? s.d[k] : d.d[k]); break;
    case O_V_BLENDVPD: EACH(q, 2, c->x[0].q[k] >> 63 ? s.q[k] : d.q[k]); break;
    case O_V_INSERTPS: { u32 v = i->sk == K_M ? s.d[0] : s.d[imm >> 6 & 3]; r.d[imm >> 4 & 3] = v; for (int k = 0; k < 4; k++) if (imm >> k & 1) r.d[k] = 0; break; }
    case O_V_PINSRB: r.b[imm & 15] = s.b[0]; break;
    case O_V_PINSRW: r.w[imm & 7] = s.w[0]; break;
    case O_V_PINSRD: if (n == 8) r.q[imm & 1] = s.q[0]; else r.d[imm & 3] = s.d[0]; break;
    case O_V_PEXTRB: case O_V_PEXTRW: case O_V_PEXTRD: case O_V_EXTRACTPS: {
        int z = op == O_V_PEXTRB ? 1 : op == O_V_PEXTRW ? 2 : op == O_V_PEXTRD ? n : 4;
        u64 v = z == 1 ? s.b[imm & 15] : z == 2 ? s.w[imm & 7] : z == 4 ? s.d[imm & 3] : s.q[imm & 1];
        if (i->dk == K_M) sto(p, z, v); else c->r[i->d] = v;
        return;
    }
    case O_V_MOVMSKPS: { u32 v = 0; for (int k = 0; k < 4; k++) v |= s.d[k] >> 31 << k; c->r[i->d] = v; return; }
    case O_V_MOVMSKPD: c->r[i->d] = s.q[0] >> 63 | s.q[1] >> 63 << 1; return;
    case O_V_PMOVMSKB: { u32 v = 0; for (int k = 0; k < 16; k++) v |= (u32)(s.b[k] >> 7) << k; c->r[i->d] = v; return; }
    case O_V_PTEST: put_flags(c, 0, !((d.q[0] & s.q[0]) | (d.q[1] & s.q[1])), !((~d.q[0] & s.q[0]) | (~d.q[1] & s.q[1])), 0, 1); return;

    // ---- số nguyên
    case O_V_PADDB: EACH(b, 16, d.b[k] + s.b[k]); break;
    case O_V_PADDW: EACH(w, 8, d.w[k] + s.w[k]); break;
    case O_V_PADDD: EACH(d, 4, d.d[k] + s.d[k]); break;
    case O_V_PADDQ: EACH(q, 2, d.q[k] + s.q[k]); break;
    case O_V_PSUBB: EACH(b, 16, d.b[k] - s.b[k]); break;
    case O_V_PSUBW: EACH(w, 8, d.w[k] - s.w[k]); break;
    case O_V_PSUBD: EACH(d, 4, d.d[k] - s.d[k]); break;
    case O_V_PSUBQ: EACH(q, 2, d.q[k] - s.q[k]); break;
    case O_V_PADDSB: EACH(sb, 16, sb(d.sb[k] + s.sb[k])); break;
    case O_V_PADDSW: EACH(sw, 8, sw(d.sw[k] + s.sw[k])); break;
    case O_V_PADDUSB: EACH(b, 16, ub(d.b[k] + s.b[k])); break;
    case O_V_PADDUSW: EACH(w, 8, uw(d.w[k] + s.w[k])); break;
    case O_V_PSUBSB: EACH(sb, 16, sb(d.sb[k] - s.sb[k])); break;
    case O_V_PSUBSW: EACH(sw, 8, sw(d.sw[k] - s.sw[k])); break;
    case O_V_PSUBUSB: EACH(b, 16, ub(d.b[k] - s.b[k])); break;
    case O_V_PSUBUSW: EACH(w, 8, uw(d.w[k] - s.w[k])); break;
    case O_V_PMULLW: EACH(w, 8, (u32)d.w[k] * s.w[k]); break;
    case O_V_PMULHW: EACH(sw, 8, (d.sw[k] * s.sw[k]) >> 16); break;
    case O_V_PMULHUW: EACH(w, 8, ((u32)d.w[k] * s.w[k]) >> 16); break;
    case O_V_PMULHRSW: EACH(sw, 8, ((d.sw[k] * s.sw[k] >> 14) + 1) >> 1); break;
    case O_V_PMULLD: EACH(d, 4, d.d[k] * s.d[k]); break;
    case O_V_PMULUDQ: EACH(q, 2, (u64)d.d[2 * k] * s.d[2 * k]); break;
    case O_V_PMULDQ: EACH(sq, 2, (i64)d.sd[2 * k] * s.sd[2 * k]); break;
    case O_V_PMADDWD: EACH(d, 4, (u32)(d.sw[2 * k] * s.sw[2 * k]) + (u32)(d.sw[2 * k + 1] * s.sw[2 * k + 1])); break;
    case O_V_PMADDUBSW: EACH(sw, 8, sw(d.b[2 * k] * s.sb[2 * k] + d.b[2 * k + 1] * s.sb[2 * k + 1])); break;
    case O_V_PSADBW:
        for (int h = 0; h < 2; h++) { u32 t = 0; for (int k = 0; k < 8; k++) { int x = d.b[8 * h + k] - s.b[8 * h + k]; t += x < 0 ? -x : x; } r.q[h] = t; }
        break;
    case O_V_MPSADBW: {
        int x = (imm >> 2 & 1) * 4, y = (imm & 3) * 4;
        for (int h = 0; h < 8; h++) { u32 t = 0; for (int k = 0; k < 4; k++) { int v = d.b[x + h + k] - s.b[y + k]; t += v < 0 ? -v : v; } r.w[h] = t; }
        break;
    }
    case O_V_PAVGB: EACH(b, 16, (d.b[k] + s.b[k] + 1) >> 1); break;
    case O_V_PAVGW: EACH(w, 8, (d.w[k] + s.w[k] + 1) >> 1); break;
    case O_V_PCMPEQB: EACH(b, 16, d.b[k] == s.b[k] ? 0xff : 0); break;
    case O_V_PCMPEQW: EACH(w, 8, d.w[k] == s.w[k] ? 0xffff : 0); break;
    case O_V_PCMPEQD: EACH(d, 4, d.d[k] == s.d[k] ? ~0u : 0); break;
    case O_V_PCMPEQQ: EACH(q, 2, d.q[k] == s.q[k] ? ~0ull : 0); break;
    case O_V_PCMPGTB: EACH(b, 16, d.sb[k] > s.sb[k] ? 0xff : 0); break;
    case O_V_PCMPGTW: EACH(w, 8, d.sw[k] > s.sw[k] ? 0xffff : 0); break;
    case O_V_PCMPGTD: EACH(d, 4, d.sd[k] > s.sd[k] ? ~0u : 0); break;
    case O_V_PCMPGTQ: EACH(q, 2, d.sq[k] > s.sq[k] ? ~0ull : 0); break;
#define MM(N, F, C) case O_V_PMIN##N: EACH(F, C, d.F[k] < s.F[k] ? d.F[k] : s.F[k]); break; case O_V_PMAX##N: EACH(F, C, d.F[k] > s.F[k] ? d.F[k] : s.F[k]); break;
    MM(UB, b, 16) MM(SW, sw, 8) MM(SB, sb, 16) MM(SD, sd, 4) MM(UW, w, 8) MM(UD, d, 4)
#undef MM
    case O_V_PHMINPOSUW: { int m = 0; for (int k = 1; k < 8; k++) if (s.w[k] < s.w[m]) m = k; r.q[0] = s.w[m] | m << 16; r.q[1] = 0; break; }
    case O_V_PSRLW: EACH(w, 8, s.q[0] > 15 ? 0 : d.w[k] >> s.q[0]); break;
    case O_V_PSRLD: EACH(d, 4, s.q[0] > 31 ? 0 : d.d[k] >> s.q[0]); break;
    case O_V_PSRLQ: EACH(q, 2, s.q[0] > 63 ? 0 : d.q[k] >> s.q[0]); break;
    case O_V_PSLLW: EACH(w, 8, s.q[0] > 15 ? 0 : d.w[k] << s.q[0]); break;
    case O_V_PSLLD: EACH(d, 4, s.q[0] > 31 ? 0 : d.d[k] << s.q[0]); break;
    case O_V_PSLLQ: EACH(q, 2, s.q[0] > 63 ? 0 : d.q[k] << s.q[0]); break;
    case O_V_PSRAW: EACH(sw, 8, d.sw[k] >> (s.q[0] > 15 ? 15 : s.q[0])); break;
    case O_V_PSRAD: EACH(sd, 4, d.sd[k] >> (s.q[0] > 31 ? 31 : s.q[0])); break;
    case O_V_PSRLDQ: EACH(b, 16, k + imm < 16 ? d.b[k + imm] : 0); break;
    case O_V_PSLLDQ: EACH(b, 16, (u32)k >= imm ? d.b[k - imm] : 0); break;
    case O_V_PACKSSWB: EACH(sb, 16, sb(k < 8 ? d.sw[k] : s.sw[k - 8])); break;
    case O_V_PACKUSWB: EACH(b, 16, ub(k < 8 ? d.sw[k] : s.sw[k - 8])); break;
    case O_V_PACKSSDW: EACH(sw, 8, sw(k < 4 ? d.sd[k] : s.sd[k - 4])); break;
    case O_V_PACKUSDW: EACH(w, 8, uw(k < 4 ? d.sd[k] : s.sd[k - 4])); break;
    case O_V_PHADDW: EACH(w, 8, k < 4 ? d.w[2 * k] + d.w[2 * k + 1] : s.w[2 * k - 8] + s.w[2 * k - 7]); break;
    case O_V_PHADDD: EACH(d, 4, k < 2 ? d.d[2 * k] + d.d[2 * k + 1] : s.d[2 * k - 4] + s.d[2 * k - 3]); break;
    case O_V_PHADDSW: EACH(sw, 8, sw(k < 4 ? d.sw[2 * k] + d.sw[2 * k + 1] : s.sw[2 * k - 8] + s.sw[2 * k - 7])); break;
    case O_V_PHSUBW: EACH(w, 8, k < 4 ? d.w[2 * k] - d.w[2 * k + 1] : s.w[2 * k - 8] - s.w[2 * k - 7]); break;
    case O_V_PHSUBD: EACH(d, 4, k < 2 ? d.d[2 * k] - d.d[2 * k + 1] : s.d[2 * k - 4] - s.d[2 * k - 3]); break;
    case O_V_PHSUBSW: EACH(sw, 8, sw(k < 4 ? d.sw[2 * k] - d.sw[2 * k + 1] : s.sw[2 * k - 8] - s.sw[2 * k - 7])); break;
    case O_V_PSIGNB: EACH(b, 16, s.sb[k] < 0 ? -d.b[k] : s.b[k] ? d.b[k] : 0); break;
    case O_V_PSIGNW: EACH(w, 8, s.sw[k] < 0 ? -d.w[k] : s.w[k] ? d.w[k] : 0); break;
    case O_V_PSIGND: EACH(d, 4, s.sd[k] < 0 ? -d.d[k] : s.d[k] ? d.d[k] : 0); break;
    case O_V_PABSB: EACH(b, 16, s.sb[k] < 0 ? -s.b[k] : s.b[k]); break;
    case O_V_PABSW: EACH(w, 8, s.sw[k] < 0 ? -s.w[k] : s.w[k]); break;
    case O_V_PABSD: EACH(d, 4, s.sd[k] < 0 ? -s.d[k] : s.d[k]); break;
    case O_V_PMOVSXBW: EACH(sw, 8, s.sb[k]); break;
    case O_V_PMOVSXBD: EACH(sd, 4, s.sb[k]); break;
    case O_V_PMOVSXBQ: EACH(sq, 2, s.sb[k]); break;
    case O_V_PMOVSXWD: EACH(sd, 4, s.sw[k]); break;
    case O_V_PMOVSXWQ: EACH(sq, 2, s.sw[k]); break;
    case O_V_PMOVSXDQ: EACH(sq, 2, s.sd[k]); break;
    case O_V_PMOVZXBW: EACH(w, 8, s.b[k]); break;
    case O_V_PMOVZXBD: EACH(d, 4, s.b[k]); break;
    case O_V_PMOVZXBQ: EACH(q, 2, s.b[k]); break;
    case O_V_PMOVZXWD: EACH(d, 4, s.w[k]); break;
    case O_V_PMOVZXWQ: EACH(q, 2, s.w[k]); break;
    case O_V_PMOVZXDQ: EACH(q, 2, s.d[k]); break;
    case O_V_PCMPESTRM: case O_V_PCMPESTRI: case O_V_PCMPISTRM: case O_V_PCMPISTRI: pcmpstr(c, i, &d, &s); return;
    default: die("thiếu lệnh SSE %s", op_name[op]);
    }
#undef EACH
    *D = r;
}

// ---------------------------------------------------------------- vòng chính

void execute(Cpu *c, const Insn *i, u64 next) {
    const int n = i->size, op = i->op;
    u64 a, b, r, p = 0;
    if (i->dk == K_M || i->sk == K_M) p = ea(c, i);
    if (op >= O_V_MOV) { sse(c, i, p); c->rip = next; return; }
#define SRC(n) (i->sk == K_M ? ld(p, n) : i->sk == K_I ? zx(i->imm, n) : rr(c, i->sk, i->s, n))
#define DST(n) (i->dk == K_M ? ld(p, n) : i->dk == K_I ? i->imm : rr(c, i->dk, i->d, n))
#define PUT(n, v) do { u64 v_ = (v); if (i->dk == K_M) sto(p, n, v_); else wr(c, i->dk, i->d, n, v_); } while (0)
// Đọc, tính, ghi vào toán hạng đích. E tính từ a. Có lock thì lặp tới khi không ai chen vào giữa.
#define RMW(n, E) do { \
        if (i->lock && i->dk == K_M) { \
            u32 f_ = c->nzcv, q_ = c->pf; a = ld(p, n); \
            do { c->nzcv = f_; c->pf = q_; r = (E); } while (!cas(p, n, &a, r)); \
            full_fence(); \
        } else { a = DST(n); r = (E); PUT(n, r); } } while (0)
    switch (op) {
    case O_ADD: case O_OR: case O_ADC: case O_SBB: case O_AND: case O_SUB: case O_XOR: b = SRC(n); RMW(n, alu(c, op, a, b, n)); break;
    case O_CMP: f_sub(c, DST(n), SRC(n), 0, n); break;
    case O_TEST: f_log(c, DST(n) & SRC(n), n); break;
    case O_MOV: PUT(n, SRC(n)); break;
    case O_LEA: wr(c, K_R, i->d, n, p); break;
    case O_XCHG:
        b = rr(c, i->sk, i->s, n);
        if (i->dk == K_M) { a = ld(p, n); while (!cas(p, n, &a, b)) { } full_fence(); }
        else { a = DST(n); PUT(n, b); }
        wr(c, i->sk, i->s, n, a);
        break;
    case O_INC: case O_DEC: { bool k = cf(c); RMW(n, op == O_INC ? f_add(c, a, 1, 0, n) : f_sub(c, a, 1, 0, n)); set_cf(c, k); break; }
    case O_NOT: RMW(n, zx(~a, n)); break;
    case O_NEG: RMW(n, f_sub(c, 0, a, 0, n)); break;
    case O_MUL: mul(c, DST(n), n, false); break;
    case O_IMUL: mul(c, DST(n), n, true); break;
    case O_IMUL2: case O_IMUL3: {
        i64 x = sx(SRC(n), n), y = op == O_IMUL2 ? sx(rr(c, K_R, i->d, n), n) : (i64)i->imm;
        i128 t = (i128)x * y; r = zx((u64)t, n);
        bool over = t != sx(r, n);
        wr(c, K_R, i->d, n, r);
        put_flags(c, r >> (8 * n - 1), !r, over, over, (u8)r);
        break;
    }
    case O_DIV: case O_IDIV: if (!divide(c, DST(n), n, op == O_IDIV)) { fault(c, i, next, SIGFPE, "chia cho 0 hoặc tràn thương"); return; } break;
    case O_ROL: case O_ROR: case O_RCL: case O_RCR: case O_SHL: case O_SHR: case O_SAL: case O_SAR:
        b = i->sk == K_I ? i->imm : (u8)c->r[RCX]; a = DST(n); r = shift(c, op, a, b, n);
        PUT(n, r); break;
    case O_SHLD: case O_SHRD: b = rr(c, i->sk, i->s, n); a = DST(n); PUT(n, shift2(c, op == O_SHLD, a, b, i->cond ? c->r[RCX] : i->imm, n)); break;
    case O_BT: case O_BTS: case O_BTR: case O_BTC: {
        b = SRC(8);
        if (i->sk == K_R) { // chỉ số bit có dấu, có thể trỏ ra ngoài ô nhớ
            i64 at = sx(b, n);
            if (i->dk == K_M) { p = i->a32 ? (u32)(p - seg_base(c, i) + (at >> (n == 8 ? 6 : n == 4 ? 5 : 4)) * n) + seg_base(c, i) : p + (at >> (n == 8 ? 6 : n == 4 ? 5 : 4)) * n; }
            b = at;
        }
        u64 m = 1ull << (b & (8 * n - 1));
        if (op == O_BT) a = DST(n);
        else RMW(n, op == O_BTS ? a | m : op == O_BTR ? a & ~m : a ^ m);
        set_cf(c, a & m);
        break;
    }
    case O_BSF: case O_BSR: // nguồn bằng 0: đích giữ nguyên, như CPU thật
        a = SRC(n); r = 0;
        if (a) { r = op == O_BSF ? __builtin_ctzll(a) : 63 - __builtin_clzll(a); wr(c, K_R, i->d, n, r); }
        put_flags(c, 0, !a, 0, 0, a ? (u8)r : 0);
        break;
    case O_TZCNT: case O_LZCNT:
        a = SRC(n); r = !a ? 8 * n : op == O_TZCNT ? __builtin_ctzll(a) : __builtin_clzll(a) - (64 - 8 * n);
        wr(c, K_R, i->d, n, r); put_flags(c, 0, !r, !a, 0, 1);
        break;
    case O_POPCNT: a = SRC(n); wr(c, K_R, i->d, n, __builtin_popcountll(a)); put_flags(c, 0, !a, 0, 0, 1); break;
    case O_BSWAP: a = c->r[i->d]; c->r[i->d] = n == 8 ? __builtin_bswap64(a) : n == 4 ? __builtin_bswap32((u32)a) : a & ~0xffffull; break;
    case O_MOVBE: a = SRC(n); PUT(n, n == 8 ? __builtin_bswap64(a) : n == 4 ? __builtin_bswap32((u32)a) : __builtin_bswap16((u16)a)); break;
    case O_MOVZX: wr(c, K_R, i->d, n, SRC(i->msize)); break;
    case O_MOVSX: { int z = i->msize ? i->msize : 4; wr(c, K_R, i->d, n, sx(SRC(z), z)); break; }
    case O_CBW: wr(c, K_R, RAX, n, sx(c->r[RAX], n / 2)); break;
    case O_CWD: wr(c, K_R, RDX, n, sx(c->r[RAX], n) >> 63); break;

    case O_PUSH: a = DST(n); sto(c->r[RSP] - n, n, a); c->r[RSP] -= n; break;
    case O_POP:
        a = ld(c->r[RSP], n); c->r[RSP] += n;
        if (i->dk == K_M) sto(ea(c, i), n, a); // địa chỉ tính sau khi rsp đã tăng
        else wr(c, i->dk, i->d, n, a);
        break;
    case O_PUSHF: sto(c->r[RSP] - 8, 8, cpu_eflags(c)); c->r[RSP] -= 8; break;
    case O_POPF: cpu_set_eflags(c, (u32)ld(c->r[RSP], 8)); c->r[RSP] += 8; break;
    case O_LAHF: wr(c, K_H, RAX, 1, (cpu_eflags(c) & 0xd5) | 2); break;
    case O_SAHF: { u32 ah = c->r[RAX] >> 8 & 0xff, v = c->nzcv & FV; put_flags(c, ah >> 7, ah >> 6 & 1, ah & 1, 0, !(ah >> 2 & 1)); c->nzcv |= v; break; }
    case O_JMP: c->rip = SRC(8); return;
    case O_JCC: c->rip = cpu_cond(c, i->cond) ? i->imm : next; return;
    case O_CALL: a = SRC(8); sto(c->r[RSP] - 8, 8, next); c->r[RSP] -= 8; c->rip = a; return;
    case O_RET: a = ld(c->r[RSP], 8); c->r[RSP] += 8 + i->imm; c->rip = a; return;
    case O_LEAVE: a = ld(c->r[RBP], 8); c->r[RSP] = c->r[RBP] + 8; c->r[RBP] = a; break;
    case O_JRCXZ: c->rip = (i->a32 ? (u32)c->r[RCX] : c->r[RCX]) ? next : i->imm; return;
    case O_LOOP: case O_LOOPE: case O_LOOPNE:
        a = c->r[RCX] - 1; if (i->a32) a = (u32)a;
        c->r[RCX] = a;
        c->rip = a && (op == O_LOOP || !!(c->nzcv & FZ) == (op == O_LOOPE)) ? i->imm : next;
        return;
    case O_SETCC: PUT(1, cpu_cond(c, i->cond)); break;
    case O_CMOV: a = SRC(n); wr(c, K_R, i->d, n, cpu_cond(c, i->cond) ? a : rr(c, K_R, i->d, n)); break; // cỡ 4 vẫn xoá nửa trên khi không chép

    case O_CMPXCHG: {
        u64 acc = rr(c, K_R, RAX, n);
        b = rr(c, i->sk, i->s, n);
        if (i->dk == K_M && i->lock) { a = acc; cas(p, n, &a, b); full_fence(); }
        else { a = DST(n); if (a == acc) PUT(n, b); else if (i->dk == K_M) sto(p, n, a); }
        f_sub(c, acc, a, 0, n);
        if (a != acc) wr(c, K_R, RAX, n, a);
        break;
    }
    case O_XADD: b = rr(c, i->sk, i->s, n);
        if (i->dk == K_M) { RMW(n, f_add(c, a, b, 0, n)); wr(c, i->sk, i->s, n, a); }
        else { a = DST(n); r = f_add(c, a, b, 0, n); wr(c, i->sk, i->s, n, a); PUT(n, r); }
        break;
    case O_CMPXCHG16: {
        bool ok;
        if (n == 8) { // luôn nguyên tử: đằng nào cũng chỉ dùng cho khoá
            V128 old = { .q = { c->r[RAX], c->r[RDX] } }, v = { .q = { c->r[RBX], c->r[RCX] } };
            ok = cas16(p, &old, &v);
            if (!ok) { c->r[RAX] = old.q[0]; c->r[RDX] = old.q[1]; }
        } else {
            u64 old = (u32)c->r[RAX] | c->r[RDX] << 32;
            ok = cas(p, 8, &old, (u32)c->r[RBX] | c->r[RCX] << 32);
            if (!ok) { c->r[RAX] = (u32)old; c->r[RDX] = old >> 32; }
        }
        full_fence();
        c->nzcv = (c->nzcv & ~FZ) | (ok ? FZ : 0);
        break;
    }

    case O_MOVS: case O_STOS: case O_LODS: case O_SCAS: case O_CMPS: string_op(c, i); break;
    case O_XLAT: wr(c, K_R, RAX, 1, ld(seg_base(c, i) + (i->a32 ? (u32)(c->r[RBX] + (u8)c->r[RAX]) : c->r[RBX] + (u8)c->r[RAX]), 1)); break;
    case O_NOP: break;
    case O_NATIVE: native_call(c, (u32)i->imm); return;
    case O_INT3: { u64 at = next - i->len; c->rip = at; raise(SIGTRAP); if (c->rip != at) return; break; }
    case O_BAD: case O_UD2: bad_insn(c, i, next);
    case O_CPUID: cpuid(c); break;
    case O_RDTSC: a = tsc(); c->r[RAX] = (u32)a; c->r[RDX] = a >> 32; break;
    case O_RDTSCP: a = tsc(); c->r[RAX] = (u32)a; c->r[RDX] = a >> 32; c->r[RCX] = 0; break;
    case O_XGETBV: c->r[RAX] = 3; c->r[RDX] = 0; break;
    case O_CLD: c->df = 0; break;
    case O_STD: c->df = 1; break;
    case O_CLC: set_cf(c, 0); break;
    case O_STC: set_cf(c, 1); break;
    case O_CMC: c->nzcv ^= FC; break;
    case O_FENCE: full_fence(); break;
    case O_CRC32: c->r[i->d] = crc32c((u32)c->r[i->d], SRC(n), n); break;
    case O_LDMXCSR: set_mxcsr(c, (u32)ld(p, 4)); break;
    case O_STMXCSR: sto(p, 4, get_mxcsr(c)); break;
    case O_FXSAVE: fxsave(c, p); break;
    case O_FXRSTOR: fxrstor(c, p); break;
    case O_X87: if (i->dk == K_M) x87_mem(c, i, p); else x87_reg(c, i); break;
    default: die("thiếu lệnh %s", op_name[op]);
    }
    c->rip = next;
}
