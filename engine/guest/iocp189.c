#define _WIN32_WINNT 0x0601
#include <windows.h>
#include <stdio.h>
#define CHECK(x) do { if (!(x)) { printf("FAIL line=%d error=%lu\n",__LINE__,GetLastError());return 1;} }while(0)
static HANDLE ready,port;
static DWORD WINAPI run(void* ex) {
    OVERLAPPED_ENTRY ent;
    OVERLAPPED *ov=(OVERLAPPED*)1;
    DWORD count=0;
    ULONG_PTR key;
    SetEvent(ready);
    BOOL ok=ex ? GetQueuedCompletionStatusEx(port,&ent,1,&count,3000,FALSE)
        : GetQueuedCompletionStatus(port,&count,&key,&ov,3000);
    DWORD err=GetLastError();
    CHECK(!ok && err==ERROR_ABANDONED_WAIT_0 && (ex || !ov));
    return 0;
}
int main(void) {
    ready=CreateEventW(NULL,FALSE,FALSE,NULL);
    CHECK(ready);
    for (ULONG_PTR i=0;i<2;++i) {
        HANDLE copy;
        port=CreateIoCompletionPort(INVALID_HANDLE_VALUE,NULL,0,0);
        CHECK(port && DuplicateHandle(GetCurrentProcess(),port,GetCurrentProcess(),&copy,0,FALSE,DUPLICATE_SAME_ACCESS));
        DWORD count;
        ULONG_PTR key;
        OVERLAPPED *ov=(OVERLAPPED*)1;
        CHECK(!GetQueuedCompletionStatus(port,&count,&key,&ov,0)&&GetLastError()==WAIT_TIMEOUT&&!ov);
        HANDLE worker=CreateThread(NULL,0,run,(void*)i,0,NULL);
        CHECK(worker && WaitForSingleObject(ready,3000)==WAIT_OBJECT_0);
        Sleep(100);
        CHECK(CloseHandle(copy));
        CHECK(WaitForSingleObject(worker,50)==WAIT_TIMEOUT);
        CHECK(CloseHandle(port));
        CHECK(WaitForSingleObject(worker,1500)==WAIT_OBJECT_0);
        CHECK(GetExitCodeThread(worker,&count) && !count);
        CloseHandle(worker);
    }
    CloseHandle(ready);
    puts("PASS iocp timeout, duplicate retains, final close abandons both wait variants");
    return 0;
}
