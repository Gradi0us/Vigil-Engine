// Điều khiển của comctl32: danh sách ảnh, thanh tiến độ, thanh kéo, thanh trạng thái, nút tăng giảm, thẻ, tiêu đề cột, danh sách nhiều cột, cây, liên kết, thanh công cụ, chú giải.
// nt_ctl.c gộp tệp này vào cuối.
#ifdef GUI_PARTS

static u64 text_len(const u16 *s, bool uni) { return !s ? 0 : uni ? wlen(s) : w2a(s, -1, NULL, 0); }
static void own_timer(u32 h, u64 id, u32 ms) { gcall(api_address("user32", ms ? "SetTimer" : "KillTimer"), 4, (u64)h, id, (u64)ms, (u64)0); } // ms = 0: tắt
static u32 owner_of(u32 h) { return parent_of(h, NULL); }
static u64 ctl_font(const Win *w) { return w->font ? w->font : gdi_stock(17); }
static bool is_text(u64 p) { return p >= 0x10000 && p != ~0ull; } // không phải NULL, số, hay LPSTR_TEXTCALLBACK
static u64 font_px(const u16 *face, int height, int weight); // nt_dlg.c

// ==== danh sách ảnh ====
// HIMAGELIST là một số, không phải con trỏ, nên giá trị rác từ chương trình không làm hỏng gì.
typedef struct { bool used; int w, h, n, cap; Surf **pic; u32 back; } Images;
static Images *image_lists[4096]; static int image_list_n;
enum { IMAGES = 0xa0000 };
static Images *images_get(u64 h) { const u64 i = (h - IMAGES) / 8; return h >= IMAGES && !(h & 7) && i < (u64)image_list_n && image_lists[i]->used ? image_lists[i] : NULL; }
static u64 images_new(int w, int h) {
    if (w <= 0 || h <= 0 || w > 1024 || h > 1024) return 0;
    gui_lock();
    int i = 0; while (i < image_list_n && image_lists[i]->used) i++;
    if (i == image_list_n && i < 4096 && (image_lists[i] = calloc(1, sizeof(Images)))) image_list_n++;
    if (i < image_list_n) *image_lists[i] = (Images){ .used = true, .w = w, .h = h, .back = ~0u };
    gui_unlock();
    return i < image_list_n ? IMAGES + (u64)i * 8 : 0;
}
static int images_push(Images *g, Surf *s) {
    if (!s) return -1;
    if (g->n == g->cap) { const int cap = g->cap ? g->cap * 2 : 16; Surf **p = realloc(g->pic, (size_t)cap * sizeof(*p)); if (!p) return -1; g->pic = p; g->cap = cap; }
    g->pic[g->n] = s;
    return g->n++;
}
static void images_drop(Images *g, int from, int to) { for (int i = from; i < to; i++) surf_unref(g->pic[i]); if (g->n > to) memmove(g->pic + from, g->pic + to, (size_t)(g->n - to) * sizeof(*g->pic)); g->n -= to - from; }
static Surf *images_cut(const Images *g, const Surf *s, const Surf *mask, int x, u32 key) { // một ô của dải ảnh. key: màu trong suốt, ~0 nếu không có
    Surf *o = surf_new(g->w, g->h), *m = mask && o ? surf_new(g->w, g->h) : NULL; bool alpha = false;
    if (!o) return NULL;
    surf_stretch(o, (Rect){ -x, 0, s->w - x, s->h }, s, false);
    if (m) surf_stretch(m, (Rect){ -x, 0, mask->w - x, mask->h }, mask, false);
    for (int pass = 0; pass < 2; pass++) for (int y = 0; y < g->h; y++) {
        u32 *p = (u32 *)(void *)(o->top + (ptrdiff_t)y * o->pitch); const u32 *k = m ? (const u32 *)(const void *)(m->top + (ptrdiff_t)y * m->pitch) : NULL;
        for (int i = 0; i < g->w; i++) {
            if (!pass) { alpha |= s->bpp == 32 && p[i] >> 24; continue; }
            const bool hole = y >= s->h || x + i >= s->w || (k && k[i] & 0xffffff && !alpha) || (key != ~0u && (p[i] & 0xffffff) == key);
            const u32 a = hole ? 0 : alpha ? p[i] >> 24 : 255, rb = (p[i] & 0xff00ff) * a + 0x800080, gg = (p[i] >> 8 & 255) * a + 0x80;
            p[i] = !a ? 0 : a == 255 ? p[i] | 0xff000000 : a << 24 | (rb >> 8 & 0xff00ff) | (gg & 0xff00);
        }
    }
    surf_unref(m);
    return o;
}
static int images_add(u64 list, u64 hbm, u64 hmask, u32 key) { // key: ~0 không có, 0xff000000 lấy màu ở góc ảnh
    int first = -1;
    gui_lock();
    Images *g = images_get(list); const Surf *s = surf_from_bitmap(hbm), *m = surf_from_bitmap(hmask);
    if (g && s) {
        if (key == 0xff000000u) { Surf *t = surf_new(s->w, s->h); if (t) surf_stretch(t, (Rect){ 0, 0, s->w, s->h }, s, false), key = *(u32 *)(void *)t->top & 0xffffff; surf_unref(t); }
        else if (key != ~0u) key = rgb_pix(key);
        for (int x = 0; x == 0 || x + g->w <= s->w; x += g->w) { const int i = images_push(g, images_cut(g, s, m, x, key)); if (first < 0) first = i; if (i < 0) break; }
    }
    gui_unlock();
    return first;
}
static void images_draw(u64 list, int i, u64 dc, int x, int y, int w, int h, u32 style) { // style: 1 nền trong suốt, 2 mờ 25%, 4 mờ 50%
    gui_lock();
    const Images *g = images_get(list);
    if (g && i >= 0 && i < g->n) {
        if (!w) w = g->w;
        if (!h) h = g->h;
        if (!(style & 1) && g->back != ~0u) gdi_fill_color(dc, (Rect){ x, y, x + w, y + h }, g->back);
        gdi_draw_part(dc, g->pic[i], (Rect){ 0, 0, g->w, g->h }, (Rect){ x, y, x + w, y + h }, style & 4 ? 128 : style & 2 ? 192 : 256);
    }
    gui_unlock();
}
#define LIST(...) { gui_lock(); Images *g = images_get(arg(c, 0)); u64 r = 0; if (g) { __VA_ARGS__; } gui_unlock(); return r; }
API(comctl32_ImageList_Create) { return images_new(I32(0), I32(1)); }
API(comctl32_ImageList_Destroy) LIST(images_drop(g, 0, g->n); free(g->pic); *g = (Images){ 0 }; r = 1)
API(comctl32_ImageList_Add) { return (u64)(i64)images_add(arg(c, 0), arg(c, 1), arg(c, 2), ~0u); }
API(comctl32_ImageList_AddMasked) { return (u64)(i64)images_add(arg(c, 0), arg(c, 1), 0, U32(2)); }
API(comctl32_ImageList_Replace) LIST(const int i = I32(1); const Surf *s = surf_from_bitmap(arg(c, 2)); Surf *o = s && i >= 0 && i < g->n ? images_cut(g, s, surf_from_bitmap(arg(c, 3)), 0, ~0u) : NULL; if (o) surf_unref(g->pic[i]), g->pic[i] = o, r = 1)
API(comctl32_ImageList_ReplaceIcon) { // (danh sách, chỗ hay -1, biểu tượng)
    int i = I32(1);
    gui_lock();
    Images *g = images_get(arg(c, 0)); const Surf *s = gui_icon_surf(arg(c, 2)); Surf *o = g && s ? surf_new(g->w, g->h) : NULL;
    if (!o) i = -1;
    else { surf_stretch(o, (Rect){ 0, 0, g->w, g->h }, s, true); if (i >= 0 && i < g->n) surf_unref(g->pic[i]), g->pic[i] = o; else i = images_push(g, o); }
    gui_unlock();
    return (u64)(i64)i;
}
API(comctl32_ImageList_GetImageCount) LIST(r = (u64)g->n)
API(comctl32_ImageList_SetImageCount) LIST(const int n = I32(1); if (n >= 0 && n < g->n) images_drop(g, n, g->n); while (g->n < n && n <= 65536 && images_push(g, surf_new(g->w, g->h)) >= 0) {} r = 1)
API(comctl32_ImageList_GetIconSize) LIST(if (P(i32, 1) && P(i32, 2)) *P(i32, 1) = g->w, *P(i32, 2) = g->h, r = 1)
API(comctl32_ImageList_SetIconSize) LIST(images_drop(g, 0, g->n); g->w = MIN(MAX(I32(1), 1), 1024); g->h = MIN(MAX(I32(2), 1), 1024); r = 1)
API(comctl32_ImageList_Remove) LIST(const int i = I32(1); if (i < g->n) images_drop(g, MAX(i, 0), i < 0 ? g->n : i + 1), r = 1)
API(comctl32_ImageList_SetBkColor) LIST(r = g->back; g->back = U32(1))
API(comctl32_ImageList_GetBkColor) LIST(r = g->back)
API(comctl32_ImageList_Draw) { images_draw(arg(c, 0), I32(1), arg(c, 2), I32(3), I32(4), 0, 0, U32(5)); return images_get(arg(c, 0)) != NULL; }
API(comctl32_ImageList_DrawEx) { images_draw(arg(c, 0), I32(1), arg(c, 2), I32(3), I32(4), I32(5), I32(6), U32(9)); return images_get(arg(c, 0)) != NULL; }
API(comctl32_ImageList_DrawIndirect) { // IMAGELISTDRAWPARAMS
    const i32 *k = P(i32, 0); u64 list, dc;
    if (!k) return 0;
    memcpy(&list, k + 2, 8); memcpy(&dc, k + 6, 8);
    images_draw(list, k[4], dc, k[8], k[9], k[10], k[11], (u32)k[16]);
    return images_get(list) != NULL;
}
API(comctl32_ImageList_Duplicate) LIST(r = images_new(g->w, g->h); Images *o = images_get(r); for (int i = 0; o && i < g->n; i++) images_push(o, surf_ref(g->pic[i])))
API(comctl32_ImageList_GetIcon) LIST(const int i = I32(1); if (i >= 0 && i < g->n) r = gui_icon_from(surf_ref(g->pic[i])))
API(comctl32_ImageList_GetImageInfo) LIST(u8 *o = P(u8, 2); if (o && I32(1) >= 0 && I32(1) < g->n) { const Rect q = { 0, 0, g->w, g->h }; memset(o, 0, 40); memcpy(o + 24, &q, 16); r = 1; })
#undef LIST
static u64 images_load(Cpu *c, bool wide) { // (inst, tên, cx, nới, màu trong suốt, loại, cờ)
    const u64 b = gcall(api_address("user32", wide ? "LoadImageW" : "LoadImageA"), 6, arg(c, 0), arg(c, 1), (u64)0, (u64)0, (u64)0, (u64)U32(6)); int h = 0; const int w = I32(2);
    gui_lock(); const Surf *s = surf_from_bitmap(b); if (s) h = s->h; gui_unlock();
    const u64 r = h ? images_new(w ? w : h, h) : 0;
    if (r) images_add(r, b, 0, U32(4));
    if (b) gcall(api_address("gdi32", "DeleteObject"), 1, b);
    return r;
}
API(comctl32_ImageList_LoadImageA) { return images_load(c, false); }
API(comctl32_ImageList_LoadImageW) { return images_load(c, true); }

// Mở đầu chung của các điều khiển: lấy cửa sổ, phông, và cấp dữ liệu riêng.
#define CONTROL(T, release) \
    u64 r = 0; Win *w = win_get(h); \
    if (!w) return 0; \
    if (!w->ctl) { if (!(w->ctl = calloc(1, sizeof(T)))) return 0; w->ctl_free = release; } \
    T *t = w->ctl; \
    if (msg == WM_ERASEBKGND) return 1

// ==== thanh tiến độ ====
typedef struct { bool ready; int lo, hi, pos, step, state; u32 color, back; } Progress; // color, back: 0xff000000 là mặc định
static u64 progress_proc(u32 h, u32 msg, u64 wp, u64 lp, bool uni) {
    CONTROL(Progress, NULL);
    if (font_msg(h, w, msg, wp, lp, &r)) return r;
    if (!t->ready) *t = (Progress){ .ready = true, .hi = 100, .step = 10, .state = 1, .color = 0xff000000, .back = 0xff000000 };
    int old = t->pos; const bool vert = w->style & 4;
    switch (msg) {
    case WM_PAINT: {
        Paint ps; const u64 dc = begin_paint(h, &ps); const Rect b = client_box(w), in = { 1, 1, b.r - 1, b.b - 1 }; Rect k = in; const int run = vert ? height(in) : width(in);
        const u32 color = t->color != 0xff000000 ? t->color : t->state == 2 ? 0x2626da : t->state == 3 ? 0x00b9ff : 0x25b006;
        int from = 0, to = t->hi > t->lo ? (int)((double)(t->pos - t->lo) / (t->hi - t->lo) * run + .5) : 0;
        if (w->style & 8) { const int len = MAX(run / 4, 8), at = (int)((i64)(screen_ms() / 6) % (run + len)) - len; from = MAX(at, 0); to = MIN(at + len, run); } // PBS_MARQUEE
        if (vert) k.b = in.b - from, k.t = in.b - to; else k.r = in.l + to, k.l = in.l + from;
        gdi_fill_color(dc, b, t->back != 0xff000000 ? t->back : 0xe6e6e6); outline(dc, b, 0xbcbcbc); gdi_fill_color(dc, k, color);
        close_dc(dc);
        return 0; }
    case WM_TIMER: redraw(h); return 0;
    case 0x401: r = (u64)(t->lo & 0xffff) | (u64)(t->hi & 0xffff) << 16; t->lo = (u16)lp; t->hi = (u16)(lp >> 16); redraw(h); return r;
    case 0x402: t->pos = MIN(MAX((i32)wp, t->lo), t->hi); break;
    case 0x403: t->pos = MIN(MAX(t->pos + (i32)wp, t->lo), t->hi); break;
    case 0x404: old = t->step; t->step = (i32)wp; return (u32)old;
    case 0x405: t->pos += t->step; if (t->pos > t->hi) t->pos = t->lo + t->pos - t->hi; t->pos = MAX(t->pos, t->lo); break;
    case 0x406: t->lo = (i32)wp; t->hi = (i32)lp; t->pos = MIN(MAX(t->pos, t->lo), t->hi); redraw(h); return 0;
    case 0x407: if (lp) ((i32 *)lp)[0] = t->lo, ((i32 *)lp)[1] = t->hi; return (u32)(wp ? t->lo : t->hi);
    case 0x408: return (u32)t->pos;
    case 0x409: r = t->color; t->color = (u32)lp; redraw(h); return r;
    case 0x2001: r = t->back; t->back = (u32)lp; redraw(h); return r;
    case 0x40a: own_timer(h, 1, wp ? MAX((u32)lp, 30u) : 0); return 1;
    case 0x40d: return (u32)t->step;
    case 0x410: old = t->state; t->state = (int)wp; redraw(h); return (u32)old;
    case 0x411: return (u32)t->state;
    default: return def_proc(h, msg, wp, lp, uni);
    }
    if (old != t->pos) redraw(h);
    return (u32)old;
}

// ==== thanh kéo ====
typedef struct { bool ready, drag; int lo, hi, pos, line, page, freq, sel0, sel1, len, n, *tic, grab; } Slider;
static void slider_free(Win *w) { free(((Slider *)w->ctl)->tic); }
static Rect sl_channel(const Win *w) {
    const Rect b = client_box(w); const bool v = w->style & 2; const int mid = (v ? b.r : b.b) / 2 - 2, at = w->style & 0x18 ? mid : w->style & 4 ? 16 : 9;
    return v ? (Rect){ at, 8, at + 4, b.b - 8 } : (Rect){ 8, at, b.r - 8, at + 4 };
}
static int sl_x(const Win *w, const Slider *t, int pos) { const Rect c = sl_channel(w); const int run = MAX((w->style & 2 ? height(c) : width(c)) - 10, 0); return (int)((i64)(pos - t->lo) * run / MAX(t->hi - t->lo, 1)); }
static Rect sl_thumb(const Win *w, const Slider *t) {
    const Rect c = sl_channel(w); const int at = sl_x(w, t, t->pos), len = t->len ? t->len : 19;
    return w->style & 2 ? (Rect){ c.l + 2 - len / 2, c.t + at, c.l + 3 + len / 2, c.t + at + 10 } : (Rect){ c.l + at, c.t + 2 - len / 2, c.l + at + 10, c.t + 3 + len / 2 };
}
static void sl_tell(u32 h, const Win *w, int code, int pos) { const u32 p = owner_of(h); if (p) bar_send(p, w->style & 2 ? WM_VSCROLL : WM_HSCROLL, code, pos, h); }
static void sl_ticks(Slider *t) { free(t->tic); t->tic = NULL; t->n = 0; const int k = MAX(t->freq, 1), n = (t->hi - t->lo) / k; if (n > 0 && n < 4096 && (t->tic = malloc((size_t)n * sizeof(int)))) for (int i = 1; i <= n; i++) if (t->lo + i * k < t->hi) t->tic[t->n++] = t->lo + i * k; }
static void sl_move(u32 h, Win *w, Slider *t, int pos, int code) { pos = MIN(MAX(pos, t->lo), t->hi); if (pos != t->pos) t->pos = pos, redraw(h); sl_tell(h, w, code, code == 4 || code == 5 ? pos : 0); }
static u64 trackbar_proc(u32 h, u32 msg, u64 wp, u64 lp, bool uni) {
    CONTROL(Slider, slider_free);
    if (font_msg(h, w, msg, wp, lp, &r)) return r;
    const bool v = w->style & 2; const Pt p = at_lp(lp);
    if (!t->ready) *t = (Slider){ .ready = true, .hi = 100, .line = 1, .page = 20, .freq = 1 };
    switch (msg) {
    case WM_PAINT: {
        Paint ps; const u64 dc = begin_paint(h, &ps); const Rect b = client_box(w), c = sl_channel(w), k = sl_thumb(w, t);
        gdi_fill(dc, b, owner_color(w, WM_CTLCOLORSTATIC, dc));
        gdi_fill_color(dc, c, 0xeaeaea); outline(dc, c, 0xd6d6d6);
        if (w->style & 0x20 && t->sel1 > t->sel0) { const int a = 5 + sl_x(w, t, t->sel0), z = 5 + sl_x(w, t, t->sel1); gdi_fill_color(dc, v ? (Rect){ c.l + 1, c.t + a, c.r - 1, c.t + z } : (Rect){ c.l + a, c.t + 1, c.l + z, c.b - 1 }, C_ACCENT); }
        if (!(w->style & 0x10)) for (int i = -2; i < t->n; i++) {
            const int at = 5 + sl_x(w, t, i == -2 ? t->lo : i == -1 ? t->hi : t->tic[i]), len = i < 0 ? 4 : 3;
            for (int side = 0; side < 2; side++) { // 0: dưới hoặc phải
                if (!(w->style & 8) && side != (w->style & 4 ? 1 : 0)) continue;
                const int o = side ? (v ? k.l : k.t) - 2 - len : (v ? k.r : k.b) + 2;
                gdi_fill_color(dc, v ? (Rect){ o, c.t + at, o + len, c.t + at + 1 } : (Rect){ c.l + at, o, c.l + at + 1, o + len }, 0xa0a0a0);
            }
        }
        if (!(w->style & 0x80)) gdi_fill_color(dc, k, w->style & WS_DISABLED ? 0xcccccc : t->drag ? 0x505050 : C_ACCENT);
        if (focus == w) gdi_focus(dc, b);
        close_dc(dc);
        return 0; }
    case WM_GETDLGCODE: return 1;
    case WM_SETFOCUS: case WM_KILLFOCUS: case WM_ENABLE: case WM_SIZE: redraw(h); return 0;
    case WM_LBUTTONDOWN: {
        const Rect k = sl_thumb(w, t); const bool less = v ? p.y < k.t : p.x < k.l;
        set_focus(h);
        if (rect_has(k, p.x, p.y)) t->drag = true, t->grab = v ? p.y - k.t : p.x - k.l, grab(w), redraw(h);
        else sl_move(h, w, t, t->pos + (less ? -t->page : t->page), less ? 2 : 3), sl_tell(h, w, 8, 0);
        return 0; }
    case WM_MOUSEMOVE:
        if (t->drag) {
            const Rect c = sl_channel(w); const int run = MAX((v ? height(c) : width(c)) - 10, 1), at = (v ? p.y - c.t : p.x - c.l) - t->grab, pos = MIN(MAX(t->lo + (int)(((i64)at * (t->hi - t->lo) + run / 2) / run), t->lo), t->hi);
            if (pos != t->pos) sl_move(h, w, t, pos, 5);
        }
        return 0;
    case WM_LBUTTONUP: if (t->drag) { t->drag = false; ungrab(w); redraw(h); sl_tell(h, w, 4, t->pos); sl_tell(h, w, 8, 0); } return 0;
    case WM_CAPTURECHANGED: t->drag = false; return 0;
    case WM_MOUSEWHEEL: sl_move(h, w, t, t->pos + ((i16)(wp >> 16) > 0 ? 1 : -1) * MAX(t->line, 1) * (v ? -1 : 1), 5); sl_tell(h, w, 8, 0); return 0;
    case WM_KEYDOWN: {
        const int d = wp == 0x25 || wp == 0x26 ? -t->line : wp == 0x27 || wp == 0x28 ? t->line : wp == 0x21 ? -t->page : wp == 0x22 ? t->page : 0;
        if (d) sl_move(h, w, t, t->pos + d, wp == 0x21 ? 2 : wp == 0x22 ? 3 : d < 0 ? 0 : 1);
        else if (wp == 0x24) sl_move(h, w, t, t->lo, 6);
        else if (wp == 0x23) sl_move(h, w, t, t->hi, 7);
        return 0; }
    case WM_KEYUP: if (wp >= 0x21 && wp <= 0x28) sl_tell(h, w, 8, 0); return 0;
    case 0x400: return (u32)t->pos;
    case 0x401: return (u32)t->lo;
    case 0x402: return (u32)t->hi;
    case 0x403: return wp < (u64)t->n ? (u32)t->tic[wp] : ~0u;
    case 0x404: { int *q = realloc(t->tic, (size_t)(t->n + 1) * sizeof(int)); if (q) t->tic = q, q[t->n++] = (i32)lp; redraw(h); return q != NULL; }
    case 0x405: case 0x422: t->pos = MIN(MAX((i32)lp, t->lo), t->hi); redraw(h); return 0;
    case 0x406: t->lo = (i16)lp; t->hi = (i16)(lp >> 16); break;
    case 0x407: t->lo = (i32)lp; break;
    case 0x408: t->hi = (i32)lp; break;
    case 0x409: t->n = 0; redraw(h); return 0;
    case 0x40a: t->sel0 = (i16)lp; t->sel1 = (i16)(lp >> 16); redraw(h); return 0;
    case 0x40b: t->sel0 = (i32)lp; redraw(h); return 0;
    case 0x40c: t->sel1 = (i32)lp; redraw(h); return 0;
    case 0x410: return w->style & 0x10 ? 0 : (u64)t->n + 2;
    case 0x411: return (u32)t->sel0;
    case 0x412: return (u32)t->sel1;
    case 0x413: t->sel0 = t->sel1 = 0; redraw(h); return 0;
    case 0x414: t->freq = (int)wp; sl_ticks(t); redraw(h); return 0;
    case 0x415: r = (u32)t->page; t->page = (i32)lp; return r;
    case 0x416: return (u32)t->page;
    case 0x417: r = (u32)t->line; t->line = (i32)lp; return r;
    case 0x418: return (u32)t->line;
    case 0x419: if (lp) *(Rect *)lp = sl_thumb(w, t); return 0;
    case 0x41a: if (lp) *(Rect *)lp = sl_channel(w); return 0;
    case 0x41b: t->len = (int)wp; redraw(h); return 0;
    case 0x41c: return t->len ? (u64)t->len : 19;
    default: return def_proc(h, msg, wp, lp, uni);
    }
    t->page = MAX((t->hi - t->lo) / 5, 1); // khoảng vừa đổi
    if (w->style & 1) sl_ticks(t);
    t->pos = MIN(MAX(t->pos, t->lo), t->hi);
    redraw(h);
    return 0;
}

// ==== thanh trạng thái ====
typedef struct { int n, edge[64], min; u16 *text[65]; u32 kind[65]; u64 icon[65]; bool simple; } Status; // ô 64 (SB_SIMPLEID 255) là dòng đơn
static void status_free(Win *w) { Status *t = w->ctl; for (int i = 0; i < 65; i++) if (!(t->kind[i] & 0x1000)) free(t->text[i]); }
static Rect sb_part(const Win *w, const Status *t, int i) {
    const Rect b = client_box(w); const int l = i ? t->edge[i - 1] + 2 : 0, far = b.r - (w->style & 0x100 && i == t->n - 1 ? 14 : 0), e = t->edge[i] >= 0 ? t->edge[i] : far;
    return (Rect){ l, 2, MAX(e, l), b.b };
}
static u64 statusbar_proc(u32 h, u32 msg, u64 wp, u64 lp, bool uni) {
    CONTROL(Status, status_free);
    const int k = (int)wp & 255, at = k == 255 ? 64 : MIN(k, 63);
    if (msg == WM_GETFONT) return w->font;
    if (!t->n) t->n = 1, t->edge[0] = -1;
    switch (msg) {
    case WM_CREATE: t->text[0] = wdup(w->title); return 0;
    case WM_SETFONT: w->font = wp; // fall through
    case WM_SIZE: { // tự nằm ở đáy cửa sổ cha
        const u32 p = owner_of(h); int pw, ph; const int H = MAX(gdi_font_info(ctl_font(w)).height + 7, t->min + 4);
        if (p && !(w->style & 4) && gui_client_size(p, &pw, &ph) && (width(w->wr) != pw || height(w->wr) != H || w->wr.t != ph - H)) set_pos(h, 0, 0, ph - H, pw, H, NOZORDER | NOACTIVATE);
        redraw(h);
        return 0; }
    case WM_PAINT: {
        Paint ps; const u64 dc = begin_paint(h, &ps); const Rect b = client_box(w);
        gdi_fill_color(dc, b, C_FACE); gdi_fill_color(dc, (Rect){ 0, 0, b.r, 1 }, 0xd7d7d7); gdi_select(dc, ctl_font(w));
        for (int i = 0; i < (t->simple ? 1 : t->n); i++) {
            const int j = t->simple ? 64 : i; Rect q = t->simple ? (Rect){ 0, 2, b.r, b.b } : sb_part(w, t, i);
            if (t->kind[j] & 0x1000) { DrawItem d = { 0, (u32)w->id, (u32)i, 0, 0, 0, h, dc, q, (u64)t->text[j] }; const u32 p = owner_of(h); if (p) send(p, WM_DRAWITEM, w->id, &d); } // SBT_OWNERDRAW
            else {
                u16 *s = wdup(t->text[j]), *part[3] = { s, NULL, NULL }; int m = 0;
                if (t->icon[j]) gui_icon_draw(dc, t->icon[j], (Rect){ q.l + 3, (q.t + q.b) / 2 - 8, q.l + 19, (q.t + q.b) / 2 + 8 }), q.l += 20;
                for (u16 *z = s; z && *z; z++) if (*z == '\t' && m < 2) *z = 0, part[++m] = z + 1; // dấu tab: phần sau canh giữa, rồi canh phải
                for (int g = 0; g <= m && s; g++) gdi_label(dc, part[g], (Rect){ q.l + 3, q.t, q.r - 2, q.b }, L_SINGLE | L_VCENTER | L_NOPREFIX | L_DOTS | (g == 1 ? L_CENTER : g == 2 ? L_RIGHT : 0), 0);
                free(s);
            }
            if (!t->simple && i < t->n - 1) gdi_fill_color(dc, (Rect){ t->edge[i], 4, t->edge[i] + 1, b.b - 3 }, 0xd7d7d7);
        }
        if (w->style & 0x100) for (int y = 0; y < 3; y++) for (int x = 0; x <= y; x++) gdi_fill_color(dc, (Rect){ b.r - 4 - x * 4, b.b - 12 + y * 4, b.r - 2 - x * 4, b.b - 10 + y * 4 }, 0xb8b8b8); // tay nắm đổi cỡ
        close_dc(dc);
        return 0; }
    case WM_SETTEXT: if (!(t->kind[0] & 0x1000)) free(t->text[0]); t->kind[0] = 0; t->text[0] = text_arg(lp, uni); redraw(h); return 1;
    case WM_GETTEXT: return text_give(t->text[0], lp, (int)wp, uni);
    case WM_GETTEXTLENGTH: return text_len(t->text[0], uni);
    case 0x401: case 0x40b: if (!(t->kind[at] & 0x1000)) free(t->text[at]); t->kind[at] = (u32)wp & 0xff00; t->text[at] = wp & 0x1000 ? (u16 *)lp : text_arg(lp, msg == 0x40b); redraw(h); return 1;
    case 0x402: case 0x40d: case 0x403: case 0x40c: {
        const bool wide = msg == 0x40d || msg == 0x40c, own = t->kind[at] & 0x1000; const u64 n = own ? 0 : text_len(t->text[at], wide);
        if (lp && !own && (msg == 0x402 || msg == 0x40d)) text_give(t->text[at], lp, (int)n + 1, wide);
        return n | (u64)t->kind[at] << 16; }
    case 0x404: t->n = MIN(MAX((int)wp, 1), 64); for (int i = 0; lp && i < t->n; i++) t->edge[i] = ((i32 *)lp)[i]; redraw(h); return 1;
    case 0x406: for (int i = 0; lp && i < MIN((int)wp, t->n); i++) ((i32 *)lp)[i] = t->edge[i]; return (u64)t->n;
    case 0x407: if (lp) ((i32 *)lp)[0] = 0, ((i32 *)lp)[1] = 2, ((i32 *)lp)[2] = 2; return 1;
    case 0x408: t->min = (int)wp; return 0;
    case 0x409: t->simple = wp; redraw(h); return 1;
    case 0x40a: if (at >= t->n || !lp) return 0; *(Rect *)lp = sb_part(w, t, at); return 1;
    case 0x40e: return t->simple;
    case 0x40f: t->icon[at] = lp; redraw(h); return 1;
    case 0x414: return t->icon[at];
    case WM_NCHITTEST: r = def_proc(h, msg, wp, lp, uni); return r == 1 && w->style & 0x100 && (i16)lp - client_org(w).x > width(w->cr) - 14 ? 17 : r; // góc phải dưới: kéo đổi cỡ cửa sổ cha
    case WM_NCLBUTTONDOWN: { const u32 p = owner_of(h); return wp == 17 && p ? send(p, msg, wp, lp) : def_proc(h, msg, wp, lp, uni); }
    case WM_LBUTTONDOWN: notify_plain(h, -2); return 0;
    case WM_LBUTTONDBLCLK: notify_plain(h, -3); return 0;
    default: return def_proc(h, msg, wp, lp, uni);
    }
}

// ==== nút tăng giảm ====
typedef struct { bool ready; int lo, hi, pos, base, down; u32 buddy; } Spin; // lo: đầu "dưới", hi: đầu "trên"; hi có thể nhỏ hơn lo
static void spin_show(const Win *w, const Spin *t) { if (!(w->style & 2) || !t->buddy) return; char s[24]; snprintf(s, sizeof(s), t->base == 16 ? "0x%04X" : "%d", t->pos); u16 *u = a2wdup(s); send(t->buddy, WM_SETTEXT, 0, u); free(u); }
static bool spin_read(const Win *w, Spin *t) { // đọc số người dùng vừa gõ. false: không phải số hợp lệ
    char s[32] = "", *e;
    if (!(w->style & 2) || !t->buddy) return true;
    gui_send(t->buddy, WM_GETTEXT, sizeof(s), (u64)s, false);
    const long v = strtol(s, &e, t->base == 16 ? 16 : 10);
    if (e == s || v < MIN(t->lo, t->hi) || v > MAX(t->lo, t->hi)) return false;
    t->pos = (int)v;
    return true;
}
static void spin_place(u32 h, const Win *w, const Spin *t) { // nằm sát mép ô đi kèm, ô ấy hẹp lại
    const Win *b = win_get(t->buddy); enum { W = 17 };
    if (!b || !(w->style & 12) || b->parent != w->parent) return;
    const Rect q = b->wr; const bool right = w->style & 4;
    set_pos(t->buddy, 0, right ? q.l : q.l + W - 1, q.t, width(q) - W + 1, height(q), NOZORDER | NOACTIVATE);
    set_pos(h, 0, right ? q.r - W : q.l, q.t, W, height(q), NOZORDER | NOACTIVATE);
}
static void spin_step(u32 h, Win *w, Spin *t, int dir) { // dir: 1 nút trên
    spin_read(w, t);
    struct { NmHdr hdr; i32 pos, delta; } n = { .pos = t->pos, .delta = t->hi >= t->lo ? dir : -dir };
    if (wm_notify(h, -722, &n) || win_get(h) != w) return; // UDN_DELTAPOS
    const int lo = MIN(t->lo, t->hi), hi = MAX(t->lo, t->hi); const i64 p = (i64)t->pos + n.delta; const bool wrap = w->style & 1;
    t->pos = (int)(p > hi ? (wrap ? lo : hi) : p < lo ? (wrap ? hi : lo) : p);
    spin_show(w, t);
    const u32 up = owner_of(h), m = w->style & 0x40 ? WM_HSCROLL : WM_VSCROLL;
    if (up) bar_send(up, m, 4, t->pos, h), bar_send(up, m, 8, t->pos, h);
}
static u64 updown_proc(u32 h, u32 msg, u64 wp, u64 lp, bool uni) {
    CONTROL(Spin, NULL);
    const bool horz = w->style & 0x40; const Rect b = client_box(w); const Pt p = at_lp(lp);
    if (!t->ready) *t = (Spin){ .ready = true, .lo = 100, .hi = 0, .base = 10 };
    switch (msg) {
    case WM_CREATE:
        if (w->style & 0x10) { gui_lock(); for (Win *k = w->parent ? w->parent->child : NULL; k && k != w; k = k->next) t->buddy = k->h; gui_unlock(); spin_place(h, w, t); } // UDS_AUTOBUDDY: điều khiển tạo ngay trước
        return 0;
    case WM_PAINT: {
        Paint ps; const u64 dc = begin_paint(h, &ps); const u32 ink = w->style & WS_DISABLED ? 0xa0a0a0 : 0x404040;
        for (int i = 0; i < 2; i++) { // i = 0: trên hoặc phải
            const Rect k = horz ? (Rect){ i ? 0 : b.r / 2, 0, i ? b.r / 2 : b.r, b.b } : (Rect){ 0, i ? b.b / 2 : 0, b.r, i ? b.b : b.b / 2 }; const int cx = (k.l + k.r) / 2, cy = (k.t + k.b) / 2;
            gdi_fill_color(dc, k, t->down == i + 1 ? C_HOT : 0xf0f0f0); outline(dc, k, 0xb8b8b8);
            for (int j = 0; j < 3; j++) { const int d = i ? 2 - j : j, x = cx - 1 + (i ? j : 2 - j); gdi_fill_color(dc, horz ? (Rect){ x, cy - j, x + 1, cy + j + 1 } : (Rect){ cx - d, cy - 1 + j, cx + d + 1, cy + j }, ink); }
        }
        close_dc(dc);
        return 0; }
    case WM_LBUTTONDOWN: case WM_LBUTTONDBLCLK: t->down = horz ? (p.x < b.r / 2 ? 2 : 1) : p.y < b.b / 2 ? 1 : 2; grab(w); if (t->buddy) set_focus(t->buddy); redraw(h); own_timer(h, 1, 400); spin_step(h, w, t, t->down == 1 ? 1 : -1); return 0;
    case WM_TIMER: if (t->down) own_timer(h, 1, 60), spin_step(h, w, t, t->down == 1 ? 1 : -1); return 0;
    case WM_LBUTTONUP: case WM_CAPTURECHANGED: if (t->down) { t->down = 0; ungrab(w); own_timer(h, 1, 0); redraw(h); } return 0;
    case WM_ENABLE: redraw(h); return 0;
    case 0x465: t->lo = (i16)(lp >> 16); t->hi = (i16)lp; return 0;
    case 0x466: return (u64)(t->hi & 0xffff) | (u64)(t->lo & 0xffff) << 16;
    case 0x467: case 0x471: r = (u32)t->pos; t->pos = MIN(MAX(msg == 0x467 ? (i16)lp : (i32)lp, MIN(t->lo, t->hi)), MAX(t->lo, t->hi)); spin_show(w, t); return r;
    case 0x468: { const bool bad = !spin_read(w, t); return (u64)(t->pos & 0xffff) | (u64)bad << 16; }
    case 0x472: { const bool bad = !spin_read(w, t); if (lp) *(u32 *)lp = bad; return (u32)t->pos; }
    case 0x469: r = t->buddy; t->buddy = (u32)wp; spin_place(h, w, t); return r;
    case 0x46a: return t->buddy;
    case 0x46b: return 1;
    case 0x46d: r = (u32)t->base; t->base = wp == 16 ? 16 : 10; spin_show(w, t); return r;
    case 0x46e: return (u32)t->base;
    case 0x46f: t->lo = (i32)wp; t->hi = (i32)lp; return 0;
    case 0x470: if (wp) *(i32 *)wp = t->lo; if (lp) *(i32 *)lp = t->hi; return 0;
    default: return def_proc(h, msg, wp, lp, uni);
    }
}

// ==== thẻ ====
typedef struct { u16 *text; int image; u64 data; u32 state; Rect r; } TabItem;
typedef struct { bool ready; TabItem *it; int n, cap, cur, iw, ih, H, rows, padx, pady; u64 images; } Tab; // iw, ih: cỡ do chương trình đặt; H: bề cao đã tính
typedef struct { u32 mask, state, state_mask, pad; u64 text; i32 cap, image; u64 data; } TcItem;
_Static_assert(sizeof(TcItem) == 40, "TCITEM");
static void tab_free(Win *w) { Tab *t = w->ctl; for (int i = 0; i < t->n; i++) free(t->it[i].text); free(t->it); }
static void tab_layout(const Win *w, Tab *t) {
    const int W = width(w->cr), fh = gdi_font_info(ctl_font(w)).height; const bool fixed = w->style & 0x400; int x = 2, row = 0; const Images *g = images_get(t->images);
    t->H = t->ih ? t->ih : MAX(fh, g ? g->h : 0) + 2 + 2 * t->pady;
    for (int i = 0; i < t->n; i++) {
        TabItem *k = &t->it[i]; const int tw = k->text ? gdi_measure(ctl_font(w), k->text, -1, NULL) : 0, cw = fixed ? (t->iw ? t->iw : 96) : MAX(tw + (g && k->image >= 0 ? g->w + 6 : 0) + 2 * t->padx, 20);
        if (w->style & 0x200 && x + cw > W && x > 2) x = 2, row++; // TCS_MULTILINE
        k->r = (Rect){ x, 2 + row * t->H, x + cw, 2 + (row + 1) * t->H };
        x += cw;
    }
    t->rows = row + 1;
}
static void tab_pick(u32 h, Tab *t, int i) { // người dùng chọn thẻ
    const Win *w = win_get(h);
    if (i == t->cur || notify_plain(h, -552) || win_get(h) != w) return; // TCN_SELCHANGING
    t->cur = i;
    redraw(h);
    notify_plain(h, -551);
}
static u64 tab_proc(u32 h, u32 msg, u64 wp, u64 lp, bool uni) {
    CONTROL(Tab, tab_free);
    if (font_msg(h, w, msg, wp, lp, &r)) return r;
    const int i = (int)wp; const bool wide = msg >= 0x133c, have = i >= 0 && i < t->n; TcItem *k = (TcItem *)lp;
    if (!t->ready) t->ready = true, t->cur = -1, t->padx = 6, t->pady = 3;
    switch (msg) {
    case WM_NCCREATE: w->style |= WS_CLIPSIBLINGS; return def_proc(h, msg, wp, lp, uni); // trang của thẻ nằm đè lên nó
    case WM_PAINT: {
        Paint ps; const u64 dc = begin_paint(h, &ps), bg = owner_color(w, WM_CTLCOLORSTATIC, dc); const Rect b = client_box(w);
        tab_layout(w, t);
        const int top = 2 + t->rows * t->H; const Images *g = images_get(t->images);
        gdi_fill(dc, (Rect){ 0, 0, b.r, top }, bg); gdi_fill_color(dc, (Rect){ 0, top, b.r, b.b }, 0xf9f9f9); outline(dc, (Rect){ 0, top - 1, b.r, b.b }, 0xdcdcdc); gdi_select(dc, ctl_font(w));
        for (int pass = 0; pass < 2; pass++) for (int j = 0; j < t->n; j++) { // thẻ đang chọn vẽ sau cùng, nhô lên một chút
            if ((j == t->cur) != (pass == 1)) continue;
            Rect q = t->it[j].r; if (pass) q.l -= 2, q.r += 2, q.t -= 2;
            gdi_fill_color(dc, q, pass ? 0xf9f9f9 : 0xf0f0f0); outline(dc, (Rect){ q.l, q.t, q.r, q.b + 1 }, 0xd9d9d9);
            if (pass) gdi_fill_color(dc, (Rect){ q.l + 1, q.b - 1, q.r - 1, q.b + 1 }, 0xf9f9f9);
            if (w->style & 0x2000) { DrawItem d = { 101, (u32)w->id, (u32)j, 1, pass ? 1 : 0, 0, h, dc, q, t->it[j].data }; const u32 p = owner_of(h); if (p) send(p, WM_DRAWITEM, w->id, &d); continue; }
            if (g && t->it[j].image >= 0) images_draw(t->images, t->it[j].image, dc, q.l + 6, (q.t + q.b - g->h) / 2, 0, 0, 1), q.l += g->w + 6;
            if (t->it[j].text) gdi_label(dc, t->it[j].text, q, L_SINGLE | L_CENTER | L_VCENTER, w->style & WS_DISABLED ? C_GRAY : 0);
            if (pass && focus == w) { const Rect f = t->it[j].r; gdi_focus(dc, (Rect){ f.l + 1, f.t + 1, f.r - 1, f.b - 2 }); }
        }
        close_dc(dc);
        return 0; }
    case WM_GETDLGCODE: return 0x81;
    case WM_SIZE: case WM_SETFOCUS: case WM_KILLFOCUS: case WM_ENABLE: redraw(h); return 0;
    case WM_LBUTTONDOWN: { const Pt p = at_lp(lp); tab_layout(w, t); for (int j = 0; j < t->n; j++) if (rect_has(t->it[j].r, p.x, p.y)) { if (j == t->cur) set_focus(h); else tab_pick(h, t, j); break; } if (win_get(h) == w) notify_plain(h, -2); return 0; }
    case WM_KEYDOWN: if (t->n && (wp == 0x25 || wp == 0x27)) tab_pick(h, t, MIN(MAX(t->cur + (wp == 0x27 ? 1 : -1), 0), t->n - 1)); return 0;
    case 0x1302: return t->images;
    case 0x1303: r = t->images; t->images = lp; redraw(h); return r;
    case 0x1304: return (u64)t->n;
    case 0x1305: case 0x133c:
        if (!k || !have) return 0;
        if (k->mask & 1) text_give(t->it[i].text, k->text, k->cap, wide);
        if (k->mask & 2) k->image = t->it[i].image;
        if (k->mask & 8) k->data = t->it[i].data;
        if (k->mask & 16) k->state = (t->it[i].state | (i == t->cur ? 1u : 0)) & k->state_mask;
        return 1;
    case 0x1306: case 0x133d:
        if (!k || !have) return 0;
        if (k->mask & 1) free(t->it[i].text), t->it[i].text = text_arg(k->text, wide);
        if (k->mask & 2) t->it[i].image = k->image;
        if (k->mask & 8) t->it[i].data = k->data;
        redraw(h);
        return 1;
    case 0x1307: case 0x133e: {
        const int at = MIN(MAX(i, 0), t->n);
        if (!k) return ~0ull;
        if (t->n == t->cap) { const int cap = t->cap ? t->cap * 2 : 8; TabItem *p = realloc(t->it, (size_t)cap * sizeof(*p)); if (!p) return ~0ull; t->it = p; t->cap = cap; }
        memmove(t->it + at + 1, t->it + at, (size_t)(t->n - at) * sizeof(*t->it)); t->n++;
        t->it[at] = (TabItem){ .text = k->mask & 1 ? text_arg(k->text, wide) : NULL, .image = k->mask & 2 ? k->image : -1, .data = k->mask & 8 ? k->data : 0 };
        if (t->cur < 0) t->cur = 0; else if (t->cur >= at) t->cur++;
        redraw(h);
        return (u64)at; }
    case 0x1308: if (!have) return 0; free(t->it[i].text); memmove(t->it + i, t->it + i + 1, (size_t)(--t->n - i) * sizeof(*t->it)); if (t->cur == i) t->cur = -1; else if (t->cur > i) t->cur--; redraw(h); return 1;
    case 0x1309: tab_free(w); t->it = NULL; t->n = t->cap = 0; t->cur = -1; redraw(h); return 1;
    case 0x130a: if (!lp) return 0; tab_layout(w, t); if (!have) { *(Rect *)lp = (Rect){ 0, 0, 0, t->H }; return 0; } // chưa có thẻ nào: vẫn cho biết bề cao hàng thẻ
        *(Rect *)lp = t->it[i].r; return 1;
    case 0x130b: case 0x132f: return (u64)(i64)t->cur;
    case 0x130c: r = (u64)(i64)t->cur; if (i >= -1 && i < t->n) t->cur = i, redraw(h); return r;
    case 0x1330: if (have) tab_pick(h, t, i); return 0;
    case 0x130d: { i32 *p = (i32 *)lp; tab_layout(w, t); if (!p) return ~0ull; for (int j = 0; j < t->n; j++) if (rect_has(t->it[j].r, p[0], p[1])) { p[2] = 6; return (u64)j; } p[2] = 1; return ~0ull; }
    case 0x1328: { // TCM_ADJUSTRECT
        Rect *q = (Rect *)lp; if (!q) return 0;
        tab_layout(w, t);
        const int d = wp ? -1 : 1; q->l += 4 * d; q->t += (t->rows * t->H + 4) * d; q->r -= 4 * d; q->b -= 4 * d;
        return 0; }
    case 0x1329: tab_layout(w, t); r = (u64)(u16)t->iw | (u64)(u16)t->H << 16; t->iw = (i16)lp; t->ih = (i16)(lp >> 16); redraw(h); return r;
    case 0x132b: t->padx = (i16)lp; t->pady = (i16)(lp >> 16); redraw(h); return 0;
    case 0x132c: tab_layout(w, t); return t->n ? (u64)t->rows : 0;
    default: return def_proc(h, msg, wp, lp, uni);
    }
}

// ==== tiêu đề cột ====
typedef struct { u16 *text; int w, fmt, image; u64 data; } Col;
enum { COLS = 256 };
typedef struct { Col *c; int n, cap, order[COLS], down, grab, at; bool sizing; u64 images; u32 list; } Head; // list: danh sách nhiều cột làm chủ, 0 nếu đứng riêng
typedef struct { u32 mask; i32 cx; u64 text, bmp; i32 cap, fmt; u64 data; i32 image, order; u32 type, pad; u64 filter; u32 state, pad2; } HdItem;
_Static_assert(sizeof(HdItem) == 72, "HDITEM");
static void head_free(Win *w) { Head *t = w->ctl; for (int i = 0; i < t->n; i++) free(t->c[i].text); free(t->c); }
static int head_x(const Head *t, int i) { int x = 0; for (int k = 0; k < t->n && t->order[k] != i; k++) x += t->c[t->order[k]].w; return x; }
static int head_w(const Head *t) { int x = 0; for (int k = 0; t && k < t->n; k++) x += t->c[k].w; return x; }
static int head_hit(const Head *t, int x, bool *edge) { *edge = false; int l = 0; for (int k = 0; k < t->n; k++) { const int i = t->order[k]; l += t->c[i].w; if (abs(x - l) <= 4) { *edge = true; return i; } if (x < l) return i; } return -1; }
static u64 head_send(u32 h, int code, int i, const HdItem *k) { struct { NmHdr hdr; i32 item, button; const HdItem *k; } n = { .item = i, .k = k }; return wm_notify(h, parent_uni(h) ? code - 20 : code, &n); }
static u64 head_tell(u32 h, const Head *t, int code, int i) { HdItem k = { .mask = 1, .cx = i >= 0 && i < t->n ? t->c[i].w : 0 }; return head_send(h, code, i, &k); }
static void lv_columns(u32 list);
static void head_changed(u32 h, const Head *t) { redraw(h); if (t->list) lv_columns(t->list); }
static u64 header_proc(u32 h, u32 msg, u64 wp, u64 lp, bool uni) {
    CONTROL(Head, head_free);
    if (font_msg(h, w, msg, wp, lp, &r)) return r;
    const int i = (int)wp, H = height(w->cr); const bool have = i >= 0 && i < t->n; bool edge; HdItem *k = (HdItem *)lp;
    switch (msg) {
    case WM_PAINT: {
        Paint ps; const u64 dc = begin_paint(h, &ps); const Rect b = client_box(w); int x = 0;
        gdi_fill_color(dc, b, C_WHITE); gdi_select(dc, ctl_font(w));
        for (int o = 0; o < t->n; o++) {
            const int j = t->order[o]; const Col *q = &t->c[j]; Rect z = { x, 0, x + q->w, H }; const Images *g = images_get(t->images);
            if (t->down == j + 1 && !t->sizing) gdi_fill_color(dc, z, C_HOT);
            gdi_fill_color(dc, (Rect){ z.r - 1, 0, z.r, H }, 0xe5e5e5);
            if (q->fmt & 0x600) for (int y = 0; y < 4; y++) { const int d = q->fmt & 0x400 ? y : 3 - y, cx = (z.l + z.r) / 2; gdi_fill_color(dc, (Rect){ cx - d, 1 + y, cx - d + 1, 2 + y }, 0x606060); gdi_fill_color(dc, (Rect){ cx + d, 1 + y, cx + d + 1, 2 + y }, 0x606060); } // mũi tên chiều sắp xếp
            if (g && q->fmt & 0x800) images_draw(t->images, q->image, dc, z.l + 6, (H - g->h) / 2, 0, 0, 1), z.l += g->w + 4;
            if (q->text && q->w > 10) gdi_label(dc, q->text, (Rect){ z.l + 6, 0, z.r - 6, H - 1 }, L_SINGLE | L_VCENTER | L_DOTS | L_NOPREFIX | ((q->fmt & 3) == 1 ? L_RIGHT : (q->fmt & 3) == 2 ? L_CENTER : 0), 0);
            x += q->w;
        }
        gdi_fill_color(dc, (Rect){ 0, H - 1, b.r, H }, 0xd5d5d5);
        close_dc(dc);
        return 0; }
    case WM_SETCURSOR: { gui_lock(); const int x = cursor.x - client_org(w).x; gui_unlock(); head_hit(t, x, &edge); cursor_now = STD_CURSOR + (edge || t->sizing ? 32644 : 32512); return 1; }
    case WM_LBUTTONDBLCLK: { const int j = head_hit(t, (i16)lp, &edge); if (j < 0) return 0; head_tell(h, t, edge ? -305 : -303, j); if (edge && win_get(h) == w && t->list) send(t->list, 0x101e, j, -1); return 0; }
    case WM_LBUTTONDOWN: { const int j = head_hit(t, (i16)lp, &edge); if (j < 0 || (edge && head_tell(h, t, -306, j)) || win_get(h) != w) return 0; t->sizing = edge; t->down = j + 1; t->grab = (i16)lp; t->at = t->c[j].w; grab(w); redraw(h); return 0; }
    case WM_MOUSEMOVE: if (t->down && t->sizing) { t->c[t->down - 1].w = MAX(t->at + (i16)lp - t->grab, 0); head_changed(h, t); head_tell(h, t, -308, t->down - 1); } return 0;
    case WM_LBUTTONUP: {
        const int j = t->down - 1; const bool sized = t->sizing, same = head_hit(t, (i16)lp, &edge) == j;
        if (j < 0) return 0;
        t->down = 0; t->sizing = false; ungrab(w); redraw(h);
        if (sized) { head_tell(h, t, -307, j); if (win_get(h) == w) head_tell(h, t, -301, j); } else if (same && w->style & 2) head_tell(h, t, -302, j); // HDS_BUTTONS
        return 0; }
    case WM_CAPTURECHANGED: t->down = 0; t->sizing = false; return 0;
    case 0x1200: return (u64)t->n;
    case 0x1201: case 0x120a: {
        const int at = MIN(MAX(i, 0), t->n);
        if (!k || t->n >= COLS) return ~0ull;
        if (t->n == t->cap) { const int cap = t->cap ? t->cap * 2 : 8; Col *p = realloc(t->c, (size_t)cap * sizeof(*p)); if (!p) return ~0ull; t->c = p; t->cap = cap; }
        memmove(t->c + at + 1, t->c + at, (size_t)(t->n - at) * sizeof(*t->c));
        for (int q = 0; q < t->n; q++) if (t->order[q] >= at) t->order[q]++;
        memmove(t->order + at + 1, t->order + at, (size_t)(t->n - at) * sizeof(int));
        t->order[at] = at; t->n++;
        t->c[at] = (Col){ .text = k->mask & 2 ? text_arg(k->text, msg == 0x120a) : NULL, .w = k->mask & 1 ? k->cx : 0, .fmt = k->mask & 4 ? k->fmt : 0, .image = k->mask & 0x20 ? k->image : -1, .data = k->mask & 8 ? k->data : 0 };
        redraw(h);
        return (u64)at; }
    case 0x1202: if (!have) return 0; free(t->c[i].text); memmove(t->c + i, t->c + i + 1, (size_t)(t->n - 1 - i) * sizeof(*t->c)); for (int q = 0, o = 0; q < t->n; q++) if (t->order[q] != i) t->order[o] = t->order[q] - (t->order[q] > i), o++; t->n--; redraw(h); return 1;
    case 0x1203: case 0x120b:
        if (!k || !have) return 0;
        if (k->mask & 1) k->cx = t->c[i].w;
        if (k->mask & 2) text_give(t->c[i].text, k->text, k->cap, msg == 0x120b);
        if (k->mask & 4) k->fmt = t->c[i].fmt;
        if (k->mask & 8) k->data = t->c[i].data;
        if (k->mask & 0x20) k->image = t->c[i].image;
        for (int q = 0; q < t->n && k->mask & 0x80; q++) if (t->order[q] == i) k->order = q;
        return 1;
    case 0x1204: case 0x120c:
        if (!k || !have || head_send(h, -300, i, k) || win_get(h) != w || i >= t->n) return 0; // HDN_ITEMCHANGING: cha có quyền từ chối
        if (k->mask & 1) t->c[i].w = MAX(k->cx, 0);
        if (k->mask & 2) free(t->c[i].text), t->c[i].text = text_arg(k->text, msg == 0x120c);
        if (k->mask & 4) t->c[i].fmt = k->fmt;
        if (k->mask & 8) t->c[i].data = k->data;
        if (k->mask & 0x20) t->c[i].image = k->image;
        head_changed(h, t);
        head_send(h, -301, i, k); // HDN_ITEMCHANGED
        return 1;
    case 0x1205: { // HDM_LAYOUT { RECT *, WINDOWPOS * }
        const u64 *v = (const u64 *)lp; if (!v || !v[0] || !v[1]) return 0;
        Rect *q = (Rect *)v[0]; const int hh = gdi_font_info(ctl_font(w)).height + 9;
        *(WinPos *)v[1] = (WinPos){ .hwnd = h, .x = q->l, .y = q->t, .cx = width(*q), .cy = hh, .flags = NOZORDER }; q->t += hh;
        return 1; }
    case 0x1206: { i32 *p = (i32 *)lp; if (!p) return ~0ull; const int j = head_hit(t, p[0], &edge); p[2] = j < 0 ? 1 : edge ? 4 : 2; p[3] = j; return (u64)(i64)j; }
    case 0x1207: if (!have || !lp) return 0; *(Rect *)lp = (Rect){ head_x(t, i), 0, head_x(t, i) + t->c[i].w, H }; return 1;
    case 0x1208: r = t->images; t->images = lp; redraw(h); return r;
    case 0x1209: return t->images;
    case 0x120f: return have ? (u64)t->order[i] : 0;
    case 0x1211: for (int q = 0; q < MIN(i, t->n) && lp; q++) ((i32 *)lp)[q] = t->order[q]; return 1;
    case 0x1212: {
        const i32 *o = (const i32 *)lp; u8 seen[COLS] = { 0 }; if (!o || i != t->n) return 0;
        for (int q = 0; q < t->n; q++) if (o[q] < 0 || o[q] >= t->n || seen[o[q]]++) return 0;
        memcpy(t->order, o, (size_t)t->n * sizeof(int)); head_changed(h, t);
        return 1; }
    default: return def_proc(h, msg, wp, lp, uni);
    }
}

// ==== danh sách nhiều cột ====
typedef struct { u16 **s; int *img, n, image, indent; u32 state; u64 data; Pt at; } LvRow; // s, img: theo cột. at.x = NOWHERE: xếp tự động
typedef struct {
    bool ready, down, drag; LvRow *r; int n, cap, colw, focus, mark, top, xoff, hot, edit_i, gx, gy; u32 head, edit, ex, back, text, text_back, cbmask, *vsel; u64 img[3]; Pt press; // vsel: trạng thái từng dòng của danh sách ảo (LVS_OWNERDATA)
} Rows;
enum { NOWHERE = INT32_MIN };
typedef struct { u32 mask; i32 item, sub; u32 state, state_mask, pad; u64 text; i32 cap, image; u64 data; i32 indent, group; u32 columns, pad2; u64 cols, fmts; i32 grp, pad3; } LvItem;
_Static_assert(sizeof(LvItem) == 88, "LVITEM");
typedef struct { u32 mask; i32 fmt, cx, pad; u64 text; i32 cap, sub, image, order, min, def, ideal, pad2; } LvCol;
typedef struct { NmHdr hdr; i32 item, sub; u32 now, old, changed; Pt pt; u32 pad; u64 data; u32 keys, pad2; } NmLv;
_Static_assert(offsetof(NmLv, data) == 56, "NMLISTVIEW");
typedef struct { NmHdr hdr; LvItem k; } NmLvInfo;
typedef struct { NmHdr hdr; u32 stage, pad; u64 dc; Rect r; u64 item; u32 state, pad2; u64 data; u32 text, back; i32 sub; u32 rest[15]; } NmDraw; // NMLVCUSTOMDRAW, NMTVCUSTOMDRAW
_Static_assert(offsetof(NmDraw, text) == 80, "NMCUSTOMDRAW");
static bool lv_report(const Win *w) { return (w->style & 3) == 1; }
static bool lv_virtual(const Win *w) { return w->style & 0x1000; }
static void lv_row_free(LvRow *q) { for (int i = 0; i < q->n; i++) if (is_text((u64)q->s[i])) free(q->s[i]); free(q->s); free(q->img); }
static void lv_free(Win *w) { Rows *t = w->ctl; for (int i = 0; t->r && i < t->n; i++) lv_row_free(&t->r[i]); free(t->r); free(t->vsel); }
static Head *lv_head(const Rows *t) { const Win *k = win_get(t->head); return k ? k->ctl : NULL; }
static int lv_h(const Win *w, const Rows *t) { const Images *g = images_get(t->img[1]); return MAX(MAX(gdi_font_info(ctl_font(w)).height + (lv_report(w) ? 4 : 3), g ? g->h + 1 : 0), 1); }
static int lv_y0(const Rows *t) { const Win *k = win_get(t->head); return k && k->style & WS_VISIBLE ? height(k->cr) : 0; }
static int lv_per(const Win *w, const Rows *t) { return MAX((height(w->cr) - lv_y0(t)) / lv_h(w, t), 1); }
static Pt lv_cell(const Win *w, const Rows *t) { // cỡ một ô ở các kiểu không phải bảng
    const Images *g = images_get(t->img[0]), *s = images_get(t->img[1]); int wide = 60;
    if (!(w->style & 3)) return (Pt){ t->gx ? t->gx : MAX(75, g ? g->w + 43 : 75), t->gy ? t->gy : (g ? g->h : 32) + 2 * gdi_font_info(ctl_font(w)).height + 12 };
    for (int i = 0; i < MIN(t->n, 400) && t->r; i++) if (t->r[i].n && is_text((u64)t->r[i].s[0])) wide = MAX(wide, gdi_measure(ctl_font(w), t->r[i].s[0], -1, NULL) + 12 + (s ? s->w + 4 : 0));
    return (Pt){ t->colw > 0 ? t->colw : wide, lv_h(w, t) };
}
static Rect lv_rect_c(const Win *w, const Rows *t, int i, Pt c) { // khung một dòng hay một ô, toạ độ client; c: lv_cell đã tính sẵn
    if (lv_report(w)) { const int H = lv_h(w, t), y = lv_y0(t) + (i - t->top) * H; return (Rect){ -t->xoff, y, head_w(lv_head(t)) - t->xoff, y + H }; }
    int x, y;
    if ((w->style & 3) == 3) { const int per = MAX(height(w->cr) / c.y, 1); x = i / per * c.x; y = i % per * c.y; }
    else if (t->r && i < t->n && t->r[i].at.x != NOWHERE) x = t->r[i].at.x, y = t->r[i].at.y - t->top;
    else { const int per = MAX(width(w->cr) / c.x, 1); x = i % per * c.x; y = i / per * c.y - t->top; }
    return (Rect){ x - t->xoff, y, x - t->xoff + c.x, y + c.y };
}
static Rect lv_rect(const Win *w, const Rows *t, int i) { return lv_rect_c(w, t, i, lv_report(w) ? (Pt){ 0, 0 } : lv_cell(w, t)); }
static Pt lv_extent(const Win *w, const Rows *t) { // cỡ cả nội dung: ngang tính bằng điểm, dọc bằng dòng (kiểu bảng) hay điểm
    Pt o = { head_w(lv_head(t)), t->n }; if (lv_report(w)) return o;
    const Pt c = lv_cell(w, t); o = (Pt){ 0, 0 };
    for (int i = 0; i < t->n; i++) { const Rect k = lv_rect_c(w, t, i, c); o.x = MAX(o.x, k.r + t->xoff); o.y = MAX(o.y, k.b + t->top); }
    if ((w->style & 3) == 3) o.y = 0;
    return o;
}
static void lv_to(u32 h, Win *w, Rows *t, int top, int x) { // cuộn tới, đồng thời đặt lại hai thanh cuộn
    if (w->frozen) { t->top = MAX(top, 0); return; }
    const Pt e = lv_extent(w, t); const int page = lv_report(w) ? lv_per(w, t) : height(w->cr);
    top = MAX(MIN(top, e.y - page), 0); x = MAX(MIN(x, e.x - width(w->cr)), 0);
    if (top != t->top || x != t->xoff) t->top = top, t->xoff = x, redraw(h);
    if (!(w->style & 0x2000)) { // LVS_NOSCROLL
        const ScrollInfo v = { 28, 7, 0, MAX(e.y - 1, 0), (u32)page, top, 0 }; bar_set(h, 1, &v, true);
        if (win_get(h) != w) return;
        const ScrollInfo u = { 28, 7, 0, MAX(e.x - 1, 0), (u32)width(w->cr), x, 0 }; bar_set(h, 0, &u, true);
    }
    const Win *k = win_get(t->head); const int W = MAX(width(w->cr), e.x) + 200;
    if (k && win_get(h) == w && k->style & WS_VISIBLE && (k->wr.l != -x || width(k->wr) != W)) set_pos(t->head, 0, -x, 0, W, height(k->wr), NOZORDER | NOACTIVATE);
}
static void lv_columns(u32 h) { Win *w = win_get(h); if (!w || !w->ctl) return; Rows *t = w->ctl; lv_to(h, w, t, t->top, t->xoff); redraw(h); }
static void lv_see(u32 h, Win *w, Rows *t, int i) {
    if (i < 0 || i >= t->n) return;
    if (lv_report(w)) { const int per = lv_per(w, t); if (i < t->top) lv_to(h, w, t, i, t->xoff); else if (i >= t->top + per) lv_to(h, w, t, i - per + 1, t->xoff); return; }
    const Rect q = lv_rect(w, t, i), b = client_box(w);
    lv_to(h, w, t, t->top + (q.t < 0 ? q.t : MAX(q.b - b.b, 0)), t->xoff + (q.l < 0 ? q.l : MAX(q.r - b.r, 0)));
}
static u32 *lv_state(const Win *w, Rows *t, int i) { static __thread u32 none; none = 0; return i < 0 || i >= t->n ? &none : lv_virtual(w) ? (t->vsel ? &t->vsel[i] : &none) : &t->r[i].state; }
static u64 lv_data(const Rows *t, int i) { return t->r && i >= 0 && i < t->n ? t->r[i].data : 0; }
static u64 lv_tell(u32 h, int code, int item, int sub, u32 now, u32 old, u32 changed, Pt pt, u64 data) { NmLv n = { .item = item, .sub = sub, .now = now, .old = old, .changed = changed, .pt = pt, .data = data }; return wm_notify(h, code, &n); }
static void lv_set_state(u32 h, Win *w, Rows *t, int i, u32 state, u32 mask) { // i = -1: mọi dòng
    if (i < 0) { for (int k = 0; win_get(h) == w && k < t->n; k++) if ((*lv_state(w, t, k) ^ state) & mask) lv_set_state(h, w, t, k, state, mask); return; }
    const u32 old = *lv_state(w, t, i), now = (old & ~mask) | (state & mask);
    if (i >= t->n || old == now || lv_tell(h, -100, i, 0, now, old, 8, (Pt){ 0, 0 }, lv_data(t, i)) || win_get(h) != w || i >= t->n) return; // LVN_ITEMCHANGING
    if (now & ~old & 1 && t->focus != i) { const int was = t->focus; t->focus = i; if (was >= 0) lv_set_state(h, w, t, was, 0, 1); }
    if (now & ~old & 2 && w->style & 4) for (int k = 0; win_get(h) == w && k < t->n; k++) if (k != i && *lv_state(w, t, k) & 2) lv_set_state(h, w, t, k, 0, 2); // LVS_SINGLESEL
    if (win_get(h) != w || i >= t->n) return;
    *lv_state(w, t, i) = now;
    if (old & ~now & 1 && t->focus == i) t->focus = -1;
    const Rect q = lv_rect(w, t, i), all = { 0, q.t, width(w->cr), q.b };
    redraw_part(h, lv_report(w) ? &all : &q);
    lv_tell(h, -101, i, 0, now, old, 8, (Pt){ 0, 0 }, lv_data(t, i));
}
static u16 *lv_text(u32 h, const Win *w, const Rows *t, int i, int sub, int *image) { // chữ của ô (người gọi free) và số ảnh; hỏi chương trình khi ô để ngỏ hoặc danh sách là ảo
    const LvRow *q = lv_virtual(w) ? NULL : &t->r[i]; const u64 s = !q ? ~0ull : sub < q->n ? (u64)q->s[sub] : 0; const int img = !q ? -1 : !sub ? q->image : sub < q->n ? q->img[sub] : -1; const bool ask_image = image && img == -1 && (!q || !sub);
    if (image) *image = img;
    if (s != ~0ull && !ask_image) return s ? wdup((const u16 *)s) : NULL;
    const bool uni = parent_uni(h); u16 buf[520]; buf[0] = buf[1] = 0;
    NmLvInfo n = { .k = { .mask = (s == ~0ull ? 1u : 0) | (ask_image ? 2u : 0), .item = i, .sub = sub, .text = (u64)buf, .cap = 260, .image = -1, .data = q ? q->data : 0 } };
    u16 *own = s != ~0ull && s ? wdup((const u16 *)s) : NULL; // chép trước: hàm của chương trình có thể sửa dòng này
    wm_notify(h, uni ? -177 : -150, &n); // LVN_GETDISPINFO
    if (ask_image) *image = n.k.image;
    return s != ~0ull ? own : is_text(n.k.text) ? text_arg(n.k.text, uni) : NULL;
}
static void check_box(u64 dc, int x, int mid, bool tick) { const Rect q = { x, mid - 6, x + 13, mid + 7 }; gdi_fill_color(dc, q, tick ? C_ACCENT : C_WHITE); outline(dc, q, tick ? C_ACCENT : 0x505050); if (tick) draw_check(dc, x + 2, mid - 1, C_WHITE); }
typedef struct { u32 h; Win *w; Rows *t; u64 dc; bool lit; NmDraw *cd; } LvPen;
static void lv_draw_cell(const LvPen *p, int i, int c, Rect q, u32 st, bool on, u32 ink, u32 paper) { // một ô của kiểu bảng
    const Rows *t = p->t; const u64 dc = p->dc, font = ctl_font(p->w); const Images *g = images_get(t->img[1]); const Head *hd = lv_head(t); const bool full = t->ex & 0x20; int img = -1, pad = 6; const int mid = (q.t + q.b) / 2, fmt = hd->c[c].fmt & 3;
    u16 *s = lv_text(p->h, p->w, t, i, c, !c || t->ex & 2 ? &img : NULL); Rect fill = q;
    if (win_get(p->h) != p->w) { free(s); return; }
    if (!c) { // cột đầu: ô tích, thụt vào, ảnh
        pad = 4;
        if (t->ex & 4) check_box(dc, q.l + 4, mid, (st >> 12 & 15) == 2), q.l += 20;
        if (t->r) q.l += t->r[i].indent * (g ? g->w : 16);
        if (g) images_draw(t->img[1], img, dc, q.l + 2, mid - g->h / 2, 0, 0, 1), q.l += g->w + 2;
        fill.l = q.l; if (!full && s) fill.r = MIN(q.l + gdi_measure(font, s, -1, NULL) + 8, fill.r);
    } else if (g && img >= 0) images_draw(t->img[1], img, dc, q.l + 2, mid - g->h / 2, 0, 0, 1), q.l += g->w + 2;
    const bool sel = on && (full || !c);
    if (sel) gdi_fill_color(dc, fill, p->lit ? C_SEL : 0xd9d9d9); else if (paper != ~0u && paper != 0xff000000) gdi_fill_color(dc, fill, paper);
    if (s) gdi_label(dc, s, (Rect){ q.l + pad, q.t, q.r - 6, q.b }, L_SINGLE | L_VCENTER | L_NOPREFIX | L_DOTS | (fmt == 1 ? L_RIGHT : fmt == 2 ? L_CENTER : 0), sel && p->lit ? C_WHITE : ink);
    free(s);
}
static void lv_draw_icon(const LvPen *p, int i, Rect q, bool on, u32 ink) { // một ô của các kiểu còn lại
    const Rows *t = p->t; const u64 dc = p->dc, font = ctl_font(p->w); const bool big = !(p->w->style & 3); const u64 list = t->img[big ? 0 : 1]; const Images *g = images_get(list); int img = -1; u16 *s = lv_text(p->h, p->w, t, i, 0, &img); const int tw = s ? gdi_measure(font, s, -1, NULL) + 6 : 0, fh = gdi_font_info(font).height, mid = (q.l + q.r) / 2;
    if (win_get(p->h) != p->w) { free(s); return; }
    Rect tr;
    if (big) { const int gh = g ? g->h : 32, wide = MIN(tw, width(q)); tr = (Rect){ mid - wide / 2, q.t + gh + 6, mid - wide / 2 + wide, q.t + gh + 7 + fh * (tw > width(q) ? 2 : 1) }; if (g) images_draw(list, img, dc, mid - g->w / 2, q.t + 3, 0, 0, on ? 5 : 1); }
    else { int x = q.l + 2; if (g) images_draw(list, img, dc, x, q.t, 0, 0, 1), x += g->w + 2; tr = (Rect){ x, q.t, MIN(x + tw, q.r), q.b }; }
    if (on) gdi_fill_color(dc, tr, p->lit ? C_SEL : 0xd9d9d9);
    if (s) gdi_label(dc, s, tr, L_CENTER | L_NOPREFIX | L_DOTS | (big && tw > width(q) ? L_WRAP | L_EDIT : L_SINGLE | L_VCENTER), on && p->lit ? C_WHITE : ink);
    free(s);
}
static void lv_paint(u32 h, Win *w, Rows *t) {
    Paint ps; const u64 dc = begin_paint(h, &ps); const Rect b = client_box(w); const int top = lv_y0(t), H = lv_h(w, t); const bool table = lv_report(w), lit = focus == w; const Pt cell = table ? (Pt){ 0, 0 } : lv_cell(w, t); const Head *hd = lv_head(t);
    if (!dc) return;
    gdi_fill_color(dc, b, t->back == ~0u ? C_WHITE : t->back); gdi_select(dc, ctl_font(w));
    NmDraw cd = { .stage = 1, .dc = dc, .r = b, .text = t->text, .back = t->text_back }; const u64 ask = wm_notify(h, -12, &cd); // NM_CUSTOMDRAW: 4 bỏ qua, 0x10 báo sau cùng, 0x20 báo từng dòng
    const LvPen pen = { h, w, t, dc, lit, &cd };
    for (int i = table ? t->top : 0; win_get(h) == w && i < t->n && !(ask & 4); i++) {
        const Rect q = lv_rect_c(w, t, i, cell);
        if (table && q.t >= b.b) break;
        if (q.b <= top || q.t >= b.b || q.r <= 0 || q.l >= b.r || rect_empty(rect_and(ps.r, (Rect){ 0, q.t, b.r, q.b }))) continue;
        const u32 st = *lv_state(w, t, i); const bool on = st & 2 && (lit || w->style & 8); const u64 data = lv_data(t, i); u32 ink = w->style & WS_DISABLED ? C_GRAY : t->text, paper = t->text_back; u64 more = 0;
        if (w->style & 0x400 && table) { DrawItem d = { 102, (u32)w->id, (u32)i, 1, (st & 2 ? 1u : 0) | (st & 1 && lit ? 16u : 0), 0, h, dc, q, data }; const u32 p = owner_of(h); if (p) send(p, WM_DRAWITEM, w->id, &d); continue; } // LVS_OWNERDRAWFIXED
        if (ask & 0x20) { cd.stage = 0x10001; cd.r = q; cd.item = (u64)i; cd.state = (on ? 1u : 0) | (st & 1 && lit ? 16u : 0); cd.data = data; cd.text = ink; cd.back = paper; cd.sub = 0; more = wm_notify(h, -12, &cd); if (more & 4) continue; ink = cd.text; paper = cd.back; }
        if (win_get(h) != w) return;
        if (!table) lv_draw_icon(&pen, i, q, on, ink);
        else for (int k = 0; hd && k < hd->n && win_get(h) == w; k++) {
            const int c = hd->order[k], x = head_x(hd, c) - t->xoff; const Rect z = { x, q.t, x + hd->c[c].w, q.b }; u32 fg = ink, bg = paper;
            if (z.r <= 0 || z.l >= b.r || z.r <= z.l) continue;
            if (more & 0x20) { cd.stage = 0x30001; cd.r = z; cd.sub = c; cd.text = ink; cd.back = paper; if (wm_notify(h, -12, &cd) & 4) continue; fg = cd.text; bg = cd.back; }
            lv_draw_cell(&pen, i, c, z, st, on, fg, bg);
        }
        if (win_get(h) != w) return;
        if (t->ex & 1 && table) gdi_fill_color(dc, (Rect){ 0, q.b - 1, b.r, q.b }, 0xf0f0f0);
        if (st & 1 && lit) gdi_focus(dc, table && !(t->ex & 0x20) ? (Rect){ q.l + 2, q.t, q.l + (hd && hd->n ? hd->c[0].w : 0), q.b } : (Rect){ MAX(q.l, 0), q.t, MIN(q.r, b.r), q.b });
        if (more & 0x10) cd.stage = 0x10002, cd.r = q, wm_notify(h, -12, &cd);
    }
    if (win_get(h) != w) return;
    if (t->ex & 1 && table && hd) { // LVS_EX_GRIDLINES
        for (int k = 0, x = -t->xoff; k < hd->n; k++) x += hd->c[hd->order[k]].w, gdi_fill_color(dc, (Rect){ x - 1, top, x, b.b }, 0xf0f0f0);
        for (int y = top + (t->n - t->top) * H; y < b.b; y += H) gdi_fill_color(dc, (Rect){ 0, y + H - 1, b.r, y + H }, 0xf0f0f0);
    }
    if (ask & 0x10) cd.stage = 2, cd.r = b, wm_notify(h, -12, &cd);
    close_dc(dc);
}
static int lv_hit(const Win *w, const Rows *t, Pt p, int *sub, u32 *flags) { // LVHT_*: 1 không đâu, 4 chữ, 8 ô tích
    *sub = 0; *flags = 1;
    if (lv_report(w)) {
        const int top = lv_y0(t), i = t->top + (p.y - top) / lv_h(w, t); const Head *hd = lv_head(t);
        if (p.y < top || p.y >= height(w->cr) || i >= t->n) return -1;
        for (int k = 0; hd && k < hd->n; k++) { const int x = head_x(hd, k) - t->xoff; if (p.x >= x && p.x < x + hd->c[k].w) { *sub = k; *flags = !k && t->ex & 4 && p.x < x + 20 ? 8 : 4; return i; } }
        return -1;
    }
    const Pt c = lv_cell(w, t);
    for (int i = 0; i < t->n; i++) if (rect_has(lv_rect_c(w, t, i, c), p.x, p.y)) { *flags = 4; return i; }
    return -1;
}
static void lv_pick(u32 h, Win *w, Rows *t, int i, bool shift, bool ctrl) {
    const bool one = w->style & 4;
    if (shift && !one && t->mark >= 0) {
        const int a = MIN(t->mark, i), z = MAX(t->mark, i);
        for (int k = 0; win_get(h) == w && k < t->n; k++) { const bool in = k >= a && k <= z; if (in || !ctrl) lv_set_state(h, w, t, k, in ? 2 : 0, 2); }
        if (win_get(h) == w) lv_set_state(h, w, t, i, 1, 1);
    } else if (ctrl && !one) lv_set_state(h, w, t, i, (*lv_state(w, t, i) & 2 ? 0 : 2) | 1, 3), t->mark = i;
    else { for (int k = 0; win_get(h) == w && k < t->n; k++) if (k != i) lv_set_state(h, w, t, k, 0, 2); if (win_get(h) == w) lv_set_state(h, w, t, i, 3, 3), t->mark = i; }
    if (win_get(h) == w) lv_see(h, w, t, i);
}
static void lv_toggle(u32 h, Win *w, Rows *t, int i) { lv_set_state(h, w, t, i, (*lv_state(w, t, i) >> 12 & 15) == 2 ? 0x1000 : 0x2000, 0xf000); } // ô tích: ảnh trạng thái 1, 2
static bool lv_cells(LvRow *q, int n) { // đủ chỗ cho n cột
    if (n <= q->n) return true;
    u16 **s = realloc(q->s, (size_t)n * sizeof(*s)); if (s) q->s = s;
    int *m = s ? realloc(q->img, (size_t)n * sizeof(int)) : NULL; if (!m) return false;
    q->img = m;
    for (int i = q->n; i < n; i++) s[i] = NULL, m[i] = -1;
    q->n = n;
    return true;
}
static void lv_put_text(LvRow *q, int sub, u64 p, bool uni) { if (sub < 0 || sub >= COLS || !lv_cells(q, sub + 1)) return; if (is_text((u64)q->s[sub])) free(q->s[sub]); q->s[sub] = p == ~0ull ? (u16 *)~0ull : text_arg(p, uni); }
static int lv_insert(u32 h, Win *w, Rows *t, const LvItem *k, bool uni) {
    if (lv_virtual(w) || !k || k->sub) return -1;
    if (t->n == t->cap) { const int cap = t->cap ? t->cap * 2 : 32; LvRow *p = realloc(t->r, (size_t)cap * sizeof(*p)); if (!p) return -1; t->r = p; t->cap = cap; }
    LvRow q = { .image = k->mask & 2 ? k->image : 0, .indent = k->mask & 0x10 ? k->indent : 0, .data = k->mask & 4 ? k->data : 0, .at = { NOWHERE, 0 }, .state = t->ex & 4 ? 0x1000 : 0 }; int at = MIN(MAX(k->item, 0), t->n);
    if (k->mask & 1) lv_put_text(&q, 0, k->text, uni);
    if (w->style & 0x30 && q.n && is_text((u64)q.s[0])) { // LVS_SORTASCENDING, LVS_SORTDESCENDING
        const int dir = w->style & 0x20 ? -1 : 1; int lo = 0, hi = t->n;
        while (lo < hi) { const int m = (lo + hi) / 2; const u16 *s = t->r[m].n && is_text((u64)t->r[m].s[0]) ? t->r[m].s[0] : empty_text; if (lb_compare(s, q.s[0]) * dir <= 0) lo = m + 1; else hi = m; }
        at = lo;
    }
    memmove(t->r + at + 1, t->r + at, (size_t)(t->n - at) * sizeof(*t->r)); t->r[at] = q; t->n++;
    if (t->focus >= at) t->focus++;
    if (t->mark >= at) t->mark++;
    if (k->mask & 8 && k->state_mask) lv_set_state(h, w, t, at, k->state, k->state_mask);
    if (win_get(h) == w) lv_tell(h, -102, at, 0, 0, 0, 0, (Pt){ 0, 0 }, 0);
    if (win_get(h) == w && !w->frozen) { if (lv_report(w) || t->n < 512) lv_to(h, w, t, t->top, t->xoff); redraw(h); }
    return at;
}
typedef struct { u64 fn, param; bool index; const LvRow *r; } SortBy;
static bool lv_less_eq(const SortBy *s, int a, int b) { return (i32)gcall(s->fn, 3, s->index ? (u64)a : s->r[a].data, s->index ? (u64)b : s->r[b].data, s->param) <= 0; }
static void lv_sort(Win *w, Rows *t, u32 h, u64 fn, u64 param, bool index) { // sắp xếp trộn trên chỉ số: ổn định, và hàm so sánh của chương trình trả lời lộn xộn cũng không hỏng
    int *o = malloc((size_t)t->n * 2 * sizeof(int) + 8), *q = o ? o + t->n : NULL; LvRow *out = malloc((size_t)t->n * sizeof(*out) + 8); const int n = t->n; const SortBy by = { fn, param, index, t->r };
    for (int i = 0; o && i < n; i++) o[i] = i;
    for (int step = 1; o && out && step < n; step *= 2) for (int a = 0; a < n; a += 2 * step) {
        const int m = MIN(a + step, n), z = MIN(a + 2 * step, n);
        for (int k = a, x = a, y = m; k < z; k++) q[k] = x < m && (y >= z || lv_less_eq(&by, o[x], o[y])) ? o[x++] : o[y++];
        memcpy(o + a, q + a, (size_t)(z - a) * sizeof(int));
    }
    if (o && out && win_get(h) == w && t->n == n) { const int f = t->focus; for (int k = 0; k < n; k++) { out[k] = t->r[o[k]]; if (o[k] == f) t->focus = k; } memcpy(t->r, out, (size_t)n * sizeof(*out)); t->mark = t->focus; redraw(h); }
    free(o); free(out);
}
static void lv_edit_end(u32 h, Win *w, Rows *t, bool keep) { // xong việc sửa nhãn
    const u32 e = t->edit; const int i = t->edit_i; const bool uni = parent_uni(h); u16 s[520] = { 0 };
    if (!e) return;
    t->edit = 0;
    gui_send(e, WM_GETTEXT, 520, (u64)s, true);
    char *a = w2adup(s); NmLvInfo n = { .k = { .mask = 1, .item = i, .text = !keep ? 0 : uni ? (u64)s : (u64)a, .data = lv_data(t, i) } };
    if (wm_notify(h, uni ? -176 : -106, &n) && keep && win_get(h) == w && t->r && i < t->n) lv_put_text(&t->r[i], 0, (u64)s, true);
    free(a);
    destroy_window(e);
    redraw(h);
}
static u32 label_edit(u32 h, Win *w, Rect q, const u16 *text) { // ô nhập nằm đè lên nhãn
    const u32 e = child_new("Edit", 0, WS_CHILD | WS_VISIBLE | WS_BORDER | 0x80, q, h, 1);
    if (e) { send(e, WM_SETFONT, ctl_font(w), 0); send(e, WM_SETTEXT, 0, text); send(e, EM_SETSEL, 0, ~0ull); set_focus(e); }
    return e;
}
static u32 lv_edit(u32 h, Win *w, Rows *t, int i) {
    lv_edit_end(h, w, t, false);
    if (win_get(h) != w || i < 0 || i >= t->n || !t->r) return 0;
    const bool uni = parent_uni(h); NmLvInfo n = { .k = { .item = i, .data = t->r[i].data } };
    if (wm_notify(h, uni ? -175 : -105, &n) || win_get(h) != w) return 0; // LVN_BEGINLABELEDIT
    lv_see(h, w, t, i);
    Rect q = lv_rect(w, t, i); u16 *s = lv_text(h, w, t, i, 0, NULL); const Images *g = images_get(t->img[1]); const Head *hd = lv_head(t);
    if (lv_report(w)) q.l += (t->ex & 4 ? 20 : 0) + (g ? g->w + 2 : 0), q.r = hd && hd->n ? hd->c[0].w - t->xoff : q.r; else if (!(w->style & 3)) q.t = q.b - 2 * gdi_font_info(ctl_font(w)).height - 4; else q.l += g ? g->w + 4 : 0;
    const u32 e = label_edit(h, w, q, s);
    t->edit = e; t->edit_i = i;
    free(s);
    return e;
}
static u64 lv_mouse(u32 h, Win *w, Rows *t, u32 msg, u64 wp, Pt p) { // nhấn chuột
    int sub; u32 fl; const int i = lv_hit(w, t, p, &sub, &fl); const bool left = msg != WM_RBUTTONDOWN, twice = msg == WM_LBUTTONDBLCLK, had = i >= 0 && *lv_state(w, t, i) & 2, again = had && i == t->focus && focus == w && left && !twice && !(wp & 12);
    if (t->edit) lv_edit_end(h, w, t, true);
    if (win_get(h) == w) set_focus(h);
    if (win_get(h) != w) return 0;
    if (fl == 8 && left) lv_toggle(h, w, t, i);
    else if (i >= 0) { if (left || !had) lv_pick(h, w, t, i, wp & 4 && left, wp & 8 && left); }
    else if (!(wp & 12)) lv_set_state(h, w, t, -1, 0, 2);
    if (win_get(h) != w) return 0;
    t->press = p; t->down = left; t->drag = false;
    if (left) grab(w);
    if (twice) { lv_tell(h, -3, i, sub, 0, 0, 0, p, 0); if (i >= 0 && win_get(h) == w) lv_tell(h, -114, i, sub, 0, 0, 0, p, 0); } // NM_DBLCLK, LVN_ITEMACTIVATE
    else if (again && !sub && fl != 8 && w->style & 0x200) t->down = false, ungrab(w), lv_edit(h, w, t, i); // LVS_EDITLABELS
    return 0;
}
static u64 lv_key(u32 h, Win *w, Rows *t, u32 vk) {
    const bool shift = key_down(w, 0x10), ctrl = key_down(w, 0x11), table = lv_report(w), side = (w->style & 3) == 3; const Pt c = table ? (Pt){ 1, 1 } : lv_cell(w, t);
    const int per = table ? 1 : side ? MAX(height(w->cr) / c.y, 1) : MAX(width(w->cr) / c.x, 1), ud = side ? 1 : per, lr = side ? per : 1, page = table ? lv_per(w, t) : per * MAX(height(w->cr) / c.y, 1); int to = t->focus; struct { NmHdr hdr; u16 vk; u32 flags; u8 room[34]; } __attribute__((packed)) n = { .vk = (u16)vk }; /* room: lớp 32 bit đổi cả vùng theo cỡ NMLISTVIEW */
    wm_notify(h, -155, &n); // LVN_KEYDOWN
    if (win_get(h) != w) return 0;
    switch (vk) {
    case 0x26: to -= ud; break;
    case 0x28: to += ud; break;
    case 0x25: case 0x27: if (table) { lv_to(h, w, t, t->top, t->xoff + (vk == 0x25 ? -20 : 20)); return 0; } to += vk == 0x25 ? -lr : lr; break;
    case 0x21: to -= page; break;
    case 0x22: to += page; break;
    case 0x24: to = 0; break;
    case 0x23: to = t->n - 1; break;
    case 0x0d: notify_plain(h, -4); if (win_get(h) == w && t->focus >= 0) lv_tell(h, -114, t->focus, 0, 0, 0, 0, (Pt){ 0, 0 }, 0); return 0;
    case ' ': if (t->focus < 0) return 0; if (t->ex & 4) lv_toggle(h, w, t, t->focus); else if (ctrl) lv_set_state(h, w, t, t->focus, ~*lv_state(w, t, t->focus), 2); else lv_set_state(h, w, t, t->focus, 2, 2); return 0;
    case 'A': if (ctrl && !(w->style & 4)) lv_set_state(h, w, t, -1, 2, 2); return 0;
    case 0x71: if (w->style & 0x200) lv_edit(h, w, t, t->focus); return 0;
    default: return 0;
    }
    if (!t->n) return 0;
    to = t->focus < 0 ? 0 : MIN(MAX(to, 0), t->n - 1);
    if (ctrl && !shift) { lv_set_state(h, w, t, to, 1, 1); if (win_get(h) == w) lv_see(h, w, t, to); } else lv_pick(h, w, t, to, shift, false);
    return 0;
}
static int scroll_to(const Bar *b, int code, int at, int one, int page) { // vị trí mới theo SB_*; -1: không đổi
    switch (code) { case 0: return MAX(at - one, 0); case 1: return at + one; case 2: return MAX(at - page, 0); case 3: return at + page; case 4: case 5: return MAX(b->track, 0); case 6: return 0; case 7: return 1 << 28; default: return -1; }
}
static u64 listview_proc(u32 h, u32 msg, u64 wp, u64 lp, bool uni) {
    CONTROL(Rows, lv_free);
    if (!t->ready) *t = (Rows){ .ready = true, .focus = -1, .mark = -1, .hot = -1, .back = C_WHITE, .text_back = ~0u };
    if (font_msg(h, w, msg, wp, lp, &r)) { if (msg == WM_SETFONT && t->head) send(t->head, WM_SETFONT, wp, lp), send(h, WM_SIZE, 0, 0); return r; }
    const int i = (int)wp; const bool have = i >= 0 && i < t->n, table = lv_report(w); Head *hd = lv_head(t); LvItem *k = (LvItem *)lp; const Pt p = at_lp(lp); int sub; u32 fl;
    switch (msg) {
    case WM_NCCREATE: w->style |= WS_CLIPCHILDREN; return def_proc(h, msg, wp, lp, uni); // tiêu đề cột và ô sửa nhãn là con
    case WM_CREATE: t->head = child_new("SysHeader32", 0, WS_CHILD | (w->style & 0x8000 ? 0 : 2), (Rect){ 0, 0, 10, 10 }, h, 0); send(t->head, 0x1200, 0, 0); if ((hd = lv_head(t))) hd->list = h; return 0;
    case WM_STYLECHANGED: case WM_SIZE: {
        const bool show = table && !(w->style & 0x4000); const Win *q = win_get(t->head);
        if (q) { const int H = gdi_font_info(ctl_font(q)).height + 9; if (height(q->wr) != H || !!(q->style & WS_VISIBLE) != show) set_pos(t->head, 0, -t->xoff, 0, width(w->cr) + 200, H, NOZORDER | NOACTIVATE | (show ? SHOWWINDOW : HIDEWINDOW)); }
        if (win_get(h) == w) lv_to(h, w, t, t->top, t->xoff), redraw(h);
        return 0; }
    case WM_SETREDRAW: def_proc(h, msg, wp, lp, uni); if (wp) lv_to(h, w, t, t->top, t->xoff), redraw(h); return 0;
    case WM_PAINT: lv_paint(h, w, t); return 0;
    case WM_GETDLGCODE: return 0x81;
    case WM_SETFOCUS: case WM_KILLFOCUS: if (t->focus < 0 && msg == WM_SETFOCUS && t->n) lv_set_state(h, w, t, 0, 1, 1); redraw(h); notify_plain(h, msg == WM_SETFOCUS ? -7 : -8); return 0;
    case WM_ENABLE: redraw(h); return 0;
    case WM_COMMAND: if (lp && (u32)lp == t->edit && wp >> 16 == 0x200) lv_edit_end(h, w, t, true); return 0; // ô sửa nhãn mất tiêu điểm
    case WM_NOTIFY: { // từ tiêu đề cột: bấm cột thành LVN_COLUMNCLICK, tất cả chuyển tiếp cho cha
        const NmHdr *n = (const NmHdr *)lp; if (!n || n->from != t->head) return 0;
        const i32 code = (i32)n->code; if (code == -302 || code == -322) lv_tell(h, -108, -1, *(const i32 *)(lp + 24), 0, 0, 0, (Pt){ 0, 0 }, 0);
        const u32 up = win_get(h) == w ? owner_of(h) : 0; return up ? send(up, WM_NOTIFY, wp, lp) : 0; }
    case WM_LBUTTONDOWN: case WM_RBUTTONDOWN: case WM_LBUTTONDBLCLK: return lv_mouse(h, w, t, msg, wp, p);
    case WM_MOUSEMOVE: if (t->down && !t->drag && (abs(p.x - t->press.x) > 4 || abs(p.y - t->press.y) > 4)) { t->drag = true; if (t->focus >= 0) ungrab(w), lv_tell(h, -109, t->focus, 0, 0, 0, 0, t->press, lv_data(t, t->focus)); } return 0; // LVN_BEGINDRAG
    case WM_LBUTTONUP: {
        if (!t->down) return 0;
        t->down = false; ungrab(w);
        const int j = lv_hit(w, t, p, &sub, &fl);
        if (!t->drag) lv_tell(h, -2, j, sub, 0, 0, 0, p, 0); // NM_CLICK
        if (win_get(h) == w && t->ex & 0x40 && j >= 0 && !t->drag) lv_tell(h, -114, j, sub, 0, 0, 0, p, 0); // LVS_EX_ONECLICKACTIVATE
        return 0; }
    case WM_RBUTTONUP: { const int j = lv_hit(w, t, p, &sub, &fl); return lv_tell(h, -5, j, sub, 0, 0, 0, p, 0) || win_get(h) != w ? 0 : def_proc(h, msg, wp, lp, uni); }
    case WM_CAPTURECHANGED: t->down = false; return 0;
    case WM_MOUSEWHEEL: { const int d = -(i16)(wp >> 16); if ((w->style & 3) == 3) lv_to(h, w, t, t->top, t->xoff + d); else lv_to(h, w, t, t->top + (table ? d / 40 : d / 2), t->xoff); return 0; }
    case WM_VSCROLL: { const int to = scroll_to(&w->bar[1], (int)wp & 0xffff, t->top, table ? 1 : 20, table ? lv_per(w, t) : height(w->cr)); if (to >= 0) lv_to(h, w, t, to, t->xoff); return 0; }
    case WM_HSCROLL: { const int to = scroll_to(&w->bar[0], (int)wp & 0xffff, t->xoff, 20, width(w->cr)); if (to >= 0) lv_to(h, w, t, t->top, to); return 0; }
    case WM_KEYDOWN: return lv_key(h, w, t, (u32)wp);
    case WM_CHAR: // gõ một chữ: tới dòng kế tiếp bắt đầu bằng chữ đó
        for (int q = 1; wp > ' ' && !lv_virtual(w) && q <= t->n; q++) { const int j = (MAX(t->focus, -1) + q) % t->n; u16 *s = lv_text(h, w, t, j, 0, NULL); const bool ok = s && wlow(s[0]) == wlow((u16)wp); free(s); if (win_get(h) != w) return 0; if (ok) { lv_pick(h, w, t, j, false, false); break; } }
        return 0;
    case 0x1000: return t->back;
    case 0x1001: t->back = (u32)lp; redraw(h); return 1;
    case 0x1002: return wp < 3 ? t->img[wp] : 0;
    case 0x1003: if (wp > 2) return 0; r = t->img[wp]; t->img[wp] = lp; if (wp == 1) send(t->head, 0x1208, 0, lp); lv_to(h, w, t, t->top, t->xoff); redraw(h); return r;
    case 0x1004: return (u64)t->n;
    case 0x1005: case 0x104b: { // LVM_GETITEM
        if (!k || k->item < 0 || k->item >= t->n || k->sub < 0) return 0;
        int img = -1; u16 *s = k->mask & 3 ? lv_text(h, w, t, k->item, k->sub, k->mask & 2 ? &img : NULL) : NULL;
        if (k->mask & 1) text_give(s, k->text, k->cap, msg == 0x104b);
        if (k->mask & 2) k->image = img;
        if (k->mask & 4) k->data = lv_data(t, k->item);
        if (k->mask & 8) k->state = *lv_state(w, t, k->item) & k->state_mask;
        if (k->mask & 0x10) k->indent = t->r ? t->r[k->item].indent : 0;
        free(s);
        return 1; }
    case 0x1006: case 0x104c: { // LVM_SETITEM
        if (!k || k->item < 0 || k->item >= t->n || !t->r) return 0;
        LvRow *q = &t->r[k->item]; const int at = k->item, s = k->sub; const u32 changed = k->mask & 7;
        if (k->mask & 1) lv_put_text(q, s, k->text, msg == 0x104c);
        if (k->mask & 2) { if (!s) q->image = k->image; else if (s > 0 && s < COLS && lv_cells(q, s + 1)) q->img[s] = k->image; }
        if (!s && k->mask & 4) q->data = k->data;
        if (!s && k->mask & 0x10) q->indent = k->indent;
        if (!s && k->mask & 8) lv_set_state(h, w, t, at, k->state, k->state_mask);
        if (win_get(h) == w) { redraw(h); if (changed) lv_tell(h, -101, at, s, 0, 0, changed, (Pt){ 0, 0 }, lv_data(t, at)); }
        return 1; }
    case 0x1007: case 0x104d: return (u64)(i64)lv_insert(h, w, t, k, msg == 0x104d);
    case 0x1008: // LVM_DELETEITEM
        if (!have) return 0;
        const bool lit = t->focus == i;
        lv_set_state(h, w, t, i, 0, 3); // bỏ chọn và bỏ tiêu điểm, có báo LVN_ITEMCHANGED
        if (win_get(h) != w || i >= t->n) return 1;
        lv_tell(h, -103, i, 0, 0, 0, 0, (Pt){ 0, 0 }, lv_data(t, i));
        if (win_get(h) != w || i >= t->n) return 1;
        if (t->r) lv_row_free(&t->r[i]), memmove(t->r + i, t->r + i + 1, (size_t)(t->n - 1 - i) * sizeof(*t->r));
        if (t->vsel) memmove(t->vsel + i, t->vsel + i + 1, (size_t)(t->n - 1 - i) * 4);
        t->n--;
        if (t->focus == i) t->focus = -1; else if (t->focus > i) t->focus--;
        if (t->mark == i) t->mark = -1; else if (t->mark > i) t->mark--;
        if (lit && t->n) lv_set_state(h, w, t, MIN(i, t->n - 1), 1, 1); // dòng thế chỗ nhận tiêu điểm
        if (win_get(h) != w) return 1;
        lv_to(h, w, t, t->top, t->xoff); redraw(h);
        return 1;
    case 0x1009: { // LVM_DELETEALLITEMS
        const bool quiet = lv_tell(h, -104, -1, 0, 0, 0, 0, (Pt){ 0, 0 }, 0);
        for (int j = 0; !quiet && win_get(h) == w && j < t->n; j++) lv_tell(h, -103, j, 0, 0, 0, 0, (Pt){ 0, 0 }, lv_data(t, j));
        if (win_get(h) != w) return 1;
        for (int j = 0; t->r && j < t->n; j++) lv_row_free(&t->r[j]);
        t->n = t->top = t->xoff = 0; t->focus = t->mark = -1;
        lv_to(h, w, t, 0, 0); redraw(h);
        return 1; }
    case 0x100a: return t->cbmask;
    case 0x100b: t->cbmask = (u32)wp; return 1;
    case 0x100c: { // LVM_GETNEXTITEM: LVNI_*
        const u32 want = (u32)lp & 15; const int d = lp & 0x100 ? -1 : 1;
        for (int j = i + d; j >= 0 && j < t->n; j += d) if ((*lv_state(w, t, j) & want) == want) return (u64)j;
        return ~0ull; }
    case 0x100d: case 0x1053: { // LVM_FINDITEM { cờ, chuỗi, lParam }: 1 theo lParam, 2 theo chuỗi, 8 theo phần đầu, 32 vòng lại
        const u8 *f = (const u8 *)lp; u64 v[2]; if (!f || !t->n) return ~0ull;
        memcpy(&fl, f, 4); memcpy(v, f + 8, 16);
        u16 *s = fl & 10 ? text_arg(v[0], msg == 0x1053) : NULL; const size_t n = s ? wlen(s) : 0; i64 out = -1;
        for (int j = i + 1; j < t->n && out < 0 && !lv_virtual(w); j++) { if (fl & 1) { if (t->r[j].data == v[1]) out = j; continue; } u16 *q = lv_text(h, w, t, j, 0, NULL); if (s && q && fl & 8 && wlen(q) > n) q[n] = 0; if (s && q && wsame(s, q)) out = j; free(q); if (win_get(h) != w) break; }
        free(s);
        return (u64)out; }
    case 0x100e: { // LVM_GETITEMRECT: 0 cả dòng, 1 ảnh, 2 chữ
        Rect *o = (Rect *)lp; if (!have || !o) return 0;
        const int part = o->l; Rect q = lv_rect(w, t, i); const Images *g = images_get(t->img[1]); const int lead = (t->ex & 4 ? 20 : 0) + (g ? g->w + 2 : 0);
        if (table && part == 1) q.r = q.l + lead; else if (table && part == 2) q.r = q.l + (hd && hd->n ? hd->c[0].w : 0), q.l += lead;
        *o = q;
        return 1; }
    case 0x100f: case 0x1031: if (!have || !t->r) return 0; t->r[i].at = msg == 0x100f ? p : *(const Pt *)lp; lv_to(h, w, t, t->top, t->xoff); redraw(h); return 1;
    case 0x1010: if (!have || !lp) return 0; { const Rect q = lv_rect(w, t, i); *(Pt *)lp = (Pt){ q.l + t->xoff, q.t + (table ? 0 : t->top) }; } return 1;
    case 0x1011: case 0x1057: { u16 *s = text_arg(lp, msg == 0x1057); r = s ? (u64)gdi_measure(ctl_font(w), s, -1, NULL) : 0; free(s); return r; }
    case 0x1012: case 0x1039: { i32 *q = (i32 *)lp; if (!q) return ~0ull; const int j = lv_hit(w, t, (Pt){ q[0], q[1] }, &sub, &fl); q[2] = (i32)fl; q[3] = j; if (msg == 0x1039) q[4] = sub; return (u64)(i64)j; }
    case 0x1013: lv_see(h, w, t, i); return have;
    case 0x1014: lv_to(h, w, t, t->top + (table ? (i32)lp / lv_h(w, t) : (i32)lp), t->xoff + i); return 1;
    case 0x1015: case 0x102a: redraw(h); return 1;
    case 0x1016: for (int j = 0; t->r && j < t->n; j++) t->r[j].at.x = NOWHERE; lv_to(h, w, t, t->top, t->xoff); redraw(h); return 1;
    case 0x1017: case 0x1076: return lv_edit(h, w, t, i);
    case 0x1018: return t->edit;
    case 0x1019: case 0x105f: { // LVM_GETCOLUMN
        LvCol *q = (LvCol *)lp; if (!q || !hd || i < 0 || i >= hd->n) return 0; const Col *o = &hd->c[i];
        if (q->mask & 1) q->fmt = o->fmt;
        if (q->mask & 2) q->cx = o->w;
        if (q->mask & 4) text_give(o->text, q->text, q->cap, msg == 0x105f);
        if (q->mask & 8) q->sub = i;
        if (q->mask & 0x10) q->image = o->image;
        for (int j = 0; j < hd->n && q->mask & 0x20; j++) if (hd->order[j] == i) q->order = j;
        return 1; }
    case 0x101a: case 0x1060: case 0x101b: case 0x1061: { // sửa, thêm cột
        const LvCol *q = (const LvCol *)lp; const bool add = msg == 0x101b || msg == 0x1061, wide = msg >= 0x1060; const int before = hd ? hd->n : 0;
        if (!q || !hd) return add ? ~0ull : 0;
        const HdItem o = { .mask = (q->mask & 2 ? 1u : 0) | (q->mask & 4 ? 2u : 0) | (q->mask & 1 || add ? 4u : 0) | (q->mask & 0x10 ? 0x20u : 0), .cx = q->cx, .text = q->text, .fmt = (q->mask & 1 ? q->fmt : 0) | (q->mask & 0x10 ? 0x800 : 0), .image = q->image };
        r = send(t->head, add ? (wide ? 0x120a : 0x1201) : wide ? 0x120c : 0x1204, wp, &o);
        if (add && (i32)r < 0) return ~0ull;
        const int at = add ? (int)r : i;
        for (int j = 0; add && at < before && t->r && j < t->n; j++) { LvRow *z = &t->r[j]; if (at < z->n && lv_cells(z, z->n + 1)) { memmove(z->s + at + 1, z->s + at, (size_t)(z->n - 1 - at) * sizeof(*z->s)); memmove(z->img + at + 1, z->img + at, (size_t)(z->n - 1 - at) * sizeof(int)); z->s[at] = NULL; z->img[at] = -1; } }
        if (q->mask & 0x20 && q->order >= 0 && q->order < hd->n) { int from = 0; while (from < hd->n - 1 && hd->order[from] != at) from++; memmove(hd->order + from, hd->order + from + 1, (size_t)(hd->n - 1 - from) * sizeof(int)); memmove(hd->order + q->order + 1, hd->order + q->order, (size_t)(hd->n - 1 - q->order) * sizeof(int)); hd->order[q->order] = at; }
        lv_columns(h);
        return r; }
    case 0x101c: // LVM_DELETECOLUMN
        if (!send(t->head, 0x1202, wp, 0)) return 0;
        for (int j = 0; t->r && j < t->n; j++) { LvRow *z = &t->r[j]; if (i >= z->n) continue; if (is_text((u64)z->s[i])) free(z->s[i]); memmove(z->s + i, z->s + i + 1, (size_t)(z->n - 1 - i) * sizeof(*z->s)); memmove(z->img + i, z->img + i + 1, (size_t)(z->n - 1 - i) * sizeof(int)); z->n--; }
        lv_columns(h);
        return 1;
    case 0x101d: return !table ? (u64)lv_cell(w, t).x : hd && i >= 0 && i < hd->n ? (u64)hd->c[i].w : 0;
    case 0x101e: { // LVM_SETCOLUMNWIDTH: -1 vừa chữ, -2 vừa cả tiêu đề. lParam là MAKELPARAM(cx, 0), nên -2 có thể đến dưới dạng 65534
        int v = (i16)lp; if (!table) { t->colw = v; redraw(h); return 1; } if (!hd || i < 0 || i >= hd->n) return 0;
        if (v < 0) {
            const bool title = v == -2, some = lv_virtual(w); const Images *g = images_get(t->img[1]); const int more = 12 + (i ? 0 : (g ? g->w + 2 : 0) + (t->ex & 4 ? 20 : 0));
            v = title && hd->c[i].text ? gdi_measure(ctl_font(w), hd->c[i].text, -1, NULL) + 16 : 10;
            for (int j = some ? t->top : 0; win_get(h) == w && j < (some ? MIN(t->n, t->top + lv_per(w, t)) : t->n); j++) { u16 *s = lv_text(h, w, t, j, i, NULL); if (s) v = MAX(v, gdi_measure(ctl_font(w), s, -1, NULL) + more); free(s); }
            if (win_get(h) != w) return 0;
            if (title && i == hd->n - 1) v = MAX(v, width(w->cr) - head_x(hd, i)); // cột cuối: hết phần còn trống
        }
        const HdItem to = { .mask = 1, .cx = v };
        return send(t->head, 0x120c, i, &to); }
    case 0x101f: return t->head;
    case 0x1022: if (lp) { const Pt e = lv_extent(w, t); *(Rect *)lp = (Rect){ -t->xoff, table ? lv_y0(t) : -t->top, e.x - t->xoff, table ? lv_y0(t) + e.y * lv_h(w, t) : e.y - t->top }; } return lp != 0;
    case 0x1023: return t->text;
    case 0x1024: t->text = (u32)lp; redraw(h); return 1;
    case 0x1025: return t->text_back;
    case 0x1026: t->text_back = (u32)lp; redraw(h); return 1;
    case 0x1027: return table ? (u64)t->top : 0;
    case 0x1028: return table ? (u64)lv_per(w, t) : (u64)t->n;
    case 0x1029: if (lp) *(Pt *)lp = (Pt){ t->xoff, table ? 0 : t->top }; return lp != 0;
    case 0x102b: if (!k || i >= t->n) return 0; lv_set_state(h, w, t, i, k->state, k->state_mask); return 1;
    case 0x102c: return *lv_state(w, t, i) & (u32)lp;
    case 0x102d: case 0x1073: { if (!k || !have) return 0; u16 *s = lv_text(h, w, t, i, k->sub, NULL); r = text_give(s, k->text, k->cap, msg == 0x1073); free(s); return r; }
    case 0x102e: case 0x1074: if (!k || !have || !t->r) return 0; lv_put_text(&t->r[i], k->sub, k->text, msg == 0x1074); redraw(h); return 1;
    case 0x102f: { // LVM_SETITEMCOUNT
        const int n = MAX(i, 0); if (!lv_virtual(w)) return 1;
        u32 *q = calloc((size_t)n + 1, 4); if (!q) return 0;
        if (t->vsel) memcpy(q, t->vsel, (size_t)MIN(n, t->n) * 4);
        free(t->vsel); t->vsel = q; t->n = n;
        if (t->focus >= n) t->focus = -1;
        if (t->mark >= n) t->mark = -1;
        lv_to(h, w, t, t->top, t->xoff); redraw(h);
        return 1; }
    case 0x1030: case 0x1051: if (!t->r || !lp) return 0; lv_sort(w, t, h, lp, wp, msg == 0x1051); return 1;
    case 0x1032: for (int j = 0; j < t->n; j++) r += *lv_state(w, t, j) >> 1 & 1; return r;
    case 0x1033: { const Pt c = lv_cell(w, t); return pack(c.x, c.y); }
    case 0x1035: { const Pt c = lv_cell(w, t); t->gx = MAX((i16)lp, 0); t->gy = MAX((i16)(lp >> 16), 0); redraw(h); return pack(c.x, c.y); }
    case 0x1036: { const u32 old = t->ex, m = wp ? (u32)wp : ~0u; t->ex = (old & ~m) | ((u32)lp & m); for (int j = 0; t->ex & ~old & 4 && t->r && j < t->n; j++) if (!(t->r[j].state & 0xf000)) t->r[j].state |= 0x1000; redraw(h); return old; }
    case 0x1037: return t->ex;
    case 0x1038: { Rect *q = (Rect *)lp; if (!q || !have || !hd || q->t < 0 || q->t >= hd->n) return 0; const int s = q->t, x = head_x(hd, s) - t->xoff; const Rect a = lv_rect(w, t, i); *q = (Rect){ x, a.t, !s && !q->l ? a.r : x + hd->c[s].w, a.b }; return 1; }
    case 0x103a: return send(t->head, 0x1212, wp, lp);
    case 0x103b: return send(t->head, 0x1211, wp, lp);
    case 0x103c: r = (u64)(i64)t->hot; t->hot = i; return r;
    case 0x103d: return (u64)(i64)t->hot;
    case 0x1042: return (u64)(i64)t->mark;
    case 0x1043: r = (u64)(i64)t->mark; t->mark = (i32)lp; return r;
    case 0x108e: if (wp > 3) return ~0ull; { struct { u32 o, n; } s = { w->style, (w->style & ~3u) | (u32)wp }; gui_lock(); w->style = s.n; gui_unlock(); send(h, WM_STYLECHANGED, (i64)-16, &s); } return 1; // LVM_SETVIEW: 0 biểu tượng, 1 bảng, 2 nhỏ, 3 danh sách
    case 0x108f: return w->style & 3;
    case 0x2005: return 1;
    case 0x2006: return uni;
    default: return def_proc(h, msg, wp, lp, uni);
    }
}

// ==== cây ====
// HTREEITEM là số thứ tự trong bảng nút cộng TV_BASE, để handle cũ hay rác không trỏ vào bộ nhớ đã giải phóng.
typedef struct Node { struct Node *up, *kid, *next, *prev; u16 *text; int image, sel_image, kids; u32 state, id; u64 data; } Node;
typedef struct { bool ready, down; Node root, *sel, *drop, **all; int count, cap, y, x, indent, ih; u32 back, ink, ex, edit, serial; u64 img[2]; Pt press; } Tree;
typedef struct { u32 mask, pad; u64 item; u32 state, state_mask; u64 text; i32 cap, image, sel_image, kids; u64 data; } TvItem;
_Static_assert(sizeof(TvItem) == 56, "TVITEM");
typedef struct { NmHdr hdr; TvItem k; } NmTvInfo;
enum { TV_BASE = 0x100000, TV_BITS = 20 }; // id: số lần dùng ô << 20 | ô
#define TVI_ROOT ((u64)-0x10000)
static u64 tv_id(const Tree *t, const Node *n) { return !n || n == &t->root ? 0 : (u64)n->id + TV_BASE; }
static Node *tv_node(const Tree *t, u64 h) { const u64 v = h - TV_BASE, i = v & ((1 << TV_BITS) - 1); return h >= TV_BASE && v <= UINT32_MAX && i < (u64)t->cap && t->all[i] && t->all[i]->id == (u32)v ? t->all[i] : NULL; }
static Node *tv_new(Tree *t) {
    int i = t->count; // thường thì ô kế tiếp còn trống
    if (i >= t->cap || t->all[i]) for (i = 0; i < t->cap && t->all[i]; i++) {}
    if (i == t->cap) { const int cap = t->cap ? t->cap * 2 : 64; Node **p = cap <= 1 << TV_BITS ? realloc(t->all, (size_t)cap * sizeof(*p)) : NULL; if (!p) return NULL; memset(p + t->cap, 0, (size_t)(cap - t->cap) * sizeof(*p)); t->all = p; t->cap = cap; }
    Node *n = calloc(1, sizeof(*n));
    if (n) t->all[i] = n, n->id = (++t->serial & 0x7ff) << TV_BITS | (u32)i, t->count++;
    return n;
}
static Node *tv_after(const Tree *t, const Node *n) { // nút kế tiếp đang bày ra
    if (n->kid && n->state & 0x20) return n->kid;
    while (n != &t->root && !n->next) n = n->up;
    return n == &t->root ? NULL : n->next;
}
static Node *tv_before(const Tree *t, const Node *n) { Node *k = n->prev; if (!k) return n->up == &t->root ? NULL : n->up; while (k->kid && k->state & 0x20) for (k = k->kid; k->next;) k = k->next; return k; }
static int tv_row(const Tree *t, const Node *n) { int i = 0; for (const Node *k = t->root.kid; k; k = tv_after(t, k), i++) if (k == n) return i; return -1; }
static int tv_h(const Win *w, const Tree *t) { const Images *g = images_get(t->img[0]); return t->ih ? t->ih : MAX(gdi_font_info(ctl_font(w)).height + 3, g ? g->h : 16); }
static int tv_step(const Tree *t) { return t->indent ? t->indent : 19; }
static int tv_text_w(const Win *w, const Node *n) { return is_text((u64)n->text) ? gdi_measure(ctl_font(w), n->text, -1, NULL) + 6 : 60; }
static u64 tv_tell(u32 h, const Tree *t, int code, u32 action, const Node *old, const Node *now, Pt at) { // code: mã bản W; bản A cách 49
    struct { NmHdr hdr; u32 action, pad; TvItem old, now; Pt at; } n = { .action = action, .at = at };
    if (old) n.old = (TvItem){ .mask = 0x1c, .item = tv_id(t, old), .state = old->state, .state_mask = ~0u, .data = old->data };
    if (now) n.now = (TvItem){ .mask = 0x1c, .item = tv_id(t, now), .state = now->state, .state_mask = ~0u, .data = now->data, .image = now->image, .sel_image = now->sel_image, .kids = now->kids };
    return wm_notify(h, parent_uni(h) ? code : code + 49, &n);
}
typedef struct { u16 *text; int image, sel_image, kids; } TvInfo;
static TvInfo tv_info(u32 h, const Tree *t, const Node *n, u32 mask) { // TVN_GETDISPINFO cho các trường để ngỏ; người gọi free text
    const bool uni = parent_uni(h); u16 buf[520]; buf[0] = buf[1] = 0; TvInfo o = { is_text((u64)n->text) ? wdup(n->text) : NULL, n->image, n->sel_image, n->kid ? 1 : n->kids };
    NmTvInfo q = { .k = { .mask = mask & (((u64)n->text == ~0ull ? 1u : 0) | (n->image == -1 ? 2u : 0) | (n->sel_image == -1 ? 0x20u : 0) | (n->kids == -1 && !n->kid ? 0x40u : 0)), .item = tv_id(t, n), .state = n->state, .state_mask = ~0u, .text = (u64)buf, .cap = 260, .data = n->data } };
    if (!q.k.mask) return o;
    wm_notify(h, uni ? -452 : -403, &q);
    if (q.k.mask & 1) o.text = is_text(q.k.text) ? text_arg(q.k.text, uni) : NULL;
    if (q.k.mask & 2) o.image = q.k.image;
    if (q.k.mask & 0x20) o.sel_image = q.k.sel_image;
    if (q.k.mask & 0x40) o.kids = q.k.kids;
    return o;
}
static int tv_left(const Win *w, const Tree *t, const Node *n) { int d = w->style & 4 && w->style & 3 ? 1 : 0; for (n = n->up; n != &t->root; n = n->up) d++; return d * tv_step(t) - t->x + 3; } // mép trái của ô tích, ảnh hay chữ
static int tv_lead(const Win *w, const Tree *t) { const Images *g = images_get(t->img[0]); return (w->style & 0x100 ? 18 : 0) + (g ? g->w + 3 : 0); } // từ mép đó tới chữ
static void tv_bars(u32 h, Win *w, Tree *t) {
    int rows = 0, wide = 0; const int per = MAX(height(w->cr) / tv_h(w, t), 1);
    if (w->frozen) return;
    for (const Node *k = t->root.kid; k; k = tv_after(t, k), rows++) if (rows < 2000) wide = MAX(wide, tv_left(w, t, k) + t->x + tv_lead(w, t) + tv_text_w(w, k) + 4);
    const int y = MAX(MIN(t->y, rows - per), 0), x = MAX(MIN(t->x, wide - width(w->cr)), 0);
    if (y != t->y || x != t->x) t->y = y, t->x = x, redraw(h);
    const ScrollInfo v = { 28, 7, 0, MAX(rows - 1, 0), (u32)per, y, 0 }, u = { 28, 7, 0, MAX(wide - 1, 0), (u32)width(w->cr), x, 0 };
    bar_set(h, 1, &v, true);
    if (!(w->style & 0x8000) && win_get(h) == w) bar_set(h, 0, &u, true); // TVS_NOHSCROLL
}
static void tv_see(u32 h, Win *w, Tree *t, const Node *n) {
    for (Node *k = n->up; k && k != &t->root; k = k->up) k->state |= 0x60;
    const int i = tv_row(t, n), per = MAX(height(w->cr) / tv_h(w, t), 1);
    if (i < t->y) t->y = MAX(i, 0), redraw(h); else if (i >= t->y + per) t->y = i - per + 1, redraw(h);
    tv_bars(h, w, t);
}
static bool tv_select(u32 h, Win *w, Tree *t, Node *n, u32 action) {
    const u64 id = tv_id(t, n);
    if (t->sel == n) return true;
    if (tv_tell(h, t, -450, action, t->sel, n, (Pt){ 0, 0 }) || win_get(h) != w || (n && !tv_node(t, id))) return false; // TVN_SELCHANGING
    Node *old = t->sel;
    if (old) old->state &= ~2u;
    t->sel = n;
    if (n) n->state |= 2, tv_see(h, w, t, n);
    redraw(h);
    tv_tell(h, t, -451, action, old, n, (Pt){ 0, 0 });
    return true;
}
static bool tv_expand(u32 h, Win *w, Tree *t, Node *n, u32 how) { // 1 thu, 2 mở, 3 đổi
    const bool open = (how & 3) == 3 ? !(n->state & 0x20) : (how & 3) == 2; const u64 id = tv_id(t, n); TvInfo k = tv_info(h, t, n, 0x40);
    free(k.text);
    if (win_get(h) != w || open == !!(n->state & 0x20) || (open && k.kids <= 0)) return false;
    if (!(open && n->state & 0x40 && n->kid) && (tv_tell(h, t, -454, open ? 2 : 1, NULL, n, (Pt){ 0, 0 }) || win_get(h) != w || !tv_node(t, id))) return false; // TVN_ITEMEXPANDING, bỏ qua khi đã từng mở
    if (open && !n->kid) return false;
    n->state = open ? n->state | 0x60 : n->state & ~0x20u;
    if (!open) for (const Node *q = t->sel; q; q = q->up) if (q->up == n) { tv_select(h, w, t, n, 0); break; } // nút đang chọn vừa bị giấu
    if (win_get(h) != w || !tv_node(t, id)) return true;
    tv_bars(h, w, t); redraw(h);
    tv_tell(h, t, -455, open ? 2 : 1, NULL, n, (Pt){ 0, 0 });
    return true;
}
static void tv_drop(u32 h, Tree *t, Node *n) { // bỏ nút cùng con cháu. h = 0: không báo
    while (n->kid) tv_drop(h, t, n->kid);
    if (n == &t->root) return;
    if (t->sel == n) t->sel = NULL;
    if (t->drop == n) t->drop = NULL;
    if (h) tv_tell(h, t, -458, 0, n, NULL, (Pt){ 0, 0 }); // TVN_DELETEITEM
    if (n->prev) n->prev->next = n->next; else n->up->kid = n->next;
    if (n->next) n->next->prev = n->prev;
    if (is_text((u64)n->text)) free(n->text);
    t->all[n->id & ((1 << TV_BITS) - 1)] = NULL; t->count--;
    free(n);
}
static void tv_free(Win *w) { Tree *t = w->ctl; tv_drop(0, t, &t->root); free(t->all); }
static Node *tv_hit(const Win *w, const Tree *t, Pt p, u32 *fl) { // TVHT_*: 1 không đâu, 2 ảnh, 4 chữ, 8 thụt đầu, 16 nút cộng trừ, 32 bên phải, 64 ô tích
    int i = p.y / tv_h(w, t) + t->y; Node *n = t->root.kid;
    *fl = 1;
    while (n && i--) n = tv_after(t, n);
    if (!n || p.x < 0 || p.y < 0 || p.y >= height(w->cr)) return NULL;
    const int x = tv_left(w, t, n), box = w->style & 0x100 ? 18 : 0, lead = tv_lead(w, t);
    *fl = p.x < x - tv_step(t) ? 8 : p.x < x ? (w->style & 1 ? 16 : 8) : p.x < x + box ? 64 : p.x < x + lead ? 2 : p.x < x + lead + tv_text_w(w, n) ? 4 : 32;
    return n;
}
static void dots(u64 dc, int x, int y, int len, bool down) { for (int i = (x + y) & 1; i < len; i += 2) gdi_fill_color(dc, (Rect){ x + (down ? 0 : i), y + (down ? i : 0), x + (down ? 0 : i) + 1, y + (down ? i : 0) + 1 }, 0xa0a0a0); }
static void tv_paint(u32 h, Win *w, Tree *t) {
    Paint ps; const u64 dc = begin_paint(h, &ps); const Rect b = client_box(w); const int H = tv_h(w, t), step = tv_step(t); const Images *g = images_get(t->img[0]); const bool lit = focus == w, at_root = w->style & 4; const u32 paper = t->back == ~0u ? C_WHITE : t->back, ink = w->style & WS_DISABLED ? C_GRAY : t->ink == ~0u ? 0 : t->ink; int row = -t->y;
    if (!dc) return;
    gdi_fill_color(dc, b, paper); gdi_select(dc, ctl_font(w));
    NmDraw cd = { .stage = 1, .dc = dc, .r = b, .text = ink, .back = paper }; const u64 ask = wm_notify(h, -12, &cd);
    for (Node *n = t->root.kid; n && row * H < b.b && !(ask & 4); n = tv_after(t, n), row++) {
        if (row < 0) continue;
        const int y = row * H, mid = y + H / 2; int x = tv_left(w, t, n), cx = x - step / 2 - 2; const bool top = n->up == &t->root; const u64 id = tv_id(t, n); u32 fg = ink, bg = paper; TvInfo k = tv_info(h, t, n, 0x63);
        if (win_get(h) == w && ask & 0x20) { cd.stage = 0x10001; cd.r = (Rect){ 0, y, b.r, y + H }; cd.item = id; cd.data = n->data; cd.state = n == t->sel ? 1 : 0; cd.text = fg; cd.back = bg; if (wm_notify(h, -12, &cd) & 4) { free(k.text); continue; } fg = cd.text; bg = cd.back; }
        if (win_get(h) != w || tv_node(t, id) != n) { free(k.text); return; }
        if (w->style & 2) { // đường nối
            int q = cx;
            if (!top || at_root) dots(dc, cx, mid, x - 2 - cx, false), dots(dc, cx, n->prev || !top ? y : mid, (n->next ? y + H : mid) - (n->prev || !top ? y : mid), true);
            for (const Node *u = n->up; u != &t->root; u = u->up) { q -= step; if (u->next && (u->up != &t->root || at_root)) dots(dc, q, y, H, true); }
        }
        if (w->style & 1 && k.kids > 0 && (!top || at_root)) { const Rect q = { cx - 4, mid - 4, cx + 5, mid + 5 }; gdi_fill_color(dc, q, C_WHITE); outline(dc, q, 0x919191); gdi_fill_color(dc, (Rect){ cx - 2, mid, cx + 3, mid + 1 }, 0x404040); if (!(n->state & 0x20)) gdi_fill_color(dc, (Rect){ cx, mid - 2, cx + 1, mid + 3 }, 0x404040); }
        if (w->style & 0x100) check_box(dc, x, mid, (n->state >> 12 & 15) == 2), x += 18;
        if (g) images_draw(t->img[0], n == t->sel ? k.sel_image : k.image, dc, x, mid - g->h / 2, 0, 0, 1), x += g->w + 3;
        const bool on = (n == t->sel && (lit || w->style & 0x20)) || n == t->drop, strong = lit || n == t->drop; const u64 font = n->state & 0x10 ? font_px(u"Segoe UI", -12, 700) : ctl_font(w); const int tw = k.text ? gdi_measure(font, k.text, -1, NULL) : 0; const Rect q = { x, y, w->style & 0x1000 ? b.r : x + tw + 6, y + H };
        if (on) gdi_fill_color(dc, q, strong ? C_SEL : 0xd9d9d9); else if (bg != paper) gdi_fill_color(dc, q, bg);
        gdi_select(dc, font);
        if (k.text) gdi_label(dc, k.text, (Rect){ x + 3, y, x + tw + 20, y + H }, L_SINGLE | L_VCENTER | L_NOPREFIX, on && strong ? C_WHITE : fg);
        if (n == t->sel && lit) gdi_focus(dc, q);
        free(k.text);
    }
    close_dc(dc);
}
static void tv_sort(Tree *t, Node *p, u64 fn, u64 param) { // chèn nhị phân, ổn định. fn = 0: theo chữ
    int n = 0; for (Node *k = p->kid; k; k = k->next) n++;
    Node **l = malloc((size_t)(n + 1) * sizeof(*l)); int m = 0; const int all = t->count;
    for (Node *k = l ? p->kid : NULL; k; k = k->next) {
        int lo = 0, hi = m;
        while (lo < hi) { const int q = (lo + hi) / 2; const Node *a = l[q]; const int d = fn ? (i32)gcall(fn, 3, a->data, k->data, param) : lb_compare(is_text((u64)a->text) ? a->text : empty_text, is_text((u64)k->text) ? k->text : empty_text); if (d <= 0) lo = q + 1; else hi = q; }
        memmove(l + lo + 1, l + lo, (size_t)(m - lo) * sizeof(*l)); l[lo] = k; m++;
        if (t->count != all) { free(l); return; } // hàm so sánh đã sửa cây: thôi
    }
    for (int i = 0; i < m; i++) l[i]->prev = i ? l[i - 1] : NULL, l[i]->next = i + 1 < m ? l[i + 1] : NULL;
    if (m) p->kid = l[0];
    free(l);
}
static void tv_edit_end(u32 h, Win *w, Tree *t, bool keep) {
    const u32 e = t->edit; const u64 id = tv_id(t, t->sel); const bool uni = parent_uni(h); u16 s[520] = { 0 };
    if (!e) return;
    t->edit = 0;
    gui_send(e, WM_GETTEXT, 520, (u64)s, true);
    char *a = w2adup(s); NmTvInfo q = { .k = { .mask = 1, .item = id, .text = !keep ? 0 : uni ? (u64)s : (u64)a, .data = t->sel ? t->sel->data : 0 } };
    const bool ok = wm_notify(h, uni ? -460 : -411, &q) && keep && win_get(h) == w; Node *n = ok ? tv_node(t, id) : NULL; // TVN_ENDLABELEDIT
    if (n) { if (is_text((u64)n->text)) free(n->text); n->text = wdup(s); }
    free(a);
    destroy_window(e);
    redraw(h);
}
static u32 tv_edit(u32 h, Win *w, Tree *t, Node *n) {
    tv_edit_end(h, w, t, false);
    if (!n || win_get(h) != w) return 0;
    tv_select(h, w, t, n, 0);
    const bool uni = parent_uni(h); const u64 id = tv_id(t, n); NmTvInfo q = { .k = { .item = id, .data = n->data, .state = n->state } };
    if (wm_notify(h, uni ? -459 : -410, &q) || win_get(h) != w || tv_node(t, id) != n) return 0;
    const int y = (tv_row(t, n) - t->y) * tv_h(w, t), x = tv_left(w, t, n) + tv_lead(w, t); TvInfo k = tv_info(h, t, n, 1);
    const u32 e = label_edit(h, w, (Rect){ x, y - 1, x + MAX(tv_text_w(w, n) + 20, 60), y + tv_h(w, t) + 1 }, k.text);
    t->edit = e;
    free(k.text);
    return e;
}
static u64 tv_key(u32 h, Win *w, Tree *t, u32 vk) {
    struct { NmHdr hdr; u16 vk; u32 flags; u8 room[122]; } __attribute__((packed)) k = { .vk = (u16)vk }; Node *to = NULL, *n; const int page = MAX(height(w->cr) / tv_h(w, t) - 1, 1);
    wm_notify(h, -412, &k); // TVN_KEYDOWN
    if (win_get(h) != w) return 0;
    Node *s = t->sel;
    if (!s) { if (t->root.kid && vk >= 0x21 && vk <= 0x28) tv_select(h, w, t, t->root.kid, 2); return 0; }
    switch (vk) {
    case 0x26: to = tv_before(t, s); break;
    case 0x28: to = tv_after(t, s); break;
    case 0x24: to = t->root.kid; break;
    case 0x23: for (n = s; n; n = tv_after(t, n)) to = n; break;
    case 0x21: case 0x22: to = s; for (int i = 0; i < page && (n = vk == 0x21 ? tv_before(t, to) : tv_after(t, to)); i++) to = n; break;
    case 0x25: if (s->state & 0x20 && s->kid) tv_expand(h, w, t, s, 1); else if (s->up != &t->root) to = s->up; break;
    case 0x27: if (s->state & 0x20) to = s->kid; else tv_expand(h, w, t, s, 2); break;
    case 0x6b: tv_expand(h, w, t, s, 2); break;
    case 0x6d: tv_expand(h, w, t, s, 1); break;
    case 0x0d: notify_plain(h, -4); break;
    case ' ': if (w->style & 0x100) s->state = (s->state & ~0xf000u) | ((s->state >> 12 & 15) == 2 ? 0x1000u : 0x2000u), redraw(h); break;
    case 0x71: if (w->style & 8) tv_edit(h, w, t, s); break;
    default: break;
    }
    if (to) tv_select(h, w, t, to, 2);
    return 0;
}
static u64 tv_insert(u32 h, Win *w, Tree *t, const u64 *v, bool uni) { // TVINSERTSTRUCT { cha, sau nút nào, TVITEM }
    if (!v) return 0;
    const TvItem *k = (const TvItem *)(const void *)(v + 2); Node *p = tv_node(t, v[0]), *after = tv_node(t, v[1]), *n; const i64 how = (i64)v[1];
    if (!p) { if (v[0] && v[0] != TVI_ROOT) return 0; p = &t->root; }
    if (!(n = tv_new(t))) return 0;
    n->up = p; n->data = k->mask & 4 ? k->data : 0; n->image = k->mask & 2 ? k->image : 0; n->sel_image = k->mask & 0x20 ? k->sel_image : n->image; n->kids = k->mask & 0x40 ? k->kids : 0;
    n->state = (k->mask & 8 ? k->state & k->state_mask : 0) | (w->style & 0x100 && !(k->mask & 8 && k->state_mask & 0xf000) ? 0x1000 : 0);
    if (k->mask & 1) n->text = k->text == ~0ull ? (u16 *)~0ull : text_arg(k->text, uni);
    if (how == -0xfffd) { after = NULL; for (Node *q = p->kid; q && lb_compare(is_text((u64)q->text) ? q->text : empty_text, is_text((u64)n->text) ? n->text : empty_text) <= 0; q = q->next) after = q; } // TVI_SORT
    else if (how == -0xffff) after = NULL; // TVI_FIRST
    else if (!after || after->up != p) for (after = p->kid; after && after->next;) after = after->next;
    n->prev = after; n->next = after ? after->next : p->kid;
    if (n->next) n->next->prev = n;
    if (after) after->next = n; else p->kid = n;
    if (!w->frozen) { if (t->count < 512 || !(t->count & 127)) tv_bars(h, w, t); redraw(h); }
    return tv_id(t, n);
}
static u64 treeview_proc(u32 h, u32 msg, u64 wp, u64 lp, bool uni) {
    CONTROL(Tree, tv_free);
    if (font_msg(h, w, msg, wp, lp, &r)) return r;
    if (!t->ready) t->ready = true, t->back = t->ink = ~0u, t->root.state = 0x20;
    Node *n; u32 fl; const Pt p = at_lp(lp); TvItem *k = (TvItem *)lp; const int H = tv_h(w, t);
    switch (msg) {
    case WM_NCCREATE: w->style |= WS_CLIPCHILDREN; return def_proc(h, msg, wp, lp, uni);
    case WM_PAINT: tv_paint(h, w, t); return 0;
    case WM_GETDLGCODE: return 0x81;
    case WM_SIZE: tv_bars(h, w, t); redraw(h); return 0;
    case WM_ENABLE: redraw(h); return 0;
    case WM_SETREDRAW: def_proc(h, msg, wp, lp, uni); if (wp) tv_bars(h, w, t), redraw(h); return 0;
    case WM_SETFOCUS: if (!t->sel && t->root.kid) tv_select(h, w, t, t->root.kid, 0); // fall through
    case WM_KILLFOCUS: redraw(h); notify_plain(h, msg == WM_SETFOCUS ? -7 : -8); return 0;
    case WM_COMMAND: if (lp && (u32)lp == t->edit && wp >> 16 == 0x200) tv_edit_end(h, w, t, true); return 0;
    case WM_LBUTTONDOWN: case WM_LBUTTONDBLCLK: case WM_RBUTTONDOWN: {
        const bool twice = msg == WM_LBUTTONDBLCLK, was = focus == w;
        if (t->edit) tv_edit_end(h, w, t, true);
        if (win_get(h) == w) set_focus(h);
        if (win_get(h) != w || msg == WM_RBUTTONDOWN) return 0;
        n = tv_hit(w, t, p, &fl);
        if (n && fl == 16) { tv_expand(h, w, t, n, 3); return 0; }
        const u64 id = tv_id(t, n);
        if (notify_plain(h, twice ? -3 : -2) || win_get(h) != w || !(n = tv_node(t, id))) return 0;
        if (fl == 64) { n->state = (n->state & ~0xf000u) | ((n->state >> 12 & 15) == 2 ? 0x1000u : 0x2000u); redraw(h); return 0; }
        if (!(fl & 6) && !(w->style & 0x1000)) return 0; // TVS_FULLROWSELECT
        const bool again = n == t->sel && was && w->style & 8 && !twice && fl == 4;
        tv_select(h, w, t, n, 1);
        if (win_get(h) != w || !(n = tv_node(t, id))) return 0;
        if (twice) tv_expand(h, w, t, n, 3); else if (again) tv_edit(h, w, t, n); else t->down = true, t->press = p;
        return 0; }
    case WM_MOUSEMOVE: if (t->down && key_down(w, 1) && (abs(p.x - t->press.x) > 4 || abs(p.y - t->press.y) > 4)) { t->down = false; if (t->sel && !(w->style & 0x10)) tv_tell(h, t, -456, 0, NULL, t->sel, t->press); } return 0; // TVN_BEGINDRAG
    case WM_LBUTTONUP: t->down = false; return 0;
    case WM_RBUTTONUP: return notify_plain(h, -5) || win_get(h) != w ? 0 : def_proc(h, msg, wp, lp, uni);
    case WM_MOUSEWHEEL: t->y = MAX(t->y - (i16)(wp >> 16) / 40, 0); tv_bars(h, w, t); redraw(h); return 0;
    case WM_VSCROLL: { const int to = scroll_to(&w->bar[1], (int)wp & 0xffff, t->y, 1, MAX(height(w->cr) / H, 1)); if (to >= 0) t->y = to, tv_bars(h, w, t), redraw(h); return 0; }
    case WM_HSCROLL: { const int to = scroll_to(&w->bar[0], (int)wp & 0xffff, t->x, 16, width(w->cr)); if (to >= 0) t->x = to, tv_bars(h, w, t), redraw(h); return 0; }
    case WM_KEYDOWN: return tv_key(h, w, t, (u32)wp);
    case 0x1100: case 0x1132: return tv_insert(h, w, t, (const u64 *)lp, msg == 0x1132);
    case 0x1101: n = lp == TVI_ROOT || !lp ? &t->root : tv_node(t, lp); if (!n) return 0; tv_drop(h, t, n); if (win_get(h) == w) tv_bars(h, w, t), redraw(h); return 1;
    case 0x1102: return (n = tv_node(t, lp)) && tv_expand(h, w, t, n, (u32)wp);
    case 0x1104: { // TVM_GETITEMRECT: 8 byte đầu của RECT là nút. wp: chỉ phần chữ
        Rect *q = (Rect *)lp; int i; if (!q) return 0;
        memcpy(&r, q, 8);
        if (!(n = tv_node(t, r)) || (i = tv_row(t, n)) < 0) return 0;
        const int x = wp ? tv_left(w, t, n) + tv_lead(w, t) : 0, y = (i - t->y) * H;
        *q = (Rect){ x, y, wp ? x + tv_text_w(w, n) : width(w->cr), y + H };
        return 1; }
    case 0x1105: return (u64)t->count;
    case 0x1106: return (u64)tv_step(t);
    case 0x1107: t->indent = (int)wp; redraw(h); return 0;
    case 0x1108: return t->img[wp != 0];
    case 0x1109: r = t->img[wp != 0]; t->img[wp != 0] = lp; tv_bars(h, w, t); redraw(h); return r;
    case 0x110a: { // TVM_GETNEXTITEM: TVGN_*
        const Node *o = NULL; n = lp == TVI_ROOT || !lp ? &t->root : tv_node(t, lp);
        switch (wp) {
        case 0: o = t->root.kid; break;
        case 5: o = t->root.kid; for (int i = t->y; o && i--;) o = tv_after(t, o); break;
        case 8: o = t->drop; break;
        case 9: o = t->sel; break;
        case 10: for (Node *q = t->root.kid; q; q = tv_after(t, q)) o = q; break;
        case 4: o = n ? n->kid : NULL; break;
        default: if (n && n != &t->root) o = wp == 1 ? n->next : wp == 2 ? n->prev : wp == 3 ? n->up : wp == 6 ? tv_after(t, n) : wp == 7 ? tv_before(t, n) : NULL; break;
        }
        return tv_id(t, o); }
    case 0x110b: n = tv_node(t, lp); if (lp && !n) return 0; if (wp == 9) return tv_select(h, w, t, n, 0); if (wp == 8) t->drop = n; else if (wp == 5 && n) t->y = MAX(tv_row(t, n), 0), tv_bars(h, w, t); else return 0; redraw(h); return 1;
    case 0x110c: case 0x113e: { // TVM_GETITEM
        if (!k || !(n = tv_node(t, k->item))) return 0;
        const u32 state = n->state; const u64 data = n->data; TvInfo q = tv_info(h, t, n, k->mask);
        if (k->mask & 1) text_give(q.text, k->text, k->cap, msg == 0x113e);
        if (k->mask & 2) k->image = q.image;
        if (k->mask & 0x20) k->sel_image = q.sel_image;
        if (k->mask & 0x40) k->kids = q.kids;
        if (k->mask & 4) k->data = data;
        k->state = state;
        free(q.text);
        return 1; }
    case 0x110d: case 0x113f: // TVM_SETITEM
        if (!k || !(n = tv_node(t, k->item))) return 0;
        if (k->mask & 1) { if (is_text((u64)n->text)) free(n->text); n->text = k->text == ~0ull ? (u16 *)~0ull : text_arg(k->text, msg == 0x113f); }
        if (k->mask & 2) n->image = k->image;
        if (k->mask & 0x20) n->sel_image = k->sel_image;
        if (k->mask & 4) n->data = k->data;
        if (k->mask & 8) n->state = (n->state & ~k->state_mask) | (k->state & k->state_mask);
        if (k->mask & 0x40) n->kids = k->kids;
        tv_bars(h, w, t); redraw(h);
        return 1;
    case 0x110e: case 0x1141: return tv_edit(h, w, t, tv_node(t, lp));
    case 0x110f: return t->edit;
    case 0x1110: return (u64)MAX(height(w->cr) / H, 1);
    case 0x1111: { u8 *q = (u8 *)lp; Pt at; if (!q) return 0; memcpy(&at, q, 8); r = tv_id(t, tv_hit(w, t, at, &fl)); memcpy(q + 8, &fl, 4); memcpy(q + 16, &r, 8); return r; }
    case 0x1113: n = lp == TVI_ROOT || !lp ? &t->root : tv_node(t, lp); if (!n) return 0; tv_sort(t, n, 0, 0); redraw(h); return 1;
    case 0x1114: if (!(n = tv_node(t, lp))) return 0; tv_see(h, w, t, n); return 1;
    case 0x1115: { const u64 *v = (const u64 *)lp; if (!v) return 0; n = tv_node(t, v[0]); tv_sort(t, n ? n : &t->root, v[1], v[2]); redraw(h); return 1; }
    case 0x1116: tv_edit_end(h, w, t, !wp); return 1;
    case 0x111b: t->ih = (i32)wp <= 0 ? 0 : (int)wp; tv_bars(h, w, t); redraw(h); return (u64)H;
    case 0x111c: return (u64)H;
    case 0x111d: r = t->back; t->back = (u32)lp; redraw(h); return r;
    case 0x111e: r = t->ink; t->ink = (u32)lp; redraw(h); return r;
    case 0x111f: return t->back;
    case 0x1120: return t->ink;
    case 0x1127: return (n = tv_node(t, wp)) ? n->state & (u32)lp : 0;
    case 0x112c: r = t->ex; t->ex = (t->ex & ~(u32)wp) | ((u32)lp & (u32)wp); return r;
    case 0x2005: return 1;
    case 0x2006: return uni;
    default: return def_proc(h, msg, wp, lp, uni);
    }
}

// ==== liên kết (SysLink) ====
enum { LINKS = 32, LINK_TEXT = 2048 };
static int link_parse(const u16 *s, u16 *o, int (*span)[2]) { // bỏ thẻ <a>, trả về số liên kết và chỗ của chúng trong chữ
    int n = 0, k = 0; bool in = false;
    for (; s && *s && n < LINK_TEXT - 1; s++) {
        const bool open = s[0] == '<' && wlow(s[1]) == 'a' && (s[2] == ' ' || s[2] == '>'), shut = s[0] == '<' && s[1] == '/' && wlow(s[2]) == 'a';
        if (!open && !shut) { o[n++] = *s; continue; }
        while (s[1] && *s != '>') s++;
        if (open && k < LINKS) span[k][0] = span[k][1] = n, in = true; else if (shut && in) span[k++][1] = n, in = false;
    }
    if (in) span[k++][1] = n;
    o[n] = 0;
    return k;
}
static int link_walk(const Win *w, u64 dc, Pt hit) { // vẽ (dc khác 0) hoặc tìm liên kết dưới hit
    u16 s[LINK_TEXT]; int span[LINKS][2], found = -1, x = 0, y = 0; const int n = link_parse(w->title, s, span), len = (int)wlen(s), W = width(w->cr); const u64 font = ctl_font(w); const FontInfo fi = gdi_font_info(font);
    if (dc) gdi_select(dc, font);
    for (int i = 0, e; i < len; i = e) { // từng từ một, để xuống dòng
        for (e = i; e < len && s[e] != ' ' && s[e] != '\n';) e++;
        const bool br = e < len && s[e] == '\n'; const int stop = e < len && !br ? e + 1 : e;
        if (x && x + gdi_measure(font, s + i, e - i, NULL) > W) x = 0, y += fi.height;
        for (int j = i, z; j < stop; j = z) {
            int link = -1; z = stop;
            for (int k = 0; k < n; k++) { if (j >= span[k][0] && j < span[k][1]) link = k, z = MIN(z, span[k][1]); else if (span[k][0] > j) z = MIN(z, span[k][0]); }
            const int adv = gdi_measure(font, s + j, z - j, NULL); const u32 ink = link >= 0 ? 0xcc6600 : w->style & WS_DISABLED ? C_GRAY : 0;
            if (dc) { gdi_text(dc, x, y, s + j, z - j, ink); if (link >= 0) gdi_fill_color(dc, (Rect){ x, y + fi.ascent + 1, x + adv, y + fi.ascent + 2 }, ink); }
            else if (link >= 0 && rect_has((Rect){ x, y, x + adv, y + fi.height }, hit.x, hit.y)) found = link;
            x += adv;
        }
        e = e < len ? e + 1 : e;
        if (br) x = 0, y += fi.height;
    }
    return found;
}
static void link_attr(const u16 *tag, const char *key, u16 *o, int cap) { // giá trị trong ngoặc kép của một thuộc tính
    const size_t kl = strlen(key);
    for (; *tag && *tag != '>'; tag++) { size_t m = 0; while (m < kl && wlow(tag[m]) == (u8)key[m]) m++; if (m < kl) continue; int n = 0; for (tag += kl; *tag && *tag != '"' && n < cap - 1; tag++) o[n++] = *tag; return; }
}
static u64 link_proc(u32 h, u32 msg, u64 wp, u64 lp, bool uni) {
    u64 r; const Win *w = win_get(h);
    if (!w || font_msg(h, win_get(h), msg, wp, lp, &r)) return w ? r : 0;
    switch (msg) {
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: { Paint ps; const u64 dc = begin_paint(h, &ps); gdi_fill(dc, client_box(w), owner_color(w, WM_CTLCOLORSTATIC, dc)); link_walk(w, dc, (Pt){ 0, 0 }); close_dc(dc); return 0; }
    case WM_SETTEXT: r = def_proc(h, msg, wp, lp, uni); redraw(h); return r;
    case WM_SETCURSOR: { const Pt o = client_org(w); cursor_now = STD_CURSOR + (link_walk(w, 0, (Pt){ cursor.x - o.x, cursor.y - o.y }) >= 0 ? 32649 : 32512); return 1; }
    case WM_LBUTTONDOWN: return 0;
    case WM_LBUTTONUP: { // NM_CLICK với NMLINK { NMHDR, LITEM { mask, iLink, state, stateMask, szID[48], szUrl[2084] } }
        struct { NmHdr hdr; u32 mask; i32 link; u32 state, state_mask; u16 id[48], url[2084]; } *n; int i = 0; const int k = link_walk(w, 0, at_lp(lp));
        if (k < 0 || !(n = calloc(1, sizeof(*n)))) return 0;
        n->mask = 7; n->link = k;
        for (const u16 *s = w->title; s && *s; s++) if (s[0] == '<' && wlow(s[1]) == 'a' && (s[2] == ' ' || s[2] == '>') && i++ == k) { link_attr(s, "id=\"", n->id, 48); link_attr(s, "href=\"", n->url, 2084); break; }
        wm_notify(h, -2, n);
        free(n);
        return 0; }
    default: return def_proc(h, msg, wp, lp, uni);
    }
}

// ==== thanh công cụ ====
typedef struct { i32 image, id; u8 state, style, pad[6]; u64 data, text; } TbButton; // TBBUTTON. state: 1 bật, 2 nhấn, 4 dùng được, 8 ẩn, 0x20 xuống hàng. style: 1 vạch, 2 nút bật tắt, 4 nhóm, 8 có phần sổ xuống
_Static_assert(sizeof(TbButton) == 32, "TBBUTTON");
typedef struct { bool ready; TbButton *b; int n, cap, bw, bh, iw, ih, down, hot, strs; u16 *str[256]; u64 images; u32 ex; } Tool;
static void tool_free(Win *w) { Tool *t = w->ctl; free(t->b); for (int i = 0; i < t->strs; i++) free(t->str[i]); }
static const u16 *tool_text(const Tool *t, const TbButton *b) { return b->text < (u64)t->strs ? t->str[b->text] : NULL; } // mọi chuỗi đều được chép vào bảng str
static u64 tool_string(Tool *t, u16 *s) { if (!s || t->strs == 256) { free(s); return ~0ull; } t->str[t->strs] = s; return (u64)t->strs++; }
static Rect tool_rect(const Win *w, const Tool *t, int i) { // i = n: mép phải và đáy của cả thanh
    const Images *g = images_get(t->images); const bool list = w->style & 0x1000; const int iw = g ? g->w : t->iw, fh = gdi_font_info(ctl_font(w)).height, H = MAX(t->bh, (g ? g->h : t->ih) + 6 + (!list && t->strs ? fh : 0)); int x = 0, y = w->style & 0x40 ? 0 : 2;
    for (int k = 0; k < t->n; k++) {
        const TbButton *b = &t->b[k]; const u16 *s = tool_text(t, b); int W = t->bw;
        if (b->state & 8) { if (k == i) return (Rect){ x, y, x, y }; continue; }
        if (b->style & 1) W = b->image > 0 && b->image < 400 ? b->image : 8;
        else { const int tw = s ? gdi_measure(ctl_font(w), s, -1, NULL) : 0; W = list ? (s ? iw + tw + 14 : MAX(W, iw + 7)) : MAX(MAX(W, iw + 7), s ? tw + 8 : 0); if (b->style & 8) W += 12; }
        if (w->style & 0x200 && x && x + W > width(w->cr)) x = 0, y += H; // TBSTYLE_WRAPABLE
        if (k == i) return (Rect){ x, y, x + W, y + H };
        x += W;
        if (b->state & 0x20) x = 0, y += H;
    }
    return (Rect){ x, y, x, y + H };
}
static int tool_hit(const Win *w, const Tool *t, Pt p) { for (int i = 0; i < t->n; i++) if (!(t->b[i].style & 1) && rect_has(tool_rect(w, t, i), p.x, p.y)) return i; return -1; }
static int tool_find(const Tool *t, u64 id) { for (int i = 0; i < t->n; i++) if (t->b[i].id == (i32)id) return i; return -1; }
static bool tool_insert(Tool *t, int at, TbButton b, bool wide) {
    if (t->n == t->cap) { const int cap = t->cap ? t->cap * 2 : 16; TbButton *p = realloc(t->b, (size_t)cap * sizeof(*p)); if (!p) return false; t->b = p; t->cap = cap; }
    if (is_text(b.text)) b.text = tool_string(t, text_arg(b.text, wide));
    at = MIN(MAX(at, 0), t->n);
    memmove(t->b + at + 1, t->b + at, (size_t)(t->n - at) * sizeof(b));
    t->b[at] = b; t->n++;
    return true;
}
static u64 tool_add_strings(Tool *t, u64 inst, u64 p, bool wide) { // chuỗi tài nguyên, hoặc nhiều chuỗi nối nhau hết bằng chuỗi rỗng
    const u64 first = (u64)t->strs;
    if (inst) { u16 b[260]; return gcall(api_address("user32", "LoadStringW"), 4, inst, p & 0xffff, (u64)b, (u64)260) ? tool_string(t, wdup(b)) : ~0ull; }
    while (p && t->strs < 256 && (wide ? *(u16 *)p : *(u8 *)p)) tool_string(t, text_arg(p, wide)), p += wide ? (wlen((u16 *)p) + 1) * 2 : strlen((char *)p) + 1;
    return first;
}
static void tool_press(TbButton *b, Tool *t, int i) { // nút bật tắt đổi trạng thái; trong nhóm thì các nút liền kề tắt
    if (!(b->style & 2)) return;
    if (!(b->style & 4)) { b->state ^= 1; return; }
    for (int d = -1; d < 2; d += 2) for (int j = i + d; j >= 0 && j < t->n && t->b[j].style & 4 && !(t->b[j].style & 1); j += d) t->b[j].state &= (u8)~1;
    b->state |= 1;
}
static u64 toolbar_proc(u32 h, u32 msg, u64 wp, u64 lp, bool uni) {
    CONTROL(Tool, tool_free);
    if (font_msg(h, w, msg, wp, lp, &r)) return r;
    if (!t->ready) *t = (Tool){ .ready = true, .bw = 23, .bh = 22, .iw = 16, .ih = 16, .down = -1, .hot = -1 };
    const int i = (int)wp, k = msg >= 0x401 && msg <= 0x412 ? tool_find(t, wp) : -1; const bool have = i >= 0 && i < t->n; const Pt p = at_lp(lp);
    static const u8 bits[4] = { 4, 1, 2, 8 };
    switch (msg) {
    case WM_PAINT: {
        Paint ps; const u64 dc = begin_paint(h, &ps); const Images *g = images_get(t->images); const bool list = w->style & 0x1000; const int iw = g ? g->w : t->iw, ih = g ? g->h : t->ih;
        gdi_fill_color(dc, client_box(w), C_FACE); gdi_select(dc, ctl_font(w));
        for (int j = 0; j < t->n; j++) {
            const TbButton *b = &t->b[j]; const Rect q = tool_rect(w, t, j); const u16 *s = tool_text(t, b); const bool off = !(b->state & 4), in = (t->down == j && t->hot == j) || b->state & 3; const int drop = b->style & 8 ? 12 : 0, mid = (q.t + q.b) / 2, x = list ? q.l + 3 : (q.l + q.r - drop - iw) / 2;
            if (rect_empty(q)) continue;
            if (b->style & 1) { gdi_fill_color(dc, (Rect){ (q.l + q.r) / 2, q.t + 2, (q.l + q.r) / 2 + 1, q.b - 2 }, 0xc8c8c8); continue; }
            if (in || (t->hot == j && !off)) gdi_fill_color(dc, q, in ? 0xf7c991 : C_HOT), outline(dc, q, in ? C_ACCENT : 0xf0b070);
            if (g) images_draw(t->images, b->image, dc, x, s && !list ? q.t + 3 : mid - ih / 2, 0, 0, off ? 5 : 1);
            if (s) gdi_label(dc, s, list ? (Rect){ x + (g ? iw + 3 : 3), q.t, q.r, q.b } : (Rect){ q.l, g ? q.t + 3 + ih : q.t, q.r - drop, q.b }, L_SINGLE | L_VCENTER | (list ? 0 : L_CENTER), off ? C_GRAY : 0);
            for (int d = 0; drop && d < 3; d++) gdi_fill_color(dc, (Rect){ q.r - 9 + d, mid - 1 + d, q.r - 4 - d, mid + d }, off ? C_GRAY : 0);
        }
        close_dc(dc);
        return 0; }
    case WM_LBUTTONDOWN: case WM_LBUTTONDBLCLK: {
        const int j = tool_hit(w, t, p); if (j < 0 || !(t->b[j].state & 4)) return 0;
        const Rect q = tool_rect(w, t, j);
        if (t->b[j].style & 0x80 || (t->b[j].style & 8 && p.x >= q.r - 12)) { struct { NmHdr hdr; i32 item, pad; TbButton b; i32 cch, pad2; u64 text; Rect r; } n = { .item = t->b[j].id, .b = t->b[j], .r = q }; wm_notify(h, -710, &n); return 0; } // TBN_DROPDOWN
        t->down = t->hot = j; grab(w); redraw(h);
        return 0; }
    case WM_MOUSEMOVE: {
        const int j = tool_hit(w, t, p); struct { u32 size, flags; u64 h; u32 time, pad; } m = { 24, 2, h, 0, 0 };
        if (j == t->hot) return 0;
        t->hot = j; redraw(h);
        if (j >= 0 && t->down < 0) gcall(api_address("user32", "TrackMouseEvent"), 1, (u64)&m);
        return 0; }
    case WM_MOUSELEAVE: t->hot = -1; redraw(h); return 0;
    case WM_LBUTTONUP: {
        const int j = t->down; if (j < 0 || j >= t->n) return 0;
        const bool ok = tool_hit(w, t, p) == j; const u32 id = (u32)t->b[j].id, up = owner_of(h);
        t->down = -1; ungrab(w);
        if (ok) tool_press(&t->b[j], t, j);
        redraw(h);
        if (ok && up) send(up, WM_COMMAND, id & 0xffff, h);
        return 0; }
    case WM_CAPTURECHANGED: t->down = -1; redraw(h); return 0;
    case WM_SIZE: case 0x421: { // TB_AUTOSIZE
        const u32 up = owner_of(h); int pw, ph; const int H = tool_rect(w, t, t->n).b + 2;
        if (up && !(w->style & 4) && gui_client_size(up, &pw, &ph) && (width(w->wr) != pw || height(w->wr) != H)) set_pos(h, 0, 0, (w->style & 3) == 3 ? ph - H : w->style & 2 ? w->wr.t : 0, pw, H, NOZORDER | NOACTIVATE);
        redraw(h);
        return 0; }
    case 0x401: case 0x402: case 0x403: case 0x404: { if (k < 0) return 0; const u8 bit = bits[msg - 0x401]; t->b[k].state = (u8)(lp & 0xffff ? t->b[k].state | bit : t->b[k].state & ~bit); redraw(h); return 1; }
    case 0x409: case 0x40a: case 0x40b: case 0x40c: return k >= 0 && t->b[k].state & bits[msg - 0x409];
    case 0x411: if (k < 0) return 0; t->b[k].state = (u8)lp; redraw(h); return 1;
    case 0x412: return k < 0 ? ~0ull : t->b[k].state;
    case 0x413: { // TB_ADDBITMAP { inst, id }
        const u64 *v = (const u64 *)lp; if (!v) return ~0ull;
        if (!images_get(t->images)) t->images = images_new(t->iw, t->ih);
        gui_lock();
        Images *g = images_get(t->images); const int at = g ? g->n : -1; const u64 b = !v[0] ? v[1] : v[0] == ~0ull ? 0 : gui_load_bitmap(v[0], v[1] & 0xffff);
        if (b) images_add(t->images, b, 0, 0xc0c0c0); else for (int j = 0; g && j < 16; j++) images_push(g, surf_new(g->w, g->h)); // bộ hình chuẩn của comctl32: để trống
        gui_unlock(); redraw(h);
        return (u64)(i64)at; }
    case 0x414: case 0x444: for (int j = 0; lp && j < i; j++) tool_insert(t, t->n, ((const TbButton *)lp)[j], msg == 0x444); redraw(h); return 1;
    case 0x415: case 0x443: redraw(h); return lp && tool_insert(t, i, *(const TbButton *)lp, msg == 0x443);
    case 0x416: if (!have) return 0; memmove(t->b + i, t->b + i + 1, (size_t)(--t->n - i) * sizeof(TbButton)); t->hot = t->down = -1; redraw(h); return 1;
    case 0x417: if (!have || !lp) return 0; *(TbButton *)lp = t->b[i]; return 1;
    case 0x418: return (u64)t->n;
    case 0x419: return (u64)(i64)tool_find(t, wp);
    case 0x41c: case 0x44d: return tool_add_strings(t, wp, lp, msg == 0x44d);
    case 0x41d: if (!have || !lp || t->b[i].state & 8) return 0; *(Rect *)lp = tool_rect(w, t, i); return 1; // TB_GETITEMRECT, TB_GETRECT: nút ẩn không có khung
    case 0x433: { const int j = tool_find(t, wp); if (j < 0 || !lp || t->b[j].state & 8) return 0; *(Rect *)lp = tool_rect(w, t, j); return 1; }
    case 0x41e: return 0;
    case 0x41f: t->bw = p.x > 0 ? p.x : 23; t->bh = p.y > 0 ? p.y : 22; redraw(h); return 1;
    case 0x420: if (p.x > 0) t->iw = p.x; if (p.y > 0) t->ih = p.y; return 1;
    case 0x430: r = t->images; t->images = lp; redraw(h); return r;
    case 0x431: return t->images;
    case 0x43a: { const Rect q = t->n ? tool_rect(w, t, 0) : (Rect){ 0, 0, t->bw, t->bh }; return pack(width(q), height(q)); }
    case 0x445: return lp ? (u64)(i64)tool_hit(w, t, *(const Pt *)lp) : ~0ull;
    case 0x453: if (lp) { const Rect q = tool_rect(w, t, t->n); *(Pt *)lp = (Pt){ q.r, q.b }; } return lp != 0;
    case 0x454: r = t->ex; t->ex = (u32)lp; return r;
    case 0x455: return t->ex;
    default: return def_proc(h, msg, wp, lp, uni);
    }
}

// ==== chú giải ====
typedef struct { u32 flags; u64 hwnd, id; Rect r; u16 *text; bool ask; } Tip; // flags: 1 id là HWND, 2 canh giữa, 0x10 tự theo dõi chuột, 0x20 chương trình tự đặt chỗ
typedef struct { bool ready, off, up; Tip *t; int n, cap, show, max, delay[4]; u32 back, ink; Pt at; u16 *title; Rect margin; } Tips; // show: mục đang hiện hay sắp hiện, -1 nếu không
typedef struct { u32 size, flags; u64 hwnd, id; Rect r; u64 inst, text, data; } ToolInfo;
static _Atomic int tip_windows; // khai ở nt_user.c: số cửa sổ chú giải đang sống; 0 thì đường thông điệp chuột khỏi tìm
static void tips_free(Win *w) { Tips *t = w->ctl; for (int i = 0; i < t->n; i++) free(t->t[i].text); free(t->t); free(t->title); tip_windows--; }
static int tip_find(const Tips *t, const ToolInfo *k) { for (int i = 0; k && i < t->n; i++) if ((u32)t->t[i].hwnd == (u32)k->hwnd && t->t[i].id == k->id) return i; return -1; }
static u16 *res_text(u64 inst, u64 p, bool wide) { u16 b[512]; return is_text(p) ? text_arg(p, wide) : p && p != ~0ull && gcall(api_address("user32", "LoadStringW"), 4, inst, p, (u64)b, (u64)512) ? wdup(b) : NULL; } // chuỗi, hoặc số của chuỗi tài nguyên
static void tip_text(Tip *t, const ToolInfo *k, bool wide) { free(t->text); t->ask = k->text == ~0ull; t->text = res_text(k->inst, k->text, wide); }
static void tip_hide(u32 h, Tips *t) {
    const int i = t->show; const bool was = t->up;
    t->show = -1; t->up = false;
    own_timer(h, 1, 0); own_timer(h, 2, 0); own_timer(h, 3, 0);
    if (!was) return;
    if (i >= 0 && i < t->n) { NmHdr n = { h, t->t[i].id, (u32)-522, 0 }; send(t->t[i].hwnd, WM_NOTIFY, n.id, &n); } // TTN_POP
    show_window(h, 0);
}
static void tip_pop(u32 h, Win *w, Tips *t, int i, Pt at) { // hiện chú giải thứ i gần at (toạ độ màn hình)
    const Tip k = t->t[i]; u16 *text; Rect wr, cr, q = { 0, 0, t->max > 0 ? t->max : 4096, 0 };
    if (k.ask) { // TTN_GETDISPINFO: NMTTDISPINFO { NMHDR, chuỗi, bộ đệm 80 chữ, inst, ... }
        gui_lock(); const Win *o = win_get(k.hwnd); const bool uni = o && o->uni; gui_unlock();
        u8 n[232] = { 0 }; const NmHdr hd = { h, k.id, (u32)(uni ? -530 : -520), 0 }; u64 p = (u64)(n + 32), inst;
        memcpy(n, &hd, 24); memcpy(n + 24, &p, 8);
        send(k.hwnd, WM_NOTIFY, k.id, n);
        if (win_get(h) != w || i >= t->n) return;
        memcpy(&p, n + 24, 8); memcpy(&inst, n + (uni ? 192 : 112), 8);
        text = res_text(inst, p, uni);
    } else text = wdup(k.text);
    if (!text || !*text) { free(text); return; }
    const u64 dc = gdi_window_dc(DESKTOP, false, NULL), bold = font_px(u"Segoe UI", -12, 700);
    gdi_select(dc, ctl_font(w)); gdi_draw_text(dc, text, -1, &q, 0x400 | L_TABS | (t->max > 0 ? L_WRAP : 0) | (w->style & 2 ? L_NOPREFIX : 0)); gdi_free_dc(dc);
    const int th = t->title && *t->title ? gdi_font_info(bold).height + 4 : 0, W = MAX(q.r, th ? gdi_measure(bold, t->title, -1, NULL) : 0) + 11 + t->margin.l + t->margin.r, H = q.b + th + 6 + t->margin.t + t->margin.b; int x = at.x, y = k.flags & 0x20 ? at.y : at.y + 20;
    if (k.flags & 2 && win_rects(k.flags & 1 ? k.id : k.hwnd, &wr, &cr)) x = (wr.l + wr.r - W) / 2, y = wr.b + 2;
    if (y + H > screen_h) y = MAX(at.y - H - 4, 0);
    gui_lock(); free(w->title); w->title = text; gui_unlock();
    t->show = i; t->up = true;
    NmHdr hd = { h, k.id, (u32)-521, 0 }; send(k.hwnd, WM_NOTIFY, k.id, &hd); // TTN_SHOW
    if (win_get(h) != w) return;
    set_pos(h, (u64)-1, MAX(MIN(x, screen_w - W), 0), y, W, H, NOACTIVATE | SHOWWINDOW);
    redraw(h); update_now(h);
    if (!(k.flags & 0x20)) own_timer(h, 2, t->delay[2] > 0 ? (u32)t->delay[2] : 5000), own_timer(h, 3, 100);
}
static bool tip_left(const Win *tip, const Tip *k) { // chuột đã rời khỏi chỗ của mục: ra ngoài mọi cửa sổ thì không có thông điệp nào báo
    gui_lock();
    const Win *w = at_point(tops, cursor.x, cursor.y, true); if (w == tip) w = at_point(tip->next, cursor.x, cursor.y, true);
    const Win *o = win_get(k->flags & 1 ? k->id : k->hwnd); const Pt q = o ? client_org(o) : (Pt){ 0, 0 }; const bool in = w && w == o && (k->flags & 1 || rect_has(k->r, cursor.x - q.x, cursor.y - q.y));
    gui_unlock();
    return !in;
}
static void tip_mouse(u32 h, Tips *t, u32 hwnd, u32 msg, Pt p) { // một thông điệp chuột của cửa sổ hwnd, p theo client
    int hit = -1;
    if (t->show >= 0 && t->show < t->n && t->t[t->show].flags & 0x20) return;
    if (msg != WM_MOUSEMOVE) { if (t->show >= 0) tip_hide(h, t); return; }
    for (int i = 0; i < t->n && hit < 0; i++) { const Tip *k = &t->t[i]; if (!(k->flags & 0x20) && (k->flags & 1 ? (u32)k->id == hwnd : (u32)k->hwnd == hwnd && rect_has(k->r, p.x, p.y))) hit = i; }
    if (hit == t->show) { if (!t->up) t->at = cursor; return; }
    const bool warm = t->up;
    tip_hide(h, t);
    if (hit >= 0 && !t->off) t->show = hit, t->at = cursor, own_timer(h, 1, warm ? 100 : t->delay[3] > 0 ? (u32)t->delay[3] : 500);
}
static void tip_relay(const Msg *m) { // luồng vừa lấy một thông điệp chuột: các chú giải có TTF_SUBCLASS tự theo dõi
    u32 l[32]; int n = 0;
    gui_lock(); for (const Win *w = tops; w && n < 32; w = w->next) if (w->cls->native == tooltip_proc && w->ctl && w->q == self->gui) l[n++] = w->h; gui_unlock();
    for (int i = 0; i < n; i++) {
        const Win *w = win_get(l[i]); Tips *t = w ? w->ctl : NULL; bool care = false;
        for (int k = 0; t && k < t->n; k++) care |= t->t[k].flags & 0x10 && ((u32)(t->t[k].flags & 1 ? t->t[k].id : t->t[k].hwnd) == (u32)m->hwnd || t->show == k);
        if (care) tip_mouse(l[i], t, (u32)m->hwnd, m->message, at_lp(m->lp));
    }
}
static u64 tooltip_proc(u32 h, u32 msg, u64 wp, u64 lp, bool uni) {
    CONTROL(Tips, tips_free);
    if (!t->ready) *t = (Tips){ .ready = true, .show = -1, .max = -1, .back = 0xffffff, .ink = 0x575757 }, tip_windows++;
    if (font_msg(h, w, msg, wp, lp, &r)) return r;
    ToolInfo *k = (ToolInfo *)lp; const bool wide = msg >= 0x432; const int i = msg >= 0x405 && msg <= 0x439 && msg != 0x407 && msg != 0x412 && msg != 0x420 && msg != 0x421 && lp && lp >= 0x10000 && (msg <= 0x411 || msg >= 0x433) ? tip_find(t, k) : -1;
    switch (msg) {
    case WM_NCHITTEST: return (u32)-1;
    case WM_MOUSEACTIVATE: return 3;
    case WM_PAINT: {
        Paint ps; const u64 dc = begin_paint(h, &ps), bold = font_px(u"Segoe UI", -12, 700); const Rect b = client_box(w), in = { 6 + t->margin.l, 3 + t->margin.t, b.r - 4, b.b }; const int th = t->title && *t->title ? gdi_font_info(bold).height + 4 : 0;
        gdi_fill_color(dc, b, t->back); outline(dc, b, 0x767676);
        if (th) gdi_select(dc, bold), gdi_label(dc, t->title, in, L_NOPREFIX, 0xcc6600);
        gdi_select(dc, ctl_font(w)); gdi_label(dc, w->title ? w->title : empty_text, (Rect){ in.l, in.t + th, in.r, in.b }, L_TABS | (t->max > 0 ? L_WRAP : 0) | (w->style & 2 ? L_NOPREFIX : 0), t->ink);
        close_dc(dc);
        return 0; }
    case WM_TIMER:
        if (wp == 3) { if (t->show >= 0 && t->show < t->n && tip_left(w, &t->t[t->show])) tip_hide(h, t); return 0; }
        own_timer(h, wp, 0); if (wp == 1 && t->show >= 0 && t->show < t->n && !t->up) tip_pop(h, w, t, t->show, t->at); else if (wp == 2 && t->up) t->up = false, show_window(h, 0); return 0; // hết giờ: ẩn, nhưng nhớ mục để không hiện lại khi chuột còn ở đó
    case 0x401: t->off = !wp; if (!wp) tip_hide(h, t); return 0;
    case 0x403: { const int v = (i16)lp; if (wp == 0) t->delay[3] = v > 0 ? v : 500, t->delay[2] = t->delay[3] * 10; else if (wp < 4) t->delay[wp] = v; return 0; } // 1 hiện lại, 2 tự tắt, 3 chờ hiện
    case 0x415: return wp == 2 ? (u64)(t->delay[2] > 0 ? t->delay[2] : 5000) : wp == 1 ? 100 : (u64)(t->delay[3] > 0 ? t->delay[3] : 500);
    case 0x404: case 0x432: { // TTM_ADDTOOL
        if (!k) return 0;
        if (t->n == t->cap) { const int cap = t->cap ? t->cap * 2 : 8; Tip *q = realloc(t->t, (size_t)cap * sizeof(*q)); if (!q) return 0; t->t = q; t->cap = cap; }
        Tip *q = &t->t[t->n]; *q = (Tip){ .flags = k->flags, .hwnd = k->hwnd, .id = k->id, .r = k->r }; tip_text(q, k, wide); t->n++;
        return 1; }
    case 0x405: case 0x433: if (i < 0) return 0; if (t->show == i) tip_hide(h, t); else if (t->show > i) t->show--; free(t->t[i].text); memmove(t->t + i, t->t + i + 1, (size_t)(--t->n - i) * sizeof(*t->t)); return 0;
    case 0x406: case 0x434: if (i >= 0) t->t[i].r = k->r; return 0;
    case 0x409: case 0x436: if (i >= 0) t->t[i].flags = k->flags, t->t[i].r = k->r, tip_text(&t->t[i], k, wide); return 0;
    case 0x40c: case 0x439: if (i >= 0) { tip_text(&t->t[i], k, wide); if (t->up && t->show == i) tip_pop(h, w, t, i, t->at); } return 0;
    case 0x408: case 0x435: if (i < 0) return 0; k->flags = t->t[i].flags; k->r = t->t[i].r; if (is_text(k->text)) text_give(t->t[i].text, k->text, 80, wide); return 1;
    case 0x40b: case 0x438: if (i >= 0 && is_text(k->text)) text_give(t->t[i].text, k->text, wide && wp ? (int)wp : 80, wide); return 0;
    case 0x40d: return (u64)t->n;
    case 0x40f: case 0x43b: if (t->show < 0 || t->show >= t->n || !t->up) return 0; if (k) { const Tip *q = &t->t[t->show]; k->hwnd = q->hwnd; k->id = q->id; k->flags = q->flags; k->r = q->r; } return 1;
    case 0x407: { const Msg *m = (const Msg *)lp; if (m && mouse_msg_of(m->message)) tip_mouse(h, t, (u32)m->hwnd, m->message, at_lp(m->lp)); return 0; }
    case 0x411: if (i < 0) return 0; if (wp) t->t[i].flags |= 0x20, tip_pop(h, w, t, i, t->at); else tip_hide(h, t); return 0; // TTM_TRACKACTIVATE
    case 0x412: t->at = at_lp(lp); if (t->up) set_pos(h, 0, t->at.x, t->at.y, 0, 0, NOSIZE | NOZORDER | NOACTIVATE); return 0;
    case 0x413: t->back = (u32)wp; redraw(h); return 0;
    case 0x414: t->ink = (u32)wp; redraw(h); return 0;
    case 0x416: return t->back;
    case 0x417: return t->ink;
    case 0x418: r = (u64)(i64)t->max; t->max = (i32)lp; return r;
    case 0x419: return (u64)(i64)t->max;
    case 0x41a: if (lp) t->margin = *(const Rect *)lp; return 0;
    case 0x41b: if (lp) *(Rect *)lp = t->margin; return 0;
    case 0x41c: tip_hide(h, t); return 0;
    case 0x41d: redraw(h); return 0;
    case 0x41f: { Rect *q = (Rect *)lp; if (!q) return 0; const int d = wp ? 1 : -1; q->l -= 6 * d; q->t -= 3 * d; q->r += 5 * d; q->b += 3 * d; return 1; }
    case 0x420: case 0x421: free(t->title); t->title = text_arg(lp, msg == 0x421); return 1;
    default: return def_proc(h, msg, wp, lp, uni);
    }
}

// ==== vài hàm rời của comctl32 ====
static u32 bar_window(u32 style, u64 text, u64 parent, u64 id, const char *cls, bool wide) { u16 *n = a2wdup(cls), *t = text_arg(text, wide); u32 err = 0; const Make m = { .style = style, .cls = (u64)n, .title = (u64)t, .parent = parent, .menu = id, .wide = true }; const u32 h = make_window(&m, &err); free(n); free(t); return h; }
API(comctl32_CreateStatusWindowA) { return bar_window(U32(0), arg(c, 1), arg(c, 2), arg(c, 3), "msctls_statusbar32", false); }
API(comctl32_CreateStatusWindowW) { return bar_window(U32(0), arg(c, 1), arg(c, 2), arg(c, 3), "msctls_statusbar32", true); }
API(comctl32_CreateUpDownControl) { // (style, x, y, cx, cy, cha, id, inst, ô đi kèm, trên, dưới, vị trí)
    const u32 h = child_new("msctls_updown32", 0, U32(0), (Rect){ I32(1), I32(2), I32(1) + I32(3), I32(2) + I32(4) }, U32(5), arg(c, 6));
    if (h) send(h, 0x46f, I32(10), I32(9)), send(h, 0x469, arg(c, 8), 0), send(h, 0x471, 0, I32(11));
    return h;
}
API(comctl32_CreateToolbarEx) { // (cha, style, id, số ảnh, inst, id ảnh, nút, số nút, rộng cao nút, rộng cao ảnh, cỡ cấu trúc)
    const u32 h = bar_window(U32(1) | WS_CHILD, 0, arg(c, 0), arg(c, 2), "ToolbarWindow32", true); const u64 b[2] = { arg(c, 4), arg(c, 5) };
    if (!h) return 0;
    if (I32(10)) send(h, 0x420, 0, pack(I32(10), I32(11)));
    if (I32(8)) send(h, 0x41f, 0, pack(I32(8), I32(9)));
    if (I32(3)) send(h, 0x413, I32(3), b);
    send(h, 0x444, U32(7), arg(c, 6)); send(h, 0x421, 0, 0);
    return h;
}
static u64 status_text(Cpu *c, bool wide) { const Rect *r = P(Rect, 1); u16 *s = text_arg(arg(c, 2), wide); if (r) gdi_fill_color(arg(c, 0), *r, C_FACE); if (r && s) gdi_label(arg(c, 0), s, (Rect){ r->l + 3, r->t, r->r, r->b }, L_SINGLE | L_VCENTER | L_NOPREFIX, 0); free(s); return 0; }
API(comctl32_DrawStatusTextA) { return status_text(c, false); }
API(comctl32_DrawStatusTextW) { return status_text(c, true); }
static u64 scaled_icon(Cpu *c, u64 cx, u64 cy, u64 *o) { const u64 h = gcall(api_address("user32", "LoadImageW"), 6, arg(c, 0), arg(c, 1), (u64)1, cx, cy, (u64)0); if (o) *o = h; return h ? 0 : 0x80070714u; }
API(comctl32_LoadIconWithScaleDown) { return scaled_icon(c, U32(2), U32(3), P(u64, 4)); } // (inst, tên, cx, cy, *biểu tượng)
API(comctl32_LoadIconMetric) { const u64 n = U32(2) ? 32 : 16; return scaled_icon(c, n, n, P(u64, 3)); }
#endif
