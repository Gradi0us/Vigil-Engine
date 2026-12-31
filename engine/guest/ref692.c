// Windows pool limits and simultaneous dispatch. No files, GPU or networking.
#define _WIN32_WINNT 0x0602
#include <windows.h>
#include <stdio.h>

static HANDLE gate, all;
static volatile LONG live, count, peak, timed;
static int goal;
static void CALLBACK job(PTP_CALLBACK_INSTANCE instance, PVOID ctx, PTP_WORK work) {
    (void)instance; (void)ctx; (void)work;
    LONG n = InterlockedIncrement(&live), old;
    do { old = peak; } while (n > old && InterlockedCompareExchange(&peak,n,old) != old);
    InterlockedIncrement(&count);
    if (n >= goal) SetEvent(all);
    if (WaitForSingleObject(gate,4000) != WAIT_OBJECT_0) InterlockedIncrement(&timed);
    InterlockedDecrement(&live);
}

static int batch(PTP_WORK work, int n, int expect) {
    ResetEvent(gate); ResetEvent(all); live=count=peak=timed=0; goal=expect;
    LARGE_INTEGER start,end,f;
    QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&start);
    for (int i=0; i<n; i++) SubmitThreadpoolWork(work);
    DWORD wait = WaitForSingleObject(all,1500);
    QueryPerformanceCounter(&end);
    Sleep(20);
    int before=count;
    SetEvent(gate);
    WaitForThreadpoolWorkCallbacks(work,FALSE);
    printf("QA692 count=%ld peak=%ld before=%d wait=%lu timed=%ld\n",count,peak,before,wait,timed);
    printf("first-wave %d %lld us\n",expect,(long long)((end.QuadPart-start.QuadPart)*1000000/f.QuadPart));
    return count!=n || timed || peak!=expect || before!=expect || live || wait;
}

int main(void) {
    PTP_POOL p=CreateThreadpool(NULL);
    TP_CALLBACK_ENVIRON env;
    InitializeThreadpoolEnvironment(&env);
    SetThreadpoolCallbackPool(&env,p);
    if (!p) return 1;
    all=CreateEventA(NULL,TRUE,FALSE,NULL);
    gate=CreateEventA(NULL,TRUE,FALSE,NULL);
    PTP_WORK w=CreateThreadpoolWork(job,NULL,&env);
    if (!all||!gate||!w) return 2;
    SetThreadpoolThreadMaximum(p,1);
    if (!SetThreadpoolThreadMinimum(p,4)) return 3;
    int bad=batch(w,8,4);
    SetThreadpoolThreadMaximum(p,2);
    // Windows 11 keeps the four reserved workers available in this case.
    bad+=batch(w,8,4);
    if (!SetThreadpoolThreadMinimum(p,0)) return 4;
    SetThreadpoolThreadMaximum(p,8);
    if (!SetThreadpoolThreadMinimum(p,8)) return 5;
    bad+=batch(w,32,8);
    if (!SetThreadpoolThreadMinimum(p,1)) return 6;
    bad+=batch(w,12,8);
    CloseThreadpoolWork(w);
    CloseThreadpool(p);
    p=CreateThreadpool(NULL);
    if (!p) return 8;
    SetThreadpoolCallbackPool(&env,p);
    SetThreadpoolThreadMaximum(p,2);
    if (!SetThreadpoolThreadMinimum(p,1)) return 9;
    w=CreateThreadpoolWork(job,NULL,&env);
    if (!w) return 10;
    bad+=batch(w,8,2);
    CloseThreadpoolWork(w);
    CloseThreadpool(p);
    DestroyThreadpoolEnvironment(&env);
    CloseHandle(gate); CloseHandle(all);
    return bad?7:0;
}
