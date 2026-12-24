// Hàm lẻ của mfplat, mf, mfreadwrite, quartz: đổi qua lại giữa IMFMediaType và các struct cũ, việc hẹn giờ, đệm bọc ảnh Direct3D, bộ cấp mẫu, đóng gói thuộc tính.
// Đối tượng chính (kiểu, mẫu, bộ giải mã, SourceReader) ở nt_mf.c; ở đây chỉ gọi chúng qua COM.
#define _GNU_SOURCE
#include "nt_mf.h"
#include "bo_nho.h"
#include "snd.h"
#include <math.h>
#include <pthread.h>
#include <time.h>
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
#define E_FAIL 0x80004005u
#define E_ACCESS 0x80070005u
#define E_OUTOFMEMORY 0x8007000Eu
#define E_INVALIDARG 0x80070057u
#define MF_E(n) (0xC00D0000u | (n))
#define E_MEDIATYPE MF_E(0x36B4)
#define E_SMALL MF_E(0x36B1)
#define GUID(n, ...) static const Guid n = { __VA_ARGS__ }
#define KS(k) { k, 0, 0x10, { 0x80, 0, 0, 0xaa, 0, 0x38, 0x9b, 0x71 } }
GUID(IID_IUnknown, 0, 0, 0, { 0xc0, 0, 0, 0, 0, 0, 0, 0x46 }); GUID(NONE, 0, 0, 0, { 0 });
GUID(MT_MAJOR, 0x48eba18e, 0xf8c9, 0x4687, { 0xbf, 0x11, 0x0a, 0x74, 0xc9, 0xf9, 0x6a, 0x8f });
GUID(MT_SUB, 0xf7e34c9a, 0x42e8, 0x4714, { 0xb7, 0x4b, 0xcb, 0x29, 0xd7, 0x2c, 0x35, 0xe5 });
GUID(MT_INDEP, 0xc9173739, 0x5e56, 0x461c, { 0xb7, 0x13, 0x46, 0xfb, 0x99, 0x5c, 0xb9, 0x5f });
GUID(MT_FIXED, 0xb8ebefaf, 0xb718, 0x4e04, { 0xb0, 0xa9, 0x11, 0x67, 0x75, 0xe3, 0x32, 0x1b });
GUID(MT_SAMPLE, 0xdad3ab78, 0x1990, 0x408b, { 0xbc, 0xe2, 0xeb, 0xa6, 0x73, 0xda, 0xcc, 0x10 });
GUID(MT_SIZE, 0x1652c33d, 0xd6b2, 0x4012, { 0xb8, 0x34, 0x72, 0x03, 0x08, 0x49, 0xa3, 0x7d });
GUID(MT_FPS, 0xc459a2e8, 0x3d2c, 0x4e44, { 0xb1, 0x32, 0xfe, 0xe5, 0x15, 0x6c, 0x7b, 0xb0 });
GUID(MT_PAR, 0xc6376a1e, 0x8d0a, 0x4027, { 0xbe, 0x45, 0x6d, 0x9a, 0x0a, 0xd3, 0x9b, 0xb6 });
GUID(MT_INTERLACE, 0xe2724bb8, 0xe676, 0x4806, { 0xb4, 0xb2, 0xa8, 0xd6, 0xef, 0xb4, 0x4c, 0xcd });
GUID(MT_STRIDE, 0x644b4e48, 0x1e02, 0x4516, { 0xb0, 0xeb, 0xc0, 0x1c, 0xa9, 0xd4, 0x9a, 0xc6 });
GUID(MT_MATRIX, 0x3e23d450, 0x2c75, 0x4d25, { 0xa0, 0x0e, 0xb9, 0x16, 0x70, 0xd1, 0x23, 0x27 });
GUID(MT_RANGE, 0xc21b8ee5, 0xb956, 0x4071, { 0x8d, 0xaf, 0x32, 0x5e, 0xdf, 0x5c, 0xab, 0x11 });
GUID(MT_TRANSFER, 0x5fb0fce9, 0xbe5c, 0x4935, { 0xa8, 0x11, 0xec, 0x83, 0x8f, 0x8e, 0xed, 0x93 });
GUID(MT_PRIM, 0xdbfbe4d7, 0x0740, 0x4ee0, { 0x81, 0x92, 0x85, 0x0a, 0xb0, 0xe2, 0x19, 0x35 });
GUID(MT_CHROMA, 0x65df2370, 0xc773, 0x4c33, { 0xaa, 0x64, 0x84, 0x3e, 0x06, 0x8e, 0xfb, 0x0c });
GUID(MT_LIGHT, 0x53a0529c, 0x890b, 0x4216, { 0x8b, 0xf9, 0x59, 0x93, 0x67, 0xad, 0x6d, 0x20 });
GUID(MT_GEO, 0x66758743, 0x7e5f, 0x400d, { 0x98, 0x0a, 0xaa, 0x85, 0x96, 0xc8, 0x56, 0x96 });
GUID(MT_MINAP, 0xd7388766, 0x18fe, 0x48c6, { 0xa1, 0x77, 0xee, 0x89, 0x48, 0x67, 0xc8, 0xc4 });
GUID(MT_PANSCAN, 0x79614dde, 0x9187, 0x48fb, { 0xb8, 0xc7, 0x4d, 0x52, 0x68, 0x9d, 0xe6, 0x49 });
GUID(MT_BITRATE, 0x20332624, 0xfb0d, 0x4d9e, { 0xbd, 0x0d, 0xcb, 0xf6, 0x78, 0x6c, 0x10, 0x2e });
GUID(MT_BITERR, 0x799cabd6, 0x3508, 0x4db4, { 0xa3, 0xc7, 0x56, 0x9c, 0xd5, 0x33, 0xde, 0xb1 });
GUID(MT_KEYS, 0xc16eb52b, 0x73a1, 0x476f, { 0x8d, 0x62, 0x83, 0x9d, 0x6a, 0x02, 0x06, 0x52 });
GUID(MT_SEQ, 0x3c036de7, 0x3ad0, 0x4c9e, { 0x92, 0x16, 0xee, 0x6d, 0x6a, 0xc2, 0x1c, 0xb3 });
GUID(MT_STARTCODE, 0x91f67885, 0x4333, 0x4280, { 0x97, 0xcd, 0xbd, 0x5a, 0x6c, 0x03, 0xa0, 0x6e });
GUID(MT_PROFILE, 0xad76a80b, 0x2d5c, 0x4e0b, { 0xb3, 0x75, 0x64, 0xe5, 0x20, 0x13, 0x70, 0x36 });
GUID(MT_LEVEL, 0x96f66574, 0x11c5, 0x4015, { 0x86, 0x66, 0xbf, 0xf5, 0x16, 0x43, 0x6d, 0xa7 });
GUID(MT_MPEGFLAGS, 0x31e3991d, 0xf701, 0x4b2f, { 0xb4, 0x26, 0x8a, 0xe3, 0xbd, 0xa9, 0xe0, 0x4b });
GUID(MT_AMFMT, 0x73d1072d, 0x1870, 0x4174, { 0xa0, 0x63, 0x29, 0xff, 0x4f, 0xf6, 0xc1, 0x1e });
GUID(MT_USER, 0xb6bc765f, 0x4c3b, 0x40a4, { 0xbd, 0x51, 0x25, 0x35, 0xb6, 0x6f, 0xe0, 0x9d });
GUID(MT_WRAPPED, 0x4d3f7b23, 0xd02f, 0x4e6c, { 0x9b, 0xee, 0xe4, 0xbf, 0x2c, 0x6c, 0x69, 0x5d });
GUID(MT_RATE, 0x5faeeae7, 0x0290, 0x4c31, { 0x9e, 0x8a, 0xc5, 0x34, 0xf6, 0x8d, 0x9d, 0xba });
GUID(MT_ALIGN, 0x322de230, 0x9eeb, 0x43bd, { 0xab, 0x7a, 0xff, 0x41, 0x22, 0x51, 0x54, 0x1d });
GUID(MAJOR_VIDEO, 0x73646976, 0, 0x10, { 0x80, 0, 0, 0xaa, 0, 0x38, 0x9b, 0x71 }); GUID(MAJOR_AUDIO, 0x73647561, 0, 0x10, { 0x80, 0, 0, 0xaa, 0, 0x38, 0x9b, 0x71 });
GUID(FMT_VIH, 0x05589f80, 0xc356, 0x11ce, { 0xbf, 0x01, 0x00, 0xaa, 0x00, 0x55, 0x59, 0x5a }); GUID(FMT_WAVE, 0x05589f81, 0xc356, 0x11ce, { 0xbf, 0x01, 0x00, 0xaa, 0x00, 0x55, 0x59, 0x5a });
GUID(FMT_MPEG1, 0x05589f82, 0xc356, 0x11ce, { 0xbf, 0x01, 0x00, 0xaa, 0x00, 0x55, 0x59, 0x5a });
GUID(FMT_VIH2, 0xf72a76a0, 0xeb0a, 0x11d0, { 0xac, 0xe4, 0x00, 0x00, 0xc0, 0xcc, 0x16, 0xba }); GUID(FMT_MPEG2, 0xe06d80e3, 0xdb46, 0x11cf, { 0xb4, 0xd1, 0x00, 0x80, 0x5f, 0x6c, 0xbb, 0xea });
GUID(FMT_MF, 0xaed4ab2d, 0x7326, 0x43cb, { 0x94, 0x64, 0xc8, 0x79, 0xca, 0xb9, 0xc4, 0x3d }); GUID(REP_AM, 0xe2e42ad2, 0x132c, 0x491e, { 0xa2, 0x68, 0x3c, 0x7c, 0x2d, 0xca, 0x18, 0x1f });
GUID(IID_MediaBuffer, 0x045fa593, 0x8799, 0x42b8, { 0xbc, 0x8d, 0x89, 0x68, 0xc6, 0x45, 0x35, 0x07 });
GUID(IID_2D, 0x7dc9d5f9, 0x9ed9, 0x44ec, { 0x9b, 0xbf, 0x06, 0x00, 0xbb, 0x58, 0x9f, 0xbb }); GUID(IID_2D2, 0x33ae5ea6, 0x4316, 0x436f, { 0x8d, 0xdd, 0xd7, 0x3d, 0x22, 0xf8, 0x29, 0xec });
GUID(IID_DXGIBuffer, 0xe7174cfa, 0x1c9e, 0x48b1, { 0x88, 0x66, 0x62, 0x62, 0x26, 0xbf, 0xc2, 0x58 });
GUID(IID_GetService, 0xfa993888, 0x4383, 0x415a, { 0xa9, 0x30, 0xdd, 0x47, 0x2a, 0x8c, 0xf6, 0xf7 }); GUID(SV_BUFFER, 0xa562248c, 0x9ac6, 0x4ffc, { 0x9f, 0xba, 0x3a, 0xf8, 0xf8, 0xad, 0x1a, 0x4d });
GUID(IID_Texture2D, 0x6f15aaf2, 0xd208, 0x4e89, { 0x9a, 0xb4, 0x48, 0x95, 0x35, 0xd3, 0x4f, 0x9c }); GUID(IID_Surface9, 0x0cfbaf3a, 0x9ff6, 0x429a, { 0x99, 0xb3, 0xa2, 0x79, 0x6a, 0xf8, 0xb8, 0x9b });
GUID(IID_Alloc, 0x86cbc910, 0xe533, 0x4751, { 0x8e, 0x3b, 0xf1, 0x9b, 0x5b, 0x80, 0x6a, 0x03 }); GUID(IID_AllocEx, 0x545b3a48, 0x3283, 0x4f62, { 0x86, 0x6f, 0xa6, 0x2d, 0x8f, 0x59, 0x8f, 0x9f });
GUID(SA_BIND, 0xeacf97ad, 0x065c, 0x4408, { 0xbe, 0xe3, 0xfd, 0xcb, 0xfd, 0x12, 0x8b, 0xe2 }); GUID(SA_USAGE, 0xe85fe442, 0x2ca3, 0x486e, { 0xa9, 0xc7, 0x10, 0x9d, 0xda, 0x60, 0x98, 0x80 });
GUID(IID_Plugin, 0x5c6c44bf, 0x1db6, 0x435b, { 0x92, 0x49, 0xe8, 0xcd, 0x10, 0xfd, 0xec, 0x96 }); GUID(IID_Quality, 0x8d009d86, 0x5b9f, 0x4115, { 0xb1, 0xfc, 0x9f, 0x80, 0xd5, 0x2a, 0xb8, 0xab });
GUID(IID_DmoBuffer, 0x59eff8b9, 0x938c, 0x4a26, { 0x82, 0xf2, 0x95, 0xcb, 0x84, 0xcd, 0xc8, 0x37 });

F(ok) { return S_OK; }
F(notimpl) { return E_NOTIMPL; }
static u64 call(Cpu *c, const char *dll, const char *name, int n, const u64 *a) { const u64 f = api_address(dll, name); return f ? guest_call(c, f, n, a) : E_NOTIMPL; }
#define CALL(dll, name, ...) call(c, dll, name, (int)(sizeof((u64[]){ __VA_ARGS__ }) / 8), (u64[]){ __VA_ARGS__ })
static Guid sub_guid(u32 k) { return (Guid)KS(k); }
static bool ks_base(const Guid *g) { const Guid b = KS(g->a); return guid_eq(g, &b); }
typedef struct { u64 vt; _Atomic u32 ref; } Obj1;
static u32 qi1(Cpu *c, const Guid *a, const Guid *b) { u64 *o = P(u64, 2); const Guid *g = P(Guid, 1); if (!o) return E_POINTER; *o = 0; if (!guid_eq(g, &IID_IUnknown) && !(a && guid_eq(g, a)) && !(b && guid_eq(g, b))) return E_NOINTERFACE; atomic_fetch_add(&P(Obj1, 0)->ref, 1); *o = arg(c, 0); return S_OK; }
F(o_addref) { return atomic_fetch_add(&P(Obj1, 0)->ref, 1) + 1; }
F(o_free) { const u32 n = atomic_fetch_sub(&P(Obj1, 0)->ref, 1) - 1; if (!n) free(P(void, 0)); return n; }
static void *obj1(size_t n, const char *name, const ApiFn *fn, int k) { Obj1 *o = calloc(1, n); if (o) { o->vt = com_vtable(name, fn, k); atomic_init(&o->ref, 1); } return o; }

// ======== IMFMediaType và các struct đời trước ========

typedef struct { u32 size, pad; u32 w, h, par[2], chroma, interlace, transfer, prim, matrix, light, fps[2], range, geo[4], minap[4], pan[4], pad2; u64 flags; Guid sub; i64 bitrate, biterr; u32 keys, pad3; u32 fourcc, npal, pal[2]; } VidFmt; // MFVIDEOFORMAT, 176 byte
_Static_assert(sizeof(VidFmt) == 176, "MFVIDEOFORMAT");
typedef struct { Guid major, sub; u32 fixed, temporal, sample; Guid format; u32 pad; u64 unk; u32 n, pad2; u8 *p; } AmType; // AM_MEDIA_TYPE x64
_Static_assert(sizeof(AmType) == 88, "AM_MEDIA_TYPE");
#pragma pack(push, 4)
typedef struct { i32 src[4], dst[4]; u32 rate, err; i64 frame; } VihHead;       // phần đầu chung của VIDEOINFOHEADER và VIDEOINFOHEADER2
typedef struct { u32 size; i32 w, h; u16 planes, bits; u32 comp, image; i32 xp, yp; u32 used, important; } Bmih;
#pragma pack(pop)
u32 mf_wave_of(void *type, void **wfx, u32 *n) { const u64 f = api_address("mfplat", "MFCreateWaveFormatExFromMFMediaType"), a[4] = { (u64)type, (u64)wfx, (u64)n, 0 }; return (u32)guest_call(&self->cpu, f, 4, a); }
static u8 *blob_of(void *t, const Guid *k, u32 *n) { u8 *p = NULL; const u64 a[3] = { (u64)k, (u64)&p, (u64)n }; *n = 0; return com_call(t, 16, 3, a) ? NULL : p; } // proc_free sau khi dùng
u32 mf_vidfmt_of(void *t, void **out, u32 *n) {
    Guid g; u64 v; *out = NULL;
    if (!o_getg(t, &MT_MAJOR, &g) || !guid_eq(&g, &MAJOR_VIDEO)) return E_MEDIATYPE;
    u32 k = 0; u8 *seq = blob_of(t, &MT_SEQ, &k); VidFmt *f = proc_alloc(sizeof *f + k, true); if (!f) { proc_free(seq); return E_OUTOFMEMORY; }
    f->size = (u32)sizeof *f + k; if (o_get64(t, &MT_SIZE, &v)) { f->w = (u32)(v >> 32); f->h = (u32)v; } f->par[0] = f->par[1] = 1; if (o_get64(t, &MT_PAR, &v)) { f->par[0] = (u32)(v >> 32); f->par[1] = (u32)v; } if (o_get64(t, &MT_FPS, &v)) { f->fps[0] = (u32)(v >> 32); f->fps[1] = (u32)v; }
    f->chroma = o_get32(t, &MT_CHROMA, 0); f->interlace = o_get32(t, &MT_INTERLACE, 0); f->transfer = o_get32(t, &MT_TRANSFER, 0); f->prim = o_get32(t, &MT_PRIM, 0); f->matrix = o_get32(t, &MT_MATRIX, 0); f->light = o_get32(t, &MT_LIGHT, 0); f->range = o_get32(t, &MT_RANGE, 0);
    const Guid *const ap[3] = { &MT_GEO, &MT_MINAP, &MT_PANSCAN }; u32 *const to[3] = { f->geo, f->minap, f->pan };
    for (int i = 0; i < 3; i++) { u32 z = 0; const u64 a[4] = { (u64)ap[i], (u64)to[i], 16, (u64)&z }; if (com_call(t, 15, 4, a) || z != 16) { to[i][2] = f->w; to[i][3] = f->h; } }
    o_getg(t, &MT_SUB, &f->sub); f->bitrate = o_get32(t, &MT_BITRATE, 0); f->biterr = o_get32(t, &MT_BITERR, 0); f->keys = o_get32(t, &MT_KEYS, 0); f->fourcc = ks_base(&f->sub) || f->sub.a ? f->sub.a : 0;
    const i32 st = (i32)o_get32(t, &MT_STRIDE, 0); if (st < 0) f->flags |= 0x100000000ull; // MFVideoFlag_BottomUpLinearRep
    if (k) memcpy(f + 1, seq, k);
    proc_free(seq); *out = f; *n = f->size; return S_OK;
}
static void set_ratio(void *t, const Guid *k, u32 a, u32 b) { if (a && b) o_set64(t, k, (u64)a << 32 | b); }
static void set_video(void *t, const Guid *sub, u32 w, u32 h) { o_setg(t, &MT_MAJOR, &MAJOR_VIDEO); o_setg(t, &MT_SUB, sub); if (w && h) o_set64(t, &MT_SIZE, (u64)w << 32 | h); }
static void set_raw(void *t, u32 sub, u32 w, u32 h, bool up) { if (!mf_raw(sub) || !w || !h || w > 16384 || h > 16384) return; const u32 p = mf_pitch(sub, w); o_set32(t, &MT_STRIDE, up ? (u32)-(i32)p : p); o_set32(t, &MT_SAMPLE, mf_size(sub, w, h)); o_set32(t, &MT_FIXED, 1); o_set32(t, &MT_INDEP, 1); }
F(MFInitMediaTypeFromMFVideoFormat) { // (kiểu, MFVIDEOFORMAT *, cỡ)
    void *t = P(void, 0); const VidFmt *f = P(VidFmt, 1); if (!t || !f) return E_POINTER; if (U32(2) < sizeof *f - 8 || f->size > U32(2)) return E_INVALIDARG;
    com_call(t, 20, 0, NULL); set_video(t, &f->sub, f->w, f->h); set_ratio(t, &MT_PAR, f->par[0], f->par[1]); set_ratio(t, &MT_FPS, f->fps[0], f->fps[1]);
    const struct { const Guid *k; u32 v; } e[] = { { &MT_CHROMA, f->chroma }, { &MT_INTERLACE, f->interlace }, { &MT_TRANSFER, f->transfer }, { &MT_PRIM, f->prim }, { &MT_MATRIX, f->matrix }, { &MT_LIGHT, f->light }, { &MT_RANGE, f->range }, { &MT_BITRATE, (u32)f->bitrate }, { &MT_BITERR, (u32)f->biterr }, { &MT_KEYS, f->keys } };
    for (int i = 0; i < COUNT(e); i++) if (e[i].v) o_set32(t, e[i].k, e[i].v);
    set_raw(t, f->sub.a, f->w, f->h, f->flags >> 32 & 1); if (f->size > sizeof *f) o_setb(t, &MT_SEQ, f + 1, f->size - (u32)sizeof *f);
    return S_OK;
}
F(MFCreateMFVideoFormatFromMFMediaType) { u32 n = 0; if (!P(void, 0) || !P(void *, 1)) return E_POINTER; const u32 e = mf_vidfmt_of(P(void, 0), P(void *, 1), &n); if (P(u32, 2)) *P(u32, 2) = n; return e; }
F(MFInitVideoFormat_RGB) { VidFmt *f = P(VidFmt, 0); if (!f) return E_INVALIDARG; const u32 w = U32(1), h = U32(2), d3d = U32(3) ? U32(3) : 22; memset(f, 0, sizeof *f); f->size = sizeof *f; f->w = w; f->h = h; f->par[0] = f->par[1] = 1; f->interlace = 2; f->transfer = 7; f->prim = 2; f->range = 1; f->fps[0] = 60; f->fps[1] = 1; f->geo[2] = f->minap[2] = f->pan[2] = w; f->geo[3] = f->minap[3] = f->pan[3] = h; f->sub = sub_guid(d3d); f->fourcc = d3d; return S_OK; }
F(MFConvertColorInfoToDXVA) { const VidFmt *f = P(VidFmt, 1); if (!P(u32, 0) || !f) return E_POINTER; *P(u32, 0) = (f->interlace & 0xff) | (f->chroma & 15) << 8 | (f->range & 7) << 12 | (f->matrix & 7) << 15 | (f->light & 15) << 18 | (f->prim & 31) << 22 | (f->transfer & 31) << 27; return S_OK; } // DXVA2_ExtendedFormat
static u32 new_type(Cpu *c, void **out, const char *init, int n, const u64 *a) { if (!out) return E_POINTER; *out = NULL; void *t = mf_type(); if (!t) return E_OUTOFMEMORY; u64 q[6] = { (u64)t }; memcpy(q + 1, a, (size_t)n * 8); const u32 e = (u32)call(c, "mfplat", init, n + 1, q); if (e) { o_release(t); return e; } *out = t; return S_OK; }
F(MFCreateVideoMediaType) { const VidFmt *f = P(VidFmt, 0); if (!f) return E_POINTER; return new_type(c, P(void *, 1), "MFInitMediaTypeFromMFVideoFormat", 2, (u64[]){ (u64)f, f->size }); }
F(MFCreateAudioMediaType) { const u8 *w = P(u8, 0); if (!w) return E_POINTER; return new_type(c, P(void *, 1), "MFInitMediaTypeFromWaveFormatEx", 2, (u64[]){ (u64)w, *(const u16 *)w == 1 ? 18 : 18u + *(const u16 *)(w + 16) }); }
F(MFCreateVideoMediaTypeFromSubtype) { if (!P(Guid, 0) || !P(void *, 1)) return E_POINTER; void *t = *P(void *, 1) = mf_type(); if (!t) return E_OUTOFMEMORY; set_video(t, P(Guid, 0), 0, 0); return S_OK; }

// ---- VIDEOINFOHEADER và AM_MEDIA_TYPE ----
static u32 uabs(i32 v) { return v < 0 ? 0u - (u32)v : (u32)v; }
static Guid sub_of_bmi(const Bmih *b) { return sub_guid(b->comp == 0 || b->comp == 3 ? b->bits == 32 ? 22 : b->bits == 24 ? 20 : b->bits == 16 ? b->comp == 3 ? 23 : 24 : b->bits == 8 ? 41 : 0 : b->comp); }
static void from_vih(void *t, const VihHead *h, const Bmih *b, const Guid *sub, u32 px, u32 py, u32 ilace) {
    const Guid s = sub ? *sub : sub_of_bmi(b); const u32 w = uabs(b->w), hh = uabs(b->h);
    com_call(t, 20, 0, NULL); set_video(t, &s, w, hh);
    if (h->frame > 0) { u32 r[2]; const u64 f = api_address("mfplat", "MFAverageTimePerFrameToFrameRate"), a[3] = { (u64)h->frame, (u64)&r[0], (u64)&r[1] }; guest_call(&self->cpu, f, 3, a); set_ratio(t, &MT_FPS, r[0], r[1]); }
    set_ratio(t, &MT_PAR, px, py); o_set32(t, &MT_INTERLACE, ilace); if (h->rate) o_set32(t, &MT_BITRATE, h->rate); if (h->err) o_set32(t, &MT_BITERR, h->err);
    if (mf_raw(s.a)) set_raw(t, s.a, w, hh, b->h > 0 && (b->comp == 0 || b->comp == 3));
}
static u32 vih2_ilace(u32 fl) { return !(fl & 1) ? 2 : fl & 2 ? fl & 4 ? 5 : 6 : fl & 4 ? 3 : 4; } // AMINTERLACE: 1 xen kẽ, 2 mỗi mẫu một nửa ảnh, 4 nửa trên trước
F(MFInitMediaTypeFromVideoInfoHeader) { // (kiểu, VIH, cỡ, kiểu con)
    const VihHead *h = P(VihHead, 1); const u32 n = U32(2); if (!P(void, 0) || !h) return E_POINTER; if (n < 88) return E_INVALIDARG; const Bmih *b = (const Bmih *)(h + 1); from_vih(P(void, 0), h, b, P(Guid, 3), 1, 1, 2);
    const u32 ex = b->size > 40 && b->size - 40 <= n - 88 ? b->size - 40 : 0; if (ex) o_setb(P(void, 0), &MT_USER, (const u8 *)h + 88, ex); return S_OK;
}
F(MFInitMediaTypeFromVideoInfoHeader2) {
    const VihHead *h = P(VihHead, 1); const u32 n = U32(2), *x = (const u32 *)(h + 1); if (!P(void, 0) || !h) return E_POINTER; if (n < 112) return E_INVALIDARG; const Bmih *b = (const Bmih *)(x + 6);
    const u64 w = uabs(b->w), hh = uabs(b->h); u64 px = x[2] * hh, py = x[3] * w; for (u64 a = px, q = py; ; ) { if (!q) { if (a) { px /= a; py /= a; } break; } const u64 r = a % q; a = q; q = r; } // tỉ lệ khung hình thành tỉ lệ điểm ảnh
    from_vih(P(void, 0), h, b, P(Guid, 3), px ? (u32)px : 1, py ? (u32)py : 1, vih2_ilace(x[0])); const u32 ex = b->size > 40 && b->size - 40 <= n - 112 ? b->size - 40 : 0; if (ex) o_setb(P(void, 0), &MT_USER, (const u8 *)h + 112, ex); return S_OK;
}
F(MFInitMediaTypeFromMPEG1VideoInfo) { const u8 *h = P(u8, 1); const u32 n = U32(2); if (!P(void, 0) || !h) return E_POINTER; if (n < 96) return E_INVALIDARG; Guid g = { 0xe436eb81, 0x524f, 0x11ce, { 0x9f, 0x53, 0x00, 0x20, 0xaf, 0x0b, 0xa7, 0x70 } }; from_vih(P(void, 0), (const VihHead *)h, (const Bmih *)(h + 48), P(Guid, 3) ? P(Guid, 3) : &g, 1, 1, 2); o_set32(P(void, 0), &MT_STARTCODE, *(const u32 *)(h + 88)); const u32 k = MIN(*(const u32 *)(h + 92), n - 96); if (k) o_setb(P(void, 0), &MT_SEQ, h + 96, k); return S_OK; }
F(MFInitMediaTypeFromMPEG2VideoInfo) {
    const u8 *h = P(u8, 1); const u32 n = U32(2); void *t = P(void, 0); if (!t || !h) return E_POINTER; if (n < 132) return E_INVALIDARG; const u64 a[4] = { (u64)t, (u64)h, 112, arg(c, 3) }; const u32 e = (u32)call(c, "mfplat", "MFInitMediaTypeFromVideoInfoHeader2", 4, a); if (e) return e;
    const u32 *x = (const u32 *)(h + 112); o_set32(t, &MT_STARTCODE, x[0]); if (x[2]) o_set32(t, &MT_PROFILE, x[2]); if (x[3]) o_set32(t, &MT_LEVEL, x[3]); if (x[4]) o_set32(t, &MT_MPEGFLAGS, x[4]); const u32 k = MIN(x[1], n - 132); if (k) o_setb(t, &MT_SEQ, h + 132, k); return S_OK;
}
F(MFCreateVideoMediaTypeFromVideoInfoHeader) { // (VIH, cỡ, tỉ lệ điểm ảnh x, y, xen kẽ, cờ, kiểu con, **ra)
    const u64 *a = arg_list(c, 0); const u32 e = new_type(c, (void **)a[7], "MFInitMediaTypeFromVideoInfoHeader", 3, (u64[]){ a[0], (u32)a[1], a[6] }); if (!e) { set_ratio(*(void **)a[7], &MT_PAR, (u32)a[2], (u32)a[3]); if ((u32)a[4]) o_set32(*(void **)a[7], &MT_INTERLACE, (u32)a[4]); } return e;
}
static u32 am_fill(void *t, const Guid *want, AmType *o) {
    memset(o, 0, sizeof *o); if (!o_getg(t, &MT_MAJOR, &o->major)) return E_MEDIATYPE; o_getg(t, &MT_SUB, &o->sub);
    o->fixed = o_get32(t, &MT_FIXED, 0); o->temporal = !o_get32(t, &MT_INDEP, 0); o->sample = o_get32(t, &MT_SAMPLE, 0); u32 n = 0;
    if (guid_eq(&o->major, &MAJOR_AUDIO)) { if (want && !guid_eq(want, &NONE) && !guid_eq(want, &REP_AM) && !guid_eq(want, &FMT_WAVE)) return E_MEDIATYPE; o->format = FMT_WAVE; if (!o->sample) o->sample = o_get32(t, &MT_ALIGN, 1); const u32 e = mf_wave_of(t, (void **)&o->p, &n); o->n = n; return e; }
    if (!guid_eq(&o->major, &MAJOR_VIDEO)) return E_MEDIATYPE;
    Guid f = want && !guid_eq(want, &NONE) && !guid_eq(want, &REP_AM) ? *want : FMT_VIH; if (!want || guid_eq(want, &NONE) || guid_eq(want, &REP_AM)) o_getg(t, &MT_AMFMT, &f);
    if (guid_eq(&f, &FMT_MF)) { o->format = f; const u32 e = mf_vidfmt_of(t, (void **)&o->p, &n); o->n = n; return e; }
    const bool two = guid_eq(&f, &FMT_VIH2) || guid_eq(&f, &FMT_MPEG2), m2 = guid_eq(&f, &FMT_MPEG2); if (!two && !guid_eq(&f, &FMT_VIH)) return E_MEDIATYPE;
    u32 ex = 0; u8 *x = blob_of(t, m2 ? &MT_SEQ : &MT_USER, &ex); const u32 base = m2 ? 132 : two ? 112 : 88; u8 *p = proc_alloc(base + ex, true); if (!p) { proc_free(x); return E_OUTOFMEMORY; }
    VihHead *h = (VihHead *)p; Bmih *b = (Bmih *)(p + (two ? 72 : 48)); u64 v = 0; o_get64(t, &MT_SIZE, &v); const u32 w = (u32)(v >> 32), hh = (u32)v; h->src[2] = h->dst[2] = (i32)w; h->src[3] = h->dst[3] = (i32)hh; h->rate = o_get32(t, &MT_BITRATE, 0); h->err = o_get32(t, &MT_BITERR, 0); if (o_get64(t, &MT_FPS, &v) && v >> 32) h->frame = (i64)((u64)(u32)v * 10000000 / (v >> 32));
    const u32 s = o->sub.a; const bool rgb = s == 20 || s == 21 || s == 22 || s == 23 || s == 24; b->size = 40 + (m2 ? 0 : ex); b->w = (i32)w; b->h = (i32)hh; if (rgb && (i32)o_get32(t, &MT_STRIDE, (u32)-1) > 0) b->h = -b->h; b->planes = 1; b->bits = s == 20 ? 24 : s == 23 || s == 24 || s == CC4('Y','U','Y','2') ? 16 : rgb ? 32 : s == CC4('N','V','1','2') ? 12 : 24; b->comp = s == 23 ? 3 : rgb ? 0 : s; b->image = o->sample;
    if (two) { u32 *q = (u32 *)(p + 48), g = o_get32(t, &MT_INTERLACE, 2); u64 pr = 1ull << 32 | 1; o_get64(t, &MT_PAR, &pr); q[0] = g == 3 ? 5 : g == 4 ? 1 : g == 5 ? 7 : g == 6 ? 3 : 0; q[2] = w * (u32)(pr >> 32); q[3] = hh * (u32)pr; }
    if (m2) { u32 *q = (u32 *)(p + 112); q[0] = o_get32(t, &MT_STARTCODE, 0); q[1] = ex; q[2] = o_get32(t, &MT_PROFILE, 0); q[3] = o_get32(t, &MT_LEVEL, 0); q[4] = o_get32(t, &MT_MPEGFLAGS, 0); }
    if (ex) memcpy(p + base, x, ex);
    proc_free(x); o->format = f; o->n = base + ex; o->p = p; return S_OK;
}
u32 mf_repr(void *type, const Guid *what, void **out) { if (!out) return E_POINTER; *out = NULL; AmType *a = proc_alloc(sizeof *a, true); if (!a) return E_OUTOFMEMORY; const u32 e = am_fill(type, what, a); if (e) { proc_free(a); return e; } *out = a; return S_OK; }
u32 mf_repr_free(u8 *am) { if (am) { proc_free(((AmType *)am)->p); proc_free(am); } return S_OK; }
F(MFInitAMMediaTypeFromMFMediaType) { return P(void, 0) && P(AmType, 2) ? am_fill(P(void, 0), P(Guid, 1), P(AmType, 2)) : E_POINTER; }
F(MFCreateAMMediaTypeFromMFMediaType) { return P(void, 0) ? mf_repr(P(void, 0), P(Guid, 1), P(void *, 2)) : E_POINTER; }
static u32 from_am(Cpu *c, void *t, const AmType *a) {
    if (!a->p && !guid_eq(&a->major, &MAJOR_VIDEO) && !guid_eq(&a->major, &MAJOR_AUDIO)) return E_MEDIATYPE;
    u32 e = S_OK; const u64 q[4] = { (u64)t, (u64)a->p, a->n, (u64)&a->sub };
    if (a->p && guid_eq(&a->format, &FMT_WAVE)) e = (u32)call(c, "mfplat", "MFInitMediaTypeFromWaveFormatEx", 3, q);
    else if (a->p && guid_eq(&a->format, &FMT_VIH)) e = (u32)call(c, "mfplat", "MFInitMediaTypeFromVideoInfoHeader", 4, q);
    else if (a->p && guid_eq(&a->format, &FMT_VIH2)) e = (u32)call(c, "mfplat", "MFInitMediaTypeFromVideoInfoHeader2", 4, q);
    else if (a->p && guid_eq(&a->format, &FMT_MPEG1)) e = (u32)call(c, "mfplat", "MFInitMediaTypeFromMPEG1VideoInfo", 4, q);
    else if (a->p && guid_eq(&a->format, &FMT_MPEG2)) e = (u32)call(c, "mfplat", "MFInitMediaTypeFromMPEG2VideoInfo", 4, q);
    else if (a->p && guid_eq(&a->format, &FMT_MF)) e = (u32)call(c, "mfplat", "MFInitMediaTypeFromMFVideoFormat", 3, q);
    else { com_call(t, 20, 0, NULL); o_setg(t, &MT_MAJOR, &a->major); o_setg(t, &MT_SUB, &a->sub); }
    if (e) return e;
    if (a->fixed) o_set32(t, &MT_FIXED, 1);
    if (!a->temporal) o_set32(t, &MT_INDEP, 1);
    if (a->sample) o_set32(t, &MT_SAMPLE, a->sample);
    o_setg(t, &MT_AMFMT, &a->format); return S_OK;
}
F(MFInitMediaTypeFromAMMediaType) { return P(void, 0) && P(AmType, 1) ? from_am(c, P(void, 0), P(AmType, 1)) : E_POINTER; }
F(MFCreateMediaTypeFromRepresentation) { if (!P(void, 1) || !P(void *, 2)) return E_POINTER; *P(void *, 2) = NULL; if (!guid_eq(P(Guid, 0), &REP_AM)) return MF_E(0x36B7); void *t = mf_type(); if (!t) return E_OUTOFMEMORY; const u32 e = from_am(c, t, P(AmType, 1)); if (e) o_release(t); else *P(void *, 2) = t; return e; }
F(MFCompareFullToPartialMediaType) { void *a = P(void, 0), *b = P(void, 1); u32 same = 0; if (!a || !b) return 0; Guid x, y; if (!o_getg(a, &MT_MAJOR, &x) || !o_getg(b, &MT_MAJOR, &y) || !guid_eq(&x, &y)) return 0; const u64 q[3] = { (u64)b, 1, (u64)&same }; return !com_call(a, 6, 3, q) && same; } // MF_ATTRIBUTES_MATCH_THEIR_ITEMS

// ======== đóng gói thuộc tính ========

enum { BLOB_MAGIC = 0x4d465642 };
static u32 blob_make(void *at, u8 **out, u32 *len) { // {dấu, số mục} rồi từng mục {khoá, loại, số byte, dữ liệu}. Con trỏ COM không cất được nên bỏ qua
    u32 n = 0, cap = 256, k = 8, items = 0; u64 q = (u64)&n; com_call(at, 30, 1, &q); u8 *b = malloc(cap); if (!b) return E_OUTOFMEMORY;
    for (u32 i = 0; i < n; i++) {
        Guid g; u8 v[24] = { 0 }; const u64 a[3] = { i, (u64)&g, (u64)v }; if (com_call(at, 31, 3, a)) continue;
        const u32 t = *(const u16 *)v; void *p = *(void **)(v + 8); const void *d = v + 8; u32 z = 8;
        if (t == 13) { o_release(p); continue; } if (t == 19) z = 4; else if (t == 72) { d = p; z = 16; } else if (t == 31) { d = p; z = (u32)wlen(p) * 2; } else if (t == 0x1011) { z = *(u32 *)(v + 8); p = *(void **)(v + 16); d = p; }
        if (k + 24 + z > cap) { cap = (k + 24 + z) * 2; u8 *r = realloc(b, cap); if (!r) { free(b); return E_OUTOFMEMORY; } b = r; }
        memcpy(b + k, &g, 16); memcpy(b + k + 16, &t, 4); memcpy(b + k + 20, &z, 4); memcpy(b + k + 24, d, z); k += 24 + z; items++;
        if (t == 72 || t == 31 || t == 0x1011) proc_free(p);
    }
    const u32 m = BLOB_MAGIC; memcpy(b, &m, 4); memcpy(b + 4, &items, 4); *out = b; *len = k; return S_OK;
}
static u32 blob_load(void *at, const u8 *b, u32 n) {
    u32 m, items; if (n < 8) return E_INVALIDARG; memcpy(&m, b, 4); memcpy(&items, b + 4, 4); if (m != BLOB_MAGIC) return E_INVALIDARG;
    com_call(at, 20, 0, NULL);
    for (u32 k = 8; items--; ) {
        Guid g; u32 t, z; if (n - k < 24) return E_INVALIDARG; memcpy(&g, b + k, 16); memcpy(&t, b + k + 16, 4); memcpy(&z, b + k + 20, 4); k += 24; if (z > n - k) return E_INVALIDARG;
        u64 v = 0; memcpy(&v, b + k, MIN(z, 8)); const u64 a[3] = { (u64)&g, v, 0 };
        if (t == 19 && z == 4) com_call(at, 21, 2, a); else if (t == 21 && z == 8) com_call(at, 22, 2, a); else if (t == 5 && z == 8) { u8 pv[24] = { 0 }; *(u16 *)pv = 5; memcpy(pv + 8, &v, 8); const u64 q[2] = { (u64)&g, (u64)pv }; com_call(at, 18, 2, q); }
        else if (t == 72 && z == 16) { Guid w; memcpy(&w, b + k, 16); o_setg(at, &g, &w); } else if (t == 31 && !(z & 1)) { u16 *s = malloc(z + 2u); if (!s) return E_OUTOFMEMORY; memcpy(s, b + k, z); s[z / 2] = 0; const u64 q[2] = { (u64)&g, (u64)s }; com_call(at, 25, 2, q); free(s); } else if (t == 0x1011) o_setb(at, &g, b + k, z); else return E_INVALIDARG;
        k += z;
    }
    return S_OK;
}
F(MFGetAttributesAsBlobSize) { u8 *b; u32 n = 0; if (!P(void, 0) || !P(u32, 1)) return E_POINTER; const u32 e = blob_make(P(void, 0), &b, &n); if (!e) free(b); *P(u32, 1) = n; return e; }
F(MFGetAttributesAsBlob) { u8 *b; u32 n = 0; if (!P(void, 0) || !P(u8, 1)) return E_POINTER; const u32 e = blob_make(P(void, 0), &b, &n); if (e) return e; if (n > U32(2)) { free(b); return E_SMALL; } memcpy(P(u8, 1), b, n); free(b); return S_OK; }
F(MFInitAttributesFromBlob) { return P(void, 0) && P(u8, 1) ? blob_load(P(void, 0), P(u8, 1), U32(2)) : E_POINTER; }
F(MFSerializeAttributesToStream) { u8 *b; u32 n = 0, w = 0; if (!P(void, 0) || !P(void, 2)) return E_POINTER; u32 e = blob_make(P(void, 0), &b, &n); if (e) return e; u64 a[3] = { (u64)&n, 4, (u64)&w }; e = com_call(P(void, 2), 4, 3, a); a[0] = (u64)b; a[1] = n; if (!e) e = com_call(P(void, 2), 4, 3, a); free(b); return e; }
F(MFDeserializeAttributesFromStream) { u32 n = 0, r = 0; if (!P(void, 0) || !P(void, 2)) return E_POINTER; u64 a[3] = { (u64)&n, 4, (u64)&r }; if ((i32)com_call(P(void, 2), 3, 3, a) < 0 || r != 4 || n > 1u << 26) return E_INVALIDARG; u8 *b = malloc(n + 1u); if (!b) return E_OUTOFMEMORY; a[0] = (u64)b; a[1] = n; u32 e = com_call(P(void, 2), 3, 3, a); e = (i32)e < 0 || r != n ? E_INVALIDARG : blob_load(P(void, 0), b, n); free(b); return e; }
F(MFWrapMediaType) { void *o = P(void, 0), *t; u8 *b; u32 n; if (!o || !P(Guid, 1) || !P(Guid, 2) || !P(void *, 3)) return E_POINTER; *P(void *, 3) = NULL; const u32 e = blob_make(o, &b, &n); if (e) return e; if (!(t = mf_type())) { free(b); return E_OUTOFMEMORY; } o_setg(t, &MT_MAJOR, P(Guid, 1)); o_setg(t, &MT_SUB, P(Guid, 2)); o_setb(t, &MT_WRAPPED, b, n); free(b); *P(void *, 3) = t; return S_OK; }
F(MFUnwrapMediaType) { if (!P(void, 0) || !P(void *, 1)) return E_POINTER; *P(void *, 1) = NULL; u32 n; u8 *b = blob_of(P(void, 0), &MT_WRAPPED, &n); if (!b) return MF_E(0x36E6); void *t = mf_type(); u32 e = t ? blob_load(t, b, n) : E_OUTOFMEMORY; proc_free(b); if (e) o_release(t); else *P(void *, 1) = t; return e; }

// ======== đệm bọc ảnh Direct3D 9 và 11 ========

typedef struct { u64 vt[4]; _Atomic u32 ref; pthread_mutex_t mu; void *res, *stage, *dev, *ctx; bool d9, up; u32 sub, w, h, fmt, row, rows, cur; int locks; bool write; u8 *mem, *map; i32 mpitch; } Surf; // mặt: đệm, 2D, DXGI, dịch vụ
static Surf *su(void *p, int face) { return (Surf *)((u8 *)p - face * 8); }
static u32 su_query(Surf *s, const Guid *g, u64 *o) { if (!o) return E_POINTER; *o = 0; const int f = guid_eq(g, &IID_IUnknown) || guid_eq(g, &IID_MediaBuffer) ? 0 : guid_eq(g, &IID_2D) || guid_eq(g, &IID_2D2) ? 1 : guid_eq(g, &IID_DXGIBuffer) && !s->d9 ? 2 : guid_eq(g, &IID_GetService) ? 3 : -1; if (f < 0) return E_NOINTERFACE; atomic_fetch_add(&s->ref, 1); *o = (u64)&s->vt[f]; return S_OK; }
static u32 su_put(Surf *s) { const u32 n = atomic_fetch_sub(&s->ref, 1) - 1; if (!n) { if (s->mem) ram_add(RAM_MEDIA, -(i64)(s->row * s->rows)); free(s->mem); o_release(s->stage); o_release(s->ctx); o_release(s->dev); o_release(s->res); free(s); } return n; }
static u32 su_lock(Surf *s, bool write) { // khoá lần đầu thì kéo ảnh về bộ nhớ thường, các hàng liền nhau
    u32 e = S_OK; pthread_mutex_lock(&s->mu);
    if (!s->locks) {
        if (!s->mem) { if (!(s->mem = calloc(1, (size_t)s->row * s->rows + 64))) e = E_OUTOFMEMORY; else ram_add(RAM_MEDIA, s->row * s->rows); }
        if (!e && s->d9) { struct { i32 pitch; u8 *p; } r = { 0 }; const u64 a[3] = { (u64)&r, 0, write ? 0 : 0x10 }; e = com_call(s->res, 13, 3, a); s->map = r.p; s->mpitch = r.pitch; }
        else if (!e) {
            const u32 d[11] = { s->w, s->h, 1, 1, s->fmt, 1, 0, 3, 0, 0x30000, 0 }; const u64 q[3] = { (u64)d, 0, (u64)&s->stage }; if (!s->stage && (i32)(e = com_call(s->dev, 5, 3, q)) < 0) s->stage = NULL; else e = S_OK;
            if (!e) { const u64 k[8] = { (u64)s->stage, 0, 0, 0, 0, (u64)s->res, s->sub, 0 }; com_call(s->ctx, 46, 8, k); struct { u8 *p; u32 row, depth; } m = { 0 }; const u64 a[5] = { (u64)s->stage, 0, 3, 0, (u64)&m }; e = com_call(s->ctx, 14, 5, a); s->map = m.p; s->mpitch = (i32)m.row; }
        }
        if (!e) for (u32 y = 0; y < s->rows; y++) memcpy(s->mem + (size_t)(s->up ? s->rows - 1 - y : y) * s->row, s->map + (i64)s->mpitch * y, s->row);
        s->write = false;
    }
    if (!e) { s->locks++; s->write |= write; }
    pthread_mutex_unlock(&s->mu); return e;
}
static u32 su_unlock(Surf *s) {
    pthread_mutex_lock(&s->mu); if (!s->locks) { pthread_mutex_unlock(&s->mu); return MF_E(0x36B2); }
    if (!--s->locks) {
        if (s->write) for (u32 y = 0; y < s->rows; y++) memcpy(s->map + (i64)s->mpitch * y, s->mem + (size_t)(s->up ? s->rows - 1 - y : y) * s->row, s->row);
        if (s->d9) com_call(s->res, 14, 0, NULL); else { const u64 a[2] = { (u64)s->stage, 0 }, k[8] = { (u64)s->res, s->sub, 0, 0, 0, (u64)s->stage, 0, 0 }; com_call(s->ctx, 15, 2, a); if (s->write) com_call(s->ctx, 46, 8, k); }
    }
    pthread_mutex_unlock(&s->mu); return S_OK;
}
#define FACE(n) F(s##n##_qi) { return su_query(su(P(void, 0), n), P(Guid, 1), P(u64, 2)); } F(s##n##_addref) { return atomic_fetch_add(&su(P(void, 0), n)->ref, 1) + 1; } F(s##n##_release) { return su_put(su(P(void, 0), n)); }
FACE(0) FACE(1) FACE(2) FACE(3)
F(s0_lock) { Surf *s = su(P(void, 0), 0); if (!P(u64, 1)) return E_POINTER; const u32 e = su_lock(s, true); if (e) return e; *P(u64, 1) = (u64)s->mem; if (P(u32, 2)) *P(u32, 2) = s->row * s->rows; if (P(u32, 3)) *P(u32, 3) = s->cur; return S_OK; }
F(s0_unlock) { return su_unlock(su(P(void, 0), 0)); }
F(s0_getcur) { if (!P(u32, 1)) return E_POINTER; *P(u32, 1) = su(P(void, 0), 0)->cur; return S_OK; }
F(s0_setcur) { Surf *s = su(P(void, 0), 0); if (U32(1) > s->row * s->rows) return E_INVALIDARG; s->cur = U32(1); return S_OK; }
F(s0_max) { const Surf *s = su(P(void, 0), 0); if (!P(u32, 1)) return E_POINTER; *P(u32, 1) = s->row * s->rows; return S_OK; }
static const ApiFn v_s0[] = { f_s0_qi, f_s0_addref, f_s0_release, f_s0_lock, f_s0_unlock, f_s0_getcur, f_s0_setcur, f_s0_max };
F(s1_lock) { Surf *s = su(P(void, 0), 1); if (!P(u64, 1) || !P(i32, 2)) return E_POINTER; const u32 e = su_lock(s, true); if (e) return e; *P(u64, 1) = (u64)s->mem; *P(i32, 2) = (i32)s->row; return S_OK; }
F(s1_unlock) { return su_unlock(su(P(void, 0), 1)); }
F(s1_scan) { const Surf *s = su(P(void, 0), 1); if (!P(u64, 1) || !P(i32, 2)) return E_POINTER; if (!s->locks) return 0x80070021u; *P(u64, 1) = (u64)s->mem; *P(i32, 2) = (i32)s->row; return S_OK; }
F(s1_contig) { if (!P(u32, 1)) return E_POINTER; *P(u32, 1) = 0; return S_OK; }
F(s1_len) { const Surf *s = su(P(void, 0), 1); if (!P(u32, 1)) return E_POINTER; *P(u32, 1) = s->row * s->rows; return S_OK; }
F(s1_to) { Surf *s = su(P(void, 0), 1); if (!P(u8, 1)) return E_POINTER; if (U32(2) < s->row * s->rows) return E_INVALIDARG; const u32 e = su_lock(s, false); if (e) return e; memcpy(P(u8, 1), s->mem, (size_t)s->row * s->rows); return su_unlock(s); }
F(s1_from) { Surf *s = su(P(void, 0), 1); if (!P(u8, 1)) return E_POINTER; const u32 e = su_lock(s, true); if (e) return e; memcpy(s->mem, P(u8, 1), MIN(U32(2), s->row * s->rows)); return su_unlock(s); }
F(s1_lock2) { Surf *s = su(P(void, 0), 1); const u64 *a = arg_list(c, 0); if (!a[2] || !a[3] || !a[4] || !a[5]) return E_POINTER; const u32 e = su_lock(s, (a[1] & 3) != 1); if (e) return e; *(u64 *)a[2] = *(u64 *)a[4] = (u64)s->mem; *(i32 *)a[3] = (i32)s->row; *(u32 *)a[5] = s->row * s->rows; return S_OK; }
F(s1_copy2) { Surf *s = su(P(void, 0), 1); if (!P(void, 1)) return E_POINTER; u32 e = su_lock(s, false); if (e) return e; const u64 q[2] = { (u64)s->mem, s->row * s->rows }; e = com_call(P(void, 1), 9, 2, q); su_unlock(s); return e; }
static const ApiFn v_s1[] = { f_s1_qi, f_s1_addref, f_s1_release, f_s1_lock, f_s1_unlock, f_s1_scan, f_s1_contig, f_s1_len, f_s1_to, f_s1_from, f_s1_lock2, f_s1_copy2 };
F(s2_res) { const u64 a[2] = { arg(c, 1), arg(c, 2) }; return com_call(su(P(void, 0), 2)->res, 0, 2, a); }
F(s2_sub) { if (!P(u32, 1)) return E_POINTER; *P(u32, 1) = su(P(void, 0), 2)->sub; return S_OK; }
static const ApiFn v_s2[] = { f_s2_qi, f_s2_addref, f_s2_release, f_s2_res, f_s2_sub, f_notimpl, f_notimpl };
F(s3_service) { if (!P(void *, 3)) return E_POINTER; *P(void *, 3) = NULL; if (!guid_eq(P(Guid, 1), &SV_BUFFER)) return MF_E(0x36BA); const u64 a[2] = { arg(c, 2), arg(c, 3) }; return com_call(su(P(void, 0), 3)->res, 0, 2, a); }
static const ApiFn v_s3[] = { f_s3_qi, f_s3_addref, f_s3_release, f_s3_service };
static u32 fmt_row(u32 f, u32 w, bool d9) { // byte mỗi hàng; 0 là định dạng không nhận. DXGI_FORMAT hoặc D3DFORMAT
    if (d9) switch (f) { case 21: case 22: case 31: case 32: case 33: case 35: return w * 4; case 20: return w * 3; case 23: case 24: case 25: case CC4('Y','U','Y','2'): case CC4('U','Y','V','Y'): return w * 2; case CC4('N','V','1','2'): case CC4('Y','V','1','2'): return w; case 113: return w * 8; default: return 0; }
    if ((f >= 23 && f <= 47) || f == 87 || f == 88 || (f >= 90 && f <= 93) || f == 100 || f == 101) return w * 4;
    if (f >= 9 && f <= 14) return w * 8;
    if ((f >= 48 && f <= 59) || f == 85 || f == 86 || f == 107 || f == 104 || f == 105) return w * 2;
    if ((f >= 60 && f <= 65) || f == 103) return w;
    if (f == 2) return w * 16;
    return 0;
}
static u32 surf_new(void *res, u32 sub, bool up, bool d9, void **out) {
    Surf *s = calloc(1, sizeof *s); if (!s) return E_OUTOFMEMORY;
    u32 d[11] = { 0 }; const u64 a = (u64)d; com_call(res, d9 ? 12 : 10, 1, &a);
    s->w = d9 ? d[6] : d[0]; s->h = d9 ? d[7] : d[1]; s->fmt = d9 ? d[0] : d[4]; for (u32 k = d9 ? 0 : sub % MAX(d[2], 1u); k; k--) { s->w = MAX(s->w / 2, 1u); s->h = MAX(s->h / 2, 1u); }
    s->row = fmt_row(s->fmt, s->w, d9); const bool planar = d9 ? s->fmt == CC4('N','V','1','2') || s->fmt == CC4('Y','V','1','2') : s->fmt >= 103 && s->fmt <= 105; s->rows = planar ? s->h * 3 / 2 : s->h;
    if (!s->row || !s->rows || (!d9 && (sub >= d[2] * d[3] || d[5] > 1))) { free(s); return E_INVALIDARG; }
    if (!d9) { u64 q = (u64)&s->dev; com_call(res, 3, 1, &q); q = (u64)&s->ctx; if (s->dev) com_call(s->dev, 40, 1, &q); if (!s->ctx) { o_release(s->dev); free(s); return E_FAIL; } }
    s->vt[0] = com_vtable("IMFMediaBuffer.s", v_s0, COUNT(v_s0)); s->vt[1] = com_vtable("IMF2DBuffer.s", v_s1, COUNT(v_s1)); s->vt[2] = com_vtable("IMFDXGIBuffer.s", v_s2, COUNT(v_s2)); s->vt[3] = com_vtable("IMFGetService.s", v_s3, COUNT(v_s3));
    atomic_init(&s->ref, 1); pthread_mutex_init(&s->mu, NULL); s->res = res; o_addref(res); s->d9 = d9; s->sub = sub; s->up = up && !planar; *out = s; return S_OK;
}
F(MFCreateDXGISurfaceBuffer) { // (iid, ảnh, số ảnh con, lật, **ra)
    const u64 *a = arg_list(c, 0); void *t = NULL; if (!a[0] || !a[1] || !a[4]) return E_POINTER; *(void **)a[4] = NULL;
    if (!guid_eq((const Guid *)a[0], &IID_Texture2D)) return E_INVALIDARG; // ảnh Direct3D 12: chưa nhận
    if (o_query((void *)a[1], &IID_Texture2D, &t) || !t) return E_NOINTERFACE;
    const u32 e = surf_new(t, (u32)a[2], (u32)a[3], false, (void **)a[4]); o_release(t); return e;
}
F(MFCreateDXSurfaceBuffer) { void *t = NULL; if (!P(Guid, 0) || !P(void, 1) || !P(void *, 3)) return E_POINTER; *P(void *, 3) = NULL; if (!guid_eq(P(Guid, 0), &IID_Surface9)) return E_INVALIDARG; if (o_query(P(void, 1), &IID_Surface9, &t) || !t) return E_NOINTERFACE; const u32 e = surf_new(t, 0, U32(2), true, P(void *, 3)); o_release(t); return e; }

// ---- bộ cấp mẫu hình: dùng xoay vòng, mẫu nào chương trình thả hết thì cấp lại ----
typedef struct { Obj1 o; pthread_mutex_t mu; void *dev, *type, *s[64]; u32 n, max, w, h, sub, bind, usage; bool set; } Pool;
static u32 dxgi_of(u32 sub);
F(l_qi) { return qi1(c, &IID_Alloc, &IID_AllocEx); }
static void pool_drop(Pool *p) { for (u32 i = 0; i < p->n; i++) o_release(p->s[i]); p->n = 0; o_release(p->type); p->type = NULL; p->set = false; }
F(l_release) { Pool *p = P(Pool, 0); const u32 n = atomic_fetch_sub(&p->o.ref, 1) - 1; if (!n) { pool_drop(p); o_release(p->dev); free(p); } return n; }
F(l_manager) { Pool *p = P(Pool, 0); void *d = P(void, 1) ? mf_device(P(void, 1)) : NULL; if (P(void, 1) && !d) return E_INVALIDARG; pthread_mutex_lock(&p->mu); void *o = p->dev; p->dev = d; pthread_mutex_unlock(&p->mu); o_release(o); return S_OK; }
F(l_uninit) { Pool *p = P(Pool, 0); pthread_mutex_lock(&p->mu); pool_drop(p); pthread_mutex_unlock(&p->mu); return S_OK; }
static u32 pool_init(Pool *p, u32 max, void *at, void *t) {
    Guid g; u64 v; if (!t) return E_POINTER; if (!o_getg(t, &MT_SUB, &g) || !o_get64(t, &MT_SIZE, &v) || !mf_raw(g.a) || !(v >> 32) || !(u32)v || v >> 32 > 16384 || (u32)v > 16384) return E_MEDIATYPE;
    if (p->dev && !dxgi_of(g.a)) return E_MEDIATYPE;
    pthread_mutex_lock(&p->mu); pool_drop(p); p->w = (u32)(v >> 32); p->h = (u32)v; p->sub = g.a; p->max = MAX(MIN(max, 64u), 1u); p->bind = at ? o_get32(at, &SA_BIND, 8) : 8; p->usage = at ? o_get32(at, &SA_USAGE, 0) : 0; p->type = t; o_addref(t); p->set = true; pthread_mutex_unlock(&p->mu); return S_OK;
}
F(l_init) { return pool_init(P(Pool, 0), U32(1), NULL, P(void, 2)); }
F(l_initex) { const u64 *a = arg_list(c, 0); return pool_init(P(Pool, 0), (u32)MAX((u32)a[1], (u32)a[2]), (void *)a[3], (void *)a[4]); } // (số lúc đầu, tối đa, thuộc tính, kiểu)
F(l_alloc) {
    Pool *p = P(Pool, 0); if (!P(void *, 1)) return E_POINTER; *P(void *, 1) = NULL; u32 e = S_OK; void *s = NULL, *b = NULL;
    pthread_mutex_lock(&p->mu);
    if (!p->set) e = MF_E(0x36B6);                 // MF_E_NOT_INITIALIZED
    for (u32 i = 0; i < p->n && !e && !s; i++) { o_addref(p->s[i]); if (o_release(p->s[i]) == 1) s = p->s[i]; }
    if (!e && !s) {
        if (p->n == p->max) e = MF_E(0x4A3E);      // MF_E_SAMPLEALLOCATOR_EMPTY
        else if (p->dev) { void *t = NULL; const u32 d[11] = { p->w, p->h, 1, 1, dxgi_of(p->sub), 1, 0, p->usage, p->usage == 3 ? 0 : p->bind, p->usage == 2 ? 0x10000 : p->usage == 3 ? 0x30000 : 0, 0 }; const u64 q[3] = { (u64)d, 0, (u64)&t }; e = com_call(p->dev, 5, 3, q); if ((i32)e >= 0 && t) { e = surf_new(t, 0, false, false, &b); o_release(t); } }
        else if (!(b = mf_buffer(mf_size(p->sub, p->w, p->h), 63, (int)mf_pitch(p->sub, p->w), p->h, p->sub, NULL))) e = E_OUTOFMEMORY;
        if (!e && !(s = mf_sample())) { o_release(b); e = E_OUTOFMEMORY; }
        if (!e) { u64 a = (u64)b; com_call(s, 42, 1, &a); a = mf_size(p->sub, p->w, p->h); com_call(b, 6, 1, &a); o_release(b); p->s[p->n++] = s; }
    }
    if (!e) { o_addref(s); *P(void *, 1) = s; }
    pthread_mutex_unlock(&p->mu); return e;
}
static const ApiFn v_pool[] = { f_l_qi, f_o_addref, f_l_release, f_l_manager, f_l_uninit, f_l_init, f_l_alloc, f_l_initex };
F(MFCreateVideoSampleAllocatorEx) { if (!P(void *, 1)) return E_POINTER; Pool *p = obj1(sizeof *p, "IMFVideoSampleAllocatorEx", v_pool, COUNT(v_pool)); *P(void *, 1) = NULL; if (!p) return E_OUTOFMEMORY; pthread_mutex_init(&p->mu, NULL); const u32 e = o_query(p, P(Guid, 0), P(void *, 1)); o_release(p); return e; }

// ---- định dạng ảnh ----
static const u32 d9_dxgi[][2] = { { 21, 87 }, { 22, 88 }, { 32, 28 }, { 31, 24 }, { 23, 85 }, { 25, 86 }, { 113, 10 }, { 41, 113 }, { 40, 114 }, { 80, 55 }, { 81, 56 }, { CC4('N','V','1','2'), 103 }, { CC4('P','0','1','0'), 104 }, { CC4('P','0','1','6'), 105 }, { CC4('4','2','0','O'), 106 }, { CC4('Y','U','Y','2'), 107 }, { CC4('Y','2','1','0'), 108 }, { CC4('Y','2','1','6'), 109 }, { CC4('N','V','1','1'), 110 }, { CC4('A','Y','U','V'), 100 }, { CC4('Y','4','1','0'), 101 }, { CC4('Y','4','1','6'), 102 }, { CC4('A','I','4','4'), 111 }, { CC4('I','A','4','4'), 112 } };
static u32 dxgi_of(u32 sub) { for (int i = 0; i < COUNT(d9_dxgi); i++) if (d9_dxgi[i][0] == sub) return d9_dxgi[i][1]; return 0; }
F(MFMapDX9FormatToDXGIFormat) { return dxgi_of(U32(0)); }
F(MFMapDXGIFormatToDX9Format) { for (int i = 0; i < COUNT(d9_dxgi); i++) if (d9_dxgi[i][1] == U32(0)) return d9_dxgi[i][0]; return 0; }
F(MFGetPlaneSize) { if (!P(u32, 3)) return E_POINTER; if (!mf_raw(U32(0))) return E_MEDIATYPE; *P(u32, 3) = mf_size(U32(0), U32(1), U32(2)); return S_OK; }
F(MFCreateMediaBufferFromMediaType) { // (kiểu, thời lượng, cỡ ít nhất, căn, **ra)
    void *t = P(void, 0); const i64 dur = (i64)arg(c, 1); const u32 least = U32(2), al = U32(3); void **o = (void **)arg(c, 4); Guid g; u64 v; u32 n = 0; if (!t || !o) return E_POINTER; *o = NULL; if (al & (al + 1) || al > 4095 || !o_getg(t, &MT_MAJOR, &g)) return E_INVALIDARG;
    if (guid_eq(&g, &MAJOR_AUDIO)) { const u32 b = o_get32(t, &MT_ALIGN, 0), r = o_get32(t, &MT_RATE, 0); if (!b || !r || dur < 0 || dur > 3600ll * 10000000) return E_MEDIATYPE; n = (u32)MIN((u64)MAX((i64)((double)dur * r / 1e7 + 0.999), 1) * b, 1ull << 30); }
    else if (guid_eq(&g, &MAJOR_VIDEO)) { Guid s; if (o_getg(t, &MT_SUB, &s) && mf_raw(s.a) && o_get64(t, &MT_SIZE, &v) && v >> 32 && (u32)v && v >> 32 <= 16384 && (u32)v <= 16384) { const u32 w = (u32)(v >> 32), h = (u32)v; return (*o = mf_buffer(MAX(mf_size(s.a, w, h), least), al, (int)mf_pitch(s.a, w), h, s.a, NULL)) ? S_OK : E_OUTOFMEMORY; } n = o_get32(t, &MT_SAMPLE, 0); if (!n && !least) return E_MEDIATYPE; }
    else return E_MEDIATYPE;
    return (*o = mf_buffer(MAX(n, least), al, 0, 0, 0, NULL)) ? S_OK : E_OUTOFMEMORY;
}
typedef struct { Obj1 o; void *sample, *b; u32 off; } Dmo; // IMediaBuffer của DMO, đọc ghi vào IMFMediaBuffer
F(d_qi) { return qi1(c, &IID_DmoBuffer, NULL); }
F(d_release) { Dmo *d = P(Dmo, 0); const u32 n = atomic_fetch_sub(&d->o.ref, 1) - 1; if (!n) { o_release(d->b); o_release(d->sample); free(d); } return n; }
F(d_setlen) { Dmo *d = P(Dmo, 0); const u64 a = (u64)U32(1) + d->off; return com_call(d->b, 6, 1, &a); }
F(d_max) { Dmo *d = P(Dmo, 0); u32 n = 0; const u64 a = (u64)&n; if (!P(u32, 1)) return E_POINTER; com_call(d->b, 7, 1, &a); *P(u32, 1) = n > d->off ? n - d->off : 0; return S_OK; }
F(d_get) { Dmo *d = P(Dmo, 0); u8 *p; u32 n = 0; const u64 a[3] = { (u64)&p, 0, (u64)&n }; if (!P(u64, 1) && !P(u32, 2)) return E_POINTER; const u32 e = com_call(d->b, 3, 3, a); if (e) return e; if (P(u64, 1)) *P(u64, 1) = (u64)p + d->off; if (P(u32, 2)) *P(u32, 2) = n > d->off ? n - d->off : 0; return com_call(d->b, 4, 0, NULL); }
static const ApiFn v_dmo[] = { f_d_qi, f_o_addref, f_d_release, f_d_setlen, f_d_max, f_d_get };
F(MFCreateLegacyMediaBufferOnMFMediaBuffer) { if (!P(void, 1) || !P(void *, 3)) return E_POINTER; Dmo *d = obj1(sizeof *d, "IMediaBuffer", v_dmo, COUNT(v_dmo)); *P(void *, 3) = d; if (!d) return E_OUTOFMEMORY; o_addref(d->sample = P(void, 0)); o_addref(d->b = P(void, 1)); d->off = U32(2); return S_OK; }

// ======== hàng đợi việc, hẹn giờ ========

F(MFAllocateWorkQueueEx) { if (!P(u32, 1)) return E_POINTER; if (U32(0) > 2) return E_INVALIDARG; return CALL("mfplat", "MFAllocateWorkQueue", arg(c, 1)); }
F(MFAllocateSerialWorkQueue) { if (!P(u32, 1)) return E_POINTER; return CALL("mfplat", "MFAllocateWorkQueue", arg(c, 1)); } // mọi hàng đợi ở đây đều chạy tuần tự
static u32 later(void *r, i64 ms, u64 handle, u64 *key) { if (!r) return E_POINTER; o_addref(r); return mf_later((u32)MIN(ms < 0 ? -ms : ms, 0x7fffffff), handle, r, key) ? S_OK : E_OUTOFMEMORY; }
F(MFScheduleWorkItem) { if (!P(void, 0)) return E_POINTER; void *r = mf_result(NULL, P(void, 0), P(void, 1), 0); const u32 e = later(r, (i64)arg(c, 2), 0, P(u64, 3)); o_release(r); return e; }
F(MFScheduleWorkItemEx) { return later(P(void, 0), (i64)arg(c, 1), 0, P(u64, 2)); }
F(MFPutWaitingWorkItem) { return arg(c, 0) ? later(P(void, 2), 0, arg(c, 0), P(u64, 3)) : 0x80070006u; }
F(MFPutWorkItemEx2) { if (!P(void, 2)) return E_POINTER; return CALL("mfplat", "MFPutWorkItemEx", arg(c, 0), arg(c, 2)); }
F(MFCancelWorkItem) { return mf_cancel(arg(c, 0)) ? S_OK : MF_E(0x36D5); }
typedef struct { u64 fn; void *ctx; u32 key; } Beat; static Beat beats[32]; static u32 beat_ids; static bool beat_run; static pthread_mutex_t beat_mu = PTHREAD_MUTEX_INITIALIZER; static pthread_cond_t beat_cv = PTHREAD_COND_INITIALIZER; static u32 beat_now; static pthread_t beat_thread;
static void beat_loop(void *p UNUSED) { // 10 mili giây một lượt, như MFGetTimerPeriodicity
    pthread_mutex_lock(&beat_mu); beat_thread = pthread_self();
    for (;;) {
        bool any = false;
        for (int i = 0; i < 32; i++) if (beats[i].fn) { const Beat b = beats[i]; any = true; beat_now = b.key; pthread_mutex_unlock(&beat_mu); const u64 a = (u64)b.ctx; guest_call(&self->cpu, b.fn, 1, &a); pthread_mutex_lock(&beat_mu); beat_now = 0; pthread_cond_broadcast(&beat_cv); }
        if (!any) { pthread_cond_wait(&beat_cv, &beat_mu); continue; }
        pthread_mutex_unlock(&beat_mu); nanosleep(&(struct timespec){ 0, 10000000 }, NULL); pthread_mutex_lock(&beat_mu);
    }
}
F(MFAddPeriodicCallback) { if (!arg(c, 0)) return E_POINTER; o_addref(P(void, 1)); pthread_mutex_lock(&beat_mu); int i = 0; while (i < 32 && beats[i].fn) i++; if (i < 32) beats[i] = (Beat){ arg(c, 0), P(void, 1), ++beat_ids }; if (i < 32 && P(u32, 2)) *P(u32, 2) = beat_ids; const bool start = i < 32 && !beat_run; beat_run |= start; pthread_cond_broadcast(&beat_cv); pthread_mutex_unlock(&beat_mu); if (i == 32) { o_release(P(void, 1)); return E_OUTOFMEMORY; } return start && !thread_start_host(beat_loop, NULL) ? E_OUTOFMEMORY : S_OK; }
F(MFRemovePeriodicCallback) { const u32 k = U32(0); void *ctx = NULL; bool hit = false; pthread_mutex_lock(&beat_mu); for (int i = 0; i < 32; i++) if (beats[i].fn && beats[i].key == k) { ctx = beats[i].ctx; beats[i].fn = 0; hit = true; } while (beat_now == k && k && !pthread_equal(beat_thread, pthread_self())) pthread_cond_wait(&beat_cv, &beat_mu); pthread_mutex_unlock(&beat_mu); o_release(ctx); return hit ? S_OK : MF_E(0x36D5); } // chờ lượt đang gọi xong
F(MFGetTimerPeriodicity) { if (!P(u32, 0)) return E_POINTER; *P(u32, 0) = 10; return S_OK; }
// MMCSS: không có dịch vụ ấy trên điện thoại, việc nâng ưu tiên do avrt làm. Ghi nhớ lớp đã xin để hỏi lại thì đúng
static struct { u32 q, task; i32 prio; u16 cls[32]; } mm[32]; static pthread_mutex_t mm_mu = PTHREAD_MUTEX_INITIALIZER; static u32 mm_ids = 1;
static u32 mm_set(u32 q, const u16 *cls, u32 *task, i32 prio) { pthread_mutex_lock(&mm_mu); int i = 0, k = -1; for (; i < 32; i++) if (mm[i].q == q) break; else if (!mm[i].q && k < 0) k = i; if (i == 32) i = k; if (i >= 0) { mm[i].q = q; mm[i].task = task && *task ? *task : mm_ids++; mm[i].prio = prio; size_t n = cls ? MIN(wlen(cls), 31) : 0; memcpy(mm[i].cls, cls, n * 2); mm[i].cls[n] = 0; if (task) *task = mm[i].task; } pthread_mutex_unlock(&mm_mu); return i < 0 ? E_OUTOFMEMORY : S_OK; }
static void mm_drop(u32 q) { pthread_mutex_lock(&mm_mu); for (int i = 0; i < 32; i++) if (mm[i].q == q) memset(&mm[i], 0, sizeof mm[i]); pthread_mutex_unlock(&mm_mu); }
static int mm_find(u32 q) { for (int i = 0; i < 32; i++) if (mm[i].q == q) return i; return -1; }
typedef struct { Obj1 o; u32 v; } Num; // con số đi kèm IMFAsyncResult
F(num_qi) { return qi1(c, NULL, NULL); }
static const ApiFn v_num[] = { f_num_qi, f_o_addref, f_o_free };
static u32 done_with(u32 v, void *cb, void *state, u32 status) { if (!cb) return E_POINTER; Num *n = obj1(sizeof *n, "VigilNum", v_num, COUNT(v_num)); if (!n) return E_OUTOFMEMORY; n->v = v; void *r = mf_result(n, cb, state, status); o_release(n); return r ? mf_job(r) : E_OUTOFMEMORY; }
static u32 result_num(void *r, u32 *v) { void *o = NULL; const u64 a = (u64)&o; if (!r) return E_POINTER; if (v && !com_call(r, 6, 1, &a) && o) { *v = ((Num *)o)->v; o_release(o); } return com_call(r, 4, 0, NULL); }
F(MFBeginRegisterWorkQueueWithMMCSS) { const u64 *a = arg_list(c, 0); u32 t = (u32)a[2]; const u32 e = mm_set((u32)a[0], (const u16 *)a[1], &t, 0); return e ? e : done_with(t, (void *)a[3], (void *)a[4], 0); }
F(MFBeginRegisterWorkQueueWithMMCSSEx) { const u64 *a = arg_list(c, 0); u32 t = (u32)a[2]; const u32 e = mm_set((u32)a[0], (const u16 *)a[1], &t, (i32)a[3]); return e ? e : done_with(t, (void *)a[4], (void *)a[5], 0); }
F(MFEndRegisterWorkQueueWithMMCSS) { return result_num(P(void, 0), P(u32, 1)); }
F(MFBeginUnregisterWorkQueueWithMMCSS) { mm_drop(U32(0)); return done_with(0, P(void, 1), P(void, 2), 0); }
F(MFEndUnregisterWorkQueueWithMMCSS) { return result_num(P(void, 0), NULL); }
F(MFGetWorkQueueMMCSSClass) { u32 *n = P(u32, 2); if (!n) return E_POINTER; pthread_mutex_lock(&mm_mu); const int i = mm_find(U32(0)); static const u16 z; const u16 *s = i < 0 ? &z : mm[i].cls; const u32 k = (u32)wlen(s) + 1; const bool fit = P(u16, 1) && *n >= k; if (fit) memcpy(P(u16, 1), s, k * 2); pthread_mutex_unlock(&mm_mu); *n = k; return fit ? S_OK : E_SMALL; }
F(MFGetWorkQueueMMCSSTaskId) { if (!P(u32, 1)) return E_POINTER; pthread_mutex_lock(&mm_mu); const int i = mm_find(U32(0)); *P(u32, 1) = i < 0 ? 0 : mm[i].task; pthread_mutex_unlock(&mm_mu); return S_OK; }
F(MFGetWorkQueueMMCSSPriority) { if (!P(i32, 1)) return E_POINTER; pthread_mutex_lock(&mm_mu); const int i = mm_find(U32(0)); *P(i32, 1) = i < 0 ? 0 : mm[i].prio; pthread_mutex_unlock(&mm_mu); return S_OK; }
F(MFRegisterPlatformWithMMCSS) { return P(u32, 1) ? mm_set(~0u, P(u16, 0), P(u32, 1), I32(2)) : E_POINTER; }
F(MFUnregisterPlatformFromMMCSS) { mm_drop(~0u); return S_OK; }
F(MFLockSharedWorkQueue) { if (!P(u32, 3)) return E_POINTER; const u32 e = P(u16, 0) && *P(u16, 0) ? mm_set(2, P(u16, 0), P(u32, 2), I32(1)) : S_OK; if (!e) *P(u32, 3) = 2; return e; } // MFASYNC_CALLBACK_QUEUE_RT
F(MFJoinWorkQueue) { if (!P(u64, 2)) return E_POINTER; *P(u64, 2) = 0; return arg(c, 1) ? S_OK : 0x80070006u; }

// ======== thiết bị chung, tệp, linh tinh ========

static pthread_mutex_t dm_mu = PTHREAD_MUTEX_INITIALIZER; static void *dm; static u32 dm_token, dm_locks;
F(MFLockDXGIDeviceManager) { if (!P(void *, 1)) return E_POINTER; u32 e = S_OK; pthread_mutex_lock(&dm_mu); if (!dm) e = (u32)CALL("mfplat", "MFCreateDXGIDeviceManager", (u64)&dm_token, (u64)&dm); if (!e) { dm_locks++; o_addref(dm); *P(void *, 1) = dm; if (P(u32, 0)) *P(u32, 0) = dm_token; } pthread_mutex_unlock(&dm_mu); return e; }
F(MFUnlockDXGIDeviceManager) { pthread_mutex_lock(&dm_mu); const bool on = dm_locks > 0; void *o = NULL; if (on && !--dm_locks) { o = dm; dm = NULL; } pthread_mutex_unlock(&dm_mu); o_release(o); return on ? S_OK : MF_E(0x36B2); }
F(MFCreateMFByteStreamOnStreamEx) { return CALL("mfplat", "MFCreateMFByteStreamOnStream", arg(c, 0), arg(c, 1)); }
F(MFCreateMFByteStreamWrapper) { if (!P(void, 0) || !P(void *, 1)) return E_POINTER; o_addref(P(void, 0)); *P(void *, 1) = P(void, 0); return S_OK; }
F(MFCreateTempFile) { // (quyền, cách mở, cờ, **ra): tự xoá khi đóng
    if (!P(void *, 3)) return E_POINTER;
    char h[1100]; static _Atomic u32 id; snprintf(h, sizeof h, "%s/Windows/Temp", vg_root); if (access(h, W_OK)) snprintf(h, sizeof h, "%s", vg_root); const size_t n = strlen(h); snprintf(h + n, sizeof h - n, "/mf%d_%u.tmp", (int)getpid(), atomic_fetch_add(&id, 1)); const u32 e = mf_file(3, 2, h, P(void *, 3)); if (!e) mf_file_temp(*P(void *, 3)); return e;
}
F(MFBeginCreateFile) { const u64 *a = arg_list(c, 0); if (!a[3] || !a[4]) return E_POINTER; if (a[6]) *(void **)a[6] = NULL; void *y = NULL; const u32 e = (u32)CALL("mfplat", "MFCreateFile", a[0], a[1], a[2], a[3], (u64)&y); void *r = mf_result(y, (void *)a[4], (void *)a[5], e); o_release(y); return r ? mf_job(r) : E_OUTOFMEMORY; } // (quyền, cách mở, cờ, đường dẫn, callback, trạng thái, **huỷ)
F(MFEndCreateFile) { void *r = P(void, 0); if (!r || !P(void *, 1)) return E_POINTER; *P(void *, 1) = NULL; const u32 e = com_call(r, 4, 0, NULL); if ((i32)e < 0) return e; const u64 a = arg(c, 1); return com_call(r, 6, 1, &a); }
F(MFCreatePathFromURL) { // file:///C:/a%20b -> C:\a b
    const u16 *u = P(u16, 0); if (!u || !P(void *, 1)) return E_POINTER; *P(void *, 1) = NULL; char s[4096]; w2a(u, -1, s, sizeof s); if (strncasecmp(s, "file:", 5)) return E_INVALIDARG; const char *p = s + 5; int k = 0; while (p[k] == '/') k++; p += k == 2 ? 0 : k; char o[4096]; size_t n = 0;
    for (; *p && n + 1 < sizeof o; p++) { unsigned v; if (*p == '%' && sscanf(p + 1, "%2x", &v) == 1 && p[1] && p[2]) { o[n++] = (char)v; p += 2; } else o[n++] = *p == '/' ? '\\' : *p; } o[n] = 0; const size_t w = a2w(o, -1, NULL, 0) + 1; u16 *q = proc_alloc(w * 2, false); if (!q) return E_OUTOFMEMORY; a2w(o, -1, q, w); *P(void *, 1) = q; return S_OK;
}
F(MFHeapAlloc) { return (u64)proc_alloc(arg(c, 0), U32(1) & 8); }
F(MFHeapFree) { if (P(void, 0)) proc_free(P(void, 0)); return 0; }
F(MFllMulDiv) { const i64 d = (i64)arg(c, 2); if (!d) return INT64_MAX; __int128 v = (__int128)(i64)arg(c, 0) * (i64)arg(c, 1) + (i64)arg(c, 3); v /= d; return v > INT64_MAX || v < INT64_MIN ? (u64)INT64_MAX : (u64)(i64)v; }
F(CreatePropertyStore) { GUID(IID_PS, 0x886d8eeb, 0x8cf2, 0x4446, { 0x8d, 0x02, 0xcd, 0xba, 0x1d, 0xbd, 0xcf, 0x99 }); return P(void *, 0) ? CALL("propsys", "PSCreateMemoryPropertyStore", (u64)&IID_PS, arg(c, 0)) : E_POINTER; }
F(MFCreateTransformActivate) { if (!P(void *, 0)) return E_POINTER; return (*P(void *, 0) = mf_activate()) ? S_OK : E_OUTOFMEMORY; }
F(MFTEnum2) { const u64 *a = arg_list(c, 0); return CALL("mfplat", "MFTEnumEx", a[0], a[1], a[2], a[3], a[5], a[6]); } // (loại, cờ, vào, ra, thuộc tính, *mảng, *số)
F(MFTGetInfo) { // (CLSID, *tên, *vào, *số vào, *ra, *số ra, *thuộc tính)
    const u64 *a = arg_list(c, 0); Guid id, cat; u32 maj; const u32 *l[2]; const u16 *name; if (!a[0]) return E_POINTER;
    for (int i = 0; mf_mft(i, &id, &cat, &maj, &l[0], &l[1], &name); i++) if (guid_eq(&id, (const Guid *)a[0])) {
        if (a[1]) { const size_t n = wlen(name) * 2 + 2; u16 *s = proc_alloc(n, false); if (!s) return E_OUTOFMEMORY; memcpy(s, name, n); *(u16 **)a[1] = s; }
        for (int k = 0; k < 2; k++) { u32 n = 0; while (n < 6 && l[k][n]) n++; if (a[3 + k * 2]) *(u32 *)a[3 + k * 2] = n; if (a[2 + k * 2]) { Guid *t = proc_alloc(n * 32, false); if (!t) return E_OUTOFMEMORY; for (u32 j = 0; j < n; j++) { t[j * 2] = sub_guid(maj); t[j * 2 + 1] = sub_guid(l[k][j]); } *(Guid **)a[2 + k * 2] = t; } }
        if (a[6]) *(void **)a[6] = mf_attrs();
        return S_OK;
    }
    return 0x80040154u;
}
F(MFTRegister) { return E_ACCESS; }                // ghi vào HKLM: Windows chỉ cho tiến trình quản trị. MFTRegisterLocal thì được
F(MFTUnregister) { return 0x80070002u; }
typedef struct { Obj1 o; struct { u32 type; Guid id; bool off; u16 *sel; } it[64]; u32 n; } Plug; static Plug *plug; static pthread_mutex_t plug_mu = PTHREAD_MUTEX_INITIALIZER;
F(g_qi) { return qi1(c, &IID_Plugin, NULL); }
F(g_release) { return MAX(atomic_fetch_sub(&P(Obj1, 0)->ref, 1) - 1, 1u); } // một bản chung cho cả tiến trình, không bao giờ mất
static u16 *dupw(const u16 *s, bool heap) { const size_t n = wlen(s) * 2 + 2; u16 *p = heap ? proc_alloc(n, false) : malloc(n); if (p) memcpy(p, s, n); return p; }
static bool samew(const u16 *a, const u16 *b) { const size_t n = wlen(a); return n == wlen(b) && !memcmp(a, b, n * 2); }
F(g_pref) { Plug *g = plug; if (!P(u16, 2) || !P(Guid, 3)) return E_POINTER; for (u32 i = 0; i < g->n; i++) if (g->it[i].sel && g->it[i].type == U32(1) && samew(g->it[i].sel, P(u16, 2))) { *P(Guid, 3) = g->it[i].id; return S_OK; } return 0x80070490u; }
F(g_prefat) { Plug *g = plug; u32 k = U32(2); if (!P(void *, 3) || !P(Guid, 4)) return E_POINTER; for (u32 i = 0; i < g->n; i++) if (g->it[i].sel && g->it[i].type == U32(1) && !k--) { *P(void *, 3) = dupw(g->it[i].sel, true); *P(Guid, 4) = g->it[i].id; return S_OK; } return 0x80070103u; }
F(g_setpref) { Plug *g = plug; const u16 *s = P(u16, 2); if (!s) return E_POINTER; pthread_mutex_lock(&plug_mu); u32 i = 0; while (i < g->n && !(g->it[i].sel && g->it[i].type == U32(1) && samew(g->it[i].sel, s))) i++; u32 e = S_OK; if (!P(Guid, 3)) { if (i < g->n) { free(g->it[i].sel); g->it[i] = g->it[--g->n]; } } else if (i == g->n && g->n == 64) e = E_OUTOFMEMORY; else { if (i == g->n) { g->n++; memset(&g->it[i], 0, sizeof g->it[i]); g->it[i].type = U32(1); g->it[i].sel = dupw(s, false); } g->it[i].id = *P(Guid, 3); } pthread_mutex_unlock(&plug_mu); return e; }
F(g_isoff) { Plug *g = plug; for (u32 i = 0; i < g->n; i++) if (g->it[i].off && g->it[i].type == U32(1) && guid_eq(&g->it[i].id, P(Guid, 2))) return S_OK; return 0x80070490u; }
F(g_offat) { Plug *g = plug; u32 k = U32(2); if (!P(Guid, 3)) return E_POINTER; for (u32 i = 0; i < g->n; i++) if (g->it[i].off && g->it[i].type == U32(1) && !k--) { *P(Guid, 3) = g->it[i].id; return S_OK; } return 0x80070103u; }
F(g_setoff) { Plug *g = plug; if (!P(Guid, 2)) return E_POINTER; pthread_mutex_lock(&plug_mu); u32 i = 0; while (i < g->n && !(g->it[i].off && g->it[i].type == U32(1) && guid_eq(&g->it[i].id, P(Guid, 2)))) i++; u32 e = S_OK; if (!U32(3)) { if (i < g->n) g->it[i] = g->it[--g->n]; } else if (i == g->n) { if (g->n == 64) e = E_OUTOFMEMORY; else { memset(&g->it[i], 0, sizeof g->it[i]); g->it[i].type = U32(1); g->it[i].id = *P(Guid, 2); g->it[i].off = true; g->n++; } } pthread_mutex_unlock(&plug_mu); return e; }
static const ApiFn v_plug[] = { f_g_qi, f_o_addref, f_g_release, f_g_pref, f_g_prefat, f_g_setpref, f_g_isoff, f_g_offat, f_g_setoff };
F(MFGetPluginControl) { if (!P(void *, 0)) return E_POINTER; pthread_mutex_lock(&plug_mu); if (!plug) plug = obj1(sizeof *plug, "IMFPluginControl", v_plug, COUNT(v_plug)); pthread_mutex_unlock(&plug_mu); if (!plug) return E_OUTOFMEMORY; atomic_fetch_add(&plug->o.ref, 1); *P(void *, 0) = plug; return S_OK; }

// ======== mf ========

static u32 strings(u8 *v, const u16 *const *s, u32 n) { if (!v) return E_POINTER; memset(v, 0, 24); u16 **l = proc_alloc(n * 8, true); if (!l) return E_OUTOFMEMORY; for (u32 i = 0; i < n; i++) if (!(l[i] = dupw(s[i], true))) return E_OUTOFMEMORY; *(u16 *)v = 0x101f; *(u32 *)(v + 8) = n; *(u16 ***)(v + 16) = l; return S_OK; } // VT_VECTOR | VT_LPWSTR
F(MFGetSupportedSchemes) { static const u16 *const s[] = { u"file:" }; return strings(P(u8, 0), s, COUNT(s)); }
F(MFGetSupportedMimeTypes) { static const u16 *const s[] = { u"video/mp4", u"audio/mp4", u"audio/mpeg", u"audio/wav", u"audio/x-wav", u"video/quicktime", u"video/avi", u"audio/aac" }; return strings(P(u8, 0), s, COUNT(s)); }
F(MFRequireProtectedEnvironment) { return P(void, 0) ? S_FALSE : E_POINTER; } // S_FALSE: không cần môi trường bảo vệ
F(MFCreateSimpleTypeHandler) { if (!P(void *, 0)) return E_POINTER; return (*P(void *, 0) = mf_handler(NULL)) ? S_OK : E_OUTOFMEMORY; }
F(MFCreateSequencerSegmentOffset) { u8 *v = P(u8, 2); if (!v) return E_POINTER; memset(v, 0, 24); struct { u32 seg, pad; i64 at; } *d = proc_alloc(16, true); if (!d) return E_OUTOFMEMORY; d->seg = U32(0); d->at = (i64)arg(c, 1); *(u16 *)v = 65; *(u32 *)(v + 8) = 16; *(void **)(v + 16) = d; return S_OK; } // VT_BLOB
F(qm_qi) { return qi1(c, &IID_Quality, NULL); }
static const ApiFn v_quality[] = { f_qm_qi, f_o_addref, f_o_free, f_ok, f_ok, f_ok, f_ok, f_ok, f_ok };
F(MFCreateStandardQualityManager) { if (!P(void *, 0)) return E_POINTER; return (*P(void *, 0) = obj1(sizeof(Obj1), "IMFQualityManager", v_quality, COUNT(v_quality))) ? S_OK : E_OUTOFMEMORY; } // máy phát tự bỏ khung trễ nên chỉ nghe tin
F(MFEnumDeviceSources) { if (!P(void, 0) || !P(void *, 1) || !P(u32, 2)) return E_POINTER; *P(void *, 1) = NULL; *P(u32, 2) = 0; return S_OK; } // không có máy quay, micro cho Windows
F(MFCreateDeviceSource) { if (P(void *, 1)) *P(void *, 1) = NULL; return MF_E(0xABE0); }                       // MF_E_NO_CAPTURE_DEVICES_AVAILABLE
F(MFTranscodeGetAudioOutputAvailableTypes) { if (P(void *, 3)) *P(void *, 3) = NULL; return MF_E(0xA412); }   // MF_E_TRANSCODE_NO_MATCHING_ENCODER: không có bộ mã hoá
F(no_encoder) { return 0x80040154u; }              // các đích ghi tệp cần bộ mã hoá, máy không có

// ======== quartz ========

static const char *am_text(u32 e) {
    switch (e) {
    case 0x80040200: return "An invalid media type was specified."; case 0x80040207: return "No media type is specified."; case 0x80040216: return "An object or name was not found."; case 0x80040217: return "No combination of intermediate filters could be found to make the connection.";
    case 0x80040218: return "No combination of filters could be found to render the stream."; case 0x80040227: return "The operation could not be performed because the filter is in the wrong state."; case 0x80040228: return "The operation could not be performed because the filters are not connected."; case 0x8004022F: return "The file is corrupt.";
    case 0x80040240: return "The media type of this file is not recognized."; case 0x80040241: return "Cannot play back the file: the format is not supported."; case 0x80040242: return "One of the streams in this movie is in an unsupported format."; case 0x80040256: return "No audio hardware is available, or the hardware is not responding.";
    case 0x80040265: return "The source filter for this file could not be loaded."; case 0x80070002: return "The system cannot find the file specified."; case 0x80004005: return "Unspecified error"; case 0x8007000E: return "Not enough memory resources are available to complete this operation."; case 0x80070057: return "The parameter is incorrect."; case 0x80004001: return "Not implemented"; case 0: return "The operation completed successfully.";
    }
    return NULL;
}
F(AMGetErrorTextA) { const char *s = am_text(U32(0)); if (!s || !P(char, 1) || U32(2) <= strlen(s)) return 0; strcpy(P(char, 1), s); return strlen(s); }
F(AMGetErrorTextW) { const char *s = am_text(U32(0)); if (!s || !P(u16, 1) || U32(2) <= strlen(s)) return 0; a2w(s, -1, P(u16, 1), U32(2)); return strlen(s); }
F(AmpFactorToDB) { const u32 a = U32(0); return (u32)(a ? (i32)(2000 * log10((double)a / 65536)) : -10000); } // 65536 là giữ nguyên; kết quả theo phần trăm của dB
F(DBToAmpFactor) { const i32 d = I32(0); return d <= -10000 ? 0 : (u32)(pow(10, d / 2000.) * 65536 + 0.5); }
F(DllGetClassObject) { return CALL("ole32", "CoGetClassObject", arg(c, 0), 1, 0, arg(c, 1), arg(c, 2)); }
F(no_unload) { return S_FALSE; }

#define E1(dll, n) { dll, #n, f_##n, NULL }
#define PL(n) E1("mfplat", n)
#define M(n) E1("mf", n)
#define NOENC(n) { "mf", n, f_no_encoder, NULL }
#define NI(dll, n) { dll, n, f_notimpl, NULL }
#define X(dll, n) { dll, #n, mfe_##n, NULL },
const Api api_media2[] = {
    MFE_LIST(X) { "mfplat", "MFGetService", mfe_MFGetService, NULL }, { "mfplat", "MFShutdownObject", mfe_MFShutdownObject, NULL },
    PL(MFInitMediaTypeFromMFVideoFormat), PL(MFCreateMFVideoFormatFromMFMediaType), PL(MFInitVideoFormat_RGB), PL(MFConvertColorInfoToDXVA), PL(MFCreateVideoMediaType), PL(MFCreateAudioMediaType), PL(MFCreateVideoMediaTypeFromSubtype), PL(MFInitMediaTypeFromVideoInfoHeader), PL(MFInitMediaTypeFromVideoInfoHeader2),
    PL(MFInitMediaTypeFromMPEG1VideoInfo), PL(MFInitMediaTypeFromMPEG2VideoInfo), PL(MFCreateVideoMediaTypeFromVideoInfoHeader), PL(MFInitAMMediaTypeFromMFMediaType), PL(MFCreateAMMediaTypeFromMFMediaType), PL(MFInitMediaTypeFromAMMediaType), PL(MFCreateMediaTypeFromRepresentation), PL(MFCompareFullToPartialMediaType),
    PL(MFGetAttributesAsBlobSize), PL(MFGetAttributesAsBlob), PL(MFInitAttributesFromBlob), PL(MFSerializeAttributesToStream), PL(MFDeserializeAttributesFromStream), PL(MFWrapMediaType), PL(MFUnwrapMediaType),
    PL(MFCreateDXGISurfaceBuffer), PL(MFCreateDXSurfaceBuffer), { "evr", "MFCreateDXSurfaceBuffer", f_MFCreateDXSurfaceBuffer, NULL }, PL(MFCreateVideoSampleAllocatorEx), PL(MFMapDX9FormatToDXGIFormat), PL(MFMapDXGIFormatToDX9Format), PL(MFGetPlaneSize), PL(MFCreateMediaBufferFromMediaType), PL(MFCreateLegacyMediaBufferOnMFMediaBuffer),
    PL(MFAllocateWorkQueueEx), PL(MFAllocateSerialWorkQueue), PL(MFScheduleWorkItem), PL(MFScheduleWorkItemEx), PL(MFPutWaitingWorkItem), PL(MFPutWorkItemEx2), PL(MFCancelWorkItem), PL(MFAddPeriodicCallback), PL(MFRemovePeriodicCallback), PL(MFGetTimerPeriodicity),
    PL(MFBeginRegisterWorkQueueWithMMCSS), PL(MFBeginRegisterWorkQueueWithMMCSSEx), PL(MFEndRegisterWorkQueueWithMMCSS), PL(MFBeginUnregisterWorkQueueWithMMCSS), PL(MFEndUnregisterWorkQueueWithMMCSS), PL(MFGetWorkQueueMMCSSClass), PL(MFGetWorkQueueMMCSSTaskId), PL(MFGetWorkQueueMMCSSPriority), PL(MFRegisterPlatformWithMMCSS), PL(MFUnregisterPlatformFromMMCSS),
    PL(MFLockSharedWorkQueue), PL(MFJoinWorkQueue), { "mfplat", "MFUnjoinWorkQueue", f_ok, NULL }, PL(MFLockDXGIDeviceManager), PL(MFUnlockDXGIDeviceManager), PL(MFCreateMFByteStreamOnStreamEx), PL(MFCreateMFByteStreamWrapper), PL(MFCreateTempFile), PL(MFBeginCreateFile), PL(MFEndCreateFile), { "mfplat", "MFCancelCreateFile", f_ok, NULL }, PL(MFCreatePathFromURL),
    PL(MFHeapAlloc), PL(MFHeapFree), PL(MFllMulDiv), PL(CreatePropertyStore), PL(MFCreateTransformActivate), PL(MFTEnum2), PL(MFTGetInfo), PL(MFTRegister), PL(MFTUnregister), PL(MFGetPluginControl),
    NI("mfplat", "MFRegisterLocalByteStreamHandler"), NI("mfplat", "MFRegisterLocalSchemeHandler"), NI("mfplat", "MFCreateTrackedSample"), NI("mfplat", "MFCreateD3D12SynchronizationObject"),
    M(MFGetSupportedSchemes), M(MFGetSupportedMimeTypes), M(MFRequireProtectedEnvironment), M(MFCreateSimpleTypeHandler), M(MFCreateSequencerSegmentOffset), M(MFCreateStandardQualityManager), M(MFEnumDeviceSources), M(MFCreateDeviceSource), M(MFTranscodeGetAudioOutputAvailableTypes),
    NOENC("MFCreate3GPMediaSink"), NOENC("MFCreateAC3MediaSink"), NOENC("MFCreateADTSMediaSink"), NOENC("MFCreateFMPEG4MediaSink"), NOENC("MFCreateMP3MediaSink"), NOENC("MFCreateMPEG4MediaSink"), { "mfreadwrite", "MFCreateSinkWriterFromMediaSink", f_no_encoder, NULL },
    NI("mf", "MFCreateAudioRenderer"), NI("mf", "MFCreateVideoRenderer"), NI("mf", "MFCreateSampleCopierMFT"), NI("mf", "MFCreateSampleGrabberSinkActivate"), NI("mf", "MFCreateSequencerSource"),
    E1("quartz", AMGetErrorTextA), E1("quartz", AMGetErrorTextW), E1("quartz", AmpFactorToDB), E1("quartz", DBToAmpFactor), E1("quartz", DllGetClassObject), { "quartz", "DllCanUnloadNow", f_no_unload, NULL }, { "quartz", "DllRegisterServer", f_ok, NULL }, { "quartz", "DllUnregisterServer", f_ok, NULL },
    { "mfmediaengine", "DllGetClassObject", f_DllGetClassObject, NULL }, { "mfmediaengine", "DllCanUnloadNow", f_no_unload, NULL },
    { 0 } };
