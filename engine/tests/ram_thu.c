// Đo mem.khe, mem.nguoi và kéo trước trên một chương trình giả có nhịp khung (bo_nho.c, dieu_phoi.c, toi_uu.c, ../core/nhip.c thật).
//   gcc -std=gnu11 -O2 -I. -I../core -o /tmp/ram_thu tests/ram_thu.c bo_nho.c dieu_phoi.c toi_uu.c ../core/nhip.c -lm -lpthread
//   ram_thu khe [giây] [MB dọn mỗi lượt]   dọn liên tục trong lúc vẽ khung: khung chậm nhất, số khung quá 16,7 ms
//   ram_thu ve [MB] [lượt]                 rời màn chơi rồi quay lại khi RAM đã trống: chỗ kéo trước có ích
//   ram_thu canh [MB]                      hai cảnh thay nhau, chạy trong nhóm có giới hạn RAM: lỗi trang lớn, giờ CPU, thời gian đổi cảnh
#define _GNU_SOURCE
#include "toi_uu.h"
#include "bo_nho.h"
#include <math.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <time.h>
#include <unistd.h>
char vg_root[1024]; bool wow_on;
static i64 ns(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000000000ll + t.tv_nsec; }
static void until(i64 t) { struct timespec d = { t / 1000000000, t % 1000000000 }; clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &d, NULL); }
static u64 rnd(u64 *s) { *s ^= *s << 13; *s ^= *s >> 7; return *s ^= *s << 17; }
static int cmp(const void *a, const void *b) { double x = *(double *)a, y = *(double *)b; return (x > y) - (x < y); }
static double cpu_ms(void) { struct rusage r; getrusage(RUSAGE_SELF, &r); return (double)(r.ru_utime.tv_sec + r.ru_stime.tv_sec) * 1e3 + (double)(r.ru_utime.tv_usec + r.ru_stime.tv_usec) / 1e3; }
static void faults(u64 *mi, u64 *ma) { struct rusage r; getrusage(RUSAGE_SELF, &r); *mi = (u64)r.ru_minflt; *ma = (u64)r.ru_majflt; }

// ---- khe ----
enum { PG = 4096 };
static u8 *junk; static u64 junk_n; static _Atomic bool stop; static _Atomic u64 busy_n;
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static _Atomic int arm; // 0 không dọn, 1 dọn tự do, 2 dọn trong khe
static _Atomic u64 done_by[3];
static u64 clean(int level) { // hàm dọn điển hình: khóa chung ngắn, trả trang từng 256 KB, chạy mãi: trường hợp xấu nhất
    (void)level; u64 got = 0;
    while (!stop) for (u64 o = 0; o + (256 << 10) <= junk_n && !stop; o += 256 << 10) {
        if (!arm) { ram_yield(); while (!arm && !stop) usleep(500); }
        ram_yield(); pthread_mutex_lock(&mu); madvise(junk + o, 256 << 10, MADV_DONTNEED); pthread_mutex_unlock(&mu); got += 256 << 10; done_by[arm] += 256 << 10;
    }
    return got;
}
static void *refill(void *x) { (void)x; while (!stop) { for (u64 o = 0; o < junk_n && !stop; o += PG) { junk[o] = 1; if (o % (1 << 20) == 0) usleep(100); } } return NULL; } // luồng phụ cứ làm đầy lại
static double work(u8 *m, u64 n, u64 *seed, double ms) { // dựng hình: đụng bộ nhớ rải rác, cấp trang mới, lấy khóa chung
    static u8 *fresh; if (!fresh) fresh = mmap(NULL, 4 << 20, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    i64 a = ns(), end = a + (i64)(ms * 1e6 * .5); u64 k = 0;
    for (int i = 0; i < (int)(ms * 40000); i++) k += m[rnd(seed) % n]++;
    for (int i = 0; i < 300; i++) fresh[(u64)i * PG] = (u8)k;
    madvise(fresh, 4 << 20, MADV_DONTNEED);
    for (int i = 0; i < 64; i++) { pthread_mutex_lock(&mu); busy_n++; pthread_mutex_unlock(&mu); }
    while (ns() < end) __asm__ volatile("" ::: "memory");
    return (double)(ns() - a) / 1e6;
}
static void do_khe(double secs, u64 mb, double cpu) {
    junk_n = mb << 20; junk = mmap(NULL, junk_n, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    u64 n = 64 << 20, seed = 88172645463325252ull; u8 *m = mmap(NULL, n, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0); memset(m, 1, n);
    if (mb) ram_tidy(clean);
    pthread_t t; if (mb) pthread_create(&t, NULL, refill, NULL);
    ram_start();
    enum { MAX = 20000, BLOCK = 60, SKIP = 6 }; static double w[3][MAX], f[3][MAX]; int n_[3] = { 0 }, over[3] = { 0 }; i64 period = 16666667, next = ns() + period, begun = ns(), last = begun;
    for (int k = 0; ns() - begun < (i64)(secs * 1e9) && k < MAX; k++) { // ba cách xen nhau trong một lần chạy, để nhiễu của máy chia đều
        if (k % BLOCK == 0) { int a = mb ? k / BLOCK % 3 : 0; atomic_store(&vg_opt[OPT_MEM_FRAME], a == 2); arm = a; }
        double ms = work(m, n, &seed, cpu);
        frame_submit(); i64 a = ns(); if (a < next) until(next); else next = a; // vsync
        frame_wait_gpu((u64)(ns() - a)); frame_present();
        i64 now = ns(); double t = (double)(now - last) / 1e6; last = now; next += period;
        if (k % BLOCK >= SKIP) { int g = arm; w[g][n_[g]] = ms; over[g] += t > 16.7 + .35; f[g][n_[g]++] = t; }
    }
    stop = true; arm = 1; if (mb) pthread_join(t, NULL);
    static const char *const name[3] = { "không dọn", "dọn tự do", "dọn trong khe" };
    for (int g = 0; g < 3; g++) { int c = n_[g]; if (!c) continue; double sum = 0; for (int i = 0; i < c; i++) sum += w[g][i]; qsort(w[g], (size_t)c, 8, cmp); qsort(f[g], (size_t)c, 8, cmp);
        printf("%s: dựng hình tb %.2f ms, giữa %.2f, 99%% %.2f, lâu nhất %.2f | khung 99%% %.2f, chậm nhất %.2f, quá 16,7 ms: %d trên %d | dọn %.0f MB\n", name[g], sum / c, w[g][c / 2], w[g][c * 99 / 100], w[g][c - 1], f[g][c * 99 / 100], f[g][c - 1], over[g], c, (double)done_by[g] / 1048576); }
}

// ---- đổi cảnh ----
static u8 *sc[3]; static u64 sc_n;
static _Atomic u64 sum_all;
static void fill(u8 *p, u64 n, u64 s) { for (u64 o = 0; o < n; o += 8) *(u64 *)(p + o) = o % 64 < 24 ? rnd(&s) : o >> 12; } // nén được chừng hai lần như dữ liệu game
static double scene(int k, int frames, u64 *seed, double *worst) { // một cảnh: khung đầu nạp dần, mỗi khung đụng một dải rồi rải rác
    i64 a = ns(); *worst = 0; u64 pages = sc_n / PG, per = pages / 30, x = 0;
    for (int f = 0; f < frames; f++) {
        i64 b = ns();
        if (f < 30) for (u64 i = per * (u64)f; i < per * (u64)(f + 1); i++) { x += *(u64 *)(sc[k] + i * PG); *(u64 *)(sc[k] + i * PG + 8) = x; }
        for (int i = 0; i < 3000; i++) x += *(u64 *)(sc[k] + (f < 30 ? rnd(seed) % (per * (u64)(f + 1)) : rnd(seed) % pages) * PG);
        i64 c = ns(); if ((double)(c - b) / 1e6 > *worst) *worst = (double)(c - b) / 1e6;
        if (c - b < 8000000) until(b + 8000000);
        frame_wait_gpu((u64)(ns() - c)); frame_present();
        if (f == 29) a = ns() - a;
    }
    sum_all += x; return (double)a / 1e6;
}
static void do_ve(u64 mb, int rounds) { // màn chơi (giữ mãi) và một cảnh tạm to hơn: vào cảnh tạm thì màn chơi bị đẩy ra swap, thoát ra là trả hết cảnh tạm rồi quay lại
    sc_n = mb << 20; u64 seed = 77, big = sc_n * 5 / 4; sc[0] = mmap(NULL, sc_n, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0); ram_add(RAM_GAME, (i64)sc_n); ram_start(); fill(sc[0], sc_n, 99);
    double load = 0, worst = 0, w, cpu = 0, c0; u64 mi0, ma0, mi, ma, mis = 0, mas = 0;
    for (int r = 0; r < rounds; r++) {
        u8 *a = mmap(NULL, big, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
        for (u64 o = 0; o < big; o += 4 << 20) { fill(a + o, 4 << 20, o + 5); i64 t = ns(); until(t + 6000000); frame_wait_gpu(6000000); frame_present(); }
        for (int f = 0; f < 200; f++) { for (u64 i = 0; i < big / PG; i += 7) a[((i * 31 + (u64)f) % (big / PG)) * PG]++; i64 t = ns(); until(t + 6000000); frame_wait_gpu(6000000); frame_present(); }
        munmap(a, big); for (int f = 0; f < 60; f++) { i64 t = ns(); until(t + 8000000); frame_wait_gpu(8000000); frame_present(); }
        faults(&mi0, &ma0); c0 = cpu_ms(); double l = scene(0, 60, &seed, &w); faults(&mi, &ma); load += l; if (w > worst) worst = w; cpu += cpu_ms() - c0; mis += mi - mi0; mas += ma - ma0;
    }
    printf("quay lại màn chơi tb %.0f ms, khung nặng nhất %.1f ms, mỗi lần: lỗi trang lớn %llu (cả luồng dọn), nhỏ %llu, giờ CPU %.0f ms\n", load / rounds, worst, (unsigned long long)mas / (unsigned)rounds, (unsigned long long)mis / (unsigned)rounds, cpu / rounds);
}
static void do_canh(u64 mb, int rounds) {
    sc_n = mb << 20; u64 seed = 77;
    for (int i = 0; i < 2; i++) { sc[i] = mmap(NULL, sc_n, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0); ram_add(RAM_GAME, (i64)sc_n); }
    ram_start(); for (int i = 0; i < 2; i++) fill(sc[i], sc_n, 99 + (u64)i);
    double load = 0, worst = 0, w, c0 = cpu_ms(); u64 mi0, ma0, mi, ma; faults(&mi0, &ma0);
    for (int r = 0; r < rounds; r++) { double l = scene(r & 1, 1000, &seed, &w); if (r > 1) { load += l; if (w > worst) worst = w; } }
    faults(&mi, &ma);
    printf("đổi cảnh tb %.0f ms, khung nặng nhất %.1f ms, lỗi trang lớn %llu, nhỏ %llu, giờ CPU %.0f ms\n", load / (rounds - 2), worst, (unsigned long long)(ma - ma0), (unsigned long long)(mi - mi0), cpu_ms() - c0);
}
#include "../gpu_sample.h"
static int do_cao(void) { // mức "cao" chỉ bật nhóm của nó, và công tắc viết sau vẫn thắng
    char p[] = "/tmp/vgcaoXXXXXX"; int fd = mkstemp(p), bad = 0; if (fd < 0) return 1;
    const char *t = "cao;nhip.dem=0\n"; bad += write(fd, t, strlen(t)) < 0; close(fd); opt_load(p); unlink(p);
    for (int k = 0; k < OPT_COUNT; k++) { const char *n; bool def; opt_info(k, &n, &def, NULL); const bool want = k == OPT_SYNC_BUFFER || k == OPT_SYNC_PACE ? false : opt_fast(k) || def; if (opt_on(k) != want) { bad++; printf("SAI %s\n", n); } if (opt_fast(k) && !opt_ready(k)) { bad++; printf("SAI %s chưa có mã\n", n); } }
    if (opt_on(OPT_SYNC_GROUP) || opt_on(OPT_SYNC_LIBRARY) || !opt_on(OPT_SYNC_SHORT) ||
        opt_on(OPT_CPU_X15_SPIN) || !opt_on(OPT_CPU_LIGHTLOCK) || !opt_on(OPT_MEM_RETRY) ||
        !opt_on(OPT_SYNC_SPREAD) || !opt_on(OPT_GPU_SAMPLE) ||
        opt_on(OPT_GPU_VRS) || opt_on(OPT_CPU_FRAMELOG)) {
        bad++; printf("SAI nhóm luồng hoặc ghi log mức cao\n");
    }
    if (opt_on(OPT_GPU_ASTC)) { bad++; printf("SAI gpu.astc đổi hình, không được nằm trong mức cao\n"); }
    unsigned samples = 0, offsets = 0, weight = 0;
    for (unsigned i = 0; i < 32; i++) {
        if (gpu_sample_weight(i, false, false) != 1 || gpu_sample_weight(i, true, true) != 1) bad++;
        unsigned w = gpu_sample_weight(i, true, false);
        if (i < 16 && w != 1) bad++;
        if (i >= 16 && w) { samples++; offsets |= 1u << (i % 4); weight += w; }
    }
    if (samples != 4 || offsets != 15 || weight != 16) bad++;
    printf("mức cao: %d sai\n", bad); return bad;
}
int main(int argc, char **argv) {
    opt_init();
    if (argc > 1 && !strcmp(argv[1], "auto")) {
        RamInfo s = { .total = 8ull << 30, .avail = 3ull << 30, .swap_total = 4ull << 30, .swap_free = 1234 };
        RamInfo before = s;
        ram_guest(&s);
        return ram_limit() || opt_on(OPT_MEM_PAGE) || opt_on(OPT_MEM_CACHE) || memcmp(&s, &before, sizeof s);
    }
    if (argc > 1 && !strcmp(argv[1], "limit")) {
        RamInfo s = { .total = 8ull << 30, .avail = 4ull << 30, .anon = 512ull << 20, .file = 64ull << 20 };
        atomic_store(&ram_pages.cached, 32ull << 20);
        atomic_store(&ram_pages.mapped, 16ull << 20);
        ram_add(RAM_TEXTURE, 32 << 20);
        if (ram_cache_size(&s, 0) != 128ull << 20) return 1;
        ram_guest(&s);
        if (s.total != 1024ull << 20 || s.avail != 432ull << 20) return 2; // 512 riêng + 16 tệp (64 trừ 16 đệm, 32 GPU ánh xạ) + 32 GPU + 32 đệm
        ram_add(RAM_TEXTURE, 1024 << 20);
        ram_guest(&s);
        return s.avail || ram_cache_size(&s, 0) != (opt_on(OPT_MEM_HOT) ? s.total / 16 : 0);
    }
    if (argc > 1 && !strcmp(argv[1], "cache")) {
        RamInfo s = { .total = 16ull << 30 };
        int mb = atoi(getenv("VIGIL_PAGE_MB"));
        u64 cache = mb < 4096 ? 256 : mb < 8192 ? 512 : 768;
        if (ram_cache_size(&s, 0) != cache << 20) return 1;
        if (opt_on(OPT_MEM_HOT)) {
            if (ram_cache_size(&s, 1) != cache << 20 || ram_cache_size(&s, 2) != cache << 19 ||
                ram_cache_size(&s, 3)) return 3;
        } else if (ram_cache_size(&s, 1)) return 4;
        s.total = 2ull << 30;
        if (ram_cache_size(&s, 0) != 128ull << 20) return 2;
        atomic_store(&ram_pages.used, 6ull << 20);
        ram_guest(&s);
        return s.swap_total != (u64)mb << 20 || s.swap_free != (u64)(mb - 6) << 20;
    }
    if (argc > 1 && !strcmp(argv[1], "quota")) {
        ram_pages.quota = 32ull << 30;
        ram_pages.exhausted = true;
        ram_pages.fresh = 12;
        ram_pages.rewrite = 3;
        ram_report(stdout);
        return !opt_on(OPT_MEM_EARLY) || opt_on(OPT_MEM_WASTE) || opt_on(OPT_MEM_CHUNK) || opt_on(OPT_MEM_DYNAMIC) || opt_on(OPT_MEM_STALE)
            || !opt_on(OPT_MEM_PREPARE) || !opt_on(OPT_MEM_YIELD) || !opt_on(OPT_MEM_PROTECT);
    }
    if (argc > 1 && !strcmp(argv[1], "ledger")) {
        ram_stats_start();
        ram_add(RAM_HEAP, 456); ram_add(RAM_HEAP, -123);
        ram_note(LOG_BC, 800); ram_note(LOG_BC, -800);
        ram_note(LOG_PENDING, 30474240); ram_note(LOG_PENDING, 49680-30474240);
        ram_line(stdout);
        return 0;
    }
    if (argc > 1 && !strcmp(argv[1], "room")) {
        RamInfo s = { .total = 1200ull << 20, .avail = 450ull << 20 };
        if (ram_room(&s) != (250ull << 20)) return 1;
        ram_guest(&s);
        if (s.avail != (250ull << 20)) return 2;
        s.avail = 150ull << 20;
        ram_guest(&s);
        return s.avail != 0;
    }
    if (argc > 1 && !strcmp(argv[1], "timing")) {
        GpuSpan t[] = { {7,12}, {2,8}, {4,5}, {16,19}, {7,12} };
        if (timing_union(t, 5) != 13) return 1;
        ram_stats_start(); timing_gpu(3000000); timing_gpu(5000000);
        timing_present(); usleep(2000); timing_wait(1000000); timing_present();
        double m[4]; timing_read(m);
        if (m[0] != 4 || m[1] < 0 || m[2] < 0 || m[3] != 1) return 2;
        timing_read(m); return m[0] >= 0 || m[1] >= 0;
    }
    if (argc > 1 && !strcmp(argv[1], "cao")) return do_cao();
    if (argc > 1 && !strcmp(argv[1], "khe")) do_khe(argc > 2 ? atof(argv[2]) : 5, argc > 3 ? strtoull(argv[3], NULL, 10) : 64, argc > 4 ? atof(argv[4]) : 6);
    else if (argc > 1 && !strcmp(argv[1], "canh")) do_canh(argc > 2 ? strtoull(argv[2], NULL, 10) : 300, argc > 3 ? atoi(argv[3]) : 6);
    else if (argc > 1 && !strcmp(argv[1], "ve")) do_ve(argc > 2 ? strtoull(argv[2], NULL, 10) : 280, argc > 3 ? atoi(argv[3]) : 5);
    if (getenv("VIGIL_STATS")) ram_report(stdout);
    return 0;
}
