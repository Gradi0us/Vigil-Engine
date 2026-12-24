// Tự kiểm tra user32, gdi32, winmm. Mỗi mục in "ok" hoặc "SAI", mã thoát là số mục sai.
//   x86_64-w64-mingw32-gcc -O2 -static -mwindows gui.c -o gui.exe -lgdi32 -luser32 -lwinmm
// Chương trình tự bấm chuột, gõ phím bằng SendInput. Chạy "gui.exe kichban" thì nó chờ thêm thao tác từ tệp VIGIL_INPUT của engine; tệp cần có:
//   60 key 0x51 press                (phím Q)
//   60 mouse 420 340 left press      (nút "Kịch bản", chính giữa ở (420, 340) của màn hình 1280x720 trở lên)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <mmsystem.h>
#include <stdarg.h>

static int fails, checks;
static HANDLE out;
static void say(const char *fmt, ...) {
    char b[1100];
    va_list v;
    va_start(v, fmt);
    int n = wvsprintfA(b, fmt, v);
    va_end(v);
    DWORD w;
    WriteFile(out, b, n, &w, NULL);
}
static void check(BOOL ok, const char *name) { checks++; if (!ok) fails++; say("%s %s\n", ok ? "ok " : "SAI", name); }
static void check_eq(DWORD got, DWORD want, const char *name) { check(got == want, name); if (got != want) say("      được 0x%x, cần 0x%x\n", got, want); }

enum { MAIN = 1, KID, BTN_A = 101, BTN_BOX, BTN_SCRIPT, EDIT_1 };
static UINT seen[256];
static int seen_n;
static LPARAM last_size;
static int clicks[4], paints, timer_ticks, key_q;
static RECT paint_rect;
static LONG raw_x, raw_y;
static DWORD main_tid, answer_tid;
static BOOL script;

static void note(UINT m) { if (seen_n < 256) seen[seen_n++] = m; }
static int first(UINT m) { for (int i = 0; i < seen_n; i++) if (seen[i] == m) return i; return -1; }

static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM wp, LPARAM lp) {
    note(m);
    switch (m) {
    case WM_PAINT: {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(h, &ps);
        paints++; paint_rect = ps.rcPaint;
        HBRUSH b = CreateSolidBrush(RGB(200, 40, 40));
        RECT r = { 10, 10, 60, 60 };
        FillRect(dc, &r, b);
        DeleteObject(b);
        SelectObject(dc, GetStockObject(BLACK_PEN));
        SelectObject(dc, GetStockObject(WHITE_BRUSH));
        Rectangle(dc, 70, 10, 120, 60);
        Ellipse(dc, 130, 10, 180, 60);
        SetBkMode(dc, TRANSPARENT);
        TextOutA(dc, 200, 20, "Vigil Engine 5.0", 16);
        EndPaint(h, &ps);
        return 0; }
    case WM_SIZE: last_size = lp; break;
    case WM_TIMER: timer_ticks++; return 0;
    case WM_COMMAND: if (HIWORD(wp) == BN_CLICKED && LOWORD(wp) >= BTN_A && LOWORD(wp) <= BTN_SCRIPT) clicks[LOWORD(wp) - BTN_A]++; return 0;
    case WM_KEYDOWN: if (wp == 'Q') key_q++; return 0;
    case WM_INPUT: {
        RAWINPUT in; UINT n = sizeof(in);
        if (GetRawInputData((HRAWINPUT)lp, RID_INPUT, &in, &n, sizeof(RAWINPUTHEADER)) != (UINT)-1 && in.header.dwType == RIM_TYPEMOUSE) raw_x += in.data.mouse.lLastX, raw_y += in.data.mouse.lLastY;
        break; }
    case WM_USER + 1: answer_tid = GetCurrentThreadId(); return (LRESULT)(wp * 2 + lp);
    }
    return DefWindowProcA(h, m, wp, lp);
}
static LRESULT CALLBACK top_proc(HWND h, UINT m, WPARAM wp, LPARAM lp) { return DefWindowProcW(h, m, wp, lp); }

static void pump(DWORD ms) { // chạy vòng thông điệp trong chừng này mili giây
    MSG m;
    for (DWORD end = GetTickCount() + ms; (LONG)(end - GetTickCount()) > 0;) {
        while (PeekMessageA(&m, NULL, 0, 0, PM_REMOVE)) { TranslateMessage(&m); DispatchMessageA(&m); }
        MsgWaitForMultipleObjects(0, NULL, FALSE, 5, QS_ALLINPUT);
    }
}
static void mouse(HWND h, int x, int y, BOOL click) {
    POINT p = { x, y };
    ClientToScreen(h, &p);
    SetCursorPos(p.x, p.y);
    if (!click) return;
    INPUT in[2] = { { .type = INPUT_MOUSE, .mi.dwFlags = MOUSEEVENTF_LEFTDOWN }, { .type = INPUT_MOUSE, .mi.dwFlags = MOUSEEVENTF_LEFTUP } };
    SendInput(2, in, sizeof(INPUT));
}
static void key(WORD vk, BOOL shift) {
    INPUT in[4] = { 0 };
    int n = 0;
    if (shift) in[n].type = INPUT_KEYBOARD, in[n++].ki.wVk = VK_SHIFT;
    in[n].type = INPUT_KEYBOARD; in[n++].ki.wVk = vk;
    in[n].type = INPUT_KEYBOARD; in[n].ki.wVk = vk; in[n++].ki.dwFlags = KEYEVENTF_KEYUP;
    if (shift) in[n].type = INPUT_KEYBOARD, in[n].ki.wVk = VK_SHIFT, in[n++].ki.dwFlags = KEYEVENTF_KEYUP;
    SendInput(n, in, sizeof(INPUT));
}

static void test_create(HWND h) {
    static const struct { UINT m; const char *name; } want[] = { { WM_GETMINMAXINFO, "WM_GETMINMAXINFO" }, { WM_NCCREATE, "WM_NCCREATE" }, { WM_NCCALCSIZE, "WM_NCCALCSIZE" }, { WM_CREATE, "WM_CREATE" }, { WM_SIZE, "WM_SIZE" },
        { WM_MOVE, "WM_MOVE" }, { WM_SHOWWINDOW, "WM_SHOWWINDOW" }, { WM_ACTIVATE, "WM_ACTIVATE" }, { WM_SETFOCUS, "WM_SETFOCUS" } };
    int at = -1; BOOL ok = TRUE;
    for (int i = 0; i < 9; i++) { int k = first(want[i].m); if (k <= at) { ok = FALSE; say("      %s ở vị trí %d, sau %d\n", want[i].name, k, at); } at = k; }
    check(ok, "thứ tự thông điệp khi tạo cửa sổ");
    RECT r;
    GetClientRect(h, &r);
    check(r.left == 0 && r.top == 0 && r.right == 480 && r.bottom == 320, "vùng client đúng bằng cỡ xin qua AdjustWindowRect");
    check_eq((DWORD)last_size, MAKELONG(480, 320), "WM_SIZE mang cỡ client");
    check(GetForegroundWindow() == h && GetFocus() == h, "cửa sổ mới được kích hoạt và có tiêu điểm");
    char t[64];
    GetWindowTextA(h, t, sizeof(t));
    check(!lstrcmpA(t, "Vigil GUI") && GetWindowTextLengthA(h) == 9, "GetWindowText");
    SetWindowTextA(h, "Vigil GUI - tu kiem tra");
    WCHAR w[64];
    GetWindowTextW(h, w, 64);
    check(!lstrcmpW(w, L"Vigil GUI - tu kiem tra"), "SetWindowTextA đọc lại bằng GetWindowTextW");
    check(FindWindowA("VigilMain", NULL) == h, "FindWindow theo tên lớp");
    SetWindowLongPtrA(h, GWLP_USERDATA, 0x1122334455667788);
    check(GetWindowLongPtrA(h, GWLP_USERDATA) == 0x1122334455667788, "GWLP_USERDATA giữ đủ 64 bit");
}

static void test_paint(HWND h) {
    UpdateWindow(h);
    check(paints > 0 && paint_rect.right == 480 && paint_rect.bottom == 320, "WM_PAINT đầu tiên phủ cả vùng client");
    HDC dc = GetDC(h);
    check_eq(GetPixel(dc, 30, 30), RGB(200, 40, 40), "FillRect rồi GetPixel");
    check_eq(GetPixel(dc, 5, 5), GetSysColor(COLOR_WINDOW), "nền lớp cửa sổ");
    check_eq(GetPixel(dc, 70, 30), RGB(0, 0, 0), "viền Rectangle");
    check_eq(GetPixel(dc, 119, 59), RGB(0, 0, 0), "góc dưới phải của Rectangle không tính mép");
    check_eq(GetPixel(dc, 131, 11), GetSysColor(COLOR_WINDOW), "góc ngoài hình tròn không bị tô");
    int ink = 0;
    for (int y = 20; y < 36; y++) for (int x = 200; x < 328; x++) ink += GetPixel(dc, x, y) == 0;
    check(ink > 100 && ink < 1000, "TextOut để lại nét chữ");
    ReleaseDC(h, dc);
    int before = paints;
    RECT part = { 20, 20, 40, 40 };
    InvalidateRect(h, &part, FALSE);
    pump(20);
    check(paints == before + 1 && EqualRect(&paint_rect, &part), "InvalidateRect chỉ vẽ lại phần bị vô hiệu");
    InvalidateRect(h, &part, FALSE);
    ValidateRect(h, NULL);
    pump(20);
    check(paints == before + 1, "ValidateRect xoá vùng chờ vẽ");
}

static void test_queue(HWND h) {
    MSG m;
    timer_ticks = 0;
    DWORD t0 = GetTickCount();
    SetTimer(h, 7, 20, NULL);
    while (timer_ticks < 5 && GetTickCount() - t0 < 3000 && GetMessageA(&m, NULL, 0, 0) > 0) DispatchMessageA(&m);
    DWORD t = GetTickCount() - t0;
    KillTimer(h, 7);
    check(timer_ticks == 5 && t >= 90 && t < 1000, "SetTimer 20 ms, 5 nhịp");
    PostQuitMessage(42);
    PostMessageA(h, WM_USER + 5, 1, 2);
    PostThreadMessageA(GetCurrentThreadId(), WM_USER + 6, 3, 4);
    BOOL a = PeekMessageA(&m, NULL, WM_USER, WM_USER + 10, PM_REMOVE) && m.message == WM_USER + 5 && m.wParam == 1 && m.lParam == 2 && m.hwnd == h;
    BOOL b = PeekMessageA(&m, (HWND)-1, 0, 0, PM_REMOVE) && m.message == WM_USER + 6 && !m.hwnd;
    check(a && b, "PostMessage, PostThreadMessage, lọc theo cửa sổ và khoảng");
    int r = GetMessageA(&m, NULL, 0, 0);
    check(r == 0 && m.message == WM_QUIT && m.wParam == 42, "WM_QUIT tới sau thông điệp đã đặt");
    check(!PeekMessageA(&m, NULL, WM_QUIT, WM_QUIT, PM_REMOVE), "WM_QUIT chỉ tới một lần");
}

static DWORD WINAPI sender(void *p) { return (DWORD)SendMessageA((HWND)p, WM_USER + 1, 20, 2); }
static DWORD WINAPI setter(void *p) { Sleep(30); SetEvent((HANDLE)p); return 0; }
static void test_threads(HWND h) {
    HANDLE t = CreateThread(NULL, 0, sender, h, 0, NULL);
    DWORD code = 0;
    while (MsgWaitForMultipleObjects(1, &t, FALSE, 3000, QS_ALLINPUT) == WAIT_OBJECT_0 + 1) pump(1);
    GetExitCodeThread(t, &code);
    CloseHandle(t);
    check(code == 42 && answer_tid == main_tid, "SendMessage từ luồng khác chạy trên luồng của cửa sổ");
    HANDLE e = CreateEventA(NULL, FALSE, FALSE, NULL);
    t = CreateThread(NULL, 0, setter, e, 0, NULL);
    DWORD r = WAIT_OBJECT_0 + 1, t0 = GetTickCount();
    while (r == WAIT_OBJECT_0 + 1 && GetTickCount() - t0 < 3000) { r = MsgWaitForMultipleObjects(1, &e, FALSE, 3000, QS_ALLINPUT); if (r != WAIT_OBJECT_0) pump(1); }
    check(r == WAIT_OBJECT_0, "MsgWaitForMultipleObjects thấy event");
    WaitForSingleObject(t, 3000);
    CloseHandle(t); CloseHandle(e);
}

static HBITMAP dib(HDC dc, int w, int h, int bpp, void **bits, const RGBQUAD *pal, int n) {
    struct { BITMAPINFOHEADER h; RGBQUAD c[256]; } bi = { { sizeof(BITMAPINFOHEADER), w, h, 1, bpp, BI_RGB, 0, 0, 0, n, 0 }, { { 0 } } };
    for (int i = 0; i < n; i++) bi.c[i] = pal[i];
    return CreateDIBSection(dc, (BITMAPINFO *)&bi, DIB_RGB_COLORS, bits, NULL, 0);
}
static void test_gdi(void) {
    HDC a = CreateCompatibleDC(NULL), b = CreateCompatibleDC(NULL);
    DWORD *pa, *pb; BYTE *p8, *p24;
    HBITMAP ba = dib(a, 16, -16, 32, (void **)&pa, NULL, 0), bb = dib(b, 32, -32, 32, (void **)&pb, NULL, 0);
    HGDIOBJ oa = SelectObject(a, ba), ob = SelectObject(b, bb);
    check(ba && bb && pa && pb, "CreateDIBSection trả về vùng điểm ảnh");
    for (int i = 0; i < 256; i++) pa[i] = i * 0x010203;
    BitBlt(b, 4, 4, 16, 16, a, 0, 0, SRCCOPY);
    BOOL same = TRUE;
    for (int y = 0; y < 16; y++) for (int x = 0; x < 16; x++) same &= pb[(y + 4) * 32 + x + 4] == pa[y * 16 + x];
    check(same && pb[0] == 0 && pb[4 * 32 + 20] == 0, "BitBlt SRCCOPY đúng chỗ, không tràn");
    StretchBlt(b, 0, 0, 32, 32, a, 0, 0, 16, 16, SRCCOPY);
    same = TRUE;
    for (int y = 0; y < 32; y++) for (int x = 0; x < 32; x++) same &= pb[y * 32 + x] == pa[(y / 2) * 16 + x / 2];
    check(same, "StretchBlt gấp đôi");
    StretchBlt(b, 15, 0, -16, 16, a, 0, 0, 16, 16, SRCCOPY);
    check(pb[0] == pa[15] && pb[15] == pa[0], "StretchBlt lật ngang");
    PatBlt(b, 0, 0, 32, 32, WHITENESS);
    SetPixel(a, 3, 3, RGB(1, 2, 3));
    check_eq(pa[3 * 16 + 3] & 0xffffff, 0x010203, "SetPixel ghi đúng thứ tự BGR");
    PatBlt(b, 0, 0, 32, 32, BLACKNESS);
    HBRUSH red = CreateSolidBrush(RGB(255, 0, 0)), old = SelectObject(b, red);
    PatBlt(b, 0, 0, 8, 8, PATCOPY); PatBlt(b, 4, 0, 8, 8, DSTINVERT);
    check((pb[0] & 0xffffff) == 0xff0000 && (pb[4] & 0xffffff) == 0x00ffff && (pb[8] & 0xffffff) == 0xffffff, "PATCOPY, DSTINVERT");
    SelectObject(b, old);
    check(DeleteObject(red), "DeleteObject");
    // Mặt nạ 1 bit: cách vẽ hình trong suốt kinh điển
    HDC m = CreateCompatibleDC(NULL);
    HBITMAP mask = CreateBitmap(16, 16, 1, 1, NULL); HGDIOBJ om = SelectObject(m, mask);
    for (int i = 0; i < 256; i++) pa[i] = i % 16 < 8 ? 0xff00ff : 0x204060;
    SetBkColor(a, RGB(255, 0, 255));
    BitBlt(m, 0, 0, 16, 16, a, 0, 0, SRCCOPY);
    check(GetPixel(m, 0, 0) == RGB(255, 255, 255) && GetPixel(m, 8, 0) == 0, "màu nền thành bit 1 trong mặt nạ");
    PatBlt(b, 0, 0, 32, 32, BLACKNESS); PatBlt(b, 0, 0, 32, 32, DSTINVERT);
    BitBlt(b, 0, 0, 16, 16, a, 0, 0, SRCINVERT); BitBlt(b, 0, 0, 16, 16, m, 0, 0, SRCAND); BitBlt(b, 0, 0, 16, 16, a, 0, 0, SRCINVERT);
    check((pb[0] & 0xffffff) == 0xffffff && (pb[8] & 0xffffff) == 0x204060, "vẽ trong suốt bằng SRCINVERT, SRCAND");
    SelectObject(m, om); DeleteObject(mask); DeleteDC(m);
    // 8 bit có bảng màu, 24 bit từ dưới lên
    RGBQUAD pal[4] = { { 0, 0, 0, 0 }, { 0x10, 0x20, 0x30, 0 }, { 0xff, 0, 0, 0 }, { 0, 0xff, 0, 0 } };
    HDC d = CreateCompatibleDC(NULL);
    HBITMAP b8 = dib(d, 10, 10, 8, (void **)&p8, pal, 4); HGDIOBJ od = SelectObject(d, b8);
    p8[9 * 12 + 2] = 1; // hàng trên cùng nằm cuối vùng nhớ, mỗi hàng 12 byte
    check_eq(GetPixel(d, 2, 0), RGB(0x30, 0x20, 0x10), "DIB 8 bit từ dưới lên tra bảng màu");
    RGBQUAD alt = { 1, 2, 3, 0 };
    SetDIBColorTable(d, 1, 1, &alt);
    BitBlt(b, 0, 0, 10, 10, d, 0, 0, SRCCOPY);
    check_eq(pb[2] & 0xffffff, 0x030201, "SetDIBColorTable rồi BitBlt 8 -> 32 bit");
    SetPixel(d, 5, 5, RGB(0, 0, 255));
    check_eq(p8[4 * 12 + 5], 2, "SetPixel chọn màu gần nhất trong bảng");
    HBITMAP b24 = dib(d, 5, 5, 24, (void **)&p24, NULL, 0);
    SelectObject(d, b24);
    SetPixel(d, 1, 4, RGB(10, 20, 30));
    check(p24[3] == 30 && p24[4] == 20 && p24[5] == 10, "DIB 24 bit");
    SelectObject(d, od); DeleteObject(b8); DeleteObject(b24); DeleteDC(d);
    // GetDIBits, StretchDIBits
    BITMAPINFO bi = { { sizeof(BITMAPINFOHEADER), 32, 32, 1, 32, BI_RGB, 0, 0, 0, 0, 0 }, { { 0 } } };
    static DWORD tmp[32 * 32];
    for (int i = 0; i < 1024; i++) pb[i] = i;
    check(GetDIBits(b, bb, 0, 32, tmp, &bi, DIB_RGB_COLORS) == 32 && tmp[0] == 31 * 32 && tmp[31 * 32 + 5] == 5, "GetDIBits từ dưới lên");
    PatBlt(b, 0, 0, 32, 32, BLACKNESS);
    StretchDIBits(b, 0, 0, 32, 32, 0, 0, 32, 32, tmp, &bi, DIB_RGB_COLORS, SRCCOPY);
    check(pb[5] == 5 && pb[1023] == 1023, "StretchDIBits đi ngược lại đúng ảnh cũ");
    PatBlt(b, 0, 0, 32, 32, BLACKNESS);
    SetDIBitsToDevice(b, 0, 0, 8, 8, 0, 0, 0, 32, tmp, &bi, DIB_RGB_COLORS);
    check_eq(pb[0], 24 * 32, "SetDIBitsToDevice tính gốc từ góc dưới");
    WORD px565[4] = { 0xf800, 0x07e0, 0x001f, 0xffff };
    struct { BITMAPINFOHEADER h; DWORD mask[3]; } b16 = { { sizeof(BITMAPINFOHEADER), 4, -1, 1, 16, BI_BITFIELDS, 0, 0, 0, 0, 0 }, { 0xf800, 0x07e0, 0x001f } };
    StretchDIBits(b, 0, 0, 4, 1, 0, 0, 4, 1, px565, (BITMAPINFO *)&b16, DIB_RGB_COLORS, SRCCOPY);
    check((pb[0] & 0xffffff) == 0xff0000 && (pb[1] & 0xffffff) == 0x00ff00 && (pb[2] & 0xffffff) == 0x0000ff && (pb[3] & 0xffffff) == 0xffffff, "DIB 16 bit 565");
    // Alpha
    PatBlt(b, 0, 0, 32, 32, BLACKNESS);
    for (int i = 0; i < 256; i++) pa[i] = 0x80808080; // trắng, alpha nửa, đã nhân sẵn
    BLENDFUNCTION bf = { AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
    GdiAlphaBlend(b, 0, 0, 16, 16, a, 0, 0, 16, 16, bf);
    check((pb[0] & 0xff) == 0x80, "AlphaBlend trên nền đen");
    PatBlt(b, 0, 0, 32, 32, WHITENESS);
    GdiAlphaBlend(b, 0, 0, 16, 16, a, 0, 0, 16, 16, bf);
    check((pb[0] & 0xff) >= 0xfe, "AlphaBlend trên nền trắng");
    // Vùng cắt, SaveDC
    PatBlt(b, 0, 0, 32, 32, BLACKNESS);
    int s = SaveDC(b);
    IntersectClipRect(b, 8, 8, 16, 16);
    PatBlt(b, 0, 0, 32, 32, WHITENESS);
    check((pb[8 * 32 + 8] & 0xffffff) == 0xffffff && !(pb[7 * 32 + 8] & 0xffffff) && !(pb[16 * 32 + 16] & 0xffffff), "IntersectClipRect");
    RestoreDC(b, s);
    PatBlt(b, 0, 0, 1, 1, WHITENESS);
    check((pb[0] & 0xffffff) == 0xffffff, "RestoreDC trả lại vùng cắt");
    HRGN r1 = CreateRectRgn(0, 0, 10, 10), r2 = CreateRectRgn(5, 5, 15, 15);
    check(CombineRgn(r1, r1, r2, RGN_XOR) == COMPLEXREGION && !PtInRegion(r1, 7, 7) && PtInRegion(r1, 2, 2) && PtInRegion(r1, 12, 12), "CombineRgn XOR");
    DeleteObject(r1); DeleteObject(r2);
    // Đường và đa giác
    PatBlt(b, 0, 0, 32, 32, BLACKNESS);
    HPEN pen = CreatePen(PS_SOLID, 1, RGB(0, 255, 0)); HGDIOBJ op = SelectObject(b, pen);
    MoveToEx(b, 0, 0, NULL); LineTo(b, 10, 10);
    check((pb[5 * 33] & 0xffffff) == 0x00ff00 && !(pb[10 * 33] & 0xffffff), "LineTo không vẽ điểm cuối");
    POINT tri[3] = { { 2, 28 }, { 28, 28 }, { 15, 14 } };
    SelectObject(b, GetStockObject(WHITE_BRUSH));
    Polygon(b, tri, 3);
    check((pb[24 * 32 + 15] & 0xffffff) == 0xffffff && !(pb[15 * 32 + 3] & 0xffffff), "Polygon tô bên trong");
    SelectObject(b, op); DeleteObject(pen);
    // Chữ
    TEXTMETRICA tm;
    SIZE z;
    GetTextMetricsA(b, &tm);
    GetTextExtentPoint32A(b, "Vigil", 5, &z);
    check(tm.tmHeight >= 8 && tm.tmAscent + tm.tmDescent == tm.tmHeight && z.cx == 5 * tm.tmAveCharWidth && z.cy == tm.tmHeight, "GetTextMetrics và GetTextExtentPoint32 khớp nhau");
    HFONT big = CreateFontA(48, 0, 0, 0, FW_BOLD, 0, 0, 0, DEFAULT_CHARSET, 0, 0, 0, FIXED_PITCH, "Arial"); HGDIOBJ of = SelectObject(b, big);
    GetTextMetricsA(b, &tm);
    check(tm.tmHeight >= 32 && tm.tmWeight >= 600, "phông to gấp nhiều lần");
    RECT box = { 0, 0, 100, 0 };
    SelectObject(b, of);
    DeleteObject(big);
    int hh = DrawTextA(b, "mot hai\nba", -1, &box, DT_CALCRECT);
    check(hh == box.bottom && box.bottom == 2 * z.cy && box.right == 7 * z.cx / 5, "DrawText DT_CALCRECT hai dòng");
    PatBlt(b, 0, 0, 32, 32, WHITENESS);
    SetBkMode(b, TRANSPARENT); SetTextColor(b, RGB(255, 0, 0));
    TextOutA(b, 0, 0, "H", 1);
    int red_px = 0;
    for (int i = 0; i < 1024; i++) red_px += (pb[i] & 0xffffff) == 0xff0000;
    check(red_px > 15 && red_px < 80, "TextOut dùng đúng màu chữ");
    SelectObject(a, oa); SelectObject(b, ob);
    DeleteObject(ba); DeleteObject(bb); DeleteDC(a); DeleteDC(b);
}

static void test_children(HWND h) {
    HWND b1 = CreateWindowExA(0, "BUTTON", "Bấm", WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 10, 80, 100, 30, h, (HMENU)BTN_A, NULL, NULL);
    HWND b2 = CreateWindowExA(0, "button", "Chọn", WS_CHILD | WS_VISIBLE | BS_AUTOCHECKBOX, 120, 80, 100, 30, h, (HMENU)BTN_BOX, NULL, NULL);
    HWND ed = CreateWindowExA(WS_EX_CLIENTEDGE, "EDIT", "", WS_CHILD | WS_VISIBLE, 10, 120, 200, 24, h, (HMENU)EDIT_1, NULL, NULL);
    CreateWindowExA(0, "STATIC", "Nhãn tĩnh", WS_CHILD | WS_VISIBLE, 230, 80, 120, 20, h, NULL, NULL, NULL);
    check(b1 && b2 && ed && GetParent(b1) == h && GetDlgItem(h, BTN_BOX) == b2, "tạo BUTTON, EDIT, STATIC");
    pump(30);
    HDC dc = GetDC(h);
    check(GetPixel(dc, 10, 130) != GetSysColor(COLOR_WINDOW) && GetPixel(dc, 15, 125) == GetSysColor(COLOR_WINDOW), "EDIT có viền WS_EX_CLIENTEDGE");
    check(GetPixel(dc, 14, 84) != GetSysColor(COLOR_WINDOW), "nút con vẽ vào mặt của cha");
    ReleaseDC(h, dc);
    POINT p = { 20, 90 };
    check(ChildWindowFromPoint(h, p) == b1, "ChildWindowFromPoint");
    mouse(b1, 50, 15, TRUE);
    pump(30);
    check(clicks[0] == 1, "bấm chuột vào nút sinh WM_COMMAND");
    mouse(b2, 5, 15, TRUE);
    pump(30);
    check(clicks[1] == 1 && SendMessageA(b2, BM_GETCHECK, 0, 0) == BST_CHECKED, "ô chọn đổi trạng thái");
    mouse(ed, 5, 5, TRUE);
    pump(30);
    check(GetFocus() == ed, "bấm vào EDIT thì nó nhận tiêu điểm");
    key('V', TRUE); key('I', FALSE); key('X', FALSE); key(VK_BACK, FALSE); key('G', FALSE); key('5', FALSE);
    pump(30);
    char t[32];
    GetWindowTextA(ed, t, sizeof(t));
    check(!lstrcmpA(t, "Vig5"), "gõ phím vào EDIT, có Shift và Backspace");
    SetFocus(h);
    key_q = 0;
    key('Q', FALSE);
    pump(30);
    check(key_q == 1 && !(GetAsyncKeyState('Q') & 0x8000), "WM_KEYDOWN tới cửa sổ có tiêu điểm");
    DestroyWindow(b1); DestroyWindow(b2); DestroyWindow(ed);
    check(!IsWindow(b1) && IsWindow(h), "DestroyWindow cửa sổ con");
}

static void test_script(HWND h) { // chuột và phím do engine đưa vào, không phải do chương trình tự gửi
    HWND b = CreateWindowExA(0, "BUTTON", "Kịch bản", WS_CHILD | WS_VISIBLE, 0, 0, 120, 40, h, (HMENU)BTN_SCRIPT, NULL, NULL);
    POINT at = { 420, 340 };
    ScreenToClient(h, &at);
    MoveWindow(b, at.x - 60, at.y - 20, 120, 40, TRUE);
    key_q = 0;
    for (DWORD t0 = GetTickCount(); GetTickCount() - t0 < 5000 && !(clicks[2] && key_q);) pump(10);
    check(clicks[2] == 1, "kịch bản của engine bấm nút");
    check(key_q == 1, "kịch bản của engine gõ phím");
    DestroyWindow(b);
}

static void test_windows(HWND h) {
    WNDCLASSW wc = { .lpfnWndProc = top_proc, .hInstance = GetModuleHandleA(NULL), .lpszClassName = L"VigilTop", .hbrBackground = CreateSolidBrush(RGB(0, 160, 80)) };
    check(RegisterClassW(&wc) != 0 && !RegisterClassW(&wc), "RegisterClassW, đăng ký hai lần thì hỏng");
    POINT o = { 20, 20 };
    ClientToScreen(h, &o);
    HWND t = CreateWindowExW(WS_EX_TOPMOST, L"VigilTop", L"trên", WS_POPUP | WS_VISIBLE, o.x, o.y, 60, 60, NULL, NULL, wc.hInstance, NULL);
    pump(30);
    HDC s = GetDC(NULL);
    check_eq(GetPixel(s, o.x + 5, o.y + 5), RGB(0, 160, 80), "cửa sổ trên cùng che cửa sổ dưới");
    ReleaseDC(NULL, s);
    check(GetTopWindow(t) == NULL && WindowFromPoint(o) == t, "WindowFromPoint");
    SetLayeredWindowAttributes(t, 0, 0, LWA_ALPHA);
    DestroyWindow(t);
    pump(30);
    s = GetDC(NULL);
    check_eq(GetPixel(s, o.x + 5, o.y + 5), RGB(200, 40, 40), "cửa sổ dưới còn nguyên hình khi cửa sổ trên biến mất");
    ReleaseDC(NULL, s);
    UnregisterClassW(L"VigilTop", wc.hInstance);
    DeleteObject(wc.hbrBackground);
    RECT r = { 0, 0, 500, 330 };
    AdjustWindowRect(&r, GetWindowLongA(h, GWL_STYLE), FALSE);
    SetWindowPos(h, NULL, 0, 0, r.right - r.left, r.bottom - r.top, SWP_NOMOVE | SWP_NOZORDER);
    check_eq((DWORD)last_size, MAKELONG(500, 330), "SetWindowPos gửi WM_SIZE");
    WINDOWPLACEMENT wp = { .length = sizeof(wp) };
    ShowWindow(h, SW_MAXIMIZE);
    BOOL big = IsZoomed(h);
    GetWindowPlacement(h, &wp);
    ShowWindow(h, SW_RESTORE);
    GetClientRect(h, &r);
    check(big && wp.showCmd == SW_SHOWMAXIMIZED && r.right == 500 && r.bottom == 330, "phóng to rồi khôi phục đúng cỡ cũ");
    RECT mon; MONITORINFO mi = { .cbSize = sizeof(mi) };
    GetMonitorInfoA(MonitorFromWindow(h, MONITOR_DEFAULTTOPRIMARY), &mi);
    DEVMODEA dm = { .dmSize = sizeof(dm) };
    EnumDisplaySettingsA(NULL, ENUM_CURRENT_SETTINGS, &dm);
    SystemParametersInfoA(SPI_GETWORKAREA, 0, &mon, 0);
    check(mi.rcMonitor.right == GetSystemMetrics(SM_CXSCREEN) && dm.dmPelsHeight == (DWORD)GetSystemMetrics(SM_CYSCREEN) && dm.dmBitsPerPel == 32 && mon.right == mi.rcWork.right, "các hàm hỏi màn hình khớp nhau");
}

static void test_misc(HWND h) {
    char a[128]; WCHAR w[64];
    wsprintfA(a, "%d|%5u|%-4d|%04x|%X|%s|%c|%I64d|%%|%.2s", -7, 42, 3, 0xbe, 0xAB, "abc", 'z', (LONGLONG)-5000000000, "xyz");
    check(!lstrcmpA(a, "-7|   42|3   |00be|AB|abc|z|-5000000000|%|xy"), "wsprintfA");
    if (lstrcmpA(a, "-7|   42|3   |00be|AB|abc|z|-5000000000|%|xy")) say("      %s\n", a);
    wsprintfW(w, L"%s-%S", L"rộng", "hep");
    check(!lstrcmpW(w, L"rộng-hep"), "wsprintfW");
    lstrcpyA(a, "abcXYZ1");
    CharUpperA(a);
    check(!lstrcmpA(a, "ABCXYZ1") && (DWORD_PTR)CharLowerA((LPSTR)'Q') == 'q', "CharUpper, CharLower");
    check(MapVirtualKeyA('A', MAPVK_VK_TO_VSC) == 0x1e && MapVirtualKeyA(0x1e, MAPVK_VSC_TO_VK) == 'A' && (VkKeyScanA('!') == 0x131), "MapVirtualKey, VkKeyScan");
    // Bộ nhớ tạm
    HGLOBAL g = GlobalAlloc(GMEM_MOVEABLE, 8);
    lstrcpyA(GlobalLock(g), "chep");
    GlobalUnlock(g);
    OpenClipboard(h); EmptyClipboard(); SetClipboardData(CF_TEXT, g);
    HANDLE u = GetClipboardData(CF_UNICODETEXT);
    check(u && !lstrcmpW(GlobalLock(u), L"chep"), "bộ nhớ tạm tự đổi CF_TEXT sang CF_UNICODETEXT");
    if (u) GlobalUnlock(u);
    CloseClipboard();
    // Nhập thô
    RAWINPUTDEVICE rd = { 1, 2, 0, h };
    RegisterRawInputDevices(&rd, 1, sizeof(rd));
    raw_x = raw_y = 0;
    INPUT in = { .type = INPUT_MOUSE, .mi = { .dx = 7, .dy = -3, .dwFlags = MOUSEEVENTF_MOVE } };
    SendInput(1, &in, sizeof(in));
    pump(20);
    check(raw_x == 7 && raw_y == -3, "WM_INPUT mang độ dời của chuột");
    rd.dwFlags = RIDEV_REMOVE; rd.hwndTarget = NULL;
    RegisterRawInputDevices(&rd, 1, sizeof(rd));
}

static volatile LONG mm_ticks;
static void CALLBACK mm_tick(UINT id, UINT m, DWORD_PTR user, DWORD_PTR a, DWORD_PTR b) { (void)id; (void)m; (void)a; (void)b; if (user == 0x55) InterlockedIncrement(&mm_ticks); }
static void test_mm(void) {
    MMRESULT id = timeSetEvent(10, 0, mm_tick, 0x55, TIME_PERIODIC | TIME_CALLBACK_FUNCTION);
    DWORD t0 = timeGetTime();
    while (mm_ticks < 5 && timeGetTime() - t0 < 2000) Sleep(5);
    DWORD t = timeGetTime() - t0;
    timeKillEvent(id);
    check(id && mm_ticks >= 5 && t >= 40 && t < 1000, "timeSetEvent gọi về mỗi 10 ms");
    static short pcm[2][2205 * 2]; // 50 ms mỗi khối
    WAVEFORMATEX f = { WAVE_FORMAT_PCM, 2, 44100, 44100 * 4, 4, 16, 0 };
    HANDLE e = CreateEventA(NULL, FALSE, FALSE, NULL);
    HWAVEOUT wo = NULL;
    WAVEHDR hd[2] = { { 0 } };
    BOOL ok = waveOutOpen(&wo, WAVE_MAPPER, &f, (DWORD_PTR)e, 0, CALLBACK_EVENT) == MMSYSERR_NOERROR;
    t0 = timeGetTime();
    for (int i = 0; i < 2 && ok; i++) { hd[i].lpData = (char *)pcm[i]; hd[i].dwBufferLength = sizeof(pcm[i]); ok = !waveOutPrepareHeader(wo, &hd[i], sizeof(WAVEHDR)) && !waveOutWrite(wo, &hd[i], sizeof(WAVEHDR)); }
    while (ok && !(hd[1].dwFlags & WHDR_DONE) && timeGetTime() - t0 < 2000) WaitForSingleObject(e, 100);
    t = timeGetTime() - t0;
    check(ok && hd[0].dwFlags & WHDR_DONE && hd[1].dwFlags & WHDR_DONE && t >= 90 && t < 600, "waveOut trả hai khối 50 ms đúng nhịp thật");
    for (int i = 0; i < 2 && wo; i++) waveOutUnprepareHeader(wo, &hd[i], sizeof(WAVEHDR));
    check(wo && waveOutClose(wo) == MMSYSERR_NOERROR, "waveOutClose");
    CloseHandle(e);
    JOYINFOEX j = { .dwSize = sizeof(j), .dwFlags = JOY_RETURNALL };
    check(joyGetPosEx(0, &j) != JOYERR_NOERROR, "không có tay cầm");
}

int WINAPI WinMain(HINSTANCE inst, HINSTANCE prev, LPSTR cmd, int show) {
    (void)prev; (void)show;
    script = !lstrcmpiA(cmd, "kichban");
    out = GetStdHandle(STD_OUTPUT_HANDLE);
    main_tid = GetCurrentThreadId();
    WNDCLASSA wc = { .lpfnWndProc = proc, .hInstance = inst, .hCursor = LoadCursorA(NULL, IDC_ARROW), .hbrBackground = (HBRUSH)(COLOR_WINDOW + 1), .lpszClassName = "VigilMain" };
    check(RegisterClassA(&wc) != 0, "RegisterClassA");
    const DWORD style = WS_OVERLAPPEDWINDOW;
    RECT r = { 0, 0, 480, 320 };
    AdjustWindowRect(&r, style, FALSE);
    HWND h = CreateWindowExA(0, "VigilMain", "Vigil GUI", style | WS_VISIBLE, 200, 100, r.right - r.left, r.bottom - r.top, NULL, NULL, inst, NULL);
    check(h != NULL, "CreateWindowExA");
    if (!h) return fails;
    test_create(h);
    test_paint(h);
    if (script) test_script(h);
    test_queue(h);
    test_threads(h);
    test_gdi();
    test_children(h);
    test_windows(h);
    test_misc(h);
    test_mm();
    seen_n = 0;
    DestroyWindow(h);
    check(first(WM_DESTROY) >= 0 && first(WM_NCDESTROY) > first(WM_DESTROY) && !IsWindow(h), "WM_DESTROY rồi WM_NCDESTROY");
    say("%d mục, %d sai\n", checks, fails);
    return fails;
}
