// Build both files in the same output directory from an x86 or x64 MSVC prompt.
// cl /std:c11 /MT /W4 /WX /O2 /LD /DR33_DLL r33_loader.c /Fe:r33_fixture.dll /link /MANIFEST:EMBED,ID=2
// cl /std:c11 /MT /W4 /WX /O2 r33_loader.c /Fe:r33_loader.exe
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#ifdef R33_DLL
__declspec(dllexport) DWORD r33_probe = 123;
#else
#include <stdio.h>

static unsigned checks;
#define CHECK(expr) do { ++checks; if (!(expr)) { \
    printf("R33 LOADER FAIL bits=%u line=%d %s error=%lu\n", \
           (unsigned)(8 * sizeof(void *)), __LINE__, #expr, GetLastError()); \
    return 1; \
} } while (0)

static const WCHAR fixture[] = L"r33_fixture.dll";
static const DWORD by_address = GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS;
static const DWORD peek = GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT;

static int mapping(DWORD flags) {
    CHECK(!GetModuleHandleW(fixture));
    HMODULE resource = LoadLibraryExW(fixture, NULL, flags);
    CHECK(resource && ((ULONG_PTR)resource & 3) == ((flags & LOAD_LIBRARY_AS_IMAGE_RESOURCE) ? 2u : 1u));
    HRSRC info = FindResourceW(resource, MAKEINTRESOURCEW(2), MAKEINTRESOURCEW(24));
    CHECK(info && SizeofResource(resource, info) && LockResource(LoadResource(resource, info)));

    HMODULE out = resource;
    SetLastError(0);
    CHECK(!GetModuleHandleA("r33_fixture") && GetLastError() == ERROR_MOD_NOT_FOUND);
    SetLastError(0);
    CHECK(!GetModuleHandleExA(peek | by_address, (LPCSTR)resource, &out) &&
          GetLastError() == ERROR_MOD_NOT_FOUND && !out);
    out = resource;
    SetLastError(0);
    CHECK(!GetModuleHandleExW(by_address, (LPCWSTR)resource, &out) &&
          GetLastError() == ERROR_MOD_NOT_FOUND && !out);
    WCHAR file[MAX_PATH];
    SetLastError(0);
    CHECK(!GetModuleFileNameW(resource, file, ARRAYSIZE(file)) && GetLastError() == ERROR_MOD_NOT_FOUND);
    SetLastError(0);
    CHECK(!GetProcAddress(resource, "r33_probe") && GetLastError() == ERROR_MOD_NOT_FOUND);

    // A separate executable mapping can coexist with the resource handle.
    HMODULE image = LoadLibraryW(fixture);
    CHECK(image && image != resource && GetModuleHandleW(fixture) == image);
    CHECK(GetProcAddress(image, "r33_probe"));
    HMODULE again = LoadLibraryExW(fixture, NULL, flags);
    CHECK(again == image);
    CHECK(FreeLibrary(image) && GetModuleHandleW(fixture) == again);
    CHECK(FreeLibrary(again) && !GetModuleHandleW(fixture));
    CHECK(FindResourceW(resource, MAKEINTRESOURCEW(2), MAKEINTRESOURCEW(24)) == info);
    CHECK(FreeLibrary(resource));
    return 0;
}

static int references(void) {
    HMODULE image = LoadLibraryA("r33_fixture.dll"), out = NULL;
    CHECK(image && GetModuleHandleA("R33_FiXtUrE") == image);
    CHECK(GetModuleHandleW(L"r33_fixture.dll..") == image);
    SetLastError(0);
    CHECK(!GetModuleHandleW(L"r33_fixture.") && GetLastError() == ERROR_MOD_NOT_FOUND);
    WCHAR path[1024];
    DWORD n = GetModuleFileNameW(image, path, ARRAYSIZE(path));
    CHECK(n > 4 && n < ARRAYSIZE(path));
    CHECK(GetModuleHandleW(path) == image);
    path[n - 4] = 0;
    CHECK(GetModuleHandleExW(peek, path, &out) && out == image);
    FARPROC symbol = GetProcAddress(image, "r33_probe");
    CHECK(symbol && GetModuleHandleExA(by_address, (LPCSTR)(ULONG_PTR)symbol, &out) && out == image);
    HMODULE held = NULL;
    CHECK(GetModuleHandleExW(0, fixture, &held) && held == image);
    CHECK(FreeLibrary(image) && GetModuleHandleW(fixture) == held);
    CHECK(FreeLibrary(out) && GetModuleHandleW(fixture) == held);
    CHECK(FreeLibrary(held) && !GetModuleHandleW(fixture));
    return 0;
}

int main(void) {
    const DWORD flags[] = {
        LOAD_LIBRARY_AS_DATAFILE, LOAD_LIBRARY_AS_IMAGE_RESOURCE, LOAD_LIBRARY_AS_DATAFILE_EXCLUSIVE,
        LOAD_LIBRARY_AS_IMAGE_RESOURCE | LOAD_LIBRARY_AS_DATAFILE,
        LOAD_LIBRARY_AS_IMAGE_RESOURCE | LOAD_LIBRARY_AS_DATAFILE_EXCLUSIVE
    };
    if (references()) return 1;
    for (unsigned i = 0; i < ARRAYSIZE(flags); i++) if (mapping(flags[i])) return 1;
    HMODULE image = LoadLibraryW(fixture), pinned = NULL;
    CHECK(image && GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_PIN, "r33_fixture", &pinned) && pinned == image);
    CHECK(FreeLibrary(image) && FreeLibrary(pinned) && GetModuleHandleW(fixture) == image);
    printf("R33 LOADER OK bits=%u checks=%u\n", (unsigned)(8 * sizeof(void *)), checks);
    return 0;
}
#endif
