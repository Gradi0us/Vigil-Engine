#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <stdio.h>
int main(void){
    WSADATA w;
    if(WSAStartup(0x202,&w))return 1;
    OVERLAPPED ov[8]={0};
    HANDLE cancel[8]={0};
    ADDRINFOEXW *res[8]={0}, hints={0};
    hints.ai_family=AF_INET;
    int ret[8],cancelled[8]={0},bad=0;
    for(int i=0;i<8;i++){
        ov[i].hEvent=CreateEventW(NULL,TRUE,FALSE,NULL);
        ret[i]=GetAddrInfoExW(L"sg-downloader-api.hoyoverse.com",L"443",NS_DNS,NULL,&hints,&res[i],NULL,&ov[i],NULL,&cancel[i]);
        if(i%2 && ret[i]==997 && cancel[i])cancelled[i]=GetAddrInfoExCancel(&cancel[i])==0;
    }
    for(int i=0;i<8;i++){
        if(ret[i]==997 && WaitForSingleObject(ov[i].hEvent,15000)!=0)ExitProcess(3);
        int end=ret[i]==997?GetAddrInfoExOverlappedResult(&ov[i]):ret[i];
        printf("QA631 i=%d cancel=%d end=%d res=%d\n",i,cancelled[i],end,res[i]!=NULL);
        if(!((!end && res[i])||(cancelled[i] && end==WSA_E_CANCELLED && !res[i])))bad++;
        if(res[i])FreeAddrInfoExW(res[i]);
        CloseHandle(ov[i].hEvent);
    }
    WSACleanup();return bad;
}
