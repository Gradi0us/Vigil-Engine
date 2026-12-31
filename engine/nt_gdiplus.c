// gdiplus.dll: API phẳng Gdip*. Mọi hình đều quy về đa giác, quét thành độ phủ, rồi pha màu cọ vào ảnh hoặc vào DC của nt_gdi.c.
#define _GNU_SOURCE
#define GUI_INTERNAL
#include "nt_ext.h"
#include "nt_anh.h"
#include "screen.h"
#include <fcntl.h>
#include <math.h>
#include <sys/stat.h>
#include <unistd.h>

#pragma GCC diagnostic ignored "-Wmisleading-indentation" // nhiều câu ngắn cùng một dòng

// ---- nt_gdi.c ----
typedef struct { float x[3], y[3]; u8 op; } GSeg; // 0 dời, 1 thẳng, 2 cong bậc hai, 3 cong bậc ba; điểm cuối ở [0]
extern bool gfont_find(const u16 *name, int weight, bool italic, bool loose, const void **face, int *upem, int *asc, int *desc, int *line, bool *bold, bool *slant);
extern int gfont_glyph(const void *face, u32 ch, bool gid, GSeg **out, double *advance, u32 *index);
extern int gfont_families(u16 (*out)[32], int max);
extern int gfont_add(const char *host, const void *mem, size_t n, u16 (*names)[32], int max);
extern bool gfont_of(u64 hfont, u64 hdc, void *logfontw);
extern bool gdi_dc_box(u64 hdc, Rect *r);
extern bool gdi_paint_rows(u64 hdc, Rect box, void (*row)(void *who, int x, int y, int n, u32 *px), void *who);
extern void gdi_poly_rgn(const double *xy, const int *count, int rings, bool winding, Rgn *out);

enum { Ok, GenericError, BadParam, NoMemory, Busy, SmallBuffer, NotImpl, Win32Error, WrongState, Aborted, NoFile, Overflow, Denied, UnknownFormat, NoFamily, NoStyle, NotTrueType, BadVersion, NotStarted, NoProperty };
#define G(n) static u64 g_##n(__attribute__((unused)) Cpu *c)
#define R(i) ((double)argf(c, i))
// Cặp hàm số thực và số nguyên (đuôi I): V(i) đọc đúng kiểu
#define GI(n) static u64 x_##n(Cpu *c, bool ints); G(n) { return x_##n(c, false); } G(n##I) { return x_##n(c, true); } static u64 x_##n(__attribute__((unused)) Cpu *c, __attribute__((unused)) bool ints)
#define V(i) (ints ? (double)I32(i) : (double)argf(c, i))
#define NEED(...) do { const u64 need_[] = { __VA_ARGS__ }; for (size_t i_ = 0; i_ < sizeof need_ / 8; i_++) if (!need_[i_]) return BadParam; } while (0)
#define OUT(T, i, v) do { if (!arg(c, i)) return BadParam; *P(T, i) = (T)(v); return Ok; } while (0)

typedef struct { float x, y; } PF;
typedef struct { float x, y, w, h; } RF;
typedef struct { double x, y; } V2;
typedef struct { float m[6]; } Mat;              // x' = x*m0 + y*m2 + m4, y' = x*m1 + y*m3 + m5
static const Mat ident = { { 1, 0, 0, 1, 0, 0 } };
static Mat mul(Mat a, Mat b) { Mat o; for (int i = 0; i < 3; i++) for (int k = 0; k < 2; k++) o.m[i * 2 + k] = a.m[i * 2] * b.m[k] + a.m[i * 2 + 1] * b.m[2 + k] + (i == 2 ? b.m[4 + k] : 0); return o; } // a trước, b sau
static void combine(Mat *m, Mat by, u32 append) { *m = append ? mul(*m, by) : mul(by, *m); }
static bool invert(Mat a, Mat *o) { const double d = (double)a.m[0] * a.m[3] - (double)a.m[1] * a.m[2]; if (!isfinite(d) || fabs(d) < 1e-12) return false; o->m[0] = (float)(a.m[3] / d); o->m[1] = (float)(-a.m[1] / d); o->m[2] = (float)(-a.m[2] / d); o->m[3] = (float)(a.m[0] / d); o->m[4] = (float)(((double)a.m[2] * a.m[5] - (double)a.m[3] * a.m[4]) / d); o->m[5] = (float)(((double)a.m[1] * a.m[4] - (double)a.m[0] * a.m[5]) / d); return true; }
static V2 at(const Mat *m, double x, double y) { return (V2){ x * m->m[0] + y * m->m[2] + m->m[4], x * m->m[1] + y * m->m[3] + m->m[5] }; }
static Mat m_move(double x, double y) { return (Mat){ { 1, 0, 0, 1, (float)x, (float)y } }; }
static Mat m_scale(double x, double y) { return (Mat){ { (float)x, 0, 0, (float)y, 0, 0 } }; }
static Mat m_turn(double deg) { const double r = deg * M_PI / 180; return (Mat){ { (float)cos(r), (float)sin(r), (float)-sin(r), (float)cos(r), 0, 0 } }; }
static double m_size(const Mat *m) { return sqrt(fabs((double)m->m[0] * m->m[3] - (double)m->m[1] * m->m[2])); }
static bool m_plain(const Mat *m) { return fabsf(m->m[1]) < 1e-6f && fabsf(m->m[2]) < 1e-6f; }

typedef struct { PF *p; u8 *t; int n, cap, fill; bool fresh; } Path; // fresh: điểm kế tiếp mở hình mới. t: 0 đầu, 1 thẳng, 3 cong, 0x20 dấu, 0x80 khép
typedef struct Img {
    u32 tag; int type, w, h, stride; u32 fmt; u8 *scan; bool own; u32 pal[256]; int npal, palflags;
    float dx, dy; int kind; u32 flags; u8 *lockbuf; Rect lock; u32 lockfmt, lockmode; int lockstride; bool locked;
    u8 *file; u64 filen; int frames, frame;       // ảnh nhiều khung: giữ tệp gốc
    struct Prop { u32 id, len; u16 type; u8 *data; } *props; int nprops;
    u64 meta; bool wmf, placed; Rect bounds; struct Rec *rec; struct Gfx *gfx; // metafile; rec: đang ghi
} Img;
enum { TAG_IMG = 0x494d4731 };
enum { F1IDX = 0x30101, F4IDX = 0x30402, F8IDX = 0x30803, F16GRAY = 0x101004, F16_555 = 0x21005, F16_565 = 0x21006, F16_1555 = 0x61007, F24RGB = 0x21808, F32RGB = 0x22009, F32ARGB = 0x26200a, F32PARGB = 0xe200b, F48RGB = 0x10300c, F64ARGB = 0x34400d, F64PARGB = 0x1c400e };
typedef struct { bool on; int n; float *pos, *fac; u32 *col; } Blend; // col khác NULL: màu đặt sẵn
typedef struct Brush {
    int kind; u32 color; int hatch; u32 fore, back;
    Mat x; int wrap; Img *img; struct Attr *attr;
    RF rect; double la, lb, lc; u32 c2[2]; bool gamma; Blend blend;    // dốc thẳng: t = la*x + lb*y + lc
    Path *path; PF center; u32 ccol; u32 *surr; int nsurr; float fx, fy; bool pts;
} Brush;
typedef struct Cap { int kind; float height, width, inset; bool fill; Path *fp, *sp; int base; float binset, scale; int c0, c1, join; } Cap; // kind 0: hình riêng, 1: mũi tên
typedef struct { Brush *b; float width; int unit, c0, c1, dcap, join, style, align; float miter, off, *dash; int ndash; float *comp; int ncomp; Mat x; Cap *k0, *k1; } Pen;
typedef struct Node { int op; struct Node *a, *b; Path *path; RF r; } Node;       // op: 0 cả mặt phẳng, 1 rỗng, 2 chữ nhật, 3 đường, 10 + CombineMode
typedef struct { Node *n; } Region;
typedef struct { u16 name[32]; const void *face; int refs; } Family;
typedef struct { u16 name[32]; float size; int style, unit; } GFont;
typedef struct { bool priv; int n, cap; u16 (*name)[32]; } FontSet;
typedef struct { u32 flags; int align, valign, trim, hot, digits, ntab, nrange; u16 lang; bool tight, fixed; float first, *tab; i32 (*range)[2]; } Format;
typedef struct State { struct State *up; u32 id; Mat world, base; int unit; float scale; bool clipped; Rgn clip; int comp, compq, smooth, offset, hint, interp, ox, oy; u32 contrast; bool lim; Rgn limit; } State; // limit: vùng cắt của các BeginContainer bên ngoài, chương trình không thấy
typedef struct Rec { u8 *p; size_t n, cap; u32 count; int type; bool drawn, framed; RF frame; /* 0,01 mm */ Rect box, dev; char *path; u64 stream; u16 *desc; } Rec; // metafile đang ghi: các bản ghi EMF nối nhau, chưa có phần đầu
typedef struct Gfx { u32 tag; Img *rec; u64 hdc; bool window, owndc; Img *img; State s; u32 next; u64 lent, memdc, membmp; Surf *lentsurf; float dx, dy; } Gfx;
enum { TAG_GFX = 0x47465831 };
typedef struct { bool set, mat, thr, gam, noop, key, map; int gray; float m[25], gm[25], t, g; /* gray: 1 bỏ qua màu xám, 2 màu xám dùng gm */ u32 lo, hi; u32 (*remap)[2]; int nmap; int chan; } Adjust;
typedef struct Attr { Adjust a[6]; int wrap; u32 edge; } Attr;

static void *zalloc(size_t n) { return calloc(1, n ? n : 1); }

// ======== điểm ảnh ========
static u32 premul(u32 v) { const u32 a = v >> 24; if (a == 255) return v; if (!a) return 0; return a << 24 | ((v >> 16 & 255) * a + 127) / 255 << 16 | ((v >> 8 & 255) * a + 127) / 255 << 8 | ((v & 255) * a + 127) / 255; }
static u32 unmul(u32 v) { const u32 a = v >> 24; if (a == 255) return v; if (!a) return 0; return a << 24 | MIN(((v >> 16 & 255) * 255 + a / 2) / a, 255u) << 16 | MIN(((v >> 8 & 255) * 255 + a / 2) / a, 255u) << 8 | MIN(((v & 255) * 255 + a / 2) / a, 255u); }
static int fmt_bits(u32 f) { return (int)(f >> 8 & 255); }
static bool fmt_ok(u32 f) { switch (f) { case F1IDX: case F4IDX: case F8IDX: case F16GRAY: case F16_555: case F16_565: case F16_1555: case F24RGB: case F32RGB: case F32ARGB: case F32PARGB: case F48RGB: case F64ARGB: case F64PARGB: return true; default: return false; } }
static void row_get(u32 f, const u8 *r, int x, int n, const u32 *pal, u32 *o) {
    switch (f) {
    case F1IDX: for (int i = 0; i < n; i++) o[i] = pal[r[(x + i) >> 3] >> (7 - ((x + i) & 7)) & 1]; break;
    case F4IDX: for (int i = 0; i < n; i++) o[i] = pal[r[(x + i) >> 1] >> ((x + i) & 1 ? 0 : 4) & 15]; break;
    case F8IDX: for (int i = 0; i < n; i++) o[i] = pal[r[x + i]]; break;
    case F16GRAY: for (int i = 0; i < n; i++) o[i] = 0xff000000 | r[(x + i) * 2 + 1] * 0x10101u; break;
    case F16_555: case F16_1555: for (int i = 0; i < n; i++) { u16 v; memcpy(&v, r + (x + i) * 2, 2); const u32 R5 = v >> 10 & 31, G5 = v >> 5 & 31, B5 = v & 31; o[i] = (f == F16_555 || v & 0x8000 ? 0xff000000 : 0) | (R5 << 3 | R5 >> 2) << 16 | (G5 << 3 | G5 >> 2) << 8 | (B5 << 3 | B5 >> 2); } break;
    case F16_565: for (int i = 0; i < n; i++) { u16 v; memcpy(&v, r + (x + i) * 2, 2); const u32 R5 = v >> 11 & 31, G6 = v >> 5 & 63, B5 = v & 31; o[i] = 0xff000000 | (R5 << 3 | R5 >> 2) << 16 | (G6 << 2 | G6 >> 4) << 8 | (B5 << 3 | B5 >> 2); } break;
    case F24RGB: r += x * 3; for (int i = 0; i < n; i++, r += 3) o[i] = 0xff000000 | (u32)r[2] << 16 | (u32)r[1] << 8 | r[0]; break;
    case F32RGB: memcpy(o, r + x * 4, (size_t)n * 4); for (int i = 0; i < n; i++) o[i] |= 0xff000000; break;
    case F32ARGB: memcpy(o, r + x * 4, (size_t)n * 4); break;
    case F32PARGB: memcpy(o, r + x * 4, (size_t)n * 4); for (int i = 0; i < n; i++) o[i] = unmul(o[i]); break;
    case F48RGB: for (int i = 0; i < n; i++) { const u8 *q = r + (x + i) * 6; o[i] = 0xff000000 | (u32)MIN((q[5] << 8 | q[4]) * 255 / 8192, 255) << 16 | (u32)MIN((q[3] << 8 | q[2]) * 255 / 8192, 255) << 8 | (u32)MIN((q[1] << 8 | q[0]) * 255 / 8192, 255); } break;
    default: for (int i = 0; i < n; i++) { const u8 *q = r + (x + i) * 8; u32 v = 0; for (int k = 3; k >= 0; k--) v = v << 8 | (u32)MIN((q[k * 2 + 1] << 8 | q[k * 2]) * 255 / 8192, 255); o[i] = f == F64PARGB ? unmul(v) : v; } break; // 64 bit: 13 bit mỗi kênh
    }
}
static int near_pal(const u32 *pal, int n, u32 v) { int best = 0, low = 1 << 30; for (int i = 0; i < n; i++) { if (pal[i] == v) return i; const int r = (int)(pal[i] >> 16 & 255) - (int)(v >> 16 & 255), g = (int)(pal[i] >> 8 & 255) - (int)(v >> 8 & 255), b = (int)(pal[i] & 255) - (int)(v & 255), a = (int)(pal[i] >> 24) - (int)(v >> 24), d = r * r + g * g + b * b + a * a; if (d < low) low = d, best = i; } return best; }
static void row_put(u32 f, u8 *r, int x, int n, const u32 *pal, int npal, const u32 *s) {
    switch (f) {
    case F1IDX: for (int i = 0; i < n; i++) { const int k = x + i, v = near_pal(pal, MIN(npal, 2), s[i]); r[k >> 3] = (u8)((r[k >> 3] & ~(0x80 >> (k & 7))) | (v ? 0x80 >> (k & 7) : 0)); } break;
    case F4IDX: for (int i = 0; i < n; i++) { const int k = x + i, v = near_pal(pal, MIN(npal, 16), s[i]), sh = k & 1 ? 0 : 4; r[k >> 1] = (u8)((r[k >> 1] & ~(15 << sh)) | v << sh); } break;
    case F8IDX: { u32 was = 0; int hit = -1; for (int i = 0; i < n; i++) { if (hit < 0 || s[i] != was) hit = near_pal(pal, npal, was = s[i]); r[x + i] = (u8)hit; } break; }
    case F16GRAY: for (int i = 0; i < n; i++) { const u32 g = ((s[i] >> 16 & 255) * 77 + (s[i] >> 8 & 255) * 150 + (s[i] & 255) * 29) >> 8; r[(x + i) * 2] = r[(x + i) * 2 + 1] = (u8)g; } break;
    case F16_555: case F16_1555: for (int i = 0; i < n; i++) { const u16 v = (u16)((f == F16_1555 && s[i] >> 31 ? 0x8000 : 0) | (s[i] >> 19 & 31) << 10 | (s[i] >> 11 & 31) << 5 | (s[i] >> 3 & 31)); memcpy(r + (x + i) * 2, &v, 2); } break;
    case F16_565: for (int i = 0; i < n; i++) { const u16 v = (u16)((s[i] >> 19 & 31) << 11 | (s[i] >> 10 & 63) << 5 | (s[i] >> 3 & 31)); memcpy(r + (x + i) * 2, &v, 2); } break;
    case F24RGB: r += x * 3; for (int i = 0; i < n; i++, r += 3) r[0] = (u8)s[i], r[1] = (u8)(s[i] >> 8), r[2] = (u8)(s[i] >> 16); break;
    case F32RGB: { u32 *o = (u32 *)(void *)r + x; for (int i = 0; i < n; i++) o[i] = s[i] | 0xff000000; break; }
    case F32ARGB: memcpy(r + x * 4, s, (size_t)n * 4); break;
    case F32PARGB: { u32 *o = (u32 *)(void *)r + x; for (int i = 0; i < n; i++) o[i] = premul(s[i]); break; }
    case F48RGB: for (int i = 0; i < n; i++) for (int k = 0; k < 3; k++) { const u32 v = (s[i] >> k * 8 & 255) * 8192 / 255; r[(x + i) * 6 + k * 2] = (u8)v; r[(x + i) * 6 + k * 2 + 1] = (u8)(v >> 8); } break;
    default: for (int i = 0; i < n; i++) { const u32 w = f == F64PARGB ? premul(s[i]) : s[i]; for (int k = 0; k < 4; k++) { const u32 v = (w >> k * 8 & 255) * 8192 / 255; r[(x + i) * 8 + k * 2] = (u8)v; r[(x + i) * 8 + k * 2 + 1] = (u8)(v >> 8); } } break;
    }
}
static u8 *img_line(const Img *m, int y) { return m->scan + (ptrdiff_t)y * m->stride; }
static u32 img_at(const Img *m, int x, int y) { u32 v; row_get(m->fmt, img_line(m, y), x, 1, m->pal, &v); return v; }
static void gray_pal(Img *m, int bits) { m->npal = 1 << bits; for (int i = 0; i < m->npal; i++) m->pal[i] = 0xff000000 | (u32)(i * 255 / (m->npal - 1)) * 0x10101; }
static void web_pal(u32 *pal) { static const u32 vga[16] = { 0, 0x800000, 0x8000, 0x808000, 0x80, 0x800080, 0x8080, 0x808080, 0xc0c0c0, 0xff0000, 0xff00, 0xffff00, 0xff, 0xff00ff, 0xffff, 0xffffff }; for (int i = 0; i < 16; i++) pal[i] = 0xff000000 | vga[i]; for (int i = 16; i < 40; i++) pal[i] = 0; for (int i = 0; i < 216; i++) pal[40 + i] = 0xff000000 | (u32)(i / 36 * 51) << 16 | (u32)(i / 6 % 6 * 51) << 8 | (u32)(i % 6 * 51); }
static Img *img_new(int w, int h, u32 fmt, int stride, u8 *scan) { // scan NULL: tự cấp, toàn 0
    if (w <= 0 || h <= 0 || w > 65535 || h > 65535 || !fmt_ok(fmt) || (i64)w * h > 1 << 28) return NULL;
    Img *m = zalloc(sizeof *m); if (!m) return NULL;
    m->tag = TAG_IMG; m->type = 1; m->w = w; m->h = h; m->fmt = fmt; m->dx = m->dy = 96; m->frames = 1; m->flags = fmt & 0x40000 ? 2 : 0;
    if (scan) { m->scan = scan; m->stride = stride; } else { m->stride = (w * fmt_bits(fmt) + 31) / 32 * 4; m->scan = calloc((size_t)m->stride, (size_t)h); m->own = true; if (!m->scan) { free(m); return NULL; } }
    if (fmt == F8IDX) { web_pal(m->pal); m->npal = 256; } else if (fmt_bits(fmt) < 8) gray_pal(m, fmt_bits(fmt)), m->pal[0] = 0xff000000;
    if (fmt == F4IDX) web_pal(m->pal), m->npal = 16;
    return m;
}
static void img_free(Img *m) { if (!m) return; if (m->own) free(m->scan); free(m->lockbuf); free(m->file); for (int i = 0; i < m->nprops; i++) free(m->props[i].data); free(m->props); m->tag = 0; free(m); }
static Img *img_convert(const Img *m, int x, int y, int w, int h, u32 fmt) {
    if (x < 0 || y < 0 || w <= 0 || h <= 0 || x + w > m->w || y + h > m->h) return NULL;
    Img *o = img_new(w, h, fmt, 0, NULL); u32 *t = malloc((size_t)w * 4); if (!o || !t) { img_free(o); free(t); return NULL; }
    if (fmt & 0x10000 && m->npal && fmt_bits(m->fmt) <= fmt_bits(fmt)) { memcpy(o->pal, m->pal, sizeof o->pal); o->npal = m->npal; o->palflags = m->palflags; }
    for (int i = 0; i < h; i++) if (fmt == m->fmt && fmt_bits(fmt) >= 8) memcpy(img_line(o, i), img_line(m, y + i) + x * fmt_bits(fmt) / 8, (size_t)w * (size_t)fmt_bits(fmt) / 8); else { row_get(m->fmt, img_line(m, y + i), x, w, m->pal, t); row_put(fmt, img_line(o, i), 0, w, o->pal, o->npal, t); }
    free(t); o->dx = m->dx; o->dy = m->dy; return o;
}
static void prop_set(Img *m, u32 id, u16 type, const void *d, u32 len) {
    int i = 0; while (i < m->nprops && m->props[i].id != id) i++;
    if (i == m->nprops) { struct Prop *p = realloc(m->props, (size_t)(i + 1) * sizeof *p); if (!p) return; m->props = p; m->nprops++; p[i] = (struct Prop){ id, 0, 0, NULL }; }
    u8 *b = malloc(len + 1u); if (!b) return; memcpy(b, d, len); free(m->props[i].data); m->props[i] = (struct Prop){ id, len, type, b };
}
static void img_take(Img *m, ImgRaw *r) { // ImgRaw -> Img; ảnh chỉ số giữ nguyên chỉ số
    m->w = r->w; m->h = r->h; m->own = true;
    bool deep = r->kind == IMG_PNG && r->idx && r->bpp == 2; for (int i = 0; !deep && r->kind == IMG_PNG && r->idx && i < r->ncol; i++) deep = r->pal[i] >> 24 != 255; // PNG 2 bit hoặc bảng màu có chỗ trong suốt: GDI+ đưa thẳng lên 32 bit
    if (deep) free(r->idx), r->idx = NULL, r->ncol = 0, r->alpha = true;
    if (r->idx && r->ncol && !(r->kind == IMG_GIF && r->frames > 1)) { m->fmt = r->bpp == 1 ? F1IDX : r->bpp == 4 ? F4IDX : F8IDX; m->npal = r->bpp == 1 ? 2 : r->bpp == 4 ? 16 : r->ncol; memcpy(m->pal, r->pal, sizeof m->pal); if (r->alpha) m->palflags = 1; }
    else m->fmt = r->kind == IMG_JPEG && r->ncol ? F8IDX : r->alpha || r->kind == IMG_GIF ? F32ARGB : r->kind == IMG_BMP && r->bpp == 32 ? F32RGB : r->kind == IMG_BMP && r->bpp == 16 ? F16_555 : F24RGB;
    if (r->kind == IMG_ICO && r->ncol) m->npal = r->ncol, memcpy(m->pal, r->pal, sizeof m->pal); // điểm ảnh đã là 32 bit nhưng bảng màu gốc vẫn hỏi được
    if (m->fmt == F8IDX && !r->idx) gray_pal(m, 8);
    m->stride = (m->w * fmt_bits(m->fmt) + 31) / 32 * 4; m->scan = calloc((size_t)m->stride, (size_t)m->h); if (!m->scan) { free(r->px); free(r->idx); m->w = m->h = 0; return; }
    for (int y = 0; y < m->h; y++) {
        const u32 *s = r->px + (size_t)y * (size_t)m->w; u8 *d = img_line(m, y); const u8 *ix = r->idx ? r->idx + (size_t)y * (size_t)m->w : NULL;
        if (m->fmt == F8IDX) for (int x = 0; x < m->w; x++) d[x] = ix ? ix[x] : (u8)s[x]; else if (m->fmt == F4IDX) for (int x = 0; x < m->w; x++) d[x / 2] |= (u8)((ix[x] & 15) << (x & 1 ? 0 : 4)); else if (m->fmt == F1IDX) for (int x = 0; x < m->w; x++) d[x / 8] |= (u8)((ix[x] & 1) << (7 - (x & 7)));
        else row_put(m->fmt, d, 0, m->w, m->pal, m->npal, s);
    }
    m->dx = r->dpix > 1 ? (float)r->dpix : 96; m->dy = r->dpiy > 1 ? (float)r->dpiy : 96; m->kind = r->kind; m->frames = MAX(r->frames, 1);
    m->flags = 0x10000 | (r->dpix > 1 ? 0x1000 : 0) | 0x2000 | (r->alpha ? 2 : 0) | (r->kind == IMG_JPEG && r->ncol ? 0x40 : 0x10); // chỉ đọc, có kích thước thật, có alpha, kiểu màu
    if (r->orient) { const u16 v = (u16)r->orient; prop_set(m, 0x112, 3, &v, 2); }
    free(r->px); free(r->idx);
}
static u8 *ico_pick(const u8 *p, u64 n, int i, u64 *len) { // tách mục thứ i của tệp ICO thành một tệp ICO một mục
    if (n < 6) return NULL; const int k = p[4] | p[5] << 8; if (i < 0) i = k - 1; if (i < 0 || i >= k || 22 + (u64)i * 16 > n) return NULL;
    const u8 *e = p + 6 + i * 16; u32 sz, at_; memcpy(&sz, e + 8, 4); memcpy(&at_, e + 12, 4); if (at_ > n || sz > n - at_) return NULL;
    u8 *b = malloc(22 + (size_t)sz); if (!b) return NULL; memcpy(b, p, 6); b[4] = 1; b[5] = 0; memcpy(b + 6, e, 16); const u32 here = 22; memcpy(b + 18, &here, 4); memcpy(b + 22, p + at_, sz); *len = 22 + (u64)sz; return b;
}
static u64 img_load(const u8 *p, u64 n, Img **o) {
    ImgRaw r; *o = NULL; const int kind = img_kind(p, n);
    const bool emf = !kind && n > 88 && !memcmp(p + 40, " EMF", 4), wmf = !kind && n > 18 && (!memcmp(p, "\xd7\xcd\xc6\x9a", 4) || (p[0] == 1 && !p[1] && p[2] == 9));
    if (emf || wmf) {
        Img *m = zalloc(sizeof *m); if (!m) return NoMemory;
        u64 h; if (emf) { const u64 a[2] = { n, (u64)p }; h = guest_call(&self->cpu, api_address("gdi32", "SetEnhMetaFileBits"), 2, a); i32 b[4]; memcpy(b, p + 8, 16); m->bounds = (Rect){ b[0], b[1], b[2] + 1, b[3] + 1 }; m->dx = m->dy = 96; }
        else { const bool pl = p[0] == 0xd7; const u8 *q = pl ? p + 22 : p; i16 b[5]; memcpy(b, p + 6, 10); if (pl) m->bounds = (Rect){ b[0], b[1], b[2], b[3] }; else m->bounds = (Rect){ 0, 0, 100, 100 }; m->dx = m->dy = pl && b[4] > 0 ? b[4] : 96; const u64 a[2] = { n - (u64)(q - p), (u64)q }; h = guest_call(&self->cpu, api_address("gdi32", "SetMetaFileBitsEx"), 2, a); }
        if (!h) { free(m); return UnknownFormat; } m->placed = p[0] == 0xd7;
        m->tag = TAG_IMG; m->type = 2; m->meta = h; m->wmf = wmf; m->w = MAX(m->bounds.r - m->bounds.l, 1); m->h = MAX(m->bounds.b - m->bounds.t, 1); m->fmt = F32RGB; m->frames = 1; m->flags = 0x50003; *o = m; return Ok;
    }
    int frames = 0; if (kind == IMG_ICO) { u64 k; u8 *b = ico_pick(p, n, -1, &k); const bool ok = b && img_decode(b, k, 0, &r); free(b); if (!ok) return NoMemory; frames = p[4] | p[5] << 8; r.frames = frames; }
    else if (!img_decode(p, n, 0, &r)) return kind ? NoMemory : UnknownFormat; // GDI+ báo OutOfMemory cho tệp hỏng
    Img *m = zalloc(sizeof *m); if (!m) { free(r.px); free(r.idx); return NoMemory; }
    m->tag = TAG_IMG; m->type = 1; const int loops = r.loops; const int d0 = r.delay_ms; img_take(m, &r); if (!m->scan) { free(m); return NoMemory; } if (frames) m->frame = frames - 1;
    if (m->kind == IMG_GIF) {
        u32 *d = calloc((size_t)m->frames, 4); if (d) { d[0] = (u32)d0 / 10; int k = 0; for (u64 i = 13; i + 8 < n && k < m->frames; i++) if (p[i] == 0x21 && p[i + 1] == 0xf9 && p[i + 2] == 4 && !p[i + 7]) { d[k++] = (u32)p[i + 4] | (u32)p[i + 5] << 8; i += 7; } prop_set(m, 0x5100, 4, d, (u32)m->frames * 4); free(d); }
        const u16 l = loops < 0 ? 1 : (u16)loops; prop_set(m, 0x5101, 3, &l, 2);
    }
    if (m->frames > 1 && (m->file = malloc(n))) { memcpy(m->file, p, n); m->filen = n; }
    *o = m; return Ok;
}
static Img *image(u64 h) { Img *m = (Img *)h; return m && m->tag == TAG_IMG ? m : NULL; }

// ======== đường ========
static bool path_room(Path *p, int more) { if (p->n + more <= p->cap) return true; const int cap = MAX(p->cap * 2, p->n + more + 16); PF *a = realloc(p->p, (size_t)cap * sizeof *a); if (a) p->p = a; u8 *t = realloc(p->t, (size_t)cap); if (t) p->t = t; if (!a || !t) return false; p->cap = cap; return true; }
static void path_pt(Path *p, double x, double y, u8 type) { if (!path_room(p, 1)) return; if (p->fresh || !p->n) type = 0; p->fresh = false; p->p[p->n] = (PF){ (float)x, (float)y }; p->t[p->n++] = type; }
static void path_to(Path *p, double x, double y) { if (!p->fresh && p->n && p->p[p->n - 1].x == (float)x && p->p[p->n - 1].y == (float)y) return; path_pt(p, x, y, 1); } // nối thẳng, bỏ điểm trùng
static void path_close(Path *p) { if (p->n) p->t[p->n - 1] |= 0x80; p->fresh = true; }
static Path *path_new(int fill) { Path *p = zalloc(sizeof *p); if (p) p->fill = fill, p->fresh = true; return p; }
static void path_free(Path *p) { if (p) { free(p->p); free(p->t); free(p); } }
static Path *path_dup(const Path *s) { Path *p = path_new(s->fill); if (!p || !path_room(p, s->n)) return p; memcpy(p->p, s->p, (size_t)s->n * sizeof(PF)); memcpy(p->t, s->t, (size_t)s->n); p->n = s->n; p->fresh = s->fresh; return p; }
static void path_wipe(Path *p) { free(p->p); free(p->t); *p = (Path){ .fresh = true }; }
static void path_rect(Path *p, double x, double y, double w, double h) { if (!(w > 0) || !(h > 0)) return; p->fresh = true; path_pt(p, x, y, 0); path_pt(p, x + w, y, 1); path_pt(p, x + w, y + h, 1); path_pt(p, x, y + h, 1); path_close(p); }
static double arc_turn(double deg, double rx, double ry) { const double a = deg * M_PI / 180, r = atan2(rx * sin(a), ry * cos(a)); return r + round((a - r) / (2 * M_PI)) * 2 * M_PI; } // chọn vòng gần a nhất: ở đúng 180 độ atan2 trả +pi hoặc -pi đều phải ra cùng một góc; góc tính theo tia thật, không theo tham số của elip
static void path_arc(Path *p, double x, double y, double w, double h, double start, double sweep) {
    const double rx = w / 2, ry = h / 2, cx = x + rx, cy = y + ry; if (sweep > 360) sweep = 360; if (sweep < -360) sweep = -360;
    double a = rx > 0 && ry > 0 ? arc_turn(start, rx, ry) : start * M_PI / 180, b = fabs(sweep) >= 360 ? a + (sweep > 0 ? 2 : -2) * M_PI : rx > 0 && ry > 0 ? arc_turn(start + sweep, rx, ry) : (start + sweep) * M_PI / 180;
    const int n = MAX((int)ceil(fabs(b - a) / (M_PI / 2) - 1e-6), 1); const double d = (b - a) / n, k = 4 / 3. * tan(d / 4);
    path_to(p, cx + rx * cos(a), cy + ry * sin(a));
    for (int i = 0; i < n; i++, a += d) { const double c0 = cos(a), s0 = sin(a), c1 = cos(a + d), s1 = sin(a + d); path_pt(p, cx + rx * (c0 - k * s0), cy + ry * (s0 + k * c0), 3); path_pt(p, cx + rx * (c1 + k * s1), cy + ry * (s1 - k * c1), 3); path_pt(p, cx + rx * c1, cy + ry * s1, 3); }
}
static void path_oval(Path *p, double x, double y, double w, double h) { p->fresh = true; path_arc(p, x, y, w, h, 0, 360); path_close(p); }
static void path_pie(Path *p, double x, double y, double w, double h, double a, double s) { p->fresh = true; path_pt(p, x + w / 2, y + h / 2, 0); path_arc(p, x, y, w, h, a, s); path_close(p); }
static void path_curve(Path *p, const PF *q, int n, int from, int segs, double tension, bool closed) { // đường cong đi qua mọi điểm
    const double k = tension / 3; if (n < 2) return;
#define Q(i) q[closed ? ((i) % n + n) % n : (i) < 0 ? 0 : (i) >= n ? n - 1 : (i)]
    path_to(p, q[from].x, q[from].y);
    for (int i = from; i < from + segs; i++) { const PF a = Q(i - 1), b = Q(i), d = Q(i + 1), e = Q(i + 2); const double one = !closed && i == 0 ? 1 : 1, two = 1; path_pt(p, b.x + (d.x - a.x) * k * one, b.y + (d.y - a.y) * k * one, 3); path_pt(p, d.x - (e.x - b.x) * k * two, d.y - (e.y - b.y) * k * two, 3); path_pt(p, d.x, d.y, 3); }
#undef Q
    if (closed) path_close(p);
}

// Đường gấp khúc sau khi làm phẳng
typedef struct { V2 *p; int n, cap; int *end; bool *shut; int rings, rcap; } Poly;
static void poly_pt(Poly *q, V2 v) { if (q->n == q->cap) { const int cap = q->cap ? q->cap * 2 : 64; V2 *p = realloc(q->p, (size_t)cap * sizeof *p); if (!p) return; q->p = p; q->cap = cap; } if (!isfinite(v.x) || !isfinite(v.y)) v = (V2){ 0, 0 }; v.x = v.x < -1e7 ? -1e7 : v.x > 1e7 ? 1e7 : v.x; v.y = v.y < -1e7 ? -1e7 : v.y > 1e7 ? 1e7 : v.y; q->p[q->n++] = v; }
static void poly_end(Poly *q, bool shut) { const int from = q->rings ? q->end[q->rings - 1] : 0; if (q->n == from) return; if (q->rings == q->rcap) { const int cap = q->rcap ? q->rcap * 2 : 16; int *e = realloc(q->end, (size_t)cap * sizeof *e); if (e) q->end = e; bool *s = realloc(q->shut, (size_t)cap); if (s) q->shut = s; if (!e || !s) { q->n = from; return; } q->rcap = cap; } q->shut[q->rings] = shut; q->end[q->rings++] = q->n; }
static void poly_free(Poly *q) { free(q->p); free(q->end); free(q->shut); *q = (Poly){ 0 }; }
static void bez(Poly *q, V2 a, V2 b, V2 c, V2 d, double tol) {
    const double e = MAX(hypot(a.x - 2 * b.x + c.x, a.y - 2 * b.y + c.y), hypot(b.x - 2 * c.x + d.x, b.y - 2 * c.y + d.y)); int n = (int)ceil(sqrt(e * .75 / MAX(tol, 1e-4))); n = n < 1 ? 1 : n > 300 ? 300 : n;
    for (int i = 1; i <= n; i++) { const double t = (double)i / n, u = 1 - t; if (i == n) { poly_pt(q, d); break; } poly_pt(q, (V2){ u * u * u * a.x + 3 * u * u * t * b.x + 3 * u * t * t * c.x + t * t * t * d.x, u * u * u * a.y + 3 * u * u * t * b.y + 3 * u * t * t * c.y + t * t * t * d.y }); }
}
static void flatten(const Path *p, const Mat *m, double tol, Poly *q) {
    V2 last = { 0, 0 }; bool open = false;
    for (int i = 0; i < p->n; i++) {
        const int k = p->t[i] & 7; const V2 v = at(m, p->p[i].x, p->p[i].y);
        if (k == 3 && open && i + 2 < p->n) { const V2 b = at(m, p->p[i + 1].x, p->p[i + 1].y), d = at(m, p->p[i + 2].x, p->p[i + 2].y); bez(q, last, v, b, d, tol); last = d; i += 2; }
        else { if (!k && open) poly_end(q, false); poly_pt(q, v); last = v; open = true; }
        if (p->t[i] & 0x80) { poly_end(q, true); open = false; }
    }
    if (open) poly_end(q, false);
}
static bool poly_box(const Poly *q, double b[4]) { if (!q->n) return false; b[0] = b[2] = q->p[0].x; b[1] = b[3] = q->p[0].y; for (int i = 1; i < q->n; i++) { b[0] = MIN(b[0], q->p[i].x); b[1] = MIN(b[1], q->p[i].y); b[2] = MAX(b[2], q->p[i].x); b[3] = MAX(b[3], q->p[i].y); } return true; }

// ======== nét bút: mỗi đoạn, mỗi khớp, mỗi đầu là một đa giác, tất cả cùng chiều nên tô kiểu winding là đủ ========
typedef struct { Poly *o; const Mat *m; } Stroke;
static void put_poly(const Stroke *k, const V2 *v, int n) {
    V2 t[80]; double a = 0; if (n > 80) n = 80;
    for (int i = 0; i < n; i++) t[i] = at(k->m, v[i].x, v[i].y);
    for (int i = 0; i < n; i++) { const V2 p = t[i], q = t[(i + 1) % n]; a += p.x * q.y - q.x * p.y; }
    if (a >= 0) for (int i = 0; i < n; i++) poly_pt(k->o, t[i]); else for (int i = n; i--;) poly_pt(k->o, t[i]);
    poly_end(k->o, true);
}
static void put_disc(const Stroke *k, V2 c, double r) { V2 v[48]; const double px = r * m_size(k->m); const int n = px < 1 ? 8 : px < 6 ? 16 : px < 40 ? 32 : 48; for (int i = 0; i < n; i++) v[i] = (V2){ c.x + r * cos(2 * M_PI * i / n), c.y + r * sin(2 * M_PI * i / n) }; put_poly(k, v, n); }
static double cap_cut(const Pen *p, int cap, const Cap *k, double w) { // phần thân bị rút lại để nhường chỗ cho đầu mũi tên
    if (cap == 0x14) return w * 1.5; if (cap == 0xff && k) return k->kind ? MAX((k->height - k->inset) * w * k->scale - .01, 0) : k->binset * w * k->scale; (void)p; return 0;
}
static void put_cap(const Stroke *k, V2 e, V2 d, double hw, int cap, const Cap *u) { // d: hướng ra ngoài, độ dài 1; e: đầu mút gốc
    const V2 n = { -d.y, d.x };
#define AT(a, b) ((V2){ e.x + d.x * (a) + n.x * (b), e.y + d.y * (a) + n.y * (b) })
    switch (cap) {
    case 1: put_poly(k, (V2[]){ AT(0, hw), AT(hw, hw), AT(hw, -hw), AT(0, -hw) }, 4); break;
    case 2: put_disc(k, e, hw); break;
    case 3: put_poly(k, (V2[]){ AT(0, hw), AT(hw, 0), AT(0, -hw) }, 3); break;
    case 0x11: { const double s = hw * 1.5; put_poly(k, (V2[]){ AT(-s, s), AT(s, s), AT(s, -s), AT(-s, -s) }, 4); break; }
    case 0x12: put_disc(k, e, hw * 2); break;
    case 0x13: { const double s = hw * 2; put_poly(k, (V2[]){ AT(-s, 0), AT(0, s), AT(s, 0), AT(0, -s) }, 4); break; }
    case 0x14: { const double l = hw * 2 * 1.732, s = hw * 2; put_poly(k, (V2[]){ AT(0, 0), AT(-l, s), AT(-l, -s) }, 3); break; }
    case 0xff: if (u) {
        const double s = hw * 2 * u->scale;
        if (u->kind) { const double l = u->height * s, b = u->width * s / 2, t = u->inset * s; put_poly(k, (V2[]){ AT(0, 0), AT(-l, b), AT(t - l, 0) }, 3); put_poly(k, (V2[]){ AT(0, 0), AT(-l, -b), AT(t - l, 0) }, 3); }
        else { const Mat m = { { (float)(n.x * -s), (float)(n.y * -s), (float)(d.x * s), (float)(d.y * s), (float)e.x, (float)e.y } }; Poly q = { 0 }; const Path *p = u->fp ? u->fp : u->sp; if (p) flatten(p, &m, .1, &q); for (int i = 0, from = 0; i < q.rings; from = q.end[i++]) if (u->fp) put_poly(k, q.p + from, q.end[i] - from); else for (int j = from; j + 1 < q.end[i] + (q.shut[i] ? 1 : 0); j++) { const V2 a = q.p[j], b = j + 1 < q.end[i] ? q.p[j + 1] : q.p[from]; const double L = hypot(b.x - a.x, b.y - a.y); if (L < 1e-9) continue; const V2 w = { -(b.y - a.y) / L * hw, (b.x - a.x) / L * hw }; put_poly(k, (V2[]){ { a.x + w.x, a.y + w.y }, { b.x + w.x, b.y + w.y }, { b.x - w.x, b.y - w.y }, { a.x - w.x, a.y - w.y } }, 4); put_disc(k, a, hw); } poly_free(&q); }
        } break;
    default: break;
    }
#undef AT
}
static void put_run(const Stroke *k, const Pen *p, const V2 *in, int n, bool shut, double hw, int c0, int c1, const Cap *k0, const Cap *k1) {
    V2 *v = malloc((size_t)(n + 1) * sizeof *v); int m = 0; if (!v) return;
    for (int i = 0; i < n; i++) if (!m || hypot(in[i].x - v[m - 1].x, in[i].y - v[m - 1].y) > 1e-7) v[m++] = in[i];
    if (shut && m > 1 && hypot(v[0].x - v[m - 1].x, v[0].y - v[m - 1].y) <= 1e-7) m--;
    if (m < 2) { if (m && !shut) { if (c0 == 2 || c1 == 2) put_disc(k, v[0], hw); else if (c0 == 1) put_poly(k, (V2[]){ { v[0].x - hw, v[0].y - hw }, { v[0].x + hw, v[0].y - hw }, { v[0].x + hw, v[0].y + hw }, { v[0].x - hw, v[0].y + hw } }, 4); } free(v); return; }
    if (m == 2) shut = false;
    if (!shut) {
        const V2 a = v[0], b = v[1], y = v[m - 1], z = v[m - 2]; double l = hypot(a.x - b.x, a.y - b.y); const V2 d0 = { (a.x - b.x) / l, (a.y - b.y) / l }; double q = hypot(y.x - z.x, y.y - z.y); const V2 d1 = { (y.x - z.x) / q, (y.y - z.y) / q };
        put_cap(k, a, d0, hw, c0, k0); put_cap(k, y, d1, hw, c1, k1);
        const double s0 = MIN(cap_cut(p, c0, k0, hw * 2), l * .999), s1 = MIN(cap_cut(p, c1, k1, hw * 2), (m == 2 ? l - s0 : q) * .999);
        v[0] = (V2){ a.x - d0.x * s0, a.y - d0.y * s0 }; v[m - 1] = (V2){ y.x - d1.x * s1, y.y - d1.y * s1 };
    }
    const int segs = shut ? m : m - 1;
    for (int i = 0; i < segs; i++) {
        const V2 a = v[i], b = v[(i + 1) % m]; const double l = hypot(b.x - a.x, b.y - a.y); if (l < 1e-9) continue;
        const V2 d = { (b.x - a.x) / l, (b.y - a.y) / l }, w = { -d.y * hw, d.x * hw };
        put_poly(k, (V2[]){ { a.x + w.x, a.y + w.y }, { b.x + w.x, b.y + w.y }, { b.x - w.x, b.y - w.y }, { a.x - w.x, a.y - w.y } }, 4);
        if (!shut && i == segs - 1) break;
        const V2 e = v[(i + 2) % m]; const double l2 = hypot(e.x - b.x, e.y - b.y); if (l2 < 1e-9) continue;
        const V2 d2 = { (e.x - b.x) / l2, (e.y - b.y) / l2 }; const double cross = d.x * d2.y - d.y * d2.x, dot = d.x * d2.x + d.y * d2.y; if (fabs(cross) < 1e-6 && dot > 0) continue;
        if (p->join == 2) { put_disc(k, b, hw); continue; }
        const double s = cross > 0 ? -1 : 1; const V2 u = { b.x + w.x * s, b.y + w.y * s }, x = { b.x - d2.y * hw * s, b.y + d2.x * hw * s }; const double half = sqrt(MAX((1 + dot) / 2, 0)); // cos nửa góc quay
        if (p->join != 1 && half > 1e-6 && 1 / half <= p->miter) { const V2 g = { u.x + x.x - 2 * b.x, u.y + x.y - 2 * b.y }; const double L = hypot(g.x, g.y), r = hw / half; put_poly(k, (V2[]){ b, u, { b.x + g.x / L * r, b.y + g.y / L * r }, x }, 4); } else put_poly(k, (V2[]){ b, u, x }, 3);
    }
    free(v);
}
static int dash_of(const Pen *p, float *o) { static const float k[5][6] = { { 0 }, { 3, 1 }, { 1, 1 }, { 3, 1, 1, 1 }, { 3, 1, 1, 1, 1, 1 } }; static const int n[5] = { 0, 2, 2, 4, 6 }; if (p->style == 5) { const int m = MIN(p->ndash, 64); memcpy(o, p->dash, (size_t)m * 4); return m; } memcpy(o, k[p->style > 4 ? 0 : p->style], 24); return n[p->style > 4 ? 0 : p->style]; }
static void stroke_path(const Path *path, const Pen *p, const Mat *m, double width, Poly *out, bool thin) { // width theo đơn vị của path; thin: chỉ cần đường giữa cho nét một điểm ảnh
    Mat pm = mul(p->x, *m), inv; pm.m[4] = m->m[4]; pm.m[5] = m->m[5]; if (!invert(pm, &inv)) return;
    Poly q = { 0 }; flatten(path, m, .1, &q); for (int i = 0; i < q.n; i++) q.p[i] = at(&inv, q.p[i].x, q.p[i].y);
    const Stroke k = { out, &pm }; double hw = width / 2; float d[64]; const int nd = dash_of(p, d); double total = 0; for (int i = 0; i < nd; i++) total += d[i];
    if (p->align == 1) { bool all = q.rings > 0; for (int i = 0; i < q.rings; i++) all &= q.shut[i]; (void)all; } // nét nằm trong: người gọi đã nhân đôi bề rộng và cắt theo hình
    for (int i = 0, from = 0; i < q.rings; from = q.end[i++]) {
        const V2 *v = q.p + from; const int n = q.end[i] - from;
        if (!nd || total <= 0 || total * width * m_size(&pm) < .1) { if (thin) { for (int j = 0; j < n; j++) poly_pt(out, at(&pm, v[j].x, v[j].y)); poly_end(out, q.shut[i]); } else put_run(&k, p, v, n, q.shut[i], hw, p->c0, p->c1, p->k0, p->k1); continue; }
        double off = fmod(p->off, total); if (off < 0) off += total; int s = 0; while (off >= d[s] && off > 0) { off -= d[s]; s = (s + 1) % nd; if (d[s] <= 0 && off <= 0) break; }
        double left = (d[s] - off) * width; V2 *run = malloc((size_t)(n + 3) * sizeof *run); int r = 0, guard = 0; bool first = true; if (!run) break;
        if (!(s & 1)) run[r++] = v[0];
        for (int j = 0; j < n - (q.shut[i] ? 0 : 1); j++) {
            V2 a = v[j]; const V2 b = v[(j + 1) % n]; double l = hypot(b.x - a.x, b.y - a.y);
            while (l > left && guard++ < 200000) { const double t = l > 0 ? left / l : 0; a = (V2){ a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t }; l -= left; if (!(s & 1)) { run[r++] = a; if (thin) { for (int z = 0; z < r; z++) poly_pt(out, at(&pm, run[z].x, run[z].y)); poly_end(out, false); } else put_run(&k, p, run, r, false, hw, first && !q.shut[i] ? p->c0 : p->dcap, p->dcap, first ? p->k0 : NULL, NULL); first = false; } r = 0; s = (s + 1) % nd; left = MAX(d[s] * width, 1e-6); if (!(s & 1)) run[r++] = a; }
            left -= l; if (!(s & 1)) run[r++] = b;
        }
        if (r > 1) { if (thin) { for (int z = 0; z < r; z++) poly_pt(out, at(&pm, run[z].x, run[z].y)); poly_end(out, false); } else put_run(&k, p, run, r, false, hw, first ? p->c0 : p->dcap, q.shut[i] ? p->dcap : p->c1, NULL, p->k1); }
        free(run);
    }
    poly_free(&q);
}

// ======== quét đa giác thành độ phủ ========
typedef struct { double x0, y0, y1, k; int dir; } Edge;
static int by_top(const void *a, const void *b) { const Edge *p = a, *q = b; return (p->y0 > q->y0) - (p->y0 < q->y0); }
typedef struct { Rect box; u8 *px; } Mask; // px NULL: phủ kín
typedef struct { double x; int dir; } Hit;
static bool raster(const Poly *q, bool winding, bool aa, Rect lim, Mask *o) {
    double b[4]; *o = (Mask){ { 0, 0, 0, 0 }, NULL }; if (!poly_box(q, b)) return false;
    Rect r = { (int)floor(MAX(b[0], -1e8)), (int)floor(MAX(b[1], -1e8)), (int)ceil(MIN(b[2], 1e8)) + 1, (int)ceil(MIN(b[3], 1e8)) + 1 }; r = rect_and(r, lim); if (rect_empty(r)) return false;
    if (q->rings == 1 && q->n == 4) { // chữ nhật nằm đúng lưới: khỏi quét
        const V2 *p = q->p; const bool h = p[0].y == p[1].y && p[1].x == p[2].x && p[2].y == p[3].y && p[3].x == p[0].x, v = p[0].x == p[1].x && p[1].y == p[2].y && p[2].x == p[3].x && p[3].y == p[0].y;
        if (h || v) { double e[4]; bool sharp = true; for (int i = 0; i < 4; i++) { e[i] = aa ? round(b[i]) : ceil(b[i] - .5); if (aa && fabs(e[i] - b[i]) > 1e-3) sharp = false; } if (sharp) { o->box = rect_and((Rect){ (int)e[0], (int)e[1], (int)e[2], (int)e[3] }, lim); return !rect_empty(o->box); } }
    }
    const int w = r.r - r.l, h = r.b - r.t, ss = !aa ? 1 : h < 256 ? 16 : 8; Edge *e = malloc((size_t)q->n * sizeof *e); u8 *px = calloc((size_t)w, (size_t)h); float *acc = calloc((size_t)w + 2, 4); int *live = malloc((size_t)q->n * sizeof(int)); Hit *hit = malloc((size_t)q->n * sizeof *hit); int n = 0, na = 0, next = 0;
    if (!e || !px || !acc || !live || !hit) { free(e); free(px); free(acc); free(live); free(hit); return false; }
    for (int i = 0, from = 0; i < q->rings; from = q->end[i++]) for (int j = from; j < q->end[i]; j++) { V2 s = q->p[j], t = q->p[j + 1 < q->end[i] ? j + 1 : from]; if (s.y == t.y) continue; const int dir = s.y < t.y ? 1 : -1; if (dir < 0) { const V2 u = s; s = t; t = u; } if (t.y <= r.t || s.y >= r.b) continue; e[n++] = (Edge){ s.x, s.y, t.y, (t.x - s.x) / (t.y - s.y), dir }; }
    qsort(e, (size_t)n, sizeof *e, by_top);
    for (int y = r.t; y < r.b; y++) {
        int lo = w, hi = 0; if (!na && (next >= n || e[next].y0 >= y + 1)) { if (next >= n) break; continue; }
        for (int s = 0; s < ss; s++) {
            const double Y = y + (s + .5) / ss; int m = 0;
            while (next < n && e[next].y0 <= Y) live[na++] = next++;
            for (int i = 0; i < na;) { const Edge *g = &e[live[i]]; if (g->y1 <= Y) { live[i] = live[--na]; continue; } const Hit v = { g->x0 + (Y - g->y0) * g->k, g->dir }; int k = m++; for (; k > 0 && hit[k - 1].x > v.x; k--) hit[k] = hit[k - 1]; hit[k] = v; i++; }
            for (int i = 0, sum = 0; i + 1 < m; i++) {
                sum += winding ? hit[i].dir : 1; if (!(winding ? sum : sum & 1)) continue;
                double a = hit[i].x - r.l, c = hit[i + 1].x - r.l; if (!aa) a = ceil(a - .5), c = ceil(c - .5);
                a = a < 0 ? 0 : a > w ? w : a; c = c < 0 ? 0 : c > w ? w : c; if (c <= a) continue;
                const int ia = (int)a, ic = (int)c; const float fa = (float)(a - ia), fc = (float)(c - ic); acc[ia] += 1 - fa; acc[ia + 1] += fa; acc[ic] -= 1 - fc; acc[ic + 1] -= fc; if (ia < lo) lo = ia; if (ic + 1 > hi) hi = ic + 1;
            }
        }
        if (lo < hi) { u8 *d = px + (size_t)(y - r.t) * (size_t)w; float v = 0; const float k = 255.f / (float)ss; hi = MIN(hi, w); for (int x = lo; x < hi; x++) { v += acc[x]; const float z = v * k + .5f; d[x] = z <= 0 ? 0 : z >= 255 ? 255 : (u8)z; } memset(acc + lo, 0, (size_t)(MIN(hi + 2, w + 2) - lo) * 4); }
    }
    free(e); free(acc); free(live); free(hit); o->box = r; o->px = px; return true;
}

// ======== cọ ========
static void blend_free(Blend *b) { free(b->pos); free(b->fac); free(b->col); *b = (Blend){ 0 }; }
static Blend blend_dup(const Blend *s) { Blend b = *s; b.pos = b.fac = NULL; b.col = NULL; const size_t k = (size_t)MAX(s->n, 0) * 4; if (s->pos && (b.pos = malloc(k))) memcpy(b.pos, s->pos, k); if (s->fac && (b.fac = malloc(k))) memcpy(b.fac, s->fac, k); if (s->col && (b.col = malloc(k))) memcpy(b.col, s->col, k); return b; }
static void brush_free(Brush *b) { if (!b) return; img_free(b->img); blend_free(&b->blend); path_free(b->path); free(b->surr); free(b->attr); free(b); }
static Brush *brush_dup(const Brush *s) {
    Brush *b = malloc(sizeof *b); if (!b) return NULL; *b = *s; b->blend = blend_dup(&s->blend); b->img = NULL; b->attr = NULL;
    if (s->img) b->img = img_convert(s->img, 0, 0, s->img->w, s->img->h, s->img->fmt);
    if (s->path) b->path = path_dup(s->path);
    if (s->surr && (b->surr = malloc((size_t)s->nsurr * 4))) memcpy(b->surr, s->surr, (size_t)s->nsurr * 4);
    if (s->attr && (b->attr = malloc(sizeof(Attr)))) *b->attr = *s->attr;
    return b;
}
static Brush *brush_solid(u32 v) { Brush *b = zalloc(sizeof *b); if (b) b->color = v, b->x = ident; return b; }
static u32 mix(u32 a, u32 b, double t) { u32 o = 0; for (int s = 0; s < 32; s += 8) o |= (u32)((a >> s & 255) * (1 - t) + (b >> s & 255) * t + .5) << s; return o; }
static double blend_at(const Blend *b, double t) { if (b->n < 1 || !b->pos || !b->fac) return t; if (b->n == 1) return b->fac[0] * t; if (t <= b->pos[0]) return b->fac[0]; for (int i = 1; i < b->n; i++) if (t <= b->pos[i]) { const double d = b->pos[i] - b->pos[i - 1]; return d > 0 ? b->fac[i - 1] + (b->fac[i] - b->fac[i - 1]) * (t - b->pos[i - 1]) / d : b->fac[i]; } return b->fac[b->n - 1]; }
static u32 color_at(const Blend *b, double t) { if (t <= b->pos[0]) return b->col[0]; for (int i = 1; i < b->n; i++) if (t <= b->pos[i]) { const double d = b->pos[i] - b->pos[i - 1]; return d > 0 ? mix(b->col[i - 1], b->col[i], (t - b->pos[i - 1]) / d) : b->col[i]; } return b->col[b->n - 1]; }
static u32 mix_gamma(u32 a, u32 b, double t) { u32 o = (u32)((a >> 24) * (1 - t) + (b >> 24) * t + .5) << 24; for (int s = 0; s < 24; s += 8) o |= (u32)(pow(pow((a >> s & 255) / 255., 2.2) * (1 - t) + pow((b >> s & 255) / 255., 2.2) * t, 1 / 2.2) * 255 + .5) << s; return o; }
static u8 hatch_row(int k, int y) { // 8 hàng, bit cao là cột trái
    static const u8 dots[12] = { 3, 6, 13, 16, 19, 26, 32, 38, 45, 48, 51, 58 }, bayer[64] = { 0, 32, 8, 40, 2, 34, 10, 42, 48, 16, 56, 24, 50, 18, 58, 26, 12, 44, 4, 36, 14, 46, 6, 38, 60, 28, 52, 20, 62, 30, 54, 22, 3, 35, 11, 43, 1, 33, 9, 41, 51, 19, 59, 27, 49, 17, 57, 25, 15, 47, 7, 39, 13, 45, 5, 37, 63, 31, 55, 23, 61, 29, 53, 21 };
    static const u8 p[53][8] = { { 255 }, { 128, 128, 128, 128, 128, 128, 128, 128 }, { 128, 64, 32, 16, 8, 4, 2, 1 }, { 1, 2, 4, 8, 16, 32, 64, 128 }, { 255, 128, 128, 128, 128, 128, 128, 128 }, { 129, 66, 36, 24, 24, 36, 66, 129 },
        [18] = { 0x88, 0x44, 0x22, 0x11, 0x88, 0x44, 0x22, 0x11 }, { 0x11, 0x22, 0x44, 0x88, 0x11, 0x22, 0x44, 0x88 }, { 0xcc, 0x66, 0x33, 0x99, 0xcc, 0x66, 0x33, 0x99 }, { 0x33, 0x66, 0xcc, 0x99, 0x33, 0x66, 0xcc, 0x99 }, { 0xc1, 0xe0, 0x70, 0x38, 0x1c, 0x0e, 0x07, 0x83 }, { 0x83, 0x07, 0x0e, 0x1c, 0x38, 0x70, 0xe0, 0xc1 },
        { 0x88, 0x88, 0x88, 0x88, 0x88, 0x88, 0x88, 0x88 }, { 255, 0, 0, 0, 255, 0, 0, 0 }, { 0xaa, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa, 0xaa }, { 255, 0, 255, 0, 255, 0, 255, 0 }, { 0xcc, 0xcc, 0xcc, 0xcc, 0xcc, 0xcc, 0xcc, 0xcc }, { 255, 255, 0, 0, 255, 255, 0, 0 },
        { 0, 0, 0x88, 0x44, 0x22, 0x11, 0, 0 }, { 0, 0, 0x11, 0x22, 0x44, 0x88, 0, 0 }, { 0xf0, 0, 0, 0, 0x0f, 0, 0, 0 }, { 0x80, 0x80, 0x80, 0x80, 8, 8, 8, 8 }, { 0x80, 8, 0x40, 2, 0x10, 1, 0x20, 4 }, { 0xb1, 0x30, 3, 0x1b, 0xd8, 0xc0, 0x0c, 0x8d }, { 0x81, 0x42, 0x24, 0x18, 0x81, 0x42, 0x24, 0x18 }, { 0, 0x18, 0xa4, 3, 0, 0x18, 0xa4, 3 },
        { 1, 2, 4, 8, 0x18, 0x24, 0x42, 0x81 }, { 255, 0x80, 0x80, 0x80, 255, 8, 8, 8 }, { 0x88, 0x54, 0x22, 0x45, 0x88, 0x14, 0x22, 0x51 }, { 0xaa, 0x55, 0xaa, 0x55, 0xf0, 0xf0, 0xf0, 0xf0 }, { 0, 0x10, 8, 0x10, 0, 1, 0x80, 1 }, { 0xaa, 0, 0x80, 0, 0x80, 0, 0x80, 0 }, { 0x80, 0, 0x22, 0, 8, 0, 0x22, 0 }, { 3, 0x84, 0x48, 0x30, 0x0c, 2, 1, 1 }, { 255, 0x66, 255, 0x99, 255, 0x66, 255, 0x99 }, { 0x77, 0x89, 0x8f, 0x8f, 0x77, 0x98, 0xf8, 0xf8 },
        { 255, 0x88, 0x88, 0x88, 255, 0x88, 0x88, 0x88 }, { 0x99, 0x66, 0x66, 0x99, 0x99, 0x66, 0x66, 0x99 }, { 0xf0, 0xf0, 0xf0, 0xf0, 0x0f, 0x0f, 0x0f, 0x0f }, { 0x82, 0x44, 0x28, 0x10, 0x28, 0x44, 0x82, 1 }, { 0x10, 0x38, 0x7c, 0xfe, 0x7c, 0x38, 0x10, 0 } };
    if (k >= 6 && k <= 17) { u8 r = 0; for (int x = 0; x < 8; x++) if (bayer[y * 8 + x] < dots[k - 6]) r |= (u8)(0x80 >> x); return r; }
    return k >= 0 && k < 53 ? p[k][y] : 0;
}
static int wrap_at(int v, int n, bool flip) { if (v >= 0 && v < n) return v; if (flip) { v %= n * 2; if (v < 0) v += n * 2; return v < n ? v : n * 2 - 1 - v; } v %= n; return v < 0 ? v + n : v; }
static u32 mix4(u32 a, u32 b, u32 c, u32 d, float fx, float fy) { // trộn theo alpha nhân sẵn để viền trong suốt không bị thâm
    const float w[4] = { (1 - fx) * (1 - fy), fx * (1 - fy), (1 - fx) * fy, fx * fy }; const u32 v[4] = { a, b, c, d }; if (a == b && b == c && c == d) return a;
    float s[4] = { 0 }; for (int i = 0; i < 4; i++) { const float al = (float)(v[i] >> 24) * w[i]; s[3] += al; for (int k = 0; k < 3; k++) s[k] += (float)(v[i] >> k * 8 & 255) * al; }
    if (s[3] < .5f) return 0;
    return (u32)(s[3] + .5f) << 24 | (u32)(s[2] / s[3] + .5f) << 16 | (u32)(s[1] / s[3] + .5f) << 8 | (u32)(s[0] / s[3] + .5f);
}
static u32 adjust(const Adjust *a, u32 v) {
    if (a->noop) return v;
    if (a->key) { bool in = true; for (int s = 0; s < 24; s += 8) in &= (v >> s & 255) >= (a->lo >> s & 255) && (v >> s & 255) <= (a->hi >> s & 255); if (in) return 0; }
    for (int i = 0; i < a->nmap; i++) if (a->remap[i][0] == v) { v = a->remap[i][1]; break; }
    const bool gray = a->gray && (v >> 16 & 255) == (v >> 8 & 255) && (v & 255) == (v >> 8 & 255); const float *const cm = gray ? a->gm : a->m;
    if (a->mat && !(gray && a->gray == 1)) { const float f[4] = { (float)(v >> 16 & 255) / 255, (float)(v >> 8 & 255) / 255, (float)(v & 255) / 255, (float)(v >> 24) / 255 }; float o[4]; for (int k = 0; k < 4; k++) { o[k] = cm[20 + k]; for (int i = 0; i < 4; i++) o[k] += f[i] * cm[i * 5 + k]; o[k] = o[k] < 0 ? 0 : o[k] > 1 ? k == 3 && o[k] < 1e6f ? (float)((int)(o[k] * 255 + .5f) & 255) / 255 : 1 : o[k]; } // riêng alpha của GDI+ tràn vòng theo byte, không kẹp ở 255
        v = (u32)(o[3] * 255 + .5f) << 24 | (u32)(o[0] * 255 + .5f) << 16 | (u32)(o[1] * 255 + .5f) << 8 | (u32)(o[2] * 255 + .5f); }
    if (a->gam && a->g > 0) { u32 o = v & 0xff000000; for (int s = 0; s < 24; s += 8) o |= (u32)(pow((v >> s & 255) / 255., a->g) * 255 + .5) << s; v = o; }
    if (a->thr) { u32 o = v & 0xff000000; for (int s = 0; s < 24; s += 8) if ((float)(v >> s & 255) / 255 >= a->t) o |= 255u << s; v = o; }
    return v;
}
static const Adjust *pick_adjust(const Attr *a, int type) { static const Adjust none = { .noop = true }; if (!a) return NULL; const Adjust *k = a->a[type].set ? &a->a[type] : &a->a[0]; if (k->noop) return &none; return k->mat || k->thr || k->gam || k->key || k->nmap ? k : NULL; }

// Một nguồn màu: hoặc cọ, hoặc ảnh đang vẽ. Trả về ARGB không nhân alpha
typedef struct {
    const Brush *b; const Img *im; Mat inv; u32 *lut; Poly poly; V2 c; double fx; int ox, oy, last; bool solid; u32 color;
    double sx, sy, sw, sh; int mode, wrap; u32 edge; bool half, soft; const Adjust *adj; u32 *copy; int cw, ch; // copy: vùng ảnh nguồn đã đổi sang ARGB và đã áp màu
} Paint;
static void paint_done(Paint *p) { free(p->lut); free(p->copy); poly_free(&p->poly); }
static bool paint_copy(Paint *p, const Img *m, int x, int y, int w, int h) { // lấy vùng ảnh ra ARGB; phần ngoài ảnh trong suốt
    p->copy = calloc((size_t)w * (size_t)h, 4); p->cw = w; p->ch = h; if (!p->copy) return false;
    const int x0 = MAX(x, 0), x1 = MIN(x + w, m->w); for (int i = 0; i < h && x0 < x1; i++) { if (y + i < 0 || y + i >= m->h) continue; u32 *d = p->copy + (size_t)i * (size_t)w + (x0 - x); row_get(m->fmt, img_line(m, y + i), x0, x1 - x0, m->pal, d); if (p->adj) { u32 was = 0, now = adjust(p->adj, 0); for (int k = 0; k < x1 - x0; k++) { if (d[k] != was) was = d[k], now = adjust(p->adj, was); d[k] = now; } } }
    return true;
}
static bool paint_brush(Paint *p, const Brush *b, const Mat *dev, const Gfx *g) { // dev: hệ của cọ -> điểm ảnh, đã kể nửa điểm lệch
    *p = (Paint){ .b = b, .last = 0 }; const Mat m = mul(b->x, *dev);
    if (b->kind == 0) { p->solid = true; p->color = b->color; return true; }
    if (b->kind == 1) { p->ox = g->s.ox; p->oy = g->s.oy; return true; }
    if (!invert(m, &p->inv)) { p->solid = true; p->color = b->kind == 4 ? b->c2[0] : 0; return true; }
    if (b->kind == 2) { p->adj = pick_adjust(b->attr, 1); p->soft = !(m_plain(&m) && fabsf(m.m[0] - 1) < 1e-4f && fabsf(m.m[3] - 1) < 1e-4f && fabs(m.m[4] - dev->m[4] - round(m.m[4] - dev->m[4])) < 1e-3); return b->img && paint_copy(p, b->img, 0, 0, b->img->w, b->img->h); }
    if (!(p->lut = malloc(1025 * 4))) return false;
    for (int i = 0; i <= 1024; i++) { const double t = i / 1024., f = blend_at(&b->blend, t); p->lut[i] = b->blend.col ? color_at(&b->blend, t) : b->kind == 4 ? b->gamma ? mix_gamma(b->c2[0], b->c2[1], f) : mix(b->c2[0], b->c2[1], f) : (u32)(f < 0 ? 0 : f > 1 ? 65535 : f * 65535); }
    if (b->kind == 3) { flatten(b->path, &ident, MAX(.1 / MAX(m_size(&m), 1e-3), 1e-3), &p->poly); p->c = (V2){ b->center.x, b->center.y }; p->fx = MIN((b->fx + b->fy) / 2, .9999); if (p->poly.rings > 1) p->poly.n = p->poly.end[0]; }
    return true;
}
static u32 surround(const Paint *p, int i, double t) { // màu ở mép, giữa đỉnh i và đỉnh kế; các điểm phẳng hoá được rải đều theo số màu
    const Brush *b = p->b; if (!b->surr || !b->nsurr) return 0xffffffff; if (b->nsurr == 1) return b->surr[0];
    const double k = b->path->n == p->poly.n ? i + t : (i + t) * b->nsurr / p->poly.n; const int a = (int)k, n = b->nsurr; return mix(b->surr[MIN(a, n - 1)], b->surr[a + 1 < n ? a + 1 : b->path->n == p->poly.n && n < p->poly.n ? n - 1 : 0], k - a > 1 ? 1 : k - a);
}
static void paint_row(Paint *p, int x, int y, int n, u32 *o) {
    if (p->solid) { for (int i = 0; i < n; i++) o[i] = p->color; return; }
    const Brush *b = p->b;
    if (p->im) { // ảnh: (u, v) là toạ độ trong vùng nguồn, tâm điểm ảnh dest ở +.5
        V2 q = at(&p->inv, x + .5, y + .5); const double du = p->inv.m[0], dv = p->inv.m[1]; const int w = p->cw, h = p->ch; const double lift = p->half ? -.5 : 0;
        for (int i = 0; i < n; i++, q.x += du, q.y += dv) {
            const double u = q.x + (p->soft ? lift : p->half ? 0 : .5), v = q.y + (p->soft ? lift : p->half ? 0 : .5); int a = (int)floor(u + 1e-6), c = (int)floor(v + 1e-6);
            if (!p->soft) { a = a < 0 ? 0 : a >= w ? w - 1 : a; c = c < 0 ? 0 : c >= h ? h - 1 : c; o[i] = p->copy[(size_t)c * (size_t)w + (size_t)a]; continue; }
            const float fx = (float)(u - a), fy = (float)(v - c); const int a1 = MAX(MIN(a + 1, w - 1), 0), c1 = MAX(MIN(c + 1, h - 1), 0); a = a < 0 ? 0 : a >= w ? w - 1 : a; c = c < 0 ? 0 : c >= h ? h - 1 : c;
            const u32 *r0 = p->copy + (size_t)c * (size_t)w, *r1 = p->copy + (size_t)c1 * (size_t)w; o[i] = fx < 1e-3f && fy < 1e-3f ? r0[a] : mix4(r0[a], r0[a1], r1[a], r1[a1], MAX(fx, 0), MAX(fy, 0));
        }
        return;
    }
    if (b->kind == 1) { const u8 r = hatch_row(b->hatch, (y - p->oy) & 7); for (int i = 0; i < n; i++) o[i] = r >> (7 - ((x + i - p->ox) & 7)) & 1 ? b->fore : b->back; return; }
    V2 q = at(&p->inv, x + .5, y + .5); const double du = p->inv.m[0], dv = p->inv.m[1];
    if (b->kind == 2) {
        const int w = p->cw, h = p->ch; const bool fx = b->wrap & 1 && b->wrap < 4, fy = b->wrap & 2 && b->wrap < 4;
        for (int i = 0; i < n; i++, q.x += du, q.y += dv) {
            if (!p->soft) { const int a = (int)floor(q.x + 1e-4), c = (int)floor(q.y + 1e-4); if (b->wrap == 4 && (a < 0 || c < 0 || a >= w || c >= h)) { o[i] = 0; continue; } o[i] = p->copy[(size_t)wrap_at(c, h, fy) * (size_t)w + (size_t)wrap_at(a, w, fx)]; continue; }
            const double u = q.x - .5, v = q.y - .5; const int a = (int)floor(u), c = (int)floor(v); if (b->wrap == 4 && (a < -1 || c < -1 || a >= w || c >= h)) { o[i] = 0; continue; }
#define TX(X, Y) (b->wrap == 4 && ((X) < 0 || (Y) < 0 || (X) >= w || (Y) >= h) ? 0 : p->copy[(size_t)wrap_at(Y, h, fy) * (size_t)w + (size_t)wrap_at(X, w, fx)])
            o[i] = mix4(TX(a, c), TX(a + 1, c), TX(a, c + 1), TX(a + 1, c + 1), (float)(u - a), (float)(v - c));
#undef TX
        }
        return;
    }
    if (b->kind == 4) {
        double t = b->la * q.x + b->lb * q.y + b->lc; const double dt = b->la * du + b->lb * dv; const bool flip = b->wrap == 1 || b->wrap == 3;
        for (int i = 0; i < n; i++, t += dt) { double f = t - floor(t); if (flip && (i64)floor(t) & 1) f = 1 - f; o[i] = p->lut[(int)(f * 1024 + .5)]; }
        return;
    }
    const Poly *g = &p->poly; for (int i = 0; i < n; i++, q.x += du, q.y += dv) { // dốc theo đường: tìm tam giác (tâm, đỉnh i, đỉnh i+1) chứa điểm
        const double X = q.x - p->c.x, Y = q.y - p->c.y; o[i] = 0;
        for (int k = 0; k < g->n; k++) {
            const int j = (p->last + k) % g->n; const V2 a = { g->p[j].x - p->c.x, g->p[j].y - p->c.y }, e = { g->p[(j + 1) % g->n].x - p->c.x, g->p[(j + 1) % g->n].y - p->c.y }; const double d = a.x * e.y - a.y * e.x; if (fabs(d) < 1e-12) continue;
            const double u = (X * e.y - Y * e.x) / d, v = (a.x * Y - a.y * X) / d, s = u + v; if (u < -1e-9 || v < -1e-9) continue;
            p->last = j; if (s > 1 + 1e-6) break;
            double t = (1 - s) / (1 - p->fx); t = t < 0 ? 0 : t > 1 ? 1 : t; const u32 l = p->lut[(int)(t * 1024 + .5)]; o[i] = b->blend.col ? l : mix(surround(p, j, s > 1e-9 ? v / s : 0), b->ccol, l / 65535.); break;
        }
    }
}

// ======== pha vào đích ========
static double unit_px(const Gfx *g, int unit, bool y) { const double d = y ? g->dy : g->dx; switch (unit) { case 3: return d / 72; case 4: return d; case 5: return d / 300; case 6: return d / 25.4; default: return 1; } }
static Mat device(const Gfx *g) { const double k = g->s.unit == 2 || g->s.unit == 0 ? 1 : 1; (void)k; Mat m = mul(g->s.world, m_scale(unit_px(g, g->s.unit, false) * g->s.scale, unit_px(g, g->s.unit, true) * g->s.scale)); return mul(m, g->s.base); }
static bool offset_half(const Gfx *g) { return g->s.offset == 2 || g->s.offset == 4; }
static Mat device_mid(const Gfx *g) { const Mat m = device(g); return offset_half(g) ? m : mul(m, m_move(.5, .5)); } // tâm điểm ảnh nằm ở toạ độ nguyên, trừ khi chọn Half
static bool smooth(const Gfx *g) { return g->s.smooth == 2 || g->s.smooth == 4 || g->s.smooth == 5; }
static Rect target_box(const Gfx *g) { Rect r = { 0, 0, 0, 0 }; if (g->rec) r = (Rect){ -16384, -16384, 16384, 16384 }; else if (g->img) r = (Rect){ 0, 0, g->img->w, g->img->h }; else gdi_dc_box(g->hdc, &r); if (g->s.clipped) r = rect_and(r, rgn_box(&g->s.clip)); if (g->s.lim) r = rect_and(r, rgn_box(&g->s.limit)); return r; }
typedef struct { const Gfx *g; Paint *p; const Mask *m; u32 *tmp; bool copy, dc; } Emit;
static void emit_row(void *who, int x, int y, int n, u32 *px) { // px: ARGB không nhân của ảnh, hoặc điểm nhân sẵn của DC
    const Emit *e = who;
    while (n > 0) {
        const int k = MIN(n, 4096); const u8 *cov = e->m->px ? e->m->px + (size_t)(y - e->m->box.t) * (size_t)(e->m->box.r - e->m->box.l) + (x - e->m->box.l) : NULL; int a = 0, b = k;
        if (cov) { while (a < b && !cov[a]) a++; while (b > a && !cov[b - 1]) b--; }
        if (a < b) {
            paint_row(e->p, x + a, y, b - a, e->tmp + a);
            for (int i = a; i < b; i++) {
                const u32 s = e->tmp[i], c = cov ? cov[i] : 255; if (!c) continue;
                if (e->dc) {
                    const u32 d = px[i], sa = e->copy ? s >> 24 : (s >> 24) * c / 255; if (!sa && !e->copy) continue;
                    const u32 q = premul(e->copy ? s : (s & 0xffffff) | sa << 24), k2 = e->copy ? 255 - c : 255 - sa; u32 o = 0;
                    for (int z = 0; z < 32; z += 8) { const u32 v = (e->copy ? (q >> z & 255) * c / 255 : q >> z & 255) + ((d >> z & 255) * k2 + 127) / 255; o |= MIN(v, 255u) << z; }
                    px[i] = e->g->window ? (o & 0xffffff) | (d & 0xff000000) : o; continue;
                }
                if (e->copy) { if (c == 255) px[i] = s; else { const u32 q = premul(s), d = premul(px[i]); u32 o = 0; for (int z = 0; z < 32; z += 8) o |= ((q >> z & 255) * c + (d >> z & 255) * (255 - c) + 127) / 255 << z; px[i] = unmul(o); } continue; }
                const u32 sa = ((s >> 24) * c + 127) / 255; if (!sa) continue; if (sa == 255) { px[i] = s; continue; }
                const u32 d = px[i], da = d >> 24, oa = sa * 255 + da * (255 - sa); // nhân 255
                u32 o = ((oa + 127) / 255) << 24; for (int z = 0; z < 24; z += 8) o |= (((s >> z & 255) * sa * 255 + (d >> z & 255) * da * (255 - sa) + oa / 2) / oa) << z;
                px[i] = o;
            }
        }
        x += k; px += k; n -= k;
    }
}
static bool rec_put(Rec *k, const void *d, size_t n) { if (k->n + n > k->cap) { const size_t cap = MAX(k->cap * 2, k->n + n + 4096); u8 *q = realloc(k->p, cap); if (!q) return false; k->p = q; k->cap = cap; } memcpy(k->p + k->n, d, n); k->n += n; return true; }
static u64 rec_blend(Rec *k, Rect q, int w, int h, const u32 *px) { // EMR_ALPHABLEND: ảnh w x h (nhân sẵn alpha, hàng trên trước) kéo vào khung q
    const u32 bits = (u32)w * (u32)h * 4; u32 r[27 + 10] = { 114, 148 + bits, (u32)q.l, (u32)q.t, (u32)(q.r - 1), (u32)(q.b - 1), (u32)q.l, (u32)q.t, (u32)(q.r - q.l), (u32)(q.b - q.t), 0x01ff0000, 0, 0, 0x3f800000, 0, 0, 0x3f800000, 0, 0, 0xffffff, 0, 108, 40, 148, bits, (u32)w, (u32)h, 40, (u32)w, (u32)h, 1 | 32u << 16, 0, bits };
    if (!rec_put(k, r, sizeof r)) return NoMemory; for (int y = h; y--;) if (!rec_put(k, px + (size_t)y * (size_t)w, (size_t)w * 4)) return NoMemory;
    k->box = k->drawn ? (Rect){ MIN(k->box.l, q.l), MIN(k->box.t, q.t), MAX(k->box.r, q.r), MAX(k->box.b, q.b) } : q; k->drawn = true; k->count++; return Ok;
}
static u64 emit(Gfx *g, const Mask *m, Paint *p) {
    u32 *tmp = malloc(4096 * 4), *row = g->img ? malloc((size_t)g->img->w * 4 + 4) : NULL; Emit e = { g, p, m, tmp, g->s.comp == 1, !g->img }; const Rect one = m->box; const Rect *r = &one; int n = 1; if (!tmp || (g->img && !row)) { free(tmp); free(row); return NoMemory; }
    Rgn both = { 0 }; if (g->s.clipped) r = g->s.clip.r, n = g->s.clip.n; if (g->s.lim) { rgn_copy(&both, &g->s.limit); if (g->s.clipped) rgn_and(&both, &g->s.clip); r = both.r; n = both.n; }
    if (g->rec) { // vẽ vào metafile: mỗi lần tô thành một bản ghi ảnh có alpha, tô đặc nguyên chữ nhật thì chỉ cần ảnh 1x1
        u64 e_ = Ok; for (int i = 0; !e_ && i < n; i++) {
            const Rect q = rect_and(r[i], m->box); const int w = q.r - q.l, h = q.b - q.t; if (rect_empty(q)) continue; bool flat = p->solid;
            for (int y = q.t; flat && m->px && y < q.b; y++) { const u8 *c = m->px + (size_t)(y - m->box.t) * (size_t)(m->box.r - m->box.l) + (q.l - m->box.l); for (int x = 0; flat && x < w; x++) flat = c[x] == 255; }
            if (flat) { const u32 v = premul(p->color); if (v) e_ = rec_blend(g->rec->rec, q, 1, 1, &v); continue; }
            u32 *px = (i64)w * h <= 1 << 26 ? calloc((size_t)w * (size_t)h, 4) : NULL; if (!px) { e_ = NoMemory; break; } for (int y = 0; y < h; y++) emit_row(&e, q.l, q.t + y, w, px + (size_t)y * (size_t)w); e_ = rec_blend(g->rec->rec, q, w, h, px); free(px);
        }
        rgn_free(&both); free(tmp); free(row); return e_;
    }
    for (int i = 0; i < n; i++) {
        const Rect q = rect_and(r[i], m->box); if (rect_empty(q)) continue;
        if (!g->img) { gdi_paint_rows(g->hdc, q, emit_row, &e); continue; }
        Img *t = g->img; for (int y = q.t; y < q.b; y++) { u8 *l = img_line(t, y); if (t->fmt == F32ARGB) { emit_row(&e, q.l, y, q.r - q.l, (u32 *)(void *)l + q.l); continue; } row_get(t->fmt, l, q.l, q.r - q.l, t->pal, row); emit_row(&e, q.l, y, q.r - q.l, row); row_put(t->fmt, l, q.l, q.r - q.l, t->pal, t->npal, row); }
    }
    rgn_free(&both); free(tmp); free(row); return Ok;
}
static u64 fill_poly(Gfx *g, const Poly *q, bool winding, bool aa, const Brush *b, const Mat *bm) {
    Mask m; if (!raster(q, winding, aa, target_box(g), &m)) return Ok;
    Paint p; u64 r = paint_brush(&p, b, bm, g) ? emit(g, &m, &p) : NoMemory; paint_done(&p); free(m.px); return r;
}
static u64 fill_path(Gfx *g, const Brush *b, const Path *p) { const Mat m = device_mid(g); Poly q = { 0 }; flatten(p, &m, .1, &q); const u64 r = fill_poly(g, &q, p->fill == 1, smooth(g), b, &m); poly_free(&q); return r; }
static double pen_width(const Gfx *g, const Pen *p, const Mat *m) { // theo đơn vị thế giới, không mảnh hơn một điểm ảnh
    double w = p->width; const double k = m_size(m); if (p->unit == 0) {} else if (p->unit != 0) { const Mat wm = g->s.world; const double page = unit_px(g, g->s.unit, false) * g->s.scale, ws = m_size(&wm); w = w * unit_px(g, p->unit, false) / MAX(page * MAX(ws, 1e-9), 1e-9); } if (k > 0 && w * k < 1) w = 1 / k; return w;
}
static void thin_run(Mask *m, V2 a, V2 b, bool last) { // DDA một điểm, có cả điểm cuối
    const int x0 = (int)floor(a.x), y0 = (int)floor(a.y), x1 = (int)floor(b.x), y1 = (int)floor(b.y), n = MAX(abs(x1 - x0), abs(y1 - y0)), w = m->box.r - m->box.l; if (n > 200000) return;
    for (int i = 0; i <= n; i++) { if (i == n && n && !last) break; const int x = n ? x0 + (int)floor((double)(x1 - x0) * i / n + .5) : x0, y = n ? y0 + (int)floor((double)(y1 - y0) * i / n + .5) : y0; if (rect_has(m->box, x, y)) m->px[(size_t)(y - m->box.t) * (size_t)w + (size_t)(x - m->box.l)] = 255; }
}
static u64 draw_path(Gfx *g, const Pen *p, const Path *path) {
    if (!path->n) return Ok;
    for (int i = 0; i < path->n; i++) if (!(fabsf(path->p[i].x) < 1e9f && fabsf(path->p[i].y) < 1e9f)) return Ok; // GDI+ không vẽ gì khi toạ độ tràn (ví dụ độ căng vô lí)
    const Mat m = device_mid(g); const double w = pen_width(g, p, &m), px = w * m_size(&m); Poly q = { 0 }; u64 r = Ok;
    if (!smooth(g) && px < 1.5) { // nét một điểm ảnh, không khử răng cưa
        stroke_path(path, p, &m, w, &q, true); double b[4]; Mask k = { { 0, 0, 0, 0 }, NULL };
        if (poly_box(&q, b)) { k.box = rect_and((Rect){ (int)floor(b[0]), (int)floor(b[1]), (int)floor(b[2]) + 1, (int)floor(b[3]) + 1 }, target_box(g)); if (!rect_empty(k.box) && (k.px = calloc((size_t)(k.box.r - k.box.l), (size_t)(k.box.b - k.box.t)))) { for (int i = 0, from = 0; i < q.rings; from = q.end[i++]) for (int j = from; j < q.end[i]; j++) { const bool end = j + 1 == q.end[i]; if (end && !q.shut[i] && j > from) break; thin_run(&k, q.p[j], q.p[end ? from : j + 1], true); } Paint t; if (paint_brush(&t, p->b, &m, g)) r = emit(g, &k, &t); paint_done(&t); } }
        free(k.px); poly_free(&q); return r;
    }
    stroke_path(path, p, &m, w, &q, false); r = fill_poly(g, &q, true, smooth(g), p->b, &m); poly_free(&q); return r;
}

// ======== vùng ========
static Node *node_new(int op) { Node *n = zalloc(sizeof *n); if (n) n->op = op; return n; }
static void node_free(Node *n) { if (!n) return; node_free(n->a); node_free(n->b); path_free(n->path); free(n); }
static Node *node_dup(const Node *s) { if (!s) return NULL; Node *n = malloc(sizeof *n); if (!n) return NULL; *n = *s; n->a = node_dup(s->a); n->b = node_dup(s->b); n->path = s->path ? path_dup(s->path) : NULL; return n; }
static void node_map(Node *n, const Mat *m) { if (!n) return; node_map(n->a, m); node_map(n->b, m); if (n->op == 2) { if (m_plain(m)) { const V2 a = at(m, n->r.x, n->r.y), b = at(m, n->r.x + n->r.w, n->r.y + n->r.h); n->r = (RF){ (float)MIN(a.x, b.x), (float)MIN(a.y, b.y), (float)fabs(b.x - a.x), (float)fabs(b.y - a.y) }; } else { n->path = path_new(0); if (n->path) path_rect(n->path, n->r.x, n->r.y, n->r.w, n->r.h); n->op = 3; } } if (n->op == 3 && n->path) for (int i = 0; i < n->path->n; i++) { const V2 v = at(m, n->path->p[i].x, n->path->p[i].y); n->path->p[i] = (PF){ (float)v.x, (float)v.y }; } }
enum { BIG = 0x400000 };
static const Rect all_plane = { -BIG, -BIG, BIG, BIG };
static void rgn_mix(Rgn *a, const Rgn *b, int mode) { // CombineMode: 0 thay, 1 giao, 2 hợp, 3 lẻ, 4 trừ, 5 phần bù
    Rgn t = { 0 };
    switch (mode) { case 0: rgn_copy(a, b); break; case 1: rgn_and(a, b); break; case 2: rgn_or(a, b); break; case 4: rgn_sub(a, b); break; case 3: rgn_copy(&t, b); rgn_sub(&t, a); rgn_sub(a, b); rgn_or(a, &t); break; default: rgn_copy(&t, b); rgn_sub(&t, a); rgn_copy(a, &t); break; }
    rgn_free(&t);
}
static void path_rgn(const Path *p, const Mat *m, Rgn *o) { Poly q = { 0 }; flatten(p, m, .1, &q); int *n = malloc((size_t)q.rings * sizeof(int) + 4); for (int i = 0; n && i < q.rings; i++) n[i] = q.end[i] - (i ? q.end[i - 1] : 0); if (n && q.rings) gdi_poly_rgn(&q.p[0].x, n, q.rings, p->fill == 1, o); free(n); poly_free(&q); }
static void node_rgn(const Node *n, const Mat *m, Rgn *o) {
    o->n = 0; if (!n || n->op == 1) return;
    if (n->op == 0) { rgn_set(o, all_plane); return; }
    if (n->op == 2 && m_plain(m)) { const V2 a = at(m, n->r.x, n->r.y), b = at(m, n->r.x + n->r.w, n->r.y + n->r.h); const Rect r = { (int)ceil(MAX(MIN(a.x, b.x), -BIG) - .5), (int)ceil(MAX(MIN(a.y, b.y), -BIG) - .5), (int)ceil(MIN(MAX(a.x, b.x), BIG) - .5), (int)ceil(MIN(MAX(a.y, b.y), BIG) - .5) }; if (!rect_empty(r)) rgn_set(o, r); return; }
    if (n->op == 2) { Path *p = path_new(0); if (p) path_rect(p, n->r.x, n->r.y, n->r.w, n->r.h), path_rgn(p, m, o); path_free(p); return; }
    if (n->op == 3) { if (n->path) path_rgn(n->path, m, o); return; }
    Rgn b = { 0 }; node_rgn(n->a, m, o); node_rgn(n->b, m, &b); rgn_mix(o, &b, n->op - 10); rgn_free(&b);
}
static void region_join(Region *r, Node *n, int mode) { if (!mode) { node_free(r->n); r->n = n; return; } if (mode == 1 && r->n->op == 0) { node_free(r->n); r->n = n; return; } Node *k = node_new(10 + mode); if (!k) { node_free(n); return; } k->a = r->n; k->b = n; r->n = k; }
static Node *node_from_rgn(const Rgn *g, const Mat *m) { if (!g->n) return node_new(1); Node *n; if (g->n == 1) { n = node_new(2); if (n) n->r = (RF){ (float)g->r[0].l, (float)g->r[0].t, (float)(g->r[0].r - g->r[0].l), (float)(g->r[0].b - g->r[0].t) }; } else { n = node_new(3); if (n && (n->path = path_new(1))) for (int i = 0; i < g->n; i++) path_rect(n->path, g->r[i].l, g->r[i].t, g->r[i].r - g->r[i].l, g->r[i].b - g->r[i].t); } if (n && m) node_map(n, m); return n; }
static bool rgn_hit(const Rgn *g, double x, double y) { for (int i = 0; i < g->n; i++) if (x >= g->r[i].l && x < g->r[i].r && y >= g->r[i].t && y < g->r[i].b) return true; return false; }
static bool rgn_same(const Rgn *a, const Rgn *b) { return a->n == b->n && !memcmp(a->r, b->r, (size_t)a->n * sizeof(Rect)); }
static void clip_mix(Gfx *g, const Rgn *b, int mode) { Rgn a = { 0 }; if (g->s.clipped) rgn_copy(&a, &g->s.clip); else rgn_set(&a, all_plane); rgn_mix(&a, b, mode); rgn_copy(&g->s.clip, &a); g->s.clipped = !(a.n == 1 && a.r[0].l <= -BIG && a.r[0].t <= -BIG && a.r[0].r >= BIG && a.r[0].b >= BIG); rgn_free(&a); }
static u64 clip_node(Gfx *g, const Node *n, int mode) { if (mode < 0 || mode > 5) return BadParam; const Mat m = device(g); Rgn b = { 0 }; node_rgn(n, &m, &b); clip_mix(g, &b, mode); rgn_free(&b); return Ok; }

// ======== API: khởi động ========
G(Alloc) { return (u64)proc_alloc(arg(c, 0), true); }
G(Free) { if (arg(c, 0)) proc_free(P(void, 0)); return Ok; }
G(plusStartup) { // (token*, {phiên bản, gỡ lỗi, không luồng nền, không codec ngoài}, {hook, unhook})
    const u32 *in = P(u32, 1); if (!arg(c, 0) || !in) return BadParam; if (in[0] < 1 || in[0] > 3) return BadVersion;
    if (in[4] && P(u64, 2)) {
        // Data pointer conversion alone leaves a 64-bit API stub in WOW32.
        // Publish callable x86 entry points before narrowing the output struct.
        static const char *const hooks[] = {"GdiplusNotificationHook", "GdiplusNotificationUnhook"};
        for (unsigned i=0; i<2; i++) {
            u64 at=api_address("gdiplus",hooks[i]);
            extern u32 wow_stub_named(const char *,const char *,u64);
            P(u64,2)[i]=wow_on ? wow_stub_named("gdiplus.dll",hooks[i],at) : at;
        }
    }
    static _Atomic u64 n; *P(u64, 0) = 0x56470000 + atomic_fetch_add(&n, 1) + 1; return Ok;
}
G(plusShutdown) { return Ok; }
G(plusNotificationHook) { OUT(u64, 0, 1); }
G(plusNotificationUnhook) { return Ok; }
G(nyi) { return NotImpl; }

// ======== ma trận ========
#define MAT(i) P(Mat, i)
G(CreateMatrix) { NEED(arg(c, 0)); Mat *m = malloc(sizeof *m); if (!m) return NoMemory; *m = ident; *P(Mat *, 0) = m; return Ok; }
G(CreateMatrix2) { NEED(arg(c, 6)); Mat *m = malloc(sizeof *m); if (!m) return NoMemory; for (int i = 0; i < 6; i++) m->m[i] = argf(c, i); *P(Mat *, 6) = m; return Ok; }
static PF *points(u64 p, int n, bool ints) { if (!p || n <= 0 || n > 1 << 24) return NULL; PF *o = malloc((size_t)n * sizeof *o); if (!o) return NULL; if (ints) for (int i = 0; i < n; i++) o[i] = (PF){ (float)((i32 *)p)[i * 2], (float)((i32 *)p)[i * 2 + 1] }; else memcpy(o, (void *)p, (size_t)n * sizeof *o); return o; }
static RF rect_at(u64 p, int i, bool ints) { if (!ints) return ((RF *)p)[i]; const i32 *r = (i32 *)p + i * 4; return (RF){ (float)r[0], (float)r[1], (float)r[2], (float)r[3] }; }
static void rect_put(u64 p, int i, RF r, bool ints) { if (!ints) { ((RF *)p)[i] = r; return; } i32 *o = (i32 *)p + i * 4; o[0] = (i32)floorf(r.x); o[1] = (i32)floorf(r.y); o[2] = (i32)ceilf(r.x + r.w) - o[0]; o[3] = (i32)ceilf(r.y + r.h) - o[1]; }
static bool mat_para(RF r, const PF *q, Mat *m) { if (r.w == 0 || r.h == 0) return false; const Mat a = { { (q[1].x - q[0].x) / r.w, (q[1].y - q[0].y) / r.w, (q[2].x - q[0].x) / r.h, (q[2].y - q[0].y) / r.h, q[0].x, q[0].y } }; *m = mul(m_move(-r.x, -r.y), a); return true; } // chữ nhật -> hình bình hành (trên trái, trên phải, dưới trái)
GI(CreateMatrix3) { NEED(arg(c, 0), arg(c, 1), arg(c, 2)); PF *q = points(arg(c, 1), 3, ints); Mat *m = malloc(sizeof *m); if (!q || !m || !mat_para(rect_at(arg(c, 0), 0, ints), q, m)) { free(q); free(m); return BadParam; } free(q); *P(Mat *, 2) = m; return Ok; }
G(CloneMatrix) { NEED(arg(c, 0), arg(c, 1)); Mat *m = malloc(sizeof *m); if (!m) return NoMemory; *m = *MAT(0); *P(Mat *, 1) = m; return Ok; }
G(DeleteMatrix) { NEED(arg(c, 0)); free(P(void, 0)); return Ok; }
G(SetMatrixElements) { NEED(arg(c, 0)); for (int i = 0; i < 6; i++) MAT(0)->m[i] = argf(c, i + 1); return Ok; }
#define ORDER(i) do { if (U32(i) > 1) return BadParam; } while (0) // MatrixOrder: 0 trước, 1 sau
G(MultiplyMatrix) { NEED(arg(c, 0), arg(c, 1)); ORDER(2); combine(MAT(0), *MAT(1), U32(2)); return Ok; }
G(TranslateMatrix) { NEED(arg(c, 0)); ORDER(3); combine(MAT(0), m_move(R(1), R(2)), U32(3)); return Ok; }
G(ScaleMatrix) { NEED(arg(c, 0)); ORDER(3); combine(MAT(0), m_scale(R(1), R(2)), U32(3)); return Ok; }
G(RotateMatrix) { NEED(arg(c, 0)); ORDER(2); combine(MAT(0), m_turn(R(1)), U32(2)); return Ok; }
G(ShearMatrix) { NEED(arg(c, 0)); ORDER(3); combine(MAT(0), (Mat){ { 1, argf(c, 2), argf(c, 1), 1, 0, 0 } }, U32(3)); return Ok; }
G(InvertMatrix) { NEED(arg(c, 0)); Mat m; if (!invert(*MAT(0), &m)) return BadParam; *MAT(0) = m; return Ok; }
static u64 map_points(const Mat *m, u64 p, int n, bool ints, bool vec) { if (!m || !p || n <= 0) return BadParam; Mat k = *m; if (vec) k.m[4] = k.m[5] = 0; for (int i = 0; i < n; i++) if (ints) { i32 *q = (i32 *)p + i * 2; const V2 v = at(&k, q[0], q[1]); q[0] = (i32)lround(v.x); q[1] = (i32)lround(v.y); } else { PF *q = (PF *)p + i; const V2 v = at(&k, q->x, q->y); *q = (PF){ (float)v.x, (float)v.y }; } return Ok; }
GI(TransformMatrixPoints) { return map_points(MAT(0), arg(c, 1), I32(2), ints, false); }
GI(VectorTransformMatrixPoints) { return map_points(MAT(0), arg(c, 1), I32(2), ints, true); }
G(GetMatrixElements) { NEED(arg(c, 0), arg(c, 1)); memcpy(P(void, 1), P(void, 0), sizeof(Mat)); return Ok; }
G(IsMatrixInvertible) { NEED(arg(c, 0)); Mat m; OUT(i32, 1, invert(*MAT(0), &m)); }
G(IsMatrixIdentity) { NEED(arg(c, 0)); bool same = true; for (int i = 0; i < 6; i++) same &= fabsf(MAT(0)->m[i] - ident.m[i]) < 0x1p-11f; /* sai số GDI+ chấp nhận */ OUT(i32, 1, same); }
G(IsMatrixEqual) { NEED(arg(c, 0), arg(c, 1)); OUT(i32, 2, !memcmp(P(void, 0), P(void, 1), sizeof(Mat))); }

// ======== đường ========
#define PATH(i) P(Path, i)
G(CreatePath) { NEED(arg(c, 1)); return (*P(Path *, 1) = path_new(I32(0))) ? Ok : NoMemory; }
GI(CreatePath2) { NEED(arg(c, 0), arg(c, 1), arg(c, 4)); const int n = I32(2); PF *q = points(arg(c, 0), n, ints); Path *p = path_new(I32(3)); if (!q || !p || !path_room(p, n)) { free(q); path_free(p); return n > 0 ? NoMemory : BadParam; } memcpy(p->p, q, (size_t)n * sizeof *q); memcpy(p->t, P(void, 1), (size_t)n); p->n = n; p->t[0] &= 0xf8; p->fresh = p->t[n - 1] >> 7; free(q); *P(Path *, 4) = p; return Ok; }
G(ClonePath) { NEED(arg(c, 0), arg(c, 1)); return (*P(Path *, 1) = path_dup(PATH(0))) ? Ok : NoMemory; }
G(DeletePath) { NEED(arg(c, 0)); path_free(PATH(0)); return Ok; }
G(ResetPath) { NEED(arg(c, 0)); path_wipe(PATH(0)); return Ok; }
G(GetPointCount) { NEED(arg(c, 0)); OUT(i32, 1, PATH(0)->n); }
G(GetPathTypes) { NEED(arg(c, 0), arg(c, 1)); if (I32(2) < PATH(0)->n) return SmallBuffer; memcpy(P(void, 1), PATH(0)->t, (size_t)PATH(0)->n); return Ok; }
GI(GetPathPoints) { NEED(arg(c, 0), arg(c, 1)); const Path *p = PATH(0); if (I32(2) < p->n) return SmallBuffer; for (int i = 0; i < p->n; i++) if (ints) P(i32, 1)[i * 2] = (i32)lroundf(p->p[i].x), P(i32, 1)[i * 2 + 1] = (i32)lroundf(p->p[i].y); else P(PF, 1)[i] = p->p[i]; return Ok; }
G(GetPathFillMode) { NEED(arg(c, 0)); OUT(i32, 1, PATH(0)->fill); }
G(SetPathFillMode) { NEED(arg(c, 0)); PATH(0)->fill = I32(1); return Ok; }
G(GetPathData) { NEED(arg(c, 0), arg(c, 1)); struct { i32 n, pad; PF *p; u8 *t; } *d = P(void, 1); const Path *p = PATH(0); if (d->n < p->n) return SmallBuffer; d->n = p->n; memcpy(d->p, p->p, (size_t)p->n * sizeof(PF)); memcpy(d->t, p->t, (size_t)p->n); return Ok; }
G(StartPathFigure) { NEED(arg(c, 0)); PATH(0)->fresh = true; return Ok; }
G(ClosePathFigure) { NEED(arg(c, 0)); if (PATH(0)->n) path_close(PATH(0)); return Ok; }
G(ClosePathFigures) { NEED(arg(c, 0)); Path *p = PATH(0); for (int i = 1; i <= p->n; i++) if (i == p->n || !(p->t[i] & 7)) p->t[i - 1] |= 0x80; p->fresh = true; return Ok; }
G(SetPathMarker) { NEED(arg(c, 0)); if (PATH(0)->n) PATH(0)->t[PATH(0)->n - 1] |= 0x20; return Ok; }
G(ClearPathMarkers) { NEED(arg(c, 0)); for (int i = 0; i < PATH(0)->n; i++) PATH(0)->t[i] &= (u8)~0x20; return Ok; }
G(ReversePath) {
    NEED(arg(c, 0)); Path *p = PATH(0), *o = path_new(p->fill); if (!o || !path_room(o, p->n)) { path_free(o); return NoMemory; }
    for (int end = p->n; end > 0;) { int s = end - 1; while (s > 0 && p->t[s] & 7) s--; const bool shut = p->t[end - 1] & 0x80; for (int i = end; i-- > s;) { o->p[o->n] = p->p[i]; o->t[o->n++] = i == end - 1 ? 0 : p->t[i + 1] & 7; } if (shut) o->t[o->n - 1] |= 0x80; end = s; }
    for (int i = 0; i + 1 < p->n; i++) if (p->t[i] & 0x20) o->t[p->n - 2 - i] |= 0x20; // dấu nằm giữa hai điểm, đảo xong vẫn giữa hai điểm ấy
    free(p->p); free(p->t); const int f = p->fill; *p = *o; p->fill = f; free(o); p->fresh = p->n && p->t[p->n - 1] >> 7; return Ok;
}
G(GetPathLastPoint) { NEED(arg(c, 0), arg(c, 1)); if (!PATH(0)->n) return BadParam; *P(PF, 1) = PATH(0)->p[PATH(0)->n - 1]; return Ok; }
GI(AddPathLine) { NEED(arg(c, 0)); path_to(PATH(0), V(1), V(2)); path_pt(PATH(0), V(3), V(4), 1); return Ok; }
GI(AddPathLine2) { NEED(arg(c, 0)); PF *q = points(arg(c, 1), I32(2), ints); if (!q) return BadParam; path_to(PATH(0), q[0].x, q[0].y); for (int i = 1; i < I32(2); i++) path_pt(PATH(0), q[i].x, q[i].y, 1); free(q); return Ok; }
GI(AddPathArc) { NEED(arg(c, 0)); path_arc(PATH(0), V(1), V(2), V(3), V(4), R(5), R(6)); return Ok; }
GI(AddPathBezier) { NEED(arg(c, 0)); path_to(PATH(0), V(1), V(2)); path_pt(PATH(0), V(3), V(4), 3); path_pt(PATH(0), V(5), V(6), 3); path_pt(PATH(0), V(7), V(8), 3); return Ok; }
static u64 add_beziers(Path *p, u64 pts, int n, bool ints) { PF *q = points(pts, n, ints); if (!q || n % 3 != 1) { free(q); return BadParam; } path_to(p, q[0].x, q[0].y); for (int i = 1; i < n; i++) path_pt(p, q[i].x, q[i].y, 3); free(q); return Ok; }
static u64 add_curve(Path *p, u64 pts, int n, bool ints, int from, int segs, double t, bool closed) { PF *q = points(pts, n, ints); if (!q || n < (closed ? 3 : 2) || from < 0 || segs < 1 || (!closed && from + segs > n - 1)) { free(q); return BadParam; } if (closed) p->fresh = true; path_curve(p, q, n, from, segs, t, closed); free(q); return Ok; }
static u64 add_rects(Path *p, u64 r, int n, bool ints) { if (!r || n < 1) return BadParam; for (int i = 0; i < n; i++) { const RF q = rect_at(r, i, ints); path_rect(p, q.x, q.y, q.w, q.h); } return Ok; }
static u64 add_polygon(Path *p, u64 pts, int n, bool ints, int least) { PF *q = points(pts, n, ints); if (!q || n < least) { free(q); return BadParam; } p->fresh = true; for (int i = 0; i < n; i++) path_pt(p, q[i].x, q[i].y, 1); path_close(p); free(q); return Ok; }
GI(AddPathBeziers) { NEED(arg(c, 0)); return add_beziers(PATH(0), arg(c, 1), I32(2), ints); }
GI(AddPathCurve) { NEED(arg(c, 0)); return add_curve(PATH(0), arg(c, 1), I32(2), ints, 0, I32(2) - 1, .5, false); }
GI(AddPathCurve2) { NEED(arg(c, 0)); return add_curve(PATH(0), arg(c, 1), I32(2), ints, 0, I32(2) - 1, R(3), false); }
GI(AddPathCurve3) { NEED(arg(c, 0)); return add_curve(PATH(0), arg(c, 1), I32(2), ints, I32(3), I32(4), R(5), false); }
GI(AddPathClosedCurve) { NEED(arg(c, 0)); return add_curve(PATH(0), arg(c, 1), I32(2), ints, 0, I32(2), .5, true); }
GI(AddPathClosedCurve2) { NEED(arg(c, 0)); return add_curve(PATH(0), arg(c, 1), I32(2), ints, 0, I32(2), R(3), true); }
GI(AddPathRectangle) { NEED(arg(c, 0)); path_rect(PATH(0), V(1), V(2), V(3), V(4)); return Ok; }
GI(AddPathRectangles) { NEED(arg(c, 0)); return add_rects(PATH(0), arg(c, 1), I32(2), ints); }
GI(AddPathEllipse) { NEED(arg(c, 0)); path_oval(PATH(0), V(1), V(2), V(3), V(4)); return Ok; }
GI(AddPathPie) { NEED(arg(c, 0)); path_pie(PATH(0), V(1), V(2), V(3), V(4), R(5), R(6)); return Ok; }
GI(AddPathPolygon) { NEED(arg(c, 0)); return add_polygon(PATH(0), arg(c, 1), I32(2), ints, 3); }
static void path_append(Path *p, const Path *s, bool join) { if (!path_room(p, s->n)) return; const int k = p->n; const bool can = join && p->n && !p->fresh; memmove(p->p + k, s->p, (size_t)s->n * sizeof(PF)); memmove(p->t + k, s->t, (size_t)s->n); if (can && s->n) p->t[k] = (u8)((p->t[k] & 0xf8) | 1); p->n += s->n; if (s->n) p->fresh = s->fresh; }
G(AddPathPath) { NEED(arg(c, 0), arg(c, 1)); path_append(PATH(0), PATH(1), U32(2)); return Ok; }
static void poly_path(const Poly *q, Path *p) { p->n = 0; p->fresh = true; for (int i = 0, from = 0; i < q->rings; from = q->end[i++]) { p->fresh = true; for (int j = from; j < q->end[i]; j++) path_pt(p, q->p[j].x, q->p[j].y, 1); if (q->shut[i]) path_close(p); } }
G(FlattenPath) { NEED(arg(c, 0)); Poly q = { 0 }; flatten(PATH(0), arg(c, 1) ? MAT(1) : &ident, MAX(R(2), .01), &q); poly_path(&q, PATH(0)); poly_free(&q); return Ok; }
G(WindingModeOutline) { NEED(arg(c, 0)); Poly q = { 0 }; flatten(PATH(0), arg(c, 1) ? MAT(1) : &ident, MAX(R(2), .01), &q); poly_path(&q, PATH(0)); poly_free(&q); return Ok; }
G(WidenPath) { NEED(arg(c, 0), arg(c, 1)); Poly q = { 0 }; if (PATH(0)->n < 2) return NoMemory; stroke_path(PATH(0), P(Pen, 1), arg(c, 2) ? MAT(2) : &ident, MAX(P(Pen, 1)->width, 1), &q, false); poly_path(&q, PATH(0)); /* bút mảnh hơn 1 được tính là 1 */ PATH(0)->fill = 1; poly_free(&q); return Ok; }
G(TransformPath) { NEED(arg(c, 0)); if (!arg(c, 1)) return Ok; Path *p = PATH(0); for (int i = 0; i < p->n; i++) { const V2 v = at(MAT(1), p->p[i].x, p->p[i].y); p->p[i] = (PF){ (float)v.x, (float)v.y }; } return Ok; }
G(WarpPath) { // (đường, ma trận, điểm đích, số, x, y, w, h, kiểu, độ phẳng): 4 điểm là phối cảnh hoặc song tuyến, 3 điểm là hình bình hành
    NEED(arg(c, 0), arg(c, 2)); Path *p = PATH(0); const PF *d = P(PF, 2); const int n = I32(3); const double x = R(4), y = R(5), w = R(6), h = R(7); if (n < 1 || w == 0 || h == 0) return BadParam; if (n < 3) { const int f = p->fill; path_wipe(p); p->fill = f; return Ok; } if (n > 4) return BadParam;
    const V2 a = { d[0].x, d[0].y }, b = { d[1].x, d[1].y }, e = { d[2].x, d[2].y }, f = n == 4 ? (V2){ d[3].x, d[3].y } : (V2){ b.x + e.x - a.x, b.y + e.y - a.y }; Poly q = { 0 }; flatten(p, arg(c, 1) ? MAT(1) : &ident, .1, &q);
    const double dx1 = b.x - f.x, dx2 = e.x - f.x, sx = a.x - b.x + f.x - e.x, dy1 = b.y - f.y, dy2 = e.y - f.y, sy = a.y - b.y + f.y - e.y, det = dx1 * dy2 - dx2 * dy1, g = det ? (sx * dy2 - dx2 * sy) / det : 0, k = det ? (dx1 * sy - sx * dy1) / det : 0;
    for (int i = 0; i < q.n; i++) { const double u = (q.p[i].x - x) / w, v = (q.p[i].y - y) / h; if (U32(8) == 1) q.p[i] = (V2){ (a.x * (1 - u) + b.x * u) * (1 - v) + (e.x * (1 - u) + f.x * u) * v, (a.y * (1 - u) + b.y * u) * (1 - v) + (e.y * (1 - u) + f.y * u) * v }; else { const double z = g * u + k * v + 1; q.p[i] = (V2){ ((b.x - a.x + g * b.x) * u + (e.x - a.x + k * e.x) * v + a.x) / z, ((b.y - a.y + g * b.y) * u + (e.y - a.y + k * e.y) * v + a.y) / z }; } }
    poly_path(&q, p); poly_free(&q); return Ok;
}
GI(GetPathWorldBounds) {
    NEED(arg(c, 0), arg(c, 1)); const Mat *m = arg(c, 2) ? MAT(2) : &ident; Poly q = { 0 }; double b[4]; RF r = { 0, 0, 0, 0 }; const Pen *p = P(Pen, 3);
    if (p) stroke_path(PATH(0), p, m, MAX(p->width, 1), &q, false); else flatten(PATH(0), m, .1, &q);
    if (poly_box(&q, b)) r = (RF){ (float)b[0], (float)b[1], (float)(b[2] - b[0]), (float)(b[3] - b[1]) };
    poly_free(&q); rect_put(arg(c, 1), 0, r, ints); return Ok;
}
static bool poly_has(const Poly *q, bool winding, double x, double y) { int w = 0; for (int i = 0, from = 0; i < q->rings; from = q->end[i++]) for (int j = from; j < q->end[i]; j++) { const V2 a = q->p[j], b = q->p[j + 1 < q->end[i] ? j + 1 : from]; if ((a.y <= y) != (b.y <= y) && a.x + (y - a.y) * (b.x - a.x) / (b.y - a.y) <= x) w += winding ? a.y < b.y ? 1 : -1 : 1; } return winding ? w != 0 : w & 1; }
GI(IsVisiblePathPoint) { // như GDI+: đưa cả đường lẫn điểm sang toạ độ thiết bị, làm tròn tới điểm ảnh rồi mới xét
    NEED(arg(c, 0), arg(c, 4)); const Mat m = arg(c, 3) ? device(P(Gfx, 3)) : ident; const V2 v = at(&m, V(1), V(2)); Rgn g = { 0 }; path_rgn(PATH(0), &m, &g); *P(i32, 4) = rgn_hit(&g, floor(v.x + .5), floor(v.y + .5)); rgn_free(&g); return Ok;
}
GI(IsOutlineVisiblePathPoint) { // cũng xét theo điểm ảnh của thiết bị, tâm điểm ảnh ở toạ độ nguyên như khi vẽ
    NEED(arg(c, 0), arg(c, 3), arg(c, 5)); const Mat m = arg(c, 4) ? device(P(Gfx, 4)) : ident, mid = mul(m, m_move(.5, .5)); const V2 v = at(&m, V(1), V(2)); Poly q = { 0 }; stroke_path(PATH(0), P(Pen, 3), &mid, MAX(P(Pen, 3)->width, 1), &q, false);
    *P(i32, 5) = poly_has(&q, true, floor(v.x + .5) + .5, floor(v.y + .5) + .5); poly_free(&q); return Ok;
}
typedef struct { Path *p; int sub, mark, type; } Iter;
#define ITER P(Iter, 0)
G(CreatePathIter) { NEED(arg(c, 0)); Iter *i = zalloc(sizeof *i); if (!i) return NoMemory; i->p = arg(c, 1) ? path_dup(PATH(1)) : path_new(0); *P(Iter *, 0) = i; return Ok; }
G(DeletePathIter) { NEED(arg(c, 0)); path_free(ITER->p); free(ITER); return Ok; }
static bool next_sub(Iter *i, int *a, int *b) { if (i->sub >= i->p->n) { *a = *b = 0; return false; } *a = i->sub; int e = i->sub + 1; while (e < i->p->n && i->p->t[e] & 7) e++; *b = e - 1; i->sub = i->type = e; return true; }
static bool next_mark(Iter *i, int *a, int *b) { if (i->mark >= i->p->n) { *a = *b = 0; return false; } *a = i->mark; int e = i->mark; while (e < i->p->n - 1 && !(i->p->t[e] & 0x20)) e++; *b = e; i->mark = e + 1; return true; }
static void sub_path(const Path *s, int a, int b, Path *o) { path_wipe(o); o->fill = s->fill; if (!path_room(o, b - a + 1)) return; memcpy(o->p, s->p + a, (size_t)(b - a + 1) * sizeof(PF)); memcpy(o->t, s->t + a, (size_t)(b - a + 1)); o->n = b - a + 1; o->fresh = o->t[o->n - 1] >> 7; }
G(PathIterNextSubpath) { NEED(arg(c, 0), arg(c, 1), arg(c, 2), arg(c, 3), arg(c, 4)); int a, b; const bool ok = next_sub(ITER, &a, &b); *P(i32, 1) = ok ? b - a + 1 : 0; *P(i32, 2) = a; *P(i32, 3) = b; *P(i32, 4) = ok && ITER->p->t[b] >> 7; return Ok; }
G(PathIterNextSubpathPath) { NEED(arg(c, 0), arg(c, 1), arg(c, 3)); int a, b; const bool ok = next_sub(ITER, &a, &b); *P(i32, 1) = ok ? b - a + 1 : 0; *P(i32, 3) = ok && ITER->p->t[b] >> 7; if (arg(c, 2)) { if (ok) sub_path(ITER->p, a, b, PATH(2)); else path_wipe(PATH(2)); } return Ok; }
G(PathIterNextPathType) { NEED(arg(c, 0), arg(c, 1), arg(c, 2), arg(c, 3), arg(c, 4)); Iter *i = ITER; *P(i32, 1) = 0; const int end = i->sub; int a = i->type >= end ? 0 : i->type; if (i->type >= end) return Ok; if (!(i->p->t[a] & 7)) a++; if (a >= end) return Ok; const int t = i->p->t[a] & 7; int e = a; while (e + 1 < end && (i->p->t[e + 1] & 7) == t) e++; *P(u8, 2) = (u8)t; *P(i32, 3) = a - 1; *P(i32, 4) = e; *P(i32, 1) = e - a + 2; i->type = e + 1; return Ok; }
G(PathIterNextMarker) { NEED(arg(c, 0), arg(c, 1), arg(c, 2), arg(c, 3)); int a, b; const bool ok = next_mark(ITER, &a, &b); *P(i32, 1) = ok ? b - a + 1 : 0; *P(i32, 2) = a; *P(i32, 3) = b; return Ok; }
G(PathIterNextMarkerPath) { NEED(arg(c, 0), arg(c, 1)); int a, b; const bool ok = next_mark(ITER, &a, &b); *P(i32, 1) = ok ? b - a + 1 : 0; if (arg(c, 2) && ok) sub_path(ITER->p, a, b, PATH(2)); return Ok; }
G(PathIterGetCount) { NEED(arg(c, 0)); OUT(i32, 1, ITER->p->n); }
G(PathIterGetSubpathCount) { NEED(arg(c, 0)); int n = 0; for (int i = 0; i < ITER->p->n; i++) n += !(ITER->p->t[i] & 7); OUT(i32, 1, n); }
G(PathIterIsValid) { NEED(arg(c, 0)); OUT(i32, 1, 1); }
G(PathIterHasCurve) { NEED(arg(c, 0)); bool k = false; for (int i = 0; i < ITER->p->n; i++) k |= (ITER->p->t[i] & 7) == 3; OUT(i32, 1, k); }
G(PathIterRewind) { NEED(arg(c, 0)); ITER->sub = ITER->mark = ITER->type = 0; return Ok; }
static u64 iter_copy(const Path *p, i32 *n, PF *o, u8 *t, int a, int b) { if (!n || !o || !t) return BadParam; if (a < 0 || b >= p->n || a > b) { *n = 0; return Ok; } memcpy(o, p->p + a, (size_t)(b - a + 1) * sizeof *o); memcpy(t, p->t + a, (size_t)(b - a + 1)); *n = b - a + 1; return Ok; }
G(PathIterEnumerate) { NEED(arg(c, 0)); return iter_copy(ITER->p, P(i32, 1), P(PF, 2), P(u8, 3), 0, MIN(I32(4), ITER->p->n) - 1); }
G(PathIterCopyData) { NEED(arg(c, 0)); return iter_copy(ITER->p, P(i32, 1), P(PF, 2), P(u8, 3), I32(4), I32(5)); }

// ======== cọ ========
#define BR(i) P(Brush, i)
G(CreateSolidFill) { NEED(arg(c, 1)); return (*P(Brush *, 1) = brush_solid(U32(0))) ? Ok : NoMemory; }
G(SetSolidFillColor) { NEED(arg(c, 0)); BR(0)->color = U32(1); return Ok; }
G(GetSolidFillColor) { NEED(arg(c, 0)); OUT(u32, 1, BR(0)->color); }
G(CloneBrush) { NEED(arg(c, 0), arg(c, 1)); return (*P(Brush *, 1) = brush_dup(BR(0))) ? Ok : NoMemory; }
G(DeleteBrush) { NEED(arg(c, 0)); brush_free(BR(0)); return Ok; }
G(GetBrushType) { NEED(arg(c, 0)); OUT(i32, 1, BR(0)->kind); }
G(CreateHatchBrush) { NEED(arg(c, 3)); if (U32(0) > 52) return BadParam; Brush *b = zalloc(sizeof *b); if (!b) return NoMemory; b->kind = 1; b->hatch = I32(0); b->fore = U32(1); b->back = U32(2); b->x = ident; *P(Brush *, 3) = b; return Ok; }
G(GetHatchStyle) { NEED(arg(c, 0)); OUT(i32, 1, BR(0)->hatch); }
G(GetHatchForegroundColor) { NEED(arg(c, 0)); OUT(u32, 1, BR(0)->fore); }
G(GetHatchBackgroundColor) { NEED(arg(c, 0)); OUT(u32, 1, BR(0)->back); }
static void line_frame(Brush *b, double x, double y, bool scaled) { // (x, y): hướng dốc. Như GDI+: dốc luôn chạy từ mép trái sang mép phải của rect, còn hướng nằm trong phép biến đổi của cọ
    const RF r = b->rect; const double l = hypot(x, y), co = x / l, si = y / l, along = r.w * fabs(co) + r.h * fabs(si), over = r.w * fabs(si) + r.h * fabs(co), cx = r.x + r.w / 2., cy = r.y + r.h / 2.;
    const double k = fabs(co) + fabs(si), m[4] = { scaled ? co * k : co * along / r.w, scaled ? si * k * r.h / r.w : si * along / r.w, scaled ? -si * k * r.w / r.h : -si * over / r.h, scaled ? co * k : co * over / r.h }; // scaled: góc tính trên hình vuông rồi kéo giãn theo rect
    b->x = (Mat){ { (float)m[0], (float)m[1], (float)m[2], (float)m[3], (float)(cx - cx * m[0] - cy * m[2]), (float)(cy - cx * m[1] - cy * m[3]) } }; b->la = 1. / r.w; b->lb = 0; b->lc = -(double)r.x / r.w;
}
static Brush *line_new(u32 a, u32 b, int wrap) { Brush *k = zalloc(sizeof *k); if (k) k->kind = 4, k->x = ident, k->c2[0] = a, k->c2[1] = b, k->wrap = wrap; return k; }
GI(CreateLineBrush) { NEED(arg(c, 0), arg(c, 1), arg(c, 5)); PF *p = points(arg(c, 0), 1, ints), *q = points(arg(c, 1), 1, ints); if (!p || !q || U32(4) == 4 || (p->x == q->x && p->y == q->y)) { const bool same = p && q && p->x == q->x && p->y == q->y; free(p); free(q); return same ? NoMemory : BadParam; } Brush *b = line_new(U32(2), U32(3), I32(4)); if (b) { b->rect = (RF){ MIN(p->x, q->x), MIN(p->y, q->y), fabsf(p->x - q->x), fabsf(p->y - q->y) }; if (!b->rect.w) b->rect.w = b->rect.h, b->rect.x -= b->rect.h / 2; if (!b->rect.h) b->rect.h = b->rect.w, b->rect.y -= b->rect.w / 2; line_frame(b, q->x - p->x, q->y - p->y, false); } free(p); free(q); *P(Brush *, 5) = b; return b ? Ok : NoMemory; }
static u64 line_rect(RF r, double deg, bool scaled, u32 a, u32 e, int wrap, Brush **o) { // góc: độ, theo chiều kim đồng hồ
    if (!o || wrap == 4) return BadParam;
    if (r.w <= 0 || r.h <= 0) return r.w == 0 || r.h == 0 ? NoMemory : BadParam;
    Brush *b = line_new(a, e, wrap); if (!b) return NoMemory; b->rect = r; const double t = deg * M_PI / 180;
    line_frame(b, cos(t), sin(t), scaled); *o = b; return Ok;
}
GI(CreateLineBrushFromRect) { NEED(arg(c, 0), arg(c, 5)); static const double deg[4] = { 0, 90, 45, 135 }; if (U32(3) > 3) return BadParam; return line_rect(rect_at(arg(c, 0), 0, ints), deg[U32(3)], U32(3) > 1, U32(1), U32(2), I32(4), P(Brush *, 5)); }
GI(CreateLineBrushFromRectWithAngle) { NEED(arg(c, 0), arg(c, 6)); return line_rect(rect_at(arg(c, 0), 0, ints), R(3), U32(4), U32(1), U32(2), I32(5), P(Brush *, 6)); }
G(SetLineColors) { NEED(arg(c, 0)); BR(0)->c2[0] = U32(1); BR(0)->c2[1] = U32(2); return Ok; }
G(GetLineColors) { NEED(arg(c, 0), arg(c, 1)); memcpy(P(void, 1), BR(0)->c2, 8); return Ok; }
GI(GetLineRect) { NEED(arg(c, 0), arg(c, 1)); rect_put(arg(c, 1), 0, BR(0)->rect, ints); return Ok; }
#define TWIN(a, b, body) G(a) body G(b) body
TWIN(SetLineGammaCorrection, SetPathGradientGammaCorrection, { NEED(arg(c, 0)); BR(0)->gamma = U32(1); return Ok; })
TWIN(GetLineGammaCorrection, GetPathGradientGammaCorrection, { NEED(arg(c, 0)); OUT(i32, 1, BR(0)->gamma); })
static u64 blend_set(Blend *b, const void *v, const float *pos, int n, bool color) { if (!v || !pos || n < (color ? 2 : 1)) return BadParam; if (n > 1 && (pos[0] != 0 || pos[n - 1] != 1)) return BadParam; blend_free(b); b->n = n; b->pos = malloc((size_t)n * 4); void *d = malloc((size_t)n * 4); if (!b->pos || !d) { free(d); return NoMemory; } memcpy(b->pos, pos, (size_t)n * 4); memcpy(d, v, (size_t)n * 4); if (color) b->col = d; else b->fac = d; return Ok; }
static u64 blend_get(const Blend *b, void *v, float *pos, int n, bool color) { if (!v || !pos || n < 1) return BadParam; if (color ? !b->col : b->col != NULL) return color ? GenericError : WrongState; if (!b->n) { *(float *)v = 1; *pos = 0; return Ok; } if (n < b->n) return SmallBuffer; memcpy(pos, b->pos, (size_t)b->n * 4); memcpy(v, color ? (void *)b->col : b->fac, (size_t)b->n * 4); return Ok; }
TWIN(SetLineBlend, SetPathGradientBlend, { NEED(arg(c, 0)); return blend_set(&BR(0)->blend, P(void, 1), P(float, 2), I32(3), false); })
TWIN(GetLineBlend, GetPathGradientBlend, { NEED(arg(c, 0)); return blend_get(&BR(0)->blend, P(void, 1), P(float, 2), I32(3), false); })
TWIN(GetLineBlendCount, GetPathGradientBlendCount, { NEED(arg(c, 0)); OUT(i32, 1, BR(0)->blend.col ? 0 : MAX(BR(0)->blend.n, 1)); })
TWIN(SetLinePresetBlend, SetPathGradientPresetBlend, { NEED(arg(c, 0)); return blend_set(&BR(0)->blend, P(void, 1), P(float, 2), I32(3), true); })
TWIN(GetLinePresetBlend, GetPathGradientPresetBlend, { NEED(arg(c, 0)); return blend_get(&BR(0)->blend, P(void, 1), P(float, 2), I32(3), true); })
TWIN(GetLinePresetBlendCount, GetPathGradientPresetBlendCount, { NEED(arg(c, 0)); OUT(i32, 1, BR(0)->blend.col ? BR(0)->blend.n : 0); })
static u64 blend_shape(Blend *b, double focus, double scale, bool bell) { // hình chuông hoặc tam giác, đỉnh ở focus
    if (focus < 0 || focus > 1 || scale < 0 || scale > 1) return BadParam; float pos[65], fac[65]; int n = 0; const int half = bell ? 32 : 1;
    for (int i = 0; focus > 0 && i < half; i++) { const double t = (double)i / half; pos[n] = (float)(t * focus); fac[n++] = (float)(scale * (bell ? .5 * (1 + erf((t - .5) * 4 / M_SQRT2)) : t)); }
    pos[n] = (float)focus; fac[n++] = (float)scale; for (int i = 1; focus < 1 && i <= half; i++) { const double t = (double)i / half; pos[n] = (float)(focus + (1 - focus) * t); fac[n++] = (float)(scale * (bell ? .5 * (1 - erf((t - .5) * 4 / M_SQRT2)) : 1 - t)); }
    if (n > 1) { if (bell) { if (focus > 0) fac[0] = 0; if (focus < 1) fac[n - 1] = 0; } pos[0] = 0; pos[n - 1] = 1; } return blend_set(b, fac, pos, n, false);
}
TWIN(SetLineSigmaBlend, SetPathGradientSigmaBlend, { NEED(arg(c, 0)); return blend_shape(&BR(0)->blend, R(1), R(2), true); })
TWIN(SetLineLinearBlend, SetPathGradientLinearBlend, { NEED(arg(c, 0)); return blend_shape(&BR(0)->blend, R(1), R(2), false); })
#define XFORM(N, S, G_, Rs, Mu, Tr, Sc, Ro) /* phép biến đổi riêng của một loại cọ */ \
    G(S) { NEED(arg(c, 0), arg(c, 1)); Mat t; if (!invert(*MAT(1), &t)) return BadParam; N->x = *MAT(1); return Ok; } G(G_) { NEED(arg(c, 0), arg(c, 1)); *MAT(1) = N->x; return Ok; } G(Rs) { NEED(arg(c, 0)); N->x = ident; return Ok; } \
    G(Mu) { NEED(arg(c, 0)); Mat t; if (arg(c, 1)) { if (!invert(*MAT(1), &t)) return BadParam; combine(&N->x, *MAT(1), U32(2)); } return Ok; } G(Tr) { NEED(arg(c, 0)); ORDER(3); combine(&N->x, m_move(R(1), R(2)), U32(3)); return Ok; } \
    G(Sc) { NEED(arg(c, 0)); ORDER(3); combine(&N->x, m_scale(R(1), R(2)), U32(3)); return Ok; } G(Ro) { NEED(arg(c, 0)); ORDER(2); combine(&N->x, m_turn(R(1)), U32(2)); return Ok; }
XFORM(BR(0), SetLineTransform, GetLineTransform, ResetLineTransform, MultiplyLineTransform, TranslateLineTransform, ScaleLineTransform, RotateLineTransform)
XFORM(BR(0), SetPathGradientTransform, GetPathGradientTransform, ResetPathGradientTransform, MultiplyPathGradientTransform, TranslatePathGradientTransform, ScalePathGradientTransform, RotatePathGradientTransform)
XFORM(BR(0), SetTextureTransform, GetTextureTransform, ResetTextureTransform, MultiplyTextureTransform, TranslateTextureTransform, ScaleTextureTransform, RotateTextureTransform)
XFORM(P(Pen, 0), SetPenTransform, GetPenTransform, ResetPenTransform, MultiplyPenTransform, TranslatePenTransform, ScalePenTransform, RotatePenTransform)
G(SetLineWrapMode) { NEED(arg(c, 0)); if (U32(1) > 3) return BadParam; BR(0)->wrap = I32(1); return Ok; }
TWIN(SetTextureWrapMode, SetPathGradientWrapMode, { NEED(arg(c, 0)); if (U32(1) > 4) return BadParam; BR(0)->wrap = I32(1); return Ok; })
TWIN(GetLineWrapMode, GetTextureWrapMode, { NEED(arg(c, 0)); OUT(i32, 1, BR(0)->wrap); })
G(GetPathGradientWrapMode) { return g_GetLineWrapMode(c); }
static u64 grad_path(Path *p, int wrap, bool pts, u32 mid, Brush **o) { // nhận luôn p
    Brush *b = zalloc(sizeof *b); if (!b) { path_free(p); return NoMemory; } b->kind = 3; b->x = ident; b->wrap = wrap; b->path = p; b->ccol = mid; b->pts = pts; double x = 0, y = 0; int n = p->n; if (n > 1 && fabsf(p->p[0].x - p->p[n - 1].x) < 1e-3f && fabsf(p->p[0].y - p->p[n - 1].y) < 1e-3f) n--; for (int i = 0; i < n; i++) x += p->p[i].x, y += p->p[i].y; // điểm khép trùng điểm đầu chỉ tính một lần
    if (n) b->center = (PF){ (float)(x / n), (float)(y / n) }; b->surr = malloc(4); if (b->surr) b->surr[0] = 0xffffffff, b->nsurr = 1; *o = b; return Ok;
}
GI(CreatePathGradient) { NEED(arg(c, 0), arg(c, 3)); if (I32(1) < 2) return NoMemory; Path *p = path_new(0); if (!p) return NoMemory; const u64 r = add_polygon(p, arg(c, 0), I32(1), ints, 2); if (r) { path_free(p); return r; } return grad_path(p, I32(2), true, 0xff000000, P(Brush *, 3)); }
G(CreatePathGradientFromPath) { NEED(arg(c, 0), arg(c, 1)); if (PATH(0)->n < 2) return NoMemory; return grad_path(path_dup(PATH(0)), 4, false, 0xffffffff, P(Brush *, 1)); // tạo từ đường thì tâm mặc định màu trắng, từ điểm thì màu đen
}
G(GetPathGradientCenterColor) { NEED(arg(c, 0)); OUT(u32, 1, BR(0)->ccol); }
G(SetPathGradientCenterColor) { NEED(arg(c, 0)); BR(0)->ccol = U32(1); return Ok; }
G(GetPathGradientSurroundColorsWithCount) { NEED(arg(c, 0), arg(c, 1), arg(c, 2)); const Brush *b = BR(0); if (*P(i32, 2) < b->nsurr) return SmallBuffer; memcpy(P(void, 1), b->surr, (size_t)b->nsurr * 4); *P(i32, 2) = b->nsurr; return Ok; }
G(SetPathGradientSurroundColorsWithCount) { NEED(arg(c, 0), arg(c, 1), arg(c, 2)); const int n = *P(i32, 2); if (n < 1 || n > BR(0)->path->n) return BadParam; u32 *k = malloc((size_t)n * 4); if (!k) return NoMemory; memcpy(k, P(void, 1), (size_t)n * 4); free(BR(0)->surr); BR(0)->surr = k; BR(0)->nsurr = n; bool same = true; for (int i = 1; i < n; i++) same &= k[i] == k[0]; if (same) BR(0)->nsurr = 1; return Ok; }
G(GetPathGradientSurroundColorCount) { NEED(arg(c, 0)); OUT(i32, 1, BR(0)->nsurr); }
G(GetPathGradientPointCount) { NEED(arg(c, 0)); OUT(i32, 1, BR(0)->path->n); }
GI(GetPathGradientCenterPoint) { NEED(arg(c, 0), arg(c, 1)); if (ints) P(i32, 1)[0] = (i32)lroundf(BR(0)->center.x), P(i32, 1)[1] = (i32)lroundf(BR(0)->center.y); else *P(PF, 1) = BR(0)->center; return Ok; }
GI(SetPathGradientCenterPoint) { NEED(arg(c, 0), arg(c, 1)); BR(0)->center = ints ? (PF){ (float)P(i32, 1)[0], (float)P(i32, 1)[1] } : *P(PF, 1); return Ok; }
GI(GetPathGradientRect) { NEED(arg(c, 0), arg(c, 1)); Poly q = { 0 }; double b[4] = { 0 }; flatten(BR(0)->path, &ident, .1, &q); poly_box(&q, b); poly_free(&q); rect_put(arg(c, 1), 0, (RF){ (float)b[0], (float)b[1], (float)(b[2] - b[0]), (float)(b[3] - b[1]) }, ints); return Ok; }
G(GetPathGradientFocusScales) { NEED(arg(c, 0), arg(c, 1), arg(c, 2)); *P(float, 1) = BR(0)->fx; *P(float, 2) = BR(0)->fy; return Ok; }
G(SetPathGradientFocusScales) { NEED(arg(c, 0)); BR(0)->fx = argf(c, 1); BR(0)->fy = argf(c, 2); return Ok; }
static u64 texture(const Img *m, double x, double y, double w, double h, int wrap, const Attr *at_, Brush **o) { if (!m || !o || m->type != 1) return BadParam; Img *k = img_convert(m, (int)x, (int)y, (int)w, (int)h, m->fmt & 0x10000 ? F32ARGB : m->fmt); if (!k) return NoMemory; Brush *b = zalloc(sizeof *b); if (!b) { img_free(k); return NoMemory; } b->kind = 2; b->x = ident; b->wrap = wrap; b->img = k; if (at_ && (b->attr = malloc(sizeof *at_))) *b->attr = *at_, b->attr->a[0].remap = b->attr->a[1].remap = NULL, b->attr->a[0].nmap = b->attr->a[1].nmap = 0; *o = b; return Ok; }
G(CreateTexture) { const Img *m = image(arg(c, 0)); NEED(m != NULL, arg(c, 2)); return texture(m, 0, 0, m->w, m->h, I32(1), NULL, P(Brush *, 2)); }
GI(CreateTexture2) { return texture(image(arg(c, 0)), V(2), V(3), V(4), V(5), I32(1), NULL, P(Brush *, 6)); }
GI(CreateTextureIA) { return texture(image(arg(c, 0)), V(2), V(3), V(4), V(5), P(Attr, 1) ? P(Attr, 1)->wrap : 0, P(Attr, 1), P(Brush *, 6)); }
G(GetTextureImage) { NEED(arg(c, 0), arg(c, 1)); const Img *m = BR(0)->img; if (!m) return BadParam; return (*P(Img *, 1) = img_convert(m, 0, 0, m->w, m->h, m->fmt)) ? Ok : NoMemory; }

// ======== bút ========
#define PEN P(Pen, 0)
static u64 pen_make(Brush *b, float w, int unit, Pen **o) { if (!o || unit < 0 || unit > 6 || unit == 1) { brush_free(b); return BadParam; } Pen *p = b ? zalloc(sizeof *p) : NULL; if (!p) { brush_free(b); return NoMemory; } p->b = b; p->width = w; p->unit = unit; p->miter = 10; p->x = ident; *o = p; return Ok; }
static Cap *cap_dup(const Cap *s) { if (!s) return NULL; Cap *k = malloc(sizeof *k); if (!k) return NULL; *k = *s; if (s->fp) k->fp = path_dup(s->fp); if (s->sp) k->sp = path_dup(s->sp); return k; }
static void cap_free(Cap *k) { if (k) { path_free(k->fp); path_free(k->sp); free(k); } }
G(CreatePen1) { return pen_make(brush_solid(U32(0)), argf(c, 1), I32(2), P(Pen *, 3)); }
G(CreatePen2) { NEED(arg(c, 0)); return pen_make(brush_dup(BR(0)), argf(c, 1), I32(2), P(Pen *, 3)); }
G(ClonePen) { NEED(arg(c, 0), arg(c, 1)); Pen *p = malloc(sizeof *p); if (!p) return NoMemory; *p = *PEN; p->b = brush_dup(PEN->b); p->k0 = cap_dup(PEN->k0); p->k1 = cap_dup(PEN->k1); p->dash = p->comp = NULL; if (PEN->dash && (p->dash = malloc((size_t)p->ndash * 4))) memcpy(p->dash, PEN->dash, (size_t)p->ndash * 4); if (PEN->comp && (p->comp = malloc((size_t)p->ncomp * 4))) memcpy(p->comp, PEN->comp, (size_t)p->ncomp * 4); *P(Pen *, 1) = p; return Ok; }
G(DeletePen) { NEED(arg(c, 0)); brush_free(PEN->b); cap_free(PEN->k0); cap_free(PEN->k1); free(PEN->dash); free(PEN->comp); free(PEN); return Ok; }
static u64 floats_set(float **d, int *n, const float *s, int k) { if (!s || k < 1) return BadParam; float *p = malloc((size_t)k * 4); if (!p) return NoMemory; memcpy(p, s, (size_t)k * 4); free(*d); *d = p; *n = k; return Ok; }
#define FIELD(S, Gt, T, f, get) G(S) { NEED(arg(c, 0)); PEN->f = get; return Ok; } G(Gt) { NEED(arg(c, 0)); OUT(T, 1, PEN->f); }
FIELD(SetPenWidth, GetPenWidth, float, width, argf(c, 1)) FIELD(SetPenUnit, GetPenUnit, i32, unit, I32(1)) FIELD(SetPenStartCap, GetPenStartCap, i32, c0, I32(1)) FIELD(SetPenEndCap, GetPenEndCap, i32, c1, I32(1)) FIELD(SetPenDashCap197819, GetPenDashCap197819, i32, dcap, I32(1))
FIELD(SetPenLineJoin, GetPenLineJoin, i32, join, I32(1)) FIELD(SetPenMiterLimit, GetPenMiterLimit, float, miter, MAX(argf(c, 1), 1)) FIELD(SetPenMode, GetPenMode, i32, align, I32(1)) FIELD(SetPenDashOffset, GetPenDashOffset, float, off, argf(c, 1))
G(GetPenDashStyle) { NEED(arg(c, 0)); OUT(i32, 1, PEN->style); }
G(SetPenDashStyle) { // sang kiểu tự đặt thì giữ mẫu của kiểu đang dùng; nét liền thì mẫu là {1}
    NEED(arg(c, 0)); const int k = I32(1); if (k == 5 && PEN->style != 5) { float d[64] = { 1 }; const int n = MAX(dash_of(PEN, d), 1); if (n == 1) d[0] = 1; const u64 r = floats_set(&PEN->dash, &PEN->ndash, d, n); if (r) return r; }
    PEN->style = k; return Ok;
}
G(SetPenLineCap197819) { NEED(arg(c, 0)); PEN->c0 = I32(1); PEN->c1 = I32(2); PEN->dcap = U32(3) == 2 || U32(3) == 3 ? I32(3) : 0; return Ok; } // đầu nét đứt lạ thì về Flat
G(SetPenCustomStartCap) { NEED(arg(c, 0)); cap_free(PEN->k0); PEN->k0 = cap_dup(P(Cap, 1)); PEN->c0 = PEN->k0 ? 0xff : 0; return Ok; }
G(SetPenCustomEndCap) { NEED(arg(c, 0)); cap_free(PEN->k1); PEN->k1 = cap_dup(P(Cap, 1)); PEN->c1 = PEN->k1 ? 0xff : 0; return Ok; }
G(GetPenCustomStartCap) { NEED(arg(c, 0)); OUT(Cap *, 1, cap_dup(PEN->k0)); }
G(GetPenCustomEndCap) { NEED(arg(c, 0)); OUT(Cap *, 1, cap_dup(PEN->k1)); }
G(SetPenColor) { NEED(arg(c, 0)); brush_free(PEN->b); return (PEN->b = brush_solid(U32(1))) ? Ok : NoMemory; }
G(GetPenColor) { NEED(arg(c, 0)); if (PEN->b->kind) return WrongState; OUT(u32, 1, PEN->b->color); }
G(SetPenBrushFill) { NEED(arg(c, 0), arg(c, 1)); Brush *b = brush_dup(BR(1)); if (!b) return NoMemory; brush_free(PEN->b); PEN->b = b; return Ok; }
G(GetPenBrushFill) { NEED(arg(c, 0), arg(c, 1)); return (*P(Brush *, 1) = brush_dup(PEN->b)) ? Ok : NoMemory; }
G(GetPenFillType) { NEED(arg(c, 0)); OUT(i32, 1, PEN->b->kind); }
G(GetPenDashCount) { NEED(arg(c, 0)); float d[64]; OUT(i32, 1, dash_of(PEN, d)); }
G(SetPenDashArray) { NEED(arg(c, 0), arg(c, 1)); for (int i = 0; i < I32(2); i++) if (!(P(float, 1)[i] > 0)) return BadParam; const u64 r = floats_set(&PEN->dash, &PEN->ndash, P(float, 1), I32(2)); if (!r) PEN->style = 5; return r; }
G(GetPenDashArray) { NEED(arg(c, 0), arg(c, 1)); float d[64]; const int n = dash_of(PEN, d); if (I32(2) < 0) return BadParam; if (I32(2) < n) return SmallBuffer; memcpy(P(void, 1), d, (size_t)n * 4); return Ok; }
G(GetPenCompoundCount) { NEED(arg(c, 0)); OUT(i32, 1, PEN->ncomp); }
G(SetPenCompoundArray) { NEED(arg(c, 0)); if (I32(2) & 1) return BadParam; return floats_set(&PEN->comp, &PEN->ncomp, P(float, 1), I32(2)); }
G(GetPenCompoundArray) { NEED(arg(c, 0), arg(c, 1)); if (I32(2) < PEN->ncomp) return SmallBuffer; if (PEN->ncomp) memcpy(P(void, 1), PEN->comp, (size_t)PEN->ncomp * 4); return Ok; }
#define CAP P(Cap, 0)
G(CreateCustomLineCap) { NEED(arg(c, 4)); if (!arg(c, 0) && !arg(c, 1)) return BadParam; Cap *k = zalloc(sizeof *k); if (!k) return NoMemory; k->fp = arg(c, 0) ? path_dup(PATH(0)) : NULL; k->sp = arg(c, 1) ? path_dup(PATH(1)) : NULL; k->base = I32(2); k->binset = argf(c, 3); k->scale = 1; *P(Cap *, 4) = k; return Ok; }
G(DeleteCustomLineCap) { NEED(arg(c, 0)); cap_free(CAP); return Ok; }
G(CloneCustomLineCap) { NEED(arg(c, 0), arg(c, 1)); return (*P(Cap *, 1) = cap_dup(CAP)) ? Ok : NoMemory; }
G(CreateAdjustableArrowCap) { NEED(arg(c, 3)); Cap *k = zalloc(sizeof *k); if (!k) return NoMemory; k->kind = 1; k->height = argf(c, 0); k->width = argf(c, 1); k->fill = U32(2); k->scale = 1; *P(Cap *, 3) = k; return Ok; }
#undef FIELD
#define FIELD(S, Gt, T, f, get) G(S) { NEED(arg(c, 0)); CAP->f = get; return Ok; } G(Gt) { NEED(arg(c, 0)); OUT(T, 1, CAP->f); }
FIELD(SetAdjustableArrowCapHeight, GetAdjustableArrowCapHeight, float, height, argf(c, 1)) FIELD(SetAdjustableArrowCapWidth, GetAdjustableArrowCapWidth, float, width, argf(c, 1)) FIELD(SetAdjustableArrowCapMiddleInset, GetAdjustableArrowCapMiddleInset, float, inset, argf(c, 1)) FIELD(SetAdjustableArrowCapFillState, GetAdjustableArrowCapFillState, i32, fill, U32(1) != 0)
FIELD(SetCustomLineCapStrokeJoin, GetCustomLineCapStrokeJoin, i32, join, I32(1)) FIELD(SetCustomLineCapBaseCap, GetCustomLineCapBaseCap, i32, base, I32(1)) FIELD(SetCustomLineCapBaseInset, GetCustomLineCapBaseInset, float, binset, argf(c, 1)) FIELD(SetCustomLineCapWidthScale, GetCustomLineCapWidthScale, float, scale, argf(c, 1))
G(GetCustomLineCapType) { NEED(arg(c, 0)); OUT(i32, 1, CAP->kind); }
G(SetCustomLineCapStrokeCaps) { NEED(arg(c, 0)); CAP->c0 = I32(1); CAP->c1 = I32(2); return Ok; }
G(GetCustomLineCapStrokeCaps) { NEED(arg(c, 0), arg(c, 1), arg(c, 2)); *P(i32, 1) = CAP->c0; *P(i32, 2) = CAP->c1; return Ok; }

// ======== vùng ========
#define REG(i) P(Region, i)
static u64 region_out(Node *n, Region **o) { Region *r = n ? malloc(sizeof *r) : NULL; if (!r) { node_free(n); return NoMemory; } r->n = n; *o = r; return Ok; }
static Node *rect_node(RF r) { Node *n = node_new(2); if (n) { if (r.w < 0) r.x += r.w, r.w = -r.w; if (r.h < 0) r.y += r.h, r.h = -r.h; n->r = r; } return n; }
static Node *path_node(const Path *p) { // đường chỉ là một chữ nhật thẳng thì giữ dạng chữ nhật: nhanh, đúng số lẻ, và nhận ra được cả mặt phẳng
    const int k = p->n == 5 && p->p[0].x == p->p[4].x && p->p[0].y == p->p[4].y ? 4 : p->n; bool box = k == 4; for (int i = 0; box && i < p->n; i++) { const PF a = p->p[i], b = p->p[(i + 1) % k]; box = (p->t[i] & 7) == (i ? 1 : 0) && (i >= k || (((i & 1) == (p->p[0].x == p->p[1].x)) ? a.y == b.y : a.x == b.x)); }
    if (box) { const PF a = p->p[0], b = p->p[2]; return rect_node((RF){ a.x, a.y, b.x - a.x, b.y - a.y }); }
    Node *n = node_new(3); if (n) n->path = path_dup(p); return n; }
G(CreateRegion) { NEED(arg(c, 0)); return region_out(node_new(0), P(Region *, 0)); }
GI(CreateRegionRect) { NEED(arg(c, 0), arg(c, 1)); return region_out(rect_node(rect_at(arg(c, 0), 0, ints)), P(Region *, 1)); }
G(CreateRegionPath) { NEED(arg(c, 0), arg(c, 1)); return region_out(path_node(PATH(0)), P(Region *, 1)); }
G(CreateRegionHrgn) { NEED(arg(c, 0), arg(c, 1)); Rgn g = { 0 }; if (!gdi_rgn_copy(arg(c, 0), &g)) return BadParam; const u64 r = region_out(node_from_rgn(&g, NULL), P(Region *, 1)); rgn_free(&g); return r; }
G(CloneRegion) { NEED(arg(c, 0), arg(c, 1)); return region_out(node_dup(REG(0)->n), P(Region *, 1)); }
G(DeleteRegion) { NEED(arg(c, 0)); node_free(REG(0)->n); free(REG(0)); return Ok; }
G(SetInfinite) { NEED(arg(c, 0)); node_free(REG(0)->n); REG(0)->n = node_new(0); return Ok; }
G(SetEmpty) { NEED(arg(c, 0)); node_free(REG(0)->n); REG(0)->n = node_new(1); return Ok; }
GI(CombineRegionRect) { NEED(arg(c, 0), arg(c, 1)); if (U32(2) > 5) return BadParam; region_join(REG(0), rect_node(rect_at(arg(c, 1), 0, ints)), I32(2)); return Ok; }
G(CombineRegionPath) { NEED(arg(c, 0), arg(c, 1)); if (U32(2) > 5) return BadParam; region_join(REG(0), path_node(PATH(1)), I32(2)); return Ok; }
G(CombineRegionRegion) { NEED(arg(c, 0), arg(c, 1)); if (U32(2) > 5) return BadParam; region_join(REG(0), node_dup(REG(1)->n), I32(2)); return Ok; }
GI(TranslateRegion) { NEED(arg(c, 0)); const Mat m = m_move(V(1), V(2)); node_map(REG(0)->n, &m); return Ok; }
G(TransformRegion) { NEED(arg(c, 0), arg(c, 1)); node_map(REG(0)->n, MAT(1)); return Ok; }
static RF box_back(const Mat *i, Rect b) { const V2 v[4] = { at(i, b.l, b.t), at(i, b.r, b.t), at(i, b.r, b.b), at(i, b.l, b.b) }; double e[4] = { v[0].x, v[0].y, v[0].x, v[0].y }; for (int k = 1; k < 4; k++) e[0] = MIN(e[0], v[k].x), e[1] = MIN(e[1], v[k].y), e[2] = MAX(e[2], v[k].x), e[3] = MAX(e[3], v[k].y); return (RF){ (float)e[0], (float)e[1], (float)(e[2] - e[0]), (float)(e[3] - e[1]) }; } // khung thiết bị -> khung bao trong hệ thế giới
static Mat gfx_mat(const Gfx *g) { return g ? device(g) : ident; }
static bool plane(const Rgn *g) { return g->n == 1 && g->r[0].l <= -BIG && g->r[0].t <= -BIG && g->r[0].r >= BIG && g->r[0].b >= BIG; }
GI(GetRegionBounds) { NEED(arg(c, 0), arg(c, 1), arg(c, 2)); const Node *n = REG(0)->n; if (n->op == 2) { rect_put(arg(c, 2), 0, n->r, ints); return Ok; } const Mat m = gfx_mat(P(Gfx, 1)); Mat i; Rgn g = { 0 }; node_rgn(n, &m, &g); Rect b = rgn_box(&g); RF r = { (float)b.l, (float)b.t, (float)(b.r - b.l), (float)(b.b - b.t) }; if (g.n && !plane(&g) && invert(m, &i)) r = box_back(&i, b); rgn_free(&g); rect_put(arg(c, 2), 0, r, ints); return Ok; }
G(GetRegionHRgn) { NEED(arg(c, 0), arg(c, 2)); const Mat m = gfx_mat(P(Gfx, 1)); Rgn g = { 0 }; node_rgn(REG(0)->n, &m, &g); if (plane(&g)) *P(u64, 2) = 0; else { const u64 a[4] = { 0 }, h = guest_call(c, api_address("gdi32", "CreateRectRgn"), 4, a); if (h) gdi_rgn_put(h, &g); *P(u64, 2) = h; } rgn_free(&g); return Ok; }
static u64 region_ask(const Region *r, const Gfx *gr, i32 *o, int what) { if (!r || !o) return BadParam; const Mat m = gfx_mat(gr); Rgn g = { 0 }; node_rgn(r->n, &m, &g); *o = what ? plane(&g) : !g.n; rgn_free(&g); return Ok; }
G(IsEmptyRegion) { return region_ask(REG(0), P(Gfx, 1), P(i32, 2), 0); }
G(IsInfiniteRegion) { return region_ask(REG(0), P(Gfx, 1), P(i32, 2), 1); }
G(IsEqualRegion) { NEED(arg(c, 0), arg(c, 1), arg(c, 3)); const Mat m = gfx_mat(P(Gfx, 2)); Rgn a = { 0 }, b = { 0 }; node_rgn(REG(0)->n, &m, &a); node_rgn(REG(1)->n, &m, &b); *P(i32, 3) = rgn_same(&a, &b); rgn_free(&a); rgn_free(&b); return Ok; }
GI(IsVisibleRegionPoint) { NEED(arg(c, 0), arg(c, 4)); const Mat m = gfx_mat(P(Gfx, 3)); const V2 v = at(&m, V(1), V(2)); Rgn g = { 0 }; node_rgn(REG(0)->n, &m, &g); *P(i32, 4) = rgn_hit(&g, v.x, v.y); rgn_free(&g); return Ok; }
GI(IsVisibleRegionRect) { NEED(arg(c, 0), arg(c, 6)); const Mat m = gfx_mat(P(Gfx, 5)); Rgn g = { 0 }, h = { 0 }; node_rgn(REG(0)->n, &m, &g); Node *n = rect_node((RF){ (float)V(1), (float)V(2), (float)V(3), (float)V(4) }); node_rgn(n, &m, &h); rgn_and(&g, &h); *P(i32, 6) = g.n > 0; rgn_free(&g); rgn_free(&h); node_free(n); return Ok; }
G(GetRegionScansCount) { NEED(arg(c, 0), arg(c, 1), arg(c, 2)); Rgn g = { 0 }; node_rgn(REG(0)->n, MAT(2), &g); *P(u32, 1) = (u32)g.n; rgn_free(&g); return Ok; }
GI(GetRegionScans) { NEED(arg(c, 0), arg(c, 2), arg(c, 3)); Rgn g = { 0 }; node_rgn(REG(0)->n, MAT(3), &g); for (int i = 0; i < g.n && arg(c, 1); i++) rect_put(arg(c, 1), i, (RF){ (float)g.r[i].l, (float)g.r[i].t, (float)(g.r[i].r - g.r[i].l), (float)(g.r[i].b - g.r[i].t) }, ints); *P(i32, 2) = g.n; rgn_free(&g); return Ok; }
// Dữ liệu vùng: dạng riêng, chỉ đọc lại được bằng chính engine: {cỡ, 'VGRN', số, chữ nhật...}
G(GetRegionDataSize) { NEED(arg(c, 0), arg(c, 1)); Rgn g = { 0 }; node_rgn(REG(0)->n, &ident, &g); *P(u32, 1) = 12 + (u32)g.n * 16; rgn_free(&g); return Ok; }
G(GetRegionData) { NEED(arg(c, 0), arg(c, 1)); Rgn g = { 0 }; node_rgn(REG(0)->n, &ident, &g); const u32 n = 12 + (u32)g.n * 16; u64 r = SmallBuffer; if (U32(2) >= n) { P(u32, 1)[0] = n; P(u32, 1)[1] = 0x4e524756; P(u32, 1)[2] = (u32)g.n; if (g.n) memcpy(P(u32, 1) + 3, g.r, (size_t)g.n * 16); if (P(u32, 3)) *P(u32, 3) = n; r = Ok; } rgn_free(&g); return r; }
G(CreateRegionRgnData) { NEED(arg(c, 0), arg(c, 2)); const u32 *d = P(u32, 0); if (I32(1) < 12 || d[1] != 0x4e524756 || d[2] > (u32)(I32(1) - 12) / 16) return BadParam; Rgn g = { 0 }; for (u32 i = 0; i < d[2]; i++) { Rgn b = { 0 }; Rect r; memcpy(&r, d + 3 + i * 4, 16); rgn_set(&b, r); rgn_or(&g, &b); rgn_free(&b); } const u64 r = region_out(node_from_rgn(&g, NULL), P(Region *, 2)); rgn_free(&g); return r; }

// ======== Graphics ========
#define GR P(Gfx, 0)
static Gfx *gfx_new(u64 hdc, Img *m) { Gfx *g = zalloc(sizeof *g); if (!g) return NULL; g->tag = TAG_GFX; g->hdc = hdc; g->img = m; g->window = hdc && gdi_dc_window(hdc) != 0; g->dx = m ? m->dx : 96; g->dy = m ? m->dy : 96; g->s = (State){ .world = ident, .base = ident, .unit = 1, .scale = 1, .interp = 3, .contrast = 4 }; g->next = 1; return g; }
G(CreateFromHDC) { NEED(arg(c, 1)); Rect r; if (!arg(c, 0)) return NoMemory; if (!gdi_dc_box(arg(c, 0), &r)) return NoMemory; return (*P(Gfx *, 1) = gfx_new(arg(c, 0), NULL)) ? Ok : NoMemory; }
G(CreateFromHDC2) { NEED(arg(c, 2)); if (!arg(c, 0)) return NoMemory; return (*P(Gfx *, 2) = gfx_new(arg(c, 0), NULL)) ? Ok : NoMemory; }
G(CreateFromHWND) { NEED(arg(c, 1)); const u64 a = arg(c, 0), h = guest_call(c, api_address("user32", "GetDC"), 1, &a); if (!h) return NoMemory; Gfx *g = gfx_new(h, NULL); if (!g) return NoMemory; g->owndc = true; *P(Gfx *, 1) = g; return Ok; }
static void rec_end(Cpu *c, Img *m);
static void state_drop(State *s) { rgn_free(&s->clip); rgn_free(&s->limit); }
G(DeleteGraphics) { NEED(arg(c, 0)); Gfx *g = GR; if (g->tag != TAG_GFX) return BadParam; if (g->rec) rec_end(c, g->rec); if (g->owndc) { const u64 a[2] = { 0, g->hdc }; guest_call(c, api_address("user32", "ReleaseDC"), 2, a); } while (g->s.up) { State *u = g->s.up; state_drop(&g->s); g->s = *u; free(u); } state_drop(&g->s); if (g->memdc) { guest_call(c, api_address("gdi32", "DeleteDC"), 1, &g->memdc); guest_call(c, api_address("gdi32", "DeleteObject"), 1, &g->membmp); } surf_unref(g->lentsurf); if (g->img && g->img->gfx == g) g->img->gfx = NULL; g->tag = 0; free(g); return Ok; }
G(GetImageGraphicsContext) { Img *m = image(arg(c, 0)); NEED(m != NULL, arg(c, 1)); if (m->type == 2 && m->rec && !m->gfx) { Gfx *g = gfx_new(0, NULL); if (!g) return NoMemory; g->rec = m; m->gfx = g; *P(Gfx *, 1) = g; return Ok; } // chỉ ghi được một lần
    if (m->type != 1 || m->fmt & 0x10000) return NoMemory; Gfx *g = gfx_new(0, m); if (!g) return NoMemory; *P(Gfx *, 1) = g; return Ok; }
G(Flush) { NEED(arg(c, 0)); return Ok; }
G(GetDC) { // ảnh: cho mượn một DC có bản sao, trả thì chép ngược lại
    NEED(arg(c, 0), arg(c, 1)); Gfx *g = GR; if (g->lent) return Busy; if (g->rec) return NotImpl; /* gdi32 chưa có DC ghi metafile */ if (!g->img) { *P(u64, 1) = g->lent = g->hdc; return Ok; }
    Img *m = g->img; if (!g->memdc) { Surf *n = surf_new(m->w, m->h); const u64 z = 0, h = guest_call(c, api_address("gdi32", "CreateCompatibleDC"), 1, &z); if (!n || !h) return NoMemory; g->lentsurf = surf_ref(n); g->memdc = h; g->membmp = gdi_bitmap_of(n); gdi_select(h, g->membmp); }
    Surf *s = g->lentsurf; const u64 dc = g->memdc; guest_call(c, api_address("gdi32", "SaveDC"), 1, &dc); // trả DC thì mọi lựa chọn trên nó trở về như lúc mượn
    for (int y = 0; y < m->h; y++) { u32 *d = (u32 *)(void *)(s->top + (ptrdiff_t)y * s->pitch); row_get(m->fmt, img_line(m, y), 0, m->w, m->pal, d); for (int x = 0; x < m->w; x++) d[x] = premul(d[x]); }
    g->lent = dc; *P(u64, 1) = dc; return Ok;
}
G(ReleaseDC) {
    NEED(arg(c, 0)); Gfx *g = GR; if (!g->lent || g->lent != arg(c, 1)) return BadParam; if (!g->img) { g->lent = 0; return Ok; }
    Img *m = g->img; const Surf *s = g->lentsurf; u32 *t = malloc((size_t)m->w * 4), *o = malloc((size_t)m->w * 4);
    for (int y = 0; t && o && y < m->h; y++) { const u32 *d = (const u32 *)(const void *)(s->top + (ptrdiff_t)y * s->pitch); row_get(m->fmt, img_line(m, y), 0, m->w, m->pal, o); bool any = false; for (int x = 0; x < m->w; x++) { const u32 p = premul(o[x]); if (d[x] != p) { any = true; o[x] = (d[x] & 0xffffff) != (p & 0xffffff) && !(d[x] >> 24) ? d[x] | 0xff000000 : unmul(d[x]); } } if (any) row_put(m->fmt, img_line(m, y), 0, m->w, m->pal, m->npal, o); } // GDI không ghi alpha: điểm nó vừa vẽ coi như đục
    free(t); free(o); const u64 back[2] = { g->lent, 1 }; guest_call(c, api_address("gdi32", "RestoreDC"), 2, back); g->lent = 0; return Ok;
}
#undef FIELD
#define FIELD(S, Gt, T, f, ok) G(S) { NEED(arg(c, 0)); if (!(ok)) return BadParam; GR->s.f = (T)U32(1); return Ok; } G(Gt) { NEED(arg(c, 0)); OUT(T, 1, GR->s.f); }
FIELD(SetCompositingMode, GetCompositingMode, i32, comp, U32(1) < 2) FIELD(SetCompositingQuality, GetCompositingQuality, i32, compq, U32(1) < 5) FIELD(SetPixelOffsetMode, GetPixelOffsetMode, i32, offset, U32(1) < 5) FIELD(SetTextRenderingHint, GetTextRenderingHint, i32, hint, U32(1) < 6) FIELD(SetTextContrast, GetTextContrast, u32, contrast, U32(1) <= 12)
G(SetSmoothingMode) { NEED(arg(c, 0)); const u32 m = U32(1); if (m > 5 && m != ~0u) return BadParam; GR->s.smooth = m == 2 ? 4 : m == 0 || m == 1 ? 3 : (int)m; if (m == 5) GR->s.smooth = 5; return Ok; } // chất lượng cao = khử răng cưa, thấp = không
G(GetSmoothingMode) { NEED(arg(c, 0)); OUT(i32, 1, GR->s.smooth ? GR->s.smooth : 3); }
G(SetInterpolationMode) { NEED(arg(c, 0)); const u32 m = U32(1); if (m > 7) return BadParam; GR->s.interp = m == 0 || m == 1 ? 3 : m == 2 ? 7 : (int)m; return Ok; }
G(GetInterpolationMode) { NEED(arg(c, 0)); OUT(i32, 1, GR->s.interp); }
G(SetRenderingOrigin) { NEED(arg(c, 0)); GR->s.ox = I32(1); GR->s.oy = I32(2); return Ok; }
G(GetRenderingOrigin) { NEED(arg(c, 0), arg(c, 1), arg(c, 2)); *P(i32, 1) = GR->s.ox; *P(i32, 2) = GR->s.oy; return Ok; }
G(GraphicsSetAbort) { return Ok; }
G(SetWorldTransform) { NEED(arg(c, 0), arg(c, 1)); Mat t; if (!invert(*MAT(1), &t)) return BadParam; GR->s.world = *MAT(1); return Ok; }
G(GetWorldTransform) { NEED(arg(c, 0), arg(c, 1)); *MAT(1) = GR->s.world; return Ok; }
G(ResetWorldTransform) { NEED(arg(c, 0)); GR->s.world = ident; return Ok; }
G(MultiplyWorldTransform) { NEED(arg(c, 0), arg(c, 1)); Mat t; if (!invert(*MAT(1), &t)) return BadParam; combine(&GR->s.world, *MAT(1), U32(2)); return Ok; }
G(TranslateWorldTransform) { NEED(arg(c, 0)); combine(&GR->s.world, m_move(R(1), R(2)), U32(3)); return Ok; }
G(ScaleWorldTransform) { NEED(arg(c, 0)); if (R(1) == 0 || R(2) == 0) return BadParam; combine(&GR->s.world, m_scale(R(1), R(2)), U32(3)); return Ok; }
G(RotateWorldTransform) { NEED(arg(c, 0)); combine(&GR->s.world, m_turn(R(1)), U32(2)); return Ok; }
G(ResetPageTransform) { NEED(arg(c, 0)); GR->s.unit = 1; GR->s.scale = 1; return Ok; }
G(SetPageUnit) { NEED(arg(c, 0)); if (!U32(1) || U32(1) > 6) return BadParam; GR->s.unit = I32(1); return Ok; }
G(GetPageUnit) { NEED(arg(c, 0)); OUT(i32, 1, GR->s.unit); }
G(SetPageScale) { NEED(arg(c, 0)); if (!(R(1) > 0)) return BadParam; GR->s.scale = argf(c, 1); return Ok; }
G(GetPageScale) { NEED(arg(c, 0)); OUT(float, 1, GR->s.scale); }
G(GetDpiX) { NEED(arg(c, 0)); OUT(float, 1, GR->dx); }
G(GetDpiY) { NEED(arg(c, 0)); OUT(float, 1, GR->dy); }
GI(TransformPoints) { NEED(arg(c, 0), arg(c, 3)); if (U32(1) > 2 || U32(2) > 2 || I32(4) <= 0) return BadParam; const Gfx *g = GR; Mat to[3]; to[0] = device(g); to[1] = mul(m_scale(unit_px(g, g->s.unit, false) * g->s.scale, unit_px(g, g->s.unit, true) * g->s.scale), g->s.base); to[2] = ident; Mat inv; if (!invert(to[U32(1)], &inv)) return GenericError; const Mat m = mul(to[U32(2)], inv); return map_points(&m, arg(c, 3), I32(4), ints, false); }
G(GetNearestColor) { NEED(arg(c, 0), arg(c, 1)); if (GR->img && !GR->img->npal && GR->img->fmt == F16_565) { u16 t; row_put(F16_565, (u8 *)&t, 0, 1, NULL, 0, P(u32, 1)); row_get(F16_565, (u8 *)&t, 0, 1, NULL, P(u32, 1)); } return Ok; }
G(CreateHalftonePalette) { return guest_call(c, api_address("gdi32", "CreateHalftonePalette"), 1, (u64[]){ 0 }); }
static u32 state_push(Gfx *g) { State *u = malloc(sizeof *u); if (!u) return 0; *u = g->s; g->s.up = u; g->s.id = g->next++; g->s.clip = g->s.limit = (Rgn){ 0 }; rgn_copy(&g->s.clip, &u->clip); rgn_copy(&g->s.limit, &u->limit); return g->s.id; }
static void state_pop(Gfx *g, u32 id) { const State *s = &g->s; while (s && s->id != id) s = s->up; if (!s || !id) return; for (;;) { const bool hit = g->s.id == id; State *u = g->s.up; state_drop(&g->s); g->s = *u; free(u); if (hit) break; } }
G(SaveGraphics) { NEED(arg(c, 0), arg(c, 1)); return (*P(u32, 1) = state_push(GR)) ? Ok : NoMemory; }
G(RestoreGraphics) { NEED(arg(c, 0)); state_pop(GR, U32(1)); return Ok; }
static u64 box_begin(Gfx *g, const RF *d, const RF *s, int unit, u32 *id) { if (!id || unit < 2 || unit > 6 || (s && (s->w == 0 || s->h == 0))) return BadParam; const Mat m = device(g); if (!(*id = state_push(g))) return NoMemory; Mat k = ident; if (d && s) { const double q = unit_px(g, unit, false); k = mul(m_move(-s->x * q, -s->y * q), mul(m_scale(d->w / (s->w * q), d->h / (s->h * q)), m_move(d->x, d->y))); } g->s.base = mul(k, m); g->s.world = ident; g->s.unit = 1; g->s.scale = 1; g->s.comp = g->s.compq = g->s.smooth = g->s.offset = g->s.hint = 0; g->s.interp = 3; g->s.contrast = 4;
    if (g->s.clipped) { if (g->s.lim) rgn_and(&g->s.limit, &g->s.clip); else rgn_copy(&g->s.limit, &g->s.clip); g->s.lim = true; g->s.clipped = false; g->s.clip.n = 0; } return Ok; }
GI(BeginContainer) { NEED(arg(c, 0), arg(c, 1), arg(c, 2)); const RF d = rect_at(arg(c, 1), 0, ints), s = rect_at(arg(c, 2), 0, ints); return box_begin(GR, &d, &s, I32(3), P(u32, 4)); }
G(BeginContainer2) { NEED(arg(c, 0)); return box_begin(GR, NULL, NULL, 2, P(u32, 1)); }
G(EndContainer) { NEED(arg(c, 0)); state_pop(GR, U32(1)); return Ok; }
G(Comment) { return Ok; }
// cắt
G(SetClipGraphics) { NEED(arg(c, 0), arg(c, 1)); Rgn b = { 0 }; const Gfx *s = P(Gfx, 1); if (s->s.clipped) rgn_copy(&b, &s->s.clip); else rgn_set(&b, all_plane); clip_mix(GR, &b, I32(2)); rgn_free(&b); return Ok; }
GI(SetClipRect) { NEED(arg(c, 0)); Node *n = rect_node((RF){ (float)V(1), (float)V(2), (float)V(3), (float)V(4) }); const u64 r = clip_node(GR, n, I32(5)); node_free(n); return r; }
G(SetClipPath) { NEED(arg(c, 0), arg(c, 1)); Node *n = path_node(PATH(1)); const u64 r = clip_node(GR, n, I32(2)); node_free(n); return r; }
G(SetClipRegion) { NEED(arg(c, 0), arg(c, 1)); return clip_node(GR, REG(1)->n, I32(2)); }
G(SetClipHrgn) { NEED(arg(c, 0)); Rgn g = { 0 }; if (!gdi_rgn_copy(arg(c, 1), &g)) return BadParam; if (U32(2) > 5) return BadParam; clip_mix(GR, &g, I32(2)); rgn_free(&g); return Ok; }
G(ResetClip) { NEED(arg(c, 0)); GR->s.clipped = false; GR->s.clip.n = 0; return Ok; }
GI(TranslateClip) { NEED(arg(c, 0)); if (GR->s.clipped) { const Mat m = device(GR); rgn_offset(&GR->s.clip, (int)lround(V(1) * m.m[0] + V(2) * m.m[2]), (int)lround(V(1) * m.m[1] + V(2) * m.m[3])); } return Ok; }
G(GetClip) { NEED(arg(c, 0), arg(c, 1)); Mat i; Region *r = REG(1); node_free(r->n); if (!GR->s.clipped) r->n = node_new(0); else { const bool ok = invert(device(GR), &i); r->n = node_from_rgn(&GR->s.clip, ok ? &i : NULL); } return Ok; }
static RF box_world(const Gfx *g, Rect b) { Mat i; if (!invert(device(g), &i)) return (RF){ 0, 0, 0, 0 }; return box_back(&i, b); }
GI(GetClipBounds) { NEED(arg(c, 0), arg(c, 1)); rect_put(arg(c, 1), 0, GR->s.clipped ? box_world(GR, rgn_box(&GR->s.clip)) : box_world(GR, all_plane), ints); return Ok; }
GI(GetVisibleClipBounds) { NEED(arg(c, 0), arg(c, 1)); rect_put(arg(c, 1), 0, box_world(GR, target_box(GR)), ints); return Ok; }
G(IsClipEmpty) { NEED(arg(c, 0)); OUT(i32, 1, GR->s.clipped && !GR->s.clip.n); }
G(IsVisibleClipEmpty) { NEED(arg(c, 0)); OUT(i32, 1, rect_empty(target_box(GR))); }
GI(IsVisiblePoint) { NEED(arg(c, 0), arg(c, 3)); const Mat m = device(GR); const V2 v = at(&m, V(1), V(2)); const Rect b = target_box(GR); *P(i32, 3) = rect_has(b, (int)floor(v.x), (int)floor(v.y)) && (!GR->s.clipped || rgn_hit(&GR->s.clip, v.x, v.y)) && (!GR->s.lim || rgn_hit(&GR->s.limit, v.x, v.y)); return Ok; }
GI(IsVisibleRect) { NEED(arg(c, 0), arg(c, 5)); const Mat m = device(GR); Node *n = rect_node((RF){ (float)V(1), (float)V(2), (float)V(3), (float)V(4) }); Rgn g = { 0 }; node_rgn(n, &m, &g); rgn_and_rect(&g, target_box(GR)); if (GR->s.clipped) rgn_and(&g, &GR->s.clip); if (GR->s.lim) rgn_and(&g, &GR->s.limit); *P(i32, 5) = g.n > 0; rgn_free(&g); node_free(n); return Ok; }

// vẽ và tô
G(GraphicsClear) { NEED(arg(c, 0)); Gfx *g = GR; const Mask m = { g->rec ? rect_and(target_box(g), g->rec->rec->dev) : target_box(g), NULL }; if (rect_empty(m.box)) return Ok; const int was = g->s.comp; g->s.comp = 1; Paint p = { .solid = true, .color = U32(1) }; const u64 r = emit(g, &m, &p); g->s.comp = was; return r; }
#define SHAPE(N, need, make) GI(Draw##N) { NEED(arg(c, 0), arg(c, 1)); if (!(need)) return BadParam; Path p = { .fresh = true }; u64 r = (make); if (!r) r = draw_path(GR, P(Pen, 1), &p); free(p.p); free(p.t); return r; }
#define SOLID(N, need, mode, make) GI(Fill##N) { NEED(arg(c, 0), arg(c, 1)); if (!(need)) return BadParam; Path p = { .fresh = true, .fill = (mode) }; u64 r = (make); if (!r) r = fill_path(GR, BR(1), &p); free(p.p); free(p.t); return r; }
SHAPE(Line, 1, (path_pt(&p, V(2), V(3), 0), path_pt(&p, V(4), V(5), 1), Ok))
static u64 add_lines(Path *p, u64 pts, int n, bool ints) { PF *q = points(pts, n, ints); if (!q || n < 2) { free(q); return BadParam; } for (int i = 0; i < n; i++) path_pt(p, q[i].x, q[i].y, 1); free(q); return Ok; }
SHAPE(Lines, 1, add_lines(&p, arg(c, 2), I32(3), ints))
SHAPE(Arc, 1, (path_arc(&p, V(2), V(3), V(4), V(5), R(6), R(7)), Ok))
SHAPE(Bezier, 1, (path_pt(&p, V(2), V(3), 0), path_pt(&p, V(4), V(5), 3), path_pt(&p, V(6), V(7), 3), path_pt(&p, V(8), V(9), 3), Ok))
SHAPE(Beziers, 1, add_beziers(&p, arg(c, 2), I32(3), ints))
SHAPE(Rectangle, 1, (path_rect(&p, V(2), V(3), V(4), V(5)), Ok))
SHAPE(Rectangles, 1, add_rects(&p, arg(c, 2), I32(3), ints))
SHAPE(Ellipse, 1, (path_oval(&p, V(2), V(3), V(4), V(5)), Ok))
SHAPE(Pie, 1, (path_pie(&p, V(2), V(3), V(4), V(5), R(6), R(7)), Ok))
SHAPE(Polygon, 1, add_polygon(&p, arg(c, 2), I32(3), ints, 2))
SHAPE(Curve, 1, add_curve(&p, arg(c, 2), I32(3), ints, 0, I32(3) - 1, .5, false))
SHAPE(Curve2, 1, add_curve(&p, arg(c, 2), I32(3), ints, 0, I32(3) - 1, R(4), false))
SHAPE(Curve3, 1, add_curve(&p, arg(c, 2), I32(3), ints, I32(4), I32(5), R(6), false))
SHAPE(ClosedCurve, 1, add_curve(&p, arg(c, 2), I32(3), ints, 0, I32(3), .5, true))
SHAPE(ClosedCurve2, 1, add_curve(&p, arg(c, 2), I32(3), ints, 0, I32(3), R(4), true))
G(DrawPath) { NEED(arg(c, 0), arg(c, 1), arg(c, 2)); return draw_path(GR, P(Pen, 1), PATH(2)); }
SOLID(Rectangle, 1, 0, (path_rect(&p, V(2), V(3), V(4), V(5)), Ok))
SOLID(Rectangles, 1, 1, add_rects(&p, arg(c, 2), I32(3), ints))
SOLID(Polygon, 1, I32(4), add_polygon(&p, arg(c, 2), I32(3), ints, 2))
SOLID(Polygon2, 1, 0, add_polygon(&p, arg(c, 2), I32(3), ints, 2))
SOLID(Ellipse, 1, 0, (path_oval(&p, V(2), V(3), V(4), V(5)), Ok))
SOLID(Pie, 1, 0, (path_pie(&p, V(2), V(3), V(4), V(5), R(6), R(7)), Ok))
SOLID(ClosedCurve, 1, 0, add_curve(&p, arg(c, 2), I32(3), ints, 0, I32(3), .5, true))
SOLID(ClosedCurve2, 1, I32(5), add_curve(&p, arg(c, 2), I32(3), ints, 0, I32(3), R(4), true))
G(FillPath) { NEED(arg(c, 0), arg(c, 1), arg(c, 2)); return fill_path(GR, BR(1), PATH(2)); }
G(FillRegion) { NEED(arg(c, 0), arg(c, 1), arg(c, 2)); Gfx *g = GR; const Mat m = device(g); Rgn r = { 0 }; node_rgn(REG(2)->n, &m, &r); rgn_and_rect(&r, target_box(g)); Paint p; const Mat d = device_mid(g); u64 e = paint_brush(&p, BR(1), &d, g) ? Ok : NoMemory; for (int i = 0; !e && i < r.n; i++) { const Mask k = { r.r[i], NULL }; e = emit(g, &k, &p); } paint_done(&p); rgn_free(&r); return e; }

// ======== vẽ ảnh ========
static u64 meta_draw(Gfx *g, const Img *m, const PF q[3]) { // metafile: phát vào hai mặt nền đen và trắng rồi suy ra alpha
    if (!m->meta) return m->rec ? Ok : BadParam; const Mat d = device(g); const V2 a = at(&d, q[0].x, q[0].y), b = at(&d, q[1].x, q[1].y), e = at(&d, q[2].x, q[2].y); const int w = (int)ceil(hypot(b.x - a.x, b.y - a.y)), h = (int)ceil(hypot(e.x - a.x, e.y - a.y)); if (w < 1 || h < 1 || w > 8192 || h > 8192) return Ok;
    Img *o = img_new(w, h, F32ARGB, 0, NULL); if (!o) return NoMemory; Surf *s[2] = { 0 }; Cpu *c = &self->cpu;
    for (int k = 0; k < 2; k++) {
        const u64 z = 0, dc = guest_call(c, api_address("gdi32", "CreateCompatibleDC"), 1, &z); if (!(s[k] = surf_new(w, h)) || !dc) break; surf_ref(s[k]); const u64 bmp = gdi_bitmap_of(s[k]); gdi_select(dc, bmp); gdi_fill_color(dc, (Rect){ 0, 0, w, h }, k ? 0xffffff : 0); const Rect r = { 0, 0, w, h };
        if (m->wmf) { const u64 mm[2] = { dc, 8 }, ex[4] = { dc, (u64)(i64)(m->bounds.r - m->bounds.l), (u64)(i64)(m->bounds.b - m->bounds.t), 0 }, og[4] = { dc, (u64)(i64)m->bounds.l, (u64)(i64)m->bounds.t, 0 }, vx[4] = { dc, (u64)w, (u64)h, 0 }, pl[2] = { dc, m->meta }; guest_call(c, api_address("gdi32", "SetMapMode"), 2, mm); guest_call(c, api_address("gdi32", "SetWindowExtEx"), 4, ex); guest_call(c, api_address("gdi32", "SetWindowOrgEx"), 4, og); guest_call(c, api_address("gdi32", "SetViewportExtEx"), 4, vx); guest_call(c, api_address("gdi32", "PlayMetaFile"), 2, pl); }
        else { const u64 x[3] = { dc, m->meta, (u64)&r }; guest_call(c, api_address("gdi32", "PlayEnhMetaFile"), 3, x); }
        guest_call(c, api_address("gdi32", "DeleteDC"), 1, &dc); guest_call(c, api_address("gdi32", "DeleteObject"), 1, &bmp);
    }
    for (int y = 0; s[0] && s[1] && y < h; y++) { const u32 *k = (const u32 *)(const void *)(s[0]->top + (ptrdiff_t)y * s[0]->pitch), *l = (const u32 *)(const void *)(s[1]->top + (ptrdiff_t)y * s[1]->pitch); u32 *t = (u32 *)(void *)img_line(o, y); for (int x = 0; x < w; x++) { const int al = 255 - ((int)(l[x] >> 8 & 255) - (int)(k[x] >> 8 & 255)); t[x] = al <= 0 ? 0 : unmul((u32)MIN(al, 255) << 24 | (k[x] & 0xffffff)); } }
    surf_unref(s[0]); surf_unref(s[1]);
    Mat t; const PF box[3] = { { (float)a.x, (float)a.y }, { (float)b.x, (float)b.y }, { (float)e.x, (float)e.y } }; mat_para((RF){ 0, 0, (float)w, (float)h }, box, &t); Paint p = { .im = o, .soft = !(m_plain(&t) && fabsf(t.m[0] - 1) < 1e-4f && fabsf(t.m[3] - 1) < 1e-4f), .half = true }; u64 r = Ok;
    if (invert(t, &p.inv) && paint_copy(&p, o, 0, 0, w, h)) { Poly z = { 0 }; const V2 v[4] = { a, b, { b.x + e.x - a.x, b.y + e.y - a.y }, e }; for (int i = 0; i < 4; i++) poly_pt(&z, v[i]); poly_end(&z, true); Mask k; if (raster(&z, true, false, target_box(g), &k)) { r = emit(g, &k, &p); free(k.px); } poly_free(&z); }
    paint_done(&p); img_free(o); return r;
}
static Img *shrink(const Paint *p, double kx, double ky, int *ow, int *oh) { // thu nhỏ bằng trung bình diện tích trước khi nội suy
    const int w = MAX((int)ceil(p->cw / kx), 1), h = MAX((int)ceil(p->ch / ky), 1); Img *o = img_new(w, h, F32ARGB, 0, NULL); if (!o) return NULL;
    for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) {
        const double x0 = (double)x * p->cw / w, x1 = (double)(x + 1) * p->cw / w, y0 = (double)y * p->ch / h, y1 = (double)(y + 1) * p->ch / h; double s[4] = { 0 }, all = 0;
        for (int v = (int)y0; v < y1 && v < p->ch; v++) for (int u = (int)x0; u < x1 && u < p->cw; u++) { const double k = (MIN(x1, u + 1.) - MAX(x0, (double)u)) * (MIN(y1, v + 1.) - MAX(y0, (double)v)); const u32 q = p->copy[(size_t)v * (size_t)p->cw + (size_t)u]; const double a = (q >> 24) * k; all += k; s[3] += a; for (int z = 0; z < 3; z++) s[z] += (q >> z * 8 & 255) * a; }
        ((u32 *)(void *)img_line(o, y))[x] = s[3] <= 0 || all <= 0 ? 0 : (u32)(s[3] / all + .5) << 24 | (u32)(s[2] / s[3] + .5) << 16 | (u32)(s[1] / s[3] + .5) << 8 | (u32)(s[0] / s[3] + .5);
    }
    *ow = w; *oh = h; return o;
}
static u64 image_draw(Gfx *g, const Img *m, const PF q[3], RF s, int unit, const Attr *at_) { // q: trên trái, trên phải, dưới trái theo hệ thế giới
    if (!m) return BadParam; for (int i = 0; i < 3; i++) if (!(fabsf(q[i].x) < 0x1p30f && fabsf(q[i].y) < 0x1p30f)) return Overflow; if (m->type == 2) return meta_draw(g, m, q); if (unit != 2) return unit > 2 && unit <= 6 ? NotImpl : BadParam; // GDI+ chỉ nhận vùng nguồn tính bằng điểm ảnh
    if (s.w == 0 || s.h == 0) return Ok;
    Mat t, d = device(g); PF e[3] = { q[0], q[1], q[2] }; if (s.w < 0) s.x += s.w, s.w = -s.w, e[0] = q[1], e[1] = q[0], e[2] = (PF){ q[2].x + q[1].x - q[0].x, q[2].y + q[1].y - q[0].y }; if (s.h < 0) { const PF a = e[0], b = e[1], z = e[2]; s.y += s.h; s.h = -s.h; e[0] = z; e[1] = (PF){ z.x + b.x - a.x, z.y + b.y - a.y }; e[2] = a; }
    const int x0 = (int)floorf(s.x + 1e-3f), y0 = (int)floorf(s.y + 1e-3f), x1 = (int)ceilf(s.x + s.w - 1e-3f), y1 = (int)ceilf(s.y + s.h - 1e-3f); if ((i64)(x1 - x0) * (y1 - y0) > 1 << 28 || x1 <= x0 || y1 <= y0) return BadParam;
    if (!mat_para((RF){ s.x - (float)x0, s.y - (float)y0, s.w, s.h }, e, &t)) return Ok;
    t = mul(t, d); Paint p = { .im = m, .half = offset_half(g) }; if (!invert(t, &p.inv)) return Ok;
    p.adj = pick_adjust(at_, 1); const bool one = m_plain(&t) && fabsf(t.m[0] - 1) < 1e-4f && fabsf(t.m[3] - 1) < 1e-4f && fabsf(t.m[4] - roundf(t.m[4])) < 1e-3f && fabsf(t.m[5] - roundf(t.m[5])) < 1e-3f; p.soft = !one && g->s.interp != 5; if (one) p.half = true;
    u64 r = Ok; if (!paint_copy(&p, m, x0, y0, x1 - x0, y1 - y0)) return NoMemory;
    const double kx = hypot(p.inv.m[0], p.inv.m[2]), ky = hypot(p.inv.m[1], p.inv.m[3]); // số điểm nguồn trên một điểm đích
    if (p.soft && (kx > 1.5 || ky > 1.5) && g->s.interp != 5) { int w, h; Img *o = shrink(&p, MAX(kx, 1), MAX(ky, 1), &w, &h); if (o) { p.inv = mul(p.inv, m_scale((double)w / p.cw, (double)h / p.ch)); free(p.copy); p.copy = (u32 *)(void *)o->scan; o->own = false; img_free(o); p.cw = w; p.ch = h; } }
    if (!offset_half(g) && !one) { if (!p.soft) {} else p.half = true; } // lấy mẫu theo tâm điểm ảnh cho đều hai mép
    Poly z = { 0 }; const V2 a = at(&d, e[0].x, e[0].y), b = at(&d, e[1].x, e[1].y), f = at(&d, e[2].x, e[2].y), v[4] = { a, b, { b.x + f.x - a.x, b.y + f.y - a.y }, f }; for (int i = 0; i < 4; i++) poly_pt(&z, v[i]); poly_end(&z, true);
    Mask k; if (raster(&z, true, smooth(g) && !m_plain(&t), target_box(g), &k)) { r = emit(g, &k, &p); free(k.px); }
    poly_free(&z); paint_done(&p); return r;
}
static u64 image_rect(Gfx *g, const Img *m, double x, double y, double w, double h, RF s, int unit, const Attr *a) { const PF q[3] = { { (float)x, (float)y }, { (float)(x + w), (float)y }, { (float)x, (float)(y + h) } }; return image_draw(g, m, q, s, unit, a); }
static RF whole(const Img *m) { return (RF){ 0, 0, m ? (float)m->w : 0, m ? (float)m->h : 0 }; }
static void natural(const Gfx *g, const Img *m, double *w, double *h) { *w = m->w * unit_px(g, 4, false) / MAX(m->dx, 1) / unit_px(g, g->s.unit, false); *h = m->h * unit_px(g, 4, true) / MAX(m->dy, 1) / unit_px(g, g->s.unit, true); }
#define IMG_ Img *m = image(arg(c, 1)); NEED(arg(c, 0), m != NULL)
GI(DrawImage) { IMG_; double w, h; natural(GR, m, &w, &h); return image_rect(GR, m, V(2), V(3), w, h, whole(m), 2, NULL); }
GI(DrawImageRect) { IMG_; return image_rect(GR, m, V(2), V(3), V(4), V(5), whole(m), 2, NULL); }
GI(DrawImagePoints) { IMG_; if (I32(3) != 3) return I32(3) == 4 ? NotImpl : BadParam; PF *q = points(arg(c, 2), 3, ints); if (!q) return BadParam; const u64 r = image_draw(GR, m, q, whole(m), 2, NULL); free(q); return r; }
GI(DrawImagePointRect) { IMG_; const RF s = { (float)V(4), (float)V(5), (float)V(6), (float)V(7) }; const double k = unit_px(GR, 4, false) / MAX(m->dx, 1) / unit_px(GR, GR->s.unit, false); return image_rect(GR, m, V(2), V(3), s.w * k, s.h * k, s, I32(8), NULL); }
GI(DrawImageRectRect) { IMG_; return image_rect(GR, m, V(2), V(3), V(4), V(5), (RF){ (float)V(6), (float)V(7), (float)V(8), (float)V(9) }, I32(10), P(Attr, 11)); }
GI(DrawImagePointsRect) { IMG_; if (I32(3) != 3) return I32(3) == 4 ? NotImpl : BadParam; PF *q = points(arg(c, 2), 3, ints); if (!q) return BadParam; const u64 r = image_draw(GR, m, q, (RF){ (float)V(4), (float)V(5), (float)V(6), (float)V(7) }, I32(8), P(Attr, 9)); free(q); return r; }
G(DrawImageFX) { IMG_; const RF s = arg(c, 2) ? *P(RF, 2) : whole(m); PF q[3] = { { s.x, s.y }, { s.x + s.w, s.y }, { s.x, s.y + s.h } }; if (arg(c, 3)) for (int i = 0; i < 3; i++) { const V2 v = at(MAT(3), q[i].x, q[i].y); q[i] = (PF){ (float)v.x, (float)v.y }; } if (arg(c, 4)) return NotImpl; return image_draw(GR, m, q, s, I32(6), P(Attr, 5)); }
G(CreateCachedBitmap) { const Img *m = image(arg(c, 0)); NEED(m != NULL, arg(c, 2)); return (*P(Img *, 2) = img_convert(m, 0, 0, m->w, m->h, F32ARGB)) ? Ok : NoMemory; }
G(DeleteCachedBitmap) { NEED(arg(c, 0)); img_free(P(Img, 0)); return Ok; }
G(DrawCachedBitmap) { IMG_; const Mat was = GR->s.world; const V2 v = { I32(2) + was.m[4], I32(3) + was.m[5] }; GR->s.world = ident; const u64 r = image_rect(GR, m, v.x, v.y, m->w, m->h, whole(m), 2, NULL); GR->s.world = was; return r; }

// ======== ảnh ========
static u8 *file_all(const u16 *name, u64 *n) { char w[4096], h[4096]; struct stat st; w2a(name, -1, w, sizeof w); if (!path_host(w, h, sizeof h)) return NULL; const int fd = open(h, O_RDONLY | O_CLOEXEC); if (fd < 0) return NULL; u8 *b = NULL; if (!fstat(fd, &st) && S_ISREG(st.st_mode) && st.st_size < 1 << 30 && (b = malloc((size_t)st.st_size + 1))) { u64 k = 0; ssize_t r; while (k < (u64)st.st_size && (r = read(fd, b + k, (size_t)st.st_size - k)) > 0) k += (u64)r; *n = k; } close(fd); return b; }
static u8 *stream_all(void *s, u64 *n) { u8 *b = NULL; u64 at_ = 0, cap = 0; const u64 seek[3] = { 0, 0, 0 }; com_call(s, 5, 3, seek); for (;;) { if (at_ + 65536 > cap) { cap = cap * 2 + 65536 * 2; u8 *p = realloc(b, cap); if (!p) break; b = p; } u32 got = 0; const u64 a[3] = { (u64)b + at_, 65536, (u64)&got }; const u32 e = com_call(s, 3, 3, a); at_ += got; if ((e && e != 1) || !got || at_ > 1u << 30) break; } *n = at_; return b; }
static u64 load_file(const u16 *name, Img **o) { if (!name || !o) return BadParam; u64 n = 0; u8 *b = file_all(name, &n); if (!b) return NoFile; const u64 r = img_load(b, n, o); free(b); return r; }
static u64 load_stream(void *s, Img **o) { // ảnh đọc từ đầu luồng, riêng metafile đọc từ chỗ luồng đang đứng
    if (!s || !o) return BadParam; i64 here = 0; const u64 ask[3] = { 0, 1, (u64)&here }; if (com_call(s, 5, 3, ask)) here = 0; u64 n = 0; u8 *b = stream_all(s, &n); if (b && here > 0 && (u64)here < n && !img_kind(b, n)) { memmove(b, b + here, n - (u64)here); n -= (u64)here; }
    if (!b) return NoMemory; const u64 r = img_load(b, n, o); free(b); return r == UnknownFormat ? BadParam : r; }
G(LoadImageFromFile) { const u64 r = load_file(P(u16, 0), P(Img *, 1)); return r == UnknownFormat ? NoMemory : r; } // GDI+ báo OutOfMemory cho tệp không phải ảnh
#define g_LoadImageFromFileICM g_LoadImageFromFile
#define g_LoadImageFromStreamICM g_LoadImageFromStream
#define g_CreateBitmapFromFileICM g_CreateBitmapFromFile
#define g_CreateBitmapFromStreamICM g_CreateBitmapFromStream
G(LoadImageFromStream) { const u64 r = load_stream(P(void, 0), P(Img *, 1)); return r == BadParam && arg(c, 0) && arg(c, 1) ? NoMemory : r; }
G(CreateBitmapFromFile) { const u64 r = load_file(P(u16, 0), P(Img *, 1)); return r == NoFile || r == UnknownFormat ? BadParam : r; }
G(CreateBitmapFromStream) { return load_stream(P(void, 0), P(Img *, 1)); }
G(CreateBitmapFromScan0) { NEED(arg(c, 5)); *P(u64, 5) = 0; const int w = I32(0), h = I32(1), st = I32(2); const u32 f = U32(3); if (w <= 0 || h <= 0 || !fmt_ok(f) || (arg(c, 4) && (st & 3 || !st))) return BadParam; return (*P(Img *, 5) = img_new(w, h, f, st, P(u8, 4))) ? Ok : NoMemory; }
G(CreateBitmapFromGraphics) { NEED(arg(c, 2), arg(c, 3)); Img *m = img_new(I32(0), I32(1), F32PARGB, 0, NULL); if (!m) return BadParam; m->dx = P(Gfx, 2)->dx; m->dy = P(Gfx, 2)->dy; *P(Img *, 3) = m; return Ok; }
static Img *img_surf(const Surf *s, bool alpha) { // từ mặt ảnh của GDI
    Img *m = img_new(s->w, s->h, s->bpp == 24 ? F24RGB : s->bpp == 16 ? s->fmt == F565 ? F16_565 : F16_555 : s->bpp == 8 ? F8IDX : s->bpp == 4 ? F4IDX : s->bpp == 1 ? F1IDX : alpha ? F32ARGB : F32RGB, 0, NULL); if (!m) return NULL;
    if (s->bpp <= 8) { for (int i = 0; i < 256; i++) m->pal[i] = s->pal[i] | 0xff000000; m->npal = 1 << s->bpp; }
    for (int y = 0; y < s->h; y++) memcpy(img_line(m, y), s->top + (ptrdiff_t)y * s->pitch, (size_t)MIN(m->stride, abs(s->pitch)));
    if (m->fmt == F32RGB) for (int y = 0; y < s->h; y++) for (int x = 0; x < s->w; x++) ((u32 *)(void *)img_line(m, y))[x] |= 0xff000000;
    m->kind = 0; return m;
}
G(CreateBitmapFromHBITMAP) { NEED(arg(c, 0), arg(c, 2)); gui_lock(); const Surf *s = surf_from_bitmap(arg(c, 0)); Img *m = s ? img_surf(s, false) : NULL; gui_unlock(); *P(Img *, 2) = m; return m ? Ok : s ? NoMemory : BadParam; }
G(CreateBitmapFromGdiDib) { NEED(arg(c, 0), arg(c, 1), arg(c, 2)); const u8 *h = P(u8, 0); u32 v[10]; memcpy(v, h, 40); const int bpp = (int)(v[3] >> 16), w = (i32)v[1], hh = abs((i32)v[2]); if (v[0] < 40 || w <= 0 || w > 32768 || hh > 32768) return BadParam; const u32 cols = bpp <= 8 ? v[8] ? v[8] : 1u << bpp : v[4] == 3 && v[0] == 40 ? 3 : 0; const u64 head = v[0] + cols * 4ull, bits = v[4] == 1 || v[4] == 2 ? v[5] : ((u64)w * (u64)bpp + 31) / 32 * 4 * (u64)hh; if (cols > 256) return BadParam; u8 *t = malloc(head + bits); if (!t) return NoMemory; memcpy(t, h, head); memcpy(t + head, P(void, 1), bits); const u64 b = gdi_bitmap_from_dib(t, head + bits); free(t); if (!b) return BadParam; gui_lock(); const Surf *s = surf_from_bitmap(b); Img *m = s ? img_surf(s, false) : NULL; gui_unlock(); guest_call(c, api_address("gdi32", "DeleteObject"), 1, &b); *P(Img *, 2) = m; return m ? Ok : NoMemory; }
G(CreateBitmapFromHICON) { NEED(arg(c, 0), arg(c, 1)); gui_lock(); const Surf *s = gui_icon_surf(arg(c, 0)); Img *m = s ? img_new(s->w, s->h, F32ARGB, 0, NULL) : NULL; if (m) for (int y = 0; y < s->h; y++) row_get(F32PARGB, s->top + (ptrdiff_t)y * s->pitch, 0, s->w, NULL, (u32 *)(void *)img_line(m, y)); gui_unlock(); if (!m) return BadParam; *P(Img *, 1) = m; return Ok; }
G(CreateBitmapFromResource) { NEED(arg(c, 1), arg(c, 2)); const u64 h = gui_load_bitmap(arg(c, 0), arg(c, 1)); if (!h) return BadParam; gui_lock(); const Surf *s = surf_from_bitmap(h); Img *m = s ? img_surf(s, false) : NULL; gui_unlock(); guest_call(c, api_address("gdi32", "DeleteObject"), 1, &h); *P(Img *, 2) = m; return m ? Ok : NoMemory; }
static Surf *surf_of(const Img *m, bool back, u32 bg) { Surf *s = surf_new(m->w, m->h); if (!s) return NULL; for (int y = 0; y < m->h; y++) { u32 *d = (u32 *)(void *)(s->top + (ptrdiff_t)y * s->pitch); row_get(m->fmt, img_line(m, y), 0, m->w, m->pal, d); for (int x = 0; x < m->w; x++) { const u32 v = premul(d[x]), k = 255 - (v >> 24); if (!back || !k) { d[x] = v; continue; } u32 o = 0; for (int z = 0; z < 32; z += 8) o |= MIN((v >> z & 255) + ((bg >> z & 255) * k + 127) / 255, 255u) << z; d[x] = o; } } return s; }
G(CreateHBITMAPFromBitmap) { const Img *m = image(arg(c, 0)); NEED(m != NULL, arg(c, 1)); if (m->type != 1) return BadParam; Surf *s = surf_of(m, true, premul(U32(2))); if (!s) return NoMemory; *P(u64, 1) = gdi_bitmap_of(s); return Ok; }
G(CreateHICONFromBitmap) { const Img *m = image(arg(c, 0)); NEED(m != NULL, arg(c, 1)); if (m->type != 1) return BadParam; Surf *s = surf_of(m, false, 0); if (!s) return NoMemory; *P(u64, 1) = gui_icon_from(s); return Ok; }
GI(CloneBitmapArea) { const Img *m = image(arg(c, 5)); NEED(m != NULL, arg(c, 6)); if (m->type != 1) return BadParam; u32 f = U32(4); if (!fmt_ok(f)) f = m->fmt; Img *o = img_convert(m, (int)V(0), (int)V(1), (int)V(2), (int)V(3), f); *P(Img *, 6) = o; return o ? Ok : NoMemory; }
G(CloneImage) { const Img *m = image(arg(c, 0)); NEED(m != NULL, arg(c, 1)); if (m->type == 2) { if (m->rec) return NotImpl; const u64 a[2] = { m->meta, 0 }; const u64 h = guest_call(c, api_address("gdi32", m->wmf ? "CopyMetaFileW" : "CopyEnhMetaFileW"), 2, a); Img *o = h ? malloc(sizeof *o) : NULL; if (!o) return NoMemory; *o = *m; o->meta = h; o->props = NULL; o->nprops = 0; *P(Img *, 1) = o; return Ok; } Img *o = img_convert(m, 0, 0, m->w, m->h, m->fmt); if (!o) return NoMemory; o->flags = m->flags; o->kind = m->kind; o->frame = m->frame; for (int i = 0; i < m->nprops; i++) prop_set(o, m->props[i].id, m->props[i].type, m->props[i].data, m->props[i].len); if (m->file && (o->file = malloc(m->filen))) memcpy(o->file, m->file, m->filen), o->filen = m->filen, o->frames = m->frames; *P(Img *, 1) = o; return Ok; }
G(DisposeImage) { Img *m = image(arg(c, 0)); NEED(m != NULL); if (m->rec) { Gfx *g = m->gfx; rec_end(c, m); if (g) g->rec = NULL; } if (m->type == 2 && m->meta) guest_call(c, api_address("gdi32", m->wmf ? "DeleteMetaFile" : "DeleteEnhMetaFile"), 1, &m->meta); img_free(m); return Ok; }
#define IM0 Img *m = image(arg(c, 0)); NEED(m != NULL)
G(GetImageBounds) { IM0; NEED(arg(c, 1), arg(c, 2)); *P(RF, 1) = m->type == 2 ? (RF){ (float)m->bounds.l, (float)m->bounds.t, (float)m->w, (float)m->h } : whole(m); *P(i32, 2) = 2; return Ok; }
G(GetImageDimension) { IM0; NEED(arg(c, 1), arg(c, 2)); *P(float, 1) = (float)m->w; *P(float, 2) = (float)m->h; return Ok; }
G(GetImageType) { IM0; OUT(i32, 1, m->type); }
G(GetImageWidth) { IM0; OUT(u32, 1, m->w); }
G(GetImageHeight) { IM0; OUT(u32, 1, m->h); }
G(GetImageHorizontalResolution) { IM0; OUT(float, 1, m->dx); }
G(GetImageVerticalResolution) { IM0; OUT(float, 1, m->dy); }
G(GetImageFlags) { IM0; OUT(u32, 1, m->flags); }
static Guid kind_guid(int k, const Img *m) { static const u8 last[7] = { 0xaa, 0xab, 0xaf, 0xae, 0xb0, 0xb1, 0xb5 }; return (Guid){ 0xb96b3c00u | (k == 100 ? 0xacu : k == 101 ? 0xadu : m && m->type == 2 ? m->wmf ? 0xadu : 0xacu : last[k]), 0x0728, 0x11d3, { 0x9d, 0x7b, 0, 0, 0xf8, 0x1e, 0xf3, 0x2e } }; }
G(GetImageRawFormat) { IM0; NEED(arg(c, 1)); *P(Guid, 1) = kind_guid(m->kind, m); return Ok; }
G(GetImagePixelFormat) { IM0; OUT(u32, 1, m->fmt); }
G(GetImagePaletteSize) { IM0; OUT(i32, 1, m->npal ? 8 + m->npal * 4 : 12); }
G(GetImagePalette) { IM0; NEED(arg(c, 1)); if (I32(2) < 8 + m->npal * 4) return BadParam; P(u32, 1)[0] = (u32)m->palflags; P(u32, 1)[1] = (u32)m->npal; memcpy(P(u32, 1) + 2, m->pal, (size_t)m->npal * 4); return Ok; }
G(SetImagePalette) { IM0; NEED(arg(c, 1)); const u32 n = P(u32, 1)[1]; if (!n || n > 256) return BadParam; m->palflags = (int)P(u32, 1)[0]; if (m->fmt & 0x10000) m->npal = (int)n; memcpy(m->pal, P(u32, 1) + 2, n * 4); return Ok; }
G(GetImageThumbnail) { IM0; NEED(arg(c, 3)); int w = I32(1), h = I32(2); if (!w || !h) w = h = 120; Img *o = img_new(w, h, F32PARGB, 0, NULL); if (!o) return NoMemory; Gfx *g = gfx_new(0, o); if (g) { g->s.interp = 7; image_rect(g, m, 0, 0, w, h, whole(m), 2, NULL); free(g); } *P(Img *, 3) = o; return Ok; }
G(BitmapGetPixel) { IM0; NEED(arg(c, 3)); if (U32(1) >= (u32)m->w || U32(2) >= (u32)m->h || !m->scan) return BadParam; *P(u32, 3) = img_at(m, I32(1), I32(2)); return Ok; }
G(BitmapSetPixel) { IM0; if (U32(1) >= (u32)m->w || U32(2) >= (u32)m->h || !m->scan || m->fmt & 0x10000) return BadParam; const u32 v = U32(3); row_put(m->fmt, img_line(m, I32(2)), I32(1), 1, m->pal, m->npal, &v); return Ok; }
G(BitmapSetResolution) { IM0; if (!(R(1) > 0) || !(R(2) > 0)) return BadParam; m->dx = argf(c, 1); m->dy = argf(c, 2); return Ok; }
typedef struct { u32 w, h; i32 stride; u32 fmt; u8 *scan; u64 reserved; } LockData;
G(BitmapLockBits) {
    IM0; NEED(arg(c, 4)); LockData *d = P(LockData, 4); if (m->type != 1) return BadParam; if (m->locked) return WrongState;
    Rect r = { 0, 0, m->w, m->h }; if (arg(c, 1)) { const i32 *q = P(i32, 1); r = (Rect){ q[0], q[1], q[0] + q[2], q[1] + q[3] }; } const u32 mode = U32(2), f = U32(3); if (rect_empty(r) || r.l < 0 || r.t < 0 || r.r > m->w || r.b > m->h || !fmt_ok(f)) return BadParam;
    const int w = r.r - r.l, h = r.b - r.t, bits = fmt_bits(f); const bool direct = f == m->fmt && !(mode & 4) && !(r.l * bits & 7);
    d->w = (u32)w; d->h = (u32)h; d->fmt = f; m->lock = r; m->lockfmt = f; m->lockmode = mode; m->locked = true;
    if (direct) { d->stride = m->stride; d->scan = img_line(m, r.t) + r.l * bits / 8; m->lockbuf = NULL; m->lockstride = 0; return Ok; }
    if (!(mode & 4)) { d->stride = (w * bits + 31) / 32 * 4; if (!(m->lockbuf = calloc((size_t)d->stride, (size_t)h))) { m->locked = false; return NoMemory; } d->scan = m->lockbuf; } else if (!d->scan) { m->locked = false; return BadParam; }
    m->lockstride = d->stride;
    if (mode & 1) { u32 *t = malloc((size_t)w * 4); if (!t) { m->locked = false; return NoMemory; } for (int y = 0; y < h; y++) { u8 *o = d->scan + (ptrdiff_t)y * d->stride; if (f == m->fmt && bits >= 8) { memcpy(o, img_line(m, r.t + y) + r.l * bits / 8, (size_t)w * (size_t)bits / 8); continue; } row_get(m->fmt, img_line(m, r.t + y), r.l, w, m->pal, t); row_put(f, o, 0, w, m->pal, m->npal, t); } free(t); }
    return Ok;
}
G(BitmapUnlockBits) {
    IM0; NEED(arg(c, 1)); const LockData *d = P(LockData, 1); if (!m->locked) return WrongState; m->locked = false; if (!m->lockstride) return Ok;
    const Rect r = m->lock; const int w = r.r - r.l, h = r.b - r.t, bits = fmt_bits(m->lockfmt); const u8 *s = m->lockbuf ? m->lockbuf : d->scan;
    if (m->lockmode & 2) { u32 *t = malloc((size_t)w * 4); for (int y = 0; t && y < h; y++) { const u8 *l = s + (ptrdiff_t)y * m->lockstride; if (m->lockfmt == m->fmt && bits >= 8) memcpy(img_line(m, r.t + y) + r.l * bits / 8, l, (size_t)w * (size_t)bits / 8); else { row_get(m->lockfmt, l, 0, w, m->pal, t); row_put(m->fmt, img_line(m, r.t + y), r.l, w, m->pal, m->npal, t); } } free(t); }
    free(m->lockbuf); m->lockbuf = NULL; m->lockstride = 0; return Ok;
}
G(ImageRotateFlip) { // 0..3 xoay phải từng 90 độ, cộng 4 là lật ngang sau khi xoay
    IM0; const u32 k = U32(1); if (k > 7 || m->type != 1) return BadParam; const bool turn = k & 1; Img *o = img_new(turn ? m->h : m->w, turn ? m->w : m->h, m->fmt, 0, NULL); u32 *t = malloc((size_t)m->w * 4), *a = malloc((size_t)m->w * (size_t)m->h * 4); if (!o || !t || !a) { img_free(o); free(t); free(a); return NoMemory; }
    for (int y = 0; y < m->h; y++) { row_get(m->fmt, img_line(m, y), 0, m->w, m->pal, t); for (int x = 0; x < m->w; x++) { int X = x, Y = y; switch (k & 3) { case 1: X = m->h - 1 - y; Y = x; break; case 2: X = m->w - 1 - x; Y = m->h - 1 - y; break; case 3: X = y; Y = m->w - 1 - x; break; default: break; } if (k & 4) X = o->w - 1 - X; a[(size_t)Y * (size_t)o->w + (size_t)X] = t[x]; } }
    memcpy(o->pal, m->pal, sizeof o->pal); o->npal = m->npal; for (int y = 0; y < o->h; y++) row_put(o->fmt, img_line(o, y), 0, o->w, o->pal, o->npal, a + (size_t)y * (size_t)o->w);
    free(t); free(a); if (m->own) free(m->scan); m->scan = o->scan; m->stride = o->stride; m->own = true; m->w = o->w; m->h = o->h; if (turn) { const float d = m->dx; m->dx = m->dy; m->dy = d; } o->own = false; img_free(o); return Ok;
}
static const Guid dim_time = { 0x6aedbd6d, 0x3fb5, 0x418a, { 0x83, 0xa6, 0x7f, 0x45, 0x22, 0x9d, 0xc8, 0x72 } }, dim_page = { 0x7462dc86, 0x6180, 0x4c7e, { 0x8e, 0x3f, 0xee, 0x73, 0x33, 0xa7, 0xa4, 0x83 } };
G(ImageGetFrameDimensionsCount) { IM0; OUT(u32, 1, 1); }
G(ImageGetFrameDimensionsList) { IM0; NEED(arg(c, 1)); if (U32(2) < 1) return BadParam; *P(Guid, 1) = m->kind == IMG_GIF ? dim_time : dim_page; return Ok; }
G(ImageGetFrameCount) { IM0; NEED(arg(c, 1)); if (!guid_eq(P(Guid, 1), &dim_time) && !guid_eq(P(Guid, 1), &dim_page)) return Win32Error; OUT(u32, 2, m->frames); }
G(ImageSelectActiveFrame) { IM0; const int k = I32(2); if (k < 0 || k >= m->frames) return Win32Error; if (!m->file || k == m->frame) return Ok; ImgRaw r; if (m->kind == IMG_ICO) { u64 l; u8 *b = ico_pick(m->file, m->filen, k, &l); const bool ok = b && img_decode(b, l, 0, &r); free(b); if (!ok) return Win32Error; } else if (!img_decode(m->file, m->filen, k, &r)) return Win32Error; const int n = m->frames; Img t = { 0 }; img_take(&t, &r); if (!t.scan) return NoMemory; if (m->own) free(m->scan); m->scan = t.scan; m->own = true; m->stride = t.stride; m->w = t.w; m->h = t.h; m->fmt = t.fmt; memcpy(m->pal, t.pal, sizeof m->pal); m->npal = t.npal; m->frames = n; m->frame = k; for (int i = 0; i < t.nprops; i++) free(t.props[i].data); free(t.props); return Ok; }
G(ImageForceValidation) { IM0; return Ok; }
G(ImageSetAbort) { return Ok; }
#define g_FindFirstImageItem g_nyi
#define g_FindNextImageItem g_nyi
#define g_GetImageItemData g_nyi
G(GetPropertyCount) { IM0; OUT(u32, 1, m->nprops); }
G(GetPropertyIdList) { IM0; NEED(arg(c, 2)); if (U32(1) != (u32)m->nprops) return BadParam; for (int i = 0; i < m->nprops; i++) P(u32, 2)[i] = m->props[i].id; return Ok; }
static const struct Prop *prop_find(const Img *m, u32 id) { for (int i = 0; i < m->nprops; i++) if (m->props[i].id == id) return &m->props[i]; return NULL; }
typedef struct { u32 id, len; u16 type, pad[3]; u64 value; } PropItem;
G(GetPropertyItemSize) { IM0; NEED(arg(c, 2)); const struct Prop *p = prop_find(m, U32(1)); if (!p) return NoProperty; *P(u32, 2) = (u32)sizeof(PropItem) + p->len; return Ok; }
G(GetPropertyItem) { IM0; NEED(arg(c, 3)); const struct Prop *p = prop_find(m, U32(1)); if (!p) return NoProperty; if (U32(2) != sizeof(PropItem) + p->len) return BadParam; PropItem *o = P(PropItem, 3); *o = (PropItem){ p->id, p->len, p->type, { 0 }, (u64)(o + 1) }; memcpy(o + 1, p->data, p->len); return Ok; }
G(GetPropertySize) { IM0; NEED(arg(c, 1), arg(c, 2)); u32 n = (u32)(m->nprops * (int)sizeof(PropItem)); for (int i = 0; i < m->nprops; i++) n += m->props[i].len; *P(u32, 1) = n; *P(u32, 2) = (u32)m->nprops; return Ok; }
G(GetAllPropertyItems) { IM0; NEED(arg(c, 3)); if (U32(2) != (u32)m->nprops) return BadParam; PropItem *o = P(PropItem, 3); u8 *d = (u8 *)(o + m->nprops); for (int i = 0; i < m->nprops; i++) { const struct Prop *p = &m->props[i]; o[i] = (PropItem){ p->id, p->len, p->type, { 0 }, (u64)d }; memcpy(d, p->data, p->len); d += p->len; } return Ok; }
G(SetPropertyItem) { IM0; NEED(arg(c, 1)); const PropItem *p = P(PropItem, 1); prop_set(m, p->id, p->type, (void *)p->value, p->len); return Ok; }
G(RemovePropertyItem) { IM0; for (int i = 0; i < m->nprops; i++) if (m->props[i].id == U32(1)) { free(m->props[i].data); memmove(m->props + i, m->props + i + 1, (size_t)(m->nprops - i - 1) * sizeof *m->props); m->nprops--; return Ok; } return NoProperty; }
enum { IMG_EMF = 100, IMG_WMF, DECODERS = 8, ENCODERS = 5 };
static int codec_nth(int i, bool enc) { return enc && i > 2 ? i + 2 : i; } // bộ ghi không có EMF, WMF, ICO
static const struct { u32 id; int kind; const char *name, *desc, *ext, *mime, *sig; u32 sn, sigs; } codecs[] = { // sigs: số mẫu nhận dạng nối nhau trong sig
    { 0x557cf400, IMG_BMP, "Built-in BMP Codec", "BMP", "*.BMP;*.DIB;*.RLE", "image/bmp", "BM", 2, 1 }, { 0x557cf401, IMG_JPEG, "Built-in JPEG Codec", "JPEG", "*.JPG;*.JPEG;*.JPE;*.JFIF", "image/jpeg", "\xff\xd8", 2, 1 }, { 0x557cf402, IMG_GIF, "Built-in GIF Codec", "GIF", "*.GIF", "image/gif", "GIF89aGIF87a", 6, 2 },
    { 0x557cf403, IMG_EMF, "Built-in EMF Codec", "EMF", "*.EMF", "image/x-emf", "\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0 EMF", 44, 1 }, { 0x557cf404, IMG_WMF, "Built-in WMF Codec", "WMF", "*.WMF", "image/x-wmf", "\xd7\xcd\xc6\x9a", 4, 1 },
    { 0x557cf405, IMG_TIFF, "Built-in TIFF Codec", "TIFF", "*.TIF;*.TIFF", "image/tiff", "IIMM", 2, 2 }, { 0x557cf406, IMG_PNG, "Built-in PNG Codec", "PNG", "*.PNG", "image/png", "\x89PNG\r\n\x1a\n", 8, 1 }, { 0x557cf407, IMG_ICO, "Built-in ICO Codec", "ICO", "*.ICO", "image/x-icon", "\0\0\1\0", 4, 1 } };
typedef struct { Guid id, fmt; u64 text[5]; u32 flags, version, sigs, sig_size; u64 pattern, mask; } Codec;
_Static_assert(sizeof(Codec) == 104, "ImageCodecInfo");
static u32 codec_size(bool enc) { const int n = enc ? ENCODERS : DECODERS; u32 k = (u32)(n * (int)sizeof(Codec)); for (int j = 0; j < n; j++) { const int i = codec_nth(j, enc); k += 2 * (u32)(strlen(codecs[i].name) + strlen(codecs[i].desc) + strlen(codecs[i].ext) + strlen(codecs[i].mime) + 4) + 2 * codecs[i].sn * codecs[i].sigs + 8; } return (k + 7) & ~7u; }
static u64 codec_list(u32 cap, Codec *o, bool enc) {
    const int n = enc ? ENCODERS : DECODERS; if (!o || cap < codec_size(enc)) return BadParam; u8 *d = (u8 *)(o + n);
    for (int j = 0; j < n; j++) {
        const int i = codec_nth(j, enc); Codec *k = &o[j]; const bool two = i < 3 || (codecs[i].kind != IMG_ICO && codecs[i].kind < IMG_EMF); const u32 len = codecs[i].sn * codecs[i].sigs;
        *k = (Codec){ .id = { codecs[i].id, 0x1a04, 0x11d3, { 0x9a, 0x73, 0, 0, 0xf8, 0x1e, 0xf3, 0x2e } }, .fmt = kind_guid(codecs[i].kind, NULL), .flags = 0x10000u | 4 | (enc ? 1 : 2) | (two ? 3 : 0), .version = 1, .sigs = codecs[i].sigs, .sig_size = codecs[i].sn };
        const char *t[5] = { codecs[i].name, NULL, codecs[i].desc, codecs[i].ext, codecs[i].mime }; for (int q = 0; q < 5; q++) if (t[q]) { const size_t l = strlen(t[q]) + 1; k->text[q] = (u64)d; a2w(t[q], -1, (u16 *)(void *)d, l); d += l * 2; }
        k->pattern = (u64)d; memcpy(d, codecs[i].sig, len); d += len; k->mask = (u64)d; memset(d, 255, len); if (codecs[i].kind == IMG_EMF) memset(d, 0, 40); d += len; d += (u64)d & 1;
    }
    return Ok;
}
G(GetImageDecodersSize) { NEED(arg(c, 0), arg(c, 1)); *P(u32, 0) = DECODERS; *P(u32, 1) = codec_size(false); return Ok; }
G(GetImageEncodersSize) { NEED(arg(c, 0), arg(c, 1)); *P(u32, 0) = ENCODERS; *P(u32, 1) = codec_size(true); return Ok; }
G(GetImageDecoders) { if (U32(0) != DECODERS) return GenericError; return codec_list(U32(1), P(Codec, 2), false); }
G(GetImageEncoders) { if (U32(0) != ENCODERS) return GenericError; return codec_list(U32(1), P(Codec, 2), true); }
static u64 img_save(const Img *m, const Guid *id, const u8 *par, u8 **o, u64 *n) {
    int kind = 0, q = 75; if (!m || !id) return BadParam; if (m->type == 2) { // metafile: vẽ ra ảnh rồi ghi ảnh đó
        Img *t = m->meta ? img_new(MIN(m->w, 16384), MIN(m->h, 16384), F32ARGB, 0, NULL) : NULL; Gfx *g = t ? gfx_new(0, t) : NULL; const PF q3[3] = { { 0, 0 }, { t ? (float)t->w : 0, 0 }, { 0, t ? (float)t->h : 0 } }; u64 r = g ? meta_draw(g, m, q3) : NoMemory; if (g) state_drop(&g->s), free(g); if (!r) r = img_save(t, id, par, o, n); img_free(t); return r;
    }
    for (int i = 0; i < ENCODERS; i++) if (id->a == codecs[codec_nth(i, true)].id) kind = codecs[codec_nth(i, true)].kind; if (!kind) return UnknownFormat;
    if (par) { u32 k; memcpy(&k, par, 4); for (u32 i = 0; i < k && i < 16; i++) { const u8 *p = par + 8 + i * 32; u32 a, type; u64 v; memcpy(&a, p, 4); memcpy(&type, p + 20, 4); memcpy(&v, p + 24, 8); if (a == 0x1d5be4b5 && type == 4 && v) q = *(i32 *)v; } }
    u32 *t = malloc((size_t)m->w * (size_t)m->h * 4); if (!t) return NoMemory; for (int y = 0; y < m->h; y++) row_get(m->fmt, img_line(m, y), 0, m->w, m->pal, t + (size_t)y * (size_t)m->w);
    bool alpha = m->fmt & 0x40000; if (m->fmt & 0x10000) for (int i = 0; i < m->npal; i++) alpha |= m->pal[i] >> 24 != 255; if (kind == IMG_BMP || kind == IMG_JPEG) { if (kind == IMG_JPEG && alpha) for (i64 i = 0; i < (i64)m->w * m->h; i++) t[i] = premul(t[i]); } if (m->fmt == F32RGB && kind != IMG_JPEG && kind != IMG_GIF) alpha = true; // ảnh 32 bit không alpha ghi ra 32 bit, mọi điểm đều đục
   
    *o = img_encode(kind, t, m->w, m->h, q, alpha, m->dx, n); free(t); return *o ? Ok : NoMemory;
}
G(SaveImageToFile) { NEED(arg(c, 1)); u8 *b; u64 n; const u64 r = img_save(image(arg(c, 0)), P(Guid, 2), P(u8, 3), &b, &n); if (r) return r; char w[4096], h[4096]; w2a(P(u16, 1), -1, w, sizeof w); const int fd = path_host(w, h, sizeof h) ? open(h, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0666) : -1; bool ok = fd >= 0; for (u64 k = 0; ok && k < n;) { const ssize_t z = write(fd, b + k, n - k); if (z <= 0) ok = false; else k += (u64)z; } if (fd >= 0) close(fd); free(b); return ok ? Ok : GenericError; }
G(SaveImageToStream) { NEED(arg(c, 1)); u8 *b; u64 n; const u64 r = img_save(image(arg(c, 0)), P(Guid, 2), P(u8, 3), &b, &n); if (r) return r; u32 put = 0; const u64 a[3] = { (u64)b, n, (u64)&put }; const u32 e = com_call(P(void, 1), 4, 3, a); free(b); return e || put != n ? Win32Error : Ok; }
G(GetEncoderParameterListSize) { IM0; NEED(arg(c, 1), arg(c, 2)); *P(u32, 2) = P(Guid, 1)->a == 0x557cf401 ? 8 + 32 + 8 : 0; return *P(u32, 2) ? Ok : NotImpl; }
G(GetEncoderParameterList) { IM0; NEED(arg(c, 1), arg(c, 3)); if (P(Guid, 1)->a != 0x557cf401) return NotImpl; if (U32(2) != 48) return BadParam; u8 *o = P(u8, 3); memset(o, 0, 48); *(u32 *)(void *)o = 1; static const Guid quality = { 0x1d5be4b5, 0xfa4a, 0x452d, { 0x9c, 0xdd, 0x5d, 0xb3, 0x51, 0x05, 0xe7, 0xeb } }; memcpy(o + 8, &quality, 16); ((u32 *)(void *)o)[6] = 1; ((u32 *)(void *)o)[7] = 6; *(u64 *)(void *)(o + 32) = (u64)(o + 40); ((u32 *)(void *)o)[11] = 100; return Ok; }
G(BitmapConvertFormat) { IM0; const u32 f = U32(1); if (!fmt_ok(f)) return BadParam; if (arg(c, 4) && f & 0x10000) { const u32 *p = P(u32, 4); Img *o = img_new(m->w, m->h, f, 0, NULL); if (!o) return NoMemory; o->npal = (int)MIN(p[1], 256u); memcpy(o->pal, p + 2, (size_t)o->npal * 4); u32 *t = malloc((size_t)m->w * 4); for (int y = 0; t && y < m->h; y++) { row_get(m->fmt, img_line(m, y), 0, m->w, m->pal, t); row_put(f, img_line(o, y), 0, m->w, o->pal, o->npal, t); } free(t); if (m->own) free(m->scan); m->scan = o->scan; m->own = true; m->stride = o->stride; m->fmt = f; m->npal = o->npal; memcpy(m->pal, o->pal, sizeof m->pal); o->own = false; img_free(o); return Ok; } Img *o = img_convert(m, 0, 0, m->w, m->h, f); if (!o) return NoMemory; if (m->own) free(m->scan); m->scan = o->scan; m->own = true; m->stride = o->stride; m->fmt = f; m->npal = o->npal; memcpy(m->pal, o->pal, sizeof m->pal); o->own = false; img_free(o); return Ok; }
G(InitializePalette) { NEED(arg(c, 0)); u32 *p = P(u32, 0); const u32 t = U32(1); if (t < 2 || t > 9) return t == 0 ? BadParam : NotImpl; if (t == 2) { p[0] = 0; p[1] = 2; p[2] = 0xff000000; p[3] = 0xffffffff; return Ok; } p[0] = 4; p[1] = 256; web_pal(p + 2); return Ok; }
G(BitmapGetHistogramSize) { OUT(u32, 1, 256); }
G(BitmapGetHistogram) { IM0; const u32 f = U32(1), n = U32(2); static const u8 order[8][4] = { { 3, 2, 1, 0 }, { 3, 2, 1, 0 }, { 2, 1, 0, 9 }, { 8, 9, 9, 9 }, { 0, 9, 9, 9 }, { 1, 9, 9, 9 }, { 2, 9, 9, 9 }, { 3, 9, 9, 9 } }; if (f > 7 || n != 256) return BadParam; u32 *h[4]; for (int i = 0; i < 4; i++) { h[i] = P(u32, 3 + i); if (order[f][i] != 9 && !h[i]) return BadParam; if (order[f][i] != 9) memset(h[i], 0, 1024); } u32 *t = malloc((size_t)m->w * 4); if (!t) return NoMemory; for (int y = 0; y < m->h; y++) { row_get(m->fmt, img_line(m, y), 0, m->w, m->pal, t); for (int x = 0; x < m->w; x++) { const u32 v = f == 1 ? premul(t[x]) : t[x]; for (int i = 0; i < 4 && order[f][i] != 9; i++) h[i][order[f][i] == 8 ? ((v >> 16 & 255) * 299 + (v >> 8 & 255) * 587 + (v & 255) * 114) / 1000 : v >> order[f][i] * 8 & 255]++; } } free(t); return Ok; }

// ======== ImageAttributes ========
#define ATT P(Attr, 0)
#define ADJ if (!arg(c, 0) || U32(1) > 4) return BadParam; Adjust *a = &ATT->a[U32(1)]; const bool on = U32(2) != 0; if (on) a->set = true
G(CreateImageAttributes) { NEED(arg(c, 0)); Attr *a = zalloc(sizeof *a); if (!a) return NoMemory; a->wrap = 4; *P(Attr *, 0) = a; return Ok; }
G(DisposeImageAttributes) { NEED(arg(c, 0)); for (int i = 0; i < 6; i++) free(ATT->a[i].remap); free(ATT); return Ok; }
G(CloneImageAttributes) { NEED(arg(c, 0), arg(c, 1)); Attr *a = malloc(sizeof *a); if (!a) return NoMemory; *a = *ATT; for (int i = 0; i < 6; i++) if (a->a[i].remap) { const size_t n = (size_t)a->a[i].nmap * 8; u32 (*m)[2] = malloc(n); if (m) memcpy(m, a->a[i].remap, n); else a->a[i].nmap = 0; a->a[i].remap = m; } *P(Attr *, 1) = a; return Ok; }
G(ResetImageAttributes) { NEED(arg(c, 0)); if (U32(1) > 5) return BadParam; free(ATT->a[U32(1)].remap); ATT->a[U32(1)] = (Adjust){ 0 }; return Ok; }
G(SetImageAttributesToIdentity) { return g_ResetImageAttributes(c); }
G(SetImageAttributesColorMatrix) { // (attr, loại, bật, ma trận, ma trận xám, cờ)
    if (U32(2) && (!arg(c, 3) || U32(5) > 2 || (U32(5) == 2 && !arg(c, 4)))) return BadParam; ADJ; a->mat = on; if (on) { memcpy(a->m, P(void, 3), 100); a->gray = I32(5); if (a->gray == 2) memcpy(a->gm, P(void, 4), 100); } return Ok;
}
G(SetImageAttributesThreshold) { ADJ; a->thr = on; a->t = argf(c, 3); return Ok; }
G(SetImageAttributesGamma) { ADJ; if (on && !(R(3) > 0)) return BadParam; a->gam = on; a->g = argf(c, 3); return Ok; }
G(SetImageAttributesNoOp) { ADJ; a->noop = on; return Ok; }
G(SetImageAttributesColorKeys) { ADJ; a->key = on; a->lo = U32(3); a->hi = U32(4); return Ok; }
G(SetImageAttributesOutputChannel) { ADJ; a->chan = on ? I32(3) : 0; return on ? NotImpl : Ok; }
G(SetImageAttributesRemapTable) { ADJ; free(a->remap); a->remap = NULL; a->nmap = 0; if (!on) return Ok; const int n = I32(3); if (n <= 0 || !arg(c, 4)) return BadParam; if (!(a->remap = malloc((size_t)n * 8))) return NoMemory; memcpy(a->remap, P(void, 4), (size_t)n * 8); a->nmap = n; return Ok; }
G(SetImageAttributesWrapMode) { NEED(arg(c, 0)); ATT->wrap = I32(1); ATT->edge = U32(2); return Ok; }
G(SetImageAttributesCachedBackground) { return Ok; }
G(GetImageAttributesAdjustedPalette) { NEED(arg(c, 0), arg(c, 1)); if (U32(2) > 5) return BadParam; const Adjust *a = pick_adjust(ATT, I32(2)); u32 *p = P(u32, 1); for (u32 i = 0; a && i < p[1] && i < 256; i++) p[2 + i] = adjust(a, p[2 + i]); return Ok; }

// ======== phông ========
#define FAM(i) P(Family, i)
#define FNT(i) P(GFont, i)
typedef struct { const void *face; int upem, asc, desc, line; bool bold, slant; } Face;
static bool face_of(const u16 *name, int style, Face *f) { return gfont_find(name, style & 1 ? 700 : 400, style & 2, true, &f->face, &f->upem, &f->asc, &f->desc, &f->line, &f->bold, &f->slant); }
static u64 family_out(const u16 *name, Family **o) { Family *f = zalloc(sizeof *f); if (!f) return NoMemory; memcpy(f->name, name, MIN(wlen(name), 31) * 2); *o = f; return Ok; }
G(CreateFontFamilyFromName) { NEED(arg(c, 0), arg(c, 2)); const u16 *n = P(u16, 0); const FontSet *s = P(FontSet, 1); if (s && s->priv) { for (int i = 0; i < s->n; i++) if (wsame(s->name[i], n)) return family_out(s->name[i], P(Family *, 2)); return NoFamily; } Face f; if (!gfont_find(n, 400, false, false, &f.face, &f.upem, &f.asc, &f.desc, &f.line, &f.bold, &f.slant)) return NoFamily; return family_out(n, P(Family *, 2)); }
G(DeleteFontFamily) { NEED(arg(c, 0)); free(FAM(0)); return Ok; }
G(CloneFontFamily) { NEED(arg(c, 0), arg(c, 1)); return family_out(FAM(0)->name, P(Family *, 1)); }
G(GetGenericFontFamilySansSerif) { NEED(arg(c, 0)); return family_out(u"Microsoft Sans Serif", P(Family *, 0)); }
G(GetGenericFontFamilySerif) { NEED(arg(c, 0)); return family_out(u"Times New Roman", P(Family *, 0)); }
G(GetGenericFontFamilyMonospace) { NEED(arg(c, 0)); return family_out(u"Courier New", P(Family *, 0)); }
G(GetFamilyName) { NEED(arg(c, 0)); if (arg(c, 1)) memcpy(P(void, 1), FAM(0)->name, 64); return Ok; }
G(IsStyleAvailable) { NEED(arg(c, 0)); OUT(i32, 2, 1); }
static u64 metric(Cpu *c, int what) { NEED(arg(c, 0), arg(c, 2)); Face f; if (!face_of(FAM(0)->name, I32(1), &f)) return NoFamily; *P(u16, 2) = (u16)(what == 0 ? f.upem : what == 1 ? f.asc : what == 2 ? f.desc : f.line); return Ok; }
G(GetEmHeight) { return metric(c, 0); } G(GetCellAscent) { return metric(c, 1); } G(GetCellDescent) { return metric(c, 2); } G(GetLineSpacing) { return metric(c, 3); }
static u64 font_out(const u16 *name, float size, int style, int unit, GFont **o) { if (!o || !(size > 0) || unit < 0 || unit > 6 || unit == 1) return BadParam; GFont *f = zalloc(sizeof *f); if (!f) return NoMemory; memcpy(f->name, name, MIN(wlen(name), 31) * 2); f->size = size; f->style = style; f->unit = unit; *o = f; return Ok; }
G(CreateFont) { NEED(arg(c, 0)); return font_out(FAM(0)->name, argf(c, 1), I32(2), I32(3), P(GFont *, 4)); }
typedef struct { i32 h, w, esc, ori, weight; u8 it, un, st, cs, op, cp, ql, pf; u16 face[32]; } LogW;
static u64 font_log(const LogW *l, u64 hdc, GFont **o) { (void)hdc; u16 n[33]; memcpy(n, l->face, 64); n[32] = 0; Face f; const int style = (l->weight >= 600 ? 1 : 0) | (l->it ? 2 : 0) | (l->un ? 4 : 0) | (l->st ? 8 : 0); if (!face_of(n, style, &f)) return NotTrueType; const double h = l->h < 0 ? -l->h : l->h ? l->h * (double)f.upem / (f.asc + f.desc) : 16; return font_out(n, (float)h, style, 0, o); }
G(CreateFontFromDC) { NEED(arg(c, 0), arg(c, 1)); LogW l; if (!gfont_of(0, arg(c, 0), &l)) return BadParam; return font_log(&l, arg(c, 0), P(GFont *, 1)); }
G(CreateFontFromLogfontW) { NEED(arg(c, 1), arg(c, 2)); return font_log(P(LogW, 1), arg(c, 0), P(GFont *, 2)); }
G(CreateFontFromLogfontA) { NEED(arg(c, 1), arg(c, 2)); LogW l = { 0 }; memcpy(&l, P(void, 1), 28); char t[33]; memcpy(t, P(u8, 1) + 28, 32); t[32] = 0; a2w(t, -1, l.face, 32); return font_log(&l, arg(c, 0), P(GFont *, 2)); }
G(CloneFont) { NEED(arg(c, 0), arg(c, 1)); return font_out(FNT(0)->name, FNT(0)->size, FNT(0)->style, FNT(0)->unit, P(GFont *, 1)); }
G(DeleteFont) { NEED(arg(c, 0)); free(FNT(0)); return Ok; }
G(GetFamily) { NEED(arg(c, 0), arg(c, 1)); return family_out(FNT(0)->name, P(Family *, 1)); }
G(GetFontStyle) { NEED(arg(c, 0)); OUT(i32, 1, FNT(0)->style); }
G(GetFontSize) { NEED(arg(c, 0)); OUT(float, 1, FNT(0)->size); }
G(GetFontUnit) { NEED(arg(c, 0)); OUT(i32, 1, FNT(0)->unit); }
static double unit_dpi(int unit, double dpi) { return unit == 3 ? dpi / 72 : unit == 4 ? dpi : unit == 5 ? dpi / 300 : unit == 6 ? dpi / 25.4 : 1; }
static double em_world(const Gfx *g, const GFont *f) { return f->unit == 0 ? f->size : f->size * unit_dpi(f->unit, g ? g->dy : 96) / (g ? unit_px(g, g->s.unit, true) * g->s.scale : 1); } // cỡ chữ theo đơn vị thế giới
G(GetFontHeight) { NEED(arg(c, 0), arg(c, 2)); Face f; if (!face_of(FNT(0)->name, FNT(0)->style, &f)) return NoFamily; const Gfx *g = P(Gfx, 1); *P(float, 2) = (float)(em_world(g, FNT(0)) * (g ? g->s.scale : 1) * f.line / f.upem); return Ok; }
G(GetFontHeightGivenDPI) { NEED(arg(c, 0), arg(c, 2)); Face f; if (!face_of(FNT(0)->name, FNT(0)->style, &f)) return NoFamily; *P(float, 2) = (float)(FNT(0)->size * unit_dpi(FNT(0)->unit, R(1)) * f.line / f.upem); return Ok; }
static void log_of(const GFont *f, const Gfx *g, LogW *l) { memset(l, 0, sizeof *l); l->h = -(i32)lround(em_world(g, f) * (g ? unit_px(g, g->s.unit, true) * g->s.scale * m_size(&g->s.world) : 1)); l->weight = f->style & 1 ? 700 : 400; l->it = !!(f->style & 2); l->un = !!(f->style & 4); l->st = !!(f->style & 8); l->cs = 1; memcpy(l->face, f->name, 64); }
G(GetLogFontW) { NEED(arg(c, 0), arg(c, 2)); log_of(FNT(0), P(Gfx, 1), P(LogW, 2)); return Ok; }
G(GetLogFontA) { NEED(arg(c, 0), arg(c, 2)); LogW l; log_of(FNT(0), P(Gfx, 1), &l); memcpy(P(void, 2), &l, 28); w2a(l.face, -1, (char *)P(u8, 2) + 28, 32); return Ok; }
G(NewInstalledFontCollection) { NEED(arg(c, 0)); static FontSet all; static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER; pthread_mutex_lock(&mu); if (!all.name && (all.name = malloc(4096 * 64))) all.n = gfont_families(all.name, 4096); pthread_mutex_unlock(&mu); *P(FontSet *, 0) = &all; return Ok; }
G(NewPrivateFontCollection) { NEED(arg(c, 0)); FontSet *s = zalloc(sizeof *s); if (!s) return NoMemory; s->priv = true; *P(FontSet *, 0) = s; return Ok; }
G(DeletePrivateFontCollection) { NEED(arg(c, 0)); FontSet *s = *P(FontSet *, 0); if (s && s->priv) free(s->name), free(s); *P(u64, 0) = 0; return Ok; }
G(GetFontCollectionFamilyCount) { NEED(arg(c, 0)); OUT(i32, 1, P(FontSet, 0)->n); }
G(GetFontCollectionFamilyList) { NEED(arg(c, 0), arg(c, 2), arg(c, 3)); const FontSet *s = P(FontSet, 0); int n = 0; for (; n < s->n && n < I32(1); n++) family_out(s->name[n], &P(Family *, 2)[n]); *P(i32, 3) = n; return Ok; }
static u64 set_add(FontSet *s, const char *h, const void *p, size_t n) { u16 t[16][32]; memset(t, 0, sizeof t); const int k = gfont_add(h, p, n, t, 16); if (!k) return h ? NoFile : BadParam; for (int i = 0; i < k; i++) { int j = 0; while (j < s->n && !wsame(s->name[j], t[i])) j++; if (j < s->n) continue; u16 (*q)[32] = realloc(s->name, (size_t)(s->n + 1) * 64); if (!q) return NoMemory; s->name = q; memcpy(q[s->n++], t[i], 64); } return Ok; }
G(PrivateAddFontFile) { NEED(arg(c, 0), arg(c, 1)); char w[4096], h[4096]; w2a(P(u16, 1), -1, w, sizeof w); if (!path_host(w, h, sizeof h) || access(h, R_OK)) return NoFile; return set_add(P(FontSet, 0), h, NULL, 0); }
G(PrivateAddMemoryFont) { NEED(arg(c, 0), arg(c, 1)); return I32(2) > 0 ? set_add(P(FontSet, 0), NULL, P(void, 1), (size_t)I32(2)) : BadParam; }

// ======== StringFormat ========
#define SF P(Format, 0)
static const Format plain_format = { .digits = 0, .trim = 1 };
G(CreateStringFormat) { NEED(arg(c, 2)); Format *f = malloc(sizeof *f); if (!f) return NoMemory; *f = plain_format; f->flags = U32(0); f->lang = (u16)U32(1); *P(Format *, 2) = f; return Ok; }
G(StringFormatGetGenericDefault) { NEED(arg(c, 0)); static Format f; f = plain_format; f.fixed = true; *P(Format *, 0) = &f; return Ok; }
G(StringFormatGetGenericTypographic) { NEED(arg(c, 0)); static Format f; f = (Format){ .flags = 0x6004, .tight = true, .fixed = true }; *P(Format *, 0) = &f; return Ok; }
G(DeleteStringFormat) { NEED(arg(c, 0)); if (SF->fixed) return Ok; free(SF->tab); free(SF->range); free(SF); return Ok; }
G(CloneStringFormat) { NEED(arg(c, 0), arg(c, 1)); Format *f = malloc(sizeof *f); if (!f) return NoMemory; *f = *SF; f->fixed = false; f->tab = NULL; f->range = NULL; if (SF->ntab && (f->tab = malloc((size_t)f->ntab * 4))) memcpy(f->tab, SF->tab, (size_t)f->ntab * 4); if (SF->nrange && (f->range = malloc((size_t)f->nrange * 8))) memcpy(f->range, SF->range, (size_t)f->nrange * 8); *P(Format *, 1) = f; return Ok; }
#undef FIELD
#define FIELD(S, Gt, f, max) G(S) { NEED(arg(c, 0)); if (U32(1) > (max)) return BadParam; SF->f = (__typeof__(SF->f))U32(1); return Ok; } G(Gt) { NEED(arg(c, 0)); OUT(i32, 1, SF->f); }
FIELD(SetStringFormatFlags, GetStringFormatFlags, flags, ~0u) FIELD(SetStringFormatAlign, GetStringFormatAlign, align, 2) FIELD(SetStringFormatLineAlign, GetStringFormatLineAlign, valign, 2) FIELD(SetStringFormatTrimming, GetStringFormatTrimming, trim, 5) FIELD(SetStringFormatHotkeyPrefix, GetStringFormatHotkeyPrefix, hot, 2)
G(SetStringFormatTabStops) { NEED(arg(c, 0)); const int n = I32(2); if (n < 0) return BadParam; SF->first = argf(c, 1); if (!n) return Ok; return floats_set(&SF->tab, &SF->ntab, P(float, 3), n); }
G(GetStringFormatTabStopCount) { NEED(arg(c, 0)); OUT(i32, 1, SF->ntab); }
G(GetStringFormatTabStops) { NEED(arg(c, 0), arg(c, 2), arg(c, 3)); *P(float, 2) = SF->first; if (SF->ntab) memcpy(P(void, 3), SF->tab, (size_t)MIN(I32(1), SF->ntab) * 4); return Ok; }
G(SetStringFormatDigitSubstitution) { NEED(arg(c, 0)); SF->lang = (u16)U32(1); SF->digits = I32(2); return Ok; }
G(GetStringFormatDigitSubstitution) { NEED(arg(c, 0)); if (arg(c, 1)) *P(u16, 1) = SF->lang; if (arg(c, 2)) *P(i32, 2) = SF->digits; return Ok; }
G(GetStringFormatMeasurableCharacterRangeCount) { NEED(arg(c, 0)); OUT(i32, 1, SF->nrange); }
G(SetStringFormatMeasurableCharacterRanges) { NEED(arg(c, 0)); const int n = I32(1); if (n < 0 || n > 32) return Overflow; i32 (*r)[2] = n ? malloc((size_t)n * 8) : NULL; if (n && !r) return NoMemory; if (n) memcpy(r, P(void, 2), (size_t)n * 8); free(SF->range); SF->range = r; SF->nrange = n; return Ok; }

// ======== dàn chữ ========
typedef struct { u32 ch; int src; double x, adv; int line; bool under, skip; } Cell;   // src: vị trí trong chuỗi gốc
typedef struct { int from, to; double w, x; } Line;                                    // w: bề rộng không kể khoảng trắng cuối
typedef struct { Cell *k; int n; Line *l; int lines; double em, height, ascent, pad, w; RF box; Face f; int fitted; bool vert, clip, rtl; double top; } Text;
static void text_free(Text *t) { free(t->k); free(t->l); }
static u64 text_lay(const Gfx *g, const u16 *s, int len, const u16 *name, int style, double em, RF box, const Format *f, Text *t) {
    *t = (Text){ 0 }; if (!f) f = &plain_format; if (len < 0) len = (int)wlen(s); (void)g;
    if (!face_of(name, style, &t->f)) return NoFamily;
    t->em = em; t->height = em * t->f.line / t->f.upem; t->ascent = em * t->f.asc / t->f.upem; t->pad = f->tight ? 0 : em / 6; t->vert = f->flags & 2; t->rtl = f->flags & 1; t->box = box;
    const double room = (t->vert ? box.h : box.w) - 2 * t->pad, tall = t->vert ? box.w : box.h; const bool wrap = (t->vert ? box.h : box.w) > 0 && !(f->flags & 0x1000);
    t->k = calloc((size_t)len + 4, sizeof(Cell)); t->l = calloc((size_t)len + 2, sizeof(Line)); if (!t->k || !t->l) { text_free(t); return NoMemory; }
    double x = 0; int line = 0, from = 0, brk = -1; u32 was = 0; double wasadv = 0; bool mark = false;
#define END_LINE(to_) do { int e_ = (to_); double w_ = 0; for (int i_ = from; i_ < e_; i_++) if ((t->k[i_].ch != ' ' && t->k[i_].ch != '\t') || f->flags & 0x800) w_ = t->k[i_].x + t->k[i_].adv; t->l[line] = (Line){ from, e_, w_, 0 }; line++; from = e_; brk = -1; } while (0)
    for (int i = 0; i < len; i++) {
        u32 ch = s[i]; const int src = i; if (!ch) break; if (ch >= 0xd800 && ch < 0xdc00 && i + 1 < len && s[i + 1] >= 0xdc00 && s[i + 1] < 0xe000) ch = 0x10000 + ((ch & 0x3ff) << 10) + (s[++i] & 0x3ff);
        if (ch == '\r') { if (i + 1 < len && s[i + 1] == '\n') continue; ch = '\n'; }
        if (ch == '\n') { END_LINE(t->n); x = 0; continue; }
        if (f->hot && ch == '&') { if (i + 1 < len && s[i + 1] == '&') i++; else { mark = f->hot == 1; continue; } }
        if (ch < 32 && ch != '\t') continue;
        double adv; if (ch == '\t') { double stop = f->first; int j = 0; adv = 0; if (f->ntab) { while (stop <= x + 1e-6 && j < 1000) stop += f->tab[MIN(j, f->ntab - 1)], j++; if (stop > x) adv = stop - x; } else adv = (floor(x / (em * 4) + 1e-6) + 1) * em * 4 - x; } else if (ch == was) adv = wasadv; else { gfont_glyph(t->f.face, ch, false, NULL, &adv, NULL); adv *= em; was = ch; wasadv = adv; }
        if (wrap && x + adv > room + 1e-3 && ch != ' ' && t->n > from) { // xuống dòng ở khoảng trắng gần nhất, không có thì cắt giữa chữ
            const int cut = brk > from ? brk : t->n; END_LINE(cut); const double back = cut < t->n ? t->k[cut].x : x; for (int j = cut; j < t->n; j++) t->k[j].x -= back, t->k[j].line = line; x -= back;
        }
        t->k[t->n++] = (Cell){ ch, src, x, adv, line, mark || (style & 4), false }; mark = false; x += adv; if (ch == ' ' || ch == '\t' || ch == '-' || (ch >= 0x2e80 && ch < 0xfb00)) brk = t->n;
    }
    if (from < t->n || !line || (len && line && s[len - 1] == '\n')) END_LINE(t->n);
    t->lines = line; int show = line;
    if (tall > 0 && tall < t->height * (line + 1.)) { const int fit = f->flags & 0x2000 ? (int)floor(tall / t->height + 1e-3) : (int)ceil(tall / t->height - 1e-3); if (fit < show) show = f->flags & 0x2000 ? MAX(fit, 0) : MAX(fit, 1); }
    t->fitted = len; const bool cut = show < line || (!wrap && room > 0);
    if (cut && f->trim && show > 0) { // cắt bớt dòng cuối, thêm dấu ba chấm nếu được yêu cầu
        Line *l = &t->l[show - 1]; const bool more = show < line; double dots = 0; if (f->trim >= 3) { gfont_glyph(t->f.face, 0x2026, false, NULL, &dots, NULL); dots *= em; }
        if (room > 0 && (l->w > room + 1e-3 || (more && f->trim >= 3))) { int e = l->to; while (e > l->from && t->k[e - 1].x + t->k[e - 1].adv + dots > room) e--; if (f->trim == 2 || f->trim == 4) { int w = e; while (w > l->from && t->k[w - 1].ch != ' ') w--; if (w > l->from) e = w; } while (e > l->from && t->k[e - 1].ch == ' ' && dots > 0) e--; if (e < l->to) { t->fitted = t->k[e].src; if (dots > 0) { t->k[e] = (Cell){ 0x2026, t->k[e].src, e > l->from ? t->k[e - 1].x + t->k[e - 1].adv : 0, dots, show - 1, style & 4, false }; e++; } l->to = e; l->w = e > l->from ? t->k[e - 1].x + t->k[e - 1].adv : 0; } }
    }
    if (show < line) { if (t->fitted == len) t->fitted = show ? (t->l[show].from < t->n ? t->k[t->l[show].from].src : len) : 0; t->lines = show; }
    for (int i = 0; i < t->lines; i++) t->w = MAX(t->w, t->l[i].w);
    const double span = (t->vert ? box.h : box.w) > 0 ? room : 0; const bool rtl = f->flags & 1; const int al = rtl ? 2 - f->align : f->align;
    for (int i = 0; i < t->lines; i++) t->l[i].x = t->pad + (al == 0 ? 0 : al == 1 ? (span - t->l[i].w) / 2 : span - t->l[i].w) - (span <= 0 && al ? (al == 1 ? t->pad : 2 * t->pad) : 0);
    const double all = t->height * t->lines; t->top = f->valign == 0 ? 0 : f->valign == 1 ? (tall - all) / 2 : tall - all; t->clip = box.w > 0 && box.h > 0 && !(f->flags & 0x4000); return Ok;
#undef END_LINE
}
static void glyph_add(Path *p, const Face *f, int style, u32 ch, bool gid, double em, const Mat *m) { // m: (x, y xuống) quanh gốc chữ -> thế giới
    GSeg *s = NULL; const int n = gfont_glyph(f->face, ch, gid, &s, NULL, NULL); const double lean = style & 2 && !f->slant ? .2126 : 0; const int copies = style & 1 && !f->bold ? 2 : 1;
    for (int k = 0; k < copies; k++) { const double dx = k * em * .03; V2 last = { 0, 0 };
#define PT(i) at(m, (s[j].x[i] + s[j].y[i] * lean) * em + dx, -s[j].y[i] * em)
        for (int j = 0; j < n; j++) { const V2 e = PT(0); if (s[j].op == 0) { if (p->n && !p->fresh) path_close(p); p->fresh = true; path_pt(p, e.x, e.y, 0); } else if (s[j].op == 1) path_pt(p, e.x, e.y, 1); else if (s[j].op == 3) { const V2 a = PT(1), b = PT(2); path_pt(p, a.x, a.y, 3); path_pt(p, b.x, b.y, 3); path_pt(p, e.x, e.y, 3); } else { const V2 q = PT(1); path_pt(p, last.x + (q.x - last.x) * 2 / 3, last.y + (q.y - last.y) * 2 / 3, 3); path_pt(p, e.x + (q.x - e.x) * 2 / 3, e.y + (q.y - e.y) * 2 / 3, 3); path_pt(p, e.x, e.y, 3); } last = e; }
#undef PT
        if (n && !p->fresh) path_close(p);
    }
    free(s);
}
static double line_top(const Text *t, int i) { return t->vert && !t->rtl ? (t->lines - 1 - i) * t->height : t->top + i * t->height; } // chữ dọc: dòng đầu ở bên trái, trừ khi đọc từ phải sang
static Mat text_frame(const Text *t) { return t->vert && !t->rtl ? (Mat){ { 0, 1, -1, 0, (float)(t->box.x + t->top + t->height * t->lines), t->box.y } } : t->vert ? (Mat){ { 0, 1, -1, 0, t->box.x + (t->box.w > 0 ? t->box.w : 0), t->box.y } } : m_move(t->box.x, t->box.y); }
static void text_path(const Text *t, int style, Path *p) {
    const Mat o = text_frame(t);
    for (int i = 0; i < t->lines; i++) { const Line *l = &t->l[i]; const double y = line_top(t, i) + t->ascent; int run = -1;
        for (int j = l->from; j <= l->to; j++) { const Cell *k = &t->k[j]; const bool un = j < l->to && k->under; if (j < l->to && k->ch > 32) { const Mat m = mul(m_move(l->x + k->x, y), o); const int was = p->n; glyph_add(p, &t->f, style, k->ch, false, t->em, &m); if (p->n > was) p->t[p->n - 1] |= 0x20; /* hết mỗi chữ có một dấu */ } if (un && run < 0) run = j; if (!un && run >= 0) { const double a = l->x + t->k[run].x, b = l->x + t->k[j - 1].x + t->k[j - 1].adv, h = t->em * .05, v = y + t->em * .09; const V2 q[4] = { at(&o, a, v), at(&o, b, v), at(&o, b, v + h), at(&o, a, v + h) }; p->fresh = true; for (int z = 0; z < 4; z++) path_pt(p, q[z].x, q[z].y, 1); path_close(p); run = -1; } }
        if (style & 8 && l->w > 0) { const double h = t->em * .05, v = y - t->em * .27; const V2 q[4] = { at(&o, l->x, v), at(&o, l->x + l->w, v), at(&o, l->x + l->w, v + h), at(&o, l->x, v + h) }; p->fresh = true; for (int z = 0; z < 4; z++) path_pt(p, q[z].x, q[z].y, 1); path_close(p); }
    }
}
static u64 fill_text(Gfx *g, const Path *p, const Brush *b) { const Mat m = device(g), bm = device_mid(g); Poly q = { 0 }; flatten(p, &m, .05, &q); const bool aa = !(g->s.hint == 1 || g->s.hint == 2); const u64 r = q.n ? fill_poly(g, &q, true, aa, b, &bm) : Ok; poly_free(&q); return r; }
G(DrawString) {
    NEED(arg(c, 0), arg(c, 1), arg(c, 3), arg(c, 4), arg(c, 6)); Gfx *g = GR; Text t; const GFont *f = FNT(3); u64 r = text_lay(g, P(u16, 1), I32(2), f->name, f->style, em_world(g, f), *P(RF, 4), P(Format, 5), &t); if (r) return r;
    Path p = { .fresh = true, .fill = 1 }; text_path(&t, f->style, &p); if (t.clip) { state_push(g); Node *n = rect_node(t.box); clip_node(g, n, 1); node_free(n); } const u32 id = g->s.id;
    r = fill_text(g, &p, BR(6)); if (t.clip) state_pop(g, id); free(p.p); free(p.t); text_free(&t); return r;
}
G(MeasureString) {
    NEED(arg(c, 0), arg(c, 1), arg(c, 3), arg(c, 4), arg(c, 6)); Text t; const GFont *f = FNT(3); const RF b = *P(RF, 4); const u64 r = text_lay(GR, P(u16, 1), I32(2), f->name, f->style, em_world(GR, f), b, P(Format, 5), &t); if (r) return r;
    const Format *s = arg(c, 5) ? P(Format, 5) : &plain_format; double w = t.lines && t.n ? t.w + 2 * t.pad : 0, h = t.lines * t.height; if (!t.n) h = I32(2) ? h : 0; RF o = { b.x, b.y, 0, 0 }; double W = t.vert ? h : w, H = t.vert ? w : h; if (b.w > 0) W = MIN(W, b.w); if (b.h > 0) H = MIN(H, b.h); o.w = (float)W; o.h = (float)H;
    const int ah = t.vert ? s->valign : s->flags & 1 ? 2 - s->align : s->align, av = t.vert ? s->align : s->valign; if (ah) o.x += (float)((b.w - W) * (ah == 1 ? .5 : 1)); if (av) o.y += (float)((b.h - H) * (av == 1 ? .5 : 1));
    *P(RF, 6) = o; if (P(i32, 7)) *P(i32, 7) = t.fitted; if (P(i32, 8)) *P(i32, 8) = t.lines; text_free(&t); return Ok;
}
G(MeasureCharacterRanges) {
    NEED(arg(c, 0), arg(c, 1), arg(c, 3), arg(c, 4), arg(c, 5), arg(c, 7)); const Format *s = P(Format, 5); if (I32(6) < s->nrange) return BadParam; const int all = I32(2) < 0 ? (int)wlen(P(u16, 1)) : I32(2); for (int i = 0; i < s->nrange; i++) if ((i64)s->range[i][0] + s->range[i][1] > all) return BadParam;
    if (P(RF, 4)->w < 0 || P(RF, 4)->h < 0) { for (int i = 0; i < s->nrange; i++) if (P(Region *, 7)[i]) { node_free(P(Region *, 7)[i]->n); P(Region *, 7)[i]->n = node_new(0); } return Ok; } // khung âm: vùng vô hạn
    Text t; const GFont *f = FNT(3); const u64 r = text_lay(GR, P(u16, 1), I32(2), f->name, f->style, em_world(GR, f), *P(RF, 4), s, &t); if (r) return r; const Mat o = text_frame(&t);
    for (int i = 0; i < s->nrange; i++) { Region *q = P(Region *, 7)[i]; if (!q) continue; Path *p = path_new(1); if (!p) break; const int a = s->range[i][0], b = a + s->range[i][1]; for (int l = 0; l < t.lines; l++) { double x0 = 1e9, x1 = -1e9; int end = t.l[l].to; while (end > t.l[l].from && t.k[end - 1].ch == ' ' && !(s->flags & 0x800)) end--; /* khoảng trắng cuối dòng không được đo, trừ khi có MeasureTrailingSpaces */ for (int j = t.l[l].from; j < end; j++) if (t.k[j].src >= a && t.k[j].src < b) x0 = MIN(x0, t.k[j].x), x1 = MAX(x1, t.k[j].x + t.k[j].adv); if (x1 > x0) path_rect(p, t.l[l].x + x0, line_top(&t, l), x1 - x0, t.height); } node_free(q->n); if (!p->n) { q->n = node_new(1); path_free(p); continue; } if (p->n == 4 && !t.vert) { q->n = rect_node((RF){ p->p[0].x, p->p[0].y, p->p[1].x - p->p[0].x, p->p[2].y - p->p[1].y }); path_free(p); } else if ((q->n = node_new(3))) q->n->path = p; node_map(q->n, &o); }
    text_free(&t); return Ok;
}
GI(AddPathString) { NEED(arg(c, 0), arg(c, 1), arg(c, 3), arg(c, 6)); Text t; const u64 r = text_lay(NULL, P(u16, 1), I32(2), FAM(3)->name, I32(4), R(5), rect_at(arg(c, 6), 0, ints), P(Format, 7), &t); if (r) return r; Path p = { .fresh = true }; text_path(&t, I32(4), &p); PATH(0)->fresh = true; path_append(PATH(0), &p, false); if (p.n) PATH(0)->fresh = false; /* nét thêm sau chuỗi nối tiếp luôn, dù chữ cuối đã khép */ free(p.p); free(p.t); text_free(&t); return Ok; }
static u64 driver_text(Gfx *g, const u16 *s, int n, const GFont *f, const PF *at_, u32 flags, const Mat *m, const Brush *b, RF *o) { // cờ: 1 mã chữ (không thì là số hình), 2 dọc, 4 tính tiếp từ điểm đầu
    if (n < 0) n = (int)wlen(s); Face k; if (!face_of(f->name, f->style, &k)) return NoFamily; const double em = em_world(g, f); Path p = { .fresh = true, .fill = 1 }; double x = 0, x0 = 1e9, y0 = 1e9, x1 = -1e9, y1 = -1e9;
    for (int i = 0; i < n; i++) { double adv; gfont_glyph(k.face, s[i], !(flags & 1), NULL, &adv, NULL); const PF q = flags & 4 ? (PF){ at_[0].x + (float)x, at_[0].y } : at_[i]; const Mat a = mul(m_move(q.x, q.y), m ? *m : ident); if (b) glyph_add(&p, &k, f->style, s[i], !(flags & 1), em, &a); const V2 v[2] = { at(&a, 0, -em * k.asc / k.upem), at(&a, adv * em, em * k.desc / k.upem) }; for (int j = 0; j < 2; j++) x0 = MIN(x0, v[j].x), y0 = MIN(y0, v[j].y), x1 = MAX(x1, v[j].x), y1 = MAX(y1, v[j].y); x += adv * em; }
    if (o) *o = n ? (RF){ (float)x0, (float)y0, (float)(x1 - x0), (float)(y1 - y0) } : (RF){ 0, 0, 0, 0 }; const u64 r = b ? fill_text(g, &p, b) : Ok; free(p.p); free(p.t); return r;
}
G(DrawDriverString) { NEED(arg(c, 0), arg(c, 1), arg(c, 3), arg(c, 4), arg(c, 5)); return driver_text(GR, P(u16, 1), I32(2), FNT(3), P(PF, 5), U32(6), P(Mat, 7), BR(4), NULL); }
G(MeasureDriverString) { NEED(arg(c, 0), arg(c, 1), arg(c, 3), arg(c, 4), arg(c, 7)); return driver_text(GR, P(u16, 1), I32(2), FNT(3), P(PF, 4), U32(5), P(Mat, 6), NULL, P(RF, 7)); }

// ======== metafile và phần nhỏ ========
G(CreateStreamOnFile) { NEED(arg(c, 0), arg(c, 2)); const u64 a[3] = { arg(c, 0), U32(1) & 0x40000000 ? 0x1002 : 0, arg(c, 2) }; return (u32)guest_call(c, api_address("shlwapi", "SHCreateStreamOnFileW"), 3, a) ? GenericError : Ok; }
static u64 meta_wrap(u64 h, bool own, bool wmf, Rect b, Img **o) { (void)own; Img *m = zalloc(sizeof *m); if (!m) return NoMemory; m->tag = TAG_IMG; m->type = 2; m->meta = h; m->wmf = wmf; m->bounds = b; m->w = MAX(b.r - b.l, 1); m->h = MAX(b.b - b.t, 1); m->fmt = F32RGB; m->dx = m->dy = 96; m->frames = 1; *o = m; return Ok; }
static bool emf_box(Cpu *c, u64 h, u32 *head) { const u64 a[3] = { h, 100, (u64)head }; return guest_call(c, api_address("gdi32", "GetEnhMetaFileHeader"), 3, a) != 0; }
G(CreateMetafileFromEmf) { NEED(arg(c, 0), arg(c, 2)); u32 h[25] = { 0 }; if (!emf_box(c, arg(c, 0), h)) return GenericError; const i32 *b = (i32 *)h + 2; return meta_wrap(arg(c, 0), U32(1), false, (Rect){ b[0], b[1], b[2] + 1, b[3] + 1 }, P(Img *, 2)); }
G(CreateMetafileFromFile) { Img *m = NULL; u64 r = load_file(P(u16, 0), &m); if (!r && m->type != 2) { img_free(m); r = GenericError; } if (r == NoFile) r = GenericError; if (!r) *P(Img *, 1) = m; return r; }
G(CreateMetafileFromStream) { Img *m = NULL; u64 r = load_stream(P(void, 0), &m); if (!r && m->type != 2) { img_free(m); r = GenericError; } if (!r) *P(Img *, 1) = m; return r; }
G(GetHemfFromMetafile) { IM0; NEED(arg(c, 1)); if (m->type != 2 || !m->meta) return BadParam; /* WMF: trả đúng tay cầm HMETAFILE như GDI+ */ *P(u64, 1) = m->meta; m->meta = 0; return Ok; }
// Ghi metafile. Nội dung luôn là EMF thường (mỗi nét vẽ là một bản ghi ảnh có alpha), kể cả khi chương trình xin EMF+: máy đọc nào cũng phát được, chỉ là không còn từng hình riêng.
static void rec_end(Cpu *c, Img *m) { // đóng tệp: thêm phần đầu và bản ghi cuối, nạp thành HENHMETAFILE, ghi ra tệp hoặc luồng nếu có
    Rec *k = m->rec; if (!k) return; m->rec = NULL; m->gfx = NULL; enum { DW = 1920, DH = 960, MW = 508, MH = 254 }; // thiết bị giả 96 dpi, chia hết để không lệch tỉ lệ
    const RF f = k->framed ? k->frame : k->drawn ? (RF){ (float)(k->box.l * 2540. / 96), (float)(k->box.t * 2540. / 96), (float)((k->box.r - k->box.l) * 2540. / 96), (float)((k->box.b - k->box.t) * 2540. / 96) } : (RF){ 0, 0, 0, 0 };
    const u32 nd = k->desc ? (u32)wlen(k->desc) + 2 : 0, head = 108 + ((nd * 2 + 3) & ~3u), all = head + (u32)k->n + 20; u8 *b = calloc(1, all);
    if (b) {
        u32 h[27] = { 1, head, (u32)k->box.l, (u32)k->box.t, (u32)(k->box.r - 1), (u32)(k->box.b - 1), (u32)lroundf(f.x), (u32)lroundf(f.y), (u32)lroundf(f.x + f.w), (u32)lroundf(f.y + f.h), 0x464d4520, 0x10000, all, k->count + 2, 1, nd, nd ? 108 : 0, 0, DW, DH, MW, MH, 0, 0, 0, MW * 1000, MH * 1000 }; if (!k->drawn) h[2] = h[3] = 0, h[4] = h[5] = ~0u;
        memcpy(b, h, 108); if (nd) memcpy(b + 108, k->desc, (size_t)(nd - 2) * 2); memcpy(b + head, k->p, k->n); const u32 eof[5] = { 14, 20, 0, 16, 20 }; memcpy(b + all - 20, eof, 20);
        const u64 a[2] = { all, (u64)b }; m->meta = guest_call(c, api_address("gdi32", "SetEnhMetaFileBits"), 2, a); m->wmf = false;
        m->bounds = (Rect){ (int)lroundf(f.x * 96 / 2540), (int)lroundf(f.y * 96 / 2540), (int)lroundf((f.x + f.w) * 96 / 2540), (int)lroundf((f.y + f.h) * 96 / 2540) }; m->w = MAX(m->bounds.r - m->bounds.l, 1); m->h = MAX(m->bounds.b - m->bounds.t, 1);
        if (k->path) { const int fd = open(k->path, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0666); bool ok = fd >= 0; for (u32 at_ = 0; ok && at_ < all;) { const ssize_t z = write(fd, b + at_, all - at_); if (z <= 0) ok = false; else at_ += (u32)z; } if (fd >= 0) close(fd); if (!ok) fprintf(stderr, "vigil: không ghi được metafile %s\n", k->path); }
        if (k->stream) { u32 put = 0; const u64 w[3] = { (u64)b, all, (u64)&put }; com_call((void *)k->stream, 4, 3, w); }
        free(b);
    }
    if (k->stream) com_call((void *)k->stream, 2, 0, NULL);
    free(k->p); free(k->path); free(k->desc); free(k);
}
static u64 rec_begin(Cpu *c, u64 hdc, u32 type, const RF *f, u32 unit, const u16 *desc, const u16 *path, u64 stream, Img **o) { // kiểu: 3 EMF, 4 chỉ EMF+, 5 cả hai; đơn vị khung: 2 điểm ảnh ... 6 mm, 7 là 0,01 mm
    Rect dev = { 0, 0, 0, 0 }; if (!o || !hdc || type < 3 || type > 5 || (f && (unit < 2 || unit > 7)) || !gdi_dc_box(hdc, &dev)) return BadParam;
    Img *m = NULL; Rec *k = zalloc(sizeof *k); if (!k || meta_wrap(0, true, false, dev, &m)) { free(k); return NoMemory; } k->type = (int)type; k->dev = dev; m->flags = 0x50003;
    if (f && f->w > 0 && f->h > 0) { static const double hmm[8] = { [2] = 2540. / 96, 2540. / 72, 2540, 2540. / 300, 100, 1 }; const float u = (float)hmm[unit]; k->framed = true; k->frame = (RF){ f->x * u, f->y * u, f->w * u, f->h * u }; k->dev = (Rect){ (int)floorf(k->frame.x * 96 / 2540), (int)floorf(k->frame.y * 96 / 2540), (int)ceilf((k->frame.x + k->frame.w) * 96 / 2540), (int)ceilf((k->frame.y + k->frame.h) * 96 / 2540) }; }
    if (desc && *desc && (k->desc = malloc(((size_t)wlen(desc) + 1) * 2))) memcpy(k->desc, desc, ((size_t)wlen(desc) + 1) * 2);
    m->rec = k;
    if (path) { char w[4096], h[4096]; w2a(path, -1, w, sizeof w); const int fd = path_host(w, h, sizeof h) ? open(h, O_WRONLY | O_CREAT | O_TRUNC | O_CLOEXEC, 0666) : -1; if (fd < 0) { free(k->desc); free(k); m->rec = NULL; img_free(m); return GenericError; } close(fd); k->path = strdup(h); } // tệp có ngay nhưng rỗng tới khi ghi xong
    if (stream) com_call((void *)stream, 1, 0, NULL), k->stream = stream;
    (void)c; *o = m; return Ok;
}
GI(RecordMetafile) { RF f = arg(c, 2) ? rect_at(arg(c, 2), 0, ints) : (RF){ 0, 0, 0, 0 }; return rec_begin(c, arg(c, 0), U32(1), arg(c, 2) ? &f : NULL, U32(3), P(u16, 4), NULL, 0, P(Img *, 5)); }
GI(RecordMetafileFileName) { NEED(arg(c, 0)); RF f = arg(c, 3) ? rect_at(arg(c, 3), 0, ints) : (RF){ 0, 0, 0, 0 }; return rec_begin(c, arg(c, 1), U32(2), arg(c, 3) ? &f : NULL, U32(4), P(u16, 5), P(u16, 0), 0, P(Img *, 6)); }
GI(RecordMetafileStream) { NEED(arg(c, 0)); RF f = arg(c, 3) ? rect_at(arg(c, 3), 0, ints) : (RF){ 0, 0, 0, 0 }; return rec_begin(c, arg(c, 1), U32(2), arg(c, 3) ? &f : NULL, U32(4), P(u16, 5), NULL, arg(c, 0), P(Img *, 6)); }
static u64 meta_head(Cpu *c, const Img *m, u8 *o) { // MetafileHeader: kiểu, cỡ, bản, cờ EMF+, dpi, khung, phần đầu gốc, rồi ba số của EMF+
    if (!m || m->type != 2 || !o) return BadParam; u32 h[35] = { 0 }; float dpi = 96; if (m->rec) { h[0] = (u32)m->rec->type; h[4] = h[5] = 0x42c00000; memcpy(o, h, 140); return Ok; }
    const u64 a[3] = { m->meta, 0, 0 }; const u32 n = (u32)guest_call(c, api_address("gdi32", m->wmf ? "GetMetaFileBitsEx" : "GetEnhMetaFileBits"), 3, a); u8 *b = n >= (m->wmf ? 18u : 88u) ? malloc(n) : NULL; if (!b) return BadParam;
    const u64 a2[3] = { m->meta, n, (u64)b }; guest_call(c, api_address("gdi32", m->wmf ? "GetMetaFileBitsEx" : "GetEnhMetaFileBits"), 3, a2); i32 r[4] = { m->bounds.l, m->bounds.t, m->bounds.r - m->bounds.l, m->bounds.b - m->bounds.t };
    if (m->wmf) { u32 size; u16 ver; memcpy(&size, b + 6, 4); memcpy(&ver, b + 4, 2); h[0] = m->placed ? 2 : 1; h[1] = size * 2; h[2] = ver; dpi = m->placed ? m->dx : 0; if (!m->placed) memset(r, 0, sizeof r); memcpy(h + 10, b, 18); }
    else {
        i32 e[22]; memcpy(e, b, 88); h[0] = 3; h[1] = (u32)e[12]; h[2] = (u32)e[11]; memcpy(h + 10, e, 88); const double dx = e[20] ? e[18] * 25.4 / e[20] : 96, dy = e[21] ? e[19] * 25.4 / e[21] : 96; dpi = (float)dx;
        r[0] = (i32)lround(e[6] * dx / 2540); r[1] = (i32)lround(e[7] * dy / 2540); r[2] = (i32)lround((e[8] - e[6]) * dx / 2540); r[3] = (i32)lround((e[9] - e[7]) * dy / 2540); const float fy = (float)dy; memcpy(h + 5, &fy, 4);
        for (u32 at_ = (u32)e[1], k; at_ + 44 <= n && (memcpy(&k, b + at_ + 4, 4), k >= 8) && k <= n - at_; at_ += k) { u32 q[11]; memcpy(q, b + at_, 44); if (q[0] == 70 && q[3] == 0x2b464d45 && (q[4] & 0xffff) == 0x4001) { h[0] = q[4] >> 16 & 1 ? 5 : 4; h[2] = q[7]; h[3] = q[8]; h[32] = q[5]; h[33] = q[9]; h[34] = q[10]; break; } } // có phần đầu EMF+
    }
    memcpy(h + 4, &dpi, 4); if (m->wmf) h[5] = h[4]; memcpy(h + 6, r, 16); memcpy(o, h, 140); free(b); return Ok;
}
static void meta_off(Cpu *c, Img *m) { if (m && m->type == 2 && m->meta) guest_call(c, api_address("gdi32", m->wmf ? "DeleteMetaFile" : "DeleteEnhMetaFile"), 1, &m->meta); img_free(m); }
static u64 head_of(Cpu *c, u64 r, Img *m, u8 *o) { if (r == NoFile) r = GenericError; if (!r) r = m->type == 2 ? meta_head(c, m, o) : GenericError; meta_off(c, m); return r; }
G(GetMetafileHeaderFromMetafile) { return meta_head(c, image(arg(c, 0)), P(u8, 1)); }
G(GetMetafileHeaderFromFile) { NEED(arg(c, 0), arg(c, 1)); Img *m = NULL; const u64 r = load_file(P(u16, 0), &m); return head_of(c, r, m, P(u8, 1)); }
G(GetMetafileHeaderFromStream) { NEED(arg(c, 0), arg(c, 1)); Img *m = NULL; const u64 r = load_stream(P(void, 0), &m); return head_of(c, r, m, P(u8, 1)); }
G(GetMetafileHeaderFromEmf) { NEED(arg(c, 0), arg(c, 1)); u32 h[25] = { 0 }; if (!emf_box(c, arg(c, 0), h) || h[0] != 1 || h[10] != 0x464d4520) return BadParam; Img m = { .type = 2, .meta = arg(c, 0) }; return meta_head(c, &m, P(u8, 1)); }
static u64 wmf_img(Cpu *c, u64 h, const u8 *place, Img *m) { // place: phần đầu 22 byte của WMF "đặt được chỗ", NULL nếu không có
    u8 b[18]; const u64 a[3] = { h, 18, (u64)b }; if (!h || guest_call(c, api_address("gdi32", "GetMetaFileBitsEx"), 3, a) < 18) return BadParam; i16 v[5] = { 0, 0, 100, 100, 96 }; if (place) memcpy(v, place + 6, 10);
    m->tag = TAG_IMG; m->type = 2; m->wmf = true; m->placed = place != NULL; m->meta = h; m->bounds = (Rect){ v[0], v[1], v[2], v[3] }; m->dx = m->dy = v[4] > 0 ? v[4] : 96; m->w = MAX(v[2] - v[0], 1); m->h = MAX(v[3] - v[1], 1); m->fmt = F32RGB; m->frames = 1; m->flags = 0x50003; return Ok;
}
G(GetMetafileHeaderFromWmf) { NEED(arg(c, 0), arg(c, 2)); Img m = { 0 }; const u64 r = wmf_img(c, arg(c, 0), P(u8, 1), &m); return r ? r : meta_head(c, &m, P(u8, 2)); }
G(CreateMetafileFromWmf) { NEED(arg(c, 0), arg(c, 3)); Img *m = zalloc(sizeof *m); if (!m) return NoMemory; const u64 r = wmf_img(c, arg(c, 0), P(u8, 2), m); if (r) { free(m); return r; } *P(Img *, 3) = m; return Ok; }
G(EmfToWmfBits) { return 0; }
G(TestControl) { return Ok; }
// Bảng xuất của gdiplus.dll. N: hàm chưa làm, trả NotImplemented đúng kiểu GpStatus.
const Api api_gdiplus[] = {
#define N(n) { "gdiplus", #n, g_nyi, NULL },
#define E(n, f) { "gdiplus", #n, g_##f, NULL },
    E(GdipAddPathArc, AddPathArc) E(GdipAddPathArcI, AddPathArcI) E(GdipAddPathBezier, AddPathBezier) E(GdipAddPathBezierI, AddPathBezierI)
    E(GdipAddPathBeziers, AddPathBeziers) E(GdipAddPathBeziersI, AddPathBeziersI) E(GdipAddPathClosedCurve, AddPathClosedCurve)
    E(GdipAddPathClosedCurve2, AddPathClosedCurve2) E(GdipAddPathClosedCurve2I, AddPathClosedCurve2I) E(GdipAddPathClosedCurveI, AddPathClosedCurveI)
    E(GdipAddPathCurve, AddPathCurve) E(GdipAddPathCurve2, AddPathCurve2) E(GdipAddPathCurve2I, AddPathCurve2I) E(GdipAddPathCurve3, AddPathCurve3)
    E(GdipAddPathCurve3I, AddPathCurve3I) E(GdipAddPathCurveI, AddPathCurveI) E(GdipAddPathEllipse, AddPathEllipse) E(GdipAddPathEllipseI, AddPathEllipseI)
    E(GdipAddPathLine, AddPathLine) E(GdipAddPathLine2, AddPathLine2) E(GdipAddPathLine2I, AddPathLine2I) E(GdipAddPathLineI, AddPathLineI) E(GdipAddPathPath, AddPathPath)
    E(GdipAddPathPie, AddPathPie) E(GdipAddPathPieI, AddPathPieI) E(GdipAddPathPolygon, AddPathPolygon) E(GdipAddPathPolygonI, AddPathPolygonI)
    E(GdipAddPathRectangle, AddPathRectangle) E(GdipAddPathRectangleI, AddPathRectangleI) E(GdipAddPathRectangles, AddPathRectangles)
    E(GdipAddPathRectanglesI, AddPathRectanglesI) E(GdipAddPathString, AddPathString) E(GdipAddPathStringI, AddPathStringI) E(GdipAlloc, Alloc)
    E(GdipBeginContainer, BeginContainer) E(GdipBeginContainer2, BeginContainer2) E(GdipBeginContainerI, BeginContainerI) E(GdipBitmapConvertFormat, BitmapConvertFormat)
    E(GdipBitmapGetHistogram, BitmapGetHistogram) E(GdipBitmapGetHistogramSize, BitmapGetHistogramSize) E(GdipBitmapGetPixel, BitmapGetPixel)
    E(GdipBitmapLockBits, BitmapLockBits) E(GdipBitmapSetPixel, BitmapSetPixel) E(GdipBitmapSetResolution, BitmapSetResolution) E(GdipBitmapUnlockBits, BitmapUnlockBits)
    E(GdipClearPathMarkers, ClearPathMarkers) E(GdipCloneBitmapArea, CloneBitmapArea) E(GdipCloneBitmapAreaI, CloneBitmapAreaI) E(GdipCloneBrush, CloneBrush)
    E(GdipCloneCustomLineCap, CloneCustomLineCap) E(GdipCloneFont, CloneFont) E(GdipCloneFontFamily, CloneFontFamily) E(GdipCloneImage, CloneImage)
    E(GdipCloneImageAttributes, CloneImageAttributes) E(GdipCloneMatrix, CloneMatrix) E(GdipClonePath, ClonePath) E(GdipClonePen, ClonePen) E(GdipCloneRegion, CloneRegion)
    E(GdipCloneStringFormat, CloneStringFormat) E(GdipClosePathFigure, ClosePathFigure) E(GdipClosePathFigures, ClosePathFigures)
    E(GdipCombineRegionPath, CombineRegionPath) E(GdipCombineRegionRect, CombineRegionRect) E(GdipCombineRegionRectI, CombineRegionRectI)
    E(GdipCombineRegionRegion, CombineRegionRegion) E(GdipComment, Comment) E(GdipCreateAdjustableArrowCap, CreateAdjustableArrowCap)
    E(GdipCreateBitmapFromFile, CreateBitmapFromFile) E(GdipCreateBitmapFromFileICM, CreateBitmapFromFileICM) E(GdipCreateBitmapFromGdiDib, CreateBitmapFromGdiDib)
    E(GdipCreateBitmapFromGraphics, CreateBitmapFromGraphics) E(GdipCreateBitmapFromHBITMAP, CreateBitmapFromHBITMAP) E(GdipCreateBitmapFromHICON, CreateBitmapFromHICON)
    E(GdipCreateBitmapFromResource, CreateBitmapFromResource) E(GdipCreateBitmapFromScan0, CreateBitmapFromScan0) E(GdipCreateBitmapFromStream, CreateBitmapFromStream)
    E(GdipCreateBitmapFromStreamICM, CreateBitmapFromStreamICM) E(GdipCreateCachedBitmap, CreateCachedBitmap) E(GdipCreateCustomLineCap, CreateCustomLineCap)
    E(GdipCreateFont, CreateFont) E(GdipCreateFontFamilyFromName, CreateFontFamilyFromName) E(GdipCreateFontFromDC, CreateFontFromDC)
    E(GdipCreateFontFromLogfontA, CreateFontFromLogfontA) E(GdipCreateFontFromLogfontW, CreateFontFromLogfontW) E(GdipCreateFromHDC, CreateFromHDC)
    E(GdipCreateFromHDC2, CreateFromHDC2) E(GdipCreateFromHWND, CreateFromHWND) E(GdipCreateFromHWNDICM, CreateFromHWND)
    E(GdipCreateHBITMAPFromBitmap, CreateHBITMAPFromBitmap) E(GdipCreateHICONFromBitmap, CreateHICONFromBitmap) E(GdipCreateHalftonePalette, CreateHalftonePalette)
    E(GdipCreateHatchBrush, CreateHatchBrush) E(GdipCreateImageAttributes, CreateImageAttributes) E(GdipCreateLineBrush, CreateLineBrush)
    E(GdipCreateLineBrushFromRect, CreateLineBrushFromRect) E(GdipCreateLineBrushFromRectI, CreateLineBrushFromRectI)
    E(GdipCreateLineBrushFromRectWithAngle, CreateLineBrushFromRectWithAngle) E(GdipCreateLineBrushFromRectWithAngleI, CreateLineBrushFromRectWithAngleI)
    E(GdipCreateLineBrushI, CreateLineBrushI) E(GdipCreateMatrix, CreateMatrix) E(GdipCreateMatrix2, CreateMatrix2) E(GdipCreateMatrix3, CreateMatrix3)
    E(GdipCreateMatrix3I, CreateMatrix3I) E(GdipCreateMetafileFromEmf, CreateMetafileFromEmf) E(GdipCreateMetafileFromFile, CreateMetafileFromFile)
    E(GdipCreateMetafileFromStream, CreateMetafileFromStream) E(GdipCreatePath, CreatePath) E(GdipCreatePath2, CreatePath2) E(GdipCreatePath2I, CreatePath2I)
    E(GdipCreatePathGradient, CreatePathGradient) E(GdipCreatePathGradientFromPath, CreatePathGradientFromPath) E(GdipCreatePathGradientI, CreatePathGradientI)
    E(GdipCreatePathIter, CreatePathIter) E(GdipCreatePen1, CreatePen1) E(GdipCreatePen2, CreatePen2) E(GdipCreateRegion, CreateRegion)
    E(GdipCreateRegionHrgn, CreateRegionHrgn) E(GdipCreateRegionPath, CreateRegionPath) E(GdipCreateRegionRect, CreateRegionRect)
    E(GdipCreateRegionRectI, CreateRegionRectI) E(GdipCreateRegionRgnData, CreateRegionRgnData) E(GdipCreateSolidFill, CreateSolidFill)
    E(GdipCreateStreamOnFile, CreateStreamOnFile) E(GdipCreateStringFormat, CreateStringFormat) E(GdipCreateTexture, CreateTexture) E(GdipCreateTexture2, CreateTexture2)
    E(GdipCreateTexture2I, CreateTexture2I) E(GdipCreateTextureIA, CreateTextureIA) E(GdipCreateTextureIAI, CreateTextureIAI) E(GdipDeleteBrush, DeleteBrush)
    E(GdipDeleteCachedBitmap, DeleteCachedBitmap) E(GdipDeleteCustomLineCap, DeleteCustomLineCap) E(GdipDeleteFont, DeleteFont) E(GdipDeleteFontFamily, DeleteFontFamily)
    E(GdipDeleteGraphics, DeleteGraphics) E(GdipDeleteMatrix, DeleteMatrix) E(GdipDeletePath, DeletePath) E(GdipDeletePathIter, DeletePathIter) E(GdipDeletePen, DeletePen)
    E(GdipDeletePrivateFontCollection, DeletePrivateFontCollection) E(GdipDeleteRegion, DeleteRegion) E(GdipDeleteStringFormat, DeleteStringFormat)
    E(GdipDisposeImage, DisposeImage) E(GdipDisposeImageAttributes, DisposeImageAttributes) E(GdipDrawArc, DrawArc) E(GdipDrawArcI, DrawArcI) E(GdipDrawBezier, DrawBezier)
    E(GdipDrawBezierI, DrawBezierI) E(GdipDrawBeziers, DrawBeziers) E(GdipDrawBeziersI, DrawBeziersI) E(GdipDrawCachedBitmap, DrawCachedBitmap)
    E(GdipDrawClosedCurve, DrawClosedCurve) E(GdipDrawClosedCurve2, DrawClosedCurve2) E(GdipDrawClosedCurve2I, DrawClosedCurve2I) E(GdipDrawClosedCurveI, DrawClosedCurveI)
    E(GdipDrawCurve, DrawCurve) E(GdipDrawCurve2, DrawCurve2) E(GdipDrawCurve2I, DrawCurve2I) E(GdipDrawCurve3, DrawCurve3) E(GdipDrawCurve3I, DrawCurve3I)
    E(GdipDrawCurveI, DrawCurveI) E(GdipDrawDriverString, DrawDriverString) E(GdipDrawEllipse, DrawEllipse) E(GdipDrawEllipseI, DrawEllipseI) E(GdipDrawImage, DrawImage)
    E(GdipDrawImageFX, DrawImageFX) E(GdipDrawImageI, DrawImageI) E(GdipDrawImagePointRect, DrawImagePointRect) E(GdipDrawImagePointRectI, DrawImagePointRectI)
    E(GdipDrawImagePoints, DrawImagePoints) E(GdipDrawImagePointsI, DrawImagePointsI) E(GdipDrawImagePointsRect, DrawImagePointsRect)
    E(GdipDrawImagePointsRectI, DrawImagePointsRectI) E(GdipDrawImageRect, DrawImageRect) E(GdipDrawImageRectI, DrawImageRectI) E(GdipDrawImageRectRect, DrawImageRectRect)
    E(GdipDrawImageRectRectI, DrawImageRectRectI) E(GdipDrawLine, DrawLine) E(GdipDrawLineI, DrawLineI) E(GdipDrawLines, DrawLines) E(GdipDrawLinesI, DrawLinesI)
    E(GdipDrawPath, DrawPath) E(GdipDrawPie, DrawPie) E(GdipDrawPieI, DrawPieI) E(GdipDrawPolygon, DrawPolygon) E(GdipDrawPolygonI, DrawPolygonI)
    E(GdipDrawRectangle, DrawRectangle) E(GdipDrawRectangleI, DrawRectangleI) E(GdipDrawRectangles, DrawRectangles) E(GdipDrawRectanglesI, DrawRectanglesI)
    E(GdipDrawString, DrawString) E(GdipEmfToWmfBits, EmfToWmfBits) E(GdipEndContainer, EndContainer) E(GdipFillClosedCurve, FillClosedCurve)
    E(GdipFillClosedCurve2, FillClosedCurve2) E(GdipFillClosedCurve2I, FillClosedCurve2I) E(GdipFillClosedCurveI, FillClosedCurveI) E(GdipFillEllipse, FillEllipse)
    E(GdipFillEllipseI, FillEllipseI) E(GdipFillPath, FillPath) E(GdipFillPie, FillPie) E(GdipFillPieI, FillPieI) E(GdipFillPolygon, FillPolygon)
    E(GdipFillPolygon2, FillPolygon2) E(GdipFillPolygon2I, FillPolygon2I) E(GdipFillPolygonI, FillPolygonI) E(GdipFillRectangle, FillRectangle)
    E(GdipFillRectangleI, FillRectangleI) E(GdipFillRectangles, FillRectangles) E(GdipFillRectanglesI, FillRectanglesI) E(GdipFillRegion, FillRegion)
    E(GdipFlattenPath, FlattenPath) E(GdipFlush, Flush) E(GdipFree, Free) E(GdipGetAdjustableArrowCapFillState, GetAdjustableArrowCapFillState)
    E(GdipGetAdjustableArrowCapHeight, GetAdjustableArrowCapHeight) E(GdipGetAdjustableArrowCapMiddleInset, GetAdjustableArrowCapMiddleInset)
    E(GdipGetAdjustableArrowCapWidth, GetAdjustableArrowCapWidth) E(GdipGetAllPropertyItems, GetAllPropertyItems) E(GdipGetBrushType, GetBrushType)
    E(GdipGetCellAscent, GetCellAscent) E(GdipGetCellDescent, GetCellDescent) E(GdipGetClip, GetClip) E(GdipGetClipBounds, GetClipBounds)
    E(GdipGetClipBoundsI, GetClipBoundsI) E(GdipGetCompositingMode, GetCompositingMode) E(GdipGetCompositingQuality, GetCompositingQuality)
    E(GdipGetCustomLineCapBaseCap, GetCustomLineCapBaseCap) E(GdipGetCustomLineCapBaseInset, GetCustomLineCapBaseInset)
    E(GdipGetCustomLineCapStrokeCaps, GetCustomLineCapStrokeCaps) E(GdipGetCustomLineCapStrokeJoin, GetCustomLineCapStrokeJoin)
    E(GdipGetCustomLineCapType, GetCustomLineCapType) E(GdipGetCustomLineCapWidthScale, GetCustomLineCapWidthScale) E(GdipGetDC, GetDC) E(GdipGetDpiX, GetDpiX)
    E(GdipGetDpiY, GetDpiY) E(GdipGetEmHeight, GetEmHeight) E(GdipGetEncoderParameterList, GetEncoderParameterList)
    E(GdipGetEncoderParameterListSize, GetEncoderParameterListSize) E(GdipGetFamily, GetFamily) E(GdipGetFamilyName, GetFamilyName)
    E(GdipGetFontCollectionFamilyCount, GetFontCollectionFamilyCount) E(GdipGetFontCollectionFamilyList, GetFontCollectionFamilyList) E(GdipGetFontHeight, GetFontHeight)
    E(GdipGetFontHeightGivenDPI, GetFontHeightGivenDPI) E(GdipGetFontSize, GetFontSize) E(GdipGetFontStyle, GetFontStyle) E(GdipGetFontUnit, GetFontUnit)
    E(GdipGetGenericFontFamilyMonospace, GetGenericFontFamilyMonospace) E(GdipGetGenericFontFamilySansSerif, GetGenericFontFamilySansSerif)
    E(GdipGetGenericFontFamilySerif, GetGenericFontFamilySerif) E(GdipGetHatchBackgroundColor, GetHatchBackgroundColor)
    E(GdipGetHatchForegroundColor, GetHatchForegroundColor) E(GdipGetHatchStyle, GetHatchStyle) E(GdipGetHemfFromMetafile, GetHemfFromMetafile)
    E(GdipGetImageAttributesAdjustedPalette, GetImageAttributesAdjustedPalette) E(GdipGetImageBounds, GetImageBounds) E(GdipGetImageDecoders, GetImageDecoders)
    E(GdipGetImageDecodersSize, GetImageDecodersSize) E(GdipGetImageDimension, GetImageDimension) E(GdipGetImageEncoders, GetImageEncoders)
    E(GdipGetImageEncodersSize, GetImageEncodersSize) E(GdipGetImageFlags, GetImageFlags) E(GdipGetImageGraphicsContext, GetImageGraphicsContext)
    E(GdipGetImageHeight, GetImageHeight) E(GdipGetImageHorizontalResolution, GetImageHorizontalResolution) E(GdipGetImagePalette, GetImagePalette)
    E(GdipGetImagePaletteSize, GetImagePaletteSize) E(GdipGetImagePixelFormat, GetImagePixelFormat) E(GdipGetImageRawFormat, GetImageRawFormat)
    E(GdipGetImageThumbnail, GetImageThumbnail) E(GdipGetImageType, GetImageType) E(GdipGetImageVerticalResolution, GetImageVerticalResolution)
    E(GdipGetImageWidth, GetImageWidth) E(GdipGetInterpolationMode, GetInterpolationMode) E(GdipGetLineBlend, GetLineBlend) E(GdipGetLineBlendCount, GetLineBlendCount)
    E(GdipGetLineColors, GetLineColors) E(GdipGetLineGammaCorrection, GetLineGammaCorrection) E(GdipGetLinePresetBlend, GetLinePresetBlend)
    E(GdipGetLinePresetBlendCount, GetLinePresetBlendCount) E(GdipGetLineRect, GetLineRect) E(GdipGetLineRectI, GetLineRectI) E(GdipGetLineSpacing, GetLineSpacing)
    E(GdipGetLineTransform, GetLineTransform) E(GdipGetLineWrapMode, GetLineWrapMode) E(GdipGetLogFontA, GetLogFontA) E(GdipGetLogFontW, GetLogFontW)
    E(GdipGetMatrixElements, GetMatrixElements) E(GdipGetNearestColor, GetNearestColor) E(GdipGetPageScale, GetPageScale) E(GdipGetPageUnit, GetPageUnit)
    E(GdipGetPathData, GetPathData) E(GdipGetPathFillMode, GetPathFillMode) E(GdipGetPathGradientBlend, GetPathGradientBlend)
    E(GdipGetPathGradientBlendCount, GetPathGradientBlendCount) E(GdipGetPathGradientCenterColor, GetPathGradientCenterColor)
    E(GdipGetPathGradientCenterPoint, GetPathGradientCenterPoint) E(GdipGetPathGradientCenterPointI, GetPathGradientCenterPointI)
    E(GdipGetPathGradientFocusScales, GetPathGradientFocusScales) E(GdipGetPathGradientGammaCorrection, GetPathGradientGammaCorrection)
    E(GdipGetPathGradientPointCount, GetPathGradientPointCount) E(GdipGetPathGradientPresetBlend, GetPathGradientPresetBlend)
    E(GdipGetPathGradientPresetBlendCount, GetPathGradientPresetBlendCount) E(GdipGetPathGradientRect, GetPathGradientRect)
    E(GdipGetPathGradientRectI, GetPathGradientRectI) E(GdipGetPathGradientSurroundColorCount, GetPathGradientSurroundColorCount)
    E(GdipGetPathGradientSurroundColorsWithCount, GetPathGradientSurroundColorsWithCount) E(GdipGetPathGradientTransform, GetPathGradientTransform)
    E(GdipGetPathGradientWrapMode, GetPathGradientWrapMode) E(GdipGetPathLastPoint, GetPathLastPoint) E(GdipGetPathPoints, GetPathPoints)
    E(GdipGetPathPointsI, GetPathPointsI) E(GdipGetPathTypes, GetPathTypes) E(GdipGetPathWorldBounds, GetPathWorldBounds) E(GdipGetPathWorldBoundsI, GetPathWorldBoundsI)
    E(GdipGetPenBrushFill, GetPenBrushFill) E(GdipGetPenColor, GetPenColor) E(GdipGetPenCompoundArray, GetPenCompoundArray) E(GdipGetPenCompoundCount, GetPenCompoundCount)
    E(GdipGetPenCustomEndCap, GetPenCustomEndCap) E(GdipGetPenCustomStartCap, GetPenCustomStartCap) E(GdipGetPenDashArray, GetPenDashArray)
    E(GdipGetPenDashCap197819, GetPenDashCap197819) E(GdipGetPenDashCount, GetPenDashCount) E(GdipGetPenDashOffset, GetPenDashOffset)
    E(GdipGetPenDashStyle, GetPenDashStyle) E(GdipGetPenEndCap, GetPenEndCap) E(GdipGetPenFillType, GetPenFillType) E(GdipGetPenLineJoin, GetPenLineJoin)
    E(GdipGetPenMiterLimit, GetPenMiterLimit) E(GdipGetPenMode, GetPenMode) E(GdipGetPenStartCap, GetPenStartCap) E(GdipGetPenTransform, GetPenTransform)
    E(GdipGetPenUnit, GetPenUnit) E(GdipGetPenWidth, GetPenWidth) E(GdipGetPixelOffsetMode, GetPixelOffsetMode) E(GdipGetPointCount, GetPointCount)
    E(GdipGetPropertyCount, GetPropertyCount) E(GdipGetPropertyIdList, GetPropertyIdList) E(GdipGetPropertyItem, GetPropertyItem)
    E(GdipGetPropertyItemSize, GetPropertyItemSize) E(GdipGetPropertySize, GetPropertySize) E(GdipGetRegionBounds, GetRegionBounds)
    E(GdipGetRegionBoundsI, GetRegionBoundsI) E(GdipGetRegionData, GetRegionData) E(GdipGetRegionDataSize, GetRegionDataSize) E(GdipGetRegionHRgn, GetRegionHRgn)
    E(GdipGetRegionScans, GetRegionScans) E(GdipGetRegionScansCount, GetRegionScansCount) E(GdipGetRegionScansI, GetRegionScansI)
    E(GdipGetRenderingOrigin, GetRenderingOrigin) E(GdipGetSmoothingMode, GetSmoothingMode) E(GdipGetSolidFillColor, GetSolidFillColor)
    E(GdipGetStringFormatAlign, GetStringFormatAlign) E(GdipGetStringFormatDigitSubstitution, GetStringFormatDigitSubstitution)
    E(GdipGetStringFormatFlags, GetStringFormatFlags) E(GdipGetStringFormatHotkeyPrefix, GetStringFormatHotkeyPrefix)
    E(GdipGetStringFormatLineAlign, GetStringFormatLineAlign) E(GdipGetStringFormatMeasurableCharacterRangeCount, GetStringFormatMeasurableCharacterRangeCount)
    E(GdipGetStringFormatTabStopCount, GetStringFormatTabStopCount) E(GdipGetStringFormatTabStops, GetStringFormatTabStops)
    E(GdipGetStringFormatTrimming, GetStringFormatTrimming) E(GdipGetTextContrast, GetTextContrast) E(GdipGetTextRenderingHint, GetTextRenderingHint)
    E(GdipGetTextureImage, GetTextureImage) E(GdipGetTextureTransform, GetTextureTransform) E(GdipGetTextureWrapMode, GetTextureWrapMode)
    E(GdipGetVisibleClipBounds, GetVisibleClipBounds) E(GdipGetVisibleClipBoundsI, GetVisibleClipBoundsI) E(GdipGetWorldTransform, GetWorldTransform)
    E(GdipGraphicsClear, GraphicsClear) E(GdipGraphicsSetAbort, GraphicsSetAbort) E(GdipImageForceValidation, ImageForceValidation)
    E(GdipImageGetFrameCount, ImageGetFrameCount) E(GdipImageGetFrameDimensionsCount, ImageGetFrameDimensionsCount)
    E(GdipImageGetFrameDimensionsList, ImageGetFrameDimensionsList) E(GdipImageRotateFlip, ImageRotateFlip) E(GdipImageSelectActiveFrame, ImageSelectActiveFrame)
    E(GdipImageSetAbort, ImageSetAbort) E(GdipInitializePalette, InitializePalette) E(GdipInvertMatrix, InvertMatrix) E(GdipIsClipEmpty, IsClipEmpty)
    E(GdipIsEmptyRegion, IsEmptyRegion) E(GdipIsEqualRegion, IsEqualRegion) E(GdipIsInfiniteRegion, IsInfiniteRegion) E(GdipIsMatrixEqual, IsMatrixEqual)
    E(GdipIsMatrixIdentity, IsMatrixIdentity) E(GdipIsMatrixInvertible, IsMatrixInvertible) E(GdipIsOutlineVisiblePathPoint, IsOutlineVisiblePathPoint)
    E(GdipIsOutlineVisiblePathPointI, IsOutlineVisiblePathPointI) E(GdipIsStyleAvailable, IsStyleAvailable) E(GdipIsVisibleClipEmpty, IsVisibleClipEmpty)
    E(GdipIsVisiblePathPoint, IsVisiblePathPoint) E(GdipIsVisiblePathPointI, IsVisiblePathPointI) E(GdipIsVisiblePoint, IsVisiblePoint)
    E(GdipIsVisiblePointI, IsVisiblePointI) E(GdipIsVisibleRect, IsVisibleRect) E(GdipIsVisibleRectI, IsVisibleRectI) E(GdipIsVisibleRegionPoint, IsVisibleRegionPoint)
    E(GdipIsVisibleRegionPointI, IsVisibleRegionPointI) E(GdipIsVisibleRegionRect, IsVisibleRegionRect) E(GdipIsVisibleRegionRectI, IsVisibleRegionRectI)
    E(GdipLoadImageFromFile, LoadImageFromFile) E(GdipLoadImageFromFileICM, LoadImageFromFileICM) E(GdipLoadImageFromStream, LoadImageFromStream)
    E(GdipLoadImageFromStreamICM, LoadImageFromStreamICM) E(GdipMeasureCharacterRanges, MeasureCharacterRanges) E(GdipMeasureDriverString, MeasureDriverString)
    E(GdipMeasureString, MeasureString) E(GdipMultiplyLineTransform, MultiplyLineTransform) E(GdipMultiplyMatrix, MultiplyMatrix)
    E(GdipMultiplyPathGradientTransform, MultiplyPathGradientTransform) E(GdipMultiplyPenTransform, MultiplyPenTransform)
    E(GdipMultiplyTextureTransform, MultiplyTextureTransform) E(GdipMultiplyWorldTransform, MultiplyWorldTransform)
    E(GdipNewInstalledFontCollection, NewInstalledFontCollection) E(GdipNewPrivateFontCollection, NewPrivateFontCollection) E(GdipPathIterCopyData, PathIterCopyData)
    E(GdipPathIterEnumerate, PathIterEnumerate) E(GdipPathIterGetCount, PathIterGetCount) E(GdipPathIterGetSubpathCount, PathIterGetSubpathCount)
    E(GdipPathIterHasCurve, PathIterHasCurve) E(GdipPathIterIsValid, PathIterIsValid) E(GdipPathIterNextMarker, PathIterNextMarker)
    E(GdipPathIterNextMarkerPath, PathIterNextMarkerPath) E(GdipPathIterNextPathType, PathIterNextPathType) E(GdipPathIterNextSubpath, PathIterNextSubpath)
    E(GdipPathIterNextSubpathPath, PathIterNextSubpathPath) E(GdipPathIterRewind, PathIterRewind) E(GdipPrivateAddFontFile, PrivateAddFontFile)
    E(GdipPrivateAddMemoryFont, PrivateAddMemoryFont) E(GdipReleaseDC, ReleaseDC) E(GdipRemovePropertyItem, RemovePropertyItem) E(GdipResetClip, ResetClip)
    E(GdipResetImageAttributes, ResetImageAttributes) E(GdipResetLineTransform, ResetLineTransform) E(GdipResetPageTransform, ResetPageTransform)
    E(GdipResetPath, ResetPath) E(GdipResetPathGradientTransform, ResetPathGradientTransform) E(GdipResetPenTransform, ResetPenTransform)
    E(GdipResetTextureTransform, ResetTextureTransform) E(GdipResetWorldTransform, ResetWorldTransform) E(GdipRestoreGraphics, RestoreGraphics)
    E(GdipReversePath, ReversePath) E(GdipRotateLineTransform, RotateLineTransform) E(GdipRotateMatrix, RotateMatrix)
    E(GdipRotatePathGradientTransform, RotatePathGradientTransform) E(GdipRotatePenTransform, RotatePenTransform) E(GdipRotateTextureTransform, RotateTextureTransform)
    E(GdipRotateWorldTransform, RotateWorldTransform) E(GdipSaveGraphics, SaveGraphics) E(GdipSaveImageToFile, SaveImageToFile) E(GdipSaveImageToStream, SaveImageToStream)
    E(GdipScaleLineTransform, ScaleLineTransform) E(GdipScaleMatrix, ScaleMatrix) E(GdipScalePathGradientTransform, ScalePathGradientTransform)
    E(GdipScalePenTransform, ScalePenTransform) E(GdipScaleTextureTransform, ScaleTextureTransform) E(GdipScaleWorldTransform, ScaleWorldTransform)
    E(GdipSetAdjustableArrowCapFillState, SetAdjustableArrowCapFillState) E(GdipSetAdjustableArrowCapHeight, SetAdjustableArrowCapHeight)
    E(GdipSetAdjustableArrowCapMiddleInset, SetAdjustableArrowCapMiddleInset) E(GdipSetAdjustableArrowCapWidth, SetAdjustableArrowCapWidth)
    E(GdipSetClipGraphics, SetClipGraphics) E(GdipSetClipHrgn, SetClipHrgn) E(GdipSetClipPath, SetClipPath) E(GdipSetClipRect, SetClipRect)
    E(GdipSetClipRectI, SetClipRectI) E(GdipSetClipRegion, SetClipRegion) E(GdipSetCompositingMode, SetCompositingMode) E(GdipSetCompositingQuality, SetCompositingQuality)
    E(GdipSetCustomLineCapBaseCap, SetCustomLineCapBaseCap) E(GdipSetCustomLineCapBaseInset, SetCustomLineCapBaseInset)
    E(GdipSetCustomLineCapStrokeCaps, SetCustomLineCapStrokeCaps) E(GdipSetCustomLineCapStrokeJoin, SetCustomLineCapStrokeJoin)
    E(GdipSetCustomLineCapWidthScale, SetCustomLineCapWidthScale) E(GdipSetEmpty, SetEmpty) E(GdipSetImageAttributesCachedBackground, SetImageAttributesCachedBackground)
    E(GdipSetImageAttributesColorKeys, SetImageAttributesColorKeys) E(GdipSetImageAttributesColorMatrix, SetImageAttributesColorMatrix)
    E(GdipSetImageAttributesGamma, SetImageAttributesGamma) E(GdipSetImageAttributesNoOp, SetImageAttributesNoOp)
    E(GdipSetImageAttributesOutputChannel, SetImageAttributesOutputChannel) E(GdipSetImageAttributesRemapTable, SetImageAttributesRemapTable)
    E(GdipSetImageAttributesThreshold, SetImageAttributesThreshold) E(GdipSetImageAttributesToIdentity, SetImageAttributesToIdentity)
    E(GdipSetImageAttributesWrapMode, SetImageAttributesWrapMode) E(GdipSetImagePalette, SetImagePalette) E(GdipSetInfinite, SetInfinite)
    E(GdipSetInterpolationMode, SetInterpolationMode) E(GdipSetLineBlend, SetLineBlend) E(GdipSetLineColors, SetLineColors)
    E(GdipSetLineGammaCorrection, SetLineGammaCorrection) E(GdipSetLineLinearBlend, SetLineLinearBlend) E(GdipSetLinePresetBlend, SetLinePresetBlend)
    E(GdipSetLineSigmaBlend, SetLineSigmaBlend) E(GdipSetLineTransform, SetLineTransform) E(GdipSetLineWrapMode, SetLineWrapMode)
    E(GdipSetMatrixElements, SetMatrixElements) E(GdipSetPageScale, SetPageScale) E(GdipSetPageUnit, SetPageUnit) E(GdipSetPathFillMode, SetPathFillMode)
    E(GdipSetPathGradientBlend, SetPathGradientBlend) E(GdipSetPathGradientCenterColor, SetPathGradientCenterColor)
    E(GdipSetPathGradientCenterPoint, SetPathGradientCenterPoint) E(GdipSetPathGradientCenterPointI, SetPathGradientCenterPointI)
    E(GdipSetPathGradientFocusScales, SetPathGradientFocusScales) E(GdipSetPathGradientGammaCorrection, SetPathGradientGammaCorrection)
    E(GdipSetPathGradientLinearBlend, SetPathGradientLinearBlend) E(GdipSetPathGradientPresetBlend, SetPathGradientPresetBlend)
    E(GdipSetPathGradientSigmaBlend, SetPathGradientSigmaBlend) E(GdipSetPathGradientSurroundColorsWithCount, SetPathGradientSurroundColorsWithCount)
    E(GdipSetPathGradientTransform, SetPathGradientTransform) E(GdipSetPathGradientWrapMode, SetPathGradientWrapMode) E(GdipSetPathMarker, SetPathMarker)
    E(GdipSetPenBrushFill, SetPenBrushFill) E(GdipSetPenColor, SetPenColor) E(GdipSetPenCompoundArray, SetPenCompoundArray) E(GdipSetPenCustomEndCap, SetPenCustomEndCap)
    E(GdipSetPenCustomStartCap, SetPenCustomStartCap) E(GdipSetPenDashArray, SetPenDashArray) E(GdipSetPenDashCap197819, SetPenDashCap197819)
    E(GdipSetPenDashOffset, SetPenDashOffset) E(GdipSetPenDashStyle, SetPenDashStyle) E(GdipSetPenEndCap, SetPenEndCap) E(GdipSetPenLineCap197819, SetPenLineCap197819)
    E(GdipSetPenLineJoin, SetPenLineJoin) E(GdipSetPenMiterLimit, SetPenMiterLimit) E(GdipSetPenMode, SetPenMode) E(GdipSetPenStartCap, SetPenStartCap)
    E(GdipSetPenTransform, SetPenTransform) E(GdipSetPenUnit, SetPenUnit) E(GdipSetPenWidth, SetPenWidth) E(GdipSetPixelOffsetMode, SetPixelOffsetMode)
    E(GdipSetPropertyItem, SetPropertyItem) E(GdipSetRenderingOrigin, SetRenderingOrigin) E(GdipSetSmoothingMode, SetSmoothingMode)
    E(GdipSetSolidFillColor, SetSolidFillColor) E(GdipSetStringFormatAlign, SetStringFormatAlign) E(GdipSetStringFormatDigitSubstitution, SetStringFormatDigitSubstitution)
    E(GdipSetStringFormatFlags, SetStringFormatFlags) E(GdipSetStringFormatHotkeyPrefix, SetStringFormatHotkeyPrefix)
    E(GdipSetStringFormatLineAlign, SetStringFormatLineAlign) E(GdipSetStringFormatMeasurableCharacterRanges, SetStringFormatMeasurableCharacterRanges)
    E(GdipSetStringFormatTabStops, SetStringFormatTabStops) E(GdipSetStringFormatTrimming, SetStringFormatTrimming) E(GdipSetTextContrast, SetTextContrast)
    E(GdipSetTextRenderingHint, SetTextRenderingHint) E(GdipSetTextureTransform, SetTextureTransform) E(GdipSetTextureWrapMode, SetTextureWrapMode)
    E(GdipSetWorldTransform, SetWorldTransform) E(GdipShearMatrix, ShearMatrix) E(GdipStartPathFigure, StartPathFigure)
    E(GdipStringFormatGetGenericDefault, StringFormatGetGenericDefault) E(GdipStringFormatGetGenericTypographic, StringFormatGetGenericTypographic)
    E(GdipTestControl, TestControl) E(GdipTransformMatrixPoints, TransformMatrixPoints) E(GdipTransformMatrixPointsI, TransformMatrixPointsI)
    E(GdipTransformPath, TransformPath) E(GdipTransformPoints, TransformPoints) E(GdipTransformPointsI, TransformPointsI) E(GdipTransformRegion, TransformRegion)
    E(GdipTranslateClip, TranslateClip) E(GdipTranslateClipI, TranslateClipI) E(GdipTranslateLineTransform, TranslateLineTransform) E(GdipTranslateMatrix, TranslateMatrix)
    E(GdipTranslatePathGradientTransform, TranslatePathGradientTransform) E(GdipTranslatePenTransform, TranslatePenTransform) E(GdipTranslateRegion, TranslateRegion)
    E(GdipTranslateRegionI, TranslateRegionI) E(GdipTranslateTextureTransform, TranslateTextureTransform) E(GdipTranslateWorldTransform, TranslateWorldTransform)
    E(GdipVectorTransformMatrixPoints, VectorTransformMatrixPoints) E(GdipVectorTransformMatrixPointsI, VectorTransformMatrixPointsI) E(GdipWarpPath, WarpPath)
    E(GdipWidenPath, WidenPath) E(GdipWindingModeOutline, WindingModeOutline) E(GdiplusNotificationHook, plusNotificationHook)
    E(GdiplusNotificationUnhook, plusNotificationUnhook) E(GdiplusShutdown, plusShutdown) E(GdiplusStartup, plusStartup)
    N(GdipBitmapApplyEffect) N(GdipBitmapCreateApplyEffect) N(GdipConvertToEmfPlus) N(GdipConvertToEmfPlusToFile) N(GdipConvertToEmfPlusToStream)
    N(GdipCreateBitmapFromDirectDrawSurface) N(GdipCreateEffect) E(GdipCreateMetafileFromWmf, CreateMetafileFromWmf) N(GdipCreateMetafileFromWmfFile) N(GdipDeleteEffect)
    N(GdipEnumerateMetafileDestPoint) N(GdipEnumerateMetafileDestPointI) N(GdipEnumerateMetafileDestPoints) N(GdipEnumerateMetafileDestPointsI)
    N(GdipEnumerateMetafileDestRect) N(GdipEnumerateMetafileDestRectI) N(GdipEnumerateMetafileSrcRectDestPoint) N(GdipEnumerateMetafileSrcRectDestPointI)
    N(GdipEnumerateMetafileSrcRectDestPoints) N(GdipEnumerateMetafileSrcRectDestPointsI) N(GdipEnumerateMetafileSrcRectDestRect) N(GdipEnumerateMetafileSrcRectDestRectI)
    N(GdipFindFirstImageItem) N(GdipFindNextImageItem) N(GdipGetEffectParameterSize) N(GdipGetEffectParameters) N(GdipGetImageItemData)
    N(GdipGetMetafileDownLevelRasterizationLimit) E(GdipGetMetafileHeaderFromEmf, GetMetafileHeaderFromEmf) E(GdipGetMetafileHeaderFromFile, GetMetafileHeaderFromFile) E(GdipGetMetafileHeaderFromMetafile, GetMetafileHeaderFromMetafile)
    E(GdipGetMetafileHeaderFromStream, GetMetafileHeaderFromStream) E(GdipGetMetafileHeaderFromWmf, GetMetafileHeaderFromWmf) N(GdipGetPathGradientPath) N(GdipPlayMetafileRecord) N(GdipPlayTSClientRecord) E(GdipRecordMetafile, RecordMetafile)
    E(GdipRecordMetafileFileName, RecordMetafileFileName) E(GdipRecordMetafileFileNameI, RecordMetafileFileNameI) E(GdipRecordMetafileI, RecordMetafileI) E(GdipRecordMetafileStream, RecordMetafileStream) E(GdipRecordMetafileStreamI, RecordMetafileStreamI) N(GdipSaveAdd)
    N(GdipSaveAddImage) N(GdipSetEffectParameters) N(GdipSetImageAttributesOutputChannelColorProfile) N(GdipSetMetafileDownLevelRasterizationLimit)
    N(GdipSetPathGradientPath)
#undef N
#undef E
    { NULL, NULL, NULL, NULL } };
