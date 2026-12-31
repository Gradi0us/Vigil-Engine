/* R34 Win32 startup and calendar reference. No network, system changes or identity logs. */
#define WIN32_LEAN_AND_MEAN
#define _WIN32_WINNT 0x0601
#include <windows.h>
#include <stdio.h>
#include <string.h>

static unsigned checks, errors;
#define CHECK(x) do { ++checks; if (!(x)) { ++errors; printf("FAIL line=%d %s\n",__LINE__,#x); } } while(0)
typedef void (WINAPI *PreciseClock)(LPFILETIME);
typedef BOOL (WINAPI *ConvertEx)(const DYNAMIC_TIME_ZONE_INFORMATION *,const SYSTEMTIME *,LPSYSTEMTIME);
#define RESOLVE(fn, name) do { FARPROC p = GetProcAddress(GetModuleHandleW(L"kernel32.dll"), name); \
    memcpy(&(fn), &p, sizeof(fn)); } while(0)

static ULONGLONG stamp(FILETIME v) {
    return ((ULONGLONG)v.dwHighDateTime << 32) | v.dwLowDateTime;
}
static int enclosed(FILETIME a, FILETIME v, FILETIME b) {
    /* Allow for the coarse wall clock and different rounding of fractions. */
    return stamp(v) + 2500000 >= stamp(a) && stamp(v) <= stamp(b) + 2500000;
}

static void process(void) {
    STARTUPINFOA a = {0};
    STARTUPINFOW w = {0};
    FILETIME born={0}, died={0}, kernel={0}, user={0}, now={0}, born2={0};
    GetStartupInfoA(&a);
    GetStartupInfoW(&w);
    CHECK(a.cb == sizeof(a) && w.cb == sizeof(w));
    CHECK(a.dwFlags == w.dwFlags);
    CHECK(GetCommandLineW() && *GetCommandLineW());
    CHECK(GetCommandLineA() && *GetCommandLineA());
    CHECK(GetCurrentProcessId() != 0 && GetCurrentThreadId() != 0);
    CHECK(GetProcessId(GetCurrentProcess()) == GetCurrentProcessId());
    CHECK(GetProcessTimes(GetCurrentProcess(), &born, &died, &kernel, &user));
    GetSystemTimeAsFileTime(&now);
    CHECK(stamp(born) > 0 && stamp(born) <= stamp(now) + 2500000);
    CHECK(GetProcessTimes(GetCurrentProcess(), &born2, &died, &kernel, &user));
    CHECK(stamp(born2) == stamp(born));

    SetLastError(0);
    BOOL ok=GetProcessTimes(NULL, &born2, &died, &kernel, &user);
    DWORD err=GetLastError();
    printf("process null_ok=%d null_error=%lu\n",ok,err);
    CHECK(!ok && err == ERROR_INVALID_HANDLE);

    /* Emulate a loader suppressing its own critical-error prompts temporarily. */
    DWORD parent=GetErrorMode(), before=GetThreadErrorMode(), old=0, observed=0;
    DWORD request=(before & (SEM_FAILCRITICALERRORS|SEM_NOGPFAULTERRORBOX|SEM_NOOPENFILEERRORBOX))
                  ^ SEM_FAILCRITICALERRORS;
    if (SetThreadErrorMode(request,&old)) {
        observed=GetThreadErrorMode();
        CHECK(old == before);
        CHECK(observed == request);
        CHECK(GetErrorMode() == parent);
        CHECK(SetThreadErrorMode(old,NULL));
        CHECK(GetThreadErrorMode() == before);
    } else CHECK(0 && "SetThreadErrorMode");
}

static void calendar(void) {
    SYSTEMTIME times[]={
        {1601,1,0,1,0,0,0,0},
        {1970,1,0,1,0,0,0,0},
        {2000,2,0,29,23,59,59,999},
        {2038,1,0,19,3,14,8,321}
    };
    const WORD days[]={1,4,2,2};
    for (size_t i=0; i<sizeof(times)/sizeof(times[0]); ++i) {
        FILETIME f={0}, g={0};
        SYSTEMTIME round={0};
        CHECK(SystemTimeToFileTime(&times[i],&f));
        if (i==0) CHECK(stamp(f)==0);
        if (i==1) CHECK(stamp(f)==116444736000000000ULL);
        CHECK(FileTimeToSystemTime(&f,&round));
        times[i].wDayOfWeek=days[i];
        CHECK(!memcmp(&round,&times[i],sizeof(round)));
        CHECK(SystemTimeToFileTime(&round,&g) && CompareFileTime(&f,&g)==0);
    }
    SYSTEMTIME invalid={2100,2,0,29,12,0,0,0};
    FILETIME ft={0};
    SetLastError(0);
    CHECK(!SystemTimeToFileTime(&invalid,&ft) && GetLastError()==ERROR_INVALID_PARAMETER);
    ft.dwHighDateTime=0x80000000u;
    SetLastError(0);
    CHECK(!FileTimeToSystemTime(&ft,&invalid) && GetLastError()==ERROR_INVALID_PARAMETER);
}

static void current(void) {
    PreciseClock precise=NULL;
    RESOLVE(precise,"GetSystemTimePreciseAsFileTime");
    TIME_ZONE_INFORMATION zone={0};
    DYNAMIC_TIME_ZONE_INFORMATION dz={0};
    DWORD id=GetTimeZoneInformation(&zone);
    CHECK(id!=TIME_ZONE_ID_INVALID);
    CHECK(GetDynamicTimeZoneInformation(&dz)!=TIME_ZONE_ID_INVALID);
    CHECK(zone.Bias==dz.Bias);
    SYSTEMTIME utc={0}, local={0}, inverse={0}, converted={0};
    FILETIME lo={0}, hi={0}, wall={0}, civil={0}, exact={0}, lt={0}, back={0};
    GetSystemTimeAsFileTime(&lo);
    GetSystemTime(&utc);
    GetLocalTime(&local);
    if (precise) precise(&exact);
    GetSystemTimeAsFileTime(&hi);
    CHECK(SystemTimeToFileTime(&utc,&wall) && enclosed(lo,wall,hi));
    if (precise) CHECK(enclosed(lo,exact,hi));
    CHECK(SystemTimeToTzSpecificLocalTime(NULL,&utc,&converted));
    CHECK(SystemTimeToFileTime(&converted,&civil));
    CHECK(SystemTimeToFileTime(&local,&lt));
    CHECK(enclosed(civil,lt,(FILETIME){(DWORD)(stamp(civil)+stamp(hi)-stamp(lo)),
                                      (DWORD)((stamp(civil)+stamp(hi)-stamp(lo))>>32)}));
    CHECK(FileTimeToLocalFileTime(&wall,&lt));
    CHECK(LocalFileTimeToFileTime(&lt,&back) && stamp(back)==stamp(wall));
    CHECK(TzSpecificLocalTimeToSystemTime(NULL,&converted,&inverse));
    /* A repeated local hour can map back to either UTC time during a DST fold. */
    CHECK(inverse.wMilliseconds==utc.wMilliseconds);
    printf("wall precise=%d current_bias=%ld key_present=%d\n",precise!=NULL,zone.Bias,dz.TimeZoneKeyName[0]!=0);
}

static void zone_rules(void) {
    TIME_ZONE_INFORMATION fixed={0};
    fixed.Bias=-345;
    SYSTEMTIME utc={2024,12,2,31,19,0,0,456}, local={0}, back={0};
    CHECK(SystemTimeToTzSpecificLocalTime(&fixed,&utc,&local));
    CHECK(local.wYear==2025 && local.wMonth==1 && local.wDay==1 &&
          local.wHour==0 && local.wMinute==45 && local.wMilliseconds==456);
    CHECK(TzSpecificLocalTimeToSystemTime(&fixed,&local,&back) && !memcmp(&back,&utc,sizeof(back)));

    TIME_ZONE_INFORMATION east={0};
    east.Bias=300;
    east.DaylightBias=-60;
    east.DaylightDate=(SYSTEMTIME){0,3,0,2,2,0,0,0};
    east.StandardDate=(SYSTEMTIME){0,11,0,1,2,0,0,0};
    utc=(SYSTEMTIME){2024,3,0,10,6,59,59,999};
    CHECK(SystemTimeToTzSpecificLocalTime(&east,&utc,&local) && local.wHour==1 && local.wMinute==59);
    utc=(SYSTEMTIME){2024,3,0,10,7,0,0,0};
    CHECK(SystemTimeToTzSpecificLocalTime(&east,&utc,&local) && local.wHour==3 && local.wMinute==0);
    CHECK(TzSpecificLocalTimeToSystemTime(&east,&local,&back) && !memcmp(&back,&utc,sizeof(back)));

    /* The 2007 rule change distinguishes a real year lookup from today's bias. */
    DYNAMIC_TIME_ZONE_INFORMATION dynamic={0};
    memcpy(&dynamic,&east,sizeof(east));
    memcpy(dynamic.TimeZoneKeyName,L"Eastern Standard Time",sizeof(L"Eastern Standard Time"));
    TIME_ZONE_INFORMATION past={0}, recent={0};
    CHECK(GetTimeZoneInformationForYear(2006,&dynamic,&past));
    CHECK(GetTimeZoneInformationForYear(2007,&dynamic,&recent));
    printf("zone east2006=%ld/%u/%u east2007=%ld/%u/%u\n",
           past.Bias,past.DaylightDate.wMonth,past.StandardDate.wMonth,
           recent.Bias,recent.DaylightDate.wMonth,recent.StandardDate.wMonth);
    CHECK(past.Bias==300 && past.DaylightBias==-60 && past.DaylightDate.wMonth==4 && past.StandardDate.wMonth==10);
    CHECK(recent.Bias==300 && recent.DaylightBias==-60 && recent.DaylightDate.wMonth==3 && recent.StandardDate.wMonth==11);

    ConvertEx forward=NULL, reverse=NULL;
    RESOLVE(forward,"SystemTimeToTzSpecificLocalTimeEx");
    RESOLVE(reverse,"TzSpecificLocalTimeToSystemTimeEx");
    CHECK(forward!=NULL && reverse!=NULL);
    if (forward && reverse) {
        utc=(SYSTEMTIME){2006,3,3,15,12,0,0,321};
        CHECK(forward(&dynamic,&utc,&local) && local.wHour==7);
        CHECK(reverse(&dynamic,&local,&back) && !memcmp(&back,&utc,sizeof(back)));
        utc=(SYSTEMTIME){2007,3,4,15,12,0,0,321};
        CHECK(forward(&dynamic,&utc,&local) && local.wHour==8);
        CHECK(reverse(&dynamic,&local,&back) && !memcmp(&back,&utc,sizeof(back)));
    }
}

static void counters(void) {
    LARGE_INTEGER hz={0},hz2={0},a={0},b={0},prev={0};
    CHECK(QueryPerformanceFrequency(&hz) && hz.QuadPart>0);
    CHECK(QueryPerformanceCounter(&prev));
    int ordered=1;
    for (int i=0;i<64;i++) {
        if (!QueryPerformanceCounter(&a) || a.QuadPart<prev.QuadPart) ordered=0;
        prev=a;
    }
    CHECK(ordered);
    ULONGLONG ticks=GetTickCount64();
    CHECK(QueryPerformanceCounter(&a));
    Sleep(60);
    CHECK(QueryPerformanceCounter(&b) && b.QuadPart>a.QuadPart);
    ULONGLONG delta=GetTickCount64()-ticks;
    CHECK(QueryPerformanceFrequency(&hz2) && hz2.QuadPart==hz.QuadPart);
    if (hz.QuadPart>0) {
        LONGLONG ms=(b.QuadPart-a.QuadPart)*1000/hz.QuadPart;
        printf("counter hz=%lld elapsed_ms=%lld tick_ms=%llu\n",hz.QuadPart,ms,delta);
        CHECK(ms>=20 && delta>=16);
        CHECK(ms-(LONGLONG)delta<100 && (LONGLONG)delta-ms<100);
    }
}
int main(void) {
    process();
    calendar();
    current();
    counters();
    zone_rules();
    printf("r34_clock bits=%d checks=%u errors=%u\n",(int)(8*sizeof(void *)),checks,errors);
    return errors!=0;
}
