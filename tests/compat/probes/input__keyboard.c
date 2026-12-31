// Khu input: bảng phím bàn phím Mỹ. Nạp thẳng bố cục 00000409 rồi dùng các hàm Ex, không tuỳ bố cục đang chọn của máy.
#include "../probe.h"
#pragma comment(lib, "user32.lib")

static HKL us;
static void load(void) { us = LoadKeyboardLayoutW(L"00000409", KLF_ACTIVATE | KLF_NOTELLSHELL); }
static void t_layout(void) {
    char n[KL_NAMELENGTH] = ""; HKL l[16]; int k; load(); P_NUM("layout", us != NULL); P_HR("layout low", LOWORD((UINT_PTR)us)); P_NUM("GetKeyboardLayoutName", GetKeyboardLayoutNameA(n)); P_STR("layout name", n); k = GetKeyboardLayoutList(16, l); P_NUM("layout list > 0", k > 0); P_NUM("list count matches", GetKeyboardLayoutList(0, NULL) == k); P_HR("current layout low", LOWORD((UINT_PTR)GetKeyboardLayout(0))); P_NUM("keyboard type", GetKeyboardType(0)); P_NUM("function keys", GetKeyboardType(2)); P_NUM("oem code page", GetKBCodePage());
}
static void t_mapvk(void) {
    static const UINT ty[] = { MAPVK_VK_TO_VSC, MAPVK_VSC_TO_VK, MAPVK_VK_TO_CHAR, MAPVK_VSC_TO_VK_EX, MAPVK_VK_TO_VSC_EX }; int t, i, j; char n[48], line[128]; load();
    for (t = 0; t < 5; t++) for (i = 0; i < 256; i += 8) { line[0] = 0; for (j = 0; j < 8; j++) sprintf(line + strlen(line), "%x ", MapVirtualKeyExW(i + j, ty[t], us)); snprintf(n, sizeof n, "map%u %02x", ty[t], i); P_STR(n, line); }
    for (i = 0; i < 0x60; i += 8) { line[0] = 0; for (j = 0; j < 8; j++) sprintf(line + strlen(line), "%x ", MapVirtualKeyExW(0xe000 | (i + j), MAPVK_VSC_TO_VK_EX, us)); snprintf(n, sizeof n, "map3 e0%02x", i); P_STR(n, line); }
    P_NUM("e1 1d", MapVirtualKeyExW(0xe11d, MAPVK_VSC_TO_VK_EX, us)); P_NUM("bad type", MapVirtualKeyExW('A', 77, us));
}
static void chars(const char *mode, const BYTE *st) { // mỗi phím ra gì, 8 phím một dòng
    int i, j, k; char n[64], line[256]; WCHAR w[8];
    for (i = 0; i < 256; i += 8) {
        line[0] = 0;
        for (j = 0; j < 8; j++) { const UINT vk = i + j; int r; memset(w, 0, sizeof w); r = ToUnicodeEx(vk, MapVirtualKeyExW(vk, MAPVK_VK_TO_VSC, us), st, w, 8, 0, us); sprintf(line + strlen(line), "%d", r); for (k = 0; k < r && k < 4; k++) sprintf(line + strlen(line), ":%x", w[k]); strcat(line, " "); }
        snprintf(n, sizeof n, "%s %02x", mode, i); P_STR(n, line);
    }
}
static void t_tounicode(void) {
    BYTE st[256]; WCHAR w[4]; WORD a = 0; load();
    memset(st, 0, 256); chars("plain", st); st[VK_SHIFT] = 0x80; chars("shift", st); st[VK_CAPITAL] = 1; chars("shift caps", st); st[VK_SHIFT] = 0; chars("caps", st);
    memset(st, 0, 256); st[VK_CONTROL] = 0x80; chars("ctrl", st); st[VK_SHIFT] = 0x80; chars("ctrl shift", st); st[VK_SHIFT] = 0; st[VK_MENU] = 0x80; chars("ctrl alt", st); st[VK_CONTROL] = 0; chars("alt", st);
    memset(st, 0, 256); st[VK_NUMLOCK] = 1; chars("numlock", st);
    memset(st, 0, 256); P_NUM("key up", ToUnicodeEx('A', 0x801e, st, w, 4, 0, us)); P_NUM("zero buffer", ToUnicodeEx('A', 0x1e, st, w, 0, 0, us)); P_NUM("ToAsciiEx", ToAsciiEx('A', 0x1e, st, &a, 0, us)); P_NUM("ToAsciiEx char", a & 0xff);
}
static void t_scan(void) {
    int i, j; char n[32], line[128]; load(); for (i = 0; i < 128; i += 8) { line[0] = 0; for (j = 0; j < 8; j++) sprintf(line + strlen(line), "%x ", (unsigned short)VkKeyScanExW((WCHAR)(i + j), us)); snprintf(n, sizeof n, "vkscan %02x", i); P_STR(n, line); }
    P_NUM("vkscan e9", VkKeyScanExW(0xe9, us)); P_NUM("vkscan A form", VkKeyScanExA('Z', us)); P_HR("OemKeyScan a", OemKeyScan('a')); P_HR("OemKeyScan A", OemKeyScan('A'));
}
static void t_names(void) {
    int s; char n[48], b[64]; WCHAR w[64]; load();
    for (s = 0; s < 0x80; s++) { const int r = GetKeyNameTextW(s << 16, w, 64); snprintf(n, sizeof n, "name %02x", s); if (r) P_WSTR(n, w); else P_NUM(n, 0); }
    { static const int e[] = { 0x1c, 0x1d, 0x35, 0x37, 0x38, 0x45, 0x46, 0x47, 0x48, 0x49, 0x4b, 0x4d, 0x4f, 0x50, 0x51, 0x52, 0x53, 0x5b, 0x5c, 0x5d }; int i; for (i = 0; i < 20; i++) { const int r = GetKeyNameTextW(e[i] << 16 | 1 << 24, w, 64); snprintf(n, sizeof n, "name ext %02x", e[i]); if (r) P_WSTR(n, w); else P_NUM(n, 0); } }
    P_NUM("no left right", GetKeyNameTextW(0x36 << 16 | 1 << 25, w, 64)); P_WSTR("rshift without side", w); P_NUM("A form", GetKeyNameTextA(0x39 << 16, b, 64)); P_STR("A text", b); P_NUM("cut", GetKeyNameTextA(0x39 << 16, b, 3)); P_STR("cut text", b);
}
static void t_state(void) {
    BYTE st[256], g[256]; int i, n = 0; MSG m; PeekMessageW(&m, NULL, 0, 0, PM_NOREMOVE);
    memset(st, 0, 256); st['Q'] = 0x80; st[VK_CAPITAL] = 1; P_NUM("SetKeyboardState", SetKeyboardState(st)); P_NUM("GetKeyboardState", GetKeyboardState(g)); P_NUM("Q", g['Q']); P_NUM("caps", g[VK_CAPITAL]); P_NUM("GetKeyState Q", GetKeyState('Q')); P_NUM("GetKeyState caps", GetKeyState(VK_CAPITAL)); P_NUM("GetKeyState W", GetKeyState('W')); P_NUM("async Q not affected", (GetAsyncKeyState('Q') & 0x8000) != 0);
    memset(st, 0, 256); SetKeyboardState(st); GetKeyboardState(g); for (i = 0; i < 256; i++) n += g[i] != 0; P_NUM("cleared", n); P_NUM("async bad vk", GetAsyncKeyState(300)); P_OK("GetKeyboardState null", GetKeyboardState(NULL));
}
static LRESULT CALLBACK cproc(HWND h, UINT m, WPARAM w, LPARAM l) { return DefWindowProcW(h, m, w, l); }
static void translate(HWND h, const char *n, UINT msg, WPARAM vk, LPARAM lp) { MSG m; char b[128] = ""; int k = 0; memset(&m, 0, sizeof m); m.hwnd = h; m.message = msg; m.wParam = vk; m.lParam = lp; sprintf(b, "%d", TranslateMessage(&m)); while (k++ < 4 && PeekMessageW(&m, h, WM_KEYFIRST, WM_KEYLAST, PM_REMOVE)) sprintf(b + strlen(b), " %x:%x:%x", m.message, (unsigned)m.wParam, (unsigned)m.lParam); P_STR(n, b); }
static void t_translate(void) {
    BYTE st[256]; WNDCLASSW c; HWND h; load(); memset(&c, 0, sizeof c); c.lpfnWndProc = cproc; c.hInstance = GetModuleHandleW(NULL); c.lpszClassName = L"VigilProbeKey"; RegisterClassW(&c); h = CreateWindowExW(0, L"VigilProbeKey", L"k", WS_POPUP, 0, 0, 9, 9, NULL, NULL, c.hInstance, NULL);
    memset(st, 0, 256); SetKeyboardState(st); translate(h, "A down", WM_KEYDOWN, 'A', 0x001e0001); translate(h, "A up", WM_KEYUP, 'A', 0xc01e0001); translate(h, "F1 down", WM_KEYDOWN, VK_F1, 0x003b0001); translate(h, "enter", WM_KEYDOWN, VK_RETURN, 0x001c0001); translate(h, "esc", WM_KEYDOWN, VK_ESCAPE, 0x00010001); translate(h, "tab", WM_KEYDOWN, VK_TAB, 0x000f0001); translate(h, "back", WM_KEYDOWN, VK_BACK, 0x000e0001); translate(h, "left", WM_KEYDOWN, VK_LEFT, 0x014b0001); translate(h, "delete", WM_KEYDOWN, VK_DELETE, 0x01530001); translate(h, "syskey A", WM_SYSKEYDOWN, 'A', 0x201e0001); translate(h, "packet", WM_KEYDOWN, VK_PACKET | 0x20ac0000, 1); translate(h, "not key", WM_USER, 1, 1);
    st[VK_SHIFT] = 0x80; SetKeyboardState(st); translate(h, "shift 1", WM_KEYDOWN, '1', 0x00020001); translate(h, "repeat 5", WM_KEYDOWN, 'B', 0x40300005); memset(st, 0, 256); st[VK_CONTROL] = 0x80; SetKeyboardState(st); translate(h, "ctrl C", WM_KEYDOWN, 'C', 0x002e0001); memset(st, 0, 256); SetKeyboardState(st); DestroyWindow(h);
}
PROBE_MAIN({ "layout", t_layout }, { "mapvk", t_mapvk }, { "tounicode", t_tounicode }, { "scan", t_scan }, { "names", t_names }, { "state", t_state }, { "translate", t_translate })
