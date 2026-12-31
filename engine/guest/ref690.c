#define _WIN32_WINNT 0x0602
#include <windows.h>
#include <stdio.h>
static HANDLE first, all, release;
static volatile LONG entered, timeout;
static void CALLBACK cb(PTP_CALLBACK_INSTANCE i,void *ctx,PTP_WORK w){
    (void)i;(void)ctx;(void)w;
    LONG count=InterlockedIncrement(&entered);
    if(count==1) SetEvent(first);
    if(count==4) SetEvent(all);
    if(WaitForSingleObject(release,8000)!=WAIT_OBJECT_0)InterlockedIncrement(&timeout);
}
int main(void){
    PTP_POOL p=CreateThreadpool(NULL);
    if(!p)return 1;
    TP_CALLBACK_ENVIRON env;
    InitializeThreadpoolEnvironment(&env);
    SetThreadpoolCallbackPool(&env,p);
    SetThreadpoolThreadMaximum(p,1);
    SetLastError(0);
    int ok=!!SetThreadpoolThreadMinimum(p,2);
    DWORD err=ok?0:GetLastError();
    printf("QA690 minimum=%d err=%lu\n",ok,err);
    SetThreadpoolThreadMinimum(p,0);
    SetThreadpoolThreadMaximum(p,1);
    first=CreateEventW(NULL,TRUE,FALSE,NULL);
    all=CreateEventW(NULL,TRUE,FALSE,NULL);
    release=CreateEventW(NULL,TRUE,FALSE,NULL);
    PTP_WORK work=CreateThreadpoolWork(cb,NULL,&env);
    if(!work||!first||!all||!release)return 2;
    SubmitThreadpoolWork(work);
    if(WaitForSingleObject(first,3000)!=WAIT_OBJECT_0)return 3;
    for(int j=0;j<3;j++)SubmitThreadpoolWork(work);
    Sleep(60);
    LONG before=entered;
    SetThreadpoolThreadMaximum(p,4);
    DWORD wait=WaitForSingleObject(all,2500);
    SetEvent(release);
    WaitForThreadpoolWorkCallbacks(work,FALSE);
    printf("QA690 before=%ld wait=%lu entered=%ld timeout=%ld\n",before,wait,entered,timeout);
    CloseThreadpoolWork(work);
    CloseThreadpool(p);
    DestroyThreadpoolEnvironment(&env);
    CloseHandle(first);CloseHandle(all);CloseHandle(release);
    return before!=1||entered!=4||timeout;
}
