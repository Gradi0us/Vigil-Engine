// Three-process session: bootstrap -> GUI launcher with a captured stderr
// -> short-lived child. Run in the isolated single-app desktop only.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <string.h>
static void pump(DWORD ms) {
    DWORD now=GetTickCount();
    do {
        MSG msg;
        while (PeekMessageW(&msg,NULL,0,0,PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        Sleep(8);
    } while (GetTickCount()-now<ms);
}
static DWORD run(const WCHAR *arg, HANDLE capture) {
    WCHAR path[1024], command[1100];
    STARTUPINFOW si={.cb=sizeof(si)};
    PROCESS_INFORMATION pi={0};
    if (capture) {
        si.dwFlags=STARTF_USESTDHANDLES;
        si.hStdError=capture;
    }
    if (!GetModuleFileNameW(NULL,path,1024)) return 101;
    swprintf(command,1100,L"\"%ls\" %ls",path,arg);
    if (!CreateProcessW(path,command,NULL,NULL,!!capture,0,NULL,NULL,&si,&pi)) return 102;
    DWORD code=103,now=GetTickCount();
    while (GetTickCount()-now<12000 && WaitForSingleObject(pi.hProcess,0)==WAIT_TIMEOUT) pump(10);
    GetExitCodeProcess(pi.hProcess,&code);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    return code;
}
int main(int argc,char **argv) {
    if (argc>1 && !strcmp(argv[1],"child")) {
        Sleep(180);
        ExitProcess(0x475601ab);
    }
    if (argc>1 && !strcmp(argv[1],"launcher")) {
        HWND h=CreateWindowExW(0,L"STATIC",L"QA owner",WS_OVERLAPPEDWINDOW|WS_VISIBLE,
                               40,60,420,220,NULL,NULL,GetModuleHandleW(NULL),NULL);
        if (!h)return 10;
        SetForegroundWindow(h);
        UpdateWindow(h);
        pump(110);
        ShowWindow(h,SW_HIDE);
        DWORD rc=run(L"child",NULL);
        if(rc!=0x475601ab)return 11;
        pump(2750);
        if (!IsWindowVisible(h)||IsIconic(h))return 12;
        DWORD written=0;
        if(!WriteFile(GetStdHandle(STD_ERROR_HANDLE),"OK",2,&written,NULL)||written!=2)return 13;
        DestroyWindow(h);
        return 0;
    }
    // The Android Activity owns a shared desktop before the bootstrap.
    // Also build without BOOT_GUI to cover a headless console parent.
#ifdef BOOT_GUI
    HWND root=CreateWindowExW(0,L"STATIC",L"QA host",WS_OVERLAPPEDWINDOW,
                              10,10,320,200,NULL,NULL,GetModuleHandleW(NULL),NULL);
    if (!root) return 21;
#endif
    HANDLE r=NULL,w=NULL;
    SECURITY_ATTRIBUTES sa={sizeof(sa),NULL,TRUE};
    if(!CreatePipe(&r,&w,&sa,0)||!SetHandleInformation(r,HANDLE_FLAG_INHERIT,0))return 20;
    DWORD rc=run(L"launcher",w);
    CloseHandle(w);
    char buf[3]={0};
    DWORD pending=0,n=0;
    int exact=PeekNamedPipe(r,NULL,0,NULL,&pending,NULL)&&pending==2&&
              ReadFile(r,buf,sizeof(buf),&n,NULL)&&n==2&&!memcmp(buf,"OK",2);
    CloseHandle(r);
#ifdef BOOT_GUI
    DestroyWindow(root);
#endif
    printf("QA handoff rc=%lu pipe_bytes=%lu exact=%d\n",rc,pending,exact);
    return rc||!exact;
}
