// Cửa sổ 32 bit nhỏ: lớp cửa sổ, WM_CREATE với tham số, vẽ GDI, nút bấm, hộp danh sách, hẹn giờ, SetWindowLong, SendMessage qua lại. Tự đóng sau vài nhịp.
#include <windows.h>
#include <stdio.h>
static int bad, ticks, painted, created, clicked, subclassed; static WNDPROC old_btn;
#define CK(x) do { if (!(x)) { printf("SAI dong %d: %s\n", __LINE__, #x); bad++; } } while (0)
static LRESULT CALLBACK btn(HWND h, UINT m, WPARAM w, LPARAM l) { if (m == WM_APP + 1) { subclassed++; return (LRESULT)(w + l); } return CallWindowProcA(old_btn, h, m, w, l); }
static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_CREATE: { CREATESTRUCTA *c = (CREATESTRUCTA *)l; CK(c->lpCreateParams == (void *)0x5678 && c->cx == 420 && !strcmp(c->lpszName, "Cua so 32 bit")); created++; return 0; }
    case WM_PAINT: {
        PAINTSTRUCT ps; HDC d = BeginPaint(h, &ps); RECT r; GetClientRect(h, &r);
        HBRUSH b = CreateSolidBrush(RGB(30, 90, 160)); FillRect(d, &r, b); DeleteObject(b);
        LOGFONTA lf = { 0 }; lf.lfHeight = -28; lstrcpyA(lf.lfFaceName, "Arial"); HFONT f = CreateFontIndirectA(&lf); HGDIOBJ of = SelectObject(d, f);
        SetTextColor(d, RGB(255, 255, 255)); SetBkMode(d, TRANSPARENT); TextOutA(d, 20, 20, "Vigil 32 bit", 12); SIZE z; CK(GetTextExtentPoint32A(d, "abc", 3, &z) && z.cx > 10);
        SelectObject(d, of); DeleteObject(f);
        BITMAPINFO bi = { { sizeof(BITMAPINFOHEADER), 64, -64, 1, 32, BI_RGB } }; void *bits = NULL; HBITMAP bm = CreateDIBSection(d, &bi, DIB_RGB_COLORS, &bits, NULL, 0); CK(bm && bits);
        if (bits) { for (int i = 0; i < 64 * 64; i++) ((DWORD *)bits)[i] = (DWORD)(i % 64 * 4) << 16 | (DWORD)(i / 64 * 4) << 8; HDC md = CreateCompatibleDC(d); HGDIOBJ o = SelectObject(md, bm); BitBlt(d, 300, 20, 64, 64, md, 0, 0, SRCCOPY); SelectObject(md, o); DeleteDC(md); }
        DeleteObject(bm); EndPaint(h, &ps); painted++; return 0;
    }
    case WM_COMMAND: if (LOWORD(w) == 7) clicked++; return 0;
    case WM_TIMER: if (++ticks == 6) DestroyWindow(h); return 0;
    case WM_GETMINMAXINFO: ((MINMAXINFO *)l)->ptMinTrackSize.x = 200; break;
    case WM_DESTROY: PostQuitMessage(3); return 0;
    }
    return DefWindowProcA(h, m, w, l);
}
int WINAPI WinMain(HINSTANCE hi, HINSTANCE p, LPSTR cmd, int show) {
    (void)p; (void)cmd; (void)show;
    WNDCLASSEXA c = { sizeof c }; c.lpfnWndProc = proc; c.hInstance = hi; c.lpszClassName = "w32"; c.hCursor = LoadCursorA(NULL, IDC_ARROW); c.cbWndExtra = 8; CK(RegisterClassExA(&c));
    WNDCLASSEXA got = { sizeof got }; CK(GetClassInfoExA(hi, "w32", &got) && got.lpfnWndProc == proc && got.cbWndExtra == 8);
    HWND h = CreateWindowExA(0, "w32", "Cua so 32 bit", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 40, 40, 420, 300, NULL, NULL, hi, (void *)0x5678); CK(h && created == 1);
    CK((WNDPROC)GetWindowLongA(h, GWL_WNDPROC) == proc); SetWindowLongA(h, GWL_USERDATA, 0x1234567); CK(GetWindowLongA(h, GWL_USERDATA) == 0x1234567);
    HWND b = CreateWindowExA(0, "BUTTON", "Bam", WS_CHILD | WS_VISIBLE, 20, 120, 100, 30, h, (HMENU)7, hi, NULL); CK(b);
    old_btn = (WNDPROC)SetWindowLongA(b, GWL_WNDPROC, (LONG)btn); CK(old_btn); CK(SendMessageA(b, WM_APP + 1, 40, 2) == 42); SendMessageA(b, BM_CLICK, 0, 0); CK(clicked == 1);
    HWND lb = CreateWindowExA(0, "LISTBOX", "", WS_CHILD | WS_VISIBLE, 150, 120, 120, 80, h, (HMENU)8, hi, NULL); SendMessageA(lb, LB_ADDSTRING, 0, (LPARAM)"mot"); SendMessageA(lb, LB_ADDSTRING, 0, (LPARAM)"hai"); char t[32] = ""; SendMessageA(lb, LB_GETTEXT, 1, (LPARAM)t); CK(SendMessageA(lb, LB_GETCOUNT, 0, 0) == 2 && !strcmp(t, "hai"));
    CK(GetWindowTextA(h, t, 32) == 13); RECT r = { 0, 0, 100, 100 }; CK(AdjustWindowRect(&r, WS_OVERLAPPEDWINDOW, FALSE) && r.top < 0);
    SetTimer(h, 1, 30, NULL); MSG m; while (GetMessageA(&m, NULL, 0, 0) > 0) { TranslateMessage(&m); DispatchMessageA(&m); }
    CK(painted > 0); CK(m.wParam == 3); CK(subclassed == 1);
    printf("cua so: %d loi, ve %d lan, nhip %d\n", bad, painted > 0, ticks); fflush(stdout);
    return bad;
}
