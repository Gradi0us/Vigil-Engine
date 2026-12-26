// Hai tiến trình trên cùng một mặt bàn (công tắc ban.chung): thấy cửa sổ của nhau, gửi thư, giành kích hoạt, ảnh cùng lên màn hình, chết ngang không treo ai.
#define _WIN32_WINNT 0x0A00
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <stdlib.h>
static int total, bad;
static void check(int ok, const char *name, int line) { DWORD e = GetLastError(); total++; if (ok) printf("ok  %s\n", name); else { bad++; printf("SAI %s (dòng %d, LastError %lu)\n", name, line, e); } }
#define T(name, cond) check(!!(cond), name, __LINE__)
enum { M_ADD = WM_APP, M_BACK, M_SLOW, M_HANG, M_COUNT, M_ANSWER, M_SELF };
static COLORREF color; static int posted, answers; static char got[64]; static ULONG_PTR tag;
static LRESULT CALLBACK proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_PAINT: { PAINTSTRUCT p; HDC d = BeginPaint(h, &p); RECT r; GetClientRect(h, &r); HBRUSH b = CreateSolidBrush(color); FillRect(d, &r, b); DeleteObject(b); EndPaint(h, &p); return 0; }
    case WM_COPYDATA: { COPYDATASTRUCT *c = (COPYDATASTRUCT *)l; tag = c->dwData; ULONG s = 0; for (DWORD i = 0; i < c->cbData; i++) s = s * 31 + ((BYTE *)c->lpData)[i]; return s; }
    case M_ADD: return w + l;
    case M_BACK: return SendMessageA((HWND)w, M_ADD, l, 1000) + 1; // gửi ngược lại trong lúc bên kia đang chờ
    case M_SLOW: ReplyMessage(77); Sleep(200); return 5;
    case M_HANG: Sleep((DWORD)w); return 9;
    case M_COUNT: return posted;
    case M_ANSWER: answers++; return 0;
    case M_SELF: TerminateProcess(GetCurrentProcess(), 3); return 0;
    case WM_USER: posted++; return 0;
    case WM_DESTROY: PostQuitMessage(0); return 0;
    }
    return DefWindowProcA(h, m, w, l);
}
static HWND make(const char *title, int x, int y, int cx, int cy, COLORREF c) {
    WNDCLASSA k = { .lpfnWndProc = proc, .hInstance = GetModuleHandleA(NULL), .lpszClassName = "vg_ban", .hCursor = LoadCursorA(NULL, (LPCSTR)IDC_ARROW) };
    RegisterClassA(&k); color = c;
    HWND h = CreateWindowExA(0, "vg_ban", title, WS_POPUP | WS_VISIBLE, x, y, cx, cy, NULL, NULL, k.hInstance, NULL);
    UpdateWindow(h); return h;
}
static void pump(DWORD ms) { DWORD end = GetTickCount() + ms; MSG m; for (;;) { while (PeekMessageA(&m, NULL, 0, 0, PM_REMOVE)) DispatchMessageA(&m); if ((LONG)(end - GetTickCount()) <= 0) return; MsgWaitForMultipleObjects(0, NULL, FALSE, 5, QS_ALLINPUT); } }
#define WAIT(cond) ({ int r_ = 0; for (int i_ = 0; i_ < 400 && !(r_ = !!(cond)); i_++) pump(10); r_; })
static COLORREF at(int x, int y) { HDC d = GetDC(NULL); COLORREF c = GetPixel(d, x, y); ReleaseDC(NULL, d); return c; }
static HANDLE start(const char *role) {
    char exe[MAX_PATH], line[600]; STARTUPINFOA s = { sizeof s }; PROCESS_INFORMATION p;
    GetModuleFileNameA(NULL, exe, sizeof exe); snprintf(line, sizeof line, "\"%s\" %s", exe, role);
    if (!CreateProcessA(NULL, line, NULL, NULL, FALSE, 0, NULL, NULL, &s, &p)) return NULL;
    CloseHandle(p.hThread); return p.hProcess;
}
static HWND seen[64]; static int seen_n;
static BOOL CALLBACK each(HWND h, LPARAM l) { (void)l; if (seen_n < 64) seen[seen_n++] = h; return TRUE; }
static VOID CALLBACK later(HWND h, UINT m, ULONG_PTR d, LRESULT r) { (void)h; (void)m; if (d == 5 && r == 30) answers += 100; }

static int frames(void) { // chạy với VIGIL_KHUNG=64: thanh menu của app ở trên, khung sáng bo góc
    RECT a, r; const int W = GetSystemMetrics(SM_CXSCREEN), H = GetSystemMetrics(SM_CYSCREEN); MONITORINFO mi = { sizeof mi };
    T("vùng làm việc chừa thanh menu", SystemParametersInfoA(SPI_GETWORKAREA, 0, &a, 0) && a.top == 64 && a.bottom == H && a.right == W);
    HWND back = make("nen", 0, 0, W, H, RGB(0, 0, 255)), h; WNDCLASSA k = { .lpfnWndProc = DefWindowProcA, .lpszClassName = "vg_khung", .hInstance = GetModuleHandleA(NULL), .hbrBackground = CreateSolidBrush(RGB(255, 0, 0)) }; RegisterClassA(&k);
    GetMonitorInfoA(MonitorFromWindow(back, 1), &mi); T("rcWork", mi.rcWork.top == 64 && mi.rcMonitor.top == 0);
    h = CreateWindowExA(0, "vg_khung", "Khung", WS_OVERLAPPEDWINDOW | WS_VISIBLE, 200, 20, 500, 300, NULL, NULL, k.hInstance, NULL); SetForegroundWindow(h);
    T("không chui dưới thanh menu", GetWindowRect(h, &r) && r.top == 64 && r.bottom == 364);
    T("ruột cửa sổ", WAIT(at(450, 250) == RGB(255, 0, 0)));
    T("viền kéo không vẽ, góc bo", at(202, 200) != RGB(255, 0, 0) && GetRValue(at(207, 65)) < 200 && GetBValue(at(208, 65)) > 100 && GetRValue(at(230, 70)) > 200);
    COLORREF s = at(450, 366); T("có bóng đổ", GetRValue(s) == 0 && GetBValue(s) > 120 && GetBValue(s) < 250 && at(450, 420) == RGB(0, 0, 255));
    int hit[3] = { 0 }; for (int i = 0; i < 3; i++) hit[i] = (int)SendMessageA(h, WM_NCHITTEST, 0, MAKELPARAM(226 + 30 * i, 84)); T("đèn: đóng, thu, phóng", hit[0] == HTCLOSE && hit[1] == HTMINBUTTON && hit[2] == HTMAXBUTTON);
    COLORREF c = at(230, 83); T("đèn đóng màu đỏ", GetRValue(c) > 200 && GetBValue(c) < 120);
    T("mép vô hình vẫn kéo được", SendMessageA(h, WM_NCHITTEST, 0, MAKELPARAM(202, 200)) == HTLEFT);
    ShowWindow(h, SW_MAXIMIZE); T("phóng to nằm dưới thanh menu", WAIT(IsZoomed(h)) && GetWindowRect(h, &r) && r.top == 56 && r.bottom == H + 8 && r.left == -8 && WAIT(at(3, 200) == RGB(255, 0, 0)) && at(3, 60) == RGB(0, 0, 255));
    RECT z = { 0, 0, 100, 100 }; AdjustWindowRect(&z, WS_OVERLAPPEDWINDOW, FALSE); T("AdjustWindowRect khớp khung", GetClientRect(h, &a) && a.right == r.right - r.left - (z.right - z.left - 100) && a.bottom == r.bottom - r.top - (z.bottom - z.top - 100));
    printf("khung: %d phép thử, %d sai\n", total, bad); fflush(stdout); return bad != 0;
}

int main(int n, char **v) {
    MSG m;
    if (n > 1 && !strcmp(v[1], "khung")) return frames();
    if (n > 1 && !strcmp(v[1], "con")) { make("con", 100, 100, 200, 150, RGB(255, 0, 0)); while (GetMessageA(&m, NULL, 0, 0) > 0) DispatchMessageA(&m); return 0; }
    if (n > 1 && !strcmp(v[1], "gui")) { // gửi cho cửa sổ chính rồi thoát với kết quả
        HWND h = FindWindowA("vg_ban", "chinh"); return h ? (int)SendMessageA(h, M_ADD, 40, 2) : 1; }
    HWND me = make("chinh", 0, 0, 640, 480, RGB(0, 0, 255)); pump(50);
    T("cửa sổ của mình lên mặt bàn", WAIT(at(10, 10) == RGB(0, 0, 255)));
    HANDLE p = start("con"); T("mở tiến trình con", p);
    HWND h = NULL; T("FindWindow thấy cửa sổ của con", WAIT((h = FindWindowA("vg_ban", "con")) != NULL && IsWindowVisible(h))); if (!h) goto end; // thấy được trước khi hiện xong
    DWORD pid = 0, tid = GetWindowThreadProcessId(h, &pid); T("GetWindowThreadProcessId", tid && pid == GetProcessId(p));
    RECT r = { 0 }; char s[64]; WCHAR ws[64];
    T("GetWindowRect", GetWindowRect(h, &r) && r.left == 100 && r.top == 100 && r.right == 300 && r.bottom == 250);
    T("GetClientRect", GetClientRect(h, &r) && r.right == 200 && r.bottom == 150);
    T("GetWindowText", GetWindowTextA(h, s, 64) == 3 && !strcmp(s, "con") && GetWindowTextLengthA(h) == 3); T("GetClassName", GetClassNameA(h, s, 64) == 6 && !strcmp(s, "vg_ban"));
    T("IsWindow, IsWindowVisible, IsWindowEnabled", IsWindow(h) && IsWindowVisible(h) && IsWindowEnabled(h) && !IsIconic(h) && !IsZoomed(h));
    T("GetWindowLong", GetWindowLongPtrA(h, GWL_STYLE) & WS_VISIBLE); SetLastError(0); T("không đổi được WndProc của tiến trình khác", !SetWindowLongPtrA(h, GWLP_WNDPROC, 1) && GetLastError() == 5);
    SetLastError(0); T("không huỷ được cửa sổ của tiến trình khác", !DestroyWindow(h) && GetLastError() == 5);
    seen_n = 0; EnumWindows(each, 0); int a = 0, b = 0; for (int i = 0; i < seen_n; i++) a |= seen[i] == h, b |= seen[i] == me; T("EnumWindows thấy cả hai", a && b);
    POINT pt = { 0, 0 }; ClientToScreen(h, &pt); T("ClientToScreen", pt.x == 100 && pt.y == 100);
    T("ảnh của con nằm trên ảnh của mình", WAIT(at(150, 150) == RGB(255, 0, 0)) && at(50, 50) == RGB(0, 0, 255)); pt.x = pt.y = 150; T("WindowFromPoint", WindowFromPoint(pt) == h);
    T("SendMessage có trả lời", SendMessageA(h, M_ADD, 10, 20) == 30); T("gửi ngược trong lúc chờ", SendMessageA(h, M_BACK, (WPARAM)me, 5) == 1006);
    DWORD t0 = GetTickCount(); T("ReplyMessage cho đi tiếp ngay", SendMessageA(h, M_SLOW, 0, 0) == 77 && GetTickCount() - t0 < 180);
    DWORD_PTR out = 1; SendMessageA(h, M_ADD, 0, 0); t0 = GetTickCount(); T("SendMessageTimeout hết hạn", !SendMessageTimeoutA(h, M_HANG, 600, 0, SMTO_NORMAL, 100, &out) && GetTickCount() - t0 < 500);
    T("sau khi hết hạn vẫn gửi được", SendMessageA(h, M_ADD, 1, 2) == 3);
    BYTE *big = malloc(700000); ULONG sum = 0; for (int i = 0; i < 700000; i++) big[i] = (BYTE)(i * 7 + (i >> 8)), sum = sum * 31 + big[i];
    COPYDATASTRUCT cd = { 1234, 700000, big }; T("WM_COPYDATA 700 KB", (ULONG)SendMessageA(h, WM_COPYDATA, (WPARAM)me, (LPARAM)&cd) == sum); free(big);
    T("đổi chữ của cửa sổ kia", SetWindowTextW(h, L"con số một") && GetWindowTextW(h, ws, 64) == 10 && !wcscmp(ws, L"con số một")); T("WM_GETTEXT cắt đúng cỡ", SendMessageW(h, WM_GETTEXT, 4, (LPARAM)ws) == 3 && !wcscmp(ws, L"con"));
    for (int i = 0; i < 500; i++) while (!PostMessageA(h, WM_USER, i, 0)) Sleep(1);
    T("500 thư đặt không mất lá nào", WAIT(SendMessageA(h, M_COUNT, 0, 0) == 500));
    T("SendMessageCallback", SendMessageCallbackA(h, M_ADD, 10, 20, later, 5) && WAIT(answers >= 100));
    HANDLE g = start("gui"); DWORD code = 0; for (int i = 0; i < 1000 && WaitForSingleObject(g, 0); i++) pump(10); GetExitCodeProcess(g, &code); T("con không có cửa sổ gửi cho mình", code == 42); CloseHandle(g);
    T("đưa mình lên trước", SetForegroundWindow(me) && WAIT(GetForegroundWindow() == me && at(150, 150) == RGB(0, 0, 255)) && GetActiveWindow() == me);
    T("đưa con lên trước", SetForegroundWindow(h) && WAIT(GetForegroundWindow() == h && at(150, 150) == RGB(255, 0, 0)) && WAIT(GetActiveWindow() == NULL));
    int fail = 0; t0 = GetTickCount(); for (int i = 0; i < 1000; i++) { HWND to = i & 1 ? h : me; SetForegroundWindow(to); if (i % 50 == 49) fail += !WAIT(GetForegroundWindow() == to); } printf("1000 lượt đổi: %lu ms\n", GetTickCount() - t0); T("1000 lượt đổi cửa sổ", !fail);
    T("dời cửa sổ của con", SetWindowPos(h, NULL, 300, 200, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE) && WAIT(at(480, 340) == RGB(255, 0, 0)) && WAIT(at(150, 150) == RGB(0, 0, 255)));
    T("ẩn rồi hiện lại", ShowWindow(h, SW_HIDE) && WAIT(!IsWindowVisible(h) && at(350, 250) == RGB(0, 0, 255)) && !ShowWindow(h, SW_SHOW) && WAIT(IsWindowVisible(h) && at(350, 250) == RGB(255, 0, 0)));
    SetForegroundWindow(h); WAIT(GetForegroundWindow() == h);
    t0 = GetTickCount(); SendMessageA(h, M_SELF, 0, 0); T("con chết giữa lúc mình chờ trả lời", GetTickCount() - t0 < 3000);
    T("cửa sổ của nó biến mất", WAIT(!IsWindow(h) && at(350, 250) == RGB(0, 0, 255))); T("mình được kích hoạt lại", WAIT(GetForegroundWindow() == me)); T("gửi cho cửa sổ đã chết", SendMessageA(h, M_ADD, 1, 1) == 0); CloseHandle(p);
    p = start("con"); T("mở lại", WAIT((h = FindWindowA(NULL, "con")) != NULL)); PostMessageA(h, WM_CLOSE, 0, 0); T("WM_CLOSE qua thư đặt", WaitForSingleObject(p, 10000) == 0 && WAIT(!IsWindow(h))); CloseHandle(p);
end:
    printf("ban: %d phép thử, %d sai\n", total, bad); fflush(stdout);
    return bad != 0;
}
