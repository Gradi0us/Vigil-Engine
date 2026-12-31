#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <wchar.h>

static const wchar_t *names[] = {
    L"Winmgmt",L"CryptSvc",L"RpcSs",L"RpcEptMapper",L"EventLog",L"PlugPlay",
    L"nsi",L"Dnscache",L"BFE",L"mpssvc",L"AudioSrv"
};

int main(void) {
    const wchar_t *db[] = {NULL, L"", L"ServicesActive", L"servicesactive", L"ServicesFailed", L"VigilMissingDb"};
    const DWORD expected[]={0,123,0,0,1065,123};
    int bad=0;
    for (int i=0; i<6; ++i) {
        SC_HANDLE m=OpenSCManagerW(NULL,db[i],SC_MANAGER_CONNECT);
        DWORD error=m?0:GetLastError();
        if(error!=expected[i] || !!m!=(expected[i]==0)) ++bad;
        printf("QA650 db=%d open=%d error=%lu\n",i,!!m,error);
        if (m) CloseServiceHandle(m);
    }
    SC_HANDLE failed=OpenSCManagerA(NULL,"servicesfailed",SC_MANAGER_CONNECT);
    DWORD code=failed?0:GetLastError();
    if (failed) CloseServiceHandle(failed);
    printf("QA650 ansi_failed=%lu\n",code);
    if(code!=1065) ++bad;
    SC_HANDLE manager=OpenSCManagerW(NULL,NULL,SC_MANAGER_CONNECT);
    if (!manager) return 1;
    for (unsigned i=0; i<sizeof names/sizeof names[0]; ++i) {
        wchar_t path[128];
        swprintf_s(path,128,L"SYSTEM\\CurrentControlSet\\Services\\%ls",names[i]);
        DWORD regtype=0,n=sizeof regtype;
        LSTATUS reg=RegGetValueW(HKEY_LOCAL_MACHINE,path,L"Type",RRF_RT_REG_DWORD,NULL,&regtype,&n);
        SC_HANDLE svc=OpenServiceW(manager,names[i],SERVICE_QUERY_STATUS);
        DWORD err=svc?0:GetLastError(), need=0;
        SERVICE_STATUS_PROCESS st={0};
        if (svc) {
            if (!QueryServiceStatusEx(svc,SC_STATUS_PROCESS_INFO,(BYTE*)&st,sizeof st,&need)) err=GetLastError();
            CloseServiceHandle(svc);
        }
        printf("SERVICE name=%ls error=%lu state=%lu type=%lu registry_error=%ld registry_type=%lu\n",names[i],err,st.dwCurrentState,st.dwServiceType,reg,regtype);
    }
    SC_HANDLE absent=OpenServiceW(manager,L"VigilQA650MissingService",SERVICE_QUERY_STATUS);
    DWORD status=absent?0:GetLastError();
    if (absent) CloseServiceHandle(absent);
    CloseServiceHandle(manager);
    printf("QA650 missing=%lu\n",status);
    return bad || status!=ERROR_SERVICE_DOES_NOT_EXIST;
}
