/* Cross-check WinMM timestamps against the boot tick clock, including the
 * accumulated effect of earlier suspend. Complement gstime's NT wait tests.
 * Read only. No timer-resolution changes, machine dates or zone names logged.
 * Build in x86 and x64 MSVC prompts:
 * cl /nologo /W4 /WX /O2 /MD client_gsclocks.c winmm.lib
 */
#define WIN32_LEAN_AND_MEAN
#define _WIN32_WINNT 0x0601
#include <windows.h>
#include <mmsystem.h>
#include <stdio.h>
#include <string.h>

static unsigned checks, errors;
#define CHECK(expr) do { ++checks; if (!(expr)) { ++errors; \
    printf("FAIL gsclocks line=%d %s\n", __LINE__, #expr); } } while (0)
typedef LONG (NTAPI *NtClock)(LARGE_INTEGER *);
static NtClock ntclock;
static LARGE_INTEGER hz;

static LONGLONG stamp(FILETIME t) {
    return (LONGLONG)(((ULONGLONG)t.dwHighDateTime << 32) | t.dwLowDateTime);
}
static LONGLONG ms(LARGE_INTEGER a, LARGE_INTEGER b) {
    return (b.QuadPart - a.QuadPart) * 1000 / hz.QuadPart;
}
static int close_to(LONGLONG a, LONGLONG b, LONGLONG slack) {
    return a >= b - slack && a <= b + slack;
}
typedef struct {
    LARGE_INTEGER begin, end, utc;
    ULONGLONG tick;
    DWORD multimedia;
} Reading;

static Reading read_clocks(void) {
    Reading r = {0};
    MMTIME mt = {0};
    FILETIME wall = {0};
    CHECK(QueryPerformanceCounter(&r.begin));
    r.tick = GetTickCount64();
    r.multimedia = timeGetTime();
    CHECK(timeGetSystemTime(&mt, sizeof(mt)) == TIMERR_NOERROR);
    CHECK(mt.wType == TIME_MS);
    CHECK(ntclock(&r.utc) == 0);
    GetSystemTimeAsFileTime(&wall);
    CHECK(QueryPerformanceCounter(&r.end));
    CHECK(r.end.QuadPart >= r.begin.QuadPart);
    /* Signed modular differences remain small even across a 49.7-day wrap.
     * Include the entire read bracket to allow host scheduling delays. */
    LONGLONG bracket = ms(r.begin, r.end);
    LONG mm_delta = (LONG)(r.multimedia - (DWORD)r.tick);
    LONG mt_delta = (LONG)(mt.u.ms - (DWORD)r.tick);
    printf("gsclocks mm_tick_ms=%ld mmtime_tick_ms=%ld bracket_ms=%lld\n",
           mm_delta, mt_delta, bracket);
    CHECK(close_to(mm_delta, 0, 64 + bracket));
    CHECK(close_to(mt_delta, 0, 64 + bracket));
    CHECK(close_to((LONG)(mt.u.ms - r.multimedia), 0, 64 + bracket));
    CHECK(close_to(r.utc.QuadPart, stamp(wall), (32 + bracket) * 10000));
    return r;
}
static void progress(Reading a, Reading b) {
    LONGLONG qpc = ms(a.begin, b.end);
    LONGLONG tick = (LONGLONG)(b.tick - a.tick);
    DWORD mm = b.multimedia - a.multimedia;
    LONGLONG utc = (b.utc.QuadPart - a.utc.QuadPart) / 10000;
    LONGLONG tolerance = 64 + ms(a.begin, a.end) + ms(b.begin, b.end);
    printf("gsclocks sleep qpc_ms=%lld tick_ms=%lld mm_ms=%lu utc_ms=%lld\n",
           qpc, tick, mm, utc);
    CHECK(ms(a.end, b.begin) >= 64);
    CHECK(b.tick > a.tick && mm > 0 && utc > 0);
    CHECK(close_to(mm, qpc, tolerance));
    CHECK(close_to(tick, qpc, tolerance));
    CHECK(close_to(utc, qpc, tolerance));
}
static void local_clock(void) {
    TIME_ZONE_INFORMATION zone = {0}, fixed = {0};
    SYSTEMTIME utc = {0}, local = {0}, implicit = {0}, explicit_local = {0}, back = {0};
    FILETIME start = {0}, stop = {0}, converted = {0}, local_ft = {0}, roundtrip = {0};
    DWORD id = GetTimeZoneInformation(&zone);
    CHECK(id == TIME_ZONE_ID_UNKNOWN || id == TIME_ZONE_ID_STANDARD || id == TIME_ZONE_ID_DAYLIGHT);
    fixed.Bias = zone.Bias + (id == TIME_ZONE_ID_DAYLIGHT ? zone.DaylightBias :
                             id == TIME_ZONE_ID_STANDARD ? zone.StandardBias : 0);
    GetSystemTimeAsFileTime(&start);
    GetLocalTime(&local);
    GetSystemTimeAsFileTime(&stop);
    CHECK(SystemTimeToFileTime(&local, &converted));
    LONGLONG offset = -(LONGLONG)fixed.Bias * 600000000;
    CHECK(stamp(converted) >= stamp(start) + offset - 320000);
    CHECK(stamp(converted) <= stamp(stop) + offset + 320000);
    CHECK(FileTimeToLocalFileTime(&start, &local_ft));
    CHECK(stamp(local_ft) == stamp(start) + offset);
    CHECK(LocalFileTimeToFileTime(&local_ft, &roundtrip));
    CHECK(stamp(roundtrip) == stamp(start));
    CHECK(FileTimeToSystemTime(&start, &utc));
    CHECK(SystemTimeToTzSpecificLocalTime(NULL, &utc, &implicit));
    CHECK(SystemTimeToTzSpecificLocalTime(&zone, &utc, &explicit_local));
    CHECK(!memcmp(&implicit, &explicit_local, sizeof(implicit)));
    CHECK(SystemTimeToFileTime(&implicit, &converted));
    CHECK(stamp(converted) == stamp(local_ft) - stamp(local_ft) % 10000);
    /* The current offset avoids ambiguity during repeated local hours. */
    CHECK(TzSpecificLocalTimeToSystemTime(&fixed, &implicit, &back));
    CHECK(!memcmp(&back, &utc, sizeof(back)));
}
int main(void) {
    FARPROC p = GetProcAddress(GetModuleHandleW(L"ntdll.dll"), "NtQuerySystemTime");
    CHECK(p != NULL);
    CHECK(QueryPerformanceFrequency(&hz) && hz.QuadPart > 0);
    if (!p || hz.QuadPart <= 0) return 2;
    memcpy(&ntclock, &p, sizeof(ntclock));
    printf("gsclocks bits=%u\n", (unsigned)(sizeof(void *) * 8));
    local_clock();
    Reading a = read_clocks();
    for (unsigned i = 0; i < 3; ++i) {
        Sleep(100);
        Reading b = read_clocks();
        progress(a, b);
        a = b;
    }
    printf("gsclocks checks=%u errors=%u\n", checks, errors);
    return errors != 0;
}
