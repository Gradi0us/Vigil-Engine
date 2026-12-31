// Media Foundation: đọc phim và nhạc qua IMFSourceReader, cùng các đối tượng đi kèm (thuộc tính, kiểu, mẫu, đệm, luồng byte, hàng đợi việc).
// Cùng các bộ giải mã rời (IMFTransform), bộ đổi tiếng, bộ đổi hình. Mẫu nằm trong bộ nhớ thường; ai đòi ảnh D3D11 thì mới dựng. Phần giải mã ở mf_*.c.
#define _GNU_SOURCE
#include "nt_ext.h"
#include "bo_nho.h"
#include "mf_dec.h"
#include "snd.h"
#include "nt_mf.h"
extern int host_unlink(const char *host); // nt_core_fsmeta.h: từ chối nút thiết bị
#include <stdarg.h>
#include <unistd.h>
#include <errno.h>
#include <fcntl.h>

bool thread_start_host(void (*fn)(void *), void *arg); // nt_thread.c
u64 api_address(const char *dll, const char *name);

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
#define E_INSUFFICIENT 0x8007007Au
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
GUID(IID_IMFAudioMediaType, 0x26a0adc3, 0xce26, 0x4672, { 0x93, 0x04, 0x69, 0x55, 0x2e, 0xdd, 0x3f, 0xaf });
GUID(IID_IMFVideoMediaType, 0xb99f381f, 0xa8f9, 0x47a2, { 0xa5, 0xaf, 0xca, 0x3a, 0x22, 0x5a, 0x38, 0x90 });
GUID(IID_IMF2DBuffer2, 0x33ae5ea6, 0x4316, 0x436f, { 0x8d, 0xdd, 0xd7, 0x3d, 0x22, 0xf8, 0x29, 0xec });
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
GUID(MT_PREFER, 0xa901aaba, 0xe037, 0x458a, { 0xbd, 0xf6, 0x54, 0x5b, 0xe2, 0x07, 0x40, 0x42 }); // MF_MT_AUDIO_PREFER_WAVEFORMATEX
GUID(MT_USER, 0xb6bc765f, 0x4c3b, 0x40a4, { 0xbd, 0x51, 0x25, 0x35, 0xb6, 0x6f, 0xe0, 0x9d });
GUID(MT_SEQ, 0x3c036de7, 0x3ad0, 0x4c9e, { 0x92, 0x16, 0xee, 0x6d, 0x6a, 0xc2, 0x1c, 0xb3 });
GUID(MT_PAYLOAD, 0xbfbabe79, 0x7434, 0x4d1c, { 0x94, 0xf0, 0x72, 0xa3, 0xb9, 0xe1, 0x71, 0x88 });
GUID(MT_MATRIX, 0x3e23d450, 0x2c75, 0x4d25, { 0xa0, 0x0e, 0xb9, 0x16, 0x70, 0xd1, 0x23, 0x27 });
GUID(MT_RANGE, 0xc21b8ee5, 0xb956, 0x4071, { 0x8d, 0xaf, 0x32, 0x5e, 0xdf, 0x5c, 0xab, 0x11 });
GUID(MFT_CLSID, 0x6821c42b, 0x65a4, 0x4e82, { 0x99, 0xbc, 0x9a, 0x88, 0x20, 0x5e, 0xcd, 0x0c });
GUID(MFT_NAME, 0x314ffbae, 0x5b41, 0x4c95, { 0x9c, 0x19, 0x4e, 0x7d, 0x58, 0x6f, 0xac, 0xe3 });
GUID(IID_IMFTransform, 0xbf94c121, 0x5b05, 0x4e6f, { 0x80, 0x00, 0xba, 0x59, 0x89, 0x61, 0x41, 0x4d });
GUID(IID_IMFActivate, 0x7fee9e9a, 0x4a89, 0x47a6, { 0x89, 0x9c, 0xb6, 0xa5, 0x3a, 0x70, 0xfb, 0x67 });
GUID(IID_IMFDXGIDeviceManager, 0xeb533d5d, 0x2db6, 0x40f8, { 0x97, 0xa9, 0x49, 0x46, 0x92, 0x01, 0x4f, 0x07 });
GUID(IID_IMFDXGIBuffer, 0xe7174cfa, 0x1c9e, 0x48b1, { 0x88, 0x66, 0x62, 0x62, 0x26, 0xbf, 0xc2, 0x58 });
GUID(IID_ID3D11Device, 0xdb6f6ddb, 0xac77, 0x4e88, { 0x82, 0x53, 0x81, 0x9d, 0xf9, 0xbb, 0xf1, 0x40 });
GUID(IID_IMFCollection, 0x5bc8a76b, 0x869a, 0x46a3, { 0x9b, 0x03, 0xfa, 0x21, 0x8a, 0x66, 0xae, 0xbe });
GUID(IID_IMFMediaEvent, 0xdf598932, 0xf10c, 0x4e39, { 0xbb, 0xa2, 0xc3, 0x08, 0xf1, 0x01, 0xda, 0xa3 });
GUID(IID_IMFMediaEventQueue, 0x36f846fc, 0x2256, 0x48b6, { 0xb5, 0x8e, 0xe2, 0xb6, 0x38, 0x31, 0x65, 0x81 });
GUID(IID_IMFMediaEventGenerator, 0x2cd0bd52, 0xbcd5, 0x4b89, { 0xb6, 0x2c, 0xea, 0xdc, 0x0c, 0x03, 0x1e, 0x7d });
GUID(IID_IMFMediaSource, 0x279a808d, 0xaec7, 0x40c8, { 0x9c, 0x6b, 0xa6, 0xb4, 0x92, 0xc7, 0x8a, 0x66 });
GUID(IID_IMFMediaTypeHandler, 0xe93dcf6c, 0x4b07, 0x4e1e, { 0x81, 0x23, 0xaa, 0x16, 0xed, 0x6e, 0xad, 0xf5 });
GUID(IID_IMFStreamDescriptor, 0x56c03d9c, 0x9dbb, 0x45f5, { 0xab, 0x4b, 0xd8, 0x0f, 0x47, 0xc0, 0x59, 0x38 });
GUID(IID_IMFPresentationDescriptor, 0x03cb2711, 0x24d7, 0x4db6, { 0xa1, 0x7f, 0xf3, 0xa7, 0xa4, 0x79, 0xa5, 0x36 });
GUID(IID_IMFSourceResolver, 0xfbe5a32d, 0xa497, 0x4b61, { 0xbb, 0x85, 0x97, 0xb1, 0xa8, 0x48, 0xa6, 0xe3 });
GUID(IID_VIGIL_SOURCE, 0x7d1c2a90, 0x55e1, 0x4b1d, { 0x9a, 0x31, 0x5e, 0x0c, 0x71, 0x22, 0x9b, 0x46 }); // hỏi xem nguồn có phải của ta không
GUID(RD_D3D, 0xec822da2, 0xe1e9, 0x4b29, { 0xa0, 0xd8, 0x56, 0x3c, 0x71, 0x9f, 0x52, 0x69 });
GUID(PD_DURATION, 0x6c990d33, 0xbb8e, 0x477a, { 0x85, 0x98, 0x0d, 0x5d, 0x96, 0xfc, 0xd8, 0x8a });
GUID(PD_FILE_SIZE, 0x6c990d34, 0xbb8e, 0x477a, { 0x85, 0x98, 0x0d, 0x5d, 0x96, 0xfc, 0xd8, 0x8a });
GUID(PD_MIME, 0x6c990d37, 0xbb8e, 0x477a, { 0x85, 0x98, 0x0d, 0x5d, 0x96, 0xfc, 0xd8, 0x8a });
GUID(SA_D3D11, 0x206b4fc8, 0xfcf9, 0x4c51, { 0xaf, 0xe3, 0x97, 0x64, 0x36, 0x9e, 0x33, 0xa0 }); // MF_SA_D3D11_AWARE
GUID(RD_CHARS, 0x6d23f5c8, 0xc5d7, 0x4a9b, { 0x99, 0x71, 0x5d, 0x11, 0xf8, 0xbc, 0xa8, 0x80 });
GUID(RD_CALLBACK, 0x1e3dbeac, 0xbb43, 0x4c35, { 0xb5, 0x07, 0xcd, 0x64, 0x44, 0x64, 0xc9, 0x65 });
static Guid sub_guid(u32 k) { return (Guid){ k, 0, 0x10, { 0x80, 0, 0, 0xaa, 0, 0x38, 0x9b, 0x71 } }; }
enum { MAJOR_VIDEO = 0x73646976, MAJOR_AUDIO = 0x73647561, SUB_RGB32 = 22, SUB_ARGB32 = 21 };
#define SUB_NV12 CC4('N','V','1','2')
#define SUB_H264 CC4('H','2','6','4')
#define SUB_YV12 CC4('Y','V','1','2')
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
    pthread_mutex_t mu; Item *it; u32 n, cap; void *fmt;
} Attr;                                            // kind: 0 thuộc tính, 1 kiểu, 2 mẫu, 3 bộ kích hoạt, 4 sự kiện, 5 mô tả luồng, 6 mô tả phim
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
static u32 sub_of(Attr *a, const Guid *k);
F(at_qi) {
    Attr *a = A(0); const Guid *g = P(Guid, 1); u64 *o = P(u64, 2);
    if (!o) return E_POINTER;
    *o = 0;
    if (!guid_eq(g, &IID_IUnknown) && !guid_eq(g, &IID_IMFAttributes) && !(a->kind == 1 && (guid_eq(g, &IID_IMFMediaType) || (guid_eq(g, &IID_IMFAudioMediaType) && sub_of(a, &MT_MAJOR) == MAJOR_AUDIO) || (guid_eq(g, &IID_IMFVideoMediaType) && sub_of(a, &MT_MAJOR) == MAJOR_VIDEO))) && !(a->kind == 2 && guid_eq(g, &IID_IMFSample)) && !(a->kind == 3 && guid_eq(g, &IID_IMFActivate)) && !(a->kind == 4 && guid_eq(g, &IID_IMFMediaEvent)) && !(a->kind == 5 && guid_eq(g, &IID_IMFStreamDescriptor)) && !(a->kind == 6 && guid_eq(g, &IID_IMFPresentationDescriptor))) return E_NOINTERFACE;
    atomic_fetch_add(&a->ref, 1); *o = (u64)a;
    return S_OK;
}
F(at_addref) { return atomic_fetch_add(&A(0)->ref, 1) + 1; }
F(at_release) { Attr *a = A(0); const u32 n = atomic_fetch_sub(&a->ref, 1) - 1; if (!n) { if (a->destroy) a->destroy(a); for (u32 i = 0; i < a->n; i++) item_clear(&a->it[i]); free(a->it); free(a->fmt); free(a); } return n; }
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
F(at_GetString) { Item t; if (!val(A(0), P(Guid, 1), T_STR, &t)) return miss(A(0), P(Guid, 1)); if (P(u32, 4)) *P(u32, 4) = t.n / 2; if (U32(3) < t.n / 2 + 1) return E_INSUFFICIENT; memcpy(P(u8, 2), t.p, t.n + 2u); return S_OK; }
F(at_GetAllocatedString) { Item t; if (!val(A(0), P(Guid, 1), T_STR, &t)) return miss(A(0), P(Guid, 1)); void *p = proc_alloc(t.n + 2u, false); if (!p) return E_OUTOFMEMORY; memcpy(p, t.p, t.n + 2u); *P(void *, 2) = p; if (P(u32, 3)) *P(u32, 3) = t.n / 2; return S_OK; }
F(at_GetBlobSize) { Item t; if (!val(A(0), P(Guid, 1), T_BLOB, &t)) return miss(A(0), P(Guid, 1)); *P(u32, 2) = t.n; return S_OK; }
F(at_GetBlob) { Item t; if (!val(A(0), P(Guid, 1), T_BLOB, &t)) return miss(A(0), P(Guid, 1)); if (P(u32, 4)) *P(u32, 4) = t.n; if (U32(3) < t.n) return E_INSUFFICIENT; memcpy(P(u8, 2), t.p, t.n); return S_OK; }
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
static bool compressed(u32 s) { return !(s == SUB_RGB32 || s == SUB_ARGB32 || s == SUB_NV12 || s == SUB_YUY2 || s == SUB_IYUV || s == SUB_I420 || s == SUB_YV12 || s == 1 || s == 3); }
F(mt_major) { Item t; if (!val(A(0), &MT_MAJOR, T_GUID, &t)) return E_ATTR; *P(Guid, 1) = t.g; return S_OK; }
F(mt_compressed) { *P(u32, 1) = compressed(sub_of(A(0), &MT_SUB)); return S_OK; }
F(mt_equal) { Attr *a = A(0), *b = A(1); if (!b || !P(u32, 2)) return E_POINTER; u32 f = 0; const Guid *k[2] = { &MT_MAJOR, &MT_SUB }; for (int i = 0; i < 2; i++) { Item x, y; if (val(a, k[i], T_GUID, &x) && val(b, k[i], T_GUID, &y) && guid_eq(&x.g, &y.g)) f |= 1u << i; } bool all = a->n == b->n; for (u32 i = 0; i < a->n && all; i++) { const Item *t = find(b, &a->it[i].key); all = t && same(t, &a->it[i]); } if (all) f |= 4; { Item x = { 0 }, y = { 0 }; const bool p = val(a, &MT_USER, T_BLOB, &x), q = val(b, &MT_USER, T_BLOB, &y); if (p == q && (!p || same(&x, &y))) f |= 8; } *P(u32, 2) = f; return f == 15 ? S_OK : S_FALSE; }
F(mt_format) { // IMFAudioMediaType::GetAudioFormat, IMFVideoMediaType::GetVideoFormat: con trỏ sống cùng kiểu
    Attr *a = A(0); void *q = NULL; u32 n = 0; if ((sub_of(a, &MT_MAJOR) == MAJOR_AUDIO ? mf_wave_of(a, &q, &n) : mf_vidfmt_of(a, &q, &n)) || !q) return 0;
    void *k = malloc(n); if (k) memcpy(k, q, n); proc_free(q); free(a->fmt); a->fmt = k; return (u64)k;
}
F(mt_repr) { return mf_repr(A(0), P(Guid, 1), P(void *, 2)); }
F(mt_unrepr) { return mf_repr_free(P(u8, 2)); } // (kiểu mô tả theo giá trị: con trỏ, *dữ liệu)
F(mt_videorepr) { return mf_repr(A(0), P(Guid, 1), P(void *, 2)); }
static const ApiFn v_type[] = { ATTR_FNS, f_mt_major, f_mt_compressed, f_mt_equal, f_mt_repr, f_mt_unrepr, f_mt_format, f_mt_videorepr };
static Attr *type_new(void) { Attr *a = calloc(1, sizeof *a); if (a) attr_init(a, 1, "IMFMediaType", v_type, COUNT(v_type)); return a; }
F(MFCreateMediaType) { if (!P(void *, 0)) return E_POINTER; Attr *a = type_new(); *P(void *, 0) = a; return a ? S_OK : E_OUTOFMEMORY; }

// ======== đệm ========

typedef struct { u64 vt, vt2, vt3; _Atomic u32 ref; u8 *mem, *data; u32 max, cur; int pitch, rows; u32 sub; void *dev, *tex; } Buf; // vt2: mặt IMF2DBuffer. vt3: mặt IMFDXGIBuffer, khi người đọc có đưa thiết bị
static Buf *buf2(void *p) { return (Buf *)((u8 *)p - offsetof(Buf, vt2)); }
static u32 buf_query(Buf *b, const Guid *g, u64 *o) { if (!o) return E_POINTER; *o = 0; if (guid_eq(g, &IID_IUnknown) || guid_eq(g, &IID_IMFMediaBuffer)) *o = (u64)&b->vt; else if (b->pitch && (guid_eq(g, &IID_IMF2DBuffer) || guid_eq(g, &IID_IMF2DBuffer2))) *o = (u64)&b->vt2; else if (b->dev && guid_eq(g, &IID_IMFDXGIBuffer)) *o = (u64)&b->vt3; else return E_NOINTERFACE; atomic_fetch_add(&b->ref, 1); return S_OK; }
static u32 buf_put(Buf *b) { const u32 n = atomic_fetch_sub(&b->ref, 1) - 1; if (!n) { release(b->tex); release(b->dev); free(b->mem); ram_add(RAM_MEDIA, -(i64)b->max); free(b); } return n; }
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
F(d_lock2) { Buf *b = buf2(P(void, 0)); const u64 *a = arg_list(c, 0); if (!a[2] || !a[3] || !a[4] || !a[5]) return E_POINTER; *(u64 *)a[2] = *(u64 *)a[4] = (u64)b->data; *(i32 *)a[3] = b->pitch; *(u32 *)a[5] = b->max; return S_OK; } // (cờ, *hàng đầu, *pitch, *đầu đệm, *cỡ)
F(d_copy2) { Buf *b = buf2(P(void, 0)); u64 q[2] = { (u64)b->data, b->cur }; return P(void, 1) ? com_call(P(void, 1), 9, 2, q) : E_POINTER; }
static const ApiFn v_buf2d[] = { f_d_qi, f_d_addref, f_d_release, f_d_lock, f_ok, f_d_lock, f_d_iscont, f_d_len, f_d_to, f_d_from, f_d_lock2, f_d_copy2 };
static Buf *buf_new(u32 max, u32 align) {
    Buf *b = calloc(1, sizeof *b);
    if (!b || !(b->mem = calloc(1, (size_t)max + align + 64))) { free(b); return NULL; }
    b->vt = com_vtable("IMFMediaBuffer", v_buf, COUNT(v_buf)); b->vt2 = com_vtable("IMF2DBuffer", v_buf2d, COUNT(v_buf2d)); atomic_init(&b->ref, 1);
    b->data = (u8 *)(((u64)b->mem + align) & ~(u64)align); b->max = max; ram_add(RAM_MEDIA, max);
    return b;
}
F(MFCreateMemoryBuffer) { if (!P(void *, 1)) return E_POINTER; void *b = buf_new(U32(0), 15); *P(void *, 1) = b; return b ? S_OK : E_OUTOFMEMORY; }
F(MFCreateAlignedMemoryBuffer) { if (!P(void *, 2)) return E_POINTER; const u32 a = U32(1); if (a & (a + 1) || a > 4095) return E_INVALIDARG; void *b = buf_new(U32(0), MAX(a, 15)); *P(void *, 2) = b; return b ? S_OK : E_OUTOFMEMORY; }

// A view keeps a COM reference, never a raw address past Unlock. Forward Lock
// to support a caller's own IMFMediaBuffer (and nested views), not just Buf.
typedef struct {
    u64 vt;
    _Atomic u32 ref, current;
    void *source;
    u32 offset, length;
} MediaView;
#define MV P(MediaView, 0)
F(mv_qi) {
    const Guid *id = P(Guid, 1);
    void **out = P(void *, 2);
    if (!out) return E_POINTER;
    *out = NULL;
    if (!id) return E_POINTER;
    if (!guid_eq(id, &IID_IUnknown) && !guid_eq(id, &IID_IMFMediaBuffer)) return E_NOINTERFACE;
    *out = MV;
    atomic_fetch_add(&MV->ref, 1);
    return S_OK;
}
F(mv_addref) { return atomic_fetch_add(&MV->ref, 1) + 1; }
F(mv_release) {
    MediaView *v = MV;
    u32 n = atomic_fetch_sub(&v->ref, 1) - 1;
    if (!n) { release(v->source); free(v); }
    return n;
}
F(mv_lock) {
    MediaView *v = MV;
    u8 **out = P(u8 *, 1), *base = NULL;
    u32 *max = P(u32, 2), *length = P(u32, 3), capacity = 0;
    if (!out) return E_POINTER;
    *out = NULL;
    u64 a[] = { (u64)&base, (u64)&capacity, 0 };
    u32 hr = com_call(v->source, 3, 3, a);
    if ((i32)hr < 0) return hr;
    if ((!base && (v->offset || v->length)) || v->offset > capacity || v->length > capacity - v->offset) {
        com_call(v->source, 4, 0, NULL);
        return E_INVALIDARG;
    }
    *out = base ? base + v->offset : NULL;
    if (max) *max = v->length;
    if (length) *length = v->current;
    return S_OK;
}
F(mv_unlock) { return com_call(MV->source, 4, 0, NULL); }
F(mv_cur) { if (!P(u32, 1)) return E_POINTER; *P(u32, 1) = MV->current; return S_OK; }
F(mv_set) { if (U32(1) > MV->length) return E_INVALIDARG; MV->current = U32(1); return S_OK; }
F(mv_max) { if (!P(u32, 1)) return E_POINTER; *P(u32, 1) = MV->length; return S_OK; }
#undef MV
static const ApiFn view_methods[] = {
    f_mv_qi, f_mv_addref, f_mv_release, f_mv_lock, f_mv_unlock, f_mv_cur, f_mv_set, f_mv_max
};
F(MFCreateMediaBufferWrapper) {
    void *source = P(void, 0);
    u32 off = U32(1), n = U32(2), valid = 0;
    MediaView **out = P(MediaView *, 3);
    if (!out) return E_POINTER;
    *out = NULL;
    if (!source) return E_POINTER;
    u64 a = (u64)&valid;
    u32 hr = com_call(source, 5, 1, &a);
    if ((i32)hr < 0) return hr;
    if (off > valid || n > valid - off) return E_OUTOFMEMORY;
    MediaView *v = calloc(1, sizeof *v);
    if (!v) return E_OUTOFMEMORY;
    v->vt = com_vtable("IMFMediaBuffer", view_methods, COUNT(view_methods));
    atomic_init(&v->ref, 1);
    atomic_init(&v->current, n);
    addref(source);
    v->source = source; v->offset = off; v->length = n;
    *out = v;
    return S_OK;
}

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
    if (!s->nbuf) return 0x8000FFFFu; // E_UNEXPECTED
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

typedef struct { u64 vt; _Atomic u32 ref; int fd; void *stream; u64 pos; char *path; bool write, gone; } Bytes; // gone: xoá tệp khi đóng
#define BY P(Bytes, 0)
F(y_qi) { u64 *o = P(u64, 2); if (!o) return E_POINTER; *o = 0; if (!guid_eq(P(Guid, 1), &IID_IUnknown) && !guid_eq(P(Guid, 1), &IID_IMFByteStream)) return E_NOINTERFACE; atomic_fetch_add(&BY->ref, 1); *o = (u64)BY; return S_OK; }
F(y_addref) { return atomic_fetch_add(&BY->ref, 1) + 1; }
F(y_release) { Bytes *b = BY; const u32 n = atomic_fetch_sub(&b->ref, 1) - 1; if (!n) { if (b->fd >= 0) close(b->fd); if (b->gone && b->path) host_unlink(b->path); release(b->stream); free(b->path); free(b); } return n; }
static u64 by_len(Bytes *b) { if (b->fd >= 0) { const off_t n = lseek(b->fd, 0, SEEK_END); return n < 0 ? 0 : (u64)n; } u64 st[10] = { 0 }; const u64 a[2] = { (u64)st, 1 }; com_call(b->stream, 12, 2, a); return st[2]; }
static u32 by_read(Bytes *b, void *p, u32 n) { u32 k = 0; if (b->fd >= 0) { const ssize_t r = pread(b->fd, p, n, (off_t)b->pos); k = r > 0 ? (u32)r : 0; } else { const u64 s[3] = { b->pos, 0, 0 }, a[3] = { (u64)p, n, (u64)&k }; com_call(b->stream, 5, 3, s); com_call(b->stream, 3, 3, a); } b->pos += k; return k; }
F(y_caps) { *P(u32, 1) = 1 | 4 | (BY->write ? 2 : 0); return S_OK; }
F(y_len) { *P(u64, 1) = by_len(BY); return S_OK; }
F(y_getpos) { *P(u64, 1) = BY->pos; return S_OK; }
F(y_setpos) { BY->pos = arg(c, 1); return S_OK; }
F(y_eos) { *P(u32, 1) = BY->pos >= by_len(BY); return S_OK; }
F(y_read) { const u32 k = by_read(BY, P(void, 1), U32(2)); if (P(u32, 3)) *P(u32, 3) = k; return S_OK; }
F(y_seek) { Bytes *b = BY; b->pos = (U32(1) ? b->pos : 0) + arg(c, 2); if (P(u64, 4)) *P(u64, 4) = b->pos; return S_OK; }
#define E_ACCESS 0x80070005u
F(y_setlen) { Bytes *b = BY; if (!b->write) return E_ACCESS; return ftruncate(b->fd, (off_t)arg(c, 1)) ? 0x80070070u : S_OK; }
static u32 by_write(Bytes *b, const void *p, u32 n, u32 *done) {
    u32 k = 0; if (done) *done = 0;
    if (!b->write) return E_ACCESS;
    if (b->fd >= 0) while (k < n) { const ssize_t r = pwrite(b->fd, (const u8 *)p + k, n - k, (off_t)(b->pos + k)); if (r <= 0) return 0x80070070u; k += (u32)r; }
    else { const u64 s[3] = { b->pos, 0, 0 }, a[3] = { (u64)p, n, (u64)&k }; u32 e = com_call(b->stream, 5, 3, s); if ((i32)e < 0 || (i32)(e = com_call(b->stream, 4, 3, a)) < 0) return e; }
    b->pos += k; if (done) *done = k;
    return S_OK;
}
F(y_write) { return P(void, 1) ? by_write(BY, P(void, 1), U32(2), P(u32, 3)) : E_POINTER; }
typedef struct { u64 vt; _Atomic u32 ref; u32 n; } Count; // số byte của một lượt đọc ghi không đồng bộ, đi kèm IMFAsyncResult
F(n_qi) { if (!P(void *, 2)) return E_POINTER; if (!guid_eq(P(Guid, 1), &IID_IUnknown)) { *P(void *, 2) = NULL; return E_NOINTERFACE; } atomic_fetch_add(&P(Count, 0)->ref, 1); *P(void *, 2) = P(void, 0); return S_OK; }
F(n_addref) { return atomic_fetch_add(&P(Count, 0)->ref, 1) + 1; }
F(n_release) { const u32 n = atomic_fetch_sub(&P(Count, 0)->ref, 1) - 1; if (!n) free(P(Count, 0)); return n; }
static const ApiFn v_count[] = { f_n_qi, f_n_addref, f_n_release };
static u64 io_begin(Cpu *c, bool wr) { // (dữ liệu, cỡ, callback, trạng thái): làm ngay rồi báo qua hàng đợi việc
    const u64 *a = arg_list(c, 0); if (!a[1] || !a[3]) return E_POINTER;
    Count *n = calloc(1, sizeof *n); if (!n) return E_OUTOFMEMORY;
    n->vt = com_vtable("VigilCount", v_count, COUNT(v_count)); atomic_init(&n->ref, 1); u32 e = S_OK;
    if (wr) e = by_write(BY, (void *)a[1], (u32)a[2], &n->n); else n->n = by_read(BY, (void *)a[1], (u32)a[2]);
    void *r = mf_result(n, (void *)a[3], (void *)a[4], e); release(n); return r ? mf_job(r) : E_OUTOFMEMORY;
}
F(y_bread) { return io_begin(c, false); }
F(y_bwrite) { return io_begin(c, true); }
F(y_end) { void *n = NULL; const u64 a = (u64)&n; if (!P(void, 1) || !P(u32, 2)) return E_POINTER; *P(u32, 2) = 0; if (!com_call(P(void, 1), 6, 1, &a) && n) { *P(u32, 2) = ((Count *)n)->n; release(n); } return com_call(P(void, 1), 4, 0, NULL); }
F(y_flush) { Bytes *b = BY; if (b->write && b->fd >= 0) fdatasync(b->fd); return S_OK; }
static const ApiFn v_bytes[] = { f_y_qi, f_y_addref, f_y_release, f_y_caps, f_y_len, f_y_setlen, f_y_getpos, f_y_setpos, f_y_eos, f_y_read, f_y_bread, f_y_end, f_y_write, f_y_bwrite, f_y_end, f_y_seek, f_y_flush, f_ok };
static u32 bytes_new(int fd, void *stream, void **out) { Bytes *b = calloc(1, sizeof *b); if (!b) return E_OUTOFMEMORY; b->vt = com_vtable("IMFByteStream", v_bytes, COUNT(v_bytes)); atomic_init(&b->ref, 1); b->fd = fd; b->stream = stream; addref(stream); *out = b; return S_OK; }
static bool url_host(const u16 *url, char *host, size_t cap) { char u[4096]; w2a(url, -1, u, sizeof u); char *s = u; if (!strncasecmp(s, "file:///", 8)) s += 8; else if (!strncasecmp(s, "file://", 7)) s += 7; return path_host(s, host, cap); }
u32 mf_file(int access, int mode, const char *host, void **out) { // access: 1 đọc, 2 ghi, 3 cả hai. mode: 0 phải có sẵn, 1 phải chưa có, 2 xoá nếu có, 3 có thì mở, chưa thì tạo
    *out = NULL;
    const int fl = (access == 1 ? O_RDONLY : O_RDWR) | O_CLOEXEC | (mode == 1 ? O_CREAT | O_EXCL : mode == 2 ? O_CREAT | O_TRUNC : mode == 3 ? O_CREAT : 0), fd = open(host, access == 1 && mode ? fl | O_RDWR : fl, 0644);
    if (fd < 0) return errno == EEXIST ? 0x80070050u : errno == EACCES || errno == EROFS || errno == EISDIR ? E_ACCESS : 0x80070002u;
    const u32 e = bytes_new(fd, NULL, out); if (e) { close(fd); return e; }
    ((Bytes *)*out)->write = access & 2; ((Bytes *)*out)->path = strdup(host);
    return S_OK;
}
void mf_file_temp(void *bytes) { ((Bytes *)bytes)->gone = true; }
bool mf_url(const u16 *url, char *host, size_t cap) { return url_host(url, host, cap); }
F(MFCreateFile) { // (quyền, cách mở, cờ, đường dẫn, **ra)
    char h[4096]; void **o = P(void *, 4);
    if (!o || !P(u16, 3)) return E_POINTER;
    if (U32(0) < 1 || U32(0) > 3 || U32(1) > 4) return E_INVALIDARG;
    if (!url_host(P(u16, 3), h, sizeof h) && !U32(1)) return 0x80070002u;
    return mf_file((int)U32(0), (int)U32(1), h, o);
}
F(MFCreateMFByteStreamOnStream) { if (!P(void, 0) || !P(void *, 1)) return E_POINTER; const u32 e = bytes_new(-1, P(void, 0), P(void *, 1)); if (!e) ((Bytes *)*P(void *, 1))->write = true; return e; }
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

// ======== đổi tiếng: số kênh, tần số ========

typedef struct { SndRs rs; bool open; int ci, co, ri, ro; float *t, *o; int tcap, ocap; } Conv;
static void conv_free(Conv *v) { if (v->open) snd_rs_free(&v->rs); free(v->t); free(v->o); memset(v, 0, sizeof *v); }
static bool conv_set(Conv *v, int ci, int ri, int co, int ro) {
    conv_free(v);
    if (ci < 1 || ci > 8 || co < 1 || co > 8 || ri < 1000 || ro < 1000 || ri > 400000 || ro > 400000) return false;
    v->ci = ci; v->co = co; v->ri = ri; v->ro = ro;
    if (ri != ro) { if (!snd_rs_init(&v->rs, co)) return false; v->open = true; snd_rs_step(&v->rs, (double)ri / ro); }
    return true;
}
static void mix(const float *in, int ci, float *out, int co, int n) {
    if (ci == co) { memcpy(out, in, (size_t)n * (size_t)ci * 4); return; }
    float m[2][SND_MAX_CH]; snd_downmix(ci, m);
    for (int i = 0; i < n; i++, in += ci, out += co) {
        float l = 0, r = 0; for (int k = 0; k < ci; k++) { l += in[k] * m[0][k]; r += in[k] * m[1][k]; }
        if (co == 1) out[0] = (l + r) * 0.5f; else { out[0] = l; out[1] = r; for (int k = 2; k < co; k++) out[k] = 0; }
    }
}
static bool room(float **p, int *cap, int want) { if (*cap >= want) return true; float *q = realloc(*p, (size_t)(want + want / 2) * 4); if (!q) return false; *p = q; *cap = want + want / 2; return true; }
enum { CONV_TAIL = 132 };                          // bộ lọc cần chừng này khung phía trước
static int conv_run(Conv *v, const float *in, int n, bool end, const float **out) { // trả số khung; con trỏ sống tới lần gọi sau. end: xả nốt phần còn trong bộ lọc
    if (!room(&v->t, &v->tcap, (n + CONV_TAIL) * v->co)) return 0;
    if (n) mix(in, v->ci, v->t, v->co, n);
    if (!v->open) { *out = v->t; return n; }
    if (end) { memset(v->t + n * v->co, 0, (size_t)(CONV_TAIL * v->co) * 4); n += CONV_TAIL; }
    if (!room(&v->o, &v->ocap, (int)(((double)n + 400) * v->ro / v->ri + 16) * v->co)) return 0;
    const double step = (double)v->ri / v->ro; int got = 0;
    for (int at = 0; at < n;) {
        const int k = MIN(n - at, 1024); snd_rs_push(&v->rs, v->t + at * v->co, k); at += k;
        const int m = (int)((snd_rs_ahead(&v->rs) - CONV_TAIL) / step);
        if (m > 0) { snd_rs_read(&v->rs, v->o + got * v->co, m, NULL, NULL); got += m; }
    }
    *out = v->o;
    return got;
}
static void pcm_out(void *d, const float *s, int k, int bits, bool flt) { // k: tổng số mẫu của mọi kênh
    if (flt) { memcpy(d, s, (size_t)k * 4); return; }
    if (bits == 16) for (int j = 0; j < k; j++) { const float v = s[j] * 32768.f; ((i16 *)d)[j] = (i16)(v >= 32767 ? 32767 : v <= -32768 ? -32768 : __builtin_lrintf(v)); }
    else if (bits == 8) for (int j = 0; j < k; j++) { const float v = s[j] * 128.f + 128; ((u8 *)d)[j] = (u8)(v >= 255 ? 255 : v <= 0 ? 0 : __builtin_lrintf(v)); }
    else for (int j = 0; j < k; j++) { const double v = (double)s[j] * 2147483648.; const i32 x = v >= 2147483647. ? INT32_MAX : v <= -2147483648. ? INT32_MIN : (i32)v; if (bits == 32) ((i32 *)d)[j] = x; else { u8 *o = (u8 *)d + j * 3; o[0] = (u8)(x >> 8); o[1] = (u8)(x >> 16); o[2] = (u8)(x >> 24); } }
}
static void pcm_in(float *o, const u8 *s, int k, int bits, bool flt) {
    if (flt) { memcpy(o, s, (size_t)k * 4); return; }
    for (int j = 0; j < k; j++) o[j] = bits == 16 ? (float)((const i16 *)(const void *)s)[j] / 32768 : bits == 8 ? (float)(s[j] - 128) / 128 : bits == 24 ? (float)((i32)((u32)s[j * 3] << 8 | (u32)s[j * 3 + 1] << 16 | (u32)s[j * 3 + 2] << 24) >> 8) / 8388608.f : (float)((const i32 *)(const void *)s)[j] / 2147483648.f;
}

// ======== đổi hình: cỡ và khổ điểm ========

typedef struct { u8 *mem; size_t cap; } Scaled;
static void plane_scale(const u8 *s, int ss, int w, int h, u8 *d, int dw, int dh) { // nội suy hai chiều, tâm điểm ứng tâm điểm
    for (int y = 0; y < dh; y++, d += dw) {
        i64 fy = (((2 * (i64)y + 1) * h << 15) / dh) - 32768; fy = MAX(fy, 0); const int y0 = MIN((int)(fy >> 16), h - 1), y1 = MIN(y0 + 1, h - 1), b = (int)(fy >> 8 & 255); const u8 *p = s + (ptrdiff_t)y0 * ss, *q = s + (ptrdiff_t)y1 * ss;
        const i64 sx = ((i64)w << 16) / dw; i64 fx = (sx - 65536) / 2;
        for (int x = 0; x < dw; x++, fx += sx) { const i64 f = MAX(fx, 0); const int x0 = MIN((int)(f >> 16), w - 1), x1 = MIN(x0 + 1, w - 1), a = (int)(f >> 8 & 255); d[x] = (u8)(((p[x0] * (256 - a) + p[x1] * a) * (256 - b) + (q[x0] * (256 - a) + q[x1] * a) * b + 32768) >> 16); }
    }
}
static const VidFrame *vid_scale(const VidFrame *f, int w, int h, Scaled *t, VidFrame *o) {
    if (f->w == w && f->h == h) return f;
    const int cw = (w + 1) / 2, ch = (h + 1) / 2; const size_t n = (size_t)w * (size_t)h + 2 * (size_t)cw * (size_t)ch;
    if (t->cap < n) { u8 *q = realloc(t->mem, n); if (!q) return NULL; t->mem = q; t->cap = n; }
    *o = *f; o->w = w; o->h = h; o->stride[0] = w; o->stride[1] = cw; o->pl[0] = t->mem; o->pl[1] = t->mem + (size_t)w * (size_t)h; o->pl[2] = o->pl[1] + (size_t)cw * (size_t)ch;
    plane_scale(f->pl[0], f->stride[0], f->w, f->h, (u8 *)o->pl[0], w, h);
    for (int p = 1; p < 3; p++) plane_scale(f->pl[p], f->stride[1], (f->w + 1) / 2, (f->h + 1) / 2, (u8 *)o->pl[p], cw, ch);
    return o;
}
static bool is_rgb(u32 sub) { return sub == SUB_RGB32 || sub == SUB_ARGB32; }
static void *manager_device(void *u);
static Buf *buf3(void *p);
static void buf_device(Buf *b, void *dev, u32 sub, u32 rows);
static u32 vid_pitch(u32 sub, u32 w) { return w * (is_rgb(sub) ? 4 : sub == SUB_YUY2 ? 2 : 1); }
static u32 vid_size(u32 sub, u32 w, u32 h) { return is_rgb(sub) || sub == SUB_YUY2 ? vid_pitch(sub, w) * h : w * h + 2 * ((w + 1) / 2) * ((h + 1) / 2); }
static void vid_write(const VidFrame *f, u32 sub, u8 *d) { // các hàng liền nhau
    const u32 p = vid_pitch(sub, (u32)f->w);
    if (is_rgb(sub)) yuv_bgra(f, d, p); else if (sub == SUB_YUY2) yuv_yuy2(f, d, p); else if (sub == SUB_NV12) yuv_nv12(f, d, p, f->h);
    else if (sub == SUB_YV12) { VidFrame g = *f; g.pl[1] = f->pl[2]; g.pl[2] = f->pl[1]; yuv_i420(&g, d, p, f->h); } else yuv_i420(f, d, p, f->h);
}

// ======== bộ biến đổi: IMFTransform ========

enum { K_H264, K_AAC, K_MP3, K_RESAMPLE, K_VIDEO, K_COLOR, K_KINDS };    // K_COLOR: Color Converter DMO, cùng lõi với K_VIDEO
typedef struct {
    u64 vt; _Atomic u32 ref; int kind; bool dmo; pthread_mutex_t mu; Attr *in, *out, *attrs;
    H264 *h; Aac *aac; Mp3 *mp3; Conv conv; Scaled scaled;
    bool have, drain, tail, has_pts; VidFrame vf; int w, hh, num, den; i64 pts, dur, frames;   // tiếng: pts là mốc của mẫu đầu, frames số khung đã ra từ đó
    int rate, ch, bits, orate, och, obits; bool flt, oflt, adts;
    float *pcm; int n, at, cap; u8 *bytes; size_t nb, bcap; void *held, *dev;                         // held: mẫu hình đang giữ của bộ đổi hình
} Mft;
static const struct { Guid clsid, cat; const u16 *name; u32 major, sin[6], sout[6]; } mfts[K_KINDS] = {
    { { 0x62ce7e72, 0x4c71, 0x4d20, { 0xb1, 0x5d, 0x45, 0x28, 0x31, 0xa8, 0x7d, 0x9d } }, { 0xd6c02d4b, 0x6833, 0x45b4, { 0x97, 0x1a, 0x05, 0xa4, 0xb0, 0x4b, 0xab, 0x91 } }, u"Microsoft H264 Video Decoder MFT", MAJOR_VIDEO, { SUB_H264 }, { SUB_NV12, SUB_YV12, SUB_IYUV, SUB_I420, SUB_YUY2 } },
    { { 0x32d186a7, 0x218f, 0x4c75, { 0x88, 0x76, 0xdd, 0x77, 0x27, 0x3a, 0x89, 0x99 } }, { 0x9ea73fb4, 0xef7a, 0x4559, { 0x8d, 0x5d, 0x71, 0x9d, 0x8f, 0x04, 0x26, 0xc7 } }, u"Microsoft AAC Audio Decoder MFT", MAJOR_AUDIO, { 0x1610 }, { 3, 1 } },
    { { 0xbbeea841, 0x0a63, 0x4f52, { 0xa7, 0xab, 0xa9, 0xb3, 0xa8, 0x4e, 0xd3, 0x8a } }, { 0x9ea73fb4, 0xef7a, 0x4559, { 0x8d, 0x5d, 0x71, 0x9d, 0x8f, 0x04, 0x26, 0xc7 } }, u"MP3 Decoder MFT", MAJOR_AUDIO, { 0x55 }, { 3, 1 } },
    { { 0xf447b69e, 0x1884, 0x4a7e, { 0x80, 0x55, 0x34, 0x6f, 0x74, 0xd6, 0xed, 0xb3 } }, { 0x11064c48, 0x3648, 0x4ed0, { 0x93, 0x2e, 0x05, 0xce, 0x8a, 0xc8, 0x11, 0xb7 } }, u"Resampler MFT", MAJOR_AUDIO, { 3, 1 }, { 3, 1 } },
    { { 0x88753b26, 0x5b24, 0x49bd, { 0xb2, 0xe7, 0x0c, 0x44, 0x5c, 0x78, 0xc9, 0x82 } }, { 0x302ea3fc, 0xaa5f, 0x47f9, { 0x9f, 0x7a, 0xc2, 0x18, 0x8b, 0xb1, 0x63, 0x02 } }, u"Microsoft Video Processor MFT", MAJOR_VIDEO, { SUB_NV12, SUB_YV12, SUB_IYUV, SUB_I420, SUB_YUY2, SUB_RGB32 }, { SUB_RGB32, SUB_ARGB32, SUB_NV12, SUB_IYUV, SUB_I420, SUB_YUY2 } },
    { { 0x98230571, 0x0087, 0x4204, { 0xb0, 0x20, 0x32, 0x82, 0x53, 0x8e, 0x57, 0xd3 } }, { 0x12e17c21, 0x532c, 0x4a6e, { 0x8a, 0x1c, 0x40, 0x82, 0x5a, 0x73, 0x63, 0x97 } }, u"Color Converter MFT", MAJOR_VIDEO, { SUB_NV12, SUB_YV12, SUB_IYUV, SUB_I420, SUB_YUY2, SUB_RGB32 }, { SUB_RGB32, SUB_ARGB32, SUB_NV12, SUB_IYUV, SUB_I420, SUB_YUY2 } } };
#define TF P(Mft, 0)
#define E_NOTSET 0xC00D6D60u
#define E_CHANGE 0xC00D6D61u
#define E_MOREINPUT 0xC00D6D72u
#define E_NOTACCEPTING MF_E(0x36B5)
static u32 fmt_dup(Attr *t, void **out) { Attr *n = type_new(); if (!n) return E_OUTOFMEMORY; copy_all(t, n); *out = n; return S_OK; }
static void mft_flush(Mft *t) {
    if (t->h) h264_reset(t->h);
    if (t->aac) aac_reset(t->aac);
    if (t->mp3) mp3_reset(t->mp3);
    if (t->conv.open) conv_set(&t->conv, t->conv.ci, t->conv.ri, t->conv.co, t->conv.ro);
    release(t->held); t->held = NULL; t->have = t->drain = t->tail = t->has_pts = false; t->n = t->at = 0; t->nb = 0; t->frames = 0;
}
F(t_qi) { Mft *t = TF; u64 *o = P(u64, 2); if (!o) return E_POINTER; *o = 0; if (!guid_eq(P(Guid, 1), &IID_IUnknown) && !guid_eq(P(Guid, 1), &IID_IMFTransform)) return E_NOINTERFACE; atomic_fetch_add(&t->ref, 1); *o = (u64)t; return S_OK; }
F(t_addref) { return atomic_fetch_add(&TF->ref, 1) + 1; }
F(t_release) {
    Mft *t = TF; const u32 n = atomic_fetch_sub(&t->ref, 1) - 1;
    if (!n) { release(t->held); release(t->dev); release(t->in); release(t->out); release(t->attrs); h264_free(t->h); aac_free(t->aac); mp3_free(t->mp3); conv_free(&t->conv); free(t->scaled.mem); free(t->pcm); free(t->bytes); free(t); }
    return n;
}
F(t_limits) { for (int i = 1; i < 5; i++) if (P(u32, i)) *P(u32, i) = 1; return S_OK; }
F(t_count) { if (!P(u32, 1) || !P(u32, 2)) return E_POINTER; *P(u32, 1) = *P(u32, 2) = 1; return S_OK; }
static u32 mft_outsize(const Mft *t) { return t->kind == K_H264 || t->kind == K_VIDEO ? vid_size(t->out ? sub_of(t->out, &MT_SUB) : SUB_NV12, (u32)t->w, (u32)t->hh) : (u32)((t->kind == K_AAC ? 1024 : t->kind == K_MP3 ? 1152 : 4096) * (t->och ? t->och : 2) * (t->obits ? t->obits : 32) / 8); }
F(t_ininfo) { u64 *o = P(u64, 2); if (U32(1)) return E_STREAMNUMBER; if (!o) return E_POINTER; const Mft *t = TF; memset(o, 0, 24); ((u32 *)o)[2] = t->kind == K_VIDEO ? 7 : 1; ((u32 *)o)[3] = t->kind == K_VIDEO && t->in ? vid_size(sub_of(t->in, &MT_SUB), (u32)t->vf.w, (u32)t->vf.h) : 0; return S_OK; }
F(t_outinfo) { u32 *o = P(u32, 2); if (U32(1)) return E_STREAMNUMBER; if (!o) return E_POINTER; const Mft *t = TF; o[0] = t->kind == K_H264 || t->kind == K_VIDEO ? 7 | (t->dev ? 0x100 : 0) : 0; o[1] = mft_outsize(t); o[2] = 0; return S_OK; }
F(t_attrs) { if (!P(void *, 1)) return E_POINTER; addref(TF->attrs); *P(void *, 1) = TF->attrs; return S_OK; }
static u32 list_at(const u32 *l, u32 i) { u32 k = 0; while (k < 6 && l[k]) k++; return i < k ? l[i] : 0; }
F(t_inavail) {
    const Mft *t = TF; if (U32(1)) return E_STREAMNUMBER; if (!P(void *, 3)) return E_POINTER;
    const u32 s = list_at(mfts[t->kind].sin, U32(2)); if (!s) return E_NO_MORE_TYPES;
    Attr *a = type_new(); if (!a) return E_OUTOFMEMORY;
    putg(a, &MT_MAJOR, sub_guid(mfts[t->kind].major)); putg(a, &MT_SUB, sub_guid(s)); if (t->kind == K_AAC) put32(a, &MT_PAYLOAD, 0);
    *P(void *, 3) = a; return S_OK;
}
static Attr *vid_type(u32 sub, int w, int h, int num, int den) {
    Attr *a = type_new(); if (!a) return NULL;
    putg(a, &MT_MAJOR, sub_guid(MAJOR_VIDEO)); putg(a, &MT_SUB, sub_guid(sub));
    put64(a, &MT_FRAME_SIZE, (u64)(u32)w << 32 | (u32)h); if (num) put64(a, &MT_FRAME_RATE, (u64)(u32)num << 32 | (u32)den); put64(a, &MT_PAR, 1ull << 32 | 1); put32(a, &MT_INTERLACE, 2);
    put32(a, &MT_STRIDE, vid_pitch(sub, (u32)w)); put32(a, &MT_SAMPLE_SIZE, vid_size(sub, (u32)w, (u32)h)); put32(a, &MT_INDEP, 1); put32(a, &MT_FIXED, 1);
    return a;
}
static Attr *snd_type(u32 sub, int rate, int ch, int bits) {
    Attr *a = type_new(); if (!a) return NULL;
    putg(a, &MT_MAJOR, sub_guid(MAJOR_AUDIO)); putg(a, &MT_SUB, sub_guid(sub)); put32(a, &MT_CH, (u32)ch); put32(a, &MT_RATE, (u32)rate); put32(a, &MT_BITS, (u32)bits); put32(a, &MT_ALIGN, (u32)(ch * bits / 8)); put32(a, &MT_AVG, (u32)(ch * bits / 8 * rate)); put32(a, &MT_INDEP, 1); put32(a, &MT_FIXED, 1);
    return a;
}
F(t_outavail) {
    Mft *t = TF; if (U32(1)) return E_STREAMNUMBER; if (!P(void *, 3)) return E_POINTER;
    if (!t->in) { // hai DMO cũ liệt kê khuôn thô ngay từ đầu, chỉ có loại lớn và loại nhỏ
        if (t->kind == K_VIDEO && !t->dmo) return E_NO_MORE_TYPES;
        if (t->kind != K_RESAMPLE && !t->dmo) return E_NOTSET;
        const u32 k = list_at(mfts[t->kind].sout, U32(2)); if (!k) return E_NO_MORE_TYPES;
        Attr *a = type_new(); if (!a) return E_OUTOFMEMORY;
        putg(a, &MT_MAJOR, sub_guid(mfts[t->kind].major)); putg(a, &MT_SUB, sub_guid(k)); *P(void *, 3) = a;
        return S_OK;
    }
    const bool snd = mfts[t->kind].major == MAJOR_AUDIO; const u32 i = U32(2), s = list_at(mfts[t->kind].sout, snd ? i & 1 : i);
    if (!s || (snd && i > (t->ch > 2 ? 3u : 1u))) return E_NO_MORE_TYPES;
    return (*P(void *, 3) = snd ? snd_type(s, t->rate, i > 1 ? 2 : t->ch, s == 3 ? 32 : 16) : vid_type(s, t->w, t->hh, t->num, t->den)) ? S_OK : E_OUTOFMEMORY;
}
static bool listed(const u32 *l, u32 s) { for (int i = 0; i < 6; i++) if (l[i] && l[i] == s) return true; return false; }
F(t_setin) {
    Mft *t = TF; Attr *a = P(Attr, 2); const bool test = U32(3) & 1; Item z;
    if (U32(1)) return E_STREAMNUMBER;
    if (!a) { if (!test) { release(t->in); t->in = NULL; } return S_OK; }
    if (sub_of(a, &MT_MAJOR) != mfts[t->kind].major || !listed(mfts[t->kind].sin, sub_of(a, &MT_SUB))) return E_MEDIATYPE;
    const int rate = (int)get32(a, &MT_RATE, 0), ch = (int)get32(a, &MT_CH, 0), bits = (int)get32(a, &MT_BITS, 16); const u32 sub = sub_of(a, &MT_SUB);
    if (mfts[t->kind].major == MAJOR_AUDIO && (rate < 1000 || rate > 400000 || ch < 1 || ch > 8)) return E_MEDIATYPE;
    if (t->kind == K_RESAMPLE && sub == 1 && bits != 8 && bits != 16 && bits != 24 && bits != 32) return E_MEDIATYPE;
    int w = t->w, h = t->hh; if (val(a, &MT_FRAME_SIZE, T_U64, &z)) { w = (int)(z.u >> 32); h = (int)(u32)z.u; if (w < 1 || h < 1 || w > 8192 || h > 8192) return E_MEDIATYPE; } else if (t->kind == K_VIDEO) return E_MEDIATYPE;
    if (test) return S_OK;
    pthread_mutex_lock(&t->mu); u32 e = S_OK;
    if (t->kind == K_H264) { h264_free(t->h); t->h = h264_new(); t->have = t->drain = false; if (!t->h) e = E_OUTOFMEMORY; else if (val(a, &MT_SEQ, T_BLOB, &z) && z.n) h264_send(t->h, z.p, z.n, 0); }
    else if (t->kind == K_AAC) {
        t->adts = get32(a, &MT_PAYLOAD, 0) == 1; Aac *n = NULL;
        if (val(a, &MT_USER, T_BLOB, &z) && z.n > 13) n = aac_new((const u8 *)z.p + 12, z.n - 12); // 12 byte đầu là phần đuôi của HEAACWAVEINFO
        if (!n) n = aac_new_plain(rate, ch);
        if (!n) e = E_MEDIATYPE; else { aac_free(t->aac); t->aac = n; }
    } else if (t->kind == K_MP3) { mp3_free(t->mp3); if (!(t->mp3 = mp3_new())) e = E_OUTOFMEMORY; }
    if (!e) {
        t->w = w; t->hh = h; t->rate = t->aac ? aac_rate(t->aac) : rate; t->ch = t->aac ? aac_channels(t->aac) : ch; t->bits = sub == 3 ? 32 : bits; t->flt = sub == 3; if (val(a, &MT_FRAME_RATE, T_U64, &z)) { t->num = (int)(z.u >> 32); t->den = (int)(u32)z.u; }
        t->vf.w = w; t->vf.h = h; t->vf.matrix = (int)get32(a, &MT_MATRIX, 0) == 1 ? 1 : (int)get32(a, &MT_MATRIX, 0) == 2 ? 6 : h >= 720 ? 1 : 6; t->vf.full = get32(a, &MT_RANGE, 0) == 1;
        void *n = NULL; fmt_dup(a, &n); release(t->in); t->in = n; release(t->out); t->out = NULL;
    }
    pthread_mutex_unlock(&t->mu);
    return e;
}
F(t_setout) {
    Mft *t = TF; Attr *a = P(Attr, 2); const bool test = U32(3) & 1; Item z;
    if (U32(1)) return E_STREAMNUMBER;
    if (!a) { if (!test) { release(t->out); t->out = NULL; } return S_OK; }
    if (!t->in) return E_NOTSET;
    const u32 sub = sub_of(a, &MT_SUB);
    if (sub_of(a, &MT_MAJOR) != mfts[t->kind].major || !listed(mfts[t->kind].sout, sub)) return E_MEDIATYPE;
    int w = t->w, h = t->hh;
    if (mfts[t->kind].major == MAJOR_VIDEO) {
        if (val(a, &MT_FRAME_SIZE, T_U64, &z)) { w = (int)(z.u >> 32); h = (int)(u32)z.u; }
        if (w < 1 || h < 1 || w > 8192 || h > 8192 || (t->kind == K_H264 && (w != t->w || h != t->hh))) return E_MEDIATYPE;
        if (!test) { t->w = w; t->hh = h; }
    } else {
        const int rate = (int)get32(a, &MT_RATE, (u32)t->rate), ch = (int)get32(a, &MT_CH, (u32)t->ch), bits = (int)get32(a, &MT_BITS, sub == 3 ? 32 : 16);
        if ((sub == 3 && bits != 32) || (sub == 1 && bits != 8 && bits != 16 && bits != 24 && bits != 32) || (t->kind != K_RESAMPLE && (rate != t->rate || (ch != t->ch && ch != 2)))) return E_MEDIATYPE;
        if (!test) { pthread_mutex_lock(&t->mu); t->orate = rate; t->och = ch; t->obits = bits; t->oflt = sub == 3; const bool ok = conv_set(&t->conv, t->ch, t->rate, ch, rate); t->n = t->at = 0; pthread_mutex_unlock(&t->mu); if (!ok) return E_MEDIATYPE; }
    }
    if (!test) { void *n = NULL; fmt_dup(a, &n); release(t->out); t->out = n; }
    return S_OK;
}
F(t_getin) { if (U32(1)) return E_STREAMNUMBER; if (!TF->in) return E_NOTSET; return P(void *, 2) ? fmt_dup(TF->in, P(void *, 2)) : E_POINTER; }
F(t_getout) { if (U32(1)) return E_STREAMNUMBER; if (!TF->out) return E_NOTSET; return P(void *, 2) ? fmt_dup(TF->out, P(void *, 2)) : E_POINTER; }
static bool mft_ready(Mft *t) { // có sẵn một mẫu ra
    if (t->kind == K_H264) { if (!t->have && t->h) { t->have = h264_get(t->h, &t->vf, t->drain); if (!t->have) t->drain = false; } return t->have; }
    if (t->kind == K_VIDEO) return t->held != NULL;
    return t->n > t->at;
}
F(t_instat) { if (U32(1)) return E_STREAMNUMBER; if (!P(u32, 2)) return E_POINTER; Mft *t = TF; pthread_mutex_lock(&t->mu); *P(u32, 2) = !mft_ready(t); pthread_mutex_unlock(&t->mu); return S_OK; }
F(t_outstat) { if (!P(u32, 1)) return E_POINTER; Mft *t = TF; pthread_mutex_lock(&t->mu); *P(u32, 1) = mft_ready(t); pthread_mutex_unlock(&t->mu); return S_OK; }
static void pcm_push(Mft *t, const float *s, int frames, bool end) {
    const float *o = NULL; const int k = conv_run(&t->conv, s, frames, end, &o);
    if (t->at == t->n) t->at = t->n = 0;
    if (k > 0 && room(&t->pcm, &t->cap, (t->n + k) * t->och)) { memcpy(t->pcm + t->n * t->och, o, (size_t)(k * t->och) * 4); t->n += k; }
}
F(t_message) {
    Mft *t = TF; const u32 m = U32(1);
    if (m == 0) { pthread_mutex_lock(&t->mu); mft_flush(t); pthread_mutex_unlock(&t->mu); }
    else if (m == 1) { pthread_mutex_lock(&t->mu); if (t->kind == K_H264) t->drain = true; else if (t->conv.open && !t->tail) { pcm_push(t, NULL, 0, true); t->tail = true; } pthread_mutex_unlock(&t->mu); }
    else if (m == 2) { // thiết bị D3D11: chỉ bộ giải mã hình nhận, và chỉ khi thiết bị có ảnh NV12. Từ đó ta tự cấp mẫu ra
        void *d = arg(c, 2) && t->kind == K_H264 ? manager_device(P(void, 2)) : NULL; u32 sup = 0;
        if (arg(c, 2)) { const u64 a[2] = { 103, (u64)&sup }; if (!d || (i32)com_call(d, 29, 2, a) < 0 || !(sup & 0x20)) { release(d); return E_NOTIMPL; } }
        pthread_mutex_lock(&t->mu); void *o = t->dev; t->dev = d; pthread_mutex_unlock(&t->mu); release(o);
    }
    return S_OK;
}
static bool bytes_add(Mft *t, const u8 *p, u32 n) { if (t->bcap < t->nb + n) { u8 *q = realloc(t->bytes, t->nb + n + 4096); if (!q) return false; t->bytes = q; t->bcap = t->nb + n + 4096; } memcpy(t->bytes + t->nb, p, n); t->nb += n; return true; }
F(t_input) {
    Mft *t = TF; void *s = P(void, 2);
    if (U32(1)) return E_STREAMNUMBER;
    if (!s) return E_POINTER;
    if (!t->in || (t->kind != K_H264 && !t->out)) return E_NOTSET;
    pthread_mutex_lock(&t->mu);
    if (mft_ready(t)) { pthread_mutex_unlock(&t->mu); return E_NOTACCEPTING; }
    i64 ts = 0; u64 a = (u64)&ts; const bool timed = !com_call(s, 35, 1, &a); u32 e = S_OK;
    i64 du = 0; a = (u64)&du; if (!com_call(s, 37, 1, &a)) t->dur = du;
    if (t->kind == K_VIDEO) { addref(s); t->held = s; t->pts = ts; t->has_pts = timed; pthread_mutex_unlock(&t->mu); return S_OK; }
    void *b = NULL; a = (u64)&b; u8 *p; u32 n = 0;
    if ((i32)(e = com_call(s, 41, 1, &a)) < 0 || !b) { pthread_mutex_unlock(&t->mu); return e ? e : E_INVALIDARG; }
    if (!buf_lock(b, &p, &n)) e = E_INVALIDARG;
    else {
        if (t->kind == K_H264) { h264_send(t->h, p, n, ts); if (h264_error(t->h) && !t->have) fprintf(stderr, "vigil: phim: %s\n", h264_error(t->h)); }
        else {
            if (timed) { t->pts = ts; t->frames = 0; t->has_pts = true; }
            static __thread float *f; if (!f && !(f = malloc(sizeof(float) * 1024 * 8))) e = E_OUTOFMEMORY; // 32 KB, mỗi luồng giải mã một lần
            if (e) ;
            else if (t->kind == K_AAC) {
                const bool ad = t->adts || (n > 7 && p[0] == 0xff && (p[1] & 0xf6) == 0xf0);
                for (u32 at = 0; at < n;) { u32 k = n - at; if (ad) { if (k < 7 || p[at] != 0xff || (p[at + 1] & 0xf6) != 0xf0) break; const u32 z = (p[at + 3] & 3u) << 11 | (u32)p[at + 4] << 3 | p[at + 5] >> 5; if (z < 7 || z > k) break; k = z; } const int g = aac_decode(t->aac, p + at, k, f); if (g > 0) pcm_push(t, f, g, false); at += k; }
            } else if (t->kind == K_MP3) {
                if (!bytes_add(t, p, n)) e = E_OUTOFMEMORY;
                size_t at = 0; Mp3Head h;
                while (at + 4 <= t->nb) { if (!mp3_head(t->bytes + at, 4, &h)) { at++; continue; } if (at + (size_t)h.bytes > t->nb) break; const int g = mp3_decode(t->mp3, t->bytes + at, t->nb - at, f); if (g > 0 && h.ch == t->ch) pcm_push(t, f, g, false); else if (g > 0) { float x[2304]; mix(f, h.ch, x, t->ch, g); pcm_push(t, x, g, false); } at += (size_t)h.bytes; }
                t->nb -= at; memmove(t->bytes, t->bytes + at, t->nb);
            } else {
                const int al = t->ch * t->bits / 8; int fr = (int)(n / (u32)al);
                while (fr > 0) { const int g = MIN(fr, 1024); pcm_in(f, p, g * t->ch, t->bits, t->flt); pcm_push(t, f, g, false); p += g * al; fr -= g; }
            }
        }
        com_call(b, 4, 0, NULL);
    }
    release(b); pthread_mutex_unlock(&t->mu);
    return e;
}
static bool yuv_wrap(VidFrame *f, u32 sub, const u8 *p, u32 n, Scaled *t, VidFrame *o) { // mẫu vào thành ba lớp 4:2:0
    const int w = f->w, h = f->h, cw = (w + 1) / 2, ch = (h + 1) / 2; const size_t y = (size_t)w * (size_t)h, c = (size_t)cw * (size_t)ch;
    if (n < vid_size(sub, (u32)w, (u32)h)) return false;
    *o = *f; o->stride[0] = w; o->stride[1] = cw;
    if (sub == SUB_IYUV || sub == SUB_I420 || sub == SUB_YV12) { o->pl[0] = p; o->pl[1] = p + y + (sub == SUB_YV12 ? c : 0); o->pl[2] = p + y + (sub == SUB_YV12 ? 0 : c); return true; }
    if (t->cap < y + 2 * c) { u8 *q = realloc(t->mem, y + 2 * c); if (!q) return false; t->mem = q; t->cap = y + 2 * c; }
    u8 *Y = t->mem, *U = Y + y, *V = U + c; o->pl[0] = Y; o->pl[1] = U; o->pl[2] = V;
    if (sub == SUB_NV12) { o->pl[0] = p; for (size_t i = 0; i < c; i++) { U[i] = p[y + 2 * i]; V[i] = p[y + 2 * i + 1]; } return true; }
    if (sub == SUB_YUY2) { for (int j = 0; j < h; j++) { const u8 *s = p + (size_t)j * (size_t)w * 2; for (int i = 0; i < w; i++) Y[(size_t)j * (size_t)w + (size_t)i] = s[i * 2]; if (!(j & 1)) for (int i = 0; i < w / 2; i++) { U[(size_t)(j / 2 * cw + i)] = s[i * 4 + 1]; V[(size_t)(j / 2 * cw + i)] = s[i * 4 + 3]; } } return true; }
    const bool hd = f->matrix == 1; const int kr = hd ? 183 * 256 / 1000 : 66, kg = hd ? 614 * 256 / 1000 : 129, kb = hd ? 62 * 256 / 1000 : 25; // BGRX, dải hẹp
    for (int j = 0; j < h; j++) { const u8 *s = p + (size_t)j * (size_t)w * 4; for (int i = 0; i < w; i++) Y[(size_t)j * (size_t)w + (size_t)i] = (u8)(((kr * s[i * 4 + 2] + kg * s[i * 4 + 1] + kb * s[i * 4] + 128) >> 8) + 16); }
    for (int j = 0; j < ch; j++) for (int i = 0; i < cw; i++) { const u8 *s = p + ((size_t)(j * 2) * (size_t)w + (size_t)i * 2) * 4; const int B_ = s[0], G = s[1], R = s[2]; U[(size_t)(j * cw + i)] = (u8)((hd ? (-26 * R - 86 * G + 112 * B_ + 128) >> 8 : (-38 * R - 74 * G + 112 * B_ + 128) >> 8) + 128); V[(size_t)(j * cw + i)] = (u8)((hd ? (112 * R - 102 * G - 10 * B_ + 128) >> 8 : (112 * R - 94 * G - 18 * B_ + 128) >> 8) + 128); }
    return true;
}
F(t_output) {
    Mft *t = TF; const u32 cnt = U32(2); u8 *d = P(u8, 3); u32 *st = P(u32, 4), e = S_OK; // d: {số luồng, mẫu, tình trạng, sự kiện}, 32 byte
    if (!d || cnt != 1) return E_INVALIDARG;
    if (st) *st = 0;
    if (!t->in) return E_NOTSET;
    pthread_mutex_lock(&t->mu);
    *(u32 *)(d + 16) = 0;
    if (!mft_ready(t)) { if (t->tail) t->tail = false; pthread_mutex_unlock(&t->mu); return E_MOREINPUT; }
    if (t->kind == K_H264 && (t->vf.w != t->w || t->vf.h != t->hh)) { t->w = t->vf.w; t->hh = t->vf.h; release(t->out); t->out = NULL; *(u32 *)(d + 16) = 0x100; pthread_mutex_unlock(&t->mu); return E_CHANGE; }
    if (!t->out) { pthread_mutex_unlock(&t->mu); return E_NOTSET; }
    void *s = *(void **)(d + 8), *b = NULL; const bool own = !s; u8 *p; u32 n = 0, max = 0;
    if (own) { Sample *q = sample_new(); Buf *z = q ? buf_new(mft_outsize(t), 15) : NULL; if (!z) { if (q) com_call(q, 2, 0, NULL); pthread_mutex_unlock(&t->mu); return E_OUTOFMEMORY; } if (t->kind == K_H264) { const u32 so = sub_of(t->out, &MT_SUB); z->pitch = (int)vid_pitch(so, (u32)t->w); if (t->dev) buf_device(z, t->dev, so, (u32)t->hh); } q->buf[0] = z; q->nbuf = 1; s = q; }
    u64 g[2] = { 0, (u64)&b }; e = com_call(s, 40, 2, g);
    if (!e && b) {
        g[0] = (u64)&max; com_call(b, 7, 1, g);
        if (!buf_lock(b, &p, &n)) e = E_INVALIDARG;
        else {
            u32 used = 0; i64 ts = 0, du = t->dur;
            if (t->kind == K_H264) { used = mft_outsize(t); if (max < used) e = E_BUFFERTOOSMALL; else { vid_write(&t->vf, sub_of(t->out, &MT_SUB), p); ts = t->vf.pts; t->have = false; if (!du && t->num) du = (i64)10000000 * t->den / t->num; } }
            else if (t->kind == K_VIDEO) {
                used = mft_outsize(t); void *ib = NULL; u64 q = (u64)&ib; u8 *ip; u32 in = 0; const u32 si = sub_of(t->in, &MT_SUB), so = sub_of(t->out, &MT_SUB); Scaled tmp = { 0 }; VidFrame a, z; const VidFrame *r;
                if (max < used) e = E_BUFFERTOOSMALL;
                else if (com_call(t->held, 41, 1, &q) || !ib || !buf_lock(ib, &ip, &in)) e = E_INVALIDARG;
                else {
                    if (is_rgb(si) && is_rgb(so) && t->vf.w == t->w && t->vf.h == t->hh && in >= used) memcpy(p, ip, used);
                    else if (!yuv_wrap(&t->vf, si, ip, in, &tmp, &a) || !(r = vid_scale(&a, t->w, t->hh, &t->scaled, &z))) e = E_INVALIDARG; else vid_write(r, so, p);
                    com_call(ib, 4, 0, NULL);
                }
                release(ib); free(tmp.mem); if (e != E_BUFFERTOOSMALL) { release(t->held); t->held = NULL; } ts = t->pts;
            } else {
                const int al = t->och * t->obits / 8, unit = t->kind == K_AAC ? 1024 : t->kind == K_MP3 ? 1152 : 1 << 20, k = MIN(MIN(t->n - t->at, unit), (int)(max / (u32)al));
                if (k <= 0) e = E_BUFFERTOOSMALL;
                else { pcm_out(p, t->pcm + t->at * t->och, k * t->och, t->obits, t->oflt); used = (u32)(k * al); t->at += k; ts = t->pts + t->frames * 10000000 / t->orate; du = (t->frames + k) * 10000000 / t->orate - t->frames * 10000000 / t->orate; t->frames += k; if (t->at < t->n) *(u32 *)(d + 16) = 0x1000000; }
            }
            com_call(b, 4, 0, NULL);
            if (!e) { g[0] = used; com_call(b, 6, 1, g); g[0] = (u64)ts; if (t->kind == K_H264 || t->has_pts) com_call(s, 36, 1, g); g[0] = (u64)du; if (du) com_call(s, 38, 1, g); }
        }
    } else if (!e) e = E_INVALIDARG;
    release(b);
    if (own) { if (e) release(s); else *(void **)(d + 8) = s; }
    pthread_mutex_unlock(&t->mu);
    return e;
}
static const ApiFn v_mft[] = { f_t_qi, f_t_addref, f_t_release, f_t_limits, f_t_count, f_notimpl, f_t_ininfo, f_t_outinfo, f_t_attrs, f_notimpl, f_notimpl, f_notimpl, f_notimpl, f_t_inavail, f_t_outavail, f_t_setin, f_t_setout, f_t_getin, f_t_getout, f_t_instat, f_t_outstat, f_notimpl, f_notimpl, f_t_message, f_t_input, f_t_output };
static u32 mft_new(int kind, const Guid *iid, void **out) {
    *out = NULL; Mft *t = calloc(1, sizeof *t); if (!t) return E_OUTOFMEMORY;
    t->vt = com_vtable("IMFTransform", v_mft, COUNT(v_mft)); atomic_init(&t->ref, 1); t->kind = kind == K_COLOR ? K_VIDEO : kind; t->dmo = kind == K_COLOR; pthread_mutex_init(&t->mu, NULL); t->attrs = calloc(1, sizeof(Attr));
    if (!t->attrs) { free(t); return E_OUTOFMEMORY; }
    attr_init(t->attrs, 0, "IMFAttributes", v_attr, COUNT(v_attr));
    if (kind == K_H264) put32(t->attrs, &SA_D3D11, 1);
    const u64 a[2] = { (u64)iid, (u64)out }; const u32 e = com_call(t, 0, 2, a); com_call(t, 2, 0, NULL);
    return e;
}
#define MAKER(k) static u32 make_##k(const Guid *iid, void **out) { return mft_new(k, iid, out); }
MAKER(K_H264) MAKER(K_AAC) MAKER(K_MP3) MAKER(K_RESAMPLE) MAKER(K_VIDEO) MAKER(K_COLOR)

// ---- tìm bộ biến đổi ----
typedef struct { Attr a; int kind; void *obj; } Activate;
static void act_free(Attr *a) { release(((Activate *)a)->obj); }
F(ac_make) {
    Activate *a = P(Activate, 0); if (!P(void *, 2)) return E_POINTER;
    if (!a->obj && a->kind < 0) { Item t; if (!val(&a->a, &MFT_CLSID, T_GUID, &t)) return E_ATTR; const u64 fn = api_address("ole32", "CoCreateInstance"), q[5] = { (u64)&t.g, 0, 1, (u64)&IID_IMFTransform, (u64)&a->obj }; const u32 e = (u32)guest_call(c, fn, 5, q); if (e) { a->obj = NULL; return e; } }
    if (!a->obj) { const u32 e = mft_new(a->kind, &IID_IUnknown, &a->obj); if (e) return e; } const u64 q[2] = { arg(c, 1), arg(c, 2) }; return com_call(a->obj, 0, 2, q); }
F(ac_drop) { Activate *a = P(Activate, 0); release(a->obj); a->obj = NULL; return S_OK; }
static const ApiFn v_act[] = { ATTR_FNS, f_ac_make, f_ac_drop, f_ac_drop };
static u32 mft_match(const Guid *cat, const Guid *in, const Guid *out, int *hit) { // in, out: {loại lớn, loại nhỏ} hoặc NULL
    u32 n = 0;
    for (int k = 0; k < K_KINDS; k++) {
        if (cat && !guid_eq(cat, &mfts[k].cat)) continue;
        const Guid *w[2] = { in, out }; bool ok = true;
        for (int i = 0; i < 2 && ok; i++) if (w[i]) { const Guid mj = sub_guid(mfts[k].major), s = sub_guid(w[i][1].a); static const Guid none; ok = guid_eq(&w[i][0], &mj) && (guid_eq(&w[i][1], &none) || (guid_eq(&w[i][1], &s) && listed(i ? mfts[k].sout : mfts[k].sin, s.a))); }
        if (ok) hit[n++] = k;
    }
    return n;
}
F(MFTEnumEx) { // (loại, cờ, vào, ra, mảng IMFActivate, số lượng)
    const u64 *a = arg_list(c, 0); u64 **out = (u64 **)a[4]; u32 *cnt = (u32 *)a[5]; int hit[K_KINDS];
    if (!out || !cnt) return E_POINTER;
    *out = NULL; *cnt = 0;
    // Only the low three bits select transform classes. With no class
    // specified, sorting/local modifiers still enumerate synchronous MFTs.
    // LOCALMFT must never promote a software MFT to hardware.
    const u32 classes = (u32)a[1] & 7u;
    const u32 n = classes && !(classes & 1) ? 0 : mft_match((const Guid *)a[0], (const Guid *)a[2], (const Guid *)a[3], hit);
    if (!n) return S_OK;
    u64 *l = proc_alloc(n * 8, true); if (!l) return E_OUTOFMEMORY;
    for (u32 i = 0; i < n; i++) {
        Activate *q = calloc(1, sizeof *q);
        if (!q) goto failed;
        attr_init(&q->a, 3, "IMFActivate", v_act, COUNT(v_act));
        q->a.destroy = act_free;
        q->kind = hit[i];
        l[i] = (u64)q;
        if (put(&q->a, &MFT_CLSID, T_GUID, &mfts[hit[i]].clsid, 0) ||
            put(&q->a, &MFT_NAME, T_STR, mfts[hit[i]].name, (u32)wlen((const u16 *)mfts[hit[i]].name) * 2))
            goto failed;
    }
    *out = l; *cnt = n;
    return S_OK;
failed:
    for (u32 i=0; i<n && l[i]; i++) release((void *)l[i]);
    proc_free(l);
    return E_OUTOFMEMORY;
}
F(MFTEnum) { // (loại, cờ, vào, ra, thuộc tính, mảng CLSID, số lượng)
    const u64 *a = arg_list(c, 0); Guid **out = (Guid **)a[5]; u32 *cnt = (u32 *)a[6]; int hit[K_KINDS];
    if (!out || !cnt) return E_POINTER;
    *out = NULL; *cnt = 0;
    const u32 n = mft_match((const Guid *)a[0], (const Guid *)a[2], (const Guid *)a[3], hit);
    if (!n) return S_OK;
    Guid *l = *out = proc_alloc(n * 16, false); if (!l) return E_OUTOFMEMORY;
    for (u32 i = 0; i < n; i++) l[i] = mfts[hit[i]].clsid;
    *cnt = n;
    return S_OK;
}

// ======== thiết bị đồ hoạ chung ========

typedef struct { u64 vt; _Atomic u32 ref; pthread_mutex_t mu; void *dev; u32 token, gen; } Manager;
#define MG P(Manager, 0)
F(g_qi) { u64 *o = P(u64, 2); if (!o) return E_POINTER; *o = 0; if (!guid_eq(P(Guid, 1), &IID_IUnknown) && !guid_eq(P(Guid, 1), &IID_IMFDXGIDeviceManager)) return E_NOINTERFACE; atomic_fetch_add(&MG->ref, 1); *o = (u64)MG; return S_OK; }
F(g_addref) { return atomic_fetch_add(&MG->ref, 1) + 1; }
F(g_release) { Manager *m = MG; const u32 n = atomic_fetch_sub(&m->ref, 1) - 1; if (!n) { release(m->dev); free(m); } return n; }
F(g_open) { Manager *m = MG; if (!P(u64, 1)) return E_POINTER; if (!m->dev) return 0x80041000u; *P(u64, 1) = m->gen; return S_OK; } // DXVA2_E_NOT_INITIALIZED. Handle là lượt đặt thiết bị
F(g_test) { Manager *m = MG; return (u32)arg(c, 1) == m->gen && m->dev ? S_OK : 0x80041001u; }                                           // DXVA2_E_NEW_VIDEO_DEVICE
F(g_lock) { Manager *m = MG; if ((u32)arg(c, 1) != m->gen || !m->dev) return 0x80041001u; const u64 a[2] = { arg(c, 2), arg(c, 3) }; return com_call(m->dev, 0, 2, a); }
F(g_reset) { Manager *m = MG; if (!P(void, 1)) return E_POINTER; if (U32(2) != m->token) return E_INVALIDARG; pthread_mutex_lock(&m->mu); void *o = m->dev; addref(P(void, 1)); m->dev = P(void, 1); m->gen++; pthread_mutex_unlock(&m->mu); release(o); return S_OK; }
static const ApiFn v_mgr[] = { f_g_qi, f_g_addref, f_g_release, f_ok, f_g_lock, f_g_lock, f_g_open, f_g_reset, f_g_test, f_ok };
F(MFCreateDXGIDeviceManager) { static _Atomic u32 tok = 1000; if (!P(u32, 0) || !P(void *, 1)) return E_POINTER; Manager *m = calloc(1, sizeof *m); if (!m) return E_OUTOFMEMORY; m->vt = com_vtable("IMFDXGIDeviceManager", v_mgr, COUNT(v_mgr)); atomic_init(&m->ref, 1); pthread_mutex_init(&m->mu, NULL); *P(u32, 0) = m->token = atomic_fetch_add(&tok, 1); *P(void *, 1) = m; return S_OK; }
static void *manager_device(void *u) { // ID3D11Device của chương trình, đã thêm lượt giữ
    void *m = NULL; u64 a[2] = { (u64)&IID_IMFDXGIDeviceManager, (u64)&m }; void *d = NULL;
    if (!u || com_call(u, 0, 2, a) || !m) return NULL;
    Manager *g = m; if (g->dev) { a[0] = (u64)&IID_ID3D11Device; a[1] = (u64)&d; if (com_call(g->dev, 0, 2, a)) d = NULL; }
    release(m); return d;
}
static Buf *buf3(void *p) { return (Buf *)((u8 *)p - offsetof(Buf, vt3)); }
F(q_qi) { return buf_query(buf3(P(void, 0)), P(Guid, 1), P(u64, 2)); }
F(q_addref) { return atomic_fetch_add(&buf3(P(void, 0))->ref, 1) + 1; }
F(q_release) { return buf_put(buf3(P(void, 0))); }
F(q_res) { // dựng ảnh lúc thật sự có người đòi; phần lớn game chỉ khoá đệm rồi tự chép
    Buf *b = buf3(P(void, 0));
    if (!P(void *, 2)) return E_POINTER;
    if (!b->tex) {
        const u32 h = (u32)b->rows, bpp = is_rgb(b->sub) ? 4 : 1, w = (u32)b->pitch / bpp, desc[11] = { w, h, 1, 1, b->sub == SUB_ARGB32 ? 87 : b->sub == SUB_RGB32 ? 88 : 103, 1, 0, 0, 8, 0, 0 };
        const struct { const void *p; u32 row, all; } init = { b->data, (u32)b->pitch, 0 }; const u64 a[3] = { (u64)desc, (u64)&init, (u64)&b->tex };
        const u32 e = com_call(b->dev, 5, 3, a); if ((i32)e < 0) { b->tex = NULL; return e; }
    }
    const u64 a[2] = { arg(c, 1), arg(c, 2) }; return com_call(b->tex, 0, 2, a);
}
F(q_sub) { if (!P(u32, 1)) return E_POINTER; *P(u32, 1) = 0; return S_OK; }
static const ApiFn v_buf3[] = { f_q_qi, f_q_addref, f_q_release, f_q_res, f_q_sub, f_notimpl, f_notimpl };
static void buf_device(Buf *b, void *dev, u32 sub, u32 rows) { b->vt3 = com_vtable("IMFDXGIBuffer", v_buf3, COUNT(v_buf3)); b->dev = dev; addref(dev); b->sub = sub; b->rows = (int)rows; }

// ======== vài hàm tính sẵn ========

F(MFCreate2DMediaBuffer) { const u32 w = U32(0), h = U32(1), s = U32(2); if (!P(void *, 4)) return E_POINTER; if (!w || !h || w > 16384 || h > 16384 || compressed(s)) return E_INVALIDARG; Buf *b = buf_new(vid_size(s, w, h), 15); if (!b) return E_OUTOFMEMORY; b->pitch = (int)vid_pitch(s, w); *P(void *, 4) = b; return S_OK; }
F(MFCalculateImageSize) { const Guid *g = P(Guid, 0); if (!g || !P(u32, 3)) return E_POINTER; if (compressed(g->a)) return E_INVALIDARG; *P(u32, 3) = vid_size(g->a, U32(1), U32(2)); return S_OK; }
F(MFGetStrideForBitmapInfoHeader) { if (!P(i32, 2)) return E_POINTER; const u32 s = U32(0); if (compressed(s)) return E_MEDIATYPE; *P(i32, 2) = is_rgb(s) ? -(i32)vid_pitch(s, U32(1)) : (i32)vid_pitch(s, U32(1)); return S_OK; }
F(MFCopyImage) { const u64 *a = arg_list(c, 0); u8 *d = (u8 *)a[0]; const u8 *s = (const u8 *)a[2]; const i64 dp = (i32)a[1], sp = (i32)a[3]; if (!d || !s) return E_POINTER; for (u32 y = 0; y < (u32)a[5]; y++) memcpy(d + dp * y, s + sp * y, (u32)a[4]); return S_OK; }
// Các nhịp hình thông dụng có trị cố định theo tài liệu (làm tròn, riêng 23,976 là 417188); nhịp khác chia cắt
static const struct { u32 num, den, ticks; } rates[] = { { 60000, 1001, 166833 }, { 30000, 1001, 333667 }, { 24000, 1001, 417188 }, { 60, 1, 166667 }, { 30, 1, 333333 }, { 50, 1, 200000 }, { 25, 1, 400000 }, { 24, 1, 416667 } };
F(MFFrameRateToAverageTimePerFrame) {
    const u64 n = U32(0), d = U32(1); u64 *o = P(u64, 2);
    if (!o) return E_POINTER;
    if (!n || !d) return E_INVALIDARG;
    for (int i = 0; i < COUNT(rates); i++) if (n * rates[i].den == d * rates[i].num) { *o = rates[i].ticks; return S_OK; }
    *o = d * 10000000 / n;
    return S_OK;
}
F(MFAverageTimePerFrameToFrameRate) {
    const u64 t = arg(c, 0); u32 *n = P(u32, 1), *d = P(u32, 2);
    if (!n || !d) return E_POINTER;
    if (!t) { *n = *d = 0; return S_OK; }
    for (int i = 0; i < COUNT(rates); i++) if (llabs((i64)rates[i].ticks - (i64)t) <= (rates[i].num == 24000 ? 105 : 1)) { *n = rates[i].num; *d = rates[i].den; return S_OK; } // 417083 (chia thẳng) cũng là 23,976
    u64 a = 10000000, b = t; while (b) { const u64 q = a % b; a = b; b = q; }
    if (t / a > 0xffffffffull) return E_INVALIDARG;
    *n = (u32)(10000000 / a); *d = (u32)(t / a);
    return S_OK;
}
F(MFCreateWaveFormatExFromMFMediaType) { // (kiểu, WAVEFORMATEX **, cỡ *, cờ)
    Attr *a = P(Attr, 0); u8 **o = P(u8 *, 1); Item x = { 0 }; if (!a || !o) return E_POINTER;
    const u32 sub = sub_of(a, &MT_SUB), ch = get32(a, &MT_CH, 0), rate = get32(a, &MT_RATE, 0), bits = get32(a, &MT_BITS, 0); const bool ex = val(a, &MT_USER, T_BLOB, &x); const u32 n = 18 + (ex ? x.n : 0);
    u8 *w = proc_alloc(n, true); if (!w) return E_OUTOFMEMORY;
    *(u16 *)w = (u16)sub; *(u16 *)(w + 2) = (u16)ch; *(u32 *)(w + 4) = rate; *(u32 *)(w + 8) = get32(a, &MT_AVG, rate * ch * bits / 8); *(u16 *)(w + 12) = (u16)get32(a, &MT_ALIGN, ch * bits / 8); *(u16 *)(w + 14) = (u16)bits; *(u16 *)(w + 16) = (u16)(n - 18); if (ex) memcpy(w + 18, x.p, x.n);
    *o = w; if (P(u32, 2)) *P(u32, 2) = n;
    return S_OK;
}
F(MFInitMediaTypeFromWaveFormatEx) { // (kiểu, WAVEFORMATEX *, cỡ)
    Attr *a = P(Attr, 0); const u8 *w = P(u8, 1); const u32 n = U32(2); if (!a || !w) return E_POINTER; if (n < 16) return E_INVALIDARG;
    u32 tag = *(const u16 *)w; const u32 ex = n >= 18 ? *(const u16 *)(w + 16) : 0; const u8 *x = w + 18; u32 xn = 18 + ex <= n ? ex : 0;
    if (tag == 0xfffe && xn >= 22) { tag = *(const u32 *)(w + 24); x += 22; xn -= 22; }
    putg(a, &MT_MAJOR, sub_guid(MAJOR_AUDIO)); putg(a, &MT_SUB, sub_guid(tag)); put32(a, &MT_PREFER, 1); put32(a, &MT_CH, *(const u16 *)(w + 2)); put32(a, &MT_RATE, *(const u32 *)(w + 4)); put32(a, &MT_AVG, *(const u32 *)(w + 8)); put32(a, &MT_ALIGN, *(const u16 *)(w + 12)); put32(a, &MT_BITS, *(const u16 *)(w + 14)); if (tag == 1 || tag == 3) put32(a, &MT_INDEP, 1); if (xn) put(a, &MT_USER, T_BLOB, x, xn);
    return S_OK;
}
typedef struct { u64 vt; _Atomic u32 ref; void **p; u32 n; } Coll;
#define CL P(Coll, 0)
F(l_qi) { u64 *o = P(u64, 2); if (!o) return E_POINTER; *o = 0; if (!guid_eq(P(Guid, 1), &IID_IUnknown) && !guid_eq(P(Guid, 1), &IID_IMFCollection)) return E_NOINTERFACE; atomic_fetch_add(&CL->ref, 1); *o = (u64)CL; return S_OK; }
F(l_addref) { return atomic_fetch_add(&CL->ref, 1) + 1; }
F(l_clear) { Coll *l = CL; while (l->n) release(l->p[--l->n]); return S_OK; }
F(l_release) { Coll *l = CL; const u32 n = atomic_fetch_sub(&l->ref, 1) - 1; if (!n) { f_l_clear(c); free(l->p); free(l); } return n; }
F(l_count) { *P(u32, 1) = CL->n; return S_OK; }
F(l_get) { Coll *l = CL; if (U32(1) >= l->n) return E_INVALIDARG; addref(l->p[U32(1)]); *P(void *, 2) = l->p[U32(1)]; return S_OK; }
static u32 coll_put(Coll *l, u32 at, void *v) { void **q = realloc(l->p, (l->n + 1) * 8ull); if (!q) return E_OUTOFMEMORY; l->p = q; at = MIN(at, l->n); memmove(q + at + 1, q + at, (l->n - at) * 8ull); q[at] = v; addref(v); l->n++; return S_OK; }
F(l_add) { return coll_put(CL, CL->n, P(void, 1)); }
F(l_insert) { return coll_put(CL, U32(1), P(void, 2)); }
F(l_remove) { Coll *l = CL; const u32 i = U32(1); if (i >= l->n) return E_INVALIDARG; void *v = l->p[i]; l->n--; memmove(l->p + i, l->p + i + 1, (l->n - i) * 8ull); if (P(void *, 2)) *P(void *, 2) = v; else release(v); return S_OK; }
static const ApiFn v_coll[] = { f_l_qi, f_l_addref, f_l_release, f_l_count, f_l_get, f_l_add, f_l_remove, f_l_insert, f_l_clear };
F(MFCreateCollection) { if (!P(void *, 0)) return E_POINTER; Coll *l = calloc(1, sizeof *l); if (!l) return E_OUTOFMEMORY; l->vt = com_vtable("IMFCollection", v_coll, COUNT(v_coll)); atomic_init(&l->ref, 1); *P(void *, 0) = l; return S_OK; }

// ======== đọc phim: IMFSourceReader ========

typedef struct { bool on, eos, changed; Dec *dec; u32 sub; int rate, ch; bool have; VidFrame vf; const float *pcm; int n; i64 pts, dur; u32 raw; int w, h, orate, och, bits; Conv conv; Scaled scaled; i64 from, frames; bool ended; } Stream; // have: đã giải mã sẵn một mẫu
typedef struct Req { struct Req *next; u32 stream; bool flush; } Req;
typedef struct {
    u64 vt; _Atomic u32 ref; Media *m; Stream *s; void *cb; pthread_mutex_t mu, qmu; pthread_cond_t cv; Req *q, **tail; bool quit; void *dev;
} Reader;
#define RD P(Reader, 0)
static void reader_free(Reader *r) { for (int i = 0; i < r->m->ntrk; i++) { dec_free(r->s[i].dec); conv_free(&r->s[i].conv); free(r->s[i].scaled.mem); } release(r->dev); media_free(r->m); free(r->s); while (r->q) { Req *n = r->q->next; free(r->q); r->q = n; } free(r); }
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
static u32 avcc_annexb(const u8 *d, u32 n, u8 *o) { // SPS và PPS của avcC thành chuỗi có mã đầu. o đủ 2n + 16
    u32 at = 5, k = 0;
    for (int pass = 0; pass < 2 && at < n; pass++) for (int c = d[at++] & (pass ? 255 : 31); c > 0 && at + 2 <= n; c--) { const u32 z = (u32)d[at] << 8 | d[at + 1]; at += 2; if (z > n - at || k + z + 4 > n * 2 + 16) return k; memcpy(o + k, "\0\0\0\1", 4); memcpy(o + k + 4, d + at, z); k += z + 4; at += z; }
    return k;
}
static void nal_annexb(u8 *d, u32 n, u32 len) { for (u32 at = 0; at + 4 <= n;) { const u32 z = (u32)d[at] << 24 | (u32)d[at + 1] << 16 | (u32)d[at + 2] << 8 | d[at + 3]; if (len != 4 || z > n - at - 4) return; memcpy(d + at, "\0\0\0\1", 4); at += 4 + z; } } // Windows đưa H.264 với mã đầu, không phải độ dài
static Attr *make_type(const Track *t, const Stream *s, bool native) {
    Attr *a = type_new(); const u32 sub = native ? native_sub(t) : s->sub; const int W_ = !native && s->w ? s->w : t->w, H_ = !native && s->h ? s->h : t->h;
    if (!a) return NULL;
    putg(a, &MT_MAJOR, sub_guid(t->kind == TRK_VIDEO ? MAJOR_VIDEO : MAJOR_AUDIO)); putg(a, &MT_SUB, sub_guid(sub));
    if (t->kind == TRK_VIDEO) {
        u32 num = (u32)(t->fps * 1000 + .5), den = 1000; if (num && num % 1000 == 0) { num /= 1000; den = 1; } if (num >= 29960 && num <= 29980 && den > 1) { num = 30000; den = 1001; } if (num >= 23970 && num <= 23980 && den > 1) { num = 24000; den = 1001; } if (num >= 59930 && num <= 59950 && den > 1) { num = 60000; den = 1001; }
        put64(a, &MT_FRAME_SIZE, (u64)(u32)W_ << 32 | (u32)H_); if (num) put64(a, &MT_FRAME_RATE, (u64)num << 32 | den); put64(a, &MT_PAR, 1ull << 32 | 1); put32(a, &MT_INTERLACE, 2);
        if (native && sub == SUB_H264 && t->extra_n) { u8 *q = malloc(t->extra_n * 2 + 16); if (q) { put(a, &MT_SEQ, T_BLOB, q, avcc_annexb(t->extra, t->extra_n, q)); free(q); } }
        if (!compressed(sub)) { put32(a, &MT_STRIDE, vid_pitch(sub, (u32)W_)); put32(a, &MT_SAMPLE_SIZE, vid_size(sub, (u32)W_, (u32)H_)); put32(a, &MT_INDEP, 1); put32(a, &MT_FIXED, 1); }
    } else {
        const u32 bits = native ? (u32)t->bits : (u32)s->bits, ch = native ? (u32)t->ch : (u32)s->och, rate = native ? (u32)t->rate : (u32)s->orate;
        put32(a, &MT_CH, ch); put32(a, &MT_RATE, rate);
        if (sub == 0x1610) { u8 q[12 + 64] = { 0 }; const u32 k = MIN(t->extra_n, 64); q[2] = 0x29; if (k) memcpy(q + 12, t->extra, k); put(a, &MT_USER, T_BLOB, q, 12 + k); put32(a, &MT_PAYLOAD, k ? 0 : 1); put32(a, &MT_BITS, 16); } put32(a, &MT_INDEP, 1);
        if (!compressed(sub)) { put32(a, &MT_BITS, bits); put32(a, &MT_ALIGN, ch * bits / 8); put32(a, &MT_AVG, ch * bits / 8 * rate); } else if (t->bitrate) put32(a, &MT_AVG, t->bitrate / 8);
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
    if (!maj || !sub) return E_INVALIDARG;
    if (maj != (t->kind == TRK_VIDEO ? MAJOR_VIDEO : MAJOR_AUDIO)) return E_CODEC;
    if (compressed(sub)) { if (sub != native_sub(t)) return E_MEDIATYPE; pthread_mutex_lock(&r->mu); s->sub = 0; pthread_mutex_unlock(&r->mu); return S_OK; }
    int w = t->w, h = t->h; const int rate = (int)get32(a, &MT_RATE, (u32)t->rate), ch = (int)get32(a, &MT_CH, (u32)t->ch), bits = (int)get32(a, &MT_BITS, sub == 3 ? 32 : 16);
    if (t->kind == TRK_VIDEO) { Item z; if (val(a, &MT_FRAME_SIZE, T_U64, &z) && z.u) { w = (int)(z.u >> 32); h = (int)(u32)z.u; } if (w < 1 || h < 1 || w > 8192 || h > 8192 || sub == 1 || sub == 3) return E_MEDIATYPE; }
    else if ((sub != 1 && sub != 3) || (sub == 3 ? bits != 32 : bits != 8 && bits != 16 && bits != 24 && bits != 32)) return E_MEDIATYPE;
    const char *why = NULL; u32 e = S_OK;
    pthread_mutex_lock(&r->mu);
    if (!s->dec) s->dec = dec_open(r->m, i, &why);
    if (!s->dec) { fprintf(stderr, "vigil: phim: %s\n", why ? why : "không giải mã được"); e = E_CODEC; }
    else if (t->kind == TRK_AUDIO && !conv_set(&s->conv, t->ch, t->rate, ch, rate)) e = E_MEDIATYPE;
    else { s->sub = sub; s->w = w; s->h = h; s->orate = rate; s->och = ch; s->bits = bits; s->from = INT64_MIN; s->ended = false; }
    pthread_mutex_unlock(&r->mu);
    return e;
}
F(r_setpos) {
    Reader *r = RD; static const Guid z; const u8 *v = P(u8, 2);
    if (!v) return E_POINTER;
    if (P(Guid, 1) && !guid_eq(P(Guid, 1), &z)) return MF_E(0x36C5); // MF_E_UNSUPPORTED_TIME_FORMAT
    const u16 vt = *(const u16 *)v; if (vt != 20 && vt != 21) return E_INVALIDARG;
    const i64 at = *(const i64 *)(v + 8);
    pthread_mutex_lock(&r->mu);
    for (int i = 0; i < r->m->ntrk; i++) { Stream *s = &r->s[i]; if (s->dec) dec_seek(s->dec, at); s->raw = track_find(&r->m->trk[i], at, true); s->have = s->eos = s->ended = false; s->from = INT64_MIN; if (s->conv.open) conv_set(&s->conv, s->conv.ci, s->conv.ri, s->conv.co, s->conv.ro); }
    pthread_mutex_unlock(&r->mu);
    return S_OK;
}
static bool stream_fill(Reader *r, int i) { // có sẵn một mẫu trong tay
    Stream *s = &r->s[i]; const Track *t = &r->m->trk[i];
    if (s->have) return true;
    if (s->eos) return false;
    if (!s->sub) { if (s->raw < t->n) { s->pts = t->u[s->raw].pts; s->dur = t->u[s->raw].dur; s->have = true; } }
    else if (t->kind == TRK_VIDEO) { if (dec_video(s->dec, &s->vf, &s->dur)) { s->pts = s->vf.pts; s->have = true; } }
    else while (!s->have && !s->ended) {
        i64 at = 0; const float *p = NULL, *o = NULL; const int k = dec_audio(s->dec, &p, &at); if (k <= 0) s->ended = true;
        if (k > 0 && s->from == INT64_MIN) { s->from = at; s->frames = 0; }
        s->n = conv_run(&s->conv, p, MAX(k, 0), k <= 0, &o); s->pcm = o;
        if (s->n > 0) { if (!s->conv.open) { s->from = at; s->frames = 0; } s->pts = s->from + s->frames * 10000000 / s->orate; s->frames += s->n; s->dur = (i64)s->n * 10000000 / s->orate; s->have = true; }
    }
    if (!s->have) s->eos = true;
    return s->have;
}
static Sample *stream_take(Reader *r, int i) {
    Stream *s = &r->s[i]; const Track *t = &r->m->trk[i]; Buf *b = NULL; Sample *o = sample_new();
    if (!o) return NULL;
    if (!s->sub) { const Unit *u = &t->u[s->raw++]; b = buf_new(u->size, 15); if (b) { const i64 k = r->m->src.read(&r->m->src, u->off, b->data, u->size); b->cur = k > 0 ? (u32)k : 0; if (t->codec == SUB_H264 && t->extra_n > 4) nal_annexb(b->data, b->cur, (t->extra[4] & 3u) + 1); } }
    else if (t->kind == TRK_VIDEO) {
        VidFrame z; const VidFrame *f = vid_scale(&s->vf, s->w, s->h, &s->scaled, &z);
        b = f ? buf_new(vid_size(s->sub, (u32)s->w, (u32)s->h), 15) : NULL;
        if (b) { b->pitch = (int)vid_pitch(s->sub, (u32)s->w); b->cur = b->max; vid_write(f, s->sub, b->data); if (r->dev) buf_device(b, r->dev, s->sub, (u32)s->h); }
    } else {
        const int k = s->n * s->och; b = buf_new((u32)k * (u32)s->bits / 8, 15);
        if (b) { b->cur = b->max; pcm_out(b->data, s->pcm, k, s->bits, s->sub == 3); }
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
F(r_flush) {
    Reader *r = RD;
    u32 stream = U32(1);
    if (stream != 0xFFFFFFFEu && stream_of(r, stream) < 0) return E_STREAMNUMBER;
    return r->cb ? enqueue(r, stream, true) : S_OK;
}
F(r_service) { if (P(u64, 4)) *P(u64, 4) = 0; return E_SERVICE; }
F(r_attr) {
    Reader *r = RD; u8 *v = P(u8, 3); const Guid *g = P(Guid, 2);
    if (!v) return E_POINTER;
    memset(v, 0, 24);
    if (U32(1) == 0xFFFFFFFFu) { if (guid_eq(g, &PD_DURATION)) { *(u16 *)v = T_U64; *(i64 *)(v + 8) = r->m->dur; return S_OK; } if (guid_eq(g, &RD_CHARS)) { *(u16 *)v = T_U32; *(u32 *)(v + 8) = 0x2 | 0x4 | 0x80; return S_OK; } // tua được, dừng được, không dùng mạng
        if (guid_eq(g, &PD_FILE_SIZE)) { *(u16 *)v = T_U64; *(u64 *)(v + 8) = r->m->src.size; return S_OK; }
        if (guid_eq(g, &PD_MIME)) {
            static const struct { const char *kind; const u16 *mime; } k[] = { { "wav", u"audio/wav" }, { "mp3", u"audio/mpeg" }, { "aac", u"audio/vnd.dlna.adts" }, { "mp4", u"video/mp4" }, { "avi", u"video/avi" }, { "asf", u"video/x-ms-asf" } };
            for (int i = 0; i < COUNT(k); i++) if (!strcmp(r->m->kind, k[i].kind)) { const u32 n = ((u32)wlen(k[i].mime) + 1) * 2; void *q = proc_alloc(n, false); if (!q) return E_OUTOFMEMORY; memcpy(q, k[i].mime, n); *(u16 *)v = T_STR; *(void **)(v + 8) = q; return S_OK; }
        }
        return E_ATTR; }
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
    if (opt && val(opt, &RD_D3D, T_UNK, &t)) r->dev = manager_device(t.p);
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
typedef struct Job { struct Job *next; Result *r; void (*fn)(void *); void *who; } Job;
static pthread_mutex_t job_mu = PTHREAD_MUTEX_INITIALIZER; static pthread_cond_t job_cv = PTHREAD_COND_INITIALIZER; static Job *jobs, **job_tail = &jobs; static bool job_run; // một luồng chạy tuần tự: đúng thứ tự cho mọi hàng đợi
static void job_thread(void *p UNUSED) { for (;;) { pthread_mutex_lock(&job_mu); while (!jobs) pthread_cond_wait(&job_cv, &job_mu); Job *j = jobs; jobs = j->next; if (!jobs) job_tail = &jobs; pthread_mutex_unlock(&job_mu); if (j->fn) j->fn(j->who); else { const u64 a = (u64)j->r; com_call(j->r->cb, 4, 1, &a); release(j->r); } free(j); } }
static u32 job_add(Job *j) {
    pthread_mutex_lock(&job_mu); const bool start = !job_run; job_run = true; *job_tail = j; job_tail = &j->next; pthread_cond_signal(&job_cv); pthread_mutex_unlock(&job_mu);
    return start && !thread_start_host(job_thread, NULL) ? E_OUTOFMEMORY : S_OK;
}
static u32 job_put(Result *r) { Job *j = r ? calloc(1, sizeof *j) : NULL; if (!j) { release(r); return E_OUTOFMEMORY; } j->r = r; return job_add(j); } // nhận lượt giữ
u32 mf_post(void (*fn)(void *), void *who) { Job *j = calloc(1, sizeof *j); if (!j) return E_OUTOFMEMORY; j->fn = fn; j->who = who; return job_add(j); }
u32 mf_job(void *result) { return job_put(result); }
void *mf_result(void *obj, void *cb, void *state, u32 status) { Result *r = result_new(obj, cb, state); if (r) r->status = status; return r; }
// việc hẹn giờ và việc chờ handle: một luồng canh chung
typedef struct Later { struct Later *next; u64 key, at, handle; Result *r; } Later;
static pthread_mutex_t late_mu = PTHREAD_MUTEX_INITIALIZER; static pthread_cond_t late_cv = PTHREAD_COND_INITIALIZER; static Later *lates; static bool late_run;
static void late_thread(void *p UNUSED) {
    const u64 wait = api_address("kernel32", "WaitForSingleObject");
    pthread_mutex_lock(&late_mu);
    for (;;) {
        const u64 now = snd_now(); i64 left = 1000000000; Later *due = NULL;
        for (Later **q = &lates; *q && !due;) {
            Later *l = *q; bool hit = !l->handle && l->at <= now;
            if (l->handle) { const u64 a[2] = { l->handle, 0 }; left = MIN(left, 4000000); hit = (u32)guest_call(&self->cpu, wait, 2, a) == 0; } else if (!hit) left = MIN(left, (i64)(l->at - now));
            if (hit) { *q = l->next; due = l; } else q = &l->next;
        }
        if (due) { pthread_mutex_unlock(&late_mu); job_put(due->r); free(due); pthread_mutex_lock(&late_mu); continue; }
        struct timespec ts; clock_gettime(CLOCK_REALTIME, &ts); const i64 ns = ts.tv_nsec + left; ts.tv_sec += ns / 1000000000; ts.tv_nsec = ns % 1000000000;
        if (lates) pthread_cond_timedwait(&late_cv, &late_mu, &ts); else pthread_cond_wait(&late_cv, &late_mu);
    }
}
bool mf_later(u32 ms, u64 handle, void *result, u64 *key) {
    static u64 keys; Later *l = calloc(1, sizeof *l); if (!l || !result) { free(l); release(result); return false; }
    l->at = snd_now() + ms * 1000000ull; l->handle = handle; l->r = result;
    pthread_mutex_lock(&late_mu); l->key = ++keys; if (key) *key = l->key; l->next = lates; lates = l; const bool start = !late_run; late_run = true; pthread_cond_signal(&late_cv); pthread_mutex_unlock(&late_mu);
    return !start || thread_start_host(late_thread, NULL);
}
bool mf_cancel(u64 key) {
    pthread_mutex_lock(&late_mu); Later *l = NULL; for (Later **q = &lates; *q; q = &(*q)->next) if ((*q)->key == key) { l = *q; *q = l->next; break; } pthread_mutex_unlock(&late_mu);
    if (l) release(l->r);
    free(l); return l != NULL;
}
static _Atomic u32 queues;                       // hàng đợi riêng đã cấp: 0x80000001 trở đi
static bool queue_ok(u32 id) { return id <= 7 || id - 0x80000001u < atomic_load(&queues); }
#define E_QUEUE MF_E(0x36FF)
F(MFPutWorkItem) { if (!queue_ok(U32(0))) return E_QUEUE; return P(void, 1) ? job_put(result_new(NULL, P(void, 1), P(void, 2))) : E_POINTER; }
F(MFPutWorkItem2) { if (!queue_ok(U32(0))) return E_QUEUE; return P(void, 2) ? job_put(result_new(NULL, P(void, 2), P(void, 3))) : E_POINTER; }
F(MFPutWorkItemEx) { if (!queue_ok(U32(0))) return E_QUEUE; addref(P(void, 1)); return job_put(P(Result, 1)); }
F(MFInvokeCallback) { addref(P(void, 0)); return job_put(P(Result, 0)); }
F(MFAllocateWorkQueue) { if (!P(u32, 0)) return E_POINTER; *P(u32, 0) = 0x80000001u + atomic_fetch_add(&queues, 1); return S_OK; }
F(MFGetSystemTime) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (u64)t.tv_sec * 10000000 + (u64)t.tv_nsec / 100; }
// ======== sự kiện và nguồn phim: đủ cho game mở tệp qua IMFSourceResolver ========

typedef struct { Attr a; u32 type, status; Guid ext; u8 value[24]; } Event;
static void ev_free(Attr *a) { Event *e = (Event *)a; if (*(u16 *)e->value == T_UNK) release(*(void **)(e->value + 8)); }
F(e_type) { *P(u32, 1) = P(Event, 0)->type; return S_OK; }
F(e_ext) { *P(Guid, 1) = P(Event, 0)->ext; return S_OK; }
F(e_status) { *P(u32, 1) = P(Event, 0)->status; return S_OK; }
F(e_value) { Event *e = P(Event, 0); if (!P(u8, 1)) return E_POINTER; memcpy(P(u8, 1), e->value, 24); if (*(u16 *)e->value == T_UNK) addref(*(void **)(e->value + 8)); return S_OK; }
static const ApiFn v_event[] = { ATTR_FNS, f_e_type, f_e_ext, f_e_status, f_e_value };
static Event *event_new(u32 type, u32 status, const Guid *ext, const u8 *v) { Event *e = calloc(1, sizeof *e); if (!e) return NULL; attr_init(&e->a, 4, "IMFMediaEvent", v_event, COUNT(v_event)); e->a.destroy = ev_free; e->type = type; e->status = status; if (ext) e->ext = *ext; if (v) { memcpy(e->value, v, 24); if (*(const u16 *)v == T_UNK) addref(*(void *const *)(v + 8)); } return e; }
F(MFCreateMediaEvent) { const u64 *a = arg_list(c, 0); if (!a[4]) return E_POINTER; return (*(void **)a[4] = event_new((u32)a[0], (u32)a[2], (const Guid *)a[1], (const u8 *)a[3])) ? S_OK : E_OUTOFMEMORY; }

typedef struct { pthread_mutex_t mu; pthread_cond_t cv; Event *q[256]; u32 head, tail; Result *wait; bool down; } Events; // một người chờ, như Windows
#define E_SHUTDOWN MF_E(0x3E85)
static u32 ev_put(Events *q, Event *e) { // nhận lượt giữ
    if (!e) return E_OUTOFMEMORY;
    pthread_mutex_lock(&q->mu); Result *w = NULL;
    if (q->down) { pthread_mutex_unlock(&q->mu); release(e); return E_SHUTDOWN; }
    if (q->tail - q->head < 256) q->q[q->tail++ & 255] = e; else { pthread_mutex_unlock(&q->mu); release(e); return E_OUTOFMEMORY; }
    w = q->wait; q->wait = NULL; pthread_cond_signal(&q->cv); pthread_mutex_unlock(&q->mu);
    return w ? job_put(w) : S_OK;
}
static u32 ev_send(Events *q, u32 type, u32 status) { return ev_put(q, event_new(type, status, NULL, NULL)); }
static u32 ev_get(Events *q, bool wait, void **o) { if (!o) return E_POINTER; *o = NULL; u32 e = S_OK; pthread_mutex_lock(&q->mu); while (wait && q->head == q->tail && !q->down) pthread_cond_wait(&q->cv, &q->mu); if (q->head != q->tail) *o = q->q[q->head++ & 255]; else e = q->down ? E_SHUTDOWN : MF_E(0x3E80); pthread_mutex_unlock(&q->mu); return e; }
static u32 ev_begin(Events *q, void *self, void *cb, void *state) {
    if (!cb) return E_POINTER;
    Result *r = result_new(self, cb, state); if (!r) return E_OUTOFMEMORY;
    pthread_mutex_lock(&q->mu); u32 e = S_OK; bool now = false;
    if (q->down) e = E_SHUTDOWN; else if (q->wait) e = MF_E(0x36DF); else if (q->head != q->tail) now = true; else q->wait = r;
    pthread_mutex_unlock(&q->mu);
    if (e) release(r); else if (now) e = job_put(r);
    return e;
}
static void ev_down(Events *q) { pthread_mutex_lock(&q->mu); q->down = true; Result *w = q->wait; q->wait = NULL; while (q->head != q->tail) release(q->q[q->head++ & 255]); pthread_cond_broadcast(&q->cv); pthread_mutex_unlock(&q->mu); release(w); }
static void ev_init(Events *q) { pthread_mutex_init(&q->mu, NULL); pthread_cond_init(&q->cv, NULL); }
typedef struct { u64 vt; _Atomic u32 ref; Events ev; } Queue;
#define QU P(Queue, 0)
F(k_qi) { u64 *o = P(u64, 2); if (!o) return E_POINTER; *o = 0; if (!guid_eq(P(Guid, 1), &IID_IUnknown) && !guid_eq(P(Guid, 1), &IID_IMFMediaEventQueue)) return E_NOINTERFACE; atomic_fetch_add(&QU->ref, 1); *o = (u64)QU; return S_OK; }
F(k_addref) { return atomic_fetch_add(&QU->ref, 1) + 1; }
F(k_release) { Queue *q = QU; const u32 n = atomic_fetch_sub(&q->ref, 1) - 1; if (!n) { ev_down(&q->ev); free(q); } return n; }
F(k_get) { return ev_get(&QU->ev, !(U32(1) & 1), P(void *, 2)); }
F(k_begin) { return ev_begin(&QU->ev, QU, P(void, 1), P(void, 2)); }
F(k_end) { return ev_get(&QU->ev, false, P(void *, 2)); }
F(k_put) { addref(P(void, 1)); return ev_put(&QU->ev, P(Event, 1)); }
F(k_var) { return ev_put(&QU->ev, event_new(U32(1), U32(3), P(Guid, 2), P(u8, 4))); }
F(k_unk) { u8 v[24] = { 0 }; *(u16 *)v = T_UNK; *(void **)(v + 8) = P(void, 4); return ev_put(&QU->ev, event_new(U32(1), U32(3), P(Guid, 2), v)); }
F(k_down) { ev_down(&QU->ev); return S_OK; }
static const ApiFn v_queue[] = { f_k_qi, f_k_addref, f_k_release, f_k_get, f_k_begin, f_k_end, f_k_put, f_k_var, f_k_unk, f_k_down };
F(MFCreateEventQueue) { if (!P(void *, 0)) return E_POINTER; Queue *q = calloc(1, sizeof *q); if (!q) return E_OUTOFMEMORY; q->vt = com_vtable("IMFMediaEventQueue", v_queue, COUNT(v_queue)); atomic_init(&q->ref, 1); ev_init(&q->ev); *P(void *, 0) = q; return S_OK; }

// ---- mô tả luồng ----
typedef struct { u64 vt; _Atomic u32 ref; Attr *t, *cur; } Handler;
#define HD P(Handler, 0)
F(h_qi) { u64 *o = P(u64, 2); if (!o) return E_POINTER; *o = 0; if (!guid_eq(P(Guid, 1), &IID_IUnknown) && !guid_eq(P(Guid, 1), &IID_IMFMediaTypeHandler)) return E_NOINTERFACE; atomic_fetch_add(&HD->ref, 1); *o = (u64)HD; return S_OK; }
F(h_addref) { return atomic_fetch_add(&HD->ref, 1) + 1; }
F(h_release) { Handler *h = HD; const u32 n = atomic_fetch_sub(&h->ref, 1) - 1; if (!n) { release(h->t); release(h->cur); free(h); } return n; }
F(h_supported) { Handler *h = HD; Attr *a = P(Attr, 1); if (P(void *, 2)) *P(void *, 2) = NULL; if (!a) return E_POINTER; if (!h->t && !h->cur) return E_NOTSET; if (!h->t) return S_OK; return sub_of(a, &MT_MAJOR) == sub_of(h->t, &MT_MAJOR) && sub_of(a, &MT_SUB) == sub_of(h->t, &MT_SUB) ? S_OK : E_MEDIATYPE; }
F(h_count) { *P(u32, 1) = HD->t || HD->cur; return S_OK; }
F(h_index) { if (U32(1) || !HD->t) return E_NO_MORE_TYPES; addref(HD->t); *P(void *, 2) = HD->t; return S_OK; }
F(h_set) { Handler *h = HD; if (!P(void, 1)) return E_POINTER; addref(P(void, 1)); release(h->cur); h->cur = P(Attr, 1); return S_OK; }
F(h_cur) { Handler *h = HD; void *t = h->cur ? h->cur : h->t; if (!P(void *, 1)) return E_POINTER; if (!t) { *P(void *, 1) = NULL; return E_NOTSET; } addref(t); *P(void *, 1) = t; return S_OK; }
F(h_major) { Item t; Attr *k = HD->t ? HD->t : HD->cur; if (!k) return E_NOTSET; if (!val(k, &MT_MAJOR, T_GUID, &t)) return E_ATTR; *P(Guid, 1) = t.g; return S_OK; }
static const ApiFn v_handler[] = { f_h_qi, f_h_addref, f_h_release, f_h_supported, f_h_count, f_h_index, f_h_set, f_h_cur, f_h_major };
typedef struct { Attr a; u32 id; Handler *h; bool on; } StreamDesc;
static void sd_free(Attr *a) { release(((StreamDesc *)a)->h); }
F(sd_id) { *P(u32, 1) = P(StreamDesc, 0)->id; return S_OK; }
F(sd_handler) { StreamDesc *s = P(StreamDesc, 0); if (!P(void *, 1)) return E_POINTER; addref(s->h); *P(void *, 1) = s->h; return S_OK; }
static const ApiFn v_sd[] = { ATTR_FNS, f_sd_id, f_sd_handler };
static StreamDesc *sd_new(u32 id, Attr *t) { // nhận lượt giữ của t
    StreamDesc *s = calloc(1, sizeof *s); Handler *h = calloc(1, sizeof *h); if (!s || !h || !t) { free(s); free(h); return NULL; }
    h->vt = com_vtable("IMFMediaTypeHandler", v_handler, COUNT(v_handler)); atomic_init(&h->ref, 1); h->t = t;
    attr_init(&s->a, 5, "IMFStreamDescriptor", v_sd, COUNT(v_sd)); s->a.destroy = sd_free; s->id = id; s->h = h; return s;
}
F(MFCreateStreamDescriptor) { void **t = P(void *, 2); if (U32(1) < 1 || !t || !P(void *, 3)) return E_INVALIDARG; addref(t[0]); return (*P(void *, 3) = sd_new(U32(0), t[0])) ? S_OK : E_OUTOFMEMORY; }
typedef struct { Attr a; StreamDesc *s[32]; bool on[32]; u32 n; } PresDesc;
static void pd_free(Attr *a) { PresDesc *p = (PresDesc *)a; for (u32 i = 0; i < p->n; i++) release(p->s[i]); }
F(pd_count) { *P(u32, 1) = P(PresDesc, 0)->n; return S_OK; }
F(pd_get) { PresDesc *p = P(PresDesc, 0); const u32 i = U32(1); if (i >= p->n) return E_INVALIDARG; if (P(u32, 2)) *P(u32, 2) = p->on[i]; addref(p->s[i]); *P(void *, 3) = p->s[i]; return S_OK; }
F(pd_on) { PresDesc *p = P(PresDesc, 0); if (U32(1) >= p->n) return E_INVALIDARG; p->on[U32(1)] = true; return S_OK; }
F(pd_off) { PresDesc *p = P(PresDesc, 0); if (U32(1) >= p->n) return E_INVALIDARG; p->on[U32(1)] = false; return S_OK; }
static PresDesc *pd_new(void);
F(pd_clone) { PresDesc *p = P(PresDesc, 0), *q = pd_new(); if (!P(void *, 1)) return E_POINTER; if (!q) return E_OUTOFMEMORY; copy_all(&p->a, &q->a); q->n = p->n; for (u32 i = 0; i < p->n; i++) { q->s[i] = p->s[i]; addref(p->s[i]); q->on[i] = p->on[i]; } *P(void *, 1) = q; return S_OK; }
static const ApiFn v_pd[] = { ATTR_FNS, f_pd_count, f_pd_get, f_pd_on, f_pd_off, f_pd_clone };
static PresDesc *pd_new(void) { PresDesc *p = calloc(1, sizeof *p); if (p) { attr_init(&p->a, 6, "IMFPresentationDescriptor", v_pd, COUNT(v_pd)); p->a.destroy = pd_free; } return p; }
F(MFCreatePresentationDescriptor) { const u32 n = U32(0); void **s = P(void *, 1); if (!P(void *, 2)) return E_POINTER; if (n > 32) return E_INVALIDARG; PresDesc *p = pd_new(); if (!p) return E_OUTOFMEMORY; for (u32 i = 0; i < n; i++) { addref(s[i]); p->s[p->n++] = s[i]; } *P(void *, 2) = p; return S_OK; }

// ---- nguồn: chỉ mô tả và làm chìa khoá mở tệp; dữ liệu lấy qua SourceReader hoặc MediaSession của ta ----
typedef struct { u64 vt; _Atomic u32 ref; Events ev; Src src; Media *m; bool taken; char *host; void *stream; } Source;
#define SO P(Source, 0)
F(o_qi) { u64 *o = P(u64, 2); const Guid *g = P(Guid, 1); if (!o) return E_POINTER; *o = 0; if (!guid_eq(g, &IID_IUnknown) && !guid_eq(g, &IID_IMFMediaSource) && !guid_eq(g, &IID_IMFMediaEventGenerator) && !guid_eq(g, &IID_VIGIL_SOURCE)) return E_NOINTERFACE; atomic_fetch_add(&SO->ref, 1); *o = (u64)SO; return S_OK; }
F(o_addref) { return atomic_fetch_add(&SO->ref, 1) + 1; }
F(o_release) { Source *s = SO; const u32 n = atomic_fetch_sub(&s->ref, 1) - 1; if (!n) { ev_down(&s->ev); media_free(s->m); free(s->host); release(s->stream); free(s); } return n; }
F(o_get) { return ev_get(&SO->ev, !(U32(1) & 1), P(void *, 2)); }
F(o_begin) { return ev_begin(&SO->ev, SO, P(void, 1), P(void, 2)); }
F(o_end) { return ev_get(&SO->ev, false, P(void *, 2)); }
F(o_put) { return ev_put(&SO->ev, event_new(U32(1), U32(3), P(Guid, 2), P(u8, 4))); }
F(o_chars) { if (SO->ev.down) return E_SHUTDOWN; *P(u32, 1) = 4 | 0x10; return S_OK; } // tua được, tạm dừng được
F(o_pres) {
    Source *s = SO; if (!P(void *, 1)) return E_POINTER; if (s->ev.down) return E_SHUTDOWN;
    PresDesc *p = pd_new(); if (!p) return E_OUTOFMEMORY;
    static const Stream z; bool v = false, a = false;
    for (int i = 0; i < s->m->ntrk && p->n < 32; i++) { const Track *t = &s->m->trk[i]; if (!t->kind) continue; StreamDesc *d = sd_new((u32)i + 1, make_type(t, &z, true)); if (!d) break; bool *b = t->kind == TRK_VIDEO ? &v : &a; p->on[p->n] = !*b; *b = true; p->s[p->n++] = d; }
    put64(&p->a, &PD_DURATION, (u64)s->m->dur); *P(void *, 1) = p;
    return S_OK;
}
F(o_start) { return ev_send(&SO->ev, 201, 0); }   // MESourceStarted. Luồng con không phát mẫu: ai cần mẫu thì đi qua SourceReader
F(o_stop) { return ev_send(&SO->ev, 203, 0); }
F(o_pause) { return ev_send(&SO->ev, 205, 0); }
F(o_down) { ev_down(&SO->ev); return S_OK; }
static const ApiFn v_source[] = { f_o_qi, f_o_addref, f_o_release, f_o_get, f_o_begin, f_o_end, f_o_put, f_o_chars, f_o_pres, f_o_start, f_o_stop, f_o_pause, f_o_down };
static u32 source_new(const char *host, void *stream, void **out) {
    Src s; const char *why = NULL; u32 e = S_OK;
    if (host ? !src_file(&s, host) : (e = src_bytes(&s, stream)) != 0) return e ? e : 0x80070002u;
    Media *m = media_open(&s, &why); if (!m) { fprintf(stderr, "vigil: phim: %s\n", why ? why : "không mở được"); return E_BYTESTREAM; }
    Source *o = calloc(1, sizeof *o); if (!o) { media_free(m); return E_OUTOFMEMORY; }
    o->vt = com_vtable("IMFMediaSource", v_source, COUNT(v_source)); atomic_init(&o->ref, 1); ev_init(&o->ev); o->m = m; o->host = host ? strdup(host) : NULL; o->stream = stream; addref(stream);
    *out = o; return S_OK;
}
static Source *source_of(void *u) { void *s = NULL; const u64 a[2] = { (u64)&IID_VIGIL_SOURCE, (u64)&s }; return u && !com_call(u, 0, 2, a) ? s : NULL; } // đã thêm lượt giữ
static u32 source_open(Source *s, Src *o) { return s->host ? src_file(o, s->host) ? S_OK : 0x80070002u : src_bytes(o, s->stream); } // mỗi người đọc một bản riêng
F(MFCreateSourceReaderFromMediaSource) { Source *s = source_of(P(void, 0)); Src x; if (!P(void *, 2)) return E_POINTER; *P(void *, 2) = NULL; if (!s) return E_NOTIMPL; u32 e = source_open(s, &x); if (!e) e = reader_new(&x, P(Attr, 1), P(void *, 2)); release(s); return e; }

typedef struct { u64 vt; _Atomic u32 ref; } Resolver;
#define RV P(Resolver, 0)
F(v_qi) { u64 *o = P(u64, 2); if (!o) return E_POINTER; *o = 0; if (!guid_eq(P(Guid, 1), &IID_IUnknown) && !guid_eq(P(Guid, 1), &IID_IMFSourceResolver)) return E_NOINTERFACE; atomic_fetch_add(&RV->ref, 1); *o = (u64)RV; return S_OK; }
F(v_addref) { return atomic_fetch_add(&RV->ref, 1) + 1; }
F(v_release) { Resolver *v = RV; const u32 n = atomic_fetch_sub(&v->ref, 1) - 1; if (!n) free(v); return n; }
static u32 resolve(const u16 *url, void *stream, u32 flags, void **out) { char h[4096]; *out = NULL; if (!stream && (!url || !url_host(url, h, sizeof h))) return 0x80070002u; if (flags & 2) { Src s; if (!src_file(&s, h)) return 0x80070002u; return bytes_new(s.fd, NULL, out); } return source_new(stream ? NULL : h, stream, out); } // cờ 2: chỉ cần luồng byte
F(v_url) { const u64 *a = arg_list(c, 0); if (!a[4] || !a[5]) return E_POINTER; *(u32 *)a[4] = (u32)a[2] & 2 ? 1 : 0; return resolve((const u16 *)a[1], NULL, (u32)a[2], (void **)a[5]); }
F(v_bytes_) { const u64 *a = arg_list(c, 0); if (!a[1] || !a[5] || !a[6]) return E_POINTER; *(u32 *)a[5] = 0; return resolve(NULL, (void *)a[1], 0, (void **)a[6]); }
static u32 resolve_later(const u16 *url, void *stream, u32 flags, void *cb, void *state) { void *o = NULL; const u32 e = resolve(url, stream, flags, &o); Result *r = result_new(o, cb, state); release(o); if (!r) return E_OUTOFMEMORY; r->status = e; return job_put(r); }
F(v_burl) { const u64 *a = arg_list(c, 0); if (a[4]) *(u64 *)a[4] = 0; return resolve_later((const u16 *)a[1], NULL, (u32)a[2], (void *)a[5], (void *)a[6]); }
F(v_bbytes) { const u64 *a = arg_list(c, 0); if (a[5]) *(u64 *)a[5] = 0; return resolve_later(NULL, (void *)a[1], 0, (void *)a[6], (void *)a[7]); }
F(v_end) { Result *r = P(Result, 1); if (!r || !P(u32, 2) || !P(void *, 3)) return E_POINTER; *P(u32, 2) = 0; *P(void *, 3) = NULL; if (r->status) return r->status; addref(r->obj); *P(void *, 3) = r->obj; return S_OK; }
static const ApiFn v_resolver[] = { f_v_qi, f_v_addref, f_v_release, f_v_url, f_v_bytes_, f_v_burl, f_v_end, f_v_bbytes, f_v_end, f_ok };
F(MFCreateSourceResolver) { if (!P(void *, 0)) return E_POINTER; Resolver *v = calloc(1, sizeof *v); if (!v) return E_OUTOFMEMORY; v->vt = com_vtable("IMFSourceResolver", v_resolver, COUNT(v_resolver)); atomic_init(&v->ref, 1); *P(void *, 0) = v; return S_OK; }

// ======== cửa cho các tệp cùng nhóm (nt_mf.h) ========

void *mf_attrs(void) { Attr *a = calloc(1, sizeof *a); if (a) attr_init(a, 0, "IMFAttributes", v_attr, COUNT(v_attr)); return a; }
void *mf_type(void) { return type_new(); }
_Static_assert(sizeof(Attr) <= MF_ATTR_SIZE, "MF_ATTR_SIZE");
void mf_attr_embed(void *at, const char *name, ApiFn *fn, int n, void (*destroy)(void *)) { for (int i = 1; i < 33; i++) fn[i] = v_attr[i]; attr_init(at, 0, name, fn, n); ((Attr *)at)->destroy = (void (*)(Attr *))destroy; }
void mf_attr_copy(void *from, void *to) { copy_all(from, to); }
void *mf_sample(void) { return sample_new(); }
void *mf_queue(void) { void *q = NULL; Queue *k = calloc(1, sizeof *k); if (k) { k->vt = com_vtable("IMFMediaEventQueue", v_queue, COUNT(v_queue)); atomic_init(&k->ref, 1); ev_init(&k->ev); q = k; } return q; }
void *mf_event(u32 type, u32 status, const u8 *v) { return event_new(type, status, NULL, v); }
u32 mf_event_put(void *queue, void *event) { return ev_put(&((Queue *)queue)->ev, event); }
void *mf_buffer(u32 max, u32 align, int pitch, u32 rows, u32 sub, void *dev) { Buf *b = buf_new(max, MAX(align, 15)); if (!b) return NULL; b->pitch = pitch; b->rows = (int)rows; b->sub = sub; if (dev) buf_device(b, dev, sub, rows); return b; }
void *mf_device(void *manager) { return manager_device(manager); }
void *mf_handler(void *t) { Handler *h = calloc(1, sizeof *h); if (!h) return NULL; h->vt = com_vtable("IMFMediaTypeHandler", v_handler, COUNT(v_handler)); atomic_init(&h->ref, 1); h->t = t; addref(t); return h; }
void *mf_activate(void) { Activate *q = calloc(1, sizeof *q); if (!q) return NULL; attr_init(&q->a, 3, "IMFActivate", v_act, COUNT(v_act)); q->a.destroy = act_free; q->kind = -1; return q; }
u32 mf_src_bytes(Src *s, void *y) { return src_bytes(s, y); }
u32 mf_src_of(void *source, Src *s) { Source *o = source_of(source); if (!o) return E_NOTIMPL; const u32 e = source_open(o, s); release(o); return e; }
u32 mf_pitch(u32 sub, u32 w) { return vid_pitch(sub, w); }
u32 mf_size(u32 sub, u32 w, u32 h) { return vid_size(sub, w, h); }
bool mf_raw(u32 sub) { return !compressed(sub); }
const char *mf_mft(int i, Guid *clsid, Guid *cat, u32 *major, const u32 **in, const u32 **out, const u16 **name) { if (i < 0 || i >= K_KINDS) return NULL; *clsid = mfts[i].clsid; *cat = mfts[i].cat; *major = mfts[i].major; *in = mfts[i].sin; *out = mfts[i].sout; *name = mfts[i].name; return "mft"; }

void vigil_com_started(void); // nt_com.c
F(MFStartup) { const u32 v = U32(0); vigil_com_started(); return (v & 0xffff) == 0x70 && v >> 16 <= 2 ? S_OK : MF_E(0x36E3); } // MF_VERSION của Vista là 1.0x70, từ Windows 7 là 2.0x70
__attribute__((constructor)) static void mf_classes(void) { static const ComCreate make[K_KINDS] = { make_K_H264, make_K_AAC, make_K_MP3, make_K_RESAMPLE, make_K_VIDEO, make_K_COLOR }; for (int i = 0; i < K_KINDS; i++) com_register(&mfts[i].clsid, make[i]); }

// Direct DLL activation shares the registered MFT's IClassFactory. Restrict
// this path to the CLSID implemented by the requested in-process server.
static u64 video_class_object(Cpu *c, int kind) {
    u64 *out = P(u64, 2);
    if (!out) return E_POINTER;
    *out = 0;
    if (!arg(c, 0) || !arg(c, 1)) return E_POINTER;
    if (!guid_eq(P(Guid, 0), &mfts[kind].clsid)) return 0x80040111u; // CLASS_E_CLASSNOTAVAILABLE
    const u64 args[] = { arg(c, 0), 1, 0, arg(c, 1), (u64)out };
    return guest_call(c, api_address("ole32", "CoGetClassObject"), 5, args);
}
F(h264_factory) { return video_class_object(c, K_H264); }
F(vproc_factory) { return video_class_object(c, K_VIDEO); }
// Built-in transforms and factories share process-lifetime vtables.
F(video_keep_loaded) { return S_FALSE; }
#define E1(dll, n) { dll, #n, f_##n, NULL }
#define NI(dll, n) { dll, n, f_notimpl, NULL }
#define PLAT(n) E1("mfplat", n)
const Api api_mf[] = {
    { "msmpeg2vdec", "DllGetClassObject", f_h264_factory, NULL },
    { "msmpeg2vdec", "DllCanUnloadNow", f_video_keep_loaded, NULL },
    { "msvproc", "DllGetClassObject", f_vproc_factory, NULL },
    { "msvproc", "DllCanUnloadNow", f_video_keep_loaded, NULL },
    PLAT(MFStartup), { "mfplat", "MFShutdown", f_ok, NULL }, { "mfplat", "MFLockPlatform", f_ok, NULL }, { "mfplat", "MFUnlockPlatform", f_ok, NULL }, { "mfplat", "MFUnlockWorkQueue", f_ok, NULL }, { "mfplat", "MFLockWorkQueue", f_ok, NULL },
    PLAT(MFCreateAttributes), PLAT(MFCreateMediaType), PLAT(MFCreateSample), PLAT(MFCreateMemoryBuffer), PLAT(MFCreateMediaBufferWrapper), PLAT(MFCreateAlignedMemoryBuffer), PLAT(MFCreateFile), PLAT(MFCreateMFByteStreamOnStream), PLAT(MFCreateAsyncResult),
    PLAT(MFPutWorkItem), PLAT(MFPutWorkItem2), PLAT(MFPutWorkItemEx), PLAT(MFInvokeCallback), PLAT(MFAllocateWorkQueue), PLAT(MFGetSystemTime), PLAT(MFTEnumEx), PLAT(MFTEnum),
    PLAT(MFCreateSourceResolver), E1("mf", MFCreateSourceResolver), PLAT(MFCreateDXGIDeviceManager), PLAT(MFCreateEventQueue), PLAT(MFCreateMediaEvent), PLAT(MFCreate2DMediaBuffer), PLAT(MFCreateCollection), PLAT(MFCreateStreamDescriptor), PLAT(MFCreatePresentationDescriptor),
    PLAT(MFCalculateImageSize), PLAT(MFGetStrideForBitmapInfoHeader), PLAT(MFCopyImage), PLAT(MFFrameRateToAverageTimePerFrame), PLAT(MFAverageTimePerFrameToFrameRate), PLAT(MFCreateWaveFormatExFromMFMediaType), PLAT(MFInitMediaTypeFromWaveFormatEx), { "mfplat", "MFTRegisterLocal", f_ok, NULL }, { "mfplat", "MFTRegisterLocalByCLSID", f_ok, NULL }, { "mfplat", "MFTUnregisterLocal", f_ok, NULL }, { "mfplat", "MFTUnregisterLocalByCLSID", f_ok, NULL },
    E1("mfreadwrite", MFCreateSourceReaderFromURL), E1("mfreadwrite", MFCreateSourceReaderFromByteStream), E1("mfreadwrite", MFCreateSourceReaderFromMediaSource), NI("mfreadwrite", "MFCreateSinkWriterFromURL"),
    { "mf", "MFStartup", f_MFStartup, NULL }, { "mf", "MFShutdown", f_ok, NULL },
    { 0 } };
