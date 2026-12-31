// Điều khiển dựng sẵn: nút, nhãn, ô nhập, danh sách, hộp sổ xuống, thanh cuộn của user32, rồi tới các lớp của comctl32.
// nt_user.c gộp tệp này vào cuối, nên dùng được mọi hàm nội bộ ở đó; dịch riêng thì ra tệp rỗng.
#ifdef GUI_PARTS

// ==== đồ dùng chung ====
static u32 parent_of(u32 h, u64 *id) { gui_lock(); Win *w = win_get(h); const u32 p = w && w->parent ? w->parent->h : 0; if (id) *id = w ? w->id : 0; gui_unlock(); return p; }
static void notify(u32 h, u32 code) { u64 id; const u32 p = parent_of(h, &id); if (p) send(p, WM_COMMAND, (id & 0xffff) | (u64)code << 16, h); } // WM_COMMAND cho cha
typedef struct { u64 from, id; u32 code, pad; } NmHdr;
static u64 wm_notify(u32 h, i32 code, void *nm) { // nm bắt đầu bằng NmHdr
    u64 id; const u32 p = parent_of(h, &id); NmHdr *n = nm;
    *n = (NmHdr){ h, id, (u32)code, 0 };
    return p ? send(p, WM_NOTIFY, id, nm) : 0;
}
static u64 notify_plain(u32 h, i32 code) { NmHdr n; return wm_notify(h, code, &n); }
static bool parent_uni(u32 h) { gui_lock(); Win *w = win_get(h); const bool u = !w || !w->parent || w->parent->uni; gui_unlock(); return u; }
static void redraw_part(u32 h, const Rect *r) { gui_lock(); Win *w = win_get(h); if (w && vis_style(w)) invalidate(w, r, true, false); gui_unlock(); }
static void redraw(u32 h) { redraw_part(h, NULL); }
static bool font_msg(u32 h, Win *w, u32 msg, u64 wp, u64 lp, u64 *r) {
    if (msg == WM_SETFONT) { w->font = wp; if (lp & 1) redraw(h); *r = 0; return true; }
    if (msg == WM_GETFONT) { *r = w->font; return true; }
    return false;
}
static u64 owner_color(const Win *w, u32 msg, u64 dc) { u32 p = w->parent ? w->parent->h : w->owner ? w->owner->h : 0; u64 b = p ? send(p, msg, dc, w->h) : 0; return b ? b : gdi_sys_brush(msg == WM_CTLCOLOREDIT || msg == WM_CTLCOLORLISTBOX ? 5 : 15); }
enum { L_CENTER = 1, L_RIGHT = 2, L_VCENTER = 4, L_WRAP = 16, L_SINGLE = 32, L_TABS = 64, L_NOPREFIX = 0x800, L_EDIT = 0x2000, L_PATHDOTS = 0x4000, L_DOTS = 0x8000 }; // DT_*
enum { C_ACCENT = 0xd77800, C_GRAY = 0x808080, C_LINE = 0xc0c0c0, C_FACE = 0xf0f0f0, C_HOT = 0xf7e4cc, C_SEL = 0xd77800, C_WHITE = 0xffffff }; // COLORREF
static bool key_down(const Win *w, int vk) { return w->q->keys[vk] & 0x80; }
static void grab(Win *w) { gui_lock(); capture = w; gui_unlock(); }
static void ungrab(const Win *w) { gui_lock(); if (capture == w) capture = NULL; gui_unlock(); }
static void grab_popup(Win *w) { grab(w); } // danh sách sổ xuống giữ chuột để bắt cú bấm ra ngoài
static u16 *dup_text(u64 p, bool uni) { return p ? text_arg(p, uni) : NULL; }
static Pt at_lp(u64 lp) { return (Pt){ (i16)lp, (i16)(lp >> 16) }; }
static u32 child_new(const char *cls, u32 ex, u32 style, Rect r, u32 parent, u64 id) { // điều khiển con do engine tạo
    u16 *n = a2wdup(cls); u32 err = 0; const Make m = { .ex = ex, .style = style, .cls = (u64)n, .parent = parent, .menu = id, .x = r.l, .y = r.t, .cx = width(r), .cy = height(r), .wide = true }; const u32 h = make_window(&m, &err);
    free(n);
    return h;
}
typedef struct { u32 type, id, item, action, state, pad; u64 hwnd, dc; Rect r; u64 data; } DrawItem;
_Static_assert(sizeof(DrawItem) == 64, "DRAWITEMSTRUCT");
static void draw_check(u64 dc, int x, int y, u32 color) { for (int i = 0; i < 9; i++) { int d = i < 3 ? i : 5 - i; gdi_fill_color(dc, (Rect){ x + i, y + d, x + i + 1, y + d + 2 }, color); } } // dấu tích 9x8, y là hàng của nét đầu

static u64 menu_new(bool popup);                     // nt_menu.c
static void menu_add(u64 menu, const char *text, u32 id, u32 state);
static u32 menu_popup(u64 menu, u32 flags, Pt at, u32 owner, const Rect *avoid);

// ==== nút ====
static void button_image(u64 dc, Win *w, Rect r, bool off) {
    int cx = 0, cy = 0;
    if (w->style & 0x40) gui_icon_size(w->image, &cx, &cy); else { gui_lock(); const Surf *s = surf_from_bitmap(w->image); if (s) cx = s->w, cy = s->h; gui_unlock(); }
    const int x = (r.l + r.r - cx) / 2, y = (r.t + r.b - cy) / 2; const Rect to = { x, y, x + cx, y + cy };
    (void)off;
    if (w->style & 0x40) gui_icon_draw(dc, w->image, to); else gdi_blit_bitmap(dc, w->image, to);
}
static void button_paint(u32 h, Win *w, u32 kind, bool tick) {
    Paint ps;
    u64 dc = begin_paint(h, &ps);
    if (!dc) return;
    const Rect r = client_box(w);
    const bool off = w->style & WS_DISABLED, down = w->pushed && w->inside, lit = focus == w, pushlike = tick && w->style & 0x1000;
    u16 *text = wdup(w->title);
    if (kind == 11) { // BS_OWNERDRAW
        DrawItem di = { 4, (u32)w->id, 0, 1, (down ? 1u : 0) | (lit ? 16u : 0) | (off ? 4u : 0), 0, h, dc, r, 0 };
        if (w->parent) { send(w->parent->h, WM_CTLCOLORBTN, dc, h); send(w->parent->h, WM_DRAWITEM, w->id, &di); }
    } else {
        u64 bg = owner_color(w, (tick && !pushlike) || kind == 7 ? WM_CTLCOLORSTATIC : WM_CTLCOLORBTN, dc);
        const u32 ink = off ? C_GRAY : 0, side = w->style >> 8 & 3, vert = w->style >> 10 & 3, multi = w->style & 0x2000;
        const u32 flow = (multi ? L_WRAP : L_SINGLE) | (side == 1 ? 0 : side == 2 ? L_RIGHT : side == 3 ? L_CENTER : 0), high = multi || vert == 1 ? 0 : vert == 2 ? 8 : L_VCENTER;
        gdi_select(dc, w->font ? w->font : gdi_stock(13));
        gdi_fill(dc, r, bg);
        if (kind == 7) { // BS_GROUPBOX
            const Pt z = gdi_text_size(dc, text, -1);
            outline(dc, (Rect){ 0, z.x ? z.y / 2 : 0, r.r, r.b }, 0xdcdcdc);
            if (z.x) { const int x = side == 2 ? r.r - 12 - z.x : side == 3 ? (r.r - z.x) / 2 : 9; gdi_fill(dc, (Rect){ x - 2, 0, x + 2 + z.x, z.y }, bg); gdi_label(dc, text, (Rect){ x, 0, r.r, z.y }, L_SINGLE, off ? C_GRAY : ~0u); }
        } else if (tick && !pushlike) {
            const bool radio = kind == 4 || kind == 9, left = w->style & 0x20; const int x = left ? r.r - 13 : 0, y = vert == 1 ? 1 : vert == 2 ? r.b - 14 : (r.b - 13) / 2; const u32 line = down || w->check ? C_ACCENT : off ? 0xc0c0c0 : 0x505050;
            const Rect tr = left ? (Rect){ 0, 0, r.r - 18, r.b } : (Rect){ 18, 0, r.r, r.b };
            if (radio) { gdi_disc(dc, (Rect){ x, y, x + 13, y + 13 }, off ? 0xc0c0c0 : line); gdi_disc(dc, (Rect){ x + 1, y + 1, x + 12, y + 12 }, C_WHITE); if (w->check) gdi_disc(dc, (Rect){ x + 3, y + 3, x + 10, y + 10 }, off ? 0xc0c0c0 : C_ACCENT); }
            else {
                gdi_fill_color(dc, (Rect){ x, y, x + 13, y + 13 }, w->check == 1 && !off ? C_ACCENT : C_WHITE); outline(dc, (Rect){ x, y, x + 13, y + 13 }, line);
                if (w->check == 1) draw_check(dc, x + 2, y + 5, off ? 0xc0c0c0 : C_WHITE); else if (w->check == 2) gdi_fill_color(dc, (Rect){ x + 3, y + 3, x + 10, y + 10 }, off ? 0xc0c0c0 : C_ACCENT);
            }
            if (w->image && w->style & 0xc0) button_image(dc, w, tr, off); else gdi_label(dc, text, tr, flow | (multi ? 0 : high), off ? C_GRAY : ~0u);
            if (lit && *text) { Pt z = gdi_text_size(dc, text, -1); gdi_focus(dc, (Rect){ tr.l - 1, (r.b - z.y) / 2 - 1, MIN(tr.l + z.x + 1, r.r), (r.b + z.y) / 2 + 1 }); }
        } else {
            const bool in = down || (pushlike && w->check);
            gdi_fill_color(dc, r, in ? C_HOT : off ? 0xcccccc : 0xe1e1e1);
            outline(dc, r, in ? 0x995400 : lit || kind == 1 ? C_ACCENT : off ? 0xbfbfbf : 0xadadad);
            if (lit || kind == 1) outline(dc, (Rect){ 1, 1, r.r - 1, r.b - 1 }, in ? 0x995400 : C_ACCENT);
            if (w->image && w->style & 0xc0) button_image(dc, w, r, off);
            else if (multi) { Rect t = { 4, 0, r.r - 4, 0 }, full = t; const u32 fl = (side && side != 3 ? flow : flow | L_CENTER) | 0x400; const int th = gdi_draw_text(dc, text, -1, &full, fl); t.t = MAX((r.b - th) / 2, 2); t.b = r.b; gdi_label(dc, text, t, fl & ~0x400u, ink); }
            else gdi_label(dc, text, (Rect){ 3, 1, r.r - 3, r.b - 1 }, (side ? flow : flow | L_CENTER) | high, ink);
            if (lit) gdi_focus(dc, (Rect){ 3, 3, r.r - 3, r.b - 3 });
        }
    }
    free(text);
    close_dc(dc);
}
static void button_click(u32 h, Win *w, u32 kind) {
    gui_lock();
    if (kind == 3) w->check = !w->check;
    else if (kind == 6) w->check = (w->check + 1) % 3;
    else if (kind == 9) { // nhóm radio: từ nút có WS_GROUP gần nhất phía trước tới nút có WS_GROUP kế tiếp
        Win *s = w->parent ? w->parent->child : NULL;
        for (Win *x = s; x; x = x->next) { if (x->style & WS_GROUP) s = x; if (x == w) break; }
        for (Win *x = s; x && (x == s || !(x->style & WS_GROUP)); x = x->next) if (x != w && x->cls == w->cls && (x->style & 15) == 9) { x->style &= ~(u32)WS_TABSTOP; if (x->check) { x->check = 0; if (vis_style(x)) invalidate(x, NULL, true, false); } }
        w->check = 1; w->style |= WS_TABSTOP;
    }
    gui_unlock();
    redraw(h);
    notify(h, 0);
}
static u64 button_proc(u32 h, u32 msg, u64 wp, u64 lp, bool uni) {
    u64 r;
    Win *w = win_get(h);
    if (!w || font_msg(h, w, msg, wp, lp, &r)) return w ? r : 0;
    const u32 kind = w->style & 15;
    const bool tick = (kind >= 2 && kind <= 6) || kind == 9;
    switch (msg) {
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: button_paint(h, w, kind, tick); return 0;
    case WM_NCHITTEST: if (kind == 7) return (u32)-1; return def_proc(h, msg, wp, lp, uni);
    case WM_LBUTTONDOWN: case WM_LBUTTONDBLCLK:
        gui_lock(); capture = w; w->pushed = w->inside = true; gui_unlock();
        set_focus(h);
        redraw(h);
        if (msg == WM_LBUTTONDBLCLK && (w->style & 0x4000 || kind == 11 || kind == 4)) notify(h, 5); // BN_DBLCLK
        return 0;
    case WM_MOUSEMOVE: {
        bool in = rect_has(client_box(w), (i16)lp, (i16)(lp >> 16)), flip = w->pushed && in != w->inside;
        if (w->pushed) w->inside = in;
        if (flip) redraw(h);
        return 0; }
    case WM_KEYDOWN: if (wp == ' ' && !(lp >> 30 & 1)) { w->pushed = w->inside = true; redraw(h); } return 0;
    case WM_KEYUP: if (wp != ' ') return def_proc(h, msg, wp, lp, uni); // fall through
    case WM_LBUTTONUP: {
        gui_lock();
        bool click = w->pushed && w->inside;
        w->pushed = false;
        if (capture == w) capture = NULL;
        gui_unlock();
        redraw(h);
        if (click) button_click(h, w, kind);
        return 0; }
    case WM_CAPTURECHANGED: if (w->pushed) w->pushed = false, redraw(h); return 0;
    case BM_CLICK: if (!(w->style & WS_DISABLED)) button_click(h, w, kind); return 0;
    case WM_SETFOCUS: redraw(h); if (w->style & 0x4000) notify(h, 6); if (kind == 9 && !w->check && !key_down(w, 1) && !w->pushed) button_click(h, w, kind); return 0; // radio nhận tiêu điểm bằng bàn phím thì được chọn
    case WM_KILLFOCUS: if (w->pushed) w->pushed = false; redraw(h); if (w->style & 0x4000) notify(h, 7); return 0;
    case WM_ENABLE: redraw(h); return 0;
    case WM_SETTEXT: r = def_proc(h, msg, wp, lp, uni); redraw(h); return r;
    case WM_GETDLGCODE: return kind == 7 ? 0x100 : kind == 1 ? 0x2010 : tick ? (kind == 4 || kind == 9 ? 0x2040 : 0x2000) : 0x2020;
    case BM_GETCHECK: return (u64)w->check;
    case BM_SETCHECK: if (w->check != (int)wp) { w->check = (int)wp; if (kind == 9 || kind == 4) w->style = wp ? w->style | WS_TABSTOP : w->style & ~(u32)WS_TABSTOP; redraw(h); } return 0;
    case BM_GETSTATE: return (u64)w->check | (w->pushed ? 4 : 0) | (focus == w ? 8 : 0);
    case BM_SETSTATE: w->pushed = w->inside = wp; redraw(h); return 0;
    case BM_SETSTYLE: w->style = (w->style & ~15u) | ((u32)wp & 15); if (lp) redraw(h); return 0;
    case BM_SETIMAGE: r = w->image; w->image = lp; redraw(h); return r;
    case BM_GETIMAGE: return w->image;
    default: return def_proc(h, msg, wp, lp, uni);
    }
}

// ==== nhãn ====
static u64 static_proc(u32 h, u32 msg, u64 wp, u64 lp, bool uni) {
    u64 r;
    Win *w = win_get(h);
    if (!w || font_msg(h, w, msg, wp, lp, &r)) return w ? r : 0;
    const u32 kind = w->style & 31;
    switch (msg) {
    case WM_ERASEBKGND: return 1;
    case WM_CREATE: { // SS_ICON, SS_BITMAP: tiêu đề là tên tài nguyên
        const u16 *t = w->title; u32 id = 0;
        if ((kind == 3 || kind == 14) && t && *t) {
            u64 name = (u64)t;
            if (t[0] == '#') { for (t++; *t >= '0' && *t <= '9'; t++) id = id * 10 + *t - '0'; name = id; }
            else if (t[0] == 0xffff) name = t[1];
            const u64 hnd = kind == 3 ? gui_load_icon(w->inst, name) : gui_load_bitmap(w->inst, name);
            if (hnd) send(h, STM_SETIMAGE, kind == 3 ? 1 : 0, hnd);
        }
        return 0; }
    case WM_PAINT: {
        Paint ps;
        u64 dc = begin_paint(h, &ps);
        const Rect box = client_box(w); const bool off = w->style & WS_DISABLED;
        gdi_select(dc, w->font ? w->font : gdi_stock(13));
        u64 bg = owner_color(w, WM_CTLCOLORSTATIC, dc);
        gdi_fill(dc, box, kind == 4 ? gdi_stock(4) : kind == 5 ? gdi_stock(2) : kind == 6 ? gdi_stock(0) : bg);
        u16 *text = wdup(w->title);
        const bool mid = w->style & 0x200;
        if (kind == 13) { DrawItem di = { 5, (u32)w->id, 0, 1, off ? 4 : 0, 0, h, dc, box, 0 }; if (w->parent) send(w->parent->h, WM_DRAWITEM, w->id, &di); }
        else if (kind == 14 && w->image) { gui_lock(); const Surf *s = surf_from_bitmap(w->image); const int cx = s ? s->w : 0, cy = s ? s->h : 0; gui_unlock(); const int x = mid ? (box.r - cx) / 2 : 0, y = mid ? (box.b - cy) / 2 : 0; if (cx) gdi_blit_bitmap(dc, w->image, (Rect){ x, y, x + cx, y + cy }); }
        else if (kind == 3 && w->image) { int cx = 0, cy = 0; gui_icon_size(w->image, &cx, &cy); const int x = mid ? (box.r - cx) / 2 : 0, y = mid ? (box.b - cy) / 2 : 0; gui_icon_draw(dc, w->image, mid ? (Rect){ x, y, x + cx, y + cy } : (Rect){ 0, 0, MIN(cx, box.r), MIN(cy, box.b) }); }
        else if (kind <= 2 || kind == 11 || kind == 12) {
            const u32 dots = w->style >> 14 & 3;
            gdi_label(dc, text, box, (kind == 1 ? L_CENTER : kind == 2 ? L_RIGHT : 0) | (kind == 11 || kind == 12 || mid || dots ? L_SINGLE | (mid ? L_VCENTER : 0) : L_WRAP) | (dots == 1 ? L_DOTS : dots == 2 ? L_PATHDOTS : dots == 3 ? 0x40000 : 0) | L_TABS | (w->style & 0x80 ? L_NOPREFIX : 0), off ? C_GRAY : ~0u);
        } else if (kind >= 7 && kind <= 9) outline(dc, box, kind == 7 ? 0 : kind == 8 ? 0x808080 : 0xffffff);
        else if (kind == 16) { gdi_fill_color(dc, (Rect){ 0, 0, box.r, 1 }, 0xa0a0a0); gdi_fill_color(dc, (Rect){ 0, 1, box.r, 2 }, 0xffffff); }
        else if (kind == 17) { gdi_fill_color(dc, (Rect){ 0, 0, 1, box.b }, 0xa0a0a0); gdi_fill_color(dc, (Rect){ 1, 0, 2, box.b }, 0xffffff); }
        else if (kind == 18) outline(dc, box, 0xa0a0a0);
        if (w->style & 0x1000) outline(dc, box, 0xa0a0a0);
        free(text);
        close_dc(dc);
        return 0; }
    case WM_NCHITTEST: return w->style & 0x100 ? 1 : (u32)-1; // SS_NOTIFY, nếu không thì chuột đi xuyên
    case WM_LBUTTONDOWN: notify(h, 0); return 0;
    case WM_LBUTTONDBLCLK: notify(h, 1); return 0;
    case WM_ENABLE: redraw(h); return 0;
    case WM_GETDLGCODE: return 0x100;
    case WM_SETTEXT: r = def_proc(h, msg, wp, lp, uni); redraw(h); return r;
    case STM_SETIMAGE: case 0x170: { // STM_SETICON
        r = w->image; w->image = msg == 0x170 ? wp : lp;
        int cx = 0, cy = 0;
        if (kind == 3) gui_icon_size(w->image, &cx, &cy); else { gui_lock(); const Surf *s = surf_from_bitmap(w->image); if (s) cx = s->w, cy = s->h; gui_unlock(); }
        const Rect f = win_frame(w);
        if (cx && !(w->style & 0x240) && (kind == 14 || kind == 3)) set_pos(h, 0, 0, 0, cx + f.l + f.r, cy + f.t + f.b, NOMOVE | NOZORDER | NOACTIVATE); // nhãn hình tự đổi cỡ theo hình
        redraw(h);
        return r; }
    case STM_GETIMAGE: case 0x171: return w->image;
    default: return def_proc(h, msg, wp, lp, uni);
    }
}

// ==== ô nhập ====
typedef struct {
    int *line, lines, cap; bool stale;              // chỗ bắt đầu của từng dòng hiện trên màn hình
    int sel0, sel1, limit, top, xoff, goal, ml, mr; // sel1 là phía con nháy đứng. goal: cột mong muốn khi đi lên, xuống
    bool modified, drag, typing, back_set; u32 back, events; u16 pass, *cue, *old; int old0, old1;
    u8 lead[4]; int lead_n, lead_want;
} Edit;
static Edit *edit_of(Win *w) { Edit *e = w->ctl; if (!e && (e = w->ctl = calloc(1, sizeof(*e)))) e->limit = w->style & 4 ? 0x7ffffffe : 30000, e->stale = true, e->goal = -1, e->ml = e->mr = 2, e->pass = w->style & 0x20 ? 0x25cf : 0; return e; }
static void edit_free(Win *w) { Edit *e = w->ctl; if (e) free(e->line), free(e->cue), free(e->old); }
static const u16 *edit_text(const Win *w) { return w->title ? w->title : empty_text; }
static u64 edit_font(const Win *w) { return w->font ? w->font : gdi_stock(13); }
static int edit_measure(const Win *w, const Edit *e, const u16 *s, int n, int *adv) { // bề rộng, tính cả tab và ô mật khẩu
    const FontInfo fi = gdi_font_info(edit_font(w)); int x = 0;
    if (e->pass) { const u16 p = e->pass; const int one = gdi_measure(edit_font(w), &p, 1, NULL); for (int i = 0; adv && i < n; i++) adv[i] = one; return one * n; }
    for (int i = 0; i < n;) {
        if (s[i] == '\t') { const int to = (x / (fi.ave * 8) + 1) * fi.ave * 8; if (adv) adv[i] = to - x; x = to; i++; continue; }
        int k = i; while (k < n && s[k] != '\t') k++;
        x += gdi_measure(edit_font(w), s + i, k - i, adv ? adv + i : NULL); i = k;
    }
    return x;
}
static bool edit_wraps(const Win *w) { return w->style & 4 && !(w->style & (0x80 | WS_HSCROLL)); }
static void line_push(Edit *e, int at) { if (e->lines == e->cap) { int cap = e->cap ? e->cap * 2 : 16; int *p = realloc(e->line, (size_t)cap * sizeof(int)); if (!p) return; e->line = p; e->cap = cap; } e->line[e->lines++] = at; }
static void edit_layout(Win *w, Edit *e) {
    if (!e->stale) return;
    e->stale = false; e->lines = 0;
    const u16 *s = edit_text(w); const int len = (int)wlen(s);
    line_push(e, 0);
    if (!(w->style & 4)) return;
    const int room = MAX(width(w->cr) - e->ml - e->mr - 1, 10); const bool wrap = edit_wraps(w); int *adv = wrap ? malloc((size_t)(len + 1) * sizeof(int)) : NULL;
    for (int i = 0; i < len;) {
        int k = i; while (k < len && s[k] != '\n') k++;
        int body = k; if (body > i && s[body - 1] == '\r') body--;
        if (adv && body > i) {
            edit_measure(w, e, s + i, body - i, adv);
            for (int a = i, x = 0, brk = -1, j = i; j < body; j++) {
                x += adv[j - i];
                if (x > room && j > a && s[j] != ' ') { const int cut = brk > a ? brk : j; line_push(e, cut); a = cut; x = 0; for (int q = a; q <= j; q++) x += adv[q - i]; brk = -1; }
                if (s[j] == ' ' || s[j] == '\t' || s[j] == '-') brk = j + 1;
            }
        }
        if (k < len) line_push(e, k + 1);
        i = k + 1;
    }
    free(adv);
}
static int edit_line_of(const Edit *e, int at) { int lo = 0, hi = e->lines; while (lo + 1 < hi) { const int k = (lo + hi) / 2; if (e->line[k] <= at) lo = k; else hi = k; } return lo; }
static int edit_line_end(const Win *w, const Edit *e, int l) { // chỗ sau ký tự cuối hiện được của dòng
    const u16 *s = edit_text(w); int z = l + 1 < e->lines ? e->line[l + 1] : (int)wlen(s);
    if (l + 1 < e->lines && z > e->line[l] && s[z - 1] == '\n') { z--; if (z > e->line[l] && s[z - 1] == '\r') z--; }
    return z;
}
static int edit_top_y(const Win *w, int lh) { return w->style & 4 ? 1 : MAX(0, MIN(3, (height(w->cr) - lh) / 2)); }
static int edit_indent(const Win *w, const Edit *e, int l) { // canh giữa, canh phải
    const int side = w->style & 3, room = width(w->cr) - e->ml - e->mr;
    if (!side || (w->style & 4 && !edit_wraps(w))) return 0;
    const int tw = edit_measure(w, e, edit_text(w) + e->line[l], edit_line_end(w, e, l) - e->line[l], NULL);
    return tw >= room ? 0 : side == 1 ? (room - tw) / 2 : room - tw;
}
static Pt edit_pos(const Win *w, const Edit *e, int at) { // toạ độ client của ký tự
    const int l = edit_line_of(e, at), lh = gdi_font_info(edit_font(w)).height;
    return (Pt){ e->ml - e->xoff + edit_indent(w, e, l) + edit_measure(w, e, edit_text(w) + e->line[l], at - e->line[l], NULL), edit_top_y(w, lh) + (l - e->top) * lh };
}
static int edit_at(const Win *w, const Edit *e, int x, int y) { // ký tự gần điểm này nhất
    const int lh = gdi_font_info(edit_font(w)).height, top = edit_top_y(w, lh); int l = w->style & 4 ? e->top + (y < top ? -1 : (y - top) / lh) : 0;
    l = MIN(MAX(l, 0), e->lines - 1);
    const int a = e->line[l], n = edit_line_end(w, e, l) - a; int *adv = malloc((size_t)(n + 1) * sizeof(int)), i = 0, at = e->ml - e->xoff + edit_indent(w, e, l);
    if (adv) { edit_measure(w, e, edit_text(w) + a, n, adv); while (i < n && x >= at + (adv[i] + 1) / 2) at += adv[i++]; while (i < n && !adv[i]) i++; }
    free(adv);
    return a + i;
}
static int edit_rows(const Win *w) { return MAX((height(w->cr) - 1) / MAX(gdi_font_info(edit_font(w)).height, 1), 1); }
static void edit_bars(u32 h, Win *w, Edit *e) {
    if (!(w->style & 4)) return;
    if (w->style & WS_VSCROLL) { const ScrollInfo i = { 28, 15, 0, e->lines - 1, (u32)edit_rows(w), e->top, 0 }; bar_set(h, 1, &i, true); }
    if (w->style & WS_HSCROLL) { int widest = 0; for (int l = 0; l < MIN(e->lines, 2000); l++) widest = MAX(widest, edit_measure(w, e, edit_text(w) + e->line[l], edit_line_end(w, e, l) - e->line[l], NULL)); const ScrollInfo i = { 28, 15, 0, widest + 4, (u32)MAX(width(w->cr), 1), e->xoff, 0 }; bar_set(h, 0, &i, true); }
}
static void edit_caret(u32 h, Win *w, Edit *e) { if (focus == w) { const Pt p = edit_pos(w, e, e->sel1); caret_place(h, p.x, p.y, 1, gdi_font_info(edit_font(w)).height); } }
static void edit_show(u32 h, Win *w, Edit *e) { // cuộn cho thấy con nháy
    edit_layout(w, e);
    const int l = edit_line_of(e, e->sel1), rows = edit_rows(w);
    if (w->style & 4) { if (l < e->top) e->top = l; else if (l >= e->top + rows) e->top = l - rows + 1; }
    if (!edit_wraps(w)) {
        const int x = edit_pos(w, e, e->sel1).x, right = width(w->cr) - e->mr - 1;
        if (x < e->ml) e->xoff = MAX(e->xoff - (e->ml - x) - (width(w->cr) / 4), 0); else if (x > right) e->xoff += x - right + (w->style & 4 ? 0 : width(w->cr) / 4);
        if (!(w->style & 4)) { const int all = edit_measure(w, e, edit_text(w), (int)wlen(edit_text(w)), NULL) + 1, room = width(w->cr) - e->ml - e->mr; e->xoff = MIN(e->xoff, MAX(all - room, 0)); }
    }
    edit_bars(h, w, e);
    edit_caret(h, w, e);
}
static void edit_keep(Win *w, Edit *e) { free(e->old); e->old = wdup(edit_text(w)); e->old0 = e->sel0; e->old1 = e->sel1; }
static bool edit_insert(Win *w, Edit *e, const u16 *s, int n) { // thay đoạn đang chọn. false: hết chỗ
    gui_lock();
    const int len = (int)wlen(edit_text(w)), a = MIN(MIN(e->sel0, e->sel1), len), b = MIN(MAX(e->sel0, e->sel1), len), room = MAX(e->limit - (len - (b - a)), 0), k = MIN(n, room);
    u16 *t = malloc((size_t)(len + k + 1) * 2);
    if (t) {
        const u16 *o = edit_text(w); int m = a;
        memcpy(t, o, (size_t)a * 2);
        for (int i = 0; i < k; i++) { u16 ch = s[i]; if (w->style & 8) ch = wup(ch); else if (w->style & 0x10) ch = wlow(ch); t[m++] = ch; }
        memcpy(t + m, o + b, (size_t)(len - b) * 2);
        t[m + len - b] = 0;
        free(w->title);
        w->title = t; e->sel0 = e->sel1 = m; e->modified = true; e->stale = true; e->goal = -1;
    }
    gui_unlock();
    return k == n;
}
static void edit_paint(u32 h, Win *w, Edit *e, u64 dc) {
    const Rect r = client_box(w); const u32 st = w->style; const bool lit = focus == w || st & 0x100, off = st & WS_DISABLED; const FontInfo fi = gdi_font_info(edit_font(w));
    gdi_select(dc, edit_font(w));
    const u64 bg = owner_color(w, st & (0x800 | WS_DISABLED) ? WM_CTLCOLORSTATIC : WM_CTLCOLOREDIT, dc);
    if (e->back_set) gdi_fill_color(dc, r, e->back); else gdi_fill(dc, r, bg);
    edit_layout(w, e);
    const u32 ink = off ? C_GRAY : gdi_text_color_of(dc); const u16 *text = edit_text(w); const int a = MIN(e->sel0, e->sel1), b = MAX(e->sel0, e->sel1), top = edit_top_y(w, fi.height);
    if (!*text && e->cue && focus != w) gdi_text(dc, e->ml, top, e->cue, -1, C_GRAY);
    for (int l = e->top, y = top; l < e->lines && y < r.b; l++, y += fi.height) {
        const int s = e->line[l], z = edit_line_end(w, e, l); int x = e->ml - e->xoff + edit_indent(w, e, l);
        for (int i = s; i <= z;) { // từng đoạn cùng màu, tách ở tab
            const bool on = lit && i >= a && i < b; int k = i;
            if (i == z) { if (on && w->style & 4 && z < (int)wlen(text)) gdi_fill_color(dc, (Rect){ x, y, x + fi.ave, y + fi.height }, C_SEL); break; }
            while (k < z && text[k] != '\t' && (lit && k >= a && k < b) == on && k - i < 2000) k++;
            const bool tab = k == i; if (tab) k++;
            const int upto = edit_measure(w, e, text + s, k - s, NULL) + e->ml - e->xoff + edit_indent(w, e, l);
            if (on) gdi_fill_color(dc, (Rect){ x, y, upto, y + fi.height }, C_SEL);
            if (!tab && upto > 0 && x < r.r) {
                if (e->pass) { u16 dots[256]; const int n = MIN(k - i, 256); for (int j = 0; j < n; j++) dots[j] = e->pass; gdi_text(dc, x, y, dots, n, on ? C_WHITE : ink); } else gdi_text(dc, x, y, text + i, k - i, on ? C_WHITE : ink);
            }
            x = upto; i = k;
        }
    }
    (void)h;
}
static bool word_char(u16 c) { return c == '_' || (c >= '0' && c <= '9') || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c >= 0xc0; }
static int edit_step(const u16 *s, int len, int at, int dir, bool word) { // đi một ký tự hoặc một từ
    if (!word) {
        at += dir;
        if (at > 0 && at < len && ((s[at] == '\n' && s[at - 1] == '\r') || (s[at] >= 0xdc00 && s[at] < 0xe000))) at += dir;
    } else if (dir < 0) { while (at > 0 && !word_char(s[at - 1])) at--; while (at > 0 && word_char(s[at - 1])) at--; }
    else { while (at < len && word_char(s[at])) at++; while (at < len && !word_char(s[at])) at++; }
    return MIN(MAX(at, 0), len);
}
static void edit_changed(u32 h) { redraw(h); notify(h, 0x400); redraw(h); notify(h, 0x300); } // EN_UPDATE, EN_CHANGE
static void edit_type(u32 h, Win *w, Edit *e, const u16 *s, int n, bool typing) {
    if (!(typing && e->typing && e->sel0 == e->sel1)) edit_keep(w, e);
    e->typing = typing;
    if (typing && !(w->style & (4 | 0x80)) && n == 1) { // ô một dòng không cuộn ngang: chỉ nhận chữ còn vừa
        const int all = edit_measure(w, e, edit_text(w), (int)wlen(edit_text(w)), NULL) + edit_measure(w, e, s, 1, NULL);
        if (e->sel0 == e->sel1 && all > width(w->cr) - e->ml - e->mr) { notify(h, 0x501); return; }
    }
    if (!edit_insert(w, e, s, n)) notify(h, 0x501); // EN_MAXTEXT
    edit_show(h, w, e);
    edit_changed(h);
}
static void edit_menu(u32 h, Win *w, Edit *e, Pt at) {
    static const struct { const char *text; u16 id; } k[] = { { "&Hoàn tác", WM_UNDO }, { NULL, 0 }, { "Cắ&t", WM_CUT }, { "&Chép", WM_COPY }, { "&Dán", WM_PASTE }, { "&Xoá", WM_CLEAR }, { NULL, 0 }, { "Chọn tất &cả", 1 } };
    const bool sel = e->sel0 != e->sel1, lock = w->style & 0x800; u16 *t = NULL; const bool clip_ok = clip_text(&t); const u64 m = menu_new(true);
    free(t);
    for (size_t i = 0; i < sizeof(k) / sizeof(*k); i++) menu_add(m, k[i].text, k[i].id, (k[i].id == WM_UNDO && (!e->old || lock)) || ((k[i].id == WM_CUT || k[i].id == WM_CLEAR) && (!sel || lock)) || (k[i].id == WM_COPY && (!sel || e->pass)) || (k[i].id == WM_PASTE && (lock || !clip_ok)) ? 1 : 0);
    const u32 id = menu_popup(m, 0x100 | 0x80, at, h, NULL); // TPM_RETURNCMD, TPM_NONOTIFY
    menu_free(m);
    if (id == 1) send(h, EM_SETSEL, 0, -1); else if (id) send(h, id, 0, 0);
}
static u16 *rtf_text(const char *s, size_t n) { // chữ trần của một tài liệu RTF: bỏ mọi định dạng và các nhóm không phải nội dung
    u16 *o = malloc((n + 1) * 4 + 4); size_t k = 0; int depth = 0, skip = 0, after = 0; char word[32]; // skip: độ sâu của nhóm đang bỏ, after: số ký tự thay thế còn phải nuốt sau \\u
    static const char *const drop[] = { "fonttbl", "colortbl", "stylesheet", "info", "pict", "object", "header", "footer", "listtable", "listoverridetable", "generator" };
#define PUT(c) do { if (!skip) { if (after) after--; else o[k++] = (u16)(c); } } while (0)
    for (size_t i = 0; o && i < n && s[i]; i++) {
        const char c = s[i];
        if (c == '{') { depth++; continue; }
        if (c == '}') { if (skip == depth) skip = 0; depth--; continue; }
        if (c == '\r' || c == '\n') continue;
        if (c != '\\') { if ((u8)c < 0x80) PUT(c); else { u16 t[2]; int l = 1; while (l < 4 && i + (size_t)l < n && ((u8)s[i + (size_t)l] & 0xc0) == 0x80) l++; const size_t m = a2w(s + i, l, t, 2); for (size_t q = 0; q < m; q++) PUT(t[q]); i += (size_t)l - 1; } continue; }
        const char d = ++i < n ? s[i] : 0;
        if (d == '\'') { char hex[3] = { i + 1 < n ? s[i + 1] : 0, i + 2 < n ? s[i + 2] : 0, 0 }; PUT(strtoul(hex, NULL, 16)); i += 2; continue; }
        if (d == '*') { if (!skip) skip = depth; continue; }
        if (!((d >= 'a' && d <= 'z') || (d >= 'A' && d <= 'Z'))) { if (d == '~') PUT(0xa0); else if (d == '\\' || d == '{' || d == '}') PUT(d); continue; }
        size_t w = 0; while (i < n && ((s[i] >= 'a' && s[i] <= 'z') || (s[i] >= 'A' && s[i] <= 'Z'))) { if (w < 31) word[w++] = s[i]; i++; }
        word[w] = 0;
        char *e; const long v = i < n && (s[i] == '-' || (s[i] >= '0' && s[i] <= '9')) ? strtol(s + i, &e, 10) : (e = (char *)(uintptr_t)s + i, 0);
        i = (size_t)(e - s); if (i >= n || s[i] != ' ') i--;
        if (!strcmp(word, "par") || !strcmp(word, "line")) { PUT('\r'); PUT('\n'); } else if (!strcmp(word, "tab")) PUT('\t'); else if (!strcmp(word, "u")) { PUT((u16)v); if (!skip) after = 1; }
        else for (size_t q = 0; q < sizeof(drop) / sizeof(*drop) && !skip; q++) if (!strcmp(word, drop[q])) skip = depth;
    }
#undef PUT
    if (o) o[k] = 0;
    return o;
}
static u64 edit_proc(u32 h, u32 msg, u64 wp, u64 lp, bool uni) {
    u64 r = 0;
    Win *w = win_get(h);
    if (!w) return 0;
    Edit *e = edit_of(w);
    if (!e) return 0;
    if (!w->ctl_free) w->ctl_free = edit_free;
    if (font_msg(h, w, msg, wp, lp, &r)) { if (msg == WM_SETFONT) e->stale = true, edit_show(h, w, e); return r; }
    const u16 *text = edit_text(w); const int len = (int)wlen(text);
    const bool multi = w->style & 4, locked = w->style & 0x800;
    if (e->sel0 > len) e->sel0 = len;
    if (e->sel1 > len) e->sel1 = len;
    if (msg == WM_CHAR) { if (wp == 3 || wp == 24 || wp == 22 || wp == 26) msg = wp == 3 ? WM_COPY : wp == 24 ? WM_CUT : wp == 22 ? WM_PASTE : WM_UNDO; } // Ctrl+C, X, V, Z
    if (locked && (msg == WM_CHAR || msg == WM_PASTE || msg == WM_CLEAR || msg == WM_CUT || msg == WM_UNDO)) { if (msg == WM_CHAR && wp == 1) return send(h, EM_SETSEL, 0, -1); return 0; }
    switch (msg) {
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: { Paint ps; const u64 dc = begin_paint(h, &ps); if (dc) edit_paint(h, w, e, dc), close_dc(dc); return 0; }
    case WM_PRINTCLIENT: edit_paint(h, w, e, wp); return 0;
    case WM_SIZE: e->stale = true; edit_layout(w, e); e->top = MIN(e->top, MAX(e->lines - 1, 0)); edit_bars(h, w, e); edit_caret(h, w, e); redraw(h); return 0;
    case WM_LBUTTONDOWN: {
        const Pt p = at_lp(lp);
        edit_layout(w, e);
        e->sel1 = edit_at(w, e, p.x, p.y); e->typing = false; e->goal = -1;
        if (!(wp & 4)) e->sel0 = e->sel1;
        e->drag = true; grab(w);
        if (focus != w) set_focus(h);
        break; }
    case WM_LBUTTONDBLCLK: { const Pt p = at_lp(lp); edit_layout(w, e); const int at = edit_at(w, e, p.x, p.y); int a = at, b = at; while (a > 0 && word_char(text[a - 1])) a--; while (b < len && word_char(text[b])) b++; e->sel0 = a; e->sel1 = b; break; }
    case WM_MOUSEMOVE: if (!e->drag) return 0; { const Pt p = at_lp(lp); const int at = edit_at(w, e, p.x, p.y); if (at == e->sel1) return 0; e->sel1 = at; } break;
    case WM_LBUTTONUP: if (e->drag) { e->drag = false; ungrab(w); } return 0;
    case WM_CAPTURECHANGED: e->drag = false; return 0;
    case WM_MOUSEWHEEL: if (!multi || e->lines <= edit_rows(w)) return def_proc(h, msg, wp, lp, uni); send(h, 0xb6, 0, -(i16)(wp >> 16) / 40); return 0;
    case WM_CONTEXTMENU: { Pt p = at_lp(lp); if ((u32)lp == ~0u) { Rect wr, cr; win_rects(h, &wr, &cr); p = (Pt){ cr.l + 8, cr.t + 8 }; } if (focus != w) set_focus(h); edit_menu(h, w, e, p); return 0; }
    case WM_SETFOCUS: edit_show(h, w, e); redraw(h); notify(h, 0x100); return 0;
    case WM_KILLFOCUS: gui_lock(); if (caret.h == h) caret.h = 0, desk_stale = pend.dirty = true; gui_unlock(); redraw(h); notify(h, 0x200); return 0;
    case WM_ENABLE: redraw(h); return 0;
    case WM_CHAR: {
        u16 ch = (u16)wp;
        if (ch == 1) { e->sel0 = 0; e->sel1 = len; break; } // Ctrl+A
        if (ch == 8 || ch == 127) { if (e->sel0 == e->sel1) { if (!e->sel1) return 0; e->sel0 = edit_step(text, len, e->sel1, -1, ch == 127); e->typing = false; } edit_type(h, w, e, NULL, 0, false); return 0; }
        if (ch == '\r' || ch == '\n') { if (multi) edit_type(h, w, e, (const u16[2]){ '\r', '\n' }, 2, true); return 0; }
        if (ch < 32 && ch != '\t') return 0;
        if (ch == '\t' && !multi) return 0;
        if (w->style & 0x2000 && !(ch >= '0' && ch <= '9')) return 0; // ES_NUMBER
        edit_type(h, w, e, &ch, 1, true);
        return 0; }
    case WM_KEYDOWN: {
        const bool shift = key_down(w, 0x10), ctrl = key_down(w, 0x11); int at = e->sel1;
        edit_layout(w, e);
        const int l = edit_line_of(e, at);
        switch (wp) {
        case 0x25: at = !shift && e->sel0 != at ? MIN(e->sel0, at) : edit_step(text, len, at, -1, ctrl); break;
        case 0x27: at = !shift && e->sel0 != at ? MAX(e->sel0, at) : edit_step(text, len, at, 1, ctrl); break;
        case 0x24: at = ctrl ? 0 : e->line[l]; break;
        case 0x23: at = ctrl ? len : edit_line_end(w, e, l); break;
        case 0x26: case 0x28: case 0x21: case 0x22: {
            if (!multi) { at = edit_step(text, len, at, wp & 1 || wp == 0x26 ? -1 : 1, false); break; }
            const int rows = wp == 0x21 || wp == 0x22 ? edit_rows(w) : 1, to = l + (wp == 0x26 || wp == 0x21 ? -rows : rows), keep = e->goal >= 0 ? e->goal : edit_pos(w, e, at).x, lh = gdi_font_info(edit_font(w)).height;
            const int k = MIN(MAX(to, 0), e->lines - 1);
            if (k != l) at = edit_at(w, e, keep, edit_top_y(w, lh) + (k - e->top) * lh + lh / 2 - (k < e->top ? 0 : 0));
            if (k < e->top) { const int t = e->top; e->top = k; at = edit_at(w, e, keep, edit_top_y(w, lh) + lh / 2); e->top = t; }
            e->goal = keep; e->sel1 = at; if (!shift) e->sel0 = at; e->typing = false;
            edit_show(h, w, e); redraw(h);
            return 0; }
        case 0x2e:
            if (locked) return 0;
            if (shift && e->sel0 != e->sel1) { send(h, WM_CUT, 0, 0); return 0; }
            if (e->sel0 == e->sel1) { e->sel0 = at; e->sel1 = edit_step(text, len, at, 1, ctrl); if (e->sel0 == e->sel1) return 0; }
            edit_type(h, w, e, NULL, 0, false);
            return 0;
        case 0x2d: if (ctrl) send(h, WM_COPY, 0, 0); else if (shift) send(h, WM_PASTE, 0, 0); return 0;
        default: return def_proc(h, msg, wp, lp, uni);
        }
        e->sel1 = at; if (!shift) e->sel0 = at;
        e->goal = -1; e->typing = false;
        break; }
    case WM_SETTEXT: {
        r = def_proc(h, msg, wp, lp, uni);
        e->sel0 = e->sel1 = 0; e->modified = false; e->stale = true; e->top = e->xoff = 0; free(e->old); e->old = NULL;
        edit_show(h, w, e);
        if (multi) redraw(h); else edit_changed(h);
        return r; }
    case WM_COPY: case WM_CUT: {
        const int a = MIN(e->sel0, e->sel1), b = MAX(e->sel0, e->sel1);
        if (b > a && !e->pass) { gui_lock(); clip_put(text + a, b - a); gui_unlock(); if (msg == WM_CUT) edit_type(h, w, e, NULL, 0, false); }
        return 0; }
    case WM_CLEAR: if (e->sel0 != e->sel1) edit_type(h, w, e, NULL, 0, false); return 0;
    case WM_PASTE: { u16 *t = NULL; if (clip_text(&t)) { int n = (int)wlen(t); if (!multi) for (int i = 0; i < n; i++) if (t[i] == '\r' || t[i] == '\n') n = i; edit_type(h, w, e, t, n, false); } free(t); return 0; } // ô một dòng chỉ cắt ở chỗ xuống dòng khi dán; WM_SETTEXT, EM_REPLACESEL giữ nguyên chữ như Windows
    case WM_UNDO: case 0xc7: { // EM_UNDO
        if (!e->old) return 0;
        u16 *now = wdup(text); const int a = e->sel0, b = e->sel1;
        gui_lock(); free(w->title); w->title = e->old; gui_unlock();
        e->sel0 = e->old0; e->sel1 = e->old1; e->old = now; e->old0 = a; e->old1 = b; e->stale = e->modified = true; e->typing = false;
        edit_show(h, w, e); edit_changed(h);
        return 1; }
    case EM_REPLACESEL: { u16 *t = dup_text(lp, uni); edit_type(h, w, e, t, t ? (int)wlen(t) : 0, false); if (!wp) { free(e->old); e->old = NULL; } free(t); return 0; }
    case EM_GETSEL: { const u32 a = (u32)MIN(e->sel0, e->sel1), b = (u32)MAX(e->sel0, e->sel1); if (wp) *(u32 *)wp = a; if (lp) *(u32 *)lp = b; return pack((int)MIN(a, 65535u), (int)MIN(b, 65535u)); }
    case EM_SETSEL: { const i32 a = (i32)wp, b = (i32)lp; if (a == -1) { e->sel0 = e->sel1; redraw(h); edit_caret(h, w, e); return 0; } e->sel0 = MIN(MAX(a, 0), len); e->sel1 = b < 0 ? len : MIN(b, len); e->typing = false; edit_layout(w, e); edit_caret(h, w, e); redraw(h); return 1; }
    case 0xb2: *(Rect *)lp = (Rect){ e->ml, 0, width(w->cr) - e->mr, height(w->cr) }; return 0;         // EM_GETRECT
    case 0xb5: case 0x115: { // EM_SCROLL, WM_VSCROLL
        const int code = (int)wp & 0xffff, rows = edit_rows(w); int to = e->top;
        edit_layout(w, e);
        if (code == 0) to--; else if (code == 1) to++; else if (code == 2) to -= rows; else if (code == 3) to += rows; else if (code == 4 || code == 5) to = w->bar[1].track; else if (code == 6) to = 0; else if (code == 7) to = e->lines; else return 0;
        to = MIN(MAX(to, 0), MAX(e->lines - rows, 0));
        const int d = to - e->top; e->top = to; edit_bars(h, w, e); edit_caret(h, w, e); redraw(h); notify(h, 0x602);
        return (u64)(d & 0xffff) | 0x10000; }
    case 0x114: { const int code = (int)wp & 0xffff, step = code < 2 ? 16 : width(w->cr) / 2; int to = e->xoff; if (code == 0 || code == 2) to -= step; else if (code == 1 || code == 3) to += step; else if (code == 4 || code == 5) to = w->bar[0].track; else return 0; e->xoff = MIN(MAX(to, 0), MAX(bar_top(&w->bar[0]), 0)); edit_bars(h, w, e); edit_caret(h, w, e); redraw(h); notify(h, 0x601); return 0; }
    case 0xb6: edit_layout(w, e); e->top = MIN(MAX(e->top + (i32)lp, 0), MAX(e->lines - 1, 0)); edit_bars(h, w, e); edit_caret(h, w, e); redraw(h); return multi; // EM_LINESCROLL
    case 0xb7: edit_show(h, w, e); redraw(h); return 1;                                                       // EM_SCROLLCARET
    case EM_GETMODIFY: return e->modified;
    case EM_SETMODIFY: e->modified = wp; return 0;
    case EM_GETLINECOUNT: edit_layout(w, e); return (u64)e->lines;
    case 0xbb: edit_layout(w, e); { const int l = (i32)wp < 0 ? edit_line_of(e, e->sel1) : (i32)wp; return l < e->lines ? (u64)e->line[l] : ~0ull; } // EM_LINEINDEX
    case 0xc1: edit_layout(w, e); { const int l = edit_line_of(e, (i32)wp < 0 ? e->sel1 : MIN((i32)wp, len)); return (u64)(edit_line_end(w, e, l) - e->line[l]); } // EM_LINELENGTH
    case 0xc4: { // EM_GETLINE: từ đầu của bộ đệm là cỡ của nó
        edit_layout(w, e);
        const int l = multi ? (i32)wp : 0; if (l < 0 || l >= e->lines) return 0;
        const int n = edit_line_end(w, e, l) - e->line[l], cap = *(const u16 *)lp;
        if (uni) { memcpy((void *)lp, text + e->line[l], (size_t)MIN(n, cap) * 2); if (n < cap) ((u16 *)lp)[n] = 0; return (u64)MIN(n, cap); }
        char *a = malloc((size_t)n * 3 + 1); if (!a) return 0;
        const int k = (int)w2a(text + e->line[l], n, a, (size_t)n * 3 + 1); memcpy((void *)lp, a, (size_t)MIN(k, cap)); if (k < cap) ((char *)lp)[k] = 0; free(a); return (u64)MIN(k, cap); }
    case EM_SETLIMITTEXT: e->limit = wp ? (int)MIN(wp, 0x7ffffffeu) : 0x7ffffffe; return 0;
    case 0xd5: return (u64)e->limit;
    case 0xc6: return e->old != NULL;
    case 0xcd: free(e->old); e->old = NULL; return 0;
    case 0xc9: edit_layout(w, e); return (u64)edit_line_of(e, (i32)wp < 0 ? e->sel1 : (i32)wp);
    case 0xcc: e->pass = (u16)wp; w->style = wp ? w->style | 0x20 : w->style & ~0x20u; redraw(h); return 0;
    case 0xd2: return e->pass;
    case 0xce: return multi ? (u64)e->top : 0;
    case EM_SETREADONLY: w->style = wp ? w->style | 0x800 : w->style & ~0x800u; redraw(h); return 1;
    case 0xd3: { const FontInfo f = gdi_font_info(edit_font(w)); if (wp & 1) e->ml = (lp & 0xffff) == 0xffff ? f.ave / 2 : (int)(lp & 0xffff); if (wp & 2) e->mr = (lp >> 16 & 0xffff) == 0xffff ? f.ave / 2 : (int)(lp >> 16 & 0xffff); e->ml = MAX(e->ml, 1); e->mr = MAX(e->mr, 1); e->stale = true; edit_show(h, w, e); redraw(h); return 0; }
    case 0xd4: return pack(e->ml, e->mr);
    case 0xd6: if ((i32)wp < 0 || (i32)wp > len) return ~0ull; { edit_layout(w, e); const Pt p = edit_pos(w, e, (i32)wp); return pack(p.x, p.y); }
    case 0xd7: { edit_layout(w, e); const Pt p = at_lp(lp); const int at = edit_at(w, e, p.x, p.y); return pack(at, edit_line_of(e, at)); }
    case 0x1501: free(e->cue); e->cue = dup_text(lp, uni); redraw(h); return 1;                               // EM_SETCUEBANNER
    case WM_GETDLGCODE: return 0x89 | (multi ? 4 : 0);
    // vài lệnh hay gặp của RichEdit
    case 0x435: e->limit = lp ? (int)MIN(lp, 0x7ffffffeu) : 0x7ffffffe; return 0;                             // EM_EXLIMITTEXT
    case 0x434: ((i32 *)lp)[0] = MIN(e->sel0, e->sel1); ((i32 *)lp)[1] = MAX(e->sel0, e->sel1); return 0;    // EM_EXGETSEL
    case 0x437: { const i32 *q = (const i32 *)lp; return send(h, EM_SETSEL, q[0], q[1]); }                   // EM_EXSETSEL
    case 0x436: return (u64)edit_line_of(e, (i32)lp);                                                         // EM_EXLINEFROMCHAR
    case 0x443: r = e->back_set ? e->back : 0xffffff; e->back_set = !wp; e->back = (u32)lp; redraw(h); return r; // EM_SETBKGNDCOLOR
    case 0x43e: { const int lo = MIN(e->sel0, e->sel1), hi = MAX(e->sel0, e->sel1); if (!lp) return 0; const u16 *t = edit_text(w); if (uni) { memcpy((void *)lp, t + lo, (size_t)(hi - lo) * 2); ((u16 *)lp)[hi - lo] = 0; return (u64)(hi - lo); } char *q = (char *)lp; const size_t k = hi > lo ? w2a(t + lo, hi - lo, NULL, 0) : 0; if (k) w2a(t + lo, hi - lo, q, k + 1); q[k] = 0; return k; } // EM_GETSELTEXT
    case 0x44b: { const i32 *q = (const i32 *)lp; const int lo = MAX(q[0], 0), hi = q[1] < 0 ? len : MIN(q[1], len); u8 *o; memcpy(&o, q + 2, 8); if (!o || hi < lo) return 0; const u16 *t = edit_text(w); if (uni) { memcpy(o, t + lo, (size_t)(hi - lo) * 2); ((u16 *)(void *)o)[hi - lo] = 0; return (u64)(hi - lo); } const size_t k = hi > lo ? w2a(t + lo, hi - lo, NULL, 0) : 0; if (k) w2a(t + lo, hi - lo, (char *)o, k + 1); o[k] = 0; return k; } // EM_GETTEXTRANGE
    case 0x45f: { const u32 *g = (const u32 *)wp; if (!g) return 0x80070057u; int n = len; const u16 *t = edit_text(w); if (!(g[0] & 1)) for (int i = 0; i < len; i++) n -= t[i] == '\r' && t[i + 1] == '\n'; return (u64)(g[0] & 16 ? n * (g[1] == 1200 ? 2 : 1) : n); } // EM_GETTEXTLENGTHEX, GTL_USECRLF 1, GTL_NUMBYTES 16
    case 0x461: { const u32 *g = (const u32 *)wp; const bool wide = g && g[1] == 1200, sel = g && g[0] & 2; u16 *t = wide ? wdup((const u16 *)lp) : a2wdup(lp ? (const char *)lp : ""); if (t && !memcmp(t, u"{\\rtf", 10)) { char *x = malloc(wlen(t) * 4 + 1); if (x) { w2a(t, -1, x, wlen(t) * 4 + 1); u16 *z = rtf_text(x, strlen(x)); free(t); t = z; free(x); } } send(h, sel ? 0xc2 : WM_SETTEXT, 0, t); free(t); return 1; } // EM_SETTEXTEX, ST_SELECTION 2
    case 0x445: r = e->events; e->events = (u32)lp; return r;                                               // EM_SETEVENTMASK
    case 0x43b: return e->events;                                                                             // EM_GETEVENTMASK
    case 0x444: case 0x447: case 0x45b: return 1;                                                             // EM_SETCHARFORMAT, EM_SETPARAFORMAT, EM_AUTOURLDETECT: khung chữ một kiểu
    case 0x43a: { // EM_GETCHARFORMAT: cỡ theo twip, nét và tên của phông đang dùng
        u8 *o = (u8 *)lp; u32 *f = (u32 *)lp; if (!f || f[0] < 60) return 0;
        struct { i32 height, width, esc, orient, weight; u8 italic, under, strike, charset, prec[4]; u16 face[32]; } g = { 0 };
        if (!gcall(api_address("gdi32", "GetObjectW"), 3, edit_font(w), (u64)sizeof g, (u64)&g)) return 0;
        const bool narrow = f[0] == 60 || f[0] == 84; // CHARFORMATA, CHARFORMAT2A
        f[1] = 0xf800000f; f[2] = (g.weight >= 600 ? 1u : 0) | (g.italic ? 2u : 0) | (g.under ? 4u : 0) | (g.strike ? 8u : 0); f[3] = (u32)(g.height < 0 ? -g.height : gdi_font_info(edit_font(w)).height) * 15; f[4] = 0; f[5] = 0;
        o[24] = g.charset; o[25] = g.prec[3];
        if (narrow) { char *t = w2adup(g.face); snprintf((char *)o + 26, 32, "%s", t ? t : ""); free(t); } else if (f[0] >= 92) memcpy(o + 26, g.face, 64);
        return f[1]; } // EM_GETCHARFORMAT
    case 0x442: return e->sel0 == e->sel1 ? 0 : abs(e->sel0 - e->sel1) > 1 ? 5 : 1;                              // EM_SELECTIONTYPE: SEL_TEXT, SEL_MULTICHAR
    case 0x432: return !(w->style & 0x800) && gcall(api_address("user32", "IsClipboardFormatAvailable"), 1, (u64)13) != 0; // EM_CANPASTE
    case 0x44d: case 0x44e: return w->style & 0x800;                                                          // EM_SETOPTIONS, EM_GETOPTIONS
    case 0x449: { // EM_STREAMIN: chữ thuần, hoặc RTF đã bỏ định dạng
        // richedit.h packs EDITSTREAM on 4-byte boundaries, including Win64.
        if (!lp) return 0;
        u8 *es=(u8 *)lp;
        size_t width=wow_on ? 4 : 8;
        u64 cookie=0,fn=0;
        memcpy(&cookie,es,width);
        memcpy(&fn,es+width+4,width);
        char *buf=NULL;
        size_t n=0,cap=0;
        u8 *chunk=malloc(4096+sizeof(i32));
        u32 err=!fn ? 87 : !chunk ? 8 : 0;
        while (!err) {
            i32 *got=(i32 *)(void *)(chunk+4096);
            *got=0;
            err=(u32)gcall(fn,4,cookie,(u64)chunk,(u64)4096,(u64)got);
            if (err || !*got) break;
            if ((u32)*got>4096 || n>SIZE_MAX-(size_t)*got-2) { err=13; break; }
            size_t need=n+(size_t)*got+2;
            if (need>cap) {
                cap=need>SIZE_MAX/2 ? need : need*2;
                char *q=realloc(buf,cap);
                if (!q) {err=8;break;}
                buf=q;
            }
            memcpy(buf+n,chunk,(size_t)*got);
            n+=(size_t)*got;
        }
        free(chunk);
        memcpy(es+width,&err,sizeof err);
        if (err) { free(buf);return 0; }
        if (buf) { buf[n] = 0; buf[n + 1] = 0; u16 *t = wp & 2 && !memcmp(buf, "{\\rtf", MIN(n, 5)) ? rtf_text(buf, n) : wp & 0x10 ? wdup((u16 *)(void *)buf) : a2wdup(buf); send(h, WM_SETTEXT, 0, t); free(t); free(buf); }
        return n; }
    default: return def_proc(h, msg, wp, lp, uni);
    }
    edit_show(h, w, e);
    redraw(h);
    return r;
}

// ==== danh sách ====
typedef struct { u16 *s; u64 data; int h; bool sel; } LbItem;
typedef struct { LbItem *it; int n, cap, top, cur, anchor, ih, extent, xoff, col; u32 boss; bool drag; double again; } List_; // boss: hộp sổ xuống đang giữ danh sách này
static bool lb_strings(const Win *w) { return !(w->style & 0x30) || w->style & 0x40; }
static bool lb_many(const Win *w) { return w->style & 0x808; }
static void lb_free(Win *w) { List_ *l = w->ctl; if (!l) return; for (int i = 0; i < l->n; i++) free(l->it[i].s); free(l->it); }
static List_ *lb_of(Win *w) { List_ *l = w->ctl; if (!l && (l = w->ctl = calloc(1, sizeof(*l)))) l->cur = -1, l->ih = 16, w->ctl_free = lb_free; return l; }
static int lb_h(const Win *w, const List_ *l, int i) { return w->style & 0x20 && i >= 0 && i < l->n ? MAX(l->it[i].h, 1) : MAX(l->ih, 1); }
static u32 lb_target(const Win *w, const List_ *l, u64 *id) { *id = w->id; return l->boss ? l->boss : w->parent ? w->parent->h : 0; }
static void lb_notify(u32 h, Win *w, List_ *l, int code) { u64 id; const u32 p = lb_target(w, l, &id); if (!p) return; if (l->boss) send(p, WM_USER_LIST, code, h); else if (w->style & 1) send(p, WM_COMMAND, (id & 0xffff) | (u64)((u32)code & 0xffff) << 16, h); }
static int lb_rows(const Win *w, const List_ *l) { int y = 0, k = l->top; const int H = height(w->cr); while (k < l->n && y + lb_h(w, l, k) <= H) y += lb_h(w, l, k++); if (k >= l->n) k += (H - y) / MAX(l->ih, 1); return MAX(k - l->top, 1); }
static int lb_col_w(const Win *w, const List_ *l) { return l->col ? l->col : MAX(width(w->cr) / 2, 60); }
static Rect lb_rect(const Win *w, const List_ *l, int i) {
    if (w->style & 0x200) { const int per = MAX(height(w->cr) / MAX(l->ih, 1), 1), cw = lb_col_w(w, l), c = i / per - l->top / per, r = i % per; return (Rect){ c * cw, r * l->ih, (c + 1) * cw, (r + 1) * l->ih }; }
    int y = 0;
    if (i >= l->top) for (int k = l->top; k < i; k++) y += lb_h(w, l, k); else for (int k = i; k < l->top; k++) y -= lb_h(w, l, k);
    return (Rect){ 0, y, width(w->cr), y + lb_h(w, l, i) };
}
static int lb_hit(const Win *w, const List_ *l, int x, int y) { // -1: không trúng dòng nào
    if (w->style & 0x200) { const int per = MAX(height(w->cr) / MAX(l->ih, 1), 1), i = (x / lb_col_w(w, l) + l->top / per) * per + y / MAX(l->ih, 1); return x >= 0 && y >= 0 && y < per * l->ih && i < l->n ? i : -1; }
    if (y < 0) return -1;
    for (int i = l->top, at = 0; i < l->n; i++) { at += lb_h(w, l, i); if (y < at) return i; }
    return -1;
}
static void lb_bars(u32 h, Win *w, List_ *l) {
    if (w->style & 0x200) { const int per = MAX(height(w->cr) / MAX(l->ih, 1), 1); if (w->style & WS_HSCROLL) { const ScrollInfo i = { 28, 7, 0, MAX((l->n + per - 1) / per - 1, 0), (u32)MAX(width(w->cr) / lb_col_w(w, l), 1), l->top / per, 0 }; bar_set(h, 0, &i, true); } return; }
    if (l->boss || w->style & WS_VSCROLL || w->bar[1].used) {
        const ScrollInfo i = { 28, 7 | (w->style & 0x1000 ? 8u : 0), 0, MAX(l->n - 1, 0), (u32)lb_rows(w, l), l->top, 0 };
        if (w->style & WS_VSCROLL || w->bar[1].used || l->n > lb_rows(w, l)) bar_set(h, 1, &i, true);
    }
    if (l->extent > width(w->cr) && (w->style & WS_HSCROLL || w->bar[0].used)) { const ScrollInfo i = { 28, 7, 0, l->extent, (u32)width(w->cr), l->xoff, 0 }; bar_set(h, 0, &i, true); }
}
static void lb_to(u32 h, Win *w, List_ *l, int top) {
    if (!(w->style & 0x200)) { int y = 0, k = l->n; const int H = height(w->cr); while (k > 0 && y + lb_h(w, l, k - 1) <= H) y += lb_h(w, l, --k); top = MIN(top, k); } else top -= top % MAX(height(w->cr) / MAX(l->ih, 1), 1);
    top = MAX(top, 0);
    if (top != l->top) l->top = top, redraw(h);
    lb_bars(h, w, l);
}
static void lb_see(u32 h, Win *w, List_ *l, int i) { if (i < 0) return; const int rows = w->style & 0x200 ? MAX(height(w->cr) / MAX(l->ih, 1), 1) * MAX(width(w->cr) / lb_col_w(w, l), 1) : lb_rows(w, l); if (i < l->top) lb_to(h, w, l, i); else if (i >= l->top + rows) lb_to(h, w, l, w->style & 0x200 ? i - rows + MAX(height(w->cr) / MAX(l->ih, 1), 1) : i - rows + 1); }
static int lb_compare(const u16 *a, const u16 *b) { for (;; a++, b++) { const u16 x = wlow(*a), y = wlow(*b); if (x != y) return x < y ? -1 : 1; if (!x) return 0; } }
static int lb_measure_item(u32 h, Win *w, List_ *l, int i, u64 data) { u64 id; const u32 p = lb_target(w, l, &id); struct { u32 type, id, item, w, h, pad; u64 data; } m = { l->boss ? 3 : 2, 0, (u32)i, (u32)width(w->cr), (u32)l->ih, 0, data }; if (l->boss) { u64 bid; const u32 bp = parent_of(l->boss, &bid); m.id = (u32)bid; if (bp) send(bp, WM_MEASUREITEM, bid, &m); } else { m.id = (u32)id; if (p) send(p, WM_MEASUREITEM, id, &m); } (void)h; return (int)m.h; }
static int lb_insert(u32 h, Win *w, List_ *l, int at, u64 lp, bool uni) {
    if (l->n == l->cap) { int cap = l->cap ? l->cap * 2 : 32; LbItem *p = realloc(l->it, (size_t)cap * sizeof(*p)); if (!p) return -2; l->it = p; l->cap = cap; }
    LbItem k = { .h = l->ih };
    if (lb_strings(w)) k.s = lp ? text_arg(lp, uni) : wdup(empty_text); else k.data = lp;
    if (at < 0 || at > l->n) at = l->n;
    memmove(l->it + at + 1, l->it + at, (size_t)(l->n - at) * sizeof(*l->it));
    l->it[at] = k; l->n++;
    if (l->cur >= at) l->cur++;
    // Windows chèn mục xong mới hỏi chiều cao: trong WM_MEASUREITEM chương trình đọc được chính mục đó
    if (w->style & 0x20) { const int tall = lb_measure_item(h, w, l, at, lb_strings(w) ? (u64)k.s : k.data); if (at < l->n) l->it[at].h = tall; }
    if (!w->frozen) { lb_bars(h, w, l); redraw(h); }
    return at;
}
static int lb_add(u32 h, Win *w, List_ *l, u64 lp, bool uni) {
    int at = l->n;
    if (w->style & 2) { // LBS_SORT
        u16 *s = lb_strings(w) && lp ? text_arg(lp, uni) : NULL; int lo = 0, hi = l->n;
        while (lo < hi) {
            const int k = (lo + hi) / 2; int d;
            if (s) d = lb_compare(l->it[k].s, s);
            else { u64 id; const u32 p = lb_target(w, l, &id); struct { u32 type, id; u64 hwnd; u32 i1, p1; u64 d1; u32 i2, p2; u64 d2; u32 lc, p3; } m = { 2, (u32)id, h, (u32)k, 0, l->it[k].data, ~0u, 0, lp, 0, 0 }; d = p ? (i32)send(p, WM_COMPAREITEM, id, &m) : 0; }
            if (d <= 0) lo = k + 1; else hi = k;
        }
        at = lo; free(s);
    }
    return lb_insert(h, w, l, at, lp, uni);
}
static void lb_remove(u32 h, Win *w, List_ *l, int i) {
    u64 id; const u32 p = lb_target(w, l, &id);
    if (w->style & 0x30 && p) { struct { u32 type, id, item, pad; u64 hwnd, data; } d = { 2, (u32)id, (u32)i, 0, h, l->it[i].data }; send(p, WM_DELETEITEM, id, &d); }
    free(l->it[i].s);
    memmove(l->it + i, l->it + i + 1, (size_t)(--l->n - i) * sizeof(*l->it));
    if (l->cur == i) l->cur = -1; else if (l->cur > i) l->cur--;
    l->anchor = MIN(l->anchor, MAX(l->n - 1, 0));
}
static int lb_find(const Win *w, const List_ *l, int from, u64 lp, bool uni, bool exact) {
    if (!lb_strings(w)) { for (int k = 1; k <= l->n; k++) { const int i = (MAX(from, -1) + k) % l->n; if (l->it[i].data == lp) return i; } return -1; }
    u16 *s = dup_text(lp, uni); const int n = s ? (int)wlen(s) : 0; int r = -1;
    for (int k = 1; s && k <= l->n && r < 0; k++) { const int i = (MAX(from, -1) + k) % l->n; int j = 0; while (j < n && wlow(l->it[i].s[j]) == wlow(s[j])) j++; if (j == n && (!exact || !l->it[i].s[n])) r = i; }
    free(s);
    return r;
}
static void lb_paint(u32 h, Win *w, List_ *l) {
    Paint ps; const u64 dc = begin_paint(h, &ps); const Rect box = client_box(w);
    if (!dc) return;
    gdi_select(dc, edit_font(w));
    gdi_fill(dc, box, owner_color(w, WM_CTLCOLORLISTBOX, dc));
    const u32 ink = w->style & WS_DISABLED ? C_GRAY : gdi_text_color_of(dc); u64 id; const u32 p = lb_target(w, l, &id);
    for (int i = l->top; i < l->n; i++) {
        Rect r = lb_rect(w, l, i);
        if (r.t >= box.b || r.l >= box.r) { if (w->style & 0x200 && r.l < box.r) continue; break; }
        if (rect_empty(rect_and(r, ps.r))) continue;
        const bool on = lb_many(w) ? l->it[i].sel : i == l->cur && !(w->style & 0x4000), here = focus == w && i == l->cur;
        if (w->style & 0x30) {
            DrawItem d = { l->boss ? 3 : 2, (u32)id, (u32)i, 1, (on ? 1u : 0) | (here ? 16u : 0) | (w->style & WS_DISABLED ? 4u : 0), 0, h, dc, r, l->it[i].data };
            u32 to = p; u64 tid = id;
            if (l->boss) to = parent_of(l->boss, &tid), d.id = (u32)tid;
            gdi_text_color(dc, on ? C_WHITE : ink); gdi_back_color(dc, on ? C_SEL : C_WHITE);
            if (to) send(to, WM_DRAWITEM, tid, &d);
            continue;
        }
        if (on) gdi_fill_color(dc, r, C_SEL);
        gdi_label(dc, l->it[i].s, (Rect){ r.l + 2 - l->xoff, r.t, r.r + 4000, r.b }, L_SINGLE | L_VCENTER | L_NOPREFIX | (w->style & 0x80 ? L_TABS : 0), on ? C_WHITE : ink);
        if (here && lb_many(w)) gdi_focus(dc, r);
    }
    close_dc(dc);
}
static void lb_pick(u32 h, Win *w, List_ *l, int i, bool shift, bool ctrl, bool tell_) { // chọn bằng chuột hay phím
    if (i < 0 || i >= l->n) return;
    if (w->style & 8) l->it[i].sel = !l->it[i].sel;
    else if (w->style & 0x800) {
        if (!ctrl || shift) for (int k = 0; k < l->n; k++) l->it[k].sel = false;
        if (shift) for (int k = MIN(l->anchor, i); k <= MAX(l->anchor, i) && k < l->n; k++) l->it[k].sel = true;
        else { l->it[i].sel = ctrl ? !l->it[i].sel : true; l->anchor = i; }
    } else if (l->cur == i) return;
    l->cur = i;
    lb_see(h, w, l, i);
    redraw(h);
    if (tell_) lb_notify(h, w, l, 1);
}
static u64 listbox_proc(u32 h, u32 msg, u64 wp, u64 lp, bool uni) {
    u64 r = 0; Win *w = win_get(h);
    if (!w) return 0;
    List_ *l = lb_of(w);
    if (!l) return 0;
    if (font_msg(h, w, msg, wp, lp, &r)) { if (msg == WM_SETFONT && !(w->style & 0x30)) l->ih = gdi_font_info(edit_font(w)).height, lb_bars(h, w, l); return r; }
    const int i = (i32)wp; const bool ok = i >= 0 && i < l->n;
#define NEED(c) if (!(c)) return ~0ull // LB_ERR
    switch (msg) {
    case WM_CREATE:
        l->ih = gdi_font_info(edit_font(w)).height;
        if (w->style & 0x10) l->ih = lb_measure_item(h, w, l, 0, 0);
        return 0;
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: lb_paint(h, w, l); return 0;
    case WM_SIZE: if (!(w->style & 0x100) && !l->boss && !(w->style & 0x220) && l->ih > 0 && height(w->cr) % l->ih && height(w->cr) > l->ih) { const int cut = height(w->cr) % l->ih; set_pos(h, 0, 0, 0, width(w->wr), height(w->wr) - cut, NOMOVE | NOZORDER | NOACTIVATE); return 0; } lb_to(h, w, l, l->top); redraw(h); return 0; // cao đúng số dòng nguyên
    case WM_SETREDRAW: def_proc(h, msg, wp, lp, uni); if (wp) lb_bars(h, w, l), redraw(h); return 0;
    case WM_SETFOCUS: redraw(h); lb_notify(h, w, l, 4); return 0;
    case WM_KILLFOCUS: redraw(h); lb_notify(h, w, l, 5); return 0;
    case WM_ENABLE: redraw(h); return 0;
    case WM_GETDLGCODE: return 0x81;
    case WM_LBUTTONDOWN: case WM_LBUTTONDBLCLK: {
        const Pt p = at_lp(lp); const int k = lb_hit(w, l, p.x, p.y);
        if (!l->boss && focus != w) set_focus(h);
        if (k < 0) return 0;
        l->drag = true; grab(w);
        const int was = l->cur;
        lb_pick(h, w, l, k, wp & 4, wp & 8, false);
        if (!lb_many(w) && was != l->cur) l->again = 1; else l->again = 0; // LBN_SELCHANGE gửi lúc nhả chuột
        if (lb_many(w) || (was != l->cur && !l->boss)) lb_notify(h, w, l, 1);
        if (msg == WM_LBUTTONDBLCLK) { l->drag = false; ungrab(w); lb_notify(h, w, l, 2); }
        return 0; }
    case WM_MOUSEMOVE: {
        const Pt p = at_lp(lp);
        if (!l->drag && !l->boss) return 0;
        if (l->boss && !rect_has(client_box(w), p.x, p.y) && !l->drag) return 0;
        int k = lb_hit(w, l, p.x, p.y);
        if (l->drag && k < 0) k = p.y < 0 ? l->top - 1 : p.y >= height(w->cr) ? l->top + lb_rows(w, l) : -1;
        if (k >= 0 && k < l->n && k != l->cur && !(w->style & 8)) lb_pick(h, w, l, k, w->style & 0x800, false, !l->boss);
        return 0; }
    case WM_LBUTTONUP: { const bool was = l->drag; l->drag = false; ungrab(w); const Pt p = at_lp(lp); if (l->boss && (was || rect_has(client_box(w), p.x, p.y))) lb_notify(h, w, l, rect_has(client_box(w), p.x, p.y) ? 100 : 101); return 0; } // báo hộp sổ xuống: đã chốt
    case WM_CAPTURECHANGED: l->drag = false; return 0;
    case WM_MOUSEWHEEL: lb_to(h, w, l, l->top - (i16)(wp >> 16) / 40); return 0;
    case WM_VSCROLL: { const int code = (int)wp & 0xffff, rows = lb_rows(w, l); int to = l->top; if (code == 0) to--; else if (code == 1) to++; else if (code == 2) to -= rows; else if (code == 3) to += rows; else if (code == 4 || code == 5) to = w->bar[1].track; else if (code == 6) to = 0; else if (code == 7) to = l->n; else return 0; lb_to(h, w, l, to); return 0; }
    case WM_HSCROLL: { const int code = (int)wp & 0xffff; if (w->style & 0x200) { const int per = MAX(height(w->cr) / MAX(l->ih, 1), 1); int c = l->top / per; if (code == 0 || code == 2) c--; else if (code == 1 || code == 3) c++; else if (code == 4 || code == 5) c = w->bar[0].track; else return 0; lb_to(h, w, l, MIN(MAX(c, 0), bar_top(&w->bar[0])) * per); return 0; }
        int x = l->xoff; if (code == 0) x -= 8; else if (code == 1) x += 8; else if (code == 2) x -= width(w->cr) / 2; else if (code == 3) x += width(w->cr) / 2; else if (code == 4 || code == 5) x = w->bar[0].track; else return 0; l->xoff = MIN(MAX(x, 0), MAX(l->extent - width(w->cr), 0)); lb_bars(h, w, l); redraw(h); return 0; }
    case WM_KEYDOWN: {
        const int per = w->style & 0x200 ? MAX(height(w->cr) / MAX(l->ih, 1), 1) : 1, rows = lb_rows(w, l); int to = l->cur;
        if (w->style & 0x400) { u64 id; const u32 p = lb_target(w, l, &id); const i32 k = p ? (i32)send(p, WM_VKEYTOITEM, (wp & 0xffff) | (u64)((u32)l->cur & 0xffff) << 16, h) : -1; if (k == -2) return 0; if (k >= 0) { lb_pick(h, w, l, k, false, false, true); return 0; } }
        switch (wp) { case 0x26: to--; break; case 0x28: to++; break; case 0x25: to -= per; break; case 0x27: to += per; break; case 0x21: to -= rows - 1; break; case 0x22: to += rows - 1; break; case 0x24: to = 0; break; case 0x23: to = l->n - 1; break; case ' ': if (w->style & 8) lb_pick(h, w, l, l->cur, false, false, true); return 0; default: return def_proc(h, msg, wp, lp, uni); }
        to = MIN(MAX(to, 0), l->n - 1);
        if (to < 0) return 0;
        if (w->style & 8) { l->cur = to; lb_see(h, w, l, to); redraw(h); } else lb_pick(h, w, l, to, key_down(w, 0x10), false, true);
        return 0; }
    case WM_CHAR: if (wp > ' ' && lb_strings(w)) { const u16 key[2] = { (u16)wp, 0 }; const int k = lb_find(w, l, l->cur, (u64)key, true, false); if (k >= 0 && !(w->style & 8)) lb_pick(h, w, l, k, false, false, true); } return 0;
    case 0x180: return (u64)(i64)lb_add(h, w, l, lp, uni);
    case 0x181: return (u64)(i64)lb_insert(h, w, l, i, lp, uni);
    case 0x182: NEED(ok); lb_remove(h, w, l, i); lb_to(h, w, l, l->top); redraw(h); return (u64)l->n;
    case 0x184: while (l->n) lb_remove(h, w, l, l->n - 1); l->top = l->xoff = l->anchor = 0; l->cur = -1; lb_bars(h, w, l); redraw(h); return 0;
    case 0x185: NEED(lb_many(w)); if ((i32)lp < 0) for (int k = 0; k < l->n; k++) l->it[k].sel = wp; else { NEED((i32)lp < l->n); l->it[(i32)lp].sel = wp; if (wp) l->anchor = l->cur = (i32)lp; } redraw(h); return 0;
    case 0x186: NEED(!lb_many(w)); if (i == -1) { l->cur = -1; redraw(h); return ~0ull; } NEED(ok); l->cur = i; lb_see(h, w, l, i); redraw(h); return wp;
    case 0x187: NEED(ok); return lb_many(w) ? l->it[i].sel : l->cur == i;
    case 0x188: return (u64)(i64)l->cur;
    case 0x189: NEED(ok); if (!lb_strings(w)) { *(u64 *)lp = l->it[i].data; return 8; } if (uni) { memcpy((void *)lp, l->it[i].s, (wlen(l->it[i].s) + 1) * 2); return wlen(l->it[i].s); } return w2a(l->it[i].s, -1, (char *)lp, w2a(l->it[i].s, -1, NULL, 0) + 1);
    case 0x18a: NEED(ok); return !lb_strings(w) ? 8 : uni ? wlen(l->it[i].s) : w2a(l->it[i].s, -1, NULL, 0);
    case 0x18b: return (u64)l->n;
    case 0x18c: { const int k = lb_find(w, l, i, lp, uni, false); NEED(k >= 0); l->cur = k; lb_see(h, w, l, k); redraw(h); return (u64)k; }
    case 0x18e: return (u64)l->top;
    case 0x18f: return (u64)(i64)lb_find(w, l, i, lp, uni, false);
    case 0x1a2: return (u64)(i64)lb_find(w, l, i, lp, uni, true);
    case 0x190: case 0x191: { NEED(lb_many(w)); int n = 0; for (int k = 0; k < l->n; k++) if (l->it[k].sel) { if (msg == 0x191) { if (n >= i) break; ((i32 *)lp)[n] = k; } n++; } return (u64)n; }
    case 0x193: return (u64)l->extent;
    case 0x194: l->extent = i; if (w->style & WS_HSCROLL) lb_bars(h, w, l); return 0;
    case 0x195: l->col = i; redraw(h); return 0;
    case 0x197: NEED(ok || !i); lb_to(h, w, l, i); return 0;
    case 0x198: NEED(ok); *(Rect *)lp = lb_rect(w, l, i); return 1;
    case 0x199: NEED(ok); return l->it[i].data;
    case 0x19a: NEED(ok || i == -1); if (i == -1) for (int k = 0; k < l->n; k++) l->it[k].data = lp; else l->it[i].data = lp; return 0;
    case 0x19b: case 0x183: { NEED(lb_many(w)); const int a = msg == 0x19b ? (int)(lp & 0xffff) : MIN(i, (i32)lp), b = msg == 0x19b ? (int)(lp >> 16 & 0xffff) : MAX(i, (i32)lp); for (int k = MAX(a, 0); k <= b && k < l->n; k++) l->it[k].sel = msg == 0x19b ? wp != 0 : i <= (i32)lp; redraw(h); return 0; }
    case 0x19c: l->anchor = i; return 0;
    case 0x19d: return (u64)l->anchor;
    case 0x19e: NEED(ok); if (lb_many(w)) l->cur = i; lb_see(h, w, l, i); redraw(h); return 0;
    case 0x19f: return (u64)MAX(l->cur, 0);
    case 0x1a0: if (w->style & 0x20) { NEED(ok); l->it[i].h = (int)(lp & 0xffff); } else l->ih = MAX((int)(lp & 0xffff), 1); lb_bars(h, w, l); redraw(h); return 0;
    case 0x1a1: return (u64)lb_h(w, l, i);
    case 0x1a7: while (l->n > i) lb_remove(h, w, l, l->n - 1); while (l->n < i && lb_insert(h, w, l, -1, 0, true) >= 0) {} return 0;
    case 0x1a8: return (u64)i;
    case 0x1a9: { const Pt p = at_lp(lp); const int k = lb_hit(w, l, p.x, p.y); return k >= 0 ? (u64)k : (u64)MAX(l->n - 1, 0) | 0x10000; }
    case WM_USER_LIST: l->boss = (u32)wp; return 0; // combo nhận danh sách này làm của mình
    default: return def_proc(h, msg, wp, lp, uni);
    }
#undef NEED
}

// ==== hộp sổ xuống ====
typedef struct { u32 list, edit; int drop_h, drop_w, ih; bool open, ext_ui, inner; int before; u16 *cue; } Combo;
static void combo_free(Win *w) { Combo *k = w->ctl; if (!k) return; free(k->cue); }
static int combo_kind(const Win *w) { return w->style & 3; } // 1 simple, 2 dropdown, 3 dropdownlist
static Rect combo_field(const Win *w) { const Rect b = client_box(w); const Combo *k = w->ctl; return (Rect){ 3, 3, combo_kind(w) == 1 ? b.r - 3 : b.r - BAR_W - 2, 3 + k->ih }; }
static void combo_place(u32 h, Win *w, Combo *k) { // chiều cao chương trình xin là cả phần sổ ra; khung thật chỉ cao một dòng
    const Rect f = combo_field(w); const int want = k->ih + 6;
    if (combo_kind(w) == 1) { set_pos(k->list, 0, 0, want + 1, width(w->cr), MAX(height(w->cr) - want - 1, 0), NOZORDER | NOACTIVATE); }
    else if (height(w->wr) != want) { k->inner = true; set_pos(h, 0, 0, 0, width(w->wr), want, NOMOVE | NOZORDER | NOACTIVATE); k->inner = false; }
    if (k->edit) set_pos(k->edit, 0, f.l, f.t, width(f), height(f), NOZORDER | NOACTIVATE);
}
static void combo_text_from_list(Win *w, Combo *k) { // ô nhập theo mục đang chọn
    const i64 at = (i64)send(k->list, 0x188, 0, 0); u16 *t = NULL;
    if (at >= 0) { const u64 n = send(k->list, 0x18a, at, 0); if ((t = calloc(n + 2, 2))) send(k->list, 0x189, at, t); }
    if (k->edit) { k->inner = true; send(k->edit, WM_SETTEXT, 0, t ? t : empty_text); k->inner = false; send(k->edit, EM_SETSEL, 0, -1); }
    else { gui_lock(); free(w->title); w->title = wdup(t); gui_unlock(); redraw(w->h); }
    free(t);
}
static void combo_close(u32 h, Win *w, Combo *k, bool accept) {
    if (!k->open) return;
    k->open = false;
    notify(h, accept ? 9 : 10); // CBN_SELENDOK, CBN_SELENDCANCEL
    if (!accept) send(k->list, 0x186, (i64)k->before, 0);
    gui_lock(); if (capture && (capture->h == k->list || capture == w)) capture = NULL; gui_unlock();
    show_window(k->list, 0);
    redraw(h);
    if (accept && (i64)send(k->list, 0x188, 0, 0) != k->before) { combo_text_from_list(w, k); notify(h, 1); }
    notify(h, 8); // CBN_CLOSEUP
}
static void combo_open(u32 h, Win *w, Combo *k) {
    if (k->open || combo_kind(w) == 1) return;
    Rect wr, cr;
    notify(h, 7); // CBN_DROPDOWN
    if (!win_rects(h, &wr, &cr)) return;
    const int n = (int)send(k->list, 0x18b, 0, 0), ih = (int)send(k->list, 0x1a1, 0, 0); int H = MAX(k->drop_h, ih + 2);
    H = MIN(H, MAX(n, 1) * ih + 2); if (!(w->style & 0x400)) H = (H - 2) / ih * ih + 2;
    if (k->drop_h < 3 * ih) H = MIN(n, 8) * ih + 2;
    H = MAX(H, ih + 2);
    const int W = MAX(width(wr), k->drop_w); const bool up = wr.b + H > screen_h && wr.t - H >= 0;
    k->open = true; k->before = (int)(i64)send(k->list, 0x188, 0, 0);
    set_pos(k->list, (u64)-1, MIN(wr.l, MAX(screen_w - W, 0)), up ? wr.t - H : wr.b, W, H, NOACTIVATE);
    show_window(k->list, 8);
    Win *l = win_get(k->list);
    if (l) { lb_bars(k->list, l, lb_of(l)); if (k->before >= 0) lb_see(k->list, l, lb_of(l), k->before); }
    redraw(h);
}
static void combo_paint(u32 h, Win *w, Combo *k) {
    Paint ps; const u64 dc = begin_paint(h, &ps); const Rect r = client_box(w); const bool off = w->style & WS_DISABLED, list = combo_kind(w) == 3, lit = focus && (focus == w || focus->parent == w);
    if (!dc) return;
    gdi_select(dc, edit_font(w));
    const Rect f = combo_field(w), box = { 0, 0, r.r, k->ih + 6 }; const u64 bg = owner_color(w, list ? WM_CTLCOLORLISTBOX : WM_CTLCOLOREDIT, dc); const u32 ink = off ? C_GRAY : gdi_text_color_of(dc);
    if (list) gdi_fill_color(dc, box, off ? 0xcccccc : k->open ? C_HOT : 0xe1e1e1); else gdi_fill(dc, box, off ? gdi_sys_brush(15) : bg);
    outline(dc, box, off ? 0xbfbfbf : k->open || lit ? C_ACCENT : 0x8a8a8a);
    if (combo_kind(w) != 1) { const int x = r.r - 13, y = box.b / 2 - 2; for (int i = 0; i < 4; i++) { gdi_fill_color(dc, (Rect){ x + i, y + i, x + i + 2, y + i + 1 }, off ? 0xa0a0a0 : 0x404040); gdi_fill_color(dc, (Rect){ x + 7 - i, y + i, x + 9 - i, y + i + 1 }, off ? 0xa0a0a0 : 0x404040); } }
    if (list) {
        const i64 at = (i64)send(k->list, 0x188, 0, 0);
        if (w->style & 0x30) { u64 id; const u32 p = parent_of(h, &id); DrawItem d = { 3, (u32)id, (u32)at, 1, 0x1000 | (lit ? 16u : 0) | (off ? 4u : 0), 0, h, dc, f, at >= 0 ? send(k->list, 0x199, at, 0) : 0 }; if (p) send(p, WM_DRAWITEM, id, &d); }
        else if (w->title) gdi_label(dc, w->title, (Rect){ f.l + 1, f.t, f.r, f.b }, L_SINGLE | L_VCENTER | L_NOPREFIX | L_DOTS, ink);
        else if (k->cue) gdi_label(dc, k->cue, (Rect){ f.l + 1, f.t, f.r, f.b }, L_SINGLE | L_VCENTER | L_NOPREFIX, C_GRAY);
        if (lit && !k->open) gdi_focus(dc, (Rect){ f.l - 1, f.t - 1, f.r, f.b + 1 });
    }
    close_dc(dc);
}
static u64 combo_proc(u32 h, u32 msg, u64 wp, u64 lp, bool uni) {
    u64 r = 0; Win *w = win_get(h);
    if (!w) return 0;
    Combo *k = w->ctl;
    if (msg == WM_NCCREATE) w->style &= ~(u32)(WS_VSCROLL | WS_HSCROLL); // thanh cuộn là của danh sách, không phải của khung này
    if (msg == WM_CREATE) {
        const Create *cs = (const Create *)lp; const u32 st = w->style;
        if (!k && !(k = w->ctl = calloc(1, sizeof(*k)))) return ~0ull;
        w->ctl_free = combo_free;
        k->ih = gdi_font_info(edit_font(w)).height + 2; k->drop_h = MAX(cs->cy - k->ih - 6, 0); k->before = -1;
        const u32 ls = (st & 0x10 ? 0x10u : 0) | (st & 0x20 ? 0x20u : 0) | (st & 0x100 ? 2u : 0) | (st & 0x200 ? 0x40u : 0) | (st & 0x800 ? 0x1000u : 0) | 0x100 | 1; const bool simple = combo_kind(w) == 1;
        k->list = child_new("ComboLBox", simple ? EX_CLIENTEDGE : EX_TOOL | EX_NOACTIVATE | EX_TOPMOST, (simple ? WS_CHILD | WS_VISIBLE : WS_POPUP) | WS_BORDER | ls, (Rect){ 0, 0, 10, 10 }, h, simple ? 1000 : 0);
        send(k->list, WM_USER_LIST, h, 0);
        if (combo_kind(w) != 3) k->edit = child_new("Edit", 0, WS_CHILD | WS_VISIBLE | 0x100 | (st & 0x40 || combo_kind(w) != 1 ? 0x80u : 0), combo_field(w), h, 1001);
        if (st & 0x10) k->ih = (int)send(k->list, 0x1a1, 0, 0) + 2;
        combo_place(h, w, k);
        return 0;
    }
    if (!k) return def_proc(h, msg, wp, lp, uni);
    if (msg == WM_SETFONT) { w->font = wp; k->ih = w->style & 0x30 ? k->ih : gdi_font_info(edit_font(w)).height + 2; send(k->list, msg, wp, lp); if (k->edit) send(k->edit, msg, wp, lp); combo_place(h, w, k); redraw(h); return 0; }
    if (msg == WM_GETFONT) return w->font;
    switch (msg) {
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: combo_paint(h, w, k); return 0;
    case WM_SIZE: if (!k->inner) { if (combo_kind(w) != 1 && height(w->wr) > k->ih + 6) k->drop_h = height(w->wr) - k->ih - 6; combo_place(h, w, k); } redraw(h); return 0;
    case WM_ENABLE: if (k->edit) { gui_lock(); Win *e = win_get(k->edit); if (e) e->style = wp ? e->style & ~(u32)WS_DISABLED : e->style | WS_DISABLED; gui_unlock(); redraw(k->edit); } redraw(h); return 0;
    case WM_DESTROY: if (combo_kind(w) != 1) destroy_window(k->list); return 0;
    case WM_SETFOCUS: if (k->edit) { set_focus(k->edit); return 0; } redraw(h); notify(h, 3); return 0;
    case WM_KILLFOCUS: combo_close(h, w, k, false); redraw(h); notify(h, 4); return 0;
    case WM_GETDLGCODE: return 0x81 | (wp == 0x0d && k->open ? 4 : 0) | (wp == 0x1b && k->open ? 4 : 0);
    case WM_LBUTTONDOWN: case WM_LBUTTONDBLCLK:
        if (focus != w && !(k->edit && focus && focus->h == k->edit)) set_focus(k->edit ? k->edit : h);
        if (k->open) combo_close(h, w, k, false); else if (at_lp(lp).y < k->ih + 6) { combo_open(h, w, k); if (k->open) grab(w); }
        return 0;
    case WM_MOUSEMOVE: case WM_LBUTTONUP: if (k->open && capture == w) { // giữ chuột kéo xuống danh sách
            Rect wr, cr; win_rects(k->list, &wr, &cr); const Pt o = client_org(w), p = at_lp(lp); const Pt q = { p.x + o.x - cr.l, p.y + o.y - cr.t };
            if (msg == WM_LBUTTONUP) { ungrab(w); if (rect_has(cr, p.x + o.x, p.y + o.y)) combo_close(h, w, k, true); else { Win *l = win_get(k->list); if (l) grab_popup(l); } }
            else if (rect_has(cr, p.x + o.x, p.y + o.y)) send(k->list, WM_MOUSEMOVE, wp, pack(q.x, q.y));
        } return 0;
    case WM_MOUSEWHEEL: if (k->open) return send(k->list, msg, wp, lp); wp = (i16)(wp >> 16) > 0 ? 0x26 : 0x28; // fall through
    case WM_KEYDOWN: case WM_SYSKEYDOWN: {
        const int n = (int)send(k->list, 0x18b, 0, 0); int at = (int)(i64)send(k->list, 0x188, 0, 0);
        if (wp == 0x73 || ((wp == 0x26 || wp == 0x28) && msg == WM_SYSKEYDOWN)) { if (k->open) combo_close(h, w, k, true); else combo_open(h, w, k); return 0; } // F4, Alt+mũi tên
        if (msg == WM_SYSKEYDOWN) return def_proc(h, msg, wp, lp, uni);
        if (k->open && (wp == 0x0d || wp == 0x1b)) { combo_close(h, w, k, wp == 0x0d); return 0; }
        const int page = 8, to = wp == 0x26 || wp == 0x25 ? MAX(at - 1, 0) : wp == 0x28 || wp == 0x27 ? at + 1 : wp == 0x21 ? MAX(at - page, 0) : wp == 0x22 ? at + page : wp == 0x24 ? 0 : wp == 0x23 ? n - 1 : -2;
        if (to == -2 || !n) return def_proc(h, msg, wp, lp, uni);
        at = MIN(to, n - 1);
        if ((i64)send(k->list, 0x188, 0, 0) == at) return 0;
        send(k->list, 0x186, at, 0);
        if (!k->open) combo_text_from_list(w, k), notify(h, 9);
        notify(h, 1);
        return 0; }
    case WM_CHAR: if (!k->edit && wp > ' ') { const i64 was = (i64)send(k->list, 0x188, 0, 0); send(k->list, WM_CHAR, wp, lp); if (!k->open && (i64)send(k->list, 0x188, 0, 0) != was) combo_text_from_list(w, k), notify(h, 1); } return 0;
    case WM_USER_LIST: // tin từ danh sách
        if (wp == 100 || wp == 101) { if (combo_kind(w) == 1) { combo_text_from_list(w, k); notify(h, 1); } else combo_close(h, w, k, wp == 100); }
        else if (wp == 1 && combo_kind(w) == 1) { combo_text_from_list(w, k); notify(h, 9); notify(h, 1); }
        else if (wp == 1 && k->open) notify(h, 1);
        else if (wp == 2) notify(h, 2);
        return 0;
    case WM_COMMAND: // tin từ ô nhập
        if ((u32)lp == k->edit && !k->inner) { const u32 code = (u32)wp >> 16; if (code == 0x100) { send(k->edit, EM_SETSEL, 0, -1); redraw(h); notify(h, 3); } else if (code == 0x200) { combo_close(h, w, k, false); redraw(h); notify(h, 4); } else if (code == 0x300) notify(h, 5); else if (code == 0x400) notify(h, 6); }
        return 0;
    case WM_CTLCOLOREDIT: case WM_CTLCOLORSTATIC: case WM_CTLCOLORLISTBOX: { const u32 p = parent_of(h, NULL); return p ? send(p, msg, wp, lp) : 0; }
    case WM_SETTEXT: if (k->edit) { k->inner = true; r = gui_send(k->edit, msg, wp, lp, uni); k->inner = false; return r; } { u16 *t = dup_text(lp, uni); const int at = t ? (int)(i64)send(k->list, 0x1a2, -1, t) : -1; free(t); if (at >= 0) { send(k->list, 0x186, at, 0); combo_text_from_list(w, k); } return at >= 0; }
    case WM_GETTEXT: case WM_GETTEXTLENGTH: return k->edit ? gui_send(k->edit, msg, wp, lp, uni) : def_proc(h, msg, wp, lp, uni);
    case WM_CUT: case WM_COPY: case WM_PASTE: case WM_CLEAR: return k->edit ? send(k->edit, msg, wp, lp) : 0;
    case 0x140: return k->edit ? send(k->edit, EM_GETSEL, wp, lp) : ~0ull;
    case 0x141: return k->edit ? send(k->edit, EM_SETLIMITTEXT, wp, 0) : 1;
    case 0x142: return k->edit ? send(k->edit, EM_SETSEL, (i16)lp, (i16)(lp >> 16)) : ~0ull;
    case 0x143: return gui_send(k->list, 0x180, 0, lp, uni);
    case 0x144: { const i64 was = (i64)send(k->list, 0x188, 0, 0); r = send(k->list, 0x182, wp, 0); if (was == (i32)wp) combo_text_from_list(w, k); return r; }
    case 0x146: return send(k->list, 0x18b, 0, 0);
    case 0x147: return send(k->list, 0x188, 0, 0);
    case 0x148: return gui_send(k->list, 0x189, wp, lp, uni);
    case 0x149: return gui_send(k->list, 0x18a, wp, 0, uni);
    case 0x14a: return gui_send(k->list, 0x181, wp, lp, uni);
    case 0x14b: send(k->list, 0x184, 0, 0); combo_text_from_list(w, k); return 0;
    case 0x14c: return gui_send(k->list, 0x18f, wp, lp, uni);
    case 0x158: return gui_send(k->list, 0x1a2, wp, lp, uni);
    case 0x14d: r = gui_send(k->list, 0x18c, wp, lp, uni); if ((i64)r >= 0) combo_text_from_list(w, k); return r;
    case 0x14e: r = send(k->list, 0x186, (i32)wp, 0); combo_text_from_list(w, k); return r;
    case 0x14f: if (wp) combo_open(h, w, k); else combo_close(h, w, k, true); return 1;
    case 0x150: return send(k->list, 0x199, wp, 0);
    case 0x151: return send(k->list, 0x19a, wp, lp);
    case 0x152: { Rect wr, cr; if (!win_rects(k->list, &wr, &cr)) return 0; if (!k->open) { Rect a; win_rects(h, &a, &cr); wr = (Rect){ a.l, a.b, a.l + MAX(width(a), k->drop_w), a.b + k->drop_h }; } *(Rect *)lp = wr; return 1; }
    case 0x153: if ((i32)wp == -1) k->ih = (int)lp + 2; else send(k->list, 0x1a0, wp, lp); combo_place(h, w, k); redraw(h); return 0;
    case 0x154: return (i32)wp == -1 ? (u64)k->ih - 2 : send(k->list, 0x1a1, wp, 0);
    case 0x155: k->ext_ui = wp; return 0;
    case 0x156: return k->ext_ui;
    case 0x157: return k->open;
    case 0x15b: return send(k->list, 0x18e, 0, 0);
    case 0x15c: return send(k->list, 0x197, wp, 0);
    case 0x15d: return send(k->list, 0x193, 0, 0);
    case 0x15e: return send(k->list, 0x194, wp, 0);
    case 0x15f: return (u64)MAX(k->drop_w, width(w->wr));
    case 0x160: k->drop_w = (int)wp; return (u64)MAX(k->drop_w, width(w->wr));
    case 0x161: return wp;
    case 0x164: { u32 *o = (u32 *)lp; const Rect f = combo_field(w), b = { f.r, 1, width(w->cr) - 1, k->ih + 5 }; const u64 v[3] = { h, k->edit, k->list }; if (!o) return 0; memcpy(o + 1, &f, 16); memcpy(o + 5, &b, 16); o[9] = k->open ? 8 : 0; memcpy(o + 10, v, 24); return 1; } // CB_GETCOMBOBOXINFO
    case 0x1703: free(k->cue); k->cue = dup_text(lp, uni); if (k->edit) send(k->edit, 0x1501, 0, k->cue); redraw(h); return 1;
    default: return def_proc(h, msg, wp, lp, uni);
    }
}

// ==== thanh cuộn rời ====
static u64 scrollbar_proc(u32 h, u32 msg, u64 wp, u64 lp, bool uni) {
    Win *w = win_get(h);
    if (!w) return 0;
    const bool vert = w->style & 1; const u32 p = w->parent ? w->parent->h : 0;
    switch (msg) {
    case WM_ERASEBKGND: return 1;
    case WM_PAINT: { Paint ps; const u64 dc = begin_paint(h, &ps); if (dc) { if (w->style & 0x18) gdi_fill(dc, client_box(w), gdi_sys_brush(15)); else bar_paint(dc, &w->bar[0], client_box(w), vert, 0); close_dc(dc); } return 0; }
    case WM_LBUTTONDOWN: case WM_LBUTTONDBLCLK: {
        const Pt o = client_org(w), q = at_lp(lp);
        if (w->style & WS_TABSTOP) set_focus(h);
        bar_loop(h, vert, client_box(w), false, p, h, (Pt){ q.x + o.x, q.y + o.y });
        return 0; }
    case WM_KEYDOWN: { static const i8 code[8] = { 2, 3, 7, 6, 0, 0, 1, 1 }; if (wp >= 0x21 && wp <= 0x28 && p) { bar_send(p, vert ? WM_VSCROLL : WM_HSCROLL, code[wp - 0x21], 0, h); bar_send(p, vert ? WM_VSCROLL : WM_HSCROLL, 8, 0, h); return 0; } return def_proc(h, msg, wp, lp, uni); }
    case WM_ENABLE: w->bar[0].dim[0] = w->bar[0].dim[1] = !wp; redraw(h); return 0;
    case WM_GETDLGCODE: return 1;
    case 0xe0: { const ScrollInfo i = { 28, 4, 0, 0, 0, (i32)wp, 0 }; const int old = w->bar[0].pos; bar_set(h, 2, &i, lp); return (u64)old; } // SBM_SETPOS
    case 0xe1: return (u64)w->bar[0].pos;
    case 0xe2: case 0xe6: { const ScrollInfo i = { 28, 1, (i32)wp, (i32)lp, 0, 0, 0 }; bar_set(h, 2, &i, msg == 0xe6); return 0; }
    case 0xe3: *(i32 *)wp = w->bar[0].min; *(i32 *)lp = w->bar[0].max; return 0;
    case 0xe9: return (u64)bar_set(h, 2, (const ScrollInfo *)lp, wp);
    default: return def_proc(h, msg, wp, lp, uni);
    }
}

API(user32_GetComboBoxInfo) { // COMBOBOXINFO
    u8 *o = P(u8, 1); bool ok = false;
    gui_lock();
    const Win *w = win_get(arg(c, 0)); const Combo *k = w && w->ctl_free == combo_free ? w->ctl : NULL; // cả lớp con của chương trình (superclass)
    if (k && o) { const Rect f = combo_field(w), all = client_box(w), b = { f.r, f.t, all.r - 1, f.b }; const u32 st = w->style & 3 ? 0 : 0x8000; const u64 h[3] = { w->h, k->edit, k->list }; memcpy(o + 4, &f, 16); memcpy(o + 20, &b, 16); memcpy(o + 36, &st, 4); memcpy(o + 40, h, 24); ok = true; }
    gui_unlock();
    return ok;
}

// ==== DrawEdge, DrawFrameControl ====
static Rect edge_draw(u64 dc, Rect r, u32 edge, u32 fl) { // EDGE_*: bốn bit là hai vòng ngoài, trong nổi hoặc chìm. BF_*: 1 trái, 2 trên, 4 phải, 8 dưới, 0x800 tô giữa, 0x2000 trả vùng trong, 0x4000 phẳng, 0x8000 một màu
    static const u32 light[2] = { 0xe3e3e3, 0xffffff }, dark[2] = { 0x696969, 0xa0a0a0 };
    for (int k = 0; k < 2; k++) {
        const u32 up = edge >> (k * 2) & 1, down = edge >> (k * 2 + 1) & 1; if (!up && !down) continue;
        const u32 a = fl & 0xc000 ? 0xa0a0a0 : up ? light[k] : dark[!k], b = fl & 0xc000 ? 0xa0a0a0 : up ? dark[k] : light[!k];
        if (fl & 1) gdi_fill_color(dc, (Rect){ r.l, r.t, r.l + 1, r.b }, a);
        if (fl & 2) gdi_fill_color(dc, (Rect){ r.l, r.t, r.r, r.t + 1 }, a);
        if (fl & 4) gdi_fill_color(dc, (Rect){ r.r - 1, r.t, r.r, r.b }, b);
        if (fl & 8) gdi_fill_color(dc, (Rect){ r.l, r.b - 1, r.r, r.b }, b);
        r = (Rect){ r.l + (int)(fl & 1), r.t + (int)(fl >> 1 & 1), r.r - (int)(fl >> 2 & 1), r.b - (int)(fl >> 3 & 1) };
    }
    if (fl & 0x800) gdi_fill_color(dc, r, C_FACE);
    return r;
}
API(user32_DrawEdge) { Rect *r = P(Rect, 1); if (!r) return 0; const Rect in = edge_draw(arg(c, 0), *r, U32(2), U32(3)); if (U32(3) & 0x2000) *r = in; return 1; }
API(user32_DrawFrameControl) { // (dc, *khung, loại, trạng thái)
    const u64 dc = arg(c, 0); const Rect *q = P(Rect, 1); const u32 kind = U32(2), st = U32(3); const bool off = st & 0x100, in = st & 0x200, on = st & 0x400; const u32 ink = off ? 0xa0a0a0 : 0;
    if (!q) return 0;
    const Rect r = *q; const int cx = (r.l + r.r) / 2, cy = (r.t + r.b) / 2, n = MIN(width(r), height(r));
    if (kind == 4 && !(st & 0x10)) { // DFC_BUTTON: ô tích, nút tròn
        const Rect b = { cx - n / 2, cy - n / 2, cx - n / 2 + n, cy - n / 2 + n };
        if (st & 4) { gdi_disc(dc, b, ink ? ink : 0x505050); gdi_disc(dc, (Rect){ b.l + 1, b.t + 1, b.r - 1, b.b - 1 }, C_WHITE); if (on) gdi_disc(dc, (Rect){ b.l + n / 4, b.t + n / 4, b.r - n / 4, b.b - n / 4 }, off ? ink : C_ACCENT); }
        else { gdi_fill_color(dc, b, on && !off ? C_ACCENT : C_WHITE); outline(dc, b, on && !off ? C_ACCENT : off ? 0xc0c0c0 : 0x505050); if (on) draw_check(dc, cx - 4, cy - 1, off ? ink : C_WHITE); }
        return 1;
    }
    if (kind == 2) { // DFC_MENU: mũi tên, dấu tích, chấm tròn, màu đen trên nền trắng để chương trình dùng làm mặt nạ
        gdi_fill_color(dc, r, C_WHITE);
        if (st & 2) gdi_disc(dc, (Rect){ cx - 3, cy - 3, cx + 3, cy + 3 }, 0); else if (st & 1) draw_check(dc, cx - 4, cy - 1, 0); else for (int j = 0; j < 4; j++) gdi_fill_color(dc, (Rect){ cx - 2 + j, cy - 3 + j, cx - 1 + j, cy + 4 - j }, 0);
        return 1;
    }
    gdi_fill_color(dc, r, in || on ? C_HOT : 0xe1e1e1); outline(dc, r, in ? 0x995400 : 0xadadad);
    const u32 what = st & 15;
    if (kind == 3) { if (what < 4 || what == 5) for (int j = 0; j < 4; j++) { const int d = what == 0 || what == 2 ? j : 3 - j; gdi_fill_color(dc, what == 2 || what == 3 ? (Rect){ cx - 2 + j, cy - d, cx - 1 + j, cy + d + 1 } : (Rect){ cx - d, cy - 2 + j, cx + d + 1, cy - 1 + j }, ink); } } // DFC_SCROLL: lên, xuống, trái, phải
    else if (kind == 1) { // DFC_CAPTION: đóng, thu nhỏ, phóng to, trả cỡ, trợ giúp
        if (what == 0) for (int j = -4; j < 5; j++) gdi_fill_color(dc, (Rect){ cx + j, cy + j, cx + j + 1, cy + j + 1 }, ink), gdi_fill_color(dc, (Rect){ cx + j, cy - j, cx + j + 1, cy - j + 1 }, ink);
        else if (what == 1) gdi_fill_color(dc, (Rect){ cx - 4, cy, cx + 5, cy + 1 }, ink);
        else if (what == 2) outline(dc, (Rect){ cx - 4, cy - 4, cx + 5, cy + 5 }, ink);
        else if (what == 3) outline(dc, (Rect){ cx - 2, cy - 4, cx + 5, cy + 3 }, ink), outline(dc, (Rect){ cx - 4, cy - 2, cx + 3, cy + 5 }, ink);
        else gdi_label(dc, u"?", r, L_SINGLE | L_CENTER | L_VCENTER, ink);
    }
    return 1;
}
API(user32_GetWindowRgn) { gui_lock(); const Win *w = win_get(arg(c, 0)); const int n = w && w->shaped ? w->shape.n : 0; if (n) gdi_rgn_put(arg(c, 1), &w->shape); gui_unlock(); return n > 1 ? 3 : (u64)n * 2; }
API(user32_GetWindowRgnBox) { gui_lock(); const Win *w = win_get(arg(c, 0)); const int n = w && w->shaped ? w->shape.n : 0; if (n && P(Rect, 1)) *P(Rect, 1) = rgn_box(&w->shape); gui_unlock(); return n > 1 ? 3 : (u64)n * 2; }

#include "nt_cc.c"
#endif
