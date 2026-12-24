// Nhạc trưởng thật (dieu_phoi.c, toi_uu.c, ../core/nhip.c) trên một chương trình giả: khung dài ngắn tùy công tắc nào đang bật.
//   gcc -std=gnu11 -O2 -DVIGIL_TEST_CLOCK -I. -I../core -o /tmp/nhac_thu tests/nhac_thu.c dieu_phoi.c toi_uu.c ../core/nhip.c -lm -lpthread && /tmp/nhac_thu [lượt]
// Mỗi lượt là một tiến trình riêng, có nhiễu, cảnh trôi và khung giật riêng. Mở lại lần hai phải dùng ngay kết quả đã nhớ.
#define _GNU_SOURCE
#include "toi_uu.h"
#include <math.h>
#include <sched.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>

char vg_root[1024];
#ifdef VIGIL_TEST_CLOCK
u64 test_ticks = 1;
#endif
// factor: khung nhân với chừng này khi công tắc ở trạng thái NGƯỢC mặc định. want: kết cục đúng (1 đảo, 0 giữ nguyên)
static const struct { int id; double factor; int want; const char *what; } K[] = {
    { OPT_SYNC_CORE, .94, 1, "đang tắt, bật thì nhanh hơn 6%" },
    { OPT_SYNC_BUFFER, 1, 0, "đang tắt, bật cũng như không" },
    { OPT_GPU_MERGE, 1.25, 0, "đang bật, tắt thì chậm hơn 25%" },
    { OPT_SYNC_BATCH, .95, 1, "đang bật mà máy này lỗ 5%" },
    { OPT_GPU_DEDUP, 1.02, 0, "đang bật, tắt thì chậm hơn 2%" },
};
enum { N = sizeof K / sizeof *K };
static u64 seed;
static double uni(void) { seed ^= seed << 13; seed ^= seed >> 7; seed ^= seed << 17; return (double)(seed >> 11) / 9007199254740992.0; }
static double nor(void) { return sqrt(-2 * log(uni() + 1e-300)) * cos(6.283185307179586 * uni()); }
static double scene;
static void frame(void) {
    double ms = 25;
    scene = .995 * scene + .003 * nor();
    for (int i = 0; i < N; i++) { bool def; opt_info(K[i].id, NULL, &def, NULL); if (opt_on(K[i].id) != def) ms *= K[i].factor; opt_count(K[i].id, 0); }
    ms *= (1 + scene) * exp(.08 * nor() - .0032);
    if (uni() < .004) ms *= 2 + 3 * uni();
    static int busy; if (busy) busy--, ms *= 1.5; else if (uni() < .0008) busy = 40; // máy bận việc khác chừng một giây
#ifdef VIGIL_TEST_CLOCK
    test_ticks += (u64)(ms * 1e6);
#endif
    frame_present();
}
static int state(void) { int m = 0; for (int i = 0; i < N; i++) { bool def; opt_info(K[i].id, NULL, &def, NULL); m |= (opt_on(K[i].id) != def) << i; } return m; }

// Máy giả hai nhân nhỏ, hai nhân lớn: bật nhip.nhan thì luồng trình khung lên nhân lớn, tắt thì trả lại như cũ
static int cores(void) {
    cpu_set_t was, now; char dir[64], p[128]; snprintf(dir, sizeof dir, "/tmp/nhac_thu.%d.cpu", (int)getpid()); mkdir(dir, 0755);
    const int n = (int)sysconf(_SC_NPROCESSORS_ONLN); if (n < 2) return 1;
    for (int i = 0; i < n; i++) { snprintf(p, sizeof p, "%s/cpu%d", dir, i); mkdir(p, 0755); strcat(p, "/cpu_capacity"); FILE *f = fopen(p, "w"); if (!f) return 0; fprintf(f, "%d\n", i < n / 2 ? 300 : 1024); fclose(f); }
    setenv("VIGIL_CPU_DIR", dir, 1); sched_getaffinity(0, sizeof was, &was);
    frame_present(); sched_getaffinity(0, sizeof now, &now); if (!CPU_EQUAL(&was, &now)) return 0;
    vg_opt[OPT_SYNC_CORE] = 1; frame_present(); sched_getaffinity(0, sizeof now, &now);
    const bool moved = vg_opt_hits[OPT_SYNC_CORE] == 1; int on_small = 0; for (int i = 0; i < n / 2; i++) on_small += CPU_ISSET(i, &now) != 0;
    printf("nhân lớn: %s\n", !moved ? "không xếp được" : on_small ? "báo luồng nặng cho bộ xếp lịch (uclamp)" : "luồng chỉ còn chạy trên nhân lớn");
    vg_opt[OPT_SYNC_CORE] = 0; frame_present(); sched_getaffinity(0, sizeof now, &now);
    return moved && CPU_EQUAL(&was, &now);
}
// Nhịp trình: khung giật nhẹ quanh 25 ms trên màn 60 Hz. Mốc trả về phải đều hơn, không bao giờ sớm hơn lúc vẽ xong, không giữ quá 30% khung, và không giảm FPS
static int pace(void) {
    const i64 P = 16666667; i64 ready = 1000000000, last_r = 0, last_p = 0; double dr = 0, dp = 0, held = 0, most = 0; int n = 0, early = 0; i64 first = 0, end = 0;
    seed = 99; vg_opt[OPT_SYNC_PACE] = 1;
    for (int i = 0; i < 3000; i++) {
        const double ms = 25 + 3.5 * nor(); ready += (i64)((ms < 10 ? 10 : ms) * 1e6);
#ifdef VIGIL_TEST_CLOCK
        test_ticks = (u64)ready;
#endif
        const i64 at = frame_next_time(ready, P); frame_present();
        early += at < ready; const double h = (double)(at - ready) * 1e-6;
        if (i > 200) { dr += fabs((double)(ready - last_r) * 1e-6 - 25); dp += fabs((double)(at - last_p) * 1e-6 - 25); held += h; if (h > most) most = h; n++; } else first = at;
        last_r = ready; last_p = at; end = at;
    }
    printf("nhịp trình: hai khung lệch nhau %.2f còn %.2f ms, giữ trung bình %.1f ms, nhiều nhất %.1f ms, FPS %.2f\n", dr / n, dp / n, held / n, most, n * 1e9 / (double)(end - first));
    if (frame_next_time(ready + 5, 0) != ready + 5) return 0; // interval 0: không giữ
    vg_opt[OPT_SYNC_PACE] = 0; if (frame_next_time(ready + 9, P) != ready + 9) return 0;
    return !early && dp < .8 * dr && most <= 9;
}
int main(int argc, char **argv) {
    fflush(stdout); int st = 0;
    if (!fork()) { int ok = cores(); fflush(stdout); _exit(!ok); } wait(&st); if (st) { puts("SAI: xếp nhân"); return 1; }
#ifdef VIGIL_TEST_CLOCK
    if (!fork()) { int ok = pace(); fflush(stdout); _exit(!ok); } wait(&st); if (st) { puts("SAI: nhịp trình"); return 1; }
#endif
    const int runs = argc > 1 ? atoi(argv[1]) : 60; int kept[N] = { 0 }, right[N] = { 0 }, all = 0, recalled = 0;
    char exe[] = "/proc/self/exe";
    for (int r = 0; r < runs; r++) {
        snprintf(vg_root, sizeof vg_root, "/tmp/nhac_thu.%d.%d", (int)getpid(), r); mkdir(vg_root, 0755);
        int m[2] = { -1, -1 }; double t[2] = { 0, 0 };
        for (int again = 0; again < 2; again++) { // again: mở lại chương trình
            int p[2]; if (pipe(p)) return 2;
            if (!fork()) {
                seed = 88172645463325252ull + (u64)(r * 2 + again) * 7919; scene = 0; frame_session(exe); frame_gpu_name("GPU giả"); vg_opt[OPT_SYNC_LEAD] = 1;
                int n = 0; double ms = 0;
                if (again) while (n++ < 125) frame();
                else { while (n++ < 30000) frame(); } // 12,5 phút chơi ở 40 FPS
                char log[1100]; snprintf(log, sizeof log, "%s/ProgramData/Vigil/nhip/nhat-ky.txt", vg_root);
                if (!r && again) { FILE *f = fopen(log, "r"); char s[600]; while (f && fgets(s, sizeof s, f)) fputs(s, stdout); fflush(stdout); }
                int st = state();
                if (write(p[1], &st, sizeof st) != sizeof st || write(p[1], &ms, sizeof ms) != sizeof ms) _exit(1);
                _exit(0);
            }
            close(p[1]); if (read(p[0], &m[again], sizeof(int)) != sizeof(int) || read(p[0], &t[again], sizeof(double)) != sizeof(double)) m[again] = -1; close(p[0]); wait(NULL);
        }
        int good = 1; for (int i = 0; i < N; i++) { int on = m[0] >> i & 1; kept[i] += on; right[i] += on == K[i].want; good &= on == K[i].want; }
        all += good; recalled += m[0] >= 0 && m[1] == m[0];
    }
    int bad = 0;
    for (int i = 0; i < N; i++) { const char *n; opt_info(K[i].id, &n, NULL, NULL); printf("%-12s đúng %d/%d lượt  (%s)\n", n, right[i], runs, K[i].what); bad |= right[i] * 100 < runs * 90; }
    printf("cả năm cùng đúng %d/%d lượt; mở lại dùng ngay kết quả cũ %d/%d lượt\n", all, runs, recalled, runs);
    return bad || recalled != runs;
}
