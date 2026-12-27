// Vòng chạy, gọi qua lại giữa mã Windows và mã C, và trạng thái luồng.
#include "nt_thieu.h"
#include "frame_log.h"
#include <strings.h>
#include <signal.h>
#include <stdarg.h>
#include <sys/mman.h>
#include <unistd.h>

bool use_jit, tso, trace_api;
_Atomic u64 blocks_made, insns_made, host_bytes;
__thread Thread *self;
Thread *fl_current(void);
Thread *fl_current(void) { return self; }
extern void fl_forget(Cpu *) __attribute__((weak));
u64 peb_address; // pe.c cấp

void die(const char *fmt, ...) {
    va_list a;
    va_start(a, fmt);
    fflush(stdout);
    fprintf(stderr, "vigil: ");
    vfprintf(stderr, fmt, a);
    fputc('\n', stderr);
    va_end(a);
    api_report();
    _exit(127);
}

// ---- cửa vào Windows API: mỗi hàm một mẩu mã F4 <số thứ tự> ở địa chỉ mà mã Windows gọi được ----
enum { STUB = 16, STUB_MAX = 32768 };
#define STUB_RETURN 0xffffffffu
static u8 *stubs;
static struct { ApiFn fn; const char *dll, *name; } natives[STUB_MAX];
static u32 native_count;
static u8 groups[STUB_MAX];
int native_group(u32 k) { return k < STUB_MAX && groups[k] ? groups[k] : CPU_FRAMELOG_OTHER; }
int fl_group(const char *s) {
    if (!s) return CPU_FRAMELOG_OTHER;
    if (!strncasecmp(s, "ntdll", 5) || !strncasecmp(s, "kernel32", 8) || !strncasecmp(s, "kernelbase", 10)) return CPU_FRAMELOG_NT;
    if (strcasestr(s, "d3d") || strcasestr(s, "dxgi") || strcasestr(s, "direct3d")) return CPU_FRAMELOG_D3D;
    if (!strncasecmp(s, "user32", 6) || !strncasecmp(s, "win32u", 6)) return CPU_FRAMELOG_GUI;
    return CPU_FRAMELOG_OTHER;
}
static pthread_mutex_t native_lock = PTHREAD_MUTEX_INITIALIZER;
static u64 return_stub;

u64 native_stub(const char *dll, const char *name, ApiFn fn); // pe.c dùng
u64 native_stub(const char *dll, const char *name, ApiFn fn) { // fn NULL: hàm engine chưa viết, chỉ báo khi bị gọi
    pthread_mutex_lock(&native_lock);
    if (native_count == STUB_MAX) die("quá nhiều hàm API");
    u32 k = native_count++;
    groups[k] = fl_group(dll);
    natives[k].fn = fn; natives[k].dll = dll; natives[k].name = name;
    u8 *p = stubs + STUB * k;
    memcpy(p + 1, &k, 4);
    p[0] = 0xf4;
    pthread_mutex_unlock(&native_lock);
    return (u64)p;
}

// VIGIL_TRACE="d3d12,dxgi.,CreateFile": --trace chỉ in hàm có chứa một trong các mẩu này, hàm khác vẫn chạy đường nhanh
static bool traced(u32 k) {
    static const char *only; static u8 seen[STUB_MAX]; static bool asked;    // seen: 1 có, 2 không
    if (!trace_api) return false;
    if (!asked) { only = getenv("VIGIL_TRACE"); asked = true; }
    if (!only) return true;
    if (!seen[k]) {
        char full[200]; bool yes = false; snprintf(full, sizeof full, "%s.%s", natives[k].dll ? natives[k].dll : "", natives[k].name ? natives[k].name : "");
        for (const char *p = only; *p && !yes; ) { char t[64]; size_t n = strcspn(p, ","); snprintf(t, sizeof t, "%.*s", (int)n, p); yes = *t && strcasestr(full, t); p += n; if (*p) p++; }
        seen[k] = yes ? 1 : 2;
    }
    return seen[k] == 1;
}
static inline bool api_leave(Cpu *c) { // true: có bên muốn dừng luồng này
    if (!gate_light) { atomic_store(&c->in_api, 0); return atomic_load(&c->poll); }
    atomic_store_explicit(&c->in_api, 0, memory_order_relaxed);
    atomic_signal_fence(memory_order_seq_cst);
    bool stop = atomic_load_explicit(&c->poll, memory_order_relaxed);
    atomic_thread_fence(stop ? memory_order_seq_cst : memory_order_acquire); // dừng: bên kia phải thấy in_api tắt trước khi thấy thanh ghi đổi
    return stop;
}
void native_call(Cpu *c, u32 k);
void native_call(Cpu *c, u32 k) {
    if (k == STUB_RETURN) { c->stop = 1; return; }
    if (k >= STUB_MAX || !natives[k].name) { // cửa API nằm rải rác (pe.c dựng ảnh cho từng DLL), nên F4 nào không mang số đã cấp thì là HLT thật
        c->trap = 0xC0000096; raise(SIGILL);
        die("HLT tại rip %#lx", (long)c->rip);
    }
    bool audit = opt_on(OPT_API_ERRORS);
    if (!natives[k].fn && audit) api_error(natives[k].dll,natives[k].name,127);
    if (!natives[k].fn) die("chưa có hàm %s.%s, bị gọi từ %#lx", natives[k].dll, natives[k].name, (long)*(u64 *)c->r[RSP]);
    c->native++;
    atomic_store_explicit(&c->in_api, 1, memory_order_release);
    bool show = traced(k);
    if (show) fprintf(stderr, "[%u] %s.%s(%lx, %lx, %lx, %lx)\n", self->id, natives[k].dll, natives[k].name, (long)c->r[RCX], (long)c->r[RDX], (long)c->r[R8], (long)c->r[R9]);
    u64 stamp = audit ? api_error_stamp : 0;
    u32 before = audit ? get_err(c) : 0;
    u64 v = fl_detail() ? fl_api(c, natives[k].fn, native_group(k)) : natives[k].fn(c); // rip vẫn ở cửa API trong lúc này: phần ngoại lệ dựa vào đó
    if (audit) api_result(natives[k].dll,natives[k].name,v,stamp == api_error_stamp ? before : 0,get_err(c));
    if (show) fprintf(stderr, "[%u] %s = %lx\n", self->id, natives[k].name, (long)v);
    c->r[RAX] = v;
    c->rip = *(u64 *)c->r[RSP];
    c->r[RSP] += 8;
    // Một bên bật poll rồi xem in_api, bên này tắt in_api rồi xem poll: ít nhất một bên thấy bên kia.
    if (api_leave(c)) c->stop |= 2;
}

// Cho jit.c gọi thẳng hàm C của một cửa API. NULL: phải đi qua native_call ở trên
const char *native_info(u32 k, void **fn);
const char *native_info(u32 k, void **fn) {
    if (k >= STUB_MAX || !natives[k].fn || traced(k)) return NULL;
    memcpy(fn, &natives[k].fn, sizeof(*fn));
    return natives[k].name ? natives[k].name : "";
}

bool native_label(u32 k, char *out, size_t cap);
bool native_label(u32 k, char *out, size_t cap) {
    if (k >= STUB_MAX || !natives[k].name || !*natives[k].name) return false;
    snprintf(out, cap, "%s.%s", natives[k].dll ? natives[k].dll : "?", natives[k].name);
    return true;
}
// Tên hàm của cửa API đang đứng ở rip, cho báo cáo ngăn xếp. false: rip không phải cửa API
bool native_at(u64 rip, char *out, size_t cap);
bool native_at(u64 rip, char *out, size_t cap) {
    u32 k; if (!rip || (rip - (u64)stubs >= STUB * STUB_MAX && !module_at(rip))) return false;
    if (*(u8 *)rip != 0xf4) return false;
    memcpy(&k, (u8 *)rip + 1, 4);
    return native_label(k, out, cap);
}

// Hàm ghi lệnh vẽ và hàm của thiết bị D3D12: chỉ đọc tham số game đưa vào, mà luật API cấm luồng khác sửa chúng giữa chừng. Fence, Map, QueryInterface
// của đối tượng khác không nằm trong nhóm này: game đọc chúng rồi đọc tiếp dữ liệu do bên khác ghi, nên thứ tự các lần đọc phải giữ.
bool native_draw(u32 k);
bool native_draw(u32 k) { return k < STUB_MAX && natives[k].dll && (!strcmp(natives[k].dll, "ID3D12GraphicsCommandList") || !strcmp(natives[k].dll, "ID3D12Device")); }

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
typedef struct { u64 rip; Insn i; u8 raw[16]; } Decoded; // raw: byte gốc, để thấy chương trình tự sửa mã mà không báo (Java)
enum { DECODED = 1 << 13, DECODED_JIT = 1 << 8 }; // có bộ dịch thì chỉ vài lệnh lẻ qua đây: 8192 ô là hơn nửa MB cho mỗi luồng
static __thread Decoded *decoded;
static __thread u32 decoded_epoch;
static _Atomic u32 code_epoch;

void x87_slow(Cpu *c);
static void step(Cpu *c) {
    if (__builtin_expect(c->ftag & 0x300, 0)) x87_slow(c); // bộ dịch để x87 ở dạng riêng
    u32 now = atomic_load_explicit(&code_epoch, memory_order_acquire), size = use_jit ? DECODED_JIT : DECODED;
    if (!decoded || decoded_epoch != now) {
        if (!decoded) decoded = calloc(size, sizeof(*decoded)); else memset(decoded, 0, size * sizeof(*decoded));
        if (!decoded) die("hết bộ nhớ");
        decoded_epoch = now;
    }
    Decoded *e = &decoded[(c->rip * 0x9e3779b97f4a7c15ull) >> 51 & (size - 1)];
    if (!c->rip || e->rip != c->rip || memcmp(e->raw, (const void *)c->rip, e->i.len)) { // 0 cũng là dấu ô trống, không được chạy lệnh cũ
        e->rip = 0; // decode có thể vấp trang cấm và nhảy ra ngoài: không để lại ô nửa vời
        bool ok = decode((const u8 *)c->rip, c->rip, &e->i);
        if (ok && e->i.len <= sizeof e->raw) { memcpy(e->raw, (const void *)c->rip, e->i.len); e->rip = c->rip; }
    }
    execute(c, &e->i, c->rip + e->i.len);
}

void thread_poll(Cpu *c); // nt_thread.c: SuspendThread, TerminateThread
// jit.c
bool jit_run(Cpu *c, bool call);
void jit_out(Cpu *c, bool out);
void jit_drop(u64 at, u64 bytes);
void jit_thread_free(Cpu *c);

void run_loop(Cpu *c);
void run_first(Cpu *c);
void run_loop(Cpu *c) {
    for (;;) {
        if (__builtin_expect(atomic_load(&c->poll), 0)) { c->stop &= ~2u; jit_out(c, true); thread_poll(c); jit_out(c, false); }
        if (c->stop & 1) break;
        c->stop = 0;
        if (!use_jit || !jit_run(c, false)) step(c);
    }
    c->stop = 0;
}
void run_first(Cpu *c) { // vào một hàm khách: thường thì nó chạy trọn trong lượt này
    bool halt = api_leave(c);
    c->stop = 0;
    if (__builtin_expect(use_jit && !halt, 1)) jit_run(c, true);
    if (__builtin_expect(c->stop & 1, 1)) c->stop = 0; else run_loop(c);
}

void code_changed(u64 at, u64 bytes) {
    atomic_fetch_add(&code_epoch, 1);
    if (use_jit) jit_drop(at, bytes);
}

void enable_tso(void) {
    if (tso) return;
    tso = true;
    if (use_jit) jit_flush();
}

// frame_run cất những thanh ghi mà hàm C phải giữ vào jb rồi sang run_first. frame_jump lấy lại chúng rồi sang run_loop, và run_loop trả về đúng chỗ gọi
// frame_run. Nhìn từ C thì frame_run chỉ trả về một lần, nên không cần setjmp, vốn nặng hơn và bắt trình biên dịch cất mọi biến ra ngăn xếp.
void frame_run(void *jb, Cpu *c);
_Noreturn void frame_jump(void *jb, Cpu *c);
#if defined(__aarch64__)
__asm__(".text\n.p2align 4\n.globl frame_run\n.hidden frame_run\n.type frame_run, %function\nframe_run:\n"
        "stp x19, x20, [x0]\nstp x21, x22, [x0, #16]\nstp x23, x24, [x0, #32]\nstp x25, x26, [x0, #48]\nstp x27, x28, [x0, #64]\nstp x29, x30, [x0, #80]\n"
        "mov x2, sp\nstp d8, d9, [x0, #96]\nstp d10, d11, [x0, #112]\nstp d12, d13, [x0, #128]\nstp d14, d15, [x0, #144]\nstr x2, [x0, #160]\nmov x0, x1\nb run_first\n"
        ".globl frame_jump\n.hidden frame_jump\n.type frame_jump, %function\nframe_jump:\n"
        "ldp x19, x20, [x0]\nldp x21, x22, [x0, #16]\nldp x23, x24, [x0, #32]\nldp x25, x26, [x0, #48]\nldp x27, x28, [x0, #64]\nldp x29, x30, [x0, #80]\n"
        "ldr x2, [x0, #160]\nldp d8, d9, [x0, #96]\nldp d10, d11, [x0, #112]\nldp d12, d13, [x0, #128]\nldp d14, d15, [x0, #144]\nmov sp, x2\nmov x0, x1\nb run_loop\n");
#elif defined(__x86_64__)
__asm__(".text\n.p2align 4\n.globl frame_run\n.hidden frame_run\n.type frame_run, @function\nframe_run:\n"
        "mov %rbx, (%rdi)\nmov %rbp, 8(%rdi)\nmov %r12, 16(%rdi)\nmov %r13, 24(%rdi)\nmov %r14, 32(%rdi)\nmov %r15, 40(%rdi)\nmov %rsp, 48(%rdi)\n"
        "mov (%rsp), %rax\nmov %rax, 56(%rdi)\nmov %rsi, %rdi\njmp run_first@PLT\n"
        ".globl frame_jump\n.hidden frame_jump\n.type frame_jump, @function\nframe_jump:\n"
        "mov (%rdi), %rbx\nmov 8(%rdi), %rbp\nmov 16(%rdi), %r12\nmov 24(%rdi), %r13\nmov 32(%rdi), %r14\nmov 40(%rdi), %r15\nmov 48(%rdi), %rsp\n"
        "mov 56(%rdi), %rax\nmov %rax, (%rsp)\nmov %rsi, %rdi\njmp run_loop@PLT\n");
#else
#error "cần viết frame_run cho loại máy này"
#endif
_Static_assert(sizeof(sigjmp_buf) >= 168, "chỗ cất trong CallFrame quá nhỏ");

u64 guest_call(Cpu *c, u64 fn, int n, const u64 *a) {
    if (__builtin_expect(wow_on, 0)) return wow_call(c, fn, n, a); // EXE 32 bit: nt_wow.c
    CallFrame f; // không khởi tạo cả jb: 300 byte
    f.prev = self->frames; f.rsp = c->r[RSP];
    u64 r[16], rip = c->rip;
    u32 in_api = atomic_load_explicit(&c->in_api, memory_order_relaxed);
    memcpy(r, c->r, sizeof(r)); // hàm C đang gọi còn đọc tham số của nó trong c->r
    u64 sp = (f.rsp - 8 * (u64)(n < 4 ? 4 : n)) & ~15ull;
    switch (n) {
    default: for (int k = 4; k < n; k++) ((u64 *)sp)[k] = a[k]; // fall through
    case 4: c->r[R9] = a[3]; // fall through
    case 3: c->r[R8] = a[2]; // fall through
    case 2: c->r[RDX] = a[1]; // fall through
    case 1: c->r[RCX] = a[0]; // fall through
    case 0: break;
    }
    sp -= 8;
    *(u64 *)sp = return_stub;
    c->r[RSP] = sp;
    c->rip = fn;
    self->frames = &f;
    frame_run(&f.jb, c); // guest_resume quay về đây khi longjmp hay unwind dừng ở khung nằm trong lần gọi này
    self->frames = f.prev;
    u64 v = c->r[RAX];
    memcpy(c->r, r, sizeof(r));
    c->rip = rip;
    atomic_store_explicit(&c->native, atomic_load_explicit(&c->native, memory_order_relaxed) + 1, memory_order_relaxed); // chỉ luồng này ghi
    atomic_store_explicit(&c->in_api, in_api, memory_order_release);
    return v;
}

void guest_resume(Cpu *c) {
    CallFrame *f = self->frames;
    if (!f) die("guest_resume ngoài mọi lần gọi");
    while (f->prev && f->rsp <= c->r[RSP]) f = f->prev; // lần gọi bắt đầu ở dưới nơi muốn tới thì đã bị bỏ lại
    self->frames = f;
    c->stop = 0;
    frame_jump(&f->jb, c);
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
    *(u64 *)(m + 0x1478) = t->stack_low; // DeallocationStack
    *(u64 *)(m + TEB_SELF) = (u64)m;
    *(u64 *)(m + TEB_PID) = (u64)getpid();
    *(u64 *)(m + TEB_TID) = t->id;
    *(u64 *)(m + TEB_PEB) = peb_address;
    return t;
}

void thread_free(Thread *t) { // luồng tự gọi cho chính nó, hoặc luồng mẹ gọi khi con chưa từng chạy
    if (t == self || !self) { free(decoded); decoded = NULL; }
    if (fl_forget) fl_forget(&t->cpu);
    jit_thread_free(&t->cpu);
    munmap(t->teb, t->stack_high - (u64)t->teb);
    free(t);
}
