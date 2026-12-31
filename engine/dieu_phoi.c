// Nhịp khung: sổ khung, nhịp trình và nhạc trưởng của ../core/nhip.c nối vào engine, cùng việc xếp luồng của khung lên nhân lớn.
//
//   Sổ sai thì chỉ chậm, không bao giờ sai hình: không nơi nào được dựa vào các số ở đây để quyết định đúng sai.
//   Nhạc trưởng chỉ đụng công tắc đổi được giữa chừng mà người dùng chưa đặt tay. Mỗi công tắc được thử ở trạng thái NGƯỢC với mặc định,
//   nên nó vừa tìm ra lớp nên bật, vừa tìm ra lớp đang bật mà máy này lại lỗ.
#define _GNU_SOURCE
#include "toi_uu.h"
#include "frame_log.h"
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
static long read_long(const char *path) { FILE *f = fopen(path, "re"); long v = -1; if (f) { if (fscanf(f, "%li", &v) != 1) v = -1; fclose(f); } return v; }
#include "do_suc.inc"
static double measured[CPU_SETSIZE], role_power[CPU_SETSIZE];
static u64 measured_key;
static int role_n;
static bool power_started, power_ready;
static char power_root[1024];
static void select_big(const double *power, int n) {
    double lo = 0, hi = 0;
    CPU_ZERO(&big_cpus);
    for (int i = 0; i < n; i++) {
        if (power[i] > 0 && (!lo || power[i] < lo)) lo = power[i];
        if (power[i] > hi) hi = power[i];
    }
    if (lo && lo * 10 <= hi * 8)
        for (int i = 0; i < n; i++) if (power[i] * 2 > lo + hi) CPU_SET(i, &big_cpus);
    have_big = CPU_COUNT(&big_cpus) > 0;
}
static void cores_probe(void) {
    Hardware h;
    identify(&h);
    select_big(power_ready && measured_key == h.key ? measured : h.declared, h.n);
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
typedef struct { cpu_set_t main, wide, strong, extra, worker, background; } Masks;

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
static int strongest_cpu(const double *power, int n) {
    int best = -1;
    for (int i = 0; i < n; i++) if (power[i] > 0 && (best < 0 || power[i] > power[best])) best = i;
    return best;
}
typedef struct { int tid; u64 ns; } Winner;
static void compete(Winner *w, enum Role role, int tid, u64 ns) {
    if (role != GAME || !ns || ns < w->ns) return;
    w->tid = ns == w->ns ? -1 : tid;
    w->ns = ns;
}
static bool make_masks(Masks *m, const Tiers *t, int n, int cpu) {
    memset(m, 0, sizeof *m);
    if (n > CPU_SETSIZE || cpu < 0 || cpu >= n || t->count < 2 || t->tier[cpu] != 1) return false;
    for (int i = 0; i < n; i++) if (t->tier[i] == 1) CPU_SET(i, &m->main);
    bool shared = CPU_COUNT(&m->main) > 1;
    for (int i = 0; i < n; i++) {
        int k = t->tier[i];
        if (!k) continue;
        if (k == 1 || (!shared && k == 2)) CPU_SET(i, &m->wide);
        if (k > 1) CPU_SET(i, &m->worker);
        if (k == t->count) CPU_SET(i, &m->background);
        if (shared ? k == 1 : k == 2 && k < t->count) CPU_SET(i, &m->strong);
        if (k > (shared ? 1 : 2) && k < t->count) CPU_SET(i, &m->extra);
    }
    return true;
}
static int heavy_room(const Masks *m) {
    return CPU_COUNT(&m->strong) - (CPU_COUNT(&m->main) > 1);
}
static bool local_masks(Masks *out, const double *power, int n, const cpu_set_t *allowed) {
    double local[CPU_SETSIZE] = {0};
    for (int i = 0; i < n; i++) local[i] = CPU_ISSET(i, allowed) ? power[i] : 0;
    Tiers t = tiers_of(local, n);
    return make_masks(out, &t, n, strongest_cpu(local, n));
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
    u32 guest;
    _Atomic i64 tail_at;
    cpu_set_t base; // mặt nạ do nhip.nhan hoặc luồng nộp lệnh chọn khi không dùng vai
    bool have_base, in_library;
    bool sampled, heavy, extra, moved, lowered, clamped;
    int spread; // 0 = mặc định, n = thử nhân n - 1
} Member;
static pthread_mutex_t role_mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_key_t member_key;
static bool key_ok;
static __thread Member *mine;
static Member *members;
static cpu_set_t online;
static bool have_initial, running, active, loading, requested;
// Android may narrow the process cpuset while the activity is hidden. The
// effective mask of a pinned native worker can remain narrow after promotion.
// Only repair restrictions also witnessed on the unpinned lifecycle thread.
// All state here is protected by role_mu. Nothing is added to frame_present.
static struct {
    bool paused, settling;
    int control_tid;
    cpu_set_t foreground, background;
    i64 deadline;
    unsigned resumes, recovered, deferred, timeouts;
} lifecycle;
static unsigned config_epoch;
static bool transitioning(void) { return lifecycle.paused || lifecycle.settling; }
static i64 crowded_until; // nhân đỉnh đang bị việc khác giành: cho luồng chính sang nhân mạnh kế tiếp tới lúc này

static _Atomic i64 shown_at;
static Choice primary = {-1,-1,0};
static int fastest = -1;
static Masks masks;
static _Atomic int presenter;
static int reserved_cpu = -1;
static int spread_main = -1;
static _Atomic u64 dependency;
static _Atomic bool tail_pending;
static i64 hint_expiry;
static int balance_level(void) { return atomic_load_explicit(&vg_opt[OPT_SYNC_BALANCE], memory_order_relaxed); }
static bool roles_enabled(void) { return opt_on(OPT_SYNC_ROLE) || balance_level() >= 2; }
static char tier_text[256] = "-";

static void position(Member *r);
static void forget_member(void *p) {
    Member *r = p;
    pthread_mutex_lock(&role_mu);
    Member **link = &members;
    while (*link != r) link = &(*link)->next;
    *link = r->next;

    if (atomic_load(&presenter) == r->tid) {
        int id = r->tid;
        atomic_compare_exchange_strong(&presenter, &id, 0);
    }
    if (primary.current == r->tid) {
        reserved_cpu = -1;
        primary.current = -1;
        if (active) for (Member *other = members; other; other = other->next) position(other);
    }
    if (primary.pending == r->tid) primary.pending = -1;
    pthread_mutex_unlock(&role_mu);
    mine = NULL;
    free(r);
}
static void key_init(void) { key_ok = !pthread_key_create(&member_key, forget_member); }

// Nếu hệ thống đổi tập nhân thì bỏ dấu ghim cũ. Không nhầm nhân tạm tắt với giới hạn mới.
static void observe(Member *r, const cpu_set_t *now) {
    cpu_set_t expected;
    CPU_AND(&expected, r->moved ? &r->applied : &r->old, &online);
    if (CPU_EQUAL(now, &expected)) return;
    if (r->moved && !CPU_COUNT(&expected)) {
        cpu_set_t kept;
        CPU_AND(&kept, now, &r->old);
        if (CPU_COUNT(&kept)) {
            for (int i = 0; i < CPU_SETSIZE; i++)
                if (!CPU_ISSET(i, &online) && CPU_ISSET(i, &r->old)) CPU_SET(i, &kept);
            r->old = kept;
            r->applied = *now;
            return;
        }
    }
    r->have_base = false;
    r->old = *now;
    r->moved = false;
}
static bool observe_member(Member *r) {
    cpu_set_t now;
    if (transitioning() || r->role == FREE || sched_getaffinity(r->tid, sizeof now, &now)) return false;
    observe(r, &now);
    return true;
}
static void move_member(Member *r, const cpu_set_t *mask) {
    if (transitioning() || r->in_library) return;
    cpu_set_t set;
    cpu_set_t allowed, current;
    CPU_AND(&allowed, &r->old, &online);
    if (mask) CPU_AND(&set, &allowed, mask);
    if (!mask || !CPU_COUNT(&set)) set = allowed;
    if (!CPU_COUNT(&set)) return;
    CPU_AND(&current, r->moved ? &r->applied : &r->old, &online);
    if (CPU_EQUAL(&current, &set) || sched_setaffinity(r->tid, sizeof set, &set)) return;
    r->moved = !CPU_EQUAL(&set, &r->old);
    r->applied = set;
}
// Chỉ bỏ phần ghim của engine. Không suy đoán nguồn gốc của mặt nạ một nhân.
typedef struct { cpu_set_t old, inherited; void *(*fn)(void *); void *arg; } ChildStart;
static bool inherited_pin(const ChildStart *start, const cpu_set_t *now) {
    return CPU_EQUAL(now, &start->inherited) && !CPU_EQUAL(now, &start->old);
}
static void *start_child(void *arg) {
    ChildStart start = *(ChildStart *)arg;
    free(arg);
    cpu_set_t now;
    if (!sched_getaffinity(0, sizeof now, &now) && inherited_pin(&start, &now))
        sched_setaffinity(0, sizeof start.old, &start.old);
    return start.fn(start.arg);
}
int role_spawn(pthread_t *thread, const pthread_attr_t *attr, void *(*fn)(void *), void *arg) {
    if (!mine || !opt_on(OPT_SYNC_BALANCE)) return pthread_create(thread, attr, fn, arg);
    pthread_mutex_lock(&role_mu);
    ChildStart *s = NULL;
    if (observe_member(mine) && mine->moved && (s = malloc(sizeof *s))) {
        *s = (ChildStart){mine->old, mine->applied, fn, arg};
        CPU_AND(&s->inherited, &mine->applied, &online);
    }
    // Không cho đổi ghim giữa lúc chụp và lúc nhân sao chép affinity.
    int rc = s ? pthread_create(thread, attr, start_child, s) : pthread_create(thread, attr, fn, arg);
    pthread_mutex_unlock(&role_mu);
    if (rc) free(s);
    return rc;
}

static int best_allowed(const double *power, int n, const cpu_set_t *allowed, int skip) {
    int best = -1;
    for (int i = 0; i < n; i++)
        if (i != skip && CPU_ISSET(i, allowed) && power[i] > 0 && (best < 0 || power[i] > power[best])) best = i;
    return best;
}
// Chừa một nhân khi Present gần kín. Dùng hai ngưỡng để tránh đổi chỗ liên tục.
static int reserve_for(const Member *r, const double *power, int n, u64 span, bool held) {
    if (!r || !span || r->spent * 100 < span * (held ? 65 : 80)) return -1;
    int count = 0;
    for (int i = 0; i < n; i++) count += power[i] > 0 && CPU_ISSET(i, &r->old);
    return count >= 3 ? best_allowed(power, n, &r->old, -1) : -1;
}
// Chỉ Present được ghim đơn. Nếu tầng kế chỉ có một nhân, giữ cả tập còn lại.
static cpu_set_t balance_mask(const Member *r, int main_tid, int reserved, const double *power,
                              int n, bool boost, const cpu_set_t *base) {
    cpu_set_t allowed, set;
    CPU_ZERO(&allowed);
    for (int i = 0; i < n; i++)
        if (power[i] > 0 && CPU_ISSET(i, &r->old)) CPU_SET(i, &allowed);
    set = allowed;
    if (r->tid == main_tid) {
        if (reserved < 0 || !CPU_ISSET(reserved, &allowed)) return base ? *base : allowed;
        CPU_ZERO(&set);
        CPU_SET(reserved, &set);
        return set;
    }
    if (reserved >= 0) {
        CPU_CLR(reserved, &set);
        if (CPU_COUNT(&set) < 2) return allowed;
    }
    if (boost) {
        int best = best_allowed(power, n, &set, -1);
        // Nếu chưa giữ nhân riêng và tầng đỉnh chỉ có một nhân, thử tầng sau.
        if (reserved < 0 && best >= 0) {
            int next = best_allowed(power, n, &set, best);
            if (next >= 0 && power[next] * 10 <= power[best] * 9) best = next;
        }
        if (best >= 0) {
            cpu_set_t strong;
            CPU_ZERO(&strong);
            for (int i = 0; i < n; i++)
                if (CPU_ISSET(i, &set) && power[i] <= power[best] && power[i] * 10 > power[best] * 9) CPU_SET(i, &strong);
            if (CPU_COUNT(&strong) >= 2) return strong;
        }
    }
    if (reserved < 0 && base) {
        cpu_set_t normal;
        CPU_AND(&normal, base, &allowed);
        if (CPU_COUNT(&normal) >= 2) return normal;
    }
    return set;
}
static void position(Member *r) {
    if (!observe_member(r)) return;
    int level = balance_level();
    enum Role role = r->tid == primary.current ? MAIN : r->role == GAME && r->heavy ? HEAVY : r->role;
    bool boost = r->strong_until && mono() < r->strong_until;
    if (role == GAME && boost && opt_on(OPT_SYNC_TAIL)) role = HEAVY;
    Masks local;
    bool by_role = opt_on(OPT_SYNC_ROLE);
    // The common case has the same eligible CPUs as probe_roles(). Reuse
    // the tier calculation even when some of the original CPUs went offline.
    const Masks *available = &masks;
    bool enable = active && by_role;
    if (enable) {
        cpu_set_t allowed;
        CPU_AND(&allowed, &r->old, &online);
        if (CPU_EQUAL(&allowed, &online)) enable = CPU_COUNT(&masks.main) != 0;
        else {
            available = &local;
            enable = local_masks(&local, role_power, role_n, &r->old);
        }
    }
    const cpu_set_t *mask = enable ? role_mask(available, role, loading, primary.current >= 0) : NULL;
    if (enable && role == HEAVY && r->extra && CPU_COUNT(&available->extra)) mask = &available->extra;
    if (enable && role == MAIN && crowded_until) mask = &available->wide;
    if (!by_role && r->have_base && (r->role == HEAVY || opt_on(OPT_SYNC_CORE))) mask = &r->base;
    cpu_set_t set;
    if (active && level >= 2) {
        set = balance_mask(r, primary.current, reserved_cpu, role_power, role_n, level == 3 && boost, mask);
        mask = &set;
    } else if (active && by_role && level == 1 && !loading && !crowded_until &&
               !boost && opt_on(OPT_SYNC_SPREAD) && spread_main >= 0) {
        int core = role == MAIN ? spread_main : r->spread - 1;
        if (core >= 0 && CPU_ISSET(core, &r->old) && CPU_ISSET(core, &online)) {
            CPU_ZERO(&set);
            CPU_SET(core, &set);
            mask = &set;
        } else if (core < 0 && (r->role == WORKER || r->role == GAME)) {
            // A shared top tier can include the presenter's reserved CPU.
            CPU_AND(&set, &online, mask ? mask : &r->old);
            CPU_CLR(spread_main, &set);
            if (CPU_COUNT(&set)) mask = &set;
        }
    }
    move_member(r, mask);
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
    atomic_init(&r->tail_at, 0);
    if (pthread_setspecific(member_key, r)) { free(r); return; }
    pthread_mutex_lock(&role_mu);
    if (sched_getaffinity(0, sizeof r->old, &r->old)) r->role = FREE;
    else {
        if (!have_initial) {
            CPU_ZERO(&online);
            for (int i = 0; i < CPU_SETSIZE; i++) CPU_SET(i, &online);
        }
        have_initial = true;
    }
    r->next = members;
    members = mine = r;
    if (active) position(r);
    pthread_mutex_unlock(&role_mu);
}
// Chỉ biết ai tới cuối khi nhóm vừa xong. Giữ nhân cho lượt tiếp, không ghim vĩnh viễn.
void role_last(void) {
    if (!mine || !roles_enabled()) return;
    atomic_store_explicit(&mine->tail_at, mono(), memory_order_relaxed);
    atomic_store_explicit(&tail_pending, true, memory_order_release);
}
bool role_presenting(void) {
    return balance_level() == 3 && mine && mine->tid == atomic_load_explicit(&presenter, memory_order_relaxed);
}
void role_guest(u32 id) {
    if (!mine) return;
    pthread_mutex_lock(&role_mu);
    mine->guest = id;
    pthread_mutex_unlock(&role_mu);
}
// Chủ khóa hoặc luồng vừa đánh thức Present. Giữ ngắn cho cả lượt kế tiếp.
void role_dependency(int tid, u32 guest) {
    if ((!tid && !guest) || !role_presenting()) return;
    // Present chỉ báo đích mới nhất, không đi danh sách hay gọi hệ thống.
    atomic_store_explicit(&dependency, guest ? (1ull << 32) | guest : (u32)tid, memory_order_relaxed);
}
static void process_hints(i64 now) {
    if (!atomic_load_explicit(&dependency, memory_order_relaxed) &&
        !atomic_load_explicit(&tail_pending, memory_order_acquire) && (!hint_expiry || now < hint_expiry)) return;
    atomic_exchange_explicit(&tail_pending, false, memory_order_acquire);
    hint_expiry = 0;
    u64 hint = atomic_exchange_explicit(&dependency, 0, memory_order_relaxed);
    if (balance_level() != 3) hint = 0;
    for (Member *r = members; r; r = r->next) {
        i64 tail = atomic_load_explicit(&r->tail_at, memory_order_relaxed);
        bool last = tail && now - tail < 50000000 && opt_on(OPT_SYNC_TAIL) &&
                    (r->role == GAME || (balance_level() == 3 && r->role == WORKER));
        bool waited = hint && (hint >> 32 ? r->guest == (u32)hint : r->tid == (int)hint);
        bool was = r->strong_until != 0;
        if (r->tid != primary.current && (last || waited)) {
            i64 end = (waited ? now : tail) + 50000000;
            if (end > r->strong_until) r->strong_until = end;
            if (!was && last) opt_count(OPT_SYNC_TAIL, 0);
        }
        if (now >= r->strong_until) r->strong_until = 0;
        if (r->strong_until && (!hint_expiry || r->strong_until < hint_expiry)) hint_expiry = r->strong_until;
        if (was != (r->strong_until != 0)) position(r);
    }
}
void core_child(void) { join_role(GAME); }
void role_background(void) { join_role(BACKGROUND); }
void role_worker(void) { join_role(WORKER); }
int role_capacity(void) {
    // A game thread may temporarily be pinned by our own scheduler. Use
    // its original cpuset intersected with the processors still online.
    cpu_set_t set;
    if (!mine) return sched_getaffinity(0, sizeof set, &set) ? 0 : CPU_COUNT(&set);
    pthread_mutex_lock(&role_mu);
    CPU_AND(&set, &mine->old, &online);
    pthread_mutex_unlock(&role_mu);
    return CPU_COUNT(&set);
}
static void set_base(Member *r, const cpu_set_t *mask) {
    r->have_base = mask != NULL;
    if (mask) r->base = *mask;
    if (active) position(r);
    else if (mask && balance_level() >= 2) {
        cpu_set_t set;
        CPU_AND(&set, &r->old, mask);
        move_member(r, CPU_COUNT(&set) >= 2 ? mask : NULL);
    } else move_member(r, mask);
}
void role_submit(void) {
    join_role(HEAVY);
    if (!mine || mine->role == FREE) return;
    Hardware h;
    identify(&h);
    pthread_mutex_lock(&role_mu);
    if (!active || !opt_on(OPT_SYNC_ROLE)) {
        const double *power = power_ready && measured_key == h.key ? measured : h.declared;
        Masks m;
        if (local_masks(&m, power, h.n, &mine->old)) {
            cpu_set_t set = CPU_COUNT(&m.strong) ? m.strong : m.worker;
            // Dành một nhân đỉnh cho luồng chính khi nhiều nhân đồng hạng.
            for (int i = 0; i < h.n; i++) if (CPU_ISSET(i, &m.main)) {
                CPU_CLR(i, &set);
                break;
            }
            set_base(mine, &set);
        }
    }
    pthread_mutex_unlock(&role_mu);
}

// Thư viện có thể tạo luồng hoặc gọi ngược vào engine. Không giữ role_mu qua lời gọi.
bool role_library(bool enter) {
    Member *r = mine;
    if (!r) return false;
    bool started = false;
    pthread_mutex_lock(&role_mu);
    if (enter && !r->in_library && observe_member(r)) {
        if (r->moved) move_member(r, NULL);
        if (!r->moved) {
            r->in_library = started = true;
            opt_count(OPT_SYNC_LIBRARY, 0);
        }
    } else if (!enter && r->in_library) {
        r->in_library = false;
        cpu_set_t before = r->old;
        if (observe_member(r) && CPU_EQUAL(&before, &r->old)) {
            if (active) position(r);
            else if (r->have_base) set_base(r, &r->base);
        }
    }
    pthread_mutex_unlock(&role_mu);
    return started;
}

static void release_core(Member *r) {
    if (r->clamped) clamp_min(r->tid, 0);
    r->clamped = false;
    if (observe_member(r)) set_base(r, NULL);
}
static void core_follow(void) {
    static __thread bool tried;
    static __thread unsigned seen;
    const bool want = opt_on(OPT_SYNC_CORE) && !opt_on(OPT_SYNC_ROLE);
    unsigned epoch = atomic_load_explicit(&core_epoch, memory_order_relaxed);
    static __thread i64 check_at;
    if (want == tried && epoch == seen && (!want || mono() < check_at)) return;
    if (want) check_at = mono() + 1000000000ll;
    tried = want; seen = epoch;
    if (opt_on(OPT_SYNC_ROLE)) return;
    if (want && !mine) role_worker();
    if (!mine) return;
    if (pthread_mutex_trylock(&role_mu)) { tried = !want; return; }
    if (!opt_on(OPT_SYNC_ROLE) && mine->role != FREE) {
        static pthread_once_t once = PTHREAD_ONCE_INIT;
        if (!want) release_core(mine);
        else {
            pthread_once(&once, cores_probe);
            if (!have_big) release_core(mine);
            else if (observe_member(mine)) {
                mine->clamped = clamp_min(0, 700);
                set_base(mine, mine->clamped ? NULL : &big_cpus);
                if (mine->clamped || mine->moved) opt_count(OPT_SYNC_CORE, 0);
            }
        }
    }
    pthread_mutex_unlock(&role_mu);
}

static void *power_loop(void *unused) {
    (void)unused;
    i64 end = mono() + 370000000;
    Hardware h;
    identify(&h);
    double score[CPU_SETSIZE];
    char dir[1060], path[1100];
    snprintf(dir, sizeof dir, "%s/.vigil", power_root);
    snprintf(path, sizeof path, "%s/dosuc", dir);
    if (!load_scores(path, &h, score)) {
        if (!measure(&h, score, end)) return NULL;
        if (!mkdir(dir, 0700) || errno == EEXIST) save_scores(path, &h, score);
    }
    pthread_mutex_lock(&role_mu);
    memcpy(measured, score, h.n * sizeof(double));
    measured_key = h.key;
    power_ready = true;
    select_big(measured, h.n);
    atomic_fetch_add(&core_epoch, 1);
    pthread_mutex_unlock(&role_mu);
    return NULL;
}
static bool probe_roles(const Hardware *h, const cpu_set_t *up) {
    online = *up;
    role_n = h->n;
    const double *power = power_ready && measured_key == h->key ? measured : h->declared;
    for (int i = 0; i < role_n; i++) role_power[i] = CPU_ISSET(i, up) ? power[i] : 0;
    Tiers tiers = tiers_of(role_power, role_n);
    fastest = strongest_cpu(role_power, role_n);
    size_t used = 0;
    strcpy(tier_text, "-");
    for (int k = 1; k <= tiers.count && used < sizeof tier_text; k++) {
        int size = 0;
        for (int i = 0; i < role_n; i++) size += tiers.tier[i] == k;
        used += snprintf(tier_text + used, sizeof tier_text - used, "%s%d", k == 1 ? "" : "+", size);
    }
    bool varied = make_masks(&masks, &tiers, role_n, fastest);
    return varied || ((balance_level() >= 2 ||
            (balance_level() == 1 && opt_on(OPT_SYNC_SPREAD))) && fastest >= 0 && CPU_COUNT(up) > 1);
}
// ns luồng đã sẵn sàng chạy mà phải xếp hàng đợi nhân
static bool read_queue(int tid, u64 *value) {
    char path[64]; unsigned long long run = 0, wait = 0;
    snprintf(path, sizeof path, "/proc/self/task/%d/schedstat", tid);
    FILE *f = fopen(path, "re");
    if (!f) return false;
    bool valid = fscanf(f, "%llu %llu", &run, &wait) == 2 && run != 0;
    fclose(f);
    if (valid) *value = wait;
    return valid;
}
static u64 queue_ns(int tid) {
    u64 wait = 0;
    read_queue(tid, &wait);
    return wait;
}
// Chờ quá 1/8 thời gian thì nới sang các nhân mạnh trong 5 giây rồi thử ghim lại
static bool crowded(u64 waited, i64 span) { return waited > (u64)span / 8; }
// Các luồng nặng nhất sau luồng chính, nhiều nhất bằng số nhân mạnh còn lại. Vào từ 35%, ra dưới 20%, để không đổi chỗ liên tục
static void pick_heavy(i64 span, int room, int extra) {
    for (Member *r = members; r; r = r->next) {
        r->extra = false;
        r->heavy = r->role == GAME && r->tid != primary.current &&
            r->spent * 100 >= (u64)span * (r->heavy ? 20 : 35);
    }
    int count = 0;
    for (Member *r = members; r; r = r->next) count += r->heavy;
    while (count > room) {
        Member *least = NULL;
        for (Member *r = members; r; r = r->next)
            if (r->heavy && !r->extra && (!least || r->spent < least->spent)) least = r;
        if (count > room + extra) least->heavy = false;
        else least->extra = true;
        count--;
    }
}
typedef struct {
    int main_tid, n, tids[16], slot[16], pressure, worse, cooldown, slower;
    cpu_set_t pool;
    u64 waits[16];
    u64 last_frames, baseline_rate;
    unsigned baseline;
    bool active;
} SpreadState;
static SpreadState spread;

// Reserve one eligible CPU for the presenter, including on symmetric or
// multi-prime topologies. Rank slots only when the group changes. No per-frame
// sort, or dependency on CPU numbering, device names or executable names.
static int spread_pool(const Member *main_thread, const double *power, int count,
                       const cpu_set_t *up, cpu_set_t *pool) {
    cpu_set_t allowed;
    CPU_AND(&allowed, &main_thread->old, up);
    int main_cpu = best_allowed(power, count, &allowed, -1);
    CPU_ZERO(pool);
    for (int i = 0; i < count; i++)
        if (i != main_cpu && power[i] > 0 && CPU_ISSET(i, up)) CPU_SET(i, pool);
    return main_cpu;
}
static void assign_slots(SpreadState *s, Member **team, const double *power, int count) {
    cpu_set_t unused = s->pool;
    for (int i = 0; i < s->n; i++) s->slot[i] = -1;
    for (int i = 0; i < s->n; i++) {
        int j = -1;
        for (int k = 0; k < s->n; k++) if (s->slot[k] < 0 &&
                (j < 0 || team[k]->spent > team[j]->spent)) j = k;
        int cpu = best_allowed(power, count, &unused, -1);
        if (cpu < 0) {
            for (int c = 0; c < CPU_SETSIZE; c++) if (CPU_ISSET(c, &unused)) { cpu = c; break; }
        }
        if (cpu < 0 || j < 0) return;
        CPU_CLR(cpu, &unused);
        s->slot[j] = cpu;
    }
}

// A burst of workers with similar duty cycles can queue behind one another
// while other cores are idle. Only split when every member fits. If the app
// changes a mask, the CPU topology changes or the team shrinks, undo it.
// Never infer the number of workers from a game or a device name.
static int spread_team(SpreadState *s, Member *list, int main_tid, i64 span,
                       const cpu_set_t *pool, bool (*sample)(int, u64 *)) {
    Member *team[16];
    int n = 0, limit = CPU_COUNT(pool);
    cpu_set_t common = *pool;
    u64 lo = UINT64_MAX, hi = 0;
    bool ok = main_tid > 0 && span > 0 && span <= 1000000000 && limit >= 2;
    for (Member *r = list; r; r = r->next) {
        bool member = r->spread != 0;
        r->spread = 0;
        if (!ok || r->tid == main_tid || r->role != GAME || !r->sampled ||
            r->spent * 100 < (u64)span * (member ? 14 : 19) ||
            r->spent * 100 > (u64)span * 60) continue;
        CPU_AND(&common, &common, &r->old);
        if (n >= limit || n >= 16) { ok = false; continue; }
        if (r->spent < lo) lo = r->spent;
        if (r->spent > hi) hi = r->spent;
        int j = n++;
        while (j && team[j - 1]->tid > r->tid) { team[j] = team[j - 1]; j--; }
        team[j] = r;
    }
    if (s->cooldown > 0) { s->cooldown--; return 0; }
    if (!ok || n < 2 || n > CPU_COUNT(&common) || (hi - lo) * 100 > (u64)span * 18) {
        *s = (SpreadState){0};
        return 0;
    }
    // A complete team alone is not evidence of contention. Measure actual
    // runnable wait on the existing role worker, never in frame_present.
    bool same = s->main_tid == main_tid && s->n == n && CPU_EQUAL(&common, &s->pool);
    u64 sum = 0;
    int waiting = 0;
    for (int i = 0; i < n; i++) {
        u64 q;
        if (!sample(team[i]->tid, &q)) { *s = (SpreadState){0}; return 0; }
        if (s->tids[i] != team[i]->tid || q < s->waits[i] || q - s->waits[i] > (u64)span)
            same = false;
        if (same) {
            u64 delta = q - s->waits[i];
            sum += delta;
            waiting += delta * 100 >= (u64)span * 4;
        }
        s->tids[i] = team[i]->tid;
        s->waits[i] = q;
    }
    u64 frames = atomic_load_explicit(&tap_frames, memory_order_relaxed);
    u64 recent = frames - s->last_frames;
    s->last_frames = frames;
    if (!same) {
        s->main_tid = main_tid; s->n = n; s->pool = common;
        s->active = false; s->pressure = s->worse = s->slower = 0;
        return 0;
    }
    u64 rate = recent * 1000000000ull / (u64)span;
    unsigned percent = sum * 100 / ((u64)span * n);
    if (!s->active) {
        if (percent < 6 || waiting * 2 < n) { s->pressure = 0; return 0; }
        if (++s->pressure < 2) { s->baseline_rate = rate; return 0; }
        s->active = true;
        s->baseline = percent;
        s->baseline_rate = (s->baseline_rate + rate) / 2;
        assign_slots(s, team, role_power, role_n);
    } else {
        // Keep a successful mapping stable. Drop it if queue time fails
        // to improve for three samples, then let Android run for ~5 s.
        s->worse = percent >= s->baseline ? s->worse + 1 : 0;
        // A queue can improve while frames regress on slower CPUs. Require
        // sustained evidence so one compilation or upload cannot flip modes.
        s->slower = s->baseline_rate >= 10 && rate * 100 < s->baseline_rate * 88 ? s->slower + 1 : 0;
        if (s->worse >= 3 || s->slower >= 4) { *s = (SpreadState){.cooldown = 14}; return 0; }
    }
    for (int i = 0; i < n; i++) team[i]->spread = s->slot[i] + 1;
    return n;
}
static void sample_threads(bool first, i64 span) {
    Winner winner = {-1,0};
    int balance = balance_level();
    int shown = balance ? atomic_load(&presenter) : 0;
    Member *main_thread = NULL;
    for (Member *r = members; r; r = r->next) {
        if (r->role == FREE || (r->tid != shown && (!opt_on(OPT_SYNC_ROLE) || r->role != GAME))) {
            r->sampled = false;
            continue;
        }
        if (balance && r->tid == shown && observe_member(r)) main_thread = r;
        r->spent = 0;
        struct timespec t;
        clockid_t clock = (clockid_t)(~(u32)r->tid << 3 | 6);
        if (clock_gettime(clock, &t)) { r->sampled = false; continue; }
        u64 ns = t.tv_sec * 1000000000ull + t.tv_nsec;
        if (!first && r->sampled && ns > r->previous) { r->spent = ns - r->previous; compete(&winner, r->role, r->tid, r->spent); }
        r->previous = ns;
        r->sampled = true;
    }
    if (balance && main_thread) {
        int tid = shown;
        primary.pending = -1;
        bool held = primary.current == tid && reserved_cpu >= 0;
        if (tid != primary.current && primary.current >= 0) primary.changes++;
        primary.current = tid;
        reserved_cpu = balance >= 2 ? reserve_for(main_thread, role_power, role_n, span, held) : -1;
        if (!first) opt_count(OPT_SYNC_BALANCE, 0);
    } else {
        reserved_cpu = -1;
        nominate(&primary, winner.tid);
    }
    if (!opt_on(OPT_SYNC_ROLE)) return;
    int room = heavy_room(&masks), extra = CPU_COUNT(&masks.extra);
    for (Member *r = members; r; r = r->next) if (r->tid == primary.current && observe_member(r)) {
        Masks local;
        room = local_masks(&local, role_power, role_n, &r->old) ? heavy_room(&local) : 0;
        extra = CPU_COUNT(&local.extra);
    }
    pick_heavy(span, room, extra);
    spread_main = -1;
    if (!first && !loading && !crowded_until && main_thread && balance == 1 &&
        opt_on(OPT_SYNC_SPREAD) && span > 0 && main_thread->spent * 100 >= (u64)span * 50) {
        cpu_set_t pool;
        int leader = spread_pool(main_thread, role_power, role_n, &online, &pool);
        int split = spread_team(&spread, members, primary.current, leader < 0 ? 0 : span, &pool, read_queue);
        if (split) { spread_main = leader; opt_count(OPT_SYNC_SPREAD, split); }
    } else {
        spread = (SpreadState){0};
        for (Member *r = members; r; r = r->next) r->spread = 0;
    }
    static int queue_tid = -1; static u64 queue_was;
    const u64 queued = primary.current >= 0 ? queue_ns(primary.current) : 0;
    const i64 now = mono();
    if (!first && queue_tid == primary.current && queued > queue_was && crowded(queued - queue_was, span)) crowded_until = now + 5000000000ll;
    else if (now >= crowded_until) crowded_until = 0;
    queue_tid = primary.current; queue_was = queued;
    if (!first) opt_count(OPT_SYNC_ROLE, 0);
}
static void stop_roles(void) {
    spread_main = -1;
    spread = (SpreadState){0};
    active = false;
    primary.current = primary.pending = reserved_cpu = -1; crowded_until = 0;
    for (Member *r = members; r; r = r->next) {
        r->strong_until = 0;
        position(r);
    }
    atomic_fetch_add(&core_epoch, 1);
}
static int previous_level;
static bool previous_role, previous_spread;

static bool proper_subset(const cpu_set_t *a, const cpu_set_t *b) {
    cpu_set_t common;
    CPU_AND(&common, a, b);
    return CPU_COUNT(a) && CPU_EQUAL(&common, a) && !CPU_EQUAL(a, b);
}
static void sample_background_mask(void) {
    cpu_set_t mask;
    if (lifecycle.control_tid > 0 &&
        !sched_getaffinity(lifecycle.control_tid, sizeof mask, &mask) &&
        proper_subset(&mask, &lifecycle.foreground))
        lifecycle.background = mask;
}
static void reset_window(void) {
    spread_main = -1;
    spread = (SpreadState){0};
    primary.pending = -1;
    crowded_until = hint_expiry = 0;
    atomic_store(&tail_pending, false);
    atomic_store(&dependency, 0);
    for (Member *r = members; r; r = r->next) {
        r->sampled = r->heavy = r->extra = false;
        r->strong_until = 0;
        r->spent = 0;
        r->spread = 0;
        atomic_store(&r->tail_at, 0);
    }
}
void role_app_background(bool background) {
    pthread_mutex_lock(&role_mu);
    int tid = (int)syscall(SYS_gettid);
    if (lifecycle.control_tid != tid) {
        lifecycle.control_tid = tid;
        CPU_ZERO(&lifecycle.foreground);
        CPU_ZERO(&lifecycle.background);
    }
    if (background != lifecycle.paused) {
        lifecycle.paused = background;
        config_epoch++;
        if (background) {
            if (!lifecycle.settling) CPU_ZERO(&lifecycle.background);
            lifecycle.settling = false;
            sample_background_mask();
        } else {
            lifecycle.resumes++;
            reset_window();
            lifecycle.settling = running && CPU_COUNT(&lifecycle.background);
            lifecycle.deadline = mono() + 1500000000ll;
            atomic_fetch_add(&core_epoch, 1);
        }
    }
    if (!transitioning())
        (void)sched_getaffinity(tid, sizeof lifecycle.foreground, &lifecycle.foreground);
    pthread_mutex_unlock(&role_mu);
}
// Called by the existing scheduler, never by the UI. Do not widen an app's
// explicit pin, a new worker, a borrowed library thread, or a restricted CPU set.
static bool resume_roles(i64 now) {
    if (!lifecycle.settling) return true;
    cpu_set_t current, expected;
    CPU_AND(&expected, &online, &lifecycle.foreground);
    if (sched_getaffinity(lifecycle.control_tid, sizeof current, &current) ||
        !CPU_COUNT(&expected) || !CPU_EQUAL(&expected, &current)) {
        if (now < lifecycle.deadline) { lifecycle.deferred++; return false; }
        lifecycle.timeouts++;
        lifecycle.settling = false;
        return true; // promotion did not complete, respect the effective limits
    }
    for (Member *r = members; r; r = r->next) {
        if (!r->moved || r->in_library || r->role == FREE || r->role == BACKGROUND) continue;
        cpu_set_t effective, prior, limited, available;
        CPU_AND(&prior, &r->applied, &online);
        CPU_AND(&limited, &prior, &lifecycle.background);
        CPU_AND(&available, &r->old, &online);
        if (!CPU_COUNT(&prior)) continue;
        if (!CPU_COUNT(&limited)) {
            // When the pinned CPU disappears from a cpuset, the kernel can
            // fall back to the entire group. Never infer this from a lone CPU.
            CPU_AND(&limited, &available, &lifecycle.background);
            if (CPU_COUNT(&limited) < 2 || !proper_subset(&limited, &available)) continue;
        } else if (!proper_subset(&limited, &prior)) continue;
        if (sched_getaffinity(r->tid, sizeof effective, &effective) ||
            !CPU_EQUAL(&effective, &limited)) continue;
        CPU_AND(&prior, &available, &current);
        if (!CPU_EQUAL(&prior, &available)) continue;
        // Record the kernel's actual mask and let position() apply the next
        // policy once. A failed write stays visible and can be retried.
        r->applied = effective;
        lifecycle.recovered++;
    }
    lifecycle.foreground = current;
    lifecycle.settling = false;
    return true;
}
static void *role_loop(void *unused) {
    (void)unused;
    Hardware h;
    identify(&h);
    cpu_set_t previous_up;
    CPU_ZERO(&previous_up);
    pthread_mutex_lock(&role_mu);
    i64 sample_at = 0, previous_sample = 0;
    unsigned seen = config_epoch;
    while (roles_enabled() && h.n > 1) {
        if (seen != config_epoch) {
            seen = config_epoch;
            previous_sample = sample_at = 0;
        }
        if (lifecycle.paused) {
            sample_background_mask();
            goto sleep_role;
        }
        i64 now = mono();
        bool update = false;
        if (now >= sample_at) {
            pthread_mutex_unlock(&role_mu);
            cpu_set_t up;
            CPU_ZERO(&up);
            for (int i = 0; i < h.n; i++) if (cpu_value(i, "online") != 0) CPU_SET(i, &up);
            if (!CPU_EQUAL(&up, &previous_up)) {
                if (CPU_COUNT(&previous_up)) identify(&h);
                previous_up = up;
            }
            pthread_mutex_lock(&role_mu);
            if (!roles_enabled()) break;
            if (lifecycle.paused || seen != config_epoch) continue;
            bool viable = probe_roles(&h, &up);
            if (!resume_roles(now)) goto sleep_role;
            if (!viable) {
                if (active) stop_roles();
                sample_at = now + 1000000000ll;
                continue;
            }
            i64 period = balance_level() ? 350000000 : 1000000000ll;
            sample_threads(!active || !previous_sample, previous_sample ? now - previous_sample : period);
            previous_sample = now;
            sample_at = now + period;
            update = true;
        }
        if (!active && !update) goto sleep_role;
        if (opt_on(OPT_SYNC_TAIL) || balance_level() == 3 || hint_expiry) process_hints(mono());
        bool idle = now - atomic_load(&shown_at) >= 400000000;
        if (update || loading != idle) {
            loading = idle;
            active = true;
            for (Member *r = members; r; r = r->next) position(r);
        }
sleep_role:
        ;
        long sleep_ns = lifecycle.paused ? 150000000 : lifecycle.settling ? 50000000 :
            (balance_level() == 3 || opt_on(OPT_SYNC_TAIL) ? 10000000 : 50000000);
        pthread_mutex_unlock(&role_mu);
        struct timespec delay = {0, sleep_ns};
        nanosleep(&delay, NULL);
        pthread_mutex_lock(&role_mu);
    }
    lifecycle.settling = false;
    if (active) stop_roles();
    running = false;
    pthread_mutex_unlock(&role_mu);
    return NULL;
}
void role_refresh(void) {
    pthread_mutex_lock(&role_mu);
    if (have_initial && opt_on(OPT_SYNC_POWER) && !power_started) {
        // frame_session có thể chạy trước khi nt_core khởi tạo vg_root.
        const char *root = *vg_root ? vg_root : getenv("VIGIL_ROOT"), *home = getenv("HOME");
        if (root && *root) snprintf(power_root, sizeof power_root, "%s", root);
        else snprintf(power_root, sizeof power_root, "%s/.vigil/c", home && *home ? home : "/tmp");
        pthread_t thread;
        power_started = !pthread_create(&thread, NULL, power_loop, NULL);
        if (power_started) pthread_detach(thread);
    }
    int level = balance_level();
    bool by_role = opt_on(OPT_SYNC_ROLE);
    bool split = opt_on(OPT_SYNC_SPREAD);
    if (previous_level != level || previous_role != by_role || previous_spread != split) {
        previous_spread = split;
        spread_main = -1;
        spread = (SpreadState){0};
        for (Member *r = members; r; r = r->next) r->spread = 0;
        config_epoch++;
        atomic_store(&dependency, 0);
        hint_expiry = 0;
        if (!level) atomic_store(&presenter, 0);
        if (level < 2) reserved_cpu = -1;
        if (active && roles_enabled()) for (Member *r = members; r; r = r->next) {
            r->strong_until = 0;
            if (by_role && !previous_role) release_core(r);
            else position(r);
        }
        previous_level = level;
        previous_role = by_role;
    }
    if (!roles_enabled()) {
        if (active) stop_roles();
        else if (requested) atomic_fetch_add(&core_epoch, 1);
        requested = false;
    } else if (have_initial && !requested) {
        requested = true;
        if (!active && opt_on(OPT_SYNC_ROLE)) for (Member *r = members; r; r = r->next) release_core(r);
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
    if (exe && opt_on(OPT_MEM_PREPARE)) {
        extern void ram_program(const char *, u64) __attribute__((weak));
        const char *root = *vg_root ? vg_root : getenv("VIGIL_ROOT"), *home = getenv("HOME");
        char path[1200];
        if (!root || !*root) {
            snprintf(path, sizeof path, "%s/.vigil/c", home && *home ? home : "/tmp");
            root = path;
        }
        if (ram_program) ram_program(root, exe_hash());
    }
    core_child();
    pthread_mutex_lock(&role_mu);
    if (mine && mine->role != FREE) {
        mine->role = GAME;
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
#include "frame_log_impl.h"
void frame_present(void) {
    // Dấu cho phím ảo độc lập với chế độ ghi. Dùng lại giờ của slot_learn.
    i64 presented = mono();
    if (opt_on(OPT_SYNC_BALANCE)) {
        if (!mine) core_child();
        if (mine) atomic_store_explicit(&presenter, mine->tid, memory_order_relaxed);
    }
    atomic_fetch_add(&tap_frames, 1);
    atomic_store_explicit(&fl_present_at, (u64)presented, memory_order_release);
    if (fl_on()) fl_present();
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
    slot_learn(presented);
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
    if (opt_on(OPT_SYNC_BALANCE))
        fprintf(f, "nhip.canbang=%d Present tid=%d, nhân riêng %d\n", balance_level(), atomic_load(&presenter), reserved_cpu);
    if (lifecycle.resumes)
        fprintf(f, "nhip.resume transitions=%u matched=%u deferred=%u timeout=%u fg_cpus=%d bg_cpus=%d\n",
                lifecycle.resumes, lifecycle.recovered, lifecycle.deferred, lifecycle.timeouts,
                (int)CPU_COUNT(&lifecycle.foreground), (int)CPU_COUNT(&lifecycle.background));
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
