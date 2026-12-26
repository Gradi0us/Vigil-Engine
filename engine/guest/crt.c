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
#include <search.h>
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
    printf("%d %d %d\n", (int)wcslen(w), wcscmp(w, L"rộng") > 0, wcschr(w, L'-') == w + 4);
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
// Tên mà tiêu đề của mingw không khai: lấy thẳng địa chỉ trong DLL
#define DLLFN(dll, ret, name, ...) ret (*name)(__VA_ARGS__) = (ret (*)(__VA_ARGS__))(void *)GetProcAddress(dll, #name); CHECK(name != NULL)
typedef struct { double re, im; } Zd;
typedef struct { float re, im; } Zf;
typedef struct Exc { void **vt; const char *what; int dofree; } Exc;
static int near_(double a, double b) { return fabs(a - b) <= 1e-12 * (1 + fabs(b)); }
static int by_ctx(void *ctx, const void *a, const void *b) { ++*(int *)ctx; return by_int(b, a); }
typedef struct { int key; char pad[9]; } Odd; // cỡ lẻ, để thử đổi chỗ từng byte
static int by_odd(const void *a, const void *b) { return by_int(a, b); }

static void t_sort_more(HMODULE m) {
    DLLFN(m, void, qsort_s, void *, size_t, size_t, int (*)(void *, const void *, const void *), void *);
    DLLFN(m, void *, bsearch_s, const void *, const void *, size_t, size_t, int (*)(void *, const void *, const void *), void *);
    enum { N = 5000 };
    static int v[N]; static Odd o[N]; unsigned s = 1; int calls_ = 0;
    // các dạng đầu vào hay làm quicksort chậm: đã xếp, xếp ngược, ít giá trị, hình chuông, đỉnh ở giữa
    for (int kind = 0; kind < 6; kind++) {
        unsigned sum = 0, sum2 = 0;
        for (int i = 0; i < N; i++) {
            s = s * 1103515245u + 12345u;
            v[i] = kind == 0 ? (int)(s >> 8) : kind == 1 ? i : kind == 2 ? N - i : kind == 3 ? (int)(s >> 16 & 3) : kind == 4 ? (i < N / 2 ? i : N - i) : (i & 1 ? i : -i);
            sum += (unsigned)v[i] * 2654435761u; o[i].key = v[i]; memset(o[i].pad, v[i], sizeof o[i].pad);
        }
        calls_ = 0;
        qsort_s(v, N, sizeof *v, by_ctx, &calls_);
        CHECK(calls_ < N * 18);
        for (int i = 0; i < N; i++) { if (i && v[i - 1] < v[i]) { CHECK(!"qsort_s sai thứ tự"); break; } sum2 += (unsigned)v[i] * 2654435761u; }
        CHECK(sum == sum2);
        qsort(o, N, sizeof *o, by_odd);
        for (int i = 0; i < N; i++) if ((i && o[i - 1].key > o[i].key) || o[i].pad[0] != (char)o[i].key || o[i].pad[8] != (char)o[i].key) { CHECK(!"qsort cỡ lẻ sai"); break; }
        int key = v[77], *hit = bsearch_s(&key, v, N, sizeof *v, by_ctx, &calls_);
        CHECK(hit && *hit == key);
    }
    qsort(v, 0, 4, by_int); qsort(v, 1, 4, by_int);
    unsigned n = 3; int list[8] = { 5, 7, 9 }, k7 = 7, k8 = 8;
    CHECK(_lfind(&k7, list, &n, 4, by_int) == list + 1 && !_lfind(&k8, list, &n, 4, by_int) && _lsearch(&k8, list, &n, 4, by_int) == list + 3 && n == 4 && list[3] == 8);
}

static void t_dll_only(void) {
    HMODULE m = GetModuleHandleA("msvcrt.dll"), u = LoadLibraryA("ucrtbase.dll"), vc = LoadLibraryA("vcruntime140.dll");
    if (!m) m = LoadLibraryA("msvcrt.dll");
    CHECK(m && u && vc);
    t_sort_more(m);
    // lớp exception của msvcrt cũ
    Exc e, d; const char *text = "lỗi thử";
    Exc *(*make)(Exc *, const char *const *) = (void *)GetProcAddress(m, "??0exception@@QEAA@AEBQEBD@Z");
    Exc *(*copy)(Exc *, const Exc *) = (void *)GetProcAddress(m, "??0exception@@QEAA@AEBV0@@Z");
    Exc *(*cast)(Exc *, const char *) = (void *)GetProcAddress(m, "??0bad_cast@@QEAA@PEBD@Z");
    const char *(*what)(const Exc *) = (void *)GetProcAddress(m, "?what@exception@@UEBAPEBDXZ");
    void (*done)(Exc *) = (void *)GetProcAddress(m, "??1exception@@UEAA@XZ");
    void **vt = (void **)GetProcAddress(m, "??_7exception@@6B@");
    CHECK(make && copy && cast && what && done && vt);
    make(&e, &text); CHECK(e.vt == vt && e.what != text && !strcmp(what(&e), text));
    copy(&d, &e); CHECK(d.what != e.what && !strcmp(((const char *(*)(const Exc *))d.vt[1])(&d), text)); done(&e); done(&d);
    Exc *heap = cast(((void *(*)(size_t))(void *)GetProcAddress(m, "??2@YAPEAX_K@Z"))(sizeof *heap), "sai kiểu");
    CHECK(heap->vt != vt && !strcmp(what(heap), "sai kiểu")); ((void *(*)(Exc *, unsigned))heap->vt[0])(heap, 1);
    // số phức: 16 byte qua con trỏ, 8 byte trong thanh ghi
    DLLFN(u, Zd, csqrt, Zd); DLLFN(u, Zd, cexp, Zd); DLLFN(u, Zd, cpow, Zd, Zd); DLLFN(u, double, cabs, Zd); DLLFN(u, Zd, _Cbuild, double, double); DLLFN(u, Zd, _Cmulcc, Zd, Zd); DLLFN(u, Zd, _Cmulcr, Zd, double);
    DLLFN(u, float, cabsf, Zf); DLLFN(u, unsigned long long, csqrtf, Zf); DLLFN(u, unsigned long long, _FCbuild, float, float); DLLFN(u, double, norm, Zd);
    Zd z = csqrt((Zd){ -3, 4 }); CHECK(near_(z.re, 1) && near_(z.im, 2));
    z = cexp((Zd){ 0, 3.14159265358979323846 }); CHECK(near_(z.re, -1) && near_(z.im, 0));
    z = cpow((Zd){ 0, 1 }, (Zd){ 2, 0 }); CHECK(near_(z.re, -1) && near_(z.im, 0));
    z = _Cbuild(1.5, -2); CHECK(z.re == 1.5 && z.im == -2);
    z = _Cmulcc((Zd){ 1, 2 }, (Zd){ 3, 4 }); CHECK(z.re == -5 && z.im == 10);
    z = _Cmulcr((Zd){ 1, 2 }, 3); CHECK(z.re == 3 && z.im == 6);
    CHECK(cabs((Zd){ 3, 4 }) == 5 && cabsf((Zf){ 6, 8 }) == 10 && norm((Zd){ 3, 4 }) == 25);
    unsigned long long bits = csqrtf((Zf){ -4, 0 }); Zf zf; memcpy(&zf, &bits, 8); CHECK(zf.re == 0 && zf.im == 2);
    bits = _FCbuild(1, 2); memcpy(&zf, &bits, 8); CHECK(zf.re == 1 && zf.im == 2);
    // lỗi của hàm toán: errno và dấu của NaN
    DLLFN(u, double, acos, double); DLLFN(u, double, log, double); DLLFN(u, double, pow, double, double); DLLFN(u, float, sqrtf, float); DLLFN(u, double, ldexp, double, int);
    double bad = acos(2); memcpy(&bits, &bad, 8); float badf = sqrtf(-1); unsigned bitf; memcpy(&bitf, &badf, 4); int *(*err)(void) = (void *)GetProcAddress(u, "_errno");
    CHECK(bits == 0xfff8000000000000ull && *err() == EDOM && bitf == 0xffc00000u);
    *err() = 0; CHECK(log(0) == -HUGE_VAL && *err() == ERANGE); *err() = 0; CHECK(pow(10, 400) == HUGE_VAL && *err() == ERANGE); *err() = 0; CHECK(ldexp(1, -2000) == 0 && *err() == ERANGE);
    *err() = 0; CHECK(pow(2, 10) == 1024 && isnan(log(NAN)) && *err() == 0);
    // hàm nội bộ mà msvcp140 gọi
    DLLFN(u, short, _dexp, double *, double, long); DLLFN(u, double, _dsin, double, unsigned); DLLFN(u, double, _dpoly, double, const double *, int); DLLFN(u, short, _dunscale, short *, double *); DLLFN(u, short, _d_int, double *, short);
    double x = 1; CHECK(_dexp(&x, 2, 3) == -1 && near_(x, 16 * 2.718281828459045)); CHECK(near_(_dsin(0.5, 1), cos(0.5)) && near_(_dsin(0.5, 2), -sin(0.5)));
    static const double poly[] = { 2, 3, 4 }; CHECK(_dpoly(10, poly, 2) == 234);
    short ex = 0; x = 40; CHECK(_dunscale(&ex, &x) == -1 && x == 0.625 && ex == 6); x = 2.75; CHECK(_d_int(&x, 1) == -1 && x == 2.5 && _d_int(&x, 1) == 0);
    // hàm chuyển sang kernel32, và họ _l
    struct { unsigned total, avail, sectors, bytes; } df; char b[64];
    DLLFN(m, unsigned, _getdiskfree, unsigned, void *); CHECK(_getdiskfree(0, &df) == 0 && df.total >= df.avail && df.bytes >= 512);
    DLLFN(m, int, __crtLCMapStringA, unsigned, unsigned, const char *, int, char *, int, unsigned, int); CHECK(__crtLCMapStringA(0x409, 0x200, "abc", -1, b, 64, 0, 0) == 4 && !strcmp(b, "ABC"));
    DLLFN(m, unsigned char *, _mbschr_l, const unsigned char *, unsigned, void *); CHECK(!strcmp((char *)_mbschr_l((const unsigned char *)"a=b", '=', NULL), "=b"));
    DLLFN(m, int, _snprintf_c_l, char *, size_t, const char *, void *, ...); CHECK(_snprintf_c_l(b, 4, "%d", NULL, 123456) == -1 && !strcmp(b, "123"));
    DLLFN(m, int, _snscanf_l, const char *, size_t, const char *, void *, ...); int got = 0; CHECK(_snscanf_l("12345", 3, "%d", NULL, &got) == 1 && got == 123);
    DLLFN(vc, void *, __RTDynamicCast, void *, long, void *, void *, int); CHECK(!__RTDynamicCast(NULL, 0, NULL, NULL, 0));
}

// Chương trình con: chính tệp này, gọi lại với tham số
static void t_child(const char *self_) {
    char line[600], b[64] = "";
    SetLastError(0);
    intptr_t r = _spawnl(_P_WAIT, self_, "con", "thoat", "7", NULL);
    if (r == -1 && GetLastError() == ERROR_NOT_SUPPORTED) return; // engine chưa có CreateProcess
    CHECK(r == 7);
    CHECK(_spawnl(_P_WAIT, "khong_co_tep_nay.exe", "x", NULL) == -1 && errno == ENOENT);
    const char *env[] = { "VG_CON=xin chào", NULL }, *args[] = { "con", "bien", NULL };
    CHECK(_spawnve(_P_WAIT, self_, args, env) == 3);
    intptr_t p = _spawnv(_P_NOWAIT, self_, (const char *const[]){ "con", "thoat", "9", NULL }); int code = 0;
    CHECK(p != -1 && _cwait(&code, p, 0) == p && code == 9);
    sprintf(line, "\"%s\" noi", self_);
    FILE *f = _popen(line, "r"); CHECK(f != NULL);
    if (f) { CHECK(fgets(b, sizeof b, f) && !strcmp(b, "tiếng của con\n") && !fgets(b, sizeof b, f)); CHECK(_pclose(f) == 5); }
    sprintf(line, "\"%s\" nghe", self_);
    f = _popen(line, "w"); if (f) { fputs("42\n", f); CHECK(_pclose(f) == 42); }
}
static int child(int argc, char **argv) {
    if (argc > 2 && !strcmp(argv[1], "thoat")) return atoi(argv[2]);
    if (!strcmp(argv[1], "bien")) return getenv("VG_CON") && !strcmp(getenv("VG_CON"), "xin chào") ? 3 : 1;
    if (!strcmp(argv[1], "noi")) { printf("tiếng của con\n"); return 5; }
    if (!strcmp(argv[1], "nghe")) { int v = 0; return scanf("%d", &v) == 1 ? v : 1; }
    return 100;
}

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
    {
        HMODULE lib = GetModuleHandleA("msvcrt.dll");
        DLLFN(lib, unsigned, ___lc_codepage_func, void);
        DLLFN(lib, int, ___mb_cur_max_func, void);
        DLLFN(lib, wchar_t **, ___lc_locale_name_func, void);
        DLLFN(lib, unsigned *, ___lc_handle_func, void);
        DLLFN(lib, size_t, _mbclen, const unsigned char *);
        const char *jp[] = { "Japanese", "Japanese_Japan.932", "ja-JP", ".932" };
        const char *expected[] = { "Japanese_Japan.932", "Japanese_Japan.932", "ja-JP", "English_United States.932" };
        char bytes[8]; wchar_t wide[4];
        for (int i = 0; i < 4; i++) {
            const char *name = setlocale(LC_ALL, jp[i]);
            CHECK(name && !strcmp(name, expected[i]));
            CHECK(___lc_codepage_func() == 932 && ___mb_cur_max_func() == 2);
            CHECK(___lc_handle_func()[LC_CTYPE] == (i == 3 ? 0x409u : 0x411u));
            wchar_t *tag = ___lc_locale_name_func()[LC_CTYPE];
            CHECK(tag && !wcscmp(tag, i == 3 ? L"en-US" : L"ja-JP"));
            CHECK(_mbclen((const unsigned char *)"\x82\xa0") == 2);
            CHECK(mbstowcs(wide, "\x82\xa0", 4) == 1 && wide[0] == 0x3042 && !wide[1]);
            CHECK(wcstombs(bytes, L"\x3042", 8) == 2 && !strcmp(bytes, "\x82\xa0"));
            CHECK(mbtowc(wide, "\x82\xa0", 1) == -1 && mbtowc(wide, "\x82\xa0", 2) == 2 && wide[0] == 0x3042);
            CHECK(wctomb(bytes, 0x3042) == 2 && !memcmp(bytes, "\x82\xa0", 2));
            CHECK(!strcmp(localeconv()->thousands_sep, ",") && localeconv()->grouping[0] == 3);
        }
        CHECK(setlocale(LC_ALL, "ja-JP.UTF-8") && ___lc_codepage_func() == 65001 && ___mb_cur_max_func() == 4);
        CHECK(mbtowc(wide, "\xe3\x81\x82", 3) == 3 && wide[0] == 0x3042);
        CHECK(setlocale(LC_ALL, ".1252") && ___lc_codepage_func() == 1252 && ___mb_cur_max_func() == 1);
        CHECK(!setlocale(LC_ALL, "Fake_Fake.932") && !setlocale(LC_ALL, ".99999"));
        CHECK(mbtowc(wide, "\x80", 1) == 1 && wide[0] == 0x20ac && wctomb(bytes, 0x20ac) == 1 && (unsigned char)bytes[0] == 128);
        CHECK(setlocale(LC_NUMERIC, "de-DE") && !strcmp(localeconv()->decimal_point, ",") && ___lc_codepage_func() == 1252);
        CHECK(setlocale(LC_ALL, "") && ___lc_codepage_func() == 65001);
        CHECK(setlocale(LC_ALL, "C") && !___lc_codepage_func() && !___lc_locale_name_func()[LC_CTYPE]);
    }
}
#endif

#ifdef _WIN32
static int msvc_seen; static int msvc_step(void) { msvc_seen++; return 0; }
// Visual C++ 2010-2013: DLL tự giữ bảng hàm dọn dẹp, cấp bằng malloc của nó rồi để __dllonexit nới; msvcp của các bản đó có tên _Winerror_map riêng
static void t_msvc_cu(void) {
    static const char *const names[] = { "120", "110", "100" };
    for (int k = 0; k < 3; k++) {
        char d[32]; snprintf(d, sizeof d, "msvcr%s.dll", names[k]); HMODULE r = LoadLibraryA(d); snprintf(d, sizeof d, "msvcp%s.dll", names[k]); HMODULE p = LoadLibraryA(d); CHECK(r && p); if (!r || !p) continue;
        void *(*alloc)(size_t, size_t) = (void *)GetProcAddress(r, "_calloc_crt"); void (*drop)(void *) = (void *)GetProcAddress(r, "free");
        typedef int (*Fn)(void); Fn (*add)(Fn, Fn **, Fn **) = (void *)GetProcAddress(r, "__dllonexit"); CHECK(alloc && drop && add); if (!alloc || !drop || !add) continue;
        Fn *first = alloc(32, sizeof(Fn)), *last = first; int bad = 0;
        for (int i = 0; i < 300; i++) bad += add(msvc_step, &first, &last) != msvc_step;
        CHECK(!bad && last - first == 300); msvc_seen = 0; while (last > first) (*--last)(); CHECK(msvc_seen == 300); drop(first);
        const char *(*text)(int) = (void *)GetProcAddress(p, "?_Winerror_map@std@@YAPEBDH@Z"); CHECK(text && !strcmp(text(ERROR_ACCESS_DENIED), "permission denied") && !strcmp(text(123456), "unknown error"));
    }
}
#endif

int main(int argc, char **argv) {
    char b[64];
    (void)argc; (void)argv;
#ifdef _WIN32
    _setmode(_fileno(stdout), _O_BINARY); // để so được với bản Linux từng byte
    if (argc > 1) return child(argc, argv);
#endif
    t_printf(); t_sort(); t_setjmp(); t_string(); t_wide(); t_scan(); t_file(); t_time(); t_math(); t_memory();
    printf("%d", vjoin(b, "%d %s %.1f %lld", 1, "hai", 3.0, 4ll)); printf(" %s\n", b);
    CHECK(signal(SIGTERM, on_term) == SIG_DFL);
    raise(SIGTERM);
#ifdef _WIN32
    t_windows(); t_child(argv[0]);
    t_dll_only(); t_msvc_cu();
#endif
    atexit(bye1); atexit(bye2);
    printf("sai: %d\n", failed);
    exit(failed ? 1 : 0);
}
