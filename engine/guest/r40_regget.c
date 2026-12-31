// Win32 registry numeric filters. Uses a fresh volatile HKCU test key only.
// cl /nologo /O2 /W4 /WX /GS- r40_regget.c /link /entry:entry /subsystem:console /nodefaultlib kernel32.lib advapi32.lib
typedef unsigned long DWORD;
typedef long LONG;
typedef unsigned char BYTE;
typedef unsigned short WCHAR;
typedef void *HKEY;
#define NULL ((void *)0)
#define ARRAYSIZE(a) (sizeof(a) / sizeof((a)[0]))
#define HKEY_CURRENT_USER ((HKEY)(__int64)(LONG)0x80000001u)
#define REG_OPTION_VOLATILE 1
#define REG_CREATED_NEW_KEY 1
#define KEY_QUERY_VALUE 1
#define KEY_SET_VALUE 2
#define STD_OUTPUT_HANDLE ((DWORD)-11)
#define REG_BINARY 3
#define REG_DWORD 4
#define REG_QWORD 11
#define RRF_RT_REG_BINARY 8
#define RRF_RT_REG_DWORD 16
#define RRF_RT_DWORD 24
#define RRF_RT_QWORD 72
#define RRF_ZEROONFAILURE 0x20000000u
#define ERROR_DATATYPE_MISMATCH 1629
#define ERROR_UNSUPPORTED_TYPE 1630
#define ERROR_MORE_DATA 234

#define IMPORT __declspec(dllimport)
IMPORT LONG __stdcall RegCreateKeyExA(HKEY, const char *, DWORD, char *, DWORD, DWORD, void *, HKEY *, DWORD *);
IMPORT LONG __stdcall RegSetValueExA(HKEY, const char *, DWORD, DWORD, const BYTE *, DWORD);
IMPORT LONG __stdcall RegSetValueExW(HKEY, const WCHAR *, DWORD, DWORD, const BYTE *, DWORD);
IMPORT LONG __stdcall RegGetValueA(HKEY, const char *, const char *, DWORD, DWORD *, void *, DWORD *);
IMPORT LONG __stdcall RegGetValueW(HKEY, const WCHAR *, const WCHAR *, DWORD, DWORD *, void *, DWORD *);
IMPORT LONG __stdcall RegCloseKey(HKEY);
IMPORT LONG __stdcall RegDeleteKeyA(HKEY, const char *);
IMPORT DWORD __stdcall GetCurrentProcessId(void);
IMPORT void __stdcall ExitProcess(DWORD);
IMPORT void *__stdcall GetStdHandle(DWORD);
IMPORT int __stdcall WriteFile(void *, const void *, DWORD, DWORD *, void *);

static DWORD failures;
static void report(const char *s) {
    DWORD n = 0, written;
    while (s[n]) ++n;
    WriteFile(GetStdHandle(STD_OUTPUT_HANDLE), s, n, &written, NULL);
}
#define CHECK(test) do { if (!(test)) { if (++failures <= 8) report("FAIL " #test "\r\n"); } } while (0)

static void query(HKEY k, DWORD kind, DWORD size, DWORD mask, LONG expected) {
    static const DWORD caps[] = {0, 2, 12};
    for (unsigned wide = 0; wide < 2; ++wide)
    for (unsigned zero = 0; zero < 2; ++zero)
    for (unsigned i = 0; i < ARRAYSIZE(caps); ++i) {
        BYTE b[13];
        for (unsigned j = 0; j < sizeof b; ++j) b[j] = 0xcc;
        DWORD flags = mask | (zero ? RRF_ZEROONFAILURE : 0);
        DWORD cap = caps[i], n = cap, type = 0xff;
        BYTE *out = cap ? b : NULL;
        LONG rc = wide ? RegGetValueW(k, NULL, L"Setting", flags, &type, out, &n)
                       : RegGetValueA(k, NULL, "Setting", flags, &type, out, &n);
        LONG want = expected ? expected : cap && cap < size ? ERROR_MORE_DATA : 0;
        CHECK(rc == want);
        CHECK(type == kind && n == size);
        for (unsigned j = 0; j < sizeof b; ++j) {
            BYTE byte = 0xcc;
            if (zero && want && j < cap) byte = 0;
            else if (size <= cap && j < size) byte = (BYTE)(j + 1);
            CHECK(b[j] == byte);
        }
    }
}

void entry(void) {
    char path[] = "Software\\Vigil-R40-RegGet-00000000";
    DWORD pid = GetCurrentProcessId(), disp = 0;
    for (unsigned i = 0; i < 8; ++i) path[sizeof path - 2 - i] = "0123456789ABCDEF"[(pid >> (4 * i)) & 15];
    HKEY k = NULL;
    LONG rc = RegCreateKeyExA(HKEY_CURRENT_USER, path, 0, NULL, REG_OPTION_VOLATILE,
                               KEY_QUERY_VALUE | KEY_SET_VALUE, NULL, &k, &disp);
    if (rc || disp != REG_CREATED_NEW_KEY) {
        if (!rc) RegCloseKey(k);
        report("FAIL cannot create isolated registry key\r\n");
        ExitProcess(2);
    }
    static const BYTE data[] = {1,2,3,4,5,6,7,8,9};
    static const DWORD sizes[] = {0,1,4,5,8,9};
    for (unsigned i = 0; i < ARRAYSIZE(sizes); ++i) {
        DWORD size = sizes[i];
        CHECK(!RegSetValueExA(k, "Setting", 0, REG_BINARY, data, size));
        query(k, REG_BINARY, size, RRF_RT_DWORD, size > 4 ? ERROR_DATATYPE_MISMATCH : 0);
        query(k, REG_BINARY, size, RRF_RT_QWORD, size > 8 ? ERROR_DATATYPE_MISMATCH : 0);
        query(k, REG_BINARY, size, RRF_RT_REG_BINARY, 0);
        query(k, REG_BINARY, size, RRF_RT_DWORD | RRF_RT_QWORD, 0);
        query(k, REG_BINARY, size, RRF_RT_REG_DWORD, ERROR_UNSUPPORTED_TYPE);
    }
    // The binary fallback limits do not apply to directly matching registry types.
    CHECK(!RegSetValueExW(k, L"Setting", 0, REG_DWORD, data, 8));
    query(k, REG_DWORD, 8, RRF_RT_DWORD, 0);
    CHECK(!RegSetValueExW(k, L"Setting", 0, REG_QWORD, data, 9));
    query(k, REG_QWORD, 9, RRF_RT_QWORD, 0);
    CHECK(!RegCloseKey(k));
    CHECK(!RegDeleteKeyA(HKEY_CURRENT_USER, path));
    report(failures ? "R40 REGGET failed\r\n" : "R40 REGGET ok 384 queries\r\n");
    ExitProcess(failures ? 1 : 0);
}
