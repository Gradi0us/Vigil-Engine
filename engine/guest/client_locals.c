// Exercise the error contract used by Windows runtime libraries. No game data.
#define WIN32_LEAN_AND_MEAN
#define _WIN32_WINNT 0x0601
#include <windows.h>
#include <stdio.h>

typedef LPVOID (WINAPI *get2_fn)(DWORD);
static unsigned checks, errors;
#define CHECK(x) do { ++checks; if (!(x)) { ++errors; printf("ERR local line=%d\n", __LINE__); } } while (0)
static void exercise(DWORD index, get2_fn get2) {
    for (int full = 0; full < 2; ++full) {
        void *v = full ? &checks : NULL;
        CHECK(TlsSetValue(index, v));
        SetLastError(1234);
        void *a = TlsGetValue(index);
        DWORD last = GetLastError();
        CHECK(a == v && last == ERROR_SUCCESS);
        if (get2) {
            SetLastError(4321);
            a = get2(index);
            last = GetLastError();
            CHECK(a == v && last == 4321);
        }
    }
}
int main(void) {
    get2_fn get2 = (get2_fn)(void *)GetProcAddress(GetModuleHandleW(L"kernel32.dll"), "TlsGetValue2");
    DWORD slots[65];
    for (unsigned i = 0; i < 65; ++i) {
        slots[i] = TlsAlloc();
        if (slots[i] == TLS_OUT_OF_INDEXES) return 2;
    }
    exercise(slots[0],get2);
    exercise(slots[64],get2);
    for (unsigned i = 0; i < 65; ++i) CHECK(TlsFree(slots[i]));
    DWORD k = FlsAlloc(NULL);
    if (k == FLS_OUT_OF_INDEXES) return 3;
    for (int full = 0; full < 2; ++full) {
        void *v = full ? &checks : NULL;
        CHECK(FlsSetValue(k,v));
        SetLastError(1234);
        void *p = FlsGetValue(k);
        DWORD last = GetLastError();
        CHECK(p == v && last == 0);
    }
    CHECK(FlsFree(k));
    printf("QA locals bits=%u get2=%d checks=%u errors=%u\n", (unsigned)(8*sizeof(void *)),!!get2,checks,errors);
    return !!errors;
}
