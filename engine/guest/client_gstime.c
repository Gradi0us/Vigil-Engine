/* Compare elapsed time across clock domains without assuming a fixed QPC epoch,
 * system tick interval or timer resolution. Run the same binary on each host.
 * No changes to the system clock or timer resolution. */
#define WIN32_LEAN_AND_MEAN
#define _WIN32_WINNT 0x0601
#include <windows.h>
#include <stdio.h>

static unsigned checks, errors;
#define CHECK(x) do { ++checks; if (!(x)) { ++errors; printf("FAIL gstime line=%d %s\n",__LINE__,#x); } } while(0)
typedef VOID (WINAPI *FileClock)(LPFILETIME);
typedef VOID (WINAPI *TickClock)(PULONGLONG);
typedef LONG (NTAPI *NtClock)(LARGE_INTEGER *);
typedef LONG (NTAPI *NtCounter)(LARGE_INTEGER *, LARGE_INTEGER *);
typedef LONG (NTAPI *NtWait)(HANDLE, BOOLEAN, LARGE_INTEGER *);
typedef LONG (NTAPI *NtDelay)(BOOLEAN, LARGE_INTEGER *);
typedef LONG (NTAPI *NtInfo)(ULONG,void *,ULONG,ULONG *);
static NtInfo ntinfo;
static FileClock precise;
static TickClock interrupt, interrupt_p, unbiased_p;
static NtClock ntclock;
static NtCounter ntcounter;
static NtWait ntwait;
static NtDelay ntdelay;
static LARGE_INTEGER hz;
static ULONGLONG ft(FILETIME t) { return ((ULONGLONG)t.dwHighDateTime<<32)|t.dwLowDateTime; }
static ULONGLONG elapsed(LONGLONG delta) {
    return delta > 0 ? (ULONGLONG)delta * 10000000 / hz.QuadPart : 0;
}
static int near_time(ULONGLONG a, ULONGLONG b, ULONGLONG tolerance) {
    return (a>b ? a-b : b-a)<=tolerance;
}
typedef struct {
    LARGE_INTEGER start, end;
    ULONGLONG wall, ticks, irq, active;
} Sample;
static Sample sample(void) {
    Sample s={0};
    LARGE_INTEGER utc={0}, qpc={0}, freq={0};
    FILETIME coarse={0}, fine={0}, converted={0};
    ULONGLONG irq=0, active=0;
    SYSTEMTIME now={0};
    CHECK(QueryPerformanceCounter(&s.start));
    CHECK(ntcounter(&qpc,&freq)==0 && freq.QuadPart==hz.QuadPart);
    CHECK(ntclock(&utc)==0);
    GetSystemTimeAsFileTime(&coarse);
    GetSystemTime(&now);
    CHECK(SystemTimeToFileTime(&now,&converted));
    precise(&fine);
    s.wall=ft(fine);
    s.ticks=GetTickCount64();
    DWORD low=GetTickCount();
    interrupt(&irq);
    interrupt_p(&s.irq);
    CHECK(QueryUnbiasedInterruptTime(&active));
    unbiased_p(&s.active);
    CHECK(QueryPerformanceCounter(&s.end));
    CHECK(s.start.QuadPart<=qpc.QuadPart && qpc.QuadPart<=s.end.QuadPart);
    ULONGLONG tolerance=320000+elapsed(s.end.QuadPart-s.start.QuadPart);
    CHECK(s.wall>116444736000000000ULL);
    CHECK(near_time(s.wall,ft(coarse),tolerance));
    CHECK(near_time(s.wall,ft(converted),tolerance));
    CHECK(near_time(s.wall,utc.QuadPart,tolerance));
    CHECK((DWORD)(low-(DWORD)s.ticks)<=tolerance/10000);
    CHECK(near_time(s.ticks*10000,s.irq,tolerance));
    CHECK(near_time(s.irq,irq,tolerance));
    CHECK(near_time(s.active,active,tolerance));
    CHECK(s.active<=s.irq+tolerance);
    return s;
}
/* SystemTimeOfDayInformation supplies boot time and current time in 100 ns
 * units. Compare elapsed uptime only, so no machine dates enter the logs. */
static void check_boot(void) {
    static LONGLONG boot;
    LARGE_INTEGER info[6]={0};
    ULONG size=0;
    ULONGLONG before=GetTickCount64();
    LONG status=ntinfo(3,info,sizeof(info),&size);
    ULONGLONG after=GetTickCount64();
    CHECK(status==0 && size==sizeof(info));
    if(status!=0 || size!=sizeof(info)) return;
    CHECK(info[0].QuadPart>0 && info[1].QuadPart>=info[0].QuadPart);
    ULONGLONG age=(info[1].QuadPart-info[0].QuadPart)/10000;
    printf("gstime boot_delta_ms=%lld bracket_ms=%llu\n",(LONGLONG)age-(LONGLONG)before,after-before);
    /* Wall time can have a constant offset from the tick clock. A boot time
     * which follows wall time between samples is the actual regression. */
    if(!boot) boot=info[0].QuadPart;
    CHECK(near_time(boot,info[0].QuadPart,320000));
}
static void compare(const char *name, Sample a, Sample b, unsigned minimum_ms) {
    ULONGLONG dt=elapsed(b.end.QuadPart-a.start.QuadPart);
    ULONGLONG tolerance=320000+elapsed(a.end.QuadPart-a.start.QuadPart)
        +elapsed(b.end.QuadPart-b.start.QuadPart);
    printf("gstime %s qpc_us=%llu utc_us=%lld tick_ms=%llu irq_us=%llu active_us=%llu\n",
        name,dt/10,(LONGLONG)(b.wall-a.wall)/10,b.ticks-a.ticks,(b.irq-a.irq)/10,(b.active-a.active)/10);
    CHECK(b.start.QuadPart>=a.end.QuadPart);
    CHECK(b.ticks>=a.ticks && b.irq>=a.irq && b.active>=a.active);
    CHECK(near_time(dt,b.wall-a.wall,tolerance));
    CHECK(near_time(dt,(b.ticks-a.ticks)*10000,tolerance));
    CHECK(near_time(dt,b.irq-a.irq,tolerance));
    CHECK(near_time(dt,b.active-a.active,tolerance));
    CHECK(dt>=minimum_ms*10000ULL);
}
#define LOAD(mod,fn,sym) do { \
    FARPROC p=GetProcAddress(mod,#sym); \
    if(!p && (mod)==k && base) p=GetProcAddress(base,#sym); \
    CHECK(p!=NULL); \
    if(!p) { printf("gstime missing %s\n",#sym); return 2; } \
    memcpy(&fn,&p,sizeof(fn)); \
} while(0)
int main(void) {
    HMODULE k=GetModuleHandleW(L"kernel32.dll"), n=GetModuleHandleW(L"ntdll.dll");
    HMODULE base=GetModuleHandleW(L"kernelbase.dll");
    LOAD(k,precise,GetSystemTimePreciseAsFileTime);
    LOAD(k,interrupt,QueryInterruptTime);
    LOAD(k,interrupt_p,QueryInterruptTimePrecise);
    LOAD(k,unbiased_p,QueryUnbiasedInterruptTimePrecise);
    LOAD(n,ntclock,NtQuerySystemTime);
    LOAD(n,ntcounter,NtQueryPerformanceCounter);
    LOAD(n,ntwait,NtWaitForSingleObject);
    LOAD(n,ntdelay,NtDelayExecution);
    LOAD(n,ntinfo,NtQuerySystemInformation);
    CHECK(QueryPerformanceFrequency(&hz) && hz.QuadPart>0);
    if(hz.QuadPart<=0) return 2;
    printf("gstime bits=%u frequency=%lld\n",(unsigned)(8*sizeof(void*)),hz.QuadPart);
    Sample first=sample(), a=first, b;
    check_boot();
    HANDLE event=CreateEventW(NULL,TRUE,FALSE,NULL);
    CHECK(event!=NULL);
    if(!event) return 2;
    LARGE_INTEGER limit={0};
    CHECK(ntwait(event,FALSE,&limit)==WAIT_TIMEOUT);
    CHECK(WaitForSingleObject(event,0)==WAIT_TIMEOUT);
    Sleep(60);
    b=sample(); compare("sleep",a,b,36); a=b;
    CHECK(WaitForSingleObject(event,60)==WAIT_TIMEOUT);
    b=sample(); compare("winwait",a,b,36); a=b;
    limit.QuadPart=-600000;
    CHECK(ntwait(event,FALSE,&limit)==WAIT_TIMEOUT);
    b=sample(); compare("ntrelative",a,b,36); a=b;
    limit.QuadPart=(LONGLONG)a.wall+600000;
    CHECK(ntwait(event,FALSE,&limit)==WAIT_TIMEOUT);
    b=sample(); compare("ntabsolute",a,b,36); a=b;
    limit.QuadPart=-600000;
    CHECK(ntdelay(FALSE,&limit)==0);
    b=sample(); compare("delayrelative",a,b,36); a=b;
    limit.QuadPart=(LONGLONG)a.wall+600000;
    CHECK(ntdelay(FALSE,&limit)==0);
    b=sample(); compare("delayabsolute",a,b,36);
    compare("total",first,b,216);
    check_boot();
    CHECK(SetEvent(event));
    limit.QuadPart=1;
    CHECK(ntwait(event,FALSE,&limit)==WAIT_OBJECT_0);
    CHECK(CloseHandle(event));
    printf("gstime checks=%u errors=%u\n",checks,errors);
    return errors!=0;
}
