#define WIN32_LEAN_AND_MEAN
#define _WIN32_WINNT 0x0601
#define __USE_MINGW_ANSI_STDIO 0
#include <windows.h>
#include <stdio.h>
#include <wchar.h>
#include <string.h>

// Region-independent checks. Never print the user's locale or language list.
static int checks, failed, sample;
#define CHECK(x) do { ++checks; if (!(x)) { ++failed; printf("FAIL gsnls sample=%d line=%d err=%lu\n",sample,__LINE__,GetLastError()); } } while (0)
#define ERR(x,code) do { SetLastError(0); CHECK(!(x) && GetLastError()==(code)); } while (0)
#define N LOCALE_NAME_MAX_LENGTH

static void specific(const WCHAR *lang) {
    WCHAR name[N]={0}, out[N]={0};
    LCID neutral=LocaleNameToLCID(lang,LOCALE_ALLOW_NEUTRAL_NAMES);
    LCID full=LocaleNameToLCID(lang,0);
    DWORD value=0;
    CHECK(neutral && full && neutral!=full);
    CHECK(LCIDToLocaleName(neutral,out,N,LOCALE_ALLOW_NEUTRAL_NAMES)>1 && !wcscmp(out,lang));
    int len=ResolveLocaleName(lang,name,N);
    CHECK(len>1 && len<=N && name[len-1]==0 && wcscmp(name,lang));
    if(len<=1 || len>N) return;
    CHECK(ResolveLocaleName(lang,NULL,0)==len);
    ERR(ResolveLocaleName(lang,out,len-1),ERROR_INSUFFICIENT_BUFFER);
    CHECK(LocaleNameToLCID(name,0)==full);
    CHECK(LCIDToLocaleName(full,out,N,0)==len && !wcscmp(out,name));
    CHECK(LCIDToLocaleName(neutral,out,N,0)==len && !wcscmp(out,name));
    CHECK(ConvertDefaultLocale(neutral)==full);
    CHECK(GetLocaleInfoEx(lang,LOCALE_SNAME,out,N)>0 && !wcscmp(out,lang));
    CHECK(GetLocaleInfoEx(lang,LOCALE_INEUTRAL|LOCALE_RETURN_NUMBER,(LPWSTR)&value,2)==2 && value==1);
    CHECK(GetLocaleInfoEx(name,LOCALE_INEUTRAL|LOCALE_RETURN_NUMBER,(LPWSTR)&value,2)==2 && value==0);
    CHECK(GetLocaleInfoEx(name,LOCALE_ILANGUAGE|LOCALE_RETURN_NUMBER,(LPWSTR)&value,2)==2 && value==full);
    CHECK(GetLocaleInfoW(full,LOCALE_ILANGUAGE|LOCALE_RETURN_NUMBER,NULL,0)==2);
    CHECK(GetLocaleInfoA(full,LOCALE_ILANGUAGE|LOCALE_RETURN_NUMBER,NULL,0)==4);
    ERR(GetLocaleInfoEx(name,LOCALE_ILANGUAGE|LOCALE_RETURN_NUMBER,(LPWSTR)&value,1),ERROR_INSUFFICIENT_BUFFER);
    ERR(GetLocaleInfoEx(name,LOCALE_SNAME|LOCALE_RETURN_NUMBER,(LPWSTR)&value,2),ERROR_INVALID_FLAGS);
    ERR(GetLocaleInfoEx(name,LOCALE_ILANGUAGE|LOCALE_RETURN_NUMBER,(LPWSTR)&value,-1),ERROR_INVALID_PARAMETER);
}

static void pref(DWORD flags) {
    WCHAR list[1024]={0};
    ULONG count=0, len=0;
    CHECK(GetUserPreferredUILanguages(flags,&count,NULL,&len) && len>=2 && len<=1024);
    if(len<2 || len>1024) return;
    ULONG cap=len-1;
    ERR(GetUserPreferredUILanguages(flags,&count,list,&cap),ERROR_INSUFFICIENT_BUFFER);
    CHECK(cap==len);
    memset(list,0x55,sizeof list);
    cap=len;
    CHECK(GetUserPreferredUILanguages(flags,&count,list,&cap) && cap==len && list[len-1]==0 && list[len-2]==0);
    unsigned items=0;
    for(unsigned i=0;i+1<len;i++) if(!list[i]) ++items;
    CHECK(count==items);
}
int main(void) {
    WCHAR buf[N]={0};
    int len=GetUserDefaultLocaleName(buf,N);
    CHECK(len>0 && len<=N && buf[len-1]==0);
    CHECK(IsValidLocaleName(buf));
    CHECK(LocaleNameToLCID(buf,0)==GetUserDefaultLCID());
    CHECK(LocaleNameToLCID(LOCALE_NAME_USER_DEFAULT,0)==GetUserDefaultLCID());
    CHECK(LocaleNameToLCID(LOCALE_NAME_SYSTEM_DEFAULT,0)==GetSystemDefaultLCID());
    CHECK(LocaleNameToLCID(L"",0)==LOCALE_INVARIANT);
    CHECK(LCIDToLocaleName(LOCALE_INVARIANT,buf,N,0)==1 && !buf[0]);
    CHECK(ResolveLocaleName(L"",buf,N)==1 && !buf[0]);
    CHECK(GetLocaleInfoEx(L"",LOCALE_SNAME,buf,N)==1 && !buf[0]);
    CHECK(GetLocaleInfoW(LOCALE_INVARIANT,LOCALE_SNAME,buf,N)==1 && !buf[0]);
    ERR(ResolveLocaleName(L"@@@",buf,N),ERROR_INVALID_PARAMETER);
    CHECK(!IsValidLocaleName(L"!bad-name"));
    ERR(LocaleNameToLCID(L"!bad-name",0),ERROR_INVALID_PARAMETER);
    pref(MUI_LANGUAGE_NAME);
    pref(MUI_LANGUAGE_ID);
    const WCHAR *langs[]={L"en",L"vi",L"ja",L"de",L"fr",L"ko",L"pt",L"es"};
    for(unsigned i=0;i<sizeof langs/sizeof *langs;i++){ sample=i+1; specific(langs[i]); }
    printf("gsnls arch=%u checks=%d failed=%d\n",(unsigned)(8*sizeof(void*)),checks,failed);
    return failed?1:0;
}
