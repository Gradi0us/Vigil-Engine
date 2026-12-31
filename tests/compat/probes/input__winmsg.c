// Khu input: thứ tự thông điệp khi tạo, hiện, đổi cỡ, đổi kiểu, thu nhỏ, đóng cửa sổ. Mỗi việc in một dòng là chuỗi thông điệp nhận được.
#include "../probe.h"
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")

enum { G_POS = 1, G_ACT = 2, G_PAINT = 4, G_ALL = 7 };
static const struct { UINT m; int g; const char *n; } names[] = {
    { WM_GETMINMAXINFO, G_POS, "GETMINMAXINFO" }, { WM_NCCREATE, G_POS, "NCCREATE" }, { WM_NCCALCSIZE, G_POS, "NCCALCSIZE" }, { WM_CREATE, G_POS, "CREATE" }, { WM_SHOWWINDOW, G_POS, "SHOWWINDOW" },
    { WM_WINDOWPOSCHANGING, G_POS, "POSCHANGING" }, { WM_WINDOWPOSCHANGED, G_POS, "POSCHANGED" }, { WM_SIZE, G_POS, "SIZE" }, { WM_MOVE, G_POS, "MOVE" }, { WM_DESTROY, G_POS, "DESTROY" }, { WM_NCDESTROY, G_POS, "NCDESTROY" },
    { WM_CLOSE, G_POS, "CLOSE" }, { WM_STYLECHANGING, G_POS, "STYLECHANGING" }, { WM_STYLECHANGED, G_POS, "STYLECHANGED" }, { WM_ENABLE, G_POS, "ENABLE" }, { WM_SETTEXT, G_POS, "SETTEXT" }, { WM_GETTEXT, G_POS, "GETTEXT" },
    { WM_SYSCOMMAND, G_POS, "SYSCOMMAND" }, { WM_PARENTNOTIFY, G_POS, "PARENTNOTIFY" }, { WM_QUERYOPEN, G_POS, "QUERYOPEN" }, { WM_CAPTURECHANGED, G_POS, "CAPTURECHANGED" }, { WM_SETREDRAW, G_POS, "SETREDRAW" }, { WM_CANCELMODE, G_POS, "CANCELMODE" },
    { WM_ACTIVATEAPP, G_ACT, "ACTIVATEAPP" }, { WM_NCACTIVATE, G_ACT, "NCACTIVATE" }, { WM_ACTIVATE, G_ACT, "ACTIVATE" }, { WM_SETFOCUS, G_ACT, "SETFOCUS" }, { WM_KILLFOCUS, G_ACT, "KILLFOCUS" },
    { WM_NCPAINT, G_PAINT, "NCPAINT" }, { WM_ERASEBKGND, G_PAINT, "ERASEBKGND" }, { WM_PAINT, G_PAINT, "PAINT" } };
static char seq[4096]; static int groups = G_POS; static HWND watch; static const char *who;
static LPARAM last_size, last_move; static WPARAM last_size_kind, show_w; static LPARAM show_l; static UINT pos_flags; static int deny; static CREATESTRUCTW made; static LRESULT close_handled;
static void add(const char *s) { if (strlen(seq) + strlen(s) + 2 < sizeof seq) { if (seq[0]) strcat(seq, " "); strcat(seq, s); } }
static LRESULT CALLBACK spy(HWND h, UINT m, WPARAM w, LPARAM l) {
    int i;
    if (!watch || h == watch) for (i = 0; i < (int)(sizeof names / sizeof *names); i++) if (names[i].m == m && (names[i].g & groups)) add(names[i].n);
    if (m == WM_SIZE) last_size = l, last_size_kind = w;
    if (m == WM_MOVE) last_move = l;
    if (m == WM_SHOWWINDOW) show_w = w, show_l = l;
    if (m == WM_WINDOWPOSCHANGED) pos_flags = ((WINDOWPOS *)l)->flags;
    if (m == WM_NCCREATE) made = *(CREATESTRUCTW *)l;
    if (m == WM_NCCREATE && deny == 1) return FALSE;
    if (m == WM_CREATE && deny == 2) return -1;
    if (m == WM_CLOSE && close_handled) return 0;
    return DefWindowProcW(h, m, w, l);
}
static void pump(DWORD ms) { const DWORD t = GetTickCount(); MSG m; int n = 0; do { while (n++ < 5000 && PeekMessageW(&m, NULL, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessageW(&m); } Sleep(5); } while (GetTickCount() - t < ms); }
static void setup(void) { WNDCLASSEXW c; memset(&c, 0, sizeof c); c.cbSize = sizeof c; c.lpfnWndProc = spy; c.hInstance = GetModuleHandleW(NULL); c.lpszClassName = L"VigilProbeSpy"; c.hCursor = LoadCursorW(NULL, (LPCWSTR)IDC_ARROW); c.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH); RegisterClassExW(&c); }
static HWND mk(DWORD st, int x, int y, int w, int h, HWND p, void *param) { return CreateWindowExW(0, L"VigilProbeSpy", L"spy", st, x, y, w, h, p, NULL, GetModuleHandleW(NULL), param); }
static void done(const char *n) { P_STR(n, seq); seq[0] = 0; }

static void t_create(void) {
    HWND h; setup(); (void)who;
    h = mk(WS_OVERLAPPEDWINDOW, 50, 50, 400, 300, NULL, (void *)(LONG_PTR)42); done("overlapped hidden");
    P_NUM("cs.param", (LONG_PTR)made.lpCreateParams); P_NUM("cs.cx", made.cx); P_NUM("cs.cy", made.cy); P_NUM("cs.x", made.x); P_HR("cs.style", made.style); P_HR("cs.ex", made.dwExStyle); P_NUM("cs.parent null", made.hwndParent == NULL);
    DestroyWindow(h); done("destroy hidden");
    h = mk(WS_POPUP, 50, 50, 400, 300, NULL, NULL); done("popup hidden"); P_NUM("popup size w", LOWORD(last_size)); P_NUM("popup size h", HIWORD(last_size)); DestroyWindow(h); seq[0] = 0;
    h = mk(WS_OVERLAPPED, 50, 50, 400, 300, NULL, NULL); done("plain overlapped"); P_HR("plain style", GetWindowLongW(h, GWL_STYLE)); P_HR("plain cs.style", made.style); DestroyWindow(h); seq[0] = 0;
    h = mk(WS_POPUP | WS_CAPTION, 50, 50, 400, 300, NULL, NULL); done("popup caption"); DestroyWindow(h); seq[0] = 0;
    deny = 1; h = mk(WS_POPUP, 50, 50, 40, 30, NULL, NULL); P_NUM("ncreate denied", h != NULL); done("ncreate denied order");
    deny = 2; h = mk(WS_POPUP, 50, 50, 40, 30, NULL, NULL); P_NUM("create denied", h != NULL); done("create denied order"); deny = 0;
    h = mk(WS_OVERLAPPEDWINDOW, CW_USEDEFAULT, 0, CW_USEDEFAULT, 0, NULL, NULL); { RECT r; GetWindowRect(h, &r); P_NUM("default size positive", r.right > r.left && r.bottom > r.top); } DestroyWindow(h); seq[0] = 0;
}
static void t_child(void) {
    HWND p, k; setup(); p = mk(WS_POPUP, 50, 50, 300, 200, NULL, NULL); seq[0] = 0;
    watch = p; k = mk(WS_CHILD | WS_VISIBLE, 5, 6, 70, 80, p, NULL); done("parent sees create");
    watch = NULL; seq[0] = 0; DestroyWindow(k); done("both see destroy");
    k = mk(WS_CHILD, 5, 6, 70, 80, p, NULL); done("child hidden"); P_NUM("child move x", (short)LOWORD(last_move)); P_NUM("child move y", (short)HIWORD(last_move));
    ShowWindow(k, SW_SHOW); done("child show"); MoveWindow(k, 8, 9, 60, 60, FALSE); done("child MoveWindow"); ShowWindow(k, SW_HIDE); done("child hide");
    watch = k; DestroyWindow(p); done("child when parent dies"); watch = NULL; seq[0] = 0;
}
static void t_pos(void) {
    HWND h; setup(); h = mk(WS_OVERLAPPEDWINDOW, 50, 50, 400, 300, NULL, NULL); seq[0] = 0;
    SetWindowPos(h, NULL, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_SHOWWINDOW); done("show by SetWindowPos"); P_HR("show flags", pos_flags & 0xfff);
    SetWindowPos(h, NULL, 60, 60, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE); done("move"); P_HR("move flags", pos_flags & 0xfff); P_NUM("move x", (short)LOWORD(last_move)); P_NUM("move y", (short)HIWORD(last_move));
    SetWindowPos(h, NULL, 0, 0, 450, 350, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE); done("size"); P_HR("size flags", pos_flags & 0xfff); P_NUM("size kind", last_size_kind); P_NUM("size w", LOWORD(last_size)); P_NUM("size h", HIWORD(last_size));
    SetWindowPos(h, NULL, 70, 70, 460, 360, SWP_NOZORDER | SWP_NOACTIVATE); done("move and size");
    SetWindowPos(h, NULL, 70, 70, 460, 360, SWP_NOZORDER | SWP_NOACTIVATE); done("no change");
    SetWindowPos(h, NULL, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED); done("frame changed"); P_HR("frame flags", pos_flags & 0xfff);
    SetWindowPos(h, NULL, 0, 0, 470, 370, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_NOSENDCHANGING); done("nosendchanging");
    MoveWindow(h, 80, 80, 480, 380, TRUE); done("MoveWindow");
    SetWindowPos(h, NULL, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_HIDEWINDOW); done("hide by SetWindowPos"); P_HR("hide flags", pos_flags & 0xfff);
    SetWindowLongW(h, GWL_STYLE, WS_POPUP); done("SetWindowLong style"); SetWindowLongW(h, GWL_EXSTYLE, 0); done("SetWindowLong exstyle"); SetWindowLongPtrW(h, GWLP_USERDATA, 3); done("SetWindowLong userdata");
    EnableWindow(h, FALSE); done("disable"); EnableWindow(h, FALSE); done("disable again"); EnableWindow(h, TRUE); done("enable"); SetWindowTextW(h, L"x"); done("SetWindowText"); { wchar_t t[8]; GetWindowTextW(h, t, 8); } done("GetWindowText");
    SetCapture(h); ReleaseCapture(); done("capture released"); SetCapture(h); SetCapture(h); done("capture twice"); ReleaseCapture(); seq[0] = 0;
    DestroyWindow(h); done("destroy");
}
static void t_show(void) {
    HWND h; setup(); h = mk(WS_OVERLAPPEDWINDOW, 50, 50, 400, 300, NULL, NULL); seq[0] = 0;
    ShowWindow(h, SW_SHOWNOACTIVATE); done("show"); P_NUM("show wparam", show_w); P_NUM("show lparam", show_l); ShowWindow(h, SW_SHOWNOACTIVATE); done("show again"); pump(80); seq[0] = 0;
    ShowWindow(h, SW_HIDE); done("hide"); P_NUM("hide wparam", show_w); ShowWindow(h, SW_SHOWNA); done("showna"); pump(80); seq[0] = 0;
    ShowWindow(h, SW_SHOWMAXIMIZED); done("maximize"); P_NUM("maximize kind", last_size_kind); pump(80); seq[0] = 0;
    ShowWindow(h, SW_SHOWNOACTIVATE); done("restore"); P_NUM("restore kind", last_size_kind); pump(80); seq[0] = 0;
    ShowWindow(h, SW_SHOWMINNOACTIVE); done("minimize"); P_NUM("minimize kind", last_size_kind); P_NUM("minimize size", last_size); pump(80); seq[0] = 0;
    ShowWindow(h, SW_SHOWNOACTIVATE); done("unminimize"); P_NUM("unminimize kind", last_size_kind); pump(80); seq[0] = 0;
    SendMessageW(h, WM_SYSCOMMAND, SC_MAXIMIZE, 0); done("SC_MAXIMIZE"); P_NUM("SC_MAXIMIZE zoomed", IsZoomed(h)); SendMessageW(h, WM_SYSCOMMAND, SC_RESTORE, 0); P_NUM("SC_RESTORE zoomed", IsZoomed(h)); seq[0] = 0;
    close_handled = 1; SendMessageW(h, WM_SYSCOMMAND, SC_CLOSE, 0); done("SC_CLOSE handled"); P_NUM("still there", IsWindow(h)); close_handled = 0; SendMessageW(h, WM_CLOSE, 0, 0); done("WM_CLOSE default"); P_NUM("gone", IsWindow(h));
}
static void t_paint(void) {
    HWND h; RECT r; PAINTSTRUCT ps; HDC dc; HRGN g; setup(); h = mk(WS_POPUP, 50, 50, 200, 100, NULL, NULL); P_NUM("hidden GetUpdateRect", GetUpdateRect(h, &r, FALSE)); ShowWindow(h, SW_SHOWNOACTIVATE); pump(100); seq[0] = 0; groups = G_PAINT;
    P_NUM("clean", GetUpdateRect(h, NULL, FALSE)); P_NUM("InvalidateRect", InvalidateRect(h, NULL, TRUE)); P_NUM("dirty", GetUpdateRect(h, &r, FALSE)); P_NUM("dirty w", r.right); P_NUM("dirty h", r.bottom);
    UpdateWindow(h); done("UpdateWindow"); UpdateWindow(h); done("UpdateWindow clean");
    SetRect(&r, 10, 10, 20, 20); InvalidateRect(h, &r, FALSE); SetRect(&r, 30, 30, 50, 60); InvalidateRect(h, &r, FALSE); GetUpdateRect(h, &r, FALSE); P_NUM("union l", r.left); P_NUM("union b", r.bottom); g = CreateRectRgn(0, 0, 0, 0); P_NUM("GetUpdateRgn", GetUpdateRgn(h, g, FALSE)); DeleteObject(g);
    dc = BeginPaint(h, &ps); P_NUM("BeginPaint", dc != NULL); P_NUM("fErase", ps.fErase); P_NUM("rcPaint r", ps.rcPaint.right); EndPaint(h, &ps); done("BeginPaint noerase"); P_NUM("clean after", GetUpdateRect(h, NULL, FALSE));
    InvalidateRect(h, NULL, TRUE); ValidateRect(h, NULL); P_NUM("ValidateRect", GetUpdateRect(h, NULL, FALSE)); RedrawWindow(h, NULL, NULL, RDW_INVALIDATE | RDW_UPDATENOW | RDW_ERASE); done("RedrawWindow now"); InvalidateRect(h, NULL, TRUE); RedrawWindow(h, NULL, NULL, RDW_ERASENOW); done("RedrawWindow erasenow"); ValidateRect(h, NULL);
    { MSG m; int n = 0; InvalidateRect(h, NULL, TRUE); PostMessageW(h, WM_USER, 0, 0); while (n < 3 && PeekMessageW(&m, h, 0, 0, PM_REMOVE)) { char b[32]; snprintf(b, sizeof b, "queue %d", n++); P_NUM(b, m.message); DispatchMessageW(&m); } }
    groups = G_POS; DestroyWindow(h); seq[0] = 0;
}
static void t_activate(void) { // máy đáp án có thể không cho giành tiêu điểm: khi đó bỏ qua
    HWND a, b, k; setup(); a = mk(WS_POPUP, 50, 50, 200, 100, NULL, NULL); b = mk(WS_POPUP, 80, 80, 200, 100, NULL, NULL); seq[0] = 0; groups = G_ACT; watch = a; ShowWindow(a, SW_SHOW); SetForegroundWindow(a); pump(200);
    if (GetForegroundWindow() != a) { P_SKIP("first activate"); groups = G_POS; watch = NULL; DestroyWindow(a); DestroyWindow(b); return; }
    done("first activate"); P_NUM("active", GetActiveWindow() == a); P_NUM("focus", GetFocus() == a);
    ShowWindow(b, SW_SHOW); pump(100); done("a loses to b"); P_NUM("b active", GetActiveWindow() == b); watch = b; seq[0] = 0; SetActiveWindow(a); pump(50); done("b loses to a"); watch = NULL;
    seq[0] = 0; P_NUM("SetFocus old is a", SetFocus(b) == a); pump(50); done("SetFocus other top"); P_NUM("SetFocus activates", GetActiveWindow() == b);
    k = CreateWindowExW(0, L"VigilProbeSpy", L"k", WS_CHILD | WS_VISIBLE, 0, 0, 10, 10, b, NULL, GetModuleHandleW(NULL), NULL); seq[0] = 0; SetFocus(k); done("SetFocus child"); P_NUM("active stays b", GetActiveWindow() == b); SetFocus(NULL); done("SetFocus null"); P_NUM("no focus", GetFocus() == NULL); SetFocus(k); seq[0] = 0;
    ShowWindow(b, SW_HIDE); pump(50); done("hide focused"); P_NUM("a active after hide", GetActiveWindow() == a); EnableWindow(a, FALSE); P_NUM("focus after disable", GetFocus() == NULL); P_OK("SetFocus bad", SetFocus((HWND)(LONG_PTR)0x7ffffff0));
    groups = G_POS; DestroyWindow(b); DestroyWindow(a); seq[0] = 0;
}
static void t_defproc(void) {
    HWND h; RECT r; MINMAXINFO mm; setup(); h = mk(WS_OVERLAPPEDWINDOW, 100, 100, 400, 300, NULL, NULL); GetWindowRect(h, &r);
#define HT(n, x, y) P_NUM("hit " n, DefWindowProcW(h, WM_NCHITTEST, 0, MAKELPARAM(r.left + (x), r.top + (y))))
    HT("client", 200, 150); HT("caption", 150, 15); HT("left", 3, 150); HT("topleft", 2, 2); HT("bottomright", 397, 297); HT("sysmenu", 15, 15); HT("outside", -50, -50); HT("bottom", 200, 297); HT("right", 397, 150);
    P_NUM("ERASEBKGND null dc", DefWindowProcW(h, WM_NCACTIVATE, TRUE, 0)); P_NUM("GETICON", DefWindowProcW(h, WM_GETICON, ICON_BIG, 0)); P_NUM("QUERYOPEN", DefWindowProcW(h, WM_QUERYOPEN, 0, 0)); P_NUM("QUERYENDSESSION", DefWindowProcW(h, WM_QUERYENDSESSION, 0, 0)); P_NUM("MOUSEACTIVATE", DefWindowProcW(h, WM_MOUSEACTIVATE, (WPARAM)h, MAKELPARAM(HTCLIENT, WM_LBUTTONDOWN))); P_NUM("GETDLGCODE", DefWindowProcW(h, WM_GETDLGCODE, 0, 0)); P_NUM("GETTEXTLENGTH", DefWindowProcW(h, WM_GETTEXTLENGTH, 0, 0)); P_NUM("user msg", DefWindowProcW(h, WM_USER + 5, 1, 2)); P_NUM("INPUTLANG", DefWindowProcW(h, WM_NOTIFYFORMAT, 0, NF_QUERY));
    memset(&mm, 0, sizeof mm); mm.ptMinTrackSize.x = 7; DefWindowProcW(h, WM_GETMINMAXINFO, 0, (LPARAM)&mm); P_NUM("GETMINMAXINFO default keeps", mm.ptMinTrackSize.x);
    P_NUM("SETCURSOR client", DefWindowProcW(h, WM_SETCURSOR, (WPARAM)h, MAKELPARAM(HTCLIENT, WM_MOUSEMOVE))); P_NUM("syskey alt+space char", DefWindowProcW(h, WM_SYSCHAR, 'q', 0)); DestroyWindow(h); seq[0] = 0;
}
PROBE_MAIN({ "create", t_create }, { "child", t_child }, { "pos", t_pos }, { "show", t_show }, { "paint", t_paint }, { "activate", t_activate }, { "defproc", t_defproc })
