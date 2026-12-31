// Build the test DLL and the EXE side by side. No registry or system changes.
#define WIN32_LEAN_AND_MEAN
#define _WIN32_WINNT 0x0a00
#include <windows.h>

#ifdef R36_DLL
__declspec(dllexport) volatile DWORD r36_attached;
BOOL WINAPI DllMain(HINSTANCE mod, DWORD reason, LPVOID reserved) {
    (void)mod;
    (void)reserved;
    if (reason == DLL_PROCESS_ATTACH) ++r36_attached;
    return TRUE;
}
#else
#include <stdio.h>
#include <string.h>
#include <wchar.h>

static unsigned checks, failures;
static const WCHAR plugin[] = L"r36_fixture.dll";
static const DWORD sentinel = 0x555;
static const DWORD app = LOAD_LIBRARY_SEARCH_APPLICATION_DIR;
static const DWORD user = LOAD_LIBRARY_SEARCH_USER_DIRS;
static const DWORD sys = LOAD_LIBRARY_SEARCH_SYSTEM32;

#define CHECK(expr) do { \
    ++checks; \
    if (!(expr)) { \
        ++failures; \
        printf("FAIL line=%d expr=%s error=%lu\n", __LINE__, #expr, GetLastError()); \
    } \
} while (0)

static void directory(void) {
    static const WCHAR path[] = L"C:\\Vigil R36";
    static const char ansi[] = "C:\\Vigil R36";
    const DWORD need = ARRAYSIZE(path);
    CHECK(SetDllDirectoryW(path));
    for (DWORD cap = 0; cap <= need + 1; ++cap) {
        WCHAR wide[ARRAYSIZE(path) + 2];
        char bytes[ARRAYSIZE(path) + 2];
        for (DWORD i = 0; i < ARRAYSIZE(wide); ++i) wide[i] = bytes[i] = '!';
        SetLastError(sentinel);
        DWORD n = GetDllDirectoryW(cap, wide);
        DWORD error = GetLastError();
        CHECK(n == (cap < need ? need : need - 1) && error == ERROR_SUCCESS);
        CHECK(wide[cap] == '!');
        if (cap >= need) CHECK(!wcscmp(wide, path));
        else if (cap) CHECK(wide[0] == 0);

        SetLastError(sentinel);
        n = GetDllDirectoryA(cap, bytes);
        error = GetLastError();
        // Windows 11's ANSI implementation counts one fewer ASCII character.
        CHECK(n == (cap < need ? need : need - 2) && error == sentinel);
        CHECK(bytes[cap] == '!');
        if (cap >= need) CHECK(!strcmp(bytes, ansi));
        else if (cap) CHECK(bytes[0] == 0);
    }
    CHECK(SetDllDirectoryW(NULL));
    WCHAR empty[2] = { '!', '!' };
    SetLastError(sentinel);
    CHECK(!GetDllDirectoryW(1, empty) && !GetLastError() && !empty[0] && empty[1] == '!');
    char a[2] = { '!', '!' };
    SetLastError(sentinel);
    CHECK(!GetDllDirectoryA(1, a) && !GetLastError() && !a[0] && a[1] == '!');
    SetLastError(sentinel);
    DLL_DIRECTORY_COOKIE invalid = AddDllDirectory(L"C:Windows");
    CHECK(!invalid && GetLastError() == ERROR_INVALID_PARAMETER);
    if (invalid) RemoveDllDirectory(invalid);
}

static void probe(DWORD flags, BOOL allowed) {
    const DWORD tag = flags & LOAD_LIBRARY_AS_IMAGE_RESOURCE ? 2 :
        (flags & (LOAD_LIBRARY_AS_DATAFILE | LOAD_LIBRARY_AS_DATAFILE_EXCLUSIVE) ? 1 : 0);
    const unsigned before = failures;
    CHECK(!GetModuleHandleW(plugin));
    SetLastError(sentinel);
    HMODULE h = LoadLibraryExW(plugin, NULL, flags);
    DWORD error = GetLastError();
    CHECK((h != NULL) == allowed);
    if (!allowed) CHECK(error == (DWORD)(tag ? ERROR_FILE_NOT_FOUND : ERROR_MOD_NOT_FOUND));
    if (h) {
        CHECK(((ULONG_PTR)h & 3) == tag);
        if (tag) {
            CHECK(!GetModuleHandleW(plugin));
        } else {
            CHECK(GetModuleHandleW(plugin) == h);
            const volatile DWORD *count = (const volatile DWORD *)(ULONG_PTR)GetProcAddress(h, "r36_attached");
            const DWORD expected = flags & DONT_RESOLVE_DLL_REFERENCES ? 0 : 1;
            CHECK(count && *count == expected);
            HMODULE again = LoadLibraryA("r36_fixture.dll");
            CHECK(again == h && count && *count == expected);
            if (again) CHECK(FreeLibrary(again));
            CHECK(GetModuleHandleW(plugin) == h);
        }
        CHECK(FreeLibrary(h));
    }
    CHECK(!GetModuleHandleW(plugin));
    if (failures != before)
        printf("R36 probe flags=0x%lx expected=%d error=%lu\n", flags, allowed, error);
}

static void family(DWORD dirs, BOOL allow) {
    const DWORD modes[] = { 0, DONT_RESOLVE_DLL_REFERENCES, LOAD_LIBRARY_AS_DATAFILE,
        LOAD_LIBRARY_AS_IMAGE_RESOURCE, LOAD_LIBRARY_AS_DATAFILE_EXCLUSIVE };
    for (unsigned i = 0; i < ARRAYSIZE(modes); ++i) probe(dirs | modes[i], allow);
}

int main(void) {
    WCHAR path[1024];
    DWORD n = GetModuleFileNameW(NULL, path, ARRAYSIZE(path));
    if (!n || n >= ARRAYSIZE(path)) return 2;
    HMODULE self = LoadLibraryExW(path, NULL, LOAD_LIBRARY_AS_IMAGE_RESOURCE);
    CHECK(self && self == GetModuleHandleW(NULL));
    if (self) CHECK(FreeLibrary(self));
    WCHAR *slash = wcsrchr(path, '\\');
    if (!slash) return 3;
    if (slash == path + 2 && path[1] == ':') ++slash;
    *slash = 0;
    directory();
    family(sys, FALSE);
    // Keep the user search list nonempty for the negative control. On some
    // Windows x86 runs an empty list faulted inside LoadLibraryExW itself.
    WCHAR system[1024];
    DWORD len = GetSystemDirectoryW(system, ARRAYSIZE(system));
    if (!len || len >= ARRAYSIZE(system)) return 4;
    DLL_DIRECTORY_COOKIE control = AddDllDirectory(system);
    if (!control) return 5;
    family(user, FALSE);
    family(app, TRUE);
    family(LOAD_LIBRARY_SEARCH_DEFAULT_DIRS, TRUE);
    CHECK(SetDllDirectoryW(path));
    family(user, TRUE);
    CHECK(SetDllDirectoryW(NULL));
    DLL_DIRECTORY_COOKIE cookie = AddDllDirectory(path);
    CHECK(cookie != NULL);
    family(user, TRUE);
    if (cookie) CHECK(RemoveDllDirectory(cookie));
    family(user, FALSE);
    if (!RemoveDllDirectory(control)) return 6;
    // This last operation persists only for this process.
    CHECK(SetDefaultDllDirectories(sys));
    family(0, FALSE);
    family(app, TRUE);
    printf("R36 LOADER bits=%u checks=%u failures=%u\n",
           (unsigned)(8 * sizeof(void *)), checks, failures);
    return failures != 0;
}
#endif
