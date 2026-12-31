// x86-64: gcc -O2 client_tray.c -lshell32 -luser32
// With -DINTERACTIVE, select "Vigil test" from the Android back menu.
#define _WIN32_WINNT 0x0601
#define UNICODE
#include <windows.h>
#include <shellapi.h>
#include <stdio.h>
#include <string.h>
#define TRAY_MSG (WM_APP + 103)
static int errors, calls;
#define CHECK(f) do { if (!(f)) { printf("FAIL line %d %s\n", __LINE__, #f); ++errors; } } while (0)
static LRESULT CALLBACK wnd(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == TRAY_MSG) {
        if (LOWORD(l) == NIN_SELECT) {
            CHECK(HIWORD(l) == 0x72);
            CHECK(LOWORD(w) > 0 && HIWORD(w) > 0);
            ++calls;
        }
        return 0;
    }
    return DefWindowProcW(h, m, w, l);
}
int main(void) {
    HINSTANCE h = GetModuleHandleW(NULL);
    WNDCLASSW wc = {0};
    wc.lpfnWndProc = wnd;
    wc.hInstance = h;
    wc.lpszClassName = L"VigilTestIcon";
    CHECK(RegisterClassW(&wc));
    HWND owner = CreateWindowExW(0, wc.lpszClassName, L"Vigil tray", 0, 0,0,0,0,NULL,NULL,h,NULL);
    CHECK(owner);
    NOTIFYICONDATAW n = {0};
    n.cbSize = sizeof(n); n.hWnd = owner; n.uID=0x72;
    n.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    n.hIcon = LoadIconW(NULL, IDI_APPLICATION);
    n.uCallbackMessage = TRAY_MSG;
    wcscpy(n.szTip,L"Vigil test");
    CHECK(Shell_NotifyIconW(NIM_ADD,&n));
    n.uVersion = NOTIFYICON_VERSION_4;
    CHECK(Shell_NotifyIconW(NIM_SETVERSION,&n));
    n.uFlags = NIF_TIP;
    CHECK(Shell_NotifyIconW(NIM_MODIFY,&n));
    NOTIFYICONIDENTIFIER id = {0};
    id.cbSize = sizeof(id); id.hWnd = owner; id.uID = n.uID;
    RECT area;
    HRESULT hr = Shell_NotifyIconGetRect(&id, &area);
    if (SUCCEEDED(hr)) CHECK(area.right > area.left && area.bottom > area.top);
    printf("icon rectangle=%08lx version=%u\n", (unsigned long)hr, (unsigned)n.uVersion);
    fflush(stdout);
#ifdef INTERACTIVE
    DWORD t = GetTickCount();
    while (GetTickCount() - t < 90000 && !calls) {
        MSG msg;
        while (PeekMessageW(&msg, NULL,0,0,PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        Sleep(20);
    }
    CHECK(calls == 1);
#endif
    CHECK(Shell_NotifyIconW(NIM_DELETE,&n));
    CHECK(FAILED(Shell_NotifyIconGetRect(&id,&area)));
    NOTIFYICONDATAA a = {0};
    a.cbSize=sizeof(a); a.hWnd=owner; a.uID=99;
    a.uFlags=NIF_MESSAGE|NIF_TIP; a.uCallbackMessage=TRAY_MSG;
    strcpy(a.szTip, "Vigil ANSI");
    CHECK(Shell_NotifyIconA(NIM_ADD, &a));
    CHECK(Shell_NotifyIconA(NIM_DELETE, &a));
    DestroyWindow(owner);
    printf("client_tray errors=%d calls=%d\n", errors, calls);
    return errors;
}
