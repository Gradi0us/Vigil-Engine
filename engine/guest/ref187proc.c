#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
int main(void){
    DWORD rights[]={SYNCHRONIZE,PROCESS_QUERY_INFORMATION,PROCESS_QUERY_LIMITED_INFORMATION,
                    PROCESS_QUERY_INFORMATION|SYNCHRONIZE,PROCESS_QUERY_LIMITED_INFORMATION|SYNCHRONIZE};
    for(unsigned i=0;i<10;i++){
        HANDLE p=OpenProcess(rights[i/2],i&1,GetCurrentProcessId());
        if(!p)return 2;
        DWORD code=0,flags=0;
        printf("CASE proc187.inherit%u %lu\n",i,GetHandleInformation(p,&flags)?flags:999);
        printf("CASE proc187.exit%u %lu\n",i,GetExitCodeProcess(p,&code)?code:GetLastError());
        printf("CASE proc187.wait%u %lu\n",i,WaitForSingleObject(p,0));
        CloseHandle(p);
    }
    return 0;
}
