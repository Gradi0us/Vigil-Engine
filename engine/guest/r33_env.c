/* MSVC x86/x64: cl /nologo /W4 /WX /O2 /MT /std:c11 /utf-8 r33_env.c
 * Process-local fixtures only. Never print inherited values. */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>

#define KEY "VIGIL_R33_ENV_A7C5"
#define WK L"VIGIL_R33_ENV_A7C5"
#define MIX L"vigil_r33_env_a7c5"
#define ALT L"VIGIL_R33_ALT_A7C5"
#define MARK 0x33a7
#define CHECK(x) do { ++checks; if (!(x)) { ++errors; printf("FAIL line=%d %s\n",__LINE__,#x); } } while(0)
static int checks, errors;

static void reads(void) {
    WCHAR w[8];
    char a[8];
    CHECK(SetEnvironmentVariableA(KEY, NULL));
    memset(w, '!', sizeof w);
    SetLastError(MARK);
    CHECK(!GetEnvironmentVariableW(WK, w, 1) && GetLastError() == ERROR_ENVVAR_NOT_FOUND);
    CHECK(w[0] == 0x2121);
    CHECK(SetEnvironmentVariableA(KEY, ""));
    SetLastError(MARK);
    CHECK(GetEnvironmentVariableW(MIX, NULL, 0) == 1 && GetLastError() == MARK);
    CHECK(!GetEnvironmentVariableW(WK, w, 1) && GetLastError() == MARK);
    CHECK(!w[0] && w[1] == 0x2121);
    CHECK(SetEnvironmentVariableW(MIX, L"cat"));
    for (DWORD cap = 0; cap <= 4; cap++) {
        memset(w, '!', sizeof w);
        memset(a, '!', sizeof a);
        SetLastError(MARK);
        CHECK(GetEnvironmentVariableW(WK, w, cap) == (cap < 4 ? 4u : 3u) && GetLastError() == MARK);
        CHECK(GetEnvironmentVariableA(KEY, a, cap) == (cap < 4 ? 4u : 3u) && GetLastError() == MARK);
        CHECK(w[cap] == 0x2121 && a[cap] == '!');
        if (cap < 4) {
            CHECK(w[0] == (cap ? 0 : 0x2121) && w[1] == 0x2121);
            CHECK(a[0] == '!');
        } else CHECK(!memcmp(w, L"cat", sizeof L"cat") && !memcmp(a, "cat", 4));
    }
}

static void expand(void) {
    WCHAR w[16];
    char a[16];
    const WCHAR *src = L"a%" MIX L"%z";
    CHECK(ExpandEnvironmentStringsW(src, NULL, 0) == 6);
    CHECK(ExpandEnvironmentStringsA("a%" KEY "%z", NULL, 0) == 7);
    for (DWORD cap = 1; cap <= 7; cap++) {
        memset(w, '!', sizeof w);
        memset(a, '!', sizeof a);
        SetLastError(MARK);
        CHECK(ExpandEnvironmentStringsW(src, w, cap) == 6 && GetLastError() == MARK);
        CHECK(ExpandEnvironmentStringsA("a%" KEY "%z", a, cap) == (cap < 7 ? 7u : 6u) && GetLastError() == MARK);
        CHECK(w[cap] == 0x2121 && a[cap] == '!');
        if (cap == 1) CHECK(!w[0]);
        else if (cap <= 4) CHECK(w[0] == 'a' && !w[1] && w[2] == 0x2121);
        else if (cap == 5) CHECK(!memcmp(w, L"acat", sizeof L"acat"));
        else CHECK(!memcmp(w, L"acatz", sizeof L"acatz"));
        if (cap < 7) CHECK(!a[0] && a[1] == '!');
        else CHECK(!memcmp(a, "acatz", 6));
    }
    memset(w, '!', sizeof w);
    CHECK(ExpandEnvironmentStringsW(L"abcd", w, 3) == 5);
    CHECK(w[0] == 'a' && w[1] == 'b' && w[2] == 0x2121);
    CHECK(SetEnvironmentVariableW(ALT, L"X"));
    CHECK(ExpandEnvironmentStringsW(L"%" WK L"%xy%" ALT L"%", w, 2) == 7);
    CHECK(w[0] == 'X' && !w[1] && w[2] == 0x2121);
    CHECK(SetEnvironmentVariableW(ALT, NULL));
    CHECK(SetEnvironmentVariableW(WK, L"\xd83c\xdfae"));
    CHECK(ExpandEnvironmentStringsW(src, w, 3) == 5 && w[0] == 'a' && !w[1]);
    CHECK(ExpandEnvironmentStringsW(src, w, 5) == 5 && !memcmp(w, L"a\xd83c\xdfaez", 10));
    CHECK(SetEnvironmentVariableW(WK, NULL));
}

static void long_names(void) {
    static WCHAR key[5001], token[5003];
    WCHAR buf[16];
    for (int i = 0; i < 5000; i++) key[i] = 'V';
    memcpy(key, WK, sizeof WK - sizeof(WCHAR));
    CHECK(SetEnvironmentVariableW(key, L"first"));
    key[4999] = 'A';
    CHECK(SetEnvironmentVariableW(key, L"second"));
    CHECK(GetEnvironmentVariableW(key, buf, 16) == 6 && !memcmp(buf, L"second", sizeof L"second"));
    key[4999] = 'V';
    CHECK(GetEnvironmentVariableW(key, buf, 16) == 5 && !memcmp(buf, L"first", sizeof L"first"));
    token[0] = token[5001] = '%';
    memcpy(token + 1, key, 5000 * sizeof(WCHAR));
    CHECK(ExpandEnvironmentStringsW(token, buf, 16) == 6 && !memcmp(buf, L"first", sizeof L"first"));
    CHECK(SetEnvironmentVariableW(key, NULL));
    key[4999] = 'A';
    CHECK(GetEnvironmentVariableW(key, buf, 16) == 6 && !memcmp(buf, L"second", sizeof L"second"));
    CHECK(SetEnvironmentVariableW(key, NULL));
}

int main(void) {
    reads();
    expand();
    long_names();
    printf("r33_env bits=%d checks=%d errors=%d\n", (int)(8 * sizeof(void *)), checks, errors);
    return errors != 0;
}
