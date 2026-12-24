// GDI viết từ đầu: mọi phép vẽ đi qua hàng điểm 32 bit, nên vòng lặp trong cùng luôn là vòng C phẳng cho NEON.
// Bitmap 1, 4, 8, 16, 24 bit được đổi sang 32 bit theo từng hàng khi đọc và đổi lại khi ghi.
#define GUI_INTERNAL
#include "screen.h"
#include <math.h>

// GCC ở -O2 không vector hoá vòng lặp chưa biết số lần; vài hàm xử lý điểm ảnh cần mức cao hơn.
#if defined(__GNUC__) && !defined(__clang__)
#define HOT __attribute__((optimize("O3")))
#else
#define HOT
#endif

static pthread_mutex_t big_lock;
static void lock_init(void) {
    pthread_mutexattr_t a;
    pthread_mutexattr_init(&a);
    pthread_mutexattr_settype(&a, PTHREAD_MUTEX_RECURSIVE);
    pthread_mutex_init(&big_lock, &a);
}
void gui_lock(void) {
    static pthread_once_t once = PTHREAD_ONCE_INIT;
    pthread_once(&once, lock_init);
    pthread_mutex_lock(&big_lock);
}
void gui_unlock(void) { pthread_mutex_unlock(&big_lock); }
pthread_mutex_t *gui_mutex(void) { return &big_lock; }

// Khoá cả thân hàm, nên return ở đâu cũng được.
#define GDI(name) static u64 name##_(Cpu *c); API(name) { gui_lock(); u64 r_ = name##_(c); gui_unlock(); return r_; } static u64 name##_(__attribute__((unused)) Cpu *c)

// ==== vùng ====
void rgn_free(Rgn *g) { free(g->r); *g = (Rgn){ 0 }; }
static void rgn_push(Rgn *g, Rect r) {
    if (rect_empty(r)) return;
    if (g->n == g->cap) {
        int cap = g->cap ? g->cap * 2 : 4;
        Rect *p = realloc(g->r, (size_t)cap * sizeof(Rect));
        if (!p) return;
        g->r = p; g->cap = cap;
    }
    g->r[g->n++] = r;
}
void rgn_set(Rgn *g, Rect r) { g->n = 0; rgn_push(g, r); }
void rgn_copy(Rgn *g, const Rgn *s) { g->n = 0; for (int i = 0; i < s->n; i++) rgn_push(g, s->r[i]); }
void rgn_and_rect(Rgn *g, Rect r) {
    int k = 0;
    for (int i = 0; i < g->n; i++) { Rect x = rect_and(g->r[i], r); if (!rect_empty(x)) g->r[k++] = x; }
    g->n = k;
}
void rgn_sub_rect(Rgn *g, Rect s) {
    if (rect_empty(s)) return;
    int n = g->n;
    for (int i = 0; i < n;) {
        Rect a = g->r[i], x = rect_and(a, s);
        if (rect_empty(x)) { i++; continue; }
        g->r[i] = g->r[--n];
        g->r[n] = g->r[--g->n]; // giữ các phần đã cắt ở sau n
        rgn_push(g, (Rect){ a.l, a.t, a.r, x.t });
        rgn_push(g, (Rect){ a.l, x.t, x.l, x.b });
        rgn_push(g, (Rect){ x.r, x.t, a.r, x.b });
        rgn_push(g, (Rect){ a.l, x.b, a.r, a.b });
    }
}
void rgn_and(Rgn *g, const Rgn *s) {
    Rgn o = { 0 };
    for (int i = 0; i < g->n; i++) for (int k = 0; k < s->n; k++) rgn_push(&o, rect_and(g->r[i], s->r[k]));
    free(g->r);
    *g = o;
}
void rgn_sub(Rgn *g, const Rgn *s) { for (int i = 0; i < s->n; i++) rgn_sub_rect(g, s->r[i]); }
void rgn_or(Rgn *g, const Rgn *s) {
    for (int i = 0; i < s->n; i++) { rgn_sub_rect(g, s->r[i]); rgn_push(g, s->r[i]); }
}
void rgn_offset(Rgn *g, int dx, int dy) { for (int i = 0; i < g->n; i++) g->r[i] = rect_move(g->r[i], dx, dy); }
Rect rgn_box(const Rgn *g) {
    Rect b = { 0 };
    for (int i = 0; i < g->n; i++) b = rect_or(b, g->r[i]);
    return b;
}
static u64 rgn_kind(const Rgn *g) { return g->n == 0 ? 1 : g->n == 1 ? 2 : 3; }

// ==== mặt ảnh ====
static int stride_of(int w, int bpp) { return (int)(((i64)w * bpp + 31) / 32 * 4); }
static u8 fmt_of(int bpp) { return bpp == 1 ? F1 : bpp == 4 ? F4 : bpp == 8 ? F8 : bpp == 16 ? F555 : bpp == 24 ? F24 : F32; }
static u32 pal332(int i) { return (u32)((i >> 5) * 255 / 7) << 16 | (u32)((i >> 2 & 7) * 255 / 7) << 8 | (u32)((i & 3) * 255 / 3); }

static void surf_palette(Surf *s) {
    s->ncol = s->bpp <= 8 ? 1 << s->bpp : 0;
    static const u32 vga[16] = { 0, 0x800000, 0x8000, 0x808000, 0x80, 0x800080, 0x8080, 0xc0c0c0, 0x808080, 0xff0000, 0xff00, 0xffff00, 0xff, 0xff00ff, 0xffff, 0xffffff };
    for (int i = 0; i < s->ncol; i++) s->pal[i] = s->bpp == 1 ? (i ? 0xffffff : 0) : s->bpp == 4 ? vga[i] : pal332(i);
}
static Surf *surf_make(int w, int h, int bpp) {
    if (w <= 0 || h <= 0 || w > MAXW || h > MAXW) return NULL;
    Surf *s = calloc(1, sizeof(*s));
    if (!s) return NULL;
    s->ref = 1; s->w = w; s->h = h; s->bpp = (u8)bpp; s->fmt = fmt_of(bpp); s->pitch = stride_of(w, bpp);
    if (posix_memalign(&s->mem, 64, (size_t)s->pitch * (size_t)h + 64)) { free(s); return NULL; }
    memset(s->mem, 0, (size_t)s->pitch * (size_t)h + 64);
    s->top = s->mem;
    surf_palette(s);
    return s;
}
Surf *surf_new(int w, int h) { return surf_make(w, h, 32); }
Surf *surf_ref(Surf *s) { if (s) atomic_fetch_add(&s->ref, 1); return s; }
void surf_unref(Surf *s) {
    if (!s || atomic_fetch_sub(&s->ref, 1) != 1) return;
    if (s->mapped) vg_unalloc(s->mem, s->mapped); else free(s->mem);
    free(s);
}
static inline u8 *surf_row(const Surf *s, int y) { return s->top + (ptrdiff_t)y * s->pitch; }

HOT static void row_masked(const u32 *restrict in, u32 *restrict o, int n, const u32 *mask) {
    int sh[3]; u32 top[3];
    for (int k = 0; k < 3; k++) sh[k] = mask[k] ? __builtin_ctz(mask[k]) : 0, top[k] = mask[k] >> sh[k];
    if (top[0] == 255 && top[1] == 255 && top[2] == 255) {
        int r = sh[0], g = sh[1], b = sh[2];
        for (int i = 0; i < n; i++) o[i] = (in[i] >> r & 255) << 16 | (in[i] >> g & 255) << 8 | (in[i] >> b & 255);
        return;
    }
    for (int i = 0; i < n; i++) {
        u32 v = 0;
        for (int k = 0; k < 3; k++) v = v << 8 | (top[k] ? (u32)((u64)((in[i] & mask[k]) >> sh[k]) * 255 / top[k]) : 0);
        o[i] = v;
    }
}

// Đọc n điểm từ (x, y) thành 0xAARRGGBB. pal khác NULL: thay bảng màu của mặt.
HOT static void row_load(const Surf *s, int x, int y, int n, u32 *restrict o, const u32 *pal) {
    const u8 *p = surf_row(s, y);
    if (!pal) pal = s->pal;
    switch (s->fmt) {
    case F1: for (int i = 0; i < n; i++) o[i] = pal[p[(x + i) >> 3] >> (7 - ((x + i) & 7)) & 1]; break;
    case F4: for (int i = 0; i < n; i++) o[i] = pal[p[(x + i) >> 1] >> ((x + i) & 1 ? 0 : 4) & 15]; break;
    case F8: p += x; for (int i = 0; i < n; i++) o[i] = pal[p[i]]; break;
    case F555: {
        const u16 *restrict q = (const u16 *)(const void *)p + x;
        for (int i = 0; i < n; i++) { u32 v = q[i], r = v >> 10 & 31, g = v >> 5 & 31, b = v & 31; o[i] = (r << 3 | r >> 2) << 16 | (g << 3 | g >> 2) << 8 | (b << 3 | b >> 2); }
        break; }
    case F565: {
        const u16 *restrict q = (const u16 *)(const void *)p + x;
        for (int i = 0; i < n; i++) { u32 v = q[i], r = v >> 11, g = v >> 5 & 63, b = v & 31; o[i] = (r << 3 | r >> 2) << 16 | (g << 2 | g >> 4) << 8 | (b << 3 | b >> 2); }
        break; }
    case F24: p += (ptrdiff_t)x * 3; for (int i = 0; i < n; i++) o[i] = (u32)p[i * 3] | (u32)p[i * 3 + 1] << 8 | (u32)p[i * 3 + 2] << 16; break;
    case F32: memcpy(o, p + (ptrdiff_t)x * 4, (size_t)n * 4); break;
    case FMASK32: row_masked((const u32 *)(const void *)p + x, o, n, s->mask); break;
    case FMASK16: {
        static u32 wide[MAXW]; // đang giữ khoá
        const u16 *restrict q = (const u16 *)(const void *)p + x;
        n = MIN(n, (int)MAXW);
        for (int i = 0; i < n; i++) wide[i] = q[i];
        row_masked(wide, o, n, s->mask);
        break; }
    }
}

static u32 nearest(const Surf *s, u32 v) {
    static u32 last_v, last_i; static const Surf *last_s; static u32 last_pal;
    if (last_s == s && last_v == v && s->pal[last_i] == last_pal && last_i < (u32)s->ncol) return last_i;
    u32 best = 0; int score = 1 << 30;
    for (int i = 0; i < s->ncol && score; i++) {
        int r = (int)(s->pal[i] >> 16 & 255) - (int)(v >> 16 & 255), g = (int)(s->pal[i] >> 8 & 255) - (int)(v >> 8 & 255), b = (int)(s->pal[i] & 255) - (int)(v & 255);
        int d = r * r + g * g + b * b;
        if (d < score) score = d, best = (u32)i;
    }
    last_s = s; last_v = v; last_i = best; last_pal = s->pal[best];
    return best;
}
static u32 to_mask(u32 v, u32 mask, int shift8) {
    if (!mask) return 0;
    int sh = __builtin_ctz(mask);
    return (u32)((u64)(v >> shift8 & 255) * (mask >> sh) / 255) << sh & mask;
}
HOT static void row_store(Surf *s, int x, int y, int n, const u32 *restrict in) {
    u8 *p = surf_row(s, y);
    switch (s->fmt) {
    case F1:
        for (int i = 0; i < n; i++) {
            u8 bit = (u8)(0x80 >> ((x + i) & 7)), *q = &p[(x + i) >> 3];
            *q = nearest(s, in[i] & 0xffffff) ? *q | bit : *q & (u8)~bit;
        }
        break;
    case F4:
        for (int i = 0; i < n; i++) {
            u8 *q = &p[(x + i) >> 1], v = (u8)nearest(s, in[i] & 0xffffff);
            *q = (x + i) & 1 ? (*q & 0xf0) | v : (u8)((*q & 15) | v << 4);
        }
        break;
    case F8: p += x; for (int i = 0; i < n; i++) p[i] = (u8)nearest(s, in[i] & 0xffffff); break;
    case F555: { u16 *restrict q = (u16 *)(void *)p + x; for (int i = 0; i < n; i++) q[i] = (u16)((in[i] >> 9 & 0x7c00) | (in[i] >> 6 & 0x3e0) | (in[i] >> 3 & 31)); break; }
    case F565: { u16 *restrict q = (u16 *)(void *)p + x; for (int i = 0; i < n; i++) q[i] = (u16)((in[i] >> 8 & 0xf800) | (in[i] >> 5 & 0x7e0) | (in[i] >> 3 & 31)); break; }
    case F24: p += (ptrdiff_t)x * 3; for (int i = 0; i < n; i++) p[i * 3] = (u8)in[i], p[i * 3 + 1] = (u8)(in[i] >> 8), p[i * 3 + 2] = (u8)(in[i] >> 16); break;
    case F32: memcpy(p + (ptrdiff_t)x * 4, in, (size_t)n * 4); break;
    case FMASK32: { u32 *q = (u32 *)(void *)p + x; for (int i = 0; i < n; i++) q[i] = to_mask(in[i], s->mask[0], 16) | to_mask(in[i], s->mask[1], 8) | to_mask(in[i], s->mask[2], 0); break; }
    case FMASK16: { u16 *q = (u16 *)(void *)p + x; for (int i = 0; i < n; i++) q[i] = (u16)(to_mask(in[i], s->mask[0], 16) | to_mask(in[i], s->mask[1], 8) | to_mask(in[i], s->mask[2], 0)); break; }
    }
}

// ==== phép trộn hàng ====
HOT static void rop_row(u32 *restrict d, const u32 *restrict s, const u32 *restrict p, int n, u8 rop) {
#define EACH(e) for (int i = 0; i < n; i++) d[i] = (e); return
    switch (rop) {
    case 0xcc: memcpy(d, s, (size_t)n * 4); return;
    case 0xf0: memcpy(d, p, (size_t)n * 4); return;
    case 0x00: memset(d, 0, (size_t)n * 4); return;
    case 0xff: EACH(0xffffff);
    case 0xaa: return;
    case 0x55: EACH(~d[i]);
    case 0xee: EACH(s[i] | d[i]);
    case 0x88: EACH(s[i] & d[i]);
    case 0x66: EACH(s[i] ^ d[i]);
    case 0x44: EACH(s[i] & ~d[i]);
    case 0x22: EACH(~s[i] & d[i]);
    case 0x33: EACH(~s[i]);
    case 0x11: EACH(~(s[i] | d[i]));
    case 0xc0: EACH(p[i] & s[i]);
    case 0xbb: EACH(~s[i] | d[i]);
    case 0x5a: EACH(p[i] ^ d[i]);
    case 0xfb: EACH(p[i] | ~s[i] | d[i]);
    }
#undef EACH
    u32 m[8];
    for (int k = 0; k < 8; k++) m[k] = rop >> k & 1 ? ~0u : 0;
    for (int i = 0; i < n; i++) {
        u32 P = p[i], S = s[i], D = d[i];
        u32 hi = (S & ((D & m[7]) | (~D & m[6]))) | (~S & ((D & m[5]) | (~D & m[4])));
        u32 lo = (S & ((D & m[3]) | (~D & m[2]))) | (~S & ((D & m[1]) | (~D & m[0])));
        d[i] = (P & hi) | (~P & lo);
    }
}
static bool rop_src(u8 r) { return ((r >> 2 ^ r) & 0x33) != 0; }
static bool rop_pat(u8 r) { return ((r >> 4 ^ r) & 0x0f) != 0; }
static u8 rop2_to_3(int rop2) {
    u32 v = (u32)(rop2 - 1) & 15; // bit P*2+D
    return (u8)((v & 3) | (v & 3) << 2 | (v >> 2 & 3) << 4 | (v >> 2 & 3) << 6);
}

HOT static void fill32(u32 *restrict d, u32 v, int n) { for (int i = 0; i < n; i++) d[i] = v; }

// Nguồn đã nhân sẵn alpha. a8: 256 là đậm hẳn.
HOT static void alpha_row(u32 *restrict d, const u32 *restrict s, int n, u32 a, bool per_pixel) {
    for (int i = 0; i < n; i++) {
        u32 S = s[i], D = d[i], sa = per_pixel ? S >> 24 : 255, k = 255 - (sa * a + 127) / 255;
        u32 rb = (S & 0xff00ff) * a + (D & 0xff00ff) * k + 0x800080, g = (S >> 8 & 0xff) * a + (D >> 8 & 0xff) * k + 0x80;
        rb = (rb + (rb >> 8 & 0xff00ff)) >> 8 & 0xff00ff;
        g = (g + (g >> 8)) >> 8 & 0xff;
        u32 da = ((D >> 24) * k + 127) / 255 + (sa * a + 127) / 255;
        d[i] = rb | g << 8 | (da > 255 ? 255 : da) << 24;
    }
}

// ==== đối tượng ====
typedef struct { i32 height, width, esc, orient, weight; u8 italic, underline, strike, charset, out, clip, quality, pitch; u16 face[32]; } LogFont; // bố cục LOGFONTW
_Static_assert(sizeof(LogFont) == 92, "LOGFONTW");

typedef struct DC DC;
typedef struct Obj {
    u32 h; u8 type; bool stock, dead; int used;
    union {
        struct { u32 color; int style, width; } pen;
        struct { u32 color; int style, hatch; Surf *pat; u64 hbm; } brush; // style: 0 đặc, 1 rỗng, 2 gạch, 3 hoạ tiết
        LogFont font;
        struct { Surf *s; bool dib; u64 section; u32 section_off; } bmp;
        Rgn rgn;
        struct { int n; u32 *e; } pal;
        DC *dc;
    };
} Obj;
enum { T_PEN = 1, T_BRUSH, T_DC, T_PAL = 5, T_FONT, T_BITMAP, T_RGN, T_MEMDC = 10 };

typedef struct {
    u64 pen, brush, font, bmp, pal;
    u32 text, bk, dcpen, dcbrush;
    int bkmode, rop2, stretch, align, fill, map, extra, layout, gmode;
    Pt cur, wo, vo, we, ve, borg;
} State;
typedef struct Saved { struct Saved *up; State s; Rgn clip; bool has_clip; } Saved;
struct DC {
    u32 h, hwnd;
    bool mem, whole, screen, touched, has_paint;
    Surf *s;
    Pt org, size;           // gốc của DC trên mặt ảnh
    Rgn vis, clip, paint, eff;
    bool has_clip, stale;
    u32 gen;
    int dash, depth;
    State st;
    Saved *saved;
};

static Obj **objs; static u32 obj_n, obj_cap, obj_free[4096], obj_free_n;
static u16 obj_gen[65536];
static Obj *obj_new(u8 type) {
    Obj *o = calloc(1, sizeof(*o));
    if (!o) return NULL;
    u32 i;
    if (obj_free_n > 64 || (obj_free_n && obj_n >= 65000)) { // để số cũ nghỉ một lúc, lỗi dùng lại handle dễ thấy hơn
        i = obj_free[0];
        memmove(obj_free, obj_free + 1, --obj_free_n * sizeof(u32));
    } else {
        if (obj_n >= 65535) { free(o); return NULL; }
        if (obj_n == obj_cap) {
            u32 cap = obj_cap ? obj_cap * 2 : 256;
            Obj **p = realloc(objs, cap * sizeof(*p));
            if (!p) { free(o); return NULL; }
            objs = p; obj_cap = cap;
        }
        i = obj_n++;
        if (!i) { objs[0] = NULL; i = obj_n++; }
    }
    objs[i] = o;
    o->type = type;
    o->h = (u32)(++obj_gen[i] & 0x7f) << 24 | (u32)type << 16 | i;
    return o;
}
static Obj *obj_get(u64 h) {
    u32 i = (u32)h & 0xffff;
    return i && i < obj_n && objs[i] && objs[i]->h == (u32)h ? objs[i] : NULL;
}
static Obj *obj_typed(u64 h, u8 type) { Obj *o = obj_get(h); return o && o->type == type ? o : NULL; }
static void obj_drop(Obj *o) {
    u32 i = o->h & 0xffff;
    switch (o->type) {
    case T_BRUSH: surf_unref(o->brush.pat); break;
    case T_BITMAP: surf_unref(o->bmp.s); break;
    case T_RGN: rgn_free(&o->rgn); break;
    case T_PAL: free(o->pal.e); break;
    default: break;
    }
    free(o);
    objs[i] = NULL;
    if (obj_free_n < 4096) obj_free[obj_free_n++] = i;
}

const u32 sys_color[31] = { // COLORREF, bảng màu sáng thông dụng
    0xc8c8c8, 0x000000, 0xd1b499, 0xdbcdbf, 0xf0f0f0, 0xffffff, 0x646464, 0x000000, 0x000000, 0x000000, 0xb4b4b4, 0xfcf7f4, 0xababab, 0xd77800, 0xffffff,
    0xf0f0f0, 0xa0a0a0, 0x6d6d6d, 0x000000, 0x000000, 0xffffff, 0x696969, 0xe3e3e3, 0x000000, 0xe1ffff, 0, 0xcc6600, 0xead1b9, 0xf2e4d7, 0xd77800, 0xf0f0f0 };
static u64 stock[20], sys_brush[31], def_bitmap;
static u64 stock_pen(u32 color, int style) { Obj *o = obj_new(T_PEN); o->stock = true; o->pen.color = color; o->pen.style = style; o->pen.width = 1; return o->h; }
static u64 stock_brush(u32 color, int style) { Obj *o = obj_new(T_BRUSH); o->stock = true; o->brush.color = color; o->brush.style = style; return o->h; }
static u64 stock_font(const char *face, int pitch) {
    Obj *o = obj_new(T_FONT);
    o->stock = true; o->font.height = 16; o->font.weight = 400; o->font.pitch = (u8)pitch;
    for (int i = 0; face[i]; i++) o->font.face[i] = (u8)face[i];
    return o->h;
}
static void stock_init(void) {
    if (stock[0]) return;
    static const u32 b[5] = { 0xffffff, 0xc0c0c0, 0x808080, 0x404040, 0 };
    for (int i = 0; i < 5; i++) stock[i] = stock_brush(b[i], 0);
    stock[5] = stock_brush(0, 1);
    stock[6] = stock_pen(0xffffff, 0); stock[7] = stock_pen(0, 0); stock[8] = stock_pen(0, 5);
    for (int i = 10; i <= 17; i++) if (i != 15) stock[i] = stock_font(i == 17 ? "MS Shell Dlg" : i == 16 || i == 10 || i == 11 ? "Fixedsys" : "System", 0x31);
    Obj *p = obj_new(T_PAL);
    p->stock = true; p->pal.n = 256; p->pal.e = calloc(256, 4);
    for (int i = 0; i < 256; i++) p->pal.e[i] = rgb_pix(pal332(i));
    stock[15] = p->h;
    stock[18] = stock_brush(0xffffff, 0); stock[19] = stock_pen(0, 0);
    for (int i = 0; i < 31; i++) sys_brush[i] = stock_brush(sys_color[i], 0);
    Obj *m = obj_new(T_BITMAP);
    m->stock = true; m->bmp.s = surf_make(1, 1, 1);
    def_bitmap = m->h;
}
u64 gdi_stock(int i) { gui_lock(); stock_init(); u64 h = i >= 0 && i < 20 ? stock[i] : 0; gui_unlock(); return h; }
u64 gdi_sys_brush(int i) { gui_lock(); stock_init(); u64 h = i >= 0 && i < 31 ? sys_brush[i] : 0; gui_unlock(); return h; }
Surf *surf_from_bitmap(u64 h) { Obj *o = obj_typed(h, T_BITMAP); return o ? o->bmp.s : NULL; }

// ==== DC ====
static DC *dc_get(u64 h) {
    Obj *o = obj_get(h);
    return o && (o->type == T_DC || o->type == T_MEMDC) ? o->dc : NULL;
}
static DC *dc_new(bool mem) {
    stock_init();
    Obj *o = obj_new(mem ? T_MEMDC : T_DC);
    DC *d = o ? calloc(1, sizeof(*d)) : NULL;
    if (!d) return NULL;
    o->dc = d;
    d->h = o->h; d->mem = mem; d->stale = true; d->gen = ~0u;
    d->st = (State){ .pen = stock[7], .brush = stock[0], .font = stock[13], .bmp = mem ? def_bitmap : 0, .pal = stock[15], .bk = 0xffffff, .dcbrush = 0xffffff,
                     .bkmode = 2, .rop2 = 13, .stretch = 1, .fill = 1, .map = 1, .gmode = 1, .we = { 1, 1 }, .ve = { 1, 1 } };
    if (mem) {
        d->s = surf_ref(surf_from_bitmap(def_bitmap));
        d->size = (Pt){ 1, 1 };
        rgn_set(&d->vis, (Rect){ 0, 0, 1, 1 });
    }
    return d;
}
static void unuse(u64 h) { Obj *o = obj_get(h); if (o && !o->stock && o->used > 0 && --o->used == 0 && o->dead) obj_drop(o); }
static void use(u64 h) { Obj *o = obj_get(h); if (o && !o->stock) o->used++; }
void gdi_free_dc(u64 h) {
    gui_lock();
    DC *d = dc_get(h);
    if (d) {
        unuse(d->st.pen); unuse(d->st.brush); unuse(d->st.font); unuse(d->st.bmp);
        while (d->saved) { Saved *s = d->saved; d->saved = s->up; rgn_free(&s->clip); free(s); }
        surf_unref(d->s);
        rgn_free(&d->vis); rgn_free(&d->clip); rgn_free(&d->paint); rgn_free(&d->eff);
        obj_drop(obj_get(h));
        free(d);
    }
    gui_unlock();
}
u64 gdi_window_dc(u32 hwnd, bool whole, const Rgn *clip) {
    gui_lock();
    DC *d = dc_new(false);
    u64 h = 0;
    if (d) {
        d->hwnd = hwnd; d->whole = whole; h = d->h;
        if (clip) d->has_paint = true, rgn_copy(&d->paint, clip);
    }
    gui_unlock();
    return h;
}
void gdi_paint_clip(u64 h, const Rgn *clip) {
    gui_lock();
    DC *d = dc_get(h);
    if (d) { d->has_paint = clip != NULL; if (clip) rgn_copy(&d->paint, clip); d->stale = true; }
    gui_unlock();
}
u32 gdi_dc_window(u64 h) { gui_lock(); DC *d = dc_get(h); u32 w = d ? d->hwnd : 0; gui_unlock(); return w; }
bool gdi_dc_reset(u64 h) { gui_lock(); DC *d = dc_get(h); bool t = d && d->touched; if (d) d->touched = false; gui_unlock(); return t; }

// Chuẩn bị trước mỗi phép vẽ: tính lại vùng thấy được nếu cửa sổ đã dời.
static bool dc_begin(DC *d) {
    if (!d) return false;
    if (!d->mem && d->gen != win_gen) {
        Surf *s = NULL;
        d->gen = win_gen; d->stale = true;
        d->vis.n = 0;
        if (!win_target(d->hwnd, d->whole, &s, &d->org, &d->size, &d->vis)) s = NULL;
        if (s != d->s) { surf_ref(s); surf_unref(d->s); d->s = s; }
    }
    if (d->stale) {
        d->stale = false;
        rgn_copy(&d->eff, &d->vis);
        if (d->s) rgn_and_rect(&d->eff, (Rect){ 0, 0, d->s->w, d->s->h });
        for (int k = 0; k < 2; k++) {
            if (!(k ? d->has_paint : d->has_clip)) continue;
            Rgn t = { 0 };
            rgn_copy(&t, k ? &d->paint : &d->clip);
            rgn_offset(&t, d->org.x, d->org.y);
            rgn_and(&d->eff, &t);
            rgn_free(&t);
        }
    }
    return d->s && d->eff.n;
}
static void dc_done(DC *d, Rect box, bool blit) {
    if (d->mem) return;
    i64 area = 0;
    for (int i = 0; i < d->eff.n; i++) {
        Rect x = rect_and(d->eff.r[i], box);
        if (!rect_empty(x)) area += (i64)(x.r - x.l) * (x.b - x.t);
    }
    if (!area) return;
    d->touched = true;
    win_drawn(d->hwnd, d->h, area, blit);
}
static inline int lx(const DC *d, int x) { return d->st.map == 1 ? x - d->st.wo.x + d->st.vo.x : (int)llround((double)(x - d->st.wo.x) * d->st.ve.x / (d->st.we.x ? d->st.we.x : 1)) + d->st.vo.x; }
static inline int ly(const DC *d, int y) { return d->st.map == 1 ? y - d->st.wo.y + d->st.vo.y : (int)llround((double)(y - d->st.wo.y) * d->st.ve.y / (d->st.we.y ? d->st.we.y : 1)) + d->st.vo.y; }
static inline int sx(const DC *d, int x) { return lx(d, x) + d->org.x; }
static inline int sy(const DC *d, int y) { return ly(d, y) + d->org.y; }
static Rect srect(const DC *d, int l, int t, int r, int b) {
    Rect o = { sx(d, l), sy(d, t), sx(d, r), sy(d, b) };
    if (o.l > o.r) { int k = o.l; o.l = o.r; o.r = k; }
    if (o.t > o.b) { int k = o.t; o.t = o.b; o.b = k; }
    return o;
}
static u32 pix_of(const DC *d, u32 c) {
    if (c >> 24 == 1 || c >> 24 == 0x10) { Obj *p = obj_typed(d->st.pal, T_PAL); u32 i = c & 0xffff; return p && (int)i < p->pal.n ? rgb_pix(p->pal.e[i]) : 0; }
    return rgb_pix(c & 0xffffff);
}

// ==== tô ====
typedef struct { u8 kind; u32 pix, back; bool clear; int hatch; const Surf *pat; const u32 *pal; u32 two[2]; Pt o; } Paint; // kind: 0 không vẽ, 1 đặc, 2 gạch, 3 hoạ tiết
static const u8 hatch8[6][8] = { // ngang, dọc, chéo xuống, chéo lên, ô vuông, ô chéo
    { 0, 0, 0, 0xff, 0, 0, 0, 0 }, { 8, 8, 8, 8, 8, 8, 8, 8 }, { 0x80, 0x40, 0x20, 0x10, 8, 4, 2, 1 }, { 1, 2, 4, 8, 0x10, 0x20, 0x40, 0x80 },
    { 8, 8, 8, 0xff, 8, 8, 8, 8 }, { 0x81, 0x42, 0x24, 0x18, 0x18, 0x24, 0x42, 0x81 } };
static u32 row_a[MAXW], row_b[MAXW], row_p[MAXW], row_s[MAXW * 2]; // dùng chung vì luôn giữ khoá

static Paint paint_solid(u32 pix) { return (Paint){ .kind = 1, .pix = pix }; }
static void paint_brush(DC *d, u64 h, Paint *p) {
    Obj *o = obj_typed(h, T_BRUSH);
    *p = (Paint){ .o = { d->org.x + d->st.borg.x, d->org.y + d->st.borg.y } };
    if (!o) { p->kind = 1; p->pix = 0xffffff; return; }
    if (h == stock[18]) { p->kind = 1; p->pix = pix_of(d, d->st.dcbrush); return; }
    p->kind = o->brush.style == 0 ? 1 : o->brush.style == 2 ? 2 : o->brush.style == 3 && o->brush.pat ? 3 : 0;
    p->pix = pix_of(d, o->brush.color);
    p->back = pix_of(d, d->st.bk);
    p->clear = d->st.bkmode == 1;
    p->hatch = o->brush.hatch;
    p->pat = o->brush.pat;
    if (p->kind == 3 && p->pat->fmt == F1) p->two[0] = pix_of(d, d->st.text), p->two[1] = p->back, p->pal = p->two;
}
static int wrap(int a, int n) { a %= n; return a < 0 ? a + n : a; }
static void paint_row(const Paint *p, int x, int y, int n, u32 *restrict o) {
    if (p->kind == 1) { fill32(o, p->pix, n); return; }
    if (p->kind == 2) {
        u8 bits = hatch8[p->hatch % 6][wrap(y - p->o.y, 8)];
        for (int i = 0; i < n; i++) o[i] = bits >> (7 - ((x + i - p->o.x) & 7)) & 1 ? p->pix : p->back;
        return;
    }
    int w = p->pat->w, at = wrap(x - p->o.x, w), v = wrap(y - p->o.y, p->pat->h);
    for (int i = 0; i < n;) { int k = MIN(w - at, n - i); row_load(p->pat, at, v, k, o + i, p->pal); i += k; at = 0; }
}
static void fill_at(DC *d, Rect r, const Paint *p, u8 rop) {
    Surf *s = d->s;
    for (int i = 0; i < d->eff.n; i++) {
        Rect c = rect_and(d->eff.r[i], r);
        if (rect_empty(c)) continue;
        int n = c.r - c.l;
        bool plain = p->kind == 1, direct = s->fmt == F32, see = p->kind == 2 && p->clear;
        if (plain) fill32(row_p, p->pix, n);
        for (int y = c.t; y < c.b; y++) {
            u32 *o = direct ? (u32 *)(void *)surf_row(s, y) + c.l : row_a;
            if (!direct && (rop != 0xf0 || see)) row_load(s, c.l, y, n, row_a, NULL);
            if (see) {
                u8 bits = hatch8[p->hatch % 6][wrap(y - p->o.y, 8)];
                for (int k = 0; k < n; k++) if (bits >> (7 - ((c.l + k - p->o.x) & 7)) & 1) o[k] = p->pix;
            } else {
                if (!plain) paint_row(p, c.l, y, n, row_p);
                rop_row(o, row_p, row_p, n, rop);
            }
            if (!direct) row_store(s, c.l, y, n, row_a);
        }
    }
}
static void fill_rgn(DC *d, const Rgn *g, const Paint *p, u8 rop) { for (int i = 0; i < g->n; i++) fill_at(d, g->r[i], p, rop); }

void gdi_fill(u64 h, Rect r, u64 brush) {
    gui_lock();
    DC *d = dc_get(h);
    if (dc_begin(d)) {
        Paint p;
        if (brush && brush <= 31) brush = gdi_sys_brush((int)brush - 1);
        paint_brush(d, brush, &p);
        r = srect(d, r.l, r.t, r.r, r.b);
        if (p.kind) fill_at(d, r, &p, 0xf0), dc_done(d, r, false);
    }
    gui_unlock();
}
void gdi_fill_color(u64 h, Rect r, u32 color) {
    gui_lock();
    DC *d = dc_get(h);
    if (dc_begin(d)) {
        Paint p = paint_solid(rgb_pix(color));
        r = srect(d, r.l, r.t, r.r, r.b);
        fill_at(d, r, &p, 0xf0);
        dc_done(d, r, false);
    }
    gui_unlock();
}

// ==== chép ảnh ====
typedef struct { const Surf *s; const u32 *pal; bool key; u32 back; } Source; // key: đích 1 bit, điểm bằng màu nền thành 1
typedef enum { M_ROP, M_ALPHA, M_KEY } BlitMode;
static i32 xmap[MAXW];

HOT static void lerp_rows(const u32 *restrict a, const u32 *restrict b, u32 *restrict o, int n, u32 f) {
    for (int i = 0; i < n; i++) {
        u32 rb = ((a[i] & 0xff00ff) * (256 - f) + (b[i] & 0xff00ff) * f) >> 8 & 0xff00ff;
        u32 ag = ((a[i] >> 8 & 0xff00ff) * (256 - f) + (b[i] >> 8 & 0xff00ff) * f) & 0xff00ff00;
        o[i] = rb | ag;
    }
}

// dr, sr đã chuẩn hoá theo toạ độ mặt ảnh, mx và my là lật.
static void blit(DC *d, Rect dr, const Source *q, Rect sr, bool mx, bool my, u8 rop, BlitMode mode, u32 param, const Paint *pat, bool smooth) {
    const Surf *s = q->s;
    int dw = dr.r - dr.l, dh = dr.b - dr.t, sw = sr.r - sr.l, sh = sr.b - sr.t;
    if (dw <= 0 || dh <= 0 || sw <= 0 || sh <= 0) return;
    bool same = dw == sw && dh == sh && !mx && !my, twice = !mx && !smooth && dw == sw * 2;
    Rect lim = dr;
    if (same) { // phần nguồn nằm ngoài ảnh thì không vẽ
        lim = rect_and(lim, (Rect){ dr.l - sr.l, dr.t - sr.t, dr.l - sr.l + s->w, dr.t - sr.t + s->h });
        smooth = false;
    } else if (sw > MAXW || (smooth && (dw < sw || dh < sh))) smooth = false;
    Surf *snap = NULL;
    if (s->top == d->s->top) { // nguồn và đích cùng một mặt: chụp trước phần nguồn
        Rect r = rect_and(sr, (Rect){ 0, 0, s->w, s->h });
        if (rect_empty(r) || !(snap = surf_new(r.r - r.l, r.b - r.t))) return;
        for (int y = r.t; y < r.b; y++) row_load(s, r.l, y, r.r - r.l, (u32 *)(void *)surf_row(snap, y - r.t), q->pal);
        lim = same ? rect_and(lim, rect_move(r, dr.l - sr.l, dr.t - sr.t)) : lim;
        sr = rect_move(sr, -r.l, -r.t);
        s = snap;
    }
    const u32 *spal = snap ? NULL : q->pal;
    for (int i = 0; i < d->eff.n; i++) {
        Rect c = rect_and(d->eff.r[i], lim);
        if (rect_empty(c)) continue;
        int n = c.r - c.l, last = -1, x0 = 0, xn = 0;
        if (!same) { // cột nguồn cho từng cột đích
            i32 lo = s->w - 1, hi = 0;
            for (int k = 0; k < n; k++) {
                int at = c.l - dr.l + k;
                if (mx) at = dw - 1 - at;
                i64 v = smooth ? ((i64)(2 * at + 1) * sw * 128 / dw - 128) + (i64)sr.l * 256 : sr.l + (i64)(2 * at + 1) * sw / (2 * dw);
                i64 top = smooth ? (i64)(MIN(sr.r, s->w) - 1) * 256 : MIN(sr.r, s->w) - 1, bot = (i64)MAX(sr.l, 0) * (smooth ? 256 : 1);
                v = v > top ? top : v;
                v = v < bot ? bot : v;
                xmap[k] = (i32)v;
                i32 col = smooth ? (i32)(v >> 8) : (i32)v;
                lo = MIN(lo, col); hi = MAX(hi, col);
            }
            x0 = lo; xn = MIN(hi + 2, s->w) - lo;
            if (xn > MAXW * 2 || xn <= 0) continue;
            for (int k = 0; k < n; k++) xmap[k] -= smooth ? x0 * 256 : x0;
        }
        bool direct_s = same && s->fmt == F32 && !q->key && !spal, direct_d = d->s->fmt == F32;
        for (int y = c.t; y < c.b; y++) {
            const u32 *in;
            if (same) {
                int u = y - dr.t + sr.t;
                if (direct_s) in = (const u32 *)(const void *)surf_row(s, u) + (c.l - dr.l + sr.l);
                else row_load(s, c.l - dr.l + sr.l, u, n, row_b, spal), in = row_b;
            } else {
                int at = my ? dh - 1 - (y - dr.t) : y - dr.t;
                i64 v = smooth ? ((i64)(2 * at + 1) * sh * 128 / dh - 128) + (i64)sr.t * 256 : sr.t + (i64)(2 * at + 1) * sh / (2 * dh);
                i64 top = (i64)MIN(sr.b, s->h) - 1, bot = MAX(sr.t, 0);
                if (top < bot) break;
                in = row_b;
                if (smooth) {
                    v = v > top * 256 ? top * 256 : v < bot * 256 ? bot * 256 : v;
                    int u = (int)(v >> 8), u2 = MIN(u + 1, (int)top);
                    static u32 ra[MAXW + 2], rb[MAXW + 2];
                    if (xn > MAXW) break;
                    if (last != u) row_load(s, x0, u, xn, ra, spal), row_load(s, x0, u2, xn, rb, spal), last = u;
                    lerp_rows(ra, rb, row_s, xn, (u32)v & 255);
                    row_s[xn] = row_s[xn - 1];
                    for (int k = 0; k < n; k++) {
                        u32 a = row_s[xmap[k] >> 8], b = row_s[(xmap[k] >> 8) + 1], f = (u32)xmap[k] & 255;
                        row_b[k] = (((a & 0xff00ff) * (256 - f) + (b & 0xff00ff) * f) >> 8 & 0xff00ff) | (((a >> 8 & 0xff00ff) * (256 - f) + (b >> 8 & 0xff00ff) * f) & 0xff00ff00);
                    }
                } else {
                    v = v > top ? top : v < bot ? bot : v;
                    if (last != (int)v) { // phóng to thì nhiều hàng đích dùng chung một hàng nguồn
                        last = (int)v;
                        const u32 *src = row_s;
                        if (s->fmt == F32 && !spal) src = (const u32 *)(const void *)surf_row(s, last) + x0;
                        else row_load(s, x0, last, xn, row_s, spal);
                        if (twice && c.l == dr.l && !(n & 1) && sr.l >= 0 && sr.l + n / 2 <= s->w) {
                            u32 *restrict o = row_b;
                            for (int k = 0; k < n / 2; k++) o[2 * k] = o[2 * k + 1] = src[k];
                        } else for (int k = 0; k < n; k++) row_b[k] = src[xmap[k]];
                    }
                }
            }
            if (q->key) { // màu -> 1 bit
                for (int k = 0; k < n; k++) row_a[k] = (in[k] & 0xffffff) == q->back ? 0xffffff : 0;
                in = memcpy(row_s, row_a, (size_t)n * 4);
            }
            u32 *o = direct_d ? (u32 *)(void *)surf_row(d->s, y) + c.l : row_a;
            if (!direct_d && !(mode == M_ROP && (rop == 0xcc))) row_load(d->s, c.l, y, n, row_a, NULL);
            if (mode == M_ALPHA) alpha_row(o, in, n, param & 255, param >> 8 & 1);
            else if (mode == M_KEY) { for (int k = 0; k < n; k++) o[k] = (in[k] & 0xffffff) == param ? o[k] : in[k]; }
            else {
                if (pat && rop_pat(rop)) paint_row(pat, c.l, y, n, row_p);
                rop_row(o, in, row_p, n, rop);
            }
            if (!direct_d) row_store(d->s, c.l, y, n, row_a);
        }
    }
    surf_unref(snap);
}

static void norm(int *a, int *b, bool *mirror) { // [a, b) có thể ngược
    if (*a > *b) { int t = *a; *a = *b + 1; *b = t + 1; *mirror ^= true; }
}
void surf_stretch(Surf *t, Rect to, const Surf *s, bool smooth) {
    gui_lock();
    DC d = { .mem = true, .s = t };
    rgn_set(&d.eff, rect_and(to, (Rect){ 0, 0, t->w, t->h }));
    blit(&d, to, &(Source){ .s = s }, (Rect){ 0, 0, s->w, s->h }, false, false, 0xcc, M_ROP, 0, NULL, smooth);
    rgn_free(&d.eff);
    gui_unlock();
}
void gdi_draw_surf(u64 h, const Surf *s, Rect to, bool alpha) {
    gui_lock();
    DC *d = dc_get(h);
    if (s && dc_begin(d)) {
        Rect r = srect(d, to.l, to.t, to.r, to.b);
        blit(d, r, &(Source){ .s = s }, (Rect){ 0, 0, s->w, s->h }, false, false, 0xcc, alpha ? M_ALPHA : M_ROP, 255 | 256, NULL, true);
        dc_done(d, r, false);
    }
    gui_unlock();
}
void gdi_blit_bitmap(u64 h, u64 hbm, Rect to) { gui_lock(); gdi_draw_surf(h, surf_from_bitmap(hbm), to, false); gui_unlock(); }

static bool window_dc(u64 h, u32 *hwnd) {
    gui_lock();
    DC *d = dc_get(h);
    bool w = d && !d->mem;
    if (w) *hwnd = d->hwnd;
    gui_unlock();
    return w;
}
// Gọi khi chưa giữ khoá, vì có thể phải trình khung trước.
static void pre_blit(u64 h, int w, int hh, u32 rop) {
    u32 win;
    if ((rop >> 16 & 255) == 0xcc && window_dc(h, &win)) win_blit_begin(win, h, llabs((i64)w * hh));
}

static u64 dc_blit(u64 hd, int x, int y, int w, int h, u64 hs, int x2, int y2, int w2, int h2, u32 rop, BlitMode mode, u32 param) {
    DC *d = dc_get(hd), *s = dc_get(hs);
    u8 r = (u8)(rop >> 16);
    if (!d) return 0;
    Paint pat = { 0 };
    if (mode == M_ROP) {
        if (rop_pat(r)) paint_brush(d, d->st.brush, &pat);
        if (!rop_src(r)) {
            if (dc_begin(d)) {
                Rect t = srect(d, x, y, x + w, y + h);
                if (!rop_pat(r)) pat = paint_solid(0);
                if (pat.kind) fill_at(d, t, &pat, r), dc_done(d, t, false);
            }
            return 1;
        }
    }
    if (!s) return 0;
    dc_begin(s);
    if (!s->s) return mode == M_ROP;
    if (!dc_begin(d)) return 1;
    bool mx = false, my = false;
    Rect to = { sx(d, x), sy(d, y), sx(d, x + w), sy(d, y + h) }, from = { sx(s, x2), sy(s, y2), sx(s, x2 + w2), sy(s, y2 + h2) };
    norm(&to.l, &to.r, &mx); norm(&to.t, &to.b, &my); norm(&from.l, &from.r, &mx); norm(&from.t, &from.b, &my);
    Obj *sb = obj_typed(s->st.bmp, T_BITMAP);
    Source q = { .s = s->s };
    u32 two[2] = { pix_of(d, d->st.text), pix_of(d, d->st.bk) };
    if (s->s->fmt == F1 && d->s->fmt != F1 && !(sb && sb->bmp.dib)) q.pal = two;
    if (d->s->fmt == F1 && s->s->fmt != F1) q.key = true, q.back = pix_of(s, s->st.bk);
    blit(d, to, &q, from, mx, my, r, mode, param, &pat, d->st.stretch == 4 && mode == M_ROP && s->s->fmt > F8);
    dc_done(d, to, mode == M_ROP && r == 0xcc);
    return 1;
}
GDI(gdi32_BitBlt2) { int w = I32(3), h = I32(4); return dc_blit(arg(c, 0), I32(1), I32(2), w, h, arg(c, 5), I32(6), I32(7), w, h, U32(8), M_ROP, 0); }
API(gdi32_BitBlt) { pre_blit(arg(c, 0), I32(3), I32(4), U32(8)); return gdi32_BitBlt2(c); }
GDI(gdi32_StretchBlt2) { return dc_blit(arg(c, 0), I32(1), I32(2), I32(3), I32(4), arg(c, 5), I32(6), I32(7), I32(8), I32(9), U32(10), M_ROP, 0); }
API(gdi32_StretchBlt) { pre_blit(arg(c, 0), I32(3), I32(4), U32(10)); return gdi32_StretchBlt2(c); }
GDI(gdi32_GdiAlphaBlend) {
    u32 f = U32(10); // BLENDFUNCTION: op, cờ, alpha chung, định dạng
    return dc_blit(arg(c, 0), I32(1), I32(2), I32(3), I32(4), arg(c, 5), I32(6), I32(7), I32(8), I32(9), 0xcc0020, M_ALPHA, (f >> 16 & 255) | (f >> 24 & 1) << 8);
}
GDI(gdi32_GdiTransparentBlt) { return dc_blit(arg(c, 0), I32(1), I32(2), I32(3), I32(4), arg(c, 5), I32(6), I32(7), I32(8), I32(9), 0xcc0020, M_KEY, rgb_pix(U32(10) & 0xffffff)); }
GDI(gdi32_MaskBlt) { // mặt nạ 1 bit chọn giữa hai ROP; ở đây vẽ ROP trước qua mặt nạ, còn ROP nền thường là "giữ nguyên"
    DC *d = dc_get(arg(c, 0)), *s = dc_get(arg(c, 5));
    Surf *m = surf_from_bitmap(arg(c, 8));
    int w = I32(3), h = I32(4), mx = I32(9), my = I32(10);
    u32 rop = U32(11);
    if (!m) return dc_blit(arg(c, 0), I32(1), I32(2), w, h, arg(c, 5), I32(6), I32(7), w, h, rop & 0xffffff, M_ROP, 0);
    if (!d || !s || !dc_begin(d)) return 0;
    Rgn keep = { 0 }, old = d->eff;
    int X = sx(d, I32(1)), Y = sy(d, I32(2));
    for (int y = 0; y < h && y + my < m->h; y++) for (int x = 0, e; x < w && x + mx < m->w; x = e + 1) {
        for (e = x; e < w && e + mx < m->w && surf_row(m, y + my)[(e + mx) >> 3] >> (7 - ((e + mx) & 7)) & 1; e++) {}
        rgn_push(&keep, (Rect){ X + x, Y + y, X + e, Y + y + 1 });
    }
    d->eff = (Rgn){ 0 };
    rgn_copy(&d->eff, &old);
    rgn_and(&d->eff, &keep);
    u64 r = dc_blit(arg(c, 0), I32(1), I32(2), w, h, arg(c, 5), I32(6), I32(7), w, h, rop & 0xffffff, M_ROP, 0);
    rgn_free(&d->eff);
    d->eff = old;
    rgn_free(&keep);
    return r;
}
GDI(gdi32_PatBlt) {
    u32 r = U32(5);
    return dc_blit(arg(c, 0), I32(1), I32(2), I32(3), I32(4), 0, 0, 0, 0, 0, r, M_ROP, 0);
}

// ==== DIB ====
typedef struct { u32 size; i32 w, h; u16 planes, bpp; u32 comp, bytes; i32 xppm, yppm; u32 used, important; } DibHead; // BITMAPINFOHEADER
_Static_assert(sizeof(DibHead) == 40, "BITMAPINFOHEADER");

static u64 dib_colors(const DibHead *h, u32 *bytes) { // chỗ bắt đầu điểm ảnh khi bảng màu nằm liền sau
    if (h->size == 12) { int bpp = ((const u16 *)h)[5]; *bytes = bpp <= 8 ? 3u << bpp : 0; return 12 + *bytes; }
    u32 n = h->bpp <= 8 ? (h->used && h->used <= 256 ? h->used : 1u << h->bpp) : 0;
    *bytes = n * 4 + (h->size == 40 && h->comp == 3 ? 12 : h->size == 40 && h->comp == 6 ? 16 : 0);
    return h->size + (u64)*bytes;
}
// Nhìn vùng nhớ của chương trình như một Surf, không chép.
static bool dib_view(Surf *o, const DibHead *h, const void *bits, bool pal_index, const DC *d) {
    memset(o, 0, sizeof(*o));
    const u8 *after = (const u8 *)h + h->size;
    if (h->size == 12) {
        const u16 *k = (const u16 *)(const void *)((const u8 *)h + 4);
        o->w = k[0]; o->h = k[1]; o->bpp = (u8)k[3]; o->bottom_up = true;
    } else {
        o->w = h->w; o->h = h->h < 0 ? -h->h : h->h; o->bpp = (u8)h->bpp; o->bottom_up = h->h > 0;
        if (h->comp == 1 || h->comp == 2 || h->comp > 3) return false;
    }
    if (o->w <= 0 || o->w > MAXW * 4 || !(o->bpp == 1 || o->bpp == 4 || o->bpp == 8 || o->bpp == 16 || o->bpp == 24 || o->bpp == 32)) return false;
    o->ref = 1;
    o->fmt = fmt_of(o->bpp);
    if (h->size != 12 && h->comp == 3 && o->bpp >= 16) {
        const u32 *m = h->size >= 52 ? (const u32 *)(const void *)((const u8 *)h + 40) : (const u32 *)(const void *)after;
        memcpy(o->mask, m, 12);
        if (o->bpp == 16) o->fmt = m[0] == 0xf800 && m[1] == 0x7e0 && m[2] == 31 ? F565 : m[0] == 0x7c00 && m[1] == 0x3e0 && m[2] == 31 ? F555 : FMASK16;
        else if (o->bpp == 32) o->fmt = m[0] == 0xff0000 && m[1] == 0xff00 && m[2] == 0xff ? F32 : FMASK32;
    }
    if (o->bpp <= 8) {
        int n = h->size == 12 || !h->used || h->used > 256 ? 1 << o->bpp : (int)h->used;
        o->ncol = MIN(n, 1 << o->bpp);
        Obj *lp = pal_index && d ? obj_typed(d->st.pal, T_PAL) : NULL;
        for (int i = 0; i < o->ncol; i++) {
            if (pal_index) { u32 k = ((const u16 *)(const void *)after)[i]; o->pal[i] = lp && (int)k < lp->pal.n ? rgb_pix(lp->pal.e[k]) : 0; }
            else if (h->size == 12) { const u8 *t = after + i * 3; o->pal[i] = (u32)t[0] | (u32)t[1] << 8 | (u32)t[2] << 16; }
            else o->pal[i] = ((const u32 *)(const void *)after)[i] & 0xffffff;
        }
    }
    o->pitch = stride_of(o->w, o->bpp);
    o->top = (u8 *)(uintptr_t)bits;
    if (o->bottom_up) { o->top += (ptrdiff_t)(o->h - 1) * o->pitch; o->pitch = -o->pitch; }
    return true;
}
// RLE8, RLE4 -> mặt 8 bit
static Surf *rle_open(const DibHead *h, const u8 *p, const u8 *end) {
    Surf *s = surf_make(h->w, abs(h->h), 8);
    if (!s) return NULL;
    u32 bytes;
    dib_colors(h, &bytes);
    memcpy(s->pal, (const u8 *)h + h->size, MIN(bytes, 1024u));
    bool four = h->comp == 2;
    int x = 0, y = s->h - 1;
#define PUT(v) do { if (x < s->w && y >= 0) surf_row(s, y)[x] = (u8)(v); x++; } while (0)
    while (p + 1 < end && y >= 0) {
        int n = *p++, v = *p++;
        if (n) { for (int i = 0; i < n; i++) PUT(!four ? v : i & 1 ? v & 15 : v >> 4); continue; }
        if (v == 0) x = 0, y--;
        else if (v == 1) break;
        else if (v == 2) { if (p + 1 >= end) break; x += p[0]; y -= p[1]; p += 2; }
        else {
            int b = four ? (v + 1) / 2 : v;
            if (p + b > end) break;
            for (int i = 0; i < v; i++) PUT(!four ? p[i] : i & 1 ? p[i / 2] & 15 : p[i / 2] >> 4);
            p += (b + 1) & ~1;
        }
    }
#undef PUT
    return s;
}

static u64 dib_blit(DC *d, int x, int y, int w, int h, int x2, int y2, int w2, int h2, const void *bits, const DibHead *head, u32 usage, u32 rop, int first, int lines) {
    Surf v, *tmp = NULL;
    if (!d || !head || !bits) return 0;
    if (head->size >= 40 && (head->comp == 1 || head->comp == 2)) {
        tmp = rle_open(head, bits, (const u8 *)bits + (head->bytes ? head->bytes : 0x7fffffff));
        if (!tmp) return 0;
        v = *tmp; v.bottom_up = true;
    } else if (!dib_view(&v, head, bits, usage == 1, d)) return 0;
    if (dc_begin(d)) {
        bool mx = false, my = false;
        if (v.bottom_up) y2 = v.h - y2 - h2; // gốc của DIB từ dưới lên nằm ở góc dưới
        Rect to = { sx(d, x), sy(d, y), sx(d, x + w), sy(d, y + h) }, from = { x2, y2, x2 + w2, y2 + h2 };
        norm(&to.l, &to.r, &mx); norm(&to.t, &to.b, &my); norm(&from.l, &from.r, &mx); norm(&from.t, &from.b, &my);
        if (lines >= 0) { // SetDIBitsToDevice: bits chỉ chứa các hàng [first, first + lines)
            int t = v.bottom_up ? v.h - first - lines : first, b = t + lines, cut = MAX(from.t, t), end = MIN(from.b, b);
            if (v.bottom_up) v.top = (u8 *)(uintptr_t)bits - (ptrdiff_t)(v.h - 1 - first) * v.pitch; // pitch âm
            else v.top = (u8 *)(uintptr_t)bits - (ptrdiff_t)first * v.pitch;
            to.b += end - from.b; to.t += cut - from.t; from.t = cut; from.b = end;
        }
        Paint pat = { 0 };
        if (rop_pat((u8)(rop >> 16))) paint_brush(d, d->st.brush, &pat);
        Source q = { .s = &v };
        if (d->s->fmt == F1 && v.bpp > 1) q.key = true, q.back = 0xffffff;
        blit(d, to, &q, from, mx, my, (u8)(rop >> 16), M_ROP, 0, &pat, d->st.stretch == 4 && v.bpp > 8);
        dc_done(d, to, (rop >> 16 & 255) == 0xcc);
    }
    surf_unref(tmp);
    return (u64)(lines >= 0 ? lines : v.h);
}
GDI(gdi32_StretchDIBits2) {
    return dib_blit(dc_get(arg(c, 0)), I32(1), I32(2), I32(3), I32(4), I32(5), I32(6), I32(7), I32(8), P(void, 9), P(DibHead, 10), U32(11), U32(12), 0, -1);
}
API(gdi32_StretchDIBits) { pre_blit(arg(c, 0), I32(3), I32(4), U32(12)); return gdi32_StretchDIBits2(c); }
GDI(gdi32_SetDIBitsToDevice2) {
    int w = I32(3), h = I32(4);
    return dib_blit(dc_get(arg(c, 0)), I32(1), I32(2), w, h, I32(5), I32(6), w, h, P(void, 9), P(DibHead, 10), U32(11), 0xcc0020, I32(7), I32(8));
}
API(gdi32_SetDIBitsToDevice) { pre_blit(arg(c, 0), I32(3), I32(4), 0xcc0020); return gdi32_SetDIBitsToDevice2(c); }

static void surf_copy(Surf *t, int x, int y, const Surf *s, int x2, int y2, int w, int h) {
    int k = MAX(0, MAX(-x, -x2)); x += k; x2 += k; w -= k;
    k = MAX(0, MAX(-y, -y2)); y += k; y2 += k; h -= k;
    w = MIN(w, MIN(t->w - x, s->w - x2)); h = MIN(h, MIN(t->h - y, s->h - y2)); w = MIN(w, (int)MAXW);
    for (int i = 0; i < h && w > 0; i++) { row_load(s, x2, y2 + i, w, row_a, NULL); row_store(t, x, y + i, w, row_a); }
}

static u64 bitmap_obj(Surf *s, bool dib) {
    if (!s) return 0;
    Obj *o = obj_new(T_BITMAP);
    if (!o) { surf_unref(s); return 0; }
    o->bmp.s = s; o->bmp.dib = dib;
    return o->h;
}
GDI(gdi32_CreateCompatibleBitmap) {
    DC *d = dc_get(arg(c, 0));
    if (!d) return 0;
    int w = I32(1), h = I32(2);
    return bitmap_obj(surf_make(w ? w : 1, h ? h : 1, d->mem && d->s && d->s->fmt == F1 ? 1 : 32), false);
}
GDI(gdi32_CreateBitmap) {
    int w = I32(0), h = I32(1), bpp = I32(2) * I32(3);
    const u8 *bits = P(u8, 4);
    if (!w || !h) return bitmap_obj(surf_make(1, 1, 1), false);
    bpp = bpp <= 1 ? 1 : bpp <= 4 ? 4 : bpp <= 8 ? 8 : bpp <= 16 ? 16 : bpp <= 24 ? 24 : 32;
    Surf *s = surf_make(abs(w), abs(h), bpp);
    if (s && bpp == 16) s->fmt = F565;
    size_t row = ((size_t)abs(w) * (size_t)bpp + 15) / 16 * 2; // hàng của bitmap thiết bị căn 2 byte, DIB căn 4
    for (int y = 0; s && bits && y < s->h; y++) memcpy(surf_row(s, y), bits + (size_t)y * row, row);
    return bitmap_obj(s, false);
}
GDI(gdi32_CreateBitmapIndirect) {
    const i32 *b = P(i32, 0); // BITMAP: loại, rộng, cao, byte mỗi hàng, số mặt, số bit, con trỏ
    int bpp = ((const u16 *)b)[9];
    const u8 *bits = *(u8 **)(uintptr_t)(b + 6);
    Surf *s = surf_make(b[1], b[2], bpp);
    if (s && bpp == 16) s->fmt = F565;
    for (int y = 0; s && bits && y < s->h; y++) memcpy(surf_row(s, y), bits + (size_t)y * (size_t)b[3], (size_t)MIN(b[3], s->pitch));
    return bitmap_obj(s, false);
}
API(gdi32_CreateDIBSection) {
    const DibHead *head = P(DibHead, 1);
    u64 section = arg(c, 4), *out = P(u64, 3);
    u32 off = U32(5);
    Surf v, *s = NULL;
    u64 h = 0;
    if (out) *out = 0;
    u8 *mem = NULL;
    gui_lock();
    bool ok = head && dib_view(&v, head, NULL, U32(2) == 1, dc_get(arg(c, 0))) && v.h > 0 && v.h <= MAXW;
    gui_unlock();
    if (!ok) { set_err(c, 87); return 0; }
    u64 bytes = (u64)abs(v.pitch) * (u64)v.h, size = (bytes + 0xffff) & ~0xffffull;
    if (section) mem = (u8 *)kcall("MapViewOfFile", 5, section, (u64)0xf001f, (u64)0, (u64)0, (u64)0);
    else mem = vg_alloc(0, size, 3);
    if (!mem) { set_err(c, 8); return 0; }
    gui_lock();
    if ((s = malloc(sizeof(*s)))) {
        *s = v;
        s->mem = mem; s->mapped = section ? 0 : size;
        if (section) s->mem = NULL;
        s->top = mem + (section ? off : 0) + (v.bottom_up ? (ptrdiff_t)(v.h - 1) * -v.pitch : 0);
        h = bitmap_obj(s, true);
        Obj *o = obj_get(h);
        if (o) o->bmp.section = section, o->bmp.section_off = off;
        if (h && out) *out = (u64)(mem + (section ? off : 0));
    }
    gui_unlock();
    return h;
}
GDI(gdi32_CreateDIBitmap) {
    const DibHead *head = P(DibHead, 1), *info = P(DibHead, 4);
    if (!head) return 0;
    int w = head->size == 12 ? ((const u16 *)head)[2] : head->w, h = head->size == 12 ? ((const u16 *)head)[3] : abs(head->h);
    Surf v, *s = surf_make(w, h, 32);
    if (s && U32(2) & 4 && arg(c, 3) && info && dib_view(&v, info, P(void, 3), U32(5) == 1, dc_get(arg(c, 0)))) surf_copy(s, 0, 0, &v, 0, 0, w, h);
    return bitmap_obj(s, false);
}
Surf *surf_from_dib(const void *dib, u64 bytes, bool icon) {
    const DibHead *h = dib;
    u32 pal;
    if (bytes < 40 || (h->size != 12 && h->size < 40)) return NULL;
    u64 at = dib_colors(h, &pal);
    if (at >= bytes) return NULL;
    if (h->size >= 40 && (h->comp == 1 || h->comp == 2)) {
        Surf *t = rle_open(h, (const u8 *)dib + at, (const u8 *)dib + bytes), *o = t ? surf_new(t->w, t->h) : NULL;
        if (o) surf_copy(o, 0, 0, t, 0, 0, t->w, t->h);
        surf_unref(t);
        return o;
    }
    DibHead half = *h;
    Surf v;
    if (!dib_view(&v, h, (const u8 *)dib + at, false, NULL)) return NULL;
    if (icon) { // nửa dưới của ảnh là hình, nửa trên là mặt nạ
        half.h /= 2;
        v.h = half.h;
        v.top = (u8 *)(uintptr_t)dib + at + (ptrdiff_t)(v.h - 1) * stride_of(v.w, v.bpp);
    }
    u64 row = (u64)stride_of(v.w, v.bpp);
    if (v.h <= 0 || at + row * (u64)v.h > bytes) return NULL;
    Surf *o = surf_new(v.w, v.h);
    if (!o) return NULL;
    surf_copy(o, 0, 0, &v, 0, 0, v.w, v.h);
    if (!icon) return o;
    const u8 *mask = (const u8 *)dib + at + row * (u64)v.h;
    int mrow = stride_of(v.w, 1);
    bool alpha = false, has_mask = at + row * (u64)v.h + (u64)mrow * (u64)v.h <= bytes;
    for (int y = 0; y < v.h && v.bpp == 32 && !alpha; y++) for (int x = 0; x < v.w; x++) alpha |= ((u32 *)(void *)surf_row(o, y))[x] >> 24 != 0;
    for (int y = 0; y < v.h; y++) for (int x = 0; x < v.w; x++) {
        u32 *p = (u32 *)(void *)surf_row(o, y) + x;
        if (!alpha) { bool see = has_mask && mask[(size_t)(v.h - 1 - y) * (size_t)mrow + (size_t)(x >> 3)] >> (7 - (x & 7)) & 1; *p = see ? 0 : *p | 0xff000000; continue; }
        u32 a = *p >> 24;
        *p = a << 24 | (*p >> 16 & 255) * a / 255 << 16 | (*p >> 8 & 255) * a / 255 << 8 | (*p & 255) * a / 255;
    }
    return o;
}
u64 gdi_bitmap_from_dib(const void *dib, u64 bytes) {
    gui_lock();
    const DibHead *h = dib;
    Surf *s = surf_from_dib(dib, bytes, false);
    if (s && h->size >= 40 && h->bpp == 1) { // giữ 1 bit để dùng làm mặt nạ
        Surf *m = surf_make(s->w, s->h, 1);
        if (m) surf_copy(m, 0, 0, s, 0, 0, s->w, s->h), surf_unref(s), s = m;
    }
    u64 r = bitmap_obj(s, false);
    gui_unlock();
    return r;
}

GDI(gdi32_SetDIBits) {
    Surf v, *s = surf_from_bitmap(arg(c, 1));
    int first = I32(2), n = I32(3);
    if (!s || !P(void, 4) || !dib_view(&v, P(DibHead, 5), P(void, 4), U32(6) == 1, dc_get(arg(c, 0)))) return 0;
    if (v.bottom_up) v.top = P(u8, 4) - (ptrdiff_t)(v.h - 1 - first) * v.pitch; else v.top = P(u8, 4) - (ptrdiff_t)first * v.pitch;
    int t = v.bottom_up ? v.h - first - n : first;
    surf_copy(s, 0, t, &v, 0, t, v.w, n);
    return (u64)n;
}
GDI(gdi32_GetDIBits) {
    Surf v, *s = surf_from_bitmap(arg(c, 1));
    DibHead *h = P(DibHead, 5);
    int first = I32(2), n = I32(3);
    u8 *bits = P(u8, 4);
    if (!s || !h) return 0;
    if (h->size >= 40 && !h->bpp) { // chỉ hỏi kích thước
        u32 size = h->size;
        *h = (DibHead){ .size = size, .w = s->w, .h = s->h, .planes = 1, .bpp = s->bpp, .bytes = (u32)(stride_of(s->w, s->bpp) * s->h) };
        return 1;
    }
    if (h->size >= 40) h->bytes = (u32)(stride_of(h->w, h->bpp) * abs(h->h));
    if (h->size >= 40 && h->bpp <= 8) { // bảng màu đi trước, vì dib_view đọc nó
        Surf t = { .bpp = (u8)h->bpp };
        surf_palette(&t);
        if (s->bpp == h->bpp) memcpy(t.pal, s->pal, sizeof(t.pal));
        if (U32(6) == 0) memcpy((u8 *)h + h->size, t.pal, 4u << h->bpp);
        else for (int i = 0; i < 1 << h->bpp; i++) ((u16 *)(void *)((u8 *)h + h->size))[i] = (u16)i;
        h->used = 0;
    }
    if (!bits) return (u64)s->h;
    if (!dib_view(&v, h, bits, U32(6) == 1, dc_get(arg(c, 0)))) return 0;
    if (v.bottom_up) v.top = bits - (ptrdiff_t)(v.h - 1 - first) * v.pitch; else v.top = bits - (ptrdiff_t)first * v.pitch;
    int t = v.bottom_up ? v.h - first - n : first;
    if (t < 0) n += t, t = 0;
    n = MIN(n, s->h - t);
    surf_copy(&v, 0, t, s, 0, t, MIN(v.w, s->w), n);
    return n > 0 ? (u64)n : 0;
}
GDI(gdi32_GetBitmapBits) {
    Surf *s = surf_from_bitmap(arg(c, 0));
    int want = I32(1); u8 *o = P(u8, 2);
    if (!s) return 0;
    int row = (s->w * s->bpp + 15) / 16 * 2, all = row * s->h;
    if (!o) return (u64)all;
    want = MIN(want, all);
    for (int y = 0; y * row < want; y++) memcpy(o + y * row, surf_row(s, y), (size_t)MIN(row, want - y * row));
    return (u64)want;
}
GDI(gdi32_SetBitmapBits) {
    Surf *s = surf_from_bitmap(arg(c, 0));
    int n = I32(1); const u8 *in = P(u8, 2);
    if (!s || !in) return 0;
    int row = (s->w * s->bpp + 15) / 16 * 2;
    n = MIN(n, row * s->h);
    for (int y = 0; y * row < n; y++) memcpy(surf_row(s, y), in + y * row, (size_t)MIN(row, n - y * row));
    return (u64)n;
}
GDI(gdi32_SetDIBColorTable) {
    DC *d = dc_get(arg(c, 0));
    u32 first = U32(1), n = U32(2); const u32 *q = P(u32, 3);
    if (!d || !d->s || d->s->bpp > 8) return 0;
    n = first < (u32)d->s->ncol ? MIN(n, (u32)d->s->ncol - first) : 0;
    for (u32 i = 0; i < n; i++) d->s->pal[first + i] = q[i] & 0xffffff;
    return n;
}
GDI(gdi32_GetDIBColorTable) {
    DC *d = dc_get(arg(c, 0));
    u32 first = U32(1), n = U32(2);
    if (!d || !d->s || d->s->bpp > 8) return 0;
    n = first < (u32)d->s->ncol ? MIN(n, (u32)d->s->ncol - first) : 0;
    memcpy(P(u32, 3), d->s->pal + first, n * 4);
    return n;
}
static u64 bitmap_dim(Cpu *c) { Pt *p = P(Pt, 1); if (p) *p = (Pt){ 0 }; return 1; }
API(gdi32_GetBitmapDimensionEx) { return bitmap_dim(c); }

// ==== bút, cọ, chữ ====
static u64 pen_new(int style, int width, u32 color) {
    stock_init();
    Obj *o = obj_new(T_PEN);
    if (!o) return 0;
    o->pen.style = style & 15; o->pen.width = MAX(abs(width), 1); o->pen.color = color;
    return o->h;
}
GDI(gdi32_CreatePen) { return pen_new(I32(0), I32(1), U32(2)); }
GDI(gdi32_CreatePenIndirect) { const i32 *p = P(i32, 0); return pen_new(p[0], p[1], (u32)p[3]); }
GDI(gdi32_ExtCreatePen) { const u32 *b = P(u32, 2); return pen_new(I32(0), U32(0) & 0x10000 ? I32(1) : 1, b ? b[1] : 0); }
static u64 brush_new(int style, u32 color, int hatch) {
    stock_init();
    Obj *o = obj_new(T_BRUSH);
    if (!o) return 0;
    o->brush.style = style; o->brush.color = color; o->brush.hatch = hatch;
    return o->h;
}
static u64 brush_pattern(const Surf *s) {
    Surf *k = s ? surf_make(s->w, s->h, s->fmt == F1 ? 1 : 32) : NULL;
    if (!k) return 0;
    surf_copy(k, 0, 0, s, 0, 0, s->w, s->h);
    u64 h = brush_new(3, 0, 0);
    Obj *o = obj_get(h);
    if (o) o->brush.pat = k; else surf_unref(k);
    return h;
}
GDI(gdi32_CreateSolidBrush) { return brush_new(0, U32(0), 0); }
GDI(gdi32_CreateHatchBrush) { return brush_new(2, U32(1), I32(0)); }
GDI(gdi32_CreatePatternBrush) { return brush_pattern(surf_from_bitmap(arg(c, 0))); }
GDI(gdi32_CreateDIBPatternBrushPt) {
    const DibHead *h = P(DibHead, 0);
    Surf v; u32 k;
    return h && dib_view(&v, h, (const u8 *)h + dib_colors(h, &k), U32(1) == 1, NULL) ? brush_pattern(&v) : 0;
}
GDI(gdi32_CreateBrushIndirect) {
    const u32 *b = P(u32, 0);
    if (b[0] == 3) return brush_pattern(surf_from_bitmap(*(const u64 *)(const void *)(b + 2)));
    return brush_new(b[0] == 1 ? 1 : b[0] == 2 ? 2 : 0, b[1], (int)b[2]);
}
static u64 font_new(const LogFont *f) { stock_init(); Obj *o = obj_new(T_FONT); if (!o) return 0; o->font = *f; return o->h; }
static void lf_from_a(LogFont *o, const u8 *a) { memcpy(o, a, 28); memset(o->face, 0, 64); a2w((const char *)a + 28, (i64)strnlen((const char *)a + 28, 32), o->face, 32); }
static void lf_to_a(u8 *a, const LogFont *f) { memcpy(a, f, 28); memset(a + 28, 0, 32); w2a(f->face, (i64)wlen(f->face), (char *)a + 28, 32); }
GDI(gdi32_CreateFontIndirectW) { return P(LogFont, 0) ? font_new(P(LogFont, 0)) : 0; }
GDI(gdi32_CreateFontIndirectA) { LogFont f; if (!P(u8, 0)) return 0; lf_from_a(&f, P(u8, 0)); return font_new(&f); }
GDI(gdi32_CreateFontIndirectExW) { return P(LogFont, 0) ? font_new(P(LogFont, 0)) : 0; }
GDI(gdi32_CreateFontIndirectExA) { LogFont f; if (!P(u8, 0)) return 0; lf_from_a(&f, P(u8, 0)); return font_new(&f); }
static u64 font_args(Cpu *c, bool wide) {
    LogFont f = { I32(0), I32(1), I32(2), I32(3), I32(4), (u8)arg(c, 5), (u8)arg(c, 6), (u8)arg(c, 7), (u8)arg(c, 8), (u8)arg(c, 9), (u8)arg(c, 10), (u8)arg(c, 11), (u8)arg(c, 12), { 0 } };
    if (arg(c, 13)) {
        if (wide) { const u16 *p = P(u16, 13); for (int i = 0; i < 31 && p[i]; i++) f.face[i] = p[i]; }
        else a2w(P(char, 13), -1, f.face, 32);
    }
    return font_new(&f);
}
GDI(gdi32_CreateFontA) { return font_args(c, false); }
GDI(gdi32_CreateFontW) { return font_args(c, true); }

GDI(gdi32_GetStockObject) { return gdi_stock(I32(0)); }
GDI(gdi32_DeleteObject) {
    Obj *o = obj_get(arg(c, 0));
    if (!o) return 0;
    if (o->stock) return 1;
    if (o->type == T_DC || o->type == T_MEMDC) { gdi_free_dc(o->h); return 1; }
    if (o->used > 0) o->dead = true; else obj_drop(o); // đang được chọn vào một DC: bỏ sau khi DC thả ra
    return 1;
}
GDI(gdi32_GetObjectType) { Obj *o = obj_get(arg(c, 0)); return o ? o->type : 0; }
static u64 get_object(Cpu *c, bool wide) {
    Obj *o = obj_get(arg(c, 0));
    int cap = I32(1); void *out = P(void, 2);
    if (!o) return 0;
    u8 b[104] = { 0 };
    int n = 0;
    switch (o->type) {
    case T_PEN: { i32 v[4] = { o->pen.style, o->pen.width, 0, (i32)o->pen.color }; memcpy(b, v, n = 16); break; }
    case T_BRUSH: { u32 v[4] = { (u32)o->brush.style, o->brush.color, (u32)o->brush.hatch, 0 }; memcpy(b, v, n = 16); break; }
    case T_FONT: if (wide) memcpy(b, &o->font, n = 92); else lf_to_a(b, &o->font), n = 60; break;
    case T_PAL: { u16 v = (u16)o->pal.n; memcpy(b, &v, n = 2); break; }
    case T_BITMAP: {
        const Surf *s = o->bmp.s;
        i32 v[4] = { 0, s->w, s->h, o->bmp.dib ? abs(s->pitch) : (s->w * s->bpp + 15) / 16 * 2 };
        u16 k[2] = { 1, s->bpp };
        memcpy(b, v, 16); memcpy(b + 16, k, 4);
        n = 32;
        if (o->bmp.dib) {
            u64 at = (u64)(s->pitch < 0 ? s->top + (ptrdiff_t)(s->h - 1) * s->pitch : s->top);
            memcpy(b + 24, &at, 8);
            if (cap >= 104) {
                DibHead h = { .size = 40, .w = s->w, .h = s->bottom_up ? s->h : -s->h, .planes = 1, .bpp = s->bpp, .comp = s->fmt == F565 || s->fmt >= FMASK16 ? 3 : 0,
                              .bytes = (u32)(abs(s->pitch) * s->h), .used = (u32)s->ncol };
                memcpy(b + 32, &h, 40); memcpy(b + 72, s->mask, 12); memcpy(b + 88, &o->bmp.section, 8); memcpy(b + 96, &o->bmp.section_off, 4);
                n = 104;
            }
        }
        break; }
    default: return 0;
    }
    if (!out) return (u64)n;
    n = MIN(n, cap);
    memcpy(out, b, (size_t)MAX(n, 0));
    return (u64)n;
}
GDI(gdi32_GetObjectA) { return get_object(c, false); }
GDI(gdi32_GetObjectW) { return get_object(c, true); }

static u64 set_clip(DC *d, const Rgn *g) { // toạ độ thiết bị
    d->has_clip = g != NULL;
    if (g) rgn_copy(&d->clip, g); else d->clip.n = 0;
    d->stale = true;
    dc_begin(d);
    return rgn_kind(&d->eff);
}
static u64 select_obj(DC *d, u64 h) {
    Obj *o = obj_get(h);
    if (!d || !o) return 0;
    u64 *slot = NULL, old;
    switch (o->type) {
    case T_PEN: slot = &d->st.pen; break;
    case T_BRUSH: slot = &d->st.brush; break;
    case T_FONT: slot = &d->st.font; break;
    case T_RGN: return set_clip(d, &o->rgn);
    case T_BITMAP:
        if (!d->mem) return 0;
        slot = &d->st.bmp;
        surf_ref(o->bmp.s); surf_unref(d->s);
        d->s = o->bmp.s;
        d->size = (Pt){ d->s->w, d->s->h };
        rgn_set(&d->vis, (Rect){ 0, 0, d->s->w, d->s->h });
        d->stale = true;
        break;
    default: return 0;
    }
    old = *slot;
    use(h);
    *slot = h;
    unuse(old);
    return old;
}
u64 gdi_select(u64 h, u64 obj) { gui_lock(); u64 r = select_obj(dc_get(h), obj); gui_unlock(); return r; }
void gdi_text_color(u64 h, u32 color) { gui_lock(); DC *d = dc_get(h); if (d) d->st.text = color; gui_unlock(); }
GDI(gdi32_SelectObject) { return select_obj(dc_get(arg(c, 0)), arg(c, 1)); }
GDI(gdi32_GetCurrentObject) {
    DC *d = dc_get(arg(c, 0));
    if (!d) return 0;
    switch (I32(1)) { case 1: return d->st.pen; case 2: return d->st.brush; case 5: return d->st.pal; case 6: return d->st.font; case 7: return d->st.bmp; default: return 0; }
}

GDI(gdi32_CreateCompatibleDC) { screen_init(); DC *d = dc_new(true); return d ? d->h : 0; }
static u64 create_dc(void) { screen_init(); return gdi_window_dc(0, true, NULL); }
API(gdi32_CreateDCA) { return create_dc(); }
API(gdi32_CreateDCW) { return create_dc(); }
API(gdi32_CreateICA) { return create_dc(); }
API(gdi32_CreateICW) { return create_dc(); }
GDI(gdi32_DeleteDC) { if (!dc_get(arg(c, 0))) return 0; gdi_free_dc(arg(c, 0)); return 1; }
GDI(gdi32_SaveDC) {
    DC *d = dc_get(arg(c, 0));
    Saved *s = d ? calloc(1, sizeof(*s)) : NULL;
    if (!s) return 0;
    s->s = d->st; s->has_clip = d->has_clip; s->up = d->saved;
    rgn_copy(&s->clip, &d->clip);
    d->saved = s;
    return (u64)++d->depth;
}
GDI(gdi32_RestoreDC) {
    DC *d = dc_get(arg(c, 0));
    int n = I32(1);
    if (!d || !n) return 0;
    if (n < 0) n = d->depth + n + 1;
    if (n < 1 || n > d->depth) return 0;
    while (d->depth >= n) {
        Saved *s = d->saved;
        d->saved = s->up;
        if (d->depth == n) {
            State keep = s->s;
            select_obj(d, keep.pen); select_obj(d, keep.brush); select_obj(d, keep.font);
            if (d->mem && keep.bmp != d->st.bmp) select_obj(d, keep.bmp);
            keep.pen = d->st.pen; keep.brush = d->st.brush; keep.font = d->st.font; keep.bmp = d->st.bmp;
            d->st = keep;
            set_clip(d, s->has_clip ? &s->clip : NULL);
        }
        rgn_free(&s->clip);
        free(s);
        d->depth--;
    }
    return 1;
}

// ---- thuộc tính của DC ----
#define ATTR(set, get, field, T, bad) \
    GDI(gdi32_##set) { DC *d = dc_get(arg(c, 0)); if (!d) return (bad); T old = d->st.field; d->st.field = (T)arg(c, 1); return (u32)old; } \
    GDI(gdi32_##get) { DC *d = dc_get(arg(c, 0)); return d ? (u32)d->st.field : (bad); }
ATTR(SetTextColor, GetTextColor, text, u32, 0xffffffffu)
ATTR(SetBkColor, GetBkColor, bk, u32, 0xffffffffu)
ATTR(SetBkMode, GetBkMode, bkmode, int, 0)
ATTR(SetROP2, GetROP2, rop2, int, 0)
ATTR(SetStretchBltMode, GetStretchBltMode, stretch, int, 0)
ATTR(SetTextAlign, GetTextAlign, align, int, 0xffffffffu)
ATTR(SetPolyFillMode, GetPolyFillMode, fill, int, 0)
ATTR(SetTextCharacterExtra, GetTextCharacterExtra, extra, int, 0x80000000u)
ATTR(SetDCPenColor, GetDCPenColor, dcpen, u32, 0xffffffffu)
ATTR(SetDCBrushColor, GetDCBrushColor, dcbrush, u32, 0xffffffffu)
ATTR(SetGraphicsMode, GetGraphicsMode, gmode, int, 0)
ATTR(SetLayout, GetLayout, layout, int, 0xffffffffu)
GDI(gdi32_GetMapMode) { DC *d = dc_get(arg(c, 0)); return d ? (u32)d->st.map : 0; }
GDI(gdi32_SetMapMode) {
    DC *d = dc_get(arg(c, 0));
    if (!d) return 0;
    int old = d->st.map, m = I32(1);
    static const int per_inch[6] = { 0, 0, 254, 2540, 100, 1000 }; // 1 đơn vị là 0,1 mm, 0,01 mm, 0,01 in, 0,001 in, 1/1440 in
    d->st.map = m;
    if (m == 1) d->st.we = d->st.ve = (Pt){ 1, 1 };
    else if (m >= 2 && m <= 6) { int u = m == 6 ? 1440 : per_inch[m]; d->st.we = (Pt){ u, u }; d->st.ve = (Pt){ 96, -96 }; }
    return (u32)old;
}
#define ORIGIN(name, field, isext) \
    GDI(gdi32_Set##name) { DC *d = dc_get(arg(c, 0)); Pt *o = P(Pt, 3); if (!d) return 0; if (o) *o = d->st.field; \
        bool fixed = (isext) && d->st.map <= 6; if (!fixed) d->st.field = (Pt){ I32(1), I32(2) }; \
        return 1; } \
    GDI(gdi32_Get##name) { DC *d = dc_get(arg(c, 0)); Pt *o = P(Pt, 1); if (!d || !o) return 0; *o = d->st.field; return 1; }
ORIGIN(WindowOrgEx, wo, false)
ORIGIN(ViewportOrgEx, vo, false)
ORIGIN(WindowExtEx, we, true)
ORIGIN(ViewportExtEx, ve, true)
ORIGIN(BrushOrgEx, borg, false)
GDI(gdi32_OffsetViewportOrgEx) { DC *d = dc_get(arg(c, 0)); Pt *o = P(Pt, 3); if (!d) return 0; if (o) *o = d->st.vo; d->st.vo.x += I32(1); d->st.vo.y += I32(2); return 1; }
GDI(gdi32_OffsetWindowOrgEx) { DC *d = dc_get(arg(c, 0)); Pt *o = P(Pt, 3); if (!d) return 0; if (o) *o = d->st.wo; d->st.wo.x += I32(1); d->st.wo.y += I32(2); return 1; }
GDI(gdi32_GetDCOrgEx) { DC *d = dc_get(arg(c, 0)); Pt *o = P(Pt, 1); if (!d || !o) return 0; dc_begin(d); *o = d->org; return 1; }
GDI(gdi32_LPtoDP) { DC *d = dc_get(arg(c, 0)); Pt *p = P(Pt, 1); if (!d) return 0; for (int i = 0; i < I32(2); i++) p[i] = (Pt){ lx(d, p[i].x), ly(d, p[i].y) }; return 1; }
GDI(gdi32_DPtoLP) {
    DC *d = dc_get(arg(c, 0)); Pt *p = P(Pt, 1);
    if (!d) return 0;
    for (int i = 0; i < I32(2); i++) {
        p[i].x = (int)((i64)(p[i].x - d->st.vo.x) * d->st.we.x / (d->st.ve.x ? d->st.ve.x : 1)) + d->st.wo.x;
        p[i].y = (int)((i64)(p[i].y - d->st.vo.y) * d->st.we.y / (d->st.ve.y ? d->st.ve.y : 1)) + d->st.wo.y;
    }
    return 1;
}
GDI(gdi32_GetDeviceCaps) {
    DC *d = dc_get(arg(c, 0));
    bool mono = d && d->mem && d->s && d->s->fmt == F1 && d->st.bmp != def_bitmap;
    switch (I32(1)) {
    case 0: return 0x4001; case 2: return 1;
    case 4: return (u64)(screen_w * 254 / 960); case 6: return (u64)(screen_h * 254 / 960);
    case 8: case 118: return (u64)screen_w; case 10: case 117: return (u64)screen_h;
    case 12: return mono ? 1 : 32; case 14: return 1; case 16: case 18: case 24: return (u32)-1; case 22: return 1;
    case 28: return 0x1ff; case 30: return 0xfe; case 32: return 0xff; case 34: return 0x7807; case 36: return 1; case 38: return 0x7e99;
    case 40: case 42: return 36; case 44: return 51; case 88: case 90: return 96;
    case 106: return 20; case 108: return 24; case 116: return 60; case 120: return 15;
    default: return 0;
    }
}

// ==== vùng cắt ====
static Rgn *rgn_of(u64 h) { Obj *o = obj_typed(h, T_RGN); return o ? &o->rgn : NULL; }
static u64 rgn_obj(void) { stock_init(); Obj *o = obj_new(T_RGN); return o ? o->h : 0; }
static Rect ordered(int l, int t, int r, int b) { return (Rect){ MIN(l, r), MIN(t, b), MAX(l, r), MAX(t, b) }; }
static u64 rgn_rect(Rect r) { u64 h = rgn_obj(); if (h) rgn_set(rgn_of(h), r); return h; }
GDI(gdi32_CreateRectRgn) { return rgn_rect(ordered(I32(0), I32(1), I32(2), I32(3))); }
GDI(gdi32_CreateRectRgnIndirect) { Rect *r = P(Rect, 0); return rgn_rect(ordered(r->l, r->t, r->r, r->b)); }
GDI(gdi32_SetRectRgn) { Rgn *g = rgn_of(arg(c, 0)); if (!g) return 0; rgn_set(g, ordered(I32(1), I32(2), I32(3), I32(4))); return 1; }

// Mép trái của hình bo góc ở hàng thứ y (tính từ 0) của hình cao h, bán trục rx, ry.
static int round_inset(int y, int h, double rx, double ry) {
    double at = y + .5, dy = at < ry ? ry - at : at > h - ry ? at - (h - ry) : 0;
    if (dy <= 0 || ry <= 0) return 0;
    double k = 1 - dy * dy / (ry * ry);
    return (int)(rx - rx * sqrt(k > 0 ? k : 0) + .5);
}
static u64 rgn_round(Rect r, int ew, int eh) {
    u64 h = rgn_obj();
    double rx = MIN(ew, r.r - r.l) / 2., ry = MIN(eh, r.b - r.t) / 2.;
    for (int y = r.t; h && y < r.b; y++) { int k = round_inset(y - r.t, r.b - r.t, rx, ry); rgn_push(rgn_of(h), (Rect){ r.l + k, y, r.r - k, y + 1 }); }
    return h;
}
GDI(gdi32_CreateEllipticRgn) { Rect r = ordered(I32(0), I32(1), I32(2), I32(3)); return rgn_round(r, r.r - r.l, r.b - r.t); }
GDI(gdi32_CreateEllipticRgnIndirect) { Rect r = *P(Rect, 0); return rgn_round(r, r.r - r.l, r.b - r.t); }
GDI(gdi32_CreateRoundRectRgn) { return rgn_round(ordered(I32(0), I32(1), I32(2), I32(3)), abs(I32(4)), abs(I32(5))); }
GDI(gdi32_CombineRgn) {
    Rgn *o = rgn_of(arg(c, 0)), *a = rgn_of(arg(c, 1)), *b = rgn_of(arg(c, 2)), t = { 0 }, k = { 0 };
    int mode = I32(3);
    if (!o || !a || (mode != 5 && !b)) return 0;
    rgn_copy(&t, a);
    if (mode == 1) rgn_and(&t, b);
    else if (mode == 2) rgn_or(&t, b);
    else if (mode == 3) { rgn_copy(&k, b); rgn_sub(&k, a); rgn_sub(&t, b); rgn_or(&t, &k); }
    else if (mode == 4) rgn_sub(&t, b);
    rgn_copy(o, &t);
    rgn_free(&t); rgn_free(&k);
    return rgn_kind(o);
}
GDI(gdi32_OffsetRgn) { Rgn *g = rgn_of(arg(c, 0)); if (!g) return 0; rgn_offset(g, I32(1), I32(2)); return rgn_kind(g); }
GDI(gdi32_GetRgnBox) { Rgn *g = rgn_of(arg(c, 0)); if (!g) return 0; *P(Rect, 1) = rgn_box(g); return rgn_kind(g); }
GDI(gdi32_PtInRegion) { Rgn *g = rgn_of(arg(c, 0)); for (int i = 0; g && i < g->n; i++) if (rect_has(g->r[i], I32(1), I32(2))) return 1; return 0; }
GDI(gdi32_RectInRegion) { Rgn *g = rgn_of(arg(c, 0)); for (int i = 0; g && i < g->n; i++) if (!rect_empty(rect_and(g->r[i], *P(Rect, 1)))) return 1; return 0; }
GDI(gdi32_EqualRgn) {
    Rgn *a = rgn_of(arg(c, 0)), *b = rgn_of(arg(c, 1)), t = { 0 };
    if (!a || !b) return 0;
    rgn_copy(&t, a); rgn_sub(&t, b);
    int n = t.n;
    rgn_copy(&t, b); rgn_sub(&t, a);
    n += t.n;
    rgn_free(&t);
    return n == 0;
}
GDI(gdi32_GetRegionData) {
    Rgn *g = rgn_of(arg(c, 0)); u32 *o = P(u32, 2);
    if (!g) return 0;
    u32 need = 32 + (u32)g->n * 16;
    if (!o || U32(1) < need) return need;
    Rect b = rgn_box(g);
    o[0] = 32; o[1] = 1; o[2] = (u32)g->n; o[3] = (u32)g->n * 16;
    memcpy(o + 4, &b, 16);
    memcpy(o + 8, g->r, (size_t)g->n * 16);
    return need;
}
GDI(gdi32_ExtCreateRegion) {
    const u32 *in = P(u32, 2);
    u64 h = in ? rgn_obj() : 0;
    for (u32 i = 0; h && i < in[2]; i++) { Rgn one = { 1, 1, (Rect *)(uintptr_t)(in + 8 + i * 4) }; rgn_or(rgn_of(h), &one); }
    return h;
}
static u64 ext_clip(DC *d, const Rgn *g, int mode) {
    if (!d) return 0;
    if (!g) return mode == 5 ? set_clip(d, NULL) : 0;
    if (mode == 5) return set_clip(d, g);
    Rgn t = { 0 };
    dc_begin(d);
    if (d->has_clip) rgn_copy(&t, &d->clip); else rgn_set(&t, (Rect){ 0, 0, d->size.x, d->size.y });
    if (mode == 1) rgn_and(&t, g); else if (mode == 2) rgn_or(&t, g); else if (mode == 4) rgn_sub(&t, g);
    else { Rgn k = { 0 }; rgn_copy(&k, g); rgn_sub(&k, &t); rgn_sub(&t, g); rgn_or(&t, &k); rgn_free(&k); }
    u64 r = set_clip(d, &t);
    rgn_free(&t);
    return r;
}
GDI(gdi32_SelectClipRgn) { return ext_clip(dc_get(arg(c, 0)), rgn_of(arg(c, 1)), 5); }
GDI(gdi32_ExtSelectClipRgn) { return ext_clip(dc_get(arg(c, 0)), rgn_of(arg(c, 1)), I32(2)); }
static u64 clip_rect(Cpu *c, int mode) {
    DC *d = dc_get(arg(c, 0));
    if (!d) return 0;
    Rect r = ordered(lx(d, I32(1)), ly(d, I32(2)), lx(d, I32(3)), ly(d, I32(4)));
    Rgn one = { rect_empty(r) ? 0 : 1, 1, &r };
    return ext_clip(d, &one, mode);
}
GDI(gdi32_IntersectClipRect) { return clip_rect(c, 1); }
GDI(gdi32_ExcludeClipRect) { return clip_rect(c, 4); }
GDI(gdi32_OffsetClipRgn) { DC *d = dc_get(arg(c, 0)); if (!d) return 0; if (d->has_clip) rgn_offset(&d->clip, I32(1), I32(2)); d->stale = true; return 2; }
GDI(gdi32_GetClipRgn) { DC *d = dc_get(arg(c, 0)); Rgn *g = rgn_of(arg(c, 1)); if (!d || !g) return (u64)-1; if (!d->has_clip) return 0; rgn_copy(g, &d->clip); return 1; }
GDI(gdi32_GetRandomRgn) {
    DC *d = dc_get(arg(c, 0)); Rgn *g = rgn_of(arg(c, 1));
    if (!d || !g) return (u64)-1;
    dc_begin(d);
    rgn_copy(g, &d->eff);
    return 1;
}
GDI(gdi32_GetClipBox) {
    DC *d = dc_get(arg(c, 0)); Rect *o = P(Rect, 1);
    if (!d || !o) return 0;
    dc_begin(d);
    Rect b = rgn_box(&d->eff);
    b = rect_move(b, -d->org.x - d->st.vo.x + d->st.wo.x, -d->org.y - d->st.vo.y + d->st.wo.y);
    *o = d->eff.n ? b : (Rect){ 0 };
    return rgn_kind(&d->eff);
}
GDI(gdi32_RectVisible) { DC *d = dc_get(arg(c, 0)); Rect r = *P(Rect, 1); if (!dc_begin(d)) return 0; r = srect(d, r.l, r.t, r.r, r.b); for (int i = 0; i < d->eff.n; i++) if (!rect_empty(rect_and(d->eff.r[i], r))) return 1; return 0; }
GDI(gdi32_PtVisible) { DC *d = dc_get(arg(c, 0)); if (!dc_begin(d)) return 0; for (int i = 0; i < d->eff.n; i++) if (rect_has(d->eff.r[i], sx(d, I32(1)), sy(d, I32(2)))) return 1; return 0; }

// ==== hình ====
static bool pen_of(DC *d, Paint *p, int *width, int *style) {
    Obj *o = obj_typed(d->st.pen, T_PEN);
    *width = o ? o->pen.width : 1; *style = o ? o->pen.style : 0;
    *p = paint_solid(pix_of(d, o ? (d->st.pen == stock[19] ? d->st.dcpen : o->pen.color) : 0));
    return *style != 5;
}
// Đường Bresenham, không vẽ điểm cuối. Bút dày: dán một hình tròn ở mỗi bước.
static void line_to(DC *d, int x0, int y0, int x1, int y1) {
    Paint p; int w, style;
    if (!pen_of(d, &p, &w, &style)) return;
    u8 rop = rop2_to_3(d->st.rop2);
    if (w == 1 && (style == 0 || style == 6)) {
        if (y0 == y1) { fill_at(d, x0 <= x1 ? (Rect){ x0, y0, x1, y0 + 1 } : (Rect){ x1 + 1, y0, x0 + 1, y0 + 1 }, &p, rop); return; }
        if (x0 == x1) { fill_at(d, y0 <= y1 ? (Rect){ x0, y0, x0 + 1, y1 } : (Rect){ x0, y1 + 1, x0 + 1, y0 + 1 }, &p, rop); return; }
    }
    static const u8 runs[5][6] = { { 1 }, { 18, 6 }, { 3, 3 }, { 9, 6, 3, 6 }, { 9, 3, 3, 3, 3, 3 } };
    static const u8 total[5] = { 1, 24, 6, 24, 24 };
    int dx = abs(x1 - x0), dy = -abs(y1 - y0), ix = x0 < x1 ? 1 : -1, iy = y0 < y1 ? 1 : -1, e = dx + dy, r = w / 2;
    for (;;) {
        bool end = x0 == x1 && y0 == y1;
        if (end && w == 1) break;
        bool on = true;
        if (w == 1 && style >= 1 && style <= 4) {
            int at = d->dash++ % total[style], k = 0;
            while (at >= runs[style][k]) at -= runs[style][k++];
            on = !(k & 1);
            if (!on && d->st.bkmode == 2) { Paint b = paint_solid(pix_of(d, d->st.bk)); fill_at(d, (Rect){ x0, y0, x0 + 1, y0 + 1 }, &b, rop); }
        }
        if (on && w == 1) fill_at(d, (Rect){ x0, y0, x0 + 1, y0 + 1 }, &p, rop);
        else if (w > 1) for (int y = 0; y < w; y++) { int k = round_inset(y, w, w / 2., w / 2.); fill_at(d, (Rect){ x0 - r + k, y0 - r + y, x0 - r + w - k, y0 - r + y + 1 }, &p, rop); }
        if (end) break;
        int e2 = 2 * e;
        if (e2 >= dy) e += dy, x0 += ix;
        if (e2 <= dx) e += dx, y0 += iy;
    }
}
static Rect grow(Rect r, int k) { return (Rect){ r.l - k, r.t - k, r.r + k, r.b + k }; }
static Rect pts_box(const Pt *p, int n) {
    Rect b = { p[0].x, p[0].y, p[0].x + 1, p[0].y + 1 };
    for (int i = 1; i < n; i++) b = rect_or(b, (Rect){ p[i].x, p[i].y, p[i].x + 1, p[i].y + 1 });
    return b;
}
static int pen_width(DC *d) { Obj *o = obj_typed(d->st.pen, T_PEN); return o ? o->pen.width : 1; }
static void polyline(DC *d, const Pt *p, int n) { // toạ độ mặt ảnh
    d->dash = 0;
    for (int i = 1; i < n; i++) line_to(d, p[i - 1].x, p[i - 1].y, p[i].x, p[i].y);
    if (n) dc_done(d, grow(pts_box(p, n), pen_width(d)), false);
}

GDI(gdi32_MoveToEx) { DC *d = dc_get(arg(c, 0)); Pt *o = P(Pt, 3); if (!d) return 0; if (o) *o = d->st.cur; d->st.cur = (Pt){ I32(1), I32(2) }; return 1; }
GDI(gdi32_GetCurrentPositionEx) { DC *d = dc_get(arg(c, 0)); if (!d) return 0; *P(Pt, 1) = d->st.cur; return 1; }
GDI(gdi32_LineTo) {
    DC *d = dc_get(arg(c, 0));
    if (!d) return 0;
    Pt to = { I32(1), I32(2) };
    if (dc_begin(d)) { Pt p[2] = { { sx(d, d->st.cur.x), sy(d, d->st.cur.y) }, { sx(d, to.x), sy(d, to.y) } }; polyline(d, p, 2); }
    d->st.cur = to;
    return 1;
}
static Pt *map_pts(DC *d, const Pt *in, int n, int extra) {
    Pt *p = n > 0 && n < 1 << 24 ? malloc((size_t)(n + extra) * sizeof(Pt)) : NULL;
    for (int i = 0; p && i < n; i++) p[i] = (Pt){ sx(d, in[i].x), sy(d, in[i].y) };
    return p;
}
GDI(gdi32_Polyline) {
    DC *d = dc_get(arg(c, 0));
    if (!d) return 0;
    if (dc_begin(d)) { Pt *p = map_pts(d, P(Pt, 1), I32(2), 0); if (!p) return 0; polyline(d, p, I32(2)); free(p); }
    return 1;
}
GDI(gdi32_PolylineTo) {
    DC *d = dc_get(arg(c, 0)); int n = I32(2); const Pt *in = P(Pt, 1);
    if (!d || n < 1) return 0;
    if (dc_begin(d)) {
        Pt *p = map_pts(d, in, n, 1);
        if (!p) return 0;
        memmove(p + 1, p, (size_t)n * sizeof(Pt));
        p[0] = (Pt){ sx(d, d->st.cur.x), sy(d, d->st.cur.y) };
        polyline(d, p, n + 1);
        free(p);
    }
    d->st.cur = in[n - 1];
    return 1;
}
GDI(gdi32_PolyPolyline) {
    DC *d = dc_get(arg(c, 0)); const Pt *in = P(Pt, 1); const u32 *cnt = P(u32, 2);
    if (!d) return 0;
    for (u32 i = 0; i < U32(3) && dc_begin(d); in += cnt[i++]) { Pt *p = map_pts(d, in, (int)cnt[i], 0); if (p) polyline(d, p, (int)cnt[i]); free(p); }
    return 1;
}
static u64 bezier(DC *d, const Pt *in, int n, bool from_cur) {
    if (!d) return 0;
    Pt s = from_cur ? d->st.cur : in[0];
    if (!from_cur) in++, n--;
    if (dc_begin(d)) for (int i = 0; i + 2 < n; i += 3) {
        Pt a = i ? in[i - 1] : s, p[33];
        for (int k = 0; k <= 32; k++) {
            double t = k / 32., u = 1 - t, b0 = u * u * u, b1 = 3 * u * u * t, b2 = 3 * u * t * t, b3 = t * t * t;
            p[k] = (Pt){ sx(d, (int)lround(b0 * a.x + b1 * in[i].x + b2 * in[i + 1].x + b3 * in[i + 2].x)), sy(d, (int)lround(b0 * a.y + b1 * in[i].y + b2 * in[i + 1].y + b3 * in[i + 2].y)) };
        }
        polyline(d, p, 33);
    }
    if (from_cur && n > 0) d->st.cur = in[n - 1];
    return 1;
}
GDI(gdi32_PolyBezier) { return bezier(dc_get(arg(c, 0)), P(Pt, 1), I32(2), false); }
GDI(gdi32_PolyBezierTo) { return bezier(dc_get(arg(c, 0)), P(Pt, 1), I32(2), true); }

// Tô đa giác theo tâm điểm ảnh. count[i] là số đỉnh của vòng thứ i.
typedef struct { double x; int dir; } Cross;
static int cmp_cross(const void *a, const void *b) { double x = ((const Cross *)a)->x, y = ((const Cross *)b)->x; return (x > y) - (x < y); }
static void poly_spans(const Pt *p, const int *count, int rings, bool winding, Rgn *out) {
    int total = 0;
    for (int i = 0; i < rings; i++) total += count[i];
    if (!total) return;
    Rect box = pts_box(p, total);
    Cross *x = malloc((size_t)total * sizeof(*x));
    if (!x) return;
    for (int y = MAX(box.t, -MAXW); y < MIN(box.b, (int)MAXW); y++) {
        int n = 0;
        double at = y + .5;
        const Pt *q = p;
        for (int i = 0; i < rings; q += count[i++]) for (int k = 0; k < count[i]; k++) {
            Pt a = q[k], b = q[(k + 1) % count[i]];
            if ((a.y <= at) == (b.y <= at)) continue;
            x[n++] = (Cross){ a.x + (at - a.y) * (b.x - a.x) / (b.y - a.y), a.y < b.y ? 1 : -1 };
        }
        qsort(x, (size_t)n, sizeof(*x), cmp_cross);
        for (int i = 0, w = 0; i + 1 < n; i++) {
            w += winding ? x[i].dir : 1;
            if (winding ? w : w & 1) rgn_push(out, (Rect){ (int)ceil(x[i].x - .5), y, (int)ceil(x[i + 1].x - .5), y + 1 });
        }
    }
    free(x);
}
static void polygon(DC *d, Pt *p, const int *count, int rings) { // p có chỗ cho 1 điểm thừa mỗi lần vẽ viền
    Paint b;
    paint_brush(d, d->st.brush, &b);
    int total = 0;
    for (int i = 0; i < rings; i++) total += count[i];
    if (b.kind) { Rgn g = { 0 }; poly_spans(p, count, rings, d->st.fill == 2, &g); fill_rgn(d, &g, &b, rop2_to_3(d->st.rop2)); rgn_free(&g); }
    dc_done(d, pts_box(p, total), false);
    for (int i = 0; i < rings; p += count[i++]) if (count[i] > 1) { Pt close[2] = { p[count[i] - 1], p[0] }; polyline(d, p, count[i]); polyline(d, close, 2); }
}
GDI(gdi32_Polygon) {
    DC *d = dc_get(arg(c, 0)); int n = I32(2);
    if (!d || n < 2) return 0;
    if (dc_begin(d)) { Pt *p = map_pts(d, P(Pt, 1), n, 0); if (!p) return 0; polygon(d, p, &n, 1); free(p); }
    return 1;
}
GDI(gdi32_PolyPolygon) {
    DC *d = dc_get(arg(c, 0)); const i32 *cnt = P(i32, 2); int total = 0;
    if (!d) return 0;
    for (int i = 0; i < I32(3); i++) total += cnt[i];
    if (dc_begin(d)) { Pt *p = map_pts(d, P(Pt, 1), total, 0); if (!p) return 0; polygon(d, p, cnt, I32(3)); free(p); }
    return 1;
}
GDI(gdi32_CreatePolygonRgn) { int n = I32(1); u64 h = rgn_obj(); if (h && n > 2) poly_spans(P(Pt, 0), &n, 1, I32(2) == 2, rgn_of(h)); return h; }

// Chữ nhật, chữ nhật bo góc, hình tròn là một hàm: vành ngoài bằng bút, ruột bằng cọ.
static u64 round_shape(DC *d, Rect r, int ew, int eh) {
    if (!d) return 0;
    if (!dc_begin(d)) return 1;
    Paint pen, brush; int w, style;
    bool line = pen_of(d, &pen, &w, &style);
    paint_brush(d, d->st.brush, &brush);
    u8 rop = rop2_to_3(d->st.rop2);
    int k = line ? w : 0, out = style == 6 ? 0 : (w - 1) / 2;
    if (!line) out = 0;
    r = grow(r, out);
    int W = r.r - r.l, H = r.b - r.t;
    if (W <= 0 || H <= 0) return 1;
    double rx = MIN(ew + 2 * out, W) / 2., ry = MIN(eh + 2 * out, H) / 2.;
    for (int y = 0; y < H; y++) {
        int a = round_inset(y, H, rx, ry), b = W - a;
        bool in = y >= k && y < H - k;
        int a2 = in ? k + round_inset(y - k, H - 2 * k, MAX(rx - k, 0), MAX(ry - k, 0)) : b, b2 = in ? W - a2 : b;
        if (a2 > b2) a2 = b2 = b;
        if (line) { fill_at(d, (Rect){ r.l + a, r.t + y, r.l + MAX(a2, a), r.t + y + 1 }, &pen, rop); if (b2 < b) fill_at(d, (Rect){ r.l + b2, r.t + y, r.l + b, r.t + y + 1 }, &pen, rop); }
        if (in && brush.kind) fill_at(d, (Rect){ r.l + a2, r.t + y, r.l + b2, r.t + y + 1 }, &brush, rop);
    }
    dc_done(d, r, false);
    return 1;
}
GDI(gdi32_Rectangle) { DC *d = dc_get(arg(c, 0)); if (d) dc_begin(d); return d ? round_shape(d, srect(d, I32(1), I32(2), I32(3), I32(4)), 0, 0) : 0; }
GDI(gdi32_RoundRect) { DC *d = dc_get(arg(c, 0)); if (d) dc_begin(d); return d ? round_shape(d, srect(d, I32(1), I32(2), I32(3), I32(4)), abs(I32(5)), abs(I32(6))) : 0; }
GDI(gdi32_Ellipse) { DC *d = dc_get(arg(c, 0)); if (!d) return 0; dc_begin(d); Rect r = srect(d, I32(1), I32(2), I32(3), I32(4)); return round_shape(d, r, r.r - r.l, r.b - r.t); }

static u64 arc(Cpu *c, int kind) { // 0 cung, 1 dây cung, 2 quạt
    DC *d = dc_get(arg(c, 0));
    if (!d) return 0;
    if (!dc_begin(d)) return 1;
    Rect r = srect(d, I32(1), I32(2), I32(3), I32(4));
    double cx = (r.l + r.r - 1) / 2., cy = (r.t + r.b - 1) / 2., rx = (r.r - r.l - 1) / 2., ry = (r.b - r.t - 1) / 2.;
    if (rx <= 0 || ry <= 0) return 1;
    double a0 = atan2(-(sy(d, I32(6)) - cy) / ry, (sx(d, I32(5)) - cx) / rx), a1 = atan2(-(sy(d, I32(8)) - cy) / ry, (sx(d, I32(7)) - cx) / rx);
    if (a1 <= a0) a1 += 2 * M_PI; // ngược chiều kim đồng hồ
    int n = MAX(8, MIN(720, (int)((a1 - a0) * MAX(rx, ry) / 3)));
    Pt p[724];
    for (int i = 0; i <= n; i++) { double a = a0 + (a1 - a0) * i / n; p[i] = (Pt){ (int)lround(cx + rx * cos(a)), (int)lround(cy - ry * sin(a)) }; }
    n++;
    if (kind == 2) p[n++] = (Pt){ (int)lround(cx), (int)lround(cy) };
    if (kind) polygon(d, p, &n, 1); else polyline(d, p, n);
    return 1;
}
GDI(gdi32_Arc) { return arc(c, 0); }
GDI(gdi32_Chord) { return arc(c, 1); }
GDI(gdi32_Pie) { return arc(c, 2); }

GDI(gdi32_SetPixel) {
    DC *d = dc_get(arg(c, 0));
    if (!dc_begin(d)) return 0xffffffffu;
    int x = sx(d, I32(1)), y = sy(d, I32(2));
    Rect r = { x, y, x + 1, y + 1 };
    Paint p = paint_solid(pix_of(d, U32(3)));
    fill_at(d, r, &p, 0xf0);
    dc_done(d, r, false);
    return U32(3);
}
API(gdi32_SetPixelV) { return gdi32_SetPixel(c) != 0xffffffffu; }
GDI(gdi32_GetPixel) {
    DC *d = dc_get(arg(c, 0));
    if (!dc_begin(d)) return 0xffffffffu;
    int x = sx(d, I32(1)), y = sy(d, I32(2));
    for (int i = 0; i < d->eff.n; i++) if (rect_has(d->eff.r[i], x, y)) { u32 v; row_load(d->s, x, y, 1, &v, NULL); return rgb_pix(v & 0xffffff); }
    return 0xffffffffu;
}
static u64 region_paint(DC *d, u64 hrgn, u64 brush, u8 rop) {
    Rgn *g = rgn_of(hrgn), t = { 0 };
    if (!d || !g) return 0;
    if (!dc_begin(d)) return 1;
    Paint p = paint_solid(0);
    if (rop == 0xf0) paint_brush(d, brush, &p);
    rgn_copy(&t, g);
    for (int i = 0; i < t.n; i++) t.r[i] = srect(d, t.r[i].l, t.r[i].t, t.r[i].r, t.r[i].b);
    if (p.kind) fill_rgn(d, &t, &p, rop), dc_done(d, rgn_box(&t), false);
    rgn_free(&t);
    return 1;
}
GDI(gdi32_FillRgn) { return region_paint(dc_get(arg(c, 0)), arg(c, 1), arg(c, 2), 0xf0); }
GDI(gdi32_PaintRgn) { DC *d = dc_get(arg(c, 0)); return d ? region_paint(d, arg(c, 1), d->st.brush, 0xf0) : 0; }
GDI(gdi32_InvertRgn) { return region_paint(dc_get(arg(c, 0)), arg(c, 1), 0, 0x55); }
GDI(user32_InvertRect) { Rect *r = P(Rect, 1); return dc_blit(arg(c, 0), r->l, r->t, r->r - r->l, r->b - r->t, 0, 0, 0, 0, 0, 0x550009, M_ROP, 0); }
API(user32_FillRect) { gdi_fill(arg(c, 0), *P(Rect, 1), arg(c, 2)); return 1; }
API(user32_FrameRect) {
    Rect r = *P(Rect, 1); u64 h = arg(c, 0), b = arg(c, 2);
    gdi_fill(h, (Rect){ r.l, r.t, r.r, r.t + 1 }, b); gdi_fill(h, (Rect){ r.l, r.b - 1, r.r, r.b }, b);
    gdi_fill(h, (Rect){ r.l, r.t, r.l + 1, r.b }, b); gdi_fill(h, (Rect){ r.r - 1, r.t, r.r, r.b }, b);
    return 1;
}
GDI(user32_DrawFocusRect) {
    DC *d = dc_get(arg(c, 0)); Rect r = *P(Rect, 1);
    if (!dc_begin(d)) return d != NULL;
    r = srect(d, r.l, r.t, r.r, r.b);
    Paint p = paint_solid(0xffffff);
    for (int x = r.l; x < r.r; x++) for (int k = 0; k < 2; k++) { int y = k ? r.b - 1 : r.t; if ((x + y) & 1) fill_at(d, (Rect){ x, y, x + 1, y + 1 }, &p, 0x5a); }
    for (int y = r.t + 1; y < r.b - 1; y++) for (int k = 0; k < 2; k++) { int x = k ? r.r - 1 : r.l; if ((x + y) & 1) fill_at(d, (Rect){ x, y, x + 1, y + 1 }, &p, 0x5a); }
    dc_done(d, r, false);
    return 1;
}
GDI(gdi32_ExtFloodFill) {
    DC *d = dc_get(arg(c, 0));
    if (!dc_begin(d)) return 0;
    int x = sx(d, I32(1)), y = sy(d, I32(2)), W = d->s->w, H = d->s->h;
    u32 key = pix_of(d, U32(3)); bool surface = U32(4) == 1;
    if (x < 0 || y < 0 || x >= W || y >= H) return 0;
    Surf *t = surf_new(W, H);
    u8 *seen = calloc((size_t)W, (size_t)H);
    Pt *st = malloc((size_t)W * (size_t)H * sizeof(Pt));
    u64 ok = 0;
    if (t && seen && st) {
        surf_copy(t, 0, 0, d->s, 0, 0, W, H);
        const u32 *px = (const u32 *)(const void *)t->top;
        Paint p;
        paint_brush(d, d->st.brush, &p);
        Rect box = { 0 };
#define HIT(X, Y) (!seen[(size_t)(Y) * (size_t)W + (size_t)(X)] && ((px[(size_t)(Y) * (size_t)W + (size_t)(X)] & 0xffffff) == key) == surface)
        size_t n = 0;
        if (HIT(x, y)) st[n++] = (Pt){ x, y };
        ok = n > 0;
        while (n) {
            Pt q = st[--n];
            if (!HIT(q.x, q.y)) continue;
            int l = q.x, r = q.x + 1;
            while (l > 0 && HIT(l - 1, q.y)) l--;
            while (r < W && HIT(r, q.y)) r++;
            memset(seen + (size_t)q.y * (size_t)W + (size_t)l, 1, (size_t)(r - l));
            Rect span = { l, q.y, r, q.y + 1 };
            fill_at(d, span, &p, 0xf0);
            box = rect_or(box, span);
            for (int k = -1; k <= 1; k += 2) if (q.y + k >= 0 && q.y + k < H)
                for (int i = l; i < r; i++) if (HIT(i, q.y + k) && (i == l || !HIT(i - 1, q.y + k)) && n < (size_t)W * (size_t)H) st[n++] = (Pt){ i, q.y + k };
        }
#undef HIT
        dc_done(d, box, false);
    }
    surf_unref(t); free(seen); free(st);
    return ok;
}

typedef struct { i32 x, y; u16 r, g, b, a; } Vertex; // TRIVERTEX
static u32 vpix(double r, double g, double b) { return (u32)(r / 257) << 16 | (u32)(g / 257) << 8 | (u32)(b / 257); }
GDI(gdi32_GdiGradientFill) {
    DC *d = dc_get(arg(c, 0)); const Vertex *v = P(Vertex, 1); const u32 *m = P(u32, 3);
    u32 nv = U32(2), n = U32(4), mode = U32(5);
    if (!d || !v || !m) return 0;
    if (!dc_begin(d)) return 1;
    if (mode < 2) for (u32 i = 0; i < n; i++) {
        if (m[i * 2] >= nv || m[i * 2 + 1] >= nv) return 0;
        const Vertex *a = v + m[i * 2], *b = v + m[i * 2 + 1];
        if (mode ? a->y > b->y : a->x > b->x) { const Vertex *t = a; a = b; b = t; }
        Rect r = srect(d, a->x, a->y, b->x, b->y);
        int len = mode ? r.b - r.t : r.r - r.l;
        for (int k = 0; k < len; k++) {
            double t = (k + .5) / len;
            Paint p = paint_solid(vpix(a->r + (b->r - a->r) * t, a->g + (b->g - a->g) * t, a->b + (b->b - a->b) * t));
            fill_at(d, mode ? (Rect){ r.l, r.t + k, r.r, r.t + k + 1 } : (Rect){ r.l + k, r.t, r.l + k + 1, r.b }, &p, 0xf0);
        }
        dc_done(d, r, false);
    } else for (u32 i = 0; i < n; i++) {
        const Vertex *k[3];
        Pt p[3];
        for (int j = 0; j < 3; j++) { if (m[i * 3 + (u32)j] >= nv) return 0; k[j] = v + m[i * 3 + (u32)j]; p[j] = (Pt){ sx(d, k[j]->x), sy(d, k[j]->y) }; }
        double area = (double)(p[1].x - p[0].x) * (p[2].y - p[0].y) - (double)(p[2].x - p[0].x) * (p[1].y - p[0].y);
        if (area == 0) continue;
        Rgn g = { 0 }; int three = 3;
        poly_spans(p, &three, 1, false, &g);
        for (int s = 0; s < g.n; s++) for (int x = g.r[s].l; x < g.r[s].r; x++) {
            double X = x + .5, Y = g.r[s].t + .5;
            double w1 = ((X - p[0].x) * (p[2].y - p[0].y) - (p[2].x - p[0].x) * (Y - p[0].y)) / area, w2 = ((p[1].x - p[0].x) * (Y - p[0].y) - (X - p[0].x) * (p[1].y - p[0].y)) / area;
            w1 = w1 < 0 ? 0 : w1 > 1 ? 1 : w1; w2 = w2 < 0 ? 0 : w2 > 1 - w1 ? 1 - w1 : w2;
            double w0 = 1 - w1 - w2;
            Paint q = paint_solid(vpix(w0 * k[0]->r + w1 * k[1]->r + w2 * k[2]->r, w0 * k[0]->g + w1 * k[1]->g + w2 * k[2]->g, w0 * k[0]->b + w1 * k[1]->b + w2 * k[2]->b));
            fill_at(d, (Rect){ x, g.r[s].t, x + 1, g.r[s].b }, &q, 0xf0);
        }
        dc_done(d, rgn_box(&g), false);
        rgn_free(&g);
    }
    return 1;
}

// ==== chữ ====
// Phông 8x16 tự vẽ: mỗi ký tự là 13 hàng, hàng đầu đặt ở hàng 3 của ô, chân chữ ở hàng 12, đuôi chữ xuống tới hàng 15.
static const u8 glyphs[95][13] = {
    { 0 },
    { 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0, 0x10, 0x10 },                    // !
    { 0x24, 0x24, 0x24 },                                                           // "
    { 0x24, 0x24, 0x24, 0x7e, 0x24, 0x24, 0x7e, 0x24, 0x24, 0x24 },                 // #
    { 0x10, 0x3c, 0x52, 0x50, 0x50, 0x3c, 0x12, 0x12, 0x52, 0x3c, 0x10 },           // $
    { 0x62, 0x64, 0x04, 0x08, 0x08, 0x10, 0x10, 0x20, 0x26, 0x46 },                 // %
    { 0x30, 0x48, 0x48, 0x48, 0x30, 0x52, 0x4a, 0x44, 0x4a, 0x32 },                 // &
    { 0x10, 0x10, 0x10 },                                                           // '
    { 0x08, 0x10, 0x10, 0x20, 0x20, 0x20, 0x20, 0x10, 0x10, 0x08 },                 // (
    { 0x20, 0x10, 0x10, 0x08, 0x08, 0x08, 0x08, 0x10, 0x10, 0x20 },                 // )
    { 0, 0, 0x10, 0x54, 0x38, 0x38, 0x54, 0x10 },                                   // *
    { 0, 0, 0x10, 0x10, 0x10, 0x7c, 0x10, 0x10, 0x10 },                             // +
    { 0, 0, 0, 0, 0, 0, 0, 0, 0x18, 0x18, 0x08, 0x10 },                             // ,
    { 0, 0, 0, 0, 0, 0x7c },                                                        // -
    { 0, 0, 0, 0, 0, 0, 0, 0, 0x18, 0x18 },                                         // .
    { 0x02, 0x04, 0x04, 0x08, 0x08, 0x10, 0x10, 0x20, 0x20, 0x40 },                 // /
    { 0x3c, 0x42, 0x42, 0x46, 0x4a, 0x52, 0x62, 0x42, 0x42, 0x3c },                 // 0
    { 0x10, 0x30, 0x50, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x7c },                 // 1
    { 0x3c, 0x42, 0x42, 0x02, 0x04, 0x08, 0x10, 0x20, 0x40, 0x7e },                 // 2
    { 0x3c, 0x42, 0x02, 0x02, 0x1c, 0x02, 0x02, 0x02, 0x42, 0x3c },                 // 3
    { 0x04, 0x0c, 0x14, 0x24, 0x24, 0x44, 0x7e, 0x04, 0x04, 0x04 },                 // 4
    { 0x7e, 0x40, 0x40, 0x40, 0x7c, 0x02, 0x02, 0x02, 0x42, 0x3c },                 // 5
    { 0x1c, 0x20, 0x40, 0x40, 0x7c, 0x42, 0x42, 0x42, 0x42, 0x3c },                 // 6
    { 0x7e, 0x02, 0x02, 0x04, 0x04, 0x08, 0x08, 0x10, 0x10, 0x10 },                 // 7
    { 0x3c, 0x42, 0x42, 0x42, 0x3c, 0x42, 0x42, 0x42, 0x42, 0x3c },                 // 8
    { 0x3c, 0x42, 0x42, 0x42, 0x42, 0x3e, 0x02, 0x02, 0x04, 0x38 },                 // 9
    { 0, 0, 0, 0x18, 0x18, 0, 0, 0, 0x18, 0x18 },                                   // :
    { 0, 0, 0, 0x18, 0x18, 0, 0, 0, 0x18, 0x18, 0x08, 0x10 },                       // ;
    { 0, 0x04, 0x08, 0x10, 0x20, 0x40, 0x20, 0x10, 0x08, 0x04 },                    // <
    { 0, 0, 0, 0x7e, 0, 0, 0x7e },                                                  // =
    { 0, 0x40, 0x20, 0x10, 0x08, 0x04, 0x08, 0x10, 0x20, 0x40 },                    // >
    { 0x3c, 0x42, 0x42, 0x02, 0x04, 0x08, 0x10, 0, 0x10, 0x10 },                    // ?
    { 0x3c, 0x42, 0x42, 0x4e, 0x52, 0x52, 0x52, 0x4e, 0x40, 0x3e },                 // @
    { 0x18, 0x24, 0x24, 0x42, 0x42, 0x42, 0x7e, 0x42, 0x42, 0x42 },                 // A
    { 0x7c, 0x42, 0x42, 0x42, 0x7c, 0x42, 0x42, 0x42, 0x42, 0x7c },                 // B
    { 0x3c, 0x42, 0x40, 0x40, 0x40, 0x40, 0x40, 0x40, 0x42, 0x3c },                 // C
    { 0x78, 0x44, 0x42, 0x42, 0x42, 0x42, 0x42, 0x42, 0x44, 0x78 },                 // D
    { 0x7e, 0x40, 0x40, 0x40, 0x7c, 0x40, 0x40, 0x40, 0x40, 0x7e },                 // E
    { 0x7e, 0x40, 0x40, 0x40, 0x7c, 0x40, 0x40, 0x40, 0x40, 0x40 },                 // F
    { 0x3c, 0x42, 0x40, 0x40, 0x40, 0x4e, 0x42, 0x42, 0x46, 0x3a },                 // G
    { 0x42, 0x42, 0x42, 0x42, 0x7e, 0x42, 0x42, 0x42, 0x42, 0x42 },                 // H
    { 0x38, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x38 },                 // I
    { 0x0e, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04, 0x44, 0x44, 0x38 },                 // J
    { 0x42, 0x44, 0x48, 0x50, 0x60, 0x60, 0x50, 0x48, 0x44, 0x42 },                 // K
    { 0x40, 0x40, 0x40, 0x40, 0x40, 0x40, 0x40, 0x40, 0x40, 0x7e },                 // L
    { 0x82, 0xc6, 0xc6, 0xaa, 0xaa, 0x92, 0x92, 0x82, 0x82, 0x82 },                 // M
    { 0x42, 0x62, 0x62, 0x52, 0x52, 0x4a, 0x4a, 0x46, 0x46, 0x42 },                 // N
    { 0x3c, 0x42, 0x42, 0x42, 0x42, 0x42, 0x42, 0x42, 0x42, 0x3c },                 // O
    { 0x7c, 0x42, 0x42, 0x42, 0x42, 0x7c, 0x40, 0x40, 0x40, 0x40 },                 // P
    { 0x3c, 0x42, 0x42, 0x42, 0x42, 0x42, 0x42, 0x52, 0x4a, 0x3c, 0x06 },           // Q
    { 0x7c, 0x42, 0x42, 0x42, 0x7c, 0x50, 0x48, 0x44, 0x44, 0x42 },                 // R
    { 0x3c, 0x42, 0x40, 0x40, 0x30, 0x0c, 0x02, 0x02, 0x42, 0x3c },                 // S
    { 0x7c, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10 },                 // T
    { 0x42, 0x42, 0x42, 0x42, 0x42, 0x42, 0x42, 0x42, 0x42, 0x3c },                 // U
    { 0x42, 0x42, 0x42, 0x42, 0x42, 0x24, 0x24, 0x24, 0x18, 0x18 },                 // V
    { 0x82, 0x82, 0x82, 0x82, 0x92, 0x92, 0xaa, 0xaa, 0x44, 0x44 },                 // W
    { 0x42, 0x42, 0x24, 0x24, 0x18, 0x18, 0x24, 0x24, 0x42, 0x42 },                 // X
    { 0x44, 0x44, 0x44, 0x28, 0x28, 0x10, 0x10, 0x10, 0x10, 0x10 },                 // Y
    { 0x7e, 0x02, 0x04, 0x04, 0x08, 0x10, 0x20, 0x20, 0x40, 0x7e },                 // Z
    { 0x38, 0x20, 0x20, 0x20, 0x20, 0x20, 0x20, 0x20, 0x20, 0x38 },                 // [
    { 0x40, 0x20, 0x20, 0x10, 0x10, 0x08, 0x08, 0x04, 0x04, 0x02 },                 // gạch chéo ngược
    { 0x38, 0x08, 0x08, 0x08, 0x08, 0x08, 0x08, 0x08, 0x08, 0x38 },                 // ]
    { 0x10, 0x28, 0x44 },                                                           // ^
    { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x7e },                                      // _
    { 0x20, 0x10, 0x08 },                                                           // `
    { 0, 0, 0, 0x3c, 0x02, 0x02, 0x3e, 0x42, 0x46, 0x3a },                          // a
    { 0x40, 0x40, 0x40, 0x5c, 0x62, 0x42, 0x42, 0x42, 0x62, 0x5c },                 // b
    { 0, 0, 0, 0x3c, 0x42, 0x40, 0x40, 0x40, 0x42, 0x3c },                          // c
    { 0x02, 0x02, 0x02, 0x3a, 0x46, 0x42, 0x42, 0x42, 0x46, 0x3a },                 // d
    { 0, 0, 0, 0x3c, 0x42, 0x42, 0x7e, 0x40, 0x42, 0x3c },                          // e
    { 0x0c, 0x12, 0x10, 0x10, 0x7c, 0x10, 0x10, 0x10, 0x10, 0x10 },                 // f
    { 0, 0, 0, 0x3a, 0x46, 0x42, 0x42, 0x42, 0x46, 0x3a, 0x02, 0x42, 0x3c },        // g
    { 0x40, 0x40, 0x40, 0x5c, 0x62, 0x42, 0x42, 0x42, 0x42, 0x42 },                 // h
    { 0, 0x10, 0, 0x30, 0x10, 0x10, 0x10, 0x10, 0x10, 0x38 },                       // i
    { 0, 0x04, 0, 0x0c, 0x04, 0x04, 0x04, 0x04, 0x04, 0x04, 0x44, 0x38 },           // j
    { 0x40, 0x40, 0x40, 0x44, 0x48, 0x50, 0x60, 0x50, 0x48, 0x44 },                 // k
    { 0x30, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x38 },                 // l
    { 0, 0, 0, 0xec, 0x92, 0x92, 0x92, 0x92, 0x92, 0x92 },                          // m
    { 0, 0, 0, 0x5c, 0x62, 0x42, 0x42, 0x42, 0x42, 0x42 },                          // n
    { 0, 0, 0, 0x3c, 0x42, 0x42, 0x42, 0x42, 0x42, 0x3c },                          // o
    { 0, 0, 0, 0x5c, 0x62, 0x42, 0x42, 0x42, 0x62, 0x5c, 0x40, 0x40, 0x40 },        // p
    { 0, 0, 0, 0x3a, 0x46, 0x42, 0x42, 0x42, 0x46, 0x3a, 0x02, 0x02, 0x02 },        // q
    { 0, 0, 0, 0x5c, 0x62, 0x40, 0x40, 0x40, 0x40, 0x40 },                          // r
    { 0, 0, 0, 0x3e, 0x40, 0x40, 0x3c, 0x02, 0x02, 0x7c },                          // s
    { 0, 0x10, 0x10, 0x7c, 0x10, 0x10, 0x10, 0x10, 0x12, 0x0c },                    // t
    { 0, 0, 0, 0x42, 0x42, 0x42, 0x42, 0x42, 0x46, 0x3a },                          // u
    { 0, 0, 0, 0x42, 0x42, 0x42, 0x24, 0x24, 0x18, 0x18 },                          // v
    { 0, 0, 0, 0x82, 0x82, 0x92, 0x92, 0xaa, 0x44, 0x44 },                          // w
    { 0, 0, 0, 0x42, 0x42, 0x24, 0x18, 0x24, 0x42, 0x42 },                          // x
    { 0, 0, 0, 0x42, 0x42, 0x42, 0x42, 0x42, 0x46, 0x3a, 0x02, 0x42, 0x3c },        // y
    { 0, 0, 0, 0x7e, 0x04, 0x08, 0x10, 0x20, 0x40, 0x7e },                          // z
    { 0x0c, 0x10, 0x10, 0x10, 0x20, 0x10, 0x10, 0x10, 0x10, 0x0c },                 // {
    { 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10, 0x10 },           // |
    { 0x30, 0x08, 0x08, 0x08, 0x04, 0x08, 0x08, 0x08, 0x08, 0x30 },                 // }
    { 0, 0, 0, 0, 0x32, 0x4c },                                                     // ~
};
static const u8 glyph_box[13] = { 0x7e, 0x42, 0x42, 0x42, 0x42, 0x42, 0x42, 0x42, 0x42, 0x7e };

// Chữ có dấu vẽ bằng chữ cái gốc không dấu: chưa đẹp nhưng đọc được, hơn là một dãy ô vuông.
static const u8 *glyph_of(u32 ch) {
    if (ch >= 0xc0 && ch <= 0xff) ch = (u8)"AAAAAAACEEEEIIIIDNOOOOOxOUUUUYPsaaaaaaaceeeeiiiidnooooo/ouuuuypy"[ch - 0xc0];
    else if (ch >= 0x1ea0 && ch <= 0x1ef9) {
        u32 k = ch - 0x1ea0;
        ch = (u8)(k < 0x18 ? 'A' : k < 0x28 ? 'E' : k < 0x2c ? 'I' : k < 0x44 ? 'O' : k < 0x52 ? 'U' : 'Y') + (k & 1) * 32;
    } else switch (ch) {
        case 0x102: ch = 'A'; break; case 0x103: ch = 'a'; break; case 0x110: ch = 'D'; break; case 0x111: ch = 'd'; break;
        case 0x128: ch = 'I'; break; case 0x129: ch = 'i'; break; case 0x168: ch = 'U'; break; case 0x169: ch = 'u'; break;
        case 0x1a0: ch = 'O'; break; case 0x1a1: ch = 'o'; break; case 0x1af: ch = 'U'; break; case 0x1b0: ch = 'u'; break;
        case 0xa0: ch = ' '; break; case 0x2013: case 0x2014: ch = '-'; break; case 0x2018: case 0x2019: ch = '\''; break; case 0x201c: case 0x201d: ch = '"'; break;
        default: break;
    }
    if (ch < 32) return glyphs[0];
    return ch < 127 ? glyphs[ch - 32] : glyph_box;
}

typedef struct { int k, w, h; bool bold, italic, under, strike; } Face;
static Face face_of(const DC *d) {
    Obj *o = obj_typed(d->st.font, T_FONT);
    Face f = { 1, 8, 16, false, false, false, false };
    if (!o) return f;
    int h = o->font.height;
    h = h < 0 ? -h * 16 / 13 : h ? h : 16; // chiều cao âm là cỡ chữ không kể phần đệm
    if (d->st.map != 1 && d->st.we.y) h = abs((int)((i64)h * d->st.ve.y / d->st.we.y));
    f.k = MAX(1, MIN(64, (h + 7) / 16));
    f.w = 8 * f.k; f.h = 16 * f.k;
    f.bold = o->font.weight >= 600; f.italic = o->font.italic; f.under = o->font.underline; f.strike = o->font.strike;
    return f;
}
static u32 glyph_bits(const u8 *g, const Face *f, int row) { // 13 hàng, bit 11 là cột trái
    u32 v = (u32)g[row] << 4;
    if (f->bold) v |= v >> 1;
    if (f->italic) v = v << 2 >> ((row + 1) / 4);
    return v;
}
static void draw_glyph(DC *d, int x, int y, u32 ch, const Face *f, const Paint *p) {
    const u8 *g = glyph_of(ch);
    for (int r = 0; r < 13; r++) {
        u32 v = glyph_bits(g, f, r);
        for (int i = 0; i < 14 && v & ((1u << (14 - i)) - 1);) {
            if (!(v >> (13 - i) & 1)) { i++; continue; }
            int e = i;
            while (e < 14 && v >> (13 - e) & 1) e++;
            fill_at(d, (Rect){ x + (i - 2) * f->k, y + (3 + r) * f->k, x + (e - 2) * f->k, y + (4 + r) * f->k }, p, 0xf0);
            i = e;
        }
    }
}
// Vẽ một dòng tại góc trên trái, toạ độ mặt ảnh. Trả về bề rộng.
static int draw_run(DC *d, int x, int y, const u16 *s, int n, const i32 *dx, const Face *f, bool back) {
    int w = 0;
    for (int i = 0; i < n; i++) w += dx ? dx[i] : f->w + d->st.extra;
    if (back) { Paint b = paint_solid(pix_of(d, d->st.bk)); fill_at(d, (Rect){ x, y, x + w, y + f->h }, &b, 0xf0); }
    Paint p = paint_solid(pix_of(d, d->st.text));
    int at = x;
    for (int i = 0; i < n; i++) { draw_glyph(d, at, y, s[i], f, &p); at += dx ? dx[i] : f->w + d->st.extra; }
    if (f->under) fill_at(d, (Rect){ x, y + 14 * f->k, x + w, y + 15 * f->k }, &p, 0xf0);
    if (f->strike) fill_at(d, (Rect){ x, y + 8 * f->k, x + w, y + 9 * f->k }, &p, 0xf0);
    return w;
}
static u64 text_out(DC *d, int x, int y, u32 opt, const Rect *rc, const u16 *s, int n, const i32 *dx) {
    if (!d) return 0;
    Face f = face_of(d);
    int w = 0;
    if (opt & 0x2000 && dx) dx = NULL; // ETO_PDY: cặp x, y, hiếm gặp
    for (int i = 0; i < n; i++) w += dx ? dx[i] : f.w + d->st.extra;
    if (d->st.align & 1) x = d->st.cur.x, y = d->st.cur.y;
    if (dc_begin(d)) {
        int X = sx(d, x), Y = sy(d, y), h = d->st.align & 6, v = d->st.align & 24;
        if (h == 6) X -= w / 2; else if (h == 2) X -= w;
        if (v == 24) Y -= 13 * f.k; else if (v == 8) Y -= f.h;
        Rgn old = { 0 };
        Rect box = { X, Y, X + w, Y + f.h };
        if (rc && opt & 6) {
            Rect r = srect(d, rc->l, rc->t, rc->r, rc->b);
            if (opt & 2) { Paint b = paint_solid(pix_of(d, d->st.bk)); fill_at(d, r, &b, 0xf0); box = rect_or(box, r); }
            if (opt & 4) { rgn_copy(&old, &d->eff); rgn_and_rect(&d->eff, r); }
        }
        if (n > 0) draw_run(d, X, Y, s, n, dx, &f, d->st.bkmode == 2 && !(opt & 2 && rc));
        if (rc && opt & 4) { rgn_free(&d->eff); d->eff = old; }
        dc_done(d, box, false);
    }
    if (d->st.align & 1) d->st.cur.x += d->st.align & 2 ? -w : w;
    return 1;
}
typedef struct { u16 fix[256], *p; int n; } Wide; // chữ A đổi sang UTF-16
static Wide *widen(Wide *w, const char *s, int n) {
    w->p = w->fix; w->n = 0;
    if (!s) return w;
    if (n < 0) n = (int)strlen(s);
    if (n >= 256 && !(w->p = malloc((size_t)(n + 1) * 2))) { w->p = w->fix; n = 255; }
    w->n = (int)a2w(s, n, w->p, n >= 256 ? (size_t)n + 1 : 256);
    return w;
}
static void widen_free(Wide *w) { if (w->p != w->fix) free(w->p); }

GDI(gdi32_TextOutW) { return text_out(dc_get(arg(c, 0)), I32(1), I32(2), 0, NULL, P(u16, 3), I32(4), NULL); }
GDI(gdi32_TextOutA) { Wide w; widen(&w, P(char, 3), I32(4)); u64 r = text_out(dc_get(arg(c, 0)), I32(1), I32(2), 0, NULL, w.p, w.n, NULL); widen_free(&w); return r; }
GDI(gdi32_ExtTextOutW) { return text_out(dc_get(arg(c, 0)), I32(1), I32(2), U32(3), P(Rect, 4), P(u16, 5), I32(6), P(i32, 7)); }
GDI(gdi32_ExtTextOutA) {
    Wide w;
    widen(&w, P(char, 5), I32(6));
    u64 r = text_out(dc_get(arg(c, 0)), I32(1), I32(2), U32(3), P(Rect, 4), w.p, w.n, w.n == I32(6) ? P(i32, 7) : NULL);
    widen_free(&w);
    return r;
}
static u64 poly_text(Cpu *c, bool wide) { // POLYTEXT: x, y, n, lpstr, uiFlags, rcl, pdx
    const u8 *p = P(u8, 1);
    for (int i = 0; i < I32(2); i++, p += 56) {
        const i32 *v = (const i32 *)(const void *)p; Wide w;
        void *s = *(void *const *)(const void *)(p + 16); const i32 *dx = *(i32 *const *)(const void *)(p + 48);
        if (wide) { text_out(dc_get(arg(c, 0)), v[0], v[1], (u32)v[6], (const Rect *)(v + 7), s, v[2], dx); continue; }
        widen(&w, s, v[2]);
        text_out(dc_get(arg(c, 0)), v[0], v[1], (u32)v[6], (const Rect *)(v + 7), w.p, w.n, dx);
        widen_free(&w);
    }
    return 1;
}
GDI(gdi32_PolyTextOutA) { return poly_text(c, false); }
GDI(gdi32_PolyTextOutW) { return poly_text(c, true); }

void gdi_text(u64 h, int x, int y, const u16 *s, int n, u32 color) {
    gui_lock();
    DC *d = dc_get(h);
    if (d) {
        State keep = d->st;
        d->st.text = color; d->st.bkmode = 1; d->st.align = 0;
        text_out(d, x, y, 0, NULL, s, n < 0 ? (int)wlen(s) : n, NULL);
        d->st.text = keep.text; d->st.bkmode = keep.bkmode; d->st.align = keep.align;
    }
    gui_unlock();
}
Pt gdi_text_size(u64 h, const u16 *s, int n) {
    gui_lock();
    DC *d = dc_get(h);
    Face f = d ? face_of(d) : (Face){ 1, 8, 16, false, false, false, false };
    if (n < 0) n = (int)wlen(s);
    Pt p = { n * (f.w + (d ? d->st.extra : 0)), f.h };
    gui_unlock();
    return p;
}

int gdi_draw_text(u64 h, const u16 *s, int n, Rect *rc, u32 fl) {
    enum { CENTER = 1, RIGHT = 2, VCENTER = 4, BOTTOM = 8, BREAK = 16, SINGLE = 32, TABS = 64, NOCLIP = 0x100, CALC = 0x400, NOPREFIX = 0x800, ELLIPSIS = 0x8000 | 0x4000 };
    gui_lock();
    DC *d = dc_get(h);
    if (!d || !s) { gui_unlock(); return 0; }
    if (n < 0) n = (int)wlen(s);
    Face f = face_of(d);
    u16 *t = malloc((size_t)(n * (fl & TABS ? 8 : 1) + 4) * 2);
    int len = 0, mark = -1;
    if (!t) { gui_unlock(); return 0; }
    for (int i = 0; i < n; i++) {
        if (s[i] == '&' && !(fl & NOPREFIX)) { if (i + 1 < n && s[i + 1] == '&') i++; else { mark = len; continue; } }
        if (s[i] == '\t' && fl & TABS) { do t[len++] = ' '; while (len & 7); continue; }
        t[len++] = s[i];
    }
    int cw = f.w + d->st.extra, width = rc->r - rc->l, lines = 0, widest = 0;
    int per = cw > 0 && fl & BREAK && !(fl & SINGLE) ? MAX(1, width / cw) : 1 << 30;
    if (fl & CALC && width <= 0) per = 1 << 30;
    { // DT_VCENTER và DT_BOTTOM chỉ có nghĩa với một dòng
        int y = rc->t;
        if (fl & SINGLE) y = fl & VCENTER ? rc->t + (rc->b - rc->t - f.h) / 2 : fl & BOTTOM ? rc->b - f.h : y;
        Rgn old = { 0 };
        bool draw = !(fl & CALC) && dc_begin(d), clip = draw && !(fl & NOCLIP);
        if (clip) { rgn_copy(&old, &d->eff); rgn_and_rect(&d->eff, srect(d, rc->l, rc->t, rc->r, rc->b)); }
        for (int i = 0; i <= len;) {
            int e = i, brk = -1;
            while (e < len && (fl & SINGLE || (t[e] != '\n' && t[e] != '\r')) && e - i < per) { if (t[e] == ' ') brk = e; e++; }
            int next = e;
            if (e < len && e - i >= per && t[e] != '\n' && t[e] != '\r') { if (t[e] == ' ') next = e + 1; else if (brk > i) e = brk, next = brk + 1; }
            else if (e < len) { next = e + 1; if (t[e] == '\r' && next < len && t[next] == '\n') next++; }
            else next = len + 1;
            int k = e - i, w = k * cw;
            u16 dots[260];
            const u16 *line = t + i;
            if (fl & ELLIPSIS && w > width && width > 3 * cw) {
                k = MIN(width / cw, 256);
                memcpy(dots, t + i, (size_t)k * 2);
                dots[k - 1] = dots[k - 2] = dots[k - 3] = '.';
                line = dots; w = k * cw;
            }
            widest = MAX(widest, w);
            if (draw) {
                int x = fl & CENTER ? rc->l + (width - w) / 2 : fl & RIGHT ? rc->r - w : rc->l, X = sx(d, x), Y = sy(d, y);
                draw_run(d, X, Y, line, k, NULL, &f, d->st.bkmode == 2);
                if (mark >= i && mark < e) { Paint p = paint_solid(pix_of(d, d->st.text)); fill_at(d, (Rect){ X + (mark - i) * cw, Y + 14 * f.k, X + (mark - i + 1) * cw, Y + 15 * f.k }, &p, 0xf0); }
            }
            y += f.h; lines++;
            i = next;
            if (next == len && len && (t[len - 1] == '\n' || t[len - 1] == '\r')) break;
        }
        if (clip) { rgn_free(&d->eff); d->eff = old; }
        if (draw) dc_done(d, srect(d, rc->l, rc->t, rc->r, MAX(rc->b, y)), false);
    }
    if (fl & CALC) { rc->r = rc->l + widest; rc->b = rc->t + lines * f.h; }
    free(t);
    gui_unlock();
    return lines * f.h;
}
API(user32_DrawTextW) { return P(Rect, 3) ? (u32)gdi_draw_text(arg(c, 0), P(u16, 1), I32(2), P(Rect, 3), U32(4)) : 0; }
API(user32_DrawTextA) { Wide w; if (!P(Rect, 3)) return 0; widen(&w, P(char, 1), I32(2)); int r = gdi_draw_text(arg(c, 0), w.p, w.n, P(Rect, 3), U32(4)); widen_free(&w); return (u32)r; }
API(user32_DrawTextExW) { return P(Rect, 3) ? (u32)gdi_draw_text(arg(c, 0), P(u16, 1), I32(2), P(Rect, 3), U32(4)) : 0; }
API(user32_DrawTextExA) { return user32_DrawTextA(c); }
static u64 tabbed(u64 h, int x, int y, const u16 *s, int n, bool draw) {
    Pt z = gdi_text_size(h, s, 1);
    int at = 0, start = 0, cols = 0;
    for (int i = 0; i <= n; i++) if (i == n || s[i] == '\t') {
        if (draw && i > start) { gui_lock(); text_out(dc_get(h), x + at * z.x, y, 0, NULL, s + start, i - start, NULL); gui_unlock(); }
        at += i - start; cols = at; at = (at / 8 + 1) * 8; start = i + 1;
    }
    return (u64)z.y << 16 | (u64)((cols * z.x) & 0xffff);
}
API(user32_TabbedTextOutW) { return tabbed(arg(c, 0), I32(1), I32(2), P(u16, 3), I32(4), true); }
API(user32_TabbedTextOutA) { Wide w; widen(&w, P(char, 3), I32(4)); u64 r = tabbed(arg(c, 0), I32(1), I32(2), w.p, w.n, true); widen_free(&w); return r; }
API(user32_GetTabbedTextExtentW) { return tabbed(arg(c, 0), 0, 0, P(u16, 1), I32(2), false); }
API(user32_GetTabbedTextExtentA) { Wide w; widen(&w, P(char, 1), I32(2)); u64 r = tabbed(arg(c, 0), 0, 0, w.p, w.n, false); widen_free(&w); return r; }

static u64 extent(Cpu *c, bool wide, int out) {
    Pt *o = P(Pt, out);
    if (!dc_get(arg(c, 0)) || !o) return 0;
    if (wide) { *o = gdi_text_size(arg(c, 0), P(u16, 1), I32(2)); return 1; }
    Wide w;
    widen(&w, P(char, 1), I32(2));
    *o = gdi_text_size(arg(c, 0), w.p, w.n);
    widen_free(&w);
    return 1;
}
GDI(gdi32_GetTextExtentPoint32A) { return extent(c, false, 3); }
GDI(gdi32_GetTextExtentPoint32W) { return extent(c, true, 3); }
static u64 extent_ex(Cpu *c, bool wide) { // (dc, chữ, n, rộng tối đa, *vừa, *dx, *cỡ)
    if (!extent(c, wide, 6)) return 0;
    int n = I32(2), max = I32(3); i32 *fit = P(i32, 4), *dx = P(i32, 5);
    int cw = n ? P(Pt, 6)->x / n : 8, k = 0;
    for (int i = 0; i < n; i++) { if (fit && (i + 1) * cw > max) break; if (dx) dx[i] = (i + 1) * cw; k++; }
    if (fit) *fit = k;
    return 1;
}
GDI(gdi32_GetTextExtentExPointA) { return extent_ex(c, false); }
GDI(gdi32_GetTextExtentExPointW) { return extent_ex(c, true); }

static u64 metrics(Cpu *c, bool wide) {
    DC *d = dc_get(arg(c, 0)); u8 *o = P(u8, 1);
    if (!d || !o) return 0;
    Face f = face_of(d);
    i32 v[11] = { f.h, 13 * f.k, 3 * f.k, 3 * f.k, 0, f.w, f.w, f.bold ? 700 : 400, 0, 96, 96 };
    memcpy(o, v, 44);
    o += 44;
    if (wide) { u16 k[4] = { 32, 0xfffd, 31, 32 }; memcpy(o, k, 8); o += 8; } else { u8 k[4] = { 32, 255, 31, 32 }; memcpy(o, k, 4); o += 4; }
    o[0] = f.italic; o[1] = f.under; o[2] = f.strike; o[3] = 0x30; o[4] = 0; // không bật TMPF_FIXED_PITCH nghĩa là phông đều cỡ
    return 1;
}
GDI(gdi32_GetTextMetricsA) { return metrics(c, false); }
GDI(gdi32_GetTextMetricsW) { return metrics(c, true); }
static u64 char_widths(Cpu *c, int kind) { // 0: i32, 1: float, 2: ABC
    DC *d = dc_get(arg(c, 0)); u32 a = U32(1), b = U32(2);
    if (!d || b < a || b - a > 65535 || !arg(c, 3)) return 0;
    Face f = face_of(d);
    for (u32 i = 0; i <= b - a; i++) {
        if (kind == 0) P(i32, 3)[i] = f.w;
        else if (kind == 1) P(float, 3)[i] = (float)f.w;
        else P(i32, 3)[i * 3] = 0, P(i32, 3)[i * 3 + 1] = f.w, P(i32, 3)[i * 3 + 2] = 0;
    }
    return 1;
}
GDI(gdi32_GetCharWidth32W) { return char_widths(c, 0); }
GDI(gdi32_GetCharWidthFloatW) { return char_widths(c, 1); }
GDI(gdi32_GetCharABCWidthsW) { return char_widths(c, 2); }
static u64 text_face(Cpu *c, bool wide) {
    DC *d = dc_get(arg(c, 0)); int cap = I32(1);
    Obj *o = d ? obj_typed(d->st.font, T_FONT) : NULL;
    if (!o) return 0;
    char a[128];
    int n = wide ? (int)wlen(o->font.face) : (int)w2a(o->font.face, -1, a, sizeof(a));
    if (!arg(c, 2)) return (u64)n + 1;
    if (cap <= 0) return 0;
    n = MIN(n, cap - 1);
    if (wide) memcpy(P(u16, 2), o->font.face, (size_t)n * 2), P(u16, 2)[n] = 0; else memcpy(P(char, 2), a, (size_t)n), P(char, 2)[n] = 0;
    return (u64)n + 1;
}
GDI(gdi32_GetTextFaceA) { return text_face(c, false); }
GDI(gdi32_GetTextFaceW) { return text_face(c, true); }
GDI(gdi32_GetGlyphIndicesW) { const u16 *s = P(u16, 1); u16 *o = P(u16, 3); int n = I32(2); for (int i = 0; i < n; i++) o[i] = glyph_of(s[i]) == glyph_box && U32(4) & 1 ? 0xffff : s[i]; return (u64)n; }
GDI(gdi32_GetGlyphIndicesA) { const u8 *s = P(u8, 1); u16 *o = P(u16, 3); int n = I32(2); for (int i = 0; i < n; i++) o[i] = s[i]; return (u64)n; }
GDI(gdi32_GetGlyphOutlineW) { // (dc, ký tự, dạng, *GLYPHMETRICS, cỡ, bộ đệm, ma trận)
    DC *d = dc_get(arg(c, 0)); u32 fmt = U32(2) & ~0x180u, cap = U32(4); u8 *o = P(u8, 5); i32 *m = P(i32, 3);
    if (!d) return 0xffffffffu;
    Face f = face_of(d);
    const u8 *g = glyph_of(U32(1));
    int l = 14, r = 0, t = 13, b = 0;
    for (int y = 0; y < 13; y++) { u32 v = glyph_bits(g, &f, y); if (!v) continue; t = MIN(t, y); b = MAX(b, y + 1); for (int x = 0; x < 14; x++) if (v >> (13 - x) & 1) l = MIN(l, x), r = MAX(r, x + 1); }
    bool empty = r <= l;
    int w = empty ? 1 : (r - l) * f.k, h = empty ? 1 : (b - t) * f.k;
    if (m) { m[0] = w; m[1] = h; m[2] = empty ? 0 : (l - 2) * f.k; m[3] = empty ? 0 : (10 - t) * f.k; ((i16 *)(void *)m)[8] = (i16)f.w; ((i16 *)(void *)m)[9] = 0; }
    if (fmt == 0) return 0;
    if (fmt != 1 && fmt != 4 && fmt != 5 && fmt != 6) return 0xffffffffu;
    if (empty) return 0;
    int row = fmt == 1 ? (w + 31) / 32 * 4 : (w + 3) & ~3;
    u32 need = (u32)(row * h);
    if (!o || !cap) return need;
    if (cap < need) return 0xffffffffu;
    memset(o, 0, need);
    u8 full = fmt == 4 ? 4 : fmt == 5 ? 16 : 64;
    for (int y = 0; y < h; y++) {
        u32 v = glyph_bits(g, &f, t + y / f.k);
        for (int x = 0; x < w; x++) if (v >> (13 - l - x / f.k) & 1) { if (fmt == 1) o[y * row + x / 8] |= (u8)(0x80 >> (x & 7)); else o[y * row + x] = full; }
    }
    return need;
}
API(gdi32_GetGlyphOutlineA) { return gdi32_GetGlyphOutlineW(c); }
API(gdi32_EnumFontFamiliesExW) { // một phông duy nhất
    u64 proc = arg(c, 2), lp = arg(c, 3);
    struct { LogFont f; u16 full[64], style[32], script[32]; } e = { .f = { .height = 16, .width = 8, .weight = 400, .pitch = 0x31, .face = { 'V', 'i', 'g', 'i', 'l' } } };
    u32 tm[32] = { 16, 13, 3, 3, 0, 8, 8, 400, 0, 96, 96 };
    return proc ? (u32)gcall(proc, 4, (u64)&e, (u64)tm, (u64)4, lp) : 0;
}
API(gdi32_EnumFontFamiliesExA) {
    u64 proc = arg(c, 2), lp = arg(c, 3);
    LogFont f = { .height = 16, .width = 8, .weight = 400, .pitch = 0x31, .face = { 'V', 'i', 'g', 'i', 'l' } };
    u8 e[60 + 64 + 32 + 32] = { 0 };
    u32 tm[32] = { 16, 13, 3, 3, 0, 8, 8, 400, 0, 96, 96 };
    lf_to_a(e, &f);
    return proc ? (u32)gcall(proc, 4, (u64)e, (u64)tm, (u64)4, lp) : 0;
}

// ==== bảng màu logic ====
GDI(gdi32_CreatePalette) {
    const u16 *p = P(u16, 0); // LOGPALETTE
    stock_init();
    Obj *o = p ? obj_new(T_PAL) : NULL;
    if (!o) return 0;
    o->pal.n = p[1];
    o->pal.e = calloc((size_t)MAX(p[1], 1), 4);
    if (o->pal.e) for (int i = 0; i < p[1]; i++) o->pal.e[i] = ((const u32 *)(const void *)(p + 2))[i] & 0xffffff;
    return o->h;
}
API(gdi32_CreateHalftonePalette) { return gdi_stock(15); }
GDI(gdi32_SelectPalette) { DC *d = dc_get(arg(c, 0)); if (!d || !obj_typed(arg(c, 1), T_PAL)) return 0; u64 old = d->st.pal; d->st.pal = arg(c, 1); return old; }
static u64 pal_entries(Cpu *c, bool set) {
    Obj *o = obj_typed(arg(c, 0), T_PAL); u32 at = U32(1), n = U32(2); u32 *e = P(u32, 3);
    if (!o) return 0;
    if (!e) return (u64)o->pal.n;
    n = at < (u32)o->pal.n ? MIN(n, (u32)o->pal.n - at) : 0;
    for (u32 i = 0; i < n; i++) if (set) o->pal.e[at + i] = e[i] & 0xffffff; else e[i] = o->pal.e[at + i];
    return n;
}
GDI(gdi32_GetPaletteEntries) { return pal_entries(c, false); }
GDI(gdi32_SetPaletteEntries) { return pal_entries(c, true); }
GDI(gdi32_GetNearestColor) { return dc_get(arg(c, 0)) ? U32(1) & 0xffffff : 0xffffffffu; }
GDI(gdi32_GetNearestPaletteIndex) {
    Obj *o = obj_typed(arg(c, 0), T_PAL);
    u32 v = U32(1), best = 0; int score = 1 << 30;
    for (int i = 0; o && i < o->pal.n; i++) {
        u32 e = o->pal.e[i];
        int r = (int)(e & 255) - (int)(v & 255), g = (int)(e >> 8 & 255) - (int)(v >> 8 & 255), b = (int)(e >> 16 & 255) - (int)(v >> 16 & 255), k = r * r + g * g + b * b;
        if (k < score) score = k, best = (u32)i;
    }
    return best;
}
API(gdi32_GetSystemPaletteEntries) { u32 at = U32(1), n = U32(2), *e = P(u32, 3); for (u32 i = 0; e && i < n; i++) e[i] = rgb_pix(pal332((int)(at + i) & 255)); return n; }
API(gdi32_GetDeviceGammaRamp) { u16 *o = P(u16, 1); for (int i = 0; o && i < 768; i++) o[i] = (u16)((i & 255) * 257); return o != NULL; }
API(gdi32_GdiFlush) { win_flush(true); return 1; }

// ==== vài cửa cho nt_user.c, nt_gui.c ====
bool gdi_dc_surf(u64 h, Surf **s, Pt *org) { DC *d = dc_get(h); if (!d) return false; dc_begin(d); *s = d->s; *org = (Pt){ sx(d, 0), sy(d, 0) }; return d->s != NULL; }
bool gdi_rgn_copy(u64 h, Rgn *o) { Rgn *g = rgn_of(h); if (g) rgn_copy(o, g); return g != NULL; }
void gdi_rgn_store(u64 h, Rect r) { Rgn *g = rgn_of(h); if (g) rgn_set(g, r); }
u64 gdi_bitmap_of(Surf *s) { gui_lock(); stock_init(); u64 h = bitmap_obj(s, false); gui_unlock(); return h; }
void gdi_label(u64 h, const u16 *s, Rect r, u32 fl, u32 color) {
    gui_lock();
    DC *d = dc_get(h);
    if (d && s) {
        u32 old = d->st.text; int mode = d->st.bkmode;
        if (color != ~0u) d->st.text = color;
        d->st.bkmode = 1;
        gdi_draw_text(h, s, -1, &r, fl);
        d->st.text = old; d->st.bkmode = mode;
    }
    gui_unlock();
}
