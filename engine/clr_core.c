// Lõi của bộ chạy .NET: khởi động, chuỗi, mảng, khoá, luồng, và các InternalCall cơ bản của mscorlib.
#define _GNU_SOURCE
#include "clr.h"
#include <math.h>
#include <strings.h>
#include <time.h>
#include <unistd.h>
static bool tp_quiet(Object *e) { return !strcmp(e->cls->name, "ThreadAbortException") || !strcmp(e->cls->name, "AppDomainUnloadedException"); } // luồng của thread pool bỏ qua hai ngoại lệ này

// ---- chuỗi, mảng ----
String *str_alloc(ClrThread *t, i32 n) {
    if (n < 0 || n > 0x3fffffdf) clr_throw_new(t, "System", "OutOfMemoryException", "Insufficient memory to continue the execution of the program.");
    const u64 size = STR_CHARS + 2 * ((u64)n + 1);
    String *s = (String *)(size <= 32768 ? gc_alloc(t, K.string, size, gc_sizeclass(size)) : gc_alloc_slow(t, K.string, size));
    s->len = n; return s;
}
String *str_u16(ClrThread *t, const u16 *p, i32 n) { String *s = str_alloc(t, n); memcpy(s->ch, p, 2 * (size_t)n); return s; }
String *str_utf8n(ClrThread *t, const char *p, i64 n) {
    if (n < 0) n = (i64)strlen(p);
    u16 small[256], *b = small; const size_t need = a2w(p, n, NULL, 0); if (need + 1 > 256) b = malloc(2 * (need + 1));
    a2w(p, n, b, need + 1); String *s = str_u16(t, b, (i32)need); if (b != small) free(b); return s;
}
String *str_utf8(ClrThread *t, const char *p) { return p ? str_utf8n(t, p, -1) : NULL; }
char *str_c(String *s) { if (!s) return NULL; const size_t n = w2a(s->ch, s->len, NULL, 0); char *b = malloc(n + 1); w2a(s->ch, s->len, b, n + 1); b[n] = 0; return b; }
pthread_mutex_t str_lock = PTHREAD_MUTEX_INITIALIZER;
static String **itab; static u32 icap, icount;
void str_roots(void (*f)(Object *)); void str_roots(void (*f)(Object *)) { for (u32 i = 0; i < icap; i++) if (itab[i]) f(&itab[i]->o); }
static u32 shash(const String *s) { u32 h = 17; for (i32 i = 0; i < s->len; i++) h = h * 31 + s->ch[i]; return h ^ h >> 13; }
String *str_intern(ClrThread *t, String *s, bool add) {
    (void)t; const u32 h = shash(s); String *r = NULL;
    pthread_mutex_lock(&str_lock);
    if (icount * 2 >= icap) { const u32 n = icap ? icap * 2 : 8192; String **v = perm(n * sizeof *v); for (u32 i = 0; i < icap; i++) if (itab[i]) { u32 k = shash(itab[i]) & (n - 1); while (v[k]) k = (k + 1) & (n - 1); v[k] = itab[i]; } itab = v; icap = n; }
    u32 k = h & (icap - 1);
    for (; itab[k]; k = (k + 1) & (icap - 1)) if (itab[k]->len == s->len && !memcmp(itab[k]->ch, s->ch, 2 * (size_t)s->len)) { r = itab[k]; break; }
    if (!r && add) { itab[k] = r = s; icount++; }
    pthread_mutex_unlock(&str_lock);
    return r;
}
extern void cls_ready(Class *c);
Array *arr_new(ClrThread *t, Class *c, i64 n) {
    if (n < 0 || n > 0x7fffffff) clr_throw_new(t, "System", "OverflowException", NULL);
    if (unlikely(!__atomic_load_n(&c->alloc_info, __ATOMIC_ACQUIRE))) { cls_ready(c); if (clr_pending_type_error()) clr_throw_type_error(t); }
    const u64 size = ARR_DATA + (u64)n * c->elem->vsize;
    Array *a = (Array *)(size <= 32768 ? gc_alloc(t, c, size, gc_sizeclass(size)) : gc_alloc_slow(t, c, size));
    a->len = (i32)n; return a;
}
Array *arr_new_md(ClrThread *t, Class *c, const i32 *len, const i32 *lo) {
    if (!__atomic_load_n(&c->alloc_info, __ATOMIC_ACQUIRE)) cls_ready(c);
    u64 n = 1; const int rk = c->rank; for (int i = 0; i < rk; i++) { if (len[i] < 0) clr_throw_new(t, "System", "OverflowException", NULL); n *= (u64)len[i]; if (n > 0x7fffffff) clr_throw_new(t, "System", "OutOfMemoryException", "Array dimensions exceeded supported range."); }
    const u64 data = (ARR_DATA + n * c->elem->vsize + 7) & ~7ull, size = data + 8 * (u64)rk;
    Array *a = (Array *)(size <= 32768 ? gc_alloc(t, c, size, gc_sizeclass(size)) : gc_alloc_slow(t, c, size));
    i32 *b = (i32 *)((u8 *)a + data); for (int i = 0; i < rk; i++) { b[i] = len[i]; b[rk + i] = lo ? lo[i] : 0; }
    a->bounds = b; a->len = (i32)n; return a;
}
i32 obj_hash(Object *o) {
    if (!o) return 0;
    if (!o->hash) { static __thread u32 r; if (!r) r = (u32)(u64)&r ^ (u32)time(NULL) * 2654435761u; r ^= r << 13; r ^= r >> 17; r ^= r << 5; u32 h = r & 0x3ffffff, z = 0; if (!h) h = 1; __atomic_compare_exchange_n(&o->hash, &z, h, false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST); }
    return (i32)o->hash;
}
Object *type_object(ClrThread *t, Class *c) {
    { Object *const o = __atomic_load_n(&c->type_obj, __ATOMIC_ACQUIRE); if (o) return o; }
    Object *o = obj_new(t, K.rtype); FLD(o, K.t_impl, Class *) = c;
    LOCKED(); if (!c->type_obj) { gc_root(&c->type_obj); __atomic_store_n(&c->type_obj, o, __ATOMIC_RELEASE); } UNLOCK();
    return c->type_obj;
}
_Noreturn void clr_unsupported(const char *fmt, ...) {
    va_list v; fflush(stdout); fprintf(stderr, "vigil-clr: chưa hỗ trợ "); va_start(v, fmt); vfprintf(stderr, fmt, v); va_end(v); fputc('\n', stderr);
    ClrThread *t = clr_self; static int soft = -1; if (soft < 0) soft = getenv("VIGIL_CLR_SOFT") != NULL; // chỉ để chạy trọn các bộ thử: ném NotSupportedException thay vì dừng
    if (soft && t && t->fr && clr_lock.__data.__owner != (int)gettid()) clr_throw_new(t, "System", "NotSupportedException", "vigil-clr: chưa hỗ trợ");
    if (clr_trace && t) for (Frame *f = t->fr; f && f > t->frames; f--) if (f->m && f->m->cls) { char b[400]; fprintf(stderr, "   tại %s.%s\n", cls_fullname(f->m->cls, b, sizeof b, 2), f->m->name); }
    process_exit(0x80131700u);
}

// ---- khoá: 16 bit thấp là số luồng giữ, 15 bit kế là số lần giữ thêm, bit 31 là có người chờ ----
typedef struct { pthread_mutex_t m; pthread_cond_t c; ClrThread *waiters; } Bucket;
static Bucket buckets[256]; enum { LK_REC = 0x10000 }; static const u32 LK_WAIT = 0x80000000u;
static Bucket *bucket(Object *o) { return &buckets[((u64)o >> 5 ^ (u64)o >> 13) & 255]; }
static void deadline(struct timespec *s, i32 ms) { clock_gettime(CLOCK_MONOTONIC, s); s->tv_sec += ms / 1000; s->tv_nsec += (ms % 1000) * 1000000l; if (s->tv_nsec >= 1000000000) { s->tv_nsec -= 1000000000; s->tv_sec++; } }
static _Noreturn void abort_now(ClrThread *t);
static _Noreturn void interrupted(ClrThread *t) { if (atomic_load(&t->pend) & 1) abort_now(t); atomic_store(&t->interrupted, false); clr_throw_new(t, "System.Threading", "ThreadInterruptedException", NULL); }
static bool in_guarded(ClrThread *t) { // đang ở trong catch, finally hay cctor: hoãn Abort
    for (Frame *f = t->fr; f > t->frames; f--) { const Method *m = f->m; if (!m->cls || !m->ins || !f->ip) continue; const u32 at = (u32)(f->ip - m->ins); if (at >= m->nins) continue;
        for (u32 i = 0; i < m->ncl; i++) if (at >= m->cl[i].handler && at < m->cl[i].hend) return true;
        if (!strcmp(m->name, ".cctor")) return true; }
    return false;
}
static bool wake(ClrThread *t) { return atomic_load(&t->interrupted) || ((atomic_load(&t->pend) & 1) && !in_guarded(t)); }
static __attribute__((noinline)) bool mon_slow(ClrThread *t, Object *o, i32 ms) {
    u32 w = atomic_load(&o->lock);
    if ((w & 0xffff) == t->tid) { atomic_fetch_add(&o->lock, LK_REC); return true; }
    for (int i = 0; i < 200; i++) { w = atomic_load_explicit(&o->lock, memory_order_relaxed); if (!(w & 0xffff)) { if (atomic_compare_exchange_strong(&o->lock, &w, w | t->tid)) return true; } if (i > 50) sched_yield(); }
    if (!ms) return false;
    Bucket *b = bucket(o); struct timespec until; if (ms > 0) deadline(&until, ms);
    gc_leave(t); pthread_mutex_lock(&b->m); bool ok = true;
    for (;;) {
        w = atomic_load(&o->lock);
        if (!(w & 0xffff)) { if (atomic_compare_exchange_strong(&o->lock, &w, w | t->tid)) break; continue; }
        if (!(w & LK_WAIT)) { if (!atomic_compare_exchange_strong(&o->lock, &w, w | LK_WAIT)) continue; }
        if (wake(t)) { ok = false; break; }
        if (ms < 0) pthread_cond_wait(&b->c, &b->m); else if (pthread_cond_timedwait(&b->c, &b->m, &until)) { ok = false; w = atomic_load(&o->lock); if (!(w & 0xffff) && atomic_compare_exchange_strong(&o->lock, &w, w | t->tid)) ok = true; break; }
    }
    pthread_mutex_unlock(&b->m); gc_enter(t);
    if (!ok && wake(t)) interrupted(t);
    return ok;
}
bool mon_try(ClrThread *t, Object *o, i32 ms) { if (!o) throw_argnull(t, "obj"); u32 z = 0; if (likely(atomic_compare_exchange_strong(&o->lock, &z, t->tid))) return true; return mon_slow(t, o, ms); }
void mon_enter(ClrThread *t, Object *o) { mon_try(t, o, -1); }
bool mon_owned(ClrThread *t, Object *o) { return o && (atomic_load(&o->lock) & 0xffff) == t->tid; }
static void mon_free(Object *o) { // bỏ hẳn khoá, đánh thức người chờ
    u32 w = atomic_load(&o->lock);
    while (!(w & LK_WAIT)) if (atomic_compare_exchange_strong(&o->lock, &w, 0)) return;
    Bucket *b = bucket(o); pthread_mutex_lock(&b->m); atomic_store(&o->lock, 0); pthread_cond_broadcast(&b->c); pthread_mutex_unlock(&b->m);
}
bool mon_exit(ClrThread *t, Object *o) {
    if (!o) throw_argnull(t, "obj");
    u32 w = t->tid; if (likely(atomic_compare_exchange_strong(&o->lock, &w, 0))) return true;
    if ((w & 0xffff) != t->tid) return false;
    if (w & 0x7fff0000) atomic_fetch_sub(&o->lock, LK_REC); else mon_free(o);
    return true;
}
static bool mon_wait(ClrThread *t, Object *o, i32 ms) {
    if (!mon_owned(t, o)) clr_throw_new(t, "System.Threading", "SynchronizationLockException", "Object synchronization method was called from an unsynchronized block of code.");
    Bucket *b = bucket(o); const u32 rec = atomic_load(&o->lock) & 0x7fff0000; struct timespec until; if (ms >= 0) deadline(&until, ms);
    pthread_mutex_lock(&b->m); t->wait_on = o; t->pulsed = false; t->wait_next = NULL; ClrThread **p = &b->waiters; while (*p) p = &(*p)->wait_next; *p = t; pthread_mutex_unlock(&b->m);
    if (rec) atomic_fetch_sub(&o->lock, rec);
    mon_free(o); gc_leave(t); pthread_mutex_lock(&b->m);
    while (!t->pulsed && !wake(t)) { if (ms < 0) pthread_cond_wait(&t->cv, &b->m); else if (pthread_cond_timedwait(&t->cv, &b->m, &until)) break; }
    const bool ok = t->pulsed; if (!ok) for (p = &b->waiters; *p; p = &(*p)->wait_next) if (*p == t) { *p = t->wait_next; break; }
    t->wait_on = NULL; pthread_mutex_unlock(&b->m); gc_enter(t);
    const bool intr = !ok && wake(t);
    mon_enter(t, o); if (rec) atomic_fetch_add(&o->lock, rec);
    if (intr) interrupted(t);
    return ok;
}
static void mon_pulse(ClrThread *t, Object *o, bool all) {
    if (!mon_owned(t, o)) clr_throw_new(t, "System.Threading", "SynchronizationLockException", "Object synchronization method was called from an unsynchronized block of code.");
    Bucket *b = bucket(o); pthread_mutex_lock(&b->m);
    for (ClrThread **p = &b->waiters; *p;) { ClrThread *x = *p; if (x->wait_on == o) { *p = x->wait_next; x->pulsed = true; pthread_cond_signal(&x->cv); if (!all) break; } else p = &x->wait_next; }
    pthread_mutex_unlock(&b->m);
}

// ---- luồng ----
static u8 tid_used[8192]; static u32 off_managed_id, off_state, off_apart, off_prio, off_tid, off_internal, off_pool, off_ithread; static _Atomic u32 next_managed = 1;
static pthread_mutex_t join_lock = PTHREAD_MUTEX_INITIALIZER; static pthread_cond_t join_cv; static _Atomic i32 foreground;
enum { TS_UNSTARTED = 8, TS_STOPPED = 16, TS_WAIT = 32, TS_BACKGROUND = 4 };
static Object *ithread_new(ClrThread *t) { Object *volatile i = obj_new(t, K.ithread); FLD(i, off_managed_id, i32) = (i32)atomic_fetch_add(&next_managed, 1); FLD(i, off_state, u32) = TS_UNSTARTED; FLD(i, off_apart, u8) = 2; FLD(i, off_prio, i32) = 2; return i; }
static void stack_base(ClrThread *t) {
    pthread_attr_t a; void *lo = NULL; size_t n = 0;
    if (!pthread_getattr_np(pthread_self(), &a)) { pthread_attr_getstack(&a, &lo, &n); pthread_attr_destroy(&a); }
    t->host_base = (u8 *)lo + n; t->pt = pthread_self();
}
static ClrThread *thread_make(Cpu *c, u64 stack) {
    ClrThread *t = NULL; if (posix_memalign((void **)&t, 64, (sizeof *t + 63) & ~63ull)) die("clr: hết bộ nhớ");
    memset(t, 0, sizeof *t); t->cpu = c; t->et = self;
    const u64 fr = (stack / 128) * sizeof(Frame) & ~65535ull; const u64 asp = PTR32 ? 1 << 20 : 8 << 20;
    u8 *m = mmap(NULL, stack + asp + (PTR32 ? 0 : fr), PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0); if (m == MAP_FAILED) die("clr: không xin được ngăn xếp");
    u8 *f = PTR32 ? (mmap)(NULL, fr, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0) : m + stack; if (f == MAP_FAILED) die("clr: không xin được ngăn xếp"); // chương trình 32 bit: khung chỉ mã C đọc, để ngoài 2 GB
    t->stack = m; t->stack_end = m + stack - 4096; t->frames = (Frame *)f; t->frames_end = t->frames + fr / sizeof(Frame); t->asp0 = f == m + stack ? f + fr : m + stack; t->asp_end = t->asp0 + asp - 4096;
    pthread_condattr_t ca; pthread_condattr_init(&ca); pthread_condattr_setclock(&ca, CLOCK_MONOTONIC); pthread_cond_init(&t->cv, &ca); pthread_condattr_destroy(&ca);
    stack_base(t); t->id = self ? self->id : 0;
    pthread_mutex_lock(&threads_lock);
    u32 i = 1; while (i < 65535 && (tid_used[i >> 3] >> (i & 7) & 1)) i++;
    if (i >= 65535) die("clr: quá nhiều luồng"); tid_used[i >> 3] |= (u8)(1 << (i & 7)); t->tid = i;
    atomic_store(&t->native, 1); u8 here; t->host_sp = &here; clr_self = t; t->next = clr_threads; clr_threads = t;
    pthread_mutex_unlock(&threads_lock);
    gc_enter(t);
    return t;
}
static void thread_free_(ClrThread *t) {
    gc_thread_flush(t); gc_leave(t);
    pthread_mutex_lock(&threads_lock); for (ClrThread **p = &clr_threads; *p; p = &(*p)->next) if (*p == t) { *p = t->next; break; } tid_used[t->tid >> 3] &= (u8)~(1 << (t->tid & 7)); clr_self = NULL; pthread_mutex_unlock(&threads_lock);
    for (u32 i = 0; i < t->ntls; i++) free(t->tls[i]); free(t->tls);
    if (PTR32) (munmap)(t->frames, (size_t)((u8 *)t->frames_end - (u8 *)t->frames)); munmap(t->stack, (size_t)(t->asp_end + 4096 - t->stack)); free(t);
}
static void thread_bind(ClrThread *t, Object *th, Object *in) {
    pthread_mutex_lock(&join_lock); t->thread_obj = th; t->internal = in; FLD(in, off_tid, i64) = t->id; FLD(in, off_ithread, ClrThread *) = t;
    if (FLD(in, fld_off(K.ithread, "thread_interrupt_requested"), u8)) atomic_store(&t->interrupted, true); // Interrupt và Abort gọi khi luồng vừa Start mà chưa kịp chạy
    if (FLD(in, fld_off(K.ithread, "interruption_requested"), i32)) { t->abort_state = FLD(in, fld_off(K.ithread, "abort_exc"), Object *); atomic_fetch_or(&t->pend, 1); }
    pthread_mutex_unlock(&join_lock);
    Field *f = cls_field(K.thread, "current_thread"); *(Object **)static_addr(t, f) = th;
}
ClrThread *clr_attach(Cpu *c) { // luồng Windows gọi vào .NET lần đầu
    if (clr_self) return clr_self;
    ClrThread *t = thread_make(c, 16 << 20); Object *volatile in = ithread_new(t); FLD(in, off_state, u32) = t->main ? 0 : TS_BACKGROUND; Object *th = obj_new(t, K.thread); FLD(th, off_internal, Object *) = in; thread_bind(t, th, in); return t;
}
typedef struct { Object *th, *in, *start; u64 h; Object *arg; i32 stack; bool fg; Dom *dom; } Start;
static void thread_over(ClrThread *t);
static pthread_key_t exit_key; static void on_exit_key(void *p) { ClrThread *t = p; if (clr_self != t || !t) return; if (atomic_load(&t->native)) gc_enter(t); thread_over(t); } // ExitThread giữa chừng
// Như .NET: mọi luồng có mã managed đều đã vào căn hộ COM của nó (STA hoặc MTA) trước khi mã chương trình chạy. Luồng xong thì ole32 tự dọn.
static void com_enter(ClrThread *t) { if ((i32)WIN("ole32", CoInitializeEx, 0, FLD(t->internal, off_apart, u8) ? 0 : 2) < 0) FLD(t->internal, off_apart, u8) = 2; }
static void run_thread(void *p) {
    static pthread_once_t once = PTHREAD_ONCE_INIT; extern void clr_mk_exit_key(void); pthread_once(&once, clr_mk_exit_key);
    Start *s = p; ClrThread *t = thread_make(&self->cpu, s->stack > (PTR32 ? 3 << 20 : 16 << 20) ? (u64)s->stack : PTR32 ? 3 << 20 : 16 << 20);
    Object *volatile start = s->start, *volatile arg = s->arg; Object *in = s->in; bool fg = s->fg; t->dom = t->home = s->dom; thread_bind(t, s->th, in); t->fg = fg; if (FLD(in, off_apart, u8) == 2) FLD(in, off_apart, u8) = 1; pthread_setspecific(exit_key, t); gch_free(s->h); free(s); com_enter(t);
    Class *c = start->cls; mth_sig(c->invoke);
    Object *x = FLD(in, off_state, u32) & 128 ? NULL : clr_invoke_catch(t, c->invoke, (u64[]){ (u64)start, (u64)arg }, NULL);
    if (x && !tp_quiet(x)) clr_unhandled(t, x);
    (void)fg; thread_over(t);
}
static void thread_over(ClrThread *t) {
    Object *in = t->internal; pthread_mutex_lock(&join_lock); const u32 st0 = FLD(in, off_state, u32); FLD(in, off_state, u32) = (st0 & ~(u32)(TS_WAIT | TS_UNSTARTED | TS_BACKGROUND)) | TS_STOPPED; FLD(in, off_ithread, void *) = NULL;
    if (!t->main && !(st0 & (TS_BACKGROUND | TS_UNSTARTED))) atomic_fetch_sub(&foreground, 1);
    pthread_cond_broadcast(&join_cv); pthread_mutex_unlock(&join_lock);
    thread_free_(t);
}
void clr_mk_exit_key(void) { pthread_key_create(&exit_key, on_exit_key); }
bool thread_start_host(void (*fn)(void *), void *arg); // nt_thread.c

// ---- InternalCall: đối tượng ----
IC(o_gettype) { Object *o = A(Object *, 0); if (!o) throw_nre(t); RET(Object *, o->cls->type_obj ? o->cls->type_obj : type_object(t, o->cls)); }
IC(o_clone) {
    Object *volatile o = A(Object *, 0); if (!o) throw_nre(t); Class *c = o->cls; Object *n;
    if (c == K.string) n = &str_u16(t, ((String *)o)->ch, ((String *)o)->len)->o;
    else if (c->kind == K_SZARRAY) { Array *s = (Array *)o; n = &arr_new(t, c, s->len)->o; memcpy(((Array *)n)->data, s->data, (u64)s->len * c->elem->vsize); }
    else if (c->kind == K_MDARRAY) { Array *s = (Array *)o; n = &arr_new_md(t, c, s->bounds, s->bounds + c->rank)->o; memcpy(((Array *)n)->data, s->data, (u64)s->len * c->elem->vsize); }
    else { n = obj_new(t, c); memcpy((u8 *)n + OBJ_HDR, (u8 *)o + OBJ_HDR, c->size - OBJ_HDR); }
    RET(Object *, n);
}
IC(o_hash) { RET(i32, obj_hash(A(Object *, 0))); }
void clr_crash(void); void clr_crash(void) { // chỉ đọc, gọi từ chỗ báo lỗi chí mạng
    ClrThread *t = clr_self; if (!t || !t->fr) return; int n = 0; for (Frame *f = t->fr; f > t->frames && n < 24; f--, n++) { Method *m = f->m; if (!m) continue; const Ins *ip = f->ip; const long k = m->ins && ip >= m->ins && ip < m->ins + m->nins ? (long)(ip - m->ins) : -1; fprintf(stderr, "    %s.%s Ins %ld%s\n", m->cls ? m->cls->name : "?", m->name, k, m->jcode ? " (mã máy)" : ""); }
}
IC(ic_crit) { RET(i32, 2); } // CoreCLR không bật: mọi mã đều là SecurityCritical
IC(ic_nop) {}
IC(ic_false) { RET(i32, 0); }
IC(ic_true) { RET(i32, 1); }
IC(ic_null) { RET(u64, 0); }

// ---- String ----
IC(s_alloc) { RET(String *, str_alloc(t, A(i32, 0))); }
IC(s_ctor_ca) { Array *c = A(Array *, 0); RET(String *, c ? str_u16(t, ARR(c, u16), c->len) : str_alloc(t, 0)); }
IC(s_ctor_ca3) { Array *c = A(Array *, 0); const i32 i = A(i32, 1), n = A(i32, 2); if (!c) throw_argnull(t, "value"); if (i < 0) throw_range(t, "startIndex", "StartIndex cannot be less than zero."); if (n < 0) throw_range(t, "length", "Length cannot be less than zero."); if (i > c->len - n) throw_range(t, "startIndex", "Index was out of range. Must be non-negative and less than the size of the collection."); RET(String *, str_u16(t, ARR(c, u16) + i, n)); }
IC(s_ctor_p) { const u16 *p = A(u16 *, 0); RET(String *, p ? str_u16(t, p, (i32)wlen(p)) : str_alloc(t, 0)); }
static void ptr_range(ClrThread *t, const void *p, i32 i, i32 n) { if (i < 0) throw_range(t, "startIndex", "StartIndex cannot be less than zero."); if (n < 0) throw_range(t, "length", "Length cannot be less than zero."); if (!p && (n || i)) throw_range(t, "ptr", "Pointer startIndex and length do not refer to a valid string."); }
IC(s_ctor_p3) { const u16 *p = A(u16 *, 0); const i32 i = A(i32, 1), n = A(i32, 2); ptr_range(t, p, i, n); RET(String *, p ? str_u16(t, p + i, n) : str_alloc(t, 0)); }
static String *ansi(ClrThread *t, const char *p, i32 n) { return str_utf8n(t, p, n); }
IC(s_ctor_sb) { const char *p = A(char *, 0); RET(String *, p ? ansi(t, p, (i32)strlen(p)) : str_alloc(t, 0)); }
static void sb_range(ClrThread *t, const char *p, i32 i, i32 n) { if (n < 0) throw_range(t, "length", "Non-negative number required."); if (i < 0) throw_range(t, "startIndex", "Non-negative number required."); if ((u64)p + (u64)i < (u64)p) throw_range(t, "value", "Value, startIndex and length do not refer to a valid string."); if (!p && n) throw_argnull(t, "value"); }
IC(s_ctor_sb3) { const char *p = A(char *, 0); const i32 i = A(i32, 1), n = A(i32, 2); sb_range(t, p, i, n); RET(String *, p ? ansi(t, p + i, n) : str_alloc(t, 0)); }
IC(s_ctor_sb4) { // có Encoding
    const u8 *p = A(u8 *, 0); const i32 i = A(i32, 1), n = A(i32, 2); Object *volatile enc = A(Object *, 3); if (!enc) { s_ctor_sb3(t, a, r); return; } if (i >= 0 && n >= 0 && (u64)p + (u64)i < (u64)p) throw_range(t, "startIndex", "Pointer startIndex and length do not refer to a valid string."); sb_range(t, (const char *)p, i, n); if (!n) { RET(String *, str_alloc(t, 0)); return; }
    Array *b = arr_new(t, cls_array(K.u1), n); memcpy(b->data, p + i, (size_t)n); Method *g = NULL; Class *ec = cls_get("System.Text", "Encoding"); cls_members(ec);
    for (u32 k = 0; k < ec->nmethods; k++) if (!strcmp(ec->methods[k].name, "GetString")) { mth_sig(&ec->methods[k]); if (ec->methods[k].nparams == 1) g = &ec->methods[k]; }
    u64 v = 0; clr_invoke(t, vt_find(enc->cls, g), (u64[]){ (u64)enc, (u64)b }, &v); RET(u64, v);
}
IC(s_ctor_rep) { const u16 c = A(u16, 0); const i32 n = A(i32, 1); if (n < 0) throw_range(t, "count", "'count' must be non-negative."); String *s = str_alloc(t, n); for (i32 i = 0; i < n; i++) s->ch[i] = c; RET(String *, s); }
IC(s_ctor_span) { const u16 *p = A(u16 *, 0); const i32 n = A(i32, 1); RET(String *, str_u16(t, p, n)); }
IC(s_isintern) { RET(String *, str_intern(t, A(String *, 0), false)); }
IC(s_intern) { RET(String *, str_intern(t, A(String *, 0), true)); }

// ---- Array ----
static Array *arr_arg(ClrThread *t, Object *o) { if (!o) throw_nre(t); return (Array *)o; }
IC(a_rank) { RET(i32, arr_arg(t, A(Object *, 0))->o.cls->rank); }
static void dim_ck(ClrThread *t, Array *x, i32 d) { if (d < 0 || d >= x->o.cls->rank) clr_throw_new(t, "System", "IndexOutOfRangeException", NULL); }
IC(a_len) { Array *x = arr_arg(t, A(Object *, 0)); const i32 d = A(i32, 1); dim_ck(t, x, d); RET(i32, x->bounds ? x->bounds[d] : x->len); }
IC(a_low) { Array *x = arr_arg(t, A(Object *, 0)); const i32 d = A(i32, 1); dim_ck(t, x, d); RET(i32, x->bounds ? x->bounds[x->o.cls->rank + d] : 0); }
static Object *arr_get(ClrThread *t, Array *x, i64 i) { Class *e = x->o.cls->elem; if (e->st == S_REF) return ARR(x, Object *)[i]; return obj_box(t, e, x->data + (u64)i * e->vsize); }
static bool widen(const Object *v, u8 to, void *out) { // ép số lên kiểu rộng hơn, như InvokeMember và SetValue
    Class *c = v->cls->is_enum ? v->cls->elem : v->cls; const u8 f = c->et; const u8 *p = (const u8 *)v + OBJ_HDR; i64 s = 0; double d = 0; bool fl = false;
    switch (f) { case ET_BOOLEAN: if (to != ET_BOOLEAN) return false; s = *p; break; case ET_I1: s = *(const i8 *)p; break; case ET_U1: s = *p; break; case ET_I2: s = *(const i16 *)p; break; case ET_CHAR: case ET_U2: s = *(const u16 *)p; break; case ET_I4: s = *(const i32 *)p; break; case ET_U4: s = *(const u32 *)p; break;
    case ET_I8: case ET_U8: case ET_I: case ET_U: s = *(const i64 *)p; break; case ET_R4: d = *(const float *)p; fl = true; break; case ET_R8: d = *(const double *)p; fl = true; break; default: return false; }
    static const u16 ok[0x1a] = { // to -> tập nguồn
        [ET_BOOLEAN] = 1 << ET_BOOLEAN, [ET_CHAR] = 1 << ET_CHAR | 1 << ET_U1 | 1 << ET_U2, [ET_I1] = 1 << ET_I1, [ET_U1] = 1 << ET_U1, [ET_I2] = 1 << ET_I2 | 1 << ET_I1 | 1 << ET_U1, [ET_U2] = 1 << ET_U2 | 1 << ET_U1 | 1 << ET_CHAR,
        [ET_I4] = 1 << ET_I4 | 1 << ET_I1 | 1 << ET_U1 | 1 << ET_I2 | 1 << ET_U2 | 1 << ET_CHAR, [ET_U4] = 1 << ET_U4 | 1 << ET_U1 | 1 << ET_U2 | 1 << ET_CHAR,
        [ET_I8] = 1 << ET_I8 | 1 << ET_I4 | 1 << ET_U4 | 1 << ET_I1 | 1 << ET_U1 | 1 << ET_I2 | 1 << ET_U2 | 1 << ET_CHAR, [ET_U8] = 1 << ET_U8 | 1 << ET_U4 | 1 << ET_U1 | 1 << ET_U2 | 1 << ET_CHAR,
        [ET_R4] = 0x3ff8, [ET_R8] = 0x3ff8 };
    if (f == to || (f == ET_I && to == ET_I) || (f == ET_U && to == ET_U)) ; else if (f > 13 || to > 13 || !(ok[to] >> f & 1) || (to == ET_R4 && f == ET_R8)) return false;
    switch (to) { case ET_BOOLEAN: case ET_I1: case ET_U1: *(u8 *)out = (u8)s; break; case ET_CHAR: case ET_I2: case ET_U2: *(u16 *)out = (u16)s; break; case ET_I4: case ET_U4: *(u32 *)out = (u32)s; break; case ET_I8: case ET_U8: case ET_I: case ET_U: *(u64 *)out = (u64)s; break;
    case ET_R4: *(float *)out = fl ? (float)d : f == ET_U8 ? (float)(u64)s : (float)s; break; case ET_R8: *(double *)out = fl ? d : f == ET_U8 ? (double)(u64)s : (double)s; break; default: return false; }
    return true;
}
bool val_from_obj(ClrThread *t, Class *c, Object *v, void *out); // mở hộp vào chỗ kiểu c; false nếu không hợp
bool val_from_obj(ClrThread *t, Class *c, Object *v, void *out) {
    (void)t; cls_layout(c);
    if (c->st == S_REF) { if (v && !cls_isinst(v->cls, c)) return false; *(Object **)out = v; return true; }
    Class *n = cls_nullable_arg(c);
    if (n) { memset(out, 0, c->vsize); if (!v) return true; cls_layout(n); *((u8 *)out + cls_field(c, "hasValue")->offset) = 1; return val_from_obj(t, n, v, (u8 *)out + cls_field(c, "value")->offset); }
    if (!v) { memset(out, 0, c->vsize); return true; }
    if (c->kind == K_PTR) { if (v->cls == K.i || v->cls == K.u) { *(u64 *)out = *(u64 *)((u8 *)v + OBJ_HDR); return true; } return false; }
    if (v->cls == c) { memcpy(out, (u8 *)v + OBJ_HDR, c->vsize); return true; }
    if (c->st == S_VT || !v->cls->is_vt || v->cls->st == S_VT) return false;
    return widen(v, c->is_enum ? c->elem->et : c->et, out);
}
static void arr_set(ClrThread *t, Array *x, i64 i, Object *v) {
    Class *e = x->o.cls->elem; u64 tmp[64]; u8 *b = e->vsize > sizeof tmp ? malloc(e->vsize) : (u8 *)tmp;
    if (!val_from_obj(t, e, v, b)) { if (b != (u8 *)tmp) free(b); if (e->is_vt && e->st != S_VT && v->cls->is_vt && v->cls->st != S_VT && v->cls->st != S_REF) throw_arg(t, "Cannot widen from source type to target type either because the source type is a not a primitive type or the conversion cannot be accomplished."); clr_throw_new(t, "System", "InvalidCastException", e->st == S_REF ? "Object cannot be stored in an array of this type." : "Object cannot be stored in an array of this type."); }
    memcpy(x->data + (u64)i * e->vsize, b, e->vsize); if (b != (u8 *)tmp) free(b);
}
IC(a_getimpl) { RET(Object *, arr_get(t, arr_arg(t, A(Object *, 0)), A(i32, 1))); }
IC(a_setimpl) { arr_set(t, arr_arg(t, A(Object *, 0)), A(i32, 2), A(Object *, 1)); }
static i64 arr_pos(ClrThread *t, Array *x, Array *ix) {
    const int rk = x->o.cls->rank; if (!ix) throw_argnull(t, "indices"); if (ix->len != rk) throw_arg(t, "Array was not a one-dimensional array."); i64 k = 0;
    for (int i = 0; i < rk; i++) { const i64 v = (i64)ARR(ix, i32)[i] - (x->bounds ? x->bounds[rk + i] : 0); const i32 n = x->bounds ? x->bounds[i] : x->len; if ((u64)v >= (u64)n) throw_oor(t); k = k * n + v; } return k;
}
IC(a_getv) { Array *x = arr_arg(t, A(Object *, 0)); RET(Object *, arr_get(t, x, arr_pos(t, x, A(Array *, 1)))); }
IC(a_setv) { Array *x = arr_arg(t, A(Object *, 0)); atomic_thread_fence(memory_order_release); arr_set(t, x, arr_pos(t, x, A(Array *, 2)), A(Object *, 1)); }
IC(a_ggen) { Array *x = *A(Array **, 0); const i32 i = A(i32, 1); void *o = A(void *, 2); if (!x) throw_nre(t); if ((u32)i >= (u32)x->len) throw_oor(t); const u32 s = x->o.cls->elem->vsize; memcpy(o, x->data + (u64)i * s, s); }
IC(a_sgen) { Array *x = *A(Array **, 0); const i32 i = A(i32, 1); void *o = A(void *, 2); if (!x) throw_nre(t); if ((u32)i >= (u32)x->len) throw_oor(t); const u32 s = x->o.cls->elem->vsize; atomic_thread_fence(memory_order_release); memcpy(x->data + (u64)i * s, o, s); }
IC(a_copy) {
    Array *s = A(Array *, 0), *d = A(Array *, 2); i64 si = A(i32, 1), di = A(i32, 3); const i64 n = A(i32, 4); if (!s || !d) throw_nre(t);
    Class *a1 = s->o.cls, *b1 = d->o.cls, *x = a1->elem, *y = b1->elem; bool ok = a1->rank == b1->rank;
    if (s->bounds) si -= s->bounds[a1->rank]; if (d->bounds) di -= d->bounds[b1->rank];
    if (si < 0 || di < 0 || n < 0 || si + n > s->len || di + n > d->len) ok = false;
    if (ok && x != y) { if (x->st == S_REF && y->st == S_REF && !x->is_vt && !y->is_vt) ok = cls_assignable(y, x); else { Class *p = x->is_enum ? x->elem : x, *q = y->is_enum ? y->elem : y; ok = p == q && x->is_vt && y->is_vt; } }
    if (ok && y->has_refs) atomic_thread_fence(memory_order_release);
    if (ok) memmove(d->data + (u64)di * y->vsize, s->data + (u64)si * x->vsize, (u64)n * x->vsize);
    RET(i32, ok);
}
Class *type_arg(ClrThread *t, Object *o, const char *name); Class *type_arg(ClrThread *t, Object *o, const char *name) { if (!o) throw_argnull(t, name); return type_class(o); }
IC(a_create) {
    Class *e = type_arg(t, A(Object *, 0), "elementType"); Array *len = A(Array *, 1), *lo = A(Array *, 2); if (e->is_open && e->kind != K_DEF && e->kind != K_INST) clr_throw_new(t, "System", "NotSupportedException", "Specified method is not supported.");
    if (e == K.typedref) clr_throw_new(t, "System", "InvalidProgramException", "Arrays of System.TypedReference are not supported."); if (e == K.void_ || e->kind == K_BYREF) clr_throw_new(t, "System", "NotSupportedException", "Arrays of System.Void are not supported."); cls_layout(e); if (!len->len) throw_arg(t, "Must provide at least one rank."); for (i32 i = 0; i < len->len; i++) if (ARR(len, i32)[i] < 0) throw_range(t, "length", "Non-negative number required.");
    if (len->len == 1 && (!lo || !ARR(lo, i32)[0])) { RET(Array *, arr_new(t, cls_array(e), ARR(len, i32)[0])); return; }
    RET(Array *, arr_new_md(t, cls_mdarray(e, len->len), ARR(len, i32), lo ? ARR(lo, i32) : NULL));
}
IC(a_clear) { Array *x = A(Array *, 0); const i32 i = A(i32, 1), n = A(i32, 2); if (!x) throw_nre(t); memset(x->data + (u64)i * x->o.cls->elem->vsize, 0, (u64)n * x->o.cls->elem->vsize); }
IC(b_block) { Array *s = A(Array *, 0), *d = A(Array *, 2); const i64 so = A(i32, 1), dof = A(i32, 3), n = A(i32, 4); if (s->o.cls->elem->st == S_REF || s->o.cls->elem->st == S_VT || d->o.cls->elem->st == S_REF || d->o.cls->elem->st == S_VT) { RET(i32, 0); return; } if (so + n > (i64)((u64)s->len * s->o.cls->elem->vsize) || dof + n > (i64)((u64)d->len * d->o.cls->elem->vsize)) { RET(i32, 0); return; } memmove(d->data + dof, s->data + so, (size_t)n); RET(i32, 1); }
IC(b_len) { Array *s = A(Array *, 0); Class *e = s->o.cls->elem; RET(i32, e->st == S_REF || e->st == S_VT || e->is_enum ? (e->is_enum ? (i32)((u32)s->len * e->vsize) : -1) : (i32)((u32)s->len * e->vsize)); }
IC(b_cpy) { memmove(A(void *, 0), A(void *, 1), (size_t)A(i32, 2)); }
IC(rt_zero) { memset(A(void *, 0), 0, A(u32, 1)); }
IC(rt_move) { memmove(A(void *, 0), A(void *, 1), A(u32, 2)); }
IC(rt_movewb) { const u32 n = A(u32, 2); Class *c = A(Class *, 3); cls_layout(c); atomic_thread_fence(memory_order_release); memmove(A(void *, 0), A(void *, 1), (size_t)n * c->vsize); }
IC(rt_ecvt) { // như _ecvt_s của Windows: n chữ số, làm tròn đúng; dấu chấm đứng sau *pd chữ số
    char *b = A(char *, 0), x[420]; const i32 cap = A(i32, 1); int n = A(i32, 3); double v = A(double, 2); int *pd = A(int *, 4), *ps = A(int *, 5); if (n < 1) n = 1; if (n > 380) n = 380; if (n >= cap) n = cap - 1; snprintf(x, sizeof x, "%.*e", n - 1, fabs(v)); int k = 0; const char *q = x; for (; *q && *q != 'e'; q++) if (*q != '.') b[k++] = *q; b[k] = 0; *ps = signbit(v) != 0; *pd = v == 0 ? 0 : atoi(q + 1) + 1;
}
IC(rh_initarr) { Array *x = A(Array *, 0); Field *f = A(Field *, 1); if (!x) throw_argnull(t, "array"); if (!f) throw_argnull(t, "fldHandle"); if (!(f->flags & 0x100)) throw_arg(t, "Value of field handle does not represent initialization data."); const void *p = static_addr(t, f); memcpy(x->data, p, (u64)x->len * x->o.cls->elem->vsize); }
IC(rh_getval) { Object *o = A(Object *, 0); if (!o || !o->cls->is_vt) { RET(Object *, o); return; } o_clone(t, a, r); }
IC(rh_cctor) { Class *c = A(Class *, 0); if (c) cls_init(t, c); }
IC(rh_stack) { RET(i32, (u64)(t->stack_end - t->fr->fp) > 1 << 20 && (u64)(t->frames_end - t->fr) > 4000); }

// ---- Math ----
#define M1(n, e) IC(n) { const double x = A(double, 0); RET(double, e); }
#define F1(n, e) IC(n) { const float x = A(float, 0); RET(float, e); }
M1(m_abs, fabs(x)) M1(m_acos, acos(x)) M1(m_acosh, acosh(x)) M1(m_asin, asin(x)) M1(m_asinh, asinh(x)) M1(m_atan, atan(x)) M1(m_atanh, atanh(x)) M1(m_cbrt, cbrt(x)) M1(m_ceil, ceil(x)) M1(m_cos, cos(x)) M1(m_cosh, cosh(x)) M1(m_exp, exp(x)) M1(m_floor, floor(x)) M1(m_log, log(x)) M1(m_log10, log10(x)) M1(m_sin, sin(x)) M1(m_sinh, sinh(x)) M1(m_sqrt, sqrt(x)) M1(m_tan, tan(x)) M1(m_tanh, tanh(x)) M1(m_round, rint(x))
F1(f_abs, fabsf(x)) F1(f_acos, acosf(x)) F1(f_acosh, acoshf(x)) F1(f_asin, asinf(x)) F1(f_asinh, asinhf(x)) F1(f_atan, atanf(x)) F1(f_atanh, atanhf(x)) F1(f_cbrt, cbrtf(x)) F1(f_ceil, ceilf(x)) F1(f_cos, cosf(x)) F1(f_cosh, coshf(x)) F1(f_exp, expf(x)) F1(f_floor, floorf(x)) F1(f_log, logf(x)) F1(f_log10, log10f(x)) F1(f_sin, sinf(x)) F1(f_sinh, sinhf(x)) F1(f_sqrt, sqrtf(x)) F1(f_tan, tanf(x)) F1(f_tanh, tanhf(x))
IC(m_atan2) { const double y = A(double, 0), x = A(double, 1); RET(double, isinf(x) && isinf(y) ? NAN : atan2(y, x)); }
IC(m_pow) { const double x = A(double, 0), y = A(double, 1); double v; if (isnan(x) || isnan(y)) v = NAN; else if ((x == 1 || x == -1) && isinf(y)) v = x == 1 ? 1 : NAN; else v = pow(x, y); if (y == 0) v = isnan(x) ? NAN : 1; RET(double, v); }
IC(m_fmod) { RET(double, fmod(A(double, 0), A(double, 1))); }
IC(m_modf) { double ip; const double x = A(double, 0); double *o = A(double *, 1); const double f = modf(x, &ip); *o = ip; RET(double, f); }
IC(f_atan2) { RET(float, atan2f(A(float, 0), A(float, 1))); } IC(f_pow) { RET(float, powf(A(float, 0), A(float, 1))); } IC(f_fmod) { RET(float, fmodf(A(float, 0), A(float, 1))); }
IC(f_modf) { float ip; float *o = A(float *, 1); const float f = modff(A(float, 0), &ip); *o = ip; RET(float, f); }

// ---- GC ----
IC(gc_cc) { RET(i32, (i32)(A(i32, 0) == 0 ? gc_count : gc_count)); }
IC(gc_maxg) { RET(i32, 2); }
IC(gc_coll) { gc_collect(t); }
IC(gc_eph) { gc_ephemerons(A(Array *, 0)); }
extern Object *gc_tombstone;
IC(gc_tomb) { if (!gc_tombstone) gc_tombstone = obj_new(t, K.object); RET(Object *, gc_tombstone); }
IC(gc_allocd) { extern i64 gc_thread_bytes(ClrThread *); RET(i64, gc_thread_bytes(t)); }
IC(gc_total_) { if (A(i32, 0)) gc_collect(t); RET(i64, gc_total()); }
extern _Atomic u32 gc_fin_pending; extern Object *gc_next_final(void); extern void gc_unfinalizable(Object *); extern void gc_finalizable(Object *);
static pthread_mutex_t fin_m = PTHREAD_MUTEX_INITIALIZER; static pthread_cond_t fin_cv = PTHREAD_COND_INITIALIZER, fin_done = PTHREAD_COND_INITIALIZER; static u32 fin_req, fin_ack; static bool fin_on, fin_busy; static ClrThread *fin_thread;
extern Dom *clr_doms(void);
static void fin_loop(void *x) {
    (void)x; ClrThread *t = clr_attach(&self->cpu); fin_thread = t; Method *f = cls_method(K.object, "Finalize", 0);
    for (;;) {
        gc_leave(t); pthread_mutex_lock(&fin_m); while (fin_req == fin_ack) { fin_busy = false; pthread_cond_broadcast(&fin_done); pthread_cond_wait(&fin_cv, &fin_m); } fin_ack = fin_req; fin_busy = true; pthread_mutex_unlock(&fin_m); gc_enter(t);
        atomic_store(&gc_fin_pending, 0);
        for (Object *volatile o; (o = gc_next_final());) { Method *m = vt_find(o->cls, f); if (m && m->cls != K.object) { for (Dom *dd = clr_doms(); (t->dom = dd) && dd->id != (o->cls->im ? o->cls->im->dom : 0);) dd = dd->next; if (t->dom && t->dom->dead) { t->dom = NULL; continue; } Object *e = clr_invoke_catch(t, m, (u64[]){ (u64)o }, NULL); t->dom = NULL; if (e && strcmp(e->cls->name, "ThreadAbortException")) clr_unhandled(t, e); atomic_store(&t->aborting, 0); atomic_fetch_and(&t->pend, ~1u); } }
    }
}
void clr_fin_wake(void); void clr_fin_wake(void) { pthread_mutex_lock(&fin_m); fin_req++; const bool start = !fin_on; fin_on = true; fin_busy = true; pthread_cond_signal(&fin_cv); pthread_mutex_unlock(&fin_m); if (start) thread_start_host(fin_loop, NULL); }
IC(gc_waitfin) { if (t == fin_thread) return; gc_leave(t); pthread_mutex_lock(&fin_m); struct timespec s; clock_gettime(CLOCK_REALTIME, &s); s.tv_sec += 10; while (fin_on && (fin_busy || fin_req != fin_ack)) if (pthread_cond_timedwait(&fin_done, &fin_m, &s)) break; pthread_mutex_unlock(&fin_m); gc_enter(t); }
IC(gc_supp) { Object *o = A(Object *, 0); if (o && o->cls->has_final) gc_unfinalizable(o); }
IC(gc_rereg) { Object *o = A(Object *, 0); if (o && o->cls->has_final) gc_finalizable(o); }
IC(gh_target) { RET(Object *, gch_get(A(u64, 0))); }
IC(gh_new) { Object *o = A(Object *, 0); const u64 h = A(u64, 1); const i32 k = A(i32, 2);
    if (k == 3 && o && (o->cls->kind == K_SZARRAY || o->cls->kind == K_MDARRAY)) { const Class *e = o->cls->elem; if (e->has_refs || (!e->is_vt && e->kind != K_PTR)) clr_throw_new(t, "System", "ArgumentException", "Object contains non-primitive or non-blittable data."); }
    if (h && k == -1) { gch_set(h, o); RET(u64, h); return; } RET(u64, gch_new(o, k < 0 ? 2 : k)); }
IC(gh_free) { gch_free(A(u64, 0)); }
IC(gh_addr) { extern int gch_kind(u64 h); if (gch_kind(A(u64, 0)) != 3) { RET(i64, -2); return; } Object *o = gch_get(A(u64, 0)); u8 *p = NULL; if (o) p = o->cls == K.string ? (u8 *)((String *)o)->ch : o->cls->kind == K_SZARRAY || o->cls->kind == K_MDARRAY ? ((Array *)o)->data : (u8 *)o + OBJ_HDR; RET(u8 *, p); }

// ---- Monitor, Interlocked, Volatile ----
IC(mo_enter) { mon_enter(t, A(Object *, 0)); }
IC(mo_exit) { if (!mon_exit(t, A(Object *, 0))) clr_throw_new(t, "System.Threading", "SynchronizationLockException", "Object synchronization method was called from an unsynchronized block of code."); }
IC(mo_try) { u8 *taken = A(u8 *, 2); const bool ok = mon_try(t, A(Object *, 0), A(i32, 1)); *taken = ok; }
IC(mo_synced) { Object *o = A(Object *, 0); RET(i32, (atomic_load(&o->lock) & 0xffff) != 0); }
IC(mo_owner) { RET(i32, mon_owned(t, A(Object *, 0))); }
IC(mo_pulse) { mon_pulse(t, A(Object *, 0), false); } IC(mo_pulseall) { mon_pulse(t, A(Object *, 0), true); } IC(mo_wait) { RET(i32, mon_wait(t, A(Object *, 0), A(i32, 1))); }
static void nn(ClrThread *t, void *p) { if (unlikely(!p)) throw_nre(t); }
#ifdef __aarch64__
#define LOCKDMB atomic_thread_fence(memory_order_seq_cst) // xem clr_exec.c
#else
#define LOCKDMB (void)0
#endif
#define IL_OPS(s, T) \
    IC(il_xchg##s) { T *p = A(T *, 0); nn(t, p); const T v = __atomic_exchange_n(p, A(T, 1), __ATOMIC_SEQ_CST); LOCKDMB; RET(T, v); } \
    IC(il_cas##s) { T *p = A(T *, 0), v = A(T, 1), e = A(T, 2); nn(t, p); __atomic_compare_exchange_n(p, &e, v, false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST); LOCKDMB; RET(T, e); } \
    IC(il_add##s) { T *p = A(T *, 0); nn(t, p); const T v = __atomic_add_fetch(p, A(T, 1), __ATOMIC_SEQ_CST); LOCKDMB; RET(T, v); } IC(il_inc##s) { T *p = A(T *, 0); nn(t, p); const T v = __atomic_add_fetch(p, 1, __ATOMIC_SEQ_CST); LOCKDMB; RET(T, v); } IC(il_dec##s) { T *p = A(T *, 0); nn(t, p); const T v = __atomic_sub_fetch(p, 1, __ATOMIC_SEQ_CST); LOCKDMB; RET(T, v); }
IL_OPS(4, u32) IL_OPS(8, u64)
IC(il_cas4b) { u32 *p = A(u32 *, 0), v = A(u32, 1), e = A(u32, 2); u8 *ok = A(u8 *, 3); nn(t, p); *ok = __atomic_compare_exchange_n(p, &e, v, false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST); LOCKDMB; RET(u32, e); }
IC(il_caso) { Object **p = A(Object **, 0), *v = *A(Object **, 1), *e = *A(Object **, 2), **o = A(Object **, 3); nn(t, p); __atomic_compare_exchange_n(p, &e, v, false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST); LOCKDMB; *o = e; }
IC(il_xchgo) { Object **p = A(Object **, 0), *v = *A(Object **, 1), **o = A(Object **, 2); nn(t, p); v = __atomic_exchange_n(p, v, __ATOMIC_SEQ_CST); LOCKDMB; *o = v; }
IC(il_read) { u64 *p = A(u64 *, 0); nn(t, p); RET(u64, __atomic_load_n(p, __ATOMIC_SEQ_CST)); }
IC(il_barrier) { atomic_thread_fence(memory_order_seq_cst); }
#define VR(n, T, D) IC(vr_##n) { T *p = A(T *, 0); nn(t, p); RET(D, __atomic_load_n(p, __ATOMIC_ACQUIRE)); } IC(vw_##n) { T *p = A(T *, 0); nn(t, p); __atomic_store_n(p, A(T, 1), __ATOMIC_RELEASE); }
VR(i1, i8, i32) VR(u1, u8, i32) VR(i2, i16, i32) VR(u2, u16, i32) VR(4, u32, u32) VR(8, u64, u64)
IC(vr_p) { if (!PTR32) { vr_8(t, a, r); return; } i32 *p = A(i32 *, 0); nn(t, p); RET(i64, __atomic_load_n(p, __ATOMIC_ACQUIRE)); } IC(vw_p) { if (PTR32) vw_4(t, a, r); else vw_8(t, a, r); }
IC(il_casp) { if (!PTR32) { il_cas8(t, a, r); return; } u32 v; il_cas4(t, a, &v); RET(i64, (i32)v); } IC(il_xchgp) { if (!PTR32) { il_xchg8(t, a, r); return; } u32 v; il_xchg4(t, a, &v); RET(i64, (i32)v); }

// ---- Thread ----
static u32 ist(Object *in) { return FLD(in, off_state, u32); }
IC(th_construct) { Object *volatile th = A(Object *, 0); Object *i = ithread_new(t); FLD(th, off_internal, Object *) = i; }
IC(th_current) { Object **p = A(Object **, 0); *p = t->thread_obj; }
IC(th_start) {
    { Object *in0 = FLD(A(Object *, 0), off_internal, Object *); if (in0 && FLD(in0, off_apart, u8) == 2) FLD(in0, off_apart, u8) = 1; }
    Object *th = A(Object *, 0), *d = A(Object *, 1); if (!FLD(th, off_internal, Object *)) { Object *i = ithread_new(t); FLD(th, off_internal, Object *) = i; }
    Object *in = FLD(th, off_internal, Object *); if (!(ist(in) & TS_UNSTARTED)) clr_throw_new(t, "System.Threading", "ThreadStateException", "Thread is running or terminated; it cannot restart.");
    Start *s = calloc(1, sizeof *s); Array *k = arr_new(t, K.a_object, 4); Object *arg = FLD(th, fld_off(K.thread, "m_ThreadStartArg"), Object *); ARR(k, Object *)[3] = arg; s->arg = arg; ARR(k, Object *)[0] = th; ARR(k, Object *)[1] = in; ARR(k, Object *)[2] = d;
    s->th = th; s->in = in; s->start = d; s->h = gch_new(&k->o, 2); s->stack = FLD(in, fld_off(K.ithread, "stack_size"), i32); s->fg = !(ist(in) & TS_BACKGROUND); s->dom = t->dom;
    pthread_mutex_lock(&join_lock); if (!(ist(in) & TS_UNSTARTED)) { pthread_mutex_unlock(&join_lock); gch_free(s->h); free(s); clr_throw_new(t, "System.Threading", "ThreadStateException", "Thread is running or terminated; it cannot restart."); }
    FLD(in, off_state, u32) &= ~(u32)TS_UNSTARTED; if (!(ist(in) & TS_BACKGROUND)) atomic_fetch_add(&foreground, 1); pthread_mutex_unlock(&join_lock);
    if (!thread_start_host(run_thread, s)) { pthread_mutex_lock(&join_lock); if (!(ist(in) & TS_BACKGROUND)) atomic_fetch_sub(&foreground, 1); FLD(in, off_state, u32) |= TS_STOPPED; pthread_cond_broadcast(&join_cv); pthread_mutex_unlock(&join_lock); gch_free(s->h); free(s); clr_throw_new(t, "System", "OutOfMemoryException", "Failed to create a thread."); }
    RET(i32, 1);
}
IC(th_join) {
    Object *th = A(Object *, 0), *in = FLD(th, off_internal, Object *); const i32 ms = A(i32, 1); if (!in || ist(in) & TS_UNSTARTED) clr_throw_new(t, "System.Threading", "ThreadStateException", "Thread has not been started.");
    struct timespec until; if (ms >= 0) deadline(&until, ms); gc_leave(t); pthread_mutex_lock(&join_lock); bool ok = true;
    while (!(ist(in) & TS_STOPPED) && !wake(t)) { if (ms < 0) pthread_cond_wait(&join_cv, &join_lock); else if (pthread_cond_timedwait(&join_cv, &join_lock, &until)) { ok = (ist(in) & TS_STOPPED) != 0; break; } }
    pthread_mutex_unlock(&join_lock); gc_enter(t); if (!(ist(in) & TS_STOPPED) && wake(t)) interrupted(t); RET(i32, ok);
}
IC(th_sleep) {
    const i32 ms = A(i32, 0); if (ms == 0) { sched_yield(); if (wake(t)) interrupted(t); return; }
    struct timespec until; if (ms >= 0) deadline(&until, ms);
    gc_leave(t); pthread_mutex_lock(&join_lock); t->wait_on = NULL; while (!wake(t)) { if (ms < 0) pthread_cond_wait(&t->cv, &join_lock); else if (pthread_cond_timedwait(&t->cv, &join_lock, &until)) break; } pthread_mutex_unlock(&join_lock); gc_enter(t);
    if (wake(t)) interrupted(t);
}
static void kick(ClrThread *t, Object *volatile in, int tries, u32 want);
IC(th_interrupt) { Object *in = FLD(A(Object *, 0), off_internal, Object *); if (!in) return; pthread_mutex_lock(&join_lock); ClrThread *x = FLD(in, off_ithread, ClrThread *); if (x) atomic_store(&x->interrupted, true); else if (!(ist(in) & TS_STOPPED)) FLD(in, fld_off(K.ithread, "thread_interrupt_requested"), u8) = 1; pthread_mutex_unlock(&join_lock); if (x && x != t) kick(t, in, 6, 0); }
IC(th_yield) { RET(i32, sched_yield() == 0); }

IC(th_getname) { Object *in = A(Object *, 0); const u16 *p = FLD(in, fld_off(K.ithread, "name_chars"), u16 *); RET(String *, p ? str_u16(t, p, FLD(in, fld_off(K.ithread, "name_length"), i32)) : NULL); }
IC(th_setname) { Object *in = A(Object *, 0); if (FLD(in, fld_off(K.ithread, "name_chars"), u16 *)) clr_throw_new(t, "System", "InvalidOperationException", "This property has already been set and cannot be modified."); const u16 *p = A(u16 *, 1); const i32 n = A(i32, 2); u16 *c = NULL; if (p) { c = malloc(2 * (size_t)n + 2); memcpy(c, p, 2 * (size_t)n); c[n] = 0; } free(FLD(in, fld_off(K.ithread, "name_chars"), u16 *)); FLD(in, fld_off(K.ithread, "name_chars"), u16 *) = c; FLD(in, fld_off(K.ithread, "name_length"), i32) = n; }
IC(th_getstate) { RET(u32, ist(A(Object *, 0))); }
// foreground = số luồng đã chạy, chưa dừng, không phải luồng nền, trừ luồng chính. Tính theo state chứ không theo ClrThread: IsBackground có thể được đặt khi luồng vừa Start còn chưa kịp gắn vào
static void bg_change(Object *in, u32 was) { const u32 now = ist(in); if (((was ^ now) & TS_BACKGROUND) && !(now & (TS_UNSTARTED | TS_STOPPED))) { ClrThread *x = FLD(in, off_ithread, ClrThread *); if (!x || !x->main) { atomic_fetch_add(&foreground, now & TS_BACKGROUND ? -1 : 1); pthread_cond_broadcast(&join_cv); } } }
IC(th_setstate) { Object *in = A(Object *, 0); pthread_mutex_lock(&join_lock); const u32 w = ist(in); FLD(in, off_state, u32) |= A(u32, 1); bg_change(in, w); pthread_mutex_unlock(&join_lock); }
IC(th_clrstate) { Object *in = A(Object *, 0); pthread_mutex_lock(&join_lock); const u32 w = ist(in); FLD(in, off_state, u32) &= ~A(u32, 1); bg_change(in, w); pthread_mutex_unlock(&join_lock); }
IC(th_getprio) { Object *in = FLD(A(Object *, 0), off_internal, Object *); RET(i32, in ? FLD(in, off_prio, i32) : 2); }
IC(th_setprio) { Object *th = A(Object *, 0); if (!FLD(th, off_internal, Object *)) { Object *i = ithread_new(t); FLD(th, off_internal, Object *) = i; } FLD(FLD(th, off_internal, Object *), off_prio, i32) = A(i32, 1); }
IC(th_same) { RET(u64, A(u64, 0)); }
IC(th_maxstack) { RET(i32, 0x7fffffff); }
static _Noreturn void abort_now(ClrThread *t) {
    atomic_fetch_and(&t->pend, ~1u); atomic_store(&t->aborting, 1); if (t->internal) { pthread_mutex_lock(&join_lock); FLD(t->internal, off_state, u32) |= 128; pthread_mutex_unlock(&join_lock); }
    clr_throw_new(t, "System.Threading", "ThreadAbortException", NULL);
}
static pthread_cond_t susp_cv = PTHREAD_COND_INITIALIZER;
void clr_pend(ClrThread *t) {
    if (atomic_load(&t->pend) & 2) {
        gc_leave(t); pthread_mutex_lock(&join_lock); Object *in = t->internal; FLD(in, off_state, u32) = (ist(in) & ~2u) | 64; pthread_cond_broadcast(&join_cv);
        while (atomic_load(&t->pend) & 2) pthread_cond_wait(&susp_cv, &join_lock); FLD(in, off_state, u32) &= ~66u; pthread_mutex_unlock(&join_lock); gc_enter(t);
    }
    if ((atomic_load(&t->pend) & 1) && !in_guarded(t)) abort_now(t);
}
static ClrThread *live(Object *in) { return in ? FLD(in, off_ithread, ClrThread *) : NULL; } // gọi khi giữ join_lock
IC(th_sockcancel) { Object *th = A(Object *, 0); if (!th) return; Object *in = FLD(th, fld_off(K.thread, "internal_thread"), Object *); pthread_mutex_lock(&join_lock); ClrThread *x = live(in); if (x && x->in_sock) atomic_store(&x->sock_stop, true); pthread_mutex_unlock(&join_lock); } // đóng socket khi luồng khác đang chặn trên nó
static void kick(ClrThread *t, Object *volatile in, int tries, u32 want) { // đánh thức luồng đang chờ ở bất cứ đâu cho tới khi nó nhận
    u64 h = 0; for (int i = 0; i < tries; i++) {
        pthread_mutex_lock(&join_lock); ClrThread *x = live(in); const bool go = x && (want ? (atomic_load(&x->pend) & want) != 0 : atomic_load(&x->interrupted)); const u32 id = x ? x->id : 0; if (go) pthread_cond_broadcast(&x->cv); pthread_cond_broadcast(&join_cv);
        for (int k = 0; go && k < 256; k++) { pthread_mutex_lock(&buckets[k].m); pthread_cond_broadcast(&buckets[k].c); pthread_cond_broadcast(&x->cv); pthread_mutex_unlock(&buckets[k].m); } // Monitor.Wait chờ trên x->cv với khoá của ngăn
        pthread_mutex_unlock(&join_lock); if (!go) break;
        if (!i || i == 5) { if (!h) h = WIN("kernel32", OpenThread, 0x1fffff, 0, id); const u64 k32 = WIN("kernel32", GetModuleHandleA, (u64)"kernel32"), fn = k32 ? WIN("kernel32", GetProcAddress, k32, (u64)"SwitchToThread") : 0; if (h && fn) WIN("kernel32", QueueUserAPC, fn, h, 0); }
        gc_leave(t); usleep(i < 5 ? 200 : 2000); gc_enter(t);
    }
    if (h) WIN("kernel32", CloseHandle, h);
}
void clr_abort_domain(ClrThread *t, Dom *d); void clr_abort_domain(ClrThread *t, Dom *d) { // AppDomain.Unload: huỷ các luồng sinh ra trong domain rồi chờ
    for (int turn = 0; turn < 100; turn++) {
        Object *volatile in = NULL; pthread_mutex_lock(&join_lock); for (ClrThread *x = clr_threads; x; x = x->next) if (x != t && x->home == d && x->internal && !(ist(x->internal) & TS_STOPPED)) { in = x->internal; if (!atomic_load(&x->aborting)) { FLD(in, off_state, u32) |= 128; atomic_fetch_or(&x->pend, 1); } break; } pthread_mutex_unlock(&join_lock);
        if (!in) return; kick(t, in, 5, 1); struct timespec until; deadline(&until, 100); gc_leave(t); pthread_mutex_lock(&join_lock); while (!(ist(in) & TS_STOPPED)) if (pthread_cond_timedwait(&join_cv, &join_lock, &until)) break; pthread_mutex_unlock(&join_lock); gc_enter(t);
    }
    d->unloading = false; clr_throw_new(t, "System", "CannotUnloadAppDomainException", "Error while unloading appdomain.");
}
IC(th_abort) {
    Object *volatile in = A(Object *, 0), *volatile st = A(Object *, 1); if (!in) return; pthread_mutex_lock(&join_lock);
    if (ist(in) & (TS_UNSTARTED | TS_STOPPED)) { if (ist(in) & TS_UNSTARTED) FLD(in, off_state, u32) |= 128; pthread_mutex_unlock(&join_lock); return; }
    ClrThread *x = live(in); if (x && x != t && ist(in) & 64) { pthread_mutex_unlock(&join_lock); clr_throw_new(t, "System.Threading", "ThreadStateException", "Thread is suspended; attempting to abort."); }
    if (x) { x->abort_state = st; if (!atomic_load(&x->aborting)) { FLD(in, off_state, u32) |= 128; atomic_fetch_or(&x->pend, 1); } } else { FLD(in, off_state, u32) |= 128; FLD(in, fld_off(K.ithread, "abort_exc"), Object *) = st; FLD(in, fld_off(K.ithread, "interruption_requested"), i32) = 1; } pthread_mutex_unlock(&join_lock);
    if (x == t) abort_now(t); if (x) kick(t, in, 30, 1);
}
IC(th_reset) { if (!atomic_load(&t->aborting) && !(atomic_load(&t->pend) & 1)) clr_throw_new(t, "System.Threading", "ThreadStateException", "Unable to reset abort because no abort was requested."); atomic_store(&t->aborting, 0); atomic_fetch_and(&t->pend, ~1u); t->abort_state = NULL; pthread_mutex_lock(&join_lock); FLD(t->internal, off_state, u32) &= ~128u; pthread_mutex_unlock(&join_lock); }
IC(th_abstate) { RET(Object *, t->abort_state); }
IC(th_susp) {
    Object *volatile in = FLD(A(Object *, 0), off_internal, Object *); pthread_mutex_lock(&join_lock); ClrThread *x = live(in); while (!x && in && !(ist(in) & (TS_UNSTARTED | TS_STOPPED))) { pthread_mutex_unlock(&join_lock); gc_leave(t); usleep(100); gc_enter(t); pthread_mutex_lock(&join_lock); x = live(in); } // vừa Start, chưa kịp gắn
    if (!x || ist(in) & (TS_UNSTARTED | TS_STOPPED)) { pthread_mutex_unlock(&join_lock); clr_throw_new(t, "System.Threading", "ThreadStateException", "Thread is not running; it cannot be suspended."); }
    FLD(in, off_state, u32) |= 2; atomic_fetch_or(&x->pend, 2); pthread_mutex_unlock(&join_lock); if (x == t) { clr_pend(t); return; }
    gc_leave(t); pthread_mutex_lock(&join_lock); struct timespec until; deadline(&until, 1000); while ((x = live(in)) && !(ist(in) & (64 | TS_STOPPED | TS_WAIT))) if (pthread_cond_timedwait(&join_cv, &join_lock, &until)) break; pthread_mutex_unlock(&join_lock); gc_enter(t);
}
IC(th_resume) {
    Object *in = FLD(A(Object *, 0), off_internal, Object *); pthread_mutex_lock(&join_lock); ClrThread *x = live(in); const bool ok = x && atomic_load(&x->pend) & 2; if (ok) { atomic_fetch_and(&x->pend, ~2u); FLD(in, off_state, u32) &= ~2u; pthread_cond_broadcast(&susp_cv); } pthread_mutex_unlock(&join_lock);
    if (!ok) clr_throw_new(t, "System.Threading", "ThreadStateException", "Thread has not been started, or is dead.");
}

// ---- bể luồng ----
static pthread_mutex_t tp_m = PTHREAD_MUTEX_INITIALIZER; static pthread_cond_t tp_cv = PTHREAD_COND_INITIALIZER; static i64 tp_total; static i32 tp_want, tp_idle, tp_n, tp_min, tp_max = 32767, tp_iomin, tp_iomax = 1000; static bool tp_gate; static u64 tp_progress;
typedef struct TpJob { struct TpJob *next; void (*fn)(ClrThread *, void *); void *arg; } TpJob; static TpJob *tp_jobs, **tp_tail = &tp_jobs;
static void tp_work(void *x) {
    (void)x; ClrThread *t = clr_attach(&self->cpu); t->pool = true; FLD(t->internal, off_pool, u8) = 1; FLD(t->internal, off_state, u32) = TS_BACKGROUND; FLD(t->internal, off_apart, u8) = 1; com_enter(t);
    static Method *cb; if (!cb) cb = cls_method(cls_get("System.Threading", "_ThreadPoolWaitCallback"), "PerformWaitCallback", 0);
    gc_leave(t); pthread_mutex_lock(&tp_m);
    for (;;) {
        if (!tp_want && !tp_jobs) { struct timespec s; clock_gettime(CLOCK_REALTIME, &s); s.tv_sec += 20; tp_idle++; int e = 0; while (!tp_want && !tp_jobs && !e) e = pthread_cond_timedwait(&tp_cv, &tp_m, &s); tp_idle--; if (e && !tp_want && !tp_jobs) break; }
        TpJob *j = tp_jobs; if (j) { if (!(tp_jobs = j->next)) tp_tail = &tp_jobs; } else tp_want--;
        tp_progress++; pthread_mutex_unlock(&tp_m); gc_enter(t);
        if (j) { j->fn(t, j->arg); free(j); } else { u64 v = 0; Object *e = clr_invoke_catch(t, cb, NULL, &v); if (e && !tp_quiet(e)) clr_unhandled(t, e); }
        pthread_mutex_lock(&join_lock); { const u32 w = ist(t->internal); FLD(t->internal, off_state, u32) = TS_BACKGROUND; bg_change(t->internal, w); } pthread_mutex_unlock(&join_lock); { static u32 on, ol; if (!on) { on = fld_off(K.ithread, "name_chars"); ol = fld_off(K.ithread, "name_length"); } u16 *q = FLD(t->internal, on, u16 *); if (q) { free(q); FLD(t->internal, on, u16 *) = NULL; FLD(t->internal, ol, i32) = 0; } } // tên chỉ giữ trong một việc
        gc_leave(t); pthread_mutex_lock(&tp_m);
    }
    tp_n--; pthread_mutex_unlock(&tp_m); gc_enter(t); thread_free_(t);
}
static void tp_gate_loop(void *x) { // mọi luồng đều bận mà việc vẫn chờ: thêm dần luồng
    (void)x; u64 seen = 0;
    for (;;) { usleep(100000); pthread_mutex_lock(&tp_m); const bool stuck = (tp_want || tp_jobs) && !tp_idle && tp_progress == seen && tp_n < tp_max; seen = tp_progress; if (stuck) tp_n++; pthread_mutex_unlock(&tp_m); if (stuck) thread_start_host(tp_work, NULL); }
}
static void tp_kick(void) { // giữ tp_m; nhả ra khi về
    bool start = false, gate = false; if (tp_want + (tp_jobs != NULL) > tp_idle && tp_n < tp_min) { tp_n++; start = true; } else pthread_cond_signal(&tp_cv);
    if (!tp_gate) gate = tp_gate = true;
    pthread_mutex_unlock(&tp_m); if (start) thread_start_host(tp_work, NULL); if (gate) thread_start_host(tp_gate_loop, NULL);
}
void tp_run(void (*fn)(ClrThread *, void *), void *arg); void tp_run(void (*fn)(ClrThread *, void *), void *arg) { TpJob *j = calloc(1, sizeof *j); j->fn = fn; j->arg = arg; pthread_mutex_lock(&tp_m); *tp_tail = j; tp_tail = &j->next; tp_kick(); }
static void tp_dom_job(ClrThread *t, void *arg) { static Method *cb; if (!cb) cb = cls_method(cls_get("System.Threading", "_ThreadPoolWaitCallback"), "PerformWaitCallback", 0); Dom *d = arg; if (d->dead) return; t->dom = d; u64 v = 0; Object *e = clr_invoke_catch(t, cb, NULL, &v); if (e && !tp_quiet(e)) clr_unhandled(t, e); atomic_store(&t->aborting, 0); t->dom = NULL; }
// ---- FileSystemWatcher: Mono chỉ quét thư mục mỗi 0,75 giây và đưa cả đường dẫn vào Name. Ở đây dùng ReadDirectoryChangesW như .NET ----
static Image *fw_class_im(Object *o) { Class *c = o->cls; while (c->parent && strcmp(c->name, "FileSystemWatcher")) c = c->parent; return c->im; }
typedef struct Watch { struct Watch *next; u64 obj, dir, stop, ready; } Watch; static Watch *fw_list; static pthread_mutex_t fw_m = PTHREAD_MUTEX_INITIALIZER;
static Object *fw_make(ClrThread *t, Image *im, const char *cls, int n, const u64 *a) { // a[0] để trống cho this
    Class *c = image_find(im, "System.IO", cls); cls_ready(c); Object *volatile o = obj_new(t, c); u64 v[6] = { (u64)o }; memcpy(v + 1, a, 8 * (size_t)n); return clr_invoke_catch(t, cls_method(c, ".ctor", n), v, NULL) ? NULL : o;
}
static void fw_event(ClrThread *t, Object *volatile o, const char *fn, Object *volatile ev) { if (!ev) return; Class *c = image_find(fw_class_im(o), "System.IO", "FileSystemWatcher"); Object *x = clr_invoke_catch(t, cls_method(c, fn, 1), (u64[]){ (u64)o, (u64)ev }, NULL); if (x && !tp_quiet(x)) clr_unhandled(t, x); }
static bool fw_match(ClrThread *t, Object *volatile o, Class *c, String *name) {
    i32 k = name->len; while (k > 0 && name->ch[k - 1] != '\\') k--; Object *volatile leaf = &str_u16(t, name->ch + k, name->len - k)->o; u64 p = 0, r = 0;
    if (clr_invoke_catch(t, cls_method(c, "get_Pattern", 0), (u64[]){ (u64)o }, &p) || !p) return true;
    return !clr_invoke_catch(t, cls_method(((Object *)p)->cls, "IsMatch", 2), (u64[]){ p, (u64)leaf, 1 }, &r) && (r & 0xff);
}
static void fw_loop(void *arg) {
    Watch *w = arg; ClrThread *t = clr_attach(&self->cpu); com_enter(t); Object *volatile o = gch_get(w->obj); Image *im = fw_class_im(o); Class *c = image_find(im, "System.IO", "FileSystemWatcher");
    Object *volatile old = NULL; bool oldhit = false; const u32 size = (u32)FLD(o, fld_off(c, "internalBufferSize"), i32); u8 *buf = malloc(size); bool first = true;
    for (;;) {
        struct { u64 st, n, off, ev; } ov = { .ev = WIN("kernel32", CreateEventW, 0, 1, 0, 0) }; u32 got = 0; const u32 sub = FLD(o, fld_off(c, "includeSubdirectories"), u8), flt = FLD(o, fld_off(c, "notifyFilter"), u32);
        const bool ok = (u32)WIN("kernel32", ReadDirectoryChangesW, w->dir, (u64)buf, size, sub, flt, 0, (u64)&ov, 0) != 0; if (first) { WIN("kernel32", SetEvent, w->ready); first = false; }
        u64 hs[2] = { w->stop, ov.ev }; const u32 r = ok ? (u32)WIN("kernel32", WaitForMultipleObjects, 2, (u64)hs, 0, 0xffffffffu) : 0;
        if (ok && r != 1) WIN("kernel32", CancelIoEx, w->dir, (u64)&ov);
        const bool done = ok && (u32)WIN("kernel32", GetOverlappedResult, w->dir, (u64)&ov, (u64)&got, 1) != 0; WIN("kernel32", CloseHandle, ov.ev); if (r != 1) break;
        if (!done) continue;
        if (!got) { Object *volatile m = &str_utf8(t, "Too many changes at once in directory.")->o; Object *volatile x = fw_make(t, im, "InternalBufferOverflowException", 1, (u64[]){ (u64)m }); fw_event(t, o, "OnError", fw_make(t, im, "ErrorEventArgs", 1, (u64[]){ (u64)x })); continue; }
        for (u8 *p = buf;;) {
            const u32 next = *(u32 *)p, act = *(u32 *)(p + 4), nb = *(u32 *)(p + 8); Object *volatile name = &str_u16(t, (u16 *)(p + 12), (i32)(nb / 2))->o; const bool hit = fw_match(t, o, c, (String *)name); String *dir = FLD(o, fld_off(c, "path"), String *);
            if (FLD(o, fld_off(c, "waiting"), u8)) { if (hit) clr_invoke_catch(t, cls_method(image_find(im, "System.IO", "DefaultWatcher"), "DispatchEvents", 3), (u64[]){ (u64)o, act, (u64)name }, NULL); } // WaitForChanged
            if (act == 4) { old = name; oldhit = hit; }
            else if (act == 5) { if (hit || oldhit) fw_event(t, o, "OnRenamed", fw_make(t, im, "RenamedEventArgs", 4, (u64[]){ 8, (u64)dir, (u64)name, (u64)old })); old = NULL; oldhit = false; }
            else if (hit && act >= 1 && act <= 3) { static const char *const fn[] = { "OnCreated", "OnDeleted", "OnChanged" }; static const u8 ty[] = { 1, 2, 4 }; fw_event(t, o, fn[act - 1], fw_make(t, im, "FileSystemEventArgs", 3, (u64[]){ ty[act - 1], (u64)dir, (u64)name })); }
            if (!next) break; p += next;
        }
    }
    WIN("kernel32", CloseHandle, w->dir); WIN("kernel32", CloseHandle, w->stop); WIN("kernel32", CloseHandle, w->ready); gch_free(w->obj); free(buf); free(w); thread_free_(t);
}
IC(fw_start) {
    Object *volatile o = A(Object *, 1); Class *c = image_find(fw_class_im(o), "System.IO", "FileSystemWatcher"); u64 fp = 0; Object *x = clr_invoke_catch(t, cls_method(c, "get_FullPath", 0), (u64[]){ (u64)o }, &fp); if (x) clr_throw(t, x);
    const u64 h = WIN("kernel32", CreateFileW, (u64)((String *)fp)->ch, 1, 7, 0, 3, 0x42000000, 0);
    if (h == ~0ull) { char b[1000]; w2a(((String *)fp)->ch, -1, b, sizeof b); clr_throw_new(t, "System.IO", "FileNotFoundException", "Error reading the %s directory.", b); }
    Watch *w = calloc(1, sizeof *w); w->dir = h; w->stop = WIN("kernel32", CreateEventW, 0, 1, 0, 0); w->ready = WIN("kernel32", CreateEventW, 0, 1, 0, 0); w->obj = gch_new(o, 2); u64 rd = 0; WIN("kernel32", DuplicateHandle, ~0ull, w->ready, ~0ull, (u64)&rd, 0, 0, 2);
    pthread_mutex_lock(&fw_m); w->next = fw_list; fw_list = w; pthread_mutex_unlock(&fw_m);
    if (!thread_start_host(fw_loop, w)) clr_throw_new(t, "System", "OutOfMemoryException", "Failed to create a thread."); WIN("kernel32", WaitForSingleObject, rd, 0xffffffffu); WIN("kernel32", CloseHandle, rd);
}
IC(fw_stop) { Object *o = A(Object *, 1); Watch *w = NULL; pthread_mutex_lock(&fw_m); for (Watch **p = &fw_list; *p; p = &(*p)->next) if (gch_get((*p)->obj) == o) { w = *p; *p = w->next; break; } const u64 ev = w ? w->stop : 0; pthread_mutex_unlock(&fw_m); if (ev) WIN("kernel32", SetEvent, ev); }

IC(tp_request) { if (t->dom) { tp_run(tp_dom_job, t->dom); RET(i32, 1); return; } pthread_mutex_lock(&tp_m); tp_want++; tp_kick(); RET(i32, 1); }
IC(tp_getmin) { *A(i32 *, 0) = tp_min; *A(i32 *, 1) = tp_iomin; } IC(tp_getmax) { *A(i32 *, 0) = tp_max; *A(i32 *, 1) = tp_iomax; }
IC(tp_setmin) { const i32 w = A(i32, 0), i = A(i32, 1); if (w <= 0 || w > tp_max || i <= 0 || i > tp_iomax) { RET(i32, 0); return; } tp_min = w; tp_iomin = i; RET(i32, 1); }
IC(tp_setmax) { const i32 w = A(i32, 0), i = A(i32, 1); const i32 nc = (i32)sysconf(_SC_NPROCESSORS_ONLN); if (w < tp_min || w < nc || i < tp_iomin || i < nc) { RET(i32, 0); return; } tp_max = w > 32767 ? 32767 : w; tp_iomax = i > 32767 ? 32767 : i; RET(i32, 1); }
IC(tp_queued) { __atomic_add_fetch(&tp_total, 1, __ATOMIC_RELAXED); }
i64 tp_threads(void) { return tp_n; }
i64 tp_done_count(void) { return tp_total; }
IC(tp_avail) { { const i32 k = tp_max - (tp_n - tp_idle); *A(i32 *, 0) = k > 0 ? k : 0; } *A(i32 *, 1) = tp_iomax; }

// ---- chờ, sự kiện, mutex: qua kernel32 của engine ----
IC(wh_wait) { if (wake(t)) interrupted(t);
    u64 h = A(u64, 0), wide_[64]; const i32 n = A(i32, 1); if (PTR32) { if (n > 64) clr_throw_new(t, "System", "NotSupportedException", "The number of WaitHandles must be less than or equal to 64."); for (i32 i = 0; i < n; i++) wide_[i] = (u64)(i64)((i32 *)h)[i]; h = (u64)wide_; }
    const i32 all = A(i32, 2), ms = A(i32, 3); if (all) for (i32 i = 0; i < n; i++) for (i32 k = 0; k < i; k++) if (((u64 *)h)[i] == ((u64 *)h)[k]) clr_throw_new(t, "System", "DuplicateWaitObjectException", "Duplicate objects in argument."); struct timespec until, now; if (ms > 0) deadline(&until, ms); u32 v; i64 left = ms;
    while ((v = (u32)WIN("kernel32", WaitForMultipleObjectsEx, (u64)n, h, (u64)all, (u32)left, 1)) == 0xc0) { if (wake(t)) interrupted(t); if (ms > 0) { clock_gettime(CLOCK_MONOTONIC, &now); left = (until.tv_sec - now.tv_sec) * 1000 + (until.tv_nsec - now.tv_nsec) / 1000000; if (left < 0) left = 0; } }
    i32 o; if (v == 0x102) o = 0x102; else if (v >= 0x80 && v < 0x80u + (u32)n) o = (i32)v; else if (v == 0xc0) o = 0xc0; else if (v == 0xffffffff) { if (t->last_err == 6) clr_throw_new(t, "System", "ObjectDisposedException", "Safe handle has been closed"); o = -1; } else o = (i32)v;
    RET(i32, o);
}
IC(wh_signalwait) { const u32 v = (u32)WIN("kernel32", SignalObjectAndWait, A(u64, 0), A(u64, 1), (u32)A(i32, 2), 0); RET(i32, (i32)v); }
static u64 wname(const u16 *p, i32 n, u16 *b, int cap) { if (!p || n <= 0) return 0; if (n >= cap) n = cap - 1; memcpy(b, p, 2 * (size_t)n); b[n] = 0; return (u64)b; }
IC(ev_create) { u16 b[300]; i32 *e = A(i32 *, 4); const u64 h = WIN("kernel32", CreateEventW, 0, A(u8, 0), A(u8, 1), wname(A(u16 *, 2), A(i32, 3), b, 300)); *e = (i32)t->last_err; RET(u64, h); }
IC(ev_open) { u16 b[300]; i32 *e = A(i32 *, 3); const u64 h = WIN("kernel32", OpenEventW, A(u32, 2), 0, wname(A(u16 *, 0), A(i32, 1), b, 300)); *e = h ? 0 : (i32)t->last_err; RET(u64, h); }
IC(ev_set) { RET(i32, WIN("kernel32", SetEvent, A(u64, 0)) != 0); } IC(ev_reset) { RET(i32, WIN("kernel32", ResetEvent, A(u64, 0)) != 0); } IC(ev_close) { WIN("kernel32", CloseHandle, A(u64, 0)); }
IC(mx_create) { u16 b[300]; const i32 own = A(u8, 0); u8 *made = A(u8 *, 3); const u64 h = WIN("kernel32", CreateMutexW, 0, (u64)own, wname(A(u16 *, 1), A(i32, 2), b, 300)); *made = t->last_err != 183; if (own && t->last_err == 183) *made = 0; RET(u64, h); }
IC(mx_open) { u16 b[300]; i32 *e = A(i32 *, 3); const u64 h = WIN("kernel32", OpenMutexW, A(u32, 2), 0, wname(A(u16 *, 0), A(i32, 1), b, 300)); *e = h ? 0 : (i32)t->last_err; RET(u64, h); }
IC(mx_release) { RET(i32, WIN("kernel32", ReleaseMutex, A(u64, 0)) != 0); }
IC(ti_mono) { struct timespec s; clock_gettime(CLOCK_MONOTONIC, &s); RET(i64, (i64)s.tv_sec * 10000000 + s.tv_nsec / 100); }

// ---- Environment, AppDomain, DateTime ----
static i32 exit_code; static bool exiting; static Object *domain, *dom_setup; static Array *dom_data;
IC(en_exitget) { RET(i32, exit_code); } IC(en_exitset) { exit_code = A(i32, 0); } IC(en_exit) { clr_exit(t, (u32)A(i32, 0)); } IC(en_shut) { RET(i32, exiting); }
IC(en_machine) { u16 b[64]; u32 n = 64; RET(String *, WIN("kernel32", GetComputerNameW, (u64)b, (u64)&n) ? str_u16(t, b, (i32)n) : str_utf8(t, "PC")); }
IC(en_user) { u16 b[256]; u32 n = 256; RET(String *, WIN("advapi32", GetUserNameW, (u64)b, (u64)&n) && n ? str_u16(t, b, (i32)n - 1) : str_utf8(t, "user")); }
IC(en_nl) { RET(String *, str_utf8(t, "\r\n")); }
IC(en_plat) { RET(i32, 2); } // Win32NT
// .NET Framework hỏi GetVersionEx: exe không khai supportedOS Windows 10 trong manifest thì nhận 6.2.9200, có khai thì nhận bản thật
IC(en_osver) { u32 v[80] = { 284 }; WIN("kernel32", GetVersionExW, (u64)v); char b[64]; snprintf(b, sizeof b, "%u.%u.%u.0", v[1], v[2], v[3]); RET(String *, str_utf8(t, b)); }
IC(en_tick) { RET(i32, (i32)WIN("kernel32", GetTickCount, 0)); }
IC(en_args) { Array *volatile v = arr_new(t, K.a_string, g_argc); for (int i = 0; i < g_argc; i++) { String *s = str_utf8(t, g_argv[i]); ARR(v, String *)[i] = s; } RET(Array *, v); }
IC(en_getvar) { const char *nm = A(char *, 0); u16 w[512]; a2w(nm, -1, w, 512); u16 *b = malloc(65536); const u32 n = (u32)WIN("kernel32", GetEnvironmentVariableW, (u64)w, (u64)b, 32767); String *s = n || !t->last_err ? str_u16(t, b, (i32)n) : NULL; free(b); RET(String *, s); }
IC(en_setvar) { const u16 *n = A(u16 *, 0), *v = A(u16 *, 2); const i32 nl = A(i32, 1), vl = A(i32, 3); u16 *w = calloc((size_t)nl + (size_t)(vl > 0 ? vl : 0) + 2, 2); memcpy(w, n, 2 * (size_t)nl); u16 *x = w + nl + 1; if (v && vl > 0) memcpy(x, v, 2 * (size_t)vl); WIN("kernel32", SetEnvironmentVariableW, (u64)w, v && vl > 0 && *v ? (u64)x : 0); free(w); }
IC(en_vars) {
    const u16 *b = (const u16 *)WIN("kernel32", GetEnvironmentStringsW, 0); i32 n = 0; for (const u16 *p = b; *p; p += wlen(p) + 1) if (*p != '=') n++;
    Array *volatile v = arr_new(t, K.a_string, n); n = 0; for (const u16 *p = b; *p; p += wlen(p) + 1) if (*p != '=') { i32 k = 0; while (p[k] && p[k] != '=') k++; String *s = str_u16(t, p, k); ARR(v, String *)[n++] = s; } WIN("kernel32", FreeEnvironmentStringsW, (u64)b); RET(Array *, v);
}
IC(en_folder) { u16 b[300] = { 0 }; WIN("shell32", SHGetFolderPathW, 0, (u32)A(i32, 0), 0, 0, (u64)b); RET(String *, str_u16(t, b, (i32)wlen(b))); }
#include "nt_obj.h"
void con_err(ClrThread *t, const char *s); void con_err(ClrThread *t, const char *s) { // ra luồng lỗi của chương trình (có thể đã chuyển hướng); không có thì ra stderr của máy
    fflush(stdout); fflush(stderr); const u64 h = WIN("kernel32", GetStdHandle, (u32)-12); u32 n = (u32)strlen(s), k = 0;
    while (h && h != ~0ull && n) { if (!(u32)WIN("kernel32", WriteFile, h, (u64)s, n, (u64)&k, 0) || !k) break; s += k; n -= k; }
    if (n) fwrite(s, 1, n, stderr);
}
static void diag_frames(ClrThread *t, bool stale, void (*out)(ClrThread *, const char *)) { // stale: khung trên cùng chưa ghi lại vị trí lệnh
    int n = 0; for (Frame *f = t->fr; f > t->frames && n < 200; f--) { Method *w; u32 in = ~0u, il; if (!f->m || !f->m->cls || f->m->is_icall || f->m->cls->is_dlg) continue;
        while (frame_step(f->m, (u32)(f->ip - f->m->ins), &in, &w, &il) && n++ < 200) {
            extern size_t frame_text(Method *, char *, size_t); char b[4096]; frame_text(w, b, sizeof b); out(t, b); const char *fl; u32 ln, co; if (!stale && pdb_line(w, il, &fl, &ln, &co)) { snprintf(b, sizeof b, " in %s:line %u", fl, ln); out(t, b); } out(t, "\n"); }
        stale = false; }
}
static void out_host(ClrThread *t, const char *s) { (void)t; fputs(s, stderr); }
bool clr_fatal(u32 code); bool clr_fatal(u32 code) { // lỗi bộ nhớ ngoài ý muốn trong mã .NET hay trong DLL nó gọi: .NET Framework không cho bắt, in rồi dừng
    static _Atomic int once; ClrThread *t = clr_self; if (!t || !t->fr || atomic_exchange(&once, 1)) return false;
    const bool stale = !atomic_load(&t->native); if (!stale) gc_enter(t);
    con_err(t, code == 0xC00000FDu ? "\nProcess is terminated due to StackOverflowException.\n" : code == 0xC0000005u ? "\nUnhandled Exception: System.AccessViolationException: Attempted to read or write protected memory. This is often an indication that other memory is corrupt.\n" : "\nUnhandled Exception: System.Runtime.InteropServices.SEHException: External component has thrown an exception.\n");
    if (code != 0xC00000FDu) diag_frames(t, stale, con_err); return true;
}
void clr_native_exc(u32 code); void clr_native_exc(u32 code) { // ngoại lệ Windows từ mã mà .NET gọi, không handler nào của mã đó nhận: thành ngoại lệ .NET. Trở về nghĩa là không đổi được
    ClrThread *t = clr_self; if (!t || !t->fr || !t->act || code == 0xC0000005u || code == 0xC00000FDu || code == 0x80000003u) return;
    if (atomic_load(&t->native)) gc_enter(t);
    const char *n = code == 0xC0000094u || code == 0xC000008Eu ? "DivideByZeroException" : code == 0xC0000095u || code == 0xC0000091u ? "OverflowException" : code == 0xC0000017u ? "OutOfMemoryException" : NULL;
    extern _Noreturn void throw_hard(ClrThread *, Object *, u32); throw_hard(t, n ? clr_exc_new(t, "System", n, NULL) : clr_exc_new(t, "System.Runtime.InteropServices", "SEHException", NULL), code);
}
IC(en_failfast) { // Windows chỉ ghi vào nhật ký sự kiện; ở đây chỗ duy nhất có thể xem là stderr của máy
    char *m = str_c(A(String *, 0)); if (!start_info.captured_stderr) { fprintf(stderr, "vigil-clr: Environment.FailFast: %s\n", m ? m : ""); diag_frames(t, false, out_host); } process_exit(0x80131623u);
}
IC(en_ncpu) { RET(i32, (i32)sysconf(_SC_NPROCESSORS_ONLN)); }
IC(en_page) { RET(i32, 4096); }
IC(en_drives) { const u32 m = (u32)WIN("kernel32", GetLogicalDrives, 0); Array *volatile v = arr_new(t, K.a_string, __builtin_popcount(m)); int n = 0; for (int i = 0; i < 26; i++) if (m >> i & 1) { char b[4] = { (char)('A' + i), ':', '\\', 0 }; String *s = str_utf8(t, b); ARR(v, String *)[n++] = s; } RET(Array *, v); }
IC(en_config) { RET(String *, str_utf8(t, "C:\\windows\\mono\\mono-2.0\\etc\\mono\\4.5\\machine.config")); }
IC(en_gac) { RET(String *, str_utf8(t, "C:\\windows\\mono\\mono-2.0\\lib\\mono\\gac")); }
IC(en_home) { u16 b[300]; a2w("USERPROFILE", -1, b, 300); u16 o[300]; const u32 n = (u32)WIN("kernel32", GetEnvironmentVariableW, (u64)b, (u64)o, 300); RET(String *, str_u16(t, o, (i32)n)); }
IC(dt_now) { u64 ft = 0; WIN("kernel32", GetSystemTimeAsFileTime, (u64)&ft); RET(i64, (i64)ft); }
IC(pid_) { RET(i32, (i32)WIN("kernel32", GetCurrentProcessId, 0)); }
static char *exe_dir(char *b, size_t n) { snprintf(b, n, "%s", main_module->path); char *s = strrchr(b, '\\'); if (s) s[1] = 0; return b; }
static Dom *ad_dom(Object *ad) { return ad ? FLD(ad, fld_off(K.appdomain, "_mono_app_domain"), Dom *) : NULL; }
IC(ad_setup) {
    { Dom *d = ad_dom(A(Object *, 0)); if (d) { RET(Object *, d->setup); return; } }
    if (!dom_setup) {
        Class *c = cls_get("System", "AppDomainSetup"); Object *volatile o = obj_new(t, c); char b[1100]; String *s = str_utf8(t, exe_dir(b, sizeof b)); FLD(o, fld_off(c, "application_base"), String *) = s; snprintf(b, sizeof b, "%s.config", main_module->path); s = str_utf8(t, b); FLD(o, fld_off(c, "configuration_file"), String *) = s;
        const char *n = strrchr(main_module->path, '\\'); s = str_utf8(t, n ? n + 1 : main_module->path); FLD(o, fld_off(c, "application_name"), String *) = s; dom_setup = o; gc_root(&dom_setup);
    }
    RET(Object *, dom_setup);
}
void ad_name0(ClrThread *t, u8 *a, void *r); void ad_name0(ClrThread *t, u8 *a, void *r) { (void)a; const char *n = strrchr(main_module->path, '\\'); RET(String *, str_utf8(t, n ? n + 1 : main_module->path)); }
static i32 data_at(Array *dom_data, String *k) { if (dom_data) for (i32 i = 0; i < dom_data->len; i += 2) { String *s = ARR(dom_data, String *)[i]; if (s && s->len == k->len && !memcmp(s->ch, k->ch, 2 * (size_t)k->len)) return i; } return -1; }
IC(ad_get) { String *k = A(String *, 1); if (!k) throw_argnull(t, "name"); char *n = str_c(k); Object *v = NULL; Dom *const d = ad_dom(A(Object *, 0)); Array *const da = d ? d->data : dom_data; const i32 i = data_at(da, k); if (i >= 0) v = ARR(da, Object *)[i + 1]; else if (d && (!strcmp(n, "APPBASE") || !strcmp(n, "APP_CONFIG_FILE")) && d->setup) v = FLD(d->setup, fld_off(d->setup->cls, n[3] == 'B' ? "application_base" : "configuration_file"), Object *); else if (!strcmp(n, "APPBASE")) { char b[1100]; v = &str_utf8(t, exe_dir(b, sizeof b))->o; } else if (!strcmp(n, "APP_CONFIG_FILE")) { char b[1100]; snprintf(b, sizeof b, "%s.config", main_module->path); v = &str_utf8(t, b)->o; } free(n); RET(Object *, v); }
IC(ad_set) { String *volatile k = A(String *, 1); Object *volatile v = A(Object *, 2); Dom *const d = ad_dom(A(Object *, 0)); Array **const p = d ? &d->data : &dom_data; if (!k) throw_argnull(t, "name"); i32 i = data_at(*p, k); if (i < 0) { const i32 n = *p ? (*p)->len : 0; Array *x = arr_new(t, K.a_object, n + 2); if (n) memcpy(x->data, (*p)->data, 8 * (size_t)n); static bool on; if (!d && !on) { on = true; gc_root(&dom_data); } *p = x; i = n; ARR(x, String *)[i] = k; } ARR(*p, Object *)[i + 1] = v; }
static bool raise_on(ClrThread *t, Object *ad, const char *field, Object *arg) { Object *d = ad ? FLD(ad, fld_off(K.appdomain, field), Object *) : NULL; if (!d) return false; cls_members(d->cls); Object *x = clr_invoke_catch(t, d->cls->invoke, (u64[]){ (u64)d, (u64)ad, (u64)arg }, NULL); (void)x; return true; }
static bool raise_event(ClrThread *t, const char *field, Object *arg) { return raise_on(t, domain, field, arg); }
extern void clr_prof_report(void); void clr_exit(ClrThread *t, u32 code) { clr_jit_report(); clr_prof_report();
    if (!exiting) { exiting = true; exit_code = (i32)code; Class *c = cls_get("System", "EventArgs"); cls_init(t, c); raise_event(t, "ProcessExit", *(Object **)static_addr(t, cls_field(c, "Empty"))); code = (u32)exit_code; }
    fflush(stdout); process_exit(code);
}
void clr_unhandled(ClrThread *t, Object *exc) {
    static __thread int nest; if (nest++) { fprintf(stderr, "vigil-clr: lỗi khi báo ngoại lệ %s\n", exc->cls->name); process_exit(0xE0434352u); }
    Object *volatile x = exc; t->depth = 0;
    if (t->main && !strcmp(exc->cls->name, "ThreadAbortException")) { gc_leave(t); pthread_mutex_lock(&join_lock); while (atomic_load(&foreground) > 0) pthread_cond_wait(&join_cv, &join_lock); pthread_mutex_unlock(&join_lock); gc_enter(t); clr_exit(t, (u32)exit_code); }
    Class *ac = cls_get("System", "UnhandledExceptionEventArgs"); Object *volatile ea = obj_new(t, ac);
    if (!clr_invoke_catch(t, cls_method(ac, ".ctor", 2), (u64[]){ (u64)ea, (u64)x, 1 }, NULL)) { // domain đang chạy trước, rồi tới domain mặc định
        Dom *const d = t->dom; if (d) raise_on(t, d->ad, "UnhandledException", ea); t->dom = NULL; raise_event(t, "UnhandledException", ea); t->dom = d; }
    u64 s = 0; Object *e = clr_invoke_catch(t, vt_find(x->cls, cls_method(K.object, "ToString", 0)), (u64[]){ (u64)x }, &s);
    char *m = e || !s ? NULL : str_c((String *)s); if (!m) { m = malloc(600); cls_fullname(x->cls, m, 600, 0); }
    con_err(t, "\nUnhandled Exception: "); con_err(t, m); con_err(t, "\n");
    process_exit(t->hw_exc && t->hw_exc == x ? t->hw_code : 0xE0434352u);
}
IC(ad_unh) { raise_event(t, "UnhandledException", A(Object *, 1)); }

// ---- Enum, ValueType, Delegate ----
static i64 raw_of(Class *e, const void *p) { switch (e->st) { case S_I1: return *(const i8 *)p; case S_U1: return *(const u8 *)p; case S_I2: return *(const i16 *)p; case S_U2: return *(const u16 *)p; case S_I4: case S_IP: return *(const i32 *)p; case S_U4: return *(const u32 *)p; default: return *(const i64 *)p; } }
static bool is_uns(Class *c) { const u8 e = c->is_enum ? c->elem->et : c->et; return e == ET_U1 || e == ET_U2 || e == ET_U4 || e == ET_U8 || e == ET_CHAR || e == ET_BOOLEAN || e == ET_U; }
IC(e_cmp) { Object *x = A(Object *, 0), *y = A(Object *, 1); if (!x) throw_nre(t); if (!y) { RET(i32, 1); return; } if (x->cls != y->cls) { RET(i32, 2); return; } const i64 p = raw_of(x->cls, x + 1), q = raw_of(y->cls, y + 1); RET(i32, p == q ? 0 : is_uns(x->cls) ? ((u64)p < (u64)q ? -1 : 1) : p < q ? -1 : 1); }
IC(e_under) { Class *c = type_arg(t, A(Object *, 0), "enumType"); cls_layout(c); if (!c->is_enum || !c->elem) throw_argp(t, "enumType", "Type provided must be an Enum."); RET(Object *, type_object(t, c->elem)); }
static u64 const_raw(Image *im, u32 row) { const u8 et = (u8)md(im, T_CONSTANT, row, 0); const u8 *p = md_blob(im, md(im, T_CONSTANT, row, 2), NULL); switch (et) { case ET_I1: return (u64)(i64)*(const i8 *)p; case ET_BOOLEAN: case ET_U1: return *p; case ET_I2: { i16 v; memcpy(&v, p, 2); return (u64)(i64)v; } case ET_CHAR: case ET_U2: { u16 v; memcpy(&v, p, 2); return v; } case ET_I4: { i32 v; memcpy(&v, p, 4); return (u64)(i64)v; } case ET_U4: { u32 v; memcpy(&v, p, 4); return v; } case ET_I8: case ET_U8: { u64 v; memcpy(&v, p, 8); return v; } } return 0; }
IC(e_values) {
    Class *c = type_arg(t, A(Object *, 0), "enumType"); if (!c->is_enum) throw_argp(t, "enumType", "Type provided must be an Enum."); Object **ov = A(Object **, 1), **on = A(Object **, 2); cls_layout(c); i32 n = 0; for (u32 i = 0; i < c->nfields; i++) if (c->fields[i].flags & F_LITERAL) n++;
    Array *volatile v = arr_new(t, cls_array(K.u8_), n), *volatile s = arr_new(t, K.a_string, n); n = 0; bool sorted = true;
    for (u32 i = 0; i < c->nfields; i++) if (c->fields[i].flags & F_LITERAL) { const u32 k = md_find(c->im, T_CONSTANT, 1, c->fields[i].row << 2); ARR(v, u64)[n] = k ? const_raw(c->im, k) : 0; if (n && ARR(v, u64)[n] < ARR(v, u64)[n - 1]) sorted = false; String *q = str_utf8(t, c->fields[i].name); ARR(s, String *)[n++] = q; }
    *ov = &v->o; *on = &s->o; RET(i32, sorted);
}
IC(e_box) { Class *c = type_arg(t, A(Object *, 0), "enumType"); const i64 v = A(i64, 1); cls_layout(c); RET(Object *, obj_box(t, c, &v)); }
IC(e_val) { Object *o = A(Object *, 0); if (!o) throw_nre(t); RET(Object *, obj_box(t, o->cls->elem, o + 1)); }
IC(e_flag) { Object *x = A(Object *, 0), *y = A(Object *, 1); const u64 q = (u64)raw_of(y->cls, y + 1); RET(i32, ((u64)raw_of(x->cls, x + 1) & q) == q); }
IC(e_hash) { Object *o = A(Object *, 0); const u8 et = o->cls->elem->et; const i64 v = raw_of(o->cls, o + 1); i32 h; switch (et) { case ET_I1: h = (i32)(v ^ v << 8); break; case ET_I2: h = (i32)((u16)v | (u32)(v << 16)); break; case ET_I8: case ET_U8: h = (i32)v ^ (i32)(v >> 32); break; default: h = (i32)v; } RET(i32, h); }
IC(v_equals) {
    Object *volatile x = A(Object *, 0), *volatile y = A(Object *, 1); Object **out = A(Object **, 2); *out = NULL; if (!x || !y || x->cls != y->cls) { RET(i32, 0); return; } Class *c = x->cls; if (c->st != S_VT) { RET(i32, !memcmp(x + 1, y + 1, c->vsize)); return; }
    i32 n = 0; for (u32 i = 0; i < c->nfields; i++) if (!(c->fields[i].flags & F_STATIC)) { Field *f = &c->fields[i]; const u8 s = f->type->st; if (s == S_REF || s == S_VT || s == S_R4 || s == S_R8) n++; else if (memcmp((u8 *)(x + 1) + f->offset, (u8 *)(y + 1) + f->offset, f->type->vsize)) { RET(i32, 0); return; } }
    if (!n) { RET(i32, 1); return; }
    Array *volatile v = arr_new(t, K.a_object, 2 * n); n = 0;
    for (u32 i = 0; i < c->nfields; i++) if (!(c->fields[i].flags & F_STATIC)) { Field *f = &c->fields[i]; const u8 s = f->type->st; if (!(s == S_REF || s == S_VT || s == S_R4 || s == S_R8)) continue; for (int k = 0; k < 2; k++) { u8 *p = (u8 *)((k ? y : x) + 1) + f->offset; Object *o = s == S_REF ? *(Object **)p : (cls_ready(f->type), obj_box(t, f->type, p)); ARR(v, Object *)[n++] = o; } }
    *out = &v->o; RET(i32, 0);
}
IC(v_hash) {
    Object *volatile x = A(Object *, 0); Object **out = A(Object **, 1); *out = NULL; if (!x) throw_nre(t); Class *c = x->cls; u32 h = (u32)((u64)c >> 6); if (c->st != S_VT) { RET(i32, (i32)(h ^ (u32)raw_of(c, x + 1))); return; }
    i32 n = 0; for (u32 i = 0; i < c->nfields; i++) if (!(c->fields[i].flags & F_STATIC)) { Field *f = &c->fields[i]; const u8 s = f->type->st; if (s == S_REF || s == S_VT || s == S_R4 || s == S_R8) n++; else h = h * 31 + (u32)raw_of(f->type, (u8 *)(x + 1) + f->offset); }
    if (n) { Array *volatile v = arr_new(t, K.a_object, n); n = 0; for (u32 i = 0; i < c->nfields; i++) if (!(c->fields[i].flags & F_STATIC)) { Field *f = &c->fields[i]; const u8 s = f->type->st; if (!(s == S_REF || s == S_VT || s == S_R4 || s == S_R8)) continue; u8 *p = (u8 *)(x + 1) + f->offset; Object *o = s == S_REF ? *(Object **)p : (cls_ready(f->type), obj_box(t, f->type, p)); ARR(v, Object *)[n++] = o; } *out = &v->o; }
    RET(i32, (i32)h);
}
IC(d_alloc) { Object *d = A(Object *, 0); RET(Object *, obj_new(t, d->cls)); }
static Method *minfo_method(Object *mi) { return FLD(mi, fld_off(mi->cls, "mhandle"), Method *); }
IC(d_create) {
    Class *c = type_arg(t, A(Object *, 0), "type"); Object *target = A(Object *, 1), *mi = A(Object *, 2); Method *m = minfo_method(mi); cls_members(c); cls_ready(c); mth_sig(m); if (m->ngargs && !m->gdef) throw_argp(t, "method", "Cannot bind to the target method because it contains unassigned generic parameters."); if (target && m->hasthis && m->flags & M_VIRTUAL && c->invoke) { mth_sig(c->invoke); if (c->invoke->nparams == m->nparams) { Method *v = vt_find(target->cls, m); if (v) m = v; } }
    Object *volatile keep = mi; Object *d = dlg_new(t, c, target, m); FLD(d, K.d_minfo, Object *) = keep; RET(Object *, d);
}
IC(d_virt) { Object *d = A(Object *, 0); Object *tg = FLD(d, K.d_target, Object *); Method *m = FLD(d, K.d_method, Method *); if (tg && m->hasthis) { Method *v = vt_find(tg->cls, m); if (v) m = v; } RET(Object *, m ? method_object(t, m, NULL) : NULL); }
IC(md_cur) { Frame *f = t->fr; while (f > t->frames && (!f->m->cls || f->m->is_icall)) f--; Method *m = f->m->gdef ? f->m->gdef : f->m; if (m->cls->gdef) m = &m->cls->gdef->methods[m - m->cls->methods]; RET(Object *, method_object(t, m, NULL)); }
IC(nf_tables) { // bảng của NumberFormatter: dựng như mono/metadata/number-formatter.h
    static u64 man[2049]; static i32 ex[2049]; static const u16 lo[] = u"0123456789abcdef", up[] = u"0123456789ABCDEF"; static i64 ten[19]; static i32 dec[100];
    LOCKED(); if (!ten[0]) { // 2^(e - 1075) = man[e] / 2^64 * 10^ex[e]
        u128 v2 = (u128)0x3f3d8b077b8e0b10ull << 64 | 0x919ca780f767b5edull; i32 k = -323; for (int e = 0; e < 2049; e++) { man[e] = (u64)(v2 >> 64); ex[e] = k; if (v2 >> 127) { v2 = v2 / 5; k++; } else v2 <<= 1; }
        for (int i = 0; i < 100; i++) dec[i] = i / 10 << 4 | i % 10; i64 v = 1; for (int i = 1; i < 19; i++) ten[i] = v *= 10; ten[0] = 1; } UNLOCK();
    if (PTR32) { static u32 at[6]; LOCKED(); if (!at[0]) { const void *p[6] = { man, ex, lo, up, ten, dec }; const size_t n[6] = { sizeof man, sizeof ex, sizeof lo, sizeof up, sizeof ten, sizeof dec }; for (int i = 6; i--;) at[i] = (u32)(u64)low_of(p[i], n[i]); } UNLOCK(); for (int i = 0; i < 6; i++) *A(u32 *, i) = at[i]; return; }
    *A(u64 **, 0) = man; *A(i32 **, 1) = ex; *A(const u16 **, 2) = lo; *A(const u16 **, 3) = up; *A(i64 **, 4) = ten; *A(i32 **, 5) = dec;
}
IC(ri_arch) { RET(String *, str_utf8(t, PTR32 ? "x86" : "x64")); } IC(ri_os) { RET(String *, str_utf8(t, "windows")); }
IC(rng_init) { RET(u64, 1); }
IC(rng_bytes) { u8 *p = A(u8 *, 1); const u64 n = A(u64, 2), h = A(u64, 0); for (u64 i = 0; i < n;) { const u32 k = n - i > 256 ? 256 : (u32)(n - i); extern int getentropy(void *, size_t); if (getentropy(p + i, k)) { RET(u64, 0); return; } i += k; } RET(u64, h); }
IC(mono_name) { RET(String *, str_utf8(t, "6.13 (Vigil)")); }

static Object *context0; // Context mặc định của remoting: cả tiến trình chỉ có một
IC(cx_get) { static Class *c; LOCKED(); if (!context0) { c = cls_get("System.Runtime.Remoting.Contexts", "Context"); cls_ready(c); context0 = gc_alloc_slow(t, c, c->size); gc_root(&context0); } UNLOCK(); RET(Object *, context0); }
IC(cx_cur) { if (t->context) { RET(Object *, t->context); return; } cx_get(t, a, r); }
IC(cx_set) { Object *n = A(Object *, 0), *old = NULL; cx_cur(t, a, &old); t->context = n && n != context0 ? n : NULL; RET(Object *, old); }
IC(ic_no) { RET(i32, 0); }
const IcEnt ic_core[] = {
    { "Mono.RuntimeMarshal::FreeAssemblyName", ic_nop }, { "System.AppDomain::InternalGetContext", cx_cur }, { "System.AppDomain::InternalGetDefaultContext", cx_get }, { "System.AppDomain::InternalSetContext", cx_set }, { "System.RuntimeType::IsWindowsRuntimeObjectType", ic_no }, { "System.RuntimeType::IsTypeExportedToWindowsRuntime", ic_no },
    { "System.Reflection.RuntimeConstructorInfo::get_core_clr_security_level", ic_crit }, { "System.Reflection.RuntimeFieldInfo::get_core_clr_security_level", ic_crit }, { "System.Reflection.RuntimeMethodInfo::get_core_clr_security_level", ic_crit }, { "System.RuntimeType::get_core_clr_security_level", ic_crit },
    { "System.Object::GetType", o_gettype }, { "System.Object::MemberwiseClone", o_clone }, { "System.Object::InternalGetHashCode", o_hash },
    { "System.String::FastAllocateString", s_alloc }, { "System.String::InternalIsInterned", s_isintern }, { "System.String::InternalIntern", s_intern },
    { "System.String::.ctor(System.Char[])", s_ctor_ca }, { "System.String::.ctor(System.ReadOnlySpan`1[System.Char])", s_ctor_span }, { "System.String::.ctor(System.Char[],System.Int32,System.Int32)", s_ctor_ca3 }, { "System.String::.ctor(System.Char*)", s_ctor_p }, { "System.String::.ctor(System.Char*,System.Int32,System.Int32)", s_ctor_p3 },
    { "System.String::.ctor(System.SByte*)", s_ctor_sb }, { "System.String::.ctor(System.SByte*,System.Int32,System.Int32)", s_ctor_sb3 }, { "System.String::.ctor(System.SByte*,System.Int32,System.Int32,System.Text.Encoding)", s_ctor_sb4 }, { "System.String::.ctor(System.Char,System.Int32)", s_ctor_rep },
    { "System.Array::GetRank", a_rank }, { "System.Array::GetLength", a_len }, { "System.Array::GetLowerBound", a_low }, { "System.Array::GetValue", a_getv }, { "System.Array::SetValue", a_setv }, { "System.Array::GetValueImpl", a_getimpl }, { "System.Array::SetValueImpl", a_setimpl },
    { "System.Array::FastCopy", a_copy }, { "System.Array::CreateInstanceImpl", a_create }, { "System.Array::ClearInternal", a_clear }, { "System.Array::GetGenericValue_icall", a_ggen }, { "System.Array::SetGenericValue_icall", a_sgen },
    { "System.Buffer::InternalBlockCopy", b_block }, { "System.Buffer::_ByteLength", b_len }, { "System.Buffer::InternalMemcpy", b_cpy }, { "System.Runtime.RuntimeImports::ZeroMemory", rt_zero }, { "System.Runtime.RuntimeImports::Memmove", rt_move }, { "System.Runtime.RuntimeImports::Memmove_wbarrier", rt_movewb }, { "System.Runtime.RuntimeImports::_ecvt_s", rt_ecvt },
    { "System.Runtime.CompilerServices.RuntimeHelpers::InitializeArray", rh_initarr }, { "System.Runtime.CompilerServices.RuntimeHelpers::GetObjectValue", rh_getval }, { "System.Runtime.CompilerServices.RuntimeHelpers::RunClassConstructor", rh_cctor }, { "System.Runtime.CompilerServices.RuntimeHelpers::RunModuleConstructor", ic_nop }, { "System.Runtime.CompilerServices.RuntimeHelpers::SufficientExecutionStack", rh_stack },
#define MF(n, m, f) { "System.Math::" n, m }, { "System.MathF::" n, f }
    { "System.Math::Abs(System.Double)", m_abs }, { "System.Math::Abs(System.Single)", f_abs }, { "System.MathF::Abs", f_abs }, MF("Acos", m_acos, f_acos), MF("Acosh", m_acosh, f_acosh), MF("Asin", m_asin, f_asin), MF("Asinh", m_asinh, f_asinh), MF("Atan", m_atan, f_atan), MF("Atan2", m_atan2, f_atan2), MF("Atanh", m_atanh, f_atanh), MF("Cbrt", m_cbrt, f_cbrt), MF("Ceiling", m_ceil, f_ceil), MF("Cos", m_cos, f_cos), MF("Cosh", m_cosh, f_cosh), MF("Exp", m_exp, f_exp), MF("Floor", m_floor, f_floor), MF("Log", m_log, f_log), MF("Log10", m_log10, f_log10), MF("Pow", m_pow, f_pow), MF("Sin", m_sin, f_sin), MF("Sinh", m_sinh, f_sinh), MF("Sqrt", m_sqrt, f_sqrt), MF("Tan", m_tan, f_tan), MF("Tanh", m_tanh, f_tanh), MF("FMod", m_fmod, f_fmod), MF("ModF", m_modf, f_modf), { "System.Math::Round", m_round },
    { "System.GC::GetCollectionCount", gc_cc }, { "System.GC::GetMaxGeneration", gc_maxg }, { "System.GC::InternalCollect", gc_coll }, { "System.GC::RecordPressure", ic_nop }, { "System.GC::register_ephemeron_array", gc_eph }, { "System.GC::get_ephemeron_tombstone", gc_tomb }, { "System.GC::GetAllocatedBytesForCurrentThread", gc_allocd }, { "System.GC::GetGeneration", ic_false }, { "System.GC::WaitForPendingFinalizers", gc_waitfin }, { "System.GC::_SuppressFinalize", gc_supp }, { "System.GC::_ReRegisterForFinalize", gc_rereg }, { "System.GC::GetTotalMemory", gc_total_ },
    { "System.Runtime.InteropServices.GCHandle::CheckCurrentDomain", ic_true }, { "System.Runtime.InteropServices.GCHandle::GetTarget", gh_target }, { "System.Runtime.InteropServices.GCHandle::GetTargetHandle", gh_new }, { "System.Runtime.InteropServices.GCHandle::FreeHandle", gh_free }, { "System.Runtime.InteropServices.GCHandle::GetAddrOfPinnedObject", gh_addr },
    { "System.Threading.Monitor::Enter", mo_enter }, { "System.Threading.Monitor::Exit", mo_exit }, { "System.Threading.Monitor::Monitor_test_synchronised", mo_synced }, { "System.Threading.Monitor::Monitor_pulse", mo_pulse }, { "System.Threading.Monitor::Monitor_pulse_all", mo_pulseall }, { "System.Threading.Monitor::Monitor_wait", mo_wait }, { "System.Threading.Monitor::try_enter_with_atomic_var", mo_try }, { "System.Threading.Monitor::Monitor_test_owner", mo_owner },
#define IL(n) "System.Threading.Interlocked::" n
    { IL("CompareExchange(System.Int32&,System.Int32,System.Int32)"), il_cas4 }, { IL("CompareExchange(System.Int32&,System.Int32,System.Int32,System.Boolean&)"), il_cas4b }, { IL("CompareExchange(System.Object&,System.Object&,System.Object&,System.Object&)"), il_caso }, { IL("CompareExchange(System.Single&,System.Single,System.Single)"), il_cas4 }, { IL("CompareExchange(System.Int64&,System.Int64,System.Int64)"), il_cas8 }, { IL("CompareExchange(System.IntPtr&,System.IntPtr,System.IntPtr)"), il_casp }, { IL("CompareExchange(System.Double&,System.Double,System.Double)"), il_cas8 },
    { IL("Decrement(System.Int32&)"), il_dec4 }, { IL("Decrement(System.Int64&)"), il_dec8 }, { IL("Increment(System.Int32&)"), il_inc4 }, { IL("Increment(System.Int64&)"), il_inc8 }, { IL("Exchange(System.Int32&,System.Int32)"), il_xchg4 }, { IL("Exchange(System.Object&,System.Object&,System.Object&)"), il_xchgo }, { IL("Exchange(System.Single&,System.Single)"), il_xchg4 }, { IL("Exchange(System.Int64&,System.Int64)"), il_xchg8 }, { IL("Exchange(System.IntPtr&,System.IntPtr)"), il_xchgp }, { IL("Exchange(System.Double&,System.Double)"), il_xchg8 },
    { IL("Read"), il_read }, { IL("Add(System.Int32&,System.Int32)"), il_add4 }, { IL("Add(System.Int64&,System.Int64)"), il_add8 }, { IL("MemoryBarrierProcessWide"), il_barrier }, { "System.Net.Sockets.Socket::cancel_blocking_socket_operation", th_sockcancel }, { "System.Threading.Thread::MemoryBarrier", il_barrier },
#define TV(ty, n) { "System.Threading.Thread::VolatileRead(System." ty "&)", vr_##n }, { "System.Threading.Thread::VolatileWrite(System." ty "&,System." ty ")", vw_##n }
    TV("Byte", u1), TV("SByte", i1), TV("Int16", i2), TV("UInt16", u2), TV("Int32", 4), TV("UInt32", 4), TV("Single", 4), TV("Int64", 8), TV("UInt64", 8), TV("IntPtr", p), TV("UIntPtr", p), TV("Object", 8), TV("Double", 8), { "System.Threading.Volatile::Read(System.IntPtr&)", vr_p }, { "System.Threading.Volatile::Read(System.UIntPtr&)", vr_p }, { "System.Threading.Volatile::Write(System.IntPtr&,System.IntPtr)", vw_p }, { "System.Threading.Volatile::Write(System.UIntPtr&,System.UIntPtr)", vw_p }, { "System.Threading.Volatile::Read", vr_8 }, { "System.Threading.Volatile::Write", vw_8 },
#define TH(n) "System.Threading.Thread::" n
    { TH("ConstructInternalThread"), th_construct }, { TH("GetCurrentThread_icall"), th_current }, { TH("Thread_internal"), th_start }, { TH("JoinInternal"), th_join }, { TH("SleepInternal"), th_sleep }, { TH("YieldInternal"), th_yield }, { TH("InterruptInternal"), th_interrupt }, { TH("GetName_internal"), th_getname }, { TH("SetName_icall"), th_setname }, { TH("GetState"), th_getstate }, { TH("SetState"), th_setstate }, { TH("ClrState"), th_clrstate }, { TH("GetPriorityNative"), th_getprio }, { TH("SetPriorityNative"), th_setprio },
    { "+System.IO.DefaultWatcher::StartDispatching", fw_start }, { "+System.IO.DefaultWatcher::StopDispatching", fw_stop },
    { TH("ByteArrayToRootDomain"), th_same }, { TH("ByteArrayToCurrentDomain"), th_same }, { TH("SystemMaxStackStize"), th_maxstack }, { TH("SpinWait_nop"), ic_nop }, { TH("Abort_internal"), th_abort }, { TH("ResetAbortNative"), th_reset }, { TH("GetAbortExceptionState"), th_abstate }, { TH("SuspendInternal"), th_susp }, { TH("ResumeInternal"), th_resume }, { "System.Threading.InternalThread::Thread_free_internal", ic_nop },
#define TP(n) "System.Threading.ThreadPool::" n
    { TP("RequestWorkerThread"), tp_request }, { TP("SetMinThreadsNative"), tp_setmin }, { TP("SetMaxThreadsNative"), tp_setmax }, { TP("GetMinThreadsNative"), tp_getmin }, { TP("GetMaxThreadsNative"), tp_getmax }, { TP("GetAvailableThreadsNative"), tp_avail }, { TP("NotifyWorkItemComplete"), ic_true }, { TP("ReportThreadStatus"), ic_nop }, { TP("NotifyWorkItemProgressNative"), ic_nop }, { TP("NotifyWorkItemQueued"), tp_queued }, { TP("InitializeVMTp"), ic_nop },
    { "System.Threading.WaitHandle::Wait_internal", wh_wait }, { "System.Threading.WaitHandle::SignalAndWait_Internal", wh_signalwait }, { "System.Threading.NativeEventCalls::CreateEvent_icall", ev_create }, { "System.Threading.NativeEventCalls::OpenEvent_icall", ev_open }, { "System.Threading.NativeEventCalls::SetEvent_internal", ev_set }, { "System.Threading.NativeEventCalls::ResetEvent_internal", ev_reset }, { "System.Threading.NativeEventCalls::CloseEvent_internal", ev_close },
    { "System.Threading.Mutex::CreateMutex_icall", mx_create }, { "System.Threading.Mutex::OpenMutex_icall", mx_open }, { "System.Threading.Mutex::ReleaseMutex_internal", mx_release }, { "System.Threading.Timer::GetTimeMonotonic", ti_mono },
#define EN(n) "System.Environment::" n
    { EN("get_ExitCode"), en_exitget }, { EN("set_ExitCode"), en_exitset }, { EN("Exit"), en_exit }, { EN("get_HasShutdownStarted"), en_shut }, { EN("get_MachineName"), en_machine }, { EN("get_UserName"), en_user }, { EN("GetNewLine"), en_nl }, { EN("get_Platform"), en_plat }, { EN("GetOSVersionString"), en_osver }, { EN("get_TickCount"), en_tick }, { EN("GetCommandLineArgs"), en_args }, { EN("internalGetEnvironmentVariable_native"), en_getvar }, { EN("InternalSetEnvironmentVariable"), en_setvar }, { EN("GetEnvironmentVariableNames"), en_vars },
    { EN("GetWindowsFolderPath"), en_folder }, { EN("internalBroadcastSettingChange"), ic_nop }, { EN("FailFast"), en_failfast }, { EN("GetIs64BitOperatingSystem"), ic_true }, { EN("get_ProcessorCount"), en_ncpu }, { EN("GetPageSize"), en_page }, { EN("GetLogicalDrivesInternal"), en_drives }, { EN("GetMachineConfigPath"), en_config }, { EN("internalGetGacPath"), en_gac }, { EN("internalGetHome"), en_home }, { EN("get_bundled_machine_config"), ic_null },
    { "System.DateTime::GetSystemTimeAsFileTime", dt_now }, { "Microsoft.Win32.NativeMethods::GetCurrentProcessId", pid_ }, { "System.CLRConfig::CheckThrowUnobservedTaskExceptions", ic_false },
#define AD(n) "System.AppDomain::" n
    { AD("getSetup"), ad_setup }, { AD("GetData"), ad_get }, { AD("SetData"), ad_set }, { AD("InternalPushDomainRef"), ic_nop }, { AD("InternalPushDomainRefByID"), ic_nop }, { AD("InternalPopDomainRef"), ic_nop }, { AD("DoUnhandledException"), ad_unh },
    { "System.Enum::InternalCompareTo", e_cmp }, { "System.Enum::InternalGetUnderlyingType", e_under }, { "System.Enum::GetEnumValuesAndNames", e_values }, { "System.Enum::InternalBoxEnum", e_box }, { "System.Enum::get_value", e_val }, { "System.Enum::InternalHasFlag", e_flag }, { "System.Enum::get_hashcode", e_hash }, { "System.ValueType::InternalEquals", v_equals }, { "System.ValueType::InternalGetHashCode", v_hash },
    { "System.Delegate::AllocDelegateLike_internal", d_alloc }, { "System.Delegate::CreateDelegate_internal", d_create }, { "System.Delegate::GetVirtualMethod_internal", d_virt }, { "System.Reflection.MethodBase::GetCurrentMethod", md_cur }, { "System.NumberFormatter::GetFormatterTables", nf_tables },
    { "System.Runtime.InteropServices.RuntimeInformation::GetRuntimeArchitecture", ri_arch }, { "System.Runtime.InteropServices.RuntimeInformation::GetOSName", ri_os }, { "System.Runtime.Versioning.VersioningHelper::GetRuntimeId", ic_true }, { "System.Security.SecurityManager::get_SecurityEnabled", ic_false }, { "System.Security.SecurityManager::set_SecurityEnabled", ic_nop }, { "System.Security.Policy.Evidence::IsAuthenticodePresent", ic_false },
    { "System.Security.Cryptography.RNGCryptoServiceProvider::RngOpen", ic_true }, { "System.Security.Cryptography.RNGCryptoServiceProvider::RngInitialize", rng_init }, { "System.Security.Cryptography.RNGCryptoServiceProvider::RngGetBytes", rng_bytes }, { "System.Security.Cryptography.RNGCryptoServiceProvider::RngClose", ic_nop },
    { "Mono.Runtime::GetDisplayName", mono_name }, { "Mono.Runtime::mono_runtime_install_handlers", ic_nop }, { "System.Diagnostics.Debugger::IsAttached_internal", ic_false }, { "System.Diagnostics.Debugger::IsLogging", ic_false }, { "System.Diagnostics.Debugger::Log_icall", ic_nop },
    { NULL, NULL } };

// ---- tra InternalCall ----
static size_t type_sig(Class *c, char *o, size_t cap) { cls_fullname(c, o, cap, 0); return strlen(o); }
char *mth_signame(Method *m, char *o, size_t cap) {
    mth_sig(m); type_sig(m->cls->gdef ? m->cls->gdef : m->cls, o, cap); char *p = strchr(o, '['); if (p) *p = 0; for (p = o; *p; p++) if (*p == '+') *p = '/';
    size_t n = strlen(o); n += (size_t)snprintf(o + n, cap - n, "::%s(", m->name); if (n > cap) return o;
    for (u32 i = 0; i < m->nparams && n + 2 < cap; i++) { if (i) o[n++] = ','; n += type_sig(m->params[i], o + n, cap - n); }
    if (n + 2 < cap) { o[n] = ')'; o[n + 1] = 0; } return o;
}
static struct { const IcEnt *e; } ictab[4096];
static u32 ichash(const char *s, size_t n) { u32 h = 5381; for (size_t i = 0; i < n; i++) h = h * 33 ^ (u8)s[i]; return (h ^ h >> 12) & 4095; }
static ICall ic_get(const char *s, size_t n) { for (u32 h = ichash(s, n); ictab[h].e; h = (h + 1) & 4095) if (!strncmp(ictab[h].e->name, s, n) && !ictab[h].e->name[n]) return ictab[h].e->fn; return NULL; }
static ICall ic_find(const char *b);
static const char *ov_cls[32]; static int ov_n;
void clr_overrides(Class *c); void clr_overrides(Class *c) { // phương thức có mã IL nhưng bộ chạy làm thay: tên trong bảng bắt đầu bằng '+'
    if (!ov_n) { const IcEnt *all[] = { ic_core, ic_refl, ic_io, ic_globe, ic_native, ic_com, ic_marshal, ic_sys, ic_emit, ic_remote, ic_domain, ic_perf }; for (size_t i = 0; i < sizeof all / sizeof *all; i++) for (const IcEnt *e = all[i]; e->name; e++) if (*e->name == '+') { const char *q = strstr(e->name, "::"); const size_t n = (size_t)(q - e->name - 1); char b[200]; memcpy(b, e->name + 1, n); b[n] = 0; int k = 0; while (k < ov_n && strcmp(ov_cls[k], b)) k++; if (k == ov_n && ov_n < 32) ov_cls[ov_n++] = perm_str(b); } if (!ov_n) ov_n = 1, ov_cls[0] = ""; }
    if (c->nest) return; char b[300]; snprintf(b, sizeof b, "%s.%s", c->ns, c->name); int k = 0; while (k < ov_n && strcmp(ov_cls[k], b)) k++; if (k == ov_n) return;
    for (u32 i = 0; i < c->nmethods; i++) { char s[1024] = "+"; Method *m = &c->methods[i]; mth_signame(m, s + 1, sizeof s - 1); ICall f = ic_find(s); if (f) { m->is_icall = true; m->icall = f; } }
}
static ICall ic_find(const char *b) {
    static bool ready; LOCKED();
    if (!ready) { const IcEnt *all[] = { ic_core, ic_refl, ic_io, ic_globe, ic_native, ic_com, ic_marshal, ic_sys, ic_emit, ic_remote, ic_domain, ic_perf }; for (size_t i = 0; i < sizeof all / sizeof *all; i++) for (const IcEnt *e = all[i]; e->name; e++) { u32 h = ichash(e->name, strlen(e->name)); while (ictab[h].e) h = (h + 1) & 4095; ictab[h].e = e; } ready = true; }
    UNLOCK();
    ICall f = ic_get(b, strlen(b)); if (!f) f = ic_get(b, (size_t)(strchr(b, '(') - b));
    return f;
}
ICall icall_find(Method *m) {
    char b[1024]; mth_signame(m, b, sizeof b); ICall f = ic_find(b);
    if (!f && clr_trace) fprintf(stderr, "vigil-clr: thiếu hàm nội bộ %s\n", b);
    return f;
}

// ---- khởi động ----
static void known(void) {
#define G(f, n) K.f = cls_get("System", n)
    K.object = image_find(corlib, "System", "Object"); if (!K.object) die("clr: mscorlib hỏng"); G(valuetype, "ValueType"); G(enum_, "Enum"); G(array, "Array"); G(string, "String"); G(void_, "Void"); G(boolean, "Boolean"); G(char_, "Char"); G(i1, "SByte"); G(u1, "Byte"); G(i2, "Int16"); G(u2, "UInt16"); G(i4, "Int32"); G(u4, "UInt32"); G(i8, "Int64"); G(u8_, "UInt64"); G(r4, "Single"); G(r8, "Double"); G(i, "IntPtr"); G(u, "UIntPtr"); G(typedref, "TypedReference");
    G(delegate, "Delegate"); G(mdelegate, "MulticastDelegate"); G(exception, "Exception"); G(rtype, "RuntimeType"); G(type, "Type"); G(rtypehandle, "RuntimeTypeHandle"); G(rmethodhandle, "RuntimeMethodHandle"); G(rfieldhandle, "RuntimeFieldHandle"); G(nullable, "Nullable`1"); G(appdomain, "AppDomain"); G(decimal, "Decimal"); G(guid, "Guid"); G(datetime, "DateTime"); G(attribute, "Attribute"); G(dbnull, "DBNull");
    K.thread = cls_get("System.Threading", "Thread"); K.ithread = cls_get("System.Threading", "InternalThread"); K.stringbuilder = cls_get("System.Text", "StringBuilder"); K.missing = cls_get("System.Reflection", "Missing");
    K.rassembly = cls_get("System.Reflection", "RuntimeAssembly"); K.rmodule = cls_get("System.Reflection", "RuntimeModule"); K.rmethod = cls_get("System.Reflection", "RuntimeMethodInfo"); K.rctor = cls_get("System.Reflection", "RuntimeConstructorInfo"); K.rfield = cls_get("System.Reflection", "RuntimeFieldInfo"); K.rprop = cls_get("System.Reflection", "RuntimePropertyInfo"); K.revent = cls_get("System.Reflection", "RuntimeEventInfo"); K.rparam = cls_get("System.Reflection", "RuntimeParameterInfo");
    K.safehandle = cls_get("System.Runtime.InteropServices", "SafeHandle"); K.criticalhandle = cls_get("System.Runtime.InteropServices", "CriticalHandle"); K.handleref = cls_get("System.Runtime.InteropServices", "HandleRef");
    K.ilist = cls_get("System.Collections.Generic", "IList`1"); K.icollection = cls_get("System.Collections.Generic", "ICollection`1"); K.ienumerable = cls_get("System.Collections.Generic", "IEnumerable`1"); K.rolist = cls_get("System.Collections.Generic", "IReadOnlyList`1"); K.rocollection = cls_get("System.Collections.Generic", "IReadOnlyCollection`1");
    cls_layout(K.string); cls_vtable(K.string); K.string->init = 2; K.string->sc = 0xff; K.string->alloc_info = (u8 *)1;
    K.a_object = cls_array(K.object); K.a_string = cls_array(K.string); K.a_type = cls_array(K.type); K.a_u1 = cls_array(K.u1); K.a_char = cls_array(K.char_); K.a_i4 = cls_array(K.i4);
    K.d_method = fld_off(K.delegate, "method"); K.d_target = fld_off(K.delegate, "m_target"); K.d_ptr = fld_off(K.delegate, "method_ptr"); K.d_impl = fld_off(K.delegate, "invoke_impl"); K.d_virtual = fld_off(K.delegate, "method_is_virtual"); K.d_minfo = fld_off(K.delegate, "method_info"); K.d_list = fld_off(K.mdelegate, "delegates");
    K.x_msg = fld_off(K.exception, "_message"); K.x_inner = fld_off(K.exception, "_innerException"); K.x_trace = fld_off(K.exception, "_stackTrace"); K.x_tracestr = fld_off(K.exception, "_stackTraceString"); K.x_hr = fld_off(K.exception, "_HResult"); K.x_class = fld_off(K.exception, "_className"); K.x_dyn = fld_off(K.exception, "_dynamicMethods"); K.t_impl = fld_off(K.type, "_impl");
    off_managed_id = fld_off(K.ithread, "managed_id"); off_state = fld_off(K.ithread, "state"); off_apart = fld_off(K.ithread, "apartment_state"); off_prio = fld_off(K.ithread, "priority"); off_tid = fld_off(K.ithread, "thread_id"); off_pool = fld_off(K.ithread, "threadpool_thread"); off_ithread = fld_off(K.ithread, "runtime_thread_info"); off_internal = fld_off(K.thread, "internal_thread");
#undef G
}
static double ms_now(void) { struct timespec s; clock_gettime(CLOCK_MONOTONIC, &s); return (double)s.tv_sec * 1e3 + (double)s.tv_nsec / 1e6; }
void clr_main(Cpu *c) {
    const char *tr = getenv("VIGIL_CLR_TRACE"); clr_trace = tr && *tr == '1'; const double t0 = ms_now();
    pthread_mutexattr_t ma; pthread_mutexattr_init(&ma); pthread_mutexattr_settype(&ma, PTHREAD_MUTEX_RECURSIVE); pthread_mutex_init(&clr_lock, &ma);
    pthread_condattr_t ca; pthread_condattr_init(&ca); pthread_condattr_setclock(&ca, CLOCK_MONOTONIC); for (int i = 0; i < 256; i++) { pthread_mutex_init(&buckets[i].m, NULL); pthread_cond_init(&buckets[i].c, &ca); } pthread_cond_init(&join_cv, &ca);
    tp_min = tp_iomin = (i32)sysconf(_SC_NPROCESSORS_ONLN);
    gc_init(); exec_setup();
    if (!(corlib = image_by_name("mscorlib", NULL))) { fprintf(stderr, "vigil-clr: không thấy mscorlib.dll của Mono ở C:\\windows\\mono\\mono-2.0\\lib\\mono\\4.5\n"); process_exit(0x80131700u); }
    known(); { extern void gc_classes(void); gc_classes(); }
    char host[4096]; if (!path_host(main_module->path, host, sizeof host)) die("clr: không thấy %s", main_module->path);
    ClrThread *t = clr_attach(c); t->main = true; FLD(t->internal, off_state, u32) = 0;
    Object *d = obj_new(t, K.appdomain); domain = d; gc_root(&domain); { extern void dom_boot(Object *); dom_boot(d); } { Field *f = cls_field(K.appdomain, "default_domain"); if (f) *(Object **)static_addr(t, f) = d; }
    *(Object **)static_addr(t, cls_field(K.string, "Empty")) = &str_intern(t, str_alloc(t, 0), true)->o;
    Image *im = image_open(host, false); if (!im) process_exit(0x8007000bu);
    im->user = main_module; { extern void px_startup(Image *); px_startup(im); }
    if ((im->cli_flags & 2) && !(im->cli_flags & 0x20000) && !im->pe64 && !PTR32) clr_unsupported("chương trình chỉ chạy 32 bit");
    if (!im->entry || im->cli_flags & 0x10) clr_unsupported("điểm vào không phải mã IL");
    Method *m = mth_token(im, im->entry, NULL, NULL); if (!m) { if (clr_pending_type_error()) clr_throw_type_error(t); die("clr: không có điểm vào"); }
    mth_sig(m); if (clr_pending_type_error()) clr_throw_type_error(t);
    const bool sta = cls_custom_attr(im, m->row << 5 | 0, "System", "STAThreadAttribute") != 0; FLD(t->internal, off_apart, u8) = sta ? 0 : 1; if (sta) WIN("ole32", OleInitialize, 0); else com_enter(t);
    if (clr_trace) fprintf(stderr, "vigil-clr: khởi động %.1f ms\n", ms_now() - t0);
    Class *mod = cls_typedef(im, 1); cls_members(mod); if (mod->cctor) cls_init(t, mod);
    Array *volatile args = NULL; if (m->nparams) { args = arr_new(t, K.a_string, g_argc > 0 ? g_argc - 1 : 0); for (int i = 1; i < g_argc; i++) { String *s = str_utf8(t, g_argv[i]); ARR(args, String *)[i - 1] = s; } }
    i32 v = 0; clr_invoke(t, m, (u64[]){ (u64)args }, &v); if (m->ret->st != S_VOID) exit_code = v;
    gc_leave(t); pthread_mutex_lock(&join_lock); while (atomic_load(&foreground) > 0) pthread_cond_wait(&join_cv, &join_lock); pthread_mutex_unlock(&join_lock); gc_enter(t);
    if (clr_trace) fprintf(stderr, "vigil-clr: xong sau %.1f ms\n", ms_now() - t0);
    clr_exit(t, (u32)exit_code);
}
