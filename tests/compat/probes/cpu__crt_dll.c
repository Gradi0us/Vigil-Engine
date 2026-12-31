// Cùng những việc đó nhưng gọi hàm CRT trong ucrtbase.dll và msvcrt.dll của hệ điều hành.
// Bản dịch /MT mang CRT của riêng nó, nên chỉ cách nạp động này mới đo được CRT mà engine tự viết (phần lớn game dịch /MD).
#include "../probe.h"
#include <stdarg.h>
#include <stdint.h>
#include <limits.h>
#include <time.h>

typedef double (__cdecl *DD)(double); typedef double (__cdecl *DDD)(double, double); typedef float (__cdecl *FFn)(float); typedef float (__cdecl *FFF)(float, float);
typedef int (__cdecl *CommonPrint)(unsigned __int64, char *, size_t, const char *, void *, va_list); typedef int (__cdecl *OldPrint)(char *, size_t, const char *, va_list);
typedef int (__cdecl *CommonPrintW)(unsigned __int64, wchar_t *, size_t, const wchar_t *, void *, va_list); typedef int (__cdecl *OldPrintW)(wchar_t *, size_t, const wchar_t *, va_list);
typedef int (__cdecl *CommonScan)(unsigned __int64, const char *, size_t, const char *, void *, va_list);
typedef int (__cdecl *OldScan)(const char *, const char *, ...);
static HMODULE lib; static int ucrt; static const char *pre;
static int *(__cdecl *p_errno)(void);
static void *G(const char *n) { return (void *)GetProcAddress(lib, n); }
static char nb[96]; static const char *N(const char *n) { sprintf(nb, "%s_%s", pre, n); return nb; }
static int bad; static void __cdecl on_bad(const wchar_t *a, const wchar_t *b, const wchar_t *c, unsigned d, uintptr_t e) { (void)a; (void)b; (void)c; (void)d; (void)e; bad++; }

static int pf(char *b, size_t n, const char *f, ...) {
    va_list v; int r = -99; va_start(v, f);
    if (ucrt) { CommonPrint p = (CommonPrint)G("__stdio_common_vsprintf"); if (p) r = p(2, b, n, f, NULL, v); } else { OldPrint p = (OldPrint)G("_vsnprintf"); if (p) r = p(b, n - 1, f, v); }
    va_end(v); return r;
}
static int pw(wchar_t *b, size_t n, const wchar_t *f, ...) {
    va_list v; int r = -99; va_start(v, f);
    if (ucrt) { CommonPrintW p = (CommonPrintW)G("__stdio_common_vswprintf"); if (p) r = p(4, b, n, f, NULL, v); } else { OldPrintW p = (OldPrintW)G("_vsnwprintf"); if (p) r = p(b, n - 1, f, v); }
    va_end(v); return r;
}
static int scan_u(const char *s, const char *f, ...) { va_list v; int r = -99; CommonScan p = (CommonScan)G("__stdio_common_vsscanf"); va_start(v, f); if (p) r = p(0, s, (size_t)-1, f, NULL, v); va_end(v); return r; }
#define SC(s, ...) (ucrt ? scan_u(s, __VA_ARGS__) : ((OldScan)G("sscanf"))(s, __VA_ARGS__))
#define F(name, ...) do { char t_[400]; int r_; memset(t_, 0, sizeof t_); r_ = pf(t_, sizeof t_, __VA_ARGS__); printf("%s = %d [%s]\n", N(name), r_, t_); } while (0)

static int open_lib(int which) {
    typedef void *(__cdecl *SetBad)(void *); SetBad sb;
    ucrt = which == 0; pre = ucrt ? "u" : "m"; lib = LoadLibraryA(ucrt ? "ucrtbase.dll" : "msvcrt.dll"); if (!lib) { P_SKIP(pre); return 0; }
    p_errno = (int *(__cdecl *)(void))G("_errno"); sb = (SetBad)G("_set_invalid_parameter_handler"); if (sb) sb((void *)on_bad); bad = 0;
    return p_errno != NULL;
}
#define EACH() int w_; for (w_ = 0; w_ < 2; w_++) if (open_lib(w_))

static void formats(void) {
    EACH() {
        volatile double z = 0; double inf = 1 / z, nan = z / z; wchar_t w[64]; int r;
        F("d", "%d|%5d|%-5d|%05d|%+d|% d|%.3d|%.0d", -5, 42, 42, -42, 7, 7, 7, 0); F("x", "%x|%X|%#x|%#X|%#010x|%#x|%#o|%o", 255, 255, 255, 255, 4660, 0, 8, 8); F("size", "%hd|%hu|%I64d|%I64x|%I32d|%ld", 70000, 70000, -1ll, -1ll, -1, -1l); F("ll", "%lld|%llu", LLONG_MIN, ULLONG_MAX); F("p", "%p|%p", (void *)0, (void *)(UINT_PTR)0xabcd); F("c", "%c%3c|%-3c|%%", 'a', 'b', 'c');
        F("s", "%s|%5s|%-5s|%.2s|%s", "abc", "ab", "ab", "abcdef", (char *)NULL); F("S", "%S|%ls|%hs", L"wide", L"w2", "nar"); F("star", "%*d|%-*d|%.*f|%*d", 5, 1, 5, 2, 2, 3.14159, -4, 5);
        F("f", "%f|%.0f|%.0f|%.0f|%.2f|%.1f", 3.14159265, 0.5, 1.5, 2.5, 2.675, 0.25); F("f_exact", "%.20f|%.3f", 0.1, 1.0005); F("f_big", "%.0f|%.2f", 1e22, 123456789012345678.0); F("e", "%e|%.3E|%#.0e|%e", 12345.678, 0.00012, 5.0, 1e100); F("g", "%g|%g|%g|%g|%.17g|%#g|%.0g", 100000.0, 1000000.0, 0.0001, 0.00001, 0.1, 1.0, 1.5); F("inf", "%f|%e|%G|%6.1f", inf, -inf, inf, inf); F("nan", "%f|%f", nan, -nan); F("a", "%a|%.2a", 1.0, 3.14159);
        { char b[8]; memset(b, '#', 8); r = pf(b, 4, "%s", "abcdef"); printf("%s = %d\n", N("trunc"), r); P_HEX(N("trunc_buf"), b, ucrt ? 8 : 3); }
        w[0] = 0; r = pw(w, 64, L"%s|%S|%c|%d|%.2f", L"wide\x4e00", "nar", L'\x3b1', 5, 1.5); printf("%s = %d\n", N("w"), r); P_WSTR(N("w_out"), w);
    }
}
static void scans(void) {
    EACH() {
        int a = -1, b = -1, c = -1, r; float f = 0; double d = 0; char s[32], t[32]; long long q = 0; short h = 0; memset(s, 0, 32); memset(t, 0, 32);
        r = SC("12 -34 0x1F", "%d%d %i", &a, &b, &c); printf("%s = %d %d %d %d\n", N("d"), r, a, b, c); r = SC("3.5 1e3 .25", "%f %lf %*f", &f, &d); printf("%s = %d %g %g\n", N("f"), r, f, d); r = SC(" hello  wor;ld", "%s %[a-z]", s, t); printf("%s = %d [%s][%s]\n", N("s"), r, s, t); a = 9; r = SC("abc", "%d", &a); printf("%s = %d %d\n", N("nomatch"), r, a); r = SC("", "%d", &a); printf("%s = %d\n", N("empty"), r); r = SC("5,6", "%d,%d%n", &a, &b, &c); printf("%s = %d %d %d %d\n", N("n"), r, a, b, c); r = SC("1234567890123 -7", "%I64d %hd", &q, &h); printf("%s = %d %lld %d\n", N("I64"), r, q, h); r = SC("12345", "%2d%3d", &a, &b); printf("%s = %d %d %d\n", N("width"), r, a, b); memset(s, 0, 32); r = SC("ab", "%5c", s); printf("%s = %d [%s]\n", N("c_short"), r, s); d = 9; r = SC("1e", "%lf", &d); printf("%s = %d %g\n", N("bad_exp"), r, d); r = SC("99999999999", "%d", &a); printf("%s = %d %d\n", N("overflow"), r, a);
    }
}
static void maths(void) {
    static const char *const one[] = { "floor", "ceil", "fabs", "sqrt", "exp", "log", "log10", "sin", "cos", "tan", "asin", "acos", "atan", "sinh", "cosh", "tanh" }; static const char *const two[] = { "pow", "fmod", "atan2" };
    static const char *const newer[] = { "round", "trunc", "rint", "nearbyint", "cbrt", "log2", "exp2", "log1p", "expm1", "erf", "tgamma", "lgamma" };
    EACH() {
        volatile double z = 0; double inf = 1 / z, nan = z / z, in[8]; int i, k; char n[48];
        in[0] = 0; in[1] = -0.5; in[2] = 0.75; in[3] = 2.5; in[4] = -3; in[5] = 1000; in[6] = inf; in[7] = nan;
        for (i = 0; i < (ucrt ? 28 : 16); i++) { const char *nm = i < 16 ? one[i] : newer[i - 16]; DD f = (DD)G(nm); if (!f) { sprintf(n, "no_%s", nm); P_NUM(N(n), 1); continue; }
            for (k = 0; k < 8; k++) { double r; *p_errno() = 0; r = f(in[k]); sprintf(n, "%s_%d", nm, k); if (r != r) printf("%s = nan errno%d\n", N(n), *p_errno()); else printf("%s = %.11g errno%d\n", N(n), r, *p_errno()); } }
        for (i = 0; i < 3; i++) { DDD f = (DDD)G(two[i]); static const double p[7][2] = { { 5.5, 2 }, { -5.5, 2 }, { 0, 0 }, { 0, -1 }, { -8, 1.0 / 3 }, { 10, 400 }, { -2, 3 } }; if (!f) continue; for (k = 0; k < 7; k++) { double r; *p_errno() = 0; r = f(p[k][0], p[k][1]); sprintf(n, "%s_%d", two[i], k); if (r != r) printf("%s = nan errno%d\n", N(n), *p_errno()); else printf("%s = %.11g errno%d\n", N(n), r, *p_errno()); } }
#ifdef _M_X64
        { FFn f = (FFn)G("floorf"); FFF g = (FFF)G("fmodf"), h = (FFF)G("powf"); FFn q = (FFn)G("sinf"); if (f) printf("%s = %g %g\n", N("floorf"), f(-2.5f), f(1e20f)); if (g) printf("%s = %g\n", N("fmodf"), g(-7.5f, 2.0f)); if (h) printf("%s = %.6g\n", N("powf"), h(2.0f, 0.5f)); if (q) printf("%s = %.6g\n", N("sinf"), q(0.5f)); }
#endif
    }
}
static void fpstate(void) { // cờ và chế độ làm tròn nhìn qua DLL
    typedef unsigned (__cdecl *Ctl)(unsigned, unsigned); typedef unsigned (__cdecl *St)(void); typedef int (__cdecl *IntV)(void); typedef int (__cdecl *IntI)(int);
    EACH() {
        Ctl ctl = (Ctl)G("_controlfp"); St st = (St)G("_statusfp"), clr = (St)G("_clearfp"); unsigned old, r; volatile double one = 1, zero = 0, three = 3; volatile double x; unsigned long long bits;
        if (!ctl || !st || !clr) { P_SKIP(N("controlfp")); continue; }
        old = ctl(0, 0); printf("%s = %08x\n", N("cw"), old & 0x3000300u); clr(); x = one / zero; printf("%s = %x\n", N("sw_div0"), st() & 8); printf("%s = %x\n", N("clear_returns"), clr() & 8); printf("%s = %x\n", N("sw_after"), st() & 8); x = one / three; printf("%s = %x\n", N("sw_inexact"), st() & 1); clr();
        r = ctl(0x200, 0x300); x = one / three; ctl(old, 0x300); { double y = x; memcpy(&bits, &y, 8); } printf("%s = %x %016llx\n", N("round_up"), r & 0x300, bits);
        { IntI set = (IntI)G("fesetround"); IntV get = (IntV)G("fegetround"); DD ri = (DD)G("rint"); if (set && get && ri) { set(0x100); printf("%s = %x %g\n", N("fesetround"), get(), ri(2.75)); set(0); } }
        { IntI test = (IntI)G("fetestexcept"), clear = (IntI)G("feclearexcept"); if (test && clear) { clear(31); x = one / zero; printf("%s = %x\n", N("fetestexcept"), test(8)); clear(31); } }
    }
}
static void convert(void) {
    static const char *const v[] = { "1.5", "  -2.5e3xyz", ".", "1e400", "1e-400", "0x1p-3", "inf", "nan", "1e+", "9007199254740993", "4.9e-324", "" };
    EACH() {
        double (__cdecl *sd)(const char *, char **) = (double (__cdecl *)(const char *, char **))G("strtod"); long (__cdecl *sl)(const char *, char **, int) = (long (__cdecl *)(const char *, char **, int))G("strtol"); unsigned long (__cdecl *sul)(const char *, char **, int) = (unsigned long (__cdecl *)(const char *, char **, int))G("strtoul"); __int64 (__cdecl *si)(const char *, char **, int) = (__int64 (__cdecl *)(const char *, char **, int))G("_strtoi64"); int i; char n[32], *e;
        if (sd) for (i = 0; i < 12; i++) { double d; unsigned long long u; *p_errno() = 0; d = sd(v[i], &e); memcpy(&u, &d, 8); sprintf(n, "strtod_%d", i); if (d != d) printf("%s = nan %d errno%d\n", N(n), (int)(e - v[i]), *p_errno()); else printf("%s = %016llx %d errno%d\n", N(n), u, (int)(e - v[i]), *p_errno()); }
        if (sl) { static const char *const g[] = { "2147483648", "-2147483649", "0x1Fz", "089", "abc", "+-5", "0xg" }; for (i = 0; i < 7; i++) { long r; *p_errno() = 0; r = sl(g[i], &e, 0); sprintf(n, "strtol_%d", i); printf("%s = %ld %d errno%d\n", N(n), r, (int)(e - g[i]), *p_errno()); } }
        if (sul) { *p_errno() = 0; printf("%s = %lu", N("strtoul_neg"), sul("-1", NULL, 10)); printf(" errno%d\n", *p_errno()); } if (si) printf("%s = %lld\n", N("strtoi64"), si("-9223372036854775809", NULL, 10));
        { int (__cdecl *ai)(const char *) = (int (__cdecl *)(const char *))G("atoi"); double (__cdecl *af)(const char *) = (double (__cdecl *)(const char *))G("atof"); if (ai) P_NUM(N("atoi_big"), ai("99999999999")); if (af) printf("%s = %g\n", N("atof"), af("1.25e2z")); }
        { char *(__cdecl *it)(int, char *, int) = (char *(__cdecl *)(int, char *, int))G("_itoa"); char b[40]; if (it) { P_STR(N("itoa_neg10"), it(-123, b, 10)); P_STR(N("itoa_neg16"), it(-1, b, 16)); } }
        { char *(__cdecl *gc)(double, int, char *) = (char *(__cdecl *)(double, int, char *))G("_gcvt"); char *(__cdecl *fc)(double, int, int *, int *) = (char *(__cdecl *)(double, int, int *, int *))G("_fcvt"), *(__cdecl *ec)(double, int, int *, int *) = (char *(__cdecl *)(double, int, int *, int *))G("_ecvt"); char b[64]; int d, s; if (gc) { P_STR(N("gcvt"), gc(1.5e10, 5, b)); P_STR(N("gcvt_int"), gc(100.0, 6, b)); P_STR(N("gcvt_small"), gc(-0.000012345, 4, b)); P_STR(N("gcvt_e100"), gc(1e100, 6, b)); } if (fc) { P_STR(N("fcvt"), fc(-1234.5678, 2, &d, &s)); printf("%s = %d %d\n", N("fcvt_ds"), d, s); P_STR(N("fcvt_small"), fc(0.00012, 6, &d, &s)); printf("%s = %d %d\n", N("fcvt_small_ds"), d, s); } if (ec) { P_STR(N("ecvt"), ec(0.0, 4, &d, &s)); printf("%s = %d %d\n", N("ecvt_ds"), d, s); } }
    }
}
static int sgn(int v) { return (v > 0) - (v < 0); }
static int __cdecl modcmp(const void *a, const void *b) { return *(const int *)a % 10 - *(const int *)b % 10; }
static void strs(void) {
    EACH() {
        typedef int (__cdecl *Cmp)(const char *, const char *); typedef int (__cdecl *CpyS)(char *, size_t, const char *); typedef char *(__cdecl *StrI)(int); typedef int (__cdecl *II)(int); typedef char *(__cdecl *SetLoc)(int, const char *);
        Cmp ic = (Cmp)G("_stricmp"), sc = (Cmp)G("strcmp"), co = (Cmp)G("strcoll"); CpyS cs = (CpyS)G("strcpy_s"); StrI se = (StrI)G("strerror"); SetLoc sl = (SetLoc)G("setlocale"); char b[32]; int i; char n[32];
        if (ic) P_NUM(N("stricmp"), sgn(ic("abc_", "ABCd"))); if (sc) P_NUM(N("strcmp_high"), sgn(sc("\xff", "a"))); if (co) P_NUM(N("strcoll"), sgn(co("a", "B")));
        if (cs) { int r; bad = 0; memset(b, '#', 8); r = cs(b, 3, "abcdef"); printf("%s = %d bad%d\n", N("strcpy_s_small"), r, bad); P_HEX(N("strcpy_s_buf"), b, 1); }
        if (se) { static const int e[] = { 0, 2, 13, 17, 22, 33, 34, 42, 110, 999, -1 }; for (i = 0; i < 11; i++) { sprintf(n, "strerror_%d", e[i]); P_STR(N(n), se(e[i])); } }
        if (sl) { P_STR(N("locale"), sl(0, NULL)); P_STR(N("locale_bad"), sl(0, "xx-nonsense")); P_STR(N("locale_C"), sl(0, "C")); { char *r = sl(0, "German_Germany.1252"); P_STR(N("locale_german"), r); if (r) { pf(b, 32, "%.2f", 1.5); P_STR(N("locale_german_printf"), b); } sl(0, "C"); } }
        { static const char *const cn[] = { "isalpha", "isspace", "ispunct", "iscntrl", "isprint", "isgraph" }; int k; for (k = 0; k < 6; k++) { II f = (II)G(cn[k]); unsigned h = 2166136261u; if (!f) continue; for (i = 0; i < 256; i++) h = (h ^ (unsigned)(f(i) != 0)) * 16777619u; printf("%s = %08x\n", N(cn[k]), h); } }
        { static const char *const cn[] = { "iswalpha", "iswspace", "iswpunct", "iswprint", "iswupper", "iswdigit" }; static const unsigned short c[] = { 0x41, 0xe9, 0xd7, 0x3b1, 0x416, 0x4e00, 0x3042, 0x660, 0x3000, 0x200b, 0xb2, 0xa0 }; int k; for (k = 0; k < 6; k++) { int (__cdecl *f)(wint_t) = (int (__cdecl *)(wint_t))G(cn[k]); char m[16]; if (!f) continue; for (i = 0; i < 12; i++) m[i] = f(c[i]) ? '1' : '0'; m[12] = 0; P_STR(N(cn[k]), m); } }
        { typedef void (__cdecl *Srand)(unsigned); typedef int (__cdecl *Rand)(void); Srand sr = (Srand)G("srand"); Rand rn = (Rand)G("rand"); if (sr && rn) { sr(1); i = rn(); printf("%s = %d %d %d\n", N("rand"), i, rn(), rn() > -1); } }
        { typedef void (__cdecl *Qs)(void *, size_t, size_t, int (__cdecl *)(const void *, const void *)); Qs q = (Qs)G("qsort"); int u[20]; for (i = 0; i < 20; i++) u[i] = i * 7 + 3; if (q) { q(u, 20, 4, modcmp); P_HEX(N("qsort_order"), u, 80); } }
        { typedef size_t (__cdecl *Mbs)(wchar_t *, const char *, size_t); typedef size_t (__cdecl *Wcs)(char *, const wchar_t *, size_t); Mbs mb = (Mbs)G("mbstowcs"); Wcs wc = (Wcs)G("wcstombs"); wchar_t w[8]; memset(w, 0, sizeof w); if (mb) { P_NUM(N("mbstowcs"), mb(w, "a\xe9", 8)); P_WSTR(N("mbstowcs_out"), w); } if (wc) P_NUM(N("wcstombs_bad"), wc(b, L"a\x4e00", 32)); }
        { typedef void *(__cdecl *Mal)(size_t); typedef size_t (__cdecl *Msz)(void *); typedef void (__cdecl *Fre)(void *); Mal m = (Mal)G("malloc"); Msz z = (Msz)G("_msize"); Fre f = (Fre)G("free"); if (m && z && f) { void *p = m(37); P_NUM(N("msize"), z(p)); f(p); p = m(0); P_NUM(N("malloc0"), p != NULL); f(p); } }
    }
}
static void times(void) {
    EACH() {
        typedef struct tm *(__cdecl *Gm)(const __int64 *); typedef __int64 (__cdecl *Mk)(struct tm *); typedef size_t (__cdecl *Sf)(char *, size_t, const char *, const struct tm *); typedef char *(__cdecl *As)(const struct tm *); typedef int (__cdecl *Pe)(const char *); typedef void (__cdecl *Tz)(void);
        Gm gm = (Gm)G("_gmtime64"), lt = (Gm)G("_localtime64"); Mk mk = (Mk)G("_mktime64"), mg = (Mk)G("_mkgmtime64"); Sf sf = (Sf)G("strftime"); As as = (As)G("asctime"); Pe pe = (Pe)G("_putenv"); Tz tz = (Tz)G("_tzset"); __int64 s; struct tm t, *g; char b[128], n[32]; int i;
        static const __int64 v[] = { 0, 951782400, 4102444800ll, -1, 32535215999ll };
        if (gm) for (i = 0; i < 5; i++) { s = v[i]; g = gm(&s); sprintf(n, "gmtime_%d", i); if (!g) printf("%s = null\n", N(n)); else printf("%s = %d-%d-%d %d:%d:%d w%d y%d\n", N(n), g->tm_year, g->tm_mon, g->tm_mday, g->tm_hour, g->tm_min, g->tm_sec, g->tm_wday, g->tm_yday); }
        memset(&t, 0, sizeof t); t.tm_year = 124; t.tm_mon = 1; t.tm_mday = 9; t.tm_hour = 13; if (mg) P_NUM(N("mkgmtime"), mg(&t)); if (as) { char *a = as(&t); if (a) { strcpy(b, a); b[strcspn(b, "\n")] = 0; P_STR(N("asctime"), b); } }
        if (sf) { static const char *const f[] = { "%a %A %b %B", "%c", "%H %I %j %m %M %p", "%U %w %W", "%x %X", "%y %Y %%", "%#c", "%#x", "%#d %#m %#H" }; for (i = 0; i < 9; i++) { b[0] = 0; sf(b, 128, f[i], &t); sprintf(n, "strftime_%d", i); P_STR(N(n), b); } if (ucrt) { b[0] = 0; sf(b, 128, "%F %T %D %e %G %V %u %R %r %h %C", &t); P_STR(N("strftime_c99"), b); } }
        if (pe && tz && lt && mk) { pe("TZ=EST5EDT"); tz(); s = 1215000000; g = lt(&s); if (g) printf("%s = %d:%d dst%d\n", N("tz_summer"), g->tm_hour, g->tm_min, g->tm_isdst); s = 1231000000; g = lt(&s); if (g) printf("%s = %d:%d dst%d\n", N("tz_winter"), g->tm_hour, g->tm_min, g->tm_isdst); memset(&t, 0, sizeof t); t.tm_year = 109; t.tm_mon = 13; t.tm_mday = 35; t.tm_isdst = -1; P_NUM(N("mktime_norm"), mk(&t)); pe("TZ="); tz(); }
    }
}
static void files(void) {
    EACH() {
        typedef void *(__cdecl *Op)(const char *, const char *); typedef int (__cdecl *Cl)(void *); typedef size_t (__cdecl *Rd)(void *, size_t, size_t, void *); typedef int (__cdecl *Ps)(const char *, void *); typedef long (__cdecl *Tl)(void *); typedef int (__cdecl *Sk)(void *, long, int); typedef int (__cdecl *Rm)(const char *); typedef int (__cdecl *Eo)(void *);
        Op op = (Op)G("fopen"); Cl cl = (Cl)G("fclose"); Rd rd = (Rd)G("fread"); Ps ps = (Ps)G("fputs"); Tl tl = (Tl)G("ftell"); Sk sk = (Sk)G("fseek"); Rm rm = (Rm)G("remove"); Eo eo = (Eo)G("feof"); void *f; char b[64]; int k; const char *fn = "cpu_probe_dll.txt";
        if (!op || !cl || !rd || !ps || !tl || !sk || !rm || !eo) { P_SKIP(N("files")); continue; }
        *p_errno() = 0; f = op("cpu_probe_missing.txt", "r"); printf("%s = %d errno%d\n", N("missing"), f != NULL, *p_errno()); f = op(fn, "w"); if (!f) { P_SKIP(N("files")); continue; } ps("one\ntwo\r\n\x1a after", f); P_NUM(N("text_tell"), tl(f)); cl(f); f = op(fn, "rb"); k = (int)rd(b, 1, 64, f); P_HEX(N("raw"), b, k); P_NUM(N("eof"), eo(f) != 0); cl(f);
        f = op(fn, "r"); k = (int)rd(b, 1, 64, f); P_HEX(N("text"), b, k); cl(f); f = op(fn, "ab"); ps("+", f); P_NUM(N("append_tell"), tl(f)); cl(f); f = op(fn, "r+b"); sk(f, -2, 2); k = (int)rd(b, 1, 9, f); P_HEX(N("tail"), b, k); P_NUM(N("seek_bad"), sk(f, -5, 0)); cl(f);
        if (ucrt) { f = op(fn, "wx"); P_NUM(N("wx_exists"), f != NULL); if (f) cl(f); } P_NUM(N("remove"), rm(fn)); *p_errno() = 0; k = rm(fn); printf("%s = %d errno%d\n", N("remove_again"), k, *p_errno());
    }
}
static unsigned __stdcall thr(void *p) { *p_errno() = 77; *(volatile LONG *)p = 1; return 42; }
static void threads(void) {
    EACH() {
        typedef uintptr_t (__cdecl *Bt)(void *, unsigned, unsigned (__stdcall *)(void *), void *, unsigned, unsigned *); Bt bt = (Bt)G("_beginthreadex"); static volatile LONG ran; unsigned id = 0; DWORD code = 0; HANDLE h; int e;
        if (!bt) { P_SKIP(N("thread")); continue; }
        ran = 0; *p_errno() = 5; h = (HANDLE)bt(NULL, 0, thr, (void *)&ran, 0, &id); P_NUM(N("begin"), h != 0 && id != 0); P_NUM(N("wait"), WaitForSingleObject(h, 5000)); GetExitCodeThread(h, &code); P_NUM(N("code"), code); P_NUM(N("ran"), ran); e = *p_errno(); P_NUM(N("errno_per_thread"), e); CloseHandle(h);
    }
}

PROBE_MAIN({ "formats", formats }, { "scans", scans }, { "maths", maths }, { "fpstate", fpstate }, { "convert", convert }, { "strs", strs }, { "times", times }, { "files", files }, { "threads", threads })
