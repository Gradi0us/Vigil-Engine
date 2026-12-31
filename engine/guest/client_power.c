// Validate caller-sized powrprof reads on Windows and Vigil. The desktop
// may have independent AC and DC values. Android exposes one display timer.
#define _WIN32_WINNT 0x0602
#include <windows.h>
#include <powrprof.h>
#include <stdio.h>
typedef DWORD (WINAPI *Raw)(HKEY,const GUID*,const GUID*,const GUID*,PULONG,LPBYTE,LPDWORD);
typedef DWORD (WINAPI *Index)(HKEY,const GUID*,const GUID*,const GUID*,LPDWORD);
static int errors,checks;
#define CHECK(x) do { ++checks; if (!(x)) { ++errors; printf("ERR line=%d\n",__LINE__); } } while(0)
int main(void) {
    const GUID display={0x7516b95f,0xf776,0x4464,{0x8c,0x53,0x06,0x16,0x7f,0x40,0xcc,0x99}};
    const GUID idle={0x3c0bc021,0xc8a8,0x4e07,{0xa9,0x73,0x6b,0x14,0xcb,0xcb,0x2b,0x7e}};
    GUID *active=NULL,bad={0};
    HMODULE m=LoadLibraryW(L"powrprof.dll");
    CHECK(m && !PowerGetActiveScheme(NULL,&active) && active);
    if(!active)return 1;
    for(int dc=0;dc<2;dc++) {
        Raw read=(Raw)GetProcAddress(m,dc?"PowerReadDCValue":"PowerReadACValue");
        Index index=(Index)GetProcAddress(m,dc?"PowerReadDCValueIndex":"PowerReadACValueIndex");
        CHECK(read && index);
        if(!read||!index)continue;
        DWORD n=0,type=0,v[2]={~0u,0x76543210},expected=0;
        CHECK(!index(NULL,active,&display,&idle,&expected));
        CHECK(!read(NULL,active,&display,&idle,&type,NULL,&n) && type==REG_DWORD && n==4);
        for(n=0;n<4;++n){
            DWORD len=n;
            type=0;
            CHECK(read(NULL,active,&display,&idle,&type,(BYTE *)v,&len)==ERROR_MORE_DATA &&
                  len==4 && type==REG_DWORD && v[0]==~0u && v[1]==0x76543210);
        }
        n=sizeof(v);
        CHECK(!read(NULL,active,&display,&idle,NULL,(BYTE *)v,&n) &&
              n==4 && v[0]==expected && v[1]==0x76543210);
        n=4;type=0;
        CHECK(!read(NULL,active,&display,&idle,&type,(BYTE *)v,&n) && n==4 && type==REG_DWORD && v[0]==expected);
        CHECK(read(NULL,active,&display,&bad,&type,(BYTE *)v,&n)==ERROR_FILE_NOT_FOUND);
        CHECK(read(NULL,&bad,&display,&idle,&type,(BYTE *)v,&n)==ERROR_FILE_NOT_FOUND);
        printf("QA display dc=%d idle_seconds=%lu\n",dc,expected);
    }
    LocalFree(active);FreeLibrary(m);
    printf("QA POWER checks=%d errors=%d\n",checks,errors);
    return errors!=0;
}
