// Khung nhỏ cho đối tượng COM viết bằng C: số đếm, QueryInterface theo danh sách IID, và cách gọi đối tượng của chương trình. Chỉ nt_dwrite.c và nt_d2d.c dùng.
#pragma once
#include "nt_ext.h"
#define M(cls, n) static u64 cls##_##n(__attribute__((unused)) Cpu *c)
#define LEN(a) ((int)(sizeof(a) / sizeof(*(a))))
#define VT(name, iface) com_vtable(iface, vt_##name, LEN(vt_##name))
#define E_NOTIMPL 0x80004001u
#define E_NOINTERFACE 0x80004002u
#define E_POINTER 0x80004003u
#define E_FAIL 0x80004005u
#define E_OUTOFMEMORY 0x8007000Eu
#define E_INVALIDARG 0x80070057u
#define OUT(i) void **out = P(void *, i); if (!out) return E_INVALIDARG; *out = NULL
#define GIVE(x) return (*out = (x)) ? 0u : E_OUTOFMEMORY
typedef struct Ob { u64 vt; _Atomic u32 ref; const Guid *ids; int idn; void (*fin)(void *); } Ob;
static inline u32 com_qi(void *o, const Guid *iid, void **out) { u64 a[2] = { (u64)iid, (u64)out }; return com_call(o, 0, 2, a); }
static inline void *com_addref(void *o) { if (o) com_call(o, 1, 0, NULL); return o; }
static inline void com_release(void *o) { if (o) com_call(o, 2, 0, NULL); }
static inline u64 fbits(float f) { u32 u; memcpy(&u, &f, 4); return u; } // số thực đưa qua com_call
static inline u32 ccall(void *o, int slot, int n, const u64 *a) { for (int i = 0; i < n && i < 3; i++) self->cpu.x[i + 1].q[0] = a[i]; return com_call(o, slot, n, a); } // như com_call, và ba tham số đầu có thể là số thực. Đọc xong tham số thực của mình rồi mới gọi
static void *ob_new(size_t size, u64 vt, const Guid *ids, int idn, void (*fin)(void *)) { Ob *o = calloc(1, size); if (o) { o->vt = vt; atomic_init(&o->ref, 1); o->ids = ids; o->idn = idn; o->fin = fin; } return o; }
static u32 ob_put(void *p) { Ob *o = p; if (!o) return 0; const u32 n = atomic_fetch_sub(&o->ref, 1) - 1; if (!n) { if (o->fin) o->fin(o); free(o); } return n; }
static inline void *ob_keep(void *p) { if (p) atomic_fetch_add(&((Ob *)p)->ref, 1); return p; }
static u32 ob_qi(Ob *o, const Guid *iid, void **out) {
    static const Guid unk = { 0, 0, 0, { 0xc0, 0, 0, 0, 0, 0, 0, 0x46 } };
    if (!out) return E_POINTER;
    *out = NULL;
    if (!iid) return E_INVALIDARG;
    bool ok = guid_eq(iid, &unk);
    for (int i = 0; i < o->idn && !ok; i++) ok = guid_eq(iid, &o->ids[i]);
    if (!ok) { log_api("không có giao diện %08x", iid->a); return E_NOINTERFACE; }
    *out = ob_keep(o);
    return 0;
}
M(o, QueryInterface) { return ob_qi(P(Ob, 0), P(Guid, 1), P(void *, 2)); }
M(o, AddRef) { return atomic_fetch_add(&P(Ob, 0)->ref, 1) + 1; }
M(o, Release) { return ob_put(P(Ob, 0)); }
// Tô hình bằng CPU (nt_d2d.c): mỗi cạnh là x0, y0, x1, y1 theo điểm ảnh, y xuống. Trả độ phủ 0..255 của khung box (đã cắt theo clip), NULL nếu rỗng. Người gọi free.
u8 *cov_fill(const float *edge, int n, bool even_odd, const i32 clip[4], i32 box[4]);
typedef struct { float *e; int n, cap; } Edges;
void edges_add(Edges *o, float x0, float y0, float x1, float y1);
void edges_curve(Edges *o, const float p[8]); // cong bậc ba, bốn điểm
