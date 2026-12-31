// Thư viện C liên kết tĩnh (mã nằm trong EXE): printf, scanf, đổi chuỗi và số.
#include "../probe.h"
#include <errno.h>
#include <math.h>
#include <stdint.h>
#include <inttypes.h>
#include <limits.h>

#define F(name, ...) do { char t_[600]; int r_ = snprintf(t_, sizeof t_, __VA_ARGS__); printf("%s = %d [%s]\n", name, r_, t_); } while (0)
#define W(name, ...) do { wchar_t t_[600]; int r_; t_[0] = 0; r_ = _snwprintf(t_, 599, __VA_ARGS__); t_[599] = 0; printf("%s_n = %d\n", name, r_); P_WSTR(name, t_); } while (0)
static volatile double zero = 0;
// Mẫu sai làm ucrt dừng hẳn chương trình nếu không có hàm nhận lỗi tham số
static int bad_calls;
static void __cdecl bad_param(const wchar_t *a, const wchar_t *b, const wchar_t *c, unsigned d, uintptr_t e) { (void)a; (void)b; (void)c; (void)d; (void)e; bad_calls++; }
#define GUARD() _set_invalid_parameter_handler(bad_param)

static void ints(void) {
    GUARD();
    F("d", "%d %i %u", -5, 7, 4000000000u); F("d_width", "[%6d][%-6d][%06d][%+d][% d]", 42, 42, -42, 42, 42); F("d_prec", "[%.5d][%8.3d][%-8.3d][%08.3d]", 42, -7, 7, 7); F("d_prec0", "[%.0d][%.0x][%5.0d]", 0, 0, 0);
    F("x", "%x %X %#x %#X %#x %#010x", 255, 255, 255, 255, 0, 0x1234); F("o", "%o %#o %#o %#.3o", 8, 8, 0, 8); F("hh", "%hhd %hhu %hd %hu", 300, 300, 70000, 70000); F("ll", "%lld %llu %llx", LLONG_MIN, ULLONG_MAX, 0x123456789abcdefull);
    F("I64", "%I64d %I64x %I32d", -1ll, -1ll, -1); F("zjt", "%zu %td %jd", (size_t)12, (ptrdiff_t)-3, (intmax_t)-9); F("PRI", "%" PRIu64 " %" PRIx32, (uint64_t)5, (uint32_t)0xabc); F("star", "[%*d][%-*d][%.*d][%*d]", 5, 1, 5, 2, 4, 3, -5, 4); F("star_negprec", "[%.*d][%.*s]", -1, 7, -1, "abc");
    F("n_c", "%c%c[%3c][%-3c]", 'a', 66, 'z', 'y'); F("percent", "100%% %5%"); F("unknown", "%y %d", 5); F("p_null", "%p", (void *)0); F("p", "%p", (void *)(UINT_PTR)0xabcd); F("bigwidth", "[%60d]", 1);
    F("s", "[%s][%5s][%-5s][%.2s][%5.1s]", "abc", "ab", "ab", "abcdef", "xyz"); { const char *volatile np = NULL; F("s_null", "[%s][%.3s][%10s]", np, np, np); } F("s_zero", "[%05s]", "ab"); F("ls", "[%ls][%S][%.2ls]", L"wide", L"cap", L"xyz"); F("hs", "[%hs]", "nar");
}
static void floats(void) {
    GUARD();
    double inf = 1 / zero, nan = zero / zero;
    F("f", "%f %f %.0f %.0f %.0f %.0f", 3.14159265, -0.0, 0.5, 1.5, 2.5, 3.5); F("f_round", "%.1f %.1f %.2f %.2f %.3f", 0.25, 0.35, 1.005, 2.675, 1.0005); F("f_big", "%.0f", 1e22); F("f_big2", "%f", 1.7976931348623157e308); F("f_long", "%.25f", 0.1); F("f_den", "%.20e", 4.9406564584124654e-324);
    F("e", "%e %E %.0e %#.0e %.3e", 12345.678, 0.00012, 5.0, 5.0, 9.9996); F("e_exp", "%e %e %e", 1e100, 1e-300, 0.0); F("g", "%g %g %g %g %g", 100000.0, 1000000.0, 0.0001, 0.00001, 123456789.0); F("g_alt", "%#g %#.3g %G", 1.0, 100.0, 1e-10); F("g_prec", "%.0g %.1g %.17g %.15g", 1.5, 0.05, 0.1, 0.1); F("a", "%a %A %.3a %.0a", 1.0, 255.5, 3.14159, 1.5); F("a_den", "%a %a", 4.9406564584124654e-324, 0.0);
    F("width", "[%10.2f][%-10.2f][%010.2f][%+.1f][% .1f]", 3.14159, 3.14159, -3.14159, 2.0, 2.0); F("inf", "%f %e %g %F %5.1f %010f", inf, -inf, inf, inf, -inf, inf); F("nan", "%f %G", fabs(nan), fabs(nan)); F("nan_ind", "%f", nan); F("Lf", "%Lf", (long double)1.25); F("many", "%.60f", 1.0 / 3); F("huge_prec", "%.200f", 1e-5);
}
static void bounds(void) {
    GUARD();
    char b[8]; int r; memset(b, '#', 8); r = snprintf(b, 4, "%s", "abcdef"); printf("snprintf_trunc = %d\n", r); P_HEX("snprintf_trunc_buf", b, 8); memset(b, '#', 8); r = _snprintf(b, 4, "%s", "abcdef"); printf("_snprintf_trunc = %d\n", r); P_HEX("_snprintf_trunc_buf", b, 8); memset(b, '#', 8); r = _snprintf(b, 4, "%s", "abcd"); printf("_snprintf_exact = %d\n", r); P_HEX("_snprintf_exact_buf", b, 8);
    P_NUM("snprintf_null", snprintf(NULL, 0, "%d-%s", 12345, "xx")); P_NUM("_scprintf", _scprintf("%05d", 3)); memset(b, '#', 8); P_NUM("snprintf_s_trunc", _snprintf_s(b, 8, _TRUNCATE, "%s", "abcdefghij")); P_HEX("snprintf_s_buf", b, 8); P_NUM("sprintf_s", sprintf_s(b, 8, "%d", 99)); P_NUM("_scwprintf", _scwprintf(L"%s", L"abc")); { wchar_t w[4]; P_NUM("swprintf_trunc", swprintf(w, 4, L"%s", L"abcdef")); }
    _set_printf_count_output(0); P_NUM("printf_count_output", _get_printf_count_output());
}
static void wides(void) {
    GUARD();
    W("w_s", L"[%s][%S][%hs][%ls]", L"wide", "narrow", "nar", L"w"); W("w_c", L"%c%C%lc", L'\x4e00', 'b', L'\x3b1'); W("w_mix", L"%5d|%-5d|%x|%.3f", 12, 12, 48879, 2.5); W("w_uni", L"\x65e5\x672c %s", L"\xd83d\xde00"); W("w_null", L"%s", (wchar_t *)NULL);
    { char t[32]; int r = snprintf(t, sizeof t, "%ls", L"\x65e5"); printf("narrow_from_cjk = %d\n", r); r = snprintf(t, sizeof t, "%ls", L"\xe9"); printf("narrow_from_latin = %d\n", r); }
}
static void scans(void) {
    GUARD();
    int a = -1, b = -1, c = -1, n = -1, r; unsigned u = 0; float f = 0; double d = 0; char s[32], t[32]; long long q = 0; short h = 0; wchar_t w[16]; unsigned char hh = 0;
    r = sscanf("12 -34 +56", "%d%d %d", &a, &b, &c); printf("d = %d %d %d %d\n", r, a, b, c); r = sscanf("0x1F 017 09", "%i %i %i", &a, &b, &c); printf("i = %d %d %d %d\n", r, a, b, c); r = sscanf("ff 0xFF 77", "%x %x %o", &u, (unsigned *)&a, (unsigned *)&b); printf("xo = %d %u %d %d\n", r, u, a, b); r = sscanf("99999999999", "%d", &a); printf("overflow = %d %d\n", r, a);
    a = -1; r = sscanf("abc", "%d", &a); printf("nomatch = %d %d\n", r, a); r = sscanf("", "%d", &a); printf("empty = %d\n", r); r = sscanf("  ", "%d", &a); printf("blank = %d\n", r); r = sscanf("12345", "%2d%3d", &a, &b); printf("width = %d %d %d\n", r, a, b); r = sscanf("5,6", "%d,%d%n", &a, &b, &n); printf("n = %d %d %d %d\n", r, a, b, n);
    r = sscanf("3.5 1e3 -.25", "%f %lf %*f", &f, &d); printf("f = %d %g %g\n", r, f, d); r = sscanf("inf nan", "%lf %f", &d, &f); printf("inf = %d %d %d\n", r, d > 1e308, f != f); r = sscanf("0x1.8p1", "%lf", &d); printf("hexfloat = %d %g\n", r, d); d = 9; r = sscanf("1e", "%lf", &d); printf("bad_exp = %d %g\n", r, d); r = sscanf("1.5.6", "%lf%f", &d, &f); printf("two_dots = %d %g %g\n", r, d, f);
    s[0] = t[0] = 0; r = sscanf(" hello  world", "%s %3s", s, t); printf("s = %d [%s][%s]\n", r, s, t); s[0] = t[0] = 0; r = sscanf("key = value; x", "%[^= ] = %[a-z];", s, t); printf("set = %d [%s][%s]\n", r, s, t); s[0] = 0; r = sscanf("]ab-c", "%[]a-b]", s); printf("set_bracket = %d [%s]\n", r, s); s[0] = 0; r = sscanf("a-z", "%[a-]", s); printf("set_dash = %d [%s]\n", r, s); memset(s, 0, 32); r = sscanf(" x y", "%3c", s); printf("c = %d [%s]\n", r, s); memset(s, 0, 32); r = sscanf("ab", "%5c", s); printf("c_short = %d [%s]\n", r, s);
    r = sscanf("1234567890123", "%lld", &q); printf("lld = %d %lld\n", r, q); r = sscanf("-1", "%I64d", &q); printf("I64d = %d %lld\n", r, q); r = sscanf("70000 300", "%hd %hhu", &h, &hh); printf("hd = %d %d %d\n", r, h, hh); r = sscanf("50%", "%d%%", &a); printf("percent = %d %d\n", r, a); r = sscanf("1 2", "%*d %d", &a); printf("skip = %d %d\n", r, a); r = sscanf_s("abc def", "%s %s", s, (unsigned)sizeof s, t, (unsigned)2); printf("s_small = %d [%s][%s]\n", r, s, t);
    w[0] = 0; r = swscanf(L"n\x4e00 7", L"%s %d", w, &a); printf("swscanf = %d %d\n", r, a); P_WSTR("swscanf_s", w); s[0] = 0; r = swscanf(L"abc", L"%hs", s); printf("swscanf_hs = %d [%s]\n", r, s);
}
static void tonum(void) {
    GUARD();
    static const char *const v[] = { "1.5", "  -2.5e3xyz", "+.5", ".", "1e400", "-1e400", "1e-400", "4.9e-324", "2.4703282292062327e-324", "0x1p-3", "0x", "inf", "-Infinity!", "nan", "nan(ind)", "1e+", "1.7976931348623158e308", "1.7976931348623159e308", "9007199254740993", "0.1000000000000000055511151231257827021181583404541015625", "8.5e", "", "2.2250738585072011e-308", "1d3" };
    int i; char n[32];
    for (i = 0; i < (int)(sizeof v / sizeof *v); i++) { char *e; double d; unsigned long long u; errno = 0; d = strtod(v[i], &e); memcpy(&u, &d, 8); sprintf(n, "strtod_%d", i); if (d != d) printf("%s = nan %d errno%d\n", n, (int)(e - v[i]), errno); else printf("%s = %016llx %d errno%d\n", n, u, (int)(e - v[i]), errno); }
    { static const char *const g[] = { "3.4028235e38", "3.4028236e38", "1e-46", "1.00000017881393421514957253748434595763683319091796875001", "0.1" }; for (i = 0; i < 5; i++) { float f; unsigned u; errno = 0; f = strtof(g[i], NULL); memcpy(&u, &f, 4); sprintf(n, "strtof_%d", i); printf("%s = %08x errno%d\n", n, u, errno); } }
    { static const struct { const char *s; int b; } g[] = { { "123abc", 10 }, { " -0x1Fz", 0 }, { "0x1F", 16 }, { "077", 0 }, { "089", 0 }, { "zz", 36 }, { "2147483648", 10 }, { "-2147483649", 10 }, { "abc", 10 }, { "0xg", 16 }, { "+-5", 10 }, { "1010", 2 } };
      for (i = 0; i < 12; i++) { char *e; long x; unsigned long y; long long z; errno = 0; x = strtol(g[i].s, &e, g[i].b); sprintf(n, "strtol_%d", i); printf("%s = %ld %d errno%d\n", n, x, (int)(e - g[i].s), errno); errno = 0; y = strtoul(g[i].s, NULL, g[i].b); z = strtoll(g[i].s, NULL, g[i].b); sprintf(n, "strtoul_%d", i); printf("%s = %lu %lld errno%d\n", n, y, z, errno); } }
    errno = 0; printf("strtoull_max = %llu errno%d\n", strtoull("99999999999999999999", NULL, 10), errno); P_NUM("atoi", atoi(" 42x")); P_NUM("atoi_big", atoi("99999999999")); P_NUM("atoll", atoll("-9223372036854775808")); P_NUM("_wtoi", _wtoi(L"-17")); printf("atof = %g\n", atof("1.25e2z")); printf("wcstod = %g\n", wcstod(L" 2.5!", NULL)); P_NUM("wcstol", wcstol(L"7fff", NULL, 16));
}
static void tostr(void) {
    GUARD();
    char b[80]; wchar_t w[80]; P_STR("itoa_10", _itoa(-123, b, 10)); P_STR("itoa_16", _itoa(-1, b, 16)); P_STR("itoa_2", _itoa(10, b, 2)); P_STR("itoa_36", _itoa(123456789, b, 36)); P_STR("ultoa", _ultoa(4000000000ul, b, 10)); P_STR("i64toa", _i64toa(LLONG_MIN, b, 10)); P_STR("ui64toa", _ui64toa(ULLONG_MAX, b, 16)); P_WSTR("itow", _itow(-77, w, 8));
    { int d, s; P_STR("ecvt", _ecvt(3.14159, 4, &d, &s)); printf("ecvt_ds = %d %d\n", d, s); P_STR("fcvt", _fcvt(-1234.5678, 2, &d, &s)); printf("fcvt_ds = %d %d\n", d, s); P_STR("fcvt_small", _fcvt(0.00012, 6, &d, &s)); printf("fcvt_small_ds = %d %d\n", d, s); P_STR("gcvt", _gcvt(1.5e10, 5, b)); P_STR("gcvt_int", _gcvt(100.0, 6, b)); P_STR("gcvt_small", _gcvt(-0.000012345, 4, b)); }
}

PROBE_MAIN({ "ints", ints }, { "floats", floats }, { "bounds", bounds }, { "wides", wides }, { "scans", scans }, { "tonum", tonum }, { "tostr", tostr })
