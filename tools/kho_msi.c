// Vigil chỉ nhận msiexec khi tạo tiến trình con.
#include <windows.h>
#include <stdio.h>
#include <string.h>

int main(int argc, char **argv) {
    char path[MAX_PATH], cmd[512];
    STARTUPINFOA si = {0};
    PROCESS_INFORMATION pi = {0};
    DWORD result = 1;
    if (argc != 2) return 2;
    DWORD n = GetModuleFileNameA(NULL, path, sizeof path);
    if (!n || n >= sizeof path) return 3;
    char *base = strrchr(path, '\\');
    if (!base) return 4;
    base[1] = 0;
    if (snprintf(cmd, sizeof cmd, "msiexec.exe /i \"%s%s\" /qn", path, argv[1]) >= (int)sizeof cmd) return 5;
    si.cb = sizeof si;
    if (!CreateProcessA(NULL, cmd, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi)) return 6;
    CloseHandle(pi.hThread);
    if (WaitForSingleObject(pi.hProcess, INFINITE) == WAIT_OBJECT_0)
        GetExitCodeProcess(pi.hProcess, &result);
    CloseHandle(pi.hProcess);
    printf("MSI=%lu\n", result);
    return result ? 1 : 0;
}
