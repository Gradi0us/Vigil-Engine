// Chỉ ghép vào dieu_phoi.c. Mọi phép ghi tệp đều ở luồng nền.
#include <pthread.h>
struct SndVoice;
extern u64 snd_underruns(struct SndVoice *) __attribute__((weak));
enum { CPU_FRAMELOG_RING = 384, CPU_FRAMELOG_BINS = 2048, CPU_FRAMELOG_LIMIT = 2 << 20 };
typedef struct {
    u64 id, at, v[CPU_FRAMELOG_COUNT];
    int tid;
    bool slow, click;
} FlRow;
static FlRow fl_ring[CPU_FRAMELOG_RING];
_Static_assert(sizeof fl_ring <= 65536, "frame ring");
static const char *const fl_names[] = {
    "frame_ms","cpu_ms","runq_ms","sync_ms","gpu_ms","jit_ns","blocks","pipeline_ms",
    "pipelines","draws","image_bytes","buffer_bytes","majflt","read_bytes","mouse","keys","underruns"
};
_Static_assert(sizeof fl_names / sizeof *fl_names == CPU_FRAMELOG_COUNT, "CSV columns");
static struct {
    pthread_mutex_t mu;
    pthread_cond_t cv;
    pthread_t writer;
    bool started, stop;
    u64 last, trigger, pending, audio, gpu_id, gpu_ns;
    int fd, tid;
    u64 cpu, runq, fault;
} fl = { .mu = PTHREAD_MUTEX_INITIALIZER, .cv = PTHREAD_COND_INITIALIZER, .fd = -1 };

// 32 khoảng mỗi bậc hai. Giữ thống kê cả phiên kể cả khi vòng đã ghi đè.
static u32 fl_hist[4][CPU_FRAMELOG_COUNT][CPU_FRAMELOG_BINS];
static u64 fl_n[4];
static void fl_sample(const FlRow *r, int k) {
    u64 v = r->v[k];
    if (v == UINT64_MAX) return;
    int shift = v < 64 ? 0 : 58 - __builtin_clzll(v);
    int bin = shift * 32 + (int)(v >> shift);
    fl_hist[r->slow][k][bin]++;
    if (r->slow) fl_hist[2 + r->click][k][bin]++;
}
static double fl_median(int g, int k) {
    u32 *h = fl_hist[g][k];
    u64 n = 0;
    for (int i = 0; i < CPU_FRAMELOG_BINS; i++) n += h[i];
    if (!n) return -1;
    double sum = 0;
    for (int j = 0; j < 2; j++) {
        u64 at = (n - j) / 2;
        for (int i = 0; i < CPU_FRAMELOG_BINS; i++) {
            if (at >= h[i]) { at -= h[i]; continue; }
            int s = i < 64 ? 0 : i / 32 - 1;
            sum += (i - 32*s + .5) * (double)(1ull << s) - .5;
            break;
        }
    }
    return sum * .5;
}
static bool fl_ms(int k) { return k <= CPU_FRAMELOG_GPU || k == CPU_FRAMELOG_PIPE; }
static int fl_line(char *buf, size_t cap, const FlRow *r, u64 event) {
    int n = r ? snprintf(buf, cap, "%llu,%llu,%llu,%d,%d,%d", (unsigned long long)event,
        (unsigned long long)r->id, (unsigned long long)r->at, r->tid, r->slow, r->click)
        : snprintf(buf, cap, "event_ns,id,mono_ns,tid,slow,mouse_500ms");
    for (int k = 0; k < CPU_FRAMELOG_COUNT; k++) {
        if (n < 0 || (size_t)n >= cap) return 0;
        if (!r) n += snprintf(buf+n, cap-n, ",%s", fl_names[k]);
        else if (r->v[k] == UINT64_MAX) buf[n++] = ',';
        else if (fl_ms(k)) n += snprintf(buf+n, cap-n, ",%.6f", r->v[k] / 1e6);
        else n += snprintf(buf+n, cap-n, ",%llu", (unsigned long long)r->v[k]);
    }
    if (n < 0 || (size_t)n >= cap) return 0;
    buf[n++] = '\n';
    return n;
}
static void *fl_writer(void *arg) {
    (void)arg;
    char path[4096], line[768];
    const char *dir = getenv("VIGIL_RESULTS");
    if (snprintf(path, sizeof path, "%s/khung-cham.csv", dir && *dir ? dir : ".") >= (int)sizeof path) return NULL;
    FILE *file = NULL;
    int used = 0;
    pthread_mutex_lock(&fl.mu);
    for (;;) {
        while (!fl.pending && !fl.stop) pthread_cond_wait(&fl.cv, &fl.mu);
        if (!fl.pending) break;
        u64 event = fl.pending, end = event + 1000000000;
        while (!fl.stop && fl.last < end) {
            u64 now = fl_now();
            if (now >= end) break;
            u64 due = fl_clock(CLOCK_REALTIME) + end - now;
            struct timespec ts = { (time_t)(due / 1000000000), (long)(due % 1000000000) };
            if (pthread_cond_timedwait(&fl.cv, &fl.mu, &ts) == ETIMEDOUT) break;
        }
        fl.pending = 0;
        u64 last = atomic_load(&fl_serial);
        for (u64 id = last >= CPU_FRAMELOG_RING ? last - CPU_FRAMELOG_RING + 1 : 1; id <= last; id++) {
            FlRow row = fl_ring[id % CPU_FRAMELOG_RING];
            if (row.id != id || row.at + 1000000000 < event || row.at > end) continue;
            pthread_mutex_unlock(&fl.mu);
            if (!file) {
                file = fopen(path, "we");
                if (!file) { perror(path); return NULL; }
                used = fl_line(line, sizeof line, NULL, 0);
                if (fwrite(line, 1, used, file) != (size_t)used) goto done;
            }
            int n = fl_line(line, sizeof line, &row, event);
            if (!n || used + n > CPU_FRAMELOG_LIMIT || fwrite(line, 1, n, file) != (size_t)n) goto done;
            used += n;
            pthread_mutex_lock(&fl.mu);
        }
        pthread_mutex_unlock(&fl.mu);
        if (file && fflush(file)) goto done;
        pthread_mutex_lock(&fl.mu);
    }
    pthread_mutex_unlock(&fl.mu);
done:
    if (file) fclose(file);
    return NULL;
}
static u64 fl_sched(void) {
    char buf[160];
    ssize_t n = fl.fd < 0 ? -1 : pread(fl.fd, buf, sizeof buf - 1, 0);
    if (n <= 0) return UINT64_MAX;
    buf[n] = 0;
    char *p, *q;
    strtoull(buf, &p, 10);
    u64 v = strtoull(p, &q, 10);
    return q == p ? UINT64_MAX : v;
}
static u64 fl_diff(u64 a, u64 b) {
    return a == UINT64_MAX || a < b ? UINT64_MAX : a-b;
}
static bool fl_slow(u64 id, u64 gap) {
    if (gap <= 55000000) return false;
    u64 a[61];
    int n = 0;
    for (u64 j = 1; j < id && j <= 61; j++) {
        u64 x = fl_ring[(id-j) % CPU_FRAMELOG_RING].v[CPU_FRAMELOG_FRAME];
        int i = n++;
        while (i && a[i-1] > x) { a[i] = a[i-1]; i--; }
        a[i] = x;
    }
    return !n || gap > .8 * (a[n/2] + a[(n-1)/2]);
}
void fl_gpu(u64 stamp, u64 ns) {
    pthread_mutex_lock(&fl.mu);
    FlRow *r = &fl_ring[stamp % CPU_FRAMELOG_RING];
    if (stamp && !fl.stop && r->id == stamp && r->v[CPU_FRAMELOG_GPU] == UINT64_MAX) {
        r->v[CPU_FRAMELOG_GPU] = ns;
        fl_sample(r, CPU_FRAMELOG_GPU);
    } else if (!fl.stop && stamp == atomic_load(&fl_serial) + 1) {
        fl.gpu_id = stamp;
        fl.gpu_ns = ns;
    }
    pthread_mutex_unlock(&fl.mu);
}
static void fl_present(void) {
    static _Thread_local int tid;
    if (!tid) tid = (int)syscall(SYS_gettid);
    pthread_mutex_lock(&fl.mu);
    if (fl.stop) { pthread_mutex_unlock(&fl.mu); return; }
    u64 now = fl_now(), cpu = fl_clock(CLOCK_THREAD_CPUTIME_ID);
    bool same = fl.tid == tid;
    if (!same) {
        if (fl.fd >= 0) close(fl.fd);
        char path[80];
        snprintf(path, sizeof path, "/proc/self/task/%d/schedstat", tid);
        fl.fd = open(path, O_RDONLY | O_CLOEXEC);
        fl.tid = tid;
    }
    struct rusage usage;
    u64 fault = getrusage(RUSAGE_THREAD, &usage) ? UINT64_MAX : (u64)usage.ru_majflt;
    u64 runq = fl_sched(), audio = snd_underruns ? snd_underruns(NULL) : UINT64_MAX;
    FlRow row = { .at = now, .tid = tid };
    u64 *v = row.v;
    for (int k = CPU_FRAMELOG_PIPE; k <= CPU_FRAMELOG_KEY; k++)
        if (k != CPU_FRAMELOG_FAULT) v[k] = atomic_exchange_explicit(&fl_counts[k], 0, memory_order_relaxed);
    v[CPU_FRAMELOG_FRAME] = now - fl.last;
    v[CPU_FRAMELOG_CPU] = same ? fl_diff(cpu, fl.cpu) : UINT64_MAX;
    v[CPU_FRAMELOG_RUNQ] = same ? fl_diff(runq, fl.runq) : UINT64_MAX;
    v[CPU_FRAMELOG_FAULT] = same ? fl_diff(fault, fl.fault) : UINT64_MAX;
    v[CPU_FRAMELOG_AUDIO] = fl_diff(audio, fl.audio);
    v[CPU_FRAMELOG_SYNC] = same ? fl_sync : UINT64_MAX;
    v[CPU_FRAMELOG_JIT] = same ? fl_jit : UINT64_MAX;
    v[CPU_FRAMELOG_BLOCKS] = same ? fl_blocks : UINT64_MAX;
    fl_sync = fl_jit = fl_blocks = 0;
    fl.cpu = cpu; fl.runq = runq; fl.fault = fault; fl.audio = audio;
    if (fl.last) {
        row.id = atomic_fetch_add(&fl_serial, 1) + 1;
        v[CPU_FRAMELOG_GPU] = fl.gpu_id == row.id ? fl.gpu_ns : UINT64_MAX;
        row.slow = fl_slow(row.id, now - fl.last);
        u64 click = atomic_load(&fl_mouse_at);
        row.click = click && now - click <= 500000000;
        fl_ring[row.id % CPU_FRAMELOG_RING] = row;
        fl_n[row.slow]++;
        if (row.slow) fl_n[2 + row.click]++;
        for (int k = 0; k < CPU_FRAMELOG_COUNT; k++) fl_sample(&row, k);
        if (row.slow && (!fl.trigger || now - fl.trigger >= 2000000000) && !fl.pending) {
            if (!fl.started) fl.started = !pthread_create(&fl.writer, NULL, fl_writer, NULL);
            if (fl.started) fl.pending = fl.trigger = now;
        }
        if (fl.pending && (fl.pending == now || now >= fl.pending + 1000000000)) pthread_cond_signal(&fl.cv);
    } else fl.gpu_id = 0;
    fl.last = now;
    pthread_mutex_unlock(&fl.mu);
}
void fl_finish(FILE *out) {
    pthread_mutex_lock(&fl.mu);
    if (fl.stop) { pthread_mutex_unlock(&fl.mu); return; }
    fl.stop = true;
    pthread_cond_signal(&fl.cv);
    if (fl.fd >= 0) close(fl.fd);
    pthread_mutex_unlock(&fl.mu);
    if (fl.started) pthread_join(fl.writer, NULL);
    fprintf(out, "FRAMELOG median~ normal=%llu slow=%llu slow_no_mouse=%llu slow_mouse=%llu (- = thiếu)\n",
        (unsigned long long)fl_n[0], (unsigned long long)fl_n[1], (unsigned long long)fl_n[2], (unsigned long long)fl_n[3]);
    double delta[CPU_FRAMELOG_COUNT] = {0};
    for (int k = 0; k < CPU_FRAMELOG_COUNT; k++) {
        double m[4];
        fprintf(out, "%s", fl_names[k]);
        for (int g = 0; g < 4; g++) {
            m[g] = fl_median(g, k);
            if (m[g] < 0) fprintf(out, " -");
            else fprintf(out, " %.4f", m[g] / (fl_ms(k) ? 1e6 : 1));
        }
        fputc('\n', out);
        if (k && (fl_ms(k) || k == CPU_FRAMELOG_JIT) && m[0] >= 0 && m[1] >= 0)
            delta[k] = (m[1] - m[0]) / 1e6;
    }
    fprintf(out, "FRAMELOG tăng ms (có thể chồng lấp)");
    for (;;) {
        int best = 0;
        for (int k = 1; k < CPU_FRAMELOG_COUNT; k++) if (delta[k] > delta[best]) best = k;
        if (!best) break;
        fprintf(out, " %s=+%.3f", fl_names[best], delta[best]);
        delta[best] = 0;
    }
    fputc('\n', out);
}
