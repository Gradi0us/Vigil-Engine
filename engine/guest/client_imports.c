// AMD64 differential loader test, build with -DCLIENT_IMPORTS_FILE='"probe.h"'.
// A name resolving is not proof that its implementation works. Never call a
// resolved entry point. The generated lists contain only system library names.
#define _WIN32_WINNT 0x0602
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static const struct { const char *dll, *symbols; } deps[] = {
#ifdef CLIENT_IMPORTS_FILE
#include CLIENT_IMPORTS_FILE
#else
    { "kernel32.dll", "GetCurrentProcessId\0LoadLibraryExA\0GetProcAddress\0" },
    { "user32.dll", "GetDesktopWindow\0" },
#endif
};
int main(void) {
    unsigned total = 0, ok = 0, absent = 0, missing = 0;
    SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOOPENFILEERRORBOX);
    HMODULE k32 = GetModuleHandleA("kernel32.dll");
    if (!k32 || GetProcAddress(k32, "VigilProbeNonexistentExport")) return 3;
    for (size_t i = 0; i < sizeof(deps) / sizeof(deps[0]); i++) {
        const char *lib = deps[i].dll;
        HMODULE mod = LoadLibraryExA(lib, NULL, LOAD_LIBRARY_SEARCH_SYSTEM32);
        if (!mod) {
            DWORD e = GetLastError();
            printf("DLL %s %lu\n", lib, (unsigned long)e);
            absent++;
        }
        for (const char *s = deps[i].symbols; *s; s += strlen(s) + 1) {
            total++;
            if (!mod) continue;
            LPCSTR id = *s == '#' ? MAKEINTRESOURCEA((WORD)strtoul(s + 1, NULL, 10)) : s;
            if (GetProcAddress(mod, id)) ok++;
            else {
                DWORD e = GetLastError();
                printf("API %s!%s %lu\n", lib, s, (unsigned long)e);
                missing++;
            }
        }
        if (mod) FreeLibrary(mod);
    }
    printf("QA imports libraries=%u absent=%u symbols=%u found=%u missing=%u blocked=%u\n",
        (unsigned)(sizeof(deps) / sizeof(deps[0])), absent, total, ok, missing, total - ok - missing);
    return ok == total ? 0 : 1;
}
