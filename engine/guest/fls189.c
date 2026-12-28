// cl /O2 /MT fls189.c. Race worker teardown with explicit cleanup.
#define _WIN32_WINNT 0x0601
#include <windows.h>
#include <stdio.h>
#define CHECK(x) do { if (!(x)) { printf("FAIL line=%d err=%lu\n", __LINE__,GetLastError()); return 1; } } while(0)
static DWORD slot, auxiliary;
static HANDLE ready, port;
static volatile LONG cleanup, bad;
static int tag;
static void NTAPI release(PVOID p) {
    if (p!=&tag || !FlsSetValue(auxiliary,p) || FlsGetValue(auxiliary)!=p)
        InterlockedIncrement(&bad);
    InterlockedIncrement(&cleanup);
}
static DWORD WINAPI worker(void *p) {
    DWORD size; ULONG_PTR key; OVERLAPPED *ov;
    CHECK(FlsSetValue(slot,p));
    CHECK(SetEvent(ready));
    CHECK(GetQueuedCompletionStatus(port,&size,&key,&ov,5000));
    CHECK(key==123 && !ov);
    return 0;
}
int main(void) {
    ready=CreateEventW(NULL,FALSE,FALSE,NULL);
    port=CreateIoCompletionPort(INVALID_HANDLE_VALUE,NULL,0,0);
    auxiliary=FlsAlloc(NULL);
    CHECK(ready && port && auxiliary!=FLS_OUT_OF_INDEXES);
    for (int i=0;i<1000;i++) {
        slot=FlsAlloc(release);
        CHECK(slot!=FLS_OUT_OF_INDEXES);
        HANDLE th=CreateThread(NULL,0,worker,&tag,0,NULL);
        CHECK(th && WaitForSingleObject(ready,5000)==WAIT_OBJECT_0);
        CHECK(PostQueuedCompletionStatus(port,0,123,NULL));
        if(i%3==0) SwitchToThread();
        if(i%3==1) CHECK(WaitForSingleObject(th,5000)==WAIT_OBJECT_0);
        CHECK(FlsFree(slot));
        CHECK(WaitForSingleObject(th,5000)==WAIT_OBJECT_0);
        DWORD code;
        CHECK(GetExitCodeThread(th,&code) && !code);
        CHECK(CloseHandle(th));
        CHECK(cleanup==i+1 && bad==0);
    }
    CHECK(FlsFree(auxiliary) && CloseHandle(ready) && CloseHandle(port));
    printf("PASS workers=1000 callbacks=%ld bad=%ld\n",cleanup,bad);
    return 0;
}
