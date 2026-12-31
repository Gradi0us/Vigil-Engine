// Thư viện C liên kết tĩnh: chuỗi, bộ mã, locale, thời gian với đầu vào cố định, sắp xếp, tệp chữ và tệp nhị phân, luồng, setjmp.
#include "../probe.h"
#include <errno.h>
#include <locale.h>
#include <time.h>
#include <process.h>
#include <io.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <setjmp.h>
#include <limits.h>
#include <ctype.h>
#include <wctype.h>
#include <mbstring.h>
#include <stdint.h>
#include <search.h>
#include <direct.h>
#include <signal.h>

static int bad_calls;
static void __cdecl bad_param(const wchar_t *a, const wchar_t *b, const wchar_t *c, unsigned d, uintptr_t e) { (void)a; (void)b; (void)c; (void)d; (void)e; bad_calls++; }
static int sgn(int v) { return (v > 0) - (v < 0); }
#define BAD(name, e) do { long long r_; bad_calls = 0; errno = 0; r_ = (long long)(e); printf("%s = %lld errno%d calls%d\n", name, r_, errno, bad_calls); } while (0)

static void memory(void) {
    _set_invalid_parameter_handler(bad_param);
    char b[40]; int i; volatile size_t n = 20;
#define FILL() for (i = 0; i < 40; i++) b[i] = (char)('A' + i)
    FILL(); memmove(b + 3, b, n); P_HEX("memmove_up", b, 40); FILL(); memmove(b, b + 3, n); P_HEX("memmove_down", b, 40); FILL(); memmove(b + 1, b, n + 15); P_HEX("memmove_up1", b, 40); FILL(); memmove(b + 16, b, n); P_HEX("memmove_16", b, 40);
    P_NUM("memcmp", sgn(memcmp("abc\x80", "abc\x01", n - 16))); P_NUM("memchr", (char *)memchr("hello", 'l', 5) != NULL); P_NUM("memicmp", _memicmp("ABC", "abc", 3)); _swab((char *)"abcdef", b, 6); P_HEX("swab", b, 6);
    { void *p = _aligned_malloc(100, 256); P_NUM("aligned", p && !((UINT_PTR)p & 255)); P_NUM("aligned_msize", _aligned_msize(p, 256, 0)); _aligned_free(p); p = malloc(0); P_NUM("malloc0", p != NULL); P_NUM("msize0", _msize(p)); free(p); p = malloc(37); P_NUM("msize37", _msize(p)); P_NUM("malloc_align", (UINT_PTR)p % (2 * sizeof(void *))); p = realloc(p, 1000); P_NUM("realloc_msize", _msize(p)); P_NUM("realloc0", realloc(p, 0) == NULL); { volatile size_t big = (size_t)-1 / 2; errno = 0; P_NUM("calloc_overflow", calloc(big, 4) == NULL); P_NUM("calloc_errno", errno); } }
}
static void str(void) {
    char b[32], *ctx = NULL, *t; wchar_t w[32]; int k = 0; char n[24];
    _set_invalid_parameter_handler(bad_param);
    strcpy(b, ";a;;bc;"); for (t = strtok(b, ";"); t; t = strtok(NULL, ";")) { sprintf(n, "strtok_%d", k++); P_STR(n, t); } strcpy(b, "x y"); P_STR("strtok_s", strtok_s(b, " ", &ctx)); P_STR("strtok_s_rest", ctx);
    P_NUM("stricmp", sgn(_stricmp("HeLLo", "hEllO"))); P_NUM("stricmp_lt", sgn(_stricmp("abc_", "ABCd"))); P_NUM("strnicmp", sgn(_strnicmp("ABCx", "abcy", 3))); P_NUM("strcmp_high", sgn(strcmp("\xff", "a"))); P_NUM("wcsicmp", sgn(_wcsicmp(L"\xc9", L"\xe9"))); P_NUM("strcoll", sgn(strcoll("a", "B")));
    BAD("strcpy_s_small", strcpy_s(b, 3, "abcdef")); P_HEX("strcpy_s_buf", b, 1); BAD("strcpy_s_null", strcpy_s(b, 8, NULL)); BAD("strncpy_s_trunc", strncpy_s(b, 4, "abcdef", _TRUNCATE)); P_STR("strncpy_s_buf", b); BAD("strcat_s", strcat_s(b, 32, "zz")); P_STR("strcat_s_buf", b); BAD("strcat_s_small", strcat_s(b, 6, "yy")); BAD("memcpy_s_small", memcpy_s(b, 2, "abcd", 4)); BAD("sprintf_s_small", sprintf_s(b, 4, "%d", 123456)); BAD("fopen_null", fopen(NULL, "r") != NULL); BAD("itoa_s_small", _itoa_s(12345, b, 3, 10));
    memset(b, '#', 8); strncpy(b, "ab", 5); P_HEX("strncpy_pad", b, 8); strcpy(b, "abc"); P_STR("strrev", _strrev(b)); P_STR("strupr", _strupr(b)); P_STR("strlwr", _strlwr(b)); P_STR("strstr", strstr("hello world", "o w")); P_STR("strrchr", strrchr("a/b/c", '/')); P_NUM("strcspn", strcspn("hello", "lo")); P_NUM("strspn", strspn("aabbc", "ab")); P_STR("strpbrk", strpbrk("hello", "xl")); P_NUM("strnlen", strnlen("hello", 3));
    P_STR("strerror_2", strerror(2)); P_STR("strerror_22", strerror(22)); P_STR("strerror_0", strerror(0)); P_STR("strerror_999", strerror(999)); P_STR("strerror_110", strerror(110)); wcscpy(w, L"\x3b1z"); P_WSTR("wcsupr_C", _wcsupr(w));
    { char dr[4], di[64], f[64], e[32], o[128]; _splitpath("C:\\a b\\c.d\\file.tar.gz", dr, di, f, e); printf("splitpath : %s|%s|%s|%s\n", dr, di, f, e); _splitpath("\\\\srv\\share\\x", dr, di, f, e); printf("splitpath_unc : %s|%s|%s|%s\n", dr, di, f, e); _makepath(o, "D", "dir/sub", "nm", "ext"); P_STR("makepath", o); }
    { unsigned r = _rotl(1, 33); P_NUM("rotl33", r); P_NUM("abs_min", abs(INT_MIN)); { div_t d = div(-7, 2); printf("div = %d %d\n", d.quot, d.rem); } srand(1); P_NUM("rand1", rand()); P_NUM("rand2", rand()); srand(12345); P_NUM("rand_12345", rand()); }
}
static void ctypes(void) {
    _set_invalid_parameter_handler(bad_param);
    int i; char m[260]; static int (__cdecl *const f[])(int) = { isalpha, isdigit, isspace, ispunct, iscntrl, isprint, isxdigit, isupper, isgraph, isalnum }; static const char *const nm[] = { "isalpha", "isdigit", "isspace", "ispunct", "iscntrl", "isprint", "isxdigit", "isupper", "isgraph", "isalnum" }; int k;
    for (k = 0; k < 10; k++) { unsigned h = 2166136261u; int n = 0; for (i = 0; i < 256; i++) { int v = f[k](i) != 0; n += v; h = (h ^ (unsigned)v) * 16777619u; } printf("%s = %d %08x\n", nm[k], n, h); }
    { static const wint_t c[] = { 0x41, 0xe9, 0xd7, 0x3b1, 0x416, 0x4e00, 0x3042, 0xac00, 0x660, 0x3000, 0x200b, 0xffff, 0xb2, 0xa0, 0x2028 }; for (i = 0; i < 15; i++) { sprintf(m, "wctype_%04x", c[i]); printf("%s = %d%d%d%d%d%d%d%d\n", m, !!iswalpha(c[i]), !!iswdigit(c[i]), !!iswspace(c[i]), !!iswpunct(c[i]), !!iswcntrl(c[i]), !!iswprint(c[i]), !!iswupper(c[i]), !!iswlower(c[i])); } }
    P_NUM("towupper_a", towupper(L'a')); P_NUM("towupper_e9", towupper(0xe9)); P_NUM("towlower_416", towlower(0x416)); P_NUM("toupper_e9", toupper(0xe9)); P_NUM("isblank_tab", !!isblank('\t')); P_NUM("isprint_tab", !!isprint('\t'));
}
static void locales(void) {
    _set_invalid_parameter_handler(bad_param);
    wchar_t w[16]; char b[32]; size_t n; char *r;
    P_STR("initial", setlocale(LC_ALL, NULL)); P_STR("bad", setlocale(LC_ALL, "xx-nonsense")); setlocale(LC_ALL, "C"); P_NUM("mb_cur_max", MB_CUR_MAX); P_STR("decimal", localeconv()->decimal_point); P_STR("thousands", localeconv()->thousands_sep); P_NUM("grouping_empty", !*localeconv()->grouping);
    memset(w, 0, sizeof w); P_NUM("mbstowcs_C", mbstowcs(w, "a\xe9\x80", 16)); P_WSTR("mbstowcs_C_out", w); errno = 0; P_NUM("wcstombs_C_bad", wcstombs(b, L"a\x4e00", 32)); P_NUM("wcstombs_C_errno", errno); P_NUM("wcstombs_C_len", wcstombs(NULL, L"abc", 0)); P_NUM("mbtowc_C", mbtowc(w, "\xe9", 1)); P_NUM("wctomb_ff", wctomb(b, 0xff)); P_NUM("wctomb_100", wctomb(b, 0x100)); P_NUM("btowc_80", btowc(0x80));
    r = setlocale(LC_ALL, "en-US.UTF-8"); P_STR("utf8_name", r); if (!r) { P_SKIP("utf8"); return; }
    P_NUM("utf8_cur_max", MB_CUR_MAX); memset(w, 0, sizeof w); P_NUM("utf8_mbstowcs", mbstowcs(w, "\xe6\x97\xa5\xf0\x9f\x98\x80z", 16)); P_WSTR("utf8_mbstowcs_out", w); memset(b, 0, 32); P_NUM("utf8_wcstombs", wcstombs(b, L"\x65e5\xd83d\xde00z", 32)); P_HEX("utf8_wcstombs_out", b, 10); P_NUM("utf8_bad", mbstowcs(w, "\xc3(", 16)); P_NUM("utf8_mblen", mblen("\xe6\x97\xa5", 3)); P_NUM("utf8_mblen_short", mblen("\xe6\x97", 2)); { mbstate_t st; memset(&st, 0, sizeof st); P_NUM("mbrtowc_part", (int)mbrtowc(w, "\xe6", 1, &st)); P_NUM("mbrtowc_rest", (int)mbrtowc(w, "\x97\xa5", 2, &st)); P_NUM("mbrtowc_val", w[0]); }
    P_NUM("utf8_towupper", towupper(0xe9)); n = snprintf(b, 32, "%ls", L"\x65e5"); P_NUM("utf8_printf_ls", n);
    P_STR("ctype_only", setlocale(LC_CTYPE, "C")); P_STR("mixed", setlocale(LC_ALL, NULL)); 
    r = setlocale(LC_NUMERIC, "de-DE"); P_STR("german", r); if (r) { P_STR("german_decimal", localeconv()->decimal_point); P_STR("german_thousands", localeconv()->thousands_sep); snprintf(b, 32, "%.2f", 1.5); P_STR("german_printf", b); printf("german_strtod = %d\n", (int)(strtod("1,5", NULL) * 10)); }
    r = setlocale(LC_TIME, "fr-FR"); if (r) { struct tm t; memset(&t, 0, sizeof t); t.tm_year = 100; t.tm_mday = 3; t.tm_mon = 0; t.tm_wday = 1; t.tm_yday = 2; strftime(b, 32, "%A", &t); P_STR("french_day", b); } else P_SKIP("french_day");
    { _locale_t l = _create_locale(LC_ALL, "C"); setlocale(LC_ALL, "de-DE"); if (l) { _snprintf_l(b, 32, "%.2f", l, 1.5); P_STR("printf_l_C", b); _free_locale(l); } }
    P_STR("back_to_C", setlocale(LC_ALL, "C"));
}
static void oneline(const char *name, char *s) { if (s && *s) s[strcspn(s, "\n")] = 0; P_STR(name, s); }
static void times(void) {
    _set_invalid_parameter_handler(bad_param);
    static const long long v[] = { 0, 951782400ll, 1234567890ll, 2147483648ll, 4102444800ll, 32535215999ll }; int i; char b[200], n[32]; struct tm t; time_t x;
    for (i = 0; i < 6; i++) { __time64_t s = v[i]; struct tm *g = _gmtime64(&s); sprintf(n, "gmtime_%d", i); if (!g) printf("%s = null\n", n); else printf("%s = %d-%d-%d %d:%d:%d w%d y%d d%d\n", n, g->tm_year, g->tm_mon, g->tm_mday, g->tm_hour, g->tm_min, g->tm_sec, g->tm_wday, g->tm_yday, g->tm_isdst); }
    { __time64_t s = -1; errno = 0; P_NUM("gmtime_neg", _gmtime64_s(&t, &s)); P_NUM("gmtime_neg_mday", t.tm_mday); s = -43200; P_NUM("gmtime_neg12h", _gmtime64_s(&t, &s)); s = 32535215999ll + 200000; P_NUM("gmtime_big", _gmtime64_s(&t, &s)); }
    _putenv("TZ=EST5EDT"); _tzset(); { long z = 0; int d = 0; _get_timezone(&z); _get_daylight(&d); printf("tz = %ld %d\n", z, d); }
    x = 1215000000; { struct tm *l = localtime(&x); printf("local_summer = %d:%d dst%d\n", l->tm_hour, l->tm_min, l->tm_isdst); oneline("ctime", ctime(&x)); strftime(b, sizeof b, "%z|%Z", l); P_STR("strftime_z", b); } x = 1231000000; { struct tm *l = localtime(&x); printf("local_winter = %d:%d dst%d\n", l->tm_hour, l->tm_min, l->tm_isdst); }
    memset(&t, 0, sizeof t); t.tm_year = 109; t.tm_mon = 13; t.tm_mday = 35; t.tm_hour = 25; t.tm_min = -5; t.tm_isdst = -1; P_NUM("mktime_norm", mktime(&t)); printf("mktime_fields = %d-%d-%d %d:%d w%d y%d d%d\n", t.tm_year, t.tm_mon, t.tm_mday, t.tm_hour, t.tm_min, t.tm_wday, t.tm_yday, t.tm_isdst); memset(&t, 0, sizeof t); t.tm_year = 60; t.tm_mday = 1; P_NUM("mktime_1960", mktime(&t));
    memset(&t, 0, sizeof t); t.tm_year = 124; t.tm_mon = 1; t.tm_mday = 29; t.tm_hour = 12; P_NUM("mkgmtime", _mkgmtime(&t)); printf("mkgmtime_wday = %d %d\n", t.tm_wday, t.tm_yday); oneline("asctime", asctime(&t)); 
    { static const char *const f[] = { "%a %A %b %B", "%c", "%C %d %D %e", "%F %g %G", "%H %I %j", "%m %M %p", "%r %R %S %T", "%u %U %V %w %W", "%x %X", "%y %Y %%", "%#c", "%#x", "%#d %#m %#H %#j" }; for (i = 0; i < 13; i++) { size_t k = strftime(b, sizeof b, f[i], &t); sprintf(n, "strftime_%d", i); printf("%s = %d [%s]\n", n, (int)k, b); } }
    b[0] = 'x'; P_NUM("strftime_small", strftime(b, 3, "%Y", &t)); { wchar_t w[64]; P_NUM("wcsftime", wcsftime(w, 64, L"%Y\x5e74%m", &t)); P_WSTR("wcsftime_out", w); } printf("difftime = %g\n", difftime(100, 40)); P_NUM("clock_ok", clock() >= 0); { struct timespec ts; P_NUM("timespec_get", timespec_get(&ts, TIME_UTC)); P_NUM("nsec_ok", ts.tv_nsec >= 0 && ts.tv_nsec < 1000000000); }
    _putenv("TZ=");
}
static int ncmp; static int __cdecl icmp(const void *a, const void *b) { int x = *(const int *)a, y = *(const int *)b; ncmp++; return (x > y) - (x < y); }
static int __cdecl modcmp(const void *a, const void *b) { return *(const int *)a % 10 - *(const int *)b % 10; } // có phần tử bằng nhau: thứ tự lộ ra thuật toán
static int __cdecl ctxcmp(void *k, const void *a, const void *b) { ++*(int *)k; return *(const unsigned char *)a - *(const unsigned char *)b; }
static void sorting(void) {
    int v[100], i, ok = 1, key = 37, miss = 1000; unsigned seed = 7; for (i = 0; i < 100; i++) { seed = seed * 1103515245u + 12345u; v[i] = (int)(seed >> 16 & 0x7fff); } v[50] = 37; qsort(v, 100, 4, icmp); for (i = 1; i < 100; i++) if (v[i - 1] > v[i]) ok = 0; P_NUM("qsort_sorted", ok); P_NUM("qsort_compares", ncmp); P_NUM("bsearch_hit", bsearch(&key, v, 100, 4, icmp) != NULL); P_NUM("bsearch_miss", bsearch(&miss, v, 0, 4, icmp) == NULL);
    { int u[20]; for (i = 0; i < 20; i++) u[i] = i * 7 + 3; qsort(u, 20, 4, modcmp); P_HEX("qsort_unstable_order", u, 80); } { unsigned char c[] = "the quick brown fox"; int k = 0; qsort_s(c, 19, 1, ctxcmp, &k); P_STR("qsort_s", (char *)c); P_NUM("qsort_s_calls", k); } { unsigned cnt = 5; int a[6] = { 5, 4, 3, 2, 1, 0 }, x = 2; P_NUM("lfind", (int *)_lfind(&x, a, &cnt, 4, icmp) - a); }
}
static void files(void) {
    _set_invalid_parameter_handler(bad_param);
    const char *fn = "cpu_probe_tmp.txt"; FILE *f; char b[64]; int n, fd; struct _stat64 st; long at;
    remove(fn); errno = 0; f = fopen(fn, "r"); printf("open_missing = %d errno%d\n", f != NULL, errno);
    f = fopen(fn, "w"); if (!f) { P_SKIP("files"); return; } fputs("one\ntwo\r\n\x1a after", f); P_NUM("text_tell", ftell(f)); fclose(f); f = fopen(fn, "rb"); n = (int)fread(b, 1, 64, f); P_NUM("text_raw_len", n); P_HEX("text_raw", b, n); P_NUM("eof", !!feof(f)); fclose(f);
    f = fopen(fn, "r"); n = (int)fread(b, 1, 64, f); P_NUM("text_read_len", n); P_HEX("text_read", b, n); P_NUM("ctrlz_eof", !!feof(f)); fclose(f); f = fopen(fn, "rb"); fgets(b, 64, f); P_HEX("fgets_bin", b, strlen(b)); at = ftell(f); P_NUM("ftell", at); fseek(f, -3, SEEK_END); P_NUM("getc", fgetc(f)); ungetc('Q', f); P_NUM("ungetc", fgetc(f)); P_NUM("fseek_bad", fseek(f, -100, SEEK_SET)); fclose(f);
    f = fopen(fn, "ab"); fputs("+app", f); P_NUM("append_tell", ftell(f)); fclose(f); P_NUM("stat", _stat64(fn, &st)); P_NUM("stat_size", st.st_size); printf("stat_mode = %o\n", st.st_mode); f = fopen(fn, "r+b"); fseek(f, 4, SEEK_SET); fputs("TWO", f); fseek(f, 0, SEEK_SET); b[fread(b, 1, 7, f)] = 0; P_HEX("rplus", b, 7); fclose(f); f = fopen(fn, "r"); errno = 0; P_NUM("write_ro", fputc('x', f)); P_NUM("ferror", !!ferror(f)); clearerr(f); P_NUM("clearerr", !!ferror(f)); fclose(f); errno = 0; f = fopen(fn, "wx"); printf("open_wx = %d errno%d\n", f != NULL, errno); if (f) fclose(f);
    f = fopen(fn, "w, ccs=UTF-8"); if (f) { fputws(L"\x65e5z\n", f); fclose(f); f = fopen(fn, "rb"); n = (int)fread(b, 1, 64, f); P_HEX("ccs_utf8", b, n); fclose(f); f = fopen(fn, "r, ccs=UTF-8"); { wchar_t w[16]; w[0] = 0; fgetws(w, 16, f); P_WSTR("ccs_utf8_read", w); } fclose(f); } else P_SKIP("ccs_utf8");
    f = fopen(fn, "w, ccs=UTF-16LE"); if (f) { fputws(L"a\n", f); fclose(f); f = fopen(fn, "rb"); n = (int)fread(b, 1, 64, f); P_HEX("ccs_utf16", b, n); fclose(f); } else P_SKIP("ccs_utf16");
    fd = _open(fn, _O_CREAT | _O_TRUNC | _O_RDWR | _O_BINARY, _S_IREAD | _S_IWRITE); P_NUM("open_fd_ok", fd >= 3); if (fd >= 0) { P_NUM("write", _write(fd, "0123456789", 10)); P_NUM("lseek", _lseek(fd, 4, SEEK_SET)); P_NUM("read", _read(fd, b, 3)); P_HEX("read_data", b, 3); P_NUM("chsize", _chsize(fd, 6)); P_NUM("filelength", _filelength(fd)); P_NUM("eof_fd", _eof(fd)); P_NUM("setmode", _setmode(fd, _O_TEXT)); P_NUM("close", _close(fd)); }
    P_NUM("access_ok", _access(fn, 0)); errno = 0; printf("access_missing = %d", _access("no_such_file_x", 0)); printf(" errno%d\n", errno); errno = 0; n = _mkdir("cpu_probe_dir"); printf("mkdir = %d\n", n); errno = 0; n = _mkdir("cpu_probe_dir"); printf("mkdir_again = %d errno%d\n", n, errno); P_NUM("rmdir", _rmdir("cpu_probe_dir")); P_NUM("rename", rename(fn, "cpu_probe_tmp2.txt")); errno = 0; n = remove(fn); printf("remove_missing = %d errno%d\n", n, errno); P_NUM("remove", remove("cpu_probe_tmp2.txt"));
    { struct _finddata_t d; intptr_t h; errno = 0; h = _findfirst("cpu_probe_nothing*.zzz", &d); printf("findfirst_none = %d errno%d\n", (int)h, errno); }
}
static volatile LONG started; static unsigned tls_seen;
static unsigned __stdcall worker(void *p) { errno = 5; _set_errno(9); InterlockedIncrement(&started); if (p) _endthreadex(77); tls_seen = (unsigned)errno; return 42; }
static void threads(void) {
    unsigned id = 0; DWORD code = 0; HANDLE h; errno = 3; h = (HANDLE)_beginthreadex(NULL, 0, worker, NULL, 0, &id); P_NUM("begin", h != 0); P_NUM("id_nonzero", id != 0); P_NUM("wait", WaitForSingleObject(h, 5000)); GetExitCodeThread(h, &code); P_NUM("exit_code", code); CloseHandle(h); P_NUM("errno_is_per_thread", errno); P_NUM("errno_in_thread", tls_seen);
    h = (HANDLE)_beginthreadex(NULL, 256 * 1024, worker, (void *)1, CREATE_SUSPENDED, NULL); P_NUM("suspended_not_run", started); P_NUM("resume", ResumeThread(h)); P_NUM("wait2", WaitForSingleObject(h, 5000)); GetExitCodeThread(h, &code); P_NUM("endthreadex_code", code); CloseHandle(h);
}
static jmp_buf jb; static int sig_got;
static void jumper(int d) { if (!d) longjmp(jb, 5); jumper(d - 1); }
static void __cdecl on_sig(int s) { sig_got = s; }
static void jumps(void) {
    _set_invalid_parameter_handler(bad_param);
    volatile int k = 1; int r = setjmp(jb); P_NUM("setjmp", r); if (!r) { k = 7; jumper(3); } P_NUM("volatile_kept", k); r = setjmp(jb); if (!r) longjmp(jb, 0); P_NUM("longjmp0", r);
    P_NUM("signal_prev", signal(SIGINT, on_sig) == SIG_DFL); P_NUM("raise", raise(SIGINT)); P_NUM("handler", sig_got); P_NUM("reset_to_dfl", signal(SIGINT, SIG_DFL) == SIG_DFL); errno = 0; P_NUM("signal_bad", signal(99, on_sig) == SIG_ERR); { int e = errno; P_NUM("signal_bad_errno", e); }
    P_NUM("getenv_none", getenv("CPU_PROBE_NONE") == NULL); _putenv("CPU_PROBE_X=abc"); P_STR("getenv", getenv("cpu_probe_x")); { char t[16]; t[0] = 0; P_NUM("env_to_win32", GetEnvironmentVariableA("CPU_PROBE_X", t, 16)); } _putenv("CPU_PROBE_X="); P_NUM("putenv_removed", getenv("CPU_PROBE_X") == NULL);
}

PROBE_MAIN({ "memory", memory }, { "str", str }, { "ctypes", ctypes }, { "locales", locales }, { "times", times }, { "sorting", sorting }, { "files", files }, { "threads", threads }, { "jumps", jumps })
