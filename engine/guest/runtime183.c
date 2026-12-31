#define _WIN32_WINNT 0x0601
#include <windows.h>
#include <stdio.h>
#define CHECK(x) do { if (!(x)) { printf("FAIL line %d error %lu\n",__LINE__,GetLastError()); return 1; } } while(0)
static DWORD WINAPI worker(void *arg) {
    DWORD flags;
    for(int i=0;i<100000;i++) CHECK(GetHandleInformation((HANDLE)arg,&flags));
    return 0;
}
int main(void) {
    HANDLE event=CreateEventW(NULL,TRUE,FALSE,NULL);
    CHECK(event);
    DWORD before,after;
    CHECK(GetProcessHandleCount(GetCurrentProcess(),&before));
    for(int n=1;n<=16;n*=2) {
        HANDLE t[16];
        for(int i=0;i<n;i++) CHECK((t[i]=CreateThread(NULL,0,worker,event,0,NULL))!=NULL);
        CHECK(WaitForMultipleObjects(n,t,TRUE,60000)==WAIT_OBJECT_0);
        for(int i=0;i<n;i++) {
            DWORD r;
            CHECK(GetExitCodeThread(t[i],&r) && !r);
            CHECK(CloseHandle(t[i]));
        }
    }
    for(int i=0;i<10000;i++) {
        HANDLE h=CreateEventW(NULL,FALSE,FALSE,NULL);
        CHECK(h && SetEvent(h) && WaitForSingleObject(h,0)==WAIT_OBJECT_0);
        CHECK(WaitForSingleObject(h,0)==WAIT_TIMEOUT && CloseHandle(h));
    }
    for(int i=0;i<1000;i++) {
        HANDLE h=CreateFileMappingW(INVALID_HANDLE_VALUE,NULL,PAGE_READWRITE,0,4096,NULL);
        CHECK(h);
        DWORD *v=MapViewOfFile(h,FILE_MAP_WRITE,0,0,4096);
        CHECK(v && *v==0);
        *v=(DWORD)i;
        CHECK(UnmapViewOfFile(v) && CloseHandle(h));
    }
    char name[96];
    sprintf_s(name,sizeof(name),"\\\\.\\pipe\\VigilTest183-%lu",GetCurrentProcessId());
    HANDLE pipe=CreateNamedPipeA(name,PIPE_ACCESS_INBOUND|FILE_FLAG_OVERLAPPED,
        PIPE_TYPE_BYTE|PIPE_WAIT|PIPE_REJECT_REMOTE_CLIENTS,1,4096,4096,0,NULL);
    CHECK(pipe!=INVALID_HANDLE_VALUE);
    HANDLE writer=CreateFileA(name,GENERIC_WRITE,0,NULL,OPEN_EXISTING,0,NULL);
    CHECK(writer!=INVALID_HANDLE_VALUE);
    for(int i=0;i<1000;i++) {
        OVERLAPPED ov={0};
        char b;
        DWORD n;
        ov.hEvent=event;
        CHECK(ResetEvent(event));
        CHECK(!ReadFile(pipe,&b,1,&n,&ov) && GetLastError()==ERROR_IO_PENDING);
        CHECK(WaitForSingleObject(event,0)==WAIT_TIMEOUT);
        CHECK(CancelIoEx(pipe,&ov));
        CHECK(WaitForSingleObject(event,5000)==WAIT_OBJECT_0);
        CHECK(!GetOverlappedResult(pipe,&ov,&n,FALSE) && GetLastError()==ERROR_OPERATION_ABORTED);
    }
    CHECK(CloseHandle(writer) && CloseHandle(pipe));
    CHECK(GetProcessHandleCount(GetCurrentProcess(),&after));
    CHECK(CloseHandle(event));
    printf("handles before=%lu after=%lu\n",before,after);
    CHECK(after==before);
    puts("PASS lookups=3100000 events=10000 mappings=1000 cancel=1000");
    return 0;
}
