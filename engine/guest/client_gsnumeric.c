#define WIN32_LEAN_AND_MEAN
#define _WIN32_WINNT 0x0601
#define __USE_MINGW_ANSI_STDIO 0
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>

// Native Windows reference values, excluding user overrides. Keep leading zeros.
static const DWORD ids[] = {0x74,0x75,0x7d,0x80,0x666,0x999,0x1012,0x1014};
static const struct { const WCHAR *name; LCID lcid; const char *text[8]; } samples[] = {
    { L"en-US",0x409,{"1","1","0","0","1252","437","037","1"} },
    { L"vi-VN",0x42a,{"1","1","0","8","1258","1258","500","1"} },
    { L"de-DE",0x407,{"0","0","0","8","1252","850","20273","1"} },
    { L"ja-JP",0x411,{"1","1","0","0","932","932","20290","1"} },
    { L"ar-SA",0x401,{"0","0","0","0","1256","720","20420","0"} },
    { L"fr-FR",0x40c,{"0","0","0","15","1252","850","20297","1"} },
    { L"",LOCALE_INVARIANT,{"0","0","0","0","1252","437","037","1"} },
    { L"fa-IR",0x429,{"11","0","0","14","1256","720","20420","0"} },
    { L"vi",0x2a,{"1","1","0","8","1258","1258","500","1"} }
};

static unsigned checks, failed;
#define CHECK(x) do { ++checks; if (!(x)) { ++failed; printf("FAIL gsnumeric sample=%u id=%lx line=%d err=%lu\n",i,ids[j],__LINE__,GetLastError()); } } while(0)
#define ERR(x,code) do { SetLastError(0); CHECK(!(x) && GetLastError()==(code)); } while(0)

static void test(unsigned i, unsigned j) {
    const WCHAR *name = samples[i].name;
    const LCID id = samples[i].lcid;
    const char *expected = samples[i].text[j];
    int count = (int)strlen(expected) + 1;
    WCHAR wide[16], w[16];
    char a[16];
    DWORD number = 0, got = ~0UL;
    for (int k=0; k<count; ++k) {
        wide[k] = (WCHAR)expected[k];
        if (k<count-1) number = number*10 + (expected[k]-'0');
    }
    DWORD text = ids[j] | LOCALE_NOUSEROVERRIDE, num = text | LOCALE_RETURN_NUMBER;
    CHECK(GetLocaleInfoEx(name,text,NULL,0)==count);
    CHECK(GetLocaleInfoEx(name,text,w,count)==count && !wcscmp(w,wide));
    memset(w,0xff,sizeof w);
    CHECK(GetLocaleInfoW(id,text,w,count)==count && !wcscmp(w,wide));
    CHECK(GetLocaleInfoEx(name,num,NULL,0)==2);
    CHECK(GetLocaleInfoW(id,num,NULL,0)==2);
    CHECK(GetLocaleInfoEx(name,num,(LPWSTR)&got,2)==2 && got==number);
    got = ~0UL;
    CHECK(GetLocaleInfoW(id,num,(LPWSTR)&got,2)==2 && got==number);
    got = ~0UL;
    if (ids[j] == 0x1012 || ids[j] == 0x1014) {
        CHECK(GetLocaleInfoA(id,text,a,count)==count && !strcmp(a,expected));
        CHECK(GetLocaleInfoA(id,num,NULL,0)==4);
        CHECK(GetLocaleInfoA(id,num,(LPSTR)&got,4)==4 && got==number);
        ERR(GetLocaleInfoA(id,num,(LPSTR)&got,3),ERROR_INSUFFICIENT_BUFFER);
    } else {
        ERR(GetLocaleInfoA(id,text,a,count),ERROR_INVALID_FLAGS);
        ERR(GetLocaleInfoA(id,num,NULL,0),ERROR_INVALID_FLAGS);
        ERR(GetLocaleInfoA(id,num,(LPSTR)&got,4),ERROR_INVALID_FLAGS);
        ERR(GetLocaleInfoA(id,num,(LPSTR)&got,3),ERROR_INVALID_FLAGS);
    }
    ERR(GetLocaleInfoEx(name,num,(LPWSTR)&got,1),ERROR_INSUFFICIENT_BUFFER);
    ERR(GetLocaleInfoW(id,num,(LPWSTR)&got,1),ERROR_INSUFFICIENT_BUFFER);
    ERR(GetLocaleInfoEx(name,text,w,count-1),ERROR_INSUFFICIENT_BUFFER);
}

int main(void) {
    for (unsigned i=0;i<sizeof samples/sizeof *samples;i++)
        for (unsigned j=0;j<sizeof ids/sizeof *ids;j++) test(i,j);
    printf("gsnumeric arch=%u checks=%u failed=%u\n",(unsigned)(sizeof(void*)*8),checks,failed);
    return failed?1:0;
}
