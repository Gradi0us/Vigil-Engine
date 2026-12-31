// Chạy từng lệnh x86-64 bằng C thường. Đây là chuẩn đúng sai cho bộ dịch ARM64 và là đường lùi cho lệnh hiếm.
//
// Quy ước với phần còn lại của engine:
//   - Trong lúc chạy, c->rip vẫn trỏ vào chính lệnh đó; chỉ khi xong mới sang lệnh sau. Nhờ vậy SIGSEGV biết đúng chỗ lỗi.
//   - Chia cho 0 hoặc tràn thương: raise(SIGFPE). INT3: raise(SIGTRAP). Ai muốn đổi thành ngoại lệ Windows thì bắt hai tín hiệu đó.
//   - x87: st[] đánh số theo thanh ghi vật lý, ST(i) = st[(ftop + i) & 7]. ftag: bit n = 1 nghĩa là st[n] đang có giá trị.
//     TOP nằm ở ftop, không nằm trong fsw.
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include "exec.h"
#include "vg_cpu_profile.h"
#include <sched.h>
#include "frame_log.h"
extern void spin_pause(u32 n) __attribute__((weak)); // nt_thread.c: luồng đang quay vòng chờ
#include <fenv.h>
#include <math.h>
#include <signal.h>
#include <stdlib.h>
#include <sys/random.h>
#include <time.h>
#include <unistd.h>

unsigned vg_cpu_disable;
bool cpu_avx = true;
int vg_cpu_count = 1;
__attribute__((constructor)) static void read_options(void) {
    const char *avx = getenv("VG_AVX"), *cores = getenv("VG_CPU_CORES");
    cpu_avx = !avx || strcmp(avx, "0") != 0;
    const char *disabled = getenv("VG_CPU_DISABLE");
    if (disabled && *disabled >= '0' && *disabled <= '9') {
        char *end;
        unsigned long bits = strtoul(disabled, &end, 10);
        if (!*end && bits <= 15) vg_cpu_disable = (unsigned)bits;
    }
    cpu_set_t mask;
    long count = sched_getaffinity(0, sizeof mask, &mask) == 0 ? (long)CPU_COUNT(&mask) : sysconf(_SC_NPROCESSORS_ONLN);
    if (count < 1) count = 1;
    if (count > 64) count = 64;
    if (cores && *cores >= '1' && *cores <= '9') {
        char *end;
        long n = strtol(cores, &end, 10);
        if (!*end && n > 0 && n < count) count = n;
    }
    vg_cpu_count = (int)count;
}

// So sánh rồi ghi, nguyên tử. Sai thì *old nhận giá trị đang có.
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

// ARM không có lệnh nguyên tử lệch hàng. Nằm gọn trong một ô 16 byte thì so và ghi cả ô, nguyên tử thật với mọi lệnh khác.
// Vắt qua mốc 16 byte thì chỉ loại trừ được các lệnh cùng cảnh, bằng một khoá chung.
static int odd_lock;
static bool cas_odd(u64 p, int n, u64 *old, u64 v) {
    u64 now = 0;
    if ((p & 15) + (u64)n <= 16) {
        u64 at = p & ~15ull, off = p & 15;
        for (;;) {
            V128 cur, want;
            cur.q[0] = ld(at, 8); cur.q[1] = ld(at + 8, 8);
            memcpy(&now, cur.b + off, n);
            bool same = now == *old;
            want = cur;
            if (same) memcpy(want.b + off, &v, n);
            if (!cas16(at, &cur, &want)) continue;          // có người chen vào, hoặc hai nửa vừa đọc không cùng lúc
            *old = now;
            return same;
        }
    }
    // Chạm trước cả hai đầu: nếu trang cấm ghi thì lỗi phải xảy ra khi chưa giữ khoá
    __atomic_fetch_add((u8 *)p, 0, __ATOMIC_RELAXED); __atomic_fetch_add((u8 *)(p + n - 1), 0, __ATOMIC_RELAXED);
    while (__atomic_exchange_n(&odd_lock, 1, __ATOMIC_ACQUIRE)) ;
    now = ld(p, n);
    bool ok = now == *old;
    if (ok) sto(p, n, v);
    *old = now;
    __atomic_store_n(&odd_lock, 0, __ATOMIC_RELEASE);
    return ok;
}
static bool cas(u64 p, int n, u64 *old, u64 v) {
#ifdef __aarch64__
    if (__builtin_expect(p & (n - 1), 0)) return cas_odd(p, n, old, v);
#else
    if (__builtin_expect((p & 63) + (u64)n > 64, 0)) return cas_odd(p, n, old, v); // vắt qua hai dòng: Linux trên x86 bẫy từng lệnh như vậy và phạt cho luồng ngủ
#endif
#define CAS(T) { T o = *old; bool ok = __atomic_compare_exchange_n((T *)p, &o, (T)v, false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST); *old = o; return ok; }
    switch (n) { case 1: CAS(u8) case 2: CAS(u16) case 4: CAS(u32) default: CAS(u64) }
#undef CAS
}

// ---------------------------------------------------------------- toán hạng

static inline u64 ea(const Cpu *c, const Insn *i) {
    u64 a = i->disp;
    if (i->base != NOREG) a += c->r[i->base];
    if (i->index != NOREG) a += c->r[i->index] << i->scale;
    if (i->a32) a = __builtin_expect(i->a32 == 2, 0) ? (u16)a : (u32)a;
    if (__builtin_expect(i->seg, 0)) a += i->seg == SEG_FS ? c->fs : c->gs;
    return a;
}
static inline u64 seg_base(const Cpu *c, const Insn *i) { return !i->seg ? 0 : i->seg == SEG_FS ? c->fs : c->gs; }
static inline u64 rr(const Cpu *c, int k, int r, int n) {
    u64 v = c->r[r];
    if (k == K_H) return (u8)(v >> 8);
    switch (n) { case 1: return (u8)v; case 2: return (u16)v; case 4: return (u32)v; default: return v; }
}

// ---------------------------------------------------------------- cờ

static inline bool cf(const Cpu *c) { return c->nzcv >> 29 & 1; }
static inline void set_cf(Cpu *c, bool v) { c->nzcv = (c->nzcv & ~FC) | (u32)v << 29; }
static inline bool parity(const Cpu *c) { return !__builtin_parity(c->pf & 0xff); }

u32 cpu_eflags(const Cpu *c) {
    u32 f = c->nzcv;
    return 0x202 | (f >> 29 & 1) | (u32)parity(c) << 2 | (f >> 30 & 1) << 6 | (f >> 31) << 7 | (c->df & 1) << 10 | (f >> 28 & 1) << 11 | (c->ef_id & 1) << 18 | (c->ef_id >> 1 & 1) << 21 | (c->af & 1) << 4;
}
void cpu_set_eflags(Cpu *c, u32 f) {
    put_flags(c, f >> 7 & 1, f >> 6 & 1, f & 1, f >> 11 & 1, !(f >> 2 & 1));
    c->df = f >> 10 & 1; c->af = f >> 4 & 1;
    c->ef_id = (f >> 18 & 1) | (f >> 21 & 1) << 1;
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
    put_flags(c, r >> 63, !r, k, ((x ^ r) & (y ^ r)) >> 63, r >> s); c->af = (a ^ b ^ r >> s) >> 4 & 1;
    return r >> s;
}
static inline u64 f_sub(Cpu *c, u64 a, u64 b, bool in, int n) {
    int s = 64 - 8 * n; u64 x = a << s, y = b << s, t, r;
    bool k = __builtin_sub_overflow(x, y, &t); k |= __builtin_sub_overflow(t, (u64)in << s, &r);
    put_flags(c, r >> 63, !r, k, ((x ^ y) & (x ^ r)) >> 63, r >> s); c->af = (a ^ b ^ r >> s) >> 4 & 1;
    return r >> s;
}
static inline u64 f_log(Cpu *c, u64 r, int n) { r <<= 64 - 8 * n; put_flags(c, r >> 63, !r, 0, 0, r >> (64 - 8 * n)); c->af = 0; return r >> (64 - 8 * n); }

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
_Noreturn void single_step(Cpu *c);                          // run.c
bool seh_syscall(Cpu *c, u64 next) __attribute__((weak));    // nt_seh.c
// Lệnh lạ, lệnh đặc quyền, INT n...: báo SIGILL, c->trap là mã ngoại lệ mà Windows sẽ ném, c->rip là địa chỉ mà Windows ghi trong ngoại lệ.
static void throw_code(Cpu *c, u64 at, u32 code) {
    c->rip = at; c->trap = code;
    raise(SIGILL);
    if (c->rip != at) return;                               // người bắt tín hiệu đã đổi chỗ chạy tiếp
    const u8 *b = (const u8 *)at;
    die("ngoại lệ %08x tại rip %#llx mà không ai xử lý, byte: %02x %02x %02x %02x %02x %02x %02x %02x", code, (unsigned long long)at, b[0], b[1], b[2], b[3], b[4], b[5], b[6], b[7]);
}
static void trap(Cpu *c, const Insn *i, u64 next) {
    u64 at = next - i->len;
    u32 code = 0xC000001D;                                  // STATUS_ILLEGAL_INSTRUCTION
    if (i->op == O_UD2 && (i->cond == T_SYSCALL || (i->cond == T_INT && i->imm == 0x2e)) && seh_syscall && seh_syscall(c, next)) return;
    if (i->op == O_UD2) switch (i->cond) {
    case T_PRIV: code = 0xC0000096; break;
    case T_LOCK: code = 0xC000001E; break;
    case T_LONG: code = 0xC0000005; break;                  // #GP: lỗi truy cập, địa chỉ -1
    case T_ICEBP: code = 0x80000004; at = next; break;      // bẫy sau lệnh, như từng bước
    case T_INT:
        if (i->imm == 0x29) code = 0xC0000409;              // __fastfail: không bộ xử lý nào được gọi
        else if (i->imm == 3) code = 0x80000003, at = next - 1; // Windows trừ 1 cho lệnh CC, nên dạng CD 03 trỏ vào giữa lệnh
        else if (i->imm == 0x2c) code = 0xC0000420;         // __int2c: khẳng định sai
        else if (i->imm == 0x2d) code = 0x80000003, at = next;
        else code = 0xC0000005;
    }
    throw_code(c, at, code);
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
    u64 am = i->a32 == 2 ? 0xffff : i->a32 ? 0xffffffffull : ~0ull, seg = seg_base(c, i);
    u64 si = c->r[RSI] & am, di = c->r[RDI] & am, left = i->rep ? c->r[RCX] & am : 1;
    i64 step = c->df ? -n : n;
    bool to_si = op == O_MOVS || op == O_LODS || op == O_CMPS, to_di = op != O_LODS;
    if (!left) { if (i->a32) { c->r[RCX] = 0; if (op == O_MOVS || op == O_STOS) c->r[RDI] = di; if (op == O_MOVS) c->r[RSI] = si; } return; }
    // Đường nhanh: đi tới, không quấn địa chỉ, không vượt quá không gian người dùng.
    bool flat = !c->df && (!i->a32 || (wow_on && i->a32 == 1)) && left < 1ull << 40;
    if (tso) full_fence();
#define SAVE() do { if (to_si) c->r[RSI] = si; c->r[RDI] = di; if (i->rep) c->r[RCX] = left; barrier(); } while (0)
    switch (op) {
    case O_MOVS: {
        u64 s = si + seg, bytes = left * n;
        if (flat && left > 1 && (di <= s || di >= s + bytes)) {
            while (left) { // từng đoạn trong một trang: vấp trang cấm thì thanh ghi cho thấy đã chép tới đâu
                u64 a = 4096 - (di & 4095), b = 4096 - ((si + seg) & 4095), k = (a < b ? a : b) / n;
                if (!k) k = 1;
                if (k > left) k = left;
                sto(di, 1, ld(si + seg, 1)); // chạm trước để lỗi, nếu có, nổ ở đây chứ không ở giữa memmove
                memmove((void *)di, (void *)(si + seg), k * n);
                si += k * n; di += k * n; left -= k;
                SAVE();
            }
            break;
        }
        if (flat && left > 1 && di - s >= (u64)n) { // đích gối sau nguồn: kết quả là mẫu di - s byte đầu lặp lại. Phần đã ghi dùng làm nguồn cho lượt sau, nên mỗi lượt dài gấp đôi
            const u64 dist = di - s;
            while (left) {
                u64 back = (di - s) / dist * dist, from = di - back, a = 4096 - (di & 4095), b = back == dist ? 4096 - (from & 4095) : back, k = back; // from sau dist byte đầu là chỗ vừa ghi, chắc chắn đọc được
                if (k > a) k = a;
                if (k > b) k = b;
                k /= n;
                if (!k) k = 1;
                if (k > left) k = left;
                sto(di, 1, ld(from, 1));
                memmove((void *)di, (void *)from, k * n);
                si += k * n; di += k * n; left -= k;
                SAVE();
            }
            break;
        }
        for (; left; ) { sto(di, n, ld(si + seg, n)); si = (si + step) & am; di = (di + step) & am; left--; SAVE(); }
        break;
    }
    case O_STOS: {
        u64 v = rr(c, K_R, RAX, n);
        if (flat && left > 4 && (n == 1 || v == zx((v & 0xff) * 0x0101010101010101ull, n))) {
            while (left) { u64 k = (4096 - (di & 4095)) / n; if (!k) k = 1; if (k > left) k = left; sto(di, 1, v); memset((void *)di, (int)(v & 0xff), k * n); di += k * n; left -= k; SAVE(); }
            break;
        }
        for (; left; ) { sto(di, n, v); di = (di + step) & am; left--; SAVE(); }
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
        if (n == 1 && !c->df && (!i->a32 || (wow_on && i->a32 == 1)) && i->rep == 3) { // strlen kiểu cũ: rcx thường là -1
            u64 room = left < (1ull << 47) ? left : (1ull << 47);
            if (wow_on && room > (1ull << 32) - di) room = (1ull << 32) - di;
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
        if (flat && i->rep == 2) while (left * n > 8 && (si & 4095) <= 4088 && (di & 4095) <= 4088 && ld(si + seg, 8) == ld(di, 8)) si += 8, di += 8, left -= 8 / n; // đoạn đầu giống nhau: tám byte một lượt
        while (left) { x = ld(si + seg, n); y = ld(di, n); si = (si + step) & am; di = (di + step) & am; left--; if (i->rep && (x == y) != (i->rep == 2)) break; }
        f_sub(c, x, y, 0, n);
    }
    }
#undef SAVE
    if (tso) full_fence();
    if (to_si) c->r[RSI] = si;
    if (to_di) c->r[RDI] = di;
    if (i->rep) c->r[RCX] = left;
}

// ---------------------------------------------------------------- CPUID, đồng hồ

static void cpuid(Cpu *c) {
    static const char brand[49] = VG_CPU_BRAND;
    u32 leaf = (u32)c->r[RAX], sub = (u32)c->r[RCX], a = 0, b = 0, x = 0, d = 0;
    const long cpus = vg_cpu_count;
    u32 lg = 0;
    while (1l << lg < cpus) lg++;
    switch (leaf) {
    case 0: a = 0x16; b = 0x756e6547; d = 0x49656e69; x = 0x6c65746e; break; // GenuineIntel
    case 1:
        a = vg_cpu_signature(); b = 8 << 8 | (u32)cpus << 16;
        x = 1u << 0 | 1u << 1 | 1u << 9 | 1u << 13 | 1u << 19 | 1u << 20 | 1u << 22 | 1u << 23 | 1u << 25 | 1u << 30; // SSE3 PCLMUL SSSE3 CX16 SSE4.1 SSE4.2 MOVBE POPCNT AES RDRAND
        if (cpu_avx) x |= 1u << 12 | 1u << 26 | 1u << 27 | 1u << 28 | 1u << 29; // FMA XSAVE OSXSAVE AVX F16C
        if (vg_cpu_disable & VG_NO_FMA) x &= ~(1u << 12);
        if (vg_cpu_disable & VG_NO_F16C) x &= ~(1u << 29);
        d = vg_cpu_features(); // FPU TSC CX8 CMOV CLFSH MMX FXSR SSE SSE2 HTT
        break;
    case 4: // bộ đệm: 32K, 32K, 1M, 8M
        if (sub < 4) {
            static const u32 t[4][2] = { { 0x21, 63 }, { 0x22, 63 }, { 0x43, 2047 }, { 0x63, 8191 } }, way[4] = { 8, 8, 8, 16 };
            a = t[sub][0] | 1u << 8 | (u32)(cpus - 1) << 26 | (sub == 3 ? (u32)(cpus - 1) << 14 : 0); b = 63 | (way[sub] - 1) << 22; x = t[sub][1];
        }
        break;
    case 7:
        if (sub) break;
        b = 1u << 3 | 1u << 8 | 1u << 9 | 1u << 18 | 1u << 19 | 1u << 23 | 1u << 24 | 1u << 29; // BMI1 BMI2 ERMS RDSEED ADX CLFLUSHOPT CLWB SHA
        if (vg_cpu_disable & VG_NO_BMI1) b &= ~(1u << 3);
        if (vg_cpu_disable & VG_NO_BMI2) b &= ~(1u << 8);
        if (cpu_avx) b |= 1u << 5; // AVX2
        break;
    case 0xd: // vùng XSAVE: 512 byte cũ, 64 byte đầu mục, 256 byte nửa cao YMM
        if (!cpu_avx) break;
        if (sub == 0) a = 7, b = x = 832; else if (sub == 1) a = 7, b = 832; else if (sub == 2) a = 256, b = 576;
        break;
    case 0xb: x = sub; if (sub == 0) a = 0, b = 1, x |= 1 << 8; else if (sub == 1) a = lg, b = (u32)cpus, x |= 2 << 8; break;
    case 0x15: a = 1; b = 100; x = 25000000; break;
    case 0x16: a = VG_CPU_MHZ; b = VG_CPU_MHZ; x = 100; break;
    case 0x80000000: a = 0x80000008; break;
    case 0x80000001: x = 1u << 0 | 1u << 5 | 1u << 8; d = 1u << 11 | 1u << 20 | 1u << 27 | 1u << 29; break; // LAHF LZCNT PREFETCHW; SYSCALL NX RDTSCP LM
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
// Giữ XGETBV(1) và XSTATE_BV cùng quy tắc. SSE luôn lưu, như XSAVE.
static u32 xstate_in_use(const Cpu *c) {
    u32 have = 2;
    if (c->ftag || c->fsw || c->ftop || c->fcw != 0x37f) have |= 1;
    for (int k = 0; k < 16; k++) if (c->yh[k].q[0] | c->yh[k].q[1]) return have | 4;
    return have;
}
static bool random_bits(u64 *out) { // lấy theo lô cho đỡ gọi hệ điều hành
    static __thread u64 pool[32]; static __thread int left;
    if (!left) {
        if (getrandom(pool, sizeof pool, 0) != (ssize_t)sizeof pool) { *out = 0; return false; }
        left = 32;
    }
    *out = pool[--left];
    return true;
}
static void lar(Cpu *c, const Insn *i, u32 sel) { // LAR, LSL, VERR, VERW với các selector của Windows x64
    static const struct { u16 sel; u32 rights, limit; } t[] = {
        { 0x20, 0xcffb00, ~0u }, { 0x28, 0xcff300, ~0u }, { 0x30, 0x20fb00, 0 }, { 0x50, 0x40f300, 0x3c00 } }; // giới hạn của 0x53 mang số thứ tự CPU ở bit 14 trở lên
    bool ok = false;
    for (int k = 0; k < 4; k++) if (t[k].sel == (sel & ~3u)) {
        ok = i->cond != 3 || !(t[k].rights & 0x800); // đoạn mã thì không ghi được
        if (i->cond < 2) wr(c, K_R, i->d, i->size, i->cond ? t[k].limit : t[k].rights);
    }
    c->nzcv = (c->nzcv & ~FZ) | (ok ? FZ : 0);
}

// ---- XSAVE: x87 (bit 0), SSE (bit 1), nửa cao YMM (bit 2) ----
static void xsave(Cpu *c, u64 p, int kind) {
    u32 all = cpu_avx ? 7 : 3, want = (u32)c->r[RAX] & all, have = xstate_in_use(c);
    if (p & 63) { throw_code(c, c->rip, 0xC0000005); return; }
    V128 old[32]; // phần kiểu FXSAVE dựng ở đây rồi mới chép đúng những mảnh được hỏi
    x87_fxsave(c, (u64)old);
    const u8 *b = (const u8 *)old;
    before_store();
    if (want & 1 && (kind != 2 || have & 1)) { memcpy((void *)p, b, 24); memcpy((void *)(p + 32), b + 32, 128); }
    if (want & (kind == 2 ? 2 : 6)) memcpy((void *)(p + 24), b + 24, 8);
    if (want & 2) memcpy((void *)(p + 160), b + 160, 256);
    if (want & 4 && (!kind || have & 4)) memcpy((void *)(p + 576), c->yh, 256);
    if (kind == 2) { sto(p + 512, 8, want & have); sto(p + 520, 8, want | 1ull << 63); for (int k = 2; k < 8; k++) sto(p + 512 + 8 * k, 8, 0); }
    else sto(p + 512, 8, (ld(p + 512, 8) & ~(u64)want) | (want & have));
}
static bool xrstor(Cpu *c, u64 p) { // false: #GP
    u32 all = cpu_avx ? 7 : 3, want = (u32)c->r[RAX] & all;
    if (p & 63) return false;
    u64 bv = ld(p + 512, 8), comp = ld(p + 520, 8);
    bool packed = comp >> 63;
    if (bv & ~(u64)all || (packed ? (comp & ~(1ull << 63) & ~(u64)all) || (bv & ~comp) : comp != 0)) return false;
    V128 t[32];
    x87_fxsave(c, (u64)t); // giữ phần không được hỏi
    u8 *b = (u8 *)t;
    u32 mx = get_mxcsr(c);
    if (want & 1) {
        if (bv & 1) { memcpy(b, (void *)p, 24); memcpy(b + 32, (void *)(p + 32), 128); }
        else { memset(b, 0, 24); memset(b + 32, 0, 128); b[0] = 0x7f; b[1] = 3; }
    }
    if (packed ? want & 2 : want & 6) mx = packed && !(bv & 2) ? 0x1f80 : (u32)ld(p + 24, 4);
    if (mx >> 16) return false;
    if (want & 2) { if (bv & 2) memcpy(b + 160, (void *)(p + 160), 256); else memset(b + 160, 0, 256); }
    if (want & 4) { if (bv & 4) { V128 h[16]; memcpy(h, (void *)(p + 576), 256); barrier(); memcpy(c->yh, h, 256); } else memset(c->yh, 0, 256); }
    after_load();
    memcpy(b + 24, &mx, 4);
    x87_fxrstor(c, (u64)t);
    return true;
}

// RDTSC chạy 2,5 tỉ nhịp mỗi giây. Trên ARM lấy từ đồng hồ của chip, để mã dịch thẳng (jit.c) và chỗ này luôn cho cùng một dãy số
#ifdef __aarch64__
u64 tsc_step(void);
u64 tsc_step(void) { static _Atomic u64 step; u64 s = atomic_load_explicit(&step, memory_order_relaxed), f; if (!s) { __asm__("mrs %0, cntfrq_el0" : "=r"(f)); s = (u64)(((unsigned __int128)2500000000ull << 32) / f); atomic_store_explicit(&step, s, memory_order_relaxed); } return s; }
static u64 tsc(void) { u64 t; __asm__ volatile("isb\nmrs %0, cntvct_el0" : "=r"(t)); return (u64)((unsigned __int128)t * tsc_step() >> 32); }
#else
static u64 tsc(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); u64 ns = (u64)t.tv_sec * 1000000000ull + (u64)t.tv_nsec; return ns * 5 / 2; }
#endif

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
u32 get_mxcsr(Cpu *c) { // cờ ngoại lệ cộng dồn nằm ở FPU của máy, chỉ gom lại khi có người hỏi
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
    if (p & 8) r = (p & 3) != 3 && (r || un); // 16 kiểu của AVX: nhóm này coi "không so được" là đúng, và 3 là luôn sai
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

// Đổi sang số nguyên. trunc: cắt phần lẻ; không thì theo chế độ làm tròn đang đặt.
static u64 d2i(double x, int n, bool cut) {
    if (!(x >= -9223372036854775808.0 && x < 9223372036854775808.0)) { feraiseexcept(FE_INVALID); return 1ull << (8 * n - 1); }
    i64 v = cut ? (i64)x : llrint(x);
    return n == 8 ? (u64)v : v == (i32)v ? (u32)v : (feraiseexcept(FE_INVALID), 0x80000000u); // vượt tầm: cờ IE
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
        if (i->vex) c->yh[0] = (V128){ .q = { 0, 0 } };
    }
    put_flags(c, la < N, lb < N, r != 0, r & 1, 1);
}

// ---------------------------------------------------------------- BMI

static void bmi(Cpu *c, const Insn *i, u64 s) { // s: toán hạng r/m
    int n = i->size, op = i->op, bits = 8 * n;
    u64 v = i->v == NOREG ? 0 : rr(c, K_R, i->v, n), r;
    switch (op) {
    case O_ANDN: r = f_log(c, ~v & s, n); break;
    case O_BEXTR: {
        int from = v & 0xff, len = v >> 8 & 0xff;
        r = from < bits ? s >> from : 0;
        if (len < 64) r &= (1ull << len) - 1;
        f_log(c, r, n); c->nzcv &= FZ;
        break;
    }
    case O_BLSI: r = f_log(c, s & -s, n); set_cf(c, s != 0); break;
    case O_BLSMSK: r = f_log(c, s ^ (s - 1), n); set_cf(c, s == 0); break;
    case O_BLSR: r = f_log(c, s & (s - 1), n); set_cf(c, s == 0); break;
    case O_BZHI: { int k = v & 0xff; r = f_log(c, k < bits ? s & ((1ull << k) - 1) : s, n); set_cf(c, k >= bits); break; }
    case O_MULX: { u128 t = (u128)rr(c, K_R, RDX, n) * s; wr(c, K_R, i->v, n, (u64)t); r = (u64)(t >> bits); break; } // hai đích trùng nhau: giữ nửa cao
    case O_PDEP: r = 0; for (u64 m = s; m; m &= m - 1, v >>= 1) if (v & 1) r |= m & -m; break;
    case O_PEXT: { int k = 0; r = 0; for (u64 m = s; m; m &= m - 1, k++) if (v & m & -m) r |= 1ull << k; break; }
    case O_RORX: { int k = i->imm & (bits - 1); r = k ? s >> k | s << (bits - k) : s; break; }
    case O_SARX: r = (u64)(sx(s, n) >> (v & (bits - 1))); break;
    case O_SHLX: r = s << (v & (bits - 1)); break;
    default: r = s >> (v & (bits - 1));
    }
    wr(c, K_R, i->d, n, r);
}

// ---------------------------------------------------------------- AES, SHA, nhân không nhớ

static u8 sbox[256], inv_sbox[256];
static inline u8 xtime(u8 v) { return (u8)(v << 1 ^ (v >> 7) * 0x1b); }
static u8 gmul(u8 a, u8 b) { u8 r = 0; for (; b; b >>= 1, a = xtime(a)) if (b & 1) r ^= a; return r; }
__attribute__((constructor)) static void make_sbox(void) { // p chạy qua mọi phần tử khác 0 của GF(2^8), q là nghịch đảo của p
    u8 p = 1, q = 1;
    do {
        p = p ^ xtime(p);
        q ^= q << 1; q ^= q << 2; q ^= q << 4; if (q >> 7) q ^= 9;
        u8 v = q ^ (u8)(q << 1 | q >> 7) ^ (u8)(q << 2 | q >> 6) ^ (u8)(q << 3 | q >> 5) ^ (u8)(q << 4 | q >> 4) ^ 0x63;
        sbox[p] = v;
    } while (p != 1);
    sbox[0] = 0x63;
    for (int k = 0; k < 256; k++) inv_sbox[sbox[k]] = (u8)k;
}
static V128 mix(V128 v, bool inverse) {
    V128 r;
    static const u8 fwd[4] = { 2, 3, 1, 1 }, inv[4] = { 14, 11, 13, 9 };
    const u8 *m = inverse ? inv : fwd;
    for (int k = 0; k < 16; k++) { r.b[k] = 0; for (int j = 0; j < 4; j++) r.b[k] ^= gmul(v.b[(k & 12) | ((k + j) & 3)], m[j]); }
    return r;
}
static V128 aes(int op, V128 d, V128 key) {
    V128 r;
    bool dec = op == O_V_AESDEC || op == O_V_AESDECLAST;
    for (int k = 0; k < 16; k++) r.b[k] = dec ? inv_sbox[d.b[(k - 4 * (k & 3)) & 15]] : sbox[d.b[(k + 4 * (k & 3)) & 15]]; // dịch hàng rồi thay byte
    if (op == O_V_AESENC || op == O_V_AESDEC) r = mix(r, dec);
    r.q[0] ^= key.q[0]; r.q[1] ^= key.q[1];
    return r;
}
static inline u32 rol(u32 v, int k) { return v << k | v >> (32 - k); }
static inline u32 ror(u32 v, int k) { return v >> k | v << (32 - k); }
static V128 sha(int op, V128 d, V128 s, u32 imm, V128 wk) {
    V128 r = d;
#define G0(x) (ror(x, 7) ^ ror(x, 18) ^ (x) >> 3)
#define G1(x) (ror(x, 17) ^ ror(x, 19) ^ (x) >> 10)
    switch (op) {
    case O_V_SHA1RNDS4: {
        static const u32 key[4] = { 0x5a827999, 0x6ed9eba1, 0x8f1bbcdc, 0xca62c1d6 };
        u32 a = d.d[3], b = d.d[2], x = d.d[1], y = d.d[0], e = 0; int f = imm & 3;
        for (int k = 0; k < 4; k++) {
            u32 t = f == 0 ? (b & x) ^ (~b & y) : f == 2 ? (b & x) ^ (b & y) ^ (x & y) : b ^ x ^ y;
            t += rol(a, 5) + s.d[3 - k] + e + key[f];
            e = y; y = x; x = rol(b, 30); b = a; a = t;
        }
        r.d[3] = a; r.d[2] = b; r.d[1] = x; r.d[0] = y;
        break;
    }
    case O_V_SHA1NEXTE: r = s; r.d[3] += rol(d.d[3], 30); break;
    case O_V_SHA1MSG1: r.d[3] = d.d[1] ^ d.d[3]; r.d[2] = d.d[0] ^ d.d[2]; r.d[1] = s.d[3] ^ d.d[1]; r.d[0] = s.d[2] ^ d.d[0]; break;
    case O_V_SHA1MSG2: r.d[3] = rol(d.d[3] ^ s.d[2], 1); r.d[2] = rol(d.d[2] ^ s.d[1], 1); r.d[1] = rol(d.d[1] ^ s.d[0], 1); r.d[0] = rol(d.d[0] ^ r.d[3], 1); break;
    case O_V_SHA256RNDS2: {
        u32 a = s.d[3], b = s.d[2], x = d.d[3], y = d.d[2], e = s.d[1], f = s.d[0], g = d.d[1], h = d.d[0];
        for (int k = 0; k < 2; k++) {
            u32 t = h + wk.d[k] + ((e & f) ^ (~e & g)) + (ror(e, 6) ^ ror(e, 11) ^ ror(e, 25)), u = ((a & b) ^ (a & x) ^ (b & x)) + (ror(a, 2) ^ ror(a, 13) ^ ror(a, 22));
            h = g; g = f; f = e; e = y + t; y = x; x = b; b = a; a = t + u;
        }
        r.d[3] = a; r.d[2] = b; r.d[1] = e; r.d[0] = f;
        break;
    }
    case O_V_SHA256MSG1: r.d[3] = d.d[3] + G0(s.d[0]); r.d[2] = d.d[2] + G0(d.d[3]); r.d[1] = d.d[1] + G0(d.d[2]); r.d[0] = d.d[0] + G0(d.d[1]); break;
    default: r.d[0] = d.d[0] + G1(s.d[2]); r.d[1] = d.d[1] + G1(s.d[3]); r.d[2] = d.d[2] + G1(r.d[0]); r.d[3] = d.d[3] + G1(r.d[1]);
    }
#undef G0
#undef G1
    return r;
}
static V128 clmul(u64 a, u64 b) {
    V128 r = { .q = { 0, 0 } };
    for (int k = 0; k < 64; k++) if (b >> k & 1) { r.q[0] ^= a << k; if (k) r.q[1] ^= a >> (64 - k); }
    return r;
}

// ---------------------------------------------------------------- FMA, F16C

// a * b + z, làm tròn một lần. NaN: lấy a, rồi b, rồi z.
static u32 fma32(u32 a, u32 b, u32 z, bool neg_mul, bool neg_add) {
    if (nan32(a)) return a | QS;
    if (nan32(b)) return b | QS;
    if (nan32(z)) return z | QS;
    u32 v = fbits(fmaf(mkf(neg_mul ? a ^ 1u << 31 : a), mkf(b), mkf(neg_add ? z ^ 1u << 31 : z)));
    return nan32(v) ? 0xffc00000u : v;
}
static u64 fma64(u64 a, u64 b, u64 z, bool neg_mul, bool neg_add) {
    if (nan64(a)) return a | QD;
    if (nan64(b)) return b | QD;
    if (nan64(z)) return z | QD;
    u64 v = dbits(fma(mkd(neg_mul ? a ^ 1ull << 63 : a), mkd(b), mkd(neg_add ? z ^ 1ull << 63 : z)));
    return nan64(v) ? 0xfff8000000000000ull : v;
}
static V128 fma_lane(const Insn *i, V128 d, V128 v, V128 s) { // d: đích cũ
    V128 a = i->cond == 0 ? d : v, b = i->cond == 1 ? d : s, z = i->cond == 0 ? v : i->cond == 1 ? s : d, r = d;
    bool mul = i->op == O_V_FNMADD || i->op == O_V_FNMSUB, add = i->op == O_V_FMSUB || i->op == O_V_FNMSUB;
    int one = i->esc >> 1 & 1;
#define SUB(k) (i->op == O_V_FMADDSUB ? !((k) & 1) : i->op == O_V_FMSUBADD ? (k) & 1 : add)
    if (i->esc & 1) for (int k = 0; k < (one ? 1 : 2); k++) r.q[k] = fma64(a.q[k], b.q[k], z.q[k], mul, SUB(k));
    else for (int k = 0; k < (one ? 1 : 4); k++) r.d[k] = fma32(a.d[k], b.d[k], z.d[k], mul, SUB(k));
#undef SUB
    return r;
}
static u32 half_to_float(u32 h) {
    u32 sign = (h & 0x8000) << 16, e = h >> 10 & 31, m = h & 0x3ff;
    if (e == 31) return sign | 0x7f800000 | m << 13 | (m ? QS : 0);
    if (!e) {
        if (!m) return sign;
        int k = __builtin_clz(m) - 21; // đẩy bit cao nhất về vị trí 10
        return sign | (u32)(113 - k) << 23 | (m << k & 0x3ff) << 13;
    }
    return sign | (e + 112) << 23 | m << 13;
}
static u32 float_to_half(u32 f, int mode, bool daz) { // mode theo MXCSR: 0 gần nhất, 1 xuống, 2 lên, 3 cắt
    u32 sign = f >> 16 & 0x8000, a = f & 0x7fffffff;
    // Normal half exponent, nearest-even. Carry into exp=31 gives infinity.
    if (!mode && a - 0x38800000u < 0x48000000u - 0x38800000u)
        return sign | ((a - 0x38000000u + 0xfffu + ((a >> 13) & 1u)) >> 13);
    if (a > 0x7f800000) return sign | 0x7e00 | (a >> 13 & 0x1ff);
    if (a == 0x7f800000) return sign | 0x7c00;
    if (a < 0x800000 && daz) a = 0;
    if (!a) return sign;
    int e = (int)(a >> 23) - 127;
    u32 m = a < 0x800000 ? a : (a & 0x7fffff) | 0x800000;
    bool away = mode == (sign ? 1 : 2);
    if (e > 15) return sign | (!mode || away ? 0x7c00 : 0x7bff);
    int cut = e >= -14 ? 13 : -1 - e;
    if (cut > 25) cut = 25;
    u32 q = m >> cut, left = m & ((1u << cut) - 1), half = 1u << (cut - 1);
    if (mode ? away && left : left > half || (left == half && q & 1)) q++;
    return sign | ((e >= -14 ? (u32)(e + 14) << 10 : 0) + q); // tràn phần lẻ thì tự sang số mũ kế
}

// ---------------------------------------------------------------- SSE và AVX

// Một nửa 128 bit của phép tính. d là toán hạng thứ nhất (đích cũ, hoặc vvvv), m là mặt nạ của BLENDV.
static V128 lane(Cpu *c, const Insn *i, V128 d, V128 s, V128 m, u32 imm) {
    const int op = i->op, n = i->size, how = imm & (i->vex ? 15 : 7); // how: kiểu so sánh; 16 kiểu sau của AVX chỉ khác ở cờ ngoại lệ
    V128 r = d;
#define EACH(F, N, E) do { for (int k = 0; k < (N); k++) r.F[k] = (E); } while (0)
    switch (op) {
    // ---- chép
    case O_V_MOV: r = s; break;
    case O_V_MOVSS: if (i->sk == K_M) r = s; else r.d[0] = s.d[0]; break;
    case O_V_MOVSD: if (i->sk == K_M) r = s; else r.q[0] = s.q[0]; break;
    case O_V_MOVQ: r.q[0] = s.q[0]; r.q[1] = 0; break;
    case O_V_MOVD: r.q[0] = zx(s.q[0], n); r.q[1] = 0; break;
    case O_V_LOADL: r.q[0] = i->sk == K_M ? s.q[0] : s.q[1]; break; // dạng thanh ghi là MOVHLPS
    case O_V_LOADH: r.q[1] = s.q[0]; break;
    case O_V_MOVSLDUP: EACH(d, 4, s.d[k & 2]); break;
    case O_V_MOVSHDUP: EACH(d, 4, s.d[k | 1]); break;
    case O_V_MOVDDUP: r.q[0] = r.q[1] = s.q[0]; break;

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
    case O_V_CMPPS: EACH(d, 4, cmp32(d.d[k], s.d[k], how)); break;
    case O_V_CMPPD: EACH(q, 2, cmp64(d.q[k], s.q[k], how)); break;
    case O_V_CMPSS: r.d[0] = cmp32(d.d[0], s.d[0], how); break;
    case O_V_CMPSD: r.q[0] = cmp64(d.q[0], s.q[0], how); break;
    case O_V_RSQRTPS: EACH(d, 4, rsqrt32(0, s.d[k])); break;
    case O_V_RSQRTSS: r.d[0] = rsqrt32(0, s.d[0]); break;
    case O_V_RCPPS: EACH(d, 4, rcp32(0, s.d[k])); break;
    case O_V_RCPSS: r.d[0] = rcp32(0, s.d[0]); break;
    case O_V_AND: EACH(q, 2, d.q[k] & s.q[k]); break;
    case O_V_ANDN: EACH(q, 2, ~d.q[k] & s.q[k]); break;
    case O_V_OR: EACH(q, 2, d.q[k] | s.q[k]); break;
    case O_V_XOR: EACH(q, 2, d.q[k] ^ s.q[k]); break;
    case O_V_SI2SS: r.f[0] = n == 8 ? (float)s.sq[0] : (float)s.sd[0]; break;
    case O_V_SI2SD: r.g[0] = n == 8 ? (double)s.sq[0] : (double)s.sd[0]; break;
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
    case O_V_PBLENDVB: EACH(b, 16, m.b[k] >> 7 ? s.b[k] : d.b[k]); break;
    case O_V_BLENDVPS: EACH(d, 4, m.d[k] >> 31 ? s.d[k] : d.d[k]); break;
    case O_V_BLENDVPD: EACH(q, 2, m.q[k] >> 63 ? s.q[k] : d.q[k]); break;
    case O_V_INSERTPS: { u32 v = i->sk == K_M ? s.d[0] : s.d[imm >> 6 & 3]; r.d[imm >> 4 & 3] = v; for (int k = 0; k < 4; k++) if (imm >> k & 1) r.d[k] = 0; break; }
    case O_V_PINSRB: r.b[imm & 15] = s.b[0]; break;
    case O_V_PINSRW: r.w[imm & 7] = s.w[0]; break;
    case O_V_PINSRD: if (n == 8) r.q[imm & 1] = s.q[0]; else r.d[imm & 3] = s.d[0]; break;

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
    // ---- chỉ có ở AVX, và nhóm mật mã
    case O_V_PERMILPS: if (i->v == NOREG) EACH(d, 4, s.d[imm >> 2 * k & 3]); else EACH(d, 4, d.d[s.d[k] & 3]); break;
    case O_V_PERMILPD: if (i->v == NOREG) EACH(q, 2, s.q[imm >> k & 1]); else EACH(q, 2, d.q[s.q[k] >> 1 & 1]); break;
    case O_V_SLLVD: EACH(d, 4, s.d[k] > 31 ? 0 : d.d[k] << s.d[k]); break;
    case O_V_SRLVD: EACH(d, 4, s.d[k] > 31 ? 0 : d.d[k] >> s.d[k]); break;
    case O_V_SRAVD: EACH(sd, 4, d.sd[k] >> (s.d[k] > 31 ? 31 : s.d[k])); break;
    case O_V_SLLVQ: EACH(q, 2, s.q[k] > 63 ? 0 : d.q[k] << s.q[k]); break;
    case O_V_SRLVQ: EACH(q, 2, s.q[k] > 63 ? 0 : d.q[k] >> s.q[k]); break;
    case O_V_CVTPH2PS: EACH(d, 4, half_to_float(s.w[k])); break;
    case O_V_AESENC: case O_V_AESENCLAST: case O_V_AESDEC: case O_V_AESDECLAST: r = aes(op, d, s); break;
    case O_V_AESIMC: r = mix(s, true); break;
    case O_V_AESKEYGEN: for (int k = 0; k < 4; k++) { u32 w = s.d[k | 1]; for (int j = 0; j < 4; j++) r.b[4 * k + j] = sbox[w >> 8 * j & 0xff]; if (k & 1) r.d[k] = ror(r.d[k], 8) ^ (imm & 0xff); } break;
    case O_V_PCLMULQDQ: r = clmul(d.q[imm & 1], s.q[imm >> 4 & 1]); break;
    case O_V_SHA1RNDS4: case O_V_SHA1NEXTE: case O_V_SHA1MSG1: case O_V_SHA1MSG2: case O_V_SHA256RNDS2: case O_V_SHA256MSG1: case O_V_SHA256MSG2: r = sha(op, d, s, imm, c->x[0]); break;
    default: die("thiếu lệnh SSE %s", op_name[op]);
    }
#undef EACH
    return r;
}

static void gather(Cpu *c, const Insn *i, u64 p) { // mỗi làn xong là ghi ngay cả đích lẫn mặt nạ: vấp lỗi giữa chừng thì chạy lại chỉ làm phần còn thiếu
    int z = i->msize, zi = i->cond, L = i->size, count = L / (z > zi ? z : zi);
    // AVX2 gathers with matching index and data widths. Retire each active lane before the next
    // potentially faulting load, including when the index is negative.
    if (z == zi && (z == 4 || z == 8) && !i->a32) {
        for (int h = 0; h < L / 16; ++h) {
            V128 *bank = h ? c->yh : c->x;
            V128 *mask = &bank[i->v];
            if (z == 8) {
                for (int j = 0; j < 2; ++j) {
                    if (!(mask->q[j] >> 63)) continue;
                    u64 index = bank[i->s].q[j];
                    bank[i->d].q[j] = ld(p + (index << i->scale), 8);
                    mask->q[j] = 0;
                    barrier();
                }
                continue;
            }
            if (!((mask->q[0] | mask->q[1]) & 0x8000000080000000ull)) continue;
            for (int j = 0; j < 4; ++j) {
                if (!(mask->d[j] >> 31)) continue;
                u64 index = (u64)(i64)(i32)bank[i->s].d[j];
                bank[i->d].d[j] = (u32)ld(p + (index << i->scale), 4);
                mask->d[j] = 0;
                barrier();
            }
        }
        if (L == 16) c->yh[i->d] = (V128){0};
        c->x[i->v] = c->yh[i->v] = (V128){0};
        return;
    }
#define HALF(r, k, z) ((k) * (z) < 16 ? &c->x[r] : &c->yh[r])
#define AT(r, k, z) (HALF(r, k, z)->b + (k) * (z) % 16)
    // Decode rejects aliases between destination, mask and index. Read the
    // index in place, including mixed widths, and fold segment setup once.
    u64 seg = i->a32 ? seg_base(c, i) : 0;
    u64 base = p - seg;
    for (int k = 0; k < count; k++) {
        if (!(AT(i->v, k, z)[z - 1] >> 7)) continue;
        const V128 *indices = HALF(i->s, k, zi);
        u64 index = zi == 4 ? (u64)(i64)(i32)indices->d[k & 3] : indices->q[k & 1];
        u64 at = base + (index << i->scale);
        if (i->a32) at = (u32)at + seg;
        u64 v = ld(at, z);
        memcpy(AT(i->d, k, z), &v, z);
        memset(AT(i->v, k, z), 0, z);
        barrier();
    }
#undef AT
#undef HALF
    if (count * z == 8) c->x[i->d].q[1] = 0;
    if (count * z < 32) c->yh[i->d] = (V128){ .q = { 0, 0 } };
    c->x[i->v] = c->yh[i->v] = (V128){ .q = { 0, 0 } };
}

static void sse(Cpu *c, const Insn *i, u64 p) {
    static const V128 zero;
    const int op = i->op, n = i->size;
    const bool vex = i->vex, wide = vex && n == 32;
    const u32 imm = i->imm;
    V128 s, sh = zero, d = zero, dh = zero, r, rh = zero;
    // Lệnh không theo khuôn "hai nguồn, một đích"
    switch (op) {
    case O_V_ZEROALL: memset(c->x, 0, sizeof c->x); memset(c->yh, 0, sizeof c->yh); return;
    case O_V_ZEROUPPER: memset(c->yh, 0, sizeof c->yh); return;
    case O_V_GATHER: gather(c, i, p); return;
    case O_V_MASKMOVD: case O_V_MASKMOVQ: {
        int z = op == O_V_MASKMOVD ? 4 : 8;
        // Preserve masked fault suppression and commit loads only after all
        // active lanes succeed. Stores need no temporary vector copies.
        V128 result[2];
        bool store = i->dk == K_M;
        if (!store) result[0] = result[1] = zero;
        for (int h = 0; h < n / 16; ++h) {
            const V128 *mask = h ? &c->yh[i->v] : &c->x[i->v];
            if (!((mask->q[0] | mask->q[1]) & (z == 4 ? 0x8000000080000000ull : 0x8000000000000000ull)))
                continue;
            const V128 *src = store ? (h ? &c->yh[i->s] : &c->x[i->s]) : NULL;
            for (int j = 0; j < 16; j += z) {
                if (!(mask->b[j + z - 1] & 128)) continue;
                u64 at = p + (u64)(16 * h + j), v = 0;
                if (store) { memcpy(&v, src->b + j, z); sto(at, z, v); }
                else { v = ld(at, z); memcpy(result[h].b + j, &v, z); }
            }
        }
        if (!store) c->x[i->d] = result[0], c->yh[i->d] = result[1];
        return;
    }
    }
    // Nguồn: XMM, bộ nhớ (thiếu thì bù 0), thanh ghi thường, hoặc hằng số của lệnh dịch bit.
    if (i->sk == K_X) { s = c->x[i->s]; if (wide) sh = c->yh[i->s]; }
    else {
        s = zero;
        if (i->sk == K_M) { if (i->msize >= 16) { s = ld16(p); if (i->msize == 32) sh = ld16(p + 16); } else s.q[0] = ld(p, i->msize); }
        else if (i->sk == K_R) s.q[0] = rr(c, K_R, i->s, n);
        else if (i->sk == K_I) s.q[0] = i->imm;
    }
    if (i->v != NOREG) { d = c->x[i->v]; if (wide) dh = c->yh[i->v]; }
    else if (i->dk == K_X) { d = c->x[i->d]; if (wide) dh = c->yh[i->d]; }

    switch (op) {
    // ---- ghi ra bộ nhớ
    case O_V_MOV: if (i->dk == K_M) { sto16(p, &s); if (wide) sto16(p + 16, &sh); return; } break;
    case O_V_MOVSS: if (i->dk == K_M) { sto(p, 4, s.d[0]); return; } break;
    case O_V_MOVSD: case O_V_MOVQ: if (i->dk == K_M) { sto(p, 8, s.q[0]); return; } break;
    case O_V_STOREL: sto(p, 8, s.q[0]); return;
    case O_V_STOREH: sto(p, 8, s.q[1]); return;
    case O_V_MASKMOV: { u64 a = (i->a32 ? (u32)c->r[RDI] : c->r[RDI]) + seg_base(c, i); for (int k = 0; k < 16; k++) if (s.b[k] >> 7) sto(a + k, 1, d.b[k]); return; }
    case O_V_EXTRACTF128:
        r = imm & 1 ? sh : s;
        if (i->dk == K_M) sto16(p, &r); else { c->x[i->d] = r; c->yh[i->d] = zero; }
        return;
    case O_V_CVTPS2PH: {
        int mode = imm & 4 ? c->mxcsr >> 13 & 3 : imm & 3; bool daz = c->mxcsr & 0x40;
        r = zero;
        for (int k = 0; k < 4; k++) { r.w[k] = float_to_half(s.d[k], mode, daz); if (wide) r.w[4 + k] = float_to_half(sh.d[k], mode, daz); }
        if (i->dk != K_M) { c->x[i->d] = r; c->yh[i->d] = zero; } else if (wide) sto16(p, &r); else sto(p, 8, r.q[0]);
        return;
    }
    // ---- ra thanh ghi thường
    case O_V_MOVD:
        if (i->dk == K_M) { sto(p, n, s.q[0]); return; }
        if (i->dk == K_R) { wr(c, K_R, i->d, n, s.q[0]); return; }
        break;
    case O_V_TSS2SI: wr(c, K_R, i->d, n, d2i(s.f[0], n, true)); return;
    case O_V_TSD2SI: wr(c, K_R, i->d, n, d2i(s.g[0], n, true)); return;
    case O_V_SS2SI: wr(c, K_R, i->d, n, d2i(s.f[0], n, false)); return;
    case O_V_SD2SI: wr(c, K_R, i->d, n, d2i(s.g[0], n, false)); return;
    case O_V_PEXTRB: case O_V_PEXTRW: case O_V_PEXTRD: case O_V_EXTRACTPS: {
        int z = op == O_V_PEXTRB ? 1 : op == O_V_PEXTRW ? 2 : op == O_V_PEXTRD ? n : 4;
        u64 v = z == 1 ? s.b[imm & 15] : z == 2 ? s.w[imm & 7] : z == 4 ? s.d[imm & 3] : s.q[imm & 1];
        if (i->dk == K_M) sto(p, z, v); else c->r[i->d] = v;
        return;
    }
    case O_V_MOVMSKPS: { u32 v = 0; for (int k = 0; k < 4; k++) v |= s.d[k] >> 31 << k | sh.d[k] >> 31 << (k + 4); c->r[i->d] = v; return; }
    case O_V_MOVMSKPD: c->r[i->d] = s.q[0] >> 63 | s.q[1] >> 63 << 1 | sh.q[0] >> 63 << 2 | sh.q[1] >> 63 << 3; return;
    case O_V_PMOVMSKB: { u32 v = 0; for (int k = 0; k < 16; k++) v |= (u32)(s.b[k] >> 7) << k | (u32)(sh.b[k] >> 7) << (k + 16); c->r[i->d] = v; return; }
    // ---- chỉ đặt cờ
    case O_V_COMISS: { float a = d.f[0], b = s.f[0]; comis(c, a < b, a == b, a != a || b != b); return; }
    case O_V_COMISD: { double a = d.g[0], b = s.g[0]; comis(c, a < b, a == b, a != a || b != b); return; }
    case O_V_PTEST: case O_V_TESTPS: case O_V_TESTPD: {
        u64 m = op == O_V_PTEST ? ~0ull : op == O_V_TESTPS ? 0x8000000080000000ull : 1ull << 63;
        u64 z = (d.q[0] & s.q[0]) | (d.q[1] & s.q[1]) | (dh.q[0] & sh.q[0]) | (dh.q[1] & sh.q[1]);
        u64 y = (~d.q[0] & s.q[0]) | (~d.q[1] & s.q[1]) | (~dh.q[0] & sh.q[0]) | (~dh.q[1] & sh.q[1]);
        put_flags(c, 0, !(z & m), !(y & m), 0, 1);
        return;
    }
    case O_V_PCMPESTRM: case O_V_PCMPESTRI: case O_V_PCMPISTRM: case O_V_PCMPISTRI: pcmpstr(c, i, &d, &s); return;
    // ---- đi qua ranh giới hai nửa
    case O_V_BROADCASTB: r.q[0] = r.q[1] = s.b[0] * 0x0101010101010101ull; rh = r; goto done;
    case O_V_BROADCASTW: r.q[0] = r.q[1] = s.w[0] * 0x0001000100010001ull; rh = r; goto done;
    case O_V_BROADCASTD: r.q[0] = r.q[1] = s.d[0] * 0x0000000100000001ull; rh = r; goto done;
    case O_V_BROADCASTQ: r.q[0] = r.q[1] = s.q[0]; rh = r; goto done;
    case O_V_BROADCASTF128: r = rh = s; goto done;
    case O_V_INSERTF128: r = imm & 1 ? d : s; rh = imm & 1 ? s : dh; goto done;
    case O_V_PERM2F128: {
        const V128 *t[4] = { &d, &dh, &s, &sh };
        r = imm & 8 ? zero : *t[imm & 3]; rh = imm & 0x80 ? zero : *t[imm >> 4 & 3];
        goto done;
    }
    case O_V_PERMQ: {
        u64 t[4] = { s.q[0], s.q[1], sh.q[0], sh.q[1] };
        r.q[0] = t[imm & 3]; r.q[1] = t[imm >> 2 & 3]; rh.q[0] = t[imm >> 4 & 3]; rh.q[1] = t[imm >> 6 & 3];
        goto done;
    }
    case O_V_PERMD: {
        u32 t[8]; memcpy(t, &s, 16); memcpy(t + 4, &sh, 16);
        for (int k = 0; k < 4; k++) { r.d[k] = t[d.d[k] & 7]; rh.d[k] = t[dh.d[k] & 7]; }
        goto done;
    }
    case O_V_FMADD: case O_V_FMSUB: case O_V_FNMADD: case O_V_FNMSUB: case O_V_FMADDSUB: case O_V_FMSUBADD:
        r = fma_lane(i, c->x[i->d], d, s); if (wide) rh = fma_lane(i, c->yh[i->d], dh, sh);
        goto done;
    }
    {
        V128 m = c->x[0], mh = zero;
        u32 up = imm; // hằng số cho nửa cao, khi hai nửa dùng những bit khác nhau
        if (vex) switch (op) {
        case O_V_PBLENDVB: case O_V_BLENDVPS: case O_V_BLENDVPD: m = c->x[imm]; mh = c->yh[imm]; break;
        case O_V_BLENDPS: up = imm >> 4; break;
        case O_V_BLENDPD: case O_V_SHUFPD: case O_V_PERMILPD: up = imm >> 2; break;
        case O_V_MPSADBW: up = imm >> 3; break;
        case O_V_PSRLW: case O_V_PSRLD: case O_V_PSRLQ: case O_V_PSLLW: case O_V_PSLLD: case O_V_PSLLQ: case O_V_PSRAW: case O_V_PSRAD: sh = s; break;
        // Lệnh nới cỡ: nửa cao lấy phần kế tiếp của nguồn
        case O_V_PMOVSXBW: case O_V_PMOVZXBW: case O_V_PMOVSXWD: case O_V_PMOVZXWD: case O_V_PMOVSXDQ: case O_V_PMOVZXDQ: case O_V_PS2PD: case O_V_DQ2PD: case O_V_CVTPH2PS: sh.q[0] = s.q[1]; break;
        case O_V_PMOVSXBD: case O_V_PMOVZXBD: case O_V_PMOVSXWQ: case O_V_PMOVZXWQ: sh.q[0] = s.q[0] >> 32; break;
        case O_V_PMOVSXBQ: case O_V_PMOVZXBQ: sh.q[0] = s.q[0] >> 16; break;
        }
        r = lane(c, i, d, s, m, imm);
        if (wide) {
            rh = lane(c, i, dh, sh, mh, up);
            if (op == O_V_PD2PS || op == O_V_PD2DQ || op == O_V_TPD2DQ) { r.q[1] = rh.q[0]; rh = zero; }
        }
    }
done:
    c->x[i->d] = r;
    if (vex) c->yh[i->d] = wide ? rh : zero; // cỡ 128 và vô hướng: xoá nửa cao
}

// ---------------------------------------------------------------- vòng chính

// Ngoại lệ số thực không bị che. Mã Windows: che thì chỉ ghi cờ, không che thì lệnh SSE báo lỗi tại chỗ và đích giữ nguyên,
// còn x87 để lỗi treo lại tới lệnh x87 có chờ (hay FWAIT) kế tiếp.
static bool sse_may_trap(int op) { // không kể các phép so sánh, MIN, MAX: chúng chỉ báo lỗi với NaN và hầu như chỉ dùng để tìm NaN
    return (op >= O_V_ADDPS && op <= O_V_SUBSD) || (op >= O_V_DIVPS && op <= O_V_DIVSD) || (op >= O_V_SQRTPS && op <= O_V_SQRTSD) || (op >= O_V_SI2SS && op <= O_V_TPD2DQ) ||
           (op >= O_V_HADDPS && op <= O_V_ADDSUBPD) || op == O_V_DPPS || op == O_V_DPPD || (op >= O_V_FMADD && op <= O_V_FMSUBADD);
}
static u32 host_fp_flags(void) { int e = fetestexcept(FE_ALL_EXCEPT); return (e & FE_INVALID ? 1 : 0) | (e & FE_DIVBYZERO ? 4 : 0) | (e & FE_OVERFLOW ? 8 : 0) | (e & FE_UNDERFLOW ? 16 : 0) | (e & FE_INEXACT ? 32 : 0); }
static bool sse_trap(Cpu *c, const Insn *i, u64 p, u64 next) { // true: đã chạy xong hoặc đã báo lỗi
    if (!sse_may_trap(i->op)) return false;
    get_mxcsr(c); feclearexcept(FE_ALL_EXCEPT);
    V128 x = c->x[i->d & 15], y = c->yh[i->d & 15]; u64 r = c->r[i->d & 15];
    sse(c, i, p);
    u32 all = host_fp_flags(), hit = all & ~(c->mxcsr >> 7) & 0x3f;
    c->mxcsr |= all; feclearexcept(FE_ALL_EXCEPT);
    if (!hit) { c->rip = next; return true; }
    c->x[i->d & 15] = x; c->yh[i->d & 15] = y; c->r[i->d & 15] = r;
    throw_code(c, next - i->len, wow_on ? hit & 7 ? 0xC00002B4 : 0xC00002B5 : // tiến trình 32 bit chỉ thấy STATUS_FLOAT_MULTIPLE_FAULTS, _TRAPS
               hit & 1 ? 0xC0000090 : hit & 4 ? 0xC000008E : hit & 8 ? 0xC0000091 : hit & 16 ? 0xC0000093 : 0xC000008F);
    return true;
}
static bool x87_waits(const Insn *i) { // FNSTSW, FNSTCW, FNSTENV, FNSAVE, FNCLEX, FNINIT không xét lỗi treo
    if (i->esc >= 0xfe) return false;
    if (i->dk == K_M || i->sk == K_M) { int g = i->modrm >> 3 & 7; return !((i->esc == 0xd9 || i->esc == 0xdd) && g >= 6); }
    return !(i->esc == 0xdb && i->modrm >= 0xe0 && i->modrm <= 0xe7) && !(i->esc == 0xdf && i->modrm == 0xe0);
}
static u32 x87_fault(u32 e, u32 sw) { return e & 1 ? sw & 0x40 ? 0xC0000092 : 0xC0000090 : e & 4 ? 0xC000008E : e & 2 ? 0xC000008D : e & 8 ? 0xC0000091 : e & 16 ? 0xC0000093 : 0xC000008F; }
static bool x87_pending(Cpu *c, const Insn *i, u64 next) {
    u32 e = c->fsw & ~c->fcw & 0x3f;
    if (e) throw_code(c, next - i->len, x87_fault(e, c->fsw));
    return e;
}
static void x87_unmasked(Cpu *c, const Insn *i, u64 p) { // lỗi biết trước khi tính (IE, DE, ZE) mà không che: toán hạng còn nguyên trên ngăn xếp
    long double st[8]; u32 top = c->ftop, tag = c->ftag, sw = c->fsw; memcpy(st, c->st, sizeof st);
    if (i->dk == K_M || i->sk == K_M) x87_exec_mem(c, i, p); else x87_exec_reg(c, i);
    if (x87_waits(i) && c->fsw & ~sw & ~c->fcw & 7 && !((i->esc == 0xd9 || i->esc == 0xdd) && (i->modrm >> 3 & 7) >= 4 && i->modrm < 0xc0)) { memcpy(c->st, st, sizeof st); c->ftop = top; c->ftag = tag; }
}

void execute(Cpu *c, const Insn *i, u64 next) {
    if (__builtin_expect(wow_on, 0) && execute32(c, i, next)) return;
    const int n = i->size, op = i->op;
    u64 a, b, r, p = 0;
    if (i->dk == K_M || i->sk == K_M) p = ea(c, i);
    if (op_is_vec(op)) { if (__builtin_expect(~c->mxcsr & 0x1f80, 0) && sse_trap(c, i, p, next)) return; sse(c, i, p); c->rip = next; return; }
#define SRC(n) (i->sk == K_M ? ld(p, n) : i->sk == K_I ? zx(i->imm, n) : rr(c, i->sk, i->s, n))
#define DST(n) (i->dk == K_M ? ld(p, n) : i->dk == K_I ? i->imm : rr(c, i->dk, i->d, n))
#define PUT(n, v) do { u64 v_ = (v); if (i->dk == K_M) sto(p, n, v_); else wr(c, i->dk, i->d, n, v_); } while (0)
// Đọc, tính, ghi vào toán hạng đích. E tính từ a. Có lock thì lặp tới khi không ai chen vào giữa.
// Cờ mới chỉ được thấy sau khi đã ghi xong: nếu lượt ghi vấp trang cấm rồi chạy lại thì ADC, SBB, RCL còn cần CF cũ.
#define RMW(n, E) do { \
        u32 f_ = c->nzcv, q_ = c->pf; \
        a = DST(n); \
        if (i->dk != K_M) { r = (E); wr(c, i->dk, i->d, n, r); } \
        else for (;;) { \
            r = (E); \
            u32 nf_ = c->nzcv, nq_ = c->pf; \
            c->nzcv = f_; c->pf = q_; barrier(); \
            bool ok_ = true; \
            if (i->lock) { ok_ = cas(p, n, &a, r); if (ok_) full_fence(); } else sto(p, n, r); \
            if (ok_) { c->nzcv = nf_; c->pf = nq_; break; } \
        } } while (0)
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
        b = i->sk == K_I ? i->imm : (u8)c->r[RCX]; RMW(n, shift(c, op, a, b, n)); break;
    case O_SHLD: case O_SHRD: b = rr(c, i->sk, i->s, n); RMW(n, shift2(c, op == O_SHLD, a, b, i->cond ? c->r[RCX] : i->imm, n)); break;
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
        if (i->lock && op == O_BTS && (a & m) && fl_detail()) fl_inc(FL_RMW);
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
        a = ld(c->r[RSP], n);
        if (i->dk == K_M) sto(p + (i->base == RSP ? n : 0), n, a); // địa chỉ tính như thể rsp đã tăng
        c->r[RSP] += n;
        if (i->dk != K_M) wr(c, i->dk, i->d, n, a);
        break;
    case O_PUSHF: sto(c->r[RSP] - n, n, cpu_eflags(c)); c->r[RSP] -= n; break;
    case O_POPF: a = ld(c->r[RSP], n); cpu_set_eflags(c, (u32)a); c->r[RSP] += n; if (a & 0x100) { c->rip = next; single_step(c); return; } break; // TF
    case O_LAHF: wr(c, K_H, RAX, 1, (cpu_eflags(c) & 0xd5) | 2); break;
    case O_SAHF: { u32 ah = c->r[RAX] >> 8 & 0xff, v = c->nzcv & FV; put_flags(c, ah >> 7, ah >> 6 & 1, ah & 1, 0, !(ah >> 2 & 1)); c->nzcv |= v; c->af = ah >> 4 & 1; break; }
    case O_JMP: c->rip = SRC(8); return;
    case O_JCC: c->rip = cpu_cond(c, i->cond) ? i->imm : next; return;
    case O_CALL: a = SRC(8); sto(c->r[RSP] - 8, 8, next); c->r[RSP] -= 8; c->rip = a; return;
    case O_RET: a = ld(c->r[RSP], 8); c->r[RSP] += 8 + i->imm; c->rip = a; return;
    case O_LEAVE: b = n; a = ld(c->r[RBP], (int)b); c->r[RSP] = c->r[RBP] + b; wr(c, K_R, RBP, (int)b, a); break;
    case O_ENTER: {
        u64 sp = c->r[RSP] - n, bp = c->r[RBP], frame = sp;
        int level = i->imm >> 16;
        sto(sp, n, bp);
        for (int k = 1; k < level; k++) { bp -= n; sp -= n; sto(sp, n, ld(bp, n)); }
        if (level) { sp -= n; sto(sp, n, frame); }
        sp -= i->imm & 0xffff;
        sto(sp, n, ld(sp, n)); // CPU thử ghi ở đỉnh mới
        wr(c, K_R, RBP, n, frame); c->r[RSP] = sp;
        break;
    }
    case O_RETF: { // chỉ về được mã 64 bit
        u64 sp = c->r[RSP], to = ld(sp, n), cs = ld(sp + n, n) & 0xffff, fl = 0;
        if (cs != 0x33) { trap(c, i, next); return; }
        if (i->cond) { fl = ld(sp + 2 * n, n); c->r[RSP] = ld(sp + 3 * n, n); cpu_set_eflags(c, (u32)fl); } else c->r[RSP] = sp + 2 * n + i->imm;
        c->rip = to;
        if (fl & 0x100) single_step(c);
        return;
    }
    case O_LAR: lar(c, i, i->sk == K_M ? ld(p, 2) : rr(c, i->sk, i->s, 2)); break;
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
        if (a != acc) {
            if (i->lock && fl_detail()) fl_inc(FL_RMW);
            wr(c, K_R, RAX, n, a);
        }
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
        if (!ok && i->lock && fl_detail()) fl_inc(FL_RMW);
        c->nzcv = (c->nzcv & ~FZ) | (ok ? FZ : 0);
        break;
    }

    case O_MOVS: case O_STOS: case O_LODS: case O_SCAS: case O_CMPS: string_op(c, i); break;
    case O_XLAT: wr(c, K_R, RAX, 1, ld(seg_base(c, i) + (i->a32 ? (u32)(c->r[RBX] + (u8)c->r[RAX]) : c->r[RBX] + (u8)c->r[RAX]), 1)); break;
    case O_NOP:
        if (i->cond == 1 && ~c->fcw & 0x3f && x87_pending(c, i, next)) return; // FWAIT
        if (i->rep == 2 && i->len == 2 && spin_pause && !c->pauses--) { c->pauses = 63; c->rip = next; spin_pause(64); return; } // PAUSE
        break;
    case O_NATIVE: native_call(c, (u32)i->imm); return;
    case O_INT3: { u64 at = next - i->len; c->rip = at; raise(SIGTRAP); if (c->rip != at) return; break; }
    case O_BAD: case O_UD2: trap(c, i, next); return;
    case O_CPUID: cpuid(c); break;
    case O_RDTSC: a = tsc(); c->r[RAX] = (u32)a; c->r[RDX] = a >> 32; break;
    case O_RDTSCP: a = tsc(); c->r[RAX] = (u32)a; c->r[RDX] = a >> 32; c->r[RCX] = 0; break;
    case O_XGETBV: {
        u32 index = (u32)c->r[RCX];
        if (index > 1) { throw_code(c, next - i->len, 0xC0000005); return; }
        c->r[RAX] = index ? xstate_in_use(c) : 7;
        c->r[RDX] = 0;
        break;
    }
    case O_CLD: c->df = 0; break;
    case O_STD: c->df = 1; break;
    case O_CLC: set_cf(c, 0); break;
    case O_STC: set_cf(c, 1); break;
    case O_CMC: c->nzcv ^= FC; break;
    case O_FENCE: full_fence(); break;
    case O_CRC32: c->r[i->d] = crc32c((u32)c->r[i->d], SRC(n), n); break;
    case O_LDMXCSR: set_mxcsr(c, (u32)ld(p, 4)); break;
    case O_STMXCSR: sto(p, 4, get_mxcsr(c)); break;
    case O_FXSAVE: x87_fxsave(c, p); break;
    case O_FXRSTOR: x87_fxrstor(c, p); break;
    case O_XSAVE: xsave(c, p, i->cond); if (p & 63) return; break;
    case O_XRSTOR: if (!xrstor(c, p)) { throw_code(c, next - i->len, 0xC0000005); return; } break;
    case O_EMMS: c->ftag = 0; c->ftop = 0; break;
    case O_ANDN: case O_BEXTR: case O_BLSI: case O_BLSMSK: case O_BLSR: case O_BZHI: case O_MULX: case O_PDEP: case O_PEXT: case O_RORX: case O_SARX: case O_SHLX: case O_SHRX:
        bmi(c, i, SRC(n)); break;
    case O_ADCX: case O_ADOX: {
        u32 bit = op == O_ADCX ? FC : FV; u64 t;
        a = rr(c, K_R, i->d, n); b = SRC(n);
        bool k = __builtin_add_overflow(a, b, &t); k |= __builtin_add_overflow(t, (u64)!!(c->nzcv & bit), &t);
        if (n == 4) k = t >> 32 & 1;
        wr(c, K_R, i->d, n, t); c->nzcv = (c->nzcv & ~bit) | (k ? bit : 0);
        break;
    }
    case O_RDRAND: case O_RDSEED: {
        u64 bits;
        bool ok = random_bits(&bits);
        wr(c, K_R, i->d, n, bits);
        put_flags(c, 0, 0, ok, 0, 1);
        break;
    }
    case O_MMX: // MASKMOVQ lấy địa chỉ ở RDI
        mmx_exec(c, i, i->sk == K_M ? p : !i->cond && i->esc == 0xf7 ? seg_base(c, i) + (i->a32 ? (u32)c->r[RDI] : c->r[RDI]) : 0);
        break;
    case O_X87:
        if (__builtin_expect(~c->fcw & 0x3f, 0)) { if (x87_waits(i) && x87_pending(c, i, next)) return; x87_unmasked(c, i, p); break; }
        if (i->dk == K_M) x87_exec_mem(c, i, p); else x87_exec_reg(c, i); break;
    default: die("thiếu lệnh %s", op_name[op]);
    }
    c->rip = next;
}
