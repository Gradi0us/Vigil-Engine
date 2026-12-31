// MDI: lớp MDIClient, DefFrameProc, DefMDIChildProc. nt_user.c nạp tệp này sau nt_dlg.c.
enum { WM_CHILDACTIVATE = 0x22, WM_MDICREATE = 0x220, WM_MDIDESTROY, WM_MDIACTIVATE, WM_MDIRESTORE, WM_MDINEXT, WM_MDIMAXIMIZE, WM_MDITILE, WM_MDICASCADE, WM_MDIICONARRANGE, WM_MDIGETACTIVE,
       WM_MDISETMENU = 0x230, WM_MDIREFRESHMENU = 0x234, WM_ENTERSIZE = 0x231, EX_MDICHILD = 0x40, MDIS_ALLCHILDSTYLES = 1, MDI_LISTED = 9 };
typedef struct { u64 cls, title, owner; i32 x, y, cx, cy; u32 style; u64 param; } MdiCreate; // MDICREATESTRUCT
typedef struct Mdi { bool ready; u32 active, first; u64 menu; int count, listed; u16 *title; } Mdi; // menu: menu Window; listed: số mục đã thêm vào cuối nó; title: tên khung khi chưa ghép tên con
static void mdi_free(Win *w) { free(((Mdi *)w->ctl)->title); }
static Mdi *mdi_of(u32 h) { Win *w = win_get(h); return w && w->ctl_free == mdi_free ? w->ctl : NULL; } // giữ khoá; nhận theo dữ liệu riêng vì lớp có thể là lớp con của chương trình (superclass)
static bool mdi_child(const Win *w) { return w && w->ex & EX_MDICHILD && w->parent && !w->dying; }
static u32 mdi_frame(u32 h) { gui_lock(); const Win *w = win_get(h); const u32 f = w && w->parent ? w->parent->h : 0; gui_unlock(); return f; }
static int mdi_list(u32 h, u32 *l, int n) { // các con theo thứ tự tạo ra (id tăng dần)
    int k = 0;
    gui_lock();
    const Win *w = win_get(h);
    for (const Win *c = w ? w->child : NULL; c && k < n; c = c->next) if (mdi_child(c)) {
        int i = k++;
        for (; i && win_get(l[i - 1])->id > c->id; i--) l[i] = l[i - 1];
        l[i] = c->h;
    }
    gui_unlock();
    return k;
}
#define USER(name, n, ...) gcall(api_address("user32", name), n, __VA_ARGS__)
static void mdi_menu(u32 h) { // danh sách cửa sổ ở cuối menu Window
    u32 l[256]; const int n = mdi_list(h, l, 256);
    gui_lock();
    Mdi *m = mdi_of(h);
    if (!m || !m->menu) { gui_unlock(); return; }
    const u64 menu = m->menu; const u32 first = m->first, on = m->active; const int old = m->listed;
    m->listed = n ? MIN(n, MDI_LISTED) + 1 : 0;
    gui_unlock();
    for (int i = 0; i < old; i++) { const int at = (int)USER("GetMenuItemCount", 1, menu); if (at > 0) USER("DeleteMenu", 3, menu, (u64)(at - 1), (u64)0x400); }
    if (n) USER("AppendMenuW", 4, menu, (u64)0x800, (u64)0, (u64)0);
    for (int i = 0; i < n && i < MDI_LISTED; i++) {
        u16 t[260] = { '&', (u16)('1' + i), ' ' };
        send(l[i], WM_GETTEXT, 250, t + 3);
        USER("AppendMenuW", 4, menu, (u64)(l[i] == on ? 8 : 0), (u64)(first + (u32)i), (u64)t);
    }
}
static void mdi_title(u32 h) { // con phóng to thì tên khung có thêm " - [tên con]"
    u16 name[256] = { 0 }, t[600]; u32 frame, child = 0; size_t n = 0;
    gui_lock();
    Mdi *m = mdi_of(h); Win *w = win_get(h); Win *c = m ? win_get(m->active) : NULL;
    frame = w && w->parent ? w->parent->h : 0;
    if (!m || !m->title || !frame) { gui_unlock(); return; }
    for (const u16 *s = m->title; *s && n < 250; s++) t[n++] = *s;
    if (c && c->style & WS_MAXIMIZE) child = c->h;
    gui_unlock();
    if (child) {
        send(child, WM_GETTEXT, 250, name);
        if (*name) { for (const char *s = " - ["; *s; s++) t[n++] = (u16)*s; for (const u16 *s = name; *s; s++) t[n++] = *s; t[n++] = ']'; }
    }
    t[n] = 0;
    def_proc(frame, WM_SETTEXT, 0, (u64)t, true);
}
static void mdi_switch(u32 h, u32 to) { // đổi con đang hoạt động; to = 0: không còn con nào
    gui_lock();
    Mdi *m = mdi_of(h); const u32 from = m ? m->active : 0;
    Win *o = win_get(from), *n = win_get(to), *w = win_get(h);
    if (!m || from == to || (to && !mdi_child(n))) { gui_unlock(); return; }
    const bool big = o && o->style & WS_MAXIMIZE, live = o && !o->dying, lit = w && active && root_of(w) == active, keys = lit && (focus == NULL || focus == w || focus == root_of(w) || (o && holds_focus(o)));
    m->active = to;
    gui_unlock();
    if (live) { send(from, WM_NCACTIVATE, 0, to); send(from, WM_MDIACTIVATE, from, to); }
    if (to) {
        set_pos(to, 0, 0, 0, 0, 0, NOMOVE | NOSIZE | NOACTIVATE);
        if (big) { show_window(to, 3); if (live) show_window(from, 4); } // thu về mà không kích hoạt, kẻo hai con giành nhau mãi; chế độ phóng to đi theo con đang hoạt động
        send(to, WM_NCACTIVATE, lit, from);
        if (keys) set_focus(to);
        send(to, WM_MDIACTIVATE, from, to);
    } else if (keys) set_focus(h);
    mdi_menu(h); mdi_title(h);
}
static u32 mdi_next(u32 h, u32 from, bool back) { // con hiện được kế tiếp theo thứ tự xếp lớp
    u32 r = 0; bool past = false;
    gui_lock();
    const Win *w = win_get(h);
    for (int lap = 0; w && lap < 2 && (!r || back); lap++) for (const Win *c = w->child; c && (!r || back); c = c->next) {
        if (c->h == from) { if (back && r) { gui_unlock(); return r; } past = true; continue; }
        if (mdi_child(c) && c->style & WS_VISIBLE && !(c->style & WS_DISABLED) && (past || lap || back)) r = c->h;
    }
    gui_unlock();
    return r;
}
// MDICREATESTRUCT của chương trình 32 bit chỉ có 36 byte; con phải nhận đúng con trỏ gốc trong CREATESTRUCT.lpCreateParams
static bool mdi_low(u64 lp) { return wow_on && lp && !(lp >> 32); }
static MdiCreate mdi_read(u64 lp) {
    if (!mdi_low(lp)) return *(const MdiCreate *)lp;
    const u32 *p = (const u32 *)lp;
    return (MdiCreate){ p[0], p[1], p[2], (i32)p[3], (i32)p[4], (i32)p[5], (i32)p[6], p[7], p[8] };
}
static u32 mdi_make(u32 h, u32 ex, const MdiCreate *k, u64 param, bool wide, u32 *error) {
    enum { DEFAULT = (int)0x80000000 };
    gui_lock();
    Mdi *m = mdi_of(h); Win *w = win_get(h);
    if (!m) { gui_unlock(); *error = 1406; return 0; }
    const Rect box = client_box(w); const u32 was = m->active, own = w->style; const Win *a = win_get(was); const bool big = a && a->style & WS_MAXIMIZE;
    u32 id = m->first; const int step = CAPTION_H + 8, room = MAX(height(box) / 3 / step, 1), at = m->count++ % room * step;
    for (bool used = true; used;) { used = false; for (const Win *c = w->child; c; c = c->next) if (mdi_child(c) && c->id == id) used = true, id++; }
    gui_unlock();
    u32 style = k->style | WS_CHILD | WS_CLIPSIBLINGS;
    if (!(own & MDIS_ALLCHILDSTYLES)) style = (style & (WS_CHILD | WS_CLIPSIBLINGS | WS_CLIPCHILDREN | WS_MINIMIZE | WS_MAXIMIZE | WS_VSCROLL | WS_HSCROLL | WS_DISABLED)) | WS_VISIBLE | WS_CAPTION | WS_SYSMENU | WS_THICKFRAME | WS_MINIMIZEBOX | WS_MAXIMIZEBOX;
    const bool show = style & WS_VISIBLE, max = style & WS_MAXIMIZE || (big && style & WS_MAXIMIZEBOX), min = style & WS_MINIMIZE;
    const Make c = { .ex = ex | EX_MDICHILD, .style = style & ~(u32)(WS_VISIBLE | WS_MAXIMIZE | WS_MINIMIZE), .cls = k->cls, .title = k->title, .parent = h, .menu = id, .inst = k->owner, .param = param, .wide = wide,
                     .x = k->x == DEFAULT ? at : k->x, .y = k->x == DEFAULT || k->y == DEFAULT ? at : k->y, .cx = k->cx == DEFAULT || !k->cx ? width(box) * 3 / 4 : k->cx, .cy = k->cx == DEFAULT || k->cy == DEFAULT || !k->cy ? height(box) * 3 / 4 : k->cy };
    const u32 n = make_window(&c, error);
    if (!n) return 0;
    if (show) {
        if (min) show_window(n, 7);
        else {
            show_window(n, max && (!was || style & WS_MAXIMIZE) ? 3 : 5); // chỉ vì con trước đang phóng to thì mdi_switch lo việc chuyển
            mdi_switch(h, n);
        }
    }
    mdi_menu(h);
    return n;
}
static u32 mdi_window(const Make *k, u32 *error) { // CreateWindowEx với WS_EX_MDICHILD: con thấy một MDICREATESTRUCT như khi tạo bằng WM_MDICREATE
    const MdiCreate m = { k->cls, k->title, k->inst, k->x, k->y, k->cx, k->cy, k->style, k->param };
    const u32 low[9] = { (u32)m.cls, (u32)m.title, (u32)m.owner, (u32)m.x, (u32)m.y, (u32)m.cx, (u32)m.cy, m.style, (u32)m.param };
    void *p = wow_on ? wow_malloc(sizeof low) : NULL;
    if (p) memcpy(p, low, sizeof low);
    const u32 h = mdi_make((u32)k->parent, k->ex, &m, p ? (u64)p : (u64)&m, k->wide, error);
    if (p) wow_free(p);
    return h;
}
static void mdi_arrange(u32 h, u32 how, bool cascade) {
    u32 l[256]; const int n = mdi_list(h, l, 256); int k = 0;
    gui_lock();
    const Win *w = win_get(h); const Rect box = w ? client_box(w) : (Rect){ 0 };
    for (int i = 0; i < n; i++) { const Win *c = win_get(l[i]); if (c && c->style & WS_VISIBLE && !(c->style & WS_MINIMIZE) && !(how & 2 && c->style & WS_DISABLED)) l[k++] = l[i]; }
    gui_unlock();
    if (!k) return;
    for (int i = 0; i < k; i++) show_window(l[i], 9);
    if (cascade) { const int step = CAPTION_H + 8, room = MAX(height(box) / 3 / step, 1); for (int i = 0; i < k; i++) set_pos(l[i], 0, i % room * step, i % room * step, width(box) * 3 / 4, height(box) * 3 / 4, NOZORDER | NOACTIVATE); return; }
    int side = 1; while ((side + 1) * (side + 1) <= k) side++;
    const int cols = how & 1 ? MAX(k / side, 1) == k ? 1 : (k < 4 ? 1 : k / side) : k < 4 ? k : side;
    for (int c = 0, i = 0; c < cols; c++) { const int rows = (k - i + cols - c - 1) / (cols - c); for (int r = 0; r < rows; r++, i++) set_pos(l[i], 0, width(box) * c / cols, height(box) * r / rows, width(box) / cols, height(box) / rows, NOZORDER | NOACTIVATE); }
}
static u64 mdi_proc(u32 h, u32 msg, u64 wp, u64 lp, bool uni) {
    u64 r = 0; Win *w = win_get(h);
    if (!w) return 0;
    if (!w->ctl) { if (!(w->ctl = calloc(1, sizeof(Mdi)))) return 0; w->ctl_free = mdi_free; }
    Mdi *t = w->ctl;
    switch (msg) {
    case WM_CREATE: { // CLIENTCREATESTRUCT { menu Window, số của con đầu tiên }
        const u64 at = ((const Create *)lp)->param;
        if (mdi_low(at)) t->menu = ((const u32 *)at)[0], t->first = ((const u32 *)at)[1];
        else if (at) t->menu = *(const u64 *)at, t->first = ((const u32 *)at)[2];
        t->ready = true;
        const u32 f = mdi_frame(h); u16 b[256] = { 0 };
        if (f) { def_proc(f, WM_GETTEXT, 255, (u64)b, true); gui_lock(); t->title = wdup(b); gui_unlock(); }
        return 0; }
    case WM_MDICREATE: { if (!lp) return 0; const MdiCreate k = mdi_read(lp); u32 err; return mdi_make(h, 0, &k, lp, uni, &err); }
    case WM_MDIDESTROY: {
        const u32 c = (u32)wp;
        gui_lock(); const bool mine = mdi_child(win_get(c)) && win_get(c)->parent == w, on = t->active == c; gui_unlock();
        if (!mine) return 0;
        if (on) mdi_switch(h, mdi_next(h, c, false));
        destroy_window(c);
        if ((w = win_get(h)) && w->ctl) { mdi_menu(h); mdi_title(h); }
        return 0; }
    case WM_MDIACTIVATE: mdi_switch(h, (u32)wp); return 0;
    case WM_MDINEXT: { const u32 n = mdi_next(h, wp ? (u32)wp : t->active, lp != 0), from = t->active; if (n) mdi_switch(h, n); if (n && !lp && from != n) set_pos(from, 1, 0, 0, 0, 0, NOMOVE | NOSIZE | NOACTIVATE); return 0; }
    case WM_MDIMAXIMIZE: show_window((u32)wp, 3); return 0;
    case WM_MDIRESTORE: show_window((u32)wp, 9); return 0;
    case WM_MDITILE: mdi_arrange(h, (u32)wp, false); return 1;
    case WM_MDICASCADE: mdi_arrange(h, (u32)wp, true); return 1;
    case WM_MDIICONARRANGE: USER("ArrangeIconicWindows", 1, (u64)h); return 0;
    case WM_MDIGETACTIVE: gui_lock(); { const Win *c = win_get(t->active); r = c ? c->h : 0; if (lp) *(i32 *)lp = c && c->style & WS_MAXIMIZE; } gui_unlock(); return r;
    case WM_MDISETMENU: { // (menu khung, menu Window) -> menu khung cũ
        const u32 f = mdi_frame(h);
        r = f ? USER("GetMenu", 1, (u64)f) : 0;
        if (lp && lp != t->menu) { const u64 to = lp; for (int i = 0; i < t->listed; i++) { const int at = (int)USER("GetMenuItemCount", 1, t->menu); if (at > 0) USER("DeleteMenu", 3, t->menu, (u64)(at - 1), (u64)0x400); } t->listed = 0; t->menu = to; }
        if (wp && f) USER("SetMenu", 2, (u64)f, wp);
        mdi_menu(h);
        return r; }
    case WM_MDIREFRESHMENU: mdi_menu(h); return 0;
    case WM_SETFOCUS: if (t->active) set_focus(t->active); return 0;
    case WM_NCACTIVATE: if (t->active) send(t->active, msg, wp, lp); return 1;
    case WM_PARENTNOTIFY: {
        const u32 what = wp & 0xffff;
        if (what == WM_LBUTTONDOWN || what == WM_RBUTTONDOWN || what == WM_MBUTTONDOWN || what == WM_XBUTTONDOWN) {
            gui_lock(); const Win *c = at_point(w->child, (i16)lp, (i16)(lp >> 16), true); while (c && c->parent != w) c = c->parent; const u32 to = mdi_child(c) ? c->h : 0; gui_unlock();
            if (to) mdi_switch(h, to);
        }
        return 0; }
    case WM_SIZE: { // con phóng to luôn phủ kín
        gui_lock(); const Win *c = win_get(t->active); const u32 on = c && c->style & WS_MAXIMIZE ? c->h : 0; gui_unlock();
        if (on) { const MinMax m = min_max(on); set_pos(on, 0, m.max_pos.x, m.max_pos.y, m.max_size.x, m.max_size.y, NOZORDER | NOACTIVATE); }
        return 0; }
    default: return def_proc(h, msg, wp, lp, uni);
    }
}
// Con chết mà không qua WM_MDIDESTROY (chương trình gọi thẳng DestroyWindow)
static void mdi_gone(u32 h) {
    gui_lock();
    const Win *w = win_get(h); const u32 up = mdi_child(w) ? w->parent->h : 0; const Mdi *m = up ? mdi_of(up) : NULL; const bool on = m && m->active == h;
    gui_unlock();
    if (on) mdi_switch(up, mdi_next(up, h, false));
}

static u64 frame_proc(u32 h, u32 client, u32 msg, u64 wp, u64 lp, bool uni) {
    gui_lock();
    const Mdi *m = client ? mdi_of(client) : NULL; const u32 first = m ? m->first : 0, on = m ? m->active : 0;
    const Win *a = win_get(on); const bool big = a && a->style & WS_MAXIMIZE;
    gui_unlock();
    if (m) switch (msg) {
    case WM_COMMAND: {
        const u32 id = wp & 0xffff;
        if (id >= 0xf000) { if (big) return send(on, WM_SYSCOMMAND, wp, lp); break; } // nút của con phóng to nằm trên khung
        if (first && id >= first && id < first + MDI_LISTED) { u32 l[256]; if ((int)(id - first) < mdi_list(client, l, 256)) { gui_lock(); const Win *c = win_get(l[id - first]); const bool min = c && c->style & WS_MINIMIZE; gui_unlock(); if (min) show_window(l[id - first], 9); mdi_switch(client, l[id - first]); } return 0; }
        break; }
    case WM_NCACTIVATE: send(client, msg, wp, lp); break;
    case WM_SETTEXT: gui_lock(); { Mdi *q = mdi_of(client); if (q) free(q->title), q->title = text_arg(lp, uni); } gui_unlock(); mdi_title(client); return 1;
    case WM_SETFOCUS: set_focus(client); return 0;
    case WM_SIZE: if (wp != 1) set_pos(client, 0, 0, 0, (int)(lp & 0xffff), (int)(lp >> 16 & 0xffff), NOZORDER | NOACTIVATE); return 0;
    default: break;
    }
    return def_proc(h, msg, wp, lp, uni);
}
static u64 child_proc(u32 h, u32 msg, u64 wp, u64 lp, bool uni) {
    const u32 client = mdi_frame(h);
    gui_lock();
    const Mdi *m = client ? mdi_of(client) : NULL; const bool on = m && m->active == h; const Win *w = win_get(h), *up = win_get(client);
    const Rect box = up ? client_box(up) : (Rect){ 0 }, b = w ? win_border(w) : (Rect){ 0 };
    gui_unlock();
    if (m) switch (msg) {
    case WM_SETTEXT: { const u64 r = def_proc(h, msg, wp, lp, uni); gui_lock(); if ((w = win_get(h))) win_get(h)->nc_dirty = true; gui_unlock(); mdi_menu(client); if (on) mdi_title(client); return r; }
    case WM_CLOSE: send(client, WM_MDIDESTROY, h, 0); return 0;
    case WM_CHILDACTIVATE: mdi_switch(client, h); return 0;
    case WM_SETFOCUS: if (!on) mdi_switch(client, h); return 0;
    case WM_NCLBUTTONDOWN: if (!on) mdi_switch(client, h); break;
    case WM_GETMINMAXINFO: if (lp) { MinMax *q = (MinMax *)lp; q->max_size = (Pt){ width(box) + b.l + b.r, height(box) + b.t + b.b }; q->max_pos = (Pt){ -b.l, -b.t }; } return 0; // vùng client của con phủ đúng vùng của MDIClient
    case WM_SIZE: if (on) mdi_title(client); return 0;
    case WM_SYSCOMMAND:
        if ((wp & 0xfff0) == 0xf040 || (wp & 0xfff0) == 0xf050) { send(client, WM_MDINEXT, h, (wp & 0xfff0) == 0xf050); return 0; } // SC_NEXTWINDOW, SC_PREVWINDOW
        break;
    default: break;
    }
    return def_proc(h, msg, wp, lp, uni);
}
API(user32_DefFrameProcA) { return frame_proc(U32(0), U32(1), U32(2), arg(c, 3), arg(c, 4), false); }
API(user32_DefFrameProcW) { return frame_proc(U32(0), U32(1), U32(2), arg(c, 3), arg(c, 4), true); }
API(user32_DefMDIChildProcA) { return child_proc(U32(0), U32(1), arg(c, 2), arg(c, 3), false); }
API(user32_DefMDIChildProcW) { return child_proc(U32(0), U32(1), arg(c, 2), arg(c, 3), true); }
API(user32_TranslateMDISysAccel) { // Ctrl+F4, Ctrl+F6, Ctrl+Tab
    const Msg *m = (const Msg *)arg(c, 1); const u32 client = U32(0);
    if (!m || (m->message != WM_KEYDOWN && m->message != WM_SYSKEYDOWN) || !(gui_keys()[0x11] & 0x80) || gui_keys()[0x12] & 0x80) return 0;
    gui_lock(); const Mdi *t = mdi_of(client); const u32 on = t ? t->active : 0; gui_unlock();
    const u32 cmd = m->wp == 0x73 ? 0xf060 : m->wp == 0x75 || m->wp == 9 ? (gui_keys()[0x10] & 0x80 ? 0xf050u : 0xf040u) : 0;
    if (!on || !cmd) return 0;
    send(on, WM_SYSCOMMAND, cmd, m->wp);
    return 1;
}
#undef USER
