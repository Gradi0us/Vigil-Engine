// Số thực ở những chỗ khó: NaN, số chưa chuẩn hoá, chế độ làm tròn, FTZ và DAZ, đổi số ngoài tầm, hàm toán với giá trị đặc biệt.
#include "../probe.h"
#include <intrin.h>
#include <immintrin.h>
#include <math.h>
#include <float.h>
#include <fenv.h>
#include <errno.h>
#pragma fenv_access(on)

static unsigned fb(float f) { unsigned v; memcpy(&v, &f, 4); return v; }
static unsigned long long db(double d) { unsigned long long v; memcpy(&v, &d, 8); return v; }
static float bf(unsigned v) { float f; memcpy(&f, &v, 4); return f; }
static double bd(unsigned long long v) { double f; memcpy(&f, &v, 8); return f; }
// Đi qua SSE thay vì qua float, để bản x86 không bị x87 đổi NaN báo lỗi thành NaN lặng
static __m128 S(volatile unsigned v) { return _mm_castsi128_ps(_mm_cvtsi32_si128((int)v)); }
static __m128d D(unsigned long long v) { volatile unsigned long long t[2]; t[0] = v; t[1] = 0; return _mm_loadu_pd((const double *)t); }
static unsigned US(__m128 v) { return (unsigned)_mm_cvtsi128_si32(_mm_castps_si128(v)); }
static unsigned long long UD(__m128d v) { unsigned long long t[2]; _mm_storeu_pd((double *)t, v); return t[0]; }
#define H32(n, e) printf("%s = 0x%08x\n", n, (unsigned)(e))
#define H64(n, e) printf("%s = 0x%016llx\n", n, (unsigned long long)(e))
#define INF32 0x7f800000u
#define QN 0x7fc00000u
#define SN 0x7f800001u

static int isn(unsigned v) { return (v & 0x7fffffffu) > INF32; }
static void nan_rules(void) {
    H32("inf_minus_inf", US(_mm_sub_ss(S(INF32), S(INF32)))); H32("zero_div_zero", US(_mm_div_ss(S(0), S(0)))); H32("zero_mul_inf", US(_mm_mul_ss(S(0), S(INF32)))); H32("sqrt_neg", US(_mm_sqrt_ss(S(0xbf800000u)))); H32("sqrt_negzero", US(_mm_sqrt_ss(S(0x80000000u))));
    H64("inf_minus_inf_d", UD(_mm_sub_sd(D(0x7ff0000000000000ull), D(0x7ff0000000000000ull)))); H64("zero_div_zero_d", UD(_mm_div_sd(D(0), D(0))));
    P_NUM("qnan_plus_1_isnan", isn(US(_mm_add_ss(S(QN), S(0x3f800000u))))); H32("qnan_payload_kept", US(_mm_add_ss(S(0x7fc12345u), S(0x3f800000u)))); H32("snan_quieted", US(_mm_add_ss(S(SN), S(0x3f800000u)))); H32("nan_neg_sign_kept", US(_mm_mul_ss(S(0xffc00007u), S(0x40000000u))));
    H32("two_nans_first", US(_mm_div_ss(S(0x7fc00001u), S(0x7fc00002u)))); H32("two_nans_sub", US(_mm_sub_ss(S(0x7fc00002u), S(0x7fc00001u)))); H32("x_div_zero", US(_mm_div_ss(S(0x3f800000u), S(0x80000000u))));
    H32("min_nan_first", US(_mm_min_ss(S(QN), S(0x3f800000u)))); H32("min_nan_second", US(_mm_min_ss(S(0x3f800000u), S(QN)))); H32("max_nan_first", US(_mm_max_ss(S(QN), S(0x3f800000u)))); H32("max_nan_second", US(_mm_max_ss(S(0x3f800000u), S(QN))));
    H32("min_zeros", US(_mm_min_ss(S(0), S(0x80000000u)))); H32("max_zeros", US(_mm_max_ss(S(0), S(0x80000000u)))); H32("min_zeros_swapped", US(_mm_min_ss(S(0x80000000u), S(0)))); H32("max_snan", US(_mm_max_ss(S(0x3f800000u), S(SN))));
#define CMP(n, a, b) printf("%s = lt%d le%d eq%d ge%d gt%d ne%d\n", n, _mm_comilt_ss(a, b), _mm_comile_ss(a, b), _mm_comieq_ss(a, b), _mm_comige_ss(a, b), _mm_comigt_ss(a, b), _mm_comineq_ss(a, b))
    CMP("comi_less", S(0x3f800000u), S(0x40000000u)); CMP("comi_equal", S(0x3f800000u), S(0x3f800000u)); CMP("comi_zeros", S(0), S(0x80000000u)); CMP("comi_greater", S(INF32), S(0x40000000u));
    { volatile float n = bf(QN), o = 1.0f; P_NUM("c_nan_ops", (n < o) | (n <= o) << 1 | (n == o) << 2 | (n != o) << 3 | (n > o) << 4 | (n >= o) << 5 | (n == n) << 6 | !(n < o) << 7); }
    H64("ss2sd_snan", UD(_mm_cvtss_sd(D(0), S(0x7f812345u)))); H32("sd2ss_nan", US(_mm_cvtsd_ss(S(0), D(0x7ff8123456789abcull)))); H32("sd2ss_overflow", US(_mm_cvtsd_ss(S(0), D(db(1e300))))); H32("sd2ss_tiny", US(_mm_cvtsd_ss(S(0), D(db(-1e-300)))));
}

static void to_int(void) {
    static const unsigned v[] = { 0x3fc00000u, 0xbfc00000u, 0x40200000u, 0x4effffffu, 0x4f000000u, 0xcf000000u, 0xcf000001u, INF32, 0xff800000u, QN, 0x5f000000u, 1u }; int i; char n[32];
    for (i = 0; i < 12; i++) {
        sprintf(n, "cvtss2si_%d", i); H32(n, _mm_cvtss_si32(S(v[i]))); sprintf(n, "cvttss2si_%d", i); H32(n, _mm_cvttss_si32(S(v[i])));
#ifdef _M_X64
        sprintf(n, "cvttss2si64_%d", i); H64(n, _mm_cvttss_si64(S(v[i])));
#endif
        { __m128d d = _mm_cvtss_sd(D(0), S(v[i])); sprintf(n, "cvtsd2si_%d", i); H32(n, _mm_cvtsd_si32(d)); sprintf(n, "cvttsd2si_%d", i); H32(n, _mm_cvttsd_si32(d)); }
    }
    { __m128i r = _mm_cvttps_epi32(_mm_loadu_ps((const float *)(v + 4))); P_HEX("cvttps2dq_range", &r, 16); r = _mm_cvtps_epi32(_mm_loadu_ps((const float *)v)); P_HEX("cvtps2dq_round", &r, 16); r = _mm_cvttpd_epi32(_mm_set_pd(3e9, -3.9)); P_HEX("cvttpd2dq_range", &r, 16); }
    // Ép kiểu của C với giá trị trong tầm của kiểu 64 bit
    { volatile double d = 4294967295.0, e = -1.5, f = 9.3e18; volatile float g = 3e9f; P_NUM("double_to_uint", (unsigned)d); P_NUM("double_to_int", (int)e); P_NUM("double_to_int64", (long long)-d); printf("double_to_uint64 = %llu\n", (unsigned long long)f); P_NUM("float_to_uint", (unsigned)g); P_NUM("float_to_uchar", (unsigned char)(int)-e); }
    { volatile unsigned long long u = 0xfffffffffffff801ull, w = 0x8000000000000401ull; volatile long long s = -9007199254740993ll; volatile unsigned z = 0xffffffffu; H64("uint64_to_double", db((double)u)); H64("uint64_to_double2", db((double)w)); H64("int64_to_double", db((double)s)); H64("uint_to_double", db((double)z)); H32("uint_to_float", fb((float)z)); H32("int64_to_float", fb((float)s)); }
}

static void rounding(void) {
    static const unsigned mode[] = { _MM_ROUND_NEAREST, _MM_ROUND_DOWN, _MM_ROUND_UP, _MM_ROUND_TOWARD_ZERO }; static const char *const nm[] = { "nearest", "down", "up", "zero" };
    unsigned old = _mm_getcsr(); int i; char n[40];
    for (i = 0; i < 4; i++) {
        unsigned a, b, d, e, g; int k, l, m; __m128 r;
        unsigned long long q;
        _mm_setcsr((old & ~0x6000u) | mode[i]);
        a = US(_mm_div_ss(S(0x3f800000u), S(0x40400000u))); b = US(_mm_div_ss(S(0xbf800000u), S(0x40400000u))); d = US(_mm_add_ss(S(0x3f800000u), S(0x30800000u))); k = _mm_cvtss_si32(S(0x40200000u)); l = _mm_cvtss_si32(S(0xc0200000u)); m = _mm_cvttss_si32(S(0xc0200000u));
        e = US(_mm_cvtsd_ss(S(0), D(db(0.1)))); q = UD(_mm_div_sd(D(db(2.0)), D(db(3.0)))); r = _mm_cvtepi32_ps(_mm_cvtsi32_si128(0x7fffffff)); g = US(_mm_mul_ss(S(0x7f7fffffu), S(0x40000000u))); 
        { unsigned z = US(_mm_sub_ss(S(0x3f800000u), S(0x3f800000u))); unsigned f = US(r); _mm_setcsr(old);
        sprintf(n, "third_%s", nm[i]); H32(n, a); sprintf(n, "negthird_%s", nm[i]); H32(n, b); sprintf(n, "add_tiny_%s", nm[i]); H32(n, d); sprintf(n, "cvt_%s", nm[i]); printf("%s = %d %d %d\n", n, k, l, m); sprintf(n, "narrow_%s", nm[i]); H32(n, e); sprintf(n, "twothirds_%s", nm[i]); H64(n, q); sprintf(n, "int2float_%s", nm[i]); H32(n, f); sprintf(n, "overflow_%s", nm[i]); H32(n, g); sprintf(n, "x_minus_x_%s", nm[i]); H32(n, z); }
    }
}

static void denormal(void) {
    unsigned old = _mm_getcsr(), a, b, c, d, e; unsigned long long q; int k;
#define DO() a = US(_mm_mul_ss(S(0x00800000u), S(0x3f000000u))); b = US(_mm_add_ss(S(0x00000001u), S(0))); c = US(_mm_mul_ss(S(0x80800000u), S(0x3e800000u))); d = US(_mm_add_ss(S(0x00000001u), S(0x00000001u))); e = US(_mm_div_ss(S(0x3f800000u), S(0x00000001u))); k = _mm_comieq_ss(S(0x00000001u), S(0)); q = UD(_mm_mul_sd(D(0x0010000000000000ull), D(0x3fe0000000000000ull)))
#define SHOW(p) H32(p "_half_min", a); H32(p "_den_plus_0", b); H32(p "_neg_quarter_min", c); H32(p "_den_plus_den", d); H32(p "_one_div_den", e); P_NUM(p "_den_eq_0", k); H64(p "_half_min_d", q)
    _mm_setcsr(old & ~0x8040u); DO(); _mm_setcsr(old); SHOW("ieee");
    _mm_setcsr(old | 0x8040u); DO(); { __m128 mv = _mm_min_ss(S(0x00000001u), S(0x3f800000u)); __m128 mm = _mm_move_ss(S(0), S(0x00000001u)); __m128 an = _mm_and_ps(S(0x00000001u), S(0xffffffffu)); _mm_setcsr(old); SHOW("ftz_daz"); H32("ftz_daz_min", US(mv)); H32("ftz_daz_move_keeps", US(mm)); H32("ftz_daz_and_keeps", US(an)); }
    _mm_setcsr((old & ~0x8040u) | 0x8000u); a = US(_mm_mul_ss(S(0x00800000u), S(0x3f000000u))); c = US(_mm_mul_ss(S(0x80800000u), S(0x3e800000u))); _mm_setcsr(old); H32("ftz_only_half_min", a); H32("ftz_only_neg", c);
    _mm_setcsr((old & ~0x8040u) | 0x40u); b = US(_mm_add_ss(S(0x00000001u), S(0))); k = _mm_comieq_ss(S(0x00000001u), S(0)); _mm_setcsr(old); H32("daz_only_den_plus_0", b); P_NUM("daz_only_den_eq_0", k);
}

static void mxcsr_flags(void) {
    unsigned old = _mm_getcsr(), f; volatile unsigned sink;
    H32("default_mxcsr", old & ~0x3fu);
#define FLAG(n, op) _mm_setcsr(0x1f80); sink = US(op); f = _mm_getcsr(); _mm_setcsr(old); H32(n, f & 0x3d) // bỏ cờ DE, xem riêng
    FLAG("exact", _mm_add_ss(S(0x3f800000u), S(0x3f800000u))); FLAG("inexact", _mm_div_ss(S(0x3f800000u), S(0x40400000u))); FLAG("div0", _mm_div_ss(S(0x3f800000u), S(0))); FLAG("invalid", _mm_div_ss(S(0), S(0))); FLAG("overflow", _mm_mul_ss(S(0x7f7fffffu), S(0x7f7fffffu))); FLAG("underflow", _mm_mul_ss(S(0x00800001u), S(0x3f000000u)));
    FLAG("snan", _mm_add_ss(S(SN), S(0))); FLAG("qnan", _mm_add_ss(S(QN), S(0)));
    _mm_setcsr(0x1f80); sink = (unsigned)_mm_cvttss_si32(S(0x4f800000u)); f = _mm_getcsr(); _mm_setcsr(old); H32("cvt_range", f & 0x3d);
    _mm_setcsr(0x1f80); sink = US(_mm_add_ss(S(1), S(0x3f800000u))); f = _mm_getcsr(); _mm_setcsr(old); P_NUM("denormal_operand_flag", f >> 1 & 1);
    _mm_setcsr(0x1f80 | 1); sink = US(_mm_add_ss(S(0), S(0))); f = _mm_getcsr(); _mm_setcsr(old); H32("sticky_kept", f & 0x3d);
    (void)sink;
}

static void controlfp(void) {
    unsigned old = _controlfp(0, 0), a, b; int r; unsigned cur;
    H32("default", old & (_MCW_RC | _MCW_DN | _MCW_EM));
    a = _controlfp(_RC_UP, _MCW_RC); b = _mm_getcsr(); { volatile float x = 1.0f, y = 3.0f; float z = x / y; _controlfp(old, _MCW_RC); H32("rc_up", a & _MCW_RC); H32("rc_up_mxcsr", b & 0x6000); H32("rc_up_third", fb(z)); }
    a = _controlfp(_DN_FLUSH, _MCW_DN); b = _mm_getcsr(); _controlfp(old, _MCW_DN); H32("dn_flush", a & _MCW_DN); H32("dn_flush_mxcsr", b & 0x8040);
    r = _controlfp_s(&cur, _RC_DOWN, _MCW_RC); P_NUM("controlfp_s", r); H32("controlfp_s_cur", cur & _MCW_RC); P_NUM("fegetround_down", fegetround() == FE_DOWNWARD); _controlfp_s(&cur, _RC_NEAR, _MCW_RC);
    P_NUM("fesetround_bad", fesetround(0x1234) != 0); P_NUM("fesetround", fesetround(FE_UPWARD)); P_NUM("lrint_up", lrint(2.25)); P_NUM("nearbyint_up", (int)nearbyint(-2.75)); fesetround(FE_TONEAREST);
    _clearfp(); { volatile double x = 1.0, y = 0.0, z = x / y; (void)z; } H32("statusfp_div0", _statusfp() & _SW_ZERODIVIDE); H32("clearfp", _clearfp() & _SW_ZERODIVIDE); H32("statusfp_cleared", _statusfp() & _SW_ZERODIVIDE);
    feclearexcept(FE_ALL_EXCEPT); { volatile double x = 1e300, z = x * x; (void)z; } P_NUM("fe_overflow", fetestexcept(FE_OVERFLOW) != 0); feclearexcept(FE_ALL_EXCEPT); P_NUM("fe_clear", fetestexcept(FE_ALL_EXCEPT)); feraiseexcept(FE_INVALID); P_NUM("fe_raise", fetestexcept(FE_INVALID) != 0); feclearexcept(FE_ALL_EXCEPT);
    _fpreset(); H32("fpreset", _controlfp(0, 0) & (_MCW_RC | _MCW_DN | _MCW_EM));
}

static void math_special(void) {
    static const unsigned long long v[] = { 0, 0x8000000000000000ull, 0x3ff8000000000000ull, 0xbfe0000000000000ull, 0x7ff0000000000000ull, 0xfff0000000000000ull, 0x4330000000000001ull, 0x0000000000000001ull }; int i; char n[32];
    for (i = 0; i < 8; i++) {
        volatile double x = bd(v[i]); volatile float f = (float)bd(v[i]); double ip; int e = 0; float ff;
#define M(name) sprintf(n, #name "_%d", i); H64(n, db(name(x)))
        M(floor); M(ceil); M(trunc); M(round); M(rint); M(fabs);
        ff = floorf(f); sprintf(n, "floorf_%d", i); H32(n, fb(ff)); ff = ceilf(f); sprintf(n, "ceilf_%d", i); H32(n, fb(ff)); ff = roundf(f); sprintf(n, "roundf_%d", i); H32(n, fb(ff));
        { double r = modf(x, &ip); sprintf(n, "modf_%d", i); printf("%s = %016llx %016llx\n", n, db(r), db(ip)); }
        if (i < 4 || i > 5) { double r = frexp(x, &e); sprintf(n, "frexp_%d", i); printf("%s = %016llx %d\n", n, db(r), e); }
        sprintf(n, "class_%d", i); printf("%s = %d %d %d %d\n", n, _fpclass(x), !!isinf(x), !!isnormal(x), !!signbit(x));
    }
#define E2(name, e) do { double r_; errno = 0; r_ = (e); if (r_ != r_) printf("%s = nan errno%d\n", name, errno); else printf("%s = %.12g errno%d\n", name, r_, errno); } while (0)
    { volatile double z = 0, o = 1, m = -1, inf = bd(0x7ff0000000000000ull), nan = bd(0x7ff8000000000000ull), t = 5.5, big = 1e300;
      E2("fmod", fmod(t, 2)); E2("fmod_neg", fmod(-t, 2)); E2("fmod_negdiv", fmod(t, -2)); E2("fmod_zero", fmod(t, z)); E2("fmod_inf", fmod(t, inf)); E2("fmod_infnum", fmod(inf, t)); E2("fmod_big", fmod(big, 3)); E2("fmodf", fmodf((float)t, 1.25f)); E2("fmod_negzero", copysign(1, fmod(-4.0 * o, 2))); E2("remainder", remainder(t, 2));
      E2("pow_0_0", pow(z, z)); E2("pow_neg_half", pow(m, 0.5)); E2("pow_neg_int", pow(-2 * o, 3)); E2("pow_0_neg", pow(z, m)); E2("pow_1_nan", pow(o, nan)); E2("pow_nan_0", pow(nan, z)); E2("pow_over", pow(10 * o, 400)); E2("pow_under", pow(10 * o, -400)); E2("pow_neg1_inf", pow(m, inf)); E2("powf", powf(2.0f, 0.5f));
      E2("log_0", log(z)); E2("log_neg", log(m)); E2("log_inf", log(inf)); E2("log10", log10(1000 * o)); E2("log2_8", log2(8 * o)); E2("exp_over", exp(710 * o)); E2("exp_under", exp(-800 * o)); E2("exp_neginf", exp(-inf)); E2("sqrt_neg", sqrt(m)); E2("sqrtf_neg", sqrtf((float)m)); E2("acos_2", acos(2 * o)); E2("asin_neg1", asin(m)); E2("sin_inf", sin(inf)); E2("tan", tan(t)); E2("sin_big", sin(1e6 * o)); E2("cosf", cosf((float)t));
      E2("atan2_00", atan2(z, z)); E2("atan2_0_neg", atan2(z, m)); E2("atan2_negzero", atan2(-z, m)); E2("atan2_inf", atan2(inf, inf)); E2("hypot", hypot(3 * o, 4)); E2("hypot_inf_nan", hypot(inf, nan)); E2("ldexp_over", ldexp(o, 2000)); E2("ldexp_den", ldexp(o, -1074)); E2("cbrt", cbrt(-27 * o)); E2("fmax_nan", fmax(nan, o)); E2("fmin_nan", fmin(o, nan)); E2("fdim", fdim(3 * o, 5)); E2("nextafter", nextafter(z, o)); E2("logb", logb(10 * o)); E2("tgamma", tgamma(5 * o)); E2("erf", erf(0.5 * o)); E2("fma", fma(3 * o, 4, 5)); E2("scalbn", scalbn(1.5 * o, 4));
      P_NUM("lround", lround(-2.5 * o)); P_NUM("llround", llround(4503599627370497.5 * o)); P_NUM("lrint_even", lrint(2.5 * o)); P_NUM("ilogb", ilogb(10 * o)); P_NUM("ilogb_0", ilogb(z)); P_NUM("isnan", !!isnan(nan)); P_NUM("_finite_inf", !!_finite(inf)); P_NUM("_isnan", !!_isnan(nan)); P_NUM("isunordered", !!isunordered(o, nan)); }
}

PROBE_MAIN({ "nan_rules", nan_rules }, { "to_int", to_int }, { "rounding", rounding }, { "denormal", denormal }, { "mxcsr_flags", mxcsr_flags }, { "controlfp", controlfp }, { "math_special", math_special })
