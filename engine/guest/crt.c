// Thử thư viện C. Cùng tệp này dịch được bằng gcc trên Linux; hai bản phải in ra giống hệt nhau.
// Phép thử chỉ có nghĩa trên Windows nằm trong #ifdef _WIN32 và tự kiểm, chỉ in khi sai.
#ifdef _WIN32
#define __USE_MINGW_ANSI_STDIO 0 // dùng printf của DLL, không dùng bản mingw dịch sẵn vào EXE
#endif
#include <ctype.h>
#include <errno.h>
#include <float.h>
#include <limits.h>
#include <locale.h>
#include <math.h>
#include <setjmp.h>
#include <signal.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <wchar.h>
#include <wctype.h>
#ifdef _WIN32
#include <direct.h>
#include <fcntl.h>
#include <float.h>
#include <io.h>
#include <malloc.h>
#include <process.h>
#include <sys/stat.h>
#include <windows.h>
#endif

static int failed;
#define CHECK(x) do { if (!(x)) { failed++; printf("SAI dòng %d: %s\n", __LINE__, #x); } } while (0)

static void t_printf(void) {
    char b[200];
    printf("[%d] [%5d] [%-5d] [%05d] [%+d] [% d]\n", 42, 42, 42, 42, 42, 42);
    printf("[%u] [%x] [%X] [%#x] [%o] [%#o]\n", 3000000000u, 48879u, 48879u, 255u, 8u, 8u);
    printf("[%hd] [%lld] [%llu] [%llx]\n", (short)-5, -9000000000000000000ll, 18446744073709551615ull, 0x123456789abcdefull);
    printf("[%.3d] [%8.3d] [%-8.3d|] [%.0d]\n", 5, 5, 5, 0);
    printf("[%s] [%10s] [%-10s] [%.2s] [%c] [%%]\n", "abc", "abc", "abc", "abc", 'z');
    printf("[%*d] [%-*d] [%.*f]\n", 6, 7, 6, 7, 2, 3.14159);
    printf("[%f] [%.0f] [%.1f] [%10.3f] [%-10.3f] [%+.2f]\n", 1.5, 1e15, -0.06, 2.71828, 2.71828, 1.0);
    printf("[%g] [%g] [%g] [%g] [%#g]\n", 0.0001, 100000.0, 1.25, 123456.0, 2.0);
    printf("[%.10g] [%.15g] [%.17g]\n", 0.1, 0.1, 0.5);
    printf("[%.2f] [%.1f] [%.0f]\n", 2.675, 0.35, 1.5);
    int n = sprintf(b, "%d-%s-%c", 7, "bảy", '7');
    printf("%d %s\n", n, b);
    for (int i = -3; i <= 3; i++) printf("%.*f ", i + 3, 1.0 / 7 * i);
    putchar('\n');
}

static int by_int(const void *a, const void *b) { int x = *(const int *)a, y = *(const int *)b; return (x > y) - (x < y); }
static int by_str(const void *a, const void *b) { return strcmp(*(char *const *)a, *(char *const *)b); }
static jmp_buf out_of_sort;
static int calls;
static int by_escape(const void *a, const void *b) { if (++calls == 10) longjmp(out_of_sort, 77); return by_int(a, b); }

static void t_sort(void) {
    int v[200];
    unsigned s = 12345;
    for (int i = 0; i < 200; i++) { s = s * 1103515245u + 12345u; v[i] = (int)(s >> 16 & 1023) - 512; }
    qsort(v, 200, sizeof *v, by_int);
    for (int i = 0; i < 200; i += 20) printf("%d ", v[i]);
    printf("| %d\n", v[199]);
    for (int i = 1; i < 200; i++) CHECK(v[i - 1] <= v[i]);
    int key = v[57], *hit = bsearch(&key, v, 200, sizeof *v, by_int), miss = 9999;
    printf("tìm thấy %d, không thấy %s\n", hit ? *hit : -1, bsearch(&miss, v, 200, sizeof *v, by_int) ? "sai" : "đúng");
    const char *w[] = { "ổi", "cam", "xoài", "bưởi", "chanh", "táo", "mít" };
    qsort(w, 7, sizeof *w, by_str);
    for (int i = 0; i < 7; i++) printf("%s ", w[i]);
    putchar('\n');
    int code = setjmp(out_of_sort);
    if (!code) { qsort(v, 200, sizeof *v, by_escape); printf("không được tới đây\n"); }
    printf("longjmp khỏi qsort: %d sau %d lần gọi\n", code, calls);
    int again[5] = { 5, 3, 4, 1, 2 };
    qsort(again, 5, sizeof *again, by_int); // vẫn dùng lại được
    printf("%d %d %d %d %d\n", again[0], again[1], again[2], again[3], again[4]);
}

static jmp_buf jb;
static void deep(int n) { volatile char pad[256]; pad[0] = (char)n; if (n > 0) deep(n - 1 - (pad[0] < 0)); else longjmp(jb, 0); pad[1] = pad[0]; }
static void t_setjmp(void) {
    volatile int count = 0;
    volatile double keep = 1.25;
    int r = setjmp(jb);
    count++;
    if (count == 1) deep(20);
    printf("setjmp trả %d, lần %d, giữ %.2f\n", r, count, keep * 2);
    for (volatile int i = 0; i < 5; i++) { int k = setjmp(jb); if (k == 0) longjmp(jb, i + 1); printf("%d ", k); }
    putchar('\n');
}

static void t_string(void) {
    char b[64], *e;
    strcpy(b, "một, hai;ba  bốn");
    for (char *p = strtok(b, ",; "); p; p = strtok(NULL, ",; ")) printf("<%s>", p);
    putchar('\n');
    printf("%d %d %d\n", (int)strspn("aabbc", "ab"), (int)strcspn("xyz,a", ","), (int)strlen("Việt"));
    printf("%s %s %s\n", strchr("a=b=c", '='), strrchr("a=b=c", '='), strstr("kim trong bọc", "trong"));
    printf("%s\n", strpbrk("hello world", "ow"));
    strncpy(b, "abcdef", 3); b[3] = 0; strncat(b, "ghijk", 2);
    printf("%s %d %d\n", b, strcmp("a", "b") < 0, strncmp("abcX", "abcY", 3));
    printf("%d %d\n", memcmp("abc", "abd", 3) < 0, (int)((char *)memchr("hello", 'l', 5) - "hello" >= 0));
    memmove(b + 1, b, 5); b[6] = 0;
    printf("%s\n", b);
    printf("%d %d %.3f\n", atoi(" -42abc"), atoi("x"), atof("2.5e2xyz"));
    printf("%d", (int)strtol("0x7fg", &e, 0)); printf(" %s", e);
    printf(" %d %u\n", (int)strtol("-0777", &e, 8), (unsigned)strtoul("zz", &e, 36));
    printf("%lld %llu\n", strtoll("-9223372036854775808", NULL, 10), strtoull("ffffffffffffffff", NULL, 16));
    printf("%.4f", strtod("  -1.5e-1 rest", &e)); printf("%s\n", e);
    for (int i = 0; i < 128; i++) putchar(isalpha(i) ? 'a' : isdigit(i) ? 'd' : isspace(i) ? 's' : ispunct(i) ? 'p' : iscntrl(i) ? 'c' : isprint(i) ? 'P' : '?');
    printf("\n%c%c %d %d\n", toupper('q'), tolower('Q'), !!isxdigit('f'), !!isxdigit('g'));
    div_t d = div(-7, 2); lldiv_t ld = lldiv(-7000000000000ll, 3);
    printf("%d %d %lld %lld %d\n", d.quot, d.rem, ld.quot, ld.rem, abs(-5));
}

static void t_wide(void) {
    wchar_t w[64], *e;
    char b[64];
    wcscpy(w, L"rộng"); wcscat(w, L"-abc");
    printf("%d %d %d\n", (int)wcslen(w), wcscmp(w, L"rộng"), wcschr(w, L'-') == w + 4);
    printf("%d %.2f\n", (int)wcstol(L" 123x", &e, 10), wcstod(L"4.75", NULL));
    printf("%d %s\n", (int)wcstombs(b, L"plain", sizeof b), b);
    printf("%d %d\n", (int)mbstowcs(w, "ascii", 64), w[4] == L'i');
    printf("%d %d\n", (int)towupper(L'a'), !!iswdigit(L'7'));
    printf("%ls %S|%5.2ls|\n", L"wide", L"to", L"xyz");
}

static void t_scan(void) {
    int a = 0, b = 0, n = 0; unsigned x = 0; char s[32] = "", c[4] = ""; double d = 0; float f = 0; long long q = 0;
    int r = sscanf("12,-7 0x1f từ xyz 3.5e2 1.25 123456789012", "%d,%i %x %31s %3c %lf %f %lld%n", &a, &b, &x, s, c, &d, &f, &q, &n);
    printf("%d: %d %d %x %s %.3s %.1f %.2f %lld %d\n", r, a, b, x, s, c, d, f, q, n);
    r = sscanf("key = value # ghi chú", "%[a-z] = %[^#]", s, s + 10);
    printf("%d: %s|%s|\n", r, s, s + 10);
    printf("%d %d\n", sscanf("", "%d", &a), sscanf("abc", "%d", &a));
    r = sscanf("99 100", "%*d %d", &a);
    printf("%d %d\n", r, a);
}

static void t_file(void) {
    const char *name = "vg_crt_test.txt";
    char line[64];
    FILE *f = fopen(name, "w");
    CHECK(f != NULL);
    if (!f) return;
    for (int i = 0; i < 5; i++) fprintf(f, "dòng %d\n", i);
    fputs("cuối\n", f); fputc('!', f); fputc('\n', f);
    CHECK(fclose(f) == 0);
    f = fopen(name, "r");
    int n = 0;
    while (fgets(line, sizeof line, f)) { line[strcspn(line, "\n")] = 0; printf("%d:%s ", n++, line); }
    printf("| eof %d lỗi %d\n", !!feof(f), !!ferror(f));
    rewind(f);
    printf("%c", fgetc(f)); ungetc('D', f); printf("%c", fgetc(f));
    long at = 0;
    fgets(line, sizeof line, f); at = ftell(f); fgets(line, sizeof line, f);
    fseek(f, at, SEEK_SET);
    char l2[64]; fgets(l2, sizeof l2, f);
    printf(" ftell và fseek: %s\n", strcmp(line, l2) ? "sai" : "đúng");
    fclose(f);
    f = fopen(name, "a"); fputs("thêm\n", f); fclose(f);
    f = fopen(name, "r"); n = 0; int ch, last = 0; while ((ch = getc(f)) != EOF) { n++; last = ch; } fclose(f);
    printf("%d ký tự, cuối %d\n", n, last);

    f = fopen(name, "wb+");
    unsigned char raw[20000];
    for (int i = 0; i < 20000; i++) raw[i] = (unsigned char)(i * 7 + (i >> 8));
    printf("ghi %d\n", (int)fwrite(raw, 4, 5000, f));
    fseek(f, 10001, SEEK_SET);
    unsigned char two[2]; n = (int)fread(two, 1, 2, f);
    printf("đọc %d: %d %d, vị trí %ld\n", n, two[0] == raw[10001], two[1] == raw[10002], ftell(f));
    fseek(f, -3, SEEK_CUR); fputc(99, f); fseek(f, 10000, SEEK_SET);
    printf("sửa %d\n", fgetc(f));
    fseek(f, 0, SEEK_END); printf("dài %ld\n", ftell(f));
    fseek(f, 0, SEEK_SET);
    unsigned char back[20000]; n = (int)fread(back, 1, sizeof back, f); raw[10000] = 99;
    printf("đọc hết %d giống %d, đọc nữa %d eof %d\n", n, !memcmp(raw, back, sizeof raw), (int)fread(back, 1, 1, f), !!feof(f));
    fclose(f);

    f = fopen(name, "w"); fprintf(f, "10 20.5 ba\n-7"); fclose(f);
    f = fopen(name, "r"); int a, b; double d; char s[8];
    n = fscanf(f, "%d %lf %7s", &a, &d, s); printf("%d %d %.1f %s ", n, a, d, s);
    n = fscanf(f, "%d", &b); printf("%d %d %d\n", n, b, fscanf(f, "%d", &a)); fclose(f);
    printf("đổi tên %d, ", rename(name, "vg_crt_2.txt")); printf("xóa %d, ", remove("vg_crt_2.txt")); printf("xóa nữa %d\n", remove("vg_crt_2.txt"));
    errno = 0;
    f = fopen("khong/co/tep", "r");
    printf("mở tệp không có: %d errno %d\n", f != NULL, errno == ENOENT);
    f = tmpfile(); CHECK(f != NULL);
    if (f) { fputs("tạm", f); rewind(f); printf("tmpfile %s\n", fgets(line, sizeof line, f)); fclose(f); }
}

static void t_time(void) {
    time_t t = 1700000000;
    struct tm *g = gmtime(&t);
    char b[100];
    printf("%04d-%02d-%02d %02d:%02d:%02d thứ %d ngày %d\n", g->tm_year + 1900, g->tm_mon + 1, g->tm_mday, g->tm_hour, g->tm_min, g->tm_sec, g->tm_wday, g->tm_yday);
    strftime(b, sizeof b, "%Y/%m/%d %H:%M:%S %a %A %b %B %j %p %I %y %U %W %w %%", g);
    printf("%s\n", b);
    printf("%s", asctime(g));
    struct tm l = *localtime(&t);
    printf("mktime %d\n", mktime(&l) == t);
    printf("difftime %.1f\n", difftime(t + 90, t));
    CHECK(time(NULL) > 1700000000);
    CHECK(clock() != (clock_t)-1);
}

static void t_math(void) {
    int e; double ip;
    printf("%.6f %.6f %.6f %.6f\n", sin(1), cos(1), tan(1), atan2(1, -1));
    printf("%.6f %.6f %.6f %.6f\n", exp(1.5), log(10), log10(1000), pow(2, 0.5));
    printf("%.1f %.1f %.1f %.3f\n", floor(-1.5), ceil(-1.5), fmod(7.5, 2), hypot(3, 4));
    printf("%.4f", frexp(20, &e)); printf(" %d %.1f", e, ldexp(0.75, 4)); printf(" %.2f", modf(-3.25, &ip)); printf(" %.1f\n", ip);
    printf("%.4f %.4f %.4f\n", (double)sqrtf(2), (double)sinf(0.5f), (double)powf(2, 10));
    printf("%.4f %.4f %.4f\n", sinh(1), cosh(1), tanh(1));
    printf("%d %d\n", isnan(sqrt(-1)) != 0, isinf(log(0)) != 0);
}

static void on_term(int s) { printf("tín hiệu %s\n", s == SIGTERM ? "TERM" : "?"); }
static void bye1(void) { printf("atexit 1\n"); }
static void bye2(void) { printf("atexit 2\n"); }

static void t_memory(void) {
    char *p = malloc(10);
    strcpy(p, "012345678"); p = realloc(p, 100000);
    printf("%s ", p); free(p);
    int *z = calloc(1000, 4), sum = 0;
    for (int i = 0; i < 1000; i++) sum |= z[i];
    printf("%d %d\n", sum, ((uintptr_t)z & 15) == 0);
    free(z); free(NULL);
}

static int vjoin(char *o, const char *f, ...) { va_list a; va_start(a, f); int n = vsprintf(o, f, a); va_end(a); return n; }

#ifdef _WIN32
#define SAME(want, ...) do { char o_[256]; sprintf(o_, __VA_ARGS__); if (strcmp(o_, want)) { failed++; printf("SAI dòng %d: '%s' cần '%s'\n", __LINE__, o_, want); } } while (0)
static volatile LONG ran;
static unsigned __stdcall worker(void *p) { errno = 5; srand(1); ran = rand() + (int)(intptr_t)p; _endthreadex(33); return 0; }
static void t_windows(void) {
    // LCG của MSVC
    static const int want[] = { 41, 18467, 6334, 26500, 19169, 15724, 11478, 29358 };
    srand(1);
    for (int i = 0; i < 8; i++) CHECK(rand() == want[i]);
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wformat"
#pragma GCC diagnostic ignored "-Wformat-extra-args"
#ifdef _UCRT
    SAME("1.500000e+00 1e+20", "%e %g", 1.5, 1e20);
    SAME("0.10000000000000000555", "%.20f", 0.1);
    SAME("inf -nan(ind) INF", "%f %f %F", HUGE_VAL, -NAN, HUGE_VAL);
#else // msvcrt.dll: 17 chữ số có nghĩa, mũ ba chữ số
    SAME("1.500000e+000 1e+020", "%e %g", 1.5, 1e20);
    SAME("0.10000000000000001000", "%.20f", 0.1);
    SAME("1.#INF00 -1.#IND00", "%f %f", HUGE_VAL, -NAN);
#endif
    SAME("3 0.13", "%.0f %.2f", 2.5, 0.125);
    SAME("0000000000401234", "%p", (void *)0x401234);
    SAME("-1 4294967295 18446744073709551615", "%ld %I32u %I64u", -1L, ~0u, ~0ull);
    SAME("rong n", "%S %hs", L"rong", "n");
#pragma GCC diagnostic pop
    char b[64]; wchar_t w[64];
    memset(b, '#', sizeof b);
    CHECK(_snprintf(b, 4, "%s", "abcdef") == -1 && b[3] == 'd' && b[4] == '#');
    CHECK(_snprintf(b, 4, "%s", "abcd") == 4 && b[4] == '#');
    CHECK(_scprintf("%d%s", 123, "ab") == 5);
    CHECK(_snwprintf(w, 64, L"%s|%S|%d", L"rộng", "hep", 5) == 10 && !wcscmp(w, L"rộng|hep|5"));
    CHECK(!strcmp(_itoa(-255, b, 16), "ffffff01") && !strcmp(_i64toa(-5, b, 10), "-5") && !wcscmp(_itow(77, w, 8), L"115"));
    CHECK(!_stricmp("HeLLo", "hEllO") && _strnicmp("abX", "ABy", 3) < 0 && !_wcsicmp(L"ABC", L"abc"));
    strcpy(b, "Hello"); CHECK(!strcmp(_strrev(_strupr(b)), "OLLEH") && !strcmp(_strlwr(b), "olleh"));
    CHECK(strtol("99999999999", NULL, 10) == LONG_MAX && errno == ERANGE);
    // tệp văn bản: LF thành CRLF, Ctrl-Z là hết tệp
    FILE *f = fopen("vg_t.txt", "w"); fputs("a\nb\n", f); CHECK(ftell(f) == 6); fclose(f);
    f = fopen("vg_t.txt", "rb"); CHECK(fread(b, 1, 64, f) == 6 && !memcmp(b, "a\r\nb\r\n", 6)); fclose(f);
    f = fopen("vg_t.txt", "rt"); CHECK(fread(b, 1, 64, f) == 4 && !memcmp(b, "a\nb\n", 4)); fclose(f);
    f = fopen("vg_t.txt", "wb"); fwrite("x\r\ny\rz\x1aghost", 1, 12, f); fclose(f);
    f = fopen("vg_t.txt", "r"); CHECK(fread(b, 1, 64, f) == 5 && !memcmp(b, "x\ny\rz", 5) && feof(f)); fclose(f);
    int fd = _open("vg_t.txt", _O_CREAT | _O_TRUNC | _O_RDWR | _O_BINARY, _S_IREAD | _S_IWRITE);
    CHECK(fd >= 3 && _write(fd, "0123456789", 10) == 10 && _lseek(fd, 4, SEEK_SET) == 4 && _read(fd, b, 3) == 3 && !memcmp(b, "456", 3) && _tell(fd) == 7 && _filelength(fd) == 10);
    int fd2 = _dup(fd); CHECK(fd2 > fd && _lseek(fd2, 0, SEEK_CUR) == 7 && _close(fd2) == 0);
    HANDLE h = (HANDLE)_get_osfhandle(fd); DWORD size = GetFileSize(h, NULL); CHECK(size == 10);
    CHECK(_chsize(fd, 5) == 0 && _eof(fd) == 1 && _close(fd) == 0 && _close(fd) == -1 && errno == EBADF);
    struct _stat64 st; CHECK(_stat64("vg_t.txt", &st) == 0 && st.st_size == 5 && (st.st_mode & _S_IFREG) && st.st_mtime > 1700000000);
    CHECK(_access("vg_t.txt", 0) == 0 && _access("khong_co", 0) == -1 && errno == ENOENT);
    struct _finddata_t fd1; intptr_t fh = _findfirst("VG_*.txt", &fd1);
    CHECK(fh != -1 && !_stricmp(fd1.name, "vg_t.txt") && fd1.size == 5 && _findnext(fh, &fd1) == -1); if (fh != -1) _findclose(fh);
    CHECK(_unlink("vg_t.txt") == 0);
    CHECK(_mkdir("vg_d") == 0 && _mkdir("vg_d") == -1 && errno == EEXIST && _chdir("vg_d") == 0 && _chdir("..") == 0 && _rmdir("vg_d") == 0);
    char dr[4], dir[256], nm[256], ex[256];
    _splitpath("C:\\a\\b.tar.gz", dr, dir, nm, ex); CHECK(!strcmp(dr, "C:") && !strcmp(dir, "\\a\\") && !strcmp(nm, "b.tar") && !strcmp(ex, ".gz"));
    _makepath(b, "c", "x", "y", "z"); CHECK(!strcmp(b, "c:x\\y.z"));
    CHECK(_fullpath(b, "C:\\a\\..\\b", 64) && !strcmp(b, "C:\\b"));
    // môi trường
    CHECK(_putenv("VG_X=1 2") == 0 && !strcmp(getenv("vg_x"), "1 2") && GetEnvironmentVariableA("VG_X", b, 64) == 3 && _putenv("VG_X=") == 0 && !getenv("VG_X"));
    // luồng: errno và rand riêng từng luồng
    errno = 9; unsigned id = 0; uintptr_t t = _beginthreadex(NULL, 0, worker, (void *)100, 0, &id);
    CHECK(t && id && WaitForSingleObject((HANDLE)t, 5000) == WAIT_OBJECT_0);
    DWORD code = 0; GetExitCodeThread((HANDLE)t, &code); CloseHandle((HANDLE)t);
    CHECK(code == 33 && ran == 141 && errno == 9);
    // bộ nhớ căn lề
    void *al = _aligned_malloc(100, 256); CHECK(al && !((uintptr_t)al & 255)); al = _aligned_realloc(al, 1000, 256); CHECK(al && !((uintptr_t)al & 255)); _aligned_free(al);
    CHECK(_finite(1.0) && !_finite(HUGE_VAL) && _isnan(NAN) && _copysign(2.0, -1.0) == -2.0 && _fpclass(-0.0) == _FPCLASS_NZ);
    CHECK((_controlfp(0, 0) & _MCW_RC) == _RC_NEAR);
    CHECK(_getpid() == (int)GetCurrentProcessId());
    CHECK(!strcmp(setlocale(LC_ALL, NULL), "C") && localeconv()->decimal_point[0] == '.');
}
#endif

int main(void) {
    char b[64];
#ifdef _WIN32
    _setmode(_fileno(stdout), _O_BINARY); // để so được với bản Linux từng byte
#endif
    t_printf(); t_sort(); t_setjmp(); t_string(); t_wide(); t_scan(); t_file(); t_time(); t_math(); t_memory();
    printf("%d", vjoin(b, "%d %s %.1f %lld", 1, "hai", 3.0, 4ll)); printf(" %s\n", b);
    CHECK(signal(SIGTERM, on_term) == SIG_DFL);
    raise(SIGTERM);
#ifdef _WIN32
    t_windows();
#endif
    atexit(bye1); atexit(bye2);
    printf("sai: %d\n", failed);
    exit(failed ? 1 : 0);
}
