// Ngoại lệ có cấu trúc của mã 32 bit: chuỗi khung bắt đầu ở fs:[0], bộ xử lý vectored, bộ lọc cuối cùng, setjmp.
#include "nt_wow.h"
#include "nt_obj.h"
#include <sys/prctl.h>

typedef struct { u32 code, flags, next, at, n, info[15]; } Rec32;           // EXCEPTION_RECORD
typedef struct { u32 flags, dr[6]; u8 fpu[112]; u32 gs, fs, es, ds, edi, esi, ebx, edx, ecx, eax, ebp, eip, cs, eflags, esp, ss; u8 ext[512]; } Ctx32; // CONTEXT
_Static_assert(sizeof(Ctx32) == 0x2cc && offsetof(Ctx32, eip) == 0xb8, "bố cục CONTEXT của i386");
enum { NONCONTINUABLE = 1, UNWINDING = 2, EXIT_UNWIND = 4, NESTED_CALL = 0x10 };
enum { CONTINUE_EXECUTION, CONTINUE_SEARCH, NESTED_EXCEPTION, COLLIDED_UNWIND };
#define PTR(T, v) ((T *)(u64)(v))
void x87_fxsave(Cpu *c, u64 p);
void x87_fxrstor(Cpu *c, u64 p);

void step_after(u32 eflags);                     // run.c: cờ TF trong CONTEXT: chạy đúng một lệnh rồi báo SINGLE_STEP
u64 crt_se_translator(void) __attribute__((weak)); // nt_crt.c
char *crt_type_name(const char *decorated);      // nt_crt.c: malloc

static _Atomic u32 filter;
typedef struct { u32 fn, id; } Veh32;
static struct { Veh32 h[32]; int n; } vehs[2]; static u32 veh_id; // 0: exception handler, 1: continue handler
static pthread_mutex_t veh_mu = PTHREAD_MUTEX_INITIALIZER;

static void ctx_save(Cpu *c, Ctx32 *x) {
    memset(x, 0, sizeof *x);
    x->flags = 0x1003f; x->gs = x->es = x->ds = x->ss = 0x2b; x->fs = 0x53; x->cs = 0x23;
    x->edi = (u32)c->r[RDI]; x->esi = (u32)c->r[RSI]; x->ebx = (u32)c->r[RBX]; x->edx = (u32)c->r[RDX]; x->ecx = (u32)c->r[RCX]; x->eax = (u32)c->r[RAX];
    x->ebp = (u32)c->r[RBP]; x->esp = (u32)c->r[RSP]; x->eip = (u32)c->rip; x->eflags = cpu_eflags(c);
    _Alignas(16) u8 fx[512]; x87_fxsave(c, (u64)fx); memcpy(x->ext, fx, 512);
    u32 *f = (u32 *)x->fpu; f[0] = 0xffff0000u | c->fcw; f[1] = 0xffff0000u | (c->fsw & 0x47ff) | c->ftop << 11; f[2] = 0xffff0000u;
    for (int k = 0; k < 8; k++) { bool used = c->ftag >> k & 1; f[2] |= used ? 0 : 3u << (2 * k); }
    for (int k = 0; k < 8; k++) memcpy(x->fpu + 28 + 10 * k, fx + 32 + 16 * k, 10);
}
static _Noreturn void ctx_go(Cpu *c, const Ctx32 *x) {
    c->r[RDI] = x->edi; c->r[RSI] = x->esi; c->r[RBX] = x->ebx; c->r[RDX] = x->edx; c->r[RCX] = x->ecx; c->r[RAX] = x->eax; c->r[RBP] = x->ebp; c->r[RSP] = x->esp; c->rip = x->eip;
    cpu_set_eflags(c, x->eflags); step_after(x->eflags);
    if (x->flags & 0x20) { _Alignas(16) u8 fx[512]; memcpy(fx, x->ext, 512); x87_fxrstor(c, (u64)fx); }
    guest_resume(c);
}

// Gọi một hàm khi c->r[RSP] đã được hạ xuống dưới các bản ghi
static u32 call(Cpu *c, u32 fn, int n, const u64 *a) { return (u32)wow_call(c, fn, n, a); }

// Khối hai con trỏ {EXCEPTION_RECORD *, CONTEXT *}, bản ghi và ngữ cảnh đều nằm trên ngăn xếp của chương trình
typedef struct { u32 rec, ctx; Rec32 r; Ctx32 x; } Pack;
static u32 last_chance(Cpu *c, u32 ptrs) { u32 fn = atomic_load(&filter); return fn ? call(c, fn, 1, (u64[]){ ptrs }) : 0; }

static _Noreturn void unhandled(const Pack *p) {
    if (p->r.code==0xc0000096 && getenv("VIGIL_HISTORY")) {
        Module *owner=module_at(p->r.at);
        fprintf(stderr,"[WOW35] owner=%s base=%lx\n",owner?owner->name:"-",owner?(long)owner->base:0L);
        if(owner && p->r.at+5ull<=owner->base+owner->size) {
            u32 k;
            if (wow_is_stub(p->r.at,&k)) {
                extern bool native_label(u32,char*,size_t);
                char label[128];
                fprintf(stderr,"[WOW35] stub=%u name=%s\n",k,native_label(k,label,sizeof label)?label:"-");
            }
        }
        for(unsigned i=0;i<24 && p->x.esp+4ull*i+4<=self->stack_high && p->x.esp>=self->stack_low;i++){
            u32 ret=PTR(u32,p->x.esp)[i];Mod32 *src=wow_module_at(ret);
            if(src)fprintf(stderr,"[WOW35] stack=%u %s+%x\n",i,src->name,ret-src->base);
        }
    }
    Mod32 *m = wow_module_at(p->r.at);
    fflush(NULL);
    if (start_info.captured_stderr && !trace_api) process_exit(p->r.code); // không chen chữ vào ống mà mẹ đang đọc
    fprintf(stderr, "vigil: ngoại lệ %08x không ai xử lý tại eip %#x (%s+%#x)", p->r.code, p->r.at, m ? m->name : "?", m ? p->r.at - m->base : 0);
    if (p->r.code == 0xC0000005 && p->r.n >= 2) fprintf(stderr, ", %s địa chỉ %#x", p->r.info[0] ? "ghi" : "đọc", p->r.info[1]);
    fputc('\n', stderr);
    process_exit(p->r.code);
}
// Trước khi gọi một bộ xử lý, Windows đặt thêm một khung của riêng nó lên đầu chuỗi fs:[0]. CRT nối tĩnh của Visual C++ dựa vào khung này:
// _UnwindNestedFrames móc nó lại vào chuỗi sau RtlUnwind, và _JumpToContinuation gỡ nó ra. Thiếu nó thì chuỗi trỏ vào khung đã chết.
typedef struct { u32 next, handler, frame, unwinding, disp, pad[3]; } Node32;
static bool frame_ok(u32 f) { return f != ~0u && !(f & 3) && f >= self->stack_low && f + 8ull <= self->stack_high; }
static u32 handler_call(Cpu *c, u32 f, u32 rec, u32 ctx, bool unwinding, u32 *disp) {
    static _Atomic u32 stub;
    if (!stub) stub = wow_stub_named("ntdll.dll", "vg_seh_node", 0);
    u64 sp = c->r[RSP]; Node32 *n = PTR(Node32, (sp - sizeof(Node32)) & ~15ull);
    *n = (Node32){ .next = *PTR(u32, c->fs), .handler = stub, .frame = f, .unwinding = unwinding };
    *PTR(u32, c->fs) = (u32)(u64)n; c->r[RSP] = (u64)n;
    u32 r = call(c, PTR(u32, f)[1], 4, (u64[]){ rec, f, ctx, (u32)(u64)&n->disp });
    *PTR(u32, c->fs) = n->next; *disp = n->disp; c->r[RSP] = sp;
    return r;
}
bool wow_s_node(Cpu *c, u32 *a, u64 *out);
bool wow_s_node(Cpu *c, u32 *a, u64 *out) { // (bản ghi, khung, ngữ cảnh, disp): ngoại lệ mới nảy ra trong lúc bộ xử lý của khung n->frame chưa xong
    (void)c; const Node32 *n = PTR(const Node32, a[1]);
    *out = CONTINUE_SEARCH;
    if (!n->unwinding && !(PTR(Rec32, a[0])->flags & (UNWINDING | EXIT_UNWIND))) { *PTR(u32, a[3]) = n->frame; *out = NESTED_EXCEPTION; }
    return true;
}
// Bỏ mọi khung bên trong khung đích, gọi bộ xử lý của chúng để dọn. Xong thì fs:[0] là khung đích
static void unwind_frames(Cpu *c, u32 target, u32 rec, u32 ctx) {
    for (u32 f = *PTR(u32, c->fs), disp; frame_ok(f) && f != target && (!target || f < target); *PTR(u32, c->fs) = f) {
        if (handler_call(c, f, rec, ctx, true, &disp) == COLLIDED_UNWIND && frame_ok(disp) && disp > f) f = disp; // khung đang dọn dở đã được dọn nốt
        f = PTR(u32, f)[0];
    }
}

// Một lượt gọi các bộ xử lý vectored. true: có bộ xử lý đòi chạy tiếp
static bool vectored(Cpu *c, int which, u32 ptrs) {
    Veh32 h[32]; int n;
    if (!vehs[which].n) return false;
    pthread_mutex_lock(&veh_mu); n = vehs[which].n; memcpy(h, vehs[which].h, sizeof h); pthread_mutex_unlock(&veh_mu);
    for (int k = 0; k < n; k++) if (call(c, h[k].fn, 1, (u64[]){ ptrs }) == ~0u) return true;
    return false;
}
static _Noreturn void go_on(Cpu *c, Pack *p) { vectored(c, 1, (u32)(u64)p); ctx_go(c, &p->x); }
static Pack *pack_make(Cpu *c, const Ctx32 *now, u32 code, u32 flags, u32 at, int n, const u32 *info, u32 next) { // đặt trên ngăn xếp của chương trình, hạ esp xuống đó
    u32 sp = (u32)((c->r[RSP] - sizeof(Pack) - 64) & ~15ull);
    if (sp < self->stack_low + 4096) { fprintf(stderr, "vigil: tràn ngăn xếp 32 bit tại eip %#lx\n", (long)c->rip); process_exit(0xC00000FD); }
    Pack *p = PTR(Pack, sp);
    memset(p, 0, offsetof(Pack, x));
    p->rec = (u32)(u64)&p->r; p->ctx = (u32)(u64)&p->x; p->x = *now;
    p->r.code = code; p->r.flags = flags; p->r.next = next; p->r.at = at; p->r.n = (u32)(n > 15 ? 15 : n);
    for (u32 k = 0; k < p->r.n; k++) p->r.info[k] = info[k];
    if (code == 0x80000003) p->x.eip = at;
    c->r[RSP] = sp;
    return p;
}
static _Noreturn void raise_with(Cpu *c, const Ctx32 *now, u32 code, u32 flags, u32 at, int n, const u32 *info, u32 next);
static _Noreturn __attribute__((noinline, noclone)) void raise_more(Cpu *c, const Ctx32 *now, u32 code, u32 why) { raise_with(c, now, code, NONCONTINUABLE, now->eip, 0, NULL, why); } // lỗi nảy ra ngay trong lúc xử lý lỗi
static _Noreturn void raise_with(Cpu *c, const Ctx32 *now, u32 code, u32 flags, u32 at, int n, const u32 *info, u32 next) {
    static _Thread_local int depth; static _Thread_local u32 depth_sp;
    Pack *p = pack_make(c, now, code, flags, at, n, info, next); u32 sp = (u32)(u64)p, disp = 0, nested = 0;
    if (sp < depth_sp && next) { if (++depth > 64) unhandled(p); } else depth = 0;
    depth_sp = sp;
    if (vectored(c, 0, sp)) go_on(c, p);
    u32 walked = 0;
    for (u32 f = *PTR(u32, c->fs); frame_ok(f) && walked++ < 65536; f = PTR(u32, f)[0]) {
        u32 r = handler_call(c, f, p->rec, p->ctx, false, &disp);
        if (nested == f) { nested = 0; p->r.flags &= ~NESTED_CALL; }
        if (r == CONTINUE_EXECUTION) {
            if (p->r.flags & NONCONTINUABLE) raise_more(c, now, 0xC0000025, p->rec);
            go_on(c, p);
        }
        if (r == NESTED_EXCEPTION) { p->r.flags |= NESTED_CALL; if (disp > nested) nested = disp; }
        else if (r != CONTINUE_SEARCH) raise_more(c, now, 0xC0000026, p->rec);
    }
    if (code == 0x406D1388 || code == 0x40010006 || code == 0x4001000A) ctx_go(c, &p->x); // báo cho trình gỡ lỗi mà không ai nhận: bỏ qua
    u32 r = last_chance(c, sp);
    if (r == ~0u) go_on(c, p);
    if (r == 1) process_exit(p->r.code);
    unhandled(p);
}
_Noreturn void wow_raise(Cpu *c, u32 code, u32 flags, u32 at, int n, const u32 *info) {
    Ctx32 now; ctx_save(c, &now);
    u32 own[15] = { 0 };
    if (n) memcpy(own, info, sizeof(u32) * (size_t)(n > 15 ? 15 : n));
    if (code == 0x80000003 && n < 3) n = 3; // bản 32 bit luôn khai ba tham số
    raise_with(c, &now, code, flags, at, n, own, 0);
}
// OutputDebugString: chỉ các bộ xử lý vectored thấy, vì kernelbase tự bắt ngoại lệ này
void wow_first_chance(Cpu *c, u32 code, int n, const u32 *info);
void wow_first_chance(Cpu *c, u32 code, int n, const u32 *info) {
    if (!vehs[0].n) return;
    Ctx32 now; u64 sp = c->r[RSP]; ctx_save(c, &now);
    vectored(c, 0, (u32)(u64)pack_make(c, &now, code, 0, now.eip, n, info, 0));
    c->r[RSP] = sp;
}

// GetThreadContext, SetThreadContext: engine giữ khối CONTEXT của x64, chép qua lại những thanh ghi có ở cả hai
static const struct { u16 o32, o64; } regs[] = { { offsetof(Ctx32, eax), 0x78 }, { offsetof(Ctx32, ecx), 0x80 }, { offsetof(Ctx32, edx), 0x88 }, { offsetof(Ctx32, ebx), 0x90 }, { offsetof(Ctx32, esp), 0x98 }, { offsetof(Ctx32, ebp), 0xa0 }, { offsetof(Ctx32, esi), 0xa8 }, { offsetof(Ctx32, edi), 0xb0 }, { offsetof(Ctx32, eip), 0xf8 } };
extern u64 *thread_debug_regs(Obj *o); // nt_thread.c
bool wow_r_GetThreadContext(Cpu *c, u32 *a, u64 *out);
bool wow_r_GetThreadContext(Cpu *c, u32 *a, u64 *out) {
    _Alignas(16) u8 x[1232] = { 0 }; Ctx32 *o = PTR(Ctx32, a[1]); u32 fl = 0x10000b;
    if (!(o->flags & 0x1003f)) { set_err(c, 87); *out = 0; return true; }
    memcpy(x + 0x30, &fl, 4); *out = wow_engine_at(c, api_address("kernel32", "GetThreadContext"), 2, (u64[]){ wow_ptr64(a[0]), (u64)x });
    if (!(u32)*out) { if (get_err(c) == 31) set_err(c, 5); return true; } // luồng đã xong: bản 32 bit báo khác
    if (o->flags & 3) for (size_t k = 0; k < sizeof regs / sizeof *regs; k++) memcpy((u8 *)o + regs[k].o32, x + regs[k].o64, 4);
    if (o->flags & 1) memcpy(&o->eflags, x + 0x44, 4);
    if (o->flags & 5) { o->gs = o->es = o->ds = o->ss = 0x2b; o->fs = 0x53; o->cs = 0x23; }
    if (o->flags & 8) memset(o->fpu, 0, sizeof o->fpu), o->fpu[0] = 0x7f, o->fpu[1] = 2, memset(o->fpu + 8, 0xff, 4);
    if (o->flags & 0x20) memcpy(o->ext, x + 0x100, 512);
    if (o->flags & 0x10) { Obj *t = handle_get(wow_ptr64(a[0]), OBJ_THREAD); for (int k = 0; k < 6; k++) o->dr[k] = t ? (u32)thread_debug_regs(t)[k] : 0; obj_put(t); }
    return true;
}
bool wow_r_SetThreadContext(Cpu *c, u32 *a, u64 *out);
bool wow_r_SetThreadContext(Cpu *c, u32 *a, u64 *out) {
    _Alignas(16) u8 x[1232] = { 0 }; const Ctx32 *o = PTR(Ctx32, a[1]); u32 fl = 0x100003; u64 h = wow_ptr64(a[0]);
    memcpy(x + 0x30, &fl, 4);
    if (!(u32)wow_engine_at(c, api_address("kernel32", "GetThreadContext"), 2, (u64[]){ h, (u64)x })) { *out = 0; return true; }
    if (o->flags & 0x10) { Obj *t = handle_get(h, OBJ_THREAD); for (int k = 0; t && k < 6; k++) thread_debug_regs(t)[k] = o->dr[k]; obj_put(t); }
    if (!(o->flags & 3)) { *out = 1; return true; } // không đổi thanh ghi thường: đừng áp lại trạng thái vừa đọc
    for (size_t k = 0; k < sizeof regs / sizeof *regs; k++) { bool ctl = regs[k].o32 == offsetof(Ctx32, esp) || regs[k].o32 == offsetof(Ctx32, ebp) || regs[k].o32 == offsetof(Ctx32, eip); if (o->flags & (ctl ? 1 : 2)) { u64 v = *(const u32 *)(const void *)((const u8 *)o + regs[k].o32); memcpy(x + regs[k].o64, &v, 8); } }
    if (o->flags & 1) memcpy(x + 0x44, &o->eflags, 4);
    *out = wow_engine_at(c, api_address("kernel32", "SetThreadContext"), 2, (u64[]){ h, (u64)x });
    return true;
}
bool wow_r_RtlCaptureContext(Cpu *c, u32 *a, u64 *out);
bool wow_r_RtlCaptureContext(Cpu *c, u32 *a, u64 *out) { Ctx32 *o = PTR(Ctx32, a[0]); ctx_save(c, o); o->eip = a[-1]; o->esp = (u32)(u64)(a + 1); *out = 0; return true; }

#define S(n) bool wow_s_##n(__attribute__((unused)) Cpu *c, __attribute__((unused)) u32 *a, __attribute__((unused)) u64 *out)
#define X(n) S(n);
X(uncaught_old) X(processing) X(current_ctx) X(adjust_ptr) X(destruct) X(tail) X(RtlRaiseException) X(RtlRaiseStatus) X(NtRaise) X(NtContinue) X(BackTrace) X(AddVch) X(RemoveVch) X(setjmp3) X(local_unwind2) X(local_unwind4) X(global_unwind2) X(longjmp_unwind) X(longjmp_unwind4) X(cast) X(typeid) X(castvoid) X(ti_name) X(ti_compare) X(ti_hash) X(exc_dtor) X(exc_what)
X(RaiseException) X(SetFilter) X(CallFilter) X(RtlUnwind) X(AddVeh) X(RemoveVeh) X(setjmp) X(longjmp) X(handler3) X(handler4) X(cxx3) X(cxxthrow) X(current) X(uncaught) X(excopy) X(exfree)
#undef X
#define RET(v) do { *out = (u64)(v); return true; } while (0)

// Ngoại lệ mang địa chỉ nằm trong RaiseException của kernelbase, và ngữ cảnh là khung ebp của nó. Đi tiếp từ đó là "leave; ret 16"
static _Noreturn void raise_from_api(Cpu *c, const u32 *a, u32 code, u32 flags, int n, const u32 *info) {
    static _Atomic u32 tail;
    if (!tail) { u32 at = wow_stub_named("kernelbase.dll", "vg_raise_tail", 0); memcpy(PTR(u8, at), "\xc9\xc2\x10\x00\xcc\xcc\xcc\xcc", 8); tail = at; }
    u32 bp = (u32)(u64)(a - 2); Ctx32 now;
    *PTR(u32, bp) = (u32)c->r[RBP];
    c->r[RBP] = bp; c->r[RSP] = bp - 0x60; c->rip = tail;
    ctx_save(c, &now);
    raise_with(c, &now, code, flags, tail, n, info, 0);
}
S(tail) { (void)a; RET(0); } // chỉ để có một chỗ trong vùng cửa API
S(RaiseException) {
    u32 info[15] = { 0 }, n = a[3] ? a[2] > 15 ? 15 : a[2] : 0;
    for (u32 k = 0; k < n; k++) info[k] = PTR(u32, a[3])[k];
    if (a[0] == 0x406D1388 && n >= 3 && info[1] && (info[2] == ~0u || info[2] == self->id)) { char t[16]; snprintf(t, sizeof t, "%s", PTR(char, info[1])); prctl(PR_SET_NAME, t); }
    raise_from_api(c, a, a[0] & ~0x10000000u, a[1] & 1, (int)n, info);
}
static _Noreturn void raise_record(Cpu *c, const Rec32 *r, u32 ret, u64 esp) {
    Ctx32 now; Rec32 own = *r;
    c->rip = ret; c->r[RSP] = esp; ctx_save(c, &now);
    raise_with(c, &now, own.code, own.flags, own.at ? own.at : ret, (int)(own.n > 15 ? 15 : own.n), own.info, own.next);
}
S(RtlRaiseException) { Rec32 r = *PTR(Rec32, a[0]); r.at = a[-1]; PTR(Rec32, a[0])->at = a[-1]; raise_record(c, &r, a[-1], (u64)(a + 1)); }
S(RtlRaiseStatus) { raise_record(c, &(Rec32){ .code = a[0], .flags = NONCONTINUABLE, .at = a[-1] }, a[-1], (u64)(a + 1)); }
S(NtRaise) { // (bản ghi, ngữ cảnh, lượt đầu)
    Rec32 r = *PTR(Rec32, a[0]); Ctx32 x = *PTR(Ctx32, a[1]);
    c->r[RSP] = (u64)a;
    if (!a[2]) { u64 sp = c->r[RSP]; unhandled(pack_make(c, &x, r.code, r.flags, r.at, (int)r.n, r.info, r.next)); c->r[RSP] = sp; }
    c->r[RBP] = x.ebp; if (frame_ok(x.esp & ~3u) && x.esp < c->r[RSP]) c->r[RSP] = x.esp;
    raise_with(c, &x, r.code, r.flags, r.at, (int)(r.n > 15 ? 15 : r.n), r.info, r.next);
}
S(NtContinue) { // cả RtlRestoreContext: chỉ nhận phần mà ContextFlags khai
    const Ctx32 *x = PTR(const Ctx32, a[0]); Ctx32 now;
    c->rip = a[-1]; ctx_save(c, &now);
    if (x->flags & 1) { now.ebp = x->ebp; now.eip = x->eip; now.esp = x->esp; now.eflags = x->eflags; } else now.esp = (u32)(u64)(a + 2);
    if (x->flags & 2) { now.edi = x->edi; now.esi = x->esi; now.ebx = x->ebx; now.edx = x->edx; now.ecx = x->ecx; now.eax = x->eax; }
    now.flags = x->flags & ~0x20u;
    if ((x->flags & 0x20) == 0x20) { now.flags |= 0x20; memcpy(now.ext, x->ext, sizeof now.ext); }
    ctx_go(c, &now);
}
S(BackTrace) { // (bỏ qua, số khung, mảng, *mã băm): đi theo chuỗi ebp
    u32 skip = a[0], n = a[1], got = 0, hash = 0, bp = (u32)c->r[RBP], ip = a[-1]; u32 *to = PTR(u32, a[2]);
    while (wow_module_at(ip)) {
        if (skip) skip--; else { if (got == n) break; to[got++] = ip; hash += ip; }
        if (!frame_ok(bp)) break;
        u32 up = PTR(u32, bp)[0]; ip = PTR(u32, bp)[1];
        if (up <= bp) break;
        bp = up;
    }
    if (a[3]) *PTR(u32, a[3]) = hash;
    RET(got);
}
S(SetFilter) { RET(atomic_exchange(&filter, a[0])); }
S(CallFilter) { RET(last_chance(c, a[0])); }
S(RtlUnwind) { // (khung đích, địa chỉ tới, bản ghi, giá trị trả về): bỏ mọi khung bên trong khung đích rồi trả về cho người gọi
    u32 target = a[0], ret = a[3], sp = (u32)((u64)a - 4), rec = a[2], low = (u32)((sp - sizeof(Rec32) - sizeof(Ctx32) - 64) & ~15ull);
    Rec32 *r = PTR(Rec32, rec); Ctx32 *x = PTR(Ctx32, low + 16);
    ctx_save(c, x); x->eip = a[-1]; x->esp = (u32)(u64)(a + 4); x->eax = ret;
    if (!r) { r = PTR(Rec32, low + 16 + sizeof(Ctx32)); memset(r, 0, sizeof *r); r->code = 0xC0000027; r->at = a[-1]; }
    r->flags |= UNWINDING | (target ? 0 : EXIT_UNWIND);
    u32 save[4] = { (u32)c->r[RBX], (u32)c->r[RSI], (u32)c->r[RDI], (u32)c->r[RBP] };
    c->r[RSP] = low;
    unwind_frames(c, target, (u32)(u64)r, (u32)(u64)x);
    c->r[RBX] = save[0]; c->r[RSI] = save[1]; c->r[RDI] = save[2]; c->r[RBP] = save[3]; c->r[RSP] = sp;
    RET(ret);
}
static u32 veh_add(int w, u32 front, u32 fn) {
    pthread_mutex_lock(&veh_mu);
    u32 id = 0; int n = vehs[w].n;
    if (n < 32) {
        Veh32 *h = vehs[w].h; int at = front ? 0 : n;
        memmove(&h[at + 1], &h[at], (size_t)(n - at) * sizeof *h);
        h[at] = (Veh32){ fn, id = 0x100 + ++veh_id * 16 }; vehs[w].n++;
    }
    pthread_mutex_unlock(&veh_mu);
    return id;
}
static bool veh_remove(int w, u32 id) {
    bool ok = false;
    pthread_mutex_lock(&veh_mu);
    Veh32 *h = vehs[w].h;
    for (int k = 0; k < vehs[w].n; k++) if (h[k].id == id) { memmove(&h[k], &h[k + 1], (size_t)(vehs[w].n - k - 1) * sizeof *h); vehs[w].n--; ok = true; break; }
    pthread_mutex_unlock(&veh_mu);
    return ok;
}
S(AddVeh) { RET(veh_add(0, a[0], a[1])); }
S(RemoveVeh) { RET(veh_remove(0, a[0])); }
S(AddVch) { RET(veh_add(1, a[0], a[1])); }
S(RemoveVch) { RET(veh_remove(1, a[0])); }
// jmp_buf của msvcrt 32 bit: ebp ebx edi esi esp eip, khung ngoại lệ, mức try, rồi (chỉ _setjmp3) dấu 'VC20', hàm dọn và dữ liệu của nó
enum { VC20 = 0x56433230 };
static void setjmp_base(Cpu *c, u32 *a) {
    u32 *b = PTR(u32, a[0]), f = *PTR(u32, c->fs);
    b[0] = (u32)c->r[RBP]; b[1] = (u32)c->r[RBX]; b[2] = (u32)c->r[RDI]; b[3] = (u32)c->r[RSI]; b[4] = (u32)(u64)a; b[5] = a[-1]; b[6] = f; b[7] = ~0u;
}
S(setjmp) { setjmp_base(c, a); PTR(u32, a[0])[8] = 0; RET(0); }
S(setjmp3) { // (vùng đệm, số tham số thêm, hàm dọn, mức try, dữ liệu...)
    setjmp_base(c, a);
    u32 *b = PTR(u32, a[0]), n = a[1];
    b[8] = VC20; b[9] = 0;
    if (frame_ok(b[6])) {
        if (n) b[9] = a[2];
        if (n > 1) b[7] = a[3]; else if (b[6] + 16ull <= self->stack_high) b[7] = PTR(u32, b[6])[3];
        for (u32 k = 2; k < n && k < 8; k++) b[8 + k] = a[2 + k];
    }
    RET(0);
}
static void scopes_unwind(Cpu *c, u32 f, i32 stop, u32 table, u32 ebp);
S(longjmp) { // chạy các khối __finally và hàm hủy ở giữa rồi mới nhảy
    u32 *b = PTR(u32, a[0]), v = a[1] ? a[1] : 1; u32 b0[10]; memcpy(b0, b, sizeof b0);
    u32 low = (u32)(((u64)a - sizeof(Rec32) - sizeof(Ctx32) - 64) & ~15ull), at = a[-1];
    Rec32 *r = PTR(Rec32, low + 16 + sizeof(Ctx32)); Ctx32 *x = PTR(Ctx32, low + 16);
    if (*PTR(u32, c->fs) != b0[6] && frame_ok(b0[6])) {
        ctx_save(c, x); memset(r, 0, sizeof *r); r->code = 0xC0000027; r->flags = UNWINDING; r->at = at;
        c->r[RSP] = low; unwind_frames(c, b0[6], (u32)(u64)r, (u32)(u64)x);
    }
    if (frame_ok(b0[6]) && b0[8] == VC20 && b0[9]) { c->r[RSP] = low; c->r[RBP] = b0[0]; call(c, b0[9], 1, (u64[]){ a[0] }); }
    *PTR(u32, c->fs) = b0[6];
    c->r[RBP] = b0[0]; c->r[RBX] = b0[1]; c->r[RDI] = b0[2]; c->r[RSI] = b0[3]; c->r[RSP] = b0[4]; c->rip = b0[5]; c->r[RAX] = v;
    atomic_store(&c->in_api, 0);
    guest_resume(c);
}
// __try/__except của VC++ 6: khung {trước, bộ xử lý, bảng phạm vi, mức, ebp}; mỗi dòng của bảng là {mức ngoài, bộ lọc, khối xử lý}
static u32 with_ebp(Cpu *c, u32 fn, u32 ebp) { u64 old = c->r[RBP]; c->r[RBP] = ebp; u32 r = call(c, fn, 0, NULL); c->r[RBP] = old; return r; }
static _Noreturn void bad_eh(void) {
    fprintf(stderr, "vigil: bảng ngoại lệ x86 không hợp lệ\n");
    process_exit(0xc0000026);
}
static struct Std32 *std32; static size_t std32_size(void); // bảng mô tả hai lớp ngoại lệ mà engine tự ném
static void *metadata(u32 at, size_t size) {
    Mod32 *m = wow_module_at(at);
    if (!m && std32 && at - (u32)(u64)std32 < std32_size()) return PTR(void, at);
    if (!m || size > m->size - (at - m->base)) bad_eh();
    return PTR(void, at);
}
static u32 *scope_row(u32 table, u32 k) {
    if (k >= 65536 || table > UINT32_MAX - 12*k) bad_eh();
    u32 *row = metadata(table + 12*k, 12);
    if ((i32)row[0] >= (i32)k || (i32)row[0] < -2) bad_eh();
    if (row[1]) metadata(row[1],1);
    metadata(row[2],1);
    return row;
}
static void unwind_to(Cpu *c, u32 *a) { // từ trong một bộ xử lý: bỏ các khung bên trong khung của nó
    Rec32 *r = PTR(Rec32, a[0]);
    u32 flags = r->flags;
    r->flags |= UNWINDING;
    unwind_frames(c, a[1], a[0], a[2]);
    if (*PTR(u32, c->fs) != a[1]) bad_eh();
    r->flags = flags;
}
static void scopes_unwind(Cpu *c, u32 f, i32 stop, u32 table, u32 ebp) { // chạy __finally từ mức hiện tại ra tới mức stop
    u32 *fr = PTR(u32, f);
    while ((i32)fr[3] >= 0 && (i32)fr[3] != stop) { u32 *w = scope_row(table, fr[3]); fr[3] = w[0]; if (!w[1]) with_ebp(c, w[2], ebp); }
}
S(local_unwind2) { scopes_unwind(c, a[0], (i32)a[1], PTR(u32, a[0])[2], a[0] + 16); RET(0); }
S(local_unwind4) { scopes_unwind(c, a[1], (i32)a[2], (PTR(u32, a[1])[2] ^ *PTR(u32, a[0])) + 16, a[1] + 16); RET(0); }
S(global_unwind2) { u64 out0; u32 v[5] = { a[-1], a[0], 0, 0, 0 }; u64 sp = c->r[RSP]; u32 *low = PTR(u32, (sp - 64) & ~15ull); memcpy(low, v, sizeof v); c->r[RSP] = (u64)low; wow_s_RtlUnwind(c, low + 1, &out0); c->r[RSP] = sp; RET(0); }
S(longjmp_unwind) { u32 *b = PTR(u32, a[0]); if ((i32)b[7] >= 0) scopes_unwind(c, b[6], (i32)b[7], PTR(u32, b[6])[2], b[0]); RET(0); }
S(longjmp_unwind4) { u32 *b = PTR(u32, a[0]); scopes_unwind(c, b[6], (i32)b[7], (PTR(u32, b[6])[2] ^ *PTR(u32, b[10])) + 16, b[0]); RET(0); }
static bool scoped(Cpu *c, u32 *a, u64 *out, u32 table) {
    Rec32 *r = PTR(Rec32, a[0]); u32 f = a[1], *fr = PTR(u32, f), ebp = f + 16;
    if (!frame_ok(f) || f < self->stack_low + 8 || f + 20ull > self->stack_high) bad_eh();
    #define ROW(k) scope_row(table, (u32)(k))
    if (r->flags & (UNWINDING | EXIT_UNWIND)) {
        scopes_unwind(c, f, -1, table, ebp);
        RET(1);
    }
    u32 sp = (u32)c->r[RSP] - 64; PTR(u32, sp)[0] = a[0]; PTR(u32, sp)[1] = a[2]; fr[-1] = sp; // GetExceptionInformation đọc ở ebp - 20
    c->r[RSP] = sp;
    for (i32 k = (i32)fr[3]; k >= 0; ) {
        u32 *w = ROW(k);
        if (w[1]) {
            i32 v = (i32)with_ebp(c, w[1], ebp);
            if (v < 0) { c->r[RSP] = sp + 64; RET(0); }
            if (v > 0) {
                // Bỏ các khung bên trong, chạy __finally ở các mức sâu hơn, rồi nhảy vào khối __except
                unwind_to(c, a);
                scopes_unwind(c, f, k, table, ebp);
                fr[3] = w[0];
                if (fr[-2] < self->stack_low || fr[-2] > f) bad_eh();
                c->r[RBP] = ebp; c->r[RSP] = fr[-2]; c->rip = w[2];
                atomic_store(&c->in_api, 0);
                guest_resume(c);
            }
        }
        k = (i32)w[0];
    }
    c->r[RSP] = sp + 64;
    RET(1);
    #undef ROW
}
S(handler3) {
    if (!frame_ok(a[1]) || a[1]+20ull > self->stack_high) bad_eh();
    return scoped(c,a,out,PTR(u32,a[1])[2]);
}
// VC++ 8 trở đi: con trỏ bảng bị XOR với cookie, và bảng có 16 byte đầu nói chỗ để cookie. (cookie *, hàm kiểm, bản ghi, khung, ngữ cảnh, disp)
S(handler4) {
    u32 f = a[3];
    if (!frame_ok(f) || f+20ull > self->stack_high) bad_eh();
    u32 cookie = *(u32 *)metadata(a[0],4), table = PTR(u32,f)[2] ^ cookie;
    i32 *offset = metadata(table,16);
    for (int i = 0; i <= 2; i += 2) {
        if (!i && offset[i] == -2) continue;
        i64 at = (i64)f + 16 + offset[i];
        if (at < (i64)self->stack_low || at+4 > (i64)self->stack_high) bad_eh();
        u32 value;
        memcpy(&value,PTR(void,at),4);
        value ^= f + 16 + (u32)offset[i+1];
        if (value != cookie) {
            if (a[1]) { c->r[RCX] = value; call(c,a[1],0,NULL); }
            process_exit(0xc0000409);
        }
    }
    return scoped(c,a+2,out,table+16);
}

// FuncInfo x86 dùng địa chỉ tuyệt đối. Hàm chuyển tiếp đặt con trỏ vào EAX.
// https://www.openrce.org/articles/full_view/21
typedef struct { u32 magic, count, unwind, tries, blocks, ips, ip_map, spec, flags; } Info32; // flags chỉ có từ 0x19930522
typedef struct { i32 lo, hi, last; u32 count, handlers; } Try32;
typedef struct { u32 flags, type; i32 offset; u32 fn; } Handler32;
typedef struct { u32 flags, type; i32 member, vbptr, vbslot, size; u32 copy; } Type32;
typedef struct { u32 rec, frame, saved_sp, previous; i32 lo; } Active32; // lo: trạng thái đầu của khối try mà khối catch này thuộc về
enum { CURRENT32 = WOW_ERRNO + 8, PROCESSING32 = CURRENT32 + 4 };
#define CURRENT (*PTR(u32, c->fs + CURRENT32))
#define PROCESSING (*PTR(u32, c->fs + PROCESSING32))
#define CPP32 0xe06d7363u
static _Thread_local u32 active32;

S(current) { RET(c->fs + CURRENT32); }
S(uncaught) { RET(PROCESSING); }
S(uncaught_old) { RET(PROCESSING != 0); }
S(processing) { RET(c->fs + PROCESSING32); }
S(current_ctx) { *PTR(u32, c->fs + PROCESSING32 + 4) = 0; RET(c->fs + PROCESSING32 + 4); }
S(adjust_ptr) { // (con trỏ, PMD { mdisp, pdisp, vdisp })
    const i32 *d = PTR(const i32, a[1]); u32 r = a[0] + (u32)d[0];
    if (d[1] >= 0) r += (u32)d[1] + *PTR(u32, *PTR(u32, a[0] + (u32)d[1]) + (u32)d[2]);
    RET(r);
}
S(destruct) { // (bản ghi ngoại lệ, luôn hủy)
    const Rec32 *r = PTR(const Rec32, a[0]);
    if (r && r->code == CPP32 && r->n >= 3 && r->info[2]) {
        u32 fn = ((u32 *)metadata(r->info[2],16))[1];
        if (fn) { c->r[RCX] = r->info[1]; call(c,fn,0,NULL); }
    }
    RET(0);
}
S(excopy) {
    u32 *src = PTR(u32,a[0]), *dst = PTR(u32,a[1]);
    dst[0] = src[0]; dst[1] = 0;
    if (src[0] && (src[1] & 255)) {
        dst[0] = (u32)(u64)wow_low_str(PTR(char,src[0]));
        dst[1] = !!dst[0];
    }
    RET(0);
}
S(exfree) {
    u32 *p = PTR(u32,a[0]);
    if (p[1] & 255) wow_free(PTR(void,p[0]));
    p[0] = p[1] = 0;
    RET(0);
}
S(cxxthrow) {
    u32 info[] = { 0x19930520, a[0], a[1] };
    if (!a[1]) {
        if (!CURRENT) bad_eh();
        memcpy(info, PTR(Rec32,CURRENT)->info, sizeof info);
    }
    ++PROCESSING;
    raise_from_api(c, a, CPP32, NONCONTINUABLE, 3, info);
}
static const char *type_name(u32 at) {
    const char *name = (const char *)metadata(at, 9) + 8;
    Mod32 *m = wow_module_at(at);
    if (!m) return name;
    size_t left = m->size - (at - m->base) - 8;
    if (!memchr(name, 0, left < 4096 ? left : 4096)) bad_eh();
    return name;
}
static Type32 *match_type(u32 *ti, Handler32 *h) {
    if (!(h->flags & 8) && (ti[0] & 3 & ~h->flags)) return NULL;
    u32 *types = metadata(ti[3],4);
    if (*types > 4096) bad_eh();
    metadata(ti[3],4ull * (1 + *types));
    for (u32 k = 1; k <= *types; ++k) {
        Type32 *t = metadata(types[k],sizeof *t);
        if ((t->flags & 2) && !(h->flags & 8)) continue;
        if (t->type == h->type || !strcmp(type_name(t->type),type_name(h->type))) return t;
    }
    return NULL;
}
static u32 adjusted(u32 obj, Type32 *t) {
    if (!obj) return 0;
    if (t->vbptr >= 0) {
        i64 off = (i64)*PTR(u32,obj + t->vbptr) + t->vbslot;
        if (off < 0 || off > UINT32_MAX) bad_eh();
        obj += t->vbptr + *(i32 *)metadata((u32)off,4);
    }
    return obj + t->member;
}
static void bind_catch(Cpu *c, u32 bp, Handler32 *h, Type32 *t, u32 obj) {
    if (!h->offset || !t) return;
    i64 dst = (i64)bp + h->offset;
    int size = h->flags & 8 ? 4 : t->size;
    if (size <= 0 || dst < (i64)self->stack_low || dst + size > (i64)self->stack_high) bad_eh();
    u32 src = t->flags & 1 ? obj : adjusted(obj,t);
    if (h->flags & 8) *PTR(u32,dst) = src;
    else if (t->copy && !(t->flags & 1)) {
        metadata(t->copy,1);
        c->r[RCX] = (u32)dst;
        call(c,t->copy,t->flags & 4 ? 2 : 1,(u64[]){src,1});
    } else {
        memmove(PTR(void,dst),PTR(void,src),(size_t)size);
        if ((t->flags & 1) && size == 4) *PTR(u32,dst) = adjusted(*PTR(u32,dst),t);
    }
}
static void local_unwind(Cpu *c, Info32 *fi, u32 f, i32 stop) {
    i32 *state = PTR(i32,f+8);
    i32 *map = metadata(fi->unwind,8ull * fi->count);
    while (*state > stop) {
        if ((u32)*state >= fi->count) bad_eh();
        i32 *row = map + 2 * *state;
        if (row[0] >= *state || row[0] < -1) bad_eh();
        *state = row[0];
        if (row[1]) { metadata((u32)row[1],1); with_ebp(c,(u32)row[1],f+12); }
    }
}
static void finish_catch(Cpu *c, u32 keep) {
    Active32 old = *PTR(Active32,active32);
    Rec32 *r = PTR(Rec32,old.rec);
    active32 = old.previous;
    CURRENT = active32 ? PTR(Active32,active32)->rec : 0;
    *PTR(u32,old.frame-4) = old.saved_sp;
    if (r->code == CPP32 && r->info[1] != keep && r->info[2]) {
        u32 fn = ((u32 *)metadata(r->info[2],16))[1];
        if (fn) { metadata(fn,1); c->r[RCX] = r->info[1]; call(c,fn,0,NULL); }
    }
}
S(cxx3) {
    u32 f = a[1];
    if (!frame_ok(f) || f < self->stack_low+4 || f+12ull > self->stack_high) bad_eh();
    Info32 *fi = metadata((u32)c->r[RAX],offsetof(Info32,ips));
    if ((fi->magic & 0x1fffffff) - 0x19930520u > 2 || fi->count > 65536 || fi->tries > 4096) bad_eh();
    Rec32 *r = PTR(Rec32,a[0]);
    i32 state = *PTR(i32,f+8);
    if (state < -1 || (state >= 0 && (u32)state >= fi->count)) bad_eh();
    bool cpp = r->code == CPP32 && r->n >= 3 && r->info[2];
    if (r->flags & (UNWINDING | EXIT_UNWIND)) {
        if (state >= 0) local_unwind(c,fi,f,-1);
        while (active32 && PTR(Active32,active32)->frame == f) finish_catch(c,cpp ? r->info[1] : 0);
        RET(1);
    }
    u32 eh = (fi->magic & 0x1fffffff) >= 0x19930522 ? ((Info32 *)metadata((u32)c->r[RAX],sizeof *fi))->flags : 0;
    if (!cpp && eh & 1) RET(1);                     // dịch với /EHs: không bắt lỗi phần cứng
    if (state < 0 || !fi->tries) goto missed;
    u32 *ti = cpp ? metadata(r->info[2],16) : NULL;
    Try32 *blocks = metadata(fi->blocks,sizeof *blocks * fi->tries);
    u32 translate = !cpp && crt_se_translator ? (u32)crt_se_translator() : 0;
    for (u32 i = 0; translate && i < fi->tries; ++i) if (state >= blocks[i].lo && state <= blocks[i].hi) { // hàm này thường ném một ngoại lệ C++ thay chỗ
        c->r[RSP] -= 16; u32 *ptrs = PTR(u32,c->r[RSP]); ptrs[0] = a[0]; ptrs[1] = a[2];
        call(c,translate,2,(u64[]){r->code,(u32)(u64)ptrs}); c->r[RSP] += 16;
        break;
    }
    for (u32 i = 0; i < fi->tries; ++i) {
        Try32 b = blocks[i];
        if (state < b.lo || state > b.hi) continue;
        if (b.lo < 0 || b.hi >= (i32)fi->count || b.count > 4096) bad_eh();
        Handler32 *handlers = metadata(b.handlers,sizeof *handlers * b.count);
        for (u32 j = 0; j < b.count; ++j) {
            Handler32 h = handlers[j];
            Type32 *t = NULL;
            if (h.type && *type_name(h.type)) {
                if (!ti || !(t = match_type(ti,&h))) continue;
            } else if (!cpp && (h.flags & 0x40)) continue;
            metadata(h.fn,1);
            bind_catch(c,f+12,&h,t,r->info[1]);
            unwind_to(c,a);
            local_unwind(c,fi,f,b.lo);
            while (active32 && PTR(Active32,active32)->frame == f && PTR(Active32,active32)->lo >= b.lo && PTR(Active32,active32)->lo <= b.hi) // thoát khỏi khối catch nằm trong khối try này
                finish_catch(c,cpp ? r->info[1] : 0);
            u32 saved = *PTR(u32,f-4);
            if (saved < self->stack_low || saved > f) bad_eh();
            *PTR(i32,f+8) = b.hi+1;
            if (cpp && PROCESSING) --PROCESSING;
            c->r[RSP] -= 32;
            *PTR(Active32,c->r[RSP]) = (Active32){a[0],f,saved,active32,b.lo};
            active32 = (u32)c->r[RSP]; CURRENT = a[0];
            u32 pc = with_ebp(c,h.fn,f+12);
            finish_catch(c,0);
            metadata(pc,1);
            c->r[RBP] = f+12; c->r[RSP] = saved; c->rip = pc;
            atomic_store(&c->in_api,0);
            guest_resume(c);
        }
    }
missed:
    if (cpp && eh & 4) { // hàm noexcept
        call(c,wow_stub_named("crt","terminate",api_address("crt","terminate")),0,NULL);
        process_exit(3);
    }
    RET(1);
}

// ---- RTTI của x86: mọi con trỏ là địa chỉ tuyệt đối ----
typedef struct { u32 sig, offset, cd, type, tree; } Col32;
typedef struct { u32 sig, attr, n, list; } Tree32;
typedef struct { u32 type, inner; i32 mdisp, pdisp, vdisp; u32 attr; } Base32;
typedef struct { u32 vt, what; i32 dofree; } Exc32;
static const Col32 *col_of(u32 obj) { return metadata(PTR(u32, *PTR(u32, obj))[-1], sizeof(Col32)); }
static u32 whole_object(u32 obj, const Col32 *k) { return obj - k->offset - (k->cd ? *PTR(u32, obj - k->cd) : 0); }
static bool same_type(u32 x, u32 y) { return x == y || !strcmp(type_name(x), type_name(y)); }
static u32 base_at(u32 whole, const Base32 *b) { u32 p = whole + (u32)b->mdisp; if (b->pdisp >= 0) p += (u32)b->pdisp + *PTR(u32, *PTR(u32, whole + (u32)b->pdisp) + (u32)b->vdisp); return p; }

// std::bad_cast, std::bad_typeid ném từ C: bảng mô tả nằm trong vùng nhớ thấp của engine
struct Std32 { struct { u32 vt, name; char raw[24]; } t[2]; u32 info[4], list[3]; Type32 k[2]; u32 vt[3]; Exc32 obj; char text[48]; };
static size_t std32_size(void) { return 2 * sizeof(struct Std32); }
static _Noreturn void throw_std(Cpu *c, const u32 *a, bool cast, const char *text) {
    pthread_mutex_lock(&veh_mu);
    if (!std32) {
        struct Std32 *b = wow_calloc(2, sizeof *b);
        if (!b) bad_eh();
        for (int i = 0; i < 2; i++) {
            struct Std32 *s = b + i;
            snprintf(s->t[0].raw, 24, ".?AV%s@std@@", i ? "bad_cast" : "bad_typeid"); snprintf(s->t[1].raw, 24, ".?AVexception@std@@");
            for (int k = 0; k < 2; k++) { s->k[k] = (Type32){ 0, (u32)(u64)&s->t[k], 0, -1, 0, sizeof(Exc32), 0 }; s->list[1 + k] = (u32)(u64)&s->k[k]; }
            s->list[0] = 2; s->info[3] = (u32)(u64)s->list;
            s->vt[1] = wow_stub_named("ntdll.dll", "vg_exc_dtor", 0); s->vt[2] = wow_stub_named("ntdll.dll", "vg_exc_what", 0);
        }
        std32 = b;
    }
    pthread_mutex_unlock(&veh_mu);
    struct Std32 *s = std32 + cast;
    snprintf(s->text, sizeof s->text, "%s", text);
    s->obj = (Exc32){ (u32)(u64)&s->vt[1], (u32)(u64)s->text, 0 };
    ++PROCESSING;
    raise_from_api(c, a, CPP32, NONCONTINUABLE, 3, (u32[]){ 0x19930520, (u32)(u64)&s->obj, (u32)(u64)s->info });
}
S(exc_dtor) { RET((u32)c->r[RCX]); }
S(exc_what) { u32 w = PTR(Exc32, (u32)c->r[RCX])->what; RET(w); }
S(castvoid) { RET(a[0] ? whole_object(a[0], col_of(a[0])) : 0); }
S(typeid) {
    if (!a[0]) throw_std(c, a, false, "Attempted a typeid of nullptr pointer!");
    RET(col_of(a[0])->type);
}
S(cast) { // __RTDynamicCast(đối tượng, chỗ của bảng hàm trong kiểu nguồn, kiểu nguồn, kiểu đích, có phải tham chiếu)
    enum { HIDDEN = 1, AMBIGUOUS = 2, PRIVATE = 4 };
    u32 o = a[0], from = a[2], to = a[3], r = 0;
    if (!o) RET(0);
    const Col32 *k = col_of(o); u32 whole = whole_object(o, k), src = o - a[1];
    const Tree32 *t = metadata(k->tree, sizeof *t); const u32 *list = metadata(t->list, 4ull * t->n);
#define AT(i) ((const Base32 *)metadata(list[i], sizeof(Base32)))
    int hits = 0; bool src_public = false;
    for (u32 i = 0; i < t->n; i++) { // đi xuống: một đích chứa đúng phần nguồn này, qua đường công khai
        const Base32 *b = AT(i);
        if (same_type(b->type, from) && !(b->attr & (HIDDEN | PRIVATE)) && base_at(whole, b) == src) src_public = true;
        if (!same_type(b->type, to)) continue;
        for (u32 j = i; j <= i + b->inner && j < t->n; j++) {
            const Base32 *s = AT(j);
            if (!same_type(s->type, from) || base_at(whole, s) != src || (j != i && s->attr & PRIVATE && !(b->attr & PRIVATE))) continue;
            u32 p = base_at(whole, b);
            if (p != r) { r = p; hits++; }
            break;
        }
    }
    if (hits != 1) {
        r = 0;
        if (!hits && src_public) { // đi ngang: đích phải là phần duy nhất và công khai của cả đối tượng
            int n = 0; u32 only = 0;
            for (u32 i = 0; i < t->n; i++) { const Base32 *b = AT(i); if (!same_type(b->type, to)) continue; u32 p = base_at(whole, b); if (b->attr & (HIDDEN | PRIVATE | AMBIGUOUS)) { n = 2; break; } if (p != only) { only = p; n++; } }
            if (n == 1) r = only;
        }
    }
#undef AT
    if (!r && a[4]) throw_std(c, a, true, "Bad dynamic_cast!");
    RET(r);
}
// __std_type_info_data của x86: { tên đã giải, tên mã hóa... }
S(ti_name) {
    _Atomic u32 *at = PTR(_Atomic u32, a[0]); u32 old = atomic_load(at);
    if (old) RET(old);
    char *s = crt_type_name(PTR(char, a[0] + 4)); u32 low = (u32)(u64)wow_low_str(s ? s : "");
    free(s);
    if (!atomic_compare_exchange_strong(at, &old, low)) { wow_free(PTR(void, low)); low = old; }
    RET(low);
}
S(ti_compare) { int d = a[0] == a[1] ? 0 : strcmp(PTR(char, a[0] + 5), PTR(char, a[1] + 5)); RET((u32)((d > 0) - (d < 0))); }
S(ti_hash) { u32 h = 2166136261u; for (const u8 *p = PTR(u8, a[0] + 5); *p; p++) h = (h ^ *p) * 16777619u; RET(h); }
