// Repeatable Windows thread pool load. Timing is diagnostic, only the result is pass/fail.
#define _WIN32_WINNT 0x0601
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>

enum { TASKS=64, WAVES=52, WARM=4 };
typedef struct { uint32_t input, answer; uint32_t pad[14]; } Item;
static Item data[TASKS];
static uint32_t step(uint32_t x) {
    for (int j=0;j<17000;j++) {
        x ^= x<<13; x ^= x>>17; x ^= x<<5;
    }
    return x;
}
static void CALLBACK calc(PTP_CALLBACK_INSTANCE i, PVOID ptr, PTP_WORK w) {
    (void)i; (void)w;
    Item *it=ptr;
    it->answer = step(it->input);
}
static int cmp(const void *a, const void *b) {
    const int64_t l=*(const int64_t *)a, r=*(const int64_t *)b;
    return (l>r)-(l<r);
}
static int bench(int threads) {
    TP_CALLBACK_ENVIRON env;
    PTP_WORK work[TASKS];
    LARGE_INTEGER a,b,f;
    uint32_t check=0;
    int64_t us[WAVES-WARM], total=0;
    PTP_POOL p=CreateThreadpool(NULL);
    if (!p) return 2;
    InitializeThreadpoolEnvironment(&env);
    SetThreadpoolCallbackPool(&env,p);
    SetThreadpoolThreadMaximum(p,threads);
    if(!SetThreadpoolThreadMinimum(p,threads)) return 3;
    for(int i=0;i<TASKS;i++)
        if(!(work[i]=CreateThreadpoolWork(calc,&data[i],&env))) return 4;
    QueryPerformanceFrequency(&f);
    for(int j=0;j<WAVES;j++) {
        for (int i=0;i<TASKS;i++) data[i].input=1+i+(j+7)*TASKS;
        QueryPerformanceCounter(&a);
        for (int i=0;i<TASKS;i++) SubmitThreadpoolWork(work[i]);
        for (int i=0;i<TASKS;i++) WaitForThreadpoolWorkCallbacks(work[i],FALSE);
        QueryPerformanceCounter(&b);
        if (j>=WARM) total+=us[j-WARM]=(b.QuadPart-a.QuadPart)*1000000/f.QuadPart;
        for (int i=0;i<TASKS;i++) check=check*65599u + data[i].answer;
    }
    for (int i=0;i<TASKS;i++) CloseThreadpoolWork(work[i]);
    CloseThreadpool(p);
    DestroyThreadpoolEnvironment(&env);
    qsort(us,WAVES-WARM,sizeof(*us),cmp);
    printf("waves threads=%d count=%d hash=%08x median_us=%lld p95_us=%lld total_us=%lld\n",
        threads,WAVES-WARM,check,(long long)us[(WAVES-WARM)/2],(long long)us[(WAVES-WARM)*95/100],(long long)total);
    return check!=0x6839ce03u;  // Windows x64 reference, all four widths
}
int main(void) {
    int err=0;
    for (int i=1;i<=8;i*=2) err|=bench(i);
    return err;
}
