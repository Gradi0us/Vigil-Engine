// Vài kiểu tính toán nặng, in kết quả để so với bản dịch thẳng cho Linux.
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

static double seconds(void) { return (double)clock() / CLOCKS_PER_SEC; }
static uint32_t crc(const uint8_t *p, size_t n) {
    uint32_t c = ~0u;
    while (n--) { c ^= *p++; for (int k = 0; k < 8; k++) c = c >> 1 ^ (0xedb88320u & -(c & 1)); }
    return ~c;
}
static int fib(int n) { return n < 2 ? n : fib(n - 1) + fib(n - 2); }
static uint32_t sieve(int n) {
    uint8_t *a = calloc(1, (size_t)n + 1); uint32_t c = 0;
    for (int i = 2; i <= n; i++) if (!a[i]) { c++; for (int64_t j = (int64_t)i * i; j <= n; j += i) a[j] = 1; }
    free(a);
    return c;
}
static double matrix(int n) {
    float *a = malloc(3 * sizeof(float) * n * n), *b = a + n * n, *c = b + n * n; double s = 0;
    for (int i = 0; i < n * n; i++) { a[i] = (float)(i % 17) * 0.25f; b[i] = (float)(i % 13) - 6; c[i] = 0; }
    for (int i = 0; i < n; i++) for (int k = 0; k < n; k++) { float v = a[i * n + k]; for (int j = 0; j < n; j++) c[i * n + j] += v * b[k * n + j]; }
    for (int i = 0; i < n * n; i++) s += c[i];
    free(a);
    return s;
}
static double bodies(int steps) {
    double p[5][3], v[5][3], m[5];
    for (int i = 0; i < 5; i++) { m[i] = 1 + i; for (int k = 0; k < 3; k++) { p[i][k] = sin(i * 3 + k) * 10; v[i][k] = cos(i + k * 2); } }
    for (int s = 0; s < steps; s++) {
        for (int i = 0; i < 5; i++) for (int j = i + 1; j < 5; j++) {
            double d[3], r = 0.01;
            for (int k = 0; k < 3; k++) { d[k] = p[i][k] - p[j][k]; r += d[k] * d[k]; }
            double f = 0.001 / (r * sqrt(r));
            for (int k = 0; k < 3; k++) { v[i][k] -= d[k] * m[j] * f; v[j][k] += d[k] * m[i] * f; }
        }
        for (int i = 0; i < 5; i++) for (int k = 0; k < 3; k++) p[i][k] += v[i][k] * 0.001;
    }
    double e = 0;
    for (int i = 0; i < 5; i++) for (int k = 0; k < 3; k++) e += v[i][k] * v[i][k] * m[i];
    return e;
}
static int by_value(const void *a, const void *b) { uint32_t x = *(const uint32_t *)a, y = *(const uint32_t *)b; return x < y ? -1 : x > y; }
static uint64_t mixing(int n) {
    uint64_t s[4] = { 1, 2, 3, 4 };
    for (int i = 0; i < n; i++) { uint64_t r = (s[1] * 5 << 7 | s[1] * 5 >> 57) * 9, t = s[1] << 17; s[2] ^= s[0]; s[3] ^= s[1]; s[1] ^= s[2]; s[0] ^= s[3]; s[2] ^= t; s[3] = s[3] << 45 | s[3] >> 19; s[0] += r / (1 + (uint32_t)i) + r % 1000003; }
    return s[0] ^ s[1] ^ s[2] ^ s[3];
}

int main(int argc, char **argv) {
    int scale = argc > 1 ? atoi(argv[1]) : 1;
    double t0 = seconds(), t;
#define RUN(name, fmt, expr) do { t = seconds(); printf("%-8s " fmt "\n", name, expr); fprintf(stderr, "%-8s %.3f s\n", name, seconds() - t); } while (0)
    uint8_t *buf = malloc(1 << 20);
    for (int i = 0; i < 1 << 20; i++) buf[i] = (uint8_t)(i * 7 ^ i >> 5);
    RUN("crc", "%08x", crc(buf, (1u << 20) * (scale > 1 ? 1 : 1)));
    RUN("fib", "%d", fib(27 + 2 * scale));
    RUN("sieve", "%u", sieve(1000000 * scale));
    RUN("matrix", "%.3f", matrix(128 * scale));
    RUN("bodies", "%.12f", bodies(100000 * scale));
    RUN("mixing", "%016llx", (unsigned long long)mixing(2000000 * scale));
    uint32_t *a = malloc(4 * 200000), x = 12345, h = 0;
    for (int i = 0; i < 200000; i++) { x = x * 1664525 + 1013904223; a[i] = x; }
    t = seconds();
    qsort(a, 200000, 4, by_value);
    for (int i = 0; i < 200000; i++) h = h * 31 + a[i];
    printf("qsort    %08x\n", h); fprintf(stderr, "qsort    %.3f s\n", seconds() - t);
    char s[64]; int len = 0;
    for (int i = 0; i < 20000; i++) len += sprintf(s, "%d %.6f %s %x", i, i / 7.0, "vigil", i * 3);
    printf("sprintf  %d %s\n", len, s);
    fprintf(stderr, "tong     %.3f s\n", seconds() - t0);
    return 0;
}
