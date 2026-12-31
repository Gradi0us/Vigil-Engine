#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <stdio.h>
static void probe(int i,PCWSTR name) {
    ADDRINFOEXW hints={0},*res=NULL;
    hints.ai_family=AF_INET;
    hints.ai_socktype=SOCK_STREAM;
    if(i==1) hints.ai_flags=AI_NUMERICHOST;
    OVERLAPPED ov={0};
    ov.hEvent=CreateEventW(NULL,TRUE,FALSE,NULL);
    HANDLE cancel=NULL;
    int ret=GetAddrInfoExW(name,L"443",NS_DNS,NULL,&hints,&res,NULL,&ov,NULL,&cancel);
    DWORD wait=WaitForSingleObject(ov.hEvent,ret==WSA_IO_PENDING?15000:100);
    if(ret==WSA_IO_PENDING && wait!=WAIT_OBJECT_0) ExitProcess(3);
    int end=GetAddrInfoExOverlappedResult(&ov);
    printf("QA630 i=%d ret=%d wait=%lu status=%llu end=%d res=%d\n",i,ret,wait,(unsigned long long)ov.Internal,end,res!=NULL);
    if(res)FreeAddrInfoExW(res);
    CloseHandle(ov.hEvent);
}
int main(void){
    WSADATA w;
    if(WSAStartup(0x202,&w))return 1;
    probe(0,L"127.0.0.1");
    probe(1,L"not.numeric.invalid");
    probe(2,L"sg-downloader-api.hoyoverse.com");
    WSACleanup();return 0;
}
