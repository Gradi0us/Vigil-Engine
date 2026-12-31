// GDI viết từ đầu: mọi phép vẽ đi qua hàng điểm 32 bit, nên vòng lặp trong cùng luôn là vòng C phẳng cho NEON.
// Bitmap 1, 4, 8, 16, 24 bit được đổi sang 32 bit theo từng hàng khi đọc và đổi lại khi ghi.
#define GUI_INTERNAL
#include "screen.h"
#include <math.h>
#include <strings.h>
#define GUI_UNITY
#include "font.c"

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
static __thread unsigned gui_depth;
void gui_lock(void) {
    static pthread_once_t once = PTHREAD_ONCE_INIT;
    pthread_once(&once, lock_init);
    pthread_mutex_lock(&big_lock);
    if (opt_on(OPT_MEM_DYNAMIC)) gui_depth++;
}
void gui_unlock(void) {
    if (opt_on(OPT_MEM_DYNAMIC) && !--gui_depth && glyph_bytes) {
        fonts_trim();
        atomic_store(&ram_zones[Z_GLYPH].used, 0);
    }
    pthread_mutex_unlock(&big_lock);
}
pthread_mutex_t *gui_mutex(void) { return &big_lock; }

// Khoá cả thân hàm, nên return ở đâu cũng được.
#define GDI(name) static u64 name##_(Cpu *c); API(name) { gui_lock(); u64 r_ = name##_(c); gui_unlock(); return r_; } static u64 name##_(__attribute__((unused)) Cpu *c)

// ==== vùng ====
// Dạng chuẩn: các dải xếp theo y, trong dải xếp theo x, không đè và không chạm nhau; hai dải liền kề giống hệt nhau thì gộp. Mọi phép hợp, giao, trừ đi một lượt qua hai danh sách.
void rgn_free(Rgn *g) { free(g->r); *g = (Rgn){ 0 }; }
static void rgn_push(Rgn *g, Rect r) { // người gọi giữ đúng thứ tự
    if (rect_empty(r)) return;
    if (g->n == g->cap) {
        int cap = g->cap ? g->cap * 2 : 4;
        Rect *p = realloc(g->r, (size_t)cap * sizeof(Rect));
        if (!p) return;
        g->r = p; g->cap = cap;
    }
    g->r[g->n++] = r;
}
static void rgn_span(Rgn *g, int row, int t, int b, int l, int r) { // row: chỗ bắt đầu của dải đang viết
    if (l >= r) return;
    if (g->n > row && g->r[g->n - 1].r >= l) { g->r[g->n - 1].r = MAX(g->r[g->n - 1].r, r); return; }
    rgn_push(g, (Rect){ l, t, r, b });
}
static int rgn_seal(Rgn *g, int prev, int row) { // viết xong một dải: giống dải trước thì nhập vào. Trả về chỗ bắt đầu của dải cuối
    const int n = g->n - row;
    if (!n) return prev;
    bool same = row > prev && row - prev == n && g->r[prev].b == g->r[row].t;
    for (int i = 0; i < n && same; i++) same = g->r[prev + i].l == g->r[row + i].l && g->r[prev + i].r == g->r[row + i].r;
    if (!same) return row;
    for (int i = 0; i < n; i++) g->r[prev + i].b = g->r[row + i].b;
    g->n = row;
    return prev;
}
static int band_end(const Rgn *g, int i) { int e = i; while (e < g->n && g->r[e].t == g->r[i].t) e++; return e; }
static void rgn_combine(Rgn *o, const Rgn *a, const Rgn *b, int op) { // bit thứ (trong a) + 2 * (trong b) của op: giữ hay bỏ
    Rgn out = { 0 };
    int ia = 0, ib = 0, prev = 0, y = -(1 << 30);
    while (ia < a->n || ib < b->n) {
        const int ea = band_end(a, ia), eb = band_end(b, ib), at = ia < a->n ? a->r[ia].t : 1 << 30, bt = ib < b->n ? b->r[ib].t : 1 << 30;
        y = MAX(y, MIN(at, bt));
        const bool ua = ia < a->n && at <= y, ub = ib < b->n && bt <= y;
        int end = 1 << 30;
        end = MIN(end, ua ? a->r[ia].b : at); end = MIN(end, ub ? b->r[ib].b : bt);
        const int row = out.n;
        for (int i = ua ? ia : ea, k = ub ? ib : eb, x = -(1 << 30), in = 0; i < ea || k < eb;) { // đi qua các mép theo x
            const int xa = i < ea ? (in & 1 ? a->r[i].r : a->r[i].l) : 1 << 30, xb = k < eb ? (in & 2 ? b->r[k].r : b->r[k].l) : 1 << 30, nx = MIN(xa, xb);
            if (op >> in & 1 && in) rgn_span(&out, row, y, end, x, nx);
            if (xa == nx) { if (in & 1) i++; in ^= 1; }
            if (xb == nx) { if (in & 2) k++; in ^= 2; }
            x = nx;
        }
        prev = rgn_seal(&out, prev, row);
        y = end;
        if (ia < a->n && a->r[ia].b <= y) ia = ea;
        if (ib < b->n && b->r[ib].b <= y) ib = eb;
    }
    free(o->r);
    *o = out;
}
void rgn_set(Rgn *g, Rect r) { g->n = 0; rgn_push(g, r); }
void rgn_copy(Rgn *g, const Rgn *s) { g->n = 0; for (int i = 0; i < s->n; i++) rgn_push(g, s->r[i]); }
void rgn_and_rect(Rgn *g, Rect r) {
    int k = 0;
    for (int i = 0; i < g->n; i++) { Rect x = rect_and(g->r[i], r); if (!rect_empty(x)) g->r[k++] = x; }
    g->n = k;
}
void rgn_and(Rgn *g, const Rgn *s) { if (s->n == 1) rgn_and_rect(g, s->r[0]); else rgn_combine(g, g, s, 8); }
void rgn_sub(Rgn *g, const Rgn *s) { if (g->n && s->n) rgn_combine(g, g, s, 2); }
void rgn_or(Rgn *g, const Rgn *s) { if (!g->n) rgn_copy(g, s); else if (s->n) rgn_combine(g, g, s, 14); }
static void rgn_xor(Rgn *g, const Rgn *s) { rgn_combine(g, g, s, 6); }
void rgn_sub_rect(Rgn *g, Rect s) { Rgn one = { 1, 1, &s }; if (!rect_empty(rect_and(rgn_box(g), s))) rgn_combine(g, g, &one, 2); }
void rgn_offset(Rgn *g, int dx, int dy) { for (int i = 0; i < g->n; i++) g->r[i] = rect_move(g->r[i], dx, dy); }
Rect rgn_box(const Rgn *g) {
    if (!g->n) return (Rect){ 0 };
    Rect b = { g->r[0].l, g->r[0].t, g->r[0].r, g->r[g->n - 1].b };
    for (int i = 1; i < g->n; i++) b.l = MIN(b.l, g->r[i].l), b.r = MAX(b.r, g->r[i].r);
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
typedef struct DC DC;
typedef struct Obj {
    u32 h; u8 type; bool stock, dead; int used;
    union {
        struct { u32 color; int style, width; u8 cap, join; bool geo; int runs[16], run_n; } pen; // cap: 0 tròn, 1 vuông, 2 bằng; join: 0 tròn, 1 cắt, 2 nhọn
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
    double m[6];                // phép biến đổi thế giới: x' = x*m0 + y*m2 + m4, y' = x*m1 + y*m3 + m5
    bool world, turned;         // world: khác phép giữ nguyên. turned: có xoay hoặc xiên
    int spread, spaces; float miter; bool cw; // SetTextJustification, SetMiterLimit, SetArcDirection
} State;
typedef struct { double x, y; } Dp;
typedef struct { Dp *p; u8 *t; int n, cap; } Path; // toạ độ thiết bị của DC. t: 6 dời, 2 thẳng, 4 cong, cộng 1 là khép hình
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
    Path path; bool path_open, path_ready;
    Font *font; u32 font_obj, font_gen; // phông đã chọn cỡ, tính lại khi font_gen cũ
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
static u64 stock_font(const char *face, int pitch, int height, int weight) {
    Obj *o = obj_new(T_FONT);
    o->stock = true; o->font.height = height; o->font.weight = weight; o->font.pitch = (u8)pitch;
    for (int i = 0; face[i]; i++) o->font.face[i] = (u8)face[i];
    return o->h;
}
static void stock_init(void) {
    if (stock[0]) return;
    static const u32 b[5] = { 0xffffff, 0xc0c0c0, 0x808080, 0x404040, 0 };
    for (int i = 0; i < 5; i++) stock[i] = stock_brush(b[i], 0);
    stock[5] = stock_brush(0, 1);
    stock[6] = stock_pen(0xffffff, 0); stock[7] = stock_pen(0, 0); stock[8] = stock_pen(0, 5);
    static const struct { const char *face; u8 pitch; i8 height; short weight; } fonts8[8] = { { "Terminal", 0x31, 16, 400 }, { "Courier New", 0x31, 13, 400 }, { "MS Sans Serif", 0x22, 13, 400 }, { "System", 0x22, 16, 700 }, { "System", 0x22, 16, 700 }, { 0 }, { "Fixedsys", 0x31, 16, 400 }, { "MS Shell Dlg", 0x22, -11, 400 } };
    for (int i = 0; i < 8; i++) if (i != 5) stock[10 + i] = stock_font(fonts8[i].face, fonts8[i].pitch, fonts8[i].height, fonts8[i].weight);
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
                     .bkmode = 2, .rop2 = 13, .stretch = 1, .fill = 1, .map = 1, .gmode = 1, .we = { 1, 1 }, .ve = { 1, 1 }, .m = { 1, 0, 0, 1, 0, 0 }, .miter = 10 };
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
        free(d->path.p); free(d->path.t);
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
bool gdi_dc_painting(u64 h) { const DC *d = dc_get(h); return d && d->has_paint; } // giữ khoá
// Internal screen DCs use hwnd zero. WindowFromDC exposes the actual
// desktop HWND to callers, while memory DCs have no associated window.
u32 gdi_window_from_dc(u64 h, u32 desktop) {
    gui_lock();
    DC *d = dc_get(h);
    u32 hwnd = d && !d->mem ? (d->hwnd ? d->hwnd : desktop) : 0;
    gui_unlock();
    return hwnd;
}
u32 gdi_dc_window(u64 h) { gui_lock(); DC *d = dc_get(h); u32 w = d ? d->hwnd : 0; gui_unlock(); return w; }
bool gdi_dc_reset(u64 h) { gui_lock(); DC *d = dc_get(h); bool t = d && d->touched; if (d) d->touched = false; gui_unlock(); return t; }

// Chuẩn bị trước mỗi phép vẽ: tính lại vùng thấy được nếu cửa sổ đã dời.
Pt win_dc_screen(u32 h, bool whole);                // nt_user.c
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
static int fix_round(double v) { return (int)lround(v < -1e8 ? -1e8 : v > 1e8 ? 1e8 : v); }
static Dp dev_d(const State *s, double x, double y) { // toạ độ logic -> toạ độ thiết bị của DC
    if (s->world) { const double X = x * s->m[0] + y * s->m[2] + s->m[4]; y = x * s->m[1] + y * s->m[3] + s->m[5]; x = X; }
    if (s->map == 1) return (Dp){ x - s->wo.x + s->vo.x, y - s->wo.y + s->vo.y };
    return (Dp){ (x - s->wo.x) * s->ve.x / (s->we.x ? s->we.x : 1) + s->vo.x, (y - s->wo.y) * s->ve.y / (s->we.y ? s->we.y : 1) + s->vo.y };
}
static inline bool plain_map(const DC *d) { return d->st.map == 1 && !d->st.world; }
// lx, ly chỉ dùng khi không xoay (x và y đi riêng); có xoay thì dùng dpt, spt.
static inline int lx(const DC *d, int x) { return plain_map(d) ? x - d->st.wo.x + d->st.vo.x : fix_round(dev_d(&d->st, x, 0).x); }
static inline int ly(const DC *d, int y) { return plain_map(d) ? y - d->st.wo.y + d->st.vo.y : fix_round(dev_d(&d->st, 0, y).y); }
static inline int sx(const DC *d, int x) { return lx(d, x) + d->org.x; }
static inline int sy(const DC *d, int y) { return ly(d, y) + d->org.y; }
static Dp dpt(const DC *d, double x, double y) { return dev_d(&d->st, x, y); }
static Pt spt(const DC *d, int x, int y) { if (!d->st.turned) return (Pt){ sx(d, x), sy(d, y) }; const Dp p = dpt(d, x, y); return (Pt){ fix_round(p.x) + d->org.x, fix_round(p.y) + d->org.y }; }
static bool log_d(const State *s, double X, double Y, Dp *o) { // chiều ngược lại
    double x = X, y = Y;
    if (s->map == 1) x += s->wo.x - s->vo.x, y += s->wo.y - s->vo.y;
    else x = (X - s->vo.x) * s->we.x / (s->ve.x ? s->ve.x : 1) + s->wo.x, y = (Y - s->vo.y) * s->we.y / (s->ve.y ? s->ve.y : 1) + s->wo.y;
    if (s->world) {
        const double det = s->m[0] * s->m[3] - s->m[1] * s->m[2], a = x - s->m[4], b = y - s->m[5];
        if (fabs(det) < 1e-12) return false;
        x = (a * s->m[3] - b * s->m[2]) / det; y = (b * s->m[0] - a * s->m[1]) / det;
    }
    *o = (Dp){ x, y };
    return true;
}
static double scale_x(const DC *d) { const Dp a = dpt(d, 0, 0), b = dpt(d, 1, 0); return hypot(b.x - a.x, b.y - a.y); }
static double scale_y(const DC *d) { const Dp a = dpt(d, 0, 0), b = dpt(d, 0, 1); return hypot(b.x - a.x, b.y - a.y); }
static Rect srect(const DC *d, int l, int t, int r, int b) {
    Rect o = { sx(d, l), sy(d, t), sx(d, r), sy(d, b) };
    if (d->st.turned) { // hình bao của tứ giác
        const Pt k[4] = { spt(d, l, t), spt(d, r, t), spt(d, r, b), spt(d, l, b) };
        o = (Rect){ k[0].x, k[0].y, k[0].x, k[0].y };
        for (int i = 1; i < 4; i++) o = (Rect){ MIN(o.l, k[i].x), MIN(o.t, k[i].y), MAX(o.r, k[i].x), MAX(o.b, k[i].y) };
        return o;
    }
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

static void poly_spans(const Pt *p, const int *count, int rings, bool winding, Rgn *out);
static void fill_logical(DC *d, Rect r, const Paint *p, u8 rop) { // DC đã sẵn sàng
    if (!d->st.turned) { r = srect(d, r.l, r.t, r.r, r.b); fill_at(d, r, p, rop); dc_done(d, r, false); return; }
    const Pt k[4] = { spt(d, r.l, r.t), spt(d, r.r, r.t), spt(d, r.r, r.b), spt(d, r.l, r.b) }; const int four = 4; Rgn g = { 0 };
    poly_spans(k, &four, 1, true, &g); fill_rgn(d, &g, p, rop); dc_done(d, rgn_box(&g), false); rgn_free(&g);
}
void gdi_fill(u64 h, Rect r, u64 brush) {
    gui_lock();
    DC *d = dc_get(h);
    if (dc_begin(d)) {
        Paint p;
        if (brush && brush <= 31) brush = gdi_sys_brush((int)brush - 1);
        paint_brush(d, brush, &p);
        if (p.kind) fill_logical(d, r, &p, 0xf0);
    }
    gui_unlock();
}
void gdi_fill_color(u64 h, Rect r, u32 color) {
    gui_lock();
    DC *d = dc_get(h);
    if (dc_begin(d)) {
        const Paint p = paint_solid(rgb_pix(color));
        fill_logical(d, r, &p, 0xf0);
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

static void blit_row(DC *d, int x, int y, int n, const u32 *in, const Source *q, u8 rop, BlitMode mode, u32 param, const Paint *pat) {
    const bool direct = d->s->fmt == F32;
    if (q->key) { // màu -> 1 bit
        for (int k = 0; k < n; k++) row_a[k] = (in[k] & 0xffffff) == q->back ? 0xffffff : 0;
        in = memcpy(row_s, row_a, (size_t)n * 4);
    }
    u32 *o = direct ? (u32 *)(void *)surf_row(d->s, y) + x : row_a;
    if (!direct && !(mode == M_ROP && rop == 0xcc)) row_load(d->s, x, y, n, row_a, NULL);
    if (mode == M_ALPHA) alpha_row(o, in, n, param & 255, param >> 8 & 1);
    else if (mode == M_KEY) { for (int k = 0; k < n; k++) o[k] = (in[k] & 0xffffff) == param ? o[k] : in[k]; }
    else {
        if (pat && rop_pat(rop)) paint_row(pat, x, y, n, row_p);
        rop_row(o, in, row_p, n, rop);
    }
    if (!direct) row_store(d->s, x, y, n, row_a);
}

// Thu nhỏ kiểu HALFTONE: mỗi điểm đích là trung bình của phần nguồn nó phủ, tính cả phần lẻ ở hai mép.
HOT static void shrink_row(const u32 *restrict in, float *restrict o, const i32 *restrict from, const i32 *restrict to, const float *restrict head, const float *restrict tail, int n, float weight) {
    for (int i = 0; i < n; i++) {
        float v[4] = { 0 };
        for (int k = from[i]; k <= to[i]; k++) { const float w = k == from[i] ? head[i] : k == to[i] ? tail[i] : 1; const u32 p = in[k]; v[0] += (float)(p & 255) * w; v[1] += (float)(p >> 8 & 255) * w; v[2] += (float)(p >> 16 & 255) * w; v[3] += (float)(p >> 24) * w; }
        for (int k = 0; k < 4; k++) o[i * 4 + k] += v[k] * weight;
    }
}
static Surf *surf_shrink(const Surf *s, const u32 *pal, Rect sr, int dw, int dh, bool mx, bool my) {
    const int sw = sr.r - sr.l, sh = sr.b - sr.t; Surf *t = surf_new(dw, dh); i32 *at = malloc((size_t)dw * 16); float *acc = malloc((size_t)dw * 16); u32 *line = malloc((size_t)sw * 4);
    if (!t || !at || !acc || !line) { surf_unref(t); free(at); free(acc); free(line); return NULL; }
    i32 *from = at, *to = at + dw; float *head = (float *)(void *)(at + dw * 2), *tail = head + dw; const float area = (float)dw / (float)sw * (float)dh / (float)sh;
    for (int i = 0; i < dw; i++) {
        const double a = (double)i * sw / dw, b = (double)(i + 1) * sw / dw;
        from[i] = (int)a; to[i] = MIN(MAX((int)ceil(b - 1e-9) - 1, from[i]), sw - 1);
        head[i] = (float)(MIN(b, from[i] + 1) - a); tail[i] = (float)(b - to[i]);
    }
    for (int y = 0; y < dh; y++) {
        const double a = (double)y * sh / dh, b = (double)(y + 1) * sh / dh; u32 *o = (u32 *)(void *)surf_row(t, my ? dh - 1 - y : y);
        memset(acc, 0, (size_t)dw * 16);
        for (int u = (int)a; u < sh && u < b - 1e-9; u++) {
            const int Y = MIN(MAX(sr.t + u, 0), s->h - 1), l = MAX(sr.l, 0), r = MIN(sr.r, s->w);
            if (l < r) { row_load(s, l, Y, r - l, line + (l - sr.l), pal); for (int k = sr.l; k < l; k++) line[k - sr.l] = line[l - sr.l]; for (int k = r; k < sr.r; k++) line[k - sr.l] = line[r - 1 - sr.l]; }
            shrink_row(line, acc, from, to, head, tail, dw, (float)(MIN(b, u + 1) - MAX(a, u)) * area);
        }
        for (int i = 0; i < dw; i++) { const float *v = acc + i * 4; o[mx ? dw - 1 - i : i] = (u32)(v[0] + .5f) | (u32)(v[1] + .5f) << 8 | (u32)(v[2] + .5f) << 16 | (u32)(v[3] + .5f) << 24; }
    }
    free(at); free(acc); free(line);
    return t;
}
// Chép có xoay: k[0..2] là góc trên trái, trên phải, dưới trái ở đích (toạ độ mặt ảnh). Đi ngược từ tâm điểm đích về nguồn.
static void blit_turned(DC *d, const Dp k[3], const Source *q, Rect sr, u8 rop, BlitMode mode, u32 param, const Paint *pat, const Surf *mask, Pt mo, bool smooth) {
    const double ax = k[1].x - k[0].x, ay = k[1].y - k[0].y, bx = k[2].x - k[0].x, by = k[2].y - k[0].y, det = ax * by - ay * bx; const int sw = sr.r - sr.l, sh = sr.b - sr.t; const Surf *s = q->s; Surf *snap = NULL;
    if (fabs(det) < 1e-9 || !sw || !sh) return;
    if (s->fmt != F32 || q->pal || s->top == d->s->top) { // đưa phần nguồn về 32 bit trước
        const Rect r = rect_and((Rect){ MIN(sr.l, sr.r), MIN(sr.t, sr.b), MAX(sr.l, sr.r), MAX(sr.t, sr.b) }, (Rect){ 0, 0, s->w, s->h });
        if (rect_empty(r) || !(snap = surf_new(r.r - r.l, r.b - r.t))) return;
        for (int y = r.t; y < r.b; y++) row_load(s, r.l, y, r.r - r.l, (u32 *)(void *)surf_row(snap, y - r.t), q->pal);
        sr = rect_move(sr, -r.l, -r.t); mo = (Pt){ mo.x + r.l, mo.y + r.t }; s = snap;
    }
    const Dp e = { k[1].x + bx, k[1].y + by };
    const Rect box = { (int)floor(MIN(MIN(k[0].x, k[1].x), MIN(k[2].x, e.x))), (int)floor(MIN(MIN(k[0].y, k[1].y), MIN(k[2].y, e.y))), (int)ceil(MAX(MAX(k[0].x, k[1].x), MAX(k[2].x, e.x))), (int)ceil(MAX(MAX(k[0].y, k[1].y), MAX(k[2].y, e.y))) };
    const Source flat = { .s = s, .key = q->key, .back = q->back };
    for (int i = 0; i < d->eff.n; i++) {
        const Rect r = rect_and(d->eff.r[i], box);
        for (int y = r.t; y < r.b; y++) {
            int from = -1, n = 0;
            for (int x = r.l; x <= r.r; x++) {
                bool in = false;
                if (x < r.r) {
                    const double X = x + .5 - k[0].x, Y = y + .5 - k[0].y, u = (X * by - Y * bx) / det, v = (Y * ax - X * ay) / det;
                    if (u >= 0 && u < 1 && v >= 0 && v < 1) {
                        const double fx = sr.l + u * sw, fy = sr.t + v * sh; const int px = (int)floor(fx), py = (int)floor(fy);
                        in = px >= 0 && py >= 0 && px < s->w && py < s->h;
                        if (in && mask) { const int tx = px - sr.l + mo.x, ty = py - sr.t + mo.y; in = tx >= 0 && ty >= 0 && tx < mask->w && ty < mask->h && surf_row(mask, ty)[tx >> 3] >> (7 - (tx & 7)) & 1; }
                        if (in && smooth) {
                            const double gx = fx - .5, gy = fy - .5; const int x0 = MAX((int)floor(gx), 0), y0 = MAX((int)floor(gy), 0), x1 = MIN(x0 + 1, s->w - 1), y1 = MIN(y0 + 1, s->h - 1); const u32 a = (u32)(MAX(gx - x0, 0) * 256), b = (u32)(MAX(gy - y0, 0) * 256);
                            const u32 *r0 = (const u32 *)(const void *)surf_row(s, y0), *r1 = (const u32 *)(const void *)surf_row(s, y1); u32 v4 = 0;
                            for (int sh8 = 0; sh8 < 32; sh8 += 8) v4 |= ((((r0[x0] >> sh8 & 255) * (256 - a) + (r0[x1] >> sh8 & 255) * a) * (256 - b) + ((r1[x0] >> sh8 & 255) * (256 - a) + (r1[x1] >> sh8 & 255) * a) * b) >> 16) << sh8;
                            row_b[n] = v4;
                        } else if (in) row_b[n] = ((const u32 *)(const void *)surf_row(s, py))[px];
                    }
                }
                if (in && !n) from = x;
                if (in) { n++; continue; }
                if (n) blit_row(d, from, y, n, row_b, &flat, rop, mode, param, pat);
                n = 0;
            }
        }
    }
    surf_unref(snap);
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
    } else if (sw > MAXW) smooth = false;
    if (smooth && (dw < sw || dh < sh) && dw <= MAXW && dh <= MAXW) {
        Surf *t = surf_shrink(s, q->pal, sr, dw, dh, mx, my);
        if (t) { blit(d, dr, &(Source){ .s = t, .key = q->key, .back = q->back }, (Rect){ 0, 0, dw, dh }, false, false, rop, mode, param, pat, false); surf_unref(t); }
        return;
    }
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
        bool direct_s = same && s->fmt == F32 && !spal;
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
            blit_row(d, c.l, y, n, in, q, rop, mode, param, pat);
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

static Source dc_source(const DC *d, const DC *s, u32 *two) { // chép giữa mặt màu và mặt 1 bit thì đổi màu theo màu chữ, màu nền
    const Obj *b = obj_typed(s->st.bmp, T_BITMAP); Source q = { .s = s->s };
    two[0] = pix_of(d, d->st.text); two[1] = pix_of(d, d->st.bk);
    if (s->s->fmt == F1 && d->s->fmt != F1 && !(b && b->bmp.dib)) q.pal = two;
    if (d->s->fmt == F1 && s->s->fmt != F1) q.key = true, q.back = pix_of(s, s->st.bk);
    return q;
}
static u64 blit_corners(DC *d, const Dp *k, const DC *s, Rect from, u8 rop, BlitMode mode, u32 param, const Paint *pat, const Surf *mask, Pt mo) { // k: ba góc theo toạ độ thiết bị
    u32 two[2]; const Source q = dc_source(d, s, two); Dp e[3];
    for (int i = 0; i < 3; i++) e[i] = (Dp){ k[i].x + d->org.x, k[i].y + d->org.y };
    blit_turned(d, e, &q, from, rop, mode, param, pat, mask, mo, d->st.stretch == 4 && s->s->fmt > F8);
    dc_done(d, d->s ? (Rect){ 0, 0, d->s->w, d->s->h } : (Rect){ 0 }, false);
    return 1;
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
                if (!rop_pat(r)) pat = paint_solid(0);
                if (pat.kind) fill_logical(d, (Rect){ x, y, x + w, y + h }, &pat, r);
            }
            return 1;
        }
    }
    if (!s) return 0;
    dc_begin(s);
    if (!s->s) return mode == M_ROP;
    if (!dc_begin(d)) return 1;
    bool mx = false, my = false;
    if (d->st.turned) return blit_corners(d, (Dp[3]){ dpt(d, x, y), dpt(d, x + w, y), dpt(d, x, y + h) }, s, (Rect){ sx(s, x2), sy(s, y2), sx(s, x2 + w2), sy(s, y2 + h2) }, r, mode, param, &pat, NULL, (Pt){ 0, 0 });
    Rect to = { sx(d, x), sy(d, y), sx(d, x + w), sy(d, y + h) }, from = { sx(s, x2), sy(s, y2), sx(s, x2 + w2), sy(s, y2 + h2) };
    norm(&to.l, &to.r, &mx); norm(&to.t, &to.b, &my); norm(&from.l, &from.r, &mx); norm(&from.t, &from.b, &my);
    u32 two[2];
    const Source q = dc_source(d, s, two);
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
GDI(gdi32_MaskBlt) { // ROP trước ở nơi mặt nạ bằng 1, ROP nền (byte cao nhất) ở nơi bằng 0
    DC *d = dc_get(arg(c, 0)); const Surf *m = surf_from_bitmap(arg(c, 8)); const int w = I32(3), h = I32(4), mx = I32(9), my = I32(10); const u32 rop = U32(11);
    if (!m) return dc_blit(arg(c, 0), I32(1), I32(2), w, h, arg(c, 5), I32(6), I32(7), w, h, rop & 0xffffff, M_ROP, 0);
    if (!d || m->fmt != F1) return 0;
    if (!dc_begin(d)) return 1;
    Rgn on = { 0 }, old = { 0 }; u64 r = 1; const int X = sx(d, I32(1)), Y = sy(d, I32(2));
    for (int y = 0, prev = 0; y < h && y + my < m->h; y++) {
        const int row = on.n;
        for (int x = 0; x < w && x + mx < m->w && y + my >= 0; x++) if (x + mx >= 0 && surf_row(m, y + my)[(x + mx) >> 3] >> (7 - ((x + mx) & 7)) & 1) rgn_span(&on, row, Y + y, Y + y + 1, X + x, X + x + 1);
        prev = rgn_seal(&on, prev, row);
    }
    rgn_copy(&old, &d->eff);
    for (int k = 0; k < 2 && r; k++) {
        const u32 code = k ? (rop >> 24) << 16 : rop & 0xffffff;
        if (k && rop >> 24 == 0xaa) break;
        rgn_copy(&d->eff, &old);
        if (k) rgn_sub(&d->eff, &on); else rgn_and(&d->eff, &on);
        if (d->eff.n) r = dc_blit(arg(c, 0), I32(1), I32(2), w, h, arg(c, 5), I32(6), I32(7), w, h, code, M_ROP, 0);
    }
    rgn_free(&d->eff); d->eff = old; rgn_free(&on);
    return r;
}
GDI(gdi32_PlgBlt) { // (đích, *3 điểm, nguồn, x, y, w, h, mặt nạ, xm, ym)
    DC *d = dc_get(arg(c, 0)), *s = dc_get(arg(c, 2)); const Pt *k = P(Pt, 1); const Surf *m = surf_from_bitmap(arg(c, 7));
    if (!d || !s || !k) return 0;
    dc_begin(s);
    if (!s->s || !dc_begin(d)) return 1;
    return blit_corners(d, (Dp[3]){ dpt(d, k[0].x, k[0].y), dpt(d, k[1].x, k[1].y), dpt(d, k[2].x, k[2].y) }, s, (Rect){ sx(s, I32(3)), sy(s, I32(4)), sx(s, I32(3) + I32(5)), sy(s, I32(4) + I32(6)) }, 0xcc, M_ROP, 0, NULL, m && m->fmt == F1 ? m : NULL, (Pt){ I32(8), I32(9) });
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
    if ((h->size == 12 ? ((const u16 *)h)[5] : h->bpp) > 32) return false; // o->bpp chỉ 8 bit: 0x108 sẽ thành 8 và đọc một bảng màu không có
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
        if (d->st.turned && lines < 0) {
            Dp k[3] = { dpt(d, x, y), dpt(d, x + w, y), dpt(d, x, y + h) };
            for (int i = 0; i < 3; i++) k[i].x += d->org.x, k[i].y += d->org.y;
            blit_turned(d, k, &q, from, (u8)(rop >> 16), M_ROP, 0, &pat, NULL, (Pt){ 0, 0 }, d->st.stretch == 4);
            dc_done(d, (Rect){ 0, 0, d->s->w, d->s->h }, false);
            surf_unref(tmp);
            return (u64)v.h;
        }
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
    if (!ok) {
        if (!head || head->size < sizeof *head || head->bpp == 1 || head->bpp == 4 || head->bpp == 8 ||
            head->bpp == 16 || head->bpp == 24 || head->bpp == 32) set_err(c, 87);
        return 0;
    }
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
        if (!obj_typed(arg(c, 1), T_BITMAP)->bmp.dib && s->bpp >= 16 && s->bpp != 24) h->comp = 3; // ảnh theo màn hình: BI_BITFIELDS, lần gọi sau hỏi ba mặt nạ
        return 1;
    }
    if (h->size >= 40 && h->comp == 3 && (h->bpp == 16 || h->bpp == 32)) { // ba mặt nạ nằm ngay sau 40 byte đầu, kể cả với tiêu đề V4, V5
        const u32 m[3] = { h->bpp == 32 ? 0xff0000 : 0xf800, h->bpp == 32 ? 0xff00 : 0x7e0, h->bpp == 32 ? 0xff : 0x1f };
        memcpy((u8 *)h + 40, m, 12);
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
GDI(gdi32_ExtCreatePen) { // (kiểu, rộng, *LOGBRUSH, số đoạn, *đoạn)
    const u32 st = U32(0), *b = P(u32, 2), n = U32(3), *runs = P(u32, 4); const u64 h = pen_new((int)st, st & 0x10000 ? I32(1) : 1, b ? b[1] : 0);
    Obj *o = obj_get(h);
    if (!o) return 0;
    o->pen.geo = st & 0x10000; o->pen.cap = st >> 8 & 15; o->pen.join = st >> 12 & 15;
    if ((st & 15) == 7) for (u32 i = 0; runs && i < n && i < 16; i++) o->pen.runs[o->pen.run_n++] = MAX((i32)runs[i], 1);
    if (b && b[0] == 1) o->pen.style = 5;
    return h;
}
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
GDI(gdi32_SetGraphicsMode) { DC *d = dc_get(arg(c, 0)); const int m = I32(1); if (!d || (m != 1 && m != 2) || (m == 1 && d->st.world)) return 0; const int old = d->st.gmode; d->st.gmode = m; return (u32)old; }
GDI(gdi32_GetGraphicsMode) { DC *d = dc_get(arg(c, 0)); return d ? (u32)d->st.gmode : 0; }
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
GDI(gdi32_GetDCOrgEx) { DC *d = dc_get(arg(c, 0)); Pt *o = P(Pt, 1); if (!d || !o) return 0; *o = d->mem ? (Pt){ 0, 0 } : win_dc_screen(d->hwnd, d->whole); return 1; }
GDI(gdi32_LPtoDP) { DC *d = dc_get(arg(c, 0)); Pt *p = P(Pt, 1); if (!d) return 0; for (int i = 0; i < I32(2); i++) { const Dp q = dpt(d, p[i].x, p[i].y); p[i] = (Pt){ fix_round(q.x), fix_round(q.y) }; } return 1; }
GDI(gdi32_DPtoLP) {
    DC *d = dc_get(arg(c, 0)); Pt *p = P(Pt, 1);
    if (!d) return 0;
    for (int i = 0; i < I32(2); i++) { Dp q; if (!log_d(&d->st, p[i].x, p[i].y, &q)) return 0; p[i] = (Pt){ fix_round(q.x), fix_round(q.y) }; }
    return 1;
}
static void world_set(State *s, const double *m) {
    memcpy(s->m, m, sizeof(s->m));
    s->world = m[0] != 1 || m[1] != 0 || m[2] != 0 || m[3] != 1 || m[4] != 0 || m[5] != 0;
    s->turned = m[1] != 0 || m[2] != 0;
}
static void xform_mul(const double *a, const double *b, double *o) { // làm a trước rồi b
    const double t[6] = { a[0] * b[0] + a[1] * b[2], a[0] * b[1] + a[1] * b[3], a[2] * b[0] + a[3] * b[2], a[2] * b[1] + a[3] * b[3], a[4] * b[0] + a[5] * b[2] + b[4], a[4] * b[1] + a[5] * b[3] + b[5] };
    memcpy(o, t, sizeof(t));
}
GDI(gdi32_SetWorldTransform) { DC *d = dc_get(arg(c, 0)); const float *f = P(float, 1); double m[6]; if (!d || !f || d->st.gmode != 2) return 0; for (int i = 0; i < 6; i++) m[i] = f[i]; if (fabs(m[0] * m[3] - m[1] * m[2]) < 1e-12) return 0; world_set(&d->st, m); return 1; }
GDI(gdi32_ModifyWorldTransform) {
    DC *d = dc_get(arg(c, 0)); const float *f = P(float, 1); double m[6] = { 1, 0, 0, 1, 0, 0 };
    if (!d || d->st.gmode != 2 || (U32(2) != 1 && !f)) return 0;
    if (U32(2) != 1) for (int i = 0; i < 6; i++) m[i] = f[i];
    if (U32(2) == 2) xform_mul(m, d->st.m, m); else if (U32(2) == 3) xform_mul(d->st.m, m, m);
    world_set(&d->st, m);
    return 1;
}
GDI(gdi32_GetWorldTransform) { DC *d = dc_get(arg(c, 0)); float *f = P(float, 1); if (!d || !f) return 0; for (int i = 0; i < 6; i++) f[i] = (float)d->st.m[i]; return 1; }
API(gdi32_CombineTransform) { float *o = P(float, 0); const float *a = P(float, 1), *b = P(float, 2); double x[6], y[6]; if (!o || !a || !b) return 0; for (int i = 0; i < 6; i++) x[i] = a[i], y[i] = b[i]; xform_mul(x, y, x); for (int i = 0; i < 6; i++) o[i] = (float)x[i]; return 1; }
static u64 scale_ext(DC *d, Pt *e, Cpu *c) { Pt *o = P(Pt, 5); if (!d || !I32(2) || !I32(4)) return 0; if (o) *o = *e; if (d->st.map > 6) *e = (Pt){ e->x * I32(1) / I32(2), e->y * I32(3) / I32(4) }; return 1; }
GDI(gdi32_ScaleWindowExtEx) { DC *d = dc_get(arg(c, 0)); return scale_ext(d, d ? &d->st.we : NULL, c); }
GDI(gdi32_ScaleViewportExtEx) { DC *d = dc_get(arg(c, 0)); return scale_ext(d, d ? &d->st.ve : NULL, c); }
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
    for (int y = r.t, prev = 0; h && y < r.b; y++) { const int k = round_inset(y - r.t, r.b - r.t, rx, ry); Rgn *g = rgn_of(h); const int row = g->n; rgn_push(g, (Rect){ r.l + k, y, r.r - k, y + 1 }); prev = rgn_seal(g, prev, row); }
    return h;
}
GDI(gdi32_CreateEllipticRgn) { Rect r = ordered(I32(0), I32(1), I32(2), I32(3)); return rgn_round(r, r.r - r.l, r.b - r.t); }
GDI(gdi32_CreateEllipticRgnIndirect) { Rect r = *P(Rect, 0); return rgn_round(r, r.r - r.l, r.b - r.t); }
GDI(gdi32_CreateRoundRectRgn) { return rgn_round(ordered(I32(0), I32(1), I32(2), I32(3)), abs(I32(4)), abs(I32(5))); }
GDI(gdi32_CombineRgn) {
    Rgn *o = rgn_of(arg(c, 0)), *a = rgn_of(arg(c, 1)), *b = rgn_of(arg(c, 2)), t = { 0 };
    int mode = I32(3);
    if (!o || !a || (mode != 5 && !b)) return 0;
    rgn_copy(&t, a);
    if (mode == 1) rgn_and(&t, b);
    else if (mode == 2) rgn_or(&t, b);
    else if (mode == 3) rgn_xor(&t, b);
    else if (mode == 4) rgn_sub(&t, b);
    rgn_copy(o, &t);
    rgn_free(&t);
    return rgn_kind(o);
}
GDI(gdi32_OffsetRgn) { Rgn *g = rgn_of(arg(c, 0)); if (!g) return 0; rgn_offset(g, I32(1), I32(2)); return rgn_kind(g); }
GDI(gdi32_GetRgnBox) { Rgn *g = rgn_of(arg(c, 0)); if (!g) return 0; *P(Rect, 1) = rgn_box(g); return rgn_kind(g); }
GDI(gdi32_PtInRegion) { Rgn *g = rgn_of(arg(c, 0)); for (int i = 0; g && i < g->n; i++) if (rect_has(g->r[i], I32(1), I32(2))) return 1; return 0; }
GDI(gdi32_RectInRegion) { Rgn *g = rgn_of(arg(c, 0)); for (int i = 0; g && i < g->n; i++) if (!rect_empty(rect_and(g->r[i], *P(Rect, 1)))) return 1; return 0; }
GDI(gdi32_EqualRgn) {
    Rgn *a = rgn_of(arg(c, 0)), *b = rgn_of(arg(c, 1)), t = { 0 };
    if (!a || !b) return 0;
    rgn_copy(&t, a); rgn_xor(&t, b);
    const int n = t.n;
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
    else rgn_xor(&t, g);
    u64 r = set_clip(d, &t);
    rgn_free(&t);
    return r;
}
GDI(gdi32_SelectClipRgn) { return ext_clip(dc_get(arg(c, 0)), rgn_of(arg(c, 1)), 5); }
GDI(gdi32_ExtSelectClipRgn) { return ext_clip(dc_get(arg(c, 0)), rgn_of(arg(c, 1)), I32(2)); }
static void path_poly(const DC *d, Path *p, const Pt *in, int n, bool close);
static void path_region(const Path *flat, double ox, double oy, bool winding, Rgn *out);
static void path_free(Path *p);
static u64 clip_rect(Cpu *c, int mode) {
    DC *d = dc_get(arg(c, 0));
    if (!d) return 0;
    if (d->st.turned) {
        Path p = { 0 }; Rgn g = { 0 }; const Pt k[4] = { { I32(1), I32(2) }, { I32(3), I32(2) }, { I32(3), I32(4) }, { I32(1), I32(4) } };
        path_poly(d, &p, k, 4, true); path_region(&p, 0, 0, true, &g);
        const u64 kind = ext_clip(d, &g, mode);
        path_free(&p); rgn_free(&g);
        return kind;
    }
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
    if (U32(2) == 1 || U32(2) == 3) { if (!d->has_clip) return 0; rgn_copy(g, &d->clip); return 1; } // CLIPRGN, APIRGN: theo toạ độ thiết bị của DC
    if (U32(2) != 4) return U32(2) == 2 ? 0 : (u64)-1;
    dc_begin(d);                                    // SYSRGN: phần nhìn thấy của cửa sổ và vùng BeginPaint, không kể vùng cắt của chương trình, theo toạ độ màn hình
    rgn_copy(g, &d->vis);
    if (d->s) rgn_and_rect(g, (Rect){ 0, 0, d->s->w, d->s->h });
    if (d->has_paint) { Rgn t = { 0 }; rgn_copy(&t, &d->paint); rgn_offset(&t, d->org.x, d->org.y); rgn_and(g, &t); rgn_free(&t); }
    if (!d->mem) { const Pt at = win_dc_screen(d->hwnd, d->whole); rgn_offset(g, at.x - d->org.x, at.y - d->org.y); }
    return 1;
}
GDI(gdi32_GetClipBox) {
    DC *d = dc_get(arg(c, 0)); Rect *o = P(Rect, 1);
    if (!d || !o) return 0;
    dc_begin(d);
    Rect b = rgn_box(&d->eff);
    b = rect_move(b, -d->org.x, -d->org.y);
    if (plain_map(d)) b = rect_move(b, d->st.wo.x - d->st.vo.x, d->st.wo.y - d->st.vo.y);
    else { // hình bao của bốn góc, theo toạ độ logic
        Dp q[4]; const Pt k[4] = { { b.l, b.t }, { b.r, b.t }, { b.r, b.b }, { b.l, b.b } }; double e[4] = { 1e9, 1e9, -1e9, -1e9 };
        for (int i = 0; i < 4; i++) { q[i] = (Dp){ 0, 0 }; log_d(&d->st, k[i].x, k[i].y, &q[i]); e[0] = MIN(e[0], q[i].x); e[1] = MIN(e[1], q[i].y); e[2] = MAX(e[2], q[i].x); e[3] = MAX(e[3], q[i].y); }
        b = (Rect){ fix_round(e[0]), fix_round(e[1]), fix_round(e[2]), fix_round(e[3]) };
    }
    *o = d->eff.n ? b : (Rect){ 0 };
    return rgn_kind(&d->eff);
}
GDI(gdi32_RectVisible) { DC *d = dc_get(arg(c, 0)); Rect r = *P(Rect, 1); if (!dc_begin(d)) return 0; r = srect(d, r.l, r.t, r.r, r.b); for (int i = 0; i < d->eff.n; i++) if (!rect_empty(rect_and(d->eff.r[i], r))) return 1; return 0; }
GDI(gdi32_PtVisible) { DC *d = dc_get(arg(c, 0)); if (!dc_begin(d)) return 0; for (int i = 0; i < d->eff.n; i++) { const Pt at = spt(d, I32(1), I32(2)); if (rect_has(d->eff.r[i], at.x, at.y)) return 1; } return 0; }

// ==== hình ====
// ---- đường dẫn ----
static void path_put(Path *p, u8 type, Dp at) {
    if (p->n == p->cap) {
        int cap = p->cap ? p->cap * 2 : 64;
        Dp *a = realloc(p->p, (size_t)cap * sizeof(*a)); u8 *b = a ? realloc(p->t, (size_t)cap) : NULL;
        if (a) p->p = a;
        if (!b) return;
        p->t = b; p->cap = cap;
    }
    p->p[p->n] = at; p->t[p->n++] = type;
}
static void path_free(Path *p) { free(p->p); free(p->t); *p = (Path){ 0 }; }
static void path_curve(Path *p, Dp a, Dp b, Dp c) { path_put(p, 4, a); path_put(p, 4, b); path_put(p, 4, c); }
static void path_close(Path *p) { if (p->n) p->t[p->n - 1] |= 1; }
static void bezier_flat(Path *o, Dp a, Dp b, Dp c, Dp e) {
    const double bend = MAX(hypot(a.x - 2 * b.x + c.x, a.y - 2 * b.y + c.y), hypot(b.x - 2 * c.x + e.x, b.y - 2 * c.y + e.y)); const int n = MIN(MAX((int)(sqrt(bend) * 1.8) + 1, 1), 200);
    for (int k = 1; k <= n; k++) {
        const double t = (double)k / n, u = 1 - t, b0 = u * u * u, b1 = 3 * u * u * t, b2 = 3 * u * t * t, b3 = t * t * t;
        path_put(o, 2, k == n ? e : (Dp){ b0 * a.x + b1 * b.x + b2 * c.x + b3 * e.x, b0 * a.y + b1 * b.y + b2 * c.y + b3 * e.y });
    }
}
static void path_flat(const Path *p, Path *o) {
    for (int i = 0; i < p->n; i++) {
        if ((p->t[i] & 6) != 4 || !i || i + 2 >= p->n) { path_put(o, p->t[i], p->p[i]); continue; }
        bezier_flat(o, p->p[i - 1], p->p[i], p->p[i + 1], p->p[i + 2]);
        o->t[o->n - 1] |= p->t[i + 2] & 1;
        i += 2;
    }
}

// Tô theo tâm điểm ảnh. Mỗi cạnh vào danh sách khi hàng quét tới đỉnh trên của nó.
typedef struct { double x, step; int y0, y1, dir; } PolyEdge;
static int cmp_edge(const void *a, const void *b) { const PolyEdge *p = a, *q = b; return (p->y0 > q->y0) - (p->y0 < q->y0); }
typedef struct { PolyEdge *e; int n, cap; } Edges;
static void edge_add(Edges *g, Dp a, Dp b) {
    const int dir = a.y < b.y ? 1 : -1;
    if (dir < 0) { const Dp t = a; a = b; b = t; }
    const int y0 = MAX((int)ceil(a.y - .5), -MAXW), y1 = MIN((int)ceil(b.y - .5), (int)MAXW);
    if (y0 >= y1) return;
    if (g->n == g->cap) { int cap = g->cap ? g->cap * 2 : 64; PolyEdge *p = realloc(g->e, (size_t)cap * sizeof(*p)); if (!p) return; g->e = p; g->cap = cap; }
    const double step = (b.x - a.x) / (b.y - a.y);
    g->e[g->n++] = (PolyEdge){ a.x + (y0 + .5 - a.y) * step, step, y0, y1, dir };
}
static void edges_fill(Edges *g, bool winding, Rgn *out) {
    if (!g->n) { free(g->e); return; }
    qsort(g->e, (size_t)g->n, sizeof(*g->e), cmp_edge);
    int *live = malloc((size_t)g->n * sizeof(int)), n = 0, next = 0, prev = out->n;
    for (int y = g->e[0].y0; live && (n || next < g->n); y++) {
        if (!n && next < g->n && g->e[next].y0 > y) y = g->e[next].y0;
        for (int i = 0; i < n;) { if (g->e[live[i]].y1 <= y) live[i] = live[--n]; else i++; }
        while (next < g->n && g->e[next].y0 <= y) live[n++] = next++;
        for (int i = 1; i < n; i++) { const int v = live[i]; int k = i; for (; k > 0 && g->e[live[k - 1]].x > g->e[v].x; k--) live[k] = live[k - 1]; live[k] = v; } // hàng trước đã gần đúng thứ tự
        const int row = out->n;
        for (int i = 0, w = 0; i + 1 < n; i++) {
            w += winding ? g->e[live[i]].dir : 1;
            if (winding ? w : w & 1) rgn_span(out, row, y, y + 1, (int)ceil(MAX(g->e[live[i]].x, -MAXW) - .5), (int)ceil(MIN(g->e[live[i + 1]].x, MAXW * 2) - .5));
        }
        prev = rgn_seal(out, prev, row);
        for (int i = 0; i < n; i++) g->e[live[i]].x += g->e[live[i]].step;
    }
    free(live); free(g->e);
}
static void poly_spans(const Pt *p, const int *count, int rings, bool winding, Rgn *out) { // count[i] là số đỉnh của vòng thứ i
    Edges g = { 0 };
    for (int i = 0; i < rings; p += count[i++]) for (int k = 0; k < count[i]; k++) { const Pt a = p[k], b = p[(k + 1) % count[i]]; edge_add(&g, (Dp){ a.x, a.y }, (Dp){ b.x, b.y }); }
    edges_fill(&g, winding, out);
}
static void path_region(const Path *flat, double ox, double oy, bool winding, Rgn *out) { // hình nào chưa khép thì tự khép
    Edges g = { 0 }; int start = 0;
    for (int i = 0; i <= flat->n; i++) {
        if (i < flat->n && (flat->t[i] & 6) != 6) { const Dp a = flat->p[i - 1 < 0 ? 0 : i - 1], b = flat->p[i]; edge_add(&g, (Dp){ a.x + ox, a.y + oy }, (Dp){ b.x + ox, b.y + oy }); continue; }
        if (i > start) { const Dp a = flat->p[i - 1], b = flat->p[start]; edge_add(&g, (Dp){ a.x + ox, a.y + oy }, (Dp){ b.x + ox, b.y + oy }); }
        start = i;
    }
    edges_fill(&g, winding, out);
}

// ---- bút ----
typedef struct { Paint p; double w; int style, cap, join; bool geo, on; const int *runs; int run_n; } Pen;
static Pen pen_get(DC *d) {
    static const int runs[5][6] = { { 1 }, { 18, 6 }, { 3, 3 }, { 9, 6, 3, 6 }, { 9, 3, 3, 3, 3, 3 } }, runs_n[5] = { 1, 2, 2, 4, 6 }, alt[2] = { 1, 1 };
    const Obj *o = obj_typed(d->st.pen, T_PEN);
    Pen k = { .w = o ? o->pen.width : 1, .style = o ? o->pen.style : 0 };
    if (o) k.cap = o->pen.cap, k.join = o->pen.join, k.geo = o->pen.geo;
    k.on = k.style != 5;
    k.p = paint_solid(pix_of(d, o ? (d->st.pen == stock[19] ? d->st.dcpen : o->pen.color) : 0));
    if (k.w > 0 && !plain_map(d) && (k.geo || k.w > 1)) k.w *= (scale_x(d) + scale_y(d)) / 2;
    k.w = k.w < 1.5 ? 1 : k.w;
    if (k.style == 7 && o->pen.run_n) k.runs = o->pen.runs, k.run_n = o->pen.run_n;
    else if (k.style == 8) k.runs = alt, k.run_n = 2;
    else if (k.style >= 1 && k.style <= 4 && (k.w <= 1 || k.geo)) k.runs = runs[k.style], k.run_n = runs_n[k.style];
    return k;
}
static int pen_reach(DC *d) { const Pen k = pen_get(d); return (int)(k.w * (k.join == 2 ? d->st.miter : 1)) + 1; }
// Đường một điểm kiểu Bresenham, không vẽ điểm cuối.
static void thin_line(DC *d, const Pen *k, int x0, int y0, int x1, int y1, u8 rop) {
    if (!k->run_n) {
        if (y0 == y1) { fill_at(d, x0 <= x1 ? (Rect){ x0, y0, x1, y0 + 1 } : (Rect){ x1 + 1, y0, x0 + 1, y0 + 1 }, &k->p, rop); return; }
        if (x0 == x1) { fill_at(d, y0 <= y1 ? (Rect){ x0, y0, x0 + 1, y1 } : (Rect){ x0, y1 + 1, x0 + 1, y0 + 1 }, &k->p, rop); return; }
    }
    int total = 0;
    for (int i = 0; i < k->run_n; i++) total += k->runs[i];
    const int dx = abs(x1 - x0), dy = -abs(y1 - y0), ix = x0 < x1 ? 1 : -1, iy = y0 < y1 ? 1 : -1; int e = dx + dy, from = x0;
    const Paint gap = paint_solid(pix_of(d, d->st.bk));
    while (x0 != x1 || y0 != y1) {
        bool on = true;
        if (total > 0) { int at = d->dash++ % total, i = 0; while (at >= k->runs[i]) at -= k->runs[i++]; on = !(i & 1); }
        const int e2 = 2 * e, px = x0, py = y0;
        if (e2 >= dy) e += dy, x0 += ix;
        if (e2 <= dx) e += dx, y0 += iy;
        if (total > 0) { if (on || (d->st.bkmode == 2 && !k->geo)) fill_at(d, (Rect){ px, py, px + 1, py + 1 }, on ? &k->p : &gap, rop); continue; }
        if (y0 != py || (x0 == x1 && y0 == y1)) { fill_at(d, (Rect){ MIN(from, px), py, MAX(from, px) + 1, py + 1 }, &k->p, rop); from = x0; } // gộp các điểm cùng hàng
    }
}
typedef struct { Edges e; double h; int sides; } Brushwork; // các mảnh lồi cùng chiều quay, tô theo luật quấn thì thành hợp của chúng
static void piece(Brushwork *b, const Dp *p, int n) {
    double area = 0;
    for (int i = 0; i < n; i++) { const Dp a = p[i], c = p[(i + 1) % n]; area += a.x * c.y - c.x * a.y; }
    for (int i = 0; i < n; i++) { const Dp a = p[i], c = p[(i + 1) % n]; if (area >= 0) edge_add(&b->e, a, c); else edge_add(&b->e, c, a); }
}
static void piece_disc(Brushwork *b, Dp c) { Dp p[64]; for (int i = 0; i < b->sides; i++) { const double a = 2 * M_PI * (i + .5) / b->sides; p[i] = (Dp){ c.x + b->h * cos(a), c.y + b->h * sin(a) }; } piece(b, p, b->sides); }
static void stroke_run(Brushwork *b, const Dp *in, int n, bool closed, int cap, int join, double miter) {
    Dp *p = malloc((size_t)(n + 1) * sizeof(Dp)); int k = 0;
    if (!p) return;
    for (int i = 0; i < n; i++) if (!k || hypot(in[i].x - p[k - 1].x, in[i].y - p[k - 1].y) > 1e-6) p[k++] = in[i];
    if (closed && k > 1 && hypot(p[0].x - p[k - 1].x, p[0].y - p[k - 1].y) < 1e-6) k--;
    if (k == 1) { if (cap == 0) piece_disc(b, p[0]); else if (cap == 1) { const double h = b->h; const Dp c = p[0], q[4] = { { c.x - h, c.y - h }, { c.x + h, c.y - h }, { c.x + h, c.y + h }, { c.x - h, c.y + h } }; piece(b, q, 4); } free(p); return; }
    const int segs = closed ? k : k - 1;
    for (int i = 0; i < segs; i++) {
        Dp a = p[i], c = p[(i + 1) % k]; const double len = hypot(c.x - a.x, c.y - a.y), ux = (c.x - a.x) / len * b->h, uy = (c.y - a.y) / len * b->h;
        const bool first = !closed && i == 0, last = !closed && i == segs - 1;
        if (cap == 1 && first) a.x -= ux, a.y -= uy;
        if (cap == 1 && last) c.x += ux, c.y += uy;
        const Dp q[4] = { { a.x - uy, a.y + ux }, { c.x - uy, c.y + ux }, { c.x + uy, c.y - ux }, { a.x + uy, a.y - ux } };
        piece(b, q, 4);
        if (cap == 0 && first) piece_disc(b, a);
        if (last) { if (cap == 0) piece_disc(b, c); continue; }
        if (join == 0) { piece_disc(b, c); continue; }
        const Dp e = p[(i + 2) % k]; const double l2 = hypot(e.x - c.x, e.y - c.y), vx = (e.x - c.x) / l2 * b->h, vy = (e.y - c.y) / l2 * b->h, side = ux * vy - uy * vx > 0 ? -1 : 1; // phía ngoài của góc
        const Dp m0 = { c.x - uy * side, c.y + ux * side }, m1 = { c.x - vy * side, c.y + vx * side }; const double mx = m0.x + m1.x - 2 * c.x, my = m0.y + m1.y - 2 * c.y, mm = mx * mx + my * my;
        if (join == 2 && mm > 1e-9 && 2 * b->h / sqrt(mm) <= miter) { const double t = 2 * b->h * b->h / mm; const Dp z[4] = { c, m0, { c.x + mx * t, c.y + my * t }, m1 }; piece(b, z, 4); }
        else { const Dp z[3] = { c, m0, m1 }; piece(b, z, 3); }
    }
    free(p);
}
static void stroke_dashed(Brushwork *b, const Dp *p, int n, bool closed, const Pen *k, double unit, double miter) {
    double left = k->runs[0] * unit; int at = 0; Path run = { 0 };
    path_put(&run, 6, p[0]);
    for (int i = 1; i < n + closed; i++) {
        const Dp a = p[i - 1], c = p[i % n]; const double len = hypot(c.x - a.x, c.y - a.y);
        for (double s = 0; s < len;) {
            const double go = MIN(left, len - s);
            s += go; left -= go;
            const Dp q = { a.x + (c.x - a.x) * s / len, a.y + (c.y - a.y) * s / len };
            path_put(&run, 2, q);
            if (left > 1e-9) continue;
            if (!(at & 1)) stroke_run(b, run.p, run.n, false, k->cap, k->join, miter);
            at = (at + 1) % k->run_n; left = MAX(k->runs[at] * unit, 1e-3); run.n = 0;
            path_put(&run, 6, q);
        }
    }
    if (!(at & 1) && run.n > 1) stroke_run(b, run.p, run.n, false, k->cap, k->join, miter);
    path_free(&run);
}
static void path_outline_region(DC *d, const Path *flat, const Pen *k, double ox, double oy, Rgn *out) { // vùng mà bút dày phủ
    Brushwork b = { .h = k->w / 2, .sides = MIN(MAX((int)(sqrt(k->w) * 5), 8), 64) };
    for (int i = 0; i < flat->n;) {
        int e = i + 1;
        while (e < flat->n && (flat->t[e] & 6) != 6) e++;
        Dp *q = malloc((size_t)(e - i) * sizeof(Dp));
        if (!q) break;
        for (int j = i; j < e; j++) q[j - i] = (Dp){ flat->p[j].x + ox + .5, flat->p[j].y + oy + .5 };
        const bool closed = flat->t[e - 1] & 1 && e - i > 1;
        if (k->run_n) stroke_dashed(&b, q, e - i, closed, k, k->geo && k->style != 7 ? k->w / 3 : 1, d->st.miter); else stroke_run(&b, q, e - i, closed, k->cap, k->join, d->st.miter);
        free(q);
        i = e;
    }
    edges_fill(&b.e, true, out);
}
static void path_stroke(DC *d, const Path *flat, int ox, int oy) {
    const Pen k = pen_get(d); const u8 rop = rop2_to_3(d->st.rop2);
    if (!k.on) return;
    if (k.w > 1) { Rgn g = { 0 }; path_outline_region(d, flat, &k, ox, oy, &g); fill_rgn(d, &g, &k.p, rop); rgn_free(&g); return; }
    Dp start = { 0, 0 };
    for (int i = 0; i < flat->n; i++) {
        const Dp p = flat->p[i];
        if ((flat->t[i] & 6) == 6) { start = p; d->dash = 0; continue; }
        const Dp a = i ? flat->p[i - 1] : start;
        thin_line(d, &k, fix_round(a.x) + ox, fix_round(a.y) + oy, fix_round(p.x) + ox, fix_round(p.y) + oy, rop);
        if (flat->t[i] & 1) thin_line(d, &k, fix_round(p.x) + ox, fix_round(p.y) + oy, fix_round(start.x) + ox, fix_round(start.y) + oy, rop);
    }
}
static Rect path_box(const Path *p, int ox, int oy, int reach) {
    if (!p->n) return (Rect){ 0 };
    double b[4] = { 1e9, 1e9, -1e9, -1e9 };
    for (int i = 0; i < p->n; i++) b[0] = MIN(b[0], p->p[i].x), b[1] = MIN(b[1], p->p[i].y), b[2] = MAX(b[2], p->p[i].x), b[3] = MAX(b[3], p->p[i].y);
    return (Rect){ fix_round(b[0]) + ox - reach, fix_round(b[1]) + oy - reach, fix_round(b[2]) + ox + reach + 1, fix_round(b[3]) + oy + reach + 1 };
}
static void path_draw(DC *d, const Path *p, bool fill, bool line) {
    if (!p->n || !dc_begin(d)) return;
    Path flat = { 0 };
    path_flat(p, &flat);
    if (fill) {
        Paint b; Rgn g = { 0 };
        paint_brush(d, d->st.brush, &b);
        if (b.kind) path_region(&flat, d->org.x, d->org.y, d->st.fill == 2, &g), fill_rgn(d, &g, &b, rop2_to_3(d->st.rop2));
        rgn_free(&g);
    }
    if (line) path_stroke(d, &flat, d->org.x, d->org.y);
    dc_done(d, path_box(&flat, d->org.x, d->org.y, line ? pen_reach(d) : 0), false);
    path_free(&flat);
}
// Khi đường dẫn đang mở, mọi hàm vẽ hình chỉ ghi vào đó. Hàm vẽ nào cũng dựng Path trước rồi mới vẽ hay ghi, trừ các hình đứng thẳng có đường nhanh.
static u64 path_emit(DC *d, Path *p, bool fill) {
    if (d->path_open) for (int i = 0; i < p->n; i++) path_put(&d->path, p->t[i], p->p[i]); else path_draw(d, p, fill, true);
    path_free(p);
    return 1;
}
static void path_from_cur(DC *d, Path *p) { // nét nối tiếp chỗ bút đang đứng; trong đường dẫn thì chỉ thêm điểm dời khi cần
    const Dp c = dpt(d, d->st.cur.x, d->st.cur.y); const Path *k = &d->path;
    if (d->path_open && k->n && !(k->t[k->n - 1] & 1) && fabs(k->p[k->n - 1].x - c.x) < 1e-6 && fabs(k->p[k->n - 1].y - c.y) < 1e-6) return;
    path_put(p, 6, c);
}

GDI(gdi32_MoveToEx) { DC *d = dc_get(arg(c, 0)); Pt *o = P(Pt, 3); if (!d) return 0; if (o) *o = d->st.cur; d->st.cur = (Pt){ I32(1), I32(2) }; if (d->path_open) path_put(&d->path, 6, dpt(d, d->st.cur.x, d->st.cur.y)); return 1; }
GDI(gdi32_GetCurrentPositionEx) { DC *d = dc_get(arg(c, 0)); if (!d) return 0; *P(Pt, 1) = d->st.cur; return 1; }
static u64 lines_to(DC *d, const Pt *in, int n) {
    Path p = { 0 };
    path_from_cur(d, &p);
    for (int i = 0; i < n; i++) path_put(&p, 2, dpt(d, in[i].x, in[i].y));
    d->st.cur = in[n - 1];
    return path_emit(d, &p, false);
}
GDI(gdi32_LineTo) { DC *d = dc_get(arg(c, 0)); return d ? lines_to(d, &(Pt){ I32(1), I32(2) }, 1) : 0; }
GDI(gdi32_PolylineTo) { DC *d = dc_get(arg(c, 0)); return d && I32(2) > 0 ? lines_to(d, P(Pt, 1), I32(2)) : 0; }
static void path_poly(const DC *d, Path *p, const Pt *in, int n, bool close) { for (int i = 0; i < n; i++) path_put(p, i ? 2 : 6, dpt(d, in[i].x, in[i].y)); if (close && n > 1) path_close(p); }
static u64 poly(Cpu *c, bool many, bool close) {
    DC *d = dc_get(arg(c, 0)); const Pt *in = P(Pt, 1); const i32 *cnt = P(i32, 2); const int one = I32(2), rings = many ? I32(3) : 1; Path p = { 0 };
    if (!d || !in || (!many && one < 2)) return 0;
    for (int i = 0; i < rings; i++) { const int n = many ? cnt[i] : one; if (n > 0) path_poly(d, &p, in, n, close); in += MAX(n, 0); }
    return path_emit(d, &p, close);
}
GDI(gdi32_Polyline) { return poly(c, false, false); }
GDI(gdi32_PolyPolyline) { return poly(c, true, false); }
GDI(gdi32_Polygon) { return poly(c, false, true); }
GDI(gdi32_PolyPolygon) { return poly(c, true, true); }
static u64 bezier(DC *d, const Pt *in, int n, bool from_cur) {
    Path p = { 0 };
    if (!d || !in || n < 3) return 0;
    if (from_cur) path_from_cur(d, &p); else path_put(&p, 6, dpt(d, in[0].x, in[0].y)), in++, n--;
    for (int i = 0; i + 2 < n; i += 3) path_curve(&p, dpt(d, in[i].x, in[i].y), dpt(d, in[i + 1].x, in[i + 1].y), dpt(d, in[i + 2].x, in[i + 2].y));
    if (from_cur) d->st.cur = in[n - 1];
    return path_emit(d, &p, false);
}
GDI(gdi32_PolyBezier) { return bezier(dc_get(arg(c, 0)), P(Pt, 1), I32(2), false); }
GDI(gdi32_PolyBezierTo) { return bezier(dc_get(arg(c, 0)), P(Pt, 1), I32(2), true); }
GDI(gdi32_PolyDraw) { // điểm kèm loại điểm, như GetPath trả về
    DC *d = dc_get(arg(c, 0)); const Pt *in = P(Pt, 1); const u8 *t = P(u8, 2); const int n = I32(3); Path p = { 0 };
    if (!d || !in || !t) return 0;
    if (n > 0 && t[0] != 6) path_from_cur(d, &p);
    for (int i = 0; i < n; i++) path_put(&p, t[i], dpt(d, in[i].x, in[i].y));
    if (n > 0) d->st.cur = in[n - 1];
    return path_emit(d, &p, false);
}
GDI(gdi32_CreatePolygonRgn) { int n = I32(1); u64 h = rgn_obj(); if (h && n > 2) poly_spans(P(Pt, 0), &n, 1, I32(2) == 2, rgn_of(h)); return h; }
GDI(gdi32_CreatePolyPolygonRgn) { u64 h = rgn_obj(); if (h) poly_spans(P(Pt, 0), P(i32, 1), I32(2), I32(3) == 2, rgn_of(h)); return h; }

// Cung của hình bầu dục tâm (cx, cy), góc tính theo toán học (ngược chiều kim đồng hồ, y hướng lên), mỗi mẩu không quá 90 độ
static void path_arc(Path *p, const DC *d, double cx, double cy, double rx, double ry, double a0, double a1, bool device) {
    const int n = MAX(1, (int)ceil(fabs(a1 - a0) / (M_PI / 2) - 1e-9)); const double step = (a1 - a0) / n, k = 4. / 3 * tan(step / 4);
    for (int i = 0; i < n; i++) {
        const double a = a0 + step * i, b = a + step, ca = cos(a), sa = sin(a), cb = cos(b), sb = sin(b);
        Dp q[3] = { { cx + rx * (ca - k * sa), cy - ry * (sa + k * ca) }, { cx + rx * (cb + k * sb), cy - ry * (sb - k * cb) }, { cx + rx * cb, cy - ry * sb } };
        if (!device) for (int j = 0; j < 3; j++) q[j] = dpt(d, q[j].x, q[j].y);
        path_curve(p, q[0], q[1], q[2]);
    }
}
static void path_box_shape(DC *d, Path *p, double l, double t, double r, double b, double ew, double eh) { // chữ nhật, bo góc, bầu dục. Toạ độ logic
    if (l > r) { const double k = l; l = r; r = k; }
    if (t > b) { const double k = t; t = b; b = k; }
    if (d->st.gmode != 2) { // viền nằm trong [l, r - 1], [t, b - 1]
        const double ux = 1 / MAX(scale_x(d), 1e-6), uy = 1 / MAX(scale_y(d), 1e-6);
        r -= ux; b -= uy;
    }
    const double rx = MIN(ew, r - l) / 2, ry = MIN(eh, b - t) / 2;
    if (rx <= 0 || ry <= 0) { path_put(p, 6, dpt(d, r, t)); path_put(p, 2, dpt(d, l, t)); path_put(p, 2, dpt(d, l, b)); path_put(p, 3, dpt(d, r, b)); return; }
    path_put(p, 6, dpt(d, r, t + ry));
    path_arc(p, d, r - rx, t + ry, rx, ry, 0, M_PI / 2, false);
    if (l + rx < r - rx) path_put(p, 2, dpt(d, l + rx, t));
    path_arc(p, d, l + rx, t + ry, rx, ry, M_PI / 2, M_PI, false);
    if (t + ry < b - ry) path_put(p, 2, dpt(d, l, b - ry));
    path_arc(p, d, l + rx, b - ry, rx, ry, M_PI, M_PI * 1.5, false);
    if (l + rx < r - rx) path_put(p, 2, dpt(d, r - rx, b));
    path_arc(p, d, r - rx, b - ry, rx, ry, M_PI * 1.5, M_PI * 2, false);
    path_close(p);
}
static int ellipse_inset(int row, int w, int h) {
    double ratio = (w - 1.) / (h - 1.);
    double span = sqrt(row * (h - 1. - row) * ratio * ratio + (w % 2 ? 0 : .25));
    int inset = (int)ceil((w - 1) * .5 - span);
    return MAX(0, inset);
}
// Đứng thẳng: vành ngoài bằng bút, ruột bằng cọ, từng hàng một.
static u64 round_shape(DC *d, Rect r, int ew, int eh) {
    const Pen pen = pen_get(d); const int w = fix_round(pen.w); const bool line = pen.on;
    Paint brush;
    if (!dc_begin(d)) return 1;
    paint_brush(d, d->st.brush, &brush);
    const u8 rop = rop2_to_3(d->st.rop2);
    const int k = line ? w : 0, out = line && pen.style != 6 ? (w - 1) / 2 : 0;
    r = (Rect){ r.l - out, r.t - out, r.r + out, r.b + out };
    const int W = r.r - r.l, H = r.b - r.t;
    if (W <= 0 || H <= 0) return 1;
    const double rx = MIN(ew + 2 * out, W) / 2., ry = MIN(eh + 2 * out, H) / 2.;
    if (rx <= 0 || ry <= 0) {
        const Rect in = { r.l + k, r.t + k, r.r - k, r.b - k };
        if (rect_empty(in)) fill_at(d, r, &pen.p, rop);
        else {
            if (line) { const Rect e[4] = { { r.l, r.t, r.r, in.t }, { r.l, in.b, r.r, r.b }, { r.l, in.t, in.l, in.b }, { in.r, in.t, r.r, in.b } }; for (int i = 0; i < 4; i++) fill_at(d, e[i], &pen.p, rop); }
            if (brush.kind) fill_at(d, in, &brush, rop);
        }
        dc_done(d, r, false);
        return 1;
    }
    // Bút một điểm đi qua tâm các điểm biên. Khi viền thoải, nối tới hàng kế để không đứt nét.
    bool thin = k == 1 && ew == W && eh == H && W > 2 && H > 2;
    for (int y = 0; y < H; y++) {
        int a, a2;
        const bool in = y >= k && y < H - k;
        if (thin) {
            int row = MIN(y, H - 1 - y);
            a = ellipse_inset(row, W, H);
            int outer = row ? ellipse_inset(row - 1, W, H) : W;
            a2 = MAX(a + 1, outer);
        } else {
            a = round_inset(y, H, rx, ry);
            a2 = in ? k + round_inset(y - k, H - 2 * k, MAX(rx - k, 0), MAX(ry - k, 0)) : W - a;
        }
        int b = W - a, b2 = in ? W - a2 : b;
        if (a2 > b2) a2 = b2 = b;
        if (line) { fill_at(d, (Rect){ r.l + a, r.t + y, r.l + MAX(a2, a), r.t + y + 1 }, &pen.p, rop); if (b2 < b) fill_at(d, (Rect){ r.l + b2, r.t + y, r.l + b, r.t + y + 1 }, &pen.p, rop); }
        if (in && brush.kind) fill_at(d, (Rect){ r.l + a2, r.t + y, r.l + b2, r.t + y + 1 }, &brush, rop);
    }
    dc_done(d, r, false);
    return 1;
}
static u64 box_shape(Cpu *c, int kind) { // 0 chữ nhật, 1 bo góc, 2 bầu dục
    DC *d = dc_get(arg(c, 0));
    if (!d) return 0;
    const int l = I32(1), t = I32(2), r = I32(3), b = I32(4), ew = kind == 1 ? abs(I32(5)) : kind == 2 ? abs(r - l) : 0, eh = kind == 1 ? abs(I32(6)) : kind == 2 ? abs(b - t) : 0;
    if (!d->path_open && !d->st.turned && !pen_get(d).run_n) {
        dc_begin(d); // org phải đúng trước khi đổi toạ độ
        Rect k = srect(d, l, t, r, b);
        if (d->st.gmode == 2) k.r++, k.b++;
        return round_shape(d, k, kind == 2 ? k.r - k.l : fix_round(ew * scale_x(d)), kind == 2 ? k.b - k.t : fix_round(eh * scale_y(d)));
    }
    Path p = { 0 };
    path_box_shape(d, &p, l, t, r, b, ew, eh);
    return path_emit(d, &p, true);
}
GDI(gdi32_Rectangle) { return box_shape(c, 0); }
GDI(gdi32_RoundRect) { return box_shape(c, 1); }
GDI(gdi32_Ellipse) { return box_shape(c, 2); }

static u64 arc(Cpu *c, int kind) { // 0 cung, 1 dây cung, 2 quạt, 3 ArcTo
    DC *d = dc_get(arg(c, 0));
    if (!d) return 0;
    double l = MIN(I32(1), I32(3)), t = MIN(I32(2), I32(4)), r = MAX(I32(1), I32(3)), b = MAX(I32(2), I32(4));
    if (d->st.gmode != 2) r -= 1 / MAX(scale_x(d), 1e-6), b -= 1 / MAX(scale_y(d), 1e-6);
    const double cx = (l + r) / 2, cy = (t + b) / 2, rx = (r - l) / 2, ry = (b - t) / 2;
    if (rx <= 0 || ry <= 0) return 1;
    const bool cw = d->st.cw && d->st.gmode == 2;
    double a0 = atan2(-(I32(6) - cy) / ry, (I32(5) - cx) / rx), a1 = atan2(-(I32(8) - cy) / ry, (I32(7) - cx) / rx);
    if (cw ? a1 >= a0 : a1 <= a0) a1 += cw ? -2 * M_PI : 2 * M_PI;
    Path p = { 0 }; const Dp s = { cx + rx * cos(a0), cy - ry * sin(a0) };
    if (kind == 3) { path_from_cur(d, &p); path_put(&p, 2, dpt(d, s.x, s.y)); } else path_put(&p, 6, dpt(d, s.x, s.y));
    path_arc(&p, d, cx, cy, rx, ry, a0, a1, false);
    if (kind == 2) path_put(&p, 2, dpt(d, cx, cy));
    if (kind == 1 || kind == 2) path_close(&p);
    if (kind == 3) d->st.cur = (Pt){ fix_round(cx + rx * cos(a1)), fix_round(cy - ry * sin(a1)) };
    return path_emit(d, &p, kind == 1 || kind == 2);
}
GDI(gdi32_Arc) { return arc(c, 0); }
GDI(gdi32_Chord) { return arc(c, 1); }
GDI(gdi32_Pie) { return arc(c, 2); }
GDI(gdi32_ArcTo) { return arc(c, 3); }
static u64 angle_arc(DC *d, double x, double y, double r, double from, double sweep) { // góc tính bằng độ, ngược chiều kim đồng hồ
    const double a0 = from * M_PI / 180, a1 = a0 + sweep * M_PI / 180;
    Path p = { 0 };
    path_from_cur(d, &p);
    path_put(&p, 2, dpt(d, x + r * cos(a0), y - r * sin(a0)));
    path_arc(&p, d, x, y, r, r, a0, a1, false);
    d->st.cur = (Pt){ fix_round(x + r * cos(a1)), fix_round(y - r * sin(a1)) };
    return path_emit(d, &p, false);
}
GDI(gdi32_AngleArc) { DC *d = dc_get(arg(c, 0)); return d ? angle_arc(d, I32(1), I32(2), U32(3), *(const float *)(arg_home(c) + 4), *(const float *)(arg_home(c) + 5)) : 0; } // hai góc là số thực 32 bit
GDI(gdi32_SetArcDirection) { DC *d = dc_get(arg(c, 0)); if (!d || U32(1) < 1 || U32(1) > 2) return 0; const u64 old = d->st.cw ? 2 : 1; d->st.cw = U32(1) == 2; return old; }
GDI(gdi32_GetArcDirection) { DC *d = dc_get(arg(c, 0)); return d ? (d->st.cw ? 2 : 1) : 0; }
GDI(gdi32_SetMiterLimit) { DC *d = dc_get(arg(c, 0)); if (!d) return 0; if (P(float, 2)) *P(float, 2) = d->st.miter; d->st.miter = MAX(argf(c, 1), 1); return 1; }
GDI(gdi32_GetMiterLimit) { DC *d = dc_get(arg(c, 0)); if (!d) return 0; *P(float, 1) = d->st.miter; return 1; }

// ---- API của đường dẫn ----
#define PATH_API(name, ...) API(gdi32_##name) { gui_lock(); DC *d = dc_get(arg(c, 0)); u64 r = 0; u32 err = !d ? 6 : 0; if (d) { __VA_ARGS__ } gui_unlock(); if (err) set_err(c, err); return r; }
#define PATH_READY if (!d->path_ready) err = 1003; /* ERROR_CAN_NOT_COMPLETE */ else
PATH_API(BeginPath, { d->path.n = 0; d->path_open = true; d->path_ready = false; r = 1; })
PATH_API(EndPath, { if (!d->path_open) err = 1003; else d->path_open = false, d->path_ready = true, r = 1; })
PATH_API(AbortPath, { d->path.n = 0; d->path_open = d->path_ready = false; r = 1; })
PATH_API(CloseFigure, { if (!d->path_open) err = 1003; else path_close(&d->path), r = 1; })
static u64 path_use(DC *d, bool fill, bool line) { d->path_ready = false; path_draw(d, &d->path, fill, line); d->path.n = 0; return 1; }
PATH_API(FillPath, { PATH_READY r = path_use(d, true, false); })
PATH_API(StrokePath, { PATH_READY r = path_use(d, false, true); })
PATH_API(StrokeAndFillPath, { PATH_READY r = path_use(d, true, true); })
PATH_API(FlattenPath, { PATH_READY { Path f = { 0 }; path_flat(&d->path, &f); path_free(&d->path); d->path = f; r = 1; } })
PATH_API(WidenPath, { PATH_READY { // viền của vùng bút phủ, ghi lại thành các ô chữ nhật
    Path f = { 0 }; Rgn g = { 0 }; const Pen k = pen_get(d);
    path_flat(&d->path, &f); path_outline_region(d, &f, &k, 0, 0, &g); d->path.n = 0;
    for (int i = 0; i < g.n; i++) { const Rect q = g.r[i]; path_put(&d->path, 6, (Dp){ q.l, q.t }); path_put(&d->path, 2, (Dp){ q.r, q.t }); path_put(&d->path, 2, (Dp){ q.r, q.b }); path_put(&d->path, 3, (Dp){ q.l, q.b }); }
    path_free(&f); rgn_free(&g); r = 1;
} })
static void path_to_rgn(DC *d, Rgn *g) { Path f = { 0 }; path_flat(&d->path, &f); path_region(&f, 0, 0, d->st.fill == 2, g); path_free(&f); d->path.n = 0; d->path_ready = false; }
PATH_API(PathToRegion, { PATH_READY { r = rgn_obj(); if (r) path_to_rgn(d, rgn_of(r)); } })
PATH_API(SelectClipPath, { PATH_READY { Rgn g = { 0 }; path_to_rgn(d, &g); r = ext_clip(d, &g, I32(1)) != 0; rgn_free(&g); } })
API(gdi32_GetPath) {
    gui_lock();
    DC *d = dc_get(arg(c, 0)); Pt *p = P(Pt, 1); u8 *t = P(u8, 2); int r = -1;
    if (d && d->path_ready) {
        r = d->path.n;
        if (I32(3)) { if (I32(3) < r) r = -1; else for (int i = 0; i < r; i++) { Dp q = { 0 }; log_d(&d->st, d->path.p[i].x, d->path.p[i].y, &q); p[i] = (Pt){ fix_round(q.x), fix_round(q.y) }; t[i] = d->path.t[i]; } }
    }
    gui_unlock();
    if (r < 0) set_err(c, 1003);
    return (u32)r;
}

GDI(gdi32_SetPixel) {
    DC *d = dc_get(arg(c, 0));
    if (!dc_begin(d)) return 0xffffffffu;
    const Pt at = spt(d, I32(1), I32(2));
    int i = 0;
    while (i < d->eff.n && !rect_has(d->eff.r[i], at.x, at.y)) i++;
    if (i == d->eff.n) return 0xffffffffu;
    const Rect r = { at.x, at.y, at.x + 1, at.y + 1 };
    Paint p = paint_solid(pix_of(d, U32(3)));
    fill_at(d, r, &p, 0xf0);
    dc_done(d, r, false);
    return U32(3);
}
API(gdi32_SetPixelV) { return gdi32_SetPixel(c) != 0xffffffffu; }
GDI(gdi32_GetPixel) {
    DC *d = dc_get(arg(c, 0));
    if (!dc_begin(d)) return 0xffffffffu;
    const Pt at = spt(d, I32(1), I32(2)); const int x = at.x, y = at.y;
    for (int i = 0; i < d->eff.n; i++) if (rect_has(d->eff.r[i], x, y)) { u32 v; row_load(d->s, x, y, 1, &v, NULL); return rgb_pix(v & 0xffffff); }
    return 0xffffffffu;
}
static u64 region_paint(DC *d, u64 hrgn, u64 brush, u8 rop) {
    Rgn *g = rgn_of(hrgn), t = { 0 };
    if (!d || !g) return 0;
    if (!dc_begin(d)) return 1;
    Paint p = paint_solid(0);
    if (rop == 0xf0) paint_brush(d, brush, &p);
    if (d->st.map == 1 && !d->st.world) { rgn_copy(&t, g); rgn_offset(&t, sx(d, 0), sy(d, 0)); }
    else for (int i = 0; i < g->n; i++) { // co giãn có thể làm các ô chạm nhau hoặc đổi thứ tự
        const Rect r = g->r[i]; const Pt k[4] = { spt(d, r.l, r.t), spt(d, r.r, r.t), spt(d, r.r, r.b), spt(d, r.l, r.b) }; const int four = 4; Rgn one = { 0 };
        poly_spans(k, &four, 1, true, &one); rgn_or(&t, &one); rgn_free(&one);
    }
    if (p.kind) fill_rgn(d, &t, &p, rop), dc_done(d, rgn_box(&t), false);
    rgn_free(&t);
    return 1;
}
GDI(gdi32_FillRgn) { return region_paint(dc_get(arg(c, 0)), arg(c, 1), arg(c, 2), 0xf0); }
GDI(gdi32_PaintRgn) { DC *d = dc_get(arg(c, 0)); return d ? region_paint(d, arg(c, 1), d->st.brush, 0xf0) : 0; }
GDI(gdi32_InvertRgn) { return region_paint(dc_get(arg(c, 0)), arg(c, 1), 0, 0x55); }
GDI(gdi32_FrameRgn) { // (dc, vùng, cọ, dày ngang, dày dọc): vùng trừ đi phần giao của nó dời về bốn phía
    DC *d = dc_get(arg(c, 0)); const Rgn *g = rgn_of(arg(c, 1)); const int w = abs(I32(3)), h = abs(I32(4)); Rgn in = { 0 }, t = { 0 }, shift = { 0 };
    if (!d || !g || !w || !h) return 0;
    if (!dc_begin(d)) return 1;
    rgn_copy(&in, g);
    for (int k = 0; k < 4; k++) { rgn_copy(&shift, g); rgn_offset(&shift, k == 0 ? w : k == 1 ? -w : 0, k == 2 ? h : k == 3 ? -h : 0); rgn_and(&in, &shift); }
    rgn_copy(&t, g); rgn_sub(&t, &in); rgn_offset(&t, sx(d, 0), sy(d, 0));
    Paint p;
    paint_brush(d, arg(c, 2), &p);
    if (p.kind) fill_rgn(d, &t, &p, 0xf0), dc_done(d, rgn_box(&t), false);
    rgn_free(&in); rgn_free(&t); rgn_free(&shift);
    return 1;
}
API(gdi32_LineDDA) { // gọi về cho từng điểm, trừ điểm cuối
    int x = I32(0), y = I32(1); const int x1 = I32(2), y1 = I32(3), dx = abs(x1 - x), dy = -abs(y1 - y), ix = x < x1 ? 1 : -1, iy = y < y1 ? 1 : -1; int e = dx + dy; const u64 fn = arg(c, 4), lp = arg(c, 5);
    if (!fn) return 0;
    while (x != x1 || y != y1) { gcall(fn, 3, (u64)(u32)x, (u64)(u32)y, lp); const int e2 = 2 * e; if (e2 >= dy) e += dy, x += ix; if (e2 <= dx) e += dx, y += iy; }
    return 1;
}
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
    const Pt from = spt(d, I32(1), I32(2)); const int x = from.x, y = from.y, W = d->s->w, H = d->s->h;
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
        for (int j = 0; j < 3; j++) { if (m[i * 3 + (u32)j] >= nv) return 0; k[j] = v + m[i * 3 + (u32)j]; p[j] = spt(d, k[j]->x, k[j]->y); }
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
static Font *dc_font(DC *d) {
    const double x = d->st.turned || plain_map(d) ? 1 : scale_x(d), y = d->st.turned || plain_map(d) ? 1 : scale_y(d);
    if (d->font && d->font_obj == (u32)d->st.font && d->font_gen == font_gen && !d->st.turned && font_same_key(d->font, x, y)) return d->font;
    const Obj *o = obj_typed(d->st.font, T_FONT);
    if (!o) o = obj_typed(stock[13], T_FONT);
    double turn[4]; const State *s = &d->st;
    if (s->turned) { // hệ của phông có y hướng lên
        const double px = s->map == 1 ? 1 : (double)s->ve.x / (s->we.x ? s->we.x : 1), py = s->map == 1 ? 1 : (double)s->ve.y / (s->we.y ? s->we.y : 1);
        turn[0] = s->m[0] * px; turn[1] = -s->m[1] * py; turn[2] = -s->m[2] * px; turn[3] = s->m[3] * py;
    }
    d->font = font_open(&o->font, x, y, s->turned ? turn : NULL);
    d->font_obj = (u32)d->st.font; d->font_gen = font_gen;
    return d->font;
}
// Đơn vị của mọi bề rộng bên dưới: điểm ảnh của DC khi không xoay, đơn vị logic khi DC có phép xoay.
static double text_unit(const DC *d) { return d->st.turned || plain_map(d) ? 1 : scale_x(d); }
static u32 char_at(const u16 *s, int n, int i) { return s[i] >= 0xd800 && s[i] < 0xdc00 && i + 1 < n && s[i + 1] >= 0xdc00 && s[i + 1] < 0xe000 ? 0x10000 + ((u32)(s[i] & 0x3ff) << 10) + (s[i + 1] & 0x3ff) : s[i]; }
// Dấu tiếng Việt tổ hợp (a rồi dấu sắc rời) gộp thành chữ dựng sẵn. Trả về 0 nếu không gộp được.
static u16 compose(u16 a, u16 mark) {
    static const struct { u16 mark; const __CHAR16_TYPE__ *from, *to; } k[] = {
        { 0x300, u"AEIOUYaeiouyÂÊÔĂƠƯâêôăơưNn", u"ÀÈÌÒÙỲàèìòùỳẦỀỒẰỜỪầềồằờừǸǹ" }, { 0x301, u"AEIOUYaeiouyÂÊÔĂƠƯâêôăơư", u"ÁÉÍÓÚÝáéíóúýẤẾỐẮỚỨấếốắớứ" },
        { 0x303, u"AEIOUYaeiouyÂÊÔĂƠƯâêôăơưNn", u"ÃẼĨÕŨỸãẽĩõũỹẪỄỖẴỠỮẫễỗẵỡữÑñ" }, { 0x309, u"AEIOUYaeiouyÂÊÔĂƠƯâêôăơư", u"ẢẺỈỎỦỶảẻỉỏủỷẨỂỔẲỞỬẩểổẳởử" },
        { 0x323, u"AEIOUYaeiouyÂÊÔĂƠƯâêôăơư", u"ẠẸỊỌỤỴạẹịọụỵẬỆỘẶỢỰậệộặợự" }, { 0x302, u"AEOaeoẠẸỌạẹọ", u"ÂÊÔâêôẬỆỘậệộ" }, { 0x306, u"AaẠạ", u"ĂăẶặ" }, { 0x31b, u"OUou", u"ƠƯơư" }, { 0x308, u"AEIOUYaeiouy", u"ÄËÏÖÜŸäëïöüÿ" } };
    if (mark < 0x300 || mark > 0x323) return 0;
    for (size_t i = 0; i < sizeof(k) / sizeof(*k); i++) if (k[i].mark == mark) for (int j = 0; k[i].from[j]; j++) if (k[i].from[j] == a) return k[i].to[j];
    return 0;
}
typedef struct { const Glyph *g; int adv; } Spot; // một ô cho mỗi đơn vị UTF-16; nửa sau của cặp thay thế và dấu đã gộp có bề rộng 0
static int layout(DC *d, Font *f, const u16 *s, int n, bool gids, const i32 *dx, int step, Spot *o) {
    const double unit = text_unit(d); const int extra = (int)lround(d->st.extra * unit); int w = 0, spaces = d->st.spaces; double spread = d->st.spaces > 0 ? d->st.spread * unit : 0, at = 0;
    const int start = f->height; (void)start;
    for (int i = 0; i < n; i++) {
        u32 ch = gids ? s[i] : char_at(s, n, i); int skip = !gids && ch > 0xffff;
        if (!gids && i + 1 < n && s[i + 1] >= 0x300 && s[i + 1] <= 0x323 && !skip) { u16 k = compose(s[i], s[i + 1]); if (k) { ch = k; skip = 1; if (i + 2 < n && (k = compose((u16)ch, s[i + 2]))) ch = k, skip = 2; } }
        const Glyph *g = gids ? font_gid(f, ch) : font_char(f, ch); int adv = g->adv + (g->adv ? extra : 0);
        if (dx) { const int before = (int)lround(at * unit); at += dx[i * step]; adv = (int)lround(at * unit) - before; }
        else if (spaces > 0 && ch == ' ') { const int add = (int)lround(spread / spaces); adv += add; spread -= add; spaces--; }
        if (o) o[i] = (Spot){ g, adv };
        w += adv;
        for (int k = 0; k < skip; k++) { int a = 0; i++; if (dx) { const int before = (int)lround(at * unit); at += dx[i * step]; a = (int)lround(at * unit) - before; } if (o) o[i] = (Spot){ &no_glyph, a }; w += a; }
    }
    return w;
}

HOT static void blend_cover(u32 *restrict d, const u8 *restrict a, int n, u32 pix) {
    const u32 rb = pix & 0xff00ff, g = pix >> 8 & 0xff;
    for (int i = 0; i < n; i++) {
        const u32 k = a[i] + (a[i] >> 7), D = d[i], q = 256 - k; // 0..256
        d[i] = (((rb * k + (D & 0xff00ff) * q) >> 8) & 0xff00ff) | (((g * k + (D >> 8 & 0xff) * q) >> 8) & 0xff) << 8;
    }
}
static u8 cover_dark[256], cover_light[256]; // chữ tối trên nền sáng trông mảnh hơn thật nên được tăng độ phủ ở khoảng giữa
static void glyph_draw(DC *d, int x, int y, const Glyph *g, u32 pix, bool aa) { // (x, y): gốc chữ trên đường chân, toạ độ mặt ảnh
    if (!g->w) return;
    if (!cover_dark[255]) for (int i = 0; i < 256; i++) cover_dark[i] = (u8)lround(pow(i / 255., .78) * 255), cover_light[i] = (u8)lround(pow(i / 255., .92) * 255);
    const u32 lum = (pix >> 16 & 255) * 3 + (pix >> 8 & 255) * 6 + (pix & 255); const u8 *lut = lum < 1280 ? cover_dark : cover_light;
    const Rect box = { x + g->l, y - g->t, x + g->l + g->w, y - g->t + g->h };
    static u8 line[MAXW];
    aa = aa && d->s->bpp > 8;
    for (int i = 0; i < d->eff.n; i++) {
        const Rect r = rect_and(d->eff.r[i], box); const int n = MIN(r.r - r.l, (int)MAXW);
        if (d->eff.r[i].t >= box.b) break;
        if (rect_empty(r)) continue;
        for (int Y = r.t; Y < r.b; Y++) {
            const u8 *a = g->px + (size_t)(Y - box.t) * g->w + (r.l - box.l);
            for (int k = 0; k < n; k++) line[k] = aa ? lut[a[k]] : a[k] >= 128 ? 255 : 0;
            if (d->s->fmt == F32) { blend_cover((u32 *)(void *)surf_row(d->s, Y) + r.l, line, n, pix); continue; }
            row_load(d->s, r.l, Y, n, row_a, NULL);
            blend_cover(row_a, line, n, pix);
            row_store(d->s, r.l, Y, n, row_a);
        }
    }
}
static void glyph_path(DC *d, const Font *f, const Glyph *g, double x, double y) { // (x, y) toạ độ thiết bị
    if (!g->face) return;
    Outline o = { 0 }; Dp at = { 0, 0 };
    font_shape(f, (FontFace *)(uintptr_t)g->face, g->gid, false, 1, &o);
#define AT(k) ((Dp){ x + s->x[k], y - s->y[k] })
    for (int i = 0; i < o.n; i++) {
        const Seg *s = &o.s[i]; const Dp e = AT(0);
        if (s->op == 0) { if (d->path.n) path_close(&d->path); path_put(&d->path, 6, e); }
        else if (s->op == 1) path_put(&d->path, 2, e);
        else if (s->op == 3) path_curve(&d->path, AT(1), AT(2), e);
        else { const Dp q = AT(1); path_curve(&d->path, (Dp){ at.x + (q.x - at.x) * 2 / 3, at.y + (q.y - at.y) * 2 / 3 }, (Dp){ e.x + (q.x - e.x) * 2 / 3, e.y + (q.y - e.y) * 2 / 3 }, e); }
        at = e;
    }
#undef AT
    if (o.n) path_close(&d->path);
    free(o.s);
}
static Spot spot_fix[512];
static Spot *spots(int n) { return n <= 512 ? spot_fix : malloc((size_t)n * sizeof(Spot)); }
static void spots_free(Spot *p) { if (p != spot_fix) free(p); }
static void fill_poly(DC *d, const Pt k[4], const Paint *p, u8 rop) { Rgn g = { 0 }; const int four = 4; poly_spans(k, &four, 1, true, &g); fill_rgn(d, &g, p, rop); rgn_free(&g); }

// Một dòng chữ, (x, y) là góc trên trái theo toạ độ mặt ảnh, chưa kể xoay. Trả về bề rộng.
static int draw_run(DC *d, double x, double y, const Font *f, const Spot *s, int n, bool back) {
    const u32 pix = pix_of(d, d->st.text); const Paint ink = paint_solid(pix); int w = 0;
    for (int i = 0; i < n; i++) w += s[i].adv;
    const double ux = f->turn[0], uy = -f->turn[1], vx = -f->turn[2], vy = f->turn[3]; // hướng chữ chạy và hướng xuống, theo điểm ảnh
#define BAR(a0, b0, a1, b1, paint) do { /* dải nằm dọc theo dòng: từ a0 tới a1 theo hướng chữ, từ b0 tới b1 theo hướng xuống */ \
        if (!f->turned) fill_at(d, (Rect){ fix_round(x) + (a0), fix_round(y) + (b0), fix_round(x) + (a1), fix_round(y) + (b1) }, paint, 0xf0); \
        else { const double q[4][2] = { { a0, b0 }, { a1, b0 }, { a1, b1 }, { a0, b1 } }; Pt k[4]; for (int j = 0; j < 4; j++) k[j] = (Pt){ fix_round(x + q[j][0] * ux + q[j][1] * vx), fix_round(y + q[j][0] * uy + q[j][1] * vy) }; fill_poly(d, k, paint, 0xf0); } } while (0)
    if (back) { const Paint b = paint_solid(pix_of(d, d->st.bk)); BAR(0, 0, w, f->height, &b); }
    double px = x + f->ascent * vx, py = y + f->ascent * vy;
    for (int i = 0; i < n; i++) { if (s[i].g->w) glyph_draw(d, fix_round(px), fix_round(py), s[i].g, pix, f->aa); px += s[i].adv * ux; py += s[i].adv * uy; }
    if (f->lf.underline) BAR(0, f->under_y, w, f->under_y + f->under_h, &ink);
    if (f->lf.strike) BAR(0, f->strike_y, w, f->strike_y + f->strike_h, &ink);
#undef BAR
    return w;
}
static u64 text_out(DC *d, int x, int y, u32 opt, const Rect *rc, const u16 *s, int n, const i32 *dx) {
    if (!d || (n > 0 && !s)) return 0;
    fonts_trim();
    Font *f = dc_font(d); n = MAX(n, 0);
    Spot *o = spots(n);
    if (!o) return 0;
    const int w = layout(d, f, s, n, opt & 0x10, dx, opt & 0x2000 ? 2 : 1, o);
    if (d->st.align & 1) x = d->st.cur.x, y = d->st.cur.y;
    const Dp at = dpt(d, x, y); const int h = d->st.align & 6, v = d->st.align & 24;
    double X = at.x, Y = at.y, along = h == 6 ? -w / 2 : h == 2 ? -w : 0, down = v == 24 ? -f->ascent : v == 8 ? -f->height : 0;
    if (!f->turned) X += along, Y += down;
    else X += along * f->turn[0] - down * f->turn[2], Y += -along * f->turn[1] + down * f->turn[3];
    if (d->path_open) {
        double px = X - f->ascent * f->turn[2], py = Y + f->ascent * f->turn[3];
        if (!f->turned) px = X, py = Y + f->ascent;
        for (int i = 0; i < n; i++) { glyph_path(d, f, o[i].g, px, py); px += o[i].adv * (f->turned ? f->turn[0] : 1); py -= f->turned ? o[i].adv * f->turn[1] : 0; }
    } else if (dc_begin(d)) {
        Rgn old = { 0 }; const double sX = X + d->org.x, sY = Y + d->org.y;
        Rect box = { (int)sX, (int)sY, (int)sX + w + 1, (int)sY + f->height + 1 };
        if (f->turned) { const int far = (int)((w + f->height) * MAX(hypot(f->turn[0], f->turn[1]), hypot(f->turn[2], f->turn[3]))) + 2; box = (Rect){ (int)sX - far, (int)sY - far, (int)sX + far, (int)sY + far }; }
        const bool clip = rc && opt & 4;
        if (rc && opt & 6) {
            const Rect r = srect(d, rc->l, rc->t, rc->r, rc->b);
            if (opt & 2) { const Paint b = paint_solid(pix_of(d, d->st.bk)); fill_at(d, r, &b, 0xf0); box = rect_or(box, r); }
            if (clip) { rgn_copy(&old, &d->eff); rgn_and_rect(&d->eff, r); }
        }
        if (n > 0) draw_run(d, sX, sY, f, o, n, d->st.bkmode == 2 && !(opt & 2 && rc));
        if (clip) { rgn_free(&d->eff); d->eff = old; }
        dc_done(d, box, false);
    }
    spots_free(o);
    if (d->st.align & 1 && h != 6) d->st.cur.x += fix_round((h == 2 ? -w : w) / text_unit(d));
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
    if (U32(3) & 0x10) return text_out(dc_get(arg(c, 0)), I32(1), I32(2), U32(3), P(Rect, 4), P(u16, 5), I32(6), P(i32, 7)); // số hình thì cả hai bản đều là u16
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
        text_out(dc_get(arg(c, 0)), v[0], v[1], (u32)v[6], (const Rect *)(v + 7), w.p, w.n, w.n == v[2] ? dx : NULL);
        widen_free(&w);
    }
    return 1;
}
GDI(gdi32_PolyTextOutA) { return poly_text(c, false); }
GDI(gdi32_PolyTextOutW) { return poly_text(c, true); }
GDI(gdi32_SetTextJustification) { DC *d = dc_get(arg(c, 0)); if (!d) return 0; d->st.spread = I32(1); d->st.spaces = I32(1) ? I32(2) : 0; return 1; }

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
static int text_width(DC *d, const u16 *s, int n) { return layout(d, dc_font(d), s, n, false, NULL, 1, NULL); } // điểm ảnh
static Pt text_size(DC *d, const u16 *s, int n, bool gids) { // đơn vị logic
    const Font *f = dc_font(d); const int w = layout(d, dc_font(d), s, n, gids, NULL, 1, NULL);
    if (d->st.turned || plain_map(d)) return (Pt){ w, f->height };
    return (Pt){ fix_round(w / scale_x(d)), fix_round(f->height / scale_y(d)) };
}
Pt gdi_text_size(u64 h, const u16 *s, int n) {
    gui_lock();
    DC *d = dc_get(h);
    Pt p = d ? text_size(d, s, n < 0 ? (int)wlen(s) : n, false) : (Pt){ 0, 16 };
    gui_unlock();
    return p;
}
static DC *ruler(u64 font) { // DC nhớ chỉ để đo chữ
    static u32 h;
    DC *d = dc_get(h);
    if (!d && (d = dc_new(true))) h = d->h;
    if (d) d->st.font = obj_typed(font, T_FONT) ? font : stock[13];
    return d;
}
FontInfo gdi_font_info(u64 font) {
    gui_lock();
    stock_init();
    DC *d = ruler(font); FontInfo o = { 16, 13, 8 };
    if (d) { const Font *f = dc_font(d); o = (FontInfo){ f->height, f->ascent, f->ave }; }
    gui_unlock();
    return o;
}
int gdi_measure(u64 font, const u16 *s, int n, int *adv) { // bề rộng của chuỗi; adv: từng đơn vị UTF-16
    gui_lock();
    stock_init();
    if (n < 0) n = (int)wlen(s);
    DC *d = ruler(font); int w = 0;
    Spot *o = d && adv ? spots(n) : NULL;
    if (d) w = layout(d, dc_font(d), s, n, false, NULL, 1, o);
    for (int i = 0; o && i < n; i++) adv[i] = o[i].adv;
    if (o) spots_free(o);
    gui_unlock();
    return w;
}

// ---- DrawText ----
enum { DT_CENTER = 1, DT_RIGHT = 2, DT_VCENTER = 4, DT_BOTTOM = 8, DT_WORDBREAK = 16, DT_SINGLELINE = 32, DT_EXPANDTABS = 64, DT_TABSTOP = 128, DT_NOCLIP = 0x100, DT_EXTERNALLEADING = 0x200, DT_CALCRECT = 0x400,
       DT_NOPREFIX = 0x800, DT_EDITCONTROL = 0x2000, DT_PATH_ELLIPSIS = 0x4000, DT_END_ELLIPSIS = 0x8000, DT_MODIFYSTRING = 0x10000, DT_WORD_ELLIPSIS = 0x40000, DT_HIDEPREFIX = 0x100000, DT_PREFIXONLY = 0x200000 };
typedef struct { DC *d; Font *f; int tab; } TextPen;
static int tabbed_width(const TextPen *t, const u16 *s, int n) {
    int w = 0;
    for (int i = 0; i < n;) {
        if (s[i] == '\t' && t->tab > 0) { w = (w / t->tab + 1) * t->tab; i++; continue; }
        int e = i;
        while (e < n && !(s[e] == '\t' && t->tab > 0)) e++;
        w += text_width(t->d, s + i, e - i);
        i = e;
    }
    return w;
}
static int draw_tabbed(const TextPen *t, int X, int Y, const u16 *s, int n, bool back) {
    int w = 0;
    for (int i = 0; i < n;) {
        int e = i;
        if (s[i] == '\t' && t->tab > 0) { const int to = (w / t->tab + 1) * t->tab; if (back) { const Paint b = paint_solid(pix_of(t->d, t->d->st.bk)); fill_at(t->d, (Rect){ X + w, Y, X + to, Y + t->f->height }, &b, 0xf0); } w = to; i++; continue; }
        while (e < n && !(s[e] == '\t' && t->tab > 0)) e++;
        Spot *o = spots(e - i);
        if (!o) return w;
        layout(t->d, t->f, s + i, e - i, false, NULL, 1, o);
        w += draw_run(t->d, X + w, Y, t->f, o, e - i, back);
        spots_free(o);
        i = e;
    }
    return w;
}
static bool cjk_break(u16 c) { return wide_char(c) && c != 0x3001 && c != 0x3002 && c != 0xff0c && c != 0xff0e && c != 0x300d && c != 0x300f; }
static int fit_dots(const TextPen *t, const u16 *s, int n, int room, u32 fl, u16 *out, int cap) { // cắt bớt rồi thêm "..."
    const u16 dots[3] = { '.', '.', '.' }; const int dw = text_width(t->d, dots, 3); int slash = -1, k = MIN(n, cap - 4), tail = 0;
    if (fl & DT_PATH_ELLIPSIS) for (int i = 0; i < n; i++) if (s[i] == '\\' || s[i] == '/') slash = i;
    if (slash >= 0 && n - slash < cap - 4 && text_width(t->d, s + slash, n - slash) + dw < room) tail = n - slash;
    const int tw = tail ? text_width(t->d, s + slash, tail) : 0;
    k = tail ? MIN(slash, cap - 4 - tail) : k;
    while (k > (tail ? 0 : 1) && tabbed_width(t, s, k) + dw + tw > room) k--;
    if (fl & DT_WORD_ELLIPSIS && !tail) { int b = k; while (b > 0 && s[b - 1] != ' ') b--; if (b > 0) k = b; }
    if (k > 0 && k < n && s[k - 1] >= 0xd800 && s[k - 1] < 0xdc00) k--;
    memcpy(out, s, (size_t)k * 2); memcpy(out + k, dots, 6); if (tail) memcpy(out + k + 3, s + slash, (size_t)tail * 2);
    out[k + 3 + tail] = 0;
    return k + 3 + tail;
}
static int draw_text(DC *d, const u16 *s, int n, Rect *rc, u32 fl, i32 *params, u16 **changed) { // params: DRAWTEXTPARAMS. Mọi phép tính theo điểm ảnh của DC
    if (n < 0) n = (int)wlen(s);
    fonts_trim();
    TextPen t = { d, dc_font(d), 0 }; const Font *f = t.f; const double ux = text_unit(d), uy = d->st.turned || plain_map(d) ? 1 : scale_y(d);
    const int mark_cap = 16; int marks[16], mark_n = 0, len = 0, widest = 0, used = 0;
    u16 *b = malloc((size_t)(n + 1) * 2);
    if (!b) return 0;
    for (int i = 0; i < n; i++) {
        if (s[i] == '&' && !(fl & DT_NOPREFIX)) { if (i + 1 < n && s[i + 1] == '&') i++; else { if (mark_n < mark_cap) marks[mark_n++] = len; continue; } }
        b[len++] = s[i];
    }
    if (fl & DT_EXPANDTABS) t.tab = f->ave * (params && fl & DT_TABSTOP && params[1] > 0 ? params[1] : fl & DT_TABSTOP && !params && fl >> 8 & 255 ? (int)(fl >> 8 & 255) : 8);
    if (fl & DT_TABSTOP && !params) fl &= 0xffff00ff; // kiểu cũ: số cột nằm trong byte thứ hai
    const int margin_l = params ? params[2] * f->ave : 0, margin_r = params ? params[3] * f->ave : 0;
    const Dp o = d->st.turned ? (Dp){ rc->l, rc->t } : dpt(d, rc->l, rc->t); const int width = MAX(fix_round((rc->r - rc->l) * ux) - margin_l - margin_r, 0), room_h = fix_round((rc->b - rc->t) * uy);
    const bool one = fl & DT_SINGLELINE, wrap = fl & DT_WORDBREAK && !one && !(fl & DT_CALCRECT && width <= 0), calc = fl & DT_CALCRECT; const int step = f->height + (fl & DT_EXTERNALLEADING ? f->outer : 0);
    int y = 0;
    if (one && !calc) y = fl & DT_VCENTER ? (room_h - f->height) / 2 : fl & DT_BOTTOM ? room_h - f->height : 0;
    const int top = y;
    Rgn old = { 0 }; const bool draw = !calc && dc_begin(d), clip = draw && !(fl & DT_NOCLIP);
    const int X0 = (int)floor(o.x + .5) + d->org.x, Y0 = (int)floor(o.y + .5) + d->org.y;
    if (clip) { rgn_copy(&old, &d->eff); rgn_and_rect(&d->eff, srect(d, rc->l, rc->t, rc->r, rc->b)); }
    for (int i = 0; i <= len;) {
        int e = i, next; bool hard = false;
        if (one) e = len; else while (e < len && b[e] != '\n' && b[e] != '\r') e++;
        next = e < len ? e + 1 : len + 1; hard = e < len;
        if (hard && b[e] == '\r' && next < len && b[next] == '\n') next++;
        if (wrap && e > i && tabbed_width(&t, b + i, e - i) > width) { // tìm chỗ ngắt xa nhất còn vừa
            int fit = i, brk = -1, w = 0;
            for (; fit < e; fit++) {
                w = b[fit] == '\t' && t.tab > 0 ? (w / t.tab + 1) * t.tab : w + text_width(d, b + fit, 1);
                if (w > width && b[fit] != ' ') break;
                if (b[fit] == ' ' || b[fit] == '\t') brk = fit + 1; else if (fit > i && (cjk_break(b[fit]) || cjk_break(b[fit - 1]))) brk = fit;
            }
            if (brk > i && brk < e) e = brk, next = brk;
            else if (fl & DT_EDITCONTROL && fit > i && fit < e) e = next = fit;
            else { int k = fit; while (k < e && b[k] != ' ') k++; if (k < e) e = next = k + 1; }
            while (next < len && b[next] == ' ') next++;
        }
        int show = e; if (wrap && next <= len && !(hard && next > e)) while (show > i && b[show - 1] == ' ') show--;
        const u16 *line = b + i; int k = show - i, w = tabbed_width(&t, line, k); u16 dots[520];
        if (fl & (DT_END_ELLIPSIS | DT_PATH_ELLIPSIS | DT_WORD_ELLIPSIS) && w > width && k > 1 && (one || !(fl & DT_WORDBREAK) || y + 2 * step > room_h)) { k = fit_dots(&t, line, k, width, fl, dots, 520); line = dots; w = tabbed_width(&t, line, k); if (changed && !*changed) *changed = wdup(dots); }
        widest = MAX(widest, w);
        if (draw) {
            const int x = margin_l + (fl & DT_CENTER ? (width - w) / 2 : fl & DT_RIGHT ? width - w : 0);
            if (!(fl & DT_PREFIXONLY)) {
                if (d->st.turned) { const State keep = d->st; d->st.align = 0; text_out(d, rc->l + x, rc->t + y, 0, NULL, line, k, NULL); d->st.align = keep.align; }
                else if (f->turned) { Spot *q = spots(k); if (q) { layout(d, t.f, line, k, false, NULL, 1, q); draw_run(d, X0 + x, Y0 + y, f, q, k, d->st.bkmode == 2); spots_free(q); } }
                else draw_tabbed(&t, X0 + x, Y0 + y, line, k, d->st.bkmode == 2);
            }
            if (!(fl & DT_HIDEPREFIX) && !d->st.turned) for (int m = 0; m < mark_n; m++) if (marks[m] >= i && marks[m] < i + k) {
                const Paint p = paint_solid(pix_of(d, d->st.text)); const int at = X0 + x + tabbed_width(&t, line, marks[m] - i);
                fill_at(d, (Rect){ at, Y0 + y + f->under_y, at + text_width(d, line + marks[m] - i, 1), Y0 + y + f->under_y + f->under_h }, &p, 0xf0);
            }
        }
        y += step; used = MIN(next, len);
        if (next > len || (next == len && !hard)) break;
        i = next;
        if (!calc && !(fl & DT_NOCLIP) && y >= room_h) break; // phần còn lại nằm ngoài khung
    }
    if (clip) { rgn_free(&d->eff); d->eff = old; }
    if (draw) dc_done(d, rect_or(srect(d, rc->l, rc->t, rc->r, rc->b), (Rect){ X0, Y0, X0 + widest + 1, Y0 + y }), false);
    if (calc) {
        const int w = fix_round((widest + margin_l + margin_r) / ux);
        if (fl & DT_RIGHT && rc->r > rc->l) rc->l = rc->r - w; else if (fl & DT_CENTER && rc->r > rc->l) rc->l += (rc->r - rc->l - w) / 2, rc->r = rc->l + w; else rc->r = rc->l + w;
        rc->b = rc->t + fix_round((y - top) / uy);
    }
    if (params) params[4] = used;
    free(b);
    return fix_round((one && !calc && fl & (DT_VCENTER | DT_BOTTOM) ? y : y - top) / uy);
}
int gdi_draw_text(u64 h, const u16 *s, int n, Rect *rc, u32 fl) { gui_lock(); DC *d = dc_get(h); const int r = d && s ? draw_text(d, s, n, rc, fl, NULL, NULL) : 0; gui_unlock(); return r; }
static u64 draw_text_api(Cpu *c, bool wide, bool ex) {
    const int n = I32(2); const u32 fl = U32(4); i32 *params = ex ? P(i32, 5) : NULL; u16 *changed = NULL; Wide w = { .p = NULL };
    if (!P(Rect, 3) || !P(void, 1)) return 0;
    gui_lock();
    DC *d = dc_get(arg(c, 0));
    if (!wide) widen(&w, P(char, 1), n);
    const int r = d ? draw_text(d, wide ? P(u16, 1) : w.p, wide ? n : w.n, P(Rect, 3), fl, params, fl & DT_MODIFYSTRING ? &changed : NULL) : 0;
    if (!wide) widen_free(&w);
    gui_unlock();
    if (changed) { // chuỗi mới không dài hơn chuỗi cũ quá 4 ký tự, đúng như tài liệu hứa
        if (wide) memcpy(P(u16, 1), changed, (wlen(changed) + 1) * 2); else { char *a = w2adup(changed); if (a) memcpy(P(char, 1), a, strlen(a) + 1); free(a); }
        free(changed);
    }
    return (u32)r;
}
API(user32_DrawTextW) { return draw_text_api(c, true, false); }
API(user32_DrawTextA) { return draw_text_api(c, false, false); }
API(user32_DrawTextExW) { return draw_text_api(c, true, true); }
API(user32_DrawTextExA) { return draw_text_api(c, false, true); }
static u64 tabbed(u64 h, int x, int y, const u16 *s, int n, int tabs, const i32 *stops, int origin, bool draw) {
    gui_lock();
    DC *d = dc_get(h);
    u64 r = 0;
    if (d && s) {
        const int ave = (int)lround(dc_font(d)->ave / text_unit(d)), each = tabs == 1 && stops ? stops[0] : ave * 8; int at = x; Pt z = { 0, 0 };
        if (n < 0) n = (int)wlen(s);
        for (int i = 0; i <= n;) {
            int e = i;
            while (e < n && s[e] != '\t') e++;
            z = text_size(d, s + i, e - i, false);
            if (draw && e > i) text_out(d, at, y, 0, NULL, s + i, e - i, NULL);
            at += z.x;
            if (e >= n) break;
            int to = -1;
            if (tabs > 1 && stops) for (int k = 0; k < tabs && to < 0; k++) if (origin + abs(stops[k]) > at) to = origin + abs(stops[k]);
            if (to < 0) to = origin + (each > 0 ? ((at - origin) / each + 1) * each : at - origin);
            at = to; i = e + 1;
        }
        r = (u64)(z.y & 0xffff) << 16 | (u64)((at - x) & 0xffff);
    }
    gui_unlock();
    return r;
}
API(user32_TabbedTextOutW) { return tabbed(arg(c, 0), I32(1), I32(2), P(u16, 3), I32(4), I32(5), P(i32, 6), I32(7), true); }
API(user32_TabbedTextOutA) { Wide w; widen(&w, P(char, 3), I32(4)); u64 r = tabbed(arg(c, 0), I32(1), I32(2), w.p, w.n, I32(5), P(i32, 6), I32(7), true); widen_free(&w); return r; }
API(user32_GetTabbedTextExtentW) { return tabbed(arg(c, 0), 0, 0, P(u16, 1), I32(2), I32(3), P(i32, 4), 0, false); }
API(user32_GetTabbedTextExtentA) { Wide w; widen(&w, P(char, 1), I32(2)); u64 r = tabbed(arg(c, 0), 0, 0, w.p, w.n, I32(3), P(i32, 4), 0, false); widen_free(&w); return r; }

// ---- đo ----
static u64 extent(Cpu *c, bool wide, bool gids, int out) {
    Pt *o = P(Pt, out); DC *d = dc_get(arg(c, 0));
    if (!d || !o) return 0;
    if (wide) { *o = text_size(d, P(u16, 1), I32(2), gids); return 1; }
    Wide w;
    widen(&w, P(char, 1), I32(2));
    *o = text_size(d, w.p, w.n, false);
    widen_free(&w);
    return 1;
}
GDI(gdi32_GetTextExtentPoint32A) { return extent(c, false, false, 3); }
GDI(gdi32_GetTextExtentPoint32W) { return extent(c, true, false, 3); }
GDI(gdi32_GetTextExtentPointI) { return extent(c, true, true, 3); }
static u64 extent_ex(Cpu *c, bool wide) { // (dc, chữ, n, rộng tối đa, *vừa, *dx, *cỡ)
    if (!extent(c, wide, false, 6)) return 0;
    DC *d = dc_get(arg(c, 0)); const int max = I32(3); i32 *fit = P(i32, 4), *dx = P(i32, 5); const double unit = text_unit(d); int k = 0, at = 0; Wide w = { .p = P(u16, 1), .n = I32(2) };
    if (!wide) widen(&w, P(char, 1), I32(2));
    Spot *o = spots(w.n);
    if (o) layout(d, dc_font(d), w.p, w.n, false, NULL, 1, o);
    for (int i = 0; o && i < w.n; i++) {
        at += o[i].adv;
        const int v = fix_round(at / unit), bytes = wide ? 1 : w.p[i] < 0x80 ? 1 : w.p[i] < 0x800 ? 2 : 3; // bản A đếm theo byte UTF-8
        if (fit && v > max) break;
        for (int b = 0; b < bytes && k < I32(2); b++, k++) if (dx) dx[k] = v;
    }
    if (fit) *fit = k;
    if (o) spots_free(o);
    if (!wide) widen_free(&w);
    return 1;
}
GDI(gdi32_GetTextExtentExPointA) { return extent_ex(c, false); }
GDI(gdi32_GetTextExtentExPointW) { return extent_ex(c, true); }

static u8 pitch_family(const Font *f) { // bit 0 bật nghĩa là KHÔNG đều cỡ; 2 vector, 4 TrueType
    if (!f->face) return 0x30;
    const int kind = f->sub ? f->sub->kind : f->face->fixed ? FK_MONO : f->face->panose[0] == 2 && f->face->panose[1] >= 2 && f->face->panose[1] <= 10 ? FK_SERIF : FK_SANS;
    const bool fixed = f->cell || (f->face->fixed && !(f->sub && f->sub->kind == FK_SANS));
    return (u8)((fixed ? 0 : 1) | 2 | 4 | (kind == FK_SERIF ? 0x10 : fixed ? 0x30 : 0x20));
}
static u8 font_charset(const Font *f) { return f->lf.charset != 1 ? f->lf.charset : f->sub && f->sub->kind >= FK_JP && f->sub->kind <= FK_KR ? (const u8[4]){ 128, 134, 136, 129 }[f->sub->kind - FK_JP] : f->face && f->face->symbol ? 2 : 0; }
static void metrics_of(const DC *d, const Font *f, bool wide, u8 *o) { // TEXTMETRIC: 57 byte bản A, 60 byte bản W
    const double x = d ? text_unit(d) : 1, y = !d || d->st.turned || plain_map(d) ? 1 : scale_y(d); const int dpi = 96;
#define X_(v) fix_round((v) / x)
#define Y_(v) fix_round((v) / y)
    const i32 v[11] = { Y_(f->height), Y_(f->ascent), Y_(f->height) - Y_(f->ascent), Y_(f->inner), Y_(f->outer), X_(f->ave), X_(f->widest), f->face ? (f->bold ? MAX(f->weight, 700) : f->face->weight ? f->face->weight : 400) : f->bold ? 700 : 400, 0, dpi, dpi };
#undef X_
#undef Y_
    memcpy(o, v, 44); o += 44;
    const int first = f->face ? f->face->first : 32, last = f->face ? f->face->last : 0xfffd;
    if (wide) { const u16 k[4] = { (u16)first, (u16)last, 31, 32 }; memcpy(o, k, 8); o += 8; } else { const u8 k[4] = { (u8)MIN(first, 255), (u8)MIN(last, 255), 31, 32 }; memcpy(o, k, 4); o += 4; }
    o[0] = f->italic; o[1] = f->lf.underline; o[2] = f->lf.strike; o[3] = pitch_family(f); o[4] = font_charset(f);
}
static u64 metrics(Cpu *c, bool wide) { DC *d = dc_get(arg(c, 0)); u8 b[60] = { 0 }; if (!d || !arg(c, 1)) return 0; metrics_of(d, dc_font(d), wide, b); memcpy(P(u8, 1), b, wide ? 60 : 56); return 1; }
GDI(gdi32_GetTextMetricsA) { return metrics(c, false); }
GDI(gdi32_GetTextMetricsW) { return metrics(c, true); }
enum { CW_INT, CW_FLOAT, CW_ABC, CW_ABCF };
static u64 char_widths(Cpu *c, int kind, bool gids) { // (dc, đầu, cuối, *ra), hoặc với số hình: (dc, đầu, n, *số, *ra)
    DC *d = dc_get(arg(c, 0)); const u32 a = U32(1), n = gids ? U32(2) : U32(2) - a + 1; const u16 *list = gids ? P(u16, 3) : NULL; void *out = P(void, gids ? 4 : 3);
    if (!d || (!gids && U32(2) < a) || n > 65536 || !out) return 0;
    Font *f = dc_font(d); const double unit = text_unit(d);
    for (u32 i = 0; i < n; i++) {
        const u32 k = list ? list[i] : a + i; const Glyph *g = gids ? font_gid(f, k) : font_char(f, k); const int adv = fix_round(g->adv / unit), l = g->w ? fix_round(g->l / unit) : 0, w = g->w ? MAX(fix_round(g->w / unit), 1) : adv;
        if (kind == CW_INT) ((i32 *)out)[i] = adv;
        else if (kind == CW_FLOAT) ((float *)out)[i] = (float)(g->adv / unit);
        else if (kind == CW_ABC) { i32 *q = (i32 *)out + i * 3; q[0] = l; q[1] = w; q[2] = adv - l - w; }
        else { float *q = (float *)out + i * 3; q[0] = (float)l; q[1] = (float)w; q[2] = (float)(adv - l - w); }
    }
    return 1;
}
GDI(gdi32_GetCharWidth32W) { return char_widths(c, CW_INT, false); }
GDI(gdi32_GetCharWidthFloatW) { return char_widths(c, CW_FLOAT, false); }
GDI(gdi32_GetCharABCWidthsW) { return char_widths(c, CW_ABC, false); }
GDI(gdi32_GetCharABCWidthsFloatW) { return char_widths(c, CW_ABCF, false); }
GDI(gdi32_GetCharWidthI) { return char_widths(c, CW_INT, true); }
GDI(gdi32_GetCharABCWidthsI) { return char_widths(c, CW_ABC, true); }
static u16 *face_name(DC *d) { const Obj *o = obj_typed(d->st.font, T_FONT); const Font *f = dc_font(d); return wdup(o && (f->sub || !f->face || !f->face->name_n) && o->font.face[0] ? f->lf.face : f->face ? f->face->names[0] : f->lf.face); }
static u64 text_face(Cpu *c, bool wide) {
    DC *d = dc_get(arg(c, 0));
    if (!d) return 0;
    u16 *n = face_name(d); char *a = wide ? NULL : w2adup(n); const u64 len = wide ? wlen(n) : strlen(a);
    const u64 r = !arg(c, 2) ? len + 1 : I32(1) <= 0 ? 0 : MIN(text_give(n, arg(c, 2), I32(1), wide) + 1, (u64)I32(1));
    free(n); free(a);
    return r;
}
GDI(gdi32_GetTextFaceA) { return text_face(c, false); }
GDI(gdi32_GetTextFaceW) { return text_face(c, true); }
static u64 glyph_indices(Cpu *c, bool wide) {
    DC *d = dc_get(arg(c, 0)); u16 *o = P(u16, 3); Wide w = { .p = P(u16, 1), .n = I32(2) }; const u16 none = U32(4) & 1 ? 0xffff : 0;
    if (!d || !w.p) return 0xffffffffu;
    if (!wide) widen(&w, P(char, 1), I32(2));
    const Font *f = dc_font(d);
    for (int i = 0; o && i < w.n; i++) { const u32 ch = char_at(w.p, w.n, i), g = f->face ? face_gid(f->face, ch) : ch >= 32 && ch < 127 ? ch : 0; o[i] = g ? (u16)g : none; }
    const u64 r = (u64)w.n;
    if (!wide) widen_free(&w);
    return o ? r : (f->face ? (u64)f->face->glyphs : 127);
}
GDI(gdi32_GetGlyphIndicesW) { return glyph_indices(c, true); }
GDI(gdi32_GetGlyphIndicesA) { return glyph_indices(c, false); }

typedef struct { u8 *p; u32 n, cap; } Out;
static void out_put(Out *o, const void *v, u32 n) { if (o->p && o->n + n <= o->cap) memcpy(o->p + o->n, v, n); o->n += n; }
static u32 to_fixed(double v) { return (u32)(i32)lround(v * 65536); } // FIXED: phần lẻ rồi phần nguyên, tức là 16.16
static u32 native_outline(const Outline *o, u8 *p, u32 cap, bool cubic) { // chuỗi TTPOLYGONHEADER, mỗi cái kèm các TTPOLYCURVE
    Out w = { p, 0, cap };
    for (int i = 0; i < o->n;) {
        const u32 head = w.n; u32 h[4] = { 0, 24, to_fixed(o->s[i].x[0]), to_fixed(o->s[i].y[0]) };
        out_put(&w, h, 16);
        for (i++; i < o->n && o->s[i].op;) {
            const u8 op = o->s[i].op; const u32 at = w.n; u16 k[2] = { op == 1 ? 1 : op == 2 && !cubic ? 2 : 3, 0 };
            out_put(&w, k, 4);
            for (; i < o->n && o->s[i].op == op && k[1] < 60000; i++) {
                const Seg *s = &o->s[i]; double q[3][2]; int n = 0;
                if (op == 2 && cubic) { const double px = o->s[i - 1].x[0], py = o->s[i - 1].y[0]; q[0][0] = px + (s->x[1] - px) * 2 / 3; q[0][1] = py + (s->y[1] - py) * 2 / 3; q[1][0] = s->x[0] + (s->x[1] - s->x[0]) * 2 / 3.; q[1][1] = s->y[0] + (s->y[1] - s->y[0]) * 2 / 3.; n = 2; }
                else for (int j = 1; j < op; j++, n++) q[n][0] = s->x[j], q[n][1] = s->y[j];
                q[n][0] = s->x[0]; q[n++][1] = s->y[0];
                for (int j = 0; j < n; j++) { const u32 f[2] = { to_fixed(q[j][0]), to_fixed(q[j][1]) }; out_put(&w, f, 8); }
                k[1] = (u16)(k[1] + n);
                if (op == 2 && !cubic) { i++; break; } // mỗi đường cong bậc hai một bản ghi
            }
            if (p && at + 4 <= cap) memcpy(p + at, k, 4);
        }
        h[0] = w.n - head;
        if (p && head + 4 <= cap) memcpy(p + head, h, 4);
    }
    return w.n;
}
static u64 glyph_outline(Cpu *c, u32 ch) { // (dc, ký tự, dạng, *GLYPHMETRICS, cỡ, bộ đệm, *MAT2)
    DC *d = dc_get(arg(c, 0)); const u32 fmt = U32(2) & 0x7f, cap = U32(4); const bool index = U32(2) & 0x80; u8 *o = P(u8, 5); u8 *m = P(u8, 3); const i32 *k = P(i32, 6);
    const double mat[4] = { k ? k[0] / 65536. : 1, k ? k[1] / 65536. : 0, k ? k[2] / 65536. : 0, k ? k[3] / 65536. : 1 };
    if (!d || !(fmt <= 6)) return 0xffffffffu;
    Font *f = dc_font(d);
    const Glyph *g = index ? font_gid(f, ch) : font_char(f, ch); Glyph *own = NULL; Outline shape = { 0 }; double ax = g->adv, ay = 0;
    const bool turn = mat[0] != 1 || mat[1] != 0 || mat[2] != 0 || mat[3] != 1;
    if (g->face && (turn || fmt == 2 || fmt == 3)) {
        font_shape(f, (FontFace *)(uintptr_t)g->face, g->gid, fmt != 2 && fmt != 3, 1, &shape);
        for (int i = 0; i < shape.n; i++) for (int j = 0; j < 3; j++) { const double x = shape.s[i].x[j], y = shape.s[i].y[j]; shape.s[i].x[j] = (float)(x * mat[0] + y * mat[2]); shape.s[i].y[j] = (float)(x * mat[1] + y * mat[3]); }
        ax = g->adv * mat[0]; ay = g->adv * mat[1];
        if (turn) g = own = outline_glyph(&shape, 0);
    }
    u32 r = 0xffffffffu;
    if (g) {
        const int w = g->w ? g->w : 1, h = g->h ? g->h : 1;
        if (m) { const u32 v[2] = { (u32)w, (u32)h }; const i32 org[2] = { g->w ? g->l : 0, g->w ? g->t : 0 }; const i16 cell[2] = { (i16)lround(ax), (i16)lround(-ay) }; memcpy(m, v, 8); memcpy(m + 8, org, 8); memcpy(m + 16, cell, 4); }
        if (fmt == 0) r = 0;
        else if (fmt == 2 || fmt == 3) { r = native_outline(&shape, NULL, 0, fmt == 3); if (o && cap) r = cap < r ? 0xffffffffu : native_outline(&shape, o, cap, fmt == 3); }
        else if (!g->w) r = 0;
        else {
            const u32 row = fmt == 1 ? (u32)(w + 31) / 32 * 4 : ((u32)w + 3) & ~3u, need = row * (u32)h, full = fmt == 4 ? 4 : fmt == 5 ? 16 : 64;
            r = need;
            if (o && cap && cap < need) r = 0xffffffffu;
            else if (o && cap) {
                memset(o, 0, need);
                for (int y = 0; y < h; y++) for (int x = 0; x < w; x++) { const u32 a = g->px[y * w + x]; if (fmt == 1) { if (a >= 128) o[(u32)y * row + (u32)x / 8] |= (u8)(0x80 >> (x & 7)); } else o[(u32)y * row + (u32)x] = (u8)((a * full + 127) / 255); }
            }
        }
    }
    free(own); free(shape.s);
    return r;
}
GDI(gdi32_GetGlyphOutlineW) { return glyph_outline(c, U32(1)); }
GDI(gdi32_GetGlyphOutlineA) { return glyph_outline(c, U32(1) & 0xffff); }
GDI(gdi32_GetFontData) { // (dc, bảng, chỗ, *ra, cỡ)
    DC *d = dc_get(arg(c, 0)); const Font *f = d ? dc_font(d) : NULL; const u32 tag = U32(1), off = U32(2); u32 at = 0; u64 len = 0;
    if (!f || !f->face) return 0xffffffffu;
    const FontFace *k = f->face;
    if (!tag || tag == 0x66637474) len = k->n; // cả tệp, 'ttcf'
    else {
        u32 base = 0; // mặt chữ này bắt đầu ở đâu trong tệp: dò theo chỗ của bảng head
        if (f32be(k, 0) == 0x74746366) for (u32 i = 0; i < f32be(k, 8) && i < 64; i++) { const u32 b = f32be(k, 12 + i * 4); for (u32 j = 0; j < f16(k, b + 4); j++) if (f32be(k, b + 12 + j * 16) == 0x68656164 && f32be(k, b + 20 + j * 16) == k->t[FT_head].at) base = b; }
        for (u32 j = 0; j < f16(k, base + 4) && !len; j++) { u32 v; memcpy(&v, k->p + MIN((size_t)base + 12 + j * 16, k->n - 4), 4); if (v == tag) at = f32be(k, base + 20 + j * 16), len = f32be(k, base + 24 + j * 16); }
        if (!len || at + len > k->n) return 0xffffffffu;
    }
    if (off > len) return 0xffffffffu;
    if (!P(u8, 3) || !U32(4)) return (u32)(len - off);
    const u32 n = (u32)MIN((u64)U32(4), len - off);
    memcpy(P(u8, 3), k->p + at + off, n);
    return n;
}
static u64 outline_metrics(Cpu *c, bool wide) { // OUTLINETEXTMETRIC
    DC *d = dc_get(arg(c, 0)); const Font *f = d ? dc_font(d) : NULL; const u32 cap = U32(1); u8 *out = P(u8, 2);
    if (!f || !f->face) return 0;
    const FontFace *k = f->face; const double s = f->ey / k->upem / (d->st.turned || plain_map(d) ? 1 : scale_y(d));
    u16 *fam = face_name(d), *sty = wdup(k->style ? k->style : (const u16[]){ 'R', 'e', 'g', 'u', 'l', 'a', 'r', 0 }), *full = k->full && !f->sub ? wdup(k->full) : wdup(fam);
    const u32 head = wide ? 232 : 216, unit = wide ? 2 : 1; u32 size[4]; u16 *str[4] = { fam, fam, sty, full }; u32 need = head;
    for (int i = 0; i < 4; i++) size[i] = ((u32)(wide ? wlen(str[i]) : w2a(str[i], -1, NULL, 0)) + 1) * unit, need += size[i];
    u8 *b = calloc(1, need + 8);
    if (b) {
        const u32 tm = wide ? 60 : 56; u32 at = 4; const u32 sel = (f->italic ? 1u : 0) | (f->bold ? 0x20u : 0) | (f->lf.underline ? 2u : 0) | (f->lf.strike ? 0x10u : 0) | (!f->italic && !f->bold ? 0x40u : 0);
        memcpy(b, &need, 4);
        metrics_of(d, f, wide, b + at); at += tm;
        b[at] = 0; memcpy(b + at + 1, k->panose, 10); at += 12;                            // otmFiller, otmPanoseNumber, căn 4
        const u32 os2 = k->t[FT_os2].at;
#define S_(v) fix_round((v) * s)
        const i32 v[] = { (i32)sel, (i32)f16(k, os2 + 8), s16(k, k->t[FT_hhea].at + 18), s16(k, k->t[FT_hhea].at + 20), f->italic ? -110 : 0, k->upem, S_(s16(k, os2 + 68)), S_(s16(k, os2 + 70)), S_(s16(k, os2 + 72)), S_(s16(k, os2 + 88)), S_(s16(k, os2 + 86)),
            S_(s16(k, k->t[FT_head].at + 36)), S_(s16(k, k->t[FT_head].at + 42)), S_(s16(k, k->t[FT_head].at + 40)), S_(s16(k, k->t[FT_head].at + 38)), S_(k->asc), -S_(k->desc), S_(k->gap), (i32)f16(k, k->t[FT_head].at + 46),
            S_(s16(k, os2 + 10)), S_(s16(k, os2 + 12)), S_(s16(k, os2 + 14)), S_(s16(k, os2 + 16)), S_(s16(k, os2 + 18)), S_(s16(k, os2 + 20)), S_(s16(k, os2 + 22)), S_(s16(k, os2 + 24)), S_(k->strike_h), S_(k->strike_y), S_(k->under_h), S_(k->under_y) };
#undef S_
        memcpy(b + at, v, sizeof(v)); at += sizeof(v);
        at = (at + 7) & ~7u;
        u64 off = head;
        for (int i = 0; i < 4; i++) { memcpy(b + at + (u32)i * 8, &off, 8); if (wide) memcpy(b + off, str[i], size[i]); else w2a(str[i], -1, (char *)b + off, size[i]); off += size[i]; }
        if (out) memcpy(out, b, MIN(cap, need));
    }
    free(b); free(fam); free(sty); free(full);
    return out && cap < need ? cap : need;
}
GDI(gdi32_GetOutlineTextMetricsA) { return outline_metrics(c, false); }
GDI(gdi32_GetOutlineTextMetricsW) { return outline_metrics(c, true); }
GDI(gdi32_GetKerningPairsW) { // KERNINGPAIR: hai u16, một i32. Chỉ xét chữ La-tinh thường gặp
    DC *d = dc_get(arg(c, 0)); const Font *f = d ? dc_font(d) : NULL; u32 n = 0; const u32 cap = U32(1); u8 *o = P(u8, 2);
    if (!f || !f->face || (!f->face->t[FT_kern].at && !f->face->t[FT_gpos].at)) return 0;
    for (u32 a = 33; a < 256; a++) {
        const u32 l = a < 127 || a > 160 ? face_gid(f->face, a) : 0;
        if (l) for (u32 b = 33; b < 256; b++) {
            const u32 r = b < 127 || b > 160 ? face_gid(f->face, b) : 0; const i32 v = r ? (i32)lround(face_kern(f->face, l, r) * f->ex / f->face->upem) : 0;
            if (!v) continue;
            if (o) { if (n >= cap) return n; const u16 k[2] = { (u16)a, (u16)b }; memcpy(o + n * 8, k, 4); memcpy(o + n * 8 + 4, &v, 4); }
            n++;
        }
    }
    return n;
}
GDI(gdi32_GetFontUnicodeRanges) { // GLYPHSET
    DC *d = dc_get(arg(c, 0)); const Font *f = d ? dc_font(d) : NULL; u32 *o = P(u32, 1); u32 ranges = 0, all = 0; bool in = false;
    if (!f) return 0;
    u16 *w = o ? (u16 *)(void *)(o + 4) : NULL;
    for (u32 ch = 0; ch < 0x10000; ch++) {
        const bool has = f->face ? cmap_find(f->face, ch) != 0 : ch >= 32 && ch < 127;
        if (has && !in) { if (w) w[ranges * 2] = (u16)ch, w[ranges * 2 + 1] = 0; ranges++; }
        if (has) { all++; if (w) w[ranges * 2 - 1]++; }
        in = has;
    }
    const u32 need = 16 + ranges * 4;
    if (o) o[0] = need, o[1] = 0, o[2] = all, o[3] = ranges;
    return need;
}
GDI(gdi32_GetTextCharset) { DC *d = dc_get(arg(c, 0)); return d ? font_charset(dc_font(d)) : 0xffffffffu; }
GDI(gdi32_GetTextCharsetInfo) { DC *d = dc_get(arg(c, 0)); u32 *o = P(u32, 1); if (!d) return 0xffffffffu; const Font *f = dc_font(d); if (o) { for (int i = 0; i < 4; i++) o[i] = f->face ? f->face->usb[i] : 1; for (int i = 0; i < 2; i++) o[4 + i] = f->face ? f->face->csb[i] : 1; } return font_charset(f); }
GDI(gdi32_GetFontLanguageInfo) { DC *d = dc_get(arg(c, 0)); const Font *f = d ? dc_font(d) : NULL; return f && f->face && (f->face->t[FT_kern].at || f->face->t[FT_gpos].at) ? 8 : 0; } // GCP_USEKERNING

// ---- liệt kê phông ----
typedef struct { LogFont f; u16 full[64], style[32], script[32]; u8 tm[60]; u32 ntm[4], sig[6]; u32 kind; } Listed; // ENUMLOGFONTEX rồi NEWTEXTMETRICEX
_Static_assert(offsetof(Listed, tm) == 348, "ENUMLOGFONTEXW");
static const struct { u8 set; u8 bit; const char *name; } scripts[] = { { 0, 0, "Western" }, { 238, 1, "Central European" }, { 204, 2, "Cyrillic" }, { 161, 3, "Greek" }, { 162, 4, "Turkish" }, { 177, 5, "Hebrew" }, { 178, 6, "Arabic" }, { 186, 7, "Baltic" }, { 163, 8, "Vietnamese" },
    { 222, 16, "Thai" }, { 128, 17, "Japanese" }, { 134, 18, "CHINESE_GB2312" }, { 129, 19, "Hangul" }, { 136, 20, "CHINESE_BIG5" }, { 2, 31, "Symbol" } };
static void put_name(u16 *o, int cap, const u16 *s) { int i = 0; for (; s && s[i] && i < cap - 1; i++) o[i] = s[i]; o[i] = 0; }
static Listed *list_add(Listed **l, int *n, int *cap) { if (*n == *cap) { *cap = *cap ? *cap * 2 : 64; Listed *p = realloc(*l, (size_t)*cap * sizeof(**l)); if (!p) return NULL; *l = p; } Listed *e = &(*l)[(*n)++]; memset(e, 0, sizeof(*e)); return e; }
static void list_face_as(Listed **l, int *n, int *cap, const FontFace *f, const u16 *name, u8 charset, bool every) { // một dòng cho mỗi bảng mã
    LogFont lf = { .height = -32, .weight = f->weight, .italic = f->italic, .charset = charset };
    put_name(lf.face, 32, name);
    const Font *k = font_open(&lf, 1, 1, NULL); u32 bits = f->csb[0] ? f->csb[0] : 1;
    for (size_t i = 0; i < sizeof(scripts) / sizeof(*scripts); i++) {
        if (!(bits >> scripts[i].bit & 1) || (charset != 1 && charset != scripts[i].set)) continue;
        Listed *e = list_add(l, n, cap);
        if (!e) return;
        e->f = lf; e->f.height = k->height; e->f.width = k->ave; e->f.charset = scripts[i].set; e->f.pitch = pitch_family(k) & 0xf0; e->f.pitch |= pitch_family(k) & 1 ? 2 : 1; e->f.out = 3; e->f.clip = 2; e->f.quality = 1;
        put_name(e->full, 64, f->full && !k->sub ? f->full : name); put_name(e->style, 32, f->style);
        for (int j = 0; scripts[i].name[j]; j++) e->script[j] = (u8)scripts[i].name[j];
        metrics_of(NULL, k, true, e->tm); e->tm[56] = scripts[i].set;
        e->ntm[0] = (f->italic ? 1u : 0) | (f->weight >= 600 ? 0x20u : 0) | (!f->italic && f->weight < 600 ? 0x40u : 0) | (f->t[FT_glyf].at ? 0 : 0x20000u); e->ntm[1] = (u32)f->upem; e->ntm[2] = (u32)(f->win_asc + f->win_desc); e->ntm[3] = (u32)f->avg;
        memcpy(e->sig, f->usb, 16); memcpy(e->sig + 4, f->csb, 8); e->kind = 4;
        if (!every) return;
    }
}
static void font_families(void (*visit)(void *, const FontFace *, const u16 *), void *ctx) {
    for (int i = 0; i < face_n; i++) { // mỗi họ một lần, lấy mặt thường nhất
        const FontFace *f = faces[i]; bool best = !f->dead;
        for (int k = 0; k < face_n && best; k++) if (k != i && !faces[k]->dead && wsame(faces[k]->names[0], f->names[0])) { const LogFont lf = { .weight = 400 }; const int a = style_cost(f, &lf), b = style_cost(faces[k], &lf); best = a < b || (a == b && i < k); }
        if (best) visit(ctx, f, f->names[0]);
    }
    for (int i = 0; i < SUBSTS && face_n; i++) if (substs[i].listed) { // tên Windows có phông thay thì kể như đã cài
        u16 *w = a2wdup(substs[i].name); LogFont lf = { .weight = 400, .charset = 1 }; const struct Subst *sub; bool have = false;
        for (int k = 0; k < face_n && !have; k++) have = !faces[k]->dead && face_named(faces[k], w);
        put_name(lf.face, 32, w);
        const FontFace *f = have ? NULL : font_pick(&lf, &sub);
        if (f) visit(ctx, f, w);
        free(w);
    }
}
typedef struct { Listed **list; int *n, *cap; u8 charset; } FamilyList;
static void list_family(void *ctx, const FontFace *f, const u16 *name) {
    FamilyList *l = ctx;
    list_face_as(l->list, l->n, l->cap, f, name, l->charset, true);
}
typedef void (*FontEntry)(const char *, const char *);
static void font_entry(void *ctx, const FontFace *f, const u16 *name) {
    const char *path = f->file->path;
    if (!path) return;
    u16 face[32] = {0};
    char family[128];
    put_name(face, 32, name);
    w2a(face, -1, family, sizeof family);
    (*(FontEntry *)ctx)(family, path);
}
void gdi_font_entries(FontEntry add) {
    gui_lock();
    fonts_scan();
    font_families(font_entry, &add);
    gui_unlock();
}
static u64 enum_fonts(u64 proc, u64 lp, const LogFont *want, bool wide) {
    Listed *l = NULL; int n = 0, cap = 0; const u8 cs = want ? want->charset : 1; u64 r = 1;
    gui_lock();
    stock_init(); fonts_scan();
    if (want && want->face[0]) { // mọi kiểu của một họ
        const u16 *name = want->face[0] == '@' ? want->face + 1 : want->face; int hit = 0;
        for (int i = 0; i < face_n; i++) if (!faces[i]->dead && face_named(faces[i], name)) { list_face_as(&l, &n, &cap, faces[i], name, cs, true); hit++; }
        const struct Subst *s = hit ? NULL : subst_of(name);
        if (s && face_n) for (int k = 0; k < 4; k++) { LogFont lf = { .weight = k & 1 ? 700 : 400, .italic = k >> 1, .charset = 1 }; put_name(lf.face, 32, name); const struct Subst *sub; const FontFace *f = font_pick(&lf, &sub); if (f) { FontFace t = *f; t.weight = lf.weight; t.italic = lf.italic; t.style = NULL; list_face_as(&l, &n, &cap, &t, name, cs, true); } }
    } else {
        FamilyList families = { &l, &n, &cap, cs };
        font_families(list_family, &families);
    }
    const char *dotted = "Fixedsys";
    if ((!want || !want->face[0] || dotted_name(want->face)) && (cs <= 1)) { Listed *e = list_add(&l, &n, &cap); if (e) { e->f = (LogFont){ .height = 16, .width = 8, .weight = 400, .pitch = 0x31 }; for (int j = 0; dotted[j]; j++) e->f.face[j] = e->full[j] = (u8)dotted[j]; const Font *k = font_open(&e->f, 1, 1, NULL); metrics_of(NULL, k, true, e->tm); e->kind = 1; } }
    gui_unlock();
    for (int i = 0; i < n && r; i++) {
        Listed *e = &l[i];
        if (wide) { r = (u32)gcall(proc, 4, (u64)&e->f, (u64)e->tm, (u64)e->kind, lp); continue; }
        struct { u8 lf[60], full[64], style[32], script[32]; } a; u8 tm[56 + 40] = { 0 }; // ENUMLOGFONTEXA, NEWTEXTMETRICEXA
        memset(&a, 0, sizeof(a));
        lf_to_a(a.lf, &e->f); w2a(e->full, -1, (char *)a.full, 64); w2a(e->style, -1, (char *)a.style, 32); w2a(e->script, -1, (char *)a.script, 32);
        memcpy(tm, e->tm, 44); for (int k = 0; k < 4; k++) { u16 v; memcpy(&v, e->tm + 44 + k * 2, 2); tm[44 + k] = (u8)MIN(v, 255); } memcpy(tm + 48, e->tm + 52, 5);
        memcpy(tm + 56, e->ntm, 40);
        r = (u32)gcall(proc, 4, (u64)&a, (u64)tm, (u64)e->kind, lp);
    }
    free(l);
    return r;
}
API(gdi32_EnumFontFamiliesExW) { return arg(c, 2) ? enum_fonts(arg(c, 2), arg(c, 3), P(LogFont, 1), true) : 0; }
API(gdi32_EnumFontFamiliesExA) { LogFont f; if (!arg(c, 2)) return 0; if (P(u8, 1)) lf_from_a(&f, P(u8, 1)); return enum_fonts(arg(c, 2), arg(c, 3), P(u8, 1) ? &f : NULL, false); }
static u64 enum_old(Cpu *c, bool wide) { LogFont f = { .charset = 1 }; u16 *w = text_arg(arg(c, 1), wide); if (w) put_name(f.face, 32, w); free(w); return arg(c, 2) ? enum_fonts(arg(c, 2), arg(c, 3), &f, wide) : 0; } // EnumFonts, EnumFontFamilies
API(gdi32_EnumFontFamiliesW) { return enum_old(c, true); }
API(gdi32_EnumFontFamiliesA) { return enum_old(c, false); }

static u64 font_resource(Cpu *c, bool wide, bool add) {
    char path[1100]; u16 *w = text_arg(arg(c, 0), wide); char *a = w2adup(w); u64 r = 0; char *bar = a ? strchr(a, '|') : NULL;
    if (bar) *bar = 0;
    gui_lock();
    if (a && *a && path_host(a, path, sizeof(path))) r = (u64)(add ? font_add_path(path) : font_remove_path(path));
    gui_unlock();
    if (!r) set_err(c, 2);
    free(w); free(a);
    return r;
}
API(gdi32_AddFontResourceA) { return font_resource(c, false, true); }
API(gdi32_AddFontResourceW) { return font_resource(c, true, true); }
API(gdi32_RemoveFontResourceA) { return font_resource(c, false, false); }
API(gdi32_RemoveFontResourceW) { return font_resource(c, true, false); }
GDI(gdi32_AddFontMemResourceEx) { int n = 0; const int id = arg(c, 0) ? font_add_mem(P(void, 0), U32(1), &n) : 0; if (P(u32, 3)) *P(u32, 3) = (u32)n; return (u64)id; }
GDI(gdi32_RemoveFontMemResourceEx) { return (u64)font_remove_mem(I32(0)); }
GDI(gdi32_GetRasterizerCaps) { u16 *o = P(u16, 0); if (!o || U32(1) < 6) return 0; o[0] = 6; o[1] = 3; o[2] = 0x409; return 1; }
API(gdi32_TranslateCharsetInfo) { // (nguồn, *CHARSETINFO, cờ): 1 theo bảng mã ký tự, 2 theo trang mã, 3 theo chữ ký phông
    static const struct { u16 set, cp; u8 bit; } k[] = { { 0, 1252, 0 }, { 238, 1250, 1 }, { 204, 1251, 2 }, { 161, 1253, 3 }, { 162, 1254, 4 }, { 177, 1255, 5 }, { 178, 1256, 6 }, { 186, 1257, 7 }, { 163, 1258, 8 }, { 222, 874, 16 }, { 128, 932, 17 }, { 134, 936, 18 }, { 129, 949, 19 }, { 136, 950, 20 }, { 2, 42, 31 } };
    u32 *o = P(u32, 1); const u32 src = U32(0), how = U32(2), sig = how == 3 && arg(c, 0) ? P(u32, 0)[0] : 0;
    for (size_t i = 0; o && i < sizeof(k) / sizeof(*k); i++) if (how == 1 ? k[i].set == src : how == 2 ? k[i].cp == src || (src == 65001 && !i) : sig >> k[i].bit & 1) { o[0] = k[i].set; o[1] = k[i].cp; memset(o + 2, 0, 24); o[6] = 1u << k[i].bit; return 1; }
    return 0;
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
bool gdi_dc_pixels(u64 h, int *w, int *hh, const u32 *px) { // cho OpenGL vẽ vào bitmap: cỡ của DC bộ nhớ, và chép ảnh BGRX vào nếu px khác NULL
    gui_lock(); DC *d = dc_get(h); const bool ok = d && d->mem && dc_begin(d); if (ok) { Surf *s = d->s; if (px && (*w != s->w || *hh != s->h)) px = NULL; *w = s->w; *hh = s->h; for (int y = 0; px && y < s->h; y++) row_store(s, 0, y, s->w, px + (size_t)y * (size_t)s->w); } gui_unlock(); return ok;
}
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
u64 gdi_font_make(const char *face, int height, int weight, bool underline) { // phông của engine, không bao giờ bị xoá
    gui_lock();
    stock_init();
    const u64 h = stock_font(face, 0x22, height, weight);
    obj_get(h)->font.underline = underline;
    gui_unlock();
    return h;
}
void gdi_rgn_put(u64 h, const Rgn *s) { gui_lock(); Rgn *g = rgn_of(h); if (g) rgn_copy(g, s); gui_unlock(); }
void gdi_clip_out(u64 h, const Rgn *g) { // bớt g (toạ độ client) khỏi vùng cắt
    gui_lock();
    DC *d = dc_get(h);
    if (d) {
        if (!d->has_clip) rgn_set(&d->clip, (Rect){ -32768, -32768, 32767, 32767 }), d->has_clip = true;
        rgn_sub(&d->clip, g);
        d->stale = true;
    }
    gui_unlock();
}
void gdi_copy_dc(u64 to, int x, int y, int w, int h, u64 from) { // nguồn từ (0,0) của from, không để ý tới trạng thái của DC đích ngoài vùng cắt
    gui_lock();
    DC *d = dc_get(to), *f = dc_get(from);
    if (f) dc_begin(f);
    if (f && f->s && dc_begin(d)) {
        const Rect r = { sx(d, x), sy(d, y), sx(d, x) + w, sy(d, y) + h };
        blit(d, r, &(Source){ .s = f->s }, (Rect){ f->org.x, f->org.y, f->org.x + w, f->org.y + h }, false, false, 0xcc, M_ROP, 0, NULL, false);
        dc_done(d, r, false);
    }
    gui_unlock();
}
void gdi_copy_within(u64 h, Rect to, Pt from) { // dời điểm ảnh trong cùng một mặt, hai vùng được đè nhau
    gui_lock();
    DC *d = dc_get(h);
    if (dc_begin(d)) {
        const Rect r = rect_move(to, sx(d, 0), sy(d, 0)), s = { from.x + sx(d, 0), from.y + sy(d, 0), from.x + sx(d, 0) + to.r - to.l, from.y + sy(d, 0) + to.b - to.t };
        blit(d, r, &(Source){ .s = d->s }, s, false, false, 0xcc, M_ROP, 0, NULL, false);
        dc_done(d, r, false);
    }
    gui_unlock();
}
void gdi_focus(u64 h, Rect r) { // khung chấm đảo màu
    gui_lock();
    DC *d = dc_get(h);
    if (dc_begin(d) && d->s->bpp == 32) {
        const Rect q = srect(d, r.l, r.t, r.r, r.b);
        for (int i = 0; i < d->eff.n; i++) {
            const Rect e = d->eff.r[i], c = rect_and(q, e);
            for (int y = c.t; y < c.b; y++) for (int x = c.l; x < c.r; x += y == q.t || y == q.b - 1 ? 1 : MAX(q.r - 1 - x, 1)) if ((x == q.l || x == q.r - 1 || y == q.t || y == q.b - 1) && (x + y) & 1) ((u32 *)(void *)(d->s->top + (ptrdiff_t)y * d->s->pitch))[x] ^= 0xffffff;
        }
        dc_done(d, q, false);
    }
    gui_unlock();
}
void gdi_disc(u64 h, Rect r, u32 color) { // hình tròn đặc, viền mịn
    gui_lock();
    DC *d = dc_get(h);
    if (dc_begin(d) && d->s->bpp == 32) {
        const Rect q = srect(d, r.l, r.t, r.r, r.b); const double cx = (q.l + q.r) / 2., cy = (q.t + q.b) / 2., rx = (q.r - q.l) / 2., ry = (q.b - q.t) / 2.; const u32 c = rgb_pix(color);
        for (int i = 0; i < d->eff.n; i++) {
            const Rect k = rect_and(q, d->eff.r[i]);
            for (int y = k.t; y < k.b; y++) for (int x = k.l; x < k.r; x++) {
                const double dx = (x + .5 - cx) / rx, dy = (y + .5 - cy) / ry, m = (1 - sqrt(dx * dx + dy * dy)) * MIN(rx, ry) + .5; const u32 a = m >= 1 ? 256 : m <= 0 ? 0 : (u32)(m * 256);
                u32 *p = (u32 *)(void *)(d->s->top + (ptrdiff_t)y * d->s->pitch) + x;
                if (a) *p = (((c & 0xff00ff) * a + (*p & 0xff00ff) * (256 - a)) >> 8 & 0xff00ff) | (((c & 0xff00) * a + (*p & 0xff00) * (256 - a)) >> 8 & 0xff00) | (*p & 0xff000000);
            }
        }
        dc_done(d, q, false);
    }
    gui_unlock();
}
u32 gdi_text_color_of(u64 h) { gui_lock(); const DC *d = dc_get(h); const u32 r = d ? d->st.text : 0; gui_unlock(); return r; }
void gdi_back_color(u64 h, u32 color) { gui_lock(); DC *d = dc_get(h); if (d) d->st.bk = color & 0xffffff; gui_unlock(); }
void gdi_draw_bitmap(u64 h, u64 hbm, Rect to) { // như gdi_blit_bitmap, nhưng theo alpha nếu ảnh có dùng tới
    gui_lock();
    const Surf *s = surf_from_bitmap(hbm); bool alpha = false;
    for (int y = 0; s && s->fmt == F32 && y < s->h && !alpha; y++) { const u32 *p = (const u32 *)(const void *)(s->top + (ptrdiff_t)y * s->pitch); for (int x = 0; x < s->w; x++) alpha |= p[x] >> 24 != 0; }
    if (s) gdi_draw_surf(h, s, to, alpha);
    gui_unlock();
}
void gdi_draw_part(u64 h, const Surf *s, Rect from, Rect to, u32 level) { // một mảnh của ảnh có alpha; level 256: đậm hẳn
    gui_lock();
    DC *d = dc_get(h);
    if (s && dc_begin(d)) { const Rect r = srect(d, to.l, to.t, to.r, to.b); blit(d, r, &(Source){ .s = s }, from, false, false, 0xcc, M_ALPHA, MIN(level, 255u) | 256, NULL, true); dc_done(d, r, false); }
    gui_unlock();
}

// ==== cho nt_gdiplus.c, nt_themshell.c: nét chữ theo đơn vị của phông, vẽ từng hàng vào DC, đa giác thành vùng ====
typedef struct { float x[3], y[3]; u8 op; } GSeg; // giống Seg của font.c
_Static_assert(sizeof(GSeg) == sizeof(Seg), "GSeg");
bool gfont_find(const u16 *name, int weight, bool italic, bool loose, const void **face, int *upem, int *asc, int *desc, int *line, bool *bold, bool *slant) { // loose: tên lạ thì lấy phông gần nhất. bold, slant: kiểu mà mặt chữ đã có sẵn
    LogFont lf = { .height = -16, .weight = weight, .italic = italic }; const struct Subst *sub = NULL; bool ok = false; if (!name || wlen(name) > 31) return false;
    memcpy(lf.face, name, wlen(name) * 2); gui_lock(); fonts_scan();
    FontFace *f = NULL; for (int i = 0; i < face_n && !f; i++) if (!faces[i]->dead && face_named(faces[i], name)) f = faces[i];
    if (f || loose || subst_of(name)) f = font_pick(&lf, &sub);
    if (f) {
        *face = f; *upem = sub ? 2048 : f->upem; *asc = sub ? sub->asc : f->win_asc; *desc = sub ? sub->desc : f->win_desc; ok = true; *bold = f->weight >= 600; *slant = f->italic;
        int gap = sub ? 0 : f->gap - (f->win_asc + f->win_desc - f->asc - f->desc); if (sub) design_metric(sub, asc, desc, &gap); *line = *asc + *desc + MAX(gap, 0);
    }
    gui_unlock(); return ok;
}
int gfont_glyph(const void *face, u32 ch, bool gid, GSeg **out, double *advance, u32 *index) { // toạ độ theo em = 1, y hướng lên. Mượn phông khác khi thiếu chữ. Trả về số đoạn, *out thì free()
    FontFace *f = (FontFace *)(uintptr_t)face; Outline o = { 0 }; gui_lock();
    u32 g = gid ? ch : face_gid(f, ch); if (!g && !gid && ch > 32) { FontFace *b = borrow_face(ch, 1); if (b) f = b, g = face_gid(b, ch); }
    if (index) *index = f == face ? g : 0;
    const float k = 1.f / (float)f->upem; if (advance) *advance = face_advance(f, g) * (double)k;
    if (out) { face_outline(f, g, &o); for (int i = 0; i < o.n; i++) for (int j = 0; j < 3; j++) o.s[i].x[j] *= k, o.s[i].y[j] *= k; *out = (GSeg *)(void *)o.s; }
    gui_unlock(); return o.n;
}
int gfont_families(u16 (*out)[32], int max) { // tên họ, không lặp
    int n = 0; gui_lock(); fonts_scan();
    for (int i = 0; i < face_n; i++) { const FontFace *f = faces[i]; if (f->dead || !f->name_n || wlen(f->names[0]) > 31) continue; int k = 0; while (k < n && !wsame(out[k], f->names[0])) k++; if (k == n && n < max) memcpy(out[n++], f->names[0], wlen(f->names[0]) * 2 + 2); }
    gui_unlock(); return n;
}
int gfont_add(const char *host, const void *mem, size_t n, u16 (*names)[32], int max) { // nạp phông riêng; trả về số họ mới, tên ghi ra names
    gui_lock(); fonts_scan(); const int was = face_n; int got = 0, count = 0; if (host) font_add_path(host); else font_add_mem(mem, n, &count);
    for (int i = 0; i < face_n; i++) { const FontFace *f = faces[i]; const bool mine = i >= was || (host && f->file->path && !strcmp(f->file->path, host)); if (!mine || !f->name_n || wlen(f->names[0]) > 31) continue; int k = 0; while (k < got && !wsame(names[k], f->names[0])) k++; if (k == got && got < max) memcpy(names[got++], f->names[0], wlen(f->names[0]) * 2 + 2); }
    gui_unlock(); return got;
}
bool gfont_of(u64 hfont, u64 hdc, void *logfontw) { gui_lock(); DC *d = hdc ? dc_get(hdc) : NULL; const Obj *o = obj_typed(d ? d->st.font : hfont, T_FONT); if (o) memcpy(logfontw, &o->font, sizeof(LogFont)); gui_unlock(); return o != NULL; }
bool gdi_dc_box(u64 hdc, Rect *r) { // vùng thấy được, theo điểm ảnh của DC. false: DC sai
    gui_lock(); DC *d = dc_get(hdc); if (d) { *r = (Rect){ 0, 0, 0, 0 }; if (dc_begin(d)) { *r = rgn_box(&d->eff); *r = rect_move(*r, -d->org.x, -d->org.y); } } gui_unlock(); return d != NULL;
}
bool gdi_paint_rows(u64 hdc, Rect box, void (*row)(void *who, int x, int y, int n, u32 *px), void *who) { // row sửa px (0x??RRGGBB) tại chỗ; toạ độ theo điểm ảnh của DC
    gui_lock(); DC *d = dc_get(hdc); const bool ok = dc_begin(d);
    if (ok) {
        const Rect at = rect_move(box, d->org.x, d->org.y);
        for (int i = 0; i < d->eff.n; i++) {
            const Rect r = rect_and(d->eff.r[i], at); if (rect_empty(r)) continue;
            for (int y = r.t; y < r.b; y++) for (int x = r.l; x < r.r; x += 4096) {
                const int n = MIN(r.r - x, 4096); if (d->s->fmt == F32) { row(who, x - d->org.x, y - d->org.y, n, (u32 *)(void *)surf_row(d->s, y) + x); continue; }
                row_load(d->s, x, y, n, row_a, NULL); row(who, x - d->org.x, y - d->org.y, n, row_a); row_store(d->s, x, y, n, row_a);
            }
        }
        dc_done(d, at, false);
    }
    gui_unlock(); return ok;
}
void gdi_poly_rgn(const double *xy, const int *count, int rings, bool winding, Rgn *out) { // mỗi vòng tự khép, tô theo tâm điểm ảnh
    Edges g = { 0 }; const Dp *p = (const Dp *)(const void *)xy;
    for (int i = 0; i < rings; p += count[i++]) for (int k = 0; k < count[i]; k++) edge_add(&g, p[k], p[(k + 1) % count[i]]);
    edges_fill(&g, winding, out);
}
#include "nt_meta.c"
