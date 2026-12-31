#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
static HANDLE ack;
static volatile LONG hits, errors, cleanup, waits;
static VOID CALLBACK work(PTP_CALLBACK_INSTANCE i, void *ctx, PTP_WORK w) {
    (void)w;
    if(ctx)SetEventWhenCallbackReturns(i,(HANDLE)ctx);
    InterlockedIncrement(&hits);
}
static VOID CALLBACK wait_cb(PTP_CALLBACK_INSTANCE i, void *ctx, PTP_WAIT w, TP_WAIT_RESULT result) {
    (void)i;(void)w;
    if(result!=(DWORD)(ULONG_PTR)ctx)InterlockedIncrement(&errors);
    InterlockedIncrement(&waits);SetEvent(ack);
}
static VOID CALLBACK clean1(void *a,void *b) {
    if((ULONG_PTR)a!=1||(ULONG_PTR)b!=9)InterlockedIncrement(&errors);
    InterlockedIncrement(&cleanup);
}
static VOID CALLBACK clean2(void *a,void *b) {
    if((ULONG_PTR)a!=2||(ULONG_PTR)b!=9)InterlockedIncrement(&errors);
    InterlockedIncrement(&cleanup);
}
static VOID CALLBACK blocker(PTP_CALLBACK_INSTANCE i, void *ctx, PTP_WORK w) {
    HANDLE *h=(HANDLE*)ctx;(void)i;(void)w;
    SetEvent(h[0]);
    if(WaitForSingleObject(h[1],6000)!=0)InterlockedIncrement(&errors);
}
int main(void){
    HANDLE end=CreateEventW(NULL,TRUE,FALSE,NULL);
    PTP_WORK w=CreateThreadpoolWork(work,end,NULL);
    if(!end||!w)return 2;
    SubmitThreadpoolWork(w);
    WaitForThreadpoolWorkCallbacks(w,FALSE);
    DWORD ready=WaitForSingleObject(end,500);
    printf("QA636 returned=%lu hits=%ld\n",ready,hits);
    CloseThreadpoolWork(w);
    HANDLE gate[]={CreateEventW(NULL,TRUE,FALSE,NULL),CreateEventW(NULL,TRUE,FALSE,NULL)};
    PTP_POOL p=CreateThreadpool(NULL);
    TP_CALLBACK_ENVIRON env;InitializeThreadpoolEnvironment(&env);
    if(!p||!gate[0]||!gate[1])return 3;
    SetThreadpoolThreadMaximum(p,1);
    SetThreadpoolCallbackPool(&env,p);
    w=CreateThreadpoolWork(blocker,gate,&env);
    if(!w)return 4;
    SubmitThreadpoolWork(w);
    if(WaitForSingleObject(gate[0],3000)!=0)return 5;
    PTP_CLEANUP_GROUP g=CreateThreadpoolCleanupGroup();
    if(!g)return 6;
    SetThreadpoolCallbackCleanupGroup(&env,g,clean1);
    PTP_WORK a=CreateThreadpoolWork(work,(void*)(ULONG_PTR)1,&env);
    SetThreadpoolCallbackCleanupGroup(&env,g,clean2);
    PTP_WORK b=CreateThreadpoolWork(work,(void*)(ULONG_PTR)2,&env);
    if(!a||!b)return 7;
    SubmitThreadpoolWork(a);SubmitThreadpoolWork(b);
    CloseThreadpoolCleanupGroupMembers(g,TRUE,(void*)(ULONG_PTR)9);
    CloseThreadpoolCleanupGroup(g);
    printf("QA636 cleanup=%ld errors=%ld hits=%ld\n",cleanup,errors,hits);
    SetEvent(gate[1]);WaitForThreadpoolWorkCallbacks(w,FALSE);CloseThreadpoolWork(w);
    SetThreadpoolCallbackCleanupGroup(&env,NULL,NULL);
    w=CreateThreadpoolWork(work,NULL,&env);
    if(!w)return 8;
    for(int j=0;j<10000;j++)SubmitThreadpoolWork(w);
    WaitForThreadpoolWorkCallbacks(w,FALSE);
    CloseThreadpoolWork(w);
    printf("QA636 serial=%ld\n",hits-1);
    ack=CreateEventW(NULL,FALSE,FALSE,NULL);
    ResetEvent(end);
    for(int j=0;j<10000;j++){
        PTP_WAIT t=CreateThreadpoolWait(wait_cb,NULL,&env);
        if(!t)return 9;
        SetThreadpoolWait(t,end,NULL);
        SetThreadpoolWait(t,NULL,NULL);
        if(j%100==0) {
            SetThreadpoolWait(t,gate[0],NULL);
            if(WaitForSingleObject(ack,2000)!=0)return 10;
        }
        WaitForThreadpoolWaitCallbacks(t,FALSE);
        SetThreadpoolWait(t,NULL,NULL);
        CloseThreadpoolWait(t);
    }
    printf("QA636 waits=%ld errors=%ld\n",waits,errors);
    DestroyThreadpoolEnvironment(&env);CloseThreadpool(p);
    CloseHandle(gate[0]);CloseHandle(gate[1]);CloseHandle(end);CloseHandle(ack);
    return ready||hits!=10001||errors||cleanup!=2||waits!=100;
}
