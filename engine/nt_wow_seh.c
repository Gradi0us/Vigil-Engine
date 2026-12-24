// Ngoại lệ có cấu trúc của mã 32 bit: chuỗi khung bắt đầu ở fs:[0], bộ xử lý vectored, bộ lọc cuối cùng, setjmp.
#include "nt_wow.h"

typedef struct { u32 code, flags, next, at, n, info[15]; } Rec32;           // EXCEPTION_RECORD
typedef struct { u32 flags, dr[6]; u8 fpu[112]; u32 gs, fs, es, ds, edi, esi, ebx, edx, ecx, eax, ebp, eip, cs, eflags, esp, ss; u8 ext[512]; } Ctx32; // CONTEXT
_Static_assert(sizeof(Ctx32) == 0x2cc && offsetof(Ctx32, eip) == 0xb8, "bố cục CONTEXT của i386");
enum { NONCONTINUABLE = 1, UNWINDING = 2, EXIT_UNWIND = 4 };
#define PTR(T, v) ((T *)(u64)(v))
void x87_fxsave(Cpu *c, u64 p);
void x87_fxrstor(Cpu *c, u64 p);

static _Atomic u32 filter;
static struct { u32 fn, id; } veh[32]; static int veh_n; static u32 veh_id;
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
    cpu_set_eflags(c, x->eflags);
    if (x->flags & 0x20) { _Alignas(16) u8 fx[512]; memcpy(fx, x->ext, 512); x87_fxrstor(c, (u64)fx); }
    guest_resume(c);
}
static bool frame_ok(u32 f) { return f != ~0u && !(f & 3) && f >= self->stack_low && f + 8ull <= self->stack_high; }

// Gọi một hàm khi c->r[RSP] đã được hạ xuống dưới các bản ghi
static u32 call(Cpu *c, u32 fn, int n, const u64 *a) { return (u32)wow_call(c, fn, n, a); }

// Khối hai con trỏ {EXCEPTION_RECORD *, CONTEXT *}, bản ghi và ngữ cảnh đều nằm trên ngăn xếp của chương trình
typedef struct { u32 rec, ctx; Rec32 r; Ctx32 x; } Pack;
static u32 last_chance(Cpu *c, u32 ptrs) { u32 fn = atomic_load(&filter); return fn ? call(c, fn, 1, (u64[]){ ptrs }) : 0; }

static _Noreturn void unhandled(const Pack *p) {
    Mod32 *m = wow_module_at(p->r.at);
    fflush(NULL);
    fprintf(stderr, "vigil: ngoại lệ %08x không ai xử lý tại eip %#x (%s+%#x)", p->r.code, p->r.at, m ? m->name : "?", m ? p->r.at - m->base : 0);
    if (p->r.code == 0xC0000005 && p->r.n >= 2) fprintf(stderr, ", %s địa chỉ %#x", p->r.info[0] ? "ghi" : "đọc", p->r.info[1]);
    fputc('\n', stderr);
    process_exit(p->r.code);
}
_Noreturn void wow_raise(Cpu *c, u32 code, u32 flags, u32 at, int n, const u32 *info) {
    Ctx32 now; ctx_save(c, &now);
    u32 sp = (u32)((c->r[RSP] - sizeof(Pack) - 64) & ~15ull);
    if (sp < self->stack_low + 4096) { fprintf(stderr, "vigil: tràn ngăn xếp 32 bit tại eip %#lx\n", (long)c->rip); process_exit(0xC00000FD); }
    Pack *p = PTR(Pack, sp);
    memset(p, 0, sizeof *p);
    p->rec = (u32)(u64)&p->r; p->ctx = (u32)(u64)&p->x; p->x = now;
    p->r.code = code; p->r.flags = flags; p->r.at = at; p->r.n = (u32)(n > 15 ? 15 : n);
    for (u32 k = 0; k < p->r.n; k++) p->r.info[k] = info[k];
    if (code == 0x80000003) p->x.eip = at;
    c->r[RSP] = sp;
    struct { u32 fn, id; } list[32]; int count;
    pthread_mutex_lock(&veh_mu); count = veh_n; memcpy(list, veh, sizeof list); pthread_mutex_unlock(&veh_mu);
    for (int k = 0; k < count; k++) if (call(c, list[k].fn, 1, (u64[]){ sp }) == ~0u) ctx_go(c, &p->x);
    u32 f = *PTR(u32, c->fs), disp[4] = { 0 };
    (void)disp;
    for (; frame_ok(f); f = PTR(u32, f)[0]) {
        u32 d = (sp - 16) & ~15u; c->r[RSP] = d;
        u32 r = call(c, PTR(u32, f)[1], 4, (u64[]){ p->rec, f, p->ctx, d });
        c->r[RSP] = sp;
        if (r == 0) { if (p->r.flags & NONCONTINUABLE) { p->r.code = 0xC0000025; break; } ctx_go(c, &p->x); }
    }
    u32 r = last_chance(c, sp);
    if (r == ~0u) ctx_go(c, &p->x);
    if (r == 1) process_exit(p->r.code);
    unhandled(p);
}

// GetThreadContext, SetThreadContext: engine giữ khối CONTEXT của x64, chép qua lại những thanh ghi có ở cả hai
static const struct { u16 o32, o64; } regs[] = { { offsetof(Ctx32, eax), 0x78 }, { offsetof(Ctx32, ecx), 0x80 }, { offsetof(Ctx32, edx), 0x88 }, { offsetof(Ctx32, ebx), 0x90 }, { offsetof(Ctx32, esp), 0x98 }, { offsetof(Ctx32, ebp), 0xa0 }, { offsetof(Ctx32, esi), 0xa8 }, { offsetof(Ctx32, edi), 0xb0 }, { offsetof(Ctx32, eip), 0xf8 } };
bool wow_r_GetThreadContext(Cpu *c, u32 *a, u64 *out);
bool wow_r_GetThreadContext(Cpu *c, u32 *a, u64 *out) {
    _Alignas(16) u8 x[1232] = { 0 }; Ctx32 *o = PTR(Ctx32, a[1]); u32 fl = 0x10000b;
    memcpy(x + 0x30, &fl, 4); *out = wow_engine_at(c, api_address("kernel32", "GetThreadContext"), 2, (u64[]){ wow_ptr64(a[0]), (u64)x });
    if (!(u32)*out) return true;
    if (o->flags & 3) for (size_t k = 0; k < sizeof regs / sizeof *regs; k++) memcpy((u8 *)o + regs[k].o32, x + regs[k].o64, 4);
    if (o->flags & 1) memcpy(&o->eflags, x + 0x44, 4);
    if (o->flags & 5) { o->gs = o->es = o->ds = o->ss = 0x2b; o->fs = 0x53; o->cs = 0x23; }
    if (o->flags & 8) memset(o->fpu, 0, sizeof o->fpu), o->fpu[0] = 0x7f, o->fpu[1] = 2, memset(o->fpu + 8, 0xff, 4);
    if (o->flags & 0x20) memcpy(o->ext, x + 0x100, 512);
    if (o->flags & 0x10) memset(o->dr, 0, sizeof o->dr);
    return true;
}
bool wow_r_SetThreadContext(Cpu *c, u32 *a, u64 *out);
bool wow_r_SetThreadContext(Cpu *c, u32 *a, u64 *out) {
    _Alignas(16) u8 x[1232] = { 0 }; const Ctx32 *o = PTR(Ctx32, a[1]); u32 fl = 0x100003; u64 h = wow_ptr64(a[0]);
    memcpy(x + 0x30, &fl, 4);
    if (!(u32)wow_engine_at(c, api_address("kernel32", "GetThreadContext"), 2, (u64[]){ h, (u64)x })) { *out = 0; return true; }
    for (size_t k = 0; k < sizeof regs / sizeof *regs; k++) { bool ctl = regs[k].o32 == offsetof(Ctx32, esp) || regs[k].o32 == offsetof(Ctx32, ebp) || regs[k].o32 == offsetof(Ctx32, eip); if (o->flags & (ctl ? 1 : 2)) { u64 v = *(const u32 *)(const void *)((const u8 *)o + regs[k].o32); memcpy(x + regs[k].o64, &v, 8); } }
    if (o->flags & 1) memcpy(x + 0x44, &o->eflags, 4);
    *out = wow_engine_at(c, api_address("kernel32", "SetThreadContext"), 2, (u64[]){ h, (u64)x });
    return true;
}
bool wow_r_RtlCaptureContext(Cpu *c, u32 *a, u64 *out);
bool wow_r_RtlCaptureContext(Cpu *c, u32 *a, u64 *out) { Ctx32 *o = PTR(Ctx32, a[0]); ctx_save(c, o); o->eip = a[-1]; o->esp = (u32)(u64)(a + 1); *out = 0; return true; }

#define S(n) bool wow_s_##n(__attribute__((unused)) Cpu *c, __attribute__((unused)) u32 *a, __attribute__((unused)) u64 *out)
#define X(n) S(n);
X(RaiseException) X(SetFilter) X(CallFilter) X(RtlUnwind) X(AddVeh) X(RemoveVeh) X(setjmp) X(longjmp) X(handler3) X(handler4)
#undef X
#define RET(v) do { *out = (u64)(v); return true; } while (0)

S(RaiseException) {
    u32 info[15] = { 0 }, n = a[3] ? a[2] > 15 ? 15 : a[2] : 0;
    for (u32 k = 0; k < n; k++) info[k] = PTR(u32, a[3])[k];
    u32 code = a[0], flags = a[1] & 1, at = a[-1];
    c->rip = at; c->r[RSP] = (u32)(u64)(a + 4);              // ngữ cảnh là lúc hàm này vừa trả về
    wow_raise(c, code, flags, at, (int)n, info);
}
S(SetFilter) { RET(atomic_exchange(&filter, a[0])); }
S(CallFilter) { RET(last_chance(c, a[0])); }
S(RtlUnwind) { // (khung đích, địa chỉ tới, bản ghi, giá trị trả về): bỏ mọi khung bên trong khung đích rồi trả về cho người gọi
    u32 target = a[0], ret = a[3], sp = (u32)((u64)a - 4), rec = a[2], low = (u32)((sp - sizeof(Rec32) - sizeof(Ctx32) - 64) & ~15ull);
    Rec32 *r = PTR(Rec32, rec); Ctx32 *x = PTR(Ctx32, low + 16);
    ctx_save(c, x);
    if (!r) { r = PTR(Rec32, low + 16 + sizeof(Ctx32)); memset(r, 0, sizeof *r); r->code = 0xC0000027; r->at = a[-1]; }
    r->flags |= UNWINDING | (target ? 0 : EXIT_UNWIND);
    u32 save[4] = { (u32)c->r[RBX], (u32)c->r[RSI], (u32)c->r[RDI], (u32)c->r[RBP] };
    c->r[RSP] = low;
    for (u32 f = *PTR(u32, c->fs); frame_ok(f) && f != target; ) {
        u32 next = PTR(u32, f)[0];
        call(c, PTR(u32, f)[1], 4, (u64[]){ (u32)(u64)r, f, (u32)(u64)x, low });
        *PTR(u32, c->fs) = f = next;
    }
    c->r[RBX] = save[0]; c->r[RSI] = save[1]; c->r[RDI] = save[2]; c->r[RBP] = save[3]; c->r[RSP] = sp;
    RET(ret);
}
S(AddVeh) {
    pthread_mutex_lock(&veh_mu);
    u32 id = 0;
    if (veh_n < 32) {
        int at = a[0] ? 0 : veh_n;
        memmove(&veh[at + 1], &veh[at], (size_t)(veh_n - at) * sizeof *veh);
        veh[at].fn = a[1]; veh[at].id = id = 0x100 + ++veh_id * 16; veh_n++;
    }
    pthread_mutex_unlock(&veh_mu);
    RET(id);
}
S(RemoveVeh) {
    u32 ok = 0;
    pthread_mutex_lock(&veh_mu);
    for (int k = 0; k < veh_n; k++) if (veh[k].id == a[0]) { memmove(&veh[k], &veh[k + 1], (size_t)(veh_n - k - 1) * sizeof *veh); veh_n--; ok = 1; break; }
    pthread_mutex_unlock(&veh_mu);
    RET(ok);
}
// jmp_buf của msvcrt 32 bit: ebp ebx edi esi esp eip, khung ngoại lệ, mức try
S(setjmp) {
    u32 *b = PTR(u32, a[0]);
    b[0] = (u32)c->r[RBP]; b[1] = (u32)c->r[RBX]; b[2] = (u32)c->r[RDI]; b[3] = (u32)c->r[RSI]; b[4] = (u32)(u64)a; b[5] = a[-1]; b[6] = *PTR(u32, c->fs); b[7] = ~0u;
    RET(0);
}
S(longjmp) {
    u32 *b = PTR(u32, a[0]), v = a[1] ? a[1] : 1;
    for (u32 f = *PTR(u32, c->fs); frame_ok(f) && f < b[6]; f = PTR(u32, f)[0]) *PTR(u32, c->fs) = PTR(u32, f)[0]; // khung bị bỏ lại không còn đứng trong chuỗi
    *PTR(u32, c->fs) = b[6];
    c->r[RBP] = b[0]; c->r[RBX] = b[1]; c->r[RDI] = b[2]; c->r[RSI] = b[3]; c->r[RSP] = b[4]; c->rip = b[5]; c->r[RAX] = v;
    atomic_store(&c->in_api, 0);
    guest_resume(c);
}
// __try/__except của VC++ 6: khung {trước, bộ xử lý, bảng phạm vi, mức, ebp}; mỗi dòng của bảng là {mức ngoài, bộ lọc, khối xử lý}
static u32 with_ebp(Cpu *c, u32 fn, u32 ebp) { u64 old = c->r[RBP]; c->r[RBP] = ebp; u32 r = call(c, fn, 0, NULL); c->r[RBP] = old; return r; }
static bool scoped(Cpu *c, u32 *a, u64 *out, u32 table) {
    Rec32 *r = PTR(Rec32, a[0]); u32 f = a[1], *fr = PTR(u32, f), ebp = f + 16;
    #define ROW(k) (PTR(u32, table) + 3 * (k))
    if (r->flags & (UNWINDING | EXIT_UNWIND)) {
        while ((i32)fr[3] >= 0) { u32 *w = ROW(fr[3]); fr[3] = w[0]; if (!w[1]) with_ebp(c, w[2], ebp); }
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
                for (u32 g = *PTR(u32, c->fs); frame_ok(g) && g != f; ) { u32 next = PTR(u32, g)[0]; r->flags |= UNWINDING; call(c, PTR(u32, g)[1], 4, (u64[]){ a[0], g, a[2], sp }); *PTR(u32, c->fs) = g = next; }
                while ((i32)fr[3] > k) { u32 *z = ROW(fr[3]); fr[3] = z[0]; if (!z[1]) with_ebp(c, z[2], ebp); }
                fr[3] = w[0];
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
S(handler3) { return scoped(c, a, out, PTR(u32, a[1])[2]); }
// VC++ 8 trở đi: con trỏ bảng bị XOR với cookie, và bảng có 16 byte đầu nói chỗ để cookie. (cookie *, hàm kiểm, bản ghi, khung, ngữ cảnh, disp)
S(handler4) { return scoped(c, a + 2, out, (PTR(u32, a[3])[2] ^ *PTR(u32, a[0])) + 16); }
