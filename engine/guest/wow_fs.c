#ifndef _WIN32_WINNT
#define _WIN32_WINNT 0x0a00
#endif
#include <windows.h>
#include <stdio.h>

#define SYS "C:\\Windows\\System32\\"
#define WOW "C:\\Windows\\SysWOW64\\"
#define NAT "C:\\Windows\\Sysnative\\"
#define KEY_PATH "Software\\VigilWowFs"
#define CHECK(x) do { if (!(x)) { fprintf(stderr, "%d: %s (%lu)\n", __LINE__, #x, GetLastError()); return 1; } } while (0)

static int put(const char *path, char ch) {
    HANDLE h = CreateFileA(path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    if (h == INVALID_HANDLE_VALUE) return 0;
    DWORD n;
    int ok = WriteFile(h, &ch, 1, &n, NULL) && n == 1;
    return CloseHandle(h) && ok;
}

static int get(const char *path) {
    HANDLE h = CreateFileA(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (h == INVALID_HANDLE_VALUE) return -1;
    DWORD n;
    char ch;
    int result = ReadFile(h, &ch, 1, &n, NULL) && n == 1 ? ch : -1;
    CloseHandle(h);
    return result;
}

static int found(const char *path) {
    WIN32_FIND_DATAA data;
    HANDLE h = FindFirstFileA(path, &data);
    return h != INVALID_HANDLE_VALUE && FindClose(h);
}

static int view(REGSAM flags) {
    HKEY k;
    if (RegOpenKeyExA(HKEY_LOCAL_MACHINE, KEY_PATH, 0, KEY_READ | flags, &k)) return 0;
    return RegCloseKey(k) == ERROR_SUCCESS;
}

#ifndef _WIN64
static DWORD WINAPI other(void *unused) {
    (void)unused;
    return get(SYS "vg-view.txt") != '3';
}
#endif

int main(int argc, char **argv) {
    (void)argv;
    void *old = NULL;
#ifdef _WIN64
    if (argc > 1) {
        CHECK(put(SYS "vg-seed.tmp", '6'));
        CHECK(MoveFileA(SYS "vg-seed.tmp", SYS "vg-view.txt"));
        CHECK(!Wow64DisableWow64FsRedirection(&old) && GetLastError() == ERROR_INVALID_FUNCTION);
        return 0;
    }
    CHECK(get(SYS "vg-view.txt") == '6' && get(WOW "vg-view.txt") == '3');
    CHECK(found(SYS "vg-view.*") && found(WOW "vg-view.txt"));
    CHECK(get(SYS "drivers\\etc\\vg-share") == 'e');
    CHECK(get(WOW "regedit.exe") == 'r');
    CHECK(get(SYS "vg-old.dll") == 'M' && get(WOW "vg-old.dll") == 'x');
    CHECK(!view(0) && view(KEY_WOW64_32KEY) && !view(KEY_WOW64_64KEY));
    CHECK(DeleteFileA(SYS "vg-view.txt") && get(WOW "vg-view.txt") == '3');
#else
    if (argc > 1) return 23;
    char sys[MAX_PATH];
    CHECK(GetSystemDirectoryA(sys, MAX_PATH) && SetCurrentDirectoryA(sys));
    CHECK(get(SYS "vg-view.txt") == -1 && get(NAT "vg-view.txt") == '6');
    CHECK(put("../sYsTeM32/vg-start.tmp", '3'));
    CHECK(MoveFileA("\\\\?\\C:\\WINDOWS\\SYSTEM32\\vg-start.tmp", SYS "vg-view.txt"));
    CHECK(get("\\??\\C:\\Windows\\System32\\vg-view.txt") == '3');
    CHECK(get(WOW "vg-view.txt") == '3' && found(SYS "vg-view.*"));
    CHECK(GetFileAttributesA(SYS "vg-view.txt") != INVALID_FILE_ATTRIBUTES);
    CHECK(put(SYS "drivers\\etc\\vg-share", 'e') && get(NAT "drivers\\etc\\vg-share") == 'e');
    const char *dirs[] = { "catroot", "catroot2", "DriverStore", "LogFiles", "spool" };
    for (size_t i = 0; i < sizeof dirs / sizeof *dirs; i++) {
        char dir[MAX_PATH], path[MAX_PATH], native[MAX_PATH];
        snprintf(dir, sizeof dir, SYS "%s", dirs[i]);
        snprintf(path, sizeof path, SYS "%s\\vg-share", dirs[i]);
        snprintf(native, sizeof native, NAT "%s\\vg-share", dirs[i]);
        CHECK(CreateDirectoryA(dir, NULL) || GetLastError() == ERROR_ALREADY_EXISTS);
        CHECK(put(path, 'e') && get(native) == 'e');
    }
    CHECK(CreateDirectoryA(SYS "spooler", NULL) && put(SYS "spooler\\vg-share", '3'));
    CHECK(get(WOW "spooler\\vg-share") == '3');
    CHECK(put("C:/Windows/regedit.exe", 'r') && found("C:/Windows/regedit.exe"));
    CHECK(put(SYS "vg-delete", 'd') && DeleteFileA(SYS "vg-delete") && !found(WOW "vg-delete"));
    void *nested = NULL;
    CHECK(Wow64DisableWow64FsRedirection(&old) && get(SYS "vg-view.txt") == '6');
    CHECK(Wow64DisableWow64FsRedirection(&nested) && Wow64RevertWow64FsRedirection(nested));
    HANDLE thread = CreateThread(NULL, 0, other, NULL, 0, NULL);
    DWORD code;
    CHECK(thread && WaitForSingleObject(thread, 10000) == WAIT_OBJECT_0);
    CHECK(GetExitCodeThread(thread, &code) && !code && CloseHandle(thread));
    CHECK(get(SYS "vg-view.txt") == '6' && Wow64RevertWow64FsRedirection(old));
    CHECK(get(SYS "vg-view.txt") == '3');
    CHECK(Wow64EnableWow64FsRedirection(FALSE) && get(SYS "vg-view.txt") == '6');
    CHECK(Wow64EnableWow64FsRedirection(TRUE) && get(SYS "vg-view.txt") == '3');
    typedef LONG (WINAPI *Enable)(BOOLEAN);
    typedef LONG (WINAPI *Exchange)(void *, void **);
    HMODULE nt = GetModuleHandleA("ntdll.dll");
    Enable enable = (Enable)(void *)GetProcAddress(nt, "RtlWow64EnableFsRedirection");
    Exchange exchange = (Exchange)(void *)GetProcAddress(nt, "RtlWow64EnableFsRedirectionEx");
    CHECK(enable && exchange && !enable(FALSE) && get(SYS "vg-view.txt") == '6');
    CHECK(!exchange(NULL, &old) && old && get(SYS "vg-view.txt") == '3');
    CHECK(!exchange(old, &nested) && get(SYS "vg-view.txt") == '6' && !enable(TRUE));
    CHECK(SetCurrentDirectoryA("C:\\Windows"));
    CHECK(get(SYS "vg-old.dll") == 'M' && get(SYS "vg-x64.exe") == -1);
    CHECK(!DeleteFileA(SYS "vg-old.dll") && LoadLibraryA("vg-old.dll"));
    CHECK(put(SYS "vg-old.dll", 'x') && get(SYS "vg-old.dll") == 'x');
    char cmd[] = SYS "vg-child.exe child";
    STARTUPINFOA si = {0};
    PROCESS_INFORMATION pi;
    si.cb = sizeof si;
    CHECK(CreateProcessA(SYS "vg-child.exe", cmd, NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi));
    CHECK(WaitForSingleObject(pi.hProcess, 30000) == WAIT_OBJECT_0);
    CHECK(GetExitCodeProcess(pi.hProcess, &code) && code == 23);
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    HKEY k;
    CHECK(!RegCreateKeyExA(HKEY_LOCAL_MACHINE, KEY_PATH, 0, NULL, 0, KEY_ALL_ACCESS, NULL, &k, NULL));
    CHECK(!RegCloseKey(k) && view(0) && view(KEY_WOW64_32KEY) && !view(KEY_WOW64_64KEY));
#endif
    return 0;
}
