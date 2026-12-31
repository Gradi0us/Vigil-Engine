// x64 loader fixtures and probe. Build with tools/build_r40_load.cmd.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#ifdef R40_DLL
// The plain fixture uses a direct entry point, the TLS fixture uses CRT startup.
// Exporting a pointer gives both DLLs relocation data even in optimized builds.
__declspec(dllexport) volatile DWORD counts[4];
__declspec(dllexport) volatile DWORD *counter_base = counts;
#ifdef R40_TLS
static __declspec(thread) volatile DWORD per_thread = 7;
#endif

BOOL WINAPI DllMain(HINSTANCE module, DWORD reason, LPVOID reserved) {
    (void)module;
    (void)reserved;
#ifdef R40_TLS
    if (reason == DLL_THREAD_ATTACH && per_thread++ != 7) return TRUE;
#endif
    if (reason < ARRAYSIZE(counts)) ++counts[reason];
    return TRUE;
}
#else
#include <stdio.h>
typedef LONG (NTAPI *DisableFn)(HMODULE);
static DisableFn native_disable;
static unsigned checks, failures;
#define CHECK(expr) do { \
    ++checks; \
    if (!(expr)) { \
        ++failures; \
        printf("R40 LOAD FAIL line=%d expr=%s err=%lu\n", __LINE__, #expr, GetLastError()); \
    } \
} while (0)

static void disable(HMODULE h, BOOL valid) {
    const DWORD sentinel = 0x5555;
    SetLastError(sentinel);
    BOOL ok = DisableThreadLibraryCalls(h);
    DWORD error = GetLastError();
    CHECK(!!ok == valid);
    CHECK(error == (valid ? sentinel : ERROR_MOD_NOT_FOUND));
    SetLastError(sentinel);
    LONG status = native_disable(h);
    error = GetLastError();
    CHECK((DWORD)status == (valid ? 0 : 0xc0000135u));
    CHECK(error == sentinel);
}

static DWORD WINAPI worker(void *ignored) {
    (void)ignored;
    return 0;
}

static void thread_counts(const volatile DWORD *p, DWORD expected) {
    HANDLE thread = CreateThread(NULL, 0, worker, NULL, 0, NULL);
    CHECK(thread != NULL);
    if (!thread) return;
    if (WaitForSingleObject(thread, 10000) != WAIT_OBJECT_0) ExitProcess(3);
    CHECK(CloseHandle(thread));
    CHECK(p[DLL_PROCESS_ATTACH] == 1);
    CHECK(p[DLL_THREAD_ATTACH] == expected);
    CHECK(p[DLL_THREAD_DETACH] == expected);
}

static void fixture(const WCHAR *name, BOOL has_tls) {
    HMODULE mod = LoadLibraryW(name);
    CHECK(mod != NULL);
    if (!mod) return;
    const volatile DWORD *p = (const volatile DWORD *)(ULONG_PTR)GetProcAddress(mod, "counts");
    CHECK(p != NULL);
    if (p) {
        disable((HMODULE)((ULONG_PTR)mod + 1), FALSE);
        thread_counts(p, 1);
        disable(mod, TRUE);
        thread_counts(p, has_tls ? 2 : 1);
        disable(mod, TRUE);
        thread_counts(p, has_tls ? 3 : 1);
        printf("R40 LOAD tls=%d attach=%lu detach=%lu\n", has_tls, p[2], p[3]);
    }
    CHECK(FreeLibrary(mod));
    disable(mod, FALSE);
}

int main(void) {
    native_disable = (DisableFn)(ULONG_PTR)GetProcAddress(GetModuleHandleW(L"ntdll.dll"),
                                                         "LdrDisableThreadCalloutsForDll");
    if (!native_disable) return 2;
    disable(NULL, FALSE);
    const DWORD flags[] = { LOAD_LIBRARY_AS_DATAFILE, LOAD_LIBRARY_AS_IMAGE_RESOURCE,
                            DONT_RESOLVE_DLL_REFERENCES };
    for (unsigned i = 0; i < ARRAYSIZE(flags); ++i) {
        HMODULE h = LoadLibraryExW(L"r40_tls.dll", NULL, flags[i]);
        CHECK(h != NULL);
        if (h) {
            disable(h, flags[i] == DONT_RESOLVE_DLL_REFERENCES);
            CHECK(FreeLibrary(h));
        }
    }
    fixture(L"r40_plain.dll", FALSE);
    fixture(L"r40_tls.dll", TRUE);
    printf("R40 LOAD bits=%u checks=%u failures=%u\n", (unsigned)(8 * sizeof(void *)), checks, failures);
    return failures != 0;
}
#endif
