// cl /utf-8 /std:c11 /W4 /O2 /MT r33_process.c
// A fresh directory ensures there is no shorter executable at a space boundary.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>

static unsigned checks, failures;
#define CHECK(x) do { ++checks; if (!(x)) { DWORD e = GetLastError(); \
    printf("FAIL line=%d error=%lu %s\n", __LINE__, e, #x); ++failures; } } while (0)

#define SUFFIX "  \"two words\"\t\"\"  \"end\\\\\""
#define CHILD "Child Runner.exe"
#define RESULT 0x5233FE12u
enum Mode { UNQUOTED, QUOTED, EMPTY, OMITTED, EXPLICIT, ANSI, COUNT };

static DWORD child(int argc, char **argv) {
    char mode[4], expected[256], program[128], value[32];
    if (GetEnvironmentVariableA("R33_MODE", mode, sizeof mode) != 1) return 10;
    int m = mode[0] - '0';
    DWORD parent;
    DWORD size = GetEnvironmentVariableA("R33_PARENT", value, sizeof value);
    if (!size || size >= sizeof value || sscanf_s(value, "%lu", &parent) != 1) return 11;
    if (m == EXPLICIT) strcpy_s(program, sizeof program, "alias");
    else sprintf_s(program, sizeof program, ".\\r33_%lu\\" CHILD, parent);
    int noargs = m == EMPTY || m == OMITTED;
    sprintf_s(expected, sizeof expected, m == EXPLICIT ? "%s%s" : "\"%s\"%s", program, noargs ? "" : SUFFIX);
    WCHAR wide[256];
    swprintf_s(wide, 256, L"%hs", expected);
    if (strcmp(GetCommandLineA(), expected) || wcscmp(GetCommandLineW(), wide)) {
        printf("FAIL mode=%d cmd=[%s] expected=[%s]\n", m, GetCommandLineA(), expected);
        return 12;
    }
    if (argc != (noargs ? 1 : 4) || strcmp(argv[0], program)) return 13;
    if (!noargs && (strcmp(argv[1], "two words") || *argv[2] || strcmp(argv[3], "end\\"))) return 14;
    if (m == ANSI) {
        WCHAR val[32];
        if (!GetEnvironmentVariableW(L"R33_TEXT", val, 32) || wcscmp(val, L"a=\u03a9 b")) return 15;
        if (GetEnvironmentVariableA("R33_OUTER", value, sizeof value)) return 16;
    } else if (!GetEnvironmentVariableA("R33_OUTER", value, sizeof value) || strcmp(value, "inherited")) return 17;
    return RESULT;
}

static void run_child(int m, DWORD parent, const char *program) {
    WCHAR app[128], buf[256], env[128];
    char mode[] = { (char)('0' + m), 0 };
    CHECK(SetEnvironmentVariableA("R33_MODE", mode));
    swprintf_s(app, 128, L"%hs", program);
    swprintf_s(buf, 256, L"\"%ls\"%hs", app, SUFFIX);
    if (m == UNQUOTED) swprintf_s(buf, 256, L"%ls%hs", app, SUFFIX);
    if (m == EMPTY) buf[0] = 0;
    if (m == EXPLICIT) swprintf_s(buf, 256, L"alias%hs", SUFFIX);
    PROCESS_INFORMATION pi = {0};
    if (m == ANSI) {
        STARTUPINFOA si = { .cb = sizeof(si) };
        char line[256];
        sprintf_s(line, sizeof line, "%s" SUFFIX, program);
        swprintf_s(env, 128, L"R33_MODE=%d%cR33_PARENT=%lu%cR33_TEXT=a=\u03a9 b%c", m, 0, parent, 0, 0);
        CHECK(CreateProcessA(NULL, line, NULL, NULL, FALSE, CREATE_UNICODE_ENVIRONMENT, env, NULL, &si, &pi));
    } else {
        STARTUPINFOW si = { .cb = sizeof(si) };
        CHECK(CreateProcessW(m == UNQUOTED || m == QUOTED ? NULL : app, m == OMITTED ? NULL : buf,
                             NULL, NULL, FALSE, 0, NULL, NULL, &si, &pi));
    }
    if (!pi.hProcess) return;
    CHECK(CloseHandle(pi.hThread));
    DWORD wait = WaitForSingleObject(pi.hProcess, 15000), code = 0;
    CHECK(wait == WAIT_OBJECT_0);
    if (wait != WAIT_OBJECT_0) {
        TerminateProcess(pi.hProcess, 2);
        WaitForSingleObject(pi.hProcess, 2000);
    }
    CHECK(GetExitCodeProcess(pi.hProcess, &code) && code == RESULT);
    if (code != RESULT) printf("FAIL mode=%d code=%08lx\n", m, code);
    CHECK(CloseHandle(pi.hProcess));
}

int main(int argc, char **argv) {
    WCHAR path[1024];
    DWORD n = GetModuleFileNameW(NULL, path, 1024);
    if (!n || n >= 1024) return 2;
    const WCHAR *base = wcsrchr(path, L'\\');
    if (GetEnvironmentVariableA("R33_MODE", NULL, 0)) {
        if (_wcsicmp(base ? base + 1 : path, L"Child Runner.exe")) return 18;
        ExitProcess(child(argc, argv));
    }
    if (!_wcsicmp(base ? base + 1 : path, L"Child Runner.exe")) return 19;

    DWORD pid = GetCurrentProcessId();
    char dir[64], program[128], id[32];
    WCHAR dest[128];
    sprintf_s(id, sizeof id, "%lu", pid);
    sprintf_s(dir, sizeof dir, ".\\r33_%s", id);
    sprintf_s(program, sizeof program, "%s\\" CHILD, dir);
    swprintf_s(dest, 128, L"%hs", program);
    CHECK(SetEnvironmentVariableA("R33_PARENT", id));
    CHECK(SetEnvironmentVariableA("R33_OUTER", "inherited"));
    CHECK(CreateDirectoryA(dir, NULL));
    if (failures) return 3;
    CHECK(CopyFileW(path, dest, TRUE));
    if (!failures) {
        for (int m = 0; m < COUNT; ++m) run_child(m, pid, program);
        CHECK(DeleteFileW(dest));
    }
    CHECK(RemoveDirectoryA(dir));
    printf("r33_process checks=%u failures=%u\n", checks, failures);
    return failures != 0;
}
