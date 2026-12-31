// Heap của bộ chạy .NET: đánh dấu và quét, không dời đối tượng, nên con trỏ C và vùng ghim luôn đúng.
//
// Vùng nhớ chia khối 64 KB. Khối nhỏ chứa các ô cùng cỡ; đối tượng lớn chiếm nhiều khối liền nhau. Mỗi luồng cấp phát bằng cách
// đẩy con trỏ trong một dải ô trống đã xoá về 0. Quét lười: dải trống tìm từ bit đánh dấu khi cần tới.
// Trong một khối, ô ở trước sweep_pos là ô đang dùng (hoặc nằm trong dải đã giao cho luồng, đầu còn bằng 0); ô ở sau thì chỉ dùng nếu có bit đánh dấu.
//
// Dừng luồng: luồng đang ở ngoài mã .NET (native = 1) không cần dừng; luồng đang chạy nhận tín hiệu rồi đứng chờ ngay tại chỗ.
// Ngăn xếp .NET, ngăn xếp C và thanh ghi được quét theo kiểu thận trọng, nên hàm C giữ con trỏ đối tượng bình thường.
#include "clr.h"
#include <errno.h>
#include <linux/futex.h>
#include <signal.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>

enum { BLK = 65536, SMALL_MAX = 32768 };
typedef struct { u8 kind, sc, dirty, owned; u32 cell, n, magic, sweep, next, span; } Blk; // kind: 0 trống, 1 nhỏ, 2 đầu khối lớn, 3 nối tiếp (span: lùi về đầu)
static u8 *heap; static u64 heap_max; static u32 hi_blk; // số khối đã từng dùng
static Blk *blk; static u64 *marks;
static u32 avail[NSC], free_list, nfree; // danh sách khối, số khối + 1
u32 gc_scsize[NSC]; static int nsc; static u8 sc_of[SMALL_MAX / 16 + 1];
static pthread_mutex_t heap_lock = PTHREAD_MUTEX_INITIALIZER; static _Atomic u32 heap_wait, heap_grant;
static void heap_get(void) { // đếm người đợi để vòng gọi GC.Collect liên tục còn biết mà nhường
    if (pthread_mutex_trylock(&heap_lock)) { atomic_fetch_add(&heap_wait, 1); pthread_mutex_lock(&heap_lock); atomic_fetch_sub(&heap_wait, 1); }
    atomic_store_explicit(&heap_grant, atomic_load_explicit(&heap_grant, memory_order_relaxed) + 1, memory_order_relaxed);
}
pthread_mutex_t threads_lock = PTHREAD_MUTEX_INITIALIZER;
ClrThread *clr_threads; __thread ClrThread *clr_self;
static _Atomic i64 budget; static i64 live_bytes, used_since; u32 gc_count;
static _Atomic u32 running, epoch; static bool gc_any; // lượt vừa rồi có phải dừng luồng nào không
static int gc_sig(void) { return SIGRTMIN + 6; }
static const i64 MIN_BUDGET = 48 << 20;

static void futex_wait(_Atomic u32 *a, u32 v) { syscall(SYS_futex, a, FUTEX_WAIT_PRIVATE, v, NULL, NULL, 0); }
static void futex_wake(_Atomic u32 *a) { syscall(SYS_futex, a, FUTEX_WAKE_PRIVATE, 0x7fffffff, NULL, NULL, 0); }
static inline void save_regs(u64 *r) {
#if defined __x86_64__
    __asm__ volatile("movq %%rbx,0(%0)\n movq %%rbp,8(%0)\n movq %%r12,16(%0)\n movq %%r13,24(%0)\n movq %%r14,32(%0)\n movq %%r15,40(%0)" : : "r"(r) : "memory");
#elif defined __aarch64__
    __asm__ volatile("stp x19,x20,[%0]\n stp x21,x22,[%0,#16]\n stp x23,x24,[%0,#32]\n stp x25,x26,[%0,#48]\n stp x27,x28,[%0,#64]\n str x29,[%0,#80]" : : "r"(r) : "memory");
#else
#error máy chưa hỗ trợ
#endif
}
static inline void *stack_top(void) { // đúng đỉnh ngăn xếp: trên ARM64 thanh ghi cất trong khung nằm dưới mọi biến cục bộ, lấy địa chỉ một biến thì quét sót
    void *p;
#if defined __x86_64__
    __asm__ volatile("movq %%rsp,%0" : "=r"(p));
#else
    __asm__ volatile("mov %0,sp" : "=r"(p));
#endif
    return p;
}
static void park(ClrThread *t) { // đứng chờ tới khi lượt GC này xong
    const int e = errno; t->host_sp = stack_top();
    for (;;) {
        const u32 ep = atomic_load(&running); // running mang số lượt: lượt sau bắt đầu ngay khi lượt này vừa xong thì futex không ngủ lại
        if (!ep) break;
        atomic_store(&t->parked, ep);
        futex_wait(&running, ep);
    }
    atomic_store(&t->parked, 0);
    errno = e;
}
void gc_park_now(ClrThread *t);
__attribute__((noinline)) void gc_park_now(ClrThread *t) { save_regs(t->regs); atomic_store(&t->park_req, 0); park(t); }
static void on_park(int sig) {
    (void)sig; ClrThread *t = clr_self;
    if (!t || atomic_load(&t->native) || !atomic_load(&running)) return;
    if (atomic_load_explicit(&t->in_alloc, memory_order_relaxed)) { atomic_store(&t->park_req, 1); return; }
    park(t);
}
__attribute__((noinline)) void gc_leave(ClrThread *t) { save_regs(t->regs); t->host_sp = stack_top(); atomic_store(&t->native, 1); }
__attribute__((noinline)) void gc_enter(ClrThread *t) {
    for (;;) {
        atomic_store(&t->native, 0);
        const u32 ep = atomic_load(&running); if (likely(!ep)) return;
        atomic_store(&t->native, 1);
        futex_wait(&running, ep);
    }
}

void gc_init(void) {
    if (PTR32) { // cả tiến trình chỉ có 2 GB: chừa nửa kia cho chương trình và engine
        for (u64 m = 1024; m >= 128; m -= 128) { heap = mmap(NULL, (m << 20) + BLK, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0); if (heap != MAP_FAILED) { heap_max = m << 20; break; } }
    } else for (u64 g = 64; g >= 1; g /= 2) {
        heap = mmap(NULL, (g << 30) + BLK, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
        if (heap != MAP_FAILED) { heap_max = g << 30; break; }
    }
    if (heap == MAP_FAILED) die("clr: không xin được vùng heap");
    madvise(heap, heap_max + BLK, MADV_DONTDUMP);
    heap = (u8 *)(((u64)heap + BLK - 1) & ~(u64)(BLK - 1));
    blk = (mmap)(NULL, (heap_max / BLK + 1) * sizeof *blk, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    marks = (mmap)(NULL, heap_max / 128 + 64, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    if (blk == MAP_FAILED || marks == MAP_FAILED) die("clr: không xin được bảng của heap");
    u32 s = 32; while (s <= SMALL_MAX) { gc_scsize[nsc++] = s; s = s < 128 ? s + 16 : s < 256 ? s + 32 : s < 512 ? s + 64 : s < 1024 ? s + 128 : s < 2048 ? s + 256 : s < 4096 ? s + 512 : s == 4096 ? 5456 : s == 5456 ? 6544 : s == 6544 ? 8192 : s == 8192 ? 10912 : s == 10912 ? 13104 : s == 13104 ? 16384 : s == 16384 ? 21840 : s == 21840 ? 32768 : SMALL_MAX + 1; }
    if (nsc > NSC) die("clr: bảng cỡ ô quá dài");
    for (u32 i = 0, k = 0; i <= SMALL_MAX / 16; i++) { while (gc_scsize[k] < i * 16) k++; sc_of[i] = (u8)k; }
    atomic_store(&budget, MIN_BUDGET);
    struct sigaction a = { .sa_handler = on_park, .sa_flags = SA_RESTART }; sigemptyset(&a.sa_mask); sigaction(gc_sig(), &a, NULL);
}
int gc_sizeclass(u64 size) { return size <= SMALL_MAX ? sc_of[(size + 15) / 16] : 0xff; }
#define MIDX(p) ((u64)((u8 *)(p) - heap) >> 4)
#define MARKED(p) (marks[MIDX(p) >> 6] >> (MIDX(p) & 63) & 1)
static inline u8 *blk_at(u32 i) { return heap + (u64)i * BLK; }

static u32 take_blocks(u32 n) { // gọi khi đang giữ heap_lock; ~0u: hết chỗ
    if (n == 1 && free_list) { const u32 i = free_list - 1; free_list = blk[i].next; nfree--; return i; }
    if (n > 1 && nfree >= n) { // tìm dải trống liền nhau
        u32 run = 0;
        for (u32 i = 0; i < hi_blk; i++) {
            run = blk[i].kind ? 0 : run + 1;
            if (run == n) {
                const u32 at = i + 1 - n; u32 *p = &free_list;
                while (*p) { const u32 k = *p - 1; if (k >= at && k < at + n) { *p = blk[k].next; nfree--; } else p = &blk[k].next; }
                return at;
            }
        }
    }
    if ((u64)(hi_blk + n) * BLK > heap_max) return ~0u;
    const u32 at = hi_blk; hi_blk += n; return at;
}
static void give_block(u32 i) { blk[i].kind = 0; blk[i].dirty = 1; blk[i].owned = 0; blk[i].next = free_list; free_list = i + 1; nfree++; }

static _Noreturn void out_of_memory(ClrThread *t) { clr_throw_new(t, "System", "OutOfMemoryException", "Insufficient memory to continue the execution of the program."); }
static bool refill(Cache *k, u32 bi) { // tìm dải ô trống tiếp theo trong khối
    Blk *b = &blk[bi]; u8 *base = blk_at(bi); const u32 cell = b->cell, end = b->n * cell; u32 at = b->sweep;
    while (at < end && MARKED(base + at)) at += cell;
    if (at >= end) { b->sweep = end; return false; }
    const u32 from = at; const u32 lim = cell >= 4096 ? cell : 4096;
    while (at < end && at - from < lim && !MARKED(base + at)) at += cell;
    b->sweep = at; k->cur = base + from; k->end = base + at;
    if (b->dirty) memset(k->cur, 0, at - from);
    atomic_fetch_sub_explicit(&budget, at - from, memory_order_relaxed); used_since += at - from;
    return true;
}
static void collect(ClrThread *t);
Object *gc_alloc_slow(ClrThread *t, Class *c, u64 size) {
    if (unlikely(atomic_load_explicit(&t->park_req, memory_order_relaxed))) gc_park_now(t); // không được xin heap_lock khi GC đang đợi mình
    if (size <= SMALL_MAX) {
        const int sc = sc_of[(size + 15) / 16]; Cache *k = &t->cache[sc];
        if (k->cur >= k->end) {
            heap_get();
            for (;;) {
                if (k->block && refill(k, (u32)(u64)k->block - 1)) { t->allocated += k->end - k->cur; break; }
                if (k->block) { blk[(u32)(u64)k->block - 1].owned = 0; k->block = NULL; }
                if (atomic_load_explicit(&budget, memory_order_relaxed) <= 0) { collect(t); continue; }
                if (avail[sc]) { const u32 i = avail[sc] - 1; avail[sc] = blk[i].next; blk[i].owned = 1; k->block = (void *)(u64)(i + 1); continue; }
                const u32 i = take_blocks(1);
                if (i == ~0u) { pthread_mutex_unlock(&heap_lock); out_of_memory(t); }
                Blk *b = &blk[i]; b->kind = 1; b->sc = (u8)sc; b->cell = gc_scsize[sc]; b->n = BLK / b->cell; b->magic = (u32)((1ull << 32) / b->cell + 1); b->sweep = 0; b->owned = 1; b->next = 0;
                memset(&marks[MIDX(blk_at(i)) >> 6], 0, BLK / 128);
                k->block = (void *)(u64)(i + 1);
            }
            Object *o = (Object *)k->cur; k->cur += gc_scsize[sc]; o->cls = c; // lấy ngay khi còn giữ khoá: thả ra rồi mới lấy thì GC kế tiếp có thể thu lại dải, và cứ thế mãi
            pthread_mutex_unlock(&heap_lock); return o;
        }
        return gc_alloc(t, c, size, sc);
    }
    if (size > heap_max / 2) out_of_memory(t);
    const u32 n = (u32)((size + BLK - 1) / BLK);
    heap_get();
    if (atomic_load_explicit(&budget, memory_order_relaxed) <= 0) collect(t);
    atomic_fetch_sub_explicit(&budget, (i64)n * BLK, memory_order_relaxed); used_since += (i64)n * BLK; t->allocated += (i64)((size + 15) & ~15ull);
    u32 i = take_blocks(n);
    if (i == ~0u) { collect(t); i = take_blocks(n); }
    if (i == ~0u) { pthread_mutex_unlock(&heap_lock); out_of_memory(t); }
    bool dirty = false; for (u32 k = 0; k < n; k++) dirty |= blk[i + k].dirty;
    u8 *p = blk_at(i);
    if (dirty) { if (n >= 16) madvise(p, (u64)n * BLK, MADV_DONTNEED); else memset(p, 0, (u64)n * BLK); }
    for (u32 k = 0; k < n; k++) { blk[i + k].kind = 3; blk[i + k].span = k; blk[i + k].dirty = 1; blk[i + k].owned = 0; }
    marks[MIDX(p) >> 6] = 0; blk[i].n = n; atomic_signal_fence(memory_order_seq_cst); blk[i].kind = 2; ((Object *)p)->cls = c;
    pthread_mutex_unlock(&heap_lock);
    return (Object *)p;
}
Object *gc_find(const void *q) {
    const u64 off = (u64)((const u8 *)q - heap);
    if (off >= (u64)hi_blk * BLK) return NULL;
    const Blk *b = &blk[off / BLK];
    if (b->kind == 1) { const u32 in = off % BLK, i = (u32)((u64)in * b->magic >> 32); if (i >= b->n) return NULL; Object *o = (Object *)(heap + (off - in) + i * b->cell); return o->cls ? o : NULL; }
    if (b->kind >= 2) { const u32 h = (u32)(off / BLK) - (b->kind == 3 ? b->span : 0); return blk[h].kind == 2 ? (Object *)blk_at(h) : NULL; }
    return NULL;
}

// ---- gốc ----
static void ***roots; static u32 nroots, croots; static pthread_mutex_t roots_lock = PTHREAD_MUTEX_INITIALIZER;
void gc_root(void *slot) {
    pthread_mutex_lock(&roots_lock);
    if (nroots == croots) { const u32 n = croots ? croots * 2 : 4096; void ***v = perm(n * sizeof *v); if (nroots) memcpy(v, roots, nroots * sizeof *v); __atomic_store_n(&roots, v, __ATOMIC_RELEASE); croots = n; }
    roots[nroots] = slot; __atomic_store_n(&nroots, nroots + 1, __ATOMIC_RELEASE);
    pthread_mutex_unlock(&roots_lock);
}
// ---- GCHandle ----
typedef struct { Object *o; u8 kind, used; u32 next; } GcH;
enum { GCH_CHUNK = 4096 };
static GcH *gch[4096]; static u32 ngch, gch_free_list; static pthread_mutex_t gch_lock = PTHREAD_MUTEX_INITIALIZER;
static GcH *gch_at(u64 h) { const u64 i = h / 4 - 1; return i < __atomic_load_n(&ngch, __ATOMIC_ACQUIRE) ? &gch[i / GCH_CHUNK][i % GCH_CHUNK] : NULL; }
int gch_kind(u64 h); int gch_kind(u64 h) { GcH *g = h ? gch_at(h) : NULL; return g && g->used ? g->kind : -1; }
u64 gch_new(Object *o, int kind) {
    pthread_mutex_lock(&gch_lock); u32 i;
    if (gch_free_list) { i = gch_free_list - 1; gch_free_list = gch_at(((u64)i + 1) * 4)->next; }
    else { i = ngch; if (i / GCH_CHUNK >= 4096) die("clr: quá nhiều GCHandle"); if (!(i % GCH_CHUNK)) gch[i / GCH_CHUNK] = perm(GCH_CHUNK * sizeof(GcH)); __atomic_store_n(&ngch, i + 1, __ATOMIC_RELEASE); }
    GcH *g = &gch[i / GCH_CHUNK][i % GCH_CHUNK]; g->o = o; g->kind = (u8)kind; g->used = 1;
    pthread_mutex_unlock(&gch_lock);
    return ((u64)i + 1) * 4;
}
Object *gch_get(u64 h) { GcH *g = gch_at(h); return g && g->used ? g->o : NULL; }
void gch_set(u64 h, Object *o) { GcH *g = gch_at(h); if (g) g->o = o; }
void gch_free(u64 h) { GcH *g = gch_at(h); if (!g) return; pthread_mutex_lock(&gch_lock); if (g->used) { g->used = 0; g->o = NULL; g->next = gch_free_list; gch_free_list = (u32)(h / 4); } // hai luồng cùng thả một handle thì chỉ một lần có tác dụng
    pthread_mutex_unlock(&gch_lock); }

// ---- finalizer và ephemeron ----
typedef struct { Object **v; u32 n, cap; } OVec;
static void ov_add(OVec *s, Object *o) { if (s->n == s->cap) { const u32 c = s->cap ? s->cap * 2 : 4096; Object **v = mmap(NULL, c * sizeof *v, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0); if (s->n) { memcpy(v, s->v, s->n * sizeof *v); munmap(s->v, s->cap * sizeof *v); } s->v = v; s->cap = c; } s->v[s->n++] = o; }
static OVec finalizable, fqueue, ephs; static pthread_mutex_t fin_lock = PTHREAD_MUTEX_INITIALIZER;
_Atomic u32 gc_fin_pending; Object *gc_tombstone;
void gc_finalizable(Object *o); void gc_finalizable(Object *o) { pthread_mutex_lock(&fin_lock); ov_add(&finalizable, o); pthread_mutex_unlock(&fin_lock); }
void gc_unfinalizable(Object *o); void gc_unfinalizable(Object *o) { pthread_mutex_lock(&fin_lock); for (u32 i = finalizable.n; i--;) if (finalizable.v[i] == o) { finalizable.v[i] = finalizable.v[--finalizable.n]; break; } pthread_mutex_unlock(&fin_lock); }
Object *gc_next_final(void); Object *gc_next_final(void) { pthread_mutex_lock(&fin_lock); Object *o = fqueue.n ? fqueue.v[--fqueue.n] : NULL; pthread_mutex_unlock(&fin_lock); return o; }
void gc_ephemerons(Array *a) { pthread_mutex_lock(&fin_lock); ov_add(&ephs, &a->o); pthread_mutex_unlock(&fin_lock); }

// ---- đánh dấu ----
static Object **mstack; static u64 mtop; static Class *eph_class, *crit_class;
void gc_classes(void); void gc_classes(void) { // tìm sẵn lúc khởi động: tìm trong lúc GC thì phải xin clr_lock, mà luồng đang giữ clr_lock có thể đang đợi heap_lock hay đã bị dừng
    eph_class = cls_get("System.Runtime.CompilerServices", "Ephemeron"); crit_class = cls_get("System.Runtime.ConstrainedExecution", "CriticalFinalizerObject");
}
static inline void mark(Object *o) {
    if (!o) return;
    const u64 i = MIDX(o); const u64 bit = 1ull << (i & 63); u64 *w = &marks[i >> 6];
    if (*w & bit) return;
    *w |= bit; mstack[mtop++] = o; // chưa đọc *o ở đây: đối tượng thường không nằm sẵn trong bộ đệm
}
static inline void scan_obj(Object *o) {
    Class *c = o->cls; if (!c->has_refs) return;
    if (c->kind == K_SZARRAY || c->kind == K_MDARRAY) {
        Array *a = (Array *)o; Class *e = c->elem;
        if (e->st == S_REF) { Object **v = ARR(a, Object *); for (i32 i = 0; i < a->len; i++) mark(v[i]); }
        else if (e == eph_class) return;
        else { u8 *p = a->data; for (i32 i = 0; i < a->len; i++, p += e->vsize) for (u32 k = 0; k < e->nrefs; k++) mark(*(Object **)(p + e->refs[k])); }
    } else { u8 *p = (u8 *)o + OBJ_HDR; const u32 n = c->nrefs, *f = c->refs; for (u32 k = 0; k < n; k++) mark(*(Object **)(p + f[k])); }
}
static void drain(void) { // lấy khỏi ngăn xếp thì gọi trước bộ nhớ của nó rồi xếp qua một hàng ngắn; tới lượt quét thì dữ liệu đã về
    enum { AHEAD = 16 }; Object *q[AHEAD] = { 0 }; u32 h = 0, idle = 0;
    while (mtop || idle < AHEAD) {
        Object *o = q[h];
        if (mtop) { q[h] = mstack[--mtop]; __builtin_prefetch(q[h]); idle = 0; } else { q[h] = NULL; idle++; } // idle = AHEAD: cả vòng không nạp thêm gì, hàng đã rỗng
        h = (h + 1) % AHEAD;
        if (o) scan_obj(o);
    }
}
static void scan(const void *from, const void *to) {
    for (u64 *p = (u64 *)(((u64)from + 7) & ~7ull); (void *)(p + 1) <= to; p++) { const u64 off = *p - (u64)heap; if (off < (u64)hi_blk * BLK) { Object *o = gc_find((void *)*p); if (o) { mark(o); if (mtop > 1 << 16) drain(); } } }
}
extern Class *clr_static_list(void); extern Class **clr_tls_classes; extern u32 clr_ntls;
void str_roots(void (*f)(Object *));
static void finish_sweep(void) { // sau lượt này: ô đang dùng khi và chỉ khi đầu khác 0
    for (u32 i = 0; i < hi_blk; i++) if (blk[i].kind == 1) {
        u8 *base = blk_at(i); const u32 cell = blk[i].cell, end = blk[i].n * cell;
        for (u32 at = blk[i].sweep; at < end; at += cell) if (!MARKED(base + at)) ((Object *)(base + at))->cls = NULL;
        blk[i].sweep = end;
    }
}
static double now(void) { struct timespec s; clock_gettime(CLOCK_MONOTONIC, &s); return (double)s.tv_sec * 1e3 + (double)s.tv_nsec / 1e6; }
static void eph_mark(void) { // khoá còn sống giữ giá trị; phải chạy lại sau khi finalizer làm khoá sống lại
    for (bool again = true; again;) { again = false;
        for (u32 i = 0; i < ephs.n; i++) if (MARKED(ephs.v[i])) { Array *a = (Array *)ephs.v[i]; Object **v = ARR(a, Object *); for (i32 k = 0; k < a->len; k++) if (v[2 * k] && (v[2 * k] == gc_tombstone || MARKED(v[2 * k])) && v[2 * k + 1] && !MARKED(v[2 * k + 1])) { mark(v[2 * k + 1]); again = true; } }
        drain();
    }
}
static __attribute__((noinline)) void collect(ClrThread *self_) { // đang giữ heap_lock
    save_regs(self_->regs); self_->host_sp = stack_top(); const double t0 = clr_trace ? now() : 0;
    if (!mstack) { mstack = (mmap)(NULL, heap_max / 4, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0); if (mstack == MAP_FAILED) die("clr: không xin được ngăn xếp đánh dấu"); }
    // các khoá mà GC cần cũng phải lấy trước khi dừng luồng khác
    pthread_mutex_lock(&threads_lock); pthread_mutex_lock(&roots_lock); pthread_mutex_lock(&gch_lock); pthread_mutex_lock(&fin_lock);
    extern pthread_mutex_t str_lock; pthread_mutex_lock(&str_lock);
    u32 ep = atomic_fetch_add(&epoch, 1) + 1; if (!ep) ep = atomic_fetch_add(&epoch, 1) + 1; atomic_store(&running, ep);
    bool any = false; for (ClrThread *t = clr_threads; t; t = t->next) if (t != self_) {
        any |= !atomic_load(&t->native);
        for (int spin = 0; !atomic_load(&t->native) && atomic_load(&t->parked) != ep; spin++) {
            if (spin % 200 == 0 && !atomic_load(&t->park_req)) pthread_kill(t->pt, gc_sig());
            if (spin < 50) sched_yield(); else { struct timespec s = { 0, 20000 }; nanosleep(&s, NULL); }
        }
    }
    gc_any = any; finish_sweep();
    memset(marks, 0, (u64)hi_blk * BLK / 128);
    mtop = 0;
    for (u32 i = 0; i < nroots; i++) mark(*(Object **)roots[i]);
    for (Class *c = clr_static_list(); c; c = c->next_static) for (u32 k = 0; k < c->nsrefs; k++) mark(*(Object **)(c->statics + c->srefs[k]));
    str_roots(mark);
    for (u32 i = 0; i < ngch; i++) { GcH *g = &gch[i / GCH_CHUNK][i % GCH_CHUNK]; if (g->used && g->kind >= 2) mark(g->o); }
    for (u32 i = 0; i < fqueue.n; i++) mark(fqueue.v[i]);
    mark(gc_tombstone);
    for (ClrThread *t = clr_threads; t; t = t->next) {
        mark(t->thread_obj); mark(t->internal); mark(t->unw_exc); mark(t->wait_on); mark(t->abort_state); mark(t->context);
        if (t->fr) { u8 *top = t->fr->fp + (t->fr->m ? t->fr->m->frame : 0) + 256; if (top > t->stack_end) top = t->stack_end; scan(t->stack, top); }
        scan(t->host_sp, t->host_base); scan(t->regs, t->regs + 12);
        if (t->asp0) scan(t->asp0, t->fr ? t->fr->asp : t->asp0);
        for (u32 k = 0; k < t->ntls && k < clr_ntls; k++) if (t->tls[k]) { Class *c = clr_tls_classes[k]; for (u32 q = 0; q < c->ntrefs; q++) mark(*(Object **)(t->tls[k] + c->trefs[q])); }
        drain();
    }
    drain();
    eph_mark();
    // con trỏ yếu ngắn hạn mất trước khi finalizer làm sống lại
    for (u32 i = 0; i < ngch; i++) { GcH *g = &gch[i / GCH_CHUNK][i % GCH_CHUNK]; if (g->used && g->kind == 0 && g->o && !MARKED(g->o)) g->o = NULL; }
    { u32 k = 0, q0 = fqueue.n; for (u32 i = 0; i < finalizable.n; i++) { Object *o = finalizable.v[i]; if (MARKED(o)) finalizable.v[k++] = o; else ov_add(&fqueue, o); } finalizable.n = k;
      { Class *const crit = crit_class; u32 a = q0; for (u32 i = q0; crit && i < fqueue.n; i++) if (cls_is(fqueue.v[i]->cls, crit)) { Object *o = fqueue.v[i]; fqueue.v[i] = fqueue.v[a]; fqueue.v[a++] = o; } } // lấy từ cuối: loại Critical chạy sau cùng
      for (u32 i = q0; i < fqueue.n; i++) mark(fqueue.v[i]); drain(); eph_mark(); if (fqueue.n) atomic_store(&gc_fin_pending, 1); }
    { u32 k = 0; for (u32 i = 0; i < ephs.n; i++) if (MARKED(ephs.v[i])) { Array *a = (Array *)ephs.v[i]; Object **v = ARR(a, Object *); for (i32 q = 0; q < a->len; q++) if (v[2 * q] && v[2 * q] != gc_tombstone && !MARKED(v[2 * q])) { v[2 * q] = gc_tombstone; v[2 * q + 1] = NULL; } ephs.v[k++] = ephs.v[i]; } ephs.n = k; }
    for (u32 i = 0; i < ngch; i++) { GcH *g = &gch[i / GCH_CHUNK][i % GCH_CHUNK]; if (g->used && g->kind == 1 && g->o && !MARKED(g->o)) g->o = NULL; }
    // xếp lại các khối
    memset(avail, 0, sizeof avail); live_bytes = 0; free_list = 0; nfree = 0;
    for (ClrThread *t = clr_threads; t; t = t->next) { for (int i = 0; i < NSC; i++) t->allocated -= t->cache[i].end - t->cache[i].cur; memset(t->cache, 0, sizeof t->cache); }
    for (u32 i = hi_blk; i--;) {
        Blk *b = &blk[i];
        if (b->kind == 1) {
            u64 *w = &marks[MIDX(blk_at(i)) >> 6]; u32 live = 0; for (int k = 0; k < BLK / 1024; k++) live += (u32)__builtin_popcountll(w[k]);
            b->owned = 0; b->dirty = 1; b->sweep = 0;
            if (!live) give_block(i); else { live_bytes += (i64)live * b->cell; if (live < b->n) { b->next = avail[b->sc]; avail[b->sc] = i + 1; } else b->sweep = b->n * b->cell; }
        } else if (b->kind == 2) { if (MARKED(blk_at(i))) live_bytes += (i64)b->n * BLK; else { const u32 n = b->n; if (n >= 16) madvise(blk_at(i), (u64)n * BLK, MADV_DONTNEED); for (u32 k = n; k--;) give_block(i + k); } }
        else if (b->kind == 0) { b->next = free_list; free_list = i + 1; nfree++; }
    }
    { // danh sách trống đã có thể trùng: dựng lại cho chắc
        free_list = 0; nfree = 0; for (u32 i = hi_blk; i--;) if (!blk[i].kind) { blk[i].next = free_list; free_list = i + 1; nfree++; }
    }
    used_since = 0; atomic_store(&budget, live_bytes > MIN_BUDGET ? live_bytes : MIN_BUDGET); gc_count++;
    atomic_store(&running, 0); futex_wake(&running);
    pthread_mutex_unlock(&str_lock); pthread_mutex_unlock(&fin_lock); pthread_mutex_unlock(&gch_lock); pthread_mutex_unlock(&roots_lock); pthread_mutex_unlock(&threads_lock);
    if (clr_trace) fprintf(stderr, "vigil-clr: GC lượt %u, còn sống %.1f MB, %.1f ms\n", gc_count, (double)live_bytes / 1048576, now() - t0);
    if (atomic_load(&gc_fin_pending)) { extern void clr_fin_wake(void); clr_fin_wake(); }
}
// GC.Collect gọi liền tay: giữa hai lượt để các luồng đang chạy có ít nhất bằng ấy thời gian (tối thiểu 0,1 ms), không thì chúng vừa dậy đã phải dừng tiếp
static double last_end, last_ms;
void gc_collect(ClrThread *t) {
    heap_get(); const double wait = gc_any ? last_end + (last_ms > 0.1 ? last_ms : 0.1) - now() : 0; const u32 g = atomic_load(&heap_grant); pthread_mutex_unlock(&heap_lock);
    if (wait > 0 && wait < 1000) { struct timespec s = { 0, (long)(wait * 1e6) }; nanosleep(&s, NULL); }
    for (int i = 0; i < 200 && atomic_load(&heap_wait) && atomic_load(&heap_grant) == g; i++) { struct timespec s = { 0, 10000 }; nanosleep(&s, NULL); }
    heap_get(); const double t0 = now(); collect(t); last_end = now(); last_ms = last_end - t0; pthread_mutex_unlock(&heap_lock);
}
i64 gc_thread_bytes(ClrThread *t); i64 gc_thread_bytes(ClrThread *t) { i64 n = t->allocated; for (int i = 0; i < NSC; i++) n -= t->cache[i].end - t->cache[i].cur; return n; } // số byte luồng này đã cấp từ trước tới nay
i64 gc_total(void) { return live_bytes + used_since; }
void gc_thread_flush(ClrThread *t) { // luồng kết thúc: phần dải còn trống để lượt GC sau thu lại
    heap_get(); for (int i = 0; i < NSC; i++) if (t->cache[i].block) blk[(u32)(u64)t->cache[i].block - 1].owned = 0; memset(t->cache, 0, sizeof t->cache); pthread_mutex_unlock(&heap_lock);
}
