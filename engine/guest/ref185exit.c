#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>

static const DWORD codes[] = {0, 1, 0x901, 0xc0000005, 0xffffffff, STILL_ACTIVE};

int main(int argc, char **argv) {
    if (argc==2) {
        unsigned n=(unsigned)atoi(argv[1]);
        if (n>=sizeof(codes)/sizeof(codes[0])) return 2;
        ExitProcess(codes[n]);
    }
    WCHAR path[MAX_PATH], line[MAX_PATH+20];
    DWORD n=GetModuleFileNameW(NULL,path,MAX_PATH);
    if (!n || n>=MAX_PATH) return 3;
    for (unsigned i=0; i<sizeof(codes)/sizeof(codes[0]); i++) {
        STARTUPINFOW si={sizeof(si)};
        PROCESS_INFORMATION pi={0};
        if (swprintf_s(line,MAX_PATH+20,L"\"%ls\" %u",path,i)<0) return 4;
        if (!CreateProcessW(path,line,NULL,NULL,FALSE,0,NULL,NULL,&si,&pi)) return 5;
        CloseHandle(pi.hThread);
        DWORD wait=WaitForSingleObject(pi.hProcess,8000), code=0;
        SetLastError(0x1234);
        BOOL read=GetExitCodeProcess(pi.hProcess,&code);
        DWORD observed=GetLastError();
        CloseHandle(pi.hProcess);
        if (!read || wait!=WAIT_OBJECT_0) return 6;
        printf("CASE exit.code%u %08lx\n",i,code);
        printf("CASE exit.last%u %08lx\n",i,observed);
    }
    const DWORD rights[]={SYNCHRONIZE,PROCESS_QUERY_INFORMATION,PROCESS_QUERY_LIMITED_INFORMATION};
    for (unsigned i=0;i<3;i++) {
        HANDLE h=OpenProcess(rights[i],FALSE,GetCurrentProcessId());
        if (!h) return 7;
        DWORD code=0;
        BOOL ok=GetExitCodeProcess(h,&code);
        DWORD err=ok?0:GetLastError();
        CloseHandle(h);
        printf("CASE exit.rights%u %lu-%lu\n",i,err,code);
    }
    return 0;
}
