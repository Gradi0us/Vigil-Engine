// Independent Win32 registry comparison. Only a fresh volatile HKCU leaf is used.
// No machine keys, game settings, environment values or identifiers are logged.
#define WIN32_LEAN_AND_MEAN
#define _WIN32_WINNT 0x0601
#include <windows.h>
#include <stdio.h>
#include <string.h>
#ifndef RRF_SUBKEY_WOW6432KEY
#define RRF_SUBKEY_WOW6432KEY 0x20000u
#define RRF_SUBKEY_WOW6464KEY 0x10000u
#endif

static unsigned checks, failures;
#define CHECK(expr) do { ++checks; if (!(expr)) { ++failures; printf("FAIL line=%d\n", __LINE__); } } while (0)

static int cleared(const BYTE *b, DWORD n) {
    for (DWORD i = 0; i < n; ++i) if (b[i]) return 0;
    return b[n] == 0x55;
}

static void query_values(HKEY k, int wide) {
    BYTE b[32]; DWORD unit = wide ? 2 : 1, n = 0, t = 999, reserved = 0;
    const void *text = wide ? (const void *)L"Test" : (const void *)"Test";
#define QUERY(name, res, out, sz) (wide ? RegQueryValueExW(k,L##name,res,&t,out,sz) : RegQueryValueExA(k,name,res,&t,out,sz))
    CHECK(QUERY("tEXT",NULL,NULL,&n) == ERROR_SUCCESS && t == REG_SZ && n == 5*unit);
    for (DWORD cap = 0; cap <= 6*unit; cap++) {
        n = cap;
        t = 999;
        memset(b,0x55,sizeof b);
        LONG rc = QUERY("Text",NULL,b,&n);
        CHECK(rc == (cap < 5*unit ? ERROR_MORE_DATA : ERROR_SUCCESS));
        CHECK(t == REG_SZ && n == 5*unit && b[cap] == 0x55);
        if (!rc) CHECK(!memcmp(b,text,5*unit));
    }
    t = 999; n = 12;
    CHECK(QUERY("Missing",NULL,b,&n) == ERROR_FILE_NOT_FOUND && t == REG_NONE);
    CHECK(QUERY("Text",&reserved,b,&n) == ERROR_INVALID_PARAMETER);
    CHECK(QUERY("Missing",NULL,b,NULL) == ERROR_INVALID_PARAMETER);
    CHECK(QUERY("Text",NULL,NULL,NULL) == ERROR_SUCCESS && t == REG_SZ);
    // A raw non-terminated value reports its stored byte count even if an
    // additional NUL can be supplied in spare space.
    for (DWORD spare = 0; spare <= unit; ++spare) {
        n = 4*unit + spare;
        memset(b,0x55,sizeof b);
        CHECK(QUERY("NoEnd",NULL,b,&n) == ERROR_SUCCESS && t == REG_SZ && n == 4*unit);
        CHECK(!memcmp(b,text,4*unit));
        CHECK(spare == unit ? cleared(b+4*unit,unit) : b[4*unit] == 0x55);
    }
#undef QUERY

#define GET(name, fl, out) (wide ? RegGetValueW(k,NULL,L##name,fl,&t,out,&n) : RegGetValueA(k,NULL,name,fl,&t,out,&n))
    n = 0;
    CHECK(GET("Text",RRF_RT_REG_SZ,NULL) == ERROR_SUCCESS && t == REG_SZ && n == 6*unit);
    n = 5*unit;
    CHECK(GET("Text",RRF_RT_REG_SZ,b) == ERROR_SUCCESS && n == 5*unit && !memcmp(b,text,n));
    n = sizeof b;
    CHECK(GET("NoEnd",RRF_RT_REG_SZ,b) == ERROR_SUCCESS && n == 5*unit && !memcmp(b,text,n));
    n = 3; memset(b,0x55,sizeof b);
    CHECK(GET("Text",RRF_RT_REG_SZ | RRF_ZEROONFAILURE,b) == ERROR_MORE_DATA);
    CHECK(n == 6*unit && t == REG_SZ && cleared(b,3));
    n = 15; memset(b,0x55,sizeof b);
    CHECK(GET("Text",RRF_RT_REG_DWORD | RRF_ZEROONFAILURE,b) == ERROR_UNSUPPORTED_TYPE);
    CHECK(n == 5*unit && t == REG_SZ && cleared(b,15));
    n = 11; memset(b,0x55,sizeof b);
    CHECK(GET("Missing",RRF_RT_ANY | RRF_ZEROONFAILURE,b) == ERROR_FILE_NOT_FOUND);
    CHECK(t == REG_NONE && cleared(b,11));
    n = 12; memset(b,0x55,sizeof b);
    CHECK(GET("Text",RRF_RT_ANY | RRF_SUBKEY_WOW6432KEY | RRF_SUBKEY_WOW6464KEY | RRF_ZEROONFAILURE,b) == ERROR_INVALID_PARAMETER);
    CHECK(cleared(b,12));
    CHECK(GET("Text",0,b) == ERROR_INVALID_PARAMETER);
    n = sizeof b;
    CHECK(GET("Literal",RRF_RT_REG_EXPAND_SZ | RRF_NOEXPAND,b) == ERROR_SUCCESS && t == REG_EXPAND_SZ && n == 5*unit && !memcmp(b,text,n));
    n = sizeof b;
    CHECK(GET("Literal",RRF_RT_REG_SZ,b) == ERROR_SUCCESS && t == REG_SZ && n == 5*unit && !memcmp(b,text,n));
    n = sizeof b;
    CHECK(GET("Literal",RRF_RT_REG_EXPAND_SZ,b) == ERROR_UNSUPPORTED_TYPE && t == REG_SZ && n == 5*unit);
#undef GET
}

int main(void) {
    char path[96]; HKEY k = NULL; DWORD disp = 0;
    snprintf(path,sizeof path,"Software\\VigilQA_gsreg_%lu_%lu",GetCurrentProcessId(),GetTickCount());
    LONG rc = RegCreateKeyExA(HKEY_CURRENT_USER,path,0,NULL,REG_OPTION_VOLATILE,KEY_READ|KEY_WRITE,NULL,&k,&disp);
    if (rc || disp != REG_CREATED_NEW_KEY) {
        if (!rc) RegCloseKey(k);
        printf("FAIL setup status=%ld\n",rc);
        return 2;
    }
    CHECK(!RegSetValueExA(k,"Text",0,REG_SZ,(const BYTE *)"Test",5));
    CHECK(!RegSetValueExW(k,L"NoEnd",0,REG_SZ,(const BYTE *)L"TestX",8));
    CHECK(!RegSetValueExW(k,L"Literal",0,REG_EXPAND_SZ,(const BYTE *)L"Test",10));
    const DWORD marker = 0x01234567;
    CHECK(!RegSetValueExA(k,"Number",0,REG_DWORD,(const BYTE *)&marker,sizeof marker));
    query_values(k,0); query_values(k,1);
    // Regular HKCU\Software leaves are shared across both WOW64 views.
    const REGSAM views[] = { 0, KEY_WOW64_32KEY, KEY_WOW64_64KEY };
    for (unsigned i = 0; i < sizeof views/sizeof *views; ++i) {
        HKEY r = NULL;
        CHECK(!RegOpenKeyExA(HKEY_CURRENT_USER,path,0,KEY_QUERY_VALUE|views[i],&r));
        if (r) {
            DWORD number = 0, n = sizeof number, t = 0;
            CHECK(!RegQueryValueExA(r,"NUMBER",NULL,&t,(BYTE *)&number,&n));
            CHECK(n == sizeof number && t == REG_DWORD && number == marker);
            CHECK(!RegCloseKey(r));
        }
    }
    CHECK(!RegCloseKey(k));
    CHECK(!RegDeleteKeyA(HKEY_CURRENT_USER,path));
    printf("GSREG checks=%u failed=%u\n",checks,failures);
    return failures ? 1 : 0;
}
