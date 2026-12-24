#include <stdio.h>
#include <stdlib.h>
#include <string.h>
typedef struct { int a; double b; char c[13]; } S;
static int cmp(const void *a, const void *b) { return *(const int *)a - *(const int *)b; }
static S f(S s, float x, ...) { s.a++; s.b *= x; strcat(s.c, "!"); return s; }
int main(int argc, char **argv) {
    int v[1000]; unsigned long long h = 14695981039346656037ull; S s = { 1, 2.5, "tcc" };
    for (int i = 0; i < 1000; i++) v[i] = i * 7919 % 1009;
    qsort(v, 1000, sizeof *v, cmp);
    for (int i = 0; i < 1000; i++) h = (h ^ (unsigned)v[i]) * 1099511628211ull;
    s = f(s, 1.5f, 7);
    printf("%016llx %d %g %s %d %s\n", h, s.a, s.b, s.c, argc, strrchr(argv[0], '\\') ? "co duong dan" : "khong");
    printf("%.3f %5d|%-5s|%lld %x\n", 3.14159, 42, "ab", 1ll << 40, 0xbeef);
    return 0;
}
