// x87: số thực 80 bit của Intel. MinGW, game cũ và mã 32 bit dùng nhiều.
#include "exec.h"
#include <fenv.h>
#include <math.h>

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
void x87_fxsave(Cpu *c, u64 p) {
    u8 b[512] = { 0 };
    u16 h[2] = { c->fcw, status(c) }; u32 mx[2] = { get_mxcsr(c), 0xffff };
    memcpy(b, h, 4); b[4] = c->ftag; memcpy(b + 24, mx, 8);
    for (int k = 0; k < 8; k++) { F80 f = get(c, k); memcpy(b + 32 + 16 * k, &f.m, 8); memcpy(b + 40 + 16 * k, &f.se, 2); }
    memcpy(b + 160, c->x, 256);
    memcpy((void *)p, b, 416); // 96 byte cuối dành cho hệ điều hành, CPU không ghi
}
void x87_fxrstor(Cpu *c, u64 p) {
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

void x87_exec_reg(Cpu *c, const Insn *i) {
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

void x87_exec_mem(Cpu *c, const Insn *i, u64 p) {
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
