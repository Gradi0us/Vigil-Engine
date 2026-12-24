// d2d1.dll: vẽ hình 2D bằng CPU vào ảnh BGRA nhân sẵn alpha rồi đưa ra cửa sổ, DC, ảnh WIC hay ảnh Direct3D 11.
// Mọi hình đều đi một đường: đường nét -> cạnh theo điểm ảnh -> độ phủ từng điểm (16 dòng con, chính xác theo chiều ngang) -> cọ tô. Nét vẽ được nở thành đa giác rồi tô.
#include "ob.h"
#include <math.h>

#define WRONG_STATE 0x88990001u
#define NOT_INIT 0x88990002u
#define UNSUPPORTED_OP 0x88990003u
#define WRONG_FACTORY 0x88990012u
#define BAD_FORMAT 0x88982F80u
#define MAXDIM 16384u
bool dwrite_run_outline(const void *run, void (*put)(void *, const float *, int), void *who); // nt_dwrite.c
bool dwrite_run_bold(const void *run);
u64 gcall(u64 fn, int n, ...); // nt_user.c
#define gdi(name, n, ...) gcall(api_address("gdi32", name), n, __VA_ARGS__)
static const Guid IID_Fac[] = { { 0x06152247, 0x6f50, 0x465a, { 0x92, 0x45, 0x11, 0x8b, 0xfd, 0x3b, 0x60, 0x07 } }, { 0xbb12d362, 0xdaee, 0x4b9a, { 0xaa, 0x1d, 0x14, 0xba, 0x40, 0x1c, 0xfa, 0x1f } } }, IID_Hwnd[] = { { 0x2cd90698, 0x12e2, 0x11dc, { 0x9f, 0xed, 0x00, 0x11, 0x43, 0xa0, 0x55, 0xf9 } }, { 0x2cd90694, 0x12e2, 0x11dc, { 0x9f, 0xed, 0x00, 0x11, 0x43, 0xa0, 0x55, 0xf9 } }, { 0x2cd90691, 0x12e2, 0x11dc, { 0x9f, 0xed, 0x00, 0x11, 0x43, 0xa0, 0x55, 0xf9 } } }, IID_Dc[] = { { 0x1c51bc64, 0xde61, 0x46fd, { 0x98, 0x99, 0x63, 0xa5, 0xd8, 0xf0, 0x39, 0x50 } }, { 0x2cd90694, 0x12e2, 0x11dc, { 0x9f, 0xed, 0x00, 0x11, 0x43, 0xa0, 0x55, 0xf9 } }, { 0x2cd90691, 0x12e2, 0x11dc, { 0x9f, 0xed, 0x00, 0x11, 0x43, 0xa0, 0x55, 0xf9 } } }, IID_BmpRt[] = { { 0x2cd90695, 0x12e2, 0x11dc, { 0x9f, 0xed, 0x00, 0x11, 0x43, 0xa0, 0x55, 0xf9 } }, { 0x2cd90694, 0x12e2, 0x11dc, { 0x9f, 0xed, 0x00, 0x11, 0x43, 0xa0, 0x55, 0xf9 } }, { 0x2cd90691, 0x12e2, 0x11dc, { 0x9f, 0xed, 0x00, 0x11, 0x43, 0xa0, 0x55, 0xf9 } } },
    IID_Ctx[] = { { 0xe8f7fe7a, 0x191c, 0x466d, { 0xad, 0x95, 0x97, 0x56, 0x78, 0xbd, 0xa9, 0x98 } }, { 0x2cd90694, 0x12e2, 0x11dc, { 0x9f, 0xed, 0x00, 0x11, 0x43, 0xa0, 0x55, 0xf9 } }, { 0x2cd90691, 0x12e2, 0x11dc, { 0x9f, 0xed, 0x00, 0x11, 0x43, 0xa0, 0x55, 0xf9 } } }, IID_Dev[] = { { 0x47dd575d, 0xac05, 0x4cdd, { 0x80, 0x49, 0x9b, 0x02, 0xcd, 0x16, 0xf4, 0x4c } }, { 0x2cd90691, 0x12e2, 0x11dc, { 0x9f, 0xed, 0x00, 0x11, 0x43, 0xa0, 0x55, 0xf9 } } }, IID_Bmp[] = { { 0xa2296057, 0xea42, 0x4099, { 0x98, 0x3b, 0x53, 0x9f, 0xb6, 0x50, 0x54, 0x26 } }, { 0xa898a84c, 0x3873, 0x4588, { 0xb0, 0x8b, 0xeb, 0xbf, 0x97, 0x8d, 0xf0, 0x41 } }, { 0x65019f75, 0x8da2, 0x497c, { 0xb3, 0x2c, 0xdf, 0xa3, 0x4e, 0x48, 0xed, 0xe6 } }, { 0x2cd90691, 0x12e2, 0x11dc, { 0x9f, 0xed, 0x00, 0x11, 0x43, 0xa0, 0x55, 0xf9 } } }, IID_Solid[] = { { 0x2cd906a9, 0x12e2, 0x11dc, { 0x9f, 0xed, 0x00, 0x11, 0x43, 0xa0, 0x55, 0xf9 } }, { 0x2cd906a8, 0x12e2, 0x11dc, { 0x9f, 0xed, 0x00, 0x11, 0x43, 0xa0, 0x55, 0xf9 } }, { 0x2cd90691, 0x12e2, 0x11dc, { 0x9f, 0xed, 0x00, 0x11, 0x43, 0xa0, 0x55, 0xf9 } } },
    IID_Linear[] = { { 0x2cd906ab, 0x12e2, 0x11dc, { 0x9f, 0xed, 0x00, 0x11, 0x43, 0xa0, 0x55, 0xf9 } }, { 0x2cd906a8, 0x12e2, 0x11dc, { 0x9f, 0xed, 0x00, 0x11, 0x43, 0xa0, 0x55, 0xf9 } }, { 0x2cd90691, 0x12e2, 0x11dc, { 0x9f, 0xed, 0x00, 0x11, 0x43, 0xa0, 0x55, 0xf9 } } }, IID_Radial[] = { { 0x2cd906ac, 0x12e2, 0x11dc, { 0x9f, 0xed, 0x00, 0x11, 0x43, 0xa0, 0x55, 0xf9 } }, { 0x2cd906a8, 0x12e2, 0x11dc, { 0x9f, 0xed, 0x00, 0x11, 0x43, 0xa0, 0x55, 0xf9 } }, { 0x2cd90691, 0x12e2, 0x11dc, { 0x9f, 0xed, 0x00, 0x11, 0x43, 0xa0, 0x55, 0xf9 } } }, IID_BmpBr[] = { { 0x2cd906aa, 0x12e2, 0x11dc, { 0x9f, 0xed, 0x00, 0x11, 0x43, 0xa0, 0x55, 0xf9 } }, { 0x41343a53, 0xe41a, 0x49a2, { 0x91, 0xcd, 0x21, 0x79, 0x3b, 0xbb, 0x62, 0xe5 } }, { 0x2cd906a8, 0x12e2, 0x11dc, { 0x9f, 0xed, 0x00, 0x11, 0x43, 0xa0, 0x55, 0xf9 } }, { 0x2cd90691, 0x12e2, 0x11dc, { 0x9f, 0xed, 0x00, 0x11, 0x43, 0xa0, 0x55, 0xf9 } } }, IID_Stops[] = { { 0x2cd906a7, 0x12e2, 0x11dc, { 0x9f, 0xed, 0x00, 0x11, 0x43, 0xa0, 0x55, 0xf9 } }, { 0xae1572f4, 0x5dd0, 0x4777, { 0x99, 0x8b, 0x92, 0x79, 0x47, 0x2a, 0xe6, 0x3b } }, { 0x2cd90691, 0x12e2, 0x11dc, { 0x9f, 0xed, 0x00, 0x11, 0x43, 0xa0, 0x55, 0xf9 } } },
    IID_Path[] = { { 0x2cd906a5, 0x12e2, 0x11dc, { 0x9f, 0xed, 0x00, 0x11, 0x43, 0xa0, 0x55, 0xf9 } }, { 0x62baa2d2, 0xab54, 0x41b7, { 0xb8, 0x72, 0x78, 0x7e, 0x01, 0x06, 0xa4, 0x21 } }, { 0x2cd906a1, 0x12e2, 0x11dc, { 0x9f, 0xed, 0x00, 0x11, 0x43, 0xa0, 0x55, 0xf9 } }, { 0x2cd90691, 0x12e2, 0x11dc, { 0x9f, 0xed, 0x00, 0x11, 0x43, 0xa0, 0x55, 0xf9 } } }, IID_RectG[] = { { 0x2cd906a2, 0x12e2, 0x11dc, { 0x9f, 0xed, 0x00, 0x11, 0x43, 0xa0, 0x55, 0xf9 } }, { 0x2cd906a1, 0x12e2, 0x11dc, { 0x9f, 0xed, 0x00, 0x11, 0x43, 0xa0, 0x55, 0xf9 } }, { 0x2cd90691, 0x12e2, 0x11dc, { 0x9f, 0xed, 0x00, 0x11, 0x43, 0xa0, 0x55, 0xf9 } } }, IID_RRect[] = { { 0x2cd906a3, 0x12e2, 0x11dc, { 0x9f, 0xed, 0x00, 0x11, 0x43, 0xa0, 0x55, 0xf9 } }, { 0x2cd906a1, 0x12e2, 0x11dc, { 0x9f, 0xed, 0x00, 0x11, 0x43, 0xa0, 0x55, 0xf9 } }, { 0x2cd90691, 0x12e2, 0x11dc, { 0x9f, 0xed, 0x00, 0x11, 0x43, 0xa0, 0x55, 0xf9 } } }, IID_Ell[] = { { 0x2cd906a4, 0x12e2, 0x11dc, { 0x9f, 0xed, 0x00, 0x11, 0x43, 0xa0, 0x55, 0xf9 } }, { 0x2cd906a1, 0x12e2, 0x11dc, { 0x9f, 0xed, 0x00, 0x11, 0x43, 0xa0, 0x55, 0xf9 } }, { 0x2cd90691, 0x12e2, 0x11dc, { 0x9f, 0xed, 0x00, 0x11, 0x43, 0xa0, 0x55, 0xf9 } } },
    IID_Grp[] = { { 0x2cd906a6, 0x12e2, 0x11dc, { 0x9f, 0xed, 0x00, 0x11, 0x43, 0xa0, 0x55, 0xf9 } }, { 0x2cd906a1, 0x12e2, 0x11dc, { 0x9f, 0xed, 0x00, 0x11, 0x43, 0xa0, 0x55, 0xf9 } }, { 0x2cd90691, 0x12e2, 0x11dc, { 0x9f, 0xed, 0x00, 0x11, 0x43, 0xa0, 0x55, 0xf9 } } }, IID_Tra[] = { { 0x2cd906bb, 0x12e2, 0x11dc, { 0x9f, 0xed, 0x00, 0x11, 0x43, 0xa0, 0x55, 0xf9 } }, { 0x2cd906a1, 0x12e2, 0x11dc, { 0x9f, 0xed, 0x00, 0x11, 0x43, 0xa0, 0x55, 0xf9 } }, { 0x2cd90691, 0x12e2, 0x11dc, { 0x9f, 0xed, 0x00, 0x11, 0x43, 0xa0, 0x55, 0xf9 } } }, IID_Sink[] = { { 0x2cd9069f, 0x12e2, 0x11dc, { 0x9f, 0xed, 0x00, 0x11, 0x43, 0xa0, 0x55, 0xf9 } }, { 0x2cd9069e, 0x12e2, 0x11dc, { 0x9f, 0xed, 0x00, 0x11, 0x43, 0xa0, 0x55, 0xf9 } } }, IID_Style[] = { { 0x2cd9069d, 0x12e2, 0x11dc, { 0x9f, 0xed, 0x00, 0x11, 0x43, 0xa0, 0x55, 0xf9 } }, { 0x10a72a66, 0xe91c, 0x43f4, { 0x99, 0x3f, 0xdd, 0xf4, 0xb8, 0x2b, 0x0b, 0x4a } }, { 0x2cd90691, 0x12e2, 0x11dc, { 0x9f, 0xed, 0x00, 0x11, 0x43, 0xa0, 0x55, 0xf9 } } }, IID_Layer[] = { { 0x2cd9069b, 0x12e2, 0x11dc, { 0x9f, 0xed, 0x00, 0x11, 0x43, 0xa0, 0x55, 0xf9 } }, { 0x2cd90691, 0x12e2, 0x11dc, { 0x9f, 0xed, 0x00, 0x11, 0x43, 0xa0, 0x55, 0xf9 } } },
    IID_State[] = { { 0x28506e39, 0xebf6, 0x46a1, { 0xbb, 0x47, 0xfd, 0x85, 0x56, 0x5a, 0xb9, 0x57 } }, { 0x689f1f85, 0xc72e, 0x4e33, { 0x8f, 0x19, 0x85, 0x75, 0x4e, 0xfd, 0x5a, 0xce } }, { 0x2cd90691, 0x12e2, 0x11dc, { 0x9f, 0xed, 0x00, 0x11, 0x43, 0xa0, 0x55, 0xf9 } } }, IID_Rend[] = { { 0xef8a8135, 0x5cc6, 0x45fe, { 0x88, 0x25, 0xc5, 0xa0, 0x72, 0x4e, 0xb8, 0x19 } }, { 0xeaf3a2da, 0xecf4, 0x4d24, { 0xb6, 0x44, 0xb3, 0x4f, 0x68, 0x42, 0x02, 0x4b } } }, IID_Dw = { 0xb859ee5a, 0xd838, 0x4b5b, { 0xa2, 0xe8, 0x1a, 0xdc, 0x7d, 0x93, 0xdb, 0x48 } }, IID_Tex2D = { 0x6f15aaf2, 0xd208, 0x4e89, { 0x9a, 0xb4, 0x48, 0x95, 0x35, 0xd3, 0x4f, 0x9c } };

typedef float Mat[6];
static const Mat IDENT = { 1, 0, 0, 1, 0, 0 };
static void mul(const float *a, const float *b, float *o) { const Mat r = { a[0] * b[0] + a[1] * b[2], a[0] * b[1] + a[1] * b[3], a[2] * b[0] + a[3] * b[2], a[2] * b[1] + a[3] * b[3], a[4] * b[0] + a[5] * b[2] + b[4], a[4] * b[1] + a[5] * b[3] + b[5] }; memcpy(o, r, 24); } // a trước, b sau
static bool inv(const float *m, float *o) { const float d = m[0] * m[3] - m[1] * m[2]; if (!(fabsf(d) > 1e-20f)) return false; const Mat r = { m[3] / d, -m[1] / d, -m[2] / d, m[0] / d, (m[2] * m[5] - m[3] * m[4]) / d, (m[1] * m[4] - m[0] * m[5]) / d }; memcpy(o, r, 24); return true; }
static inline void map(const float *m, float x, float y, float *o) { o[0] = x * m[0] + y * m[2] + m[4]; o[1] = x * m[1] + y * m[3] + m[5]; }
static float scale_of(const float *m) { return sqrtf(fmaxf(m[0] * m[0] + m[1] * m[1], m[2] * m[2] + m[3] * m[3])); }

// ==== tô: cạnh -> độ phủ ====
enum { SUB = 16 };
void edges_add(Edges *o, float x0, float y0, float x1, float y1) {
    if (o->n == o->cap) { const int cap = o->cap ? o->cap * 2 : 256; float *p = cap < 1 << 26 ? realloc(o->e, (size_t)cap * 16) : NULL; if (!p) return; o->e = p; o->cap = cap; }
    float *e = o->e + (size_t)o->n++ * 4; e[0] = x0; e[1] = y0; e[2] = x1; e[3] = y1;
}
static int curve_steps(const float p[8]) { const float a = fmaxf(hypotf(p[0] - 2 * p[2] + p[4], p[1] - 2 * p[3] + p[5]), hypotf(p[2] - 2 * p[4] + p[6], p[3] - 2 * p[5] + p[7])); const int n = (int)ceilf(sqrtf(a * 3)) + 1; return n < 1 ? 1 : n > 200 ? 200 : n; }
static void curve_at(const float p[8], float t, float *o) { const float u = 1 - t, a = u * u * u, b = 3 * u * u * t, c = 3 * u * t * t, d = t * t * t; o[0] = a * p[0] + b * p[2] + c * p[4] + d * p[6]; o[1] = a * p[1] + b * p[3] + c * p[5] + d * p[7]; }
void edges_curve(Edges *o, const float p[8]) { const int n = curve_steps(p); float a[2] = { p[0], p[1] }, b[2]; for (int i = 1; i <= n; i++) { curve_at(p, (float)i / (float)n, b); edges_add(o, a[0], a[1], b[0], b[1]); a[0] = b[0]; a[1] = b[1]; } }
typedef struct { float x; int w; } Cross;
u8 *cov_fill(const float *edge, int n, bool even_odd, const i32 clip[4], i32 box[4]) {
    float b[4] = { 1e9f, 1e9f, -1e9f, -1e9f };
    for (int i = 0; i < n * 2; i++) { const float x = edge[i * 2], y = edge[i * 2 + 1]; if (!(fabsf(x) < 1e7f) || !(fabsf(y) < 1e7f)) return NULL; b[0] = fminf(b[0], x); b[1] = fminf(b[1], y); b[2] = fmaxf(b[2], x); b[3] = fmaxf(b[3], y); }
    if (n < 1) return NULL;
    for (int k = 0; k < 2; k++) { box[k] = (i32)floorf(b[k]); box[k + 2] = (i32)ceilf(b[k + 2]); if (box[k] < clip[k]) box[k] = clip[k]; if (box[k + 2] > clip[k + 2]) box[k + 2] = clip[k + 2]; if (box[k] >= box[k + 2]) return NULL; }
    const int w = box[2] - box[0], h = box[3] - box[1], rows = h * SUB; u32 *at = calloc((size_t)rows + 2, 4); u8 *out = calloc((size_t)w, (size_t)h); float *acc = malloc(((size_t)w + 2) * 4); Cross *cr = NULL;
    if (!at || !out || !acc) { free(at); free(out); free(acc); return NULL; }
    for (int pass = 0; pass < 2; pass++) { // lượt đầu đếm, lượt sau ghi chỗ cắt của từng dòng con
        for (int i = 0; i < n; i++) {
            const float *e = edge + i * 4; float x0 = e[0], y0 = (e[1] - (float)box[1]) * SUB - .5f, x1 = e[2], y1 = (e[3] - (float)box[1]) * SUB - .5f; int dir = 1;
            if (y0 == y1) continue;
            if (y0 > y1) { float t = x0; x0 = x1; x1 = t; t = y0; y0 = y1; y1 = t; dir = -1; }
            int a = (int)ceilf(y0), z = (int)ceilf(y1); if (a < 0) a = 0; if (z > rows) z = rows; // dòng con r bị cắt khi y0 <= r < y1
            if (!pass) { for (int r = a; r < z; r++) at[r + 2]++; continue; }
            const double k = (double)(x1 - x0) / (y1 - y0); for (int r = a; r < z; r++) cr[at[r + 1]++] = (Cross){ (float)(x0 + (r - y0) * k) - (float)box[0], dir };
        }
        if (!pass) { for (int r = 0; r <= rows; r++) at[r + 1] += at[r]; if (!(cr = malloc(((size_t)at[rows + 1] + 1) * sizeof *cr))) { free(at); free(out); free(acc); return NULL; } }
    }
    for (int y = 0; y < h; y++) {
        memset(acc, 0, ((size_t)w + 2) * 4); bool any = false;
        for (int r = y * SUB; r < (y + 1) * SUB; r++) {
            Cross *q = cr + at[r]; const int m = (int)(at[r + 1] - at[r]); if (m < 2) continue;
            for (int i = 1; i < m; i++) { const Cross t = q[i]; int j = i - 1; while (j >= 0 && q[j].x > t.x) q[j + 1] = q[j], j--; q[j + 1] = t; }
            int wind = 0;
            for (int i = 0; i + 1 < m; i++) {
                wind += q[i].w; if (even_odd ? !(wind & 1) : !wind) continue;
                float a = q[i].x < 0 ? 0 : q[i].x, z = q[i + 1].x > (float)w ? (float)w : q[i + 1].x; if (z <= a) continue;
                const int ia = (int)a, iz = (int)z; const float fa = a - (float)ia, fz = z - (float)iz; acc[ia] += 1 - fa; acc[ia + 1] += fa; acc[iz] -= 1 - fz; acc[iz + 1] -= fz; any = true;
            }
        }
        if (!any) continue;
        u8 *d = out + (size_t)y * (size_t)w; float s = 0; for (int x = 0; x < w; x++) { s += acc[x]; const float v = s * (255.f / SUB) + .5f; d[x] = (u8)(v < 0 ? 0 : v > 255 ? 255 : v); }
    }
    free(at); free(acc); free(cr);
    return out;
}

// ==== đối tượng ====
typedef struct { u32 op; float p[6]; } Seg;           // 0 mở hình (p[2] khác 0: rỗng ruột), 1 thẳng, 3 cong, 4 đóng hình (p[0] khác 0: khép kín). Hai điểm điều khiển đứng trước điểm cuối
typedef struct { Seg *s; int n, cap; } Path;
typedef struct Fac { Ob o; float dpi; } Fac;
typedef struct { Ob o; Fac *f; Path p; u32 mode, figs, segs; float prm[6]; void *src, **list; u32 nsrc; bool open, closed; } Geo; // mode: 0 chẵn lẻ, 1 vòng
typedef struct { Ob o; Geo *g; bool in; u32 err; float at[2]; } SinkO;
typedef struct { Ob o; Fac *f; u32 p[7]; float *dash; u32 dash_n; u32 kind; } Style;  // p: đầu, cuối, đầu gạch, kiểu nối, giới hạn nhọn (float), kiểu gạch, lệch gạch (float)
typedef struct { Ob o; Fac *f; u32 w, h, fmt, alpha, opts; float dx, dy; u32 *px; void *tex, *surf; bool stale, dirty, mapped; } Bmp; // px: BGRA nhân sẵn. tex: ảnh Direct3D đứng sau
typedef struct { Ob o; Fac *f; u32 n, gamma, ext; float *s; } Stops;                 // mỗi mốc 5 số: chỗ, r, g, b, a
typedef struct Brush { Ob o; Fac *f; u8 kind; float op; Mat m; float v[8]; Stops *st; Bmp *b; u32 ex, ey, im; } Brush; // kind: 0 màu, 1 thẳng, 2 tròn, 3 ảnh
typedef struct { Ob o; Fac *f; float w, h; } Layer;
typedef struct { Mat m; u32 aa, taa; u64 tag[2]; void *params; u32 blend, unit; } State;
typedef struct { Ob o; Fac *f; State s; } StateO;
typedef struct { float r[4]; } Clip;
typedef struct { u32 *px; Clip outer; int clips; float op; u8 *mask; i32 mbox[4]; Brush *br; bool masked; } Lay;
typedef struct { Ob o; Fac *f; void *dxgi; } DevO;
typedef struct Rt {
    Ob o; Fac *f; u8 kind; Bmp *bm; DevO *dev; u64 hwnd, dc, dib_dc, dib, dib_old; i32 rc[4]; void *wic; float dx, dy; u32 fmt, alpha; State s; u32 *px; bool drawing; u32 err;
    Clip clip[64]; int clips; Lay lay[32]; int lays;   // px: nơi đang vẽ, là ảnh đích hay ảnh của lớp trong cùng
} Rt;
enum { T_HWND, T_DC, T_BMP, T_WIC, T_DXGI, T_CTX };
static void *res_factory(Cpu *c, void *f) { if (P(void *, 1)) *P(void *, 1) = ob_keep(f); return NULL; }
#define FACTORY(cls, T) M(cls, GetFactory) { res_factory(c, P(T, 0)->f); return 0; }

// ==== đường nét ====
static Seg *path_add(Path *p, u32 op) { if (p->n == p->cap) { const int cap = p->cap ? p->cap * 2 : 16; Seg *s = cap < 1 << 24 ? realloc(p->s, (size_t)cap * sizeof *s) : NULL; if (!s) return NULL; p->s = s; p->cap = cap; } Seg *s = &p->s[p->n++]; memset(s, 0, sizeof *s); s->op = op; return s; }
static void path_pt(Path *p, u32 op, float x, float y) { Seg *s = path_add(p, op); if (s) s->p[0] = x, s->p[1] = y; }
static void path_cb(Path *p, const float *v) { Seg *s = path_add(p, 3); if (s) memcpy(s->p, v, 24); }
static void path_end(Path *p, bool closed) { Seg *s = path_add(p, 4); if (s) s->p[0] = closed; }
#define KAPPA .5522847498f
static void path_rect(Path *p, const float *r) { path_pt(p, 0, r[0], r[1]); path_pt(p, 1, r[2], r[1]); path_pt(p, 1, r[2], r[3]); path_pt(p, 1, r[0], r[3]); path_end(p, true); }
static void path_rrect(Path *p, const float *r, float rx, float ry) {
    const float w = r[2] - r[0], h = r[3] - r[1]; rx = fminf(fabsf(rx), w / 2); ry = fminf(fabsf(ry), h / 2); if (!(rx > 0) || !(ry > 0)) { path_rect(p, r); return; }
    const float l = r[0], t = r[1], R = r[2], b = r[3], cx = rx * (1 - KAPPA), cy = ry * (1 - KAPPA);
    path_pt(p, 0, l + rx, t); path_pt(p, 1, R - rx, t); path_cb(p, (float[]){ R - cx, t, R, t + cy, R, t + ry }); path_pt(p, 1, R, b - ry); path_cb(p, (float[]){ R, b - cy, R - cx, b, R - rx, b }); path_pt(p, 1, l + rx, b); path_cb(p, (float[]){ l + cx, b, l, b - cy, l, b - ry }); path_pt(p, 1, l, t + ry); path_cb(p, (float[]){ l, t + cy, l + cx, t, l + rx, t }); path_end(p, true);
}
static void path_ellipse(Path *p, const float *e) { const float x = e[0], y = e[1], a = e[2], b = e[3], k = a * KAPPA, q = b * KAPPA; path_pt(p, 0, x + a, y); path_cb(p, (float[]){ x + a, y + q, x + k, y + b, x, y + b }); path_cb(p, (float[]){ x - k, y + b, x - a, y + q, x - a, y }); path_cb(p, (float[]){ x - a, y - q, x - k, y - b, x, y - b }); path_cb(p, (float[]){ x + k, y - b, x + a, y - q, x + a, y }); path_end(p, true); }
static void path_arc(Path *p, const float *from, const float *v, u32 sweep, u32 large) { // v: điểm cuối, bán kính, góc xoay (độ). Theo phụ lục F.6 của SVG
    float rx = fabsf(v[2]), ry = fabsf(v[3]); const float a = v[4] * (float)M_PI / 180, cs = cosf(a), sn = sinf(a), dx = (from[0] - v[0]) / 2, dy = (from[1] - v[1]) / 2, x = cs * dx + sn * dy, y = -sn * dx + cs * dy;
    if (rx == 0 || ry == 0 || (dx == 0 && dy == 0)) { path_pt(p, 1, v[0], v[1]); return; }
    const float over = x * x / (rx * rx) + y * y / (ry * ry); if (over > 1) rx *= sqrtf(over), ry *= sqrtf(over);
    float k = (rx * rx * ry * ry - rx * rx * y * y - ry * ry * x * x) / (rx * rx * y * y + ry * ry * x * x); k = sqrtf(fmaxf(k, 0)) * ((large != 0) == (sweep != 0) ? -1.f : 1.f);
    const float cx = k * rx * y / ry, cy = -k * ry * x / rx, ox = cs * cx - sn * cy + (from[0] + v[0]) / 2, oy = sn * cx + cs * cy + (from[1] + v[1]) / 2, t0 = atan2f((y - cy) / ry, (x - cx) / rx); float d = atan2f((-y - cy) / ry, (-x - cx) / rx) - t0;
    if (sweep && d < 0) d += 2 * (float)M_PI; else if (!sweep && d > 0) d -= 2 * (float)M_PI;
    const int n = (int)ceilf(fabsf(d) / ((float)M_PI / 2) - 1e-4f); const float st = d / (float)(n < 1 ? 1 : n), kp = 4.f / 3 * tanf(st / 4);
    for (int i = 0; i < (n < 1 ? 1 : n); i++) { const float a0 = t0 + (float)i * st, a1 = a0 + st, c0 = cosf(a0), s0 = sinf(a0), c1 = cosf(a1), s1 = sinf(a1); float q[6] = { rx * (c0 - kp * s0), ry * (s0 + kp * c0), rx * (c1 + kp * s1), ry * (s1 - kp * c1), rx * c1, ry * s1 }; for (int j = 0; j < 6; j += 2) { const float u = q[j], w = q[j + 1]; q[j] = cs * u - sn * w + ox; q[j + 1] = sn * u + cs * w + oy; } if (i == n - 1) q[4] = v[0], q[5] = v[1]; path_cb(p, q); }
}
static void path_edges(const Path *p, const float *m, bool all, Edges *o) { // all: cả hình rỗng ruột
    float a[2] = { 0, 0 }, f[2] = { 0, 0 }; bool on = false;
    for (int i = 0; i < p->n; i++) {
        const Seg *s = &p->s[i]; float q[8];
        if (s->op == 0) { on = all || s->p[2] == 0; map(m, s->p[0], s->p[1], a); memcpy(f, a, 8); }
        else if (s->op == 4) { if (on) edges_add(o, a[0], a[1], f[0], f[1]); }
        else if (s->op == 1) { map(m, s->p[0], s->p[1], q); if (on) edges_add(o, a[0], a[1], q[0], q[1]); memcpy(a, q, 8); }
        else { memcpy(q, a, 8); for (int k = 0; k < 3; k++) map(m, s->p[k * 2], s->p[k * 2 + 1], q + 2 + k * 2); if (on) edges_curve(o, q); memcpy(a, q + 6, 8); }
    }
}

// ---- nét vẽ: mỗi đoạn, mỗi chỗ nối, mỗi đầu là một đa giác lồi cùng chiều quay, gộp lại bằng luật vòng khác 0 ----
typedef struct { Edges *o; const float *m; } Poly;
static void poly(const Poly *k, const float *p, int n) { float q[72], area = 0; for (int i = 0; i < n; i++) map(k->m, p[i * 2], p[i * 2 + 1], q + i * 2); for (int i = 0; i < n; i++) { const int j = (i + 1) % n; area += q[i * 2] * q[j * 2 + 1] - q[j * 2] * q[i * 2 + 1]; } for (int i = 0; i < n; i++) { const int j = (i + 1) % n; if (area >= 0) edges_add(k->o, q[i * 2], q[i * 2 + 1], q[j * 2], q[j * 2 + 1]); else edges_add(k->o, q[j * 2], q[j * 2 + 1], q[i * 2], q[i * 2 + 1]); } }
static void poly_disc(const Poly *k, const float *c, float r) { float p[64]; const float px = r * scale_of(k->m); int n = (int)(4 + sqrtf(px) * 4); n = n > 32 ? 32 : n < 8 ? 8 : n; for (int i = 0; i < n; i++) p[i * 2] = c[0] + r * cosf((float)i * 2 * (float)M_PI / (float)n), p[i * 2 + 1] = c[1] + r * sinf((float)i * 2 * (float)M_PI / (float)n); poly(k, p, n); }
static void stroke_cap(const Poly *k, const float *c, float dx, float dy, float r, u32 kind) { // (dx, dy): hướng ra ngoài
    const float nx = -dy * r, ny = dx * r, ex = dx * r, ey = dy * r;
    if (kind == 1) poly(k, (float[]){ c[0] + nx, c[1] + ny, c[0] + nx + ex, c[1] + ny + ey, c[0] - nx + ex, c[1] - ny + ey, c[0] - nx, c[1] - ny }, 4);
    else if (kind == 2) poly_disc(k, c, r); else if (kind == 3) poly(k, (float[]){ c[0] + nx, c[1] + ny, c[0] + ex, c[1] + ey, c[0] - nx, c[1] - ny }, 3);
}
static void stroke_line(const Poly *k, const float *p, int n, bool closed, float r, const Style *st, bool dash0, bool dash1) { // một đường gấp khúc, đã bỏ điểm trùng. dash0, dash1: đầu này là đầu của một gạch
    const u32 join = st ? st->p[3] : 0; float lim = 10; if (st) memcpy(&lim, &st->p[4], 4);
    if (n < 2) { if (n == 1 && st) { const u32 cp = dash0 ? st->p[2] : st->p[0]; if (cp == 2) poly_disc(k, p, r); else if (cp == 1) poly(k, (float[]){ p[0] - r, p[1] - r, p[0] + r, p[1] - r, p[0] + r, p[1] + r, p[0] - r, p[1] + r }, 4); } return; }
    const int segs = closed ? n : n - 1;
    for (int i = 0; i < segs; i++) {
        const float *a = p + i * 2, *b = p + (i + 1) % n * 2; const float l = hypotf(b[0] - a[0], b[1] - a[1]), dx = (b[0] - a[0]) / l, dy = (b[1] - a[1]) / l, nx = -dy * r, ny = dx * r;
        poly(k, (float[]){ a[0] + nx, a[1] + ny, b[0] + nx, b[1] + ny, b[0] - nx, b[1] - ny, a[0] - nx, a[1] - ny }, 4);
        if (!closed && i == segs - 1) break;
        const float *e = p + (i + 2) % n * 2; const float m = hypotf(e[0] - b[0], e[1] - b[1]), fx = (e[0] - b[0]) / m, fy = (e[1] - b[1]) / m, cr = dx * fy - dy * fx, dt = dx * fx + dy * fy; if (fabsf(cr) < 1e-6f && dt > 0) continue;
        if (join == 2) { poly_disc(k, b, r); continue; }
        const float s = cr > 0 ? -1.f : 1.f, x0 = b[0] + nx * s, y0 = b[1] + ny * s, x1 = b[0] - fy * r * s, y1 = b[1] + fx * r * s; const float half = sqrtf(fmaxf((1 + dt) / 2, 0)); // cos nửa góc rẽ
        if ((join == 0 || join == 3) && half > 1e-4f && 1 / half <= lim) { const float hx = (x0 + x1) / 2 - b[0], hy = (y0 + y1) / 2 - b[1], q = half * half; poly(k, (float[]){ b[0], b[1], x0, y0, b[0] + hx / q, b[1] + hy / q, x1, y1 }, 4); } else poly(k, (float[]){ b[0], b[1], x0, y0, x1, y1 }, 3);
    }
    if (!closed && st) { const float *a = p, *b = p + 2; float l = hypotf(a[0] - b[0], a[1] - b[1]); stroke_cap(k, a, (a[0] - b[0]) / l, (a[1] - b[1]) / l, r, dash0 ? st->p[2] : st->p[0]); a = p + (n - 1) * 2; b = a - 2; l = hypotf(a[0] - b[0], a[1] - b[1]); stroke_cap(k, a, (a[0] - b[0]) / l, (a[1] - b[1]) / l, r, dash1 ? st->p[2] : st->p[1]); }
}
static void stroke_figure(const Poly *k, float *p, int n, bool closed, float width, const Style *st) {
    int w = 0; for (int i = 0; i < n; i++) if (!w || p[i * 2] != p[w * 2 - 2] || p[i * 2 + 1] != p[w * 2 - 1]) { p[w * 2] = p[i * 2]; p[w * 2 + 1] = p[i * 2 + 1]; w++; }
    if (closed && w > 1 && p[0] == p[w * 2 - 2] && p[1] == p[w * 2 - 1]) w--;
    n = w; if (closed && n < 3) closed = false;
    if (!st || !st->dash_n) { stroke_line(k, p, n, closed, width / 2, st, false, false); return; }
    float off, sum = 0; memcpy(&off, &st->p[6], 4); for (u32 i = 0; i < st->dash_n; i++) sum += st->dash[i]; if (!(sum > 0) || n < 2) { stroke_line(k, p, n, closed, width / 2, st, false, false); return; }
    off = fmodf(off, sum * (st->dash_n & 1 ? 2 : 1)); if (off < 0) off += sum * (st->dash_n & 1 ? 2 : 1); u32 at = 0; bool on = true; while (off >= st->dash[at] && (off > 0 || st->dash[at] == 0)) { off -= st->dash[at]; at = (at + 1) % st->dash_n; on = !on; }
    float left = (st->dash[at] - off) * width, *q = malloc((size_t)(n + 2) * 8); int c = 0, pieces = 0; if (!q) return; const int segs = closed ? n : n - 1; bool first = true;
    if (on) q[0] = p[0], q[1] = p[1], c = 1;
    for (int i = 0; i < segs && pieces < 100000; i++) {
        const float *a = p + i * 2, *b = p + (i + 1) % n * 2; const float l = hypotf(b[0] - a[0], b[1] - a[1]); float t = 0;
        while (l - t > left && pieces < 100000) { t += left; const float x = a[0] + (b[0] - a[0]) * t / l, y = a[1] + (b[1] - a[1]) * t / l; if (on) { q[c * 2] = x; q[c * 2 + 1] = y; c++; if (c == 2 && q[0] == q[2] && q[1] == q[3]) c = 1; stroke_line(k, q, c, false, width / 2, st, !first || closed, true); pieces++; c = 0; } else { q[0] = x; q[1] = y; c = 1; } first = false; on = !on; at = (at + 1) % st->dash_n; left = st->dash[at] * width; if (left <= 0 && sum <= 0) break; }
        left -= l - t; if (on) { q[c * 2] = b[0]; q[c * 2 + 1] = b[1]; c++; }
    }
    if (on && c > 1) stroke_line(k, q, c, false, width / 2, st, !first || closed, closed);
    free(q);
}
static void path_stroke(const Path *p, const float *m, float width, const Style *st, Edges *o) {
    const Poly k = { o, m }; int cap = 64, n = 0; float *q = malloc((size_t)cap * 8), sc = scale_of(m); if (!(sc > 0)) sc = 1;
    if (st && st->kind == 1 && sc > 0) width /= sc; else if (st && st->kind == 2) width = 1 / sc; // bề dày cố định, nét một điểm ảnh
    for (int i = 0; i < p->n && q; i++) {
        const Seg *s = &p->s[i]; if (n + 210 > cap) { cap = cap * 2 + 420; float *t = realloc(q, (size_t)cap * 8); if (!t) break; q = t; }
        if (s->op == 0) { q[0] = s->p[0]; q[1] = s->p[1]; n = 1; } else if (s->op == 1) { q[n * 2] = s->p[0]; q[n * 2 + 1] = s->p[1]; n++; }
        else if (s->op == 4) { if (n) stroke_figure(&k, q, n, s->p[0] != 0, width, st); n = 0; }
        else if (n) { float v[8] = { q[n * 2 - 2], q[n * 2 - 1] }, z[8]; memcpy(v + 2, s->p, 24); for (int j = 0; j < 8; j++) z[j] = v[j] * fmaxf(sc, .01f); int c = curve_steps(z) + (int)fminf(width * sc / 8, 24); if (c > 200) c = 200; for (int j = 1; j <= c; j++) { curve_at(v, (float)j / (float)c, q + n * 2); n++; } }
    }
    free(q);
}

// ==== cọ ====
typedef struct { const Brush *b; Mat inv; u32 solid; bool plain; float fx, fy, op; } Paint; // plain: một màu, solid là BGRA nhân sẵn
static u32 pack(const float *c) { u32 o = 0; static const u8 sh[4] = { 16, 8, 0, 24 }; for (int i = 0; i < 4; i++) { const float v = c[i] * 255 + .5f; o |= (u32)(v < 0 ? 0 : v > 255 ? 255 : v) << sh[i]; } return o; }
static bool paint_open(Paint *p, const Brush *b, const float *world, float op) {
    p->b = b; p->op = op * b->op; p->plain = b->kind == 0; if (p->plain) { const float a = b->v[3] * p->op, c[4] = { b->v[0] * a, b->v[1] * a, b->v[2] * a, a }; p->solid = pack(c); return true; }
    if (b->kind == 3 ? !b->b || !b->b->px : !b->st || !b->st->n) return false;
    Mat m; mul(b->m, world, m); return inv(m, p->inv);
}
static float ext(float t, u32 mode) { if (mode == 1) return t - floorf(t); if (mode == 2) { t = fabsf(t); t -= floorf(t / 2) * 2; return t > 1 ? 2 - t : t; } return t < 0 ? 0 : t > 1 ? 1 : t; }
static void stops_at(const Stops *s, float t, float *o) { // màu nhân sẵn
    const float *a = s->s, *b = s->s + (s->n - 1) * 5; float k = 0; if (!(t > a[0])) b = a; else if (t >= b[0]) a = b; else { u32 i = 1; while (s->s[i * 5] <= t) i++; a = s->s + (i - 1) * 5; b = a + 5; k = b[0] > a[0] ? (t - a[0]) / (b[0] - a[0]) : 0; }
    const float al = a[4] + (b[4] - a[4]) * k; for (int i = 0; i < 3; i++) { float x = a[i + 1], y = b[i + 1]; if (s->gamma == 1) x = powf(fmaxf(x, 0), 2.2f), y = powf(fmaxf(y, 0), 2.2f), x = powf(x + (y - x) * k, 1 / 2.2f); else x += (y - x) * k; o[i] = x * al; } o[3] = al;
}
static int edge_i(int i, int n, u32 mode) { if (mode == 1) { i %= n; return i < 0 ? i + n : i; } if (mode == 2) { i %= n * 2; if (i < 0) i += n * 2; return i < n ? i : n * 2 - 1 - i; } return i < 0 ? 0 : i >= n ? n - 1 : i; }
static void bmp_at(const Bmp *b, float x, float y, u32 ex, u32 ey, bool linear, const i32 *lim, float *o) { // x, y theo điểm ảnh của ảnh nguồn; lim: không lấy mẫu ra ngoài khung nguồn
    static const u8 sh[4] = { 16, 8, 0, 24 }; if (!linear) { int i = edge_i((int)floorf(x), (int)b->w, ex), j = edge_i((int)floorf(y), (int)b->h, ey); if (lim) { i = i < lim[0] ? lim[0] : i >= lim[2] ? lim[2] - 1 : i; j = j < lim[1] ? lim[1] : j >= lim[3] ? lim[3] - 1 : j; } const u32 v = b->px[(size_t)j * b->w + (size_t)i]; for (int k = 0; k < 4; k++) o[k] = (float)(v >> sh[k] & 255) / 255; return; }
    x -= .5f; y -= .5f; const float fx = floorf(x), fy = floorf(y), tx = x - fx, ty = y - fy; int i[2] = { (int)fx, (int)fx + 1 }, j[2] = { (int)fy, (int)fy + 1 }; for (int k = 0; k < 4; k++) o[k] = 0;
    for (int v = 0; v < 2; v++) for (int u = 0; u < 2; u++) { int a = edge_i(i[u], (int)b->w, ex), c = edge_i(j[v], (int)b->h, ey); if (lim) { a = a < lim[0] ? lim[0] : a >= lim[2] ? lim[2] - 1 : a; c = c < lim[1] ? lim[1] : c >= lim[3] ? lim[3] - 1 : c; } const float w = (u ? tx : 1 - tx) * (v ? ty : 1 - ty) / 255; if (w == 0) continue; const u32 q = b->px[(size_t)c * b->w + (size_t)a]; for (int k = 0; k < 4; k++) o[k] += (float)(q >> sh[k] & 255) * w; }
}
static void paint_at(const Paint *p, int x, int y, float *o) {
    const Brush *b = p->b; float q[2]; map(p->inv, (float)x + .5f, (float)y + .5f, q);
    if (b->kind == 1) { const float dx = b->v[2] - b->v[0], dy = b->v[3] - b->v[1], l = dx * dx + dy * dy; stops_at(b->st, ext(l > 0 ? ((q[0] - b->v[0]) * dx + (q[1] - b->v[1]) * dy) / l : 1, b->st->ext), o); }
    else if (b->kind == 2) { const float rx = b->v[4], ry = b->v[5], fx = b->v[2] / rx, fy = b->v[3] / ry, dx = (q[0] - b->v[0]) / rx - fx, dy = (q[1] - b->v[1]) / ry - fy, dd = dx * dx + dy * dy, fd = fx * dx + fy * dy, den = -fd + sqrtf(fmaxf(fd * fd + dd * (1 - fx * fx - fy * fy), 0)); stops_at(b->st, ext(den > 0 ? dd / den : dd > 0 ? 1 : 0, b->st->ext), o); }
    else bmp_at(b->b, q[0] * b->b->dx / 96, q[1] * b->b->dy / 96, b->ex, b->ey, b->im != 0, NULL, o);
    for (int i = 0; i < 4; i++) o[i] *= p->op;
}
static inline u32 mul8(u32 v, u32 a) { const u32 rb = (v & 0xff00ff) * a + 0x800080, ag = (v >> 8 & 0xff00ff) * a + 0x800080; return ((rb + (rb >> 8 & 0xff00ff)) >> 8 & 0xff00ff) | ((ag + (ag >> 8 & 0xff00ff)) & 0xff00ff00); }
static inline u32 add8(u32 a, u32 b) { u32 o = 0; for (int k = 0; k < 32; k += 8) { const u32 v = (a >> k & 255) + (b >> k & 255); o |= (v > 255 ? 255 : v) << k; } return o; }
static inline u32 blend(u32 d, u32 s, u32 cov, u32 mode) {
    if (mode == 1) return cov == 255 ? s : add8(mul8(s, cov), mul8(d, 255 - cov)); // COPY
    if (cov != 255) s = mul8(s, cov);
    if (mode == 3) return add8(d, s);
    if (mode == 2) { u32 o = 0; for (int k = 0; k < 32; k += 8) { const u32 a = d >> k & 255, b = s >> k & 255; o |= (a < b ? a : b) << k; } return o; }
    const u32 a = s >> 24; return a == 255 ? s : add8(s, mul8(d, 255 - a));
}

// ==== đích vẽ ====
static void world(const Rt *t, float *o) { memcpy(o, t->s.m, 24); if (t->s.unit) return; const float x = t->dx / 96, y = t->dy / 96; for (int i = 0; i < 6; i++) o[i] *= i & 1 ? y : x; }
static void bmp_pull(Bmp *b); static void bmp_push(Bmp *b);
static bool ready(Rt *t) { if (!t->drawing) { t->err = WRONG_STATE; return false; } if (!t->px) { if (!t->err) t->err = t->bm ? E_OUTOFMEMORY : WRONG_STATE; return false; } if (t->bm && t->bm->stale) bmp_pull(t->bm); if (t->bm) t->bm->dirty = true; return true; }
static const Clip *clip_of(const Rt *t) { return &t->clip[t->clips]; }
static void clip_box(const Rt *t, i32 *o) { const Clip *k = clip_of(t); o[0] = (i32)floorf(k->r[0]); o[1] = (i32)floorf(k->r[1]); o[2] = (i32)ceilf(k->r[2]); o[3] = (i32)ceilf(k->r[3]); }
static u32 clip_cov(const Clip *k, int x, int y) { const float w = fminf(k->r[2], (float)x + 1) - fmaxf(k->r[0], (float)x), h = fminf(k->r[3], (float)y + 1) - fmaxf(k->r[1], (float)y); return w <= 0 || h <= 0 ? 0 : w >= 1 && h >= 1 ? 255 : (u32)(w * h * 255 + .5f); }
static void put_cover(Rt *t, const u8 *cov, const i32 *bx, const Paint *p, const Paint *mask) {
    const Clip *k = clip_of(t); const bool soft = k->r[0] != floorf(k->r[0]) || k->r[1] != floorf(k->r[1]) || k->r[2] != floorf(k->r[2]) || k->r[3] != floorf(k->r[3]); const u32 mode = t->s.blend, w = t->bm->w;
    for (i32 y = bx[1]; y < bx[3]; y++) {
        const u8 *c = cov + (size_t)(y - bx[1]) * (size_t)(bx[2] - bx[0]); u32 *d = t->px + (size_t)y * w;
        for (i32 x = bx[0]; x < bx[2]; x++) {
            u32 a = *c++; if (!a) continue;
            if (!t->s.aa || a == 255) { if (soft) a = (a * clip_cov(k, x, y) + 127) / 255; } else { a = a >= 128 ? 255 : 0; if (!a) continue; }
            if (mask) { float m[4]; paint_at(mask, x, y, m); a = (u32)((float)a * m[3] + .5f); }
            if (!a) continue;
            if (p->plain) d[x] = blend(d[x], p->solid, a, mode); else { float v[4]; paint_at(p, x, y, v); d[x] = blend(d[x], pack(v), a, mode); }
        }
    }
}
static void put_edges(Rt *t, Edges *e, bool even_odd, const Brush *b, const Brush *mask) {
    i32 cl[4], bx[4]; Mat m; Paint p, q; world(t, m); clip_box(t, cl);
    if (b && paint_open(&p, b, m, 1) && (!mask || paint_open(&q, mask, m, 1))) { u8 *cov = cov_fill(e->e, e->n, even_odd, cl, bx); if (cov) put_cover(t, cov, bx, &p, mask && !q.plain ? &q : NULL); free(cov); }
    free(e->e);
}
static void fill_path(Rt *t, const Path *p, bool even_odd, const Brush *b, const Brush *mask) { Edges e = { 0 }; Mat m; world(t, m); path_edges(p, m, false, &e); put_edges(t, &e, even_odd, b, mask); }
static void draw_path(Rt *t, const Path *p, const Brush *b, float w, const Style *st) { Edges e = { 0 }; Mat m; world(t, m); if (w > 0 || (st && st->kind == 2)) path_stroke(p, m, w, st, &e); put_edges(t, &e, false, b, NULL); }
#define T Rt *t = P(Rt, 0)
#define LIVE T; if (!ready(t)) return 0
#define SHAPE(name, count, build) \
    M(rt, Fill##name) { LIVE; const float *v = P(float, 1); if (!v || !P(Brush, 2)) return 0; Path p = { 0 }; build; fill_path(t, &p, false, P(Brush, 2), NULL); free(p.s); return 0; } \
    M(rt, Draw##name) { const float w = argf(c, 3); LIVE; const float *v = P(float, 1); if (!v || !P(Brush, 2)) return 0; Path p = { 0 }; build; draw_path(t, &p, P(Brush, 2), w, P(Style, 4)); free(p.s); return 0; }
SHAPE(Rectangle, 4, path_rect(&p, v)) SHAPE(RoundedRectangle, 6, path_rrect(&p, v, v[4], v[5])) SHAPE(Ellipse, 4, path_ellipse(&p, v))
static void pt_of(u64 v, float *o) { memcpy(o, &v, 8); } // D2D1_POINT_2F đi trong một thanh ghi
M(rt, DrawLine) { const float w = argf(c, 4); LIVE; float a[2], b[2]; pt_of(arg(c, 1), a); pt_of(arg(c, 2), b); if (!P(Brush, 3)) return 0; Path p = { 0 }; path_pt(&p, 0, a[0], a[1]); path_pt(&p, 1, b[0], b[1]); path_end(&p, false); draw_path(t, &p, P(Brush, 3), w, P(Style, 5)); free(p.s); return 0; }
M(rt, FillGeometry) { LIVE; const Geo *g = P(Geo, 1); if (g && P(Brush, 2)) fill_path(t, &g->p, !g->mode, P(Brush, 2), P(Brush, 3)); return 0; }
M(rt, DrawGeometry) { const float w = argf(c, 3); LIVE; const Geo *g = P(Geo, 1); if (g && P(Brush, 2)) draw_path(t, &g->p, P(Brush, 2), w, P(Style, 4)); return 0; }
M(rt, Clear) {
    LIVE; const float *v = P(float, 1); float k[4] = { 0, 0, 0, 0 }; if (v) for (int i = 0; i < 4; i++) k[i] = i < 3 ? v[i] * fminf(fmaxf(v[3], 0), 1) : v[3]; if (t->alpha == 3 && !t->lays) { if (v) for (int i = 0; i < 3; i++) k[i] = v[i]; k[3] = 1; }
    const u32 s = pack(k); i32 b[4]; clip_box(t, b); for (i32 y = b[1]; y < b[3]; y++) { u32 *d = t->px + (size_t)y * t->bm->w; for (i32 x = b[0]; x < b[2]; x++) { const u32 a = clip_cov(clip_of(t), x, y); d[x] = a == 255 ? s : blend(d[x], s, a, 1); } } return 0;
}
static void draw_bitmap(Rt *t, Bmp *b, const float *dst, float op, u32 interp, const float *src, const Brush *mask_by) { // mask_by khác NULL: ảnh chỉ là mặt nạ alpha cho cọ
    if (!b || !b->px) return;
    if (b->stale) bmp_pull(b);
    const float bw = (float)b->w * 96 / b->dx, bh = (float)b->h * 96 / b->dy, all[4] = { 0, 0, bw, bh }, *s = src ? src : all, own[4] = { 0, 0, s[2] - s[0], s[3] - s[1] }, *d = dst ? dst : own; if (!(s[2] > s[0]) || !(s[3] > s[1]) || d[2] == d[0] || d[3] == d[1]) return;
    Mat w, m, iv; world(t, w); const float kx = (s[2] - s[0]) / (d[2] - d[0]), ky = (s[3] - s[1]) / (d[3] - d[1]); const Mat to = { kx * b->dx / 96, 0, 0, ky * b->dy / 96, (s[0] - d[0] * kx) * b->dx / 96, (s[1] - d[1] * ky) * b->dy / 96 }; if (!inv(w, iv)) return; mul(iv, to, m);
    Path p = { 0 }; Edges e = { 0 }; path_rect(&p, d); path_edges(&p, w, false, &e); free(p.s); i32 cl[4], bx[4]; clip_box(t, cl); u8 *cov = cov_fill(e.e, e.n, false, cl, bx); free(e.e); if (!cov) return;
    i32 lim[4] = { (i32)floorf(s[0] * b->dx / 96), (i32)floorf(s[1] * b->dy / 96), (i32)ceilf(s[2] * b->dx / 96), (i32)ceilf(s[3] * b->dy / 96) }; for (int i = 0; i < 2; i++) { const i32 n = (i32)(i ? b->h : b->w); if (lim[i] < 0) lim[i] = 0; if (lim[i] >= n) lim[i] = n - 1; if (lim[i + 2] > n) lim[i + 2] = n; if (lim[i + 2] <= lim[i]) lim[i + 2] = lim[i] + 1; }
    const bool straight = m[1] == 0 && m[2] == 0 && fabsf(m[0] - 1) < 1e-5f && fabsf(m[3] - 1) < 1e-5f && fabsf(m[4] - roundf(m[4])) < 1e-3f && fabsf(m[5] - roundf(m[5])) < 1e-3f, linear = interp && !straight; const u32 a8 = (u32)(fminf(fmaxf(op, 0), 1) * 255 + .5f); Paint pt; if (mask_by && !paint_open(&pt, mask_by, w, 1)) { free(cov); return; }
    for (i32 y = bx[1]; y < bx[3]; y++) for (i32 x = bx[0]; x < bx[2]; x++) {
        u32 a = cov[(size_t)(y - bx[1]) * (size_t)(bx[2] - bx[0]) + (size_t)(x - bx[0])]; if (!a) continue; a = (a * clip_cov(clip_of(t), x, y) + 127) / 255; float q[2], v[4]; map(m, (float)x + .5f, (float)y + .5f, q); u32 *dd = t->px + (size_t)y * t->bm->w + (size_t)x;
        if (straight && !mask_by) { i32 i = (i32)floorf(q[0]), j = (i32)floorf(q[1]); i = i < lim[0] ? lim[0] : i >= lim[2] ? lim[2] - 1 : i; j = j < lim[1] ? lim[1] : j >= lim[3] ? lim[3] - 1 : j; *dd = blend(*dd, a8 == 255 ? b->px[(size_t)j * b->w + (size_t)i] : mul8(b->px[(size_t)j * b->w + (size_t)i], a8), a, t->s.blend); continue; }
        bmp_at(b, q[0], q[1], 0, 0, linear, lim, v);
        if (mask_by) { u32 s2; if (pt.plain) s2 = pt.solid; else { float z[4]; paint_at(&pt, x, y, z); s2 = pack(z); } *dd = blend(*dd, s2, (u32)((float)a * v[3] + .5f), t->s.blend); } else { for (int i = 0; i < 4; i++) v[i] *= op; *dd = blend(*dd, pack(v), a, t->s.blend); }
    }
    free(cov);
}
static bool bmp_mine(void *p);
M(rt, DrawBitmap) { const float op = argf(c, 3); LIVE; if (bmp_mine(P(void, 1))) draw_bitmap(t, P(Bmp, 1), P(float, 2), op, U32(4), P(float, 5), NULL); return 0; }
M(rt, DrawBitmap2) { return rt_DrawBitmap(c); }
M(rt, FillOpacityMask) { LIVE; if (bmp_mine(P(void, 1)) && P(Brush, 2)) draw_bitmap(t, P(Bmp, 1), P(float, 4), 1, 1, P(float, 5), P(Brush, 2)); return 0; }
M(rt, FillOpacityMask2) { LIVE; if (bmp_mine(P(void, 1)) && P(Brush, 2)) draw_bitmap(t, P(Bmp, 1), P(float, 3), 1, 1, P(float, 4), P(Brush, 2)); return 0; }
M(rt, DrawImage) { LIVE; const float *off = P(float, 2), *r = P(float, 3); Bmp *b = P(Bmp, 1); if (!bmp_mine(b)) { t->err = UNSUPPORTED_OP; return 0; } const float w = r ? r[2] - r[0] : (float)b->w * 96 / b->dx, h = r ? r[3] - r[1] : (float)b->h * 96 / b->dy, x = off ? off[0] : 0, y = off ? off[1] : 0, d[4] = { x, y, x + w, y + h }; draw_bitmap(t, b, d, 1, U32(4), r, NULL); return 0; } // (ảnh, chỗ, khung, nội suy, trộn)

// ==== chữ ====
typedef struct { Edges e; float at[2], first[2]; const float *m; } Pen;
static void pen_put(void *who, const float *p, int op) {
    Pen *q = who; float o[8];
    if (op < 0) edges_add(&q->e, q->at[0], q->at[1], q->first[0], q->first[1]); else if (op == 0) { map(q->m, p[0], p[1], q->first); memcpy(q->at, q->first, 8); }
    else if (op == 1) { map(q->m, p[0], p[1], o); edges_add(&q->e, q->at[0], q->at[1], o[0], o[1]); memcpy(q->at, o, 8); } else { memcpy(o, q->at, 8); for (int i = 0; i < 3; i++) map(q->m, p[i * 2], p[i * 2 + 1], o + 2 + i * 2); edges_curve(&q->e, o); memcpy(q->at, o + 6, 8); }
}
static void draw_run(Rt *t, float x, float y, const void *run, const Brush *b) {
    Mat w, m; const Mat mv = { 1, 0, 0, 1, x, y }; if (!run || !b) return; world(t, w); mul(mv, w, m); Pen p = { .m = m }; if (!dwrite_run_outline(run, pen_put, &p)) { free(p.e.e); return; }
    if (dwrite_run_bold(run)) { float em; memcpy(&em, (const u8 *)run + 8, 4); const int n = p.e.n; const float d = em / 24 * hypotf(m[0], m[1]); for (int i = 0; i < n; i++) edges_add(&p.e, p.e.e[i * 4] + d, p.e.e[i * 4 + 1], p.e.e[i * 4 + 2] + d, p.e.e[i * 4 + 3]); }
    const u32 aa = t->s.aa; t->s.aa = t->s.taa == 3; put_edges(t, &p.e, false, b, NULL); t->s.aa = aa; // taa 3: ALIASED
}
typedef struct { Ob o; Rt *t; Brush *b; u32 opts; } Rend;
static bool brush_mine(void *p);
static const Brush *rend_brush(const Rend *r, void *effect) { return brush_mine(effect) ? effect : r->b; }
M(rend, IsPixelSnappingDisabled) { if (P(u32, 2)) *P(u32, 2) = P(Rend, 0)->opts & 1; return 0; }
M(rend, GetCurrentTransform) { if (P(void, 2)) memcpy(P(void, 2), P(Rend, 0)->t->s.m, 24); return 0; }
M(rend, GetPixelsPerDip) { if (P(float, 2)) *P(float, 2) = P(Rend, 0)->t->dx / 96; return 0; }
M(rend, DrawGlyphRun) { Rend *r = P(Rend, 0); draw_run(r->t, argf(c, 2), argf(c, 3), P(void, 5), rend_brush(r, P(void, 7))); return 0; }
static u64 rend_line(Cpu *c) { Rend *r = P(Rend, 0); const float x = argf(c, 2), y = argf(c, 3), *u = P(float, 4); if (!u) return E_INVALIDARG; const float v[4] = { x, y + u[2], x + u[0], y + u[2] + u[1] }; Path p = { 0 }; path_rect(&p, v); fill_path(r->t, &p, false, rend_brush(r, P(void, 5)), NULL); free(p.s); return 0; }
M(rend, DrawUnderline) { return rend_line(c); }
M(rend, DrawStrikethrough) { return rend_line(c); }
M(rend, DrawInlineObject) { const float x = argf(c, 2), y = argf(c, 3); const u64 a[7] = { arg(c, 1), arg(c, 0), fbits(x), fbits(y), arg(c, 5), arg(c, 6), arg(c, 7) }; return P(void, 4) ? ccall(P(void, 4), 3, 7, a) : E_INVALIDARG; }
static const ApiFn vt_rend[] = { o_QueryInterface, o_AddRef, o_Release, rend_IsPixelSnappingDisabled, rend_GetCurrentTransform, rend_GetPixelsPerDip, rend_DrawGlyphRun, rend_DrawUnderline, rend_DrawStrikethrough, rend_DrawInlineObject };
static void draw_layout(Rt *t, void *layout, float x, float y, Brush *b, u32 opts) {
    float mw = 0, mh = 0; Rend r = { .o = { .vt = VT(rend, "IDWriteTextRenderer"), .ids = IID_Rend, .idn = 2 }, .t = t, .b = b, .opts = opts }; atomic_init(&r.o.ref, 1 << 20);
    const bool cut = opts & 2 && t->clips < 63; if (cut) { com_call(layout, 42, 0, NULL); mw = self->cpu.x[0].f[0]; com_call(layout, 43, 0, NULL); mh = self->cpu.x[0].f[0]; Mat w; float a[2], z[2]; world(t, w); map(w, x, y, a); map(w, x + mw, y + mh, z); const Clip *k = clip_of(t); Clip n = { { fmaxf(k->r[0], fminf(a[0], z[0])), fmaxf(k->r[1], fminf(a[1], z[1])), fminf(k->r[2], fmaxf(a[0], z[0])), fminf(k->r[3], fmaxf(a[1], z[1])) } }; if (n.r[2] < n.r[0]) n.r[2] = n.r[0]; if (n.r[3] < n.r[1]) n.r[3] = n.r[1]; t->clip[++t->clips] = n; }
    const u64 a[4] = { 0, (u64)&r, fbits(x), fbits(y) }; ccall(layout, 58, 4, a); if (cut) t->clips--;
}
M(rt, DrawGlyphRun) { LIVE; float p[2]; pt_of(arg(c, 1), p); draw_run(t, p[0], p[1], P(void, 2), P(Brush, 3)); return 0; }
M(rt, DrawGlyphRun2) { LIVE; float p[2]; pt_of(arg(c, 1), p); draw_run(t, p[0], p[1], P(void, 2), P(Brush, 4)); return 0; }
M(rt, DrawTextLayout) { LIVE; float p[2]; pt_of(arg(c, 1), p); if (P(void, 2) && P(Brush, 3)) draw_layout(t, P(void, 2), p[0], p[1], P(Brush, 3), U32(4)); return 0; }
static void *dw_factory(void) { static void *f; if (!f) gcall(api_address("dwrite", "DWriteCreateFactory"), 3, (u64)0, (u64)&IID_Dw, (u64)&f); return f; }
M(rt, DrawText) { // (chữ, dài, khuôn, khung, cọ, tuỳ chọn, kiểu đo)
    LIVE; const float *r = P(float, 4); void *l = NULL, *f = dw_factory(); Brush *b = P(Brush, 5); const u32 op = U32(6); if (!r || !b || !f || !P(void, 3) || !U32(2)) return 0;
    const u64 a[6] = { arg(c, 1), U32(2), arg(c, 3), fbits(fmaxf(r[2] - r[0], 0)), fbits(fmaxf(r[3] - r[1], 0)), (u64)&l }; if (com_call(f, 18, 6, a) >> 31 || !l) return 0;
    draw_layout(t, l, r[0], r[1], b, op); com_release(l); return 0;
}

// ==== trạng thái, khung cắt, lớp ====
M(rt, SetTransform) { memcpy(P(Rt, 0)->s.m, P(void, 1) ? P(void, 1) : IDENT, 24); return 0; }
M(rt, GetTransform) { if (P(void, 1)) memcpy(P(void, 1), P(Rt, 0)->s.m, 24); return 0; }
M(rt, SetAntialiasMode) { P(Rt, 0)->s.aa = U32(1); return 0; } // 0 mịn, 1 răng cưa
M(rt, GetAntialiasMode) { return P(Rt, 0)->s.aa; }
M(rt, SetTextAntialiasMode) { P(Rt, 0)->s.taa = U32(1); return 0; }
M(rt, GetTextAntialiasMode) { return P(Rt, 0)->s.taa; }
static void state_params(State *s, void *p) { void *old = s->params; s->params = com_addref(p); com_release(old); }
M(rt, SetTextRenderingParams) { state_params(&P(Rt, 0)->s, P(void, 1)); return 0; }
M(rt, GetTextRenderingParams) { if (P(void *, 1)) *P(void *, 1) = com_addref(P(Rt, 0)->s.params); return 0; }
M(rt, SetTags) { P(Rt, 0)->s.tag[0] = arg(c, 1); P(Rt, 0)->s.tag[1] = arg(c, 2); return 0; }
M(rt, GetTags) { for (int i = 0; i < 2; i++) if (P(u64, 1 + i)) *P(u64, 1 + i) = P(Rt, 0)->s.tag[i]; return 0; }
M(rt, SetPrimitiveBlend) { P(Rt, 0)->s.blend = U32(1); return 0; }
M(rt, GetPrimitiveBlend) { return P(Rt, 0)->s.blend; }
M(rt, SetUnitMode) { P(Rt, 0)->s.unit = U32(1); return 0; }
M(rt, GetUnitMode) { return P(Rt, 0)->s.unit; }
M(rt, SaveDrawingState) { T; StateO *b = P(StateO, 1); if (b) { void *old = b->s.params; b->s = t->s; com_addref(b->s.params); com_release(old); } return 0; }
M(rt, RestoreDrawingState) { T; StateO *b = P(StateO, 1); if (b) { void *old = t->s.params; t->s = b->s; com_addref(t->s.params); com_release(old); } return 0; }
static Clip clip_make(const Rt *t, const float *r) { // hộp thẳng trục bao khung đã biến đổi, giao với khung đang có
    Mat m; world(t, m); float b[4] = { 1e9f, 1e9f, -1e9f, -1e9f }, q[2]; for (int i = 0; i < 4; i++) { map(m, fmaxf(fminf(r[i & 1 ? 2 : 0], 1e6f), -1e6f), fmaxf(fminf(r[i & 2 ? 3 : 1], 1e6f), -1e6f), q); b[0] = fminf(b[0], q[0]); b[1] = fminf(b[1], q[1]); b[2] = fmaxf(b[2], q[0]); b[3] = fmaxf(b[3], q[1]); }
    const Clip *k = clip_of(t); Clip n; for (int i = 0; i < 2; i++) { n.r[i] = fmaxf(k->r[i], b[i]); n.r[i + 2] = fmaxf(fminf(k->r[i + 2], b[i + 2]), n.r[i]); } return n;
}
M(rt, PushAxisAlignedClip) { T; if (!t->drawing || !P(float, 1)) { t->err = WRONG_STATE; return 0; } if (t->clips >= 63) { t->err = E_OUTOFMEMORY; return 0; } Clip n = clip_make(t, P(float, 1)); if (U32(2)) for (int i = 0; i < 4; i++) n.r[i] = roundf(n.r[i]); t->clip[++t->clips] = n; return 0; }
M(rt, PopAxisAlignedClip) { T; const int low = t->lays ? t->lay[t->lays - 1].clips + 1 : 0; if (t->clips > low) t->clips--; else t->err = 0x88990016u; return 0; } // POP_CALL_DID_NOT_MATCH_PUSH
M(rt, PushLayer) {
    LIVE; const u8 *v = P(u8, 1); if (!v || t->lays >= 32 || t->clips >= 63) { t->err = v ? E_OUTOFMEMORY : E_INVALIDARG; return 0; }
    Lay *l = &t->lay[t->lays]; Geo *g; float mt[6]; memset(l, 0, sizeof *l); memcpy(&g, v + 16, 8); memcpy(mt, v + 28, 24); memcpy(&l->op, v + 52, 4); memcpy(&l->br, v + 56, 8);
    u32 *px = calloc((size_t)t->bm->w * t->bm->h, 4); if (!px) { t->err = E_OUTOFMEMORY; return 0; }
    l->px = t->px; l->clips = t->clips; ob_keep(l->br); const Clip k = clip_make(t, (const float *)(const void *)v);
    if (g) { Edges e = { 0 }; Mat w, m; i32 cl[4] = { (i32)floorf(k.r[0]), (i32)floorf(k.r[1]), (i32)ceilf(k.r[2]), (i32)ceilf(k.r[3]) }; world(t, w); mul(mt, w, m); path_edges(&g->p, m, false, &e); l->mask = cov_fill(e.e, e.n, !g->mode, cl, l->mbox); l->masked = true; free(e.e); }
    t->clip[++t->clips] = k; t->px = px; t->lays++; return 0;
}
M(rt, PushLayer2) { return rt_PushLayer(c); }
M(rt, PopLayer) {
    LIVE; if (!t->lays) { t->err = 0x88990016u; return 0; }
    Lay *l = &t->lay[t->lays - 1]; i32 b[4]; if (t->clips > l->clips + 1) t->clips = l->clips + 1; clip_box(t, b); Paint p; Mat w; world(t, w); const bool br = l->br && paint_open(&p, l->br, w, 1); const u32 a8 = (u32)(fminf(fmaxf(l->op, 0), 1) * 255 + .5f);
    for (i32 y = b[1]; y < b[3]; y++) for (i32 x = b[0]; x < b[2]; x++) {
        const u32 s = t->px[(size_t)y * t->bm->w + (size_t)x]; if (!s) continue; u32 a = clip_cov(clip_of(t), x, y);
        if (l->masked) { if (!l->mask || x < l->mbox[0] || x >= l->mbox[2] || y < l->mbox[1] || y >= l->mbox[3]) continue; a = (a * l->mask[(size_t)(y - l->mbox[1]) * (size_t)(l->mbox[2] - l->mbox[0]) + (size_t)(x - l->mbox[0])] + 127) / 255; }
        a = (a * a8 + 127) / 255; if (br) { if (p.plain) a = (a * (p.solid >> 24) + 127) / 255; else { float v[4]; paint_at(&p, x, y, v); a = (u32)((float)a * v[3] + .5f); } }
        u32 *d = l->px + (size_t)y * t->bm->w + (size_t)x; if (a) *d = blend(*d, s, a, 0);
    }
    free(t->px); free(l->mask); ob_put(l->br); t->px = l->px; t->clips = l->clips; t->lays--; return 0;
}

// ==== ảnh Direct3D đứng sau một Bmp ====
static void swap_rb(u32 *p, size_t n) { for (size_t i = 0; i < n; i++) { const u32 v = p[i]; p[i] = (v & 0xff00ff00) | (v >> 16 & 255) | (v & 255) << 16; } }
typedef struct { u64 p; u32 row, slice; } Mapped;
static bool tex_ctx(Bmp *b, void **dev, void **cx) { u64 a = (u64)dev; *dev = *cx = NULL; com_call(b->tex, 3, 1, &a); if (!*dev) return false; a = (u64)cx; com_call(*dev, 40, 1, &a); return *cx != NULL; }
static void bmp_pull(Bmp *b) { // GPU -> CPU, qua một ảnh STAGING
    b->stale = false;
    if (!b->tex) return;
    void *dev, *cx, *st = NULL; if (tex_ctx(b, &dev, &cx)) {
        u32 d[11]; u64 a[5] = { (u64)d }; com_call(b->tex, 10, 1, a); d[2] = d[3] = 1; d[5] = 1; d[6] = 0; d[7] = 3; d[8] = 0; d[9] = 0x20000; d[10] = 0; a[1] = 0; a[2] = (u64)&st;
        if (!(com_call(dev, 5, 3, a) >> 31) && st) { const u64 q[8] = { (u64)st, 0, 0, 0, 0, (u64)b->tex, 0, 0 }; com_call(cx, 46, 8, q); Mapped m = { 0 }; const u64 mp[5] = { (u64)st, 0, 1, 0, (u64)&m }; if (!(com_call(cx, 14, 5, mp) >> 31) && m.p) { for (u32 y = 0; y < b->h; y++) memcpy(b->px + (size_t)y * b->w, (const u8 *)m.p + (size_t)y * m.row, (size_t)b->w * 4); const u64 um[2] = { (u64)st, 0 }; com_call(cx, 15, 2, um); if (b->fmt == 28 || b->fmt == 29) swap_rb(b->px, (size_t)b->w * b->h); if (b->alpha == 3) for (size_t i = 0; i < (size_t)b->w * b->h; i++) b->px[i] |= 0xff000000u; } com_release(st); }
    }
    com_release(cx); com_release(dev);
}
static void bmp_push(Bmp *b) {
    if (!b->tex || !b->dirty) return;
    b->dirty = false; const bool rb = b->fmt == 28 || b->fmt == 29; const size_t n = (size_t)b->w * b->h; void *dev, *cx;
    if (tex_ctx(b, &dev, &cx)) { if (rb) swap_rb(b->px, n); const u64 a[6] = { (u64)b->tex, 0, 0, (u64)b->px, b->w * 4ull, 0 }; com_call(cx, 48, 6, a); if (rb) swap_rb(b->px, n); }
    com_release(cx); com_release(dev);
}

// ==== mở và kết thúc một lượt vẽ ====
static void bmp_fin(void *p) { Bmp *b = p; free(b->px); com_release(b->tex); com_release(b->surf); ob_put(b->f); }
static Bmp *bmp_new(Fac *f, u32 w, u32 h, u32 fmt, u32 alpha, float dx, float dy);
static u32 wic_io(Rt *t, bool wr) { // ảnh WIC đích: khoá, chép vào hay ra
    void *lk = NULL; const u64 a[3] = { 0, wr ? 3 : 1, (u64)&lk }; u32 st = 0, n = 0, r = com_call(t->wic, 8, 3, a); u8 *p = NULL; if (r >> 31 || !lk) return r;
    u64 q[2] = { (u64)&st }; com_call(lk, 4, 1, q); q[0] = (u64)&n; q[1] = (u64)&p; com_call(lk, 5, 2, q);
    for (u32 y = 0; p && y < t->bm->h; y++) { u32 *d = t->bm->px + (size_t)y * t->bm->w; if (wr) memcpy(p + (size_t)y * st, d, (size_t)t->bm->w * 4); else memcpy(d, p + (size_t)y * st, (size_t)t->bm->w * 4); } com_release(lk); return 0;
}
M(rt, BeginDraw) {
    T; if (t->drawing) { t->err = WRONG_STATE; return 0; } t->drawing = true; t->err = 0; t->clips = t->lays = 0; if (!t->bm) return 0;
    if (t->bm->tex) t->bm->stale = true;
    if (t->kind == T_WIC) wic_io(t, false);
    if (t->kind == T_DC && t->dc) { gdi("BitBlt", 9, t->dib_dc, (u64)0, (u64)0, (u64)t->bm->w, (u64)t->bm->h, t->dc, (u64)(i64)t->rc[0], (u64)(i64)t->rc[1], (u64)0xcc0020); gdi("GdiFlush", 0, (u64)0); for (size_t i = 0; i < (size_t)t->bm->w * t->bm->h; i++) t->bm->px[i] |= 0xff000000u; }
    t->px = t->bm->px; t->clip[0] = (Clip){ { 0, 0, (float)t->bm->w, (float)t->bm->h } }; return 0;
}
static u32 finish(Rt *t) {
    Bmp *b = t->bm; if (!b) return 0; if (t->kind == T_HWND) { gui_present_image(t->hwnd, b->px, (int)b->w, (int)b->h, (int)b->w * 4); }
    else if (t->kind == T_WIC) return wic_io(t, true); else if (t->kind == T_DC && t->dc) { gdi("GdiFlush", 0, (u64)0); gdi("BitBlt", 9, t->dc, (u64)(i64)t->rc[0], (u64)(i64)t->rc[1], (u64)b->w, (u64)b->h, t->dib_dc, (u64)0, (u64)0, (u64)0xcc0020); } else bmp_push(b);
    return 0;
}
M(rt, Flush) { T; for (int i = 0; i < 2; i++) if (P(u64, 1 + i)) *P(u64, 1 + i) = t->s.tag[i]; if (t->bm && t->drawing && !t->lays) bmp_push(t->bm); return t->err; }
M(rt, EndDraw) {
    T; for (int i = 0; i < 2; i++) if (P(u64, 1 + i)) *P(u64, 1 + i) = t->err ? t->s.tag[i] : 0; if (!t->drawing) return WRONG_STATE; u32 r = t->err; if (!r && (t->lays || t->clips)) r = 0x88990016u;
    while (t->lays) { Lay *l = &t->lay[--t->lays]; free(t->px); free(l->mask); ob_put(l->br); t->px = l->px; } t->drawing = false; t->err = 0; t->clips = 0; const u32 e = finish(t); return r ? r : e;
}
static void *hidden_out(Cpu *c, const void *v, size_t n) { memcpy(P(void, 1), v, n); return P(void, 1); } // hàm thành viên trả struct: chỗ trả nằm ở tham số thứ hai
M(rt, GetPixelFormat) { T; return (u64)hidden_out(c, (u32[]){ t->bm ? t->bm->fmt : t->fmt, t->bm ? t->bm->alpha : t->alpha }, 8); }
M(rt, SetDpi) { T; const float x = argf(c, 1), y = argf(c, 2); if (x == 0 && y == 0) t->dx = t->dy = t->f->dpi; else if (x > 0 && y > 0) t->dx = x, t->dy = y; return 0; }
M(rt, GetDpi) { T; if (P(float, 1)) *P(float, 1) = t->dx; if (P(float, 2)) *P(float, 2) = t->dy; return 0; }
M(rt, GetSize) { T; const float v[2] = { t->bm ? (float)t->bm->w * 96 / t->dx : 0, t->bm ? (float)t->bm->h * 96 / t->dy : 0 }; return (u64)hidden_out(c, v, 8); }
M(rt, GetPixelSize) { T; const u32 v[2] = { t->bm ? t->bm->w : 0, t->bm ? t->bm->h : 0 }; return (u64)hidden_out(c, v, 8); }
M(rt, GetMaximumBitmapSize) { return MAXDIM; }
M(rt, IsSupported) { const u32 *p = P(u32, 1); return p && p[0] <= 2 && (p[1] == 0 || p[1] == 87 || p[1] == 28 || p[1] == 88 || p[1] == 91 || p[1] == 29); }
FACTORY(rt, Rt)
M(hw, CheckWindowState) { int w = 0, h = 0; return !gui_client_size(P(Rt, 0)->hwnd, &w, &h) || w <= 0 || h <= 0; } // 1: OCCLUDED
M(hw, Resize) { T; const u32 *v = P(u32, 1); if (!v || !v[0] || !v[1] || v[0] > MAXDIM || v[1] > MAXDIM) return E_INVALIDARG; Bmp *b = bmp_new(t->f, v[0], v[1], t->fmt, t->alpha, t->dx, t->dy); if (!b) return E_OUTOFMEMORY; ob_put(t->bm); t->bm = b; if (t->drawing) t->px = b->px, t->clip[0] = (Clip){ { 0, 0, (float)b->w, (float)b->h } }; return 0; }
M(hw, GetHwnd) { return P(Rt, 0)->hwnd; }
static void dib_drop(Rt *t) { if (t->dib_dc) { gdi("SelectObject", 2, t->dib_dc, t->dib_old); gdi("DeleteObject", 1, t->dib); gdi("DeleteDC", 1, t->dib_dc); if (t->bm) t->bm->px = NULL; } t->dib_dc = 0; }
M(dc, BindDC) { // (hdc, RECT*)
    T; const i32 *r = P(i32, 2); if (!arg(c, 1) || !r || r[2] <= r[0] || r[3] <= r[1] || r[2] - r[0] > (i32)MAXDIM || r[3] - r[1] > (i32)MAXDIM) return E_INVALIDARG; const u32 w = (u32)(r[2] - r[0]), h = (u32)(r[3] - r[1]); t->dc = arg(c, 1); memcpy(t->rc, r, 16);
    if (t->bm && t->bm->w == w && t->bm->h == h) return 0;
    u32 bi[12] = { 40, w, (u32)-(i32)h, 1 | 32u << 16 }; u32 *px = NULL; dib_drop(t); ob_put(t->bm); t->bm = NULL; Bmp *b = bmp_new(t->f, w, h, t->fmt, t->alpha, t->dx, t->dy); if (!b) return E_OUTOFMEMORY;
    t->dib_dc = gdi("CreateCompatibleDC", 1, t->dc); t->dib = gdi("CreateDIBSection", 6, (u64)0, (u64)bi, (u64)0, (u64)&px, (u64)0, (u64)0); t->dib_old = gdi("SelectObject", 2, t->dib_dc, t->dib); if (!px) { ob_put(b); return E_OUTOFMEMORY; } free(b->px); b->px = px; t->bm = b; return 0;
}
M(br, GetBitmap) { OUT(1); *out = ob_keep(P(Rt, 0)->bm); return 0; }

// ==== tạo tài nguyên ====
static void brush_fin(void *p) { Brush *b = p; ob_put(b->st); ob_put(b->b); ob_put(b->f); }
static Brush *brush_new(Fac *f, u64 vt, const Guid *ids, int n, int kind, const float *prop) { Brush *b = ob_new(sizeof *b, vt, ids, n, brush_fin); if (b) { b->f = ob_keep(f); b->kind = (u8)kind; b->op = prop ? prop[0] : 1; memcpy(b->m, prop ? prop + 1 : IDENT, 24); } return b; }
FACTORY(bsh, Brush)
M(bsh, SetOpacity) { P(Brush, 0)->op = argf(c, 1); return 0; }
M(bsh, GetOpacity) { return retf(c, P(Brush, 0)->op); }
M(bsh, SetTransform) { memcpy(P(Brush, 0)->m, P(void, 1) ? P(void, 1) : IDENT, 24); return 0; }
M(bsh, GetTransform) { if (P(void, 1)) memcpy(P(void, 1), P(Brush, 0)->m, 24); return 0; }
M(sol, SetColor) { if (P(void, 1)) memcpy(P(Brush, 0)->v, P(void, 1), 16); return 0; }
M(sol, GetColor) { return (u64)hidden_out(c, P(Brush, 0)->v, 16); }
#define POINTS(cls, name, at) M(cls, Set##name) { pt_of(arg(c, 1), P(Brush, 0)->v + (at)); return 0; } M(cls, Get##name) { return (u64)hidden_out(c, P(Brush, 0)->v + (at), 8); }
POINTS(lin, StartPoint, 0) POINTS(lin, EndPoint, 2) POINTS(rad, Center, 0) POINTS(rad, GradientOriginOffset, 2)
M(rad, SetRadiusX) { P(Brush, 0)->v[4] = argf(c, 1); return 0; }
M(rad, SetRadiusY) { P(Brush, 0)->v[5] = argf(c, 1); return 0; }
M(rad, GetRadiusX) { return retf(c, P(Brush, 0)->v[4]); }
M(rad, GetRadiusY) { return retf(c, P(Brush, 0)->v[5]); }
M(lin, GetGradientStopCollection) { if (P(void *, 1)) *P(void *, 1) = ob_keep(P(Brush, 0)->st); return 0; }
M(bb, SetExtendModeX) { P(Brush, 0)->ex = U32(1); return 0; }
M(bb, SetExtendModeY) { P(Brush, 0)->ey = U32(1); return 0; }
M(bb, GetExtendModeX) { return P(Brush, 0)->ex; }
M(bb, GetExtendModeY) { return P(Brush, 0)->ey; }
M(bb, SetInterpolationMode) { P(Brush, 0)->im = U32(1); return 0; }
M(bb, GetInterpolationMode) { return P(Brush, 0)->im > 1 ? 1 : P(Brush, 0)->im; }
M(bb, SetInterpolationMode1) { P(Brush, 0)->im = U32(1); return 0; }
M(bb, GetInterpolationMode1) { return P(Brush, 0)->im; }
M(bb, SetBitmap) { Brush *b = P(Brush, 0); if (P(void, 1) && !bmp_mine(P(void, 1))) return 0; void *old = b->b; b->b = ob_keep(P(void, 1)); ob_put(old); return 0; }
M(bb, GetBitmap) { if (P(void *, 1)) *P(void *, 1) = ob_keep(P(Brush, 0)->b); return 0; }
static const ApiFn vt_sol[] = { o_QueryInterface, o_AddRef, o_Release, bsh_GetFactory, bsh_SetOpacity, bsh_SetTransform, bsh_GetOpacity, bsh_GetTransform, sol_SetColor, sol_GetColor };
static const ApiFn vt_lin[] = { o_QueryInterface, o_AddRef, o_Release, bsh_GetFactory, bsh_SetOpacity, bsh_SetTransform, bsh_GetOpacity, bsh_GetTransform, lin_SetStartPoint, lin_SetEndPoint, lin_GetStartPoint, lin_GetEndPoint, 
    lin_GetGradientStopCollection };
static const ApiFn vt_rad[] = { o_QueryInterface, o_AddRef, o_Release, bsh_GetFactory, bsh_SetOpacity, bsh_SetTransform, bsh_GetOpacity, bsh_GetTransform, rad_SetCenter, rad_SetGradientOriginOffset, rad_SetRadiusX, rad_SetRadiusY, rad_GetCenter, 
    rad_GetGradientOriginOffset, rad_GetRadiusX, rad_GetRadiusY, lin_GetGradientStopCollection };
static const ApiFn vt_bb[] = { o_QueryInterface, o_AddRef, o_Release, bsh_GetFactory, bsh_SetOpacity, bsh_SetTransform, bsh_GetOpacity, bsh_GetTransform, bb_SetExtendModeX, bb_SetExtendModeY, bb_SetInterpolationMode, bb_SetBitmap, bb_GetExtendModeX, 
    bb_GetExtendModeY, bb_GetInterpolationMode, bb_GetBitmap, bb_SetInterpolationMode1, bb_GetInterpolationMode1 };
static bool brush_mine(void *p) { const u64 v = p ? *(u64 *)p : 0; return v && (v == VT(sol, "ID2D1SolidColorBrush") || v == VT(lin, "ID2D1LinearGradientBrush") || v == VT(rad, "ID2D1RadialGradientBrush") || v == VT(bb, "ID2D1BitmapBrush")); }
static void stops_fin(void *p) { free(((Stops *)p)->s); ob_put(((Stops *)p)->f); }
FACTORY(sts, Stops)
M(sts, GetGradientStopCount) { return P(Stops, 0)->n; }
M(sts, GetGradientStops) { const Stops *s = P(Stops, 0); memcpy(P(void, 1), s->s, (U32(2) < s->n ? U32(2) : s->n) * 20ull); return 0; }
M(sts, GetGradientStops1) { const Stops *s = P(Stops, 0); memcpy(P(void, 1), s->s, (U32(2) < s->n ? U32(2) : s->n) * 20ull); return 0; }
M(sts, GetColorInterpolationGamma) { return P(Stops, 0)->gamma; }
M(sts, GetExtendMode) { return P(Stops, 0)->ext; }
M(sts, GetPreInterpolationSpace) { return 1; }
M(sts, GetPostInterpolationSpace) { return 1; }
M(sts, GetBufferPrecision) { return 1; }
M(sts, GetColorInterpolationMode) { return 0; }
static const ApiFn vt_sts[] = { o_QueryInterface, o_AddRef, o_Release, sts_GetFactory, sts_GetGradientStopCount, sts_GetGradientStops, sts_GetColorInterpolationGamma, sts_GetExtendMode, sts_GetGradientStops1, sts_GetPreInterpolationSpace, 
    sts_GetPostInterpolationSpace, sts_GetBufferPrecision, sts_GetColorInterpolationMode };
static int stop_cmp(const void *a, const void *b) { const float x = *(const float *)a, y = *(const float *)b; return x < y ? -1 : x > y; }
static u32 stops_make(Fac *f, const float *s, u32 n, u32 gamma, u32 ext_, void **out) { if (!s || !n || n > 4096) return E_INVALIDARG; Stops *o = ob_new(sizeof *o, VT(sts, "ID2D1GradientStopCollection"), IID_Stops, 3, stops_fin); if (!o || !(o->s = malloc(n * 20ull))) { ob_put(o); return E_OUTOFMEMORY; } o->f = ob_keep(f); memcpy(o->s, s, n * 20ull); o->n = n; o->gamma = gamma; o->ext = ext_; for (u32 i = 1; i < n; i++) if (o->s[i * 5] < o->s[i * 5 - 5]) { qsort(o->s, n, 20, stop_cmp); break; } *out = o; return 0; }
M(rt, CreateGradientStopCollection) { OUT(5); return stops_make(P(Rt, 0)->f, P(float, 1), U32(2), U32(3), U32(4), out); }
M(rt, CreateGradientStopCollection2) { OUT(8); return stops_make(P(Rt, 0)->f, P(float, 1), U32(2), 0, U32(6), out); }
M(rt, CreateSolidColorBrush) { OUT(3); if (!P(void, 1)) return E_INVALIDARG; Brush *b = brush_new(P(Rt, 0)->f, VT(sol, "ID2D1SolidColorBrush"), IID_Solid, 3, 0, P(float, 2)); if (b) memcpy(b->v, P(void, 1), 16); GIVE(b); }
M(rt, CreateLinearGradientBrush) { OUT(4); if (!P(void, 1) || !P(void, 3)) return E_INVALIDARG; Brush *b = brush_new(P(Rt, 0)->f, VT(lin, "ID2D1LinearGradientBrush"), IID_Linear, 3, 1, P(float, 2)); if (b) memcpy(b->v, P(void, 1), 16), b->st = ob_keep(P(void, 3)); GIVE(b); }
M(rt, CreateRadialGradientBrush) { OUT(4); if (!P(void, 1) || !P(void, 3)) return E_INVALIDARG; Brush *b = brush_new(P(Rt, 0)->f, VT(rad, "ID2D1RadialGradientBrush"), IID_Radial, 3, 2, P(float, 2)); if (b) memcpy(b->v, P(void, 1), 24), b->st = ob_keep(P(void, 3)); GIVE(b); }
static u64 bmp_brush(Cpu *c) { OUT(4); const u32 *v = P(u32, 2); if (P(void, 1) && !bmp_mine(P(void, 1))) return E_INVALIDARG; Brush *b = brush_new(P(Rt, 0)->f, VT(bb, "ID2D1BitmapBrush"), IID_BmpBr, 4, 3, P(float, 3)); if (b) b->b = ob_keep(P(void, 1)), b->ex = v ? v[0] : 0, b->ey = v ? v[1] : 0, b->im = v ? v[2] : 1; GIVE(b); }
M(rt, CreateBitmapBrush) { return bmp_brush(c); }
M(rt, CreateBitmapBrush2) { return bmp_brush(c); }
static bool fmt_ok(u32 f) { return f == 87 || f == 91 || f == 88 || f == 28 || f == 29 || f == 65 || f == 61; } // BGRA, BGRX, RGBA, A8, R8
static void px_in(Bmp *b, u32 x, u32 y, u32 w, u32 h, const u8 *p, u32 pitch) { // từ dạng của chương trình về BGRA nhân sẵn
    for (u32 j = 0; j < h; j++) { u32 *d = b->px + (size_t)(y + j) * b->w + x; const u8 *s = p + (size_t)j * pitch; if (b->fmt == 65) for (u32 i = 0; i < w; i++) d[i] = s[i] * 0x01010101u; else if (b->fmt == 61) for (u32 i = 0; i < w; i++) d[i] = 0xff000000u | (u32)s[i] << 16; else { memcpy(d, s, (size_t)w * 4); if (b->fmt == 28 || b->fmt == 29) swap_rb(d, w); if (b->alpha == 3) for (u32 i = 0; i < w; i++) d[i] |= 0xff000000u; else if (b->alpha == 2) for (u32 i = 0; i < w; i++) d[i] = (d[i] & 0xff000000u) | (mul8(d[i], d[i] >> 24) & 0xffffff); } }
    b->dirty = true;
}
FACTORY(bmp, Bmp)
M(bmp, GetSize) { const Bmp *b = P(Bmp, 0); return (u64)hidden_out(c, (float[]){ (float)b->w * 96 / b->dx, (float)b->h * 96 / b->dy }, 8); }
M(bmp, GetPixelSize) { const Bmp *b = P(Bmp, 0); return (u64)hidden_out(c, (u32[]){ b->w, b->h }, 8); }
M(bmp, GetPixelFormat) { const Bmp *b = P(Bmp, 0); return (u64)hidden_out(c, (u32[]){ b->fmt, b->alpha }, 8); }
M(bmp, GetDpi) { const Bmp *b = P(Bmp, 0); if (P(float, 1)) *P(float, 1) = b->dx; if (P(float, 2)) *P(float, 2) = b->dy; return 0; }
static u32 copy_in(Bmp *d, const u32 *at, const Bmp *s, const u32 *rc) { const u32 all[4] = { 0, 0, s->w, s->h }, *r = rc ? rc : all, x = at ? at[0] : 0, y = at ? at[1] : 0; if (r[2] > s->w || r[3] > s->h || r[0] >= r[2] || r[1] >= r[3] || x > d->w || y > d->h || r[2] - r[0] > d->w - x || r[3] - r[1] > d->h - y) return E_INVALIDARG; for (u32 j = 0; j < r[3] - r[1]; j++) memmove(d->px + (size_t)(y + j) * d->w + x, s->px + (size_t)(r[1] + j) * s->w + r[0], (size_t)(r[2] - r[0]) * 4); d->dirty = true; bmp_push(d); return 0; }
M(bmp, CopyFromBitmap) { if (!bmp_mine(P(void, 2))) return E_INVALIDARG; if (P(Bmp, 2)->stale) bmp_pull(P(Bmp, 2)); return copy_in(P(Bmp, 0), P(u32, 1), P(Bmp, 2), P(u32, 3)); }
M(bmp, CopyFromRenderTarget) { Rt *t = P(Rt, 2); if (!t || !t->bm) return E_INVALIDARG; if (t->bm->tex && !t->drawing) bmp_pull(t->bm); return copy_in(P(Bmp, 0), P(u32, 1), t->bm, P(u32, 3)); }
M(bmp, CopyFromMemory) { Bmp *b = P(Bmp, 0); const u32 all[4] = { 0, 0, b->w, b->h }, *r = P(u32, 1) ? P(u32, 1) : all; if (!arg(c, 2) || r[2] > b->w || r[3] > b->h || r[0] > r[2] || r[1] > r[3]) return E_INVALIDARG; px_in(b, r[0], r[1], r[2] - r[0], r[3] - r[1], P(u8, 2), U32(3)); bmp_push(b); return 0; }
M(bmp, GetColorContext) { if (P(void *, 1)) *P(void *, 1) = NULL; return 0; }
M(bmp, GetOptions) { return P(Bmp, 0)->opts; }
M(bmp, GetSurface) { OUT(1); *out = com_addref(P(Bmp, 0)->surf); return *out ? 0 : 0x88990020u; }
M(bmp, Map) { Bmp *b = P(Bmp, 0); if (!P(u32, 2)) return E_INVALIDARG; if (!(b->opts & 4) || b->mapped) return b->mapped ? WRONG_STATE : E_INVALIDARG; if (b->stale) bmp_pull(b); b->mapped = true; const u32 st = b->w * 4; memcpy(P(u8, 2), &st, 4); memcpy(P(u8, 2) + 8, &b->px, 8); return 0; } // D2D1_BITMAP_OPTIONS_CPU_READ
M(bmp, Unmap) { P(Bmp, 0)->mapped = false; return 0; }
static const ApiFn vt_bmp[] = { o_QueryInterface, o_AddRef, o_Release, bmp_GetFactory, bmp_GetSize, bmp_GetPixelSize, bmp_GetPixelFormat, bmp_GetDpi, bmp_CopyFromBitmap, bmp_CopyFromRenderTarget, bmp_CopyFromMemory, bmp_GetColorContext, bmp_GetOptions, 
    bmp_GetSurface, bmp_Map, bmp_Unmap };
static bool bmp_mine(void *p) { return p && *(u64 *)p == VT(bmp, "ID2D1Bitmap"); }
static Bmp *bmp_new(Fac *f, u32 w, u32 h, u32 fmt, u32 alpha, float dx, float dy) { if (w > MAXDIM || h > MAXDIM) return NULL; Bmp *b = ob_new(sizeof *b, VT(bmp, "ID2D1Bitmap"), IID_Bmp, 4, bmp_fin); if (!b) return NULL; b->f = ob_keep(f); b->w = w; b->h = h; b->fmt = fmt ? fmt : 87; b->alpha = alpha ? alpha : 1; b->dx = dx > 0 ? dx : 96; b->dy = dy > 0 ? dy : 96; if (!(b->px = calloc((size_t)w * h + 1, 4))) { ob_put(b); return NULL; } return b; }
static u32 bitmap_make(Rt *t, u32 w, u32 h, const void *src, u32 pitch, const u32 *v, bool one, void **out) { // v: định dạng, alpha, dpi x, dpi y (float), [tuỳ chọn, hồ sơ màu]
    float dx = 0, dy = 0; if (v) memcpy(&dx, v + 2, 4), memcpy(&dy, v + 3, 4); const u32 fmt = v && v[0] ? v[0] : 87; if (!fmt_ok(fmt)) return BAD_FORMAT; if (w > MAXDIM || h > MAXDIM) return E_INVALIDARG;
    Bmp *b = bmp_new(t->f, w, h, fmt, v ? v[1] : 1, dx, dy); if (!b) return E_OUTOFMEMORY; if (one && v) b->opts = v[4]; if (src) px_in(b, 0, 0, w, h, src, pitch); *out = b; return 0;
}
M(rt, CreateBitmap) { OUT(5); u32 z[2]; memcpy(z, &c->r[RDX], 8); return bitmap_make(P(Rt, 0), z[0], z[1], P(void, 2), U32(3), P(u32, 4), false, out); }
M(rt, CreateBitmap2) { OUT(5); u32 z[2]; memcpy(z, &c->r[RDX], 8); return bitmap_make(P(Rt, 0), z[0], z[1], P(void, 2), U32(3), P(u32, 4), true, out); }
static u32 from_wic(Cpu *c, bool one) { // chỉ nhận ảnh 32 bit nhân sẵn hoặc không alpha, như Windows
    OUT(3); void *s = P(void, 1); u32 w = 0, h = 0, v[5] = { 87, 1, 0, 0, 0 }; Guid g; static const Guid pbgra = { 0x6fddc324, 0x4e03, 0x4bfe, { 0xb1, 0x85, 0x3d, 0x77, 0x76, 0x8d, 0xc9, 0x10 } }, bgr = { 0x6fddc324, 0x4e03, 0x4bfe, { 0xb1, 0x85, 0x3d, 0x77, 0x76, 0x8d, 0xc9, 0x0e } }, prgba = { 0x3cc4a650, 0xa527, 0x4d37, { 0xa9, 0x16, 0x31, 0x42, 0xc7, 0xeb, 0xed, 0xba } }, rgb = { 0xd98c6b95, 0x3efe, 0x47d6, { 0xbb, 0x25, 0xeb, 0x17, 0x48, 0xab, 0x0c, 0xf1 } }, a8 = { 0xe6cd0116, 0xeeba, 0x4161, { 0xaa, 0x85, 0x27, 0xdd, 0x9f, 0xb3, 0xa8, 0x95 } }; if (!s) return E_INVALIDARG;
    u64 a[4] = { (u64)&w, (u64)&h }; u32 r = com_call(s, 3, 2, a); if (r >> 31) return r; a[0] = (u64)&g; r = com_call(s, 4, 1, a); if (r >> 31) return r; if (P(u32, 2)) memcpy(v, P(void, 2), one ? 20 : 16);
    u32 f = guid_eq(&g, &pbgra) || guid_eq(&g, &bgr) ? 87 : guid_eq(&g, &prgba) || guid_eq(&g, &rgb) ? 28 : guid_eq(&g, &a8) ? 65 : 0; if (!f) return BAD_FORMAT; if (!P(u32, 2) || !P(u32, 2)[0]) v[0] = f; if (!P(u32, 2) || !P(u32, 2)[1]) v[1] = guid_eq(&g, &bgr) || guid_eq(&g, &rgb) ? 3 : 1;
    const u32 pitch = f == 65 ? (w + 3) & ~3u : w * 4; if (!w || !h || w > MAXDIM || h > MAXDIM) return E_INVALIDARG; u8 *p = malloc((size_t)pitch * h); if (!p) return E_OUTOFMEMORY; a[0] = 0; a[1] = pitch; a[2] = (u64)pitch * h; a[3] = (u64)p; r = com_call(s, 7, 4, a); if (!(r >> 31)) r = bitmap_make(P(Rt, 0), w, h, p, pitch, v, one, out); free(p); return r;
}
M(rt, CreateBitmapFromWicBitmap) { return from_wic(c, false); }
M(rt, CreateBitmapFromWicBitmap2) { return from_wic(c, true); }
static u32 surf_bitmap(Fac *f, void *surf, const u32 *v, void **out) { // IDXGISurface của ảnh Direct3D 11
    void *tex = NULL; u32 d[11] = { 0 }; if (!surf) return E_INVALIDARG; const u32 r = com_qi(surf, &IID_Tex2D, &tex); if (r >> 31 || !tex) return r >> 31 ? r : E_NOINTERFACE; const u64 a = (u64)d; com_call(tex, 10, 1, &a);
    if (!fmt_ok(d[4]) || d[4] == 65 || d[4] == 61 || d[5] > 1) { com_release(tex); return d[5] > 1 ? E_INVALIDARG : BAD_FORMAT; }
    float dx = 0, dy = 0; if (v) memcpy(&dx, v + 2, 4), memcpy(&dy, v + 3, 4); Bmp *b = bmp_new(f, d[0], d[1], d[4], v && v[1] ? v[1] : d[4] == 88 ? 3 : 1, dx, dy); if (!b) { com_release(tex); return E_OUTOFMEMORY; } b->tex = tex; b->surf = com_addref(surf); b->stale = true; b->opts = v ? v[4] : 0; *out = b; return 0;
}
M(rt, CreateBitmapFromDxgiSurface) { OUT(3); return surf_bitmap(P(Rt, 0)->f, P(void, 1), P(u32, 2), out); }
M(rt, CreateSharedBitmap) { OUT(4); void *b = NULL; if (!P(Guid, 1) || !P(void, 2)) return E_INVALIDARG; if (!(com_qi(P(void, 2), &IID_Bmp[0], &b) >> 31) && bmp_mine(b)) { *out = b; return 0; } return surf_bitmap(P(Rt, 0)->f, P(void, 2), NULL, out); }
M(rt, CreateMesh) { OUT(1); return UNSUPPORTED_OP; }
FACTORY(lyr, Layer)
M(lyr, GetSize) { return (u64)hidden_out(c, &P(Layer, 0)->w, 8); }
static const ApiFn vt_lyr[] = { o_QueryInterface, o_AddRef, o_Release, lyr_GetFactory, lyr_GetSize };
static void fac_drop(void *p) { ob_put(((Layer *)p)->f); }
M(rt, CreateLayer) { OUT(2); Layer *l = ob_new(sizeof *l, VT(lyr, "ID2D1Layer"), IID_Layer, 2, fac_drop); if (l) { l->f = ob_keep(P(Rt, 0)->f); if (P(float, 1)) memcpy(&l->w, P(void, 1), 8); } GIVE(l); }
static Rt *rt_new(Fac *f, int kind, u32 fmt, u32 alpha, float dx, float dy);
M(rt, CreateCompatibleRenderTarget) { // (cỡ dip*, cỡ điểm*, định dạng*, tuỳ chọn, ra)
    OUT(5); T; const float *z = P(float, 1); const u32 *px = P(u32, 2), *pf = P(u32, 3); const float bw = t->bm ? (float)t->bm->w : 1, bh = t->bm ? (float)t->bm->h : 1; float dx = t->dx, dy = t->dy; u32 w, h;
    if (px) { w = px[0]; h = px[1]; if (z && z[0] > 0 && z[1] > 0) dx = (float)w * 96 / z[0], dy = (float)h * 96 / z[1]; } else { w = (u32)ceilf(z ? z[0] * dx / 96 : bw); h = (u32)ceilf(z ? z[1] * dy / 96 : bh); } if (w > MAXDIM || h > MAXDIM) return E_INVALIDARG;
    Rt *n = rt_new(t->f, T_BMP, pf && pf[0] ? pf[0] : 87, pf && pf[1] ? pf[1] : 1, dx, dy); if (!n) return E_OUTOFMEMORY; if (!(n->bm = bmp_new(t->f, w ? w : 1, h ? h : 1, n->fmt, n->alpha, dx, dy))) { ob_put(n); return E_OUTOFMEMORY; } *out = n; return 0;
}
// ---- phần riêng của ID2D1DeviceContext ----
M(rt, SetTarget) { T; Bmp *b = P(Bmp, 1); if (b && !bmp_mine(b)) { t->err = UNSUPPORTED_OP; return 0; } if (t->bm == b) return 0; if (t->bm && t->drawing) bmp_push(t->bm); ob_keep(b); ob_put(t->bm); t->bm = b; t->px = b ? b->px : NULL; if (b) { t->alpha = b->alpha; t->fmt = b->fmt; if (t->drawing && b->tex) b->stale = true; t->clip[0] = (Clip){ { 0, 0, (float)b->w, (float)b->h } }; } return 0; }
M(rt, GetTarget) { if (P(void *, 1)) *P(void *, 1) = ob_keep(P(Rt, 0)->bm); return 0; }
M(rt, GetDevice) { if (P(void *, 1)) *P(void *, 1) = ob_keep(P(Rt, 0)->dev); return 0; }
M(rt, IsDxgiFormatSupported) { return fmt_ok(U32(1)); }
M(rt, IsBufferPrecisionSupported) { return U32(1) == 1 || U32(1) == 2; }
M(rt, SetRenderingControls) { return 0; }
M(rt, GetRenderingControls) { if (P(u32, 1)) memcpy(P(u32, 1), (u32[]){ 1, 512, 512 }, 12); return 0; }
M(rt, GetImageLocalBounds) { Bmp *b = P(Bmp, 1); if (!bmp_mine(b) || !P(void, 2)) return E_INVALIDARG; memcpy(P(void, 2), (float[]){ 0, 0, (float)b->w * 96 / b->dx, (float)b->h * 96 / b->dy }, 16); return 0; }
M(rt, CreateEffect) { OUT(2); log_api("d2d1: hiệu ứng %08x chưa có", P(Guid, 1) ? P(Guid, 1)->a : 0); return 0x88990028u; } // EFFECT_IS_NOT_REGISTERED
static const ApiFn vt_hw[] = { o_QueryInterface, o_AddRef, o_Release, rt_GetFactory, rt_CreateBitmap, rt_CreateBitmapFromWicBitmap, rt_CreateSharedBitmap, rt_CreateBitmapBrush, rt_CreateSolidColorBrush, rt_CreateGradientStopCollection, 
    rt_CreateLinearGradientBrush, rt_CreateRadialGradientBrush, rt_CreateCompatibleRenderTarget, rt_CreateLayer, rt_CreateMesh, rt_DrawLine, rt_DrawRectangle, rt_FillRectangle, rt_DrawRoundedRectangle, 
    rt_FillRoundedRectangle, rt_DrawEllipse, rt_FillEllipse, rt_DrawGeometry, rt_FillGeometry, NULL, rt_FillOpacityMask, rt_DrawBitmap, rt_DrawText, rt_DrawTextLayout, rt_DrawGlyphRun, rt_SetTransform, rt_GetTransform, 
    rt_SetAntialiasMode, rt_GetAntialiasMode, rt_SetTextAntialiasMode, rt_GetTextAntialiasMode, rt_SetTextRenderingParams, rt_GetTextRenderingParams, rt_SetTags, rt_GetTags, rt_PushLayer, rt_PopLayer, rt_Flush, 
    rt_SaveDrawingState, rt_RestoreDrawingState, rt_PushAxisAlignedClip, rt_PopAxisAlignedClip, rt_Clear, rt_BeginDraw, rt_EndDraw, rt_GetPixelFormat, rt_SetDpi, rt_GetDpi, rt_GetSize, rt_GetPixelSize, 
    rt_GetMaximumBitmapSize, rt_IsSupported, hw_CheckWindowState, hw_Resize, hw_GetHwnd };
static const ApiFn vt_dc[] = { o_QueryInterface, o_AddRef, o_Release, rt_GetFactory, rt_CreateBitmap, rt_CreateBitmapFromWicBitmap, rt_CreateSharedBitmap, rt_CreateBitmapBrush, rt_CreateSolidColorBrush, rt_CreateGradientStopCollection, 
    rt_CreateLinearGradientBrush, rt_CreateRadialGradientBrush, rt_CreateCompatibleRenderTarget, rt_CreateLayer, rt_CreateMesh, rt_DrawLine, rt_DrawRectangle, rt_FillRectangle, rt_DrawRoundedRectangle, 
    rt_FillRoundedRectangle, rt_DrawEllipse, rt_FillEllipse, rt_DrawGeometry, rt_FillGeometry, NULL, rt_FillOpacityMask, rt_DrawBitmap, rt_DrawText, rt_DrawTextLayout, rt_DrawGlyphRun, rt_SetTransform, rt_GetTransform, 
    rt_SetAntialiasMode, rt_GetAntialiasMode, rt_SetTextAntialiasMode, rt_GetTextAntialiasMode, rt_SetTextRenderingParams, rt_GetTextRenderingParams, rt_SetTags, rt_GetTags, rt_PushLayer, rt_PopLayer, rt_Flush, 
    rt_SaveDrawingState, rt_RestoreDrawingState, rt_PushAxisAlignedClip, rt_PopAxisAlignedClip, rt_Clear, rt_BeginDraw, rt_EndDraw, rt_GetPixelFormat, rt_SetDpi, rt_GetDpi, rt_GetSize, rt_GetPixelSize, 
    rt_GetMaximumBitmapSize, rt_IsSupported, dc_BindDC };
static const ApiFn vt_br[] = { o_QueryInterface, o_AddRef, o_Release, rt_GetFactory, rt_CreateBitmap, rt_CreateBitmapFromWicBitmap, rt_CreateSharedBitmap, rt_CreateBitmapBrush, rt_CreateSolidColorBrush, rt_CreateGradientStopCollection, 
    rt_CreateLinearGradientBrush, rt_CreateRadialGradientBrush, rt_CreateCompatibleRenderTarget, rt_CreateLayer, rt_CreateMesh, rt_DrawLine, rt_DrawRectangle, rt_FillRectangle, rt_DrawRoundedRectangle, 
    rt_FillRoundedRectangle, rt_DrawEllipse, rt_FillEllipse, rt_DrawGeometry, rt_FillGeometry, NULL, rt_FillOpacityMask, rt_DrawBitmap, rt_DrawText, rt_DrawTextLayout, rt_DrawGlyphRun, rt_SetTransform, rt_GetTransform, 
    rt_SetAntialiasMode, rt_GetAntialiasMode, rt_SetTextAntialiasMode, rt_GetTextAntialiasMode, rt_SetTextRenderingParams, rt_GetTextRenderingParams, rt_SetTags, rt_GetTags, rt_PushLayer, rt_PopLayer, rt_Flush, 
    rt_SaveDrawingState, rt_RestoreDrawingState, rt_PushAxisAlignedClip, rt_PopAxisAlignedClip, rt_Clear, rt_BeginDraw, rt_EndDraw, rt_GetPixelFormat, rt_SetDpi, rt_GetDpi, rt_GetSize, rt_GetPixelSize, 
    rt_GetMaximumBitmapSize, rt_IsSupported, br_GetBitmap };
static const ApiFn vt_rt[] = { o_QueryInterface, o_AddRef, o_Release, rt_GetFactory, rt_CreateBitmap, rt_CreateBitmapFromWicBitmap, rt_CreateSharedBitmap, rt_CreateBitmapBrush, rt_CreateSolidColorBrush, rt_CreateGradientStopCollection, 
    rt_CreateLinearGradientBrush, rt_CreateRadialGradientBrush, rt_CreateCompatibleRenderTarget, rt_CreateLayer, rt_CreateMesh, rt_DrawLine, rt_DrawRectangle, rt_FillRectangle, rt_DrawRoundedRectangle, 
    rt_FillRoundedRectangle, rt_DrawEllipse, rt_FillEllipse, rt_DrawGeometry, rt_FillGeometry, NULL, rt_FillOpacityMask, rt_DrawBitmap, rt_DrawText, rt_DrawTextLayout, rt_DrawGlyphRun, rt_SetTransform, rt_GetTransform, 
    rt_SetAntialiasMode, rt_GetAntialiasMode, rt_SetTextAntialiasMode, rt_GetTextAntialiasMode, rt_SetTextRenderingParams, rt_GetTextRenderingParams, rt_SetTags, rt_GetTags, rt_PushLayer, rt_PopLayer, rt_Flush, 
    rt_SaveDrawingState, rt_RestoreDrawingState, rt_PushAxisAlignedClip, rt_PopAxisAlignedClip, rt_Clear, rt_BeginDraw, rt_EndDraw, rt_GetPixelFormat, rt_SetDpi, rt_GetDpi, rt_GetSize, rt_GetPixelSize, 
    rt_GetMaximumBitmapSize, rt_IsSupported, rt_CreateBitmap2, rt_CreateBitmapFromWicBitmap2, NULL, NULL, NULL, rt_CreateBitmapFromDxgiSurface, rt_CreateEffect, rt_CreateGradientStopCollection2, NULL, 
    rt_CreateBitmapBrush2, NULL, rt_IsDxgiFormatSupported, rt_IsBufferPrecisionSupported, rt_GetImageLocalBounds, NULL, NULL, rt_GetDevice, rt_SetTarget, rt_GetTarget, rt_SetRenderingControls, rt_GetRenderingControls, 
    rt_SetPrimitiveBlend, rt_GetPrimitiveBlend, rt_SetUnitMode, rt_GetUnitMode, rt_DrawGlyphRun2, rt_DrawImage, NULL, rt_DrawBitmap2, rt_PushLayer2, NULL, NULL, NULL, NULL, rt_FillOpacityMask2 };
static void rt_fin(void *p) { Rt *t = p; while (t->lays) { Lay *l = &t->lay[--t->lays]; free(t->px); free(l->mask); ob_put(l->br); t->px = l->px; } if (t->kind == T_DC) dib_drop(t); ob_put(t->bm); ob_put(t->dev); com_release(t->wic); com_release(t->s.params); ob_put(t->f); }
static Rt *rt_new(Fac *f, int kind, u32 fmt, u32 alpha, float dx, float dy) {
    const u64 vt = kind == T_HWND ? VT(hw, "ID2D1HwndRenderTarget") : kind == T_DC ? VT(dc, "ID2D1DCRenderTarget") : kind == T_BMP ? VT(br, "ID2D1BitmapRenderTarget") : VT(rt, "ID2D1DeviceContext"); // đích WIC và DXGI cũng nhận hỏi DeviceContext, như Windows 8 trở lên
    Rt *t = ob_new(sizeof *t, vt, kind == T_HWND ? IID_Hwnd : kind == T_DC ? IID_Dc : kind == T_BMP ? IID_BmpRt : IID_Ctx, 3, rt_fin); if (!t) return NULL;
    t->f = ob_keep(f); t->kind = (u8)kind; t->fmt = fmt ? fmt : 87; t->alpha = alpha ? alpha : kind == T_HWND ? 3 : 1; t->dx = dx > 0 ? dx : f->dpi; t->dy = dy > 0 ? dy : f->dpi; memcpy(t->s.m, IDENT, 24); return t;
}
static Rt *rt_props(Fac *f, int kind, const u32 *v) { float d[2] = { 0, 0 }; if (v) memcpy(d, v + 3, 8); if (v && v[1] && !fmt_ok(v[1])) return NULL; return rt_new(f, kind, v ? v[1] : 0, v ? v[2] : 0, d[0], d[1]); }

// ==== hình ====
static void geo_fin(void *p) { Geo *g = p; free(g->p.s); ob_put(g->src); for (u32 i = 0; i < g->nsrc; i++) ob_put(g->list[i]); free(g->list); ob_put(g->f); }
static bool geo_mine(void *p) { return p && ((Ob *)p)->fin == geo_fin; }
FACTORY(geo, Geo)
static void bounds(const Edges *e, float *o) { o[0] = o[1] = 1e30f; o[2] = o[3] = -1e30f; for (int i = 0; i < e->n * 2; i++) { o[0] = fminf(o[0], e->e[i * 2]); o[1] = fminf(o[1], e->e[i * 2 + 1]); o[2] = fmaxf(o[2], e->e[i * 2]); o[3] = fmaxf(o[3], e->e[i * 2 + 1]); } }
static bool inside(const Edges *e, float x, float y, bool eo) { int w = 0; for (int i = 0; i < e->n; i++) { const float *q = e->e + i * 4; if ((q[1] > y) == (q[3] > y)) continue; if (x < q[0] + (y - q[1]) * (q[2] - q[0]) / (q[3] - q[1])) w += q[1] < q[3] ? 1 : -1; } return eo ? w & 1 : w != 0; }
static const float *mat_or(const void *m) { return m ? m : IDENT; }
M(geo, GetBounds) { Geo *g = P(Geo, 0); Edges e = { 0 }; if (!P(float, 2)) return E_INVALIDARG; path_edges(&g->p, mat_or(P(void, 1)), true, &e); bounds(&e, P(float, 2)); free(e.e); return 0; }
static void widen(Geo *g, float w, Style *st, const float *m, Edges *e) { path_stroke(&g->p, m, w, st, e); }
M(geo, GetWidenedBounds) { const float w = argf(c, 1); Edges e = { 0 }; if (!P(float, 5)) return E_INVALIDARG; widen(P(Geo, 0), w, P(Style, 2), mat_or(P(void, 3)), &e); bounds(&e, P(float, 5)); free(e.e); return 0; }
M(geo, FillContainsPoint) { float p[2]; pt_of(arg(c, 1), p); Geo *g = P(Geo, 0); Edges e = { 0 }; if (!P(u32, 4)) return E_INVALIDARG; path_edges(&g->p, mat_or(P(void, 2)), false, &e); *P(u32, 4) = inside(&e, p[0], p[1], !g->mode); free(e.e); return 0; }
M(geo, StrokeContainsPoint) { float p[2]; pt_of(arg(c, 1), p); const float w = argf(c, 2); Edges e = { 0 }; if (!P(u32, 6)) return E_INVALIDARG; widen(P(Geo, 0), w, P(Style, 3), mat_or(P(void, 4)), &e); *P(u32, 6) = inside(&e, p[0], p[1], false); free(e.e); return 0; }
static u8 *geo_cover(const Geo *g, const float *m, const i32 *bx) { Edges e = { 0 }; i32 b[4]; path_edges(&g->p, m, false, &e); u8 *c = cov_fill(e.e, e.n, !g->mode, bx, b), *o = calloc((size_t)(bx[2] - bx[0]) * (size_t)(bx[3] - bx[1]) + 1, 1); if (c && o) for (i32 y = b[1]; y < b[3]; y++) memcpy(o + (size_t)(y - bx[1]) * (size_t)(bx[2] - bx[0]) + (size_t)(b[0] - bx[0]), c + (size_t)(y - b[1]) * (size_t)(b[2] - b[0]), (size_t)(b[2] - b[0])); free(c); free(e.e); return o; }
M(geo, CompareWithGeometry) { // so bằng lưới 256x256 phủ cả hai hình: rời 1, nằm trong 2, chứa 3, đè 4
    Geo *a = P(Geo, 0), *b = P(Geo, 1); if (!geo_mine(b) || !P(u32, 4)) return E_INVALIDARG; Edges e = { 0 }; float r[4]; path_edges(&a->p, IDENT, false, &e); path_edges(&b->p, mat_or(P(void, 2)), false, &e); bounds(&e, r); free(e.e); const float k = 256 / fmaxf(fmaxf(r[2] - r[0], r[3] - r[1]), 1e-6f); const Mat m = { k, 0, 0, k, -r[0] * k, -r[1] * k }; Mat mb; mul(mat_or(P(void, 2)), m, mb); const i32 bx[4] = { 0, 0, 257, 257 };
    u8 *x = geo_cover(a, m, bx), *y = geo_cover(b, mb, bx); bool both = false, xo = false, yo = false; for (int i = 0; x && y && i < 257 * 257; i++) { const bool p = x[i] > 200, q = y[i] > 200; both |= p && q; xo |= p && y[i] < 55; yo |= q && x[i] < 55; } free(x); free(y); *P(u32, 4) = !both ? 1 : !xo ? 2 : !yo ? 3 : 4; return 0;
}
static void sink_begin(void *s, float x, float y, bool hollow) { float p[2] = { x, y }; u64 a[2]; memcpy(a, p, 8); a[1] = hollow; com_call(s, 5, 2, a); }
static u32 to_sink(const Path *p, const float *m, u32 mode, bool lines, void *s) {
    u64 a[2] = { mode }; com_call(s, 3, 1, a); float at[2] = { 0, 0 };
    for (int i = 0; i < p->n; i++) { const Seg *g = &p->s[i]; float q[8]; if (g->op == 0) { map(m, g->p[0], g->p[1], at); sink_begin(s, at[0], at[1], g->p[2] != 0); } else if (g->op == 4) { a[0] = g->p[0] != 0; com_call(s, 8, 1, a); } else if (g->op == 1) { map(m, g->p[0], g->p[1], at); a[0] = (u64)at; a[1] = 1; com_call(s, 6, 2, a); } else { memcpy(q, at, 8); for (int k = 0; k < 3; k++) map(m, g->p[k * 2], g->p[k * 2 + 1], q + 2 + k * 2); if (!lines) { a[0] = (u64)(q + 2); a[1] = 1; com_call(s, 7, 2, a); } else { const int n = curve_steps(q); for (int k = 1; k <= n; k++) { float z[2]; curve_at(q, (float)k / (float)n, z); a[0] = (u64)z; a[1] = 1; com_call(s, 6, 2, a); } } memcpy(at, q + 6, 8); } }
    return 0;
}
M(geo, Simplify) { Geo *g = P(Geo, 0); return P(void, 4) ? to_sink(&g->p, mat_or(P(void, 2)), g->mode, U32(1) == 1, P(void, 4)) : E_INVALIDARG; } // (kiểu, ma trận, sai số, sink)
M(geo, Outline) { Geo *g = P(Geo, 0); return P(void, 3) ? to_sink(&g->p, mat_or(P(void, 1)), g->mode, false, P(void, 3)) : E_INVALIDARG; }
M(geo, Widen) { const float w = argf(c, 1); Edges e = { 0 }; void *s = P(void, 5); if (!s) return E_INVALIDARG; widen(P(Geo, 0), w, P(Style, 2), mat_or(P(void, 3)), &e); u64 a[2] = { 1 }; com_call(s, 3, 1, a); for (int i = 0; i < e.n;) { const int from = i; sink_begin(s, e.e[i * 4], e.e[i * 4 + 1], false); do { a[0] = (u64)(e.e + i * 4 + 2); a[1] = 1; com_call(s, 6, 2, a); i++; } while (i < e.n && e.e[i * 4] == e.e[i * 4 - 2] && e.e[i * 4 + 1] == e.e[i * 4 - 1] && !(e.e[i * 4 - 2] == e.e[from * 4] && e.e[i * 4 - 1] == e.e[from * 4 + 1])); a[0] = 1; com_call(s, 8, 1, a); } free(e.e); return 0; }
M(geo, ComputeArea) { Geo *g = P(Geo, 0); Edges e = { 0 }; float b[4]; if (!P(float, 3)) return E_INVALIDARG; Mat m; memcpy(m, mat_or(P(void, 1)), 24); for (int i = 0; i < 6; i++) m[i] *= 16; path_edges(&g->p, m, false, &e); double s = 0; bounds(&e, b); for (int i = 0; i < e.n; i++) s += (double)(e.e[i * 4] - b[0]) * (e.e[i * 4 + 3] - b[1]) - (double)(e.e[i * 4 + 2] - b[0]) * (e.e[i * 4 + 1] - b[1]); *P(float, 3) = (float)fabs(s / 512); free(e.e); return 0; }
static float run_length(const Path *p, const float *m, float want, float *pt, float *tan) { // đi dọc theo đường, không tính đoạn khép của hình hở
    float at[2] = { 0, 0 }, first[2] = { 0, 0 }, sum = 0; bool done = false;
    for (int i = 0; i < p->n; i++) { const Seg *g = &p->s[i]; Edges e = { 0 }; float q[8]; if (g->op == 0) { map(m, g->p[0], g->p[1], at); memcpy(first, at, 8); continue; } if (g->op == 4) { if (g->p[0] == 0) continue; edges_add(&e, at[0], at[1], first[0], first[1]); } else if (g->op == 1) { map(m, g->p[0], g->p[1], q); edges_add(&e, at[0], at[1], q[0], q[1]); memcpy(at, q, 8); } else { memcpy(q, at, 8); for (int k = 0; k < 3; k++) map(m, g->p[k * 2], g->p[k * 2 + 1], q + 2 + k * 2); edges_curve(&e, q); memcpy(at, q + 6, 8); }
        for (int k = 0; k < e.n; k++) { const float *v = e.e + k * 4, l = hypotf(v[2] - v[0], v[3] - v[1]); if (l > 0 && !done && pt) { const float t = fminf(fmaxf(want - sum, 0), l) / l; pt[0] = v[0] + (v[2] - v[0]) * t; pt[1] = v[1] + (v[3] - v[1]) * t; tan[0] = (v[2] - v[0]) / l; tan[1] = (v[3] - v[1]) / l; done = want <= sum + l; } sum += l; } free(e.e); }
    return sum;
}
M(geo, ComputeLength) { if (!P(float, 3)) return E_INVALIDARG; Mat m; memcpy(m, mat_or(P(void, 1)), 24); for (int i = 0; i < 6; i++) m[i] *= 16; *P(float, 3) = run_length(&P(Geo, 0)->p, m, 0, NULL, NULL) / 16; return 0; }
M(geo, ComputePointAtLength) { float p[2] = { 0, 0 }, t[2] = { 1, 0 }; const float w = argf(c, 1); run_length(&P(Geo, 0)->p, mat_or(P(void, 2)), w, p, t); if (P(void, 4)) memcpy(P(void, 4), p, 8); if (P(void, 5)) memcpy(P(void, 5), t, 8); return 0; }
M(geo, GetRect) { memcpy(P(void, 1), P(Geo, 0)->prm, 16); return 0; }
M(geo, GetRoundedRect) { memcpy(P(void, 1), P(Geo, 0)->prm, 24); return 0; }
M(geo, GetEllipse) { memcpy(P(void, 1), P(Geo, 0)->prm, 16); return 0; }
M(geo, GetFillMode) { return P(Geo, 0)->mode; }
M(geo, GetSourceGeometryCount) { return P(Geo, 0)->nsrc; }
M(geo, GetSourceGeometries) { const Geo *g = P(Geo, 0); for (u32 i = 0; i < U32(2) && i < g->nsrc; i++) P(void *, 1)[i] = ob_keep(g->list[i]); return 0; }
M(geo, GetSourceGeometry) { if (P(void *, 1)) *P(void *, 1) = ob_keep(P(Geo, 0)->src); return 0; }
M(geo, GetTransform) { if (P(void, 1)) memcpy(P(void, 1), P(Geo, 0)->prm, 24); return 0; }
M(path, GetSegmentCount) { if (!P(u32, 1)) return E_INVALIDARG; *P(u32, 1) = P(Geo, 0)->segs; return P(Geo, 0)->closed ? 0 : WRONG_STATE; }
M(path, GetFigureCount) { if (!P(u32, 1)) return E_INVALIDARG; *P(u32, 1) = P(Geo, 0)->figs; return P(Geo, 0)->closed ? 0 : WRONG_STATE; }
M(path, Stream) { Geo *g = P(Geo, 0); if (!g->closed) return WRONG_STATE; return P(void, 1) ? to_sink(&g->p, IDENT, g->mode, false, P(void, 1)) : E_INVALIDARG; }
static void sink_fin(void *p) { ob_put(((SinkO *)p)->g); }
#define K SinkO *k = P(SinkO, 0); Geo *g = k->g
#define INFIG if (!k->in) { k->err = WRONG_STATE; return 0; } g->segs++
M(sink, SetFillMode) { K; if (g->p.n) k->err = WRONG_STATE; else g->mode = U32(1); return 0; }
M(sink, SetSegmentFlags) { return 0; }
M(sink, BeginFigure) { K; if (k->in) { k->err = WRONG_STATE; return 0; } pt_of(arg(c, 1), k->at); Seg *s = path_add(&g->p, 0); if (s) s->p[0] = k->at[0], s->p[1] = k->at[1], s->p[2] = U32(2) == 1; k->in = true; g->figs++; return 0; }
static void sk_line(SinkO *k, const float *p) { path_pt(&k->g->p, 1, p[0], p[1]); memcpy(k->at, p, 8); }
static void sk_curve(SinkO *k, const float *p) { path_cb(&k->g->p, p); memcpy(k->at, p + 4, 8); }
static void sk_quad(SinkO *k, const float *p) { const float *a = k->at; sk_curve(k, (float[]){ a[0] + (p[0] - a[0]) * 2 / 3, a[1] + (p[1] - a[1]) * 2 / 3, p[2] + (p[0] - p[2]) * 2 / 3, p[3] + (p[1] - p[3]) * 2 / 3, p[2], p[3] }); }
M(sink, AddLines) { K; INFIG; for (u32 i = 0; i < U32(2); i++) sk_line(k, P(float, 1) + i * 2ull); return 0; }
M(sink, AddBeziers) { K; INFIG; for (u32 i = 0; i < U32(2); i++) sk_curve(k, P(float, 1) + i * 6ull); return 0; }
M(sink, EndFigure) { K; if (!k->in) { k->err = WRONG_STATE; return 0; } path_end(&g->p, U32(1) == 1); k->in = false; return 0; }
M(sink, Close) { K; if (k->in) return WRONG_STATE; if (g->closed) return WRONG_STATE; g->closed = true; return k->err; }
M(sink, AddLine) { K; INFIG; float p[2]; pt_of(arg(c, 1), p); sk_line(k, p); return 0; }
M(sink, AddBezier) { K; INFIG; if (P(float, 1)) sk_curve(k, P(float, 1)); return 0; }
M(sink, AddQuadraticBezier) { K; INFIG; if (P(float, 1)) sk_quad(k, P(float, 1)); return 0; }
M(sink, AddQuadraticBeziers) { K; INFIG; for (u32 i = 0; i < U32(2); i++) sk_quad(k, P(float, 1) + i * 4ull); return 0; }
M(sink, AddArc) { K; INFIG; const float *v = P(float, 1); if (v) { path_arc(&g->p, k->at, v, P(u32, 1)[5], P(u32, 1)[6]); memcpy(k->at, v, 8); } return 0; }
static const ApiFn vt_sink[] = { o_QueryInterface, o_AddRef, o_Release, sink_SetFillMode, sink_SetSegmentFlags, sink_BeginFigure, sink_AddLines, sink_AddBeziers, sink_EndFigure, sink_Close, sink_AddLine, sink_AddBezier, sink_AddQuadraticBezier, 
    sink_AddQuadraticBeziers, sink_AddArc };
M(path, Open) { OUT(1); Geo *g = P(Geo, 0); if (g->open) return WRONG_STATE; SinkO *k = ob_new(sizeof *k, VT(sink, "ID2D1GeometrySink"), IID_Sink, 2, sink_fin); if (!k) return E_OUTOFMEMORY; g->open = true; k->g = ob_keep(g); *out = k; return 0; }
static const ApiFn vt_path[] = { o_QueryInterface, o_AddRef, o_Release, geo_GetFactory, geo_GetBounds, geo_GetWidenedBounds, geo_StrokeContainsPoint, geo_FillContainsPoint, geo_CompareWithGeometry, geo_Simplify, NULL, NULL, geo_Outline, geo_ComputeArea, 
    geo_ComputeLength, geo_ComputePointAtLength, geo_Widen, path_Open, path_Stream, path_GetSegmentCount, path_GetFigureCount, NULL };
static const ApiFn vt_group[] = { o_QueryInterface, o_AddRef, o_Release, geo_GetFactory, geo_GetBounds, geo_GetWidenedBounds, geo_StrokeContainsPoint, geo_FillContainsPoint, geo_CompareWithGeometry, geo_Simplify, NULL, NULL, geo_Outline, geo_ComputeArea, geo_ComputeLength, geo_ComputePointAtLength, geo_Widen, geo_GetFillMode, geo_GetSourceGeometryCount, geo_GetSourceGeometries };
#define BASIC(n, last, ...) static const ApiFn vt_##n[] = { o_QueryInterface, o_AddRef, o_Release, geo_GetFactory, geo_GetBounds, geo_GetWidenedBounds, geo_StrokeContainsPoint, geo_FillContainsPoint, geo_CompareWithGeometry, geo_Simplify, NULL, NULL, geo_Outline, geo_ComputeArea, geo_ComputeLength, geo_ComputePointAtLength, geo_Widen, last };
BASIC(rect, geo_GetRect) BASIC(rrect, geo_GetRoundedRect) BASIC(ell, geo_GetEllipse)
static const ApiFn vt_tra[] = { o_QueryInterface, o_AddRef, o_Release, geo_GetFactory, geo_GetBounds, geo_GetWidenedBounds, geo_StrokeContainsPoint, geo_FillContainsPoint, geo_CompareWithGeometry, geo_Simplify, NULL, NULL, geo_Outline, geo_ComputeArea, geo_ComputeLength, geo_ComputePointAtLength, geo_Widen, geo_GetSourceGeometry, geo_GetTransform };
static Geo *geo_new(Fac *f, u64 vt, const Guid *ids, int n, const float *prm, int k) { Geo *g = ob_new(sizeof *g, vt, ids, n, geo_fin); if (g) { g->f = ob_keep(f); g->closed = true; if (prm) memcpy(g->prm, prm, (size_t)k * 4); } return g; }

// ==== kiểu nét, khối trạng thái ====
static void style_fin(void *p) { free(((Style *)p)->dash); ob_put(((Style *)p)->f); }
FACTORY(sty, Style)
#define SG(name, i) M(sty, name) { return P(Style, 0)->p[i]; }
SG(GetStartCap, 0) SG(GetEndCap, 1) SG(GetDashCap, 2) SG(GetLineJoin, 3) SG(GetDashStyle, 5)
M(sty, GetMiterLimit) { float f; memcpy(&f, &P(Style, 0)->p[4], 4); return retf(c, f); }
M(sty, GetDashOffset) { float f; memcpy(&f, &P(Style, 0)->p[6], 4); return retf(c, f); }
M(sty, GetDashesCount) { return P(Style, 0)->dash_n; }
M(sty, GetDashes) { const Style *s = P(Style, 0); for (u32 i = 0; i < U32(2); i++) P(float, 1)[i] = i < s->dash_n ? s->dash[i] : 0; return 0; }
M(sty, GetStrokeTransformType) { return P(Style, 0)->kind; }
static const ApiFn vt_sty[] = { o_QueryInterface, o_AddRef, o_Release, sty_GetFactory, sty_GetStartCap, sty_GetEndCap, sty_GetDashCap, sty_GetMiterLimit, sty_GetLineJoin, sty_GetDashOffset, sty_GetDashStyle, sty_GetDashesCount, sty_GetDashes, sty_GetStrokeTransformType };
static u32 style_make(Fac *f, const u32 *v, const float *d, u32 n, bool one, void **out) {
    static const struct { u8 n; float d[6]; } std[5] = { { 0, { 0 } }, { 2, { 2, 2 } }, { 2, { 0, 2 } }, { 4, { 2, 2, 0, 2 } }, { 6, { 2, 2, 0, 2, 0, 2 } } }; if (!v || v[5] > 5 || (v[5] == 5) != (n > 0) || (n && !d)) return E_INVALIDARG;
    Style *s = ob_new(sizeof *s, VT(sty, "ID2D1StrokeStyle"), IID_Style, 3, style_fin); if (!s) return E_OUTOFMEMORY; s->f = ob_keep(f); memcpy(s->p, v, 28); if (one) s->kind = v[7]; if (v[5] < 5) n = std[v[5]].n, d = std[v[5]].d; if (n && (s->dash = malloc(n * 4ull))) memcpy(s->dash, d, n * 4ull), s->dash_n = n; *out = s; return 0;
}
static void state_fin(void *p) { com_release(((StateO *)p)->s.params); ob_put(((StateO *)p)->f); }
FACTORY(sta, StateO)
static void desc_out(const State *s, u32 *o, bool one) { o[0] = s->aa; o[1] = s->taa; memcpy(o + 2, s->tag, 16); memcpy(o + 6, s->m, 24); if (one) o[12] = s->blend, o[13] = s->unit; } // D2D1_DRAWING_STATE_DESCRIPTION
static void desc_in(State *s, const u32 *o, bool one) { s->aa = o[0]; s->taa = o[1]; memcpy(s->tag, o + 2, 16); memcpy(s->m, o + 6, 24); if (one) s->blend = o[12], s->unit = o[13]; }
M(sta, GetDescription) { if (P(u32, 1)) desc_out(&P(StateO, 0)->s, P(u32, 1), false); return 0; }
M(sta, SetDescription) { if (P(u32, 1)) desc_in(&P(StateO, 0)->s, P(u32, 1), false); return 0; }
M(sta, GetDescription2) { if (P(u32, 1)) desc_out(&P(StateO, 0)->s, P(u32, 1), true); return 0; }
M(sta, SetDescription2) { if (P(u32, 1)) desc_in(&P(StateO, 0)->s, P(u32, 1), true); return 0; }
M(sta, SetTextRenderingParams) { state_params(&P(StateO, 0)->s, P(void, 1)); return 0; }
M(sta, GetTextRenderingParams) { if (P(void *, 1)) *P(void *, 1) = com_addref(P(StateO, 0)->s.params); return 0; }
static const ApiFn vt_sta[] = { o_QueryInterface, o_AddRef, o_Release, sta_GetFactory, sta_GetDescription, sta_SetDescription, sta_SetTextRenderingParams, sta_GetTextRenderingParams, sta_GetDescription2, sta_SetDescription2 };
static u32 state_make(Fac *f, const u32 *d, void *params, bool one, void **out) { StateO *s = ob_new(sizeof *s, VT(sta, "ID2D1DrawingStateBlock"), IID_State, 3, state_fin); if (!s) return E_OUTOFMEMORY; s->f = ob_keep(f); memcpy(s->s.m, IDENT, 24); if (d) desc_in(&s->s, d, one); s->s.params = com_addref(params); *out = s; return 0; }

// ==== thiết bị ====
static void dev_fin(void *p) { com_release(((DevO *)p)->dxgi); ob_put(((DevO *)p)->f); }
FACTORY(dev, DevO)
M(dev, CreateDeviceContext) { OUT(2); DevO *d = P(DevO, 0); Rt *t = rt_new(d->f, T_CTX, 0, 0, 96, 96); if (t) t->dev = ob_keep(d); GIVE(t); }
M(dev, SetMaximumTextureMemory) { return 0; }
M(dev, GetMaximumTextureMemory) { return 256u << 20; }
M(dev, ClearResources) { return 0; }
static const ApiFn vt_dev[] = { o_QueryInterface, o_AddRef, o_Release, dev_GetFactory, dev_CreateDeviceContext, NULL, dev_SetMaximumTextureMemory, dev_GetMaximumTextureMemory, dev_ClearResources };
static DevO *dev_new(Fac *f, void *dxgi) { DevO *d = ob_new(sizeof *d, VT(dev, "ID2D1Device"), IID_Dev, 2, dev_fin); if (d) d->f = ob_keep(f), d->dxgi = com_addref(dxgi); return d; }

// ==== xưởng ====
#define FA Fac *f = P(Fac, 0)
M(fac, ReloadSystemMetrics) { return 0; }
M(fac, GetDesktopDpi) { FA; if (P(float, 1)) *P(float, 1) = f->dpi; if (P(float, 2)) *P(float, 2) = f->dpi; return 0; }
M(fac, CreateRectangleGeometry) { OUT(2); FA; const float *v = P(float, 1); if (!v) return E_INVALIDARG; Geo *g = geo_new(f, VT(rect, "ID2D1RectangleGeometry"), IID_RectG, 3, v, 4); if (g) path_rect(&g->p, v); GIVE(g); }
M(fac, CreateRoundedRectangleGeometry) { OUT(2); FA; const float *v = P(float, 1); if (!v) return E_INVALIDARG; Geo *g = geo_new(f, VT(rrect, "ID2D1RoundedRectangleGeometry"), IID_RRect, 3, v, 6); if (g) path_rrect(&g->p, v, v[4], v[5]); GIVE(g); }
M(fac, CreateEllipseGeometry) { OUT(2); FA; const float *v = P(float, 1); if (!v) return E_INVALIDARG; Geo *g = geo_new(f, VT(ell, "ID2D1EllipseGeometry"), IID_Ell, 3, v, 4); if (g) path_ellipse(&g->p, v); GIVE(g); }
static void path_append(Path *o, const Path *s, const float *m) { for (int i = 0; i < s->n; i++) { Seg *d = path_add(o, s->s[i].op); if (!d) return; memcpy(d->p, s->s[i].p, 24); const int n = d->op == 3 ? 3 : d->op == 4 ? 0 : 1; for (int k = 0; k < n; k++) { float q[2]; map(m, d->p[k * 2], d->p[k * 2 + 1], q); d->p[k * 2] = q[0]; d->p[k * 2 + 1] = q[1]; } } }
M(fac, CreateGeometryGroup) { OUT(4); FA; const u32 n = U32(3); void **l = P(void *, 2); if (n && !l) return E_INVALIDARG; for (u32 i = 0; i < n; i++) if (!geo_mine(l[i])) return E_INVALIDARG; Geo *g = geo_new(f, VT(group, "ID2D1GeometryGroup"), IID_Grp, 3, NULL, 0); if (!g || !(g->list = calloc(n + 1ull, 8))) { ob_put(g); return E_OUTOFMEMORY; } g->mode = U32(1); g->nsrc = n; for (u32 i = 0; i < n; i++) g->list[i] = ob_keep(l[i]), path_append(&g->p, &((Geo *)l[i])->p, IDENT); *out = g; return 0; }
M(fac, CreateTransformedGeometry) { OUT(3); FA; Geo *s = P(Geo, 1); if (!geo_mine(s) || !P(void, 2)) return E_INVALIDARG; Geo *g = geo_new(f, VT(tra, "ID2D1TransformedGeometry"), IID_Tra, 3, P(float, 2), 6); if (g) g->src = ob_keep(s), g->mode = s->mode, path_append(&g->p, &s->p, P(float, 2)); GIVE(g); }
static u64 path_make(Cpu *c) { OUT(1); FA; Geo *g = geo_new(f, VT(path, "ID2D1PathGeometry"), IID_Path, 4, NULL, 0); if (g) g->closed = false; GIVE(g); }
M(fac, CreatePathGeometry) { return path_make(c); }
M(fac, CreatePathGeometry2) { return path_make(c); }
M(fac, CreateStrokeStyle) { OUT(4); return style_make(P(Fac, 0), P(u32, 1), P(float, 2), U32(3), false, out); }
M(fac, CreateStrokeStyle2) { OUT(4); return style_make(P(Fac, 0), P(u32, 1), P(float, 2), U32(3), true, out); }
M(fac, CreateDrawingStateBlock) { OUT(3); return state_make(P(Fac, 0), P(u32, 1), P(void, 2), false, out); }
M(fac, CreateDrawingStateBlock2) { OUT(3); return state_make(P(Fac, 0), P(u32, 1), P(void, 2), true, out); }
M(fac, CreateWicBitmapRenderTarget) { // (ảnh, thuộc tính, ra)
    OUT(3); FA; void *w = P(void, 1); u32 z[2] = { 0, 0 }; Guid g; static const Guid ok[2] = { { 0x6fddc324, 0x4e03, 0x4bfe, { 0xb1, 0x85, 0x3d, 0x77, 0x76, 0x8d, 0xc9, 0x10 } }, { 0x6fddc324, 0x4e03, 0x4bfe, { 0xb1, 0x85, 0x3d, 0x77, 0x76, 0x8d, 0xc9, 0x0e } } }; if (!w) return E_INVALIDARG; u64 a[2] = { (u64)&z[0], (u64)&z[1] }; u32 r = com_call(w, 3, 2, a); if (r >> 31) return r; a[0] = (u64)&g; com_call(w, 4, 1, a); if (!guid_eq(&g, &ok[0]) && !guid_eq(&g, &ok[1])) return BAD_FORMAT;
    Rt *t = rt_props(f, T_WIC, P(u32, 2)); if (!t) return BAD_FORMAT; if (guid_eq(&g, &ok[1])) t->alpha = 3; t->wic = com_addref(w); if (!(t->bm = bmp_new(f, z[0], z[1], 87, t->alpha, t->dx, t->dy))) { ob_put(t); return E_OUTOFMEMORY; } *out = t; return 0;
}
M(fac, CreateHwndRenderTarget) {
    OUT(3); FA; const u32 *h = P(u32, 2); u64 wnd; int w = 0, k = 0; if (!h) return E_INVALIDARG; memcpy(&wnd, h, 8); if (!gui_client_size(wnd, &w, &k)) return 0x80070578u; if (h[2] && h[3]) w = (int)h[2], k = (int)h[3]; if ((u32)w > MAXDIM || (u32)k > MAXDIM) return E_INVALIDARG;
    Rt *t = rt_props(f, T_HWND, P(u32, 1)); if (!t) return BAD_FORMAT; t->hwnd = wnd; if (!(t->bm = bmp_new(f, (u32)(w > 0 ? w : 1), (u32)(k > 0 ? k : 1), t->fmt, t->alpha, t->dx, t->dy))) { ob_put(t); return E_OUTOFMEMORY; } *out = t; return 0;
}
M(fac, CreateDxgiSurfaceRenderTarget) { OUT(3); FA; const u32 *v = P(u32, 2); u32 q[5] = { 0, v ? v[2] : 0, 0, 0, 0 }; if (v) memcpy(q + 2, v + 3, 8); void *b = NULL; const u32 r = surf_bitmap(f, P(void, 1), q, &b); if (r) return r; Rt *t = rt_props(f, T_DXGI, v); if (!t) { ob_put(b); return E_OUTOFMEMORY; } t->bm = b; t->alpha = t->bm->alpha; t->fmt = t->bm->fmt; *out = t; return 0; }
M(fac, CreateDCRenderTarget) { OUT(2); FA; Rt *t = rt_props(f, T_DC, P(u32, 1)); if (!t) return BAD_FORMAT; *out = t; return 0; }
M(fac, CreateDevice) { OUT(2); if (!P(void, 1)) return E_INVALIDARG; GIVE(dev_new(P(Fac, 0), P(void, 1))); }
M(fac, GetRegisteredEffects) { if (P(u32, 3)) *P(u32, 3) = 0; if (P(u32, 4)) *P(u32, 4) = 0; return 0; }
static const ApiFn vt_fac[] = { o_QueryInterface, o_AddRef, o_Release, fac_ReloadSystemMetrics, fac_GetDesktopDpi, fac_CreateRectangleGeometry, fac_CreateRoundedRectangleGeometry, fac_CreateEllipseGeometry, fac_CreateGeometryGroup, 
    fac_CreateTransformedGeometry, fac_CreatePathGeometry, fac_CreateStrokeStyle, fac_CreateDrawingStateBlock, fac_CreateWicBitmapRenderTarget, fac_CreateHwndRenderTarget, fac_CreateDxgiSurfaceRenderTarget, 
    fac_CreateDCRenderTarget, fac_CreateDevice, fac_CreateStrokeStyle2, fac_CreatePathGeometry2, fac_CreateDrawingStateBlock2, NULL, NULL, NULL, NULL, fac_GetRegisteredEffects, NULL };
static u32 fac_make(const Guid *iid, void **out) { Fac *f = ob_new(sizeof *f, VT(fac, "ID2D1Factory"), IID_Fac, 2, NULL); if (!f) return E_OUTOFMEMORY; f->dpi = 96; const u32 r = ob_qi(&f->o, iid, out); ob_put(f); return r; }
M(dll, D2D1CreateFactory) { return P(void *, 3) ? fac_make(P(Guid, 1), P(void *, 3)) : E_INVALIDARG; } // (kiểu luồng, iid, tuỳ chọn, ra)
M(dll, D2D1CreateDevice) { OUT(2); void *f = NULL; if (!P(void, 0)) return E_INVALIDARG; const u32 r = fac_make(&IID_Fac[1], &f); if (r) return r; *out = dev_new(f, P(void, 0)); ob_put(f); return *out ? 0 : E_OUTOFMEMORY; }
M(dll, D2D1CreateDeviceContext) { OUT(2); void *f = NULL, *b = NULL; u32 r = fac_make(&IID_Fac[1], &f); if (r) return r; r = surf_bitmap(f, P(void, 0), NULL, &b); if (!r) { Rt *t = rt_new(f, T_CTX, 0, 0, 96, 96); if (t) { t->dev = dev_new(f, NULL); t->bm = b; t->alpha = t->bm->alpha; } else ob_put(b); *out = t; } ob_put(f); return r; }
M(dll, D2D1MakeRotateMatrix) { const float a = argf(c, 0) * (float)M_PI / 180, cs = cosf(a), s = sinf(a); float p[2]; pt_of(arg(c, 1), p); const Mat m = { cs, s, -s, cs, p[0] - p[0] * cs + p[1] * s, p[1] - p[0] * s - p[1] * cs }; memcpy(P(void, 2), m, 24); return 0; }
M(dll, D2D1MakeSkewMatrix) { const float x = tanf(argf(c, 0) * (float)M_PI / 180), y = tanf(argf(c, 1) * (float)M_PI / 180); float p[2]; pt_of(arg(c, 2), p); const Mat m = { 1, y, x, 1, -p[1] * x, -p[0] * y }; memcpy(P(void, 3), m, 24); return 0; }
M(dll, D2D1IsMatrixInvertible) { Mat o; return P(float, 0) && inv(P(float, 0), o); }
M(dll, D2D1InvertMatrix) { return P(float, 0) && inv(P(float, 0), P(float, 0)); }
M(dll, D2D1SinCos) { const float a = argf(c, 0); *P(float, 1) = sinf(a); *P(float, 2) = cosf(a); return 0; }
M(dll, D2D1Tan) { return retf(c, tanf(argf(c, 0))); }
M(dll, D2D1Vec3Length) { const float x = argf(c, 0), y = argf(c, 1), z = argf(c, 2); return retf(c, sqrtf(x * x + y * y + z * z)); }
M(dll, D2D1ComputeMaximumScaleFactor) { return retf(c, P(float, 0) ? scale_of(P(float, 0)) : 1); }
#define X(n) { "d2d1", #n, dll_##n, NULL }
const Api api_d2d[] = { X(D2D1CreateFactory), X(D2D1CreateDevice), X(D2D1CreateDeviceContext), X(D2D1MakeRotateMatrix), X(D2D1MakeSkewMatrix), X(D2D1IsMatrixInvertible), X(D2D1InvertMatrix), X(D2D1SinCos), X(D2D1Tan), X(D2D1Vec3Length), X(D2D1ComputeMaximumScaleFactor), { NULL, NULL, NULL, NULL } };
