#include "gl_fmt.h"
#include <math.h>
#pragma GCC diagnostic ignored "-Wmisleading-indentation"
#define F(i, v, b, c, n, r, g, bl, a, d, s) { i, VK_FORMAT_##v, GF_##b, c, n, 1, { r, g, bl, a, d, s } },
#define B(i, v, b, n) { i, VK_FORMAT_##v, GF_##b, 0, n, 4, { 8, 8, 8, 8, 0, 0 } },
static const GlFmt tab[] = {
    F(0x8058, R8G8B8A8_UNORM, RGBA, 0, 4, 8, 8, 8, 8, 0, 0) F(0x1908, R8G8B8A8_UNORM, RGBA, 0, 4, 8, 8, 8, 8, 0, 0) F(4, R8G8B8A8_UNORM, RGBA, 0, 4, 8, 8, 8, 8, 0, 0) F(0x80E1, R8G8B8A8_UNORM, RGBA, 0, 4, 8, 8, 8, 8, 0, 0) F(0x8056, R8G8B8A8_UNORM, RGBA, 0, 4, 8, 8, 8, 8, 0, 0) F(0x8057, R8G8B8A8_UNORM, RGBA, 0, 4, 8, 8, 8, 8, 0, 0) F(0x8055, R8G8B8A8_UNORM, RGBA, 0, 4, 8, 8, 8, 8, 0, 0)
    F(0x8051, R8G8B8A8_UNORM, RGB, 0, 4, 8, 8, 8, 0, 0, 0) F(0x1907, R8G8B8A8_UNORM, RGB, 0, 4, 8, 8, 8, 0, 0, 0) F(3, R8G8B8A8_UNORM, RGB, 0, 4, 8, 8, 8, 0, 0, 0) F(0x80E0, R8G8B8A8_UNORM, RGB, 0, 4, 8, 8, 8, 0, 0, 0) F(0x2A10, R8G8B8A8_UNORM, RGB, 0, 4, 8, 8, 8, 0, 0, 0) F(0x804F, R8G8B8A8_UNORM, RGB, 0, 4, 8, 8, 8, 0, 0, 0) F(0x8050, R8G8B8A8_UNORM, RGB, 0, 4, 8, 8, 8, 0, 0, 0) F(0x8D62, R8G8B8A8_UNORM, RGB, 0, 4, 8, 8, 8, 0, 0, 0)
    F(0x8C43, R8G8B8A8_SRGB, RGBA, 0, 4, 8, 8, 8, 8, 0, 0) F(0x8C42, R8G8B8A8_SRGB, RGBA, 0, 4, 8, 8, 8, 8, 0, 0) F(0x8C41, R8G8B8A8_SRGB, RGB, 0, 4, 8, 8, 8, 0, 0, 0) F(0x8C40, R8G8B8A8_SRGB, RGB, 0, 4, 8, 8, 8, 0, 0, 0) F(0x8059, A2B10G10R10_UNORM_PACK32, RGBA, 0, 4, 10, 10, 10, 2, 0, 0) F(0x906F, A2B10G10R10_UINT_PACK32, RGBA, 2, 4, 10, 10, 10, 2, 0, 0)
    F(0x8229, R8_UNORM, R, 0, 1, 8, 0, 0, 0, 0, 0) F(0x1903, R8_UNORM, R, 0, 1, 8, 0, 0, 0, 0, 0) F(0x822B, R8G8_UNORM, RG, 0, 2, 8, 8, 0, 0, 0, 0) F(0x8227, R8G8_UNORM, RG, 0, 2, 8, 8, 0, 0, 0, 0) F(0x822A, R16_UNORM, R, 0, 2, 16, 0, 0, 0, 0, 0) F(0x822C, R16G16_UNORM, RG, 0, 4, 16, 16, 0, 0, 0, 0) F(0x805B, R16G16B16A16_UNORM, RGBA, 0, 8, 16, 16, 16, 16, 0, 0) F(0x8054, R16G16B16A16_UNORM, RGB, 0, 8, 16, 16, 16, 0, 0, 0)
    F(0x822D, R16_SFLOAT, R, 0, 2, 16, 0, 0, 0, 0, 0) F(0x822E, R32_SFLOAT, R, 0, 4, 32, 0, 0, 0, 0, 0) F(0x822F, R16G16_SFLOAT, RG, 0, 4, 16, 16, 0, 0, 0, 0) F(0x8230, R32G32_SFLOAT, RG, 0, 8, 32, 32, 0, 0, 0, 0) F(0x881A, R16G16B16A16_SFLOAT, RGBA, 0, 8, 16, 16, 16, 16, 0, 0) F(0x881B, R16G16B16A16_SFLOAT, RGB, 0, 8, 16, 16, 16, 0, 0, 0) F(0x8814, R32G32B32A32_SFLOAT, RGBA, 0, 16, 32, 32, 32, 32, 0, 0) F(0x8815, R32G32B32A32_SFLOAT, RGB, 0, 16, 32, 32, 32, 0, 0, 0)
    F(0x8C3A, B10G11R11_UFLOAT_PACK32, RGB, 0, 4, 11, 11, 10, 0, 0, 0) F(0x8C3D, E5B9G9R9_UFLOAT_PACK32, RGB, 0, 4, 9, 9, 9, 0, 0, 0)
    F(0x8F94, R8_SNORM, R, 0, 1, 8, 0, 0, 0, 0, 0) F(0x8F95, R8G8_SNORM, RG, 0, 2, 8, 8, 0, 0, 0, 0) F(0x8F97, R8G8B8A8_SNORM, RGBA, 0, 4, 8, 8, 8, 8, 0, 0) F(0x8F96, R8G8B8A8_SNORM, RGB, 0, 4, 8, 8, 8, 0, 0, 0) F(0x8F98, R16_SNORM, R, 0, 2, 16, 0, 0, 0, 0, 0) F(0x8F99, R16G16_SNORM, RG, 0, 4, 16, 16, 0, 0, 0, 0) F(0x8F9B, R16G16B16A16_SNORM, RGBA, 0, 8, 16, 16, 16, 16, 0, 0)
    F(0x8231, R8_SINT, R, 1, 1, 8, 0, 0, 0, 0, 0) F(0x8232, R8_UINT, R, 2, 1, 8, 0, 0, 0, 0, 0) F(0x8233, R16_SINT, R, 1, 2, 16, 0, 0, 0, 0, 0) F(0x8234, R16_UINT, R, 2, 2, 16, 0, 0, 0, 0, 0) F(0x8235, R32_SINT, R, 1, 4, 32, 0, 0, 0, 0, 0) F(0x8236, R32_UINT, R, 2, 4, 32, 0, 0, 0, 0, 0) F(0x8237, R8G8_SINT, RG, 1, 2, 8, 8, 0, 0, 0, 0) F(0x8238, R8G8_UINT, RG, 2, 2, 8, 8, 0, 0, 0, 0) F(0x8239, R16G16_SINT, RG, 1, 4, 16, 16, 0, 0, 0, 0) F(0x823A, R16G16_UINT, RG, 2, 4, 16, 16, 0, 0, 0, 0) F(0x823B, R32G32_SINT, RG, 1, 8, 32, 32, 0, 0, 0, 0) F(0x823C, R32G32_UINT, RG, 2, 8, 32, 32, 0, 0, 0, 0)
    F(0x8D82, R32G32B32A32_SINT, RGBA, 1, 16, 32, 32, 32, 32, 0, 0) F(0x8D70, R32G32B32A32_UINT, RGBA, 2, 16, 32, 32, 32, 32, 0, 0) F(0x8D88, R16G16B16A16_SINT, RGBA, 1, 8, 16, 16, 16, 16, 0, 0) F(0x8D76, R16G16B16A16_UINT, RGBA, 2, 8, 16, 16, 16, 16, 0, 0) F(0x8D8E, R8G8B8A8_SINT, RGBA, 1, 4, 8, 8, 8, 8, 0, 0) F(0x8D7C, R8G8B8A8_UINT, RGBA, 2, 4, 8, 8, 8, 8, 0, 0)
    F(0x1906, R8_UNORM, A, 0, 1, 0, 0, 0, 8, 0, 0) F(0x803C, R8_UNORM, A, 0, 1, 0, 0, 0, 8, 0, 0) F(0x1909, R8_UNORM, L, 0, 1, 8, 8, 8, 0, 0, 0) F(0x8040, R8_UNORM, L, 0, 1, 8, 8, 8, 0, 0, 0) F(1, R8_UNORM, L, 0, 1, 8, 8, 8, 0, 0, 0) F(0x190A, R8G8_UNORM, LA, 0, 2, 8, 8, 8, 8, 0, 0) F(0x8045, R8G8_UNORM, LA, 0, 2, 8, 8, 8, 8, 0, 0) F(2, R8G8_UNORM, LA, 0, 2, 8, 8, 8, 8, 0, 0) F(0x8049, R8_UNORM, I, 0, 1, 8, 8, 8, 8, 0, 0) F(0x804B, R8_UNORM, I, 0, 1, 8, 8, 8, 8, 0, 0)
    F(0x8816, R32_SFLOAT, A, 0, 4, 0, 0, 0, 32, 0, 0) F(0x8818, R32_SFLOAT, L, 0, 4, 32, 32, 32, 0, 0, 0) F(0x8819, R32G32_SFLOAT, LA, 0, 8, 32, 32, 32, 32, 0, 0) F(0x881C, R16_SFLOAT, A, 0, 2, 0, 0, 0, 16, 0, 0) F(0x881E, R16_SFLOAT, L, 0, 2, 16, 16, 16, 0, 0, 0) F(0x881F, R16G16_SFLOAT, LA, 0, 4, 16, 16, 16, 16, 0, 0) F(0x8042, R16_UNORM, L, 0, 2, 16, 16, 16, 0, 0, 0)
    F(0x1902, D32_SFLOAT, DEPTH, 0, 4, 0, 0, 0, 0, 24, 0) F(0x81A5, D16_UNORM, DEPTH, 0, 2, 0, 0, 0, 0, 16, 0) F(0x81A6, D32_SFLOAT, DEPTH, 0, 4, 0, 0, 0, 0, 24, 0) F(0x81A7, D32_SFLOAT, DEPTH, 0, 4, 0, 0, 0, 0, 32, 0) F(0x8CAC, D32_SFLOAT, DEPTH, 0, 4, 0, 0, 0, 0, 32, 0)
    F(0x84F9, D32_SFLOAT_S8_UINT, DS, 0, 8, 0, 0, 0, 0, 24, 8) F(0x88F0, D32_SFLOAT_S8_UINT, DS, 0, 8, 0, 0, 0, 0, 24, 8) F(0x8CAD, D32_SFLOAT_S8_UINT, DS, 0, 8, 0, 0, 0, 0, 32, 8) F(0x8D48, D32_SFLOAT_S8_UINT, DS, 0, 8, 0, 0, 0, 0, 0, 8) F(0x1901, D32_SFLOAT_S8_UINT, DS, 0, 8, 0, 0, 0, 0, 0, 8)
    B(0x83F0, BC1_RGB_UNORM_BLOCK, RGB, 8) B(0x83F1, BC1_RGBA_UNORM_BLOCK, RGBA, 8) B(0x83F2, BC2_UNORM_BLOCK, RGBA, 16) B(0x83F3, BC3_UNORM_BLOCK, RGBA, 16) B(0x8C4C, BC1_RGB_SRGB_BLOCK, RGB, 8) B(0x8C4D, BC1_RGBA_SRGB_BLOCK, RGBA, 8) B(0x8C4E, BC2_SRGB_BLOCK, RGBA, 16) B(0x8C4F, BC3_SRGB_BLOCK, RGBA, 16)
    B(0x8DBB, BC4_UNORM_BLOCK, R, 8) B(0x8DBC, BC4_SNORM_BLOCK, R, 8) B(0x8DBD, BC5_UNORM_BLOCK, RG, 16) B(0x8DBE, BC5_SNORM_BLOCK, RG, 16) B(0x8E8C, BC7_UNORM_BLOCK, RGBA, 16) B(0x8E8D, BC7_SRGB_BLOCK, RGBA, 16) B(0x8E8E, BC6H_SFLOAT_BLOCK, RGB, 16) B(0x8E8F, BC6H_UFLOAT_BLOCK, RGB, 16) };
const GlFmt *gl_fmt(Dev *d, u32 i, u32 format, u32 type) {
    (void)d; if (i == 0x1908 || i == 0x1907 || i == 0x1903 || i == 0x8227) { // cỡ do kiểu dữ liệu quyết định
        if (type == 0x1406) i = i == 0x1908 ? 0x8814 : i == 0x1907 ? 0x8815 : i == 0x1903 ? 0x822E : 0x8230; else if (type == 0x140B) i = i == 0x1908 ? 0x881A : i == 0x1907 ? 0x881B : i == 0x1903 ? 0x822D : 0x822F; }
    if (i == 0x84F0) i = 0x83F1; // nén tùy máy: chương trình đưa điểm ảnh thường
    if (i == 0x84ED || i == 0x84EE || i == 0x8225 || i == 0x8226) i = i == 0x84ED ? 0x1907 : i == 0x84EE ? 0x1908 : i == 0x8225 ? 0x8229 : 0x822B;
    if (i == 0x8D48 && format == 0) i = 0x8D48;
    for (size_t k = 0; k < sizeof tab / sizeof *tab; k++) if (tab[k].ifmt == i) return &tab[k];
    return NULL;
}
static int ncomp(u32 f) { switch (f) { case 0x1903: case 0x1904: case 0x1905: case 0x1906: case 0x1909: case 0x1902: case 0x1901: case 0x8D94: return 1; case 0x190A: case 0x8227: case 0x8228: return 2; case 0x1907: case 0x80E0: case 0x8D98: case 0x8D9A: return 3; case 0x1908: case 0x80E1: case 0x8D99: case 0x8D9B: case 0x8000: return 4; case 0x84F9: return 2; } return 0; }
static int tsize(u32 t) { switch (t) { case 0x1400: case 0x1401: return 1; case 0x1402: case 0x1403: case 0x140B: return 2; case 0x1404: case 0x1405: case 0x1406: return 4; } return 0; }
static int packed(u32 t) { switch (t) { case 0x8032: case 0x8362: return 1; case 0x8033: case 0x8034: case 0x8363: case 0x8364: case 0x8365: case 0x8366: return 2; case 0x8035: case 0x8036: case 0x8367: case 0x8368: case 0x84FA: case 0x8C3B: case 0x8C3E: return 4; case 0x8DAD: return 8; } return 0; }
int gl_px_size(u32 f, u32 t) { int p = packed(t); return p ? ncomp(f) ? p : 0 : ncomp(f) * tsize(t); }
static float half(u16 h) { u32 s = (u32)(h & 0x8000) << 16, e = h >> 10 & 31, m = h & 1023; union { u32 u; float f; } v; if (e == 31) v.u = s | 0x7f800000 | m << 13; else if (e) v.u = s | (e + 112) << 23 | m << 13; else { v.f = (float)m / 16777216.0f; v.u |= s; } return v.f; }
static u16 to_half(float f) { union { float f; u32 u; } v = { f }; u32 s = v.u >> 16 & 0x8000; i32 e = (i32)(v.u >> 23 & 255) - 112; u32 m = v.u & 0x7fffff; if ((v.u & 0x7fffffff) > 0x7f800000) return (u16)(s | 0x7e00); if (e >= 31) return (u16)(s | 0x7c00); if (e <= 0) { if (e < -10) return (u16)s; m |= 0x800000; u32 k = (u32)(14 - e); return (u16)(s | (m + (1u << (k - 1))) >> k); } return (u16)(s | (((u32)e << 10 | m >> 13) + (m >> 12 & 1))); }
static float sat(float v) { return v > 0 ? v < 1 ? v : 1 : 0; }
typedef struct { float f[4]; i64 i[4]; } Px;
static u32 rd32(const u8 *p) { u32 v; memcpy(&v, p, 4); return v; } static u16 rd16(const u8 *p) { u16 v; memcpy(&v, p, 2); return v; }
static float small_f(u32 v, int mb) { u32 e = v >> mb & 31, m = v & ((1u << mb) - 1); return half((u16)(e << 10 | m << (10 - mb))); }
static u32 to_small(float f, int mb) { if (!(f > 0)) return 0; u16 h = to_half(f); return h >= 0x7c00 ? 31u << mb : (u32)h >> (10 - mb); }
static void get(u32 t, const u8 *s, int n, bool integer, float *f, i64 *i) { // n số liền nhau
    for (int k = 0; k < n; k++) switch (t) {
        case 0x1400: i[k] = (i8)s[k]; f[k] = (float)i[k] / 127; if (f[k] < -1) f[k] = -1; break; case 0x1401: i[k] = s[k]; f[k] = (float)s[k] / 255; break;
        case 0x1402: i[k] = (i16)rd16(s + k * 2); f[k] = (float)i[k] / 32767; if (f[k] < -1) f[k] = -1; break; case 0x1403: i[k] = rd16(s + k * 2); f[k] = (float)i[k] / 65535; break;
        case 0x1404: i[k] = (i32)rd32(s + k * 4); f[k] = (float)((double)i[k] / 2147483647.0); break; case 0x1405: i[k] = rd32(s + k * 4); f[k] = (float)((double)i[k] / 4294967295.0); break;
        case 0x140B: f[k] = half(rd16(s + k * 2)); i[k] = integer ? (i64)f[k] : 0; break; default: memcpy(&f[k], s + k * 4, 4); i[k] = integer ? (i64)f[k] : 0; }
}
static void read_px(u32 fm, u32 t, const u8 *s, Px *p) {
    float f[4] = { 0, 0, 0, 1 }; i64 i[4] = { 0, 0, 0, 1 }; int n = ncomp(fm);
    static const struct { u32 t; u8 n, b[4]; bool rev; } pk[] = { { 0x8032, 3, { 3, 3, 2, 0 }, 0 }, { 0x8362, 3, { 3, 3, 2, 0 }, 1 }, { 0x8363, 3, { 5, 6, 5, 0 }, 0 }, { 0x8364, 3, { 5, 6, 5, 0 }, 1 }, { 0x8033, 4, { 4, 4, 4, 4 }, 0 }, { 0x8365, 4, { 4, 4, 4, 4 }, 1 }, { 0x8034, 4, { 5, 5, 5, 1 }, 0 }, { 0x8366, 4, { 5, 5, 5, 1 }, 1 }, { 0x8035, 4, { 8, 8, 8, 8 }, 0 }, { 0x8367, 4, { 8, 8, 8, 8 }, 1 }, { 0x8036, 4, { 10, 10, 10, 2 }, 0 }, { 0x8368, 4, { 10, 10, 10, 2 }, 1 } };
    int q = packed(t); if (!q) get(t, s, n, fm >= 0x8D94 && fm <= 0x8D9B, f, i);
    else if (t == 0x84FA) { u32 v = rd32(s); f[0] = (float)((double)(v >> 8) / 16777215.0); i[1] = v & 255; } else if (t == 0x8DAD) { memcpy(f, s, 4); i[1] = s[4]; }
    else if (t == 0x8C3B) { u32 v = rd32(s); f[0] = small_f(v & 2047, 6); f[1] = small_f(v >> 11 & 2047, 6); f[2] = small_f(v >> 22, 5); } else if (t == 0x8C3E) { u32 v = rd32(s); float e = ldexpf(1, (int)(v >> 27) - 24); f[0] = (float)(v & 511) * e; f[1] = (float)(v >> 9 & 511) * e; f[2] = (float)(v >> 18 & 511) * e; }
    else for (size_t k = 0; k < sizeof pk / sizeof *pk; k++) if (pk[k].t == t) { u32 v = q == 1 ? *s : q == 2 ? rd16(s) : rd32(s); int at = pk[k].rev ? 0 : q * 8; for (int j = 0; j < pk[k].n; j++) { int b = pk[k].b[j]; if (!pk[k].rev) at -= b; u32 x = v >> at & ((1u << b) - 1); if (pk[k].rev) at += b; i[j] = x; f[j] = (float)x / (float)((1u << b) - 1); } }
#define SET(a, x) (p->f[a] = f[x], p->i[a] = i[x])
    p->f[0] = p->f[1] = p->f[2] = 0; p->f[3] = 1; p->i[0] = p->i[1] = p->i[2] = 0; p->i[3] = 1;
    switch (fm) { case 0x1904: SET(1, 0); break; case 0x1905: SET(2, 0); break; case 0x1906: SET(3, 0); break; case 0x1909: SET(0, 0); SET(1, 0); SET(2, 0); break; case 0x190A: SET(0, 0); SET(1, 0); SET(2, 0); SET(3, 1); break; case 0x80E0: case 0x8D9A: SET(0, 2); SET(1, 1); SET(2, 0); break; case 0x80E1: case 0x8D9B: SET(0, 2); SET(1, 1); SET(2, 0); SET(3, 3); break;
        case 0x8000: SET(0, 3); SET(1, 2); SET(2, 1); SET(3, 0); break; default: for (int k = 0; k < n; k++) SET(k, k); }
}
static i64 clampi(i64 v, i64 a, i64 b) { return v < a ? a : v > b ? b : v; }
static float srgb_in(float v) { return v; } // số byte của ảnh sRGB được giữ nguyên
static void put_px(const GlFmt *f, const Px *p, u8 *d) {
    float c[4]; i64 i[4]; int n = 4; memcpy(c, p->f, 16); memcpy(i, p->i, 32);
    switch (f->base) { case GF_RGB: c[3] = 1; i[3] = 1; break; case GF_RG: n = 2; break; case GF_R: case GF_L: case GF_I: case GF_DEPTH: n = 1; break; case GF_A: c[0] = c[3]; n = 1; break; case GF_LA: c[1] = c[3]; n = 2; break; default: break; }
    if (f->base == GF_DS) { memcpy(d, &c[0], 4); d[4] = (u8)p->i[1]; memset(d + 5, 0, 3); return; }
    switch (f->vk) {
    case VK_FORMAT_A2B10G10R10_UNORM_PACK32: { u32 v = (u32)lrintf(sat(c[0]) * 1023) | (u32)lrintf(sat(c[1]) * 1023) << 10 | (u32)lrintf(sat(c[2]) * 1023) << 20 | (u32)lrintf(sat(c[3]) * 3) << 30; memcpy(d, &v, 4); return; }
    case VK_FORMAT_A2B10G10R10_UINT_PACK32: { u32 v = (u32)clampi(i[0], 0, 1023) | (u32)clampi(i[1], 0, 1023) << 10 | (u32)clampi(i[2], 0, 1023) << 20 | (u32)clampi(i[3], 0, 3) << 30; memcpy(d, &v, 4); return; }
    case VK_FORMAT_B10G11R11_UFLOAT_PACK32: { u32 v = to_small(c[0], 6) | to_small(c[1], 6) << 11 | to_small(c[2], 5) << 22; memcpy(d, &v, 4); return; }
    case VK_FORMAT_E5B9G9R9_UFLOAT_PACK32: { float m = fmaxf(fmaxf(c[0], c[1]), fmaxf(c[2], 0)); m = m > 65408.0f ? 65408.0f : m; int e = m > 0 ? (int)floorf(log2f(m)) + 16 : 0; if (e < 0) e = 0; float s = ldexpf(1, 24 - e); if (lrintf(m * s) > 511) { e++; s *= 0.5f; } u32 v = (u32)e << 27; for (int k = 0; k < 3; k++) v |= (u32)clampi(lrintf((c[k] > 0 ? c[k] : 0) * s), 0, 511) << (9 * k); memcpy(d, &v, 4); return; }
    case VK_FORMAT_D16_UNORM: { u16 v = (u16)lrintf(sat(c[0]) * 65535); memcpy(d, &v, 2); return; } case VK_FORMAT_D32_SFLOAT: c[0] = sat(c[0]); memcpy(d, c, 4); return; default: break; }
    int z = f->bytes / n; bool sn = f->vk == VK_FORMAT_R8_SNORM || f->vk == VK_FORMAT_R8G8_SNORM || f->vk == VK_FORMAT_R8G8B8A8_SNORM || f->vk == VK_FORMAT_R16_SNORM || f->vk == VK_FORMAT_R16G16_SNORM || f->vk == VK_FORMAT_R16G16B16A16_SNORM, hf = f->vk == VK_FORMAT_R16_SFLOAT || f->vk == VK_FORMAT_R16G16_SFLOAT || f->vk == VK_FORMAT_R16G16B16A16_SFLOAT;
    for (int k = 0; k < n; k++) {
        if (f->comp) { i64 v = f->comp == 1 ? clampi(i[k], -(1ll << (z * 8 - 1)), (1ll << (z * 8 - 1)) - 1) : clampi(i[k], 0, (1ll << (z * 8)) - 1); memcpy(d + k * z, &v, (size_t)z); }
        else if (z == 1) d[k] = sn ? (u8)(i8)lrintf(fmaxf(-1, fminf(1, c[k])) * 127) : (u8)lrintf(sat(srgb_in(c[k])) * 255); else if (z == 2) { u16 v = hf ? to_half(c[k]) : sn ? (u16)(i16)lrintf(fmaxf(-1, fminf(1, c[k])) * 32767) : (u16)lrintf(sat(c[k]) * 65535); memcpy(d + k * 2, &v, 2); } else memcpy(d + k * 4, &c[k], 4);
    }
}
static void get_px(const GlFmt *f, const u8 *s, Px *p) {
    int n = f->base == GF_RGBA || f->base == GF_RGB ? 4 : f->base == GF_RG || f->base == GF_LA ? 2 : 1; float c[4] = { 0, 0, 0, 1 }; i64 i[4] = { 0, 0, 0, 1 };
    if (f->base == GF_DS) { memcpy(&p->f[0], s, 4); p->i[1] = s[4]; p->f[1] = (float)s[4]; p->i[0] = 0; return; }
    switch (f->vk) {
    case VK_FORMAT_A2B10G10R10_UNORM_PACK32: case VK_FORMAT_A2B10G10R10_UINT_PACK32: { u32 v = rd32(s); for (int k = 0; k < 3; k++) { i[k] = v >> (10 * k) & 1023; c[k] = (float)i[k] / 1023; } i[3] = v >> 30; c[3] = (float)i[3] / 3; break; }
    case VK_FORMAT_B10G11R11_UFLOAT_PACK32: { Px q; read_px(0x1907, 0x8C3B, s, &q); *p = q; return; } case VK_FORMAT_E5B9G9R9_UFLOAT_PACK32: { Px q; read_px(0x1907, 0x8C3E, s, &q); *p = q; return; }
    case VK_FORMAT_D16_UNORM: c[0] = (float)rd16(s) / 65535; break; case VK_FORMAT_D32_SFLOAT: memcpy(c, s, 4); break;
    default: { int z = f->bytes / n; bool sn = f->vk == VK_FORMAT_R8_SNORM || f->vk == VK_FORMAT_R8G8_SNORM || f->vk == VK_FORMAT_R8G8B8A8_SNORM || f->vk == VK_FORMAT_R16_SNORM || f->vk == VK_FORMAT_R16G16_SNORM || f->vk == VK_FORMAT_R16G16B16A16_SNORM, hf = f->vk == VK_FORMAT_R16_SFLOAT || f->vk == VK_FORMAT_R16G16_SFLOAT || f->vk == VK_FORMAT_R16G16B16A16_SFLOAT, g = f->comp == 1 || sn; get(z == 1 ? g ? 0x1400 : 0x1401 : z == 2 ? hf ? 0x140B : g ? 0x1402 : 0x1403 : f->comp ? g ? 0x1404 : 0x1405 : 0x1406, s, n, false, c, i); } }
    memcpy(p->f, c, 16); memcpy(p->i, i, 32);
    switch (f->base) { case GF_RGB: p->f[3] = 1; p->i[3] = 1; break; case GF_A: p->f[3] = c[0]; p->f[0] = 0; break; case GF_L: p->f[1] = p->f[2] = c[0]; break; case GF_LA: p->f[3] = c[1]; p->f[1] = p->f[2] = c[0]; break; case GF_I: p->f[1] = p->f[2] = p->f[3] = c[0]; break; default: break; }
}
static bool rgba8(const GlFmt *f) { return f->vk == VK_FORMAT_R8G8B8A8_UNORM || f->vk == VK_FORMAT_R8G8B8A8_SRGB; }
bool gl_px_in(const GlFmt *f, u32 fm, u32 t, const u8 *s, u8 *d, u32 n) {
    int z = gl_px_size(fm, t); if (!z || f->block > 1) return false; if (t == 0x8367 && fm != 0x8000) t = 0x1401;
    if (rgba8(f) && t == 0x1401) { // đường nhanh, chiếm gần hết ảnh của game
        u32 a = f->base == GF_RGB ? 0xff000000u : 0, v; if (fm == 0x1908) { if (!a) memcpy(d, s, n * 4ul); else for (u32 k = 0; k < n; k++) { v = rd32(s + k * 4ul) | a; memcpy(d + k * 4ul, &v, 4); } return true; }
        if (fm == 0x80E1) { for (u32 k = 0; k < n; k++) { v = rd32(s + k * 4ul); v = (v & 0xff00ff00u) | (v >> 16 & 255) | (v & 255) << 16 | a; memcpy(d + k * 4ul, &v, 4); } return true; }
        if (fm == 0x1907 || fm == 0x80E0) { int r = fm == 0x1907 ? 0 : 2; for (u32 k = 0; k < n; k++, s += 3, d += 4) { d[0] = s[r]; d[1] = s[1]; d[2] = s[2 - r]; d[3] = 255; } return true; } }
    if (f->bytes == z && t == 0x1401 && ((f->vk == VK_FORMAT_R8_UNORM && ((fm == 0x1903 && f->base == GF_R) || (fm == 0x1906 && f->base == GF_A) || (fm == 0x1909 && f->base == GF_L))) || (f->vk == VK_FORMAT_R8G8_UNORM && ((fm == 0x8227 && f->base == GF_RG) || (fm == 0x190A && f->base == GF_LA))))) { memcpy(d, s, (size_t)n * (size_t)z); return true; }
    if (t == 0x1406 && f->bytes == z && !f->comp && ((fm == 0x1908 && f->vk == VK_FORMAT_R32G32B32A32_SFLOAT && f->base == GF_RGBA) || (fm == 0x1903 && f->vk == VK_FORMAT_R32_SFLOAT))) { memcpy(d, s, (size_t)n * (size_t)z); return true; }
    for (u32 k = 0; k < n; k++) { Px p; read_px(fm, t, s + (size_t)k * (size_t)z, &p); if (fm == 0x1901) { p.i[1] = p.i[0]; p.f[0] = 0; } put_px(f, &p, d + (size_t)k * f->bytes); }
    return true;
}
bool gl_px_out(const GlFmt *f, u32 fm, u32 t, const u8 *s, u8 *d, u32 n) {
    int z = gl_px_size(fm, t), nc = ncomp(fm); if (!z || f->block > 1) return false; if (t == 0x8367) t = 0x1401;
    if (rgba8(f) && t == 0x1401 && (fm == 0x1908 || fm == 0x80E1)) { for (u32 k = 0; k < n; k++) { u32 v = rd32(s + k * 4ul); if (f->base == GF_RGB) v |= 0xff000000u; if (fm == 0x80E1) v = (v & 0xff00ff00u) | (v >> 16 & 255) | (v & 255) << 16; memcpy(d + k * 4ul, &v, 4); } return true; }
    for (u32 k = 0; k < n; k++) {
        Px p; get_px(f, s + (size_t)k * f->bytes, &p); u8 *o = d + (size_t)k * (size_t)z; int m[4] = { 0, 1, 2, 3 };
        switch (fm) { case 0x1904: m[0] = 1; break; case 0x1905: m[0] = 2; break; case 0x1906: m[0] = 3; break; case 0x80E0: case 0x80E1: case 0x8D9A: case 0x8D9B: m[0] = 2; m[2] = 0; break; case 0x1909: p.f[0] = fminf(1, p.f[0] + p.f[1] + p.f[2]); break; case 0x190A: m[1] = 3; break; case 0x8000: m[0] = 3; m[1] = 2; m[2] = 1; m[3] = 0; break; case 0x1901: m[0] = 1; p.f[1] = 0; break; default: break; }
        if (t == 0x84FA) { u32 v = (u32)((double)sat(p.f[0]) * 16777215.0 + 0.5) << 8 | (u32)(p.i[1] & 255); memcpy(o, &v, 4); continue; } if (t == 0x8DAD) { memcpy(o, &p.f[0], 4); u32 v = (u32)p.i[1]; memcpy(o + 4, &v, 4); continue; }
        if (t == 0x8363 || t == 0x8364) { u32 r = (u32)lrintf(sat(p.f[m[0]]) * 31), g = (u32)lrintf(sat(p.f[m[1]]) * 63), b = (u32)lrintf(sat(p.f[m[2]]) * 31); u16 v = (u16)(t == 0x8363 ? r << 11 | g << 5 | b : b << 11 | g << 5 | r); memcpy(o, &v, 2); continue; }
        if (t == 0x8368) { u32 v = 0; for (int j = 0; j < 4; j++) v |= (u32)lrintf(sat(p.f[m[j]]) * (j < 3 ? 1023 : 3)) << (10 * j); memcpy(o, &v, 4); continue; } if (t == 0x8C3B) { u32 v = to_small(p.f[0], 6) | to_small(p.f[1], 6) << 11 | to_small(p.f[2], 5) << 22; memcpy(o, &v, 4); continue; } if (packed(t)) return false;
        bool in = (fm >= 0x8D94 && fm <= 0x8D9B) || fm == 0x8228 || fm == 0x1901;
        for (int j = 0; j < nc; j++) { float v = p.f[m[j]]; i64 iv = p.i[m[j]]; switch (t) { case 0x1401: o[j] = in ? (u8)iv : (u8)lrintf(sat(v) * 255); break; case 0x1400: o[j] = in ? (u8)iv : (u8)(i8)lrintf(fmaxf(-1, fminf(1, v)) * 127); break; case 0x1402: case 0x1403: { u16 x = in ? (u16)iv : t == 0x1403 ? (u16)lrintf(sat(v) * 65535) : (u16)(i16)lrintf(fmaxf(-1, fminf(1, v)) * 32767); memcpy(o + j * 2, &x, 2); break; } case 0x140B: { u16 x = to_half(v); memcpy(o + j * 2, &x, 2); break; }
            case 0x1404: case 0x1405: { u32 x = in ? (u32)iv : t == 0x1405 ? (u32)((double)sat(v) * 4294967295.0) : (u32)(i32)((double)fmaxf(-1, fminf(1, v)) * 2147483647.0); memcpy(o + j * 4, &x, 4); break; } default: { float x = in ? (float)iv : v; memcpy(o + j * 4, &x, 4); } } }
    }
    return true;
}
static void bc_color(const u8 *s, u8 o[64], bool one) { u32 a = rd16(s), b = rd16(s + 2), bits = rd32(s + 4); int c[4][4]; for (int k = 0; k < 2; k++) { u32 v = k ? b : a; c[k][0] = (int)((v >> 11) * 255 + 15) / 31; c[k][1] = (int)((v >> 5 & 63) * 255 + 31) / 63; c[k][2] = (int)((v & 31) * 255 + 15) / 31; c[k][3] = 255; } for (int k = 0; k < 3; k++) { if (a > b || !one) { c[2][k] = (2 * c[0][k] + c[1][k] + 1) / 3; c[3][k] = (c[0][k] + 2 * c[1][k] + 1) / 3; } else { c[2][k] = (c[0][k] + c[1][k] + 1) / 2; c[3][k] = 0; } } c[2][3] = 255; c[3][3] = a > b || !one ? 255 : 0; for (int k = 0; k < 16; k++) for (int j = 0; j < 4; j++) o[k * 4 + j] = (u8)c[bits >> (2 * k) & 3][j]; }
static void bc_alpha(const u8 *s, u8 *o) { int a[8] = { s[0], s[1] }; u64 b = 0; for (int k = 0; k < 6; k++) b |= (u64)s[2 + k] << (8 * k); if (a[0] > a[1]) for (int k = 1; k < 7; k++) a[k + 1] = ((7 - k) * a[0] + k * a[1] + 3) / 7; else { for (int k = 1; k < 5; k++) a[k + 1] = ((5 - k) * a[0] + k * a[1] + 2) / 5; a[6] = 0; a[7] = 255; } for (int k = 0; k < 16; k++) o[k * 4] = (u8)a[b >> (3 * k) & 7]; }
void gl_bc_decode(u32 f, const u8 *s, u8 o[64]) {
    switch (f) { case 0x83F0: case 0x8C4C: case 0x83F1: case 0x8C4D: bc_color(s, o, true); if (f == 0x83F0 || f == 0x8C4C) for (int k = 0; k < 16; k++) o[k * 4 + 3] = 255; return; case 0x83F2: case 0x8C4E: bc_color(s + 8, o, false); for (int k = 0; k < 16; k++) o[k * 4 + 3] = (u8)((s[k / 2] >> (4 * (k & 1)) & 15) * 17); return; case 0x83F3: case 0x8C4F: bc_color(s + 8, o, false); bc_alpha(s, o + 3); return;
        case 0x8DBB: case 0x8DBD: memset(o, 0, 64); for (int k = 0; k < 16; k++) o[k * 4 + 3] = 255; bc_alpha(s, o); if (f == 0x8DBD) bc_alpha(s + 8, o + 1); return; default: memset(o, 128, 64); }
}
