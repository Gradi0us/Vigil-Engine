// Phần còn lại của user32 (màn hình, tài nguyên, bộ nhớ tạm, chữ), các DLL nhỏ quanh nó, giờ của winmm (tiếng ở nt_snd.c), xinput, và bảng api_gui.
#define GUI_INTERNAL
#include "nt_ext.h"
#include "gpu_profile.h"
#include "vg_hid.h"
#include "tap.h"
#include "toi_uu.h"
#include <ctype.h>
#include <strings.h>
#include <errno.h>
#include <math.h>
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
API(user32_RegisterWindowMessageW) { return P(u16, 0) && !*P(u16, 0) ? 0 : name_id(arg(c, 0), true); }
API(user32_RegisterWindowMessageA) { return P(char, 0) && !*P(char, 0) ? 0 : name_id(arg(c, 0), false); }
static u64 format_name(Cpu *c, bool wide) { u32 i = U32(0) - 0xc000; if (i >= (u32)name_n) { set_err(c, 87); return 0; } return text_give(names[i], arg(c, 1), I32(2), wide); }
API(user32_GetClipboardFormatNameW) { return format_name(c, true); }
API(user32_GetClipboardFormatNameA) { return format_name(c, false); }

// ==== màn hình ====
static const u16 modes[][2] = { { 640, 480 }, { 800, 600 }, { 960, 540 }, { 1024, 576 }, { 1024, 768 }, { 1152, 648 }, { 1280, 720 }, { 1280, 800 }, { 1280, 960 }, { 1366, 768 }, { 1600, 900 }, { 1920, 1080 } };
static int first_w, first_h; // cỡ gốc, trước mọi lần game đổi
static void first_mode(void) { screen_init(); gui_lock(); if (!first_w) first_w = screen_w, first_h = screen_h; gui_unlock(); }
// Màn hình rộng hay hẹp hơn các cỡ trên thì thêm cỡ cùng tỉ lệ với máy, để game chọn được hình lấp đầy mà không méo.
static bool own_mode(u32 i, int *w, int *h) {
    static const u16 highs[] = { 540, 600, 720, 900, 1080 };
    for (u32 k = 0; k < sizeof(highs) / sizeof(*highs); k++) {
        const int b = highs[k], a = (first_w * b + first_h / 2) / first_h / 8 * 8; bool seen = b == first_h;
        for (u32 j = 0; j < sizeof(modes) / sizeof(*modes); j++) seen |= modes[j][1] == b && abs(modes[j][0] - a) < 24;
        if (!seen && !i--) { *w = a; *h = b; return true; }
    }
    return false;
}
// Giới hạn theo màn hình lúc mở phiên, để đổi xuống rồi vẫn quay lại được.
static bool limited_mode(u32 index, int *w, int *h) {
    enum { count = sizeof(modes) / sizeof(*modes) };
    int list[count + 8][2], n = 0;
    for (int i = 0; i < count + 8; i++) {
        int x, y;
        if (i < count) {
            x = modes[i][0]; y = modes[i][1];
        } else {
            int p = 100 - (i - count) / 2 * 10;
            if ((i - count) % 2) {
                int unit = MIN(first_w / 16, first_h / 9) * p / 100;
                x = unit * 16; y = unit * 9;
            } else {
                x = first_w * p / 100; y = first_h * p / 100;
            }
        }
        if (x > first_w || y > first_h) continue;
        if ((x < 320 || y < 200) && (x != first_w || y != first_h)) continue;
        int j = 0;
        while (j < n && (list[j][0] != x || list[j][1] != y)) j++;
        if (j < n) continue;
        if (index == (u32)n) { *w = x; *h = y; return true; }
        list[n][0] = x; list[n++][1] = y;
    }
    return false;
}
static const char display_name[] = "\\\\.\\DISPLAY1";
static void put_ascii(u8 *o, const char *s, bool wide);
static bool display_matches(const void *name, bool wide) {
    if (!name) return true; // NULL selects the primary display.
    for (size_t i = 0; i < sizeof display_name; ++i) {
        u16 ch = wide ? ((const u16 *)name)[i] : ((const u8 *)name)[i];
        if (wup(ch) != (u16)display_name[i]) return false;
    }
    return true;
}
static void devmode(u8 *p, bool wide, int w, int h) { // through dmDisplayFrequency, as returned by Windows
    const size_t name = wide ? 64 : 32, tail = wide ? 168 : 104;
    u16 head[4] = { 0x401, 0x401, (u16)(tail + 20), 0 };
    u32 fields = 0x7c00a0, v[5] = { 32, (u32)w, (u32)h, 0, 60 }; // bpp, rộng, cao, cờ, tần số, vị trí và hướng mặc định
    memcpy(&head[3], p + name + 6, 2); // dmDriverExtra là của chương trình
    memset(p, 0, head[2]);
    put_ascii(p, "Vigil Display", wide);
    memcpy(p + name, head, 8); memcpy(p + name + 8, &fields, 4); memcpy(p + tail, v, 20);
}
static u64 enum_settings(Cpu *c, bool wide) {
    const u32 i = U32(1), n = sizeof(modes) / sizeof(*modes); u8 *o = P(u8, 2); int w, h;
    first_mode();
    if (!o || !display_matches(P(u8, 0), wide)) return 0;
    if (i == ~0u) devmode(o, wide, screen_w, screen_h);
    else if (i != ~1u && image_level[IMAGE_OPTICS]) {
        if (!limited_mode(i, &w, &h)) return 0;
        devmode(o, wide, w, h);
    } else if (i == ~1u || i == n) devmode(o, wide, first_w, first_h);
    else if (i < n) devmode(o, wide, modes[i][0], modes[i][1]);
    else if (own_mode(i - n - 1, &w, &h)) devmode(o, wide, w, h);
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
        if (image_level[IMAGE_OPTICS] && (w > first_w || h > first_h)) return (u32)-2;
        bool initial = image_level[IMAGE_OPTICS] && w == first_w && h == first_h;
        if ((!initial && (w < 320 || h < 200)) || w > 8192 || h > 8192) return (u32)-2; // DISP_CHANGE_BADMODE
    }
    if (!(flags & 2)) gui_set_mode(w, h); // CDS_TEST thì chỉ hỏi
    return 0;
}
API(user32_ChangeDisplaySettingsA) { return change_settings(P(u8, 0), false, U32(1)); }
API(user32_ChangeDisplaySettingsW) { return change_settings(P(u8, 0), true, U32(1)); }
API(user32_ChangeDisplaySettingsExA) { if (!display_matches(P(u8, 0), false)) return (u32)-5; return change_settings(P(u8, 1), false, U32(3)); }
API(user32_ChangeDisplaySettingsExW) { if (!display_matches(P(u8, 0), true)) return (u32)-5; return change_settings(P(u8, 1), true, U32(3)); }
static void put_ascii(u8 *o, const char *s, bool wide) { for (size_t i = 0; i <= strlen(s); i++) if (wide) o[i * 2] = (u8)s[i], o[i * 2 + 1] = 0; else o[i] = (u8)s[i]; }
static u64 enum_devices(Cpu *c, bool wide) { // DISPLAY_DEVICE
    u8 *out = P(u8, 2); const size_t k = wide ? 2 : 1;
    const u32 flags = arg(c, 0) ? 3 : 5; // active + attached monitor, or attached + primary adapter
    if (U32(1) || !out || !display_matches(P(u8, 0), wide)) return 0;
    u32 capacity;
    memcpy(&capacity, out, sizeof capacity);
    if (capacity <= 4) return 1;
    u8 temp[840];
    u8 *o = capacity < 8 + 416 * k ? temp : out;
    memset(o + 4, 0, 416 * k + 4);
    put_ascii(o + 4, arg(c, 0) ? "\\\\.\\DISPLAY1\\Monitor0" : display_name, wide);
    memcpy(o + 4 + 160 * k, &flags, 4);
    if (arg(c, 0)) {
        put_ascii(o + 4 + 32 * k, "Vigil Monitor", wide);
        put_ascii(o + 8 + 160 * k, "MONITOR\\Default_Monitor\\{4d36e96e-e325-11ce-bfc1-08002be10318}\\0001", wide);
    } else { // như Windows: đúng tên và mã card mà D3D9, DXGI và registry khai
        const VigilGpuProfile *g = vigil_gpu_profile(); char text[128];
        snprintf(text, sizeof text, "%s", g->name); put_ascii(o + 4 + 32 * k, text, wide);
        put_ascii(o + 8 + 160 * k, g->hardware, wide);
        put_ascii(o + 8 + 288 * k, "\\Registry\\Machine\\System\\CurrentControlSet\\Control\\Class\\{4d36e968-e325-11ce-bfc1-08002be10318}\\0000", wide);
    }
    if (o == temp) memcpy(out + 4, temp + 4, capacity - 4);
    return 1;
}
API(user32_EnumDisplayDevicesA) { return enum_devices(c, false); }
API(user32_EnumDisplayDevicesW) { return enum_devices(c, true); }
enum { MONITOR = 0x10002 };
// Cùng LUID với bộ điều hợp mặc định của DXGI.
enum { DISPLAY_LUID = 0x5647 };
static bool display_flags(u32 f) {
    u32 kind = f & 7;
    return (kind == 1 || kind == 2 || kind == 4) && !(f & ~0x77u) && (!(f & 0x20) || kind == 2);
}
API(user32_GetDisplayConfigBufferSizes) {
    if (!display_flags(U32(0)) || !arg(c, 1) || !arg(c, 2)) return 87;
    *P(u32, 1) = 1; *P(u32, 2) = 2;
    return 0;
}
static void display_signal(u32 *s, u32 w, u32 h) {
    u64 rate = (u64)w * h * 60;
    memcpy(s, &rate, 8);
    s[2] = h * 60; s[3] = 1; s[4] = 60; s[5] = 1;
    s[6] = s[8] = w; s[7] = s[9] = h; s[10] = 255; s[11] = 1;
}
API(user32_QueryDisplayConfig) {
    u32 f = U32(0), *np = P(u32, 1), *path = P(u32, 2), *nm = P(u32, 3), *mode = P(u32, 4);
    if (!display_flags(f) || !np || !nm || !path || !mode || !!(f & 4) != !!arg(c, 5)) return 87;
    if (*np < 1 || *nm < 2) return 122;
    screen_init(); gui_lock(); u32 w = screen_w, h = screen_h; gui_unlock();
    // DISPLAYCONFIG_PATH_INFO 72 byte, hai DISPLAYCONFIG_MODE_INFO 64 byte.
    memset(path, 0, 72); memset(mode, 0, 128);
    path[0] = path[5] = DISPLAY_LUID;
    path[4] = path[8] = path[10] = path[11] = path[13] = path[14] = path[15] = path[16] = path[17] = 1;
    path[9] = 5; path[12] = 60;
    mode[0] = 1; mode[2] = DISPLAY_LUID; mode[4] = w; mode[5] = h; mode[6] = 4;
    mode[16] = 2; mode[18] = DISPLAY_LUID;
    display_signal(mode + 20, w, h);
    if (f & 4) *P(u32, 5) = 1;
    *np = 1; *nm = 2;
    return 0;
}
API(user32_DisplayConfigGetDeviceInfo) {
    u32 *p = P(u32, 0);
    if (!p || p[1] < 20 || p[2] != DISPLAY_LUID || p[3] || p[4]) return 87;
    u32 size = p[0] == 1 ? 84 : p[0] == 2 ? 420 : p[0] == 3 ? 80 : p[0] == 4 ? 276 : 0;
    if (!size) return 50;
    if (p[1] < size) return 87;
    memset(p + 5, 0, size - 20);
    switch (p[0]) {
    case 1: put_ascii((u8 *)(p+5), display_name, true); break;
    case 2:
        p[6] = 5;
        put_ascii((u8 *)(p+9), "Vigil Monitor", true);
        put_ascii((u8 *)(p+41), "\\\\.\\DISPLAY1\\Monitor0", true); break;
    case 3:
        first_mode(); p[5] = first_w; p[6] = first_h;
        display_signal(p+8, p[5], p[6]); break;
    case 4: { // adapterDevicePath: đường giao diện GUID_DISPLAY_DEVICE_ARRIVAL của card
        char path[128]; snprintf(path, sizeof path, "\\\\?\\%.80s#{5b45201d-f2f2-4f3b-85bb-30ff1f953599}", vigil_gpu_profile()->instance);
        for (char *q = path + 4; *q; q++) if (*q == '\\') *q = '#';
        put_ascii((u8 *)(p+5), path, true); break;
    }
    }
    return 0;
}
static Rect monitor_bounds(void) {
    screen_init();
    gui_lock();
    Rect bounds = { 0, 0, screen_w, screen_h };
    gui_unlock();
    return bounds;
}
static u64 choose_monitor(Cpu *c, const Rect *area) {
    const u32 flags = U32(1);
    if (flags > 2) { set_err(c, 1004); return 0; } // ERROR_INVALID_FLAGS
    const Rect bounds = monitor_bounds();
    if (flags) return MONITOR; // DEFAULTTOPRIMARY or DEFAULTTONEAREST on one screen
    if (!area) return 0;
    bool hit = rect_empty(*area) ? rect_has(bounds, area->l, area->t) : !rect_empty(rect_and(bounds, *area));
    return hit ? MONITOR : 0;
}
API(user32_MonitorFromWindow) {
    if (U32(1) || !arg(c, 0)) return choose_monitor(c, NULL);
    Rect window;
    if (!gcall(api_address("user32", "GetWindowRect"), 2, arg(c, 0), (u64)&window)) return 0;
    return choose_monitor(c, &window);
}
API(user32_MonitorFromRect) { return choose_monitor(c, P(Rect, 0)); }
API(user32_MonitorFromPoint) {
    i32 x = I32(0), y = (i32)(arg(c, 0) >> 32);
    return choose_monitor(c, &(Rect){ x, y, x, y });
}
static u64 monitor_info(Cpu *c, bool wide) {
    u32 *o = P(u32, 1), one = 1;
    if (!o || (o[0] != 40 && o[0] != (wide ? 104u : 72u))) { set_err(c, 87); return 0; }
    if (U32(0) != MONITOR) { set_err(c, 1461); return 0; }
    const Rect r = monitor_bounds();
    memcpy(o + 1, &r, 16); memcpy(o + 5, &(Rect){ 0, screen_top, r.r, r.b }, 16); memcpy(o + 9, &one, 4);
    if (o[0] != 40) put_ascii((u8 *)(o + 10), display_name, wide);
    return 1;
}
API(user32_GetMonitorInfoA) { return monitor_info(c, false); }
API(user32_GetMonitorInfoW) { return monitor_info(c, true); }
API(user32_EnumDisplayMonitors) {
    u64 dc = arg(c, 0), proc = arg(c, 2), lp = arg(c, 3);
    const Rect *clip = P(Rect, 1);
    Rect r = monitor_bounds();
    if (!proc) { set_err(c, 87); return 0; }
    if (dc && !gcall(api_address("gdi32", "GetClipBox"), 2, dc, (u64)&r)) return 0;
    if (clip) r = rect_and(r, *clip);
    if (rect_empty(r)) return 1;
    return (u32)gcall(proc, 4, (u64)MONITOR, dc, (u64)&r, lp) != 0;
}
bool gui_new_frames(void); int gui_scaled(int v, int dpi); // nt_user.c
static u64 metric(int i) {
    screen_init();
    if (gui_new_frames()) { if (i == 32 || i == 33 || i == 92) return 4; } else if (i == 92) return 0; // EXE đời cũ thấy phần đệm gộp vào khung
    switch (i) { case 0: case 16: case 78: return (u32)screen_w; case 1: case 79: return (u32)screen_h; case 17: return (u32)(screen_h - screen_top) - (screen_top ? 30 : 23); case 4: return screen_top ? 30 : 23; case 59: case 61: return (u32)screen_w + 16; case 60: return (u32)screen_h + 16; case 62: return (u32)(screen_h - screen_top) + 16; default: break; }
    static const u8 v[93] = { [2] = 17, 17, 23, 1, 1, 3, 3, 17, 17, 32, 32, 32, 32, 20, [19] = 1, 17, 17, [28] = 136, 39, 36, 22, 8, 8, 136, 39, 4, 4, 75, 75, [43] = 5, [45] = 2, 2, 160, 28, 16, 16, 23, 22, 22, 19, 19, [57] = 160, 28,
                              [63] = 3, [68] = 4, 4, [71] = 15, 15, [75] = 1, [80] = 1, 1, [91] = 1 };
    return i >= 0 && i < 93 ? v[i] : 0;
}
API(user32_GetSystemMetrics) { return metric(I32(0)); }
API(user32_GetSystemMetricsForDpi) {
    const int i = I32(0), dpi = (int)U32(1); const u64 v = metric(i);
    switch (i) {
    case 2: case 3: case 9: case 10: case 11: case 12: case 13: case 14: case 20: case 21: case 49: case 50: case 52: case 53: case 54: case 55: case 71: case 72: case 92: return (u64)gui_scaled((int)v, dpi);
    case 4: case 15: case 51: return (u64)gui_scaled((int)v - 1, dpi) + 1;       // một điểm viền không phóng
    case 32: case 33: return gui_new_frames() ? (u64)gui_scaled(1, dpi) + 3 : (u64)gui_scaled((int)v, dpi);
    default: return v;
    }
}
API(user32_GetSysColor) { u32 i = U32(0); return i < 31 ? sys_color[i] : 0; }
API(user32_GetSysColorBrush) { return gdi_sys_brush(I32(0)); }
static u64 sys_params(Cpu *c, bool wide) {
    const u32 act = U32(0); u32 *o = P(u32, 2);
    screen_init();
    if ((act > 0x9f && act < 0x1000) || (act > 0x1057 && act < 0x2000) || act > 0x2030 || !act) { set_err(c, wow_on ? 120 : 87); return 0; } // không có lệnh này
    if (!o) return 1;
    switch (act) {
    case 0x30: { Rect r = { 0, screen_top, screen_w, screen_h }; memcpy(o, &r, 16); return 1; }        // vùng làm việc
    case 0x03: o[0] = 6; o[1] = 10; o[2] = 1; return 1;                                       // SPI_GETMOUSE
    case 0x70: *o = 10; return 1;                                                             // tốc độ chuột
    case 0x68: case 0x6c: *o = 3; return 1;                                                   // số dòng, số cột mỗi nấc bánh xe
    case 0x66: case 0x6a: *o = 400; return 1;                                                 // chờ rê chuột, chờ mở trình đơn con (ms). Windows Forms ném ngoại lệ nếu nhận 0
    case 0x62: case 0x64: *o = 4; return 1;                                                   // khung rê chuột: 4x4 điểm
    case 0x05: case 0x19: case 0x26: case 0x1022: case 0x2006: case 0x200e: *o = 1; return 1; // viền, xuống dòng tên biểu tượng, kéo cả cửa sổ, trình đơn phẳng, bề rộng con nháy, viền tiêu điểm
    case 0x0e: case 0x1b: case 0x44: case 0x46: *o = 0; return 1;                             // giờ chờ bảo vệ màn hình, chiều thả trình đơn, ưu tiên bàn phím, trình đọc màn hình
    case 0x0d: case 0x18: *o = 75; return 1;                                                  // khoảng cách biểu tượng
    case 0x2004: *o = 7; return 1;                                                            // số lần nháy nút trên thanh tác vụ
    case 0x2016: *o = 5; return 1;                                                            // giây hiện thông báo
    case 0x6e: case 0x100e: *o = 1; return 1;                                                 // bảng IME, đổi màu khi rê
    case 0x200a: *o = 2; return 1;                                                            // ClearType
    case 0x1006: case 0x1012: case 0x1014: case 0x1016: case 0x1018: case 0x101a: case 0x103e: case 0x2002: *o = 0; return 1; // hiệu ứng mờ dần, bóng: không vẽ
    case 0x0a: *o = 31; return 1;                                                             // tốc độ lặp phím
    case 0x16: case 0x4a: case 0x100c: case 0x2010: *o = 1; return 1;                         // chờ lặp phím, làm mịn chữ
    case 0x32: case 0x34: case 0x3a: if (o[0] != (act == 0x32 ? 24u : 8u)) return 0; // FILTERKEYS, TOGGLEKEYS, STICKYKEYS
        o[1] = 0; return 1;
    case 0x42: o[1] = 0; return 1;                           // phím dính, tương phản cao: tắt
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
#define GUI_IMG
#include "nt_img.c"

static u64 load_string(Cpu *c, bool wide) { // 16 chuỗi một khối, mỗi chuỗi có độ dài đứng trước
    const u32 id = U32(1); const int cap = I32(3); u32 n;
    const u16 *p = (const u16 *)(const void *)resource(arg(c, 0), 6, (id >> 4) + 1, &n);
    if (!p) { set_err(c, 1814); return 0; }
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
int gui_accel(u64 h, const u8 **e, int *step); // nt_them_cuaso2_win.c: CopyAcceleratorTable
int gui_accel(u64 h, const u8 **e, int *step) { const u64 k = h - 0x70001; if (k >= (u64)accel_n) return -1; *e = accels[k].e; *step = accels[k].step; return accels[k].n; }
static u64 load_accel(Cpu *c, bool wide) { u16 *t; u32 n = 0; u64 id = res_name(arg(c, 1), wide, &t); const u8 *p = resource(arg(c, 0), 9, id, &n); free(t); return accel_add(p, (int)(n / 8), 8); }
API(user32_LoadAcceleratorsA) { return load_accel(c, false); }
API(user32_LoadAcceleratorsW) { return load_accel(c, true); }
API(user32_CreateAcceleratorTableW) { int n = I32(1); if (n < 1 || !P(u8, 0)) { set_err(c, 87); return 0; } u8 *b = n > 0 ? malloc((size_t)n * 6) : NULL; if (b) memcpy(b, P(u8, 0), (size_t)n * 6); u64 h = accel_add(b, n, 6); if (!h) free(b); return h; }
API(user32_TranslateAcceleratorW) {
    const u64 h = arg(c, 0); const u32 k = U32(1) - 0x70001; const u8 *m = P(u8, 2); const u32 msg = rd32(m + 8), key = rd32(m + 16);
    if (k >= (u32)accel_n || (msg != 0x100 && msg != 0x104 && msg != 0x102)) return 0;
    const u8 *s = gui_keys();
    for (int i = 0; i < accels[k].n; i++) {
        const u8 *e = accels[k].e + i * accels[k].step, f = e[0]; // cờ: 1 phím ảo, 4 Shift, 8 Ctrl, 16 Alt
        if (rd16(e + 2) != key || (f & 1) != (msg != 0x102)) continue;
        if (f & 1 && (!(f & 4) != !(s[0x10] & 0x80) || !(f & 8) != !(s[0x11] & 0x80) || !(f & 16) != !(s[0x12] & 0x80))) continue;
        if (!gui_command_off(h, rd16(e + 4))) gui_send(h, 0x111, rd16(e + 4) | 1u << 16, 0, true);
        return 1;
    }
    return 0;
}

// ==== bộ nhớ tạm, trong phạm vi tiến trình ====
typedef struct { u32 fmt; u64 h; bool made; } ClipItem;  // h 0: chủ hẹn dựng sau (WM_RENDERFORMAT), hoặc made: Windows đổi từ dạng khác khi có người hỏi
static ClipItem clip[40]; static int clip_n; static u32 clip_seq = 1;
static u16 *clip_str; // chữ do ô nhập liệu dựng sẵn chép ra
static Thread *clip_thread;
static u64 clip_window, clip_owner;
static bool clip_dirty; static u32 clip_wanted;        // đang nhờ chủ dựng dạng này
static u64 clip_listen[32]; static int clip_listen_n;   // AddClipboardFormatListener
extern u64 user32_IsWindow(Cpu *c);
static u64 gui_error(Cpu *c, u32 error) { set_err(c, error); return 0; }
API(user32_OpenClipboard) {
    u64 h = arg(c, 0);
    gui_lock();
    u32 e = h && !user32_IsWindow(c) ? 1400 :
        clip_thread && (clip_thread != self || clip_window != h) ? 5 : 0;
    if (!e) { clip_thread = self; clip_window = h; }
    gui_unlock();
    return e ? gui_error(c, e) : 1;
}
static bool text_format(u32 f) { return f == 1 || f == 7 || f == 13; }
static int clip_find(u32 f) { for (int i = 0; i < clip_n; i++) if (clip[i].fmt == f) return i; return -1; }
static void clip_closed(void) { // giữ khoá: lúc đóng, chữ được thêm các dạng còn lại và người theo dõi được báo
    clip_thread = NULL; clip_window = 0;
    if (!clip_dirty) return;
    clip_dirty = false;
    bool text = clip_str != NULL;
    for (int i = 0; i < clip_n; i++) text |= text_format(clip[i].fmt);
    static const u32 more[4] = { 13, 16, 1, 7 };            // CF_UNICODETEXT, CF_LOCALE, CF_TEXT, CF_OEMTEXT
    for (int k = 0; k < 4 && text; k++) if (clip_find(more[k]) < 0 && clip_n < 40) clip[clip_n++] = (ClipItem){ more[k], 0, true };
    clip_seq++;
    for (int i = 0; i < clip_listen_n;) if (gui_post(clip_listen[i], 0x31d, 0, 0)) i++; else clip_listen[i] = clip_listen[--clip_listen_n]; // WM_CLIPBOARDUPDATE
}
void clip_thread_exit(Thread *t) {
    gui_lock();
    if (clip_thread == t) clip_closed();
    gui_unlock();
}
API(user32_CloseClipboard) {
    gui_lock();
    bool ok = clip_thread == self;
    if (ok) clip_closed();
    gui_unlock();
    return ok ? 1 : gui_error(c, 1418);
}
API(user32_AddClipboardFormatListener) {
    const u64 h = arg(c, 0); u32 e = 0;
    gui_lock();
    if (!user32_IsWindow(c)) e = 1400;
    for (int i = 0; i < clip_listen_n && !e; i++) if (clip_listen[i] == h) e = 87;
    if (!e && clip_listen_n == 32) e = 8;
    if (!e) clip_listen[clip_listen_n++] = h;
    gui_unlock();
    return e ? gui_error(c, e) : 1;
}
API(user32_RemoveClipboardFormatListener) {
    bool hit = false;
    gui_lock();
    for (int i = 0; i < clip_listen_n && !hit; i++) if (clip_listen[i] == arg(c, 0)) clip_listen[i] = clip_listen[--clip_listen_n], hit = true;
    gui_unlock();
    return hit ? 1 : gui_error(c, 87);
}
API(user32_GetClipboardOwner) { gui_lock(); u64 h = clip_owner; gui_unlock(); return h; }
API(user32_GetOpenClipboardWindow) { gui_lock(); u64 h = clip_window; gui_unlock(); return h; }
static void clip_clear(void) { clip_n = 0; clip_seq++; clip_dirty = true; free(clip_str); clip_str = NULL; }
void clip_put(const u16 *s, int n) { if (clip_thread && clip_thread != self) return; clip_owner = 0; clip_clear(); clip_str = malloc((size_t)(n + 1) * 2); if (clip_str) memcpy(clip_str, s, (size_t)n * 2), clip_str[n] = 0; if (!clip_thread) clip_closed(); }
static u64 clip_global(const void *src, u64 n) {
    const u64 h = kcall("GlobalAlloc", 2, (u64)2, n), p = h ? kcall("GlobalLock", 1, h) : 0;
    if (p) { memcpy((void *)p, src, n); kcall("GlobalUnlock", 1, h); }
    return h;
}
static u64 clip_get(u32 fmt) { // không giữ khoá
    gui_lock();
    int i = clip_find(fmt); bool made = i >= 0 && clip[i].made; u64 h = i >= 0 ? clip[i].h : 0; const u64 owner = clip_owner; const u32 sequence = clip_seq;
    gui_unlock();
    if (h) return h;
    if (i < 0) { gui_lock(); for (int k = 0; k < clip_n && text_format(fmt); k++) made |= text_format(clip[k].fmt); gui_unlock(); if (!made) return 0; } // hỏi dạng chữ khác khi chưa đóng: đổi luôn
    if (!made) { // chủ hẹn dựng sau
        if (!owner) return 0;
        gui_lock(); clip_wanted = fmt; gui_unlock();
        gui_send(owner, 0x305, fmt, 0, true);              // WM_RENDERFORMAT
        gui_lock(); clip_wanted = 0; i = clip_find(fmt); h = i >= 0 ? clip[i].h : 0; gui_unlock();
        return h;
    }
    if (fmt == 16) { const u32 us = 0x409; h = clip_global(&us, 4); }
    else { // đổi giữa CF_TEXT và CF_UNICODETEXT như Windows
        u32 from = 0;
        gui_lock();
        for (int k = 0; k < clip_n && !from; k++) if (text_format(clip[k].fmt) && !clip[k].made) from = clip[k].fmt;
        u16 *s = !from && clip_str ? wdup(clip_str) : NULL;
        gui_unlock();
        if (from) { const u64 g = clip_get(from), p = g ? kcall("GlobalLock", 1, g) : 0; if (p) { s = text_arg(p, from == 13); kcall("GlobalUnlock", 1, g); } }
        if (!s) return 0;
        char *a = fmt == 13 ? NULL : w2adup(s);
        h = clip_global(a ? (void *)a : (void *)s, a ? strlen(a) + 1 : (wlen(s) + 1) * 2);
        free(a); free(s);
    }
    gui_lock();
    if (h && sequence == clip_seq && (i = clip_find(fmt)) >= 0) clip[i].h = h;
    gui_unlock();
    return h;
}
bool clip_text(u16 **out) { u64 h = clip_get(13), p = h ? kcall("GlobalLock", 1, h) : 0; *out = p ? wdup((u16 *)p) : NULL; if (p) kcall("GlobalUnlock", 1, h); return *out != NULL; }
API(user32_EmptyClipboard) {
    gui_lock();
    if (clip_thread != self) { gui_unlock(); return gui_error(c, 1418); }
    const u64 old = clip_owner;
    gui_unlock();
    if (old) gui_send(old, 0x307, 0, 0, true);              // WM_DESTROYCLIPBOARD
    gui_lock(); clip_owner = clip_window; clip_clear(); gui_unlock();
    return 1;
}
API(user32_SetClipboardData) {
    const u32 f = U32(0);
    gui_lock();
    const bool answer = clip_wanted && clip_wanted == f;    // chủ trả lời WM_RENDERFORMAT, không cần mở bộ nhớ tạm
    if (clip_thread != self && !answer) { gui_unlock(); return gui_error(c, 1418); }
    int i = clip_find(f);
    if (i < 0) i = clip_n;
    if (i >= 36) { gui_unlock(); return gui_error(c, 8); }
    clip[i] = (ClipItem){ f, arg(c, 1), false };
    clip_n = MAX(clip_n, i + 1);
    if (!answer) clip_seq++, clip_dirty = true;
    gui_unlock();
    return arg(c, 1);
}
API(user32_GetClipboardData) { gui_lock(); bool ok = clip_thread == self; gui_unlock(); if (!ok) return gui_error(c, 1418); const u64 h = clip_get(U32(0)); return h ? h : gui_error(c, 1168); }
API(user32_IsClipboardFormatAvailable) { gui_lock(); const bool r = clip_find(U32(0)) >= 0; gui_unlock(); return r; }
API(user32_CountClipboardFormats) { gui_lock(); const int n = clip_n; gui_unlock(); return (u64)n; }
API(user32_EnumClipboardFormats) {
    gui_lock();
    const bool ok = clip_thread == self; const int i = U32(0) ? clip_find(U32(0)) : -1; const u32 r = ok && (i >= 0 || !U32(0)) && i + 1 < clip_n ? clip[i + 1].fmt : 0;
    gui_unlock();
    if (!ok) return gui_error(c, 1418);
    if (!r) set_err(c, 0);
    return r;
}
API(user32_GetClipboardSequenceNumber) { gui_lock(); const u32 r = clip_seq; gui_unlock(); return r; }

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
API(user32_SystemParametersInfoForDpi) { return sys_params(c, true); }
API(user32_GetKeyboardLayoutList) { if (I32(0) > 0 && P(u64, 1)) *P(u64, 1) = 0x04090409; return 1; }
API(user32_GetKeyboardLayoutNameA) { put_ascii(P(u8, 0), "00000409", false); return 1; }
API(user32_GetKeyboardLayoutNameW) { put_ascii(P(u8, 0), "00000409", true); return 1; }
API(user32_GetKeyboardType) { return U32(0) == 0 ? 4 : U32(0) == 2 ? 12 : 0; }
static u32 pad_mask(void);
enum { RAW_PAD = 0x10011 };                          // tay cầm số k: RAW_PAD + 2k
void gui_raw_device(u16 usage, u64 device, bool on); // nt_user.c: WM_INPUT_DEVICE_CHANGE
void gui_raw_pads(void);
void gui_raw_pads(void) { const u32 m = pad_mask(); for (u64 k = 0; k < 4; k++) if (m >> k & 1) gui_raw_device(5, RAW_PAD + 2 * k, true); }
API(user32_GetRawInputDeviceList) { // RAWINPUTDEVICELIST: handle, loại
    u32 *n = P(u32, 1); u64 *o = P(u64, 0);
    if (!n || U32(2) != 16) { set_err(c, 87); return ~0u; }
    const u32 pads = pad_mask(), all = 2 + (u32)__builtin_popcount(pads);
    if (!o || *n < all) { if (o) set_err(c, 122); *n = all; return o ? ~0u : 0; }
    o[0] = 0x10001; o[1] = 0; o[2] = 0x10003; o[3] = 1;
    for (u32 k = 0, at = 4; k < 4; k++) if (pads >> k & 1) o[at++] = RAW_PAD + 2 * k, o[at++] = 2; // RIM_TYPEHID
    return all;
}
static u64 raw_info(Cpu *c, bool wide) { // (thiết bị, lệnh, *ra, *cỡ)
    const u32 pad = (U32(0) - RAW_PAD) / 2; const bool hid = U32(0) >= RAW_PAD && !((U32(0) - RAW_PAD) & 1) && pad < 4 && pad_mask() >> pad & 1;
    const bool kb = U32(0) == 0x10003; const u32 cmd = U32(1); u32 *size = P(u32, 3); u8 *o = P(u8, 2);
    char ig[96]; snprintf(ig, sizeof ig, "\\\\?\\HID#VID_045E&PID_028E&IG_%02u#vigil#{4d1e55b2-f16f-11cf-88cb-001111000030}", pad); // IG_: tay cầm XInput, như gui_pads_watch
    const char *s = hid ? ig : kb ? "\\\\?\\ROOT#VIGIL_KEYBOARD#0000#{884b96c3-56ef-11d1-bc8c-00a0c91405dd}" : "\\\\?\\ROOT#VIGIL_MOUSE#0000#{378de44c-56ef-11d1-bc8c-00a0c91405dd}"; // đúng tên trong setupapi
    const u32 v[8] = { 32, kb, kb ? 4 : 2, kb ? 0 : 5, kb, kb ? 12 : 0, 3, 104 }, vh[8] = { 32, 2, 0x45e, 0x28e, 0x114, 1 | 5 << 16 }; // RID_DEVICE_INFO_HID: hãng, mã, đời, trang 1 usage 5
    if (!size || (cmd != 0x20000007 && cmd != 0x2000000b && cmd != 0x20000005)) { set_err(c, 87); return ~0u; }
    if (!kb && !hid && U32(0) != 0x10001) { set_err(c, 6); return ~0u; }
    if (cmd == 0x20000005) {
        const char *enabled = getenv("VIGIL_HID_REPORTS");
        if (hid || !enabled || strcmp(enabled, "1")) { *size = 0; return 0; }
        VgHidDesc d = { VG_HID_MAGIC, kb ? 2u : 1u };
        if (!o || *size < sizeof d) { *size = sizeof d; if (o) set_err(c, 122); return o ? ~0u : 0; }
        memcpy(o, &d, sizeof d);
        *size = sizeof d;
        return sizeof d;
    }
    const u32 need = cmd == 0x20000007 ? (u32)strlen(s) + 1 : 32;
    if (!o || *size < need) { *size = need; if (o) set_err(c, 122); return o ? ~0u : 0; }
    if (cmd == 0x20000007) put_ascii(o, s, wide); else memcpy(o, hid ? vh : v, 32);
    return need;
}
API(user32_GetRawInputDeviceInfoA) { return raw_info(c, false); }
API(user32_GetRawInputDeviceInfoW) { return raw_info(c, true); }
typedef struct Station { struct Station *next; u64 h; char *name; } Station;
static Station interactive = { NULL, 0x80, "WinSta0" };
static Station *stations = &interactive, *current_station = &interactive;
static u64 station_next = 0x71000;
static Station *station_find(u64 h) {
    for (Station *p = stations; p; p = p->next) if (p->h == h) return p;
    return NULL;
}
static u64 station_open(Cpu *c, bool wide, bool create) {
    char *name = !arg(c, 0) ? NULL : wide ? w2adup(P(u16, 0)) : strdup(P(char, 0));
    if (!name || !*name || strchr(name, '\\')) { free(name); return gui_error(c, 87); }
    gui_lock();
    Station *p = stations;
    while (p && strcasecmp(name, p->name)) p = p->next;
    u32 error = !p && !create ? 2 : 0;
    Station *item = error ? NULL : malloc(sizeof *item);
    u64 h = 0;
    if (item) {
        h = ++station_next;
        *item = (Station){ stations, h, name };
        stations = item;
    }
    gui_unlock();
    if (!h) { free(name); return gui_error(c, error ? error : 8); }
    return h;
}
API(user32_CreateWindowStationW) { return station_open(c, true, true); }
API(user32_OpenWindowStationW) { return station_open(c, true, false); }
API(user32_OpenWindowStationA) { return station_open(c, false, false); }
API(user32_GetProcessWindowStation) { gui_lock(); u64 h = current_station->h; gui_unlock(); return h; }
API(user32_SetProcessWindowStation) {
    gui_lock();
    Station *p = station_find(arg(c, 0));
    bool ok = p != NULL;
    if (ok) current_station = p;
    gui_unlock();
    return ok ? 1 : gui_error(c, 6);
}
API(user32_CloseWindowStation) {
    gui_lock();
    Station **q = &stations;
    while (*q && (*q)->h != arg(c, 0)) q = &(*q)->next;
    Station *p = *q;
    u32 e = !p ? 6 : p == &interactive || p == current_station ? 170 : 0;
    if (!e) { *q = p->next; free(p->name); free(p); }
    gui_unlock();
    return e ? gui_error(c, e) : 1;
}
static u64 object_info(Cpu *c, bool wide) { // tên của desktop hay window station; UOI_FLAGS: phiên có người dùng
    u32 k = U32(1), cap = U32(3), *need = P(u32, 4);
    gui_lock();
    Station *p = station_find(arg(c, 0));
    const char *name = p ? p->name : "Default";
    u16 *text = wide && k == 2 ? a2wdup(name) : NULL;
    u32 flags[3] = { 0, 0, !strcasecmp(name, "WinSta0") };
    u32 n = k == 1 ? 12 : k != 2 ? 0 : wide ? (text ? (u32)(wlen(text)+1)*2 : 0) : (u32)strlen(name)+1;
    if (need) *need = n;
    bool ok = n && cap >= n && arg(c, 2);
    if (ok) memcpy(P(void, 2), k == 1 ? (const void *)flags : wide ? (const void *)text : (const void *)name, n);
    free(text);
    gui_unlock();
    return ok ? 1 : gui_error(c, n ? 122 : 87);
}
API(user32_GetUserObjectInformationA) { return object_info(c, false); }
API(user32_GetUserObjectInformationW) { return object_info(c, true); }

// ==== các DLL nhỏ ====
static _Atomic i32 process_dpi;
static _Thread_local i32 thread_dpi;
enum { DPI_INHERIT = 0x6010 };                       // SetThreadDpiAwarenessContext trả số này trừ v khi luồng đang theo tiến trình: đặt lại nó là bỏ phần riêng của luồng
static i32 dpi_plain(i32 v) { return v > DPI_INHERIT && v <= DPI_INHERIT + 5 ? DPI_INHERIT - v : v; }
static bool dpi_valid(i32 v) { v = dpi_plain(v); return v >= -5 && v <= -1; }
static i32 dpi_level(i32 v) { v = dpi_plain(v); return v == -3 || v == -4 ? 2 : v == -2 ? 1 : 0; }
static i32 dpi_process(void) { i32 v = process_dpi; return v ? v : -1; }
static i32 dpi_thread(void) { return thread_dpi ? thread_dpi : dpi_process(); }
static bool dpi_set(i32 v) { i32 zero = 0; return atomic_compare_exchange_strong(&process_dpi, &zero, v); }
API(user32_IsProcessDPIAware) { return dpi_level(dpi_process()) != 0; }
API(user32_SetProcessDPIAware) {
    return dpi_set(-2) || dpi_level(dpi_process()) ? 1 : gui_error(c, 5);
}
API(user32_SetProcessDpiAwarenessContext) {
    if (!dpi_valid(I32(0))) return gui_error(c, 87);
    return dpi_set(dpi_plain(I32(0))) ? 1 : gui_error(c, 5);
}
API(user32_GetDpiAwarenessContextForProcess) { return (u64)dpi_process(); }
API(user32_GetThreadDpiAwarenessContext) { return (u64)dpi_thread(); }
i32 gui_dpi_now(void);
i32 gui_dpi_now(void) { return dpi_thread(); }
u32 gui_window_dpi(u64 h, i32 *context);             // nt_user.c
API(user32_GetWindowDpiAwarenessContext) { i32 v; return gui_window_dpi(arg(c, 0), &v) ? (u64)(i64)v : gui_error(c, 1400); }
API(user32_GetDpiForWindow) { const u32 v = gui_window_dpi(arg(c, 0), NULL); return v ? v : gui_error(c, 87); }
API(user32_GetDpiFromDpiAwarenessContext) { return !dpi_valid(I32(0)) || dpi_level(I32(0)) == 2 ? 0 : 96; } // theo từng màn hình thì không có một số chung
API(user32_SetThreadDpiAwarenessContext) {
    if (!dpi_valid(I32(0))) return gui_error(c, 87);
    const i32 prev = thread_dpi ? thread_dpi : DPI_INHERIT - dpi_process(); thread_dpi = I32(0) > 0 ? 0 : I32(0); return (u64)(i64)prev;
}
API(user32_GetAwarenessFromDpiAwarenessContext) { return dpi_valid(I32(0)) ? (u32)dpi_level(I32(0)) : ~0u; }
API(user32_IsValidDpiAwarenessContext) { return dpi_valid(I32(0)); }
API(user32_AreDpiAwarenessContextsEqual) { return dpi_valid(I32(0)) && dpi_plain(I32(0)) == dpi_plain(I32(1)); }
API(shcore_GetProcessDpiAwareness) {
    if (!arg(c, 1)) return 0x80070057u;
    *P(u32, 1) = (u32)dpi_level(dpi_process()); return 0;
}
API(shcore_SetProcessDpiAwareness) {
    if (U32(0) > 2) return 0x80070057u;
    return dpi_set(-1 - I32(0)) ? 0 : 0x80070005u;
}
API(user32_DisableProcessWindowsGhosting) {
    static _Atomic bool disabled;
    atomic_store(&disabled, true); // Engine không dựng cửa sổ thay thế khi ứng dụng bận.
    return 0;
}
API(shcore_GetDpiForMonitor) { if (U32(1) > 2) return 0x80070057u; if (U32(0) != MONITOR) return 0x80070006u; if (!P(u32, 2) || !P(u32, 3)) return 0x800701e7u; *P(u32, 2) = 96; *P(u32, 3) = 96; return 0; }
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
typedef struct Period { struct Period *next; u32 ms, count; } Period;
static Period *periods;
static _Atomic u32 period_ticks = 156250;
u32 winmm_period_ticks(void) { return atomic_load(&period_ticks); }
static u64 timer_period(u32 ms, bool begin) {
    if (!ms) return 97;
    gui_lock();
    Period **p = &periods;
    while (*p && (*p)->ms != ms) p = &(*p)->next;
    if (begin && !*p) {
        *p = calloc(1, sizeof **p);
        if (*p) (*p)->ms = ms;
    }
    bool ok = *p != NULL;
    if (ok && begin) (*p)->count++;
    else if (ok && !--(*p)->count) { Period *old = *p; *p = old->next; free(old); }
    if (ok) {
        u32 ticks = 156250;
        for (Period *it = periods; it; it = it->next)
            if (it->ms <= 15 && it->ms * 10000 < ticks) ticks = it->ms * 10000;
        atomic_store(&period_ticks, ticks);
    }
    gui_unlock();
    return ok ? 0 : 97;
}
API(winmm_timeBeginPeriod) { return timer_period(U32(0), true); }
API(winmm_timeEndPeriod) { return timer_period(U32(0), false); }
// WinMM's public counter follows GetTickCount, including device suspend.
// The event queue below still uses CLOCK_MONOTONIC for its timed waits.
static u32 mm_uptime_ms(void) {
    struct timespec t;
    clock_gettime(CLOCK_BOOTTIME, &t);
    return (u32)((u64)t.tv_sec * 1000 + (u64)t.tv_nsec / 1000000);
}
API(winmm_timeGetTime) { return mm_uptime_ms(); }
API(winmm_timeGetSystemTime) { u32 *o = P(u32, 0); o[0] = 1; o[1] = mm_uptime_ms(); return 0; }
API(winmm_timeGetDevCaps) { u32 *o = P(u32, 0); if (!o || U32(1) < 8) return 97; o[0] = 1; o[1] = 1000000; return 0; }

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
enum { EVENTS = 16 }; // Windows cũng chỉ cho 16 cái mỗi chương trình
static Event events[EVENTS]; static u32 event_ids, event_running; static bool event_thread;
static void event_loop(void *p) {
    (void)p;
    kcall("SetThreadPriority", 2, kcall("GetCurrentThread", 0), (u64)15);
    pthread_mutex_lock(&mm_lock);
    for (;;) {
        double now = screen_ms(), next = 1e18;
        Event *e = NULL;
        for (int i = 0; i < EVENTS; i++) if (events[i].id && events[i].due < next) next = events[i].due, e = &events[i];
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
    const u32 delay = U32(0), flags = U32(4); const u64 proc = arg(c, 2), user = arg(c, 3);
    u32 id = 0;
    if (!delay || delay > 1000000) return 0;
    pthread_mutex_lock(&mm_lock);
    const bool start = !event_thread;
    event_thread = true;
    for (int i = 0; i < EVENTS && !id && proc; i++) if (!events[i].id) { events[i] = (Event){ id = ++event_ids, delay, flags, proc, user, screen_ms() + delay }; break; }
    pthread_cond_signal(&mm_cv);
    pthread_mutex_unlock(&mm_lock);
    if (start && !thread_start_host(event_loop, NULL)) { pthread_mutex_lock(&mm_lock); event_thread = false; memset(events, 0, sizeof(events)); id = 0; pthread_mutex_unlock(&mm_lock); }
    return id;
}
API(winmm_timeKillEvent) {
    const u32 id = U32(0); bool hit = !id;
    pthread_mutex_lock(&mm_lock);
    for (int i = 0; i < EVENTS; i++) if (id && events[i].id == id) { hit = true; if (events[i].flags & 0x100 && event_running == id) mm_wait(&mm_idle, screen_ms() + 100); events[i].id = 0; } // TIME_KILL_SYNCHRONOUS
    pthread_mutex_unlock(&mm_lock);
    return hit ? 0 : 97;
}

// ==== hàm trả một hằng số ====
static u64 r0(__attribute__((unused)) Cpu *c) { return 0; }
static u64 r7(__attribute__((unused)) Cpu *c) { return 7; } // GetThemeAppProperties: cho phép giao diện mới ở viền, ô điều khiển và trang web, như mọi chương trình trên Windows 11. WinForms dựa vào đó để chọn hộp mở tệp kiểu mới
static u64 r1(__attribute__((unused)) Cpu *c) { return 1; }
static u64 r16(__attribute__((unused)) Cpu *c) { return 16; }
static u64 r96(__attribute__((unused)) Cpu *c) { return 96; }
static _Atomic u32 blink_ms = 530; _Atomic u32 gui_double_ms = 500; // nt_user.c đọc gui_double_ms
API(user32_GetCaretBlinkTime) { (void)c; return blink_ms; }
API(user32_SetCaretBlinkTime) { blink_ms = U32(0); return 1; }
u32 gui_blink_ms(void);
u32 gui_blink_ms(void) { const u32 v = blink_ms; return v && v < 60000 ? v : 1u << 30; } // INFINITE: không nháy
API(user32_GetDoubleClickTime) { (void)c; return gui_double_ms; }
API(user32_SetDoubleClickTime) { gui_double_ms = U32(0) ? MIN(U32(0), 5000u) : 500; return 1; }
API(user32_AttachThreadInput) { const u32 a = U32(0), b = U32(1); if (a == b || !a || !b) return gui_error(c, 87); return 1; } // mọi luồng ở đây vốn chung trạng thái phím và tiêu điểm
static u64 rcodepage(__attribute__((unused)) Cpu *c) { return 437; }
static u64 rlayout(__attribute__((unused)) Cpu *c) { return 0x04090409; }
static u64 rmenu(__attribute__((unused)) Cpu *c) { static u32 n; return 0x50010 + 16 * (++n & 0xfff); }
static u64 rhook(__attribute__((unused)) Cpu *c) { return 0x90001; }
static u64 rdesk(__attribute__((unused)) Cpu *c) { return 0x84; }
static u64 rfail(__attribute__((unused)) Cpu *c) { return 0x80004005u; }                      // E_FAIL
// ==== tay cầm: XInput và joy* của winmm, cùng đọc screen_pad_read ====
typedef struct { u16 buttons; u8 trig[2]; i16 axis[4]; } XPad; // XINPUT_GAMEPAD
static _Atomic bool pad_muted;                                  // XInputEnable(FALSE): cần về giữa, không rung
static u32 pad_get(u32 i, u32 *packet, XPad *pad) { // mã lỗi Windows
    if (i > 3) return 160; // ERROR_BAD_ARGUMENTS
    if (!screen_pad_read((int)i, packet, pad)) return 1167; // ERROR_DEVICE_NOT_CONNECTED
    if (pad_muted) *pad = (XPad){ 0 };
    return 0;
}
static u32 pad_mask(void) { u32 m = 0, n; XPad p; for (int i = 0; i < 4; i++) if (screen_pad_read(i, &n, &p)) m |= 1u << i; return m; }
static u64 pad_here(Cpu *c) { u32 n; XPad pad; return pad_get(U32(0), &n, &pad); }
static u64 pad_state_of(Cpu *c, bool guide) { u32 n = 0; XPad pad; if (!arg(c, 1)) return 160; const u32 e = pad_get(U32(0), &n, &pad); if (e) return e; if (!guide) pad.buttons &= (u16)~0x400; memcpy(P(u8, 1), &n, 4); memcpy(P(u8, 1) + 4, &pad, 12); if (!pad_muted) tap_pad_seen(I32(0), n); return 0; }
static u64 pad_state(Cpu *c) { return pad_state_of(c, false); }
static u64 pad_state_ex(Cpu *c) { return pad_state_of(c, true); } // có cả nút giữa
static u64 pad_rumble(Cpu *c) { const u64 e = pad_here(c); if (!arg(c, 1)) return 160; if (!e && !pad_muted) screen_pad_rumble(I32(0), P(u16, 1)[0], P(u16, 1)[1]); return e; }
static u64 pad_enable(Cpu *c) { pad_muted = !U32(0); if (pad_muted) for (int i = 0; i < 4; i++) screen_pad_rumble(i, 0, 0); return 0; }
static u64 pad_caps(Cpu *c) { // tay cầm thường, đủ nút, cần và rung
    static const u8 caps[20] = { 1, 1, 1, 0, 0xff, 0xf3, 0xff, 0xff, 0xc0, 0xff, 0xc0, 0xff, 0xc0, 0xff, 0xc0, 0xff, 0xff, 0xff, 0xff, 0xff };
    if (!arg(c, 2) || U32(1) > 1) return 160; // chỉ có XINPUT_FLAG_GAMEPAD
    u64 e = pad_here(c); if (!e) memcpy(P(u8, 2), caps, 20); return e;
}
static u64 pad_battery(Cpu *c) { u64 e = pad_here(c); if (!arg(c, 2)) return 160; if (!e) { P(u8, 2)[0] = 1; P(u8, 2)[1] = 3; } return e; } // cắm dây, đầy
static u64 pad_key(Cpu *c) { // (số hoặc 255, dành riêng, XINPUT_KEYSTROKE): so với lần hỏi trước, giữ thì lặp như bàn phím
    static const u16 bit_vk[16] = { 0x5810, 0x5811, 0x5812, 0x5813, 0x5814, 0x5815, 0x5816, 0x5817, 0x5805, 0x5804, 0, 0, 0x5800, 0x5801, 0x5802, 0x5803 };
    static struct { u64 held; double next[34]; } was[4]; static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
    u8 *o = P(u8, 2); const u32 want = U32(0); u32 err = want == 255 ? 4306 : 1167;
    if (!o || (want > 3 && want != 255)) return 160;
    for (u32 i = want == 255 ? 0 : want; i < (want == 255 ? 4 : want + 1); i++) {
        u32 n; XPad p;
        if (pad_get(i, &n, &p)) continue;
        if (!pad_muted) tap_pad_seen((int)i, n);
        err = 4306; // ERROR_EMPTY
        u64 now = p.buttons & 0xf3ffu; u16 vk[34] = { 0 };
        memcpy(vk, bit_vk, sizeof(bit_vk));
        for (int k = 0; k < 2; k++) { vk[16 + k] = (u16)(0x5806 + k); if (p.trig[k] > 30) now |= 1ull << (16 + k); }
        for (int k = 0; k < 2; k++) { // hướng cần: lên, xuống, phải, trái, rồi bốn góc
            const int x = p.axis[k * 2], y = p.axis[k * 2 + 1], dx = x > 7849 ? 1 : x < -7849 ? -1 : 0, dy = y > 7849 ? 1 : y < -7849 ? -1 : 0;
            static const i8 slot[3][3] = { { 7, 1, 6 }, { 3, -1, 2 }, { 4, 0, 5 } }; // [dy + 1][dx + 1]
            for (int s = 0; s < 8; s++) vk[18 + k * 8 + s] = (u16)(0x5820 + k * 16 + s);
            if (slot[dy + 1][dx + 1] >= 0) now |= 1ull << (18 + k * 8 + slot[dy + 1][dx + 1]);
        }
        const double t = screen_ms();
        pthread_mutex_lock(&mu);
        for (int b = 0; b < 34; b++) {
            const bool down = now >> b & 1, old = was[i].held >> b & 1; u16 flags;
            if (down && !old) flags = 1, was[i].next[b] = t + 400;                          // XINPUT_KEYSTROKE_KEYDOWN
            else if (!down && old) flags = 2;                                               // KEYUP
            else if (down && t >= was[i].next[b]) flags = 5, was[i].next[b] = t + 100;      // giữ: KEYDOWN | REPEAT
            else continue;
            if (down) was[i].held |= 1ull << b; else was[i].held &= ~(1ull << b);
            pthread_mutex_unlock(&mu);
            const u16 v[3] = { vk[b], 0, flags };
            memcpy(o, v, 6); o[6] = (u8)i; o[7] = 0;
            return 0;
        }
        pthread_mutex_unlock(&mu);
    }
    return err;
}
static u64 pad_audio(Cpu *c) { u64 e = pad_here(c); if (!e) { if (P(u32, 2)) *P(u32, 2) = 0; if (P(u32, 4)) *P(u32, 4) = 0; } return e; }
static u64 pad_guids(Cpu *c) { u64 e = pad_here(c); if (!e) { if (P(u8, 1)) memset(P(u8, 1), 0, 16); if (P(u8, 2)) memset(P(u8, 2), 0, 16); } return e; }
static u64 joy_pos(Cpu *c) { // JOYINFO: X, Y, Z, bốn nút đầu
    u32 n, *o = P(u32, 1); XPad p;
    if (U32(0) > 15 || !o) return 165; // JOYERR_PARMS
    if (pad_get(U32(0), &n, &p)) return 165; // Windows 11 trả JOYERR_PARMS, không phải UNPLUGGED, khi không có cần nào
    o[0] = (u32)(p.axis[0] + 32768); o[1] = (u32)(32767 - p.axis[1]); o[2] = (u32)(32767 + (p.trig[0] - p.trig[1]) * 32767 / 255); o[3] = p.buttons >> 12;
    if (!pad_muted) tap_pad_seen(I32(0), n);
    return 0;
}
static u64 joy_pos_ex(Cpu *c) { // JOYINFOEX 52 byte
    static const u16 bit[10] = { 0x1000, 0x2000, 0x4000, 0x8000, 0x100, 0x200, 0x20, 0x10, 0x40, 0x80 };
    static const u16 hat[16] = { 65535, 0, 18000, 65535, 27000, 31500, 22500, 27000, 9000, 4500, 13500, 9000, 65535, 0, 18000, 65535 };
    u32 n, *o = P(u32, 1), b = 0; XPad p;
    if (U32(0) > 15 || !o || o[0] < 52) return 165;
    if (pad_get(U32(0), &n, &p)) return 165; // Windows 11 trả JOYERR_PARMS, không phải UNPLUGGED, khi không có cần nào
    for (int i = 0; i < 10; i++) if (p.buttons & bit[i]) b |= 1u << i;
    const u32 v[10] = { (u32)(p.axis[0] + 32768), (u32)(32767 - p.axis[1]), (u32)(32767 + (p.trig[0] - p.trig[1]) * 32767 / 255), (u32)(p.axis[3] * -1 + 32767), (u32)(p.axis[2] + 32768), 0, b, (u32)__builtin_popcount(b), hat[p.buttons & 15], 0 };
    memcpy(o + 2, v, 40); o[12] = 0;
    if (!pad_muted) tap_pad_seen(I32(0), n);
    return 0;
}
static u64 joy_caps(Cpu *c, bool wide) { // JOYCAPS
    u8 *o = P(u8, 1); const u32 full = wide ? 728 : 404; const size_t k = wide ? 2 : 1; u8 b[728] = { 0 }; u32 n; XPad p;
    if (U32(0) > 15) return 6; // MMSYSERR_NODRIVER
    if (!o) return 165;
    if (pad_get(U32(0), &n, &p)) return 165; // Windows 11 trả JOYERR_PARMS, không phải UNPLUGGED, khi không có cần nào
    const u16 id[2] = { 0x45e, 0x28e }; const u32 v[19] = { 0, 65535, 0, 65535, 0, 65535, 10, 10, 1000, 0, 65535, 0, 65535, 0, 0, 0, 0, 0x1f, 6 }, tail[2] = { 5, 32 }; // Z, R, U, POV bốn hướng và tám hướng
    memcpy(b, id, 4); put_ascii(b + 4, "Microsoft PC-joystick driver", wide); memcpy(b + 4 + 32 * k, v, 76); memcpy(b + 80 + 32 * k, tail, 8);
    memcpy(o, b, MIN(U32(2), full));
    return 0;
}
static u64 joy_caps_a(Cpu *c) { return joy_caps(c, false); }
static u64 joy_caps_w(Cpu *c) { return joy_caps(c, true); }
// ==== phần hay dùng còn lại của user32 ====
API(user32_EnumDisplaySettingsExA) { return enum_settings(c, false); }
API(user32_EnumDisplaySettingsExW) { return enum_settings(c, true); }
extern _Atomic u32 gui_last_input;                    // nt_user.c
API(user32_GetLastInputInfo) { u32 *o = P(u32, 0); if (!o || o[0] != 8) return 0; o[1] = gui_last_input ? gui_last_input : (u32)(u64)screen_ms(); return 1; }
API(user32_GetCurrentInputMessageSource) { u32 *o = P(u32, 0); if (!o) return 0; o[0] = 0; o[1] = 0; return 1; } // loại thiết bị, nguồn: không rõ
API(user32_GetPriorityClipboardFormat) {
    const u32 *f = P(u32, 0); u32 r = 0;
    gui_lock();
    if (clip_n) { r = ~0u; for (int i = 0; i < I32(1) && r == ~0u; i++) if (clip_find(f[i]) >= 0) r = f[i]; }
    gui_unlock();
    return r;
}
API(user32_GetGuiResources) { return U32(1) == 0 ? 64 : U32(1) == 1 ? 32 : 0; }
API(user32_IsCharLowerA) { return islower((int)arg(c, 0) & 127) != 0; }
API(user32_IsCharUpperA) { return isupper((int)arg(c, 0) & 127) != 0; }
API(user32_CharToOemW) { const u16 *s = P(u16, 0); w2a(s, -1, P(char, 1), wlen(s) * 3 + 1); return 1; }
API(user32_OemToCharW) { const char *s = P(char, 0); a2w(s, -1, P(u16, 1), strlen(s) + 1); return 1; }
API(user32_CharToOemBuffA) { memmove(P(char, 1), P(char, 0), U32(2)); return 1; }
static u64 icon_info_ex(Cpu *c, bool wide) { // ICONINFOEX: phần đầu như ICONINFO, sau đó là số và tên trong tài nguyên
    extern u64 user32_GetIconInfo(Cpu *); u8 *o = P(u8, 1); u32 size; u8 b[32]; u64 a[4] = { arg(c, 0), (u64)b };
    memcpy(&size, o, 4);
    if (size != (wide ? 1080u : 560u)) { set_err(c, 87); return 0; }
    if (!(u32)gcall(api_address("user32", "GetIconInfo"), 2, a[0], a[1])) return 0;
    memset(o + 4, 0, size - 4); memcpy(o + 4, b, 12); memcpy(o + 16, b + 16, 16);
    return 1;
}
API(user32_GetIconInfoExA) { return icon_info_ex(c, false); }
API(user32_GetIconInfoExW) { return icon_info_ex(c, true); }
API(user32_ExitWindowsEx) { set_err(c, 1314); return 0; } // chương trình không được tắt máy: ERROR_PRIVILEGE_NOT_HELD
API(user32_GetMouseMovePointsEx) { set_err(c, 1171); return ~0u; } // ERROR_POINT_NOT_FOUND
API(user32_EnumDesktopWindows) { return gcall(api_address("user32", "EnumWindows"), 2, arg(c, 1), arg(c, 2)); }
API(user32_CalculatePopupWindowPosition) { // (điểm neo, cỡ, cờ TPM_*, tránh, ra)
    const i32 *p = P(i32, 0), *s = P(i32, 1); const u32 f = U32(2); Rect *o = P(Rect, 4);
    screen_init();
    int x = p[0] - (f & 4 ? s[0] / 2 : f & 8 ? s[0] : 0), y = p[1] - (f & 0x10 ? s[1] / 2 : f & 0x20 ? s[1] : 0);
    x = MAX(MIN(x, screen_w - s[0]), 0); y = MAX(MIN(y, screen_h - s[1]), 0);
    *o = (Rect){ x, y, x + s[0], y + s[1] };
    return 1;
}
API(user32_GetWindowRgnEx) { extern u64 user32_GetWindowRgn(Cpu *); return user32_GetWindowRgn(c); }
API(user32_GetAutoRotationState) { *P(u32, 0) = 0; return 1; }
API(user32_GetDisplayAutoRotationPreferences) { *P(u32, 0) = 0; return 1; }
API(user32_GetPointerDevices) { if (!P(u32, 0)) { set_err(c, 87); return 0; } *P(u32, 0) = 0; return 1; }
API(user32_LoadCursorFromFileA) { set_err(c, 2); return 0; }
API(user32_DrawStateW) { return 0; }

// ---- imm32: engine không có bộ gõ riêng, chữ tiếng Việt đã ghép xong tới thẳng bằng WM_CHAR; ngữ cảnh vẫn phải có thật vì game hỏi rồi mới bật ô nhập ----
static struct { u64 h, ctx; bool open; u32 conv, sentence; } imes[64]; static int ime_n;
static int ime_slot(u64 h) { for (int i = 0; i < ime_n; i++) if (imes[i].h == h) return i; if (ime_n == 64) return -1; imes[ime_n].h = h; imes[ime_n].ctx = 0x60001 + (u64)ime_n; return ime_n++; }
API(imm32_ImmGetContext) { gui_lock(); const int i = arg(c, 0) ? ime_slot(arg(c, 0)) : -1; const u64 r = i < 0 ? 0 : imes[i].ctx; gui_unlock(); return r; }
API(imm32_ImmCreateContext) { static _Atomic u32 n; return 0x61001 + (u64)n++; }
API(imm32_ImmAssociateContext) { gui_lock(); const int i = ime_slot(arg(c, 0)); u64 old = 0; if (i >= 0) old = imes[i].ctx, imes[i].ctx = arg(c, 1); gui_unlock(); return old; }
API(imm32_ImmAssociateContextEx) { gui_lock(); const int i = ime_slot(arg(c, 0)); if (i >= 0) { if (U32(2) & 0x10) imes[i].ctx = 0x60001 + (u64)i; else imes[i].ctx = arg(c, 1); } gui_unlock(); return 1; } // IACE_DEFAULT
static int ime_of(u64 ctx) { for (int i = 0; i < ime_n; i++) if (imes[i].ctx == ctx) return i; return -1; }
static u64 do_ImmGetOpenStatus(Cpu *c) { const int i = ime_of(arg(c, 0)); return i >= 0 && imes[i].open; }
API(imm32_ImmGetOpenStatus) { gui_lock(); u64 v = do_ImmGetOpenStatus(c); gui_unlock(); return v; }
static u64 do_ImmSetOpenStatus(Cpu *c) { const int i = ime_of(arg(c, 0)); if (i < 0) return 0; imes[i].open = U32(1) != 0; return 1; }
API(imm32_ImmSetOpenStatus) { gui_lock(); u64 v = do_ImmSetOpenStatus(c); gui_unlock(); return v; }
static u64 do_ImmGetConversionStatus(Cpu *c) { const int i = ime_of(arg(c, 0)); if (i < 0) return 0; if (P(u32, 1)) *P(u32, 1) = imes[i].conv; if (P(u32, 2)) *P(u32, 2) = imes[i].sentence; return 1; }
API(imm32_ImmGetConversionStatus) { gui_lock(); u64 v = do_ImmGetConversionStatus(c); gui_unlock(); return v; }
static u64 do_ImmSetConversionStatus(Cpu *c) { const int i = ime_of(arg(c, 0)); if (i < 0) return 0; imes[i].conv = U32(1); imes[i].sentence = U32(2); return 1; }
API(imm32_ImmSetConversionStatus) { gui_lock(); u64 v = do_ImmSetConversionStatus(c); gui_unlock(); return v; }
API(imm32_ImmNotifyIME) {
    gui_lock(); bool valid = arg(c, 0) && ime_of(arg(c, 0)) >= 0; gui_unlock();
    // Chữ tới thẳng WM_CHAR, không có bộ gõ để nhận yêu cầu ghép chữ.
    return gui_error(c, valid ? 50 : 6);
}
API(imm32_ImmGetVirtualKey) { return 0xe5; }          // VK_PROCESSKEY: không giữ phím nào

// ---- lưới con trỏ và cảm ứng: chuột là con trỏ số 1 ----
static _Atomic bool mouse_pointer;
API(user32_EnableMouseInPointer) { mouse_pointer = U32(0) != 0; return 1; }
API(user32_IsMouseInPointerEnabled) { return mouse_pointer; }
API(user32_GetPointerType) { if (U32(0) != 1 || !P(u32, 1)) { set_err(c, 87); return 0; } *P(u32, 1) = 4; return 1; } // PT_MOUSE
API(user32_GetPointerInfo) { // POINTER_INFO 96 byte
    u8 *o = P(u8, 1); i32 at[2]; const u8 *k = gui_keys();
    if (U32(0) != 1 || !o) { set_err(c, 87); return 0; }
    gcall(api_address("user32", "GetCursorPos"), 1, (u64)at);
    const u32 fl = 0x2002 | (k[1] & 0x80 ? 0x14 : 0) | (k[2] & 0x80 ? 0x24 : 0), head[4] = { 4, 1, 0, fl }; // INRANGE, PRIMARY; đang chạm và nút nào
    const u64 fg = gcall(api_address("user32", "GetForegroundWindow"), 0);
    memset(o, 0, 96); memcpy(o, head, 16); memcpy(o + 24, &fg, 8);
    for (int i = 0; i < 4; i++) memcpy(o + 32 + i * 8, at, 8);
    const u32 t = (u32)(u64)screen_ms(), one = 1; memcpy(o + 64, &t, 4); memcpy(o + 68, &one, 4);
    return 1;
}

// ---- báo cắm rút thiết bị ----
void gui_devnodes(void);                             // nt_user.c: WM_DEVICECHANGE, DBT_DEVNODES_CHANGED tới mọi cửa sổ gốc
typedef struct { u64 h, owner; Guid cls; bool all, live; } DevNote; static DevNote notes[32];
static u64 device_note(Cpu *c) { // (cửa sổ, DEV_BROADCAST_*, cờ)
    const u8 *f = P(u8, 1); int i = 0;
    if (!f) { set_err(c, 13); return 0; }
    gui_lock();
    while (i < 32 && notes[i].live) i++;
    if (i < 32) { notes[i] = (DevNote){ .h = 0x91001 + (u64)i, .owner = arg(c, 0), .all = U32(2) & 4, .live = true }; if (rd32(f) >= 28 && rd32(f + 4) == 5) memcpy(&notes[i].cls, f + 12, 16); }
    gui_unlock();
    return i < 32 && !(U32(2) & 1) ? notes[i].h : i < 32 ? notes[i].h : 0;
}
API(user32_RegisterDeviceNotificationA) { return device_note(c); }
API(user32_RegisterDeviceNotificationW) { return device_note(c); }
API(user32_UnregisterDeviceNotification) { const u64 i = arg(c, 0) - 0x91001; if (i >= 32 || !notes[i].live) return 0; notes[i].live = false; return 1; }
void gui_pads_watch(void) { // nt_user.c gọi mỗi khi lấy sự kiện; nửa giây ngó tay cầm một lần, đổi thì báo WM_DEVICECHANGE như Windows
    static _Atomic u32 next; static _Atomic int had = -1; const u32 now = (u32)(u64)screen_ms();
    if ((i32)(now - next) < 0 && next) return;
    next = now + 500;
    int mask = 0; u32 n; XPad p;
    for (int i = 0; i < 4; i++) if (screen_pad_read(i, &n, &p)) mask |= 1 << i;
    const int old = atomic_exchange(&had, mask);
    if (old < 0 || old == mask) return;
    static const Guid hid = { 0x4d1e55b2, 0xf16f, 0x11cf, { 0x88, 0xcb, 0, 0x11, 0x11, 0, 0, 0x30 } };
    static struct { u32 size, type, zero; Guid cls; u16 name[96]; } msg[8]; static _Atomic u32 at;
    gui_devnodes();
    for (int k = 0; k < 4; k++) {
        if (!((old ^ mask) >> k & 1)) continue;
        gui_raw_device(5, RAW_PAD + 2 * (u64)k, mask >> k & 1);
        const u32 slot = at++ & 7;
        msg[slot].size = sizeof(msg[0]); msg[slot].type = 5; msg[slot].cls = hid;
        char s[96]; snprintf(s, sizeof(s), "\\\\?\\HID#VID_045E&PID_028E&IG_%02d#vigil#{4d1e55b2-f16f-11cf-88cb-001111000030}", k); a2w(s, -1, msg[slot].name, 96);
        for (int i = 0; i < 32; i++) if (notes[i].live && (notes[i].all || guid_eq(&notes[i].cls, &hid))) gui_post(notes[i].owner, 0x219, mask >> k & 1 ? 0x8000 : 0x8004, (u64)&msg[slot]); // DBT_DEVICEARRIVAL, REMOVECOMPLETE
    }
}

static u64 joy_no_device(Cpu *c) { u32 n; XPad p; return U32(0) <= 15 && !pad_get(U32(0), &n, &p) ? 0 : 11; } // MMSYSERR_INVALPARAM
static u64 joy_threshold(Cpu *c) { const u64 e = joy_no_device(c); if (!e && P(u32, 1)) *P(u32, 1) = 0; return e; }
// No MIDI input endpoint is exposed. Validate the header before handle lookup.
static u64 midi_input_header(Cpu *c, int op) {
    u8 *hdr = (u8 *)arg(c, 1);
    if (!hdr || (u32)arg(c, 2) < 56) return 11; // MMSYSERR_INVALPARAM
    u32 flags;
    memcpy(&flags, hdr + 24, sizeof flags);
    if (!(flags & 2)) {
        if (op == 0) return 64; // MIDIERR_UNPREPARED
        if (op == 2) return 0;  // already unprepared
    }
    return 5; // MMSYSERR_INVALHANDLE
}
static u64 midi_input_add(Cpu *c) { return midi_input_header(c, 0); }
static u64 midi_input_prepare(Cpu *c) { return midi_input_header(c, 1); }
static u64 midi_input_release(Cpu *c) { return midi_input_header(c, 2); }
static u64 no_credential_dialog(Cpu *c) {
    (void)c;
    return 50; // ERROR_NOT_SUPPORTED, no Windows credential provider
}
static u64 no_dxva9_manager(Cpu *c) {
    u64 *out = (u64 *)arg(c, 1);
    if (!out || !arg(c, 0)) return 0x80070057u;
    *out = 0;
    return 0x80004001u; // E_NOTIMPL
}
static u64 rbaddev(__attribute__((unused)) Cpu *c) { return 2; }                              // MMSYSERR_BADDEVICEID

// ==== bảng ====
// X: hàm có thân riêng. Y: tên khác của một hàm đã có. Z: tên trả một hằng số, tức là chưa làm gì.
API(xinput9_1_0_XInputGetState) { return pad_state(c); }
API(xinput9_1_0_XInputSetState) { return pad_rumble(c); }

#define REAL(X) \
    X(user32, ShowWindowAsync) X(user32, GetSystemMetricsForDpi) X(user32, SetWindowDisplayAffinity) X(user32, GetWindowDisplayAffinity) X(user32, GetTitleBarInfo) X(user32, RegisterHotKey) X(user32, UnregisterHotKey) X(user32, DefRawInputProc) X(user32, AttachThreadInput) X(user32, AddClipboardFormatListener) X(user32, RemoveClipboardFormatListener) X(user32, GetDpiForWindow) X(user32, GetDpiFromDpiAwarenessContext) X(user32, GetCaretBlinkTime) X(user32, SetCaretBlinkTime) X(user32, GetDoubleClickTime) X(user32, SetDoubleClickTime) \
    X(user32, DisableProcessWindowsGhosting) X(user32, OpenClipboard) X(user32, CloseClipboard) \
    X(user32, SetProcessDPIAware) X(user32, SetProcessDpiAwarenessContext) X(user32, IsProcessDPIAware) \
    X(user32, AreDpiAwarenessContextsEqual) X(user32, IsValidDpiAwarenessContext) X(user32, CloseWindowStation) \
    X(user32, SetProcessWindowStation) X(user32, GetAwarenessFromDpiAwarenessContext) X(user32, WaitForInputIdle) \
    X(user32, GetClipboardOwner) X(user32, GetOpenClipboardWindow) X(user32, QueryDisplayConfig) \
    X(user32, GetDisplayConfigBufferSizes) X(user32, DisplayConfigGetDeviceInfo) X(user32, GetThreadDpiAwarenessContext) \
    X(user32, GetWindowDpiAwarenessContext) X(user32, SetThreadDpiAwarenessContext) X(user32, GetDpiAwarenessContextForProcess) \
    X(user32, GetProcessWindowStation) X(user32, OpenWindowStationA) X(user32, OpenWindowStationW) \
    X(user32, CreateWindowStationW) X(winmm, timeBeginPeriod) X(winmm, timeEndPeriod) \
    X(xinput9_1_0, XInputGetState) X(xinput9_1_0, XInputSetState) X(imm32, ImmNotifyIME) \
    X(shcore, SetProcessDpiAwareness) \
    X(comctl32, PropertySheetA) X(comctl32, PropertySheetW) X(comctl32, CreatePropertySheetPageA) X(comctl32, CreatePropertySheetPageW) \
    X(user32, AdjustWindowRect) X(user32, AdjustWindowRectEx) X(user32, AdjustWindowRectExForDpi) X(user32, AppendMenuA) X(user32, AppendMenuW) X(user32, BeginPaint) \
    X(user32, BringWindowToTop) X(user32, DefFrameProcA) X(user32, DefFrameProcW) X(user32, DefMDIChildProcA) X(user32, DefMDIChildProcW) X(user32, TranslateMDISysAccel) X(user32, CallMsgFilterW) X(user32, CallNextHookEx) X(user32, CallWindowProcA) X(user32, CallWindowProcW) X(user32, ChangeDisplaySettingsA) \
    X(user32, ChangeDisplaySettingsExA) X(user32, ChangeDisplaySettingsExW) X(user32, ChangeDisplaySettingsW) X(user32, CharLowerA) X(user32, CharLowerBuffA) X(user32, CharLowerBuffW) \
    X(user32, CharLowerW) X(user32, CharNextA) X(user32, CharNextExA) X(user32, CharNextW) X(user32, CharPrevA) X(user32, CharPrevExA) X(user32, CharPrevW) X(user32, CharToOemA) \
    X(user32, CharUpperA) X(user32, CharUpperBuffA) X(user32, CharUpperBuffW) X(user32, CharUpperW) X(user32, CheckDlgButton) X(user32, CheckMenuItem) X(user32, CheckMenuRadioItem) \
    X(user32, CheckRadioButton) X(user32, ChildWindowFromPoint) X(user32, ChildWindowFromPointEx) X(user32, ClientToScreen) X(user32, ClipCursor) X(user32, CloseWindow) X(user32, CopyIcon) \
    X(user32, CopyImage) X(user32, CopyRect) X(user32, CountClipboardFormats) X(user32, CreateAcceleratorTableW) X(user32, CreateCaret) X(user32, CreateCursor) \
    X(user32, CreateDialogIndirectParamA) X(user32, CreateDialogIndirectParamW) X(user32, CreateDialogParamA) X(user32, CreateDialogParamW) X(user32, CreateIcon) \
    X(user32, CreateIconFromResourceEx) X(user32, CreateIconIndirect) X(user32, CreateMenu) X(user32, CreatePopupMenu) X(user32, CreateWindowExA) X(user32, CreateWindowExW) \
    X(user32, DefDlgProcA) X(user32, DefDlgProcW) X(user32, DefWindowProcA) X(user32, DefWindowProcW) X(user32, DeferWindowPos) X(user32, DeleteMenu) X(user32, DestroyCaret) \
    X(user32, DestroyIcon) X(user32, DestroyMenu) X(user32, DestroyWindow) X(user32, DialogBoxIndirectParamA) X(user32, DialogBoxIndirectParamW) X(user32, DialogBoxParamA) \
    X(user32, DialogBoxParamW) X(user32, DispatchMessageA) X(user32, DispatchMessageW) X(user32, DrawEdge) X(user32, DrawFocusRect) X(user32, DrawFrameControl) X(user32, DrawIcon) \
    X(user32, DrawIconEx) X(user32, DrawMenuBar) X(user32, DrawTextA) X(user32, DrawTextExA) X(user32, DrawTextExW) X(user32, DrawTextW) X(user32, EmptyClipboard) X(user32, EnableMenuItem) \
    X(user32, EnableScrollBar) X(user32, EnableWindow) X(user32, EndDialog) X(user32, EndMenu) X(user32, EndPaint) X(user32, EnumChildWindows) X(user32, EnumClipboardFormats) \
    X(user32, EnumDisplayDevicesA) X(user32, EnumDisplayDevicesW) X(user32, EnumDisplayMonitors) X(user32, EnumDisplaySettingsA) X(user32, EnumDisplaySettingsW) X(user32, EnumThreadWindows) \
    X(user32, EnumWindows) X(user32, EqualRect) X(user32, ExcludeUpdateRgn) X(user32, FillRect) X(user32, FindWindowA) X(user32, FindWindowExA) X(user32, FindWindowExW) \
    X(user32, FindWindowW) X(user32, FrameRect) X(user32, GetActiveWindow) X(user32, GetAncestor) X(user32, GetAsyncKeyState) X(user32, GetCapture) X(user32, GetCaretPos) \
    X(user32, GetClassInfoA) X(user32, GetClassInfoExA) X(user32, GetClassInfoExW) X(user32, GetClassInfoW) X(user32, GetClassLongPtrW) X(user32, GetClassLongW) X(user32, GetClassNameA) \
    X(user32, GetClassNameW) X(user32, GetClientRect) X(user32, GetClipCursor) X(user32, GetClipboardData) X(user32, GetClipboardFormatNameA) X(user32, GetClipboardFormatNameW) \
    X(user32, GetClipboardSequenceNumber) X(user32, GetComboBoxInfo) X(user32, GetCursor) X(user32, GetCursorInfo) X(user32, GetCursorPos) X(user32, GetDC) X(user32, GetDCEx) \
    X(user32, GetDesktopWindow) X(user32, GetDialogBaseUnits) X(user32, GetDlgCtrlID) X(user32, GetDlgItem) X(user32, GetDlgItemInt) X(user32, GetDlgItemTextA) X(user32, GetDlgItemTextW) \
    X(user32, GetFocus) X(user32, GetForegroundWindow) X(user32, GetGUIThreadInfo) X(user32, GetIconInfo) X(user32, GetInputState) X(user32, GetKeyNameTextA) X(user32, GetKeyNameTextW) \
    X(user32, GetKeyState) X(user32, GetKeyboardLayoutList) X(user32, GetKeyboardLayoutNameA) X(user32, GetKeyboardLayoutNameW) X(user32, GetKeyboardState) X(user32, GetKeyboardType) \
    X(user32, GetLastActivePopup) X(user32, GetLayeredWindowAttributes) X(user32, GetMenu) X(user32, GetMenuCheckMarkDimensions) X(user32, GetMenuContextHelpId) X(user32, GetMenuDefaultItem) \
    X(user32, GetMenuInfo) X(user32, GetMenuItemCount) X(user32, GetMenuItemID) X(user32, GetMenuItemInfoA) X(user32, GetMenuItemInfoW) X(user32, GetMenuItemRect) X(user32, GetMenuState) \
    X(user32, GetMenuStringA) X(user32, GetMenuStringW) X(user32, GetMessageExtraInfo) X(user32, GetMessagePos) X(user32, GetMessageTime) X(user32, GetMessageW) X(user32, GetMonitorInfoA) \
    X(user32, GetMonitorInfoW) X(user32, GetNextDlgGroupItem) X(user32, GetNextDlgTabItem) X(user32, GetParent) X(user32, GetPropA) X(user32, GetPropW) X(user32, GetQueueStatus) \
    X(user32, GetRawInputBuffer) X(user32, GetRawInputData) X(user32, GetRawInputDeviceInfoA) X(user32, GetRawInputDeviceInfoW) X(user32, GetRawInputDeviceList) \
    X(user32, GetRegisteredRawInputDevices) X(user32, GetScrollBarInfo) X(user32, GetScrollInfo) X(user32, GetScrollPos) X(user32, GetScrollRange) X(user32, GetSubMenu) \
    X(user32, GetSysColor) X(user32, GetSysColorBrush) X(user32, GetSystemMenu) X(user32, GetSystemMetrics) X(user32, GetTabbedTextExtentA) X(user32, GetTabbedTextExtentW) \
    X(user32, GetTopWindow) X(user32, GetUpdateRect) X(user32, GetUpdateRgn) X(user32, GetUserObjectInformationA) X(user32, GetUserObjectInformationW) X(user32, GetWindow) \
    X(user32, GetWindowDC) X(user32, GetWindowInfo) X(user32, GetWindowLongPtrW) X(user32, GetWindowLongW) X(user32, GetWindowPlacement) X(user32, GetWindowRect) X(user32, GetWindowRgn) \
    X(user32, GetWindowRgnBox) X(user32, GetWindowTextA) X(user32, GetWindowTextLengthW) X(user32, GetWindowTextW) X(user32, GetWindowThreadProcessId) X(user32, HideCaret) \
    X(user32, HiliteMenuItem) X(user32, InSendMessage) X(user32, InSendMessageEx) X(user32, InflateRect) X(user32, InsertMenuA) X(user32, InsertMenuItemA) X(user32, InsertMenuItemW) \
    X(user32, InsertMenuW) X(user32, InternalGetWindowText) X(user32, IntersectRect) X(user32, InvalidateRect) X(user32, InvalidateRgn) X(user32, InvertRect) X(user32, IsCharAlphaA) \
    X(user32, IsCharAlphaNumericA) X(user32, IsCharAlphaNumericW) X(user32, IsCharAlphaW) X(user32, IsCharLowerW) X(user32, IsCharUpperW) X(user32, IsChild) \
    X(user32, IsClipboardFormatAvailable) X(user32, IsDialogMessageW) X(user32, IsDlgButtonChecked) X(user32, IsIconic) X(user32, IsMenu) X(user32, IsRectEmpty) X(user32, IsWindow) \
    X(user32, IsWindowEnabled) X(user32, IsWindowUnicode) X(user32, IsWindowVisible) X(user32, IsZoomed) X(user32, KillTimer) X(user32, LoadAcceleratorsA) X(user32, LoadAcceleratorsW) \
    X(user32, LoadBitmapA) X(user32, LoadBitmapW) X(user32, LoadCursorA) X(user32, LoadCursorW) X(user32, LoadIconA) X(user32, LoadIconW) X(user32, LoadImageA) X(user32, LoadImageW) \
    X(user32, LoadMenuA) X(user32, LoadMenuIndirectW) X(user32, LoadMenuW) X(user32, LoadStringA) X(user32, LoadStringW) X(user32, LookupIconIdFromDirectory) \
    X(user32, LookupIconIdFromDirectoryEx) X(user32, MapDialogRect) X(user32, MapVirtualKeyW) X(user32, MapWindowPoints) X(user32, MenuItemFromPoint) X(user32, MessageBoxA) \
    X(user32, MessageBoxIndirectA) X(user32, MessageBoxIndirectW) X(user32, MessageBoxW) X(user32, ModifyMenuA) X(user32, ModifyMenuW) X(user32, MonitorFromPoint) \
    X(user32, MonitorFromWindow) X(user32, MoveWindow) X(user32, MsgWaitForMultipleObjects) X(user32, MsgWaitForMultipleObjectsEx) X(user32, OffsetRect) X(user32, OpenIcon) \
    X(user32, PeekMessageW) X(user32, PostMessageW) X(user32, PostQuitMessage) X(user32, PostThreadMessageW) X(user32, PrintWindow) X(user32, PtInRect) X(user32, RealChildWindowFromPoint) \
    X(user32, RedrawWindow) X(user32, RegisterClassA) X(user32, RegisterClassExA) X(user32, RegisterClassExW) X(user32, RegisterClassW) X(user32, RegisterRawInputDevices) \
    X(user32, RegisterWindowMessageA) X(user32, RegisterWindowMessageW) X(user32, ReleaseCapture) X(user32, ReleaseDC) X(user32, RemoveMenu) X(user32, RemovePropA) X(user32, RemovePropW) \
    X(user32, ReplyMessage) X(user32, ScreenToClient) X(user32, ScrollDC) X(user32, ScrollWindow) X(user32, ScrollWindowEx) X(user32, SendDlgItemMessageA) X(user32, SendDlgItemMessageW) \
    X(user32, SendInput) X(user32, SendMessageA) X(user32, SendMessageCallbackA) X(user32, SendMessageCallbackW) X(user32, SendMessageTimeoutA) X(user32, SendMessageTimeoutW) \
    X(user32, SendMessageW) X(user32, SendNotifyMessageA) X(user32, SendNotifyMessageW) X(user32, SetActiveWindow) X(user32, SetCapture) X(user32, SetCaretPos) X(user32, SetClassLongPtrW) \
    X(user32, SetClassLongW) X(user32, SetClipboardData) X(user32, SetCursor) X(user32, SetCursorPos) X(user32, SetDlgItemInt) X(user32, SetDlgItemTextA) X(user32, SetDlgItemTextW) \
    X(user32, SetFocus) X(user32, SetForegroundWindow) X(user32, SetKeyboardState) X(user32, SetLayeredWindowAttributes) X(user32, SetMenu) X(user32, SetMenuContextHelpId) \
    X(user32, SetMenuDefaultItem) X(user32, SetMenuInfo) X(user32, SetMenuItemBitmaps) X(user32, SetMenuItemInfoA) X(user32, SetMenuItemInfoW) X(user32, SetMessageExtraInfo) \
    X(user32, SetParent) X(user32, SetPropA) X(user32, SetPropW) X(user32, SetRect) X(user32, SetRectEmpty) X(user32, SetScrollInfo) X(user32, SetScrollPos) X(user32, SetScrollRange) \
    X(user32, SetTimer) X(user32, SetWindowLongA) X(user32, SetWindowLongPtrA) X(user32, SetWindowLongPtrW) X(user32, SetWindowLongW) X(user32, SetWindowPlacement) X(user32, SetWindowPos) \
    X(user32, SetWindowRgn) X(user32, SetWindowTextA) X(user32, SetWindowTextW) X(user32, SetWindowsHookExW) X(user32, SetWindowsHookW) X(user32, ShowCaret) X(user32, ShowCursor) \
    X(user32, ShowScrollBar) X(user32, ShowWindow) X(user32, SubtractRect) X(user32, SystemParametersInfoA) X(user32, SystemParametersInfoForDpi) X(user32, SystemParametersInfoW) \
    X(user32, TabbedTextOutA) X(user32, TabbedTextOutW) X(user32, ToAscii) X(user32, ToUnicode) X(user32, TrackMouseEvent) X(user32, TrackPopupMenu) X(user32, TrackPopupMenuEx) \
    X(user32, TranslateAcceleratorW) X(user32, TranslateMessage) X(user32, UnhookWindowsHook) X(user32, UnhookWindowsHookEx) X(user32, UnionRect) X(user32, UnregisterClassA) \
    X(user32, UnregisterClassW) X(user32, UpdateLayeredWindow) X(user32, UpdateWindow) X(user32, ValidateRect) X(user32, ValidateRgn) X(user32, VkKeyScanA) X(user32, VkKeyScanW) \
    X(user32, WaitMessage) X(user32, WindowFromDC) X(user32, WindowFromPoint) X(user32, keybd_event) X(user32, mouse_event) X(user32, vg_button) X(user32, vg_combo) X(user32, vg_dialog) \
    X(user32, vg_edit) X(user32, vg_header) X(user32, vg_link) X(user32, vg_listbox) X(user32, vg_listview) X(user32, vg_mdi) X(user32, vg_menuwin) X(user32, vg_plain) X(user32, vg_progress) \
    X(user32, vg_scrollbar) X(user32, vg_static) X(user32, vg_statusbar) X(user32, vg_subclass) X(user32, vg_tab) X(user32, vg_toolbar) X(user32, vg_tooltip) X(user32, vg_trackbar) \
    X(user32, vg_treeview) X(user32, vg_updown) X(user32, wsprintfA) X(user32, wsprintfW) X(user32, wvsprintfA) X(user32, wvsprintfW) X(gdi32, AbortPath) X(gdi32, AddFontMemResourceEx) \
    X(gdi32, AddFontResourceA) X(gdi32, AddFontResourceW) X(gdi32, AngleArc) X(gdi32, Arc) X(gdi32, ArcTo) X(gdi32, BeginPath) X(gdi32, BitBlt) X(gdi32, Chord) X(gdi32, CloseFigure) \
    X(gdi32, CombineRgn) X(gdi32, CombineTransform) X(gdi32, CreateBitmap) X(gdi32, CreateBitmapIndirect) X(gdi32, CreateBrushIndirect) X(gdi32, CreateCompatibleBitmap) \
    X(gdi32, CreateCompatibleDC) X(gdi32, CreateDCA) X(gdi32, CreateDCW) X(gdi32, CreateDIBPatternBrushPt) X(gdi32, CreateDIBSection) X(gdi32, CreateDIBitmap) X(gdi32, CreateEllipticRgn) \
    X(gdi32, CreateEllipticRgnIndirect) X(gdi32, CreateFontA) X(gdi32, CreateFontIndirectA) X(gdi32, CreateFontIndirectExA) X(gdi32, CreateFontIndirectExW) X(gdi32, CreateFontIndirectW) \
    X(gdi32, CreateFontW) X(gdi32, CreateHalftonePalette) X(gdi32, CreateHatchBrush) X(gdi32, CreateICA) X(gdi32, CreateICW) X(gdi32, CreatePalette) X(gdi32, CreatePatternBrush) \
    X(gdi32, CreatePen) X(gdi32, CreatePenIndirect) X(gdi32, CreatePolyPolygonRgn) X(gdi32, CreatePolygonRgn) X(gdi32, CreateRectRgn) X(gdi32, CreateRectRgnIndirect) \
    X(gdi32, CreateRoundRectRgn) X(gdi32, CreateSolidBrush) X(gdi32, DPtoLP) X(gdi32, DeleteDC) X(gdi32, DeleteEnhMetaFile) X(gdi32, DeleteMetaFile) X(gdi32, DeleteObject) X(gdi32, Ellipse) \
    X(gdi32, EndPath) X(gdi32, EnumEnhMetaFile) X(gdi32, EnumFontFamiliesA) X(gdi32, EnumFontFamiliesExA) X(gdi32, EnumFontFamiliesExW) X(gdi32, EnumFontFamiliesW) X(gdi32, EqualRgn) \
    X(gdi32, ExcludeClipRect) X(gdi32, ExtCreatePen) X(gdi32, ExtCreateRegion) X(gdi32, ExtFloodFill) X(gdi32, ExtSelectClipRgn) X(gdi32, ExtTextOutA) X(gdi32, ExtTextOutW) \
    X(gdi32, FillPath) X(gdi32, FillRgn) X(gdi32, FlattenPath) X(gdi32, FrameRgn) X(gdi32, GdiAlphaBlend) X(gdi32, GdiFlush) X(gdi32, GdiGradientFill) X(gdi32, GdiTransparentBlt) \
    X(gdi32, GetArcDirection) X(gdi32, GetBitmapBits) X(gdi32, GetBitmapDimensionEx) X(gdi32, GetBkColor) X(gdi32, GetBkMode) X(gdi32, GetBrushOrgEx) X(gdi32, GetCharABCWidthsFloatW) \
    X(gdi32, GetCharABCWidthsI) X(gdi32, GetCharABCWidthsW) X(gdi32, GetCharWidth32W) X(gdi32, GetCharWidthFloatW) X(gdi32, GetCharWidthI) X(gdi32, GetClipBox) X(gdi32, GetClipRgn) \
    X(gdi32, GetCurrentObject) X(gdi32, GetCurrentPositionEx) X(gdi32, GetDCBrushColor) X(gdi32, GetDCOrgEx) X(gdi32, GetDCPenColor) X(gdi32, GetDIBColorTable) X(gdi32, GetDIBits) \
    X(gdi32, GetDeviceCaps) X(gdi32, GetDeviceGammaRamp) X(gdi32, GetEnhMetaFileA) X(gdi32, GetEnhMetaFileBits) X(gdi32, GetEnhMetaFileHeader) X(gdi32, GetEnhMetaFileW) X(gdi32, GetFontData) \
    X(gdi32, GetFontLanguageInfo) X(gdi32, GetFontUnicodeRanges) X(gdi32, GetGlyphIndicesA) X(gdi32, GetGlyphIndicesW) X(gdi32, GetGlyphOutlineA) X(gdi32, GetGlyphOutlineW) \
    X(gdi32, GetGraphicsMode) X(gdi32, GetKerningPairsW) X(gdi32, GetLayout) X(gdi32, GetMapMode) X(gdi32, GetMetaFileA) X(gdi32, GetMetaFileBitsEx) X(gdi32, GetMetaFileW) \
    X(gdi32, GetMiterLimit) X(gdi32, GetNearestColor) X(gdi32, GetNearestPaletteIndex) X(gdi32, GetObjectA) X(gdi32, GetObjectType) X(gdi32, GetObjectW) X(gdi32, GetOutlineTextMetricsA) \
    X(gdi32, GetOutlineTextMetricsW) X(gdi32, GetPaletteEntries) X(gdi32, GetPath) X(gdi32, GetPixel) X(gdi32, GetPolyFillMode) X(gdi32, GetRandomRgn) X(gdi32, GetRasterizerCaps) \
    X(gdi32, GetRegionData) X(gdi32, GetRgnBox) X(gdi32, GetStockObject) X(gdi32, GetStretchBltMode) X(gdi32, GetSystemPaletteEntries) X(gdi32, GetTextAlign) X(gdi32, GetTextCharacterExtra) \
    X(gdi32, GetTextCharset) X(gdi32, GetTextCharsetInfo) X(gdi32, GetTextColor) X(gdi32, GetTextExtentExPointA) X(gdi32, GetTextExtentExPointW) X(gdi32, GetTextExtentPoint32A) \
    X(gdi32, GetTextExtentPoint32W) X(gdi32, GetTextExtentPointI) X(gdi32, GetTextFaceA) X(gdi32, GetTextFaceW) X(gdi32, GetTextMetricsA) X(gdi32, GetTextMetricsW) X(gdi32, GetViewportExtEx) \
    X(gdi32, GetViewportOrgEx) X(gdi32, GetWindowExtEx) X(gdi32, GetWindowOrgEx) X(gdi32, GetWorldTransform) X(gdi32, IntersectClipRect) X(gdi32, InvertRgn) X(gdi32, LPtoDP) \
    X(gdi32, LineDDA) X(gdi32, LineTo) X(gdi32, MaskBlt) X(gdi32, ModifyWorldTransform) X(gdi32, MoveToEx) X(gdi32, OffsetClipRgn) X(gdi32, OffsetRgn) X(gdi32, OffsetViewportOrgEx) \
    X(gdi32, OffsetWindowOrgEx) X(gdi32, PaintRgn) X(gdi32, PatBlt) X(gdi32, PathToRegion) X(gdi32, Pie) X(gdi32, PlayEnhMetaFile) X(gdi32, PlayMetaFile) X(gdi32, PlgBlt) \
    X(gdi32, PolyBezier) X(gdi32, PolyBezierTo) X(gdi32, PolyDraw) X(gdi32, PolyPolygon) X(gdi32, PolyPolyline) X(gdi32, PolyTextOutA) X(gdi32, PolyTextOutW) X(gdi32, Polygon) \
    X(gdi32, Polyline) X(gdi32, PolylineTo) X(gdi32, PtInRegion) X(gdi32, PtVisible) X(gdi32, RectInRegion) X(gdi32, RectVisible) X(gdi32, Rectangle) X(gdi32, RemoveFontMemResourceEx) \
    X(gdi32, RemoveFontResourceA) X(gdi32, RemoveFontResourceW) X(gdi32, RestoreDC) X(gdi32, RoundRect) X(gdi32, SaveDC) X(gdi32, ScaleViewportExtEx) X(gdi32, ScaleWindowExtEx) \
    X(gdi32, SelectClipPath) X(gdi32, SelectClipRgn) X(gdi32, SelectObject) X(gdi32, SelectPalette) X(gdi32, SetArcDirection) X(gdi32, SetBitmapBits) X(gdi32, SetBkColor) X(gdi32, SetBkMode) \
    X(gdi32, SetBrushOrgEx) X(gdi32, SetDCBrushColor) X(gdi32, SetDCPenColor) X(gdi32, SetDIBColorTable) X(gdi32, SetDIBits) X(gdi32, SetDIBitsToDevice) X(gdi32, SetEnhMetaFileBits) \
    X(gdi32, SetGraphicsMode) X(gdi32, SetLayout) X(gdi32, SetMapMode) X(gdi32, SetMetaFileBitsEx) X(gdi32, SetMiterLimit) X(gdi32, SetPaletteEntries) X(gdi32, SetPixel) X(gdi32, SetPixelV) \
    X(gdi32, SetPolyFillMode) X(gdi32, SetRectRgn) X(gdi32, SetStretchBltMode) X(gdi32, SetTextAlign) X(gdi32, SetTextCharacterExtra) X(gdi32, SetTextColor) X(gdi32, SetTextJustification) \
    X(gdi32, SetViewportExtEx) X(gdi32, SetViewportOrgEx) X(gdi32, SetWindowExtEx) X(gdi32, SetWindowOrgEx) X(gdi32, SetWorldTransform) X(gdi32, StretchBlt) X(gdi32, StretchDIBits) \
    X(gdi32, StrokeAndFillPath) X(gdi32, StrokePath) X(gdi32, TextOutA) X(gdi32, TextOutW) X(gdi32, TranslateCharsetInfo) X(gdi32, WidenPath) X(comctl32, CreateStatusWindowA) \
    X(comctl32, CreateStatusWindowW) X(comctl32, CreateToolbarEx) X(comctl32, CreateUpDownControl) X(comctl32, DefSubclassProc) X(comctl32, DrawStatusTextA) X(comctl32, DrawStatusTextW) \
    X(comctl32, GetWindowSubclass) X(comctl32, ImageList_Add) X(comctl32, ImageList_AddMasked) X(comctl32, ImageList_Create) X(comctl32, ImageList_Destroy) X(comctl32, ImageList_Draw) \
    X(comctl32, ImageList_DrawEx) X(comctl32, ImageList_DrawIndirect) X(comctl32, ImageList_Duplicate) X(comctl32, ImageList_GetBkColor) X(comctl32, ImageList_GetIcon) \
    X(comctl32, ImageList_GetIconSize) X(comctl32, ImageList_GetImageCount) X(comctl32, ImageList_GetImageInfo) X(comctl32, ImageList_LoadImageA) X(comctl32, ImageList_LoadImageW) \
    X(comctl32, ImageList_Remove) X(comctl32, ImageList_Replace) X(comctl32, ImageList_ReplaceIcon) X(comctl32, ImageList_SetBkColor) X(comctl32, ImageList_SetIconSize) \
    X(comctl32, ImageList_SetImageCount) X(comctl32, LoadIconMetric) X(comctl32, LoadIconWithScaleDown) X(comctl32, RemoveWindowSubclass) X(comctl32, SetWindowSubclass) \
    X(comctl32, TaskDialog) X(comctl32, TaskDialogIndirect) X(comdlg32, CommDlgExtendedError) X(comdlg32, GetFileTitleA) X(comdlg32, GetFileTitleW) X(comdlg32, GetOpenFileNameA) \
    X(comdlg32, GetOpenFileNameW) X(comdlg32, GetSaveFileNameA) X(comdlg32, GetSaveFileNameW) X(shcore, GetDpiForMonitor) X(shcore, GetProcessDpiAwareness) \
    X(shcore, GetScaleFactorForMonitor) X(dwmapi, DwmFlush) X(dwmapi, DwmGetColorizationColor) X(dwmapi, DwmGetWindowAttribute) X(dwmapi, DwmIsCompositionEnabled) X(winmm, timeGetDevCaps) \
    X(winmm, timeGetSystemTime) X(winmm, timeGetTime) X(winmm, timeKillEvent) X(winmm, timeSetEvent) \
    X(user32, EnumDisplaySettingsExA) X(user32, EnumDisplaySettingsExW) X(user32, GetLastInputInfo) X(user32, GetCurrentInputMessageSource) X(user32, GetPriorityClipboardFormat) X(user32, GetGuiResources) X(user32, IsCharLowerA) X(user32, IsCharUpperA) X(user32, CharToOemW) X(user32, OemToCharW) X(user32, CharToOemBuffA) X(user32, GetIconInfoExA) X(user32, GetIconInfoExW) X(user32, ExitWindowsEx) X(user32, GetMouseMovePointsEx) X(user32, EnumDesktopWindows) X(user32, CalculatePopupWindowPosition) X(user32, GetWindowRgnEx) X(user32, GetAutoRotationState) X(user32, GetDisplayAutoRotationPreferences) X(user32, GetPointerDevices) X(user32, LoadCursorFromFileA) X(user32, DrawStateW) X(imm32, ImmGetContext) X(imm32, ImmCreateContext) X(imm32, ImmAssociateContext) X(imm32, ImmAssociateContextEx) X(imm32, ImmGetOpenStatus) X(imm32, ImmSetOpenStatus) X(imm32, ImmGetConversionStatus) X(imm32, ImmSetConversionStatus) X(imm32, ImmGetVirtualKey) X(user32, EnableMouseInPointer) X(user32, IsMouseInPointerEnabled) X(user32, GetPointerType) X(user32, GetPointerInfo) X(user32, RegisterDeviceNotificationA) X(user32, RegisterDeviceNotificationW) X(user32, UnregisterDeviceNotification)
#define ALIAS(Y) \
    Y(xinput1_4, XInputGetState, pad_state) Y(xinput1_4, XInputSetState, pad_rumble) \
    Y(user32, GetMessageA, user32_GetMessageW) Y(user32, PeekMessageA, user32_PeekMessageW) Y(user32, PostMessageA, user32_PostMessageW) \
    Y(user32, PostThreadMessageA, user32_PostThreadMessageW) Y(user32, SetClassLongPtrA, user32_SetClassLongPtrW) Y(user32, GetClassLongPtrA, user32_GetClassLongPtrW) \
    Y(user32, SetClassLongA, user32_SetClassLongW) Y(user32, GetClassLongA, user32_GetClassLongW) Y(user32, GetWindowLongPtrA, user32_GetWindowLongPtrW) \
    Y(user32, GetWindowLongA, user32_GetWindowLongW) Y(user32, GetWindowTextLengthA, user32_GetWindowTextLengthW) Y(user32, MapVirtualKeyA, user32_MapVirtualKeyW) \
    Y(user32, CreateAcceleratorTableA, user32_CreateAcceleratorTableW) Y(user32, TranslateAcceleratorA, user32_TranslateAcceleratorW) Y(user32, GetClassWord, user32_GetClassLongW) \
    Y(user32, GetWindowWord, user32_GetWindowLongW) Y(user32, SwitchToThisWindow, user32_SetForegroundWindow) \
    Y(user32, GetPhysicalCursorPos, user32_GetCursorPos) Y(user32, SetPhysicalCursorPos, user32_SetCursorPos) Y(user32, MapVirtualKeyExA, user32_MapVirtualKeyW) \
    Y(user32, MapVirtualKeyExW, user32_MapVirtualKeyW) Y(user32, VkKeyScanExW, user32_VkKeyScanW) Y(user32, VkKeyScanExA, user32_VkKeyScanA) Y(user32, ToUnicodeEx, user32_ToUnicode) \
    Y(user32, ToAsciiEx, user32_ToAscii) Y(user32, TranslateMessageEx, user32_TranslateMessage) Y(user32, SetCoalescableTimer, user32_SetTimer) Y(user32, DestroyCursor, user32_DestroyIcon) \
    Y(user32, CreateIconFromResource, user32_CreateIconFromResourceEx) Y(user32, RegisterClipboardFormatA, user32_RegisterWindowMessageA) \
    Y(user32, RegisterClipboardFormatW, user32_RegisterWindowMessageW) Y(user32, MonitorFromRect, user32_MonitorFromRect) \
    Y(user32, OemToCharA, user32_CharToOemA) Y(user32, MessageBoxExA, user32_MessageBoxA) Y(user32, MessageBoxTimeoutA, user32_MessageBoxA) Y(user32, MessageBoxExW, user32_MessageBoxW) \
    Y(user32, MessageBoxTimeoutW, user32_MessageBoxW) Y(gdi32, GetTextExtentPointA, gdi32_GetTextExtentPoint32A) Y(gdi32, GetTextExtentPointW, gdi32_GetTextExtentPoint32W) \
    Y(gdi32, GetCharWidth32A, gdi32_GetCharWidth32W) Y(gdi32, GetCharWidthA, gdi32_GetCharWidth32W) \
    Y(gdi32, GetCharWidthW, gdi32_GetCharWidth32W) Y(gdi32, GetCharWidthFloatA, gdi32_GetCharWidthFloatW) Y(gdi32, GetCharABCWidthsA, gdi32_GetCharABCWidthsW) \
    Y(msimg32, AlphaBlend, gdi32_GdiAlphaBlend) Y(msimg32, TransparentBlt, gdi32_GdiTransparentBlt) Y(msimg32, GradientFill, gdi32_GdiGradientFill) \
    Y(comctl32, _TrackMouseEvent, user32_TrackMouseEvent) Y(comctl32, CreateStatusWindow, comctl32_CreateStatusWindowA) \
    Y(user32, IsDialogMessageA, user32_IsDialogMessageW) Y(user32, IsDialogMessage, user32_IsDialogMessageW) Y(user32, LoadMenuIndirectA, user32_LoadMenuIndirectW) Y(user32, SetWindowsHookExA, user32_SetWindowsHookExW) Y(user32, SetWindowsHookA, user32_SetWindowsHookW) Y(user32, CallMsgFilterA, user32_CallMsgFilterW) Y(user32, CallMsgFilter, user32_CallMsgFilterW) Y(gdi32, AddFontResourceExA, gdi32_AddFontResourceA) Y(gdi32, AddFontResourceExW, gdi32_AddFontResourceW) Y(gdi32, RemoveFontResourceExA, gdi32_RemoveFontResourceA) Y(gdi32, RemoveFontResourceExW, gdi32_RemoveFontResourceW) Y(gdi32, GetKerningPairsA, gdi32_GetKerningPairsW) Y(gdi32, GetCharABCWidthsFloatA, gdi32_GetCharABCWidthsFloatW) Y(gdi32, EnumFontsA, gdi32_EnumFontFamiliesA) Y(gdi32, EnumFontsW, gdi32_EnumFontFamiliesW) Y(gdi32, FloodFill, gdi32_ExtFloodFill)
#define FIXED(Z) \
    Z(user32, SkipPointerFrameMessages, r1) Z(user32, SetProcessRestrictionExemption, r1) Z(user32, SetDisplayAutoRotationPreferences, r1) Z(user32, InitializeTouchInjection, r1) \
    Z(user32, IsTouchWindow, r0) Z(user32, IsProcess16Bit, r0) Z(user32, IsWow64Message, r0) Z(user32, IsImmersiveProcess, r0) Z(user32, GetProcessDefaultLayout, r0) Z(user32, SetProcessDefaultLayout, r1) Z(user32, SetShellWindow, r0) \
    Z(user32, GetWindowFeedbackSetting, r0) Z(user32, SetWindowFeedbackSetting, r1) Z(user32, RegisterPointerInputTarget, r0) Z(user32, UnregisterPointerInputTarget, r0) Z(user32, GetUnpredictedMessagePos, r0) Z(user32, IsWindowArranged, r0) \
    Z(user32, SetWindowCompositionAttribute, r1) Z(user32, GetWindowCompositionAttribute, r0) Z(user32, RegisterSuspendResumeNotification, rhook) Z(user32, UnregisterSuspendResumeNotification, r1) Z(user32, RegisterPointerDeviceNotificationsEx, r1) \
    Z(user32, ShowOwnedPopups, r1) Z(user32, EndDeferWindowPos, r1) Z(user32, LockWindowUpdate, r1) \
    Z(user32, EnableNonClientDpiScaling, r1) \
    Z(user32, LogicalToPhysicalPoint, r1) Z(user32, PhysicalToLogicalPoint, r1) \
    \
    \
    Z(user32, DestroyAcceleratorTable, r1) Z(user32, CloseDesktop, r1) \
    Z(user32, SetThreadDesktop, r1) Z(user32, SwitchDesktop, r1) Z(user32, AllowSetForegroundWindow, r1) Z(user32, LockSetForegroundWindow, r1) \
    Z(user32, UnregisterPowerSettingNotification, r1) \
    Z(user32, FlashWindowEx, r1) Z(user32, MessageBeep, r1) Z(user32, SetSysColors, r1) \
    Z(user32, ChangeWindowMessageFilter, r1) Z(user32, ChangeWindowMessageFilterEx, r1) Z(user32, RegisterTouchWindow, r1) \
    Z(user32, UnregisterTouchWindow, r1) Z(user32, SetGestureConfig, r1) Z(user32, ShutdownBlockReasonCreate, r1) \
    Z(user32, ShutdownBlockReasonDestroy, r1) \
    Z(user32, DrawCaption, r1) Z(user32, SetWindowContextHelpId, r1) Z(user32, SetMessageQueue, r1) Z(user32, RegisterShellHookWindow, r1) Z(user32, DeregisterShellHookWindow, r1) \
    Z(user32, AnimateWindow, r1) Z(user32, RegisterPointerDeviceNotifications, r1) Z(user32, EnumDesktopsW, r1) Z(user32, EnumWindowStationsW, r1) Z(user32, IsGUIThread, r1) \
    Z(user32, UpdatePerUserSystemParameters, r1) \
    Z(user32, GetShellWindow, r0) Z(user32, SwapMouseButton, r0) Z(user32, DragDetect, r0) \
    Z(user32, GetClipboardViewer, r0) Z(user32, SetClipboardViewer, r0) Z(user32, ChangeClipboardChain, r0) \
    Z(user32, FlashWindow, r0) \
    Z(user32, DlgDirListA, r0) \
    Z(user32, DlgDirListW, r0) Z(user32, BlockInput, r0) Z(user32, GetWindowContextHelpId, r0) \
    Z(user32, GetPointerInfoHistory, r0) Z(user32, GetPointerFrameInfo, r0) Z(user32, GetPointerPenInfo, r0) Z(user32, GetPointerTouchInfo, r0) \
    Z(user32, GetTouchInputInfo, r0) Z(user32, CloseTouchInputHandle, r0) Z(user32, GetGestureInfo, r0) Z(user32, CloseGestureInfoHandle, r0) \
    Z(user32, GetWindowModuleFileNameA, r0) \
    Z(user32, GetWindowModuleFileNameW, r0) Z(user32, SetWinEventHook, r0) Z(user32, UnhookWinEvent, r0) Z(user32, NotifyWinEvent, r0) Z(user32, IsHungAppWindow, r0) \
    Z(user32, GetKBCodePage, rcodepage) Z(user32, UnloadKeyboardLayout, r0) \
    Z(user32, WindowFromPhysicalPoint, r0) Z(user32, GetThreadDpiHostingBehavior, r0) Z(user32, SetThreadDpiHostingBehavior, r0) Z(user32, GetWindowDpiHostingBehavior, r0) \
    Z(user32, GetDialogDpiChangeBehavior, r0) Z(user32, SetDialogDpiChangeBehavior, r0) Z(user32, BroadcastSystemMessageA, r0) Z(user32, BroadcastSystemMessageW, r0) \
    \
    Z(user32, SetDisplayConfig, r0) Z(user32, GetAltTabInfoW, r0) Z(user32, GetListBoxInfo, r0) Z(user32, GetMenuBarInfo, r0) Z(user32, SetSystemCursor, r0) \
    Z(user32, GetDpiForSystem, r96) Z(user32, GetSystemDpiForProcess, r96) \
    \
    Z(user32, GetKeyboardLayout, rlayout) Z(user32, ActivateKeyboardLayout, rlayout) Z(user32, LoadKeyboardLayoutA, rlayout) Z(user32, LoadKeyboardLayoutW, rlayout) \
    Z(user32, BeginDeferWindowPos, rmenu) \
    Z(user32, RegisterPowerSettingNotification, rhook) \
    Z(user32, GetThreadDesktop, rdesk) Z(user32, OpenInputDesktop, rdesk) Z(user32, OpenDesktopA, rdesk) Z(user32, OpenDesktopW, rdesk) Z(user32, CreateDesktopA, rdesk) \
    Z(user32, CreateDesktopW, rdesk) \
    Z(gdi32, SetBitmapDimensionEx, r1) Z(gdi32, SetDeviceGammaRamp, r1) Z(gdi32, UnrealizeObject, r1) Z(gdi32, SetICMMode, r1) Z(gdi32, ResizePalette, r1) Z(gdi32, GdiSetBatchLimit, r1) \
    Z(gdi32, GdiGetBatchLimit, r1) Z(gdi32, SetMapperFlags, r1) Z(gdi32, UpdateColors, r1) Z(gdi32, CancelDC, r1) \
    Z(gdi32, SetSystemPaletteUse, r1) Z(gdi32, GetSystemPaletteUse, r1) Z(gdi32, ColorMatchToTarget, r1) \
    Z(gdi32, RealizePalette, r0) Z(gdi32, AnimatePalette, r0) \
    Z(gdi32, GetICMProfileA, r0) Z(gdi32, GetICMProfileW, r0) \
    Z(gdi32, CreateEnhMetaFileA, r0) Z(gdi32, CreateEnhMetaFileW, r0) Z(gdi32, CloseEnhMetaFile, r0) \
    Z(gdi32, CreateMetaFileA, r0) Z(gdi32, CreateMetaFileW, r0) Z(gdi32, CloseMetaFile, r0) \
    Z(gdi32, StartDocA, r0) Z(gdi32, StartDocW, r0) Z(gdi32, EndDoc, r0) Z(gdi32, StartPage, r0) Z(gdi32, EndPage, r0) Z(gdi32, AbortDoc, r0) Z(gdi32, Escape, r0) \
    Z(gdi32, ExtEscape, r0) Z(gdi32, ResetDCA, r0) Z(gdi32, ResetDCW, r0) \
    Z(gdi32, EnumObjects, r0) Z(gdi32, CreateScalableFontResourceA, r0) Z(gdi32, CreateScalableFontResourceW, r0) \
    Z(gdi32, GetAspectRatioFilterEx, r0) Z(gdi32, GetCharacterPlacementA, r0) Z(gdi32, GetCharacterPlacementW, r0) \
    Z(winmm, waveInGetNumDevs, r0) Z(winmm, midiOutGetNumDevs, r0) Z(winmm, midiInGetNumDevs, r0) Z(winmm, mixerGetNumDevs, r0) \
    Z(winmm, auxGetNumDevs, r0) \
    Z(winmm, waveInOpen, rbaddev) Z(winmm, waveInClose, rbaddev) Z(winmm, waveInStart, rbaddev) Z(winmm, waveInStop, rbaddev) Z(winmm, waveInReset, rbaddev) \
    Z(winmm, waveInAddBuffer, rbaddev) Z(winmm, waveInPrepareHeader, rbaddev) Z(winmm, waveInUnprepareHeader, rbaddev) Z(winmm, waveInGetDevCapsA, rbaddev) \
    Z(winmm, waveInGetDevCapsW, rbaddev) Z(winmm, midiOutOpen, rbaddev) Z(winmm, midiOutClose, rbaddev) Z(winmm, midiOutReset, rbaddev) Z(winmm, midiOutShortMsg, rbaddev) \
    Z(winmm, midiOutLongMsg, rbaddev) Z(winmm, midiOutPrepareHeader, rbaddev) Z(winmm, midiOutUnprepareHeader, rbaddev) Z(winmm, midiOutGetDevCapsA, rbaddev) \
    Z(winmm, midiOutGetDevCapsW, rbaddev) Z(winmm, midiOutSetVolume, rbaddev) Z(winmm, midiOutGetVolume, rbaddev) Z(winmm, midiInOpen, rbaddev) Z(winmm, midiInClose, rbaddev) \
    Z(winmm, midiInAddBuffer, midi_input_add) Z(winmm, midiInPrepareHeader, midi_input_prepare) Z(winmm, midiInUnprepareHeader, midi_input_release) \
    Z(credui, CredUIPromptForWindowsCredentialsW, no_credential_dialog) Z(dxva2, DXVA2CreateDirect3DDeviceManager9, no_dxva9_manager) \
    Z(winmm, midiInStart, rbaddev) Z(winmm, midiInStop, rbaddev) Z(winmm, midiInReset, rbaddev) Z(winmm, midiInGetDevCapsA, rbaddev) Z(winmm, midiInGetDevCapsW, rbaddev) \
    Z(winmm, midiStreamOpen, rbaddev) Z(winmm, midiStreamClose, rbaddev) Z(winmm, midiStreamOut, rbaddev) Z(winmm, midiStreamRestart, rbaddev) Z(winmm, midiStreamStop, rbaddev) \
    Z(winmm, midiStreamProperty, rbaddev) Z(winmm, mixerOpen, rbaddev) Z(winmm, mixerClose, rbaddev) Z(winmm, mixerGetLineInfoA, rbaddev) Z(winmm, mixerGetLineInfoW, rbaddev) \
    Z(winmm, mixerGetDevCapsA, rbaddev) Z(winmm, mixerGetDevCapsW, rbaddev) Z(winmm, mixerGetLineControlsA, rbaddev) Z(winmm, mixerGetLineControlsW, rbaddev) \
    Z(winmm, mixerGetControlDetailsA, rbaddev) Z(winmm, mixerGetControlDetailsW, rbaddev) Z(winmm, mixerSetControlDetails, rbaddev) \
    Z(winmm, auxGetDevCapsA, rbaddev) Z(winmm, auxGetDevCapsW, rbaddev) \
    Z(winmm, auxGetVolume, rbaddev) Z(winmm, auxSetVolume, rbaddev) \
    Z(winmm, joyGetNumDevs, r16) \
    Z(winmm, joyGetPosEx, joy_pos_ex) Z(winmm, joyGetPos, joy_pos) Z(winmm, joyGetDevCapsA, joy_caps_a) Z(winmm, joyGetDevCapsW, joy_caps_w) Z(winmm, joySetCapture, joy_no_device) \
    Z(winmm, joyReleaseCapture, joy_no_device) Z(winmm, joyConfigChanged, r0) Z(winmm, joyGetThreshold, joy_threshold) Z(winmm, joySetThreshold, joy_no_device) \
    Z(xinput1_4, XInputGetCapabilities, pad_caps) Z(xinput1_4, XInputGetBatteryInformation, pad_battery) \
    Z(xinput1_4, XInputGetKeystroke, pad_key) Z(xinput1_4, XInputGetDSoundAudioDeviceGuids, pad_guids) Z(xinput1_4, XInputGetAudioDeviceIds, pad_audio) Z(xinput1_4, XInputGetStateEx, pad_state_ex) \
    Z(xinput1_4, XInputEnable, pad_enable) \
    Z(xinput9_1_0, XInputGetCapabilities, pad_caps) /* 9.1.0 chỉ có bốn hàm */ \
    Z(xinput9_1_0, XInputGetDSoundAudioDeviceGuids, pad_guids) \
    \
    \
    Z(imm32, ImmGetDefaultIMEWnd, r0) \
    Z(imm32, ImmGetCompositionStringA, r0) Z(imm32, ImmGetCompositionStringW, r0) Z(imm32, ImmSetCompositionStringA, r0) Z(imm32, ImmSetCompositionStringW, r0) \
    Z(imm32, ImmGetCandidateListA, r0) Z(imm32, ImmGetCandidateListW, r0) Z(imm32, ImmGetCandidateListCountW, r0) Z(imm32, ImmSetCandidateWindow, r0) Z(imm32, ImmGetCandidateWindow, r0) \
    Z(imm32, ImmSetCompositionWindow, r0) Z(imm32, ImmGetCompositionWindow, r0) Z(imm32, ImmSetCompositionFontA, r0) Z(imm32, ImmSetCompositionFontW, r0) \
    Z(imm32, ImmIsIME, r0) Z(imm32, ImmGetIMEFileNameA, r0) Z(imm32, ImmGetIMEFileNameW, r0) \
    Z(imm32, ImmGetDescriptionA, r0) Z(imm32, ImmGetDescriptionW, r0) Z(imm32, ImmGetProperty, r0) Z(imm32, ImmEscapeA, r0) Z(imm32, ImmEscapeW, r0) Z(imm32, ImmIsUIMessageA, r0) \
    Z(imm32, ImmIsUIMessageW, r0) Z(imm32, ImmLockIMC, r0) Z(imm32, ImmUnlockIMC, r0) Z(imm32, ImmLockIMCC, r0) Z(imm32, ImmUnlockIMCC, r0) Z(imm32, ImmSimulateHotKey, r0) \
    Z(imm32, ImmGetGuideLineW, r0) \
    Z(imm32, ImmReleaseContext, r1) Z(imm32, ImmDestroyContext, r1) Z(imm32, ImmDisableIME, r1) Z(imm32, ImmDisableTextFrameService, r1) \
    Z(shcore, RegisterScaleChangeNotifications, r0) Z(shcore, UnregisterScaleChangeEvent, r0) \
    Z(dwmapi, DwmEnableComposition, r0) Z(dwmapi, DwmExtendFrameIntoClientArea, r0) Z(dwmapi, DwmSetWindowAttribute, r0) Z(dwmapi, DwmEnableBlurBehindWindow, r0) \
    Z(dwmapi, DwmDefWindowProc, r0) Z(dwmapi, DwmEnableMMCSS, r0) Z(dwmapi, DwmSetIconicThumbnail, r0) Z(dwmapi, DwmSetIconicLivePreviewBitmap, r0) Z(dwmapi, DwmInvalidateIconicBitmaps, r0) \
    Z(dwmapi, DwmGetCompositionTimingInfo, rfail) Z(dwmapi, DwmRegisterThumbnail, rfail) Z(dwmapi, DwmUpdateThumbnailProperties, rfail) Z(dwmapi, DwmUnregisterThumbnail, rfail) \
    Z(dwmapi, DwmQueryThumbnailSourceSize, rfail) \
    Z(uxtheme, IsThemeActive, r0) Z(uxtheme, IsAppThemed, r0) Z(uxtheme, IsCompositionActive, r0) Z(uxtheme, SetWindowTheme, r0) Z(uxtheme, OpenThemeData, r0) Z(uxtheme, OpenThemeDataEx, r0) \
    Z(uxtheme, OpenThemeDataForDpi, r0) Z(uxtheme, CloseThemeData, r0) Z(uxtheme, GetWindowTheme, r0) Z(uxtheme, EnableThemeDialogTexture, r0) Z(uxtheme, DrawThemeParentBackground, r0) \
    Z(uxtheme, SetWindowThemeAttribute, r0) Z(uxtheme, EnableTheming, r0) Z(uxtheme, GetThemeAppProperties, r7) Z(uxtheme, SetThemeAppProperties, r0) Z(uxtheme, BufferedPaintInit, r0) \
    Z(uxtheme, BufferedPaintUnInit, r0) Z(uxtheme, BeginBufferedPaint, r0) Z(uxtheme, EndBufferedPaint, r0) Z(uxtheme, IsThemePartDefined, r0) \
    Z(uxtheme, IsThemeBackgroundPartiallyTransparent, r0) Z(uxtheme, GetThemeSysColor, r0) Z(uxtheme, GetThemeSysSize, r0) Z(uxtheme, BufferedPaintSetAlpha, r0) \
    Z(uxtheme, BufferedPaintStopAllAnimations, r0) \
    Z(uxtheme, DrawThemeBackground, rfail) Z(uxtheme, DrawThemeBackgroundEx, rfail) Z(uxtheme, DrawThemeText, rfail) Z(uxtheme, DrawThemeTextEx, rfail) Z(uxtheme, DrawThemeEdge, rfail) \
    Z(uxtheme, GetThemeColor, rfail) Z(uxtheme, GetThemeFont, rfail) Z(uxtheme, GetThemeInt, rfail) Z(uxtheme, GetThemeMetric, rfail) Z(uxtheme, GetThemeMargins, rfail) \
    Z(uxtheme, GetThemePartSize, rfail) Z(uxtheme, GetThemeSysFont, rfail) Z(uxtheme, GetThemeBackgroundContentRect, rfail) Z(uxtheme, GetThemeBackgroundExtent, rfail) \
    Z(uxtheme, GetThemeTextExtent, rfail) Z(uxtheme, GetCurrentThemeName, rfail) Z(uxtheme, GetThemeTransitionDuration, rfail) \
    Z(comctl32, InitCommonControls, r1) Z(comctl32, InitCommonControlsEx, r1) \
    Z(comdlg32, ChooseColorA, r0) \
    Z(comdlg32, ChooseColorW, r0) Z(comdlg32, ChooseFontA, r0) Z(comdlg32, ChooseFontW, r0) Z(comdlg32, PrintDlgA, r0) Z(comdlg32, PrintDlgW, r0) Z(comdlg32, PageSetupDlgA, r0) \
    Z(comdlg32, PageSetupDlgW, r0) Z(comdlg32, FindTextA, r0) Z(comdlg32, FindTextW, r0) Z(comdlg32, ReplaceTextA, r0) Z(comdlg32, ReplaceTextW, r0) \
    Z(comdlg32, PrintDlgExA, rfail) Z(comdlg32, PrintDlgExW, rfail)

#define DECL(dll, name) u64 dll##_##name(Cpu *);
REAL(DECL)
#define ROW(dll, name) { #dll, #name, dll##_##name, NULL },
#define ROW2(dll, name, fn) { #dll, #name, fn, NULL },
const Api api_gui[] = { REAL(ROW) ALIAS(ROW2) FIXED(ROW2) { 0 } };
