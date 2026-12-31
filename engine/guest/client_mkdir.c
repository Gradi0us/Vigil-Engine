// Standalone Win32 control for CreateDirectoryEx. Works without the CRT.
// MSVC: cl /O2 /GS- /Zl client_mkdir.c kernel32.lib /link /entry:entry /nodefaultlib /subsystem:console
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

enum { BASE, SEED, FILE_SRC, MISSING, CHILD, DEST, EXISTING, THROUGH_FILE, EMPTY, PATHS };
static WCHAR wide[PATHS][MAX_PATH];
static char ansi[PATHS][MAX_PATH];
static DWORD errors, checks;

static void print(const char *s) {
    DWORD bytes, n = 0;
    while (s[n]) ++n;
    WriteFile(GetStdHandle(STD_OUTPUT_HANDLE), s, n, &bytes, NULL);
}
static void number(DWORD n) {
    char buf[12], *p = &buf[11];
    *p = 0;
    do { *--p = (char)('0' + n % 10); n /= 10; } while (n);
    print(p);
}
static WCHAR *append(WCHAR *DEST, const WCHAR *s) {
    while (*s) *DEST++ = *s++;
    *DEST = 0;
    return DEST;
}
static WCHAR *hex(WCHAR *DEST, DWORD value) {
    for (int i = 28; i >= 0; i -= 4) *DEST++ = L"0123456789abcdef"[(value >> i) & 15];
    *DEST = 0;
    return DEST;
}

static void trial(int w, const char *label, int src, int dst, DWORD expected) {
    DWORD before = GetFileAttributesW(wide[dst]);
    SetLastError(0);
    BOOL ok = w ? CreateDirectoryExW(wide[src], wide[dst], NULL)
                : CreateDirectoryExA(ansi[src], ansi[dst], NULL);
    DWORD error = ok ? 0 : GetLastError();
    DWORD after = GetFileAttributesW(wide[dst]);
    int created = before == INVALID_FILE_ATTRIBUTES && after != INVALID_FILE_ATTRIBUTES &&
                  (after & FILE_ATTRIBUTE_DIRECTORY);
    int passed = !!ok == (expected == 0) && error == expected &&
                 (expected ? before == after : created);
    checks++;
    if (!passed) errors++;
    print(w ? "W " : "A "); print(label); print(" error="); number(error);
    print(" created="); number(created); print(" match="); number(passed); print("\r\n");
    if (created && !RemoveDirectoryW(wide[dst])) ExitProcess(105);
}

void entry(void) {
    static const WCHAR *const names[] = {
        L"", L"\\seed", L"\\file", L"\\gone", L"\\gone\\child",
        L"\\DEST", L"\\existing", L"\\file\\child"
    };
    DWORD n = GetTempPathW(MAX_PATH, wide[BASE]);
    if (!n || n > MAX_PATH - 48) ExitProcess(100);
    hex(hex(append(wide[BASE] + n, L"VigilFs-"), GetCurrentProcessId()), GetTickCount());
    for (int i = 1; i < EMPTY; i++) {
        append(append(wide[i], wide[BASE]), names[i]);
        if (!WideCharToMultiByte(CP_ACP, 0, wide[i], -1, ansi[i], MAX_PATH, NULL, NULL))
            ExitProcess(101);
    }
    if (!CreateDirectoryW(wide[BASE], NULL)) ExitProcess(102);
    if (!CreateDirectoryW(wide[SEED], NULL) || !CreateDirectoryW(wide[EXISTING], NULL)) {
        RemoveDirectoryW(wide[SEED]); RemoveDirectoryW(wide[BASE]); ExitProcess(103);
    }
    HANDLE file = CreateFileW(wide[FILE_SRC], GENERIC_WRITE, 0, NULL, CREATE_NEW, 0, NULL);
    if (file == INVALID_HANDLE_VALUE) {
        RemoveDirectoryW(wide[EXISTING]); RemoveDirectoryW(wide[SEED]);
        RemoveDirectoryW(wide[BASE]); ExitProcess(104);
    }
    CloseHandle(file);
    for (int w = 0; w <= 1; ++w) {
        trial(w, "missing-leaf", MISSING, DEST, ERROR_FILE_NOT_FOUND);
        trial(w, "missing-parent", CHILD, DEST, ERROR_PATH_NOT_FOUND);
        trial(w, "file-as-parent", THROUGH_FILE, DEST, ERROR_PATH_NOT_FOUND);
        trial(w, "file-template", FILE_SRC, DEST, ERROR_DIRECTORY);
        trial(w, "empty-template", EMPTY, DEST, ERROR_PATH_NOT_FOUND);
        trial(w, "missing-before-existing", MISSING, EXISTING, ERROR_FILE_NOT_FOUND);
        trial(w, "file-before-existing", FILE_SRC, EXISTING, ERROR_DIRECTORY);
        trial(w, "missing-before-bad-parent", MISSING, CHILD, ERROR_FILE_NOT_FOUND);
        trial(w, "existing-dir", SEED, EXISTING, ERROR_ALREADY_EXISTS);
        trial(w, "existing-file", SEED, FILE_SRC, ERROR_ALREADY_EXISTS);
        trial(w, "same-path", SEED, SEED, ERROR_INVALID_NAME);
        trial(w, "missing-target-parent", SEED, CHILD, ERROR_PATH_NOT_FOUND);
        trial(w, "valid-template", SEED, DEST, ERROR_SUCCESS);
    }
    if (!DeleteFileW(wide[FILE_SRC]) || !RemoveDirectoryW(wide[EXISTING]) ||
        !RemoveDirectoryW(wide[SEED]) || !RemoveDirectoryW(wide[BASE])) ExitProcess(106);
    print("rows="); number(checks); print(" failures="); number(errors); print("\r\n");
    ExitProcess(errors);
}
