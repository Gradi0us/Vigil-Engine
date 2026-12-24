// Phần còn lại của user32 (màn hình, tài nguyên, bộ nhớ tạm, chữ), các DLL nhỏ quanh nó, winmm, xinput, và bảng api_gui.
#define GUI_INTERNAL
#include "screen.h"
#include <ctype.h>
#include <errno.h>
#include <time.h>

// ==== tên -> số từ 0xC000, dùng cho thông điệp và định dạng bộ nhớ tạm ====
static u16 *names[1024]; static int name_n;
static u64 name_id(u64 p, bool wide) {
    u16 *w = text_arg(p, wide); u64 r = 0;
    gui_lock();
    for (int i = 0; w && i < name_n && !r; i++) if (wsame(names[i], w)) r = 0xc000 + (u64)i;
    if (w && !r && name_n < 1024) { names[name_n++] = w; r = 0xc000 + (u64)name_n - 1; w = NULL; }
    gui_unlock();
    free(w);
    return r;
}
API(user32_RegisterWindowMessageW) { return name_id(arg(c, 0), true); }
API(user32_RegisterWindowMessageA) { return name_id(arg(c, 0), false); }
static u64 format_name(Cpu *c, bool wide) { u32 i = U32(0) - 0xc000; return i < (u32)name_n ? text_give(names[i], arg(c, 1), I32(2), wide) : 0; }
API(user32_GetClipboardFormatNameW) { return format_name(c, true); }
API(user32_GetClipboardFormatNameA) { return format_name(c, false); }

// ==== màn hình ====
static const u16 modes[][2] = { { 640, 480 }, { 800, 600 }, { 1024, 768 }, { 1280, 720 }, { 1280, 800 }, { 1280, 960 }, { 1366, 768 }, { 1600, 900 }, { 1920, 1080 } };
static int first_w, first_h; // cỡ gốc, trước mọi lần game đổi
static void first_mode(void) { screen_init(); if (!first_w) first_w = screen_w, first_h = screen_h; }
static void devmode(u8 *p, bool wide, int w, int h) { // DEVMODEA 156 byte, DEVMODEW 220 byte
    const size_t name = wide ? 64 : 32, tail = wide ? 168 : 104;
    u16 head[4] = { 0x401, 0x401, wide ? 220 : 156, 0 };
    u32 fields = 0x5c0000, v[5] = { 32, (u32)w, (u32)h, 0, 60 }; // bpp, rộng, cao, cờ, tần số
    memcpy(&head[3], p + name + 6, 2); // dmDriverExtra là của chương trình
    memset(p, 0, head[2]);
    memcpy(p + name, head, 8); memcpy(p + name + 8, &fields, 4); memcpy(p + tail, v, 20);
}
static u64 enum_settings(Cpu *c, bool wide) {
    const u32 i = U32(1), n = sizeof(modes) / sizeof(*modes); u8 *o = P(u8, 2);
    first_mode();
    if (!o) return 0;
    if (i == ~0u) devmode(o, wide, screen_w, screen_h);
    else if (i == ~1u || i == n) devmode(o, wide, first_w, first_h);
    else if (i < n) devmode(o, wide, modes[i][0], modes[i][1]);
    else return 0;
    return 1;
}
API(user32_EnumDisplaySettingsA) { return enum_settings(c, false); }
API(user32_EnumDisplaySettingsW) { return enum_settings(c, true); }
static u64 change_settings(const u8 *p, bool wide, u32 flags) {
    first_mode();
    i32 w = first_w, h = first_h;
    if (p) {
        const size_t name = wide ? 64 : 32, tail = wide ? 168 : 104;
        u32 f;
        memcpy(&f, p + name + 8, 4);
        if (f & 0x80000) memcpy(&w, p + tail + 4, 4);
        if (f & 0x100000) memcpy(&h, p + tail + 8, 4);
        if (w < 320 || h < 200 || w > 8192 || h > 8192) return (u32)-2; // DISP_CHANGE_BADMODE
    }
    if (!(flags & 2)) gui_set_mode(w, h); // CDS_TEST thì chỉ hỏi
    return 0;
}
API(user32_ChangeDisplaySettingsA) { return change_settings(P(u8, 0), false, U32(1)); }
API(user32_ChangeDisplaySettingsW) { return change_settings(P(u8, 0), true, U32(1)); }
API(user32_ChangeDisplaySettingsExA) { return change_settings(P(u8, 1), false, U32(3)); }
API(user32_ChangeDisplaySettingsExW) { return change_settings(P(u8, 1), true, U32(3)); }
static void put_ascii(u8 *o, const char *s, bool wide) { for (size_t i = 0; i <= strlen(s); i++) if (wide) o[i * 2] = (u8)s[i], o[i * 2 + 1] = 0; else o[i] = (u8)s[i]; }
static u64 enum_devices(Cpu *c, bool wide) { // DISPLAY_DEVICE
    u8 *o = P(u8, 2); const size_t k = wide ? 2 : 1; const u32 flags = 5; // đang dùng, màn hình chính
    if (U32(1) || !o) return 0;
    memset(o + 4, 0, 416 * k + 4);
    put_ascii(o + 4, arg(c, 0) ? "\\\\.\\DISPLAY1\\Monitor0" : "\\\\.\\DISPLAY1", wide);
    put_ascii(o + 4 + 32 * k, arg(c, 0) ? "Vigil Monitor" : "Vigil Display", wide);
    memcpy(o + 4 + 160 * k, &flags, 4);
    put_ascii(o + 8 + 160 * k, "PCI\\VEN_5647&DEV_0500", wide);
    return 1;
}
API(user32_EnumDisplayDevicesA) { return enum_devices(c, false); }
API(user32_EnumDisplayDevicesW) { return enum_devices(c, true); }
enum { MONITOR = 0x10002 };
API(user32_MonitorFromWindow) { screen_init(); return MONITOR; }
API(user32_MonitorFromPoint) { screen_init(); return U32(1) || rect_has((Rect){ 0, 0, screen_w, screen_h }, (i32)U32(0), (i32)(arg(c, 0) >> 32)) ? MONITOR : 0; }
static u64 monitor_info(Cpu *c, bool wide) {
    u32 *o = P(u32, 1), one = 1; const Rect r = { 0, 0, screen_w, screen_h };
    if (U32(0) != MONITOR || !o) { set_err(c, 1461); return 0; }
    memcpy(o + 1, &r, 16); memcpy(o + 5, &r, 16); memcpy(o + 9, &one, 4);
    if (o[0] >= (wide ? 104u : 72u)) put_ascii((u8 *)(o + 10), "\\\\.\\DISPLAY1", wide);
    return 1;
}
API(user32_GetMonitorInfoA) { return monitor_info(c, false); }
API(user32_GetMonitorInfoW) { return monitor_info(c, true); }
API(user32_EnumDisplayMonitors) { u64 dc = arg(c, 0), proc = arg(c, 2), lp = arg(c, 3); screen_init(); Rect r = { 0, 0, screen_w, screen_h }; return (u32)gcall(proc, 4, (u64)MONITOR, dc, (u64)&r, lp) != 0; }
API(user32_GetSystemMetrics) {
    screen_init();
    const int i = I32(0);
    switch (i) { case 0: case 16: case 78: return (u32)screen_w; case 1: case 79: return (u32)screen_h; case 17: return (u32)screen_h - 23; case 59: case 61: return (u32)screen_w + 16; case 60: case 62: return (u32)screen_h + 16; default: break; }
    static const u8 v[93] = { [2] = 17, 17, 23, 1, 1, 3, 3, 17, 17, 32, 32, 32, 32, 20, [19] = 1, 17, 17, [28] = 136, 39, 36, 22, 4, 4, 136, 39, 4, 4, 75, 75, [43] = 5, [45] = 2, 2, 160, 28, 16, 16, 23, 22, 22, 19, 19, [57] = 160, 28,
                              [63] = 3, [68] = 4, 4, [71] = 15, 15, [75] = 1, [80] = 1, 1, [91] = 1, 4 };
    return i >= 0 && i < 93 ? v[i] : 0;
}
API(user32_GetSysColor) { u32 i = U32(0); return i < 31 ? sys_color[i] : 0; }
API(user32_GetSysColorBrush) { return gdi_sys_brush(I32(0)); }
static u64 sys_params(Cpu *c, bool wide) {
    const u32 act = U32(0); u32 *o = P(u32, 2);
    screen_init();
    if (!o) return 1;
    switch (act) {
    case 0x30: { Rect r = { 0, 0, screen_w, screen_h }; memcpy(o, &r, 16); return 1; }        // vùng làm việc
    case 0x03: o[0] = 6; o[1] = 10; o[2] = 1; return 1;                                       // SPI_GETMOUSE
    case 0x70: *o = 10; return 1;                                                             // tốc độ chuột
    case 0x68: case 0x6c: *o = 3; return 1;                                                   // số dòng, số cột mỗi nấc bánh xe
    case 0x0a: *o = 31; return 1;                                                             // tốc độ lặp phím
    case 0x16: case 0x4a: case 0x100c: case 0x2010: *o = 1; return 1;                         // chờ lặp phím, làm mịn chữ
    case 0x32: case 0x34: case 0x3a: case 0x42: o[1] = 0; return 1;                           // phím dính, tương phản cao: tắt
    case 0x14: case 0x73: memset(o, 0, wide ? 2 : 1); return 1;
    case 0x1f: case 0x29: {                                                                   // phông của biểu tượng, NONCLIENTMETRICS
        const size_t lf = wide ? 92 : 60;
        u8 f[92] = { 0 }, *p = (u8 *)o;
        const i32 v[5] = { -12, 0, 0, 0, 400 }, a[5] = { 1, 17, 17, 36, 22 }, b[2] = { 22, 22 }, m[2] = { 19, 19 }, pad = 4; const u32 size = *o;
        memcpy(f, v, 20); f[27] = 0x22;
        put_ascii(f + 28, "Segoe UI", wide);
        if (act == 0x1f) { memcpy(p, f, lf); return 1; }
        p += 4; memcpy(p, a, 20); p += 20; memcpy(p, f, lf); p += lf; memcpy(p, b, 8); p += 8; memcpy(p, f, lf); p += lf; memcpy(p, m, 8); p += 8;
        for (int i = 0; i < 3; i++) memcpy(p, f, lf), p += lf;
        if (size >= 40 + 5 * lf + 4) memcpy(p, &pad, 4);
        return 1; }
    case 0x10: case 0x12: case 0x5f: case 0x72: case 0x1000: case 0x1002: case 0x1004: case 0x1008: case 0x100a: case 0x1024: case 0x1042: case 0x2000: *o = 0; return 1; // hiệu ứng, trình đọc màn hình: không có
    default: return 1; // lệnh đặt thì nhận mà không làm gì
    }
}
API(user32_SystemParametersInfoA) { return sys_params(c, false); }
API(user32_SystemParametersInfoW) { return sys_params(c, true); }

// ==== tài nguyên trong EXE: hình, chuỗi, phím tắt ====
static bool res_entry(const u8 *root, u32 dir, u64 key, bool any, u32 *next) { // key < 65536 là số, không thì là chuỗi UTF-16
    const u16 *h = (const u16 *)(const void *)(root + dir), *k = (const u16 *)key;
    const u32 *e = (const u32 *)(const void *)(root + dir + 16);
    for (int i = 0; i < h[6] + h[7]; i++, e += 2) {
        bool ok = any;
        if (!ok && e[0] >> 31 && key >= 0x10000) {
            const u16 *s = (const u16 *)(const void *)(root + (e[0] & 0x7fffffff));
            ok = wlen(k) == s[0];
            for (int j = 0; ok && j < s[0]; j++) ok = wlow(s[1 + j]) == wlow(k[j]);
        } else if (!ok) ok = key < 0x10000 && e[0] == (u32)key;
        if (ok) { *next = e[1]; return true; }
    }
    return false;
}
static const u8 *resource(u64 inst, u32 type, u64 name, u32 *size) {
    Module *m = inst ? module_at(inst & ~3ull) : main_module;
    u32 bytes = 0, at = 0;
    const u8 *root = m && !m->builtin ? pe_dir(m, 2, &bytes) : NULL;
    if (!root || !res_entry(root, 0, type, false, &at) || !res_entry(root, at & 0x7fffffff, name, false, &at) || (at >> 31 && !res_entry(root, at & 0x7fffffff, 0, true, &at))) return NULL;
    const u32 *d = (const u32 *)(const void *)(root + at);
    *size = d[1];
    return (const u8 *)(m->base + d[0]);
}
static u64 res_name(u64 p, bool wide, u16 **tmp) { // "#123" là số
    *tmp = p < 0x10000 ? NULL : text_arg(p, wide);
    if (!*tmp) return p;
    if ((*tmp)[0] != '#') return (u64)*tmp;
    u64 v = 0;
    for (u16 *s = *tmp + 1; *s >= '0' && *s <= '9'; s++) v = v * 10 + *s - '0';
    return v;
}
typedef struct { Surf *s; Pt hot; bool cursor; } Icon;
static Icon icons[4096]; static u32 icon_n;
enum { ICON_BASE = 0x40000 };
static u64 icon_add(Surf *s, Pt hot, bool cur) {
    if (!s) return 0;
    gui_lock();
    u32 k = 0;
    while (k < icon_n && icons[k].s) k++;
    if (k < 4096) { icons[k] = (Icon){ s, hot, cur }; icon_n = MAX(icon_n, k + 1); } else surf_unref(s);
    gui_unlock();
    return k < 4096 ? ICON_BASE + k * 4 : 0;
}
static Icon *icon_get(u64 h) { u32 k = ((u32)h - ICON_BASE) / 4; return h >= ICON_BASE && k < icon_n && icons[k].s ? &icons[k] : NULL; }
static u16 rd16(const u8 *p) { u16 v; memcpy(&v, p, 2); return v; }
static u32 rd32(const u8 *p) { u32 v; memcpy(&v, p, 4); return v; }
static u64 icon_bits(const u8 *p, u32 n, bool cur) { // biểu tượng nén PNG (cỡ 256) chưa đọc
    Pt hot = { 0, 0 };
    if (cur && n > 4) hot = (Pt){ rd16(p), rd16(p + 2) }, p += 4, n -= 4;
    return n > 40 && rd32(p) == 40 ? icon_add(surf_from_dib(p, n, true), hot, cur) : 0;
}
static u32 icon_pick(const u8 *g, u32 n, int want, bool cur) { // mục gần cỡ mong muốn nhất trong nhóm
    u32 best = 0; int score = 1 << 30;
    for (u32 i = 0; g && i < rd16(g + 4) && 6 + (i + 1) * 14 <= n; i++) {
        const u8 *e = g + 6 + i * 14;
        int w = cur ? rd16(e) : e[0] ? e[0] : 256, s = abs(w - want) * 64 - rd16(e + 6);
        if (w < 256 && s < score) score = s, best = rd16(e + 12);
    }
    return best;
}
static u64 icon_group(u64 inst, u64 name, int want, bool cur) {
    u32 n = 0;
    const u8 *g = resource(inst, cur ? 12 : 14, name, &n);
    u32 id = icon_pick(g, n, want, cur);
    const u8 *p = id ? resource(inst, cur ? 1 : 3, id, &n) : NULL;
    return p ? icon_bits(p, n, cur) : 0;
}
static u64 std_image(u64 id, bool cur) { return (cur ? STD_CURSOR : STD_ICON) + id; }
static u64 load_icon(Cpu *c, bool wide, bool cur) {
    u16 *t; u64 inst = arg(c, 0), n = res_name(arg(c, 1), wide, &t), h = inst ? icon_group(inst, n, 32, cur) : 0;
    free(t);
    return h ? h : std_image(!inst && n < 0x10000 ? n : 32512, cur); // thiếu hình thì dùng hình trơ, để chương trình đi tiếp
}
API(user32_LoadIconA) { return load_icon(c, false, false); }
API(user32_LoadIconW) { return load_icon(c, true, false); }
API(user32_LoadCursorA) { return load_icon(c, false, true); }
API(user32_LoadCursorW) { return load_icon(c, true, true); }
static u8 *read_file(u64 name, bool wide, size_t *n) {
    char path[4096]; u16 *w = text_arg(name, wide); char *a = w2adup(w);
    FILE *f = a && path_host(a, path, sizeof(path)) ? fopen(path, "rb") : NULL;
    u8 *b = NULL; long len = 0;
    free(w); free(a);
    *n = 0;
    if (!f) return NULL;
    if (!fseek(f, 0, SEEK_END)) len = ftell(f);
    rewind(f);
    if (len > 0 && len < 1 << 28 && (b = malloc((size_t)len))) *n = fread(b, 1, (size_t)len, f);
    fclose(f);
    return b;
}
static u64 load_image(Cpu *c, bool wide) { // (inst, tên, loại, cx, cy, cờ)
    const u64 inst = arg(c, 0), name = arg(c, 1); const u32 type = U32(2), fl = U32(5); const int cx = I32(3);
    u64 r = 0; size_t n; u16 *t; u32 len;
    if (fl & 0x10 && name >= 0x10000) { // LR_LOADFROMFILE
        u8 *b = read_file(name, wide, &n);
        if (b && !type && n > 54 && b[0] == 'B' && b[1] == 'M') r = gdi_bitmap_from_dib(memmove(b, b + 14, n - 14), n - 14); // dời về đầu cho đúng căn lề
        else if (b && type && n > 22 && rd32(b + 18) < n && rd32(b + 14) <= n - rd32(b + 18)) len = rd32(b + 14), r = icon_bits(memmove(b, b + rd32(b + 18), len), len, false);
        free(b);
        if (!r) set_err(c, 2);
        return r;
    }
    const u64 id = res_name(name, wide, &t);
    if (!type) { const u8 *p = resource(inst, 2, id, &len); if (p) r = gdi_bitmap_from_dib(p, len); }
    else if (!inst || (fl & 0x8000 && id >= 32512 && id < 32768)) r = id < 0x10000 ? std_image(id, type == 2) : 0;
    else r = icon_group(inst, id, cx ? cx : 32, type == 2);
    free(t);
    if (!r) set_err(c, 1814);
    return r;
}
API(user32_LoadImageA) { return load_image(c, false); }
API(user32_LoadImageW) { return load_image(c, true); }
static u64 load_bitmap(Cpu *c, bool wide) { u16 *t; u32 n; u64 id = res_name(arg(c, 1), wide, &t); const u8 *p = arg(c, 0) ? resource(arg(c, 0), 2, id, &n) : NULL; free(t); return p ? gdi_bitmap_from_dib(p, n) : 0; }
API(user32_LoadBitmapA) { return load_bitmap(c, false); }
API(user32_LoadBitmapW) { return load_bitmap(c, true); }
API(user32_CreateIconIndirect) { // ICONINFO: loại, điểm bấm, mặt nạ, màu
    const u8 *p = P(u8, 0);
    const bool cur = !rd32(p); const Pt hot = { (i32)rd32(p + 4), (i32)rd32(p + 8) };
    u64 hb[2];
    memcpy(hb, p + 16, 16);
    gui_lock();
    Surf *mask = surf_from_bitmap(hb[0]), *col = surf_from_bitmap(hb[1]), *base = col ? col : mask;
    Surf *o = base ? surf_new(base->w, col ? base->h : MAX(base->h / 2, 1)) : NULL, *m = mask && o ? surf_new(o->w, mask->h) : NULL;
    if (o) {
        const Surf *half = base; Surf low = *base;
        if (!col) low.h = o->h, low.top = base->top + (ptrdiff_t)o->h * base->pitch, half = &low; // chỉ có mặt nạ: nửa dưới là hình
        surf_stretch(o, (Rect){ 0, 0, o->w, o->h }, half, false);
        if (m) surf_stretch(m, (Rect){ 0, 0, m->w, m->h }, mask, false);
        u32 *q = (u32 *)(void *)o->top, any = 0; const u32 *k = m ? (const u32 *)(const void *)m->top : NULL;
        const size_t n = (size_t)o->w * (size_t)o->h;
        for (size_t i = 0; i < n; i++) any |= q[i] >> 24;
        for (size_t i = 0; i < n && !any; i++) q[i] = k && k[i] & 0xffffff ? 0 : q[i] | 0xff000000;
    }
    surf_unref(m);
    gui_unlock();
    return icon_add(o, hot, cur);
}
static u64 blank_icon(int w, int h, Pt hot, bool cur) { return icon_add(surf_new(MAX(w, 1), MAX(h, 1)), hot, cur); } // con trỏ đen trắng kiểu cũ: trong suốt
API(user32_CreateIcon) { return blank_icon(I32(1), I32(2), (Pt){ 0, 0 }, false); }
API(user32_CreateCursor) { return blank_icon(I32(3), I32(4), (Pt){ I32(1), I32(2) }, true); }
API(user32_CreateIconFromResourceEx) { return icon_bits(P(u8, 0), U32(1), !U32(2)); }
API(user32_LookupIconIdFromDirectoryEx) { return icon_pick(P(u8, 0), ~0u, I32(2) ? I32(2) : 32, !U32(1)); }
API(user32_LookupIconIdFromDirectory) { return icon_pick(P(u8, 0), ~0u, 32, !U32(1)); }
API(user32_CopyIcon) { Icon *i = icon_get(arg(c, 0)); return i ? icon_add(surf_ref(i->s), i->hot, i->cursor) : arg(c, 0); }
API(user32_CopyImage) {
    if (U32(1)) return user32_CopyIcon(c);
    Surf *s = surf_from_bitmap(arg(c, 0)), *o = s ? surf_new(I32(2) ? I32(2) : s->w, I32(3) ? I32(3) : s->h) : NULL;
    if (o) surf_stretch(o, (Rect){ 0, 0, o->w, o->h }, s, false);
    return o ? gdi_bitmap_of(o) : 0;
}
API(user32_DestroyIcon) { gui_lock(); Icon *i = icon_get(arg(c, 0)); if (i) { surf_unref(i->s); i->s = NULL; } gui_unlock(); return 1; }
API(user32_GetIconInfo) {
    const Icon *i = icon_get(arg(c, 0)); u8 *o = P(u8, 1);
    const int w = i ? i->s->w : 32, h = i ? i->s->h : 32; const u32 head[3] = { !(i && i->cursor), i ? (u32)i->hot.x : 0, i ? (u32)i->hot.y : 0 };
    Surf *m = surf_new(w, h), *k = surf_new(w, h);
    if (i && k) surf_stretch(k, (Rect){ 0, 0, w, h }, i->s, false);
    const u64 hb[2] = { gdi_bitmap_of(m), gdi_bitmap_of(k) };
    memset(o, 0, 32); memcpy(o, head, 12); memcpy(o + 16, hb, 16);
    return 1;
}
static u64 draw_icon(Cpu *c, int w, int h) { const Icon *i = icon_get(arg(c, 3)); const int x = I32(1), y = I32(2); if (i) gdi_draw_surf(arg(c, 0), i->s, (Rect){ x, y, x + (w ? w : i->s->w), y + (h ? h : i->s->h) }, true); return 1; }
API(user32_DrawIconEx) { return draw_icon(c, I32(4), I32(5)); }
API(user32_DrawIcon) { return draw_icon(c, 32, 32); }

static u64 load_string(Cpu *c, bool wide) { // 16 chuỗi một khối, mỗi chuỗi có độ dài đứng trước
    const u32 id = U32(1); const int cap = I32(3); u32 n;
    const u16 *p = (const u16 *)(const void *)resource(arg(c, 0), 6, (id >> 4) + 1, &n);
    if (!p) return 0;
    for (u32 i = 0; i < (id & 15); i++) p += *p + 1;
    if (!cap && wide) { *P(const u16 *, 2) = p + 1; return *p; }
    u16 *t = malloc((size_t)(*p + 1) * 2);
    if (!t) return 0;
    memcpy(t, p + 1, (size_t)*p * 2); t[*p] = 0;
    u64 r = text_give(t, arg(c, 2), cap, wide);
    free(t);
    return r;
}
API(user32_LoadStringA) { return load_string(c, false); }
API(user32_LoadStringW) { return load_string(c, true); }

static struct { const u8 *e; int n, step; } accels[64]; static int accel_n; // mỗi mục: cờ, phím, lệnh (u16); trong tài nguyên thêm 2 byte đệm
static u64 accel_add(const u8 *e, int n, int step) { if (!e || accel_n >= 64) return 0; accels[accel_n].e = e; accels[accel_n].n = n; accels[accel_n].step = step; return 0x70001 + (u64)accel_n++; }
static u64 load_accel(Cpu *c, bool wide) { u16 *t; u32 n = 0; u64 id = res_name(arg(c, 1), wide, &t); const u8 *p = resource(arg(c, 0), 9, id, &n); free(t); return accel_add(p, (int)(n / 8), 8); }
API(user32_LoadAcceleratorsA) { return load_accel(c, false); }
API(user32_LoadAcceleratorsW) { return load_accel(c, true); }
API(user32_CreateAcceleratorTableW) { int n = I32(1); u8 *b = n > 0 ? malloc((size_t)n * 6) : NULL; if (b) memcpy(b, P(u8, 0), (size_t)n * 6); u64 h = accel_add(b, n, 6); if (!h) free(b); return h; }
API(user32_TranslateAcceleratorW) {
    const u64 h = arg(c, 0); const u32 k = U32(1) - 0x70001; const u8 *m = P(u8, 2); const u32 msg = rd32(m + 8), key = rd32(m + 16);
    if (k >= (u32)accel_n || (msg != 0x100 && msg != 0x104 && msg != 0x102)) return 0;
    const u8 *s = gui_keys();
    for (int i = 0; i < accels[k].n; i++) {
        const u8 *e = accels[k].e + i * accels[k].step, f = e[0]; // cờ: 1 phím ảo, 4 Shift, 8 Ctrl, 16 Alt
        if (rd16(e + 2) != key || (f & 1) != (msg != 0x102)) continue;
        if (f & 1 && (!(f & 4) != !(s[0x10] & 0x80) || !(f & 8) != !(s[0x11] & 0x80) || !(f & 16) != !(s[0x12] & 0x80))) continue;
        gui_send(h, 0x111, rd16(e + 4) | 1u << 16, 0, true);
        return 1;
    }
    return 0;
}

// ==== bộ nhớ tạm, trong phạm vi tiến trình ====
static struct { u32 fmt; u64 h; } clip[32]; static int clip_n; static u32 clip_seq = 1;
static u16 *clip_str; // chữ do ô nhập liệu dựng sẵn chép ra
static bool text_format(u32 f) { return f == 1 || f == 7 || f == 13; }
static void clip_clear(void) { clip_n = 0; clip_seq++; free(clip_str); clip_str = NULL; }
void clip_put(const u16 *s, int n) { clip_clear(); clip_str = malloc((size_t)(n + 1) * 2); if (clip_str) memcpy(clip_str, s, (size_t)n * 2), clip_str[n] = 0; }
static u64 clip_get(u32 fmt) {
    u64 h = 0, from = 0; bool wide = false;
    gui_lock();
    for (int i = 0; i < clip_n; i++) { if (clip[i].fmt == fmt) h = clip[i].h; else if (text_format(fmt) && text_format(clip[i].fmt)) from = clip[i].h, wide = clip[i].fmt == 13; }
    u16 *s = !h && !from && text_format(fmt) && clip_str ? wdup(clip_str) : NULL;
    gui_unlock();
    if (h) return h;
    if (from) { u64 p = kcall("GlobalLock", 1, from); if (p) s = text_arg(p, wide); kcall("GlobalUnlock", 1, from); }
    if (!s) return 0;
    char *a = fmt == 13 ? NULL : w2adup(s);
    const void *src = a ? (void *)a : (void *)s; const u64 n = a ? strlen(a) + 1 : (wlen(s) + 1) * 2; // đổi giữa CF_TEXT và CF_UNICODETEXT như Windows
    u64 p = (h = kcall("GlobalAlloc", 2, (u64)2, n)) ? kcall("GlobalLock", 1, h) : 0;
    if (p) { memcpy((void *)p, src, n); kcall("GlobalUnlock", 1, h); }
    free(a); free(s);
    gui_lock();
    if (h && clip_n < 32) clip[clip_n].fmt = fmt, clip[clip_n++].h = h;
    gui_unlock();
    return h;
}
bool clip_text(u16 **out) { u64 h = clip_get(13), p = h ? kcall("GlobalLock", 1, h) : 0; *out = p ? wdup((u16 *)p) : NULL; if (p) kcall("GlobalUnlock", 1, h); return *out != NULL; }
API(user32_EmptyClipboard) { gui_lock(); clip_clear(); gui_unlock(); return 1; }
API(user32_SetClipboardData) { const u32 f = U32(0); int i = 0; gui_lock(); while (i < clip_n && clip[i].fmt != f) i++; if (i < 32) { clip[i].fmt = f; clip[i].h = arg(c, 1); clip_n = MAX(clip_n, i + 1); } clip_seq++; gui_unlock(); return arg(c, 1); }
API(user32_GetClipboardData) { return clip_get(U32(0)); }
API(user32_IsClipboardFormatAvailable) { const u32 f = U32(0); for (int i = 0; i < clip_n; i++) if (clip[i].fmt == f || (text_format(f) && text_format(clip[i].fmt))) return 1; return text_format(f) && clip_str; }
API(user32_CountClipboardFormats) { return clip_n ? (u64)clip_n : clip_str != NULL; }
API(user32_EnumClipboardFormats) { const u32 f = U32(0); int i = 0; if (f) while (i < clip_n && clip[i++].fmt != f) {} return i < clip_n ? clip[i].fmt : !f && clip_str ? 13 : 0; }
API(user32_GetClipboardSequenceNumber) { return clip_seq; }

// ==== chữ ====
static u64 change_case(u64 v, bool wide, bool up, i64 n) { // tham số nhỏ hơn 64K là một ký tự
    if (v < 0x10000 && n < 0) return wide ? (up ? wup((u16)v) : wlow((u16)v)) : (u64)(up ? toupper((int)v & 127) : tolower((int)v & 127)) | (v & 128);
    u16 *w = (u16 *)v; u8 *s = (u8 *)v;
    for (i64 i = 0; n < 0 ? (wide ? w[i] != 0 : s[i] != 0) : i < n; i++) {
        if (wide) w[i] = up ? wup(w[i]) : wlow(w[i]);
        else if (s[i] < 128) s[i] = (u8)(up ? toupper(s[i]) : tolower(s[i]));
    }
    return n < 0 ? v : (u64)n;
}
API(user32_CharUpperA) { return change_case(arg(c, 0), false, true, -1); }
API(user32_CharUpperW) { return change_case(arg(c, 0), true, true, -1); }
API(user32_CharLowerA) { return change_case(arg(c, 0), false, false, -1); }
API(user32_CharLowerW) { return change_case(arg(c, 0), true, false, -1); }
API(user32_CharUpperBuffA) { return change_case(arg(c, 0), false, true, U32(1)); }
API(user32_CharUpperBuffW) { return change_case(arg(c, 0), true, true, U32(1)); }
API(user32_CharLowerBuffA) { return change_case(arg(c, 0), false, false, U32(1)); }
API(user32_CharLowerBuffW) { return change_case(arg(c, 0), true, false, U32(1)); }
API(user32_CharNextW) { u16 *s = P(u16, 0); return (u64)(*s ? s + 1 : s); }
API(user32_CharPrevW) { u16 *a = P(u16, 0), *s = P(u16, 1); return (u64)(s > a ? s - 1 : a); }
static char *next_char(char *s) { if (*s) do s++; while ((*s & 0xc0) == 0x80); return s; } // bộ mã ANSI của engine là UTF-8
static char *prev_char(char *a, char *s) { if (s > a) do s--; while (s > a && (*s & 0xc0) == 0x80); return s; }
API(user32_CharNextA) { return (u64)next_char(P(char, 0)); }
API(user32_CharPrevA) { return (u64)prev_char(P(char, 0), P(char, 1)); }
API(user32_CharNextExA) { return (u64)next_char(P(char, 1)); }
API(user32_CharPrevExA) { return (u64)prev_char(P(char, 1), P(char, 2)); }
API(user32_CharToOemA) { const char *s = P(char, 0); memmove(P(char, 1), s, strlen(s) + 1); return 1; }
static bool letter(u16 k) { return wup(k) != wlow(k); }
API(user32_IsCharAlphaW) { return letter((u16)arg(c, 0)); }
API(user32_IsCharAlphaNumericW) { u16 k = (u16)arg(c, 0); return letter(k) || (k >= '0' && k <= '9'); }
API(user32_IsCharUpperW) { u16 k = (u16)arg(c, 0); return wlow(k) != k; }
API(user32_IsCharLowerW) { u16 k = (u16)arg(c, 0); return wup(k) != k; }
API(user32_IsCharAlphaA) { return isalpha((int)arg(c, 0) & 127) != 0; }
API(user32_IsCharAlphaNumericA) { return isalnum((int)arg(c, 0) & 127) != 0; }

// wsprintf: tối đa 1024 ký tự, không có số thực
static int format(u16 *o, const u16 *f, const u64 *a, bool wide) {
    int n = 0;
#define PUT(ch) do { if (n < 1023) o[n++] = (u16)(ch); } while (0)
    for (; *f; f++) {
        if (*f != '%') { PUT(*f); continue; }
        if (*++f == '%') { PUT('%'); continue; }
        bool left = false, alt = false, zero = false, big = false; int width = 0, prec = -1, kind = 0;
        for (;; f++) { if (*f == '-') left = true; else if (*f == '#') alt = true; else if (*f == '0') zero = true; else break; }
        if (*f == '*') width = (int)*a++, f++; else while (*f >= '0' && *f <= '9') width = width * 10 + *f++ - '0';
        if (*f == '.') { prec = 0; if (*++f == '*') prec = (int)*a++, f++; else while (*f >= '0' && *f <= '9') prec = prec * 10 + *f++ - '0'; }
        if (*f == 'l') { kind = 1; if (*++f == 'l') big = true, f++; }
        else if (*f == 'h') kind = -1, f++;
        else if (*f == 'I') { if (f[1] == '6') big = true, f += 3; else if (f[1] == '3') f += 3; else big = true, f++; }
        char num[72] = ""; u16 tmp[72], *heap = NULL; const u16 *s = tmp; int len = 0;
        if (!*f) break;
        if (*f == 's' || *f == 'S') { // S: ngược với bộ mã của hàm; %hs, %ls nói rõ
            const u64 p = *a++; const bool w = kind ? kind > 0 : (*f == 's') == wide;
            s = heap = p ? text_arg(p, w) : a2wdup("(null)");
            while (s && s[len] && (prec < 0 || len < prec)) len++;
            zero = false;
        } else if (*f == 'c' || *f == 'C') { tmp[0] = (u16)*a++; len = 1; zero = false; }
        else {
            u64 v = *a++; const int digits = MIN(MAX(*f == 'p' ? 16 : prec, 1), 60); const char *pre = alt && *f == 'x' ? "0x" : alt && *f == 'X' ? "0X" : "";
            if (*f == 'd' || *f == 'i') { const i64 k = big ? (i64)v : (i32)v; len = snprintf(num, sizeof(num), "%s%0*llu", k < 0 ? "-" : "", digits, (unsigned long long)(k < 0 ? 0 - (u64)k : (u64)k)); }
            else {
                if (!big && *f != 'p') v = (u32)v;
                len = *f == 'x' ? snprintf(num, sizeof(num), "%s%0*llx", pre, digits, (unsigned long long)v) : *f == 'X' || *f == 'p' ? snprintf(num, sizeof(num), "%s%0*llX", pre, digits, (unsigned long long)v) : snprintf(num, sizeof(num), "%0*llu", digits, (unsigned long long)v);
            }
            for (int i = 0; i < len; i++) tmp[i] = (u8)num[i];
        }
        int i = 0;
        if (!left && zero && len && s[0] == '-') { PUT('-'); i++; }
        if (!left) for (int k = len; k < width; k++) PUT(zero ? '0' : ' ');
        for (; i < len; i++) PUT(s[i]);
        if (left) for (int k = len; k < width; k++) PUT(' ');
        free(heap);
    }
#undef PUT
    o[n] = 0;
    return n;
}
static u64 print_to(u64 out, u64 fmt, const u64 *a, bool wide) {
    u16 o[1024], *f = text_arg(fmt, wide);
    if (!f) return 0;
    format(o, f, a, wide);
    free(f);
    return text_give(o, out, 1024, wide);
}
API(user32_wsprintfW) { u64 *a = arg_list(c, 2); return print_to(arg(c, 0), arg(c, 1), a, true); }
API(user32_wsprintfA) { u64 *a = arg_list(c, 2); return print_to(arg(c, 0), arg(c, 1), a, false); }
API(user32_wvsprintfW) { return print_to(arg(c, 0), arg(c, 1), P(u64, 2), true); }
API(user32_wvsprintfA) { return print_to(arg(c, 0), arg(c, 1), P(u64, 2), false); }

static u64 message_box(u64 text, u64 title, u32 type, bool wide) { // chưa có hộp thoại thật: in ra và chọn câu trả lời giúp chương trình đi tiếp
    u16 *w = text_arg(text, wide), *t = text_arg(title, wide); char *a = w2adup(w), *b = w2adup(t);
    fprintf(stderr, "vigil: hộp thoại [%s] %s\n", b ? b : "", a ? a : "");
    free(w); free(t); free(a); free(b);
    static const u8 answer[8] = { 1, 1, 5, 6, 6, 2, 11, 1 }; // OK, OK, Bỏ qua, Có, Có, Hủy, Tiếp tục
    return answer[type & 7];
}
API(user32_MessageBoxA) { return message_box(arg(c, 1), arg(c, 2), U32(3), false); }
API(user32_MessageBoxW) { return message_box(arg(c, 1), arg(c, 2), U32(3), true); }
static u64 box_indirect(const u8 *p, bool wide) { u64 v[2]; memcpy(v, p + 24, 16); return message_box(v[0], v[1], rd32(p + 40), wide); } // MSGBOXPARAMS
API(user32_MessageBoxIndirectA) { return box_indirect(P(u8, 0), false); }
API(user32_MessageBoxIndirectW) { return box_indirect(P(u8, 0), true); }

// ==== hình chữ nhật ====
static u64 rect_out(Rect *o, Rect r) { bool e = rect_empty(r); *o = e ? (Rect){ 0 } : r; return !e; }
API(user32_SetRect) { *P(Rect, 0) = (Rect){ I32(1), I32(2), I32(3), I32(4) }; return 1; }
API(user32_SetRectEmpty) { *P(Rect, 0) = (Rect){ 0 }; return 1; }
API(user32_CopyRect) { *P(Rect, 0) = *P(Rect, 1); return 1; }
API(user32_OffsetRect) { *P(Rect, 0) = rect_move(*P(Rect, 0), I32(1), I32(2)); return 1; }
API(user32_InflateRect) { Rect r = *P(Rect, 0); int x = I32(1), y = I32(2); *P(Rect, 0) = (Rect){ r.l - x, r.t - y, r.r + x, r.b + y }; return 1; }
API(user32_IntersectRect) { return rect_out(P(Rect, 0), rect_and(*P(Rect, 1), *P(Rect, 2))); }
API(user32_UnionRect) { return rect_out(P(Rect, 0), rect_or(*P(Rect, 1), *P(Rect, 2))); }
API(user32_SubtractRect) { // chỉ cắt khi phần còn lại vẫn là hình chữ nhật
    Rect a = *P(Rect, 1); const Rect x = rect_and(a, *P(Rect, 2));
    if (!rect_empty(x)) {
        if (x.t == a.t && x.b == a.b) { if (x.l == a.l) a.l = x.r; else if (x.r == a.r) a.r = x.l; }
        else if (x.l == a.l && x.r == a.r) { if (x.t == a.t) a.t = x.b; else if (x.b == a.b) a.b = x.t; }
    }
    return rect_out(P(Rect, 0), a);
}
API(user32_PtInRect) { const Rect *r = P(Rect, 0); return r && rect_has(*r, (i32)U32(1), (i32)(arg(c, 1) >> 32)); }
API(user32_IsRectEmpty) { return rect_empty(*P(Rect, 0)); }
API(user32_EqualRect) { return memcmp(P(Rect, 0), P(Rect, 1), 16) == 0; }

// ==== DPI, bàn phím, phiên làm việc ====
API(user32_AdjustWindowRectExForDpi) { extern u64 user32_AdjustWindowRectEx(Cpu *); return user32_AdjustWindowRectEx(c); }
API(user32_SystemParametersInfoForDpi) { return sys_params(c, true); }
API(user32_GetKeyboardLayoutList) { if (I32(0) > 0 && P(u64, 1)) *P(u64, 1) = 0x04090409; return 1; }
API(user32_GetKeyboardLayoutNameA) { put_ascii(P(u8, 0), "00000409", false); return 1; }
API(user32_GetKeyboardLayoutNameW) { put_ascii(P(u8, 0), "00000409", true); return 1; }
API(user32_GetKeyboardType) { return U32(0) == 0 ? 4 : U32(0) == 2 ? 12 : 0; }
API(user32_GetRawInputBuffer) { if (P(u32, 1)) *P(u32, 1) = 0; return 0; }
API(user32_GetRawInputDeviceList) { // RAWINPUTDEVICELIST: handle, loại
    u32 *n = P(u32, 1); u64 *o = P(u64, 0);
    if (!o || *n < 2) { if (o) set_err(c, 122); *n = 2; return o ? ~0u : 0; }
    o[0] = 0x10001; o[1] = 0; o[2] = 0x10003; o[3] = 1;
    return 2;
}
static u64 raw_info(Cpu *c, bool wide) { // (thiết bị, lệnh, *ra, *cỡ)
    const bool kb = U32(0) == 0x10003; const u32 cmd = U32(1); u32 *size = P(u32, 3); u8 *o = P(u8, 2);
    const char *s = kb ? "\\\\?\\HID#VIGIL&KEYBOARD" : "\\\\?\\HID#VIGIL&MOUSE";
    const u32 v[8] = { 32, kb, kb ? 4 : 2, kb ? 0 : 5, kb, kb ? 12 : 0, 3, 104 }, need = cmd == 0x20000007 ? (u32)strlen(s) + 1 : 32;
    if (cmd != 0x20000007 && cmd != 0x2000000b) return ~0u;
    if (!o || *size < need) { *size = need; return o ? ~0u : 0; }
    if (cmd == 0x20000007) put_ascii(o, s, wide); else memcpy(o, v, 32);
    return need;
}
API(user32_GetRawInputDeviceInfoA) { return raw_info(c, false); }
API(user32_GetRawInputDeviceInfoW) { return raw_info(c, true); }
static u64 object_info(Cpu *c, bool wide) { // tên của desktop hay window station; UOI_FLAGS: phiên có người dùng
    const u32 k = U32(1), cap = U32(3); u32 *need = P(u32, 4), n = 0; u8 b[24] = { 0 };
    if (k == 1) b[8] = 1, n = 12; else if (k == 2) put_ascii(b, U32(0) == 0x80 ? "WinSta0" : "Default", wide), n = wide ? 16 : 8;
    if (need) *need = n;
    if (!n || cap < n || !P(u8, 2)) { set_err(c, 122); return 0; }
    memcpy(P(u8, 2), b, n);
    return 1;
}
API(user32_GetUserObjectInformationA) { return object_info(c, false); }
API(user32_GetUserObjectInformationW) { return object_info(c, true); }
static Pt caret;
API(user32_SetCaretPos) { caret = (Pt){ I32(0), I32(1) }; return 1; }
API(user32_GetCaretPos) { *P(Pt, 0) = caret; return 1; }

// ==== các DLL nhỏ ====
API(shcore_GetProcessDpiAwareness) { if (P(u32, 1)) *P(u32, 1) = 2; return 0; }
API(shcore_GetDpiForMonitor) { *P(u32, 2) = 96; *P(u32, 3) = 96; return 0; }
API(shcore_GetScaleFactorForMonitor) { *P(u32, 1) = 100; return 0; }
API(dwmapi_DwmIsCompositionEnabled) { *P(u32, 0) = 1; return 0; }
API(dwmapi_DwmFlush) { // chờ một nhịp màn hình, vì có chương trình dùng nó làm vsync
    win_flush(true);
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    const u64 frame = 16666667, at = ((u64)t.tv_sec * 1000000000u + (u64)t.tv_nsec) / frame * frame + frame;
    t = (struct timespec){ (time_t)(at / 1000000000u), (long)(at % 1000000000u) };
    clock_nanosleep(CLOCK_MONOTONIC, TIMER_ABSTIME, &t, NULL);
    return 0;
}
API(dwmapi_DwmGetWindowAttribute) { // DWMWA_EXTENDED_FRAME_BOUNDS, DWMWA_CLOAKED
    const u32 k = U32(1); Rect w, client;
    if (k == 9 && U32(3) >= 16 && win_rects(arg(c, 0), &w, &client)) { *P(Rect, 2) = w; return 0; }
    if (P(u8, 2)) memset(P(u8, 2), 0, U32(3));
    return k == 14 || k == 1 ? 0 : 0x80070057u;
}
API(dwmapi_DwmGetColorizationColor) { *P(u32, 0) = 0xff225a3d; if (P(u32, 1)) *P(u32, 1) = 1; return 0; }

// ==== winmm: giờ ====
API(winmm_timeGetTime) { return (u32)(u64)screen_ms(); }
API(winmm_timeGetSystemTime) { u32 *o = P(u32, 0); o[0] = 1; o[1] = (u32)(u64)screen_ms(); return 0; }
API(winmm_timeGetDevCaps) { u32 *o = P(u32, 0); if (!o) return 97; o[0] = 1; o[1] = 1000000; return 0; }

static pthread_mutex_t mm_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t mm_cv, mm_idle;
static void mm_init_once(void) {
    pthread_condattr_t a;
    pthread_condattr_init(&a);
    pthread_condattr_setclock(&a, CLOCK_MONOTONIC);
    pthread_cond_init(&mm_cv, &a);
    pthread_cond_init(&mm_idle, &a);
}
static void mm_init(void) { static pthread_once_t once = PTHREAD_ONCE_INIT; pthread_once(&once, mm_init_once); }
static void mm_wait(pthread_cond_t *cv, double until) { // giữ mm_lock
    if (until > 1e17) { pthread_cond_wait(cv, &mm_lock); return; }
    const u64 ns = (u64)(until * 1e6);
    const struct timespec t = { (time_t)(ns / 1000000000u), (long)(ns % 1000000000u) };
    pthread_cond_timedwait(cv, &mm_lock, &t);
}

typedef struct { u32 id, period, flags; u64 proc, user; double due; } Event; // timeSetEvent; một luồng lo tất cả
static Event events[64]; static u32 event_ids, event_running; static bool event_thread;
static void event_loop(void *p) {
    (void)p;
    pthread_mutex_lock(&mm_lock);
    for (;;) {
        double now = screen_ms(), next = 1e18;
        Event *e = NULL;
        for (int i = 0; i < 64; i++) if (events[i].id && events[i].due < next) next = events[i].due, e = &events[i];
        if (!e || next > now) { mm_wait(&mm_cv, next); continue; }
        const Event k = *e;
        if (k.flags & 1) e->due = k.due + k.period > now - 100 ? k.due + k.period : now + k.period; else e->id = 0;
        event_running = k.id;
        pthread_mutex_unlock(&mm_lock);
        if (k.flags & 0x10) kcall("SetEvent", 1, k.proc);
        else if (k.flags & 0x20) kcall("PulseEvent", 1, k.proc);
        else gcall(k.proc, 5, (u64)k.id, (u64)0, k.user, (u64)0, (u64)0);
        pthread_mutex_lock(&mm_lock);
        event_running = 0;
        pthread_cond_broadcast(&mm_idle);
    }
}
API(winmm_timeSetEvent) { // (chậm, độ phân giải, hàm hoặc event, dữ liệu, cờ)
    mm_init();
    const u32 delay = MAX(U32(0), 1u), flags = U32(4); const u64 proc = arg(c, 2), user = arg(c, 3);
    u32 id = 0;
    pthread_mutex_lock(&mm_lock);
    const bool start = !event_thread;
    event_thread = true;
    for (int i = 0; i < 64 && !id && proc; i++) if (!events[i].id) { events[i] = (Event){ id = ++event_ids, delay, flags, proc, user, screen_ms() + delay }; break; }
    pthread_cond_signal(&mm_cv);
    pthread_mutex_unlock(&mm_lock);
    if (start && !thread_start_host(event_loop, NULL)) { pthread_mutex_lock(&mm_lock); event_thread = false; memset(events, 0, sizeof(events)); id = 0; pthread_mutex_unlock(&mm_lock); }
    return id;
}
API(winmm_timeKillEvent) {
    const u32 id = U32(0); bool hit = false;
    pthread_mutex_lock(&mm_lock);
    for (int i = 0; i < 64; i++) if (id && events[i].id == id) { hit = true; if (events[i].flags & 0x100 && event_running == id) mm_wait(&mm_idle, screen_ms() + 100); events[i].id = 0; } // TIME_KILL_SYNCHRONOUS
    pthread_mutex_unlock(&mm_lock);
    return hit ? 0 : 97;
}

// ==== winmm: sóng âm ====
typedef struct WaveHdr { u64 data; u32 bytes, recorded; u64 user; u32 flags, loops; struct WaveHdr *next; u64 reserved; } WaveHdr; // WAVEHDR
_Static_assert(sizeof(WaveHdr) == 48, "WAVEHDR");
enum { WHDR_DONE = 1, WHDR_PREPARED = 2, WHDR_INQUEUE = 16 };
typedef struct {
    bool used, paused, closing, reset, resume; u32 hz, channels, bits, align, rate, flags, volume; u64 callback, inst;
    WaveHdr *head, *tail; double left, until; u64 played; // left: mili giây còn lại của khối đang phát, until: lúc nó xong
    pthread_cond_t cv;
} Wave;
static Wave waves[16];
enum { WAVE_BASE = 0x80001 };
static Wave *wave_get(u64 h) { u32 i = (u32)h - WAVE_BASE; return i < 16 && waves[i].used && !waves[i].closing ? &waves[i] : NULL; }
static void wave_tell(Wave *w, u32 msg, u64 hdr) { // không giữ mm_lock
    const u64 h = WAVE_BASE + (u64)(w - waves);
    switch (w->flags & 0x70000) {
    case 0x10000: gui_post(w->callback, msg, h, hdr); break;                                  // CALLBACK_WINDOW
    case 0x20000: gui_post_thread((u32)w->callback, msg, h, hdr); break;                      // CALLBACK_THREAD
    case 0x30000: gcall(w->callback, 5, h, (u64)msg, w->inst, hdr, (u64)0); break;            // CALLBACK_FUNCTION
    case 0x50000: kcall("SetEvent", 1, w->callback); break;                                   // CALLBACK_EVENT
    default: break;
    }
}
static double block_ms(const Wave *w, const WaveHdr *p) { return w->rate ? p->bytes * 1000. / w->rate : 0; }
static void wave_loop(void *arg) { // trả khối đúng lúc âm thanh thật sẽ phát xong nó
    Wave *w = arg;
    double at = 0;
    pthread_mutex_lock(&mm_lock);
    while (!w->closing || w->head) {
        if (!w->head || (w->paused && !w->reset && !w->closing)) { at = 0; mm_wait(&w->cv, 1e18); continue; }
        WaveHdr *p = w->head;
        if (!at) { at = screen_ms(); if (!w->resume) w->left = block_ms(w, p); w->resume = false; }
        const double end = w->until = at + w->left;
        if (!w->reset && !w->closing && screen_ms() < end) { mm_wait(&w->cv, end); if (w->paused) w->left = MAX(end - screen_ms(), 0), w->resume = true; continue; }
        w->head = p->next;
        if (!w->head) w->tail = NULL;
        w->played += p->bytes;
        at = w->head && !w->reset ? end : 0; // khối sau nối liền khối trước, sai số không dồn
        if (w->head && at) w->left = block_ms(w, w->head);
        if (!w->head) w->reset = false;
        p->flags = (p->flags & ~(u32)WHDR_INQUEUE) | WHDR_DONE;
        pthread_mutex_unlock(&mm_lock);
        wave_tell(w, 0x3bd, (u64)p); // WOM_DONE
        pthread_mutex_lock(&mm_lock);
        pthread_cond_broadcast(&mm_idle);
    }
    w->used = w->closing = false;
    pthread_cond_broadcast(&mm_idle);
    pthread_mutex_unlock(&mm_lock);
}
API(winmm_waveOutOpen) { // (*handle, thiết bị, WAVEFORMATEX, callback, dữ liệu, cờ)
    const u8 *f = P(u8, 2); const u32 flags = U32(5); u64 *out = P(u64, 0); const u64 cb = arg(c, 3), inst = arg(c, 4);
    if (!f) return 11;
    const u32 tag = rd16(f);
    if (tag != 1 && tag != 3 && tag != 0xfffe) return 32; // chỉ PCM, float
    if (flags & 1) return 0; // WAVE_FORMAT_QUERY
    mm_init();
    pthread_mutex_lock(&mm_lock);
    Wave *w = NULL;
    for (int i = 0; i < 16 && !w; i++) if (!waves[i].used) w = &waves[i];
    if (w) {
        *w = (Wave){ .used = true, .channels = rd16(f + 2), .hz = rd32(f + 4), .rate = rd32(f + 8), .align = rd16(f + 12), .bits = rd16(f + 14), .flags = flags, .volume = ~0u, .callback = cb, .inst = inst };
        pthread_condattr_t a;
        pthread_condattr_init(&a);
        pthread_condattr_setclock(&a, CLOCK_MONOTONIC);
        pthread_cond_init(&w->cv, &a);
    }
    pthread_mutex_unlock(&mm_lock);
    if (!w || !out) return 4;
    *out = WAVE_BASE + (u64)(w - waves);
    if (!thread_start_host(wave_loop, w)) { w->used = false; return 7; }
    wave_tell(w, 0x3bb, 0); // WOM_OPEN
    return 0;
}
API(winmm_waveOutPrepareHeader) { WaveHdr *p = P(WaveHdr, 1); if (!wave_get(arg(c, 0))) return 5; p->flags = (p->flags & ~(u32)WHDR_DONE) | WHDR_PREPARED; return 0; }
API(winmm_waveOutUnprepareHeader) { WaveHdr *p = P(WaveHdr, 1); if (!wave_get(arg(c, 0))) return 5; if (p->flags & WHDR_INQUEUE) return 33; p->flags &= ~(u32)WHDR_PREPARED; return 0; }
API(winmm_waveOutWrite) {
    WaveHdr *p = P(WaveHdr, 1);
    pthread_mutex_lock(&mm_lock);
    Wave *w = wave_get(arg(c, 0));
    u32 r = !w ? 5 : !(p->flags & WHDR_PREPARED) ? 34 : p->flags & WHDR_INQUEUE ? 33 : 0;
    if (!r) {
        p->flags = (p->flags & ~(u32)WHDR_DONE) | WHDR_INQUEUE;
        p->next = NULL;
        if (w->tail) w->tail->next = p; else w->head = p;
        w->tail = p;
        if (audio_sink) audio_sink((const void *)p->data, p->bytes, w->hz, w->channels, w->bits);
        pthread_cond_signal(&w->cv);
    }
    pthread_mutex_unlock(&mm_lock);
    return r;
}
static u64 wave_state(Cpu *c, int what) { // 0 dừng, 1 tiếp, 2 bỏ hết khối, 3 đóng
    pthread_mutex_lock(&mm_lock);
    Wave *w = wave_get(arg(c, 0));
    u32 r = !w ? 5 : what == 3 && w->head ? 33 : 0;
    if (!r) {
        if (what < 2) w->paused = !what;
        else if (what == 2) { w->paused = false; if (w->head) w->reset = true; w->played = 0; }
        else w->closing = true;
        pthread_cond_signal(&w->cv);
        const double end = screen_ms() + 500;
        while (what == 2 && w->head && screen_ms() < end) mm_wait(&mm_idle, end); // waveOutReset chỉ về khi mọi khối đã được trả
    }
    pthread_mutex_unlock(&mm_lock);
    if (!r && what == 3) wave_tell(w, 0x3bc, 0); // WOM_CLOSE
    return r;
}
API(winmm_waveOutPause) { return wave_state(c, 0); }
API(winmm_waveOutRestart) { return wave_state(c, 1); }
API(winmm_waveOutReset) { return wave_state(c, 2); }
API(winmm_waveOutClose) { return wave_state(c, 3); }
API(winmm_waveOutGetPosition) { // MMTIME: loại, rồi hợp
    u32 *o = P(u32, 1);
    pthread_mutex_lock(&mm_lock);
    const Wave *w = wave_get(arg(c, 0));
    u64 b = w ? w->played : 0;
    if (w && w->head && !w->paused) { const double done = block_ms(w, w->head) - (w->until - screen_ms()); b += (u64)(MAX(done, 0) * w->rate / 1000); }
    pthread_mutex_unlock(&mm_lock);
    if (!w || !o) return 5;
    if (o[0] == 1) o[1] = w->rate ? (u32)(b * 1000 / w->rate) : 0;
    else if (o[0] == 2) o[1] = w->align ? (u32)(b / w->align) : 0;
    else o[0] = 4, o[1] = (u32)b;
    return 0;
}
API(winmm_waveOutGetVolume) { const Wave *w = wave_get(arg(c, 0)); *P(u32, 1) = w ? w->volume : ~0u; return 0; }
API(winmm_waveOutSetVolume) { Wave *w = wave_get(arg(c, 0)); if (w) w->volume = U32(1); return 0; }
API(winmm_waveOutGetID) { *P(u32, 1) = 0; return 0; }
static u64 wave_caps(Cpu *c, bool wide) { // WAVEOUTCAPS
    u8 b[84] = { 0 }; const u32 formats = 0xfffff, support = 0x2c; const size_t name = 8, tail = name + (wide ? 64 : 32); const u16 ch = 2;
    b[0] = 1; b[2] = 1; b[5] = 10;
    put_ascii(b + name, "Vigil Audio", wide);
    memcpy(b + tail, &formats, 4); memcpy(b + tail + 4, &ch, 2); memcpy(b + tail + 8, &support, 4);
    if (P(u8, 1)) memcpy(P(u8, 1), b, MIN(U32(2), (u32)tail + 12));
    return 0;
}
API(winmm_waveOutGetDevCapsA) { return wave_caps(c, false); }
API(winmm_waveOutGetDevCapsW) { return wave_caps(c, true); }
static u64 error_text(Cpu *c, bool wide) { u16 *w = a2wdup("MMSYSTEM error"); text_give(w, arg(c, 1), I32(2), wide); free(w); return 0; }
API(winmm_waveOutGetErrorTextA) { return error_text(c, false); }
API(winmm_waveOutGetErrorTextW) { return error_text(c, true); }

// ==== hàm trả một hằng số ====
static u64 r0(__attribute__((unused)) Cpu *c) { return 0; }
static u64 r1(__attribute__((unused)) Cpu *c) { return 1; }
static u64 rneg(__attribute__((unused)) Cpu *c) { return ~0ull; }
static u64 r16(__attribute__((unused)) Cpu *c) { return 16; }
static u64 r96(__attribute__((unused)) Cpu *c) { return 96; }
static u64 r500(__attribute__((unused)) Cpu *c) { return 500; }
static u64 raware(__attribute__((unused)) Cpu *c) { return (u64)-4; }                         // DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2
static u64 rlayout(__attribute__((unused)) Cpu *c) { return 0x04090409; }
static u64 rmenu(__attribute__((unused)) Cpu *c) { static u32 n; return 0x50010 + 16 * (++n & 0xfff); }
static u64 rhook(__attribute__((unused)) Cpu *c) { return 0x90001; }
static u64 rstation(__attribute__((unused)) Cpu *c) { return 0x80; }
static u64 rdesk(__attribute__((unused)) Cpu *c) { return 0x84; }
static u64 rfail(__attribute__((unused)) Cpu *c) { return 0x80004005u; }                      // E_FAIL
static u64 rnopad(__attribute__((unused)) Cpu *c) { return 1167; }                            // ERROR_DEVICE_NOT_CONNECTED
static u64 runplug(__attribute__((unused)) Cpu *c) { return 167; }                            // JOYERR_UNPLUGGED
static u64 rbaddev(__attribute__((unused)) Cpu *c) { return 2; }                              // MMSYSERR_BADDEVICEID
static u64 runsup(Cpu *c) { set_err(c, 120); return 0; }                                      // ERROR_CALL_NOT_IMPLEMENTED

// ==== bảng ====
// X: hàm có thân riêng. Y: tên khác của một hàm đã có. Z: tên trả một hằng số, tức là chưa làm gì.
#define REAL(X) \
    X(user32, SetTimer) X(user32, KillTimer) X(user32, GetMessageW) X(user32, PeekMessageW) X(user32, WaitMessage) X(user32, MsgWaitForMultipleObjects) X(user32, MsgWaitForMultipleObjectsEx) \
    X(user32, GetQueueStatus) X(user32, GetInputState) X(user32, DispatchMessageW) X(user32, DispatchMessageA) X(user32, SendMessageW) X(user32, SendMessageA) X(user32, PostMessageW) \
    X(user32, PostThreadMessageW) X(user32, PostQuitMessage) X(user32, SendMessageTimeoutW) X(user32, SendMessageTimeoutA) X(user32, SendNotifyMessageW) X(user32, SendNotifyMessageA) \
    X(user32, SendMessageCallbackW) X(user32, SendMessageCallbackA) X(user32, InSendMessage) X(user32, InSendMessageEx) X(user32, ReplyMessage) X(user32, GetMessageTime) \
    X(user32, GetMessagePos) X(user32, GetMessageExtraInfo) X(user32, SetMessageExtraInfo) X(user32, CallWindowProcW) X(user32, CallWindowProcA) X(user32, vg_button) X(user32, vg_static) \
    X(user32, vg_edit) X(user32, vg_plain) X(user32, RegisterClassA) X(user32, RegisterClassW) X(user32, RegisterClassExA) X(user32, RegisterClassExW) X(user32, UnregisterClassA) \
    X(user32, UnregisterClassW) X(user32, GetClassInfoA) X(user32, GetClassInfoW) X(user32, GetClassInfoExA) X(user32, GetClassInfoExW) X(user32, GetClassLongPtrW) \
    X(user32, SetClassLongPtrW) X(user32, GetClassLongW) X(user32, SetClassLongW) X(user32, GetClassNameA) X(user32, GetClassNameW) X(user32, CreateWindowExA) X(user32, CreateWindowExW) \
    X(user32, DestroyWindow) X(user32, ShowWindow) X(user32, CloseWindow) X(user32, OpenIcon) X(user32, UpdateWindow) X(user32, SetWindowPos) X(user32, MoveWindow) X(user32, DeferWindowPos) \
    X(user32, BringWindowToTop) X(user32, SetForegroundWindow) X(user32, SetActiveWindow) X(user32, GetForegroundWindow) X(user32, GetActiveWindow) X(user32, GetFocus) X(user32, SetFocus) \
    X(user32, GetDesktopWindow) X(user32, IsWindow) X(user32, IsChild) X(user32, GetAncestor) X(user32, GetWindow) X(user32, GetWindowThreadProcessId) X(user32, SetParent) \
    X(user32, EnableWindow) X(user32, GetWindowLongPtrW) X(user32, SetWindowLongPtrW) X(user32, SetWindowLongPtrA) X(user32, GetWindowLongW) X(user32, SetWindowLongW) \
    X(user32, SetWindowLongA) X(user32, SetWindowTextA) X(user32, SetWindowTextW) X(user32, GetWindowTextA) X(user32, GetWindowTextW) X(user32, InternalGetWindowText) \
    X(user32, GetWindowTextLengthW) X(user32, GetClientRect) X(user32, GetWindowRect) X(user32, AdjustWindowRect) X(user32, AdjustWindowRectEx) X(user32, ClientToScreen) \
    X(user32, ScreenToClient) X(user32, MapWindowPoints) X(user32, WindowFromPoint) X(user32, ChildWindowFromPoint) X(user32, RealChildWindowFromPoint) X(user32, ChildWindowFromPointEx) \
    X(user32, GetWindowPlacement) X(user32, SetWindowPlacement) X(user32, FindWindowA) X(user32, FindWindowW) X(user32, FindWindowExA) X(user32, FindWindowExW) X(user32, EnumWindows) \
    X(user32, EnumThreadWindows) X(user32, EnumChildWindows) X(user32, GetPropA) X(user32, GetPropW) X(user32, SetPropA) X(user32, SetPropW) X(user32, RemovePropA) X(user32, RemovePropW) \
    X(user32, SetLayeredWindowAttributes) X(user32, GetLayeredWindowAttributes) X(user32, UpdateLayeredWindow) X(user32, SetWindowRgn) X(user32, GetDC) X(user32, GetWindowDC) \
    X(user32, GetDCEx) X(user32, ReleaseDC) X(user32, WindowFromDC) X(user32, BeginPaint) X(user32, EndPaint) X(user32, InvalidateRect) X(user32, ValidateRect) X(user32, InvalidateRgn) \
    X(user32, ValidateRgn) X(user32, RedrawWindow) X(user32, GetUpdateRect) X(user32, GetUpdateRgn) X(user32, ScrollWindowEx) X(user32, ScrollWindow) X(user32, PrintWindow) \
    X(user32, DefWindowProcW) X(user32, DefWindowProcA) X(user32, vg_subclass) X(user32, GetKeyState) X(user32, GetAsyncKeyState) X(user32, GetKeyboardState) X(user32, SetKeyboardState) \
    X(user32, TranslateMessage) X(user32, MapVirtualKeyW) X(user32, VkKeyScanW) X(user32, VkKeyScanA) X(user32, ToUnicode) X(user32, ToAscii) X(user32, GetKeyNameTextA) \
    X(user32, GetKeyNameTextW) X(user32, GetCursorPos) X(user32, SetCursorPos) X(user32, ClipCursor) X(user32, GetClipCursor) X(user32, ShowCursor) X(user32, SetCursor) X(user32, GetCursor) \
    X(user32, GetCursorInfo) X(user32, SetCapture) X(user32, ReleaseCapture) X(user32, GetCapture) X(user32, TrackMouseEvent) X(user32, SendInput) X(user32, keybd_event) \
    X(user32, mouse_event) X(user32, RegisterRawInputDevices) X(user32, GetRegisteredRawInputDevices) X(user32, GetRawInputData) X(user32, GetDlgItem) X(user32, SetDlgItemTextA) \
    X(user32, SetDlgItemTextW) X(user32, GetDlgItemTextA) X(user32, GetDlgItemTextW) X(user32, SetDlgItemInt) X(user32, GetDlgItemInt) X(user32, SendDlgItemMessageA) \
    X(user32, SendDlgItemMessageW) X(user32, CheckDlgButton) X(user32, IsDlgButtonChecked) X(user32, SetScrollInfo) X(user32, GetScrollInfo) X(user32, SetScrollPos) X(user32, GetScrollPos) \
    X(user32, SetScrollRange) X(user32, GetScrollRange) X(user32, SetMenu) X(user32, GetWindowInfo) X(user32, GetGUIThreadInfo) X(user32, IsWindowVisible) X(user32, IsWindowEnabled) \
    X(user32, IsWindowUnicode) X(user32, IsIconic) X(user32, IsZoomed) X(user32, GetParent) X(user32, GetDlgCtrlID) X(user32, GetMenu) X(user32, GetLastActivePopup) X(user32, GetTopWindow) \
    X(user32, InvertRect) X(user32, FillRect) X(user32, FrameRect) X(user32, DrawFocusRect) X(user32, DrawTextW) X(user32, DrawTextA) X(user32, DrawTextExW) X(user32, DrawTextExA) \
    X(user32, TabbedTextOutW) X(user32, TabbedTextOutA) X(user32, GetTabbedTextExtentW) X(user32, GetTabbedTextExtentA) X(user32, RegisterWindowMessageW) X(user32, RegisterWindowMessageA) \
    X(user32, GetClipboardFormatNameW) X(user32, GetClipboardFormatNameA) X(user32, EnumDisplaySettingsA) X(user32, EnumDisplaySettingsW) X(user32, ChangeDisplaySettingsA) \
    X(user32, ChangeDisplaySettingsW) X(user32, ChangeDisplaySettingsExA) X(user32, ChangeDisplaySettingsExW) X(user32, EnumDisplayDevicesA) X(user32, EnumDisplayDevicesW) \
    X(user32, MonitorFromWindow) X(user32, MonitorFromPoint) X(user32, GetMonitorInfoA) X(user32, GetMonitorInfoW) X(user32, EnumDisplayMonitors) X(user32, GetSystemMetrics) \
    X(user32, GetSysColor) X(user32, GetSysColorBrush) X(user32, SystemParametersInfoA) X(user32, SystemParametersInfoW) X(user32, LoadIconA) X(user32, LoadIconW) X(user32, LoadCursorA) \
    X(user32, LoadCursorW) X(user32, LoadImageA) X(user32, LoadImageW) X(user32, LoadBitmapA) X(user32, LoadBitmapW) X(user32, CreateIconIndirect) X(user32, CreateIcon) \
    X(user32, CreateCursor) X(user32, CreateIconFromResourceEx) X(user32, LookupIconIdFromDirectoryEx) X(user32, LookupIconIdFromDirectory) X(user32, CopyIcon) X(user32, CopyImage) \
    X(user32, DestroyIcon) X(user32, GetIconInfo) X(user32, DrawIconEx) X(user32, DrawIcon) X(user32, LoadStringA) X(user32, LoadStringW) X(user32, LoadAcceleratorsA) \
    X(user32, LoadAcceleratorsW) X(user32, CreateAcceleratorTableW) X(user32, TranslateAcceleratorW) X(user32, EmptyClipboard) X(user32, SetClipboardData) X(user32, GetClipboardData) \
    X(user32, IsClipboardFormatAvailable) X(user32, CountClipboardFormats) X(user32, EnumClipboardFormats) X(user32, GetClipboardSequenceNumber) X(user32, CharUpperA) X(user32, CharUpperW) \
    X(user32, CharLowerA) X(user32, CharLowerW) X(user32, CharUpperBuffA) X(user32, CharUpperBuffW) X(user32, CharLowerBuffA) X(user32, CharLowerBuffW) X(user32, CharNextW) \
    X(user32, CharPrevW) X(user32, CharNextA) X(user32, CharPrevA) X(user32, CharNextExA) X(user32, CharPrevExA) X(user32, CharToOemA) X(user32, IsCharAlphaW) X(user32, IsCharAlphaNumericW) \
    X(user32, IsCharUpperW) X(user32, IsCharLowerW) X(user32, IsCharAlphaA) X(user32, IsCharAlphaNumericA) X(user32, wsprintfW) X(user32, wsprintfA) X(user32, wvsprintfW) \
    X(user32, wvsprintfA) X(user32, MessageBoxA) X(user32, MessageBoxW) X(user32, MessageBoxIndirectA) X(user32, MessageBoxIndirectW) X(user32, SetRect) X(user32, SetRectEmpty) \
    X(user32, CopyRect) X(user32, OffsetRect) X(user32, InflateRect) X(user32, IntersectRect) X(user32, UnionRect) X(user32, SubtractRect) X(user32, PtInRect) X(user32, IsRectEmpty) \
    X(user32, EqualRect) X(user32, AdjustWindowRectExForDpi) X(user32, SystemParametersInfoForDpi) X(user32, GetKeyboardLayoutList) X(user32, GetKeyboardLayoutNameA) \
    X(user32, GetKeyboardLayoutNameW) X(user32, GetKeyboardType) X(user32, GetRawInputBuffer) X(user32, GetRawInputDeviceList) X(user32, GetRawInputDeviceInfoA) \
    X(user32, GetRawInputDeviceInfoW) X(user32, GetUserObjectInformationA) X(user32, GetUserObjectInformationW) X(user32, SetCaretPos) X(user32, GetCaretPos) \
    X(comctl32, DefSubclassProc) X(comctl32, SetWindowSubclass) X(comctl32, GetWindowSubclass) X(comctl32, RemoveWindowSubclass) \
    X(gdi32, BitBlt) X(gdi32, StretchBlt) X(gdi32, GdiAlphaBlend) X(gdi32, GdiTransparentBlt) X(gdi32, MaskBlt) X(gdi32, PatBlt) X(gdi32, StretchDIBits) X(gdi32, SetDIBitsToDevice) \
    X(gdi32, CreateCompatibleBitmap) X(gdi32, CreateBitmap) X(gdi32, CreateBitmapIndirect) X(gdi32, CreateDIBSection) X(gdi32, CreateDIBitmap) X(gdi32, SetDIBits) X(gdi32, GetDIBits) \
    X(gdi32, GetBitmapBits) X(gdi32, SetBitmapBits) X(gdi32, SetDIBColorTable) X(gdi32, GetDIBColorTable) X(gdi32, GetBitmapDimensionEx) X(gdi32, CreatePen) X(gdi32, CreatePenIndirect) \
    X(gdi32, ExtCreatePen) X(gdi32, CreateSolidBrush) X(gdi32, CreateHatchBrush) X(gdi32, CreatePatternBrush) X(gdi32, CreateDIBPatternBrushPt) X(gdi32, CreateBrushIndirect) \
    X(gdi32, CreateFontIndirectW) X(gdi32, CreateFontIndirectA) X(gdi32, CreateFontIndirectExW) X(gdi32, CreateFontIndirectExA) X(gdi32, CreateFontA) X(gdi32, CreateFontW) \
    X(gdi32, GetStockObject) X(gdi32, DeleteObject) X(gdi32, GetObjectType) X(gdi32, GetObjectA) X(gdi32, GetObjectW) X(gdi32, SelectObject) X(gdi32, GetCurrentObject) \
    X(gdi32, CreateCompatibleDC) X(gdi32, CreateDCA) X(gdi32, CreateDCW) X(gdi32, CreateICA) X(gdi32, CreateICW) X(gdi32, DeleteDC) X(gdi32, SaveDC) X(gdi32, RestoreDC) X(gdi32, GetMapMode) \
    X(gdi32, SetMapMode) X(gdi32, OffsetViewportOrgEx) X(gdi32, OffsetWindowOrgEx) X(gdi32, GetDCOrgEx) X(gdi32, LPtoDP) X(gdi32, DPtoLP) X(gdi32, GetDeviceCaps) X(gdi32, CreateRectRgn) \
    X(gdi32, CreateRectRgnIndirect) X(gdi32, SetRectRgn) X(gdi32, CreateEllipticRgn) X(gdi32, CreateEllipticRgnIndirect) X(gdi32, CreateRoundRectRgn) X(gdi32, CombineRgn) X(gdi32, OffsetRgn) \
    X(gdi32, GetRgnBox) X(gdi32, PtInRegion) X(gdi32, RectInRegion) X(gdi32, EqualRgn) X(gdi32, GetRegionData) X(gdi32, ExtCreateRegion) X(gdi32, SelectClipRgn) X(gdi32, ExtSelectClipRgn) \
    X(gdi32, IntersectClipRect) X(gdi32, ExcludeClipRect) X(gdi32, OffsetClipRgn) X(gdi32, GetClipRgn) X(gdi32, GetRandomRgn) X(gdi32, GetClipBox) X(gdi32, RectVisible) X(gdi32, PtVisible) \
    X(gdi32, MoveToEx) X(gdi32, GetCurrentPositionEx) X(gdi32, LineTo) X(gdi32, Polyline) X(gdi32, PolylineTo) X(gdi32, PolyPolyline) X(gdi32, PolyBezier) X(gdi32, PolyBezierTo) \
    X(gdi32, Polygon) X(gdi32, PolyPolygon) X(gdi32, CreatePolygonRgn) X(gdi32, Rectangle) X(gdi32, RoundRect) X(gdi32, Ellipse) X(gdi32, Arc) X(gdi32, Chord) X(gdi32, Pie) \
    X(gdi32, SetPixel) X(gdi32, SetPixelV) X(gdi32, GetPixel) X(gdi32, FillRgn) X(gdi32, PaintRgn) X(gdi32, InvertRgn) X(gdi32, ExtFloodFill) X(gdi32, GdiGradientFill) X(gdi32, TextOutW) \
    X(gdi32, TextOutA) X(gdi32, ExtTextOutW) X(gdi32, ExtTextOutA) X(gdi32, PolyTextOutA) X(gdi32, PolyTextOutW) X(gdi32, GetTextExtentPoint32A) X(gdi32, GetTextExtentPoint32W) \
    X(gdi32, GetTextExtentExPointA) X(gdi32, GetTextExtentExPointW) X(gdi32, GetTextMetricsA) X(gdi32, GetTextMetricsW) X(gdi32, GetCharWidth32W) X(gdi32, GetCharWidthFloatW) \
    X(gdi32, GetCharABCWidthsW) X(gdi32, GetTextFaceA) X(gdi32, GetTextFaceW) X(gdi32, GetGlyphIndicesW) X(gdi32, GetGlyphIndicesA) X(gdi32, GetGlyphOutlineW) X(gdi32, GetGlyphOutlineA) \
    X(gdi32, EnumFontFamiliesExW) X(gdi32, EnumFontFamiliesExA) X(gdi32, CreatePalette) X(gdi32, CreateHalftonePalette) X(gdi32, SelectPalette) X(gdi32, GetPaletteEntries) \
    X(gdi32, SetPaletteEntries) X(gdi32, GetNearestColor) X(gdi32, GetNearestPaletteIndex) X(gdi32, GetSystemPaletteEntries) X(gdi32, GetDeviceGammaRamp) X(gdi32, GdiFlush) \
    X(gdi32, SetTextColor) X(gdi32, GetTextColor) X(gdi32, SetBkColor) X(gdi32, GetBkColor) X(gdi32, SetBkMode) X(gdi32, GetBkMode) X(gdi32, SetROP2) X(gdi32, GetROP2) \
    X(gdi32, SetStretchBltMode) X(gdi32, GetStretchBltMode) X(gdi32, SetTextAlign) X(gdi32, GetTextAlign) X(gdi32, SetPolyFillMode) X(gdi32, GetPolyFillMode) X(gdi32, SetTextCharacterExtra) \
    X(gdi32, GetTextCharacterExtra) X(gdi32, SetDCPenColor) X(gdi32, GetDCPenColor) X(gdi32, SetDCBrushColor) X(gdi32, GetDCBrushColor) X(gdi32, SetGraphicsMode) X(gdi32, GetGraphicsMode) \
    X(gdi32, SetLayout) X(gdi32, GetLayout) X(gdi32, SetWindowOrgEx) X(gdi32, GetWindowOrgEx) X(gdi32, SetViewportOrgEx) X(gdi32, GetViewportOrgEx) X(gdi32, SetWindowExtEx) \
    X(gdi32, GetWindowExtEx) X(gdi32, SetViewportExtEx) X(gdi32, GetViewportExtEx) X(gdi32, SetBrushOrgEx) X(gdi32, GetBrushOrgEx) \
    X(shcore, GetProcessDpiAwareness) X(shcore, GetDpiForMonitor) X(shcore, GetScaleFactorForMonitor) \
    X(dwmapi, DwmIsCompositionEnabled) X(dwmapi, DwmFlush) X(dwmapi, DwmGetWindowAttribute) X(dwmapi, DwmGetColorizationColor) \
    X(winmm, timeGetTime) X(winmm, timeGetSystemTime) X(winmm, timeGetDevCaps) X(winmm, timeSetEvent) X(winmm, timeKillEvent) X(winmm, waveOutOpen) X(winmm, waveOutPrepareHeader) \
    X(winmm, waveOutUnprepareHeader) X(winmm, waveOutWrite) X(winmm, waveOutPause) X(winmm, waveOutRestart) X(winmm, waveOutReset) X(winmm, waveOutClose) X(winmm, waveOutGetPosition) \
    X(winmm, waveOutGetVolume) X(winmm, waveOutSetVolume) X(winmm, waveOutGetID) X(winmm, waveOutGetDevCapsA) X(winmm, waveOutGetDevCapsW) X(winmm, waveOutGetErrorTextA) \
    X(winmm, waveOutGetErrorTextW)
#define ALIAS(Y) \
    Y(user32, GetMessageA, user32_GetMessageW) Y(user32, PeekMessageA, user32_PeekMessageW) Y(user32, PostMessageA, user32_PostMessageW) \
    Y(user32, PostThreadMessageA, user32_PostThreadMessageW) Y(user32, SetClassLongPtrA, user32_SetClassLongPtrW) Y(user32, GetClassLongPtrA, user32_GetClassLongPtrW) \
    Y(user32, SetClassLongA, user32_SetClassLongW) Y(user32, GetClassLongA, user32_GetClassLongW) Y(user32, GetWindowLongPtrA, user32_GetWindowLongPtrW) \
    Y(user32, GetWindowLongA, user32_GetWindowLongW) Y(user32, GetWindowTextLengthA, user32_GetWindowTextLengthW) Y(user32, MapVirtualKeyA, user32_MapVirtualKeyW) \
    Y(user32, CreateAcceleratorTableA, user32_CreateAcceleratorTableW) Y(user32, TranslateAcceleratorA, user32_TranslateAcceleratorW) Y(user32, GetClassWord, user32_GetClassLongW) \
    Y(user32, GetWindowWord, user32_GetWindowLongW) Y(user32, ShowWindowAsync, user32_ShowWindow) Y(user32, SwitchToThisWindow, user32_SetForegroundWindow) \
    Y(user32, GetPhysicalCursorPos, user32_GetCursorPos) Y(user32, SetPhysicalCursorPos, user32_SetCursorPos) Y(user32, MapVirtualKeyExA, user32_MapVirtualKeyW) \
    Y(user32, MapVirtualKeyExW, user32_MapVirtualKeyW) Y(user32, VkKeyScanExW, user32_VkKeyScanW) Y(user32, VkKeyScanExA, user32_VkKeyScanA) Y(user32, ToUnicodeEx, user32_ToUnicode) \
    Y(user32, ToAsciiEx, user32_ToAscii) Y(user32, TranslateMessageEx, user32_TranslateMessage) Y(user32, SetCoalescableTimer, user32_SetTimer) Y(user32, DestroyCursor, user32_DestroyIcon) \
    Y(user32, CreateIconFromResource, user32_CreateIconFromResourceEx) Y(user32, RegisterClipboardFormatA, user32_RegisterWindowMessageA) \
    Y(user32, RegisterClipboardFormatW, user32_RegisterWindowMessageW) Y(user32, MonitorFromRect, user32_MonitorFromWindow) Y(user32, GetSystemMetricsForDpi, user32_GetSystemMetrics) \
    Y(user32, OemToCharA, user32_CharToOemA) Y(user32, MessageBoxExA, user32_MessageBoxA) Y(user32, MessageBoxTimeoutA, user32_MessageBoxA) Y(user32, MessageBoxExW, user32_MessageBoxW) \
    Y(user32, MessageBoxTimeoutW, user32_MessageBoxW) Y(gdi32, GetTextExtentPointA, gdi32_GetTextExtentPoint32A) Y(gdi32, GetTextExtentPointW, gdi32_GetTextExtentPoint32W) \
    Y(gdi32, GetTextExtentPointI, gdi32_GetTextExtentPoint32W) Y(gdi32, GetCharWidth32A, gdi32_GetCharWidth32W) Y(gdi32, GetCharWidthA, gdi32_GetCharWidth32W) \
    Y(gdi32, GetCharWidthW, gdi32_GetCharWidth32W) Y(gdi32, GetCharWidthFloatA, gdi32_GetCharWidthFloatW) Y(gdi32, GetCharABCWidthsA, gdi32_GetCharABCWidthsW) \
    Y(msimg32, AlphaBlend, gdi32_GdiAlphaBlend) Y(msimg32, TransparentBlt, gdi32_GdiTransparentBlt) Y(msimg32, GradientFill, gdi32_GdiGradientFill) \
    Y(comctl32, _TrackMouseEvent, user32_TrackMouseEvent)
#define FIXED(Z) \
    Z(user32, ShowOwnedPopups, r1) Z(user32, EndDeferWindowPos, r1) Z(user32, ExcludeUpdateRgn, r1) Z(user32, LockWindowUpdate, r1) Z(user32, OpenClipboard, r1) Z(user32, CloseClipboard, r1) \
    Z(user32, SetProcessDPIAware, r1) Z(user32, SetProcessDpiAwarenessContext, r1) Z(user32, IsProcessDPIAware, r1) Z(user32, EnableNonClientDpiScaling, r1) \
    Z(user32, AreDpiAwarenessContextsEqual, r1) Z(user32, IsValidDpiAwarenessContext, r1) Z(user32, LogicalToPhysicalPoint, r1) Z(user32, PhysicalToLogicalPoint, r1) \
    Z(user32, AttachThreadInput, r1) Z(user32, UnhookWindowsHookEx, r1) Z(user32, UnhookWindowsHook, r1) Z(user32, CreateCaret, r1) Z(user32, DestroyCaret, r1) Z(user32, ShowCaret, r1) \
    Z(user32, HideCaret, r1) Z(user32, SetCaretBlinkTime, r1) Z(user32, SetDoubleClickTime, r1) Z(user32, AppendMenuA, r1) Z(user32, AppendMenuW, r1) Z(user32, InsertMenuA, r1) \
    Z(user32, InsertMenuW, r1) Z(user32, InsertMenuItemA, r1) Z(user32, InsertMenuItemW, r1) Z(user32, ModifyMenuA, r1) Z(user32, ModifyMenuW, r1) Z(user32, DeleteMenu, r1) \
    Z(user32, RemoveMenu, r1) Z(user32, DestroyMenu, r1) Z(user32, DrawMenuBar, r1) Z(user32, SetMenuItemInfoA, r1) Z(user32, SetMenuItemInfoW, r1) Z(user32, SetMenuDefaultItem, r1) \
    Z(user32, SetMenuInfo, r1) Z(user32, CheckMenuRadioItem, r1) Z(user32, EndMenu, r1) Z(user32, DestroyAcceleratorTable, r1) Z(user32, CloseDesktop, r1) Z(user32, CloseWindowStation, r1) \
    Z(user32, SetThreadDesktop, r1) Z(user32, SwitchDesktop, r1) Z(user32, SetProcessWindowStation, r1) Z(user32, AllowSetForegroundWindow, r1) Z(user32, LockSetForegroundWindow, r1) \
    Z(user32, EndDialog, r1) Z(user32, MapDialogRect, r1) Z(user32, UnregisterDeviceNotification, r1) Z(user32, UnregisterPowerSettingNotification, r1) Z(user32, RegisterHotKey, r1) \
    Z(user32, UnregisterHotKey, r1) Z(user32, ShowScrollBar, r1) Z(user32, EnableScrollBar, r1) Z(user32, FlashWindowEx, r1) Z(user32, MessageBeep, r1) Z(user32, SetSysColors, r1) \
    Z(user32, SetWindowDisplayAffinity, r1) Z(user32, ChangeWindowMessageFilter, r1) Z(user32, ChangeWindowMessageFilterEx, r1) Z(user32, RegisterTouchWindow, r1) \
    Z(user32, UnregisterTouchWindow, r1) Z(user32, EnableMouseInPointer, r1) Z(user32, SetGestureConfig, r1) Z(user32, ShutdownBlockReasonCreate, r1) \
    Z(user32, ShutdownBlockReasonDestroy, r1) Z(user32, AddClipboardFormatListener, r1) Z(user32, RemoveClipboardFormatListener, r1) Z(user32, DrawFrameControl, r1) Z(user32, DrawEdge, r1) \
    Z(user32, DrawCaption, r1) Z(user32, SetWindowContextHelpId, r1) Z(user32, SetMessageQueue, r1) Z(user32, RegisterShellHookWindow, r1) Z(user32, DeregisterShellHookWindow, r1) \
    Z(user32, AnimateWindow, r1) Z(user32, RegisterPointerDeviceNotifications, r1) Z(user32, EnumDesktopsW, r1) Z(user32, EnumWindowStationsW, r1) Z(user32, IsGUIThread, r1) \
    Z(user32, UpdatePerUserSystemParameters, r1) Z(user32, GetAwarenessFromDpiAwarenessContext, r1) \
    Z(user32, GetShellWindow, r0) Z(user32, WaitForInputIdle, r0) Z(user32, SwapMouseButton, r0) Z(user32, DragDetect, r0) Z(user32, DefRawInputProc, r0) Z(user32, GetClipboardOwner, r0) \
    Z(user32, GetOpenClipboardWindow, r0) Z(user32, GetClipboardViewer, r0) Z(user32, SetClipboardViewer, r0) Z(user32, ChangeClipboardChain, r0) Z(user32, CallNextHookEx, r0) \
    Z(user32, FlashWindow, r0) Z(user32, CheckMenuItem, r0) Z(user32, GetSystemMenu, r0) Z(user32, GetSubMenu, r0) Z(user32, GetMenuItemInfoA, r0) Z(user32, GetMenuItemInfoW, r0) \
    Z(user32, GetMenuStringA, r0) Z(user32, GetMenuStringW, r0) Z(user32, GetMenuDefaultItem, r0) Z(user32, TrackPopupMenu, r0) Z(user32, TrackPopupMenuEx, r0) Z(user32, GetMenuInfo, r0) \
    Z(user32, GetMenuItemRect, r0) Z(user32, HiliteMenuItem, r0) Z(user32, IsMenu, r0) Z(user32, CreateDialogParamA, r0) Z(user32, CreateDialogParamW, r0) \
    Z(user32, CreateDialogIndirectParamA, r0) Z(user32, CreateDialogIndirectParamW, r0) Z(user32, IsDialogMessageA, r0) Z(user32, IsDialogMessageW, r0) Z(user32, IsDialogMessage, r0) \
    Z(user32, DefDlgProcA, r0) Z(user32, DefDlgProcW, r0) Z(user32, GetNextDlgTabItem, r0) Z(user32, GetNextDlgGroupItem, r0) Z(user32, CheckRadioButton, r0) Z(user32, DlgDirListA, r0) \
    Z(user32, DlgDirListW, r0) Z(user32, BlockInput, r0) Z(user32, GetWindowContextHelpId, r0) Z(user32, GetPointerInfo, r0) Z(user32, GetPointerType, r0) \
    Z(user32, GetPointerInfoHistory, r0) Z(user32, GetPointerFrameInfo, r0) Z(user32, GetPointerPenInfo, r0) Z(user32, GetPointerTouchInfo, r0) Z(user32, GetPointerDevices, r0) \
    Z(user32, GetTouchInputInfo, r0) Z(user32, CloseTouchInputHandle, r0) Z(user32, GetGestureInfo, r0) Z(user32, CloseGestureInfoHandle, r0) Z(user32, DefFrameProcA, r0) \
    Z(user32, DefFrameProcW, r0) Z(user32, DefMDIChildProcA, r0) Z(user32, DefMDIChildProcW, r0) Z(user32, TranslateMDISysAccel, r0) Z(user32, GetWindowModuleFileNameA, r0) \
    Z(user32, GetWindowModuleFileNameW, r0) Z(user32, SetWinEventHook, r0) Z(user32, UnhookWinEvent, r0) Z(user32, NotifyWinEvent, r0) Z(user32, IsHungAppWindow, r0) \
    Z(user32, GetKBCodePage, r0) Z(user32, UnloadKeyboardLayout, r0) Z(user32, GetWindowRgnBox, r0) Z(user32, GetWindowRgn, r0) Z(user32, GetComboBoxInfo, r0) Z(user32, GetScrollBarInfo, r0) \
    Z(user32, WindowFromPhysicalPoint, r0) Z(user32, GetThreadDpiHostingBehavior, r0) Z(user32, SetThreadDpiHostingBehavior, r0) Z(user32, GetWindowDpiHostingBehavior, r0) \
    Z(user32, GetDialogDpiChangeBehavior, r0) Z(user32, SetDialogDpiChangeBehavior, r0) Z(user32, BroadcastSystemMessageA, r0) Z(user32, BroadcastSystemMessageW, r0) \
    Z(user32, GetWindowDisplayAffinity, r0) Z(user32, QueryDisplayConfig, r0) Z(user32, GetDisplayConfigBufferSizes, r0) Z(user32, DisplayConfigGetDeviceInfo, r0) \
    Z(user32, SetDisplayConfig, r0) Z(user32, GetAltTabInfoW, r0) Z(user32, GetTitleBarInfo, r0) Z(user32, GetListBoxInfo, r0) Z(user32, GetMenuBarInfo, r0) Z(user32, SetSystemCursor, r0) \
    Z(user32, DialogBoxParamA, rneg) Z(user32, DialogBoxParamW, rneg) Z(user32, DialogBoxIndirectParamA, rneg) Z(user32, DialogBoxIndirectParamW, rneg) Z(user32, GetMenuState, rneg) \
    Z(user32, GetMenuItemCount, rneg) Z(user32, GetMenuItemID, rneg) Z(user32, EnableMenuItem, rneg) Z(user32, MenuItemFromPoint, rneg) \
    Z(user32, GetDpiForWindow, r96) Z(user32, GetDpiForSystem, r96) Z(user32, GetSystemDpiForProcess, r96) Z(user32, GetDpiFromDpiAwarenessContext, r96) \
    Z(user32, GetDoubleClickTime, r500) Z(user32, GetCaretBlinkTime, r500) \
    Z(user32, GetThreadDpiAwarenessContext, raware) Z(user32, GetWindowDpiAwarenessContext, raware) Z(user32, SetThreadDpiAwarenessContext, raware) \
    Z(user32, GetDpiAwarenessContextForProcess, raware) \
    Z(user32, GetKeyboardLayout, rlayout) Z(user32, ActivateKeyboardLayout, rlayout) Z(user32, LoadKeyboardLayoutA, rlayout) Z(user32, LoadKeyboardLayoutW, rlayout) \
    Z(user32, CreateMenu, rmenu) Z(user32, CreatePopupMenu, rmenu) Z(user32, LoadMenuA, rmenu) Z(user32, LoadMenuW, rmenu) Z(user32, LoadMenuIndirectA, rmenu) \
    Z(user32, LoadMenuIndirectW, rmenu) Z(user32, BeginDeferWindowPos, rmenu) \
    Z(user32, SetWindowsHookExA, rhook) Z(user32, SetWindowsHookExW, rhook) Z(user32, SetWindowsHookA, rhook) Z(user32, SetWindowsHookW, rhook) Z(user32, RegisterDeviceNotificationA, rhook) \
    Z(user32, RegisterDeviceNotificationW, rhook) Z(user32, RegisterPowerSettingNotification, rhook) \
    Z(user32, GetProcessWindowStation, rstation) Z(user32, OpenWindowStationA, rstation) Z(user32, OpenWindowStationW, rstation) Z(user32, CreateWindowStationW, rstation) \
    Z(user32, GetThreadDesktop, rdesk) Z(user32, OpenInputDesktop, rdesk) Z(user32, OpenDesktopA, rdesk) Z(user32, OpenDesktopW, rdesk) Z(user32, CreateDesktopA, rdesk) \
    Z(user32, CreateDesktopW, rdesk) \
    Z(gdi32, AddFontResourceA, r1) Z(gdi32, AddFontResourceW, r1) Z(gdi32, AddFontResourceExA, r1) Z(gdi32, AddFontResourceExW, r1) Z(gdi32, RemoveFontResourceA, r1) \
    Z(gdi32, RemoveFontResourceW, r1) Z(gdi32, RemoveFontResourceExA, r1) Z(gdi32, RemoveFontResourceExW, r1) Z(gdi32, AddFontMemResourceEx, r1) Z(gdi32, RemoveFontMemResourceEx, r1) \
    Z(gdi32, SetBitmapDimensionEx, r1) Z(gdi32, SetDeviceGammaRamp, r1) Z(gdi32, UnrealizeObject, r1) Z(gdi32, SetICMMode, r1) Z(gdi32, ResizePalette, r1) Z(gdi32, GdiSetBatchLimit, r1) \
    Z(gdi32, GdiGetBatchLimit, r1) Z(gdi32, SetMiterLimit, r1) Z(gdi32, SetMapperFlags, r1) Z(gdi32, UpdateColors, r1) Z(gdi32, CancelDC, r1) Z(gdi32, SetArcDirection, r1) \
    Z(gdi32, SetSystemPaletteUse, r1) Z(gdi32, GetSystemPaletteUse, r1) Z(gdi32, ColorMatchToTarget, r1) Z(gdi32, SetTextJustification, r1) \
    Z(gdi32, RealizePalette, r0) Z(gdi32, AnimatePalette, r0) Z(gdi32, BeginPath, r0) Z(gdi32, EndPath, r0) Z(gdi32, AbortPath, r0) Z(gdi32, CloseFigure, r0) Z(gdi32, FillPath, r0) \
    Z(gdi32, StrokePath, r0) Z(gdi32, StrokeAndFillPath, r0) Z(gdi32, FlattenPath, r0) Z(gdi32, WidenPath, r0) Z(gdi32, PathToRegion, r0) Z(gdi32, SelectClipPath, r0) Z(gdi32, GetPath, r0) \
    Z(gdi32, SetWorldTransform, r0) Z(gdi32, ModifyWorldTransform, r0) Z(gdi32, GetWorldTransform, r0) Z(gdi32, GetOutlineTextMetricsA, r0) Z(gdi32, GetOutlineTextMetricsW, r0) \
    Z(gdi32, GetKerningPairsA, r0) Z(gdi32, GetKerningPairsW, r0) Z(gdi32, GetFontUnicodeRanges, r0) Z(gdi32, GetFontLanguageInfo, r0) Z(gdi32, GetTextCharsetInfo, r0) \
    Z(gdi32, GetICMProfileA, r0) Z(gdi32, GetICMProfileW, r0) Z(gdi32, GetCharABCWidthsFloatA, r0) Z(gdi32, GetCharABCWidthsFloatW, r0) Z(gdi32, GetCharABCWidthsI, r0) \
    Z(gdi32, CreateEnhMetaFileA, r0) Z(gdi32, CreateEnhMetaFileW, r0) Z(gdi32, CloseEnhMetaFile, r0) Z(gdi32, DeleteEnhMetaFile, r0) Z(gdi32, PlayEnhMetaFile, r0) \
    Z(gdi32, GetEnhMetaFileA, r0) Z(gdi32, GetEnhMetaFileW, r0) Z(gdi32, CreateMetaFileA, r0) Z(gdi32, CreateMetaFileW, r0) Z(gdi32, CloseMetaFile, r0) Z(gdi32, DeleteMetaFile, r0) \
    Z(gdi32, PlayMetaFile, r0) Z(gdi32, StartDocA, r0) Z(gdi32, StartDocW, r0) Z(gdi32, EndDoc, r0) Z(gdi32, StartPage, r0) Z(gdi32, EndPage, r0) Z(gdi32, AbortDoc, r0) Z(gdi32, Escape, r0) \
    Z(gdi32, ExtEscape, r0) Z(gdi32, ResetDCA, r0) Z(gdi32, ResetDCW, r0) Z(gdi32, PlgBlt, r0) Z(gdi32, GetTextCharset, r0) Z(gdi32, FrameRgn, r0) Z(gdi32, AngleArc, r0) Z(gdi32, ArcTo, r0) \
    Z(gdi32, PolyDraw, r0) Z(gdi32, EnumObjects, r0) Z(gdi32, CreateScalableFontResourceA, r0) Z(gdi32, CreateScalableFontResourceW, r0) Z(gdi32, GetRasterizerCaps, r0) \
    Z(gdi32, GetAspectRatioFilterEx, r0) Z(gdi32, GetCharacterPlacementA, r0) Z(gdi32, GetCharacterPlacementW, r0) \
    Z(gdi32, ChoosePixelFormat, runsup) Z(gdi32, SetPixelFormat, runsup) Z(gdi32, DescribePixelFormat, runsup) Z(gdi32, GetPixelFormat, runsup) Z(gdi32, SwapBuffers, runsup) \
    Z(gdi32, GetFontData, rneg) \
    Z(winmm, timeBeginPeriod, r0) Z(winmm, timeEndPeriod, r0) Z(winmm, waveInGetNumDevs, r0) Z(winmm, midiOutGetNumDevs, r0) Z(winmm, midiInGetNumDevs, r0) Z(winmm, mixerGetNumDevs, r0) \
    Z(winmm, auxGetNumDevs, r0) Z(winmm, mmioOpenA, r0) Z(winmm, mmioOpenW, r0) Z(winmm, mciGetErrorStringA, r0) Z(winmm, mciGetErrorStringW, r0) Z(winmm, waveOutSetPlaybackRate, r0) \
    Z(winmm, waveOutSetPitch, r0) Z(winmm, waveOutBreakLoop, r0) Z(winmm, waveOutMessage, r0) \
    Z(winmm, waveOutGetNumDevs, r1) Z(winmm, PlaySoundA, r1) Z(winmm, PlaySoundW, r1) Z(winmm, PlaySound, r1) Z(winmm, sndPlaySoundA, r1) Z(winmm, sndPlaySoundW, r1) \
    Z(winmm, waveInOpen, rbaddev) Z(winmm, waveInClose, rbaddev) Z(winmm, waveInStart, rbaddev) Z(winmm, waveInStop, rbaddev) Z(winmm, waveInReset, rbaddev) \
    Z(winmm, waveInAddBuffer, rbaddev) Z(winmm, waveInPrepareHeader, rbaddev) Z(winmm, waveInUnprepareHeader, rbaddev) Z(winmm, waveInGetDevCapsA, rbaddev) \
    Z(winmm, waveInGetDevCapsW, rbaddev) Z(winmm, midiOutOpen, rbaddev) Z(winmm, midiOutClose, rbaddev) Z(winmm, midiOutReset, rbaddev) Z(winmm, midiOutShortMsg, rbaddev) \
    Z(winmm, midiOutLongMsg, rbaddev) Z(winmm, midiOutPrepareHeader, rbaddev) Z(winmm, midiOutUnprepareHeader, rbaddev) Z(winmm, midiOutGetDevCapsA, rbaddev) \
    Z(winmm, midiOutGetDevCapsW, rbaddev) Z(winmm, midiOutSetVolume, rbaddev) Z(winmm, midiOutGetVolume, rbaddev) Z(winmm, midiInOpen, rbaddev) Z(winmm, midiInClose, rbaddev) \
    Z(winmm, midiInStart, rbaddev) Z(winmm, midiInStop, rbaddev) Z(winmm, midiInReset, rbaddev) Z(winmm, midiInGetDevCapsA, rbaddev) Z(winmm, midiInGetDevCapsW, rbaddev) \
    Z(winmm, midiStreamOpen, rbaddev) Z(winmm, midiStreamClose, rbaddev) Z(winmm, midiStreamOut, rbaddev) Z(winmm, midiStreamRestart, rbaddev) Z(winmm, midiStreamStop, rbaddev) \
    Z(winmm, midiStreamProperty, rbaddev) Z(winmm, mixerOpen, rbaddev) Z(winmm, mixerClose, rbaddev) Z(winmm, mixerGetLineInfoA, rbaddev) Z(winmm, mixerGetLineInfoW, rbaddev) \
    Z(winmm, mixerGetDevCapsA, rbaddev) Z(winmm, mixerGetDevCapsW, rbaddev) Z(winmm, mixerGetLineControlsA, rbaddev) Z(winmm, mixerGetLineControlsW, rbaddev) \
    Z(winmm, mixerGetControlDetailsA, rbaddev) Z(winmm, mixerGetControlDetailsW, rbaddev) Z(winmm, mixerSetControlDetails, rbaddev) Z(winmm, mciSendStringA, rbaddev) \
    Z(winmm, mciSendStringW, rbaddev) Z(winmm, mciSendCommandA, rbaddev) Z(winmm, mciSendCommandW, rbaddev) Z(winmm, auxGetDevCapsA, rbaddev) Z(winmm, auxGetDevCapsW, rbaddev) \
    Z(winmm, auxGetVolume, rbaddev) Z(winmm, auxSetVolume, rbaddev) \
    Z(winmm, joyGetNumDevs, r16) \
    Z(winmm, joyGetPosEx, runplug) Z(winmm, joyGetPos, runplug) Z(winmm, joyGetDevCapsA, runplug) Z(winmm, joyGetDevCapsW, runplug) Z(winmm, joySetCapture, runplug) \
    Z(winmm, joyReleaseCapture, runplug) Z(winmm, joyConfigChanged, runplug) Z(winmm, joyGetThreshold, runplug) Z(winmm, joySetThreshold, runplug) \
    Z(xinput1_4, XInputGetState, rnopad) Z(xinput1_4, XInputSetState, rnopad) Z(xinput1_4, XInputGetCapabilities, rnopad) Z(xinput1_4, XInputGetBatteryInformation, rnopad) \
    Z(xinput1_4, XInputGetKeystroke, rnopad) Z(xinput1_4, XInputGetDSoundAudioDeviceGuids, rnopad) Z(xinput1_4, XInputGetAudioDeviceIds, rnopad) Z(xinput1_4, XInputGetStateEx, rnopad) \
    Z(xinput1_4, XInputEnable, r0) \
    Z(xinput9_1_0, XInputGetState, rnopad) Z(xinput9_1_0, XInputSetState, rnopad) Z(xinput9_1_0, XInputGetCapabilities, rnopad) Z(xinput9_1_0, XInputGetBatteryInformation, rnopad) \
    Z(xinput9_1_0, XInputGetKeystroke, rnopad) Z(xinput9_1_0, XInputGetDSoundAudioDeviceGuids, rnopad) Z(xinput9_1_0, XInputGetAudioDeviceIds, rnopad) \
    Z(xinput9_1_0, XInputGetStateEx, rnopad) \
    Z(xinput9_1_0, XInputEnable, r0) \
    Z(imm32, ImmGetContext, r0) Z(imm32, ImmGetDefaultIMEWnd, r0) Z(imm32, ImmCreateContext, r0) Z(imm32, ImmAssociateContext, r0) Z(imm32, ImmGetOpenStatus, r0) \
    Z(imm32, ImmSetOpenStatus, r0) Z(imm32, ImmGetCompositionStringA, r0) Z(imm32, ImmGetCompositionStringW, r0) Z(imm32, ImmSetCompositionStringA, r0) Z(imm32, ImmSetCompositionStringW, r0) \
    Z(imm32, ImmGetCandidateListA, r0) Z(imm32, ImmGetCandidateListW, r0) Z(imm32, ImmGetCandidateListCountW, r0) Z(imm32, ImmSetCandidateWindow, r0) Z(imm32, ImmGetCandidateWindow, r0) \
    Z(imm32, ImmSetCompositionWindow, r0) Z(imm32, ImmGetCompositionWindow, r0) Z(imm32, ImmSetCompositionFontA, r0) Z(imm32, ImmSetCompositionFontW, r0) Z(imm32, ImmNotifyIME, r0) \
    Z(imm32, ImmIsIME, r0) Z(imm32, ImmGetConversionStatus, r0) Z(imm32, ImmSetConversionStatus, r0) Z(imm32, ImmGetIMEFileNameA, r0) Z(imm32, ImmGetIMEFileNameW, r0) \
    Z(imm32, ImmGetDescriptionA, r0) Z(imm32, ImmGetDescriptionW, r0) Z(imm32, ImmGetProperty, r0) Z(imm32, ImmEscapeA, r0) Z(imm32, ImmEscapeW, r0) Z(imm32, ImmIsUIMessageA, r0) \
    Z(imm32, ImmIsUIMessageW, r0) Z(imm32, ImmLockIMC, r0) Z(imm32, ImmUnlockIMC, r0) Z(imm32, ImmLockIMCC, r0) Z(imm32, ImmUnlockIMCC, r0) Z(imm32, ImmSimulateHotKey, r0) \
    Z(imm32, ImmGetGuideLineW, r0) \
    Z(imm32, ImmReleaseContext, r1) Z(imm32, ImmDestroyContext, r1) Z(imm32, ImmAssociateContextEx, r1) Z(imm32, ImmDisableIME, r1) Z(imm32, ImmDisableTextFrameService, r1) \
    Z(shcore, SetProcessDpiAwareness, r0) Z(shcore, RegisterScaleChangeNotifications, r0) Z(shcore, UnregisterScaleChangeEvent, r0) \
    Z(dwmapi, DwmEnableComposition, r0) Z(dwmapi, DwmExtendFrameIntoClientArea, r0) Z(dwmapi, DwmSetWindowAttribute, r0) Z(dwmapi, DwmEnableBlurBehindWindow, r0) \
    Z(dwmapi, DwmDefWindowProc, r0) Z(dwmapi, DwmEnableMMCSS, r0) Z(dwmapi, DwmSetIconicThumbnail, r0) Z(dwmapi, DwmSetIconicLivePreviewBitmap, r0) Z(dwmapi, DwmInvalidateIconicBitmaps, r0) \
    Z(dwmapi, DwmGetCompositionTimingInfo, rfail) Z(dwmapi, DwmRegisterThumbnail, rfail) Z(dwmapi, DwmUpdateThumbnailProperties, rfail) Z(dwmapi, DwmUnregisterThumbnail, rfail) \
    Z(dwmapi, DwmQueryThumbnailSourceSize, rfail) \
    Z(uxtheme, IsThemeActive, r0) Z(uxtheme, IsAppThemed, r0) Z(uxtheme, IsCompositionActive, r0) Z(uxtheme, SetWindowTheme, r0) Z(uxtheme, OpenThemeData, r0) Z(uxtheme, OpenThemeDataEx, r0) \
    Z(uxtheme, OpenThemeDataForDpi, r0) Z(uxtheme, CloseThemeData, r0) Z(uxtheme, GetWindowTheme, r0) Z(uxtheme, EnableThemeDialogTexture, r0) Z(uxtheme, DrawThemeParentBackground, r0) \
    Z(uxtheme, SetWindowThemeAttribute, r0) Z(uxtheme, EnableTheming, r0) Z(uxtheme, GetThemeAppProperties, r0) Z(uxtheme, SetThemeAppProperties, r0) Z(uxtheme, BufferedPaintInit, r0) \
    Z(uxtheme, BufferedPaintUnInit, r0) Z(uxtheme, BeginBufferedPaint, r0) Z(uxtheme, EndBufferedPaint, r0) Z(uxtheme, IsThemePartDefined, r0) \
    Z(uxtheme, IsThemeBackgroundPartiallyTransparent, r0) Z(uxtheme, GetThemeSysColor, r0) Z(uxtheme, GetThemeSysSize, r0) Z(uxtheme, BufferedPaintSetAlpha, r0) \
    Z(uxtheme, BufferedPaintStopAllAnimations, r0) \
    Z(uxtheme, DrawThemeBackground, rfail) Z(uxtheme, DrawThemeBackgroundEx, rfail) Z(uxtheme, DrawThemeText, rfail) Z(uxtheme, DrawThemeTextEx, rfail) Z(uxtheme, DrawThemeEdge, rfail) \
    Z(uxtheme, GetThemeColor, rfail) Z(uxtheme, GetThemeFont, rfail) Z(uxtheme, GetThemeInt, rfail) Z(uxtheme, GetThemeMetric, rfail) Z(uxtheme, GetThemeMargins, rfail) \
    Z(uxtheme, GetThemePartSize, rfail) Z(uxtheme, GetThemeSysFont, rfail) Z(uxtheme, GetThemeBackgroundContentRect, rfail) Z(uxtheme, GetThemeBackgroundExtent, rfail) \
    Z(uxtheme, GetThemeTextExtent, rfail) Z(uxtheme, GetCurrentThemeName, rfail) Z(uxtheme, GetThemeTransitionDuration, rfail) \
    Z(comctl32, InitCommonControls, r1) Z(comctl32, InitCommonControlsEx, r1) Z(comctl32, ImageList_Destroy, r1) Z(comctl32, ImageList_Draw, r1) Z(comctl32, ImageList_DrawEx, r1) \
    Z(comctl32, ImageList_SetIconSize, r1) Z(comctl32, ImageList_Remove, r1) Z(comctl32, ImageList_SetImageCount, r1) \
    Z(comctl32, ImageList_GetImageCount, r0) Z(comctl32, ImageList_GetIconSize, r0) Z(comctl32, ImageList_SetBkColor, r0) Z(comctl32, ImageList_GetBkColor, r0) \
    Z(comctl32, ImageList_GetIcon, r0) Z(comctl32, ImageList_LoadImageA, r0) Z(comctl32, ImageList_LoadImageW, r0) Z(comctl32, PropertySheetA, r0) Z(comctl32, PropertySheetW, r0) \
    Z(comctl32, CreateStatusWindowA, r0) Z(comctl32, CreateStatusWindowW, r0) Z(comctl32, CreateToolbarEx, r0) Z(comctl32, CreatePropertySheetPageA, r0) \
    Z(comctl32, CreatePropertySheetPageW, r0) \
    Z(comctl32, ImageList_Add, rneg) Z(comctl32, ImageList_AddMasked, rneg) Z(comctl32, ImageList_ReplaceIcon, rneg) \
    Z(comctl32, ImageList_Create, rmenu) Z(comctl32, ImageList_Duplicate, rmenu) \
    Z(comctl32, TaskDialog, rfail) Z(comctl32, TaskDialogIndirect, rfail) Z(comctl32, LoadIconMetric, rfail) Z(comctl32, LoadIconWithScaleDown, rfail) \
    Z(comdlg32, GetOpenFileNameA, r0) Z(comdlg32, GetOpenFileNameW, r0) Z(comdlg32, GetSaveFileNameA, r0) Z(comdlg32, GetSaveFileNameW, r0) Z(comdlg32, ChooseColorA, r0) \
    Z(comdlg32, ChooseColorW, r0) Z(comdlg32, ChooseFontA, r0) Z(comdlg32, ChooseFontW, r0) Z(comdlg32, PrintDlgA, r0) Z(comdlg32, PrintDlgW, r0) Z(comdlg32, PageSetupDlgA, r0) \
    Z(comdlg32, PageSetupDlgW, r0) Z(comdlg32, CommDlgExtendedError, r0) Z(comdlg32, FindTextA, r0) Z(comdlg32, FindTextW, r0) Z(comdlg32, ReplaceTextA, r0) Z(comdlg32, ReplaceTextW, r0) \
    Z(comdlg32, GetFileTitleA, r0) Z(comdlg32, GetFileTitleW, r0) \
    Z(comdlg32, PrintDlgExA, rfail) Z(comdlg32, PrintDlgExW, rfail)

#define DECL(dll, name) u64 dll##_##name(Cpu *);
REAL(DECL)
#define ROW(dll, name) { #dll, #name, dll##_##name, NULL },
#define ROW2(dll, name, fn) { #dll, #name, fn, NULL },
const Api api_gui[] = { REAL(ROW) ALIAS(ROW2) FIXED(ROW2) { 0 } };
