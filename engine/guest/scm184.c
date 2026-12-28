#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#pragma comment(lib, "advapi32.lib")
static int failures;
static void check(const char *label, DWORD got, DWORD expected) {
    if (got != expected) {
        printf("%s got=%lu expected=%lu\n",label,got,expected);
        failures++;
    }
}
static DWORD probe(SC_HANDLE m, const wchar_t *name) {
    SC_HANDLE s = OpenServiceW(m, name, SERVICE_QUERY_STATUS);
    if (!s) return GetLastError();
    CloseServiceHandle(s);
    return 0;
}
int main(void) {
    wchar_t name[258];
    for (int i=0;i<257;i++) name[i]=L'x';
    name[257]=0;
    SC_HANDLE m=OpenSCManagerW(NULL,NULL,SC_MANAGER_ENUMERATE_SERVICE);
    if (!m) return 2;
    check("implicit", probe(m,L"VigilAbsent184"), 1060);
    DWORD n=0,k=0;
    BOOL ok=EnumServicesStatusExW(m,SC_ENUM_PROCESS_INFO,0x80000000,SERVICE_STATE_ALL,NULL,0,&n,&k,NULL,NULL);
    check("type", ok?0:GetLastError(), 87);
    for (unsigned i=0;i<32;i++) {
        ok=EnumServicesStatusExW(m,SC_ENUM_PROCESS_INFO,1u<<i,SERVICE_STATE_ALL,NULL,0,&n,&k,NULL,NULL);
        check("invalid type bit", !ok && GetLastError()==87, i>=10);
    }

    ok=EnumServicesStatusExW(m,SC_ENUM_PROCESS_INFO,0x80000010,SERVICE_STATE_ALL,NULL,0,&n,&k,NULL,NULL);
    check("mix", ok?0:GetLastError(), 87);
    CloseServiceHandle(m);
    m=OpenSCManagerW(NULL,NULL,SC_MANAGER_CONNECT);
    if (!m) return 3;
    check("empty", probe(m,L""), 123);
    check("slash", probe(m,L"invalid/name"), 123);
    check("len257", probe(m,name), 1783);
    name[256]=0;
    check("len256", probe(m,name), 1060);
    check("absent", probe(m,L"VigilAbsent184"), 1060);
    CloseServiceHandle(m);
    puts(failures ? "FAIL SCM" : "PASS SCM 40");
    return failures != 0;
}
