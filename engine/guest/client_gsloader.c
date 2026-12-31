// Self-contained Win32 loader probe. Uses only the current EXE and kernel32.
#define _WIN32_WINNT 0x0a00
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>

static int checks, failures;
#define CHECK(x) do { ++checks; if (!(x)) { ++failures; \
    printf("FAIL line=%d err=%lu\n", __LINE__, GetLastError()); } } while (0)

static void test_handles(int wide) {
    const DWORD invalid[] = { 3, 4, 5, 6, 7, 8, 0x40000000 };
    for (unsigned i = 0; i < ARRAYSIZE(invalid); ++i) {
        HMODULE out = (HMODULE)(UINT_PTR)0x1234;
        SetLastError(0);
        BOOL ok = wide ? GetModuleHandleExW(invalid[i], NULL, &out)
                       : GetModuleHandleExA(invalid[i], NULL, &out);
        CHECK(!ok && GetLastError() == ERROR_INVALID_PARAMETER && !out);
    }
    HMODULE m = NULL;
    const DWORD addr = GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                       GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT;
    BOOL ok = wide ? GetModuleHandleExW(addr, (LPCWSTR)&checks, &m)
                   : GetModuleHandleExA(addr, (LPCSTR)&checks, &m);
    CHECK(ok && m == GetModuleHandleW(NULL));
    SetLastError(0);
    ok = wide ? GetModuleHandleExW(addr, (LPCWSTR)(UINT_PTR)1, &m)
              : GetModuleHandleExA(addr, (LPCSTR)(UINT_PTR)1, &m);
    CHECK(!ok && GetLastError() == ERROR_MOD_NOT_FOUND && !m);
}

static void test_load(int wide) {
    HMODULE k = GetModuleHandleW(L"kernel32.dll");
    CHECK(k != NULL);
    const DWORD invalid[] = { 0x42, 0x62, 0x10000, 0x20000, 0x80000000, 0 };
    for (unsigned i = 0; i < ARRAYSIZE(invalid); ++i) {
        HANDLE file = invalid[i] ? NULL : (HANDLE)(UINT_PTR)123;
        SetLastError(0);
        HMODULE m = wide ? LoadLibraryExW(L"kernel32.dll", file, invalid[i])
                         : LoadLibraryExA("kernel32.dll", file, invalid[i]);
        CHECK(!m && GetLastError() == ERROR_INVALID_PARAMETER);
        if (m) FreeLibrary(m);
    }
    const DWORD active[] = { 0, 0x100, 0x900, 0x800, 0x2, 0x20, 0x22, 0x40, 0x60 };
    for (unsigned i = 0; i < ARRAYSIZE(active); ++i) {
        HMODULE m = wide ? LoadLibraryExW(L"kernel32.dll", NULL, active[i])
                         : LoadLibraryExA("kernel32.dll", NULL, active[i]);
        CHECK(m && m == k);
        CHECK(m && FreeLibrary(m));
    }
    SetLastError(0);
    HMODULE m = wide ? LoadLibraryExW(L"missing\\vigil_gsloader_none.dll", NULL, 0x900)
                     : LoadLibraryExA("missing\\vigil_gsloader_none.dll", NULL, 0x900);
    CHECK(!m && GetLastError() == ERROR_INVALID_PARAMETER);
    SetLastError(0);
    m = wide ? LoadLibraryExW(L"vigil_gsloader_none.dll", NULL, 0x800)
             : LoadLibraryExA("vigil_gsloader_none.dll", NULL, 0x800);
    CHECK(!m && GetLastError() == ERROR_MOD_NOT_FOUND);
}

int main(void) {
    for (int w = 0; w < 2; ++w) {
        test_handles(w);
        test_load(w);
    }
#ifdef _WIN64
    // Resource mappings must reuse an already loaded image, even the EXE.
    WCHAR path[1024];
    DWORD len = GetModuleFileNameW(NULL, path, ARRAYSIZE(path));
    CHECK(len > 0 && len < ARRAYSIZE(path));
    if (len && len < ARRAYSIZE(path)) {
        const DWORD flags[] = { 0x2, 0x20, 0x22, 0x40, 0x60 };
        for (unsigned i = 0; i < ARRAYSIZE(flags); ++i) {
            HMODULE m = LoadLibraryExW(path, NULL, flags[i]);
            CHECK(m && m == GetModuleHandleW(NULL));
            CHECK(m && FreeLibrary(m));
        }
    }
#endif
    printf("GSLOADER bits=%u checks=%d failures=%d\n",
           (unsigned)(8 * sizeof(void *)), checks, failures);
    return failures != 0;
}
