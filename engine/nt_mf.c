// Media Foundation: đọc phim và nhạc qua IMFSourceReader, cùng các đối tượng đi kèm (thuộc tính, kiểu, mẫu, đệm, luồng byte, hàng đợi việc).
// Mẫu luôn nằm trong bộ nhớ thường. Phần giải mã ở mf_*.c. MFT và MediaSession chưa có: trả lỗi đúng kiểu.
#define _GNU_SOURCE
#include "nt_ext.h"
#include "mf_dec.h"
#include <stdarg.h>
#include <unistd.h>

bool thread_start_host(void (*fn)(void *), void *arg); // nt_thread.c

#define UNUSED __attribute__((unused))
#define F(n) static u64 f_##n(Cpu *c UNUSED)
#define COUNT(a) (int)(sizeof(a) / sizeof(*(a)))
#define MIN(a, b) ((a) < (b) ? (a) : (b))
#define MAX(a, b) ((a) > (b) ? (a) : (b))
enum { S_OK = 0, S_FALSE = 1 };
#define E_NOTIMPL 0x80004001u
#define E_NOINTERFACE 0x80004002u
#define E_POINTER 0x80004003u
#define E_OUTOFMEMORY 0x8007000Eu
#define E_INVALIDARG 0x80070057u
#define MF_E(n) (0xC00D0000u | (n))
#define E_BUFFERTOOSMALL MF_E(0x36B1)
#define E_REQUEST MF_E(0x36B2)
#define E_STREAMNUMBER MF_E(0x36B3)
#define E_MEDIATYPE MF_E(0x36B4)
#define E_NO_MORE_TYPES MF_E(0x36B9)
#define E_SERVICE MF_E(0x36BA)
#define E_ATTRTYPE MF_E(0x36BD)
#define E_BYTESTREAM MF_E(0x36C4)
#define E_ATTR MF_E(0x36E6)
#define E_CODEC MF_E(0x5212)
#define GUID(n, ...) static const Guid n = { __VA_ARGS__ }
GUID(IID_IUnknown, 0, 0, 0, { 0xc0, 0, 0, 0, 0, 0, 0, 0x46 });
GUID(IID_IMFAttributes, 0x2cd2d921, 0xc447, 0x44a7, { 0xa1, 0x3c, 0x4a, 0xda, 0xbf, 0xc2, 0x47, 0xe3 });
GUID(IID_IMFMediaType, 0x44ae0fa8, 0xea31, 0x4109, { 0x8d, 0x2e, 0x4c, 0xae, 0x49, 0x97, 0xc5, 0x55 });
GUID(IID_IMFSample, 0xc40a00f2, 0xb93a, 0x4d80, { 0xae, 0x8c, 0x5a, 0x1c, 0x63, 0x4f, 0x58, 0xe4 });
GUID(IID_IMFMediaBuffer, 0x045fa593, 0x8799, 0x42b8, { 0xbc, 0x8d, 0x89, 0x68, 0xc6, 0x45, 0x35, 0x07 });
GUID(IID_IMF2DBuffer, 0x7dc9d5f9, 0x9ed9, 0x44ec, { 0x9b, 0xbf, 0x06, 0x00, 0xbb, 0x58, 0x9f, 0xbb });
GUID(IID_IMFByteStream, 0xad4c1b00, 0x4bf7, 0x422f, { 0x91, 0x75, 0x75, 0x66, 0x93, 0xd9, 0x13, 0x0d });
GUID(IID_IMFSourceReader, 0x70ae66f2, 0xc809, 0x4e4f, { 0x89, 0x15, 0xbd, 0xcb, 0x40, 0x6b, 0x79, 0x93 });
GUID(IID_IMFSourceReaderCallback, 0xdeec8d99, 0xfa1d, 0x4d82, { 0x84, 0xc2, 0x2c, 0x89, 0x69, 0x94, 0x48, 0x67 });
GUID(IID_IMFAsyncResult, 0xac6b7889, 0x0740, 0x4d51, { 0x86, 0x19, 0x90, 0x59, 0x94, 0xa5, 0x5c, 0xc6 });
GUID(MT_MAJOR, 0x48eba18e, 0xf8c9, 0x4687, { 0xbf, 0x11, 0x0a, 0x74, 0xc9, 0xf9, 0x6a, 0x8f });
GUID(MT_SUB, 0xf7e34c9a, 0x42e8, 0x4714, { 0xb7, 0x4b, 0xcb, 0x29, 0xd7, 0x2c, 0x35, 0xe5 });
GUID(MT_INDEP, 0xc9173739, 0x5e56, 0x461c, { 0xb7, 0x13, 0x46, 0xfb, 0x99, 0x5c, 0xb9, 0x5f });
GUID(MT_FRAME_SIZE, 0x1652c33d, 0xd6b2, 0x4012, { 0xb8, 0x34, 0x72, 0x03, 0x08, 0x49, 0xa3, 0x7d });
GUID(MT_FRAME_RATE, 0xc459a2e8, 0x3d2c, 0x4e44, { 0xb1, 0x32, 0xfe, 0xe5, 0x15, 0x6c, 0x7b, 0xb0 });
GUID(MT_PAR, 0xc6376a1e, 0x8d0a, 0x4027, { 0xbe, 0x45, 0x6d, 0x9a, 0x0a, 0xd3, 0x9b, 0xb6 });
GUID(MT_INTERLACE, 0xe2724bb8, 0xe676, 0x4806, { 0xb4, 0xb2, 0xa8, 0xd6, 0xef, 0xb4, 0x4c, 0xcd });
GUID(MT_STRIDE, 0x644b4e48, 0x1e02, 0x4516, { 0xb0, 0xeb, 0xc0, 0x1c, 0xa9, 0xd4, 0x9a, 0xc6 });
GUID(MT_SAMPLE_SIZE, 0xdad3ab78, 0x1990, 0x408b, { 0xbc, 0xe2, 0xeb, 0xa6, 0x73, 0xda, 0xcc, 0x10 });
GUID(MT_FIXED, 0xb8ebefaf, 0xb718, 0x4e04, { 0xb0, 0xa9, 0x11, 0x67, 0x75, 0xe3, 0x32, 0x1b });
GUID(MT_CH, 0x37e48bf5, 0x645e, 0x4c5b, { 0x89, 0xde, 0xad, 0xa9, 0xe2, 0x9b, 0x69, 0x6a });
GUID(MT_RATE, 0x5faeeae7, 0x0290, 0x4c31, { 0x9e, 0x8a, 0xc5, 0x34, 0xf6, 0x8d, 0x9d, 0xba });
GUID(MT_ALIGN, 0x322de230, 0x9eeb, 0x43bd, { 0xab, 0x7a, 0xff, 0x41, 0x22, 0x51, 0x54, 0x1d });
GUID(MT_AVG, 0x1aab75c8, 0xcfef, 0x451c, { 0xab, 0x95, 0xac, 0x03, 0x4b, 0x8e, 0x17, 0x31 });
GUID(MT_BITS, 0xf2deb57f, 0x40fa, 0x4764, { 0xaa, 0x33, 0xed, 0x4f, 0x2d, 0x1f, 0xf6, 0x69 });
GUID(PD_DURATION, 0x6c990d33, 0xbb8e, 0x477a, { 0x85, 0x98, 0x0d, 0x5d, 0x96, 0xfc, 0xd8, 0x8a });
GUID(RD_CHARS, 0x6d23f5c8, 0xc5d7, 0x4a9b, { 0x99, 0x71, 0x5d, 0x11, 0xf8, 0xbc, 0xa8, 0x80 });
GUID(RD_CALLBACK, 0x1e3dbeac, 0xbb43, 0x4c35, { 0xb5, 0x07, 0xcd, 0x64, 0x44, 0x64, 0xc9, 0x65 });
static Guid sub_guid(u32 k) { return (Guid){ k, 0, 0x10, { 0x80, 0, 0, 0xaa, 0, 0x38, 0x9b, 0x71 } }; }
enum { MAJOR_VIDEO = 0x73646976, MAJOR_AUDIO = 0x73647561, SUB_RGB32 = 22, SUB_ARGB32 = 21 };
#define SUB_NV12 CC4('N','V','1','2')
#define SUB_YUY2 CC4('Y','U','Y','2')
#define SUB_IYUV CC4('I','Y','U','V')
#define SUB_I420 CC4('I','4','2','0')

static u32 addref(void *o) { return o ? com_call(o, 1, 0, NULL) : 0; }
static u32 release(void *o) { return o ? com_call(o, 2, 0, NULL) : 0; }

// ======== thuộc tính: phần đầu của kiểu, mẫu và bảng thuộc tính ========

enum { T_U32 = 19, T_U64 = 21, T_R8 = 5, T_GUID = 72, T_STR = 31, T_BLOB = 0x1011, T_UNK = 13 };
typedef struct { Guid key; u32 type, n; union { u64 u; double d; Guid g; void *p; }; } Item; // n: số byte của chữ (không kể số 0) hoặc blob
typedef struct Attr {
    u64 vt; _Atomic u32 ref; int kind; void (*destroy)(struct Attr *);
    pthread_mutex_t mu; Item *it; u32 n, cap;
} Attr;                                            // kind: 0 thuộc tính, 1 kiểu, 2 mẫu
#define A(i) P(Attr, i)
static Item *find(Attr *a, const Guid *k) { for (u32 i = 0; i < a->n; i++) if (guid_eq(&a->it[i].key, k)) return &a->it[i]; return NULL; }
static void item_clear(Item *t) { if (t->type == T_UNK) release(t->p); else if (t->type == T_STR || t->type == T_BLOB) free(t->p); }
static u32 put(Attr *a, const Guid *k, u32 type, const void *v, u32 n) {
    Item t = { *k, type, n, { 0 } };
    if (type == T_STR || type == T_BLOB) { t.p = calloc(1, n + 2u); if (!t.p) return E_OUTOFMEMORY; if (n) memcpy(t.p, v, n); }
    else if (type == T_UNK) { t.p = (void *)v; addref(t.p); }
    else if (type == T_GUID) t.g = *(const Guid *)v; else memcpy(&t.u, v, type == T_U32 ? 4 : 8);
    pthread_mutex_lock(&a->mu);
    Item *o = find(a, k), old = { 0 };
    if (o) { old = *o; *o = t; }
    else {
        if (a->n == a->cap) { Item *q = realloc(a->it, (a->cap + 16) * sizeof *q); if (!q) { pthread_mutex_unlock(&a->mu); item_clear(&t); return E_OUTOFMEMORY; } a->it = q; a->cap += 16; }
        a->it[a->n++] = t;
    }
    pthread_mutex_unlock(&a->mu);
    item_clear(&old);
    return S_OK;
}
static void put32(Attr *a, const Guid *k, u32 v) { put(a, k, T_U32, &v, 0); }
static void put64(Attr *a, const Guid *k, u64 v) { put(a, k, T_U64, &v, 0); }
static void putg(Attr *a, const Guid *k, Guid g) { put(a, k, T_GUID, &g, 0); }
static bool val(Attr *a, const Guid *k, u32 type, Item *o) { pthread_mutex_lock(&a->mu); const Item *t = find(a, k); if (t) *o = *t; pthread_mutex_unlock(&a->mu); return t && o->type == type; }
static u32 get32(Attr *a, const Guid *k, u32 def) { Item t; return val(a, k, T_U32, &t) ? (u32)t.u : def; }
static u32 miss(Attr *a, const Guid *k) { Item t; return val(a, k, 0, &t) || find(a, k) ? E_ATTRTYPE : E_ATTR; }
static u32 to_variant(const Item *t, u8 *v) {
    memset(v, 0, 24); *(u16 *)v = (u16)t->type;
    if (t->type == T_GUID) { Guid *g = proc_alloc(16, false); if (!g) return E_OUTOFMEMORY; *g = t->g; *(void **)(v + 8) = g; }
    else if (t->type == T_STR) { void *p = proc_alloc(t->n + 2u, false); if (!p) return E_OUTOFMEMORY; memcpy(p, t->p, t->n + 2u); *(void **)(v + 8) = p; }
    else if (t->type == T_BLOB) { void *p = proc_alloc(t->n + 1u, false); if (!p) return E_OUTOFMEMORY; memcpy(p, t->p, t->n); *(u32 *)(v + 8) = t->n; *(void **)(v + 16) = p; }
    else { *(u64 *)(v + 8) = t->u; if (t->type == T_UNK) addref(t->p); }
    return S_OK;
}
F(at_qi) {
    Attr *a = A(0); const Guid *g = P(Guid, 1); u64 *o = P(u64, 2);
    if (!o) return E_POINTER;
    *o = 0;
    if (!guid_eq(g, &IID_IUnknown) && !guid_eq(g, &IID_IMFAttributes) && !(a->kind == 1 && guid_eq(g, &IID_IMFMediaType)) && !(a->kind == 2 && guid_eq(g, &IID_IMFSample))) return E_NOINTERFACE;
    atomic_fetch_add(&a->ref, 1); *o = (u64)a;
    return S_OK;
}
F(at_addref) { return atomic_fetch_add(&A(0)->ref, 1) + 1; }
F(at_release) { Attr *a = A(0); const u32 n = atomic_fetch_sub(&a->ref, 1) - 1; if (!n) { if (a->destroy) a->destroy(a); for (u32 i = 0; i < a->n; i++) item_clear(&a->it[i]); free(a->it); free(a); } return n; }
F(at_GetItem) { Attr *a = A(0); const Item *t = find(a, P(Guid, 1)); if (!t) return E_ATTR; return P(u8, 2) ? to_variant(t, P(u8, 2)) : S_OK; }
F(at_GetItemType) { const Item *t = find(A(0), P(Guid, 1)); if (!t) return E_ATTR; *P(u32, 2) = t->type; return S_OK; }
static bool same(const Item *a, const Item *b) { return a->type == b->type && (a->type == T_GUID ? guid_eq(&a->g, &b->g) : a->type == T_STR || a->type == T_BLOB ? a->n == b->n && !memcmp(a->p, b->p, a->n) : a->u == b->u); }
F(at_CompareItem) { const Item *t = find(A(0), P(Guid, 1)); const u8 *v = P(u8, 2); *P(u32, 3) = t && v && *(const u16 *)v == t->type && (t->type == T_GUID ? guid_eq(*(Guid *const *)(v + 8), &t->g) : t->type == T_U32 ? *(const u32 *)(v + 8) == (u32)t->u : *(const u64 *)(v + 8) == t->u); return S_OK; }
F(at_Compare) { Attr *a = A(0), *b = A(1); const u32 how = U32(2); bool r = true; if (!b || !P(u32, 3)) return E_POINTER; if (how == 2 && a->n != b->n) r = false; Attr *x = how == 1 || (how == 4 && b->n < a->n) ? b : a, *y = x == a ? b : a; for (u32 i = 0; i < x->n && r; i++) { const Item *t = find(y, &x->it[i].key); if (how == 3 ? t && !same(t, &x->it[i]) : !t || !same(t, &x->it[i])) r = false; } *P(u32, 3) = r; return S_OK; }
F(at_GetUINT32) { Item t; if (!val(A(0), P(Guid, 1), T_U32, &t)) return miss(A(0), P(Guid, 1)); *P(u32, 2) = (u32)t.u; return S_OK; }
F(at_GetUINT64) { Item t; if (!val(A(0), P(Guid, 1), T_U64, &t)) return miss(A(0), P(Guid, 1)); *P(u64, 2) = t.u; return S_OK; }
F(at_GetDouble) { Item t; if (!val(A(0), P(Guid, 1), T_R8, &t)) return miss(A(0), P(Guid, 1)); *P(u64, 2) = t.u; return S_OK; }
F(at_GetGUID) { Item t; if (!val(A(0), P(Guid, 1), T_GUID, &t)) return miss(A(0), P(Guid, 1)); *P(Guid, 2) = t.g; return S_OK; }
F(at_GetStringLength) { Item t; if (!val(A(0), P(Guid, 1), T_STR, &t)) return miss(A(0), P(Guid, 1)); *P(u32, 2) = t.n / 2; return S_OK; }
F(at_GetString) { Item t; if (!val(A(0), P(Guid, 1), T_STR, &t)) return miss(A(0), P(Guid, 1)); if (P(u32, 4)) *P(u32, 4) = t.n / 2; if (U32(3) < t.n / 2 + 1) return E_BUFFERTOOSMALL; memcpy(P(u8, 2), t.p, t.n + 2u); return S_OK; }
F(at_GetAllocatedString) { Item t; if (!val(A(0), P(Guid, 1), T_STR, &t)) return miss(A(0), P(Guid, 1)); void *p = proc_alloc(t.n + 2u, false); if (!p) return E_OUTOFMEMORY; memcpy(p, t.p, t.n + 2u); *P(void *, 2) = p; if (P(u32, 3)) *P(u32, 3) = t.n / 2; return S_OK; }
F(at_GetBlobSize) { Item t; if (!val(A(0), P(Guid, 1), T_BLOB, &t)) return miss(A(0), P(Guid, 1)); *P(u32, 2) = t.n; return S_OK; }
F(at_GetBlob) { Item t; if (!val(A(0), P(Guid, 1), T_BLOB, &t)) return miss(A(0), P(Guid, 1)); if (P(u32, 4)) *P(u32, 4) = t.n; if (U32(3) < t.n) return E_BUFFERTOOSMALL; memcpy(P(u8, 2), t.p, t.n); return S_OK; }
F(at_GetAllocatedBlob) { Item t; if (!val(A(0), P(Guid, 1), T_BLOB, &t)) return miss(A(0), P(Guid, 1)); void *p = proc_alloc(t.n + 1u, false); if (!p) return E_OUTOFMEMORY; memcpy(p, t.p, t.n); *P(void *, 2) = p; if (P(u32, 3)) *P(u32, 3) = t.n; return S_OK; }
F(at_GetUnknown) { Item t; if (!val(A(0), P(Guid, 1), T_UNK, &t)) return miss(A(0), P(Guid, 1)); if (!t.p) return E_NOINTERFACE; const u64 a[2] = { arg(c, 2), arg(c, 3) }; return com_call(t.p, 0, 2, a); }
F(at_SetItem) {
    const u8 *v = P(u8, 2); if (!v) return E_POINTER; const u32 t = *(const u16 *)v; Attr *a = A(0); const Guid *k = P(Guid, 1);
    switch (t) { case T_U32: case T_U64: case T_R8: return put(a, k, t, v + 8, 0); case T_GUID: return put(a, k, t, *(void *const *)(v + 8), 0); case T_STR: return put(a, k, t, *(void *const *)(v + 8), (u32)wlen(*(u16 *const *)(v + 8)) * 2); case T_BLOB: return put(a, k, t, *(void *const *)(v + 16), *(const u32 *)(v + 8)); case T_UNK: return put(a, k, t, *(void *const *)(v + 8), 0); }
    return E_ATTRTYPE;
}
F(at_DeleteItem) { Attr *a = A(0); Item old = { 0 }; pthread_mutex_lock(&a->mu); Item *t = find(a, P(Guid, 1)); if (t) { old = *t; *t = a->it[--a->n]; } pthread_mutex_unlock(&a->mu); item_clear(&old); return S_OK; }
F(at_DeleteAllItems) { Attr *a = A(0); while (a->n) item_clear(&a->it[--a->n]); return S_OK; }
F(at_SetUINT32) { const u32 v = U32(2); return put(A(0), P(Guid, 1), T_U32, &v, 0); }
F(at_SetUINT64) { const u64 v = arg(c, 2); return put(A(0), P(Guid, 1), T_U64, &v, 0); }
F(at_SetDouble) { const double v = argd(c, 2); return put(A(0), P(Guid, 1), T_R8, &v, 0); }
F(at_SetGUID) { return P(Guid, 2) ? put(A(0), P(Guid, 1), T_GUID, P(Guid, 2), 0) : E_POINTER; }
F(at_SetString) { return P(u16, 2) ? put(A(0), P(Guid, 1), T_STR, P(u16, 2), (u32)wlen(P(u16, 2)) * 2) : E_POINTER; }
F(at_SetBlob) { return put(A(0), P(Guid, 1), T_BLOB, P(u8, 2), U32(3)); }
F(at_SetUnknown) { return put(A(0), P(Guid, 1), T_UNK, P(void, 2), 0); }
F(ok) { return S_OK; }
F(notimpl) { return E_NOTIMPL; }
F(at_GetCount) { *P(u32, 1) = A(0)->n; return S_OK; }
F(at_GetItemByIndex) { Attr *a = A(0); if (U32(1) >= a->n) return E_INVALIDARG; *P(Guid, 2) = a->it[U32(1)].key; return P(u8, 3) ? to_variant(&a->it[U32(1)], P(u8, 3)) : S_OK; }
static u32 copy_all(Attr *from, Attr *to) { u32 r = 0; for (u32 i = 0; i < from->n && !r; i++) { const Item *t = &from->it[i]; r = put(to, &t->key, t->type, t->type == T_GUID ? (const void *)&t->g : t->type == T_STR || t->type == T_BLOB || t->type == T_UNK ? t->p : (const void *)&t->u, t->n); } return r; }
F(at_CopyAllItems) { Attr *to = A(1); if (!to) return E_POINTER; return copy_all(A(0), to); }
#define ATTR_FNS f_at_qi, f_at_addref, f_at_release, f_at_GetItem, f_at_GetItemType, f_at_CompareItem, f_at_Compare, f_at_GetUINT32, f_at_GetUINT64, f_at_GetDouble, f_at_GetGUID, f_at_GetStringLength, f_at_GetString, f_at_GetAllocatedString, f_at_GetBlobSize, f_at_GetBlob, f_at_GetAllocatedBlob, f_at_GetUnknown, f_at_SetItem, f_at_DeleteItem, f_at_DeleteAllItems, f_at_SetUINT32, f_at_SetUINT64, f_at_SetDouble, f_at_SetGUID, f_at_SetString, f_at_SetBlob, f_at_SetUnknown, f_ok, f_ok, f_at_GetCount, f_at_GetItemByIndex, f_at_CopyAllItems
static const ApiFn v_attr[] = { ATTR_FNS };
static void attr_init(Attr *a, int kind, const char *name, const ApiFn *fn, int n) { a->vt = com_vtable(name, fn, n); atomic_init(&a->ref, 1); a->kind = kind; pthread_mutex_init(&a->mu, NULL); }
F(MFCreateAttributes) { if (!P(void *, 0)) return E_POINTER; Attr *a = calloc(1, sizeof *a); if (!a) return E_OUTOFMEMORY; attr_init(a, 0, "IMFAttributes", v_attr, COUNT(v_attr)); *P(void *, 0) = a; return S_OK; }

// ======== kiểu ========

static u32 sub_of(Attr *a, const Guid *k) { Item t; const Guid base = sub_guid(0); return val(a, k, T_GUID, &t) && !memcmp((u8 *)&t.g + 4, (const u8 *)&base + 4, 12) ? t.g.a : 0; }
static bool compressed(u32 s) { return !(s == SUB_RGB32 || s == SUB_ARGB32 || s == SUB_NV12 || s == SUB_YUY2 || s == SUB_IYUV || s == SUB_I420 || s == 1 || s == 3); }
F(mt_major) { Item t; if (!val(A(0), &MT_MAJOR, T_GUID, &t)) return E_ATTR; *P(Guid, 1) = t.g; return S_OK; }
F(mt_compressed) { *P(u32, 1) = compressed(sub_of(A(0), &MT_SUB)); return S_OK; }
F(mt_equal) { Attr *a = A(0), *b = A(1); if (!b || !P(u32, 2)) return E_POINTER; u32 f = 0; const Guid *k[2] = { &MT_MAJOR, &MT_SUB }; for (int i = 0; i < 2; i++) { Item x, y; if (val(a, k[i], T_GUID, &x) && val(b, k[i], T_GUID, &y) && guid_eq(&x.g, &y.g)) f |= 1u << i; } bool all = a->n == b->n; for (u32 i = 0; i < a->n && all; i++) { const Item *t = find(b, &a->it[i].key); all = t && same(t, &a->it[i]); } if (all) f |= 12; *P(u32, 2) = f; return f == 15 ? S_OK : S_FALSE; }
static const ApiFn v_type[] = { ATTR_FNS, f_mt_major, f_mt_compressed, f_mt_equal, f_notimpl, f_notimpl };
static Attr *type_new(void) { Attr *a = calloc(1, sizeof *a); if (a) attr_init(a, 1, "IMFMediaType", v_type, COUNT(v_type)); return a; }
F(MFCreateMediaType) { if (!P(void *, 0)) return E_POINTER; Attr *a = type_new(); *P(void *, 0) = a; return a ? S_OK : E_OUTOFMEMORY; }

// ======== đệm ========

typedef struct { u64 vt, vt2; _Atomic u32 ref; u8 *mem, *data; u32 max, cur; int pitch, rows; } Buf; // vt2: mặt IMF2DBuffer
static Buf *buf2(void *p) { return (Buf *)((u8 *)p - offsetof(Buf, vt2)); }
static u32 buf_query(Buf *b, const Guid *g, u64 *o) { if (!o) return E_POINTER; *o = 0; if (guid_eq(g, &IID_IUnknown) || guid_eq(g, &IID_IMFMediaBuffer)) *o = (u64)&b->vt; else if (b->pitch && guid_eq(g, &IID_IMF2DBuffer)) *o = (u64)&b->vt2; else return E_NOINTERFACE; atomic_fetch_add(&b->ref, 1); return S_OK; }
static u32 buf_put(Buf *b) { const u32 n = atomic_fetch_sub(&b->ref, 1) - 1; if (!n) { free(b->mem); free(b); } return n; }
F(b_qi) { return buf_query(P(Buf, 0), P(Guid, 1), P(u64, 2)); }
F(b_addref) { return atomic_fetch_add(&P(Buf, 0)->ref, 1) + 1; }
F(b_release) { return buf_put(P(Buf, 0)); }
F(b_lock) { Buf *b = P(Buf, 0); if (!P(u64, 1)) return E_POINTER; *P(u64, 1) = (u64)b->data; if (P(u32, 2)) *P(u32, 2) = b->max; if (P(u32, 3)) *P(u32, 3) = b->cur; return S_OK; }
F(b_getcur) { *P(u32, 1) = P(Buf, 0)->cur; return S_OK; }
F(b_setcur) { Buf *b = P(Buf, 0); if (U32(1) > b->max) return E_INVALIDARG; b->cur = U32(1); return S_OK; }
F(b_getmax) { *P(u32, 1) = P(Buf, 0)->max; return S_OK; }
static const ApiFn v_buf[] = { f_b_qi, f_b_addref, f_b_release, f_b_lock, f_ok, f_b_getcur, f_b_setcur, f_b_getmax };
F(d_qi) { return buf_query(buf2(P(void, 0)), P(Guid, 1), P(u64, 2)); }
F(d_addref) { return atomic_fetch_add(&buf2(P(void, 0))->ref, 1) + 1; }
F(d_release) { return buf_put(buf2(P(void, 0))); }
F(d_lock) { Buf *b = buf2(P(void, 0)); if (!P(u64, 1) || !P(i32, 2)) return E_POINTER; *P(u64, 1) = (u64)b->data; *P(i32, 2) = b->pitch; return S_OK; }
F(d_iscont) { *P(u32, 1) = 1; return S_OK; }
F(d_len) { *P(u32, 1) = buf2(P(void, 0))->cur; return S_OK; }
F(d_to) { Buf *b = buf2(P(void, 0)); if (U32(2) < b->cur) return E_INVALIDARG; memcpy(P(u8, 1), b->data, b->cur); return S_OK; }
F(d_from) { Buf *b = buf2(P(void, 0)); if (U32(2) > b->max) return E_INVALIDARG; memcpy(b->data, P(u8, 1), U32(2)); return S_OK; }
static const ApiFn v_buf2d[] = { f_d_qi, f_d_addref, f_d_release, f_d_lock, f_ok, f_d_lock, f_d_iscont, f_d_len, f_d_to, f_d_from };
static Buf *buf_new(u32 max, u32 align) {
    Buf *b = calloc(1, sizeof *b);
    if (!b || !(b->mem = calloc(1, (size_t)max + align + 64))) { free(b); return NULL; }
    b->vt = com_vtable("IMFMediaBuffer", v_buf, COUNT(v_buf)); b->vt2 = com_vtable("IMF2DBuffer", v_buf2d, COUNT(v_buf2d)); atomic_init(&b->ref, 1);
    b->data = (u8 *)(((u64)b->mem + align) & ~(u64)align); b->max = max;
    return b;
}
F(MFCreateMemoryBuffer) { if (!P(void *, 1)) return E_POINTER; void *b = buf_new(U32(0), 15); *P(void *, 1) = b; return b ? S_OK : E_OUTOFMEMORY; }
F(MFCreateAlignedMemoryBuffer) { if (!P(void *, 2)) return E_POINTER; const u32 a = U32(1); if (a & (a + 1) || a > 4095) return E_INVALIDARG; void *b = buf_new(U32(0), MAX(a, 15)); *P(void *, 2) = b; return b ? S_OK : E_OUTOFMEMORY; }

// ======== mẫu ========

typedef struct { Attr a; u32 flags; i64 time, dur; bool has_time, has_dur; void *buf[16]; int nbuf; } Sample;
#define SM P(Sample, 0)
static void sample_free(Attr *a) { Sample *s = (Sample *)a; for (int i = 0; i < s->nbuf; i++) release(s->buf[i]); }
static bool buf_lock(void *b, u8 **p, u32 *n) { u64 q = 0; const u64 a[3] = { (u64)&q, 0, (u64)n }; if ((i32)com_call(b, 3, 3, a) < 0) return false; *p = (u8 *)q; return true; }
F(s_getflags) { *P(u32, 1) = SM->flags; return S_OK; }
F(s_setflags) { SM->flags = U32(1); return S_OK; }
F(s_gettime) { if (!SM->has_time) return MF_E(0x36C8); *P(i64, 1) = SM->time; return S_OK; }
F(s_settime) { SM->time = (i64)arg(c, 1); SM->has_time = true; return S_OK; }
F(s_getdur) { if (!SM->has_dur) return MF_E(0x36C9); *P(i64, 1) = SM->dur; return S_OK; }
F(s_setdur) { SM->dur = (i64)arg(c, 1); SM->has_dur = true; return S_OK; }
F(s_count) { *P(u32, 1) = (u32)SM->nbuf; return S_OK; }
F(s_get) { Sample *s = SM; if (U32(1) >= (u32)s->nbuf) return E_INVALIDARG; addref(s->buf[U32(1)]); *P(void *, 2) = s->buf[U32(1)]; return S_OK; }
static u32 total(Sample *s) { u32 n = 0; for (int i = 0; i < s->nbuf; i++) { u32 k = 0; const u64 a = (u64)&k; com_call(s->buf[i], 5, 1, &a); n += k; } return n; }
static void gather(Sample *s, u8 *o) { for (int i = 0; i < s->nbuf; i++) { u8 *p; u32 k = 0; if (!buf_lock(s->buf[i], &p, &k)) continue; memcpy(o, p, k); o += k; com_call(s->buf[i], 4, 0, NULL); } }
F(s_contig) {
    Sample *s = SM;
    if (!s->nbuf) return E_REQUEST;
    if (s->nbuf > 1) { const u32 n = total(s); Buf *b = buf_new(n, 15); if (!b) return E_OUTOFMEMORY; gather(s, b->data); b->cur = n; for (int i = 0; i < s->nbuf; i++) release(s->buf[i]); s->buf[0] = b; s->nbuf = 1; }
    if (P(void *, 1)) { addref(s->buf[0]); *P(void *, 1) = s->buf[0]; }
    return S_OK;
}
F(s_add) { Sample *s = SM; if (!P(void, 1)) return E_POINTER; if (s->nbuf == 16) return E_OUTOFMEMORY; addref(P(void, 1)); s->buf[s->nbuf++] = P(void, 1); return S_OK; }
F(s_remove) { Sample *s = SM; const u32 i = U32(1); if (i >= (u32)s->nbuf) return E_INVALIDARG; void *b = s->buf[i]; memmove(s->buf + i, s->buf + i + 1, (size_t)(s->nbuf - (int)i - 1) * 8); s->nbuf--; release(b); return S_OK; }
F(s_clear) { Sample *s = SM; while (s->nbuf) release(s->buf[--s->nbuf]); return S_OK; }
F(s_total) { *P(u32, 1) = total(SM); return S_OK; }
F(s_copy) { Sample *s = SM; const u32 n = total(s); u32 max = 0; u8 *p; u32 k; u64 a = (u64)&max; com_call(P(void, 1), 7, 1, &a); if (max < n) return E_BUFFERTOOSMALL; if (!buf_lock(P(void, 1), &p, &k)) return E_INVALIDARG; gather(s, p); com_call(P(void, 1), 4, 0, NULL); a = n; com_call(P(void, 1), 6, 1, &a); return S_OK; }
static const ApiFn v_sample[] = { ATTR_FNS, f_s_getflags, f_s_setflags, f_s_gettime, f_s_settime, f_s_getdur, f_s_setdur, f_s_count, f_s_get, f_s_contig, f_s_add, f_s_remove, f_s_clear, f_s_total, f_s_copy };
static Sample *sample_new(void) { Sample *s = calloc(1, sizeof *s); if (s) { attr_init(&s->a, 2, "IMFSample", v_sample, COUNT(v_sample)); s->a.destroy = sample_free; } return s; }
F(MFCreateSample) { if (!P(void *, 0)) return E_POINTER; void *s = sample_new(); *P(void *, 0) = s; return s ? S_OK : E_OUTOFMEMORY; }

// ======== luồng byte: tệp hoặc IStream ========

typedef struct { u64 vt; _Atomic u32 ref; int fd; void *stream; u64 pos; char *path; } Bytes;
#define BY P(Bytes, 0)
F(y_qi) { u64 *o = P(u64, 2); if (!o) return E_POINTER; *o = 0; if (!guid_eq(P(Guid, 1), &IID_IUnknown) && !guid_eq(P(Guid, 1), &IID_IMFByteStream)) return E_NOINTERFACE; atomic_fetch_add(&BY->ref, 1); *o = (u64)BY; return S_OK; }
F(y_addref) { return atomic_fetch_add(&BY->ref, 1) + 1; }
F(y_release) { Bytes *b = BY; const u32 n = atomic_fetch_sub(&b->ref, 1) - 1; if (!n) { if (b->fd >= 0) close(b->fd); release(b->stream); free(b->path); free(b); } return n; }
static u64 by_len(Bytes *b) { if (b->fd >= 0) { const off_t n = lseek(b->fd, 0, SEEK_END); return n < 0 ? 0 : (u64)n; } u64 st[10] = { 0 }; const u64 a[2] = { (u64)st, 1 }; com_call(b->stream, 12, 2, a); return st[2]; }
static u32 by_read(Bytes *b, void *p, u32 n) { u32 k = 0; if (b->fd >= 0) { const ssize_t r = pread(b->fd, p, n, (off_t)b->pos); k = r > 0 ? (u32)r : 0; } else { const u64 s[3] = { b->pos, 0, 0 }, a[3] = { (u64)p, n, (u64)&k }; com_call(b->stream, 5, 3, s); com_call(b->stream, 3, 3, a); } b->pos += k; return k; }
F(y_caps) { *P(u32, 1) = 1 | 4; return S_OK; }
F(y_len) { *P(u64, 1) = by_len(BY); return S_OK; }
F(y_getpos) { *P(u64, 1) = BY->pos; return S_OK; }
F(y_setpos) { BY->pos = arg(c, 1); return S_OK; }
F(y_eos) { *P(u32, 1) = BY->pos >= by_len(BY); return S_OK; }
F(y_read) { const u32 k = by_read(BY, P(void, 1), U32(2)); if (P(u32, 3)) *P(u32, 3) = k; return S_OK; }
F(y_seek) { Bytes *b = BY; b->pos = (U32(1) ? b->pos : 0) + arg(c, 2); if (P(u64, 4)) *P(u64, 4) = b->pos; return S_OK; }
static const ApiFn v_bytes[] = { f_y_qi, f_y_addref, f_y_release, f_y_caps, f_y_len, f_notimpl, f_y_getpos, f_y_setpos, f_y_eos, f_y_read, f_notimpl, f_notimpl, f_notimpl, f_notimpl, f_notimpl, f_y_seek, f_ok, f_ok };
static u32 bytes_new(int fd, void *stream, void **out) { Bytes *b = calloc(1, sizeof *b); if (!b) return E_OUTOFMEMORY; b->vt = com_vtable("IMFByteStream", v_bytes, COUNT(v_bytes)); atomic_init(&b->ref, 1); b->fd = fd; b->stream = stream; addref(stream); *out = b; return S_OK; }
static bool url_host(const u16 *url, char *host, size_t cap) { char u[4096]; w2a(url, -1, u, sizeof u); char *s = u; if (!strncasecmp(s, "file:///", 8)) s += 8; else if (!strncasecmp(s, "file://", 7)) s += 7; return path_host(s, host, cap); }
F(MFCreateFile) { // chỉ mở để đọc
    char h[4096]; void **o = P(void *, 4); Src s;
    if (!o || !P(u16, 3)) return E_POINTER;
    if (U32(0) != 1) return E_NOTIMPL;
    if (!url_host(P(u16, 3), h, sizeof h) || !src_file(&s, h)) return 0x80070002u;
    return bytes_new(s.fd, NULL, o);
}
F(MFCreateMFByteStreamOnStream) { return P(void, 0) && P(void *, 1) ? bytes_new(-1, P(void, 0), P(void *, 1)) : E_POINTER; }
static u32 src_bytes(Src *s, void *stream) { // luồng của chương trình: đọc hết vào bộ nhớ, để luồng giải mã khỏi phải gọi ngược mã Windows
    u64 n = 0, a = (u64)&n; const u32 e = com_call(stream, 4, 1, &a);
    if ((i32)e < 0) return e;
    if (n > 1ull << 31) return E_OUTOFMEMORY;
    u8 *d = malloc(n + 1); if (!d) return E_OUTOFMEMORY;
    a = 0; com_call(stream, 7, 1, &a);
    u64 k = 0; while (k < n) { u32 got = 0; const u64 r[3] = { (u64)d + k, MIN(n - k, 1u << 20), (u64)&got }; if ((i32)com_call(stream, 9, 3, r) < 0 || !got) break; k += got; }
    src_memory(s, d, k);
    return S_OK;
}

// ======== đọc phim: IMFSourceReader ========

typedef struct { bool on, eos, changed; Dec *dec; u32 sub; int rate, ch; bool have; VidFrame vf; const float *pcm; int n; i64 pts, dur; u32 raw; } Stream; // have: đã giải mã sẵn một mẫu
typedef struct Req { struct Req *next; u32 stream; bool flush; } Req;
typedef struct {
    u64 vt; _Atomic u32 ref; Media *m; Stream *s; void *cb; pthread_mutex_t mu, qmu; pthread_cond_t cv; Req *q, **tail; bool quit;
} Reader;
#define RD P(Reader, 0)
static void reader_free(Reader *r) { for (int i = 0; i < r->m->ntrk; i++) dec_free(r->s[i].dec); media_free(r->m); free(r->s); while (r->q) { Req *n = r->q->next; free(r->q); r->q = n; } free(r); }
F(r_qi) { u64 *o = P(u64, 2); if (!o) return E_POINTER; *o = 0; if (!guid_eq(P(Guid, 1), &IID_IUnknown) && !guid_eq(P(Guid, 1), &IID_IMFSourceReader)) return E_NOINTERFACE; atomic_fetch_add(&RD->ref, 1); *o = (u64)RD; return S_OK; }
F(r_addref) { return atomic_fetch_add(&RD->ref, 1) + 1; }
F(r_release) {
    Reader *r = RD; const u32 n = atomic_fetch_sub(&r->ref, 1) - 1;
    if (n) return n;
    if (!r->cb) { reader_free(r); return 0; }
    pthread_mutex_lock(&r->qmu); r->quit = true; pthread_cond_signal(&r->cv); pthread_mutex_unlock(&r->qmu); // luồng gọi lại tự dọn
    return 0;
}
static int stream_of(Reader *r, u32 i) {
    if (i < (u32)r->m->ntrk) return (int)i;
    const int want = i == 0xFFFFFFFCu ? TRK_VIDEO : i == 0xFFFFFFFDu ? TRK_AUDIO : 0;
    for (int k = 0; want && k < r->m->ntrk; k++) if (r->m->trk[k].kind == want) return k;
    return -1;
}
static u32 native_sub(const Track *t) { return t->codec == CC4('A','A','C',' ') ? 0x1610 : t->codec == CC4('M','P','3',' ') ? 0x55 : t->codec == CC4('P','C','M',' ') ? 1 : t->codec == CC4('F','L','T',' ') ? 3 : t->codec == CC4('I','M','A',' ') ? 0x11 : t->codec == CC4('M','S','A','D') ? 2 : t->codec; }
static Attr *make_type(const Track *t, const Stream *s, bool native) {
    Attr *a = type_new(); const u32 sub = native ? native_sub(t) : s->sub;
    if (!a) return NULL;
    putg(a, &MT_MAJOR, sub_guid(t->kind == TRK_VIDEO ? MAJOR_VIDEO : MAJOR_AUDIO)); putg(a, &MT_SUB, sub_guid(sub));
    if (t->kind == TRK_VIDEO) {
        u32 num = (u32)(t->fps * 1000 + .5), den = 1000; if (num && num % 1000 == 0) { num /= 1000; den = 1; } if (num >= 29960 && num <= 29980 && den > 1) { num = 30000; den = 1001; } if (num >= 23970 && num <= 23980 && den > 1) { num = 24000; den = 1001; } if (num >= 59930 && num <= 59950 && den > 1) { num = 60000; den = 1001; }
        put64(a, &MT_FRAME_SIZE, (u64)(u32)t->w << 32 | (u32)t->h); if (num) put64(a, &MT_FRAME_RATE, (u64)num << 32 | den); put64(a, &MT_PAR, 1ull << 32 | 1); put32(a, &MT_INTERLACE, 2);
        if (!compressed(sub)) { const bool rgb = sub == SUB_RGB32 || sub == SUB_ARGB32; put32(a, &MT_STRIDE, (u32)t->w * (rgb ? 4 : sub == SUB_YUY2 ? 2 : 1)); put32(a, &MT_SAMPLE_SIZE, (u32)t->w * (u32)t->h * (rgb ? 8 : sub == SUB_YUY2 ? 4 : 3) / 2); put32(a, &MT_INDEP, 1); put32(a, &MT_FIXED, 1); }
    } else {
        const u32 bits = native ? (u32)t->bits : sub == 3 ? 32 : 16, ch = (u32)t->ch;
        put32(a, &MT_CH, ch); put32(a, &MT_RATE, (u32)t->rate); put32(a, &MT_INDEP, 1);
        if (!compressed(sub)) { put32(a, &MT_BITS, bits); put32(a, &MT_ALIGN, ch * bits / 8); put32(a, &MT_AVG, ch * bits / 8 * (u32)t->rate); } else if (t->bitrate) put32(a, &MT_AVG, t->bitrate / 8);
    }
    return a;
}
F(r_getsel) { const int i = stream_of(RD, U32(1)); if (i < 0) return E_STREAMNUMBER; *P(u32, 2) = RD->s[i].on; return S_OK; }
F(r_setsel) { Reader *r = RD; if (U32(1) == 0xFFFFFFFEu) { for (int i = 0; i < r->m->ntrk; i++) r->s[i].on = U32(2) != 0; return S_OK; } const int i = stream_of(r, U32(1)); if (i < 0) return E_STREAMNUMBER; r->s[i].on = U32(2) != 0; return S_OK; }
F(r_native) { Reader *r = RD; const int i = stream_of(r, U32(1)); if (i < 0) return E_STREAMNUMBER; if (U32(2) && U32(2) != 0xFFFFFFFFu) return E_NO_MORE_TYPES; if (!P(void *, 3)) return E_POINTER; return (*P(void *, 3) = make_type(&r->m->trk[i], &r->s[i], true)) ? S_OK : E_OUTOFMEMORY; }
F(r_getcur) { Reader *r = RD; const int i = stream_of(r, U32(1)); if (i < 0) return E_STREAMNUMBER; if (!P(void *, 2)) return E_POINTER; return (*P(void *, 2) = make_type(&r->m->trk[i], &r->s[i], !r->s[i].sub)) ? S_OK : E_OUTOFMEMORY; }
F(r_setcur) {
    Reader *r = RD; const int i = stream_of(r, U32(1)); Attr *a = P(Attr, 3);
    if (i < 0) return E_STREAMNUMBER;
    if (!a) return E_POINTER;
    const Track *t = &r->m->trk[i]; Stream *s = &r->s[i]; const u32 sub = sub_of(a, &MT_SUB), maj = sub_of(a, &MT_MAJOR);
    if (maj != (t->kind == TRK_VIDEO ? MAJOR_VIDEO : MAJOR_AUDIO)) return E_MEDIATYPE;
    if (compressed(sub)) { if (sub != native_sub(t)) return E_MEDIATYPE; pthread_mutex_lock(&r->mu); s->sub = 0; pthread_mutex_unlock(&r->mu); return S_OK; }
    if (t->kind == TRK_VIDEO) { Item z; if (val(a, &MT_FRAME_SIZE, T_U64, &z) && z.u && z.u != ((u64)(u32)t->w << 32 | (u32)t->h)) return E_MEDIATYPE; }
    else if (get32(a, &MT_RATE, (u32)t->rate) != (u32)t->rate || get32(a, &MT_CH, (u32)t->ch) != (u32)t->ch || (sub == 1 && get32(a, &MT_BITS, 16) != 16)) return E_MEDIATYPE;
    const char *why = NULL; u32 e = S_OK;
    pthread_mutex_lock(&r->mu);
    if (!s->dec) s->dec = dec_open(r->m, i, &why);
    if (!s->dec) { fprintf(stderr, "vigil: phim: %s\n", why ? why : "không giải mã được"); e = E_CODEC; } else s->sub = sub;
    pthread_mutex_unlock(&r->mu);
    return e;
}
F(r_setpos) {
    Reader *r = RD; static const Guid z; const u8 *v = P(u8, 2);
    if (!v) return E_POINTER;
    if (P(Guid, 1) && !guid_eq(P(Guid, 1), &z)) return MF_E(0x36C6);
    const u16 vt = *(const u16 *)v; if (vt != 20 && vt != 21) return E_ATTRTYPE;
    const i64 at = *(const i64 *)(v + 8);
    pthread_mutex_lock(&r->mu);
    for (int i = 0; i < r->m->ntrk; i++) { Stream *s = &r->s[i]; if (s->dec) dec_seek(s->dec, at); s->raw = track_find(&r->m->trk[i], at, true); s->have = s->eos = false; }
    pthread_mutex_unlock(&r->mu);
    return S_OK;
}
static bool stream_fill(Reader *r, int i) { // có sẵn một mẫu trong tay
    Stream *s = &r->s[i]; const Track *t = &r->m->trk[i];
    if (s->have) return true;
    if (s->eos) return false;
    if (!s->sub) { if (s->raw < t->n) { s->pts = t->u[s->raw].pts; s->dur = t->u[s->raw].dur; s->have = true; } }
    else if (t->kind == TRK_VIDEO) { if (dec_video(s->dec, &s->vf, &s->dur)) { s->pts = s->vf.pts; s->have = true; } }
    else { s->n = dec_audio(s->dec, &s->pcm, &s->pts); if (s->n > 0) { s->dur = (i64)s->n * 10000000 / t->rate; s->have = true; } }
    if (!s->have) s->eos = true;
    return s->have;
}
static Sample *stream_take(Reader *r, int i) {
    Stream *s = &r->s[i]; const Track *t = &r->m->trk[i]; Buf *b = NULL; Sample *o = sample_new();
    if (!o) return NULL;
    if (!s->sub) { const Unit *u = &t->u[s->raw++]; b = buf_new(u->size, 15); if (b) { const i64 k = r->m->src.read(&r->m->src, u->off, b->data, u->size); b->cur = k > 0 ? (u32)k : 0; } }
    else if (t->kind == TRK_VIDEO) {
        const u32 w = (u32)t->w, h = (u32)t->h; const bool rgb = s->sub == SUB_RGB32 || s->sub == SUB_ARGB32; const u32 pitch = w * (rgb ? 4 : s->sub == SUB_YUY2 ? 2 : 1);
        b = buf_new(rgb || s->sub == SUB_YUY2 ? pitch * h : pitch * h + pitch * ((h + 1) / 2), 15);
        if (b) {
            VidFrame f = s->vf; f.w = MIN(f.w, (int)w); f.h = MIN(f.h, (int)h); b->pitch = (int)pitch; b->cur = b->max;
            if (rgb) yuv_bgra(&f, b->data, pitch); else if (s->sub == SUB_YUY2) yuv_yuy2(&f, b->data, pitch); else if (s->sub == SUB_NV12) yuv_nv12(&f, b->data, pitch, (int)h); else yuv_i420(&f, b->data, pitch, (int)h);
        }
    } else {
        const u32 k = (u32)s->n * (u32)t->ch; b = buf_new(k * (s->sub == 3 ? 4 : 2), 15);
        if (b) { b->cur = b->max; if (s->sub == 3) memcpy(b->data, s->pcm, b->cur); else for (u32 j = 0; j < k; j++) { const float v = s->pcm[j] * 32768.f; ((i16 *)b->data)[j] = (i16)(v >= 32767 ? 32767 : v <= -32768 ? -32768 : __builtin_lrintf(v)); } }
    }
    s->have = false;
    if (!b) { com_call(o, 2, 0, NULL); return NULL; }
    o->buf[0] = b; o->nbuf = 1; o->time = s->pts; o->dur = s->dur; o->has_time = o->has_dur = true;
    return o;
}
static u32 read_one(Reader *r, u32 want, u32 *idx, u32 *flags, i64 *ts, Sample **out) {
    int k = -1; *flags = 0; *ts = 0; *out = NULL; *idx = 0;
    pthread_mutex_lock(&r->mu);
    if (want == 0xFFFFFFFEu) { int last = -1; for (int i = 0; i < r->m->ntrk; i++) { if (!r->s[i].on) continue; last = i; if (stream_fill(r, i) && (k < 0 || r->s[i].pts < r->s[k].pts)) k = i; } if (k < 0) k = last; }
    else k = stream_of(r, want);
    u32 e = S_OK;
    if (k < 0) { *flags = 1; e = E_STREAMNUMBER; }
    else if (!r->s[k].on) { *flags = 1; e = E_REQUEST; }
    else { *idx = (u32)k; if (!stream_fill(r, k)) *flags = 2; else { *ts = r->s[k].pts; *out = stream_take(r, k); if (!*out) { *flags = 1; e = E_OUTOFMEMORY; } } }
    pthread_mutex_unlock(&r->mu);
    return e;
}
static void reader_thread(void *p) {
    Reader *r = p; void *cb = r->cb;
    for (;;) {
        pthread_mutex_lock(&r->qmu);
        while (!r->q && !r->quit) pthread_cond_wait(&r->cv, &r->qmu);
        Req *q = r->q; const bool quit = r->quit;
        if (q && !quit) { r->q = q->next; if (!r->q) r->tail = &r->q; }
        pthread_mutex_unlock(&r->qmu);
        if (quit) break;
        if (q->flush) { const u64 a = q->stream; com_call(cb, 4, 1, &a); }
        else { u32 ix, fl; i64 ts; Sample *s; const u32 e = read_one(r, q->stream, &ix, &fl, &ts, &s); const u64 a[5] = { e, ix, fl, (u64)ts, (u64)s }; com_call(cb, 3, 5, a); release(s); }
        free(q);
    }
    reader_free(r); release(cb);
}
static u32 enqueue(Reader *r, u32 stream, bool flush) {
    Req *q = calloc(1, sizeof *q); if (!q) return E_OUTOFMEMORY;
    q->stream = stream; q->flush = flush;
    pthread_mutex_lock(&r->qmu);
    if (flush) while (r->q) { Req *n = r->q->next; free(r->q); r->q = n; if (!n) r->tail = &r->q; }
    *r->tail = q; r->tail = &q->next; pthread_cond_signal(&r->cv); pthread_mutex_unlock(&r->qmu);
    return S_OK;
}
F(r_read) {
    Reader *r = RD; const u64 *pa = arg_list(c, 0); u32 *ix = (u32 *)pa[3], *fl = (u32 *)pa[4]; i64 *ts = (i64 *)pa[5]; void **out = (void **)pa[6];
    if (r->cb) { if (ix || fl || ts || out) return E_INVALIDARG; if (U32(1) != 0xFFFFFFFEu && stream_of(r, U32(1)) < 0) return E_STREAMNUMBER; return enqueue(r, U32(1), false); }
    if (!fl || !out) return E_POINTER;
    u32 i, f; i64 t; Sample *s; const u32 e = read_one(r, U32(1), &i, &f, &t, &s);
    if (ix) *ix = i;
    *fl = f; if (ts) *ts = t;
    *out = s;
    return e;
}
F(r_flush) { Reader *r = RD; if (r->cb) return enqueue(r, U32(1), true); return S_OK; }
F(r_service) { if (P(u64, 4)) *P(u64, 4) = 0; return E_SERVICE; }
F(r_attr) {
    Reader *r = RD; u8 *v = P(u8, 3); const Guid *g = P(Guid, 2);
    if (!v) return E_POINTER;
    memset(v, 0, 24);
    if (U32(1) == 0xFFFFFFFFu) { if (guid_eq(g, &PD_DURATION)) { *(u16 *)v = T_U64; *(i64 *)(v + 8) = r->m->dur; return S_OK; } if (guid_eq(g, &RD_CHARS)) { *(u16 *)v = T_U32; *(u32 *)(v + 8) = 0x4 | 0x20 | 0x10; return S_OK; } return E_ATTR; }
    return stream_of(r, U32(1)) < 0 ? E_STREAMNUMBER : E_ATTR;
}
static const ApiFn v_reader[] = { f_r_qi, f_r_addref, f_r_release, f_r_getsel, f_r_setsel, f_r_native, f_r_getcur, f_r_setcur, f_r_setpos, f_r_read, f_r_flush, f_r_service, f_r_attr };
static u32 reader_new(Src *s, Attr *opt, void **out) {
    const char *why = NULL; Media *m = media_open(s, &why);
    if (!m) { fprintf(stderr, "vigil: phim: %s\n", why ? why : "không mở được"); return E_BYTESTREAM; }
    Reader *r = calloc(1, sizeof *r);
    if (!r || !(r->s = calloc((size_t)m->ntrk, sizeof *r->s))) { free(r); media_free(m); return E_OUTOFMEMORY; }
    r->vt = com_vtable("IMFSourceReader", v_reader, COUNT(v_reader)); atomic_init(&r->ref, 1); r->m = m; r->tail = &r->q;
    pthread_mutex_init(&r->mu, NULL); pthread_mutex_init(&r->qmu, NULL); pthread_cond_init(&r->cv, NULL);
    bool v = false, a = false; for (int i = 0; i < m->ntrk; i++) { bool *b = m->trk[i].kind == TRK_VIDEO ? &v : &a; if (m->trk[i].kind && !*b) *b = r->s[i].on = true; }
    Item t;
    if (opt && val(opt, &RD_CALLBACK, T_UNK, &t) && t.p) { u64 cb = 0; const u64 q[2] = { (u64)&IID_IMFSourceReaderCallback, (u64)&cb }; if (!com_call(t.p, 0, 2, q)) { r->cb = (void *)cb; if (!thread_start_host(reader_thread, r)) { release(r->cb); reader_free(r); return E_OUTOFMEMORY; } } }
    *out = r;
    return S_OK;
}
F(MFCreateSourceReaderFromURL) { char h[4096]; Src s; if (!P(u16, 0) || !P(void *, 2)) return E_POINTER; *P(void *, 2) = NULL; if (!url_host(P(u16, 0), h, sizeof h) || !src_file(&s, h)) return 0x80070002u; return reader_new(&s, P(Attr, 1), P(void *, 2)); }
F(MFCreateSourceReaderFromByteStream) { Src s; if (!P(void, 0) || !P(void *, 2)) return E_POINTER; *P(void *, 2) = NULL; const u32 e = src_bytes(&s, P(void, 0)); return e ? e : reader_new(&s, P(Attr, 1), P(void *, 2)); }

// ======== hàng đợi việc ========

typedef struct { u64 vt; _Atomic u32 ref; void *obj, *cb, *state; u32 status; } Result;
#define RS P(Result, 0)
F(x_qi) { u64 *o = P(u64, 2); if (!o) return E_POINTER; *o = 0; if (!guid_eq(P(Guid, 1), &IID_IUnknown) && !guid_eq(P(Guid, 1), &IID_IMFAsyncResult)) return E_NOINTERFACE; atomic_fetch_add(&RS->ref, 1); *o = (u64)RS; return S_OK; }
F(x_addref) { return atomic_fetch_add(&RS->ref, 1) + 1; }
F(x_release) { Result *r = RS; const u32 n = atomic_fetch_sub(&r->ref, 1) - 1; if (!n) { release(r->obj); release(r->cb); release(r->state); free(r); } return n; }
F(x_state) { if (!RS->state) return E_POINTER; addref(RS->state); *P(void *, 1) = RS->state; return S_OK; }
F(x_status) { return RS->status; }
F(x_setstatus) { RS->status = U32(1); return S_OK; }
F(x_object) { if (!RS->obj) return E_POINTER; addref(RS->obj); *P(void *, 1) = RS->obj; return S_OK; }
F(x_stateraw) { return (u64)RS->state; }
static const ApiFn v_result[] = { f_x_qi, f_x_addref, f_x_release, f_x_state, f_x_status, f_x_setstatus, f_x_object, f_x_stateraw };
static Result *result_new(void *obj, void *cb, void *state) { Result *r = calloc(1, sizeof *r); if (!r) return NULL; r->vt = com_vtable("IMFAsyncResult", v_result, COUNT(v_result)); atomic_init(&r->ref, 1); r->obj = obj; r->cb = cb; r->state = state; addref(obj); addref(cb); addref(state); return r; }
F(MFCreateAsyncResult) { if (!P(void *, 3)) return E_POINTER; return (*P(void *, 3) = result_new(P(void, 0), P(void, 1), P(void, 2))) ? S_OK : E_OUTOFMEMORY; }
typedef struct Job { struct Job *next; Result *r; } Job;
static pthread_mutex_t job_mu = PTHREAD_MUTEX_INITIALIZER; static pthread_cond_t job_cv = PTHREAD_COND_INITIALIZER; static Job *jobs, **job_tail = &jobs; static bool job_run; // một luồng chạy tuần tự: đúng thứ tự cho mọi hàng đợi
static void job_thread(void *p UNUSED) { for (;;) { pthread_mutex_lock(&job_mu); while (!jobs) pthread_cond_wait(&job_cv, &job_mu); Job *j = jobs; jobs = j->next; if (!jobs) job_tail = &jobs; pthread_mutex_unlock(&job_mu); const u64 a = (u64)j->r; com_call(j->r->cb, 4, 1, &a); release(j->r); free(j); } }
static u32 job_put(Result *r) { // nhận lượt giữ
    Job *j = calloc(1, sizeof *j); if (!j || !r) { free(j); return E_OUTOFMEMORY; }
    j->r = r; pthread_mutex_lock(&job_mu); const bool start = !job_run; job_run = true; *job_tail = j; job_tail = &j->next; pthread_cond_signal(&job_cv); pthread_mutex_unlock(&job_mu);
    return start && !thread_start_host(job_thread, NULL) ? E_OUTOFMEMORY : S_OK;
}
F(MFPutWorkItem) { return P(void, 1) ? job_put(result_new(NULL, P(void, 1), P(void, 2))) : E_POINTER; }
F(MFPutWorkItem2) { return P(void, 2) ? job_put(result_new(NULL, P(void, 2), P(void, 3))) : E_POINTER; }
F(MFPutWorkItemEx) { addref(P(void, 1)); return job_put(P(Result, 1)); }
F(MFInvokeCallback) { addref(P(void, 0)); return job_put(P(Result, 0)); }
F(MFAllocateWorkQueue) { static _Atomic u32 n; *P(u32, 0) = 0x80000001u + atomic_fetch_add(&n, 1); return S_OK; }
F(MFGetSystemTime) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (u64)t.tv_sec * 10000000 + (u64)t.tv_nsec / 100; }
F(MFStartup) { return S_OK; }
F(MFTEnumEx) { const u64 *a = arg_list(c, 0); if (a[4]) *(u64 *)a[4] = 0; if (a[5]) *(u32 *)a[5] = 0; return S_OK; } // chưa có MFT nào

#define E1(dll, n) { dll, #n, f_##n, NULL }
#define NI(dll, n) { dll, n, f_notimpl, NULL }
#define PLAT(n) E1("mfplat", n)
const Api api_mf[] = {
    PLAT(MFStartup), { "mfplat", "MFShutdown", f_ok, NULL }, { "mfplat", "MFLockPlatform", f_ok, NULL }, { "mfplat", "MFUnlockPlatform", f_ok, NULL }, { "mfplat", "MFUnlockWorkQueue", f_ok, NULL }, { "mfplat", "MFLockWorkQueue", f_ok, NULL },
    PLAT(MFCreateAttributes), PLAT(MFCreateMediaType), PLAT(MFCreateSample), PLAT(MFCreateMemoryBuffer), PLAT(MFCreateAlignedMemoryBuffer), PLAT(MFCreateFile), PLAT(MFCreateMFByteStreamOnStream), PLAT(MFCreateAsyncResult),
    PLAT(MFPutWorkItem), PLAT(MFPutWorkItem2), PLAT(MFPutWorkItemEx), PLAT(MFInvokeCallback), PLAT(MFAllocateWorkQueue), PLAT(MFGetSystemTime), PLAT(MFTEnumEx),
    NI("mfplat", "MFCreateSourceResolver"), NI("mfplat", "MFCreateDXGIDeviceManager"), NI("mfplat", "MFCreateDXGISurfaceBuffer"), NI("mfplat", "MFCreateEventQueue"), NI("mfplat", "MFCreate2DMediaBuffer"),
    E1("mfreadwrite", MFCreateSourceReaderFromURL), E1("mfreadwrite", MFCreateSourceReaderFromByteStream), NI("mfreadwrite", "MFCreateSourceReaderFromMediaSource"), NI("mfreadwrite", "MFCreateSinkWriterFromURL"),
    NI("mf", "MFCreateMediaSession"), NI("mf", "MFCreateTopology"), NI("mf", "MFCreateTopologyNode"), NI("mf", "MFCreateVideoRendererActivate"), NI("mf", "MFCreateAudioRendererActivate"), { "mf", "MFStartup", f_MFStartup, NULL }, { "mf", "MFShutdown", f_ok, NULL },
    { 0 } };
