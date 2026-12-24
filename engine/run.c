// Vòng chạy, gọi qua lại giữa mã Windows và mã C, và trạng thái luồng.
#include "nt.h"
#include <stdarg.h>
#include <sys/mman.h>
#include <unistd.h>

bool use_jit, tso, trace_api;
_Atomic u64 blocks_made, insns_made, host_bytes;
__thread Thread *self;
u64 peb_address; // pe.c cấp

void die(const char *fmt, ...) {
    va_list a;
    va_start(a, fmt);
    fflush(stdout);
    fprintf(stderr, "vigil: ");
    vfprintf(stderr, fmt, a);
    fputc('\n', stderr);
    va_end(a);
    _exit(127);
}

// ---- cửa vào Windows API: mỗi hàm một mẩu mã F4 <số thứ tự> ở địa chỉ mà mã Windows gọi được ----
enum { STUB = 16, STUB_MAX = 32768 };
#define STUB_RETURN 0xffffffffu
static u8 *stubs;
static struct { ApiFn fn; const char *dll, *name; } natives[STUB_MAX];
static u32 native_count;
static pthread_mutex_t native_lock = PTHREAD_MUTEX_INITIALIZER;
static u64 return_stub;

u64 native_stub(const char *dll, const char *name, ApiFn fn); // pe.c dùng
u64 native_stub(const char *dll, const char *name, ApiFn fn) { // fn NULL: hàm engine chưa viết, chỉ báo khi bị gọi
    pthread_mutex_lock(&native_lock);
    if (native_count == STUB_MAX) die("quá nhiều hàm API");
    u32 k = native_count++;
    natives[k].fn = fn; natives[k].dll = dll; natives[k].name = name;
    u8 *p = stubs + STUB * k;
    memcpy(p + 1, &k, 4);
    p[0] = 0xf4;
    pthread_mutex_unlock(&native_lock);
    return (u64)p;
}

void native_call(Cpu *c, u32 k);
void native_call(Cpu *c, u32 k) {
    if (k == STUB_RETURN) { c->stop = 1; return; }
    if (k >= STUB_MAX || !natives[k].name) die("gọi cửa API lạ %u", k);
    if (!natives[k].fn) die("chưa có hàm %s.%s, bị gọi từ %#lx", natives[k].dll, natives[k].name, (long)*(u64 *)c->r[RSP]);
    c->native++;
    atomic_store_explicit(&c->in_api, 1, memory_order_release);
    if (trace_api) fprintf(stderr, "[%u] %s.%s(%lx, %lx, %lx, %lx)\n", self->id, natives[k].dll, natives[k].name, (long)c->r[RCX], (long)c->r[RDX], (long)c->r[R8], (long)c->r[R9]);
    u64 v = natives[k].fn(c); // rip vẫn ở cửa API trong lúc này: phần ngoại lệ dựa vào đó
    if (trace_api) fprintf(stderr, "[%u] %s = %lx\n", self->id, natives[k].name, (long)v);
    c->r[RAX] = v;
    c->rip = *(u64 *)c->r[RSP];
    c->r[RSP] += 8;
    // Một bên bật poll rồi xem in_api, bên này tắt in_api rồi xem poll: ít nhất một bên thấy bên kia.
    atomic_store(&c->in_api, 0);
    if (atomic_load(&c->poll)) c->stop |= 2;
}

void run_init(void) {
    decode_init();
    size_t n = STUB * (STUB_MAX + 1);
    stubs = mmap(NULL, n, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    if (stubs == MAP_FAILED) die("không cấp được vùng cửa API");
    u32 k = STUB_RETURN;
    return_stub = (u64)(stubs + STUB * STUB_MAX);
    memcpy((u8 *)return_stub + 1, &k, 4);
    *(u8 *)return_stub = 0xf4;
}

// Khi không dịch được: chạy từng lệnh, giữ lệnh đã giải mã trong một bảng nhỏ của từng luồng.
typedef struct { u64 rip; Insn i; } Decoded;
enum { DECODED = 1 << 13 };
static __thread Decoded *decoded;
static __thread u32 decoded_epoch;
static _Atomic u32 code_epoch;

static void step(Cpu *c) {
    u32 now = atomic_load_explicit(&code_epoch, memory_order_acquire);
    if (!decoded || decoded_epoch != now) {
        if (!decoded) decoded = calloc(DECODED, sizeof(*decoded)); else memset(decoded, 0, DECODED * sizeof(*decoded));
        if (!decoded) die("hết bộ nhớ");
        decoded_epoch = now;
    }
    Decoded *e = &decoded[(c->rip * 0x9e3779b97f4a7c15ull) >> 51];
    if (e->rip != c->rip) {
        e->rip = 0; // decode có thể vấp trang cấm và nhảy ra ngoài: không để lại ô nửa vời
        bool ok = decode((const u8 *)c->rip, c->rip, &e->i);
        if (ok) e->rip = c->rip;
    }
    execute(c, &e->i, c->rip + e->i.len);
}

void thread_poll(Cpu *c); // nt_thread.c: SuspendThread, TerminateThread
static void loop(Cpu *c) {
    for (;;) {
        if (atomic_load_explicit(&c->poll, memory_order_relaxed)) { c->stop &= ~2u; thread_poll(c); }
        if (c->stop & 1) break;
        c->stop = 0;
        if (use_jit) {
            void *code = jit_find(c->rip);
            if (!code) code = jit_block(c->rip);
            if (code) { jit_enter(c, code); continue; }
        }
        step(c);
    }
    c->stop = 0;
}

void code_changed(u64 at, u64 bytes) {
    (void)at; (void)bytes;
    atomic_fetch_add(&code_epoch, 1);
    if (use_jit) jit_flush();
}

void enable_tso(void) {
    if (tso) return;
    tso = true;
    if (use_jit) jit_flush();
}

u64 guest_call(Cpu *c, u64 fn, int n, const u64 *a) {
    static const u8 g[4] = { RCX, RDX, R8, R9 };
    CallFrame f = { .prev = self->frames, .rsp = c->r[RSP] };
    u64 r[16], rip = c->rip;
    u32 in_api = atomic_load_explicit(&c->in_api, memory_order_relaxed);
    memcpy(r, c->r, sizeof(r)); // hàm C đang gọi còn đọc tham số của nó trong c->r
    u64 sp = (f.rsp - 8 * (u64)(n < 4 ? 4 : n)) & ~15ull;
    for (int k = 0; k < n; k++) { if (k < 4) c->r[g[k]] = a[k]; else ((u64 *)sp)[k] = a[k]; }
    sp -= 8;
    *(u64 *)sp = return_stub;
    c->r[RSP] = sp;
    c->rip = fn;
    self->frames = &f;
    sigsetjmp(f.jb, 0); // guest_resume quay về đây khi longjmp hay unwind dừng ở khung nằm trong lần gọi này
    atomic_store(&c->in_api, 0);
    loop(c);
    self->frames = f.prev;
    u64 v = c->r[RAX];
    memcpy(c->r, r, sizeof(r));
    c->rip = rip;
    c->native++;
    atomic_store_explicit(&c->in_api, in_api, memory_order_release);
    return v;
}

void guest_resume(Cpu *c) {
    CallFrame *f = self->frames;
    if (!f) die("guest_resume ngoài mọi lần gọi");
    while (f->prev && f->rsp <= c->r[RSP]) f = f->prev; // lần gọi bắt đầu ở dưới nơi muốn tới thì đã bị bỏ lại
    self->frames = f;
    c->stop = 0;
    siglongjmp(f->jb, 1);
}

enum { TEB_SIZE = 0x4000, GUARD = 0x4000 }; // 16 KB: đủ cho cả máy dùng trang 4 KB lẫn 16 KB
Thread *thread_new(u64 stack_size) {
    static _Atomic u32 next_id = 0x100;
    if (stack_size < 1 << 16) stack_size = 1 << 16;
    stack_size = (stack_size + 0xffff) & ~0xffffull;
    Thread *t = NULL;
    if (posix_memalign((void **)&t, 64, (sizeof(*t) + 63) & ~63ul)) return NULL;
    memset(t, 0, sizeof(*t));
    u8 *m = mmap(NULL, TEB_SIZE + GUARD + stack_size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0);
    if (m == MAP_FAILED) { free(t); return NULL; }
    mprotect(m + TEB_SIZE, GUARD, PROT_NONE);
    t->teb = m;
    t->stack_low = (u64)m + TEB_SIZE + GUARD;
    t->stack_high = t->stack_low + stack_size;
    t->id = atomic_fetch_add(&next_id, 4);
    Cpu *c = &t->cpu;
    c->gs = (u64)m;
    c->thread = t;
    c->r[RSP] = t->stack_high - 0x100;
    c->mxcsr = 0x1f80;
    x87_reset(c);
    c->fcw = 0x27f; // Windows mở luồng với x87 làm tròn 53 bit
    *(u64 *)(m + TEB_STACKBASE) = t->stack_high;
    *(u64 *)(m + TEB_STACKLIMIT) = t->stack_low;
    *(u64 *)(m + TEB_SELF) = (u64)m;
    *(u64 *)(m + TEB_PID) = (u64)getpid();
    *(u64 *)(m + TEB_TID) = t->id;
    *(u64 *)(m + TEB_PEB) = peb_address;
    return t;
}

void thread_free(Thread *t) { // luồng tự gọi cho chính nó, hoặc luồng mẹ gọi khi con chưa từng chạy
    if (t == self || !self) { free(decoded); decoded = NULL; }
    munmap(t->teb, t->stack_high - (u64)t->teb);
    free(t);
}
