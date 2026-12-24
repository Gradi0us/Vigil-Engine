// Bài đo cho tools/thongke.py. Mỗi bài in "do <tên> <giá trị> <đơn vị>"; dòng "kq" là kết quả phải giống nhau dù bật hay tắt lớp nào.
//   do.exe quay [khung]   8 luồng việc và luồng chính chờ nhau bằng vòng quay (SwitchToThread, Sleep(0)), kiểu bộ chia việc của nhiều engine game
//   do.exe cho [lần]      vòng WaitForSingleObject(h, 0) và vòng hỏi giờ
//   do.exe heap [vòng]    HeapAlloc/HeapFree ở 4 luồng cùng lúc
//   do.exe tep [vòng]     mở nhiều tệp nhỏ, tên sai hoa thường
//   do.exe chep [vòng]    vòng chép, xóa, so bộ nhớ viết tay
//   do.exe doc [MB]       đọc tuần tự một tệp lớn bằng khối nhỏ
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static double freq;
static double now(void) { LARGE_INTEGER t; QueryPerformanceCounter(&t); return (double)t.QuadPart / freq; }
static double cpu(void) { FILETIME a, b, k, u; GetProcessTimes(GetCurrentProcess(), &a, &b, &k, &u); return (((ULONGLONG)k.dwHighDateTime << 32 | k.dwLowDateTime) + ((ULONGLONG)u.dwHighDateTime << 32 | u.dwLowDateTime)) * 1e-4; } // ms
static int by(const void *a, const void *b) { double x = *(const double *)a, y = *(const double *)b; return x < y ? -1 : x > y; }
static __attribute__((noinline)) uint32_t work(uint32_t x, int n) { while (n--) { x = x * 1664525u + 1013904223u; __asm__ volatile("" : "+r"(x)); } return x; }

enum { WORKERS = 8 };
static volatile LONG gen, left; static volatile LONG stop; static double posted; static volatile double finished;
static double *late; static LONG late_n; static uint32_t out[WORKERS]; static int load_n;
static DWORD WINAPI worker(void *p) {
    int id = (int)(intptr_t)p; LONG seen = 0;
    for (;;) {
        while (gen == seen) { if (stop) return 0; SwitchToThread(); }
        seen = gen; double t = now(); late[InterlockedIncrement(&late_n) - 1] = (t - posted) * 1e6;
        out[id] = work(out[id] + id, load_n * (4 + id % 3));
        finished = now();
        InterlockedDecrement(&left);
    }
}
static void quay(int frames) {
    HANDLE h[WORKERS]; double *mine = malloc(sizeof(double) * frames); late = malloc(sizeof(double) * frames * WORKERS + 64);
    uint32_t x = 1; double per = 1; for (int k = 0; k < 40; k++) { double t = now(); x = work(x, 5000); t = (now() - t) / 5000; if (t < per) per = t; } load_n = (int)(100e-6 / per) + 1; // mỗi việc 0,4 tới 0,6 ms; lấy lần đo nhanh nhất để máy bận không làm lệch
    for (int i = 0; i < WORKERS; i++) h[i] = CreateThread(NULL, 0, worker, (void *)(intptr_t)i, 0, NULL);
    double c0 = cpu(), t0 = now();
    for (int f = 0; f < frames; f++) {
        x = work(x, load_n * 20); // phần chỉ luồng chính làm được: 2 ms, trong lúc đó 8 luồng việc không có gì để làm
        left = WORKERS; posted = now(); InterlockedIncrement(&gen);
        while (left) Sleep(0);
        mine[f] = (now() - finished) * 1e6;
    }
    double wall = (now() - t0) * 1e3, used = cpu() - c0;
    stop = 1; WaitForMultipleObjects(WORKERS, h, TRUE, INFINITE);
    qsort(late, late_n, 8, by); qsort(mine, frames, 8, by);
    printf("do khung %.3f ms\ndo cpu %.3f ms\ndo viec_tre_giua %.1f us\ndo viec_tre_95 %.1f us\ndo chinh_tre_giua %.1f us\ndo chinh_tre_95 %.1f us\n", wall / frames, used / frames, late[late_n / 2], late[late_n * 95 / 100], mine[frames / 2], mine[frames * 95 / 100]);
    printf("kq %ld\n", late_n);
}
static DWORD WINAPI setter(void *p) { for (;;) { WaitForSingleObject(((HANDLE *)p)[1], INFINITE); if (stop) return 0; Sleep(3); finished = now(); SetEvent(((HANDLE *)p)[0]); } }
static void cho(int n) {
    HANDLE e[2] = { CreateEventA(NULL, FALSE, FALSE, NULL), CreateEventA(NULL, FALSE, FALSE, NULL) }, t = CreateThread(NULL, 0, setter, e, 0, NULL);
    double *d = malloc(sizeof(double) * n), c0 = cpu();
    for (int i = 0; i < n; i++) { SetEvent(e[1]); while (WaitForSingleObject(e[0], 0) == WAIT_TIMEOUT) {} d[i] = (now() - finished) * 1e6; }
    double c1 = cpu(); qsort(d, n, 8, by);
    printf("do cpu %.3f ms\ndo tre_giua %.1f us\ndo tre_95 %.1f us\n", (c1 - c0) / n, d[n / 2], d[n * 95 / 100]);
    c0 = cpu();
    for (int i = 0; i < n; i++) { double to = now() + 2e-3, k; while ((k = now()) < to) {} d[i] = (k - to) * 1e6; }
    c1 = cpu(); qsort(d, n, 8, by);
    printf("do gio_cpu %.3f ms\ndo gio_lo_giua %.1f us\ndo gio_lo_95 %.1f us\nkq %d\n", (c1 - c0) / n, d[n / 2], d[n * 95 / 100], n);
    stop = 1; SetEvent(e[1]); WaitForSingleObject(t, INFINITE);
}
static int rounds; static volatile LONG heap_sum;
static DWORD WINAPI heaper(void *p) {
    uint32_t r = (uint32_t)(intptr_t)p * 7919 + 1; void *a[256] = { 0 }; size_t s[256] = { 0 }; LONG sum = 0; HANDLE h = GetProcessHeap();
    for (int i = 0; i < rounds; i++) {
        r = r * 1664525u + 1013904223u; int k = r >> 24; size_t n = 8 + (r >> 8 & 1023);
        if (a[k]) { sum += ((unsigned char *)a[k])[s[k] - 1]; HeapFree(h, 0, a[k]); }
        a[k] = HeapAlloc(h, 0, n); s[k] = n; ((unsigned char *)a[k])[0] = (unsigned char)i; ((unsigned char *)a[k])[n - 1] = (unsigned char)k;
    }
    for (int k = 0; k < 256; k++) if (a[k]) HeapFree(h, 0, a[k]);
    InterlockedExchangeAdd(&heap_sum, sum); return 0;
}
static void heap(int n) {
    HANDLE h[4]; rounds = n; double t = now();
    for (int i = 0; i < 4; i++) h[i] = CreateThread(NULL, 0, heaper, (void *)(intptr_t)i, 0, NULL);
    WaitForMultipleObjects(4, h, TRUE, INFINITE);
    printf("do ns_moi_lan %.1f ns\nkq %ld\n", (now() - t) * 1e9 / (4.0 * n), heap_sum);
}
static void tep(int n) {
    char dir[MAX_PATH], p[MAX_PATH + 64]; GetTempPathA(sizeof dir, dir); strcat(dir, "DoTep"); CreateDirectoryA(dir, NULL);
    for (int i = 0; i < 400; i++) { snprintf(p, sizeof p, "%s\\Data_File_%03d.Bin", dir, i); HANDLE f = CreateFileA(p, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL); DWORD w; WriteFile(f, &i, 4, &w, NULL); CloseHandle(f); }
    unsigned sum = 0, miss = 0; double t = now();
    for (int k = 0; k < n; k++) for (int i = 0; i < 400; i++) {
        snprintf(p, sizeof p, "%s\\data_FILE_%03d.bin", dir, i); HANDLE f = CreateFileA(p, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL); int v = 0; DWORD g;
        if (f == INVALID_HANDLE_VALUE) miss++; else { ReadFile(f, &v, 4, &g, NULL); sum += v; CloseHandle(f); }
        if (i % 4 == 0) { snprintf(p, sizeof p, "%s\\khong_co_%03d.bin", dir, i); miss += GetFileAttributesA(p) == INVALID_FILE_ATTRIBUTES; }
    }
    printf("do us_moi_tep %.2f us\nkq %u %u\n", (now() - t) * 1e6 / (400.0 * n), sum, miss);
    for (int i = 0; i < 400; i++) { snprintf(p, sizeof p, "%s\\Data_File_%03d.Bin", dir, i); DeleteFileA(p); }
    RemoveDirectoryA(dir);
}
#pragma GCC push_options
#pragma GCC optimize("O2", "no-tree-loop-distribute-patterns", "no-tree-vectorize")
static __attribute__((noinline)) void my_copy(unsigned char *d, const unsigned char *s, size_t n) { for (size_t i = 0; i < n; i++) d[i] = s[i]; }
static __attribute__((noinline)) void my_zero(unsigned char *d, size_t n) { for (size_t i = 0; i < n; i++) d[i] = 0; }
static __attribute__((noinline)) size_t my_cmp(const unsigned char *a, const unsigned char *b, size_t n) { size_t i = 0; while (i < n && a[i] == b[i]) i++; return i; }
#pragma GCC pop_options
static __attribute__((noinline)) void rep_copy(void *d, const void *s, size_t n) { __asm__ volatile("rep movsb" : "+D"(d), "+S"(s), "+c"(n)::"memory"); }
static void chep(int n) {
    enum { N = 65536 }; unsigned char *a = malloc(N), *b = malloc(N); size_t sum = 0; for (int i = 0; i < N; i++) a[i] = (unsigned char)(i * 31);
    double t = now();
    for (int k = 0; k < n; k++) { a[k % N]++; my_copy(b, a, N); sum += my_cmp(a, b, N); my_zero(b, N); rep_copy(b, a, N); sum += b[k % N]; }
    printf("do us_moi_vong %.2f us\nkq %llu\n", (now() - t) * 1e6 / n, (unsigned long long)sum);
}
static void doc(int mb) {
    char p[MAX_PATH]; GetTempPathA(sizeof p, p); strcat(p, "do_doc.bin"); static unsigned char b[65536]; DWORD g; unsigned sum = 0;
    HANDLE f = CreateFileA(p, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL); for (int i = 0; i < mb * 16; i++) { memset(b, i, sizeof b); WriteFile(f, b, sizeof b, &g, NULL); } CloseHandle(f);
    double t = now(); f = CreateFileA(p, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, NULL);
    while (ReadFile(f, b, 16384, &g, NULL) && g) sum += b[g - 1]; CloseHandle(f);
    printf("do ms_moi_mb %.3f ms\nkq %u\n", (now() - t) * 1e3 / mb, sum); DeleteFileA(p);
}
int main(int argc, char **argv) {
    LARGE_INTEGER f; QueryPerformanceFrequency(&f); freq = (double)f.QuadPart; timeBeginPeriod(1);
    const char *k = argc > 1 ? argv[1] : ""; int n = argc > 2 ? atoi(argv[2]) : 0;
    if (!strcmp(k, "quay")) quay(n ? n : 200);
    else if (!strcmp(k, "cho")) cho(n ? n : 100);
    else if (!strcmp(k, "heap")) heap(n ? n : 200000);
    else if (!strcmp(k, "tep")) tep(n ? n : 5);
    else if (!strcmp(k, "chep")) chep(n ? n : 200);
    else if (!strcmp(k, "doc")) doc(n ? n : 16);
    else { puts("do.exe quay|cho|heap|tep|chep|doc [so lan]"); return 2; }
    return 0;
}
