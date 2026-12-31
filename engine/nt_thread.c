// Luồng, đồng bộ, TLS, pool luồng và fiber của Windows, viết thẳng trên futex của Linux.
//
//   Khóa trong tiến trình (critical section, SRW, condition variable, InitOnce): futex nằm ngay trên ô nhớ của chương trình.
//   Đối tượng kiểu nhân (event, mutex, semaphore, timer, luồng): một khóa chung, mỗi luồng chờ có futex riêng.
//   Người báo hiệu tự lấy đối tượng hộ người chờ rồi mới gọi dậy, nên không ai dậy hụt và không ai phải tranh lại.
#define _GNU_SOURCE
#include "nt_obj.h"
#include "vg_cpu_profile.h"
extern bool wow_prepare_teb(Thread *owner) __attribute__((weak));
extern void wow_release_teb(Cpu *c) __attribute__((weak));
#include "toi_uu.h"
#include "frame_log.h"
#include "bo_nho.h"
#include <errno.h>
#include <limits.h>
#include <linux/futex.h>
#include <poll.h>
#include <pthread.h>
#include <stddef.h>
#include <sched.h>
#include <signal.h>
#include <sys/prctl.h>
#include <sys/resource.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>

enum { WAIT_ABANDONED = 0x80, WAIT_APC = 0xC0, WAIT_TIMEOUT = 258, WAIT_AGAIN = 0xFFFFFFFE, WAIT_FAILED = 0xFFFFFFFF };
enum { ERR_BAD_HANDLE = 6, ERR_NO_MEMORY = 8, ERR_PARAM = 87, ERR_UNSUPPORTED = 120, ERR_EXISTS = 183, ERR_NOT_OWNER = 288, ERR_NOT_FOUND = 2, ERR_TOO_MANY_POSTS = 298, ERR_TIMEOUT = 1460 };

// Các hàm tệp khác có thể gọi (khai extern ở nơi dùng)
Obj *event_new(bool manual, bool set);
void event_set(Obj *o);
void event_reset(Obj *o);
u32 wait_objs(int n, Obj **objs, bool all, i64 deadline, bool alertable);
i64 deadline_ms(u32 ms);
u64 thread_create(u64 stack, u64 start, u64 param, u32 flags, u32 *id);
_Noreturn void thread_exit(u32 code);
void fls_run_callbacks(void);
bool thread_start_host(void (*fn)(void *), void *arg); // luồng của engine nhưng gọi được mã Windows (guest_call). Không giữ tiến trình sống
Thread *thread_of_obj(Obj *o);
void seh_thread_signals(void); void seh_thread_done(void); void seh_stack_changed(u64 low, u64 high, u8 *state); // nt_seh.c
void thread_priority_class(u32 cls);
void thread_queue_apc(Obj *thread, u64 fn, int n, const u64 *a); // hàm Windows chạy trên luồng đó khi nó chờ kiểu báo được
bool thread_checkpoint(void);  // gọi giữa hai lượt chờ dài trong hàm C: đứng lại nếu có ai SuspendThread; true là phải trả về ngay vì TerminateThread

// ---- futex và khóa của engine ----
static inline void relax(void) {
#if defined(__aarch64__)
    __asm__ volatile("isb"); // khoảng 10 ns, và nhường đường ống tốt hơn yield
#elif defined(__x86_64__)
    __asm__ volatile("pause");
#endif
}
#if defined(__aarch64__)
enum { SPIN = 60 };
#else
enum { SPIN = 20 };
#endif
static int spin_limit = SPIN, ncpu = 1;
// Match GetProcessAffinityMask, including the configured guest CPU limit.
static u64 thread_mask(void) {
    return vg_cpu_count >= 64 ? ~0ull : (1ull << vg_cpu_count) - 1;
}


static i64 now_ns(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000000000ll + t.tv_nsec; }
i64 deadline_ms(u32 ms) { return ms == ~0u ? -1 : ms ? now_ns() + ms * 1000000ll : 0; } // -1: vô hạn, 0: không chờ

// Ngủ khi *a còn bằng val. false: đã quá mốc deadline
extern _Atomic u32 mark_end __attribute__((weak)); void mark_put(const char *what, u64 a, u64 b) __attribute__((weak)); // dòng thời gian của nt_d3d12.c
#define MARKING (&mark_end && __builtin_expect(atomic_load_explicit(&mark_end, memory_order_relaxed) != 0, 0))
static bool futex_wait(void *a, u32 val, i64 deadline) {
    struct timespec t = { deadline / 1000000000, deadline % 1000000000 }; const i64 from = MARKING ? now_ns() : 0;
    long r = syscall(SYS_futex, a, FUTEX_WAIT_BITSET | FUTEX_PRIVATE_FLAG, val, deadline < 0 ? NULL : &t, NULL, FUTEX_BITSET_MATCH_ANY);
    wait_note(WR_SLEEP, 1);
    if (r < 0 && errno == EAGAIN) wait_note(WR_RACE, 1);
    if (from && MARKING) { const u64 us = (u64)(now_ns() - from) / 1000; if (us > 200) mark_put("ngu xong", (u64)a, us); }
    return r == 0 || errno != ETIMEDOUT;
}
static long futex_wake(void *a, int n) {
    long r = syscall(SYS_futex, a, FUTEX_WAKE_PRIVATE, n, NULL, NULL, 0);
    wait_note(WR_WAKE, 1);
    if (r == 0) wait_note(WR_EMPTY, 1);
    if (r > 0) wait_note(WR_WOKEN, (u64)r);
    if (MARKING) mark_put("danh thuc", (u64)a, (u64)r);
    return r;
} // luot: số người dậy thật

// Đăng ký trước khi đọc lại trạng thái, bên báo đổi trạng thái trước khi đếm. Trùng ô chỉ gây gọi dư.
static _Atomic u32 sleepers[1024];
// Không đổi giao thức giữa lúc có luồng ngủ, kể cả khi đang đo A/B.
static bool skip_wake(void) {
    static _Atomic int mode;
    int v = atomic_load_explicit(&mode, memory_order_relaxed);
    if (!v) {
        int initial = opt_on(OPT_SYNC_SKIPWAKE) ? 2 : 1;
        if (atomic_compare_exchange_strong(&mode, &v, initial)) v = initial;
    }
    return v == 2;
}
static _Atomic u32 *sleep_bucket(const void *a) {
    return &sleepers[(((u64)a >> 2) ^ ((u64)a >> 13)) & 1023];
}
static bool sleep_pending(const void *a) {
    if (!skip_wake() || atomic_load(sleep_bucket(a))) return true;
    wait_note(WR_SKIP, 1);
    return false;
}
static bool tracked_wait(_Atomic u32 *a, u32 v, i64 deadline) {
    if (!skip_wake()) return futex_wait(a, v, deadline);
    _Atomic u32 *n = sleep_bucket(a);
    atomic_fetch_add(n, 1);
    bool again = atomic_load(a) != v || futex_wait(a, v, deadline);
    atomic_fetch_sub(n, 1);
    return again;
}
static void seq_wait(_Atomic u32 *a, u32 v) { tracked_wait(a, v, -1); }
static void seq_wake(_Atomic u32 *a) {
    if (sleep_pending(a)) futex_wake(a, INT_MAX);
}

typedef struct { _Atomic u32 v; } Lock; // 0 trống, 1 đang giữ, 2 đang giữ và có người ngủ chờ
static void lock(Lock *l) {
    u64 start = 0;
    for (int i = 0; i <= spin_limit; i++) {
        u32 e = 0;
        if (!atomic_load_explicit(&l->v, memory_order_relaxed) && atomic_compare_exchange_weak_explicit(&l->v, &e, 1, memory_order_acquire, memory_order_relaxed)) { fl_spin(start); return; }
        if (!i && fl_detail()) start = fl_now();
        relax();
    }
    fl_spin(start);
    while (atomic_exchange_explicit(&l->v, 2, memory_order_acquire)) seq_wait(&l->v, 2);
}
static void unlock(Lock *l) { if (atomic_exchange(&l->v, 0) == 2 && sleep_pending(&l->v)) futex_wake(&l->v, 1); }

// Ô chờ một lần: 0 chưa xong, 2 người chờ đã ngủ, 1 xong. Còn đang quay vòng thì người gọi khỏi tốn một lời gọi nhân
static void park(_Atomic u32 *a, i64 deadline) {
    u64 start = spin_limit && fl_detail() ? fl_now() : 0;
    for (int i = 0; i < spin_limit; i++) {
        if (atomic_load_explicit(a, memory_order_acquire) == 1) { fl_spin(start); return; }
        relax();
    }
    fl_spin(start);
    u32 e = 0;
    if (!atomic_compare_exchange_strong_explicit(a, &e, 2, memory_order_acquire, memory_order_acquire) && e == 1) return;
    while (atomic_load_explicit(a, memory_order_acquire) == 2) if (!tracked_wait(a, 2, deadline)) return;
}
static bool unpark(_Atomic u32 *a) { return atomic_exchange(a, 1) == 2 && sleep_pending(a); } // true: cần futex_wake

// ---- luồng quay vòng chờ (nhip.ngu) ----
// Nhiều chương trình chờ bằng cách hỏi đi hỏi lại một ô nhớ, xen giữa là Sleep(0), SwitchToThread, PAUSE hay một lượt chờ 0 ms. Vòng đó đốt trọn một nhân.
// Ta không biết ô nhớ nào, nên không thể ngủ tới đúng lúc. Thay vào đó luồng ngủ từng giấc ngắn, dài dần theo thời gian ĐÃ chờ (1/16, chặn trên 100 µs):
// dù ngủ hụt thì cũng chỉ trễ thêm chừng 6% lượt chờ. Và khi có luồng nào vừa xong việc (sắp chờ, hay báo hiệu), nó rung chuông cho mọi giấc ngủ kết thúc ngay.
typedef struct { i64 since, last; u64 native, sig, clock_native; u32 same, clocks, heard; } Spin; // heard: số chuông lúc trả quyền cho chương trình xem lại ô nhớ
static __thread Spin spin;
static _Atomic u32 bell; static _Atomic int nappers;
enum { NAP_AFTER = 100000, NAP_MOST = 100000, CLOCK_AFTER = 500000, CLOCK_MOST = 25000 };

static inline void bell_ring(void) { atomic_fetch_add(&bell, 1); if (atomic_load(&nappers)) futex_wake(&bell, INT_MAX); } // tăng rồi mới xem có ai ngủ; bên kia ghi tên rồi mới ngủ: không ai lỡ chuông
static u64 spin_sig(const Cpu *c) { // thanh ghi mà hàm được gọi phải giữ nguyên: chờ suông thì chúng không đổi giữa hai vòng
    static const u8 keep[] = { RBX, RBP, RSI, RDI, RSP, R12, R13, R14, R15 }; u64 h = 0;
    for (size_t i = 0; i < sizeof keep; i++) h = (h ^ c->r[keep[i]]) * 0x9e3779b97f4a7c15ull, h ^= h >> 29;
    return h;
}
// Một vòng nữa của lượt chờ. Trả về giấc ngủ nên có (ns), 0 là chưa nên ngủ. gap: vòng trước cách vòng này lâu hơn chừng này nghĩa là giữa hai vòng có việc thật
static i64 spin_turn(i64 gap, i64 after, i64 most, u32 div) {
    Spin *s = &spin; const i64 now = now_ns(); const u64 n = self->cpu.native, sig = spin_sig(&self->cpu);
    const bool worked = now - s->last > gap || n - s->native > 4;
    // Thanh ghi đứng yên vài vòng rồi mới đổi: chương trình vừa tiến được một bước, đây là lượt chờ mới. Đổi đều từng vòng thì chỉ là bộ đếm vòng
    if (worked || (sig != s->sig && s->same > 2)) { s->since = now; if (worked) bell_ring(); }
    s->same = sig == s->sig ? s->same + 1 : 0; s->sig = sig; s->native = n; s->last = now;
    const i64 spent = now - s->since;
    return spent < after ? 0 : spent / div < most ? spent / div : most;
}
static void spin_nap(i64 ns) {
    if (ns > 25000 && opt_on(OPT_SYNC_SHORT)) { opt_count(OPT_SYNC_SHORT, (u64)(ns - 25000)); ns = 25000; }
    wait_note(WR_NAP, 1);
    atomic_fetch_add(&nappers, 1);
    futex_wait(&bell, spin.heard, now_ns() + ns); // có ai rung từ lúc chương trình bắt đầu xem lại thì không ngủ nữa
    atomic_fetch_sub(&nappers, 1);
    opt_count(OPT_SYNC_PARK, (u64)ns / 1000);
}
static inline i64 spin_gap(void) { return use_jit ? 2000 : 8000; } // bản thông dịch chạy chậm hơn nên vòng chờ cũng thưa hơn
static bool spin_yield(void) { // Sleep(0), SwitchToThread, NtYieldExecution
    wait_note(WR_YIELD, 1);
    if (!self || !opt_on(OPT_SYNC_PARK)) return sched_yield() == 0;
    const i64 nap = spin_turn(spin_gap(), NAP_AFTER, NAP_MOST, 16);
    if (nap) spin_nap(nap); else sched_yield();
    spin.heard = atomic_load(&bell);
    spin.last = now_ns(); // thời gian mất nhân trong lúc nhường không phải là việc của chương trình
    return true;
}
void spin_pause(u32 n) {
    wait_note(WR_PAUSE, n);
    if (!self || !opt_on(OPT_SYNC_PARK)) return;
    const i64 nap = spin_turn(spin_gap() + 200ll * n, NAP_AFTER, NAP_MOST, 16);
    if (nap) { spin_nap(nap); spin.last = now_ns(); }
    spin.heard = atomic_load(&bell);
}
// Vòng chỉ hỏi giờ thường là để canh đúng một mốc, nên dè hơn nhiều: sau nửa ms mới ngủ, mỗi giấc 1/64 thời gian đã chờ, tối đa 25 µs
void spin_clock(void) {
    if (!self || !opt_on(OPT_SYNC_PARK)) return;
    Spin *s = &spin; const u64 n = self->cpu.native;
    const bool tight = n - s->clock_native <= 1; s->clock_native = n;
    if (!tight) { s->clocks = 0; return; }
    if (++s->clocks < 64) return;
    if (s->clocks == 64) { s->last = now_ns(); s->native = n; s->since = s->last; return; }
    const i64 nap = spin_turn(use_jit ? 700 : 4000, CLOCK_AFTER, CLOCK_MOST, 64);
    if (nap) { s->heard = atomic_load(&bell); spin_nap(nap); s->last = now_ns(); }
}

// ---- đối tượng chờ được ----
// Những việc phải để tới lúc đã nhả khóa big: gọi dậy các luồng, và giao việc cho pool (có thể phải mở luồng mới, mà mở luồng thì lại cần khóa big)
typedef struct Later { struct Later *next; struct Work *w; } Later;
typedef struct { int n; bool last_event; Later *later; _Atomic u32 *a[32]; } Wakes;
static void later_run(Later *l);
static void wakes_run(Wakes *k) { for (int i = 0; i < k->n; i++) futex_wake(k->a[i], 1); k->n = 0; if (k->later) { later_run(k->later); k->later = NULL; } }
typedef struct Node { struct Node *next, *prev; struct Waiter *w; } Node;
typedef struct { Obj o; Node *head, *tail; } Waitable;
typedef struct { Waitable w; bool manual, set; } Event;
typedef struct { Waitable w; i32 count, max; } Semaphore;
typedef struct Mutex { Waitable w; struct ThreadObj *owner; u32 depth; bool abandoned; struct Mutex *next, **link; } Mutex;
typedef struct Alarm { i64 due, period, fired_due; u64 seq; void (*fire)(struct Alarm *); _Atomic int at; _Atomic bool configured; } Alarm; // at: chỗ trong đống hẹn giờ, 0 là đang tắt
typedef struct Apc { struct Apc *next, **link; struct Timer *timer; u64 fn, a[4]; } Apc;
typedef struct Timer {
    Waitable w;
    bool manual, set, high;
    i64 due, period; // due < 0: không chạy
    Alarm apc;
    Lock update;
    struct ThreadObj *apc_to;
    struct Timer *next, **link; // armed timers belonging to apc_to, under big
    Apc pending;               // at most one queued completion, even for periodic timers
    i64 dequeued_ns;           // under big, reset when the timer is rearmed
} Timer;

enum { MAX_WAIT = 65 }; // 64 của Windows, thêm một cho hàng đợi thông điệp
typedef struct Waiter { _Atomic u32 wake; int source; bool measure; u32 result; int n; bool all, alertable; struct ThreadObj *thr; Obj **objs; void (*notify)(struct Waiter *, Wakes *); Node node[MAX_WAIT]; } Waiter; // notify: không có luồng nào ngủ, xong thì gọi hàm này (đang giữ khóa big)

enum { FLS_MAX = 4080, TLS_MAX = 64 + 1024 };
typedef struct ThreadObj {
    Waitable w;
    _Atomic bool done, killed;
    bool main;
    u32 act;                          // ngữ cảnh kích hoạt thừa hưởng từ luồng tạo
    bool host, in_pool;               // host: luồng của engine; in_pool: đang phục vụ pool
    bool can_jump;                    // exit_jb đã sẵn
    Thread *t;                        // đổi dưới big lẫn park; giữ một trong hai thì Thread chưa bị giải phóng
    u32 id, code;                     // code: ghi dưới big, và thôi ghi khi đã killed, để mã của TerminateThread không bị đè
    int stage, ideal;
    _Atomic bool no_boost;
    _Atomic u8 io_priority, page_priority, power_policy;
    _Atomic int prio, tid;
    _Atomic u32 alert;                // NtAlertThreadByThreadId
    _Atomic u32 gone;                 // 1: không còn chạy mã nào của chương trình
    _Atomic u32 suspend, parked;      // parked: đang đứng yên ở ranh giới lệnh, trạng thái nằm trọn trong Cpu
    Lock park;
    void *pending;                    // SetThreadContext khi luồng còn ở trong API: áp vào lúc nó ra
    _Atomic u64 affinity;
    u64 start, param;
    void (*native)(void *);
    sigjmp_buf exit_jb;
    Waiter *active, waiter;           // active: khác NULL khi luồng đang nằm trong hàng chờ
    Apc *apc, **apc_end;
    Timer *timers;
    Mutex *owned;
    u64 *tls_ext, *fls;
    u32 fls_cap;
    u32 fls_exiting;
    u64 fls_exit_value;
    u64 born, cpu_ns;
    _Atomic u64 died;
    u16 *desc;
    u16 desc_bytes; // Counted UTF-16, may contain embedded NULs. Both fields protected by big.
    u64 fiber;
    void *work;                       // việc của pool đang chạy
    bool detached_work;
    _Atomic u32 nap; u32 naps, nap_seen; u64 nap_sp, host_low, stack_bytes; // luồng đang ngủ: xem threads_tidy
    struct ThreadObj *next, **link;
    bool listed, background;          // listed: đang nằm trong ended
    u64 dr[6];                        // thanh ghi gỡ lỗi mà tiến trình 32 bit đã đặt
} ThreadObj;

static Lock big;                      // khóa chung cho mọi đối tượng ở trên
static ThreadObj *threads, *ended;     // ended: đã kết thúc nhưng còn người giữ handle
static _Atomic int live = 1;          // số luồng thường còn chạy, kể cả luồng chính

static bool waitable(const Obj *o) { return (o->type >= OBJ_EVENT && o->type <= OBJ_THREAD) || o->type == OBJ_TIMER; }

static bool timer_due(Timer *t) {
    if (t->due < 0) return t->set;
    i64 now = now_ns();
    if (now < t->due) return t->set;
    t->set = true;
    if (t->period) { t->due += t->period; if (t->due <= now) t->due = now + t->period; } else t->due = -1;
    return true;
}

extern bool job_object(const Obj *o) __attribute__((weak)); // nt_proc.c
static bool ready(Obj *o, ThreadObj *me) {
    switch (o->type) {
    case OBJ_EVENT: return ((Event *)o)->set;
    case OBJ_SEMAPHORE: return ((Semaphore *)o)->count > 0;
    case OBJ_MUTEX: return !((Mutex *)o)->owner || ((Mutex *)o)->owner == me;
    case OBJ_THREAD: return ((ThreadObj *)o)->done;
    case OBJ_TIMER: return timer_due((Timer *)o);
    case OBJ_PROCESS: return false;
    case OBJ_OTHER: return !(job_object && job_object(o));
    default: return true; // tệp và các loại khác: luôn sẵn sàng
    }
}

static u32 take(Obj *o, ThreadObj *me) { // trả về WAIT_ABANDONED nếu chủ cũ của mutex chết khi đang giữ
    switch (o->type) {
    case OBJ_EVENT: if (!((Event *)o)->manual) ((Event *)o)->set = false; break;
    case OBJ_TIMER: if (!((Timer *)o)->manual) ((Timer *)o)->set = false; break;
    case OBJ_SEMAPHORE: ((Semaphore *)o)->count--; break;
    case OBJ_MUTEX: {
        Mutex *m = (Mutex *)o;
        if (!me) break;
        if (m->owner) { m->depth++; break; }
        m->owner = me; m->depth = 1;
        m->next = me->owned; m->link = &me->owned; if (m->next) m->next->link = &m->next; me->owned = m;
        if (m->abandoned) { m->abandoned = false; return WAIT_ABANDONED; }
    }
    }
    return 0;
}

static u32 try_take(int n, Obj **objs, bool all, ThreadObj *me) {
    if (!all) {
        for (int i = 0; i < n; i++) if (ready(objs[i], me)) return take(objs[i], me) + i;
        return WAIT_TIMEOUT;
    }
    for (int i = 0; i < n; i++) if (!ready(objs[i], me)) return WAIT_TIMEOUT;
    u32 r = 0;
    for (int i = 0; i < n; i++) r |= take(objs[i], me);
    return r;
}

static void unlink_waiter(Waiter *w) {
    for (int i = 0; i < w->n; i++) {
        if (!waitable(w->objs[i])) continue;
        Waitable *o = (Waitable *)w->objs[i]; Node *n = &w->node[i];
        *(n->prev ? &n->prev->next : &o->head) = n->next;
        *(n->next ? &n->next->prev : &o->tail) = n->prev;
    }
    if (w->thr) w->thr->active = NULL;
}
// Kết thúc lượt chờ. Sau unpark thì không được đụng vào w nữa, trừ địa chỉ futex
static void finish(Waiter *w, u32 result, Wakes *k) {
    unlink_waiter(w);
    w->result = result;
    if (w->notify) { w->notify(w, k); return; }
    if (w->measure) w->source = (int)syscall(SYS_gettid);
    _Atomic u32 *a = &w->wake;
    if (!unpark(a)) return;
    if (k->n < 32) k->a[k->n++] = a; else futex_wake(a, 1);
}
// Đối tượng vừa đổi trạng thái: giao cho người chờ theo thứ tự tới trước
static void signal_obj(Waitable *o, Wakes *k) {
    for (Node *n = o->head, *next; n; n = next) {
        Waiter *w = n->w;
        for (next = n->next; next && next->w == w;) next = next->next;
        if (!ready(&o->o, w->thr)) break;
        u32 r;
        if (w->all) { if ((r = try_take(w->n, w->objs, true, w->thr)) == WAIT_TIMEOUT) continue; }
        else r = take(&o->o, w->thr) + (u32)(n - w->node);
        if (w->all && w->n > 1 && o->o.type == OBJ_EVENT && !w->notify) k->last_event = true;
        finish(w, r, k);
    }
}

static ThreadObj *adopt(void);
static inline ThreadObj *cur(void) { return !self ? NULL : self->obj ? self->obj : adopt(); }

// Under big. Removing a timer must preserve the order of unrelated user/I/O APCs.
static void unlink_apc(ThreadObj *o, Apc *a) {
    *a->link = a->next;
    if (a->next) a->next->link = a->link;
    else o->apc_end = a->link;
    a->link = NULL;
    a->next = NULL;
}
// A callback registration holds the timer alive across CloseHandle. The
// setting thread unlinks its registrations before terminating. Drop the
// registration reference outside big (destruction synchronizes with fire).
static void unlink_timer(Timer *t) {
    if (t->pending.link) unlink_apc(t->apc_to, &t->pending);
    *t->link = t->next;
    if (t->next) t->next->link = t->link;
    t->next = NULL;
    t->link = NULL;
    t->apc_to = NULL;
}
static bool run_apcs(ThreadObj *me) {
    bool ran = false;
    for (;;) {
        lock(&big);
        Apc *a = me->apc;
        if (!a || me->killed) { unlock(&big); return ran; }
        unlink_apc(me, a);
        Apc x = *a;
        bool once = x.timer && !x.timer->period;
        if (once) unlink_timer(x.timer);
        else if (x.timer) x.timer->dequeued_ns = now_ns();
        unlock(&big);
        if (once) obj_put(&x.timer->w.o);
        else if (!x.timer) free(a);
        ran = true;
        guest_call(&self->cpu, x.fn, 4, x.a);
    }
}
// Trước và sau khi ngủ trong một hàm chờ. true: luồng đã bị TerminateThread, hàm C phải trả về ngay (trả lại mọi thứ đang giữ);
// ra tới ranh giới API thì thread_poll sẽ cho luồng dừng hẳn
static bool checkpoint(ThreadObj *me) {
    if (!me) return false;
    for (u32 s; (s = atomic_load(&me->suspend)) && !me->killed;) tracked_wait(&me->suspend, s, -1);
    if (!me->killed) return false;
    if (me->t) atomic_store(&me->t->cpu.poll, 1); // như dying()
    return true;
}

// ---- ngăn xếp của luồng ngủ lâu (mem.tra) ----
// Phần dưới đỉnh ngăn xếp là rác theo quy ước gọi hàm của Windows x64 (không có vùng đỏ), nhưng vẫn chiếm RAM rồi chiếm swap. Luồng ngủ qua hai lượt dọn thì trả nó về máy.
// nap: 0 đang chạy, 1 đang ngủ, 2 luồng nền đang dọn; chủ muốn dậy phải đợi nó dọn xong (vài µs).
void heap_park(void); void heap_unpark(void); // nt_core.c: ngăn heap của luồng này
static _Atomic int awake;                         // số luồng của chương trình không nằm trong hàm chờ; về 0 là mọi luồng đều ngủ (mem.khe)
static bool nap_in(ThreadObj *o) {
    if (!o || !opt_on(OPT_MEM_BACK)) return false;
    if (atomic_fetch_sub_explicit(&awake, 1, memory_order_relaxed) == 1) ram_all_idle(true);
    o->nap_sp = (u64)__builtin_frame_address(0); o->naps++;
    heap_park(); atomic_store_explicit(&o->nap, 1, memory_order_release);
    return true;
}
static void nap_out(ThreadObj *o) {
    if (atomic_fetch_add_explicit(&awake, 1, memory_order_relaxed) == 0) ram_all_idle(false);
    for (u32 e = 1; !atomic_compare_exchange_weak_explicit(&o->nap, &e, 0, memory_order_acquire, memory_order_relaxed); e = 1) sched_yield();
    heap_unpark();
}
static u64 drop_below(u64 low, u64 top) { // trả [low, top)
    u64 pg = (u64)sysconf(_SC_PAGESIZE), n; low = (low + pg - 1) & ~(pg - 1); top &= ~(pg - 1);
    if (low >= top || (n = ram_used(low, top - low)) < 2 * pg) return 0;
    return madvise((void *)low, top - low, MADV_DONTNEED) ? 0 : n;
}
static u64 threads_tidy(int level) { // từng luồng một: luồng nào đang bị dọn mà muốn dậy thì chỉ phải đợi phần của chính nó
    u64 got = 0;
    for (int n = 0; n < 64; n++) {
        ThreadObj *o; ram_yield();
        lock(&big);
        for (o = threads; o; o = o->next) {
            u32 e = 1; if (atomic_load_explicit(&o->nap, memory_order_acquire) != 1 || !o->t || o->nap_seen == o->naps * 2 + 1) continue;
            if (o->nap_seen != o->naps * 2 && level < 2) { if (!n) o->nap_seen = o->naps * 2; continue; } // chỉ lượt đầu đánh dấu, lượt dọn sau mới lấy
            if (atomic_compare_exchange_strong(&o->nap, &e, 2)) { o->nap_seen = o->naps * 2 + 1; break; }
        }
        unlock(&big);
        if (!o) break;
        Thread *t = o->t; u64 sp = t->cpu.r[RSP];
        if (sp > t->stack_low + 65536 && sp <= t->stack_high) got += drop_below(t->stack_low + 32768, sp - 4096); // 32 KB cuối là trang canh. Chừa 4 KB: luồng khác có thể vừa đặt một khung ngay dưới đỉnh rồi mới SetThreadContext
        if (o->host_low && o->nap_sp > o->host_low + 131072) got += drop_below(o->host_low, o->nap_sp - 65536); // chừa chỗ cho park và cho tín hiệu của máy
        atomic_store_explicit(&o->nap, 1, memory_order_release);
    }
    return got;
}

extern bool measure_wait12;
static __thread int wait_source;
typedef struct { u64 pc, ns; int type, source; } WaitSite;
static WaitSite wait_sites[1024];
static pthread_mutex_t sites_mu = PTHREAD_MUTEX_INITIALIZER;
static void wait_sample(u64 pc, int type, int source, u64 ns) {
    pthread_mutex_lock(&sites_mu);
    for (unsigned i = 0; i < 1024; i++) {
        WaitSite *s = &wait_sites[((pc >> 3) + i) & 1023];
        if (!s->ns || (s->pc == pc && s->type == type && s->source == source)) {
            *s = (WaitSite){pc, s->ns + ns, type, source};
            break;
        }
    }
    pthread_mutex_unlock(&sites_mu);
}
static const char *wait_type(int type) {
    switch (type) {
    case OBJ_EVENT: return "event";
    case OBJ_MUTEX: return "mutex";
    case OBJ_SEMAPHORE: return "semaphore";
    case OBJ_THREAD: return "thread";
    case OBJ_PROCESS: return "process";
    case OBJ_TIMER: return "timer";
    case OBJ_FILE: return "file";
    case -2: return "address";
    default: return "multiple";
    }
}
void wait_report12(char *out, size_t size) {
    pthread_mutex_lock(&sites_mu);
    // Cộng theo điểm chờ, giữ TID đóng góp nhiều thời gian nhất.
    for (int i = 0; i < 1024; i++) if (wait_sites[i].ns) {
        WaitSite *s = &wait_sites[i];
        u64 most = s->ns;
        for (int j = i + 1; j < 1024; j++) {
            WaitSite *w = &wait_sites[j];
            if (!w->ns || w->pc != s->pc || w->type != s->type) continue;
            if (w->ns > most) { s->source = w->source; most = w->ns; }
            s->ns += w->ns;
            w->ns = 0;
        }
    }
    for (int k = 0; k < 8 && size; k++) {
        WaitSite *top = wait_sites;
        for (int i = 1; i < 1024; i++) if (wait_sites[i].ns > top->ns) top = wait_sites + i;
        if (!top->ns) break;
        int n = snprintf(out, size, " 0x%llx/%s/%d/%.3f", (unsigned long long)top->pc, wait_type(top->type), top->source, top->ns / 1e6);
        if (n < 0 || (size_t)n >= size) break;
        out += n; size -= n; top->ns = 0;
    }
    memset(wait_sites, 0, sizeof wait_sites);
    pthread_mutex_unlock(&sites_mu);
}
// Check capacity and publish the permits together under big, also for SignalObjectAndWait.
static u32 semaphore_release_locked(Semaphore *s, i32 n, i32 *old, Wakes *k) {
    if (n <= 0 || n > s->max - s->count) return n <= 0 ? ERR_PARAM : ERR_TOO_MANY_POSTS;
    if (old) *old = s->count;
    s->count += n;
    signal_obj(&s->w, k);
    return 0;
}
static u32 wait_signal(Cpu *c, Obj *first, int n, Obj **objs, bool all, i64 deadline, bool alertable) {
    ThreadObj *me = cur();
    Waiter local, *w = me ? &me->waiter : &local;
    w->notify = NULL;
    bool balance = opt_on(OPT_SYNC_BALANCE) && role_presenting();
    w->measure = balance || (measure_wait12 && self && self->id == 0x100);
    alertable = alertable && me;
    if (checkpoint(me)) return WAIT_FAILED;
    for (;;) {
        Wakes k = { 0 };
        lock(&big);
        if (first) {
            if (first->type == OBJ_EVENT) {
                ((Event *)first)->set = true;
                signal_obj((Waitable *)first, &k);
            } else {
                u32 e = semaphore_release_locked((Semaphore *)first, 1, NULL, &k);
                if (e) { unlock(&big); set_err(c, e); return WAIT_FAILED; }
            }
            first = NULL;
        }
        u32 r = WAIT_TIMEOUT;
        if (alertable && me->apc) r = WAIT_APC;
        else if (n) r = try_take(n, objs, all, me);
        if (r != WAIT_TIMEOUT || !deadline) {
            unlock(&big); wakes_run(&k);
            // A concurrent cancellation can remove the only APC after wake.
            if (r == WAIT_APC && !run_apcs(me)) {
                if (checkpoint(me)) return WAIT_FAILED;
                continue;
            }
            return r;
        }
        i64 until = deadline;
        atomic_store_explicit(&w->wake, 0, memory_order_relaxed);
        w->source = 0;
        w->n = n; w->all = all; w->alertable = alertable; w->thr = me; w->objs = objs;
        for (int i = 0; i < n; i++) {
            if (!waitable(objs[i])) continue;
            Waitable *o = (Waitable *)objs[i]; Node *nd = &w->node[i];
            nd->w = w; nd->next = NULL; nd->prev = o->tail;
            *(o->tail ? &o->tail->next : &o->head) = nd; o->tail = nd;
            // Đồng hồ không cần ai canh: người chờ tự dậy đúng giờ
            if (o->o.type == OBJ_TIMER) { i64 d = ((Timer *)o)->due; if (d >= 0 && (until < 0 || d < until)) until = d; }
        }
        int dependency = 0;
        if (balance && n == 1) {
            if (objs[0]->type == OBJ_THREAD) dependency = ((ThreadObj *)objs[0])->tid;
            if (objs[0]->type == OBJ_MUTEX && ((Mutex *)objs[0])->owner)
                dependency = ((Mutex *)objs[0])->owner->tid;
        }
        if (me) me->active = w;
        unlock(&big); wakes_run(&k);
        if (dependency) role_dependency(dependency, 0);
        bell_ring(); // luồng này hết việc: ai đang ngủ gà chờ kết quả của nó thì dậy xem ngay
        u64 wait_at = fl_on() && n ? fl_now() : 0;
        bool nap = nap_in(me); park(&w->wake, until); if (nap) nap_out(me);
        if (wait_at) fl_sync += fl_now() - wait_at;
        if (atomic_load_explicit(&w->wake, memory_order_acquire) != 1) {
            lock(&big);
            if (atomic_load_explicit(&w->wake, memory_order_relaxed) != 1) { unlink_waiter(w); w->result = until == deadline ? WAIT_TIMEOUT : WAIT_AGAIN; }
            unlock(&big);
        }
        if (checkpoint(me)) return WAIT_FAILED;
        if (w->result == WAIT_AGAIN) continue;
        if (balance && w->source) role_dependency(w->source, 0);
        if (w->measure) wait_source = w->source;
        r = w->result;
        if (r == WAIT_APC && !run_apcs(me)) {
            if (checkpoint(me)) return WAIT_FAILED;
            continue;
        }
        return r;
    }
}
bool thread_checkpoint(void) { return checkpoint(cur()); }
u32 wait_objs(int n, Obj **objs, bool all, i64 deadline, bool alertable) { return wait_signal(NULL, NULL, n, objs, all, deadline, alertable); }

// ---- tạo đối tượng ----
static void plain_destroy(Obj *o) { free(o); }
static void mutex_destroy(Obj *o) {
    Mutex *m = (Mutex *)o;
    lock(&big); if (m->owner) { *m->link = m->next; if (m->next) m->next->link = m->link; } unlock(&big);
    free(m);
}
static bool alarm_set(Alarm *a, i64 due, i64 period);
static void timer_destroy(Obj *o) { Timer *t = (Timer *)o; alarm_set(&t->apc, -1, 0); free(t); }

Obj *event_new(bool manual, bool set) { Event *e = calloc(1, sizeof *e); obj_init(&e->w.o, OBJ_EVENT, plain_destroy); e->manual = manual; e->set = set; return &e->w.o; }
static Obj *semaphore_new(i32 count, i32 max) { Semaphore *s = calloc(1, sizeof *s); obj_init(&s->w.o, OBJ_SEMAPHORE, plain_destroy); s->count = count; s->max = max; return &s->w.o; }
static Obj *mutex_new(bool own) {
    Mutex *m = calloc(1, sizeof *m); obj_init(&m->w.o, OBJ_MUTEX, mutex_destroy);
    if (own) { ThreadObj *me = cur(); lock(&big); take(&m->w.o, me); unlock(&big); }
    return &m->w.o;
}
static Obj *timer_new(u32 flags) { Timer *t = calloc(1, sizeof *t); obj_init(&t->w.o, OBJ_TIMER, timer_destroy); t->manual = flags & 1; t->high = flags & 2; t->due = -1; return &t->w.o; }

enum { EVENT_SET, EVENT_RESET, EVENT_PULSE };
static bool event_change(Obj *o, int op) {
    Event *e = (Event *)o;
    lock(&big);
    bool previous = e->set;
    e->set = op != EVENT_RESET;
    if (op == EVENT_RESET || !e->w.head) {
        if (op == EVENT_PULSE) e->set = false;
        unlock(&big);
        return previous;
    }
    Wakes k = { 0 };
    signal_obj(&e->w, &k);
    if (op == EVENT_PULSE) e->set = false;
    unlock(&big);
    wakes_run(&k);
    if (op == EVENT_SET && k.last_event && opt_on(OPT_SYNC_TAIL)) role_last();
    return previous;
}
void event_set(Obj *o) { event_change(o, EVENT_SET); }
void event_reset(Obj *o) { event_change(o, EVENT_RESET); }
bool event_peek(Obj *o, bool *manual, bool *set);
bool event_peek(Obj *o, bool *manual, bool *set) { // chỉ event thường, không phải event đại diện cho tiến trình
    if (o->type != OBJ_EVENT || o->destroy != plain_destroy) return false;
    Event *e = (Event *)o; lock(&big); *manual = e->manual; *set = e->set; unlock(&big); return true;
}

#define API(name) static u64 f_##name(__attribute__((unused)) Cpu *c)
static u64 fail(Cpu *c, u32 e) { set_err(c, e); return 0; }

static const char *obj_name(Cpu *c, int i, bool wide, char *buf) {
    u64 p = arg(c, i);
    if (!p) return NULL;
    if (!wide) return (const char *)p;
    w2a((const u16 *)p, -1, buf, 520);
    return buf;
}
// Gắn tên và lấy handle. Trùng tên cùng loại: trả đối tượng đang có và báo ERROR_ALREADY_EXISTS
extern Obj *sync_handle(Cpu *, u64, int, u32);
extern int sync_group(Cpu *, const u64 *, Obj **, int);
extern u64 handle_new_access(Obj *, u32);
extern u32 sync_name(const char *name, char *out, size_t cap) __attribute__((weak)); extern bool sync_name_taken(const char *name);
extern bool obj_access_ok(const void *, u32); // nt_core_sec.h: DACL chương trình đã đặt
static u64 publish_access(Cpu *c, Obj *o, const char *name, u32 access) {
    char key[300]; const u32 bad = sync_name && name && *name ? sync_name(name, key, sizeof key) : 0; // nt_proc.c: bỏ tiền tố, không gian tên riêng, tên quá dài
    if (bad || (name && *name && sync_name_taken(name))) { obj_put(o); return fail(c, bad ? bad : ERR_BAD_HANDLE); }
    u32 e = 0;
    while (name && *name && !named_set(name, o)) {
        Obj *old = named_get(name);
        if (!old) continue;
        int type = o->type;
        obj_put(o); o = old;
        if (old->type != type) { obj_put(old); return fail(c, ERR_BAD_HANDLE); }
        if (!obj_access_ok(o, access)) { obj_put(o); return fail(c, 5); }
        e = ERR_EXISTS; break;
    }
    u64 h = handle_new_access(o, access);
    if (!h) { obj_put(o); return fail(c, ERR_NO_MEMORY); }
    set_err(c, e);
    return h;
}
static u64 publish(Cpu *c, Obj *o, const char *name) { return publish_access(c, o, name, ~0u); }
static u64 open_named(Cpu *c, int type, bool wide) {
    char buf[520]; const char *name = obj_name(c, 2, wide, buf);
    if (!name) return fail(c, ERR_PARAM);
    if (!*name) return fail(c, ERR_BAD_HANDLE);
    Obj *o = named_get(name);
    if (!o) return fail(c, ERR_NOT_FOUND);
    if (o->type != type) { obj_put(o); return fail(c, ERR_BAD_HANDLE); }
    if (!obj_access_ok(o, U32(0))) { obj_put(o); return fail(c, 5); }
    u64 h = handle_new_access(o, U32(0));
    if (!h) obj_put(o);
    return h;
}
static u64 inherit_named(Cpu *c, u64 h) {
    if (h && arg(c, 0) && *(u32 *)(arg(c, 0) + 16)) handle_flag(h, 1);
    return h;
}
#define NAMED(fn, W, nameidx, make) API(fn) { char buf[520]; if (nameidx == 1 && U32(2) & ~(#fn[6] == 'M' ? 1u : 3u)) return fail(c, ERR_PARAM); const char *name = obj_name(c, nameidx, W, buf); return inherit_named(c, publish_access(c, make, name, nameidx == 1 ? U32(3) : ~0u)); }
NAMED(CreateEventW, true, 3, event_new(U32(1), U32(2)))
NAMED(CreateEventA, false, 3, event_new(U32(1), U32(2)))
NAMED(CreateEventExW, true, 1, event_new(U32(2) & 1, U32(2) & 2))
NAMED(CreateEventExA, false, 1, event_new(U32(2) & 1, U32(2) & 2))
NAMED(CreateMutexExW, true, 1, mutex_new(U32(2) & 1))
NAMED(CreateMutexExA, false, 1, mutex_new(U32(2) & 1))
NAMED(CreateWaitableTimerW, true, 2, timer_new(!!U32(1)))
NAMED(CreateWaitableTimerA, false, 2, timer_new(!!U32(1)))
static u64 create_timer_ex(Cpu *c, bool wide) {
    char buf[520];
    if (U32(2) & ~3u) return fail(c, ERR_PARAM);
    return inherit_named(c, publish_access(c, timer_new(U32(2)), obj_name(c, 1, wide, buf), U32(3)));
}
API(CreateWaitableTimerExW) { return create_timer_ex(c, true); }
API(CreateWaitableTimerExA) { return create_timer_ex(c, false); }

// CreateMutex trên tên đã có thì không được chiếm sẵn, nên tạo trống rồi mới lấy
static u64 create_mutex(Cpu *c, bool wide) {
    char buf[520]; const char *name = obj_name(c, 2, wide, buf);
    if (!name || !*name) return publish(c, mutex_new(U32(1)), NULL);
    u64 h = publish(c, mutex_new(false), name);
    if (h && U32(1) && get_err(c) != ERR_EXISTS) { Obj *o = handle_get(h, OBJ_MUTEX); if (o) { wait_objs(1, &o, false, 0, false); obj_put(o); } set_err(c, 0); }
    return h;
}
API(CreateMutexW) { return create_mutex(c, true); }
API(CreateMutexA) { return create_mutex(c, false); }
static u64 create_semaphore(Cpu *c, bool wide, bool ex) { // bản Ex: (.., cờ = 0, quyền)
    if (ex && U32(4)) return fail(c, ERR_PARAM);
    char buf[520]; const char *name = obj_name(c, 3, wide, buf);
    if (I32(2) <= 0 || I32(1) < 0 || I32(1) > I32(2)) return fail(c, ERR_PARAM);
    return publish_access(c, semaphore_new(I32(1), I32(2)), name, ex ? U32(5) : ~0u);
}
API(CreateSemaphoreW) { return create_semaphore(c, true, false); }
API(CreateSemaphoreA) { return create_semaphore(c, false, false); }
API(CreateSemaphoreExW) { return create_semaphore(c, true, true); }
API(CreateSemaphoreExA) { return create_semaphore(c, false, true); }
API(OpenEventW) { return open_named(c, OBJ_EVENT, true); }
API(OpenEventA) { return open_named(c, OBJ_EVENT, false); }
API(OpenMutexW) { return open_named(c, OBJ_MUTEX, true); }
API(OpenMutexA) { return open_named(c, OBJ_MUTEX, false); }
API(OpenSemaphoreW) { return open_named(c, OBJ_SEMAPHORE, true); }
API(OpenSemaphoreA) { return open_named(c, OBJ_SEMAPHORE, false); }
API(OpenWaitableTimerW) { return open_named(c, OBJ_TIMER, true); }

static u64 event_op(Cpu *c, int op, u32 *previous) {
    Obj *o = sync_handle(c, arg(c, 0), OBJ_EVENT, 2);
    if (!o) return 0;
    bool old = event_change(o, op);
    obj_put(o);
    if (previous) *previous = old;
    return 1;
}
API(SetEvent) { return event_op(c, EVENT_SET, NULL); }
API(ResetEvent) { return event_op(c, EVENT_RESET, NULL); }
API(PulseEvent) { return event_op(c, EVENT_PULSE, NULL); }

static u32 mutex_release(Mutex *m, ThreadObj *me) {
    Wakes k = { 0 };
    lock(&big);
    if (m->owner != me) { unlock(&big); return ERR_NOT_OWNER; }
    if (!--m->depth) { m->owner = NULL; *m->link = m->next; if (m->next) m->next->link = m->link; signal_obj(&m->w, &k); }
    unlock(&big); wakes_run(&k);
    return 0;
}
API(ReleaseMutex) {
    Obj *o = handle_get(arg(c, 0), OBJ_MUTEX);
    if (!o) return 0;
    u32 e = mutex_release((Mutex *)o, cur());
    obj_put(o);
    return e ? fail(c, e) : 1;
}
static u32 semaphore_release(Semaphore *s, i32 n, i32 *old) {
    Wakes k = { 0 };
    lock(&big);
    u32 e = semaphore_release_locked(s, n, old, &k);
    unlock(&big); wakes_run(&k);
    return e;
}
API(ReleaseSemaphore) {
    Obj *o = sync_handle(c, arg(c, 0), OBJ_SEMAPHORE, 2);
    if (!o) return 0;
    u32 e = semaphore_release((Semaphore *)o, I32(1), P(i32, 2));
    obj_put(o);
    return e ? fail(c, e) : 1;
}

// ---- hàm chờ ----
static u32 wait_handles(Cpu *c, int n, const u64 *h, bool all, i64 deadline, bool alertable) {
    Obj *o[MAX_WAIT]; u32 r = WAIT_FAILED; int got = 0;
    if (n < 1 || n > 64) { set_err(c, ERR_PARAM); return r; }
    if (n > 1 && opt_on(OPT_NT_WAIT)) got = sync_group(c, h, o, n);
    else while (got < n && (o[got] = sync_handle(c, h[got], OBJ_ANY, 0x100000))) got++;
    if (got == n) {
        // Hai handle khác số vẫn có thể trỏ tới cùng đối tượng.
        if (all && n > 1) for (int i = 1; i < n; i++) for (int j = 0; j < i; j++)
            if (o[i] == o[j]) { set_err(c, ERR_PARAM); goto release; }
        i64 start = measure_wait12 && self && self->id == 0x100 ? now_ns() : 0;
        if (start) wait_source = 0;
        extern bool port_is(Obj *o); extern bool port_ready(Obj *o, i64 deadline);
        if (n == 1 && o[0]->type == OBJ_OTHER && port_is(o[0])) r = port_ready(o[0], deadline) ? 0 : WAIT_TIMEOUT; // cổng hoàn tất: báo khi có gói
        else if (n == 1 && o[0]->type == OBJ_FILE) {
            struct pollfd p = { handle_fd(h[0]), POLLIN, 0 };
            i64 left = deadline <= 0 ? deadline : (deadline - now_ns() + 999999) / 1000000;
            u64 wait_at = fl_on() && left ? fl_now() : 0;
            r = p.fd < 0 || poll(&p, 1, left > INT_MAX ? INT_MAX : (int)left) != 0 ? 0 : WAIT_TIMEOUT;
            if (wait_at) fl_sync += fl_now() - wait_at;
        } else {
            r = wait_objs(n, o, all && n > 1, deadline, alertable);
            if (r == WAIT_TIMEOUT && !deadline && self && opt_on(OPT_SYNC_PARK)) { // hỏi mà không chờ, lặp mãi: chờ thật một giấc ngắn trên chính đối tượng đó, có tín hiệu là dậy ngay
                const i64 nap = spin_turn(spin_gap(), NAP_AFTER, NAP_MOST, 16);
                if (nap) { opt_count(OPT_SYNC_PARK, (u64)nap / 1000); r = wait_objs(n, o, all && n > 1, now_ns() + nap, alertable); }
                spin.last = now_ns();
            }
        }
        if (start) {
            u32 idx = r >= WAIT_ABANDONED ? r - WAIT_ABANDONED : r;
            int type = n == 1 ? (int)o[0]->type : !all && idx < (u32)n ? (int)o[idx]->type : -1;
            wait_sample(arg_home(c)[-1], type, wait_source, now_ns() - start);
        }
    }
release:
    while (got) obj_put(o[--got]);
    return r;
}
API(WaitForSingleObject) { u64 h = arg(c, 0); return wait_handles(c, 1, &h, false, deadline_ms(U32(1)), false); }
API(WaitForSingleObjectEx) { u64 h = arg(c, 0); return wait_handles(c, 1, &h, false, deadline_ms(U32(1)), U32(2)); }
static bool real_handles(Cpu *c, u32 n, const u64 *h) { for (u32 i = 0; i < n && n <= 64; i++) if (h[i] == ~0ull - 1 || (u32)h[i] == ~0u) { set_err(c, ERR_BAD_HANDLE); return false; } return true; } // chờ nhiều thì handle giả không được nhận
API(WaitForMultipleObjects) { if (!real_handles(c, U32(0), P(u64, 1))) return WAIT_FAILED; return wait_handles(c, I32(0), P(u64, 1), U32(2), deadline_ms(U32(3)), false); }
API(WaitForMultipleObjectsEx) { if (!real_handles(c, U32(0), P(u64, 1))) return WAIT_FAILED; return wait_handles(c, I32(0), P(u64, 1), U32(2), deadline_ms(U32(3)), U32(4)); }
API(SignalObjectAndWait) {
    Obj *a = sync_handle(c, arg(c, 0), OBJ_ANY, 2), *b = a ? sync_handle(c, arg(c, 1), OBJ_ANY, 0x100000) : NULL; u32 r = WAIT_FAILED;
    if (b) {
        if (a->type == OBJ_MUTEX) { u32 e = mutex_release((Mutex *)a, cur()); if (e) set_err(c, e); else r = wait_objs(1, &b, false, deadline_ms(U32(2)), U32(3)); }
        else if (a->type == OBJ_EVENT || a->type == OBJ_SEMAPHORE) r = wait_signal(c, a, 1, &b, false, deadline_ms(U32(2)), U32(3));
        else set_err(c, ERR_BAD_HANDLE);
    }
    obj_put(a); obj_put(b);
    return r;
}
static u64 sleep_ms(u32 ms, bool alertable) {
    ThreadObj *me = cur();
    if (!ms) {
        if (alertable && wait_objs(0, NULL, false, 0, true) == WAIT_APC) return WAIT_APC;
        if (!alertable) checkpoint(me);
        spin_yield(); return 0;
    }
    return wait_objs(0, NULL, false, deadline_ms(ms), alertable) == WAIT_APC ? WAIT_APC : 0;
}
API(Sleep) { return sleep_ms(U32(0), false); }
API(SleepEx) { return sleep_ms(U32(0), U32(1)); }
API(SwitchToThread) { checkpoint(cur()); return spin_yield(); }

// ---- đồng hồ báo: một luồng của máy ngủ tới giờ gần nhất ----
static Lock alarm_lock;
static Alarm **heap;                 // đống nhị phân theo giờ nổ, đánh số từ 1; cùng giờ thì ai đặt trước nổ trước
static int heap_n, heap_cap;
static u64 heap_seq;
static _Atomic u32 alarm_seq;
static bool alarm_running;
static __thread bool in_alarm;       // luồng báo giờ gọi lại alarm_set từ trong fire: khóa đang giữ sẵn

static bool sooner(const Alarm *a, const Alarm *b) { return a->due != b->due ? a->due < b->due : a->seq < b->seq; }
static void heap_put(int i, Alarm *a) { heap[i] = a; atomic_store_explicit(&a->at, i, memory_order_relaxed); }
static void heap_fix(int i, Alarm *a) { // a đang muốn đứng ở ô i: đẩy lên hay xuống tới đúng chỗ
    for (; i > 1 && sooner(a, heap[i / 2]); i /= 2) heap_put(i, heap[i / 2]);
    for (int k; (k = 2 * i) <= heap_n; i = k) { if (k < heap_n && sooner(heap[k + 1], heap[k])) k++; if (!sooner(heap[k], a)) break; heap_put(i, heap[k]); }
    heap_put(i, a);
}
static void alarm_insert(Alarm *a) {
    if (heap_n + 1 >= heap_cap) { heap_cap = heap_cap ? heap_cap * 2 : 64; heap = realloc(heap, (size_t)heap_cap * sizeof *heap); if (!heap) die("hết bộ nhớ"); }
    a->seq = heap_seq++; heap_n++;
    heap_fix(heap_n, a);
}
static void alarm_remove(Alarm *a) { int i = a->at; if (!i) return; Alarm *last = heap[heap_n--]; atomic_store_explicit(&a->at, 0, memory_order_relaxed); if (last != a) heap_fix(i, last); }
extern void role_worker(void);
static void *alarm_main(void *unused) {
    role_worker();
    (void)unused;
    in_alarm = true; prctl(PR_SET_NAME, "vg-alarm"); prctl(PR_SET_TIMERSLACK, 1);
    for (;;) {
        lock(&alarm_lock);
        u32 seq = atomic_load(&alarm_seq);
        i64 now = now_ns();
        for (Alarm *a; heap_n && (a = heap[1])->due <= now;) {
            a->fired_due = a->due;
            alarm_remove(a);
            if (a->period) { a->due += a->period; if (a->due <= now) a->due = now + a->period; alarm_insert(a); }
            a->fire(a);
        }
        i64 until = heap_n ? heap[1]->due : -1;
        unlock(&alarm_lock);
        tracked_wait(&alarm_seq, seq, until);
    }
    return NULL;
}
static void host_thread(void *(*fn)(void *), void *arg) {
    pthread_t p; pthread_attr_t a;
    pthread_attr_init(&a); pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED); pthread_attr_setstacksize(&a, 256 << 10);
    role_create(&p, &a, fn, arg); pthread_attr_destroy(&a);
}
// due < 0: tắt. Khi hàm trả về thì fire của lượt cũ chắc chắn không còn chạy
static bool alarm_set(Alarm *a, i64 due, i64 period) {
    if (due < 0 && !a->fire) return false;
    if (!in_alarm) lock(&alarm_lock);
    // A fired one-shot is still configured until explicitly cleared. The
    // Ex API instead reports whether a pending alarm was actually replaced.
    bool pending = a->at != 0;
    a->configured = due >= 0;
    alarm_remove(a);
    bool kick = false;
    if (due >= 0) {
        a->due = due; a->period = period; alarm_insert(a);
        kick = heap[1] == a;
        if (!alarm_running) { alarm_running = true; host_thread(alarm_main, NULL); }
        if (kick) atomic_fetch_add(&alarm_seq, 1);
    }
    if (!in_alarm) unlock(&alarm_lock);
    if (kick && sleep_pending(&alarm_seq)) futex_wake(&alarm_seq, 1);
    return pending;
}

static u64 filetime_now(void) { struct timespec t; clock_gettime(CLOCK_REALTIME, &t); return (u64)t.tv_sec * 10000000 + t.tv_nsec / 100 + 116444736000000000ull; }
// Mốc kiểu Windows, đơn vị 100 ns: âm là tính từ bây giờ, dương là giờ tuyệt đối
static i64 due_ns(i64 ft) {
    if (ft == INT64_MIN) return INT64_MAX;
    i64 now = now_ns(), d = ft <= 0 ? -ft : ft - (i64)filetime_now();
    if (d < 0) d = 0;
    return d > (INT64_MAX - now) / 100 ? INT64_MAX : now + d * 100;
}
static i64 due_opt(const i64 *t) { return !t ? -1 : *t == 0 ? 0 : due_ns(*t); } // tham số LARGE_INTEGER* của hàm Nt

static void append_apc(ThreadObj *o, Apc *x, Wakes *k) { // big held
    if (!o->apc) o->apc_end = &o->apc;
    x->link = o->apc_end;
    *o->apc_end = x; o->apc_end = &x->next;
    if (o->active && o->active->alertable) finish(o->active, WAIT_APC, k);
}
void thread_queue_apc(Obj *thread, u64 fn, int n, const u64 *a) { // n <= 4
    ThreadObj *o = (ThreadObj *)thread; Apc *x = calloc(1, sizeof *x); x->fn = fn; memcpy(x->a, a, (size_t)n * 8);
    Wakes k = { 0 };
    lock(&big);
    append_apc(o, x, &k);
    unlock(&big); wakes_run(&k);
}
static void queue_apc(ThreadObj *o, u64 fn, u64 a, u64 b, u64 d) { thread_queue_apc(&o->w.o, fn, 3, (u64[]){ a, b, d }); }
static void timer_apc(Alarm *a) {
    Timer *t = (Timer *)((char *)a - offsetof(Timer, apc));
    Wakes k = { 0 };
    lock(&big);
    ThreadObj *o = t->apc_to;
    // A waiter may observe a tick in timer_due() and dispatch a pending APC
    // before the alarm worker takes big for that same tick. Expirations at
    // or before dequeue were covered by the old APC. Keep later ticks.
    if (o && !o->done && !o->killed && !t->pending.link &&
        (!t->dequeued_ns || a->fired_due > t->dequeued_ns)) {
        u64 ft = filetime_now();
        t->pending.a[1] = (u32)ft;
        t->pending.a[2] = ft >> 32;
        append_apc(o, &t->pending, &k);
    }
    unlock(&big); wakes_run(&k);
}
static u64 timer_start(Cpu *c, i64 due, i64 period, u64 fn, u64 param, u8 *previous) {
    Obj *o = sync_handle(c, arg(c, 0), OBJ_TIMER, 2);
    if (!o) return 0;
    Timer *t = (Timer *)o; Wakes k = { 0 };
    if (period < 0 || (t->high && fn)) { obj_put(o); return fail(c, ERR_PARAM); }
    ThreadObj *target = due >= 0 && fn ? cur() : NULL;
    lock(&t->update);
    alarm_set(&t->apc, -1, 0);
    lock(&big);
    // Expiry is lazy. Capture it even when cancelling without a prior wait.
    bool was = timer_due(t);
    bool replacing = t->apc_to != NULL;
    if (replacing) unlink_timer(t);
    if (target) {
        obj_ref(o);
        t->apc_to = target;
        t->dequeued_ns = 0;
        t->link = &target->timers;
        t->next = target->timers;
        if (t->next) t->next->link = &t->next;
        target->timers = t;
        t->pending = (Apc){ .timer = t, .fn = fn, .a = { param } };
        t->apc.fire = timer_apc;
    }
    t->due = due; t->period = period * 1000000;
    if (due >= 0) t->set = false;
    for (Node *n; due >= 0 && (n = t->w.head);) finish(n->w, WAIT_AGAIN, &k); // người đang chờ tính lại giờ dậy
    unlock(&big); wakes_run(&k);
    if (target) alarm_set(&t->apc, due, period * 1000000);
    unlock(&t->update);
    if (replacing) obj_put(o);
    obj_put(o);
    if (previous) *previous = was;
    return 1;
}
API(SetWaitableTimer) { return timer_start(c, due_ns(*P(i64, 1)), I32(2), arg(c, 3), arg(c, 4), NULL); }
API(CancelWaitableTimer) { return timer_start(c, -1, 0, 0, 0, NULL); }
u64 vg_timer_change(Cpu *c, bool cancel) {
    if (cancel) return timer_start(c, -1, 0, 0, 0, P(u8,1));
    return timer_start(c, due_ns(*P(i64,1)), I32(5), arg(c,2), arg(c,3), P(u8,6));
}
u32 vg_timer_snapshot(Cpu *c, u64 h, i64 *left, bool *state) {
    u32 saved = get_err(c);
    set_err(c, 6);
    Obj *o = sync_handle(c, h, OBJ_ANY, 1);
    u32 err = get_err(c);
    set_err(c, saved);
    if (!o) return err == 5 ? 0xc0000022u : 0xc0000008u;
    if (o->type != OBJ_TIMER) { obj_put(o); return 0xc0000024u; }
    Timer *t = (Timer *)o;
    lock(&big);
    *state = timer_due(t);
    *left = t->due < 0 ? 0 : (t->due - now_ns()) / 100;
    unlock(&big);
    obj_put(o);
    return 0;
}

// ---- vòng đời luồng ----
static void thread_destroy(Obj *o) {
    ThreadObj *t = (ThreadObj *)o;
    if (t->listed) { lock(&big); *t->link = t->next; if (t->next) t->next->link = t->link; unlock(&big); }
    for (Apc *a = t->apc, *n; a; a = n) { n = a->next; free(a); }
    free(t->tls_ext); free(t->fls); free(t->desc); free(t);
}
static ThreadObj *thread_obj_new(Thread *t) {
    ThreadObj *o = calloc(1, sizeof *o);
    obj_init(&o->w.o, OBJ_THREAD, thread_destroy);
    o->t = t; o->id = t->id; o->code = 259; o->born = filetime_now(); o->affinity = thread_mask();
    atomic_init(&o->no_boost, false);
    atomic_init(&o->io_priority, 2);   // IoPriorityNormal
    atomic_init(&o->page_priority, 5); // MEMORY_PRIORITY_NORMAL
    atomic_init(&o->power_policy, 0);  // bits 0,1: guest ControlMask and StateMask for EXECUTION_SPEED
    t->obj = o;
    lock(&big); o->next = threads; o->link = &threads; if (threads) threads->link = &o->next; threads = o; unlock(&big);
    return o;
}
// TerminateThread tới một luồng đang ngủ trong read, poll, accept...: tín hiệu này không làm gì, chỉ để lời gọi nhân trả EINTR
static int nudge_signal(void) { return SIGRTMIN + 5; }
static void nudged(int sig) { (void)sig; }
static void nudge(int tid) { if (tid) syscall(SYS_tgkill, getpid(), tid, nudge_signal()); }
static ThreadObj *adopt(void) { // luồng chính, hoặc luồng do tệp khác tự mở
    ThreadObj *o = thread_obj_new(self);
    o->main = true; o->tid = (int)syscall(SYS_gettid);
    prctl(PR_SET_TIMERSLACK, 1); // mặc định là 50 us, quá thô cho nhịp khung hình
    return o;
}
static Obj *current_thread_obj(void) { return (Obj *)cur(); }
static __attribute__((constructor)) void thread_init(void) {
    ncpu = (int)sysconf(_SC_NPROCESSORS_ONLN); if (ncpu < 1) ncpu = 1;
    if (ncpu == 1) spin_limit = 0;
    pseudo_thread_obj = current_thread_obj;
    struct sigaction a = { .sa_handler = nudged, .sa_flags = SA_ONSTACK }; // không SA_RESTART
    sigemptyset(&a.sa_mask); sigaction(nudge_signal(), &a, NULL);
}
Thread *thread_of_obj(Obj *o) { return o && o->type == OBJ_THREAD ? ((ThreadObj *)o)->t : NULL; }

static struct { bool used, closing; u64 cb; } fls_slot[FLS_MAX];
static Lock tls_lock;
// Mỗi fiber có bảng FLS riêng. Fiber đang chạy thì bảng nằm ở ThreadObj, nên FlsGetValue không tốn thêm gì; fiber đang nghỉ thì cất ở đây.
struct FlsBox { u64 *slots; u32 cap; struct FlsBox *next, **link; };
static struct FlsBox *fls_boxes; // giữ tls_lock
static void fls_store(struct FlsBox *b, u64 *slots, u32 cap) { if (!cap) return; b->slots = slots; b->cap = cap; b->next = fls_boxes; b->link = &fls_boxes; if (fls_boxes) fls_boxes->link = &b->next; fls_boxes = b; }
static u32 fls_load(struct FlsBox *b, u64 **slots) { u32 n = b->cap; *slots = b->slots; if (n) { *b->link = b->next; if (b->next) b->next->link = b->link; } b->slots = NULL; b->cap = 0; return n; }
void fls_switch(struct FlsBox *from, struct FlsBox *to); void fls_switch(struct FlsBox *from, struct FlsBox *to) { // đổi fiber trên luồng này
    ThreadObj *o = cur(); if (!o->fls_cap && !to->cap) return;
    lock(&tls_lock); fls_store(from, o->fls, o->fls_cap); o->fls_cap = fls_load(to, &o->fls); unlock(&tls_lock);
}
void fls_drop(struct FlsBox *b); void fls_drop(struct FlsBox *b) { // fiber bị xóa: gọi callback cho từng giá trị nó còn giữ
    if (!b->cap) return;
    u64 *slots; lock(&tls_lock); u32 n = fls_load(b, &slots);
    for (u32 i = 1; i < n; i++) {
        u64 v = slots[i], cb = fls_slot[i].cb; if (!v || !cb) continue;
        unlock(&tls_lock); guest_call(&self->cpu, cb, 1, &v); lock(&tls_lock);
    }
    unlock(&tls_lock); free(slots);
}
void fls_run_callbacks(void) {
    ThreadObj *o = cur();
    if (!o || !o->fls) return;
    // Claim each value exactly once against a concurrent FlsFree. Never run
    // guest code while holding the slot lock (callbacks can access FLS).
    lock(&tls_lock);
    for (u32 i = 1; i < o->fls_cap; i++) {
        u64 v = o->fls[i], cb = fls_slot[i].cb;
        if (!v) continue;
        o->fls[i] = 0;
        if (cb) {
            // Windows exposes the old value during thread teardown only.
            // Keep it outside the array so concurrent FlsFree cannot claim it.
            o->fls_exiting = i;
            o->fls_exit_value = v;
            unlock(&tls_lock);
            guest_call(&self->cpu, cb, 1, &v);
            lock(&tls_lock);
            o->fls_exiting = 0;
            o->fls_exit_value = 0;
        }
    }
    unlock(&tls_lock);
}

static _Atomic int class_nice;        // phần của lớp tiến trình
// Base priority exposed to the guest, independent of whether the Android
// scheduler accepted setpriority(). Dynamic Windows boosts are not modeled.
static int guest_thread_priority(int delta) {
    int n = atomic_load(&class_nice);
    int base = n == 10 ? 4 : n == 5 ? 6 : n == -3 ? 10 : n == -6 ? 13 : n == -10 ? 24 : 8;
    // A realtime thread can keep an extended delta during a class change.
    // Saturate before adding, including out-of-range values set via NT.
    int low = base == 24 ? 16 : 1, high = base == 24 ? 31 : 15;
    if (delta <= low - base) return low;
    if (delta >= high - base) return high;
    return base + delta;
}
static void apply_priority(ThreadObj *o) {
    static const i8 nice_of[] = { 10, 5, 0, -4, -8 };
    int p = o->prio, n = atomic_load(&class_nice) + (p <= -15 ? 19 : p >= 15 ? -16 : nice_of[(p < -2 ? -2 : p > 2 ? 2 : p) + 2]);
    if ((o->power_policy & 2 || o->background) && n < 15) n = 15;
    if (o->tid) setpriority(PRIO_PROCESS, o->tid, n < -20 ? -20 : n > 19 ? 19 : n); // không được phép thì thôi
}
void thread_priority_class(u32 cls) { // SetPriorityClass (nt_core.c) gọi
    int n = cls == 0x40 ? 10 : cls == 0x4000 ? 5 : cls == 0x8000 ? -3 : cls == 0x80 ? -6 : cls == 0x100 ? -10 : 0;
    if (atomic_exchange(&class_nice, n) == n) return;
    cur(); lock(&big); for (ThreadObj *o = threads; o; o = o->next) apply_priority(o); unlock(&big);
}

// Ba chặng: chạy, dọn FLS, báo DllMain. ExitThread gọi ở chặng nào cũng nhảy về đây rồi sang chặng kế
static void set_code(ThreadObj *o, u32 v) { lock(&big); if (!o->done && !o->killed) o->code = v; unlock(&big); }
static u64 start_gate(void) { static _Atomic u64 at; u64 v = atomic_load(&at); if (!v) atomic_store(&at, v = api_address("ntdll", "RtlUserThreadStart")); return v; } // chỗ mọi luồng bắt đầu, theo CONTEXT
static void run_stages(ThreadObj *o) {
    Thread *t = o->t;
    sigsetjmp(o->exit_jb, 0);
    o->can_jump = true;
    t->frames = NULL; t->cpu.unwind = NULL; t->cpu.stop = 0;
    atomic_store(&t->cpu.in_api, 1);                                    // ngoài các lần guest_call thì luồng ở trong C. Để 0 là jit.c tưởng nó còn đứng trong mã dịch và không bao giờ dùng lại được chỗ
    while (o->stage < 3) {
        int s = o->stage++;
        if (s == 0) {
            if (!o->native && t->cpu.rip) { // người tạo có thể đã SetThreadContext khi luồng còn bị giữ: đổi hàm, tham số, hay cả chỗ bắt đầu
                const bool moved = t->cpu.rip != start_gate();
                o->start = moved ? t->cpu.rip : t->cpu.r[wow_on ? RAX : RCX]; if (!moved) o->param = t->cpu.r[wow_on ? RBX : RDX]; else o->param = t->cpu.r[RCX];
                t->cpu.rip = 0;
            }
            modules_attach(t, 2);
            run_apcs(o);
            if (o->native) { o->native((void *)o->param); set_code(o, 0); }
            else { u64 p = o->param; set_code(o, 0); set_code(o, (u32)guest_call(&t->cpu, o->start, 1, &p)); }
        } else if (s == 1) fls_run_callbacks();
        else modules_attach(t, 3);
    }
}
static void pool_thread_gone(ThreadObj *o);
extern void history_wait(const char *, u32) __attribute__((weak));
// Only timers set with a completion routine are cancelled on thread exit.
// Never acquire update or alarm_lock under big. Another thread can rearm the
// timer while we drop big, so pin it and recheck ownership under update.
static void cancel_thread_timers(ThreadObj *o) {
    lock(&big);
    while (o->timers) {
        Timer *t = o->timers;
        obj_ref(&t->w.o);
        unlock(&big);
        lock(&t->update);
        lock(&big);
        bool owned = t->apc_to == o;
        if (owned) {
            timer_due(t);
            t->due = -1;
            t->period = 0;
            unlink_timer(t);
        }
        unlock(&big);
        if (owned) alarm_set(&t->apc, -1, 0);
        unlock(&t->update);
        if (owned) obj_put(&t->w.o);
        obj_put(&t->w.o);
        lock(&big);
    }
    unlock(&big);
}
static void thread_done(ThreadObj *o) {
    Wakes k = { 0 }; struct timespec t;
    extern void vigil_com_thread_done(void) __attribute__((weak));
    if (self && self->obj == o && vigil_com_thread_done) vigil_com_thread_done();
    if (o->in_pool) pool_thread_gone(o);
    cancel_thread_timers(o);
    clock_gettime(CLOCK_THREAD_CPUTIME_ID, &t);
    lock(&big);
    o->cpu_ns = t.tv_sec * 1000000000ull + t.tv_nsec; o->died = filetime_now();
    for (Mutex *m; (m = o->owned);) { o->owned = m->next; if (m->next) m->next->link = &o->owned; m->owner = NULL; m->depth = 0; m->abandoned = true; signal_obj(&m->w, &k); }
    lock(&o->park); o->t = NULL; o->tid = 0; unlock(&o->park);
    *o->link = o->next; if (o->next) o->next->link = o->link;
    o->next = ended; o->link = &ended; if (ended) ended->link = &o->next; ended = o; o->listed = true;
    if (!o->done) { o->done = true; signal_obj(&o->w, &k); }
    unlock(&big); wakes_run(&k);
    if (history_wait && !o->host) history_wait("thread_done", o->id);
    atomic_store(&o->gone, 1); seq_wake(&o->gone);
    if (!o->host && (atomic_fetch_sub(&awake, 1), atomic_fetch_sub(&live, 1)) == 1) process_exit(o->code); // luồng cuối cùng kết thúc thì tiến trình kết thúc
}
void modules_forget(Thread *t) __attribute__((weak)); // pe.c: bỏ t khỏi danh sách và trả TLS tĩnh của nó, không gọi DllMain
void modules_unlock(void) __attribute__((weak)); // pe.c: trả khóa bộ nạp nếu luồng này dừng khi còn cầm
static void pool_worker(void *);
extern u32 act_inherit(void) __attribute__((weak)); // nt_actctx.inc
extern void act_adopt(u32 id) __attribute__((weak));
static void *thread_main(void *p) {
    Thread *t = p; ThreadObj *o = t->obj;
    self = t;
    if (act_adopt) act_adopt(o->act);
    pthread_attr_t at; void *low; size_t room; if (!pthread_getattr_np(pthread_self(), &at)) { if (!pthread_attr_getstack(&at, &low, &room)) o->host_low = (u64)low; pthread_attr_destroy(&at); }
    if (o->native && o->native != pool_worker) role_worker();
    else core_child();
    if (opt_on(OPT_SYNC_BALANCE)) role_guest(t->id);
    o->tid = (int)syscall(SYS_gettid);
    prctl(PR_SET_TIMERSLACK, 1);
    seh_thread_signals();
    if (o->prio || o->power_policy || atomic_load(&class_nice)) apply_priority(o);
    for (u32 s; (s = atomic_load(&o->suspend));) tracked_wait(&o->suspend, s, -1);
    if (o->killed) o->stage = 3;
    run_stages(o);
    if (modules_unlock) modules_unlock();
    if (o->killed && modules_forget) modules_forget(t); // bị TerminateThread: không có DLL_THREAD_DETACH, nhưng pe.c phải quên t trước khi t bị giải phóng
    thread_done(o);
    seh_thread_done();
    ram_add(RAM_STACK, -(i64)o->stack_bytes);
    t->obj = NULL;
    if (wow_on) wow_release_teb(&t->cpu);
    if (!o->killed || modules_forget) thread_free(t); // pe.c còn trỏ tới t thì thà bỏ lại một khối nhớ
    self = NULL;
    obj_put(&o->w.o);
    return NULL;
}
_Noreturn void thread_exit(u32 code) {
    ThreadObj *o = cur();
    set_code(o, code);
    if (o->can_jump) siglongjmp(o->exit_jb, 1);
    if (!o->stage) o->stage = 1; // luồng chính: không có khung nào để nhảy về, dọn dẹp ngay tại đây
    run_stages(o);
    if (modules_unlock) modules_unlock();
    thread_done(o); // luồng chính thoát trước: tiến trình sống tiếp tới khi các luồng kia xong
    for (;;) pause();
}

static u64 default_stack(void) { // SizeOfStackReserve của EXE
    if (!main_module || main_module->builtin) return 1 << 20;
    const u8 *b = (const u8 *)main_module->base, *nt = b + *(const u32 *)(b + 0x3c);
    u64 v = *(const u16 *)(nt + 24) == 0x10b ? *(const u32 *)(nt + 24 + 72) : *(const u64 *)(nt + 24 + 72); // PE32 : PE32+
    return v < 65536 ? 1 << 20 : v > (256 << 20) ? 256 << 20 : v;
}
static ThreadObj *spawn(u64 stack, u64 start, u64 param, void (*native)(void *), u32 flags, u32 *id, u64 *handle) {
    static Lock first; static bool shared;
    if (self) cur();
    lock(&first); if (!shared) { enable_tso(); shared = true; } unlock(&first);
    u64 def = default_stack();
    if (!stack || (!(flags & 0x10000) && stack < def)) stack = def; // không có STACK_SIZE_PARAM_IS_A_RESERVATION: chỉ là phần cam kết
    Thread *t = thread_new((stack + 0xffff) & ~0xffffull);
    if (!t) return NULL;
    static _Atomic u32 spare = 0x10000;
    if (!t->id || (self && t->id == self->id)) { t->id = atomic_fetch_add(&spare, 4); *(u64 *)(t->teb + TEB_TID) = t->id; }
    if (wow_on && (!wow_prepare_teb || !wow_release_teb || !wow_prepare_teb(t))) { thread_free(t); return NULL; }
    ThreadObj *o = thread_obj_new(t);
    if (self && !native && act_inherit) o->act = act_inherit();
    o->start = start; o->param = param; o->native = native; o->host = native != NULL;
    if (!native && flags & 4) { t->cpu.r[wow_on ? RAX : RCX] = start; t->cpu.r[wow_on ? RBX : RDX] = param; t->cpu.rip = start_gate(); }
    atomic_store(&o->suspend, flags >> 2 & 1);
    if (id) *id = o->id;
    if (handle) { obj_ref(&o->w.o); if (!(*handle = handle_new(&o->w.o))) obj_put(&o->w.o); }
    o->stack_bytes = t->stack_high - t->stack_low; ram_add(RAM_STACK, (i64)o->stack_bytes);
    if (!o->host && (atomic_fetch_add(&awake, 1), atomic_fetch_add(&live, 1)) == 15) { ram_tidy(threads_tidy); ram_start(); } // từ 16 luồng trở lên thì phần ngăn xếp bỏ không mới đáng dọn
    pthread_t p; pthread_attr_t a;
    pthread_attr_init(&a); pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED); pthread_attr_setstacksize(&a, 4 << 20);
    int r = role_create(&p, &a, thread_main, t);
    pthread_attr_destroy(&a);
    if (!r) return o; // chỉ để biết là được: luồng có thể đã xong
    ram_add(RAM_STACK, -(i64)o->stack_bytes);
    if (!o->host) { atomic_fetch_sub(&awake, 1); atomic_fetch_sub(&live, 1); }
    if (handle && *handle) handle_close(*handle), *handle = 0;
    lock(&big); *o->link = o->next; if (o->next) o->next->link = o->link;
    lock(&o->park); o->t = NULL; unlock(&o->park); unlock(&big);
    if (wow_on) wow_release_teb(&t->cpu);
    t->obj = NULL; thread_free(t); obj_put(&o->w.o);
    return NULL;
}
u64 thread_create(u64 stack, u64 start, u64 param, u32 flags, u32 *id) {
    u64 h = 0;
    if (stack >= (wow_on ? 0x7FFF0000ull : 0x7FFFFFFF0000ull)) { set_err(&self->cpu, ERR_PARAM); return 0; }
    if (!spawn(stack, start, param, NULL, flags, id, &h)) set_err(&self->cpu, ERR_NO_MEMORY);
    return h;
}
bool thread_start_host(void (*fn)(void *), void *arg) { return spawn(0, 0, (u64)arg, fn, 0, NULL, NULL) != NULL; }
API(CreateThread) { return thread_create(arg(c, 1), arg(c, 2), arg(c, 3), U32(4), P(u32, 5)); }
static bool own_process(u64 h) { if (h == ~0ull) return true; Obj *o = handle_get(h, OBJ_PROCESS); bool own = o == &process_obj; obj_put(o); return own; }
API(CreateRemoteThread) { return own_process(arg(c, 0)) ? thread_create(arg(c, 2), arg(c, 3), arg(c, 4), U32(5), P(u32, 6)) : fail(c, arg(c, 0) ? 5 : ERR_BAD_HANDLE); }
API(CreateRemoteThreadEx) { return own_process(arg(c, 0)) ? thread_create(arg(c, 2), arg(c, 3), arg(c, 4), U32(5), P(u32, 7)) : fail(c, arg(c, 0) ? 5 : ERR_BAD_HANDLE); }
API(ExitThread) { thread_exit(U32(0)); }
API(FreeLibraryAndExitThread) {
    u32 code = U32(1); u64 m = arg(c, 0), fn = api_address("kernel32", "FreeLibrary");
    if (fn) guest_call(c, fn, 1, &m);
    thread_exit(code);
}
API(GetCurrentThread) { return ~0ull - 1; }
API(GetCurrentThreadId) { return self->id; }

static ThreadObj *thread_by_id(u32 id);
// Quyền THREAD_* cần cho từng hàm. Mở với quyền đầy đủ thì có luôn bản giới hạn của nó.
enum { T_TERMINATE = 1, T_SUSPEND = 2, T_GETCTX = 8, T_SET = 0x20, T_QUERY = 0x40, T_SETLESS = 0x400, T_ASK = 0x800, T_SETCTX = 0x10 };
u32 thread_rights(u32 access); u32 thread_rights(u32 access) {
    if (access & 0x12000000) return 0x1FFFFF; // MAXIMUM_ALLOWED, GENERIC_ALL
    if (access & 0x80000000u) access |= 0x20048;
    if (access & 0x40000000u) access |= 0x20037;
    if (access & 0x20000000u) access |= 0x120000;
    return (access & 0x1FFFFF) | (access & T_QUERY ? T_ASK : 0) | (access & T_SET ? T_SETLESS : 0);
}
static ThreadObj *thread_arg(Cpu *c, int i) { return (ThreadObj *)handle_get(arg(c, i), OBJ_THREAD); }
int thread_ids(u32 *out, int max) { // mã số của mọi luồng của chương trình
    int n = 0; cur(); lock(&big);
    for (ThreadObj *o = threads; o && n < max; o = o->next) if (!o->host) out[n++] = o->id;
    unlock(&big);
    return n;
}
static ThreadObj *thread_need(Cpu *c, int i, u32 need) { return (ThreadObj *)sync_handle(c, arg(c, i), OBJ_THREAD, need); }
API(OpenThread) {
    ThreadObj *o = thread_by_id(U32(2));
    if (!o) return fail(c, ERR_PARAM);
    u64 h = handle_new_access(&o->w.o, thread_rights(U32(0)));
    if (!h) obj_put(&o->w.o);
    else if (U32(1)) handle_flag(h, 1);
    return h;
}
API(GetThreadId) { ThreadObj *o = thread_need(c, 0, T_ASK); if (!o) return 0; u32 id = o->id; obj_put(&o->w.o); return id; }
API(GetProcessIdOfThread) { ThreadObj *o = thread_need(c, 0, T_ASK); if (!o) return 0; obj_put(&o->w.o); return *(u32 *)(c->gs + TEB_PID); }
API(GetExitCodeThread) {
    ThreadObj *o = thread_need(c, 0, T_ASK);
    if (!o) return 0;
    lock(&big); u32 v = o->done ? o->code : 259; unlock(&big);
    *P(u32, 1) = v; obj_put(&o->w.o);
    return 1;
}
API(TerminateThread) {
    ThreadObj *o = thread_need(c, 0, T_TERMINATE); u32 code = U32(1);
    if (!o) return 0;
    if (o == cur()) { obj_put(&o->w.o); thread_exit(code); }
    lock(&big);
    if (!o->done && !o->killed) { o->code = code; o->killed = true; }
    unlock(&big);
    if (atomic_exchange(&o->suspend, 0)) seq_wake(&o->suspend);
    // Handle chỉ được báo khi luồng kia dừng hẳn (thread_done): chương trình đợi handle rồi mới giải phóng dữ liệu của nó.
    // Lượt gọi dậy có thể tới ngay trước khi nó ngủ nên phải lặp lại. Kẹt hẳn trong một hàm C thì báo thay sau 200 ms.
    ThreadObj *me = cur();
    for (i64 from = now_ns(), t; !atomic_load(&o->gone) && !me->killed;) {
        bool stuck = false; Wakes k = { 0 };
        lock(&big); if (o->active) finish(o->active, WAIT_AGAIN, &k); unlock(&big); wakes_run(&k);
        lock(&o->park);
        if (o->t) { atomic_store(&o->t->cpu.poll, 1); stuck = atomic_load(&o->t->cpu.in_api); nudge(o->tid); }
        unlock(&o->park);
        tracked_wait(&o->gone, 0, now_ns() + 1000000);
        if ((t = now_ns() - from) < 200000000 || (!stuck && t < 5000000000)) continue;
        k = (Wakes){ 0 };
        lock(&big); if (!o->done) { o->done = true; signal_obj(&o->w, &k); } unlock(&big); wakes_run(&k);
        break;
    }
    obj_put(&o->w.o);
    return 1;
}
// ---- dừng thật một luồng đang chạy ----
// Bên dừng tăng suspend rồi bật poll. Luồng kia thấy poll ở nhánh nhảy ngược gần nhất hoặc khi ra khỏi một hàm API, rồi đứng lại ở thread_poll.
void ctx_apply(Cpu *c, const void *x);  // nt_seh.c
u32 thread_suspend(ThreadObj *o);
u32 thread_resume(ThreadObj *o);
void thread_poll(Cpu *c);
int thread_peek(ThreadObj *o, void *out, void (*copy)(Cpu *, void *));
bool thread_poke(ThreadObj *o, const void *x, size_t n);

void thread_poll(Cpu *c) {
    ThreadObj *me = cur();
    for (;;) {
        if (me && me->killed) { atomic_store(&c->poll, 0); me->stage = 3; thread_exit(me->code); }
        lock(&me->park);
        u32 s = atomic_load(&me->suspend);
        if (!s) {
            atomic_store(&me->parked, 0); atomic_store(&c->poll, 0);
            void *x = me->pending; me->pending = NULL;
            unlock(&me->park);
            if (x) { ctx_apply(c, x); free(x); }
            set_mxcsr(c, c->mxcsr); // có thể vừa được luồng khác đổi
            return;
        }
        atomic_store(&me->parked, 1);
        unlock(&me->park);
        seq_wake(&me->parked);
        tracked_wait(&me->suspend, s, -1);
    }
}
u32 thread_suspend(ThreadObj *o) {
    lock(&o->park);
    u32 v = atomic_fetch_add(&o->suspend, 1);
    if (o->t && o != cur()) { atomic_store(&o->t->cpu.poll, 1); stop_fence(); } else if (o->t) atomic_store(&o->t->cpu.poll, 1);
    unlock(&o->park);
    return v;
}
u32 thread_resume(ThreadObj *o) {
    lock(&o->park);
    u32 v = atomic_load(&o->suspend);
    if (v) atomic_store(&o->suspend, v - 1);
    unlock(&o->park);
    if (v == 1) seq_wake(&o->suspend);
    return v;
}
// Chép trạng thái của một luồng đang bị dừng. 1: xong, 2: xong nhưng nó đang ở trong API, 0: không bắt được
int thread_peek(ThreadObj *o, void *out, void (*copy)(Cpu *, void *)) {
    for (i64 until = now_ns() + 200000000;;) {
        int got = 0;
        lock(&o->park); // giữ park thì luồng kia không thể kết thúc và giải phóng Thread giữa chừng
        Thread *t = o->t;
        if (!t || o->done) { unlock(&o->park); return 0; }
        if (!t->frames || atomic_load(&o->parked)) { copy(&t->cpu, out); got = 1; } // chưa từng chạy, hoặc đang đứng yên
        else if (atomic_load(&t->cpu.in_api)) {
            u64 n = atomic_load(&t->cpu.native);
            copy(&t->cpu, out);
            atomic_thread_fence(memory_order_seq_cst);
            if (atomic_load(&t->cpu.in_api) && atomic_load(&t->cpu.native) == n) got = 2;
        }
        unlock(&o->park);
        if (got) return got;
        if (now_ns() > until) return 0;
        for (int i = 0; i < 64; i++) relax();
        if (!atomic_load(&o->parked)) tracked_wait(&o->parked, 0, now_ns() + 50000);
    }
}
bool thread_poke(ThreadObj *o, const void *x, size_t n) {
    bool ok = false;
    lock(&o->park);
    Thread *t = o->t;
    if (t && !o->done && atomic_load(&o->suspend)) {
        if (atomic_load(&o->parked) || !t->frames) { ctx_apply(&t->cpu, x); ok = true; }
        else if (atomic_load(&t->cpu.in_api)) { void *p = malloc(n); if (p) { memcpy(p, x, n); free(o->pending); o->pending = p; ok = true; } }
    }
    unlock(&o->park);
    return ok;
}
API(ResumeThread) {
    ThreadObj *o = thread_need(c, 0, T_SUSPEND);
    if (!o) return ~0u;
    u32 v = thread_resume(o);
    obj_put(&o->w.o);
    return v;
}
API(SuspendThread) {
    ThreadObj *o = thread_need(c, 0, T_SUSPEND);
    if (!o) return ~0u;
    if (o->done || o->killed) { obj_put(&o->w.o); set_err(c, 5); return ~0u; }
    if (atomic_load(&o->suspend) >= 127) { obj_put(&o->w.o); set_err(c, 156); return ~0u; } // MAXIMUM_SUSPEND_COUNT
    u32 v = thread_suspend(o); // tự dừng mình thì có hiệu lực ngay khi ra khỏi hàm này
    obj_put(&o->w.o);
    return v;
}
API(SetThreadPriority) {
    ThreadObj *o = thread_need(c, 0, T_SETLESS);
    if (!o) return 0;
    int p = I32(1);
    if (p == 0x10000 || p == 0x20000) { // THREAD_MODE_BACKGROUND_BEGIN, _END: chỉ cho chính mình
        const bool on = p == 0x10000; u32 e = o != cur() ? ERR_PARAM : o->background == on ? on ? 400 : 401 : 0;
        if (!e) { o->background = on; apply_priority(o); }
        obj_put(&o->w.o); return e ? fail(c, e) : 1;
    } else {
        if (p == 16 || p == -16) p = p > 0 ? 15 : -15;
        bool realtime = atomic_load(&class_nice) == -10;
        if (p != -15 && p != 15 && (p < (realtime ? -7 : -2) || p > (realtime ? 6 : 2))) {
            obj_put(&o->w.o);
            return fail(c, ERR_PARAM);
        }
        o->prio = p;
        apply_priority(o);
    }
    obj_put(&o->w.o);
    return 1;
}
API(GetThreadPriority) { ThreadObj *o = thread_need(c, 0, T_ASK); if (!o) return 0x7fffffff; int p = o->background ? -2 : o->prio; obj_put(&o->w.o); return (u32)p; }
u32 thread_cpu(u32 n); u32 thread_cpu(u32 n) { // số nhân mà chương trình thấy: luôn nằm trong mặt nạ nó đã đặt
    ThreadObj *o = self ? self->obj : NULL; u64 m = o ? atomic_load_explicit(&o->affinity, memory_order_relaxed) : 0;
    if (!m || m >> (n & 63) & 1) return n;
    for (u32 k = n % (u32)__builtin_popcountll(m); k--;) m &= m - 1;
    return (u32)__builtin_ctzll(m);
}
u64 *thread_debug_regs(Obj *o); u64 *thread_debug_regs(Obj *o) { return ((ThreadObj *)o)->dr; }
// Chỉ ghi nhớ, không ghim thật: số nhân của điện thoại không khớp với cách chia nhân của PC
static bool set_thread_group(ThreadObj *o, u64 mask, u64 group_reserved, u64 *previous) {
    if (group_reserved || (mask & ~thread_mask())) return false;
    u64 old = atomic_exchange(&o->affinity, mask ? mask : thread_mask());
    if (previous) {
        previous[0] = old;
        previous[1] = 0;
    }
    return true;
}
API(SetThreadAffinityMask) {
    ThreadObj *o = thread_need(c, 0, T_SET | T_QUERY);
    if (!o) return 0;
    u64 v = arg(c, 1) & thread_mask();
    u64 old = v ? atomic_exchange(&o->affinity, v) : 0;
    obj_put(&o->w.o);
    return v ? old : fail(c, ERR_PARAM);
}
// The WOW bridge translates Win32 GROUP_AFFINITY to the 16-byte host layout.
API(SetThreadGroupAffinity) {
    ThreadObj *o = thread_need(c, 0, T_SET);
    if (!o) return 0;
    const u64 *group = P(u64, 1);
    bool ok = group && set_thread_group(o, group[0], group[1], P(u64, 2));
    obj_put(&o->w.o);
    return ok ? 1 : fail(c, ERR_PARAM);
}
API(GetThreadGroupAffinity) {
    ThreadObj *o = thread_need(c, 0, T_ASK);
    if (!o) return 0;
    u64 *group = P(u64, 1);
    if (group) { group[0] = o->affinity; group[1] = 0; }
    obj_put(&o->w.o);
    return group ? 1 : fail(c, ERR_PARAM);
}
static u64 ideal(Cpu *c, u32 want, u32 *old) { // PROCESSOR_NUMBER {nhóm:16, số:8, 0:8}: chỉ nhớ, không ghim
    ThreadObj *o = thread_arg(c, 0); if (!o) return 0;
    u32 was = (u32)o->ideal; if (want < (u32)ncpu) o->ideal = (int)want;
    obj_put(&o->w.o); *old = was; return want <= 64 ? 1 : fail(c, ERR_PARAM);
}
API(SetThreadIdealProcessor) { u32 old; return ideal(c, U32(1), &old) ? old : ~0u; }
API(SetThreadIdealProcessorEx) { u32 old; if (!ideal(c, *P(u32, 1) >> 16 & 0xff, &old)) return 0; if (arg(c, 2)) *P(u32, 2) = old << 16; return 1; }
API(GetThreadIdealProcessorEx) { u32 old; if (!ideal(c, 64, &old)) return 0; *P(u32, 1) = old << 16; return 1; }
API(SetThreadPriorityBoost) { ThreadObj *o = thread_need(c, 0, T_SETLESS); if (!o) return 0; o->no_boost = U32(1); obj_put(&o->w.o); return 1; }
API(GetThreadPriorityBoost) { ThreadObj *o = thread_need(c, 0, T_ASK); if (!o) return 0; *P(u32, 1) = o->no_boost; obj_put(&o->w.o); return 1; }
static bool set_page_priority(ThreadObj *o, u32 priority) {
    if (priority < 1 || priority > 5) return false;
    o->page_priority = (u8)priority;
    return true;
}
enum { THREAD_MEMORY_PRIORITY = 0, THREAD_POWER_THROTTLING = 3, ERR_BAD_LENGTH = 24 };
static u64 thread_info(Cpu *c, bool set) {
    u32 cls = U32(1), len = U32(3), data[3] = {0};
    void *buf = P(void, 2);
    if (cls == THREAD_MEMORY_PRIORITY) {
        if (len != sizeof(u32)) return fail(c, ERR_BAD_LENGTH);
    } else if (cls == THREAD_POWER_THROTTLING) {
        if (set && len < sizeof(data)) return fail(c, ERR_PARAM);
        if (!set && len != sizeof(data)) return fail(c, ERR_BAD_LENGTH);
        // Reference Windows 11 WOW64 accepts the setter, but not the getter.
        if (!set && wow_on) return fail(c, ERR_PARAM);
    } else return fail(c, ERR_PARAM);
    if (!buf) return fail(c, ERR_PARAM);
    if (cls == THREAD_POWER_THROTTLING) {
        memcpy(data, buf, set ? sizeof(data) : sizeof(u32));
        if (data[0] > 1 || (!set && !data[0]) || (data[1] & ~1u) || (data[2] & ~data[1]))
            return fail(c, ERR_PARAM);
    }
    ThreadObj *o = thread_arg(c, 0); if (!o) return 0;
    bool ok = true;
    if (cls == THREAD_MEMORY_PRIORITY) {
        if (set) { memcpy(data, buf, sizeof(u32)); ok = set_page_priority(o, data[0]); }
        else { data[0] = o->page_priority; memcpy(buf, data, sizeof(u32)); }
    } else if (set) {
        u8 policy = (u8)(data[1] | (data[2] << 1));
        if ((atomic_exchange(&o->power_policy, policy) ^ policy) & 2) apply_priority(o);
    } else {
        // Report both masks from one snapshot even if another thread is changing them.
        u8 policy = o->power_policy;
        data[1] = policy & 1;
        data[2] = policy >> 1;
        memcpy(buf, data, sizeof(data));
    }
    obj_put(&o->w.o);
    return ok ? 1 : fail(c, ERR_PARAM);
}
API(SetThreadInformation) { return thread_info(c, true); }
API(GetThreadInformation) { return thread_info(c, false); }
API(SetThreadSelectedCpuSets) { return 1; }
API(GetThreadIOPendingFlag) {
    ThreadObj *o = thread_need(c, 0, T_QUERY); if (!o) return 0;
    obj_put(&o->w.o);
    if (!arg(c, 1)) return fail(c, ERR_PARAM);
    *P(u32, 1) = 0; // Same as the existing ThreadIsIoPending query.
    return 1;
}
enum { TEB_GUARANTEE = 0x1748 };
API(SetThreadStackGuarantee) {
    u32 *p = P(u32, 0), *saved = (u32 *)(c->gs + TEB_GUARANTEE);
    if (!p) return fail(c, 87);
    u64 bytes = ((u64)*p + 4095) & ~4095ull;
    *p = *saved;
    if (bytes && bytes < 8192) bytes = 8192;
    if (bytes >= self->stack_high - self->stack_low) return fail(c, 87);
    if (bytes > *saved) {
        extern bool seh_guarantee(u64 bytes);
        if (!seh_guarantee(bytes)) return fail(c, 8);
        *saved = (u32)bytes;
    }
    return 1;
}
API(GetCurrentThreadStackLimits) { *P(u64, 0) = *(u64 *)(c->gs + 0x1478); *P(u64, 1) = *(u64 *)(c->gs + TEB_STACKBASE); return 0; }
static u32 set_thread_name(ThreadObj *o, const u16 *s, u16 bytes) {
    if (bytes && !s) return 0xC0000005;
    u16 *d = malloc((size_t)bytes + 2);
    if (!d) return 0xC0000017;
    if (bytes) memcpy(d, s, bytes);
    d[bytes / 2] = 0;
    // Prepare the host name before publishing d. Another setter can free d immediately.
    char name[64];
    w2a(d, -1, name, sizeof name); name[15] = 0;
    lock(&big);
    u16 *old = o->desc; o->desc = d; o->desc_bytes = bytes;
    int tid = o->tid;
    unlock(&big);
    free(old);
    if (tid) {
        char path[64];
        snprintf(path, sizeof path, "/proc/self/task/%d/comm", tid);
        FILE *f = fopen(path, "w"); if (f) { fputs(name, f); fclose(f); }
    }
    return 0;
}
API(SetThreadDescription) {
    ThreadObj *o = thread_need(c, 0, T_SETLESS);
    if (!o) return get_err(c) == 5 ? 0xD0000022 : 0xD0000008;
    const u16 *s = P(u16, 1);
    size_t n = s ? wlen(s) : 0;
    if (n > 32766) { obj_put(&o->w.o); return 0xD0000106; } // STATUS_NAME_TOO_LONG
    u32 st = set_thread_name(o, s, (u16)(n * 2));
    obj_put(&o->w.o);
    return 0x10000000u | st;
}
API(GetThreadDescription) {
    ThreadObj *o = thread_need(c, 0, T_ASK);
    if (!o) return get_err(c) == 5 ? 0xD0000022 : 0xD0000008;
    if (!arg(c, 1)) { obj_put(&o->w.o); return 0xD0000005; }
    // Allocate outside big and retry if a concurrent rename needs more room.
    u16 *out;
    for (;;) {
        lock(&big);
        u32 bytes = o->desc_bytes;
        unlock(&big);
        out = proc_alloc(bytes + 2, false);
        if (!out) break;
        lock(&big);
        if (o->desc_bytes <= bytes) {
            if (o->desc_bytes) memcpy(out, o->desc, o->desc_bytes);
            out[o->desc_bytes / 2] = 0;
            unlock(&big);
            break;
        }
        unlock(&big);
        proc_free(out);
    }
    obj_put(&o->w.o);
    if (wow_on) *P(u32, 1) = (u32)(u64)out;
    else *P(u64, 1) = (u64)out;
    return out ? 0x10000000 : 0x8007000E;
}
static u64 thread_cpu_ns(ThreadObj *o) {
    lock(&big); int tid = o->tid; u64 v = o->cpu_ns; unlock(&big);
    if (!tid) return v;
    struct timespec t; clockid_t id = (clockid_t)(~(u32)tid << 3 | 6); // đồng hồ CPU của một luồng theo số tid
    if (!clock_gettime(id, &t)) v = t.tv_sec * 1000000000ull + t.tv_nsec;
    // thread_done can retire the host tid between lookup and clock_gettime.
    lock(&big); if (o->tid != tid) v = o->cpu_ns; unlock(&big);
    return v;
}
// Both guest APIs use the same 3 GHz virtual cycle counter and per-thread CPU time.
static u64 thread_cycles(ThreadObj *o) { return thread_cpu_ns(o) * 3; }
API(GetThreadTimes) {
    ThreadObj *o = thread_need(c, 0, T_ASK);
    if (!o) return 0;
    if (arg(c, 1)) *P(u64, 1) = o->born;
    if (arg(c, 2)) *P(u64, 2) = o->died;
    if (arg(c, 3)) *P(u64, 3) = 0;
    if (arg(c, 4)) *P(u64, 4) = thread_cpu_ns(o) / 100;
    obj_put(&o->w.o);
    return 1;
}
API(QueryThreadCycleTime) { ThreadObj *o = thread_need(c, 0, T_ASK); if (!o) return 0; *P(u64, 1) = thread_cycles(o); obj_put(&o->w.o); return 1; }
API(QueueUserAPC) { ThreadObj *o = thread_need(c, 1, T_SETCTX); if (!o) return 0; bool ok = !o->done && !o->killed; if (ok) queue_apc(o, arg(c, 0), arg(c, 2), 0, 0); obj_put(&o->w.o); return ok ? 1 : fail(c, 31); }
API(QueueUserAPC2) { // cờ 1: APC đặc biệt, không đợi lúc chờ báo được
    u32 flags = U32(3);
    if (flags & ~1u) return fail(c, ERR_PARAM);
    if (!flags) return f_QueueUserAPC(c);
    if (wow_on) return fail(c, 50);
    ThreadObj *o = thread_need(c, 1, T_SETCTX);
    if (!o) return 0;
    bool me = o == cur();
    obj_put(&o->w.o);
    if (!me) return f_QueueUserAPC(c); // luồng khác: vẫn chạy ở lần chờ báo được kế tiếp
    guest_call(c, arg(c, 0), 3, (u64[]){ arg(c, 2), 0, 0 });
    return 1;
}
API(NtTestAlert) { run_apcs(cur()); return 0; }

// ---- TLS và FLS ----
static u64 tls_used[TLS_MAX / 64];
static void tls_bits(void) { u64 peb; memcpy(&peb, (void *)(self->teb + TEB_PEB), 8); if (peb) { atomic_store((_Atomic u64 *)(peb + 0x80), tls_used[0]); memcpy((void *)(peb + 0x240), tls_used + 1, 128); } } // TlsBitmapBits trong PEB. Giữ tls_lock
API(TlsAlloc) {
    cur();
    lock(&tls_lock);
    for (int i = 0; i < TLS_MAX / 64; i++) if (~tls_used[i]) {
        int b = __builtin_ctzll(~tls_used[i]); tls_used[i] |= 1ull << b; tls_bits();
        unlock(&tls_lock);
        return i * 64 + b;
    }
    unlock(&tls_lock); set_err(c, ERR_NO_MEMORY);
    return ~0u;
}
API(TlsFree) {
    u32 i = U32(0);
    lock(&tls_lock);
    bool ok = i < TLS_MAX && tls_used[i / 64] >> i % 64 & 1;
    if (ok) {
        tls_used[i / 64] &= ~(1ull << i % 64); tls_bits();
        lock(&big); // chỉ số cấp lại phải thấy 0 ở mọi luồng
        for (ThreadObj *o = threads; o; o = o->next) if (i < 64) ((u64 *)(o->t->teb + TEB_TLSSLOTS))[i] = 0; else if (o->tls_ext) o->tls_ext[i - 64] = 0;
        unlock(&big);
    }
    unlock(&tls_lock);
    return ok ? 1 : fail(c, ERR_PARAM);
}
static u64 tls_value(Cpu *c, bool update_error) {
    u32 i = U32(0);
    if (i >= TLS_MAX) return update_error ? fail(c, ERR_PARAM) : 0;
    if (update_error) set_err(c, 0);
    if (i < 64) return ((u64 *)(c->gs + TEB_TLSSLOTS))[i];
    ThreadObj *o = cur();
    return o->tls_ext ? o->tls_ext[i - 64] : 0;
}
API(TlsGetValue) { return tls_value(c, true); }
// Windows 11 24H2. TlsGetValue2 leaves the caller's last error intact.
API(TlsGetValue2) { return tls_value(c, false); }
API(TlsSetValue) {
    u32 i = U32(0);
    if (i >= TLS_MAX) return fail(c, ERR_PARAM);
    if (i < 64) { ((u64 *)(c->gs + TEB_TLSSLOTS))[i] = arg(c, 1); return 1; }
    ThreadObj *o = cur();
    if (!o->tls_ext) {
        o->tls_ext = calloc(TLS_MAX - 64, sizeof *o->tls_ext);
        if (!o->tls_ext) return fail(c, ERR_NO_MEMORY);
    }
    o->tls_ext[i - 64] = arg(c, 1);
    return 1;
}
API(FlsAlloc) {
    lock(&tls_lock);
    int i = 1; while (i < FLS_MAX && fls_slot[i].used) i++; // số 0 để trống như Windows
    if (i < FLS_MAX) {
        // Never dispatch a new owner's callback for an earlier slot value.
        lock(&big);
        for (ThreadObj *t = threads; t; t = t->next)
            if ((u32)i < t->fls_cap) t->fls[i] = 0;
        for (struct FlsBox *b = fls_boxes; b; b = b->next) if ((u32)i < b->cap) b->slots[i] = 0;
        unlock(&big);
        fls_slot[i].used = true; fls_slot[i].cb = arg(c, 0);
    }
    unlock(&tls_lock);
    if (i < FLS_MAX) return i;
    set_err(c, ERR_NO_MEMORY);
    return ~0u;
}
API(FlsFree) {
    u32 i = U32(0);
    lock(&tls_lock);
    if (i >= FLS_MAX || !fls_slot[i].used || fls_slot[i].closing) {
        unlock(&tls_lock); return fail(c, ERR_PARAM);
    }
    // Detach exactly one batch. A callback can write the slot again and
    // must not be called recursively on its own new value.
    u64 cb = fls_slot[i].cb, local[16], *values = local;
    size_t count = 0;
    lock(&big);
    if (cb) {
        for (ThreadObj *t = threads; t; t = t->next)
            if (i < t->fls_cap && t->fls[i]) count++;
        for (struct FlsBox *b = fls_boxes; b; b = b->next) if (i < b->cap && b->slots[i]) count++;
        if (count > 16 && !(values = calloc(count, sizeof *values))) {
            unlock(&big); unlock(&tls_lock); return fail(c, ERR_NO_MEMORY);
        }
    }
    fls_slot[i].closing = true;
    fls_slot[i].cb = 0;
    count = 0;
    for (ThreadObj *t = threads; t; t = t->next) {
        if (t->fls_exiting == i) t->fls_exiting = 0;
        if (i >= t->fls_cap || !t->fls[i]) continue;
        if (cb) values[count++] = t->fls[i];
        t->fls[i] = 0;
    }
    for (struct FlsBox *b = fls_boxes; b; b = b->next) if (i < b->cap && b->slots[i]) { if (cb) values[count++] = b->slots[i]; b->slots[i] = 0; }
    unlock(&big);
    unlock(&tls_lock);
    for (size_t j = 0; j < count; ++j) guest_call(c, cb, 1, &values[j]);
    if (values != local) free(values);
    lock(&tls_lock);
    fls_slot[i].cb = 0; fls_slot[i].used = fls_slot[i].closing = false; unlock(&tls_lock);
    return 1;
}
API(FlsGetValue) {
    u32 i = U32(0); ThreadObj *o = cur();
    if (!i || i >= FLS_MAX) return fail(c, ERR_PARAM);
    lock(&tls_lock);
    u64 v = i < o->fls_cap ? o->fls[i] : 0;
    if (o->fls_exiting == i) v = o->fls_exit_value;
    unlock(&tls_lock);
    set_err(c, 0);
    return v;
}
API(FlsSetValue) {
    u32 i = U32(0); ThreadObj *o = cur();
    u64 v = arg(c, 1);
    if (!i || i >= FLS_MAX) return fail(c, ERR_PARAM);
    lock(&tls_lock);
    if (i >= o->fls_cap) {
        if (!v) { unlock(&tls_lock); return 1; }
        u32 cap = (i + 64u) & ~63u;
        if (cap > FLS_MAX) cap = FLS_MAX;
        u64 *slots = realloc(o->fls, cap * sizeof *slots);
        if (!slots) { unlock(&tls_lock); return fail(c, ERR_NO_MEMORY); }
        memset(slots + o->fls_cap, 0, (cap - o->fls_cap) * sizeof *slots);
        o->fls = slots; o->fls_cap = cap;
    }
    if (o->fls_exiting == i) o->fls_exiting = 0;
    o->fls[i] = v;
    unlock(&tls_lock);
    return 1;
}

// ---- critical section ----
// LockCount giữ đúng các giá trị Windows dùng: -1 trống, -2 đang giữ, -6 đang giữ và có người ngủ chờ
typedef struct { u64 debug; _Atomic i32 lock; i32 depth; _Atomic u64 owner; u64 sem; _Atomic u32 spin, hot; } CritSec;
_Static_assert(sizeof(CritSec) == 40 && offsetof(CritSec, hot) == 36, "jit.c: CritSec");
enum { CS_FREE = -1, CS_HELD = -2, CS_WAITED = -6 };

// Windows nâng ưu tiên cho luồng giữ khóa để luồng ưu tiên thấp không giam luồng ưu tiên cao. Ở đây chưa làm: mỗi lần tắc khóa sẽ tốn
// thêm hai lời gọi setpriority, và futex PI không ghép được với ba giá trị LockCount ở trên. apply_priority giữ khoảng cách nice hẹp
// nên luồng giữ khóa vẫn có phần CPU. Nếu đo thấy một game bị nghẽn kiểu này thì chỗ cần sửa là cs_sleep và cs_leave.
// 0 lạnh, 1 đã yêu cầu, 3 chủ khóa đã xác nhận. Rào một mình không đủ:
// chủ có thể bị ngắt giữa lượt đọc dấu và STLR. Chỉ ngủ sau xác nhận.
// Bit 2..9 đếm lượt nhả yên, từ 0 đến 255. Chỉ đếm chuyển đã xác nhận.
enum { HOT = 3, QUIET = 4, LOW = 1023, TURN = 1024, PIN = 65536 };
static _Atomic u64 heated, cooled;
static void confirm_hot(_Atomic u32 *p) {
    if (!(atomic_fetch_or(p, HOT) & 2) && lock_trace) atomic_fetch_add(&heated, 1);
}
static void request_hot(_Atomic u32 *p) {
    // Rào giúp chủ sắp nhả thấy yêu cầu. Nếu syscall lỗi vẫn phải đợi chủ xác nhận.
    if (!(atomic_load(p) & 1) && !(atomic_fetch_or(p, 1) & 1))
        (void)syscall(SYS_membarrier, 8, 0, 0);
}
static inline bool cs_try(CritSec *s, u32 me) {
    i32 e = CS_FREE;
    if (atomic_load_explicit(&s->lock, memory_order_relaxed) != CS_FREE || !atomic_compare_exchange_strong_explicit(&s->lock, &e, CS_HELD, lock_release ? memory_order_seq_cst : memory_order_acquire, memory_order_relaxed)) return false;
    atomic_store_explicit(&s->owner, me, memory_order_relaxed); s->depth = 1;
    return true;
}
// Lấy khóa bằng đường ngủ. Luôn để lại dấu -6 vì có thể còn người ngủ phía sau
// Luồng bị TerminateThread khi đang ngủ ở khóa thì đi ra tay không, và chuyền lượt đánh thức nó có thể đã nhận cho người khác.
// Tự thấy cờ killed có thể sớm hơn lúc bên giết bật poll: phải tự bật, nếu không luồng tay không còn chạy tiếp mã của game.
static bool dying(void) { ThreadObj *me = self->obj; if (!me || !me->killed) return false; atomic_store(&self->cpu.poll, 1); return true; }
// WakeAll dời người chờ biến điều kiện sang futex của khóa mà không đếm họ ở ô của khóa (sleepers), nên ở đây luôn gọi, không dùng sleep_pending.
static void cs_wake_one(CritSec *s) { futex_wake(&s->lock, 1); }
static bool cs_sleep(CritSec *s, u32 me) {
    for (;;) {
        if (dying()) { futex_wake(&s->lock, 1); return false; }
        u32 h = lock_release ? atomic_load(&s->hot) : 0;
        if (lock_release && !(h & 2)) {
            request_hot(&s->hot);
            i32 free_ = CS_FREE;
            if (atomic_compare_exchange_strong(&s->lock, &free_, CS_WAITED)) break;
            usleep(50);
            continue;
        }
        // Giữ nóng đến khi đặt -6. Nếu không, một -6 muộn có thể cho người
        // đã qua bước kiểm tra ở lượt cũ ngủ ngay trước STLR của chủ lạnh.
        if (lock_release && (h > UINT32_MAX - PIN || !atomic_compare_exchange_strong(&s->hot, &h, h + PIN))) continue;
        i32 prev = atomic_exchange_explicit(&s->lock, CS_WAITED, lock_release ? memory_order_seq_cst : memory_order_acquire);
        if (lock_release) atomic_fetch_sub(&s->hot, PIN);
        if (prev == CS_FREE) break;
        if (lock_release && !(atomic_load(&s->hot) & 2)) continue;
        futex_wait(&s->lock, (u32)CS_WAITED, -1);
    }
    if (lock_release) confirm_hot(&s->hot);
    atomic_store_explicit(&s->owner, me, memory_order_relaxed); s->depth = 1;
    return true;
}
// Lệnh "khoa N" của VIGIL_LIVE: trong N giây đếm từng critical section mà luồng chính lấy, bao nhiêu lần luồng khác vừa cầm nó xong, bao nhiêu lần phải chờ
typedef struct { _Atomic u64 at; _Atomic u32 n, moved, busy, last, others; } LockStat; enum { LOCKS = 4096 };
static LockStat *lock_stat; static _Atomic u32 lock_watch; // lock_watch: số hiệu luồng chính (run.c phát số đầu tiên cho nó), 0 là tắt
static __attribute__((noinline)) void lock_note(CritSec *s) {
    const u64 a = (u64)s; const u32 me = self->id, main_ = atomic_load(&lock_watch);
    for (u32 k = (u32)(a * 0x9e3779b97f4a7c15ull >> 52), t = 0; t < 16; t++, k++) {
        LockStat *q = &lock_stat[k & (LOCKS - 1)]; u64 was = atomic_load(&q->at);
        if (!was && atomic_compare_exchange_strong(&q->at, &was, a)) was = a;
        if (was != a) continue;
        const u32 last = atomic_exchange(&q->last, me);
        if (me == main_) { atomic_fetch_add(&q->n, 1); if (last && last != me) atomic_fetch_add(&q->moved, 1); if (atomic_load(&s->lock) != CS_FREE && atomic_load(&s->owner) != me) atomic_fetch_add(&q->busy, 1); } else atomic_fetch_add(&q->others, 1);
        return;
    }
}
void lock_report(u32 secs); void lock_report(u32 secs) {
    if (!lock_stat && !(lock_stat = calloc(LOCKS, sizeof *lock_stat))) return;
    memset(lock_stat, 0, LOCKS * sizeof *lock_stat); atomic_store(&lock_watch, 0x100); sleep(secs); atomic_store(&lock_watch, 0); usleep(1000);
    u64 n = 0, m = 0, b = 0; for (int k = 0; k < LOCKS; k++) n += lock_stat[k].n, m += lock_stat[k].moved, b += lock_stat[k].busy;
    fprintf(stderr, "khoá: luồng chính lấy %llu lần trong %u giây, %llu lần từ tay luồng khác, %llu lần đang bận\n", (unsigned long long)n, secs, (unsigned long long)m, (unsigned long long)b);
    for (int t = 0; t < 12; t++) { LockStat *q = lock_stat; for (int k = 1; k < LOCKS; k++) if (lock_stat[k].n > q->n) q = &lock_stat[k]; if (!q->n) break; fprintf(stderr, "  %llx: %u lần, từ tay luồng khác %u, bận %u, luồng khác lấy %u\n", (unsigned long long)q->at, q->n, q->moved, q->busy, q->others); q->n = 0; }
}
// Lệnh "xep" của VIGIL_LIVE: mỗi luồng đang ở hàm API nào, với tham số nào, và ai gọi nó. Dùng khi một chương trình đứng hình.
// Luồng đang chạy mã dịch thì thanh ghi trong Cpu là của lần vào API gần nhất: vẫn đủ để biết nó ở quanh đâu.
extern bool native_at(u64 rip, char *out, size_t cap); extern u32 module_prot(Module *m, u64 at, u64 *left);
// Ngăn xếp phía máy: gửi tín hiệu cho từng luồng, nó tự ghi địa chỉ các tầng hàm rồi đi tiếp. Thấy được cả luồng đang kẹt trong driver.
#include <dirent.h>
#include <dlfcn.h>
#include <unwind.h>
enum { BT_MAX = 24 }; static u64 bt_pc[BT_MAX]; static int bt_n; static _Atomic int bt_want, bt_done;
static _Unwind_Reason_Code bt_frame(struct _Unwind_Context *u, void *arg) { (void)arg; const u64 pc = _Unwind_GetIP(u); if (pc && bt_n < BT_MAX) bt_pc[bt_n++] = pc; return bt_n < BT_MAX ? _URC_NO_REASON : _URC_END_OF_STACK; }
static void bt_signal(int sig) { (void)sig; const int e = errno; if (atomic_load(&bt_want) == (int)syscall(SYS_gettid)) { bt_n = 0; _Unwind_Backtrace(bt_frame, NULL); atomic_store(&bt_done, 1); } errno = e; }
static void host_stacks(void) {
    struct sigaction a = { .sa_handler = bt_signal, .sa_flags = SA_RESTART | SA_ONSTACK }, was; const int sig = SIGRTMIN + 11; sigfillset(&a.sa_mask);
    if (sigaction(sig, &a, &was)) return;
    DIR *d = opendir("/proc/self/task"); const int me = (int)syscall(SYS_gettid);
    for (struct dirent *e; d && (e = readdir(d));) {
        const int tid = atoi(e->d_name); if (tid <= 0 || tid == me) continue;
        char p[64], comm[32] = ""; snprintf(p, sizeof p, "/proc/self/task/%d/comm", tid); FILE *f = fopen(p, "re"); if (f) { if (fgets(comm, sizeof comm, f)) comm[strcspn(comm, "\n")] = 0; fclose(f); }
        atomic_store(&bt_done, 0); atomic_store(&bt_want, tid); if (syscall(SYS_tgkill, getpid(), tid, sig)) continue;
        for (int i = 0; i < 200 && !atomic_load(&bt_done); i++) usleep(1000);
        atomic_store(&bt_want, 0); fprintf(stderr, "máy %d %s:", tid, comm);
        if (!atomic_load(&bt_done)) { fputs(" không trả lời\n", stderr); usleep(20000); continue; }
        for (int i = 1; i < bt_n; i++) { Dl_info y; if (!dladdr((void *)bt_pc[i], &y) || !y.dli_fname) { fprintf(stderr, " < %llx", (unsigned long long)bt_pc[i]); continue; } const char *n = strrchr(y.dli_fname, '/'); fprintf(stderr, " < %s+%llx%s%s", n ? n + 1 : y.dli_fname, (unsigned long long)(bt_pc[i] - (u64)y.dli_fbase), y.dli_sname ? " " : "", y.dli_sname ? y.dli_sname : ""); }
        fputc('\n', stderr);
    }
    if (d) closedir(d); // để nguyên bộ nhận tín hiệu: tín hiệu tới muộn mà về mặc định thì chết cả tiến trình
}
void stack_report(void); void stack_report(void) {
    lock(&big);
    for (ThreadObj *o = threads; o; o = o->next) {
        Thread *t = o->t; if (!t) continue;
        const Cpu *c = &t->cpu; const bool in = atomic_load(&c->in_api); char at[160], what[200]; const u64 sp = c->r[RSP];
        if (!native_at(c->rip, at, sizeof at)) { Module *m = module_at(c->rip); snprintf(at, sizeof at, "%s+%llx", m ? m->name : "?", (unsigned long long)(c->rip - (m ? m->base : 0))); }
        int n = 0; if (o->desc) for (const u16 *s = o->desc; *s && n < 40; s++) what[n++] = *s < 128 ? (char)*s : '?';
        what[n] = 0;
        fprintf(stderr, "xếp %u (tid %d) %s%s%s(%llx, %llx, %llx, %llx)", o->id, atomic_load(&o->tid), what, in ? " đợi trong " : " chạy quanh ", at, (unsigned long long)c->r[RCX], (unsigned long long)c->r[RDX], (unsigned long long)c->r[R8], (unsigned long long)c->r[R9]);
        // địa chỉ về là giá trị trên ngăn xếp trỏ vào ngay sau một lệnh call của một module
        if (sp >= t->stack_low && sp < t->stack_high) for (u64 a = sp & ~7ull, end = t->stack_high - a > 16384 ? a + 16384 : t->stack_high, k = 0; a < end && k < 14; a += 8) {
            const u64 v = *(const u64 *)a; Module *m = module_at(v); u64 left = 0;
            if (!m || v - m->base < 0x1000 || !(module_prot(m, v, &left) & 0xf0)) continue;
            const u8 *q = (const u8 *)v; if (q[-5] != 0xe8 && !(q[-6] == 0xff && q[-5] == 0x15) && !(q[-2] == 0xff && (q[-1] & 0x38) == 0x10) && !(q[-3] == 0xff && (q[-2] & 0x38) == 0x10) && !(q[-6] == 0xff && (q[-5] & 0x38) == 0x10)) continue;
            fprintf(stderr, " < %s+%llx", m->name, (unsigned long long)(v - m->base)); k++;
        }
        fputc('\n', stderr);
    }
    unlock(&big);
    extern void gfx_report(FILE *) __attribute__((weak)); if (gfx_report) gfx_report(stderr);
    host_stacks();
}
static void cs_take(CritSec *s, bool missed) {
    if (!missed && fl_detail()) fl_inc(FL_ENTER);
    u32 me = self->id;
    if (__builtin_expect(atomic_load_explicit(&lock_watch, memory_order_relaxed) != 0, 0)) lock_note(s);
    if (cs_try(s, me)) { if (cs_samples) cs_sample((u64)s, missed); return; }
    if (atomic_load_explicit(&s->owner, memory_order_relaxed) == me) {
        s->depth++; if (cs_samples) cs_sample((u64)s, 2);
        return;
    }
    if (!missed && fl_detail()) fl_inc(FL_BUSY);
    if (opt_on(OPT_SYNC_BALANCE) && role_presenting())
        role_dependency(0, (u32)atomic_load_explicit(&s->owner, memory_order_relaxed));
    if (cs_samples) cs_sample((u64)s, 1);
    u64 wait_at = fl_on() ? fl_now() : 0;
    u32 extra = atomic_load_explicit(&s->spin, memory_order_relaxed); extra = extra & 0x2000000 ? 0 : extra & 0xffffff;
    if (spin_limit) for (int i = spin_limit + (extra > 200 ? 200 : (int)extra); i > 0; i--) {
        // có người ngủ sẵn thì đừng quay lâu: khóa này đang tắc thật
        i32 v = atomic_load_explicit(&s->lock, memory_order_relaxed);
        if (v == CS_FREE && cs_try(s, me)) { if (fl_detail()) fl_spin(wait_at); goto taken; }
        if (v == CS_WAITED) i -= 3;
        relax();
    }
    if (spin_limit && fl_detail()) fl_spin(wait_at);
    cs_sleep(s, me);
taken:
    if (wait_at) fl_sync += fl_now() - wait_at;
}
// Mẫu dùng chung số thứ tự với LDADD trong jit.c. Không đếm lại khi CAS trượt.
typedef struct Site {
    struct Site *next;
    u64 key, first, second, count;
    u32 tid;
} Site;
static Site *sites[4096];
static pthread_mutex_t site_mu = PTHREAD_MUTEX_INITIALIZER;
static void trace_enter(Cpu *c) {
    u64 key = (u64)P(CritSec, 0), sp = c->r[RSP], first = 0, second = 0;
    u32 tid = self->id;
    if (sp >= self->stack_low && sp < self->stack_high && self->stack_high - sp >= 8) {
        memcpy(&first, (const void *)sp, wow_on ? 4 : 8);
        // Khung x64 sub rsp,28h: chỉ lấy ứng viên trong cùng trang và thuộc mã thực thi.
        if (!wow_on && self->stack_high - sp >= 56 && (sp & 4095) <= 4096 - 56) {
            u64 pc, left = 0;
            memcpy(&pc, (const void *)(sp + 48), 8);
            Module *m = module_at(pc);
            if (m && (module_prot(m, pc, &left) & 0xf0)) second = pc;
        }
    }
    Site **head = &sites[((key >> 3) ^ first ^ second ^ tid) & 4095];
    pthread_mutex_lock(&site_mu);
    Site *p = *head;
    while (p && (p->key != key || p->tid != tid || p->first != first || p->second != second)) p = p->next;
    if (!p && (p = (malloc)(sizeof *p))) {
        *p = (Site){ *head, key, first, second, 0, tid };
        *head = p;
    }
    if (p) p->count++;
    pthread_mutex_unlock(&site_mu);
}
void lock_sites(FILE *f, u64 top) {
    fprintf(f, "locks heated=%llu cooled=%llu\n", (unsigned long long)atomic_load(&heated),
            (unsigned long long)atomic_load(&cooled));
    Site best[8] = {0}, *threads_ = NULL;
    pthread_mutex_lock(&site_mu);
    for (int i = 0; i < 4096; i++) for (Site *p = sites[i]; p; p = p->next) {
        for (int j = 0; j < 8; j++) if (p->count > best[j].count) {
            for (int k = 7; k > j; k--) best[k] = best[k-1];
            best[j] = *p;
            break;
        }
        if (p->key != top) continue;
        Site *q = threads_;
        while (q && q->tid != p->tid) q = q->next;
        if (!q && (q = (malloc)(sizeof *q))) {
            *q = (Site){ .next = threads_, .tid = p->tid };
            threads_ = q;
        }
        if (q) q->count += p->count;
    }
    pthread_mutex_unlock(&site_mu);
    for (int i = 0; i < 8 && best[i].count; i++) {
        Site *p = &best[i];
        fprintf(f, "CS site lock=%llx tid=%u ret=%llx ret2=%llx samples=%llu\n",
                (unsigned long long)p->key, p->tid, (unsigned long long)p->first,
                (unsigned long long)p->second, (unsigned long long)p->count);
    }
    while (threads_) {
        Site *p = threads_; threads_ = p->next;
        fprintf(f, "CS thread lock=%llx tid=%u samples=%llu\n", (unsigned long long)top,
                p->tid, (unsigned long long)p->count);
        (free)(p);
    }
}
u64 api_cs_trace(Cpu *c);
u64 api_cs_trace(Cpu *c) {
    trace_enter(c);
    cs_take(P(CritSec, 0), false);
    return 0;
}
u64 api_cs_missed(Cpu *c);
u64 api_cs_missed(Cpu *c) { cs_take(P(CritSec, 0), true); return 0; }
static void cs_leave(CritSec *s) {
    if (--s->depth > 0) return;
    atomic_store_explicit(&s->owner, 0, memory_order_relaxed);
    // STLR không chặn ghi → đọc sau Leave. Lượt vào kế tiếp vẫn dùng CASAL.
    if (lock_release) {
        u32 h = atomic_load_explicit(&s->hot, memory_order_relaxed);
        if (!(h & 1)) {
            atomic_store_explicit(&s->lock, CS_FREE, memory_order_release);
            return;
        }
        if (!(h & 2)) confirm_hot(&s->hot);
        else {
            // CAS trượt thì vẫn là chủ. Khôi phục dấu trước SWPAL, không ghi sau nhả.
            u32 next;
            do {
                next = h == LOW ? 0 : h >= PIN ? (h & ~(u32)LOW) | HOT : h + QUIET;
            } while (!atomic_compare_exchange_weak(&s->hot, &h, next));
            i32 held = CS_HELD;
            if (atomic_compare_exchange_strong(&s->lock, &held, CS_FREE)) {
                if (h == LOW && lock_trace) atomic_fetch_add(&cooled, 1);
                return;
            }
            atomic_fetch_or(&s->hot, HOT);
            atomic_fetch_and(&s->hot, ~(u32)(LOW ^ HOT));
        }
    }
    if (atomic_exchange_explicit(&s->lock, CS_FREE, lock_release ? memory_order_seq_cst : memory_order_release) == CS_WAITED) cs_wake_one(s);
}
enum { CS_AUTO = 0x20007d0 }; // số vòng mặc định của Windows, kèm cờ tự chỉnh: ở đây spin_limit lo phần đó
static u64 cs_init(Cpu *c, u64 spin) { *P(CritSec, 0) = (CritSec){ .debug = ~0ull, .lock = CS_FREE, .spin = spin }; return 1; }
API(InitializeCriticalSection) { return cs_init(c, CS_AUTO); }
API(InitializeCriticalSectionAndSpinCount) { return cs_init(c, U32(1) & 0xffffff); }
API(InitializeCriticalSectionEx) { return U32(2) & 0xe0000000u ? fail(c, ERR_PARAM) : cs_init(c, (U32(1) & 0xffffff) | (U32(2) & 0x1000000)); } // cờ hợp lệ nằm trong 29 bit thấp
API(EnterCriticalSection) {
    if (lock_trace) {
        u32 n = atomic_fetch_add_explicit(&lock_serial, 1, memory_order_relaxed);
        if (!((n ^ (n >> 10)) & 1023)) trace_enter(c);
    }
    cs_take(P(CritSec, 0), false);
    return 0;
}
API(LeaveCriticalSection) { cs_leave(P(CritSec, 0)); return 0; }
API(TryEnterCriticalSection) {
    if (fl_detail()) fl_inc(FL_ENTER);
    CritSec *s = P(CritSec, 0); u32 me = self->id;
    if (cs_try(s, me)) return 1;
    if (atomic_load_explicit(&s->owner, memory_order_relaxed) != me) {
        if (fl_detail()) fl_inc(FL_BUSY);
        return 0;
    }
    s->depth++;
    return 1;
}
API(DeleteCriticalSection) { CritSec *s = P(CritSec, 0); *s = (CritSec){ .lock = CS_FREE }; return 0; }
API(SetCriticalSectionSpinCount) { CritSec *s = P(CritSec, 0); return atomic_exchange(&s->spin, U32(1)); }
API(RtlInitializeCriticalSection) { cs_init(c, CS_AUTO); return 0; }
API(RtlInitializeCriticalSectionAndSpinCount) { cs_init(c, U32(1) & 0xffffff); return 0; }
API(RtlIsCriticalSectionLockedByThread) { return atomic_load(&P(CritSec, 0)->owner) == self->id; }

// ---- SRW lock ----
// 32 bit thấp: 0 trống, 1.. số người đọc, RW_MASK là đang ghi; hai bit cao báo có người đọc hay ghi đang ngủ.
// 32 bit cao: số thứ tự để đánh thức riêng một người ghi
typedef union { struct { _Atomic u32 s, turn; }; _Atomic u64 pair; } Srw;
_Static_assert(sizeof(Srw) == 8 && offsetof(Srw, turn) == 4, "jit.c: Srw");
#define RW_MASK 0x3fffffffu
#define RW_READERS 0x40000000u
#define RW_WRITERS 0x80000000u

static bool srw_wake_writer(Srw *l) { atomic_fetch_add_explicit(&l->turn, lock_release ? TURN : 1, memory_order_release); return futex_wake(&l->turn, 1) > 0; }
static void srw_wake(Srw *l, u32 s) { // vừa trống mà có người ngủ: ưu tiên một người ghi, không có thì mọi người đọc
    if (s == RW_WRITERS) { if (atomic_compare_exchange_strong(&l->s, &s, 0)) { srw_wake_writer(l); return; } }
    if (s == (RW_READERS | RW_WRITERS)) {
        if (!atomic_compare_exchange_strong(&l->s, &s, RW_READERS)) return; // người mới lấy sẽ lo tiếp
        if (srw_wake_writer(l)) return;
        s = RW_READERS;
    }
    if (s == RW_READERS && atomic_compare_exchange_strong(&l->s, &s, 0)) seq_wake(&l->s);
}
static void srw_quit(Srw *l) { // người ghi bị giết khi đang ngủ
    u32 s = atomic_load(&l->s);
    if (!srw_wake_writer(l) && s && !(s & RW_MASK)) srw_wake(l, s);
}
static bool srw_try_write(Srw *l) { u32 s = atomic_load_explicit(&l->s, memory_order_relaxed); return !(s & RW_MASK) && atomic_compare_exchange_strong_explicit(&l->s, &s, s | RW_MASK, lock_release ? memory_order_seq_cst : memory_order_acquire, memory_order_relaxed); }
static bool srw_can_read(u32 s) { return (s & RW_MASK) < RW_MASK - 1 && !(s & ~RW_MASK); }
static bool srw_try_read(Srw *l) {
    u32 s = atomic_load_explicit(&l->s, memory_order_relaxed);
    while (srw_can_read(s)) if (atomic_compare_exchange_weak_explicit(&l->s, &s, s + 1, lock_release ? memory_order_seq_cst : memory_order_acquire, memory_order_relaxed)) return true;
    return false;
}
// Mười bit thấp dành cho trạng thái và bộ đếm, số lượt tăng theo bước 1024.
static bool srw_mark(Srw *l, u32 s, u32 flag) {
    if (!lock_release) return (s & flag) || atomic_compare_exchange_weak_explicit(&l->s, &s, s | flag, memory_order_relaxed, memory_order_relaxed);
    u32 turn = atomic_load(&l->turn);
    if (!(turn & 2)) {
        request_hot(&l->turn);
        usleep(50);
        return false;
    }
    // Kiểm tra dấu nóng và đặt bit chờ cùng lúc, kể cả khi s vừa lặp lại.
    u64 old = (u64)turn << 32 | s;
    return atomic_compare_exchange_strong(&l->pair, &old, old | flag);
}
static void srw_write_slow(Srw *l, u32 mark) { // mark = RW_WRITERS khi có thể còn người ghi khác đang ngủ
    for (;;) {
        if (lock_release && dying()) { if (mark) srw_quit(l); return; }
        u32 s = atomic_load_explicit(&l->s, memory_order_relaxed);
        u64 start = spin_limit && (s & RW_MASK) && !(s & RW_WRITERS) && fl_detail() ? fl_now() : 0;
        for (int i = 0; i < spin_limit && (s & RW_MASK) && !(s & RW_WRITERS); i++) { relax(); s = atomic_load_explicit(&l->s, memory_order_relaxed); }
        fl_spin(start);
        if (!(s & RW_MASK)) {
            if (atomic_compare_exchange_weak_explicit(&l->s, &s, s | RW_MASK | mark, lock_release ? memory_order_seq_cst : memory_order_acquire, memory_order_relaxed)) {
                if (lock_release && mark) confirm_hot(&l->turn);
                return;
            }
            continue;
        }
        if (!srw_mark(l, s, RW_WRITERS)) continue;
        mark = RW_WRITERS;
        u32 turn = atomic_load_explicit(&l->turn, memory_order_acquire);
        s = atomic_load_explicit(&l->s, memory_order_relaxed);
        if (!(s & RW_MASK) || !(s & RW_WRITERS)) continue;
        seq_wait(&l->turn, turn);
        if (dying()) { srw_quit(l); return; }
    }
}
static void srw_read_slow(Srw *l) {
    for (;;) {
        if (lock_release && dying()) return;
        u32 s = atomic_load_explicit(&l->s, memory_order_relaxed);
        u64 start = spin_limit && s == RW_MASK && fl_detail() ? fl_now() : 0;
        for (int i = 0; i < spin_limit && s == RW_MASK; i++) { relax(); s = atomic_load_explicit(&l->s, memory_order_relaxed); }
        fl_spin(start);
        if (srw_can_read(s)) { if (atomic_compare_exchange_weak_explicit(&l->s, &s, s + 1, lock_release ? memory_order_seq_cst : memory_order_acquire, memory_order_relaxed)) return; continue; }
        if (!srw_mark(l, s, RW_READERS)) continue;
        seq_wait(&l->s, s | RW_READERS);
        if (dying()) return;
    }
}
static void srw_lock(Srw *l, bool shared) { if (shared) { if (!srw_try_read(l)) srw_read_slow(l); } else if (!srw_try_write(l)) srw_write_slow(l, 0); }
static void srw_unlock(Srw *l, bool shared) {
    // Người đọc cũng xác nhận trước khi trừ số độc giả. Chỉ người ghi dùng STLR.
    u32 sub = shared ? 1 : RW_MASK, s;
    if (lock_release) {
        u32 h = atomic_load_explicit(&l->turn, memory_order_relaxed);
        if (!(h & 1)) {
            if (!shared) { atomic_store_explicit(&l->s, 0, memory_order_release); return; }
            s = atomic_fetch_sub(&l->s, 1) - 1;
        } else {
            if (!(h & 2)) confirm_hot(&l->turn);
            u64 old = atomic_load(&l->pair);
            for (;;) {
                u32 t = old >> 32;
                s = (u32)old - sub;
                // Một người đọc khác có thể vừa làm nguội hoặc đánh dấu lại.
                bool cool = !(s & ~RW_MASK) && (t & LOW) == LOW;
                u32 next = t;
                if (t & 2) {
                    if (s & ~RW_MASK) next = (t & ~LOW) | HOT;
                    else next = cool ? t & ~LOW : t + QUIET;
                }
                if (atomic_compare_exchange_weak(&l->pair, &old, (u64)next << 32 | s)) {
                    if (cool && lock_trace) atomic_fetch_add(&cooled, 1);
                    break;
                }
            }
        }
    } else s = atomic_fetch_sub_explicit(&l->s, sub, memory_order_release) - sub;
    if (shared ? s == RW_WRITERS || s == (RW_WRITERS | RW_READERS) : s != 0) srw_wake(l, s);
}
// jit.c nhả khóa ngay trong mã dịch, chỉ gọi vào đây khi có người đang ngủ chờ
u64 api_cs_wake(Cpu *c); u64 api_srw_wake(Cpu *c);
u64 api_cs_wake(Cpu *c) { cs_wake_one(P(CritSec, 0)); return 0; }
u64 api_srw_wake(Cpu *c) { Srw *l = P(Srw, 0); srw_wake(l, atomic_load(&l->s)); return 0; } // ai vừa lấy khóa thì srw_wake tự thôi, người đó lo tiếp
API(InitializeSRWLock) { *P(u64, 0) = 0; return 0; }
API(AcquireSRWLockExclusive) { srw_lock(P(Srw, 0), false); return 0; }
API(AcquireSRWLockShared) { srw_lock(P(Srw, 0), true); return 0; }
API(ReleaseSRWLockExclusive) { srw_unlock(P(Srw, 0), false); return 0; }
API(ReleaseSRWLockShared) { srw_unlock(P(Srw, 0), true); return 0; }
API(TryAcquireSRWLockExclusive) { return srw_try_write(P(Srw, 0)); }
API(TryAcquireSRWLockShared) { return srw_try_read(P(Srw, 0)); }

// ---- condition variable ----
// 32 bit thấp: số thứ tự, là futex. 32 bit cao: 12 bit đếm người chờ, 20 bit khoảng cách tới futex của khóa (chia 4).
// Biết khóa nằm đâu thì WakeAll chỉ gọi dậy một người, số còn lại dời thẳng sang hàng chờ của khóa.
#define CV_ONE (1u << 20)
#define CV_OFF (CV_ONE - 1)
static u32 cv_join(_Atomic u64 *cv, u64 target) {
    i64 d = target ? (i64)(target - (u64)cv) >> 2 : 0;
    u32 off = d >= -(1 << 19) && d < 1 << 19 ? (u32)d & CV_OFF : 0;
    u64 v = atomic_load_explicit(cv, memory_order_relaxed), nv;
    do {
        u32 hi = v >> 32, n = hi >> 20;
        if (n && (hi & CV_OFF) != off) off = 0; // hai khóa khác nhau: thôi không dời
        nv = (u64)((n == 4095 ? n : n + 1) << 20 | off) << 32 | (u32)v;
    } while (!atomic_compare_exchange_weak(cv, &v, nv));
    return (u32)v;
}
static void cv_leave(_Atomic u64 *cv) {
    u64 v = atomic_load_explicit(cv, memory_order_relaxed);
    while (v >> 52 && v >> 52 != 4095 && !atomic_compare_exchange_weak(cv, &v, v - ((u64)CV_ONE << 32))) { }
}
static bool cv_sleep(_Atomic u64 *cv, u32 seq, i64 deadline) {
    wait_note(WR_CV, 1);
    _Atomic u32 *a = (_Atomic u32 *)cv;
    bool ok = true;
    u64 start = spin_limit && fl_detail() ? fl_now() : 0;
    for (int i = 0; i < spin_limit; i++) {
        if (atomic_load_explicit(a, memory_order_acquire) != seq) { fl_spin(start); goto out; }
        relax();
    }
    fl_spin(start);
    ThreadObj *me = cur(); bool nap = nap_in(me);
    if (skip_wake()) {
        _Atomic u32 *n = sleep_bucket(cv);
        atomic_fetch_add(n, 1);
        if ((u32)atomic_load(cv) == seq) ok = futex_wait(a, seq, deadline);
        atomic_fetch_sub(n, 1);
    } else ok = futex_wait(a, seq, deadline);
    if (nap) nap_out(me);
    if (!ok && atomic_load(a) != seq) ok = true; // có người gọi đúng lúc hết giờ: coi như được gọi
out:
    cv_leave(cv);
    return ok;
}
static void cv_wake(_Atomic u64 *cv, bool all) {
    u64 v = atomic_load(cv), nv;
    do { if (!(v >> 52)) return; nv = (v & ~0xffffffffull) | (u32)(v + 1); } while (!atomic_compare_exchange_weak(cv, &v, nv));
    if (!sleep_pending(cv)) return;
    if (!all) { futex_wake(cv, 1); return; }
    i64 off = (i64)((nv >> 32 & CV_OFF) << 44) >> 44;
    if (!off || syscall(SYS_futex, cv, FUTEX_CMP_REQUEUE_PRIVATE, 1, (void *)(long)INT_MAX, (u64)cv + off * 4, (u32)nv) < 0) futex_wake(cv, INT_MAX);
}
static bool sleep_cs(_Atomic u64 *cv, CritSec *s, i64 deadline) {
    // WakeAll có thể chuyển người ngủ thẳng sang futex khóa.
    i32 depth = s->depth;
    if (depth > 1) { // Windows chỉ nhả một nấc: khóa vẫn trong tay mình suốt lúc ngủ
        u32 at = cv_join(cv, 0); s->depth--; bool woke = cv_sleep(cv, at, deadline); s->depth++; return woke;
    }
    u32 seq = cv_join(cv, (u64)&s->lock);
    s->depth = 1; cs_leave(s);
    bool ok = cv_sleep(cv, seq, deadline);
    if (dying()) { futex_wake(&s->lock, 1); return ok; }
    if (cs_sleep(s, self->id)) s->depth = depth; // giữ -6 để người bị dời được gọi tiếp
    return ok;
}
static bool sleep_srw(_Atomic u64 *cv, Srw *l, i64 deadline, bool shared) {
    u32 seq = cv_join(cv, shared ? 0 : (u64)&l->turn);
    srw_unlock(l, shared);
    bool ok = cv_sleep(cv, seq, deadline);
    if (dying()) { if (!shared) srw_quit(l); return ok; }
    if (shared) srw_lock(l, true); else srw_write_slow(l, RW_WRITERS);
    return ok;
}
API(InitializeConditionVariable) { *P(u64, 0) = 0; return 0; }
API(WakeConditionVariable) { cv_wake(P(_Atomic u64, 0), false); return 0; }
API(WakeAllConditionVariable) { cv_wake(P(_Atomic u64, 0), true); return 0; }
API(SleepConditionVariableCS) { return sleep_cs(P(_Atomic u64, 0), P(CritSec, 1), deadline_ms(U32(2))) ? 1 : fail(c, ERR_TIMEOUT); }
API(SleepConditionVariableSRW) { return sleep_srw(P(_Atomic u64, 0), P(Srw, 1), deadline_ms(U32(2)), U32(3) & 1) ? 1 : fail(c, ERR_TIMEOUT); }
API(RtlSleepConditionVariableCS) { return sleep_cs(P(_Atomic u64, 0), P(CritSec, 1), due_opt(P(i64, 2))) ? 0 : 0x102; }
API(RtlSleepConditionVariableSRW) { return sleep_srw(P(_Atomic u64, 0), P(Srw, 1), due_opt(P(i64, 2)), U32(3) & 1) ? 0 : 0x102; }

// ---- InitOnce ----
// Hai bit thấp: 0 chưa làm, 1 đang làm, 3 đang làm kiểu ASYNC, 2 xong (phần còn lại là context). Bit 2: có người ngủ chờ
static void once_finish(_Atomic u64 *o, u64 v) { if (atomic_exchange(o, v) & 4) seq_wake((_Atomic u32 *)o); }
static void once_wait(_Atomic u64 *o, u64 v) { if (!(v & 4) && !atomic_compare_exchange_strong(o, &v, v | 4)) return;
    if (!skip_wake()) { futex_wait(o, (u32)v | 4, -1); return; }
    _Atomic u32 *n = sleep_bucket(o);
    atomic_fetch_add(n, 1);
    if (atomic_load(o) == (v | 4)) futex_wait(o, (u32)v | 4, -1);
    atomic_fetch_sub(n, 1); }
API(InitOnceInitialize) { *P(u64, 0) = 0; return 0; }
API(InitOnceExecuteOnce) {
    _Atomic u64 *o = P(_Atomic u64, 0); u64 fn = arg(c, 1), param = arg(c, 2), *out = P(u64, 3);
    for (;;) {
        u64 v = atomic_load_explicit(o, memory_order_acquire);
        if ((v & 3) == 2) { if (out) *out = v & ~3ull; return 1; }
        if (v) { once_wait(o, v); continue; }
        if (!atomic_compare_exchange_strong(o, &v, 1)) continue;
        u64 ctx = 0, a[3] = { (u64)o, param, (u64)&ctx };
        bool ok = (u32)guest_call(c, fn, 3, a);
        once_finish(o, ok ? (ctx & ~3ull) | 2 : 0);
        if (ok && out) *out = ctx;
        return ok;
    }
}
API(InitOnceBeginInitialize) {
    _Atomic u64 *o = P(_Atomic u64, 0); u32 flags = U32(1), *pending = P(u32, 2); u64 *out = P(u64, 3);
    if (flags & ~3u || flags == 3) return fail(c, ERR_PARAM);
    for (;;) {
        u64 v = atomic_load_explicit(o, memory_order_acquire);
        if ((v & 3) == 2) { *pending = 0; if (out) *out = v & ~3ull; return 1; }
        if (flags & 1) return fail(c, 31); // CHECK_ONLY
        if (v && (v & 2) != (flags & 2)) return fail(c, ERR_PARAM); // không trộn hai kiểu đồng bộ và bất đồng bộ
        if (v == 3) { *pending = 1; return 1; }
        if (v) { once_wait(o, v); continue; }
        if (atomic_compare_exchange_strong(o, &v, flags & 2 ? 3 : 1)) { *pending = 1; return 1; }
    }
}
API(InitOnceComplete) {
    _Atomic u64 *o = P(_Atomic u64, 0); u32 flags = U32(1); u64 v = atomic_load(o);
    if (flags & ~6u || flags == 6 || arg(c, 2) & 3) return fail(c, ERR_PARAM);
    if (flags & 4) { once_finish(o, 0); return 1; }
    if ((v & 3) == 2 || !v) return fail(c, 31); // ASYNC: có luồng khác xong trước
    if (flags & 2) return atomic_compare_exchange_strong(o, &v, (arg(c, 2) & ~3ull) | 2) ? 1 : fail(c, 31);
    once_finish(o, (arg(c, 2) & ~3ull) | 2);
    return 1;
}

// ---- WaitOnAddress ----
// Kích cỡ 1 tới 8 byte nên không dùng futex thẳng được: mỗi địa chỉ băm vào một bãi, mỗi người chờ có futex riêng
typedef struct Parked { struct Parked *next, *prev; u64 addr; _Atomic u32 wake; int source; bool measure; } Parked;
static struct Lot { Lock l; _Atomic u32 n; Parked *head, *tail; } __attribute__((aligned(64))) lots[256];
static struct Lot *lot_of(u64 a) { return &lots[(a >> 2) * 0x9E3779B97F4A7C15ull >> 56]; }
static void lot_remove(struct Lot *l, Parked *p) {
    *(p->prev ? &p->prev->next : &l->head) = p->next; *(p->next ? &p->next->prev : &l->tail) = p->prev;
    atomic_fetch_sub(&l->n, 1);
}
static inline u64 address_load(const void *a, size_t n) {
    switch (n) {
    case 1: return atomic_load((const _Atomic u8 *)a);
    case 2: return atomic_load((const _Atomic u16 *)a);
    case 4: return atomic_load((const _Atomic u32 *)a);
    default: return atomic_load((const _Atomic u64 *)a);
    }
}
static bool address_wait(Cpu *c, const void *a, const void *cmp, size_t n, i64 deadline) {
    wait_note(WR_ADDR, 1);
    u64 want = 0;
    memcpy(&want, cmp, n);
    if (checkpoint(cur())) return false;
    // Chỉ kết thúc sớm khi đã khác. Nếu bằng vẫn đăng ký rồi đọc lại để không mất wake.
    if (opt_on(OPT_NT_ADDR) && !((u64)a & (n - 1)) && address_load(a, n) != want) {
        if (cs_samples) opt_count(OPT_NT_ADDR, 0);
        return true;
    }
    struct Lot *l = lot_of((u64)a);
    Parked p = { .addr = (u64)a, .measure = measure_wait12 && self && self->id == 0x100 };
    atomic_fetch_add(&l->n, 1); // trước khi đọc lại *a, để người ghi xong rồi gọi sẽ thấy mình
    lock(&l->l);
    if (address_load(a, n) != want) { atomic_fetch_sub(&l->n, 1); unlock(&l->l); return true; }
    i64 start = p.measure ? now_ns() : 0;
    p.prev = l->tail; *(l->tail ? &l->tail->next : &l->head) = &p; l->tail = &p;
    unlock(&l->l);
    if (deadline) { ThreadObj *me = cur(); bool nap = nap_in(me); park(&p.wake, deadline); if (nap) nap_out(me); }
    bool woken = atomic_load_explicit(&p.wake, memory_order_acquire) == 1;
    if (!woken) {
        lock(&l->l);
        woken = atomic_load(&p.wake) == 1;
        if (!woken) lot_remove(l, &p);
        unlock(&l->l);
    }
    if (start) wait_sample(arg_home(c)[-1], -2, p.source, now_ns() - start);
    return woken;
}
static void address_wake(u64 a, bool all) {
    struct Lot *l = lot_of(a); Wakes k = { 0 };
    atomic_thread_fence(memory_order_seq_cst);
    if (!atomic_load(&l->n)) return;
    lock(&l->l);
    for (Parked *p = l->head, *next; p; p = next) {
        next = p->next;
        if (p->addr != a) continue;
        lot_remove(l, p);
        if (p->measure) p->source = (int)syscall(SYS_gettid);
        _Atomic u32 *w = &p->wake;
        if (unpark(w)) { if (k.n < 32) k.a[k.n++] = w; else futex_wake(w, 1); }
        if (!all) break;
    }
    unlock(&l->l); wakes_run(&k);
}
static bool bad_size(u64 n) { return n != 1 && n != 2 && n != 4 && n != 8; }
API(WaitOnAddress) { return bad_size(arg(c, 2)) ? fail(c, ERR_PARAM) : address_wait(c, P(void, 0), P(void, 1), arg(c, 2), deadline_ms(U32(3))) ? 1 : fail(c, ERR_TIMEOUT); }
API(RtlWaitOnAddress) { return bad_size(arg(c, 2)) ? 0xC000000D : address_wait(c, P(void, 0), P(void, 1), arg(c, 2), due_opt(P(i64, 3))) ? 0 : 0x102; }
API(WakeByAddressSingle) { address_wake(arg(c, 0), false); return 0; }
API(WakeByAddressAll) { address_wake(arg(c, 0), true); return 0; }

// ---- rào chắn, RunOnce của ntdll, gọi dậy theo số luồng ----
typedef struct { _Atomic u32 phase, waiting; u32 total; _Atomic u32 inside; u64 pad[2]; } Barrier; // 32 byte như SYNCHRONIZATION_BARRIER
API(InitializeSynchronizationBarrier) { if (I32(1) < 1 || I32(2) < -1) return fail(c, ERR_PARAM); *P(Barrier, 0) = (Barrier){ .total = U32(1) }; return 1; }
API(EnterSynchronizationBarrier) { // người tới sau cùng nhận TRUE
    Barrier *b = P(Barrier, 0); u32 phase = atomic_load(&b->phase); bool last;
    atomic_fetch_add(&b->inside, 1);
    if ((last = atomic_fetch_add(&b->waiting, 1) + 1 == b->total)) { atomic_store(&b->waiting, 0); atomic_fetch_add(&b->phase, 1); seq_wake(&b->phase); }
    else for (int i = 0; atomic_load(&b->phase) == phase; i++) if (i < spin_limit) relax(); else seq_wait(&b->phase, phase);
    if (last && b->total > 1 && opt_on(OPT_SYNC_TAIL)) role_last();
    if (atomic_fetch_sub(&b->inside, 1) == 1) seq_wake(&b->inside);
    return last;
}
API(DeleteSynchronizationBarrier) { Barrier *b = P(Barrier, 0); for (u32 n; (n = atomic_load(&b->inside));) seq_wait(&b->inside, n); return 1; }
API(RtlRunOnceExecuteOnce) { return f_InitOnceExecuteOnce(c) ? 0 : 0xC0000001; }
API(RtlRunOnceBeginInitialize) { // (once, cờ, *context)
    u32 pending = 0; u64 out = arg(c, 2); c->r[R8] = (u64)&pending; c->r[R9] = out;
    return f_InitOnceBeginInitialize(c) ? pending ? 0x103 : 0 : 0xC0000001;
}
API(RtlRunOnceComplete) { return f_InitOnceComplete(c) ? 0 : 0xC0000001; }
static ThreadObj *thread_by_id(u32 id) { // thêm một lượt giữ
    cur(); lock(&big); ThreadObj *o = threads; while (o && o->id != id) o = o->next;
    if (o) obj_ref(&o->w.o);
    else for (o = ended; o; o = o->next) if (o->id == id) { int n = atomic_load(&o->w.o.refcount); while (n > 0 && !atomic_compare_exchange_weak(&o->w.o.refcount, &n, n + 1)) { } if (n > 0) break; } // đang bị hủy thì bỏ qua
    unlock(&big);
    return o;
}
API(NtAlertThreadByThreadId) { ThreadObj *o = thread_by_id(U32(0)); if (!o) return 0xC000000B; atomic_store(&o->alert, 1); if (sleep_pending(&o->alert)) futex_wake(&o->alert, 1); obj_put(&o->w.o); return 0; }
API(NtWaitForAlertByThreadId) { // (địa chỉ, chỉ để gỡ lỗi; hạn)
    ThreadObj *o = cur(); i64 until = due_opt(P(i64, 1));
    while (!atomic_exchange(&o->alert, 0)) { if (checkpoint(o)) return 0xC0000001; if (!until || !tracked_wait(&o->alert, 0, until)) return atomic_exchange(&o->alert, 0) ? 0x101 : 0x102; }
    return 0x101;
}

// ---- SList ----
// Đầu danh sách 16 byte: {độ dài:16, số lần đổi:48}, {phần tử đầu}. Lấy ra phải đọc next của phần tử đầu, nên các lượt
// lấy đi qua một khóa ngắn: phần tử không thể bị người khác lấy rồi trả bộ nhớ giữa chừng. Đẩy vào không cần khóa.
typedef struct { u64 lo, hi; } Pair;
static bool cas128(Pair *p, Pair *old, Pair val) {
#if defined(__x86_64__)
    bool ok;
    __asm__ volatile("lock cmpxchg16b %1" : "=@ccz"(ok), "+m"(*p), "+a"(old->lo), "+d"(old->hi) : "b"(val.lo), "c"(val.hi) : "memory");
    return ok;
#elif defined(__aarch64__)
    u64 lo, hi; u32 fail;
    do {
        __asm__ volatile("ldaxp %0, %1, %2" : "=&r"(lo), "=&r"(hi) : "Q"(*p) : "memory");
        bool same = lo == old->lo && hi == old->hi;
        __asm__ volatile("stlxp %w0, %2, %3, %1" : "=&r"(fail), "=Q"(*p) : "r"(same ? val.lo : lo), "r"(same ? val.hi : hi) : "memory");
        if (!fail && !same) { old->lo = lo; old->hi = hi; return false; }
    } while (fail);
    return true;
#endif
}
static Lock slist_lock[32];
static Lock *slist_lock_of(u64 h) { return &slist_lock[h >> 4 & 31]; }
static Pair slist_read(const Pair *h) { return (Pair){ __atomic_load_n(&h->lo, __ATOMIC_ACQUIRE), __atomic_load_n(&h->hi, __ATOMIC_ACQUIRE) }; }
static u64 slist_push(Pair *h, u64 first, u64 last, u32 n) {
    Pair o = slist_read(h);
    do __atomic_store_n((u64 *)last, o.hi, __ATOMIC_RELAXED); while (!cas128(h, &o, (Pair){ ((o.lo & ~0xffffull) + 0x10000) | ((o.lo + n) & 0xffff), first }));
    return o.hi;
}
API(InitializeSListHead) { *P(Pair, 0) = (Pair){ 0, 0 }; return 0; }
API(InterlockedPushEntrySList) { return slist_push(P(Pair, 0), arg(c, 1), arg(c, 1), 1); }
API(InterlockedPushListSListEx) { return slist_push(P(Pair, 0), arg(c, 1), arg(c, 2), U32(3)); }
API(InterlockedPopEntrySList) {
    Pair *h = P(Pair, 0); Lock *l = slist_lock_of((u64)h);
    lock(l);
    Pair o = slist_read(h);
    while (o.hi && !cas128(h, &o, (Pair){ ((o.lo & ~0xffffull) + 0x10000) | ((o.lo - 1) & 0xffff), __atomic_load_n((u64 *)o.hi, __ATOMIC_RELAXED) })) { }
    unlock(l);
    return o.hi;
}
API(InterlockedFlushSList) {
    Pair *h = P(Pair, 0); Lock *l = slist_lock_of((u64)h);
    lock(l);
    Pair o = slist_read(h);
    while (o.hi && !cas128(h, &o, (Pair){ (o.lo & ~0xffffull) + 0x10000, 0 })) { }
    unlock(l);
    return o.hi;
}
API(QueryDepthSList) { return *P(u16, 0); }
API(RtlFirstEntrySList) { return P(Pair, 0)->hi; }

// ---- pool luồng ----
enum { W_ITEM, W_SIMPLE, W_WORK, W_TIMER, W_WAIT, W_IO, W_QUEUE_TIMER, W_REG_WAIT, W_IO_DONE, W_IO_BOUND };
typedef struct Work {
    struct Work *next;
    int kind, queued, running, detached, waiters, prio; // prio: 0 cao, 1 thường, 2 thấp
    bool once, expired;               // hẹn giờ một lần của hàng timer; đã nổ thì không chỉnh lại được
    i64 first_queued_ns;
    Obj *completion; // Retained until the last callback releases this work.
    bool closed;
    u64 cb, ctx; u32 result;
    _Atomic u32 idle;                 // tăng mỗi khi hết việc, là futex
    Alarm alarm;
    struct Group *group; struct Work *gnext, **glink;
    u64 cancel_cb; // Mỗi việc có môi trường riêng dù cùng nhóm.
    struct Pool *pool;                // pool riêng có trần số luồng; NULL là pool chung
    struct Watch *watch; Lock wait_update; u32 wait_ms, wait_flags;
    u64 io_ov, io_n; struct Work *up; // W_IO_DONE: lượt đọc ghi vừa xong của đối tượng TP_IO up
} Work;
// Mọi pool chung một đàn luồng. Pool riêng chỉ khác ở trần: đủ số việc đang chạy thì việc mới nằm chờ ở đây (nhiều chương trình đặt trần 1 để chạy lần lượt)
typedef struct Pool { _Atomic u32 refs; int max, min, running; Work *head, **end; u64 stack[2]; } Pool; // stack: giữ chỗ, cam kết
typedef struct Group { Work *head; } Group;
// Lượt chờ đăng ký (RegisterWaitForSingleObject, SetThreadpoolWait): nằm trong hàng chờ của đối tượng như một luồng, nhưng không tốn luồng nào.
// Đồng hồ và đối tượng không xếp hàng được thì hỏi lại mỗi vài mili giây. armed, stopped: đang giữ khóa big
typedef struct Watch { Waiter wt; Alarm alarm; Work *w; Obj *obj; i64 deadline; bool armed, polled, stopped; } Watch;
typedef struct Idle { struct Idle *next; _Atomic u32 wake; } Idle;
typedef struct { Work *w; u64 event, sem, mutex, cs, lib; u32 sem_n; } Instance; // PTP_CALLBACK_INSTANCE

static void watch_again(Work *w);
static void io_done_end(Work *io);
static void pool_grow(Alarm *a);
static Lock pool;
static Work *pool_head, **pool_end = &pool_head;
static Idle *pool_idle;
// Managed under pool. Workers are shared but each live private pool contributes
// its reservation until its last work, wait or timer is released.
enum { POOL_LIMIT = 500 };
static int pool_threads, pool_floor;
// Guarded by pool. Trace the first item of a backlog, never guess times for
// additional submissions of the same Work. Keep log I/O outside the lock.
static int pool_trace = -1;
static unsigned pool_samples;
static u64 pool_stack;                // ngăn xếp lớn nhất mà một pool từng xin
static u32 pool_taken, pool_seen;     // số việc đã lấy ra, và số đó ở lần kiểm trước
static Alarm pool_alarm = { .fire = pool_grow };

static bool pool_spawn(void) {
    lock(&pool); u64 stack = pool_stack; unlock(&pool);
    if (spawn(stack, 0, 0, pool_worker, stack ? 0x10000 : 0, NULL, NULL)) return true;
    lock(&pool); pool_threads--; unlock(&pool);
    return false;
}
static void pool_grow(Alarm *a) { // cả 10 ms không ai lấy thêm việc: các luồng hiện có đang kẹt, thêm một
    lock(&pool);
    bool again = pool_head != NULL, add = again && pool_taken == pool_seen && pool_threads < POOL_LIMIT;
    pool_seen = pool_taken;
    if (add) pool_threads++;
    unlock(&pool);
    if (add) pool_spawn();
    if (again) alarm_set(a, now_ns() + 10000000, 0);
}
static void queue_put(Work **head, Work ***end, Work *w) { // theo mức ưu tiên, cùng mức thì trước sau
    if (*head && ((Work *)*end)->prio > w->prio) { // next nằm đầu Work nên *end cũng là việc cuối
        Work **p = head;
        while ((*p)->prio <= w->prio) p = &(*p)->next;
        w->next = *p; *p = w;
        return;
    }
    w->next = NULL; **end = w; *end = &w->next;
}
static void pool_push(Work *w) { // vào hàng chung, hoặc hàng riêng nếu pool của nó đã chạm trần
    Pool *p = w->pool;
    if (p && p->running >= p->max) { queue_put(&p->head, &p->end, w); return; }
    if (p) p->running++;
    queue_put(&pool_head, &pool_end, w);
}
static void pool_kick(void) { // hàng vừa có thêm việc: gọi một luồng rảnh, hoặc mở luồng. Gọi khi đang giữ khóa pool; nhả khóa
    // Pool riêng đã chạm trần: việc mới chưa chạy được, không cần đánh thức ai.
    if (!pool_head) { unlock(&pool); return; }
    bool add = false, crowded = false; _Atomic u32 *wake = NULL;
    if (pool_idle) { wake = &pool_idle->wake; pool_idle = pool_idle->next; if (!unpark(wake)) wake = NULL; }
    else if (pool_threads < POOL_LIMIT &&
             (pool_threads < (ncpu < 4 ? 4 : ncpu) || pool_threads < pool_floor)) {
        pool_threads++;
        add = true;
    }
    else crowded = true;
    unlock(&pool);
    if (wake) futex_wake(wake, 1);
    if (add) pool_spawn();
    if (crowded && !atomic_load(&pool_alarm.at)) alarm_set(&pool_alarm, now_ns() + 10000000, 0);
}
static void submit_unlock(Work *w) { // gọi khi đang giữ khóa pool; nhả khóa
    if (w->closed && w->kind >= W_WORK && w->kind < W_IO_DONE) { unlock(&pool); return; }
    if (!w->queued++) {
        if (pool_trace < 0) pool_trace = getenv("VIGIL_HISTORY") != NULL;
        w->first_queued_ns = pool_trace && pool_samples < 512 ? now_ns() : 0;
        pool_push(w);
    }
    pool_kick();
}
static void submit(Work *w) { lock(&pool); submit_unlock(w); }
static void group_leave(Work *w) { // giữ khóa pool
    if (!w->group) return;
    *w->glink = w->gnext; if (w->gnext) w->gnext->glink = w->glink;
    w->group = NULL;
}
static bool work_unused(Work *w) { // true: người gọi phải work_free. Việc đã đóng mà chưa xong vẫn ở trong nhóm để nhóm còn đợi
    if (!w->closed || w->queued || w->running || w->waiters) return false;
    group_leave(w);
    return true;
}
// The wait predicate and waiter registration share pool. A completion with
// nobody waiting needs neither a sequence update nor a futex syscall.
static void work_signal_idle(Work *w) {
    if (w->waiters && w->running == w->detached && !w->queued) {
        atomic_fetch_add(&w->idle, 1);
        seq_wake(&w->idle);
    }
}
static void pool_put(Pool *p) {
    if (p && atomic_fetch_sub(&p->refs, 1) == 1) {
        lock(&pool); pool_floor -= p->min; unlock(&pool);
        free(p);
    }
}
static void work_free(Work *w) {
    if (w->completion) {
        completion_event_set(w->completion);
        obj_put(w->completion);
    }
    pool_put(w->pool); if (w->watch) { obj_put(w->watch->obj); free(w->watch); } free(w); }
static void pool_release(Pool *p) { // một chỗ dưới trần vừa trống
    p->running--;
    Work *w = p->head;
    if (w && p->running < p->max) { if (!(p->head = w->next)) p->end = &p->head; pool_push(w); }
}
static void work_drop(Work *w) { // bớt một lượt giữ. Gọi khi đang giữ khóa pool; nhả khóa
    w->running--;
    work_signal_idle(w);
    bool dead = work_unused(w);
    unlock(&pool);
    if (dead) work_free(w);
}
static void work_end(Work *w, bool detached) {
    if (detached) w->detached--;
    if (w->pool) pool_release(w->pool);
    work_drop(w);
} // callback vừa chạy xong
static void later_run(Later *l) { for (Later *n; l; l = n) { n = l->next; submit(l->w); lock(&pool); work_drop(l->w); free(l); } }
static void instance_end(Cpu *c, Instance *in) {
    Obj *o;
    if (in->cs) cs_leave((CritSec *)in->cs);
    if (in->mutex && (o = handle_get(in->mutex, OBJ_MUTEX))) { mutex_release((Mutex *)o, cur()); obj_put(o); }
    if (in->sem && (o = handle_get(in->sem, OBJ_SEMAPHORE))) { semaphore_release((Semaphore *)o, (i32)in->sem_n, NULL); obj_put(o); }
    if (in->event && (o = completion_event_get(in->event))) { completion_event_set(o); obj_put(o); }
    u64 fn; if (in->lib && (fn = api_address("kernel32", "FreeLibrary"))) guest_call(c, fn, 1, &in->lib);
}

static void run_work(Work *w) { // chạy ngoài mọi khóa
    Instance in = { .w = w }; Cpu *c = &self->cpu; u64 i = (u64)&in;
    // An auto-reset event consumes exactly one signal. Re-arm before entering
    // the callback so a second signal can dispatch while that callback blocks.
    // A finite deadline also starts again before the callback. Keep zero
    // deadlines serial so a stalled caller cannot flood the worker queue.
    bool repeat = w->kind == W_REG_WAIT && !(w->wait_flags & 8);
    bool overlap = repeat && !(w->wait_flags & 4) && w->wait_ms != 0 &&
        w->watch && (w->watch->obj->type == OBJ_SHARED ? shared_watch_auto(w->watch->obj) :
        w->watch->obj->type == OBJ_EVENT && !((Event *)w->watch->obj)->manual);
    switch (w->kind) {
    case W_ITEM: guest_call(c, w->cb, 1, &w->ctx); break;
    case W_QUEUE_TIMER: guest_call(c, w->cb, 2, (u64[]){ w->ctx, 1 }); break;
    case W_REG_WAIT: {
        bool timed = w->result != 0;
        if (overlap) watch_again(w);
        if (history_wait && w->watch && w->watch->obj->type == OBJ_THREAD)
            history_wait("wait_dispatch", ((ThreadObj *)w->watch->obj)->id);
        if (history_wait) history_wait("wait_begin", timed);
        guest_call(c, w->cb, 2, (u64[]){ w->ctx, timed });
        if (history_wait) history_wait("wait_end", timed);
        break;
    }
    case W_IO_DONE: guest_call(c, w->cb, 6, (u64[]){ i, w->ctx, w->io_ov, w->result, w->io_n, (u64)w->up }); break;
    case W_IO_BOUND: guest_call(c, w->cb, 3, (u64[]){ w->result, w->io_n, w->io_ov }); break;
    case W_SIMPLE: guest_call(c, w->cb, 2, (u64[]){ i, w->ctx }); break;
    default: guest_call(c, w->cb, 4, (u64[]){ i, w->ctx, (u64)w, w->result });
    }
    instance_end(c, &in);
    if (repeat && !overlap) watch_again(w);
}
static void pool_worker(void *unused) {
    ThreadObj *me = cur(); (void)unused; me->in_pool = true;
    for (;;) {
        lock(&pool);
        Work *w = pool_head;
        if (!w) {
            Idle it = { .next = pool_idle }; pool_idle = &it;
            unlock(&pool);
            park(&it.wake, now_ns() + 10000000000ll);
            if (atomic_load(&it.wake) == 1) continue;
            lock(&pool);
            bool woken = atomic_load(&it.wake) == 1;
            if (!woken) { Idle **p = &pool_idle; while (*p != &it) p = &(*p)->next; *p = it.next; }
            bool retire = !woken && !pool_head && pool_threads > pool_floor;
            // Claim retirement before unlocking, so simultaneous timeouts
            // cannot all observe the same spare worker.
            if (retire) { pool_threads--; me->in_pool = false; }
            unlock(&pool);
            if (!retire) continue;
            return;
        }
        if (!(pool_head = w->next)) pool_end = &pool_head;
        i64 queued_ns = w->first_queued_ns;
        w->first_queued_ns = 0;
        unsigned sample = queued_ns && pool_samples < 512 ? ++pool_samples : 0;
        if (--w->queued) pool_push(w);
        pool_taken++; w->running++; me->work = w; me->detached_work = false;
        // Raising a private pool limit can publish several callbacks with a
        // single wakeup. Pass the wakeup on before this callback can block.
        if (w->pool && pool_head) pool_kick();
        else unlock(&pool);
        if (sample) {
            int saved = errno;
            i64 start = now_ns();
            fprintf(stderr, "[R649TP] pid=%d tid=%u id=%u kind=%d start_us=%lld queue_us=%lld\n",
                    (int)getpid(), me->id, sample, w->kind, (long long)(start/1000),
                    (long long)((start-queued_ns)/1000));
            errno = saved;
        }
        run_work(w);
        if (sample) {
            int saved = errno;
            fprintf(stderr, "[R649TP] pid=%d id=%u end_us=%lld\n",
                    (int)getpid(), sample, (long long)(now_ns()/1000));
            errno = saved;
        }
        me->work = NULL;
        if (w->kind == W_IO_DONE && !me->detached_work) io_done_end(w->up);
        lock(&pool); work_end(w, me->detached_work);
    }
}
static void pool_thread_gone(ThreadObj *o) { // hết việc quá lâu, hoặc callback gọi ExitThread
    lock(&pool); pool_threads--;
    if (o->work) work_end(o->work, o->detached_work); else unlock(&pool);
    lock(&pool);
    if (pool_threads < pool_floor) { pool_threads++; unlock(&pool); pool_spawn(); }
    else pool_kick();
}

static Work *work_new(int kind, u64 cb, u64 ctx, u64 env) {
    Work *w = calloc(1, sizeof *w); w->kind = kind; w->cb = cb; w->ctx = ctx;
    Group *g = env ? *(Group **)(env + 16) : NULL; // TP_CALLBACK_ENVIRON.CleanupGroup
    w->pool = env ? *(Pool **)(env + 8) : NULL;
    if (w->pool) atomic_fetch_add(&w->pool->refs, 1);
    w->prio = env && *(u32 *)env >= 3 ? *(int *)(env + 60) : 1;
    if ((u32)w->prio > 2) w->prio = 1;
    w->closed = kind == W_SIMPLE || kind == W_ITEM;
    if (g) { lock(&pool); w->cancel_cb = w->closed ? 0 : *(u64 *)(env + 24); w->group = g; w->gnext = g->head; w->glink = &g->head; if (g->head) g->head->glink = &w->gnext; g->head = w; unlock(&pool); }
    return w;
}
static bool work_unqueue(Work *w) { // bỏ các lượt chưa chạy, giữ khóa pool. true: pool có thể vừa có chỗ, cần pool_kick
    if (!w->queued) return false;
    Pool *q = w->pool; Work **p = &pool_head; while (*p && *p != w) p = &(*p)->next;
    bool release = *p && q;
    if (*p) { if (!(*p = w->next)) pool_end = p; if (q) pool_release(q); }
    else if (q) { p = &q->head; while (*p != w) p = &(*p)->next; if (!(*p = w->next)) q->end = p; }
    // Xóa trước khi nhả khóa, tránh ghi đè lượt mới vừa được gửi.
    w->queued = 0;
    return release;
}
static void work_wait(Work *w, bool cancel) {
    lock(&pool);
    w->waiters++;
    if (cancel && w->queued) {
        bool release = work_unqueue(w);
        if (w->waiters > 1) work_signal_idle(w);
        if (release) { pool_kick(); lock(&pool); }
    }
    while (w->queued || w->running > w->detached) { u32 v = atomic_load(&w->idle); unlock(&pool); seq_wait(&w->idle, v); lock(&pool); }
    w->waiters--;
    bool dead = work_unused(w);
    unlock(&pool);
    if (dead) work_free(w);
}
static bool watch_stop_locked(Work *w) {
    Watch *x = w->watch;
    if (!x) return false;
    lock(&big);
    bool pending = x->armed;
    x->stopped = true; if (pending) { unlink_waiter(&x->wt); x->armed = false; } unlock(&big);
    alarm_set(&x->alarm, -1, 0); // sau dòng này watch_tick chắc chắn không còn chạy
    return pending;
}
static bool watch_stop(Work *w) {
    if (w->kind != W_WAIT && w->kind != W_REG_WAIT) return false;
    // Stop cannot finish before an in-flight registration publishes its
    // alarm. A callback may unregister as soon as watch_arm drops big.
    lock(&w->wait_update);
    bool pending = watch_stop_locked(w);
    unlock(&w->wait_update);
    return pending;
}
static bool work_retire(Work *w, Obj *completion) {
    alarm_set(&w->alarm, -1, 0); watch_stop(w);
    lock(&pool);
    w->completion = completion;
    w->closed = true;
    bool dead = work_unused(w);
    unlock(&pool);
    if (dead) work_free(w);
    return !dead;
}
static void work_close(Work *w) { work_retire(w, NULL); }
static void work_alarm(Alarm *a) {
    Work *w = (Work *)((char *)a - offsetof(Work, alarm));
    if (w->once) w->expired = true;
    submit(w);
}
static u64 one_shot(int kind, u64 cb, u64 ctx, u64 env) { submit(work_new(kind, cb, ctx, env)); return 1; }
API(QueueUserWorkItem) { return one_shot(W_ITEM, arg(c, 0), arg(c, 1), 0); }
API(TrySubmitThreadpoolCallback) { return one_shot(W_SIMPLE, arg(c, 0), arg(c, 1), arg(c, 2)); }
API(CreateThreadpoolWork) { return (u64)work_new(W_WORK, arg(c, 0), arg(c, 1), arg(c, 2)); }
API(SubmitThreadpoolWork) { submit(P(Work, 0)); return 0; }
API(WaitForThreadpoolCallbacks) { work_wait(P(Work, 0), U32(1)); return 0; }
API(CloseThreadpoolObject) { work_close(P(Work, 0)); return 0; }
API(CreateThreadpoolTimer) { Work *w = work_new(W_TIMER, arg(c, 0), arg(c, 1), arg(c, 2)); w->alarm.fire = work_alarm; return (u64)w; }
API(SetThreadpoolTimer) { alarm_set(&P(Work, 0)->alarm, arg(c, 1) ? due_ns(*P(i64, 1)) : -1, U32(2) * 1000000ll); return 0; }
API(SetThreadpoolTimerEx) { return alarm_set(&P(Work, 0)->alarm, arg(c, 1) ? due_ns(*P(i64, 1)) : -1, U32(2) * 1000000ll); }
API(IsThreadpoolTimerSet) { return atomic_load(&P(Work, 0)->alarm.configured); }

static void watch_done(Watch *x, u32 result, Wakes *k) { // đang giữ big. running giữ cho việc không bị trả bộ nhớ tới khi later_run giao xong
    Later *l = malloc(sizeof *l); *l = (Later){ k->later, x->w }; k->later = l;
    lock(&pool); x->w->result = result == WAIT_TIMEOUT ? WAIT_TIMEOUT : 0; x->w->running++; unlock(&pool);
}
static void watch_fired(Waiter *wt, Wakes *k) { Watch *x = (Watch *)((char *)wt - offsetof(Watch, wt)); x->armed = false; watch_done(x, wt->result, k); }
static bool watch_take(Obj *o) {
    if (o->type == OBJ_SHARED) return shared_watch_take(o);
    if (!ready(o, NULL)) return false;
    take(o, NULL);
    return true;
}
static void watch_tick(Alarm *a) { // tới hạn, hoặc tới lượt hỏi lại
    Watch *x = (Watch *)((char *)a - offsetof(Watch, alarm)); Wakes k = { 0 }; i64 next = -1;
    lock(&big);
    bool over = x->deadline >= 0 && now_ns() >= x->deadline;
    if (x->armed && !x->stopped) {
        if (x->polled && watch_take(x->obj)) { x->armed = false; watch_done(x, 0, &k); }
        else if (!over) {
            next = x->polled ? now_ns() + 5000000 : x->deadline;
            if (x->deadline >= 0 && next > x->deadline) next = x->deadline;
        }
        else if (x->polled) { x->armed = false; watch_done(x, WAIT_TIMEOUT, &k); }
        else finish(&x->wt, WAIT_TIMEOUT, &k);
    }
    unlock(&big); wakes_run(&k);
    if (next >= 0) alarm_set(a, next, 0);
}
static void watch_arm(Watch *x, i64 deadline) {
    i64 at = -1; Wakes k = { 0 };
    lock(&big);
    x->deadline = deadline;
    if (x->stopped) { unlock(&big); return; }
    if (watch_take(x->obj)) { watch_done(x, 0, &k); }
    else if (!deadline) watch_done(x, WAIT_TIMEOUT, &k);
    else {
        Waiter *w = &x->wt; x->armed = true; at = deadline;
        x->polled = !waitable(x->obj) || x->obj->type == OBJ_TIMER;
        if (x->polled) { at = now_ns() + 5000000; if (deadline >= 0 && deadline < at) at = deadline; w->n = 0; }
        else {
            Waitable *o = (Waitable *)x->obj; Node *nd = &w->node[0];
            *w = (Waiter){ .n = 1, .objs = &x->obj, .notify = watch_fired };
            nd->w = w; nd->next = NULL; nd->prev = o->tail; *(o->tail ? &o->tail->next : &o->head) = nd; o->tail = nd;
        }
    }
    unlock(&big); wakes_run(&k);
    if (at >= 0) alarm_set(&x->alarm, at, 0);
}
static bool watch_start(Work *w, u64 h, i64 deadline) {
    Obj *o = handle_get(h, OBJ_ANY), *old = NULL; Watch *x = w->watch;
    if (!o) return false;
    if (!x) {
        x = calloc(1, sizeof *x);
        if (!x) { obj_put(o); return false; }
        x->w = w; x->alarm.fire = watch_tick; w->watch = x;
    }
    lock(&big); old = x->obj; x->obj = o; x->stopped = false; unlock(&big);
    obj_put(old);
    if (history_wait && w->kind == W_REG_WAIT) {
        history_wait("wait_target", o->type);
        if (o->type == OBJ_THREAD) {
            ThreadObj *target = (ThreadObj *)o;
            history_wait(target->done ? "wait_already_done" : "wait_live", target->id);
        }
    }
    watch_arm(x, deadline);
    return true;
}
static void watch_again(Work *w) {
    Watch *x = w->watch;
    if (!x) return;
    lock(&w->wait_update);
    watch_arm(x, deadline_ms(w->wait_ms));
    unlock(&w->wait_update);
} // callback xong mới canh tiếp, nếu không event thủ công sẽ làm ngập hàng đợi
API(CreateThreadpoolWait) { return (u64)work_new(W_WAIT, arg(c, 0), arg(c, 1), arg(c, 2)); }
static bool wait_replace(Cpu *c) {
    Work *w = P(Work, 0);
    u64 h = arg(c, 1);
    i64 until = h ? due_opt(P(i64, 2)) : -1;
    // Serialize updates on this wait only. Capture cancellation while holding
    // the same lock that delivers signals, before arming a replacement.
    lock(&w->wait_update);
    bool pending = watch_stop_locked(w);
    if (h) watch_start(w, h, until);
    unlock(&w->wait_update);
    return pending;
}
API(SetThreadpoolWait) { wait_replace(c); return 0; }
API(SetThreadpoolWaitEx) { return wait_replace(c); }
u64 nt_register_wait(Cpu *c, void *slot, u64 h, u64 cb, u64 ctx, u32 ms, u32 flags, u32 (*narrow)(u64)) {
    if (!slot) return fail(c, ERR_PARAM);
    size_t size = narrow ? 4 : 8;
    if (!h || h == ~0ull || h == ~0ull - 1 || !cb) {
        memset(slot, 0, size);
        return fail(c, ERR_PARAM);
    }
    Work *w = calloc(1, sizeof *w);
    if (!w) return fail(c, ERR_NO_MEMORY);
    w->kind = W_REG_WAIT; w->cb = cb; w->ctx = ctx;
    w->wait_ms = ms; w->wait_flags = flags;
    if (history_wait) history_wait("wait_register", (w->wait_flags & 12) | (w->wait_ms == ~0u));
    // Publish directly to the guest before arming. A signalled target can
    // dispatch its callback before the generic WOW out-parameter copy-back.
    u64 value = narrow ? narrow((u64)w) : (u64)w;
    lock(&w->wait_update);
    memcpy(slot, &value, size);
    bool started = watch_start(w, h, deadline_ms(ms));
    unlock(&w->wait_update);
    if (!started) {
        memset(slot, 0, size);
        free(w);
        return fail(c, ERR_BAD_HANDLE);
    }
    return 1;
}
API(RegisterWaitForSingleObject) {
    return nt_register_wait(c, P(void, 0), arg(c, 1), arg(c, 2), arg(c, 3), U32(4), U32(5), NULL);
}
// Đóng việc hẹn giờ hay chờ. done = -1: đợi callback xong; handle khác: báo event đó
static u64 retire(Cpu *c, Work *w, u64 done) {
    if (!w) return fail(c, ERR_BAD_HANDLE);
    Obj *completion = NULL;
    if (done && done != ~0ull && !(completion = completion_event_get(done)))
        return fail(c, ERR_BAD_HANDLE);
    if (history_wait && w->kind == W_REG_WAIT && w->watch && w->watch->obj->type == OBJ_THREAD)
        history_wait("wait_cancel", ((ThreadObj *)w->watch->obj)->id);
    if (done == ~0ull) {
        alarm_set(&w->alarm, -1, 0); watch_stop(w);
        work_wait(w, false);
    }
    return work_retire(w, completion) ? fail(c, 997) : 1; // ERROR_IO_PENDING
}
API(UnregisterWait) { return retire(c, P(Work, 0), 0); }
API(UnregisterWaitEx) { return retire(c, P(Work, 0), arg(c, 1)); }
API(CreateGroup) { return (u64)calloc(1, sizeof(Group)); }
API(CreateTimerQueueTimer) {
    static Group all;
    Work *w = work_new(W_QUEUE_TIMER, arg(c, 2), arg(c, 3), 0); Group *g = arg(c, 1) ? P(Group, 1) : &all;
    w->alarm.fire = work_alarm;
    lock(&pool); w->group = g; w->gnext = g->head; w->glink = &g->head; if (g->head) g->head->glink = &w->gnext; g->head = w; unlock(&pool);
    *P(u64, 0) = (u64)w;
    u32 period = U32(5); // có chu kỳ thì Windows bỏ qua WT_EXECUTEONLYONCE
    w->once = !period;
    alarm_set(&w->alarm, now_ns() + U32(4) * 1000000ll, period * 1000000ll);
    return 1;
}
API(ChangeTimerQueueTimer) {
    Work *w = P(Work, 1);
    if (!w) return fail(c, ERR_PARAM);
    alarm_set(&w->alarm, -1, 0); // từ đây work_alarm không còn chạy
    if (w->expired) return 1;
    w->once = !U32(3);
    alarm_set(&w->alarm, now_ns() + U32(2) * 1000000ll, U32(3) * 1000000ll);
    return 1;
}
API(DeleteTimerQueueTimer) { return !arg(c, 1) ? fail(c, ERR_PARAM) : retire(c, P(Work, 1), arg(c, 2)); }
// Đóng mọi thành viên. Hủy hết các lượt đang chờ trước rồi mới đợi, để không lượt nào kịp chạy khi việc phía trước xong.
// Hàm báo hủy được gọi cho từng đối tượng chưa đóng, dù nó có lượt chờ hay không; khối TrySubmit thì không.
static void group_close(Cpu *c, Group *g, bool cancel, bool wait, u64 ctx) {
    if (cancel) {
        bool kick = false;
        lock(&pool);
        for (Work *w = g->head; w; w = w->gnext) if (w->queued) { w->waiters++; kick |= work_unqueue(w); if (w->waiters > 1) work_signal_idle(w); w->waiters--; }
        if (kick) pool_kick(); else unlock(&pool);
    }
    for (;;) {
        lock(&pool);
        Work *w = g->head;
        if (!w) { unlock(&pool); return; }
        group_leave(w);
        w->waiters++; // giữ cho tới hết vòng này
        bool closed = w->closed;
        unlock(&pool);
        if (!closed) { alarm_set(&w->alarm, -1, 0); watch_stop(w); }
        if (wait) work_wait(w, cancel);
        u64 obj = w->ctx, cancel_cb = w->cancel_cb;
        if (!closed) work_close(w);
        lock(&pool); w->waiters--; bool dead = work_unused(w); unlock(&pool);
        if (dead) work_free(w);
        if (!closed && cancel_cb) guest_call(c, cancel_cb, 2, (u64[]){ obj, ctx });
    }
}
API(DeleteTimerQueueEx) {
    group_close(c, P(Group, 0), true, arg(c, 1) == ~0ull, 0); free(P(Group, 0));
    Obj *o; if (arg(c, 1) && arg(c, 1) != ~0ull && (o = handle_get(arg(c, 1), OBJ_EVENT))) { event_set(o); obj_put(o); }
    return 1;
}
API(DeleteTimerQueue) { group_close(c, P(Group, 0), true, false, 0); free(P(Group, 0)); return 1; }
API(CloseThreadpoolCleanupGroupMembers) { group_close(c, P(Group, 0), U32(1), true, arg(c, 2)); return 0; }
API(CloseThreadpoolCleanupGroup) {
    Group *g = P(Group, 0);
    lock(&pool); while (g->head) group_leave(g->head); unlock(&pool);
    free(g);
    return 0;
}
API(QueryThreadpoolStackInformation) {
    Pool *p = P(Pool, 0); u64 *o = P(u64, 1);
    lock(&pool); o[0] = p->stack[0]; o[1] = p->stack[1]; unlock(&pool);
    return 1;
}
API(SetThreadpoolStackInformation) {
    Pool *p = P(Pool, 0); const u64 *o = P(u64, 1);
    lock(&pool);
    p->stack[0] = o[0]; p->stack[1] = o[1];
    if (o[0] > pool_stack && o[0] > default_stack() && o[0] <= 64u << 20) pool_stack = o[0]; // luồng dùng chung: lấy mức lớn nhất
    unlock(&pool);
    return 1;
}
API(CreateThreadpool) {
    if (arg(c, 0)) { set_err(c, 87); return 0; }
    Pool *p = calloc(1, sizeof *p);
    if (!p) { set_err(c, 8); return 0; }
    atomic_init(&p->refs, 1); p->max = POOL_LIMIT; p->end = &p->head; p->stack[0] = default_stack(); p->stack[1] = 4096;
    return (u64)p;
}
API(CloseThreadpool) { pool_put(P(Pool, 0)); return 0; }
static void pool_promote(Pool *p) {
    for (Work *w; p->running < p->max && (w = p->head);) {
        if (!(p->head = w->next)) p->end = &p->head;
        pool_push(w);
    }
}
API(SetThreadpoolThreadMinimum) {
    Pool *p = P(Pool, 0);
    u32 count = U32(1);
    if (!p) { set_err(c, 87); return 0; }
    lock(&pool);
    int before = p->min;
    if (count > (u32)(POOL_LIMIT - pool_floor + before)) {
        unlock(&pool); set_err(c, 8); return 0;
    }
    pool_floor += (int)count - before;
    p->min = (int)count;
    // Never allocate a guest stack or call the host thread loader under pool.
    while (pool_threads < pool_floor) {
        pool_threads++;
        unlock(&pool);
        if (!pool_spawn()) {
            lock(&pool);
            if (p->min == (int)count) { pool_floor += before - p->min; p->min = before; }
            unlock(&pool);
            set_err(c, 8); return 0;
        }
        lock(&pool);
    }
    if (p->max < p->min) { p->max = p->min; pool_promote(p); }
    pool_kick();
    return 1;
}
API(SetThreadpoolThreadMaximum) {
    Pool *p = P(Pool, 0); if (!p) return 0;
    lock(&pool); p->max = U32(1) ? (int)(U32(1) > POOL_LIMIT ? POOL_LIMIT : U32(1)) : 1;
    if (p->max < p->min) p->max = p->min;
    pool_promote(p);
    pool_kick();
    return 0;
}

// ---- đọc ghi chồng lấp báo về pool ----
// Một cổng hoàn tất chung của engine; một luồng lấy gói tin ra rồi giao cho pool chạy callback
static u64 io_port;
static void io_reader(void *unused) {
    (void)unused; Cpu *c = &self->cpu; u64 get = api_address("kernel32", "GetQueuedCompletionStatusEx"), to_dos = api_address("ntdll", "RtlNtStatusToDosError");
    u64 sp = c->r[RSP]; c->r[RSP] -= 0x900; u64 *e = (u64 *)(c->r[RSP] + 0x40); u32 *n = (u32 *)(c->r[RSP] + 0x20); // OVERLAPPED_ENTRY {khóa, ov, trạng thái, số byte}
    for (;;) {
        if (!(u32)guest_call(c, get, 6, (u64[]){ io_port, (u64)e, 64, (u64)n, ~0u, 0 })) continue;
        for (u32 i = 0; i < *n; i++) {
            Work *io = (Work *)e[4 * i]; u64 st = e[4 * i + 2] ? e[4 * i + 2] : e[4 * i + 1] ? *(u64 *)e[4 * i + 1] : 0;
            Work *w = calloc(1, sizeof *w); w->closed = true; w->cb = io->cb; w->ctx = io->ctx; w->pool = io->pool; if (w->pool) atomic_fetch_add(&w->pool->refs, 1); w->up = io; w->io_ov = e[4 * i + 1]; w->io_n = (u32)e[4 * i + 3];
            w->kind = io->kind == W_IO ? W_IO_DONE : W_IO_BOUND; w->result = !st ? 0 : to_dos ? (u32)guest_call(c, to_dos, 1, &st) : 31;
            submit(w);
        }
    }
    c->r[RSP] = sp;
}
static bool io_bind(Cpu *c, u64 file, Work *io) {
    static Lock once; u64 fn = api_address("kernel32", "CreateIoCompletionPort");
    if (!fn) return false;
    lock(&once);
    if (!io_port && (io_port = guest_call(c, fn, 4, (u64[]){ ~0ull, 0, 0, 0 }))) thread_start_host(io_reader, NULL);
    unlock(&once);
    return io_port && guest_call(c, fn, 4, (u64[]){ file, io_port, (u64)io, 0 });
}
// w->running của một TP_IO đếm các lượt StartThreadpoolIo chưa báo xong
static void io_done_end(Work *io) { lock(&pool); if (io->running > 0) work_drop(io); else unlock(&pool); }
API(CreateThreadpoolIo) { Work *w = work_new(W_IO, arg(c, 1), arg(c, 2), arg(c, 3)); if (io_bind(c, arg(c, 0), w)) return (u64)w; work_close(w); return 0; }
API(StartThreadpoolIo) { Work *w = P(Work, 0); lock(&pool); w->running++; unlock(&pool); return 0; }
API(CancelThreadpoolIo) { io_done_end(P(Work, 0)); return 0; }
API(BindIoCompletionCallback) { if (arg(c, 0) == ~0ull) return fail(c, ERR_BAD_HANDLE); Work *w = work_new(W_IO_BOUND, arg(c, 1), 0, 0); if (io_bind(c, arg(c, 0), w)) return 1; work_close(w); return 0; }
API(CallbackMayRunLong) { return 1; }
API(DisassociateCurrentThreadFromCallback) {
    ThreadObj *me = cur();
    Work *w = me->work;
    if (!w || me->detached_work || !arg(c, 0) || P(Instance, 0)->w != w) return 0;
    // Nhả người chờ nhưng giữ việc và pool đến lúc callback thật sự trả về.
    lock(&pool);
    me->detached_work = true;
    w->detached++;
    if (w->kind == W_IO_DONE) work_drop(w->up);
    else {
        work_signal_idle(w);
        unlock(&pool);
    }
    return 0;
}
API(SetEventWhenCallbackReturns) { P(Instance, 0)->event = arg(c, 1); return 0; }
API(ReleaseSemaphoreWhenCallbackReturns) { P(Instance, 0)->sem = arg(c, 1); P(Instance, 0)->sem_n = U32(2); return 0; }
API(ReleaseMutexWhenCallbackReturns) { P(Instance, 0)->mutex = arg(c, 1); return 0; }
API(LeaveCriticalSectionWhenCallbackReturns) { P(Instance, 0)->cs = arg(c, 1); return 0; }
API(FreeLibraryWhenCallbackReturns) { P(Instance, 0)->lib = arg(c, 1); return 0; }

// ---- fiber ----
// Đổi fiber là đổi thanh ghi trong Cpu rồi trả về như thường: vòng chạy lấy địa chỉ về từ ngăn xếp mới.
// Chỉ đúng khi SwitchToFiber được gọi từ mã Windows chạy thẳng trong luồng, không nằm trong callback lồng nhau.
typedef struct Fiber { u64 data, r[16]; V128 x[10]; u32 mxcsr; u64 low, high, frame_rsp; void *mem; bool started, root; u8 guard; u32 guarantee; struct FlsBox fls; } Fiber; // data phải đứng đầu: GetFiberData()
enum { TEB_FIBER = 0x20 };
static u64 fiber_adopt(Cpu *c, u64 data) {
    if (cur()->fiber) return fail(c, 1280);
    Fiber *f = aligned_alloc(16, (sizeof *f + 15) & ~15ul); memset(f, 0, sizeof *f);
    f->data = data; f->started = f->root = true; f->low = self->stack_low; f->high = self->stack_high;
    cur()->fiber = (u64)f; *(u64 *)(c->gs + TEB_FIBER) = (u64)f;
    return (u64)f;
}
static u64 fiber_new(u64 stack, u64 start, u64 param) {
    if (stack < 65536) stack = default_stack();
    stack = (stack + 0xffff) & ~0xffffull;
    void *mem = vg_alloc(0, stack, 3);
    if (!mem) return 0;
    Fiber *f = aligned_alloc(16, (sizeof *f + 15) & ~15ul); memset(f, 0, sizeof *f);
    f->data = param; f->mem = mem; f->low = (u64)mem; f->high = (u64)mem + stack; f->mxcsr = 0x1f80;
    u64 *sp = (u64 *)(f->high - 0x50); // sp[0]: nơi "trả về" tới lần đầu, sp[1]: địa chỉ về của hàm fiber
    sp[0] = start; sp[1] = api_address("kernel32", "ExitThread");
    f->r[RSP] = (u64)sp; f->frame_rsp = f->high;
    return (u64)f;
}
API(ConvertThreadToFiber) { return fiber_adopt(c, arg(c, 0)); }
API(CreateFiber) { return fiber_new(arg(c, 0), arg(c, 1), arg(c, 2)); }
API(CreateFiberEx) { return U32(2) & ~1u ? fail(c, ERR_PARAM) : fiber_new(arg(c, 1), arg(c, 3), arg(c, 4)); }
API(IsThreadAFiber) { return cur()->fiber != 0; }
API(ConvertFiberToThread) { ThreadObj *o = cur(); if (!o->fiber) return fail(c, 1281); free((void *)o->fiber); o->fiber = 0; *(u64 *)(c->gs + TEB_FIBER) = 0; return 1; }
API(DeleteFiber) {
    Fiber *f = P(Fiber, 0);
    if (!f) return 0;
    if ((u64)f == cur()->fiber) thread_exit(1);
    fls_drop(&f->fls);
    if (f->mem) vg_unalloc(f->mem, f->high - f->low);
    free(f);
    return 0;
}
API(SwitchToFiber) {
    ThreadObj *o = cur(); Fiber *to = P(Fiber, 0), *from = (Fiber *)o->fiber; CallFrame *fr = self->frames;
    if (!to || to == from) return 0;
    if (!from) from = (Fiber *)fiber_adopt(c, 0);
    fls_switch(&from->fls, &to->fls);
    while (fr && fr->prev) fr = fr->prev;
    memcpy(from->r, c->r, sizeof from->r); memcpy(from->x, c->x + 6, sizeof from->x); from->mxcsr = c->mxcsr;
    if (fr) { from->frame_rsp = fr->rsp; fr->rsp = to->frame_rsp; }
    memcpy(c->r, to->r, sizeof c->r); memcpy(c->x + 6, to->x, sizeof to->x); set_mxcsr(c, to->mxcsr);
    if (!to->started) { to->started = true; c->r[RCX] = to->data; }
    from->guarantee = *(u32 *)(c->gs + TEB_GUARANTEE);
    *(u32 *)(c->gs + TEB_GUARANTEE) = to->guarantee;
    self->stack_low = to->low; self->stack_high = to->high; seh_stack_changed(to->low, to->high, to->root ? NULL : &to->guard);
    *(u64 *)(c->gs + 0x1478) = to->low;
    *(u64 *)(c->gs + TEB_STACKLIMIT) = to->low; *(u64 *)(c->gs + TEB_STACKBASE) = to->high; *(u64 *)(c->gs + TEB_FIBER) = (u64)to;
    o->fiber = (u64)to;
    return 0;
}

// ---- hàm Nt ----
static u32 sync_status(Cpu *c) {
    switch (get_err(c)) {
    case 5: return 0xC0000022;
    case ERR_PARAM: return 0xC000000D;
    case ERR_TOO_MANY_POSTS: return 0xC0000047;
    default: return 0xC0000008;
    }
}
static u32 nt_wait_status(Cpu *c, u32 r) { return r == WAIT_TIMEOUT ? 0x102 : r == WAIT_FAILED ? sync_status(c) : r; }
API(NtWaitForSingleObject) { u64 h = arg(c, 0); return nt_wait_status(c, wait_handles(c, 1, &h, false, due_opt(P(i64, 2)), U32(1) & 0xff)); }
API(NtWaitForMultipleObjects) { return nt_wait_status(c, wait_handles(c, I32(0), P(u64, 1), !(U32(2) & 0xff), due_opt(P(i64, 4)), U32(3) & 0xff)); }
API(NtDelayExecution) {
    const i64 *t = P(i64, 1);
    if (t && !*t) return sleep_ms(0, U32(0) & 0xff);
    return wait_objs(0, NULL, false, due_opt(t), U32(0) & 0xff) == WAIT_APC ? WAIT_APC : 0;
}
API(NtYieldExecution) { spin_yield(); return 0; }
API(NtCreateEvent) { *P(u64, 0) = handle_new(event_new(U32(3) == 0, U32(4) & 0xff)); return 0; }
API(NtSetEvent) { return event_op(c, EVENT_SET, P(u32, 1)) ? 0 : sync_status(c); }
API(NtResetEvent) { return event_op(c, EVENT_RESET, P(u32, 1)) ? 0 : sync_status(c); }
API(NtReleaseSemaphore) { return f_ReleaseSemaphore(c) ? 0 : sync_status(c); }

enum { ST_HANDLE = 0xC0000008, ST_PARAM = 0xC000000D, ST_CLASS = 0xC0000003 };
API(NtClearEvent) { return event_op(c, EVENT_RESET, NULL) ? 0 : sync_status(c); }
API(NtPulseEvent) { return event_op(c, EVENT_PULSE, P(u32, 1)) ? 0 : sync_status(c); }
API(NtCreateSemaphore) { if (I32(4) <= 0 || I32(3) < 0 || I32(3) > I32(4)) return ST_PARAM; *P(u64, 0) = handle_new(semaphore_new(I32(3), I32(4))); return 0; }
API(NtCreateMutant) { *P(u64, 0) = handle_new(mutex_new(U32(3) & 0xff)); return 0; }
API(NtReleaseMutant) { if (arg(c, 1)) *P(u32, 1) = 0; return f_ReleaseMutex(c) ? 0 : get_err(c) == ERR_NOT_OWNER ? 0xC0000046 : ST_HANDLE; }
API(NtCreateThreadEx) { // (*handle, quyền, thuộc tính, tiến trình, hàm, tham số, cờ, 0, ngăn xếp, tối đa, danh sách)
    if (arg(c, 3) != ~0ull) return 0xC0000022;
    u64 h = thread_create(arg(c, 8), arg(c, 4), arg(c, 5), U32(6) & 1 ? 4 : 0, NULL);
    if (!h) return 0xC0000017;
    *P(u64, 0) = h; return 0;
}
API(RtlCreateUserThread) { // (tiến trình, bảo mật, treo, 0, giữ chỗ, cam kết, hàm, tham số, *handle, *CLIENT_ID)
    if (arg(c, 0) != ~0ull) return 0xC0000022;
    u32 id; u64 h = thread_create(arg(c, 4), arg(c, 6), arg(c, 7), U32(2) & 0xff ? 4 : 0, &id);
    if (!h) return 0xC0000017;
    if (arg(c, 8)) *P(u64, 8) = h; else handle_close(h);
    if (arg(c, 9)) P(u64, 9)[0] = *(u64 *)(c->gs + TEB_PID), P(u64, 9)[1] = id;
    return 0;
}
API(NtOpenThread) { ThreadObj *o = arg(c, 3) ? thread_by_id((u32)P(u64, 3)[1]) : NULL; if (!o) return 0xC000000B; u64 h = handle_new(&o->w.o); if (!h) obj_put(&o->w.o); *P(u64, 0) = h; return h ? 0 : 0xC0000017; }
API(NtTerminateThread) { if (!arg(c, 0)) thread_exit(U32(1)); return f_TerminateThread(c) ? 0 : ST_HANDLE; }
static u64 nt_count(Cpu *c, u32 v) { if (v == ~0u) return sync_status(c); if (arg(c, 1)) *P(u32, 1) = v; return 0; }
API(NtSuspendThread) { return nt_count(c, (u32)f_SuspendThread(c)); }
API(NtResumeThread) { return nt_count(c, (u32)f_ResumeThread(c)); }
API(NtQueueApcThread) { ThreadObj *o = thread_arg(c, 0); if (!o) return ST_HANDLE; bool ok = !o->done; if (ok) queue_apc(o, arg(c, 1), arg(c, 2), arg(c, 3), arg(c, 4)); obj_put(&o->w.o); return ok ? 0 : 0xC000004B; }
// ThreadNameInformation uses the guest UNICODE_STRING layout. Its string
// follows the header in the caller's buffer, with no trailing NUL.
static u32 query_thread_name(ThreadObj *o, u8 *out, u32 size, u32 *returned) {
    u32 header = wow_on ? 8 : 16;
    lock(&big);
    u16 bytes = o->desc_bytes;
    u32 need = header + bytes;
    u16 *snapshot = NULL;
    if (size >= need && out && bytes) {
        snapshot = malloc(bytes);
        if (snapshot) memcpy(snapshot, o->desc, bytes);
    }
    unlock(&big);
    if (size >= need) {
        if (!out) return 0xC0000005;
        if (bytes && !snapshot) return 0xC0000017;
        u64 buf = (u64)(out + header);
        memcpy(out, &bytes, 2);
        memcpy(out + 2, &bytes, 2);
        memcpy(out + header / 2, &buf, header / 2);
        if (bytes) memcpy(out + header, snapshot, bytes);
        free(snapshot);
    }
    if (returned) *returned = need;
    return size >= need ? 0 : 0xC0000023;
}
static u32 set_thread_name_info(ThreadObj *o, const u8 *in, u32 size) {
    if (wow_on ? size < 8 : size != 16) return 0xC0000004;
    if (!in) return 0xC0000005;
    u16 bytes, cap;
    u64 buf = 0;
    memcpy(&bytes, in, 2);
    memcpy(&cap, in + 2, 2);
    memcpy(&buf, in + (wow_on ? 4 : 8), wow_on ? 4 : 8);
    if ((bytes & 1) || bytes > cap) return ST_PARAM;
    return set_thread_name(o, (const u16 *)buf, bytes);
}
API(NtQueryInformationThread) { // (luồng, loại, ra, cỡ, *cỡ thật)
    ThreadObj *o = thread_arg(c, 0); u32 k = U32(1), n = 0; u64 v[6] = { 0 };
    if (!o) return ST_HANDLE;
    if (k == 38) {
        u32 st = query_thread_name(o, P(u8, 2), U32(3), P(u32, 4));
        obj_put(&o->w.o);
        return st;
    }
    switch (k) {
    case 0: { // ThreadBasicInformation: TEB32 is the guest FS base, not a truncated TEB64.
        lock(&big);
        u32 status = o->done ? o->code : 0x103;
        u64 teb = o->t ? (wow_on ? o->t->cpu.fs : (u64)o->t->teb) : 0;
        unlock(&big);
        u32 pid = *(u32 *)(c->gs + TEB_PID);
        int delta = o->prio, priority = guest_thread_priority(delta);
        int relative = delta <= -15 ? -16 : delta >= 15 ? 16 : delta;
        if (wow_on) {
            u32 info[7] = { status, (u32)teb, pid, o->id, (u32)o->affinity, (u32)priority, (u32)relative };
            n = sizeof(info);
            memcpy(v, info, n);
        } else {
            v[0] = status; v[1] = teb; v[2] = pid; v[3] = o->id; v[4] = o->affinity;
            v[5] = (u32)priority | ((u64)(u32)relative << 32);
            n = sizeof(v);
        }
        break;
    }
    case 1: v[0] = o->born; v[1] = o->died; v[3] = thread_cpu_ns(o) / 100; n = 32; break;
    case 9: v[0] = o->start; n = wow_on ? 4 : 8; break;                 // ThreadQuerySetWin32StartAddress
    case 12: v[0] = atomic_load(&live) == 1; n = 4; break; // ThreadAmILastThread
    case 14: v[0] = o->no_boost; n = 4; break;              // ThreadPriorityBoost
    case 17: case 16: n = k == 17 ? 1 : 4; break;          // ThreadHideFromDebugger, ThreadIsIoPending
    case 22: v[0] = o->io_priority; n = 4; break;           // ThreadIoPriority
    case 23: v[0] = thread_cycles(o); n = 16; break;        // ThreadCycleTime, reserved second QWORD
    case 24: v[0] = o->page_priority; n = 4; break;         // ThreadPagePriority
    case 30: v[0] = wow_on ? (u32)o->affinity : o->affinity; n = wow_on ? 12 : 16; break; // ThreadGroupInformation
    case 35: v[0] = atomic_load(&o->suspend); n = 4; break;
    }
    obj_put(&o->w.o);
    if (!n) return ST_CLASS;
    if (history_wait) history_wait(U32(3) == n ? "thread_query" : "thread_query_size", k);
    if (U32(3) != n) {
        // Native fixed-size queries preserve ReturnLength. WOW64 translates
        // these four classes even on a mismatch (start address loses 4 bytes).
        if (wow_on && arg(c, 4)) {
            switch (k) {
            case 0: *P(u32, 4) = n; break;
            case 1: case 23: *P(u32, 4) = 0; break;
            case 9: *P(u32, 4) = 0xfffffffcU; break;
            }
        }
        return 0xC0000004;
    }
    if (!arg(c, 2)) return 0xC0000005;
    memcpy(P(void, 2), v, n);
    // WOW64 leaves ReturnLength untouched for ThreadGroupInformation.
    if (arg(c, 4) && !(wow_on && k == 30)) *P(u32, 4) = n;
    return 0;
}
API(NtSetInformationThread) { // (luồng, loại, vào, cỡ)
    ThreadObj *o = thread_arg(c, 0); u32 k = U32(1); if (!o) return ST_HANDLE;
    u32 st = 0;
    if (k == 3 && U32(3) >= 4) { o->prio = *P(i32, 2); apply_priority(o); }
    else if (k == 4 || k == 30) {
        u32 width = wow_on ? 4 : 8;
        if (U32(3) != width + (k == 30 ? 8u : 0u)) st = 0xC0000004;
        else if (!arg(c, 2)) st = 0xC0000005;
        else {
            u64 mask = 0, group = 0;
            memcpy(&mask, P(u8, 2), width);
            if (k == 30) {
                memcpy(&group, P(u8, 2) + width, 8);
                if (!set_thread_group(o, mask, group, NULL)) st = ST_PARAM;
            } else if (!(mask & thread_mask())) st = ST_PARAM;
            else o->affinity = mask & thread_mask();
        }
    }
    else if (k == 14 || k == 22 || k == 24) {
        if (U32(3) != sizeof(u32)) st = 0xC0000004;
        else if (!arg(c, 2)) st = 0xC0000005;
        else {
            u32 value = *P(u32, 2);
            if (k == 14) o->no_boost = value != 0;
            else if (k == 22) {
                if (value > 4) st = ST_PARAM;
                else o->io_priority = (u8)value;
            } else if (!set_page_priority(o, value)) st = ST_PARAM;
        }
    }
    else if (k == 38) st = set_thread_name_info(o, P(u8, 2), U32(3));
    else if (k != 17 && k != 5 && k != 6 && k != 18 && k != 43) st = ST_CLASS;
    obj_put(&o->w.o);
    return st;
}

// ---- Ctrl+C và đóng cửa sổ dòng lệnh ----
// Tín hiệu của máy chỉ bật một ô nhớ; một luồng của engine đứng chờ ở đó rồi mới gọi hàm của chương trình, hàm đăng ký sau được hỏi trước
static u64 ctrl_fn[64]; static int ctrl_n; static Lock ctrl_lock; static bool ctrl_ignore; static _Atomic u32 ctrl_seq, ctrl_bits;
static void ctrl_post(u32 event) { atomic_fetch_or(&ctrl_bits, 1u << event); atomic_fetch_add(&ctrl_seq, 1); if (sleep_pending(&ctrl_seq)) futex_wake(&ctrl_seq, 1); }
static void ctrl_signal(int sig) { int e = errno; ctrl_post(sig == SIGINT ? 0 : sig == SIGQUIT ? 1 : 2); errno = e; }
static void ctrl_watch(void *unused) {
    (void)unused;
    for (;;) {
        u32 seq = atomic_load(&ctrl_seq), bits = atomic_exchange(&ctrl_bits, 0);
        if (!bits) { tracked_wait(&ctrl_seq, seq, -1); continue; }
        for (u64 ev = 0; ev < 7; ev++) if (bits >> ev & 1 && !(ev == 0 && ctrl_ignore)) {
            u64 fn[64]; bool handled = false; lock(&ctrl_lock); int n = ctrl_n; memcpy(fn, ctrl_fn, sizeof fn); unlock(&ctrl_lock);
            while (n && !handled) handled = (u32)guest_call(&self->cpu, fn[--n], 1, &ev) != 0;
            if (!handled || ev >= 2) process_exit(0xC000013A); // STATUS_CONTROL_C_EXIT
        }
    }
}
static void ctrl_start(void) {
    static bool on; if (on) return;
    on = true; struct sigaction a = { .sa_handler = ctrl_signal, .sa_flags = SA_ONSTACK | SA_RESTART }; sigemptyset(&a.sa_mask);
    sigaction(SIGINT, &a, NULL); sigaction(SIGQUIT, &a, NULL); sigaction(SIGTERM, &a, NULL); sigaction(SIGHUP, &a, NULL);
    thread_start_host(ctrl_watch, NULL);
}
API(SetConsoleCtrlHandler) {
    u64 fn = arg(c, 0); u64 ok = 1; bool start = false;
    lock(&ctrl_lock);
    if (!fn) ctrl_ignore = U32(1);
    else if (U32(1)) { if (ctrl_n < 64) ctrl_fn[ctrl_n++] = fn, start = true; else ok = 0; }
    else { int i = ctrl_n; while (i && ctrl_fn[i - 1] != fn) i--; if (!i) ok = 0; else { memmove(ctrl_fn + i - 1, ctrl_fn + i, (size_t)(ctrl_n - i) * 8); ctrl_n--; } }
    unlock(&ctrl_lock);
    if (start || ctrl_ignore) ctrl_start();
    return ok ? 1 : fail(c, ERR_PARAM);
}
API(GenerateConsoleCtrlEvent) { // (0 Ctrl+C, 1 Ctrl+Break; nhóm): chỉ gửi cho chính tiến trình này
    if (U32(0) > 1) return fail(c, ERR_PARAM);
    if (U32(1) && U32(1) != *(u32 *)(c->gs + TEB_PID)) return fail(c, ERR_UNSUPPORTED);
    ctrl_start(); ctrl_post(U32(0));
    return 1;
}

#define K(n) { "kernel32", #n, f_##n, NULL }
#define KA(n, f) { "kernel32", #n, f_##f, NULL }
#define N(n) { "ntdll", #n, f_##n, NULL }
#define NA(n, f) { "ntdll", #n, f_##f, NULL }
const Api api_thread[] = {
    K(CreateThread), K(CreateRemoteThread), K(CreateRemoteThreadEx), K(ExitThread), K(FreeLibraryAndExitThread), K(GetCurrentThread), K(GetCurrentThreadId), K(OpenThread),
    K(GetThreadId), K(GetProcessIdOfThread), K(GetExitCodeThread), K(TerminateThread), K(ResumeThread), K(SuspendThread), K(SetThreadPriority), K(GetThreadPriority),
    K(SetThreadAffinityMask), K(SetThreadGroupAffinity), K(GetThreadGroupAffinity), K(SetThreadIdealProcessor), K(SetThreadIdealProcessorEx), K(GetThreadIdealProcessorEx),
    K(SetThreadPriorityBoost), K(GetThreadPriorityBoost), K(SetThreadInformation), K(GetThreadInformation), K(SetThreadSelectedCpuSets), K(QueueUserAPC2), K(SetConsoleCtrlHandler), K(GenerateConsoleCtrlEvent),
    K(InitializeSynchronizationBarrier), K(EnterSynchronizationBarrier), K(DeleteSynchronizationBarrier), K(GetThreadIOPendingFlag), K(SetThreadStackGuarantee), K(GetCurrentThreadStackLimits),
    K(SetThreadDescription), K(GetThreadDescription), K(GetThreadTimes), K(QueryThreadCycleTime), K(QueueUserAPC), K(Sleep), K(SleepEx), K(SwitchToThread),
    K(CreateEventA), K(CreateEventW), K(CreateEventExA), K(CreateEventExW), K(OpenEventA), K(OpenEventW), K(SetEvent), K(ResetEvent), K(PulseEvent),
    K(CreateMutexA), K(CreateMutexW), K(CreateMutexExA), K(CreateMutexExW), K(OpenMutexA), K(OpenMutexW), K(ReleaseMutex),
    K(CreateSemaphoreA), K(CreateSemaphoreW), K(CreateSemaphoreExA), K(CreateSemaphoreExW), K(OpenSemaphoreA), K(OpenSemaphoreW), K(ReleaseSemaphore),
    K(CreateWaitableTimerA), K(CreateWaitableTimerW), K(CreateWaitableTimerExA), K(CreateWaitableTimerExW), K(OpenWaitableTimerW), K(SetWaitableTimer), KA(SetWaitableTimerEx, SetWaitableTimer), K(CancelWaitableTimer),
    K(WaitForSingleObject), K(WaitForSingleObjectEx), K(WaitForMultipleObjects), K(WaitForMultipleObjectsEx), K(SignalObjectAndWait),
    K(TlsAlloc), K(TlsFree), K(TlsGetValue), K(TlsGetValue2), K(TlsSetValue), K(FlsAlloc), K(FlsFree), K(FlsGetValue), KA(FlsGetValue2, FlsGetValue), K(FlsSetValue),
    K(InitializeCriticalSection), K(InitializeCriticalSectionAndSpinCount), K(InitializeCriticalSectionEx), K(EnterCriticalSection), K(LeaveCriticalSection),
    K(TryEnterCriticalSection), K(DeleteCriticalSection), K(SetCriticalSectionSpinCount),
    K(InitializeSRWLock), K(AcquireSRWLockExclusive), K(AcquireSRWLockShared), K(ReleaseSRWLockExclusive), K(ReleaseSRWLockShared), K(TryAcquireSRWLockExclusive), K(TryAcquireSRWLockShared),
    K(InitializeConditionVariable), K(WakeConditionVariable), K(WakeAllConditionVariable), K(SleepConditionVariableCS), K(SleepConditionVariableSRW),
    K(InitOnceInitialize), K(InitOnceExecuteOnce), K(InitOnceBeginInitialize), K(InitOnceComplete), K(WaitOnAddress), K(WakeByAddressSingle), K(WakeByAddressAll),
    K(InitializeSListHead), K(InterlockedPushEntrySList), K(InterlockedPopEntrySList), K(InterlockedFlushSList), K(InterlockedPushListSListEx), K(QueryDepthSList),
    K(QueueUserWorkItem), K(TrySubmitThreadpoolCallback), K(CreateThreadpoolWork), K(SubmitThreadpoolWork), KA(WaitForThreadpoolWorkCallbacks, WaitForThreadpoolCallbacks), KA(CloseThreadpoolWork, CloseThreadpoolObject),
    K(CreateThreadpoolTimer), K(SetThreadpoolTimer), K(SetThreadpoolTimerEx), K(IsThreadpoolTimerSet), KA(WaitForThreadpoolTimerCallbacks, WaitForThreadpoolCallbacks), KA(CloseThreadpoolTimer, CloseThreadpoolObject),
    K(CreateThreadpoolWait), K(SetThreadpoolWait), K(SetThreadpoolWaitEx), KA(WaitForThreadpoolWaitCallbacks, WaitForThreadpoolCallbacks), KA(CloseThreadpoolWait, CloseThreadpoolObject),
    K(CreateThreadpoolIo), K(StartThreadpoolIo), K(CancelThreadpoolIo), KA(WaitForThreadpoolIoCallbacks, WaitForThreadpoolCallbacks), KA(CloseThreadpoolIo, CloseThreadpoolObject), K(BindIoCompletionCallback),
    K(RegisterWaitForSingleObject), K(UnregisterWait), K(UnregisterWaitEx), KA(CreateTimerQueue, CreateGroup), K(CreateTimerQueueTimer), K(ChangeTimerQueueTimer), K(DeleteTimerQueueTimer), K(DeleteTimerQueue), K(DeleteTimerQueueEx),
    KA(CreateThreadpoolCleanupGroup, CreateGroup), K(CloseThreadpoolCleanupGroupMembers), K(CloseThreadpoolCleanupGroup), K(QueryThreadpoolStackInformation), K(SetThreadpoolStackInformation), K(CreateThreadpool), K(CloseThreadpool), K(SetThreadpoolThreadMinimum), K(SetThreadpoolThreadMaximum),
    K(CallbackMayRunLong), K(DisassociateCurrentThreadFromCallback), K(SetEventWhenCallbackReturns), K(ReleaseSemaphoreWhenCallbackReturns), K(ReleaseMutexWhenCallbackReturns), K(LeaveCriticalSectionWhenCallbackReturns), K(FreeLibraryWhenCallbackReturns),
    K(ConvertThreadToFiber), KA(ConvertThreadToFiberEx, ConvertThreadToFiber), K(CreateFiber), K(CreateFiberEx), K(IsThreadAFiber), K(ConvertFiberToThread), K(DeleteFiber), K(SwitchToFiber),

    N(RtlInitializeCriticalSection), N(RtlInitializeCriticalSectionAndSpinCount), NA(RtlInitializeCriticalSectionEx, RtlInitializeCriticalSectionAndSpinCount), NA(RtlEnterCriticalSection, EnterCriticalSection),
    NA(RtlLeaveCriticalSection, LeaveCriticalSection), NA(RtlTryEnterCriticalSection, TryEnterCriticalSection), NA(RtlDeleteCriticalSection, DeleteCriticalSection), NA(RtlSetCriticalSectionSpinCount, SetCriticalSectionSpinCount), N(RtlIsCriticalSectionLockedByThread),
    NA(RtlInitializeSRWLock, InitializeSRWLock), NA(RtlAcquireSRWLockExclusive, AcquireSRWLockExclusive), NA(RtlAcquireSRWLockShared, AcquireSRWLockShared), NA(RtlReleaseSRWLockExclusive, ReleaseSRWLockExclusive), NA(RtlReleaseSRWLockShared, ReleaseSRWLockShared),
    NA(RtlTryAcquireSRWLockExclusive, TryAcquireSRWLockExclusive), NA(RtlTryAcquireSRWLockShared, TryAcquireSRWLockShared),
    NA(RtlInitializeConditionVariable, InitializeConditionVariable), NA(RtlWakeConditionVariable, WakeConditionVariable), NA(RtlWakeAllConditionVariable, WakeAllConditionVariable), N(RtlSleepConditionVariableCS), N(RtlSleepConditionVariableSRW),
    NA(RtlRunOnceInitialize, InitOnceInitialize), N(RtlWaitOnAddress), NA(RtlWakeAddressSingle, WakeByAddressSingle), NA(RtlWakeAddressAll, WakeByAddressAll),
    NA(RtlInitializeSListHead, InitializeSListHead), NA(RtlInterlockedPushEntrySList, InterlockedPushEntrySList), NA(RtlInterlockedPopEntrySList, InterlockedPopEntrySList), NA(RtlInterlockedFlushSList, InterlockedFlushSList),
    NA(RtlInterlockedPushListSListEx, InterlockedPushListSListEx), NA(RtlQueryDepthSList, QueryDepthSList), N(RtlFirstEntrySList), NA(RtlExitUserThread, ExitThread),
    N(NtWaitForSingleObject), NA(ZwWaitForSingleObject, NtWaitForSingleObject), N(NtWaitForMultipleObjects), N(NtDelayExecution), NA(ZwDelayExecution, NtDelayExecution), N(NtYieldExecution), NA(ZwYieldExecution, NtYieldExecution),
    N(NtCreateEvent), N(NtSetEvent), N(NtResetEvent), N(NtReleaseSemaphore), N(NtTestAlert),
    N(NtClearEvent), N(NtPulseEvent), N(NtCreateSemaphore), N(NtCreateMutant), N(NtReleaseMutant), N(NtCreateThreadEx), N(RtlCreateUserThread), N(NtOpenThread), N(NtTerminateThread), N(NtSuspendThread), N(NtResumeThread), N(NtQueueApcThread),
    N(NtQueryInformationThread), NA(ZwQueryInformationThread, NtQueryInformationThread), N(NtSetInformationThread), NA(ZwSetInformationThread, NtSetInformationThread), N(NtAlertThreadByThreadId), N(NtWaitForAlertByThreadId),
    N(RtlRunOnceExecuteOnce), N(RtlRunOnceBeginInitialize), N(RtlRunOnceComplete),
    { 0 }
};
