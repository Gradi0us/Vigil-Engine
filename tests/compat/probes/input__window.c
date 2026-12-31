// Khu input: lớp cửa sổ, tạo cửa sổ, kiểu, khung, vị trí, phóng to thu nhỏ, chuyển toàn màn hình.
#include "../probe.h"
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")

static void pump(DWORD ms) {
    const DWORD t = GetTickCount(); MSG m; int n = 0;
    do { while (n++ < 5000 && PeekMessageW(&m, NULL, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessageW(&m); } Sleep(5); } while (GetTickCount() - t < ms);
}
static LRESULT CALLBACK plain(HWND h, UINT m, WPARAM w, LPARAM l) { return DefWindowProcW(h, m, w, l); }
static ATOM reg(const wchar_t *name, UINT style, int wnd_extra, int cls_extra) {
    WNDCLASSEXW c; memset(&c, 0, sizeof c);
    c.cbSize = sizeof c; c.style = style; c.lpfnWndProc = plain; c.hInstance = GetModuleHandleW(NULL); c.lpszClassName = name; c.cbWndExtra = wnd_extra; c.cbClsExtra = cls_extra;
    c.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW); c.hbrBackground = (HBRUSH)(COLOR_WINDOW + 1);
    return RegisterClassExW(&c);
}
static HWND mk(DWORD ex, DWORD st, int x, int y, int w, int h) { return CreateWindowExW(ex, L"VigilProbeWin", L"probe", st, x, y, w, h, NULL, NULL, GetModuleHandleW(NULL), NULL); }
static void rect_line(const char *name, const RECT *r) { char b[96]; snprintf(b, sizeof b, "%ld %ld %ld %ld", r->left, r->top, r->right, r->bottom); P_STR(name, b); }
static void size_line(const char *name, HWND h) { // cỡ ngoài, cỡ vùng client
    RECT w, c; char b[96]; memset(&w, 0, sizeof w); memset(&c, 0, sizeof c); GetWindowRect(h, &w); GetClientRect(h, &c);
    snprintf(b, sizeof b, "%ldx%ld client %ldx%ld", w.right - w.left, w.bottom - w.top, c.right - c.left, c.bottom - c.top); P_STR(name, b);
}

static void t_class(void) {
    const HINSTANCE me = GetModuleHandleW(NULL); WNDCLASSEXW c; HWND h; wchar_t name[64]; char aname[64];
    P_OK("register", reg(L"VigilProbeCls", CS_HREDRAW | CS_OWNDC, 16, 8));
    P_OK("register again", reg(L"VigilProbeCls", 0, 0, 0));
    P_OK("register other case", reg(L"VIGILPROBECLS", 0, 0, 0));
    memset(&c, 0, sizeof c); c.cbSize = sizeof c - 4; c.lpfnWndProc = plain; c.hInstance = me; c.lpszClassName = L"VigilProbeBad";
    P_OK("register bad cbSize", RegisterClassExW(&c));
    c.cbSize = sizeof c; c.lpszClassName = NULL; P_OK("register null name", RegisterClassExW(&c));
    c.lpszClassName = L"VigilProbeNeg"; c.cbWndExtra = -4; P_OK("register negative extra", RegisterClassExW(&c));
    memset(&c, 0, sizeof c); c.cbSize = sizeof c;
    P_OK("info", GetClassInfoExW(me, L"VigilProbeCls", &c));
    P_NUM("info.style", c.style); P_NUM("info.wndextra", c.cbWndExtra); P_NUM("info.clsextra", c.cbClsExtra); P_NUM("info.proc same", c.lpfnWndProc == plain); P_NUM("info.brush", (INT_PTR)c.hbrBackground);
    P_OK("info missing", GetClassInfoExW(me, L"VigilProbeNone", &c));
    P_OK("info BUTTON", GetClassInfoExW(NULL, L"BUTTON", &c)); P_NUM("BUTTON.style", c.style);
    P_OK("info EDIT", GetClassInfoExW(NULL, L"EDIT", &c)); P_NUM("EDIT.style", c.style);
    P_OK("info STATIC", GetClassInfoExW(NULL, L"STATIC", &c)); P_NUM("STATIC.style", c.style);
    h = CreateWindowExW(0, L"vigilprobecls", L"t", WS_OVERLAPPEDWINDOW, 10, 10, 300, 200, NULL, NULL, me, NULL);
    P_NUM("create with other case", h != NULL);
    P_NUM("GetClassNameW", GetClassNameW(h, name, 64)); P_WSTR("class name", name);
    P_NUM("GetClassNameA small", GetClassNameA(h, aname, 5)); P_STR("class name small", aname);
    P_VAL("GetClassLong style", GetClassLongPtrW(h, GCL_STYLE)); P_VAL("GetClassLong extra", GetClassLongPtrW(h, GCL_CBWNDEXTRA));
    P_NUM("GetClassLong atom>0", GetClassLongPtrW(h, GCW_ATOM) != 0);
    P_VAL("SetClassLong own 0", SetClassLongW(h, 0, 77)); P_VAL("GetClassLong own 0", GetClassLongW(h, 0)); P_VAL("GetClassLong own 8", GetClassLongW(h, 8));
    P_VAL("SetWindowLong extra 0", SetWindowLongW(h, 0, 123)); P_VAL("SetWindowLong extra 0 again", SetWindowLongW(h, 0, 5)); P_VAL("SetWindowLong extra 12", SetWindowLongW(h, 12, 9));
    P_VAL("SetWindowLong extra 16", SetWindowLongW(h, 16, 9)); P_VAL("GetWindowLong extra 13", GetWindowLongW(h, 13)); P_VAL("GetWindowLong -99", GetWindowLongW(h, -99));
    P_OK("unregister in use", UnregisterClassW(L"VigilProbeCls", me));
    DestroyWindow(h);
    P_NUM("unregister", UnregisterClassW(L"VigilProbeCls", me));
    P_OK("unregister gone", UnregisterClassW(L"VigilProbeCls", me));
    P_OK("create gone class", CreateWindowExW(0, L"VigilProbeCls", L"t", 0, 0, 0, 10, 10, NULL, NULL, me, NULL));
    P_OK("child without parent", CreateWindowExW(0, L"STATIC", L"t", WS_CHILD, 0, 0, 10, 10, NULL, NULL, me, NULL));
    P_OK("bad parent", CreateWindowExW(0, L"STATIC", L"t", WS_CHILD, 0, 0, 10, 10, (HWND)(LONG_PTR)0x7ffffff0, NULL, me, NULL));
}

static void t_adjust(void) {
    static const struct { const char *n; DWORD st, ex; BOOL menu; } k[] = {
        { "overlappedwindow", WS_OVERLAPPEDWINDOW, 0, FALSE }, { "overlappedwindow menu", WS_OVERLAPPEDWINDOW, 0, TRUE }, { "overlapped", WS_OVERLAPPED, 0, FALSE },
        { "caption", WS_CAPTION, 0, FALSE }, { "caption sysmenu minimize", WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX, 0, FALSE }, { "popup", WS_POPUP, 0, FALSE },
        { "popup border", WS_POPUP | WS_BORDER, 0, FALSE }, { "popup dlgframe", WS_POPUP | WS_DLGFRAME, 0, FALSE }, { "popup thickframe", WS_POPUP | WS_THICKFRAME, 0, FALSE },
        { "popupwindow caption", WS_POPUPWINDOW | WS_CAPTION, 0, FALSE }, { "child", WS_CHILD, 0, FALSE }, { "child border", WS_CHILD | WS_BORDER, 0, FALSE },
        { "clientedge", WS_OVERLAPPEDWINDOW, WS_EX_CLIENTEDGE, FALSE }, { "windowedge", WS_OVERLAPPEDWINDOW, WS_EX_WINDOWEDGE, FALSE }, { "toolwindow", WS_OVERLAPPEDWINDOW, WS_EX_TOOLWINDOW, FALSE },
        { "dlgmodal", WS_CAPTION, WS_EX_DLGMODALFRAME, FALSE }, { "staticedge", WS_POPUP, WS_EX_STATICEDGE, FALSE }, { "appwindow", WS_OVERLAPPEDWINDOW, WS_EX_APPWINDOW, FALSE },
        { "scrollbars", WS_OVERLAPPEDWINDOW | WS_VSCROLL | WS_HSCROLL, 0, FALSE }, { "topmost popup", WS_POPUP, WS_EX_TOPMOST, FALSE }, { "layered", WS_POPUP, WS_EX_LAYERED, FALSE } };
    int i; char b[80]; RECT r;
    for (i = 0; i < (int)(sizeof k / sizeof *k); i++) { SetRect(&r, 0, 0, 640, 480); snprintf(b, sizeof b, "adjust %s", k[i].n); P_NUM(b, AdjustWindowRectEx(&r, k[i].st, k[i].menu, k[i].ex)); snprintf(b, sizeof b, "rect %s", k[i].n); rect_line(b, &r); }
    SetRect(&r, 0, 0, 800, 600); P_NUM("AdjustWindowRect", AdjustWindowRect(&r, WS_OVERLAPPEDWINDOW, FALSE)); rect_line("AdjustWindowRect rect", &r);
    {
        typedef BOOL (WINAPI *Fn)(LPRECT, DWORD, BOOL, DWORD, UINT); Fn f = (Fn)(void *)GetProcAddress(GetModuleHandleW(L"user32.dll"), "AdjustWindowRectExForDpi"); static const UINT d[] = { 96, 120, 144, 192 };
        P_NUM("has AdjustWindowRectExForDpi", f != NULL);
        for (i = 0; f && i < 4; i++) { SetRect(&r, 0, 0, 640, 480); f(&r, WS_OVERLAPPEDWINDOW, FALSE, 0, d[i]); snprintf(b, sizeof b, "for dpi %u", d[i]); rect_line(b, &r); }
    }
    {
        static const struct { const char *n; int i; } m[] = { { "CYCAPTION", SM_CYCAPTION }, { "CXBORDER", SM_CXBORDER }, { "CXFIXEDFRAME", SM_CXFIXEDFRAME }, { "CXSIZEFRAME", SM_CXSIZEFRAME }, { "CXEDGE", SM_CXEDGE }, { "CYMENU", SM_CYMENU },
            { "CXPADDEDBORDER", SM_CXPADDEDBORDER }, { "CXVSCROLL", SM_CXVSCROLL }, { "CYHSCROLL", SM_CYHSCROLL }, { "CXMIN", SM_CXMIN }, { "CYMIN", SM_CYMIN }, { "CXMINTRACK", SM_CXMINTRACK }, { "CYMINTRACK", SM_CYMINTRACK }, { "CXICON", SM_CXICON }, { "CXSMICON", SM_CXSMICON },
            { "CXCURSOR", SM_CXCURSOR }, { "CXDOUBLECLK", SM_CXDOUBLECLK }, { "CXDRAG", SM_CXDRAG }, { "CYSMCAPTION", SM_CYSMCAPTION }, { "CMOUSEBUTTONS>0", -1 }, { "invalid 999", 999 } };
        for (i = 0; i < (int)(sizeof m / sizeof *m); i++) { snprintf(b, sizeof b, "metric %s", m[i].n); P_NUM(b, m[i].i < 0 ? 1 : GetSystemMetrics(m[i].i)); }
    }
}

static void t_create(void) {
    static const struct { const char *n; DWORD st, ex; int w, h; } k[] = {
        { "overlappedwindow", WS_OVERLAPPEDWINDOW, 0, 400, 300 }, { "overlapped", WS_OVERLAPPED, 0, 400, 300 }, { "popup", WS_POPUP, 0, 400, 300 }, { "popup border", WS_POPUP | WS_BORDER, 0, 400, 300 },
        { "caption", WS_CAPTION, 0, 400, 300 }, { "thickframe popup", WS_POPUP | WS_THICKFRAME, 0, 400, 300 }, { "clientedge", WS_OVERLAPPEDWINDOW, WS_EX_CLIENTEDGE, 400, 300 }, { "toolwindow", WS_OVERLAPPEDWINDOW, WS_EX_TOOLWINDOW, 400, 300 },
        { "topmost", WS_POPUP, WS_EX_TOPMOST, 400, 300 }, { "scrollbars", WS_OVERLAPPEDWINDOW | WS_VSCROLL | WS_HSCROLL, 0, 400, 300 }, { "tiny", WS_OVERLAPPEDWINDOW, 0, 1, 1 }, { "tiny popup", WS_POPUP, 0, 1, 1 }, { "zero popup", WS_POPUP, 0, 0, 0 },
        { "tiny caption", WS_CAPTION, 0, 1, 1 } };
    int i; char b[80]; HWND h; wchar_t t[32];
    reg(L"VigilProbeWin", 0, 0, 0);
    for (i = 0; i < (int)(sizeof k / sizeof *k); i++) {
        h = mk(k[i].ex, k[i].st, 40, 40, k[i].w, k[i].h);
        snprintf(b, sizeof b, "created %s", k[i].n); P_NUM(b, h != NULL);
        snprintf(b, sizeof b, "size %s", k[i].n); size_line(b, h);
        snprintf(b, sizeof b, "style %s", k[i].n); P_HR(b, GetWindowLongW(h, GWL_STYLE));
        snprintf(b, sizeof b, "exstyle %s", k[i].n); P_HR(b, GetWindowLongW(h, GWL_EXSTYLE));
        DestroyWindow(h);
    }
    h = mk(0, WS_OVERLAPPEDWINDOW, 40, 40, 400, 300);
    P_VAL("IsWindow", IsWindow(h)); P_VAL("IsWindowVisible", IsWindowVisible(h)); P_VAL("IsWindowEnabled", IsWindowEnabled(h)); P_VAL("IsWindowUnicode", IsWindowUnicode(h)); P_VAL("IsIconic", IsIconic(h)); P_VAL("IsZoomed", IsZoomed(h));
    P_NUM("SetWindowText", SetWindowTextW(h, L"abc\x00e9")); P_NUM("GetWindowTextLength", GetWindowTextLengthW(h)); P_NUM("GetWindowText", GetWindowTextW(h, t, 32)); P_WSTR("text", t);
    P_NUM("GetWindowText cut", GetWindowTextW(h, t, 3)); P_WSTR("text cut", t);
    P_NUM("same thread", GetWindowThreadProcessId(h, NULL) == GetCurrentThreadId());
    P_VAL("GetParent top", GetParent(h) != NULL); P_NUM("ancestor root is self", GetAncestor(h, GA_ROOT) == h); P_NUM("ancestor parent is desktop", GetAncestor(h, GA_PARENT) == GetDesktopWindow()); P_NUM("owner null", GetWindow(h, GW_OWNER) == NULL);
    P_NUM("userdata set", SetWindowLongPtrW(h, GWLP_USERDATA, 1234)); P_NUM("userdata get", GetWindowLongPtrW(h, GWLP_USERDATA));
    P_NUM("FindWindow", FindWindowW(L"VigilProbeWin", L"abc\x00e9") == h); P_OK("FindWindow none", FindWindowW(L"VigilProbeWin", L"nothing here"));
    P_NUM("SetProp", SetPropW(h, L"vp", (HANDLE)(LONG_PTR)7)); P_NUM("GetProp", (LONG_PTR)GetPropW(h, L"vp")); P_NUM("RemoveProp", (LONG_PTR)RemovePropW(h, L"vp")); P_NUM("GetProp gone", (LONG_PTR)GetPropW(h, L"vp"));
    P_VAL("EnableWindow off", EnableWindow(h, FALSE)); P_NUM("disabled style", (GetWindowLongW(h, GWL_STYLE) & WS_DISABLED) != 0); P_VAL("EnableWindow on", EnableWindow(h, TRUE));
    P_NUM("DestroyWindow", DestroyWindow(h)); P_VAL("DestroyWindow again", DestroyWindow(h)); P_VAL("IsWindow gone", IsWindow(h));
    { RECT r; P_VAL("GetWindowRect gone", GetWindowRect(h, &r)); P_VAL("GetClientRect gone", GetClientRect(h, &r)); P_VAL("SetWindowPos gone", SetWindowPos(h, NULL, 0, 0, 1, 1, 0)); P_VAL("ShowWindow gone", ShowWindow(h, SW_SHOW)); P_VAL("GetWindowText gone", GetWindowTextW(h, t, 8)); P_VAL("GetWindowLong gone", GetWindowLongW(h, GWL_STYLE)); P_VAL("SetWindowText gone", SetWindowTextW(h, L"")); P_OK("GetDC gone", GetDC(h)); P_VAL("InvalidateRect gone", InvalidateRect(h, NULL, FALSE)); P_VAL("SetTimer gone", SetTimer(h, 1, 100, NULL)); }
}

static BOOL CALLBACK count_cb(HWND h, LPARAM p) { (void)h; ++*(int *)p; return TRUE; }
static void t_child(void) {
    HWND p, a, b, own; int n = 0; POINT pt; RECT r;
    reg(L"VigilProbeWin", 0, 0, 0);
    p = mk(0, WS_POPUP, 60, 60, 300, 200);
    a = CreateWindowExW(0, L"VigilProbeWin", L"a", WS_CHILD | WS_VISIBLE, 10, 20, 100, 50, p, (HMENU)(LONG_PTR)11, GetModuleHandleW(NULL), NULL);
    b = CreateWindowExW(0, L"VigilProbeWin", L"b", WS_CHILD, 30, 40, 50, 50, p, (HMENU)(LONG_PTR)12, GetModuleHandleW(NULL), NULL);
    own = CreateWindowExW(0, L"VigilProbeWin", L"own", WS_POPUP, 0, 0, 50, 50, a, NULL, GetModuleHandleW(NULL), NULL);
    P_NUM("children made", a && b); EnumChildWindows(p, count_cb, (LPARAM)&n); P_NUM("EnumChildWindows", n);
    P_NUM("GetParent", GetParent(a) == p); P_NUM("IsChild", IsChild(p, a)); P_NUM("GetDlgCtrlID", GetDlgCtrlID(b)); P_NUM("GetDlgItem", GetDlgItem(p, 12) == b); P_OK("GetDlgItem none", GetDlgItem(p, 99));
    P_NUM("first child is a", GetWindow(p, GW_CHILD) == a); P_NUM("next is b", GetWindow(a, GW_HWNDNEXT) == b); P_NUM("last", GetWindow(a, GW_HWNDLAST) == b);
    P_NUM("owned popup owner is top level", GetWindow(own, GW_OWNER) == p); P_NUM("owned GetParent", GetParent(own) == p);
    P_VAL("child visible while parent hidden", IsWindowVisible(a)); P_NUM("child has visible style", (GetWindowLongW(a, GWL_STYLE) & WS_VISIBLE) != 0);
    pt.x = 1; pt.y = 2; ClientToScreen(a, &pt); GetWindowRect(p, &r); P_NUM("ClientToScreen dx", pt.x - r.left); P_NUM("ClientToScreen dy", pt.y - r.top);
    SetRect(&r, 0, 0, 5, 6); P_HR("MapWindowPoints", MapWindowPoints(a, p, (POINT *)&r, 2)); rect_line("mapped", &r);
    pt.x = 35; pt.y = 45; P_NUM("ChildWindowFromPoint", ChildWindowFromPoint(p, pt) == a); pt.x = 250; pt.y = 150; P_NUM("ChildWindowFromPoint self", ChildWindowFromPoint(p, pt) == p); pt.x = 900; P_NUM("ChildWindowFromPoint outside", ChildWindowFromPoint(p, pt) == NULL);
    P_NUM("SetWindowPos child", SetWindowPos(b, HWND_TOP, 1, 2, 33, 44, 0)); P_NUM("b is first now", GetWindow(p, GW_CHILD) == b);
    GetWindowRect(b, &r); MapWindowPoints(NULL, p, (POINT *)&r, 2); rect_line("b rect", &r);
    P_NUM("SetParent returns old", SetParent(b, a) == p); P_NUM("new parent", GetParent(b) == a); P_NUM("SetParent invalid", SetParent(a, a) == NULL);
    P_NUM("destroy parent", DestroyWindow(p)); P_NUM("child gone", IsWindow(a)); P_NUM("grandchild gone", IsWindow(b)); P_NUM("owned gone", IsWindow(own));
    p = CreateWindowExW(0, L"VigilProbeWin", L"m", 0, 0, 0, 0, 0, HWND_MESSAGE, NULL, GetModuleHandleW(NULL), NULL);
    P_NUM("message only", p != NULL); P_NUM("message only not enumerated", FindWindowW(L"VigilProbeWin", L"m") == NULL); P_NUM("found by FindWindowEx", FindWindowExW(HWND_MESSAGE, NULL, L"VigilProbeWin", L"m") == p); P_VAL("message only visible", IsWindowVisible(p));
    DestroyWindow(p);
}

static void t_show(void) {
    HWND h; WINDOWPLACEMENT wp; RECT r; MONITORINFO mi; memset(&mi, 0, sizeof mi); mi.cbSize = sizeof mi;
    reg(L"VigilProbeWin", 0, 0, 0);
    h = mk(0, WS_OVERLAPPEDWINDOW, 50, 50, 400, 300);
    P_NUM("ShowWindow show", ShowWindow(h, SW_SHOWNOACTIVATE)); pump(50); P_NUM("ShowWindow show again", ShowWindow(h, SW_SHOWNOACTIVATE)); P_NUM("visible", IsWindowVisible(h));
    P_NUM("ShowWindow maximize", ShowWindow(h, SW_SHOWMAXIMIZED)); pump(50); P_NUM("zoomed", IsZoomed(h)); P_NUM("style maximize", (GetWindowLongW(h, GWL_STYLE) & WS_MAXIMIZE) != 0);
    P_NUM("GetMonitorInfo", GetMonitorInfoW(MonitorFromWindow(h, MONITOR_DEFAULTTONEAREST), &mi)); P_NUM("primary", mi.dwFlags);
    GetWindowRect(h, &r); P_NUM("max left overhang", mi.rcWork.left - r.left); P_NUM("max top overhang", mi.rcWork.top - r.top); P_NUM("max right overhang", r.right - mi.rcWork.right); P_NUM("max bottom overhang", r.bottom - mi.rcWork.bottom);
    memset(&wp, 0, sizeof wp); wp.length = sizeof wp; P_NUM("GetWindowPlacement", GetWindowPlacement(h, &wp)); P_NUM("placement.showCmd", wp.showCmd); P_NUM("placement.flags", wp.flags); P_NUM("placement.w", wp.rcNormalPosition.right - wp.rcNormalPosition.left);
    P_NUM("ShowWindow minimize", ShowWindow(h, SW_MINIMIZE)); pump(50); P_NUM("iconic", IsIconic(h)); P_NUM("zoomed while iconic", IsZoomed(h));
    GetWindowRect(h, &r); P_NUM("iconic at -32000", r.left == -32000 && r.top == -32000); P_NUM("iconic w", r.right - r.left); P_NUM("iconic h", r.bottom - r.top); GetClientRect(h, &r); rect_line("iconic client", &r);
    wp.length = sizeof wp; GetWindowPlacement(h, &wp); P_NUM("iconic showCmd", wp.showCmd); P_NUM("iconic flags", wp.flags);
    P_NUM("ShowWindow restore", ShowWindow(h, SW_RESTORE)); pump(50); P_NUM("back to zoomed", IsZoomed(h)); P_NUM("ShowWindow restore 2", ShowWindow(h, SW_RESTORE)); pump(50); P_NUM("normal", !IsZoomed(h) && !IsIconic(h)); size_line("normal size", h);
    P_NUM("ShowWindow hide", ShowWindow(h, SW_HIDE)); P_NUM("ShowWindow hide again", ShowWindow(h, SW_HIDE)); P_NUM("hidden", IsWindowVisible(h));
    wp.length = sizeof wp; wp.flags = 0; wp.showCmd = SW_SHOWNOACTIVATE; SetRect(&wp.rcNormalPosition, 70, 80, 470, 380); P_NUM("SetWindowPlacement", SetWindowPlacement(h, &wp)); size_line("placed size", h); P_NUM("placed visible", IsWindowVisible(h));
    wp.length = 3; P_VAL("SetWindowPlacement bad length", SetWindowPlacement(h, &wp));
    DestroyWindow(h);
    h = mk(0, WS_POPUP, 50, 50, 400, 300); ShowWindow(h, SW_SHOWMAXIMIZED); pump(50); GetWindowRect(h, &r); P_NUM("popup maximized covers monitor", EqualRect(&r, &mi.rcMonitor)); GetClientRect(h, &r); P_NUM("popup client is monitor", r.right == mi.rcMonitor.right - mi.rcMonitor.left && r.bottom == mi.rcMonitor.bottom - mi.rcMonitor.top); DestroyWindow(h);
}

static void t_pos(void) {
    HWND h; RECT r; MONITORINFO mi; int i; HDWP d; WINDOWPLACEMENT wp;
    static const struct { const char *n; UINT f; int x, y, w, h; } k[] = { { "move", SWP_NOSIZE, 100, 90, 1, 1 }, { "size", SWP_NOMOVE, 0, 0, 320, 240 }, { "both", 0, 60, 70, 500, 350 }, { "small", 0, 60, 70, 10, 10 }, { "negative", 0, -20, -30, 300, 200 }, { "noop", SWP_NOMOVE | SWP_NOSIZE, 5, 5, 5, 5 } };
    char b[64]; reg(L"VigilProbeWin", 0, 0, 0);
    h = mk(0, WS_OVERLAPPEDWINDOW, 50, 50, 400, 300);
    for (i = 0; i < 6; i++) { snprintf(b, sizeof b, "SetWindowPos %s", k[i].n); P_NUM(b, SetWindowPos(h, NULL, k[i].x, k[i].y, k[i].w, k[i].h, k[i].f | SWP_NOZORDER | SWP_NOACTIVATE)); GetWindowRect(h, &r); snprintf(b, sizeof b, "rect %s", k[i].n); rect_line(b, &r); snprintf(b, sizeof b, "size %s", k[i].n); size_line(b, h); }
    P_NUM("SetWindowPos bad after", SetWindowPos(h, (HWND)(LONG_PTR)0x7ffffff0, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE));
    P_NUM("MoveWindow", MoveWindow(h, 20, 20, 333, 222, TRUE)); size_line("moved size", h);
    P_NUM("topmost", SetWindowPos(h, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE)); P_NUM("topmost bit", (GetWindowLongW(h, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0);
    P_NUM("notopmost", SetWindowPos(h, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE)); P_NUM("topmost bit off", (GetWindowLongW(h, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0);
    d = BeginDeferWindowPos(2); P_NUM("BeginDeferWindowPos", d != NULL); d = DeferWindowPos(d, h, NULL, 30, 30, 250, 260, SWP_NOZORDER | SWP_NOACTIVATE); P_NUM("DeferWindowPos", d != NULL); P_NUM("EndDeferWindowPos", EndDeferWindowPos(d)); size_line("deferred size", h);
    // chuyển sang toàn màn hình không viền rồi trở lại, như game làm
    memset(&mi, 0, sizeof mi); mi.cbSize = sizeof mi; GetMonitorInfoW(MonitorFromWindow(h, MONITOR_DEFAULTTOPRIMARY), &mi);
    SetWindowPos(h, NULL, 50, 50, 416, 339, SWP_NOZORDER | SWP_NOACTIVATE | SWP_SHOWWINDOW); memset(&wp, 0, sizeof wp); wp.length = sizeof wp; GetWindowPlacement(h, &wp); size_line("windowed", h);
    P_NUM("style was window", (SetWindowLongW(h, GWL_STYLE, WS_POPUP | WS_VISIBLE) & WS_CAPTION) == WS_CAPTION); size_line("style changed only", h);
    P_NUM("go fullscreen", SetWindowPos(h, HWND_TOP, mi.rcMonitor.left, mi.rcMonitor.top, mi.rcMonitor.right - mi.rcMonitor.left, mi.rcMonitor.bottom - mi.rcMonitor.top, SWP_FRAMECHANGED | SWP_NOOWNERZORDER | SWP_NOACTIVATE)); pump(50);
    GetWindowRect(h, &r); P_NUM("fullscreen rect", EqualRect(&r, &mi.rcMonitor)); GetClientRect(h, &r); P_NUM("fullscreen client", r.right == mi.rcMonitor.right - mi.rcMonitor.left && r.bottom == mi.rcMonitor.bottom - mi.rcMonitor.top);
    SetWindowLongW(h, GWL_STYLE, WS_OVERLAPPEDWINDOW | WS_VISIBLE); P_NUM("restore placement", SetWindowPlacement(h, &wp)); SetWindowPos(h, NULL, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_FRAMECHANGED | SWP_NOACTIVATE); pump(50); size_line("windowed again", h); P_HR("style again", GetWindowLongW(h, GWL_STYLE)); P_HR("exstyle again", GetWindowLongW(h, GWL_EXSTYLE));
    DestroyWindow(h);
}

static void t_layered(void) {
    HWND h; COLORREF key = 1; BYTE al = 1; DWORD f = 0; HRGN g; reg(L"VigilProbeWin", 0, 0, 0);
    h = mk(0, WS_POPUP, 50, 50, 200, 100);
    P_VAL("SetLayered without style", SetLayeredWindowAttributes(h, 0, 128, LWA_ALPHA)); SetWindowLongW(h, GWL_EXSTYLE, WS_EX_LAYERED); P_VAL("GetLayered before set", GetLayeredWindowAttributes(h, &key, &al, &f));
    P_NUM("SetLayered", SetLayeredWindowAttributes(h, RGB(1, 2, 3), 77, LWA_ALPHA | LWA_COLORKEY)); P_NUM("GetLayered", GetLayeredWindowAttributes(h, &key, &al, &f)); P_NUM("key", key); P_NUM("alpha", al); P_NUM("flags", f);
    P_NUM("GetWindowRgn none", GetWindowRgn(h, g = CreateRectRgn(0, 0, 1, 1))); P_NUM("SetWindowRgn", SetWindowRgn(h, CreateRectRgn(5, 5, 50, 60), FALSE)); P_NUM("GetWindowRgn", GetWindowRgn(h, g)); { RECT r; GetRgnBox(g, &r); rect_line("rgn", &r); } DeleteObject(g);
    P_NUM("SetWindowDisplayAffinity", SetWindowDisplayAffinity(h, WDA_MONITOR)); f = 9; P_NUM("GetWindowDisplayAffinity", GetWindowDisplayAffinity(h, &f)); P_NUM("affinity", f);
    { TITLEBARINFO ti; memset(&ti, 0, sizeof ti); ti.cbSize = sizeof ti; P_NUM("GetTitleBarInfo", GetTitleBarInfo(h, &ti)); } P_NUM("IsHungAppWindow", IsHungAppWindow(h)); P_NUM("FlashWindow", FlashWindow(h, FALSE));
    { WINDOWINFO wi; memset(&wi, 0, sizeof wi); wi.cbSize = sizeof wi; P_NUM("GetWindowInfo", GetWindowInfo(h, &wi)); P_NUM("wi.cxWindowBorders", wi.cxWindowBorders); P_HR("wi.dwStyle", wi.dwStyle); P_NUM("wi.wCreatorVersion", wi.wCreatorVersion); }
    DestroyWindow(h);
}
PROBE_MAIN({ "class", t_class }, { "adjust", t_adjust }, { "create", t_create }, { "child", t_child }, { "show", t_show }, { "pos", t_pos }, { "layered", t_layered })
