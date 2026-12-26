// Cửa sổ nhỏ được kéo kín màn hình: chạm vào hình phải trúng đúng chỗ đó trong cửa sổ. phu.exe --kich-ban in ra kịch bản cho VIGIL_INPUT (mốc là số khung hình).
#include <windows.h>
#include <stdio.h>
static const int want[3][2] = { { 0, 0 }, { 200, 150 }, { 390, 290 } }; // toạ độ trong vùng client 400x300
static int got, bad;
static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_LBUTTONDOWN && got < 3) {
        POINT p = { (short)LOWORD(l), (short)HIWORD(l) }, c; GetCursorPos(&c); ScreenToClient(h, &c);
        if (abs(p.x - want[got][0]) > 1 || abs(p.y - want[got][1]) > 1 || abs(c.x - p.x) > 1 || abs(c.y - p.y) > 1) { bad++; printf("SAI: chạm %d vào (%ld, %ld), đáng ra (%d, %d)\n", got, p.x, p.y, want[got][0], want[got][1]); }
        got++;
    }
    if (m == WM_PAINT) { static int n; PAINTSTRUCT ps; HDC d = BeginPaint(h, &ps); HBRUSH b = CreateSolidBrush(RGB(n++ & 255, 90, 160)); FillRect(d, &ps.rcPaint, b); DeleteObject(b); EndPaint(h, &ps); return 0; } // có khung mới thì kịch bản mới tiến
    return DefWindowProcA(h, m, w, l);
}
int main(int n, char **v) {
    const int sw = GetSystemMetrics(SM_CXSCREEN), sh = GetSystemMetrics(SM_CYSCREEN);
    if (n > 1 && v[1][0] == '-') { for (int i = 0; i < 3; i++) printf("%d mouse %d %d left press\n", 10 + i * 10, (want[i][0] * sw + 399) / 400, (want[i][1] * sh + 299) / 300); return 0; }
    WNDCLASSA k = { 0 }; k.lpfnWndProc = proc; k.lpszClassName = "phu"; k.hInstance = GetModuleHandleA(NULL); RegisterClassA(&k);
    RECT r = { 0, 0, 400, 300 }; AdjustWindowRect(&r, WS_OVERLAPPEDWINDOW, FALSE);
    HWND h = CreateWindowA("phu", "phu", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 137, 91, r.right - r.left, r.bottom - r.top, NULL, NULL, k.hInstance, NULL);
    SetForegroundWindow(h);
    for (DWORD t = GetTickCount(); got < 3 && GetTickCount() - t < 8000;) { MSG m; while (PeekMessageA(&m, NULL, 0, 0, PM_REMOVE)) DispatchMessageA(&m); InvalidateRect(h, NULL, TRUE); UpdateWindow(h); Sleep(5); }
    if (got < 3) { bad++; printf("SAI: chỉ nhận %d lần bấm\n", got); }
    printf("sai: %d\n", bad); return bad;
}
