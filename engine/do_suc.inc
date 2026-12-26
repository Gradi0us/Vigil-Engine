// Chỉ luồng nền đo. Dấu nhận dạng không chứa xung tức thời.
typedef struct { long capacity, freq, midr; } CpuInfo;
typedef struct { int n; CpuInfo cpu[CPU_SETSIZE]; double declared[CPU_SETSIZE]; u64 key; } Hardware;
static u64 mix(u64 h, const void *p, size_t n);
static const char *cpu_dir(void) {
    const char *dir = getenv("VIGIL_CPU_DIR");
    return dir ? dir : "/sys/devices/system/cpu";
}
static long cpu_value(int i, const char *name) {
    char path[1024];
    snprintf(path, sizeof path, "%s/cpu%d/%s", cpu_dir(), i, name);
    return read_long(path);
}
static void identify(Hardware *h) {
    memset(h, 0, sizeof *h);
    long n = sysconf(_SC_NPROCESSORS_CONF);
    if (n <= 0 || n > CPU_SETSIZE) return;
    bool caps = true, freq = true;
    for (int i = 0; i < n; i++) {
        CpuInfo *c = &h->cpu[i];
        c->capacity = cpu_value(i, "cpu_capacity");
        c->freq = cpu_value(i, "cpufreq/cpuinfo_max_freq");
        c->midr = cpu_value(i, "regs/identification/midr_el1");
        if (c->capacity <= 0) caps = false;
        if (c->freq <= 0) freq = false;
    }
    h->n = (int)n;
    for (int i = 0; i < n; i++) h->declared[i] = caps ? h->cpu[i].capacity : freq ? h->cpu[i].freq : 0;
    h->key = mix(mix(0xcbf29ce484222325ull, "dosuc-1", 7), &n, sizeof n);
    h->key = mix(h->key, h->cpu, n * sizeof(CpuInfo));
}
static bool same_cluster(CpuInfo a, CpuInfo b) {
    return (a.capacity > 0 || a.freq > 0 || a.midr > 0) &&
        a.capacity == b.capacity && a.freq == b.freq && a.midr == b.midr;
}
static int representative(const Hardware *h, int i, const cpu_set_t *allowed) {
    for (int j = 0; j < h->n; j++)
        if (CPU_ISSET(j, allowed) && (i == j || same_cluster(h->cpu[i], h->cpu[j]))) return j;
    return -1;
}
static bool plausible(const Hardware *h, const double *score) {
    if (h->n < 2) return false;
    for (int i = 0; i < h->n; i++) {
        if (!isfinite(score[i]) || score[i] < 1 || score[i] > 50000) return false;
        for (int j = 0; j < i; j++) {
            double ratio = score[i] / score[j];
            if (ratio < .1 || ratio > 10) return false;
            if (same_cluster(h->cpu[i], h->cpu[j]) && ratio != 1) return false;
            if (h->declared[j] > 0) {
                double relative = ratio * h->declared[j] / h->declared[i];
                if (relative < .35 || relative > 2.85) return false;
            }
        }
    }
    return true;
}
static bool load_scores(const char *path, const Hardware *h, double *score) {
    FILE *f = fopen(path, "rbe");
    if (!f) return false;
    u64 key, check;
    size_t bytes = h->n * sizeof(double);
    bool ok = fread(&key, sizeof key, 1, f) == 1 && key == h->key &&
        fread(score, bytes, 1, f) == 1 && fread(&check, sizeof check, 1, f) == 1 &&
        check == mix(key, score, bytes) && fgetc(f) == EOF && !ferror(f) && plausible(h, score);
    fclose(f);
    return ok;
}
static void save_scores(const char *path, const Hardware *h, const double *score) {
    char tmp[1152];
    snprintf(tmp, sizeof tmp, "%s.XXXXXX", path);
    int fd = mkstemp(tmp);
    if (fd < 0) return;
    size_t bytes = h->n * sizeof(double);
    u64 check = mix(h->key, score, bytes);
    bool ok = write(fd, &h->key, sizeof h->key) == (ssize_t)sizeof h->key &&
        write(fd, score, bytes) == (ssize_t)bytes && write(fd, &check, sizeof check) == (ssize_t)sizeof check;
    if (close(fd) || !ok || rename(tmp, path)) unlink(tmp);
}
static bool overheated(void) {
    DIR *d = opendir("/sys/class/thermal");
    if (!d) return false;
    struct dirent *e;
    bool hot = false;
    while (!hot && (e = readdir(d))) {
        if (strncmp(e->d_name, "thermal_zone", 12)) continue;
        char p[512];
        snprintf(p, sizeof p, "/sys/class/thermal/%s/temp", e->d_name);
        long t = read_long(p);
        hot = t >= 80000 && t < 200000;
    }
    closedir(d);
    return hot;
}
static bool all_online(const Hardware *h) {
    for (int i = 0; i < h->n; i++) if (!cpu_value(i, "online")) return false;
    return sysconf(_SC_NPROCESSORS_ONLN) == h->n;
}
static i64 thread_time(void) {
    struct timespec t;
    if (clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t)) return -1;
    return t.tv_sec * 1000000000ll + t.tv_nsec;
}
enum { WORDS_1M = 1 << 18 };
// Một chu trình ngẫu nhiên duy nhất. Hai nhánh có tác dụng phụ khác nhau để tránh bị gộp thành chọn có điều kiện.
static double trial(const u32 *next, bool chase, i64 end, volatile u32 *sink) {
    u32 x = *sink, pos = x % WORDS_1M;
    i64 start = thread_time(), now;
    if (start < 0) return 0;
    unsigned ops = 0;
    do {
        if (chase) {
            for (int j = 0; j < 4096; j++) {
                pos = next[pos];
                if (pos & 1) *sink = x += pos;
                else x ^= pos;
            }
        } else {
            for (int j = 0; j < 4096; j++) x = (x ^ (x >> 13)) * 1664525u + 1013904223u;
        }
        ops += 4096;
        now = thread_time();
        if (now < start || mono() >= end) return 0;
    } while (now - start < 1000000);
    *sink = x ^ pos;
    return now - start > 5000000 ? 0 : ops * 1000.0 / (now - start);
}
static double bench_cpu(int cpu, const u32 *next, i64 end) {
    cpu_set_t one, got;
    CPU_ZERO(&one);
    CPU_SET(cpu, &one);
    if (sched_setaffinity(0, sizeof one, &one)) return 0;
    volatile u32 sink = 123;
    double best[2] = {0}, second[2] = {0};
    for (int k = -2; k < 3; k++) for (int j = 0; j < 2; j++) {
        if (mono() >= end) return 0;
        double v = trial(next, j == 0, end, &sink);
        if (k < 0 || !v) continue;
        if (v > best[j]) { second[j] = best[j]; best[j] = v; }
        else if (v > second[j]) second[j] = v;
    }
    if (sched_getaffinity(0, sizeof got, &got) || !CPU_EQUAL(&one, &got)) return 0;
    for (int j = 0; j < 2; j++) if (!second[j] || best[j] > 1.35 * second[j]) return 0;
    return pow(best[0], .75) * pow(best[1], .25);
}
static bool measure(const Hardware *h, double *score, i64 end) {
    cpu_set_t allowed;
    if (h->n < 2 || sched_getaffinity(0, sizeof allowed, &allowed) ||
        CPU_COUNT(&allowed) < 2 || !all_online(h) || overheated()) return false;
    int rep[CPU_SETSIZE];
    for (int i = 0; i < h->n; i++) {
        rep[i] = representative(h, i, &allowed);
        if (rep[i] < 0) return false;
    }
    // Bài đo có thể chạy xuyên lúc engine chuyển bộ cấp phát cho khách 32 bit.
    size_t bytes = WORDS_1M * sizeof(u32);
    u32 *next = (mmap)(NULL, bytes, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (next == MAP_FAILED) return false;
    next[0] = 0;
    u32 seed = 17;
    for (u32 i = 1; i < WORDS_1M; i++) {
        seed = seed * 1664525u + 1013904223u;
        u32 j = (u32)(((u64)seed * i) >> 32);
        next[i] = next[j]; next[j] = i;
    }
    bool ok = true;
    for (int i = 0; i < h->n; i++) if (rep[i] == i) {
        if (mono() >= end) { ok = false; break; }
        score[i] = bench_cpu(i, next, end);
        if (!score[i]) { ok = false; break; }
    }
    munmap(next, bytes);
    if (ok) for (int i = 0; i < h->n; i++) score[i] = score[rep[i]];
    return ok && plausible(h, score) && !overheated() && all_online(h) && mono() < end;
}
