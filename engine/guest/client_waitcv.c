// One-shot wait on a worker blocked in SleepConditionVariableSRW.
// The worker must own the lock again before the callback observes its exit.
#define WIN32_LEAN_AND_MEAN
#define _WIN32_WINNT 0x0601
#include <windows.h>
#include <stdio.h>
#define CHECK(x) do { checks++; if (!(x)) { printf("FAIL waitcv line=%d err=%lu\n",__LINE__,GetLastError()); return 1; } } while(0)
static unsigned checks;
enum { WAIT_MS=4000, RESULT=0x12345678 };
typedef struct {
    SRWLOCK lock;
    CONDITION_VARIABLE cv;
    HANDLE ready, reacquired, release, notice, worker, wait;
    LONG calls, errors;
    DWORD mode;
    BOOL go;
} Test;
static DWORD WINAPI run(void *arg) {
    Test *t=arg;
    DWORD result=RESULT;
    if(t->mode) AcquireSRWLockShared(&t->lock);
    else AcquireSRWLockExclusive(&t->lock);
    if(!SetEvent(t->ready)) result=1;
    while(!t->go && result==RESULT)
        if(!SleepConditionVariableSRW(&t->cv,&t->lock,WAIT_MS,t->mode)) result=2;
    if(!SetEvent(t->reacquired) || WaitForSingleObject(t->release,WAIT_MS)!=WAIT_OBJECT_0)
        result=3;
    if(t->mode) ReleaseSRWLockShared(&t->lock);
    else ReleaseSRWLockExclusive(&t->lock);
    return result;
}
static void CALLBACK notified(void *arg,BOOLEAN timed) {
    Test *t=arg;
    DWORD exitcode=0;
    if(timed || !GetExitCodeThread(t->worker,&exitcode) || exitcode!=RESULT)
        InterlockedIncrement(&t->errors);
    InterlockedIncrement(&t->calls);
    SetEvent(t->notice);
}
static int cycle(DWORD mode) {
    Test t={0};
    t.mode=mode;
    InitializeSRWLock(&t.lock);
    InitializeConditionVariable(&t.cv);
    t.ready=CreateEventW(NULL,TRUE,FALSE,NULL);
    t.reacquired=CreateEventW(NULL,TRUE,FALSE,NULL);
    t.release=CreateEventW(NULL,TRUE,FALSE,NULL);
    t.notice=CreateEventW(NULL,TRUE,FALSE,NULL);
    CHECK(t.ready && t.reacquired && t.release && t.notice);
    t.worker=CreateThread(NULL,0,run,&t,0,NULL);
    CHECK(t.worker);
    CHECK(WaitForSingleObject(t.ready,WAIT_MS)==WAIT_OBJECT_0);
    AcquireSRWLockExclusive(&t.lock);
    CHECK(RegisterWaitForSingleObject(&t.wait,t.worker,notified,&t,INFINITE,WT_EXECUTEONLYONCE));
    t.go=TRUE;
    WakeConditionVariable(&t.cv);
    ReleaseSRWLockExclusive(&t.lock);
    CHECK(WaitForSingleObject(t.reacquired,WAIT_MS)==WAIT_OBJECT_0);
    CHECK(!TryAcquireSRWLockExclusive(&t.lock));
    if(mode) {
        CHECK(TryAcquireSRWLockShared(&t.lock));
        ReleaseSRWLockShared(&t.lock);
    }
    CHECK(WaitForSingleObject(t.notice,0)==WAIT_TIMEOUT);
    CHECK(SetEvent(t.release));
    CHECK(WaitForSingleObject(t.notice,WAIT_MS)==WAIT_OBJECT_0);
    CHECK(UnregisterWaitEx(t.wait,INVALID_HANDLE_VALUE));
    CHECK(t.calls==1 && !t.errors);
    DWORD exitcode=0;
    CHECK(GetExitCodeThread(t.worker,&exitcode) && exitcode==RESULT);
    CHECK(TryAcquireSRWLockExclusive(&t.lock));
    ReleaseSRWLockExclusive(&t.lock);
    CHECK(CloseHandle(t.worker) && CloseHandle(t.notice) && CloseHandle(t.release)
           && CloseHandle(t.reacquired) && CloseHandle(t.ready));
    return 0;
}
int main(void) {
    for(int i=0;i<24;i++)
        if(cycle(0) || cycle(CONDITION_VARIABLE_LOCKMODE_SHARED)) return 1;
    printf("PASS waitcv bits=%u cycles=48 checks=%u\n",(unsigned)sizeof(void*)*8,checks);
    return 0;
}
