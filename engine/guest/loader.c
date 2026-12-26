#include <windows.h>

int main(int argc, char **argv) {
    if (argc > 1) return 42;
    (void)argv;
    SYSTEM_INFO info;
    MEMORY_BASIC_INFORMATION page;
    GetSystemInfo(&info);
    ULONG_PTR last = (ULONG_PTR)info.lpMaximumApplicationAddress;
    if (VirtualQuery((void *)last, &page, sizeof page) != sizeof page ||
        (ULONG_PTR)page.BaseAddress + page.RegionSize != last + 1) return 1;
    if (GetProcAddress(GetModuleHandleW(NULL), "VigilAbsent32") ||
        GetLastError() != ERROR_PROC_NOT_FOUND) return 2;
    WCHAR path[MAX_PATH], cmd[] = L"loader.exe child";
    STARTUPINFOW si = {0};
    PROCESS_INFORMATION pi;
    si.cb = sizeof si;
    if (!GetModuleFileNameW(NULL, path, MAX_PATH) ||
        !CreateProcessW(path, cmd, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi)) return 3;
    CloseHandle(pi.hThread);
    DWORD result = 0, start = GetTickCount();
    for (;;) {
        DWORD elapsed = GetTickCount() - start;
        if (elapsed >= 30000) break;
        DWORD r = MsgWaitForMultipleObjects(1, &pi.hProcess, FALSE, 30000 - elapsed, QS_ALLINPUT);
        if (r == WAIT_OBJECT_0) {
            if (!GetExitCodeProcess(pi.hProcess, &result)) result = 0;
            break;
        }
        if (r != WAIT_OBJECT_0 + 1) break;
        MSG msg;
        while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE)) DispatchMessageW(&msg);
    }
    CloseHandle(pi.hProcess);
    return result == 42 ? 0 : 4;
}
