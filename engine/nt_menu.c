// Menu: bảng HMENU, thanh menu trong khung cửa sổ, menu bật lên, menu hệ thống, phím tắt có gạch chân. nt_user.c gộp tệp này vào cuối.
#ifdef GUI_PARTS

typedef struct { u16 *text; u32 type, state, id; u64 sub, data, bmp, bmp_on, bmp_off; Rect box; } MItem; // type: MFT_* (0x800 vạch ngăn, 0x100 tự vẽ, 0x200 dấu tròn, 0x20 sang cột). state: 1/2 mờ, 8 đánh dấu, 0x80 sáng, 0x1000 mặc định
typedef struct { MItem *it; int n, cap; bool used, popup; u32 style, tick_w, win; u64 data; int w, h, max_h; } Menu;
static Menu *menus[4096]; static int menu_n;
enum { MENU_BASE = 0x50010, MENU_PAD = 4, SEP_H = 7 };
static Menu *menu_get(u64 h) { const u32 i = ((u32)h - MENU_BASE) / 16; return h >= MENU_BASE && !(((u32)h - MENU_BASE) & 15) && i < (u32)menu_n && menus[i] && menus[i]->used ? menus[i] : NULL; }
static u64 menu_new(bool popup) {
    gui_lock();
    int i = 0;
    while (i < menu_n && menus[i] && menus[i]->used) i++;
    if (i < 4096 && !menus[i]) menus[i] = calloc(1, sizeof(Menu));
    Menu *m = i < 4096 ? menus[i] : NULL;
    if (m) *m = (Menu){ .used = true, .popup = popup }, menu_n = MAX(menu_n, i + 1);
    gui_unlock();
    return m ? MENU_BASE + (u64)i * 16 : 0;
}
static void item_free(MItem *k, bool deep) { free(k->text); if (deep && k->sub) menu_free(k->sub); }
static void menu_free(u64 h) {
    gui_lock();
    Menu *m = menu_get(h);
    if (m) { m->used = false; for (int i = 0; i < m->n; i++) item_free(&m->it[i], true); free(m->it); m->it = NULL; m->n = 0; }
    gui_unlock();
}
static bool menu_bar(u64 h) { const Menu *m = menu_get(h); return m && m->n; }
static MItem *menu_slot(u64 h, int at) { // chỗ trống mới trong menu
    Menu *m = menu_get(h);
    if (!m) return NULL;
    if (m->n == m->cap) { const int cap = m->cap ? m->cap * 2 : 8; MItem *p = realloc(m->it, (size_t)cap * sizeof(*p)); if (!p) return NULL; m->it = p; m->cap = cap; }
    if (at < 0 || at > m->n) at = m->n;
    memmove(m->it + at + 1, m->it + at, (size_t)(m->n - at) * sizeof(*m->it));
    m->n++; m->w = 0;
    m->it[at] = (MItem){ 0 };
    return &m->it[at];
}
static void menu_add(u64 h, const char *text, u32 id, u32 state) { gui_lock(); MItem *k = menu_slot(h, -1); if (k) k->id = id, k->state = state, k->type = text ? 0 : 0x800, k->text = text ? a2wdup(text) : NULL; gui_unlock(); }
static MItem *menu_find(u64 h, u32 id, bool pos, Menu **in, int *at) { // tìm theo vị trí, hoặc theo lệnh trong cả các menu con
    Menu *m = menu_get(h);
    if (!m) return NULL;
    if (pos) { if (id >= (u32)m->n) return NULL; if (in) *in = m; if (at) *at = (int)id; return &m->it[id]; }
    for (int i = 0; i < m->n; i++) if (m->it[i].id == id && !m->it[i].sub) { if (in) *in = m; if (at) *at = i; return &m->it[i]; }
    for (int i = 0; i < m->n; i++) if (m->it[i].sub) { MItem *k = menu_find(m->it[i].sub, id, false, in, at); if (k) return k; }
    for (int i = 0; i < m->n; i++) if (m->it[i].id == id) { if (in) *in = m; if (at) *at = i; return &m->it[i]; }
    return NULL;
}

// ==== API trên bảng menu ====
API(user32_CreateMenu) { return menu_new(false); }
API(user32_CreatePopupMenu) { return menu_new(true); }
API(user32_DestroyMenu) { if (!menu_get(arg(c, 0))) { set_err(c, 1401); return 0; } menu_free(arg(c, 0)); return 1; }
API(user32_IsMenu) { return menu_get(arg(c, 0)) != NULL; }
API(user32_GetMenuItemCount) { gui_lock(); const Menu *m = menu_get(arg(c, 0)); const u64 r = m ? (u64)m->n : 0xffffffffu; gui_unlock(); if (r == 0xffffffffu) set_err(c, 1401); return r; }
API(user32_GetMenuItemID) { gui_lock(); const MItem *k = menu_find(arg(c, 0), U32(1), true, NULL, NULL); const u64 r = !k || k->sub ? 0xffffffffu : k->id; gui_unlock(); return r; }
API(user32_GetSubMenu) { gui_lock(); const MItem *k = menu_find(arg(c, 0), U32(1), true, NULL, NULL); const u64 r = k ? k->sub : 0; gui_unlock(); return r; }
static void item_set(MItem *k, u32 fl, u64 id, u64 data, bool wide) { // cờ MF_* kiểu cũ
    const u64 old = k->sub; u16 *was = k->text;
    k->type = fl & (0x800 | 0x100 | 0x20 | 0x40 | 0x4); k->state = fl & (1 | 2 | 8 | 0x80 | 0x1000);
    k->sub = fl & 0x10 ? id : 0; k->id = (u32)id; k->text = NULL; k->bmp = 0;
    if (fl & 0x100) k->data = data; else if (fl & 4) k->bmp = data; else if (!(fl & 0x800)) k->text = data ? text_arg(data, wide) : NULL;
    if (k->sub) { Menu *s = menu_get(k->sub); if (s) s->popup = true; }
    if (old && old != k->sub) menu_free(old);
    free(was);
}
static u64 menu_insert(Cpu *c, bool wide, bool append) { // AppendMenu(menu, cờ, id, dữ liệu), InsertMenu(menu, chỗ, cờ, id, dữ liệu)
    const u64 h = arg(c, 0); const u32 fl = append ? U32(1) : U32(2); int at = -1;
    gui_lock();
    if (!append && U32(1) != ~0u) { Menu *in = NULL; if (fl & 0x400) at = I32(1); else if (!menu_find(h, U32(1), false, &in, &at)) in = NULL, at = -1; if (in && in != menu_get(h)) for (int i = 0; i < menu_n; i++) if (menus[i] == in) { MItem *k = menu_slot(MENU_BASE + (u64)i * 16, at); if (k) item_set(k, fl, arg(c, 3), arg(c, 4), wide); gui_unlock(); return k != NULL; } }
    MItem *k = menu_slot(h, at);
    if (k) item_set(k, fl, arg(c, append ? 2 : 3), arg(c, append ? 3 : 4), wide);
    gui_unlock();
    if (!k) set_err(c, 1401);
    return k != NULL;
}
API(user32_AppendMenuA) { return menu_insert(c, false, true); }
API(user32_AppendMenuW) { return menu_insert(c, true, true); }
API(user32_InsertMenuA) { return menu_insert(c, false, false); }
API(user32_InsertMenuW) { return menu_insert(c, true, false); }
static u64 menu_modify(Cpu *c, bool wide) { Menu *in = NULL; gui_lock(); MItem *k = menu_find(arg(c, 0), U32(1), U32(2) & 0x400, &in, NULL); if (k) item_set(k, U32(2), arg(c, 3), arg(c, 4), wide), in->w = 0; gui_unlock(); return k != NULL; }
API(user32_ModifyMenuA) { return menu_modify(c, false); }
API(user32_ModifyMenuW) { return menu_modify(c, true); }
static u64 menu_drop(Cpu *c, bool deep) {
    Menu *in = NULL; int at = 0;
    gui_lock();
    MItem *k = menu_find(arg(c, 0), U32(1), U32(2) & 0x400, &in, &at);
    if (k) { item_free(k, deep); memmove(k, k + 1, (size_t)(--in->n - at) * sizeof(*k)); in->w = 0; }
    gui_unlock();
    if (!k) set_err(c, 1401);
    return k != NULL;
}
API(user32_DeleteMenu) { return menu_drop(c, true); }
API(user32_RemoveMenu) { return menu_drop(c, false); }
API(user32_GetMenuState) { gui_lock(); const MItem *k = menu_find(arg(c, 0), U32(1), U32(2) & 0x400, NULL, NULL); const Menu *s = k && k->sub ? menu_get(k->sub) : NULL; const u32 r = !k ? ~0u : ((k->type | k->state) & 0xffff & ~(s ? 0xff00u : 0)) | (s ? 0x10u | (u32)s->n << 8 : 0); gui_unlock(); return r; }
static u64 menu_string(Cpu *c, bool wide) { gui_lock(); const MItem *k = menu_find(arg(c, 0), U32(1), U32(4) & 0x400, NULL, NULL); u64 r = !k || !k->text ? 0 : !arg(c, 2) || !I32(3) ? (wide ? wlen(k->text) : w2a(k->text, -1, NULL, 0)) : text_give(k->text, arg(c, 2), I32(3), wide); gui_unlock(); return r; }
API(user32_GetMenuStringA) { return menu_string(c, false); }
API(user32_GetMenuStringW) { return menu_string(c, true); }
typedef struct { u32 size, mask, type, state, id, pad; u64 sub, on, off, data, text; u32 cch, pad2; u64 bmp; } MenuItemInfo;
_Static_assert(sizeof(MenuItemInfo) == 80, "MENUITEMINFO");
static void info_apply(MItem *k, const MenuItemInfo *i, bool wide) {
    const u32 m = i->mask;
    if (m & 0x100) k->type = (k->type & 4) | (i->type & ~4u);               // MIIM_FTYPE
    if (m & 0x10) { k->type = i->type; if (i->type & 4) k->bmp = i->text; } // MIIM_TYPE
    if (m & 1) k->state = i->state; else if (m & 0x10) {}
    if (m & 2) k->id = i->id;
    if (m & 4) { if (k->sub && k->sub != i->sub) menu_free(k->sub); k->sub = i->sub; Menu *s = menu_get(i->sub); if (s) s->popup = true; }
    if (m & 8) k->bmp_on = i->on, k->bmp_off = i->off;
    if (m & 0x20) k->data = i->data;
    if (m & 0x80 && i->size >= 80) k->bmp = i->bmp;
    if (m & 0x40 || (m & 0x10 && !(i->type & 0x904))) { free(k->text); k->text = i->text ? text_arg(i->text, wide) : NULL; }
}
static u64 item_info(Cpu *c, bool wide, int op) { // 0 đọc, 1 đặt, 2 thêm. (menu, mục, theo vị trí, *info)
    MenuItemInfo *i = P(MenuItemInfo, 3); Menu *in = NULL; int at = -1; u64 text = 0; u16 *copy = NULL; int cap = 0;
    if (!i) return 0;
    gui_lock();
    MItem *k = menu_find(arg(c, 0), U32(1), U32(2), &in, &at);
    if (op == 2) { u64 h = arg(c, 0); if (k && in != menu_get(h)) for (int j = 0; j < menu_n; j++) if (menus[j] == in) h = MENU_BASE + (u64)j * 16; k = menu_slot(h, k ? at : -1); if (k) in = menu_get(h); }
    if (k && op) info_apply(k, i, wide), in->w = 0;
    else if (k) {
        const u32 m = i->mask;
        if (m & 0x110) i->type = k->type;
        if (m & 1) i->state = k->state;
        if (m & 2) i->id = k->id;
        if (m & 4) i->sub = k->sub;
        if (m & 8) i->on = k->bmp_on, i->off = k->bmp_off;
        if (m & 0x20) i->data = k->data;
        if (m & 0x80 && i->size >= 80) i->bmp = k->bmp;
        if (m & 0x50 && !(k->type & 0x800)) { const u64 n = k->text ? (wide ? wlen(k->text) : w2a(k->text, -1, NULL, 0)) : 0; if (i->text && i->cch) text = i->text, cap = (int)i->cch, copy = wdup(k->text); i->cch = (u32)n; }
    }
    gui_unlock();
    if (copy) text_give(copy, text, cap, wide), free(copy);
    if (!k) set_err(c, 1456);
    return k != NULL;
}
API(user32_GetMenuItemInfoA) { return item_info(c, false, 0); }
API(user32_GetMenuItemInfoW) { return item_info(c, true, 0); }
API(user32_SetMenuItemInfoA) { return item_info(c, false, 1); }
API(user32_SetMenuItemInfoW) { return item_info(c, true, 1); }
API(user32_InsertMenuItemA) { return item_info(c, false, 2); }
API(user32_InsertMenuItemW) { return item_info(c, true, 2); }
static u32 item_state(u64 h, u32 id, u32 fl, u32 bits) { gui_lock(); MItem *k = menu_find(h, id, fl & 0x400, NULL, NULL); const u32 old = k ? k->state & bits : ~0u; if (k) k->state = (k->state & ~bits) | (fl & bits); gui_unlock(); return old; }
API(user32_CheckMenuItem) { return item_state(arg(c, 0), U32(1), U32(2), 8); }
API(user32_EnableMenuItem) { return item_state(arg(c, 0), U32(1), U32(2), 3); }
API(user32_HiliteMenuItem) { return item_state(arg(c, 1), U32(2), U32(3), 0x80) != ~0u; }
API(user32_CheckMenuRadioItem) { // (menu, đầu, cuối, chọn, cờ)
    bool hit = false;
    gui_lock();
    for (u32 i = U32(1); i <= U32(2) && i - U32(1) < 4096; i++) { MItem *k = menu_find(arg(c, 0), i, U32(4) & 0x400, NULL, NULL); if (!k) continue; if (i == U32(3)) k->type |= 0x200, k->state |= 8, hit = true; else k->state &= ~8u; }
    gui_unlock();
    return hit;
}
API(user32_SetMenuDefaultItem) { gui_lock(); Menu *m = menu_get(arg(c, 0)); for (int i = 0; m && i < m->n; i++) if (U32(2) ? (u32)i == U32(1) : m->it[i].id == U32(1)) m->it[i].state |= 0x1000; else m->it[i].state &= ~0x1000u; if (m) m->w = 0; gui_unlock(); return m != NULL; }
API(user32_GetMenuDefaultItem) { gui_lock(); const Menu *m = menu_get(arg(c, 0)); u32 r = ~0u; for (int i = 0; m && i < m->n; i++) if (m->it[i].state & 0x1000) r = U32(1) ? (u32)i : m->it[i].id; gui_unlock(); return r; }
API(user32_SetMenuItemBitmaps) { gui_lock(); MItem *k = menu_find(arg(c, 0), U32(1), U32(2) & 0x400, NULL, NULL); if (k) k->bmp_off = arg(c, 3), k->bmp_on = arg(c, 4); gui_unlock(); return k != NULL; }
API(user32_GetMenuCheckMarkDimensions) { return 15 | 15 << 16; }
API(user32_GetMenuInfo) { gui_lock(); const Menu *m = menu_get(arg(c, 0)); u32 *o = P(u32, 1); if (m && o) { if (o[1] & 0x10) o[2] = m->style; if (o[1] & 1) o[3] = (u32)m->max_h; if (o[1] & 8) memcpy(o + 8, &m->data, 8); } gui_unlock(); return m && o; }
API(user32_SetMenuInfo) { gui_lock(); Menu *m = menu_get(arg(c, 0)); const u32 *o = P(u32, 1); if (m && o) { if (o[1] & 0x10) m->style = o[2]; if (o[1] & 1) m->max_h = (int)o[3]; if (o[1] & 8) memcpy(&m->data, o + 8, 8); } gui_unlock(); return m && o; }
API(user32_SetMenuContextHelpId) { return menu_get(arg(c, 0)) != NULL; }
API(user32_GetMenuContextHelpId) { return 0; }

bool gui_command_off(u64 hwnd, u32 id) { // phím tắt của một mục đang mờ thì không chạy
    gui_lock(); const Win *w = win_get(hwnd); const MItem *k = w && w->menu && !(w->style & WS_CHILD) ? menu_find(w->menu, id, false, NULL, NULL) : NULL; const bool off = k && k->state & 3; gui_unlock();
    return off;
}

// ---- MENU và MENUEX trong tài nguyên ----
static u32 r16(const u8 *p) { u16 v; memcpy(&v, p, 2); return v; }
static u32 r32(const u8 *p) { u32 v; memcpy(&v, p, 4); return v; }
static const u8 *menu_parse(u64 h, const u8 *p, const u8 *end) { // bản cũ: cờ, lệnh (nếu không phải menu con), chữ
    while (p + 2 <= end) {
        const u32 fl = r16(p); u32 id = 0; u64 sub = 0;
        p += 2;
        if (!(fl & 0x10)) { if (p + 2 > end) return end; id = r16(p); p += 2; }
        const u16 *t = (const u16 *)(const void *)p; size_t n = 0;
        while (p + (n + 1) * 2 <= end && t[n]) n++;
        p += (n + 1) * 2;
        if (fl & 0x10) { sub = menu_new(true); p = menu_parse(sub, p, end); }
        MItem *k = menu_slot(h, -1);
        if (k) { k->state = fl & (3 | 8); k->type = fl & 0x60; k->id = id; k->sub = sub; if (n) k->text = wdup(t); else if (!sub) k->type |= 0x800; }
        if (fl & 0x80) break;
    }
    return p;
}
static const u8 *menu_parse_ex(u64 h, const u8 *base, const u8 *p, const u8 *end) { // MENUEX: loại, trạng thái, lệnh, cờ, chữ, căn 4
    for (;;) {
        p = base + ((p - base + 3) & ~3);
        if (p + 14 > end) return end;
        const u32 type = r32(p), state = r32(p + 4), id = r32(p + 8), fl = r16(p + 12); u64 sub = 0; const u16 *t = (const u16 *)(const void *)(p + 14); size_t n = 0;
        while (p + 14 + (n + 1) * 2 <= end && t[n]) n++;
        p += 14 + (n + 1) * 2;
        if (fl & 1) { p = base + ((p - base + 3) & ~3); sub = menu_new(true); p = menu_parse_ex(sub, base, p + 4, end); } // 4 byte số trợ giúp
        MItem *k = menu_slot(h, -1);
        if (k) k->type = type, k->state = state, k->id = id, k->sub = sub, k->text = n ? wdup(t) : NULL;
        if (fl & 0x80) return p;
    }
}
static u64 menu_from(const u8 *p, u32 n) {
    if (!p || n < 4) return 0;
    const u32 ver = r16(p), off = r16(p + 2); const u64 h = menu_new(false);
    gui_lock();
    if (ver == 0) menu_parse(h, p + 4 + off, p + n); else if (ver == 1) menu_parse_ex(h, p, p + 4 + off, p + n);
    gui_unlock();
    return h;
}
static u64 menu_load(u64 inst, u64 name, bool wide) { u32 n = 0; const u8 *p = gui_resource(inst, 4, name, wide, &n); return menu_from(p, n); }
API(user32_LoadMenuA) { const u64 m = menu_load(arg(c, 0), arg(c, 1), false); if (!m) set_err(c, 1814); return m; }
API(user32_LoadMenuW) { const u64 m = menu_load(arg(c, 0), arg(c, 1), true); if (!m) set_err(c, 1814); return m; }
API(user32_LoadMenuIndirectW) { return menu_from(P(u8, 0), 0x10000); }

// ==== vẽ ====
static u64 menu_font(bool heavy) { static u64 f[2]; if (!f[heavy]) f[heavy] = gdi_font_make("Segoe UI", -12, heavy ? 700 : 400, false); return f[heavy]; }
static int item_width(const MItem *k, int *tab) { // *tab: bề rộng phần phím tắt sau dấu tab
    if (!k->text) return 0;
    int n = 0; while (k->text[n] && k->text[n] != '\t') n++;
    u16 *t = malloc((size_t)(n + 1) * 2); int m = 0;
    for (int i = 0; t && i < n; i++) { if (k->text[i] == '&' && (i + 1 >= n || k->text[i + 1] != '&')) continue; if (k->text[i] == '&') i++; t[m++] = k->text[i]; }
    const int w = t ? gdi_measure(menu_font(k->state & 0x1000), t, m, NULL) : 0;
    if (k->text[n] && tab) *tab = gdi_measure(menu_font(false), k->text + n + 1, -1, NULL);
    free(t);
    return w;
}
static bool bmp_real(u64 b) { return b > 12 && b != ~0ull; } // 1..11: HBMMENU_*, -1: tự vẽ
static void measure_owner(u32 owner, MItem *k, int *w, int *h) { struct { u32 type, id, item, w, h, pad; u64 data; } m = { 1, 0, k->id, 0, 0, 0, k->data }; if (owner) send(owner, WM_MEASUREITEM, 0, &m); *w = (int)m.w; *h = (int)m.h; }
static void popup_layout(u64 h, u32 owner) { // tính khung từng mục trong menu bật lên
    Menu *m = menu_get(h);
    if (!m) return;
    const int th = gdi_font_info(menu_font(false)).height, row = MAX(th + 7, 22); int x = 0, y = MENU_PAD, wide = 0, tab = 0, start = 0, bottom = 0;
    for (int i = 0; i <= m->n; i++) {
        const bool brk = i < m->n && i && m->it[i].type & 0x60;
        if (i == m->n || brk) { // hết cột: mọi mục rộng bằng nhau
            const int W = 32 + wide + (tab ? 24 + tab : 0) + 28;
            for (int j = start; j < i; j++) m->it[j].box.l = x, m->it[j].box.r = x + W;
            x += W; bottom = MAX(bottom, y);
            if (i == m->n) break;
            y = MENU_PAD; wide = tab = 0; start = i;
        }
        MItem *k = &m->it[i]; int w, t = 0, hgt = row;
        if (k->type & 0x800) { k->box = (Rect){ 0, y, 0, y + SEP_H }; y += SEP_H; continue; }
        if (k->type & 0x100) { measure_owner(owner, k, &w, &hgt); m = menu_get(h); if (!m || i >= m->n) return; k = &m->it[i]; }
        else { w = item_width(k, &t); const Surf *s = k->type & 4 && bmp_real(k->bmp) ? surf_from_bitmap(k->bmp) : NULL; if (s) w = s->w, hgt = MAX(row, s->h + 4); }
        wide = MAX(wide, w); tab = MAX(tab, t);
        k->box = (Rect){ 0, y, 0, y + hgt }; y += hgt;
    }
    m->w = x; m->h = bottom + MENU_PAD;
}
static void popup_paint(u32 win, u64 h, int hot, u32 owner) {
    gui_lock();
    Menu *m = menu_get(h); const u64 dc = m ? gdi_window_dc(win, false, NULL) : 0; MItem *l = m ? malloc((size_t)(m->n + 1) * sizeof(*l)) : NULL; const int n = l ? m->n : 0, W = m ? m->w : 0, H = m ? m->h : 0;
    for (int i = 0; i < n; i++) l[i] = m->it[i], l[i].text = l[i].text ? wdup(l[i].text) : NULL;
    gui_unlock();
    if (!dc) { free(l); return; }
    gdi_fill_color(dc, (Rect){ 0, 0, W, H }, 0xf2f2f2);
    outline(dc, (Rect){ 0, 0, W, H }, 0xc8c8c8);
    for (int i = 0; i < n; i++) {
        MItem *k = &l[i]; const Rect r = { k->box.l + 3, k->box.t, k->box.r - 3, k->box.b }; const bool off = k->state & 3, on = i == hot; const u32 ink = off ? 0x808080 : 0;
        if (k->type & 0x800) { gdi_fill_color(dc, (Rect){ r.l + 28, (r.t + r.b) / 2, r.r - 2, (r.t + r.b) / 2 + 1 }, 0xd0d0d0); continue; }
        if (k->type & 0x100) { DrawItem d = { 1, 0, k->id, 1, (on ? 1u : 0) | (off ? 4u : 0) | (k->state & 8), 0, h, dc, r, k->data }; if (owner) send(owner, WM_DRAWITEM, 0, &d); continue; }
        if (on) gdi_fill_color(dc, r, off ? 0xe6e6e6 : 0xf7c991);
        const int cy = (r.t + r.b) / 2; const u64 mark = k->state & 8 ? k->bmp_on : k->bmp_off;
        if (bmp_real(mark)) gdi_blit_bitmap(dc, mark, (Rect){ r.l + 5, cy - 8, r.l + 21, cy + 8 });
        else if (k->state & 8) { if (k->type & 0x200) gdi_disc(dc, (Rect){ r.l + 10, cy - 3, r.l + 17, cy + 4 }, ink); else draw_check(dc, r.l + 9, cy - 1, ink); }
        else if (!(k->type & 4) && bmp_real(k->bmp)) gdi_draw_bitmap(dc, k->bmp, (Rect){ r.l + 5, cy - 8, r.l + 21, cy + 8 });
        if (k->type & 4 && bmp_real(k->bmp)) { gui_lock(); const Surf *s = surf_from_bitmap(k->bmp); const int w = s ? s->w : 0, hh = s ? s->h : 0; gui_unlock(); gdi_blit_bitmap(dc, k->bmp, (Rect){ r.l + 29, cy - hh / 2, r.l + 29 + w, cy - hh / 2 + hh }); }
        else if (k->text) {
            u16 *tab = k->text; while (*tab && *tab != '\t') tab++;
            const bool has = *tab; if (has) *tab++ = 0;
            gdi_select(dc, menu_font(k->state & 0x1000));
            gdi_label(dc, k->text, (Rect){ r.l + 29, r.t, r.r, r.b }, L_SINGLE | L_VCENTER, ink);
            gdi_select(dc, menu_font(false));
            if (has) gdi_label(dc, tab, (Rect){ r.l, r.t, r.r - 22, r.b }, L_SINGLE | L_VCENTER | L_RIGHT, ink);
        }
        if (k->sub) for (int j = 0; j < 4; j++) gdi_fill_color(dc, (Rect){ r.r - 13 + j, cy - 3 + j, r.r - 12 + j, cy + 4 - j }, ink);
    }
    for (int i = 0; i < n; i++) free(l[i].text);
    free(l);
    gdi_free_dc(dc);
}
static void bar_layout(u64 h, Rect r) { Menu *m = menu_get(h); int x = r.l; for (int i = 0; m && i < m->n; i++) { MItem *k = &m->it[i]; const int w = k->type & 0x800 ? 6 : item_width(k, NULL) + 14; k->box = (Rect){ x, r.t, x + w, r.b }; x += w; } }
static void menu_bar_paint(u32 h, u64 dc, Rect r) {
    gui_lock();
    const Win *w = win_get(h); const u64 mh = w ? w->menu : 0; bar_layout(mh, r); const Menu *m = menu_get(mh); struct { u16 *t; Rect r; u32 st; } l[64]; int n = 0;
    for (int i = 0; m && i < m->n && n < 64; i++) l[n].t = wdup(m->it[i].text), l[n].r = m->it[i].box, l[n++].st = m->it[i].state;
    gui_unlock();
    gdi_fill_color(dc, r, C_WHITE);
    gdi_select(dc, menu_font(false));
    for (int i = 0; i < n; i++) { if (l[i].st & 0x80) gdi_fill_color(dc, l[i].r, 0xf7e4cc), outline(dc, l[i].r, 0xffd199); gdi_label(dc, l[i].t, l[i].r, L_SINGLE | L_VCENTER | L_CENTER, l[i].st & 3 ? C_GRAY : 0); free(l[i].t); }
}
static void menu_bar_redraw(u32 h) { gui_lock(); const Win *w = win_get(h); const Rect r = w ? menu_box(w) : (Rect){ 0 }; gui_unlock(); if (rect_empty(r)) return; const u64 dc = gdi_window_dc(h, true, NULL); own_paint++; menu_bar_paint(h, dc, r); own_paint--; gdi_free_dc(dc); }
API(user32_DrawMenuBar) { const u32 h = U32(0); set_pos(h, 0, 0, 0, 0, 0, NOSIZE | NOMOVE | NOZORDER | NOACTIVATE | FRAMECHANGED); menu_bar_redraw(h); return win_get(h) != NULL; }

// ==== chọn mục: một vòng lặp cho cả thanh menu và mọi tầng bật lên ====
enum { DEPTH = 12 };
typedef struct { u64 menu; u32 win; int hot; } Level;
typedef struct {
    Level l[DEPTH]; int n; u32 owner, flags, bar; u64 bar_menu; int bar_hot; bool done, by_key; u32 result; u64 result_menu; int result_pos; Rect avoid; double open_at; int open_i;
} Track;
static __thread Track *tracking;
static void track_select(Track *t, u64 menu, int i) { // WM_MENUSELECT
    gui_lock(); const Menu *m = menu_get(menu); u32 id = 0, fl = 0xffff; if (m && i >= 0 && i < m->n) { const MItem *k = &m->it[i]; id = k->sub ? (u32)i : k->id; fl = 0x80 | (k->sub ? 0x10u : 0) | (k->state & 0xb) | (k->type & 0x900) | (t->by_key ? 0 : 0x8000); } gui_unlock();
    if (!(t->flags & 0x80)) send(t->owner, WM_MENUSELECT, (id & 0xffff) | (u64)(fl & 0xffff) << 16, fl == 0xffff ? 0 : menu);
}
static void track_hot(Track *t, int level, int i) {
    if (t->l[level].hot == i) return;
    t->l[level].hot = i;
    popup_paint(t->l[level].win, t->l[level].menu, i, t->owner);
    track_select(t, t->l[level].menu, i);
}
static void track_close(Track *t, int keep) { // đóng các tầng từ keep trở xuống
    while (t->n > keep) { Level *l = &t->l[--t->n]; const u32 win = l->win; l->win = 0; destroy_window(win); if (!(t->flags & 0x80)) send(t->owner, WM_UNINITMENUPOPUP, l->menu, 0); }
}
static bool track_open(Track *t, u64 menu, Pt at, Rect avoid, int pos, u32 align) { // avoid: không che chỗ này nếu có thể
    if (t->n >= DEPTH) return false;
    if (!(t->flags & 0x80)) { send(t->owner, WM_INITMENUPOPUP, menu, (u32)pos); if (t->done) return false; }
    popup_layout(menu, t->owner);
    gui_lock(); const Menu *m = menu_get(menu); const int W = m ? m->w : 0, H = m ? MIN(m->h, screen_h) : 0; gui_unlock();
    if (!m || !W || !m->n) return false;
    int x = at.x - (align & 8 ? W : align & 4 ? W / 2 : 0), y = at.y - (align & 0x20 ? H : align & 0x10 ? H / 2 : 0);
    if (x + W > screen_w) x = rect_empty(avoid) || avoid.l - W < 0 ? screen_w - W : avoid.l - W + 3;
    if (y + H > screen_h) y = !rect_empty(avoid) && t->bar && !t->n && avoid.t - H >= 0 ? avoid.t - H : rect_empty(avoid) && at.y - H >= 0 ? at.y - H : screen_h - H;
    x = MAX(x, 0); y = MAX(y, 0);
    u16 *cls = a2wdup("#32768"); u32 err = 0; const Make k = { .ex = EX_TOOL | EX_TOPMOST | EX_NOACTIVATE, .style = WS_POPUP, .cls = (u64)cls, .parent = t->owner, .x = x, .y = y, .cx = W, .cy = H, .wide = true }; const u32 win = make_window(&k, &err);
    free(cls);
    if (!win) return false;
    t->l[t->n++] = (Level){ menu, win, -1 };
    show_window(win, 8);
    popup_paint(win, menu, -1, t->owner);
    gui_lock(); Win *w = win_get(win); if (w) w->update.n = 0, w->first_draw = 0, w->q == queue() ? (void)(capture = win_get(t->l[0].win)) : (void)0; gui_unlock();
    return true;
}
static void track_open_sub(Track *t, int level) { // mở menu con của mục đang sáng
    Level *l = &t->l[level]; Rect wr, cr; u64 sub = 0; Rect box = { 0 };
    gui_lock(); const Menu *m = menu_get(l->menu); if (m && l->hot >= 0 && l->hot < m->n && !(m->it[l->hot].state & 3)) sub = m->it[l->hot].sub, box = m->it[l->hot].box; gui_unlock();
    if (level + 1 < t->n && t->l[level + 1].menu == sub) return;
    track_close(t, level + 1);
    if (!sub || !win_rects(l->win, &wr, &cr)) return;
    const Rect a = { wr.l, wr.t + box.t, wr.l + box.r, wr.t + box.b };
    track_open(t, sub, (Pt){ a.r - 3, a.t - MENU_PAD }, a, l->hot, 0);
}
static void track_bar(Track *t, int i, bool open) { // sáng một mục trên thanh menu
    Rect wr, cr, box = { 0 }; u64 sub = 0;
    if (t->bar_hot == i && !(open && !t->n)) return;
    track_close(t, 0);
    gui_lock();
    Menu *m = menu_get(t->bar_menu);
    if (m && t->bar_hot >= 0 && t->bar_hot < m->n) m->it[t->bar_hot].state &= ~0x80u;
    if (m && i >= 0 && i < m->n) m->it[i].state |= 0x80, sub = m->it[i].state & 3 ? 0 : m->it[i].sub, box = m->it[i].box;
    gui_unlock();
    t->bar_hot = i;
    menu_bar_redraw(t->bar);
    if (i >= 0) track_select(t, t->bar_menu, i);
    if (!open || !sub || !win_rects(t->bar, &wr, &cr)) return;
    const Rect a = rect_move(box, wr.l, wr.t);
    track_open(t, sub, (Pt){ a.l, a.b }, a, i, 0);
}
static void track_pick(Track *t, u64 menu, int i) { // chốt một mục
    gui_lock(); const Menu *m = menu_get(menu); const MItem *k = m && i >= 0 && i < m->n ? &m->it[i] : NULL; const bool ok = k && !(k->state & 3) && !(k->type & 0x800) && !k->sub; const u32 id = k ? k->id : 0; gui_unlock();
    if (!ok) return;
    t->done = true; t->result = id; t->result_menu = menu; t->result_pos = i;
}
static int track_hit(const Track *t, Pt p, int *level) { // mục dưới con trỏ, dò từ tầng trên cùng. -1: ngoài mọi tầng, -2: trong khung nhưng không trúng mục
    for (int i = t->n - 1; i >= 0; i--) {
        Rect wr, cr;
        if (!win_rects(t->l[i].win, &wr, &cr) || !rect_has(wr, p.x, p.y)) continue;
        *level = i;
        gui_lock(); const Menu *m = menu_get(t->l[i].menu); int r = -2; for (int k = 0; m && k < m->n; k++) if (rect_has(m->it[k].box, p.x - wr.l, p.y - wr.t)) r = k; gui_unlock();
        return r;
    }
    return -1;
}
static int bar_hit_item(const Track *t, Pt p) { Rect wr, cr; if (!t->bar || !win_rects(t->bar, &wr, &cr)) return -1; gui_lock(); const Menu *m = menu_get(t->bar_menu); int r = -1; for (int k = 0; m && k < m->n; k++) if (rect_has(m->it[k].box, p.x - wr.l, p.y - wr.t)) r = k; gui_unlock(); return r; }
static int menu_step(u64 menu, int from, int dir) { gui_lock(); const Menu *m = menu_get(menu); int r = -1; for (int k = 1; m && k <= m->n; k++) { const int i = ((from < 0 ? (dir > 0 ? -1 : m->n) : from) + dir * k + m->n * (k + 1)) % m->n; if (!(m->it[i].type & 0x800)) { r = i; break; } } gui_unlock(); return r; }
static u16 mnemonic(const u16 *s) { for (; s && *s; s++) if (*s == '&') { if (s[1] == '&') s++; else return wlow(s[1]); } return 0; }
static int menu_key(u64 menu, u16 ch, int from, bool *only) { gui_lock(); const Menu *m = menu_get(menu); int r = -1, count = 0; for (int k = 1; m && k <= m->n; k++) { const int i = (MAX(from, -1) + k) % m->n; const u16 q = mnemonic(m->it[i].text), first = m->it[i].text ? wlow(m->it[i].text[0]) : 0; if (q ? q == wlow(ch) : first == wlow(ch)) { if (r < 0) r = i; count++; } } gui_unlock(); if (only) *only = count == 1; return r; }
static void track_key(Track *t, u32 vk) {
    const int top = t->n - 1; t->by_key = true;
    if (vk == 0x1b || vk == 0x12 || vk == 0x79) { if (vk == 0x1b && top > 0) { track_close(t, top); return; } if (vk == 0x1b && t->bar && t->n) { track_close(t, 0); return; } t->done = true; return; }
    if (!t->n) { // chỉ có thanh menu đang sáng
        if (vk == 0x25 || vk == 0x27) track_bar(t, menu_step(t->bar_menu, t->bar_hot, vk == 0x27 ? 1 : -1), false);
        else if (vk == 0x28 || vk == 0x26 || vk == 0x0d) { const int i = t->bar_hot; track_bar(t, i, true); if (t->n) track_hot(t, 0, menu_step(t->l[0].menu, -1, 1)); else if (vk == 0x0d) track_pick(t, t->bar_menu, i); }
        return;
    }
    Level *l = &t->l[top];
    if (vk == 0x26 || vk == 0x28) track_hot(t, top, menu_step(l->menu, l->hot, vk == 0x28 ? 1 : -1));
    else if (vk == 0x24 || vk == 0x23) track_hot(t, top, menu_step(l->menu, -1, vk == 0x24 ? 1 : -1));
    else if (vk == 0x27) { const int n = t->n; track_open_sub(t, top); if (t->n > n) track_hot(t, t->n - 1, menu_step(t->l[t->n - 1].menu, -1, 1)); else if (t->bar) { track_bar(t, menu_step(t->bar_menu, t->bar_hot, 1), true); if (t->n) track_hot(t, 0, menu_step(t->l[0].menu, -1, 1)); } }
    else if (vk == 0x25) { if (top > 0) track_close(t, top); else if (t->bar) { track_bar(t, menu_step(t->bar_menu, t->bar_hot, -1), true); if (t->n) track_hot(t, 0, menu_step(t->l[0].menu, -1, 1)); } }
    else if (vk == 0x0d) { const int n = t->n; track_open_sub(t, top); if (t->n > n) track_hot(t, t->n - 1, menu_step(t->l[t->n - 1].menu, -1, 1)); else track_pick(t, l->menu, l->hot); }
}
static void track_char(Track *t, u16 ch) {
    const u64 menu = t->n ? t->l[t->n - 1].menu : t->bar_menu; bool only = false; const int i = menu_key(menu, ch, t->n ? t->l[t->n - 1].hot : t->bar_hot, &only);
    if (i < 0) { const u64 r = send(t->owner, WM_MENUCHAR, ch | (u64)(t->n ? 0x10 : 0) << 16, menu); if (r >> 16 == 1) t->done = true; else if (r >> 16 == 2) { if (t->n) track_hot(t, t->n - 1, (int)(r & 0xffff)), track_key(t, 0x0d); } return; }
    if (!t->n) { track_bar(t, i, true); if (t->n) track_hot(t, 0, menu_step(t->l[0].menu, -1, 1)); else track_pick(t, menu, i); return; }
    track_hot(t, t->n - 1, i);
    if (only) track_key(t, 0x0d);
}
static void track_run(Track *t, bool pressed) { // pressed: nút chuột đang giữ từ lúc mở
    Queue *q = queue(); Track *up = tracking; Pt last = cursor; bool moved = false;
    tracking = t; t->open_i = -1;
    gui_lock(); const u32 grab_h = t->n ? t->l[0].win : t->bar; capture = win_get(grab_h); gui_unlock();
    for (Msg m; !t->done;) {
        if (!win_get(t->owner)) break;
        if (!peek(q, &m, 0, 0, 0, true)) {
            if (t->open_i >= 0 && screen_ms() >= t->open_at) { const int lv = t->open_i; t->open_i = -1; if (lv < t->n) track_open_sub(t, lv); continue; }
            send(t->owner, WM_ENTERIDLE, 2, t->n ? t->l[t->n - 1].win : 0);
            sleep_q(q, t->open_i >= 0 ? MAX(t->open_at - screen_ms(), 1) : 200);
            continue;
        }
        if (m.message == WM_QUIT) { gui_lock(); q->quit = true; q->quit_code = (int)m.wp; gui_unlock(); break; }
        if (hook_call(H_MSGFILTER, 2, 0, (u64)&m)) continue;
        const bool down = m.message == WM_LBUTTONDOWN || m.message == WM_NCLBUTTONDOWN || m.message == WM_RBUTTONDOWN || m.message == WM_NCRBUTTONDOWN || m.message == WM_LBUTTONDBLCLK, up_ = m.message == WM_LBUTTONUP || m.message == WM_NCLBUTTONUP || m.message == WM_RBUTTONUP;
        if (m.message == WM_MOUSEMOVE || m.message == WM_NCMOUSEMOVE || down || up_) {
            int lv = 0; const int hit = track_hit(t, m.pt, &lv), on_bar = hit == -1 ? bar_hit_item(t, m.pt) : -1;
            t->by_key = false;
            if (abs(m.pt.x - last.x) + abs(m.pt.y - last.y) > 3) moved = true;
            if (hit >= 0) {
                if (t->l[lv].hot != hit) { track_hot(t, lv, hit); t->open_i = lv; t->open_at = screen_ms() + (down ? 0 : 250); }
                if (down || up_) { const int n = t->n; t->open_i = -1; track_open_sub(t, lv); if (up_ && t->n == n && !(pressed && !moved)) track_pick(t, t->l[lv].menu, hit); }
            } else if (on_bar >= 0) { if (down && on_bar == t->bar_hot && t->n) t->done = true; else if (down) track_bar(t, on_bar, true); else if (t->n && on_bar != t->bar_hot) track_bar(t, on_bar, true); if (up_ && !t->n) track_pick(t, t->bar_menu, on_bar); }
            else if (down) { t->done = true; if (hit == -1) { Win *w = NULL; gui_lock(); w = at_point(tops, m.pt.x, m.pt.y, true); const u32 wh = w ? w->h : 0; gui_unlock(); if (wh && wh != t->bar) { capture = NULL; ScreenEvent e = { .type = SE_BUTTON, .button = m.message == WM_RBUTTONDOWN || m.message == WM_NCRBUTTONDOWN, .down = true }; gui_lock(); input_event(&e); gui_unlock(); } } } // bấm ra ngoài: đóng menu, cú bấm vẫn tới nơi nó trỏ vào
            else if (hit == -1 && t->n && t->n - 1 == lv && !t->bar) track_hot(t, t->n - 1, -1);
            if (up_) pressed = false;
            last = m.pt;
            continue;
        }
        if (m.message == WM_KEYDOWN || m.message == WM_SYSKEYDOWN) {
            const u32 ch = state_char((int)m.wp & 255, q->keys); const bool letter = ch > ' ' && !(m.wp >= 0x21 && m.wp <= 0x28);
            if (letter) track_char(t, (u16)ch); else if (m.wp != 0x12 || !(m.lp >> 30 & 1)) track_key(t, (u32)m.wp);
            continue;
        }
        if (m.message == WM_KEYUP || m.message == WM_SYSKEYUP || m.message == WM_CHAR || m.message == WM_SYSCHAR) { if (m.message == WM_CHAR && m.wp > ' ') track_char(t, (u16)m.wp); continue; }
        pass_msg(&m);
    }
    tracking = up;
    gui_lock(); if (capture && (capture->h == grab_h || (capture->cls && capture->cls->native == menuwin_proc))) capture = NULL; gui_unlock();
    track_close(t, 0);
}
static void track_finish(Track *t) { // gửi lệnh đã chọn
    if (!(t->flags & 0x80)) send(t->owner, WM_MENUSELECT, 0xffff0000u, 0);
    if (!t->result_menu || t->flags & 0x100) return;
    gui_lock(); const Menu *m = menu_get(t->bar ? t->bar_menu : t->result_menu); const bool by_pos = m && m->style & 0x08000000; gui_unlock(); // MNS_NOTIFYBYPOS
    if (by_pos) gui_post(t->owner, WM_MENUCOMMAND, (u64)t->result_pos, t->result_menu); else gui_post(t->owner, WM_COMMAND, t->result & 0xffff, 0);
}
static u32 menu_popup(u64 menu, u32 flags, Pt at, u32 owner, const Rect *avoid) { // TrackPopupMenu. Trả về mục đã chọn nếu có TPM_RETURNCMD
    if (!menu_get(menu) || !win_get(owner) || tracking) return 0;
    Track t = { .owner = owner, .flags = flags, .bar_hot = -1 }; const bool held = async_keys[1] & 0x80 || async_keys[2] & 0x80;
    if (!(flags & 0x80)) { send(owner, WM_ENTERMENULOOP, 1, 0); send(owner, WM_SETCURSOR, owner, 1 | (u64)WM_MOUSEMOVE << 16); send(owner, WM_INITMENU, menu, 0); }
    if (track_open(&t, menu, at, avoid ? *avoid : (Rect){ 0 }, 0, flags)) track_run(&t, held);
    track_finish(&t);
    if (!(flags & 0x80)) send(owner, WM_EXITMENULOOP, 1, 0);
    return flags & 0x100 ? (t.result_menu ? t.result : 0) : 1;
}
API(user32_TrackPopupMenu) { return menu_popup(arg(c, 0), U32(1), (Pt){ I32(2), I32(3) }, U32(5), NULL); }
API(user32_TrackPopupMenuEx) { const u32 *p = P(u32, 5); return menu_popup(arg(c, 0), U32(1), (Pt){ I32(2), I32(3) }, U32(4), p ? (const Rect *)(const void *)(p + 1) : NULL); }
API(user32_EndMenu) { if (tracking) tracking->done = true; return tracking != NULL; }
static void menu_bar_track(u32 h, Pt at, u32 key) { // key: chữ gạch chân, 0 và at.x < 0: mở bằng Alt
    gui_lock(); const Win *w = win_get(h); const u64 menu = w ? w->menu : 0; const Rect r = w ? menu_box(w) : (Rect){ 0 }; bar_layout(menu, r); gui_unlock();
    if (rect_empty(r) || tracking) return;
    Track t = { .owner = h, .bar = h, .bar_menu = menu, .bar_hot = -1 }; const bool mouse = at.x >= 0 || at.y >= 0; const int hit = mouse ? bar_hit_item(&t, at) : key ? menu_key(menu, (u16)key, -1, NULL) : 0;
    if (hit < 0) return;
    send(h, WM_ENTERMENULOOP, 0, 0); send(h, WM_INITMENU, menu, 0);
    t.by_key = !mouse;
    track_bar(&t, hit, mouse || key);
    if (!mouse && t.n) track_hot(&t, 0, menu_step(t.l[0].menu, -1, 1));
    if (key && !t.n) track_pick(&t, menu, hit);
    track_run(&t, mouse);
    track_bar(&t, -1, false);
    track_finish(&t);
    send(h, WM_EXITMENULOOP, 0, 0);
}
static u64 menuwin_proc(u32 h, u32 msg, u64 wp, u64 lp, bool uni) {
    if (msg == WM_PAINT) { Paint ps; const u64 dc = begin_paint(h, &ps); for (int i = 0; tracking && i < tracking->n; i++) if (tracking->l[i].win == h) popup_paint(h, tracking->l[i].menu, tracking->l[i].hot, tracking->owner); if (dc) close_dc(dc); return 0; }
    if (msg == WM_ERASEBKGND) return 1;
    if (msg == WM_MOUSEACTIVATE) return 3;
    if (msg == 0x1e1) { for (int i = 0; tracking && i < tracking->n; i++) if (tracking->l[i].win == h) return tracking->l[i].menu; return 0; } // MN_GETHMENU
    return def_proc(h, msg, wp, lp, uni);
}

// ==== menu hệ thống ====
static u64 system_menu(u32 h) { // tạo lúc cần, giữ trong cửa sổ để chương trình sửa được
    gui_lock(); Win *w = win_get(h); u64 m = w ? w->sysmenu : 0; const u32 st = w ? w->style : 0; gui_unlock();
    if (!w || m) return m;
    m = menu_new(true);
    menu_add(m, "&Khôi phục", 0xf120, 0); menu_add(m, "&Di chuyển", 0xf010, 0); menu_add(m, "Đổi &cỡ", 0xf000, 0);
    if (st & (WS_MINIMIZEBOX | WS_MAXIMIZEBOX)) menu_add(m, "Th&u nhỏ", 0xf020, 0), menu_add(m, "&Phóng to", 0xf030, 0);
    menu_add(m, NULL, 0, 0); menu_add(m, "Đó&ng\tAlt+F4", 0xf060, 0x1000);
    gui_lock(); if ((w = win_get(h))) w->sysmenu = m; gui_unlock();
    return m;
}
API(user32_GetSystemMenu) { const u32 h = U32(0); if (U32(1)) { gui_lock(); Win *w = win_get(h); const u64 m = w ? w->sysmenu : 0; if (w) w->sysmenu = 0; gui_unlock(); menu_free(m); return 0; } return system_menu(h); }
static void system_menu_show(u32 h, Pt at) {
    const u64 m = system_menu(h); Rect wr, cr;
    if (!m || !win_rects(h, &wr, &cr)) return;
    gui_lock(); const Win *w = win_get(h); const u32 st = w ? w->style : 0; const bool sys = st & WS_SYSMENU; const Rect b = w ? win_border(w) : (Rect){ 0 }; gui_unlock();
    if (!sys) return;
    const bool big = st & WS_MAXIMIZE, small = st & WS_MINIMIZE;
    item_state(m, 0xf120, big || small ? 0 : 3, 3); item_state(m, 0xf010, big ? 3 : 0, 3); item_state(m, 0xf000, big || !(st & WS_THICKFRAME) ? 3 : 0, 3); item_state(m, 0xf020, st & WS_MINIMIZEBOX ? 0 : 3, 3); item_state(m, 0xf030, st & WS_MAXIMIZEBOX && !big ? 0 : 3, 3);
    if (at.x < 0) at = (Pt){ wr.l + b.l, wr.t + b.t - (menu_bar(win_get(h) ? win_get(h)->menu : 0) ? MENU_H : 0) };
    send(h, WM_INITMENU, m, 0);
    const u32 id = menu_popup(m, 0x100, at, h, NULL);
    if (id) gui_post(h, WM_SYSCOMMAND, id, pack(at.x, at.y));
}
API(user32_GetMenuItemRect) { // (hwnd, menu, mục, *khung màn hình)
    const u32 h = U32(0); Rect wr, cr, *o = P(Rect, 3), r = { 0 }; bool ok = false;
    gui_lock();
    const Win *w = win_get(h); const Menu *m = menu_get(arg(c, 1));
    if (w && m && w->menu == arg(c, 1)) bar_layout(w->menu, menu_box(w));
    if (m && U32(2) < (u32)m->n) r = m->it[U32(2)].box, ok = true;
    gui_unlock();
    if (!ok || !o) return 0;
    if (h && win_rects(h, &wr, &cr)) r = rect_move(r, wr.l, wr.t);
    *o = r;
    return 1;
}
API(user32_MenuItemFromPoint) { Rect wr, cr; const Pt p = { (i32)U32(2), (i32)(arg(c, 2) >> 32) }; int r = -1; if (win_rects(U32(0), &wr, &cr)) { gui_lock(); const Win *w = win_get(U32(0)); if (w && w->menu == arg(c, 1)) bar_layout(w->menu, menu_box(w)); const Menu *m = menu_get(arg(c, 1)); for (int k = 0; m && k < m->n; k++) if (rect_has(m->it[k].box, p.x - wr.l, p.y - wr.t)) r = k; gui_unlock(); } return (u32)r; }
#endif
