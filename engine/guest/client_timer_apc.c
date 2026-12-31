// Public Win32 waitable timer checks, no external resources. Exit bits 1-32
// match wait_control.c, 128 means a lifetime/queue check failed, 64-80 setup failed.
// MSVC /GS- /link /nodefaultlib /entry:entry /subsystem:console kernel32.lib
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
static volatile LONG hits[8];
static volatile LONG fault;
static DWORD main_tid;
static void CALLBACK apc(void *data, DWORD lo, DWORD hi) {
    (void)lo; (void)hi;
    if (GetCurrentThreadId()!=main_tid) InterlockedIncrement(&fault);
    InterlockedIncrement((volatile LONG *)data);
}
static void emit(const char *text) {
    DWORD n = 0, done = 0;
    while (text[n]) n++;
    WriteFile(GetStdHandle(STD_OUTPUT_HANDLE),text,n,&done,NULL);
}
static void check(const char *name, int ok, DWORD bit, DWORD *code) {
    emit(name);
    if (ok) emit(" PASS\r\n");
    else { emit(" FAIL\r\n"); *code |= bit; }
}
static BOOL arm(HANDLE t, int slot, LONG period) {
    LARGE_INTEGER due;
    due.QuadPart=-200000;
    return SetWaitableTimer(t,&due,period,apc,(void *)&hits[slot],FALSE);
}
static DWORD WINAPI set_then_exit(void *arg) {
    HANDLE *timers = (HANDLE *)arg;
    LARGE_INTEGER later;
    later.QuadPart = -2500000;
    return !SetWaitableTimer(timers[0], &later, 0, apc, (void *)&hits[6], FALSE) ||
           !SetWaitableTimer(timers[1], &later, 0, NULL, NULL, FALSE);
}
static void CALLBACK user_apc(ULONG_PTR n) {
    InterlockedAdd(&hits[7], (LONG)n);
}
static int test(void) {
    DWORD result=0;
    HANDLE t=CreateWaitableTimerW(NULL,TRUE,NULL);
    HANDLE other=CreateWaitableTimerW(NULL,TRUE,NULL);
    HANDLE both[2]={ t,other };
    LARGE_INTEGER distant;
    distant.QuadPart=-300000000;
    main_tid=GetCurrentThreadId();
    if (!t || !other) return 64;
    if (!arm(t,0,0) || !arm(other,1,0) || WaitForMultipleObjects(2,both,TRUE,2000)!=WAIT_OBJECT_0) return 65;
    Sleep(50);
    if (!CancelWaitableTimer(t)) return 66;
    check("manual timer retains signal after cancel", WaitForSingleObject(t,0)==WAIT_OBJECT_0,1,&result);
    SleepEx(100,TRUE);
    SleepEx(0,TRUE);
    check("cancel removes queued timer callback", hits[0]==0,2,&result);
    check("unrelated timer still fires", hits[1]==1 && !fault,4,&result);
    if (!arm(t,2,0) || WaitForSingleObject(t,2000)!=WAIT_OBJECT_0) return 67;
    Sleep(50);
    if (!SetWaitableTimer(t,&distant,0,NULL,NULL,FALSE)) return 68;
    SleepEx(0,TRUE);
    check("rearm resets signal", WaitForSingleObject(t,0)==WAIT_TIMEOUT,8,&result);
    check("rearm removes old callback", hits[2]==0,16,&result);
    CloseHandle(t);
    t=CreateWaitableTimerW(NULL,FALSE,NULL);
    if (!t || !arm(t,3,100)) return 69;
    /* Observe four separate expirations non-alertably. Deliver APCs immediately
       after a tick to avoid racing the next tick during SleepEx. */
    for (int i=0; i<4; ++i) {
        if (WaitForSingleObject(t,2000)!=WAIT_OBJECT_0) return 72;
    }
    if (SleepEx(500,TRUE)!=WAIT_IO_COMPLETION) return 70;
    if (!CancelWaitableTimer(t)) return 71;
    check("periodic timer coalesces pending callbacks", hits[3]==1 && !fault,32,&result);
    CloseHandle(t);
    CloseHandle(other);

    // Last handle closed before expiry and with a pending one-shot.
    t=CreateWaitableTimerW(NULL,TRUE,NULL);
    if (!t || !arm(t,4,0) || !CloseHandle(t)) return 73;
    check("close before expiry retains callback", SleepEx(2000,TRUE)==WAIT_IO_COMPLETION && hits[4]==1 && !fault,128,&result);
    t=CreateWaitableTimerW(NULL,TRUE,NULL);
    if (!t || !arm(t,5,0) || WaitForSingleObject(t,2000)!=WAIT_OBJECT_0) return 74;
    Sleep(50);
    if (!CloseHandle(t)) return 75;
    check("close after expiry retains callback", SleepEx(500,TRUE)==WAIT_IO_COMPLETION && hits[5]==1 && !fault,128,&result);

    // Only timers with a completion routine belong to the originating thread.
    both[0]=CreateWaitableTimerW(NULL,TRUE,NULL);
    both[1]=CreateWaitableTimerW(NULL,TRUE,NULL);
    if (!both[0] || !both[1]) return 76;
    HANDLE worker=CreateThread(NULL,0,set_then_exit,both,0,NULL);
    DWORD code=1;
    if (!worker || WaitForSingleObject(worker,2000)!=WAIT_OBJECT_0 ||
        !GetExitCodeThread(worker,&code) || code) return 77;
    CloseHandle(worker);
    check("thread exit cancels only callback timer", WaitForSingleObject(both[1],2000)==WAIT_OBJECT_0 &&
          WaitForSingleObject(both[0],50)==WAIT_TIMEOUT && !hits[6],128,&result);

    // Reuse the worker's timer. Exercise both unlinking the tail and
    // unlinking between two unrelated queued APCs.
    for (int i=0; i<2; ++i) {
        if (!QueueUserAPC(user_apc,GetCurrentThread(),1) || !arm(both[0],6,0) ||
            WaitForSingleObject(both[0],2000)!=WAIT_OBJECT_0) return 78;
        Sleep(50);
        if (i && !QueueUserAPC(user_apc,GetCurrentThread(),2)) return 79;
        if (!CancelWaitableTimer(both[0]) || !QueueUserAPC(user_apc,GetCurrentThread(),4)) return 80;
        check(i ? "unlink middle preserves APCs" : "unlink tail allows append",
              SleepEx(500,TRUE)==WAIT_IO_COMPLETION && !hits[6] && hits[7]==(i ? 12 : 5),128,&result);
    }
    CloseHandle(both[0]);
    CloseHandle(both[1]);
    return (int)result;
}
void __cdecl entry(void) {
    int result=test();
    emit(result ? "timer control FAILED\r\n" : "timer control PASSED\r\n");
    ExitProcess((UINT)result);
}


#ifndef _MSC_VER
int main(void) { return test(); }
#endif
