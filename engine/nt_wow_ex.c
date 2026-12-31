// Những phần của chương trình 32 bit mà đổi từng tham số chưa đủ: SAFEARRAY, khoá 4 byte, fiber, OpenGL, con trỏ hàm lấy lúc chạy.
#define _GNU_SOURCE
#include "nt_wow.h"
#include "nt_obj.h"
#include <linux/futex.h>
#include <limits.h>
#include <sys/syscall.h>
#include <time.h>
#include <unistd.h>
#define PTR(T, v) ((T *)(u64)(v))
#define S(n) bool wow_e_##n(Cpu *c, u32 *a, u64 *out); bool wow_e_##n(__attribute__((unused)) Cpu *c, __attribute__((unused)) u32 *a, __attribute__((unused)) u64 *out)
#define RET(v) do { *out = (u64)(v); return true; } while (0)
const char *wow_native_info(u32 k, void **fn);
static u64 engine(Cpu *c, const char *dll, const char *name, int n, const u64 *v) { u64 at = api_address(dll, name); if (!at) die("chưa có hàm %s.%s (lớp 32 bit cần)", dll, name); return wow_engine_at(c, at, n, v); }
// Địa chỉ hàm của engine (cửa API 64 bit) thành cửa API mà mã 32 bit gọi được
static u32 code32(const char *dll, u64 at) { u32 k; void *fn; const char *n = at && wow_is_stub(at, &k) ? wow_native_info(k, &fn) : NULL; const char *dot = n ? strrchr(n, '.') : NULL; return n ? wow_stub_named(dll, dot ? dot + 1 : n, at) : 0; }

// ======== SAFEARRAY ========
// Bố cục của i386: 24 byte đầu, chương trình đọc thẳng nên phải đúng. Trước nó 16 byte: IID, hoặc kiểu phần tử ở 4 byte cuối
typedef struct { u32 count; i32 low; } Bound;
typedef struct { u16 dims, feat; u32 size, locks, data; Bound b[]; } Sa;
enum { FA_AUTO = 1, FA_STATIC = 2, FA_EMBEDDED = 4, FA_FIXED = 0x10, FA_RECORD = 0x20, FA_IID = 0x40, FA_VT = 0x80, FA_BSTR = 0x100, FA_UNK = 0x200, FA_DISP = 0x400, FA_VAR = 0x800, FA_VECTOR = 0x2000 };
static u32 vt_size(u16 vt) {
    switch (vt) { case 16: case 17: return 1; case 2: case 11: case 18: return 2; case 3: case 4: case 10: case 19: case 22: case 23: case 8: case 9: case 13: return 4; case 5: case 6: case 7: case 20: case 21: return 8; case 12: case 14: return 16; }
    return 0;
}
static u32 *sa_vt(Sa *s) { return (u32 *)(void *)s - 1; }
static u64 sa_count(const Sa *s) { u64 n = 1; for (u32 k = 0; k < s->dims; k++) { n *= s->b[k].count; if (n > 0x7fffffff) return ~0ull; } return n; }
static Sa *sa_desc(u32 dims) { if (!dims || dims > 0xffff) return NULL; u8 *p = wow_calloc(1, 16 + sizeof(Sa) + 8ull * dims); if (!p) return NULL; Sa *s = (Sa *)(void *)(p + 16); s->dims = (u16)dims; return s; }
static void sa_free(Sa *s) { wow_free((u8 *)s - 16); }
static u16 vt_feat(u16 vt) { return vt == 8 ? FA_BSTR : vt == 9 ? FA_DISP : vt == 13 ? FA_UNK : vt == 12 ? FA_VAR : 0; }
static bool sa_alloc(Sa *s) { u64 n = sa_count(s); if (n == ~0ull || n * s->size > 0x7ff00000) return false; s->data = (u32)(u64)wow_calloc(1, n * s->size + 1); return s->data != 0; }
static Sa *sa_new(u16 vt, u32 dims, const Bound *b) { // b theo thứ tự chương trình viết, trong SAFEARRAY thì ngược lại
    u32 z = vt_size(vt); Sa *s = z && b ? sa_desc(dims) : NULL;
    if (!s) return NULL;
    for (u32 k = 0; k < dims; k++) s->b[dims - 1 - k] = b[k];
    s->size = z; s->feat = (u16)(FA_VT | vt_feat(vt)); *sa_vt(s) = vt;
    if (!sa_alloc(s)) { sa_free(s); return NULL; }
    return s;
}
static u64 bstr_dup(Cpu *c, u32 at) { return at ? engine(c, "oleaut32", "SysAllocStringByteLen", 2, (u64[]){ at, PTR(u32, at)[-1] }) : 0; }
static void com_ref(Cpu *c, u32 obj, int slot) { // AddRef 1, Release 2
    if (!obj) return;
    u64 o = wow_ptr64(obj);
    if (o != obj) wow_engine_at(c, (*PTR(u64 *, o))[slot], 1, &o); else wow_call(c, PTR(u32, *PTR(u32, obj))[slot], 1, (u64[]){ obj });
}
static u32 sa_destroy(Cpu *c, Sa *s, bool desc); static Sa *sa_dup(Cpu *c, Sa *s);
static void var_clear(Cpu *c, u32 at);
static u32 var_copy(Cpu *c, u32 to, u32 from) { // to còn trống
    u32 *d = PTR(u32, to); const u32 *q = PTR(u32, from); u16 vt = (u16)q[0];
    memcpy(d, q, 16);
    if (vt & 0x4000) return 0;
    if (vt & 0x2000) { d[2] = q[2] ? (u32)(u64)sa_dup(c, PTR(Sa, q[2])) : 0; return q[2] && !d[2] ? 0x8007000Eu : 0; }
    if (vt == 8) { d[2] = (u32)bstr_dup(c, q[2]); return q[2] && !d[2] ? 0x8007000Eu : 0; }
    if (vt == 9 || vt == 13) com_ref(c, q[2], 1);
    return 0;
}
static void var_clear(Cpu *c, u32 at) {
    u32 *d = PTR(u32, at); u16 vt = (u16)d[0];
    if (!(vt & 0x4000)) { if (vt & 0x2000) { if (d[2]) sa_destroy(c, PTR(Sa, d[2]), true); } else if (vt == 8) engine(c, "oleaut32", "SysFreeString", 1, (u64[]){ d[2] }); else if (vt == 9 || vt == 13) com_ref(c, d[2], 2); }
    memset(d, 0, 16);
}
static void item_free(Cpu *c, Sa *s, u32 at) {
    u32 *p = PTR(u32, at);
    if (s->feat & FA_BSTR) engine(c, "oleaut32", "SysFreeString", 1, (u64[]){ *p }); else if (s->feat & (FA_UNK | FA_DISP)) com_ref(c, *p, 2); else if (s->feat & FA_VAR) { var_clear(c, at); return; } else return;
    *p = 0;
}
static u32 item_copy(Cpu *c, Sa *s, u32 to, u32 from) { // to còn trống
    if (s->feat & FA_VAR) return var_copy(c, to, from);
    if (s->feat & FA_BSTR) { u32 v = *PTR(u32, from); *PTR(u32, to) = (u32)bstr_dup(c, v); return v && !*PTR(u32, to) ? 0x8007000Eu : 0; }
    if (s->feat & (FA_UNK | FA_DISP)) com_ref(c, *PTR(u32, from), 1);
    memcpy(PTR(void, to), PTR(void, from), s->size);
    return 0;
}
static bool owns(const Sa *s) { return s->feat & (FA_BSTR | FA_UNK | FA_DISP | FA_VAR); }
static void sa_wipe(Cpu *c, Sa *s, u64 from) { if (s->data && owns(s)) for (u64 k = from, n = sa_count(s); k < n; k++) item_free(c, s, s->data + (u32)k * s->size); }
static u32 sa_destroy(Cpu *c, Sa *s, bool desc) {
    if (!s) return desc ? 0 : 0x80070057u;
    if (s->locks) return 0x8002000Du;
    sa_wipe(c, s, 0);
    if (s->data) { if (!(s->feat & FA_STATIC)) { wow_free(PTR(void, s->data)); s->data = 0; } else if (!owns(s)) memset(PTR(void, s->data), 0, sa_count(s) * s->size); }
    if (desc && !(s->feat & (FA_AUTO | FA_STATIC | FA_EMBEDDED))) sa_free(s);
    return 0;
}
static u32 sa_items(Cpu *c, Sa *to, Sa *from) { for (u64 k = 0, n = sa_count(from); k < n; k++) { u32 e = item_copy(c, to, to->data + (u32)k * to->size, from->data + (u32)k * from->size); if (e) return e; } return 0; }
static Sa *sa_dup(Cpu *c, Sa *s) {
    Sa *d = sa_desc(s->dims);
    if (!d) return NULL;
    memcpy((u8 *)d - 16, (u8 *)s - 16, 16 + sizeof(Sa) + 8ull * s->dims);
    d->locks = 0; d->data = 0; d->feat &= (u16)~(FA_AUTO | FA_STATIC | FA_EMBEDDED | FA_FIXED | FA_VECTOR);
    if (!sa_alloc(d) || (s->data && sa_items(c, d, s))) { sa_destroy(c, d, true); return NULL; }
    return d;
}
static u32 sa_at(const Sa *s, const i32 *ix) { // chỉ số đầu là chiều trái nhất, chạy nhanh nhất
    u64 at = 0, step = 1;
    if (!s || !ix || !s->data) return 0;
    for (u32 k = 0; k < s->dims; k++) { const Bound *b = &s->b[s->dims - 1 - k]; u32 i = (u32)ix[k] - (u32)b->low; if (i >= b->count) return 0; at += i * step; step *= b->count; }
    return s->data + (u32)(at * s->size);
}
#define SA ((Sa *)(u64)a[0])
S(SaCreate) { RET(sa_new((u16)a[0], a[1], PTR(Bound, a[2]))); }
S(SaCreateVector) { Bound b = { a[2], (i32)a[1] }; Sa *s = sa_new((u16)a[0], 1, &b); if (s) s->feat |= FA_VECTOR; RET(s); }
S(SaAllocDesc) { if (!a[1]) RET(0x80070057u); Sa *s = sa_desc(a[0]); *PTR(u32, a[1]) = (u32)(u64)s; RET(s ? 0 : 0x80070057u); }
S(SaAllocDescEx) { if (!a[2]) RET(0x80070057u); Sa *s = sa_desc(a[1]); *PTR(u32, a[2]) = (u32)(u64)s; if (!s) RET(0x80070057u); s->size = vt_size((u16)a[0]); s->feat = (u16)(FA_VT | vt_feat((u16)a[0])); *sa_vt(s) = (u16)a[0]; RET(0); }
S(SaAllocData) { if (!a[0]) RET(0x80070057u); RET(sa_alloc(SA) ? 0 : 0x8007000Eu); }
S(SaDestroy) { RET(sa_destroy(c, SA, true)); }
S(SaDestroyData) { RET(sa_destroy(c, SA, false)); }
S(SaDestroyDesc) { if (!a[0]) RET(0); if (SA->locks) RET(0x8002000Du); if (!(SA->feat & (FA_AUTO | FA_STATIC | FA_EMBEDDED))) sa_free(SA); RET(0); }
S(SaDim) { RET(a[0] ? SA->dims : 0); }
S(SaElemsize) { RET(a[0] ? SA->size : 0); }
static bool sa_edge(u32 *a, bool up, u64 *out) { if (!a[0] || !a[2]) RET(0x80070057u); if (!a[1] || a[1] > SA->dims) RET(0x8002000Bu); const Bound *b = &SA->b[SA->dims - a[1]]; *PTR(i32, a[2]) = up ? b->low + (i32)b->count - 1 : b->low; RET(0); }
S(SaUBound) { return sa_edge(a, true, out); }
S(SaLBound) { return sa_edge(a, false, out); }
S(SaLock) { if (!a[0]) RET(0x80070057u); __atomic_add_fetch(&SA->locks, 1, __ATOMIC_SEQ_CST); RET(0); }
S(SaUnlock) { if (!a[0]) RET(0x80070057u); if (!SA->locks) RET(0x8000FFFFu); __atomic_sub_fetch(&SA->locks, 1, __ATOMIC_SEQ_CST); RET(0); }
S(SaAccess) { if (!a[0] || !a[1]) RET(0x80070057u); __atomic_add_fetch(&SA->locks, 1, __ATOMIC_SEQ_CST); *PTR(u32, a[1]) = SA->data; RET(0); }
S(SaPtrOf) { if (!a[0] || !a[1] || !a[2]) RET(0x80070057u); u32 p = sa_at(SA, PTR(i32, a[1])); *PTR(u32, a[2]) = p; RET(p ? 0 : 0x8002000Bu); }
S(SaGet) { if (!a[0] || !a[1] || !a[2]) RET(0x80070057u); u32 p = sa_at(SA, PTR(i32, a[1])); if (!p) RET(0x8002000Bu); if (SA->feat & FA_BSTR && !*PTR(u32, p)) { *PTR(u32, a[2]) = (u32)engine(c, "oleaut32", "SysAllocStringLen", 2, (u64[]){ 0, 0 }); RET(0); } RET(item_copy(c, SA, a[2], p)); } // BSTR rỗng ra chuỗi dài 0
S(SaPut) {
    if (!a[0] || !a[1]) RET(0x80070057u);
    u32 p = sa_at(SA, PTR(i32, a[1]));
    if (!p) RET(0x8002000Bu);
    item_free(c, SA, p);
    if (SA->feat & (FA_BSTR | FA_UNK | FA_DISP)) RET(item_copy(c, SA, p, (u32)(u64)&a[2])); // ba kiểu này đưa thẳng con trỏ, không đưa địa chỉ của nó
    RET(a[2] ? item_copy(c, SA, p, a[2]) : 0x80070057u);
}
S(SaCopy) { if (!a[1]) RET(0x80070057u); if (!a[0]) { *PTR(u32, a[1]) = 0; RET(0); } Sa *d = sa_dup(c, SA); *PTR(u32, a[1]) = (u32)(u64)d; RET(d ? 0 : 0x8007000Eu); }
S(SaCopyData) { Sa *d = PTR(Sa, a[1]); if (!a[0] || !d || SA->size != d->size || sa_count(SA) != sa_count(d)) RET(0x80070057u); sa_wipe(c, d, 0); RET(sa_items(c, d, SA)); }
S(SaRedim) { // chỉ đổi được chiều cuối, là chiều đứng đầu trong bảng
    if (!a[0] || !a[1]) RET(0x80070057u);
    if (SA->locks) RET(0x8002000Du);
    if (SA->feat & FA_FIXED) RET(0x8002000Du);
    u64 old = sa_count(SA); Bound was = SA->b[0]; SA->b[0] = *PTR(Bound, a[1]); u64 now = sa_count(SA);
    if (now == ~0ull || now * SA->size > 0x7ff00000) { SA->b[0] = was; RET(0x8007000Eu); }
    if (now < old && owns(SA)) for (u64 k = now; k < old; k++) item_free(c, SA, SA->data + (u32)k * SA->size);
    u8 *p = wow_realloc(PTR(void, SA->data), now * SA->size + 1);
    if (!p) { SA->b[0] = was; RET(0x8007000Eu); }
    if (now > old) memset(p + old * SA->size, 0, (now - old) * SA->size);
    SA->data = (u32)(u64)p;
    RET(0);
}
S(SaVartype) { if (!a[0] || !a[1]) RET(0x80070057u); u16 f = SA->feat; u16 v = f & FA_VT ? (u16)*sa_vt(SA) : f & FA_BSTR ? 8 : f & FA_UNK ? 13 : f & FA_DISP ? 9 : f & FA_VAR ? 12 : 0; if (!v) RET(0x80070057u); *PTR(u16, a[1]) = v; RET(0); }
S(SaSetIID) { if (!a[0] || !a[1] || !(SA->feat & FA_IID)) RET(0x80070057u); memcpy((u8 *)SA - 16, PTR(void, a[1]), 16); RET(0); }
S(SaGetIID) { if (!a[0] || !a[1] || !(SA->feat & FA_IID)) RET(0x80070057u); memcpy(PTR(void, a[1]), (u8 *)SA - 16, 16); RET(0); }
// VARIANT giữ mảng hoặc đối tượng: engine không đọc được SAFEARRAY của i386
static bool vt_ok(u16 vt) { u16 b = vt & 0xfff; return !(vt & 0x9000) && (b <= 14 || (b >= 16 && b <= 23) || b == 36) && !(vt & 0x4000 && b <= 1 && !(vt & 0x2000)); }
S(VariantClear) { if (!a[0]) RET(0x80070057u); if (!vt_ok(*PTR(u16, a[0]))) RET(0x80020008u); if (*PTR(u16, a[0]) & 0x2000 && !(*PTR(u16, a[0]) & 0x4000)) { Sa *s = PTR(Sa, PTR(u32, a[0])[2]); if (s && s->locks) RET(0x8002000Du); } var_clear(c, a[0]); RET(0); }
S(VariantCopy) { if (!a[0] || !a[1]) RET(0x80070057u); if (a[0] == a[1]) RET(0); var_clear(c, a[0]); RET(var_copy(c, a[0], a[1])); }

S(VectorFromBstr) {
    if (!a[1]) RET(0x80070057u);
    Bound b = { a[0] ? PTR(u32, a[0])[-1] : 0, 0 }; Sa *s = sa_new(17, 1, &b);
    if (!s) RET(0x8007000Eu);
    s->feat |= FA_VECTOR; memcpy(PTR(void, s->data), PTR(void, a[0]), b.count); *PTR(u32, a[1]) = (u32)(u64)s;
    RET(0);
}
S(BstrFromVector) {
    if (!a[0] || !a[1]) RET(0x80070057u);
    if (SA->dims != 1 || SA->size != 1) RET(0x80020005u);
    u64 r = engine(c, "oleaut32", "SysAllocStringByteLen", 2, (u64[]){ SA->data, SA->b[0].count });
    *PTR(u32, a[1]) = (u32)r;
    RET(r ? 0 : 0x8007000Eu);
}
// Bản i386 của oleaut32 tính bằng x87: chia cho 0 ra vô cực rồi báo tràn số, và số 0 âm in ra "0"
S(VarDiv) {
    if (!a[0] || !a[1] || !a[2]) return false;
    u8 x[24] = { 0 }, y[24] = { 0 }, r[24] = { 0 }; const WowLayout *l = wow_variant_layout();
    wow_conv(l, x, PTR(void, a[0]), true); wow_conv(l, y, PTR(void, a[1]), true);
    u64 e = engine(c, "oleaut32", "VarDiv", 3, (u64[]){ (u64)x, (u64)y, (u64)r });
    wow_conv(l, r, PTR(void, a[2]), false);
    RET((u32)e == 0x80020012u ? 0x8002000Au : e);
}
S(BstrFromR8) { if (!a[0] && a[1] == 0x80000000u) a[1] = 0; return false; }
S(CoCreateInstanceEx) { // MULTI_QI { IID *, đối tượng, HRESULT }: mảng 12 byte mỗi ô ở đây, 24 byte trong engine
    u32 n = a[4], *q = PTR(u32, a[5]);
    if (!n || !q || n > 65536) RET(0x80070057u);
    u64 *t = calloc(n, 24); if (!t) RET(0x8007000Eu);
    for (u32 k = 0; k < n; k++) t[3 * k] = q[3 * k];
    u64 r = engine(c, "ole32", "CoCreateInstanceEx", 6, (u64[]){ a[0], wow_obj64(a[1], wow_iface_named("IUnknown")), a[2], 0, n, (u64)t });
    for (u32 k = 0; k < n; k++) { q[3 * k + 1] = wow_wrap_iid(t[3 * k + 1], q[3 * k]); q[3 * k + 2] = (u32)t[3 * k + 2]; }
    free(t);
    RET(r);
}

// ======== SRWLOCK, CONDITION_VARIABLE, INIT_ONCE ========
// Ô của i386 chỉ có 4 byte nên khoá nằm gọn trong đó. SRWLOCK: bit 31 có người ghi, bit 30 có người chờ, còn lại là số người đọc
#define WR 0x80000000u
#define WAITERS 0x40000000u
void thread_poll(Cpu *c);                    // nt_thread.c: đứng lại khi bị SuspendThread, dừng hẳn khi bị TerminateThread
static void fwait(u32 *p, u32 v, const struct timespec *left) { if (!atomic_load(&self->cpu.poll)) syscall(SYS_futex, p, FUTEX_WAIT_PRIVATE, v, left, NULL, 0); if (atomic_load(&self->cpu.poll)) thread_poll(&self->cpu); }
static void fwake(u32 *p, int n) { syscall(SYS_futex, p, FUTEX_WAKE_PRIVATE, n, NULL, NULL, 0); }
static bool srw_try(u32 *p, bool shared) {
    u32 v = __atomic_load_n(p, __ATOMIC_RELAXED);
    while (shared ? !(v & WR) : !(v & ~WAITERS)) if (__atomic_compare_exchange_n(p, &v, shared ? v + 1 : v | WR, true, __ATOMIC_ACQUIRE, __ATOMIC_RELAXED)) return true;
    return false;
}
static void srw_lock32(u32 *p, bool shared) {
    for (int spin = 0; !srw_try(p, shared); spin++) {
        if (spin < 40) { __asm__ volatile("" ::: "memory"); continue; }
        u32 v = __atomic_load_n(p, __ATOMIC_RELAXED);
        if (shared ? !(v & WR) : !(v & ~WAITERS)) continue;
        if (!(v & WAITERS) && !__atomic_compare_exchange_n(p, &v, v | WAITERS, true, __ATOMIC_RELAXED, __ATOMIC_RELAXED)) continue;
        fwait(p, v | WAITERS, NULL);
    }
}
static void srw_unlock32(u32 *p, bool shared) {
    u32 v = __atomic_load_n(p, __ATOMIC_RELAXED), n;
    do n = shared ? (v & ~WAITERS) == 1 ? 0 : v - 1 : 0; while (!__atomic_compare_exchange_n(p, &v, n, true, __ATOMIC_RELEASE, __ATOMIC_RELAXED));
    if (v & WAITERS && !n) fwake(p, INT_MAX);
}
S(SrwInit) { __atomic_store_n(PTR(u32, a[0]), 0, __ATOMIC_RELEASE); RET(0); }
S(SrwLock) { srw_lock32(PTR(u32, a[0]), false); RET(0); }
S(SrwLockShared) { srw_lock32(PTR(u32, a[0]), true); RET(0); }
S(SrwUnlock) { srw_unlock32(PTR(u32, a[0]), false); RET(0); }
S(SrwUnlockShared) { srw_unlock32(PTR(u32, a[0]), true); RET(0); }
S(SrwTry) { RET(srw_try(PTR(u32, a[0]), false)); }
S(SrwTryShared) { RET(srw_try(PTR(u32, a[0]), true)); }
// CONDITION_VARIABLE là một số đếm: báo thì tăng rồi đánh thức. true: được báo trước hạn
static u64 now_ns(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (u64)t.tv_sec * 1000000000u + (u64)t.tv_nsec; }
static bool cv_wait(u32 *cv, u32 seen, u32 ms) {
    u64 end = now_ns() + ms * 1000000ull;
    for (;;) {
        if (__atomic_load_n(cv, __ATOMIC_ACQUIRE) != seen) return true;
        if (ms == ~0u) { fwait(cv, seen, NULL); continue; }
        u64 n = now_ns();
        if (n >= end) return false;
        fwait(cv, seen, &(struct timespec){ (time_t)((end - n) / 1000000000u), (long)((end - n) % 1000000000u) });
    }
}
static u32 rel_ms(u32 at) { i64 t; if (!at) return ~0u; memcpy(&t, PTR(void, at), 8); return t < 0 ? (u32)((9999 - t) / 10000) : 0; }
extern void wow_cs_show(u32 *p, bool leaving); // nt_wow.c
static bool sleep_srw32(u32 *a, u32 ms) { u32 *cv = PTR(u32, a[0]), *l = PTR(u32, a[1]), seen = __atomic_load_n(cv, __ATOMIC_ACQUIRE); bool sh = a[3] & 1; srw_unlock32(l, sh); bool ok = cv_wait(cv, seen, ms); srw_lock32(l, sh); return ok; }
static bool sleep_cs32(Cpu *c, u32 *a, u32 ms) {
    u32 *cv = PTR(u32, a[0]), seen = __atomic_load_n(cv, __ATOMIC_ACQUIRE); u64 cs = wow_cs_cell(PTR(u32, a[1]));
    wow_cs_show(PTR(u32, a[1]), true); engine(c, "kernel32", "LeaveCriticalSection", 1, &cs); bool ok = cv_wait(cv, seen, ms); engine(c, "kernel32", "EnterCriticalSection", 1, &cs); wow_cs_show(PTR(u32, a[1]), false);
    return ok;
}
S(CvSleepSrw) { bool ok = sleep_srw32(a, a[2]); if (!ok) set_err(c, 1460); RET(ok); }
S(CvSleepCs) { bool ok = sleep_cs32(c, a, a[2]); if (!ok) set_err(c, 1460); RET(ok); }
S(CvRtlSrw) { RET(sleep_srw32(a, rel_ms(a[2])) ? 0 : 0x102); }
S(CvRtlCs) { RET(sleep_cs32(c, a, rel_ms(a[2])) ? 0 : 0x102); }
S(CvWake) { __atomic_add_fetch(PTR(u32, a[0]), 1, __ATOMIC_RELEASE); fwake(PTR(u32, a[0]), 1); RET(0); }
S(CvWakeAll) { __atomic_add_fetch(PTR(u32, a[0]), 1, __ATOMIC_RELEASE); fwake(PTR(u32, a[0]), INT_MAX); RET(0); }
// INIT_ONCE: 0 chưa, 1 đang làm, 3 đang làm kiểu nhiều luồng, xong thì là ngữ cảnh | 2
static void once_put(u32 *o, u32 v) { __atomic_store_n(o, v, __ATOMIC_RELEASE); fwake(o, INT_MAX); }
S(OnceRun) {
    u32 *o = PTR(u32, a[0]);
    for (;;) {
        u32 v = __atomic_load_n(o, __ATOMIC_ACQUIRE);
        if ((v & 3) == 2) { if (a[3]) *PTR(u32, a[3]) = v & ~3u; RET(1); }
        if (v) { fwait(o, v, NULL); continue; }
        if (!__atomic_compare_exchange_n(o, &v, 1, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) continue;
        u32 *ctx = PTR(u32, (c->r[RSP] - 64) & ~15ull); u64 sp = c->r[RSP]; *ctx = 0; c->r[RSP] = (u64)ctx;
        bool ok = (u32)wow_call(c, a[1], 3, (u64[]){ a[0], a[2], (u64)ctx }) != 0;
        c->r[RSP] = sp; once_put(o, ok ? (*ctx & ~3u) | 2 : 0);
        if (ok && a[3]) *PTR(u32, a[3]) = *ctx & ~3u;
        RET(ok);
    }
}
static u32 once_begin(u32 *a) { // 0 xong rồi, 1 phải làm, 2 chưa xong, 3 tham số sai
    u32 *o = PTR(u32, a[0]);
    if (a[1] & ~3u || a[1] == 3) return 3;
    for (;;) {
        u32 v = __atomic_load_n(o, __ATOMIC_ACQUIRE);
        if ((v & 3) == 2) { if (a[3]) *PTR(u32, a[3]) = v & ~3u; return 0; }
        if (a[1] & 1) return 2;
        if (v && (v & 2) != (a[1] & 2)) return 3;
        if (v == 3) return 1;
        if (v) { fwait(o, v, NULL); continue; }
        if (__atomic_compare_exchange_n(o, &v, a[1] & 2 ? 3 : 1, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE)) return 1;
    }
}
static bool once_end(u32 *a) {
    u32 *o = PTR(u32, a[0]), v = __atomic_load_n(o, __ATOMIC_ACQUIRE);
    if (a[1] & 4) { once_put(o, 0); return true; }
    if ((v & 3) == 2 || !v) return false;
    if (a[1] & 2) { bool ok = __atomic_compare_exchange_n(o, &v, (a[2] & ~3u) | 2, false, __ATOMIC_ACQ_REL, __ATOMIC_ACQUIRE); fwake(o, INT_MAX); return ok; }
    once_put(o, (a[2] & ~3u) | 2);
    return true;
}
S(OnceBegin) { u32 r = once_begin(a); if (r > 1) { set_err(c, r == 2 ? 31 : 87); RET(0); } if (a[2]) *PTR(u32, a[2]) = r; RET(1); }
S(OnceEnd) { if (a[1] & ~6u || a[1] == 6 || a[2] & 3) { set_err(c, 87); RET(0); } bool ok = once_end(a); if (!ok) set_err(c, 31); RET(ok); }
S(RtlOnceRun) { wow_e_OnceRun(c, a, out); RET(*out ? 0 : 0xC0000001u); }
S(RtlOnceBegin) { u32 b[4] = { a[0], a[1], 0, a[2] }, r = once_begin(b); RET(r > 1 ? 0xC0000001u : r ? 0x103 : 0); }
S(RtlOnceEnd) { RET(once_end(a) ? 0 : 0xC0000001u); }

// ======== fiber ========
typedef struct Fib { u32 data, r[9]; long double st[8]; u32 ftop, ftag, fcw, mxcsr, seh, low, high, mem; u64 frame_rsp; bool started, root; u8 guard; struct FlsBox { u64 *slots; u32 cap; struct FlsBox *next, **link; } fls; } Fib; // data đứng đầu: GetFiberData() đọc thẳng qua fs:[0x10]
static const u8 kept[9] = { RAX, RCX, RDX, RBX, RSP, RBP, RSI, RDI, 0 };
extern void seh_stack_changed(u64 low, u64 high, u8 *guard);
#define TIB(o) (*PTR(u32, c->fs + (o)))
extern void fls_switch(struct FlsBox *from, struct FlsBox *to), fls_drop(struct FlsBox *b); // nt_thread.c
extern __thread bool wow_moved; // nt_wow.c
static __thread Fib *now_fib;
static Fib *fib_adopt(Cpu *c, u32 data) {
    if (now_fib) { set_err(c, 1280); return NULL; }
    Fib *f = wow_calloc(1, sizeof *f);
    if (!f) { set_err(c, 8); return NULL; }
    f->data = data; f->started = f->root = true; f->low = (u32)self->stack_low; f->high = (u32)self->stack_high;
    now_fib = f; TIB(0x10) = (u32)(u64)f;
    return f;
}
static u32 fib_new(Cpu *c, u32 stack, u32 fn, u32 data) {
    if (stack < 0x10000) stack = 0x100000;
    stack = (stack + 0xffff) & ~0xffffu;
    u8 *m = vg_alloc(0, stack, 3); Fib *f = m ? wow_calloc(1, sizeof *f) : NULL;
    if (!f) { set_err(c, 8); return 0; }
    f->mem = f->low = (u32)(u64)m; f->high = f->low + stack; f->data = data; f->seh = ~0u; f->fcw = c->fcw; f->mxcsr = 0x1f80; f->frame_rsp = f->high;
    u32 *sp = PTR(u32, f->high - 0x40); u32 k32 = wow_library("kernel32", &(u32){ 0 });
    sp[0] = wow_proc(k32, "ExitThread", 0); sp[1] = data; f->r[4] = (u32)(u64)sp; f->r[8] = fn;
    return (u32)(u64)f;
}
S(FibAdopt) { RET(fib_adopt(c, a[0])); }
S(FibNew) { RET(fib_new(c, a[0], a[1], a[2])); }
S(FibNewEx) { if (a[2] & ~1u) { set_err(c, 87); RET(0); } RET(fib_new(c, a[1], a[3], a[4])); }
S(FibIs) { RET(now_fib != NULL); }
S(FibLeave) { if (!now_fib) { set_err(c, 1281); RET(0); } wow_free(now_fib); now_fib = NULL; TIB(0x10) = 0; RET(1); }
S(FibFree) { Fib *f = PTR(Fib, a[0]); if (!f) RET(0); if (f == now_fib) { engine(c, "kernel32", "ExitThread", 1, (u64[]){ 1 }); RET(0); } fls_drop(&f->fls); if (f->mem) vg_unalloc(PTR(void, f->mem), f->high - f->low); wow_free(f); RET(0); }
S(FibGo) {
    Fib *to = PTR(Fib, a[0]), *from = now_fib; CallFrame *fr = self->frames;
    if (!to || to == from) RET(0);
    if (!from && !(from = fib_adopt(c, 0))) RET(0);
    fls_switch(&from->fls, &to->fls);
    while (fr && fr->prev) fr = fr->prev;
    for (int k = 0; k < 8; k++) from->r[k] = (u32)c->r[kept[k]];
    from->r[4] = (u32)(u64)(a + 1); from->r[8] = a[-1]; memcpy(from->st, c->st, sizeof from->st); from->ftop = c->ftop; from->ftag = c->ftag; from->fcw = c->fcw; from->mxcsr = c->mxcsr; from->seh = TIB(0);
    if (fr) { from->frame_rsp = fr->rsp; fr->rsp = to->frame_rsp; }
    for (int k = 0; k < 8; k++) c->r[kept[k]] = to->r[k];
    c->rip = to->r[8]; memcpy(c->st, to->st, sizeof to->st); c->ftop = to->ftop; c->ftag = to->ftag; c->fcw = (u16)to->fcw; set_mxcsr(c, to->mxcsr);
    to->started = true; now_fib = to;
    self->stack_low = to->low; self->stack_high = to->high; seh_stack_changed(to->low, to->high, to->root ? NULL : &to->guard);
    TIB(0) = to->seh; TIB(4) = to->high; TIB(8) = to->low; TIB(0x10) = (u32)(u64)to;
    *(u64 *)(c->gs + 0x1478) = *(u64 *)(c->gs + TEB_STACKLIMIT) = to->low; *(u64 *)(c->gs + TEB_STACKBASE) = to->high;
    wow_moved = true; // về vòng chạy đang có, không bỏ khung C nào: có thể đang ở trong callback
    RET(0);
}

// ======== con trỏ hàm, chuỗi và vùng nhớ của OpenGL ========
// Hàm mở rộng chỉ lấy được qua wglGetProcAddress
static u64 gl(Cpu *c, const char *name, int n, const u64 *v) { u64 at = api_address("opengl32", name); if (!at) at = engine(c, "opengl32", "wglGetProcAddress", 1, (u64[]){ (u64)name }); if (!at) die("chưa có hàm %s", name); return wow_engine_at(c, at, n, v); }
S(wglProc) { u64 at = a[0] >> 16 ? engine(c, "opengl32", "wglGetProcAddress", 1, (u64[]){ a[0] }) : 0; RET(at > 3 && at != ~0ull ? code32("opengl32", at) : 0); }
static u32 gl_keep(u64 s) { // glGetString: chuỗi sống mãi, cùng chữ thì cùng địa chỉ
    static struct { u64 at; u32 low; } t[1024]; static u32 n; static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER; u32 r = 0;
    if (!s || !(s >> 31)) return (u32)s;
    pthread_mutex_lock(&mu);
    for (u32 k = 0; k < n && !r; k++) if (!strcmp(PTR(char, t[k].low), PTR(char, s))) r = t[k].low;
    if (!r) { r = (u32)(u64)wow_low_str(PTR(char, s)); if (n < 1024) t[n].low = r, t[n++].at = s; }
    pthread_mutex_unlock(&mu);
    return r;
}
S(glGetString) { RET(gl_keep(engine(c, "opengl32", "glGetString", 1, (u64[]){ a[0] }))); }
S(glGetStringi) { RET(gl_keep(gl(c, "glGetStringi", 2, (u64[]){ a[0], a[1] }))); }
S(gluString) { RET(gl_keep(engine(c, "glu32", "gluGetString", 1, (u64[]){ a[0] }))); }
S(gluError) { RET(gl_keep(engine(c, "glu32", "gluErrorString", 1, (u64[]){ a[0] }))); }
S(wglExtA) { RET(gl_keep(gl(c, "wglGetExtensionsStringARB", 1, (u64[]){ wow_ptr64(a[0]) }))); }
S(wglExtE) { RET(gl_keep(gl(c, "wglGetExtensionsStringEXT", 0, NULL))); }
static bool gl_map(u64 r, size_t n, u32 type, u64 *out) { if (r >> 31) r = wow_shadow_get(r, 0, type, r, n); RET(r); }
S(glMap) { i32 n = 0; u64 r = gl(c, "glMapBuffer", 2, (u64[]){ a[0], a[1] }); if (r) gl(c, "glGetBufferParameteriv", 3, (u64[]){ a[0], 0x8764, (u64)&n }); return gl_map(r, n > 0 ? (u32)n : 1, a[1] == 0x88B8 ? 1 : 3, out); }
S(glMapRange) { return gl_map(gl(c, "glMapBufferRange", 4, (u64[]){ a[0], a[1], a[2], a[3] }), a[2] ? a[2] : 1, a[3] & 12 ? 4 : a[3] & 2 ? 3 : 1, out); }
S(glUnmap) { u64 at = 0; gl(c, "glGetBufferPointerv", 3, (u64[]){ a[0], 0x88BD, (u64)&at }); if (at >> 31) wow_shadow_put(at, 0); RET(gl(c, "glUnmapBuffer", 1, (u64[]){ a[0] })); }
S(glFlushRange) { u64 at = 0; gl(c, "glGetBufferPointerv", 3, (u64[]){ a[0], 0x88BD, (u64)&at }); if (at >> 31) wow_shadow_flush(at, a[1], a[2]); RET(gl(c, "glFlushMappedBufferRange", 3, (u64[]){ a[0], a[1], a[2] })); }

// ======== mạng ========
static u32 serv_low(u64 r, bool port) { // servent, protoent: tên, bí danh, rồi { cổng, giao thức } hoặc số giao thức
    static __thread u32 *keep; const u64 *h = PTR(u64, r);
    if (!r || (!keep && !(keep = wow_malloc(512)))) return 0;
    char *t = (char *)(keep + 8); snprintf(t, 200, "%s", PTR(char, h[0]));
    keep[4] = 0; keep[0] = (u32)(u64)t; keep[1] = (u32)(u64)&keep[4]; keep[2] = (u16)h[port ? 3 : 2]; keep[3] = 0;
    if (port) { snprintf(t + 200, 200, "%s", PTR(char, h[2])); keep[3] = (u32)(u64)(t + 200); }
    return (u32)(u64)keep;
}
S(servname) { RET(serv_low(engine(c, "ws2_32", "getservbyname", 2, (u64[]){ a[0], a[1] }), true)); }
S(servport) { RET(serv_low(engine(c, "ws2_32", "getservbyport", 2, (u64[]){ a[0], a[1] }), true)); }
S(protoname) { RET(serv_low(engine(c, "ws2_32", "getprotobyname", 1, (u64[]){ a[0] }), false)); }
S(protonum) { RET(serv_low(engine(c, "ws2_32", "getprotobynumber", 1, (u64[]){ a[0] }), false)); }
S(WSAIoctl) { // chỉ câu hỏi "cho con trỏ hàm mở rộng" cần đổi: 4 byte ở đây, 8 byte trong engine
    u64 at = 0; u32 got = 0;
    if (a[1] != 0xC8000006u || !a[4]) return false;
    if (a[5] < 4) { set_err(c, 10014); RET(~0u); }
    u64 r = engine(c, "ws2_32", "WSAIoctl", 9, (u64[]){ wow_ptr64(a[0]), a[1], a[2], a[3], (u64)&at, 8, (u64)&got, 0, 0 });
    if (!(u32)r) { *PTR(u32, a[4]) = code32("mswsock", at); if (a[6]) *PTR(u32, a[6]) = 4; }
    RET(r);
}

// ======== BCrypt ========
// pPaddingInfo: BCRYPT_AUTHENTICATED_CIPHER_MODE_INFO (GCM), hoặc tên hàm băm và nhãn của RSA
static u64 pad64(u32 at, u32 flags, u64 *t) {
    const u32 *p = PTR(u32, at);
    if (!at) return 0;
    if (!(flags & 14)) { if (p[0] != 56 && p[0] != 60 && p[0] != 64) return at; u32 *q = (u32 *)t; memset(t, 0, 96); q[0] = 88; q[1] = p[1]; t[1] = p[2]; q[4] = p[3]; t[3] = p[4]; q[8] = p[5]; t[5] = p[6]; q[12] = p[7]; t[7] = p[8]; q[16] = p[9]; q[17] = p[10]; memcpy(&t[9], PTR(u8, at) + (p[0] == 64 ? 48 : 44), 8); q[20] = p[p[0] == 64 ? 14 : 13]; return (u64)t; }
    t[0] = p[0];
    if (flags & 4) { t[1] = p[1]; t[2] = p[2]; } else if (flags & 8) t[1] = p[1];
    return (u64)t;
}
static void pad_back(u32 at, u32 flags, const u64 *t) { if (at && !(flags & 14) && (PTR(u32, at)[0] == 56 || PTR(u32, at)[0] == 60 || PTR(u32, at)[0] == 64)) { u32 *p = PTR(u32, at); const u32 *q = (const u32 *)t; p[10] = q[17]; memcpy(PTR(u8, at) + (p[0] == 64 ? 48 : 44), &t[9], 8); p[p[0] == 64 ? 14 : 13] = q[20]; } }
static bool bcrypt_go(Cpu *c, const char *dll, const char *name, u32 *a, u64 *out) { // (khoá, vào, cỡ, pad, iv, cỡ iv, ra, cỡ ra, *số byte, cờ)
    u64 t[12] = {0}; *out = engine(c, dll, name, 10, (u64[]){ wow_ptr64(a[0]), a[1], a[2], pad64(a[3], a[9], t), a[4], a[5], a[6], a[7], a[8], a[9] });
    pad_back(a[3], a[9], t);
    return true;
}
S(BCryptEncrypt) { return bcrypt_go(c, "bcrypt", "BCryptEncrypt", a, out); }
S(BCryptDecrypt) { return bcrypt_go(c, "bcrypt", "BCryptDecrypt", a, out); }
S(BCryptSignHash) { u64 t[12]; RET(engine(c, "bcrypt", "BCryptSignHash", 8, (u64[]){ wow_ptr64(a[0]), pad64(a[1], a[7], t), a[2], a[3], a[4], a[5], a[6], a[7] })); }
S(BCryptVerify) { u64 t[12]; RET(engine(c, "bcrypt", "BCryptVerifySignature", 7, (u64[]){ wow_ptr64(a[0]), pad64(a[1], a[6], t), a[2], a[3], a[4], a[5], a[6] })); }

// ======== struct có con trỏ nằm trong vùng đệm của chương trình ========
// GDI+: mảng ImageCodecInfo 104 byte trong engine, 76 byte ở đây; chuỗi nằm sau mảng
static u32 keep_blob(u64 at, size_t n) { // dữ liệu tĩnh của engine: một bản ở vùng thấp, sống mãi
    static struct { u64 at; u32 low; } t[512]; static u32 used; static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER; u32 r = 0;
    if (!(at >> 31)) return (u32)at;
    pthread_mutex_lock(&mu);
    for (u32 k = 0; k < used && !r; k++) if (t[k].at == at) r = t[k].low;
    if (!r) { void *p = wow_malloc(n); if (p) memcpy(p, PTR(void, at), n); r = (u32)(u64)p; if (used < 512) t[used].at = at, t[used++].low = r; }
    pthread_mutex_unlock(&mu);
    return r;
}
static bool codecs(Cpu *c, const char *name, u32 *a, u64 *out) {
    u32 n = a[0], *o = PTR(u32, a[2]);
    if (!o || n > 64 || a[1] < 76 * n) RET(2);
    u8 *t = wow_calloc(1, a[1] + 104u); if (!t) RET(3);
    u64 r = engine(c, "gdiplus", name, 3, (u64[]){ n, a[1], (u64)t });
    if (!(u32)r) for (u32 k = 0; k < n; k++) { // chuỗi mà engine đặt trong vùng đệm thì chép vào phần sau mảng của chương trình
        const u8 *q = t + 104 * k; u32 *w = o + 19 * k; u64 v;
        memcpy(w, q, 32);
        for (int j = 0; j < 5; j++) { memcpy(&v, q + 32 + 8 * j, 8); w[8 + j] = v >= (u64)t && v < (u64)t + a[1] ? a[2] + (u32)(v - (u64)t) : v ? keep_blob(v, 2 * (wlen(PTR(u16, v)) + 1)) : 0; }
        memcpy(w + 13, q + 72, 16); u32 sig = w[15] * w[16];
        for (int j = 0; j < 2; j++) { memcpy(&v, q + 88 + 8 * j, 8); w[17 + j] = v >= (u64)t && v < (u64)t + a[1] ? a[2] + (u32)(v - (u64)t) : v ? keep_blob(v, sig) : 0; }
    }
    if (!(u32)r && a[1] > 104 * n) memcpy(PTR(u8, a[2]) + 104 * n, t + 104 * n, a[1] - 104 * n);
    wow_free(t);
    RET(r);
}
S(GdipEncoders) { return codecs(c, "GdipGetImageEncoders", a, out); }
S(GdipDecoders) { return codecs(c, "GdipGetImageDecoders", a, out); }
// Token: các lớp mà kết quả có con trỏ PSID trỏ vào chính vùng đệm. Bộ cài hay hỏi để biết có quyền quản trị không
S(TokenInfo) { // (token, lớp, vùng đệm, cỡ, *cỡ cần)
    u32 cls = a[1], *o = PTR(u32, a[2]), need = 0;
    bool one = cls == 1 || cls == 25, bare = cls == 4 || cls == 5, many = cls == 2 || cls == 11;
    if (!one && !bare && !many) return false;
    u8 *t = wow_calloc(1, 65536); u64 h = wow_ptr64(a[0]);
    if (!t) RET(0);
    if (!(u32)engine(c, "advapi32", "GetTokenInformation", 5, (u64[]){ h, cls, (u64)t, 65536, (u64)&need })) { wow_free(t); RET(0); }
    u32 n = many ? *(u32 *)(void *)t : 1, head = bare ? 4 : one ? 8 : 4 + 8 * n, at = head, from = many ? 8 : 0, step = bare ? 8 : 16;
    for (u32 k = 0; k < n; k++) { u64 s; memcpy(&s, t + from + step * k, 8); at += s ? 8 + 4u * PTR(u8, s)[1] : 0; }
    if (a[4]) *PTR(u32, a[4]) = at;
    if (!o || a[3] < at) { wow_free(t); set_err(c, 122); RET(0); }
    u8 *put = PTR(u8, a[2]) + head; if (many) o[0] = n;
    for (u32 k = 0; k < n; k++) {
        u64 s; memcpy(&s, t + from + step * k, 8); u32 len = s ? 8 + 4u * PTR(u8, s)[1] : 0, *e = bare ? o : one ? o : o + 1 + 2 * k;
        if (s) memcpy(put, PTR(void, s), len);
        e[0] = s ? (u32)(u64)put : 0; if (!bare) memcpy(&e[1], t + from + step * k + 8, 4);
        put += len;
    }
    wow_free(t);
    RET(1);
}
S(ProcAttr) { // UpdateProcThreadAttribute: danh sách handle 4 byte thành 8 byte. Hệ thống giữ con trỏ tới giá trị nên bản đổi phải sống lâu
    static struct { u32 at; void *p; } t[64]; static u32 turn; static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER; u32 kind = a[2] & 0xffff, n = a[4] / 4;
    if ((kind != 2 && kind != 0) || !a[3] || !n || a[4] & 3 || n > 4096) return false;
    u64 *v = wow_calloc(n, 8);
    if (!v) { set_err(c, 8); RET(0); }
    for (u32 k = 0; k < n; k++) v[k] = wow_ptr64(PTR(u32, a[3])[k]);
    pthread_mutex_lock(&mu); u32 k = turn++ % 64; wow_free(t[k].p); t[k].p = v; pthread_mutex_unlock(&mu);
    RET(engine(c, "kernel32", "UpdateProcThreadAttribute", 7, (u64[]){ a[0], a[1], a[2], (u64)v, 8ull * n, 0, 0 }));
}
S(WorkingSetEx) { // mảng { địa chỉ, thuộc tính }
    u32 n = a[2] / 8, *o = PTR(u32, a[1]); u64 *v = n <= 1 << 20 ? calloc(n + 1u, 16) : NULL;
    if (!v) { set_err(c, 8); RET(0); }
    for (u32 k = 0; k < n; k++) v[2 * k] = o[2 * k];
    u64 r = engine(c, "kernel32", "K32QueryWorkingSetEx", 3, (u64[]){ wow_ptr64(a[0]), (u64)v, 16 * n });
    for (u32 k = 0; k < n; k++) o[2 * k + 1] = (u32)v[2 * k + 1];
    free(v);
    RET(r);
}
// SYNCHRONIZATION_BARRIER: 24 byte ở đây, engine dùng 16 byte đầu nên đưa thẳng, chỉ lúc khởi tạo mới phải tránh ghi quá
S(BarInit) { u64 t[4] = { 0 }; u64 r = engine(c, "kernel32", "InitializeSynchronizationBarrier", 3, (u64[]){ (u64)t, a[1], a[2] }); if ((u32)r) memcpy(PTR(void, a[0]), t, 24); RET(r); }
S(BarEnter) { RET(engine(c, "kernel32", "EnterSynchronizationBarrier", 2, (u64[]){ a[0], a[1] })); }
S(BarDelete) { RET(engine(c, "kernel32", "DeleteSynchronizationBarrier", 1, (u64[]){ a[0] })); }
// OUTLINETEXTMETRIC: bốn tên phông nằm sau struct, trong struct chỉ có khoảng cách tới chúng
static bool otm(Cpu *c, u32 *a, bool w, u64 *out) {
    int k = wow_named[w ? WL_OTMW : WL_OTMA]; const char *name = w ? "GetOutlineTextMetricsW" : "GetOutlineTextMetricsA";
    if (k < 0) return false;
    const WowLayout *l = &wow_layouts[k]; u32 less = (u32)(l->size64 - l->size32); u64 h = wow_ptr64(a[0]);
    u32 need = (u32)engine(c, "gdi32", name, 3, (u64[]){ h, 0, 0 });
    if (!need || !a[2]) RET(need ? need - less : 0);
    u8 *t = calloc(1, need + 16u); if (!t) RET(0);
    if (!(u32)engine(c, "gdi32", name, 3, (u64[]){ h, need, (u64)t })) { free(t); RET(0); }
    for (int j = 0; j < 4; j++) { u64 at; u8 *p = t + ((l->size64 - 32u) & ~7u) + 8 * j; memcpy(&at, p, 8); if (at >= less) at -= less; memcpy(p, &at, 8); }
    u32 *q = calloc(1, need + 16u); if (!q) { free(t); RET(0); }
    wow_conv(l, t, q, false); if (need > l->size64) memcpy((u8 *)q + l->size32, t + l->size64, need - l->size64);
    q[0] = need - less; memcpy(PTR(void, a[2]), q, a[1] < need - less ? a[1] : need - less);
    free(t); free(q);
    RET(need - less);
}
S(OtmA) { return otm(c, a, false, out); }
S(OtmW) { return otm(c, a, true, out); }
// URL_COMPONENTS của WinHTTP và WinINet: 60 byte ở đây, 104 byte trong engine
static const struct { u8 o32, o64, ptr; } urlc[] = { { 0, 0, 0 }, { 4, 8, 1 }, { 8, 16, 0 }, { 12, 20, 0 }, { 16, 24, 1 }, { 20, 32, 0 }, { 24, 36, 0 }, { 28, 40, 1 }, { 32, 48, 0 }, { 36, 56, 1 }, { 40, 64, 0 }, { 44, 72, 1 }, { 48, 80, 0 }, { 52, 88, 1 }, { 56, 96, 0 } };
static bool url(Cpu *c, const char *dll, const char *name, int at, u32 *a, u64 *out) {
    u64 t[13] = { 0 }; u32 *o = PTR(u32, a[at]);
    if (!o || o[0] != 60) return false;
    for (size_t k = 0; k < sizeof urlc / sizeof *urlc; k++) { u32 v = o[urlc[k].o32 / 4]; if (urlc[k].ptr) t[urlc[k].o64 / 8] = wow_ptr64(v); else memcpy((u8 *)t + urlc[k].o64, &v, 4); }
    u32 cb = 104; memcpy(t, &cb, 4);
    u64 v[4] = { a[0], a[1], a[2], a[3] }; v[at] = (u64)t; *out = engine(c, dll, name, 4, v);
    if (at) for (size_t k = 1; k < sizeof urlc / sizeof *urlc; k++) { if (urlc[k].ptr) o[urlc[k].o32 / 4] = wow_ptr32(t[urlc[k].o64 / 8]); else memcpy(&o[urlc[k].o32 / 4], (u8 *)t + urlc[k].o64, 4); }
    return true;
}
S(CrackH) { return url(c, "winhttp", "WinHttpCrackUrl", 3, a, out); }
S(MakeH) { return url(c, "winhttp", "WinHttpCreateUrl", 0, a, out); }
S(CrackA) { return url(c, "wininet", "InternetCrackUrlA", 3, a, out); }
S(CrackW) { return url(c, "wininet", "InternetCrackUrlW", 3, a, out); }
S(MakeA) { return url(c, "wininet", "InternetCreateUrlA", 0, a, out); }
S(MakeW) { return url(c, "wininet", "InternetCreateUrlW", 0, a, out); }
// IP_ADAPTER_INFO: 704 byte trong engine, 640 byte ở đây (thời gian 32 bit). Chỉ đưa địa chỉ đầu của mỗi danh sách
static void ip_low(const u8 *q, u8 *o) { memset(o, 0, 4); memcpy(o + 4, q + 8, 36); }
S(AdaptersInfo) {
    u32 *size = PTR(u32, a[1]), need = 0, n = 0;
    if (!size) RET(87);
    u32 r = (u32)engine(c, "iphlpapi", "GetAdaptersInfo", 2, (u64[]){ 0, (u64)&need });
    if (r != 111) RET(r);
    u8 *t = calloc(1, need + 704u), *o = PTR(u8, a[0]);
    if (!t) RET(8);
    r = (u32)engine(c, "iphlpapi", "GetAdaptersInfo", 2, (u64[]){ (u64)t, (u64)&need });
    if (!r) for (u64 at = (u64)t; at; memcpy(&at, PTR(void, at), 8)) n++;
    if (!r && (!o || *size < 640 * n)) { *size = 640 * n; r = 111; }
    else if (!r) {
        u64 at = (u64)t; *size = 640 * n;
        for (u32 k = 0; k < n; k++, o += 640) {
            const u8 *q = PTR(u8, at); u64 v; memset(o, 0, 640); memcpy(&at, q, 8);
            u32 next = at ? (u32)(u64)(o + 640) : 0; memcpy(o, &next, 4); memcpy(o + 4, q + 8, 420);
            ip_low(q + 440, o + 428); ip_low(q + 488, o + 468); ip_low(q + 536, o + 508); memcpy(o + 548, q + 584, 4); ip_low(q + 592, o + 552); ip_low(q + 640, o + 592);
            memcpy(&v, q + 688, 8); memcpy(o + 632, &v, 4); memcpy(&v, q + 696, 8); memcpy(o + 636, &v, 4);
        }
    }
    free(t);
    RET(r);
}
// Các con trỏ do nt_net.c trả đều nằm trong cùng khối. Thu gọn từng nút
// tại chỗ để giữ địa chỉ của chuỗi, socket và nút kế tiếp.
static u32 low_field(const u8 *p) { u32 v; memcpy(&v,p,4); return v; }
static void address_list(u32 node, u32 bytes) {
    while (node) {
        u8 *p = PTR(u8,node);
        u32 next = low_field(p+8), addr = low_field(p+16), len = low_field(p+24);
        memcpy(p,&bytes,4); memcpy(p+12,&addr,4); memcpy(p+16,&len,4);
        if (bytes == 48) memmove(p+20,p+32,25);
        node = next;
    }
}
S(AdaptersAddresses) {
    if (!a[4] || a[2]) RET(87);
    u32 r = (u32)engine(c,"iphlpapi","GetAdaptersAddresses",5,(u64[]){a[0],a[1],0,a[3],a[4]});
    if (r) RET(r);
    for (u32 at = a[3]; at; ) {
        u8 *p = PTR(u8,at);
        u32 next = low_field(p+8), prefix = low_field(p+176);
        address_list(low_field(p+24),48);
        address_list(low_field(p+48),24);
        address_list(low_field(p+208),24);
        for (u32 q = prefix; q; q = low_field(PTR(u8,q)+8))
            memcpy(PTR(u8,q)+20,PTR(u8,q)+32,4);
        address_list(prefix,24);
        u32 *v = (u32 *)p;
        v[0] = 376;
        for (int i = 0; i < 9; ++i) v[2+i] = low_field(p+8+8*i);
        memmove(p+44,p+80,96);
        v[35] = prefix;
        memmove(p+144,p+184,16);
        v[40] = low_field(p+200); v[41] = low_field(p+208);
        memmove(p+168,p+216,16);
        memset(p+184,0,8);
        memmove(p+192,p+248,28);
        memset(p+220,0,156);
        at = next;
    }
    RET(0);
}
// nt_net.c chỉ tạo DNS_RECORD loại A và AAAA. Sao chép tên và dữ liệu
// vào cùng một khối thấp để DnsRecordListFree duyệt được bằng con trỏ x86.
static bool dns32(Cpu *c, u32 *a, u64 *out, bool wide) {
    if (!a[4]) RET(87);
    u64 first = 0;
    u32 *head = PTR(u32,a[4]), *tail = head;
    *head = 0;
    u32 r = (u32)engine(c,"dnsapi",wide ? "DnsQuery_W" : "DnsQuery_A",6,
                        (u64[]){a[0],a[1],a[2],a[3],(u64)&first,a[5]});
    if (r) RET(r);
    for (u64 at = first; at; at = *PTR(u64,at)) {
        u64 name = PTR(u64,at)[1];
        size_t bytes = wide ? 2*(wlen(PTR(u16,name))+1) : strlen(PTR(char,name))+1;
        u8 *rec = wow_calloc(1,80+bytes);
        if (!rec) {
            while (*head) { u32 *p = PTR(u32,*head); *head = p[0]; wow_free(p); }
            r = 8;
            break;
        }
        *tail = (u32)(u64)rec;
        tail = (u32 *)rec;
        tail[1] = (u32)(u64)(rec+80);
        memcpy(rec+8,PTR(void,at+16),32);
        memcpy(rec+80,PTR(void,name),bytes);
    }
    engine(c,"dnsapi","DnsFree",2,(u64[]){first,1});
    RET(r);
}
S(DnsA) { return dns32(c,a,out,false); }
S(DnsW) { return dns32(c,a,out,true); }
S(DnsFree) {
    if (a[1] > 1) return false;
    for (u32 p = a[0], next; p; p = next) {
        next = *PTR(u32,p);
        wow_free(PTR(void,p));
    }
    RET(0);
}
S(NetworkParams) {
    if (!a[1]) RET(87);
    u32 *len = PTR(u32,a[1]), n = 768;
    _Alignas(8) u8 buf[768];
    u32 r = (u32)engine(c,"iphlpapi","GetNetworkParams",2,(u64[]){(u64)buf,(u64)&n});
    if (r) RET(r);
    if (n < 600 || n > sizeof buf || (n-600)%48) RET(13);
    u32 count = 1+(n-600)/48, need = 584+40*(count-1), cap = *len;
    *len = need;
    if (!a[0] || cap < need) RET(111);
    u8 *p = PTR(u8,a[0]);
    memset(p,0,need); memcpy(p,buf,264); memcpy(p+308,buf+320,276);
    for (u32 i = 0; i < count; ++i) {
        u32 dst = i ? 584+40*(i-1) : 268, src = i ? 600+48*(i-1) : 272;
        if (i+1 < count) *PTR(u32,a[0]+dst) = a[0]+584+40*i;
        memcpy(p+dst+4,buf+src+8,36);
    }
    RET(0);
}
S(MemoryInfo) {
    if (!a[1] || a[2] < 40) { set_err(c,122); RET(0); }
    u64 v[10]; u32 *p = PTR(u32,a[1]), bytes = a[2] >= 44 ? 44 : 40;
    if (!engine(c,"psapi","GetProcessMemoryInfo",3,(u64[]){wow_ptr64(a[0]),(u64)v,bytes == 44 ? 80 : 72})) RET(0);
    p[0] = bytes; p[1] = (u32)(v[0] >> 32);
    for (u32 i = 2; i < bytes/4; ++i) p[i] = v[i-1] > UINT32_MAX ? UINT32_MAX : (u32)v[i-1];
    RET(1);
}
S(DecodeEx) {
    if (!a[6] || !(a[4] & 0x8000)) return false;
    if (a[5]) { log_api("CryptDecodeObjectEx x86: allocator"); set_err(c,50); RET(0); }
    u64 ptr = 0;
    u32 ok = (u32)engine(c,"crypt32","CryptDecodeObjectEx",8,(u64[]){a[0],a[1],a[2],a[3],a[4],a[5],(u64)&ptr,a[7]});
    if (!ok) RET(0);
    if (a[1] == 8 && ptr && a[7] && *PTR(u32,a[7]) >= 48) {
        u32 *p = PTR(u32,ptr);
        for (int i = 1; i < 6; ++i) p[i] = p[i*2];
    }
    *PTR(u32,a[6]) = wow_ptr32(ptr);
    RET(1);
}
S(StringPair) {
    if (!a[0] || !a[1]) RET(0xc000000d);
    u32 *p = PTR(u32,a[0]), *q = PTR(u32,a[1]);
    u64 x[] = { low_field((u8 *)p) | (u64)p[1]<<32,p[2] };
    u64 y[] = { low_field((u8 *)q) | (u64)q[1]<<32,q[2] };
    RET(engine(c,"advapi32","SystemFunction032",2,(u64[]){(u64)x,(u64)y}));
}
S(ArgvW) { // mảng con trỏ 8 byte thành 4 byte, một khối để LocalFree trả được cả
    i32 n = 0; u64 r = engine(c, "shell32", "CommandLineToArgvW", 2, (u64[]){ a[0], (u64)&n }); const u64 *v = PTR(u64, r); size_t z = 4 * ((size_t)(n > 0 ? n : 0) + 1);
    if (!r || n < 0) RET(0);
    for (i32 k = 0; k < n; k++) z += 2 * (wlen(PTR(u16, v[k])) + 1);
    u32 o = (u32)engine(c, "kernel32", "LocalAlloc", 2, (u64[]){ 0x40, z }), at = o + 4 * ((u32)n + 1);
    if (o) for (i32 k = 0; k < n; k++) { u32 len = 2 * (u32)(wlen(PTR(u16, v[k])) + 1); memcpy(PTR(void, at), PTR(void, v[k]), len); PTR(u32, o)[k] = at; at += len; }
    if (o && a[1]) *PTR(i32, a[1]) = n;
    engine(c, "kernel32", "LocalFree", 1, &r);
    RET(o);
}

// AM_MEDIA_TYPE do engine cấp: bản 64 bit dài 88 byte với con trỏ 8 byte, chương trình 32 bit đọc bản 72 byte
S(MfAmType) {
    u64 am = 0; const u32 r = (u32)engine(c, "mfplat", "MFCreateAMMediaTypeFromMFMediaType", 3, (u64[]){ wow_obj64(a[0], wow_iface_named("IMFMediaType")), (u64)&a[1], a[5] ? (u64)&am : 0 });
    if (a[5]) *PTR(u32, a[5]) = 0;
    if (r || !am) RET(r);
    const u8 *v = PTR(u8, am); const u32 n = *(const u32 *)(v + 72), data = n ? (u32)(u64)wow_malloc(n) : 0; u8 *low = wow_malloc(72);
    if (low) { memcpy(low, v, 60); *(u32 *)(low + 60) = 0; *(u32 *)(low + 64) = data ? n : 0; *(u32 *)(low + 68) = data; if (data) memcpy(PTR(void, data), PTR(void, *(const u64 *)(v + 80)), n); *PTR(u32, a[5]) = (u32)(u64)low; }
    if (*(const u64 *)(v + 80)) engine(c, "ole32", "CoTaskMemFree", 1, (u64[]){ *(const u64 *)(v + 80) });
    engine(c, "ole32", "CoTaskMemFree", 1, &am);
    RET(low ? r : 0x8007000eu);
}

static void us64(u64 *o, u32 at) { const u32 *u = PTR(u32, at); o[0] = u[0]; o[1] = wow_ptr64(u[1]); }
S(NtLoadDriver) { u64 us[2]; if (!a[0]) RET(0xC000000Du); us64(us, a[0]); RET(engine(c, "ntdll", "NtLoadDriver", 1, (u64[]){ (u64)us })); }
S(NtUnloadDriver) { u64 us[2]; if (!a[0]) RET(0xC000000Du); us64(us, a[0]); RET(engine(c, "ntdll", "NtUnloadDriver", 1, (u64[]){ (u64)us })); }
