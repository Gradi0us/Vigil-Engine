// Nhịp khung: sổ khung, nhịp trình và nhạc trưởng của ../core/nhip.c nối vào engine, cùng việc xếp luồng của khung lên nhân lớn.
//
//   Sổ sai thì chỉ chậm, không bao giờ sai hình: không nơi nào được dựa vào các số ở đây để quyết định đúng sai.
//   Nhạc trưởng chỉ đụng công tắc đổi được giữa chừng mà người dùng chưa đặt tay. Mỗi công tắc được thử ở trạng thái NGƯỢC với mặc định,
//   nên nó vừa tìm ra lớp nên bật, vừa tìm ra lớp đang bật mà máy này lại lỗ.
#define _GNU_SOURCE
#include "toi_uu.h"
#include "bo_nho.h"
#include "../core/nhip.h"
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <sys/resource.h>
#include <math.h>
#include <stdarg.h>
#include <sched.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>

extern char vg_root[1024];
// Phép thử nhạc trưởng liên kết tệp này không kèm bo_nho.c
#pragma weak timing_present
#pragma weak ram_frame
#pragma weak ram_slot
#pragma weak ram_watch
#pragma weak ram_pressure

// ---- đồng hồ chung ----
static u64 hz;
#ifdef VIGIL_TEST_CLOCK
extern u64 test_ticks; // tests/nhac_thu.c tự vặn đồng hồ
#endif
static inline u64 ticks(void) {
#if defined(VIGIL_TEST_CLOCK)
    return test_ticks;
#elif defined(__aarch64__)
    u64 v; __asm__ volatile("mrs %0, cntvct_el0" : "=r"(v)); return v; // không isb: lệch vài chục ns không hại gì ở đây
#else
    struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (u64)t.tv_sec * 1000000000ull + (u64)t.tv_nsec;
#endif
}
static u64 to_ticks(u64 ns) { return hz == 1000000000 ? ns : (u64)((u128)ns * hz / 1000000000); }
static i64 mono(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000000000ll + t.tv_nsec; }
static double to_ms(u64 t) { return (double)t * 1000 / (double)hz; }

// ---- sổ khung ----
static _Alignas(64) u8 book[sizeof(nhip_ledger)];
static nhip_ledger *led;
static _Atomic u64 frame_no;            // khung đang mở
static _Atomic u64 submits, all_submits; // của khung đang mở, và của cả lần chạy
__attribute__((constructor)) static void book_open(void) {
#if defined(__aarch64__) && !defined(VIGIL_TEST_CLOCK)
    __asm__ volatile("mrs %0, cntfrq_el0" : "=r"(hz));
#endif
    if (!hz) hz = 1000000000;
    led = nhip_create(book, sizeof book, hz);
}

// Thống kê cả lần chạy. Bảng đếm theo thang log, mỗi nấc rộng 2,2%, để có 1% thấp mà không phải giữ mọi khung
enum { BINS = 640, WARM = 30 };
static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static u32 bins[BINS]; static double bin_ms[BINS];
static struct { u64 n, subs; double ms, sq, step, wait, busy; u64 busy_n; } sum;
static double last_ms, avg_ms, avg_wait, avg_busy; // trung bình trượt chừng 32 khung
static u64 last_at;

static void tally(double ms, double wait, double busy, u64 subs) {
    int b = (int)((log2(ms < .001 ? .001 : ms) + 10) * 32); b = b < 0 ? 0 : b >= BINS ? BINS - 1 : b;
    bins[b]++; bin_ms[b] += ms;
    sum.n++; sum.ms += ms; sum.sq += ms * ms; sum.wait += wait; sum.subs += subs; if (last_ms > 0) sum.step += fabs(ms - last_ms);
    if (busy > 0) { sum.busy += busy; sum.busy_n++; }
    const double k = sum.n < 32 ? 1.0 / (double)sum.n : 1.0 / 32, cap = sum.n > 8 && ms > 4 * avg_ms ? 4 * avg_ms : ms; // khung nạp cảnh không được kéo lệch trung bình
    avg_ms += k * (cap - avg_ms); avg_wait += k * (wait - avg_wait); avg_busy += k * (busy - avg_busy);
    last_ms = ms;
}

// ---- nhân lớn, nhân nhỏ ----
static cpu_set_t big_cpus; static bool have_big;
static long read_long(const char *path) { FILE *f = fopen(path, "re"); long v = -1; if (f) { if (fscanf(f, "%ld", &v) != 1) v = -1; fclose(f); } return v; }
static void cores_probe(void) {
    const char *base = getenv("VIGIL_CPU_DIR"); // để thử với bộ nhân giả
    if (!base) base = "/sys/devices/system/cpu";
    long cap[CPU_SETSIZE]; int n = 0; long lo = 0, hi = 0;
    for (; n < CPU_SETSIZE; n++) {
        char p[512];
        snprintf(p, sizeof p, "%s/cpu%d/cpu_capacity", base, n); cap[n] = read_long(p);
        if (cap[n] <= 0) { snprintf(p, sizeof p, "%s/cpu%d/cpufreq/cpuinfo_max_freq", base, n); cap[n] = read_long(p); }
        if (cap[n] <= 0) break; // máy ảo và phần lớn PC không khai: coi mọi nhân như nhau
        if (!lo || cap[n] < lo) lo = cap[n];
        if (cap[n] > hi) hi = cap[n];
    }
    CPU_ZERO(&big_cpus);
    if (n < 2 || lo * 10 > hi * 8) return; // chênh dưới 20% thì không có lớn nhỏ
    for (int i = 0; i < n; i++) if (cap[i] * 2 > lo + hi) CPU_SET(i, &big_cpus);
    have_big = CPU_COUNT(&big_cpus) > 0;
}
typedef struct { u32 size, policy; u64 flags; i32 nice; u32 prio; u64 runtime, deadline, period; u32 util_min, util_max; } SchedAttr;
enum { KEEP_ALL = 0x18, UTIL_MIN = 0x20 }; // SCHED_FLAG_KEEP_ALL, SCHED_FLAG_UTIL_CLAMP_MIN
#if defined(__ANDROID__)
static bool clamp_min(int tid, u32 v) { (void)tid; (void)v; return false; } // bộ lọc lời gọi nhân của Android có thể giết app vì sched_setattr: chỉ dùng xếp nhân
#else
static bool clamp_min(int tid, u32 v) { SchedAttr a = { .size = sizeof a, .flags = KEEP_ALL | UTIL_MIN, .util_min = v }; return syscall(SYS_sched_setattr, tid, &a, 0) == 0; }
#endif
static _Atomic unsigned core_epoch;
// ---- Chọn vai và nhân. Các hàm này chỉ dùng dữ liệu đầu vào. ----
enum Role { GAME, WORKER, BACKGROUND, MAIN, HEAVY, FREE }; // FREE: hệ thống không cho đọc danh sách nhân, để yên
typedef struct { int current, pending; unsigned changes; } Choice;
typedef struct { int count, tier[CPU_SETSIZE]; } Tiers;
typedef struct { cpu_set_t main, wide, strong, worker, background; } Masks; // main: nhân mạnh nhất; wide: chỗ né khi nhân ấy bị hệ thống chiếm; strong: các nhân mạnh kế tiếp cho luồng nặng

static Tiers tiers_of(const double *power, int n) {
    Tiers t = {0};
    for (;;) {
        double peak = 0;
        for (int i = 0; i < n; i++) if (!t.tier[i] && power[i] > peak) peak = power[i];
        if (!peak) break;
        t.count++;
        for (int i = 0; i < n; i++) if (!t.tier[i] && power[i] * 10 > peak * 9) t.tier[i] = t.count;
    }
    return t;
}
static void nominate(Choice *c, int next) {
    if (next < 0 || next == c->current) c->pending = -1;
    else if (next != c->pending) c->pending = next;
    else {
        if (c->current >= 0) c->changes++;
        c->current = next;
        c->pending = -1;
    }
}
// Xếp hạng theo sức nhân máy khai, không theo xung đang chạy: nhân đỉnh có đệm lớn và IPC cao hơn hẳn,
// hạ xung vì nóng nó vẫn nhanh hơn nhân giữa (đo trên C1: mã đọc bộ nhớ và rẽ nhánh nhanh gấp 1,6 đến 2 lần).
static int strongest_cpu(const double *power, int n) {
    int best = 0;
    for (int i = 1; i < n; i++) if (power[i] > power[best]) best = i;
    return best;
}
typedef struct { int tid; u64 ns; } Winner;
static void compete(Winner *w, enum Role role, int tid, u64 ns) {
    if (role != GAME || !ns || ns < w->ns) return;
    w->tid = ns == w->ns ? -1 : tid;
    w->ns = ns;
}
static bool make_masks(Masks *m, const Tiers *t, int n, int cpu) {
    if (n < 4 || n > CPU_SETSIZE || t->count < 2 || t->tier[cpu] >= t->count) return false;
    memset(m, 0, sizeof *m);
    int top = t->tier[cpu], count = 0;
    for (int i = 0; i < n; i++) count += t->tier[i] == top;
    const int low = count == 1 && top + 1 < t->count ? top + 1 : top; // một nhân đỉnh + tầng vừa + tầng yếu: việc nền chỉ ở tầng yếu
    for (int i = 0; i < n; i++) {
        if (t->tier[i] == top || (count == 1 && t->tier[i] == top + 1)) CPU_SET(i, &m->wide);
        if (count == 1 ? i == cpu : t->tier[i] == top) CPU_SET(i, &m->main); // nhiều nhân mạnh ngang nhau thì để hệ thống tự chọn
        if (i != cpu) CPU_SET(i, &m->worker);
        if (t->tier[i] > low) CPU_SET(i, &m->background);
    }
    m->strong = m->wide;
    CPU_CLR(cpu, &m->strong);
    return true;
}
static const cpu_set_t *role_mask(const Masks *m, enum Role role, bool loading, bool reserved) {
    if (role == FREE) return NULL;
    if (role == BACKGROUND) return loading ? NULL : &m->background;
    if (role == MAIN) return &m->main;
    if (role == HEAVY && CPU_COUNT(&m->strong)) return &m->strong;
    return reserved ? &m->worker : NULL;
}

// ---- Mỗi luồng tự đăng ký, khóa giữ tid còn sống trong lúc lấy mẫu. ----
typedef struct Member {
    struct Member *next;
    int tid, old_nice;
    enum Role role;
    cpu_set_t old, applied;
    u64 previous, spent; // spent: ns CPU trong kỳ đo vừa rồi
    i64 strong_until;
    bool sampled, heavy, moved, lowered, clamped;
} Member;
static pthread_mutex_t role_mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_key_t member_key;
static bool key_ok;
static __thread Member *mine;
static Member *members;
static cpu_set_t initial;
static bool have_initial, running, active, loading, requested;
static i64 crowded_until; // nhân đỉnh đang bị việc khác giành: cho luồng chính sang nhân mạnh kế tiếp tới lúc này
static _Atomic unsigned moved_count;
static _Atomic i64 shown_at;
static Choice primary = {-1,-1,0};
static int fastest = -1;
static Masks masks;
static char tier_text[256] = "-";

static void position(Member *r);
static void forget_member(void *p) {
    Member *r = p;
    pthread_mutex_lock(&role_mu);
    Member **link = &members;
    while (*link != r) link = &(*link)->next;
    *link = r->next;
    if (r->moved) atomic_fetch_sub(&moved_count, 1);
    if (primary.current == r->tid) {
        primary.current = -1;
        if (active) for (Member *other = members; other; other = other->next) position(other);
    }
    if (primary.pending == r->tid) primary.pending = -1;
    pthread_mutex_unlock(&role_mu);
    mine = NULL;
    free(r);
}
static void key_init(void) { key_ok = !pthread_key_create(&member_key, forget_member); }

static void move_member(Member *r, const cpu_set_t *mask) {
    cpu_set_t set;
    if (mask) {
        CPU_AND(&set, &r->old, mask);
        if (!CPU_COUNT(&set) || CPU_EQUAL(&set, &r->old)) mask = NULL;
    }
    if (!mask && !r->moved) return;
    if (!mask) set = r->old;
    if (r->moved && mask && CPU_EQUAL(&set, &r->applied)) return;
    if (sched_setaffinity(r->tid, sizeof set, &set)) return;
    if (!r->moved) atomic_fetch_add(&moved_count, 1);
    else if (!mask) atomic_fetch_sub(&moved_count, 1);
    r->moved = mask != NULL;
    r->applied = set;
}
static void position(Member *r) {
    enum Role role = r->tid == primary.current ? MAIN : r->role == GAME && r->heavy ? HEAVY : r->role;
    if (role == GAME && r->strong_until && mono() < r->strong_until) role = HEAVY; // nhân đỉnh vẫn dành cho luồng chính
    bool enable = active && r->role != FREE;
    const cpu_set_t *mask = role_mask(&masks, role, loading, primary.current >= 0);
    if (role == MAIN && crowded_until) mask = &masks.wide;
    move_member(r, enable ? mask : NULL);
    if (enable && role == BACKGROUND && !r->lowered) {
        errno = 0;
        r->old_nice = getpriority(PRIO_PROCESS, r->tid);
        if (!errno && r->old_nice < 5 && !setpriority(PRIO_PROCESS, r->tid, 5)) r->lowered = true;
    } else if (!enable && r->lowered) {
        setpriority(PRIO_PROCESS, r->tid, r->old_nice);
        r->lowered = false;
    }
}
static void join_role(enum Role role) {
    static pthread_once_t once = PTHREAD_ONCE_INIT;
    if (mine) return; // có việc nền cũng chạy ngay trên luồng gọi
    pthread_once(&once, key_init);
    if (!key_ok) return;
    Member *r = calloc(1, sizeof *r);
    if (!r) return;
    r->tid = (int)syscall(SYS_gettid);
    r->role = role;
    if (pthread_setspecific(member_key, r)) { free(r); return; }
    pthread_mutex_lock(&role_mu);
    if (!have_initial && !moved_count) have_initial = !sched_getaffinity(0, sizeof initial, &initial);
    if (have_initial && (active || moved_count)) sched_setaffinity(0, sizeof initial, &initial);
    if (sched_getaffinity(0, sizeof r->old, &r->old)) r->role = FREE;
    r->next = members;
    members = mine = r;
    if (active) position(r);
    pthread_mutex_unlock(&role_mu);
}
// Chỉ biết ai tới cuối khi nhóm vừa xong. Giữ nhân cho lượt tiếp, không ghim vĩnh viễn.
void role_last(void) {
    if (!mine || !opt_on(OPT_SYNC_ROLE)) return;
    pthread_mutex_lock(&role_mu);
    if (active && mine->role == GAME && mine->tid != primary.current) {
        i64 now = mono();
        bool first = mine->strong_until <= now;
        mine->strong_until = now + 50000000;
        if (first) { position(mine); opt_count(OPT_SYNC_TAIL, 0); }
    }
    pthread_mutex_unlock(&role_mu);
}
void core_child(void) { join_role(GAME); }
void role_background(void) { join_role(BACKGROUND); }
void role_worker(void) { join_role(WORKER); }

static void release_core(Member *r) {
    if (r->clamped) clamp_min(r->tid, 0);
    r->clamped = false;
    move_member(r, NULL);
}
static void core_follow(void) {
    static __thread bool tried;
    static __thread unsigned seen;
    const bool want = opt_on(OPT_SYNC_CORE) && !opt_on(OPT_SYNC_ROLE);
    unsigned epoch = atomic_load_explicit(&core_epoch, memory_order_relaxed);
    if (want == tried && epoch == seen) return;
    tried = want; seen = epoch;
    if (opt_on(OPT_SYNC_ROLE)) return;
    if (want && !mine) role_worker();
    if (!mine) return;
    pthread_mutex_lock(&role_mu);
    if (!active && !opt_on(OPT_SYNC_ROLE) && mine->role != FREE) {
        static pthread_once_t once = PTHREAD_ONCE_INIT;
        if (!want) release_core(mine);
        else {
            pthread_once(&once, cores_probe);
            if (have_big) {
                mine->clamped = clamp_min(0, 700);
                if (!mine->clamped) move_member(mine, &big_cpus);
                if (mine->clamped || mine->moved) opt_count(OPT_SYNC_CORE, 0);
            }
        }
    }
    pthread_mutex_unlock(&role_mu);
}

static int probe_roles(double *power, Tiers *tiers) {
    const char *base = getenv("VIGIL_CPU_DIR");
    if (!base) base = "/sys/devices/system/cpu";
    int n = 0;
    bool use_freq = false;
    double max[CPU_SETSIZE];
    for (; n < CPU_SETSIZE; n++) {
        char path[512];
        snprintf(path, sizeof path, "%s/cpu%d/cpu_capacity", base, n);
        power[n] = (double)read_long(path);
        snprintf(path, sizeof path, "%s/cpu%d/cpufreq/cpuinfo_max_freq", base, n);
        max[n] = (double)read_long(path);
        if (power[n] <= 0 && max[n] <= 0) break;
        if (power[n] <= 0) use_freq = true;
    }
    for (int i = 0; i < n; i++) {
        if (use_freq) power[i] = max[i];
        if (power[i] <= 0) return 0;
    }
    *tiers = tiers_of(power, n);
    return n;
}
// ns luồng đã sẵn sàng chạy mà phải xếp hàng đợi nhân
static u64 queue_ns(int tid) {
    char path[64]; unsigned long long run = 0, wait = 0;
    snprintf(path, sizeof path, "/proc/self/task/%d/schedstat", tid);
    FILE *f = fopen(path, "re");
    if (!f) return 0;
    if (fscanf(f, "%llu %llu", &run, &wait) != 2) wait = 0;
    fclose(f);
    return wait;
}
// Chờ quá 1/8 thời gian thì nới sang các nhân mạnh trong 5 giây rồi thử ghim lại
static bool crowded(u64 waited, i64 span) { return waited > (u64)span / 8; }
// Các luồng nặng nhất sau luồng chính, nhiều nhất bằng số nhân mạnh còn lại. Vào từ 35%, ra dưới 20%, để không đổi chỗ liên tục
static void pick_heavy(i64 span, int room) {
    for (Member *r = members; r; r = r->next)
        if (r->role != GAME || r->tid == primary.current || r->spent * 100 < (u64)span * (r->heavy ? 20 : 35)) r->heavy = false; else r->heavy = true;
    for (;;) {
        int count = 0; Member *least = NULL;
        for (Member *r = members; r; r = r->next) if (r->heavy) { count++; if (!least || r->spent < least->spent) least = r; }
        if (count <= room) break;
        least->heavy = false;
    }
}
static void sample_threads(bool first, i64 span) {
    Winner winner = {-1,0};
    for (Member *r = members; r; r = r->next) if (r->role == GAME) {
        r->spent = 0;
        struct timespec t;
        clockid_t clock = (clockid_t)(~(u32)r->tid << 3 | 6);
        if (clock_gettime(clock, &t)) { r->sampled = false; continue; }
        u64 ns = t.tv_sec * 1000000000ull + t.tv_nsec;
        if (!first && r->sampled && ns > r->previous) { r->spent = ns - r->previous; compete(&winner, r->role, r->tid, r->spent); }
        r->previous = ns;
        r->sampled = true;
    }
    nominate(&primary, winner.tid);
    pick_heavy(span, CPU_COUNT(&masks.strong));
    static int queue_tid = -1; static u64 queue_was;
    const u64 queued = primary.current >= 0 ? queue_ns(primary.current) : 0;
    const i64 now = mono();
    if (!first && queue_tid == primary.current && queued > queue_was && crowded(queued - queue_was, span)) crowded_until = now + 5000000000ll;
    else if (now >= crowded_until) crowded_until = 0;
    queue_tid = primary.current; queue_was = queued;
    if (!first) opt_count(OPT_SYNC_ROLE, 0);
}
static void stop_roles(void) {
    active = false;
    primary.current = primary.pending = -1; crowded_until = 0;
    for (Member *r = members; r; r = r->next) position(r);
    atomic_fetch_add(&core_epoch, 1);
}
static void *role_loop(void *unused) {
    (void)unused;
    double power[CPU_SETSIZE] = {0};
    Tiers tiers = {0};
    role_background();
    int n = probe_roles(power, &tiers);
    pthread_mutex_lock(&role_mu);
    size_t used = 0;
    for (int k = 1; k <= tiers.count && used < sizeof tier_text; k++) {
        int size = 0;
        for (int i = 0; i < n; i++) size += tiers.tier[i] == k;
        used += snprintf(tier_text + used, sizeof tier_text - used, "%s%d", k == 1 ? "" : "+", size);
    }
    if (n >= 4 && tiers.count >= 2) { fastest = strongest_cpu(power, n); make_masks(&masks, &tiers, n, fastest); }
    i64 sample_at = 0;
    while (opt_on(OPT_SYNC_ROLE) && n >= 4 && tiers.count >= 2) {
        i64 now = mono();
        bool update = false;
        if (!active) sample_at = 0;
        if (now >= sample_at) {
            sample_threads(!active, sample_at ? now - sample_at + 1000000000ll : 1000000000ll);
            sample_at = now + 1000000000ll;
            update = true;
        }
        if (opt_on(OPT_SYNC_TAIL)) for (Member *r = members; r; r = r->next)
            if (r->strong_until && now >= r->strong_until) {
                r->strong_until = 0;
                position(r);
            }
        bool idle = now - atomic_load(&shown_at) >= 400000000;
        if (update || loading != idle) {
            loading = idle;
            active = true;
            for (Member *r = members; r; r = r->next) position(r);
        }
        pthread_mutex_unlock(&role_mu);
        struct timespec delay = {0, 50000000};
        nanosleep(&delay, NULL);
        pthread_mutex_lock(&role_mu);
    }
    if (active) stop_roles();
    running = false;
    pthread_mutex_unlock(&role_mu);
    return NULL;
}
void role_refresh(void) {
    pthread_mutex_lock(&role_mu);
    if (!opt_on(OPT_SYNC_ROLE)) {
        if (active) stop_roles();
        else if (requested) atomic_fetch_add(&core_epoch, 1);
        requested = false;
    } else if (have_initial && !requested) {
        requested = true;
        if (!active) for (Member *r = members; r; r = r->next) release_core(r);
        if (!running) {
            pthread_t thread;
            running = !pthread_create(&thread, NULL, role_loop, NULL);
            if (running) pthread_detach(thread); else requested = false;
        }
    }
    pthread_mutex_unlock(&role_mu);
}

// ---- nhạc trưởng ----
static nt_conductor lead;
static int knob_of[NT_KNOBS], knob_n;
static bool lead_ready, lead_quiet;
static u32 lead_on; static u64 lead_seen; static double calm_ms; static u32 drift;
static char exe_path[1024], gpu_name[128] = "chua-ro", memo_path[1400], log_path[1400];
static const char LEAD_VERSION[] = "nhac-truong 1";

static u64 mix(u64 h, const void *p, size_t n) { for (const u8 *b = p; n--; b++) h = (h ^ *b) * 0x100000001b3ull; return h; }
static u64 exe_hash(void) { // đầu, đuôi và cỡ tệp là đủ phân biệt, khỏi đọc cả tệp vài trăm MB
    u64 h = 0xcbf29ce484222325ull; FILE *f = fopen(exe_path, "re"); u8 b[4096];
    if (!f) return mix(h, exe_path, strlen(exe_path));
    size_t n; int k = 0;
    while (k++ < 64 && (n = fread(b, 1, sizeof b, f))) h = mix(h, b, n);
    if (!fseek(f, 0, SEEK_END)) { long size = ftell(f); h = mix(h, &size, sizeof size); if (size > (long)sizeof b && !fseek(f, -(long)sizeof b, SEEK_END) && (n = fread(b, 1, sizeof b, f))) h = mix(h, b, n); }
    fclose(f);
    return h;
}
static void say(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
static void say(const char *fmt, ...) {
    char s[512]; va_list v; va_start(v, fmt); vsnprintf(s, sizeof s, fmt, v); va_end(v);
    FILE *f = *log_path ? fopen(log_path, "ae") : NULL;
    if (f) { char t[32]; time_t now = time(NULL); struct tm m; localtime_r(&now, &m); strftime(t, sizeof t, "%Y-%m-%d %H:%M:%S", &m); fprintf(f, "%s  %s\n", t, s); fclose(f); }
    if (!lead_quiet) fprintf(stderr, "vigil: nhạc trưởng: %s\n", s);
}
static const char *const word[] = { "chua", "dao", "giu", "hai" }; // đảo: trạng thái ngược mặc định tốt hơn. giữ: để nguyên mặc định. hại: đảo thì chậm hẳn
static const char *knob_name(int i) { const char *n; opt_info(knob_of[i], &n, NULL, NULL); return n; }
static bool knob_def(int i) { bool d; opt_info(knob_of[i], NULL, &d, NULL); return d; }

static void memo_save(void) {
    if (!*memo_path) return;
    char tmp[1420]; snprintf(tmp, sizeof tmp, "%s.moi", memo_path);
    FILE *f = fopen(tmp, "we"); if (!f) return;
    fprintf(f, "%s\n# %s\n# GPU %s\n", LEAD_VERSION, exe_path, gpu_name);
    for (int i = 0; i < knob_n; i++) if (lead.verdict[i] != NT_UNTRIED) fprintf(f, "%s %s %.4f %lld\n", knob_name(i), word[lead.verdict[i]], lead.gain[i], (long long)time(NULL));
    if (fclose(f) || rename(tmp, memo_path)) unlink(tmp);
}
static int memo_load(void) {
    FILE *f = fopen(memo_path, "re"); char s[1200], name[64], w[16]; double g; long long at; int got = 0;
    if (!f) return 0;
    if (fgets(s, sizeof s, f) && !strncmp(s, LEAD_VERSION, sizeof LEAD_VERSION - 1))
        while (fgets(s, sizeof s, f)) {
            if (*s == '#' || sscanf(s, "%63s %15s %lf %lld", name, w, &g, &at) != 4 || !isfinite(g)) continue;
            if (time(NULL) - at > 30 * 86400ll) continue; // driver và bản engine đã đổi: hỏi lại
            for (int i = 0; i < knob_n; i++) if (!strcmp(knob_name(i), name)) for (int v = NT_ON; v <= NT_HARMFUL; v++) if (!strcmp(word[v], w)) { nt_preset(&lead, i, v, g); got++; }
        }
    fclose(f);
    return got;
}
static void lead_apply(u32 on) {
    for (int i = 0; i < knob_n; i++) if ((on ^ lead_on) >> i & 1) atomic_store_explicit(&vg_opt[knob_of[i]], (u8)(knob_def(i) ^ (on >> i & 1)), memory_order_relaxed);
    lead_on = on;
}
static void lead_begin(void) {
    lead_ready = true;
    // Nhịp trình không làm khung ngắn đi, dựng pipeline nền và đọc trước tệp chỉ tác động lúc nạp cảnh: phép đo A B B A không thấy được, nên không đưa vào.
    static const int never[] = { OPT_SYNC_ROLE, OPT_SYNC_PACE, OPT_GPU_ASYNC, OPT_IO_AHEAD };
    for (int pass = 0; pass < 2; pass++) // lớp đang tắt được thử trước: đó là chỗ còn có thể được thêm
        for (int k = 0; k < OPT_COUNT && knob_n < NT_KNOBS; k++) {
            bool def, live, skip = false; opt_info(k, NULL, &def, &live);
            for (size_t i = 0; i < sizeof never / sizeof *never; i++) skip |= never[i] == k;
            if (!live || skip || opt_pinned(k) || def != pass) continue;
            if (def && !atomic_load(&vg_opt_hits[k])) continue; // đang bật mà chương trình này không dùng tới: thử chỉ tốn thời gian
            knob_of[knob_n++] = k;
        }
    lead_quiet = !getenv("VIGIL_LEAD_LOG");
    nt_config cfg = nt_defaults();
    nt_init(&lead, knob_n, cfg);
    lead.strikes_needed = 2; // máy thật có lúc bận việc khác
    if (*exe_path && *vg_root) {
        char dir[1100]; snprintf(dir, sizeof dir, "%s/ProgramData", vg_root); mkdir(dir, 0755);
        snprintf(dir, sizeof dir, "%s/ProgramData/Vigil", vg_root); mkdir(dir, 0755);
        snprintf(dir, sizeof dir, "%s/ProgramData/Vigil/nhip", vg_root); mkdir(dir, 0755);
        snprintf(memo_path, sizeof memo_path, "%s/%016llx.txt", dir, (unsigned long long)mix(exe_hash(), gpu_name, strlen(gpu_name)));
        snprintf(log_path, sizeof log_path, "%s/nhat-ky.txt", dir);
        struct stat st; if (!stat(log_path, &st) && st.st_size > 1 << 20) { char old[1420]; snprintf(old, sizeof old, "%s.cu", log_path); rename(log_path, old); }
    }
    const int known = memo_load();
    say("%s trên %s: %d công tắc, %d đã biết từ lần trước", exe_path, gpu_name, knob_n, known);
    for (int i = 0; i < knob_n; i++) if (lead.verdict[i] == NT_ON) say("%s: %s ngay (lần trước đo được khung ngắn đi %.1f%%)", knob_name(i), knob_def(i) ? "tắt" : "bật", 100 * lead.gain[i]);
    lead_on = 0; lead_apply(lead.on);
}
static void lead_frame(double ms) {
    if (!lead_ready) { if (++lead_seen < 120) return; lead_begin(); } // chờ qua màn hình nạp và chờ biết lớp nào đang được dùng
    if (!knob_n || ms > 250) return; // khung nạp cảnh
    opt_count(OPT_SYNC_LEAD, 0);
    const int was = lead.trying;
    const u32 on = nt_frame(&lead, ms);
    if (was >= 0 && lead.verdict[was] != NT_UNTRIED) {
        const nt_verdict v = lead.verdict[was]; const char *now = knob_def(was) ? "tắt" : "bật", *stay = knob_def(was) ? "bật" : "tắt";
        if (v == NT_ON) say("%s: từ nay %s, khung ngắn đi %.1f%%", knob_name(was), now, 100 * lead.gain[was]);
        else if (v == NT_HARMFUL) say("%s: giữ %s, vì %s thì khung dài thêm %.0f%%", knob_name(was), stay, now, -100 * lead.gain[was]);
        else say("%s: giữ %s, %s chỉ đổi khung %+.1f%%", knob_name(was), stay, now, -100 * lead.gain[was]);
        memo_save();
        if (nt_done(&lead)) say("đã thử xong %d công tắc", knob_n);
        calm_ms = 0; drift = 0;
    }
    lead_apply(on);
    if (nt_done(&lead)) { // cảnh hay nhiệt độ đổi hẳn trong một thời gian dài thì kết luận cũ có thể không còn đúng
        if (calm_ms <= 0) calm_ms = avg_ms;
        drift = avg_ms > calm_ms * 1.6 || avg_ms < calm_ms / 1.6 ? drift + 1 : 0;
        if (drift > 1800) {
            say("khung đổi từ %.1f sang %.1f ms trong thời gian dài: thử lại", calm_ms, avg_ms);
            for (int i = 0; i < knob_n; i++) if (lead.verdict[i] != NT_HARMFUL) nt_retry(&lead, i);
            lead_apply(lead.on); drift = 0; calm_ms = 0;
        }
    }
}

// ---- khe trống của khung, cho luồng dọn RAM (mem.khe) ----
// Lần chờ dài nhất của mỗi khung nằm ở đâu so với lúc trình khung trước: lấy trung bình trượt của chỗ bắt đầu, độ dài và độ lệch rồi báo trước cho khung sau.
static _Atomic i64 wait_off, wait_len;      // của khung đang mở
static double off_avg, off_dev, len_avg, len_dev;     // ns, giữ mu
static void slot_learn(i64 now) {
    const double off = (double)atomic_load(&wait_off), len = (double)atomic_exchange(&wait_len, 0), k = 1.0 / 8;
    if (len > 0) { off_dev += k * (fabs(off - off_avg) - off_dev); off_avg += k * (off - off_avg); }
    len_dev += k * (fabs(len - len_avg) - len_dev); len_avg += k * (len - len_avg);
    atomic_store(&shown_at, now); if (!ram_frame || !ram_slot) return;
    ram_frame(now);
    const double from = off_avg + off_dev, to = off_avg + len_avg - len_dev; // chỉ nhận phần gần như chắc chắn
    if (len_avg > 300e3 && to - from > 200e3) ram_slot(now + (i64)from, now + (i64)to); else ram_slot(0, 0);
}
static void slot_wait(i64 ns) { // vừa chờ xong ns
    if (ns <= atomic_load(&wait_len)) return;
    const i64 off = mono() - ns - atomic_load(&shown_at);
    atomic_store(&wait_off, off > 0 ? off : 0); atomic_store(&wait_len, ns);
}
static _Atomic bool tight;                            // máy sắp thiếu RAM: không giữ thêm khung đệm
static void pressure_changed(int level) { if (level >= 2) atomic_store(&tight, true); else if (!level) atomic_store(&tight, false); } // mở lại khi đã hết hẳn, không nhấp nháy ở mức 1

// ---- nơi trình khung gọi ----
void frame_session(const char *exe) {
    if (exe) snprintf(exe_path, sizeof exe_path, "%s", exe);
    core_child();
    pthread_mutex_lock(&role_mu);
    if (mine && mine->role != FREE) {
        mine->role = GAME;
        initial = mine->old;
        have_initial = true;
    }
    pthread_mutex_unlock(&role_mu);
    role_refresh();
}
void frame_gpu_name(const char *name) { if (name && *name) { pthread_mutex_lock(&mu); snprintf(gpu_name, sizeof gpu_name, "%s", name); for (char *s = gpu_name; *s; s++) if (*s == '\n') *s = ' '; pthread_mutex_unlock(&mu); } }
// VIGIL_AB="công_tắc[,công_tắc...]:giây" — tự tắt bật xen kẽ theo thứ tự tắt bật bật tắt ngay trong một lượt chơi, để cảnh, nhiệt và RAM
// hai bên như nhau. Bỏ một phần tư đầu mỗi đoạn. Chỉ dùng cho công tắc đọc lúc chạy, không dùng cho thứ đã nằm trong mã dịch sẵn.
static struct { int k[8], n, part, rounds; i64 span, from; double ms[2], cpu[2], all[2], all_cpu[2], g1, g2; u64 c[2], all_c[2]; i64 cpu_was; int tid; bool ready; } ab;
static void ab_set(bool on) {
    for (int i = 0; i < ab.n; i++) atomic_store_explicit(&vg_opt[ab.k[i]], on, memory_order_relaxed);
    role_refresh();
}
static void ab_frame(double ms) { // giữ mu
    if (!ab.ready) {
        ab.ready = true; char b[256]; const char *e = getenv("VIGIL_AB"); if (!e || !*e) return;
        snprintf(b, sizeof b, "%s", e); char *at = strrchr(b, ':'), *save = NULL; double sec = 6; if (at) { *at = 0; sec = atof(at + 1); }
        for (char *w = strtok_r(b, ",", &save); w && ab.n < 8; w = strtok_r(NULL, ",", &save)) { int k = opt_find(w); if (k >= 0) ab.k[ab.n++] = k; else fprintf(stderr, "AB: không có công tắc %s\n", w); }
        ab.span = (i64)((sec < .2 ? .2 : sec) * 1e9); ab.from = mono(); if (ab.n) ab_set(false);
    }
    if (!ab.n) return;
    struct timespec t; clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t);
    const i64 now = mono(), cpu = t.tv_sec * 1000000000ll + t.tv_nsec; const int tid = (int)syscall(SYS_gettid), on = ab.part == 1 || ab.part == 2;
    if (tid == ab.tid && now - ab.from > ab.span / 4 && ms < 500) { ab.ms[on] += ms; ab.cpu[on] += (double)(cpu - ab.cpu_was) * 1e-6; ab.c[on]++; }
    ab.cpu_was = cpu; ab.tid = tid;
    if (now - ab.from < ab.span) return;
    ab.from = now;
    if (++ab.part == 4) {
        ab.part = 0;
        if (ab.c[0] && ab.c[1]) {
            const double g = 1 - ab.ms[1] / (double)ab.c[1] / (ab.ms[0] / (double)ab.c[0]); ab.rounds++; ab.g1 += g; ab.g2 += g * g;
            for (int i = 0; i < 2; i++) { ab.all[i] += ab.ms[i]; ab.all_cpu[i] += ab.cpu[i]; ab.all_c[i] += ab.c[i]; }
            const double n = ab.rounds, m = ab.g1 / n, dev = n > 1 ? sqrt(fmax(0, ab.g2 - n * m * m) / (n - 1) / n) : 0;
            fprintf(stderr, "AB vòng %d: tắt %.2f ms cpu %.2f | bật %.2f ms cpu %.2f | vòng này %+.1f%% | chung %+.1f%% ± %.1f\n", ab.rounds, ab.all[0] / (double)ab.all_c[0], ab.all_cpu[0] / (double)ab.all_c[0],
                    ab.all[1] / (double)ab.all_c[1], ab.all_cpu[1] / (double)ab.all_c[1], g * 100, m * 100, dev * 200);
        }
        if (cs_samples) { fprintf(stderr, "AB khung %llu\n", (unsigned long long)sum.n); opt_counters(stderr); }
        memset(ab.ms, 0, sizeof ab.ms); memset(ab.cpu, 0, sizeof ab.cpu); memset(ab.c, 0, sizeof ab.c);
    }
    ab_set(ab.part == 1 || ab.part == 2);
}
void frame_present(void) {
    if (cs_samples && opt_on(OPT_CPU_JTIME)) {
        u64 hz = atomic_load_explicit(&jit_freq, memory_order_relaxed);
        if (hz) {
            u64 frame = atomic_fetch_add_explicit(&jit_frames, 1, memory_order_relaxed) + 1;
            if (!(frame % 120)) {
                static _Atomic u64 previous[JT_COUNT];
                double ms[JT_COUNT];
                for (int i = 0; i < JT_COUNT; i++) {
                    u64 t = atomic_load_explicit(&jit_ticks[i], memory_order_relaxed);
                    u64 old = atomic_exchange_explicit(&previous[i], t, memory_order_relaxed);
                    ms[i] = (double)(t - old) * 1000.0 / (120.0 * (double)hz);
                }
                fprintf(stderr, "JIT_WINDOW end=%llu frames=120 ms/frame build=%.6f restore=%.6f clear=%.6f link=%.6f\n",
                    (unsigned long long)frame, ms[JT_BUILD], ms[JT_RESTORE], ms[JT_CLEAR], ms[JT_LINK]);
            }
        }
    }
    if (timing_present) timing_present();
    if (!led) return;
    core_follow();
    const u64 now = ticks();
    pthread_mutex_lock(&mu);
    const u64 f = atomic_load_explicit(&frame_no, memory_order_relaxed), subs = atomic_exchange_explicit(&submits, 0, memory_order_relaxed);
    u64 v[NHIP_FIELDS];
    nhip_mark(led, f, NHIP_END, now);
    if (last_at && nhip_read(led, f, v)) {
        const double ms = to_ms(now - last_at);
        tally(ms, to_ms(v[NHIP_GPU_WAIT]), to_ms(v[NHIP_GPU_BUSY]), subs);
        if (opt_on(OPT_SYNC_LEAD)) lead_frame(ms);
        ab_frame(ms);
    }
    last_at = now;
    nhip_open(led, f + 1, now);
    slot_learn(mono());
    atomic_store_explicit(&frame_no, f + 1, memory_order_release);
    pthread_mutex_unlock(&mu);
}
void frame_wait_gpu(u64 ns) { slot_wait((i64)ns); if (led) nhip_add(led, atomic_load_explicit(&frame_no, memory_order_relaxed), NHIP_GPU_WAIT, to_ticks(ns)); }
void frame_gpu_busy(u64 ns) { if (led) nhip_add(led, atomic_load_explicit(&frame_no, memory_order_relaxed), NHIP_GPU_BUSY, to_ticks(ns)); }
void frame_submit(void) {
    core_follow();
    atomic_fetch_add_explicit(&submits, 1, memory_order_relaxed); atomic_fetch_add_explicit(&all_submits, 1, memory_order_relaxed);
    if (led) nhip_mark(led, atomic_load_explicit(&frame_no, memory_order_relaxed), NHIP_CPU_LAST, ticks());
}

// Khung đệm thêm chỉ có ích khi CPU và GPU thay nhau chờ. GPU là chỗ nghẽn (CPU ngủ chờ GPU gần hết khung) hoặc khung đã dài
// thì khung thêm chỉ nằm xếp hàng và làm điều khiển trễ đi, nên tự hạ.
int frame_depth(int wanted) {
    static bool given; static u64 since; static _Atomic bool asked;
    if (!opt_on(OPT_SYNC_BUFFER)) return wanted;
    if (ram_watch && !atomic_exchange_explicit(&asked, true, memory_order_relaxed)) ram_watch(pressure_changed);
    if (atomic_load_explicit(&tight, memory_order_relaxed) || (ram_pressure && ram_pressure() >= 2)) return wanted; // khung thêm là thêm một bộ ảnh và khối upload đang bay
    pthread_mutex_lock(&mu);
    if (sum.n >= WARM && sum.n >= since) {
        const double share = avg_ms > 0 ? avg_wait / avg_ms : 0, late = (wanted + 1) * avg_ms;
        const bool was = given;
        if (late > 100 || share > .45) given = false; else if (late < 85 && share < .30) given = true;
        since = sum.n + (was != given ? 120 : 30); // vừa đổi thì chờ số đo ổn lại
        if (given) opt_count(OPT_SYNC_BUFFER, 0);
    }
    const int d = wanted + given;
    pthread_mutex_unlock(&mu);
    return d;
}

// Khung nào vẽ xong sớm hơn nhịp chung thì giữ lại một chút, để hai lần trình cách nhau đều. Đủ tốc độ màn hình thì màn hình tự giữ nhịp, không xen vào.
i64 frame_next_time(i64 now, i64 period) {
    static nhip_pacer p; static i64 base; static u64 seen;
    if (period <= 0 || !opt_on(OPT_SYNC_PACE)) return now;
    pthread_mutex_lock(&mu);
    i64 at = now;
    const double per = (double)period * 1e-6;
    if (sum.n < WARM || avg_ms < per * 1.1 || avg_ms > 200) base = 0; // chưa biết nhịp, đủ nhịp, hoặc chậm tới mức giữ thêm chỉ hại
    else {
        const double most = avg_ms * .3 < per ? avg_ms * .3 : per; // không bao giờ quá 30% một khung, cũng không quá một nhịp màn hình
        if (!base || sum.n > seen + 8 || now - base > 3600000000000ll) { base = now; nhip_pace_init(&p, avg_ms, most); p.cushion = most * .35; }
        p.max_hold = most;
        at = base + (i64)(nhip_pace(&p, (double)(now - base) * 1e-6) * 1e6);
        if (at < now) at = now;
        if (at > now) opt_count(OPT_SYNC_PACE, (u64)(at - now) / 1000);
    }
    seen = sum.n;
    pthread_mutex_unlock(&mu);
    if (ram_slot && at - now > 200000) ram_slot(now, at); // nơi gọi sẽ ngủ tới at: khe chắc chắn
    return at;
}

void frame_report(FILE *f) {
    pthread_mutex_lock(&role_mu);
    fprintf(f, "nhip.vai: tầng %s, CHINH tid=%d, đổi luồng %u, nhân đỉnh %d\n",
            tier_text, primary.current, primary.changes, fastest);
    pthread_mutex_unlock(&role_mu);
    opt_unit(OPT_SYNC_PACE, "µs giữ khung");
    pthread_mutex_lock(&mu);
    if (sum.n) {
        double n = (double)sum.n, worst = 0, ms = 0; u64 left = sum.n / 100 ? sum.n / 100 : 1, k = left;
        for (int b = BINS; b-- && left;) if (bins[b]) { u64 t = bins[b] < left ? bins[b] : left; worst += bin_ms[b] / bins[b] * (double)t; left -= t; }
        ms = sum.ms / n;
        fprintf(f, "khung: %llu khung, %.1f FPS trung bình, %.1f FPS ở 1%% thấp, khung %.2f ms, hai khung liền nhau lệch %.2f ms\n", (unsigned long long)sum.n, 1000 / ms, 1000 * (double)k / worst, ms, sum.step / n);
        fprintf(f, "chờ nhau mỗi khung: CPU chờ GPU %.2f ms", sum.wait / n);
        if (sum.busy_n) { const double busy = sum.busy / (double)sum.busy_n; fprintf(f, ", GPU bận %.2f ms, GPU chờ CPU %.2f ms", busy, ms > busy ? ms - busy : 0); } else fprintf(f, ", GPU bận: không đo được");
        fprintf(f, "; nộp lệnh %.1f lần mỗi khung\n", (double)atomic_load(&all_submits) / (n + 1));
    }
    pthread_mutex_unlock(&mu);
}
