// OpenMP của Visual C++ (vcomp140 và các đời trước). Chạy thẳng bằng mã máy: chỉ thân vòng lặp là mã của chương trình.
// Luồng phụ là luồng Windows thật (CreateThread) và được giữ lại dùng cho lần song song sau. Chờ thì quay vài micro giây rồi mới ngủ bằng futex.
#define _GNU_SOURCE
#include "nt_ext.h"
#include <errno.h>
#include <linux/futex.h>
#include <pthread.h>
#include <sched.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>

#define F(n) static u64 f_##n(Cpu *c __attribute__((unused)))
extern const Api api_omp[];
enum { WS_RING = 32, MAX_THREADS = 64, MAX_ARGS = 60 };
static void fwait(_Atomic u32 *p, u32 v) { syscall(SYS_futex, p, FUTEX_WAIT_PRIVATE, v, NULL, NULL, 0); }
static void fwake(_Atomic u32 *p) { syscall(SYS_futex, p, FUTEX_WAKE_PRIVATE, 0x7fffffff, NULL, NULL, 0); }
static inline void relax(void) {
#if defined(__x86_64__)
    __builtin_ia32_pause();
#else
    __asm__ volatile("yield");
#endif
}
static u32 wait_change(_Atomic u32 *p, u32 old) { // chờ tới khi *p khác old
    u32 v;
    for (int k = 0; k < 2000; k++) { if ((v = atomic_load_explicit(p, memory_order_acquire)) != old) return v; relax(); }
    while ((v = atomic_load(p)) == old) fwait(p, old);
    return v;
}
// Một lần chia việc (for động, sections, single). seq là số thứ tự của nó trong đội; ô chỉ được dùng lại khi mọi luồng đã rời.
typedef struct { _Atomic u32 seq, leave, ord; pthread_mutex_t lock; _Atomic u64 pos; } Share;
typedef struct Team { int n; u64 wrapper; int nargs; u64 args[MAX_ARGS]; _Atomic u32 arrived, phase, running; Share share[WS_RING]; void *_Atomic copy; } Team;
typedef struct Worker { // trạng thái OpenMP của một luồng
    struct Worker *idle; _Atomic u32 job; Team *team; int num, want, max; bool nested_off_done, is_worker;
    u32 seq; Share *cur; u64 first, total, chunk; i64 step; int kind; bool wide, once, ord_done; u64 ord;
} Worker;
static __thread Worker *me;
static Worker *idle_list; static pthread_mutex_t idle_lock = PTHREAD_MUTEX_INITIALIZER;
static int nested, dynamic_on, default_max;
static Worker *state(void) { if (!me) { me = calloc(1, sizeof *me); if (!me) die("hết bộ nhớ cho OpenMP"); } return me; }
static int procs(void) { static int n; if (!n) { cpu_set_t s; int k = sched_getaffinity(0, sizeof s, &s) ? 1 : CPU_COUNT(&s); n = k < 1 ? 1 : k > MAX_THREADS ? MAX_THREADS : k; } return n; }
static int max_threads(Worker *w) {
    if (w->max) return w->max;
    if (!default_max) { const char *e = getenv("OMP_NUM_THREADS"); int n = e ? atoi(e) : 0; default_max = n > 0 && n <= MAX_THREADS ? n : procs(); }
    return default_max;
}
static void call_body(Cpu *c, Team *t) { for (int i = 0; i < 4 && i < t->nargs; i++) c->x[i].q[0] = t->args[i]; guest_call(c, t->wrapper, t->nargs, t->args); }
static void team_barrier(Team *t) {
    u32 ph = atomic_load(&t->phase);
    if (atomic_fetch_add(&t->arrived, 1) + 1 == (u32)t->n) { atomic_store(&t->arrived, 0); atomic_store(&t->phase, ph + 1); fwake(&t->phase); }
    else wait_change(&t->phase, ph);
}
F(__worker) { // thân của luồng phụ: nhận việc, làm, nằm chờ
    Worker *w = P(Worker, 0); me = w; u32 seen = 0;
    for (;;) {
        seen = wait_change(&w->job, seen);
        Team *t = w->team; w->seq = 0; w->cur = NULL; w->want = 0; w->max = 0;
        call_body(c, t);
        w->team = NULL;
        pthread_mutex_lock(&idle_lock); w->idle = idle_list; idle_list = w; pthread_mutex_unlock(&idle_lock); // về hàng chờ trước khi báo xong, để lần song song kế tiếp gặp ngay
        if (atomic_fetch_sub(&t->running, 1) == 1) fwake(&t->running); // sau dòng này không đụng tới t nữa
    }
    return 0;
}
static Worker *worker_get(Cpu *c) {
    pthread_mutex_lock(&idle_lock); Worker *w = idle_list; if (w) idle_list = w->idle; pthread_mutex_unlock(&idle_lock);
    if (w) return w;
    if (!(w = calloc(1, sizeof *w))) return NULL;
    w->is_worker = true;
    u64 h = guest_call(c, api_address("kernel32", "CreateThread"), 6, (u64[]){ 0, 0, api_address("vcomp140", "__worker"), (u64)w, 0, 0 });
    if (!h) { free(w); return NULL; }
    guest_call(c, api_address("kernel32", "CloseHandle"), 1, (u64[]){ h });
    return w;
}
F(_vcomp_fork) {
    Worker *w = state(); int nargs = I32(1), n = w->want ? w->want : max_threads(w); Team *t, *outer = w->team;
    if (nargs < 0 || nargs > MAX_ARGS) die("_vcomp_fork: %d tham số", nargs);
    w->want = 0;
    if (!U32(0) || (outer && outer->n > 1 && !nested)) n = 1;
    if (n > MAX_THREADS) n = MAX_THREADS;
    if (n < 1) n = 1;
    if (!(t = aligned_alloc(64, (sizeof *t + 63) & ~63ull))) die("hết bộ nhớ cho OpenMP");
    memset(t, 0, sizeof *t); t->wrapper = arg(c, 2); t->nargs = nargs;
    for (int i = 0; i < nargs; i++) t->args[i] = arg(c, 3 + i);
    for (int i = 0; i < WS_RING; i++) pthread_mutex_init(&t->share[i].lock, NULL);
    Worker *team[MAX_THREADS]; int got = 1;
    while (got < n && (team[got] = worker_get(c))) got++; // không mở thêm được luồng thì làm với số đang có
    t->n = got; atomic_store(&t->running, (u32)got - 1);
    Worker keep = *w; w->team = t; w->num = 0; w->seq = 0; w->cur = NULL;
    for (int i = 1; i < got; i++) { team[i]->team = t; team[i]->num = i; atomic_fetch_add(&team[i]->job, 1); fwake(&team[i]->job); }
    call_body(c, t);
    for (u32 v; (v = atomic_load(&t->running));) wait_change(&t->running, v);
    w->team = outer; w->num = keep.num; w->seq = keep.seq; w->cur = keep.cur; w->first = keep.first; w->total = keep.total; w->chunk = keep.chunk; w->step = keep.step; w->kind = keep.kind; w->once = keep.once; w->ord = keep.ord;
    free(t);
    return 0;
}
F(_vcomp_barrier) { Worker *w = state(); if (w->team && w->team->n > 1) team_barrier(w->team); return 0; }
F(_vcomp_set_num_threads) { int n = I32(0); if (n >= 1) state()->want = n; return 0; }
F(_vcomp_flush) { atomic_thread_fence(memory_order_seq_cst); return 0; }
F(_vcomp_master_begin) { return state()->num == 0; }
F(nothing) { return 0; }
static int team_n(Worker *w) { return w->team ? w->team->n : 1; }

// ---- for chia đều ----
static void simple(Worker *w, u64 first, u64 last, u64 step, bool up, u64 mask, u64 *b, u64 *e) {
    int n = team_n(w); if (!step) step = 1;
    u64 total = 1 + (((up ? last - first : first - last) & mask) / step), each = total / (u64)n, more = total % (u64)n, k = (u64)w->num, start = k * each + (k < more ? k : more), cnt = each + (k < more);
    if (!total) { cnt = k ? 0 : cnt; } // trọn 2^64 lượt: không có trong thực tế
    if (!cnt) { *b = up ? 1 : 0; *e = up ? 0 : 1; return; }
    *b = up ? first + start * step : first - start * step; *e = up ? *b + (cnt - 1) * step : *b - (cnt - 1) * step;
}
F(_vcomp_for_static_simple_init) { u64 b, e; simple(state(), U32(0), U32(1), U32(2), U32(3) != 0, 0xffffffff, &b, &e); *P(u32, 4) = (u32)b; *P(u32, 5) = (u32)e; return 0; }
F(_vcomp_for_static_simple_init_i8) { u64 b, e; simple(state(), arg(c, 0), arg(c, 1), arg(c, 2), U32(3) != 0, ~0ull, &b, &e); *P(u64, 4) = b; *P(u64, 5) = e; return 0; }
// Chia theo khúc cố định: loops là số khúc của luồng này, next là quãng nhảy tới khúc kế, lastchunk là điểm đầu của khúc cuối cùng (mã sinh ra cắt khúc đó về last)
static bool chunks(Worker *w, i64 first, i64 last, i64 step, i64 chunk, u64 mask, u64 *out) {
    u64 n = (u64)team_n(w), k = (u64)w->num;
    if (!step) return false;
    if (chunk < 1) chunk = 1;
    if (step > 0 ? first > last : first < last) { memset(out, 0, 5 * sizeof *out); return true; }
    u64 total = 1 + ((u64)(step > 0 ? last - first : first - last) & mask) / (u64)(step > 0 ? step : -step), parts = (total + (u64)chunk - 1) / (u64)chunk;
    out[0] = parts / n + (k < parts % n); out[1] = (u64)(first + (i64)k * chunk * step); out[2] = out[1] + (u64)((chunk - 1) * step); out[3] = (u64)((i64)n * chunk * step); out[4] = (u64)(first + (i64)(parts - 1) * chunk * step);
    if (out[1] == out[4] && out[0]) out[2] = (u64)last;
    return true;
}
F(_vcomp_for_static_init) { u64 o[5]; if (chunks(state(), I32(0), I32(1), I32(2), I32(3), 0xffffffff, o)) for (int i = 0; i < 5; i++) if (arg(c, 4 + i)) *P(u32, 4 + i) = (u32)o[i]; return 0; }
F(_vcomp_for_static_init_i8) { u64 o[5]; if (chunks(state(), (i64)arg(c, 0), (i64)arg(c, 1), (i64)arg(c, 2), (i64)arg(c, 3), ~0ull, o)) for (int i = 0; i < 5; i++) if (arg(c, 4 + i)) *P(u64, 4 + i) = o[i]; return 0; }

// ---- chia việc động ----
static Share *share_enter(Worker *w, bool *first) { // luồng đầu tiên tới thì mở ô
    static __thread Share alone; Team *t = w->team; u32 seq = ++w->seq;
    if (!t || t->n == 1) { memset(&alone, 0, sizeof alone); *first = true; return &alone; }
    Share *s = &t->share[seq % WS_RING]; *first = false;
    if (atomic_load(&s->seq) != seq) for (;;) {
        pthread_mutex_lock(&s->lock);
        u32 have = atomic_load(&s->seq); bool ready = have == seq || !have || atomic_load(&s->leave) == (u32)t->n;
        if (have != seq && ready) { atomic_store(&s->pos, 0); atomic_store(&s->ord, 0); atomic_store(&s->leave, 0); atomic_store(&s->seq, seq); *first = true; }
        pthread_mutex_unlock(&s->lock);
        if (ready) break;
        sched_yield(); // có luồng còn chậm hơn cả vòng nhẫn
    }
    return s;
}
static void share_leave(Worker *w) { if (w->cur) atomic_fetch_add(&w->cur->leave, 1); w->cur = NULL; }
static void dyn_init(Worker *w, u32 flags, u64 first, u64 last, u64 step, u64 chunk, bool wide) {
    bool f, up = flags & 0x40; w->cur = share_enter(w, &f); if (!step) step = 1;
    u64 span = up ? last - first : first - last; if (!wide) span = (u32)span;
    w->first = first; w->total = span / step + 1; w->step = up ? (i64)step : -(i64)step; w->chunk = chunk ? chunk : 1; w->kind = flags & 0xf; w->wide = wide; w->once = false; w->ord_done = false; w->ord = 0;
}
F(_vcomp_for_dynamic_init) { dyn_init(state(), U32(0), U32(1), U32(2), U32(3), U32(4), false); return 0; }
F(_vcomp_for_dynamic_init_i8) { dyn_init(state(), U32(0), arg(c, 1), arg(c, 2), arg(c, 3), arg(c, 4), true); return 0; }
static bool dyn_next(Worker *w, u64 *b, u64 *e) {
    Share *s = w->cur; u64 at, n;
    if (!s) return false;
    if (w->kind == 1) { // static: mỗi luồng một phần liền nhau
        u64 t = (u64)team_n(w), k = (u64)w->num, each = w->total / t, more = w->total % t; at = k * each + (k < more ? k : more); n = each + (k < more);
        if (w->once || !n) { share_leave(w); return false; }
        w->once = true;
    } else if (w->kind == 3) { // guided: khúc nhỏ dần theo phần còn lại
        at = atomic_load(&s->pos);
        do { if (at >= w->total) { share_leave(w); return false; } u64 left = w->total - at; n = left / (2 * (u64)team_n(w)); if (n < w->chunk) n = w->chunk; if (n > left) n = left; } while (!atomic_compare_exchange_weak(&s->pos, &at, at + n));
    } else {
        at = atomic_load(&s->pos); if (at < w->total) at = atomic_fetch_add(&s->pos, w->chunk);
        if (at >= w->total) { share_leave(w); return false; }
        n = w->total - at < w->chunk ? w->total - at : w->chunk;
    }
    w->ord = at; w->ord_done = false;
    *b = w->first + at * (u64)w->step; *e = *b + (n - 1) * (u64)w->step;
    return true;
}
F(_vcomp_for_dynamic_next) { u64 b, e; if (!dyn_next(state(), &b, &e)) return 0; *P(u32, 0) = (u32)b; *P(u32, 1) = (u32)e; return 1; }
F(_vcomp_for_dynamic_next_i8) { u64 b, e; if (!dyn_next(state(), &b, &e)) return 0; *P(u64, 0) = b; *P(u64, 1) = e; return 1; }
static void ord_wait(Worker *w) { Share *s = w->cur; if (s && team_n(w) > 1) for (u32 v; (v = atomic_load(&s->ord)) != (u32)w->ord;) wait_change(&s->ord, v); }
static void ord_pass(Worker *w) { Share *s = w->cur; w->ord++; if (s && team_n(w) > 1) { atomic_store(&s->ord, (u32)w->ord); fwake(&s->ord); } }
F(_vcomp_ordered_begin) { ord_wait(state()); return 0; }
F(_vcomp_ordered_end) { Worker *w = state(); ord_pass(w); w->ord_done = true; return 0; }
F(_vcomp_ordered_loop_end) { Worker *w = state(); if (!w->ord_done) { ord_wait(w); ord_pass(w); } w->ord_done = false; return 0; } // lượt không qua vùng ordered vẫn phải nhường lượt
F(_vcomp_sections_init) { Worker *w = state(); bool f; w->cur = share_enter(w, &f); w->total = U32(0); return 0; }
F(_vcomp_sections_next) { Worker *w = state(); if (!w->cur) return (u32)-1; u64 k = atomic_fetch_add(&w->cur->pos, 1); if (k < w->total) return k; share_leave(w); return (u32)-1; }
F(_vcomp_single_begin) { Worker *w = state(); bool f; w->cur = share_enter(w, &f); share_leave(w); return f; }
F(_vcomp_copyprivate_broadcast) { Worker *w = state(); if (w->team) atomic_store(&w->team->copy, P(void, 0)); return 0; }
F(_vcomp_copyprivate_receive) { Worker *w = state(); return w->team ? (u64)atomic_load(&w->team->copy) : 0; }
// critical: con trỏ rỗng ban đầu, luồng đầu tiên tạo CRITICAL_SECTION
F(_vcomp_enter_critsect) {
    _Atomic u64 *slot = P(_Atomic u64, 0); u64 cs = atomic_load(slot);
    if (!cs) {
        cs = (u64)calloc(1, 64); if (!cs) die("hết bộ nhớ cho OpenMP");
        guest_call(c, api_address("kernel32", "InitializeCriticalSection"), 1, &cs);
        u64 none = 0; if (!atomic_compare_exchange_strong(slot, &none, cs)) { guest_call(c, api_address("kernel32", "DeleteCriticalSection"), 1, &cs); free((void *)cs); cs = none; }
    }
    guest_call(c, api_address("kernel32", "EnterCriticalSection"), 1, &cs); return 0;
}
F(_vcomp_leave_critsect) { u64 cs = arg(c, 0); if (cs) guest_call(c, api_address("kernel32", "LeaveCriticalSection"), 1, &cs); return 0; }

// ---- atomic và reduction ----
#define CASLOOP(T, U, p, expr) { _Atomic U *q = (_Atomic U *)(p); U o = atomic_load(q), nv; do { T a; memcpy(&a, &o, sizeof a); a = (T)(expr); memcpy(&nv, &a, sizeof nv); } while (!atomic_compare_exchange_weak(q, &o, nv)); }
#define AT(op, sfx, T, U, expr) F(_vcomp_atomic_##op##_##sfx) { T b = (T)arg(c, 1); CASLOOP(T, U, arg(c, 0), expr) return 0; }
#define AT_ALL(op, expr) AT(op, i1, i8_t, u8, expr) AT(op, i2, i16, u16, expr) AT(op, i4, i32, u32, expr) AT(op, i8, i64, u64, expr)
#define AT_U(op, expr) AT(op, ui1, u8, u8, expr) AT(op, ui2, u16, u16, expr) AT(op, ui4, u32, u32, expr) AT(op, ui8, u64, u64, expr)
#define AT_R(op, expr) F(_vcomp_atomic_##op##_r4) { float b = argf(c, 1); CASLOOP(float, u32, arg(c, 0), expr) return 0; } F(_vcomp_atomic_##op##_r8) { double b = argd(c, 1); CASLOOP(double, u64, arg(c, 0), expr) return 0; }
typedef signed char i8_t;
AT_ALL(add, (u64)a + (u64)b) AT_ALL(sub, (u64)a - (u64)b) AT_ALL(mul, (u64)a * (u64)b) AT_ALL(and, a & b) AT_ALL(or, a | b) AT_ALL(xor, a ^ b) AT_ALL(shl, (u64)a << (b & 63)) AT_ALL(shr, a >> (b & (8 * sizeof a - 1))) AT_U(shr, a >> (b & (8 * sizeof a - 1)))
AT_ALL(bool_and, a && b) AT_ALL(bool_or, a || b)
AT_R(add, a + b) AT_R(sub, a - b) AT_R(mul, a * b) AT_R(div, a / b) AT_R(bool_and, a != 0 && b != 0) AT_R(bool_or, a != 0 || b != 0)
static void div_zero(Cpu *c) { guest_call(c, api_address("kernel32", "RaiseException"), 4, (u64[]){ 0xC0000094u, 0, 0, 0 }); }
#define DIV(sfx, T, U) F(_vcomp_atomic_div_##sfx) { T b = (T)arg(c, 1); if (!b) { div_zero(c); return 0; } CASLOOP(T, U, arg(c, 0), (T)(a / b)) return 0; }
#define DIVS(sfx, T, U) F(_vcomp_atomic_div_##sfx) { T b = (T)arg(c, 1); if (!b) { div_zero(c); return 0; } CASLOOP(T, U, arg(c, 0), b == -1 ? (T)(0 - (u64)a) : (T)(a / b)) return 0; }
DIVS(i1, i8_t, u8) DIVS(i2, i16, u16) DIVS(i4, i32, u32) DIVS(i8, i64, u64) DIV(ui1, u8, u8) DIV(ui2, u16, u16) DIV(ui4, u32, u32) DIV(ui8, u64, u64)
#define REDUCE(sfx, T, U, val, bits) F(_vcomp_reduction_##sfx) { T b = val; u64 p = arg(c, 1); switch (U32(0) >> 8 & 0xf) { case 1: CASLOOP(T, U, p, a + b) break; case 2: CASLOOP(T, U, p, a * b) break; bits case 6: CASLOOP(T, U, p, a != 0 && b != 0) break; case 7: CASLOOP(T, U, p, a != 0 || b != 0) break; } return 0; }
#define BITS(T, U) case 3: CASLOOP(T, U, p, a & b) break; case 4: CASLOOP(T, U, p, a | b) break; case 5: CASLOOP(T, U, p, a ^ b) break;
REDUCE(i1, u8, u8, (u8)arg(c, 2), BITS(u8, u8)) REDUCE(i2, u16, u16, (u16)arg(c, 2), BITS(u16, u16)) REDUCE(i4, u32, u32, U32(2), BITS(u32, u32)) REDUCE(i8, u64, u64, arg(c, 2), BITS(u64, u64)) REDUCE(r4, float, u32, argf(c, 2), ) REDUCE(r8, double, u64, argd(c, 2), )
#define f__vcomp_reduction_u1 f__vcomp_reduction_i1
#define f__vcomp_reduction_u2 f__vcomp_reduction_i2
#define f__vcomp_reduction_u4 f__vcomp_reduction_i4
#define f__vcomp_reduction_u8 f__vcomp_reduction_i8

// ---- omp_* ----
F(omp_get_thread_num) { return (u32)state()->num; }
F(omp_get_num_threads) { return (u32)team_n(state()); }
F(omp_get_max_threads) { return (u32)max_threads(state()); }
F(omp_set_num_threads) { int n = I32(0); if (n >= 1) state()->max = n > MAX_THREADS ? MAX_THREADS : n; return 0; }
F(omp_get_num_procs) { return (u32)procs(); }
F(omp_in_parallel) { return team_n(state()) > 1; }
F(omp_get_nested) { return (u32)nested; }
F(omp_set_nested) { nested = U32(0) != 0; return 0; }
F(omp_get_dynamic) { return (u32)dynamic_on; }
F(omp_set_dynamic) { dynamic_on = U32(0) != 0; return 0; }
F(omp_get_wtime) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return retd(c, (double)t.tv_sec + (double)t.tv_nsec * 1e-9); }
F(omp_get_wtick) { return retd(c, 1e-7); }
typedef struct { _Atomic u32 held; u32 depth; Worker *owner; } Lock; // omp_lock_t là một con trỏ
F(omp_init_lock) { Lock *l = calloc(1, sizeof *l); if (!l) die("hết bộ nhớ cho OpenMP"); *P(Lock *, 0) = l; return 0; }
F(omp_destroy_lock) { free(*P(Lock *, 0)); *P(Lock *, 0) = NULL; return 0; }
static bool lock_try(Lock *l) { u32 z = 0; return atomic_compare_exchange_strong(&l->held, &z, 1); }
static void lock_take(Lock *l) { for (int k = 0; k < 200; k++) { if (lock_try(l)) return; relax(); } while (atomic_exchange(&l->held, 2)) fwait(&l->held, 2); }
static void lock_drop(Lock *l) { if (atomic_exchange(&l->held, 0) == 2) syscall(SYS_futex, &l->held, FUTEX_WAKE_PRIVATE, 1, NULL, NULL, 0); }
F(omp_set_lock) { lock_take(*P(Lock *, 0)); return 0; }
F(omp_unset_lock) { lock_drop(*P(Lock *, 0)); return 0; }
F(omp_test_lock) { return lock_try(*P(Lock *, 0)); }
F(omp_set_nest_lock) { Lock *l = *P(Lock *, 0); Worker *w = state(); if (__atomic_load_n(&l->owner, __ATOMIC_RELAXED) != w) { lock_take(l); __atomic_store_n(&l->owner, w, __ATOMIC_RELAXED); } l->depth++; return 0; }
F(omp_unset_nest_lock) { Lock *l = *P(Lock *, 0); if (!--l->depth) { __atomic_store_n(&l->owner, NULL, __ATOMIC_RELAXED); lock_drop(l); } return 0; }
F(omp_test_nest_lock) { Lock *l = *P(Lock *, 0); Worker *w = state(); if (__atomic_load_n(&l->owner, __ATOMIC_RELAXED) != w) { if (!lock_try(l)) return 0; __atomic_store_n(&l->owner, w, __ATOMIC_RELAXED); } return ++l->depth; }
#define f_omp_init_nest_lock f_omp_init_lock
#define f_omp_destroy_nest_lock f_omp_destroy_lock

// Các đời vcomp xuất cùng tên với cùng cách gọi trên x64
#define K(D, n) { D, #n, f_##n, NULL }
#define A4(D, op) K(D, _vcomp_atomic_##op##_i1), K(D, _vcomp_atomic_##op##_i2), K(D, _vcomp_atomic_##op##_i4), K(D, _vcomp_atomic_##op##_i8)
#define AU(D, op) K(D, _vcomp_atomic_##op##_ui1), K(D, _vcomp_atomic_##op##_ui2), K(D, _vcomp_atomic_##op##_ui4), K(D, _vcomp_atomic_##op##_ui8)
#define AR(D, op) K(D, _vcomp_atomic_##op##_r4), K(D, _vcomp_atomic_##op##_r8)
#define R(D, s) K(D, _vcomp_reduction_##s)
#define ROWS(D) \
    K(D, __worker), K(D, _vcomp_fork), K(D, _vcomp_barrier), K(D, _vcomp_set_num_threads), K(D, _vcomp_flush), K(D, _vcomp_master_begin), { D, "_vcomp_master_end", f_nothing, NULL }, { D, "_vcomp_for_static_end", f_nothing, NULL }, { D, "_vcomp_single_end", f_nothing, NULL }, { D, "_vcomp_master_barrier", f__vcomp_barrier, NULL }, \
    K(D, _vcomp_for_static_simple_init), K(D, _vcomp_for_static_simple_init_i8), K(D, _vcomp_for_static_init), K(D, _vcomp_for_static_init_i8), K(D, _vcomp_for_dynamic_init), K(D, _vcomp_for_dynamic_init_i8), K(D, _vcomp_for_dynamic_next), K(D, _vcomp_for_dynamic_next_i8), \
    K(D, _vcomp_ordered_begin), K(D, _vcomp_ordered_end), K(D, _vcomp_ordered_loop_end), K(D, _vcomp_sections_init), K(D, _vcomp_sections_next), K(D, _vcomp_single_begin), K(D, _vcomp_copyprivate_broadcast), K(D, _vcomp_copyprivate_receive), K(D, _vcomp_enter_critsect), K(D, _vcomp_leave_critsect), { D, "_vcomp_get_thread_num", f_omp_get_thread_num, NULL }, \
    A4(D, add), A4(D, sub), A4(D, mul), A4(D, and), A4(D, or), A4(D, xor), A4(D, shl), A4(D, shr), AU(D, shr), A4(D, bool_and), A4(D, bool_or), A4(D, div), AU(D, div), AR(D, add), AR(D, sub), AR(D, mul), AR(D, div), AR(D, bool_and), AR(D, bool_or), R(D, i1), R(D, i2), R(D, i4), R(D, i8), R(D, u1), R(D, u2), R(D, u4), R(D, u8), R(D, r4), R(D, r8), \
    K(D, omp_get_thread_num), K(D, omp_get_num_threads), K(D, omp_get_max_threads), K(D, omp_set_num_threads), K(D, omp_get_num_procs), K(D, omp_in_parallel), K(D, omp_get_nested), K(D, omp_set_nested), K(D, omp_get_dynamic), K(D, omp_set_dynamic), K(D, omp_get_wtime), K(D, omp_get_wtick), \
    K(D, omp_init_lock), K(D, omp_destroy_lock), K(D, omp_set_lock), K(D, omp_unset_lock), K(D, omp_test_lock), K(D, omp_init_nest_lock), K(D, omp_destroy_nest_lock), K(D, omp_set_nest_lock), K(D, omp_unset_nest_lock), K(D, omp_test_nest_lock)
const Api api_omp[] = { ROWS("vcomp140"), ROWS("vcomp"), ROWS("vcomp120"), ROWS("vcomp110"), ROWS("vcomp100"), ROWS("vcomp90"), { 0 } };
