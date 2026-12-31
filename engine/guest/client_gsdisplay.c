// Read-only Win32 display checks for comparing the same guest on Windows and Vigil.
#define WIN32_LEAN_AND_MEAN
#define _WIN32_WINNT 0x0601
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>

static int checks, failed, calls;
static RECT seen;
static HMONITOR found;
#define TEST(x) do { ++checks; if (!(x)) { printf("FAIL line=%d err=%lu %s\n", __LINE__, GetLastError(), #x); ++failed; } } while(0)
static BOOL CALLBACK collect(HMONITOR mon, HDC dc, LPRECT area, LPARAM data) {
    ++calls;
    seen=*area;
    found=mon;
    return !dc && data==1;
}
int main(void) {
    SetProcessDPIAware();
    int w=GetSystemMetrics(SM_CXSCREEN),h=GetSystemMetrics(SM_CYSCREEN);
    int xmax=GetSystemMetrics(SM_XVIRTUALSCREEN)+GetSystemMetrics(SM_CXVIRTUALSCREEN);
    int ymax=GetSystemMetrics(SM_YVIRTUALSCREEN)+GetSystemMetrics(SM_CYVIRTUALSCREEN);
    TEST(w>=8 && h>=8 && GetSystemMetrics(SM_CMONITORS)>0 && xmax>=w && ymax>=h);
    HMONITOR primary=MonitorFromPoint((POINT){0,0},MONITOR_DEFAULTTONULL);
    TEST(primary!=NULL);
    MONITORINFOEXW mw={0};
    MONITORINFOEXA ma={0};
    mw.cbSize=sizeof(mw); ma.cbSize=sizeof(ma);
    TEST(GetMonitorInfoW(primary,(MONITORINFO*)&mw));
    TEST(GetMonitorInfoA(primary,(MONITORINFO*)&ma));
    TEST(mw.dwFlags==MONITORINFOF_PRIMARY && mw.rcMonitor.right==w && mw.rcMonitor.bottom==h);
    TEST(mw.szDevice[0] && ma.szDevice[0] && EqualRect(&mw.rcMonitor,&ma.rcMonitor));
    MONITORINFO small={0};
    small.cbSize=sizeof(small);
    TEST(GetMonitorInfoW(primary,&small) && EqualRect(&small.rcWork,&mw.rcWork));
    MONITORINFOEXW invalid;
    memset(&invalid,0x52,sizeof(invalid));
    invalid.cbSize=sizeof(MONITORINFO)-1;
    SetLastError(9876);
    BOOL bad=GetMonitorInfoW(primary,(MONITORINFO*)&invalid);
    printf("monitor info bad size result=%d error=%lu\n",bad,GetLastError());
    TEST(!bad && invalid.rcMonitor.left==0x52525252);
    invalid.cbSize=sizeof(MONITORINFO)+1;
    TEST(!GetMonitorInfoW(primary,(MONITORINFO*)&invalid));
    TEST(!GetMonitorInfoW(NULL,&small) && GetLastError()==ERROR_INVALID_MONITOR_HANDLE);
    TEST(MonitorFromWindow(NULL,MONITOR_DEFAULTTONULL)==NULL);
    TEST(MonitorFromWindow(NULL,MONITOR_DEFAULTTOPRIMARY)==primary);
    RECT outside={xmax,ymax,xmax+40,ymax+40}, inside={1,1,5,6}, overlap={-2,-2,3,4};
    TEST(MonitorFromRect(&outside,MONITOR_DEFAULTTONULL)==NULL);
    TEST(MonitorFromRect(&outside,MONITOR_DEFAULTTOPRIMARY)==primary);
    TEST(MonitorFromRect(&outside,MONITOR_DEFAULTTONEAREST)!=NULL);
    TEST(MonitorFromRect(&inside,MONITOR_DEFAULTTONULL)==primary);
    TEST(MonitorFromRect(&overlap,MONITOR_DEFAULTTONULL)==primary);
    TEST(!MonitorFromPoint((POINT){xmax,ymax},MONITOR_DEFAULTTONULL));
    calls=0;
    TEST(EnumDisplayMonitors(NULL,&inside,collect,1));
    TEST(calls==1 && found==primary && EqualRect(&inside,&seen));
    calls=0;
    TEST(EnumDisplayMonitors(NULL,&outside,collect,1) && calls==0);
    calls=0;
    TEST(!EnumDisplayMonitors(NULL,&inside,collect,0) && calls==1);
    DISPLAY_DEVICEW child={0}; child.cb=sizeof(child);
    TEST(EnumDisplayDevicesW(mw.szDevice,0,&child,0) && child.DeviceName[0]);
    TEST(!EnumDisplayDevicesW(L"\\\\.\\DISPLAY12345",0,&child,0));
    DEVMODEW dw={0}; DEVMODEA da={0};
    dw.dmSize=sizeof(dw); da.dmSize=sizeof(da);
    TEST(EnumDisplaySettingsW(mw.szDevice,ENUM_CURRENT_SETTINGS,&dw));
    TEST(EnumDisplaySettingsA(ma.szDevice,ENUM_CURRENT_SETTINGS,&da));
    TEST(dw.dmPelsWidth==(DWORD)w && dw.dmPelsHeight==(DWORD)h && da.dmPelsWidth==(DWORD)w && da.dmPelsHeight==(DWORD)h);
    TEST(dw.dmBitsPerPel==da.dmBitsPerPel && dw.dmDisplayFrequency==da.dmDisplayFrequency);
    printf("mode=%dx%d fields=%lx bpp=%lu hz=%lu\n",w,h,dw.dmFields,dw.dmBitsPerPel,dw.dmDisplayFrequency);
    TEST(dw.dmDeviceName[0] && da.dmDeviceName[0]);
    DWORD required=DM_POSITION | DM_PELSWIDTH | DM_PELSHEIGHT | DM_BITSPERPEL | DM_DISPLAYFLAGS | DM_DISPLAYFREQUENCY;
    TEST((dw.dmFields&required)==required && (da.dmFields&required)==required);
    TEST(!EnumDisplaySettingsExA("\\\\.\\DISPLAY12345",ENUM_CURRENT_SETTINGS,&da,0));
    TEST(!EnumDisplaySettingsW(L"\\\\.\\DISPLAY12345",ENUM_CURRENT_SETTINGS,&dw));
    printf("GSDISPLAY checks=%d failed=%d\n",checks,failed);
    return failed?1:0;
}
