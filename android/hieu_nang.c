// Sổ nhịp khung cho app, và gợi ý hiệu năng của Android (ADPF): báo cho máy biết luồng nào của game nặng, mỗi khung được bao lâu và đã tốn bao lâu,
// để máy chọn nhân và xung nhịp thay cho đoán theo tải. Máy không có thì bỏ qua, không có gì đổi.
#include "vigil_android.h"
#include "toi_uu.h"
#include <dirent.h>
#include <dlfcn.h>
#include <fcntl.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>

void __real_frame_present(void);                             // dieu_phoi.c: d3d_vk.c và nt_vk.c gọi mỗi khung một lần
void __wrap_frame_present(void);                             // cmake: -Wl,--wrap=frame_present

enum { RING = 1024, HOT = 6, GROUP_MAX = 12 };
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;       // giữ rất ngắn: mỗi khung một lần, và app hỏi vài lần mỗi giây
static float gap[RING]; static u32 put_at, get_at;
static u64 last_ns; static _Atomic u64 count, gpu_ns;
static _Atomic bool metrics_hidden;
static _Atomic unsigned visibility_epoch;
static u64 now_ns(clockid_t c) { struct timespec t; clock_gettime(c, &t); return (u64)t.tv_sec * 1000000000u + (u64)t.tv_nsec; }

// ---- ADPF: có từ Android 13, hàm đổi luồng từ Android 14 ----
typedef struct Session Session; typedef struct Manager Manager;
static struct {
    Manager *(*manager)(void); Session *(*create)(Manager *, const i32 *, size_t, i64);
    int (*target)(Session *, i64), (*actual)(Session *, i64), (*threads)(Session *, const pid_t *, size_t); void (*close)(Session *);
} ph;
static pthread_mutex_t ph_mu = PTHREAD_MUTEX_INITIALIZER;
static Session *session; static _Atomic i64 target = 16666667; static _Atomic bool wanted = true;
static _Atomic int hinted;                                   // số luồng đang được gợi ý, để app hiện ra
static bool ph_load(void) {
    void *lib = dlopen("libandroid.so", RTLD_NOW | RTLD_LOCAL);
    if (!lib) return false;
#define SYM(field, name) ph.field = (__typeof__(ph.field))dlsym(lib, "APerformanceHint_" name)
    SYM(manager, "getManager"); SYM(create, "createSession"); SYM(target, "updateTargetWorkDuration"); SYM(actual, "reportActualWorkDuration"); SYM(close, "closeSession"); SYM(threads, "setThreads");
#undef SYM
    return ph.manager && ph.create && ph.target && ph.actual && ph.close;
}
typedef struct { i32 tid; u64 used, took; } Hot;
static bool maintenance_thread(const char *stat, const char *end) {
    const char *start = strchr(stat, '(');
    if (!start || !end || end <= start) return false;
    size_t n = (size_t)(end - ++start);
    return (n == 7 && !memcmp(start, "vg-odia", 7)) ||
           (n == 6 && !memcmp(start, "vg-ram", 6));
}
static u64 thread_ticks(i32 tid, bool group) {
    char p[64], b[512]; snprintf(p, sizeof p, "/proc/self/task/%d/stat", tid);
    const int fd = open(p, O_RDONLY | O_CLOEXEC); if (fd < 0) return 0;
    const ssize_t n = read(fd, b, sizeof b - 1); close(fd); if (n <= 0) return 0;
    b[n] = 0;
    const char *s = strrchr(b, ')'); unsigned long long user = 0, sys = 0; // tên luồng có thể chứa dấu cách và ngoặc
    // Android grants a limited number of ADPF slots. Reclaim can exceed the
    // render workers during pressure but doesn't contribute to frame completion.
    if (group && maintenance_thread(b, s)) return 0;
    return s && sscanf(s + 1, " %*c %*d %*d %*d %*d %*d %*u %*u %*u %*u %*u %llu %llu", &user, &sys) == 2 ? user + sys : 0;
}
static int group_limit(long cpus) {
    return cpus < HOT ? HOT : cpus > GROUP_MAX ? GROUP_MAX : (int)cpus;
}
static int select_hot(Hot *all, int n, u64 least, i32 *out, int limit) {
    int k = 0;
    for (; k < limit; k++) {
        int best = -1;
        for (int i = 0; i < n; i++) if (all[i].took > least && (best < 0 || all[i].took > all[best].took)) best = i;
        if (best < 0) break;
        out[k] = all[best].tid; all[best].took = 0;
    }
    return k;
}
static int hot_threads(Hot *all, int *n, int cap, i32 *out, bool *heavy, bool group) { // những luồng dùng nhiều CPU nhất trong giây vừa rồi. heavy: có luồng dùng quá nửa nhân
    DIR *d = opendir("/proc/self/task"); if (!d) return 0;
    const i32 me = (i32)syscall(SYS_gettid);
    // Mark stale slots and compact after enumeration. A long session can
    // rotate through more threads than the table can hold at one time.
    for (int i = 0; i < *n; i++) all[i].took = UINT64_MAX;
    for (struct dirent *e; (e = readdir(d));) {
        const i32 tid = atoi(e->d_name); if (tid <= 0 || tid == me) continue;
        int i = 0; while (i < *n && all[i].tid != tid) i++;
        if (i == *n) { if (*n == cap) continue; all[(*n)++] = (Hot){ tid, thread_ticks(tid, group), 0 }; continue; }
        const u64 t = thread_ticks(tid, group); all[i].took = t > all[i].used ? t - all[i].used : 0; all[i].used = t;
    }
    closedir(d);
    int kept = 0;
    for (int i = 0; i < *n; i++) if (all[i].took != UINT64_MAX) all[kept++] = all[i];
    for (int i = kept; i < *n; i++) all[i] = (Hot){0};
    *n = kept;
    const u64 least = (u64)sysconf(_SC_CLK_TCK) / 10;        // dưới 10% một nhân thì không đáng gợi ý
    *heavy = false; for (int i = 0; i < *n; i++) if (all[i].took > least * 5) *heavy = true;
    return select_hot(all, *n, least, out, group ? group_limit(sysconf(_SC_NPROCESSORS_ONLN)) : HOT);
}
static int by_tid(const void *a, const void *b) { return *(const i32 *)a < *(const i32 *)b ? -1 : *(const i32 *)a > *(const i32 *)b; }
// Gọi khi giữ ph_mu. Nếu máy từ chối nhóm lớn, giữ sáu luồng nặng nhất một phút.
static int update_group(Manager *m, i32 *now, int k, const i32 *fallback, i64 t, int *cooldown) {
    if (session && ph.threads && !ph.threads(session, now, (size_t)k)) return k;
    if (session) ph.close(session);
    session = ph.create(m, now, (size_t)k, t);
    if (!session && k > HOT) {
        *cooldown = 60;
        k = HOT;
        memcpy(now, fallback, HOT * sizeof *now);
        qsort(now, HOT, sizeof *now, by_tid);
        session = ph.create(m, now, HOT, t);
    }
    return k;
}
// Only the hint worker creates or closes ADPF sessions. In particular the
// activity thread never waits for a binder call during onPause.
static void end_hints(void) {
    pthread_mutex_lock(&ph_mu);
    if (session) ph.close(session);
    session = NULL;
    atomic_store(&hinted, 0);
    pthread_mutex_unlock(&ph_mu);
}
static void *hint_main(void *arg) {
    (void)arg; enum { CAP = 512 };
    Hot *all = calloc(CAP, sizeof *all); Manager *m = ph_load() ? ph.manager() : NULL;
    if (!all || !m) { free(all); return NULL; }
    i32 had[GROUP_MAX] = { 0 }; int had_n = 0, n = 0, cooldown = 0; u64 seen = 0; i64 goal = 0; bool loading = false;
    unsigned epoch = atomic_load(&visibility_epoch);
    for (;;) {
        // Đang tải thì không có khung nào để báo thời gian: báo đều rằng việc đang quá hạn, để máy giữ xung cho những luồng nặng
        for (int i = 0; i < 10; i++) {
            nanosleep(&(struct timespec){ 0, 100000000 }, NULL);
            if (atomic_load(&metrics_hidden) || epoch != atomic_load(&visibility_epoch)) break;
            if (loading && session && atomic_load(&count) == seen) { pthread_mutex_lock(&ph_mu); ph.actual(session, 2 * goal); pthread_mutex_unlock(&ph_mu); }
        }
        if (atomic_load(&metrics_hidden) || epoch != atomic_load(&visibility_epoch)) {
            if (session) end_hints();
            epoch = atomic_load(&visibility_epoch);
            n = had_n = 0;
            seen = atomic_load(&count);
            loading = false;
            continue;
        }
        const u64 f = atomic_load(&count); const bool fresh = f != seen; seen = f; bool heavy = false;
        bool group = opt_on(OPT_SYNC_GROUP);
        i32 now[GROUP_MAX], fallback[HOT] = {0};
        int k = hot_threads(all, &n, CAP, now, &heavy, group);
        if (cooldown) {
            cooldown--;
            if (k > HOT) k = HOT;
        }
        if (k > HOT) memcpy(fallback, now, sizeof fallback);
        loading = !fresh && f && heavy && opt_on(OPT_SYNC_LOAD);
        const bool on = atomic_load(&wanted) && (fresh || loading);
        if (!on || !k) { if ((!on || group) && session) { end_hints(); had_n = 0; } continue; }
        qsort(now, (size_t)k, sizeof *now, by_tid);
        const i64 t = atomic_load(&target);
        const bool same = k == had_n && !memcmp(now, had, (size_t)k * sizeof *now);
        if (same && t == goal) continue;
        pthread_mutex_lock(&ph_mu);
        if (session && t != goal) ph.target(session, t);
        if (!same) k = update_group(m, now, k, fallback, t, &cooldown);
        if (session && k > HOT) opt_count(OPT_SYNC_GROUP, 0);
        goal = t; memcpy(had, now, (size_t)k * sizeof *now); had_n = session ? k : 0; atomic_store(&hinted, had_n);
        pthread_mutex_unlock(&ph_mu);
        if (opt_on(OPT_CPU_FRAMELOG) && !same) {
            // Log numeric IDs for comparison with /proc only in a profiling run.
            char ids[GROUP_MAX * 12 + 1] = {0};
            for (int j = 0; j < had_n; j++) {
                size_t used = strlen(ids);
                snprintf(ids + used, sizeof(ids) - used, " %d", had[j]);
            }
            fprintf(stderr, "vigil: ADPF %llu %d%s\n", (unsigned long long)now_ns(CLOCK_MONOTONIC), had_n, ids);
        }
    }
    return NULL;
}
void vigil_hint_start(void) {
    static atomic_flag once = ATOMIC_FLAG_INIT; if (atomic_flag_test_and_set(&once)) return;
    pthread_t t; pthread_attr_t a; pthread_attr_init(&a); pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED); pthread_attr_setstacksize(&a, 256 << 10);
    if (pthread_create(&t, &a, hint_main, NULL)) fprintf(stderr, "vigil: không mở được luồng gợi ý hiệu năng\n");
    pthread_attr_destroy(&a);
}
void vigil_hint(bool on, int64_t frame_ns) { atomic_store(&wanted, on); if (frame_ns >= 1000000 && frame_ns <= 200000000) atomic_store(&target, frame_ns); }
int vigil_hinted(void) { return atomic_load(&hinted); }

// ---- mỗi khung ----
static i32 last_tid;
void vigil_metrics_background(bool on) {
    pthread_mutex_lock(&mu);
    if (atomic_load(&metrics_hidden) != on) {
        atomic_store(&metrics_hidden, on);
        atomic_fetch_add(&visibility_epoch, 1);
        atomic_store(&gpu_ns, 0);
        get_at = put_at;
        last_ns = 0;
        last_tid = 0;
    }
    pthread_mutex_unlock(&mu);
}
i32 vigil_present_tid(void);
i32 vigil_present_tid(void) {
    pthread_mutex_lock(&mu);
    i32 tid = last_tid;
    pthread_mutex_unlock(&mu);
    return tid;
}
static void tick(void) {
    static u64 last_cpu; u64 work_ns = 0; // thời gian CPU của chính luồng trình khung, không tính lúc ngồi chờ
    const u64 t = now_ns(CLOCK_MONOTONIC), cpu = now_ns(CLOCK_THREAD_CPUTIME_ID); const i32 tid = (i32)syscall(SYS_gettid);
    pthread_mutex_lock(&mu);
    if (atomic_load_explicit(&metrics_hidden, memory_order_relaxed)) { pthread_mutex_unlock(&mu); return; }
    if (last_ns && t >= last_ns) { gap[put_at++ % RING] = (float)((double)(t - last_ns) / 1e6); if (put_at - get_at > RING) get_at = put_at - RING; }
    last_ns = t;
    if (tid == last_tid) work_ns = cpu - last_cpu;
    last_tid = tid; last_cpu = cpu;
    atomic_fetch_add(&count, 1);
    pthread_mutex_unlock(&mu);
    if (work_ns && !pthread_mutex_trylock(&ph_mu)) { if (session) ph.actual(session, (i64)work_ns); pthread_mutex_unlock(&ph_mu); }
}
void __wrap_frame_present(void) { __real_frame_present(); atomic_store(&gpu_ns, now_ns(CLOCK_MONOTONIC)); tick(); }
void vigil_frame_shown(void) { if (now_ns(CLOCK_MONOTONIC) - atomic_load(&gpu_ns) > 500000000) tick(); } // khung vẽ bằng CPU. GPU vừa trình thì khung đó đã được đếm ở trên
uint64_t vigil_frames(void) { return atomic_load(&count); }
int vigil_gaps(float *out, int cap) {
    int n = 0;
    pthread_mutex_lock(&mu);
    while (get_at != put_at && n < cap) out[n++] = gap[get_at++ % RING];
    pthread_mutex_unlock(&mu);
    return n;
}
