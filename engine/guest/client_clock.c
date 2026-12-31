// Loader contract. Use the same executable for Windows and Vigil Engine.
// The host can use any time zone. No network, registry or settings writes.
#define _WIN32_WINNT 0x0601
#include <windows.h>
#include <stdio.h>
#include <stdint.h>
static int errors, checks;
#define CHECK(op) do { ++checks; if (!(op)) { ++errors; printf("ERR %d %s\n",__LINE__,#op); } } while (0)
static int64_t ticks(const SYSTEMTIME *t) {
    FILETIME f;
    if (!SystemTimeToFileTime(t,&f)) return -1;
    return (int64_t)f.dwHighDateTime*4294967296LL+f.dwLowDateTime;
}
static void test_zone(TIME_ZONE_INFORMATION *zone, int month, int day, int hour, int minute, int bias) {
    SYSTEMTIME utc={2026,month,0,day,hour,minute,27,39},local={0},undo={0};
    CHECK(SystemTimeToTzSpecificLocalTime(zone,&utc,&local));
    CHECK(ticks(&local)==ticks(&utc)-bias*600000000LL);
    CHECK(TzSpecificLocalTimeToSystemTime(zone,&local,&undo));
    CHECK(ticks(&undo)==ticks(&utc));
}
int main(void) {
    TIME_ZONE_INFORMATION info={0};
    DYNAMIC_TIME_ZONE_INFORMATION dyn={0};
    SYSTEMTIME utc0={0}, wall={0}, utc1={0}, utc2={0};
    GetSystemTime(&utc0); GetLocalTime(&wall); GetSystemTime(&utc1);
    DWORD state=GetTimeZoneInformation(&info);
    CHECK(state!=TIME_ZONE_ID_INVALID);
    CHECK(GetDynamicTimeZoneInformation(&dyn)==state);
    CHECK(dyn.Bias==info.Bias && dyn.StandardBias==info.StandardBias && dyn.DaylightBias==info.DaylightBias);
    int bias=info.Bias+(state==TIME_ZONE_ID_STANDARD?info.StandardBias:state==TIME_ZONE_ID_DAYLIGHT?info.DaylightBias:0);
    printf("QA zone effectiveBias=%d key=%ls deltaSeconds=%lld\n",bias,dyn.TimeZoneKeyName,(long long)(ticks(&wall)-ticks(&utc0))/10000000);
    CHECK(TzSpecificLocalTimeToSystemTime(NULL,&wall,&utc2));
    CHECK(ticks(&utc2)>=ticks(&utc0)-200000 && ticks(&utc2)<=ticks(&utc1)+200000);
    CHECK(ticks(&wall)+bias*600000000LL>=ticks(&utc0)-200000 && ticks(&wall)+bias*600000000LL<=ticks(&utc1)+200000);
    TIME_ZONE_INFORMATION fixed={.Bias=-345,.StandardBias=37,.DaylightBias=-30};
    test_zone(&fixed,12,31,22,58,-345);
    TIME_ZONE_INFORMATION north={.Bias=300,.StandardDate={0,11,0,1,2},.DaylightDate={0,3,0,2,2},.DaylightBias=-60};
    test_zone(&north,1,1,0,1,300);
    test_zone(&north,7,16,10,2,240);
    test_zone(&north,3,8,6,59,300);
    test_zone(&north,3,8,7,0,240);
    SYSTEMTIME gap={2026,3,0,8,2,45},fold={2026,11,0,1,1,39},converted={0};
    CHECK(TzSpecificLocalTimeToSystemTime(&north,&gap,&converted) && converted.wHour==6);
    CHECK(TzSpecificLocalTimeToSystemTime(&north,&fold,&converted) && converted.wHour==5);
    TIME_ZONE_INFORMATION broken=north;
    broken.DaylightDate.wDay=0;
    SetLastError(0);
    CHECK(!TzSpecificLocalTimeToSystemTime(&broken,&gap,&converted) && GetLastError()==ERROR_INVALID_PARAMETER);
    broken.DaylightDate.wMonth=0;
    test_zone(&broken,7,16,10,2,300);
    TIME_ZONE_INFORMATION fixed_dates=north;
    fixed_dates.DaylightDate=(SYSTEMTIME){2026,3,0,8,2};
    fixed_dates.StandardDate=(SYSTEMTIME){2026,11,0,1,2};
    test_zone(&fixed_dates,7,16,10,2,240);
    SYSTEMTIME next_year={2027,7,0,16,13,39};
    CHECK(SystemTimeToTzSpecificLocalTime(&fixed_dates,&next_year,&converted) && converted.wHour==8);
    TIME_ZONE_INFORMATION south={.Bias=-600,.StandardDate={0,4,0,1,3},.DaylightDate={0,10,0,1,2},.DaylightBias=-30};
    test_zone(&south,1,4,14,45,-630);
    test_zone(&south,7,16,21,57,-600);
    TIME_ZONE_INFORMATION last={.Bias=-60,.StandardDate={0,10,0,5,3},.DaylightDate={0,3,0,5,2},.DaylightBias=-60};
    test_zone(&last,3,29,0,59,-60);
    test_zone(&last,3,29,1,0,-120);
    printf("QA CLOCK checks=%d errors=%d\n",checks,errors);
    return errors!=0;
}
