#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <winhttp.h>
#include <stdio.h>
static int check(const char *host, LPCWSTR name){
    struct addrinfo *a=NULL;
    int dns=getaddrinfo(host,"443",NULL,&a);
    printf("NETCHECK host=%s dns=%d\n",host,dns);
    if(a)freeaddrinfo(a);
    HINTERNET s=WinHttpOpen(L"VigilQA/1",WINHTTP_ACCESS_TYPE_NO_PROXY,0,0,0);
    if(!s){
        printf("NETCHECK host=%s open_error=%lu\n",host,GetLastError());
        return 1;
    }
    WinHttpSetTimeouts(s,3000,4000,4000,5000);
    HINTERNET c=WinHttpConnect(s,name,443,0);
    HINTERNET r=c?WinHttpOpenRequest(c,L"GET",L"/",0,0,0,WINHTTP_FLAG_SECURE):NULL;
    DWORD status=0,n=sizeof status;
    BOOL ok=r && WinHttpSendRequest(r,0,0,0,0,0,0) && WinHttpReceiveResponse(r,0) &&
        WinHttpQueryHeaders(r,WINHTTP_QUERY_STATUS_CODE|WINHTTP_QUERY_FLAG_NUMBER,0,&status,&n,0);
    DWORD err=ok?0:GetLastError();
    printf("NETCHECK host=%s https=%lu error=%lu\n",host,status,err);
    if(r)WinHttpCloseHandle(r);
    if(c)WinHttpCloseHandle(c);
    WinHttpCloseHandle(s);
    // Any final HTTP response proves transport, not application access.
    return dns || !ok || status < 200 || status > 599;
}
int main(void){
    WSADATA w;
    if(WSAStartup(0x202,&w))return 1;
    int failed=check("example.com",L"example.com");
    failed+=check("genshin.hoyoverse.com",L"genshin.hoyoverse.com");
    failed+=check("sg-hyp-api.hoyoverse.com",L"sg-hyp-api.hoyoverse.com");
    WSACleanup();
    return failed;
}
