#include <windows.h>
#include <stdio.h>
#define CHECK(expr) do { if(!(expr)) { printf("FAIL line=%d locale=%u id=%x err=%lu\n",__LINE__,i,id,GetLastError()); return 1; } } while(0)
int main(void) {
    const WCHAR *names[]={L"en-US",L"vi-VN",L"zh-CN",L"ja-JP",L"fr-FR",L"fr-CA",L"ar",L"de-CH",L"en-GB",L"ko-KR"};
    for (unsigned i=0;i<sizeof(names)/sizeof(*names);i++) {
        unsigned id=LOCALE_FONTSIGNATURE;
        DWORD sig[8]={0},ansi[8]={0};
        CHECK(GetLocaleInfoEx(names[i],id,NULL,0)==16);
        CHECK(!GetLocaleInfoEx(names[i],id,(LPWSTR)sig,15) && GetLastError()==ERROR_INSUFFICIENT_BUFFER);
        CHECK(GetLocaleInfoEx(names[i],id,(LPWSTR)sig,16)==16);
        CHECK(!GetLocaleInfoEx(names[i],id|LOCALE_RETURN_NUMBER,NULL,0) && GetLastError()==ERROR_INVALID_FLAGS);
        LCID lcid=LocaleNameToLCID(names[i],LOCALE_ALLOW_NEUTRAL_NAMES);
        CHECK(GetLocaleInfoA(lcid,id,(LPSTR)ansi,32)==32);
        CHECK(!memcmp(sig,ansi,32));
        printf("CASE font.%u ",i);
        for(int j=0;j<8;j++)printf("%08lx",sig[j]);
        puts("");
        for (unsigned id=0x52;id<=0x57;id++) {
            DWORD num=99;
            WCHAR text[2]={0};
            DWORD t=LOCALE_NOUSEROVERRIDE|id;
            CHECK(GetLocaleInfoEx(names[i],t,NULL,0)==2);
            CHECK(GetLocaleInfoEx(names[i],t,text,2)==2 && !text[1]);
            CHECK(GetLocaleInfoEx(names[i],t|LOCALE_RETURN_NUMBER,(LPWSTR)&num,2)==2);
            CHECK(text[0]==L'0'+num);
            CHECK(!GetLocaleInfoEx(names[i],t|LOCALE_RETURN_NUMBER,(LPWSTR)&num,1) && GetLastError()==ERROR_INSUFFICIENT_BUFFER);
            printf("CASE currency.%u.%x %lu\n",i,id,num);
        }
    }
    // A GUI application's stdout may be redirected to a pipe by its host.
    HANDLE reader,writer;
    if (!CreatePipe(&reader,&writer,NULL,0)) return 2;
    CONSOLE_SCREEN_BUFFER_INFO info;
    SetLastError(0);
    BOOL ok=GetConsoleScreenBufferInfo(writer,&info);
    DWORD code=GetLastError();
    CloseHandle(reader);
    CloseHandle(writer);
    printf("CASE console.pipe %d-%lu\n",ok,code);
    puts("PASS currency=60");
    return 0;
}
