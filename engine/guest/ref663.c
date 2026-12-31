#include <winsock2.h>
#include <windows.h>
#include <iphlpapi.h>
#include <windns.h>
#include <stdio.h>
static DWORD state(SC_HANDLE scm,const char *name) {
    SERVICE_STATUS s={0};
    SC_HANDLE h=OpenServiceA(scm,name,SERVICE_QUERY_STATUS);
    if(h){QueryServiceStatus(h,&s);CloseServiceHandle(h);}
    return s.dwCurrentState;
}
int main(void) {
    SC_HANDLE scm=OpenSCManagerA(NULL,NULL,SC_MANAGER_CONNECT);
    if(!scm)return 1;
    PDNS_RECORD a=NULL;
    DWORD e=DnsQuery_A("localhost",DNS_TYPE_A,DNS_QUERY_NO_WIRE_QUERY,NULL,&a,NULL);
    int dns=!e&&a&&a->wType==DNS_TYPE_A;
    if(a)DnsRecordListFree(a,DnsFreeRecordList);
    ULONG n=0;
    ULONG status=GetAdaptersAddresses(AF_UNSPEC,0,NULL,NULL,&n);
    int adapters=status==ERROR_BUFFER_OVERFLOW&&n>0;
    DWORD ds=state(scm,"Dnscache"),ns=state(scm,"nsi");
    CloseServiceHandle(scm);
    printf("QA663 local=%d adapters=%d dns=%lu nsi=%lu\n",dns,adapters,ds,ns);
    return !(dns&&adapters&&ds==4&&ns==4);
}
