// Run these x64 MSVC commands from the same output directory, with the source on hand.
// cl /W4 /WX /O2 /MT /LD /DR32_DLL r32_pe.c /Fe:r32_plugin.dll
// cl /W4 /WX /O2 /MT /DR32_EXE r32_pe.c /Fe:r32_helper.exe /link /BASE:0x1C0000000
// cl /W4 /WX /O2 /MT r32_pe.c /Fe:r32_pe.exe
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#if defined(R32_DLL) || defined(R32_EXE)
__declspec(dllexport) volatile DWORD r32_attached = 0;
#ifdef R32_DLL
BOOL WINAPI DllMain(HINSTANCE instance, DWORD reason, LPVOID reserved) {
    (void)instance;
    (void)reserved;
    if (reason == DLL_PROCESS_ATTACH) r32_attached = GetCurrentProcessId();
    return TRUE;
}
#else
int main(void) {
    r32_attached = GetCurrentProcessId();
    return 0;
}
#endif
#else
#include <stdio.h>

#define CHECK(expr) do { if (!(expr)) { \
    printf("R32 PE FAIL line=%d %s error=%lu\n", __LINE__, #expr, GetLastError()); \
    return 1; \
} } while (0)

// Inspect only our own fixtures. A mapped image has an untouched import table.
// Never call an export from an uninitialized module.
static int imports_bound(HMODULE module) {
    const BYTE *base = (const BYTE *)module;
    const IMAGE_DOS_HEADER *dos = (const IMAGE_DOS_HEADER *)base;
    const IMAGE_NT_HEADERS *nt = (const IMAGE_NT_HEADERS *)(base + dos->e_lfanew);
    DWORD rva = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT].VirtualAddress;
    if (!rva) return -1;
    const IMAGE_IMPORT_DESCRIPTOR *d = (const IMAGE_IMPORT_DESCRIPTOR *)(base + rva);
    if (!d->OriginalFirstThunk || !d->FirstThunk) return -1;
    const IMAGE_THUNK_DATA *src = (const IMAGE_THUNK_DATA *)(base + d->OriginalFirstThunk);
    const IMAGE_THUNK_DATA *dst = (const IMAGE_THUNK_DATA *)(base + d->FirstThunk);
    return dst->u1.Function != src->u1.Function;
}

static int check_image(const wchar_t *file, DWORD flags, int ready) {
    CHECK(!GetModuleHandleW(file));
    HMODULE m = LoadLibraryExW(file, NULL, flags);
    CHECK(m && GetModuleHandleW(file) == m);
    const volatile DWORD *attached = (const volatile DWORD *)(ULONG_PTR)GetProcAddress(m, "r32_attached");
    CHECK(attached && *attached == (ready ? GetCurrentProcessId() : 0));
    CHECK(imports_bound(m) == ready);
    SetLastError(0);
    CHECK(!GetProcAddress(m, "r32_absent") && GetLastError() == ERROR_PROC_NOT_FOUND);

    // A second lookup holds the first mapping, even with the opposite flags.
    HMODULE again = LoadLibraryExW(file, NULL, flags ^ DONT_RESOLVE_DLL_REFERENCES);
    CHECK(again == m && imports_bound(m) == ready);
    CHECK(*attached == (ready ? GetCurrentProcessId() : 0));
    CHECK(FreeLibrary(again) && GetModuleHandleW(file) == m);
    CHECK(FreeLibrary(m) && !GetModuleHandleW(file));
    return 0;
}

int main(void) {
    CHECK(!check_image(L"r32_plugin.dll", DONT_RESOLVE_DLL_REFERENCES, 0));
    CHECK(!check_image(L"r32_plugin.dll", 0, 1));
    CHECK(!check_image(L"r32_helper.exe", 0, 0));
    puts("R32 PE OK unresolved DLL, normal DLL, mapped EXE, exports, imports, references");
    return 0;
}
#endif
