/* Standalone Windows reference. Fixed process-local keys, no environment dump. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <string.h>

#define MISS "VIGIL_TEST_R34_ABSENT_D084"
#define EMPTY "VIGIL_TEST_R34_EMPTY_D084"
#define VALUE "VIGIL_TEST_R34_ONE_D084"
#define WIDEN_IMPL(s) L##s
#define WIDEN(s) WIDEN_IMPL(s)
static unsigned failures, calls, stale;

static void measure(int wide, int which, DWORD cap, DWORD seed) {
    static const char *const akey[] = {MISS, EMPTY, VALUE};
    static const WCHAR *const wkey[] = {WIDEN(MISS), WIDEN(EMPTY), WIDEN(VALUE)};
    char a[4] = {'!', '!', '!', '!'};
    WCHAR w[4] = {L'!', L'!', L'!', L'!'};
    DWORD need = (DWORD)which;
    DWORD expected = !which ? 0 : cap < need ? need : need - 1;
    DWORD error = which ? seed : ERROR_ENVVAR_NOT_FOUND;
    SetLastError(seed);
    DWORD ret = wide ? GetEnvironmentVariableW(wkey[which], cap ? w : NULL, cap)
                     : GetEnvironmentVariableA(akey[which], cap ? a : NULL, cap);
    DWORD after = GetLastError();
    int ok = ret == expected && after == error && a[cap] == '!' && w[cap] == L'!';
    if (which && cap >= need) {
        ok &= (wide ? w[need-1] : a[need-1]) == 0;
        if (which == 2) ok &= (wide ? w[0] : a[0]) == 'X';
    }
    if (!which) ok &= a[0] == '!' && w[0] == L'!';
    if (which && !ret && after) ++stale;
    ++calls;
    if (!ok) ++failures;
    printf("%c key=%d cap=%lu seed=%lu ret=%lu last=%lu ok=%d\n",
           wide ? 'W' : 'A', which, cap, seed, ret, after, ok);
}

int main(void) {
    static const DWORD seeds[] = {0, ERROR_ENVVAR_NOT_FOUND, 0x3456u};
    if (!SetEnvironmentVariableA(MISS, NULL) ||
        !SetEnvironmentVariableW(WIDEN(EMPTY), L"") ||
        !SetEnvironmentVariableA(VALUE, "X")) return 2;
    for (int w = 0; w < 2; ++w) {
        for (int k = 0; k < 3; ++k)
            for (DWORD cap = 0; cap <= 2; ++cap)
                for (int j = 0; j < 3; ++j)
                    measure(w, k, cap, seeds[j]);
        /* No runtime/stdio calls between the two reads. */
        char a = '!';
        WCHAR b = L'!';
        SetLastError(0);
        DWORD absent = w ? GetEnvironmentVariableW(WIDEN(MISS), &b, 1)
                         : GetEnvironmentVariableA(MISS, &a, 1);
        DWORD first = GetLastError();
        DWORD empty = w ? GetEnvironmentVariableW(WIDEN(EMPTY), &b, 1)
                        : GetEnvironmentVariableA(EMPTY, &a, 1);
        DWORD second = GetLastError();
        int ok = !absent && first == 203 && !empty && second == first && (w ? b : a) == 0;
        if (!ok) ++failures;
        if (!empty && second) ++stale;
        calls += 2;
        printf("%c pair ret=%lu first=%lu next=%lu last=%lu ok=%d\n",
               w ? 'W' : 'A', absent, first, empty, second, ok);
    }
    printf("r34_env_audit bits=%u calls=%u old_missed=%u errors=%u\n",
           (unsigned)(sizeof(void*)*8), calls, stale, failures);
    return failures != 0;
}
