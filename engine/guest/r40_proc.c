// cl /utf-8 /std:c11 /W4 /O2 /MT r40_proc.c
// Run from a writable directory. The child is a private copy of this probe.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>

static int checks, failures;
#define CHECK(x) do { ++checks; if (!(x)) { DWORD err = GetLastError(); \
    printf("FAIL line=%d error=%lu %s\n", __LINE__, err, #x); ++failures; } } while (0)

static DWORD worker(void) {
    WCHAR value[1024], dir[1024];
    DWORD n = GetCurrentDirectoryW(1024, dir);
    if (!n || n >= 1024) return 10;
    n = GetEnvironmentVariableW(L"R40_WORK", value, 1024);
    if (!n || n >= 1024 || _wcsicmp(value, dir)) return 11;
    n = GetEnvironmentVariableW(L"PATH", value, 1024);
    if (!n || n >= 1024 || wcscmp(value, L"child-only")) return 12;
    if (GetEnvironmentVariableW(L"R40_OUTER", NULL, 0) || GetLastError() != ERROR_ENVVAR_NOT_FOUND) return 13;
    if (!wcsstr(GetCommandLineW(), L" --worker \"two words\"")) return 14;
    return 0x40f1;
}

static void launch(const WCHAR *name, const WCHAR *dir, DWORD flags, DWORD expected) {
    WCHAR command[256], env[1200];
    swprintf_s(command, 256, L"%ls --worker \"two words\"", name);
    swprintf_s(env, 1200, L"PATH=child-only%cR40_WORK=%ls%c", 0, dir, 0);
    STARTUPINFOEXW si = {0};
    // Exercise both ordinary and extended cb with the extended flag.
    si.StartupInfo.cb = flags == EXTENDED_STARTUPINFO_PRESENT && !expected ?
        sizeof(si) : sizeof(si.StartupInfo);
    PROCESS_INFORMATION pi;
    memset(&pi, 0x55, sizeof(pi));
    BOOL ok = CreateProcessW(NULL, command, NULL, NULL, FALSE,
                             CREATE_UNICODE_ENVIRONMENT | flags, env, dir, &si.StartupInfo, &pi);
    DWORD error = ok ? 0 : GetLastError();
    printf("launch flags=%08lx expected=%lu error=%lu\n", flags, expected, error);
    CHECK(error == expected);
    if (!ok && flags && flags != EXTENDED_STARTUPINFO_PRESENT) {
        PROCESS_INFORMATION before;
        memset(&before, 0x55, sizeof(before));
        CHECK(!memcmp(&pi, &before, sizeof(pi)));
    } else if (!ok) CHECK(!pi.hProcess && !pi.hThread && !pi.dwProcessId && !pi.dwThreadId);
    if (!ok) return;
    DWORD code = 0, wait = WaitForSingleObject(pi.hProcess, 15000);
    CHECK(wait == WAIT_OBJECT_0);
    if (wait != WAIT_OBJECT_0) {
        TerminateProcess(pi.hProcess, 1);
        WaitForSingleObject(pi.hProcess, 2000);
    }
    CHECK(GetExitCodeProcess(pi.hProcess, &code) && code == 0x40f1);
    if (code != 0x40f1) printf("child exit=%lu\n", code);
    CHECK(CloseHandle(pi.hThread));
    CHECK(CloseHandle(pi.hProcess));
}

int main(int argc, char **argv) {
    if (argc > 1) {
        if (strcmp(argv[1], "--worker")) return 2;
        ExitProcess(worker());
    }
    WCHAR src[1024], base[512], bin[640], work[640], name[64], dst[768], path[1024];
    DWORD n = GetModuleFileNameW(NULL, src, 1024);
    if (!n || n >= 1024) return 2;
    n = GetCurrentDirectoryW(512, base);
    if (!n || n >= 512) return 2;
    DWORD pid = GetCurrentProcessId();
    // A root working directory already ends in a separator. Do not inject
    // an extra one into the literal R40_WORK environment value.
    const WCHAR *sep = base[n - 1] == L'\\' ? L"" : L"\\";
    swprintf_s(bin, 640, L"%ls%lsr40 bin %lu", base, sep, pid);
    swprintf_s(work, 640, L"%ls%lsr40 work %lu", base, sep, pid);
    swprintf_s(name, 64, L"r40worker_%lu", pid);
    swprintf_s(dst, 768, L"%ls\\%ls.exe", bin, name);
    CHECK(SetEnvironmentVariableW(L"R40_OUTER", L"parent"));
    if (failures) return 3;
    CHECK(CreateDirectoryW(bin, NULL));
    if (failures) return 3;
    CHECK(CreateDirectoryW(work, NULL));
    if (!failures) {
        CHECK(CopyFileW(src, dst, TRUE));
        if (!failures) {
            CHECK(SetEnvironmentVariableW(L"PATH", bin));
            launch(name, work, 0, 0);
            launch(name, work, DETACHED_PROCESS | CREATE_NEW_CONSOLE, ERROR_INVALID_PARAMETER);
            launch(name, work, CREATE_SEPARATE_WOW_VDM | CREATE_SHARED_WOW_VDM, ERROR_INVALID_PARAMETER);
            launch(name, work, CREATE_NEW_PROCESS_GROUP | CREATE_NO_WINDOW, 0);
            launch(name, work, EXTENDED_STARTUPINFO_PRESENT, ERROR_INVALID_PARAMETER);
            launch(name, work, EXTENDED_STARTUPINFO_PRESENT, 0);
            launch(name, dst, 0, ERROR_DIRECTORY);
            swprintf_s(path, 1024, L".;;\"%ls\";.", bin);
            CHECK(SetEnvironmentVariableW(L"PATH", path));
            launch(name, work, 0, ERROR_FILE_NOT_FOUND);
            launch(name, work, DETACHED_PROCESS | CREATE_NEW_CONSOLE, ERROR_INVALID_PARAMETER);
            CHECK(DeleteFileW(dst));
        }
        CHECK(RemoveDirectoryW(work));
    }
    CHECK(RemoveDirectoryW(bin));
    printf("r40_proc checks=%d failures=%d\n", checks, failures);
    return failures != 0;
}

