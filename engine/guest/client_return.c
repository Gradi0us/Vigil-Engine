// Regression for the single-app desktop. This guest neither needs nor launches a game.
// Run on Vigil with ban.chung=1 and VIGIL_LAUNCH_RETURN=1. Without the latter
// it checks conventional Windows behavior (a hidden launcher stays hidden).
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <string.h>
static int errors;
static HWND owner;
static unsigned resized, suspended, paints;
static LRESULT CALLBACK proc(HWND hwnd, UINT message, WPARAM w, LPARAM l) {
    if (hwnd == owner && message == WM_SIZE && w == SIZE_MINIMIZED) ++suspended;
    if (hwnd == owner && message == WM_SIZE && w != SIZE_MINIMIZED && LOWORD(l) && HIWORD(l))
        ++resized;
    if (hwnd == owner && message == WM_PAINT) {
        PAINTSTRUCT ps;
        HDC dc=BeginPaint(hwnd,&ps);
        if (dc && !IsRectEmpty(&ps.rcPaint) && !IsIconic(hwnd)) {
            FillRect(dc,&ps.rcPaint,(HBRUSH)GetStockObject(WHITE_BRUSH));
            ++paints;
        }
        EndPaint(hwnd,&ps);
        return 0;
    }
    return DefWindowProcW(hwnd, message, w, l);
}
static void pump(DWORD ms) {
    DWORD start = GetTickCount();
    do {
        MSG m;
        while (PeekMessageW(&m, NULL, 0, 0, PM_REMOVE)) {
            TranslateMessage(&m);
            DispatchMessageW(&m);
        }
        Sleep(10);
    } while (GetTickCount() - start < ms);
}
static HWND open_window(const WCHAR *name) {
    return CreateWindowExW(0, L"VigilReturnControl", name, WS_OVERLAPPEDWINDOW | WS_VISIBLE,
        34, 48, 400, 250, NULL, NULL, GetModuleHandleW(NULL), NULL);
}
static void trial(const char *name, int kind, int expected) {
    HWND a = open_window(L"Launcher test");
    if (!a) { errors++; return; }
    owner = a;
    SetForegroundWindow(a);
    UpdateWindow(a);
    pump(120);
    suspended=0;
    if (kind == 4) ShowWindow(a,SW_HIDE);
    WCHAR path[1024], line[1100];
    STARTUPINFOW si = {0};
    PROCESS_INFORMATION pi = {0};
    si.cb = sizeof(si);
    GetModuleFileNameW(NULL, path, 1024);
    swprintf(line, 1100, L"\"%ls\" %ls", path, kind == 1 ? L"ok" : L"fail");
    if (!CreateProcessW(path, line, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi)) {
        printf("CreateProcess error=%lu\n", GetLastError()); errors++; DestroyWindow(a); return;
    }
    if (kind != 4) ShowWindow(a,kind == 3 ? SW_MINIMIZE : SW_HIDE);
    HWND b = kind == 2 ? open_window(L"Existing dialog") : NULL;
    DWORD code = 0;
    DWORD started = GetTickCount();
    while (WaitForSingleObject(pi.hProcess,0)==WAIT_TIMEOUT && GetTickCount()-started < 5000) pump(15);
    GetExitCodeProcess(pi.hProcess, &code);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    int too_early = IsWindowVisible(a) && !IsIconic(a);
    resized = paints = 0;
    if (kind==5) ShowWindow(a,SW_SHOW); // launcher handles the exit itself
    pump(2750);
    int seen = IsWindowVisible(a) && !IsIconic(a);
    int good = code == (kind == 1 ? 0 : 0x524600A7u) && !too_early && seen == expected &&
               (!expected || (paints && (kind==5 ? !suspended : (resized && suspended==1)))) &&
               (kind != 2 || (b && IsWindowVisible(b)));
    printf("QA owner %s exit=%08lx early=%d visible=%d expected=%d minimize=%u resized=%u paint=%u %s\n",
           name,code,too_early,seen,expected,suspended,resized,paints,good ? "ok" : "FAIL");
    fflush(stdout);
    errors += !good;
    if (expected && kind!=5 && !resized) printf("ERR owner missing resize after child exit\n");
    owner = NULL;
    if (b) DestroyWindow(b);
    DestroyWindow(a);
}
int main(int argc, char **argv) {
    if (argc > 1) { Sleep(200); ExitProcess(strcmp(argv[1],"ok") ? 0x524600A7u : 0); }
    WNDCLASSW cls = {0};
    cls.hInstance=GetModuleHandleW(NULL);
    cls.lpfnWndProc=proc;
    cls.lpszClassName=L"VigilReturnControl";
    if (!RegisterClassW(&cls)) return 21;
    int enabled = GetEnvironmentVariableA("VIGIL_LAUNCH_RETURN", NULL, 0) != 0;
    // Host environment and Windows guest environment are separate. The 'mobile'
    // exe name selects the Android-specific expectations in headless runs.
    if (strstr(argv[0], "mobile")) enabled = 1;
    trial("failed-child",0,enabled);
    trial("normal-exit",1,0);
    trial("other-visible",2,0);
    trial("minimized",3,enabled);
    trial("hidden-before-spawn",4,enabled);
    trial("owner-restored",5,1);
    printf("launcher-return errors=%d\n",errors);
    return errors;
}
