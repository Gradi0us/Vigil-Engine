// windowscodecs.dll: đọc và ghi PNG, JPEG, BMP, GIF, TIFF, ICO, DDS cho chương trình, cùng bộ đổi định dạng, co giãn, cắt, xoay.
// Ảnh được giải nén trọn vào bộ nhớ một lần theo định dạng gốc của tệp; mọi lớp nguồn ảnh (khung, bitmap, bộ đổi...) dùng chung một kiểu Src, phần tính nặng chỉ chạy khi có người lấy điểm ảnh.
#include "nt_ext.h"
#include <errno.h>
#include <math.h>
#include <strings.h>
#include <unistd.h>

#define M(cls, n) static u64 cls##_##n(__attribute__((unused)) Cpu *c)
#define LEN(a) ((int)(sizeof(a) / sizeof(*(a))))
#define E_NOTIMPL 0x80004001u
#define E_NOINTERFACE 0x80004002u
#define E_POINTER 0x80004003u
#define E_FAIL 0x80004005u
#define E_OUTOFMEMORY 0x8007000Eu
#define E_INVALIDARG 0x80070057u
#define WIC_WRONGSTATE 0x88982F04u
#define WIC_VALUEOUTOFRANGE 0x88982F05u
#define WIC_UNKNOWNIMAGE 0x88982F07u
#define WIC_NOTINITIALIZED 0x88982F0Cu
#define WIC_FRAMEMISSING 0x88982F62u
#define WIC_BADIMAGE 0x88982F60u
#define WIC_NOTHUMB 0x88982F44u
#define WIC_NOPALETTE 0x88982F45u
#define WIC_NOTFOUND 0x88982F50u
#define WIC_BADFORMAT 0x88982F80u
#define WIC_UNSUPPORTED 0x88982F81u
#define WIC_NOPROP 0x88982F40u
#define WIC_SMALLBUFFER 0x88982F8Cu
#define LIMIT_PX (1u << 28)

u8 *gui_inflate(const u8 *src, u64 n, u64 limit, u64 *out_n); // nt_gui.c: DEFLATE trần

// ==== COM ====
static const Guid IID_Unknown = { 0, 0, 0, { 0xc0, 0, 0, 0, 0, 0, 0, 0x46 } };
typedef struct Ob { u64 vt; _Atomic u32 ref; const Guid *ids; int idn; void (*fin)(void *); } Ob;
static void com_addref(void *o) { if (o) com_call(o, 1, 0, NULL); }
static void com_release(void *o) { if (o) com_call(o, 2, 0, NULL); }
static void *ob_new(size_t size, u64 vt, const Guid *ids, int idn, void (*fin)(void *)) { Ob *o = calloc(1, size); if (o) { o->vt = vt; atomic_init(&o->ref, 1); o->ids = ids; o->idn = idn; o->fin = fin; } return o; }
static u32 ob_qi(Ob *o, const Guid *iid, void **out) {
    if (!out) return E_POINTER;
    *out = NULL;
    if (!iid) return E_INVALIDARG;
    bool ok = guid_eq(iid, &IID_Unknown);
    for (int i = 0; i < o->idn && !ok; i++) ok = guid_eq(iid, &o->ids[i]);
    if (!ok) { log_api("wic: không có giao diện %08x", iid->a); return E_NOINTERFACE; }
    atomic_fetch_add(&o->ref, 1); *out = o;
    return 0;
}
static u32 ob_put(void *p) { Ob *o = p; if (!o) return 0; const u32 n = atomic_fetch_sub(&o->ref, 1) - 1; if (!n) { if (o->fin) o->fin(o); free(o); } return n; }
static void *ob_keep(void *p) { if (p) atomic_fetch_add(&((Ob *)p)->ref, 1); return p; }
M(o, QueryInterface) { return ob_qi(P(Ob, 0), P(Guid, 1), P(void *, 2)); }
M(o, AddRef) { return atomic_fetch_add(&P(Ob, 0)->ref, 1) + 1; }
M(o, Release) { return ob_put(P(Ob, 0)); }

// ==== định dạng điểm ảnh ====
enum { PK_INDEX, PK_GRAY, PK_RGB, PK_ALPHA, PK_PACKED, PK_CMYK, PK_NONE };
enum { PA_NONE, PA_YES, PA_PRE };
enum { PN_UINT, PN_FLOAT, PN_HALF };
typedef struct { Guid id; const char *name; u8 bpp, kind, ch, bits, bgr, alpha, num; } PixFmt; // ch: số kênh nằm trong bộ nhớ, kể cả kênh đệm
#define FIX(k) { 0x6fddc324, 0x4e03, 0x4bfe, { 0xb1, 0x85, 0x3d, 0x77, 0x76, 0x8d, 0xc9, k } }
enum { F_NONE, F_I1, F_I2, F_I4, F_I8, F_BW, F_G2, F_G4, F_G8, F_G16, F_A8, F_555, F_565, F_5551, F_BGR24, F_RGB24, F_BGR32, F_BGRA32, F_PBGRA32, F_RGB32, F_RGBA32, F_PRGBA32, F_GF32, F_RGB48, F_BGR48, F_RGB64, F_RGBA64, F_BGRA64, F_PRGBA64, F_PBGRA64, F_RGBF96, F_RGBAF, F_PRGBAF, F_RGBF128, F_RGBAH, F_PRGBAH, F_RGBH64, F_RGBH48, F_GH16, F_BGR101010, F_1010102, F_CMYK32, F_COUNT };
static const PixFmt fmts[F_COUNT] = {
    { FIX(0), "Don't care", 0, PK_NONE, 0, 0, 0, 0, 0 }, { FIX(1), "1bpp Indexed", 1, PK_INDEX, 1, 1, 0, 0, 0 }, { FIX(2), "2bpp Indexed", 2, PK_INDEX, 1, 2, 0, 0, 0 }, { FIX(3), "4bpp Indexed", 4, PK_INDEX, 1, 4, 0, 0, 0 }, { FIX(4), "8bpp Indexed", 8, PK_INDEX, 1, 8, 0, 0, 0 },
    { FIX(5), "Black and White", 1, PK_GRAY, 1, 1, 0, 0, 0 }, { FIX(6), "2bpp Gray", 2, PK_GRAY, 1, 2, 0, 0, 0 }, { FIX(7), "4bpp Gray", 4, PK_GRAY, 1, 4, 0, 0, 0 }, { FIX(8), "8bpp Gray", 8, PK_GRAY, 1, 8, 0, 0, 0 }, { FIX(0x0b), "16bpp Gray", 16, PK_GRAY, 1, 16, 0, 0, 0 },
    { { 0xe6cd0116, 0xeeba, 0x4161, { 0xaa, 0x85, 0x27, 0xdd, 0x9f, 0xb3, 0xa8, 0x95 } }, "8bpp Alpha", 8, PK_ALPHA, 1, 8, 0, 1, 0 }, { FIX(9), "16bpp BGR555", 16, PK_PACKED, 3, 5, 1, 0, 0 }, { FIX(0x0a), "16bpp BGR565", 16, PK_PACKED, 3, 5, 1, 0, 0 }, { { 0x05ec7c2b, 0xf1e6, 0x4961, { 0xad, 0x46, 0xe1, 0xcc, 0x81, 0x0a, 0x87, 0xd2 } }, "16bpp BGRA5551", 16, PK_PACKED, 4, 5, 1, 1, 0 },
    { FIX(0x0c), "24bpp BGR", 24, PK_RGB, 3, 8, 1, 0, 0 }, { FIX(0x0d), "24bpp RGB", 24, PK_RGB, 3, 8, 0, 0, 0 }, { FIX(0x0e), "32bpp BGR", 32, PK_RGB, 4, 8, 1, 0, 0 }, { FIX(0x0f), "32bpp BGRA", 32, PK_RGB, 4, 8, 1, 1, 0 }, { FIX(0x10), "32bpp PBGRA", 32, PK_RGB, 4, 8, 1, 2, 0 },
    { { 0xd98c6b95, 0x3efe, 0x47d6, { 0xbb, 0x25, 0xeb, 0x17, 0x48, 0xab, 0x0c, 0xf1 } }, "32bpp RGB", 32, PK_RGB, 4, 8, 0, 0, 0 }, { { 0xf5c7ad2d, 0x6a8d, 0x43dd, { 0xa7, 0xa8, 0xa2, 0x99, 0x35, 0x26, 0x1a, 0xe9 } }, "32bpp RGBA", 32, PK_RGB, 4, 8, 0, 1, 0 }, { { 0x3cc4a650, 0xa527, 0x4d37, { 0xa9, 0x16, 0x31, 0x42, 0xc7, 0xeb, 0xed, 0xba } }, "32bpp PRGBA", 32, PK_RGB, 4, 8, 0, 2, 0 }, { FIX(0x11), "32bpp GrayFloat", 32, PK_GRAY, 1, 32, 0, 0, PN_FLOAT },
    { FIX(0x15), "48bpp RGB", 48, PK_RGB, 3, 16, 0, 0, 0 }, { { 0xe605a384, 0xb468, 0x46ce, { 0xbb, 0x2e, 0x36, 0xf1, 0x80, 0xe6, 0x43, 0x13 } }, "48bpp BGR", 48, PK_RGB, 3, 16, 1, 0, 0 }, { { 0xa1182111, 0x186d, 0x4d42, { 0xbc, 0x6a, 0x9c, 0x83, 0x03, 0xa8, 0xdf, 0xf9 } }, "64bpp RGB", 64, PK_RGB, 4, 16, 0, 0, 0 }, { FIX(0x16), "64bpp RGBA", 64, PK_RGB, 4, 16, 0, 1, 0 }, { { 0x1562ff7c, 0xd352, 0x46f9, { 0x97, 0x9e, 0x42, 0x97, 0x6b, 0x79, 0x22, 0x46 } }, "64bpp BGRA", 64, PK_RGB, 4, 16, 1, 1, 0 },
    { FIX(0x17), "64bpp PRGBA", 64, PK_RGB, 4, 16, 0, 2, 0 }, { { 0x8c518e8e, 0xa4ec, 0x468b, { 0xae, 0x70, 0xc9, 0xa3, 0x5a, 0x9c, 0x55, 0x30 } }, "64bpp PBGRA", 64, PK_RGB, 4, 16, 1, 2, 0 }, { { 0xe3fed78f, 0xe8db, 0x4acf, { 0x84, 0xc1, 0xe9, 0x7f, 0x61, 0x36, 0xb3, 0x27 } }, "96bpp RGBFloat", 96, PK_RGB, 3, 32, 0, 0, PN_FLOAT }, { FIX(0x19), "128bpp RGBAFloat", 128, PK_RGB, 4, 32, 0, 1, PN_FLOAT }, { FIX(0x1a), "128bpp PRGBAFloat", 128, PK_RGB, 4, 32, 0, 2, PN_FLOAT }, { FIX(0x1b), "128bpp RGBFloat", 128, PK_RGB, 4, 32, 0, 0, PN_FLOAT },
    { FIX(0x3a), "64bpp RGBAHalf", 64, PK_RGB, 4, 16, 0, 1, PN_HALF }, { { 0x58ad26c2, 0xc623, 0x4d9d, { 0xb3, 0x20, 0x38, 0x7e, 0x49, 0xf8, 0xc4, 0x42 } }, "64bpp PRGBAHalf", 64, PK_RGB, 4, 16, 0, 2, PN_HALF }, { FIX(0x42), "64bpp RGBHalf", 64, PK_RGB, 4, 16, 0, 0, PN_HALF }, { FIX(0x3b), "48bpp RGBHalf", 48, PK_RGB, 3, 16, 0, 0, PN_HALF }, { FIX(0x3e), "16bpp GrayHalf", 16, PK_GRAY, 1, 16, 0, 0, PN_HALF },
    { FIX(0x14), "32bpp BGR101010", 32, PK_PACKED, 3, 10, 1, 0, 0 }, { { 0x25238d72, 0xfcf9, 0x4522, { 0xb5, 0x14, 0x55, 0x78, 0xe5, 0xad, 0x55, 0xe0 } }, "32bpp RGBA1010102", 32, PK_PACKED, 4, 10, 0, 1, 0 }, { FIX(0x1c), "32bpp CMYK", 32, PK_CMYK, 4, 8, 0, 0, 0 } };
static int fmt_of(const Guid *g) { for (int i = 0; g && i < F_COUNT; i++) if (guid_eq(g, &fmts[i].id)) return i; if (g) log_api("wic: định dạng lạ %08x..%02x", g->a, g->d[7]); return -1; }
static u32 row_bytes(int f, u32 w) { return (u32)(((u64)w * fmts[f].bpp + 7) / 8); }

static float half_to(u16 h) { const u32 e = h >> 10 & 31, m = h & 1023; const float v = e == 31 ? (m ? NAN : INFINITY) : e ? ldexpf((float)(m | 1024), (int)e - 25) : ldexpf((float)m, -24); return h >> 15 ? -v : v; }
static u16 half_of(float f) {
    u32 x; memcpy(&x, &f, 4); const u16 s = (u16)(x >> 16 & 0x8000); x &= 0x7fffffff;
    if (x > 0x7f800000) return s | 0x7e00;
    if (x >= 0x477ff000) return s | 0x7c00;
    if (x < 0x38800000) { float a; memcpy(&a, &x, 4); return s | (u16)lrintf(a * 16777216.f); }
    x += 0xfff + (x >> 13 & 1); return s | (u16)((x - 0x38000000) >> 13);
}
static float to_linear(float v) { return v <= .04045f ? v / 12.92f : powf((v + .055f) / 1.055f, 2.4f); }
static float to_srgb(float v) { return v <= 0 ? 0 : v <= .0031308f ? v * 12.92f : 1.055f * powf(v, 1 / 2.4f) - .055f; }
static u32 fix(float v, u32 top) { return v > 0 ? v < 1 ? (u32)(v * (float)top + .5f) : top : 0; }
static float lin8[256]; static pthread_once_t lin_once = PTHREAD_ONCE_INIT;
static void lin_make(void) { for (int i = 0; i < 256; i++) lin8[i] = to_linear((float)i / 255); }

typedef struct { int n; u32 c[256]; int type; } Pal; // 0xAARRGGBB
// Một hàng thành số thực, alpha chưa nhân; linear: kết quả ở dạng tuyến tính (kiểu float của WIC) hay sRGB
static void row_get(int f, const u8 *p, u32 n, const Pal *pal, bool linear, float (*o)[4]) {
    const PixFmt *t = &fmts[f]; const bool lin = t->num != PN_UINT;
    for (u32 i = 0; i < n; i++) {
        float v[4] = { 0, 0, 0, 1 };
        if (t->bits < 8 && t->kind != PK_PACKED) {
            const u32 bit = i * t->bits, k = p[bit / 8] >> (8 - t->bits - bit % 8) & ((1u << t->bits) - 1);
            if (t->kind == PK_INDEX) { const u32 q = pal && k < (u32)pal->n ? pal->c[k] : 0xff000000; for (int j = 0; j < 3; j++) v[j] = (float)(q >> (16 - j * 8) & 255) / 255; v[3] = (float)(q >> 24) / 255; }
            else v[0] = v[1] = v[2] = (float)k / (float)((1u << t->bits) - 1);
        } else if (t->kind == PK_INDEX) { const u32 q = pal && p[i] < pal->n ? pal->c[p[i]] : 0xff000000; for (int j = 0; j < 3; j++) v[j] = (float)(q >> (16 - j * 8) & 255) / 255; v[3] = (float)(q >> 24) / 255; }
        else if (t->kind == PK_ALPHA) v[3] = (float)p[i] / 255;
        else if (t->kind == PK_CMYK) { const u8 *q = p + i * 4; for (int j = 0; j < 3; j++) v[j] = (float)((255 - q[j]) * (255 - q[3])) / 65025; }
        else if (t->kind == PK_PACKED) {
            if (t->bpp == 16) { u16 q; memcpy(&q, p + i * 2, 2); if (f == F_565) v[0] = (float)(q >> 11) / 31, v[1] = (float)(q >> 5 & 63) / 63, v[2] = (float)(q & 31) / 31; else { v[0] = (float)(q >> 10 & 31) / 31; v[1] = (float)(q >> 5 & 31) / 31; v[2] = (float)(q & 31) / 31; if (f == F_5551) v[3] = (float)(q >> 15); } }
            else { u32 q; memcpy(&q, p + i * 4, 4); for (int j = 0; j < 3; j++) v[t->bgr ? 2 - j : j] = (float)(q >> (j * 10) & 1023) / 1023; if (t->alpha) v[3] = (float)(q >> 30) / 3; }
        } else {
            const u8 *q = p + (size_t)i * t->bpp / 8;
            for (int j = 0; j < t->ch; j++) {
                float x; if (j == 3 && !t->alpha) break;
                if (t->bits == 8) x = (float)q[j] / 255; else if (t->bits == 32) memcpy(&x, q + j * 4, 4); else { u16 h; memcpy(&h, q + j * 2, 2); x = t->num == PN_HALF ? half_to(h) : (float)h / 65535; }
                v[j < 3 && t->bgr ? 2 - j : j] = x;
            }
            if (t->ch == 1) v[1] = v[2] = v[0];
            if (t->alpha == PA_PRE) { if (v[3] > 0) for (int j = 0; j < 3; j++) { v[j] /= v[3]; if (!lin && v[j] > 1) v[j] = 1; } else v[0] = v[1] = v[2] = 0; }
        }
        if (lin != linear) for (int j = 0; j < 3; j++) v[j] = linear ? to_linear(v[j]) : to_srgb(v[j]);
        memcpy(o[i], v, 16);
    }
}
static int pal_near(const Pal *p, const float v[4], float cut) {
    int best = 0; float d = 1e9f;
    if (v[3] < cut) { for (int i = 0; i < p->n; i++) if (!(p->c[i] >> 24)) return i; }
    for (int i = 0; i < p->n && d > 0; i++) { float e = 0; for (int j = 0; j < 3; j++) { const float k = v[j] - (float)(p->c[i] >> (16 - j * 8) & 255) / 255; e += k * k; } const float a = v[3] - (float)(p->c[i] >> 24) / 255; e += a * a * 3; if (e < d) d = e, best = i; }
    return best;
}
static void row_put(int f, u8 *p, u32 n, const Pal *pal, float cut, float (*s)[4]) { // s đã ở đúng miền (tuyến tính hay sRGB) của định dạng đích
    const PixFmt *t = &fmts[f];
    for (u32 i = 0; i < n; i++) {
        float v[4]; memcpy(v, s[i], 16);
        if (t->kind == PK_INDEX || t->kind == PK_GRAY) {
            const float g = t->num ? .2126f * v[0] + .7152f * v[1] + .0722f * v[2] : .299f * v[0] + .587f * v[1] + .114f * v[2];
            if (t->bits == 32) { memcpy(p + i * 4, &g, 4); continue; }
            if (t->bits == 16) { const u16 h = t->num ? half_of(g) : (u16)fix(g, 65535); memcpy(p + i * 2, &h, 2); continue; }
            const u32 k = t->kind == PK_INDEX ? (u32)(pal ? pal_near(pal, v, cut) : 0) : fix(g, (1u << t->bits) - 1);
            if (t->bits == 8) p[i] = (u8)k; else { const u32 bit = i * t->bits, sh = 8 - t->bits - bit % 8; p[bit / 8] = (u8)((p[bit / 8] & ~(((1u << t->bits) - 1) << sh)) | k << sh); }
        } else if (t->kind == PK_ALPHA) p[i] = (u8)fix(v[3], 255);
        else if (t->kind == PK_CMYK) { const float k = 1 - fmaxf(v[0], fmaxf(v[1], v[2])); for (int j = 0; j < 3; j++) p[i * 4 + (u32)j] = (u8)fix(k < 1 ? (1 - v[j] - k) / (1 - k) : 0, 255); p[i * 4 + 3] = (u8)fix(k, 255); }
        else if (t->kind == PK_PACKED) {
            if (t->bpp == 16) { const u16 q = f == F_565 ? (u16)(fix(v[0], 31) << 11 | fix(v[1], 63) << 5 | fix(v[2], 31)) : (u16)(fix(v[0], 31) << 10 | fix(v[1], 31) << 5 | fix(v[2], 31) | (f == F_5551 && v[3] >= .5f ? 0x8000 : 0)); memcpy(p + i * 2, &q, 2); }
            else { u32 q = t->alpha ? fix(v[3], 3) << 30 : 3u << 30; for (int j = 0; j < 3; j++) q |= fix(v[t->bgr ? 2 - j : j], 1023) << (j * 10); memcpy(p + i * 4, &q, 4); }
        } else {
            u8 *q = p + (size_t)i * t->bpp / 8;
            if (t->alpha == PA_PRE) for (int j = 0; j < 3; j++) v[j] *= v[3];
            if (!t->alpha) v[3] = 1;
            for (int j = 0; j < t->ch; j++) { const float x = v[j < 3 && t->bgr ? 2 - j : j]; if (t->bits == 8) q[j] = (u8)fix(x, 255); else if (t->bits == 32) memcpy(q + j * 4, &x, 4); else { const u16 h = t->num == PN_HALF ? half_of(x) : (u16)fix(x, 65535); memcpy(q + j * 2, &h, 2); } }
        }
    }
}
static bool convert(int sf, const u8 *s, u32 sp, const Pal *pal, int df, u8 *d, u32 dp, const Pal *dpal, float cut, u32 w, u32 h) {
    const PixFmt *a = &fmts[sf], *b = &fmts[df];
    if (sf == df && a->kind != PK_INDEX) { for (u32 y = 0; y < h; y++) memcpy(d + (size_t)y * dp, s + (size_t)y * sp, row_bytes(sf, w)); return true; }
    if (a->kind == PK_RGB && b->kind == PK_RGB && a->bits == 8 && b->bits == 8 && a->alpha != PA_PRE) { // đường hay gặp nhất: chỉ đảo và chèn byte
        const u32 an = a->ch, bn = b->ch; const int r = a->bgr ? 2 : 0, R = b->bgr ? 2 : 0;
        for (u32 y = 0; y < h; y++) {
            const u8 *p = s + (size_t)y * sp; u8 *q = d + (size_t)y * dp;
            for (u32 x = 0; x < w; x++, p += an, q += bn) {
                const u32 al = a->alpha ? p[3] : 255;
                if (b->alpha == PA_PRE && al != 255) { q[R] = (u8)((p[r] * al + 127) / 255); q[1] = (u8)((p[1] * al + 127) / 255); q[2 - R] = (u8)((p[2 - r] * al + 127) / 255); }
                else { const u8 t0 = p[r], t1 = p[1], t2 = p[2 - r]; q[R] = t0; q[1] = t1; q[2 - R] = t2; }
                if (bn == 4) q[3] = b->alpha ? (u8)al : 255;
            }
        }
        return true;
    }
    float (*row)[4] = malloc((size_t)w * 16); if (!row) return false;
    for (u32 y = 0; y < h; y++) { row_get(sf, s + (size_t)y * sp, w, pal, b->num != PN_UINT, row); row_put(df, d + (size_t)y * dp, w, dpal, cut, row); }
    free(row);
    return true;
}

// ==== giải nén từng loại tệp ====
typedef struct { u32 w, h; int fmt; u8 *px; u32 pitch; Pal pal; double dpi_x, dpi_y; u16 left, top, delay; u8 disposal, trans; bool has_trans; } Pic;
typedef struct { int kind, n; Pic *pic; u32 gamma; int srgb; bool exif_srgb; u32 lw, lh; Pal pal; } Pics; // kind: vị trí trong bảng codecs
enum { C_BMP, C_PNG, C_JPEG, C_GIF, C_TIFF, C_ICO, C_DDS, C_COUNT };
typedef struct { const u8 *p; size_t n; } Span;
static u32 le16(const u8 *p) { return p[0] | (u32)p[1] << 8; }
static u32 le32(const u8 *p) { return le16(p) | le16(p + 2) << 16; }
static u32 be16(const u8 *p) { return (u32)p[0] << 8 | p[1]; }
static u32 be32(const u8 *p) { return be16(p) << 16 | be16(p + 2); }
static bool pic_make(Pic *o, u32 w, u32 h, int f) {
    if (!w || !h || w > 65535 || h > 65535 || (u64)w * h > LIMIT_PX) return false;
    o->w = w; o->h = h; o->fmt = f; o->pitch = (row_bytes(f, w) + 3) & ~3u; if (!o->dpi_x) o->dpi_x = o->dpi_y = 96;
    return (o->px = calloc(h, o->pitch)) != NULL;
}
static void pal_gray(Pal *p, int bits) { p->n = 1 << bits; for (int i = 0; i < p->n; i++) p->c[i] = 0xff000000u | (u32)(i * 255 / (p->n - 1)) * 0x10101u; }

static bool png_read(Span s, Pics *out) {
    if (s.n < 45 || memcmp(s.p + 12, "IHDR", 4)) return false;
    const u32 w = be32(s.p + 16), h = be32(s.p + 20); const int depth = s.p[24], kind = s.p[25]; const bool lace = s.p[28]; static const u8 chans[7] = { 1, 0, 3, 1, 2, 0, 4 };
    if (kind > 6 || !chans[kind] || !(depth == 1 || depth == 2 || depth == 4 || depth == 8 || depth == 16) || (kind == 3 && depth == 16) || (kind != 0 && kind != 3 && depth < 8) || s.p[28] > 1) return false;
    if (!(out->pic = calloc(1, sizeof(Pic)))) return false;
    Pic *o = out->pic; out->n = 1;
    int key[3] = { -1, -1, -1 }; size_t zn = 0; u8 *z = malloc(s.n); o->pal.n = 0;
    for (size_t at = 8; z && at + 12 <= s.n;) {
        const u32 len = be32(s.p + at); const u8 *t = s.p + at + 4, *d = t + 4;
        const u32 have = len > s.n - at - 12 ? (u32)(s.n - at - 12) : len;
        if (!memcmp(t, "IDAT", 4)) memcpy(z + zn, d, have), zn += have; // tệp cụt: dùng phần còn lại
        if (have < len) break;
        if (!memcmp(t, "PLTE", 4)) { for (u32 i = 0; i < len / 3 && i < 256; i++) o->pal.c[i] = 0xff000000u | (u32)d[i * 3] << 16 | (u32)d[i * 3 + 1] << 8 | d[i * 3 + 2]; o->pal.n = (int)(len / 3 < 256 ? len / 3 : 256); }
        else if (!memcmp(t, "tRNS", 4)) { if (kind == 3) for (u32 i = 0; i < len && i < 256; i++) o->pal.c[i] = (o->pal.c[i] & 0xffffff) | (u32)d[i] << 24; else if (kind == 0 && len >= 2) key[0] = (int)be16(d); else if (kind == 2 && len >= 6) for (int i = 0; i < 3; i++) key[i] = (int)be16(d + i * 2); }
        else if (!memcmp(t, "gAMA", 4) && len >= 4) out->gamma = be32(d);
        else if (!memcmp(t, "sRGB", 4) && len) out->srgb = d[0] + 1;
        else if (!memcmp(t, "pHYs", 4) && len >= 9 && d[8] == 1) o->dpi_x = be32(d) * .0254, o->dpi_y = be32(d + 4) * .0254;
        else if (!memcmp(t, "IEND", 4)) break;
        at += (size_t)len + 12;
    }
    const bool alpha = !(chans[kind] & 1) || key[0] >= 0;
    const int f = kind == 3 ? (depth == 1 ? F_I1 : depth == 2 ? F_I2 : depth == 4 ? F_I4 : F_I8) : alpha ? (depth == 16 ? F_RGBA64 : F_BGRA32) : kind == 0 ? (depth == 1 ? F_BW : depth == 2 ? F_G2 : depth == 4 ? F_G4 : depth == 8 ? F_G8 : F_G16) : depth == 16 ? F_RGB48 : F_BGR24;
    const int ch = chans[kind], bits = ch * depth, bpp = bits < 8 ? 1 : bits / 8; const u64 full = ((u64)w * (u64)bits + 7) / 8 + 1; u64 got = 0;
    const bool ok = z && zn > 6 && pic_make(o, w, h, f);
    u8 *raw = ok ? gui_inflate(z + 2, zn - 2, (full + 8) * (h + 8ull) * 2, &got) : NULL, *q = raw;
    free(z);
    if (!raw) return false;
    static const u8 x0[7] = { 0, 4, 0, 2, 0, 1, 0 }, y0[7] = { 0, 0, 4, 0, 2, 0, 1 }, xs[7] = { 8, 8, 4, 4, 2, 2, 1 }, ys[7] = { 8, 8, 8, 4, 4, 2, 2 };
    for (int pass = 0; pass < (lace ? 7 : 1); pass++) {
        const u32 sx = lace ? xs[pass] : 1, sy = lace ? ys[pass] : 1, ox = lace ? x0[pass] : 0, oy = lace ? y0[pass] : 0, pw = w > ox ? (w - ox + sx - 1) / sx : 0, ph = h > oy ? (h - oy + sy - 1) / sy : 0; const size_t row = ((size_t)pw * (size_t)bits + 7) / 8; const u8 *up = NULL;
        if (!pw) continue;
        for (u32 y = 0; y < ph; y++) {
            if ((u64)(q - raw) + row + 1 > got) { pass = 7; break; }
            const int ft = *q++;
            for (size_t i = 0; i < row; i++) {
                const int a = i >= (size_t)bpp ? q[i - (size_t)bpp] : 0, b = up ? up[i] : 0, e = up && i >= (size_t)bpp ? up[i - (size_t)bpp] : 0; int v = 0;
                if (ft == 1) v = a; else if (ft == 2) v = b; else if (ft == 3) v = (a + b) / 2;
                else if (ft == 4) { const int g = a + b - e, pa = abs(g - a), pb = abs(g - b), pc = abs(g - e); v = pa <= pb && pa <= pc ? a : pb <= pc ? b : e; }
                q[i] = (u8)(q[i] + v);
            }
            u8 *d = o->px + (size_t)(oy + y * sy) * o->pitch;
            if (!lace && (f == F_BW || (f >= F_I1 && f <= F_I8) || (f >= F_G2 && f <= F_G8))) memcpy(d, q, row);
            else for (u32 x = 0; x < pw; x++) {
                u32 v[4] = { 0, 0, 0, 0 }; const u32 X = ox + x * sx;
                for (int k = 0; k < ch; k++) { const size_t i = (size_t)x * (size_t)ch + (size_t)k; v[k] = depth == 8 ? q[i] : depth == 16 ? be16(q + i * 2) : q[i * (size_t)depth / 8] >> (8 - depth - (int)(i * (size_t)depth & 7)) & ((1u << depth) - 1); }
                if (depth < 8 && !alpha) { const u32 bit = X * (u32)depth; d[bit / 8] |= (u8)(v[0] << (8 - (u32)depth - bit % 8)); continue; }
                if (f == F_I8 || f == F_G8) { d[X] = (u8)v[0]; continue; }
                if (f == F_G16) { memcpy(d + X * 2, (u16[]){ (u16)v[0] }, 2); continue; }
                const u32 top = (1u << depth) - 1; u32 a = top; const bool hole = key[0] >= 0 && (int)v[0] == key[0] && (kind == 0 || ((int)v[1] == key[1] && (int)v[2] == key[2]));
                if (hole) a = 0; else if (!(ch & 1)) a = v[ch - 1];
                const u32 r = v[0], g = ch >= 3 ? v[1] : r, b = ch >= 3 ? v[2] : r;
                if (depth == 16) { const u16 k[4] = { (u16)r, (u16)g, (u16)b, (u16)a }; memcpy(d + X * (alpha ? 8 : 6), k, alpha ? 8 : 6); }
                else { u8 *e = d + X * (alpha ? 4 : 3); e[0] = (u8)(b * 255 / top); e[1] = (u8)(g * 255 / top); e[2] = (u8)(r * 255 / top); if (alpha) e[3] = (u8)(a * 255 / top); }
            }
            up = q; q += row;
        }
    }
    free(raw);
    return true;
}

// ---- JPEG: baseline và progressive, 8 bit ----
typedef struct { u8 size[256]; u8 val[256]; u16 code[17]; int first[17]; u32 max[18]; bool on; } JHuff; // tra theo độ dài
typedef struct { int id, h, v, tq, td, ta, pred, bw, bh, w, hh; i16 *co; u8 *px; } JComp;
typedef struct { const u8 *p, *end; u32 bits; int n; int eobrun; bool marker; JComp c[4]; int nc; u16 q[4][64]; JHuff ht[8]; u32 w, h; int hm, vm, restart; bool prog; } Jpg;
static const u8 zig[80] = { 0, 1, 8, 16, 9, 2, 3, 10, 17, 24, 32, 25, 18, 11, 4, 5, 12, 19, 26, 33, 40, 48, 41, 34, 27, 20, 13, 6, 7, 14, 21, 28, 35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23, 30, 37, 44, 51, 58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63,
    63, 63, 63, 63, 63, 63, 63, 63, 63, 63, 63, 63, 63, 63, 63, 63 };
static void jfill(Jpg *j) {
    while (j->n <= 24) {
        u32 b = 0;
        if (j->p < j->end && !j->marker) { b = *j->p++; if (b == 0xff) { u32 k = j->p < j->end ? *j->p : 0xd9; if (!k) j->p++; else { j->marker = true; j->p--; b = 0; } } }
        j->bits |= b << (24 - j->n); j->n += 8;
    }
}
static int jbits(Jpg *j, int k) { if (!k) return 0; if (j->n < k) jfill(j); const u32 v = j->bits >> (32 - k); j->bits <<= k; j->n -= k; return (int)v; }
static int jext(Jpg *j, int k) { const int v = jbits(j, k); return k && v < 1 << (k - 1) ? v - (1 << k) + 1 : v; }
static int jsym(Jpg *j, const JHuff *h) {
    if (j->n < 16) jfill(j);
    const u32 top = j->bits >> 16; int l = 1;
    while (l <= 16 && top >= h->max[l]) l++;
    if (l > 16) { j->bits <<= 1; j->n--; return 0; }
    const int i = h->first[l] + (int)((j->bits >> (32 - l)) - h->code[l]);
    j->bits <<= l; j->n -= l;
    return h->val[i & 255];
}
static void jblock(Jpg *j, JComp *c, i16 *b, int ss, int se, int ah, int al) {
    const JHuff *dc = &j->ht[c->td & 3], *ac = &j->ht[4 + (c->ta & 3)];
    if (!j->prog) {
        c->pred += jext(j, jsym(j, dc) & 15); b[0] = (i16)c->pred;
        for (int k = 1; k < 64;) { const int rs = jsym(j, ac), s = rs & 15; if (!s) { if (rs != 0xf0) break; k += 16; continue; } k += rs >> 4; b[zig[k & 79]] = (i16)jext(j, s); k++; }
        return;
    }
    if (!ss) { if (!ah) { c->pred += jext(j, jsym(j, dc) & 15); b[0] = (i16)(c->pred * (1 << al)); } else if (jbits(j, 1)) b[0] |= (i16)(1 << al); return; }
    if (!ah) {
        if (j->eobrun) { j->eobrun--; return; }
        for (int k = ss; k <= se;) { const int rs = jsym(j, ac), r = rs >> 4, s = rs & 15; if (!s) { if (r < 15) { j->eobrun = (1 << r) - 1 + jbits(j, r); break; } k += 16; continue; } k += r; b[zig[k & 79]] = (i16)(jext(j, s) * (1 << al)); k++; }
        return;
    }
    const i16 p1 = (i16)(1 << al), m1 = (i16)-p1; int k = ss;
#define REFINE(z) do { if (jbits(j, 1) && !(b[z] & p1)) b[z] = (i16)(b[z] + (b[z] >= 0 ? p1 : m1)); } while (0)
    if (!j->eobrun) for (; k <= se; k++) {
        const int rs = jsym(j, ac), s = rs & 15; int r = rs >> 4; i16 v = 0;
        if (s) v = jbits(j, 1) ? p1 : m1;
        else if (r < 15) { j->eobrun = (1 << r) + jbits(j, r); break; }
        for (; k <= se; k++) { const int z = zig[k]; if (b[z]) REFINE(z); else { if (!r--) { if (v) b[z] = v; break; } } }
    }
    if (j->eobrun) { for (; k <= se; k++) { const int z = zig[k]; if (b[z]) REFINE(z); } j->eobrun--; }
#undef REFINE
}
static void jidct(const i16 *b, const u16 *q, u8 *o, size_t pitch) {
    static float cs[8][8]; static _Atomic int ready;
    if (!atomic_load(&ready)) { for (int x = 0; x < 8; x++) for (int u = 0; u < 8; u++) cs[x][u] = (float)(cos((2 * x + 1) * u * M_PI / 16) * (u ? .5 : .35355339059327)); atomic_store(&ready, 1); }
    float t[64], r[64]; bool flat = true;
    for (int i = 1; i < 64 && flat; i++) flat = !b[i];
    if (flat) { const int v = (int)lrintf((float)(b[0] * q[0]) / 8) + 128; for (int y = 0; y < 8; y++) memset(o + (size_t)y * pitch, v < 0 ? 0 : v > 255 ? 255 : v, 8); return; }
    for (int y = 0; y < 8; y++) for (int x = 0; x < 8; x++) { float s = 0; for (int u = 0; u < 8; u++) s += cs[x][u] * (float)(b[y * 8 + u] * q[y * 8 + u]); t[y * 8 + x] = s; }
    memset(r, 0, sizeof r);
    for (int y = 0; y < 8; y++) for (int u = 0; u < 8; u++) { const float k = cs[y][u]; for (int x = 0; x < 8; x++) r[y * 8 + x] += k * t[u * 8 + x]; }
    for (int y = 0; y < 8; y++) for (int x = 0; x < 8; x++) { const int v = (int)lrintf(r[y * 8 + x]) + 128; o[(size_t)y * pitch + (size_t)x] = (u8)(v < 0 ? 0 : v > 255 ? 255 : v); }
}
static bool jscan(Jpg *j, const u8 *s, u32 len) {
    if (!len || s[0] < 1 || s[0] > j->nc || len < 4u + s[0] * 2u) return false;
    JComp *c[4]; const int n = s[0];
    for (int i = 0; i < n; i++) { c[i] = NULL; for (int k = 0; k < j->nc; k++) if (j->c[k].id == s[1 + i * 2]) c[i] = &j->c[k]; if (!c[i]) return false; c[i]->td = s[2 + i * 2] >> 4 & 3; c[i]->ta = s[2 + i * 2] & 3; }
    const int ss = j->prog ? s[1 + n * 2] : 0, se = j->prog ? s[2 + n * 2] : 63, ah = s[3 + n * 2] >> 4, al = s[3 + n * 2] & 15;
    if (ss > se || se > 63 || al > 13) return false;
    j->bits = 0; j->n = 0; j->eobrun = 0; j->marker = false;
    for (int i = 0; i < j->nc; i++) j->c[i].pred = 0;
    const int mx = n == 1 ? (c[0]->w + 7) / 8 : (int)((j->w + (u32)j->hm * 8 - 1) / ((u32)j->hm * 8)), my = n == 1 ? (c[0]->hh + 7) / 8 : (int)((j->h + (u32)j->vm * 8 - 1) / ((u32)j->vm * 8));
    int left = j->restart;
    for (int m = 0; m < mx * my; m++) {
        if (j->restart && !left--) {
            left = j->restart - 1; j->bits = 0; j->n = 0; j->eobrun = 0; j->marker = false;
            for (const u8 *p = j->p; p + 1 < j->end; p++) if (p[0] == 0xff && p[1]) { if (p[1] >= 0xd0 && p[1] <= 0xd7) j->p = p + 2; else if (p[1] == 0xff) continue; else return true; break; }
            for (int i = 0; i < j->nc; i++) j->c[i].pred = 0;
        }
        if (j->marker && j->n <= 0) { if (!j->restart) break; }
        if (n == 1) jblock(j, c[0], c[0]->co + ((size_t)(m / mx) * (size_t)c[0]->bw + (size_t)(m % mx)) * 64, ss, se, ah, al);
        else for (int i = 0; i < n; i++) for (int v = 0; v < c[i]->v; v++) for (int h = 0; h < c[i]->h; h++) jblock(j, c[i], c[i]->co + ((size_t)(m / mx * c[i]->v + v) * (size_t)c[i]->bw + (size_t)(m % mx * c[i]->h + h)) * 64, ss, se, ah, al);
    }
    return true;
}
static bool jpeg_read(Span s, Pics *out) {
    Jpg *j = calloc(1, sizeof *j); bool ok = false, sof = false; int adobe = -1; double dx = 96, dy = 96;
    if (!j) return false;
    j->p = s.p + 2; j->end = s.p + s.n;
    while (j->p + 4 <= j->end) {
        if (j->p[0] != 0xff) { j->p++; continue; }
        const u8 m = j->p[1]; if (m == 0xff || !m || (m >= 0xd0 && m <= 0xd8) || m == 1) { j->p += m == 0xff ? 1 : 2; continue; }
        if (m == 0xd9) break;
        u32 len = be16(j->p + 2); const u8 *d = j->p + 4;
        if (len < 2 || len - 2 > (size_t)(j->end - d)) break;
        len -= 2; j->p = d + len;
        if (m == 0xdb) for (u32 at = 0; at < len;) { const int w = d[at] >> 4, t = d[at] & 3; if (at + 1 + (w ? 128u : 64u) > len) break; at++; for (int i = 0; i < 64; i++) j->q[t][zig[i]] = (u16)(w ? be16(d + at + i * 2) : d[at + (u32)i]); at += w ? 128 : 64; }
        else if (m == 0xc4) for (u32 at = 0; at + 17 <= len;) {
            JHuff *h = &j->ht[(d[at] >> 4 & 1) * 4 + (d[at] & 3)]; int total = 0, code = 0; const u8 *cnt = d + at + 1; for (int i = 0; i < 16; i++) total += cnt[i];
            if (total > 256 || at + 17 + (u32)total > len) break;
            memcpy(h->val, cnt + 16, (size_t)total);
            for (int l = 1, k = 0; l <= 16; l++) { h->first[l] = k; h->code[l] = (u16)code; k += cnt[l - 1]; code += cnt[l - 1]; h->max[l] = cnt[l - 1] ? (u32)code << (16 - l) : 0; if (!cnt[l - 1]) h->max[l] = (u32)code << (16 - l); code <<= 1; }
            h->on = true; at += 17 + (u32)total;
        } else if (m == 0xc0 || m == 0xc1 || m == 0xc2) {
            if (sof || len < 6 || d[0] != 8 || d[5] < 1 || d[5] > 4 || len < 6u + d[5] * 3u) break;
            sof = true; j->prog = m == 0xc2; j->h = be16(d + 1); j->w = be16(d + 3); j->nc = d[5]; j->hm = j->vm = 1;
            if (!j->w || !j->h || (u64)j->w * j->h > LIMIT_PX) break;
            bool bad = false;
            for (int i = 0; i < j->nc; i++) { JComp *c = &j->c[i]; c->id = d[6 + i * 3]; c->h = d[7 + i * 3] >> 4; c->v = d[7 + i * 3] & 15; c->tq = d[8 + i * 3] & 3; if (!c->h || !c->v || c->h > 4 || c->v > 4) { bad = true; break; } if (c->h > j->hm) j->hm = c->h; if (c->v > j->vm) j->vm = c->v; }
            if (bad) break;
            const int mx = (int)((j->w + (u32)j->hm * 8 - 1) / ((u32)j->hm * 8)), my = (int)((j->h + (u32)j->vm * 8 - 1) / ((u32)j->vm * 8));
            for (int i = 0; i < j->nc; i++) { JComp *c = &j->c[i]; c->bw = mx * c->h; c->bh = my * c->v; c->w = (int)((j->w * (u32)c->h + (u32)j->hm - 1) / (u32)j->hm); c->hh = (int)((j->h * (u32)c->v + (u32)j->vm - 1) / (u32)j->vm); if (!(c->co = calloc((size_t)c->bw * (size_t)c->bh, 128))) bad = true; }
            if (bad) break;
        } else if (m > 0xc2 && m < 0xd0 && m != 0xc8 && m != 0xcc) break; // nén số học, không mất mát: không hỗ trợ
        else if (m == 0xdd && len >= 2) j->restart = (int)be16(d);
        else if (m == 0xe0 && len >= 12 && !memcmp(d, "JFIF", 5)) { const double k = d[7] == 2 ? 2.54 : 1; if (d[7] && be16(d + 8) && be16(d + 10)) dx = be16(d + 8) * k, dy = be16(d + 10) * k; }
        else if (m == 0xe1 && len > 14 && !memcmp(d, "Exif", 5)) out->exif_srgb = true;
        else if (m == 0xee && len >= 12 && !memcmp(d, "Adobe", 5)) adobe = d[11];
        else if (m == 0xda) { if (!sof || !jscan(j, d, len)) break; ok = true; if (!j->marker && j->n >= 8) { while (j->p > d + len && j->n >= 8) j->p--, j->n -= 8; } }
    }
    if (ok) {
        if (!(out->pic = calloc(1, sizeof(Pic)))) ok = false;
        else {
            Pic *o = out->pic; out->n = 1; o->dpi_x = dx; o->dpi_y = dy;
            ok = pic_make(o, j->w, j->h, j->nc == 1 ? F_G8 : j->nc == 4 ? F_CMYK32 : F_BGR24);
            for (int i = 0; ok && i < j->nc; i++) {
                JComp *c = &j->c[i]; const size_t pt = (size_t)c->bw * 8;
                if (!(c->px = malloc(pt * (size_t)c->bh * 8))) { ok = false; break; }
                for (int y = 0; y < c->bh; y++) for (int x = 0; x < c->bw; x++) jidct(c->co + ((size_t)y * (size_t)c->bw + (size_t)x) * 64, j->q[c->tq], c->px + ((size_t)y * pt + (size_t)x) * 8, pt);
            }
            u8 *line = ok ? malloc((size_t)j->w * 4) : NULL; ok = line != NULL;
            for (u32 y = 0; ok && y < j->h; y++) {
                for (int i = 0; i < j->nc; i++) { // phóng kênh màu nhỏ lên, nội suy giữa tâm các điểm
                    const JComp *c = &j->c[i]; const size_t pt = (size_t)c->bw * 8;
                    if (c->h == j->hm && c->v == j->vm) { const u8 *r = c->px + (size_t)y * pt; for (u32 x = 0; x < j->w; x++) line[x * 4 + (u32)i] = r[x]; continue; }
                    const int fy = (int)((2 * y + 1) * (u32)c->v * 128 / (u32)j->vm) - 128, y0 = fy < 0 ? 0 : fy >> 8, y1 = y0 + 1 < c->hh ? y0 + 1 : c->hh - 1, ty = fy < 0 ? 0 : fy & 255; const u8 *a = c->px + (size_t)(y0 < c->hh ? y0 : c->hh - 1) * pt, *b = c->px + (size_t)y1 * pt;
                    for (u32 x = 0; x < j->w; x++) {
                        const int fx = (int)((2 * x + 1) * (u32)c->h * 128 / (u32)j->hm) - 128, x0 = fx < 0 ? 0 : fx >> 8, x1 = x0 + 1 < c->w ? x0 + 1 : c->w - 1, tx = fx < 0 ? 0 : fx & 255;
                        line[x * 4 + (u32)i] = (u8)(((a[x0] * (256 - tx) + a[x1] * tx) * (256 - ty) + (b[x0] * (256 - tx) + b[x1] * tx) * ty + 32768) >> 16);
                    }
                }
                u8 *d = o->px + (size_t)y * o->pitch;
                if (j->nc == 1) { for (u32 x = 0; x < j->w; x++) d[x] = line[x * 4]; continue; }
                const bool ycc = j->nc == 4 ? adobe == 2 : adobe != 0 && !(adobe < 0 && j->c[0].id == 'R' && j->c[1].id == 'G');
                for (u32 x = 0; x < j->w; x++) {
                    const u8 *l = line + x * 4; float r = l[0], g = l[1], b = l[2];
                    if (ycc && j->nc >= 3) { const float Y = l[0], cb = (float)l[1] - 128, cr = (float)l[2] - 128; r = Y + 1.402f * cr; g = Y - .344136f * cb - .714136f * cr; b = Y + 1.772f * cb; }
#define CLIP(v) (u8)((v) <= 0 ? 0 : (v) >= 255 ? 255 : (v) + .5f)
                    if (j->nc == 4) { u8 *e = d + x * 4; e[0] = CLIP(r); e[1] = CLIP(g); e[2] = CLIP(b); e[3] = l[3]; if (adobe >= 0) { for (int k = 0; k < 4; k++) e[k] = (u8)(255 - e[k]); } }
                    else { u8 *e = d + x * 3; e[0] = CLIP(b); e[1] = CLIP(g); e[2] = CLIP(r); }
                }
            }
            free(line);
        }
    }
    for (int i = 0; i < 4; i++) { free(j->c[i].co); free(j->c[i].px); }
    free(j);
    return ok;
}

// ---- BMP: DIB kèm hoặc không kèm đầu tệp ----
static u32 mask_get(u32 v, u32 m) { if (!m) return 0; const int sh = __builtin_ctz(m); return (u32)((u64)((v & m) >> sh) * 255 / (m >> sh)); }
static bool dib_read(Span s, size_t bits_at, Pic *o, bool icon) { // s: từ BITMAPINFOHEADER
    if (s.n < 12) return false;
    const u32 hs = le32(s.p); const bool core = hs == 12;
    if (hs > s.n || (!core && hs < 40)) return false;
    const u32 w = core ? le16(s.p + 4) : le32(s.p + 4); i32 hh = core ? (i32)(i16)le16(s.p + 6) : (i32)le32(s.p + 8); const int bpp = (int)le16(s.p + (core ? 10 : 14)); u32 comp = core ? 0 : le32(s.p + 16), used = core ? 0 : le32(s.p + 32);
    const bool down = hh < 0; u32 h = (u32)(down ? -(i64)hh : hh); if (icon) h /= 2;
    if (!core && !o->dpi_x && le32(s.p + 24) && le32(s.p + 28)) o->dpi_x = (i32)le32(s.p + 24) * .0254, o->dpi_y = (i32)le32(s.p + 28) * .0254;
    u32 mask[4] = { 0, 0, 0, 0 }; size_t at = hs;
    if (comp == 3 || comp == 6) { const size_t q = 40; if (s.n < q + 16) return false; for (int i = 0; i < (hs >= 56 || comp == 6 ? 4 : 3); i++) mask[i] = le32(s.p + q + (size_t)i * 4); if (hs == 40) at += comp == 6 ? 16 : 12; }
    else if (bpp == 16) mask[0] = 0x7c00, mask[1] = 0x3e0, mask[2] = 0x1f;
    if (!(bpp == 1 || bpp == 4 || bpp == 8 || bpp == 16 || bpp == 24 || bpp == 32)) return false;
    if (bpp <= 8) { const u32 n = used && used <= 1u << bpp ? used : 1u << bpp, e = core ? 3 : 4; o->pal.n = (int)n; for (u32 i = 0; i < n && at + (i + 1) * e <= s.n; i++) { const u8 *c = s.p + at + i * e; o->pal.c[i] = 0xff000000u | (u32)c[2] << 16 | (u32)c[1] << 8 | c[0]; } at += (size_t)n * e; }
    if (bits_at) at = bits_at;
    int f = bpp == 1 ? F_I1 : bpp == 4 ? F_I4 : bpp == 8 ? F_I8 : bpp == 24 ? F_BGR24 : bpp == 32 ? F_BGR32 : F_555;
    if (bpp == 16 && mask[1] == 0x7e0) f = F_565; else if (bpp == 16 && mask[0] != 0x7c00) f = F_BGRA32;
    if (bpp == 32 && mask[3]) f = F_BGRA32;
    if (icon) f = F_BGRA32;
    if (comp == 1 || comp == 2) f = F_I8;
    if (at > s.n || !pic_make(o, w, h, f)) return false;
    if (comp == 1 || comp == 2) { // RLE8, RLE4
        const u8 *p = s.p + at, *e = s.p + s.n; u32 x = 0, y = 0;
#define DOT(v) do { if (x < w && y < h) o->px[(size_t)(h - 1 - y) * o->pitch + x] = (u8)(v); x++; } while (0)
        while (p + 2 <= e) {
            const u32 n = p[0], v = p[1]; p += 2;
            if (n) { for (u32 i = 0; i < n; i++) DOT(comp == 1 ? v : i & 1 ? v & 15 : v >> 4); }
            else if (v == 0) x = 0, y++; else if (v == 1) break; else if (v == 2) { if (p + 2 > e) break; x += p[0]; y += p[1]; p += 2; }
            else { const u32 bytes = comp == 1 ? v : (v + 1) / 2; if (bytes > (size_t)(e - p)) break; for (u32 i = 0; i < v; i++) DOT(comp == 1 ? p[i] : i & 1 ? p[i / 2] & 15 : p[i / 2] >> 4); p += (bytes + 1) & ~1u; }
        }
#undef DOT
        return true;
    }
    const size_t row = (((size_t)w * (size_t)bpp + 31) / 32) * 4; bool any = false;
    for (u32 y = 0; y < h; y++) {
        const size_t q = at + (size_t)(down ? y : h - 1 - y) * row; if (q + ((size_t)w * (size_t)bpp + 7) / 8 > s.n) continue;
        const u8 *p = s.p + q; u8 *d = o->px + (size_t)y * o->pitch;
        if (!icon && f != F_BGRA32 && !(bpp == 32 && comp == 3 && mask[0] != 0xff0000)) { memcpy(d, p, row_bytes(f, w)); continue; }
        for (u32 x = 0; x < w; x++) {
            u32 v;
            if (bpp <= 8) v = o->pal.c[p[x * (u32)bpp / 8] >> (8 - (u32)bpp - x * (u32)bpp % 8) & ((1u << bpp) - 1)];
            else if (bpp == 24) v = 0xff000000u | p[x * 3] | (u32)p[x * 3 + 1] << 8 | (u32)p[x * 3 + 2] << 16;
            else { const u32 k = bpp == 16 ? le16(p + x * 2) : le32(p + x * 4); if (!mask[0]) v = k; else v = (mask[3] ? mask_get(k, mask[3]) : 255) << 24 | mask_get(k, mask[0]) << 16 | mask_get(k, mask[1]) << 8 | mask_get(k, mask[2]); if (icon && k >> 24) any = true; }
            memcpy(d + x * 4, &v, 4);
        }
    }
    if (icon) { // mặt nạ AND nằm ngay sau; ảnh 32 bit có alpha thì alpha là chính
        const size_t mk = at + row * h, mr = ((size_t)w + 31) / 32 * 4;
        for (u32 y = 0; y < h && !any; y++) for (u32 x = 0; x < w; x++) { const size_t q = mk + (size_t)(h - 1 - y) * mr + x / 8; u8 *d = o->px + (size_t)y * o->pitch + x * 4; d[3] = q < s.n && s.p[q] >> (7 - x % 8) & 1 ? 0 : 255; }
        o->pal.n = 0;
    }
    return true;
}
static bool bmp_read(Span s, Pics *out) {
    if (s.n < 26 || !(out->pic = calloc(1, sizeof(Pic)))) return false;
    out->n = 1; const u32 at = le32(s.p + 10);
    return dib_read((Span){ s.p + 14, s.n - 14 }, at > 14 && at < s.n ? at - 14 : 0, out->pic, false);
}
static bool png_sig(const u8 *p, size_t n) { return n >= 8 && !memcmp(p, "\x89PNG\r\n\x1a\n", 8); }
static bool ico_read(Span s, Pics *out) {
    const u32 n = le16(s.p + 4); if (!n || n > 1024 || s.n < 6 + n * 16ull || !(out->pic = calloc(n, sizeof(Pic)))) return false;
    for (u32 i = 0; i < n; i++) {
        const u8 *e = s.p + 6 + i * 16; const u32 len = le32(e + 8), at = le32(e + 12); Pic *o = &out->pic[out->n];
        if (at >= s.n || len > s.n - at) continue;
        if (png_sig(s.p + at, len)) { Pics t = { 0 }; if (png_read((Span){ s.p + at, len }, &t) && t.pic->px) { u32 k = 0; Pic *q = t.pic; if (pic_make(o, q->w, q->h, F_BGRA32) && convert(q->fmt, q->px, q->pitch, &q->pal, F_BGRA32, o->px, o->pitch, NULL, 0, q->w, q->h)) k = 1; out->n += (int)k; } if (t.pic) free(t.pic->px); free(t.pic); }
        else if (dib_read((Span){ s.p + at, len }, 0, o, true)) out->n++; else { free(o->px); o->px = NULL; }
    }
    return out->n > 0;
}

// ---- GIF ----
static bool gif_read(Span s, Pics *out) {
    if (s.n < 13) return false;
    size_t at = 13; const u8 *p = s.p; out->lw = le16(p + 6); out->lh = le16(p + 8); const bool global = p[10] & 0x80; int cap = 0;
    if (global) { out->pal.n = 2 << (p[10] & 7); if (at + (size_t)out->pal.n * 3 > s.n) return false; for (int i = 0; i < out->pal.n; i++) out->pal.c[i] = 0xff000000u | (u32)p[at + (size_t)i * 3] << 16 | (u32)p[at + (size_t)i * 3 + 1] << 8 | p[at + (size_t)i * 3 + 2]; at += (size_t)out->pal.n * 3; }
    Pic next = { 0 }; u16 *prefix = malloc(4096 * 2); u8 *suffix = malloc(4096 * 3), *stack = suffix ? suffix + 4096 : NULL;
    while (prefix && suffix && at < s.n) {
        const u8 k = p[at++];
        if (k == 0x21 && at + 1 < s.n) {
            const u8 label = p[at++];
            if (label == 0xf9 && at + 5 < s.n && p[at] >= 4) { next.disposal = p[at + 1] >> 2 & 7; next.has_trans = p[at + 1] & 1; next.delay = (u16)le16(p + at + 2); next.trans = p[at + 4]; }
            while (at < s.n && p[at]) at += p[at] + 1u;
            at++;
        } else if (k == 0x2c && at + 9 < s.n) {
            if (out->n == cap) { cap = cap ? cap * 2 : 4; Pic *q = realloc(out->pic, (size_t)cap * sizeof *q); if (!q) break; out->pic = q; }
            Pic *o = &out->pic[out->n]; *o = next; memset(&next, 0, sizeof next); o->px = NULL;
            const u32 w = le16(p + at + 4), h = le16(p + at + 6); const u8 fl = p[at + 8]; o->left = (u16)le16(p + at); o->top = (u16)le16(p + at + 2); at += 9; o->pal = out->pal;
            if (fl & 0x80) { const int n = 2 << (fl & 7); if (at + (size_t)n * 3 > s.n) break; o->pal.n = n; for (int i = 0; i < n; i++) o->pal.c[i] = 0xff000000u | (u32)p[at + (size_t)i * 3] << 16 | (u32)p[at + (size_t)i * 3 + 1] << 8 | p[at + (size_t)i * 3 + 2]; at += (size_t)n * 3; }
            if (o->has_trans && o->trans < o->pal.n) o->pal.c[o->trans] = 0;
            if (at >= s.n || !pic_make(o, w, h, F_I8)) break;
            out->n++;
            const int min = p[at++]; if (min < 1 || min > 8) break;
            int size = min + 1, clear = 1 << min, avail = clear + 2, old = -1, sp = 0; u8 first = 0; u32 acc = 0; int bits = 0; u32 x = 0, y = 0, pass = 0; const bool lace = fl & 0x40; bool done = false;
            for (int i = 0; i < clear; i++) prefix[i] = 0xffff, suffix[i] = (u8)i;
            static const u8 st[4] = { 0, 4, 2, 1 }, dy[4] = { 8, 8, 4, 2 };
            while (at < s.n && p[at]) {
                const u32 len = p[at++];
                for (u32 i = 0; i < len && at + i < s.n && !done; i++) {
                    acc |= (u32)p[at + i] << bits; bits += 8;
                    while (bits >= size && !done) {
                        int code = (int)(acc & ((1u << size) - 1)); acc >>= size; bits -= size;
                        if (code == clear) { size = min + 1; avail = clear + 2; old = -1; continue; }
                        if (code == clear + 1) { done = true; break; }
                        if (code > avail || (old < 0 && code >= clear)) { done = true; break; }
                        const int in = code;
                        if (old < 0) { first = (u8)code; stack[sp++] = first; }
                        else {
                            if (code == avail) { stack[sp++] = first; code = old; }
                            while (code >= clear && sp < 8190) { stack[sp++] = suffix[code]; code = prefix[code]; }
                            first = suffix[code & 4095]; stack[sp++] = first;
                            if (avail < 4096) { prefix[avail] = (u16)old; suffix[avail] = first; if (++avail == 1 << size && size < 12) size++; }
                        }
                        old = in;
                        while (sp) { const u8 v = stack[--sp]; if (y < h) o->px[(size_t)y * o->pitch + x] = v; if (++x == w) { x = 0; if (!lace) y++; else { y += dy[pass]; while (y >= h && pass < 3) y = st[++pass]; } } }
                    }
                }
                at += len;
            }
            at++;
        } else if (k == 0x3b) break;
    }
    free(prefix); free(suffix);
    return out->n > 0;
}

// ---- TIFF ----
typedef struct { Span s; bool be; } Tif;
static u32 t16(const Tif *t, size_t at) { return at + 2 <= t->s.n ? t->be ? be16(t->s.p + at) : le16(t->s.p + at) : 0; }
static u32 t32(const Tif *t, size_t at) { return at + 4 <= t->s.n ? t->be ? be32(t->s.p + at) : le32(t->s.p + at) : 0; }
static u32 tval(const Tif *t, size_t e, u32 i) { const u32 type = t16(t, e + 2), n = t32(t, e + 4), sz = type == 3 ? 2 : type == 4 ? 4 : 1; const size_t at = (u64)n * sz <= 4 ? e + 8 : t32(t, e + 8); if (i >= n) return 0; return type == 3 ? t16(t, at + (size_t)i * 2) : type == 4 ? t32(t, at + (size_t)i * 4) : at + i < t->s.n ? t->s.p[at + i] : 0; }
static size_t tiff_unpack(int comp, const u8 *p, size_t n, u8 *o, size_t cap) {
    if (comp == 1) { n = n < cap ? n : cap; memcpy(o, p, n); return n; }
    if (comp == 8 || comp == 32946) { u64 got = 0; u8 *z = n > 2 ? gui_inflate(p + 2, n - 2, cap + 1024, &got) : NULL; if (!z) return 0; const size_t k = got < cap ? got : cap; memcpy(o, z, k); free(z); return k; }
    size_t at = 0;
    if (comp == 32773) { for (size_t i = 0; i < n && at < cap;) { const int k = (int8_t)p[i++]; if (k >= 0) { for (int j = 0; j <= k && i < n && at < cap; j++) o[at++] = p[i++]; } else if (k != -128 && i < n) { for (int j = 0; j < 1 - k && at < cap; j++) o[at++] = p[i]; i++; } } return at; }
    if (comp != 5) return 0;
    u32 *tab = malloc(4097 * 8); if (!tab) return 0; // LZW: mỗi mục là (chỗ bắt đầu trong kết quả, độ dài)
    u32 acc = 0; int bits = 0, size = 9, next = 258; size_t prev = 0, plen = 0;
    for (size_t i = 0; i < n || bits >= size;) {
        while (bits < size && i < n) { acc = acc << 8 | p[i++]; bits += 8; }
        if (bits < size) break;
        const u32 code = acc >> (bits - size) & ((1u << size) - 1); bits -= size;
        if (code == 257) break;
        if (code == 256) { size = 9; next = 258; plen = 0; continue; }
        const size_t start = at;
        if (code < 256) { if (at < cap) o[at++] = (u8)code; }
        else if (code < (u32)next) { const u32 a = tab[code * 2], l = tab[code * 2 + 1]; for (u32 k = 0; k < l && at < cap; k++, at++) o[at] = o[a + k]; }
        else if (code == (u32)next && plen) { for (size_t k = 0; k < plen && at < cap; k++, at++) o[at] = o[prev + k]; if (at < cap) { o[at] = o[start]; at++; } }
        else break;
        if (plen && next < 4096) { tab[next * 2] = (u32)prev; tab[next * 2 + 1] = (u32)plen + 1; next++; } // chuỗi cũ kèm byte đầu của chuỗi mới, nằm liền nhau trong kết quả
        prev = start; plen = at - start;
        if (next >= (1 << size) - 1 && size < 12) size++;
        if (at >= cap) break;
    }
    free(tab);
    return at;
}
static bool tiff_read(Span s, Pics *out) {
    Tif t = { s, s.p[0] == 'M' }; u32 dir = t32(&t, 4);
    while (dir && dir < s.n && out->n < 64) {
        const u32 n = t16(&t, dir); u32 w = 0, h = 0, bits = 1, comp = 1, photo = 1, spp = 1, rps = ~0u, plan = 1, pred = 1, tw = 0, th = 0, sf = 1, extra = 0, unit = 2; size_t off = 0, cnt = 0, cmap = 0, xr = 0, yr = 0;
        for (u32 i = 0; i < n; i++) {
            const size_t e = dir + 2 + (size_t)i * 12; const u32 v = tval(&t, e, 0);
            switch (t16(&t, e)) { case 256: w = v; break; case 257: h = v; break; case 258: bits = v; break; case 259: comp = v; break; case 262: photo = v; break; case 273: case 324: off = e; break; case 277: spp = v; break; case 278: rps = v; break; case 279: case 325: cnt = e; break; case 282: xr = t32(&t, e + 8); break; case 283: yr = t32(&t, e + 8); break;
            case 284: plan = v; break; case 296: unit = v; break; case 317: pred = v; break; case 320: cmap = e; break; case 322: tw = v; break; case 323: th = v; break; case 338: extra = v; break; case 339: sf = v; break; default: break; }
        }
        const u32 next = t32(&t, dir + 2 + (size_t)n * 12);
        Pic *q = realloc(out->pic, (size_t)(out->n + 1) * sizeof *q); if (!q) return out->n > 0;
        out->pic = q; Pic *o = &q[out->n]; memset(o, 0, sizeof *o);
        dir = next > dir ? next : 0; // chỉ đi tới, tránh vòng lặp trong tệp hỏng
        if (xr && yr && t32(&t, xr + 4) && t32(&t, yr + 4)) { const double k = unit == 3 ? 2.54 : 1; o->dpi_x = (double)t32(&t, xr) / t32(&t, xr + 4) * k; o->dpi_y = (double)t32(&t, yr) / t32(&t, yr + 4) * k; }
        int f = 0;
        if (sf == 3 && bits == 32) f = spp == 1 ? F_GF32 : spp == 3 ? F_RGBF96 : spp == 4 ? F_RGBAF : 0;
        else if (photo == 3) f = bits == 1 ? F_I1 : bits == 4 ? F_I4 : bits == 8 ? F_I8 : 0;
        else if (photo <= 1 && spp == 1) f = bits == 1 ? F_BW : bits == 4 ? F_G4 : bits == 8 ? F_G8 : bits == 16 ? F_G16 : 0;
        else if (photo == 2 && spp >= 3) f = bits == 8 ? (spp == 3 ? F_RGB24 : extra == 1 ? F_PRGBA32 : F_RGBA32) : bits == 16 ? (spp == 3 ? F_RGB48 : extra == 1 ? F_PRGBA64 : F_RGBA64) : 0;
        else if (photo == 5 && spp == 4 && bits == 8) f = F_CMYK32;
        if (!f || !off || !cnt || spp > 4 || !pic_make(o, w, h, f)) continue;
        out->n++;
        if (cmap) { const u32 k = 1u << bits; o->pal.n = (int)k; for (u32 i = 0; i < k; i++) o->pal.c[i] = 0xff000000u | (tval(&t, cmap, i) >> 8) << 16 | (tval(&t, cmap, k + i) >> 8) << 8 | tval(&t, cmap, k * 2 + i) >> 8; }
        const bool tile = tw && th; if (!tile) tw = w, th = rps && rps < h ? rps : h;
        if (tw > 65535 || th > 65535 || (u64)tw * th > LIMIT_PX) continue;
        const u32 per = plan == 2 ? 1 : spp; const size_t row = ((size_t)tw * per * bits + 7) / 8, need = row * th; const u32 nx = (w + tw - 1) / tw, ny = (h + th - 1) / th; u8 *b = malloc(need + 16);
        for (u32 k = 0; b && k < nx * ny * (plan == 2 ? spp : 1); k++) {
            const u32 a = tval(&t, off, k), l = tval(&t, cnt, k), pl = k / (nx * ny), kx = k % (nx * ny) % nx, ky = k % (nx * ny) / nx; if (a >= s.n) continue;
            memset(b, 0, need); tiff_unpack((int)comp, s.p + a, l < s.n - a ? l : s.n - a, b, need);
            const u32 bytes = bits / 8;
            for (u32 y = 0; y < th && ky * th + y < h; y++) {
                u8 *r = b + (size_t)y * row;
                if (t.be && bits == 16) for (size_t i = 0; i + 1 < row; i += 2) { const u8 v = r[i]; r[i] = r[i + 1]; r[i + 1] = v; }
                if (t.be && bits == 32) for (size_t i = 0; i + 3 < row; i += 4) { const u32 v = __builtin_bswap32(le32(r + i)); memcpy(r + i, &v, 4); }
                if (pred == 2 && bits == 8) for (size_t i = per; i < row; i++) r[i] = (u8)(r[i] + r[i - per]);
                if (pred == 2 && bits == 16) for (size_t i = per; i < row / 2; i++) { const u16 v = (u16)(le16(r + i * 2) + le16(r + (i - per) * 2)); memcpy(r + i * 2, &v, 2); }
                u8 *d = o->px + (size_t)(ky * th + y) * o->pitch; const u32 cw = w - kx * tw < tw ? w - kx * tw : tw;
                if (bits < 8) { if (!kx) memcpy(d, r, ((size_t)cw * bits + 7) / 8); if (photo == 0) for (size_t i = 0; i < ((size_t)cw * bits + 7) / 8; i++) d[i] = (u8)~d[i]; continue; }
                if (per == spp) memcpy(d + (size_t)kx * tw * spp * bytes, r, (size_t)cw * spp * bytes);
                else for (u32 x = 0; x < cw; x++) memcpy(d + ((size_t)(kx * tw + x) * spp + pl) * bytes, r + (size_t)x * bytes, bytes);
                if (photo == 0) for (size_t i = 0; i < (size_t)cw * bytes; i++) d[(size_t)kx * tw * bytes + i] = (u8)~d[(size_t)kx * tw * bytes + i];
            }
        }
        free(b);
    }
    return out->n > 0;
}

// ---- DDS: BC1 tới BC3 và các kiểu không nén 16, 24, 32 bit ----
static void bc_color(const u8 *p, bool four, u32 o[16]) {
    const u32 a = le16(p), b = le16(p + 2), ix = le32(p + 4); u32 c[4][3], pal[4];
    for (int k = 0; k < 2; k++) { const u32 v = k ? b : a, r = v >> 11, g = v >> 5 & 63, l = v & 31; c[k][0] = r << 3 | r >> 2; c[k][1] = g << 2 | g >> 4; c[k][2] = l << 3 | l >> 2; }
    const bool full = four || a > b;
    for (int i = 0; i < 3; i++) if (full) c[2][i] = (2 * c[0][i] + c[1][i] + 1) / 3, c[3][i] = (c[0][i] + 2 * c[1][i] + 1) / 3; else c[2][i] = (c[0][i] + c[1][i]) / 2, c[3][i] = 0;
    for (int k = 0; k < 4; k++) pal[k] = (k == 3 && !full ? 0 : 0xff000000u) | c[k][0] << 16 | c[k][1] << 8 | c[k][2];
    for (int i = 0; i < 16; i++) o[i] = pal[ix >> (i * 2) & 3];
}
static void bc_alpha(const u8 *p, u8 o[16]) {
    u32 v[8] = { p[0], p[1] }; u64 ix = 0; for (int i = 0; i < 6; i++) ix |= (u64)p[2 + i] << (i * 8);
    for (u32 i = 1; i < 7; i++) if (v[0] > v[1]) v[i + 1] = ((7 - i) * v[0] + i * v[1]) / 7; else if (i < 5) v[i + 1] = ((5 - i) * v[0] + i * v[1]) / 5; else v[i + 1] = i == 5 ? 0 : 255;
    for (int i = 0; i < 16; i++) o[i] = (u8)v[ix >> (i * 3) & 7];
}
static bool dds_read(Span s, Pics *out) {
    if (s.n < 128 || !(out->pic = calloc(1, sizeof(Pic)))) return false;
    const u32 h = le32(s.p + 12), w = le32(s.p + 16), pf = le32(s.p + 80), cc = le32(s.p + 84), bpp = le32(s.p + 88); size_t at = 128; int bc = cc == 0x31545844 ? 1 : cc == 0x32545844 || cc == 0x33545844 ? 2 : cc == 0x34545844 || cc == 0x35545844 ? 3 : 0; int raw = 0; u32 m[4] = { le32(s.p + 92), le32(s.p + 96), le32(s.p + 100), le32(s.p + 104) };
    if (pf & 4 && cc == 0x30315844) { if (s.n < 148) return false; const u32 d = le32(s.p + 128); at = 148; bc = d == 71 || d == 72 ? 1 : d == 74 || d == 75 ? 2 : d == 77 || d == 78 ? 3 : 0; raw = d == 28 || d == 29 ? F_RGBA32 : d == 87 || d == 91 ? F_BGRA32 : d == 88 || d == 93 ? F_BGR32 : d == 10 ? F_RGBAH : d == 2 ? F_RGBAF : 0; if (!bc && !raw) return false; }
    else if (!bc && !(pf & 0x40)) return false;
    Pic *o = out->pic; out->n = 1;
    if (raw) { if (!pic_make(o, w, h, raw)) return false; const size_t r = row_bytes(raw, w); for (u32 y = 0; y < h && at + r <= s.n; y++, at += r) memcpy(o->px + (size_t)y * o->pitch, s.p + at, r); return true; }
    if (!pic_make(o, w, h, bc == 1 || !(pf & 1) ? (bc ? F_PBGRA32 : F_BGR32) : F_BGRA32)) return false;
    if (!bc) {
        const size_t r = ((size_t)w * bpp + 7) / 8; if (bpp != 16 && bpp != 24 && bpp != 32) return false;
        for (u32 y = 0; y < h && at + r <= s.n; y++, at += r) for (u32 x = 0; x < w; x++) { const u8 *p = s.p + at + x * bpp / 8; const u32 k = bpp == 16 ? le16(p) : bpp == 24 ? le16(p) | (u32)p[2] << 16 : le32(p); const u32 v = (pf & 1 ? mask_get(k, m[3]) : 255) << 24 | mask_get(k, m[0]) << 16 | mask_get(k, m[1]) << 8 | mask_get(k, m[2]); memcpy(o->px + (size_t)y * o->pitch + x * 4, &v, 4); }
        return true;
    }
    o->fmt = bc == 1 || cc == 0x32545844 || cc == 0x34545844 ? F_PBGRA32 : F_BGRA32;
    const u32 bs = bc == 1 ? 8 : 16;
    for (u32 by = 0; by < (h + 3) / 4; by++) for (u32 bx = 0; bx < (w + 3) / 4; bx++, at += bs) {
        if (at + bs > s.n) return true;
        u32 px[16]; u8 al[16]; const u8 *p = s.p + at; bc_color(bc == 1 ? p : p + 8, bc != 1, px);
        if (bc == 2) for (int i = 0; i < 16; i++) al[i] = (u8)((p[i / 2] >> (i & 1 ? 4 : 0) & 15) * 17); else if (bc == 3) bc_alpha(p, al);
        for (u32 i = 0; i < 16; i++) { const u32 x = bx * 4 + i % 4, y = by * 4 + i / 4; if (x >= w || y >= h) continue; const u32 v = bc == 1 ? px[i] : (px[i] & 0xffffff) | (u32)al[i] << 24; memcpy(o->px + (size_t)y * o->pitch + x * 4, &v, 4); }
    }
    return true;
}
static void pics_free(Pics *p) { for (int i = 0; i < p->n; i++) free(p->pic[i].px); free(p->pic); }
static int sniff(const u8 *p, size_t n) {
    if (png_sig(p, n)) return C_PNG;
    if (n < 16) return -1;
    if (p[0] == 0xff && p[1] == 0xd8 && p[2] == 0xff) return C_JPEG;
    if (p[0] == 'B' && p[1] == 'M') return C_BMP;
    if (!memcmp(p, "GIF8", 4)) return C_GIF;
    if (!memcmp(p, "II*\0", 4) || !memcmp(p, "MM\0*", 4)) return C_TIFF;
    if (!memcmp(p, "DDS ", 4)) return C_DDS;
    if (!p[0] && !p[1] && (p[2] == 1 || p[2] == 2) && !p[3] && (p[4] | p[5])) return C_ICO;
    return -1;
}
static u32 pics_read(Span s, Pics *o) {
    static bool (*const read[C_COUNT])(Span, Pics *) = { bmp_read, png_read, jpeg_read, gif_read, tiff_read, ico_read, dds_read };
    memset(o, 0, sizeof *o); const int k = sniff(s.p, s.n);
    if (k < 0) { o->kind = -1; return WIC_NOTFOUND; }
    o->kind = k;
    if (!read[k](s, o) || !o->n || !o->pic[0].px) { if (o->n && !o->pic[0].px) o->n = o->pic && o->pic[0].px ? o->n : 0; pics_free(o); memset(o, 0, sizeof *o); o->kind = k; return WIC_BADIMAGE; }
    return 0;
}
// Cho phần khác của engine (GDI+, OLE...): giải nén khung đầu của một tệp ảnh thành BGRA, alpha chưa nhân. Người gọi free.
u32 *wic_load_bgra(const void *data, size_t n, u32 *w, u32 *h);
u32 *wic_load_bgra(const void *data, size_t n, u32 *w, u32 *h) {
    Pics p; u32 *o = NULL; pthread_once(&lin_once, lin_make);
    if (pics_read((Span){ data, n }, &p)) return NULL;
    const Pic *q = p.pic; if ((o = malloc((size_t)q->w * q->h * 4)) && convert(q->fmt, q->px, q->pitch, &q->pal, F_BGRA32, (u8 *)o, q->w * 4, NULL, 0, q->w, q->h)) *w = q->w, *h = q->h;
    pics_free(&p);
    return o;
}

// ==== nguồn ảnh ====
static const Guid IID_Frame[] = { { 0x3b16811b, 0x6a43, 0x4ec9, { 0xa8, 0x13, 0x3d, 0x93, 0x0c, 0x13, 0xb9, 0x40 } }, { 0x00000120, 0xa8f2, 0x4877, { 0xba, 0x0a, 0xfd, 0x2b, 0x66, 0x45, 0xfb, 0x94 } } }, IID_Conv[] = { { 0x00000301, 0xa8f2, 0x4877, { 0xba, 0x0a, 0xfd, 0x2b, 0x66, 0x45, 0xfb, 0x94 } }, { 0x00000120, 0xa8f2, 0x4877, { 0xba, 0x0a, 0xfd, 0x2b, 0x66, 0x45, 0xfb, 0x94 } } }, IID_Scale[] = { { 0x00000302, 0xa8f2, 0x4877, { 0xba, 0x0a, 0xfd, 0x2b, 0x66, 0x45, 0xfb, 0x94 } }, { 0x00000120, 0xa8f2, 0x4877, { 0xba, 0x0a, 0xfd, 0x2b, 0x66, 0x45, 0xfb, 0x94 } } },
    IID_Clip[] = { { 0xe4fbcf03, 0x223d, 0x4e81, { 0x93, 0x33, 0xd6, 0x35, 0x55, 0x6d, 0xd1, 0xb5 } }, { 0x00000120, 0xa8f2, 0x4877, { 0xba, 0x0a, 0xfd, 0x2b, 0x66, 0x45, 0xfb, 0x94 } } }, IID_Flip[] = { { 0x5009834f, 0x2d6a, 0x41ce, { 0x9e, 0x1b, 0x17, 0xc5, 0xaf, 0xf7, 0xa7, 0x82 } }, { 0x00000120, 0xa8f2, 0x4877, { 0xba, 0x0a, 0xfd, 0x2b, 0x66, 0x45, 0xfb, 0x94 } } }, IID_Bitmap[] = { { 0x00000121, 0xa8f2, 0x4877, { 0xba, 0x0a, 0xfd, 0x2b, 0x66, 0x45, 0xfb, 0x94 } }, { 0x00000120, 0xa8f2, 0x4877, { 0xba, 0x0a, 0xfd, 0x2b, 0x66, 0x45, 0xfb, 0x94 } } }, IID_CTrans[] = { { 0xb66f034f, 0xd0e2, 0x40ab, { 0xb4, 0x36, 0x6d, 0xe3, 0x9e, 0x32, 0x1a, 0x94 } }, { 0x00000120, 0xa8f2, 0x4877, { 0xba, 0x0a, 0xfd, 0x2b, 0x66, 0x45, 0xfb, 0x94 } } }, IID_Lock[] = { { 0x00000123, 0xa8f2, 0x4877, { 0xba, 0x0a, 0xfd, 0x2b, 0x66, 0x45, 0xfb, 0x94 } } }, IID_Palette[] = { { 0x00000040, 0xa8f2, 0x4877, { 0xba, 0x0a, 0xfd, 0x2b, 0x66, 0x45, 0xfb, 0x94 } } },
    IID_Decoder[] = { { 0x9edde9e7, 0x8dee, 0x47ea, { 0x99, 0xdf, 0xe6, 0xfa, 0xf2, 0xed, 0x44, 0xbf } } }, IID_Encoder[] = { { 0x00000103, 0xa8f2, 0x4877, { 0xba, 0x0a, 0xfd, 0x2b, 0x66, 0x45, 0xfb, 0x94 } } }, IID_FrameEnc[] = { { 0x00000105, 0xa8f2, 0x4877, { 0xba, 0x0a, 0xfd, 0x2b, 0x66, 0x45, 0xfb, 0x94 } } }, IID_WStream[] = { { 0x135ff860, 0x22b7, 0x4ddf, { 0xb0, 0xf6, 0x21, 0x8f, 0x4f, 0x29, 0x9a, 0x43 } }, { 0x0c, 0, 0, { 0xc0, 0, 0, 0, 0, 0, 0, 0x46 } }, { 0x0c733a30, 0x2a1c, 0x11ce, { 0xad, 0xe5, 0, 0xaa, 0, 0x44, 0x77, 0x3d } } }, IID_Query[] = { { 0x30989668, 0xe1c9, 0x4597, { 0xb3, 0x95, 0x45, 0x8e, 0xed, 0xb8, 0x08, 0xdf } } }, IID_Ctx[] = { { 0x3c613a02, 0x34b2, 0x44ea, { 0x9a, 0x7c, 0x45, 0xae, 0xa9, 0xc6, 0xfd, 0x6d } } },
    IID_Factory[] = { { 0xec5ec8a9, 0xc395, 0x4314, { 0x9c, 0x77, 0x54, 0xd7, 0xa9, 0x35, 0xff, 0x70 } }, { 0x7b816b45, 0x1996, 0x4476, { 0xb1, 0x32, 0xde, 0x9e, 0x24, 0x7c, 0x8a, 0xf0 } } }, IID_DecInfo[] = { { 0xd8cd007f, 0xd08f, 0x4191, { 0x9b, 0xfc, 0x23, 0x6e, 0xa7, 0xf0, 0xe4, 0xb5 } }, { 0xe87a44c4, 0xb76e, 0x4c47, { 0x8b, 0x09, 0x29, 0x8e, 0xb1, 0x2a, 0x27, 0x14 } }, { 0x23bc3f0a, 0x698b, 0x4357, { 0x88, 0x6b, 0xf2, 0x4d, 0x50, 0x67, 0x13, 0x34 } } }, IID_EncInfo[] = { { 0x94c9b4ee, 0xa09f, 0x4f92, { 0x8a, 0x1e, 0x4a, 0x9b, 0xce, 0x7e, 0x76, 0xfb } }, { 0xe87a44c4, 0xb76e, 0x4c47, { 0x8b, 0x09, 0x29, 0x8e, 0xb1, 0x2a, 0x27, 0x14 } }, { 0x23bc3f0a, 0x698b, 0x4357, { 0x88, 0x6b, 0xf2, 0x4d, 0x50, 0x67, 0x13, 0x34 } } }, IID_FmtInfo[] = { { 0xe8eda601, 0x3d48, 0x431a, { 0xab, 0x44, 0x69, 0x05, 0x9b, 0xe8, 0x8b, 0xbe } }, { 0xa9db33a2, 0xaf5f, 0x43c7, { 0xb6, 0x79, 0x74, 0xf5, 0x98, 0x4b, 0x5a, 0xa4 } }, { 0x23bc3f0a, 0x698b, 0x4357, { 0x88, 0x6b, 0xf2, 0x4d, 0x50, 0x67, 0x13, 0x34 } } },
    IID_EnumU[] = { { 0x100, 0, 0, { 0xc0, 0, 0, 0, 0, 0, 0, 0x46 } } }, IID_Bag[] = { { 0x22f55882, 0x280b, 0x11d0, { 0xa8, 0xa9, 0, 0xa0, 0xc9, 0x0c, 0x20, 0x04 } } };
typedef struct { Ob o; Pal p; } PalO;
typedef struct { Ob o; Pics p; bool ready; } Dec;
typedef struct Src {
    Ob o; pthread_mutex_t mu; bool init, ready, own; u32 err; int fmt; u32 w, h, pitch; u8 *px; double dx, dy; Pal pal;
    void *from; u32 (*fill)(struct Src *); u32 mode, sw, sh; i32 x, y; float cut; bool cust; Dec *dec; int frame; _Atomic int locks; // locks: -1 đang ghi
} Src;
typedef struct { Ob o; Src *s; i32 x, y, w, h; bool wr; } LockO;
typedef struct { int fmt; u32 w, h, pitch; const u8 *px; u8 *own; Pal pal; double dx, dy; u32 err; } Raw;
static void src_fin(void *p) { Src *s = p; if (s->own) free(s->px); com_release(s->from); ob_put(s->dec); pthread_mutex_destroy(&s->mu); }
static u32 src_ready(Src *s) {
    if (!s->init) return WIC_NOTINITIALIZED;
    pthread_mutex_lock(&s->mu);
    if (!s->ready) { s->err = s->fill ? s->fill(s) : 0; s->ready = true; if (!s->err && s->fill) { com_release(s->from); s->from = NULL; } }
    const u32 r = s->err; pthread_mutex_unlock(&s->mu);
    return r;
}
static bool src_alloc(Src *s) { s->pitch = (row_bytes(s->fmt, s->w) + 3) & ~3u; s->own = true; return (u64)s->w * s->h <= LIMIT_PX && (s->px = calloc(s->h ? s->h : 1, s->pitch ? s->pitch : 4)) != NULL; }
static bool src_mine(void *p);
static PalO *pal_new(void);
static bool src_head(void *from, u32 *w, u32 *h, int *fmt, double *dx, double *dy) { // không lấy điểm ảnh
    if (src_mine(from)) { const Src *s = from; *w = s->w; *h = s->h; *fmt = s->fmt; *dx = s->dx; *dy = s->dy; return s->init; }
    u32 z[2] = { 0, 0 }; Guid g; double d[2] = { 96, 96 }; u64 a[2] = { (u64)&z[0], (u64)&z[1] };
    if (!from || com_call(from, 3, 2, a) >> 31) return false;
    a[0] = (u64)&g; if (com_call(from, 4, 1, a) >> 31 || (*fmt = fmt_of(&g)) <= 0) return false;
    a[0] = (u64)&d[0]; a[1] = (u64)&d[1]; com_call(from, 5, 2, a);
    *w = z[0]; *h = z[1]; *dx = d[0]; *dy = d[1];
    return *w && *h && (u64)*w * *h <= LIMIT_PX;
}
static Raw raw_get(void *from) { // mọi điểm ảnh của một nguồn, của mình thì mượn thẳng
    Raw r = { .err = E_INVALIDARG };
    if (!from) return r;
    if (src_mine(from)) { Src *s = from; if ((r.err = src_ready(s))) return r; r.fmt = s->fmt; r.w = s->w; r.h = s->h; r.pitch = s->pitch; r.px = s->px; r.pal = s->pal; r.dx = s->dx; r.dy = s->dy; return r; }
    if (!src_head(from, &r.w, &r.h, &r.fmt, &r.dx, &r.dy)) { r.err = WIC_BADFORMAT; return r; }
    if (fmts[r.fmt].kind == PK_INDEX) { PalO *p = pal_new(); u64 a = (u64)p; if (p && !(com_call(from, 6, 1, &a) >> 31)) r.pal = p->p; ob_put(p); }
    r.pitch = (row_bytes(r.fmt, r.w) + 3) & ~3u;
    if (!(r.own = malloc((size_t)r.pitch * r.h))) { r.err = E_OUTOFMEMORY; return r; }
    r.px = r.own; const u64 a[4] = { 0, r.pitch, (u64)r.pitch * r.h, (u64)r.own };
    r.err = com_call(from, 7, 4, a); if (!(r.err >> 31)) r.err = 0; else free(r.own), r.own = NULL;
    return r;
}
#define S Src *s = P(Src, 0)
#define NEED if (!s->init) return WIC_NOTINITIALIZED
M(src, GetSize) { S; NEED; if (!arg(c, 1) || !arg(c, 2)) return E_INVALIDARG; *P(u32, 1) = s->w; *P(u32, 2) = s->h; return 0; }
M(src, GetPixelFormat) { S; if (!arg(c, 1)) return E_INVALIDARG; *P(Guid, 1) = fmts[s->init ? s->fmt : 0].id; return s->init ? 0 : WIC_NOTINITIALIZED; }
M(src, GetResolution) { S; NEED; if (!arg(c, 1) || !arg(c, 2)) return E_INVALIDARG; *P(double, 1) = s->dx; *P(double, 2) = s->dy; return 0; }
M(src, CopyPalette) { S; NEED; PalO *p = P(PalO, 1); if (!p) return E_INVALIDARG; if (fmts[s->fmt].kind == PK_INDEX && !s->pal.n) { const u32 r = src_ready(s); if (r) return r; } if (!s->pal.n) return WIC_NOPALETTE; p->p = s->pal; return 0; }
M(src, CopyPixels) { // (khung, bước hàng, cỡ đệm, đệm)
    S; NEED; const i32 *rc = P(i32, 1); const u32 st = U32(2), size = U32(3); u8 *d = P(u8, 4);
    const i32 all[4] = { 0, 0, (i32)s->w, (i32)s->h }; if (!rc) rc = all;
    if (!d) return E_INVALIDARG;
    if (rc[0] < 0 || rc[1] < 0 || rc[2] <= 0 || rc[3] <= 0 || (u32)rc[0] + (u32)rc[2] > s->w || (u32)rc[1] + (u32)rc[3] > s->h) return E_INVALIDARG;
    const u32 bytes = row_bytes(s->fmt, (u32)rc[2]), bpp = fmts[s->fmt].bpp;
    if (st < bytes) return E_INVALIDARG;
    if ((u64)st * ((u32)rc[3] - 1) + bytes > size) return WIC_SMALLBUFFER;
    const u32 r = src_ready(s); if (r) return r;
    for (i32 y = 0; y < rc[3]; y++) {
        const u8 *p = s->px + (size_t)(rc[1] + y) * s->pitch; u8 *q = d + (size_t)y * st;
        if (bpp >= 8 || !((u32)rc[0] * bpp % 8)) memcpy(q, p + (size_t)rc[0] * bpp / 8, bytes);
        else { memset(q, 0, bytes); for (i32 x = 0; x < rc[2]; x++) { const u32 a = (u32)(rc[0] + x) * bpp, b = (u32)x * bpp; q[b / 8] |= (u8)((p[a / 8] >> (8 - bpp - a % 8) & ((1u << bpp) - 1)) << (8 - bpp - b % 8)); } }
    }
    return 0;
}
static Src *src_new(u64 vt, const Guid *ids, int n) { Src *s = ob_new(sizeof *s, vt, ids, n, src_fin); if (s) { pthread_mutexattr_t a; pthread_mutexattr_init(&a); pthread_mutexattr_settype(&a, PTHREAD_MUTEX_RECURSIVE); pthread_mutex_init(&s->mu, &a); s->dx = s->dy = 96; } return s; }

// ---- bộ đổi định dạng ----
static u32 conv_fill(Src *s) {
    Raw r = raw_get(s->from); if (r.err) return r.err;
    const bool ok = src_alloc(s);
    if (fmts[s->fmt].kind == PK_INDEX && !s->cust) { if (r.pal.n) s->pal = r.pal; else pal_gray(&s->pal, fmts[s->fmt].bits); }
    const u32 e = ok && convert(r.fmt, r.px, r.pitch, &r.pal, s->fmt, s->px, s->pitch, &s->pal, s->cut, s->w, s->h) ? 0 : E_OUTOFMEMORY;
    free(r.own);
    return e;
}
M(conv, Initialize) { // (nguồn, định dạng, kiểu trộn, bảng màu, ngưỡng alpha %, kiểu bảng)
    S; void *from = P(void, 1); int sf, f = fmt_of(P(Guid, 2)); if (!from || !arg(c, 2)) return E_INVALIDARG;
    if (s->init) return WIC_WRONGSTATE;
    if (f <= 0) return WIC_BADFORMAT;
    if (!src_head(from, &s->w, &s->h, &sf, &s->dx, &s->dy)) return WIC_BADFORMAT;
    s->fmt = f; s->cut = (float)argd(c, 5) / 100; if (arg(c, 4)) s->pal = P(PalO, 4)->p, s->cust = true;
    com_addref(from); s->from = from; s->fill = conv_fill; s->init = true;
    return 0;
}
M(conv, CanConvert) { if (!P(u32, 3)) return E_INVALIDARG; *P(u32, 3) = fmt_of(P(Guid, 1)) > 0 && fmt_of(P(Guid, 2)) > 0; return 0; }
M(ctr, Initialize) { S; int sf, f = fmt_of(P(Guid, 4)); if (s->init) return WIC_WRONGSTATE; if (f <= 0 || !src_head(P(void, 1), &s->w, &s->h, &sf, &s->dx, &s->dy)) return WIC_BADFORMAT; s->fmt = f; s->from = P(void, 1); com_addref(s->from); s->fill = conv_fill; s->init = true; return 0; } // hồ sơ màu nào cũng coi là sRGB

// ---- co giãn: hai lượt ngang và dọc trên số thực, alpha nhân sẵn ----
typedef struct { int at, n; float *w; } Tap;
static Tap *taps_make(u32 from, u32 to, u32 mode) {
    const double k = (double)from / to, wide = mode >= 3 && k > 1 ? k : 1, reach = (mode == 2 || mode == 4 ? 2 : mode == 3 && k > 1 ? .5 : 1) * wide; const int cap = (int)ceil(reach * 2) + 3;
    Tap *t = malloc(to * (sizeof *t + (size_t)cap * 4)); if (!t) return NULL;
    float *w = (float *)(void *)(t + to);
    for (u32 i = 0; i < to; i++, w += cap) {
        const double c = (i + .5) * k; int a = (int)floor(c - reach - .5), n = 0; double sum = 0;
        t[i].w = w;
        for (int j = a; n < cap; j++) {
            const double x = fabs((j + .5 - c) / wide); double v;
            if (mode == 3 && k > 1) v = fmax(0, fmin(j + 1, c + k / 2) - fmax(j, c - k / 2)); // diện tích đè nhau
            else if (mode == 2 || mode == 4) v = x < 1 ? 1.5 * x * x * x - 2.5 * x * x + 1 : x < 2 ? -.5 * x * x * x + 2.5 * x * x - 4 * x + 2 : 0; else v = x < 1 ? 1 - x : 0;
            w[n++] = (float)v; sum += v;
        }
        for (int j = 0; j < n; j++) w[j] = (float)(w[j] / (sum ? sum : 1));
        t[i].at = a; t[i].n = n;
    }
    return t;
}
static u32 scale_fill(Src *s) {
    Raw r = raw_get(s->from); if (r.err) return r.err;
    u32 e = E_OUTOFMEMORY; const u32 bpp = fmts[r.fmt].bpp;
    if (!src_alloc(s)) { free(r.own); return e; }
    s->pal = r.pal;
    if (s->mode == 0 || fmts[r.fmt].kind == PK_INDEX || bpp < 8) {
        for (u32 y = 0; y < s->h; y++) { const u8 *p = r.px + (size_t)((u64)(2 * y + 1) * r.h / (2ull * s->h)) * r.pitch; u8 *q = s->px + (size_t)y * s->pitch;
            for (u32 x = 0; x < s->w; x++) { const u32 k = (u32)((u64)(2 * x + 1) * r.w / (2ull * s->w)); if (bpp >= 8) memcpy(q + (size_t)x * bpp / 8, p + (size_t)k * bpp / 8, bpp / 8); else q[x * bpp / 8] |= (u8)((p[k * bpp / 8] >> (8 - bpp - k * bpp % 8) & ((1u << bpp) - 1)) << (8 - bpp - x * bpp % 8)); } }
        free(r.own); return 0;
    }
    Tap *tx = taps_make(r.w, s->w, s->mode), *ty = taps_make(r.h, s->h, s->mode); const bool lin = fmts[r.fmt].num != PN_UINT;
    float (*in)[4] = malloc((size_t)r.w * 16), (*mid)[4] = calloc((size_t)s->w * r.h, 16), (*out)[4] = malloc((size_t)s->w * 16);
    if (tx && ty && in && mid && out) {
        for (u32 y = 0; y < r.h; y++) {
            row_get(r.fmt, r.px + (size_t)y * r.pitch, r.w, &r.pal, lin, in);
            for (u32 x = 0; x < r.w; x++) for (int k = 0; k < 3; k++) in[x][k] *= in[x][3];
            for (u32 x = 0; x < s->w; x++) { float *d = mid[(size_t)y * s->w + x]; for (int j = 0; j < tx[x].n; j++) { int a = tx[x].at + j; a = a < 0 ? 0 : a >= (int)r.w ? (int)r.w - 1 : a; const float w = tx[x].w[j]; for (int k = 0; k < 4; k++) d[k] += in[a][k] * w; } }
        }
        for (u32 y = 0; y < s->h; y++) {
            memset(out, 0, (size_t)s->w * 16);
            for (int j = 0; j < ty[y].n; j++) { int a = ty[y].at + j; a = a < 0 ? 0 : a >= (int)r.h ? (int)r.h - 1 : a; const float w = ty[y].w[j]; const float *m = mid[(size_t)a * s->w]; float *d = out[0]; if (w != 0) for (size_t k = 0; k < (size_t)s->w * 4; k++) d[k] += m[k] * w; }
            for (u32 x = 0; x < s->w; x++) if (out[x][3] > 0) for (int k = 0; k < 3; k++) out[x][k] /= out[x][3];
            row_put(s->fmt, s->px + (size_t)y * s->pitch, s->w, &s->pal, 0, out);
        }
        e = 0;
    }
    free(tx); free(ty); free(in); free(mid); free(out); free(r.own);
    return e;
}
M(scale, Initialize) { S; void *from = P(void, 1); u32 w, h; if (!from) return E_INVALIDARG; if (s->init) return WIC_WRONGSTATE; if (!U32(2) || !U32(3) || U32(4) > 4 || (u64)U32(2) * U32(3) > LIMIT_PX) return E_INVALIDARG; if (!src_head(from, &w, &h, &s->fmt, &s->dx, &s->dy)) return WIC_BADFORMAT; s->w = U32(2); s->h = U32(3); s->mode = U32(4); com_addref(from); s->from = from; s->fill = scale_fill; s->init = true; return 0; }

// ---- cắt và xoay: chép từng điểm ----
static u32 move_fill(Src *s) {
    Raw r = raw_get(s->from); if (r.err) return r.err;
    if (!src_alloc(s)) { free(r.own); return E_OUTOFMEMORY; }
    s->pal = r.pal; const u32 bpp = fmts[r.fmt].bpp, rot = s->mode & 3;
    for (u32 y = 0; y < s->h; y++) for (u32 x = 0; x < s->w; x++) {
        u32 a = rot == 0 ? x : rot == 1 ? y : rot == 2 ? r.w - 1 - x : r.w - 1 - y, b = rot == 0 ? y : rot == 1 ? r.h - 1 - x : rot == 2 ? r.h - 1 - y : x;
        if (s->x || s->y || s->sw) a = x + (u32)s->x, b = y + (u32)s->y;
        else { if (s->mode & 8) { if (rot & 1) b = r.h - 1 - b; else a = r.w - 1 - a; } if (s->mode & 16) { if (rot & 1) a = r.w - 1 - a; else b = r.h - 1 - b; } }
        const u8 *p = r.px + (size_t)b * r.pitch; u8 *q = s->px + (size_t)y * s->pitch;
        if (bpp >= 8) memcpy(q + (size_t)x * bpp / 8, p + (size_t)a * bpp / 8, bpp / 8); else q[x * bpp / 8] |= (u8)((p[a * bpp / 8] >> (8 - bpp - a * bpp % 8) & ((1u << bpp) - 1)) << (8 - bpp - x * bpp % 8));
    }
    free(r.own);
    return 0;
}
M(clip, Initialize) { S; void *from = P(void, 1); const i32 *r = P(i32, 2); u32 w, h; if (!from || !r) return E_INVALIDARG; if (s->init) return WIC_WRONGSTATE; if (!src_head(from, &w, &h, &s->fmt, &s->dx, &s->dy)) return WIC_BADFORMAT; if (r[0] < 0 || r[1] < 0 || r[2] <= 0 || r[3] <= 0 || (u32)r[0] + (u32)r[2] > w || (u32)r[1] + (u32)r[3] > h) return E_INVALIDARG; s->x = r[0]; s->y = r[1]; s->sw = 1; s->w = (u32)r[2]; s->h = (u32)r[3]; com_addref(from); s->from = from; s->fill = move_fill; s->init = true; return 0; }
M(flip, Initialize) { S; void *from = P(void, 1); u32 w, h; if (!from || U32(2) & ~0x1bu) return E_INVALIDARG; if (s->init) return WIC_WRONGSTATE; if (!src_head(from, &w, &h, &s->fmt, &s->dx, &s->dy)) return WIC_BADFORMAT; s->mode = U32(2); s->w = s->mode & 1 ? h : w; s->h = s->mode & 1 ? w : h; com_addref(from); s->from = from; s->fill = move_fill; s->init = true; return 0; }

// ---- khung của decoder ----
static u64 query_new(Dec *d, int frame, void **out);
M(frame, GetMetadataQueryReader) { S; if (!P(void *, 1)) return E_INVALIDARG; return query_new(s->dec, s->frame, P(void *, 1)); }
M(frame, GetColorContexts) { if (!P(u32, 3)) return E_INVALIDARG; *P(u32, 3) = 0; return 0; }
M(frame, GetThumbnail) { if (P(void *, 1)) *P(void *, 1) = NULL; return WIC_NOTHUMB; }

// ---- IWICBitmap ----
static void lock_fin(void *p) { LockO *l = p; if (l->wr) atomic_store(&l->s->locks, 0); else atomic_fetch_sub(&l->s->locks, 1); ob_put(l->s); }
M(lock, GetSize) { LockO *l = P(LockO, 0); if (!arg(c, 1) || !arg(c, 2)) return E_INVALIDARG; *P(u32, 1) = (u32)l->w; *P(u32, 2) = (u32)l->h; return 0; }
M(lock, GetStride) { if (!P(u32, 1)) return E_INVALIDARG; *P(u32, 1) = P(LockO, 0)->s->pitch; return 0; }
M(lock, GetDataPointer) { LockO *l = P(LockO, 0); Src *s = l->s; if (!arg(c, 1) || !arg(c, 2)) return E_INVALIDARG; const u32 bpp = fmts[s->fmt].bpp; *P(u32, 1) = ((u32)l->h - 1) * s->pitch + row_bytes(s->fmt, (u32)l->w); *P(void *, 2) = s->px + (size_t)l->y * s->pitch + (size_t)l->x * bpp / 8; return 0; }
M(lock, GetPixelFormat) { if (!P(Guid, 1)) return E_INVALIDARG; *P(Guid, 1) = fmts[P(LockO, 0)->s->fmt].id; return 0; }
static const ApiFn vt_lock[] = { o_QueryInterface, o_AddRef, o_Release, lock_GetSize, lock_GetStride, lock_GetDataPointer, lock_GetPixelFormat };
M(bmp, Lock) { // (khung, cờ: 1 đọc, 2 ghi, ra)
    S; const i32 all[4] = { 0, 0, (i32)s->w, (i32)s->h }, *r = P(i32, 1); void **out = P(void *, 3); const bool wr = U32(2) & 2;
    if (!out || !(U32(2) & 3)) return E_INVALIDARG;
    *out = NULL; if (!r) r = all;
    if (r[0] < 0 || r[1] < 0 || r[2] <= 0 || r[3] <= 0 || (u32)r[0] + (u32)r[2] > s->w || (u32)r[1] + (u32)r[3] > s->h) return E_INVALIDARG;
    int k = atomic_load(&s->locks); do { if (k < 0 || (wr && k)) return 0x88982F0Du; } while (!atomic_compare_exchange_weak(&s->locks, &k, wr ? -1 : k + 1)); // ALREADYLOCKED
    LockO *l = ob_new(sizeof *l, com_vtable("IWICBitmapLock", vt_lock, LEN(vt_lock)), IID_Lock, 1, lock_fin); if (!l) return E_OUTOFMEMORY;
    l->s = ob_keep(s); l->x = r[0]; l->y = r[1]; l->w = r[2]; l->h = r[3]; l->wr = wr; *out = l;
    return 0;
}
M(bmp, SetPalette) { S; if (!arg(c, 1)) return E_INVALIDARG; s->pal = P(PalO, 1)->p; return 0; }
M(bmp, SetResolution) { S; s->dx = argd(c, 1); s->dy = argd(c, 2); return 0; }
static const ApiFn vt_frame[] = { o_QueryInterface, o_AddRef, o_Release, src_GetSize, src_GetPixelFormat, src_GetResolution, src_CopyPalette, src_CopyPixels, frame_GetMetadataQueryReader, frame_GetColorContexts, frame_GetThumbnail };
static const ApiFn vt_conv[] = { o_QueryInterface, o_AddRef, o_Release, src_GetSize, src_GetPixelFormat, src_GetResolution, src_CopyPalette, src_CopyPixels, conv_Initialize, conv_CanConvert };
static const ApiFn vt_scale[] = { o_QueryInterface, o_AddRef, o_Release, src_GetSize, src_GetPixelFormat, src_GetResolution, src_CopyPalette, src_CopyPixels, scale_Initialize };
static const ApiFn vt_clip[] = { o_QueryInterface, o_AddRef, o_Release, src_GetSize, src_GetPixelFormat, src_GetResolution, src_CopyPalette, src_CopyPixels, clip_Initialize };
static const ApiFn vt_flip[] = { o_QueryInterface, o_AddRef, o_Release, src_GetSize, src_GetPixelFormat, src_GetResolution, src_CopyPalette, src_CopyPixels, flip_Initialize };
static const ApiFn vt_bmp[] = { o_QueryInterface, o_AddRef, o_Release, src_GetSize, src_GetPixelFormat, src_GetResolution, src_CopyPalette, src_CopyPixels, bmp_Lock, bmp_SetPalette, bmp_SetResolution };
static const ApiFn vt_ctr[] = { o_QueryInterface, o_AddRef, o_Release, src_GetSize, src_GetPixelFormat, src_GetResolution, src_CopyPalette, src_CopyPixels, ctr_Initialize };
#define VT(name, iface) com_vtable(iface, vt_##name, LEN(vt_##name))
static bool src_mine(void *p) { const u64 v = p ? *(u64 *)p : 0; return v && (v == VT(frame, "IWICFrame") || v == VT(conv, "IWICConverter") || v == VT(scale, "IWICScaler") || v == VT(bmp, "IWICBitmap") || v == VT(clip, "IWICClipper") || v == VT(flip, "IWICFlip") || v == VT(ctr, "IWICColorTransform")); }

// ==== bảng màu ====
M(pal, InitializePredefined) {
    Pal *p = &P(PalO, 0)->p; const u32 t = U32(1); static const u8 levels[] = { 0, 0, 0, 2, 3, 4, 5, 6 };
    if (t < 2 || t > 12) return E_INVALIDARG;
    p->type = (int)t; p->n = 0;
    if (t == 2) pal_gray(p, 1); else if (t == 10) pal_gray(p, 2); else if (t == 11) pal_gray(p, 4); else if (t == 12) pal_gray(p, 8);
    else {
        const u32 a = t <= 7 ? levels[t] : t == 8 ? 6 : 8, g = t == 8 ? 7 : a, b = t == 8 ? 6 : t == 9 ? 4 : a;
        for (u32 i = 0; i < a; i++) for (u32 j = 0; j < g; j++) for (u32 k = 0; k < b; k++) p->c[p->n++] = 0xff000000u | (i * 255 / (a - 1)) << 16 | (j * 255 / (g - 1)) << 8 | k * 255 / (b - 1);
        for (int i = 0; t < 7 && i < 16 && p->n < 250; i++) { static const u32 vga[16] = { 0, 0x800000, 0x8000, 0x808000, 0x80, 0x800080, 0x8080, 0x808080, 0xc0c0c0, 0xff0000, 0xff00, 0xffff00, 0xff, 0xff00ff, 0xffff, 0xffffff }; bool has = false; for (int k = 0; k < p->n; k++) has |= (p->c[k] & 0xffffff) == vga[i]; if (!has) p->c[p->n++] = 0xff000000u | vga[i]; }
    }
    if (U32(2)) { if (p->n < 256) p->c[p->n++] = 0; else p->c[255] = 0; }
    return 0;
}
M(pal, InitializeCustom) { Pal *p = &P(PalO, 0)->p; if (!arg(c, 1) || !U32(2) || U32(2) > 256) return E_INVALIDARG; p->n = (int)U32(2); memcpy(p->c, P(void, 1), U32(2) * 4ull); p->type = 0; return 0; }
static int pal_axis; static pthread_mutex_t pal_mu = PTHREAD_MUTEX_INITIALIZER;
static int pal_cmp(const void *a, const void *b) { return (int)(*(const u32 *)a >> pal_axis & 255) - (int)(*(const u32 *)b >> pal_axis & 255); }
M(pal, InitializeFromBitmap) { // cắt đôi hộp màu rộng nhất cho tới khi đủ số màu
    Pal *p = &P(PalO, 0)->p; const u32 want = U32(2); u32 *px, w, h, n = 0; struct { u32 a, n; } box[256]; int bn = 1;
    if (!arg(c, 1) || !want || want > 256) return E_INVALIDARG;
    Raw r = raw_get(P(void, 1)); if (r.err) return r.err;
    w = r.w; h = r.h; px = malloc((size_t)w * h * 4);
    if (!px || !convert(r.fmt, r.px, r.pitch, &r.pal, F_BGRA32, (u8 *)px, w * 4, NULL, 0, w, h)) { free(px); free(r.own); return E_OUTOFMEMORY; }
    free(r.own);
    const u32 step = (u32)((u64)w * h / 65536) + 1; for (u64 i = 0; i < (u64)w * h; i += step) if (px[i] >> 24) px[n++] = px[i];
    const int room = (int)want - (U32(3) ? 1 : 0); box[0].a = 0; box[0].n = n;
    pthread_mutex_lock(&pal_mu);
    while (bn < room && n) {
        int best = -1, axis = 0; u32 wide = 0;
        for (int i = 0; i < bn; i++) for (int k = 0; k < 24; k += 8) { u32 lo = 255, hi = 0; for (u32 q = 0; q < box[i].n; q++) { const u32 v = px[box[i].a + q] >> k & 255; if (v < lo) lo = v; if (v > hi) hi = v; } if (hi > lo && (hi - lo) * 256 + (box[i].n > 65535 ? 255 : box[i].n / 256) > wide) wide = (hi - lo) * 256 + (box[i].n > 65535 ? 255 : box[i].n / 256), best = i, axis = k; }
        if (best < 0) break;
        pal_axis = axis; qsort(px + box[best].a, box[best].n, 4, pal_cmp);
        u32 half = box[best].n / 2; const u32 *q = px + box[best].a; while (half < box[best].n && half && (q[half] >> axis & 255) == (q[half - 1] >> axis & 255)) half++; if (half == box[best].n) { half = box[best].n / 2; while (half > 1 && (q[half] >> axis & 255) == (q[half - 1] >> axis & 255)) half--; }
        box[bn].a = box[best].a + half; box[bn].n = box[best].n - half; box[best].n = half; bn++;
    }
    pthread_mutex_unlock(&pal_mu);
    p->n = 0; p->type = 1;
    for (int i = 0; i < bn; i++) { u64 t[3] = { 0, 0, 0 }; for (u32 q = 0; q < box[i].n; q++) for (int k = 0; k < 3; k++) t[k] += px[box[i].a + q] >> (k * 8) & 255; const u64 m = box[i].n ? box[i].n : 1; p->c[p->n++] = 0xff000000u | (u32)((t[2] + m / 2) / m) << 16 | (u32)((t[1] + m / 2) / m) << 8 | (u32)((t[0] + m / 2) / m); }
    if (U32(3)) p->c[p->n++] = 0;
    free(px);
    return 0;
}
M(pal, InitializeFromPalette) { if (!arg(c, 1)) return E_INVALIDARG; P(PalO, 0)->p = P(PalO, 1)->p; return 0; }
M(pal, GetType) { if (!P(u32, 1)) return E_INVALIDARG; *P(u32, 1) = (u32)P(PalO, 0)->p.type; return 0; }
M(pal, GetColorCount) { if (!P(u32, 1)) return E_INVALIDARG; *P(u32, 1) = (u32)P(PalO, 0)->p.n; return 0; }
M(pal, GetColors) { const Pal *p = &P(PalO, 0)->p; const u32 n = U32(1) < (u32)p->n ? U32(1) : (u32)p->n; if (!arg(c, 2) || !arg(c, 3)) return E_INVALIDARG; memcpy(P(void, 2), p->c, n * 4ull); *P(u32, 3) = n; return 0; }
M(pal, IsBlackWhite) { if (!P(u32, 1)) return E_INVALIDARG; *P(u32, 1) = P(PalO, 0)->p.type == 2; return 0; }
M(pal, IsGrayscale) { const Pal *p = &P(PalO, 0)->p; bool g = p->n > 0; for (int i = 0; i < p->n; i++) { const u32 v = p->c[i]; g &= (v & 255) == (v >> 8 & 255) && (v & 255) == (v >> 16 & 255); } if (!P(u32, 1)) return E_INVALIDARG; *P(u32, 1) = g; return 0; }
M(pal, HasAlpha) { const Pal *p = &P(PalO, 0)->p; bool a = false; for (int i = 0; i < p->n; i++) a |= p->c[i] >> 24 != 255; if (!P(u32, 1)) return E_INVALIDARG; *P(u32, 1) = a; return 0; }
static const ApiFn vt_pal[] = { o_QueryInterface, o_AddRef, o_Release, pal_InitializePredefined, pal_InitializeCustom, pal_InitializeFromBitmap, pal_InitializeFromPalette, pal_GetType, pal_GetColorCount, pal_GetColors, pal_IsBlackWhite, pal_IsGrayscale, 
    pal_HasAlpha };
static PalO *pal_new(void) { return ob_new(sizeof(PalO), VT(pal, "IWICPalette"), IID_Palette, 1, NULL); }

// ==== hồ sơ màu: chỉ giữ lại điều chương trình đưa vào ====
typedef struct { Ob o; u32 type, exif, n; u8 *p; } CtxO;
static void ctx_fin(void *p) { free(((CtxO *)p)->p); }
M(ctx, InitializeFromFilename) { return E_NOTIMPL; }
M(ctx, InitializeFromMemory) { CtxO *x = P(CtxO, 0); u8 *q = arg(c, 1) ? malloc(U32(2) + 1ull) : NULL; if (!q) return E_INVALIDARG; memcpy(q, P(void, 1), U32(2)); free(x->p); x->p = q; x->n = U32(2); x->type = 1; return 0; }
M(ctx, InitializeFromExifColorSpace) { CtxO *x = P(CtxO, 0); x->type = 2; x->exif = U32(1); return 0; }
M(ctx, GetType) { if (!P(u32, 1)) return E_INVALIDARG; *P(u32, 1) = P(CtxO, 0)->type; return 0; }
M(ctx, GetProfileBytes) { CtxO *x = P(CtxO, 0); if (!P(u32, 3)) return E_INVALIDARG; *P(u32, 3) = x->n; if (x->type != 1) return WIC_NOTINITIALIZED; if (arg(c, 2)) { if (U32(1) < x->n) return WIC_SMALLBUFFER; memcpy(P(void, 2), x->p, x->n); } return 0; }
M(ctx, GetExifColorSpace) { if (!P(u32, 1)) return E_INVALIDARG; *P(u32, 1) = P(CtxO, 0)->exif; return P(CtxO, 0)->type == 2 ? 0 : WIC_NOTINITIALIZED; }
static const ApiFn vt_ctx[] = { o_QueryInterface, o_AddRef, o_Release, ctx_InitializeFromFilename, ctx_InitializeFromMemory, ctx_InitializeFromExifColorSpace, ctx_GetType, ctx_GetProfileBytes, ctx_GetExifColorSpace };

// ==== dòng dữ liệu ====
typedef struct { Ob o; u8 *mem; u64 size, pos, base; void *inner; FILE *f; bool ready, region; } Strm;
static void strm_fin(void *p) { Strm *s = p; com_release(s->inner); if (s->f) fclose(s->f); }
static u32 com_seek(void *s, i64 to, u32 how, u64 *at) { const u64 a[3] = { (u64)to, how, (u64)at }; return com_call(s, 5, 3, a); }
static u32 strm_io(Strm *s, void *p, u32 n, u32 *done, bool wr) {
    u32 k = 0, r = 0;
    if (!s->ready) return WIC_NOTINITIALIZED;
    if (!p) return E_INVALIDARG;
    if (s->mem) { k = s->pos < s->size ? s->size - s->pos < n ? (u32)(s->size - s->pos) : n : 0; if (wr) memcpy(s->mem + s->pos, p, k); else memcpy(p, s->mem + s->pos, k); s->pos += k; if (wr && k < n) r = 0x80030070u; }
    else if (s->f) { fseeko(s->f, (off_t)s->pos, SEEK_SET); k = (u32)(wr ? fwrite(p, 1, n, s->f) : fread(p, 1, n, s->f)); s->pos += k; if (s->pos > s->size) s->size = s->pos; if (wr && k < n) r = 0x80030070u; }
    else { if (s->region) { if (s->pos >= s->size) n = 0; else if (n > s->size - s->pos) n = (u32)(s->size - s->pos); com_seek(s->inner, (i64)(s->base + s->pos), 0, NULL); } const u64 a[3] = { (u64)p, n, (u64)&k }; r = com_call(s->inner, wr ? 4 : 3, 3, a); s->pos += k; }
    if (done) *done = k;
    return r >> 31 ? r : !wr && k < n ? 1 : 0;
}
#define T Strm *s = P(Strm, 0)
M(strm, Read) { T; return strm_io(s, P(void, 1), U32(2), P(u32, 3), false); }
M(strm, Write) { T; return strm_io(s, P(void, 1), U32(2), P(u32, 3), true); }
M(strm, Seek) { T; if (!s->ready) return WIC_NOTINITIALIZED; if (s->inner && !s->region) return com_seek(s->inner, (i64)arg(c, 1), U32(2), P(u64, 3)); const i64 to = (i64)arg(c, 1) + (U32(2) == 1 ? (i64)s->pos : U32(2) == 2 ? (i64)s->size : 0); if (U32(2) > 2 || to < 0) return 0x80030019u; if ((s->mem || s->region) && (u64)to > s->size) return WIC_VALUEOUTOFRANGE; s->pos = (u64)to; if (P(u64, 3)) *P(u64, 3) = s->pos; return 0; }
M(strm, SetSize) { T; if (s->inner && !s->region) { const u64 a = arg(c, 1); return com_call(s->inner, 6, 1, &a); } return s->f && !ftruncate(fileno(s->f), (off_t)arg(c, 1)) ? (s->size = arg(c, 1), 0u) : E_NOTIMPL; }
M(strm, Commit) { T; if (s->f) fflush(s->f); return 0; }
M(strm, CopyTo) { T; u8 b[4096]; u64 left = arg(c, 2), got = 0, put = 0; while (left) { u32 k = 0, w = 0; const u32 r = strm_io(s, b, left < sizeof b ? (u32)left : (u32)sizeof b, &k, false); if (r >> 31) return r; if (!k) break; const u64 a[3] = { (u64)b, k, (u64)&w }; const u32 q = com_call(P(void, 1), 4, 3, a); if (q >> 31) return q; got += k; put += w; left -= k; } if (P(u64, 3)) *P(u64, 3) = got; if (P(u64, 4)) *P(u64, 4) = put; return 0; }
M(strm, Stat) { T; u8 *o = P(u8, 1); if (!o) return E_INVALIDARG; if (s->inner && !s->region) { const u64 a[2] = { arg(c, 1), arg(c, 2) }; return com_call(s->inner, 12, 2, a); } memset(o, 0, 80); o[8] = 2; memcpy(o + 16, &s->size, 8); return 0; }
M(strm, InitializeFromIStream) { T; if (!arg(c, 1)) return E_INVALIDARG; if (s->ready) return WIC_WRONGSTATE; s->inner = P(void, 1); com_addref(s->inner); s->ready = true; return 0; }
M(strm, InitializeFromFilename) { // cờ: GENERIC_READ, GENERIC_WRITE
    T; char win[2048], host[4096]; const u32 acc = U32(2); if (!arg(c, 1)) return E_INVALIDARG; if (s->ready) return WIC_WRONGSTATE;
    w2a(P(u16, 1), -1, win, sizeof win); path_host(win, host, sizeof host);
    if (!(s->f = fopen(host, acc & 0x40000000 ? "wb+" : "rb"))) return 0x80070000u | errno_to_win(errno);
    fseeko(s->f, 0, SEEK_END); s->size = (u64)ftello(s->f); s->ready = true;
    return 0;
}
M(strm, InitializeFromMemory) { T; if (!arg(c, 1)) return E_INVALIDARG; if (s->ready) return WIC_WRONGSTATE; s->mem = P(u8, 1); s->size = U32(2); s->ready = true; return 0; }
M(strm, InitializeFromIStreamRegion) { T; if (!arg(c, 1)) return E_INVALIDARG; if (s->ready) return WIC_WRONGSTATE; s->inner = P(void, 1); com_addref(s->inner); s->base = arg(c, 2); s->size = arg(c, 3); s->region = s->ready = true; return 0; }
static const ApiFn vt_strm[] = { o_QueryInterface, o_AddRef, o_Release, strm_Read, strm_Write, strm_Seek, strm_SetSize, strm_CopyTo, strm_Commit, NULL, NULL, NULL, strm_Stat, NULL, strm_InitializeFromIStream, strm_InitializeFromFilename, 
    strm_InitializeFromMemory, strm_InitializeFromIStreamRegion };

// ==== decoder ====
static const struct Codec { Guid box, dec, enc; const char *name, *mime, *ext; bool anim, multi, write; } codecs[C_COUNT] = {
    { { 0x0af1d87e, 0xfcfe, 0x4188, { 0xbd, 0xeb, 0xa7, 0x90, 0x64, 0x71, 0xcb, 0xe3 } }, { 0x6b462062, 0x7cbf, 0x400d, { 0x9f, 0xdb, 0x81, 0x3d, 0xd1, 0x0f, 0x27, 0x78 } }, { 0x69be8bb4, 0xd66d, 0x47c8, { 0x86, 0x5a, 0xed, 0x15, 0x89, 0x43, 0x37, 0x82 } }, "BMP", "image/bmp", ".bmp,.dib,.rle", false, false, true }, { { 0x1b7cfaf4, 0x713f, 0x473c, { 0xbb, 0xcd, 0x61, 0x37, 0x42, 0x5f, 0xae, 0xaf } }, { 0x389ea17b, 0x5078, 0x4cde, { 0xb6, 0xef, 0x25, 0xc1, 0x51, 0x75, 0xc7, 0x51 } }, { 0x27949969, 0x876a, 0x41d7, { 0x94, 0x47, 0x56, 0x8f, 0x6a, 0x35, 0xa4, 0xdc } }, "PNG", "image/png", ".png", false, false, true },
    { { 0x19e4a5aa, 0x5662, 0x4fc5, { 0xa0, 0xc0, 0x17, 0x58, 0x02, 0x8e, 0x10, 0x57 } }, { 0x9456a480, 0xe88b, 0x43ea, { 0x9e, 0x73, 0x0b, 0x2d, 0x9b, 0x71, 0xb1, 0xca } }, { 0x1a34f5c1, 0x4a5a, 0x46dc, { 0xb6, 0x44, 0x1f, 0x45, 0x67, 0xe7, 0xa6, 0x76 } }, "JPEG", "image/jpeg,image/jpe,image/jpg", ".jpeg,.jpe,.jpg,.jfif,.exif", false, false, true }, { { 0x1f8a5601, 0x7d4d, 0x4cbd, { 0x9c, 0x82, 0x1b, 0xc8, 0xd4, 0xee, 0xb9, 0xa5 } }, { 0x381dda3c, 0x9ce9, 0x4834, { 0xa2, 0x3e, 0x1f, 0x98, 0xf8, 0xfc, 0x52, 0xbe } }, { 0x114f5598, 0x0b22, 0x40a0, { 0x86, 0xa1, 0xc8, 0x3e, 0xa4, 0x95, 0xad, 0xbd } }, "GIF", "image/gif", ".gif", true, true, false },
    { { 0x163bcc30, 0xe2e9, 0x4f0b, { 0x96, 0x1d, 0xa3, 0xe9, 0xfd, 0xb7, 0x88, 0xa3 } }, { 0xb54e85d9, 0xfe23, 0x499f, { 0x8b, 0x88, 0x6a, 0xce, 0xa7, 0x13, 0x75, 0x2b } }, { 0x0131be10, 0x2001, 0x4c5f, { 0xa9, 0xb0, 0xcc, 0x88, 0xfa, 0xb6, 0x4c, 0xe8 } }, "TIFF", "image/tiff,image/tif", ".tiff,.tif", false, true, false }, { { 0xa3a860c4, 0x338f, 0x4c17, { 0x91, 0x9a, 0xfb, 0xa4, 0xb5, 0x62, 0x8f, 0x21 } }, { 0xc61bfcdf, 0x2e0f, 0x4aad, { 0xa8, 0xd7, 0xe0, 0x6b, 0xaf, 0xeb, 0xcd, 0xfe } }, { 0 }, "ICO", "image/ico,image/x-icon", ".ico,.icon", false, true, false },
    { { 0x9967cb95, 0x2e85, 0x4ac8, { 0x8c, 0xa2, 0x83, 0xd7, 0xcc, 0xd4, 0x25, 0xc9 } }, { 0x9053699f, 0xa341, 0x429d, { 0x9e, 0x90, 0xee, 0x43, 0x7c, 0xf8, 0x0c, 0x73 } }, { 0xa61dde94, 0x66ce, 0x4ac1, { 0x88, 0x1b, 0x71, 0x68, 0x05, 0x88, 0x89, 0x5e } }, "DDS", "image/vnd.ms-dds", ".dds", false, true, false } };
static void dec_fin(void *p) { Dec *d = p; pics_free(&d->p); }
#define D Dec *d = P(Dec, 0)
static u32 stream_all(void *st, u8 **out, size_t *n) { // đọc hết từ chỗ đang đứng
    size_t cap = 1 << 16, at = 0; u8 stat[80] = { 0 }, *b; const u64 q[2] = { (u64)stat, 1 }; u64 total = 0;
    if (!(com_call(st, 12, 2, q) >> 31)) memcpy(&total, stat + 16, 8);
    if (total && total < 1u << 31) cap = (size_t)total + 1;
    if (!(b = malloc(cap))) return E_OUTOFMEMORY;
    for (;;) {
        u32 k = 0; if (at == cap) { u8 *z = cap < 1u << 31 ? realloc(b, cap * 2) : NULL; if (!z) { free(b); return E_OUTOFMEMORY; } b = z; cap *= 2; }
        const u64 a[3] = { (u64)(b + at), cap - at, (u64)&k }; const u32 r = com_call(st, 3, 3, a);
        if (r >> 31) { free(b); return r; }
        if (!k) break;
        at += k;
    }
    *out = b; *n = at;
    return 0;
}
static u32 dec_open(Dec *d, void *st) { u8 *b; size_t n; if (!st) return E_INVALIDARG; if (d->ready) return WIC_WRONGSTATE; const u32 r = stream_all(st, &b, &n); if (r) return r; const u32 e = pics_read((Span){ b, n }, &d->p); free(b); d->ready = !e; return e; }
M(dec, QueryCapability) { if (!arg(c, 1) || !P(u32, 2)) return E_INVALIDARG; u8 *b; size_t n; u64 at = 0; com_seek(P(void, 1), 0, 1, &at); const u32 r = stream_all(P(void, 1), &b, &n); if (r) return r; com_seek(P(void, 1), (i64)at, 0, NULL); *P(u32, 2) = sniff(b, n) == P(Dec, 0)->p.kind || P(Dec, 0)->p.kind < 0 ? 0xe : 0; free(b); return 0; }
M(dec, Initialize) { D; const int k = d->p.kind; const u32 r = dec_open(d, P(void, 1)); return r ? r : k >= 0 && d->p.kind != k ? WIC_BADIMAGE : 0; }
M(dec, GetContainerFormat) { D; if (!P(Guid, 1)) return E_INVALIDARG; *P(Guid, 1) = codecs[d->p.kind < 0 ? 0 : d->p.kind].box; return 0; }
static void *info_new(int type, int at);
M(dec, GetDecoderInfo) { D; if (!P(void *, 1)) return E_INVALIDARG; *P(void *, 1) = info_new(1, d->p.kind < 0 ? 0 : d->p.kind); return *P(void *, 1) ? 0 : E_OUTOFMEMORY; }
M(dec, CopyPalette) { D; if (!arg(c, 1)) return E_INVALIDARG; const Pal *p = d->p.pal.n ? &d->p.pal : d->p.n && d->p.kind == C_GIF ? &d->p.pic[0].pal : NULL; if (!p || !p->n) return WIC_NOPALETTE; P(PalO, 1)->p = *p; return 0; }
M(dec, GetMetadataQueryReader) { D; if (!P(void *, 1)) return E_INVALIDARG; if (d->p.kind != C_GIF) { *P(void *, 1) = NULL; return WIC_UNSUPPORTED; } return query_new(d, -1, P(void *, 1)); }
M(dec, GetPreview) { if (P(void *, 1)) *P(void *, 1) = NULL; return WIC_UNSUPPORTED; }
M(dec, GetColorContexts) { if (P(u32, 3)) *P(u32, 3) = 0; return WIC_UNSUPPORTED; }
M(dec, GetThumbnail) { if (P(void *, 1)) *P(void *, 1) = NULL; return WIC_NOTHUMB; }
M(dec, GetFrameCount) { D; if (!P(u32, 1)) return E_INVALIDARG; *P(u32, 1) = (u32)d->p.n; return d->ready ? 0 : WIC_NOTINITIALIZED; }
M(dec, GetFrame) {
    D; void **out = P(void *, 2); if (!out) return E_INVALIDARG;
    *out = NULL; if (!d->ready) return WIC_NOTINITIALIZED;
    if (U32(1) >= (u32)d->p.n) return WIC_FRAMEMISSING;
    const Pic *p = &d->p.pic[U32(1)]; Src *s = src_new(VT(frame, "IWICFrame"), IID_Frame, LEN(IID_Frame)); if (!s) return E_OUTOFMEMORY;
    s->dec = ob_keep(d); s->frame = (int)U32(1); s->w = p->w; s->h = p->h; s->fmt = p->fmt; s->px = p->px; s->pitch = p->pitch; s->pal = p->pal; if (fmts[p->fmt].kind != PK_INDEX) s->pal.n = 0; s->dx = p->dpi_x; s->dy = p->dpi_y; s->init = s->ready = true; *out = s;
    return 0;
}
static const ApiFn vt_dec[] = { o_QueryInterface, o_AddRef, o_Release, dec_QueryCapability, dec_Initialize, dec_GetContainerFormat, dec_GetDecoderInfo, dec_CopyPalette, dec_GetMetadataQueryReader, dec_GetPreview, dec_GetColorContexts, dec_GetThumbnail, 
    dec_GetFrameCount, dec_GetFrame };
static Dec *dec_new(int kind) { Dec *d = ob_new(sizeof *d, VT(dec, "IWICBitmapDecoder"), IID_Decoder, 1, dec_fin); if (d) d->p.kind = kind; return d; }

// ---- metadata: những mục chương trình hay hỏi ----
typedef struct { Ob o; Dec *d; int frame; } QueryO;
static void query_fin(void *p) { ob_put(((QueryO *)p)->d); }
M(query, GetContainerFormat) { if (!P(Guid, 1)) return E_INVALIDARG; *P(Guid, 1) = codecs[P(QueryO, 0)->d->p.kind].box; return 0; }
M(query, GetLocation) { if (!P(u32, 3)) return E_INVALIDARG; *P(u32, 3) = 2; if (arg(c, 2) && U32(1) >= 2) memcpy(P(void, 2), u"/", 4); return 0; }
M(query, GetMetadataByName) {
    QueryO *q = P(QueryO, 0); const Pics *p = &q->d->p; const Pic *f = q->frame >= 0 ? &p->pic[q->frame] : NULL; char n[128]; u16 vt = 0; u32 v = 0;
    if (!arg(c, 1)) return E_INVALIDARG;
    w2a(P(u16, 1), -1, n, sizeof n);
#define IS(s) !strcasecmp(n, s)
    if (p->kind == C_GIF) {
        if (IS("/logscrdesc/Width")) vt = 18, v = p->lw; else if (IS("/logscrdesc/Height")) vt = 18, v = p->lh;
        else if (f && IS("/imgdesc/Left")) vt = 18, v = f->left; else if (f && IS("/imgdesc/Top")) vt = 18, v = f->top; else if (f && IS("/imgdesc/Width")) vt = 18, v = f->w; else if (f && IS("/imgdesc/Height")) vt = 18, v = f->h;
        else if (f && IS("/grctlext/Delay")) vt = 18, v = f->delay; else if (f && IS("/grctlext/Disposal")) vt = 17, v = f->disposal; else if (f && IS("/grctlext/TransparencyFlag")) vt = 11, v = f->has_trans ? 0xffff : 0; else if (f && IS("/grctlext/TransparentColorIndex")) vt = 17, v = f->trans;
    } else if (p->kind == C_PNG) { if (IS("/gAMA/ImageGamma") && p->gamma) vt = 19, v = p->gamma; else if (IS("/sRGB/RenderingIntent") && p->srgb) vt = 17, v = (u32)p->srgb - 1; else if (IS("System.Image.ColorSpace") && p->srgb) vt = 18, v = 1; }
    else if (p->kind == C_JPEG && IS("System.Image.ColorSpace") && p->exif_srgb) vt = 18, v = 1;
    if (!vt) return WIC_NOPROP;
    if (P(u8, 2)) { memset(P(u8, 2), 0, 24); memcpy(P(u8, 2), &vt, 2); memcpy(P(u8, 2) + 8, &v, 4); }
    return 0;
}
static const ApiFn vt_query[] = { o_QueryInterface, o_AddRef, o_Release, query_GetContainerFormat, query_GetLocation, query_GetMetadataByName, NULL };
static u64 query_new(Dec *d, int frame, void **out) { QueryO *q = ob_new(sizeof *q, VT(query, "IWICMetadataQueryReader"), IID_Query, 1, query_fin); if (!q) return E_OUTOFMEMORY; q->d = ob_keep(d); q->frame = frame; *out = q; return 0; }

// ==== encoder ====
typedef struct { u8 *p; size_t n, cap; bool bad; } Buf;
static void put(Buf *b, const void *p, size_t n) { if (b->n + n > b->cap) { const size_t cap = (b->n + n) * 2 + 256; u8 *q = b->bad ? NULL : realloc(b->p, cap); if (!q) { b->bad = true; return; } b->p = q; b->cap = cap; } memcpy(b->p + b->n, p, n); b->n += n; }
static void put32(Buf *b, u32 v) { put(b, &v, 4); }
static void put16(Buf *b, u32 v) { put(b, (u16[]){ (u16)v }, 2); }
static void put32b(Buf *b, u32 v) { v = __builtin_bswap32(v); put(b, &v, 4); }
static u32 crc_of(u32 c, const u8 *p, size_t n) { static u32 t[256]; static _Atomic int ready; if (!atomic_load(&ready)) { for (u32 i = 0; i < 256; i++) { u32 k = i; for (int j = 0; j < 8; j++) k = k & 1 ? 0xedb88320u ^ k >> 1 : k >> 1; t[i] = k; } atomic_store(&ready, 1); } c = ~c; while (n--) c = t[(c ^ *p++) & 255] ^ c >> 8; return ~c; }
typedef struct { Buf *b; u64 acc; int n; } BitOut;
static void bo(BitOut *o, u32 v, int n) { o->acc |= (u64)v << o->n; o->n += n; while (o->n >= 8) { const u8 k = (u8)o->acc; put(o->b, &k, 1); o->acc >>= 8; o->n -= 8; } }
static u32 rev(u32 v, int n) { u32 r = 0; while (n--) r = r << 1 | (v & 1), v >>= 1; return r; }
static void lit(BitOut *o, u32 s) { if (s < 144) bo(o, rev(0x30 + s, 8), 8); else if (s < 256) bo(o, rev(0x190 + s - 144, 9), 9); else if (s < 280) bo(o, rev(s - 256, 7), 7); else bo(o, rev(0xc0 + s - 280, 8), 8); }
static void deflate(Buf *b, const u8 *p, size_t n) { // khối mã Huffman cố định, tìm chuỗi lặp bằng bảng băm
    static const u16 lb[29] = { 3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258 }, db[30] = { 1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577 };
    static const u8 lx[29] = { 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0 };
    BitOut o = { b, 0, 0 }; u32 *head = calloc(32768, 4), a1 = 1, a2 = 0; u32 *prev = calloc(32768, 4);
    put(b, "\x78\x5e", 2); bo(&o, 1, 1); bo(&o, 1, 2);
    for (size_t i = 0; i < n;) {
        size_t best = 0, dist = 0;
        if (head && prev && i + 3 <= n) {
            const u32 h = ((u32)p[i] << 10 ^ (u32)p[i + 1] << 5 ^ p[i + 2]) & 32767; u32 at = head[h]; const size_t most = n - i < 258 ? n - i : 258;
            for (int tries = 0; at && tries < 32 && i - (at - 1) <= 32768; tries++) { const u8 *q = p + at - 1; size_t l = 0; while (l < most && q[l] == p[i + l]) l++; if (l > best) best = l, dist = i - (at - 1); if (l == most) break; const u32 nx = prev[(at - 1) & 32767]; if (nx >= at) break; at = nx; }
        }
        size_t step = 1;
        if (best >= 4 || (best == 3 && dist < 4096)) { int k = 28, e = 29; while (lb[k] > best) k--; while (db[e] > dist) e--; lit(&o, 257 + (u32)k); bo(&o, (u32)best - lb[k], lx[k]); bo(&o, rev((u32)e, 5), 5); bo(&o, (u32)dist - db[e], e < 4 ? 0 : (e - 2) / 2); step = best; } else lit(&o, p[i]);
        for (; step--; i++) { if (head && prev && i + 3 <= n) { const u32 h = ((u32)p[i] << 10 ^ (u32)p[i + 1] << 5 ^ p[i + 2]) & 32767; prev[i & 32767] = head[h]; head[h] = (u32)i + 1; } a1 = (a1 + p[i]) % 65521; a2 = (a2 + a1) % 65521; }
    }
    lit(&o, 256); if (o.n) bo(&o, 0, 8 - o.n);
    put32b(b, a2 << 16 | a1); free(head); free(prev);
}
static void png_chunk(Buf *b, const char *tag, const void *p, size_t n) { put32b(b, (u32)n); const size_t at = b->n; put(b, tag, 4); if (n) put(b, p, n); if (!b->bad) put32b(b, crc_of(0, b->p + at, n + 4)); }
static void png_write(Buf *b, const Src *s) {
    static const struct { u8 f, depth, kind; } k[] = { { F_BW, 1, 0 }, { F_G2, 2, 0 }, { F_G4, 4, 0 }, { F_G8, 8, 0 }, { F_G16, 16, 0 }, { F_I1, 1, 3 }, { F_I2, 2, 3 }, { F_I4, 4, 3 }, { F_I8, 8, 3 }, { F_BGR24, 8, 2 }, { F_BGRA32, 8, 6 }, { F_RGB48, 16, 2 }, { F_RGBA64, 16, 6 } };
    int at = 0; while (at < LEN(k) - 1 && k[at].f != s->fmt) at++;
    u8 h[13] = { 0 }; const u32 W = __builtin_bswap32(s->w), H = __builtin_bswap32(s->h); memcpy(h, &W, 4); memcpy(h + 4, &H, 4); h[8] = k[at].depth; h[9] = k[at].kind;
    put(b, "\x89PNG\r\n\x1a\n", 8); png_chunk(b, "IHDR", h, 13); png_chunk(b, "sRGB", "\0", 1);
    u8 ph[9]; const u32 dx = __builtin_bswap32((u32)(s->dx / .0254 + .5)), dy = __builtin_bswap32((u32)(s->dy / .0254 + .5)); memcpy(ph, &dx, 4); memcpy(ph + 4, &dy, 4); ph[8] = 1; png_chunk(b, "pHYs", ph, 9);
    if (k[at].kind == 3) { u8 pl[768], tr[256]; int any = 0; for (int i = 0; i < s->pal.n; i++) { pl[i * 3] = (u8)(s->pal.c[i] >> 16); pl[i * 3 + 1] = (u8)(s->pal.c[i] >> 8); pl[i * 3 + 2] = (u8)s->pal.c[i]; tr[i] = (u8)(s->pal.c[i] >> 24); if (tr[i] != 255) any = i + 1; } png_chunk(b, "PLTE", pl, (size_t)s->pal.n * 3); if (any) png_chunk(b, "tRNS", tr, (size_t)any); }
    const size_t row = row_bytes(s->fmt, s->w), bpp = fmts[s->fmt].bpp < 8 ? 1 : fmts[s->fmt].bpp / 8u; u8 *raw = malloc((row + 1) * s->h), *cur = malloc(row * 2 + 2), *up = cur ? cur + row : NULL; Buf z = { 0 };
    if (!raw || !cur) { b->bad = true; free(raw); free(cur); return; }
    memset(up, 0, row);
    for (u32 y = 0; y < s->h; y++) {
        const u8 *p = s->px + (size_t)y * s->pitch; u8 *q = raw + (size_t)y * (row + 1);
        if (s->fmt == F_BGR24 || s->fmt == F_BGRA32) for (size_t i = 0; i < row; i += bpp) { cur[i] = p[i + 2]; cur[i + 1] = p[i + 1]; cur[i + 2] = p[i]; if (bpp == 4) cur[i + 3] = p[i + 3]; }
        else if (k[at].depth == 16) for (size_t i = 0; i < row; i += 2) cur[i] = p[i + 1], cur[i + 1] = p[i]; else memcpy(cur, p, row);
        u32 best = ~0u; int pick = 0; // chọn bộ lọc cho tổng trị tuyệt đối nhỏ nhất
        for (int f = 0; f < (fmts[s->fmt].bpp < 8 || k[at].kind == 3 ? 1 : 5); f++) {
            u32 sum = 0;
            for (size_t i = 0; i < row && sum < best; i++) { const int a = i >= bpp ? cur[i - bpp] : 0, u = up[i], c0 = i >= bpp ? up[i - bpp] : 0; int v = 0; if (f == 1) v = a; else if (f == 2) v = u; else if (f == 3) v = (a + u) / 2; else if (f == 4) { const int g = a + u - c0, pa = abs(g - a), pb = abs(g - u), pc = abs(g - c0); v = pa <= pb && pa <= pc ? a : pb <= pc ? u : c0; } sum += (u32)abs((int8_t)(cur[i] - v)); }
            if (sum < best) best = sum, pick = f;
        }
        q[0] = (u8)pick;
        for (size_t i = 0; i < row; i++) { const int a = i >= bpp ? cur[i - bpp] : 0, u = up[i], c0 = i >= bpp ? up[i - bpp] : 0; int v = 0; if (pick == 1) v = a; else if (pick == 2) v = u; else if (pick == 3) v = (a + u) / 2; else if (pick == 4) { const int g = a + u - c0, pa = abs(g - a), pb = abs(g - u), pc = abs(g - c0); v = pa <= pb && pa <= pc ? a : pb <= pc ? u : c0; } q[1 + i] = (u8)(cur[i] - v); }
        memcpy(up, cur, row);
    }
    deflate(&z, raw, (row + 1) * s->h); free(raw); free(cur);
    if (z.bad) b->bad = true; else png_chunk(b, "IDAT", z.p, z.n);
    free(z.p); png_chunk(b, "IEND", NULL, 0);
}
static void bmp_write(Buf *b, const Src *s) {
    const u32 bpp = fmts[s->fmt].bpp, row = (s->w * bpp + 31) / 32 * 4, pal = bpp <= 8 ? 1u << bpp : 0, masks = s->fmt == F_565 ? 12 : 0, off = 54 + pal * 4 + masks; const u8 zero[4] = { 0 };
    put(b, "BM", 2); put32(b, off + row * s->h); put32(b, 0); put32(b, off); put32(b, 40); put32(b, s->w); put32(b, s->h); put16(b, 1); put16(b, bpp); put32(b, masks ? 3 : 0); put32(b, row * s->h); put32(b, (u32)(s->dx / .0254 + .5)); put32(b, (u32)(s->dy / .0254 + .5)); put32(b, pal); put32(b, 0);
    if (masks) put32(b, 0xf800), put32(b, 0x7e0), put32(b, 0x1f);
    for (u32 i = 0; i < pal; i++) put32(b, i < (u32)s->pal.n ? s->pal.c[i] & 0xffffff : 0);
    const u32 k = row_bytes(s->fmt, s->w); for (u32 y = s->h; y-- > 0;) put(b, s->px + (size_t)y * s->pitch, k), put(b, zero, row - k);
}
static const u8 jq_y[64] = { 16, 11, 10, 16, 24, 40, 51, 61, 12, 12, 14, 19, 26, 58, 60, 55, 14, 13, 16, 24, 40, 57, 69, 56, 14, 17, 22, 29, 51, 87, 80, 62, 18, 22, 37, 56, 68, 109, 103, 77, 24, 35, 55, 64, 81, 104, 113, 92, 49, 64, 78, 87, 103, 121, 120, 101, 72, 92, 95, 98, 112, 100, 103, 99 };
static const u8 jq_c[64] = { 17, 18, 24, 47, 99, 99, 99, 99, 18, 21, 26, 66, 99, 99, 99, 99, 24, 26, 56, 99, 99, 99, 99, 99, 47, 66, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99 };
// Bảng Huffman mẫu ở phụ lục K của chuẩn T.81
static const u8 jd_n[2][16] = { { 0, 1, 5, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0 }, { 0, 3, 1, 1, 1, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0 } }, ja_n[2][16] = { { 0, 2, 1, 3, 3, 2, 4, 3, 5, 5, 4, 4, 0, 0, 1, 0x7d }, { 0, 2, 1, 2, 4, 4, 3, 4, 7, 5, 4, 4, 0, 1, 2, 0x77 } };
static const u8 jd_v[12] = { 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11 }, ja_v[2][162] = {
    { 0x01, 0x02, 0x03, 0x00, 0x04, 0x11, 0x05, 0x12, 0x21, 0x31, 0x41, 0x06, 0x13, 0x51, 0x61, 0x07, 0x22, 0x71, 0x14, 0x32, 0x81, 0x91, 0xa1, 0x08, 0x23, 0x42, 0xb1, 0xc1, 0x15, 0x52, 0xd1, 0xf0, 0x24, 0x33, 0x62, 0x72, 0x82, 0x09, 0x0a, 0x16, 0x17, 0x18, 0x19, 0x1a, 0x25, 0x26, 0x27, 0x28, 0x29, 0x2a, 0x34, 0x35, 0x36, 0x37, 0x38, 0x39, 0x3a, 0x43, 0x44, 0x45, 0x46, 0x47, 0x48, 0x49, 0x4a, 0x53, 0x54, 0x55, 0x56, 0x57, 0x58, 0x59, 0x5a, 0x63, 0x64, 0x65, 0x66, 0x67, 0x68, 0x69, 0x6a, 0x73, 0x74, 0x75, 0x76, 0x77, 0x78, 0x79, 0x7a, 0x83, 0x84, 0x85, 0x86, 0x87, 0x88, 0x89, 0x8a, 0x92, 0x93, 0x94, 0x95, 0x96, 0x97, 0x98, 0x99, 0x9a, 0xa2, 0xa3, 0xa4, 0xa5, 0xa6, 0xa7, 0xa8, 0xa9, 0xaa, 0xb2, 0xb3, 0xb4, 0xb5, 0xb6, 0xb7, 0xb8, 0xb9, 0xba, 0xc2, 0xc3, 0xc4, 0xc5, 0xc6, 0xc7, 0xc8, 0xc9, 0xca, 0xd2, 0xd3, 0xd4, 0xd5, 0xd6, 0xd7, 0xd8, 0xd9, 0xda, 0xe1, 0xe2, 0xe3, 0xe4, 0xe5, 0xe6, 0xe7, 0xe8, 0xe9, 0xea, 0xf1, 0xf2, 0xf3, 0xf4, 0xf5, 0xf6, 0xf7, 0xf8, 0xf9, 0xfa },
    { 0x00, 0x01, 0x02, 0x03, 0x11, 0x04, 0x05, 0x21, 0x31, 0x06, 0x12, 0x41, 0x51, 0x07, 0x61, 0x71, 0x13, 0x22, 0x32, 0x81, 0x08, 0x14, 0x42, 0x91, 0xa1, 0xb1, 0xc1, 0x09, 0x23, 0x33, 0x52, 0xf0, 0x15, 0x62, 0x72, 0xd1, 0x0a, 0x16, 0x24, 0x34, 0xe1, 0x25, 0xf1, 0x17, 0x18, 0x19, 0x1a, 0x26, 0x27, 0x28, 0x29, 0x2a, 0x35, 0x36, 0x37, 0x38, 0x39, 0x3a, 0x43, 0x44, 0x45, 0x46, 0x47, 0x48, 0x49, 0x4a, 0x53, 0x54, 0x55, 0x56, 0x57, 0x58, 0x59, 0x5a, 0x63, 0x64, 0x65, 0x66, 0x67, 0x68, 0x69, 0x6a, 0x73, 0x74, 0x75, 0x76, 0x77, 0x78, 0x79, 0x7a, 0x82, 0x83, 0x84, 0x85, 0x86, 0x87, 0x88, 0x89, 0x8a, 0x92, 0x93, 0x94, 0x95, 0x96, 0x97, 0x98, 0x99, 0x9a, 0xa2, 0xa3, 0xa4, 0xa5, 0xa6, 0xa7, 0xa8, 0xa9, 0xaa, 0xb2, 0xb3, 0xb4, 0xb5, 0xb6, 0xb7, 0xb8, 0xb9, 0xba, 0xc2, 0xc3, 0xc4, 0xc5, 0xc6, 0xc7, 0xc8, 0xc9, 0xca, 0xd2, 0xd3, 0xd4, 0xd5, 0xd6, 0xd7, 0xd8, 0xd9, 0xda, 0xe2, 0xe3, 0xe4, 0xe5, 0xe6, 0xe7, 0xe8, 0xe9, 0xea, 0xf2, 0xf3, 0xf4, 0xf5, 0xf6, 0xf7, 0xf8, 0xf9, 0xfa } };
typedef struct { u16 code[256]; u8 len[256]; } JEnc;
static void jenc_make(JEnc *h, const u8 *n, const u8 *v) { u32 code = 0; int k = 0; memset(h, 0, sizeof *h); for (int l = 1; l <= 16; l++, code <<= 1) for (int i = 0; i < n[l - 1]; i++, k++) h->code[v[k]] = (u16)code++, h->len[v[k]] = (u8)l; }
typedef struct { Buf *b; u32 acc; int n; } JOut;
static void jo(JOut *o, u32 v, int n) { o->acc = o->acc << n | (v & ((1u << n) - 1)); o->n += n; while (o->n >= 8) { const u8 k = (u8)(o->acc >> (o->n - 8)); put(o->b, &k, 1); if (k == 0xff) put(o->b, "\0", 1); o->n -= 8; } }
static void jcoef(JOut *o, const JEnc *h, int run, int v) { int a = abs(v), s = 0; while (a >> s) s++; const int k = run << 4 | s; jo(o, h->code[k], h->len[k]); if (s) jo(o, (u32)(v < 0 ? v - 1 : v), s); }
static void jpeg_write(Buf *b, const Src *s, float quality) {
    const bool gray = s->fmt == F_G8; const int nc = gray ? 1 : 3, ql = (int)(quality * 100 + .5f), sc = ql < 1 ? 5000 : ql < 50 ? 5000 / ql : 200 - ql * 2; u8 q[2][64]; JEnc dc[2], ac[2]; float cs[8][8];
    for (int i = 0; i < 64; i++) for (int k = 0; k < 2; k++) { const int v = ((k ? jq_c : jq_y)[i] * sc + 50) / 100; q[k][i] = (u8)(v < 1 ? 1 : v > 255 ? 255 : v); }
    for (int k = 0; k < 2; k++) jenc_make(&dc[k], jd_n[k], jd_v), jenc_make(&ac[k], ja_n[k], ja_v[k]);
    for (int x = 0; x < 8; x++) for (int u = 0; u < 8; u++) cs[u][x] = (float)(cos((2 * x + 1) * u * M_PI / 16) * (u ? .5 : .35355339059327));
    const u32 dx = (u32)(s->dx + .5), dy = (u32)(s->dy + .5);
    put(b, "\xff\xd8\xff\xe0\0\x10JFIF\0\1\1\1", 14); put(b, (u8[]){ (u8)(dx >> 8), (u8)dx, (u8)(dy >> 8), (u8)dy, 0, 0 }, 6);
    for (int k = 0; k < (gray ? 1 : 2); k++) { put(b, (u8[]){ 0xff, 0xdb, 0, 67, (u8)k }, 5); for (int i = 0; i < 64; i++) put(b, &q[k][zig[i]], 1); }
    put(b, (u8[]){ 0xff, 0xc0, 0, (u8)(8 + nc * 3), 8, (u8)(s->h >> 8), (u8)s->h, (u8)(s->w >> 8), (u8)s->w, (u8)nc }, 10); for (int i = 0; i < nc; i++) put(b, (u8[]){ (u8)(i + 1), 0x11, (u8)(i > 0) }, 3);
    for (int k = 0; k < (gray ? 1 : 2); k++) { put(b, (u8[]){ 0xff, 0xc4, 0, 31, (u8)k }, 5); put(b, jd_n[k], 16); put(b, jd_v, 12); put(b, (u8[]){ 0xff, 0xc4, 0, 181, (u8)(16 + k) }, 5); put(b, ja_n[k], 16); put(b, ja_v[k], 162); }
    put(b, (u8[]){ 0xff, 0xda, 0, (u8)(6 + nc * 2), (u8)nc }, 5); for (int i = 0; i < nc; i++) put(b, (u8[]){ (u8)(i + 1), (u8)(i ? 0x11 : 0) }, 2);
    put(b, "\0\x3f\0", 3);
    JOut o = { b, 0, 0 }; int pred[3] = { 0, 0, 0 };
    for (u32 by = 0; by < s->h; by += 8) for (u32 bx = 0; bx < s->w; bx += 8) for (int k = 0; k < nc; k++) {
        float v[64], t[64]; int z[64];
        for (u32 y = 0; y < 8; y++) for (u32 x = 0; x < 8; x++) { const u32 X = bx + x < s->w ? bx + x : s->w - 1, Y = by + y < s->h ? by + y : s->h - 1; const u8 *p = s->px + (size_t)Y * s->pitch + X * (gray ? 1u : 3u); v[y * 8 + x] = gray ? (float)p[0] - 128 : k == 0 ? .299f * p[2] + .587f * p[1] + .114f * p[0] - 128 : k == 1 ? -.168736f * p[2] - .331264f * p[1] + .5f * p[0] : .5f * p[2] - .418688f * p[1] - .081312f * p[0]; }
        for (int y = 0; y < 8; y++) for (int u = 0; u < 8; u++) { float a = 0; for (int x = 0; x < 8; x++) a += v[y * 8 + x] * cs[u][x]; t[y * 8 + u] = a; }
        for (int i = 0; i < 64; i++) { const int n = zig[i], u = n & 7, w = n >> 3; float a = 0; for (int y = 0; y < 8; y++) a += t[y * 8 + u] * cs[w][y]; z[i] = (int)lrintf(a / q[k > 0][n]); }
        jcoef(&o, &dc[k > 0], 0, z[0] - pred[k]); pred[k] = z[0]; int run = 0;
        for (int i = 1; i < 64; i++) { if (!z[i]) { run++; continue; } while (run > 15) jo(&o, ac[k > 0].code[0xf0], ac[k > 0].len[0xf0]), run -= 16; jcoef(&o, &ac[k > 0], run, z[i]); run = 0; }
        if (run) jo(&o, ac[k > 0].code[0], ac[k > 0].len[0]);
    }
    if (o.n) jo(&o, 0x7f, 8 - o.n);
    put(b, "\xff\xd9", 2);
}
typedef struct { Ob o; float quality; } BagO;
typedef struct Enc { Ob o; int kind; void *st; bool ready, framed, done; Buf out; } Enc;
typedef struct { Ob o; Enc *e; Src *s; BagO *bag; u32 line; bool ready, sized, typed, done; } FEnc;
M(bag, Read) { return 0x80070057u; }
M(bag, Write) { for (u32 i = 0; i < U32(1); i++) { const u8 *p = P(u8, 2) + i * 40ull, *v = P(u8, 3) + i * 24ull; const u16 *n = *(const u16 *const *)(const void *)(p + 16); char a[64] = ""; if (n) w2a(n, -1, a, sizeof a); if (!strcmp(a, "ImageQuality") && *(const u16 *)(const void *)v == 4) memcpy(&P(BagO, 0)->quality, v + 8, 4); } return 0; }
M(bag, CountProperties) { if (!P(u32, 1)) return E_INVALIDARG; *P(u32, 1) = 0; return 0; }
static const ApiFn vt_bag[] = { o_QueryInterface, o_AddRef, o_Release, bag_Read, bag_Write, bag_CountProperties, NULL, NULL };
static void fenc_fin(void *p) { FEnc *f = p; ob_put(f->s); ob_put(f->bag); ob_put(f->e); }
#define E FEnc *f = P(FEnc, 0); Src *s = f->s
static int enc_format(int kind, int f) { // định dạng gần nhất mà loại tệp này chứa được
    static const u8 png[] = { F_BW, F_G2, F_G4, F_G8, F_G16, F_I1, F_I2, F_I4, F_I8, F_BGR24, F_BGRA32, F_RGB48, F_RGBA64, 0 }, bmp[] = { F_I1, F_I4, F_I8, F_555, F_565, F_BGR24, F_BGR32, 0 }, jpg[] = { F_G8, F_BGR24, 0 }; const u8 *l = kind == C_PNG ? png : kind == C_BMP ? bmp : jpg;
    for (const u8 *p = l; *p; p++) if (*p == f) return f;
    const PixFmt *t = &fmts[f]; if (kind == C_PNG) return t->alpha ? t->bits > 8 ? F_RGBA64 : F_BGRA32 : t->kind == PK_GRAY ? (t->bits > 8 ? F_G16 : F_G8) : t->bits > 8 ? F_RGB48 : F_BGR24;
    if (kind == C_JPEG && t->kind == PK_GRAY) return F_G8;
    return kind == C_BMP && t->bpp == 32 ? F_BGR32 : F_BGR24;
}
static u32 fenc_room(FEnc *f) { Src *s = f->s; if (!f->ready || !f->sized) return WIC_WRONGSTATE; if (!f->typed) s->fmt = enc_format(f->e->kind, F_BGRA32), f->typed = true; if (!s->px && !src_alloc(s)) return E_OUTOFMEMORY; s->init = s->ready = true; return 0; }
M(fenc, Initialize) { E; (void)s; if (f->ready) return WIC_WRONGSTATE; f->ready = true; return 0; }
M(fenc, SetSize) { E; if (!f->ready || f->sized) return WIC_WRONGSTATE; if (!U32(1) || !U32(2) || (u64)U32(1) * U32(2) > LIMIT_PX || U32(1) > 65535 || U32(2) > 65535) return E_INVALIDARG; s->w = U32(1); s->h = U32(2); f->sized = true; return 0; }
M(fenc, SetResolution) { E; if (!f->ready) return WIC_WRONGSTATE; s->dx = argd(c, 1); s->dy = argd(c, 2); return 0; }
M(fenc, SetPixelFormat) { E; if (!f->ready) return WIC_WRONGSTATE; if (!P(Guid, 1)) return E_INVALIDARG; const int k = fmt_of(P(Guid, 1)); s->fmt = enc_format(f->e->kind, k > 0 ? k : F_BGRA32); f->typed = true; *P(Guid, 1) = fmts[s->fmt].id; return 0; }
M(fenc, SetColorContexts) { return 0; }
M(fenc, SetPalette) { E; (void)f; if (!arg(c, 1)) return E_INVALIDARG; s->pal = P(PalO, 1)->p; return 0; }
M(fenc, SetThumbnail) { return WIC_UNSUPPORTED; }
M(fenc, WritePixels) { E; const u32 n = U32(1), st = U32(2), size = U32(3); const u8 *p = P(u8, 4); const u32 r = fenc_room(f); if (r) return r; const u32 k = row_bytes(s->fmt, s->w); if (!p || !n || st < k || (u64)st * (n - 1) + k > size) return E_INVALIDARG; if (n > s->h - f->line) return 0x88982F8Du; for (u32 y = 0; y < n; y++) memcpy(s->px + (size_t)(f->line + y) * s->pitch, p + (size_t)y * st, k); f->line += n; return 0; }
M(fenc, WriteSource) {
    E; const i32 *rc = P(i32, 2); if (!f->ready) return WIC_WRONGSTATE;
    Raw r = raw_get(P(void, 1)); if (r.err) return r.err;
    const i32 all[4] = { 0, 0, (i32)r.w, (i32)r.h }; if (!rc) rc = all;
    u32 e = 0; if (rc[0] < 0 || rc[1] < 0 || rc[2] <= 0 || rc[3] <= 0 || (u32)rc[0] + (u32)rc[2] > r.w || (u32)rc[1] + (u32)rc[3] > r.h) e = E_INVALIDARG;
    if (!e && !f->sized) s->w = (u32)rc[2], s->h = (u32)rc[3], f->sized = true;
    if (!e && !f->typed) s->fmt = enc_format(f->e->kind, r.fmt), f->typed = true, s->dx = r.dx, s->dy = r.dy;
    if (!e && ((u32)rc[2] != s->w || (u32)rc[3] > s->h - f->line)) e = 0x88982F8Du;
    if (!e) e = fenc_room(f);
    if (!e && fmts[s->fmt].kind == PK_INDEX && !s->pal.n) { if (r.pal.n) s->pal = r.pal; else pal_gray(&s->pal, fmts[s->fmt].bits); }
    if (!e && !convert(r.fmt, r.px + (size_t)rc[1] * r.pitch + (size_t)rc[0] * fmts[r.fmt].bpp / 8, r.pitch, &r.pal, s->fmt, s->px + (size_t)f->line * s->pitch, s->pitch, &s->pal, .5f, (u32)rc[2], (u32)rc[3])) e = E_OUTOFMEMORY;
    if (!e) f->line += (u32)rc[3];
    free(r.own);
    return e;
}
M(fenc, Commit) {
    E; if (f->done || !s->px || f->line != s->h) return WIC_WRONGSTATE;
    if (fmts[s->fmt].kind == PK_INDEX && !s->pal.n) return WIC_NOPALETTE;
    Buf *b = &f->e->out; b->n = 0; f->done = true;
    if (f->e->kind == C_PNG) png_write(b, s); else if (f->e->kind == C_BMP) bmp_write(b, s); else jpeg_write(b, s, f->bag->quality);
    return b->bad ? E_OUTOFMEMORY : 0;
}
static const ApiFn vt_fenc[] = { o_QueryInterface, o_AddRef, o_Release, fenc_Initialize, fenc_SetSize, fenc_SetResolution, fenc_SetPixelFormat, fenc_SetColorContexts, fenc_SetPalette, fenc_SetThumbnail, fenc_WritePixels, fenc_WriteSource, fenc_Commit, 
    NULL };
static void enc_fin(void *p) { Enc *e = p; com_release(e->st); free(e->out.p); }
#define N Enc *e = P(Enc, 0)
M(enc, Initialize) { N; if (!arg(c, 1)) return E_INVALIDARG; if (e->ready) return WIC_WRONGSTATE; e->st = P(void, 1); com_addref(e->st); e->ready = true; return 0; }
M(enc, GetContainerFormat) { if (!P(Guid, 1)) return E_INVALIDARG; *P(Guid, 1) = codecs[P(Enc, 0)->kind].box; return 0; }
M(enc, GetEncoderInfo) { if (!P(void *, 1)) return E_INVALIDARG; *P(void *, 1) = info_new(2, P(Enc, 0)->kind); return 0; }
M(enc, SetColorContexts) { return WIC_UNSUPPORTED; }
M(enc, SetPalette) { return WIC_UNSUPPORTED; }
M(enc, SetThumbnail) { return WIC_UNSUPPORTED; }
M(enc, SetPreview) { return WIC_UNSUPPORTED; }
M(enc, CreateNewFrame) {
    N; if (!P(void *, 1)) return E_INVALIDARG; *P(void *, 1) = NULL; if (!e->ready || e->framed) return WIC_WRONGSTATE;
    FEnc *f = ob_new(sizeof *f, VT(fenc, "IWICBitmapFrameEncode"), IID_FrameEnc, 1, fenc_fin); if (!f) return E_OUTOFMEMORY;
    f->e = ob_keep(e); f->s = src_new(VT(bmp, "IWICBitmap"), IID_Bitmap, LEN(IID_Bitmap)); f->bag = ob_new(sizeof *f->bag, VT(bag, "IPropertyBag2"), IID_Bag, 1, NULL);
    if (!f->s || !f->bag) { ob_put(f); return E_OUTOFMEMORY; }
    f->bag->quality = .9f; e->framed = true; *P(void *, 1) = f; if (P(void *, 2)) *P(void *, 2) = ob_keep(f->bag);
    return 0;
}
M(enc, Commit) { N; if (!e->ready || !e->out.n || e->done) return WIC_WRONGSTATE; e->done = true; u32 k = 0; const u64 a[3] = { (u64)e->out.p, e->out.n, (u64)&k }; const u32 r = com_call(e->st, 4, 3, a); if (r >> 31) return r; const u64 z = 0; com_call(e->st, 8, 1, &z); return 0; }
static const ApiFn vt_enc[] = { o_QueryInterface, o_AddRef, o_Release, enc_Initialize, enc_GetContainerFormat, enc_GetEncoderInfo, enc_SetColorContexts, enc_SetPalette, enc_SetThumbnail, enc_SetPreview, enc_CreateNewFrame, enc_Commit, NULL };

// ==== thông tin thành phần ====
typedef struct { Ob o; int type, at; } InfoO; // type: 1 decoder, 2 encoder, 0x20 định dạng điểm ảnh
static u64 text_out(Cpu *c, const char *s) { const u32 n = (u32)a2w(s, -1, NULL, 0) + 1; if (P(u32, 3)) *P(u32, 3) = n; if (!arg(c, 2)) return U32(1) || !P(u32, 3) ? E_INVALIDARG : 0; if (U32(1) < n) return WIC_SMALLBUFFER; a2w(s, -1, P(u16, 2), U32(1)); return 0; }
#define I const InfoO *t = P(InfoO, 0)
M(info, GetComponentType) { if (!P(u32, 1)) return E_INVALIDARG; *P(u32, 1) = (u32)P(InfoO, 0)->type; return 0; }
M(info, GetCLSID) { I; if (!P(Guid, 1)) return E_INVALIDARG; *P(Guid, 1) = t->type == 1 ? codecs[t->at].dec : t->type == 2 ? codecs[t->at].enc : fmts[t->at].id; return 0; }
M(info, GetSigningStatus) { if (!P(u32, 1)) return E_INVALIDARG; *P(u32, 1) = 0x80000000u; return 0; }
M(info, GetAuthor) { return text_out(c, "Vigil Engine"); }
M(info, GetVendorGUID) { if (!P(Guid, 1)) return E_INVALIDARG; *P(Guid, 1) = (Guid){ 0xf0e749ca, 0xedef, 0x4589, { 0xa7, 0x3a, 0xee, 0x0e, 0x62, 0x6a, 0x2a, 0x2b } }; return 0; }
M(info, GetVersion) { return text_out(c, "10.0.0.0"); }
M(info, GetSpecVersion) { return text_out(c, "1.0.0.0"); }
M(info, GetFriendlyName) { I; char b[64]; if (t->type == 0x20) return text_out(c, fmts[t->at].name); snprintf(b, sizeof b, "%s %s", codecs[t->at].name, t->type == 1 ? "Decoder" : "Encoder"); return text_out(c, b); }
M(info, GetContainerFormat) { I; if (!P(Guid, 1)) return E_INVALIDARG; *P(Guid, 1) = codecs[t->at].box; return 0; }
M(info, GetPixelFormats) { if (!P(u32, 3)) return E_INVALIDARG; static const u8 l[] = { F_BGRA32, F_BGR24, F_G8, F_I8 }; *P(u32, 3) = LEN(l); if (P(Guid, 2)) for (u32 i = 0; i < U32(1) && i < LEN(l); i++) P(Guid, 2)[i] = fmts[l[i]].id; return 0; }
M(info, GetColorManagementVersion) { return text_out(c, ""); }
M(info, GetDeviceManufacturer) { return text_out(c, ""); }
M(info, GetDeviceModels) { return text_out(c, ""); }
M(info, GetMimeTypes) { return text_out(c, codecs[P(InfoO, 0)->at].mime); }
M(info, GetFileExtensions) { return text_out(c, codecs[P(InfoO, 0)->at].ext); }
M(info, DoesSupportAnimation) { if (!P(u32, 1)) return E_INVALIDARG; *P(u32, 1) = codecs[P(InfoO, 0)->at].anim; return 0; }
M(info, DoesSupportChromaKey) { if (!P(u32, 1)) return E_INVALIDARG; *P(u32, 1) = 0; return 0; }
M(info, DoesSupportLossless) { if (!P(u32, 1)) return E_INVALIDARG; *P(u32, 1) = P(InfoO, 0)->at != C_JPEG; return 0; }
M(info, DoesSupportMultiframe) { if (!P(u32, 1)) return E_INVALIDARG; *P(u32, 1) = codecs[P(InfoO, 0)->at].multi; return 0; }
M(info, MatchesMimeType) { char a[64]; if (!arg(c, 1) || !P(u32, 2)) return E_INVALIDARG; w2a(P(u16, 1), -1, a, sizeof a); *P(u32, 2) = *a && strstr(codecs[P(InfoO, 0)->at].mime, a) != NULL; return 0; }
M(info, MatchesPattern) { if (!arg(c, 1) || !P(u32, 2)) return E_INVALIDARG; u8 *b; size_t n; const u32 r = stream_all(P(void, 1), &b, &n); if (r) return r; *P(u32, 2) = sniff(b, n) == P(InfoO, 0)->at; free(b); return 0; }
static Enc *enc_new(int kind) { Enc *e = ob_new(sizeof *e, VT(enc, "IWICBitmapEncoder"), IID_Encoder, 1, enc_fin); if (e) e->kind = kind; return e; }
M(info, CreateInstance) { I; if (!P(void *, 1)) return E_INVALIDARG; *P(void *, 1) = t->type == 1 ? (void *)dec_new(t->at) : (void *)enc_new(t->at); return *P(void *, 1) ? 0 : E_OUTOFMEMORY; }
M(fi, GetFormatGUID) { I; if (!P(Guid, 1)) return E_INVALIDARG; *P(Guid, 1) = fmts[t->at].id; return 0; }
M(fi, GetColorContext) { if (P(void *, 1)) *P(void *, 1) = NULL; return WIC_NOTFOUND; }
M(fi, GetBitsPerPixel) { I; if (!P(u32, 1)) return E_INVALIDARG; *P(u32, 1) = fmts[t->at].bpp; return 0; }
static u32 chans_of(const PixFmt *f) { return f->kind == PK_RGB && f->ch == 4 && !f->alpha ? 3 : f->ch; }
M(fi, GetChannelCount) { I; if (!P(u32, 1)) return E_INVALIDARG; *P(u32, 1) = chans_of(&fmts[t->at]); return 0; }
M(fi, GetChannelMask) { // (kênh, cỡ đệm, đệm, cỡ thật)
    I; const PixFmt *f = &fmts[t->at]; const u32 n = (f->bpp + 7) / 8, ch = U32(1); if (ch >= chans_of(f) || !P(u32, 4)) return E_INVALIDARG;
    *P(u32, 4) = n; if (!P(u8, 3)) return 0; if (U32(2) < n) return WIC_SMALLBUFFER;
    memset(P(u8, 3), 0, n); u32 at = ch * f->bits, bits = f->bits; if (t->at == F_565) at = ch == 0 ? 0 : ch == 1 ? 5 : 11, bits = ch == 1 ? 6 : 5; else if (f->kind == PK_PACKED && ch == 3) bits = f->bpp == 16 ? 1 : 2;
    for (u32 i = at; i < at + bits && i < n * 8; i++) P(u8, 3)[i / 8] |= (u8)(1u << (i % 8));
    return 0;
}
M(fi, SupportsTransparency) { I; if (!P(u32, 1)) return E_INVALIDARG; *P(u32, 1) = fmts[t->at].alpha != 0 || fmts[t->at].kind == PK_INDEX; return 0; }
M(fi, GetNumericRepresentation) { I; if (!P(u32, 1)) return E_INVALIDARG; *P(u32, 1) = fmts[t->at].kind == PK_INDEX ? 1 : fmts[t->at].num ? 4 : 2; return 0; }
static const ApiFn vt_info[] = { o_QueryInterface, o_AddRef, o_Release, info_GetComponentType, info_GetCLSID, info_GetSigningStatus, info_GetAuthor, info_GetVendorGUID, info_GetVersion, info_GetSpecVersion, info_GetFriendlyName, info_GetContainerFormat, 
    info_GetPixelFormats, info_GetColorManagementVersion, info_GetDeviceManufacturer, info_GetDeviceModels, info_GetMimeTypes, info_GetFileExtensions, info_DoesSupportAnimation, info_DoesSupportChromaKey, 
    info_DoesSupportLossless, info_DoesSupportMultiframe, info_MatchesMimeType, NULL, info_MatchesPattern, info_CreateInstance };
static const ApiFn vt_fi[] = { o_QueryInterface, o_AddRef, o_Release, info_GetComponentType, info_GetCLSID, info_GetSigningStatus, info_GetAuthor, info_GetVendorGUID, info_GetVersion, info_GetSpecVersion, info_GetFriendlyName, fi_GetFormatGUID, 
    fi_GetColorContext, fi_GetBitsPerPixel, fi_GetChannelCount, fi_GetChannelMask, fi_SupportsTransparency, fi_GetNumericRepresentation };
static const ApiFn vt_einfo[] = { o_QueryInterface, o_AddRef, o_Release, info_GetComponentType, info_GetCLSID, info_GetSigningStatus, info_GetAuthor, info_GetVendorGUID, info_GetVersion, info_GetSpecVersion, info_GetFriendlyName, info_GetContainerFormat, info_GetPixelFormats, info_GetColorManagementVersion, info_GetDeviceManufacturer, info_GetDeviceModels,
    info_GetMimeTypes, info_GetFileExtensions, info_DoesSupportAnimation, info_DoesSupportChromaKey, info_DoesSupportLossless, info_DoesSupportMultiframe, info_MatchesMimeType, info_CreateInstance };
static void *info_new(int type, int at) {
    InfoO *t = type == 1 ? ob_new(sizeof *t, VT(info, "IWICBitmapDecoderInfo"), IID_DecInfo, 3, NULL) : type == 2 ? ob_new(sizeof *t, VT(einfo, "IWICBitmapEncoderInfo"), IID_EncInfo, 3, NULL) : ob_new(sizeof *t, VT(fi, "IWICPixelFormatInfo2"), IID_FmtInfo, 3, NULL);
    if (t) t->type = type, t->at = at;
    return t;
}
typedef struct { Ob o; u32 types; int at; } EnumO;
static int enum_max(void) { return C_COUNT * 2 + F_COUNT - 1; }
static void *enum_at(const EnumO *e, int i) {
    if (i < C_COUNT) return e->types & 1 ? info_new(1, i) : NULL;
    if ((i -= C_COUNT) < C_COUNT) return e->types & 2 && codecs[i].write ? info_new(2, i) : NULL;
    return e->types & 0x20 ? info_new(0x20, i - C_COUNT + 1) : NULL;
}
M(enm, Next) { EnumO *e = P(EnumO, 0); u32 n = 0; if (!P(void *, 2)) return E_INVALIDARG; while (n < U32(1) && e->at < enum_max()) { void *o = enum_at(e, e->at++); if (o) P(void *, 2)[n++] = o; } if (P(u32, 3)) *P(u32, 3) = n; return n < U32(1); }
M(enm, Skip) { EnumO *e = P(EnumO, 0); u32 n = 0; while (n < U32(1) && e->at < enum_max()) { void *o = enum_at(e, e->at++); if (o) ob_put(o), n++; } return n < U32(1); }
M(enm, Reset) { P(EnumO, 0)->at = 0; return 0; }
static const ApiFn vt_enm[] = { o_QueryInterface, o_AddRef, o_Release, enm_Next, enm_Skip, enm_Reset, NULL };

// ==== xưởng ====
#define OUT(i) void **out = P(void *, i); if (!out) return E_INVALIDARG; *out = NULL
#define GIVE(x) return (*out = (x)) ? 0u : E_OUTOFMEMORY
static u32 dec_from(const u8 *b, size_t n, void **out) { Dec *d = dec_new(-1); if (!d) return E_OUTOFMEMORY; const u32 r = pics_read((Span){ b, n }, &d->p); if (r) { ob_put(d); return r; } d->ready = true; *out = d; return 0; }
static u32 dec_file(FILE *f, void **out) { u8 *b = NULL; long n; if (fseek(f, 0, SEEK_END) || (n = ftell(f)) < 0 || !(b = malloc((size_t)n + 1))) return E_FAIL; rewind(f); const size_t k = fread(b, 1, (size_t)n, f); const u32 r = dec_from(b, k, out); free(b); return r; }
M(fac, CreateDecoderFromFilename) { // (tên, hãng, quyền, tùy chọn, ra)
    OUT(5); char win[2048], host[4096]; if (!arg(c, 1)) return E_INVALIDARG;
    w2a(P(u16, 1), -1, win, sizeof win); path_host(win, host, sizeof host);
    FILE *f = fopen(host, "rb"); if (!f) return 0x80070000u | errno_to_win(errno);
    const u32 r = dec_file(f, out); fclose(f); return r;
}
M(fac, CreateDecoderFromStream) { OUT(4); if (!arg(c, 1)) return E_INVALIDARG; Dec *d = dec_new(-1); if (!d) return E_OUTOFMEMORY; const u32 r = dec_open(d, P(void, 1)); if (r) ob_put(d); else *out = d; return r; }
M(fac, CreateDecoderFromFileHandle) { OUT(4); const int fd = handle_fd(arg(c, 1)); FILE *f = fd >= 0 ? fdopen(dup(fd), "rb") : NULL; if (!f) return 0x80070006u; const u32 r = dec_file(f, out); fclose(f); return r; }
static void *info_find(const Guid *g) { for (int i = 0; i < C_COUNT; i++) if (guid_eq(g, &codecs[i].dec)) return info_new(1, i); else if (codecs[i].write && guid_eq(g, &codecs[i].enc)) return info_new(2, i); const int f = fmt_of(g); return f > 0 ? info_new(0x20, f) : NULL; }
M(fac, CreateComponentInfo) { OUT(2); if (!P(Guid, 1)) return E_INVALIDARG; return (*out = info_find(P(Guid, 1))) ? 0u : WIC_NOTFOUND; }
M(fac, CreateDecoder) { OUT(3); if (!P(Guid, 1)) return E_INVALIDARG; for (int i = 0; i < C_COUNT; i++) if (guid_eq(P(Guid, 1), &codecs[i].box)) GIVE(dec_new(i)); return WIC_NOTFOUND; }
M(fac, CreateEncoder) { OUT(3); if (!P(Guid, 1)) return E_INVALIDARG; for (int i = 0; i < C_COUNT; i++) if (codecs[i].write && guid_eq(P(Guid, 1), &codecs[i].box)) GIVE(enc_new(i)); return WIC_NOTFOUND; }
M(fac, CreatePalette) { OUT(1); GIVE(pal_new()); }
M(fac, CreateFormatConverter) { OUT(1); GIVE(src_new(VT(conv, "IWICConverter"), IID_Conv, LEN(IID_Conv))); }
M(fac, CreateBitmapScaler) { OUT(1); GIVE(src_new(VT(scale, "IWICScaler"), IID_Scale, LEN(IID_Scale))); }
M(fac, CreateBitmapClipper) { OUT(1); GIVE(src_new(VT(clip, "IWICClipper"), IID_Clip, LEN(IID_Clip))); }
M(fac, CreateBitmapFlipRotator) { OUT(1); GIVE(src_new(VT(flip, "IWICFlip"), IID_Flip, LEN(IID_Flip))); }
M(fac, CreateStream) { OUT(1); GIVE(ob_new(sizeof(Strm), VT(strm, "IWICStream"), IID_WStream, LEN(IID_WStream), strm_fin)); }
M(fac, CreateColorContext) { OUT(1); GIVE(ob_new(sizeof(CtxO), VT(ctx, "IWICColorContext"), IID_Ctx, 1, ctx_fin)); }
M(fac, CreateColorTransformer) { OUT(1); GIVE(src_new(VT(ctr, "IWICColorTransform"), IID_CTrans, LEN(IID_CTrans))); }
static Src *bmp_new(u32 w, u32 h, int f) { Src *s = src_new(VT(bmp, "IWICBitmap"), IID_Bitmap, LEN(IID_Bitmap)); if (!s) return NULL; s->w = w; s->h = h; s->fmt = f; if (!src_alloc(s)) { ob_put(s); return NULL; } s->init = s->ready = true; return s; }
M(fac, CreateBitmap) { OUT(5); const int f = fmt_of(P(Guid, 3)); if (!U32(1) || !U32(2)) return E_INVALIDARG; if (f <= 0) return WIC_BADFORMAT; GIVE(bmp_new(U32(1), U32(2), f)); }
static u32 bmp_copy(void *from, const u32 *rc, void **out) {
    Raw r = raw_get(from); if (r.err) return r.err;
    u32 x = 0, y = 0, w = r.w, h = r.h, e = 0; if (rc) { x = rc[0]; y = rc[1]; w = rc[2]; h = rc[3]; if (x >= r.w || y >= r.h || !w || !h) e = E_INVALIDARG; else { if (w > r.w - x) w = r.w - x; if (h > r.h - y) h = r.h - y; } }
    Src *s = e ? NULL : bmp_new(w, h, r.fmt); if (!s && !e) e = E_OUTOFMEMORY;
    if (s) { s->pal = r.pal; s->dx = r.dx; s->dy = r.dy; for (u32 i = 0; i < h; i++) memcpy(s->px + (size_t)i * s->pitch, r.px + (size_t)(y + i) * r.pitch + (size_t)x * fmts[r.fmt].bpp / 8, row_bytes(r.fmt, w)); *out = s; }
    free(r.own);
    return e;
}
M(fac, CreateBitmapFromSource) { OUT(3); return bmp_copy(P(void, 1), NULL, out); }
M(fac, CreateBitmapFromSourceRect) { OUT(6); const u32 r[4] = { U32(2), U32(3), U32(4), U32(5) }; return bmp_copy(P(void, 1), r, out); }
M(fac, CreateBitmapFromMemory) { // (w, h, định dạng, bước, cỡ, đệm, ra)
    OUT(7); const u32 w = U32(1), h = U32(2), st = U32(4), size = U32(5); const int f = fmt_of(P(Guid, 3)); if (!w || !h || !arg(c, 6)) return E_INVALIDARG; if (f <= 0) return WIC_BADFORMAT;
    const u32 k = row_bytes(f, w); if (st < k || (u64)st * (h - 1) + k > size) return E_INVALIDARG;
    Src *s = bmp_new(w, h, f); if (!s) return E_OUTOFMEMORY; for (u32 y = 0; y < h; y++) memcpy(s->px + (size_t)y * s->pitch, P(u8, 6) + (size_t)y * st, k); *out = s; return 0;
}
u64 gcall(u64 fn, int n, ...); // nt_user.c
static Src *bmp_gdi(u64 hb, bool alpha) { // qua GetObject và GetDIBits như chương trình thường
    u8 info[32] = { 0 }; u32 bi[12] = { 40, 0, 0, 1 | 32u << 16 }; i32 w, h; u16 bpp;
    if (!hb || !gcall(api_address("gdi32", "GetObjectW"), 3, hb, (u64)32, (u64)info)) return NULL;
    memcpy(&w, info + 4, 4); memcpy(&h, info + 8, 4); memcpy(&bpp, info + 18, 2); if (w <= 0 || h <= 0) return NULL;
    Src *s = bmp_new((u32)w, (u32)h, alpha && bpp == 32 ? F_BGRA32 : F_BGR32); if (!s) return NULL;
    bi[1] = (u32)w; bi[2] = (u32)-h; const u64 dc = gcall(api_address("user32", "GetDC"), 1, (u64)0); gcall(api_address("gdi32", "GetDIBits"), 7, dc, hb, (u64)0, (u64)(u32)h, (u64)s->px, (u64)bi, (u64)0); gcall(api_address("user32", "ReleaseDC"), 2, (u64)0, dc);
    return s;
}
M(fac, CreateBitmapFromHBITMAP) { OUT(4); Src *s = bmp_gdi(arg(c, 1), U32(3) != 2); if (!s) return E_INVALIDARG; if (s->fmt == F_BGRA32 && U32(3) == 1) s->fmt = F_PBGRA32; *out = s; return 0; } // WICBitmapAlphaChannelOption
M(fac, CreateBitmapFromHICON) { OUT(2); u64 ii[4] = { 0 }; if (!gcall(api_address("user32", "GetIconInfo"), 2, arg(c, 1), (u64)ii)) return E_INVALIDARG; Src *s = bmp_gdi(ii[3], true); for (int i = 2; i < 4; i++) if (ii[i]) gcall(api_address("gdi32", "DeleteObject"), 1, ii[i]); if (!s) return E_FAIL; s->fmt = F_BGRA32; *out = s; return 0; }
M(fac, CreateComponentEnumerator) { OUT(3); EnumO *e = ob_new(sizeof *e, VT(enm, "IEnumUnknown"), IID_EnumU, 1, NULL); if (!e) return E_OUTOFMEMORY; e->types = U32(1); *out = e; return 0; }
static const ApiFn vt_fac[] = { o_QueryInterface, o_AddRef, o_Release, fac_CreateDecoderFromFilename, fac_CreateDecoderFromStream, fac_CreateDecoderFromFileHandle, fac_CreateComponentInfo, fac_CreateDecoder, fac_CreateEncoder, fac_CreatePalette, 
    fac_CreateFormatConverter, fac_CreateBitmapScaler, fac_CreateBitmapClipper, fac_CreateBitmapFlipRotator, fac_CreateStream, fac_CreateColorContext, fac_CreateColorTransformer, fac_CreateBitmap, 
    fac_CreateBitmapFromSource, fac_CreateBitmapFromSourceRect, fac_CreateBitmapFromMemory, fac_CreateBitmapFromHBITMAP, fac_CreateBitmapFromHICON, fac_CreateComponentEnumerator, NULL, NULL, NULL, NULL, NULL };
static u32 fac_make(const Guid *iid, void **out) { pthread_once(&lin_once, lin_make); Ob *o = ob_new(sizeof *o, VT(fac, "IWICImagingFactory2"), IID_Factory, 2, NULL); if (!o) return E_OUTOFMEMORY; const u32 r = ob_qi(o, iid, out); ob_put(o); return r; }
__attribute__((constructor)) static void wic_register(void) { static const Guid id[2] = { { 0xcacaf262, 0x9370, 0x4615, { 0xa1, 0x3b, 0x9f, 0x55, 0x39, 0xda, 0x4c, 0x0a } }, { 0x317d06e8, 0x5f24, 0x433d, { 0xbd, 0xf7, 0x79, 0xce, 0x68, 0xd8, 0xab, 0xc2 } } }; com_register(&id[0], fac_make); com_register(&id[1], fac_make); }

M(dll, WICConvertBitmapSource) { // (định dạng, nguồn, ra)
    OUT(2); const int f = fmt_of(P(Guid, 0)); int sf; void *from = P(void, 1); Src t = { 0 }; if (f <= 0 || !from) return E_INVALIDARG;
    if (!src_head(from, &t.w, &t.h, &sf, &t.dx, &t.dy)) return WIC_BADFORMAT;
    if (sf == f) { com_addref(from); *out = from; return 0; }
    Src *s = src_new(VT(conv, "IWICConverter"), IID_Conv, LEN(IID_Conv)); if (!s) return E_OUTOFMEMORY;
    s->w = t.w; s->h = t.h; s->dx = t.dx; s->dy = t.dy; s->fmt = f; com_addref(from); s->from = from; s->fill = conv_fill; s->init = true; *out = s;
    return 0;
}
M(dll, WICCreateImagingFactory_Proxy) { return fac_make(&IID_Factory[0], P(void *, 1)); }
M(dll, WICMapGuidToShortName) { const int f = fmt_of(P(Guid, 0)); (void)f; for (int i = 0; P(Guid, 0) && i < C_COUNT; i++) if (guid_eq(P(Guid, 0), &codecs[i].box)) { char b[8]; int k = 0; for (; codecs[i].name[k]; k++) b[k] = (char)(codecs[i].name[k] | 32); b[k] = 0; if (P(u32, 3)) *P(u32, 3) = (u32)k + 1; if (P(u16, 2)) { if (U32(1) <= (u32)k) return WIC_SMALLBUFFER; a2w(b, -1, P(u16, 2), U32(1)); } return 0; } return WIC_NOPROP; }
M(dll, DllGetClassObject) { return (u32)gcall(api_address("ole32", "CoGetClassObject"), 5, arg(c, 0), (u64)1, (u64)0, arg(c, 1), arg(c, 2)); }
M(dll, DllCanUnloadNow) { return 1; }
#define X(n) { "windowscodecs", #n, dll_##n, NULL }
const Api api_wic[] = { X(WICConvertBitmapSource), X(WICCreateImagingFactory_Proxy), X(WICMapGuidToShortName), X(DllGetClassObject), X(DllCanUnloadNow), { NULL, NULL, NULL, NULL } };
