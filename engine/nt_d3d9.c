// d3d9.dll của engine: IDirect3D9(Ex), IDirect3DDevice9(Ex) và mọi tài nguyên. Vẽ qua máy vẽ d3d_gfx.c, shader qua d3d_sm3.c.
// Tài nguyên đếm hai loại lượt giữ: ref là của chương trình, hold là của chính lớp này (đang gắn vào device, đang nằm trong state block).
#include "metric_api.h"
#include "d3d_sm3.h"
#include "gpu_profile.h"
#include "toi_uu.h"
#include "bo_nho.h"
#include <sys/mman.h>
#include <math.h>
#include <pthread.h>
#include <time.h>

#pragma GCC diagnostic ignored "-Wmisleading-indentation" // tệp này viết nhiều lệnh trên một dòng
#define UN __attribute__((unused))
#define INVALIDCALL  0x8876086Cu
#define NOTAVAILABLE 0x8876086Au
#define NOTFOUND     0x88760866u
#define MOREDATA     0x88760867u
#define STILLDRAWING 0x8876021Cu
#define NOVIDMEM     0x8876017Cu
#define FOURCC(a, b, c, d) ((u32)(a) | (u32)(b) << 8 | (u32)(c) << 16 | (u32)(d) << 24)
#define COUNT(a) ((int)(sizeof(a) / sizeof *(a)))
enum { USE_RT = 1, USE_DS = 2, USE_WRITEONLY = 8, USE_DYNAMIC = 0x200, USE_AUTOGEN = 0x400 };
enum { LK_READONLY = 0x10, LK_NOOVER = 0x1000, LK_DISCARD = 0x2000, LK_NOWAIT = 0x4000, LK_NODIRTY = 0x8000 };
enum { POOL_DEFAULT, POOL_MANAGED, POOL_SYSMEM, POOL_SCRATCH };
enum { RT_SURFACE = 1, RT_VOLUME, RT_TEXTURE, RT_VOLTEX, RT_CUBETEX, RT_VB, RT_IB };
typedef struct { i32 l, t, r, b; } Rect; typedef struct { u32 l, t, r, b, f, k; } Box;

// ======== định dạng ========
enum { SW_, SW0, SW1, SR, SG, SB, SA };
enum { CV_NONE, CV_RGB24, CV_BC, CV_YUY2, CV_UYVY, CV_NULL, CV_L6V5U5, CV_X8L8V8U8, CV_AL44, CV_P8, CV_A8P8 };
typedef struct { u32 d3d; VkFormat vk, srgb; u8 bytes, bw; u8 sw[4]; u8 conv; bool depth, rt; } Fmt;
#define F_(n) VK_FORMAT_##n
static const Fmt fmts[] = {
    { 21, F_(B8G8R8A8_UNORM), F_(B8G8R8A8_SRGB), 4, 1, { 0 }, 0, 0, 1 }, { 22, F_(B8G8R8A8_UNORM), F_(B8G8R8A8_SRGB), 4, 1, { 0, 0, 0, SW1 }, 0, 0, 1 },
    { 32, F_(R8G8B8A8_UNORM), F_(R8G8B8A8_SRGB), 4, 1, { 0 }, 0, 0, 1 }, { 33, F_(R8G8B8A8_UNORM), F_(R8G8B8A8_SRGB), 4, 1, { 0, 0, 0, SW1 }, 0, 0, 1 },
    { 20, F_(B8G8R8A8_UNORM), F_(B8G8R8A8_SRGB), 3, 1, { 0, 0, 0, SW1 }, CV_RGB24, 0, 0 },
    { 23, F_(R5G6B5_UNORM_PACK16), 0, 2, 1, { 0 }, 0, 0, 1 }, { 24, F_(A1R5G5B5_UNORM_PACK16), 0, 2, 1, { 0, 0, 0, SW1 }, 0, 0, 1 }, { 25, F_(A1R5G5B5_UNORM_PACK16), 0, 2, 1, { 0 }, 0, 0, 1 },
    { 26, F_(B4G4R4A4_UNORM_PACK16), 0, 2, 1, { SG, SR, SA, SB }, 0, 0, 0 }, { 30, F_(B4G4R4A4_UNORM_PACK16), 0, 2, 1, { SG, SR, SA, SW1 }, 0, 0, 0 },
    { 28, F_(R8_UNORM), 0, 1, 1, { SW0, SW0, SW0, SR }, 0, 0, 0 }, { 31, F_(A2B10G10R10_UNORM_PACK32), 0, 4, 1, { 0 }, 0, 0, 1 }, { 35, F_(A2R10G10B10_UNORM_PACK32), 0, 4, 1, { 0 }, 0, 0, 1 },
    { 34, F_(R16G16_UNORM), 0, 4, 1, { 0, 0, SW1, SW1 }, 0, 0, 1 }, { 36, F_(R16G16B16A16_UNORM), 0, 8, 1, { 0 }, 0, 0, 1 },
    { 50, F_(R8_UNORM), 0, 1, 1, { SR, SR, SR, SW1 }, 0, 0, 1 }, { 51, F_(R8G8_UNORM), 0, 2, 1, { SR, SR, SR, SG }, 0, 0, 0 }, { 52, F_(R8G8_UNORM), 0, 1, 1, { SR, SR, SR, SG }, CV_AL44, 0, 0 },
    { 60, F_(R8G8_SNORM), 0, 2, 1, { 0, 0, SW1, SW1 }, 0, 0, 0 }, { 61, F_(R16G16B16A16_SFLOAT), 0, 2, 1, { 0, 0, 0, SW1 }, CV_L6V5U5, 0, 0 }, { 62, F_(R16G16B16A16_SFLOAT), 0, 4, 1, { 0, 0, 0, SW1 }, CV_X8L8V8U8, 0, 0 },
    { 63, F_(R8G8B8A8_SNORM), 0, 4, 1, { 0 }, 0, 0, 0 }, { 64, F_(R16G16_SNORM), 0, 4, 1, { 0, 0, SW1, SW1 }, 0, 0, 0 }, { 110, F_(R16G16B16A16_SNORM), 0, 8, 1, { 0 }, 0, 0, 0 },
    { 81, F_(R16_UNORM), 0, 2, 1, { SR, SR, SR, SW1 }, 0, 0, 1 },
    { 111, F_(R16_SFLOAT), 0, 2, 1, { 0, SW1, SW1, SW1 }, 0, 0, 1 }, { 112, F_(R16G16_SFLOAT), 0, 4, 1, { 0, 0, SW1, SW1 }, 0, 0, 1 }, { 113, F_(R16G16B16A16_SFLOAT), 0, 8, 1, { 0 }, 0, 0, 1 },
    { 114, F_(R32_SFLOAT), 0, 4, 1, { 0, SW1, SW1, SW1 }, 0, 0, 1 }, { 115, F_(R32G32_SFLOAT), 0, 8, 1, { 0, 0, SW1, SW1 }, 0, 0, 1 }, { 116, F_(R32G32B32A32_SFLOAT), 0, 16, 1, { 0 }, 0, 0, 1 },
    { FOURCC('D','X','T','1'), F_(BC1_RGBA_UNORM_BLOCK), F_(BC1_RGBA_SRGB_BLOCK), 8, 4, { 0 }, 0, 0, 0 }, { FOURCC('D','X','T','2'), F_(BC2_UNORM_BLOCK), F_(BC2_SRGB_BLOCK), 16, 4, { 0 }, 0, 0, 0 }, { FOURCC('D','X','T','3'), F_(BC2_UNORM_BLOCK), F_(BC2_SRGB_BLOCK), 16, 4, { 0 }, 0, 0, 0 },
    { FOURCC('D','X','T','4'), F_(BC3_UNORM_BLOCK), F_(BC3_SRGB_BLOCK), 16, 4, { 0 }, 0, 0, 0 }, { FOURCC('D','X','T','5'), F_(BC3_UNORM_BLOCK), F_(BC3_SRGB_BLOCK), 16, 4, { 0 }, 0, 0, 0 },
    { FOURCC('A','T','I','1'), F_(BC4_UNORM_BLOCK), 0, 8, 4, { SR, SR, SR, SW1 }, 0, 0, 0 }, { FOURCC('A','T','I','2'), F_(BC5_UNORM_BLOCK), 0, 16, 4, { SG, SR, SW1, SW1 }, 0, 0, 0 },
    { FOURCC('Y','U','Y','2'), F_(B8G8R8A8_UNORM), 0, 2, 1, { 0 }, CV_YUY2, 0, 0 }, { FOURCC('U','Y','V','Y'), F_(B8G8R8A8_UNORM), 0, 2, 1, { 0 }, CV_UYVY, 0, 0 },
    { FOURCC('N','U','L','L'), F_(R8G8B8A8_UNORM), 0, 4, 1, { 0 }, CV_NULL, 0, 1 },
    { 41, F_(B8G8R8A8_UNORM), 0, 1, 1, { 0 }, CV_P8, 0, 0 }, { 40, F_(B8G8R8A8_UNORM), 0, 2, 1, { 0 }, CV_A8P8, 0, 0 },
    { 80, F_(D16_UNORM), 0, 2, 1, { 0 }, 0, 1, 0 }, { 70, F_(D16_UNORM), 0, 2, 1, { 0 }, 0, 1, 0 }, { 75, F_(D24_UNORM_S8_UINT), 0, 4, 1, { 0 }, 0, 1, 0 }, { 77, F_(D24_UNORM_S8_UINT), 0, 4, 1, { 0 }, 0, 1, 0 }, { 79, F_(D24_UNORM_S8_UINT), 0, 4, 1, { 0 }, 0, 1, 0 }, { 73, F_(D24_UNORM_S8_UINT), 0, 2, 1, { 0 }, 0, 1, 0 },
    { 71, F_(D32_SFLOAT), 0, 4, 1, { 0 }, 0, 1, 0 }, { 82, F_(D32_SFLOAT), 0, 4, 1, { 0 }, 0, 1, 0 }, { 83, F_(D32_SFLOAT_S8_UINT), 0, 4, 1, { 0 }, 0, 1, 0 }, { 84, F_(D32_SFLOAT), 0, 4, 1, { 0 }, 0, 1, 0 },
    { FOURCC('I','N','T','Z'), F_(D24_UNORM_S8_UINT), 0, 4, 1, { SR, SR, SR, SR }, 0, 1, 0 }, { FOURCC('D','F','2','4'), F_(D24_UNORM_S8_UINT), 0, 4, 1, { SR, SR, SR, SR }, 0, 1, 0 }, { FOURCC('D','F','1','6'), F_(D16_UNORM), 0, 2, 1, { SR, SR, SR, SR }, 0, 1, 0 },
};
static const Fmt *fmt_find(u32 f) { for (int k = 0; k < COUNT(fmts); k++) if (fmts[k].d3d == f) return &fmts[k]; return NULL; }
static bool vk_can(Dev *v, VkFormat f, VkFormatFeatureFlags need) { VkFormatProperties2 p = { .sType = VK_STRUCTURE_TYPE_FORMAT_PROPERTIES_2 }; v->vkGetPhysicalDeviceFormatProperties2(v->phys, f, &p); return (p.formatProperties.optimalTilingFeatures & need) == need; }
static VkFormat depth_real(Dev *v, VkFormat f) { // D24S8 không phải máy nào cũng có
    if (f == F_(D24_UNORM_S8_UINT) && !vk_can(v, f, VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT)) return F_(D32_SFLOAT_S8_UINT);
    return f;
}
static bool bc_block(VkFormat f) { return f >= F_(BC1_RGB_UNORM_BLOCK) && f <= F_(BC7_SRGB_BLOCK); }

// Giải nén khối BC khi GPU (nhiều máy ARM) không đọc được
static void bc_color(const u8 *s, u32 px[16], bool one) {
    u32 c0 = (u32)s[0] | (u32)s[1] << 8, c1 = (u32)s[2] | (u32)s[3] << 8, r[4], g[4], b[4], a[4] = { 255, 255, 255, 255 };
#define X5(v) (((v) << 3 | (v) >> 2) & 255)
#define X6(v) (((v) << 2 | (v) >> 4) & 255)
    r[0] = X5(c0 >> 11 & 31); g[0] = X6(c0 >> 5 & 63); b[0] = X5(c0 & 31); r[1] = X5(c1 >> 11 & 31); g[1] = X6(c1 >> 5 & 63); b[1] = X5(c1 & 31);
    if (c0 > c1 || !one) { r[2] = (2 * r[0] + r[1]) / 3; g[2] = (2 * g[0] + g[1]) / 3; b[2] = (2 * b[0] + b[1]) / 3; r[3] = (r[0] + 2 * r[1]) / 3; g[3] = (g[0] + 2 * g[1]) / 3; b[3] = (b[0] + 2 * b[1]) / 3; }
    else { r[2] = (r[0] + r[1]) / 2; g[2] = (g[0] + g[1]) / 2; b[2] = (b[0] + b[1]) / 2; r[3] = g[3] = b[3] = a[3] = 0; }
    for (int k = 0; k < 16; k++) { int i = s[4 + k / 4] >> (k % 4 * 2) & 3; px[k] = b[i] | g[i] << 8 | r[i] << 16 | a[i] << 24; }
}
static void bc_alpha(const u8 *s, u8 out[16]) {
    u32 a[8] = { s[0], s[1] }; for (u32 k = 2; k < 8; k++) a[k] = a[0] > a[1] ? ((8 - k) * a[0] + (k - 1) * a[1]) / 7 : k < 6 ? ((6 - k) * a[0] + (k - 1) * a[1]) / 5 : k == 6 ? 0 : 255;
    u64 bits = 0; memcpy(&bits, s + 2, 6); for (int k = 0; k < 16; k++) out[k] = (u8)a[bits >> (3 * k) & 7];
}
static u16 half(float f) { u32 b; memcpy(&b, &f, 4); u32 s = b >> 16 & 0x8000, e = b >> 23 & 255, m = b & 0x7fffff; if (e < 113) return (u16)s; if (e > 142) return (u16)(s | 0x7bff); return (u16)(s | (e - 112) << 10 | m >> 13); }
static u32 yuv(int y, int u, int v) { int c = 298 * (y - 16), d = u - 128, e = v - 128, r = (c + 409 * e + 128) >> 8, g = (c - 100 * d - 208 * e + 128) >> 8, b = (c + 516 * d + 128) >> 8;
#define C8(x) (u32)((x) < 0 ? 0 : (x) > 255 ? 255 : (x))
    return C8(b) | C8(g) << 8 | C8(r) << 16 | 0xff000000u; }
static u8 *convert(const Fmt *f, int conv, const u32 *pal, const u8 *s, size_t pitch, u32 w, u32 h, u32 *row) { // malloc
    u32 px = conv == CV_L6V5U5 || conv == CV_X8L8V8U8 ? 8 : conv == CV_AL44 ? 2 : 4; *row = (w * px + 3) & ~3u; u8 *o = malloc((size_t)*row * h + 16); if (!o) return NULL;
    if (conv == CV_BC) {
        for (u32 y = 0; y < h; y += 4) for (u32 x = 0; x < w; x += 4) {
            const u8 *b = s + pitch * (y / 4) + (size_t)f->bytes * (x / 4); u32 q[16]; u8 a[16], g[16]; bool one = f->bytes == 8;
            if (f->vk == F_(BC4_UNORM_BLOCK)) { bc_alpha(b, a); for (int k = 0; k < 16; k++) q[k] = (u32)a[k] << 16 | 0xff000000u; }
            else if (f->vk == F_(BC5_UNORM_BLOCK)) { bc_alpha(b, a); bc_alpha(b + 8, g); for (int k = 0; k < 16; k++) q[k] = (u32)a[k] << 16 | (u32)g[k] << 8 | 0xff000000u; }
            else { bc_color(b + (one ? 0 : 8), q, one); if (f->vk == F_(BC2_UNORM_BLOCK)) for (int k = 0; k < 16; k++) q[k] = (q[k] & 0xffffff) | (u32)(b[k / 2] >> (k % 2 * 4) & 15) * 17 << 24; if (f->vk == F_(BC3_UNORM_BLOCK)) { bc_alpha(b, a); for (int k = 0; k < 16; k++) q[k] = (q[k] & 0xffffff) | (u32)a[k] << 24; } }
            for (u32 j = 0; j < 4 && y + j < h; j++) for (u32 i = 0; i < 4 && x + i < w; i++) memcpy(o + (size_t)*row * (y + j) + 4 * (x + i), &q[4 * j + i], 4);
        }
        return o;
    }
    for (u32 y = 0; y < h; y++) {
        const u8 *a = s + pitch * y; u8 *d = o + (size_t)*row * y;
        for (u32 x = 0; x < w; x++) switch (conv) {
            case CV_RGB24: d[4 * x] = a[3 * x]; d[4 * x + 1] = a[3 * x + 1]; d[4 * x + 2] = a[3 * x + 2]; d[4 * x + 3] = 255; break;
            case CV_P8: case CV_A8P8: { u32 v = pal ? pal[a[conv == CV_P8 ? x : 2 * x]] : 0xffffffffu; v = (v & 0xff00ff00u) | (v & 255) << 16 | (v >> 16 & 255); if (conv == CV_A8P8) v = (v & 0xffffff) | (u32)a[2 * x + 1] << 24; memcpy(d + 4 * x, &v, 4); break; } // PALETTEENTRY: đỏ, lục, lam, alpha
            case CV_AL44: d[2 * x] = (u8)((a[x] & 15) * 17); d[2 * x + 1] = (u8)((a[x] >> 4) * 17); break;
            case CV_YUY2: case CV_UYVY: { const u8 *p = a + (x & ~1u) * 2; bool z = conv == CV_YUY2; u32 v = z ? yuv(p[(x & 1) * 2], p[1], p[3]) : yuv(p[1 + (x & 1) * 2], p[0], p[2]); memcpy(d + 4 * x, &v, 4); break; }
            case CV_L6V5U5: { u16 v = (u16)(a[2 * x] | a[2 * x + 1] << 8); int uu = v & 31, vv = v >> 5 & 31; u16 q[4] = { half(fmaxf((float)(uu > 15 ? uu - 32 : uu) / 15.f, -1)), half(fmaxf((float)(vv > 15 ? vv - 32 : vv) / 15.f, -1)), half((float)(v >> 10) / 63.f), 0x3c00 }; memcpy(d + 8 * x, q, 8); break; }
            case CV_X8L8V8U8: { u16 q[4] = { half(fmaxf((float)(i8)a[4 * x] / 127.f, -1)), half(fmaxf((float)(i8)a[4 * x + 1] / 127.f, -1)), half((float)a[4 * x + 2] / 255.f), 0x3c00 }; memcpy(d + 8 * x, q, 8); break; }
            default: memset(d + 4 * x, 0, 4);
        }
    }
    return o;
}

// ======== đối tượng ========
enum { K_BARE, K_SURF, K_TEX, K_CUBE, K_VOLTEX, K_VOL, K_VB, K_IB, K_DECL, K_VS, K_PS, K_SB, K_QUERY, K_SWAP };
typedef struct Priv { struct Priv *next; Guid id; u32 size; bool unk; u8 data[]; } Priv;
typedef struct Dev9 Dev9;
typedef struct Res { u64 vt; u8 kind; bool vol; /* chặn Reset khi chương trình còn giữ */ _Atomic int ref, hold; Dev9 *dev; Priv *priv; u32 prio; void (*destroy)(struct Res *); } Res;
typedef struct Tex Tex;
typedef struct { Res r; Tex *t; u32 level, layer; GView *rtv[2], *dsv; bool volume; u64 dc, bmp, oldbmp; u32 *dib; } Surf;
struct Tex {
    Res r; u32 w, h, d, levels, layers; const Fmt *f; u32 usage, pool, ms; VkFormat vk; int conv; bool standalone, lockable, cube, vol, raw_depth, mips_dirty, any_dirty, user, shared; u32 lod, pal_seq; void *container;
    GTex *g; GView *srv[2]; u8 *sys; size_t *off, total; struct { bool dirty, gpu, up, lk; Box b; } *st; Surf *subs;
    Tex *next, *prev; u32 frame, rereads; int locks; bool queued; // mem.motban: hàng chờ bỏ bản CPU
};
typedef struct { Res r; u32 size, usage, pool, fvf, fmt; GBuf *g; u8 *sys, *low, *hw; u32 lo, hi; int locks; bool dyn, mapped; } Buf; // low: EXE 32 bit không đọc được vùng GPU nằm cao, nên ghi vào bản này rồi chép đúng khoảng đã khoá
typedef struct { u16 stream, off; u8 type, method, usage, index; } Elem;
typedef struct { Res r; Elem e[65]; int n; u32 fvf; bool rhw; } Decl;
enum { NRS = 256, NTEX = 21, NLIGHT = 1024, NMAT = 10 + 256 };
typedef struct Var { struct Var *next; u32 key[8]; GShader *g; ShElem in[32]; int in_n; u32 out_mask, targets; u32 cb[3], uin, sin; u8 kind[NTEX]; bool bad; } Var;
typedef struct { Res r; u32 *code; size_t n; bool vs; int maj; Var *list; u16 dcl[16]; } Sh;
typedef struct FfVar { struct FfVar *next; u64 hash; union { FfVs v; FfPs p; } k; u32 spec[8]; Var var; } FfVar;
typedef struct { Res r; u32 type; GQuery *g, *g2; int state; bool issued; u64 last; } Query;
typedef struct { u32 w, h, fmt, count, ms, msq, swap; u32 pad; u64 hwnd; u32 windowed, auto_ds, ds_fmt, flags, hz, interval; } PP;
typedef struct { Res r; PP pp; Tex *bb[4], *fr; /* buffer trước của kiểu FLIP, xoay cùng các buffer sau */ int n; Swap *swap; u64 swap_wnd; GTex *single, *part, *tone; int part_w, part_h; u32 presents; bool lut_ok; bool implicit; } Chain;
typedef struct { u32 index; bool set, on; u8 raw[104]; } Light;
typedef struct {
    u32 rs[NRS], tss[8][33], samp[NTEX][14]; Tex *tex[NTEX];
    float vsc[256][4], psc[224][4]; u32 vsi[16][4], psi[16][4], vsb[16], psb[16];
    Buf *vb[16]; u32 vboff[16], stride[16], freq[16]; Buf *ib; Decl *decl; u32 fvf; Sh *vs, *ps;
    u32 vs8, ps8, base8; /* riêng cho D3D8: số shader, đỉnh gốc của chỉ số */ float mtl[17]; Light *light; int light_n, light_cap; float mat[NMAT][16]; u32 vp[6]; Rect sc; float clip[6][4];
} St;
typedef struct { u32 rs[8]; u64 tss[8]; u32 samp[NTEX]; u32 tex, vsc[8], psc[8], vsi, psi, vsb, psb, vb, freq; bool ib, decl, vs, ps, mtl, vp, sc; u32 light[32], light_on[32]; u32 mat[9]; u8 clip; } Mask;
typedef struct { Res r; St st; Mask m; } Block;
typedef struct SampC { struct SampC *next; u32 key[13]; GSamp *g; } SampC;
enum { DI_RT = 1, DI_VP = 2, DI_BLEND = 4, DI_DEPTH = 8, DI_RASTER = 16, DI_VSC = 32, DI_PSC = 64, DI_VSIB = 128, DI_PSIB = 256, DI_TEX = 512, DI_INPUT = 1024, DI_FF = 2048, DI_SYS = 4096, DI_IB = 8192, DI_SHADER = 16384, DI_ALL = 0xffffff };
typedef struct { GBuf *b; u32 size, at; void *p; } Ring;
typedef struct D3D { u64 vt; _Atomic int ref; bool ex, d8; } D3D;
struct Dev9 {
    u64 vt; _Atomic int ref; bool ex, dying; pthread_mutex_t mu; D3D *d3d; Dev *v; GCtx *g; u64 focus; u32 behavior, adapter; Chain *chain; Chain *extra[8];
    St st; Block *rec; Surf *rt[4], *ds; Surf *auto_ds; u32 dirty; bool in_scene, cursor_on; u64 cursor;
    float ff_light[2][4], ff_coord[8][4], ff_ops[24][4], ff_cmp, ff_fog, ff_vfog; Var *vsv, *psv; Decl *vsv_decl; FfVar *ffvs[64], *ffps[64]; SampC *samps[64];
    GBuf *cbv[3], *cbp[3], *cbff, *zero; u32 vsc_n, psc_n; Ring rv, ri; GTex *dummy[3]; GView *dummyv[3]; GSamp *gs[NTEX]; u32 bound_kind[8];
    u32 pal_cur; u8 gamma[1536]; u32 latency; i32 prio; float npatch; Decl *fvfs[64]; int fvf_n; bool softvp; Mask dummy_mask; bool up_draw; u32 shown_err; bool vb0_up; u64 vboff_up; GBuf *vb_up, *ib_up; u32 stride_up; bool was_points, was_rhw;
    bool d8; void *dd7; struct DSrf *rt7, *ds7, *tex7[8]; u32 ck7, at7; struct Obj8 *h8; int h8_n; u32 zbias; struct Pal *pals; int pal_n; u32 pal_seq; bool gamma_on, gamma_dirty; GTex *lut; GView *lutv; GShader *gvs, *gps; GBuf *gcb; GSamp *gsm;
    u16 vsc_lo, vsc_hi, psc_lo, psc_hi; u32 mat_dirty[9]; Tex *idle_first, *idle_last; size_t idle_bytes; u32 frame; float (*wvn)[7][4]; u32 tex_new, skips; bool in_up, tex_all;
    _Atomic int vol_n; bool lost; u32 clipst[2]; // vol_n: số tài nguyên DEFAULT, state block, query chương trình còn giữ; lost: Reset hỏng, chờ Reset lại
};
static void d8_tex_vt(Tex *t); static void d8_free(Dev9 *d);
typedef struct Pal { u32 id, e[256]; } Pal;
static const u32 *pal_now(Dev9 *d);
static u32 pal_set(Dev9 *d, u32 id, const u32 *e);
static const Guid IID_UNK = { 0, 0, 0, { 0xC0, 0, 0, 0, 0, 0, 0, 0x46 } };
#define ID(n, a, b, c, ...) static const Guid IID_##n = { a, b, c, { __VA_ARGS__ } };
ID(D3D9, 0x81BDCBCA, 0x64D4, 0x426D, 0xAE, 0x8D, 0xAD, 0x1, 0x47, 0xF4, 0x27, 0x5C) ID(D3D9Ex, 0x02177241, 0x69fc, 0x400c, 0x8f, 0xf1, 0x93, 0xa4, 0x4d, 0xf6, 0x86, 0x1d)
ID(Device, 0xd0223b96, 0xbf7a, 0x43fd, 0x92, 0xbd, 0xa4, 0x3b, 0xd, 0x82, 0xb9, 0xeb) ID(DeviceEx, 0xb18b10ce, 0x2649, 0x405a, 0x87, 0xf, 0x95, 0xf7, 0x77, 0xd4, 0x31, 0x3a)
ID(Resource, 0x5eec05d, 0x8f7d, 0x4362, 0xb9, 0x99, 0xd1, 0xba, 0xf3, 0x57, 0xc7, 0x4) ID(BaseTex, 0x580ca87e, 0x1d3c, 0x4d54, 0x99, 0x1d, 0xb7, 0xd3, 0xe3, 0xc2, 0x98, 0xce)
ID(VB, 0xb64bb1b5, 0xfd70, 0x4df6, 0xbf, 0x91, 0x19, 0xd0, 0xa1, 0x24, 0x55, 0xe3) ID(IB, 0x7c9dd65e, 0xd3f7, 0x4529, 0xac, 0xee, 0x78, 0x58, 0x30, 0xac, 0xde, 0x35)
ID(Surface, 0xcfbaf3a, 0x9ff6, 0x429a, 0x99, 0xb3, 0xa2, 0x79, 0x6a, 0xf8, 0xb8, 0x9b) ID(Volume, 0x24f416e6, 0x1f67, 0x4aa7, 0xb8, 0x8e, 0xd3, 0x3f, 0x6f, 0x31, 0x28, 0xa1)
ID(Texture, 0x85c31227, 0x3de5, 0x4f00, 0x9b, 0x3a, 0xf1, 0x1a, 0xc3, 0x8c, 0x18, 0xb5) ID(CubeTex, 0xfff32f81, 0xd953, 0x473a, 0x92, 0x23, 0x93, 0xd6, 0x52, 0xab, 0xa9, 0x3f) ID(VolTex, 0x2518526c, 0xe789, 0x4111, 0xa7, 0xb9, 0x47, 0xef, 0x32, 0x8d, 0x13, 0xe6)
ID(DeclI, 0xdd13c59c, 0x36fa, 0x4098, 0xa8, 0xfb, 0xc7, 0xed, 0x39, 0xdc, 0x85, 0x46) ID(VShader, 0xefc5557e, 0x6265, 0x4613, 0x8a, 0x94, 0x43, 0x85, 0x78, 0x89, 0xeb, 0x36) ID(PShader, 0x6d3bdbdc, 0x5b02, 0x4415, 0xb8, 0x52, 0xce, 0x5e, 0x8b, 0xcc, 0xb2, 0x89)
ID(StateB, 0xb07c4fe5, 0x310d, 0x4ba8, 0xa2, 0x3c, 0x4f, 0xf, 0x20, 0x6f, 0x21, 0x8b) ID(QueryI, 0xd9771460, 0xa695, 0x4f26, 0xbb, 0xd3, 0x27, 0xb8, 0x40, 0xb5, 0x41, 0xcc)
ID(SwapC, 0x794950f2, 0xadfc, 0x458a, 0x90, 0x5e, 0x10, 0xa1, 0xb, 0xb, 0x50, 0x3b) ID(SwapCEx, 0x91886caf, 0x1c3d, 0x4d2e, 0xa0, 0xab, 0x3e, 0x4c, 0x7d, 0x8d, 0x33, 0x3)

static u64 gcall(const char *dll, const char *name, int n, const u64 *a) { u64 f = api_address(dll, name); return f && self ? guest_call(&self->cpu, f, n, a) : 0; }
#define GC(dll, name, ...) gcall(dll, name, (int)(sizeof((u64[]){ __VA_ARGS__ }) / 8), (u64[]){ __VA_ARGS__ })
static u32 dev_release(Dev9 *d);
static void lock(Dev9 *d) { pthread_mutex_lock(&d->mu); }
static void unlock(Dev9 *d) { pthread_mutex_unlock(&d->mu); }
static void priv_free(Res *r) { while (r->priv) { Priv *p = r->priv; r->priv = p->next; if (p->unk) { void *o; memcpy(&o, p->data, 8); com_call(o, 2, 0, NULL); } free(p); } }
static Res *res_of(void *obj) { Res *r = obj; if (r->kind == K_SURF || r->kind == K_VOL) return &((Surf *)obj)->t->r; return r; } // mặt và lớp con dùng chung lượt giữ với texture chứa nó
static void hold(void *o) { if (o) atomic_fetch_add(&res_of(o)->hold, 1); }
static void unhold(void *o) { if (!o) return; Res *r = res_of(o); if (atomic_fetch_sub(&r->hold, 1) == 1) { priv_free(r); r->destroy(r); } }
static u32 res_add(Res *r) { int n = atomic_fetch_add(&r->ref, 1); if (!n) { atomic_fetch_add(&r->hold, 1); atomic_fetch_add(&r->dev->ref, 1); if (r->vol) atomic_fetch_add(&r->dev->vol_n, 1); } return (u32)n + 1; }
static u32 res_drop(Res *r) { int n = atomic_load(&r->ref); if (n <= 0) return 0; n = atomic_fetch_sub(&r->ref, 1); if (n == 1) { Dev9 *d = r->dev; if (r->vol) atomic_fetch_sub(&d->vol_n, 1); lock(d); unhold(r); unlock(d); dev_release(d); } return (u32)n - 1; }
static void res_init(Res *r, Dev9 *d, int kind, u64 vt, void (*destroy)(Res *), bool pub) { r->vt = vt; r->kind = (u8)kind; r->dev = d; r->destroy = destroy; atomic_init(&r->hold, 1); atomic_init(&r->ref, pub ? 1 : 0); if (pub) atomic_fetch_add(&d->ref, 1); }
static void res_vol(Res *r) { r->vol = true; if (atomic_load(&r->ref) > 0) atomic_fetch_add(&r->dev->vol_n, 1); } // gọi một lần, ngay sau khi tạo
static void set_ref(void *slot, void *v) { void **p = slot; if (*p == v) return; hold(v); void *old = *p; *p = v; unhold(old); }

static bool iid_ok(const Res *r, const Guid *g) {
    if (guid_eq(g, &IID_UNK)) return true;
#define IS(n) guid_eq(g, &IID_##n)
    switch (r->kind) {
    case K_SURF: return IS(Surface) || (IS(Resource) && ((const Surf *)r)->t->standalone); case K_VOL: return IS(Volume); case K_TEX: return IS(Texture) || IS(BaseTex) || IS(Resource); case K_CUBE: return IS(CubeTex) || IS(BaseTex) || IS(Resource); case K_VOLTEX: return IS(VolTex) || IS(BaseTex) || IS(Resource);
    case K_VB: return IS(VB) || IS(Resource); case K_IB: return IS(IB) || IS(Resource); case K_DECL: return IS(DeclI); case K_VS: return IS(VShader); case K_PS: return IS(PShader); case K_SB: return IS(StateB); case K_QUERY: return IS(QueryI); case K_SWAP: return IS(SwapC) || (r->dev->ex && IS(SwapCEx));
    }
    return false;
}
#define R(name) static u64 name(Cpu *c)
R(r_qi) { Res *r = P(Res, 0); void **o = P(void *, 2); if (!o) return E_POINTER; *o = NULL; if (!iid_ok(r, P(Guid, 1))) return E_NOINTERFACE; res_add(res_of(r)); *o = r; return 0; }
R(r_add) { return res_add(res_of(P(Res, 0))); }
R(r_rel) { return res_drop(res_of(P(Res, 0))); }
R(r_dev) { Dev9 *d = res_of(P(Res, 0))->dev; if (!arg(c, 1)) return INVALIDCALL; atomic_fetch_add(&d->ref, 1); *P(Dev9 *, 1) = d; return 0; }
static Priv **priv_find(Res *r, const Guid *g) { for (Priv **p = &r->priv; *p; p = &(*p)->next) if (guid_eq(&(*p)->id, g)) return p; return NULL; }
R(r_priv_free) { Priv **p = priv_find(P(Res, 0), P(Guid, 1)); if (!p) return NOTFOUND; Priv *q = *p; *p = q->next; q->next = NULL; Res t = { .priv = q }; priv_free(&t); return 0; }
R(r_priv_set) {
    Res *r = P(Res, 0); u32 n = U32(3); bool unk = arg(c, 4) & 1; if (!arg(c, 2) || (unk && n != 8) || n > 1u << 26) return INVALIDCALL;
    Priv *p = malloc(sizeof *p + n); if (!p) return E_OUTOFMEMORY; p->id = *P(Guid, 1); p->size = n; p->unk = unk; if (unk) { u64 o = arg(c, 2); memcpy(p->data, &o, 8); com_call((void *)o, 1, 0, NULL); } else memcpy(p->data, P(u8, 2), n);
    r_priv_free(c); p->next = r->priv; r->priv = p; return 0;
}
R(r_priv_get) { Priv **p = priv_find(P(Res, 0), P(Guid, 1)); u32 *n = P(u32, 3); if (!n) return INVALIDCALL; if (!p) return NOTFOUND; if (!arg(c, 2)) { *n = (*p)->size; return 0; } if (*n < (*p)->size) { *n = (*p)->size; return MOREDATA; } *n = (*p)->size; memcpy(P(u8, 2), (*p)->data, *n); if ((*p)->unk) { void *o; memcpy(&o, (*p)->data, 8); com_call(o, 1, 0, NULL); } return 0; }
static bool res_managed(const Res *r) { if (r->kind == K_SURF) return ((const Surf *)r)->t->pool == POOL_MANAGED; if (r->kind == K_VB || r->kind == K_IB) return ((const Buf *)r)->pool == POOL_MANAGED; return ((const Tex *)r)->pool == POOL_MANAGED; }
R(r_prio_set) { Res *r = P(Res, 0); u32 o = r->prio; if (res_managed(r)) r->prio = U32(1); return o; } // chỉ MANAGED có độ ưu tiên
R(r_prio) { return P(Res, 0)->prio; }
R(r_preload) { (void)c; return 0; }
R(r_type) { static const u8 t[] = { 0, RT_SURFACE, RT_TEXTURE, RT_CUBETEX, RT_VOLTEX, RT_VOLUME, RT_VB, RT_IB }; return t[P(Res, 0)->kind]; }
#define RES_HEAD r_qi, r_add, r_rel, r_dev, r_priv_set, r_priv_get, r_priv_free, r_prio_set, r_prio, r_preload, r_type

// ======== texture và mặt ========
static u32 dim(u32 v, u32 l) { v = l < 32 ? v >> l : 0; return v ? v : 1; }
static u32 tex_pitch(const Tex *t, u32 l) { u32 w = dim(t->w, l); if (t->f->bw == 4) return (w + 3) / 4 * t->f->bytes; if (t->conv == CV_YUY2 || t->conv == CV_UYVY) w = (w + 1) & ~1u; return (w * t->f->bytes + 3) & ~3u; }
static u32 tex_rows(const Tex *t, u32 l) { u32 h = dim(t->h, l); return t->f->bw == 4 ? (h + 3) / 4 : h; }
static u32 sub_of(const Tex *t, u32 layer, u32 l) { return layer * t->levels + l; }
// Bản CPU của ảnh. Khối lớn xin thẳng hệ điều hành: trả lại là RAM vơi ngay, còn free của libc thì giữ lại để dùng tiếp
enum { SYS_BIG = 1 << 16 };
static u8 *sys_new(size_t n) { if (n < SYS_BIG || wow_on) return calloc(1, n); void *p = mmap(NULL, n, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0); return p == MAP_FAILED ? NULL : p; }
static void sys_free(u8 *p, size_t n) { if (!p) return; if (n < SYS_BIG || wow_on) free(p); else munmap(p, n); }
static bool sys_need(Tex *t) { if (!t->sys && (t->sys = sys_new(t->total + 64))) ram_add(RAM_TEXTURE, (i64)t->total); return t->sys != NULL; }
static void sys_drop(Tex *t) { if (t->user) { t->sys = NULL; t->user = false; return; } if (t->sys) ram_add(RAM_TEXTURE, -(i64)t->total); sys_free(t->sys, t->total + 64); t->sys = NULL; }
static bool tex_read(Tex *t, u32 s, u8 *dst, u32 pitch, bool nowait);
static bool sys_back(Tex *t, u32 s) { if (!sys_need(t)) return false; if (t->st[s].gpu && !t->conv) { if (!tex_read(t, s, t->sys + t->off[s], tex_pitch(t, s % t->levels), false)) return false; t->st[s].gpu = false; } return true; }
// mem.motban: ảnh MANAGED chỉ giữ một bản. Đưa lên GPU xong và vài khung không ai khoá lại thì bỏ bản CPU; khi chương trình khoá lại thì đọc ngược từ GPU.
// Ảnh bị khoá lại nhiều lần thì giữ luôn bản CPU, vì mỗi lần đọc ngược là một lần chờ GPU.
enum { IDLE_FRAMES = 8, IDLE_BYTES = 64 << 20, REREAD_MAX = 3 };
static void idle_out(Tex *t) { if (!t->queued) return; Dev9 *d = t->r.dev; *(t->prev ? &t->prev->next : &d->idle_first) = t->next; *(t->next ? &t->next->prev : &d->idle_last) = t->prev; t->next = t->prev = NULL; t->queued = false; d->idle_bytes -= t->total; }
static void idle_in(Tex *t) { idle_out(t); if (t->pool != POOL_MANAGED || !t->g || t->conv || !t->sys || t->locks || t->rereads >= REREAD_MAX || !opt_on(OPT_MEM_SINGLE)) return; Dev9 *d = t->r.dev; t->frame = d->frame; t->prev = d->idle_last; *(d->idle_last ? &d->idle_last->next : &d->idle_first) = t; d->idle_last = t; t->queued = true; d->idle_bytes += t->total; }
static void idle_run(Dev9 *d);
static void mark(Tex *t, u32 s, const Box *b) {
    Box a = b ? *b : (Box){ 0, 0, dim(t->w, s % t->levels), dim(t->h, s % t->levels), 0, dim(t->d, s % t->levels) };
    if (t->st[s].dirty) { Box *o = &t->st[s].b; if (a.l < o->l) o->l = a.l; if (a.t < o->t) o->t = a.t; if (a.f < o->f) o->f = a.f; if (a.r > o->r) o->r = a.r; if (a.b > o->b) o->b = a.b; if (a.k > o->k) o->k = a.k; }
    else { t->st[s].b = a; t->st[s].dirty = true; }
    t->any_dirty = true;
}
// Chép một vùng dữ liệu CPU (kiểu nằm của src) lên mức l, lớp layer của ảnh GPU
static void tex_put(Tex *t, u32 layer, u32 l, const Box *b0, const u8 *base, u32 pitch, size_t slice) {
    Dev9 *d = t->r.dev; if (!t->g || t->conv == CV_NULL || (t->f->depth && t->vk != F_(D16_UNORM) && t->vk != F_(D32_SFLOAT))) return;
    Box b = *b0; u32 w = dim(t->w, l), h = dim(t->h, l), bw = t->f->bw; if (bw == 4 || t->conv >= CV_YUY2) { b.l &= ~3u; b.t &= ~3u; b.r = (b.r + 3) & ~3u; b.b = (b.b + 3) & ~3u; }
    if (b.r > w) b.r = w; if (b.b > h) b.b = h; if (b.k > dim(t->d, l)) b.k = dim(t->d, l); if (b.l >= b.r || b.t >= b.b || b.f >= b.k) return;
    const u8 *p = base + slice * b.f + (size_t)pitch * (b.t / bw) + (size_t)t->f->bytes * (b.l / bw); VkOffset3D at = { (i32)b.l, (i32)b.t, (i32)b.f }; VkExtent3D e = { b.r - b.l, b.b - b.t, b.k - b.f };
    if (!t->conv) { gfx_update_tex(d->g, t->g, l, layer, &at, &e, p, pitch, (u32)slice); return; }
    const u32 *pal = NULL; if (t->conv == CV_P8 || t->conv == CV_A8P8) { // giữ bản chỉ số để đổi bảng màu là dựng lại được
        pal = pal_now(d); t->pal_seq = d->pal_seq; u8 *own = t->sys && base >= t->sys && base < t->sys + t->total ? NULL : sys_need(t) ? t->sys + t->off[sub_of(t, layer, l)] : NULL;
        if (own) { u32 tp = tex_pitch(t, l); for (u32 y = b.t; y < b.b; y++) memcpy(own + (size_t)tp * y + (size_t)b.l * t->f->bytes, p + (size_t)pitch * (y - b.t), (size_t)(b.r - b.l) * t->f->bytes); } }
    for (u32 z = b.f; z < b.k; z++) { u32 row; u8 *q = convert(t->f, t->conv, pal, p + slice * (z - b.f), pitch, e.width, e.height, &row); if (!q) return; VkOffset3D a = { at.x, at.y, (i32)z }; VkExtent3D x = { e.width, e.height, 1 }; gfx_update_tex(d->g, t->g, l, layer, &a, &x, q, row, row * e.height); free(q); }
}
static void tex_flush(Tex *t) { // đưa mọi vùng bẩn lên GPU
    if ((t->conv == CV_P8 || t->conv == CV_A8P8) && t->sys && t->pal_seq != t->r.dev->pal_seq) for (u32 s = 0; s < t->layers * t->levels; s++) mark(t, s, NULL);
    if (t->any_dirty && t->sys && t->g) for (u32 s = 0; s < t->layers * t->levels; s++) if (t->st[s].dirty) { u32 l = s % t->levels; if (!t->st[s].up && t->pool == POOL_MANAGED) mark(t, s, NULL); t->st[s].up = true; u32 p = tex_pitch(t, l); tex_put(t, s / t->levels, l, &t->st[s].b, t->sys + t->off[s], p, (size_t)p * tex_rows(t, l)); t->st[s].dirty = false; if (!l) t->mips_dirty = true; }
    t->any_dirty = false;
}
static void idle_run(Dev9 *d) { // gọi khi trình khung và sau mỗi lần mở khoá; từ ảnh lâu nhất
    size_t sent = 0; // nộp dần để vùng đệm tải lên được dùng lại
    for (Tex *t = d->idle_first, *n; t && t != d->idle_last && (d->frame - t->frame >= IDLE_FRAMES || d->idle_bytes > IDLE_BYTES); t = n) {
        n = t->next; idle_out(t); if (t->locks) continue; if (t->any_dirty) sent += t->total; tex_flush(t); if (sent >= IDLE_BYTES / 4) { gfx_flush(d->g); sent = 0; } for (u32 s = 0; s < t->layers * t->levels; s++) if (t->st[s].up) t->st[s].gpu = true;
        opt_count(OPT_MEM_SINGLE, t->total); sys_drop(t);
    }
    Tex *t = d->idle_last; if (t && t == d->idle_first && d->frame - t->frame >= IDLE_FRAMES) { idle_out(t); if (!t->locks) { tex_flush(t); for (u32 s = 0; s < t->layers * t->levels; s++) if (t->st[s].up) t->st[s].gpu = true; opt_count(OPT_MEM_SINGLE, t->total); sys_drop(t); } }
}
static GTex *resolved(Tex *t, GTex **tmp) { // ảnh nhiều mẫu: gộp mẫu vào ảnh tạm
    *tmp = NULL; if (t->ms <= 1) return t->g;
    GTexDesc q = { t->w, t->h, 1, 1, 1, 1, 2, t->vk, G_SRV | G_RT, G_DEFAULT }; *tmp = gtex_new(t->r.dev->v, &q, NULL); if (*tmp) gfx_resolve(t->r.dev->g, *tmp, 0, 0, t->g, 0, 0, t->vk); return *tmp;
}
static bool tex_read(Tex *t, u32 s, u8 *dst, u32 pitch, bool nowait) { // GPU -> bộ nhớ của CPU
    Dev9 *d = t->r.dev; u32 l = s % t->levels, w = dim(t->w, l), h = dim(t->h, l), z = dim(t->d, l), row, slice; void *p; if (!t->g || t->conv) return false; GTex *tmp, *from = resolved(t, &tmp); if (!from) return false;
    GTexDesc q = { w, h, z, 1, 1, 1, t->vol ? 3 : 2, t->vk, 0, G_STAGING }; GTex *st = gtex_new(d->v, &q, NULL); bool ok = false;
    if (st) {
        gfx_copy_tex(d->g, st, 0, 0, (VkOffset3D){ 0, 0, 0 }, from, l, s / t->levels, (VkOffset3D){ 0, 0, 0 }, (VkExtent3D){ w, h, z });
        if (gfx_map_tex(d->g, st, 0, 0, 0, nowait, &p, &row, &slice)) {
            u32 n = t->f->bw == 4 ? (w + 3) / 4 * t->f->bytes : w * t->f->bytes; if (n > pitch) n = pitch;
            for (u32 k = 0; k < z; k++) for (u32 y = 0; y < tex_rows(t, l); y++) memcpy(dst + ((size_t)k * tex_rows(t, l) + y) * pitch, (u8 *)p + (size_t)slice * k + (size_t)row * y, n);
            gfx_unmap_tex(d->g, st, 0, 0); ok = true;
        }
        gtex_free(st);
    }
    if (tmp) gtex_free(tmp); return ok;
}
static void gpu_wrote(Surf *s) { u32 k = sub_of(s->t, s->layer, s->level); if (s->t->sys) s->t->st[k].gpu = true; else s->t->st[k].gpu = true; if (!s->level && s->t->levels > 1) s->t->mips_dirty = true; }
static u32 tex_lock(Tex *t, u32 layer, u32 l, const Box *b, u32 flags, u8 **out, u32 *pitch, u32 *slice) {
    *out = NULL; if (l >= t->levels || layer >= t->layers) return INVALIDCALL;
    if (t->pool == POOL_DEFAULT && !(t->usage & USE_DYNAMIC) && !t->lockable) return INVALIDCALL;
    if (t->ms > 1 || !sys_need(t)) return t->ms > 1 ? INVALIDCALL : E_OUTOFMEMORY;
    u32 s = sub_of(t, layer, l), w = dim(t->w, l), h = dim(t->h, l), z = dim(t->d, l), bw = t->f->bw; if (t->st[s].lk || (t->pool == POOL_DEFAULT && flags & LK_NOOVER) || t->subs[s].dc) return INVALIDCALL; Box own; // mỗi mức chỉ khoá một lần
    if (b) { own = *b; u32 rw = (w + bw - 1) & ~(bw - 1), rh = (h + bw - 1) & ~(bw - 1); if (b->l >= b->r || b->t >= b->b || b->r > rw || b->b > rh || b->f >= b->k || b->k > z) { if (t->pool == POOL_DEFAULT || t->standalone || t->vol) return INVALIDCALL; if (own.l >= w) own.l = 0; if (own.t >= h) own.t = 0; if (own.r > w || own.r <= own.l) own.r = w; if (own.b > h || own.b <= own.t) own.b = h; } b = &own; } // Windows không bắt lỗi ô khoá ở vùng nhớ CPU; ô sai thì kéo vào trong ảnh
    *pitch = tex_pitch(t, l); *slice = *pitch * tex_rows(t, l);
    if (t->st[s].gpu && !t->conv && !(flags & LK_DISCARD)) { if (!tex_read(t, s, t->sys + t->off[s], *pitch, flags & LK_NOWAIT)) { if (flags & LK_NOWAIT) return STILLDRAWING; } else if (t->pool == POOL_MANAGED && !(t->usage & (USE_RT | USE_AUTOGEN))) t->rereads++; }
    t->locks++; t->st[s].lk = true; idle_out(t); t->st[s].gpu = false; if (!(flags & (LK_READONLY | LK_NODIRTY))) mark(t, s, b);
    *out = t->sys + t->off[s] + (b ? (size_t)*slice * b->f + (size_t)*pitch * (b->t / bw) + (size_t)t->f->bytes * (b->l / bw) : 0); return 0;
}
static u32 tex_unlock(Tex *t, u32 s) { if (!t->st[s].lk) return 0; t->st[s].lk = false; if (t->locks) t->locks--; if (t->pool == POOL_DEFAULT) tex_flush(t); else { if (t->any_dirty) t->r.dev->dirty |= DI_TEX; idle_in(t); if (t->r.dev->idle_bytes > IDLE_BYTES) idle_run(t->r.dev); } return 0; }
static void surf_views(Surf *s) { for (int k = 0; k < 2; k++) if (s->rtv[k]) { gview_free(s->rtv[k]); s->rtv[k] = NULL; } if (s->dsv) { gview_free(s->dsv); s->dsv = NULL; } }
static void share_gone(const Tex *t);
static void tex_destroy(Res *r) { Tex *t = (Tex *)r; idle_out(t); for (u32 k = 0; k < t->layers * t->levels; k++) { surf_views(&t->subs[k]); priv_free(&t->subs[k].r); } for (int k = 0; k < 2; k++) if (t->srv[k]) gview_free(t->srv[k]); if (t->shared) share_gone(t); if (t->g) gtex_free(t->g); sys_drop(t); free(t->off); free(t->st); free(t->subs); free(t); }
static GView *surf_rtv(Surf *s, bool srgb) {
    Tex *t = s->t; if (!t->g || t->conv == CV_NULL) return NULL; srgb = srgb && t->f->srgb;
    if (!s->rtv[srgb]) { GViewDesc v = { .tex = t->g, .type = VK_IMAGE_VIEW_TYPE_2D, .fmt = srgb ? t->f->srgb : t->vk, .mip = s->level, .mips = 1, .layer = s->layer, .layers = 1 }; if (t->vol) v.type = VK_IMAGE_VIEW_TYPE_3D; s->rtv[srgb] = gview_new(t->r.dev->v, &v, G_RT); }
    return s->rtv[srgb];
}
static GView *surf_dsv(Surf *s) { Tex *t = s->t; if (!s->dsv && t->g) { GViewDesc v = { .tex = t->g, .type = VK_IMAGE_VIEW_TYPE_2D, .fmt = t->vk, .mip = s->level, .mips = 1, .layer = s->layer, .layers = 1 }; s->dsv = gview_new(t->r.dev->v, &v, G_DEPTH); } return s->dsv; }
static GView *tex_srv(Tex *t, bool srgb) {
    if (!t->g) return NULL; srgb = srgb && t->f->srgb && !t->f->depth;
    if (!t->srv[srgb]) {
        GViewDesc v = { .tex = t->g, .type = t->cube ? VK_IMAGE_VIEW_TYPE_CUBE : t->vol ? VK_IMAGE_VIEW_TYPE_3D : VK_IMAGE_VIEW_TYPE_2D, .fmt = srgb ? t->conv == CV_BC ? F_(B8G8R8A8_SRGB) : t->f->srgb : t->vk, .mips = t->levels, .layers = t->layers };
        v.map = (VkComponentMapping){ t->f->sw[0], t->f->sw[1], t->f->sw[2], t->f->sw[3] }; if (t->f->depth) { v.aspect = VK_IMAGE_ASPECT_DEPTH_BIT; }
        t->srv[srgb] = gview_new(t->r.dev->v, &v, G_SRV);
    }
    return t->srv[srgb];
}
static u64 vt_surf, vt_vol, vt_tex, vt_cube, vt_voltex;
static u32 tex_new(Dev9 *d, int kind, u32 w, u32 h, u32 dp, u32 levels, u32 usage, u32 fmt, u32 pool, u32 ms, bool lockable, bool pub, Tex **out) {
    *out = NULL; const Fmt *f = fmt_find(fmt); if (!f || !w || !h || !dp) return f ? INVALIDCALL : INVALIDCALL;
    u32 big = w > h ? w : h; if (kind == K_VOLTEX && dp > big) big = dp;
    u32 full = 1; while (big >> full) full++;
    if (levels > full) return INVALIDCALL;
    bool autogen = usage & USE_AUTOGEN; if (autogen && (levels > 1 || pool == POOL_SYSMEM || pool == POOL_SCRATCH || f->depth)) return INVALIDCALL;
    if (kind != K_BARE && (usage & USE_WRITEONLY || (usage & USE_DYNAMIC && usage & (USE_RT | USE_DS)))) return INVALIDCALL; if (kind != K_BARE && f->depth && !(usage & USE_DS) && (pool == POOL_DEFAULT || pool == POOL_MANAGED)) return INVALIDCALL; if (!levels) levels = autogen ? 1 : full; u32 shown = levels; if (autogen) levels = full;
    if (pool != POOL_SCRATCH && (w > d->v->props.limits.maxImageDimension2D || h > d->v->props.limits.maxImageDimension2D)) return INVALIDCALL;
    if ((usage & (USE_RT | USE_DS)) && pool != POOL_DEFAULT) return INVALIDCALL;
    if ((usage & USE_DYNAMIC) && pool == POOL_MANAGED) return INVALIDCALL;
    if (f->bw == 4 && ((w | h) & 3)) return INVALIDCALL;
    Tex *t = calloc(1, sizeof *t); if (!t) return E_OUTOFMEMORY; u32 layers = kind == K_CUBE ? 6 : 1;
    t->w = w; t->h = h; t->d = dp; t->levels = levels; t->layers = layers; t->f = f; t->usage = usage; t->pool = pool; t->ms = ms < 2 ? 1 : ms; t->cube = kind == K_CUBE; t->vol = kind == K_VOLTEX; t->standalone = kind == K_BARE; t->lockable = lockable; t->conv = f->conv; t->vk = f->depth ? depth_real(d->v, f->vk) : f->vk; (void)shown;
    t->raw_depth = f->sw[0] == SR; if (bc_block(f->vk) && (!d->v->bc || (t->vol && !vk_can(d->v, f->vk, VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT)))) { t->conv = CV_BC; t->vk = F_(B8G8R8A8_UNORM); }
    t->off = calloc((size_t)layers * levels, sizeof *t->off); t->st = calloc((size_t)layers * levels, sizeof *t->st); t->subs = calloc((size_t)layers * levels, sizeof *t->subs);
    if (!t->off || !t->st || !t->subs) { free(t->off); free(t->st); free(t->subs); free(t); return E_OUTOFMEMORY; }
    for (u32 k = 0; k < layers * levels; k++) { u32 l = k % levels; t->off[k] = t->total; t->total += ((size_t)tex_pitch(t, l) * tex_rows(t, l) * dim(dp, l) + 63) & ~(size_t)63; Surf *s = &t->subs[k]; res_init(&s->r, d, t->vol ? K_VOL : K_SURF, t->vol ? vt_vol : vt_surf, NULL, false); s->t = t; s->level = l; s->layer = k / levels; s->volume = t->vol; }
    if (pool == POOL_DEFAULT || pool == POOL_MANAGED) {
        u32 use = f->depth ? G_DEPTH | (kind != K_BARE ? (u32)G_SRV : vk_can(d->v, t->vk, VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT) ? (u32)G_SRV : 0) : G_SRV; if (ms > 1 && f->depth) use = G_DEPTH;
        if (!f->depth && vk_can(d->v, t->vk, VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT) && (usage & (USE_RT | USE_AUTOGEN) || t->standalone)) use |= G_RT;
        if (t->cube) use |= G_CUBE; if (f->srgb || t->conv == CV_BC) use |= G_MUTABLE;
        GTexDesc q = { w, h, dp, layers, levels, t->ms, t->vol ? 3 : 2, t->vk, use, G_DEFAULT };
        if (t->conv != CV_NULL || t->ms <= 1) t->g = gtex_new(d->v, &q, NULL);
        if (!t->g && t->conv != CV_NULL) { free(t->off); free(t->st); free(t->subs); free(t); return NOVIDMEM; }
    }
    if (pool != POOL_DEFAULT && !sys_need(t)) { if (t->g) gtex_free(t->g); free(t->off); free(t->st); free(t->subs); free(t); return E_OUTOFMEMORY; }
    res_init(&t->r, d, kind, kind == K_CUBE ? vt_cube : kind == K_VOLTEX ? vt_voltex : vt_tex, tex_destroy, pub); if (d->d8) d8_tex_vt(t); *out = t; return 0;
}
static u32 tex_levels(const Tex *t) { return t->usage & USE_AUTOGEN ? 1 : t->levels; }
static u32 rtype(const Tex *t) { return t->standalone ? RT_SURFACE : t->vol ? RT_VOLUME : RT_SURFACE; }
static void level_desc(const Tex *t, u32 l, u32 *o) { if (t->vol) { u32 v[7] = { t->f->d3d, rtype(t), t->usage, t->pool, dim(t->w, l), dim(t->h, l), dim(t->d, l) }; memcpy(o, v, sizeof v); } else { u32 v[8] = { t->f->d3d, rtype(t), t->usage, t->pool, t->ms > 1 ? t->ms : 0, 0, dim(t->w, l), dim(t->h, l) }; memcpy(o, v, sizeof v); } }

#define SF Surf *s UN = P(Surf, 0); Tex *t UN = s->t; Dev9 *d UN = t->r.dev
R(s_container) { SF; void **o = P(void *, 2); const Guid *g = P(Guid, 1); if (!o) return INVALIDCALL; *o = NULL; // mặt trong chuỗi hoán đổi chỉ thuộc về chuỗi, không thuộc thiết bị
    if (!t->standalone) { if (!iid_ok(&t->r, g)) return E_NOINTERFACE; res_add(&t->r); *o = t; return 0; }
    if (t->container) { if (!iid_ok((Res *)t->container, g)) return E_NOINTERFACE; res_add(t->container); *o = t->container; return 0; }
    if (guid_eq(g, &IID_UNK) || guid_eq(g, &IID_Device)) { atomic_fetch_add(&d->ref, 1); *o = d; return 0; } return E_NOINTERFACE; }
R(s_desc) { SF; if (!arg(c, 1)) return INVALIDCALL; level_desc(t, s->level, P(u32, 1)); return 0; }
static u32 lock_rect(Tex *t, u32 layer, u32 l, void *o, const Rect *r, u32 flags) {
    struct { i32 pitch; u32 pad; u8 *p; } *lr = o; if (!lr) return INVALIDCALL; Box b; u32 pitch, slice; if (r) b = (Box){ r->l < 0 ? 0 : (u32)r->l, r->t < 0 ? 0 : (u32)r->t, r->r < 0 ? 0 : (u32)r->r, r->b < 0 ? 0 : (u32)r->b, 0, 1 };
    lock(t->r.dev); u32 e = tex_lock(t, layer, l, r ? &b : NULL, flags, &lr->p, &pitch, &slice); if (!e) lr->pitch = (i32)pitch; unlock(t->r.dev); return e;
}
static u32 lock_box(Tex *t, u32 l, void *o, const Box *b, u32 flags) { struct { i32 row, slice; u8 *p; } *lb = o; u32 pitch, slice; if (!lb) return INVALIDCALL; lock(t->r.dev); u32 e = tex_lock(t, 0, l, b, flags, &lb->p, &pitch, &slice); if (!e) { lb->row = (i32)pitch; lb->slice = (i32)slice; } unlock(t->r.dev); return e; }
static u32 unlock_tex(Tex *t, u32 s) { lock(t->r.dev); u32 e = tex_unlock(t, s); unlock(t->r.dev); return e; }
R(s_lock) { SF; return lock_rect(t, s->layer, s->level, P(void, 1), P(Rect, 2), U32(3)); }
R(s_unlock) { SF; u32 k = sub_of(t, s->layer, s->level); if (t->standalone && !t->st[k].lk) return INVALIDCALL; return s->dc ? 0 : unlock_tex(t, k); }
R(s_getdc) { SF; // DIB 32 bit chép qua lại
    if (!arg(c, 1) || t->f->bytes < 2 || t->f->bw != 1 || s->dc) return INVALIDCALL; u32 w = dim(t->w, s->level), h = dim(t->h, s->level), pitch, slice, bpp = t->f->bytes * 8u; u8 *p; if (bpp > 32) return INVALIDCALL;
    lock(d); u32 e = tex_lock(t, s->layer, s->level, NULL, 0, &p, &pitch, &slice); unlock(d); if (e) return e;
    struct { u32 size; i32 w, h; u16 planes, bits; u32 comp, img; i32 x, y; u32 used, imp, mask[4]; } *bi = proc_alloc(sizeof *bi + 64, true); if (!bi) return E_OUTOFMEMORY; bi->size = 40; bi->w = (i32)w; bi->h = -(i32)h; bi->planes = 1; bi->bits = (u16)bpp; if (t->f->d3d == 23) { bi->comp = 3; bi->mask[0] = 0xf800; bi->mask[1] = 0x7e0; bi->mask[2] = 31; }
    u64 *bits = proc_alloc(16, true); s->dc = GC("gdi32", "CreateCompatibleDC", 0); s->bmp = GC("gdi32", "CreateDIBSection", s->dc, (u64)bi, 0, (u64)bits, 0, 0); s->dib = (u32 *)bits[0]; proc_free(bi); proc_free(bits);
    if (!s->dc || !s->bmp || !s->dib) { s->dc = 0; return INVALIDCALL; }
    u32 dp = (w * (bpp / 8) + 3) & ~3u; for (u32 y = 0; y < h; y++) memcpy((u8 *)s->dib + (size_t)dp * y, p + (size_t)pitch * y, w * (bpp / 8)); s->oldbmp = GC("gdi32", "SelectObject", s->dc, s->bmp); *P(u64, 1) = s->dc; return 0; }
R(s_reldc) { SF; if (!s->dc || arg(c, 1) != s->dc) return INVALIDCALL; u32 w = dim(t->w, s->level), h = dim(t->h, s->level), pitch = tex_pitch(t, s->level), n = w * t->f->bytes, dp = (n + 3) & ~3u; GC("gdi32", "GdiFlush", 0); u8 *p = t->sys + t->off[sub_of(t, s->layer, s->level)];
    for (u32 y = 0; y < h; y++) memcpy(p + (size_t)pitch * y, (u8 *)s->dib + (size_t)dp * y, n); GC("gdi32", "SelectObject", s->dc, s->oldbmp); GC("gdi32", "DeleteDC", s->dc); GC("gdi32", "DeleteObject", s->bmp); s->dc = 0; s->dib = NULL; lock(d); mark(t, sub_of(t, s->layer, s->level), NULL); tex_unlock(t, sub_of(t, s->layer, s->level)); unlock(d); return 0; }
R(v_lock) { SF; return lock_box(t, s->level, P(void, 1), P(Box, 2), U32(3)); }
R(v_unlock) { SF; return unlock_tex(t, s->level); }
static const ApiFn v_surf[] = { RES_HEAD, s_container, s_desc, s_lock, s_unlock, s_getdc, s_reldc };
static const ApiFn v_vol[] = { r_qi, r_add, r_rel, r_dev, r_priv_set, r_priv_get, r_priv_free, s_container, s_desc, v_lock, v_unlock };
#define TX Tex *t = P(Tex, 0); (void)t
R(t_setlod) { TX; u32 o = t->lod; if (t->pool != POOL_MANAGED) return 0; u32 n = U32(1); t->lod = n < t->levels ? n : t->levels - 1; t->r.dev->dirty |= DI_TEX; return o; }
R(t_lod) { TX; return t->lod; }
R(t_levels) { TX; return tex_levels(t); }
R(t_setgen) { TX; return U32(1) ? 0 : INVALIDCALL; }
R(t_gen) { (void)c; return 2; }
static void tex_mips(Tex *t) { t->mips_dirty = false; if (t->g && t->levels > 1 && t->usage & USE_AUTOGEN) { GView *v = tex_srv(t, false); if (v) gfx_mips(t->r.dev->g, v); } }
R(t_mips) { TX; if (t->usage & USE_AUTOGEN) { lock(t->r.dev); tex_flush(t); tex_mips(t); unlock(t->r.dev); } return 0; }
R(t_desc) { TX; if (U32(1) >= tex_levels(t) || !arg(c, 2)) return INVALIDCALL; level_desc(t, U32(1), P(u32, 2)); return 0; }
static u32 get_sub(Tex *t, u32 layer, u32 l, void **o) { if (!o) return INVALIDCALL; *o = NULL; if (l >= tex_levels(t) || layer >= t->layers) return INVALIDCALL; res_add(&t->r); *o = &t->subs[sub_of(t, layer, l)]; return 0; }
R(t_sub) { TX; return get_sub(t, 0, U32(1), P(void *, 2)); }
R(t_lock) { TX; if (U32(1) >= tex_levels(t)) return INVALIDCALL; return lock_rect(t, 0, U32(1), P(void, 2), P(Rect, 3), U32(4)); }
R(t_unlock) { TX; if (U32(1) >= t->levels) return INVALIDCALL; return unlock_tex(t, U32(1)); }
static u32 dirty_rect(Tex *t, u32 layer, const Rect *r) { if (layer >= t->layers || (r && (r->l < 0 || r->t < 0 || r->r <= r->l || r->b <= r->t || r->r > (i32)t->w || r->b > (i32)t->h))) return INVALIDCALL; lock(t->r.dev); for (u32 l = 0; l < t->levels; l++) { if (r) { Box b = { (u32)r->l >> l, (u32)r->t >> l, (u32)(r->r + (1 << l) - 1) >> l, (u32)(r->b + (1 << l) - 1) >> l, 0, 1 }; if (b.r > b.l && b.b > b.t) mark(t, sub_of(t, layer, l), &b); } else mark(t, sub_of(t, layer, l), NULL); } t->r.dev->dirty |= DI_TEX; unlock(t->r.dev); return 0; }
R(t_dirty) { TX; return dirty_rect(t, 0, P(Rect, 1)); }
R(c_sub) { TX; return get_sub(t, U32(1), U32(2), P(void *, 3)); }
R(c_lock) { TX; if (U32(2) >= tex_levels(t)) return INVALIDCALL; return lock_rect(t, U32(1), U32(2), P(void, 3), P(Rect, 4), U32(5)); }
R(c_unlock) { TX; if (U32(1) >= 6 || U32(2) >= t->levels) return INVALIDCALL; return unlock_tex(t, sub_of(t, U32(1), U32(2))); }
R(c_dirty) { TX; return dirty_rect(t, U32(1), P(Rect, 2)); }
R(vt_lockbox) { TX; return lock_box(t, U32(1), P(void, 2), P(Box, 3), U32(4)); }
R(vt_dirty) { TX; return dirty_rect(t, 0, NULL); }
#define TEX_HEAD RES_HEAD, t_setlod, t_lod, t_levels, t_setgen, t_gen, t_mips
static const ApiFn v_tex[] = { TEX_HEAD, t_desc, t_sub, t_lock, t_unlock, t_dirty };
static const ApiFn v_cube[] = { TEX_HEAD, t_desc, c_sub, c_lock, c_unlock, c_dirty };
static const ApiFn v_voltex[] = { TEX_HEAD, t_desc, t_sub, vt_lockbox, t_unlock, vt_dirty };

// ======== buffer đỉnh và chỉ số ========
static void buf_destroy(Res *r) { Buf *b = (Buf *)r; if (b->mapped) gfx_unmap_buf(r->dev->g, b->g); if (b->g) gbuf_free(b->g); free(b->sys); free(b->low); free(b); }
static void buf_flush(Buf *b) { if (b && b->sys && b->g && b->hi > b->lo) { u32 lo = b->lo & ~3u, hi = (b->hi + 3) & ~3u; gfx_update_buf(b->r.dev->g, b->g, lo, hi - lo, b->sys + lo); b->lo = b->hi = 0; } }
R(b_lock) {
    Buf *b = P(Buf, 0); u32 off = U32(1), n = U32(2), fl = U32(4); void **o = P(void *, 3); if (!o) return INVALIDCALL; u32 at = off; if (off > b->size) off = b->size; if (!n || n > b->size - off) n = b->size - off; // Windows trả OK cả khi chỗ khoá nằm ngoài buffer
    Dev9 *d = b->r.dev; lock(d); u32 e = 0;
    if (b->dyn) { // bộ nhớ GPU ghi thẳng
        void *p = NULL; int mode = fl & LK_DISCARD ? 3 : fl & LK_NOOVER ? 4 : fl & LK_READONLY ? 0 : 2; if (b->locks && mode == 3) mode = 4;
        if (gfx_map_buf(d->g, b->g, mode, fl & LK_NOWAIT, &p) && p) {
            b->mapped = true; b->locks++; *o = (u8 *)p + off;
            if (__builtin_expect(wow_on, 0) && (u64)p + b->size > 1ull << 31) {
                if (!b->low && !(b->low = calloc(1, (size_t)b->size + 16))) { unlock(d); return E_OUTOFMEMORY; }
                if (b->locks == 1) { b->lo = b->size; b->hi = 0; } if (!(fl & LK_READONLY)) { if (off < b->lo) b->lo = off; if (off + n > b->hi) b->hi = off + n; } b->hw = p; *o = b->low + off;
            }
        } else e = fl & LK_NOWAIT ? STILLDRAWING : E_FAIL;
    } else { *o = b->sys + (at > b->size ? b->size : at); b->locks++; if (!(fl & LK_READONLY)) { if (b->hi <= b->lo) { b->lo = off; b->hi = off + n; } else { if (off < b->lo) b->lo = off; if (off + n > b->hi) b->hi = off + n; } } }
    unlock(d); return e;
}
R(b_unlock) { Buf *b = P(Buf, 0); Dev9 *d = b->r.dev; if (!b->locks) return 0; lock(d); if (!--b->locks && b->mapped) { if (b->hw) { if (b->hi > b->lo) memcpy(b->hw + b->lo, b->low + b->lo, b->hi - b->lo); b->hw = NULL; b->lo = b->hi = 0; } gfx_unmap_buf(d->g, b->g); b->mapped = false; } unlock(d); return 0; }
R(b_desc) { Buf *b = P(Buf, 0); u32 *o = P(u32, 1); if (!o) return INVALIDCALL; bool ib = b->r.kind == K_IB; u32 v[6] = { ib ? b->fmt : 100, ib ? RT_IB : RT_VB, b->usage, b->pool, b->size, b->fvf }; memcpy(o, v, ib ? 20 : 24); return 0; }
static const ApiFn v_buf[] = { RES_HEAD, b_lock, b_unlock, b_desc };
static int fvf_decl(u32 f, Elem *e, u32 *stride);
static u32 buf_new(Dev9 *d, bool ib, u32 size, u32 usage, u32 x, u32 pool, void **out) {
    if (!out) return INVALIDCALL; *out = NULL; if (!size || pool >= POOL_SCRATCH || (ib && x != 101 && x != 102) || usage & (USE_RT | USE_DS | USE_AUTOGEN) || (usage & USE_DYNAMIC && pool == POOL_MANAGED) || (d->ex && pool == POOL_MANAGED) || d->lost) return INVALIDCALL; if (!ib && x) { Elem e[20]; u32 st; fvf_decl(x, e, &st); if (size < st) return INVALIDCALL; } Buf *b = calloc(1, sizeof *b); if (!b) return E_OUTOFMEMORY;
    b->size = size; b->usage = usage; b->pool = pool; if (ib) b->fmt = x; else b->fvf = x; b->dyn = pool == POOL_DEFAULT && usage & USE_DYNAMIC;
    b->g = gbuf_new(d->v, (size + 19u) & ~3ull, ib ? G_INDEX : G_VERTEX, b->dyn ? G_DYNAMIC : G_DEFAULT, NULL); if (!b->dyn) { b->sys = calloc(1, (size_t)size + 16); b->hi = size; }
    if (!b->g || (!b->dyn && !b->sys)) { if (b->g) gbuf_free(b->g); free(b->sys); free(b); return NOVIDMEM; }
    res_init(&b->r, d, ib ? K_IB : K_VB, com_vtable(ib ? "IDirect3DIndexBuffer9" : "IDirect3DVertexBuffer9", v_buf, COUNT(v_buf)), buf_destroy, true); if (pool == POOL_DEFAULT) res_vol(&b->r); *out = b; return 0;
}
static const u8 *buf_read(Buf *b, bool *mapped) { *mapped = false; if (b->sys) return b->sys; void *p = NULL; if (gfx_map_buf(b->r.dev->g, b->g, 4, false, &p)) { *mapped = true; return p; } return NULL; }

// ======== khai báo đỉnh, shader, state block, query ========
static void plain_destroy(Res *r) { free(r); }
R(de_get) { Decl *e = P(Decl, 0); u32 *n = P(u32, 2); if (n) *n = (u32)e->n; if (arg(c, 1)) memcpy(P(void, 1), e->e, 8 * (size_t)e->n); return 0; }
static const ApiFn v_decl[] = { r_qi, r_add, r_rel, r_dev, de_get };
static u32 decl_new(Dev9 *d, const Elem *e, bool pub, Decl **out) {
    *out = NULL; Decl *o = calloc(1, sizeof *o); if (!o) return E_OUTOFMEMORY; int n = 0;
    for (; n < 65; n++) { o->e[n] = e[n]; if (e[n].stream == 0xff) { o->e[n] = (Elem){ 0xff, 0, 17, 0, 0, 0 }; n++; break; } bool bad = e[n].type >= 17 || e[n].stream >= 16 || e[n].usage > 13 || (e[n].off & 3 && !d->d8) || e[n].method == 1 || e[n].method == 2 || e[n].method > 6; for (int k = 0; k < n && !d->d8; k++) bad |= e[k].usage == e[n].usage && e[k].index == e[n].index;
        if (bad) { free(o); return E_FAIL; } if (e[n].usage == 9) o->rhw = true; }
    o->n = n; res_init(&o->r, d, K_DECL, com_vtable("IDirect3DVertexDeclaration9", v_decl, COUNT(v_decl)), plain_destroy, pub); *out = o; return 0;
}
static u32 decl_size(int type) { static const u8 n[] = { 4, 8, 12, 16, 4, 4, 4, 8, 4, 4, 8, 4, 8, 4, 4, 4, 8, 0 }; return type < 18 ? n[type] : 0; }
static int fvf_decl(u32 f, Elem *e, u32 *stride) { // FVF -> khai báo đỉnh
    int n = 0; u16 off = 0;
#define PUT(t, u, i) do { e[n++] = (Elem){ 0, off, t, 0, u, (u8)(i) }; off = (u16)(off + decl_size(t)); } while (0)
    u32 p = f & 0x400e; int betas = p == 6 ? 1 : p == 8 ? 2 : p == 10 ? 3 : p == 12 ? 4 : p == 14 ? 5 : 0;
    if (p == 4) PUT(3, 9, 0); else if (p == 0x4002) PUT(3, 0, 0); else if (p) PUT(2, 0, 0);
    if (betas) { bool last = f & 0x9000; int w = betas - last; if (w > 0) PUT(w - 1, 1, 0); if (last) PUT(f & 0x8000 ? 4 : 5, 2, 0); }
    if (f & 0x10) PUT(2, 3, 0);
    if (f & 0x20) PUT(0, 4, 0);
    if (f & 0x40) PUT(4, 10, 0);
    if (f & 0x80) PUT(4, 10, 1);
    int tn = (int)(f >> 8 & 15); static const u8 tt[4] = { 1, 2, 3, 0 }; for (int k = 0; k < tn && k < 8; k++) PUT(tt[f >> (16 + 2 * k) & 3], 5, k);
    e[n++] = (Elem){ 0xff, 0, 17, 0, 0, 0 }; *stride = off; return n;
}
static void sh_destroy(Res *r) { Sh *s = (Sh *)r; Dev9 *d = r->dev; for (Var *v = s->list; v;) { Var *n = v->next; if (d->vsv == v || d->psv == v) { if (d->vsv == v) d->vsv = NULL; else d->psv = NULL; d->dirty |= DI_SHADER; } /* biến thể mới có thể nằm đúng địa chỉ cũ */ if (v->g) gshader_free(v->g); free(v); v = n; } free(s->code); free(s); }
R(sh_func) { Sh *s = P(Sh, 0); u32 *n = P(u32, 2); if (!n) return INVALIDCALL; u32 k = (u32)s->n * 4; if (arg(c, 1)) { if (*n < k && s->r.dev->d8) return INVALIDCALL; memcpy(P(void, 1), s->code, *n < k && *n >= 4 ? *n : k); } *n = k; return 0; } // bộ đệm thiếu chỗ: Windows vẫn trả OK
static const ApiFn v_shader[] = { r_qi, r_add, r_rel, r_dev, sh_func };
static size_t sh_len(const u32 *t, bool vs, int *maj) { // độ dài kể cả token kết thúc, 0 nếu hỏng
    if (t[0] >> 16 != (vs ? 0xfffe : 0xffff)) return 0; *maj = (int)(t[0] >> 8 & 255); if (*maj < 1 || *maj > 3) return 0;
    for (size_t k = 1; k < 1u << 20;) { u32 v = t[k], op = v & 0xffff; if (op == 0xffff) return k + 1; if (op == 0xfffe) k += 1 + (v >> 16 & 0x7fff); else if (op == 0xfffd) k++; else if (*maj >= 2) k += 1 + (v >> 24 & 15); else if (op == 81) k += 6; else { k++; while (k < 1u << 20 && t[k] >> 31 && (t[k] & 0xffff) != 0xffff) k++; } }
    return 0;
}
// ps_1_4: thanh ghi t chỉ đọc được bằng texld và texcrd
static bool ps14_ok(const u32 *t, size_t n) {
    for (size_t k = 1; k < n;) {
        u32 v = t[k], op = v & 0xffff; if (op == 0xffff) break; if (op == 0xfffe) { k += 1 + (v >> 16 & 0x7fff); continue; } if (op == 0xfffd) { k++; continue; } if (op == 81) { k += 6; continue; }
        size_t at = ++k; while (k < n && t[k] >> 31) { if (k > at && op != 64 && op != 66 && (t[k] >> 28 & 7) == 3) return false; k++; }
    }
    return true;
}
static u32 sh_new(Dev9 *d, const u32 *code, bool vs, void **out) {
    if (!out || !code) return INVALIDCALL; *out = NULL; int maj; size_t n = sh_len(code, vs, &maj); if (!n || (!vs && code[0] == 0xffff0104u && !ps14_ok(code, n))) return INVALIDCALL; Sh *s = calloc(1, sizeof *s); if (!s || !(s->code = malloc(4 * n))) { free(s); return E_OUTOFMEMORY; }
    memcpy(s->code, code, 4 * n); s->n = n; s->vs = vs; s->maj = maj; memset(s->dcl, 255, sizeof s->dcl);
    if (vs) for (size_t k = 1; k + 2 < n;) { u32 v = code[k], op = v & 0xffff; if (op == 31 && (code[k + 2] >> 28 & 7) == 1 && !(code[k + 2] >> 11 & 3) && (code[k + 2] & 0x7ff) < 16) s->dcl[code[k + 2] & 15] = (u16)((code[k + 1] & 31) | (code[k + 1] >> 16 & 15) << 8); if (op == 0xfffe) k += 1 + (v >> 16 & 0x7fff); else if (op == 0xfffd) k++; else if (maj >= 2) k += 1 + (v >> 24 & 15); else if (op == 81) k += 6; else { k++; while (k < n && code[k] >> 31) k++; } }
    res_init(&s->r, d, vs ? K_VS : K_PS, com_vtable(vs ? "IDirect3DVertexShader9" : "IDirect3DPixelShader9", v_shader, COUNT(v_shader)), sh_destroy, true); *out = s; return 0;
}
R(sb_capture); R(sb_apply);
static const ApiFn v_block[] = { r_qi, r_add, r_rel, r_dev, sb_capture, sb_apply };

// ======== trạng thái ========
#define BIT(a, n) ((a)[(n) >> 5] |= 1u << ((n) & 31))
#define HAS(a, n) ((a)[(n) >> 5] >> ((n) & 31) & 1)
static u32 fbits(float f) { u32 v; memcpy(&v, &f, 4); return v; }
static float bitsf(u32 v) { float f; memcpy(&f, &v, 4); return f; }
static void st_defaults(St *s, bool ds, u32 w, u32 h) {
    static const u16 rs[][2] = { { 8, 3 }, { 9, 2 }, { 14, 1 }, { 16, 1 }, { 19, 2 }, { 20, 1 }, { 22, 3 }, { 23, 4 }, { 25, 8 }, { 53, 1 }, { 54, 1 }, { 55, 1 }, { 56, 8 }, { 136, 1 }, { 137, 1 }, { 141, 1 }, { 142, 1 }, { 145, 1 }, { 146, 2 }, { 161, 1 }, { 168, 15 }, { 171, 1 }, { 172, 3 }, { 173, 1 }, { 186, 1 }, { 187, 1 }, { 188, 1 }, { 189, 8 }, { 190, 15 }, { 191, 15 }, { 192, 15 }, { 207, 2 }, { 208, 1 }, { 209, 1 } };
    memset(s->rs, 0, sizeof s->rs); for (int k = 0; k < COUNT(rs); k++) s->rs[rs[k][0]] = rs[k][1];
    s->rs[7] = ds; s->rs[37] = s->rs[38] = s->rs[154] = s->rs[155] = s->rs[158] = s->rs[166] = s->rs[178] = s->rs[179] = fbits(1); s->rs[166] = fbits(64); s->rs[165] = 0xbaadcafeu; s->rs[182] = fbits(1); s->rs[58] = s->rs[59] = s->rs[60] = s->rs[162] = s->rs[193] = ~0u;
    memset(s->tss, 0, sizeof s->tss); for (u32 k = 0; k < 8; k++) { u32 *t = s->tss[k]; t[1] = k ? 1 : 4; t[2] = 2; t[3] = 1; t[4] = k ? 1 : 2; t[5] = 2; t[6] = 1; t[11] = k; t[26] = t[27] = t[28] = 1; t[25] = t[29] = t[30] = t[31] = 0xbaadcafeu; } // số Windows để sẵn ở trạng thái không có thật
    memset(s->samp, 0, sizeof s->samp); for (int k = 0; k < NTEX; k++) { u32 *t = s->samp[k]; t[1] = t[2] = t[3] = 1; t[5] = t[6] = 1; t[10] = 1; }
    memset(s->vsc, 0, sizeof s->vsc); memset(s->psc, 0, sizeof s->psc); memset(s->vsi, 0, sizeof s->vsi); memset(s->psi, 0, sizeof s->psi); memset(s->vsb, 0, sizeof s->vsb); memset(s->psb, 0, sizeof s->psb);
    for (int k = 0; k < 16; k++) s->freq[k] = 1;
    memset(s->mtl, 0, sizeof s->mtl); s->light_n = 0; memset(s->mat, 0, sizeof s->mat); for (int k = 0; k < NMAT; k++) s->mat[k][0] = s->mat[k][5] = s->mat[k][10] = s->mat[k][15] = 1;
    s->vp[0] = s->vp[1] = 0; s->vp[2] = w; s->vp[3] = h; s->vp[4] = 0; s->vp[5] = fbits(1); s->sc = (Rect){ 0, 0, (i32)w, (i32)h }; memset(s->clip, 0, sizeof s->clip);
}
static void st_unbind(St *s) { for (int k = 0; k < NTEX; k++) set_ref(&s->tex[k], NULL); for (int k = 0; k < 16; k++) set_ref(&s->vb[k], NULL); set_ref(&s->ib, NULL); set_ref(&s->decl, NULL); set_ref(&s->vs, NULL); set_ref(&s->ps, NULL); s->fvf = 0; free(s->light); s->light = NULL; s->light_n = s->light_cap = 0; }
static Light *light_at(St *s, u32 ix, bool make);
static void st_copy(St *d, const St *s, const Mask *m) {
    for (int k = 0; k < NRS; k++) if (HAS(m->rs, k)) d->rs[k] = s->rs[k];
    for (int k = 0; k < 8; k++) if (m->tss[k]) for (int j = 0; j < 33; j++) if (m->tss[k] >> j & 1) d->tss[k][j] = s->tss[k][j];
    for (int k = 0; k < NTEX; k++) { if (m->samp[k]) for (int j = 0; j < 14; j++) if (m->samp[k] >> j & 1) d->samp[k][j] = s->samp[k][j]; if (m->tex >> k & 1) set_ref(&d->tex[k], s->tex[k]); }
    for (int k = 0; k < 256; k++) if (HAS(m->vsc, k)) memcpy(d->vsc[k], s->vsc[k], 16);
    for (int k = 0; k < 224; k++) if (HAS(m->psc, k)) memcpy(d->psc[k], s->psc[k], 16);
    for (int k = 0; k < 16; k++) { if (m->vsi >> k & 1) memcpy(d->vsi[k], s->vsi[k], 16); if (m->psi >> k & 1) memcpy(d->psi[k], s->psi[k], 16); if (m->vsb >> k & 1) d->vsb[k] = s->vsb[k]; if (m->psb >> k & 1) d->psb[k] = s->psb[k];
        if (m->vb >> k & 1) { set_ref(&d->vb[k], s->vb[k]); d->vboff[k] = s->vboff[k]; d->stride[k] = s->stride[k]; } if (m->freq >> k & 1) d->freq[k] = s->freq[k]; }
    if (m->ib) { set_ref(&d->ib, s->ib); d->base8 = s->base8; }
    if (m->decl) { set_ref(&d->decl, s->decl); d->fvf = s->fvf; }
    if (m->vs) { set_ref(&d->vs, s->vs); d->vs8 = s->vs8; }
    if (m->ps) { set_ref(&d->ps, s->ps); d->ps8 = s->ps8; }
    if (m->mtl) memcpy(d->mtl, s->mtl, sizeof d->mtl);
    for (int k = 0; k < NMAT; k++) if (HAS(m->mat, k)) memcpy(d->mat[k], s->mat[k], 64);
    for (int k = 0; k < s->light_n; k++) if (HAS(m->light, k) || HAS(m->light_on, k)) {
        const Light *src = &s->light[k];
        Light *dst = light_at(d, src->index, true);
        if (!dst) continue;
        if (HAS(m->light, k)) { dst->set = src->set; memcpy(dst->raw, src->raw, sizeof dst->raw); }
        if (HAS(m->light_on, k)) dst->on = src->on;
    }
    if (m->vp) memcpy(d->vp, s->vp, sizeof d->vp);
    if (m->sc) d->sc = s->sc;
    for (int k = 0; k < 6; k++) if (m->clip >> k & 1) memcpy(d->clip[k], s->clip[k], 16);
}
static const u8 rs_pixel[] = { 7, 8, 9, 14, 15, 16, 19, 20, 23, 24, 25, 26, 27, 36, 37, 38, 52, 53, 54, 55, 56, 57, 58, 59, 60, 128, 129, 130, 131, 132, 133, 134, 135, 168, 171, 174, 175, 176, 185, 186, 187, 188, 189, 190, 191, 192, 193, 194, 195, 198, 199, 200, 201, 202, 203, 204, 205, 206, 207, 208, 209 };
static const u8 rs_vertex[] = { 22, 28, 34, 35, 36, 37, 38, 48, 139, 137, 140, 141, 142, 143, 145, 146, 147, 148, 151, 152, 154, 155, 156, 157, 158, 159, 160, 161, 162, 163, 166, 167, 170, 172, 173, 178, 179, 180, 181, 182, 183, 184, 136, 9, 29 };
static void mask_type(Mask *m, u32 type, const St *s) { // 1 tất cả, 2 điểm ảnh, 3 đỉnh
    memset(m, 0, sizeof *m); bool all = type == 1, px = all || type == 2, vx = all || type == 3;
    if (all) memset(m->rs, 255, sizeof m->rs);
    if (px) for (int k = 0; k < COUNT(rs_pixel); k++) BIT(m->rs, rs_pixel[k]);
    if (vx) for (int k = 0; k < COUNT(rs_vertex); k++) BIT(m->rs, rs_vertex[k]);
    // Windows bỏ D3DTSS_CONSTANT (32) kể cả với D3DSBT_ALL. D3DSBT_PIXELSTATE
    // lấy cả sampler của tầng đỉnh, nhưng chỉ D3DSBT_ALL lấy D3DSAMP_DMAPOFFSET (13).
    for (int k = 0; k < 8; k++) m->tss[k] = px ? (1ull << 32) - 1 : 1ull << 11 | 1ull << 24;
    for (int k = 0; k < NTEX; k++) m->samp[k] = all ? ~0u : px ? (1u << 13) - 1 : 0;
    if (px) { m->ps = true; memset(m->psc, 255, sizeof m->psc); m->psi = m->psb = 0xffff; }
    if (vx) { m->vs = m->decl = true; memset(m->vsc, 255, sizeof m->vsc); m->vsi = m->vsb = 0xffff; m->freq = 0xffff; for (int k = 0; k < s->light_n; k++) { BIT(m->light, k); BIT(m->light_on, k); } }
    if (all) { m->tex = ~0u; m->vb = 0xffff; m->ib = m->mtl = m->vp = m->sc = true; m->clip = 63; memset(m->mat, 255, sizeof m->mat); }
}
static void block_destroy(Res *r) { Block *b = (Block *)r; st_unbind(&b->st); free(b); }
static Block *block_new(Dev9 *d) { Block *b = calloc(1, sizeof *b); if (b) res_init(&b->r, d, K_SB, com_vtable("IDirect3DStateBlock9", v_block, COUNT(v_block)), block_destroy, true); return b; }
R(sb_capture) {
    Block *b = P(Block, 0); Dev9 *d = b->r.dev; lock(d);
    // Mặt nạ của khối dùng thứ tự ghi đèn. Khi Capture, nguồn là device có thể xếp đèn khác thứ tự.
    Mask m = b->m;
    memset(m.light, 0, sizeof m.light);
    memset(m.light_on, 0, sizeof m.light_on);
    for (int k = 0; k < b->st.light_n; k++) {
        Light *l = light_at(&d->st, b->st.light[k].index, false);
        if (!l) continue;
        if (HAS(b->m.light, k)) BIT(m.light, l - d->st.light);
        if (HAS(b->m.light_on, k)) BIT(m.light_on, l - d->st.light);
    }
    st_copy(&b->st, &d->st, &m); unlock(d); return 0;
}
R(sb_apply) { Block *b = P(Block, 0); Dev9 *d = b->r.dev; lock(d); Mask m = b->m; if (!b->st.decl) m.decl = false; st_copy(&d->st, &b->st, &m); // khai báo đỉnh rỗng lúc ghi thì giữ cái đang có
    d->dirty = DI_ALL; unlock(d); return 0; }

// ======== shader theo trạng thái ========
bool spv_optimize(u32 **code, size_t *words) __attribute__((weak));
bool spv_cache_get(const void *blob, size_t n, u64 salt, Shader *out) __attribute__((weak)); void spv_cache_put(const void *blob, size_t n, u64 salt, const Shader *in) __attribute__((weak)); u64 spv_opts_key(const ShOpts *o) __attribute__((weak));
static bool sm3_build(const u32 *code, size_t n, const ShOpts *o, Shader *x) { // đĩa trước, dịch sau
    u64 salt = spv_opts_key ? spv_opts_key(o) : 0; bool disk = salt && spv_cache_get && spv_cache_put; if (disk) { salt = (salt ^ 0x5356ull) * 1099511628211ull; if (spv_cache_get(code, n * 4, salt, x)) return true; }
    if (!shader_sm3(code, n, o, x)) return false; if (spv_optimize && opt_on(OPT_GPU_SPV)) spv_optimize(&x->code, &x->words); if (disk) spv_cache_put(code, n * 4, salt, x); return true;
}
static void var_fill(Var *v, Dev9 *d, Shader *s, bool ok, int stage) {
    v->bad = !ok; if (!ok) { if (d->shown_err++ < 20) fprintf(stderr, "d3d9: shader hỏng: %s\n", s->err); return; }
    const char *dir = getenv("VIGIL_SPV_DUMP"); if (dir) { static int n; char p[600]; snprintf(p, sizeof p, "%s/d9_%03d_%s.spv", dir, n++, stage == SH_VS ? "vs" : "ps"); FILE *f = fopen(p, "wb"); if (f) { fwrite(s->code, 4, s->words, f); fclose(f); } }
    memcpy(v->in, s->in, sizeof v->in); v->in_n = s->in_n;
    for (int k = 0; k < s->out_n; k++) if (stage == SH_VS) v->out_mask |= 1u << s->out[k].reg; else v->targets |= 1u << s->out[k].index;
    for (int k = 0; k < s->res_n; k++) { const ShRes *r = &s->res[k]; if (r->cls == RES_CBV && r->reg < 3) v->cb[r->reg] = r->size; if (r->cls == RES_SRV && r->reg < NTEX) v->kind[r->reg] = r->dim == DIM_CUBE ? TEX_CUBE : r->dim == DIM_3D ? TEX_3D : TEX_2D; }
    v->g = gshader_new(d->v, s); if (!v->g) v->bad = true; shader_free(s);
}
static Var *sh_var(Dev9 *d, Sh *s, const u32 key[8]) {
    for (Var *v = s->list; v; v = v->next) if (!memcmp(v->key, key, 32)) return v;
    Var *v = calloc(1, sizeof *v); if (!v) return NULL; memcpy(v->key, key, 32); v->uin = key[1]; v->sin = key[2]; ShOpts o = { 0 }; gfx_opts(d->v, &o); memcpy(o.spec, key, 32); if (s->vs) o.point_size = true;
    Shader x; bool ok = sm3_build(s->code, s->n, &o, &x); var_fill(v, d, &x, ok, s->vs ? SH_VS : SH_PS); v->next = s->list; s->list = v; return v;
}
typedef struct { union { FfVs v; FfPs p; } k; u32 spec[8]; bool vs; } FfBuild;

static bool ff_build(Dev *dev, const void *data, Shader *out) {
    const FfBuild *b = data;
    ShOpts o = {0};
    gfx_opts(dev, &o);
    memcpy(o.spec, b->spec, sizeof o.spec);
    if (b->vs) o.point_size = true;
    return b->vs ? ff_vs(&b->k.v, &o, out) : ff_ps(&b->k.p, &o, out);
}

// Giữ giao diện đỉnh và kiểu ảnh trong khóa chung.
static bool ff_uniforms(Dev9 *d, FfBuild *b) {
    if (b->vs) {
        FfVs *v = &b->k.v;
        bool used = v->fog != 0;
        d->ff_vfog = v->fog;
        if (v->fog) v->fog = FOG_VERTEX;
        for (int i = 0; i < 8; i++) {
            d->ff_light[i / 4][i % 4] = v->light[i];
            if (v->lighting && !v->rhw) { v->light[i] = 1; used = true; }
            if (!v->tex[i].used) continue;
            float *q = d->ff_coord[i];
            q[0] = v->tex[i].index; q[1] = v->tex[i].count;
            q[2] = v->tex[i].proj ? q[1] : 0;
            v->tex[i].index = v->tex[i].count = v->tex[i].proj = 0;
            used = true;
        }
        if (!used) return false;
    } else {
        FfPs *p = &b->k.p;
        d->ff_cmp = (float)(b->spec[0] & 15);
        u32 fog = (b->spec[0] >> 4) & 7;
        d->ff_fog = (float)fog;
        b->spec[0] &= ~127u;
        if (fog == FOG_VERTEX) b->spec[0] |= FOG_VERTEX << 4;
        for (int j = 0; j < 8 && p->s[j].cop > 1; j++) {
            const u8 *t = (const u8 *)&p->s[j];
            for (int i = 0; i < 8; i++) d->ff_ops[3*j + i/4][i%4] = t[i];
            d->ff_ops[3*j + 2][0] = p->s[j].temp;
            d->ff_ops[3*j + 2][1] = p->s[j].proj;
            u8 tex = p->s[j].tex;
            memset(&p->s[j], 0, sizeof p->s[j]);
            p->s[j].cop = 2;
            p->s[j].tex = tex;
        }
    }
    b->spec[6] = 1;
    return true;
}

static Var *ff_var(Dev9 *d, bool vs, const void *key, size_t n, const u32 spec[8]) {
    FfBuild common = {0};
    bool share = !spec[6] && opt_on(OPT_GPU_COMMON) && (!d->st.vs || (d->st.decl && d->st.decl->rhw)) && !d->st.ps;
    if (share) {
        common.vs = vs; memcpy(&common.k, key, n); memcpy(common.spec, spec, 32);
        share = ff_uniforms(d, &common);
        if (share) d->dirty |= DI_SYS;
    }
    u64 h = 14695981039346656037ull ^ (u64)share; for (size_t k = 0; k < n; k++) h = (h ^ ((const u8 *)key)[k]) * 1099511628211ull; for (int k = 0; k < 8; k++) h = (h ^ spec[k]) * 1099511628211ull;
    FfVar **t = &(vs ? d->ffvs : d->ffps)[h >> 32 & 63]; for (FfVar *v = *t; v; v = v->next) if (v->hash == h && !memcmp(&v->k, key, n) && !memcmp(v->spec, spec, 32)) return &v->var;
    FfVar *v = calloc(1, sizeof *v); if (!v) return NULL; v->hash = h; memcpy(&v->k, key, n); memcpy(v->spec, spec, 32); v->var.uin = spec[1]; v->var.sin = spec[2]; ShOpts o = { 0 }; gfx_opts(d->v, &o); memcpy(o.spec, spec, 32); if (vs) o.point_size = true;
    if (share) {
        Var *base = ff_var(d, vs, &common.k, n, common.spec);
        if (base && !base->bad) {
            FfBuild b = { .vs = vs };
            memcpy(&b.k, key, n); memcpy(b.spec, spec, 32);
            GShader *alias = gshader_variant(base->g, ff_build, &b, sizeof b);
            if (alias) {
                v->var = *base; v->var.g = alias;
                v->next = *t; *t = v;
                return &v->var;
            }
        }
    }
    Shader x; bool ok = vs ? ff_vs(&v->k.v, &o, &x) : ff_ps(&v->k.p, &o, &x); if (ok && spv_optimize && opt_on(OPT_GPU_SPV)) spv_optimize(&x.code, &x.words); var_fill(&v->var, d, &x, ok, vs ? SH_VS : SH_PS); v->next = *t; *t = v; return &v->var;
}

// ---- ma trận: vector hàng nhân bên trái như D3D9 ----
static void mmul(float o[16], const float a[16], const float b[16]) { float t[16]; for (int r = 0; r < 4; r++) for (int k = 0; k < 4; k++) t[4 * r + k] = a[4 * r] * b[k] + a[4 * r + 1] * b[4 + k] + a[4 * r + 2] * b[8 + k] + a[4 * r + 3] * b[12 + k]; memcpy(o, t, 64); }
static bool minv(float o[16], const float m[16]) {
    double a[4][8]; for (int r = 0; r < 4; r++) for (int k = 0; k < 4; k++) { a[r][k] = (double)m[4 * r + k]; a[r][k + 4] = r == k; }
    for (int k = 0; k < 4; k++) { int p = k; for (int r = k + 1; r < 4; r++) if (fabs(a[r][k]) > fabs(a[p][k])) p = r; if (fabs(a[p][k]) < 1e-30) return false; if (p != k) for (int j = 0; j < 8; j++) { double t = a[k][j]; a[k][j] = a[p][j]; a[p][j] = t; }
        double q = 1 / a[k][k]; for (int j = 0; j < 8; j++) a[k][j] *= q; for (int r = 0; r < 4; r++) if (r != k) { double f = a[r][k]; if (f != 0) for (int j = 0; j < 8; j++) a[r][j] -= f * a[k][j]; } }
    for (int r = 0; r < 4; r++) for (int k = 0; k < 4; k++) o[4 * r + k] = (float)a[r][k + 4];
    return true;
}
static void color4(float o[4], u32 c) { o[0] = (float)(c >> 16 & 255) / 255; o[1] = (float)(c >> 8 & 255) / 255; o[2] = (float)(c & 255) / 255; o[3] = (float)(c >> 24) / 255; }
static void cb_put(Dev9 *d, GBuf **b, int stage, u32 slot, const void *p, u32 n, u32 cap) {
    if (!*b) *b = gbuf_new(d->v, cap, G_CONST, G_DYNAMIC, NULL); void *q = NULL; if (*b && gfx_map_buf(d->g, *b, 3, false, &q) && q) { memcpy(q, p, n < cap ? n : cap); gfx_unmap_buf(d->g, *b); } if (*b) gfx_cbuf(d->g, stage, slot, *b, 0, cap);
}
static void ff_fill(St *s, float o[][4]) { // mọi hằng số của tầng đỉnh cố định
    const float *view = s->mat[0]; u32 *rs = s->rs;
    int nmat = opt_on(OPT_GPU_DEDUP) && !(rs[151] >= 1 && rs[151] <= 3) && !rs[167] ? 1 : 4; // không trộn đỉnh thì chỉ một ma trận thế giới được đọc
    if (rs[167]) nmat=FFV_COUNT;
    for (int k = 0; k < nmat; k++) {
        float wv[16], m[9]; mmul(wv, s->mat[10 + k], view); if (k<4) memcpy(o[FFV_WV + 4 * k], wv, 64);
#define W(r, q) wv[4 * (r) + (q)]
        m[0] = W(1, 1) * W(2, 2) - W(1, 2) * W(2, 1); m[1] = W(1, 2) * W(2, 0) - W(1, 0) * W(2, 2); m[2] = W(1, 0) * W(2, 1) - W(1, 1) * W(2, 0); m[3] = W(2, 1) * W(0, 2) - W(2, 2) * W(0, 1); m[4] = W(2, 2) * W(0, 0) - W(2, 0) * W(0, 2); m[5] = W(2, 0) * W(0, 1) - W(2, 1) * W(0, 0); m[6] = W(0, 1) * W(1, 2) - W(0, 2) * W(1, 1); m[7] = W(0, 2) * W(1, 0) - W(0, 0) * W(1, 2); m[8] = W(0, 0) * W(1, 1) - W(0, 1) * W(1, 0);
        float det = W(0, 0) * m[0] + W(0, 1) * m[1] + W(0, 2) * m[2], q = det != 0 ? 1 / det : 1; for (int r = 0; r < 3; r++) for (int j = 0; j < 3; j++) {
            float v=m[3*r+j]*q;
            if (k<4) o[FFV_NRM+3*k+r][j]=v;
            if (rs[167]) o[FFV_PALETTE+7*k+4+r][j]=v;
        }
        if (rs[167]) memcpy(o[FFV_PALETTE+7*k],wv,64); // nghịch đảo chuyển vị
    }
    memcpy(o[FFV_PROJ], s->mat[1], 64);
    for (int k = 0; k < 8; k++) { // tọa độ 2D trong ma trận 3x3: phần dời nằm ở hàng 3
        memcpy(o[FFV_TEX + 4 * k], s->mat[2 + k], 64); u32 gen = s->tss[k][11] >> 16; if (gen) continue; int comps = 2; const Decl *de = s->decl; u32 ix = s->tss[k][11] & 7; if (de) for (int j = 0; j < de->n - 1; j++) if (de->e[j].usage == 5 && de->e[j].index == ix) { int t = de->e[j].type; comps = t < 4 ? t + 1 : t == 6 || t == 9 || t == 11 || t == 15 ? 2 : 4; }
        if (comps < 3) { memcpy(o[FFV_TEX + 4 * k + 3], s->mat[2 + k] + 8, 16); memset(o[FFV_TEX + 4 * k + 2], 0, 16); if (comps == 1) { memcpy(o[FFV_TEX + 4 * k + 3], s->mat[2 + k] + 4, 16); memset(o[FFV_TEX + 4 * k + 1], 0, 16); } } // đỉnh thiếu z thì w = 1 đứng thay
    }
    color4(o[FFV_AMB], rs[139]); memcpy(o[FFV_MDIFF], s->mtl, 16); memcpy(o[FFV_MAMB], s->mtl + 4, 16); memcpy(o[FFV_MSPEC], s->mtl + 8, 16); memcpy(o[FFV_MEMIS], s->mtl + 12, 16); o[FFV_MPOW][0] = s->mtl[16];
    float a = bitsf(rs[36]), b = bitsf(rs[37]); o[FFV_FOG][0] = a; o[FFV_FOG][1] = b; o[FFV_FOG][2] = bitsf(rs[38]); o[FFV_FOG][3] = b != a ? 1 / (b - a) : 0;
    float w = s->vp[2] ? (float)s->vp[2] : 1, h = s->vp[3] ? (float)s->vp[3] : 1; o[FFV_RHW][0] = 2 / w; o[FFV_RHW][1] = -2 / h; o[FFV_RHW][2] = -1 - 2 * (float)s->vp[0] / w; o[FFV_RHW][3] = 1 + 2 * (float)s->vp[1] / h;
    int n = 0; for (int k = 0; k < s->light_n && n < 8; k++) if (s->light[k].on) {
        const float *l = (const float *)s->light[k].raw; float (*q)[4] = o + FFV_LIGHT + 7 * n++; memcpy(q[0], l + 1, 16); memcpy(q[1], l + 5, 16); memcpy(q[2], l + 9, 16);
        for (int j = 0; j < 3; j++) { q[3][j] = l[13] * view[j] + l[14] * view[4 + j] + l[15] * view[8 + j] + view[12 + j]; q[4][j] = l[16] * view[j] + l[17] * view[4 + j] + l[18] * view[8 + j]; }
        q[3][3] = l[19]; q[4][3] = l[20]; q[5][0] = l[21]; q[5][1] = l[22]; q[5][2] = l[23]; q[6][0] = cosf(l[24] / 2); q[6][1] = cosf(l[25] / 2); q[6][2] = q[6][0] > q[6][1] ? 1 / (q[6][0] - q[6][1]) : 1e9f;
    }
}
static void ff_consts(Dev9 *d) {
    float (*o)[4]=calloc(FFV_N,16); if (!o) return;
    ff_fill(&d->st,o);
    cb_put(d, &d->cbff, SH_VS, CB_F, o, FFV_N * 16, FFV_N * 16); free(o);
}
static bool shadow_tex(const Tex *t) { return t && t->f->depth && !t->raw_depth; }
static int tex_kind(const Tex *t) { return !t || !t->g ? TEX_NONE : t->cube ? TEX_CUBE : t->vol ? TEX_3D : TEX_2D; }
static u32 elem_kind(Dev9 *d, int type) { static int bgra = -1; if (bgra < 0) { VkFormatProperties2 p = { .sType = VK_STRUCTURE_TYPE_FORMAT_PROPERTIES_2 }; d->v->vkGetPhysicalDeviceFormatProperties2(d->v->phys, F_(B8G8R8A8_UNORM), &p); bgra = !!(p.formatProperties.bufferFeatures & VK_FORMAT_FEATURE_VERTEX_BUFFER_BIT); } return type == 5 || type == 13 ? 1 : type == 6 || type == 7 ? 2 : type == 4 && !bgra ? 3 : 0; }
static const Elem *decl_get(const Decl *de, u32 usage, u32 index) { if (de) for (int k = 0; k < de->n - 1; k++) { u32 u = de->e[k].usage; if ((u == usage || (u == 9 && usage == 0)) && de->e[k].index == index) return &de->e[k]; } return NULL; }
static const u8 ff_usage[FFL_FOG + 1][2] = { { 0, 0 }, { 1, 0 }, { 2, 0 }, { 3, 0 }, { 4, 0 }, { 10, 0 }, { 10, 1 }, { 5, 0 }, { 5, 1 }, { 5, 2 }, { 5, 3 }, { 5, 4 }, { 5, 5 }, { 5, 6 }, { 5, 7 }, { 11, 0 } };
static int clip_count(u32 m) { int n = 0; for (int k = 0; k < 6; k++) n += m >> k & 1; return n; }
static bool pick_consts(Dev9 *d, Var *v, bool ffv);
static bool pick_shaders(Dev9 *d, bool points) {
    if (opt_on(OPT_GPU_DEDUP) && !(d->dirty & DI_SHADER) && d->vsv && d->psv && !d->vsv->bad && !d->psv->bad) return pick_consts(d, d->vsv, !d->st.vs || (d->st.decl && d->st.decl->rhw));
    St *s = &d->st; u32 *rs = s->rs, vk[8] = { 0 }, pk[8] = { 0 }; bool rhw = s->decl && s->decl->rhw, ffv = !s->vs || rhw, sm3ps = s->ps && s->ps->maj >= 3; int clips = rhw ? 0 : clip_count(rs[152]);
    bool sprite = points && rs[156], flat = rs[9] == 1; u32 fog = 0, vfog = 0;
    if (rs[28] && !sm3ps) { if (rs[35]) fog = rs[35] == 1 ? FOG_EXP : rs[35] == 2 ? FOG_EXP2 : FOG_LINEAR; else { fog = FOG_VERTEX; vfog = rs[140] == 0 || rhw ? FOG_VERTEX : rs[140] == 1 ? FOG_EXP : rs[140] == 2 ? FOG_EXP2 : FOG_LINEAR; } }
    vk[0] = (u32)clips | (u32)flat << 8 | (points && rs[157] ? 1u << 11 : 0); Var *v;
    int stages = 0; if (!s->ps) for (; stages < 8 && s->tss[stages][1] > 1; stages++) { // tầng đòi texture mà không có ảnh: dừng chuỗi tại đó
        static const u8 uses[27] = { 0, 0, 2, 4, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 6, 7, 7 }; const u32 *t = s->tss[stages]; u32 use = t[1] < 27 ? uses[t[1]] : 6;
        if (!s->tex[stages] && (((use & 2) && (t[2] & 15) == 2) || ((use & 4) && (t[3] & 15) == 2) || ((use & 1) && (t[26] & 15) == 2))) break;
    }
    if (ffv) {
        FfVs k; memset(&k, 0, sizeof k); k.rhw = rhw; k.fog = (u8)vfog; k.range_fog = rs[48] != 0;
        for (int j = 0; j <= FFL_FOG; j++) { const Elem *e = decl_get(s->decl, ff_usage[j][0], ff_usage[j][1]); if (!e) continue; k.has |= 1u << j; u32 q = elem_kind(d, e->type); if (q) vk[q] |= 1u << j; }
        if (!rhw) {
            const Elem *indices=decl_get(s->decl,2,0);
            if (indices && rs[167] && ((rs[151]>=1 && rs[151]<=3) || rs[151]==256))
                k.indexed=(indices->type==4 || indices->type==8)?2:1;
            k.weights = rs[151] == 1 ? 1 : rs[151] == 2 ? 2 : rs[151] == 3 ? 3 : 0; k.lighting = rs[137] != 0; k.normalize = rs[143] != 0; k.local_viewer = rs[142] != 0; k.specular = rs[29] != 0;
            if (rs[141]) { k.src_diff = (u8)(rs[145] & 3); k.src_spec = (u8)(rs[146] & 3); k.src_amb = (u8)(rs[147] & 3); k.src_emis = (u8)(rs[148] & 3); }
            if (k.lighting) { int n = 0; for (int j = 0; j < s->light_n && n < 8; j++) if (s->light[j].on) { u32 t; memcpy(&t, s->light[j].raw, 4); k.light[n++] = t >= 1 && t <= 3 ? (u8)t : 3; } } else k.specular = 0;
        }
        for (int j = 0; j < 8; j++) { if (s->ps ? !(k.has >> (FFL_TEX + j) & 1) && !(s->tss[j][11] >> 16) : j >= stages || !s->tex[j]) continue; u32 ci = s->tss[j][11], tf = s->tss[j][24]; k.tex[j].used = 1; k.tex[j].index = (u8)(ci & 7); k.tex[j].gen = rhw ? 0 : (u8)(ci >> 16 & 7); k.tex[j].count = (u8)(tf & 7); k.tex[j].proj = tf >> 8 & 1; }
        v = ff_var(d, true, &k, sizeof k, vk);
    } else {
        for (int j = 0; j < 16; j++) if (s->vs->dcl[j] != 0xffff) { const Elem *e = decl_get(s->decl, s->vs->dcl[j] & 255, s->vs->dcl[j] >> 8); if (!e) continue; u32 q = elem_kind(d, e->type); if (q) vk[q] |= 1u << j; }
        v = sh_var(d, s->vs, vk);
    }
    if (!v || v->bad) return false;
    u32 cmp = rs[15] ? rs[25] & 15 : 0; if (cmp == 8) cmp = 0; const float *pj = s->mat[1]; bool wfog = !(pj[3] == 0 && pj[7] == 0 && pj[11] == 0 && pj[15] == 1);
    pk[0] = cmp | fog << 4 | (u32)flat << 8 | (u32)sprite << 9 | (u32)wfog << 10; pk[4] = v->out_mask; for (int j = 0; j < 16; j++) if (shadow_tex(s->tex[j])) pk[2] |= 1u << j;
    Var *p;
    if (s->ps) {
        if (s->ps->maj < 2) for (int j = 0; j < 8; j++) { int t = tex_kind(s->tex[j]); pk[1] |= (u32)(t > 1 ? t - 1 : 0) << (2 * j); if (s->tss[j][24] & 256) pk[3] |= (s->tss[j][24] & 7 ? s->tss[j][24] & 7 : 4) << (3 * j); }
        p = sh_var(d, s->ps, pk);
    } else {
        FfPs k; memset(&k, 0, sizeof k); k.specular = rs[29] != 0;
        for (int j = 0; j < stages; j++) { const u32 *t = s->tss[j]; k.s[j].cop = (u8)t[1]; k.s[j].ca0 = (u8)t[26]; k.s[j].ca1 = (u8)t[2]; k.s[j].ca2 = (u8)t[3]; k.s[j].aop = (u8)t[4]; k.s[j].aa0 = (u8)t[27]; k.s[j].aa1 = (u8)t[5]; k.s[j].aa2 = (u8)t[6]; k.s[j].temp = t[28] == 5; k.s[j].tex = (u8)tex_kind(s->tex[j]); k.s[j].proj = t[24] >> 8 & 1; }
        p = ff_var(d, false, &k, sizeof k, pk);
    }
    if (!p || p->bad) return false;
    if (v != d->vsv) { gfx_shader(d->g, SH_VS, v->g); d->vsv = v; d->dirty |= DI_INPUT | DI_VSC | DI_VSIB | DI_SYS | DI_TEX | (ffv ? DI_FF : 0); }
    if (p != d->psv) { gfx_shader(d->g, SH_PS, p->g); if (!d->psv || d->psv->targets != p->targets) d->dirty |= DI_BLEND; d->psv = p; d->dirty |= DI_PSC | DI_PSIB | DI_SYS | DI_TEX; }
    d->tex_all = true; return pick_consts(d, v, ffv);
}
static bool pick_consts(Dev9 *d, Var *v, bool ffv) {
    St *s = &d->st; if (ffv && d->dirty & (DI_FF | DI_VSC)) ff_consts(d);
    else if (!ffv && d->dirty & DI_VSC && v->cb[CB_F]) { u32 n = v->cb[CB_F] > 256 ? 256 : v->cb[CB_F]; cb_put(d, &d->cbv[CB_F], SH_VS, CB_F, s->vsc, n * 16, 4096); }
    return true;
}
static void put_consts(Dev9 *d, bool points) {
    St *s = &d->st; Var *v = d->vsv, *p = d->psv; u32 *rs = s->rs;
    if (d->dirty & DI_VSIB && v->cb[CB_IB]) { u32 q[80]; memcpy(q, s->vsi, 256); memcpy(q + 64, s->vsb, 64); cb_put(d, &d->cbv[CB_IB], SH_VS, CB_IB, q, 320, 320); }
    if (d->dirty & DI_PSIB && p->cb[CB_IB]) { u32 q[80]; memcpy(q, s->psi, 256); memcpy(q + 64, s->psb, 64); cb_put(d, &d->cbp[CB_IB], SH_PS, CB_IB, q, 320, 320); }
    if (d->dirty & DI_PSC && p->cb[CB_F]) { u32 n = p->cb[CB_F] > 224 ? 224 : p->cb[CB_F]; cb_put(d, &d->cbp[CB_F], SH_PS, CB_F, s->psc, n * 16, 4096); }
    if (!(d->dirty & (DI_SYS | DI_FF | DI_VP))) return;
    if (v->cb[CB_SYS]) {
        float q[FFV_SYS][4]; memset(q, 0, sizeof q); q[SYSV_HALF][0] = 1.f / (float)(s->vp[2] ? s->vp[2] : 1); q[SYSV_HALF][1] = -1.f / (float)(s->vp[3] ? s->vp[3] : 1); (void)points;
        q[SYSV_POINT][0] = bitsf(rs[154]); q[SYSV_POINT][1] = fmaxf(bitsf(rs[155]), 1); q[SYSV_POINT][2] = fminf(fmaxf(bitsf(rs[166]), 1), d->v->props.limits.pointSizeRange[1]); for (int k = 0; k < 3; k++) q[SYSV_SCALE][k] = bitsf(rs[158 + k]); q[SYSV_SCALE][3] = (float)s->vp[3];
        int n = 0; float inv[16]; bool ff = !s->vs, have = false; if (ff && rs[152]) { float vp[16]; mmul(vp, s->mat[0], s->mat[1]); have = minv(inv, vp); }
        for (int k = 0; k < 6; k++) if (rs[152] >> k & 1) { if (have) { for (int r = 0; r < 4; r++) q[SYSV_CLIP + n][r] = inv[4 * r] * s->clip[k][0] + inv[4 * r + 1] * s->clip[k][1] + inv[4 * r + 2] * s->clip[k][2] + inv[4 * r + 3] * s->clip[k][3]; } else memcpy(q[SYSV_CLIP + n], s->clip[k], 16); n++; }
        if (v->cb[CB_SYS] == FFV_SYS) {
            memcpy(q + FFV_TYPES, d->ff_light, sizeof d->ff_light);
            memcpy(q + FFV_COORD, d->ff_coord, sizeof d->ff_coord);
            q[FFV_COORD][3] = d->ff_vfog;
        }
        cb_put(d, &d->cbv[CB_SYS], SH_VS, CB_SYS, q, sizeof q, sizeof q);
    }
    if (p->cb[CB_SYS]) {
        float q[FFP_SYS][4]; memset(q, 0, sizeof q); color4(q[SYSP_FOG], rs[34]); q[SYSP_FOG][3] = (float)(rs[24] & 255); float a = bitsf(rs[36]), b = bitsf(rs[37]); q[SYSP_FOGP][0] = a; q[SYSP_FOGP][1] = b; q[SYSP_FOGP][2] = bitsf(rs[38]); q[SYSP_FOGP][3] = b != a ? 1 / (b - a) : 0; color4(q[SYSP_FACTOR], rs[60]);
        for (int k = 0; k < 8; k++) { for (int j = 0; j < 4; j++) q[SYSP_BUMP + k][j] = bitsf(s->tss[k][7 + j]); q[SYSP_LUM + k][0] = bitsf(s->tss[k][22]); q[SYSP_LUM + k][1] = bitsf(s->tss[k][23]); color4(q[SYSP_CONST + k], s->tss[k][32]); }
        if (p->cb[CB_SYS] == FFP_SYS) {
            memcpy(q + FFP_OP, d->ff_ops, sizeof d->ff_ops);
            q[FFP_FLAGS][0] = d->ff_cmp; q[FFP_FLAGS][1] = d->ff_fog;
        }
        cb_put(d, &d->cbp[CB_SYS], SH_PS, CB_SYS, q, sizeof q, sizeof q);
    }
}
static VkSamplerAddressMode addr(u32 a) { return a == 2 ? VK_SAMPLER_ADDRESS_MODE_MIRRORED_REPEAT : a == 3 ? VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE : a == 4 ? VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_BORDER : a == 5 ? VK_SAMPLER_ADDRESS_MODE_MIRROR_CLAMP_TO_EDGE : VK_SAMPLER_ADDRESS_MODE_REPEAT; }
static GSamp *samp_get(Dev9 *d, const u32 *q, u32 lod, bool cmp) {
    u32 k[13] = { q[1], q[2], q[3], q[4], q[5], q[6], q[7], q[8], q[9] > lod ? q[9] : lod, q[10], cmp }; if (k[0] != 4 && k[1] != 4 && k[2] != 4) k[3] = 0;
    u32 h = 0; for (int j = 0; j < 13; j++) h = (h ^ k[j]) * 16777619u; SampC **t = &d->samps[h >> 24 & 63]; for (SampC *c = *t; c; c = c->next) if (!memcmp(c->key, k, sizeof k)) return c->g;
    SampC *c = calloc(1, sizeof *c); if (!c) return NULL; memcpy(c->key, k, sizeof k); float bias = bitsf(q[8]), mx = d->v->props.limits.maxSamplerLodBias, bc[4]; if (!(bias > -mx)) bias = -mx; if (bias > mx) bias = mx; color4(bc, q[4]);
    bool an = (q[6] == 3 || q[5] == 3) && d->v->f.samplerAnisotropy && q[10] > 1; float base = (float)k[8];
    VkSamplerCreateInfo i = { .sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO, .magFilter = q[5] >= 2 ? VK_FILTER_LINEAR : VK_FILTER_NEAREST, .minFilter = q[6] >= 2 ? VK_FILTER_LINEAR : VK_FILTER_NEAREST, .mipmapMode = q[7] >= 2 ? VK_SAMPLER_MIPMAP_MODE_LINEAR : VK_SAMPLER_MIPMAP_MODE_NEAREST,
        .addressModeU = addr(q[1]), .addressModeV = addr(q[2]), .addressModeW = addr(q[3]), .mipLodBias = bias, .anisotropyEnable = an, .maxAnisotropy = an ? fminf((float)q[10], d->v->props.limits.maxSamplerAnisotropy) : 1, .compareEnable = cmp, .compareOp = VK_COMPARE_OP_LESS_OR_EQUAL, .minLod = base, .maxLod = q[7] ? VK_LOD_CLAMP_NONE : base + .25f }; // không lọc mip: 0.25 để vẫn phân biệt được phóng to với thu nhỏ
    c->g = gsamp_new(d->v, &i, bc); c->next = *t; *t = c; return c->g;
}
static GView *dummy(Dev9 *d, int kind) { // ảnh đen thay cho chỗ chưa gắn texture
    int k = kind == TEX_CUBE ? 1 : kind == TEX_3D ? 2 : 0; if (d->dummyv[k]) return d->dummyv[k];
    static const u32 px = 0xff000000u; GInit in[6]; for (int j = 0; j < 6; j++) in[j] = (GInit){ &px, 4, 4 }; GTexDesc q = { 1, 1, 1, k == 1 ? 6 : 1, 1, 1, k == 2 ? 3 : 2, F_(B8G8R8A8_UNORM), G_SRV | (k == 1 ? (u32)G_CUBE : 0), G_DEFAULT }; d->dummy[k] = gtex_new(d->v, &q, in); if (!d->dummy[k]) return NULL;
    GViewDesc v = { .tex = d->dummy[k], .type = k == 1 ? VK_IMAGE_VIEW_TYPE_CUBE : k == 2 ? VK_IMAGE_VIEW_TYPE_3D : VK_IMAGE_VIEW_TYPE_2D, .fmt = q.fmt, .mips = 1, .layers = q.layers }; return d->dummyv[k] = gview_new(d->v, &v, G_SRV);
}
static void put_textures(Dev9 *d) {
    St *s = &d->st; bool part = d->dirty >> 31 == 0 && !(d->dirty & DI_SHADER) && d->tex_new && !d->tex_all && opt_on(OPT_GPU_DEDUP);
    for (int k = 0; k < NTEX; k++) {
        bool vs = k > 16; if (k == 16) continue; if (part && !(d->tex_new >> k & 1) && !(s->tex[k] && (s->tex[k]->any_dirty || s->tex[k]->mips_dirty))) continue; Var *v = vs ? d->vsv : d->psv; int slot = vs ? k - 17 : k, want = v->kind[slot]; Tex *t = s->tex[k]; if (t) { tex_flush(t); if (t->mips_dirty) tex_mips(t); } if (!want) continue;
        bool ok = tex_kind(t) == want; GView *g = ok ? tex_srv(t, s->samp[k][11] & 1) : dummy(d, want); int stage = vs ? SH_VS : SH_PS; gfx_srv(d->g, stage, (u32)slot, g); gfx_sampler(d->g, stage, (u32)slot, samp_get(d, s->samp[k], t && t->pool == POOL_MANAGED ? t->lod : 0, !vs && shadow_tex(t)));
    }
}
static VkFormat elem_fmt(Dev9 *d, int t) { static const VkFormat f[] = { F_(R32_SFLOAT), F_(R32G32_SFLOAT), F_(R32G32B32_SFLOAT), F_(R32G32B32A32_SFLOAT), F_(B8G8R8A8_UNORM), F_(R8G8B8A8_UINT), F_(R16G16_SINT), F_(R16G16B16A16_SINT), F_(R8G8B8A8_UNORM), F_(R16G16_SNORM), F_(R16G16B16A16_SNORM), F_(R16G16_UNORM), F_(R16G16B16A16_UNORM), F_(A2B10G10R10_UINT_PACK32), F_(A2B10G10R10_SNORM_PACK32), F_(R16G16_SFLOAT), F_(R16G16B16A16_SFLOAT) }; return t == 4 && elem_kind(d, 4) ? F_(R8G8B8A8_UNORM) : t < 17 ? f[t] : F_(R32_SFLOAT); }
static void put_input(Dev9 *d) {
    St *s = &d->st; Var *v = d->vsv; GAttr a[32] = { { 0 } }; int n = 0; bool zero = false;
    for (int k = 0; k < v->in_n; k++) {
        const ShElem *i = &v->in[k]; const Elem *e = decl_get(s->decl, i->stream == 9 ? 0 : i->stream, i->index); bool have = e && (e->stream == 0 && d->vb0_up ? true : s->vb[e->stream] != NULL);
        if (have) { u32 fr = e->stream ? s->freq[e->stream] : 0; bool inst = fr >> 31 == 0 && fr >> 30 & 2; inst = (fr & 0xc0000000u) == 0x80000000u; u32 st = fr & 0x3fffffff; a[n++] = (GAttr){ i->reg, e->stream, e->off, elem_fmt(d, e->type), inst, inst ? st ? st : 1 : 0 }; }
        else { bool un = v->uin >> i->reg & 1, si = v->sin >> i->reg & 1; a[n++] = (GAttr){ i->reg, 16, 0, un ? F_(R8G8B8A8_UINT) : si ? F_(R16G16B16A16_SINT) : F_(R32G32B32A32_SFLOAT), true, 1 }; /* đầu vào thiếu: 0, 0, 0, 0 */ zero = true; }
    }
    gfx_input(d->g, a, n);
    if (zero) { if (!d->zero) { static const u8 z[64]; d->zero = gbuf_new(d->v, 64, G_VERTEX, G_DEFAULT, z); } gfx_vbuf(d->g, 16, d->zero, 0, 0); }
}
static void put_targets(Dev9 *d) {
    GView *v[4]; int n = 0; bool srgb = d->st.rs[194]; for (int k = 0; k < 4; k++) { v[k] = d->rt[k] ? surf_rtv(d->rt[k], srgb) : NULL; if (v[k]) n = k + 1; }
    gfx_targets(d->g, v, n, d->ds ? surf_dsv(d->ds) : NULL);
}
static u8 blend_f(u32 b, bool noalpha) { static const u8 f[] = { 1, 0, 1, VK_BLEND_FACTOR_SRC_COLOR, VK_BLEND_FACTOR_ONE_MINUS_SRC_COLOR, VK_BLEND_FACTOR_SRC_ALPHA, VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA, VK_BLEND_FACTOR_DST_ALPHA, VK_BLEND_FACTOR_ONE_MINUS_DST_ALPHA, VK_BLEND_FACTOR_DST_COLOR, VK_BLEND_FACTOR_ONE_MINUS_DST_COLOR, VK_BLEND_FACTOR_SRC_ALPHA_SATURATE, VK_BLEND_FACTOR_SRC_ALPHA, VK_BLEND_FACTOR_ONE_MINUS_SRC_ALPHA, VK_BLEND_FACTOR_CONSTANT_COLOR, VK_BLEND_FACTOR_ONE_MINUS_CONSTANT_COLOR }; if (noalpha && b == 7) return VK_BLEND_FACTOR_ONE; if (noalpha && b == 8) return VK_BLEND_FACTOR_ZERO; return b < 16 ? f[b] : 1; }
static u8 blend_op(u32 o) { static const u8 f[] = { 0, VK_BLEND_OP_ADD, VK_BLEND_OP_SUBTRACT, VK_BLEND_OP_REVERSE_SUBTRACT, VK_BLEND_OP_MIN, VK_BLEND_OP_MAX }; return o < 6 ? f[o] : 0; }
static u8 st_op(u32 o) { return o >= 1 && o <= 8 ? (u8)(o - 1) : 0; }
static u8 cmp_op(u32 o) { return o >= 1 && o <= 8 ? (u8)(o - 1) : 7; }
static void put_output(Dev9 *d, bool rhw) {
    St *s = &d->st; u32 *rs = s->rs;
    if (d->dirty & DI_RT) put_targets(d);
    if (d->dirty & DI_BLEND) {
        GBlend b = { .sample_mask = d->rt[0] && d->rt[0]->t->ms > 1 ? rs[162] : ~0u, .independent = true }; static const u8 cw[4] = { 168, 190, 191, 192 };
        for (int k = 0; k < 4; k++) {
            u32 f = d->rt[k] ? d->rt[k]->t->f->d3d : 0; bool na = f == 22 || f == 33 || f == 24 || f == 23; u32 sc = rs[19], dc = rs[20], sa = rs[207], da = rs[208]; if (sc == 12) { sc = 5; dc = 6; } if (sc == 13) { sc = 6; dc = 5; } if (!rs[206]) { sa = sc; da = dc; }
            b.rt[k].on = rs[27] != 0 && d->rt[k]; b.rt[k].src = blend_f(sc, na); b.rt[k].dst = blend_f(dc, na); b.rt[k].op = blend_op(rs[171]); b.rt[k].srca = blend_f(sa, na); b.rt[k].dsta = blend_f(da, na); b.rt[k].opa = blend_op(rs[206] ? rs[209] : rs[171]); b.rt[k].mask = d->psv->targets >> k & 1 ? rs[cw[k]] & 15 : 0;
        }
        gfx_blend(d->g, &b); float c[4]; color4(c, rs[193]); gfx_blend_color(d->g, c);
    }
    if (d->dirty & (DI_DEPTH | DI_RT)) {
        GDepth z = { .test = d->ds && rs[7], .write = d->ds && rs[7] && rs[14], .stencil = d->ds && rs[52], .cmp = cmp_op(rs[23]), .rmask = (u8)rs[58], .wmask = (u8)rs[59] };
        z.front.fail = st_op(rs[53]); z.front.zfail = st_op(rs[54]); z.front.pass = st_op(rs[55]); z.front.cmp = cmp_op(rs[56]); z.back = z.front; if (rs[185]) { z.back.fail = st_op(rs[186]); z.back.zfail = st_op(rs[187]); z.back.pass = st_op(rs[188]); z.back.cmp = cmp_op(rs[189]); }
        gfx_depth(d->g, &z); gfx_stencil_ref(d->g, rs[57] & 255);
    }
    u32 also = opt_on(OPT_GPU_DEDUP) ? 0u : (u32)DI_INPUT; if (d->dirty & (DI_RASTER | DI_RT | also)) {
        float unit = d->ds && d->ds->t->vk == F_(D16_UNORM) ? 65536.f : d->ds && d->ds->t->vk != F_(D24_UNORM_S8_UINT) ? 8388608.f : 16777216.f, db = bitsf(rs[195]) * unit;
        GRaster r = { .cull = rs[22] == 2 ? VK_CULL_MODE_FRONT_BIT : rs[22] == 3 ? VK_CULL_MODE_BACK_BIT : 0, .wire = rs[8] == 2, .depth_clip = !rhw, .scissor = rs[174] != 0, .msaa = rs[161] != 0, .line_aa = rs[176] != 0, .bias = db > 2e9f ? 2000000000 : db < -2e9f ? -2000000000 : (i32)lrintf(db), .bias_slope = bitsf(rs[175]) };
        gfx_raster(d->g, &r);
    }
    if (d->dirty & (DI_VP | DI_RT | also)) {
        VkViewport v = { (float)s->vp[0], (float)s->vp[1], (float)(s->vp[2] ? s->vp[2] : 1), (float)(s->vp[3] ? s->vp[3] : 1), fminf(fmaxf(bitsf(s->vp[4]), 0), 1), fminf(fmaxf(bitsf(s->vp[5]), 0), 1) }; // đỉnh đã biến đổi cũng đi qua khoảng z của viewport
         gfx_viewports(d->g, &v, 1);
        Rect q = s->sc; if (q.l < 0) q.l = 0; if (q.t < 0) q.t = 0; VkRect2D c = { { q.l, q.t }, { q.r > q.l ? (u32)(q.r - q.l) : 0, q.b > q.t ? (u32)(q.b - q.t) : 0 } }; gfx_scissors(d->g, &c, 1);
    }
}

// ======== vẽ ========
static bool ring(Dev9 *d, Ring *r, u32 use, u32 n, void **p, u32 *off) { // vòng đệm cho DrawPrimitiveUP và chỉ số tự sinh
    u32 at = (r->at + 63) & ~63u; int mode = 4;
    if (!r->b || n > r->size) { if (r->b) gbuf_free(r->b); r->size = n > 4u << 20 ? n : 4u << 20; r->b = gbuf_new(d->v, r->size, use, G_DYNAMIC, NULL); if (!r->b) { r->size = 0; return false; } at = 0; mode = 3; }
    else if (at + n > r->size) { at = 0; mode = 3; }
    if (!gfx_map_buf(d->g, r->b, mode, false, p) || !*p) return false;
    *p = (u8 *)*p + at; *off = at; r->at = at + n; return true;
}
static u32 prim_verts(u32 prim, u32 n) { return prim == 1 ? n : prim == 2 ? 2 * n : prim == 3 ? n + 1 : prim == 4 ? 3 * n : n + 2; }
static bool prep(Dev9 *d, u32 prim, u32 *inst) {
    St *s = &d->st; if (!s->decl || (!d->rt[0] && !d->ds)) return false; if (d->in_up != d->vb0_up) { d->in_up = d->vb0_up; d->dirty |= DI_INPUT; } bool points = prim == 1, rhw = s->decl->rhw; if (points != d->was_points) { d->was_points = points; d->dirty |= DI_SHADER | DI_SYS; } if (rhw != d->was_rhw) { d->was_rhw = rhw; d->dirty |= DI_RASTER | DI_VP | DI_SHADER; }
    for (int k = 0; k < NTEX; k++) if (s->tex[k] && (s->tex[k]->any_dirty || s->tex[k]->mips_dirty)) d->dirty |= DI_TEX;
    if (d->dirty & (DI_SHADER | DI_TEX | DI_FF | DI_VSC | DI_INPUT | DI_VP) && !pick_shaders(d, points)) return false;
    put_consts(d, points); put_output(d, rhw);
    if (d->dirty & DI_TEX) put_textures(d);
    if (d->dirty & DI_INPUT) put_input(d);
    for (u32 k = 0; k < 16; k++) if (s->vb[k] && !(k == 0 && d->vb0_up)) { buf_flush(s->vb[k]); if (d->dirty & DI_INPUT) gfx_vbuf(d->g, k, s->vb[k]->g, s->vboff[k], s->stride[k]); }
    if (d->vb0_up) gfx_vbuf(d->g, 0, d->rv.b, d->vboff_up, d->stride_up);
    static const u8 topo[] = { 0, VK_PRIMITIVE_TOPOLOGY_POINT_LIST, VK_PRIMITIVE_TOPOLOGY_LINE_LIST, VK_PRIMITIVE_TOPOLOGY_LINE_STRIP, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST }; gfx_topology(d->g, topo[prim], 0, false);
    d->tex_new = 0; d->tex_all = false; *inst = (s->freq[0] & 0xc0000000u) == 0x40000000u ? s->freq[0] & 0x3fffffff : 1; if (!*inst) *inst = 1; d->dirty = 0;
    for (int k = 0; k < 4; k++) if (d->rt[k]) gpu_wrote(d->rt[k]);
    return true;
}
static void draw_fan(Dev9 *d, u32 n, u32 inst, u32 start, i32 base, const u8 *src, u32 isz, size_t lim) { // quạt tam giác -> danh sách
    void *p; u32 off; if (n > 0x5000000 || !ring(d, &d->ri, G_INDEX, n * 12, &p, &off)) return; u32 *o = p;
#define IX(k) (!src ? (k) : ((size_t)(start + (k)) + 1) * isz > lim ? 0 : isz == 2 ? ((const u16 *)src)[start + (k)] : ((const u32 *)src)[start + (k)])
    for (u32 k = 0; k < n; k++) { o[3 * k] = IX(k + 1); o[3 * k + 1] = IX(k + 2); o[3 * k + 2] = IX(0); }
    gfx_unmap_buf(d->g, d->ri.b); gfx_ibuf(d->g, d->ri.b, 0, VK_INDEX_TYPE_UINT32); gfx_draw_indexed(d->g, n * 3, inst, off / 4, src ? base : (i32)start, 0); d->dirty |= DI_IB;
}
#define D(name) static u32 name##_(Dev9 *d UN, Cpu *c UN); static u64 name(Cpu *c) { Dev9 *d = P(Dev9, 0); lock(d); u32 r = name##_(d, c); unlock(d); return r; } static u32 name##_(Dev9 *d UN, Cpu *c UN)
static bool no_scene(const Dev9 *d) { return !d->in_scene && !d->d8; } // D3D9 đòi BeginScene trước khi vẽ
D(d_draw) { u32 prim = U32(1), start = U32(2), n = U32(3), inst; if (!d->st.decl || no_scene(d)) return INVALIDCALL; if (prim < 1 || prim > 6) return 0; if (!n) return 0; if (!prep(d, prim, &inst)) return 0; if (prim == 6) draw_fan(d, n, inst, start, 0, NULL, 0, 0); else gfx_draw(d->g, prim_verts(prim, n), inst, start, 0); return 0; }
static u32 draw_ix(Dev9 *d, u32 prim, i32 base, u32 start, u32 n) {
    u32 inst; Buf *b = d->st.ib; if (!d->st.decl || no_scene(d)) return INVALIDCALL; if (!b || !n || prim < 1 || prim > 6) return 0; buf_flush(b); if (!prep(d, prim, &inst)) return 0; u32 isz = b->fmt == 101 ? 2 : 4;
    if (prim == 6) { bool m; const u8 *p = buf_read(b, &m); if (p) draw_fan(d, n, inst, start, base, p, isz, b->size); if (m && !b->mapped) gfx_unmap_buf(d->g, b->g); return 0; }
    gfx_ibuf(d->g, b->g, 0, isz == 2 ? VK_INDEX_TYPE_UINT16 : VK_INDEX_TYPE_UINT32); gfx_draw_indexed(d->g, prim_verts(prim, n), inst, start, base, 0); return 0;
}
D(d_draw_ix) { return draw_ix(d, U32(1), I32(2), U32(5), U32(6)); }
static bool up_begin(Dev9 *d, const void *v, u64 n, u32 stride) { void *p; u32 off; if (n > 1u << 30 || !ring(d, &d->rv, G_VERTEX, (u32)n, &p, &off)) return false; memcpy(p, v, n); gfx_unmap_buf(d->g, d->rv.b); d->vb0_up = true; d->vboff_up = off; d->stride_up = stride; if (!d->in_up || !opt_on(OPT_GPU_DEDUP)) d->dirty |= DI_INPUT; return true; }
static void up_end(Dev9 *d) { d->vb0_up = false; set_ref(&d->st.vb[0], NULL); d->st.stride[0] = d->st.vboff[0] = 0; if (!opt_on(OPT_GPU_DEDUP)) d->dirty |= DI_INPUT; }
static u32 draw_up(Dev9 *d, u32 prim, u32 n, const void *data, u32 st) { u32 inst; if (!data || !st || !d->st.decl || no_scene(d)) return INVALIDCALL; if (!n || prim < 1 || prim > 6) return 0; u32 vc = prim_verts(prim, n); if (!up_begin(d, data, (u64)vc * st, st)) return E_OUTOFMEMORY; if (prep(d, prim, &inst)) { if (prim == 6) draw_fan(d, n, 1, 0, 0, NULL, 0, 0); else gfx_draw(d->g, vc, 1, 0, 0); } up_end(d); return 0; }
D(d_draw_up) { return draw_up(d, U32(1), U32(2), P(void, 3), U32(4)); }
static u32 draw_ixup(Dev9 *d, u32 prim, u32 minv, u32 vn, u32 n, const u8 *ix, u32 fmt, const u8 *vd, u32 st) {
    u32 inst; if (!ix || !vd || !st || !d->st.decl || no_scene(d) || (fmt != 101 && fmt != 102)) return INVALIDCALL; if (!n || prim < 1 || prim > 6) return 0; u32 isz = fmt == 101 ? 2 : 4, cnt = prim_verts(prim, n);
    if (!up_begin(d, vd, ((u64)minv + vn) * st, st)) return E_OUTOFMEMORY;
    if (prep(d, prim, &inst)) { if (prim == 6) draw_fan(d, n, 1, 0, 0, ix, isz, (size_t)cnt * isz); else { void *p; u32 off; if (cnt < 1u << 28 && ring(d, &d->ri, G_INDEX, cnt * isz, &p, &off)) { memcpy(p, ix, (size_t)cnt * isz); gfx_unmap_buf(d->g, d->ri.b); gfx_ibuf(d->g, d->ri.b, 0, isz == 2 ? VK_INDEX_TYPE_UINT16 : VK_INDEX_TYPE_UINT32); gfx_draw_indexed(d->g, cnt, 1, off / isz, 0, 0); } } }
    up_end(d); set_ref(&d->st.ib, NULL); return 0;
}
D(d_draw_ixup) { return draw_ixup(d, U32(1), U32(2), U32(3), U32(4), P(u8, 5), U32(6), P(u8, 7), U32(8)); }
static void clip_rect(Rect *a, Rect b) { if (a->l < b.l) { a->l = b.l; } if (a->t < b.t) { a->t = b.t; } if (a->r > b.r) { a->r = b.r; } if (a->b > b.b) { a->b = b.b; } }
D(d_clear) {
    u32 n = U32(1), fl = U32(3), col = U32(4), st = U32(6); const Rect *rc = P(Rect, 2); float z = argf(c, 5); const Fmt *zf = d->ds ? d->ds->t->f : NULL; bool has_st = zf && (zf->d3d == 75 || zf->d3d == 79 || zf->d3d == 73 || zf->d3d == 83 || zf->d3d == FOURCC('I','N','T','Z') || zf->d3d == FOURCC('D','F','2','4'));
    if (!d->d8 && (!fl || fl & ~7u || (fl & 4 && !has_st))) return INVALIDCALL; if (fl & 6 && !d->ds) return INVALIDCALL; if (!n != !rc || fl & ~7u) return 0; // số ô và con trỏ ô không khớp: không làm gì
    if (!d->rt[0] && !d->ds) return 0; Tex *t = d->rt[0] ? d->rt[0]->t : d->ds->t; u32 lv = d->rt[0] ? d->rt[0]->level : d->ds->level; i32 W = (i32)dim(t->w, lv), H = (i32)dim(t->h, lv); St *s = &d->st;
    Rect lim = { (i32)s->vp[0], (i32)s->vp[1], (i32)(s->vp[0] + s->vp[2]), (i32)(s->vp[1] + s->vp[3]) };

    clip_rect(&lim, (Rect){ 0, 0, W, H }); if (s->rs[174]) clip_rect(&lim, s->sc); u32 cnt = n ? n : 1; if (cnt > 65536) return INVALIDCALL; VkRect2D *q = malloc(cnt * sizeof *q); if (!q) return E_OUTOFMEMORY; int k = 0;
    for (u32 j = 0; j < cnt; j++) { Rect r = n ? rc[j] : lim; clip_rect(&r, lim); if (r.r > r.l && r.b > r.t) q[k++] = (VkRect2D){ { r.l, r.t }, { (u32)(r.r - r.l), (u32)(r.b - r.t) } }; }
    if (k) {
        bool full = k == 1 && !q[0].offset.x && !q[0].offset.y && (i32)q[0].extent.width == W && (i32)q[0].extent.height == H; put_targets(d); d->dirty |= DI_RT; VkClearColorValue v; color4(v.float32, col);
        if (fl & 1) for (int j = 0; j < 4; j++) if (d->rt[j]) { GView *w = surf_rtv(d->rt[j], s->rs[194]); if (w) gfx_clear_color(d->g, w, &v, full ? NULL : q, full ? 0 : k); gpu_wrote(d->rt[j]); }
        if (fl & 6 && d->ds) { bool hs = d->ds->t->vk == F_(D24_UNORM_S8_UINT) || d->ds->t->vk == F_(D32_SFLOAT_S8_UINT); VkImageAspectFlags a = (fl & 2 ? VK_IMAGE_ASPECT_DEPTH_BIT : 0) | (fl & 4 && hs ? VK_IMAGE_ASPECT_STENCIL_BIT : 0); GView *w = surf_dsv(d->ds); bool df = full && dim(d->ds->t->w, d->ds->level) == (u32)W && dim(d->ds->t->h, d->ds->level) == (u32)H; if (a && w) gfx_clear_depth(d->g, w, a, fminf(fmaxf(z, 0), 1), st & 255, df ? NULL : q, df ? 0 : k); }
    }
    free(q); return 0;
}
D(d_begin) { if (d->in_scene || d->lost) return INVALIDCALL; d->in_scene = true; return 0; }
D(d_end) { if (!d->in_scene) return INVALIDCALL; d->in_scene = false; gfx_flush(d->g); return 0; }

// ======== đặt và đọc trạng thái ========
#define CUR St *s = d->rec ? &d->rec->st : &d->st; Mask *m = d->rec ? &d->rec->m : &d->dummy_mask; (void)m
#define DIRTY(x) do { if (!d->rec) d->dirty |= (x); } while (0)
static u32 rs_dirty(u32 r) {
    switch (r) {
    case 7: case 14: case 23: case 52: case 53: case 54: case 55: case 56: case 57: case 58: case 59: case 185: case 186: case 187: case 188: case 189: return DI_DEPTH;
    case 8: case 22: case 174: case 195: case 175: case 161: case 176: return DI_RASTER;
    case 19: case 20: case 27: case 162: case 168: case 171: case 190: case 191: case 192: case 193: case 206: case 207: case 208: case 209: return DI_BLEND;
    case 194: return DI_RT;
    case 24: case 60: case 34: case 154: case 155: case 158: case 159: case 160: case 166: return DI_SYS;
    case 36: case 37: case 38: return DI_SYS | DI_FF; case 139: return DI_FF;
    case 9: case 15: case 25: case 28: case 29: case 35: case 48: case 137: case 140: case 141: case 142: case 143: case 145: case 146: case 147: case 148: case 151: case 152: case 156: case 157: return DI_SHADER | DI_SYS | DI_FF;
    }
    return 0;
}
D(d_setrs) { u32 r = U32(1), v = U32(2); if (r >= NRS) return INVALIDCALL; CUR; if (d->rec) BIT(m->rs, r); else if (s->rs[r] == v) return 0; s->rs[r] = v; DIRTY(rs_dirty(r)); return 0; }
static bool rs_gone(u32 r) { return (r >= 1 && r <= 6) || (r >= 10 && r <= 13); } // số của đời D3D7 trở về trước, D3D9 không cho đọc
D(d_getrs) { if (U32(1) >= NRS || !arg(c, 2) || (!d->d8 && rs_gone(U32(1)))) return INVALIDCALL; *P(u32, 2) = d->st.rs[U32(1)]; return 0; }
D(d_settss) { u32 k = U32(1), t = U32(2), v = U32(3); if (k >= 8 || t >= 33) return d->d8 ? INVALIDCALL : 0; CUR; if (d->rec) m->tss[k] |= 1ull << t; else if (s->tss[k][t] == v) return 0; s->tss[k][t] = v; DIRTY((t >= 7 && t <= 10) || t == 22 || t == 23 || t == 32 ? DI_SYS : DI_SHADER | DI_FF); return 0; }
D(d_gettss) { u32 k = U32(1), t = U32(2); if (k >= 8 || t >= 33 || !arg(c, 3)) return INVALIDCALL; *P(u32, 3) = d->st.tss[k][t]; return 0; }
static int slot_of(u32 s) { return s < 16 ? (int)s : s == 256 ? 16 : s >= 257 && s <= 260 ? (int)s - 257 + 17 : -1; }
D(d_setsamp) { int k = slot_of(U32(1)); u32 t = U32(2), v = U32(3); if (k < 0 || t >= 14) return 0; CUR; /* Windows không báo lỗi số tầng hay số trạng thái lạ */ if (d->rec) m->samp[k] |= 1u << t; else if (s->samp[k][t] == v) return 0; else d->tex_new |= 1u << k; s->samp[k][t] = v; DIRTY(DI_TEX); return 0; }
D(d_getsamp) { int k = slot_of(U32(1)); u32 t = U32(2); if (k < 0 || t >= 14 || !arg(c, 3)) return INVALIDCALL; *P(u32, 3) = d->st.samp[k][t]; return 0; }
D(d_settex) { int k = slot_of(U32(1)); Tex *t = P(Tex, 2); if (k < 0) return 0; if (t && t->pool == POOL_SCRATCH) return INVALIDCALL; CUR; m->tex |= 1u << k; if (s->tex[k] == t) return 0; if (!d->rec) d->tex_new |= 1u << k; bool light = !d->rec && opt_on(OPT_GPU_DEDUP) && t && s->tex[k] && tex_kind(t) == tex_kind(s->tex[k]) && shadow_tex(t) == shadow_tex(s->tex[k]); set_ref(&s->tex[k], t); if (light) { d->dirty |= DI_TEX; d->skips++; return 0; } DIRTY(DI_TEX | DI_SHADER | DI_FF); return 0; }
D(d_gettex) { int k = slot_of(U32(1)); if (k < 0 || !arg(c, 2)) return INVALIDCALL; Tex *t = d->st.tex[k]; if (t) res_add(&t->r); *P(void *, 2) = t; return 0; }
static int mat_of(u32 t) { return t == 2 ? 0 : t == 3 ? 1 : t >= 16 && t < 24 ? (int)t - 14 : t >= 256 && t < 512 ? (int)t - 246 : -1; }
D(d_setmat) { int k = mat_of(U32(1)); if (!arg(c, 2)) return INVALIDCALL; if (k < 0) return 0; CUR; BIT(m->mat, k); memcpy(s->mat[k], P(void, 2), 64); DIRTY(DI_FF | (k < 2 ? DI_SYS | DI_SHADER : 0)); return 0; }
D(d_getmat) { int k = mat_of(U32(1)); if (k < 0 || !arg(c, 2)) return INVALIDCALL; memcpy(P(void, 2), d->st.mat[k], 64); return 0; }
D(d_mulmat) { int k = mat_of(U32(1)); if (k < 0 || !arg(c, 2)) return INVALIDCALL; CUR; BIT(m->mat, k); float q[16]; memcpy(q, P(void, 2), 64); mmul(s->mat[k], q, d->st.mat[k]); DIRTY(DI_FF | (k < 2 ? DI_SYS | DI_SHADER : 0)); return 0; }
D(d_setvp) { if (!arg(c, 1)) return INVALIDCALL; CUR; m->vp = true; memcpy(s->vp, P(void, 1), 24); if (bitsf(s->vp[4]) > bitsf(s->vp[5])) s->vp[5] = fbits(bitsf(s->vp[4]) + 0.001f); /* MinZ vượt MaxZ */ DIRTY(DI_VP | DI_SYS | DI_FF); return 0; }
D(d_getvp) { if (!arg(c, 1)) return INVALIDCALL; memcpy(P(void, 1), d->st.vp, 24); return 0; }
D(d_setsc) { if (!arg(c, 1)) return INVALIDCALL; CUR; m->sc = true; s->sc = *P(Rect, 1); DIRTY(DI_VP); return 0; }
D(d_getsc) { if (!arg(c, 1)) return INVALIDCALL; *P(Rect, 1) = d->st.sc; return 0; }
D(d_setmtl) { if (!arg(c, 1)) return INVALIDCALL; CUR; m->mtl = true; memcpy(s->mtl, P(void, 1), 68); DIRTY(DI_FF); return 0; }
D(d_getmtl) { if (!arg(c, 1)) return INVALIDCALL; memcpy(P(void, 1), d->st.mtl, 68); return 0; }
static Light *light_at(St *s, u32 ix, bool make) { for (int k = 0; k < s->light_n; k++) if (s->light[k].index == ix) return &s->light[k]; if (!make || s->light_n == NLIGHT) return NULL; if (s->light_n == s->light_cap) { int n = s->light_cap ? 2 * s->light_cap : 16; Light *q = realloc(s->light, (size_t)n * sizeof *q); if (!q) return NULL; s->light = q; s->light_cap = n; } Light *l = &s->light[s->light_n++]; memset(l, 0, sizeof *l); l->index = ix; u32 t = 3; memcpy(l->raw, &t, 4); float one = 1; for (int k = 1; k < 4; k++) memcpy(l->raw + 4 * k, &one, 4); memcpy(l->raw + 18 * 4, &one, 4); return l; }
D(d_setlight) { const u8 *p = P(u8, 2); u32 t; if (!p) return INVALIDCALL; memcpy(&t, p, 4); (void)t; CUR; Light *l = light_at(s, U32(1), true); if (!l) return E_OUTOFMEMORY; if (d->rec) BIT(m->light, l - s->light); l->set = true; memcpy(l->raw, p, 104); DIRTY(DI_FF | DI_SHADER); return 0; }
D(d_getlight) { Light *l = light_at(&d->st, U32(1), false); if (!l || !arg(c, 2)) return INVALIDCALL; memcpy(P(void, 2), l->raw, 104); return 0; }
D(d_lighton) { CUR; Light *l = light_at(s, U32(1), true); if (!l) return E_OUTOFMEMORY; if (d->rec) BIT(m->light_on, l - s->light); l->on = U32(2) != 0; DIRTY(DI_FF | DI_SHADER); return 0; }
D(d_getlighton) { Light *l = light_at(&d->st, U32(1), false); if (!l || !arg(c, 2)) return INVALIDCALL; *P(u32, 2) = l->on ? 128 : 0; return 0; }
D(d_setclip) { u32 k = U32(1); if (!arg(c, 2)) return INVALIDCALL; if (k >= 6) return 0; CUR; m->clip |= (u8)(1 << k); memcpy(s->clip[k], P(void, 2), 16); DIRTY(DI_SYS); return 0; }
D(d_getclip) { u32 k = U32(1); if (k >= 6 || !arg(c, 2)) return INVALIDCALL; memcpy(P(void, 2), d->st.clip[k], 16); return 0; }
D(d_ok) { return 0; }
D(d_getclipst) { if (!arg(c, 1)) return INVALIDCALL; memcpy(P(void, 1), d->clipst, 8); return 0; }
D(d_setclipst) { if (!arg(c, 1)) return INVALIDCALL; memcpy(d->clipst, P(void, 1), 8); return 0; }
D(d_validate) { if (!arg(c, 1)) return INVALIDCALL; *P(u32, 1) = 1; return 0; }
D(d_newsb) { u32 t = U32(1); if (t < 1 || t > 3 || !arg(c, 2) || d->rec || d->lost) return INVALIDCALL; Block *b = block_new(d); if (!b) return E_OUTOFMEMORY; res_vol(&b->r); mask_type(&b->m, t, &d->st); st_copy(&b->st, &d->st, &b->m); *P(void *, 2) = b; return 0; }
D(d_beginsb) { if (d->rec) return INVALIDCALL; d->rec = block_new(d); return d->rec ? 0 : E_OUTOFMEMORY; }
D(d_endsb) { if (!d->rec || !arg(c, 1)) return INVALIDCALL; res_vol(&d->rec->r); *P(void *, 1) = d->rec; d->rec = NULL; return 0; }

#define CONSTS(name, kind, reg, elem, cnt, words, flag) \
D(name##_set) { u32 k = U32(1), n = U32(3); if (!arg(c, 2) || k >= (cnt) || n > (cnt) - k) return INVALIDCALL; CUR; if (!d->rec && opt_on(OPT_GPU_DEDUP) && !memcmp(&s->reg[k], P(void, 2), (size_t)n * 4 * words)) { d->skips++; return 0; } memcpy(&s->reg[k], P(void, 2), (size_t)n * 4 * words); if (d->rec) for (u32 j = 0; j < n; j++) kind(m->reg, k + j); DIRTY(flag); return 0; } \
D(name##_get) { u32 k = U32(1), n = U32(3); if (!arg(c, 2) || k >= (cnt) || n > (cnt) - k) return INVALIDCALL; memcpy(P(void, 2), &d->st.reg[k], (size_t)n * 4 * words); return 0; }
#define BIT1(a, n) ((a) |= 1u << (n))
CONSTS(c_vf, BIT, vsc, float, 256u, 4, DI_VSC) CONSTS(c_pf, BIT, psc, float, 224u, 4, DI_PSC) CONSTS(c_vi, BIT1, vsi, u32, 16u, 4, DI_VSIB) CONSTS(c_pi, BIT1, psi, u32, 16u, 4, DI_PSIB) CONSTS(c_vb, BIT1, vsb, u32, 16u, 1, DI_VSIB) CONSTS(c_pb, BIT1, psb, u32, 16u, 1, DI_PSIB)

static void vsc_touch(Dev9 *d, u32 a, u32 n) { if (d->rec) return; if (a < d->vsc_lo) d->vsc_lo = (u16)a; if (a + n > d->vsc_hi) d->vsc_hi = (u16)(a + n); }
static void vsc_all(Dev9 *d) { d->vsc_lo = d->psc_lo = 0; d->vsc_hi = 256; d->psc_hi = 224; memset(d->mat_dirty, 255, sizeof d->mat_dirty); }
static u32 give(void *o, void **out) { if (!out) return INVALIDCALL; if (o) res_add(res_of(o)); *out = o; return 0; }
D(d_setvs) { CUR; m->vs = true; if (s->vs == P(Sh, 1)) return 0; set_ref(&s->vs, P(Sh, 1)); DIRTY(DI_SHADER | DI_SYS | DI_VSC | DI_FF); return 0; }
D(d_getvs) { return give(d->st.vs, P(void *, 1)); }
D(d_setps) { CUR; m->ps = true; if (s->ps == P(Sh, 1)) return 0; set_ref(&s->ps, P(Sh, 1)); DIRTY(DI_SHADER | DI_SYS | DI_PSC); return 0; }
D(d_getps) { return give(d->st.ps, P(void *, 1)); }
D(d_newvs) { return sh_new(d, P(u32, 1), true, P(void *, 2)); }
D(d_newps) { return sh_new(d, P(u32, 1), false, P(void *, 2)); }
D(d_newdecl) { if (!arg(c, 1) || !arg(c, 2)) return INVALIDCALL; Decl *o; u32 e = decl_new(d, P(Elem, 1), true, &o); *P(void *, 2) = o; return e; }
D(d_setdecl) { CUR; m->decl = true; Decl *o = P(Decl, 1); if (s->decl != o) { set_ref(&s->decl, o); DIRTY(DI_INPUT | DI_SHADER | DI_FF); } s->fvf = o ? o->fvf : 0; return 0; }
D(d_getdecl) { return give(d->st.decl, P(void *, 1)); }
static u32 fvf_use(Dev9 *d, u32 f) {
    CUR; if (!f) return 0; m->decl = true; Decl *o = NULL; for (int k = 0; k < d->fvf_n; k++) if (d->fvfs[k]->fvf == f) o = d->fvfs[k];
    if (!o) { Elem e[20]; u32 st; fvf_decl(f, e, &st); u32 r = decl_new(d, e, false, &o); if (r) return r; o->fvf = f; if (d->fvf_n == 64) { unhold(d->fvfs[0]); memmove(d->fvfs, d->fvfs + 1, 63 * sizeof *d->fvfs); d->fvf_n--; } d->fvfs[d->fvf_n++] = o; }
    if (s->decl != o) { set_ref(&s->decl, o); DIRTY(DI_INPUT | DI_SHADER | DI_FF); } s->fvf = f; return 0;
}
D(d_setfvf) { if (!U32(1)) { CUR; s->fvf = 0; } return fvf_use(d, U32(1)); } // FVF 0: khai báo đỉnh đang có vẫn dùng
D(d_getfvf) { if (!arg(c, 1)) return INVALIDCALL; *P(u32, 1) = d->st.fvf; return 0; }
D(d_setstream) { u32 k = U32(1); if (k >= 16) return 0; CUR; m->vb |= 1u << k; Buf *b = P(Buf, 2); u32 o = U32(3), st = U32(4); if (s->vb[k] == b && s->vboff[k] == o && s->stride[k] == st) return 0; set_ref(&s->vb[k], b); if (b) { s->vboff[k] = o; s->stride[k] = st; } DIRTY(DI_INPUT); return 0; }
D(d_getstream) { u32 k = U32(1); if (k >= 16 || !arg(c, 2)) return INVALIDCALL; if (arg(c, 3)) *P(u32, 3) = d->st.vboff[k]; if (arg(c, 4)) *P(u32, 4) = d->st.stride[k]; return give(d->st.vb[k], P(void *, 2)); }
D(d_setfreq) { u32 k = U32(1), v = U32(2); if (k >= 16 || !v || (!k && v >> 31) || (v >> 30) == 3) return INVALIDCALL; CUR; m->freq |= 1u << k; s->freq[k] = v; DIRTY(DI_INPUT); return 0; }
D(d_getfreq) { u32 k = U32(1); if (k >= 16 || !arg(c, 2)) return INVALIDCALL; *P(u32, 2) = d->st.freq[k]; return 0; }
D(d_setix) { CUR; m->ib = true; set_ref(&s->ib, P(Buf, 1)); return 0; }
D(d_getix) { return give(d->st.ib, P(void *, 1)); }
static Pal *pal_find(Dev9 *d, u32 id) { for (int k = 0; k < d->pal_n; k++) if (d->pals[k].id == id) return &d->pals[k]; return NULL; }
static const u32 *pal_now(Dev9 *d) { Pal *p = pal_find(d, d->pal_cur); return p ? p->e : NULL; }
static u32 pal_set(Dev9 *d, u32 id, const u32 *e) { if (!e || id > 65535) return INVALIDCALL; Pal *p = pal_find(d, id); if (!p) { Pal *q = realloc(d->pals, (size_t)(d->pal_n + 1) * sizeof *q); if (!q) return E_OUTOFMEMORY; d->pals = q; p = &q[d->pal_n++]; p->id = id; } memcpy(p->e, e, 1024); if (id == d->pal_cur) { d->pal_seq++; d->dirty |= DI_TEX; } return 0; }
D(d_setpal) { return pal_set(d, U32(1), P(u32, 2)); }
D(d_getpal) { Pal *p = pal_find(d, U32(1)); if (!arg(c, 2) || !p) return INVALIDCALL; memcpy(P(void, 2), p->e, 1024); return 0; }
D(d_setcurpal) { if (!pal_find(d, U32(1))) return INVALIDCALL; if (d->pal_cur != U32(1)) { d->pal_cur = U32(1); d->pal_seq++; d->dirty |= DI_TEX; } return 0; }
D(d_getcurpal) { if (!arg(c, 1)) return INVALIDCALL; *P(u32, 1) = d->pal_cur; return 0; }
D(d_setsoft) { bool on = U32(1) != 0; if (on != d->softvp && !(d->behavior & 0x80)) return INVALIDCALL; d->softvp = on; return 0; } // chỉ thiết bị MIXED đổi được
D(d_getsoft) { return d->softvp; }
R(d_setnp) { P(Dev9, 0)->npatch = argf(c, 1); return 0; }
R(d_getnp) { return retf(c, P(Dev9, 0)->npatch); }
D(d_notimpl) { return INVALIDCALL; }
D(d_compose) { return INVALIDCALL; } // chỉ dùng với D3DFMT_A1, định dạng mà CheckDeviceFormat trả là không có
// GPU đời Vulkan không có mảnh cong kiểu D3D9: caps không khai D3DDEVCAPS_RTPATCHES nên vẽ là lỗi gọi, xóa thì không có gì để xóa
D(d_rectpatch) { return INVALIDCALL; } D(d_tripatch) { return INVALIDCALL; } D(d_delpatch) { return INVALIDCALL; }

// ======== tạo tài nguyên ========
static u32 fmt_check(Dev9 *d, u32 usage, u32 fmt, u32 pool) { if ((usage & (USE_RT | USE_DS)) == (USE_RT | USE_DS)) return INVALIDCALL; const Fmt *f = fmt_find(fmt); (void)d; if (!f || !fmt) return INVALIDCALL; if (usage & USE_RT && !f->rt) return INVALIDCALL; if (usage & USE_DS && !f->depth) return INVALIDCALL; (void)pool; return 0; }
// Handle dùng chung giữa các thiết bị 9Ex cùng tiến trình: số trong bảng này, mỗi ô giữ thông tin của ảnh gốc. Ảnh mở lại dùng chung một ảnh GPU.
static struct { GTex *g; u32 w, h, levels, fmt; } shared_tab[256]; static pthread_mutex_t shared_mu = PTHREAD_MUTEX_INITIALIZER;
enum { SHARED_BASE = 0x40009000 };
static u32 share_put(const Tex *t) { u32 k = 0; pthread_mutex_lock(&shared_mu); while (k < 256 && shared_tab[k].g) k++; if (k < 256) { shared_tab[k].g = t->g; shared_tab[k].w = t->w; shared_tab[k].h = t->h; shared_tab[k].levels = t->levels; shared_tab[k].fmt = t->f->d3d; } pthread_mutex_unlock(&shared_mu); return k < 256 ? SHARED_BASE + 4 * k : 0; }
static GTex *share_get(u64 h, u32 w, u32 hh, u32 levels, u32 fmt) { GTex *g = NULL; u64 k = (h - SHARED_BASE) / 4; if (h < SHARED_BASE || k >= 256) return NULL; pthread_mutex_lock(&shared_mu); if (shared_tab[k].g && shared_tab[k].w == w && shared_tab[k].h == hh && shared_tab[k].fmt == fmt && (!levels || shared_tab[k].levels == levels)) { g = shared_tab[k].g; gtex_hold(g); } pthread_mutex_unlock(&shared_mu); return g; }
static void share_gone(const Tex *t) { pthread_mutex_lock(&shared_mu); for (u32 k = 0; k < 256; k++) if (shared_tab[k].g == t->g) shared_tab[k].g = NULL; pthread_mutex_unlock(&shared_mu); }
static u32 newtex(Dev9 *d, int kind, u32 w, u32 h, u32 dp, u32 lv, u32 us, u32 f, u32 pool, void **o, u64 *share) {
    if (!o) return INVALIDCALL; *o = NULL; if (d->lost) return INVALIDCALL; u32 e = fmt_check(d, us, f, pool); if (e) return e; if (pool > 3 || (d->ex && pool == POOL_MANAGED)) return INVALIDCALL; Tex *t; bool user = share && *share && pool == POOL_SYSMEM; GTex *old = NULL;
    if (share && (!d->ex || (pool != POOL_DEFAULT && pool != POOL_SYSMEM) || (pool == POOL_SYSMEM && (kind != K_TEX || lv != 1)))) return INVALIDCALL;
    if (share && *share && pool == POOL_DEFAULT && !(old = share_get(*share, w, h, lv, f))) return INVALIDCALL;
    e = tex_new(d, kind, w, h, dp, lv, us, f, pool, 0, false, true, &t); if (e) { if (old) gtex_free(old); return e; }
    if (user) { sys_drop(t); t->sys = (u8 *)*share; t->user = true; mark(t, 0, NULL); } // ảnh nằm ngay trong bộ nhớ của chương trình
    else if (old) { gtex_free(t->g); t->g = old; t->st[0].gpu = true; } else if (share && pool == POOL_DEFAULT) { *share = share_put(t); t->shared = *share != 0; }
    if (pool == POOL_DEFAULT) res_vol(&t->r); *o = t; return 0; }
#define SHARE(k) (d->d8 ? NULL : P(u64, k)) // D3D8 không có tham số này
D(d_newtex) { return newtex(d, K_TEX, U32(1), U32(2), 1, U32(3), U32(4), U32(5), U32(6), P(void *, 7), SHARE(8)); }
D(d_newvol) { return newtex(d, K_VOLTEX, U32(1), U32(2), U32(3), U32(4), U32(5), U32(6), U32(7), P(void *, 8), SHARE(9)); }
D(d_newcube) { return newtex(d, K_CUBE, U32(1), U32(1), 1, U32(2), U32(3), U32(4), U32(5), P(void *, 6), SHARE(7)); }
D(d_newvb) { return buf_new(d, false, U32(1), U32(2), U32(3), U32(4), P(void *, 5)); }
D(d_newib) { return buf_new(d, true, U32(1), U32(2), U32(3), U32(4), P(void *, 5)); }
static u32 ms_real(Dev9 *d, u32 ms, bool depth) { if (ms < 2) return 0; VkSampleCountFlags a = depth ? d->v->props.limits.framebufferDepthSampleCounts : d->v->props.limits.framebufferColorSampleCounts; u32 n = ms > 4 ? 8 : ms > 2 ? 4 : 2; while (n > 1 && !(a & n)) n >>= 1; return n; }
static u32 newsurf(Dev9 *d, u32 w, u32 h, u32 fmt, u32 us, u32 pool, u32 ms, bool lockable, void **o) { if (!o) return INVALIDCALL; *o = NULL; if (d->lost) return INVALIDCALL; u32 e = fmt_check(d, us, fmt, pool); if (e) return e; Tex *t; e = tex_new(d, K_BARE, w, h, 1, 1, us, fmt, pool, ms_real(d, ms, us & USE_DS), lockable, true, &t); if (!e) { *o = &t->subs[0]; if (pool == POOL_DEFAULT) res_vol(&t->r); } return e; }
D(d_newrt) { return newsurf(d, U32(1), U32(2), U32(3), USE_RT, 0, U32(4), U32(6), P(void *, 7)); }
D(d_newds) { u32 f = U32(3); return newsurf(d, U32(1), U32(2), f, USE_DS, 0, U32(4), f == 70 || f == 82 || f == 84, P(void *, 7)); }
D(d_newplain) { u32 pool = U32(4); if (pool == POOL_MANAGED) return INVALIDCALL; return newsurf(d, U32(1), U32(2), U32(3), 0, pool, 0, true, P(void *, 5)); }

// ======== chép ========
static u32 copy_up(Tex *t, u32 layer, u32 l, const Box *dst, Tex *src, u32 slayer, u32 sl, u32 sx, u32 sy) { // CPU -> GPU
    u32 p = tex_pitch(src, sl), bw = t->f->bw; size_t slice = (size_t)p * tex_rows(src, sl); const u8 *q = src->sys + src->off[sub_of(src, slayer, sl)] + (size_t)p * (sy / bw) + (size_t)t->f->bytes * (sx / bw);
    tex_put(t, layer, l, dst, (const u8 *)((u64)q - (u64)p * (dst->t / bw) - (u64)t->f->bytes * (dst->l / bw)), p, slice); u32 s = sub_of(t, layer, l); t->st[s].gpu = true; if (!l && t->levels > 1) t->mips_dirty = true; return 0;
}
D(d_updsurf) {
    Surf *a = P(Surf, 1), *b = P(Surf, 3); const Rect *r = P(Rect, 2); const i32 *pt = P(i32, 4); if (!a || !b || a->t->pool != POOL_SYSMEM || b->t->pool != POOL_DEFAULT || a->t->f != b->t->f || b->t->f->depth) return INVALIDCALL;
    u32 w = dim(a->t->w, a->level), h = dim(a->t->h, a->level); Rect q = r ? *r : (Rect){ 0, 0, (i32)w, (i32)h }; i32 x = pt ? pt[0] : 0, y = pt ? pt[1] : 0; if (q.l < 0 || q.t < 0 || q.r > (i32)w || q.b > (i32)h || q.r <= q.l || q.b <= q.t || x < 0 || y < 0) return INVALIDCALL;
    Box o = { (u32)x, (u32)y, (u32)(x + q.r - q.l), (u32)(y + q.b - q.t), 0, 1 }; if (o.r > ((dim(b->t->w, b->level) + 3) & ~3u) || o.b > ((dim(b->t->h, b->level) + 3) & ~3u)) return INVALIDCALL; tex_flush(b->t); return copy_up(b->t, b->layer, b->level, &o, a->t, a->layer, a->level, (u32)q.l, (u32)q.t);
}
D(d_updtex) {
    Tex *a = P(Tex, 1), *b = P(Tex, 2); if (!a || !b || a->pool != POOL_SYSMEM || b->pool != POOL_DEFAULT || a->f != b->f || a->layers != b->layers || a->vol != b->vol) return INVALIDCALL;
    if (a->w < b->w || a->h < b->h) return 0; u32 skip = 0; while (skip < a->levels && dim(a->w, skip) > b->w) skip++; if (skip >= a->levels || dim(a->w, skip) != b->w || dim(a->h, skip) != b->h) return INVALIDCALL; // nguồn nhỏ hơn đích: Windows nhận nhưng không có mức nào để chép
    for (u32 f = 0; f < b->layers; f++) for (u32 l = 0; l < b->levels && l + skip < a->levels; l++) { if (l && (b->usage & USE_AUTOGEN)) break; u32 s = sub_of(a, f, l + skip); if (!a->st[s].dirty) continue; Box q = a->st[s].b; if (b->f->bw == 4) { q.l &= ~3u; q.t &= ~3u; } u32 p = tex_pitch(a, l + skip); tex_put(b, f, l, &q, a->sys + a->off[s], p, (size_t)p * tex_rows(a, l + skip)); b->st[sub_of(b, f, l)].gpu = true; a->st[s].dirty = false; }
    a->any_dirty = false; b->mips_dirty = true; return 0;
}
D(d_getrtdata) {
    Surf *a = P(Surf, 1), *b = P(Surf, 2); if (!a || !b || b->t->pool != POOL_SYSMEM || a->t->f != b->t->f || dim(a->t->w, a->level) != dim(b->t->w, b->level) || dim(a->t->h, a->level) != dim(b->t->h, b->level) || a->t->pool != POOL_DEFAULT || !(a->t->usage & USE_RT) || a->t->ms > 1) return INVALIDCALL;
    tex_flush(a->t); u32 s = sub_of(b->t, b->layer, b->level); if (!tex_read(a->t, sub_of(a->t, a->layer, a->level), b->t->sys + b->t->off[s], tex_pitch(b->t, b->level), false)) return E_FAIL; mark(b->t, s, NULL); return 0;
}
static u32 front(Chain *ch, Surf *b) { if (!b || b->t->pool == POOL_DEFAULT || b->t->f->bytes != 4) return INVALIDCALL; Tex *a = ch->fr ? ch->fr : ch->bb[0]; u32 p = a->w * a->f->bytes; u8 *tmp = malloc((size_t)p * a->h); if (!tmp) return E_OUTOFMEMORY; if (!tex_read(a, 0, tmp, p, false)) { free(tmp); return E_FAIL; }
    u8 *o = b->t->sys + b->t->off[0]; u32 q = tex_pitch(b->t, 0), w = a->w < b->t->w ? a->w : b->t->w; if (a->f->bytes == 4) for (u32 y = 0; y < a->h && y < b->t->h; y++) { memcpy(o + (size_t)q * y, tmp + (size_t)p * y, 4 * w); for (u32 x = 0; x < w; x++) o[(size_t)q * y + 4 * x + 3] = 255; } free(tmp); return 0; }
static Chain *chain_of(Dev9 *d, u32 k) { return !k ? d->chain : k <= 8 ? d->extra[k - 1] : NULL; }
D(d_front) { Chain *ch = chain_of(d, U32(1)); return ch ? front(ch, P(Surf, 2)) : INVALIDCALL; }
D(d_stretch) {
    Surf *a = P(Surf, 1), *b = P(Surf, 3); const Rect *ra = P(Rect, 2), *rb = P(Rect, 4); if (!a || !b || a->t->pool != POOL_DEFAULT || b->t->pool != POOL_DEFAULT || a == b || U32(5) > 2) return INVALIDCALL; Tex *s = a->t, *t = b->t; i32 sw = (i32)dim(s->w, a->level), sh = (i32)dim(s->h, a->level), tw = (i32)dim(t->w, b->level), th = (i32)dim(t->h, b->level);
    Rect x = ra ? *ra : (Rect){ 0, 0, sw, sh }, y = rb ? *rb : (Rect){ 0, 0, tw, th }; if (x.l < 0 || x.t < 0 || x.r > sw || x.b > sh || y.l < 0 || y.t < 0 || y.r > tw || y.b > th || x.r <= x.l || x.b <= x.t || y.r <= y.l || y.b <= y.t) return INVALIDCALL;
    tex_flush(s); tex_flush(t); bool same = x.r - x.l == y.r - y.l && x.b - x.t == y.b - y.t; VkExtent3D e = { (u32)(x.r - x.l), (u32)(x.b - x.t), 1 }; VkOffset3D at = { x.l, x.t, 0 }, to = { y.l, y.t, 0 }; d->dirty |= DI_RT;
    if (s->f->depth || t->f->depth) { if (!s->f->depth || !t->f->depth || !same || s->vk != t->vk || d->in_scene || (i32)e.width != sw || (i32)e.height != sh || sw != tw || sh != th) return INVALIDCALL; if (s->ms > 1 && t->ms <= 1) gfx_resolve(d->g, t->g, b->level, b->layer, s->g, a->level, a->layer, s->vk); else gfx_copy_tex(d->g, t->g, b->level, b->layer, to, s->g, a->level, a->layer, at, e); gpu_wrote(b); return 0; }
    if (!(t->usage & USE_RT) && (!t->standalone || s->usage & USE_RT || !s->standalone)) return INVALIDCALL; // đích phải là ảnh đích; mặt thường chỉ nhận từ mặt thường
    if (same && s->vk == t->vk && s->ms == t->ms) { gfx_copy_tex(d->g, t->g, b->level, b->layer, to, s->g, a->level, a->layer, at, e); gpu_wrote(b); return 0; }
    if (!(gtex_desc(t->g)->use & G_RT)) return INVALIDCALL;
    GTex *tmp; GTex *from = resolved(s, &tmp); if (!from) return E_FAIL; GViewDesc v = { .tex = from, .type = VK_IMAGE_VIEW_TYPE_2D, .fmt = s->vk, .mip = tmp ? 0 : a->level, .mips = 1, .layer = tmp ? 0 : a->layer, .layers = 1 }; v.map = (VkComponentMapping){ s->f->sw[0], s->f->sw[1], s->f->sw[2], s->f->sw[3] };
    GView *sv = gview_new(d->v, &v, G_SRV), *dv = surf_rtv(b, false); u32 r = E_FAIL; if (sv && dv) { VkRect2D p = { { y.l, y.t }, { (u32)(y.r - y.l), (u32)(y.b - y.t) } }, q = { { x.l, x.t }, { e.width, e.height } }; gfx_blit(d->g, dv, &p, sv, &q, U32(5) >= 2); gpu_wrote(b); r = 0; d->dirty = DI_ALL; d->vsv = d->psv = NULL; }
    if (sv) gview_free(sv); if (tmp) gtex_free(tmp); return r;
}
D(d_fill) { Surf *b = P(Surf, 1); const Rect *r = P(Rect, 2); if (!b || b->t->pool != POOL_DEFAULT || b->t->f->depth) return INVALIDCALL; GView *v = gtex_desc(b->t->g)->use & G_RT ? surf_rtv(b, false) : NULL; if (!v) return INVALIDCALL; tex_flush(b->t); VkClearColorValue q; color4(q.float32, U32(3)); VkRect2D w; if (r) { if (r->l < 0 || r->t < 0 || r->r <= r->l || r->b <= r->t) return INVALIDCALL; w = (VkRect2D){ { r->l, r->t }, { (u32)(r->r - r->l), (u32)(r->b - r->t) } }; } gfx_clear_color(d->g, v, &q, r ? &w : NULL, r != NULL); gpu_wrote(b); d->dirty |= DI_RT; return 0; }

static void full_view(Dev9 *d) { Tex *t = d->rt[0]->t; u32 w = dim(t->w, d->rt[0]->level), h = dim(t->h, d->rt[0]->level); d->st.vp[0] = d->st.vp[1] = 0; d->st.vp[2] = w; d->st.vp[3] = h; d->st.vp[4] = 0; d->st.vp[5] = fbits(1); d->st.sc = (Rect){ 0, 0, (i32)w, (i32)h }; d->dirty |= DI_VP | DI_SYS | DI_FF; }
D(d_setrt) { u32 k = U32(1); Surf *s = P(Surf, 2); if (k >= 4 || (!k && !s) || (s && !(s->t->usage & USE_RT))) return INVALIDCALL; if (s && s->t->r.dev != d) return INVALIDCALL; if (d->lost) return INVALIDCALL; if (d->rt[k] && d->rt[k] != s && d->rt[k]->t->usage & USE_AUTOGEN) d->dirty |= DI_TEX; set_ref(&d->rt[k], s); d->dirty |= DI_RT | DI_BLEND; if (!k) full_view(d); return 0; }
D(d_getrt) { u32 k = U32(1); if (k >= 4 || !arg(c, 2)) return INVALIDCALL; *P(void *, 2) = NULL; return d->rt[k] ? give(d->rt[k], P(void *, 2)) : NOTFOUND; }
D(d_setds) { Surf *s = P(Surf, 1); if (s && !(s->t->usage & USE_DS)) return INVALIDCALL; set_ref(&d->ds, s); d->dirty |= DI_RT | DI_DEPTH; return 0; }
D(d_getds) { if (!arg(c, 1)) return INVALIDCALL; *P(void *, 1) = NULL; return d->ds ? give(d->ds, P(void *, 1)) : NOTFOUND; }

// ======== chuỗi hoán đổi ========
static void mode_now(u32 o[4]) { u32 w = (u32)GC("user32", "GetSystemMetrics", 0), h = (u32)GC("user32", "GetSystemMetrics", 1); o[0] = w ? w : 1920; o[1] = h ? h : 1080; o[2] = 60; o[3] = 22; }
static void gamma_set(Dev9 *d, const u8 *p) { memcpy(d->gamma, p, 1536); d->gamma_on = false; for (int k = 0; k < 768; k++) { u16 v; memcpy(&v, p + 2 * k, 2); int id = (k & 255) * 257; if (abs((int)v - id) > 128) d->gamma_on = true; } d->gamma_dirty = true; }
static void gfx_lost(Dev9 *d) { d->dirty = DI_ALL; d->vsv = d->psv = NULL; } // vừa vẽ bằng trạng thái riêng của lớp này
static bool tone_ready(Dev9 *d) { // bảng gamma 256 ô và hai shader ghép từ token
    static const u32 vs[] = { 0xfffe0200, 0x0200001f, 0x80000000, 0x900f0000, 0x0200001f, 0x80000005, 0x900f0001, 0x02000001, 0xc00f0000, 0x90e40000, 0x02000001, 0xe00f0000, 0x90e40001, 0xffff };
    static const u32 ps[] = { 0xffff0200, 0x05000051, 0xa00f0000, 0x3f7f0000, 0x3b000000, 0x3f800000, 0x3f000000, // c0 = 255/256, 0.5/256, 1, 0.5
        0x0200001f, 0x80000000, 0xb0030000, 0x0200001f, 0x90000000, 0xa00f0800, 0x0200001f, 0x90000000, 0xa00f0801, 0x03000042, 0x800f0000, 0xb0e40000, 0xa0e40800,
        0x04000004, 0x800f0000, 0x80e40000, 0xa0000000, 0xa0550000, 0x02000001, 0x80030001, 0x80000000, 0x02000001, 0x80030002, 0x80550000, 0x02000001, 0x80030003, 0x80aa0000,
        0x03000042, 0x800f0001, 0x80e40001, 0xa0e40801, 0x03000042, 0x800f0002, 0x80e40002, 0xa0e40801, 0x03000042, 0x800f0003, 0x80e40003, 0xa0e40801,
        0x02000001, 0x80020001, 0x80550002, 0x02000001, 0x80040001, 0x80aa0003, 0x02000001, 0x80080001, 0xa0aa0000, 0x02000001, 0x800f0800, 0x80e40001, 0xffff };
    if (!d->gvs) { ShOpts o = { 0 }; gfx_opts(d->v, &o); o.point_size = true; Shader x; if (shader_sm3(vs, COUNT(vs), &o, &x)) { d->gvs = gshader_new(d->v, &x); shader_free(&x); } o.point_size = false; if (shader_sm3(ps, COUNT(ps), &o, &x)) { d->gps = gshader_new(d->v, &x); shader_free(&x); } else fprintf(stderr, "d3d9: gamma: %s\n", x.err);
        d->gcb = gbuf_new(d->v, 4096, G_CONST, G_DEFAULT, (u8[4096]){ 0 }); VkSamplerCreateInfo i = { .sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO, .addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE, .addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE, .addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE, .maxAnisotropy = 1 }; d->gsm = gsamp_new(d->v, &i, (float[4]){ 0, 0, 0, 0 });
        GTexDesc q = { 256, 1, 1, 1, 1, 1, 2, F_(R16G16B16A16_UNORM), G_SRV, G_DEFAULT }; d->lut = gtex_new(d->v, &q, NULL); if (d->lut) { GViewDesc v = { .tex = d->lut, .type = VK_IMAGE_VIEW_TYPE_2D, .fmt = q.fmt, .mips = 1, .layers = 1 }; d->lutv = gview_new(d->v, &v, G_SRV); } }
    if (!d->gvs || !d->gps || !d->gcb || !d->gsm || !d->lutv) return false;
    if (d->gamma_dirty) { u16 px[256][4]; for (int k = 0; k < 256; k++) { for (int j = 0; j < 3; j++) memcpy(&px[k][j], d->gamma + 512 * j + 2 * k, 2); px[k][3] = 0xffff; } gfx_update_tex(d->g, d->lut, 0, 0, &(VkOffset3D){ 0, 0, 0 }, &(VkExtent3D){ 256, 1, 1 }, px, 2048, 2048); d->gamma_dirty = false; }
    return true;
}
static bool tone_draw(Dev9 *d, GTex *to, GTex *from, VkFormat fmt, u32 w, u32 h) {
    if (!tone_ready(d)) return false; GViewDesc v = { .tex = to, .type = VK_IMAGE_VIEW_TYPE_2D, .fmt = fmt, .mips = 1, .layers = 1 }; GView *rv = gview_new(d->v, &v, G_RT); v.tex = from; GView *sv = gview_new(d->v, &v, G_SRV); void *p; u32 off; bool ok = false;
    static const float q[4][8] = { { -1, 1, 0, 1, 0, 0, 0, 1 }, { 1, 1, 0, 1, 1, 0, 0, 1 }, { -1, -1, 0, 1, 0, 1, 0, 1 }, { 1, -1, 0, 1, 1, 1, 0, 1 } };
    if (rv && sv && ring(d, &d->rv, G_VERTEX, sizeof q, &p, &off)) {
        memcpy(p, q, sizeof q); gfx_unmap_buf(d->g, d->rv.b); gfx_targets(d->g, (GView *const[]){ rv }, 1, NULL); gfx_shader(d->g, SH_VS, d->gvs); gfx_shader(d->g, SH_PS, d->gps); for (u32 k = 0; k < 3; k++) { gfx_cbuf(d->g, SH_VS, k, d->gcb, 0, 4096); gfx_cbuf(d->g, SH_PS, k, d->gcb, 0, 4096); }
        gfx_srv(d->g, SH_PS, 0, sv); gfx_srv(d->g, SH_PS, 1, d->lutv); gfx_sampler(d->g, SH_PS, 0, d->gsm); gfx_sampler(d->g, SH_PS, 1, d->gsm);
        GAttr a[2] = { { .loc = 0, .slot = 0, .off = 0, .fmt = F_(R32G32B32A32_SFLOAT) }, { .loc = 1, .slot = 0, .off = 16, .fmt = F_(R32G32B32A32_SFLOAT) } }; gfx_input(d->g, a, 2); gfx_vbuf(d->g, 0, d->rv.b, off, 32); gfx_topology(d->g, VK_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP, 0, false);
        GBlend b = { .sample_mask = ~0u }; b.rt[0].mask = 15; gfx_blend(d->g, &b); GDepth z = { 0 }; gfx_depth(d->g, &z); GRaster r = { .depth_clip = 1 }; gfx_raster(d->g, &r); VkViewport vp = { 0, 0, (float)w, (float)h, 0, 1 }; VkRect2D sc = { { 0, 0 }, { w, h } }; gfx_viewports(d->g, &vp, 1); gfx_scissors(d->g, &sc, 1); gfx_draw(d->g, 4, 1, 0, 0); ok = true;
    }
    gfx_lost(d); if (rv) gview_free(rv); if (sv) gview_free(sv); return ok;
}
static void bb_rotate(Chain *ch) { // FLIP nhiều buffer: nội dung xoay một nấc, đối tượng giữ nguyên chỗ
    for (int k = 0; k < ch->n; k++) { Tex *a = ch->bb[k], *b = k + 1 < ch->n ? ch->bb[k + 1] : ch->fr; Surf *x = &a->subs[0], *y = &b->subs[0];
#define SWP(p, q) do { __typeof__(p) t_ = p; p = q; q = t_; } while (0)
        SWP(a->g, b->g); SWP(a->sys, b->sys); SWP(a->st[0], b->st[0]); SWP(a->srv[0], b->srv[0]); SWP(a->srv[1], b->srv[1]); SWP(x->rtv[0], y->rtv[0]); SWP(x->rtv[1], y->rtv[1]); }
    ch->r.dev->dirty |= DI_RT | DI_TEX;
}
static Rect whole_or(const Rect *r, i32 w, i32 h) { Rect o = r ? *r : (Rect){ 0, 0, w, h }; clip_rect(&o, (Rect){ 0, 0, w, h }); return o; }
static u32 chain_present(Chain *ch, const Rect *sr, const Rect *dr, u64 wnd, u32 flags) {
    Dev9 *d = ch->r.dev; bool flip = ch->pp.swap == 2 || ch->pp.swap == 5; if (d->lost) return INVALIDCALL; // Windows còn từ chối khi đang giữa BeginScene và EndScene mà ảnh đích là buffer của chuỗi này; engine vẫn trình (d9.exe trong bộ tự kiểm dựa vào vậy)
    if ((flip && (sr || dr)) || (d->ex && flags & 0x100 && ch->pp.swap != 5)) return INVALIDCALL; if (flags & 2) return 0; // D3DPRESENT_TEST
    if ((sr && (sr->r <= sr->l || sr->b <= sr->t)) || (dr && (dr->r <= dr->l || dr->b <= dr->t))) return 0; // ô rỗng: không có gì để trình
    d->frame++; if (d->idle_first) idle_run(d);
    if (!wnd) wnd = ch->pp.hwnd ? ch->pp.hwnd : d->focus; if (!ch->swap || wnd != ch->swap_wnd) { if (ch->swap) { gfx_finish(d->g); swap_free(ch->swap); } ch->swap = swap_new(d->v, wnd); ch->swap_wnd = wnd; }
    if (!ch->swap) return 0; Tex *t = ch->bb[0]; tex_flush(t); GTex *g = t->g; u32 w = t->w, h = t->h;
    if (t->ms > 1) { if (!ch->single) { GTexDesc q = { t->w, t->h, 1, 1, 1, 1, 2, t->vk, G_SRV | G_RT, G_DEFAULT }; ch->single = gtex_new(d->v, &q, NULL); } if (ch->single) { gfx_resolve(d->g, ch->single, 0, 0, t->g, 0, 0, t->vk); g = ch->single; } }
    bool rects = sr || dr;
    if (rects) { // ô nguồn, ô đích: ghép vào ảnh cỡ cửa sổ, phần ngoài ô đích giữ khung trước
        int cw = 0, chh = 0; gui_client_size(wnd, &cw, &chh); Rect a = whole_or(sr, (i32)w, (i32)h); if (cw < 1 || chh < 1) { cw = (int)w; chh = (int)h; } Rect b = dr ? *dr : (Rect){ 0, 0, cw, chh }; if (a.r <= a.l || a.b <= a.t || b.r <= b.l || b.b <= b.t) return INVALIDCALL;
        Rect lim = b; clip_rect(&lim, (Rect){ 0, 0, cw, chh }); if (lim.r <= lim.l || lim.b <= lim.t) return 0;
        if (memcmp(&lim, &b, sizeof b)) { float fx = (float)(a.r - a.l) / (float)(b.r - b.l), fy = (float)(a.b - a.t) / (float)(b.b - b.t); Rect n = { a.l + (i32)lrintf((float)(lim.l - b.l) * fx), a.t + (i32)lrintf((float)(lim.t - b.t) * fy), a.r - (i32)lrintf((float)(b.r - lim.r) * fx), a.b - (i32)lrintf((float)(b.b - lim.b) * fy) }; if (n.r <= n.l) n.r = n.l + 1; if (n.b <= n.t) n.b = n.t + 1; a = n; b = lim; }
        if (!ch->part || ch->part_w != cw || ch->part_h != chh) { if (ch->part) { swap_wait_latency(ch->swap, 0); gtex_free(ch->part); } GTexDesc q = { (u32)cw, (u32)chh, 1, 1, 1, 1, 2, t->vk, G_SRV | G_RT, G_DEFAULT }; ch->part = gtex_new(d->v, &q, NULL); ch->part_w = cw; ch->part_h = chh; if (ch->part) { GViewDesc v = { .tex = ch->part, .type = VK_IMAGE_VIEW_TYPE_2D, .fmt = t->vk, .mips = 1, .layers = 1 }; GView *cv = gview_new(d->v, &v, G_RT); VkClearColorValue zc = { .float32 = { 0, 0, 0, 1 } }; if (cv) { gfx_clear_color(d->g, cv, &zc, NULL, 0); gview_free(cv); } } }
        if (ch->part) { GViewDesc v = { .tex = g, .type = VK_IMAGE_VIEW_TYPE_2D, .fmt = t->vk, .mips = 1, .layers = 1 }; GView *sv = gview_new(d->v, &v, G_SRV); v.tex = ch->part; GView *dv = gview_new(d->v, &v, G_RT);
            if (sv && dv) { VkRect2D p = { { b.l, b.t }, { (u32)(b.r - b.l), (u32)(b.b - b.t) } }, q = { { a.l, a.t }, { (u32)(a.r - a.l), (u32)(a.b - a.t) } }; gfx_blit(d->g, dv, &p, sv, &q, p.extent.width != q.extent.width || p.extent.height != q.extent.height); g = ch->part; w = (u32)cw; h = (u32)chh; }
            if (sv) gview_free(sv); if (dv) gview_free(dv); gfx_lost(d); }
    }
    if (d->gamma_on && !ch->pp.windowed) { // bảng gamma chỉ có tác dụng toàn màn hình, như Windows
        const GTexDesc *k = ch->tone ? gtex_desc(ch->tone) : NULL; if (!k || k->w != w || k->h != h) { if (ch->tone) { swap_wait_latency(ch->swap, 0); gtex_free(ch->tone); } GTexDesc q = { w, h, 1, 1, 1, 1, 2, t->vk, G_SRV | G_RT, G_DEFAULT }; ch->tone = gtex_new(d->v, &q, NULL); }
        if (ch->tone && tone_draw(d, ch->tone, g, t->vk, w, h)) g = ch->tone;
    }
    u32 iv = ch->pp.interval; int n = iv >> 31 || flags & 0x200 ? 0 : iv >= 2 && iv <= 8 ? iv == 2 ? 2 : iv == 4 ? 3 : 4 : 1; ch->presents++; if (d->skips) { atomic_fetch_add_explicit(&vg_opt_hits[OPT_GPU_DEDUP], d->skips, memory_order_relaxed); d->skips = 0; } u32 r = gfx_present(d->g, ch->swap, g, n); if (!r) METRIC_API(9); if (ch->fr) bb_rotate(ch); d->dirty |= DI_RT; return r >> 31 ? 0 : r == 0x087A0001 && d->ex ? 0x08760878 : 0;
}
static void chain_drop(Chain *ch) { if (ch->swap) { gfx_finish(ch->r.dev->g); swap_wait_latency(ch->swap, 0); } /* lệnh chép ra màn hình còn đọc các ảnh này */ if (ch->fr) { unhold(ch->fr); ch->fr = NULL; } for (int k = 0; k < ch->n; k++) if (ch->bb[k]) { ch->bb[k]->container = NULL; unhold(ch->bb[k]); ch->bb[k] = NULL; } if (ch->single) gtex_free(ch->single); if (ch->part) gtex_free(ch->part); if (ch->tone) gtex_free(ch->tone); ch->single = ch->part = ch->tone = NULL; ch->n = 0; }
static bool mode_has(u32 w, u32 h);
// Kiểm tham số trước khi đụng tới thiết bị
static u32 pp_check(bool ex, bool d8, const PP *p) {
    const Fmt *f = fmt_find(p->fmt), *z = p->auto_ds ? fmt_find(p->ds_fmt) : NULL; u32 iv = p->interval;
    if (p->swap < 1 || p->swap > 5 || (p->swap > 3 && !ex) || p->count > (ex ? 30u : 3u) || (p->swap == 3 && p->count > 1) || p->ms > 16) return INVALIDCALL;
    if (p->ms && (p->swap != 1 || p->flags & 1)) return INVALIDCALL; if (p->fmt ? !f || !f->rt : !p->windowed) return INVALIDCALL; if (p->auto_ds && (!z || !z->depth)) return INVALIDCALL;
    if (!d8 && ((iv != 0 && iv != 1 && iv != 2 && iv != 4 && iv != 8 && iv != 0x80000000u) || (p->windowed && (iv == 2 || iv == 4 || iv == 8 || p->hz)))) return INVALIDCALL;
    return p->windowed || mode_has(p->w, p->h) ? 0 : INVALIDCALL;
}
static u32 chain_fill(Chain *ch, PP *pp) {
    Dev9 *d = ch->r.dev; u32 m[4]; mode_now(m); if (!pp->hwnd) pp->hwnd = d->focus;
    if (pp->windowed) { int w = 0, h = 0; gui_client_size(pp->hwnd, &w, &h); if (!pp->w) pp->w = w > 0 ? (u32)w : 8; if (!pp->h) pp->h = h > 0 ? (u32)h : 8; if (!pp->fmt) pp->fmt = 22; } else if (!pp->w || !pp->h) return INVALIDCALL;
    if (!pp->count) pp->count = 1; if (pp->count > 3 && !d->ex) return INVALIDCALL; const Fmt *f = fmt_find(pp->fmt); if (!f || !f->rt) return INVALIDCALL; ch->pp = *pp; int n = pp->count > 4 ? 4 : (int)pp->count;
    for (int k = 0; k < n; k++) { u32 e = tex_new(d, K_BARE, pp->w, pp->h, 1, 1, USE_RT, pp->fmt, POOL_DEFAULT, ms_real(d, pp->ms, false), pp->flags & 1, false, &ch->bb[k]); if (e) return e; ch->bb[k]->container = ch; ch->bb[k]->r.vol = true; ch->n = k + 1; }
    if (pp->swap == 2 && !d->d8) { u32 e = tex_new(d, K_BARE, pp->w, pp->h, 1, 1, USE_RT, pp->fmt, POOL_DEFAULT, ms_real(d, pp->ms, false), pp->flags & 1, false, &ch->fr); if (e) return e; }
    if (!pp->windowed && pp->hwnd) { GC("user32", "SetWindowLongPtrA", pp->hwnd, (u64)-16, 0x90000000u); GC("user32", "SetWindowPos", pp->hwnd, 0, 0, 0, pp->w, pp->h, 0x60); }
    return 0;
}
static void chain_destroy(Res *r) { Chain *ch = (Chain *)r; Dev9 *d = r->dev; chain_drop(ch); if (ch->swap) { gfx_finish(d->g); swap_free(ch->swap); } for (int k = 0; k < 8; k++) if (d->extra[k] == ch) d->extra[k] = NULL; free(ch); }
#define CH Chain *ch = P(Chain, 0); Dev9 *d = ch->r.dev; lock(d); u32 e = 0
R(ch_present) { CH; e = chain_present(ch, P(Rect, 1), P(Rect, 2), arg(c, 3), U32(5)); unlock(d); return e; }
R(ch_front) { CH; e = front(ch, P(Surf, 1)); unlock(d); return e; }
static u32 back(Chain *ch, u32 k, void **o) { if (!o) return INVALIDCALL; *o = NULL; if (!ch || k >= (u32)ch->n) return INVALIDCALL; return give(&ch->bb[k]->subs[0], o); }
R(ch_back) { CH; e = back(ch, U32(1), P(void *, 3)); unlock(d); return e; }
static u32 raster(u32 *o) { if (!o) return INVALIDCALL; struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); u64 us = ((u64)t.tv_sec * 1000000 + (u64)t.tv_nsec / 1000) % 16667; u32 m[4]; mode_now(m); u32 l = (u32)(us * (m[1] + 45) / 16667); o[0] = l >= m[1]; o[1] = o[0] ? 0 : l; return 0; }
R(ch_raster) { return raster(P(u32, 1)); }
R(ch_mode) { if (!arg(c, 1)) return INVALIDCALL; mode_now(P(u32, 1)); return 0; }
R(ch_pp) { if (!arg(c, 1)) return INVALIDCALL; *P(PP, 1) = P(Chain, 0)->pp; return 0; }
R(ch_count) { if (!arg(c, 1) || P(Chain, 0)->pp.swap != 5) return INVALIDCALL; // chỉ FLIPEX có số đếm
    *P(u32, 1) = P(Chain, 0)->presents; return 0; }
R(ch_stats) { if (!arg(c, 1) || P(Chain, 0)->pp.swap != 5) return INVALIDCALL; memset(P(void, 1), 0, 32); *P(u32, 1) = P(Chain, 0)->presents; return 0; }
static u32 vblank(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); u64 ns = (u64)t.tv_sec * 1000000000ull + (u64)t.tv_nsec, at = (ns / 16666667 + 1) * 16666667; t.tv_sec = (time_t)(at / 1000000000); t.tv_nsec = (long)(at % 1000000000); clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &t, NULL); return 0; }
static u32 mode_ex(u32 *o, u32 *rot) { if (o && o[0] != 24) return INVALIDCALL; u32 m[4]; mode_now(m); if (o) { o[0] = 24; memcpy(o + 1, m, 16); o[5] = 1; } if (rot) *rot = 1; return 0; }
R(ch_modeex) { return mode_ex(P(u32, 1), P(u32, 2)); }
static const ApiFn v_chain[] = { r_qi, r_add, r_rel, ch_present, ch_front, ch_back, ch_raster, ch_mode, r_dev, ch_pp, ch_count, ch_stats, ch_modeex };
static u32 chain_new(Dev9 *d, PP *pp, bool pub, Chain **o) { Chain *ch = calloc(1, sizeof *ch); if (!ch) return E_OUTOFMEMORY; res_init(&ch->r, d, K_SWAP, com_vtable(d->ex ? "IDirect3DSwapChain9Ex" : "IDirect3DSwapChain9", v_chain, d->ex ? 13 : 10), chain_destroy, pub); u32 e = chain_fill(ch, pp); if (e) { if (pub) res_drop(&ch->r); else unhold(ch); return e; } *o = ch; return 0; }
static u32 auto_ds(Dev9 *d, const PP *pp) { if (!pp->auto_ds) return 0; const Fmt *f = fmt_find(pp->ds_fmt); if (!f || !f->depth) return INVALIDCALL; Tex *t; u32 e = tex_new(d, K_BARE, pp->w, pp->h, 1, 1, USE_DS, pp->ds_fmt, POOL_DEFAULT, ms_real(d, pp->ms, true), false, false, &t); if (!e) { d->auto_ds = &t->subs[0]; t->r.vol = true; } return e; }
static void defaults(Dev9 *d) { st_unbind(&d->st); for (int k = 1; k < 4; k++) set_ref(&d->rt[k], NULL); st_defaults(&d->st, d->auto_ds != NULL, d->chain->pp.w, d->chain->pp.h); set_ref(&d->rt[0], &d->chain->bb[0]->subs[0]); set_ref(&d->ds, d->auto_ds); full_view(d); d->dirty = DI_ALL; d->in_scene = false; d->clipst[0] = 0; d->clipst[1] = ~0u; d->softvp = (d->behavior & 0x20) != 0; }
static u32 do_reset(Dev9 *d, PP *pp) {
    if (!pp) return INVALIDCALL; if (!d->ex && atomic_load(&d->vol_n) > 0) { d->lost = true; d->in_scene = false; return INVALIDCALL; } // còn giữ tài nguyên DEFAULT: thiết bị nằm lại ở DEVICENOTRESET
    if (pp_check(d->ex, d->d8, pp)) { d->lost = !d->ex; d->in_scene = false; return INVALIDCALL; }
    st_unbind(&d->st); for (int k = 0; k < 4; k++) set_ref(&d->rt[k], NULL); set_ref(&d->ds, NULL); if (d->auto_ds) { unhold(d->auto_ds); d->auto_ds = NULL; } if (d->rec) { Block *b = d->rec; d->rec = NULL; res_drop(&b->r); }
    chain_drop(d->chain); u32 e = chain_fill(d->chain, pp); if (!e) e = auto_ds(d, pp); d->lost = e != 0; if (e) return e; defaults(d); return 0;
}
D(d_tcl) { return d->lost ? 0x88760869u : 0; } // D3DERR_DEVICENOTRESET
D(d_reset) { return do_reset(d, P(PP, 1)); }
D(d_present) { return chain_present(d->chain, P(Rect, 1), P(Rect, 2), arg(c, 3), 0); }
D(d_presentex) { return chain_present(d->chain, P(Rect, 1), P(Rect, 2), arg(c, 3), U32(5)); }
D(d_back) { return back(chain_of(d, U32(1)), U32(2), P(void *, 4)); }
D(d_addchain) { PP *pp = P(PP, 1); void **o = P(void *, 2); if (!pp || !o) return INVALIDCALL; *o = NULL; if (!pp->windowed || d->lost || pp_check(d->ex, false, pp)) return INVALIDCALL; int k = 0; while (k < 8 && d->extra[k]) k++; if (k == 8) return INVALIDCALL; Chain *ch; u32 e = chain_new(d, pp, true, &ch); if (!e) { d->extra[k] = ch; *o = ch; res_vol(&ch->r); } return e; }
D(d_getchain) { Chain *ch = chain_of(d, U32(1)); if (!arg(c, 2)) return INVALIDCALL; *P(void *, 2) = NULL; return ch && !U32(1) ? give(ch, P(void *, 2)) : INVALIDCALL; }
R(d_nchain) { (void)c; return 1; }
D(d_raster) { return U32(1) ? INVALIDCALL : raster(P(u32, 2)); }
R(d_setgamma) { Dev9 *d = P(Dev9, 0); if (arg(c, 3)) { lock(d); gamma_set(d, P(u8, 3)); unlock(d); } return 0; }
R(d_getgamma) { Dev9 *d = P(Dev9, 0); if (arg(c, 2)) memcpy(P(void, 2), d->gamma, 1536); return 0; }
D(d_mode) { if (!arg(c, 2) || U32(1)) return INVALIDCALL; mode_now(P(u32, 2)); return 0; }
R(d_vblank) { return U32(1) ? INVALIDCALL : vblank(); }
D(d_state) { u64 w = arg(c, 1) ? arg(c, 1) : d->chain->pp.hwnd; return w && GC("user32", "IsIconic", w) ? 0x08760878 : 0; } // S_PRESENT_OCCLUDED
D(d_resident) { return U32(2) && !arg(c, 1) ? INVALIDCALL : 0; }
D(d_setprio) { i32 p = I32(1); if (p < -7 || p > 7) return E_INVALIDARG; d->prio = p; return 0; }
D(d_modeex) { return mode_ex(P(u32, 2), P(u32, 3)); }
D(d_vidmem) { u32 mb = (u32)d->v->gpu_memory_mb; if (mb > 4095) mb = 4095; return (mb ? mb : 1024) << 20; }
D(d_getd3d) { if (!arg(c, 1)) return INVALIDCALL; atomic_fetch_add(&d->d3d->ref, 1); *P(void *, 1) = d->d3d; return 0; }
D(d_params) { u32 *o = P(u32, 1); if (!o) return INVALIDCALL; o[0] = d->adapter; o[1] = 1; memcpy(o + 2, &d->focus, 8); o[4] = d->behavior; o[5] = 0; return 0; }
D(d_cursorprop) {
    Surf *s = P(Surf, 3); if (!s || s->t->f->d3d != 21 || (!s->t->sys && s->t->pool != POOL_MANAGED) || !sys_back(s->t, sub_of(s->t, s->layer, s->level))) return INVALIDCALL; u32 w = dim(s->t->w, s->level), h = dim(s->t->h, s->level); if (w > 256 || h > 256 || w & (w - 1) || h & (h - 1) || U32(1) >= w || U32(2) >= h) return INVALIDCALL;
    u8 *zero = proc_alloc((size_t)(w + 15) / 16 * 2 * h, true), *px = proc_alloc((size_t)w * h * 4, false); u64 *ii = proc_alloc(32, true); u32 p = tex_pitch(s->t, s->level); for (u32 y = 0; y < h; y++) memcpy(px + (size_t)w * 4 * y, s->t->sys + s->t->off[sub_of(s->t, s->layer, s->level)] + (size_t)p * y, w * 4);
    u64 mk = GC("gdi32", "CreateBitmap", w, h, 1, 1, (u64)zero), col = GC("gdi32", "CreateBitmap", w, h, 1, 32, (u64)px); u32 *q = (u32 *)ii; q[1] = U32(1); q[2] = U32(2); ii[2] = mk; ii[3] = col; u64 cur = GC("user32", "CreateIconIndirect", (u64)ii); GC("gdi32", "DeleteObject", mk); GC("gdi32", "DeleteObject", col); proc_free(zero); proc_free(px); proc_free(ii);
    if (cur) { if (d->cursor_on) GC("user32", "SetCursor", cur); if (d->cursor) GC("user32", "DestroyCursor", d->cursor); d->cursor = cur; } return 0;
}
D(d_cursorpos) { GC("user32", "SetCursorPos", arg(c, 1), arg(c, 2)); return 0; }
D(d_showcursor) { u32 o = d->cursor_on; d->cursor_on = d->cursor && U32(1); if (d->cursor) GC("user32", "SetCursor", d->cursor_on ? d->cursor : 0); return o; }

// ======== query ========
static void q_destroy(Res *r) { Query *q = (Query *)r; if (q->g) gquery_free(q->g); free(q); }
static u32 q_len(u32 t) { return t == 10 || t == 12 ? 8 : 4; }
R(q_type) { return P(Query, 0)->type; }
R(q_size) { return q_len(P(Query, 0)->type); }
R(q_issue) { Query *q = P(Query, 0); Dev9 *d = q->r.dev; u32 f = U32(1); lock(d); if (f & 2) { if (q->type == 9) { if (q->state == 1) gfx_query_end(d->g, q->g); gfx_query_begin(d->g, q->g); } q->state = 1; } if (f & 1) { if (q->type == 9 && q->state != 1) gfx_query_begin(d->g, q->g); if (q->g) gfx_query_end(d->g, q->g); q->state = 2; q->issued = true; } unlock(d); return 0; }
R(q_data) {
    Query *q = P(Query, 0); Dev9 *d = q->r.dev; u8 *o = P(u8, 1); u32 n = U32(2); if (n && !o) return INVALIDCALL; if (q->state == 1) return 1; u64 v[16] = { 0 };
    if (q->type == 11) v[0] = 0; else if (q->type == 12) v[0] = 1000000000; else { if (!q->issued) v[0] = 0xddddddddddddddddull; /* Windows trả rác này khi chưa Issue */ else { lock(d); bool ok = gfx_query_get(d->g, q->g, U32(3) & 1, v); unlock(d); if (!ok) return 1; if (q->type == 8) v[0] = 1; if (q->type == 9 && v[0] > 0xffffffffu) v[0] = 0xffffffffu; } }
    u32 k = q_len(q->type); if (n > k) n = k; if (n) memcpy(o, v, n); return 0;
}
static const ApiFn v_query[] = { r_qi, r_add, r_rel, r_dev, q_type, q_size, q_issue, q_data };
D(d_newquery) { u32 t = U32(1); void **o = P(void *, 2); if (t < 8 || t > 12) { if (o) *o = NULL; return NOTAVAILABLE; } if (!o) return 0; if (d->lost) { *o = NULL; return INVALIDCALL; } Query *q = calloc(1, sizeof *q); if (!q) return E_OUTOFMEMORY; q->type = t; if (t <= 10) { q->g = gquery_new(d->v, t == 8 ? Q_EVENT : t == 9 ? Q_OCCLUSION : Q_TIMESTAMP); if (!q->g) { free(q); return NOTAVAILABLE; } } res_init(&q->r, d, K_QUERY, com_vtable("IDirect3DQuery9", v_query, COUNT(v_query)), q_destroy, true); if (!d->d8) res_vol(&q->r); *o = q; return 0; }

#include "d3d9_vertex.h"
static u32 procverts(Dev9 *d, u32 ss, u32 ds, u32 n, Buf *o, Decl *od, u32 flags) {
    St *s = &d->st; Decl *in = s->decl; if (!o || !in || s->vs || !o->sys) return INVALIDCALL; Elem tmp[20]; const Elem *oe; u32 ost = 0; int on; if (od) { oe = od->e; on = od->n - 1; for (int k = 0; k < on; k++) { u32 q = oe[k].off + decl_size(oe[k].type); if (q > ost) ost = q; } } else { if (!o->fvf) return INVALIDCALL; on = fvf_decl(o->fvf, tmp, &ost) - 1; oe = tmp; }
    if (!ost || ((u64)ds+n)*ost>o->size || (u64)ss+n>UINT32_MAX) return INVALIDCALL;
    float constants[FFV_N][4]={{0}}; ff_fill(s,constants);
    for (u32 j=0;j<n;j++) {
        float screen[4]={0}; u32 colors[2]={0};
        if (!pv_transform(s,constants,ss+j,screen,colors)) return INVALIDCALL;
        for (int k=0;k<on;k++) {
            u32 size=decl_size(oe[k].type), usage=oe[k].usage;
            u8 *dst=o->sys+((u64)ds+j)*ost+oe[k].off;
            if (usage==9 || !usage) memcpy(dst,screen,size<16?size:16);
            else if (usage==10 && s->rs[137] && oe[k].index<2 && oe[k].type==4)
                memcpy(dst,&colors[oe[k].index],4);
            else if (!(flags&1)) {
                const Elem *e=decl_get(in,usage,oe[k].index);
                const u8 *src=pv_src(s,e,ss+j);
                if (e && !src) return INVALIDCALL;
                if (src) { u32 len=decl_size(e->type); memmove(dst,src,len<size?len:size); }
            }
        }
    }
    u32 lo = ds * ost, hi = lo + n * ost; if (o->hi <= o->lo) { o->lo = lo; o->hi = hi; } else { if (lo < o->lo) o->lo = lo; if (hi > o->hi) o->hi = hi; } (void)flags; return 0;
}
D(d_procverts) { return procverts(d, U32(1), U32(2), U32(3), P(Buf, 4), P(Decl, 5), U32(6)); }

// ======== khả năng của thiết bị ========
static void caps_fill(Dev *v, u32 ad, u32 *o) {
    memset(o, 0, 76 * 4); u32 mx = v->props.limits.maxImageDimension2D; if (mx > 16384) mx = 16384; float *f = (float *)o;
    o[0] = 1; o[1] = ad; o[2] = 0x20000; o[3] = 0x20000000u | 0x40000000u | 0x20000u | 0x80000u; o[4] = 0x100 | 0x80 | 0x20; o[4] |= 0x200; o[5] = 0x8000000Fu; o[6] = 1;
    o[7] = 0x10 | 0x20 | 0x40 | 0x80 | 0x100 | 0x200 | 0x400 | 0x800 | 0x2000 | 0x8000 | 0x10000 | 0x80000 | 0x100000; // DevCaps
    o[8] = 0x2 | 0x10 | 0x20 | 0x40 | 0x80 | 0x100 | 0x200 | 0x800 | 0x1000 | 0x2000 | 0x4000 | 0x20000 | 0x40000 | 0x80000 | 0x100000 | 0x200000; // PrimitiveMisc
    o[9] = 0x1 | 0x10 | 0x80 | 0x100 | 0x2000 | 0x10000 | 0x20000 | 0x100000 | 0x200000 | 0x1000000 | 0x2000000 | 0x4000000 | 0x10000000; // Raster
    o[10] = 0xff; o[11] = 0x3fff; o[12] = 0x3fff; o[13] = 0xff; o[14] = 0x8 | 0x200 | 0x4000 | 0x80000;
    o[15] = 0x1 | 0x4 | 0x80 | 0x400 | 0x800 | 0x2000 | 0x4000 | 0x8000 | 0x10000; // Texture: PERSPECTIVE, ALPHA, PALETTE.., PROJECTED, CUBEMAP, VOLUMEMAP, MIPMAP, MIPVOLUME, MIPCUBE
    o[16] = 0x3030700; o[17] = 0x3030700; o[18] = 0x3030700; o[19] = o[20] = 0x3f; o[21] = 0x3f; o[22] = o[23] = mx; o[24] = v->props.limits.maxImageDimension3D > 2048 ? 2048 : v->props.limits.maxImageDimension3D; o[25] = 8192; o[26] = mx; o[27] = 16; f[28] = 1e10f; f[29] = f[30] = -32768; f[31] = f[32] = 32768; f[33] = 0;
    o[34] = 0x1ff; o[35] = 8 | 0x100000; o[36] = 0x3feffff; o[37] = 8; o[38] = 8; o[39] = 0x1 | 0x2 | 0x8 | 0x10 | 0x20 | 0x100 | 0x200; o[40] = 8; o[41] = 6; o[42] = 4; o[43] = FFV_COUNT-1; f[44] = fminf(v->props.limits.pointSizeRange[1], 256); o[45] = 0x555555; o[46] = 0xffffff; o[47] = 16; o[48] = 508;
    o[49] = 0xfffe0300; o[50] = 256; o[51] = 0xffff0300; f[52] = 3.402823466e38f; o[53] = 0x1 | 0x10 | 0x40; f[54] = 0; o[56] = 0; o[57] = 0; o[58] = 1; o[59] = 0x3ff; o[60] = 4; o[61] = 0x3000300;
    o[62] = 1; o[63] = 24; o[64] = 32; o[65] = 4; o[66] = 31; o[67] = 24; o[68] = 32; o[69] = 4; o[70] = 512; o[71] = 0x3030700 & 0x1010100; o[72] = 65535; o[73] = 65535; o[74] = 32768; o[75] = 32768;
}
D(d_caps) { if (!arg(c, 1)) return INVALIDCALL; caps_fill(d->v, d->adapter, P(u32, 1)); return 0; }

R(d_qi) { Dev9 *d = P(Dev9, 0); const Guid *g = P(Guid, 1); void **o = P(void *, 2); if (!o) return E_POINTER; *o = NULL; if (!guid_eq(g, &IID_UNK) && !IS(Device) && !(d->ex && IS(DeviceEx))) return E_NOINTERFACE; atomic_fetch_add(&d->ref, 1); *o = d; return 0; }
R(d_add) { return (u64)atomic_fetch_add(&P(Dev9, 0)->ref, 1) + 1; }
static u32 d3d_release(D3D *o) { int n = atomic_fetch_sub(&o->ref, 1) - 1; if (!n) free(o); return (u32)n; }
static u32 dev_release(Dev9 *d) {
    int n = atomic_fetch_sub(&d->ref, 1) - 1; if (n || d->dying) return (u32)n; d->dying = true; atomic_store(&d->ref, 1000);
    lock(d); if (d->rec) { unhold(d->rec); d->rec = NULL; } st_unbind(&d->st); for (int k = 0; k < 4; k++) set_ref(&d->rt[k], NULL); set_ref(&d->ds, NULL); if (d->auto_ds) unhold(d->auto_ds); if (d->chain) unhold(d->chain); for (int k = 0; k < d->fvf_n; k++) unhold(d->fvfs[k]);
    if (d->g) { gfx_shader(d->g, SH_VS, NULL); gfx_shader(d->g, SH_PS, NULL); gfx_finish(d->g); }
    for (int k = 0; k < 64; k++) { for (int j = 0; j < 2; j++) for (FfVar *v = j ? d->ffvs[k] : d->ffps[k]; v;) { FfVar *x = v->next; if (v->var.g) gshader_free(v->var.g); free(v); v = x; } for (SampC *s = d->samps[k]; s;) { SampC *x = s->next; if (s->g) gsamp_free(s->g); free(s); s = x; } }
    for (int k = 0; k < 3; k++) { if (d->cbv[k]) gbuf_free(d->cbv[k]); if (d->cbp[k]) gbuf_free(d->cbp[k]); if (d->dummyv[k]) gview_free(d->dummyv[k]); if (d->dummy[k]) gtex_free(d->dummy[k]); } if (d->cbff) gbuf_free(d->cbff); if (d->zero) gbuf_free(d->zero); if (d->rv.b) gbuf_free(d->rv.b); if (d->ri.b) gbuf_free(d->ri.b);
    d8_free(d); free(d->pals); free(d->wvn); if (d->lutv) gview_free(d->lutv); if (d->lut) gtex_free(d->lut); if (d->gvs) gshader_free(d->gvs); if (d->gps) gshader_free(d->gps); if (d->gcb) gbuf_free(d->gcb); if (d->gsm) gsamp_free(d->gsm);
    if (d->g) gfx_free(d->g); unlock(d); d3d_release(d->d3d); pthread_mutex_destroy(&d->mu); free(d); return 0;
}
R(d_rel) { return dev_release(P(Dev9, 0)); }
D(d_newrtex) { return d_newrt_(d, c); } D(d_newdsex) { return d_newds_(d, c); } D(d_newplainex) { return d_newplain_(d, c); }
D(d_setlat) { if (U32(1) > 30) return INVALIDCALL; d->latency = U32(1) + 1; return 0; } D(d_getlat) { if (!arg(c, 1)) return INVALIDCALL; *P(u32, 1) = d->latency ? d->latency - 1 : 3; return 0; }
D(d_getprio) { if (!arg(c, 1)) return INVALIDCALL; *P(i32, 1) = d->prio; return 0; }
static const ApiFn v_dev[] = { d_qi, d_add, d_rel, d_tcl, d_vidmem, d_ok, d_getd3d, d_caps, d_mode, d_params, d_cursorprop, d_cursorpos, d_showcursor, d_addchain, d_getchain, d_nchain, d_reset, d_present, d_back, d_raster, d_ok, d_setgamma, d_getgamma,
    d_newtex, d_newvol, d_newcube, d_newvb, d_newib, d_newrt, d_newds, d_updsurf, d_updtex, d_getrtdata, d_front, d_stretch, d_fill, d_newplain, d_setrt, d_getrt, d_setds, d_getds, d_begin, d_end, d_clear, d_setmat, d_getmat, d_mulmat, d_setvp, d_getvp, d_setmtl, d_getmtl, d_setlight, d_getlight, d_lighton, d_getlighton, d_setclip, d_getclip,
    d_setrs, d_getrs, d_newsb, d_beginsb, d_endsb, d_setclipst, d_getclipst, d_gettex, d_settex, d_gettss, d_settss, d_getsamp, d_setsamp, d_validate, d_setpal, d_getpal, d_setcurpal, d_getcurpal, d_setsc, d_getsc, d_setsoft, d_getsoft, d_setnp, d_getnp, d_draw, d_draw_ix, d_draw_up, d_draw_ixup, d_procverts,
    d_newdecl, d_setdecl, d_getdecl, d_setfvf, d_getfvf, d_newvs, d_setvs, d_getvs, c_vf_set, c_vf_get, c_vi_set, c_vi_get, c_vb_set, c_vb_get, d_setstream, d_getstream, d_setfreq, d_getfreq, d_setix, d_getix, d_newps, d_setps, d_getps, c_pf_set, c_pf_get, c_pi_set, c_pi_get, c_pb_set, c_pb_get, d_rectpatch, d_tripatch, d_delpatch, d_newquery,
    d_notimpl, d_compose, d_presentex, d_getprio, d_setprio, d_vblank, d_resident, d_setlat, d_getlat, d_state, d_newrtex, d_newplainex, d_newdsex, d_reset, d_modeex };
_Static_assert(sizeof v_dev / sizeof *v_dev == 134, "bảng IDirect3DDevice9Ex lệch");

// ======== IDirect3D9 ========
R(o_qi) { D3D *o = P(D3D, 0); const Guid *g = P(Guid, 1); void **p = P(void *, 2); if (!p) return E_POINTER; *p = NULL; if (!guid_eq(g, &IID_UNK) && !IS(D3D9) && !(o->ex && IS(D3D9Ex))) return E_NOINTERFACE; atomic_fetch_add(&o->ref, 1); *p = o; return 0; }
R(o_add) { return (u64)atomic_fetch_add(&P(D3D, 0)->ref, 1) + 1; }
R(o_rel) { return d3d_release(P(D3D, 0)); }
R(o_ok) { (void)c; return 0; }
R(o_one) { (void)c; return 1; }
R(o_ident) { // tên, số card và phiên bản driver lấy cùng nguồn với DXGI, registry và WMI
    u8 *o = P(u8, 3); Dev *v = dev_get(); if (!o || U32(1)) return INVALIDCALL; const VigilGpuProfile *g = vigil_gpu_profile(); memset(o, 0, 1104); snprintf((char *)o, 512, "vigil9.dll"); snprintf((char *)o + 512, 512, "%s", g->name); snprintf((char *)o + 1024, 32, "\\\\.\\DISPLAY1"); u32 q[6] = { VIGIL_DISPLAY_VERSION_LOW, VIGIL_DISPLAY_VERSION_HIGH, g->vendor, g->device, 0, 0 }; memcpy(o + 1056, q, 24); if (v) memcpy(o + 1080, v->props.pipelineCacheUUID, 16); o[1096] = 1; return 0; }
static const u16 modes[][2] = { { 640, 480 }, { 720, 480 }, { 800, 600 }, { 1024, 768 }, { 1152, 864 }, { 1280, 720 }, { 1280, 768 }, { 1280, 800 }, { 1280, 960 }, { 1280, 1024 }, { 1360, 768 }, { 1366, 768 }, { 1440, 900 }, { 1600, 900 }, { 1600, 1200 }, { 1680, 1050 }, { 1920, 1080 }, { 1920, 1200 }, { 2560, 1440 }, { 2560, 1600 }, { 3840, 2160 } };
static int mode_list(u32 want, u32 out[4]) { // xếp tăng theo rộng rồi cao, chế độ đang dùng chen vào đúng chỗ
    u32 m[4]; mode_now(m); int n = 0; bool put = false;
#define MODE(W, H) do { if ((u32)n == want && out) { out[0] = W; out[1] = H; out[2] = 60; out[3] = 22; } n++; } while (0)
    for (int k = 0; k < COUNT(modes); k++) { u32 w = modes[k][0], h = modes[k][1]; if (!put && (w > m[0] || (w == m[0] && h >= m[1]))) { MODE(m[0], m[1]); put = true; } if ((w > m[0] && w > 1920) || (h > m[1] && h > 1080) || (w == m[0] && h == m[1])) continue; MODE(w, h); }
    if (!put) MODE(m[0], m[1]);
    return n;
}
// Màn hình của engine co giãn được mọi cỡ, nên nhận cả cỡ không có trong danh sách (cấu hình tự đặt theo máy), miễn không nhỏ hơn cỡ nhỏ nhất 320x200
static bool mode_has(u32 w, u32 h) { return w >= 320 && h >= 200 && w <= 16384 && h <= 16384; }
static bool mode_fmt(u32 f) { return f == 22 || f == 23; } // định dạng của màn hình; 16 bit giữ lại cho game cũ, như lớp tương thích của Windows
R(o_nmode) { return U32(1) || !mode_fmt(U32(2)) ? 0 : (u64)mode_list(~0u, NULL); }
R(o_enum) { u32 *o = P(u32, 4); if (!o || U32(1) || !mode_fmt(U32(2)) || U32(3) >= (u32)mode_list(~0u, NULL)) return INVALIDCALL; mode_list(U32(3), o); o[3] = U32(2); return 0; }
R(o_mode) { if (!arg(c, 2) || U32(1)) return INVALIDCALL; mode_now(P(u32, 2)); return 0; }
static u32 dev_type(u32 t) { return t < 1 || t > 4 ? INVALIDCALL : t == 3 ? NOTAVAILABLE : 0; } // HAL, REF; SW cần máy vẽ do chương trình đăng ký
static bool screen_fmt(u32 a) { return a == 22 || a == 23 || a == 24; }
R(o_type) { // định dạng màn hình, định dạng buffer sau
    u32 a = U32(3), b = U32(4), e = dev_type(U32(2)); if (U32(1)) return INVALIDCALL; if (e) return e; bool win = U32(5); if (!b && !win) return INVALIDCALL; if (!b) b = a;
    if (win) return screen_fmt(a) && (screen_fmt(b) || b == 21 || b == 25 || b == 35) ? 0 : NOTAVAILABLE;
    return (a == 22 && (b == 22 || b == 21)) || (a == 23 && b == 23) || (a == 24 && (b == 24 || b == 25)) || (a == 35 && b == 35) ? 0 : NOTAVAILABLE; // toàn màn hình không đổi định dạng
}
R(o_format) {
    u32 a = U32(3), us = U32(4), rt = U32(5), f = U32(6), e = dev_type(U32(2)); Dev *v = dev_get(); if (U32(1) || !v || e) return e ? e : INVALIDCALL; if (!a || !f || rt < RT_SURFACE || rt > RT_CUBETEX) return INVALIDCALL; if (!screen_fmt(a) && a != 35) return NOTAVAILABLE;
    if ((us & (USE_RT | USE_DS)) == (USE_RT | USE_DS)) return INVALIDCALL; const Fmt *q = fmt_find(f); if (!q) return NOTAVAILABLE;
    if (us & USE_DS) { if (!q->depth) return INVALIDCALL; if (rt == RT_VOLTEX || rt == RT_CUBETEX) return NOTAVAILABLE; return vk_can(v, depth_real(v, q->vk), VK_FORMAT_FEATURE_DEPTH_STENCIL_ATTACHMENT_BIT) ? 0 : NOTAVAILABLE; }
    if (q->conv == CV_RGB24) return NOTAVAILABLE; // không card nào đọc thẳng ảnh 24 bit
    if (q->depth) return rt == RT_TEXTURE ? 0 : NOTAVAILABLE; if (q->conv == CV_NULL) return us & USE_RT ? 0 : NOTAVAILABLE; if ((q->conv == CV_YUY2 || q->conv == CV_UYVY) && rt != RT_SURFACE && rt != RT_TEXTURE) return NOTAVAILABLE;
    VkFormatFeatureFlags need = VK_FORMAT_FEATURE_SAMPLED_IMAGE_BIT; if (us & USE_RT) { if (!q->rt) return NOTAVAILABLE; need |= VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT; } if (us & 0x80000) need |= VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BLEND_BIT; if (us & 0x20000) need |= VK_FORMAT_FEATURE_SAMPLED_IMAGE_FILTER_LINEAR_BIT; if (us & 0x30000 && !q->srgb && us & 0x10000) return NOTAVAILABLE;
    if ((us & 0x10000 || us & 0x40000) && !q->srgb) return NOTAVAILABLE; VkFormat vf = bc_block(q->vk) && !v->bc ? F_(B8G8R8A8_UNORM) : q->vk; if (!vk_can(v, vf, need)) return NOTAVAILABLE; if (us & USE_AUTOGEN && !vk_can(v, vf, VK_FORMAT_FEATURE_COLOR_ATTACHMENT_BIT)) return 0x0876086Fu; return 0;
}
static u32 ms_check(u32 f, u32 ms) { Dev *v = dev_get(); const Fmt *q = fmt_find(f); if (!v || !f || ms > 16) return INVALIDCALL; if (!q) return NOTAVAILABLE; if (ms < 2) return 0; VkSampleCountFlags a = q->depth ? v->props.limits.framebufferDepthSampleCounts : v->props.limits.framebufferColorSampleCounts; return (q->depth || q->rt) && (ms == 2 || ms == 4 || ms == 8) && a & ms ? 0 : NOTAVAILABLE; }
R(o_ms) { if (U32(1)) return INVALIDCALL; if (arg(c, 6)) *P(u32, 6) = 1; return ms_check(U32(3), U32(5)); }
R(o_dsmatch) { const Fmt *a = fmt_find(U32(4)), *b = fmt_find(U32(5)); if (U32(1) || !U32(3) || (b && !b->depth)) return INVALIDCALL; return a && b && a->rt && b->depth ? 0 : NOTAVAILABLE; }
R(o_conv) { const Fmt *a = fmt_find(U32(3)), *b = fmt_find(U32(4)); return a && b && b->rt && !a->depth ? 0 : NOTAVAILABLE; }
R(o_caps) { Dev *v = dev_get(); if (!arg(c, 3) || U32(1)) return INVALIDCALL; if (!v) return NOTAVAILABLE; caps_fill(v, 0, P(u32, 3)); return 0; }
R(o_mon) { if (U32(1)) return 0; return GC("user32", "MonitorFromWindow", 0, 1); }
static const ApiFn v8_dev[];
static u32 dev_new(D3D *o, u64 wnd, u32 flags, PP *pp, void **out) {
    if (!pp || !out) return INVALIDCALL; *out = NULL; u32 vp = flags & 0xe0; if ((vp != 0x20 && vp != 0x40 && vp != 0x80) || (flags & 0x10 && vp != 0x40)) return INVALIDCALL; // đúng một cách xử lý đỉnh; PURE chỉ đi với phần cứng
    u32 bad = pp_check(o->ex, o->d8, pp); if (bad) return bad; Dev *v = dev_get(); if (!v) return NOTAVAILABLE; Dev9 *d = calloc(1, sizeof *d); if (!d) return E_OUTOFMEMORY; atomic_init(&d->ref, 1); d->v = v; d->ex = o->ex; d->d8 = o->d8; d->vt = o->d8 ? com_vtable("IDirect3DDevice8", v8_dev, 97) : com_vtable(o->ex ? "IDirect3DDevice9Ex" : "IDirect3DDevice9", v_dev, o->ex ? 134 : 119); d->d3d = o; atomic_fetch_add(&o->ref, 1); d->focus = wnd ? wnd : pp->hwnd; d->behavior = flags;
    pthread_mutexattr_t a; pthread_mutexattr_init(&a); pthread_mutexattr_settype(&a, PTHREAD_MUTEX_RECURSIVE); pthread_mutex_init(&d->mu, &a); pthread_mutexattr_destroy(&a); for (int k = 0; k < 256; k++) for (int j = 0; j < 3; j++) { u16 q = (u16)(k * 257); memcpy(d->gamma + 512 * j + 2 * k, &q, 2); }
    d->g = gfx_new(v); u32 e = d->g ? chain_new(d, pp, false, &d->chain) : E_OUTOFMEMORY; if (!e) e = auto_ds(d, pp); if (e) { atomic_store(&d->ref, 1); dev_release(d); return e; } defaults(d); *out = d; return 0;
}
static bool dev_ok(Cpu *c, int k) { if (arg(c, k)) *P(void *, k) = NULL; return !U32(1) && (U32(2) == 1 || U32(2) == 2 || U32(2) == 4); }
R(o_newdev) { if (!dev_ok(c, 6)) return INVALIDCALL; return dev_new(P(D3D, 0), arg(c, 3), U32(4), P(PP, 5), P(void *, 6)); }
R(o_newdevex) { if (!dev_ok(c, 7)) return INVALIDCALL; return dev_new(P(D3D, 0), arg(c, 3), U32(4), P(PP, 5), P(void *, 7)); }
static bool filt_ok(Cpu *c) { const u32 *f = P(u32, 2); return !U32(1) && (!f || (f[0] == 12 && mode_fmt(f[1]) && f[2] != 2)); } // D3DDISPLAYMODEFILTER; không có chế độ quét xen kẽ
R(o_nmodeex) { return filt_ok(c) ? (u64)mode_list(~0u, NULL) : 0; }
R(o_enumex) { u32 *o = P(u32, 4), m[4]; if (!o || !filt_ok(c) || U32(3) >= (u32)mode_list(~0u, NULL)) return INVALIDCALL; mode_list(U32(3), m); if (arg(c, 2)) m[3] = P(u32, 2)[1]; o[0] = 24; memcpy(o + 1, m, 16); o[5] = 1; return 0; }
R(o_modeex) { if (U32(1)) return INVALIDCALL; return mode_ex(P(u32, 2), P(u32, 3)); }
R(o_luid) { if (!arg(c, 2) || U32(1)) return INVALIDCALL; P(u32, 2)[0] = 0x5647; P(u32, 2)[1] = 0; return 0; }
static const ApiFn v_d3d[] = { o_qi, o_add, o_rel, o_ok, o_one, o_ident, o_nmode, o_enum, o_mode, o_type, o_format, o_ms, o_dsmatch, o_conv, o_caps, o_mon, o_newdev, o_nmodeex, o_enumex, o_modeex, o_newdevex, o_luid };
static D3D *d3d_new(bool ex) {
    if (!dev_get()) return NULL; D3D *o = calloc(1, sizeof *o); if (!o) return NULL; atomic_init(&o->ref, 1); o->ex = ex; o->vt = com_vtable(ex ? "IDirect3D9Ex" : "IDirect3D9", v_d3d, ex ? 22 : 17);
    vt_surf = com_vtable("IDirect3DSurface9", v_surf, COUNT(v_surf)); vt_vol = com_vtable("IDirect3DVolume9", v_vol, COUNT(v_vol)); vt_tex = com_vtable("IDirect3DTexture9", v_tex, COUNT(v_tex)); vt_cube = com_vtable("IDirect3DCubeTexture9", v_cube, COUNT(v_cube)); vt_voltex = com_vtable("IDirect3DVolumeTexture9", v_voltex, COUNT(v_voltex)); return o;
}
R(f_Direct3DCreate9) { u32 v = U32(0) & 0x7fffffff; return v == 32 || v == 31 || v == 220 ? (u64)d3d_new(false) : 0; }
R(f_Direct3DCreate9Ex) { if (!arg(c, 1)) return INVALIDCALL; D3D *o = d3d_new(true); *P(void *, 1) = o; return o ? 0 : NOTAVAILABLE; }
R(f_zero) { (void)c; return 0; }
R(f_minus1) { (void)c; return 0xffffffffu; } // D3DPERF_*Event khi không có công cụ đo gắn vào
R(f_Direct3DCreate9On12) { return f_Direct3DCreate9(c); } // engine chỉ có một đường vẽ, đi thẳng Vulkan
R(f_Direct3DCreate9On12Ex) { void **o = P(void *, 3); if (!o) return INVALIDCALL; *o = d3d_new(true); return *o ? 0 : NOTAVAILABLE; }
const Api api_d3d9[] = {
    { "d3d9", "Direct3DCreate9", f_Direct3DCreate9, NULL }, { "d3d9", "Direct3DCreate9Ex", f_Direct3DCreate9Ex, NULL }, { "d3d9", "D3DPERF_BeginEvent", f_minus1, NULL }, { "d3d9", "D3DPERF_EndEvent", f_minus1, NULL }, { "d3d9", "D3DPERF_GetStatus", f_zero, NULL },
    { "d3d9", "D3DPERF_QueryRepeatFrame", f_zero, NULL }, { "d3d9", "D3DPERF_SetMarker", f_zero, NULL }, { "d3d9", "D3DPERF_SetOptions", f_zero, NULL }, { "d3d9", "D3DPERF_SetRegion", f_zero, NULL }, { "d3d9", "DebugSetMute", f_zero, NULL }, { "d3d9", "DebugSetLevel", f_zero, NULL }, { "d3d9", "PSGPError", f_zero, NULL }, { "d3d9", "PSGPSampleTexture", f_zero, NULL }, { "d3d9", "Direct3D9EnableMaximizedWindowedModeShim", f_zero, NULL },
    { "d3d9", "Direct3DCreate9On12", f_Direct3DCreate9On12, NULL }, { "d3d9", "Direct3DCreate9On12Ex", f_Direct3DCreate9On12Ex, NULL }, { "d3d9", "Direct3DShaderValidatorCreate9", f_zero, NULL }, { 0 },
};

#define VIGIL_D3D9_INNER 1 // hai lớp cũ hơn dựng trên phần trên, cùng đơn vị dịch
#include "nt_d3d8.c"
#include "nt_ddraw.c"
