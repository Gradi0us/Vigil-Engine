// Win32 startup contract. No output includes the host's paths or environment.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <shellapi.h>
#include <stdio.h>
#include <wchar.h>
#include <string.h>

static unsigned checks, failed;
#define CHECK(expr) do { checks++; if (!(expr)) { failed++; printf("FAIL gsenv line=%d err=%lu\n",__LINE__,GetLastError()); } } while(0)

static void args(const WCHAR *s, const WCHAR *a, const WCHAR *b, const WCHAR *c) {
    const WCHAR *expected[3] = {a,b,c};
    int n=-1, total=c ? 3 : b ? 2 : 1;
    WCHAR **v=CommandLineToArgvW(s,&n);
    CHECK(v && n==total);
    if(!v) return;
    for(int i=0;i<total && i<n;i++) {
        if(wcscmp(v[i],expected[i])) printf("argv mismatch test=%u i=%d argc=%d\n",checks,i,n);
        CHECK(!wcscmp(v[i],expected[i]));
    }
    CHECK(!LocalFree(v));
}

static void command(void) {
    WCHAR module[2048], dir[2048], here[2048];
    DWORD n=GetModuleFileNameW(NULL,module,2048);
    CHECK(n && n<2048);
    if(n && n<2048) args(L"",module,NULL,NULL);
    n=GetCurrentDirectoryW(2048,dir);
    CHECK(n && n<2048);
    if(n && n<2048) {
        CHECK(GetCurrentDirectoryW(0,NULL)==n+1);
        CHECK(GetFullPathNameW(L".",2048,here,NULL)==n && !_wcsicmp(here,dir));
    }
    CHECK(GetCommandLineW() && *GetCommandLineW() && GetCommandLineA() && *GetCommandLineA());
    args(L"\"C:\\My App\\test.exe\" -g \"D:\\Game Data\"",L"C:\\My App\\test.exe",L"-g",L"D:\\Game Data");
    args(L"\"C:\\My App\\test.exe\"-g x",L"C:\\My App\\test.exe",L"-g",L"x");
    args(L"  run.exe\t foo",L"",L"run.exe",L"foo");
    args(L"run.exe \"\" \"a b\"",L"run.exe",L"",L"a b");
    args(L"run.exe \"a\"\"b c",L"run.exe",L"a\"b",L"c");
    args(L"run.exe \"\"\"a b",L"run.exe",L"\"a",L"b");
    args(L"run.exe \"abc\\\\\" def",L"run.exe",L"abc\\",L"def");
    args(L"run.exe \"abc\\\" def\"",L"run.exe",L"abc\" def",NULL);
}

#define KEY "VIGIL_TEST_73F4"
#define KEYW L"VIGIL_TEST_73F4"
static void environment(void) {
    char a[128]="sentinel";
    WCHAR w[128]=L"sentinel";
    DWORD n,e;
    CHECK(SetEnvironmentVariableW(KEYW,NULL));
    SetLastError(1234);
    n=GetEnvironmentVariableA(KEY,a,128); e=GetLastError();
    CHECK(n==0 && e==ERROR_ENVVAR_NOT_FOUND);
    CHECK(!strcmp(a,"sentinel"));
    CHECK(SetEnvironmentVariableA(KEY,""));
    SetLastError(1234);
    n=GetEnvironmentVariableA(KEY,a,128); e=GetLastError();
    CHECK(n==0 && e==1234 && !a[0]);
    SetLastError(1234);
    n=GetEnvironmentVariableW(KEYW,w,128); e=GetLastError();
    CHECK(n==0 && e==1234 && !w[0]);
    CHECK(SetEnvironmentVariableW(KEYW,L"abc"));
    CHECK(GetEnvironmentVariableW(KEYW,NULL,0)==4);
    CHECK(GetEnvironmentVariableA(KEY,NULL,0)==4);
    CHECK(GetEnvironmentVariableA("vigil_test_73f4",a,4)==3 && !strcmp(a,"abc"));
    CHECK(GetEnvironmentVariableW(KEYW,w,4)==3 && !wcscmp(w,L"abc"));
    CHECK(SetEnvironmentVariableW(KEYW L"0",L"zero"));
    CHECK(SetEnvironmentVariableW(KEYW L"12",L"one"));
    WCHAR *snapshot=GetEnvironmentStringsW();
    CHECK(snapshot);
    CHECK(SetEnvironmentVariableW(KEYW,L"new"));
    if(snapshot) {
        unsigned order=0;
        for(WCHAR *p=snapshot;*p;p+=wcslen(p)+1) {
            if(!wcscmp(p,KEYW L"=abc")) order=order*10+1;
            if(!wcscmp(p,KEYW L"0=zero")) order=order*10+2;
            if(!wcscmp(p,KEYW L"12=one")) order=order*10+3;
        }
        CHECK(order==123);
        CHECK(FreeEnvironmentStringsW(snapshot));
    }
    n=ExpandEnvironmentStringsW(L"%VIGIL_TEST_73F4_MISSING%VIGIL_TEST_73F4%",w,128);
    CHECK(n==wcslen(L"%VIGIL_TEST_73F4_MISSINGnew")+1 && !wcscmp(w,L"%VIGIL_TEST_73F4_MISSINGnew"));
    n=ExpandEnvironmentStringsW(L"%%VIGIL_TEST_73F4%",w,128);
    CHECK(n==5 && !wcscmp(w,L"%new"));
    n=ExpandEnvironmentStringsW(L"%VIGIL_TEST_73F4_MISSING%%VIGIL_TEST_73F4%",w,128);
    CHECK(n==wcslen(L"%VIGIL_TEST_73F4_MISSING%new")+1 && !wcscmp(w,L"%VIGIL_TEST_73F4_MISSING%new"));
    CHECK(SetEnvironmentVariableW(KEYW,NULL));
    CHECK(SetEnvironmentVariableW(KEYW L"0",NULL));
    CHECK(SetEnvironmentVariableW(KEYW L"12",NULL));
}

int main(void) {
    command();
    environment();
    printf("gsenv bits=%u checks=%u failed=%u\n",(unsigned)(8*sizeof(void*)),checks,failed);
    return failed!=0;
}

