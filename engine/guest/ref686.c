#define _WIN32_WINNT 0x0602
#include <windows.h>
#include <stdio.h>
static volatile LONG signals, timeouts;
static void CALLBACK cb(PTP_CALLBACK_INSTANCE i,void *ctx,PTP_WAIT w,TP_WAIT_RESULT r) {
    (void)i;(void)w;
    if(r==WAIT_OBJECT_0)InterlockedIncrement(&signals);
    if(r==WAIT_TIMEOUT)InterlockedIncrement(&timeouts);
    SetEvent(ctx);
}
static HANDLE source;
static PTP_WAIT wait;
static DWORD WINAPI update(void *arg) {
    (void)arg;
    for(int i=0;i<500;i++) SetThreadpoolWaitEx(wait,source,NULL,NULL);
    return 0;
}
int main(void) {
    HANDLE done=CreateEventW(NULL,FALSE,FALSE,NULL);
    source=CreateEventW(NULL,FALSE,FALSE,NULL);
    wait=CreateThreadpoolWait(cb,done,NULL);
    if (!done||!source||!wait)return 1;
    int a=!!SetThreadpoolWaitEx(wait,source,NULL,NULL);
    int b=!!SetThreadpoolWaitEx(wait,source,NULL,NULL);
    int c=!!SetThreadpoolWaitEx(wait,NULL,NULL,NULL);
    int d=!!SetThreadpoolWaitEx(wait,NULL,NULL,NULL);
    printf("QA686 initial=%d replace=%d cancel=%d again=%d\n",a,b,c,d);
    HANDLE worker=CreateThread(NULL,0,update,NULL,0,NULL);
    if(!worker)return 2;
    update(NULL);
    if(WaitForSingleObject(worker,10000)!=WAIT_OBJECT_0)return 3;
    CloseHandle(worker);
    SetEvent(source);
    if(WaitForSingleObject(done,5000)!=WAIT_OBJECT_0)return 4;
    WaitForThreadpoolWaitCallbacks(wait,FALSE);
    LARGE_INTEGER due;due.QuadPart=-100000;
    int e=!!SetThreadpoolWaitEx(wait,source,(FILETIME*)&due,NULL);
    if(WaitForSingleObject(done,5000)!=WAIT_OBJECT_0)return 5;
    WaitForThreadpoolWaitCallbacks(wait,FALSE);
    int f=!!SetThreadpoolWaitEx(wait,NULL,NULL,NULL);
    printf("QA686 signal=%ld timeout=%ld after_signal=%d after_timeout=%d\n",signals,timeouts,e,f);
    CloseThreadpoolWait(wait); CloseHandle(source); CloseHandle(done);
    return signals!=1||timeouts!=1;
}
