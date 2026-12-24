// gcc -O2 -Wall -Wextra -pthread -Icore tests/test_nhip.c core/nhip.c -lm -o /tmp/test_nhip && /tmp/test_nhip
#include "nhip.h"
#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int bad;
#define CHECK(ok, ...) do { bool k_ = (ok); bad += !k_; printf(k_ ? "đạt   " : "HỎNG  "); printf(__VA_ARGS__); puts(""); } while (0)
static uint64_t seed = 88172645463325252ull;
static double uni(void) { seed ^= seed << 13; seed ^= seed >> 7; seed ^= seed << 17; return (seed >> 11) / 9007199254740992.0; }
static double nor(void) { return sqrt(-2 * log(uni() + 1e-300)) * cos(6.283185307179586 * uni()); }

// Hai người ghi và một người đọc cùng lúc: số đọc được phải là của đúng khung, không trộn hai khung.
static _Alignas(64) unsigned char page[sizeof(nhip_ledger)];
static _Atomic uint64_t current; static _Atomic int stop;
static void *reader(void *arg) {
    uint64_t *r = arg, v[NHIP_FIELDS];
    while (!stop) {
        uint64_t f = current;
        for (uint64_t k = f > 70 ? f - 70 : 0; k <= f; k++) {
            if (!nhip_read((void *)page, k, v)) { r[1]++; continue; }
            r[0]++;
            if (v[NHIP_BEGIN] != k * 1000 + 7) r[2]++;
        }
    }
    return NULL;
}
static void ledger(void) {
    memset(page, 0, sizeof(page));
    CHECK(!nhip_attach(page, sizeof(page)), "sổ: trang trống không gắn được");
    nhip_ledger *l = nhip_create(page, sizeof(page), 1000000000);
    CHECK(l && nhip_attach(page, sizeof(page)) == l && !nhip_attach(page, sizeof(page) - 1) && !nhip_create(page + 8, sizeof(page), 1), "sổ: tạo, gắn, từ chối cỡ và căn sai");
    uint64_t v[NHIP_FIELDS];
    nhip_open(l, 5, 100); nhip_add(l, 5, NHIP_GPU_BUSY, 30); nhip_add(l, 5, NHIP_GPU_BUSY, 4); nhip_mark(l, 5, NHIP_END, 200);
    nhip_add(l, 4, NHIP_GPU_BUSY, 99); nhip_add(l, 5 + NHIP_FRAMES, NHIP_GPU_BUSY, 99);
    CHECK(nhip_read(l, 5, v) && v[NHIP_GPU_BUSY] == 34 && v[NHIP_END] == 200 && !nhip_read(l, 4, v) && !nhip_read(l, 5 + NHIP_FRAMES, v), "sổ: cộng dồn đúng khung, bỏ qua khung khác");
    uint64_t r[3] = {0}; pthread_t t; stop = 0; current = 0; pthread_create(&t, NULL, reader, r);
    for (uint64_t f = 0; f < 3000000; f++) { nhip_open(l, f, f * 1000 + 7); nhip_add(l, f, NHIP_GPU_BUSY, 1); current = f; }
    stop = 1; pthread_join(t, NULL);
    CHECK(r[2] == 0 && r[0] > 1000, "sổ: %llu lần đọc trong lúc ghi, %llu lần bỏ vì ô đổi khung, %llu lần lẫn khung", (unsigned long long)r[0], (unsigned long long)r[1], (unsigned long long)r[2]);
}

// Khung giả lập: nền 39,4 ms, lệch 10%, cảnh trôi chậm, thỉnh thoảng giật. Công tắc nhân thời gian với `effect`.
typedef struct { double drift; } scene;
static double frame(scene *s, double effect) {
    s->drift = .995 * s->drift + .004 * nor();
    double ms = 39.4 * (1 + s->drift) * exp(.10 * nor() - .005) * effect;
    return uni() < .004 ? ms * (2 + 4 * uni()) : ms;
}
static nt_verdict trial(double effect, int *frames) {
    nt_conductor c; nt_init(&c, 1, nt_defaults()); scene s = {.02 * nor()}; uint32_t k = 0; int n = 0;
    while (!nt_done(&c)) { k = nt_frame(&c, frame(&s, k & 1 ? effect : 1)); n++; }
    *frames += n; return c.verdict[0];
}
static void conductor(void) {
    const struct { double e; const char *n; } T[] = {{1, "không đổi gì"}, {.99, "nhanh hơn 1%"}, {.97, "nhanh hơn 3%"}, {.95, "nhanh hơn 5%"}, {1.02, "chậm hơn 2%"}, {1.3, "chậm hơn 30%"}};
    double kept[6], len[6];
    for (int i = 0; i < 6; i++) {
        int on = 0, f = 0; for (int k = 0; k < 1500; k++) on += trial(T[i].e, &f) == NT_ON;
        kept[i] = on / 15.; len[i] = f / 1500.;
        printf("      công tắc %-14s giữ lại %5.1f%% số lần, mất trung bình %4.0f khung (%.0f giây ở 25 FPS)\n", T[i].n, kept[i], len[i], len[i] / 25);
    }
    CHECK(kept[0] < 1.5, "nhạc trưởng: công tắc vô dụng bị giữ nhầm dưới 1,5%%");
    CHECK(kept[4] < .3 && kept[5] == 0, "nhạc trưởng: không giữ công tắc làm chậm");
    CHECK(kept[2] > 85 && kept[3] > 98, "nhạc trưởng: nhận ra mức lợi 3%% và 5%%");
    CHECK(len[5] < 3 * nt_defaults().block, "nhạc trưởng: công tắc hại nặng bị tắt trong hai đoạn");
}
static void pacer(void) {
    nhip_pacer p; nhip_pace_init(&p, 38, 12); double t = 0, last = 0, lastr = 0, a = 0, b = 0, a2 = 0, b2 = 0, hold = 0; int n = 20000, late = 0; double drift = 0;
    for (int i = -500; i < n; i++) {
        drift = .99 * drift + .005 * nor(); t += 37 * (1 + drift) * exp(.10 * nor());
        double at = nhip_pace(&p, t); if (at < t - 1e-9) late++;
        if (i >= 0) { double x = t - lastr, y = at - last; a += x; a2 += x * x; b += y; b2 += y * y; hold += at - t; }
        last = at; lastr = t;
    }
    double sa = sqrt(a2 / n - a / n * a / n), sb = sqrt(b2 / n - b / n * b / n);
    printf("      khoảng cách giữa hai ảnh: lệch chuẩn %.2f ms còn %.2f ms, FPS %.2f so với %.2f, giữ ảnh trung bình %.1f ms\n", sa, sb, 1000 * n / a, 1000 * n / b, hold / n);
    CHECK(!late && sb < .75 * sa && fabs(a / b - 1) < .003, "nhịp trình: đều hơn ít nhất 25%%, không mất FPS, không đưa ảnh chưa vẽ xong");
}
int main(void) { ledger(); conductor(); pacer(); puts(bad ? "CÓ PHÉP KIỂM HỎNG" : "Tất cả đạt"); return bad != 0; }
