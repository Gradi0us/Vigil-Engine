#include <windows.h>
#include <stdio.h>

int main(void) {
    SC_HANDLE scm = OpenSCManagerW(NULL, NULL, SC_MANAGER_CONNECT);
    if (!scm) return 1;
    SC_HANDLE svc = OpenServiceW(scm, L"Winmgmt", SERVICE_QUERY_CONFIG | SERVICE_QUERY_STATUS);
    if (!svc) return 2;
    DWORD levels[] = {0,3,4,5,6,7,9,12,99};
    DWORD sizes[] = {0,3,4,4096};
    for (unsigned i=0; i<sizeof levels/sizeof levels[0]; ++i) {
        for (unsigned j=0; j<sizeof sizes/sizeof sizes[0]; ++j) {
            BYTE buf[4096]={0}; DWORD n=777;
            BOOL ok=QueryServiceConfig2W(svc,levels[i],sizes[j]?buf:NULL,sizes[j],&n);
            DWORD err=ok?0:GetLastError();
            printf("QA609 level=%lu cap=%lu ok=%d err=%lu bytes=%lu\n",levels[i],sizes[j],!!ok,err,n);
        }
    }
    CloseServiceHandle(svc);
    CloseServiceHandle(scm);
    return 0;
}
