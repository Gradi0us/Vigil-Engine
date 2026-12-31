// Hộp thoại: DLGTEMPLATE và DLGTEMPLATEEX, đi lại bằng bàn phím, hộp thông báo, hộp chọn tệp. nt_user.c gộp tệp này vào cuối.
#ifdef GUI_PARTS

typedef u64 (*DlgNative)(u32 h, u32 msg, u64 wp, u64 lp); // hộp thoại của chính engine; trả khác 0 là đã xử lý
typedef struct { bool uni, modal, ended, native_only; i64 result; u32 focus, def_id; u64 font; DlgNative native; void *data; } Dlg; // hàm của chương trình, DWLP_USER, DWLP_MSGRESULT nằm trong vùng nhớ thêm của cửa sổ
static Dlg *dlg_of(u32 h) { Win *w = win_get(h); return w ? w->dlg : NULL; }
static u64 *dlg_slot(u32 h, int at) { Win *w = win_get(h); return w && w->extra ? (u64 *)(void *)(w->extra + at) : NULL; } // 0: MSGRESULT, 8: DLGPROC, 16: USER

// ==== con của hộp thoại ====
static u32 item(u64 dlg, u32 id) { gui_lock(); Win *w = win_get(dlg); u32 r = 0; for (w = w ? w->child : NULL; w && !r; w = w->next) if ((u32)w->id == id) r = w->h; gui_unlock(); return r; }
API(user32_GetDlgItem) { u64 r = item(arg(c, 0), U32(1)); if (!r) set_err(c, 1421); return r; }
API(user32_SetDlgItemTextA) { return gui_send(item(arg(c, 0), U32(1)), WM_SETTEXT, 0, arg(c, 2), false); }
API(user32_SetDlgItemTextW) { return gui_send(item(arg(c, 0), U32(1)), WM_SETTEXT, 0, arg(c, 2), true); }
API(user32_GetDlgItemTextA) { return gui_send(item(arg(c, 0), U32(1)), WM_GETTEXT, U32(3), arg(c, 2), false); }
API(user32_GetDlgItemTextW) { return gui_send(item(arg(c, 0), U32(1)), WM_GETTEXT, U32(3), arg(c, 2), true); }
API(user32_SetDlgItemInt) { char s[16]; if (U32(3)) snprintf(s, sizeof(s), "%d", I32(2)); else snprintf(s, sizeof(s), "%u", U32(2)); return gui_send(item(arg(c, 0), U32(1)), WM_SETTEXT, 0, (u64)s, false); }
API(user32_GetDlgItemInt) { // (dlg, id, *đọc được, có dấu)
    char s[32] = "", *e; u32 *ok = P(u32, 2); const bool sign = U32(3);
    gui_send(item(arg(c, 0), U32(1)), WM_GETTEXT, sizeof(s), (u64)s, false);
    const long long v = strtoll(s, &e, 10); const bool good = e != s && !*e && (sign ? v >= INT32_MIN && v <= INT32_MAX : v >= 0 && v <= UINT32_MAX);
    if (ok) *ok = good;
    return good ? (u32)v : 0;
}
API(user32_SendDlgItemMessageA) { return gui_send(item(arg(c, 0), U32(1)), U32(2), arg(c, 3), arg(c, 4), false); }
API(user32_SendDlgItemMessageW) { return gui_send(item(arg(c, 0), U32(1)), U32(2), arg(c, 3), arg(c, 4), true); }
API(user32_CheckDlgButton) { const u32 h = item(arg(c, 0), U32(1)); send(h, BM_SETCHECK, U32(2), 0); return h != 0; }
API(user32_IsDlgButtonChecked) { return send(item(arg(c, 0), U32(1)), BM_GETCHECK, 0, 0); }
API(user32_CheckRadioButton) { for (u32 i = U32(1); i <= U32(2) && i - U32(1) < 1024; i++) { const u32 h = item(arg(c, 0), i); if (h) send(h, BM_SETCHECK, i == U32(3), 0); } return 1; }

// ==== đi lại giữa các điều khiển ====
static u32 dlg_code(u32 h, u64 msg) { return h ? (u32)send(h, WM_GETDLGCODE, msg ? ((const Msg *)msg)->wp : 0, msg) : 0; } // msg: phím đang xét, hoặc 0
static int tab_list(const Win *p, u32 *o, int n) { // theo thứ tự tạo; đi vào trong các hộp con có WS_EX_CONTROLPARENT
    for (const Win *w = p->child; w && n < 1024; w = w->next) {
        if (!(w->style & WS_VISIBLE) || w->style & WS_DISABLED) continue;
        if (w->ex & EX_CONTROLPARENT && w->child) n = tab_list(w, o, n); else o[n++] = w->h;
    }
    return n;
}
static u32 control_of(u32 dlg, u32 h) { // ô nhập nằm trong combo thì tính là combo
    gui_lock(); Win *d = win_get(dlg), *w = win_get(h);
    while (w && w->parent && w->parent != d && !(w->parent->ex & EX_CONTROLPARENT)) w = w->parent;
    const u32 r = w && w != d ? w->h : 0; gui_unlock();
    return r;
}
static u32 next_tab(u32 dlg, u32 from, bool back) {
    u32 l[1024], r = 0; from = control_of(dlg, from);
    gui_lock();
    const Win *d = win_get(dlg); const int n = d ? tab_list(d, l, 0) : 0; int at = back ? 0 : -1;
    for (int i = 0; i < n; i++) if (l[i] == from) at = i;
    for (int k = 1; k <= n && !r; k++) { const u32 h = l[((back ? at - k : at + k) % n + n) % n]; if (win_get(h)->style & WS_TABSTOP) r = h; }
    if (!r && n) r = from ? from : l[0];
    gui_unlock();
    return r;
}
static u32 next_group(u32 dlg, u32 from, bool back) { // vòng trong nhóm: từ một nút có WS_GROUP tới trước nút có WS_GROUP kế tiếp
    u32 l[1024]; int n = 0, first = 0, at = -1, end; from = control_of(dlg, from);
    gui_lock();
    const Win *w = win_get(from), *p = w ? w->parent : win_get(dlg);
    for (const Win *k = p ? p->child : NULL; k && n < 1024; k = k->next) { if (at < 0 && k->style & WS_GROUP) first = n; if (k->h == from) at = n; l[n++] = k->h; }
    if (at < 0) at = 0;
    for (end = at + 1; end < n && !(win_get(l[end])->style & WS_GROUP);) end++;
    u32 r = from; const int span = end - first;
    for (int k = 1; k <= span && n; k++) { const Win *x = win_get(l[first + ((at - first + (back ? -k : k)) % span + span) % span]); if (x->style & WS_VISIBLE && !(x->style & WS_DISABLED)) { r = x->h; break; } }
    gui_unlock();
    return r;
}
API(user32_GetNextDlgTabItem) { return next_tab(U32(0), U32(1), U32(2)); }
API(user32_GetNextDlgGroupItem) { return next_group(U32(0), U32(1), U32(2)); }
static void def_button(u32 dlg, u32 to) { // nút đang có tiêu điểm thành nút mặc định; rời ra thì trả lại nút mặc định của hộp thoại
    u32 l[1024]; const Dlg *d = dlg_of(dlg); const u32 code = dlg_code(to, 0); u32 want = code & 0x30 ? to : 0;
    if (!want && d) want = item(dlg, d->def_id);
    gui_lock(); const Win *w = win_get(dlg); const int n = w ? tab_list(w, l, 0) : 0; gui_unlock();
    for (int i = 0; i < n; i++) if (l[i] != want && dlg_code(l[i], 0) & 0x10) send(l[i], BM_SETSTYLE, 0, 1);
    if (want && dlg_code(want, 0) & 0x20) send(want, BM_SETSTYLE, 1, 1);
}
static void dlg_focus_to(u32 dlg, u32 to, bool pick) { // pick: chọn hết chữ trong ô nhập
    if (!to || !win_get(to)) return;
    if (pick && dlg_code(to, 0) & 8) send(to, 0xb1, 0, ~0ull); // DLGC_HASSETSEL, EM_SETSEL
    set_focus(to);
    def_button(dlg, to);
}
static bool dialog_focus(u32 h) {
    Dlg *d = dlg_of(h); u32 to = d ? d->focus : 0;
    gui_lock(); Win *w = win_get(to), *p = w; while (p && p->parent) p = p->parent; const bool ok = p && p->h == h && shown(w) && !(w->style & WS_DISABLED); gui_unlock();
    if (!ok) to = next_tab(h, 0, false);
    if (!to) return false;
    dlg_focus_to(h, to, !ok);
    return true;
}

// ==== DefDlgProc ====
static bool dlg_owns_msg(u32 m) { return m == WM_INITDIALOG || m == WM_COMPAREITEM || m == WM_VKEYTOITEM || m == WM_CHARTOITEM || (m >= WM_CTLCOLORMSGBOX && m <= WM_CTLCOLORSTATIC); } // giá trị trả thẳng, không qua DWLP_MSGRESULT
static void dlg_end(u32 h, i64 r) {
    Dlg *d = dlg_of(h);
    if (!d) return;
    if (!d->ended) d->ended = true, d->result = r;
    gui_lock(); Win *w = win_get(h), *o = w ? w->owner : NULL; const u32 oh = d->modal && o ? o->h : 0; Queue *q = w ? w->q : NULL; if (q) wake(q); gui_unlock();
    if (oh) enable_window(oh, true); // trước khi ẩn, để tiêu điểm về đúng cửa sổ chủ
    show_window(h, 0);
}
static u64 dialog_proc(u32 h, u32 msg, u64 wp, u64 lp, bool uni) {
    Win *w = win_get(h); Dlg *d = dlg_of(h);
    if (!w) return 0;
    if (!d) { gui_lock(); if (!w->dlg) w->dlg = calloc(1, sizeof(Dlg)); d = w->dlg; if (d) d->uni = w->uni; gui_unlock(); if (!d) return 0; } // lớp riêng của chương trình gọi DefDlgProc
    u64 *res = dlg_slot(h, 0), r = 0;
    if (d->native) { if ((r = d->native(h, msg, wp, lp))) return r == 1 || msg == 0x476 || dlg_owns_msg(msg) ? r : 0; }
    else {
        const u64 proc = dlg_slot(h, 8) ? *dlg_slot(h, 8) : 0;
        if (res) *res = 0;
        if (proc) {
            r = call_proc(proc, d->uni, h, msg, wp, lp, uni);
            if (win_get(h) != w) return dlg_owns_msg(msg) ? r : 0;
            if ((u32)r) return dlg_owns_msg(msg) ? r : *res;
        }
    }
    switch (msg) {
    case WM_ERASEBKGND: { u64 b = d->native ? 0 : call_proc(dlg_slot(h, 8) ? *dlg_slot(h, 8) : 0, d->uni, h, WM_CTLCOLORDLG, wp, h, uni); if (!b) b = gdi_sys_brush(15); own_paint++; gdi_fill(wp, client_box(w), b); own_paint--; return 1; }
    case WM_CLOSE: { const u32 b = item(h, 2); if (!b || !(win_get(b)->style & WS_DISABLED)) gui_post(h, WM_COMMAND, 2, b); return 0; }
    case WM_ACTIVATE: if (!(wp & 0xffff)) { gui_lock(); Win *f = focus; Win *p = f; while (p && p != w) p = p->parent; if (p == w && f != w) d->focus = f->h; gui_unlock(); } else if (!(w->style & WS_MINIMIZE) && !holds_focus(w)) dialog_focus(h); return 0;
    case WM_SETFOCUS: dialog_focus(h); return 0;
    case WM_SHOWWINDOW: if (!wp) { gui_lock(); Win *f = focus; Win *p = f; while (p && p != w) p = p->parent; if (p == w && f != w) d->focus = f->h; gui_unlock(); } return 0;
    case WM_NEXTDLGCTL: dlg_focus_to(h, lp & 0xffff ? (u32)wp : next_tab(h, focus ? focus->h : 0, wp), true); return 0;
    case 0x400: return d->def_id ? 0x534b0000u | (d->def_id & 0xffff) : 0; // DM_GETDEFID
    case 0x401: { const u32 old = d->def_id; d->def_id = (u32)wp; gui_lock(); const u32 f = focus ? focus->h : 0; gui_unlock(); if (old != d->def_id) def_button(h, f); return 1; } // DM_SETDEFID
    case WM_SETFONT: d->font = wp; return 0;
    case WM_GETFONT: return d->font;
    case WM_CTLCOLORDLG: return gdi_sys_brush(15);
    default: return def_proc(h, msg, wp, lp, uni);
    }
}
API(user32_DefDlgProcA) { return dialog_proc(U32(0), U32(1), arg(c, 2), arg(c, 3), false); }
API(user32_DefDlgProcW) { return dialog_proc(U32(0), U32(1), arg(c, 2), arg(c, 3), true); }
API(user32_EndDialog) { if (!dlg_of(U32(0))) { set_err(c, 1400); return 0; } dlg_end(U32(0), (i64)arg(c, 1)); return 1; }

// ==== phím trong hộp thoại ====
static u32 label_of(u32 dlg, u16 ch, u32 from) { // điều khiển có chữ gạch chân này, tìm vòng từ sau from
    u32 l[1024], r = 0; int n = 0, at = -1; from = control_of(dlg, from);
    gui_lock();
    const Win *d = win_get(dlg);
    for (const Win *w = d ? d->child : NULL; w && n < 1024; w = w->next) { if (w->h == from) at = n; l[n++] = w->h; }
    for (int k = 1; k <= n && !r; k++) { const Win *w = win_get(l[(at + k) % n]); if (w->style & WS_VISIBLE && !(w->style & WS_DISABLED) && w->cls->native && w->cls->native != edit_proc && w->cls->native != listbox_proc && w->cls->native != combo_proc && !(w->cls->native == static_proc && w->style & 0x80) && mnemonic(w->title) == wlow(ch)) r = w->h; }
    gui_unlock();
    return r;
}
static bool dlg_letter(u32 dlg, u16 ch, u32 from) {
    const u32 h = label_of(dlg, ch, from);
    if (!h) return false;
    const u32 code = dlg_code(h, 0);
    if (code & 0x2000 && !(code & 0x100) && !(code & 0x40)) { dlg_focus_to(dlg, h, false); send(h, BM_CLICK, 0, 0); } // nút thường, ô tích
    else if (code & 0x2000 && code & 0x40) { dlg_focus_to(dlg, h, false); if (!send(h, BM_GETCHECK, 0, 0)) send(h, BM_CLICK, 0, 0); }
    else dlg_focus_to(dlg, next_tab(dlg, h, false), true); // nhãn, khung nhóm: tới điều khiển đứng sau
    return true;
}
static void dlg_press(u32 dlg, u32 id) { const u32 b = item(dlg, id); gui_lock(); const Win *w = win_get(b); const bool off = w && w->style & WS_DISABLED; gui_unlock(); if (!off) gui_send(dlg, WM_COMMAND, id & 0xffff, b, true); }
static bool dlg_key(u32 dlg, const Msg *m) { // true: phím này của hộp thoại, đã xử lý
    const u32 f = (u32)m->hwnd, code = f == dlg ? 0 : dlg_code(f, (u64)m); const bool shift = queue()->keys[0x10] & 0x80, ctrl = queue()->keys[0x11] & 0x80;
    if (m->message == WM_KEYDOWN) {
        if (code & 4) return false; // DLGC_WANTMESSAGE
        switch (m->wp) {
        case 9: if (code & 2 || ctrl) return false; dlg_focus_to(dlg, next_tab(dlg, focus ? focus->h : 0, shift), true); return true;
        case 0x25: case 0x26: case 0x27: case 0x28: { if (code & 1) return false; const u32 t = next_group(dlg, f, m->wp < 0x27); if (t && t != f) dlg_focus_to(dlg, t, true); return true; }
        case 0x1b: case 3: dlg_press(dlg, 2); return true;
        case 0x0d: {
            const u32 k = control_of(dlg, f); gui_lock(); const Win *w = win_get(k); const u32 own = w ? (u32)w->id : 0; gui_unlock();
            if (dlg_code(k, 0) & 0x30) { dlg_press(dlg, own); return true; }
            const u64 d = send(dlg, 0x400, 0, 0);
            dlg_press(dlg, d >> 16 == 0x534b ? (u32)d & 0xffff : 1);
            return true; }
        default: return false;
        }
    }
    if (m->message == WM_CHAR) { if (code & 0x84) return false; if (m->wp == 9 || m->wp == 13 || m->wp == 27) return true; return m->wp > ' ' && dlg_letter(dlg, (u16)m->wp, f); }
    if (m->message == WM_SYSCHAR) return m->wp > ' ' && dlg_letter(dlg, (u16)m->wp, f);
    return false;
}
static bool dialog_msg(u32 dlg, Msg *m) {
    gui_lock(); Win *d = win_get(dlg), *w = win_get(m->hwnd); while (w && w != d) w = w->parent; const bool mine = d && w; const u32 was = focus ? focus->h : 0; gui_unlock();
    if (!mine) return false;
    if (hook_call(H_MSGFILTER, 0, 0, (u64)m)) return true;
    if (!dlg_key(dlg, m)) { translate_msg(m); pass_msg(m); gui_lock(); const u32 now = focus ? focus->h : 0; const Win *k = win_get(now); while (k && k->parent) k = k->parent; const bool in = k && k->h == dlg; gui_unlock(); if (in && now != was && now != dlg) def_button(dlg, now); }
    return true;
}
API(user32_IsDialogMessageW) { Msg *m = P(Msg, 1); return m && dialog_msg(U32(0), m); }

// ==== khuôn hộp thoại ====
static u64 font_px(const u16 *face, int height, int weight) { // phông của hộp thoại, dùng lại cho các hộp cùng phông
    static struct { u16 *face; int h, w; u64 font; } k[32]; static int n; u64 r = 0; char *a = w2adup(face);
    gui_lock();
    for (int i = 0; i < n && !r; i++) if (k[i].h == height && k[i].w == weight && wsame(k[i].face, face)) r = k[i].font;
    if (!r && (r = gdi_font_make(a, height, weight, false)) && n < 32) k[n].face = wdup(face), k[n].h = height, k[n].w = weight, k[n++].font = r;
    gui_unlock();
    free(a);
    return r;
}
static Pt dlg_base(u64 font) { // đơn vị hộp thoại: bề rộng trung bình của 52 chữ cái, và chiều cao dòng
    static const u16 letters[] = u"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz";
    return (Pt){ MAX((gdi_measure(font, letters, 52, NULL) / 26 + 1) / 2, 1), gdi_font_info(font).height };
}
static int unit(int v, int base, int k) { const int p = v * base; return p >= 0 ? (p + k / 2) / k : -((-p + k / 2) / k); }
API(user32_GetDialogBaseUnits) { const Pt b = dlg_base(gdi_stock(13)); return (u32)b.x | (u64)(u32)b.y << 16; }
API(user32_MapDialogRect) { const Dlg *d = dlg_of(U32(0)); Rect *r = P(Rect, 1); if (!d || !r) return 0; const Pt b = dlg_base(d->font ? d->font : gdi_stock(13)); *r = (Rect){ unit(r->l, b.x, 4), unit(r->t, b.y, 8), unit(r->r, b.x, 4), unit(r->b, b.y, 8) }; return 1; }
static const u8 *sz_ord(const u8 *p, u64 *v) { // chuỗi, 0xffff kèm số, hoặc rỗng
    const u16 *s = (const u16 *)(const void *)p;
    if (!s[0]) { *v = 0; return p + 2; }
    if (s[0] == 0xffff) { *v = s[1]; return p + 4; }
    *v = (u64)s;
    return p + (wlen(s) + 1) * 2;
}
static u32 dlg_create(u64 inst, const u8 *p, u32 owner, u64 proc, u64 param, bool uni, bool modal, u32 *err) {
    if (!p) { *err = 1812; return 0; }
    const u8 *const base = p; const bool wide = r16(p) == 1 && r16(p + 2) == 0xffff; // DLGTEMPLATEEX
    u32 style, ex, count; int box[4]; u64 menu, cls, title; u32 weight = 400; int pt = 0; const u16 *face = NULL;
    if (wide) ex = r32(p + 8), style = r32(p + 12), p += 16; else style = r32(p), ex = r32(p + 4), p += 8;
    count = r16(p);
    for (int i = 0; i < 4; i++) box[i] = (i16)r16(p + 2 + i * 2);
    p = sz_ord(sz_ord(p + 10, &menu), &cls);
    title = (u64)p; p += (wlen((const u16 *)(const void *)p) + 1) * 2;
    if (style & 0x40) { pt = (int)r16(p); p += 2; if (wide) weight = r16(p), p += 4; face = (const u16 *)(const void *)p; p += (wlen(face) + 1) * 2; }
    queue();
    const u64 font = !face ? 0 : pt == 0x7fff ? font_px(u"Segoe UI", -12, 400) : font_px(face, -MAX((pt * 96 + 36) / 72, 1), weight ? (int)weight : 400); const Pt u = dlg_base(font ? font : gdi_stock(13));
    if (style & 0x80) ex |= EX_DLGFRAME;
    if (style & 0x400) ex |= EX_CONTROLPARENT; // DS_CONTROL
    Make k = { .ex = ex, .style = style & ~(u32)WS_VISIBLE, .cls = cls ? cls : (u64)u"#32770", .title = title, .parent = owner, .inst = inst, .wide = true };
    const u64 bar = menu ? menu_load(inst, menu, true) : 0; const bool child = (style & (WS_CHILD | WS_POPUP)) == WS_CHILD;
    if (!child) k.menu = bar;
    Rect r = { 0, 0, unit(box[2], u.x, 4), unit(box[3], u.y, 8) }; const Rect f = frame_of(style | (child || style & WS_POPUP ? 0 : WS_CAPTION), ex, bar != 0);
    k.cx = r.r + f.l + f.r; k.cy = r.b + f.t + f.b;
    k.x = unit(box[0], u.x, 4) - (child ? 0 : f.l); k.y = unit(box[1], u.y, 8) - (child ? 0 : f.t);
    if (!child) {
        Rect ow, oc; const bool has = owner && win_rects(owner, &ow, &oc); screen_init();
        if (style & 0x800 || box[0] == -32768) { const Rect in = has && modal ? ow : (Rect){ 0, 0, screen_w, screen_h }; k.x = (in.l + in.r - k.cx) / 2; k.y = (in.t + in.b - k.cy) / 2; } // DS_CENTER
        else if (style & 0x1000) k.x = cursor.x - k.cx / 2, k.y = cursor.y - k.cy / 2;
        else if (!(style & 1) && has) k.x += oc.l, k.y += oc.t; // không có DS_ABSALIGN: tính từ góc client của chủ
        k.x = MAX(MIN(k.x, screen_w - k.cx), 0); k.y = MAX(MIN(k.y, screen_h - k.cy), 0);
    }
    const u32 h = make_window(&k, err);
    if (!h) { menu_free(bar); return 0; }
    gui_lock();
    Win *w = win_get(h); Dlg *d = w ? w->dlg : NULL;
    if (w && !d) w->dlg = d = calloc(1, sizeof(*d));
    if (d) d->uni = uni, d->modal = modal, d->font = font;
    gui_unlock();
    if (!d) { *err = 14; return 0; }
    u64 *slot = dlg_slot(h, 8);
    if (slot) *slot = proc;
    if (font) send(h, WM_SETFONT, font, 0);
    for (u32 i = 0; i < count; i++) {
        u32 st, x, id; u64 c, t; u16 name[8]; static const char *const std[6] = { "Button", "Edit", "Static", "ListBox", "ScrollBar", "ComboBox" }; u16 *made = NULL;
        p = base + ((p - base + 3) & ~3);
        if (wide) x = r32(p + 4), st = r32(p + 8), p += 12; else st = r32(p), x = r32(p + 4), p += 8;
        for (int j = 0; j < 4; j++) box[j] = (i16)r16(p + j * 2);
        id = wide ? r32(p + 8) : r16(p + 8); p += wide ? 12 : 10;
        p = sz_ord(sz_ord(p, &c), &t);
        const u32 extra = r16(p); const u8 *data = extra ? p : NULL;
        p += 2 + (extra ? wide ? extra : extra - MIN(extra, 2u) : 0);
        if (c >= 0x80 && c < 0x86) c = (u64)(made = a2wdup(std[c - 0x80]));
        if (t && t < 0x10000) { char s[8]; snprintf(s, sizeof(s), "#%u", (u32)t); for (int j = 0; j < 8; j++) { name[j] = (u8)s[j]; if (!s[j]) break; } t = (u64)name; }
        const Make q = { .ex = x | EX_NOPARENTNOTIFY, .style = st | WS_CHILD, .cls = c, .title = t, .parent = h, .menu = id, .inst = inst, .param = (u64)data, .x = unit(box[0], u.x, 4), .y = unit(box[1], u.y, 8), .cx = unit(box[2], u.x, 4), .cy = unit(box[3], u.y, 8), .wide = true };
        const u32 kid = make_window(&q, err);
        free(made);
        if (!win_get(h)) return 0;
        if (!kid) { if (style & 0x10) continue; destroy_window(h); return 0; } // DS_NOFAILCREATE
        if (font) send(kid, WM_SETFONT, font, 0);
        if (dlg_code(kid, 0) & 0x10) d->def_id = id;
    }
    const u32 first = next_tab(h, 0, false); const u64 take = send(h, WM_INITDIALOG, first, param);
    if (!win_get(h)) return 0;
    if (!d->ended) {
        if (take && !child) { const u32 to = next_tab(h, 0, false); d->focus = to; dlg_focus_to(h, to, true); }
        else if (!take) { gui_lock(); Win *a = focus; for (; a && a->h != h; a = a->parent) {} if (a) d->focus = focus->h; gui_unlock(); }
        if (style & WS_VISIBLE && !modal) show_window(h, child ? 8 : 5);
    }
    return h;
}
static i64 dlg_run(u32 h, u32 owner, bool idle) { // vòng lặp của hộp thoại chặn
    Queue *q = queue(); Dlg *d = dlg_of(h); i64 r = -1; bool told = false;
    if (d && !d->ended) show_window(h, 5), update_now(h);
    for (Msg m; (d = dlg_of(h)) && !d->ended;) {
        if (!peek(q, &m, 0, 0, 0, true)) {
            if (!told) { told = true; if (idle && owner) send(owner, WM_ENTERIDLE, 0, h); continue; }
            sleep_q(q, 1e18);
            continue;
        }
        told = false;
        if (m.message == WM_QUIT) { gui_lock(); q->quit = true; q->quit_code = (int)m.wp; gui_unlock(); break; }
        if (!dialog_msg(h, &m)) translate_msg(&m), pass_msg(&m);
    }
    if ((d = dlg_of(h))) r = d->result;
    return r;
}
static i64 dlg_modal(u64 inst, const u8 *t, u32 owner, u64 proc, u64 param, bool uni, u32 *err) {
    gui_lock(); Win *o = win_get(owner); if (o) owner = root_of(o)->h; else owner = 0; const bool was = o && !(root_of(o)->style & WS_DISABLED); gui_unlock();
    if (was) enable_window(owner, false);
    const bool idle = t && !((r16(t) == 1 && r16(t + 2) == 0xffff ? r32(t + 12) : r32(t)) & 0x100); const u32 h = dlg_create(inst, t, owner, proc, param, uni, true, err); i64 r = -1;
    if (h) r = dlg_run(h, owner, idle);
    if (was && win_get(owner)) enable_window(owner, true);
    if (h && win_get(h)) destroy_window(h);
    if (was && win_get(owner) && active != win_get(owner)) activate(owner, false);
    return r;
}
static u64 dlg_api(Cpu *c, bool uni, bool modal, bool indirect) { // (inst, tên hoặc khuôn, chủ, hàm, tham số)
    u32 n = 0, err = 0; const u8 *t = indirect ? P(u8, 1) : gui_resource(arg(c, 0), 5, arg(c, 1), uni, &n); u64 r;
    if (!t) { set_err(c, 1814); return modal ? ~0ull : 0; }
    if (modal) r = (u64)dlg_modal(arg(c, 0), t, U32(2), arg(c, 3), arg(c, 4), uni, &err); else r = dlg_create(arg(c, 0), t, U32(2), arg(c, 3), arg(c, 4), uni, false, &err);
    if (err) set_err(c, err);
    return r;
}
API(user32_CreateDialogParamA) { return dlg_api(c, false, false, false); }
API(user32_CreateDialogParamW) { return dlg_api(c, true, false, false); }
API(user32_CreateDialogIndirectParamA) { return dlg_api(c, false, false, true); }
API(user32_CreateDialogIndirectParamW) { return dlg_api(c, true, false, true); }
API(user32_DialogBoxParamA) { return dlg_api(c, false, true, false); }
API(user32_DialogBoxParamW) { return dlg_api(c, true, true, false); }
API(user32_DialogBoxIndirectParamA) { return dlg_api(c, false, true, true); }
API(user32_DialogBoxIndirectParamW) { return dlg_api(c, true, true, true); }

// ==== hộp thoại của engine: cửa sổ dựng tay, xử lý bằng hàm C ====
static u32 own_dialog(u32 owner, const u16 *title, int cw, int ch, u32 style, DlgNative fn, void *data) {
    const Rect f = frame_of(style, EX_DLGFRAME, false); Rect ow, oc; screen_init(); const Rect in = owner && win_rects(owner, &ow, &oc) ? ow : (Rect){ 0, 0, screen_w, screen_h };
    Make k = { .ex = EX_DLGFRAME, .style = style, .cls = (u64)u"#32770", .title = (u64)title, .parent = owner, .cx = cw + f.l + f.r, .cy = ch + f.t + f.b, .wide = true }; u32 err = 0;
    k.x = MAX(MIN((in.l + in.r - k.cx) / 2, screen_w - k.cx), 0); k.y = MAX(MIN((in.t + in.b - k.cy) / 2, screen_h - k.cy), 0);
    const u32 h = make_window(&k, &err);
    gui_lock(); Win *w = win_get(h); if (w && !w->dlg) w->dlg = calloc(1, sizeof(Dlg)); Dlg *d = w ? w->dlg : NULL; if (d) d->uni = d->modal = true, d->native = fn, d->data = data; gui_unlock();
    return d ? h : 0;
}
static u32 own_control(u32 dlg, const char *cls, const u16 *text, u32 style, u32 ex, Rect r, u32 id, u64 font) {
    u16 *n = a2wdup(cls); u32 err = 0; const Make k = { .ex = ex, .style = style | WS_CHILD | WS_VISIBLE, .cls = (u64)n, .title = (u64)text, .parent = dlg, .menu = id, .x = r.l, .y = r.t, .cx = width(r), .cy = height(r), .wide = true }; const u32 h = make_window(&k, &err);
    free(n);
    if (h) send(h, WM_SETFONT, font, 0);
    return h;
}
static i64 own_run(u32 h, u32 owner) {
    gui_lock(); Win *o = win_get(owner); if (o) owner = root_of(o)->h; const bool was = o && !(root_of(o)->style & WS_DISABLED); gui_unlock();
    if (was) enable_window(owner, false);
    const i64 r = dlg_run(h, owner, false);
    if (was && win_get(owner)) enable_window(owner, true);
    if (win_get(h)) destroy_window(h);
    if (was && win_get(owner) && active != win_get(owner)) activate(owner, false);
    return r;
}

#include "nt_propertysheet.h"

// ==== hộp thông báo ====
typedef struct { u32 id; const u16 *text; } BoxButton;
typedef struct { bool can_close; int foot; } BoxData;
static u64 box_proc(u32 h, u32 msg, u64 wp, u64 lp) {
    const Dlg *d = dlg_of(h); const BoxData *b = d ? d->data : NULL; (void)lp;
    if (!b) return 0;
    if (msg == WM_COMMAND) { if (wp & 0xffff && (wp >> 16) == 0) { if ((wp & 0xffff) == 2 && !b->can_close) return 1; dlg_end(h, (i64)(wp & 0xffff)); } return 1; }
    if (msg == WM_CLOSE) { if (b->can_close) dlg_end(h, 2); return 1; }
    if (msg == WM_ERASEBKGND) { gui_lock(); const Win *w = win_get(h); const Rect r = w ? client_box(w) : (Rect){ 0 }; gui_unlock(); gdi_fill_color(wp, (Rect){ 0, 0, r.r, b->foot }, 0xffffff); gdi_fill_color(wp, (Rect){ 0, b->foot, r.r, r.b }, 0xf0f0f0); return 1; }
    if (msg == WM_CTLCOLORSTATIC) return gdi_sys_brush(5);
    if (msg == WM_CTLCOLORBTN) return gdi_sys_brush(15);
    return 0;
}
static i64 box_show(u32 owner, const u16 *title, const u16 *head, const u16 *text, u32 icon, const BoxButton *b, int n, u32 def, bool can_close, bool top) {
    const u64 font = font_px(u"Segoe UI", -12, 400), big = font_px(u"Segoe UI", -16, 400); screen_init();
    const int left = icon ? 66 : 14, limit = MIN(MAX(screen_w * 5 / 8, 360), 560) - left; int bw[16], total = 0; Rect r = { 0, 0, limit, 0 }, hr = { 0, 0, limit, 0 };
    const u64 dc = gdi_window_dc(DESKTOP, false, NULL);
    gdi_select(dc, font); if (text && *text) gdi_draw_text(dc, text, -1, &r, 0x400 | L_WRAP | L_TABS | L_NOPREFIX | L_EDIT); else r.r = r.b = 0;
    gdi_select(dc, big); if (head && *head) gdi_draw_text(dc, head, -1, &hr, 0x400 | L_WRAP | L_NOPREFIX); else hr.r = hr.b = 0;
    gdi_free_dc(dc);
    r.b = MIN(r.b, screen_h - 160 - hr.b);
    for (int i = 0; i < n; i++) bw[i] = MAX(gdi_measure(font, b[i].text, -1, NULL) + 24, 82), total += bw[i] + 8;
    const int hh = hr.b ? hr.b + (r.b ? 12 : 0) : 0, body = MAX(hh + r.b, icon ? 32 : 0), tw = title ? gdi_measure(font, title, -1, NULL) + 80 : 0, cw = MIN(MAX(MAX(left + MAX(r.r, hr.r) + 24, total + 18), MAX(tw, 130)), screen_w - 20), foot = body + 50, ch = foot + 42;
    BoxData k = { can_close, foot }; const u32 h = own_dialog(owner, title ? title : u"Lỗi", cw, ch, WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_CLIPCHILDREN, box_proc, &k);
    if (!h) return 0;
    if (icon) { const u32 s = own_control(h, "Static", NULL, 3, 0, (Rect){ 24, 25, 56, 57 }, 20, font); send(s, STM_SETIMAGE, 1, STD_ICON + icon); }
    if (hr.b) own_control(h, "Static", head, L_NOPREFIX >> 4, 0, (Rect){ left, 25, left + hr.r + 2, 25 + hr.b }, 21, big);
    if (r.b) own_control(h, "Static", text, L_NOPREFIX >> 4, 0, (Rect){ left, 25 + hh + (hh + r.b < body ? (body - hh - r.b) / 2 : 0), left + r.r + 2, 25 + hh + r.b + (hh + r.b < body ? (body - hh - r.b) / 2 : 0) }, 65535, font); // 0x80: SS_NOPREFIX
    u32 first = 0; int x = cw - total - 2;
    for (int i = 0; i < n; i++) { const bool pick = b[i].id == def || (!def && !i); const u32 c = own_control(h, "Button", b[i].text, WS_TABSTOP | (pick ? 1 : 0) | (i ? 0 : WS_GROUP), 0, (Rect){ x, foot + 9, x + bw[i], foot + 33 }, b[i].id, font); if (pick) first = c; x += bw[i] + 8; }
    Dlg *d = dlg_of(h);
    if (d) d->focus = first, d->def_id = def ? def : b[0].id;
    if (!can_close) item_state(system_menu(h), 0xf060, 3, 3);
    if (top) set_pos(h, (u64)-1, 0, 0, 0, 0, NOMOVE | NOSIZE | NOACTIVATE);
    return own_run(h, owner);
}
static u64 message_box(u32 owner, u64 text, u64 title, u32 type, bool wide) {
    static const BoxButton sets[8][3] = { { { 1, u"OK" } }, { { 1, u"OK" }, { 2, u"Hủy" } }, { { 3, u"&Dừng" }, { 4, u"&Thử lại" }, { 5, u"&Bỏ qua" } }, { { 6, u"&Có" }, { 7, u"&Không" }, { 2, u"Hủy" } }, { { 6, u"&Có" }, { 7, u"&Không" } }, { { 4, u"&Thử lại" }, { 2, u"Hủy" } }, { { 2, u"Hủy" }, { 10, u"&Thử lại" }, { 11, u"Tiếp tụ&c" } }, { { 1, u"OK" } } };
    static const u8 counts[8] = { 1, 2, 3, 3, 2, 2, 3, 1 }, answer[8] = { 1, 1, 5, 6, 6, 2, 11, 1 }; // trả lời thay: OK, OK, Bỏ qua, Có, Có, Hủy, Tiếp tục
    const u32 kind = type & 7; u16 *w = text_arg(text, wide), *t = text_arg(title, wide); char *a = w2adup(w), *b = w2adup(t); u64 r = answer[kind];
    fprintf(stderr, "vigil: hộp thoại [%s] %s\n", b ? b : "", a ? a : "");
    if (!screen_auto()) {
        static const u16 icon[5] = { 0, 32513, 32514, 32515, 32516 }; const int n = counts[kind], def = MIN((int)(type >> 8 & 3), n - 1);
        r = (u64)box_show(owner, t, NULL, w, (type >> 4 & 15) < 5 ? icon[type >> 4 & 15] : 0, sets[kind], n, sets[kind][def].id, kind != 2 && kind != 4, type & 0x41000);
        if (!kind && (i64)r > 0) r = 1;
    }
    free(w); free(t); free(a); free(b);
    return r;
}
API(user32_MessageBoxA) { return message_box(U32(0), arg(c, 1), arg(c, 2), U32(3), false); }
API(user32_MessageBoxW) { return message_box(U32(0), arg(c, 1), arg(c, 2), U32(3), true); }
static u64 box_indirect(const u8 *p, bool wide) { u64 v[3]; u32 type; memcpy(v, p + 8, 8); memcpy(v + 1, p + 24, 16); memcpy(&type, p + 40, 4); for (int i = 1; i < 3; i++) if (v[i] < 0x10000) v[i] = 0; return message_box((u32)v[0], v[1], v[2], type, wide); } // MSGBOXPARAMS
API(user32_MessageBoxIndirectA) { return box_indirect(P(u8, 0), false); }
API(user32_MessageBoxIndirectW) { return box_indirect(P(u8, 0), true); }
static i64 task_dialog(u32 owner, const u16 *title, const u16 *head, const u16 *text, u32 common, u64 icon, const u8 *extra, u32 extras, u32 def) {
    static const struct { u8 bit, id; const u16 *text; } k[6] = { { 1, 1, u"OK" }, { 2, 6, u"&Có" }, { 4, 7, u"&Không" }, { 16, 4, u"&Thử lại" }, { 8, 2, u"Hủy" }, { 32, 8, u"Đón&g" } };
    BoxButton b[16]; int n = 0; bool close = false; char *a = w2adup(head), *q = w2adup(text), *t = w2adup(title);
    for (u32 i = 0; i < extras && n < 8; i++) { u64 s; memcpy(&s, extra + i * 12 + 4, 8); b[n++] = (BoxButton){ r32(extra + i * 12), (const u16 *)s }; }
    for (int i = 0; i < 6; i++) if (common & k[i].bit) b[n++] = (BoxButton){ k[i].id, k[i].text };
    if (!n) b[n++] = (BoxButton){ 1, u"OK" };
    for (int i = 0; i < n; i++) close |= b[i].id == 2;
    fprintf(stderr, "vigil: hộp thoại [%s] %s %s\n", t ? t : "", a ? a : "", q ? q : "");
    free(a); free(q); free(t);
    if (screen_auto()) return def ? def : b[0].id;
    icon &= 0xffff;
    return box_show(owner, title, head, text, icon == 0xffff ? 32515 : icon == 0xfffe ? 32513 : icon == 0xfffd ? 32516 : icon == 0xfffc ? 32518 : 0, b, n, def, close || (n == 1 && b[0].id == 1), false);
}
API(comctl32_TaskDialog) { // (chủ, inst, tiêu đề, đầu đề, nội dung, nút, hình, *nút đã bấm)
    u64 v[3]; for (int i = 0; i < 3; i++) v[i] = arg(c, i + 2) < 0x10000 ? 0 : arg(c, i + 2);
    const u32 owner = U32(0), nut = U32(5); const u64 icon = arg(c, 6); u32 *out = P(u32, 7); const i64 r = task_dialog(owner, (const u16 *)v[0], (const u16 *)v[1], (const u16 *)v[2], nut, icon, NULL, 0, 0);
    if (out) *out = (u32)r;
    return 0;
}
API(comctl32_TaskDialogIndirect) { // (*TASKDIALOGCONFIG xếp khít, *nút, *radio, *ô tích). Nút riêng hiện như nút thường, không gọi hàm báo
    const u8 *p = P(u8, 0); u32 *out = P(u32, 1), *radio = P(u32, 2), *check = P(u32, 3); u64 owner, v[3], icon, extra;
    if (!p || r32(p) < 160) return 0x80070057u;
    memcpy(&owner, p + 4, 8); memcpy(v, p + 28, 8); memcpy(&icon, p + 36, 8); memcpy(v + 1, p + 44, 16); memcpy(&extra, p + 64, 8);
    for (int i = 0; i < 3; i++) if (v[i] < 0x10000) v[i] = 0;
    const u32 rb = r32(p + 88); const i64 r = task_dialog((u32)owner, (const u16 *)v[0], (const u16 *)v[1], (const u16 *)v[2], r32(p + 24), icon, (const u8 *)extra, extra ? r32(p + 60) : 0, r32(p + 72));
    if (out) *out = (u32)r;
    if (radio) *radio = rb;
    if (check) *check = 0;
    return 0;
}

// ==== hộp chọn tệp ====
static __thread u32 dlg_error;
typedef struct {
    u16 dir[1024]; u16 **pattern, **label; int filters; bool save, folder_only; u32 flags; u16 *def_ext; u16 out[1024]; u64 font;
    u8 *ofn; bool wide, given; u32 err, child; u64 hook; // OPENFILENAME của chương trình; hàm móc của nó và cửa sổ con mà hàm ấy nhận
} FileBox;
enum { ID_LIST = 1120, ID_NAME = 1148, ID_TYPE = 1136, ID_PATH = 1091, ID_UP = 1040 };
static void w_cat(u16 *d, int cap, const u16 *s) { int n = (int)wlen(d); while (*s && n < cap - 1) d[n++] = *s++; d[n] = 0; }
static bool w_like(const u16 *p, const u16 *s) { // *, ?
    for (; *p; p++, s++) { if (*p == '*') { while (*p == '*') p++; if (!*p || (p[0] == '.' && p[1] == '*' && !p[2])) return true; for (; *s; s++) if (w_like(p, s)) return true; return false; } if (!*s || (*p != '?' && wlow(*p) != wlow(*s))) return false; }
    return !*s;
}
static bool any_like(const u16 *list, const u16 *name) { // các mẫu cách nhau bằng dấu chấm phẩy
    u16 one[260];
    if (!list || !*list) return true;
    while (*list) { int n = 0; while (*list == ' ') list++; while (*list && *list != ';' && n < 259) one[n++] = *list++; one[n] = 0; if (n && w_like(one, name)) return true; while (*list && *list != ';') list++; if (*list) list++; }
    return false;
}
static u32 file_attr(const u16 *path) { return (u32)kcall("GetFileAttributesW", 1, (u64)path); }
static void path_up(u16 *p) { int n = (int)wlen(p); while (n && p[n - 1] == '\\') n--; while (n && p[n - 1] != '\\') n--; if (n < 3) n = MIN((int)wlen(p), 3); if (n > 3) n--; p[n] = 0; }
static void path_join(u16 *o, int cap, const u16 *dir, const u16 *name) { o[0] = 0; if (name[0] && (name[1] == ':' || name[0] == '\\')) { w_cat(o, cap, name); return; } w_cat(o, cap, dir); const size_t n = wlen(o); if (n && o[n - 1] != '\\') w_cat(o, cap, u"\\"); w_cat(o, cap, name); }
static void files_fill(u32 h, FileBox *f) {
    const u32 list = item(h, ID_LIST), type = item(h, ID_TYPE); u16 path[1100]; u8 fd[600]; const i64 sel = type ? (i32)send(type, 0x147, 0, 0) : -1; const u16 *name = (const u16 *)(const void *)(fd + 44), *pat = sel >= 0 && sel < f->filters ? f->pattern[sel] : NULL;
    send(list, WM_SETREDRAW, 0, 0); send(list, 0x184, 0, 0);
    path_join(path, 1100, f->dir, u"*");
    const u64 find = kcall("FindFirstFileW", 2, (u64)path, (u64)fd);
    if (find != ~0ull) do {
        const bool dir = r32(fd) & 16; u16 line[300] = { 0 };
        if (r32(fd) & 2 || (name[0] == '.' && (!name[1] || (name[1] == '.' && !name[2]))) || (!dir && (f->folder_only || !any_like(pat, name)))) continue;
        if (dir) w_cat(line, 300, u"["); // tên thư mục trong ngoặc vuông, dấu [ xếp trước chữ thường nên chúng đứng cùng nhau
        w_cat(line, 300, name); if (dir) w_cat(line, 300, u"]");
        send(list, 0x180, 0, line);
    } while (kcall("FindNextFileW", 2, find, (u64)fd));
    if (find != ~0ull) kcall("FindClose", 1, find);
    send(list, WM_SETREDRAW, 1, 0); redraw(list);
    gui_send(item(h, ID_PATH), WM_SETTEXT, 0, (u64)f->dir, true);
}
static bool file_take(u32 h, FileBox *f, bool navigate) { // nút Mở hoặc Lưu
    u16 name[900] = { 0 }, path[1100]; const bool list_on = focus && focus->h == item(h, ID_LIST); const i64 sel = (i32)send(item(h, ID_LIST), 0x188, 0, 0);
    if (list_on && sel >= 0) send(item(h, ID_LIST), 0x189, sel, name); else gui_send(item(h, ID_NAME), WM_GETTEXT, 900, (u64)name, true);
    size_t n = wlen(name);
    if (n > 1 && name[0] == '[' && name[n - 1] == ']') name[n - 1] = 0, memmove(name, name + 1, n * 2 - 2);
    if (!name[0]) {
        if (!f->folder_only || navigate) return false;
        u32 current=file_attr(f->dir);
        if (current==~0u || !(current & 16)) return false;
        memcpy(f->out,f->dir,sizeof f->out);
        return true;
    }
    for (const u16 *s = name; *s; s++) if (*s == '*' || *s == '?') return false;
    path_join(path, 1100, f->dir, name);
    u32 a = file_attr(path);
    if (a != ~0u && a & 16) {
        bool choose=f->folder_only && !navigate;
        u16 full[1024]={0};
        u32 written=(u32)kcall("GetFullPathNameW",4,(u64)path,(u64)1024,(u64)full,(u64)0);
        if (!written || written>=1024) return false;
        if (choose) { memcpy(f->out,full,sizeof full); return true; }
        memcpy(f->dir,full,sizeof full);
        gui_send(item(h,ID_NAME),WM_SETTEXT,0,(u64)u"",true);
        files_fill(h,f);
        return false;
    }
    if (f->folder_only) return false;
    if (a == ~0u && f->def_ext && *f->def_ext) { const u16 *dot = NULL; for (const u16 *s = path; *s; s++) if (*s == '.') dot = s; else if (*s == '\\') dot = NULL; if (!dot) w_cat(path, 1100, u"."), w_cat(path, 1100, f->def_ext), a = file_attr(path); }
    if (!f->save && f->flags & 0x1000 && a == ~0u) { u16 t[1200] = { 0 }; w_cat(t, 1200, path); w_cat(t, 1200, u"\nKhông tìm thấy tệp này."); message_box(h, (u64)t, (u64)u"Mở tệp", 0x30, true); return false; }
    if (f->save && f->flags & 2 && a != ~0u) { u16 t[1200] = { 0 }; w_cat(t, 1200, path); w_cat(t, 1200, u"\nTệp đã có sẵn. Ghi đè lên nó?"); if (message_box(h, (u64)t, (u64)u"Lưu tệp", 0x34, true) != 6) return false; }
    kcall("GetFullPathNameW", 4, (u64)path, (u64)1024, (u64)f->out, (u64)0);
    return true;
}
static bool file_give(u32 h, FileBox *f) { // ghi kết quả vào OPENFILENAME
    u8 *p = f->ofn; const bool wide = f->wide; u64 file, title; memcpy(&file, p + 48, 8); memcpy(&title, p + 64, 8);
    const i64 pick = item(h, ID_TYPE) ? (i32)send(item(h, ID_TYPE), 0x147, 0, 0) : 0;
    const u32 cap = r32(p + 56), index = pick >= 0 ? (u32)pick + 1 : 0; const u16 *last = f->out, *dot = NULL;
    for (const u16 *s = f->out; *s; s++) if (*s == '\\') last = s + 1, dot = NULL; else if (*s == '.') dot = s + 1;
    char *a = w2adup(f->out); const size_t need = wide ? wlen(f->out) + 1 : strlen(a) + 1;
    free(a);
    if (need > cap) { f->err = 0x3003; return false; } // FNERR_BUFFERTOOSMALL
    text_give(f->out, file, (int)cap, wide); if (cap > need) { if (wide) ((u16 *)file)[need] = 0; else ((char *)file)[need] = 0; }
    text_give(last, title, (int)r32(p + 72), wide); memcpy(p + 44, &index, 4);
    u16 z[1024]; size_t lo = (size_t)(last - f->out), ex = dot ? (size_t)(dot - f->out) : 0;
    if (!wide) { memcpy(z, f->out, sizeof(z)); z[lo] = 0; const size_t q = w2a(z, -1, NULL, 0); if (ex) { memcpy(z, f->out, sizeof(z)); z[ex] = 0; ex = w2a(z, -1, NULL, 0); } lo = q; }
    const u16 off[2] = { (u16)lo, (u16)ex }; memcpy(p + 100, off, 4);
    return true;
}
static u64 file_tell(u32 h, FileBox *f, i32 code) { // báo cho hàm móc của chương trình bằng WM_NOTIFY; khác 0: chương trình không nhận
    if (!f->hook) return 0;
    struct { u64 from, id; i32 code; u32 pad; u8 *ofn; u64 file; } n = { h, 0, code, 0, f->ofn, 0 };
    u64 *res = dlg_slot(f->child, 0); if (res) *res = 0;
    const u64 r = gcall(f->hook, 4, (u64)f->child, (u64)WM_NOTIFY, (u64)0, (u64)&n);
    res = dlg_slot(f->child, 0);
    return r && res ? *res : 0;
}
static void file_done(u32 h, FileBox *f) { // đã chọn xong một tệp
    file_tell(h, f, -602);                                     // CDN_SELCHANGE: chương trình có thể thay vùng đệm to hơn
    f->given = file_give(h, f);
    if (f->given && file_tell(h, f, -606)) { f->given = false; return; } // CDN_FILEOK bị từ chối: hộp vẫn mở
    if (win_get(h)) dlg_end(h, 1);
}
static u64 file_proc(u32 h, u32 msg, u64 wp, u64 lp) {
    Dlg *d = dlg_of(h); FileBox *f = d ? d->data : NULL; (void)lp;
    if (!f || msg != WM_COMMAND) return 0;
    const u32 id = wp & 0xffff, code = (u32)(wp >> 16);
    if (id == 1) { if (file_take(h, f, false)) file_done(h, f); }
    else if (id == 2) dlg_end(h, 0);
    else if (id == ID_UP) {
        path_up(f->dir);
        if (!f->save) gui_send(item(h,ID_NAME),WM_SETTEXT,0,(u64)u"",true);
        files_fill(h,f);
    }
    else if (id == ID_TYPE && code == 1) files_fill(h, f);
    else if (id == ID_LIST && code == 1) {
        u16 s[300]={0};
        const i64 sel=(i32)send(item(h,ID_LIST),0x188,0,0);
        if (sel>=0) send(item(h,ID_LIST),0x189,sel,s);
        // The Open button takes focus before dispatching WM_COMMAND. Keep
        // the chosen directory even after the list loses keyboard focus.
        if (s[0] && (s[0]!='[' || !f->save))
            gui_send(item(h,ID_NAME),WM_SETTEXT,0,(u64)s,true);
    }
    else if (id == ID_LIST && code == 2) { if (file_take(h, f, true)) file_done(h, f); }
    return 1;
}
static u64 file_name_dialog(u8 *p, bool wide, bool save, bool folders) { // OPENFILENAME
    u64 v[8]; u32 err = 0;
    if (!p || r32(p) < 136) return 0;
    if (screen_auto()) { fprintf(stderr, "vigil: hộp chọn tệp, tự huỷ\n"); return 0; }
#define FIELD(at) ({ u64 q_; memcpy(&q_, p + (at), 8); q_; })
    v[0] = FIELD(8); v[1] = FIELD(24); v[2] = FIELD(48); v[3] = FIELD(80); v[4] = FIELD(88); v[5] = FIELD(104); v[6] = FIELD(64);
    FileBox *f = calloc(1, sizeof(*f)); u16 *pat[64], *lab[64], *title = text_arg(v[4], wide), *file = text_arg(v[2], wide), *dir = text_arg(v[3], wide); int n = 0;
    if (!f) return 0;
    for (u64 s = v[1]; s && n < 64 && (wide ? *(u16 *)s : *(u8 *)s);) { // cặp nhãn, mẫu; hết bằng chuỗi rỗng
        lab[n] = text_arg(s, wide); s += wide ? (wlen((u16 *)s) + 1) * 2 : strlen((char *)s) + 1;
        pat[n++] = text_arg(s, wide); s += wide ? (wlen((u16 *)s) + 1) * 2 : strlen((char *)s) + 1;
    }
    f->pattern = pat; f->label = lab; f->filters = n; f->save = save; f->folder_only = folders; f->flags = r32(p + 96); f->ofn = p; f->wide = wide;
    if ((f->flags & 0x80020) == 0x80020 && !wow_on) f->hook = FIELD(120); // OFN_EXPLORER | OFN_ENABLEHOOK. Chương trình 32 bit: chưa gọi được
    f->def_ext = text_arg(v[5], wide); f->font = font_px(u"Segoe UI", -12, 400);
    if (dir && *dir) kcall("GetFullPathNameW", 4, (u64)dir, (u64)1024, (u64)f->dir, (u64)0);
    if (!f->dir[0] || file_attr(f->dir) == ~0u) kcall("GetCurrentDirectoryW", 2, (u64)1024, (u64)f->dir);
    const u16 *base = file ? file : u"";
    for (const u16 *s = base; *s; s++) if (*s == '\\' || *s == '/') base = s + 1;
    if (file && base != file) { u16 full[1024] = { 0 }; kcall("GetFullPathNameW", 4, (u64)file, (u64)1024, (u64)full, (u64)0); path_up(full); if (file_attr(full) != ~0u) memcpy(f->dir, full, sizeof(full)); }
    const u32 h = own_dialog((u32)v[0], title && *title ? title : folders ? u"Chọn thư mục" : save ? u"Lưu tệp" : u"Mở tệp", 560, 380, WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_CLIPCHILDREN, file_proc, f); i64 r = 0;
    if (h) {
        own_control(h, "Static", f->dir, 0x4080 | 0x200, 0, (Rect){ 12, 10, 460, 33 }, ID_PATH, f->font);
        own_control(h, "Button", u"&Lên", WS_TABSTOP, 0, (Rect){ 468, 10, 548, 33 }, ID_UP, f->font);
        own_control(h, "ListBox", NULL, WS_TABSTOP | WS_VSCROLL | 0x103, EX_CLIENTEDGE, (Rect){ 12, 40, 548, 290 }, ID_LIST, f->font); // LBS_NOTIFY | LBS_SORT | LBS_NOINTEGRALHEIGHT
        own_control(h, "Static", folders ? u"&Thư mục" : u"&Tên tệp:", 0x200, 0, (Rect){ 12, 302, 90, 325 }, 1090, f->font);
        const u32 name = own_control(h, "Edit", base, WS_TABSTOP | 0x80, EX_CLIENTEDGE, (Rect){ 92, 302, 456, 325 }, ID_NAME, f->font);
        own_control(h, "Button", folders ? u"&Chọn" : save ? u"&Lưu" : u"&Mở", WS_TABSTOP | 1, 0, (Rect){ 468, 302, 548, 325 }, 1, f->font);
        if (!folders) own_control(h, "Static", u"&Loại tệp:", 0x200, 0, (Rect){ 12, 336, 90, 359 }, 1089, f->font);
        const u32 type = folders ? 0 : own_control(h, "ComboBox", NULL, WS_TABSTOP | WS_VSCROLL | 3, 0, (Rect){ 92, 336, 456, 520 }, ID_TYPE, f->font);
        own_control(h, "Button", u"Hủy", WS_TABSTOP, 0, (Rect){ 468, 336, 548, 359 }, 2, f->font);
        if (type) for (int i = 0; i < n; i++) send(type, 0x143, 0, lab[i]);
        if (type) send(type, 0x14e, r32(p + 44) ? r32(p + 44) - 1 : 0, 0);
        Dlg *d = dlg_of(h); if (d) d->focus = name, d->def_id = 1;
        files_fill(h, f);
        r = 0;
        if (f->hook) { // hàm móc nhận một hộp thoại con (ở đây không có gì để vẽ), hộp chính là cửa sổ cha của nó
            f->child = own_control(h, "#32770", NULL, 0, 0, (Rect){ 0, 0, 0, 0 }, 0, f->font);
            if (f->child) { show_window(f->child, 0); gcall(f->hook, 4, (u64)f->child, (u64)WM_INITDIALOG, (u64)0, (u64)p); file_tell(h, f, -601); } else f->hook = 0;
        }
        { gui_lock(); Win *o = win_get(v[0]); const u32 owner = o ? root_of(o)->h : 0; const bool was = o && !(root_of(o)->style & WS_DISABLED); gui_unlock(); // như own_run, nhưng đọc loại tệp trước khi huỷ
          if (was) enable_window(owner, false);
          r = win_get(h) ? dlg_run(h, owner, false) : 0;
          if (was && win_get(owner)) enable_window(owner, true);
          if (win_get(h)) destroy_window(h);
          if (was && win_get(owner)) activate(owner, false); }
        if (r == 1 && !f->given) r = 0;
        err = f->err;
    }
#undef FIELD
    for (int i = 0; i < n; i++) free(pat[i]), free(lab[i]);
    free(f->def_ext); free(f); free(title); free(file); free(dir);
    dlg_error = err;
    return r == 1;
}
u64 gui_pick_folder(void *ofn) { return file_name_dialog(ofn,true,false,true); }
API(comdlg32_GetOpenFileNameA) { return file_name_dialog(P(u8,0), false, false, false); }
API(comdlg32_GetOpenFileNameW) { return file_name_dialog(P(u8,0), true, false, false); }
API(comdlg32_GetSaveFileNameA) { return file_name_dialog(P(u8,0), false, true, false); }
API(comdlg32_GetSaveFileNameW) { return file_name_dialog(P(u8,0), true, true, false); }
API(comdlg32_CommDlgExtendedError) { return dlg_error; }
static u64 file_title(Cpu *c, bool wide) { u16 *s = text_arg(arg(c, 0), wide), *b = s; for (u16 *k = s; k && *k; k++) if (*k == '\\' || *k == '/' || *k == ':') b = k + 1; const int cap = (int)(u16)arg(c, 2); const u64 n = b ? (wide ? wlen(b) : w2a(b, -1, NULL, 0)) + 1 : 0; u64 r = 0; if (!b || !*b) r = (u64)-1; else if ((u64)cap < n) r = n; else text_give(b, arg(c, 1), cap, wide); free(s); return r; }
API(comdlg32_GetFileTitleA) { return file_title(c, false); }
API(comdlg32_GetFileTitleW) { return file_title(c, true); }
#endif
