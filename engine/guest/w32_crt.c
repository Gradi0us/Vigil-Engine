// Chương trình 32 bit: printf, malloc, tệp, luồng, chuỗi, thời gian, qsort, 64 bit trên máy 32 bit. In ra cùng nội dung khi dựng cho Linux (-DLINUX) để so từng byte.
#include <math.h>
#include <setjmp.h>
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
static int cmp(const void *a, const void *b) { int x = *(const int *)a, y = *(const int *)b; return (x > y) - (x < y); }
static uint32_t rnd(void) { static uint32_t s = 12345; s = s * 1103515245u + 12345u; return s >> 8; }
static void vp(char *out, size_t n, const char *f, ...) { va_list a; va_start(a, f); vsnprintf(out, n, f, a); va_end(a); }
static jmp_buf jb;
static void deep(int n) { if (!n) longjmp(jb, 7); deep(n - 1); }
int main(int argc, char **argv) {
    printf("chao 32 bit: %d %u %x %c %s %5.2f %e %g\n", -5, 7u, 0xbeefu, 'x', "chuoi", 3.14159, 12345.678, 0.0001);
    printf("so tham so %d, cuoi: %s\n", argc, argc > 1 ? argv[argc - 1] : "-");
    long long big = 1; for (int i = 1; i <= 20; i++) big *= i;
    printf("%lld %llu %lld %llx\n", big, (unsigned long long)big * 7, big / 1234567891LL, big % 987654321LL);
    printf("%*d|%-*d|%.*f|%05d|%+d\n", 6, 42, 6, 42, 3, 2.718281828, 42, 42);
    char buf[200]; vp(buf, sizeof buf, "%s-%d-%lld-%.3f-%s", "a", 1, 5000000000LL, 1.5, "z"); puts(buf);
    int n = 1000, *v = malloc(n * sizeof *v); uint32_t h = 0;
    for (int i = 0; i < n; i++) v[i] = (int)(rnd() % 100000);
    qsort(v, n, sizeof *v, cmp);
    for (int i = 0; i < n; i++) h = h * 31 + (uint32_t)v[i];
    printf("qsort %u %d %d\n", h, v[0], v[n - 1]);
    int key = v[500], *hit = bsearch(&key, v, n, sizeof *v, cmp); printf("bsearch %d\n", hit && *hit == key);
    v = realloc(v, 100000 * sizeof *v); printf("realloc %d\n", v[999]); free(v);
    char **t = calloc(500, sizeof *t); size_t total = 0;
    for (int i = 0; i < 500; i++) { t[i] = malloc(1 + rnd() % 3000); sprintf(t[i], "%d", i); }
    for (int i = 0; i < 500; i += 2) free(t[i]);
    for (int i = 1; i < 500; i += 2) { total += strlen(t[i]); free(t[i]); }
    free(t); printf("malloc %u\n", (unsigned)total);
    FILE *f = fopen("w32_thu.txt", "wb");
    if (!f) { puts("khong mo duoc tep"); return 1; }
    for (int i = 0; i < 100; i++) fprintf(f, "dong %d %g\n", i, i / 8.0);
    fclose(f); f = fopen("w32_thu.txt", "rb"); fseek(f, 0, SEEK_END); printf("tep %ld byte\n", ftell(f)); rewind(f);
    int a, dem = 0; double d, tong = 0; while (fscanf(f, "dong %d %lf\n", &a, &d) == 2) { dem += a; tong += d; }
    fclose(f); printf("doc lai %d %.3f, xoa %d\n", dem, tong, remove("w32_thu.txt"));
    char *end; long l = strtol("  -1234xyz", &end, 10); printf("strtol %ld %s\n", l, end); d = strtod("2.5e3abc", &end); printf("strtod %g %s\n", d, end);
    printf("sscanf %d", sscanf("10 0x20 abc 1.5", "%d %x %s %lf", &a, (unsigned *)&key, buf, &d)); printf(" %d %d %s %g\n", a, key, buf, d);
    time_t when = 86400 * 365; struct tm *g = gmtime(&when); printf("gmtime %d-%d-%d\n", g->tm_year, g->tm_mon, g->tm_mday); strftime(buf, sizeof buf, "%Y/%m/%d %H:%M", g); puts(buf);
    printf("%.6f %.6f %.6f %.6f %.6f\n", sin(1.0), pow(2.0, 0.5), exp(1.0), floor(-2.5), fmod(10, 3)); 
    float fl = 0; for (int i = 1; i < 1000; i++) fl += 1.0f / (float)i; printf("%.3f\n", fl);
    int r = setjmp(jb); if (!r) deep(5); printf("longjmp %d\n", r);
    printf("ton tai bien moi truong: %d\n", getenv("PATH") != NULL);
    uint64_t x = 0x123456789abcdef0ull; printf("%llx %llx %d\n", (unsigned long long)(x << 13 | x >> 51), (unsigned long long)(x * x), (int)(x >> 60));
    fprintf(stdout, "het\n");
    return 42;
}
