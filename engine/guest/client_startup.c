// Win32 launcher to child hand-off. The same binary is run on Windows
// and via the APK's libvigilrun. No registry writes or external files.
#define _WIN32_WINNT 0x0601
#include <windows.h>
#include <stdio.h>
#include <wchar.h>
static const DWORD base_flags=STARTF_USESHOWWINDOW|STARTF_USEPOSITION|STARTF_USESIZE|
                               STARTF_USECOUNTCHARS|STARTF_USEFILLATTRIBUTE;
static WCHAR wide_title[]=L"Vigil QA \x0110\x1ed3 th\x1ecb";
static const char ansi_title[]="QA Start";
static int child(int mode) {
    STARTUPINFOW w={0},again={0}; STARTUPINFOA a={0};
    GetStartupInfoW(&w);GetStartupInfoA(&a);GetStartupInfoW(&again);
    unsigned errors=0;
    DWORD flags=base_flags|(mode ? STARTF_USESTDHANDLES : 0);
    if(w.cb!=sizeof(w)||a.cb!=sizeof(a)||(w.dwFlags&flags)!=flags||w.dwFlags!=a.dwFlags||
            w.wShowWindow!=SW_SHOWMINNOACTIVE||a.wShowWindow!=w.wShowWindow)errors|=1;
    if(w.dwX!=31||w.dwY!=37||w.dwXSize!=640||w.dwYSize!=480||w.dwXCountChars!=80||
            w.dwYCountChars!=24||w.dwFillAttribute!=15||
            memcmp(&w.dwX,&a.dwX,8*sizeof(DWORD)))errors|=2;
    if(!w.lpTitle||!again.lpTitle||wcscmp(w.lpTitle,again.lpTitle)||
            (mode!=3 ? wcscmp(w.lpTitle,wide_title) : !a.lpTitle||strcmp(a.lpTitle,ansi_title)))errors|=4;
    // With no STARTF_USESTDHANDLES these fields are unspecified. For a
    // console child Windows may allocate handles for otherwise empty slots.
    if(mode&&(w.hStdOutput!=a.hStdOutput||w.hStdInput!=a.hStdInput||w.hStdError!=a.hStdError))errors|=8;
    if(mode&&(w.hStdInput!=GetStdHandle(STD_INPUT_HANDLE)||w.hStdOutput!=GetStdHandle(STD_OUTPUT_HANDLE)||
            w.hStdError!=GetStdHandle(STD_ERROR_HANDLE)))errors|=16;
    if(mode>=2) {
        DWORD n=0;
        if(w.hStdError!=w.hStdOutput||!WriteFile(w.hStdOutput,"Y",1,&n,NULL)||n!=1)errors|=32;
    }
    // A nonzero DWORD is ordinary child protocol data. Only guest bytes,
    // including on the error stream, may enter the parent's parser.
    if(mode>=2) {
        DWORD n=0;
        if(!WriteFile(w.hStdError,"E",1,&n,NULL)||n!=1)errors|=32;
    }
    return errors ? (int)errors : mode>=2 ? 0x12340501 : 0;
}
int main(int argc,char **argv) {
    if(argc==2) return child(argv[1][0]-'0');
    WCHAR exe[MAX_PATH],cmd[MAX_PATH+16];char exeA[MAX_PATH],cmdA[MAX_PATH+16];
    if(!GetModuleFileNameW(NULL,exe,MAX_PATH)||!GetModuleFileNameA(NULL,exeA,MAX_PATH)) return 120;
    unsigned failed=0;
    for(int mode=0;mode<4;++mode) {
        PROCESS_INFORMATION pi={0};STARTUPINFOW s={.cb=sizeof(s),.lpTitle=wide_title,.dwX=31,.dwY=37,
            .dwXSize=640,.dwYSize=480,.dwXCountChars=80,.dwYCountChars=24,
            .dwFillAttribute=15,.dwFlags=base_flags,.wShowWindow=SW_SHOWMINNOACTIVE};
        SECURITY_ATTRIBUTES sa={sizeof(sa),NULL,TRUE};
        HANDLE r=NULL,w=NULL;
        if(mode) s.dwFlags|=STARTF_USESTDHANDLES;
        if(mode>=2) {
            if(!CreatePipe(&r,&w,&sa,0)||!SetHandleInformation(r,HANDLE_FLAG_INHERIT,0))return 121;
            s.hStdOutput=s.hStdError=w;
        }
        BOOL started;
        if(mode==3) {
            STARTUPINFOA a;memcpy(&a,&s,sizeof(a));a.lpTitle=(char*)ansi_title;
            snprintf(cmdA,sizeof(cmdA),"\"%s\" %d",exeA,mode);
            started=CreateProcessA(exeA,cmdA,NULL,NULL,TRUE,CREATE_NO_WINDOW,NULL,NULL,&a,&pi);
        } else {
            swprintf(cmd,sizeof(cmd)/sizeof(*cmd),L"\"%ls\" %d",exe,mode);
            started=CreateProcessW(exe,cmd,NULL,NULL,mode!=0,CREATE_NO_WINDOW,NULL,NULL,&s,&pi);
        }
        DWORD code=started?0xffff:0x10000+GetLastError();
        if(w)CloseHandle(w);
        if(started) {
            if(WaitForSingleObject(pi.hProcess,8000)==WAIT_OBJECT_0)GetExitCodeProcess(pi.hProcess,&code);
            CloseHandle(pi.hThread);CloseHandle(pi.hProcess);
        }
        if(r) {
            DWORD count=0;char data[3]={0};
            if(code==0x12340501)code=0;
            else code|=128;
            if(!PeekNamedPipe(r,NULL,0,NULL,&count,NULL)||count!=2||
               !ReadFile(r,data,2,&count,NULL)||count!=2||memcmp(data,"YE",2))code|=64;
            CloseHandle(r);
        }
        printf("QA START mode=%d code=%lx\n",mode,code);
        if(code)++failed;
    }
    printf("QA START modes=4 failed=%u\n",failed);
    return failed!=0;
}
