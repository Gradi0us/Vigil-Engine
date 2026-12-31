#define _WIN32_WINNT 0x0602
#include <windows.h>
#include <stdio.h>
static volatile LONG fired;
static void CALLBACK cb(PTP_CALLBACK_INSTANCE i,void *ctx,PTP_TIMER t) {
    (void)i;(void)t;
    InterlockedIncrement(&fired);
    SetEvent((HANDLE)ctx);
}
int main(void){
    HANDLE event=CreateEventW(NULL,TRUE,FALSE,NULL);
    PTP_TIMER t=CreateThreadpoolTimer(cb,event,NULL);
    if(!event||!t)return 1;
    LARGE_INTEGER later, soon;
    later.QuadPart=-300000000LL; soon.QuadPart=-100000;
    int a=!!SetThreadpoolTimerEx(t,(FILETIME*)&later,0,0);
    int b=!!SetThreadpoolTimerEx(t,(FILETIME*)&later,0,0);
    int c=!!SetThreadpoolTimerEx(t,NULL,0,0);
    int d=!!SetThreadpoolTimerEx(t,NULL,0,0);
    SetThreadpoolTimer(t,(FILETIME*)&soon,0,0);
    if(WaitForSingleObject(event,5000)!=WAIT_OBJECT_0)return 2;
    WaitForThreadpoolTimerCallbacks(t,FALSE);
    int e=!!IsThreadpoolTimerSet(t);
    int f=!!SetThreadpoolTimerEx(t,NULL,0,0);
    CloseThreadpoolTimer(t);
    CloseHandle(event);
    printf("QA684 first=%d replace=%d cancel=%d again=%d elapsed=%d retire=%d callbacks=%ld\n",a,b,c,d,e,f,fired);
    return fired!=1;
}
