// Ngoại lệ có cấu trúc (SEH) của Windows x64, viết theo tài liệu "x64 exception handling" của Microsoft.
//
//   Lượt 1 (dispatch): đi từ chỗ ném lên từng khung, hỏi handler của khung đó có nhận không.
//   Lượt 2 (unwind_to): đi lại từ đầu tới khung nhận, gọi handler để dọn dẹp, rồi đặt thanh ghi và chạy tiếp ở đích.
//
// Mã Windows và mã C của engine lồng nhau được, ví dụ qsort (C) gọi hàm so sánh (Windows) và hàm đó ném ngoại lệ.
// Địa chỉ về của guest_call nằm ngoài mọi module; gặp nó thì cross() lấy CallFrame để nhảy qua phần C rồi đi tiếp.
#define _GNU_SOURCE
#include "nt_obj.h"
#include "frame_log.h"
#include <dlfcn.h>
#include <fcntl.h>
#include <signal.h>
#include <sys/auxv.h>
#include <sys/mman.h>
#include <sys/prctl.h>
#include <ucontext.h>
#include <unistd.h>

u32 module_prot(Module *m, u64 at, u64 *left);
void seh_install_signals(void);
void seh_thread_signals(void);                  // luồng mới gọi trước khi chạy mã Windows: ngăn xếp cho tín hiệu, và trang canh ngăn xếp
void seh_thread_done(void);                     // luồng sắp thoát
void seh_stack_changed(u64 low, u64 high, u8 *state); // fiber đổi ngăn xếp. state: 0 chưa canh, 1 đang canh, 2 trang canh đã bị chạm
bool seh_longjmp(Cpu *c, const void *jump_buffer, int value); // longjmp có chạy __finally và hàm hủy ở giữa. false: không có khung đích, người gọi tự nhảy thẳng
u64 crt_se_translator(void) __attribute__((weak));   // nt_crt.c: hàm mà _set_se_translator đặt
void x87_fxsave(Cpu *c, u64 p);                 // x87.c
void x87_fxrstor(Cpu *c, u64 p);
_Noreturn void seh_raise(Cpu *c, u32 code, u32 flags, int nargs, const u64 *args);
void step_after(u32 eflags);                    // run.c
void wow_first_chance(Cpu *c, u32 code, int n, const u32 *info) __attribute__((weak)); // nt_wow_seh.c
Thread *thread_of_obj(Obj *o); // nt_thread.c
// jit.c có thể cài đặt sau. Trả về 1: lỗi nằm trong mã đã dịch và c đã được chép lại đúng; 0: không phải mã đã dịch; -1: phải nhưng không khôi phục được
int jit_sync(Cpu *c, void *ucontext) __attribute__((weak));

enum { F_NONCONTINUABLE = 1, F_UNWINDING = 2, F_EXIT = 4, F_BAD_STACK = 8, F_NESTED = 0x10, F_TARGET = 0x20, F_COLLIDED = 0x40, F_SOFTWARE = 0x80, F_UNWIND = 0x66 };
enum { CONTINUE_EXECUTION = 0, CONTINUE_SEARCH = 1 };
#define ST_GUARD_PAGE 0x80000001u // chạm trang PAGE_GUARD, nt_core.c đã gỡ canh
#define ST_SINGLE_STEP 0x80000004u
#define ST_FAST_FAIL 0xC0000409u
#define ST_BREAKPOINT 0x80000003u
#define ST_LONGJUMP 0x80000026u
#define ST_CONSOLIDATE 0x80000029u
#define ST_ACCESS 0xC0000005u
#define ST_ILLEGAL 0xC000001Du
#define ST_NONCONTINUABLE 0xC0000025u
#define ST_BAD_DISPOSITION 0xC0000026u
#define ST_UNWIND 0xC0000027u
#define ST_BAD_STACK 0xC0000028u
#define ST_DIV_ZERO 0xC0000094u
#define ST_INT_OVERFLOW 0xC0000095u
#define ST_STACK_OVERFLOW 0xC00000FDu

// ---- cấu trúc của Windows ----
typedef struct { u16 cw, sw; u8 tw, r1; u16 op; u64 ip, dp; u32 mxcsr, mask; V128 st[8], x[16]; u8 pad[96]; } Fx;
typedef struct {
    u64 home[6]; u32 flags, mxcsr; u16 seg[6]; u32 eflags; u64 dr[6];
    u64 r[16], rip;            // cùng thứ tự với Cpu.r
    Fx fx; V128 vec[26]; u64 vctl, dbg[5];
} Ctx;
typedef struct Rec { u32 code, flags; struct Rec *next; u64 addr; u32 n, pad; u64 info[15]; } Rec;
typedef struct { u32 begin, end, unwind; } RtFn;
typedef struct { u64 pc, base; const RtFn *fe; u64 frame, target; Ctx *ctx; u64 handler; void *data, *history; u32 scope, pad; } Disp;
_Static_assert(sizeof(Ctx) == 1232 && offsetof(Ctx, r) == 0x78 && offsetof(Ctx, fx) == 0x100 && offsetof(Ctx, vec) == 0x300, "CONTEXT");
_Static_assert(sizeof(Rec) == 152 && sizeof(Disp) == 80 && sizeof(Fx) == 512, "EXCEPTION_RECORD");

// CONTEXT mở rộng: sau CONTEXT là CONTEXT_EX (ba cặp {lệch, dài} tính từ chính nó), rồi vùng XSAVE có 64 byte đầu mục và nửa cao của YMM0..15
typedef struct { i32 off; u32 len; } Chunk;
typedef struct { Chunk all, legacy, xstate; } CtxEx;
typedef struct { u64 mask, compact, rest[6]; V128 high[16]; } XArea;
typedef struct { Ctx c; CtxEx ex; u8 pad[24]; XArea x; } __attribute__((aligned(64))) XCtx;
_Static_assert(offsetof(XCtx, ex) == 1232 && offsetof(XCtx, x) == 1280 && sizeof(XArea) == 320, "CONTEXT_EX");
enum { HAS_XSTATE = 0x40 };

static void ctx_from_cpu(Cpu *c, Ctx *x) {
    memset(x, 0, sizeof *x);
    static const u16 seg[6] = { 0x33, 0x2b, 0x2b, 0x53, 0x2b, 0x2b };
    x->flags = 0x10000F; x->eflags = cpu_eflags(c);
    memcpy(x->seg, seg, sizeof seg); memcpy(x->r, c->r, sizeof x->r); x->rip = c->rip;
    x87_fxsave(c, (u64)&x->fx);
    if (!self || c != &self->cpu) x->fx.mxcsr = c->mxcsr; // cờ lỗi số thực của luồng khác không nằm ở nhân này
    x->mxcsr = x->fx.mxcsr;
}
static void ctx_extend(Cpu *c, XCtx *x) { // thêm phần AVX vào CONTEXT đã có
    if (!cpu_avx) return;
    x->c.flags |= HAS_XSTATE;
    x->ex = (CtxEx){ { -(i32)sizeof(Ctx), sizeof *x }, { -(i32)sizeof(Ctx), sizeof(Ctx) }, { offsetof(XCtx, x) - offsetof(XCtx, ex), sizeof(XArea) } };
    memset(&x->x, 0, sizeof x->x); x->x.mask = 4; x->x.compact = 1ull << 63 | 4; memcpy(x->x.high, c->yh, sizeof c->yh);
}
static XArea *ctx_xarea(const Ctx *x) { // vùng AVX của một CONTEXT do chương trình hay engine dựng, NULL nếu không có
    if (!cpu_avx) return NULL;
    const CtxEx *e = (const CtxEx *)(x + 1);
    return (x->flags & (0x100000 | HAS_XSTATE)) == (0x100000 | HAS_XSTATE) && e->xstate.len >= sizeof(XArea) ? (XArea *)((u8 *)e + e->xstate.off) : NULL;
}
static void ctx_put_high(Cpu *c, const Ctx *x) { const XArea *a = ctx_xarea(x); if (!a) return; if (a->mask & 4) memcpy(c->yh, a->high, sizeof c->yh); else memset(c->yh, 0, sizeof c->yh); }
// Trạng thái ngay sau lệnh call vào API đang chạy, tức là của người gọi
static void ctx_of_caller(Cpu *c, Ctx *x) { ctx_from_cpu(c, x); x->rip = *(u64 *)x->r[RSP]; x->r[RSP] += 8; }
// Trạng thái đang đứng trong RaiseException, ở lệnh RET mà pe.c đặt sau cửa API: Windows ghi địa chỉ ngoại lệ ở đó chứ không ở người gọi
static void ctx_in_raise(Cpu *c, Ctx *x) {
    static _Atomic u64 at; u64 tail = at;
    if (!tail) at = tail = api_address("kernel32", "RaiseException") + 10;
    if (*(const u8 *)tail != 0xC3) { ctx_of_caller(c, x); return; }
    ctx_from_cpu(c, x); x->rip = tail;
}
static void ctx_to_cpu(Cpu *c, Ctx *x) {
    memcpy(c->r, x->r, sizeof c->r); c->rip = x->rip;
    x->fx.mxcsr = x->mxcsr & 0xffff; x87_fxrstor(c, (u64)&x->fx); cpu_set_eflags(c, x->eflags);
}

// ---- tra bảng hàm ----
typedef struct Table { struct Table *next; u64 key, base, lo, hi; const RtFn *fn; u32 n; bool sorted; u64 cb, ctx; } Table;
static Table *tables; // bảng do chương trình tự thêm (máy ảo JIT của game)
static pthread_mutex_t tables_lock = PTHREAD_MUTEX_INITIALIZER;

static const RtFn *search(const RtFn *t, u32 n, u32 rva, bool sorted) {
    if (!sorted) { for (u32 i = 0; i < n; i++) if (rva >= t[i].begin && rva < t[i].end) return t + i; return NULL; }
    u32 lo = 0, hi = n;
    while (lo < hi) { u32 m = (lo + hi) / 2; if (rva < t[m].begin) hi = m; else if (rva >= t[m].end) lo = m + 1; else return t + m; }
    return NULL;
}
extern u64 thread_base[2]; // run.c
static const RtFn *lookup(u64 pc, u64 *base) {
    const RtFn *f = NULL; u64 b = 0, cb = 0, cb_ctx = 0;
    Module *m = module_at(pc);
    if (m && (!m->builtin || pc == thread_base[0] || pc == thread_base[1])) {
        u32 size = 0; const RtFn *t = pe_dir(m, 3, &size);
        b = m->base;
        if (t) f = search(t, size / sizeof *t, (u32)(pc - b), true);
    } else if (tables) {
        pthread_mutex_lock(&tables_lock);
        for (Table *t = tables; t && !f && !cb; t = t->next) {
            if (pc < t->lo || pc >= t->hi) continue;
            b = t->base;
            if (t->cb) cb = t->cb, cb_ctx = t->ctx; else f = search(t->fn, t->n, (u32)(pc - b), t->sorted);
        }
        pthread_mutex_unlock(&tables_lock);
        if (cb) f = (const RtFn *)guest_call(&self->cpu, cb, 2, (u64[]){ pc, cb_ctx });
    }
    if (f && f->unwind & 1) f = (const RtFn *)(b + (f->unwind & ~1u)); // trỏ sang mục của hàm gốc
    if (f && base) *base = b;
    return f;
}
static bool in_module(u64 pc) { Module *m = module_at(pc); return m && !m->builtin; }
static bool leaf(u64 pc) { Module *m = module_at(pc); return m && (!m->builtin || *(const u8 *)pc == 0xC3); } // mã không có mục trong bảng hàm: đỉnh ngăn xếp là địa chỉ về
static bool on_stack(u64 p) { return p >= self->stack_low && p + 8 <= self->stack_high; }

// ---- trang canh ở đáy ngăn xếp ----
// Vài chục KB cuối bị khóa. Chạm vào là tràn ngăn xếp: mở ra cho handler có chỗ chạy, và khóa lại khi đã rút lên khỏi đó.
static __thread u8 guard_own, *guard_state = NULL; // NULL: ngăn xếp gốc của luồng, trạng thái ở guard_own
static u64 guard_size(void) {
    u64 min = self->stack_high - self->stack_low >= 256 << 10 ? 32 << 10 : 16 << 10;
    u64 n = *(u32 *)(self->teb + 0x1748);
    return n > min && n < self->stack_high - self->stack_low ? n : min;
}
static u8 *guard_at(void) { return guard_state ? guard_state : &guard_own; }
bool seh_guarantee(u64 bytes);
bool seh_guarantee(u64 bytes) {
    if (bytes <= guard_size() && *guard_at() == 1) return true;
    if (bytes < guard_size()) bytes = guard_size();
    if (*guard_at() == 2 || self->cpu.r[RSP] <= self->stack_low + bytes + 0x2000) return false;
    if (mprotect((void *)self->stack_low, bytes, PROT_NONE)) return false;
    *guard_at() = 1;
    return true;
}
u64 seh_guard_bytes(void);
u64 seh_guard_bytes(void) { return *guard_at() == 1 ? guard_size() : 0; }
static void guard_arm(void) { if (self->stack_high - self->stack_low >= 128 << 10 && !mprotect((void *)self->stack_low, guard_size(), PROT_NONE)) *guard_at() = 1; }
void seh_stack_changed(u64 low, u64 high, u8 *state) { // gọi sau khi self->stack_low, stack_high đã đổi
    (void)low; (void)high; guard_state = state;
    if (!*guard_at()) guard_arm();
}
static bool guard_hit(u64 at) { // chạm trang canh: mở khóa
    if (*guard_at() != 1 || at < self->stack_low || at - self->stack_low >= guard_size()) return false;
    *guard_at() = 2;
    return !mprotect((void *)self->stack_low, guard_size(), PROT_READ | PROT_WRITE);
}
// Chương trình tự khoá hay mở đáy ngăn xếp của chính nó (Java, Go...): dùng chung trang canh ở trên, nên chạm vào vẫn ra lỗi tràn ngăn xếp.
u32 seh_guard_set(u64 to, bool lock);
u32 seh_guard_set(u64 to, bool lock) { // trả về quyền cũ
    const u32 was = *guard_at() == 1 ? 0x104 : 4;
    if (lock) { if (*guard_at() == 2) *guard_at() = 0; if (!seh_guarantee(to - self->stack_low) && !*guard_at()) *guard_at() = 2; } // 2: vừa mở ra, giờ khoá lại được ngay
    else if (was != 4 && !mprotect((void *)self->stack_low, guard_size(), PROT_READ | PROT_WRITE)) *guard_at() = 2;
    return was;
}
static void guard_rearm(u64 sp) { if (*guard_at() == 2 && on_stack(sp) && sp - self->stack_low > guard_size() + 0x2000) guard_arm(); }

// ---- lùi một khung ----
static void note(u64 **ptrs, int slot, u64 at) { if (ptrs) ptrs[slot] = (u64 *)at; }

// pc đang ở đoạn kết hàm (add rsp / lea rsp, các pop, rồi ret hoặc jmp ra ngoài)? Nếu phải thì làm nốt đoạn đó
static bool epilogue(u64 pc, u64 begin, u64 end, int fpreg, Ctx *x, u64 **ptrs) {
    const u8 *p = (const u8 *)pc; u64 r[16];
    memcpy(r, x->r, sizeof r);
    if (p[0] == 0x48 && p[1] == 0x83 && p[2] == 0xC4) { r[RSP] += (i64)(i8)p[3]; p += 4; }
    else if (p[0] == 0x48 && p[1] == 0x81 && p[2] == 0xC4) { i32 d; memcpy(&d, p + 3, 4); r[RSP] += (i64)d; p += 7; }
    else if ((p[0] & 0xFE) == 0x48 && p[1] == 0x8D && (p[2] & 0x38) == 0x20 && fpreg && ((p[2] & 7) | (p[0] & 1) << 3) == fpreg) {
        int mod = p[2] >> 6; const u8 *q = p + 3 + ((p[2] & 7) == 4); i32 d = 0;
        if (mod == 1) d = (i8)*q++; else if (mod == 2) { memcpy(&d, q, 4); q += 4; } else if (mod) return false;
        r[RSP] = r[fpreg] + (i64)d; p = q;
    }
    u64 from[16] = { 0 };
    for (;;) {
        int reg;
        if ((p[0] & 0xF8) == 0x58) reg = *p++ & 7;
        else if ((p[0] & 0xF0) == 0x40 && (p[1] & 0xF8) == 0x58) { reg = (p[1] & 7) | (p[0] & 1) << 3; p += 2; }
        else break;
        if (!on_stack(r[RSP])) return false;
        from[reg] = r[RSP]; r[reg] = *(u64 *)r[RSP]; r[RSP] += 8;
    }
    u64 extra = 0;
    if (p[0] == 0xC3 || (p[0] == 0xF3 && p[1] == 0xC3)) { }
    else if (p[0] == 0xC2) extra = p[1] | p[2] << 8;
    else if (p[0] == 0xEB || p[0] == 0xE9) {
        i32 d; if (p[0] == 0xEB) d = (i8)p[1]; else memcpy(&d, p + 1, 4);
        u64 to = (u64)p + (p[0] == 0xEB ? 2 : 5) + (i64)d;
        if (to >= begin && to < end) return false; // nhảy trong hàm: còn ở thân
    }
    else if (p[0] == 0xFF && p[1] == 0x25) { }
    else if (p[0] == 0x48 && p[1] == 0xFF && (p[2] & 0x38) == 0x20) { }
    else return false;
    if (!on_stack(r[RSP])) return false;
    for (int i = 0; i < 16; i++) if (from[i]) note(ptrs, 16 + i, from[i]);
    x->rip = *(u64 *)r[RSP]; r[RSP] += 8 + extra;
    memcpy(x->r, r, sizeof r);
    return true;
}

// RtlVirtualUnwind: x thành trạng thái của người gọi. Trả về handler nếu hàm có loại `type` (1 lọc, 2 dọn dẹp) và pc nằm trong thân.
// ptrs: 16 con trỏ XMM rồi 16 con trỏ thanh ghi nguyên (KNONVOLATILE_CONTEXT_POINTERS)
static u64 virt_unwind(u32 type, u64 base, u64 pc, const RtFn *fe, Ctx *x, void **data, u64 *frame, u64 **ptrs) {
    const u8 *ui = (const u8 *)(base + fe->unwind);
    u32 off = (u32)(pc - base - fe->begin);
    int fpreg = ui[3] & 15; bool body = off >= ui[1] || ui[0] >> 3 & 4, first = true, mach = false;
    u64 fp = x->r[fpreg] - (ui[3] >> 4) * 16, fr = x->r[RSP];
    if (fpreg) {
        bool set = body;
        for (int i = 0; !set && i < ui[2]; i++) set = (ui[5 + 2 * i] & 15) == 3 && ui[4 + 2 * i] <= off;
        if (set) fr = fp;
    }
    *frame = fr;
    if (body && epilogue(pc, base + fe->begin, base + fe->end, fpreg, x, ptrs)) return 0;
    for (;;) {
        const u16 *code = (const u16 *)(ui + 4); int n = ui[2];
        for (int i = 0; i < n;) {
            int op = code[i] >> 8 & 15, info = code[i] >> 12;
            bool done = !first || (code[i] & 0xff) <= off; // lệnh này của đoạn mở hàm đã chạy chưa
            u32 a = i + 1 < n ? code[i + 1] : 0, b = i + 2 < n ? a | (u32)code[i + 2] << 16 : 0; u64 at;
            switch (op) {
            case 0: if (done) { note(ptrs, 16 + info, x->r[RSP]); x->r[info] = *(u64 *)x->r[RSP]; x->r[RSP] += 8; } i++; break;
            case 1: if (done) x->r[RSP] += info ? b : a * 8; i += info ? 3 : 2; break;
            case 2: if (done) x->r[RSP] += info * 8 + 8; i++; break;
            case 3: if (done) x->r[RSP] = x->r[ui[3] & 15] - (ui[3] >> 4) * 16; i++; break;
            case 4: case 5: if (done) { at = fr + (op == 4 ? a * 8 : b); note(ptrs, 16 + info, at); x->r[info] = *(u64 *)at; } i += op - 2; break;
            case 6: i++; break;    // chỉ dẫn đoạn kết của bản 2: đã dò bằng cách đọc lệnh
            case 7: i += 2; break;
            case 8: case 9: if (done) { at = fr + (op == 8 ? a * 16 : b); note(ptrs, info, at); memcpy(&x->fx.x[info], (void *)at, 16); } i += op - 6; break;
            case 10: if (done) { u64 *s = (u64 *)(x->r[RSP] + info * 8); x->rip = s[0]; x->r[RSP] = s[3]; mach = true; } i++; break;
            default: i++;
            }
        }
        if (!(ui[0] >> 3 & 4)) {
            if (!mach) { x->rip = *(u64 *)x->r[RSP]; x->r[RSP] += 8; }
            if (!body || !(ui[0] >> 3 & type)) return 0;
            const u32 *h = (const u32 *)(code + ((n + 1) & ~1));
            if (data) *data = (void *)(h + 1);
            return base + *h;
        }
        fe = (const RtFn *)(code + ((n + 1) & ~1)); ui = (const u8 *)(base + fe->unwind); first = false;
    }
}

// ---- ranh giới giữa mã C và mã Windows ----
// Trước khi engine gọi handler, nó để một dấu ở đỉnh ngăn xếp Windows, đúng chỗ mà CallFrame.rsp sẽ trỏ tới
enum { MARK_RAISE = 1, MARK_UNWIND, MARK_CATCH };
typedef struct Mark { u64 magic, self; u32 kind; Ctx *ctx; Disp *dc; u64 pad; } Mark;
#define MAGIC 0x4B52414D48455356ull

static u64 call_marked(Cpu *c, u32 kind, Ctx *ctx, Disp *dc, u64 fn, int n, const u64 *a) {
    u64 sp = c->r[RSP]; Mark *k = (Mark *)((sp - sizeof(Mark) - 32) & ~15ull);
    *k = (Mark){ MAGIC, (u64)k, kind, ctx, dc, 0 };
    c->r[RSP] = (u64)k;
    u64 r = guest_call(c, fn, n, a);
    c->r[RSP] = sp;
    return r;
}
// x.rip là địa chỉ về của một guest_call. Nhảy qua phần C, tới người gọi API bên ngoài. false: hết ngăn xếp
static bool cross(Ctx *x, CallFrame **f, Mark **mark) {
    while (*f && (*f)->rsp < x->r[RSP]) *f = (*f)->prev;
    *mark = NULL;
    if (!*f || !(*f)->prev || !on_stack((*f)->rsp)) return false;
    u64 sp = (*f)->rsp; Mark *k = (Mark *)sp;
    *f = (*f)->prev;
    if (!(sp & 15) && on_stack(sp + sizeof *k - 8) && k->magic == MAGIC && k->self == sp) {
        *mark = k;
        if (k->kind != MARK_UNWIND) { *x = *k->ctx; x->flags &= ~(u32)HAS_XSTATE; } // bản chép không kèm phần AVX nằm sau nó
    } else { x->rip = *(u64 *)sp; x->r[RSP] = sp + 8; }
    return true;
}

// ---- báo lỗi ----
static __thread struct { int sig, write, jit; u64 addr, pc; } fault;
static __thread volatile sig_atomic_t in_handler;
static __thread int fault_depth;

static void place(u64 pc, char *out, size_t cap) {
    Module *m = module_at(pc);
    if (m) snprintf(out, cap, "%s+0x%llx", m->name, (unsigned long long)(pc - m->base)); else snprintf(out, cap, "ngoài mọi module");
}
// Gọi qua con trỏ hỏng: rip vô nghĩa nhưng địa chỉ về còn nguyên trên đỉnh ngăn xếp
static void undo_bad_jump(const Rec *rec, Ctx *x) {
    if (rec->code == ST_ACCESS && rec->n >= 2 && rec->info[0] == 8 && !in_module(x->rip) && on_stack(x->r[RSP])) { x->rip = *(u64 *)x->r[RSP]; x->r[RSP] += 8; }
}
static bool step(Ctx *x, CallFrame **f) { // lùi một khung, không gọi handler
    u64 base, frame; Mark *k; const RtFn *fe = lookup(x->rip, &base);
    if (!on_stack(x->r[RSP])) return false;
    if (fe) virt_unwind(0, base, x->rip, fe, x, NULL, &frame, NULL);
    else if (leaf(x->rip)) { x->rip = *(u64 *)x->r[RSP]; x->r[RSP] += 8; }
    else if (!cross(x, f, &k)) return false;
    else if (k && k->kind == MARK_UNWIND) { *x = *k->dc->ctx; }
    return x->rip != 0;
}
static void report(const Rec *rec, const Ctx *x, bool walk) {
    static const char *const name[16] = { "rax", "rcx", "rdx", "rbx", "rsp", "rbp", "rsi", "rdi", "r8 ", "r9 ", "r10", "r11", "r12", "r13", "r14", "r15" };
    fflush(stdout);
    history_dump("unhandled", rec->code);
    { extern bool clr_fatal(u32); clr_fatal(rec->code); }
    if (start_info.captured_stderr && !trace_api) return; // mẹ đang đọc ống này: không chen chữ của engine vào
    char where[128]; place(rec->addr, where, sizeof where);
    fprintf(stderr, "Unhandled exception 0x%08X at 0x%llx (%s), luồng %u\n", rec->code, (unsigned long long)rec->addr, where, self ? self->id : 0);
    if (rec->code == ST_ACCESS && rec->n >= 2) fprintf(stderr, "  không %s được địa chỉ 0x%llx\n", rec->info[0] == 1 ? "ghi" : rec->info[0] == 8 ? "chạy" : "đọc", (unsigned long long)rec->info[1]);
    if (fault.pc) {
        Dl_info d;
        if (dladdr((void *)fault.pc, &d)) { fprintf(stderr, "  lỗi ở mã của engine: %s+0x%llx %s\n", d.dli_fname, (unsigned long long)(fault.pc - (u64)d.dli_fbase), d.dli_sname ? d.dli_sname : ""); extern void clr_crash(void); clr_crash(); }
        else fprintf(stderr, "  lỗi ở mã đã dịch: 0x%llx\n", (unsigned long long)fault.pc);
    }
    for (int i = 0; i < 16; i++) fprintf(stderr, "%s%s=%016llx", i % 4 ? " " : "  ", name[i], (unsigned long long)x->r[i]), i % 4 == 3 ? fputc('\n', stderr) : 0;
    if (!walk) return;
    Ctx y = *x; CallFrame *f = self->frames;
    undo_bad_jump(rec, &y);
    if (rec->code == ST_ACCESS && rec->n >= 2 && rec->info[0] == 8 && !in_module(y.rip)) {
        // RET sai đã lấy mất địa chỉ về. Chỉ in gợi ý, không dùng để phục hồi.
        u64 sp = x->r[RSP];
        for (int i = 0, found = 0; i < 128 && found < 4 && on_stack(sp) && sp >= self->stack_low + guard_size(); i++, sp += 8) {
            u64 v = *(u64 *)sp;
            if (!in_module(v)) continue;
            u64 left;
            if (!(module_prot(module_at(v), v, &left) & 0xf0)) continue;
            place(v, where, sizeof where);
            fprintf(stderr, "  con trỏ mã [rsp+0x%x]: %s\n", i * 8, where);
            found++;
        }
    }
    for (int i = 0; i < 24 && (i || y.rip == x->rip ? step(&y, &f) : true); i++) { place(y.rip, where, sizeof where); if (in_module(y.rip)) fprintf(stderr, "  gọi từ 0x%llx %s\n", (unsigned long long)y.rip, where); }
}

// ---- lượt 1: tìm handler ----
typedef struct { const void *id; u64 fn; } Veh;
static struct { Veh h[64]; int n; } veh[2]; // 0: exception handler, 1: continue handler
static pthread_mutex_t veh_lock = PTHREAD_MUTEX_INITIALIZER;
static _Atomic u64 top_filter;

static bool vectored(Cpu *c, int which, Rec *rec, Ctx *ctx, Ctx *from) { // from: ctx khi chưa ai sửa và đã lùi khỏi địa chỉ hỏng, nơi các lượt lùi khung bắt đầu
    Veh h[64]; u64 p[2] = { (u64)rec, (u64)ctx }, a = (u64)p;
    if (!veh[which].n) return false;
    pthread_mutex_lock(&veh_lock); int n = veh[which].n; memcpy(h, veh[which].h, n * sizeof *h); pthread_mutex_unlock(&veh_lock);
    for (int i = 0; i < n; i++) if ((i32)call_marked(c, MARK_RAISE, from, NULL, h[i].fn, 1, &a) == -1) return true;
    return false;
}

extern bool wow_on __attribute__((weak)); // decode.c: tiến trình đang chạy EXE 32 bit
#define WOW_ON __builtin_expect(&wow_on && wow_on, 0)
_Noreturn void wow_raise(Cpu *c, u32 code, u32 flags, u32 at, int n, const u32 *info) __attribute__((weak)); // nt_wow_seh.c
static _Noreturn void raise_exception(Cpu *c, Rec *rec, Ctx *ctx);
static _Noreturn void raise_more(Cpu *c, u32 code, Rec *why, Ctx *ctx) { // lỗi nảy ra ngay trong lúc xử lý lỗi
    Rec r = { .code = code, .flags = F_NONCONTINUABLE, .next = why, .addr = ctx->rip };
    raise_exception(c, &r, ctx);
}

static bool dispatch(Cpu *c, Rec *rec, Ctx *ctx, Ctx *from) {
    if (vectored(c, 0, rec, ctx, from)) return true;
    Ctx x = *from; CallFrame *f = self->frames; u64 nested = 0;
    while (x.rip && on_stack(x.r[RSP])) {
        u64 base = 0, frame, handler; void *data = NULL; u32 scope = 0; Disp dc;
        const RtFn *fe = lookup(x.rip, &base);
        u64 pc = x.rip;
        if (fe) handler = virt_unwind(1, base, pc, fe, &x, &data, &frame, NULL);
        else if (leaf(pc)) { x.rip = *(u64 *)x.r[RSP]; x.r[RSP] += 8; continue; } // hàm lá: không có bảng
        else {
            Mark *k;
            if (!cross(&x, &f, &k)) break;
            if (!k) continue;
            if (k->kind != MARK_UNWIND) { if (k->kind == MARK_RAISE && k->dc && k->dc->frame > nested) nested = k->dc->frame, rec->flags |= F_NESTED; continue; }
            // ngoại lệ mới nảy ra trong hàm dọn dẹp: đi tiếp từ khung đang dọn dở
            Disp *o = k->dc; x = *o->ctx; fe = o->fe; base = o->base; pc = o->pc; handler = o->handler; data = o->data; scope = o->scope;
            virt_unwind(0, base, pc, fe, &x, NULL, &frame, NULL);
            frame = o->frame;
        }
        if (!on_stack(frame) || frame & 7) { rec->flags |= F_BAD_STACK; break; }
        if (handler) {
            dc = (Disp){ pc, base, fe, frame, 0, &x, handler, data, NULL, scope, 0 };
            u64 a[4] = { (u64)rec, frame, (u64)ctx, (u64)&dc };
            u32 r = (u32)call_marked(c, MARK_RAISE, from, &dc, handler, 4, a);
            if (r == CONTINUE_EXECUTION) { if (rec->flags & F_NONCONTINUABLE) raise_more(c, ST_NONCONTINUABLE, NULL, ctx); return true; }
            if (r != CONTINUE_SEARCH) raise_more(c, ST_BAD_DISPOSITION, rec, ctx);
        }
        if (nested && frame >= nested) nested = 0, rec->flags &= ~F_NESTED;
    }
    return false;
}

static _Noreturn void restore(Cpu *c, Ctx *x, Rec *rec) {
    if (rec && rec->code == ST_LONGJUMP && rec->n) { // info[0] là _JUMP_BUFFER
        const u64 *j = (const u64 *)rec->info[0]; static const u8 to[10] = { RBX, RSP, RBP, RSI, RDI, R12, R13, R14, R15, 0xff };
        for (int i = 0; to[i] != 0xff; i++) x->r[to[i]] = j[1 + i];
        x->rip = j[10]; x->mxcsr = (u32)j[11]; x->fx.cw = (u16)(j[11] >> 32); memcpy(&x->fx.x[6], j + 12, 160);
    } else if (rec && rec->code == ST_CONSOLIDATE && rec->n) { // info[0]: hàm chạy trên ngăn xếp cũ và trả về nơi chạy tiếp
        u64 a = (u64)rec; x->rip = call_marked(c, MARK_CATCH, x, NULL, rec->info[0], 1, &a);
    }
    fault_depth = 0; fault.pc = 0;
    ctx_to_cpu(c, x); step_after(x->eflags);
    guard_rearm(c->r[RSP]);
    guest_resume(c);
}

void history_exception_site(const char *phase, u32 tid, u32 code, u64 pc) {
    const char *flag = getenv("VIGIL_HISTORY");
    if (!flag || strcmp(flag,"1")) return;
    char where[128]; place(pc, where, sizeof where);
    fprintf(stderr,"[R1815] pid=%d tid=%u phase=%s exception=%08x location=%s\n",
            getpid(), tid, phase, code, where);
}

static _Noreturn void raise_exception(Cpu *c, Rec *rec, Ctx *ctx) {
    if (WOW_ON) { // mã 32 bit: chuỗi fs:[0], CONTEXT và EXCEPTION_RECORD của i386 nằm ở nt_wow_seh.c
        u32 v[15]; for (int k = 0; k < 15; k++) v[k] = (u32)rec->info[k];
        memcpy(c->r, ctx->r, sizeof(c->r)); c->rip = ctx->rip;
        wow_raise(c, rec->code, rec->flags, (u32)rec->addr, (int)rec->n, v);
    }
    log_api("ngoại lệ 0x%08X tại 0x%llx", rec->code, (unsigned long long)rec->addr);
    if (++fault_depth > 32) { report(rec, ctx, false); _exit(3); } // ném lồng nhau không dứt
    Ctx from = *ctx; from.flags &= ~(u32)HAS_XSTATE; undo_bad_jump(rec, &from);
    bool go = dispatch(c, rec, ctx, &from);
    if (!go && (rec->code == 0x406D1388 || rec->code == 0x40010006 || rec->code == 0x4001000A)) go = true; // báo cho trình gỡ lỗi mà không ai nhận: bỏ qua
    if (!go) { extern void clr_native_exc(u32); const int depth = fault_depth; const u64 pc = fault.pc; fault_depth = 0; fault.pc = 0; clr_native_exc(rec->code); fault_depth = depth; fault.pc = pc; }
    u64 p[2] = { (u64)rec, (u64)ctx }, a = (u64)p, fn = top_filter;
    if (!go && fn && !(rec->flags & F_BAD_STACK)) {
        history_exception_site("filter", self ? self->id : 0, rec->code, rec->addr);
        const char *trace = getenv("VIGIL_HISTORY");
        if (trace && !strcmp(trace, "1") && rec->code == ST_ACCESS && rec->n >= 2) {
            extern _Atomic int process_ending;
            const char *access = rec->info[0] == 8 ? "execute" : rec->info[0] == 1 ? "write" : "read";
            extern void history_retired_image(u64, char *, size_t);
            char previous[64], perm[16] = "unknown";
            history_retired_image(ctx->rip, previous, sizeof previous);
            FILE *maps = fopen("/proc/self/maps", "re");
            if (maps) {
                char line[512], rights[5];
                unsigned long long lo, hi;
                while (fgets(line, sizeof line, maps)) {
                    if (sscanf(line, "%llx-%llx %4s", &lo, &hi, rights) == 3 &&
                        ctx->rip >= lo && ctx->rip < hi) {
                        snprintf(perm, sizeof perm, "%s", rights);
                        break;
                    }
                }
                if (feof(maps)) snprintf(perm, sizeof perm, "unmapped");
                fclose(maps);
            }
            fprintf(stderr, "[R1820] pid=%d tid=%u access=%s low_target=%d pc_image=%d ending=%d host=%s retired_range=%s high_pc=%d\n",
                    getpid(), self ? self->id : 0, access, rec->info[1] < 65536,
                    in_module(ctx->rip), atomic_load(&process_ending), perm, previous, !!(ctx->rip >> 47));
        }
        i32 r = (i32)call_marked(c, MARK_RAISE, &from, NULL, fn, 1, &a);
        if (r == 1) {
            // A top-level filter can request termination without an unhandled report.
            // Keep only module-relative metadata, never memory or register contents.
            const char *history_flag = getenv("VIGIL_HISTORY");
            if (history_flag && !strcmp(history_flag, "1")) {
                char where[128]; place(rec->addr, where, sizeof where);
                fprintf(stderr, "[R189] pid=%d tid=%u filter_exit=%08x location=%s\n",
                    getpid(), self ? self->id : 0, rec->code, where);
            }
            process_exit(rec->code);
        }
        go = r == -1;
    }
    if (go) { vectored(c, 1, rec, ctx, &from); ctx_put_high(c, ctx); restore(c, ctx, NULL); }
    report(rec, ctx, true);
    process_exit(rec->code);
}

_Noreturn void seh_raise(Cpu *c, u32 code, u32 flags, int nargs, const u64 *args) {
    XCtx x; Rec r = { .code = code, .flags = flags, .addr = c->rip, .n = (u32)nargs };
    if (nargs) memcpy(r.info, args, nargs * 8);
    ctx_from_cpu(c, &x.c); ctx_extend(c, &x);
    raise_exception(c, &r, &x.c);
}

// RtlCaptureContext của Windows chỉ ghi cờ, thanh ghi thường và vùng FXSAVE; phần thanh ghi gỡ lỗi và VectorRegister giữ nguyên.
// Free Pascal cấp CONTEXT chỉ tới hết vùng FXSAVE, ghi đủ 1232 byte sẽ đè lên địa chỉ trả về của nó.
static void ctx_capture(void *out, const Ctx *x) {
    memcpy((u8 *)out + 0x30, (const u8 *)x + 0x30, 0x18);
    memcpy((u8 *)out + offsetof(Ctx, r), (const u8 *)x + offsetof(Ctx, r), offsetof(Ctx, vec) - offsetof(Ctx, r));
}

// ---- lượt 2: dọn dẹp tới khung đích rồi chạy tiếp ----
// cur: trạng thái bắt đầu. last: việc làm sau cùng trên ngăn xếp cũ, trả về nơi chạy tiếp (khối catch của C++)
static _Noreturn void unwind_ex(Cpu *c, u64 target, u64 target_ip, Rec *rec, u64 value,
                                u64 (*last)(Cpu *, Ctx *, void *), void *last_arg, Ctx *out, void *history) {
    Ctx cur, prev; CallFrame *f = self->frames; Rec own;
    ctx_of_caller(c, &cur);
    if (!rec) { own = (Rec){ .code = ST_UNWIND, .addr = cur.rip }; rec = &own; }
    u32 flags = (rec->flags & ~F_UNWIND) | F_UNWINDING | (target ? 0 : F_EXIT);
    for (;;) {
        u64 base = 0, frame, handler, pc = cur.rip; void *data = NULL; u32 scope = 0;
        if (!pc || !on_stack(cur.r[RSP])) break;
        const RtFn *fe = lookup(pc, &base);
        prev = cur;
        if (fe) handler = virt_unwind(2, base, pc, fe, &prev, &data, &frame, NULL);
        else if (leaf(pc)) { cur.rip = *(u64 *)cur.r[RSP]; cur.r[RSP] += 8; continue; }
        else {
            Mark *k;
            if (!cross(&cur, &f, &k)) break;
            if (!k || k->kind != MARK_UNWIND) continue;
            // lượt dọn trước bị lượt này cắt ngang: nhận lại đúng khung và đúng khối đang dở, không dọn hai lần
            Disp *o = k->dc; cur = prev = *o->ctx; fe = o->fe; base = o->base; pc = o->pc; handler = o->handler; data = o->data; scope = o->scope;
            virt_unwind(0, base, pc, fe, &prev, NULL, &frame, NULL);
            frame = o->frame; flags |= F_COLLIDED;
        }
        if (target && frame > target) break;
        if (handler) {
            if (frame == target) flags |= F_TARGET;
            rec->flags = flags; cur.r[RAX] = value;
            Disp dc = { pc, base, fe, frame, target_ip, &cur, handler, data, history, scope, 0 };
            u64 a[4] = { (u64)rec, frame, (u64)&cur, (u64)&dc };
            u32 r = (u32)call_marked(c, MARK_UNWIND, NULL, &dc, handler, 4, a);
            flags &= ~(F_COLLIDED | F_TARGET);
            if (r != CONTINUE_SEARCH) raise_more(c, ST_BAD_DISPOSITION, rec, &cur);
        }
        if (frame == target) {
            cur.r[RAX] = value;
            if (rec->code != ST_CONSOLIDATE) cur.rip = target_ip;
            if (last) { cur.rip = last(c, &cur, last_arg); rec = NULL; }
            if (out) ctx_capture(out, &cur);
            restore(c, &cur, rec);
        }
        cur = prev;
    }
    rec->flags = flags;
    if (!target) { report(rec, &cur, false); process_exit(rec->code); } // unwind kiểu thoát: hết ngăn xếp là hết tiến trình
    raise_more(c, ST_BAD_STACK, rec, &cur);
}

static _Noreturn void unwind_to(Cpu *c, u64 target, u64 ip, Rec *rec, u64 value,
                                u64 (*last)(Cpu *, Ctx *, void *), void *last_arg) {
    unwind_ex(c, target, ip, rec, value, last, last_arg, NULL, NULL);
}

// ---- lệnh SYSCALL ----
// Chương trình tự gọi nhân, không qua ntdll: số hàm ở EAX, tham số đầu ở R10, còn lại như lời gọi thường. Dãy số dưới đây không đổi từ Windows 10 tới 11.
// Ô trống là hàm engine không có; số ngoài bảng thì trả STATUS_INVALID_SYSTEM_SERVICE như nhân.
static const char *const syscalls[] = {
    [0x04] = "NtWaitForSingleObject", [0x06] = "NtReadFile", "NtDeviceIoControlFile", "NtWriteFile", "NtRemoveIoCompletion", "NtReleaseSemaphore",
    [0x0D] = "NtSetInformationThread", "NtSetEvent", "NtClose", "NtQueryObject", "NtQueryInformationFile", "NtOpenKey", "NtEnumerateValueKey", "NtFindAtom", "NtQueryDefaultLocale", "NtQueryKey", "NtQueryValueKey",
    "NtAllocateVirtualMemory", "NtQueryInformationProcess", "NtWaitForMultipleObjects32", "NtWriteFileGather", "NtSetInformationProcess", "NtCreateKey", "NtFreeVirtualMemory",
    [0x20] = "NtReleaseMutant", "NtQueryInformationToken", [0x23] = "NtQueryVirtualMemory", "NtOpenThreadToken", "NtQueryInformationThread", "NtOpenProcess", "NtSetInformationFile", "NtMapViewOfSection",
    [0x2A] = "NtUnmapViewOfSection", [0x2C] = "NtTerminateProcess", [0x2E] = "NtReadFileScatter", "NtOpenThreadTokenEx", "NtOpenProcessTokenEx", "NtQueryPerformanceCounter", "NtEnumerateKey", "NtOpenFile", "NtDelayExecution",
    "NtQueryDirectoryFile", "NtQuerySystemInformation", "NtOpenSection", "NtQueryTimer", "NtFsControlFile", "NtWriteVirtualMemory", [0x3C] = "NtDuplicateObject", "NtQueryAttributesFile", "NtClearEvent", "NtReadVirtualMemory", "NtOpenEvent",
    "NtAdjustPrivilegesToken", "NtDuplicateToken", "NtContinue", "NtQueryDefaultUILanguage", "NtQueueApcThread", "NtYieldExecution", "NtAddAtom", "NtCreateEvent", "NtQueryVolumeInformationFile", "NtCreateSection", "NtFlushBuffersFile",
    [0x4F] = "NtIsProcessInJob", "NtProtectVirtualMemory", "NtQuerySection", "NtResumeThread", "NtTerminateThread", [0x55] = "NtCreateFile", "NtQueryEvent", [0x58] = "NtOpenDirectoryObject",
    [0x5B] = "NtWaitForMultipleObjects", "NtSetInformationObject", "NtCancelIoFile", [0x60] = "NtSetValueKey", "NtCancelTimer", "NtSetTimer",
};
void native_call(Cpu *c, u32 k);                // run.c
bool seh_syscall(Cpu *c, u64 next);
bool seh_syscall(Cpu *c, u64 next) { // false: không phải mã 64 bit
    if (WOW_ON) return false;
    static _Atomic u64 at[sizeof syscalls / sizeof *syscalls];
    u32 k = (u32)c->r[RAX], id; u64 gate = 0, flags = cpu_eflags(c);
    if (k < sizeof syscalls / sizeof *syscalls && syscalls[k] && !(gate = at[k])) at[k] = gate = api_address("ntdll", syscalls[k]);
    if (!gate) { c->r[RAX] = 0xC000001C; goto done; }
    gate += memcmp((const void *)gate, "\x0f\x1f\x44", 3) ? 0 : 5;
    memcpy(&id, (const u8 *)gate + 1, 4);
    c->r[RCX] = c->r[R10]; c->rip = gate;       // phần ngoại lệ dựa vào việc rip đứng ở cửa API
    native_call(c, id);
    c->r[RSP] -= 8;                             // cửa API đã lấy địa chỉ về; SYSCALL thì không đụng ngăn xếp
done:
    c->r[RCX] = next; c->r[R11] = flags; c->rip = next;
    return true;
}

// ---- tín hiệu của máy thành ngoại lệ Windows ----
static bool in_native(u64 rip) { Insn i; return !in_module(rip) && decode((const u8 *)rip, rip, &i) && i.op == O_NATIVE; }

static u32 divide_error(Cpu *c) { // chia cho 0 hay thương quá to: nhìn lại số chia
    Insn i; u64 v = 1;
    if (!decode((const u8 *)c->rip, c->rip, &i)) return ST_DIV_ZERO;
    if (i.dk == K_R || i.dk == K_H) v = i.dk == K_H ? c->r[i.d & 3] >> 8 & 0xff : c->r[i.d];
    else if (i.dk == K_M) {
        u64 at = i.disp + (i.base == NOREG ? 0 : c->r[i.base]) + (i.index == NOREG ? 0 : c->r[i.index] << i.scale) + (i.seg == SEG_GS ? c->gs : 0);
        memcpy(&v, (void *)at, i.size <= 8 ? i.size : 8);
    }
    if (i.size < 8) v &= (1ull << i.size * 8) - 1;
    return v ? ST_INT_OVERFLOW : ST_DIV_ZERO;
}

static __thread bool no_exec;
void seh_no_exec(Cpu *c);
void seh_no_exec(Cpu *c) { no_exec = true; c->trap = ST_ACCESS; raise(SIGILL); } // DEP: chạy lệnh ở trang không cho chạy
extern bool driver_fault(Cpu *c) __attribute__((weak)); // nt_driver_may.c: lệnh của nhân mà máy chủ driver làm thay được (CR8, trang KUSER_SHARED_DATA)
extern bool vm_guard_hit_for(u64 at, bool wr); // nt_core.c
static _Noreturn void fault_entry(void) { // đã rời signal handler, đang ở ngăn xếp thường của máy
    in_handler = 0;
    Cpu *c = &self->cpu; Rec r = { 0 }; XCtx xc; Ctx *x = &xc.c; bool bad_jump = false, memory = fault.sig == SIGSEGV || fault.sig == SIGBUS, overflow = false;
    if (memory) {
        bad_jump = fault.addr - c->rip < 16 || c->rip >> 47; // không đọc được chính lệnh cần chạy: nhảy vào chỗ trống. Địa chỉ quá 47 bit thì nhân không cho biết nó là gì (x64 báo 0, ARM64 bỏ byte cao)
        overflow = !bad_jump && guard_hit(fault.addr);
        r.code = overflow ? ST_STACK_OVERFLOW : !bad_jump && vm_guard_hit_for(fault.addr, fault.write) ? ST_GUARD_PAGE : ST_ACCESS;
        r.n = 2; r.info[0] = bad_jump ? 8 : (u64)fault.write; r.info[1] = bad_jump ? c->rip : fault.addr;
    } else if (fault.sig == SIGFPE) r.code = divide_error(c);
    else if (fault.sig == SIGTRAP) { r.code = ST_BREAKPOINT; r.n = 1; }
    else { // SIGILL do execute() báo: mã nằm sẵn trong c->trap. Bằng 0 thì là lệnh lạ trong chính mã C của engine
        r.code = c->trap ? c->trap : ST_ILLEGAL; if (c->trap) fault.pc = 0;
        if (r.code == ST_ACCESS) { r.n = 2; r.info[0] = no_exec ? 8 : 0; r.info[1] = no_exec ? c->rip : ~0ull; bad_jump = no_exec; no_exec = false; } // #GP: Windows không biết địa chỉ nên ghi -1
        if (r.code == ST_BREAKPOINT) r.n = 1;
        c->trap = 0;
    }
    if (fault.jit || bad_jump || !in_native(c->rip)) ctx_from_cpu(c, x); else ctx_of_caller(c, x); // lỗi trong một hàm API: tính cho người gọi nó
    ctx_extend(c, &xc);
    r.addr = x->rip;
    if (fault.jit < 0) { fprintf(stderr, "engine: lỗi bộ nhớ trong mã đã dịch, rip chỉ gần đúng\n"); report(&r, x, false); _exit(3); }
    if (driver_fault && driver_fault(c)) guest_resume(c);
    if (r.code == ST_FAST_FAIL) { r.flags = F_NONCONTINUABLE; r.n = 1; r.info[0] = x->r[RCX]; report(&r, x, true); process_exit(r.code); } // __fastfail: không handler nào được gọi
    if (r.code == ST_ACCESS && memory && fault.addr < self->stack_low + guard_size() && self->stack_low - fault.addr + guard_size() < 0x20000 && x->r[RSP] < self->stack_low + guard_size() + 0x4000) {
        r.code = ST_STACK_OVERFLOW; report(&r, x, true); process_exit(r.code); // tràn lần nữa khi trang canh đã dùng: không còn chỗ để gọi handler
    }
    if (fault.sig == SIGTRAP || fault.sig == SIGFPE) fault.pc = 0; // engine tự báo, không phải lỗi của engine
    raise_exception(c, &r, x);
}

#if defined(__aarch64__)
static bool arm_stores(u32 i) { // dự phòng khi nhân không cho ESR: lệnh này ghi hay đọc bộ nhớ
    if ((i & 0xffffffe0) == 0xd50b7420) return true;              // DC ZVA
    if ((i & 0x0a000000) != 0x08000000) return false;             // không phải nhóm đọc ghi
    if ((i & 0x3b200c00) == 0x38200000) return true;              // LSE: LDADD, SWP...
    if ((i & 0x3e000000) == 0x38000000) return !(i >> 22 & 3);    // LDR, STR thanh ghi nguyên: 0 là ghi, còn lại là đọc (kể cả LDRSW)
    return !(i >> 22 & 1);                                        // LDP, STP, LDXR, STLR, và LDR/STR của NEON
}
#endif

// Vùng mã của các tệp đã nạp, để phân biệt lỗi trong mã C với lỗi trong mã do engine sinh ra. dladdr lấy khóa của ld.so
// nên không gọi được trong signal handler. Đọc /proc/self/maps một lần lúc mở; gặp địa chỉ lạ (thư viện nạp sau) thì đọc lại.
// Android nạp hàng trăm thư viện (vivo: 289 vùng trong adb shell, trong app còn hơn), nên bảng phải rộng. Đọc lại chỉ thêm vùng mới vào cuối:
// luồng khác đang tra không bao giờ thấy bảng bị thu ngắn.
#define NTEXT 4096
static struct { u64 lo, hi; } text[NTEXT];
static _Atomic int ntext;
static atomic_flag text_busy = ATOMIC_FLAG_INIT;
static void text_add(u64 lo, u64 hi) {
    int n = atomic_load(&ntext);
    for (int i = 0; i < n; i++) if (lo >= text[i].lo && hi <= text[i].hi) return;
    if (n < NTEXT) { text[n].lo = lo; text[n].hi = hi; atomic_store(&ntext, n + 1); }
}
static bool hex(const char **p, u64 *v) { *v = 0; const char *s = *p; for (;; s++) { int d = *s >= '0' && *s <= '9' ? *s - '0' : *s >= 'a' && *s <= 'f' ? *s - 'a' + 10 : -1; if (d < 0) break; *v = *v << 4 | (u64)d; } bool ok = s != *p; *p = s; return ok; }
static void text_scan(void) { // chỉ open, read, close: an toàn trong signal handler
    while (atomic_flag_test_and_set(&text_busy)) sched_yield();
    char b[4096]; int fd = open("/proc/self/maps", O_RDONLY | O_CLOEXEC), have = 0; ssize_t r;
    if (fd < 0) { atomic_flag_clear(&text_busy); return; }
    while ((r = read(fd, b + have, sizeof b - 1 - (size_t)have)) > 0) {
        have += (int)r; b[have] = 0; char *line = b;
        for (char *nl; (nl = strchr(line, '\n')); line = nl + 1) { // "lo-hi r-xp lệch thiết-bị inode tên"
            const char *p = line; u64 lo, hi;
            if (!hex(&p, &lo) || *p++ != '-' || !hex(&p, &hi) || p[3] != 'x') continue;
            const char *name = memchr(p, '/', (size_t)(nl - p)); bool vdso = nl - line > 6 && !memcmp(nl - 6, "[vdso]", 6);
            if (name || vdso) text_add(lo, hi);
        }
        have -= (int)(line - b); memmove(b, line, (size_t)have);
        if (have == (int)sizeof b - 1) have = 0; // dòng dài hơn cả vùng đệm: bỏ
    }
    close(fd); atomic_flag_clear(&text_busy);
}
static bool in_text(u64 pc) {
    for (int again = 0; again < 2; again++) {
        for (int i = 0, n = atomic_load(&ntext); i < n; i++) if (pc >= text[i].lo && pc < text[i].hi) return true;
        if (!again) text_scan();
    }
    return false;
}

bool shared_page_touch(u64 at); // nt_shared.c
static void handle_signal(int sig, siginfo_t *si, void *uc_) {
    if (sig == SIGSEGV && shared_page_touch((u64)si->si_addr)) return;
    ucontext_t *uc = uc_; int jit = self && jit_sync ? jit_sync(&self->cpu, uc) : 0; u64 pc, sp; int wr = 0;
#if defined(__x86_64__)
    pc = uc->uc_mcontext.gregs[REG_RIP]; sp = uc->uc_mcontext.gregs[REG_RSP]; wr = uc->uc_mcontext.gregs[REG_ERR] >> 1 & 1;
#elif defined(__aarch64__)
    pc = uc->uc_mcontext.pc; sp = uc->uc_mcontext.sp;
    bool esr = false;
    for (const u8 *p = (const u8 *)uc->uc_mcontext.__reserved; *(const u32 *)p && *(const u32 *)(p + 4); p += *(const u32 *)(p + 4))
        if (*(const u32 *)p == 0x45535201) { wr = *(const u64 *)(p + 8) >> 6 & 1; esr = true; break; } // bit WnR
    if (!esr && sig == SIGSEGV && si->si_addr != (void *)pc) wr = arm_stores(*(const u32 *)pc);
#endif
    if (!self || in_handler) {
        char s[160]; int n = snprintf(s, sizeof s, "engine: tín hiệu %d ở %#llx, địa chỉ %p%s\n", sig, (unsigned long long)pc, si->si_addr, self ? ", lỗi ngay trong lúc báo lỗi (tràn ngăn xếp của máy?)" : "");
        if (write(2, s, n)) { }
        _exit(3);
    }
    if (!jit && !in_text(pc)) jit = -1; // không nằm trong tệp nào: là mã đã dịch
    in_handler = 1;
    fault.sig = sig; fault.write = wr; fault.addr = (u64)si->si_addr; fault.pc = pc; fault.jit = jit;
    // Không xử lý ngay trong signal handler: đổi chỗ chạy tiếp sang fault_entry
#if defined(__x86_64__)
    uc->uc_mcontext.gregs[REG_RIP] = (greg_t)fault_entry; uc->uc_mcontext.gregs[REG_RSP] = (greg_t)(((sp - 512) & ~15ull) - 8); uc->uc_mcontext.gregs[REG_EFL] &= ~0x400;
#elif defined(__aarch64__)
    uc->uc_mcontext.pc = (u64)fault_entry; uc->uc_mcontext.sp = (sp - 512) & ~15ull;
#endif
}

// Mỗi luồng cần một ngăn xếp riêng cho tín hiệu, vì lỗi có thể là do tràn chính ngăn xếp của nó.
// Cấp bằng mmap chứ không để trong TLS: khung tín hiệu của máy có SVE tới vài chục KB, còn TLS lớn làm mọi luồng của engine tốn theo.
static __thread stack_t alt;
static void on_signal(int sig, siginfo_t *si, void *uc) {
    bool log = (sig == SIGSEGV || sig == SIGBUS) && fl_detail();
    u64 start = log ? fl_now() : 0;
    handle_signal(sig, si, uc);
    if (log) {
        atomic_fetch_add_explicit(&fl_signals, 1, memory_order_relaxed);
        atomic_fetch_add_explicit(&fl_signal_ns, fl_now() - start, memory_order_relaxed);
    }
}
void seh_thread_signals(void) {
    size_t need = getauxval(51), size = 64 << 10; // AT_MINSIGSTKSZ
    if (need + (32 << 10) > size) size = (need + (48 << 10)) & ~16383ul;
    alt.ss_sp = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_NORESERVE, -1, 0); alt.ss_size = size;
    if (alt.ss_sp == MAP_FAILED) { alt.ss_sp = NULL; return; }
    sigaltstack(&alt, NULL);
    guard_state = NULL; guard_own = 0;
    if (self && self->cpu.r[RSP] > self->stack_low + guard_size() + 0x2000) guard_arm();
}
void seh_thread_done(void) {
    if (!alt.ss_sp) return;
    stack_t off = { .ss_flags = SS_DISABLE };
    sigaltstack(&off, NULL); munmap(alt.ss_sp, alt.ss_size); alt.ss_sp = NULL;
}
void seh_install_signals(void) {
    static const int sig[] = { SIGSEGV, SIGBUS, SIGFPE, SIGILL, SIGTRAP };
    struct sigaction a = { .sa_sigaction = on_signal, .sa_flags = SA_SIGINFO | SA_ONSTACK };
    text_scan();
    seh_thread_signals();
    sigemptyset(&a.sa_mask);
    for (size_t i = 0; i < sizeof sig / sizeof *sig; i++) sigaction(sig[i], &a, NULL);
}

// ---- API ----
#define API(name) static u64 f_##name(__attribute__((unused)) Cpu *c)

API(RaiseException) {
    u32 code = U32(0), n = U32(2); const u64 *a = P(const u64, 3);
    if (code == 0x406D1388) { // chỉ để đặt tên luồng cho trình gỡ lỗi: {0x1000, tên, tid, 0}
        if (a && n >= 2 && a[1] && ((u32)a[2] == ~0u || (u32)a[2] == self->id)) { char t[16]; snprintf(t, sizeof t, "%s", (const char *)a[1]); prctl(PR_SET_NAME, t); }
    }
    XCtx x; ctx_in_raise(c, &x.c); ctx_extend(c, &x);
    Rec r = { .code = code, .flags = F_SOFTWARE | (U32(1) & F_NONCONTINUABLE), .addr = x.c.rip };
    if (a) { r.n = n > 15 ? 15 : n; memcpy(r.info, a, r.n * 8); }
    raise_exception(c, &r, &x.c);
}
// OutputDebugString cũng là một ngoại lệ, nhưng kernelbase tự bắt nó nên chỉ các bộ xử lý vectored thấy
void seh_debug_print(Cpu *c, const void *text, bool wide);
void seh_debug_print(Cpu *c, const void *text, bool wide) {
    if (!text) return;
    u64 n = wide ? 0 : strlen(text) + 1;
    if (wide) while (((const u16 *)text)[n++]) {}
    if (WOW_ON) { if (wow_first_chance) wow_first_chance(c, wide ? 0x4001000A : 0x40010006, 2, (u32[]){ (u32)n, (u32)(u64)text }); return; }
    if (!veh[0].n) return;
    XCtx x; ctx_in_raise(c, &x.c); ctx_extend(c, &x);
    Rec r = { .code = wide ? 0x4001000A : 0x40010006, .addr = x.c.rip, .n = 2, .info = { n, (u64)text } };
    vectored(c, 0, &r, &x.c, &x.c);
}
API(RaiseFailFastException) { // chết ngay, không cho ai bắt
    Rec own = { .code = 0xC0000602, .flags = 1 }, *r = arg(c, 0) ? P(Rec, 0) : &own; Ctx x;
    if (arg(c, 1)) x = *P(Ctx, 1); else ctx_of_caller(c, &x);
    if (!r->addr) r->addr = x.rip;
    report(r, &x, false); process_exit(r->code);
}
u64 vg_raise(Cpu *c, u32 code); u64 vg_raise(Cpu *c, u32 code) { XCtx x; Rec r = { .code = code }; ctx_of_caller(c, &x.c); ctx_extend(c, &x); r.addr = x.c.rip; raise_exception(c, &r, &x.c); } // hàm API tự ném, như thể người gọi ném
API(RtlRaiseException) { XCtx x; Rec *r = P(Rec, 0); ctx_of_caller(c, &x.c); ctx_extend(c, &x); r->addr = x.c.rip; raise_exception(c, r, &x.c); }
API(RtlRaiseStatus) { XCtx x; ctx_of_caller(c, &x.c); ctx_extend(c, &x); Rec r = { .code = U32(0), .flags = F_NONCONTINUABLE, .addr = x.c.rip }; raise_exception(c, &r, &x.c); }
API(RtlCaptureContext) { Ctx x; ctx_of_caller(c, &x); ctx_capture(P(void, 0), &x); return 0; }
static void ctx_parts(Ctx *d, const Ctx *s, u32 want);
static _Noreturn void continue_at(Cpu *c, const Ctx *from, Rec *rec) { // CONTEXT của chương trình: chỉ nhận phần mà ContextFlags khai
    Ctx now; ctx_from_cpu(c, &now); ctx_put_high(c, from);
    ctx_parts(&now, from, from->flags & 15 ? from->flags : 15); // cờ trống là chương trình tự dựng CONTEXT mà quên khai
    restore(c, &now, rec);
}
API(RtlRestoreContext) { continue_at(c, P(Ctx, 0), P(Rec, 1)); }
API(NtContinue) { continue_at(c, P(Ctx, 0), NULL); }
API(_local_unwind) { unwind_to(c, arg(c, 0), arg(c, 1), NULL, 0, NULL, NULL); }

bool seh_longjmp(Cpu *c, const void *buf, int value) {
    const u64 *j = buf; u64 target = j[0]; Ctx x; CallFrame *f = self->frames;
    if (!target || !on_stack(target)) return false;
    ctx_of_caller(c, &x);
    for (;;) { // dò thử: có khung nào mang đúng địa chỉ đó không
        u64 base, frame; Mark *k; const RtFn *fe;
        if (!x.rip || !on_stack(x.r[RSP])) return false;
        if ((fe = lookup(x.rip, &base))) { virt_unwind(0, base, x.rip, fe, &x, NULL, &frame, NULL); if (frame == target) break; if (frame > target) return false; }
        else if (leaf(x.rip)) { x.rip = *(u64 *)x.r[RSP]; x.r[RSP] += 8; }
        else if (!cross(&x, &f, &k)) return false;
        else if (k && k->kind == MARK_UNWIND) x = *k->dc->ctx;
    }
    Rec r = { .code = ST_LONGJUMP, .n = 1, .info = { (u64)buf } };
    unwind_to(c, target, j[10], &r, (u32)(value ? value : 1), NULL, NULL);
}
API(RtlUnwind) { unwind_to(c, arg(c, 0), arg(c, 1), P(Rec, 2), arg(c, 3), NULL, NULL); }
API(RtlUnwindEx) {
    unwind_ex(c, arg(c, 0), arg(c, 1), P(Rec, 2), arg(c, 3), NULL, NULL, P(Ctx, 4), P(void, 5));
}
API(RtlLookupFunctionEntry) {
    u64 pc = arg(c, 0), *base = P(u64, 1); Module *m = module_at(pc);
    *base = m ? m->base : 0;
    return (u64)lookup(pc, base);
}
API(RtlVirtualUnwind) {
    void *data = NULL; u64 frame;
    u64 h = virt_unwind(U32(0), arg(c, 1), arg(c, 2), P(const RtFn, 3), P(Ctx, 4), &data, &frame, P(u64 *, 7));
    if (arg(c, 5) && h) *P(void *, 5) = data;
    *P(u64, 6) = frame;
    return h;
}
API(RtlPcToFileHeader) { Module *m = module_at(arg(c, 0)); u64 b = m ? m->base : 0; if (arg(c, 1)) *P(u64, 1) = b; return b; }
API(RtlCaptureStackBackTrace) {
    u32 skip = U32(0), n = U32(1), got = 0, hash = 0; u64 *out = P(u64, 2); Ctx x; CallFrame *f = self->frames;
    ctx_of_caller(c, &x);
    do {
        if (!in_module(x.rip) && !lookup(x.rip, NULL)) continue; // ranh giới với mã C: không tính
        if (skip) { skip--; continue; }
        if (got == n) break;
        out[got++] = x.rip; hash += (u32)x.rip;
    } while (step(&x, &f));
    if (arg(c, 3)) *P(u32, 3) = hash;
    return got;
}

static u64 table_add(Table t) {
    Table *n = malloc(sizeof *n); *n = t;
    n->sorted = true;
    for (u32 i = 1; i < t.n; i++) if (t.fn[i].begin < t.fn[i - 1].begin) n->sorted = false;
    pthread_mutex_lock(&tables_lock); n->next = tables; tables = n; pthread_mutex_unlock(&tables_lock);
    return (u64)n;
}
static bool table_remove(u64 key) {
    pthread_mutex_lock(&tables_lock);
    Table **p = &tables; while (*p && (*p)->key != key && (u64)*p != key) p = &(*p)->next;
    Table *t = *p; if (t) *p = t->next;
    pthread_mutex_unlock(&tables_lock);
    free(t);
    return t != NULL;
}
API(RtlAddFunctionTable) {
    const RtFn *f = P(const RtFn, 0); u32 n = U32(1), lo = ~0u, hi = 0; u64 base = arg(c, 2);
    for (u32 i = 0; i < n; i++) { if (f[i].begin < lo) lo = f[i].begin; if (f[i].end > hi) hi = f[i].end; }
    if (n) table_add((Table){ .key = (u64)f, .base = base, .lo = base + lo, .hi = base + hi, .fn = f, .n = n });
    return 1;
}
API(RtlDeleteFunctionTable) { return table_remove(arg(c, 0)); }
API(RtlInstallFunctionTableCallback) {
    if ((arg(c, 0) & 3) != 3) return 0;
    table_add((Table){ .key = arg(c, 0), .base = arg(c, 1), .lo = arg(c, 1), .hi = arg(c, 1) + U32(2), .cb = arg(c, 3), .ctx = arg(c, 4) });
    return 1;
}
API(RtlAddGrowableFunctionTable) { // số mục tăng dần sau này, nên phạm vi lấy theo tham số
    *P(u64, 0) = table_add((Table){ .key = arg(c, 1), .base = arg(c, 4), .lo = arg(c, 4), .hi = arg(c, 5), .fn = P(const RtFn, 1), .n = U32(2) });
    return 0;
}
API(RtlGrowFunctionTable) { P(Table, 0)->n = U32(1); return 0; }
API(RtlDeleteGrowableFunctionTable) { table_remove(arg(c, 0)); return 0; }

static u64 veh_add(int w, bool front, u64 fn) {
    static u64 next = 0x1000;
    pthread_mutex_lock(&veh_lock);
    u64 id = 0;
    if (veh[w].n < 64) {
        int at = front ? 0 : veh[w].n;
        memmove(veh[w].h + at + 1, veh[w].h + at, (veh[w].n - at) * sizeof(Veh));
        id = next += 16; veh[w].h[at] = (Veh){ (void *)id, fn }; veh[w].n++;
    }
    pthread_mutex_unlock(&veh_lock);
    return id;
}
static u64 veh_remove(int w, const void *id) {
    pthread_mutex_lock(&veh_lock);
    int i = 0; while (i < veh[w].n && veh[w].h[i].id != id) i++;
    bool ok = i < veh[w].n;
    if (ok) { veh[w].n--; memmove(veh[w].h + i, veh[w].h + i + 1, (veh[w].n - i) * sizeof(Veh)); }
    pthread_mutex_unlock(&veh_lock);
    return ok;
}
API(AddVectoredExceptionHandler) { return veh_add(0, U32(0), arg(c, 1)); }
API(AddVectoredContinueHandler) { return veh_add(1, U32(0), arg(c, 1)); }
API(RemoveVectoredExceptionHandler) { return veh_remove(0, P(void, 0)); }
API(RemoveVectoredContinueHandler) { return veh_remove(1, P(void, 0)); }
API(SetUnhandledExceptionFilter) { return atomic_exchange(&top_filter, arg(c, 0)); }
API(UnhandledExceptionFilter) { u64 a = arg(c, 0), f = top_filter; return f ? guest_call(c, f, 1, &a) : 1; }

// ContextFlags nói phần nào của CONTEXT có nghĩa: 1 rip, rsp, cờ; 2 thanh ghi nguyên; 8 XMM và MXCSR
static void ctx_parts(Ctx *d, const Ctx *s, u32 want) {
    u64 sp = d->r[RSP];
    if (want & 2) { memcpy(d->r, s->r, sizeof d->r); d->r[RSP] = sp; }
    if (want & 1) { d->r[RSP] = s->r[RSP]; d->rip = s->rip; d->eflags = s->eflags; memcpy(d->seg, s->seg, sizeof d->seg); }
    if (want & 8) { d->mxcsr = s->mxcsr; d->fx = s->fx; }
    d->flags |= want & 15;
}
void ctx_apply(Cpu *c, const void *x); // người gọi lo chế độ làm tròn của máy: set_mxcsr chỉ có tác dụng với luồng đang gọi
void ctx_apply(Cpu *c, const void *x) {
    Ctx now;
    ctx_from_cpu(c, &now); ctx_parts(&now, x, ((const Ctx *)x)->flags); ctx_put_high(c, x);
    ctx_to_cpu(c, &now);
    if (self && c != &self->cpu) set_mxcsr(&self->cpu, self->cpu.mxcsr); // trả lại chế độ làm tròn cho luồng đang gọi
}
struct ThreadObj;
static void ctx_copy(Cpu *c, void *x) { ctx_from_cpu(c, &((XCtx *)x)->c); ctx_extend(c, x); }
u32 thread_suspend(struct ThreadObj *o); u32 thread_resume(struct ThreadObj *o);
int thread_peek(struct ThreadObj *o, void *out, void (*copy)(Cpu *, void *));
bool thread_poke(struct ThreadObj *o, const void *x, size_t n);

extern Obj *sync_handle(Cpu *, u64, int, u32); // nt_core.c
API(GetThreadContext) {
    Obj *o = sync_handle(c, arg(c, 0), OBJ_THREAD, 8); Thread *t = thread_of_obj(o); XCtx x; Ctx *out = P(Ctx, 1); bool ok = false;
    if (t && t == self) { ctx_of_caller(c, &x.c); ctx_extend(c, &x); ok = true; }
    else if (t) { // luồng chưa bị dừng thì dừng nó một thoáng, để không đọc phải trạng thái dở dang
        thread_suspend((void *)o); ok = thread_peek((void *)o, &x, ctx_copy) != 0; thread_resume((void *)o);
    }
    if (ok) { ctx_parts(out, &x.c, out->flags); XArea *a = ctx_xarea(out); if (a && x.c.flags & HAS_XSTATE) { a->mask |= 4; memcpy(a->high, x.x.high, sizeof a->high); } }
    else if (o) set_err(c, 31);
    obj_put(o);
    return ok;
}
API(SetThreadContext) { // luồng phải đang bị SuspendThread
    Obj *o = sync_handle(c, arg(c, 0), OBJ_THREAD, 0x10); Thread *t = thread_of_obj(o); XCtx x; const XArea *a = ctx_xarea(P(Ctx, 1));
    memcpy(&x.c, P(void, 1), sizeof x.c); x.c.flags &= ~(u32)HAS_XSTATE;
    if (a) { ctx_extend(c, &x); x.x.mask = a->mask; memcpy(x.x.high, a->high, sizeof x.x.high); }
    bool ok = t && t != self && thread_poke((void *)o, &x, sizeof x);
    if (!ok && o) set_err(c, 31);
    obj_put(o);
    return ok;
}

// ---- CONTEXT mở rộng do chương trình tự cấp ----
API(GetEnabledXStateFeatures) { return cpu_avx ? 7 : 3; } // x87, SSE, AVX
static u64 init_context(Cpu *c, u64 features) { // (vùng nhớ, cờ, **CONTEXT, *cỡ)
    u64 buf = arg(c, 0); u32 flags = U32(1), *len = P(u32, 3); bool ext = (flags & (0x100000 | HAS_XSTATE)) == (0x100000 | HAS_XSTATE) && features & 4 && cpu_avx;
    u32 need = (u32)(ext ? offsetof(XCtx, x) + sizeof(XArea) + 63 : sizeof(Ctx) + sizeof(CtxEx) + 15);
    if (!len) { set_err(c, 87); return 0; }
    if (!buf || *len < need) { *len = need; set_err(c, 122); return 0; }
    Ctx *x = (Ctx *)(ext ? (buf + 63) & ~63ull : (buf + 15) & ~15ull); CtxEx *e = (CtxEx *)(x + 1);
    x->flags = ext ? flags : flags & ~(u32)HAS_XSTATE;
    *e = (CtxEx){ { -(i32)sizeof(Ctx), ext ? sizeof(XCtx) : sizeof(Ctx) + sizeof(CtxEx) }, { -(i32)sizeof(Ctx), sizeof(Ctx) }, { offsetof(XCtx, x) - offsetof(XCtx, ex), ext ? sizeof(XArea) : 0 } };
    if (ext) memset((u8 *)e + e->xstate.off, 0, 64);
    *P(u64, 2) = (u64)x; *len = need;
    return 1;
}
API(InitializeContext) { return init_context(c, 7); }
API(InitializeContext2) { return init_context(c, arg(c, 4)); }
API(LocateXStateFeature) { // (CONTEXT, tính năng, *cỡ): 0 x87, 1 SSE, 2 nửa cao YMM
    Ctx *x = P(Ctx, 0); XArea *a = ctx_xarea(x); u32 k = U32(1), n = k == 0 ? 160 : k == 1 ? 256 : k == 2 && a ? 256 : 0;
    if (arg(c, 2)) *P(u32, 2) = n;
    return !n ? 0 : k == 0 ? (u64)&x->fx : k == 1 ? (u64)x->fx.x : (u64)a->high;
}
API(GetXStateFeaturesMask) { XArea *a = ctx_xarea(P(Ctx, 0)); if (!arg(c, 1)) return 0; *P(u64, 1) = a ? (a->mask & 4) | 3 : P(Ctx, 0)->flags & 8 ? 3 : 0; return 1; }
API(SetXStateFeaturesMask) {
    Ctx *x = P(Ctx, 0); XArea *a = ctx_xarea(x); u64 m = arg(c, 1);
    if (m & 4 && !a) return 0;
    if (m & 3) x->flags |= 0x100008;
    if (a) { a->mask = m & 4; if (!(m & 4)) memset(a->high, 0, sizeof a->high); }
    return 1;
}
API(CopyContext) { // (đích, cờ, nguồn)
    Ctx *d = P(Ctx, 0), *s = P(Ctx, 2); u32 f = U32(1); XArea *a = ctx_xarea(d), *b = ctx_xarea(s);
    ctx_parts(d, s, f & s->flags);
    if (f & HAS_XSTATE) {
        if (!a) { set_err(c, 87); return 0; }
        a->mask = b ? b->mask & 4 : 0;
        if (a->mask) memmove(a->high, b->high, sizeof a->high);
        else memset(a->high, 0, sizeof a->high);
    }
    return 1;
}

// Handler của __try/__except/__finally. Bảng khối: {đầu, cuối, bộ lọc hay hàm finally, nơi nhảy tới (0 là finally)}
API(__C_specific_handler) {
    Rec *rec = P(Rec, 0); u64 frame = arg(c, 1), ptrs[2] = { (u64)rec, arg(c, 2) }; Disp *dc = P(Disp, 3);
    const u32 *t = dc->data; u32 n = *t; u64 base = dc->base, pc = dc->pc - base, to = dc->target - base;
    const struct { u32 begin, end, fn, jump; } *s = (const void *)(t + 1);
    for (u32 i = dc->scope; i < n; i++) {
        if (pc < s[i].begin || pc >= s[i].end) continue;
        if (!(rec->flags & F_UNWIND)) {
            if (!s[i].jump) continue;
            i32 r = s[i].fn == 1 ? 1 : (i32)guest_call(c, base + s[i].fn, 2, (u64[]){ (u64)ptrs, frame });
            if (r < 0) return CONTINUE_EXECUTION;
            if (r > 0) unwind_to(c, frame, base + s[i].jump, rec, rec->code, NULL, NULL);
            continue;
        }
        if (rec->flags & F_TARGET) { // đích nằm trong chính khối này, hoặc là phần __except của nó: đã dọn đủ
            if (s[i].jump ? to == s[i].jump : to >= s[i].begin && to < s[i].end) break;
        }
        if (!s[i].jump) { dc->scope = i + 1; guest_call(c, base + s[i].fn, 2, (u64[]){ 1, frame }); }
    }
    return CONTINUE_SEARCH;
}
// ---- C++ của MSVC (vcruntime140) ----
// Bảng của trình dịch, định dạng FuncInfo bản 3. Mỗi điểm trong hàm có một "trạng thái"; khối try là một khoảng trạng thái,
// và unwind[] cho biết ra khỏi một trạng thái thì phải hủy gì và về trạng thái nào.
typedef struct { u32 magic; i32 max_state; u32 unwind; u32 n_try, tries; u32 n_ip, ips; i32 help; u32 types; i32 flags; } FuncInfo;
typedef struct { i32 to; u32 action; } UnwindRow;
typedef struct { i32 lo, hi, catch_hi, n; u32 handlers; } TryRow;
typedef struct { u32 adj, type; i32 obj; u32 fn, frame; } CatchRow; // frame: ô trong khung của khối catch chứa con trỏ khung hàm mẹ
typedef struct { u32 ip; i32 state; } IpRow;
typedef struct { u32 attr, destroy, compat, types; } ThrowInfo;
typedef struct { u32 props, type; i32 mdisp, pdisp, vdisp; u32 size, copy; } Catchable;
enum { CXX_CODE = (int)0xE06D7363, CXX_MAGIC = 0x19930520 };

// Các khối catch đang chạy của luồng, khối trong cùng đứng đầu
// Bảng đã giải ra, chung cho bản 3 và bản 4 (bản nén của Visual Studio 2019 trở đi)
typedef struct { u32 adj, type, fn, obj; u64 next[2]; } CatchV;      // next: nơi chạy tiếp khi khối catch chỉ trả về số 0 hay 1
typedef struct { i32 lo, hi, catch_hi; int n; CatchV *h; } TryV;
typedef struct { i32 to; int kind; u32 action, obj; } UnwindV;       // kind 0: không làm gì, 1: hủy vật, 2: hủy qua con trỏ, 3: gọi đoạn dọn
typedef struct { i32 state, floor, ceil; int flags, n_try, n_uw; u64 frame; TryV *tries; UnwindV *uw; } View; // tries và uw nằm chung một vùng cấp phát

typedef struct Catch { struct Catch *up; Mark *mark; u64 frame, obj, info, base; i32 state; Rec rec; } Catch; // rec: cho __current_exception
typedef struct { Catch *top; Rec *rec; Ctx *ctx; i32 processing; void *notes; } CxxThread;
static CxxThread *cxx(void) { return self->seh ? self->seh : (self->seh = calloc(1, sizeof(CxxThread))); }

static void destroy_object(Cpu *c, u64 obj, u64 info, u64 base) {
    const ThrowInfo *t = (const ThrowInfo *)info;
    if (obj && t && t->destroy) guest_call(c, base + t->destroy, 1, &obj);
}
// Bỏ các khối catch mà lượt dọn này vượt qua; hủy ngoại lệ của chúng, trừ cái đang bay tiếp
static void drop_catches(Cpu *c, u64 frame, u64 flying) {
    CxxThread *t = cxx();
    while (t->top && t->top->frame <= frame) {
        Catch *k = t->top; t->top = k->up;
        bool used = k->obj == flying;
        for (Catch *u = t->top; u; u = u->up) used |= u->obj == k->obj;
        if (t->rec == &k->rec) t->rec = t->top ? &t->top->rec : NULL;
        if (!used) destroy_object(c, k->obj, k->info, k->base);
        free(k);
    }
}
static u32 func_begin(const Disp *dc) { // đoạn bị tách thì lần về mục gốc của hàm
    const RtFn *f = dc->fe;
    for (const u8 *ui; ui = (const u8 *)(dc->base + f->unwind), ui[0] >> 3 & 4;) f = (const RtFn *)(ui + 4 + ((ui[2] + 1) & ~1) * 2);
    return f->begin;
}
static bool view3(View *v, const Disp *dc, u64 own, const FuncInfo *fi) {
    u64 base = dc->base; u32 magic = fi->magic & 0x1fffffff, pc = (u32)(dc->pc - base), begin = func_begin(dc), lo = 0, hi = fi->n_ip; size_t rows = 0;
    if (magic < 0x19930520 || magic > 0x19930522) return false;
    const TryRow *tr = (const TryRow *)(base + fi->tries); const UnwindRow *uw = (const UnwindRow *)(base + fi->unwind); const IpRow *ip = (const IpRow *)(base + fi->ips);
    for (u32 i = 0; i < fi->n_try; i++) rows += tr[i].n;
    *v = (View){ .floor = -1, .ceil = 0x7fffffff, .flags = fi->flags, .n_try = (int)fi->n_try, .n_uw = fi->max_state, .frame = own };
    v->tries = calloc(1, fi->n_try * sizeof(TryV) + rows * sizeof(CatchV) + fi->max_state * sizeof(UnwindV) + 1);
    CatchV *h = (CatchV *)(v->tries + fi->n_try); v->uw = (UnwindV *)(h + rows);
    for (i32 i = 0; i < fi->max_state; i++) v->uw[i] = (UnwindV){ uw[i].to, uw[i].action ? 3 : 0, uw[i].action, 0 };
    while (lo < hi) { u32 m = (lo + hi) / 2; if (ip[m].ip <= pc) lo = m + 1; else hi = m; }
    v->state = lo ? ip[lo - 1].state : -1;
    for (u32 i = 0; i < fi->n_try; i++) {
        const CatchRow *c = (const CatchRow *)(base + tr[i].handlers);
        v->tries[i] = (TryV){ tr[i].lo, tr[i].hi, tr[i].catch_hi, tr[i].n, h };
        for (i32 j = 0; j < tr[i].n; j++) {
            *h++ = (CatchV){ c[j].adj, c[j].type, c[j].fn, (u32)c[j].obj, { 0, 0 } };
            // Khung này là một khối catch của hàm? Khi đó chỉ lo phần nằm trong khối; phần ngoài để khung của hàm mẹ lo
            if (c[j].fn == begin) { v->frame = *(u64 *)(own + c[j].frame); v->floor = tr[i].hi; v->ceil = tr[i].catch_hi; }
        }
    }
    return true;
}

// Bản 4: số nguyên dài 1 tới 5 byte, số bit 1 ở đuôi cho biết độ dài
static u32 unpack(const u8 **p) {
    const u8 *q = *p; int extra = __builtin_ctz(~(u32)(q[0] & 15)); u32 v = 0;
    if (extra == 4) { memcpy(&v, q + 1, 4); *p += 5; return v; }
    memcpy(&v, q, extra + 1); *p += extra + 1;
    return v >> (extra + 1);
}
static i32 unpack32(const u8 **p) { i32 v; memcpy(&v, *p, 4); *p += 4; return v; }
static bool view4(View *v, const Disp *dc, u64 own, const u8 *p) {
    enum { IS_CATCH = 1, SPLIT = 2, BBT = 4, HAS_UNWIND = 8, HAS_TRY = 16, EHS = 32, NOEXCEPT = 64, MAX_TRY = 256, MAX_ROWS = 1024 };
    u64 base = dc->base; u32 begin = func_begin(dc), pc = (u32)(dc->pc - base); int head = *p++;
    if (head & BBT) unpack(&p);
    const u8 *uw = head & HAS_UNWIND ? (const u8 *)base + unpack32(&p) : NULL, *tr = head & HAS_TRY ? (const u8 *)base + unpack32(&p) : NULL, *ip = (const u8 *)base + unpack32(&p);
    int n_uw = uw ? (int)unpack(&uw) : 0, n_try = tr ? (int)unpack(&tr) : 0, rows = 0;
    if (n_try > MAX_TRY) return false;
    *v = (View){ .state = -1, .floor = -1, .ceil = 0x7fffffff, .flags = (head & EHS ? 1 : 0) | (head & NOEXCEPT ? 4 : 0), .n_try = n_try, .n_uw = n_uw, .frame = own };
    if (head & IS_CATCH) v->frame = *(u64 *)(own + unpack(&p));
    v->tries = calloc(1, n_try * sizeof(TryV) + MAX_ROWS * sizeof(CatchV) + n_uw * (sizeof(UnwindV) + sizeof(u32)) + 1);
    CatchV *h = (CatchV *)(v->tries + n_try); v->uw = (UnwindV *)(h + MAX_ROWS);
    u32 *at = (u32 *)(v->uw + n_uw); const u8 *start = uw;
    for (int i = 0; i < n_uw; i++) { // trạng thái kế ghi bằng khoảng lùi tính theo byte
        at[i] = (u32)(uw - start);
        u32 w = unpack(&uw), back = w >> 2; UnwindV *u = v->uw + i;
        *u = (UnwindV){ -1, w & 3, 0, 0 };
        if (u->kind) u->action = (u32)unpack32(&uw);
        if (u->kind == 1 || u->kind == 2) u->obj = unpack(&uw);
        for (int j = i - 1; j >= 0 && back <= at[i]; j--) if (at[j] == at[i] - back) { u->to = j; break; }
    }
    if (head & SPLIT) for (int n = (int)unpack(&ip); n > 0; n--) { u32 seg = (u32)unpack32(&ip); i32 map = unpack32(&ip); if (seg == begin) { ip = (const u8 *)base + map; break; } }
    u32 x = begin;
    for (int n = (int)unpack(&ip); n > 0; n--) { x += unpack(&ip); i32 st = (i32)unpack(&ip) - 1; if (x > pc) break; v->state = st; }
    for (int i = 0; i < n_try; i++) {
        i32 lo = (i32)unpack(&tr), hi = (i32)unpack(&tr), chi = (i32)unpack(&tr); const u8 *q = (const u8 *)base + unpack32(&tr); int n = (int)unpack(&q);
        if ((rows += n) > MAX_ROWS) { free(v->tries); return false; }
        v->tries[i] = (TryV){ lo, hi, chi, n, h };
        for (int j = 0; j < n; j++, h++) {
            int f = *q++;
            if (f & 1) h->adj = unpack(&q);
            if (f & 2) h->type = (u32)unpack32(&q);
            if (f & 4) h->obj = unpack(&q);
            h->fn = (u32)unpack32(&q);
            for (int k = 0; k < (f >> 4 & 3) && k < 2; k++) h->next[k] = base + (f & 8 ? (u32)unpack32(&q) : begin + unpack(&q));
        }
    }
    return true;
}
static u64 adjust(u64 p, const Catchable *t) { u64 r = p + (i64)t->mdisp; if (t->pdisp >= 0) r += t->pdisp + (i64)*(i32 *)(*(u64 *)(p + t->pdisp) + t->vdisp); return r; }

static const Catchable *match(u64 base, const CatchV *h, u64 tbase, const ThrowInfo *ti) { // NULL: không hợp
    const u32 *list = (const u32 *)(tbase + ti->types); const char *want = (const char *)(base + h->type + 16);
    for (u32 i = 0; i < list[0]; i++) {
        const Catchable *t = (const Catchable *)(tbase + list[1 + i]);
        if (strcmp(want, (const char *)(tbase + t->type + 16))) continue;
        if ((t->props & 2 && !(h->adj & 8)) || (ti->attr & 1 && !(h->adj & 1)) || (ti->attr & 2 && !(h->adj & 2))) continue;
        return t;
    }
    return NULL;
}
static void make_object(Cpu *c, const CatchV *h, const Catchable *t, u64 obj, u64 tbase, u64 frame) {
    u64 at = frame + (i64)(i32)h->obj, from = adjust(obj, t), v; void *slot = (void *)at; // ô có thể lệch hàng nên chỉ dùng memcpy
    if (!h->obj) return;
    if (h->adj & 8) memcpy(slot, &from, 8);
    else if (t->props & 1) { // kiểu đơn giản; con trỏ thì phải dời sang lớp cha
        memmove(slot, (void *)obj, t->size);
        if (t->size == 8 && (t->mdisp || t->pdisp >= 0)) { memcpy(&v, slot, 8); if (v) v = adjust(v, t), memcpy(slot, &v, 8); }
    }
    else if (!t->copy) memmove(slot, (void *)from, t->size);
    else guest_call(c, tbase + t->copy, t->props & 4 ? 3 : 2, (u64[]){ at, from, 1 });
}

typedef struct { u64 fn, frame, own, next[2]; i32 state; u64 obj, info, base; Rec rec; } Landing; // rec.info[13], [14]: dấu riêng và trạng thái phải dọn tới
// Chạy khối catch trên ngăn xếp cũ (vật bị ném còn nằm ở đó), trả về nơi chạy tiếp
static u64 run_catch(Cpu *c, Ctx *x, void *arg) {
    Landing l = *(Landing *)arg; CxxThread *t = cxx();
    drop_catches(c, l.own, l.obj);
    u64 sp = c->r[RSP]; Mark *m = (Mark *)((sp - sizeof(Mark) - 32) & ~15ull);
    Catch *k = malloc(sizeof *k); *k = (Catch){ t->top, m, l.own, l.obj, l.info, l.base, l.state, l.rec }; t->rec = &k->rec;
    *m = (Mark){ MAGIC, (u64)m, MARK_CATCH, x, NULL, (u64)k };
    t->top = k; if (l.info && t->processing > 0) t->processing--; c->r[RSP] = (u64)m;
    u64 next = guest_call(c, l.fn, 2, (u64[]){ l.frame, l.frame });
    c->r[RSP] = sp;
    drop_catches(c, l.own, 0);
    return next < 2 && l.next[next] ? l.next[next] : next;
}

static u64 cxx_handler(Cpu *c, bool packed) {
    Rec *rec = P(Rec, 0); u64 own = arg(c, 1); Disp *dc = P(Disp, 3); u64 base = dc->base, info = base + *(const u32 *)dc->data; View v;
    if (!(packed ? view4(&v, dc, own, (const u8 *)info) : view3(&v, dc, own, (const FuncInfo *)info))) return CONTINUE_SEARCH;
    CxxThread *t = cxx();
    for (Catch *k = t->top; k; k = k->up) if (k->frame == own && k->mark->magic == MAGIC && k->mark->pad == (u64)k) { v.state = k->state; break; } // đang có khối catch chạy: khối try của nó đã qua

    if (rec->flags & F_UNWIND) {
        i32 stop = v.floor;
        if (rec->flags & F_TARGET) { // khung bắt được: chỉ hủy tới đầu khối try
            if (rec->info[13] == MAGIC) stop = (i32)rec->info[14];
            if (rec->code == ST_LONGJUMP) stop = v.state;
        }
        while (v.state > stop && v.state > v.floor && v.state < v.n_uw) {
            UnwindV u = v.uw[v.state];
            if (u.kind == 3) guest_call(c, base + u.action, 2, (u64[]){ v.frame, v.frame });
            else if (u.kind) { u64 o = v.frame + (i64)(i32)u.obj; if (u.kind == 2) o = *(u64 *)o; guest_call(c, base + u.action, 1, &o); }
            v.state = u.to;
        }
        free(v.tries);
        return CONTINUE_SEARCH;
    }

    bool is_cxx = rec->code == (u32)CXX_CODE && rec->n >= 4 && rec->info[0] >= CXX_MAGIC && rec->info[0] <= CXX_MAGIC + 2;
    const ThrowInfo *ti = is_cxx ? (const ThrowInfo *)rec->info[2] : NULL;
    if (!is_cxx && v.flags & 1) v.n_try = 0; // dịch với /EHs: catch (...) không nhận lỗi phần cứng
    u64 translate = !is_cxx && crt_se_translator ? crt_se_translator() : 0;
    for (int i = 0; translate && i < v.n_try; i++) if (v.state >= v.tries[i].lo && v.state <= v.tries[i].hi) { // hàm này thường ném luôn một ngoại lệ C++ thay chỗ, và không trở về
        free(v.tries); u64 p[2] = { (u64)rec, arg(c, 2) };
        guest_call(c, translate, 2, (u64[]){ rec->code, (u64)p });
        if (!(packed ? view4(&v, dc, own, (const u8 *)info) : view3(&v, dc, own, (const FuncInfo *)info))) return CONTINUE_SEARCH;
        translate = 0;
    }
    for (int i = 0; i < v.n_try; i++) {
        TryV tr = v.tries[i];
        if (v.state < tr.lo || v.state > tr.hi || tr.lo <= v.floor || tr.catch_hi > v.ceil) continue;
        for (int j = 0; j < tr.n; j++) {
            CatchV *h = tr.h + j; bool any = !h->type || !*(const char *)(base + h->type + 16); const Catchable *ct = NULL;
            if (any ? !is_cxx && h->adj & 0x40 : !ti || !(ct = match(base, h, rec->info[3], ti))) continue;
            if (ct) make_object(c, h, ct, rec->info[1], rec->info[3], v.frame);
            // trong lúc khối catch chạy, khung này coi như đang ở trạng thái bao ngoài khối try
            i32 outer = tr.lo < v.n_uw ? v.uw[tr.lo].to : -1;
            Landing l = { base + h->fn, v.frame, own, { h->next[0], h->next[1] }, outer, is_cxx ? rec->info[1] : 0, is_cxx ? rec->info[2] : 0, is_cxx ? rec->info[3] : 0, *rec };
            l.rec.info[13] = MAGIC; l.rec.info[14] = (u64)(i64)outer;
            t->ctx = NULL;
            free(v.tries);
            unwind_to(c, own, dc->pc, &l.rec, 0, run_catch, &l);
        }
    }
    free(v.tries);
    if (v.flags & 4 && is_cxx) { // hàm noexcept
        u64 fn = api_address("crt", "terminate");
        if (fn) guest_call(c, fn, 0, NULL);
        fprintf(stderr, "terminate: ngoại lệ C++ thoát khỏi hàm noexcept\n"); process_exit(3);
    }
    return CONTINUE_SEARCH;
}
API(__CxxFrameHandler3) { return cxx_handler(c, false); }
API(__CxxFrameHandler4) { return cxx_handler(c, true); }
API(_CxxThrowException) {
    XCtx xc; Ctx *x = &xc.c; Rec r = { .code = (u32)CXX_CODE, .flags = F_NONCONTINUABLE, .n = 4, .info = { CXX_MAGIC, arg(c, 0), arg(c, 1) } };
    ctx_in_raise(c, x); ctx_extend(c, &xc); r.addr = x->rip;
    CxxThread *t = cxx();
    if (r.info[2]) { Module *m = module_at(r.info[2]); r.info[3] = m ? m->base : 0; }
    else if (t->top) { r.info[1] = t->top->obj; r.info[2] = t->top->info; r.info[3] = t->top->base; } // throw; trong khối catch
    t->processing++;
    raise_exception(c, &r, x);
}
API(__std_terminate) { u64 fn = api_address("crt", "terminate"); if (fn) guest_call(c, fn, 0, NULL); process_exit(3); }
API(__uncaught_exceptions) { return (u32)cxx()->processing; }
API(__uncaught_exception) { return cxx()->processing > 0; }
API(__processing_throw) { return (u64)&cxx()->processing; }
API(__current_exception) { return (u64)&cxx()->rec; }
API(__current_exception_context) { return (u64)&cxx()->ctx; }
API(__AdjustPointer) { // (con trỏ, PMD {mdisp, pdisp, vdisp}): dời sang lớp cha, kể cả kế thừa ảo
    u64 p = arg(c, 0); const i32 *d = P(const i32, 1); u64 r = p + (i64)d[0];
    if (d[1] >= 0) r += d[1] + (i64)*(i32 *)(*(u64 *)(p + d[1]) + d[2]);
    return r;
}
API(__DestructExceptionObject) { // (EXCEPTION_RECORD, luôn hủy)
    const Rec *r = P(const Rec, 0);
    if (r && r->code == (u32)CXX_CODE && r->n >= 4 && r->info[2]) destroy_object(c, r->info[1], r->info[2], r->info[3]);
    return 0;
}
// Vật ném đang nằm trong khối catch nào: danh sách FRAMEINFO { vật, kế tiếp } do nơi gọi cấp chỗ
typedef struct FrameNote { u64 obj; struct FrameNote *next; } FrameNote;
API(_CreateFrameInfo) { FrameNote *f = P(FrameNote, 0); CxxThread *t = cxx(); f->obj = arg(c, 1); f->next = t->notes; t->notes = f; return (u64)f; }
API(_FindAndUnlinkFrame) { CxxThread *t = cxx(); for (FrameNote **p = (FrameNote **)&t->notes; *p; p = &(*p)->next) if (*p == P(FrameNote, 0)) { *p = (*p)->next; break; } return 0; }
API(_IsExceptionObjectToBeDestroyed) { for (FrameNote *f = cxx()->notes; f; f = f->next) if (f->obj == arg(c, 0)) return 0; return 1; }
API(__CxxDetectRethrow) { const Rec *r = P(const Rec, 0); return r && r->code == (u32)CXX_CODE && r->n >= 4 && r->info[0] >= CXX_MAGIC && r->info[0] <= CXX_MAGIC + 2 && !r->info[2]; } // "throw;" không mang kiểu
static _Atomic u64 winrt_oom;
API(_SetWinRTOutOfMemoryExceptionCallback) { atomic_store(&winrt_oom, arg(c, 0)); return 0; }

#define K(n) { "kernel32", #n, f_##n, NULL }
#define KN(n) { "kernel32", #n, f_##n, NULL }, { "ntdll", #n, f_##n, NULL }
#define N(n) { "ntdll", #n, f_##n, NULL }
#define NA(n, f) { "ntdll", #n, f_##f, NULL }
#define C(n, f) { "vcruntime140", #n, f_##f, NULL }, { "crt", #n, f_##f, NULL }
const Api api_seh[] = {
    KN(RaiseException), KN(RaiseFailFastException), KN(RtlRaiseException), KN(RtlRaiseStatus), KN(RtlCaptureContext), KN(RtlRestoreContext), KN(RtlLookupFunctionEntry), KN(RtlVirtualUnwind),
    KN(RtlUnwind), KN(RtlUnwindEx), KN(RtlPcToFileHeader), KN(RtlCaptureStackBackTrace), { "kernel32", "CaptureStackBackTrace", f_RtlCaptureStackBackTrace, NULL },
    KN(RtlAddFunctionTable), KN(RtlDeleteFunctionTable), KN(RtlInstallFunctionTableCallback), KN(RtlAddGrowableFunctionTable), KN(RtlGrowFunctionTable), KN(RtlDeleteGrowableFunctionTable),
    K(AddVectoredExceptionHandler), K(RemoveVectoredExceptionHandler), K(AddVectoredContinueHandler), K(RemoveVectoredContinueHandler),
    NA(RtlAddVectoredExceptionHandler, AddVectoredExceptionHandler), NA(RtlRemoveVectoredExceptionHandler, RemoveVectoredExceptionHandler),
    NA(RtlAddVectoredContinueHandler, AddVectoredContinueHandler), NA(RtlRemoveVectoredContinueHandler, RemoveVectoredContinueHandler),
    KN(SetUnhandledExceptionFilter), KN(UnhandledExceptionFilter), NA(RtlSetUnhandledExceptionFilter, SetUnhandledExceptionFilter), K(GetThreadContext), K(SetThreadContext), N(NtContinue), NA(ZwContinue, NtContinue),
    K(GetEnabledXStateFeatures), K(InitializeContext), K(InitializeContext2), K(LocateXStateFeature), K(GetXStateFeaturesMask), K(SetXStateFeaturesMask), K(CopyContext),
    N(_local_unwind), C(_local_unwind, _local_unwind),
    KN(__C_specific_handler), C(__C_specific_handler, __C_specific_handler),
    { "crt", "__crtCapturePreviousContext", f_RtlCaptureContext, NULL }, { "crt", "__crtCaptureCurrentContext", f_RtlCaptureContext, NULL },
    C(__CxxFrameHandler, __CxxFrameHandler3), C(__CxxFrameHandler2, __CxxFrameHandler3), C(__CxxFrameHandler3, __CxxFrameHandler3), C(__CxxFrameHandler4, __CxxFrameHandler4), { "vcruntime140_1", "__CxxFrameHandler4", f___CxxFrameHandler4, NULL }, C(__std_terminate, __std_terminate), C(_CxxThrowException, _CxxThrowException),
    C(__uncaught_exceptions, __uncaught_exceptions), C(__uncaught_exception, __uncaught_exception), C(__processing_throw, __processing_throw),
    C(_CreateFrameInfo, _CreateFrameInfo), C(_FindAndUnlinkFrame, _FindAndUnlinkFrame), C(_IsExceptionObjectToBeDestroyed, _IsExceptionObjectToBeDestroyed), C(__CxxDetectRethrow, __CxxDetectRethrow), C(_SetWinRTOutOfMemoryExceptionCallback, _SetWinRTOutOfMemoryExceptionCallback),
    C(__AdjustPointer, __AdjustPointer), C(__DestructExceptionObject, __DestructExceptionObject), C(__current_exception, __current_exception), C(__current_exception_context, __current_exception_context),
    { 0 }
};
