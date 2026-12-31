#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <string.h>

#define CHECK(x) do { if (!(x)) { printf("FAIL line %d  %s  mode=%d trace=%s\n", __LINE__, #x, mode, trace); return 1; } } while (0)

enum { REJECT_NC, REJECT_CREATE, ACCEPT };
static int mode, failed, n;
static char trace[32];
static HWND seen;

static LRESULT CALLBACK proc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
    char event;
    switch (msg) {
    case WM_NCCREATE:
        seen = h;
        event = 'N';
        if (!SetTimer(h, 19, 60000, NULL) || !PostMessageW(h, WM_APP, 11, 23)) failed = 1;
        break;
    case WM_CREATE: event = 'C'; break;
    case WM_DESTROY: event = 'D'; break;
    case WM_NCDESTROY: event = 'X'; break;
    default: return DefWindowProcW(h, msg, wp, lp);
    }
    if (h != seen || !IsWindow(h) || n >= (int)sizeof(trace) - 1) failed = 1;
    else trace[n++] = event;
    if (msg == WM_NCCREATE && mode == REJECT_NC) return FALSE;
    if (msg == WM_CREATE && mode == REJECT_CREATE) return -1;
    return DefWindowProcW(h, msg, wp, lp);
}

int main(void) {
    WNDCLASSW wc = {0};
    wc.hInstance = GetModuleHandleW(NULL);
    wc.lpszClassName = L"VigilR32Window";
    wc.lpfnWndProc = proc;
    CHECK(RegisterClassW(&wc));
    for (int parent = 0; parent <= 1; ++parent) {
        for (mode = REJECT_NC; mode <= ACCEPT; ++mode) {
            n = failed = 0;
            seen = NULL;
            memset(trace, 0, sizeof(trace));
            HWND h = CreateWindowExW(0, wc.lpszClassName, L"", WS_POPUP, 0, 0, 10, 10,
                                     parent ? HWND_MESSAGE : NULL, NULL, wc.hInstance, NULL);
            MSG m;
            if (mode == ACCEPT) {
                CHECK(h && h == seen && !IsWindowVisible(h));
                CHECK(PeekMessageW(&m, h, WM_APP, WM_APP, PM_NOREMOVE));
                CHECK(m.hwnd == h && m.wParam == 11 && m.lParam == 23);
                CHECK(DestroyWindow(h));
            } else CHECK(!h);
            CHECK(!failed && seen && !IsWindow(seen));
            CHECK(!strcmp(trace, mode == REJECT_NC ? "NX" : "NCDX"));
            CHECK(!KillTimer(seen, 19));
            CHECK(!PeekMessageW(&m, NULL, WM_APP, WM_APP, PM_REMOVE));
        }
    }
    CHECK(UnregisterClassW(wc.lpszClassName, wc.hInstance));
    puts("PASS r32_window");
    return 0;
}
