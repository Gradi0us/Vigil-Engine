#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <winhttp.h>
#include <stdio.h>

static int resolve(int family){
    struct addrinfo hint={0}, *a=NULL;
    hint.ai_family=family;
    hint.ai_socktype=SOCK_STREAM;
    int err=getaddrinfo("sg-downloader-api.hoyoverse.com","443",&hint,&a);
    int ok=!err && a && a->ai_family==family;
    printf("QA629 dns%d ok=%d err=%d\n",family==AF_INET?4:6,ok,err);
    if(a)freeaddrinfo(a);
    return ok;
}

static void inspect(HINTERNET h,const char *label){
    DWORD keys[]={WINHTTP_OPTION_RESOLVE_TIMEOUT,WINHTTP_OPTION_CONNECT_TIMEOUT,
                  WINHTTP_OPTION_SEND_TIMEOUT,WINHTTP_OPTION_RECEIVE_TIMEOUT};
    for(unsigned i=0;i<4;i++){
        DWORD ms=0,n=sizeof(ms);
        BOOL ok=WinHttpQueryOption(h,keys[i],&ms,&n);
        printf("QA629 %s key=%lu ms=%lu err=%lu\n",label,keys[i],ms,ok?0:GetLastError());
    }
}

static int fetch(int pass){
    HINTERNET s=WinHttpOpen(L"VigilQA/1",WINHTTP_ACCESS_TYPE_NO_PROXY,NULL,NULL,0);
    if(!s)return 0;
    if(pass==1){
        BOOL ok=WinHttpSetTimeouts(s,-2,4000,5000,6000);
        printf("QA629 invalid ok=%d err=%lu\n",!!ok,ok?0:GetLastError());
    }
    BOOL ok=WinHttpSetTimeouts(s,3000,4000,5000,6000);
    if(pass==1)inspect(s,"session");
    HINTERNET c=ok?WinHttpConnect(s,L"sg-downloader-api.hoyoverse.com",443,0):NULL;
    HINTERNET r=c?WinHttpOpenRequest(c,L"GET",L"/downloader/sophon/api/getParamsConfig",NULL,NULL,NULL,WINHTTP_FLAG_SECURE):NULL;
    if(pass==1&&r)inspect(r,"request");
    DWORD status=0,n=sizeof(status),bytes=0;
    ok=r&&WinHttpSendRequest(r,NULL,0,NULL,0,0,0)&&WinHttpReceiveResponse(r,NULL)&&
       WinHttpQueryHeaders(r,WINHTTP_QUERY_STATUS_CODE|WINHTTP_QUERY_FLAG_NUMBER,NULL,&status,&n,NULL);
    int eof=0;
    while(ok&&bytes<65536){
        char buf[256];DWORD got=0;
        ok=WinHttpReadData(r,buf,sizeof(buf),&got);
        if(!ok)break;
        if(!got){eof=1;break;}
        bytes+=got;
    }
    printf("QA629 https%d status=%lu body=%d eof=%d err=%lu\n",pass,status,bytes>0,eof,ok?0:GetLastError());
    if(r)WinHttpCloseHandle(r);
    if(c)WinHttpCloseHandle(c);
    WinHttpCloseHandle(s);
    return ok&&status==200&&bytes&&eof;
}
int main(void){
    WSADATA w;
    if(WSAStartup(0x202,&w))return 2;
    int v4=resolve(AF_INET),v6=resolve(AF_INET6);
    int first=fetch(1),second=fetch(2);
    WSACleanup();
    return (v4||v6)&&first&&second?0:1;
}

