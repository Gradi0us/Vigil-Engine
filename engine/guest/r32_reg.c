// Compare the A/W registry enumeration contracts on Windows and Vigil.
// Only the volatile leaf created by this invocation is modified or removed.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <string.h>

static unsigned checks, failed;
#define CHECK(expr) do { ++checks; if (!(expr)) { ++failed; printf("FAIL line=%d check=%u\n", __LINE__, checks); } } while (0)

static void enumerate(HKEY k, int wide, DWORD kind, const BYTE *raw, DWORD stored) {
    DWORD count = 0, longest = 0, largest = 0;
    LONG rc = wide ? RegQueryInfoKeyW(k,NULL,NULL,NULL,NULL,NULL,NULL,&count,&longest,&largest,NULL,NULL)
                   : RegQueryInfoKeyA(k,NULL,NULL,NULL,NULL,NULL,NULL,&count,&longest,&largest,NULL,NULL);
    CHECK(!rc && count == 1 && longest == 4 && largest == sizeof L"Exe");
    DWORD need = kind == REG_SZ && !wide ? stored / 2 : stored;
    const void *expected = kind == REG_SZ && !wide ? (const void *)"Exe" : raw;
    const void *label = wide ? (const void *)L"Path" : (const void *)"Path";
    DWORD unit = wide ? 2 : 1;
    WCHAR name[8];
    BYTE data[16];
    DWORD chars, type, size, reserved = 0;
#define ENUM(index,res,out,cb) (wide ? RegEnumValueW(k,index,name,&chars,res,&type,out,cb) \
                                     : RegEnumValueA(k,index,(char *)name,&chars,res,&type,out,cb))
    for (DWORD nc = 0; nc <= 6; ++nc) {
        for (DWORD cap = 0; cap <= need + 2; ++cap) {
            // The final case queries the byte count without a data buffer.
            BYTE *out = cap == need + 2 ? NULL : data;
            chars = nc;
            size = cap;
            type = 999;
            memset(name, 0x55, sizeof name);
            memset(data, 0x55, sizeof data);
            rc = ENUM(0,NULL,out,&size);
            int fits = !out || cap >= need;
            CHECK(rc == (nc > 4 && fits ? ERROR_SUCCESS : ERROR_MORE_DATA));
            CHECK(type == kind && size == need);
            CHECK(((BYTE *)name)[nc * unit] == 0x55 && data[cap] == 0x55);
            if (nc > 4 && (fits || wide)) {
                CHECK(chars == 4 && !memcmp(name,label,5*unit));
            } else {
                CHECK(chars == nc);
                if (!wide && nc == 4 && fits) CHECK(!memcmp(name,"Pat",4));
                else CHECK(name[0] == 0x5555);
            }
            if (out && fits && (nc > 4 || (!wide && nc == 4))) CHECK(!memcmp(data,expected,need));
            else CHECK(data[0] == 0x55);
        }
    }
    chars = 8;
    size = sizeof data;
    type = 999;
    CHECK(ENUM(0,&reserved,data,&size) == ERROR_INVALID_PARAMETER);
    CHECK(ENUM(0,NULL,data,NULL) == ERROR_INVALID_PARAMETER);
    CHECK(ENUM(1,NULL,data,&size) == ERROR_NO_MORE_ITEMS);
    CHECK(type == (wide ? REG_NONE : 999) && size == sizeof data && chars == 8);
    CHECK(ENUM(0,NULL,NULL,NULL) == ERROR_SUCCESS && type == kind && chars == 4);
#undef ENUM
}

int main(void) {
    char path[96];
    HKEY k = NULL;
    DWORD disp = 0;
    snprintf(path,sizeof path,"Software\\VigilR32Reg_%lu_%lu",GetCurrentProcessId(),GetTickCount());
    LONG rc = RegCreateKeyExA(HKEY_CURRENT_USER,path,0,NULL,REG_OPTION_VOLATILE,
                              KEY_READ|KEY_WRITE,NULL,&k,&disp);
    if (rc || disp != REG_CREATED_NEW_KEY) {
        if (!rc) RegCloseKey(k);
        printf("FAIL setup status=%ld\n",rc);
        return 2;
    }
    const WCHAR text[] = L"Exe";
    // A shorter replacement preserves the original allocation hint.
    const BYTE bytes[] = {0x91,0,0x73};
    CHECK(!RegSetValueExW(k,L"Path",0,REG_SZ,(const BYTE *)text,sizeof text));
    for (int w = 0; w <= 1; ++w) enumerate(k,w,REG_SZ,(const BYTE *)text,sizeof text);
    CHECK(!RegSetValueExA(k,"Path",0,REG_BINARY,bytes,sizeof bytes));
    for (int w = 0; w <= 1; ++w) enumerate(k,w,REG_BINARY,bytes,sizeof bytes);
    DWORD max_bytes = 999;
    CHECK(!RegDeleteValueA(k,"Path"));
    CHECK(!RegQueryInfoKeyA(k,NULL,NULL,NULL,NULL,NULL,NULL,NULL,NULL,&max_bytes,NULL,NULL) && !max_bytes);
    CHECK(!RegCloseKey(k));
    CHECK(!RegDeleteKeyA(HKEY_CURRENT_USER,path));
    printf("R32REG checks=%u failed=%u\n",checks,failed);
    return failed ? 1 : 0;
}
