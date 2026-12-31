// Phần đồng bộ, bộ nhớ, luồng và danh sách của nhân Windows thu nhỏ, cho máy chủ driver (nt_driver_may.c). Viết theo tài liệu WDK.
// Mọi đối tượng chờ được (KEVENT, KMUTEX, KSEMAPHORE, KTIMER) nằm trong bộ nhớ của driver và do một khóa chung kmu canh.
#define _GNU_SOURCE
#include "nt_driver_may.h"
#include <sched.h>
#include <stdarg.h>
#include <sys/mman.h>
#include <unistd.h>
#include "nt_winver.h"
bool thread_start_host(void (*)(void *), void *);
u32 wait_objs(int n, Obj **objs, bool all, i64 deadline, bool alertable); // nt_thread.c
_Noreturn void thread_exit(u32 code);
_Noreturn void seh_raise(Cpu *c, u32 code, u32 flags, int nargs, const u64 *args); // nt_seh.c
void event_set(Obj *o); void event_reset(Obj *o);

pthread_mutex_t kmu = PTHREAD_MUTEX_INITIALIZER; pthread_cond_t kcv;
__attribute__((constructor)) static void start(void) { pthread_condattr_t a; pthread_condattr_init(&a); pthread_condattr_setclock(&a, CLOCK_MONOTONIC); pthread_cond_init(&kcv, &a); }
static i64 now_ns(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec * 1000000000ll + t.tv_nsec; }
static i64 filetime(void) { struct timespec t; clock_gettime(CLOCK_REALTIME, &t); return t.tv_sec * 10000000ll + t.tv_nsec / 100 + 116444736000000000ll; }
static void kwake(void) { pthread_cond_broadcast(&kcv); }
static void ksleep(i64 until) { if (until < 0) pthread_cond_wait(&kcv, &kmu); else pthread_cond_timedwait(&kcv, &kmu, &(struct timespec){ until / 1000000000, until % 1000000000 }); } // đang giữ kmu

void *pool(u64 n) { return proc_alloc(n ? n : 1, true); }
void pool_free(void *p) { if (p) proc_free(p); }

// ======== IRQL và khóa xoay ========

u8 irql_raise(u8 to) { u8 o = kt.irql; if (to > o) kt.irql = to; return o; }
void irql_lower(u8 to) { kt.irql = to; }
F(KeGetCurrentIrql) { return kt.irql; }
F(KfRaiseIrql) { u8 o = kt.irql; kt.irql = (u8)U32(0); return o; }
F(KeRaiseIrql) { *P(u8, 1) = kt.irql; kt.irql = (u8)U32(0); return 0; }
F(KeRaiseIrqlToDpcLevel) { return irql_raise(2); }
F(KeLowerIrql) { kt.irql = (u8)U32(0); return 0; }
static void spin(u64 *l) {
    i64 end = 0;
    for (int n = 0; atomic_exchange_explicit((_Atomic u64 *)l, 1, memory_order_seq_cst); n++) {
        if (n < 100) continue;
        sched_yield(); if (n % 256) continue;
        i64 t = now_ns(); if (!end) end = t + 10000000000ll; else if (t > end) bugcheck(0x133, 1, (u64)l, 0, 0); // DPC_WATCHDOG_VIOLATION: khóa chết
    }
}
static void unspin(u64 *l) { atomic_store_explicit((_Atomic u64 *)l, 0, memory_order_seq_cst); }
F(KeInitializeSpinLock) { *P(u64, 0) = 0; return 0; }
F(KeAcquireSpinLockRaiseToDpc) { u8 o = irql_raise(2); spin(P(u64, 0)); return o; }
F(KeAcquireSpinLock) { u8 o = irql_raise(2); spin(P(u64, 0)); *P(u8, 1) = o; return 0; }
F(KeReleaseSpinLock) { unspin(P(u64, 0)); irql_lower((u8)U32(1)); return 0; }
F(KeAcquireSpinLockAtDpcLevel) { spin(P(u64, 0)); return 0; }
F(KeReleaseSpinLockFromDpcLevel) { unspin(P(u64, 0)); return 0; }
F(KeTryToAcquireSpinLockAtDpcLevel) { return !atomic_exchange(P(_Atomic u64, 0), 1); }
F(KeTestSpinLock) { return !atomic_load(P(_Atomic u64, 0)); }
F(KeAcquireInStackQueuedSpinLock) { u64 *h = P(u64, 1); h[0] = 0; h[1] = arg(c, 0); *(u8 *)&h[2] = irql_raise(2); spin(P(u64, 0)); return 0; }
F(KeReleaseInStackQueuedSpinLock) { u64 *h = P(u64, 0); unspin((u64 *)h[1]); irql_lower(*(u8 *)&h[2]); return 0; }
F(KeAcquireInStackQueuedSpinLockAtDpcLevel) { u64 *h = P(u64, 1); h[0] = 0; h[1] = arg(c, 0); spin(P(u64, 0)); return 0; }
F(KeReleaseInStackQueuedSpinLockFromDpcLevel) { unspin((u64 *)P(u64, 0)[1]); return 0; }

// ======== luồng và tiến trình (đối tượng rỗng, chỉ mang số hiệu) ========

typedef struct Proc { struct Proc *next; u32 pid; _Alignas(16) u8 obj[256]; } Proc;
static u8 *process(u32 pid) { static Proc *all; pthread_mutex_lock(&kmu); Proc *p = all; while (p && p->pid != pid) p = p->next; if (!p && (p = calloc(1, sizeof *p))) { p->pid = pid; p->obj[0] = 3; M(u32, p->obj, 0x80) = pid; p->next = all; all = p; } pthread_mutex_unlock(&kmu); return p ? p->obj : NULL; }
void kthread_enter(u32 pid) { kt.pid = pid; if (!kt.thread) { u8 *t = kt.thread = calloc(1, 0x100); t[0] = 6; M(u32, t, 0x80) = self->id; M(i32, t, 0x84) = 8; } M(u64, kt.thread, 0x88) = (u64)process(pid); *(u64 *)(self->teb + 0x188) = (u64)kt.thread; } // gs:[188h]: KTHREAD đang chạy
F(KeGetCurrentThread) { return (u64)kt.thread; }
F(PsGetCurrentProcess) { return (u64)process(kt.pid); }
F(PsGetCurrentProcessId) { return kt.pid; }
F(PsGetCurrentThreadId) { return self->id; }
F(PsGetProcessId) { return M(u32, arg(c, 0), 0x80); }
F(IoGetRequestorProcess) { c->r[RAX] = 0; extern u64 f_IoGetRequestorProcessId(Cpu *); return (u64)process((u32)f_IoGetRequestorProcessId(c)); }
F(ExGetPreviousMode) { return kt.user; }
F(PsGetVersion) { if (P(u32, 0)) *P(u32, 0) = 10; if (P(u32, 1)) *P(u32, 1) = 0; if (P(u32, 2)) *P(u32, 2) = WIN_BUILD; if (P(Ustr, 3)) *P(Ustr, 3) = (Ustr){ 0 }; return 1; }
typedef struct { u64 fn, ctx; } Start;
F(ThreadStart) { Start s = *P(Start, 0); free(P(void, 0)); kthread_enter(4); call(s.fn, s.ctx); return 0; }
F(PsCreateSystemThread) { // (*handle, quyền, thuộc tính, tiến trình, cid, hàm, ngữ cảnh)
    static u64 fn; if (!fn) fn = native_stub("ntoskrnl", "ThreadStart", f_ThreadStart);
    Start *s = malloc(sizeof *s); if (!s) return ST_NOMEM; *s = (Start){ arg(c, 5), arg(c, 6) }; u32 id = 0;
    u64 h = api("kernel32", "CreateThread", 6, 0ull, 0ull, fn, (u64)s, 0ull, (u64)&id); if (!h) { free(s); return ST_NOMEM; }
    *P(u64, 0) = h; if (P(u64, 4)) { P(u64, 4)[0] = 4; P(u64, 4)[1] = id; } return 0;
}
F(PsTerminateSystemThread) { thread_exit(U32(0)); }
// Ưu tiên của luồng khách, không đổi lịch chạy của máy chủ.
F(KeSetPriorityThread) {
    return (u32)__atomic_exchange_n(&M(i32, arg(c, 0), 0x84), I32(1), __ATOMIC_RELAXED);
}
F(KeQueryPriorityThread) {
    return (u32)__atomic_load_n(&M(i32, arg(c, 0), 0x84), __ATOMIC_RELAXED);
}

// Việc chạy ở PASSIVE_LEVEL: luồng rảnh thì dùng lại, không có thì mở thêm, vì một việc được phép ngủ lâu
typedef struct Job { struct Job *next; void (*fn)(void *); void *arg; } Job;
static Job *jobs, **job_tail = &jobs; static int idle, waiting, starting, workers; static pthread_mutex_t jmu = PTHREAD_MUTEX_INITIALIZER; static pthread_cond_t jcv = PTHREAD_COND_INITIALIZER;
static void worker(void *arg) {
    (void)arg; kthread_enter(4);
    pthread_mutex_lock(&jmu); starting--; workers++;
    for (;;) {
        while (!jobs) { idle++; pthread_cond_wait(&jcv, &jmu); idle--; }
        Job *j = jobs; if (!(jobs = j->next)) job_tail = &jobs;
        waiting--; pthread_mutex_unlock(&jmu); j->fn(j->arg); free(j); pthread_mutex_lock(&jmu);
    }
}
void job(void (*fn)(void *), void *arg) {
    Job *j = malloc(sizeof *j); if (!j) bugcheck(0x4D, 0, 0, 0, 0); *j = (Job){ NULL, fn, arg };
    pthread_mutex_lock(&jmu); *job_tail = j; job_tail = &j->next; waiting++;
    // Trừ cả luồng đang khởi động để tránh mở thừa khi dồn nhiều việc.
    bool more = waiting > idle + starting;
    if (more) starting++;
    if (idle) pthread_cond_signal(&jcv);
    pthread_mutex_unlock(&jmu);
    if (more && !thread_start_host(worker, NULL)) {
        pthread_mutex_lock(&jmu);
        starting--;
        bool stalled = waiting && !workers && !starting;
        pthread_mutex_unlock(&jmu);
        if (stalled) bugcheck(0x4D, 0, 0, 0, 0);
    }
}
typedef struct { u64 dev, fn, ctx; bool ex, own; } Work;
static void work_run(void *arg) { Work *w = arg, v = *w; if (v.ex) call(v.fn, v.dev, v.ctx, (u64)w); else call(v.fn, v.dev, v.ctx); if (kt.irql) bugcheck(0xE1, v.fn, kt.irql, 0, 0); } // WORKER_THREAD_RETURNED_AT_BAD_IRQL
F(IoAllocateWorkItem) { Work *w = pool(sizeof *w); if (w) w->dev = arg(c, 0); return (u64)w; }
F(IoFreeWorkItem) { pool_free(P(void, 0)); return 0; }
F(IoQueueWorkItem) { Work *w = P(Work, 0); w->fn = arg(c, 1); w->ctx = arg(c, 3); w->ex = false; job(work_run, w); return 0; }
F(IoQueueWorkItemEx) { f_IoQueueWorkItem(c); return 0; }
static void work_ex(void *arg) { u64 *w = arg; call(w[2], w[3]); }
F(ExQueueWorkItem) { job(work_ex, P(void, 0)); return 0; }

// ======== đối tượng chờ được ========

void event_init(void *ev, int type, int state) { u8 *e = ev; memset(e, 0, 0x18); e[0] = (u8)type; e[2] = 6; M(i32, e, 4) = state; M(u64, e, 8) = M(u64, e, 16) = (u64)e + 8; }
typedef struct { u8 type, pad[7]; Obj *o; _Atomic i32 refs; } Wrap; // đối tượng của engine lấy qua ObReferenceObjectByHandle
static bool take(u8 *o, bool peek) { // đang giữ kmu
    i32 *s = &M(i32, o, 4);
    switch (o[0]) {
    case T_EVENT: case T_TIMER: return *s != 0;
    case T_SYNC: case T_SYNC_TIMER: if (!*s) return false; if (!peek) *s = 0; return true;
    case T_MUTANT: if (*s <= 0 && M(u8 *, o, 0x28) != kt.thread) return false; if (!peek) { --*s; M(u8 *, o, 0x28) = kt.thread; } return true;
    case T_SEM: if (*s <= 0) return false; if (!peek) --*s; return true;
    case T_OBJ: return wait_objs(1, &((Wrap *)o)->o, false, 0, false) == 0;
    case T_REMOTE: return false; // chỉ chương trình mới chờ được event của nó
    }
    bugcheck(0x18, o[0], (u64)o, 0, 0);
}
u32 kwait(int n, u64 *obj, bool all, const i64 *timeout) {
    i64 end = !timeout ? -1 : *timeout <= 0 ? now_ns() - *timeout * 100 : now_ns() + (*timeout - filetime()) * 100; bool poll = false;
    if (kt.irql >= 2 && (!timeout || *timeout)) bugcheck(0xA, 0, kt.irql, 0, 0); // không được ngủ ở DISPATCH_LEVEL
    for (int i = 0; i < n; i++) poll |= *(u8 *)obj[i] == T_OBJ;
    pthread_mutex_lock(&kmu);
    for (;;) {
        int ready = 0, first = -1;
        for (int i = 0; i < n; i++) if (take((u8 *)obj[i], all)) { ready++; if (first < 0) first = i; if (!all) break; }
        if (all ? ready == n : ready > 0) { if (all) for (int i = 0; i < n; i++) if (*(u8 *)obj[i] != T_OBJ) take((u8 *)obj[i], false); pthread_mutex_unlock(&kmu); return all ? 0 : (u32)first; }
        i64 t = now_ns(); if (end >= 0 && t >= end) { pthread_mutex_unlock(&kmu); return 0x102; }
        i64 next = poll ? t + 2000000 : -1; if (end >= 0 && (next < 0 || end < next)) next = end;
        ksleep(next);
    }
}
i32 event_signal(void *ev, i32 state) { // KeSetEvent, KeResetEvent
    u8 *e = ev; if (e[0] == T_REMOTE) { remote_signal((u64)e, state ? DRV_SET : DRV_RESET); return 0; }
    if (e[0] == T_OBJ) { if (state) event_set(((Wrap *)e)->o); else event_reset(((Wrap *)e)->o); return 0; }
    pthread_mutex_lock(&kmu); i32 old = M(i32, e, 4); M(i32, e, 4) = state; if (state) kwake(); pthread_mutex_unlock(&kmu); return old;
}
F(KeInitializeEvent) { event_init(P(void, 0), U32(1) ? T_SYNC : T_EVENT, U32(2) & 0xff); return 0; }
F(KeSetEvent) { return (u64)(u32)event_signal(P(void, 0), 1); }
F(KeResetEvent) { return (u64)(u32)event_signal(P(void, 0), 0); }
F(KeReadStateEvent) { return (u64)(u32)M(i32, arg(c, 0), 4); }
F(KeWaitForSingleObject) { u64 o = arg(c, 0); return kwait(1, &o, false, P(i64, 4)); }
F(KeWaitForMultipleObjects) { return kwait((int)U32(0), P(u64, 1), U32(2) == 0, P(i64, 6)); } // 0: WaitAll
F(KeInitializeMutex) { u8 *m = P(u8, 0); memset(m, 0, 0x38); event_init(m, T_MUTANT, 1); m[2] = 14; m[0x31] = 1; return 0; }
F(KeReleaseMutex) { u8 *m = P(u8, 0); pthread_mutex_lock(&kmu); i32 old = M(i32, m, 4); if (M(u8 *, m, 0x28) != kt.thread) { pthread_mutex_unlock(&kmu); seh_raise(c, 0xC0000046, 1, 0, NULL); } if (++M(i32, m, 4) == 1) { M(u64, m, 0x28) = 0; kwake(); } pthread_mutex_unlock(&kmu); return (u64)(u32)old; }
F(KeInitializeSemaphore) { u8 *s = P(u8, 0); memset(s, 0, 0x20); event_init(s, T_SEM, (int)U32(1)); s[2] = 8; M(u32, s, 0x18) = U32(2); return 0; }
F(KeReleaseSemaphore) { u8 *s = P(u8, 0); pthread_mutex_lock(&kmu); i32 old = M(i32, s, 4), n = old + I32(2); if (n > M(i32, s, 0x18) || n < old) { pthread_mutex_unlock(&kmu); seh_raise(c, 0xC0000047, 1, 0, NULL); } M(i32, s, 4) = n; kwake(); pthread_mutex_unlock(&kmu); return (u64)(u32)old; }
F(KeDelayExecutionThread) { u8 none[0x18]; event_init(none, T_EVENT, 0); u64 o = (u64)none; kwait(1, &o, false, P(i64, 2)); return 0; }
F(KeStallExecutionProcessor) { i64 end = now_ns() + U32(0) * 1000ll; while (now_ns() < end) {} return 0; }

// ======== DPC và hẹn giờ: một luồng, chạy ở DISPATCH_LEVEL ========

static u8 *dpcs, **dpc_tail = &dpcs, *timers; static bool dpc_on; static u64 dpc_done, dpc_put; static __thread bool dpc_self; // nối qua KDPC+8 và KTIMER+20
#define DPC_NEXT(d) M(u8 *, d, 8)
#define TIMER_NEXT(t) M(u8 *, t, 0x20)
static bool dpc_add(u8 *d, u64 a, u64 b) { if (M(u64, d, 0x38)) return false; M(u64, d, 0x38) = 1; M(u64, d, 0x28) = a; M(u64, d, 0x30) = b; DPC_NEXT(d) = NULL; if (!dpcs) dpc_tail = &dpcs; *dpc_tail = d; dpc_tail = &DPC_NEXT(d); dpc_put++; kwake(); return true; } // đang giữ kmu
static bool timer_drop(u8 *t) { for (u8 **p = &timers; *p; p = &TIMER_NEXT(*p)) if (*p == t) { *p = TIMER_NEXT(t); t[3] = 0; return true; } return false; }
static void dpc_loop(void *arg) {
    (void)arg; kthread_enter(4); kt.irql = 2; dpc_self = true;
    pthread_mutex_lock(&kmu);
    for (;;) {
        i64 t = now_ns(), next = -1;
        for (u8 *x = timers, *n; x; x = n) {
            n = TIMER_NEXT(x); i64 due = M(i64, x, 0x18);
            if (due > t) { if (next < 0 || due < next) next = due; continue; }
            M(i32, x, 4) = 1; kwake(); u32 period = M(u32, x, 0x3c);
            if (period) { due += period * 1000000ll; if (due <= t) due = t + period * 1000000ll; M(i64, x, 0x18) = due; if (next < 0 || due < next) next = due; } else timer_drop(x);
            if (M(u8 *, x, 0x30)) dpc_add(M(u8 *, x, 0x30), 0, 0);
        }
        u8 *d = dpcs;
        if (!d) { ksleep(next); continue; }
        if (!(dpcs = DPC_NEXT(d))) dpc_tail = &dpcs;
        u64 fn = M(u64, d, 0x18), ctx = M(u64, d, 0x20), a = M(u64, d, 0x28), b = M(u64, d, 0x30); M(u64, d, 0x38) = 0; // từ đây driver được bỏ hay xếp lại nó
        pthread_mutex_unlock(&kmu); call(fn, (u64)d, ctx, a, b); kt.irql = 2; pthread_mutex_lock(&kmu); dpc_done++; kwake();
    }
}
static void dpc_start(void) { if (!dpc_on) { dpc_on = true; if (!thread_start_host(dpc_loop, NULL)) bugcheck(0x4D, 0, 0, 0, 0); } }
void dpc_flush(void) { pthread_mutex_lock(&kmu); u64 want = dpc_put; i64 end = now_ns() + 5000000000ll; while (!dpc_self && (i64)(want - dpc_done) > 0 && now_ns() < end) ksleep(end); pthread_mutex_unlock(&kmu); }
F(KeFlushQueuedDpcs) { dpc_flush(); return 0; }
F(KeInitializeDpc) { u8 *d = P(u8, 0); memset(d, 0, 0x40); d[0] = 0x13; d[1] = 1; M(u64, d, 0x18) = arg(c, 1); M(u64, d, 0x20) = arg(c, 2); return 0; }
F(KeInsertQueueDpc) { pthread_mutex_lock(&kmu); bool ok = dpc_add(P(u8, 0), arg(c, 1), arg(c, 2)); dpc_start(); pthread_mutex_unlock(&kmu); return ok; }
F(KeRemoveQueueDpc) { u8 *d = P(u8, 0); bool ok = false; pthread_mutex_lock(&kmu); for (u8 **p = &dpcs; *p; p = &DPC_NEXT(*p)) if (*p == d) { *p = DPC_NEXT(d); if (dpc_tail == &DPC_NEXT(d)) dpc_tail = p; M(u64, d, 0x38) = 0; dpc_done++; ok = true; break; } pthread_mutex_unlock(&kmu); return ok; }
F(KernelNothing) { return 0; }
F(KeInitializeTimer) { u8 *t = P(u8, 0); memset(t, 0, 0x40); event_init(t, T_TIMER, 0); return 0; }
F(KeInitializeTimerEx) { u8 *t = P(u8, 0); memset(t, 0, 0x40); event_init(t, U32(1) ? T_SYNC_TIMER : T_TIMER, 0); return 0; }
static u64 timer_set(u8 *t, i64 due, u32 period, u8 *dpc) {
    pthread_mutex_lock(&kmu); bool was = timer_drop(t); M(i32, t, 4) = 0; M(i64, t, 0x18) = due <= 0 ? now_ns() - due * 100 : now_ns() + (due - filetime()) * 100; M(u8 *, t, 0x30) = dpc; M(u32, t, 0x3c) = period;
    TIMER_NEXT(t) = timers; timers = t; t[3] = 1; dpc_start(); kwake(); pthread_mutex_unlock(&kmu); return was;
}
F(KeSetTimer) { return timer_set(P(u8, 0), (i64)arg(c, 1), 0, P(u8, 2)); }
F(KeSetTimerEx) { return timer_set(P(u8, 0), (i64)arg(c, 1), U32(2), P(u8, 3)); }
F(KeCancelTimer) { pthread_mutex_lock(&kmu); bool ok = timer_drop(P(u8, 0)); pthread_mutex_unlock(&kmu); return ok; }

// ======== khóa ngủ ========

static void fast_take(u8 *m) { pthread_mutex_lock(&kmu); while (M(i32, m, 0) != 1) ksleep(-1); M(i32, m, 0) = 0; M(u8 *, m, 8) = kt.thread; pthread_mutex_unlock(&kmu); }
static void fast_drop(u8 *m) { pthread_mutex_lock(&kmu); M(i32, m, 0) = 1; M(u64, m, 8) = 0; kwake(); pthread_mutex_unlock(&kmu); }
F(ExAcquireFastMutex) { u8 o = irql_raise(1); fast_take(P(u8, 0)); M(u32, arg(c, 0), 0x30) = o; return 0; }
F(ExReleaseFastMutex) { u8 o = (u8)M(u32, arg(c, 0), 0x30); fast_drop(P(u8, 0)); irql_lower(o); return 0; }
F(ExTryToAcquireFastMutex) { u8 *m = P(u8, 0); pthread_mutex_lock(&kmu); bool ok = M(i32, m, 0) == 1; if (ok) { M(i32, m, 0) = 0; M(u8 *, m, 8) = kt.thread; M(u32, m, 0x30) = irql_raise(1); } pthread_mutex_unlock(&kmu); return ok; }
F(KeInitializeGuardedMutex) { u8 *m = P(u8, 0); memset(m, 0, 0x38); M(i32, m, 0) = 1; return 0; }
F(KeAcquireGuardedMutex) { fast_take(P(u8, 0)); return 0; }
F(KeReleaseGuardedMutex) { fast_drop(P(u8, 0)); return 0; }
F(KeTryToAcquireGuardedMutex) { u8 *m = P(u8, 0); pthread_mutex_lock(&kmu); bool ok = M(i32, m, 0) == 1; if (ok) { M(i32, m, 0) = 0; M(u8 *, m, 8) = kt.thread; } pthread_mutex_unlock(&kmu); return ok; }
// ERESOURCE: 10 số người đọc, hoặc âm là số lần người ghi đã vào; 18 người ghi; 20 số người ghi đang chờ
F(ExInitializeResourceLite) { memset(P(void, 0), 0, 0x68); return 0; }
F(ExDeleteResourceLite) { return 0; }
F(ExAcquireResourceExclusiveLite) { u8 *r = P(u8, 0); bool wait = U32(1) & 0xff, ok; pthread_mutex_lock(&kmu); while (!(ok = !M(i32, r, 0x10) || (M(i32, r, 0x10) < 0 && M(u8 *, r, 0x18) == kt.thread)) && wait) { M(i32, r, 0x20)++; ksleep(-1); M(i32, r, 0x20)--; } if (ok) { M(i32, r, 0x10)--; M(u8 *, r, 0x18) = kt.thread; } pthread_mutex_unlock(&kmu); return ok; }
F(ExAcquireResourceSharedLite) {
    u8 *r = P(u8, 0); bool wait = U32(1) & 0xff, ok; pthread_mutex_lock(&kmu);
    for (;;) { i32 n = M(i32, r, 0x10); bool mine = n < 0 && M(u8 *, r, 0x18) == kt.thread; ok = mine || (n >= 0 && (!n || !M(i32, r, 0x20))); if (ok) { M(i32, r, 0x10) += mine ? -1 : 1; break; } if (!wait) break; ksleep(now_ns() + 50000000); if (M(i32, r, 0x10) > 0) { M(i32, r, 0x10)++; ok = true; break; } } // đang có người ghi chờ: nhường một lượt rồi vào, để đọc lồng nhau không khóa chết
    pthread_mutex_unlock(&kmu); return ok;
}
F(ExReleaseResourceLite) { u8 *r = P(u8, 0); pthread_mutex_lock(&kmu); i32 *n = &M(i32, r, 0x10); if (*n > 0) --*n; else if (*n < 0) ++*n; else { pthread_mutex_unlock(&kmu); bugcheck(0xE3, (u64)r, (u64)kt.thread, 0, 0); } if (!*n) M(u64, r, 0x18) = 0; kwake(); pthread_mutex_unlock(&kmu); return 0; }
F(ExIsResourceAcquiredExclusiveLite) { u8 *r = P(u8, 0); return M(i32, r, 0x10) < 0 && M(u8 *, r, 0x18) == kt.thread; }
F(ExIsResourceAcquiredSharedLite) { i32 n = M(i32, arg(c, 0), 0x10); return n > 0 ? (u64)n : f_ExIsResourceAcquiredExclusiveLite(c) ? (u64)-n : 0; }
F(ExEnterCriticalRegionAndAcquireResourceExclusive) { c->r[RDX] = 1; f_ExAcquireResourceExclusiveLite(c); return 0; }
F(ExEnterCriticalRegionAndAcquireResourceShared) { c->r[RDX] = 1; f_ExAcquireResourceSharedLite(c); return 0; }
F(ExInitializeRundownProtection) { *P(u64, 0) = 0; return 0; }
F(ExAcquireRundownProtection) { u64 *r = P(u64, 0); pthread_mutex_lock(&kmu); bool ok = !(*r & 1); if (ok) *r += 2; pthread_mutex_unlock(&kmu); return ok; }
F(ExReleaseRundownProtection) { pthread_mutex_lock(&kmu); *P(u64, 0) -= 2; kwake(); pthread_mutex_unlock(&kmu); return 0; }
F(ExWaitForRundownProtectionRelease) { u64 *r = P(u64, 0); pthread_mutex_lock(&kmu); *r |= 1; while (*r != 1) ksleep(-1); pthread_mutex_unlock(&kmu); return 0; }

// ======== giờ, CPU ========

F(KeQuerySystemTime) { *P(i64, 0) = filetime(); return 0; }
F(KeQuerySystemTimePrecise) { *P(i64, 0) = filetime(); return 0; }
F(KeQueryInterruptTime) { return (u64)now_ns() / 100; }
F(KeQueryInterruptTimePrecise) { u64 t = (u64)now_ns() / 100; if (P(u64, 0)) *P(u64, 0) = t; return t; }
F(KeQueryTickCount) { *P(i64, 0) = now_ns() / 15625000; return 0; }
F(KeQueryTimeIncrement) { return 156250; }
F(KeQueryPerformanceCounter) { if (P(u64, 0)) *P(u64, 0) = 10000000; return (u64)now_ns() / 100; }
static u32 cpus(void) { long n = sysconf(_SC_NPROCESSORS_ONLN); return n < 1 ? 1 : n > 64 ? 64 : (u32)n; }
F(KeQueryActiveProcessorCount) { u32 n = cpus(); if (P(u64, 0)) *P(u64, 0) = n == 64 ? ~0ull : (1ull << n) - 1; return n; }
// The driver host exposes one group, with a dense numbering of at most 64 CPUs.
F(KeQueryActiveProcessorCountEx) { u16 g = (u16)U32(0); return g == 0 || g == 0xffff ? cpus() : 0; }
F(KeQueryMaximumProcessorCount) { return cpus(); }
F(KeGetProcessorNumberFromIndex) {
    u32 index = U32(0);
    if (!P(u32, 1) || index >= cpus()) return 0xc000000du;
    *P(u32, 1) = index << 16;
    return 0;
}
F(KeGetProcessorIndexFromNumber) {
    const u8 *p = P(u8, 0);
    if (!p || p[0] || p[1] || p[2] >= cpus()) return 0xffffffffu;
    return p[2];
}
F(KeQueryActiveProcessors) { u32 n = cpus(); return n == 64 ? ~0ull : (1ull << n) - 1; }
F(KeQueryActiveGroupCount) { return 1; }
F(KeGetCurrentProcessorNumberEx) {
    int n = sched_getcpu();
    u32 index = n < 0 ? 0 : (u32)n % cpus();
    if (P(u32, 0)) *P(u32, 0) = index << 16;
    return index;
}
F(KeBugCheckEx) { bugcheck(U32(0), arg(c, 1), arg(c, 2), arg(c, 3), arg(c, 4)); }
F(KeBugCheck) { bugcheck(U32(0), 0, 0, 0, 0); }
F(ExSystemTimeToLocalTime) { return api("ntdll", "RtlSystemTimeToLocalTime", 2, arg(c, 0), arg(c, 1)); }
F(ExLocalTimeToSystemTime) { return api("ntdll", "RtlLocalTimeToSystemTime", 2, arg(c, 0), arg(c, 1)); }
F(ExUuidCreate) { return api("rpcrt4", "UuidCreate", 1, arg(c, 0)) ? 0xC000022D : 0; }
F(ExRaiseStatus) { seh_raise(c, U32(0), 1, 0, NULL); }
F(ExRaiseAccessViolation) { seh_raise(c, 0xC0000005, 1, 0, NULL); }
F(ExRaiseDatatypeMisalignment) { seh_raise(c, 0x80000002, 1, 0, NULL); }
F(DbgPrintEx) {
    u64 *a = arg_list(c, 0); char b[1024]; int skip = a[0] < 0x10000 ? 2 : 0; // DbgPrintEx (loại, mức, khuôn, ...); DbgPrint (khuôn, ...)
    api("crt", "_vsnprintf", 4, (u64)b, (u64)sizeof b - 1, a[skip], (u64)(a + skip + 1)); b[sizeof b - 1] = 0; size_t n = strlen(b); while (n && (b[n - 1] == '\n' || b[n - 1] == '\r')) b[--n] = 0; klog("%s", b); return 0;
}

// ======== bộ nhớ ========

F(ExAllocatePoolWithTag) { return (u64)pool(arg(c, 1)); }
F(ExAllocatePoolWithQuotaTag) { void *p = pool(arg(c, 1)); if (!p && !(U32(0) & 8)) seh_raise(c, ST_NOMEM, 1, 0, NULL); return (u64)p; }
F(ExFreePool) { if (arg(c, 0) && !proc_free(P(void, 0))) bugcheck(0xC2, 7, 0, 0, arg(c, 0)); return 0; } // BAD_POOL_CALLER
// Lookaside list: các hàm lấy và trả nằm sẵn trong mã driver, chúng gọi Allocate (30) và Free (38) khi SLIST rỗng hoặc đầy
F(ExInitializeNPagedLookasideList) { // (danh sách, Allocate, Free, cờ, cỡ, nhãn, sâu)
    u8 *l = P(u8, 0); memset(l, 0, 0x80); M(u16, l, 0x10) = 4; M(u16, l, 0x12) = 256; M(u32, l, 0x28) = U32(5); M(u32, l, 0x2c) = (u32)arg(c, 4);
    M(u64, l, 0x30) = arg(c, 1) ? arg(c, 1) : routine("ntoskrnl.exe", "ExAllocatePoolWithTag", 0); M(u64, l, 0x38) = arg(c, 2) ? arg(c, 2) : routine("ntoskrnl.exe", "ExFreePool", 0); return 0;
}
F(ExDeleteNPagedLookasideList) { u8 *l = P(u8, 0); u64 e; while ((e = api("kernel32", "InterlockedPopEntrySList", 1, (u64)l))) call(M(u64, l, 0x38), e); return 0; }
F(MmIsAddressValid) { return arg(c, 0) >> 47 ? 0 : !msync((void *)(arg(c, 0) & ~4095ull & -(u64)sysconf(_SC_PAGESIZE)), 1, MS_ASYNC); }
F(ProbeForRead) { u64 a = arg(c, 0), n = arg(c, 1); if (n && a & (U32(2) - 1)) seh_raise(c, 0x80000002, 1, 0, NULL); if (n && (a + n < a || a + n > 0x7FFFFFFF0000ull)) seh_raise(c, 0xC0000005, 1, 2, (u64[]){ 0, a }); return 0; }
F(IoAllocateMdl) { // (địa chỉ, cỡ, phụ, hạn mức, irp)
    u64 va = arg(c, 0), pages = ((va & 0xfff) + U32(1) + 0xfff) >> 12; u8 *m = pool(MDL_SIZE + pages * 8), *irp = P(u8, 4); if (!m) return 0;
    M(u16, m, 8) = (u16)(MDL_SIZE + pages * 8); M(u64, m, MDL_START) = va & ~0xfffull; M(u32, m, MDL_COUNT) = U32(1); M(u32, m, MDL_OFFSET) = va & 0xfff;
    if (irp) { if (U32(2) & 0xff) { u8 *l = M(u8 *, irp, IRP_MDL); while (l && M(u8 *, l, 0)) l = M(u8 *, l, 0); if (l) M(u8 *, l, 0) = m; else M(u8 *, irp, IRP_MDL) = m; } else M(u8 *, irp, IRP_MDL) = m; }
    return (u64)m;
}
F(IoFreeMdl) { pool_free(P(void, 0)); return 0; }
static u64 mdl_at(u8 *m) { return M(u64, m, MDL_START) + M(u32, m, MDL_OFFSET); }
F(MmBuildMdlForNonPagedPool) { u8 *m = P(u8, 0); M(u64, m, MDL_VA) = mdl_at(m); M(u16, m, MDL_FLAGS) |= 4; return 0; }
F(MmProbeAndLockPages) { u8 *m = P(u8, 0); u64 a = mdl_at(m); u32 n = M(u32, m, MDL_COUNT); u64 page = (u64)sysconf(_SC_PAGESIZE); if (n && msync((void *)(a & -page), n + (a & (page - 1)), MS_ASYNC)) seh_raise(c, 0xC0000005, 1, 2, (u64[]){ 0, a }); M(u16, m, MDL_FLAGS) |= 2; return 0; }
F(MmUnlockPages) { M(u16, arg(c, 0), MDL_FLAGS) &= (u16)~3; return 0; }
F(MmMapLockedPagesSpecifyCache) { u8 *m = P(u8, 0); if (U32(1) & 0xff) { klog("đưa vùng nhớ của driver vào chương trình: chưa hỗ trợ"); return 0; } M(u16, m, MDL_FLAGS) |= 1; return M(u64, m, MDL_VA) = mdl_at(m); } // chế độ người dùng: hai tiến trình khác nhau
F(MmUnmapLockedPages) { M(u16, arg(c, 1), MDL_FLAGS) &= (u16)~1; return 0; }
F(IoBuildPartialMdl) { u8 *s = P(u8, 0), *t = P(u8, 1); u64 va = arg(c, 2), off = va - mdl_at(s); u32 n = U32(3) ? U32(3) : (u32)(M(u32, s, MDL_COUNT) - off); M(u64, t, MDL_START) = va & ~0xfffull; M(u32, t, MDL_OFFSET) = va & 0xfff; M(u32, t, MDL_COUNT) = n; M(u16, t, MDL_FLAGS) = (M(u16, s, MDL_FLAGS) & 7) | 0x10; if (M(u64, s, MDL_VA)) M(u64, t, MDL_VA) = M(u64, s, MDL_VA) + off; return 0; }
static u64 hardware(const char *what) { klog("%s: driver đụng phần cứng, engine không làm thay", what); return 0; }
F(MmMapIoSpace) { return hardware("MmMapIoSpace"); } F(MmMapIoSpaceEx) { return hardware("MmMapIoSpaceEx"); }
F(MmGetPhysicalAddress) { return hardware("MmGetPhysicalAddress"); }
F(IoConnectInterrupt) { hardware("IoConnectInterrupt"); return 0xC00000BB; } F(IoConnectInterruptEx) { hardware("IoConnectInterruptEx"); return 0xC00000BB; }
F(SameAddress) { return arg(c, 0); }
F(MmQuerySystemSize) { return 2; }

// ======== danh sách ========

F(ExInterlockedInsertHeadList) { u64 *h = P(u64, 0), *e = P(u64, 1); spin(P(u64, 2)); u64 old = h[0]; e[0] = old; e[1] = (u64)h; *(u64 *)(old + 8) = (u64)e; h[0] = (u64)e; unspin(P(u64, 2)); return old == (u64)h ? 0 : old; }
F(ExInterlockedInsertTailList) { u64 *h = P(u64, 0), *e = P(u64, 1); spin(P(u64, 2)); u64 old = h[1]; e[0] = (u64)h; e[1] = old; *(u64 *)old = (u64)e; h[1] = (u64)e; unspin(P(u64, 2)); return old == (u64)h ? 0 : old; }
F(ExInterlockedRemoveHeadList) { u64 *h = P(u64, 0); spin(P(u64, 1)); u64 e = h[0]; if (e == (u64)h) e = 0; else { u64 n = *(u64 *)e; h[0] = n; *(u64 *)(n + 8) = (u64)h; } unspin(P(u64, 1)); return e; }
F(ExInterlockedPushEntryList) { u64 *h = P(u64, 0); spin(P(u64, 2)); u64 old = h[0]; *P(u64, 1) = old; h[0] = arg(c, 1); unspin(P(u64, 2)); return old; }
F(ExInterlockedPopEntryList) { u64 *h = P(u64, 0); spin(P(u64, 1)); u64 e = h[0]; if (e) h[0] = *(u64 *)e; unspin(P(u64, 1)); return e; }

// ======== đối tượng theo handle ========

static u64 types[8]; static u64 type_at[8]; // POBJECT_TYPE: driver chỉ so và chuyển lại con trỏ
enum { TY_EVENT, TY_SEM, TY_THREAD, TY_PROCESS, TY_FILE, TY_KEY, TY_MUTANT, TY_TIMER };
__attribute__((constructor)) static void types_init(void) { for (int i = 0; i < 8; i++) type_at[i] = (u64)&types[i]; }
F(ObReferenceObjectByHandle) { // (handle, quyền, loại, chế độ, *đối tượng, thông tin)
    static const int kind[] = { [TY_EVENT] = OBJ_EVENT, [TY_SEM] = OBJ_SEMAPHORE, [TY_THREAD] = OBJ_THREAD, [TY_PROCESS] = OBJ_PROCESS, [TY_FILE] = OBJ_FILE, [TY_KEY] = OBJ_KEY, [TY_MUTANT] = OBJ_MUTEX, [TY_TIMER] = OBJ_TIMER };
    u64 h = arg(c, 0), ty = arg(c, 2), *out = P(u64, 4); *out = 0;
    if (h == ~0ull) { *out = (u64)process(kt.pid); return 0; }
    if (h == ~0ull - 1) { *out = (u64)kt.thread; return 0; }
    if (U32(3) & 0xff && kt.conn) { // handle của chương trình gọi
        if (ty && ty != type_at[TY_EVENT]) { klog("handle của chương trình: chỉ hỗ trợ event"); return 0xC0000024u; }
        return remote_event(h, out);
    }
    Obj *o = handle_get(h, OBJ_ANY); if (!o) return 0xC0000008u;
    if (ty && ty >= type_at[0] && ty <= type_at[7] && kind[(ty - type_at[0]) / 8] != o->type) { obj_put(o); return 0xC0000024u; }
    if (o->type == OBJ_FILE || o->type == OBJ_KEY) { obj_put(o); klog("ObReferenceObjectByHandle trên tệp hoặc khóa registry: chưa hỗ trợ"); return 0xC0000024u; }
    Wrap *w = pool(sizeof *w); if (!w) { obj_put(o); return ST_NOMEM; } w->type = T_OBJ; w->o = o; w->refs = 1; *out = (u64)w; return 0;
}
F(ObfReferenceObject) { Wrap *w = P(Wrap, 0); if (w->type == T_OBJ) w->refs++; return 0; }
F(ObReferenceObjectByPointer) { f_ObfReferenceObject(c); return 0; }
F(ObfDereferenceObject) { Wrap *w = P(Wrap, 0); if (w->type == T_REMOTE) remote_signal((u64)w, DRV_DROP); else if (w->type == T_OBJ && atomic_fetch_sub(&w->refs, 1) == 1) { obj_put(w->o); pool_free(w); } return 0; }

// ======== registry kiểu RTL ========

static u32 reg_open(u32 rel, u64 path, u64 *h, bool make) { // RTL_REGISTRY_*
    static const char *const root[] = { "", "\\Registry\\Machine\\System\\CurrentControlSet\\Services\\", "\\Registry\\Machine\\System\\CurrentControlSet\\Control\\", "\\Registry\\Machine\\Software\\Microsoft\\Windows NT\\CurrentVersion\\", "\\Registry\\Machine\\Hardware\\DeviceMap\\", "\\Registry\\User\\.Default\\" };
    if (rel & 0x40000000) { *h = path; return 0; }
    rel &= 0xff; if (rel > 5) return 0xC000000Du;
    char t[1200], p[1024] = ""; if (path) w2a((u16 *)path, -1, p, sizeof p); snprintf(t, sizeof t, "%s%s", root[rel], p);
    size_t n = strlen(t); if (n && t[n - 1] == '\\') t[--n] = 0; u16 w[1200]; size_t k = a2w(t, -1, w, 1200); Ustr u = { (u16)(k * 2), (u16)(k * 2 + 2), 0, (u64)w };
    u64 oa[6] = { 48, 0, (u64)&u, 0x40, 0, 0 }; u32 how = 0; return (u32)(make ? api("ntdll", "NtCreateKey", 7, (u64)h, 0xF003Full, (u64)oa, 0ull, 0ull, 0ull, (u64)&how) : api("ntdll", "NtOpenKey", 3, (u64)h, 0xF003Full, (u64)oa));
}
static void reg_done(u32 rel, u64 h) { if (!(rel & 0x40000000)) handle_close(h); }
F(RtlWriteRegistryValue) { u64 h; u32 e = reg_open(U32(0), arg(c, 1), &h, true); if (e) return e; Ustr n = { 0 }; if (P(u16, 2)) n = (Ustr){ (u16)(wlen(P(u16, 2)) * 2), (u16)(wlen(P(u16, 2)) * 2 + 2), 0, arg(c, 2) }; e = (u32)api("ntdll", "NtSetValueKey", 6, h, (u64)&n, 0ull, (u64)U32(3), arg(c, 4), (u64)(u32)arg(c, 5)); reg_done(U32(0), h); return e; }
F(RtlDeleteRegistryValue) { u64 h; u32 e = reg_open(U32(0), arg(c, 1), &h, false); if (e) return e; Ustr n = { (u16)(wlen(P(u16, 2)) * 2), (u16)(wlen(P(u16, 2)) * 2 + 2), 0, arg(c, 2) }; e = (u32)api("ntdll", "NtDeleteValueKey", 2, h, (u64)&n); reg_done(U32(0), h); return e; }
F(RtlCreateRegistryKey) { u64 h; u32 e = reg_open(U32(0), arg(c, 1), &h, true); if (!e) reg_done(U32(0), h); return e; }
F(RtlCheckRegistryKey) { u64 h; u32 e = reg_open(U32(0), arg(c, 1), &h, false); if (!e) reg_done(U32(0), h); return e; }
F(IoOpenDeviceRegistryKey) { return 0xC0000010u; } // chỉ có với thiết bị PnP

static u64 v_probe = 0x7FFFFFFF0000ull, v_high = 0x7FFFFFFEFFFFull, v_system = 0xFFFF080000000000ull; static u8 v_cpus = 1; static u32 v_build = WIN_BUILD;
__attribute__((constructor)) static void cpus_init(void) { v_cpus = (u8)cpus(); }
#define AS(n, f) { "ntoskrnl", #n, f_##f, NULL },
#define V(n, p) { "ntoskrnl", #n, NULL, p },
const Api kernel_ke[] = {
    D(KeGetCurrentIrql) D(KfRaiseIrql) D(KeRaiseIrql) D(KeRaiseIrqlToDpcLevel) D(KeLowerIrql) AS(KfLowerIrql, KeLowerIrql) D(KeInitializeSpinLock) D(KeAcquireSpinLockRaiseToDpc) AS(KfAcquireSpinLock, KeAcquireSpinLockRaiseToDpc) D(KeAcquireSpinLock) D(KeReleaseSpinLock) AS(KfReleaseSpinLock, KeReleaseSpinLock)
    D(KeAcquireSpinLockAtDpcLevel) AS(KefAcquireSpinLockAtDpcLevel, KeAcquireSpinLockAtDpcLevel) D(KeReleaseSpinLockFromDpcLevel) AS(KefReleaseSpinLockFromDpcLevel, KeReleaseSpinLockFromDpcLevel) D(KeTryToAcquireSpinLockAtDpcLevel) D(KeTestSpinLock)
    D(KeAcquireInStackQueuedSpinLock) D(KeReleaseInStackQueuedSpinLock) D(KeAcquireInStackQueuedSpinLockAtDpcLevel) D(KeReleaseInStackQueuedSpinLockFromDpcLevel)
    D(KeGetCurrentThread) AS(PsGetCurrentThread, KeGetCurrentThread) D(PsGetCurrentProcess) AS(IoGetCurrentProcess, PsGetCurrentProcess) D(PsGetCurrentProcessId) D(PsGetCurrentThreadId) D(PsGetProcessId) AS(PsGetThreadId, PsGetProcessId) D(IoGetRequestorProcess) D(ExGetPreviousMode) D(PsGetVersion)
    D(PsCreateSystemThread) D(PsTerminateSystemThread) D(KeSetPriorityThread) AS(KeSetBasePriorityThread, KernelNothing) D(KeQueryPriorityThread) D(IoAllocateWorkItem) D(IoFreeWorkItem) D(IoQueueWorkItem) D(IoQueueWorkItemEx) D(ExQueueWorkItem)
    D(KeInitializeEvent) D(KeSetEvent) D(KeResetEvent) AS(KeClearEvent, KeResetEvent) D(KeReadStateEvent) AS(KeReadStateMutex, KeReadStateEvent) AS(KeReadStateSemaphore, KeReadStateEvent) AS(KeReadStateTimer, KeReadStateEvent) D(KeWaitForSingleObject) AS(KeWaitForMutexObject, KeWaitForSingleObject) D(KeWaitForMultipleObjects)
    D(KeInitializeMutex) D(KeReleaseMutex) D(KeInitializeSemaphore) D(KeReleaseSemaphore) D(KeDelayExecutionThread) D(KeStallExecutionProcessor) D(KeFlushQueuedDpcs) D(KeInitializeDpc) AS(KeInitializeThreadedDpc, KeInitializeDpc) D(KeInsertQueueDpc) D(KeRemoveQueueDpc) AS(KeSetImportanceDpc, KernelNothing) AS(KeSetTargetProcessorDpc, KernelNothing) AS(KeSetTargetProcessorDpcEx, KernelNothing)
    D(KeInitializeTimer) D(KeInitializeTimerEx) D(KeSetTimer) D(KeSetTimerEx) D(KeCancelTimer)
    D(ExAcquireFastMutex) D(ExReleaseFastMutex) D(ExTryToAcquireFastMutex) AS(ExAcquireFastMutexUnsafe, KeAcquireGuardedMutex) AS(ExReleaseFastMutexUnsafe, KeReleaseGuardedMutex) D(KeInitializeGuardedMutex) D(KeAcquireGuardedMutex) D(KeReleaseGuardedMutex) D(KeTryToAcquireGuardedMutex) AS(KeAcquireGuardedMutexUnsafe, KeAcquireGuardedMutex) AS(KeReleaseGuardedMutexUnsafe, KeReleaseGuardedMutex)
    AS(KeEnterCriticalRegion, KernelNothing) AS(KeLeaveCriticalRegion, KernelNothing) AS(KeEnterGuardedRegion, KernelNothing) AS(KeLeaveGuardedRegion, KernelNothing) AS(KeAreApcsDisabled, KernelNothing) AS(KeAreAllApcsDisabled, KernelNothing)
    D(ExInitializeResourceLite) D(ExDeleteResourceLite) D(ExAcquireResourceExclusiveLite) D(ExAcquireResourceSharedLite) AS(ExAcquireSharedStarveExclusive, ExAcquireResourceSharedLite) D(ExReleaseResourceLite) D(ExIsResourceAcquiredExclusiveLite) D(ExIsResourceAcquiredSharedLite) D(ExEnterCriticalRegionAndAcquireResourceExclusive) D(ExEnterCriticalRegionAndAcquireResourceShared) AS(ExReleaseResourceAndLeaveCriticalRegion, ExReleaseResourceLite)
    D(ExInitializeRundownProtection) AS(ExReInitializeRundownProtection, ExInitializeRundownProtection) D(ExAcquireRundownProtection) D(ExReleaseRundownProtection) D(ExWaitForRundownProtectionRelease) AS(ExRundownCompleted, KernelNothing)
    D(KeQuerySystemTime) D(KeQuerySystemTimePrecise) D(KeQueryInterruptTime) AS(KeQueryUnbiasedInterruptTime, KeQueryInterruptTime) D(KeQueryInterruptTimePrecise) D(KeQueryTickCount) D(KeQueryTimeIncrement) D(KeQueryPerformanceCounter)
    D(KeQueryActiveProcessorCount) D(KeQueryActiveProcessorCountEx) D(KeQueryMaximumProcessorCount) AS(KeQueryMaximumProcessorCountEx, KeQueryActiveProcessorCountEx) D(KeQueryActiveProcessors) D(KeQueryActiveGroupCount) AS(KeQueryMaximumGroupCount, KeQueryActiveGroupCount) D(KeGetCurrentProcessorNumberEx)
    D(KeGetProcessorNumberFromIndex) D(KeGetProcessorIndexFromNumber)
    D(KeBugCheckEx) D(KeBugCheck) D(ExSystemTimeToLocalTime) D(ExLocalTimeToSystemTime) D(ExUuidCreate) D(ExRaiseStatus) D(ExRaiseAccessViolation) D(ExRaiseDatatypeMisalignment) D(DbgPrintEx) AS(DbgPrint, DbgPrintEx)
    D(ExAllocatePoolWithTag) AS(ExAllocatePool, ExAllocatePoolWithTag) AS(ExAllocatePoolWithTagPriority, ExAllocatePoolWithTag) AS(ExAllocatePool2, ExAllocatePoolWithTag) AS(ExAllocatePool3, ExAllocatePoolWithTag) D(ExAllocatePoolWithQuotaTag) D(ExFreePool) AS(ExFreePoolWithTag, ExFreePool) AS(ExFreePool2, ExFreePool)
    D(ExInitializeNPagedLookasideList) AS(ExInitializePagedLookasideList, ExInitializeNPagedLookasideList) D(ExDeleteNPagedLookasideList) AS(ExDeletePagedLookasideList, ExDeleteNPagedLookasideList)
    D(MmIsAddressValid) D(ProbeForRead) AS(ProbeForWrite, ProbeForRead) D(IoAllocateMdl) D(IoFreeMdl) D(IoBuildPartialMdl) D(MmBuildMdlForNonPagedPool) D(MmProbeAndLockPages) D(MmUnlockPages) D(MmMapLockedPagesSpecifyCache) AS(MmMapLockedPages, MmMapLockedPagesSpecifyCache) D(MmUnmapLockedPages)
    D(MmMapIoSpace) D(MmMapIoSpaceEx) D(MmGetPhysicalAddress) D(IoConnectInterrupt) D(IoConnectInterruptEx) AS(MmLockPagableDataSection, SameAddress) AS(MmLockPagableSectionByHandle, KernelNothing) AS(MmUnlockPagableImageSection, KernelNothing) AS(MmPageEntireDriver, SameAddress) AS(MmResetDriverPaging, KernelNothing) AS(MmIsDriverVerifying, KernelNothing) D(MmQuerySystemSize)
    D(ExInterlockedInsertHeadList) D(ExInterlockedInsertTailList) D(ExInterlockedRemoveHeadList) D(ExInterlockedPushEntryList) D(ExInterlockedPopEntryList)
    D(ObReferenceObjectByHandle) D(ObfReferenceObject) D(ObReferenceObjectByPointer) D(ObfDereferenceObject) AS(ObDereferenceObject, ObfDereferenceObject) AS(ObDereferenceObjectDeferDelete, ObfDereferenceObject)
    D(RtlWriteRegistryValue) D(RtlDeleteRegistryValue) D(RtlCreateRegistryKey) D(RtlCheckRegistryKey) D(IoOpenDeviceRegistryKey)
    V(ExEventObjectType, &type_at[TY_EVENT]) V(ExSemaphoreObjectType, &type_at[TY_SEM]) V(PsThreadType, &type_at[TY_THREAD]) V(PsProcessType, &type_at[TY_PROCESS]) V(IoFileObjectType, &type_at[TY_FILE]) V(CmKeyObjectType, &type_at[TY_KEY])
    V(MmUserProbeAddress, &v_probe) V(MmHighestUserAddress, &v_high) V(MmSystemRangeStart, &v_system) V(KeNumberProcessors, &v_cpus) V(NtBuildNumber, &v_build)
    { NULL, NULL, NULL, NULL }
};
