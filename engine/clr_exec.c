// Vòng chạy mã trong, ngoại lệ, và gọi phương thức .NET từ C.
//
// Lời gọi .NET sang .NET không đệ quy trong C: khung nằm trong t->frames, dữ liệu trong t->stack. Tham số do bên gọi xếp sẵn ở cuối khung
// của nó, đó cũng là đầu khung của bên được gọi. Lệnh trả về đọc ô đích từ chính lệnh gọi (ip->d) của khung trước.
// Mỗi lần C gọi vào .NET mở một Act: một khung giả làm đáy và một điểm sigsetjmp để ngoại lệ nhảy về.
#include "clr.h"
#include "clr_ops.h"
#include <math.h>
#include <signal.h>
#include <sys/time.h>
extern int pthread_getattr_np(pthread_t, pthread_attr_t *);
#pragma GCC optimize("no-gcse")

const u32 *op_table;
static Method entry_method; static Ins entry_code[2];
bool clr_trace;

static double fmod_(double a, double b) { return fmod(a, b); }
static i64 d2i8(double v) { return v >= -9223372036854775808.0 && v < 9223372036854775808.0 ? (i64)v : INT64_MIN; }
static i32 d2i4(double v) { return v > -2147483649.0 && v < 2147483648.0 ? (i32)v : INT32_MIN; }
static u64 d2u8(double v) { return v < 9223372036854775808.0 ? (u64)d2i8(v) : (u64)d2i8(v - 9223372036854775808.0) ^ 1ull << 63; }

static __attribute__((noinline, cold, noreturn)) void throw_hw(ClrThread *t, const char *name, u32 code) { // lỗi mà Windows báo bằng ngoại lệ phần cứng: không ai bắt thì mã thoát là mã đó chứ không phải 0xE0434352
    Object *o = clr_exc_new(t, "System", name, NULL); t->hw_exc = NULL; extern _Noreturn void throw_hard(ClrThread *, Object *, u32); throw_hard(t, o, code);
}
static __attribute__((noinline, cold, noreturn)) void throw_div(ClrThread *t) { throw_hw(t, "DivideByZeroException", 0xC0000094u); }
static __attribute__((noinline, cold, noreturn)) void throw_dovf(ClrThread *t) { throw_hw(t, "OverflowException", 0xC0000095u); }
static __attribute__((noinline, cold, noreturn)) void throw_ovf(ClrThread *t) { clr_throw_new(t, "System", "OverflowException", NULL); }
static __attribute__((noinline, cold, noreturn)) void throw_atm(ClrThread *t) { clr_throw_new(t, "System", "ArrayTypeMismatchException", NULL); }
extern _Noreturn void overflow(ClrThread *t); __attribute__((noinline, cold, noreturn)) void overflow(ClrThread *t) {
    extern void con_err(ClrThread *, const char *); con_err(t, "\nProcess is terminated due to StackOverflowException.\n"); if (clr_trace) for (int i = 0; i < 40 && t->fr - i > t->frames; i++) fprintf(stderr, "  %s.%s\n", t->fr[-i].m->cls ? t->fr[-i].m->cls->name : "", t->fr[-i].m->name);
    process_exit(0xC00000FD);
}
extern u64 conv_ovf(ClrThread *t, u64 raw, int code); __attribute__((noinline)) u64 conv_ovf(ClrThread *t, u64 raw, int code) { // code: đích | không dấu << 8 | nguồn << 9 (0: i4, 1: i8, 2: r8)
    const int to = code & 0xff, from = code >> 9; const bool un = code >> 8 & 1; i64 v; bool big = false; // big: giá trị không dấu vượt i64
    if (from == 2) {
        double d; memcpy(&d, &raw, 8);
        if (to == ET_U8) { if (!(d > -1.0 && d < 18446744073709551616.0)) throw_ovf(t); return d2u8(d); }
        if (!(d >= -9223372036854775808.0 && d < 9223372036854775808.0)) throw_ovf(t);
        v = (i64)d;
    } else if (from == 0) v = un ? (i64)(u32)raw : (i64)(i32)raw;
    else { v = (i64)raw; big = un && v < 0; }
    bool ok;
    switch (to) {
    case ET_I1: ok = !big && v == (i8)v; break; case ET_U1: ok = !big && v == (u8)v; break; case ET_I2: ok = !big && v == (i16)v; break; case ET_U2: ok = !big && v == (u16)v; break;
    case ET_I4: ok = !big && v == (i32)v; break; case ET_U4: ok = !big && v == (i64)(u32)v; break; case ET_I8: ok = !big; break; default: ok = big || v >= 0; break;
    }
    if (!ok) throw_ovf(t);
    return to < ET_I8 ? (u32)v : (u64)v;
}
void cls_ready(Class *c); void cls_ready(Class *c) { // sẵn sàng để tạo đối tượng
    if (__atomic_load_n(&c->alloc_info, __ATOMIC_ACQUIRE)) return;
    cls_layout(c); cls_vtable(c); cls_members(c);
    Class *k = c; bool fin = false;
    if (c->kind <= K_INST && !c->is_vt && c->vt) { static i32 slot = -1; if (slot < 0) { cls_vtable(K.object); Method *f = cls_method(K.object, "Finalize", 0); slot = f ? f->slot : 0; } Method *f = c->vt[slot]; fin = f && f->cls != K.object; }
    (void)k; c->has_final = fin; if (c->kind != K_SZARRAY && c->kind != K_MDARRAY && c != K.string) c->sc = (u8)gc_sizeclass(c->size);
    { const Class *d = c->kind == K_INST ? c->gdef : c; if (unlikely(d->lack != NULL)) { clr_type_error("System", "TypeLoadException", "Method '%s' in type '%s%s%s' from assembly '%s' does not have an implementation.", d->lack->name, d->ns, *d->ns ? "." : "", d->name, d->im->name); return; } }
    __atomic_store_n(&c->alloc_info, (u8 *)c, __ATOMIC_RELEASE);
}
extern void gc_finalizable(Object *o);
Object *obj_new(ClrThread *t, Class *c) {
    if (unlikely(!__atomic_load_n(&c->alloc_info, __ATOMIC_ACQUIRE))) { // sc, has_final chỉ đúng sau khi thấy alloc_info
        cls_ready(c); if (clr_pending_type_error()) clr_throw_type_error(t); }
    Object *o = c->sc != 0xff ? gc_alloc(t, c, c->size, c->sc) : gc_alloc_slow(t, c, c->size);
    if (unlikely(c->has_final)) gc_finalizable(o);
    return o;
}
static __attribute__((noinline)) Object *box_nullable(ClrThread *t, Class *c, Class *n, const void *v) { cls_layout(c); if (!*(const u8 *)((const u8 *)v + cls_field(c, "hasValue")->offset)) return NULL; return obj_box(t, n, (const u8 *)v + cls_field(c, "value")->offset); }
Object *obj_box(ClrThread *t, Class *c, const void *v) {
    if (unlikely(c->gdef != NULL && c->gdef == K.nullable && c->kind == K_INST)) return box_nullable(t, c, c->gargs[0], v);
    if (likely(__atomic_load_n(&c->alloc_info, __ATOMIC_ACQUIRE) && c->vsize <= 8 && c->sc != 0xff && !c->has_final)) { u64 w = 0; const u32 z = c->vsize; if (z == 4) { u32 x; memcpy(&x, v, 4); w = x; } else if (z == 8) memcpy(&w, v, 8); else memcpy(&w, v, z); Object *o = gc_alloc(t, c, c->size, c->sc); FLD(o, OBJ_HDR, u64) = w; return o; } // ô nhỏ nhất 32 byte: ghi đủ 8 byte vẫn trong ô
    u64 keep[4]; const u32 s = c->vsize; if (s <= sizeof keep) { memcpy(keep, v, s); v = keep; }
    Object *o = obj_new(t, c); memcpy((u8 *)o + OBJ_HDR, v, s); return o;
}
static __attribute__((noinline)) void unbox_nullable(ClrThread *t, Class *c, Object *o, u8 *d) {
    Class *n = cls_nullable_arg(c); Field *h = cls_field(c, "hasValue"), *v = cls_field(c, "value"); cls_layout(c);
    if (o && o->cls != n) throw_cast(t, o->cls, n);
    memset(d, 0, (c->vsize + 7) & ~7u); if (o) { d[h->offset] = 1; memcpy(d + v->offset, (u8 *)o + OBJ_HDR, n->vsize); }
}
static __attribute__((noinline)) bool unbox_ok(Object *o, Class *c) { // enum và kiểu nền của nó đổi chỗ được
    Class *a = o->cls, *b = c; if (!a->is_vt) return false; if (a->is_enum) a = a->elem; if (b->is_enum) b = b->elem; return a == b;
}
static __attribute__((noinline)) bool cast_slow(CastCache *k, Class *c) {
    if (atomic_load_explicit(&k->no, memory_order_relaxed) == c) return false;
    const bool ok = cls_isinst(c, k->to); atomic_store_explicit(ok ? &k->yes : &k->no, c, memory_order_relaxed); return ok;
}
static __attribute__((noinline)) Method *cache_find(ClrThread *t, CallCache *k, Object *o) {
    Class *c = o->cls;
    if (__atomic_load_n(&k->cls2, __ATOMIC_ACQUIRE) == c) return k->m2;
    // bảng chung cho nơi gọi gặp nhiều lớp
    static struct { _Atomic(Class *) c; _Atomic(Method *) d, m; } tab[4096]; const u32 h = (u32)(((u64)c >> 4 ^ (u64)k->decl >> 3) * 0x9e3779b1u) >> 20;
    Method *m = NULL;
    if (atomic_load_explicit(&tab[h].c, memory_order_acquire) == c && atomic_load_explicit(&tab[h].d, memory_order_acquire) == k->decl) { m = atomic_load_explicit(&tab[h].m, memory_order_acquire); if (atomic_load_explicit(&tab[h].c, memory_order_acquire) != c || atomic_load(&tab[h].d) != k->decl) m = NULL; }
    if (!m) {
        m = vt_find(c, k->decl); if (clr_pending_type_error()) clr_throw_type_error(t);
        if (!m) clr_throw_new(t, "System", "EntryPointNotFoundException", "Entry point was not found.");
        LOCKED(); atomic_store(&tab[h].c, NULL); atomic_store(&tab[h].d, k->decl); atomic_store(&tab[h].m, m); atomic_store(&tab[h].c, c);
        if (!k->cls) { __atomic_store_n(&k->m, m, __ATOMIC_RELEASE); __atomic_store_n(&k->cls, c, __ATOMIC_RELEASE); } else if (!k->cls2) { __atomic_store_n(&k->m2, m, __ATOMIC_RELEASE); __atomic_store_n(&k->cls2, c, __ATOMIC_RELEASE); }
        UNLOCK();
    }
    return m;
}
void clr_prepare(ClrThread *t, Method *m) { if (!__atomic_load_n(&m->ins, __ATOMIC_ACQUIRE) && !clr_translate(t, m)) clr_throw_type_error(t); }
static __attribute__((noinline)) u8 *new_array(ClrThread *t, Class *c, i64 n) { return (u8 *)arr_new(t, c, n); }
static __attribute__((noinline)) void bad_call(ClrThread *t, Method *m) {
    char b[600]; if (m->is_icall && m->cls->flags & 0x1000) clr_throw_new(t, "System", "InvalidOperationException", "Method '%s' of a ComImport class has no corresponding interface method.", mth_signame(m, b, sizeof b));
    if (m->is_icall || (m->iflags & 3)) clr_unsupported("hàm nội bộ %s", mth_signame(m, b, sizeof b));
    clr_throw_new(t, "System", "EntryPointNotFoundException", "Entry point was not found.");
}
static __attribute__((noinline)) void no_access(ClrThread *t, void **v) { // v: phương thức đang chạy, phương thức hoặc trường bị cấm
    char a[1000], b[1000]; mth_signame(v[0], a, sizeof a); if (v[1]) mth_signame(v[1], b, sizeof b); else { const Field *f = v[2]; cls_fullname(f->cls, b, 500, 0); const size_t n = strlen(b); snprintf(b + n, sizeof b - n, "::%s", f->name); }
    for (int i = 0; i < 2; i++) { char *s = i ? b : a, *q = strstr(s, "::"); if (q) { memmove(q + 1, q + 2, strlen(q + 1)); *q = '.'; } }
    clr_throw_new(t, "System", v[1] ? "MethodAccessException" : "FieldAccessException", "Attempt by method '%s' to access %s '%s' failed.", a, v[1] ? "method" : "field", b);
}
static u8 *md_elem(ClrThread *t, Method *m, u8 *a) { // địa chỉ ô của mảng nhiều chiều
    Array *r = *(Array **)a; if (!r) throw_nre(t);
    const int rk = m->cls->rank; const i64 *x = (i64 *)(a + 8); i64 k = 0;
    if (!r->bounds) { const i32 i = (i32)x[0]; if ((u32)i >= (u32)r->len) throw_oor(t); k = i; }
    else for (int i = 0; i < rk; i++) { const i64 v = (i64)(i32)x[i] - r->bounds[rk + i]; if ((u64)v >= (u64)(u32)r->bounds[i]) throw_oor(t); k = k * r->bounds[i] + v; }
    return r->data + (u64)k * r->o.cls->elem->vsize;
}
static __attribute__((noinline)) void md_op(ClrThread *t, Method *m, u8 *a, u8 *r) {
    if (m->wrap >= 20) { extern void dlg_begin(ClrThread *, Method *, u8 *, u8 *), dlg_end(ClrThread *, Method *, u8 *, u8 *); (m->wrap == 20 ? dlg_begin : dlg_end)(t, m, a, r); return; }
    Class *e = m->cls->elem;
    switch (m->wrap) {
    case 10: { u8 *p = md_elem(t, m, a); switch (e->st) { case S_I1: *(i32 *)r = *(i8 *)p; break; case S_U1: *(i32 *)r = *p; break; case S_I2: *(i32 *)r = *(i16 *)p; break; case S_U2: *(i32 *)r = *(u16 *)p; break; case S_I4: case S_U4: case S_R4: *(i32 *)r = *(i32 *)p; break; case S_IP: *(i64 *)r = *(i32 *)p; break; case S_VT: memcpy(r, p, e->vsize); break; default: *(u64 *)r = *(u64 *)p; } break; }
    case 11: { u8 *p = md_elem(t, m, a), *v = a + 8 + 8 * m->cls->rank; if (e->st == S_REF) { Object *o = *(Object **)v; Class *re = (*(Array **)a)->o.cls->elem; if (o && !cls_isinst(o->cls, re)) throw_atm(t); } memcpy(p, v, e->vsize); break; }
    case 12: { u8 *p = md_elem(t, m, a); *(u8 **)r = p; break; }
    default: clr_unsupported("gọi thẳng ctor của mảng");
    }
}
static void sync_obj(ClrThread *t, Method *m, u8 *fp, bool enter) { Object *o = m->hasthis ? *(Object **)fp : type_object(t, m->cls); if (enter) mon_enter(t, o); else if (!mon_exit(t, o)) clr_throw_new(t, "System.Threading", "SynchronizationLockException", "Object synchronization method was called from an unsynchronized block of code."); }
static u32 dlg_mode(ClrThread *t, Object *d, Method *m) { // 1: target vào ô 0; 2: bỏ ô delegate; 3: bỏ ô delegate rồi tìm phương thức ảo
    (void)t; mth_sig(m); Method *inv = d->cls->invoke; mth_sig(inv);
    u32 k; if (m->hasthis) k = FLD(d, K.d_target, Object *) || m->nparams == inv->nparams ? 1 : (m->flags & M_VIRTUAL) ? 3 : 2; else k = m->nparams == inv->nparams + 1 ? 1 : 2;
    FLD(d, K.d_impl, u64) = k; return k;
}
void dlg_null(ClrThread *t, Class *c, Method *m); void dlg_null(ClrThread *t, Class *c, Method *m) { mth_sig(m); cls_members(c); if (c->invoke) mth_sig(c->invoke); if (m->hasthis && c->invoke && c->invoke->nparams == m->nparams) throw_arg(t, "Delegate to an instance method cannot have null 'this'."); }
Object *dlg_new(ClrThread *t, Class *c, Object *target, Method *m) {
    cls_members(c); if (unlikely(m->flags & M_ABSTRACT) && target) { Method *v = vt_find(target->cls, m); if (v) m = v; } /* ldftn trên phương thức trừu tượng */ Object *d; Object *volatile keep = target; d = obj_new(t, c);
    FLD(d, K.d_target, Object *) = keep; FLD(d, K.d_method, Method *) = m; FLD(d, K.d_ptr, Method *) = m; dlg_mode(t, d, m); return d;
}
static __attribute__((noinline)) Method *dlg_virtual(ClrThread *t, Method *m, u8 *nfp) { Object *o = *(Object **)nfp; if (!o) throw_nre(t); m = vt_find(o->cls, m); if (!m) throw_nre(t); *(u64 *)nfp += m->thisadj; return m; }

// ---- cho mã máy (clr_jit.c): cùng nghĩa với op cùng tên. Bên gọi đã ghi khung và fr->ip ----
extern u64 jx_icall(ClrThread *, Method *, u8 *); u64 jx_icall(ClrThread *t, Method *m, u8 *n) { // ENTER + ICBODY; kết quả 8 byte trả qua thanh ghi, cỡ khác chép thẳng vào khung gọi
    Frame *const fr = t->fr; fr->nret = NULL; if (unlikely(n + m->frame > t->stack_end || fr + 2 >= t->frames_end)) overflow(t);
    fr[1].m = m; fr[1].fp = n; fr[1].asp = fr->asp; fr[1].ip = m->ins; atomic_signal_fence(memory_order_release); t->fr = fr + 1;
    u8 *const r = n + m->argsize; if (m->wrap >= 10) md_op(t, m, n, r); else m->icall(t, n, r);
    t->fr = fr; const u32 rs = m->rsize; const u8 st = m->ret->st;
    if (rs != 8) { if (rs) memmove(fr->fp + fr->ip->d, r, rs); return 0; }
    return st >= S_I4 ? *(ALIAS(u64) *)r : (u32)(st == S_I1 ? *(i8 *)r : st == S_U1 ? *r : st == S_I2 ? *(i16 *)r : *(u16 *)r);
}
extern Method *jx_find(ClrThread *, void *, Object *); Method *jx_find(ClrThread *t, void *k, Object *o) { return cache_find(t, k, o); }
extern int jx_isinst(CastCache *, Class *); int jx_isinst(CastCache *k, Class *c) { return cast_slow(k, c) ? 1 : c->proxy_of || cls_is_com(c) ? 2 : 0; } // 2: để vòng thông dịch xét
extern void jx_sync(ClrThread *, Method *, u8 *, int); void jx_sync(ClrThread *t, Method *m, u8 *fp, int enter) { sync_obj(t, m, fp, enter != 0); }
extern void jx_unboxn(ClrThread *, Class *, Object *, u8 *); void jx_unboxn(ClrThread *t, Class *c, Object *o, u8 *d) { unbox_nullable(t, c, o, d); }
extern void jx_ldftnv(ClrThread *, Method *, Object *, u8 *); void jx_ldftnv(ClrThread *t, Method *q, Object *o, u8 *d) { if (!o) throw_nre(t); Method *m = vt_find(o->cls, q); if (!m) bad_call(t, q); *(ALIAS(Method *) *)d = m; }
extern void jx_localloc(ClrThread *, Frame *, u64, u8 *); void jx_localloc(ClrThread *t, Frame *fr, u64 n, u8 *d) { n = (n + 15) & ~15ull; if (unlikely(n > (u64)(t->asp_end - fr->asp))) overflow(t); memset(fr->asp, 0, n); *(ALIAS(u8 *) *)d = fr->asp; fr->asp += n; }
extern void jx_cpblk(ClrThread *, u8 *, const u8 *, u32), jx_initblk(ClrThread *, u8 *, u8, u32); void jx_cpblk(ClrThread *t, u8 *x, const u8 *y, u32 n) { if (n) { if (!x || !y) throw_nre(t); memmove(x, y, n); } } void jx_initblk(ClrThread *t, u8 *x, u8 v, u32 n) { if (n) { if (!x) throw_nre(t); memset(x, v, n); } }

static inline void zero_area(u8 *p, u32 n) { u64 *q = (u64 *)p; for (u32 i = 0; i < n; i += 8) { *q++ = 0; __asm__ volatile("" : : : "memory"); } }

#define S(T, o) (*(ALIAS(T) *)(fp + (o)))
#define NEXT do { ip++; goto *(base_label + (i32)ip->h); } while (0)
#define GO goto *(base_label + (i32)ip->h)
#ifdef __aarch64__
#define LOCKDMB atomic_thread_fence(memory_order_seq_cst) // ldaxr/stlxr không chặn lệnh đọc phía sau vượt lên, còn Interlocked phải là rào hai chiều
#else
#define LOCKDMB (void)0
#endif
#define SAVE (fr->ip = ip)
#define ENTER(M, N) do { Method *m_ = (M); u8 *n_ = (N); SAVE; fr->nret = NULL; \
    if (unlikely(!__atomic_load_n(&m_->ins, __ATOMIC_ACQUIRE))) clr_prepare(t, m_); /* frame, zsize chỉ đúng sau khi thấy ins */ \
    if (unlikely(n_ + m_->frame > send || fr + 2 >= fend)) overflow(t); \
    fr[1].m = m_; fr[1].fp = n_; fr[1].asp = fr->asp; fr++; atomic_signal_fence(memory_order_release); t->fr = fr; fp = n_; ip = m_->ins; \
    if (m_->zsize) zero_area(fp + m_->zoff, m_->zsize); GO; } while (0)

void clr_interp(ClrThread *t, Frame *unused) {
    static const u32 table[OP_COUNT + 1] = {
#define X(n) [OP_##n] = (u32)(&&L_##n - &&L_NOP),
        CLR_OPS(X)
#undef X
        [OP_COUNT] = (u32)(&&L_EXIT - &&L_NOP) };
    (void)unused;
    if (unlikely(!t)) { op_table = table; return; }
    const char *const base_label = &&L_NOP;
    Frame *fr = t->fr; u8 *fp = fr->fp; const Ins *ip_ = fr->ip; Ins *ip = (Ins *)ip_; u8 *const send = t->stack_end; Frame *const fend = t->frames_end;
    GO;
#define OP(n) L_##n
    OP(NOP): NEXT;
    OP(MOV_I1): S(i32, ip->d) = S(i8, ip->a); NEXT; OP(MOV_U1): S(i32, ip->d) = S(u8, ip->a); NEXT; OP(MOV_I2): S(i32, ip->d) = S(i16, ip->a); NEXT; OP(MOV_U2): S(i32, ip->d) = S(u16, ip->a); NEXT;
    OP(MOV4): S(u32, ip->d) = S(u32, ip->a); NEXT; OP(MOV8): S(u64, ip->d) = S(u64, ip->a); NEXT;
    OP(MOV16): { const u64 x = S(u64, ip->a), y = S(u64, ip->a + 8); S(u64, ip->d) = x; S(u64, ip->d + 8) = y; NEXT; }
    OP(MOVV): memmove(fp + ip->d, fp + ip->a, (u32)ip->b); NEXT;
    OP(LDC4): S(i32, ip->d) = ip->a; NEXT; OP(LDC8): S(u64, ip->d) = ip->u; NEXT; OP(ZERO8): S(u64, ip->d) = 0; NEXT; OP(ZERO): memset(fp + ip->d, 0, (u32)ip->b); NEXT;
    OP(LEA): S(u8 *, ip->d) = fp + ip->a; NEXT; OP(PUT1): S(u8, ip->d) = S(u8, ip->a); NEXT; OP(PUT2): S(u16, ip->d) = S(u16, ip->a); NEXT;
#define BIN(n, T, e) OP(n): { const T x = S(T, ip->a), y = S(T, ip->b); S(T, ip->d) = (T)(e); NEXT; }
#define BINI(n, T, e) OP(n): { const T x = S(T, ip->a), y = (T)ip->b; S(T, ip->d) = (T)(e); NEXT; }
#define INTS(s, U, SI, MASK) \
    BIN(ADD##s, U, x + y) BIN(SUB##s, U, x - y) BIN(MUL##s, U, x * y) BIN(AND##s, U, x & y) BIN(OR##s, U, x | y) BIN(XOR##s, U, x ^ y) \
    BINI(ADD##s##I, U, x + y) BINI(RSUB##s##I, U, y - x) BINI(MUL##s##I, U, x * y) BINI(AND##s##I, U, x & y) BINI(OR##s##I, U, x | y) BINI(XOR##s##I, U, x ^ y) \
    BINI(DIV##s##I, SI, x / y) BINI(DIVU##s##I, U, x / y) BINI(REM##s##I, SI, x % y) BINI(REMU##s##I, U, x % y) \
    OP(DIV##s): { const SI x = S(SI, ip->a), y = S(SI, ip->b); if (unlikely(!y)) { SAVE; throw_div(t); } if (unlikely(y == -1)) { if (x == (SI)((U)1 << MASK)) { SAVE; throw_dovf(t); } S(U, ip->d) = 0 - (U)x; NEXT; } S(SI, ip->d) = x / y; NEXT; } \
    OP(REM##s): { const SI x = S(SI, ip->a), y = S(SI, ip->b); if (unlikely(!y)) { SAVE; throw_div(t); } if (unlikely(y == -1)) { if (x == (SI)((U)1 << MASK)) { SAVE; throw_dovf(t); } S(SI, ip->d) = 0; NEXT; } S(SI, ip->d) = x % y; NEXT; } \
    OP(DIVU##s): { const U x = S(U, ip->a), y = S(U, ip->b); if (unlikely(!y)) { SAVE; throw_div(t); } S(U, ip->d) = x / y; NEXT; } \
    OP(REMU##s): { const U x = S(U, ip->a), y = S(U, ip->b); if (unlikely(!y)) { SAVE; throw_div(t); } S(U, ip->d) = x % y; NEXT; } \
    OP(SHL##s): S(U, ip->d) = S(U, ip->a) << (S(u32, ip->b) & MASK); NEXT; OP(SHR##s): S(SI, ip->d) = S(SI, ip->a) >> (S(u32, ip->b) & MASK); NEXT; OP(SHRU##s): S(U, ip->d) = S(U, ip->a) >> (S(u32, ip->b) & MASK); NEXT; \
    OP(SHL##s##I): S(U, ip->d) = S(U, ip->a) << (ip->b & MASK); NEXT; OP(SHR##s##I): S(SI, ip->d) = S(SI, ip->a) >> (ip->b & MASK); NEXT; OP(SHRU##s##I): S(U, ip->d) = S(U, ip->a) >> (ip->b & MASK); NEXT; \
    OP(NEG##s): S(U, ip->d) = 0 - S(U, ip->a); NEXT; OP(NOT##s): S(U, ip->d) = ~S(U, ip->a); NEXT;
    INTS(4, u32, i32, 31) INTS(8, u64, i64, 63)
    BIN(ADDF, float, x + y) BIN(SUBF, float, x - y) BIN(MULF, float, x * y) BIN(DIVF, float, x / y) BIN(REMF, float, fmodf(x, y))
    BIN(ADDD, double, x + y) BIN(SUBD, double, x - y) BIN(MULD, double, x * y) BIN(DIVD, double, x / y) BIN(REMD, double, fmod_(x, y))
    OP(NEGF): S(u32, ip->d) = S(u32, ip->a) ^ 0x80000000u; NEXT; OP(NEGD): S(u64, ip->d) = S(u64, ip->a) ^ 1ull << 63; NEXT;
    OP(MADDD): S(double, ip->d) = S(double, ip->a) * S(double, ip->b) + S(double, ip->i); NEXT; OP(MADDF): S(float, ip->d) = S(float, ip->a) * S(float, ip->b) + S(float, ip->i); NEXT;
#define OVF(n, T, f) OP(n): { T r; if (unlikely(f(S(T, ip->a), S(T, ip->b), &r))) { SAVE; throw_ovf(t); } S(T, ip->d) = r; NEXT; }
    OVF(ADDO4, i32, __builtin_add_overflow) OVF(ADDOU4, u32, __builtin_add_overflow) OVF(SUBO4, i32, __builtin_sub_overflow) OVF(SUBOU4, u32, __builtin_sub_overflow) OVF(MULO4, i32, __builtin_mul_overflow) OVF(MULOU4, u32, __builtin_mul_overflow)
    OVF(ADDO8, i64, __builtin_add_overflow) OVF(ADDOU8, u64, __builtin_add_overflow) OVF(SUBO8, i64, __builtin_sub_overflow) OVF(SUBOU8, u64, __builtin_sub_overflow) OVF(MULO8, i64, __builtin_mul_overflow) OVF(MULOU8, u64, __builtin_mul_overflow)
#define CMPS(s, SI, U, Y, YU) \
    OP(CEQ##s): S(i32, ip->d) = S(SI, ip->a) == Y; NEXT; OP(CNE##s): S(i32, ip->d) = S(SI, ip->a) != Y; NEXT; OP(CLT##s): S(i32, ip->d) = S(SI, ip->a) < Y; NEXT; OP(CLE##s): S(i32, ip->d) = S(SI, ip->a) <= Y; NEXT; OP(CGT##s): S(i32, ip->d) = S(SI, ip->a) > Y; NEXT; OP(CGE##s): S(i32, ip->d) = S(SI, ip->a) >= Y; NEXT; \
    OP(CLTU##s): S(i32, ip->d) = S(U, ip->a) < YU; NEXT; OP(CLEU##s): S(i32, ip->d) = S(U, ip->a) <= YU; NEXT; OP(CGTU##s): S(i32, ip->d) = S(U, ip->a) > YU; NEXT; OP(CGEU##s): S(i32, ip->d) = S(U, ip->a) >= YU; NEXT; \
    OP(BEQ##s): if (S(SI, ip->a) == Y) goto jump; NEXT; OP(BNE##s): if (S(SI, ip->a) != Y) goto jump; NEXT; OP(BLT##s): if (S(SI, ip->a) < Y) { ip = ip->p; GO; } NEXT; OP(BLE##s): if (S(SI, ip->a) <= Y) { ip = ip->p; GO; } NEXT; OP(BGT##s): if (S(SI, ip->a) > Y) { ip = ip->p; GO; } NEXT; OP(BGE##s): if (S(SI, ip->a) >= Y) { ip = ip->p; GO; } NEXT; \
    OP(BLTU##s): if (S(U, ip->a) < YU) goto jump; NEXT; OP(BLEU##s): if (S(U, ip->a) <= YU) goto jump; NEXT; OP(BGTU##s): if (S(U, ip->a) > YU) goto jump; NEXT; OP(BGEU##s): if (S(U, ip->a) >= YU) goto jump; NEXT;
    CMPS(4, i32, u32, S(i32, ip->b), S(u32, ip->b)) CMPS(8, i64, u64, S(i64, ip->b), S(u64, ip->b)) CMPS(4I, i32, u32, ip->b, (u32)ip->b) CMPS(8I, i64, u64, (i64)ip->b, (u64)(i64)ip->b)
#define FCMP(s, T) \
    OP(CEQ##s): S(i32, ip->d) = S(T, ip->a) == S(T, ip->b); NEXT; OP(CNE##s): S(i32, ip->d) = S(T, ip->a) != S(T, ip->b); NEXT; OP(CLT##s): S(i32, ip->d) = S(T, ip->a) < S(T, ip->b); NEXT; OP(CLE##s): S(i32, ip->d) = S(T, ip->a) <= S(T, ip->b); NEXT; OP(CGT##s): S(i32, ip->d) = S(T, ip->a) > S(T, ip->b); NEXT; OP(CGE##s): S(i32, ip->d) = S(T, ip->a) >= S(T, ip->b); NEXT; \
    OP(CLTU##s): S(i32, ip->d) = !(S(T, ip->a) >= S(T, ip->b)); NEXT; OP(CLEU##s): S(i32, ip->d) = !(S(T, ip->a) > S(T, ip->b)); NEXT; OP(CGTU##s): S(i32, ip->d) = !(S(T, ip->a) <= S(T, ip->b)); NEXT; OP(CGEU##s): S(i32, ip->d) = !(S(T, ip->a) < S(T, ip->b)); NEXT; \
    OP(BEQ##s): if (S(T, ip->a) == S(T, ip->b)) goto jump; NEXT; OP(BNE##s): if (S(T, ip->a) != S(T, ip->b)) goto jump; NEXT; OP(BLT##s): if (S(T, ip->a) < S(T, ip->b)) goto jump; NEXT; OP(BLE##s): if (S(T, ip->a) <= S(T, ip->b)) goto jump; NEXT; OP(BGT##s): if (S(T, ip->a) > S(T, ip->b)) goto jump; NEXT; OP(BGE##s): if (S(T, ip->a) >= S(T, ip->b)) goto jump; NEXT; \
    OP(BLTU##s): if (!(S(T, ip->a) >= S(T, ip->b))) goto jump; NEXT; OP(BLEU##s): if (!(S(T, ip->a) > S(T, ip->b))) goto jump; NEXT; OP(BGTU##s): if (!(S(T, ip->a) <= S(T, ip->b))) goto jump; NEXT; OP(BGEU##s): if (!(S(T, ip->a) < S(T, ip->b))) goto jump; NEXT;
    FCMP(F, float) FCMP(D, double)
    OP(BR): jump: ip = ip->p; GO;
    OP(BT4): if (S(u32, ip->a)) { ip = ip->p; GO; } NEXT; OP(BF4): if (!S(u32, ip->a)) { ip = ip->p; GO; } NEXT; OP(BT8): if (S(u64, ip->a)) { ip = ip->p; GO; } NEXT; OP(BF8): if (!S(u64, ip->a)) { ip = ip->p; GO; } NEXT;
    OP(SWITCH): { const u32 k = S(u32, ip->a); if (k < (u32)ip->b) { ip = ((Ins **)ip->p)[k]; GO; } NEXT; }
    OP(SX48): S(i64, ip->d) = S(i32, ip->a); NEXT; OP(ZX48): S(u64, ip->d) = S(u32, ip->a); NEXT;
    OP(I4F): S(float, ip->d) = (float)S(i32, ip->a); NEXT; OP(I4D): S(double, ip->d) = S(i32, ip->a); NEXT; OP(I8F): S(float, ip->d) = (float)S(i64, ip->a); NEXT; OP(I8D): S(double, ip->d) = (double)S(i64, ip->a); NEXT;
    OP(U4F): S(float, ip->d) = (float)S(u32, ip->a); NEXT; OP(U4D): S(double, ip->d) = S(u32, ip->a); NEXT; OP(U8F): S(float, ip->d) = (float)S(u64, ip->a); NEXT; OP(U8D): S(double, ip->d) = (double)S(u64, ip->a); NEXT;
    OP(FD): S(double, ip->d) = S(float, ip->a); NEXT; OP(DF): S(float, ip->d) = (float)S(double, ip->a); NEXT;
    OP(DI4): S(i32, ip->d) = d2i4(S(double, ip->a)); NEXT; OP(FI4): S(i32, ip->d) = d2i4(S(float, ip->a)); NEXT; OP(DI8): S(i64, ip->d) = d2i8(S(double, ip->a)); NEXT; OP(DU4): S(u32, ip->d) = (u32)d2i8(S(double, ip->a)); NEXT; OP(DU8): S(u64, ip->d) = d2u8(S(double, ip->a)); NEXT;
    OP(CONVO): SAVE; S(u64, ip->d) = conv_ovf(t, S(u64, ip->a), ip->b); NEXT;
    OP(CKFIN): { const double v = S(double, ip->a); if (!isfinite(v)) { SAVE; clr_throw_new(t, "System", "ArithmeticException", NULL); } S(double, ip->d) = v; NEXT; }
#define BASE(v) u8 *const v = S(u8 *, ip->a); if (unlikely((u64)v < 65536)) goto nre; /* 64 KB đầu không bao giờ có dữ liệu: p->trường với p rỗng cũng là NullReferenceException */
#define LD(n, T, D) OP(n): { BASE(p) S(D, ip->d) = *(T *)(p + ip->b); NEXT; }
    LD(LD_I1, i8, i32) LD(LD_U1, u8, i32) LD(LD_I2, i16, i32) LD(LD_U2, u16, i32) LD(LD4, u32, u32) LD(LD8, u64, u64) LD(LDIP, i32, i64)
    OP(LD16): { BASE(p) const u64 x = *(u64 *)(p + ip->b), y = *(u64 *)(p + ip->b + 8); S(u64, ip->d) = x; S(u64, ip->d + 8) = y; NEXT; }
    OP(LDV): { BASE(p) memmove(fp + ip->d, p + ip->b, ip->u); NEXT; }
#define ST(n, T) OP(n): { BASE(p) *(T *)(p + ip->d) = S(T, ip->b); NEXT; }
    ST(ST1, u8) ST(ST2, u16) ST(ST4, u32) ST(ST8, u64)
    OP(STREF): { BASE(p) __atomic_store_n((u64 *)(p + ip->d), S(u64, ip->b), __ATOMIC_RELEASE); NEXT; }
    OP(ST16): { BASE(p) const u64 x = S(u64, ip->b), y = S(u64, ip->b + 8); *(u64 *)(p + ip->d) = x; *(u64 *)(p + ip->d + 8) = y; NEXT; }
    OP(STV): { BASE(p) memmove(p + ip->d, fp + ip->b, ip->u); NEXT; }
    OP(LDFLDA): { BASE(p) S(u8 *, ip->d) = p + ip->b; NEXT; }
#define LDS(n, T, D) OP(n): S(D, ip->d) = *(T *)ip->p; NEXT;
    LDS(LDS_I1, i8, i32) LDS(LDS_U1, u8, i32) LDS(LDS_I2, i16, i32) LDS(LDS_U2, u16, i32) LDS(LDS4, u32, u32) LDS(LDS8, u64, u64) LDS(LDSIP, i32, i64) OP(LDSV): memcpy(fp + ip->d, ip->p, (u32)ip->b); NEXT;
#define STS(n, T) OP(n): *(T *)ip->p = S(T, ip->a); NEXT;
    STS(STS1, u8) STS(STS2, u16) STS(STS4, u32) OP(STS8): __atomic_store_n((u64 *)ip->p, S(u64, ip->a), __ATOMIC_RELEASE); NEXT; OP(STSV): memcpy(ip->p, fp + ip->a, (u32)ip->b); NEXT;
    OP(TLSADDR): SAVE; S(void *, ip->d) = static_addr(t, ip->p); NEXT;
    OP(LDLEN): OP(STRLEN): { BASE(p) S(i32, ip->d) = *(i32 *)(p + 16); NEXT; }
#define ELEM const u32 k = S(u32, ip->b); BASE(q) Array *const r = (Array *)q; if (unlikely(k >= (u32)r->len)) goto oor;
#define LDE(n, T, D) OP(n): { ELEM S(D, ip->d) = ((T *)r->data)[k]; NEXT; }
    LDE(LDE_I1, i8, i32) LDE(LDE_U1, u8, i32) LDE(LDE_I2, i16, i32) LDE(LDE_U2, u16, i32) LDE(LDE4, u32, u32) LDE(LDE8, u64, u64) LDE(LDEIP, i32, i64)
    OP(LDEV): { ELEM memcpy(fp + ip->d, r->data + k * ip->u, ip->u); NEXT; }
    OP(LDELEMA): { ELEM S(u8 *, ip->d) = r->data + k * ip->u; NEXT; }
    OP(LDELEMAC): { ELEM if (unlikely(r->o.cls != ip->p)) { if (r->o.cls->elem != ((Class *)ip->p)->elem) { SAVE; throw_atm(t); } } S(u8 *, ip->d) = r->data + 8 * (u64)k; NEXT; }
    OP(STRCH): { const u32 k = S(u32, ip->b); BASE(q) String *const r = (String *)q; if (unlikely(k >= (u32)r->len)) goto oor; S(i32, ip->d) = r->ch[k]; NEXT; }
#define SELEM Array *const r = S(Array *, ip->d); const u32 k = S(u32, ip->a); if (unlikely(!r)) goto nre; if (unlikely(k >= (u32)r->len)) goto oor;
#define STE(n, T) OP(n): { SELEM ((T *)r->data)[k] = S(T, ip->b); NEXT; }
    STE(STE1, u8) STE(STE2, u16) STE(STE4, u32) STE(STE8, u64) OP(STEV): { SELEM memcpy(r->data + k * ip->u, fp + ip->b, ip->u); NEXT; }
    OP(STEREF): { SELEM Object *const o = S(Object *, ip->b); if (likely(o)) { Class *const e = r->o.cls->elem; if (unlikely(o->cls != e && e != K.object && !cls_isinst(o->cls, e))) { SAVE; throw_atm(t); } } __atomic_store_n(&ARR(r, Object *)[k], o, __ATOMIC_RELEASE); NEXT; }
    OP(IDX8): { const i64 v = S(i64, ip->a); S(i32, ip->d) = (u64)v > 0x7fffffff ? -1 : (i32)v; NEXT; }
    OP(MDADDR): NEXT;

    // ---- gọi và trả về ----
    OP(CALL): ENTER((Method *)ip->p, fp + ip->a);
    OP(CALLN): if (unlikely(!S(u64, ip->a))) goto nre; ENTER((Method *)ip->p, fp + ip->a);
    OP(CALLV): { Object *const o = S(Object *, ip->a); if (unlikely(!o)) goto nre; Method *const m = o->cls->vt[ip->b]; S(u64, ip->a) += m->thisadj; ENTER(m, fp + ip->a); }
    OP(CALLC): { Object *const o = S(Object *, ip->a); if (unlikely(!o)) goto nre; CallCache *const k = ip->p; Method *m; if (likely(__atomic_load_n(&k->cls, __ATOMIC_ACQUIRE) == o->cls)) m = k->m; else { SAVE; m = cache_find(t, k, o); } S(u64, ip->a) += m->thisadj; ENTER(m, fp + ip->a); }
    OP(CALLIC): SAVE; ((Method *)ip->p)->icall(t, fp + ip->a, fp + ip->d); NEXT;
    OP(CALLPTR): { Method *const g = ip->p; Method *m = S(Method *, ip->b); if (unlikely(!m)) goto nre; if (g->is_pinvoke) { SAVE; extern Method *native_method(ClrThread *, Method *, u64); m = native_method(t, g, (u64)m); } ENTER(m, fp + ip->a); }
    OP(DLGINV): {
        u8 *n = fp + ip->a; Object *const d = *(Object **)n; if (unlikely(!d)) goto nre;
        if (unlikely(FLD(d, K.d_list, Array *) != NULL)) ENTER((Method *)ip->p, n);
        Method *m = FLD(d, K.d_method, Method *); if (unlikely(!m)) goto nre; u32 mode = (u32)FLD(d, K.d_impl, u64); if (unlikely(!mode)) { SAVE; mode = dlg_mode(t, d, m); }
        if (likely(mode == 1)) *(u8 **)n = FLD(d, K.d_target, u8 *) + (FLD(d, K.d_target, u8 *) ? m->thisadj : 0); else { n += 8; if (mode == 3) { SAVE; m = dlg_virtual(t, m, n); } }
        ENTER(m, n);
    }
    OP(MCAST): { // thân của Invoke: danh sách delegate thì gọi lần lượt; khung: tham số, i, [8], kết quả, tham số chuyển đi
        Method *const m = fr->m; const u32 as = m->argsize; Object *d = S(Object *, 0); Array *const l = FLD(d, K.d_list, Array *); i64 *const i = (i64 *)(fp + as); u8 *const out = fp + as + 16 + m->rsize;
        if (!l) { if (*i) goto mdone; memcpy(out, fp, as); } else { if (*i >= l->len) { mdone:; const u32 rs = m->rsize; u8 *r = fp + as + 16; fr--; t->fr = fr; ip = fr->ip; fp = fr->fp; if (rs == 8) S(u64, ip->d) = *(u64 *)r; else if (rs) memmove(fp + ip->d, r, rs); NEXT; } memcpy(out, fp, as); d = ARR(l, Object *)[*i]; *(Object **)out = d; }
        ++*i; ip->d = (i32)as + 16; u8 *n = out; Method *q = FLD(d, K.d_method, Method *); u32 mode = (u32)FLD(d, K.d_impl, u64); if (unlikely(!mode)) { SAVE; mode = dlg_mode(t, d, q); }
        if (FLD(d, K.d_list, Array *)) ENTER(m, n);
        if (mode == 1) *(u8 **)n = FLD(d, K.d_target, u8 *) + (FLD(d, K.d_target, u8 *) ? q->thisadj : 0); else { n += 8; if (mode == 3) { SAVE; q = dlg_virtual(t, q, n); } }
        ENTER(q, n);
    }
    OP(DLGNEXT): ip = fr->m->ins; GO;
    OP(ICBODY): { Method *const m = fr->m; u8 *const r = fp + m->argsize; SAVE; if (m->wrap >= 10) md_op(t, m, fp, r); else m->icall(t, fp, r);
        const u32 rs = m->rsize; const u8 st = m->ret->st; fr--; t->fr = fr; ip = fr->ip; fp = fr->fp;
        if (rs == 8) { if (st == S_IP) S(i64, ip->d) = *(i32 *)r; else if (st < S_I4) S(i32, ip->d) = st == S_I1 ? *(i8 *)r : st == S_U1 ? *r : st == S_I2 ? *(i16 *)r : *(u16 *)r; else S(u64, ip->d) = *(u64 *)r; } else if (rs) memmove(fp + ip->d, r, rs); NEXT; }
    OP(RET): fr--; t->fr = fr; ip = fr->ip; fp = fr->fp; NEXT;
    OP(RET8): { const u64 v = S(u64, ip->a); fr--; t->fr = fr; ip = fr->ip; fp = fr->fp; S(u64, ip->d) = v; NEXT; }
    OP(RETV): { u8 *const v = fp + ip->a; const u32 n = (u32)ip->b; fr--; t->fr = fr; ip = fr->ip; fp = fr->fp; memmove(fp + ip->d, v, n); NEXT; }
    OP(HOOK): { u64 v = 0; SAVE; if (!((ClrHook)ip->p)(t, fp, &v)) NEXT; fr--; t->fr = fr; ip = fr->ip; fp = fr->fp; S(u64, ip->d) = v; NEXT; } // xem com_hook
    OP(PXCK): { Object *const o = S(Object *, 0); if (unlikely(o && o->cls->proxy_of)) { if (t->px_skip == fr->m) { t->px_skip = NULL; NEXT; } Method *const w = px_method(fr->m); if (!w->ins) { SAVE; clr_prepare(t, w); } fr->m = w; ip = w->ins; GO; } NEXT; } // đầu phương thức của lớp MarshalByRefObject
    OP(PXNEW): { Method *const m = ip->p; SAVE; Object *const o = px_new(t, m->cls); S(Object *, ip->d) = o; S(Object *, ip->a) = o; ENTER(m, fp + ip->a); }
    OP(PXFLD): { Object *const o = S(Object *, ip->a); const bool far = o && o->cls->proxy_of; if (ip->d >= 0) S(Object *, ip->d) = far ? o : NULL; if (unlikely(far)) { SAVE; Object *const x = px_load(t, o, ip->p, ip->b == 0); if (ip->b == 2 && x->cls->proxy_of == NULL && !px_same(t, o, x)) clr_throw_new(t, "System", "InvalidOperationException", "Attempt to load field address from object in another domain."); S(Object *, ip->a) = x; } NEXT; }
    OP(PXFST): { Object *const o = S(Object *, ip->b); if (unlikely(o != NULL)) { SAVE; px_store(t, o, ip->p, S(Object *, ip->a)); } NEXT; }
    OP(NEWOBJ): { Method *const m = ip->p; Class *const c = m->cls; SAVE; Object *const o = likely(c->sc != 0xff && !c->has_final) ? gc_alloc(t, c, c->size, c->sc) : obj_new(t, c); S(Object *, ip->d) = o; S(Object *, ip->a) = o; ENTER(m, fp + ip->a); }
    OP(NEWALLOC): { Class *const c = ip->p; SAVE; S(Object *, ip->d) = likely(c->sc != 0xff && !c->has_final) ? gc_alloc(t, c, c->size, c->sc) : obj_new(t, c); NEXT; }
    OP(NEWARR): { Class *const c = ip->p; const i64 n = S(i64, ip->a); SAVE; const u64 sz = ARR_DATA + (u64)n * c->elem->vsize; if (likely((u64)n < 4096 && sz <= 1024)) { Array *const r = (Array *)gc_alloc(t, c, sz, gc_sizeclass(sz)); r->len = (i32)n; S(Array *, ip->d) = r; } else S(u8 *, ip->d) = new_array(t, c, n); NEXT; }
    OP(NEWMD): { Class *const c = ip->p; i32 n[64]; for (int i = 0; i < ip->b; i++) n[i] = S(i32, ip->a + 8 * i); SAVE; i32 ln[32], lo[32]; const bool two = ip->b == 2 * c->rank; for (int i = 0; i < c->rank; i++) { ln[i] = n[two ? 2 * i + 1 : i]; lo[i] = two ? n[2 * i] : 0; } S(Array *, ip->d) = arr_new_md(t, c, ln, lo); NEXT; }
    OP(NEWDLG): { SAVE; Object *const o = S(Object *, ip->a); Method *m = S(Method *, ip->b); if (unlikely(o && m->flags & M_ABSTRACT)) m = vt_find(o->cls, m); if (unlikely(!o)) dlg_null(t, ip->p, m); S(Object *, ip->d) = dlg_new(t, ip->p, o, m); NEXT; }
    OP(BOX): { Class *const c = ip->p; SAVE; S(Object *, ip->d) = obj_box(t, c, fp + ip->a); NEXT; }
    OP(UNBOX): { Object *const o = S(Object *, ip->a); if (unlikely(!o)) goto nre; Class *const c = ip->p; if (unlikely(o->cls != c) && !unbox_ok(o, c)) { SAVE; throw_cast(t, o->cls, c); } S(u8 *, ip->d) = (u8 *)o + OBJ_HDR; NEXT; }
    OP(UNBOXN): { Object *const o = S(Object *, ip->a); SAVE; unbox_nullable(t, ip->p, o, fp + ip->d); NEXT; }
    OP(CAST): { Object *const o = S(Object *, ip->a); if (o) { CastCache *const k = ip->p; Class *const c = o->cls; if (c != k->to && c != atomic_load_explicit(&k->yes, memory_order_relaxed) && !cast_slow(k, c)) { SAVE; if (c->proxy_of ? !px_has(t, o, k->to) : !cls_is_com(c) || !com_has(t, o, k->to)) throw_cast(t, c, k->to); } } S(Object *, ip->d) = o; NEXT; }
    OP(ISINST): { Object *o = S(Object *, ip->a); if (o) { CastCache *const k = ip->p; Class *const c = o->cls; if (c != k->to && c != atomic_load_explicit(&k->yes, memory_order_relaxed) && !cast_slow(k, c)) { SAVE; if (c->proxy_of ? !px_has(t, o, k->to) : !cls_is_com(c) || !com_has(t, o, k->to)) o = NULL; } } S(Object *, ip->d) = o; NEXT; }
    OP(LDFTNV): { Object *const o = S(Object *, ip->a); if (unlikely(!o)) goto nre; SAVE; Method *m = vt_find(o->cls, ip->p); if (!m) bad_call(t, ip->p); S(Method *, ip->d) = m; NEXT; }
    OP(DCINIT): { Class *const c = ip->p; if (t->dom || atomic_load_explicit(&c->init, memory_order_acquire) != 2) { SAVE; cls_init(t, c); } NEXT; } // lớp của mscorlib khi có thể có nhiều AppDomain
    OP(CINIT): { Class *const c = ip->p; if (atomic_load_explicit(&c->init, memory_order_acquire) != 2) { SAVE; cls_init(t, c); } if (atomic_load_explicit(&c->init, memory_order_acquire) == 2 && !fr->m->jcode) __atomic_store_n(&ip->h, table[OP_NOP], __ATOMIC_RELAXED); NEXT; }
    OP(ZEROM): { BASE(p) memset(p, 0, (u32)ip->b); NEXT; }
    OP(CPBLK): { const u32 n = S(u32, ip->d); u8 *const x = S(u8 *, ip->a), *const y = S(u8 *, ip->b); if (n) { if (!x || !y) goto nre; memmove(x, y, n); } NEXT; }
    OP(INITBLK): { const u32 n = S(u32, ip->d); u8 *const x = S(u8 *, ip->a); if (n) { if (!x) goto nre; memset(x, S(u8, ip->b), n); } NEXT; }
    OP(LOCALLOC): { const u64 n = (S(u64, ip->a) + 15) & ~15ull; if (unlikely(n > (u64)(t->asp_end - fr->asp))) overflow(t); memset(fr->asp, 0, n); S(u8 *, ip->d) = fr->asp; fr->asp += n; NEXT; }
    OP(NULLCK): if (unlikely(!S(u64, ip->a))) goto nre; NEXT;
    OP(FENCE): if (ip->b) atomic_thread_fence(memory_order_release); else atomic_thread_fence(memory_order_seq_cst); NEXT; // b: chỉ cần thứ tự giữa các lệnh ghi
    OP(THROW): { Object *const o = S(Object *, ip->a); SAVE; if (!o) throw_nre(t); clr_throw(t, o); }
    OP(RETHROW): { SAVE; extern _Noreturn void clr_rethrow(ClrThread *, Object *); clr_rethrow(t, S(Object *, ip->a)); }
    OP(FINCALL): S(const Ins *, ip->a) = ip + 1; ip = ip->p; GO;
    OP(ENDFIN): { Ins *const to = S(Ins *, ip->a); if (likely(to)) { ip = to; GO; } SAVE; extern _Noreturn void unwind_resume(ClrThread *, u64 *); unwind_resume(t, &S(u64, ip->a)); }
    OP(ENDFILTER): { const u32 v = S(u32, ip->a); fr--; t->fr = fr; ip = fr->ip; fp = fr->fp; S(u64, 0) = v; NEXT; }
    OP(SYNCENTER): SAVE; sync_obj(t, ip->p, fp, true); NEXT; OP(SYNCEXIT): SAVE; sync_obj(t, ip->p, fp, false); NEXT;
    OP(NOACC): SAVE; no_access(t, ip->p); NEXT;
    OP(BADCALL): SAVE; bad_call(t, ip->p); NEXT;
    OP(MKREF): { u8 *const p = S(u8 *, ip->a); const i32 d = ip->d; Class *const c = ip->p; SAVE; Object *ty = type_object(t, c); memset(fp + d, 0, K.typedref->vsize); S(Class *, d + (i32)cls_field(K.typedref, "type")->offset) = c; S(u8 *, d + (i32)cls_field(K.typedref, "Value")->offset) = p; S(Class *, d + (i32)cls_field(K.typedref, "Type")->offset) = c; (void)ty; NEXT; }
    OP(REFANYV): { Class *const c = S(Class *, ip->a + (i32)cls_field(K.typedref, "type")->offset); if (c != ip->p) { SAVE; clr_throw_new(t, "System", "InvalidCastException", NULL); } S(u8 *, ip->d) = S(u8 *, ip->a + (i32)cls_field(K.typedref, "Value")->offset); NEXT; }
    OP(REFANYT): S(Class *, ip->d) = S(Class *, ip->a + (i32)cls_field(K.typedref, "type")->offset); NEXT;

    // ---- hàm hay gọi ----
    OP(SQRTD): S(double, ip->d) = sqrt(S(double, ip->a)); NEXT; OP(ABSD): S(double, ip->d) = fabs(S(double, ip->a)); NEXT; OP(ABSF): S(float, ip->d) = fabsf(S(float, ip->a)); NEXT; OP(ABS4): NEXT;
    OP(MIN4): { const i32 x = S(i32, ip->a), y = S(i32, ip->b); S(i32, ip->d) = x < y ? x : y; NEXT; } OP(MAX4): { const i32 x = S(i32, ip->a), y = S(i32, ip->b); S(i32, ip->d) = x > y ? x : y; NEXT; }
    OP(FLOORD): S(double, ip->d) = floor(S(double, ip->a)); NEXT; OP(CEILD): S(double, ip->d) = ceil(S(double, ip->a)); NEXT;
    OP(HASHOBJ): OP(REFEQ): OP(MEMCLS): OP(LDFE4): OP(LDFE8): OP(INCBR): OP(LISTGET): NEXT;
    OP(ABORTCK): if (unlikely(atomic_load_explicit(&t->aborting, memory_order_relaxed))) { SAVE; clr_throw_new(t, "System.Threading", "ThreadAbortException", NULL); } NEXT;
    OP(HOT): { if (unlikely(atomic_load_explicit(&t->pend, memory_order_relaxed))) { SAVE; clr_pend(t); } Method *const m = fr->m; if (unlikely(++m->hot >= (u32)ip->a) && clr_jit_on && !m->jbad && !m->jcode) { LOCKED(); const bool ok = clr_jit_compile(m); UNLOCK(); if (ok) GO; } NEXT; }
    OP(TAIL): { // gọi đuôi: chép tham số về đầu khung rồi thay khung. a: chỗ tham số, b: op của lời gọi ngay sau
        const Ins *const q = ip + 1; u8 *const n = fp + ip->a; Method *m = q->p; SAVE;
        if (ip->b == OP_CALLPTR) { m = S(Method *, q->b); if (unlikely(!m)) goto nre; }
        else if (ip->b != OP_CALL) { Object *const o = *(Object **)n; if (unlikely(!o)) NEXT; if (ip->b == OP_CALLV) m = o->cls->vt[q->b]; else if (ip->b == OP_CALLC) m = cache_find(t, q->p, o); if (ip->b != OP_CALLN) *(u64 *)n += m->thisadj; }
        if (unlikely(!__atomic_load_n(&m->ins, __ATOMIC_ACQUIRE))) clr_prepare(t, m); if (unlikely(fp + m->frame > send)) overflow(t);
        memmove(fp, n, m->argsize); fr->m = m; fr->asp = fr[-1].asp; ip = m->ins; SAVE; if (m->zsize) zero_area(fp + m->zoff, m->zsize); GO; }
    OP(JIT): { // chạy mã máy tới khi nó nhường: bit 0 = 1 là chạy bản gốc của Ins đó
        atomic_thread_fence(memory_order_acquire); // đã thấy op JIT thì phải thấy cả jent, jorig và mã máy
        u64 r = clr_jit_go(t, fr, fp, clr_jit_entry(fr->m, ip)); fr = t->fr; fp = fr->fp; ip = (Ins *)(r & ~1ull);
        if (unlikely(atomic_load_explicit(&t->park_req, memory_order_relaxed))) { extern void gc_park_now(ClrThread *); gc_park_now(t); }
        if (unlikely(clr_jit_prof)) clr_jit_count(fr->m, ip, r & 1);
        if (r & 1) goto *(base_label + (i32)fr->m->jorig[ip - fr->m->ins]); GO; }
    OP(XADD4): { BASE(p) S(u32, ip->d) = __atomic_add_fetch((u32 *)p, S(u32, ip->b), __ATOMIC_SEQ_CST); LOCKDMB; NEXT; } OP(XADD8): { BASE(p) S(u64, ip->d) = __atomic_add_fetch((u64 *)p, S(u64, ip->b), __ATOMIC_SEQ_CST); LOCKDMB; NEXT; }
    OP(XCHG4): { BASE(p) S(u32, ip->d) = __atomic_exchange_n((u32 *)p, S(u32, ip->b), __ATOMIC_SEQ_CST); LOCKDMB; NEXT; } OP(XCHG8): { BASE(p) S(u64, ip->d) = __atomic_exchange_n((u64 *)p, S(u64, ip->b), __ATOMIC_SEQ_CST); LOCKDMB; NEXT; }
    OP(CMPXCHG4): { BASE(p) u32 e = S(u32, (i32)ip->i); __atomic_compare_exchange_n((u32 *)p, &e, S(u32, ip->b), false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST); LOCKDMB; S(u32, ip->d) = e; NEXT; }
    OP(CMPXCHG8): { BASE(p) u64 e = S(u64, (i32)ip->i); __atomic_compare_exchange_n((u64 *)p, &e, S(u64, ip->b), false, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST); LOCKDMB; S(u64, ip->d) = e; NEXT; }
    OP(GETTYPE): { Object *const o = S(Object *, ip->a); if (unlikely(!o)) goto nre; SAVE; S(Object *, ip->d) = likely(o->cls->type_obj != NULL) ? o->cls->type_obj : type_object(t, o->cls); NEXT; }
    // ---- cặp gộp: làm lệnh đầu rồi nhảy thẳng vào thân lệnh sau (ip đã chỉ đúng lệnh sau nên ngoại lệ vẫn đúng chỗ) ----
#define B_MOV4 S(u32, ip->d) = S(u32, ip->a);
#define B_MOV8 S(u64, ip->d) = S(u64, ip->a);
#define B_MOV_U1 S(i32, ip->d) = S(u8, ip->a);
#define B_LDC4 S(i32, ip->d) = ip->a;
#define B_LEA S(u8 *, ip->d) = fp + ip->a;
#define B_ADD4 S(u32, ip->d) = S(u32, ip->a) + S(u32, ip->b);
#define B_ADD4I S(u32, ip->d) = S(u32, ip->a) + (u32)ip->b;
#define B_XOR4 S(u32, ip->d) = S(u32, ip->a) ^ S(u32, ip->b);
#define B_SHR4I S(i32, ip->d) = S(i32, ip->a) >> (ip->b & 31);
#define B_MUL8I S(u64, ip->d) = S(u64, ip->a) * (u64)ip->b;
#define B_SX48 S(i64, ip->d) = S(i32, ip->a);
#define B_CEQ4I S(i32, ip->d) = S(i32, ip->a) == ip->b;
#define B_CGT4 S(i32, ip->d) = S(i32, ip->a) > S(i32, ip->b);
#define B_CGTU8I S(i32, ip->d) = S(u64, ip->a) > (u64)(i64)ip->b;
#define B_MULD S(double, ip->d) = S(double, ip->a) * S(double, ip->b);
#define B_ADDD S(double, ip->d) = S(double, ip->a) + S(double, ip->b);
#define B_LD4 BASE(p) S(u32, ip->d) = *(u32 *)(p + ip->b);
#define B_LD8 BASE(p) S(u64, ip->d) = *(u64 *)(p + ip->b);
#define B_LDELEMA ELEM S(u8 *, ip->d) = r->data + k * ip->u;
#define B_LDE_U1 ELEM S(i32, ip->d) = r->data[k];
#define B_LDE4 ELEM S(u32, ip->d) = ((u32 *)r->data)[k];
#define B_STE1 SELEM r->data[k] = S(u8, ip->b);
#define B_STRCH const u32 k = S(u32, ip->b); BASE(q) String *const r = (String *)q; if (unlikely(k >= (u32)r->len)) goto oor; S(i32, ip->d) = r->ch[k];
#define FUSED(a_, b_) OP(F_##a_##_##b_): { B_##a_ } ip++; goto L_##b_;
    CLR_FUSED(FUSED)
    // cuối vòng lặp: đích là OP_HOT, chỉ cần ngó yêu cầu dừng rồi vào thẳng thân vòng
#define LOOP(q_) do { ip = (q_)->p; if (likely(!atomic_load_explicit(&t->pend, memory_order_relaxed))) ip++; GO; } while (0)
    OP(F_ADDBLT): { const i32 x = (i32)(S(u32, ip->a) + (u32)ip->b); S(i32, ip->d) = x; if (x < S(i32, ip[1].b)) LOOP(ip + 1); ip++; NEXT; }
    OP(F_ADDBLTI): { const i32 x = (i32)(S(u32, ip->a) + (u32)ip->b); S(i32, ip->d) = x; if (x < ip[1].b) LOOP(ip + 1); ip++; NEXT; }
    OP(F_ADDLENBLT): { const i32 x = (i32)(S(u32, ip->a) + (u32)ip->b); S(i32, ip->d) = x; ip++; BASE(p) const i32 n = *(i32 *)(p + 16); S(i32, ip->d) = n; if (x < n) LOOP(ip + 1); ip++; NEXT; }
    OP(F_LENBLT): { BASE(p) const i32 n = *(i32 *)(p + 16); S(i32, ip->d) = n; ip++; if (S(i32, ip->a) < n) { ip = ip->p; GO; } NEXT; }
nre: SAVE; throw_hw(t, "NullReferenceException", 0xC0000005u);
oor: SAVE; throw_oor(t);
    L_EXIT: SAVE; return;
}
extern void trans_setup(void);
// VIGIL_CLR_PROF=1: lấy mẫu phương thức .NET đang chạy theo thời gian CPU, in 50 phương thức nặng nhất lúc thoát
static Method *samples[1 << 16]; static _Atomic u32 nsample; static bool prof_on;
static void on_prof(int sig) { (void)sig; ClrThread *t = clr_self; if (!t || !t->fr) return; const u32 i = atomic_fetch_add(&nsample, 1); if (i < 1 << 16) samples[i] = t->fr->m; }
static int ptr_cmp(const void *a, const void *b) { const u64 x = *(const u64 *)a, y = *(const u64 *)b; return x < y ? -1 : x > y; }
void clr_prof_report(void); void clr_prof_report(void) {
    if (!prof_on) return;
    signal(SIGPROF, SIG_IGN); u32 n = atomic_load(&nsample); if (n > 1 << 16) n = 1 << 16; qsort(samples, n, sizeof *samples, ptr_cmp);
    fprintf(stderr, "vigil-clr: %u mẫu\n", n);
    for (int k = 0; k < 50; k++) { u32 best = 0, at = 0; for (u32 i = 0; i < n;) { u32 e = i; while (e < n && samples[e] == samples[i]) e++; if (samples[i] && e - i > best) best = e - i, at = i; i = e; } if (!best) break; Method *m = samples[at]; char b[600]; fprintf(stderr, "%6.2f%%  %s.%s\n", 100.0 * best / n, m->cls ? cls_fullname(m->cls, b, sizeof b, 0) : "", m->name); memset(samples + at, 0, best * sizeof *samples); }
}
void exec_setup(void) {
    if (getenv("VIGIL_CLR_PROF")) { prof_on = true; struct sigaction a = { .sa_handler = on_prof, .sa_flags = SA_RESTART }; sigemptyset(&a.sa_mask); sigaction(SIGPROF, &a, NULL); struct itimerval v = { { 0, 1000 }, { 0, 1000 } }; setitimer(ITIMER_PROF, &v, NULL); }
    trans_setup();
    clr_interp(NULL, NULL); clr_jit_init();
    entry_code[0].h = op_table[OP_NOP]; entry_code[1].h = op_table[OP_COUNT]; entry_method.ins = entry_code; entry_method.frame = 64; entry_method.name = ""; entry_method.nins = 2;
}

// ---- gọi từ C ----
static void act_begin(ClrThread *t, Act *k) { k->prev = t->act; k->exc = NULL; k->catch_all = 0; Cpu *c = t->cpu; if (c) { memcpy(k->r, c->r, sizeof k->r); k->rip = c->rip; k->in_api = atomic_load_explicit(&c->in_api, memory_order_relaxed); k->gframes = self ? self->frames : NULL; } }
static void act_restore(ClrThread *t, Act *k) { Cpu *c = t->cpu; if (c) { memcpy(c->r, k->r, sizeof k->r); c->rip = k->rip; atomic_store(&c->in_api, k->in_api); if (self) self->frames = k->gframes; } if (atomic_load(&t->native)) gc_enter(t); }
static __attribute__((noinline)) Object *invoke(ClrThread *t, Method *m, const u64 *args, void *ret, bool catch_all) {
    Act k; Frame *const was = t->fr; act_begin(t, &k); k.catch_all = catch_all;
    mth_sig(m); if (clr_pending_type_error()) clr_throw_type_error(t);
    u8 *base = was ? was->fp + was->m->frame : t->stack; base = (u8 *)(((u64)base + 15) & ~15ull);
    if (!t->cstk) { pthread_attr_t at; void *lo = NULL; size_t sz = 0; if (!pthread_getattr_np(pthread_self(), &at)) { pthread_attr_getstack(&at, &lo, &sz); pthread_attr_destroy(&at); } t->cstk = lo && sz ? (u8 *)lo + (sz > 1 << 20 ? 192 << 10 : sz / 4) : (u8 *)1; }
    Frame *const f = was ? was + 1 : t->frames + 1;
    if ((u8 *)__builtin_frame_address(0) < t->cstk) overflow(t); // lồng quá sâu qua mã C
    if (base + m->argsize + m->rsize + 65536 > t->stack_end || f + 4 >= t->frames_end) overflow(t);
    memcpy(base, args, m->argsize);
    *f = (Frame){ &entry_method, entry_code, base, was ? was->asp : t->asp0, NULL }; k.base = f;
    t->act = &k; t->fr = f;
    if (!sigsetjmp(k.jb, 0)) {
        // khung giả bao cả vùng tham số trong lúc dịch
        if (!m->ins) { Method tmp = entry_method; tmp.frame = m->argsize + 64; f->m = &tmp; clr_prepare(t, m); f->m = &entry_method; }
        if (m->cls->has_cctor && !m->cls->before_field_init) cls_init(t, m->cls);
        f[1] = (Frame){ m, m->ins, base, f->asp, NULL }; t->fr = f + 1; if (base + m->frame > t->stack_end) overflow(t);
        if (m->zsize) memset(base + m->zoff, 0, m->zsize);
    } else { act_restore(t, &k); if (k.exc) { t->act = k.prev; t->fr = was; return k.exc; } }
    clr_interp(t, f);
    if (ret && m->rsize) { const u8 st = m->ret->st; if (st == S_IP) *(i64 *)ret = *(i32 *)base; else if (st < S_I4) *(i32 *)ret = st == S_I1 ? *(i8 *)base : st == S_U1 ? *base : st == S_I2 ? *(i16 *)base : *(u16 *)base; else memcpy(ret, base, m->rsize); }
    t->act = k.prev; t->fr = was;
    return NULL;
}
void clr_invoke(ClrThread *t, Method *m, const u64 *args, void *ret) { invoke(t, m, args, ret, false); }
Object *clr_invoke_catch(ClrThread *t, Method *m, const u64 *args, void *ret) { return invoke(t, m, args, ret, true); }

// ---- ngoại lệ ----
static _Noreturn void land(ClrThread *t, Frame *f, Object *caught) { // chạy tiếp ở khung f (đã đặt ip), trong Act chứa nó
    while (t->act && t->act->base > f) t->act = t->act->prev;
    Act *k = t->act; if (!k) die("clr: mất khung ngoài cùng");
    if (caught) k->exc = caught; else t->fr = f;
    siglongjmp(k->jb, 1);
}
static __attribute__((noinline)) bool run_filter(ClrThread *t, Frame *f, const Clause *c, Object *exc) { // trên bản sao của khung f, đặt trên đỉnh ngăn xếp
    Act k; Frame *const was = t->fr; act_begin(t, &k); k.catch_all = 1; Method *m = f->m; const u32 n = m->frame;
    u8 *base = (u8 *)(((u64)(was->fp + was->m->frame) + 15) & ~15ull); Frame *g = was + 1; if (base + 2 * n + 65536 > t->stack_end) return false;
    *g = (Frame){ &entry_method, entry_code, base, was->asp, NULL }; k.base = g; bool yes = false; u8 *copy = base + 64;
    memcpy(copy, f->fp, n); *(Object **)(copy + c->xoff) = exc;
    g[1] = (Frame){ m, m->ins + c->filter, copy, g->asp, NULL }; t->act = &k; t->fr = g + 1;
    if (!sigsetjmp(k.jb, 0)) goto go;
    act_restore(t, &k); if (k.exc) goto out;
go: clr_interp(t, g); yes = *(u32 *)base != 0; { const u64 room = f < was ? (u64)(f[1].fp - f->fp) : n; memcpy(f->fp, copy, room < n ? room : n); } // khung được gọi bắt đầu ngay trong vùng tham số của khung này: finally của nó còn cần các tham số đó
out: t->act = k.prev; t->fr = was; return yes;
}
static _Noreturn void unwind(ClrThread *t, Object *exc, Frame *to, int cl, int from) { // bước hai: chạy finally, bỏ khung, tới handler
    t->unw_exc = exc;
    for (Frame *f = t->fr;; f--, from = 0) {
        Method *m = f->m; const u32 at = (u32)(f->ip - m->ins);
        if (f == to && cl < 0) land(t, f, exc); // khung giả của clr_invoke_catch
        for (int i = from; i < (int)m->ncl; i++) {
            const Clause *c = &m->cl[i];
            if (f == to && i == cl) { FLD(f->fp, c->slot, Object *) = exc; FLD(f->fp, c->xoff, Object *) = exc; f->ip = m->ins + c->handler; t->unw_exc = NULL; land(t, f, NULL); }
            if (c->kind >= 2 && at >= c->from && at < c->to) { u64 *s = (u64 *)(f->fp + c->slot); s[0] = 0; s[1] = (u64)exc; s[2] = (u64)to; s[3] = (u64)(u32)cl << 32 | (u32)(i + 1); f->ip = m->ins + c->handler; land(t, f, NULL); }
        }
        if (m->iflags & MI_SYNC && m->cls) { t->fr = f; if (f->ip > m->ins + clr_jit_on && f->ip[0].h != op_table[OP_SYNCEXIT]) { t->fr = f - 1; sync_obj(t, m, f->fp, false); } }
    }
}
_Noreturn void unwind_resume(ClrThread *t, u64 *s);
_Noreturn void unwind_resume(ClrThread *t, u64 *s) {
    // khung giữ nguyên ip của lệnh endfinally: các mệnh đề còn lại xét theo vị trí handler, vốn nằm trong cùng những khối bao ngoài
    unwind(t, (Object *)s[1], (Frame *)s[2], (int)(s[3] >> 32), (int)(u32)s[3]);
}
static void trace_put(ClrThread *t, Object *exc, Method *m, u32 il) {
    if (m->cls->is_dlg) return; // Invoke của delegate không có mặt trong vết của Windows
    Array *a = FLD(exc, K.x_trace, Array *); if (a && a->o.cls->kind != K_SZARRAY) return;
    static Class *ac; if (!ac) ac = cls_array(PTR32 ? K.i8 : K.i);
    i32 n = 0; if (a) { while (n < a->len && ARR(a, u64)[n]) n += 2; }
    if (!a || n + 2 > a->len) { if (n > 4000) return; t->unw_exc = exc; Array *b = arr_new(t, ac, n ? n * 2 : 16); if (a) memcpy(b->data, a->data, (size_t)n * 8); a = b; FLD(exc, K.x_trace, Array *) = a; }
    ARR(a, u64)[n + 1] = il; ARR(a, u64)[n] = (u64)m;
}
bool frame_step(Method *m, u32 at, u32 *in, Method **who, u32 *il) { // kể lần lượt các thân nội tuyến chứa lệnh `at` của m, từ trong ra, cuối cùng là chính m. *in bắt đầu từ ~0
    if (!*in) return false;
    do { if (*in == ~0u) { *il = m->ilmap && at < m->nins ? m->ilmap[at] : 0; *in = m->inmap && at < m->nins ? m->inmap[at] : 0; } else { *il = m->inl[*in].il; *in = m->inl[*in].up; } *who = *in ? m->inl[*in].m : m; } while (*in && (*who)->im->sys); // thư viện hệ thống trên Windows đã tối ưu sẵn, hàm nhỏ không có mặt trong vết
    return true;
}
static void trace_add(ClrThread *t, Object *exc, const Frame *f) {
    Method *m = f->m, *w; if (!m->cls || !cls_is(exc->cls, K.exception)) return;
    u32 in = ~0u, il; const u32 at = (u32)(f->ip - m->ins); while (frame_step(m, at, &in, &w, &il)) trace_put(t, exc, w, il);
}
static void trace_again(Object *exc, const Frame *f) { // `throw;`: như .NET Framework, khung ném lại giữ nguyên chỗ nhưng mang vị trí của lệnh ném lại
    Array *a = FLD(exc, K.x_trace, Array *); Method *m = f->m; if (!a || a->o.cls->kind != K_SZARRAY) return;
    i32 n = 0; while (n < a->len && ARR(a, u64)[n]) n += 2; const u32 at = (u32)(f->ip - m->ins);
    if (n && ARR(a, Method *)[n - 2] == m && m->ilmap && at < m->nins) ARR(a, u64)[n - 1] = m->ilmap[at];
}
static bool image_wraps(ClrThread *t, Image *im) { // RuntimeCompatibilityAttribute(WrapNonExceptionThrows = true) trên assembly
    im = dyn_home(im); if (!im) return false; if (im->wraps) return im->wraps == 2; u32 cp = 1 << 5 | 14; Image *ai = im; if (im->dyn) { extern bool dyn_attr_parent(Object *, Image **, u32 *); dyn_attr_parent(assembly_object(t, im), &ai, &cp); }
    const int k = cls_custom_attr(ai, cp, "System.Runtime.CompilerServices", "RuntimeCompatibilityAttribute"); u32 n = 0; const u8 *p = k ? md_blob(ai, md(ai, T_CUSTOMATTR, (u32)k, 2), &n) : NULL; const bool y = p && n >= 30 && p[5] == 2 && p[6] == 22 && !memcmp(p + 7, "WrapNonExceptionThrows", 22) && p[29]; if (!im->dyn) im->wraps = y ? 2 : 1; return y;
}
static _Noreturn void throw_at(ClrThread *t, Object *exc, bool again) {
    if (!t->fr) clr_unhandled(t, exc);
    if (++t->depth > 200) die("clr: ngoại lệ lồng quá sâu (%s)", exc->cls->name);
    t->unw_exc = exc;
    // Ném thứ không phải Exception (C++/CLI, IL): assembly có RuntimeCompatibility(WrapNonExceptionThrows = true), tức mọi assembly C#, chỉ thấy RuntimeWrappedException; assembly khác thấy đúng vật đã ném
    static Class *rw; if (!rw) rw = cls_get("System.Runtime.CompilerServices", "RuntimeWrappedException"); Object *volatile bare = NULL;
    if (!cls_is(exc->cls, K.exception)) { bare = exc; Object *volatile w = obj_new(t, rw); Method *k = cls_method(rw, ".ctor", 1); clr_invoke(t, k, (u64[]){ (u64)w, (u64)bare }, NULL); t->unw_exc = exc = w; again = false; }
    else if (exc->cls == rw) bare = FLD(exc, fld_off(rw, "m_wrappedException"), Object *);
    const bool isx = true; bool first = true;
    if (isx && !again) { FLD(exc, K.x_trace, Object *) = NULL; }
    Act *act = t->act;
    for (Frame *f = t->fr; f > t->frames; f--) {
        Method *m = f->m;
        if (act && f == act->base) { if (act->catch_all) { t->depth = 0; unwind(t, exc, f, -1, 0); } act = act->prev; continue; }
        if (!m->cls) continue;
        if (isx) { if (again && first) trace_again(exc, f); else trace_add(t, exc, f); }
        first = false; const u32 at = (u32)(f->ip - m->ins);
        for (u32 i = 0; i < m->ncl; i++) {
            const Clause *c = &m->cl[i]; if (c->kind > 1 || at < c->from || at >= c->to) continue;
            Object *const x = unlikely(bare != NULL) && !image_wraps(t, m->im) ? bare : exc;
            if (c->kind == 0 ? cls_isinst(x->cls, c->cls) : run_filter(t, f, c, x)) { t->depth = 0; unwind(t, x, f, (int)i, 0); }
        }
    }
    clr_unhandled(t, exc);
}
void clr_throw(ClrThread *t, Object *exc) { if (t->hw_exc == exc) t->hw_exc = NULL; throw_at(t, exc, false); }
_Noreturn void throw_hard(ClrThread *t, Object *exc, u32 code); _Noreturn void throw_hard(ClrThread *t, Object *exc, u32 code) { t->hw_exc = exc; t->hw_code = code; throw_at(t, exc, false); }
_Noreturn void clr_rethrow(ClrThread *t, Object *exc);
_Noreturn void clr_rethrow(ClrThread *t, Object *exc) { throw_at(t, exc, true); }
Object *clr_exc_new(ClrThread *t, const char *ns, const char *name, const char *msg) {
    Class *c = cls_get(ns, name); Object *volatile o = NULL; Object *volatile s = msg ? &str_utf8(t, msg)->o : NULL;
    if (!K.exception) die("clr: %s trước khi khởi động xong: %s", name, msg ? msg : "");
    o = obj_new(t, c); Method *m = NULL; cls_members(c);
    for (u32 i = 0; i < c->nmethods; i++) { Method *x = &c->methods[i]; if (strcmp(x->name, ".ctor")) continue; mth_sig(x); if (msg ? x->nparams == 1 && x->params[0] == K.string : x->nparams == 0) m = x; }
    if (!m) die("clr: %s không có ctor cần dùng", name);
    clr_invoke(t, m, (u64[]){ (u64)o, (u64)s }, NULL);
    static const char lead[] = "Could not load file or assembly '"; if (msg && !strcmp(name, "FileNotFoundException") && !strncmp(msg, lead, sizeof lead - 1)) { // FileName: tên assembly hay tệp không thấy
        const char *q = msg + sizeof lead - 1, *e = strstr(q, "' or one of its"); if (e) { String *f = str_utf8n(t, q, e - q); FLD(o, fld_off(c, "<FileName>k__BackingField"), String *) = f; } }
    return o;
}
void clr_throw_new(ClrThread *t, const char *ns, const char *name, const char *fmt, ...) {
    char b[2048]; if (fmt) { va_list v; va_start(v, fmt); vsnprintf(b, sizeof b, fmt, v); va_end(v); }
    if (clr_trace) { fprintf(stderr, "vigil-clr: ném %s: %s\n", name, fmt ? b : ""); }
    static __thread int nest; if (nest++ > 20) die("clr: lỗi khi tạo %s: %s", name, fmt ? b : "");
    Object *o = clr_exc_new(t, ns, name, fmt ? b : NULL); nest = 0; clr_throw(t, o);
}
void throw_nre(ClrThread *t) { clr_throw_new(t, "System", "NullReferenceException", NULL); }
void throw_oor(ClrThread *t) { clr_throw_new(t, "System", "IndexOutOfRangeException", NULL); }
void throw_argnull(ClrThread *t, const char *p) { Object *o = clr_exc_new(t, "System", "ArgumentNullException", p); clr_throw(t, o); }
void throw_argp(ClrThread *t, const char *param, const char *msg) {
    Class *c = cls_get("System", "ArgumentException"); Object *volatile o = obj_new(t, c); Object *volatile m = &str_utf8(t, msg)->o; Object *volatile p = &str_utf8(t, param)->o; cls_members(c);
    for (u32 i = 0; i < c->nmethods; i++) { Method *k = &c->methods[i]; mth_sig(k); if (!strcmp(k->name, ".ctor") && k->nparams == 2 && k->params[1] == K.string) clr_invoke(t, k, (u64[]){ (u64)o, (u64)m, (u64)p }, NULL); }
    clr_throw(t, o);
}
void throw_range(ClrThread *t, const char *param, const char *msg) {
    Class *c = cls_get("System", "ArgumentOutOfRangeException"); Object *volatile o = obj_new(t, c); Object *volatile a = &str_utf8(t, param)->o; Object *volatile b = &str_utf8(t, msg)->o; cls_members(c);
    for (u32 i = 0; i < c->nmethods; i++) { Method *m = &c->methods[i]; mth_sig(m); if (!strcmp(m->name, ".ctor") && m->nparams == 2 && m->params[0] == K.string && m->params[1] == K.string) clr_invoke(t, m, (u64[]){ (u64)o, (u64)a, (u64)b }, NULL); }
    clr_throw(t, o);
}
void throw_arg(ClrThread *t, const char *msg) { clr_throw_new(t, "System", "ArgumentException", "%s", msg); }
void throw_cast(ClrThread *t, Class *from, Class *to) { char a[700], b[700]; clr_throw_new(t, "System", "InvalidCastException", to->is_vt ? "Specified cast is not valid." : "Unable to cast object of type '%s' to type '%s'.", cls_fullname(from, a, sizeof a, 1), cls_fullname(to, b, sizeof b, 1)); }

// ---- cctor ----
static pthread_mutex_t init_lock = PTHREAD_MUTEX_INITIALIZER; static pthread_cond_t init_cv = PTHREAD_COND_INITIALIZER;
static Class *waiting_on[4096]; // theo số luồng: đang chờ cctor của lớp nào
void cls_init(ClrThread *t, Class *c) {
    c = dom_here(t, c);
    if (likely(atomic_load_explicit(&c->init, memory_order_acquire) == 2)) return;
    cls_members(c); cls_statics(c);
    if (!c->has_cctor || c->is_open) { atomic_store(&c->init, 2); return; }
    pthread_mutex_lock(&init_lock);
    while (atomic_load(&c->init) == 1) {
        if (atomic_load(&c->init_owner) == t->tid) { pthread_mutex_unlock(&init_lock); return; }
        // luồng kia lại đang chờ lớp của mình: cho qua, như CLR
        u32 o = atomic_load(&c->init_owner); bool loop = false; for (int i = 0; i < 64 && o; i++) { Class *w = waiting_on[o & 4095]; if (!w) break; o = atomic_load(&w->init) == 1 ? atomic_load(&w->init_owner) : 0; if (o == t->tid) { loop = true; break; } }
        if (loop) { pthread_mutex_unlock(&init_lock); return; }
        waiting_on[t->tid & 4095] = c; gc_leave(t); pthread_cond_wait(&init_cv, &init_lock); waiting_on[t->tid & 4095] = NULL; pthread_mutex_unlock(&init_lock); gc_enter(t); pthread_mutex_lock(&init_lock);
    }
    if (atomic_load(&c->init) == 0) {
        atomic_store(&c->init_owner, t->tid); atomic_store(&c->init, 1); pthread_mutex_unlock(&init_lock);
        Object *volatile x = clr_invoke_catch(t, c->cctor, NULL, NULL);
        if (x && !strcmp(x->cls->name, "ThreadAbortException")) { pthread_mutex_lock(&init_lock); atomic_store(&c->init, 0); atomic_store(&c->init_owner, 0); pthread_cond_broadcast(&init_cv); pthread_mutex_unlock(&init_lock); clr_throw(t, x); } // bị huỷ giữa chừng không làm hỏng lớp
        if (x) { // TypeInitializationException, giữ lại để ném mỗi lần sau
            Class *k = cls_get("System", "TypeInitializationException"); char b[700]; if (c->nest) snprintf(b, sizeof b, "%s", c->name); else snprintf(b, sizeof b, "%s%s%s", c->ns ? c->ns : "", c->ns && *c->ns ? "." : "", c->name); Object *volatile s = &str_utf8(t, b)->o; Object *volatile e = obj_new(t, k); // như Windows: kiểu lồng chỉ có tên ngắn, generic không kèm tham số
            Method *m = NULL; cls_members(k); for (u32 i = 0; i < k->nmethods; i++) { mth_sig(&k->methods[i]); if (!strcmp(k->methods[i].name, ".ctor") && k->methods[i].nparams == 2 && k->methods[i].params[0] == K.string && k->methods[i].params[1] == K.exception) m = &k->methods[i]; }
            clr_invoke(t, m, (u64[]){ (u64)e, (u64)s, (u64)x }, NULL); c->init_exc = e; gc_root(&c->init_exc);
        }
        pthread_mutex_lock(&init_lock); atomic_store(&c->init, x ? 3 : 2); atomic_store(&c->init_owner, 0); pthread_cond_broadcast(&init_cv);
    }
    pthread_mutex_unlock(&init_lock);
    if (atomic_load(&c->init) == 3) clr_throw(t, c->init_exc);
    if (unlikely(atomic_load(&t->pend))) clr_pend(t);
}
