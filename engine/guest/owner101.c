// Run as a standalone x64 process on Windows or in a private Vigil prefix.
// The child deliberately leaves a handle open when it terminates.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <string.h>

static const char object[] = "VigilQA_Owner101";
static const char ready[] = "VigilQA_Ready101";
static const char release[] = "VigilQA_Release101";
#define REQUIRE(x) do { if (!(x)) {printf("ERR line=%d win=%lu\n", __LINE__, GetLastError()); return 1;} } while (0)
int main(int argc, char **argv) {
    if (argc == 2 && !strcmp(argv[1],"child")) {
        HANDLE m=CreateMutexA(NULL,FALSE,object);
        REQUIRE(m && GetLastError()!=ERROR_ALREADY_EXISTS);
        HANDLE a=OpenEventA(EVENT_MODIFY_STATE,FALSE,ready);
        HANDLE b=OpenEventA(SYNCHRONIZE,FALSE,release);
        REQUIRE(a && b && SetEvent(a));
        REQUIRE(WaitForSingleObject(b,8000)==WAIT_OBJECT_0);
        ExitProcess(0);
    }
    HANDLE a=CreateEventA(NULL,TRUE,FALSE,ready);
    HANDLE b=CreateEventA(NULL,TRUE,FALSE,release);
    REQUIRE(a && b);
    char path[1024], line[1200];
    REQUIRE(GetModuleFileNameA(NULL,path,sizeof(path))<sizeof(path));
    snprintf(line,sizeof(line),"\"%s\" child",path);
    STARTUPINFOA si={0}; si.cb=sizeof(si);
    PROCESS_INFORMATION pi={0};
    REQUIRE(CreateProcessA(path,line,NULL,NULL,FALSE,0,NULL,NULL,&si,&pi));
    REQUIRE(WaitForSingleObject(a,8000)==WAIT_OBJECT_0);
    HANDLE m=CreateMutexA(NULL,FALSE,object);
    REQUIRE(m && GetLastError()==ERROR_ALREADY_EXISTS);
    REQUIRE(CloseHandle(m));
    REQUIRE(SetEvent(b));
    REQUIRE(WaitForSingleObject(pi.hProcess,8000)==WAIT_OBJECT_0);
    DWORD code=1;
    REQUIRE(GetExitCodeProcess(pi.hProcess,&code) && code==0);
    CloseHandle(pi.hThread); CloseHandle(pi.hProcess);
    m=CreateMutexA(NULL,FALSE,object);
    REQUIRE(m && GetLastError()!=ERROR_ALREADY_EXISTS);
    HANDLE again=CreateMutexA(NULL,FALSE,object);
    REQUIRE(again && GetLastError()==ERROR_ALREADY_EXISTS);
    REQUIRE(CloseHandle(again) && CloseHandle(m));
    CloseHandle(a); CloseHandle(b);
    puts("QA owner101 live=shared after_exit=fresh repeated=shared");
    return 0;
}
