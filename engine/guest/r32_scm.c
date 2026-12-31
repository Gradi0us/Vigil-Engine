// Read-only comparison fixture for Windows and Vigil. No service control rights.
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#ifdef _MSC_VER
#pragma comment(lib, "advapi32.lib")
#endif

static unsigned failures, checks;
#define CHECK(label,expr) do { ++checks; if (!(expr)) { \
    printf("FAIL %s (line %d, error %lu)\n",label,__LINE__,GetLastError()); ++failures; \
} } while (0)

static void check_enum(SC_HANDLE manager) {
    DWORD bytes=99, count=99, cursor=3;
    BOOL ok=EnumServicesStatusExW(manager,SC_ENUM_PROCESS_INFO,0,SERVICE_STATE_ALL,
        NULL,0,&bytes,&count,&cursor,NULL);
    CHECK("bad type",!ok && GetLastError()==ERROR_INVALID_PARAMETER);
    CHECK("bad type outputs",!bytes && !count && cursor==3);
    bytes=count=99;
    ok=EnumServicesStatusExA(manager,SC_ENUM_PROCESS_INFO,SERVICE_WIN32,0,
        NULL,0,&bytes,&count,&cursor,NULL);
    CHECK("bad state",!ok && GetLastError()==ERROR_INVALID_PARAMETER);
    CHECK("bad state outputs",!bytes && !count && cursor==3);
    bytes=count=99;
    ok=EnumServicesStatusExW(manager,SC_ENUM_PROCESS_INFO,SERVICE_WIN32,SERVICE_STATE_ALL,
        NULL,0,&bytes,&count,&cursor,L"VigilMissingLoadGroup-R32");
    CHECK("missing group",!ok && GetLastError()==ERROR_SERVICE_DOES_NOT_EXIST);
    CHECK("missing group outputs",!bytes && !count && cursor==3);
    bytes=count=99;
    cursor=MAXDWORD;
    ok=EnumServicesStatusA(manager,SERVICE_WIN32,SERVICE_STATE_ALL,NULL,0,&bytes,&count,&cursor);
    CHECK("bad cursor",!ok && GetLastError()==RPC_X_BAD_STUB_DATA);
    CHECK("bad cursor outputs",bytes==99 && count==99 && cursor==MAXDWORD);
    cursor=262145;
    ok=EnumServicesStatusExW(manager,SC_ENUM_PROCESS_INFO,SERVICE_WIN32,SERVICE_STATE_ALL,
        NULL,0,&bytes,&count,&cursor,NULL);
    CHECK("cursor limit",!ok && GetLastError()==RPC_X_BAD_STUB_DATA &&
        bytes==99 && count==99 && cursor==262145);
    cursor=262144;
    ok=EnumServicesStatusExW(manager,SC_ENUM_PROCESS_INFO,SERVICE_WIN32,SERVICE_STATE_ALL,
        NULL,0,&bytes,&count,&cursor,NULL);
    CHECK("empty page",ok && !bytes && !count && cursor==262144);

    DWORD ansi=0,wide=0;
    cursor=0;
    ok=EnumServicesStatusExA(manager,SC_ENUM_PROCESS_INFO,SERVICE_WIN32,SERVICE_STATE_ALL,
        NULL,0,&ansi,&count,&cursor,NULL);
    CHECK("ANSI size",!ok && GetLastError()==ERROR_MORE_DATA && ansi && !count && !cursor);
    ok=EnumServicesStatusExW(manager,SC_ENUM_PROCESS_INFO,SERVICE_WIN32,SERVICE_STATE_ALL,
        NULL,0,&wide,&count,&cursor,NULL);
    CHECK("wide size",!ok && GetLastError()==ERROR_MORE_DATA && wide && !count && !cursor);
    CHECK("same enumeration size",ansi==wide);
    BYTE buf[512];
    DWORD pages=0,seen=0;
    do {
        DWORD before=cursor;
        ok=EnumServicesStatusExW(manager,SC_ENUM_PROCESS_INFO,SERVICE_WIN32,SERVICE_STATE_ALL,
            buf,sizeof buf,&bytes,&count,&cursor,NULL);
        if (!ok && (GetLastError()!=ERROR_MORE_DATA || !bytes || !count || before==cursor)) {
            CHECK("page progress",0);
            break;
        }
        if (count>sizeof buf/sizeof(ENUM_SERVICE_STATUS_PROCESSW)) {
            CHECK("page count",0);
            break;
        }
        ENUM_SERVICE_STATUS_PROCESSW *items=(void *)buf;
        for (DWORD i=0;i<count;i++) {
            BYTE *name=(BYTE *)items[i].lpServiceName;
            BYTE *display=(BYTE *)items[i].lpDisplayName;
            BYTE *lo=buf+count*sizeof *items, *hi=buf+sizeof buf;
            if (name<lo || name>=hi || display<lo || display>=hi ||
                !(items[i].ServiceStatusProcess.dwServiceType&SERVICE_WIN32)) {
                CHECK("entry bounds and type",0);
                return;
            }
        }
        seen+=count;
        if (!ok) {
            DWORD next=cursor;
            BOOL sized=EnumServicesStatusExW(manager,SC_ENUM_PROCESS_INFO,SERVICE_WIN32,SERVICE_STATE_ALL,
                NULL,0,&bytes,&count,&next,NULL);
            if (sized || GetLastError()!=ERROR_MORE_DATA || count || next!=cursor) {
                CHECK("resume size probe",0);
                break;
            }
        }
    } while (!ok && ++pages<4096);
    CHECK("complete enumeration",ok && seen && !bytes && !cursor);
}

static void check_query(SC_HANDLE service) {
    DWORD bytes=0,ansi=0,wide=0,count=99;
    SERVICE_STATUS_PROCESS status;
    BOOL ok=QueryServiceStatusEx(service,SC_STATUS_PROCESS_INFO,NULL,0,&bytes);
    CHECK("status size",!ok && GetLastError()==ERROR_INSUFFICIENT_BUFFER && bytes==sizeof status);
    ok=QueryServiceStatusEx(service,SC_STATUS_PROCESS_INFO,(BYTE *)&status,sizeof status,&bytes);
    CHECK("status",ok && bytes==sizeof status && status.dwCurrentState>=SERVICE_STOPPED &&
          status.dwCurrentState<=SERVICE_PAUSED);
    ok=QueryServiceConfigA(service,NULL,0,&ansi);
    CHECK("ANSI config",!ok && GetLastError()==ERROR_INSUFFICIENT_BUFFER && ansi);
    ok=QueryServiceConfigW(service,NULL,0,&wide);
    CHECK("wide config",!ok && GetLastError()==ERROR_INSUFFICIENT_BUFFER && wide==ansi);
    BYTE buf[8192];
    QUERY_SERVICE_CONFIGW *config=(void *)buf;
    CHECK("config retry",wide<=sizeof buf && QueryServiceConfigW(service,config,wide,&bytes) &&
        config->lpDisplayName && config->lpDependencies && config->lpServiceStartName &&
        (ULONG_PTR)config->lpDisplayName%sizeof(void *)==0);
    ok=QueryServiceConfig2A(service,SERVICE_CONFIG_DESCRIPTION,NULL,0,&ansi);
    CHECK("description ANSI",!ok && GetLastError()==ERROR_INSUFFICIENT_BUFFER && ansi);
    ok=QueryServiceConfig2W(service,SERVICE_CONFIG_DESCRIPTION,NULL,0,&wide);
    CHECK("description wide",!ok && GetLastError()==ERROR_INSUFFICIENT_BUFFER && ansi==wide);
    bytes=99;
    ok=EnumDependentServicesW(service,0,NULL,0,&bytes,&count);
    CHECK("dependent state",!ok && GetLastError()==ERROR_INVALID_PARAMETER && !bytes && !count);
}

int main(void) {
    SC_HANDLE manager=OpenSCManagerW(NULL,NULL,SC_MANAGER_CONNECT|SC_MANAGER_ENUMERATE_SERVICE);
    if (!manager) return 2;
    check_enum(manager);
    SC_HANDLE service=OpenServiceW(manager,L"EventLog",
        SERVICE_QUERY_CONFIG|SERVICE_QUERY_STATUS|SERVICE_ENUMERATE_DEPENDENTS);
    CHECK("open EventLog",service!=NULL);
    if (service) {
        check_query(service);
        CloseServiceHandle(service);
    }
    CloseServiceHandle(manager);
    printf("R32 SCM %u/%u\n",checks-failures,checks);
    return failures!=0;
}
