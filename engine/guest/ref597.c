#include <windows.h>
#include <stdio.h>
#define TEST(tag,op) do {SetLastError(555);DWORD r=(DWORD)(op);DWORD e=GetLastError();printf("QA597 %s %lu %lu\n",tag,r,e);}while(0)
int main(void){
 WCHAR b[64]; const WCHAR *key=L"VIGIL_QA597_TEST";
 TEST("missing",GetEnvironmentVariableW(key,b,64));
 TEST("delete",SetEnvironmentVariableW(key,NULL));
 TEST("empty",SetEnvironmentVariableW(key,L""));
 TEST("readEmpty",GetEnvironmentVariableW(key,b,64));
 TEST("set",SetEnvironmentVariableW(key,L"abc"));
 TEST("short",GetEnvironmentVariableW(key,b,2));
 TEST("read",GetEnvironmentVariableW(key,b,64));
 TEST("remove",SetEnvironmentVariableW(key,NULL));
 TEST("blank",GetEnvironmentVariableW(L"",b,64));
 const WCHAR *paths[]={L"C:\\VigilQA597_missing\\file",L"C:\\VigilQA597_missing\\",L"C:\\VigilQA597_missing",L"C:\\Windows\\",L"C:\\Windows",L"C:\\"};
 for(int i=0;i<6;i++){SetLastError(555);HANDLE h=CreateFileW(paths[i],0,7,NULL,OPEN_EXISTING,0,NULL);DWORD e=GetLastError();printf("QA597 path%d %lu\n",i,e);if(h!=INVALID_HANDLE_VALUE)CloseHandle(h);}
 return 0;
}
