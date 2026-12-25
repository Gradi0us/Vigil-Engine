// Ảnh BC1 tới BC7 cho GPU không đọc được chúng (Mali, phần lớn máy Android).
// Cách làm: một lớp mỏng nằm ngay trong bảng hàm Vulkan của Dev. Ảnh BC được tạo bằng định dạng thường cùng nội dung (hoặc ASTC 4x4 khi gpu.astc bật);
// mọi lệnh chép vào ảnh đi qua một compute shader mở khối trên GPU, đúng thứ tự trong command buffer. Direct3D 11 và 12 ở trên không phải biết gì.
// Đọc ngược ra byte BC cần bản gốc: giữ kèm khi còn trong hạn mức (xem raw_want), hết hạn mức thì ghi nhật ký một lần và từ đó giữ cho mọi ảnh.
// Cách mở khối viết theo Khronos Data Format Specification và tài liệu BC6H, BC7 của Microsoft.
#include "d3d_bc.h"
#include "toi_uu.h"
#include "bo_nho.h"
#include <pthread.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#define MIN(a, b) ((a) < (b) ? (a) : (b))
#define MAX(a, b) ((a) > (b) ? (a) : (b))

// Bảng phân vùng (bit k: điểm k thuộc vùng nào), điểm neo, mô tả tám chế độ BC7, thứ tự bit của mười bốn chế độ BC6H
static const u16 P2[64] = { 0xcccc, 0x8888, 0xeeee, 0xecc8, 0xc880, 0xfeec, 0xfec8, 0xec80, 0xc800, 0xffec, 0xfe80, 0xe800, 0xffe8, 0xff00, 0xfff0, 0xf000, 0xf710, 0x8e, 0x7100, 0x8ce, 0x8c, 0x7310, 0x3100, 0x8cce, 0x88c, 0x3110, 0x6666, 0x366c, 0x17e8, 0xff0, 0x718e, 0x399c, 0xaaaa, 0xf0f0, 0x5a5a, 0x33cc, 0x3c3c, 0x55aa, 0x9696, 0xa55a, 0x73ce, 0x13c8, 0x324c, 0x3bdc, 0x6996, 0xc33c, 0x9966, 0x660, 0x272, 0x4e4, 0x4e40, 0x2720, 0xc936, 0x936c, 0x39c6, 0x639c, 0x9336, 0x9cc6, 0x817e, 0xe718, 0xccf0, 0xfcc, 0x7744, 0xee22 };
static const u32 P3[64] = { 0xaa685050, 0x6a5a5040, 0x5a5a4200, 0x5450a0a8, 0xa5a50000, 0xa0a05050, 0x5555a0a0, 0x5a5a5050, 0xaa550000, 0xaa555500, 0xaaaa5500, 0x90909090, 0x94949494, 0xa4a4a4a4, 0xa9a59450, 0x2a0a4250, 0xa5945040, 0xa425054, 0xa5a5a500, 0x55a0a0a0, 0xa8a85454, 0x6a6a4040, 0xa4a45000, 0x1a1a0500, 0x50a4a4, 0xaaa59090, 0x14696914, 0x69691400, 0xa08585a0, 0xaa821414, 0x50a4a450, 0x6a5a0200, 0xa9a58000, 0x5090a0a8, 0xa8a09050, 0x24242424, 0xaa5500, 0x24924924, 0x24499224, 0x50a50a50, 0x500aa550, 0xaaaa4444, 0x66660000, 0xa5a0a5a0, 0x50a050a0, 0x69286928, 0x44aaaa44, 0x66666600, 0xaa444444, 0x54a854a8, 0x95809580, 0x96969600, 0xa85454a8, 0x80959580, 0xaa141414, 0x96960000, 0xaaaa1414, 0xa05050a0, 0xa0a5a5a0, 0x96000000, 0x40804080, 0xa9a8a9a8, 0xaaaaaa44, 0x2a4a5254 };
static const u16 AN[64] = { 0xf3f, 0x83f, 0x8ff, 0x3ff, 0xf8f, 0xf3f, 0x3ff, 0x8ff, 0xf8f, 0xf8f, 0xf6f, 0xf6f, 0xf6f, 0xf5f, 0xf3f, 0x83f, 0xf3f, 0x832, 0xf88, 0x3f2, 0xf32, 0x838, 0xf68, 0x8af, 0x352, 0xf88, 0x682, 0xa62, 0xf88, 0xf58, 0xaf2, 0x8f2, 0xf8f, 0x3ff, 0xf36, 0xa58, 0xa62, 0x8a8, 0x98f, 0xaff, 0x6f2, 0xf38, 0x8f2, 0xf52, 0x3f2, 0x6ff, 0x6ff, 0x8f6, 0xf36, 0x3f2, 0xf56, 0xf58, 0xf5f, 0xf8f, 0xf52, 0xfa2, 0xf5f, 0xfaf, 0xf8f, 0xfdf, 0x3ff, 0xfc2, 0xf32, 0x83f };
static const u32 M7[8] = { 0xd0413, 0xe061a, 0x8051b, 0x9071a, 0x6865c1, 0x488741, 0x117701, 0x9551a };
static const u16 R6[236] = { 0x146, 0x14a, 0x14b, 0xa00, 0xa04, 0xa08, 0x501, 0x147, 0x406, 0x505, 0x10b, 0x407, 0x509, 0x11b, 0x40a, 0x502, 0x12b, 0x503, 0x13b, 0x156, 0x147, 0x157, 0x700, 0x10b, 0x11b, 0x14a, 0x704, 0x15a, 0x12b, 0x146, 0x708, 0x13b, 0x15b, 0x14b, 0x601, 0x406, 0x605, 0x407, 0x609, 0x40a, 0x602, 0x603, 0xa00, 0xa04, 0xa08, 0x501, 0x1a0, 0x406, 0x405, 0x1a4, 0x10b, 0x407, 0x409, 0x1a8, 0x11b, 0x40a, 0x502, 0x12b, 0x503, 0x13b, 0xa00, 0xa04, 0xa08, 0x401, 0x1a0, 0x147, 0x406, 0x505, 0x1a4, 0x407, 0x409, 0x1a8, 0x11b, 0x40a, 0x402, 0x10b, 0x12b, 0x403, 0x146, 0x13b, 0xa00, 0xa04, 0xa08, 0x401, 0x1a0, 0x14a, 0x406, 0x405, 0x1a4, 0x10b, 0x407, 0x509, 0x1a8, 0x40a, 0x402, 0x11b, 0x12b, 0x403, 0x14b, 0x13b, 0x900, 0x14a, 0x904, 0x146, 0x908, 0x14b, 0x501, 0x147, 0x406, 0x505, 0x10b, 0x407, 0x509, 0x11b, 0x40a, 0x502, 0x12b, 0x503, 0x13b, 0x800, 0x147, 0x14a, 0x804, 0x12b, 0x146, 0x808, 0x13b, 0x14b, 0x601, 0x406, 0x505, 0x10b, 0x407, 0x509, 0x11b, 0x40a, 0x602, 0x603, 0x800, 0x10b, 0x14a, 0x804, 0x156, 0x146, 0x808, 0x157, 0x14b, 0x501, 0x147, 0x406, 0x605, 0x407, 0x509, 0x11b, 0x40a, 0x502, 0x12b, 0x503, 0x13b, 0x800, 0x11b, 0x14a, 0x804, 0x15a, 0x146, 0x808, 0x15b, 0x14b, 0x501, 0x147, 0x406, 0x505, 0x10b, 0x407, 0x609, 0x40a, 0x502, 0x12b, 0x503, 0x13b, 0x600, 0x147, 0x10b, 0x11b, 0x14a, 0x604, 0x156, 0x15a, 0x12b, 0x146, 0x608, 0x157, 0x13b, 0x15b, 0x14b, 0x601, 0x406, 0x605, 0x407, 0x609, 0x40a, 0x602, 0x603, 0xa00, 0xa04, 0xa08, 0xa01, 0xa05, 0xa09, 0xa00, 0xa04, 0xa08, 0x901, 0x1a0, 0x905, 0x1a4, 0x909, 0x1a8, 0xa00, 0xa04, 0xa08, 0x801, 0x12a0, 0x805, 0x12a4, 0x809, 0x12a8, 0xa00, 0xa04, 0xa08, 0x401, 0x16a0, 0x405, 0x16a4, 0x409, 0x16a8 };
static const u32 I6[32] = { 0xaaae600, 0xcc7ee13, 0x8abe42a, 0x154a0ccb, 0, 0, 0xa8be83c, 0x132b52d1, 0, 0, 0x88be850, 0x110c52da, 0, 0, 0xaa9e664, 0x89052e3, 0, 0, 0xac8e677, 0, 0, 0, 0xca8ea8a, 0, 0, 0, 0xaa8ea9f, 0, 0, 0, 0xcc6aeb4, 0 };
static const u16 D6[32] = { 0x555, 0x666, 0x445, 0xaaa, 0, 0, 0x454, 0x999, 0, 0, 0x544, 0x888, 0, 0, 0x555, 0x444, 0, 0, 0x556, 0, 0, 0, 0x565, 0, 0, 0, 0x655, 0, 0, 0, 0x666, 0 };
// ======== CPU ========
static const u8 W2[4] = { 0, 21, 43, 64 }, W3[8] = { 0, 9, 18, 27, 37, 46, 55, 64 }, W4[16] = { 0, 4, 9, 13, 17, 21, 26, 30, 34, 38, 43, 47, 51, 55, 60, 64 };
static inline int weight(u32 n, u32 i) { return n == 2 ? W2[i & 3] : n == 3 ? W3[i & 7] : W4[i & 15]; }
typedef struct { u64 w[2]; u32 at; } Bits;
static inline u32 bits(Bits *b, u32 n) { if (!n) return 0; u32 k = b->at >> 6, s = b->at & 63; u64 v = b->w[k] >> s; if (s + n > 64) v |= b->w[1] << (64 - s); b->at += n; return (u32)v & ((1u << n) - 1); }
static inline u32 rd16(const u8 *p) { return p[0] | (u32)p[1] << 8; }
static void color_block(const u8 *s, u8 *o, bool one) {
    u32 x = rd16(s), y = rd16(s + 2), b = rd16(s + 4) | rd16(s + 6) << 16, c0[3] = { x >> 11, x >> 5 & 63, x & 31 }, c1[3] = { y >> 11, y >> 5 & 63, y & 31 }; static const u32 m[3] = { 31, 63, 31 }; u8 c[4][4]; const bool four = !one || x > y;
    for (int k = 0; k < 3; k++) {
        c[0][k] = (u8)((c0[k] * 510 + m[k]) / (2 * m[k])); c[1][k] = (u8)((c1[k] * 510 + m[k]) / (2 * m[k]));
        if (four) { c[2][k] = (u8)(((2 * c0[k] + c1[k]) * 510 + 3 * m[k]) / (6 * m[k])); c[3][k] = (u8)(((c0[k] + 2 * c1[k]) * 510 + 3 * m[k]) / (6 * m[k])); } else { c[2][k] = (u8)(((c0[k] + c1[k]) * 510 + 2 * m[k]) / (4 * m[k])); c[3][k] = 0; }
    }
    c[0][3] = c[1][3] = c[2][3] = 255; c[3][3] = four ? 255 : 0; u32 p[4]; memcpy(p, c, 16); for (int k = 0; k < 16; k++, b >>= 2) memcpy(o + k * 4, &p[b & 3], 4);
}
static int near_div(int n, int d) { return n >= 0 ? (n + d / 2) / d : -((d / 2 - n) / d); }
static void alpha_block(const u8 *s, u8 *o, int step, bool sn) {
    int ra = sn ? (i8)s[0] : s[0], rb = sn ? (i8)s[1] : s[1], a = MAX(ra, sn ? -127 : 0), b = MAX(rb, sn ? -127 : 0); u8 al[8] = { (u8)a, (u8)b };
    if (ra > rb) for (int k = 1; k < 7; k++) al[k + 1] = (u8)near_div((7 - k) * a + k * b, 7);
    else { for (int k = 1; k < 5; k++) al[k + 1] = (u8)near_div((5 - k) * a + k * b, 5); al[6] = sn ? 0x81 : 0; al[7] = sn ? 127 : 255; }
    u64 v = 0; for (int k = 0; k < 6; k++) v |= (u64)s[2 + k] << (8 * k);
    for (int k = 0; k < 16; k++, v >>= 3) o[k * step] = al[v & 7];
}
static void bc7_block(const u8 *s, u8 *o) {
    if (!s[0]) { memset(o, 0, 64); return; }
    Bits b; memcpy(b.w, s, 16); u32 mode = (u32)__builtin_ctz(s[0]), m = M7[mode]; b.at = mode + 1;
    u32 ns = m & 3, part = bits(&b, m >> 2 & 7), rot = bits(&b, m >> 5 & 3), sel = bits(&b, m >> 7 & 1), cb = m >> 8 & 15, ab = m >> 12 & 15, ib = m >> 18 & 7, ib2 = m >> 21 & 7, e[6][4], pb = 0;
    for (u32 c = 0; c < 3; c++) for (u32 k = 0; k < 2 * ns; k++) e[k][c] = bits(&b, cb);
    for (u32 k = 0; k < 2 * ns; k++) e[k][3] = ab ? bits(&b, ab) : 255;
    if (m >> 16 & 1) { pb = 1; for (u32 k = 0; k < 2 * ns; k++) { u32 q = bits(&b, 1); for (int c = 0; c < (ab ? 4 : 3); c++) e[k][c] = e[k][c] << 1 | q; } }
    if (m >> 17 & 1) { pb = 1; for (u32 k = 0; k < ns; k++) { u32 q = bits(&b, 1); for (int j = 0; j < 2; j++) for (int c = 0; c < 3; c++) e[2 * k + (u32)j][c] = e[2 * k + (u32)j][c] << 1 | q; } }
    for (u32 k = 0; k < 2 * ns; k++) for (int c = 0; c < (ab ? 4 : 3); c++) { u32 n = (c < 3 ? cb : ab) + pb; e[k][c] <<= 8 - n; e[k][c] |= e[k][c] >> n; }
    u32 an = AN[part], sub = ns == 2 ? P2[part] : ns == 3 ? P3[part] : 0; u8 i1[16], i2[16] = { 0 };
    for (u32 k = 0; k < 16; k++) i1[k] = (u8)bits(&b, k == 0 || (ns == 2 && k == (an & 15)) || (ns == 3 && (k == (an >> 4 & 15) || k == (an >> 8 & 15))) ? ib - 1 : ib);
    if (ib2) for (u32 k = 0; k < 16; k++) i2[k] = (u8)bits(&b, k ? ib2 : ib2 - 1);
    for (u32 k = 0; k < 16; k++, o += 4) {
        u32 g = ns == 2 ? sub >> k & 1 : ns == 3 ? sub >> (2 * k) & 3 : 0; int wc = weight(ib, i1[k]), wa = wc; if (ib2) { int q = weight(ib2, i2[k]); if (sel) wc = q; else wa = q; }
        const u32 *x = e[2 * g], *y = e[2 * g + 1]; for (int c = 0; c < 4; c++) { int w = c < 3 ? wc : wa; o[c] = (u8)(((64 - w) * (int)x[c] + w * (int)y[c] + 32) >> 6); }
        if (rot) { u8 t = o[3]; o[3] = o[rot - 1]; o[rot - 1] = t; }
    }
}
static inline int sext(int v, u32 n) { return (int)((u32)v << (32 - n)) >> (32 - n); }
static int unq(int c, u32 b, bool sn) {
    if (!sn) return b >= 15 || !c ? c : c == (1 << b) - 1 ? 0xffff : (int)((((u32)c << 16) + 0x8000) >> b);
    if (b >= 16 || !c) return c;
    int a = c < 0 ? -c : c, q = a >= (1 << (b - 1)) - 1 ? 0x7fff : ((a << 15) + 0x4000) >> (b - 1); return c < 0 ? -q : q;
}
static void bc6_block(const u8 *s, u16 *o, bool sn) { // ra RGBA16F, A = 1
    Bits b; memcpy(b.w, s, 16); u32 mode = (s[0] & 3) < 2 ? s[0] & 3 : s[0] & 31, inf = I6[mode]; b.at = mode < 2 ? 2 : 5;
    if (!inf) { for (int k = 0; k < 16; k++) { o[k * 4] = o[k * 4 + 1] = o[k * 4 + 2] = 0; o[k * 4 + 3] = 0x3c00; } return; }
    int f[12] = { 0 }, e[4][3];
    for (u32 r = inf & 511, n = r + (inf >> 9 & 31); r < n; r++) { u32 q = R6[r], c = q >> 8 & 15, v = bits(&b, c); if (q & 0x1000) { u32 t = 0; for (u32 k = 0; k < c; k++) t |= (v >> k & 1) << (c - 1 - k); v = t; } f[q & 15] |= (int)(v << (q >> 4 & 15)); }
    const bool tr = inf & 0x4000, two = inf & 0x8000; const u32 ep = inf >> 16 & 31, part = two ? bits(&b, 5) : 0, dd = D6[mode];
    for (u32 c = 0; c < 3; c++) {
        u32 db = dd >> (4 * c) & 15; int base = sn ? sext(f[c * 4], ep) : f[c * 4];
        for (u32 k = 0; k < 4; k++) { int v = f[c * 4 + k]; if (!k) v = base; else { if (sn || tr) v = sext(v, db); if (tr) { v = (v + base) & (int)((1u << ep) - 1); if (sn) v = sext(v, ep); } } e[k][c] = unq(v, ep, sn); }
    }
    u32 an = AN[part] & 15, n = two ? 3 : 4;
    for (u32 k = 0; k < 16; k++) {
        u32 g = two ? P2[part] >> k & 1 : 0; int w = weight(n, bits(&b, !k || (two && k == an) ? n - 1 : n));
        for (int c = 0; c < 3; c++) { int v = ((64 - w) * e[2 * g][c] + w * e[2 * g + 1][c] + 32) >> 6; o[k * 4 + (u32)c] = (u16)(!sn ? v * 31 >> 6 : v < 0 ? (-v * 31 >> 5) | 0x8000 : v * 31 >> 5); }
        o[k * 4 + 3] = 0x3c00;
    }
}
static int kind_of(VkFormat f) { // số KIND của shader, -1 nếu không phải BC
    switch ((int)f) {
    case VK_FORMAT_BC1_RGB_UNORM_BLOCK: case VK_FORMAT_BC1_RGB_SRGB_BLOCK: case VK_FORMAT_BC1_RGBA_UNORM_BLOCK: case VK_FORMAT_BC1_RGBA_SRGB_BLOCK: return 0;
    case VK_FORMAT_BC2_UNORM_BLOCK: case VK_FORMAT_BC2_SRGB_BLOCK: return 1; case VK_FORMAT_BC3_UNORM_BLOCK: case VK_FORMAT_BC3_SRGB_BLOCK: return 2;
    case VK_FORMAT_BC4_UNORM_BLOCK: return 3; case VK_FORMAT_BC4_SNORM_BLOCK: return 4; case VK_FORMAT_BC5_UNORM_BLOCK: return 5; case VK_FORMAT_BC5_SNORM_BLOCK: return 6;
    case VK_FORMAT_BC6H_UFLOAT_BLOCK: return 7; case VK_FORMAT_BC6H_SFLOAT_BLOCK: return 8; case VK_FORMAT_BC7_UNORM_BLOCK: case VK_FORMAT_BC7_SRGB_BLOCK: return 9;
    }
    return -1;
}
static bool is_srgb(VkFormat f) { return f == VK_FORMAT_BC1_RGB_SRGB_BLOCK || f == VK_FORMAT_BC1_RGBA_SRGB_BLOCK || f == VK_FORMAT_BC2_SRGB_BLOCK || f == VK_FORMAT_BC3_SRGB_BLOCK || f == VK_FORMAT_BC7_SRGB_BLOCK; }
bool bc_is(VkFormat f) { return kind_of(f) >= 0; }
u32 bc_bytes(VkFormat f) { int k = kind_of(f); return k == 0 || k == 3 || k == 4 ? 8 : 16; }
VkFormat bc_plain(VkFormat f) {
    switch (kind_of(f)) { case -1: return f; case 3: return VK_FORMAT_R8_UNORM; case 4: return VK_FORMAT_R8_SNORM; case 5: return VK_FORMAT_R8G8_UNORM; case 6: return VK_FORMAT_R8G8_SNORM; case 7: case 8: return VK_FORMAT_R16G16B16A16_SFLOAT; }
    return is_srgb(f) ? VK_FORMAT_R8G8B8A8_SRGB : VK_FORMAT_R8G8B8A8_UNORM;
}
u32 bc_texel(VkFormat f) { int k = kind_of(f); return k == 3 || k == 4 ? 1 : k == 5 || k == 6 ? 2 : k == 7 || k == 8 ? 8 : 4; }
void bc_block(VkFormat f, const u8 *s, u8 *o) {
    switch (kind_of(f)) {
    case 0: color_block(s, o, true); break;
    case 1: color_block(s + 8, o, false); for (int k = 0; k < 16; k++) o[k * 4 + 3] = (u8)((s[k / 2] >> (4 * (k & 1)) & 15) * 17); break;
    case 2: color_block(s + 8, o, false); alpha_block(s, o + 3, 4, false); break;
    case 3: alpha_block(s, o, 1, false); break; case 4: alpha_block(s, o, 1, true); break;
    case 5: alpha_block(s, o, 2, false); alpha_block(s + 8, o + 1, 2, false); break; case 6: alpha_block(s, o, 2, true); alpha_block(s + 8, o + 1, 2, true); break;
    case 7: case 8: { u16 t[64]; bc6_block(s, t, f == VK_FORMAT_BC6H_SFLOAT_BLOCK); memcpy(o, t, 128); break; }
    case 9: bc7_block(s, o); break;
    }
}
typedef struct { VkFormat f; const u8 *s; u64 row; u32 w, h; u8 *d; u64 drow; _Atomic u32 next; } Job;
static void *job_run(void *p) {
    extern void role_worker(void) __attribute__((weak)); if (role_worker) role_worker();
    Job *j = p; const u32 bb = bc_bytes(j->f), tb = bc_texel(j->f), bh = (j->h + 3) / 4, bw = (j->w + 3) / 4; u8 px[128];
    for (u32 y; (y = atomic_fetch_add(&j->next, 8)) < bh;) for (u32 r = y; r < bh && r < y + 8; r++) for (u32 x = 0; x < bw; x++) {
        bc_block(j->f, j->s + r * j->row + (u64)x * bb, px); u32 nx = MIN(4u, j->w - x * 4) * tb, ny = MIN(4u, j->h - r * 4);
        for (u32 k = 0; k < ny; k++) memcpy(j->d + (u64)(r * 4 + k) * j->drow + (u64)x * 4 * tb, px + k * 4 * tb, nx);
    }
    return NULL;
}
void bc_decode(VkFormat f, const u8 *s, u64 row, u32 w, u32 h, u8 *d, u64 drow, int threads) {
    Job j = { .f = f, .s = s, .row = row, .w = w, .h = h, .d = d, .drow = drow }; pthread_t t[8]; int n = 0; if (threads > 8) threads = 8; if ((u64)w * h < 1 << 16) threads = 1;
    pthread_attr_t a; pthread_attr_init(&a); pthread_attr_setstacksize(&a, 256 << 10); while (n < threads - 1 && !pthread_create(&t[n], &a, job_run, &j)) n++; pthread_attr_destroy(&a);
    job_run(&j); while (n) pthread_join(t[--n], NULL);
}

// ======== shader ========
#if 0 // nguồn GLSL. Dựng: glslangValidator -V --target-env vulkan1.3 -g0. Chỗ //TABLES là các bảng ở trên, viết lại thành const uint X[] = uint[](...)
#version 460
#extension GL_EXT_buffer_reference : require
#extension GL_EXT_buffer_reference_uvec2 : require
layout(local_size_x = 8, local_size_y = 8) in;
layout(constant_id = 0) const uint KIND = 9u; // 0 BC1, 1 BC2, 2 BC3, 3 BC4, 4 BC4S, 5 BC5, 6 BC5S, 7 BC6HU, 8 BC6HS, 9 BC7
layout(constant_id = 1) const uint ASTC = 0u; // 1: nén lại thành khối ASTC 4x4 LDR thay vì ghi điểm
layout(buffer_reference, std430, buffer_reference_align = 4) buffer Buf { uint v[]; };
layout(push_constant) uniform Push { uvec2 src, dst; uint bw, bh, row, slice, drow, dslice; } p; // row, slice: byte; drow, dslice: byte
//TABLES
uint w[4], at;
uint bits(uint n) { if (n == 0u) return 0u; uint k = at >> 5, s = at & 31u, v = w[k] >> s; if (s + n > 32u) v |= w[k + 1u] << (32u - s); at += n; return v & ((1u << n) - 1u); }
uint px[16]; uvec2 px64[16];
void color(uint a, uint b, bool one) {
    uint x = a & 0xffffu, y = a >> 16; uvec3 c0 = uvec3(x >> 11, x >> 5 & 63u, x & 31u), c1 = uvec3(y >> 11, y >> 5 & 63u, y & 31u); const uvec3 m = uvec3(31u, 63u, 31u); uint c[4];
    bool four = !one || x > y; uvec3 q0 = (c0 * 510u + m) / (2u * m), q1 = (c1 * 510u + m) / (2u * m), q2, q3; uint a3 = 0xff000000u;
    if (four) { q2 = ((2u * c0 + c1) * 510u + 3u * m) / (6u * m); q3 = ((c0 + 2u * c1) * 510u + 3u * m) / (6u * m); } else { q2 = ((c0 + c1) * 510u + 2u * m) / (4u * m); q3 = uvec3(0u); a3 = 0u; }
    c[0] = q0.x | q0.y << 8 | q0.z << 16 | 0xff000000u; c[1] = q1.x | q1.y << 8 | q1.z << 16 | 0xff000000u; c[2] = q2.x | q2.y << 8 | q2.z << 16 | 0xff000000u; c[3] = q3.x | q3.y << 8 | q3.z << 16 | a3;
    for (uint k = 0u; k < 16u; k++) px[k] = c[b >> (2u * k) & 3u];
}
int al[8];
int near(int n, int d) { return n >= 0 ? (n + d / 2) / d : -((d / 2 - n) / d); }
void alpha(uint lo, uint hi, bool sn, uint shift, bool keep) { // 8 mức; ghi vào byte shift của px
    int a = sn ? max(bitfieldExtract(int(lo), 0, 8), -127) : int(lo & 255u), b = sn ? max(bitfieldExtract(int(lo), 8, 8), -127) : int(lo >> 8 & 255u);
    bool more = sn ? bitfieldExtract(int(lo), 0, 8) > bitfieldExtract(int(lo), 8, 8) : a > b; al[0] = a; al[1] = b;
    if (more) { for (int k = 1; k < 7; k++) al[k + 1] = near((7 - k) * a + k * b, 7); } else { for (int k = 1; k < 5; k++) al[k + 1] = near((5 - k) * a + k * b, 5); al[6] = sn ? -127 : 0; al[7] = sn ? 127 : 255; }
    for (uint k = 0u; k < 16u; k++) { uint s = 16u + 3u * k, i = s >= 32u ? hi >> (s - 32u) : s > 29u ? lo >> s | hi << (32u - s) : lo >> s; uint v = uint(al[i & 7u]) & 255u; px[k] = (keep ? px[k] : 0u) | v << shift; }
}
int wt(uint n, uint i) { return n == 2u ? int(0x402b1500u >> (8u * i) & 255u) : n == 3u ? int((i < 4u ? 0x1b120900u : 0x40372e25u) >> (8u * (i & 3u)) & 255u) : int((i < 4u ? 0x0d090400u : i < 8u ? 0x1e1a1511u : i < 12u ? 0x2f2b2622u : 0x403c3733u) >> (8u * (i & 3u)) & 255u); }
void bc7() {
    at = 0u; if ((w[0] & 255u) == 0u) { for (uint k = 0u; k < 16u; k++) px[k] = 0u; return; }
    uint mode = uint(findLSB(w[0] & 255u)), m = M7[mode]; at = mode + 1u; uint ns = m & 3u, part = bits(m >> 2 & 7u), rot = bits(m >> 5 & 3u), sel = bits(m >> 7 & 1u), cb = m >> 8 & 15u, ab = m >> 12 & 15u, ib = m >> 18 & 7u, ib2 = m >> 21 & 7u;
    if (mode == 0u) part &= 15u;
    uvec4 e[6]; for (uint k = 0u; k < 6u; k++) e[k] = uvec4(0u, 0u, 0u, 255u);
    for (uint c = 0u; c < 3u; c++) for (uint k = 0u; k < 2u * ns; k++) e[k][c] = bits(cb);
    if (ab != 0u) for (uint k = 0u; k < 2u * ns; k++) e[k].w = bits(ab);
    uint pb = 0u;
    if ((m >> 16 & 1u) != 0u) { pb = 1u; for (uint k = 0u; k < 2u * ns; k++) { uint q = bits(1u); e[k].xyz = e[k].xyz << 1 | q; if (ab != 0u) e[k].w = e[k].w << 1 | q; } }
    if ((m >> 17 & 1u) != 0u) { pb = 1u; for (uint k = 0u; k < ns; k++) { uint q = bits(1u); e[2u * k].xyz = e[2u * k].xyz << 1 | q; e[2u * k + 1u].xyz = e[2u * k + 1u].xyz << 1 | q; } }
    uint nc = cb + pb, na = ab + pb; for (uint k = 0u; k < 2u * ns; k++) { e[k].xyz <<= 8u - nc; e[k].xyz |= e[k].xyz >> nc; if (ab != 0u) { e[k].w <<= 8u - na; e[k].w |= e[k].w >> na; } }
    uint an = AN[part], i1[16], i2[16], sub[16];
    for (uint k = 0u; k < 16u; k++) { uint s = ns == 1u ? 0u : ns == 2u ? P2[part] >> k & 1u : P3[part] >> (2u * k) & 3u; sub[k] = s; bool anc = k == 0u || (ns == 2u && k == (an & 15u)) || (ns == 3u && (k == (an >> 4 & 15u) || k == (an >> 8 & 15u))); i1[k] = bits(anc ? ib - 1u : ib); }
    if (ib2 != 0u) for (uint k = 0u; k < 16u; k++) i2[k] = bits(k == 0u ? ib2 - 1u : ib2);
    for (uint k = 0u; k < 16u; k++) {
        int wc = wt(ib, i1[k]), wa = wc; if (ib2 != 0u) { int o = wt(ib2, i2[k]); if (sel != 0u) wc = o; else wa = o; }
        ivec4 a = ivec4(e[2u * sub[k]]), b = ivec4(e[2u * sub[k] + 1u]), v = ivec4(((64 - wc) * a.xyz + wc * b.xyz + 32) >> 6, ((64 - wa) * a.w + wa * b.w + 32) >> 6);
        if (rot == 1u) v = v.wyzx; else if (rot == 2u) v = v.xwzy; else if (rot == 3u) v = v.xywz;
        px[k] = uint(v.x) | uint(v.y) << 8 | uint(v.z) << 16 | uint(v.w) << 24;
    }
}
int sx(int v, uint n) { return bitfieldExtract(v, 0, int(n)); }
int unq(int c, uint b, bool sn) {
    if (!sn) { if (b >= 15u || c == 0) return c; if (c == (1 << b) - 1) return 0xffff; return ((c << 16) + 0x8000) >> b; }
    if (b >= 16u || c == 0) return c; bool neg = c < 0; int a = neg ? -c : c, q = a >= (1 << (b - 1u)) - 1 ? 0x7fff : ((a << 15) + 0x4000) >> (b - 1u); return neg ? -q : q;
}
void bc6(bool sn) {
    uint mode = (w[0] & 3u) < 2u ? w[0] & 3u : w[0] & 31u, inf = I6[mode]; at = mode < 2u ? 2u : 5u; if (inf == 0u) { for (uint k = 0u; k < 16u; k++) px64[k] = uvec2(0u, 0x3c000000u); return; }
    int f[12]; for (uint k = 0u; k < 12u; k++) f[k] = 0;
    for (uint r = inf & 511u, n = r + (inf >> 9 & 31u); r < n; r++) { uint q = R6[r], c = q >> 8 & 15u, v = bits(c); if ((q & 0x1000u) != 0u) v = bitfieldReverse(v) >> (32u - c); f[q & 15u] |= int(v << (q >> 4 & 15u)); }
    bool tr = (inf & 0x4000u) != 0u, two = (inf & 0x8000u) != 0u; uint ep = inf >> 16 & 31u, part = 0u, dd = D6[mode]; if (two) part = bits(5u);
    ivec3 e[4]; for (uint c = 0u; c < 3u; c++) { uint db = dd >> (4u * c) & 15u; int base = f[c * 4u]; if (sn) base = sx(base, ep);
        for (uint k = 0u; k < 4u; k++) { int v = f[c * 4u + k]; if (k == 0u) v = base; else { if (sn || tr) v = sx(v, db); if (tr) { v = (v + base) & int((1u << ep) - 1u); if (sn) v = sx(v, ep); } } e[k][c] = unq(v, ep, sn); } }
    uint an = AN[part] & 15u;
    for (uint k = 0u; k < 16u; k++) {
        uint s = two ? P2[part] >> k & 1u : 0u, n = two ? 3u : 4u, i = bits(k == 0u || (two && k == an) ? n - 1u : n); int g = wt(n, i); ivec3 v = ((64 - g) * e[2u * s] + g * e[2u * s + 1u] + 32) >> 6; uvec3 h;
        for (uint c = 0u; c < 3u; c++) h[c] = !sn ? uint(v[c] * 31 >> 6) : v[c] < 0 ? uint((-v[c]) * 31 >> 5) | 0x8000u : uint(v[c] * 31 >> 5);
        px64[k] = uvec2(h.x | h.y << 16, h.z | 0x3c000000u);
    }
}
// ASTC 4x4, một phân vùng, đầu mút 8 bit: khối đặc thì đúng tuyệt đối (void extent); còn lại thử 8 mức (chỉ màu) và 4 mức (cả độ trong), lấy cái lệch ít nhất
uint o[4];
void put(uint a, uint v, uint n) { uint k = a >> 5, s = a & 31u; o[k] |= v << s; if (s + n > 32u) o[k + 1u] |= v >> (32u - s); }
void astc() {
    vec4 c[16], lo = vec4(255.0), hi = vec4(0.0), mid = vec4(0.0); for (uint k = 0u; k < 16u; k++) { c[k] = vec4(px[k] & 255u, px[k] >> 8 & 255u, px[k] >> 16 & 255u, px[k] >> 24); lo = min(lo, c[k]); hi = max(hi, c[k]); mid += c[k]; } mid /= 16.0;
    if (lo == hi) { uvec4 v = uvec4(lo) * 257u; o[0] = 0xfffffdfcu; o[1] = 0xffffffffu; o[2] = v.x | v.y << 16; o[3] = v.z | v.w << 16; return; }
    bool solid = lo.w == 255.0; vec4 ax; mat4 m = mat4(0.0); for (uint k = 0u; k < 16u; k++) { vec4 d = c[k] - mid; m += outerProduct(d, d); } uint big = 0u; for (uint k = 1u; k < 4u; k++) if (m[k][k] > m[big][big]) big = k; ax = m[big]; for (uint k = 0u; k < 12u; k++) { vec4 t = m * ax; float q = max(max(abs(t.x), abs(t.y)), max(abs(t.z), abs(t.w))); if (q > 0.0) ax = t / q; } ax = normalize(ax);
    float best = 1e30; uint bi[16]; uvec4 b0 = uvec4(0u), b1 = uvec4(0u); uint bn = 2u;
    for (uint n = solid ? 3u : 2u; n >= 2u; n--) {
        float a = 1e9, b = -1e9; for (uint k = 0u; k < 16u; k++) { float t = dot(c[k] - mid, ax); a = min(a, t); b = max(b, t); } vec4 e0 = mid + ax * a, e1 = mid + ax * b; float top = float((1u << n) - 1u);
        for (uint pass = 0u; pass < 5u; pass++) {
            vec4 q0 = clamp(round(e0), 0.0, 255.0), q1 = clamp(round(e1), 0.0, 255.0); if (dot(q0.xyz, vec3(1.0)) > dot(q1.xyz, vec3(1.0))) { vec4 t = q0; q0 = q1; q1 = t; }
            vec4 d = q1 - q0; float dd = max(dot(d, d), 1e-6), err = 0.0, aa = 0.0, ab = 0.0, bb = 0.0; vec4 xa = vec4(0.0), xb = vec4(0.0); uint ix[16];
            for (uint k = 0u; k < 16u; k++) { uint i = uint(clamp(round(dot(c[k] - q0, d) / dd * top), 0.0, top)); float w = float(wt(n, i)) / 64.0; vec4 z = q0 + d * w - c[k]; err += dot(z, z); ix[k] = i; aa += (1.0 - w) * (1.0 - w); ab += w * (1.0 - w); bb += w * w; xa += c[k] * (1.0 - w); xb += c[k] * w; }
            if (err < best) { best = err; bi = ix; b0 = uvec4(q0); b1 = uvec4(q1); bn = n; }
            float det = aa * bb - ab * ab; if (abs(det) < 1e-4) break; e0 = (xa * bb - xb * ab) / det; e1 = (xb * aa - xa * ab) / det;
        }
    }
    o[0] = (bn == 3u ? 0x53u : 0x42u) | (solid ? 8u : 12u) << 13; for (uint k = 0u; k < (solid ? 3u : 4u); k++) { put(17u + 16u * k, b0[k], 8u); put(25u + 16u * k, b1[k], 8u); }
    for (uint k = 0u; k < 16u; k++) for (uint j = 0u; j < bn; j++) { uint a = 127u - k * bn - j; o[a >> 5] |= (bi[k] >> j & 1u) << (a & 31u); }
}
void main() {
    uvec3 g = gl_GlobalInvocationID; if (g.x >= p.bw || g.y >= p.bh) return;
    const bool small = KIND == 0u || KIND == 3u || KIND == 4u; Buf s = Buf(p.src), d = Buf(p.dst); uint from = (g.z * p.slice + g.y * p.row) / 4u + g.x * (small ? 2u : 4u);
    w[0] = s.v[from]; w[1] = s.v[from + 1u]; if (!small) { w[2] = s.v[from + 2u]; w[3] = s.v[from + 3u]; }
    if (KIND == 0u) color(w[0], w[1], true);
    else if (KIND == 1u) { color(w[2], w[3], false); for (uint k = 0u; k < 16u; k++) px[k] = (px[k] & 0xffffffu) | (w[k >> 3] >> (4u * (k & 7u)) & 15u) * 17u << 24; }
    else if (KIND == 2u) { color(w[2], w[3], false); for (uint k = 0u; k < 16u; k++) px[k] &= 0xffffffu; alpha(w[0], w[1], false, 24u, true); }
    else if (KIND == 3u || KIND == 4u) alpha(w[0], w[1], KIND == 4u, 0u, false);
    else if (KIND == 5u || KIND == 6u) { alpha(w[0], w[1], KIND == 6u, 0u, false); alpha(w[2], w[3], KIND == 6u, 8u, true); }
    else if (KIND == 7u || KIND == 8u) bc6(KIND == 8u);
    else bc7();
    if (ASTC != 0u) { o[0] = o[1] = o[2] = o[3] = 0u; astc(); uint q = (g.y * p.drow) / 4u + g.x * 4u; for (uint k = 0u; k < 4u; k++) d.v[q + k] = o[k]; return; }
    uint base = (g.z * p.dslice + g.y * 4u * p.drow) / 4u, dr = p.drow / 4u;
    for (uint y = 0u; y < 4u; y++) {
        uint q = base + y * dr, k = y * 4u;
        if (KIND == 3u || KIND == 4u) d.v[q + g.x] = px[k] | px[k + 1u] << 8 | px[k + 2u] << 16 | px[k + 3u] << 24;
        else if (KIND == 5u || KIND == 6u) { d.v[q + g.x * 2u] = px[k] | px[k + 1u] << 16; d.v[q + g.x * 2u + 1u] = px[k + 2u] | px[k + 3u] << 16; }
        else if (KIND == 7u || KIND == 8u) for (uint x = 0u; x < 4u; x++) { d.v[q + g.x * 8u + x * 2u] = px64[k + x].x; d.v[q + g.x * 8u + x * 2u + 1u] = px64[k + x].y; }
        else for (uint x = 0u; x < 4u; x++) d.v[q + g.x * 4u + x] = px[k + x];
    }
}
#endif
static const u32 bc_code[] = {
    0x7230203,67072,0x8000b,8340,0,0x20011,1,0x20011,5347,0x6000b,1,0x4c534c47,0x6474732e,0x3035342e,0,0x3000e,5348,1,0x7000f,5,4,0x6e69616d,0,2497,2503,0x60010,4,17,8,8,1,0x40047,2497,11,28,0x30047,2501,2,0x50048,2501,0,35,0,0x50048,2501,1,35,8,0x50048,
    2501,2,35,16,0x50048,2501,3,35,20,0x50048,2501,4,35,24,0x50048,2501,5,35,28,0x50048,2501,6,35,32,0x50048,2501,7,35,36,0x40047,2521,6,4,0x30047,2522,2,0x50048,2522,0,35,0,0x40047,2548,1,0,0x40047,2732,1,1,0x30047,4290,24,0x30047,4297,24,0x30047,4306,
    24,0x30047,4324,24,0x30047,4328,24,0x30047,4948,24,0x30047,4978,24,0x30047,4983,24,0x30047,4984,24,0x20013,2,0x30021,3,2,0x40015,6,32,0,0x40020,7,7,6,0x20014,12,0x40015,20,32,1,0x40020,21,7,20,0x4002b,6,66,0,0x4002b,20,75,5,0x4002b,6,79,31,0x4002b,6,
    82,4,0x4001c,83,6,82,0x4002b,6,94,32,0x4002b,6,99,1,0x4002b,6,120,65535,0x4002b,20,124,16,0x40017,126,6,3,0x40020,127,7,126,0x4002b,20,130,11,0x4002b,6,134,63,0x4002b,6,157,510,0x6002c,126,160,79,134,79,0x4002b,6,162,62,0x4002b,6,163,126,0x6002c,126,
    164,162,163,162,0x4002b,6,173,0xff000000,0x4002b,6,178,2,0x4002b,6,186,93,0x4002b,6,187,189,0x6002c,126,188,186,187,186,0x4002b,6,190,186,0x4002b,6,191,378,0x6002c,126,192,190,191,190,0x4002b,6,211,124,0x4002b,6,212,252,0x6002c,126,213,211,212,211,
    0x6002c,126,215,66,66,66,0x40020,216,7,83,0x4002b,20,218,0,0x4002b,20,223,8,0x4002b,20,232,1,0x4002b,20,245,2,0x4002b,20,258,3,0x4002b,6,279,16,0x4001c,281,6,279,0x4002b,6,289,3,0x4002b,20,326,0xffffff81,0x4002b,6,330,255,0x4002b,6,366,8,0x4001c,367,
    20,366,0x4002b,20,385,7,0x4002b,20,428,6,0x4002b,20,433,127,0x4002b,20,434,255,0x4002b,6,461,29,0x4002b,6,482,7,0x4002b,6,510,0x402b1500,0x4002b,6,524,0x1b120900,0x4002b,6,525,0x40372e25,0x4002b,6,539,0xd090400,0x4002b,6,546,0x1e1a1511,0x4002b,6,549,
    12,0x4002b,6,551,0x2f2b2622,0x4002b,6,552,0x403c3733,0x4001c,592,6,366,0x4002b,6,593,0xd0413,0x4002b,6,594,0xe061a,0x4002b,6,595,0x8051b,0x4002b,6,596,0x9071a,0x4002b,6,597,0x6865c1,0x4002b,6,598,0x488741,0x4002b,6,599,0x117701,0x4002b,6,600,0x9551a,
    0xb002c,592,601,593,594,595,596,597,598,599,600,0x40020,603,7,592,0x4002b,6,633,15,0x4002b,20,637,12,0x4002b,20,642,18,0x4002b,20,647,21,0x4002b,6,663,6,0x40017,665,6,4,0x4001c,666,665,663,0x40020,667,7,666,0x7002c,665,670,66,66,66,330,0x40020,671,7,
    665,0x40017,749,20,3,0x4002b,20,776,17,0x4002b,6,908,64,0x4001c,909,6,908,0x4002b,6,910,3903,0x4002b,6,911,2111,0x4002b,6,912,2303,0x4002b,6,913,1023,0x4002b,6,914,3983,0x4002b,6,915,3951,0x4002b,6,916,3935,0x4002b,6,917,2098,0x4002b,6,918,3976,
    0x4002b,6,919,1010,0x4002b,6,920,3890,0x4002b,6,921,2104,0x4002b,6,922,3944,0x4002b,6,923,2223,0x4002b,6,924,850,0x4002b,6,925,1666,0x4002b,6,926,2658,0x4002b,6,927,3928,0x4002b,6,928,2802,0x4002b,6,929,2290,0x4002b,6,930,3894,0x4002b,6,931,2648,
    0x4002b,6,932,2216,0x4002b,6,933,2447,0x4002b,6,934,2815,0x4002b,6,935,1778,0x4002b,6,936,3896,0x4002b,6,937,3922,0x4002b,6,938,1791,0x4002b,6,939,2294,0x4002b,6,940,3926,0x4002b,6,941,4002,0x4002b,6,942,4015,0x4002b,6,943,4063,0x4002b,6,944,4034,
    0x43002c,909,945,910,911,912,913,914,910,913,912,914,914,915,915,915,916,910,911,910,917,918,919,920,921,922,923,924,918,925,926,918,927,928,929,914,913,930,931,926,932,933,934,935,936,929,937,919,938,938,939,930,919,940,927,916,914,937,941,916,942,
    914,943,913,944,920,911,0x40020,947,7,909,0x4002b,6,971,52428,0x4002b,6,972,34952,0x4002b,6,973,61166,0x4002b,6,974,60616,0x4002b,6,975,51328,0x4002b,6,976,65260,0x4002b,6,977,65224,0x4002b,6,978,60544,0x4002b,6,979,51200,0x4002b,6,980,65516,0x4002b,
    6,981,65152,0x4002b,6,982,59392,0x4002b,6,983,65512,0x4002b,6,984,65280,0x4002b,6,985,65520,0x4002b,6,986,61440,0x4002b,6,987,63248,0x4002b,6,988,142,0x4002b,6,989,28928,0x4002b,6,990,2254,0x4002b,6,991,140,0x4002b,6,992,29456,0x4002b,6,993,12544,
    0x4002b,6,994,36046,0x4002b,6,995,2188,0x4002b,6,996,12560,0x4002b,6,997,26214,0x4002b,6,998,13932,0x4002b,6,999,6120,0x4002b,6,1000,4080,0x4002b,6,1001,29070,0x4002b,6,1002,14748,0x4002b,6,1003,43690,0x4002b,6,1004,61680,0x4002b,6,1005,23130,
    0x4002b,6,1006,13260,0x4002b,6,1007,15420,0x4002b,6,1008,21930,0x4002b,6,1009,38550,0x4002b,6,1010,42330,0x4002b,6,1011,29646,0x4002b,6,1012,5064,0x4002b,6,1013,12876,0x4002b,6,1014,15324,0x4002b,6,1015,27030,0x4002b,6,1016,49980,0x4002b,6,1017,
    39270,0x4002b,6,1018,1632,0x4002b,6,1019,626,0x4002b,6,1020,1252,0x4002b,6,1021,20032,0x4002b,6,1022,10016,0x4002b,6,1023,51510,0x4002b,6,1024,37740,0x4002b,6,1025,14790,0x4002b,6,1026,25500,0x4002b,6,1027,37686,0x4002b,6,1028,40134,0x4002b,6,1029,
    33150,0x4002b,6,1030,59160,0x4002b,6,1031,52464,0x4002b,6,1032,4044,0x4002b,6,1033,30532,0x4002b,6,1034,60962,0x43002c,909,1035,971,972,973,974,975,976,977,978,979,980,981,982,983,984,985,986,987,988,989,990,991,992,993,994,995,996,997,998,999,1000,
    1001,1002,1003,1004,1005,1006,1007,1008,1009,1010,1011,1012,1013,1014,1015,1016,1017,1018,1019,1020,1021,1022,1023,1024,1025,1026,1027,1028,1029,1030,1031,1032,1033,1034,0x4002b,6,1044,0xaa685050,0x4002b,6,1045,0x6a5a5040,0x4002b,6,1046,0x5a5a4200,
    0x4002b,6,1047,0x5450a0a8,0x4002b,6,1048,0xa5a50000,0x4002b,6,1049,0xa0a05050,0x4002b,6,1050,0x5555a0a0,0x4002b,6,1051,0x5a5a5050,0x4002b,6,1052,0xaa550000,0x4002b,6,1053,0xaa555500,0x4002b,6,1054,0xaaaa5500,0x4002b,6,1055,0x90909090,0x4002b,6,1056,
    0x94949494,0x4002b,6,1057,0xa4a4a4a4,0x4002b,6,1058,0xa9a59450,0x4002b,6,1059,0x2a0a4250,0x4002b,6,1060,0xa5945040,0x4002b,6,1061,0xa425054,0x4002b,6,1062,0xa5a5a500,0x4002b,6,1063,0x55a0a0a0,0x4002b,6,1064,0xa8a85454,0x4002b,6,1065,0x6a6a4040,
    0x4002b,6,1066,0xa4a45000,0x4002b,6,1067,0x1a1a0500,0x4002b,6,1068,0x50a4a4,0x4002b,6,1069,0xaaa59090,0x4002b,6,1070,0x14696914,0x4002b,6,1071,0x69691400,0x4002b,6,1072,0xa08585a0,0x4002b,6,1073,0xaa821414,0x4002b,6,1074,0x50a4a450,0x4002b,6,1075,
    0x6a5a0200,0x4002b,6,1076,0xa9a58000,0x4002b,6,1077,0x5090a0a8,0x4002b,6,1078,0xa8a09050,0x4002b,6,1079,0x24242424,0x4002b,6,1080,0xaa5500,0x4002b,6,1081,0x24924924,0x4002b,6,1082,0x24499224,0x4002b,6,1083,0x50a50a50,0x4002b,6,1084,0x500aa550,
    0x4002b,6,1085,0xaaaa4444,0x4002b,6,1086,0x66660000,0x4002b,6,1087,0xa5a0a5a0,0x4002b,6,1088,0x50a050a0,0x4002b,6,1089,0x69286928,0x4002b,6,1090,0x44aaaa44,0x4002b,6,1091,0x66666600,0x4002b,6,1092,0xaa444444,0x4002b,6,1093,0x54a854a8,0x4002b,6,1094,
    0x95809580,0x4002b,6,1095,0x96969600,0x4002b,6,1096,0xa85454a8,0x4002b,6,1097,0x80959580,0x4002b,6,1098,0xaa141414,0x4002b,6,1099,0x96960000,0x4002b,6,1100,0xaaaa1414,0x4002b,6,1101,0xa05050a0,0x4002b,6,1102,0xa0a5a5a0,0x4002b,6,1103,0x96000000,
    0x4002b,6,1104,0x40804080,0x4002b,6,1105,0xa9a8a9a8,0x4002b,6,1106,0xaaaaaa44,0x4002b,6,1107,0x2a4a5254,0x43002c,909,1108,1044,1045,1046,1047,1048,1049,1050,1051,1052,1053,1054,1055,1056,1057,1058,1059,1060,1061,1062,1063,1064,1065,1066,1067,1068,
    1069,1070,1071,1072,1073,1074,1075,1076,1077,1078,1079,1080,1081,1082,1083,1084,1085,1086,1087,1088,1089,1090,1091,1092,1093,1094,1095,1096,1097,1098,1099,1100,1101,1102,1103,1104,1105,1106,1107,0x40020,1119,7,281,0x4002b,20,1149,4,0x40017,1246,20,4,
    0x4002b,20,1266,64,0x4002b,20,1279,32,0x4002b,20,1337,24,0x4002b,20,1369,65535,0x4002b,20,1373,32768,0x4002b,20,1410,32767,0x4002b,20,1413,15,0x4002b,20,1415,16384,0x4001c,1449,6,94,0x4002b,6,1450,0xaaae600,0x4002b,6,1451,0xcc7ee13,0x4002b,6,1452,
    0x8abe42a,0x4002b,6,1453,0x154a0ccb,0x4002b,6,1454,0xa8be83c,0x4002b,6,1455,0x132b52d1,0x4002b,6,1456,0x88be850,0x4002b,6,1457,0x110c52da,0x4002b,6,1458,0xaa9e664,0x4002b,6,1459,0x89052e3,0x4002b,6,1460,0xac8e677,0x4002b,6,1461,0xca8ea8a,0x4002b,6,
    1462,0xaa8ea9f,0x4002b,6,1463,0xcc6aeb4,0x23002c,1449,1464,1450,1451,1452,1453,66,66,1454,1455,66,66,1456,1457,66,66,1458,1459,66,66,1460,66,66,66,1461,66,66,66,1462,66,66,66,1463,66,0x40020,1466,7,1449,0x4002b,6,1472,5,0x40017,1486,6,2,0x4001c,1487,
    1486,279,0x4002b,6,1491,0x3c000000,0x5002c,1486,1492,66,1491,0x4001c,1506,20,549,0x40020,1507,7,1506,0x4002b,6,1515,511,0x4002b,20,1520,9,0x4002b,6,1533,236,0x4001c,1534,6,1533,0x4002b,6,1535,326,0x4002b,6,1536,330,0x4002b,6,1537,331,0x4002b,6,1538,
    2560,0x4002b,6,1539,2564,0x4002b,6,1540,2568,0x4002b,6,1541,1281,0x4002b,6,1542,327,0x4002b,6,1543,1030,0x4002b,6,1544,1285,0x4002b,6,1545,267,0x4002b,6,1546,1031,0x4002b,6,1547,1289,0x4002b,6,1548,283,0x4002b,6,1549,1034,0x4002b,6,1550,1282,0x4002b,
    6,1551,299,0x4002b,6,1552,1283,0x4002b,6,1553,315,0x4002b,6,1554,342,0x4002b,6,1555,343,0x4002b,6,1556,1792,0x4002b,6,1557,1796,0x4002b,6,1558,346,0x4002b,6,1559,1800,0x4002b,6,1560,347,0x4002b,6,1561,1537,0x4002b,6,1562,1541,0x4002b,6,1563,1545,
    0x4002b,6,1564,1538,0x4002b,6,1565,1539,0x4002b,6,1566,416,0x4002b,6,1567,1029,0x4002b,6,1568,420,0x4002b,6,1569,1033,0x4002b,6,1570,424,0x4002b,6,1571,1025,0x4002b,6,1572,1026,0x4002b,6,1573,1027,0x4002b,6,1574,2304,0x4002b,6,1575,2308,0x4002b,6,
    1576,2312,0x4002b,6,1577,2048,0x4002b,6,1578,2052,0x4002b,6,1579,2056,0x4002b,6,1580,1536,0x4002b,6,1581,1540,0x4002b,6,1582,1544,0x4002b,6,1583,2561,0x4002b,6,1584,2565,0x4002b,6,1585,2569,0x4002b,6,1586,2305,0x4002b,6,1587,2309,0x4002b,6,1588,2313,
    0x4002b,6,1589,2049,0x4002b,6,1590,4768,0x4002b,6,1591,2053,0x4002b,6,1592,4772,0x4002b,6,1593,2057,0x4002b,6,1594,4776,0x4002b,6,1595,5792,0x4002b,6,1596,5796,0x4002b,6,1597,5800,0xef002c,1534,1598,1535,1536,1537,1538,1539,1540,1541,1542,1543,1544,
    1545,1546,1547,1548,1549,1550,1551,1552,1553,1554,1542,1555,1556,1545,1548,1536,1557,1558,1551,1535,1559,1553,1560,1537,1561,1543,1562,1546,1563,1549,1564,1565,1538,1539,1540,1541,1566,1543,1567,1568,1545,1546,1569,1570,1548,1549,1550,1551,1552,1553,
    1538,1539,1540,1571,1566,1542,1543,1544,1568,1546,1569,1570,1548,1549,1572,1545,1551,1573,1535,1553,1538,1539,1540,1571,1566,1536,1543,1567,1568,1545,1546,1547,1570,1549,1572,1548,1551,1573,1537,1553,1574,1536,1575,1535,1576,1537,1541,1542,1543,1544,
    1545,1546,1547,1548,1549,1550,1551,1552,1553,1577,1542,1536,1578,1551,1535,1579,1553,1537,1561,1543,1544,1545,1546,1547,1548,1549,1564,1565,1577,1545,1536,1578,1554,1535,1579,1555,1537,1541,1542,1543,1562,1546,1547,1548,1549,1550,1551,1552,1553,1577,
    1548,1536,1578,1558,1535,1579,1560,1537,1541,1542,1543,1544,1545,1546,1563,1549,1550,1551,1552,1553,1580,1542,1545,1548,1536,1581,1554,1558,1551,1535,1582,1555,1553,1560,1537,1561,1543,1562,1546,1563,1549,1564,1565,1538,1539,1540,1583,1584,1585,1538,
    1539,1540,1586,1566,1587,1568,1588,1570,1538,1539,1540,1589,1590,1591,1592,1593,1594,1538,1539,1540,1571,1595,1567,1596,1569,1597,0x40020,1600,7,1534,0x4002b,6,1613,4096,0x4002b,6,1639,16384,0x4002b,6,1644,32768,0x4002b,6,1653,1365,0x4002b,6,1654,
    1638,0x4002b,6,1655,1093,0x4002b,6,1656,2730,0x4002b,6,1657,1108,0x4002b,6,1658,2457,0x4002b,6,1659,1348,0x4002b,6,1660,2184,0x4002b,6,1661,1092,0x4002b,6,1662,1366,0x4002b,6,1663,1381,0x4002b,6,1664,1621,0x23002c,1449,1665,1653,1654,1655,1656,66,66,
    1657,1658,66,66,1659,1660,66,66,1653,1661,66,66,1662,66,66,66,1663,66,66,66,1664,66,66,66,1654,66,0x4001c,1752,749,82,0x40020,1753,7,1752,0x40020,1828,7,749,0x4002b,20,1869,31,0x30016,1946,32,0x40017,1947,1946,4,0x40020,1948,7,1947,0x4002b,1946,1950,
    0x437f0000,0x7002c,1947,1951,1950,1950,1950,1950,0x4002b,1946,1953,0,0x7002c,1947,1954,1953,1953,1953,1953,0x4001c,1964,1947,279,0x40020,1965,7,1964,0x40017,2015,12,4,0x4002b,6,2023,257,0x4002b,6,2026,0xfffffdfc,0x4002b,6,2028,0xffffffff,0x40020,
    2046,7,1946,0x40018,2050,1947,4,0x40020,2051,7,2050,0x7002c,2050,2053,1954,1954,1954,1954,0x4002b,1946,2155,0x7149f2ca,0x7002c,665,2157,66,66,66,66,0x4002b,1946,2171,0x4e6e6b28,0x4002b,1946,2173,0xce6e6b28,0x40017,2235,1946,3,0x4002b,1946,2238,
    0x3f800000,0x6002c,2235,2239,2238,2238,2238,0x4002b,1946,2259,0x358637bd,0x4002b,1946,2377,0x38d1b717,0x4002b,6,2408,83,0x4002b,6,2409,66,0x4002b,20,2413,13,0x4002b,6,2427,17,0x4002b,6,2438,25,0x4002b,6,2469,127,0x40020,2496,1,126,0x4003b,2496,2497,
    1,0xa001e,2501,1486,1486,6,6,6,6,6,6,0x40020,2502,9,2501,0x4003b,2502,2503,9,0x40020,2504,9,6,0x30027,2520,5349,0x3001d,2521,6,0x3001e,2522,2521,0x40020,2520,5349,2522,0x40020,2525,9,1486,0x40032,6,2548,9,0x60034,12,2549,170,2548,66,0x60034,12,2550,
    170,2548,289,0x60034,12,2551,166,2549,2550,0x60034,12,2552,170,2548,82,0x60034,12,2553,166,2551,2552,0x70034,6,2554,169,2553,178,82,0x40020,2559,5349,6,0x50034,12,2569,168,2553,0x60034,12,2584,170,2548,66,0x60034,12,2597,170,2548,99,0x3002a,12,2600,
    0x4002b,6,2621,0xffffff,0x60034,12,2639,170,2548,178,0x4002b,6,2665,24,0x60034,12,2677,170,2548,289,0x60034,12,2678,170,2548,82,0x60034,12,2679,166,2677,2678,0x60034,12,2682,170,2548,82,0x60034,12,2694,170,2548,1472,0x60034,12,2695,170,2548,663,
    0x60034,12,2696,166,2694,2695,0x60034,12,2699,170,2548,663,0x60034,12,2710,170,2548,663,0x60034,12,2722,170,2548,482,0x60034,12,2723,170,2548,366,0x60034,12,2724,166,2722,2723,0x60034,12,2727,170,2548,366,0x40032,6,2732,0,0x60034,12,2733,171,2732,66,
    0x60034,12,2806,170,2548,289,0x60034,12,2807,170,2548,82,0x60034,12,2808,166,2806,2807,0x60034,12,2839,170,2548,1472,0x60034,12,2840,170,2548,663,0x60034,12,2841,166,2839,2840,0x60034,12,2879,170,2548,482,0x60034,12,2880,170,2548,366,0x60034,12,2881,
    166,2879,2880,0x40020,6677,7,367,0x40020,6678,7,1487,0x40020,6679,7,1486,0x6002c,126,8241,157,157,157,0x6002c,126,8242,178,178,178,0x7002c,665,8244,2023,2023,2023,2023,0x6002c,749,8245,232,232,232,0x6002c,749,8246,1279,1279,1279,0x6002c,749,8247,428,
    428,428,0x4002b,20,8249,0xffffffe1,0x4002b,20,8250,0xfffffffb,0x4002b,6,8251,0xfffffff0,0x4002b,20,8252,0xfffffff9,0x4002b,1946,8253,0x3d800000,0x7002c,1947,8254,8253,8253,8253,8253,0x4002b,1946,8255,0x3c800000,0x50036,2,4,0,3,0x200f8,5,0x4003b,216,
    1921,7,0x4003b,6678,1489,7,0x4003b,6677,369,7,0x4003b,1119,283,7,0x4003b,216,85,7,0x4003b,1965,6050,7,0x4003b,2051,6053,7,0x4003b,671,6063,7,0x4003b,671,6064,7,0x4003b,1119,6092,7,0x4003b,1119,6093,7,0x5003b,603,4948,7,601,0x4003b,667,4961,7,0x5003b,
    947,4978,7,945,0x5003b,947,4983,7,1035,0x5003b,947,4984,7,1108,0x4003b,1119,4985,7,0x4003b,1119,4987,7,0x4003b,1119,4991,7,0x5003b,1466,4290,7,1464,0x4003b,1507,4293,7,0x5003b,1600,4297,7,1598,0x5003b,1466,4306,7,1665,0x4003b,1753,4319,7,0x5003b,947,
    4324,7,945,0x5003b,947,4328,7,1035,0x4003b,1828,4336,7,0x4003b,127,4338,7,0x4003b,216,3275,7,0x4003b,216,3130,7,0x4003b,216,2985,7,0x300f7,2953,0,0x300fb,66,2954,0x200f8,2954,0x4003d,126,2498,2497,0x50051,6,2500,2498,0,0x50041,2504,2505,2503,245,
    0x4003d,6,2506,2505,0x500ae,12,2507,2500,2506,0x400a8,12,2508,2507,0x300f7,2510,0,0x400fa,2508,2509,2510,0x200f8,2509,0x50051,6,2512,2498,1,0x50041,2504,2513,2503,258,0x4003d,6,2514,2513,0x500ae,12,2515,2512,2514,0x200f9,2510,0x200f8,2510,0x700f5,12,
    2516,2507,2954,2515,2509,0x300f7,2518,0,0x400fa,2516,2517,2518,0x200f8,2517,0x200f9,2953,0x200f8,2518,0x50041,2525,2526,2503,218,0x4003d,1486,2527,2526,0x4007c,2520,2528,2527,0x50041,2525,2530,2503,232,0x4003d,1486,2531,2530,0x4007c,2520,2532,2531,
    0x50051,6,2535,2498,2,0x50041,2504,2536,2503,75,0x4003d,6,2537,2536,0x50084,6,2538,2535,2537,0x50051,6,2540,2498,1,0x50041,2504,2541,2503,1149,0x4003d,6,2542,2541,0x50084,6,2543,2540,2542,0x50080,6,2544,2538,2543,0x50086,6,2545,2544,82,0x50084,6,
    2555,2500,2554,0x50080,6,2556,2545,2555,0x60041,2559,2560,2528,218,2556,0x6003d,6,2561,2560,2,4,0x50041,7,2562,85,218,0x3003e,2562,2561,0x50080,6,2565,2556,99,0x60041,2559,2566,2528,218,2565,0x6003d,6,2567,2566,2,4,0x50041,7,2568,85,232,0x3003e,2568,
    2567,0x300f7,2571,0,0x400fa,2569,2570,2571,0x200f8,2570,0x50080,6,2574,2556,178,0x60041,2559,2575,2528,218,2574,0x6003d,6,2576,2575,2,4,0x50041,7,2577,85,245,0x3003e,2577,2576,0x50080,6,2580,2556,289,0x60041,2559,2581,2528,218,2580,0x6003d,6,2582,
    2581,2,4,0x50041,7,2583,85,258,0x3003e,2583,2582,0x200f9,2571,0x200f8,2571,0x300f7,2586,0,0x400fa,2584,2585,2596,0x200f8,2596,0x300f7,2599,0,0x400fa,2597,2598,2638,0x200f8,2638,0x300f7,2641,0,0x400fa,2639,2640,2676,0x200f8,2676,0x300f7,2681,0,
    0x400fa,2679,2680,2693,0x200f8,2693,0x300f7,2698,0,0x400fa,2696,2697,2721,0x200f8,2721,0x300f7,2726,0,0x400fa,2724,2725,2730,0x200f8,2730,0x3003e,4948,601,0x3003e,4978,945,0x3003e,4983,1035,0x3003e,4984,1108,0x300f7,5524,0,0x300fb,66,5006,0x200f8,
    5006,0x4003d,6,5008,2562,0x500c7,6,5009,5008,330,0x500aa,12,5010,5009,66,0x300f7,5023,0,0x400fa,5010,5011,5023,0x200f8,5011,0x200f9,5012,0x200f8,5012,0x700f5,6,6992,66,5011,5021,5016,0x500b0,12,5015,6992,279,0x400f6,5022,5016,0,0x400fa,5015,5016,
    5022,0x200f8,5016,0x50041,7,5018,283,6992,0x3003e,5018,66,0x50080,6,5021,6992,232,0x200f9,5012,0x200f8,5022,0x200f9,5524,0x200f8,5023,0x4003d,6,5025,2562,0x500c7,6,5026,5025,330,0x6000c,20,5027,1,73,5026,0x4007c,6,5028,5027,0x50041,7,5030,4948,5028,
    0x4003d,6,5031,5030,0x50080,6,5033,5028,99,0x500c7,6,5035,5031,289,0x500c2,6,5037,5031,245,0x500c7,6,5038,5037,482,0x300f7,5569,0,0x300fb,66,5532,0x200f8,5532,0x500aa,12,5534,5038,66,0x300f7,5536,0,0x400fa,5534,5535,5536,0x200f8,5535,0x200f9,5569,
    0x200f8,5536,0x500c2,6,5538,5033,75,0x500c7,6,5540,5033,79,0x50041,7,5542,85,5538,0x4003d,6,5543,5542,0x500c2,6,5545,5543,5540,0x50080,6,5548,5540,5038,0x500ac,12,5549,5548,94,0x300f7,5560,0,0x400fa,5549,5550,5560,0x200f8,5550,0x50080,6,5552,5538,99,
    0x50041,7,5553,85,5552,0x4003d,6,5554,5553,0x50082,6,5556,94,5540,0x500c4,6,5557,5554,5556,0x500c5,6,5559,5545,5557,0x200f9,5560,0x200f8,5560,0x700f5,6,6682,5545,5536,5559,5550,0x50080,6,5563,5033,5038,0x500c4,6,5566,99,5038,0x50082,6,5567,5566,99,
    0x500c7,6,5568,6682,5567,0x200f9,5569,0x200f8,5569,0x700f5,6,6686,5033,5535,5563,5560,0x700f5,6,6683,66,5535,5568,5560,0x500c2,6,5041,5031,75,0x500c7,6,5042,5041,289,0x300f7,5615,0,0x300fb,66,5578,0x200f8,5578,0x500aa,12,5580,5042,66,0x300f7,5582,0,
    0x400fa,5580,5581,5582,0x200f8,5581,0x200f9,5615,0x200f8,5582,0x500c2,6,5584,6686,75,0x500c7,6,5586,6686,79,0x50041,7,5588,85,5584,0x4003d,6,5589,5588,0x500c2,6,5591,5589,5586,0x50080,6,5594,5586,5042,0x500ac,12,5595,5594,94,0x300f7,5606,0,0x400fa,
    5595,5596,5606,0x200f8,5596,0x50080,6,5598,5584,99,0x50041,7,5599,85,5598,0x4003d,6,5600,5599,0x50082,6,5602,94,5586,0x500c4,6,5603,5600,5602,0x500c5,6,5605,5591,5603,0x200f9,5606,0x200f8,5606,0x700f5,6,6689,5591,5582,5605,5596,0x50080,6,5609,6686,
    5042,0x500c4,6,5612,99,5042,0x50082,6,5613,5612,99,0x500c7,6,5614,6689,5613,0x200f9,5615,0x200f8,5615,0x700f5,6,6693,6686,5581,5609,5606,0x700f5,6,6690,66,5581,5614,5606,0x500c2,6,5045,5031,385,0x500c7,6,5046,5045,99,0x300f7,5661,0,0x300fb,66,5624,
    0x200f8,5624,0x500aa,12,5626,5046,66,0x300f7,5628,0,0x400fa,5626,5627,5628,0x200f8,5627,0x200f9,5661,0x200f8,5628,0x500c2,6,5630,6693,75,0x500c7,6,5632,6693,79,0x50041,7,5634,85,5630,0x4003d,6,5635,5634,0x500c2,6,5637,5635,5632,0x50080,6,5640,5632,
    5046,0x500ac,12,5641,5640,94,0x300f7,5652,0,0x400fa,5641,5642,5652,0x200f8,5642,0x50080,6,5644,5630,99,0x50041,7,5645,85,5644,0x4003d,6,5646,5645,0x50082,6,5648,94,5632,0x500c4,6,5649,5646,5648,0x500c5,6,5651,5637,5649,0x200f9,5652,0x200f8,5652,
    0x700f5,6,6696,5637,5628,5651,5642,0x50080,6,5655,6693,5046,0x500c4,6,5658,99,5046,0x50082,6,5659,5658,99,0x500c7,6,5660,6696,5659,0x200f9,5661,0x200f8,5661,0x700f5,6,6902,6693,5627,5655,5652,0x700f5,6,6697,66,5627,5660,5652,0x500c2,6,5049,5031,223,
    0x500c7,6,5050,5049,633,0x500c2,6,5052,5031,637,0x500c7,6,5053,5052,633,0x500c2,6,5055,5031,642,0x500c7,6,5056,5055,482,0x500c2,6,5058,5031,647,0x500c7,6,5059,5058,482,0x500aa,12,5061,5028,66,0x300f7,5065,0,0x400fa,5061,5062,5065,0x200f8,5062,
    0x500c7,6,5064,6683,633,0x200f9,5065,0x200f8,5065,0x700f5,6,6767,6683,5661,5064,5062,0x200f9,5066,0x200f8,5066,0x700f5,6,6710,66,5065,5075,5070,0x500b0,12,5069,6710,663,0x400f6,5076,5070,0,0x400fa,5069,5070,5076,0x200f8,5070,0x50041,671,5072,4961,
    6710,0x3003e,5072,670,0x50080,6,5075,6710,232,0x200f9,5066,0x200f8,5076,0x200f9,5077,0x200f8,5077,0x700f5,6,6899,6902,5076,6985,5098,0x700f5,6,6711,66,5076,5100,5098,0x500b0,12,5080,6711,289,0x400f6,5101,5098,0,0x400fa,5080,5081,5101,0x200f8,5081,
    0x200f9,5082,0x200f8,5082,0x700f5,6,6985,6899,5081,7955,5094,0x700f5,6,6981,66,5081,5096,5094,0x50084,6,5086,178,5035,0x500b0,12,5087,6981,5086,0x400f6,5097,5094,0,0x400fa,5087,5088,5097,0x200f8,5088,0x300f7,5707,0,0x300fb,66,5670,0x200f8,5670,
    0x500aa,12,5672,5050,66,0x300f7,5674,0,0x400fa,5672,5673,5674,0x200f8,5673,0x200f9,5707,0x200f8,5674,0x500c2,6,5676,6985,75,0x500c7,6,5678,6985,79,0x50041,7,5680,85,5676,0x4003d,6,5681,5680,0x500c2,6,5683,5681,5678,0x50080,6,5686,5678,5050,0x500ac,
    12,5687,5686,94,0x300f7,5698,0,0x400fa,5687,5688,5698,0x200f8,5688,0x50080,6,5690,5676,99,0x50041,7,5691,85,5690,0x4003d,6,5692,5691,0x50082,6,5694,94,5678,0x500c4,6,5695,5692,5694,0x500c5,6,5697,5683,5695,0x200f9,5698,0x200f8,5698,0x700f5,6,6988,
    5683,5674,5697,5688,0x50080,6,5701,6985,5050,0x500c4,6,5704,99,5050,0x50082,6,5705,5704,99,0x500c7,6,5706,6988,5705,0x200f9,5707,0x200f8,5707,0x700f5,6,7955,6985,5673,5701,5698,0x700f5,6,6989,66,5673,5706,5698,0x60041,7,5093,4961,6981,6711,0x3003e,
    5093,6989,0x200f9,5094,0x200f8,5094,0x50080,6,5096,6981,232,0x200f9,5082,0x200f8,5097,0x200f9,5098,0x200f8,5098,0x50080,6,5100,6711,232,0x200f9,5077,0x200f8,5101,0x500ab,12,5103,5053,66,0x300f7,5120,0,0x400fa,5103,5104,5120,0x200f8,5104,0x200f9,5105,
    0x200f8,5105,0x700f5,6,6903,6899,5104,7917,5116,0x700f5,6,6715,66,5104,5118,5116,0x50084,6,5109,178,5035,0x500b0,12,5110,6715,5109,0x400f6,5119,5116,0,0x400fa,5110,5111,5119,0x200f8,5111,0x300f7,5753,0,0x300fb,66,5716,0x200f8,5716,0x500aa,12,5718,
    5053,66,0x300f7,5720,0,0x400fa,5718,5719,5720,0x200f8,5719,0x200f9,5753,0x200f8,5720,0x500c2,6,5722,6903,75,0x500c7,6,5724,6903,79,0x50041,7,5726,85,5722,0x4003d,6,5727,5726,0x500c2,6,5729,5727,5724,0x50080,6,5732,5724,5053,0x500ac,12,5733,5732,94,
    0x300f7,5744,0,0x400fa,5733,5734,5744,0x200f8,5734,0x50080,6,5736,5722,99,0x50041,7,5737,85,5736,0x4003d,6,5738,5737,0x50082,6,5740,94,5724,0x500c4,6,5741,5738,5740,0x500c5,6,5743,5729,5741,0x200f9,5744,0x200f8,5744,0x700f5,6,6977,5729,5720,5743,
    5734,0x50080,6,5747,6903,5053,0x500c4,6,5750,99,5053,0x50082,6,5751,5750,99,0x500c7,6,5752,6977,5751,0x200f9,5753,0x200f8,5753,0x700f5,6,7917,6903,5719,5747,5744,0x700f5,6,6978,66,5719,5752,5744,0x60041,7,5115,4961,6715,289,0x3003e,5115,6978,0x200f9,
    5116,0x200f8,5116,0x50080,6,5118,6715,232,0x200f9,5105,0x200f8,5119,0x200f9,5120,0x200f8,5120,0x700f5,6,6898,6899,5101,6903,5119,0x500c2,6,5122,5031,124,0x500c7,6,5123,5122,99,0x500ab,12,5124,5123,66,0x300f7,5166,0,0x400fa,5124,5125,5166,0x200f8,
    5125,0x200f9,5126,0x200f8,5126,0x700f5,6,6904,6898,5125,5793,5162,0x700f5,6,6731,66,5125,5164,5162,0x50084,6,5130,178,5035,0x500b0,12,5131,6731,5130,0x400f6,5165,5162,0,0x400fa,5131,5132,5165,0x200f8,5132,0x500c2,6,5768,6904,75,0x500c7,6,5770,6904,
    79,0x50041,7,5772,85,5768,0x4003d,6,5773,5772,0x500c2,6,5775,5773,5770,0x50080,6,5778,5770,99,0x500ac,12,5779,5778,94,0x300f7,5790,0,0x400fa,5779,5780,5790,0x200f8,5780,0x50080,6,5782,5768,99,0x50041,7,5783,85,5782,0x4003d,6,5784,5783,0x50082,6,5786,
    94,5770,0x500c4,6,5787,5784,5786,0x500c5,6,5789,5775,5787,0x200f9,5790,0x200f8,5790,0x700f5,6,6968,5775,5132,5789,5780,0x50080,6,5793,6904,99,0x500c7,6,5798,6968,99,0x50041,671,5136,4961,6731,0x4003d,665,5137,5136,0x8004f,126,5138,5137,5137,0,1,2,
    0x500c4,126,5140,5138,8245,0x60050,126,5142,5798,5798,5798,0x500c5,126,5143,5140,5142,0x60041,7,5144,4961,6731,66,0x50051,6,5145,5143,0,0x3003e,5144,5145,0x60041,7,5146,4961,6731,99,0x50051,6,5147,5143,1,0x3003e,5146,5147,0x60041,7,5148,4961,6731,
    178,0x50051,6,5149,5143,2,0x3003e,5148,5149,0x300f7,5161,0,0x400fa,5103,5152,5161,0x200f8,5152,0x60041,7,5155,4961,6731,289,0x4003d,6,5156,5155,0x500c4,6,5157,5156,232,0x500c5,6,5159,5157,5798,0x3003e,5155,5159,0x200f9,5161,0x200f8,5161,0x200f9,5162,
    0x200f8,5162,0x50080,6,5164,6731,232,0x200f9,5126,0x200f8,5165,0x200f9,5166,0x200f8,5166,0x700f5,6,6897,6898,5120,6904,5165,0x600a9,6,8256,5124,99,66,0x500c2,6,5168,5031,776,0x500c7,6,5169,5168,99,0x500ab,12,5170,5169,66,0x300f7,5221,0,0x400fa,5170,
    5171,5221,0x200f8,5171,0x200f9,5172,0x200f8,5172,0x700f5,6,6905,6897,5171,5839,5217,0x700f5,6,6736,66,5171,5219,5217,0x500b0,12,5176,6736,5035,0x400f6,5220,5217,0,0x400fa,5176,5177,5220,0x200f8,5177,0x500c2,6,5814,6905,75,0x500c7,6,5816,6905,79,
    0x50041,7,5818,85,5814,0x4003d,6,5819,5818,0x500c2,6,5821,5819,5816,0x50080,6,5824,5816,99,0x500ac,12,5825,5824,94,0x300f7,5836,0,0x400fa,5825,5826,5836,0x200f8,5826,0x50080,6,5828,5814,99,0x50041,7,5829,85,5828,0x4003d,6,5830,5829,0x50082,6,5832,94,
    5816,0x500c4,6,5833,5830,5832,0x500c5,6,5835,5821,5833,0x200f9,5836,0x200f8,5836,0x700f5,6,6962,5821,5177,5835,5826,0x50080,6,5839,6905,99,0x500c7,6,5844,6962,99,0x50084,6,5180,178,6736,0x50041,671,5183,4961,5180,0x4003d,665,5184,5183,0x8004f,126,
    5185,5184,5184,0,1,2,0x500c4,126,5187,5185,8245,0x60050,126,5189,5844,5844,5844,0x500c5,126,5190,5187,5189,0x60041,7,5191,4961,5180,66,0x50051,6,5192,5190,0,0x3003e,5191,5192,0x60041,7,5193,4961,5180,99,0x50051,6,5194,5190,1,0x3003e,5193,5194,
    0x60041,7,5195,4961,5180,178,0x50051,6,5196,5190,2,0x3003e,5195,5196,0x50080,6,5199,5180,99,0x50041,671,5203,4961,5199,0x4003d,665,5204,5203,0x8004f,126,5205,5204,5204,0,1,2,0x500c4,126,5207,5205,8245,0x500c5,126,5210,5207,5189,0x60041,7,5211,4961,
    5199,66,0x50051,6,5212,5210,0,0x3003e,5211,5212,0x60041,7,5213,4961,5199,99,0x50051,6,5214,5210,1,0x3003e,5213,5214,0x60041,7,5215,4961,5199,178,0x50051,6,5216,5210,2,0x3003e,5215,5216,0x200f9,5217,0x200f8,5217,0x50080,6,5219,6736,232,0x200f9,5172,
    0x200f8,5220,0x200f9,5221,0x200f8,5221,0x700f5,6,6896,6897,5166,6905,5220,0x600a9,6,8257,5170,99,8256,0x50080,6,5224,5050,8257,0x50080,6,5227,5053,8257,0x200f9,5228,0x200f8,5228,0x700f5,6,6758,66,5221,5290,5288,0x50084,6,5232,178,5035,0x500b0,12,
    5233,6758,5232,0x400f6,5291,5288,0,0x400fa,5233,5234,5291,0x200f8,5234,0x50082,6,5237,366,5224,0x50041,671,5238,4961,6758,0x4003d,665,5239,5238,0x8004f,126,5240,5239,5239,0,1,2,0x60050,126,5241,5237,5237,5237,0x500c4,126,5242,5240,5241,0x60041,7,
    5243,4961,6758,66,0x50051,6,5244,5242,0,0x3003e,5243,5244,0x60041,7,5245,4961,6758,99,0x50051,6,5246,5242,1,0x3003e,5245,5246,0x60041,7,5247,4961,6758,178,0x50051,6,5248,5242,2,0x3003e,5247,5248,0x4003d,665,5252,5238,0x8004f,126,5253,5252,5252,0,1,2,
    0x60050,126,5255,5224,5224,5224,0x500c2,126,5256,5253,5255,0x4003d,665,5258,5238,0x8004f,126,5259,5258,5258,0,1,2,0x500c5,126,5260,5259,5256,0x50051,6,5262,5260,0,0x3003e,5243,5262,0x50051,6,5264,5260,1,0x3003e,5245,5264,0x50051,6,5266,5260,2,
    0x3003e,5247,5266,0x300f7,5287,0,0x400fa,5103,5269,5287,0x200f8,5269,0x50082,6,5272,366,5227,0x60041,7,5273,4961,6758,289,0x4003d,6,5274,5273,0x500c4,6,5275,5274,5272,0x3003e,5273,5275,0x4003d,6,5280,5273,0x500c2,6,5282,5280,5227,0x4003d,6,5284,5273,
    0x500c5,6,5285,5284,5282,0x3003e,5273,5285,0x200f9,5287,0x200f8,5287,0x200f9,5288,0x200f8,5288,0x50080,6,5290,6758,232,0x200f9,5228,0x200f8,5291,0x50041,7,5293,4978,6767,0x4003d,6,5294,5293,0x200f9,5295,0x200f8,5295,0x700f5,6,6894,6896,5291,7922,
    5377,0x700f5,6,6771,66,5291,5379,5377,0x500b0,12,5298,6771,279,0x400f6,5380,5377,0,0x400fa,5298,5299,5380,0x200f8,5299,0x500aa,12,5301,5035,99,0x300f7,5323,0,0x400fa,5301,5302,5303,0x200f8,5303,0x500aa,12,5305,5035,178,0x300f7,5321,0,0x400fa,5305,
    5306,5313,0x200f8,5313,0x50041,7,5315,4984,6767,0x4003d,6,5316,5315,0x50084,6,5318,178,6771,0x500c2,6,5319,5316,5318,0x500c7,6,5320,5319,289,0x200f9,5321,0x200f8,5306,0x50041,7,5308,4983,6767,0x4003d,6,5309,5308,0x500c2,6,5311,5309,6771,0x500c7,6,
    5312,5311,99,0x200f9,5321,0x200f8,5321,0x700f5,6,6915,5312,5306,5320,5313,0x200f9,5323,0x200f8,5302,0x200f9,5323,0x200f8,5323,0x700f5,6,6916,66,5302,6915,5321,0x50041,7,5327,4985,6771,0x3003e,5327,6916,0x500aa,12,5329,6771,66,0x400a8,12,5330,5329,
    0x300f7,5341,0,0x400fa,5330,5331,5341,0x200f8,5331,0x500aa,12,5333,5035,178,0x300f7,5339,0,0x400fa,5333,5334,5339,0x200f8,5334,0x500c7,6,5337,5294,633,0x500aa,12,5338,6771,5337,0x200f9,5339,0x200f8,5339,0x700f5,12,5340,5333,5331,5338,5334,0x200f9,
    5341,0x200f8,5341,0x700f5,12,5342,5329,5323,5340,5339,0x400a8,12,5343,5342,0x300f7,5364,0,0x400fa,5343,5344,5364,0x200f8,5344,0x500aa,12,5346,5035,289,0x300f7,5362,0,0x400fa,5346,5347,5362,0x200f8,5347,0x500c2,6,5350,5294,1149,0x500c7,6,5351,5350,
    633,0x500aa,12,5352,6771,5351,0x400a8,12,5353,5352,0x300f7,5360,0,0x400fa,5353,5354,5360,0x200f8,5354,0x500c2,6,5357,5294,223,0x500c7,6,5358,5357,633,0x500aa,12,5359,6771,5358,0x200f9,5360,0x200f8,5360,0x700f5,12,5361,5352,5347,5359,5354,0x200f9,
    5362,0x200f8,5362,0x700f5,12,5363,5346,5344,5361,5360,0x200f9,5364,0x200f8,5364,0x700f5,12,5365,5342,5341,5363,5362,0x300f7,5373,0,0x400fa,5365,5368,5371,0x200f8,5371,0x200f9,5373,0x200f8,5368,0x50082,6,5370,5056,99,0x200f9,5373,0x200f8,5373,0x700f5,
    6,6940,5370,5368,5056,5371,0x300f7,5891,0,0x300fb,66,5854,0x200f8,5854,0x500aa,12,5856,6940,66,0x300f7,5858,0,0x400fa,5856,5857,5858,0x200f8,5857,0x200f9,5891,0x200f8,5858,0x500c2,6,5860,6894,75,0x500c7,6,5862,6894,79,0x50041,7,5864,85,5860,0x4003d,
    6,5865,5864,0x500c2,6,5867,5865,5862,0x50080,6,5870,5862,6940,0x500ac,12,5871,5870,94,0x300f7,5882,0,0x400fa,5871,5872,5882,0x200f8,5872,0x50080,6,5874,5860,99,0x50041,7,5875,85,5874,0x4003d,6,5876,5875,0x50082,6,5878,94,5862,0x500c4,6,5879,5876,
    5878,0x500c5,6,5881,5867,5879,0x200f9,5882,0x200f8,5882,0x700f5,6,6951,5867,5858,5881,5872,0x50080,6,5885,6894,6940,0x500c4,6,5888,99,6940,0x50082,6,5889,5888,99,0x500c7,6,5890,6951,5889,0x200f9,5891,0x200f8,5891,0x700f5,6,7922,6894,5857,5885,5882,
    0x700f5,6,6952,66,5857,5890,5882,0x50041,7,5376,4987,6771,0x3003e,5376,6952,0x200f9,5377,0x200f8,5377,0x50080,6,5379,6771,232,0x200f9,5295,0x200f8,5380,0x500ab,12,5382,5059,66,0x300f7,5405,0,0x400fa,5382,5383,5405,0x200f8,5383,0x200f9,5384,0x200f8,
    5384,0x700f5,6,6893,6894,5383,7923,5401,0x700f5,6,6783,66,5383,5403,5401,0x500b0,12,5387,6783,279,0x400f6,5404,5401,0,0x400fa,5387,5388,5404,0x200f8,5388,0x500aa,12,5391,6783,66,0x300f7,5397,0,0x400fa,5391,5392,5395,0x200f8,5395,0x200f9,5397,0x200f8,
    5392,0x50082,6,5394,5059,99,0x200f9,5397,0x200f8,5397,0x700f5,6,6891,5394,5392,5059,5395,0x300f7,5937,0,0x300fb,66,5900,0x200f8,5900,0x500aa,12,5902,6891,66,0x300f7,5904,0,0x400fa,5902,5903,5904,0x200f8,5903,0x200f9,5937,0x200f8,5904,0x500c2,6,5906,
    6893,75,0x500c7,6,5908,6893,79,0x50041,7,5910,85,5906,0x4003d,6,5911,5910,0x500c2,6,5913,5911,5908,0x50080,6,5916,5908,6891,0x500ac,12,5917,5916,94,0x300f7,5928,0,0x400fa,5917,5918,5928,0x200f8,5918,0x50080,6,5920,5906,99,0x50041,7,5921,85,5920,
    0x4003d,6,5922,5921,0x50082,6,5924,94,5908,0x500c4,6,5925,5922,5924,0x500c5,6,5927,5913,5925,0x200f9,5928,0x200f8,5928,0x700f5,6,6908,5913,5904,5927,5918,0x50080,6,5931,6893,6891,0x500c4,6,5934,99,6891,0x50082,6,5935,5934,99,0x500c7,6,5936,6908,5935,
    0x200f9,5937,0x200f8,5937,0x700f5,6,7923,6893,5903,5931,5928,0x700f5,6,6909,66,5903,5936,5928,0x50041,7,5400,4991,6783,0x3003e,5400,6909,0x200f9,5401,0x200f8,5401,0x50080,6,5403,6783,232,0x200f9,5384,0x200f8,5404,0x200f9,5405,0x200f8,5405,0x200f9,
    5406,0x200f8,5406,0x700f5,6,6784,66,5405,5522,5520,0x500b0,12,5409,6784,279,0x400f6,5523,5520,0,0x400fa,5409,5410,5523,0x200f8,5410,0x50041,7,5413,4987,6784,0x4003d,6,5414,5413,0x500aa,12,5946,5056,178,0x300f7,5990,0,0x400fa,5946,5947,5953,0x200f8,
    5953,0x500aa,12,5955,5056,289,0x300f7,5988,0,0x400fa,5955,5956,5966,0x200f8,5966,0x500b0,12,5968,5414,82,0x300f7,5980,0,0x400fa,5968,5969,5970,0x200f8,5970,0x500b0,12,5972,5414,366,0x300f7,5978,0,0x400fa,5972,5973,5974,0x200f8,5974,0x500b0,12,5976,
    5414,549,0x600a9,6,5977,5976,551,552,0x200f9,5978,0x200f8,5973,0x200f9,5978,0x200f8,5978,0x700f5,6,6799,546,5973,5977,5974,0x200f9,5980,0x200f8,5969,0x200f9,5980,0x200f8,5980,0x700f5,6,6800,539,5969,6799,5978,0x500c7,6,5983,5414,289,0x50084,6,5984,
    366,5983,0x500c2,6,5985,6800,5984,0x500c7,6,5986,5985,330,0x4007c,20,5987,5986,0x200f9,5988,0x200f8,5956,0x500b0,12,5958,5414,82,0x600a9,6,5959,5958,524,525,0x500c7,6,5961,5414,289,0x50084,6,5962,366,5961,0x500c2,6,5963,5959,5962,0x500c7,6,5964,5963,
    330,0x4007c,20,5965,5964,0x200f9,5988,0x200f8,5988,0x700f5,20,6803,5965,5956,5987,5980,0x200f9,5990,0x200f8,5947,0x50084,6,5949,366,5414,0x500c2,6,5950,510,5949,0x500c7,6,5951,5950,330,0x4007c,20,5952,5951,0x200f9,5990,0x200f8,5990,0x700f5,20,6804,
    5952,5947,6803,5988,0x300f7,5432,0,0x400fa,5382,5419,5432,0x200f8,5419,0x50041,7,5422,4991,6784,0x4003d,6,5423,5422,0x500aa,12,5999,5059,178,0x300f7,6043,0,0x400fa,5999,6000,6006,0x200f8,6006,0x500aa,12,6008,5059,289,0x300f7,6041,0,0x400fa,6008,6009,
    6019,0x200f8,6019,0x500b0,12,6021,5423,82,0x300f7,6033,0,0x400fa,6021,6022,6023,0x200f8,6023,0x500b0,12,6025,5423,366,0x300f7,6031,0,0x400fa,6025,6026,6027,0x200f8,6027,0x500b0,12,6029,5423,549,0x600a9,6,6030,6029,551,552,0x200f9,6031,0x200f8,6026,
    0x200f9,6031,0x200f8,6031,0x700f5,6,6816,546,6026,6030,6027,0x200f9,6033,0x200f8,6022,0x200f9,6033,0x200f8,6033,0x700f5,6,6817,539,6022,6816,6031,0x500c7,6,6036,5423,289,0x50084,6,6037,366,6036,0x500c2,6,6038,6817,6037,0x500c7,6,6039,6038,330,
    0x4007c,20,6040,6039,0x200f9,6041,0x200f8,6009,0x500b0,12,6011,5423,82,0x600a9,6,6012,6011,524,525,0x500c7,6,6014,5423,289,0x50084,6,6015,366,6014,0x500c2,6,6016,6012,6015,0x500c7,6,6017,6016,330,0x4007c,20,6018,6017,0x200f9,6041,0x200f8,6041,
    0x700f5,20,6820,6018,6009,6040,6033,0x200f9,6043,0x200f8,6000,0x50084,6,6002,366,5423,0x500c2,6,6003,510,6002,0x500c7,6,6004,6003,330,0x4007c,20,6005,6004,0x200f9,6043,0x200f8,6043,0x700f5,20,6821,6005,6000,6820,6041,0x500ab,12,5426,6697,66,0x600a9,
    20,8258,5426,6804,6821,0x600a9,20,8259,5426,6821,6804,0x200f9,5432,0x200f8,5432,0x700f5,20,6856,6804,5990,8258,6043,0x700f5,20,6850,6804,5990,8259,6043,0x50041,7,5434,4985,6784,0x4003d,6,5435,5434,0x50084,6,5436,178,5435,0x50041,671,5437,4961,5436,
    0x4003d,665,5438,5437,0x4007c,1246,5439,5438,0x4003d,6,5442,5434,0x50084,6,5443,178,5442,0x50080,6,5444,5443,99,0x50041,671,5445,4961,5444,0x4003d,665,5446,5445,0x4007c,1246,5447,5446,0x50082,20,5449,1266,6850,0x8004f,749,5451,5439,5439,0,1,2,
    0x60050,749,5452,5449,5449,5449,0x50084,749,5453,5452,5451,0x8004f,749,5456,5447,5447,0,1,2,0x60050,749,5457,6850,6850,6850,0x50084,749,5458,5457,5456,0x50080,749,5459,5453,5458,0x50080,749,5461,5459,8246,0x500c3,749,5463,5461,8247,0x50082,20,5465,
    1266,6856,0x50051,20,5467,5439,3,0x50084,20,5468,5465,5467,0x50051,20,5471,5447,3,0x50084,20,5472,6856,5471,0x50080,20,5473,5468,5472,0x50080,20,5474,5473,1279,0x500c3,20,5475,5474,428,0x50051,20,5476,5463,0,0x50051,20,5477,5463,1,0x50051,20,5478,
    5463,2,0x70050,1246,5479,5476,5477,5478,5475,0x500aa,12,5481,6690,99,0x300f7,5499,0,0x400fa,5481,5482,5485,0x200f8,5485,0x500aa,12,5487,6690,178,0x300f7,5498,0,0x400fa,5487,5488,5491,0x200f8,5491,0x500aa,12,5493,6690,289,0x300f7,5497,0,0x400fa,5493,
    5494,5497,0x200f8,5494,0x9004f,1246,5496,5479,5479,0,1,3,2,0x200f9,5497,0x200f8,5497,0x700f5,1246,8336,5479,5491,5496,5494,0x200f9,5498,0x200f8,5488,0x9004f,1246,5490,5479,5479,0,3,2,1,0x200f9,5498,0x200f8,5498,0x700f5,1246,8335,8336,5497,5490,5488,
    0x200f9,5499,0x200f8,5482,0x9004f,1246,5484,5479,5479,3,1,2,0,0x200f9,5499,0x200f8,5499,0x700f5,1246,8334,8335,5498,5484,5482,0x50051,20,5502,8334,0,0x4007c,6,5503,5502,0x50051,20,5505,8334,1,0x4007c,6,5506,5505,0x500c4,6,5507,5506,223,0x500c5,6,
    5508,5503,5507,0x50051,20,5510,8334,2,0x4007c,6,5511,5510,0x500c4,6,5512,5511,124,0x500c5,6,5513,5508,5512,0x50051,20,5515,8334,3,0x4007c,6,5516,5515,0x500c4,6,5517,5516,1337,0x500c5,6,5518,5513,5517,0x50041,7,5519,283,6784,0x3003e,5519,5518,0x200f9,
    5520,0x200f8,5520,0x50080,6,5522,6784,232,0x200f9,5406,0x200f8,5523,0x200f9,5524,0x200f8,5524,0x200f9,2726,0x200f8,2725,0x3003e,4290,1464,0x3003e,4297,1598,0x3003e,4306,1665,0x3003e,4324,945,0x3003e,4328,1035,0x300f7,4655,0,0x300fb,66,4342,0x200f8,
    4342,0x4003d,6,4344,2562,0x500c7,6,4345,4344,289,0x500b0,12,4346,4345,178,0x300f7,4355,0,0x400fa,4346,4347,4351,0x200f8,4351,0x4003d,6,4353,2562,0x500c7,6,4354,4353,79,0x200f9,4355,0x200f8,4347,0x4003d,6,4349,2562,0x500c7,6,4350,4349,289,0x200f9,
    4355,0x200f8,4355,0x700f5,6,6993,4350,4347,4354,4351,0x50041,7,4358,4290,6993,0x4003d,6,4359,4358,0x500b0,12,4361,6993,178,0x600a9,6,4362,4361,178,1472,0x500aa,12,4364,4359,66,0x300f7,4377,0,0x400fa,4364,4365,4377,0x200f8,4365,0x200f9,4366,0x200f8,
    4366,0x700f5,6,7155,66,4365,4375,4370,0x500b0,12,4369,7155,279,0x400f6,4376,4370,0,0x400fa,4369,4370,4376,0x200f8,4370,0x50041,6679,4372,1489,7155,0x3003e,4372,1492,0x50080,6,4375,7155,232,0x200f9,4366,0x200f8,4376,0x200f9,4655,0x200f8,4377,0x200f9,
    4378,0x200f8,4378,0x700f5,6,6994,66,4377,4387,4382,0x500b0,12,4381,6994,549,0x400f6,4388,4382,0,0x400fa,4381,4382,4388,0x200f8,4382,0x50041,21,4384,4293,6994,0x3003e,4384,218,0x50080,6,4387,6994,232,0x200f9,4378,0x200f8,4388,0x500c7,6,4390,4359,1515,
    0x500c2,6,4393,4359,1520,0x500c7,6,4394,4393,79,0x50080,6,4395,4390,4394,0x200f9,4396,0x200f8,4396,0x700f5,6,7001,4362,4388,7966,4432,0x700f5,6,6996,4390,4388,4434,4432,0x500b0,12,4400,6996,4395,0x400f6,4435,4432,0,0x400fa,4400,4401,4435,0x200f8,
    4401,0x50041,7,4403,4297,6996,0x4003d,6,4404,4403,0x500c2,6,4406,4404,223,0x500c7,6,4407,4406,633,0x300f7,4700,0,0x300fb,66,4663,0x200f8,4663,0x500aa,12,4665,4407,66,0x300f7,4667,0,0x400fa,4665,4666,4667,0x200f8,4666,0x200f9,4700,0x200f8,4667,
    0x500c2,6,4669,7001,75,0x500c7,6,4671,7001,79,0x50041,7,4673,85,4669,0x4003d,6,4674,4673,0x500c2,6,4676,4674,4671,0x50080,6,4679,4671,4407,0x500ac,12,4680,4679,94,0x300f7,4691,0,0x400fa,4680,4681,4691,0x200f8,4681,0x50080,6,4683,4669,99,0x50041,7,
    4684,85,4683,0x4003d,6,4685,4684,0x50082,6,4687,94,4671,0x500c4,6,4688,4685,4687,0x500c5,6,4690,4676,4688,0x200f9,4691,0x200f8,4691,0x700f5,6,7144,4676,4667,4690,4681,0x50080,6,4694,7001,4407,0x500c4,6,4697,99,4407,0x50082,6,4698,4697,99,0x500c7,6,
    4699,7144,4698,0x200f9,4700,0x200f8,4700,0x700f5,6,7966,7001,4666,4694,4691,0x700f5,6,7145,66,4666,4699,4691,0x500c7,6,4411,4404,1613,0x500ab,12,4412,4411,66,0x300f7,4419,0,0x400fa,4412,4413,4419,0x200f8,4413,0x400cc,6,4415,7145,0x50082,6,4417,94,
    4407,0x500c2,6,4418,4415,4417,0x200f9,4419,0x200f8,4419,0x700f5,6,7151,7145,4700,4418,4413,0x500c7,6,4421,4404,633,0x500c2,6,4424,4404,1149,0x500c7,6,4425,4424,633,0x500c4,6,4426,7151,4425,0x4007c,20,4427,4426,0x50041,21,4428,4293,4421,0x4003d,20,
    4429,4428,0x500c5,20,4430,4429,4427,0x3003e,4428,4430,0x200f9,4432,0x200f8,4432,0x50080,6,4434,6996,232,0x200f9,4396,0x200f8,4435,0x500c7,6,4437,4359,1639,0x500ab,12,4438,4437,66,0x500c7,6,4440,4359,1644,0x500ab,12,4441,4440,66,0x500c2,6,4443,4359,
    124,0x500c7,6,4444,4443,79,0x50041,7,4446,4306,6993,0x4003d,6,4447,4446,0x300f7,4451,0,0x400fa,4441,4449,4451,0x200f8,4449,0x500c2,6,4715,7001,75,0x500c7,6,4717,7001,79,0x50041,7,4719,85,4715,0x4003d,6,4720,4719,0x500c2,6,4722,4720,4717,0x50080,6,
    4725,4717,1472,0x500ac,12,4726,4725,94,0x300f7,4737,0,0x400fa,4726,4727,4737,0x200f8,4727,0x50080,6,4729,4715,99,0x50041,7,4730,85,4729,0x4003d,6,4731,4730,0x50082,6,4733,94,4717,0x500c4,6,4734,4731,4733,0x500c5,6,4736,4722,4734,0x200f9,4737,0x200f8,
    4737,0x700f5,6,7005,4722,4449,4736,4727,0x50080,6,4740,7001,1472,0x500c7,6,4745,7005,79,0x200f9,4451,0x200f8,4451,0x700f5,6,7029,7001,4435,4740,4737,0x700f5,6,7009,66,4435,4745,4737,0x200f9,4452,0x200f8,4452,0x700f5,6,7007,66,4451,4527,4525,0x500b0,
    12,4455,7007,289,0x400f6,4528,4525,0,0x400fa,4455,4456,4528,0x200f8,4456,0x50084,6,4459,82,7007,0x500c2,6,4460,4447,4459,0x500c7,6,4461,4460,633,0x50084,6,4463,7007,82,0x50041,21,4464,4293,4463,0x4003d,20,4465,4464,0x300f7,4471,0,0x400fa,2727,4467,
    4471,0x200f8,4467,0x4007c,20,4752,4444,0x600ca,20,4753,4465,218,4752,0x200f9,4471,0x200f8,4471,0x700f5,20,7109,4465,4456,4753,4467,0x200f9,4472,0x200f8,4472,0x700f5,6,7092,66,4471,4523,4521,0x500b0,12,4475,7092,82,0x400f6,4524,4521,0,0x400fa,4475,
    4476,4524,0x200f8,4476,0x50080,6,4480,4463,7092,0x50041,21,4481,4293,4480,0x4003d,20,4482,4481,0x500aa,12,4484,7092,66,0x300f7,4513,0,0x400fa,4484,4485,4487,0x200f8,4487,0x500a6,12,4490,2727,4438,0x300f7,4495,0,0x400fa,4490,4491,4495,0x200f8,4491,
    0x4007c,20,4758,4461,0x600ca,20,4759,4482,218,4758,0x200f9,4495,0x200f8,4495,0x700f5,20,7106,4482,4487,4759,4491,0x300f7,4512,0,0x400fa,4438,4497,4512,0x200f8,4497,0x50080,20,4500,7106,7109,0x500c4,6,4502,99,4444,0x50082,6,4503,4502,99,0x4007c,20,
    4504,4503,0x500c7,20,4505,4500,4504,0x300f7,4511,0,0x400fa,2727,4507,4511,0x200f8,4507,0x4007c,20,4764,4444,0x600ca,20,4765,4505,218,4764,0x200f9,4511,0x200f8,4511,0x700f5,20,7124,4505,4497,4765,4507,0x200f9,4512,0x200f8,4512,0x700f5,20,7123,7106,
    4495,7124,4511,0x200f9,4513,0x200f8,4485,0x200f9,4513,0x200f8,4513,0x700f5,20,7122,7109,4485,7123,4512,0x300f7,4843,0,0x300fb,66,4776,0x200f8,4776,0x400a8,12,4778,2727,0x300f7,4800,0,0x400fa,4778,4779,4800,0x200f8,4779,0x500ae,12,4781,4444,633,
    0x500aa,12,4783,7122,218,0x500a6,12,4784,4781,4783,0x300f7,4787,0,0x400fa,4784,4785,4787,0x200f8,4785,0x200f9,4843,0x200f8,4787,0x500c4,20,4790,232,4444,0x50082,20,4791,4790,232,0x500aa,12,4792,7122,4791,0x300f7,4794,0,0x400fa,4792,4793,4794,0x200f8,
    4793,0x200f9,4843,0x200f8,4794,0x500c4,20,4796,7122,124,0x50080,20,4797,4796,1373,0x500c3,20,4799,4797,4444,0x200f9,4843,0x200f8,4800,0x500ae,12,4802,4444,279,0x500aa,12,4804,7122,218,0x500a6,12,4805,4802,4804,0x300f7,4808,0,0x400fa,4805,4806,4808,
    0x200f8,4806,0x200f9,4843,0x200f8,4808,0x500b1,12,4810,7122,218,0x300f7,4817,0,0x400fa,4810,4812,4815,0x200f8,4815,0x200f9,4817,0x200f8,4812,0x4007e,20,4814,7122,0x200f9,4817,0x200f8,4817,0x700f5,20,7131,4814,4812,7122,4815,0x50082,6,4821,4444,99,
    0x500c4,20,4822,232,4821,0x50082,20,4823,4822,232,0x500af,12,4824,7131,4823,0x300f7,4833,0,0x400fa,4824,4825,4826,0x200f8,4826,0x500c4,20,4828,7131,1413,0x50080,20,4829,4828,1415,0x500c3,20,4832,4829,4821,0x200f9,4833,0x200f8,4825,0x200f9,4833,
    0x200f8,4833,0x700f5,20,7133,1410,4825,4832,4826,0x300f7,4841,0,0x400fa,4810,4836,4839,0x200f8,4839,0x200f9,4841,0x200f8,4836,0x4007e,20,4838,7133,0x200f9,4841,0x200f8,4841,0x700f5,20,7136,4838,4836,7133,4839,0x200f9,4843,0x200f8,4843,0xd00f5,20,
    7137,7122,4785,1369,4793,4799,4794,7122,4806,7136,4841,0x60041,21,4520,4319,7092,7007,0x3003e,4520,7137,0x200f9,4521,0x200f8,4521,0x50080,6,4523,7092,232,0x200f9,4472,0x200f8,4524,0x200f9,4525,0x200f8,4525,0x50080,6,4527,7007,232,0x200f9,4452,
    0x200f8,4528,0x50041,7,4530,4324,7009,0x4003d,6,4531,4530,0x500c7,6,4532,4531,633,0x200f9,4533,0x200f8,4533,0x700f5,6,7027,7029,4528,8033,4651,0x700f5,6,7010,66,4528,4653,4651,0x500b0,12,4536,7010,279,0x400f6,4654,4651,0,0x400fa,4536,4537,4654,
    0x200f8,4537,0x300f7,4547,0,0x400fa,4441,4539,4546,0x200f8,4546,0x200f9,4547,0x200f8,4539,0x50041,7,4541,4328,7009,0x4003d,6,4542,4541,0x500c2,6,4544,4542,7010,0x500c7,6,4545,4544,99,0x200f9,4547,0x200f8,4547,0x700f5,6,7017,4545,4539,66,4546,0x600a9,
    6,4550,4441,289,82,0x500aa,12,4552,7010,66,0x400a8,12,4553,4552,0x300f7,4560,0,0x400fa,4553,4554,4560,0x200f8,4554,0x500aa,12,4558,7010,4532,0x500a7,12,4559,4441,4558,0x200f9,4560,0x200f8,4560,0x700f5,12,4561,4552,4547,4559,4554,0x300f7,4567,0,
    0x400fa,4561,4562,4565,0x200f8,4565,0x200f9,4567,0x200f8,4562,0x50082,6,4564,4550,99,0x200f9,4567,0x200f8,4567,0x700f5,6,7023,4564,4562,4550,4565,0x300f7,4889,0,0x300fb,66,4852,0x200f8,4852,0x500aa,12,4854,7023,66,0x300f7,4856,0,0x400fa,4854,4855,
    4856,0x200f8,4855,0x200f9,4889,0x200f8,4856,0x500c2,6,4858,7027,75,0x500c7,6,4860,7027,79,0x50041,7,4862,85,4858,0x4003d,6,4863,4862,0x500c2,6,4865,4863,4860,0x50080,6,4868,4860,7023,0x500ac,12,4869,4868,94,0x300f7,4880,0,0x400fa,4869,4870,4880,
    0x200f8,4870,0x50080,6,4872,4858,99,0x50041,7,4873,85,4872,0x4003d,6,4874,4873,0x50082,6,4876,94,4860,0x500c4,6,4877,4874,4876,0x500c5,6,4879,4865,4877,0x200f9,4880,0x200f8,4880,0x700f5,6,7033,4865,4856,4879,4870,0x50080,6,4883,7027,7023,0x500c4,6,
    4886,99,7023,0x50082,6,4887,4886,99,0x500c7,6,4888,7033,4887,0x200f9,4889,0x200f8,4889,0x700f5,6,8033,7027,4855,4883,4880,0x700f5,6,7034,66,4855,4888,4880,0x500aa,12,4898,4550,178,0x300f7,4942,0,0x400fa,4898,4899,4905,0x200f8,4905,0x500aa,12,4907,
    4550,289,0x300f7,4940,0,0x400fa,4907,4908,4918,0x200f8,4918,0x500b0,12,4920,7034,82,0x300f7,4932,0,0x400fa,4920,4921,4922,0x200f8,4922,0x500b0,12,4924,7034,366,0x300f7,4930,0,0x400fa,4924,4925,4926,0x200f8,4926,0x500b0,12,4928,7034,549,0x600a9,6,
    4929,4928,551,552,0x200f9,4930,0x200f8,4925,0x200f9,4930,0x200f8,4930,0x700f5,6,7038,546,4925,4929,4926,0x200f9,4932,0x200f8,4921,0x200f9,4932,0x200f8,4932,0x700f5,6,7039,539,4921,7038,4930,0x500c7,6,4935,7034,289,0x50084,6,4936,366,4935,0x500c2,6,
    4937,7039,4936,0x500c7,6,4938,4937,330,0x4007c,20,4939,4938,0x200f9,4940,0x200f8,4908,0x500b0,12,4910,7034,82,0x600a9,6,4911,4910,524,525,0x500c7,6,4913,7034,289,0x50084,6,4914,366,4913,0x500c2,6,4915,4911,4914,0x500c7,6,4916,4915,330,0x4007c,20,
    4917,4916,0x200f9,4940,0x200f8,4940,0x700f5,20,7042,4917,4908,4939,4932,0x200f9,4942,0x200f8,4899,0x50084,6,4901,366,7034,0x500c2,6,4902,510,4901,0x500c7,6,4903,4902,330,0x4007c,20,4904,4903,0x200f9,4942,0x200f8,4942,0x700f5,20,7043,4904,4899,7042,
    4940,0x50082,20,4574,1266,7043,0x50084,6,4576,178,7017,0x50041,1828,4577,4319,4576,0x4003d,749,4578,4577,0x60050,749,4579,4574,4574,4574,0x50084,749,4580,4579,4578,0x50080,6,4584,4576,99,0x50041,1828,4585,4319,4584,0x4003d,749,4586,4585,0x60050,749,
    4587,7043,7043,7043,0x50084,749,4588,4587,4586,0x50080,749,4589,4580,4588,0x50080,749,4591,4589,8246,0x500c3,749,4593,4591,8247,0x3003e,4336,4593,0x200f9,4594,0x200f8,4594,0x700f5,6,7052,66,4942,4637,4635,0x500b0,12,4597,7052,289,0x400f6,4638,4635,0,
    0x400fa,4597,4598,4638,0x200f8,4598,0x400a8,12,4601,2727,0x300f7,4632,0,0x400fa,4601,4602,4609,0x200f8,4609,0x50041,21,4611,4336,7052,0x4003d,20,4612,4611,0x500b1,12,4613,4612,218,0x300f7,4630,0,0x400fa,4613,4614,4623,0x200f8,4623,0x4003d,20,4626,
    4611,0x50084,20,4627,4626,1869,0x500c3,20,4628,4627,75,0x4007c,6,4629,4628,0x200f9,4630,0x200f8,4614,0x4003d,20,4617,4611,0x50084,20,4619,4617,8249,0x500c3,20,4620,4619,75,0x4007c,6,4621,4620,0x500c5,6,4622,4621,1644,0x200f9,4630,0x200f8,4630,
    0x700f5,6,7080,4622,4614,4629,4623,0x200f9,4632,0x200f8,4602,0x50041,21,4604,4336,7052,0x4003d,20,4605,4604,0x50084,20,4606,4605,1869,0x500c3,20,4607,4606,428,0x4007c,6,4608,4607,0x200f9,4632,0x200f8,4632,0x700f5,6,7081,4608,4602,7080,4630,0x50041,7,
    4634,4338,7052,0x3003e,4634,7081,0x200f9,4635,0x200f8,4635,0x50080,6,4637,7052,232,0x200f9,4594,0x200f8,4638,0x50041,7,4640,4338,66,0x4003d,6,4641,4640,0x50041,7,4642,4338,99,0x4003d,6,4643,4642,0x500c4,6,4644,4643,124,0x500c5,6,4645,4641,4644,
    0x50041,7,4646,4338,178,0x4003d,6,4647,4646,0x500c5,6,4648,4647,1491,0x50050,1486,4649,4645,4648,0x50041,6679,4650,1489,7010,0x3003e,4650,4649,0x200f9,4651,0x200f8,4651,0x50080,6,4653,7010,232,0x200f9,4533,0x200f8,4654,0x200f9,4655,0x200f8,4655,
    0x200f9,2726,0x200f8,2726,0x200f9,2698,0x200f8,2697,0x4003d,6,2702,2562,0x4003d,6,2705,2568,0x300f7,3878,0,0x400fa,2699,3869,3874,0x200f8,3874,0x500c7,6,3876,2702,330,0x4007c,20,3877,3876,0x200f9,3878,0x200f8,3869,0x4007c,20,3871,2702,0x600ca,20,
    3872,3871,218,223,0x7000c,20,3873,1,42,3872,326,0x200f9,3878,0x200f8,3878,0x700f5,20,7156,3873,3869,3877,3874,0x300f7,3891,0,0x400fa,2699,3881,3886,0x200f8,3886,0x500c2,6,3888,2702,223,0x500c7,6,3889,3888,330,0x4007c,20,3890,3889,0x200f9,3891,
    0x200f8,3881,0x4007c,20,3883,2702,0x600ca,20,3884,3883,223,223,0x7000c,20,3885,1,42,3884,326,0x200f9,3891,0x200f8,3891,0x700f5,20,7159,3885,3881,3890,3886,0x300f7,3906,0,0x400fa,2699,3894,3902,0x200f8,3902,0x500ad,12,3905,7156,7159,0x200f9,3906,
    0x200f8,3894,0x4007c,20,3896,2702,0x600ca,20,3897,3896,218,223,0x600ca,20,3900,3896,223,223,0x500ad,12,3901,3897,3900,0x200f9,3906,0x200f8,3906,0x700f5,12,7163,3901,3894,3905,3902,0x50041,21,3909,369,218,0x3003e,3909,7156,0x50041,21,3911,369,232,
    0x3003e,3911,7159,0x300f7,3963,0,0x400fa,7163,3913,3935,0x200f8,3935,0x200f9,3936,0x200f8,3936,0x700f5,20,7166,232,3935,3942,3953,0x500b1,12,3939,7166,75,0x400f6,3956,3953,0,0x400fa,3939,3940,3956,0x200f8,3940,0x50080,20,3942,7166,232,0x50082,20,
    3944,75,7166,0x50084,20,3946,3944,7156,0x50084,20,3949,7166,7159,0x50080,20,3950,3946,3949,0x500af,12,4049,3950,218,0x300f7,4065,0,0x400fa,4049,4050,4057,0x200f8,4057,0x50082,20,4061,245,3950,0x50087,20,4064,4061,8250,0x200f9,4065,0x200f8,4050,
    0x50080,20,4054,3950,245,0x50087,20,4056,4054,75,0x200f9,4065,0x200f8,4065,0x700f5,20,7171,4056,4050,4064,4057,0x50041,21,3952,369,3942,0x3003e,3952,7171,0x200f9,3953,0x200f8,3953,0x200f9,3936,0x200f8,3956,0x600a9,20,3958,2699,326,218,0x50041,21,
    3959,369,428,0x3003e,3959,3958,0x600a9,20,3961,2699,433,434,0x50041,21,3962,369,385,0x3003e,3962,3961,0x200f9,3963,0x200f8,3913,0x200f9,3914,0x200f8,3914,0x700f5,20,7173,232,3913,3920,3931,0x500b1,12,3917,7173,385,0x400f6,3934,3931,0,0x400fa,3917,
    3918,3934,0x200f8,3918,0x50080,20,3920,7173,232,0x50082,20,3922,385,7173,0x50084,20,3924,3922,7156,0x50084,20,3927,7173,7159,0x50080,20,3928,3924,3927,0x500af,12,4027,3928,218,0x300f7,4043,0,0x400fa,4027,4028,4035,0x200f8,4035,0x50082,20,4039,258,
    3928,0x50087,20,4042,4039,8252,0x200f9,4043,0x200f8,4028,0x50080,20,4032,3928,258,0x50087,20,4034,4032,385,0x200f9,4043,0x200f8,4043,0x700f5,20,7284,4034,4028,4042,4035,0x50041,21,3930,369,3920,0x3003e,3930,7284,0x200f9,3931,0x200f8,3931,0x200f9,
    3914,0x200f8,3934,0x200f9,3963,0x200f8,3963,0x200f9,3964,0x200f8,3964,0x700f5,6,7174,66,3963,4021,4019,0x500b0,12,3967,7174,279,0x400f6,4022,4019,0,0x400fa,3967,3968,4022,0x200f8,3968,0x50084,6,3970,289,7174,0x50080,6,3971,279,3970,0x500ae,12,3973,
    3971,94,0x300f7,3997,0,0x400fa,3973,3974,3979,0x200f8,3979,0x500ac,12,3981,3971,461,0x300f7,3995,0,0x400fa,3981,3982,3991,0x200f8,3991,0x500c2,6,3994,2702,3971,0x200f9,3995,0x200f8,3982,0x500c2,6,3985,2702,3971,0x50082,6,3988,279,3970,0x500c4,6,3989,
    2705,3988,0x500c5,6,3990,3985,3989,0x200f9,3995,0x200f8,3995,0x700f5,6,7254,3990,3982,3994,3991,0x200f9,3997,0x200f8,3974,0x50080,6,3977,3970,8251,0x500c2,6,3978,2705,3977,0x200f9,3997,0x200f8,3997,0x700f5,6,7255,3978,3974,7254,3995,0x500c7,6,4000,
    7255,482,0x50041,21,4001,369,4000,0x4003d,20,4002,4001,0x4007c,6,4003,4002,0x500c7,6,4004,4003,330,0x500c4,6,4016,4004,66,0x500c5,6,4017,66,4016,0x50041,7,4018,283,7174,0x3003e,4018,4017,0x200f9,4019,0x200f8,4019,0x50080,6,4021,7174,232,0x200f9,3964,
    0x200f8,4022,0x50041,7,2712,85,245,0x4003d,6,2713,2712,0x50041,7,2715,85,258,0x4003d,6,2716,2715,0x300f7,4097,0,0x400fa,2710,4088,4093,0x200f8,4093,0x500c7,6,4095,2713,330,0x4007c,20,4096,4095,0x200f9,4097,0x200f8,4088,0x4007c,20,4090,2713,0x600ca,
    20,4091,4090,218,223,0x7000c,20,4092,1,42,4091,326,0x200f9,4097,0x200f8,4097,0x700f5,20,7175,4092,4088,4096,4093,0x300f7,4110,0,0x400fa,2710,4100,4105,0x200f8,4105,0x500c2,6,4107,2713,223,0x500c7,6,4108,4107,330,0x4007c,20,4109,4108,0x200f9,4110,
    0x200f8,4100,0x4007c,20,4102,2713,0x600ca,20,4103,4102,223,223,0x7000c,20,4104,1,42,4103,326,0x200f9,4110,0x200f8,4110,0x700f5,20,7178,4104,4100,4109,4105,0x300f7,4125,0,0x400fa,2710,4113,4121,0x200f8,4121,0x500ad,12,4124,7175,7178,0x200f9,4125,
    0x200f8,4113,0x4007c,20,4115,2713,0x600ca,20,4116,4115,218,223,0x600ca,20,4119,4115,223,223,0x500ad,12,4120,4116,4119,0x200f9,4125,0x200f8,4125,0x700f5,12,7182,4120,4113,4124,4121,0x3003e,3909,7175,0x3003e,3911,7178,0x300f7,4182,0,0x400fa,7182,4132,
    4154,0x200f8,4154,0x200f9,4155,0x200f8,4155,0x700f5,20,7185,232,4154,4161,4172,0x500b1,12,4158,7185,75,0x400f6,4175,4172,0,0x400fa,4158,4159,4175,0x200f8,4159,0x50080,20,4161,7185,232,0x50082,20,4163,75,7185,0x50084,20,4165,4163,7175,0x50084,20,4168,
    7185,7178,0x50080,20,4169,4165,4168,0x500af,12,4268,4169,218,0x300f7,4284,0,0x400fa,4268,4269,4276,0x200f8,4276,0x50082,20,4280,245,4169,0x50087,20,4283,4280,8250,0x200f9,4284,0x200f8,4269,0x50080,20,4273,4169,245,0x50087,20,4275,4273,75,0x200f9,
    4284,0x200f8,4284,0x700f5,20,7190,4275,4269,4283,4276,0x50041,21,4171,369,4161,0x3003e,4171,7190,0x200f9,4172,0x200f8,4172,0x200f9,4155,0x200f8,4175,0x600a9,20,4177,2710,326,218,0x50041,21,4178,369,428,0x3003e,4178,4177,0x600a9,20,4180,2710,433,434,
    0x50041,21,4181,369,385,0x3003e,4181,4180,0x200f9,4182,0x200f8,4132,0x200f9,4133,0x200f8,4133,0x700f5,20,7192,232,4132,4139,4150,0x500b1,12,4136,7192,385,0x400f6,4153,4150,0,0x400fa,4136,4137,4153,0x200f8,4137,0x50080,20,4139,7192,232,0x50082,20,
    4141,385,7192,0x50084,20,4143,4141,7175,0x50084,20,4146,7192,7178,0x50080,20,4147,4143,4146,0x500af,12,4246,4147,218,0x300f7,4262,0,0x400fa,4246,4247,4254,0x200f8,4254,0x50082,20,4258,258,4147,0x50087,20,4261,4258,8252,0x200f9,4262,0x200f8,4247,
    0x50080,20,4251,4147,258,0x50087,20,4253,4251,385,0x200f9,4262,0x200f8,4262,0x700f5,20,7238,4253,4247,4261,4254,0x50041,21,4149,369,4139,0x3003e,4149,7238,0x200f9,4150,0x200f8,4150,0x200f9,4133,0x200f8,4153,0x200f9,4182,0x200f8,4182,0x200f9,4183,
    0x200f8,4183,0x700f5,6,7193,66,4182,4240,4238,0x500b0,12,4186,7193,279,0x400f6,4241,4238,0,0x400fa,4186,4187,4241,0x200f8,4187,0x50084,6,4189,289,7193,0x50080,6,4190,279,4189,0x500ae,12,4192,4190,94,0x300f7,4216,0,0x400fa,4192,4193,4198,0x200f8,4198,
    0x500ac,12,4200,4190,461,0x300f7,4214,0,0x400fa,4200,4201,4210,0x200f8,4210,0x500c2,6,4213,2713,4190,0x200f9,4214,0x200f8,4201,0x500c2,6,4204,2713,4190,0x50082,6,4207,279,4189,0x500c4,6,4208,2716,4207,0x500c5,6,4209,4204,4208,0x200f9,4214,0x200f8,
    4214,0x700f5,6,7208,4209,4201,4213,4210,0x200f9,4216,0x200f8,4193,0x50080,6,4196,4189,8251,0x500c2,6,4197,2716,4196,0x200f9,4216,0x200f8,4216,0x700f5,6,7209,4197,4193,7208,4214,0x500c7,6,4219,7209,482,0x50041,21,4220,369,4219,0x4003d,20,4221,4220,
    0x4007c,6,4222,4221,0x500c7,6,4223,4222,330,0x50041,7,4228,283,7193,0x4003d,6,4229,4228,0x500c4,6,4235,4223,366,0x500c5,6,4236,4229,4235,0x3003e,4228,4236,0x200f9,4238,0x200f8,4238,0x50080,6,4240,7193,232,0x200f9,4183,0x200f8,4241,0x200f9,2698,
    0x200f8,2698,0x200f9,2681,0x200f8,2680,0x4003d,6,2685,2562,0x4003d,6,2688,2568,0x300f7,3659,0,0x400fa,2682,3650,3655,0x200f8,3655,0x500c7,6,3657,2685,330,0x4007c,20,3658,3657,0x200f9,3659,0x200f8,3650,0x4007c,20,3652,2685,0x600ca,20,3653,3652,218,
    223,0x7000c,20,3654,1,42,3653,326,0x200f9,3659,0x200f8,3659,0x700f5,20,7286,3654,3650,3658,3655,0x300f7,3672,0,0x400fa,2682,3662,3667,0x200f8,3667,0x500c2,6,3669,2685,223,0x500c7,6,3670,3669,330,0x4007c,20,3671,3670,0x200f9,3672,0x200f8,3662,0x4007c,
    20,3664,2685,0x600ca,20,3665,3664,223,223,0x7000c,20,3666,1,42,3665,326,0x200f9,3672,0x200f8,3672,0x700f5,20,7289,3666,3662,3671,3667,0x300f7,3687,0,0x400fa,2682,3675,3683,0x200f8,3683,0x500ad,12,3686,7286,7289,0x200f9,3687,0x200f8,3675,0x4007c,20,
    3677,2685,0x600ca,20,3678,3677,218,223,0x600ca,20,3681,3677,223,223,0x500ad,12,3682,3678,3681,0x200f9,3687,0x200f8,3687,0x700f5,12,7293,3682,3675,3686,3683,0x50041,21,3690,369,218,0x3003e,3690,7286,0x50041,21,3692,369,232,0x3003e,3692,7289,0x300f7,
    3744,0,0x400fa,7293,3694,3716,0x200f8,3716,0x200f9,3717,0x200f8,3717,0x700f5,20,7296,232,3716,3723,3734,0x500b1,12,3720,7296,75,0x400f6,3737,3734,0,0x400fa,3720,3721,3737,0x200f8,3721,0x50080,20,3723,7296,232,0x50082,20,3725,75,7296,0x50084,20,3727,
    3725,7286,0x50084,20,3730,7296,7289,0x50080,20,3731,3727,3730,0x500af,12,3830,3731,218,0x300f7,3846,0,0x400fa,3830,3831,3838,0x200f8,3838,0x50082,20,3842,245,3731,0x50087,20,3845,3842,8250,0x200f9,3846,0x200f8,3831,0x50080,20,3835,3731,245,0x50087,
    20,3837,3835,75,0x200f9,3846,0x200f8,3846,0x700f5,20,7301,3837,3831,3845,3838,0x50041,21,3733,369,3723,0x3003e,3733,7301,0x200f9,3734,0x200f8,3734,0x200f9,3717,0x200f8,3737,0x600a9,20,3739,2682,326,218,0x50041,21,3740,369,428,0x3003e,3740,3739,
    0x600a9,20,3742,2682,433,434,0x50041,21,3743,369,385,0x3003e,3743,3742,0x200f9,3744,0x200f8,3694,0x200f9,3695,0x200f8,3695,0x700f5,20,7303,232,3694,3701,3712,0x500b1,12,3698,7303,385,0x400f6,3715,3712,0,0x400fa,3698,3699,3715,0x200f8,3699,0x50080,20,
    3701,7303,232,0x50082,20,3703,385,7303,0x50084,20,3705,3703,7286,0x50084,20,3708,7303,7289,0x50080,20,3709,3705,3708,0x500af,12,3808,3709,218,0x300f7,3824,0,0x400fa,3808,3809,3816,0x200f8,3816,0x50082,20,3820,258,3709,0x50087,20,3823,3820,8252,
    0x200f9,3824,0x200f8,3809,0x50080,20,3813,3709,258,0x50087,20,3815,3813,385,0x200f9,3824,0x200f8,3824,0x700f5,20,7349,3815,3809,3823,3816,0x50041,21,3711,369,3701,0x3003e,3711,7349,0x200f9,3712,0x200f8,3712,0x200f9,3695,0x200f8,3715,0x200f9,3744,
    0x200f8,3744,0x200f9,3745,0x200f8,3745,0x700f5,6,7304,66,3744,3802,3800,0x500b0,12,3748,7304,279,0x400f6,3803,3800,0,0x400fa,3748,3749,3803,0x200f8,3749,0x50084,6,3751,289,7304,0x50080,6,3752,279,3751,0x500ae,12,3754,3752,94,0x300f7,3778,0,0x400fa,
    3754,3755,3760,0x200f8,3760,0x500ac,12,3762,3752,461,0x300f7,3776,0,0x400fa,3762,3763,3772,0x200f8,3772,0x500c2,6,3775,2685,3752,0x200f9,3776,0x200f8,3763,0x500c2,6,3766,2685,3752,0x50082,6,3769,279,3751,0x500c4,6,3770,2688,3769,0x500c5,6,3771,3766,
    3770,0x200f9,3776,0x200f8,3776,0x700f5,6,7319,3771,3763,3775,3772,0x200f9,3778,0x200f8,3755,0x50080,6,3758,3751,8251,0x500c2,6,3759,2688,3758,0x200f9,3778,0x200f8,3778,0x700f5,6,7320,3759,3755,7319,3776,0x500c7,6,3781,7320,482,0x50041,21,3782,369,
    3781,0x4003d,20,3783,3782,0x4007c,6,3784,3783,0x500c7,6,3785,3784,330,0x500c4,6,3797,3785,66,0x500c5,6,3798,66,3797,0x50041,7,3799,283,7304,0x3003e,3799,3798,0x200f9,3800,0x200f8,3800,0x50080,6,3802,7304,232,0x200f9,3745,0x200f8,3803,0x200f9,2681,
    0x200f8,2681,0x200f9,2641,0x200f8,2640,0x50041,7,2643,85,245,0x4003d,6,2644,2643,0x50041,7,2646,85,258,0x4003d,6,2647,2646,0x500c7,6,3279,2644,120,0x500c2,6,3281,2644,124,0x500c2,6,3283,3279,130,0x500c2,6,3285,3279,75,0x500c7,6,3286,3285,134,0x500c7,
    6,3288,3279,79,0x60050,126,3289,3283,3286,3288,0x500c2,6,3291,3281,130,0x500c2,6,3293,3281,75,0x500c7,6,3294,3293,134,0x500c7,6,3296,3281,79,0x60050,126,3297,3291,3294,3296,0x50084,126,3306,3289,8241,0x50080,126,3307,3306,160,0x50086,126,3308,3307,
    164,0x50084,126,3311,3297,8241,0x50080,126,3312,3311,160,0x50086,126,3313,3312,164,0x50084,126,3318,8242,3289,0x50080,126,3320,3318,3297,0x50084,126,3322,3320,8241,0x50080,126,3323,3322,188,0x50086,126,3324,3323,192,0x50084,126,3328,8242,3297,
    0x50080,126,3329,3289,3328,0x50084,126,3331,3329,8241,0x50080,126,3332,3331,188,0x50086,126,3333,3332,192,0x50051,6,3344,3308,0,0x50051,6,3346,3308,1,0x500c4,6,3347,3346,223,0x500c5,6,3348,3344,3347,0x50051,6,3350,3308,2,0x500c4,6,3351,3350,124,
    0x500c5,6,3352,3348,3351,0x500c5,6,3353,3352,173,0x50041,7,3354,3275,218,0x3003e,3354,3353,0x50051,6,3356,3313,0,0x50051,6,3358,3313,1,0x500c4,6,3359,3358,223,0x500c5,6,3360,3356,3359,0x50051,6,3362,3313,2,0x500c4,6,3363,3362,124,0x500c5,6,3364,3360,
    3363,0x500c5,6,3365,3364,173,0x50041,7,3366,3275,232,0x3003e,3366,3365,0x50051,6,3368,3324,0,0x50051,6,3370,3324,1,0x500c4,6,3371,3370,223,0x500c5,6,3372,3368,3371,0x50051,6,3374,3324,2,0x500c4,6,3375,3374,124,0x500c5,6,3376,3372,3375,0x500c5,6,3377,
    3376,173,0x50041,7,3378,3275,245,0x3003e,3378,3377,0x50051,6,3380,3333,0,0x50051,6,3382,3333,1,0x500c4,6,3383,3382,223,0x500c5,6,3384,3380,3383,0x50051,6,3386,3333,2,0x500c4,6,3387,3386,124,0x500c5,6,3388,3384,3387,0x500c5,6,3390,3388,173,0x50041,7,
    3391,3275,258,0x3003e,3391,3390,0x200f9,3392,0x200f8,3392,0x700f5,6,7352,66,2640,3408,3396,0x500b0,12,3395,7352,279,0x400f6,3409,3396,0,0x400fa,3395,3396,3409,0x200f8,3396,0x50084,6,3400,178,7352,0x500c2,6,3401,2647,3400,0x500c7,6,3402,3401,289,
    0x50041,7,3403,3275,3402,0x4003d,6,3404,3403,0x50041,7,3405,283,7352,0x3003e,3405,3404,0x50080,6,3408,7352,232,0x200f9,3392,0x200f8,3409,0x200f9,2651,0x200f8,2651,0x700f5,6,7353,66,3409,2664,2652,0x500b0,12,2657,7353,279,0x400f6,2653,2652,0,0x400fa,
    2657,2652,2653,0x200f8,2652,0x50041,7,2659,283,7353,0x4003d,6,2660,2659,0x500c7,6,2661,2660,2621,0x3003e,2659,2661,0x50080,6,2664,7353,232,0x200f9,2651,0x200f8,2653,0x4003d,6,2668,2562,0x4003d,6,2671,2568,0x500c7,6,3438,2668,330,0x4007c,20,3439,3438,
    0x500c2,6,3450,2668,223,0x500c7,6,3451,3450,330,0x4007c,20,3452,3451,0x500ad,12,3467,3439,3452,0x50041,21,3471,369,218,0x3003e,3471,3439,0x50041,21,3473,369,232,0x3003e,3473,3452,0x300f7,3525,0,0x400fa,3467,3475,3497,0x200f8,3497,0x200f9,3498,
    0x200f8,3498,0x700f5,20,7364,232,3497,3504,3515,0x500b1,12,3501,7364,75,0x400f6,3518,3515,0,0x400fa,3501,3502,3518,0x200f8,3502,0x50080,20,3504,7364,232,0x50082,20,3506,75,7364,0x50084,20,3508,3506,3439,0x50084,20,3511,7364,3452,0x50080,20,3512,3508,
    3511,0x500af,12,3611,3512,218,0x300f7,3627,0,0x400fa,3611,3612,3619,0x200f8,3619,0x50082,20,3623,245,3512,0x50087,20,3626,3623,8250,0x200f9,3627,0x200f8,3612,0x50080,20,3616,3512,245,0x50087,20,3618,3616,75,0x200f9,3627,0x200f8,3627,0x700f5,20,7369,
    3618,3612,3626,3619,0x50041,21,3514,369,3504,0x3003e,3514,7369,0x200f9,3515,0x200f8,3515,0x200f9,3498,0x200f8,3518,0x50041,21,3521,369,428,0x3003e,3521,218,0x50041,21,3524,369,385,0x3003e,3524,434,0x200f9,3525,0x200f8,3475,0x200f9,3476,0x200f8,3476,
    0x700f5,20,7371,232,3475,3482,3493,0x500b1,12,3479,7371,385,0x400f6,3496,3493,0,0x400fa,3479,3480,3496,0x200f8,3480,0x50080,20,3482,7371,232,0x50082,20,3484,385,7371,0x50084,20,3486,3484,3439,0x50084,20,3489,7371,3452,0x50080,20,3490,3486,3489,
    0x500af,12,3589,3490,218,0x300f7,3605,0,0x400fa,3589,3590,3597,0x200f8,3597,0x50082,20,3601,258,3490,0x50087,20,3604,3601,8252,0x200f9,3605,0x200f8,3590,0x50080,20,3594,3490,258,0x50087,20,3596,3594,385,0x200f9,3605,0x200f8,3605,0x700f5,20,7417,3596,
    3590,3604,3597,0x50041,21,3492,369,3482,0x3003e,3492,7417,0x200f9,3493,0x200f8,3493,0x200f9,3476,0x200f8,3496,0x200f9,3525,0x200f8,3525,0x200f9,3526,0x200f8,3526,0x700f5,6,7372,66,3525,3583,3581,0x500b0,12,3529,7372,279,0x400f6,3584,3581,0,0x400fa,
    3529,3530,3584,0x200f8,3530,0x50084,6,3532,289,7372,0x50080,6,3533,279,3532,0x500ae,12,3535,3533,94,0x300f7,3559,0,0x400fa,3535,3536,3541,0x200f8,3541,0x500ac,12,3543,3533,461,0x300f7,3557,0,0x400fa,3543,3544,3553,0x200f8,3553,0x500c2,6,3556,2668,
    3533,0x200f9,3557,0x200f8,3544,0x500c2,6,3547,2668,3533,0x50082,6,3550,279,3532,0x500c4,6,3551,2671,3550,0x500c5,6,3552,3547,3551,0x200f9,3557,0x200f8,3557,0x700f5,6,7387,3552,3544,3556,3553,0x200f9,3559,0x200f8,3536,0x50080,6,3539,3532,8251,0x500c2,
    6,3540,2671,3539,0x200f9,3559,0x200f8,3559,0x700f5,6,7388,3540,3536,7387,3557,0x500c7,6,3562,7388,482,0x50041,21,3563,369,3562,0x4003d,20,3564,3563,0x4007c,6,3565,3564,0x500c7,6,3566,3565,330,0x50041,7,3571,283,7372,0x4003d,6,3572,3571,0x500c4,6,
    3578,3566,2665,0x500c5,6,3579,3572,3578,0x3003e,3571,3579,0x200f9,3581,0x200f8,3581,0x50080,6,3583,7372,232,0x200f9,3526,0x200f8,3584,0x200f9,2641,0x200f8,2641,0x200f9,2599,0x200f8,2598,0x50041,7,2602,85,245,0x4003d,6,2603,2602,0x50041,7,2605,85,258,
    0x4003d,6,2606,2605,0x500c7,6,3134,2603,120,0x500c2,6,3136,2603,124,0x500c2,6,3138,3134,130,0x500c2,6,3140,3134,75,0x500c7,6,3141,3140,134,0x500c7,6,3143,3134,79,0x60050,126,3144,3138,3141,3143,0x500c2,6,3146,3136,130,0x500c2,6,3148,3136,75,0x500c7,
    6,3149,3148,134,0x500c7,6,3151,3136,79,0x60050,126,3152,3146,3149,3151,0x50084,126,3161,3144,8241,0x50080,126,3162,3161,160,0x50086,126,3163,3162,164,0x50084,126,3166,3152,8241,0x50080,126,3167,3166,160,0x50086,126,3168,3167,164,0x50084,126,3173,
    8242,3144,0x50080,126,3175,3173,3152,0x50084,126,3177,3175,8241,0x50080,126,3178,3177,188,0x50086,126,3179,3178,192,0x50084,126,3183,8242,3152,0x50080,126,3184,3144,3183,0x50084,126,3186,3184,8241,0x50080,126,3187,3186,188,0x50086,126,3188,3187,192,
    0x50051,6,3199,3163,0,0x50051,6,3201,3163,1,0x500c4,6,3202,3201,223,0x500c5,6,3203,3199,3202,0x50051,6,3205,3163,2,0x500c4,6,3206,3205,124,0x500c5,6,3207,3203,3206,0x500c5,6,3208,3207,173,0x50041,7,3209,3130,218,0x3003e,3209,3208,0x50051,6,3211,3168,
    0,0x50051,6,3213,3168,1,0x500c4,6,3214,3213,223,0x500c5,6,3215,3211,3214,0x50051,6,3217,3168,2,0x500c4,6,3218,3217,124,0x500c5,6,3219,3215,3218,0x500c5,6,3220,3219,173,0x50041,7,3221,3130,232,0x3003e,3221,3220,0x50051,6,3223,3179,0,0x50051,6,3225,
    3179,1,0x500c4,6,3226,3225,223,0x500c5,6,3227,3223,3226,0x50051,6,3229,3179,2,0x500c4,6,3230,3229,124,0x500c5,6,3231,3227,3230,0x500c5,6,3232,3231,173,0x50041,7,3233,3130,245,0x3003e,3233,3232,0x50051,6,3235,3188,0,0x50051,6,3237,3188,1,0x500c4,6,
    3238,3237,223,0x500c5,6,3239,3235,3238,0x50051,6,3241,3188,2,0x500c4,6,3242,3241,124,0x500c5,6,3243,3239,3242,0x500c5,6,3245,3243,173,0x50041,7,3246,3130,258,0x3003e,3246,3245,0x200f9,3247,0x200f8,3247,0x700f5,6,7422,66,2598,3263,3251,0x500b0,12,
    3250,7422,279,0x400f6,3264,3251,0,0x400fa,3250,3251,3264,0x200f8,3251,0x50084,6,3255,178,7422,0x500c2,6,3256,2606,3255,0x500c7,6,3257,3256,289,0x50041,7,3258,3130,3257,0x4003d,6,3259,3258,0x50041,7,3260,283,7422,0x3003e,3260,3259,0x50080,6,3263,7422,
    232,0x200f9,3247,0x200f8,3264,0x200f9,2610,0x200f8,2610,0x700f5,6,7423,66,3264,2637,2611,0x500b0,12,2616,7423,279,0x400f6,2612,2611,0,0x400fa,2616,2611,2612,0x200f8,2611,0x50041,7,2619,283,7423,0x4003d,6,2620,2619,0x500c7,6,2622,2620,2621,0x500c2,6,
    2624,7423,258,0x50041,7,2625,85,2624,0x4003d,6,2626,2625,0x500c7,6,2628,7423,482,0x50084,6,2629,82,2628,0x500c2,6,2630,2626,2629,0x500c7,6,2631,2630,633,0x50084,6,2632,2631,2427,0x500c4,6,2633,2632,1337,0x500c5,6,2634,2622,2633,0x3003e,2619,2634,
    0x50080,6,2637,7423,232,0x200f9,2610,0x200f8,2612,0x200f9,2599,0x200f8,2599,0x200f9,2586,0x200f8,2585,0x4003d,6,2590,2562,0x4003d,6,2593,2568,0x500c7,6,2989,2590,120,0x500c2,6,2991,2590,124,0x500c2,6,2993,2989,130,0x500c2,6,2995,2989,75,0x500c7,6,
    2996,2995,134,0x500c7,6,2998,2989,79,0x60050,126,2999,2993,2996,2998,0x500c2,6,3001,2991,130,0x500c2,6,3003,2991,75,0x500c7,6,3004,3003,134,0x500c7,6,3006,2991,79,0x60050,126,3007,3001,3004,3006,0x500ac,12,3012,2989,2991,0x500a6,12,3013,2600,3012,
    0x50084,126,3016,2999,8241,0x50080,126,3017,3016,160,0x50086,126,3018,3017,164,0x50084,126,3021,3007,8241,0x50080,126,3022,3021,160,0x50086,126,3023,3022,164,0x300f7,3052,0,0x400fa,3013,3025,3044,0x200f8,3044,0x50080,126,3047,2999,3007,0x50084,126,
    3049,3047,8241,0x50080,126,3050,3049,164,0x50086,126,3051,3050,213,0x200f9,3052,0x200f8,3025,0x50084,126,3028,8242,2999,0x50080,126,3030,3028,3007,0x50084,126,3032,3030,8241,0x50080,126,3033,3032,188,0x50086,126,3034,3033,192,0x50084,126,3038,8242,
    3007,0x50080,126,3039,2999,3038,0x50084,126,3041,3039,8241,0x50080,126,3042,3041,188,0x50086,126,3043,3042,192,0x200f9,3052,0x200f8,3052,0x700f5,126,8338,215,3044,3043,3025,0x700f5,126,8337,3051,3044,3034,3025,0x600a9,6,8260,3013,173,66,0x50051,6,
    3054,3018,0,0x50051,6,3056,3018,1,0x500c4,6,3057,3056,223,0x500c5,6,3058,3054,3057,0x50051,6,3060,3018,2,0x500c4,6,3061,3060,124,0x500c5,6,3062,3058,3061,0x500c5,6,3063,3062,173,0x50041,7,3064,2985,218,0x3003e,3064,3063,0x50051,6,3066,3023,0,0x50051,
    6,3068,3023,1,0x500c4,6,3069,3068,223,0x500c5,6,3070,3066,3069,0x50051,6,3072,3023,2,0x500c4,6,3073,3072,124,0x500c5,6,3074,3070,3073,0x500c5,6,3075,3074,173,0x50041,7,3076,2985,232,0x3003e,3076,3075,0x50051,6,3078,8337,0,0x50051,6,3080,8337,1,
    0x500c4,6,3081,3080,223,0x500c5,6,3082,3078,3081,0x50051,6,3084,8337,2,0x500c4,6,3085,3084,124,0x500c5,6,3086,3082,3085,0x500c5,6,3087,3086,173,0x50041,7,3088,2985,245,0x3003e,3088,3087,0x50051,6,3090,8338,0,0x50051,6,3092,8338,1,0x500c4,6,3093,3092,
    223,0x500c5,6,3094,3090,3093,0x50051,6,3096,8338,2,0x500c4,6,3097,3096,124,0x500c5,6,3098,3094,3097,0x500c5,6,3100,3098,8260,0x50041,7,3101,2985,258,0x3003e,3101,3100,0x200f9,3102,0x200f8,3102,0x700f5,6,7427,66,3052,3118,3106,0x500b0,12,3105,7427,
    279,0x400f6,3119,3106,0,0x400fa,3105,3106,3119,0x200f8,3106,0x50084,6,3110,178,7427,0x500c2,6,3111,2593,3110,0x500c7,6,3112,3111,289,0x50041,7,3113,2985,3112,0x4003d,6,3114,3113,0x50041,7,3115,283,7427,0x3003e,3115,3114,0x50080,6,3118,7427,232,
    0x200f9,3102,0x200f8,3119,0x200f9,2586,0x200f8,2586,0x300f7,2735,0,0x400fa,2733,2734,2735,0x200f8,2734,0x50041,7,2736,1921,258,0x3003e,2736,66,0x50041,7,2737,1921,245,0x3003e,2737,66,0x50041,7,2738,1921,232,0x3003e,2738,66,0x50041,7,2739,1921,218,
    0x3003e,2739,66,0x300f7,6561,0,0x300fb,66,6106,0x200f8,6106,0x200f9,6107,0x200f8,6107,0x700f5,1947,8339,1951,6106,6141,6111,0x700f5,1947,7604,1954,6106,6146,6111,0x700f5,1947,7603,1954,6106,6151,6111,0x700f5,6,7602,66,6106,6154,6111,0x500b0,12,6110,
    7602,279,0x400f6,6155,6111,0,0x400fa,6110,6111,6155,0x200f8,6111,0x50041,7,6114,283,7602,0x4003d,6,6115,6114,0x500c7,6,6116,6115,330,0x40070,1946,6117,6116,0x4003d,6,6120,6114,0x500c2,6,6121,6120,223,0x500c7,6,6122,6121,330,0x40070,1946,6123,6122,
    0x4003d,6,6126,6114,0x500c2,6,6127,6126,124,0x500c7,6,6128,6127,330,0x40070,1946,6129,6128,0x4003d,6,6132,6114,0x500c2,6,6133,6132,1337,0x40070,1946,6134,6133,0x70050,1947,6135,6117,6123,6129,6134,0x50041,1948,6136,6050,7602,0x3003e,6136,6135,
    0x4003d,1947,6140,6136,0x7000c,1947,6141,1,37,8339,6140,0x4003d,1947,6145,6136,0x7000c,1947,6146,1,40,7604,6145,0x4003d,1947,6149,6136,0x50081,1947,6151,7603,6149,0x50080,6,6154,7602,232,0x200f9,6107,0x200f8,6155,0x50085,1947,6158,7603,8254,0x500b4,
    2015,6161,8339,7604,0x4009b,12,6162,6161,0x300f7,6184,0,0x400fa,6162,6163,6184,0x200f8,6163,0x4006d,665,6165,8339,0x50084,665,6167,6165,8244,0x3003e,2739,2026,0x3003e,2738,2028,0x50051,6,6171,6167,0,0x50051,6,6173,6167,1,0x500c4,6,6174,6173,124,
    0x500c5,6,6175,6171,6174,0x3003e,2737,6175,0x50051,6,6178,6167,2,0x50051,6,6180,6167,3,0x500c4,6,6181,6180,124,0x500c5,6,6182,6178,6181,0x3003e,2736,6182,0x200f9,6561,0x200f8,6184,0x50051,1946,6186,8339,3,0x500b4,12,6187,6186,1950,0x3003e,6053,2053,
    0x200f9,6188,0x200f8,6188,0x700f5,6,7605,66,6184,6217,6192,0x500b0,12,6191,7605,279,0x400f6,6218,6192,0,0x400fa,6191,6192,6218,0x200f8,6192,0x50041,1948,6194,6050,7605,0x4003d,1947,6195,6194,0x50083,1947,6197,6195,6158,0x50093,2050,6200,6197,6197,
    0x4003d,2050,6201,6053,0x50051,1947,6202,6201,0,0x50051,1947,6203,6200,0,0x50081,1947,6204,6202,6203,0x50051,1947,6205,6201,1,0x50051,1947,6206,6200,1,0x50081,1947,6207,6205,6206,0x50051,1947,6208,6201,2,0x50051,1947,6209,6200,2,0x50081,1947,6210,
    6208,6209,0x50051,1947,6211,6201,3,0x50051,1947,6212,6200,3,0x50081,1947,6213,6211,6212,0x70050,2050,6214,6204,6207,6210,6213,0x3003e,6053,6214,0x50080,6,6217,7605,232,0x200f9,6188,0x200f8,6218,0x200f9,6219,0x200f8,6219,0x700f5,6,7607,66,6218,8261,
    6223,0x700f5,6,7606,99,6218,6238,6223,0x500b0,12,6222,7606,82,0x400f6,6239,6223,0,0x400fa,6222,6223,6239,0x200f8,6223,0x60041,2046,6226,6053,7606,7606,0x4003d,1946,6227,6226,0x60041,2046,6230,6053,7607,7607,0x4003d,1946,6231,6230,0x500ba,12,6232,
    6227,6231,0x600a9,6,8261,6232,7606,7607,0x50080,6,6238,7606,232,0x200f9,6219,0x200f8,6239,0x50041,1948,6241,6053,7607,0x4003d,1947,6242,6241,0x200f9,6243,0x200f8,6243,0x700f5,1947,7609,6242,6239,8168,6274,0x700f5,6,7608,66,6239,6276,6274,0x500b0,12,
    6246,7608,549,0x400f6,6277,6274,0,0x400fa,6246,6247,6277,0x200f8,6247,0x4003d,2050,6248,6053,0x50091,1947,6250,6248,7609,0x50051,1946,6252,6250,0,0x6000c,1946,6253,1,4,6252,0x50051,1946,6255,6250,1,0x6000c,1946,6256,1,4,6255,0x7000c,1946,6257,1,40,
    6253,6256,0x50051,1946,6259,6250,2,0x6000c,1946,6260,1,4,6259,0x50051,1946,6262,6250,3,0x6000c,1946,6263,1,4,6262,0x7000c,1946,6264,1,40,6260,6263,0x7000c,1946,6265,1,40,6257,6264,0x500ba,12,6267,6265,1953,0x300f7,6273,0,0x400fa,6267,6268,6273,
    0x200f8,6268,0x70050,1947,6271,6265,6265,6265,6265,0x50088,1947,6272,6250,6271,0x200f9,6273,0x200f8,6273,0x700f5,1947,8168,7609,6247,6272,6268,0x200f9,6274,0x200f8,6274,0x50080,6,6276,7608,232,0x200f9,6243,0x200f8,6277,0x6000c,1947,6279,1,69,7609,
    0x3003e,6063,2157,0x3003e,6064,2157,0x600a9,6,6281,6187,289,178,0x200f9,6282,0x200f8,6282,0x700f5,1946,7648,2155,6277,8215,6484,0x700f5,6,7614,178,6277,8171,6484,0x700f5,6,7613,6281,6277,6486,6484,0x500ae,12,6285,7613,178,0x400f6,6487,6484,0,0x400fa,
    6285,6286,6487,0x200f8,6286,0x200f9,6287,0x200f8,6287,0x700f5,1946,7635,2173,6286,6304,6291,0x700f5,1946,7634,2171,6286,6301,6291,0x700f5,6,7626,66,6286,6307,6291,0x500b0,12,6290,7626,279,0x400f6,6308,6291,0,0x400fa,6290,6291,6308,0x200f8,6291,
    0x50041,1948,6293,6050,7626,0x4003d,1947,6294,6293,0x50083,1947,6296,6294,6158,0x50094,1946,6298,6296,6279,0x7000c,1946,6301,1,37,7634,6298,0x7000c,1946,6304,1,40,7635,6298,0x50080,6,6307,7626,232,0x200f9,6287,0x200f8,6308,0x5008e,1947,6312,6279,
    7634,0x50081,1947,6313,6158,6312,0x5008e,1947,6317,6279,7635,0x50081,1947,6318,6158,6317,0x500c4,6,6320,99,7613,0x50082,6,6321,6320,99,0x40070,1946,6322,6321,0x200f9,6323,0x200f8,6323,0x700f5,1946,7646,7648,6308,8266,6480,0x700f5,1947,7639,6318,6308,
    6479,6480,0x700f5,1947,7638,6313,6308,6469,6480,0x700f5,6,7637,66,6308,6482,6480,0x700f5,6,8172,7614,6308,8267,6480,0x500b0,12,6326,7637,1472,0x400f6,6483,6480,0,0x400fa,6326,6327,6483,0x200f8,6327,0x6000c,1947,6329,1,1,7638,0x8000c,1947,6332,1,43,
    6329,1954,1951,0x6000c,1947,6334,1,1,7639,0x8000c,1947,6337,1,43,6334,1954,1951,0x8004f,2235,6339,6332,6332,0,1,2,0x50094,1946,6340,6339,2239,0x8004f,2235,6342,6337,6337,0,1,2,0x50094,1946,6343,6342,2239,0x500ba,12,6344,6340,6343,0x70050,2015,8262,
    6344,6344,6344,6344,0x600a9,1947,8263,8262,6337,6332,0x600a9,1947,8265,8262,6332,6337,0x50083,1947,6352,8265,8263,0x50094,1946,6355,6352,6352,0x7000c,1946,6356,1,40,6355,2259,0x200f9,6357,0x200f8,6357,0x700f5,1947,7663,1954,6327,6431,6432,0x700f5,
    1947,7661,1954,6327,6424,6432,0x700f5,1946,7659,1953,6327,6411,6432,0x700f5,1946,7657,1953,6327,6416,6432,0x700f5,1946,7655,1953,6327,6405,6432,0x700f5,1946,7643,1953,6327,6395,6432,0x700f5,6,7642,66,6327,6434,6432,0x500b0,12,6360,7642,279,0x400f6,
    6435,6432,0,0x400fa,6360,6361,6435,0x200f8,6361,0x50041,1948,6363,6050,7642,0x4003d,1947,6364,6363,0x50083,1947,6366,6364,8263,0x50094,1946,6368,6366,6352,0x50088,1946,6370,6368,6356,0x50085,1946,6372,6370,6322,0x6000c,1946,6373,1,1,6372,0x8000c,
    1946,6375,1,43,6373,1953,6322,0x4006d,6,6376,6375,0x500aa,12,6569,7613,178,0x300f7,6613,0,0x400fa,6569,6570,6576,0x200f8,6576,0x500aa,12,6578,7613,289,0x300f7,6611,0,0x400fa,6578,6579,6589,0x200f8,6589,0x500b0,12,6591,6376,82,0x300f7,6603,0,0x400fa,
    6591,6592,6593,0x200f8,6593,0x500b0,12,6595,6376,366,0x300f7,6601,0,0x400fa,6595,6596,6597,0x200f8,6597,0x500b0,12,6599,6376,549,0x600a9,6,6600,6599,551,552,0x200f9,6601,0x200f8,6596,0x200f9,6601,0x200f8,6601,0x700f5,6,7675,546,6596,6600,6597,
    0x200f9,6603,0x200f8,6592,0x200f9,6603,0x200f8,6603,0x700f5,6,7676,539,6592,7675,6601,0x500c7,6,6606,6376,289,0x50084,6,6607,366,6606,0x500c2,6,6608,7676,6607,0x500c7,6,6609,6608,330,0x4007c,20,6610,6609,0x200f9,6611,0x200f8,6579,0x500b0,12,6581,
    6376,82,0x600a9,6,6582,6581,524,525,0x500c7,6,6584,6376,289,0x50084,6,6585,366,6584,0x500c2,6,6586,6582,6585,0x500c7,6,6587,6586,330,0x4007c,20,6588,6587,0x200f9,6611,0x200f8,6611,0x700f5,20,7679,6588,6579,6610,6603,0x200f9,6613,0x200f8,6570,0x50084,
    6,6572,366,6376,0x500c2,6,6573,510,6572,0x500c7,6,6574,6573,330,0x4007c,20,6575,6574,0x200f9,6613,0x200f8,6613,0x700f5,20,7680,6575,6570,7679,6611,0x4006f,1946,6380,7680,0x50085,1946,6381,6380,8255,0x5008e,1947,6385,6352,6381,0x50081,1947,6386,8263,
    6385,0x4003d,1947,6389,6363,0x50083,1947,6390,6386,6389,0x50094,1946,6393,6390,6390,0x50081,1946,6395,7643,6393,0x50041,7,6398,6092,7642,0x3003e,6398,6376,0x50083,1946,6400,2238,6381,0x50085,1946,6403,6400,6400,0x50081,1946,6405,7655,6403,0x50085,
    1946,6409,6381,6400,0x50081,1946,6411,7659,6409,0x50085,1946,6414,6381,6381,0x50081,1946,6416,7657,6414,0x4003d,1947,6419,6363,0x5008e,1947,6422,6419,6400,0x50081,1947,6424,7661,6422,0x4003d,1947,6427,6363,0x5008e,1947,6429,6427,6381,0x50081,1947,
    6431,7663,6429,0x200f9,6432,0x200f8,6432,0x50080,6,6434,7642,232,0x200f9,6357,0x200f8,6435,0x500b8,12,6438,7643,7646,0x300f7,6447,0,0x400fa,6438,6439,6447,0x200f8,6439,0x4003d,281,6441,6092,0x3003e,6093,6441,0x4006d,665,6443,8263,0x3003e,6063,6443,
    0x4006d,665,6445,8265,0x3003e,6064,6445,0x200f9,6447,0x200f8,6447,0x600a9,1946,8266,6438,7643,7646,0x600a9,6,8267,6438,7613,8172,0x50085,1946,6450,7655,7657,0x50085,1946,6453,7659,7659,0x50083,1946,6454,6450,6453,0x6000c,1946,6456,1,4,6454,0x500b8,
    12,6457,6456,2377,0x300f7,6459,0,0x400fa,6457,6458,6459,0x200f8,6458,0x200f9,6483,0x200f8,6459,0x5008e,1947,6462,7661,7657,0x5008e,1947,6465,7663,7659,0x50083,1947,6466,6462,6465,0x70050,1947,6468,6454,6454,6454,6454,0x50088,1947,6469,6466,6468,
    0x5008e,1947,6472,7663,7655,0x5008e,1947,6475,7661,7659,0x50083,1947,6476,6472,6475,0x50088,1947,6479,6476,6468,0x200f9,6480,0x200f8,6480,0x50080,6,6482,7637,232,0x200f9,6323,0x200f8,6483,0x700f5,1946,8215,7646,6323,8266,6458,0x700f5,6,8171,8172,
    6323,8267,6458,0x200f9,6484,0x200f8,6484,0x50082,6,6486,7613,232,0x200f9,6282,0x200f8,6487,0x500aa,12,6489,7614,289,0x600a9,6,6490,6489,2408,2409,0x600a9,6,6492,6187,366,549,0x500c4,6,6493,6492,2413,0x500c5,6,6494,6490,6493,0x3003e,2739,6494,0x200f9,
    6496,0x200f8,6496,0x700f5,6,7616,66,6487,6519,6517,0x600a9,6,6500,6187,289,82,0x500b0,12,6501,7616,6500,0x400f6,6520,6517,0,0x400fa,6501,6502,6520,0x200f8,6502,0x50084,6,6504,279,7616,0x50080,6,6505,2427,6504,0x50041,7,6507,6063,7616,0x4003d,6,6508,
    6507,0x500c2,6,6619,6505,75,0x500c7,6,6621,6505,79,0x500c4,6,6625,6508,6621,0x50041,7,6626,1921,6619,0x4003d,6,6627,6626,0x500c5,6,6628,6627,6625,0x3003e,6626,6628,0x50080,6,6632,6621,366,0x500ac,12,6633,6632,94,0x300f7,6645,0,0x400fa,6633,6634,6645,
    0x200f8,6634,0x50080,6,6636,6619,99,0x50082,6,6639,94,6621,0x500c2,6,6640,6508,6639,0x50041,7,6641,1921,6636,0x4003d,6,6642,6641,0x500c5,6,6643,6642,6640,0x3003e,6641,6643,0x200f9,6645,0x200f8,6645,0x50080,6,6512,2438,6504,0x50041,7,6514,6064,7616,
    0x4003d,6,6515,6514,0x500c2,6,6650,6512,75,0x500c7,6,6652,6512,79,0x500c4,6,6656,6515,6652,0x50041,7,6657,1921,6650,0x4003d,6,6658,6657,0x500c5,6,6659,6658,6656,0x3003e,6657,6659,0x50080,6,6663,6652,366,0x500ac,12,6664,6663,94,0x300f7,6676,0,0x400fa,
    6664,6665,6676,0x200f8,6665,0x50080,6,6667,6650,99,0x50082,6,6670,94,6652,0x500c2,6,6671,6515,6670,0x50041,7,6672,1921,6667,0x4003d,6,6673,6672,0x500c5,6,6674,6673,6671,0x3003e,6672,6674,0x200f9,6676,0x200f8,6676,0x200f9,6517,0x200f8,6517,0x50080,6,
    6519,7616,232,0x200f9,6496,0x200f8,6520,0x200f9,6521,0x200f8,6521,0x700f5,6,7618,66,6520,6559,6557,0x500b0,12,6524,7618,279,0x400f6,6560,6557,0,0x400fa,6524,6525,6560,0x200f8,6525,0x200f9,6526,0x200f8,6526,0x700f5,6,7619,66,6525,6555,6531,0x500b0,12,
    6530,7619,7614,0x400f6,6556,6531,0,0x400fa,6530,6531,6556,0x200f8,6531,0x50084,6,6534,7618,7614,0x50082,6,6535,2469,6534,0x50082,6,6537,6535,7619,0x500c2,6,6539,6537,75,0x50041,7,6541,6093,7618,0x4003d,6,6542,6541,0x500c2,6,6544,6542,7619,0x500c7,6,
    6545,6544,99,0x500c7,6,6547,6537,79,0x500c4,6,6548,6545,6547,0x50041,7,6549,1921,6539,0x4003d,6,6550,6549,0x500c5,6,6551,6550,6548,0x3003e,6549,6551,0x50080,6,6555,7619,232,0x200f9,6526,0x200f8,6556,0x200f9,6557,0x200f8,6557,0x50080,6,6559,7618,232,
    0x200f9,6521,0x200f8,6560,0x200f9,6561,0x200f8,6561,0x50041,2504,2744,2503,428,0x4003d,6,2745,2744,0x50084,6,2746,2540,2745,0x50086,6,2747,2746,82,0x50084,6,2750,2500,82,0x50080,6,2751,2747,2750,0x200f9,2753,0x200f8,2753,0x700f5,6,7723,66,6561,2769,
    2754,0x500b0,12,2759,7723,82,0x400f6,2755,2754,0,0x400fa,2759,2754,2755,0x200f8,2754,0x50080,6,2763,2751,7723,0x50041,7,2765,1921,7723,0x4003d,6,2766,2765,0x60041,2559,2767,2532,218,2763,0x5003e,2767,2766,2,4,0x50080,6,2769,7723,232,0x200f9,2753,
    0x200f8,2755,0x200f9,2953,0x200f8,2735,0x50041,2504,2774,2503,385,0x4003d,6,2775,2774,0x50084,6,2776,2535,2775,0x50084,6,2779,2540,82,0x50041,2504,2780,2503,428,0x4003d,6,2781,2780,0x50084,6,2782,2779,2781,0x50080,6,2783,2776,2782,0x50086,6,2784,
    2783,82,0x50086,6,2788,2781,82,0x200f9,2790,0x200f8,2790,0x700f5,6,7428,66,2735,2951,2793,0x500b0,12,2796,7428,82,0x400f6,2792,2793,0,0x400fa,2796,2791,2792,0x200f8,2791,0x50084,6,2801,7428,2788,0x50080,6,2802,2784,2801,0x50084,6,2805,7428,82,
    0x300f7,2810,0,0x400fa,2808,2809,2838,0x200f8,2838,0x300f7,2843,0,0x400fa,2841,2842,2878,0x200f8,2878,0x300f7,2883,0,0x400fa,2881,2882,2925,0x200f8,2925,0x200f9,2927,0x200f8,2927,0x700f5,6,7431,66,2925,2949,2928,0x500b0,12,2933,7431,82,0x400f6,2929,
    2928,0,0x400fa,2933,2928,2929,0x200f8,2928,0x50084,6,2938,2500,82,0x50080,6,2939,2802,2938,0x50080,6,2941,2939,7431,0x50080,6,2944,2805,7431,0x50041,7,2945,283,2944,0x4003d,6,2946,2945,0x60041,2559,2947,2532,218,2941,0x5003e,2947,2946,2,4,0x50080,6,
    2949,7431,232,0x200f9,2927,0x200f8,2929,0x200f9,2883,0x200f8,2882,0x200f9,2885,0x200f8,2885,0x700f5,6,7593,66,2882,2924,2886,0x500b0,12,2891,7593,82,0x400f6,2887,2886,0,0x400fa,2891,2886,2887,0x200f8,2886,0x50084,6,2896,2500,366,0x50080,6,2897,2802,
    2896,0x50084,6,2899,7593,178,0x50080,6,2900,2897,2899,0x50080,6,2903,2805,7593,0x60041,7,2904,1489,2903,66,0x4003d,6,2905,2904,0x60041,2559,2906,2532,218,2900,0x5003e,2906,2905,2,4,0x50080,6,2916,2900,99,0x60041,7,2920,1489,2903,99,0x4003d,6,2921,
    2920,0x60041,2559,2922,2532,218,2916,0x5003e,2922,2921,2,4,0x50080,6,2924,7593,232,0x200f9,2885,0x200f8,2887,0x200f9,2883,0x200f8,2883,0x200f9,2843,0x200f8,2842,0x50084,6,2848,2500,178,0x50080,6,2849,2802,2848,0x50041,7,2851,283,2805,0x4003d,6,2852,
    2851,0x50080,6,2854,2805,99,0x50041,7,2855,283,2854,0x4003d,6,2856,2855,0x500c4,6,2857,2856,124,0x500c5,6,2858,2852,2857,0x60041,2559,2859,2532,218,2849,0x5003e,2859,2858,2,4,0x50080,6,2866,2849,99,0x50080,6,2868,2805,178,0x50041,7,2869,283,2868,
    0x4003d,6,2870,2869,0x50080,6,2872,2805,289,0x50041,7,2873,283,2872,0x4003d,6,2874,2873,0x500c4,6,2875,2874,124,0x500c5,6,2876,2870,2875,0x60041,2559,2877,2532,218,2866,0x5003e,2877,2876,2,4,0x200f9,2843,0x200f8,2843,0x200f9,2810,0x200f8,2809,
    0x50080,6,2815,2802,2500,0x50041,7,2817,283,2805,0x4003d,6,2818,2817,0x50080,6,2820,2805,99,0x50041,7,2821,283,2820,0x4003d,6,2822,2821,0x500c4,6,2823,2822,223,0x500c5,6,2824,2818,2823,0x50080,6,2826,2805,178,0x50041,7,2827,283,2826,0x4003d,6,2828,
    2827,0x500c4,6,2829,2828,124,0x500c5,6,2830,2824,2829,0x50080,6,2832,2805,289,0x50041,7,2833,283,2832,0x4003d,6,2834,2833,0x500c4,6,2835,2834,1337,0x500c5,6,2836,2830,2835,0x60041,2559,2837,2532,218,2815,0x5003e,2837,2836,2,4,0x200f9,2810,0x200f8,
    2810,0x200f9,2793,0x200f8,2793,0x50080,6,2951,7428,232,0x200f9,2790,0x200f8,2792,0x200f9,2953,0x200f8,2953,65789,65592,
};

// ======== lớp Vulkan ========
#define SB(T, s, ...) (T){ .sType = VK_STRUCTURE_TYPE_##s, __VA_ARGS__ }
#define XF VK_PIPELINE_STAGE_2_ALL_TRANSFER_BIT
#define CS VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT
enum { NKIND = 10, LANES = 4, PLAIN_N = 16 << 20, RAW_N = 4 << 20 }; // vùng tạm: phần đã mở, rồi phần khối gốc (cho UINT -> BC)
typedef struct Soft { struct Soft *next; VkImage h; VkFormat bc, vk; u32 w, he, de, mips, layers, bb, tb; bool d3, astc; _Atomic bool used, raw_ok; VkBuffer raw; GpuMem rm; u64 at[16], one; i64 held; u8 kind; } Soft;
static Soft *soft[1024]; static pthread_rwlock_t soft_mu = PTHREAD_RWLOCK_INITIALIZER;
static struct { VkBuffer h; GpuMem m; u64 va; } scr[LANES]; static __thread int lane_now;
static pthread_mutex_t make_mu = PTHREAD_MUTEX_INITIALIZER; static VkPipelineLayout lay; static VkPipeline pipe_of[NKIND * 2]; static VkShaderModule mod;
static PFN_vkCreateImage r_image; static PFN_vkDestroyImage r_unimage; static PFN_vkCreateImageView r_view; static PFN_vkCmdCopyBufferToImage2 r_put; static PFN_vkCmdCopyImageToBuffer2 r_get; static PFN_vkCmdCopyImage2 r_copy;
static PFN_vkGetPhysicalDeviceFormatProperties2 r_fmt; static PFN_vkGetPhysicalDeviceImageFormatProperties2 r_imgfmt; static PFN_vkDestroyDevice r_undev; static Dev *dv;
static _Atomic i64 st_kind[10][3]; // theo loại: số ảnh, byte đang giữ, byte của bản nén gốc
static _Atomic u64 st_img, st_bytes, st_raw, st_ops, st_blocks, st_miss; static _Atomic bool raw_all;
static u32 slot(VkImage h) { u64 v = (u64)h; return (u32)((v ^ v >> 13 ^ v >> 27) >> 4) & 1023; }
static Soft *find(VkImage h) { pthread_rwlock_rdlock(&soft_mu); Soft *s = soft[slot(h)]; while (s && s->h != h) s = s->next; pthread_rwlock_unlock(&soft_mu); return s; }
static u32 mipn(u32 v, u32 m) { v >>= m; return v ? v : 1; }
static u32 blk(u32 v) { return (v + 3) / 4; }
void bc_lane(int lane) { lane_now = lane & (LANES - 1); }
void bc_ram_report(FILE *f); void bc_ram_report(FILE *f) {
    static const char *const name[10] = { "BC1", "BC2", "BC3", "BC4", "BC4 có dấu", "BC5", "BC5 có dấu", "BC6H", "BC6H có dấu", "BC7" };
    if (!st_img) return;
    fprintf(f, "  ảnh BC:"); for (int k = 0; k < 10; k++) if (st_kind[k][0]) fprintf(f, " %s %lld ảnh %.0f MB (gốc %.0f);", name[k], (long long)st_kind[k][0], (double)st_kind[k][1] / 1048576.0, (double)st_kind[k][2] / 1048576.0);
    fputc('\n', f);
}
static void kind_note(const Soft *s, i64 sign) { const int k = s->kind; atomic_fetch_add(&st_kind[k][0], sign); atomic_fetch_add(&st_kind[k][1], sign * s->held); atomic_fetch_add(&st_kind[k][2], sign * (i64)(s->one * s->layers)); }
void bc_stats(u64 o[6]) { o[0] = st_img; o[1] = st_bytes; o[2] = st_raw; o[3] = st_ops; o[4] = st_blocks; o[5] = st_miss; }

static bool buf_new(u64 n, VkBufferUsageFlags use, VkBuffer *h, GpuMem *m) {
    Dev *d = dv; VkBufferCreateInfo i = SB(VkBufferCreateInfo, BUFFER_CREATE_INFO, .size = n, .usage = use); *h = VK_NULL_HANDLE; if (d->vkCreateBuffer(d->h, &i, NULL, h)) return false;
    VkBufferMemoryRequirementsInfo2 q = SB(VkBufferMemoryRequirementsInfo2, BUFFER_MEMORY_REQUIREMENTS_INFO_2, .buffer = *h); VkMemoryRequirements2 r = SB(VkMemoryRequirements2, MEMORY_REQUIREMENTS_2); d->vkGetBufferMemoryRequirements2(d->h, &q, &r);
    if (gpu_alloc(d, &r.memoryRequirements, MEM_GPU, true, false, VK_NULL_HANDLE, *h, m)) { VkBindBufferMemoryInfo b = SB(VkBindBufferMemoryInfo, BIND_BUFFER_MEMORY_INFO, .buffer = *h, .memory = m->mem, .memoryOffset = m->off); if (!d->vkBindBufferMemory2(d->h, 1, &b)) return true; gpu_free(d, m); }
    d->vkDestroyBuffer(d->h, *h, NULL); *h = VK_NULL_HANDLE; return false;
}
static u64 addr(VkBuffer h) { VkBufferDeviceAddressInfo a = SB(VkBufferDeviceAddressInfo, BUFFER_DEVICE_ADDRESS_INFO, .buffer = h); return dv->vkGetBufferDeviceAddress(dv->h, &a); }
static bool scratch(int l) {
    pthread_mutex_lock(&make_mu); bool ok = scr[l].h != VK_NULL_HANDLE; if (!ok && (ok = buf_new(PLAIN_N + RAW_N, VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT | VK_BUFFER_USAGE_STORAGE_BUFFER_BIT | VK_BUFFER_USAGE_SHADER_DEVICE_ADDRESS_BIT, &scr[l].h, &scr[l].m))) scr[l].va = addr(scr[l].h);
    pthread_mutex_unlock(&make_mu); return ok;
}
typedef struct { u64 src, dst; u32 bw, bh, row, slice, drow, dslice; } Push;
static VkPipeline pipe_get(int kind) {
    pthread_mutex_lock(&make_mu); VkPipeline p = pipe_of[kind]; Dev *d = dv;
    if (!p) {
        if (!lay) { VkPushConstantRange r = { VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(Push) }; VkPipelineLayoutCreateInfo i = SB(VkPipelineLayoutCreateInfo, PIPELINE_LAYOUT_CREATE_INFO, .pushConstantRangeCount = 1, .pPushConstantRanges = &r); d->vkCreatePipelineLayout(d->h, &i, NULL, &lay); }
        if (!mod) { VkShaderModuleCreateInfo i = SB(VkShaderModuleCreateInfo, SHADER_MODULE_CREATE_INFO, .codeSize = sizeof bc_code, .pCode = bc_code); d->vkCreateShaderModule(d->h, &i, NULL, &mod); }
        u32 v[2] = { (u32)(kind % NKIND), kind >= NKIND }; VkSpecializationMapEntry e[2] = { { 0, 0, 4 }, { 1, 4, 4 } }; VkSpecializationInfo si = { 2, e, 8, v };
        VkComputePipelineCreateInfo c = SB(VkComputePipelineCreateInfo, COMPUTE_PIPELINE_CREATE_INFO, .stage = SB(VkPipelineShaderStageCreateInfo, PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_COMPUTE_BIT, .module = mod, .pName = "main", .pSpecializationInfo = &si), .layout = lay);
        if (lay && mod && !d->vkCreateComputePipelines(d->h, d->cache, 1, &c, NULL, &p)) pipe_of[kind] = p; else { p = VK_NULL_HANDLE; fprintf(stderr, "[vigil] dựng chương trình mở ảnh BC hỏng\n"); }
    }
    pthread_mutex_unlock(&make_mu); return p;
}
static void bar(VkCommandBuffer cb, u64 ss, u64 sa, u64 ds, u64 da) { VkMemoryBarrier2 m = SB(VkMemoryBarrier2, MEMORY_BARRIER_2, .srcStageMask = ss, .srcAccessMask = sa, .dstStageMask = ds, .dstAccessMask = da); VkDependencyInfo d = SB(VkDependencyInfo, DEPENDENCY_INFO, .memoryBarrierCount = 1, .pMemoryBarriers = &m); dv->vkCmdPipelineBarrier2(cb, &d); }
static void bar_in(VkCommandBuffer cb) { bar(cb, XF | CS, VK_ACCESS_2_TRANSFER_WRITE_BIT | VK_ACCESS_2_SHADER_WRITE_BIT, XF | CS, VK_ACCESS_2_TRANSFER_READ_BIT | VK_ACCESS_2_TRANSFER_WRITE_BIT | VK_ACCESS_2_SHADER_READ_BIT | VK_ACCESS_2_SHADER_WRITE_BIT); }

// Đang mở dở cho một ảnh: gom nhiều vùng vào cùng một rào cho tới khi vùng tạm đầy
typedef struct { VkCommandBuffer cb; Soft *s; VkImageLayout lay; VkPipeline p; int l; u64 used; VkBufferImageCopy2 r[32]; u32 n; } Put;
static bool put_open(Put *q, VkCommandBuffer cb, Soft *s, VkImageLayout lay_now) { memset(q, 0, sizeof *q); q->cb = cb; q->s = s; q->lay = lay_now; q->l = lane_now; q->p = pipe_get(kind_of(s->bc) + (s->astc ? NKIND : 0)); s->used = true; atomic_fetch_add(&st_ops, 1); return q->p && scratch(q->l); }
static void put_flush(Put *q) {
    if (!q->n) return;
    bar(q->cb, CS, VK_ACCESS_2_SHADER_WRITE_BIT, VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_READ_BIT);
    VkCopyBufferToImageInfo2 i = SB(VkCopyBufferToImageInfo2, COPY_BUFFER_TO_IMAGE_INFO_2, .srcBuffer = scr[q->l].h, .dstImage = q->s->h, .dstImageLayout = q->lay, .regionCount = q->n, .pRegions = q->r); r_put(q->cb, &i); q->n = 0; q->used = 0;
}
static void put_blocks(Put *q, u64 va, u32 row, u32 slice, VkImageSubresourceLayers sub, VkOffset3D o, VkExtent3D e) { // va: khối đầu; row, slice: byte
    Dev *d = dv; const u32 tb = q->s->tb, bw = blk(e.width), bh = blk(e.height), drow = q->s->astc ? bw * 16 : bw * 4 * tb, line = q->s->astc ? drow : drow * 4; if (!bw || !bh || !e.depth || line > PLAIN_N) return; // line: byte của một hàng khối
    for (u32 z = 0; z < e.depth; z++) for (u32 y = 0; y < bh;) {
        u32 room = (u32)((PLAIN_N - q->used) / line), n = MIN(room, bh - y); if (!n || q->n == 32) { put_flush(q); continue; }
        if (!q->n) bar_in(q->cb);
        Push p = { va + (u64)z * slice + (u64)y * row, scr[q->l].va + q->used, bw, n, row, slice, drow, 0 };
        d->vkCmdBindPipeline(q->cb, VK_PIPELINE_BIND_POINT_COMPUTE, q->p); d->vkCmdPushConstants(q->cb, lay, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof p, &p); d->vkCmdDispatch(q->cb, (bw + 7) / 8, (n + 7) / 8, 1);
        VkBufferImageCopy2 *r = &q->r[q->n++]; *r = SB(VkBufferImageCopy2, BUFFER_IMAGE_COPY_2, .bufferOffset = q->used, .bufferRowLength = bw * 4, .bufferImageHeight = n * 4, .imageSubresource = sub, .imageOffset = { o.x, o.y + (i32)(y * 4), o.z + (i32)z }, .imageExtent = { e.width, MIN(n * 4, e.height - y * 4), 1 });
        q->used += (u64)n * line; y += n; atomic_fetch_add(&st_blocks, (u64)n * bw);
    }
}
// ---- byte gốc ----
static u64 raw_at(const Soft *s, u32 m, u32 l, VkOffset3D o, u32 *row, u32 *slice) { *row = blk(mipn(s->w, m)) * s->bb; *slice = *row * blk(mipn(s->he, m)); return s->at[m] + (u64)l * s->one + (u64)(u32)o.z * *slice + (u64)((u32)o.y / 4) * *row + (u64)((u32)o.x / 4) * s->bb; }
static bool raw_want(u64 n) { return raw_all || atomic_load(&st_raw) + n <= 64u << 20; } // trò chơi gần như không bao giờ đọc ngược ảnh BC, nên chỉ giữ trong 64 MB, trừ khi đã thấy nó đọc
static void rows_copy(VkCommandBuffer cb, VkBuffer s, u64 so, u32 srow, u32 sslice, VkBuffer d, u64 dof, u32 drow, u32 dslice, u32 n, u32 rows, u32 depth) {
    if (srow == drow && n == srow) { n *= rows; rows = 1; srow = sslice; drow = dslice; if (sslice == dslice && n == sslice) { n *= depth; depth = 1; } }
    VkBufferCopy2 r[64]; u32 k = 0; for (u32 z = 0; z < depth; z++) for (u32 y = 0; y < rows; y++) {
        r[k++] = SB(VkBufferCopy2, BUFFER_COPY_2, .srcOffset = so + (u64)z * sslice + (u64)y * srow, .dstOffset = dof + (u64)z * dslice + (u64)y * drow, .size = n);
        if (k == 64 || (z + 1 == depth && y + 1 == rows)) { VkCopyBufferInfo2 i = SB(VkCopyBufferInfo2, COPY_BUFFER_INFO_2, .srcBuffer = s, .dstBuffer = d, .regionCount = k, .pRegions = r); dv->vkCmdCopyBuffer2(cb, &i); k = 0; }
    }
}
static bool raw_miss(Soft *s) { // bản gốc không còn
    atomic_fetch_add(&st_miss, 1); s->raw_ok = false; if (!atomic_exchange(&raw_all, true)) fprintf(stderr, "[vigil] chương trình đọc ngược ảnh BC mà bản gốc không giữ: lần chép này bỏ qua, từ giờ giữ bản gốc cho mọi ảnh mới\n"); return false;
}
// ---- hàm thay thế ----
static VKAPI_ATTR void VKAPI_CALL w_put(VkCommandBuffer cb, const VkCopyBufferToImageInfo2 *i) {
    Soft *s = find(i->dstImage); if (!s) { r_put(cb, i); return; } Put q; if (!put_open(&q, cb, s, i->dstImageLayout)) return; u64 va = addr(i->srcBuffer);
    for (u32 k = 0; k < i->regionCount; k++) {
        const VkBufferImageCopy2 *r = &i->pRegions[k]; u32 row = blk(r->bufferRowLength ? r->bufferRowLength : r->imageExtent.width) * s->bb, slice = row * blk(r->bufferImageHeight ? r->bufferImageHeight : r->imageExtent.height); u32 nl = s->d3 ? 1 : r->imageSubresource.layerCount; if (nl == VK_REMAINING_ARRAY_LAYERS) nl = s->layers - r->imageSubresource.baseArrayLayer;
        for (u32 l = 0; l < nl; l++) {
            VkImageSubresourceLayers sub = r->imageSubresource; sub.baseArrayLayer += l; sub.layerCount = 1; u64 off = r->bufferOffset + (u64)l * slice; put_blocks(&q, va + off, row, slice, sub, r->imageOffset, r->imageExtent);
            if (s->raw) { u32 rr, rs; u64 at = raw_at(s, sub.mipLevel, sub.baseArrayLayer, r->imageOffset, &rr, &rs); put_flush(&q); bar_in(cb); rows_copy(cb, i->srcBuffer, off, row, slice, s->raw, at, rr, rs, blk(r->imageExtent.width) * s->bb, blk(r->imageExtent.height), r->imageExtent.depth); }
        }
    }
    put_flush(&q);
}
static VKAPI_ATTR void VKAPI_CALL w_get(VkCommandBuffer cb, const VkCopyImageToBufferInfo2 *i) {
    Soft *s = find(i->srcImage); if (!s) { r_get(cb, i); return; } if (!s->raw || !s->raw_ok) { raw_miss(s); return; } bar_in(cb);
    for (u32 k = 0; k < i->regionCount; k++) {
        const VkBufferImageCopy2 *r = &i->pRegions[k]; u32 row = blk(r->bufferRowLength ? r->bufferRowLength : r->imageExtent.width) * s->bb, slice = row * blk(r->bufferImageHeight ? r->bufferImageHeight : r->imageExtent.height), rr, rs;
        for (u32 l = 0; l < (s->d3 ? 1 : r->imageSubresource.layerCount); l++) { u64 at = raw_at(s, r->imageSubresource.mipLevel, r->imageSubresource.baseArrayLayer + l, r->imageOffset, &rr, &rs); rows_copy(cb, s->raw, at, rr, rs, i->dstBuffer, r->bufferOffset + (u64)l * slice, row, slice, blk(r->imageExtent.width) * s->bb, blk(r->imageExtent.height), r->imageExtent.depth); }
    }
}
static VKAPI_ATTR void VKAPI_CALL w_copy(VkCommandBuffer cb, const VkCopyImageInfo2 *i) {
    Soft *s = find(i->srcImage), *d = find(i->dstImage); if (!s && !d) { r_copy(cb, i); return; }
    for (u32 k = 0; k < i->regionCount; k++) {
        VkImageCopy2 r = i->pRegions[k]; VkOffset3D so = r.srcOffset, dof = r.dstOffset; VkExtent3D e = r.extent;
        if (s && d) { // cùng cách mở thì chép thẳng điểm đã mở
            u32 dw = mipn(d->w, r.dstSubresource.mipLevel) - (u32)dof.x, dh = mipn(d->he, r.dstSubresource.mipLevel) - (u32)dof.y; r.extent.width = MIN(e.width, dw); r.extent.height = MIN(e.height, dh);
            VkCopyImageInfo2 c = *i; c.regionCount = 1; c.pRegions = &r; if (s->astc == d->astc && (s->vk == d->vk || kind_of(s->bc) == kind_of(d->bc))) r_copy(cb, &c); d->used = true;
        }
        const u32 L = s && s->d3 ? 1 : d && d->d3 ? 1 : r.srcSubresource.layerCount == VK_REMAINING_ARRAY_LAYERS ? 1 : r.srcSubresource.layerCount;
        if (s && d) {
            if (!d->raw) continue;
            if (!s->raw || !s->raw_ok) { d->raw_ok = false; continue; }
            u32 a, b, x, y; bar_in(cb); for (u32 l = 0; l < L; l++) { u64 f = raw_at(s, r.srcSubresource.mipLevel, r.srcSubresource.baseArrayLayer + l, so, &a, &b), t = raw_at(d, r.dstSubresource.mipLevel, r.dstSubresource.baseArrayLayer + l, dof, &x, &y); rows_copy(cb, s->raw, f, a, b, d->raw, t, x, y, blk(e.width) * s->bb, blk(e.height), e.depth); }
        } else if (d) { // UINT -> BC: mỗi điểm nguồn là một khối
            Put q; if (!put_open(&q, cb, d, i->dstImageLayout)) return; const u32 row = e.width * d->bb, most = MAX(1u, RAW_N / row);
            for (u32 l = 0; l < L; l++) for (u32 z = 0; z < e.depth; z++) for (u32 y = 0; y < e.height; y += most) {
                u32 n = MIN(most, e.height - y); put_flush(&q); bar_in(cb); VkImageSubresourceLayers ss = r.srcSubresource, ds = r.dstSubresource; ss.baseArrayLayer += l; ds.baseArrayLayer += l; ss.layerCount = ds.layerCount = 1;
                VkBufferImageCopy2 c = SB(VkBufferImageCopy2, BUFFER_IMAGE_COPY_2, .bufferOffset = PLAIN_N, .imageSubresource = ss, .imageOffset = { so.x, so.y + (i32)y, so.z + (i32)z }, .imageExtent = { e.width, n, 1 }); VkCopyImageToBufferInfo2 g = SB(VkCopyImageToBufferInfo2, COPY_IMAGE_TO_BUFFER_INFO_2, .srcImage = i->srcImage, .srcImageLayout = i->srcImageLayout, .dstBuffer = scr[q.l].h, .regionCount = 1, .pRegions = &c); r_get(cb, &g);
                VkOffset3D o = { dof.x, dof.y + (i32)(y * 4), dof.z + (i32)z }; VkExtent3D x = { MIN(e.width * 4, mipn(d->w, ds.mipLevel) - (u32)o.x), MIN(n * 4, mipn(d->he, ds.mipLevel) - (u32)o.y), 1 }; put_blocks(&q, scr[q.l].va + PLAIN_N, row, row * n, ds, o, x);
                if (d->raw) { u32 a, b; u64 t = raw_at(d, ds.mipLevel, ds.baseArrayLayer, o, &a, &b); put_flush(&q); bar_in(cb); rows_copy(cb, scr[q.l].h, PLAIN_N, row, row * n, d->raw, t, a, b, row, n, 1); }
            }
            put_flush(&q);
        } else { // BC -> UINT: từ bản gốc
            if (!s->raw || !s->raw_ok) { raw_miss(s); continue; } bar_in(cb);
            for (u32 l = 0; l < L; l++) { u32 a, b; u64 f = raw_at(s, r.srcSubresource.mipLevel, r.srcSubresource.baseArrayLayer + l, so, &a, &b); VkImageSubresourceLayers ds = r.dstSubresource; ds.baseArrayLayer += l; ds.layerCount = 1;
                VkBufferImageCopy2 c = SB(VkBufferImageCopy2, BUFFER_IMAGE_COPY_2, .bufferOffset = f, .bufferRowLength = a / s->bb, .bufferImageHeight = b / a, .imageSubresource = ds, .imageOffset = dof, .imageExtent = { blk(e.width), blk(e.height), e.depth }); VkCopyBufferToImageInfo2 p = SB(VkCopyBufferToImageInfo2, COPY_BUFFER_TO_IMAGE_INFO_2, .srcBuffer = s->raw, .dstImage = i->dstImage, .dstImageLayout = i->dstImageLayout, .regionCount = 1, .pRegions = &c); r_put(cb, &p); }
        }
    }
}
static bool astc_ok(const Dev *d, VkFormat f, bool vol) { int k = kind_of(f); return opt_on(OPT_GPU_ASTC) && d->f.textureCompressionASTC_LDR && !vol && (k <= 2 || k == 9); } // BC4 mở ra đã bằng cỡ ASTC; BC5 là pháp tuyến, BC6H cần ASTC HDR: giữ bản mở nén
static VkFormat real_of(VkFormat f, bool astc) { return astc ? is_srgb(f) ? VK_FORMAT_ASTC_4x4_SRGB_BLOCK : VK_FORMAT_ASTC_4x4_UNORM_BLOCK : bc_plain(f); }
bool bc_image_info(const Dev *d, VkImageCreateInfo *i, BcList *b) {
    if (d->bc || !bc_is(i->format)) return false;
    const VkBaseInStructure *n = i->pNext; const bool as = astc_ok(d, i->format, i->imageType == VK_IMAGE_TYPE_3D);
    if (n && n->sType == VK_STRUCTURE_TYPE_IMAGE_FORMAT_LIST_CREATE_INFO) { // danh sách view: đổi theo, bỏ dạng nguyên cùng cỡ khối
        const VkImageFormatListCreateInfo *l = i->pNext; b->l = *l; u32 k = 0; for (u32 j = 0; j < l->viewFormatCount; j++) { if (!bc_is(l->pViewFormats[j])) continue; VkFormat v = real_of(l->pViewFormats[j], as); bool have = false; for (u32 x = 0; x < k; x++) have |= b->f[x] == v; if (!have && k < 16) b->f[k++] = v; }
        b->l.viewFormatCount = k; b->l.pViewFormats = b->f; i->pNext = k ? (const void *)&b->l : l->pNext;
    }
    i->format = real_of(i->format, as); i->usage &= ~(VkImageUsageFlags)(VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT); i->flags &= ~(VkImageCreateFlags)(VK_IMAGE_CREATE_BLOCK_TEXEL_VIEW_COMPATIBLE_BIT | VK_IMAGE_CREATE_EXTENDED_USAGE_BIT); return true;
}
static VKAPI_ATTR VkResult VKAPI_CALL w_image(VkDevice h, const VkImageCreateInfo *in, const VkAllocationCallbacks *a, VkImage *out) {
    VkImageCreateInfo i = *in; BcList b; if (!bc_image_info(dv, &i, &b)) return r_image(h, in, a, out);
    VkResult e = r_image(h, &i, a, out); if (e) return e; Soft *s = calloc(1, sizeof *s); if (!s) { r_unimage(h, *out, a); *out = VK_NULL_HANDLE; return VK_ERROR_OUT_OF_HOST_MEMORY; }
    s->h = *out; s->bc = in->format; s->vk = i.format; s->astc = i.format == VK_FORMAT_ASTC_4x4_UNORM_BLOCK || i.format == VK_FORMAT_ASTC_4x4_SRGB_BLOCK; s->w = in->extent.width; s->he = in->extent.height; s->de = in->extent.depth; s->mips = MIN(in->mipLevels, 16u); s->layers = in->arrayLayers; s->d3 = in->imageType == VK_IMAGE_TYPE_3D; s->bb = bc_bytes(in->format); s->tb = bc_texel(in->format);
    u64 tx = 0; for (u32 m = 0; m < s->mips; m++) { s->at[m] = s->one; s->one += (u64)blk(mipn(s->w, m)) * blk(mipn(s->he, m)) * mipn(s->de, m) * s->bb; tx += (u64)mipn(s->w, m) * mipn(s->he, m) * mipn(s->de, m); }
    u64 n = s->one * s->layers; s->held = (i64)(s->astc ? n * 16 / s->bb : tx * s->layers * s->tb); if (s->astc) opt_count(OPT_GPU_ASTC, tx * s->layers * 4 - (u64)s->held); atomic_fetch_add(&st_img, 1); atomic_fetch_add(&st_bytes, (u64)s->held); s->kind = (u8)kind_of(in->format); kind_note(s, 1);
    if (raw_want(n) && buf_new(n, VK_BUFFER_USAGE_TRANSFER_SRC_BIT | VK_BUFFER_USAGE_TRANSFER_DST_BIT, &s->raw, &s->rm)) { s->raw_ok = true; atomic_fetch_add(&st_raw, n); }
    pthread_rwlock_wrlock(&soft_mu); Soft **p = &soft[slot(s->h)]; s->next = *p; *p = s; pthread_rwlock_unlock(&soft_mu); return VK_SUCCESS;
}
static VKAPI_ATTR void VKAPI_CALL w_unimage(VkDevice h, VkImage img, const VkAllocationCallbacks *a) {
    Soft *s = NULL; pthread_rwlock_wrlock(&soft_mu); for (Soft **p = &soft[slot(img)]; *p; p = &(*p)->next) if ((*p)->h == img) { s = *p; *p = s->next; break; } pthread_rwlock_unlock(&soft_mu);
    if (s) { atomic_fetch_sub(&st_bytes, (u64)s->held); kind_note(s, -1); if (s->raw) { dv->vkDestroyBuffer(h, s->raw, NULL); gpu_free(dv, &s->rm); atomic_fetch_sub(&st_raw, s->one * s->layers); } free(s); } r_unimage(h, img, a);
}
static VKAPI_ATTR VkResult VKAPI_CALL w_view(VkDevice h, const VkImageViewCreateInfo *in, const VkAllocationCallbacks *a, VkImageView *out) {
    Soft *s = find(in->image); if (!s) return r_view(h, in, a, out); VkImageViewCreateInfo i = *in; i.format = bc_is(in->format) ? real_of(in->format, s->astc) : s->vk;
    if (bc_is(in->format) && kind_of(in->format) != kind_of(s->bc) && bc_bytes(in->format) == s->bb) { // ảnh typeless: view mới cho biết là SNORM hay UNORM, UF16 hay SF16. Chưa nạp gì thì theo view
        if (!s->used) s->bc = in->format; else { static _Atomic bool told; if (!atomic_exchange(&told, true)) fprintf(stderr, "[vigil] ảnh BC typeless được nhìn bằng hai cách khác dấu: chỉ cách đầu đúng\n"); }
    }
    if (kind_of(s->bc) != 7 && kind_of(s->bc) != 8 && bc_plain(s->bc) != s->vk && s->tb != 4) i.format = bc_plain(s->bc);
    return r_view(h, &i, a, out);
}
static VKAPI_ATTR void VKAPI_CALL w_fmt(VkPhysicalDevice p, VkFormat f, VkFormatProperties2 *o) {
    if (!bc_is(f)) { r_fmt(p, f, o); return; } r_fmt(p, bc_plain(f), o); // chỉ những việc ảnh BC thật làm được
    const VkFormatFeatureFlags ok = VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT | VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT | VK_FORMAT_FEATURE_BLIT_SRC_BIT | VK_FORMAT_FEATURE_TRANSFER_SRC_BIT | VK_FORMAT_FEATURE_TRANSFER_DST_BIT; o->formatProperties.optimalTilingFeatures &= ok; o->formatProperties.linearTilingFeatures = 0; o->formatProperties.bufferFeatures = 0;
    for (VkBaseOutStructure *n = o->pNext; n; n = n->pNext) if (n->sType == VK_STRUCTURE_TYPE_FORMAT_PROPERTIES_3) { VkFormatProperties3 *q = (VkFormatProperties3 *)n; q->optimalTilingFeatures &= ok; q->linearTilingFeatures = q->bufferFeatures = 0; }
}
static VKAPI_ATTR VkResult VKAPI_CALL w_imgfmt(VkPhysicalDevice p, const VkPhysicalDeviceImageFormatInfo2 *i, VkImageFormatProperties2 *o) {
    if (!bc_is(i->format)) return r_imgfmt(p, i, o);
    if (i->usage & (VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT)) return VK_ERROR_FORMAT_NOT_SUPPORTED;
    VkPhysicalDeviceImageFormatInfo2 q = *i; q.format = bc_plain(i->format); VkResult e = r_imgfmt(p, &q, o); if (!e) o->imageFormatProperties.sampleCounts = VK_SAMPLE_COUNT_1_BIT; return e;
}
static VKAPI_ATTR void VKAPI_CALL w_undev(VkDevice h, const VkAllocationCallbacks *a) {
    Dev *d = dv; for (int k = 0; k < LANES; k++) if (scr[k].h) { d->vkDestroyBuffer(h, scr[k].h, NULL); gpu_free(d, &scr[k].m); } memset(scr, 0, sizeof scr); for (int k = 0; k < NKIND * 2; k++) if (pipe_of[k]) d->vkDestroyPipeline(h, pipe_of[k], NULL); memset(pipe_of, 0, sizeof pipe_of);
    if (mod) d->vkDestroyShaderModule(h, mod, NULL);
    if (lay) d->vkDestroyPipelineLayout(h, lay, NULL);
    mod = VK_NULL_HANDLE; lay = VK_NULL_HANDLE; r_undev(h, a);
}
void bc_install(Dev *d) {
    if (d->bc || d->vkCreateImage == w_image) return;
    if (!d->f12.bufferDeviceAddress) { fprintf(stderr, "[vigil] GPU không có địa chỉ buffer: không mở được ảnh BC\n"); return; }
    opt_unit(OPT_GPU_ASTC, "byte"); dv = d; r_image = d->vkCreateImage; r_unimage = d->vkDestroyImage; r_view = d->vkCreateImageView; r_put = d->vkCmdCopyBufferToImage2; r_get = d->vkCmdCopyImageToBuffer2; r_copy = d->vkCmdCopyImage2; r_fmt = d->vkGetPhysicalDeviceFormatProperties2; r_imgfmt = d->vkGetPhysicalDeviceImageFormatProperties2; r_undev = d->vkDestroyDevice;
    d->vkCreateImage = w_image; d->vkDestroyImage = w_unimage; d->vkCreateImageView = w_view; d->vkCmdCopyBufferToImage2 = w_put; d->vkCmdCopyImageToBuffer2 = w_get; d->vkCmdCopyImage2 = w_copy; d->vkGetPhysicalDeviceFormatProperties2 = w_fmt; d->vkGetPhysicalDeviceImageFormatProperties2 = w_imgfmt; d->vkDestroyDevice = w_undev;
}
