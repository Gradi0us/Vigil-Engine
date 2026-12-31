#include <winsock2.h>
#include <windows.h>
#include <winhttp.h>
#include <stdio.h>

static int delay;
static DWORD WINAPI finish(LPVOID arg) {
    SOCKET p=accept((SOCKET)arg,NULL,NULL);
    if(p==INVALID_SOCKET)return 3;
    char request[2048]; if(recv(p,request,sizeof(request),0)<=0){closesocket(p);return 2;}
    const char header[]="HTTP/1.1 200 OK\r\nContent-Length: 0\r\nConnection: close\r\n";
    if(send(p,header,sizeof(header)-1,0)<0)return 4;
    for(int i=0;i<10;i++) {
        Sleep(delay);
        if(send(p,"X-Test: 1\r\n",11,0)<0)return 1;
    }
    send(p,"\r\n",2,0);
    closesocket(p);return 0;
}
static int probe(int slow) {
    struct sockaddr_in a={0};
    a.sin_family=AF_INET; a.sin_addr.s_addr=htonl(INADDR_LOOPBACK);
    SOCKET l=socket(AF_INET,SOCK_STREAM,0);
    int len=sizeof(a);
    if(bind(l,(SOCKADDR*)&a,len)||listen(l,1)||getsockname(l,(SOCKADDR*)&a,&len))return 1;
    delay=slow?550:10;
    HANDLE t=CreateThread(NULL,0,finish,(LPVOID)l,0,NULL);
    if(!t)return 5;
    HINTERNET s=WinHttpOpen(L"VigilQA",WINHTTP_ACCESS_TYPE_NO_PROXY,NULL,NULL,0);
    HINTERNET c=WinHttpConnect(s,L"127.0.0.1",ntohs(a.sin_port),0);
    HINTERNET r=WinHttpOpenRequest(c,L"POST",L"/",NULL,NULL,NULL,0);
    DWORD ms=1400;
    if(!r||!WinHttpSetTimeouts(r,2000,2000,2000,1000)||
       !WinHttpSetOption(r,WINHTTP_OPTION_RECEIVE_RESPONSE_TIMEOUT,&ms,sizeof(ms))||
       !WinHttpSendRequest(r,NULL,0,NULL,0,0,0)){printf("e=%lu\n",GetLastError());return 2;}
    BOOL ok=WinHttpReceiveResponse(r,NULL);
    DWORD e=ok?0:GetLastError();
    printf("QA628 slow=%d ok=%d err=%lu\n",slow,ok,e);
    WaitForSingleObject(t,8000);CloseHandle(t);
    closesocket(l);
    WinHttpCloseHandle(r);WinHttpCloseHandle(c);WinHttpCloseHandle(s);
    return slow ? e!=ERROR_WINHTTP_TIMEOUT : !ok;
}
int main(void){
    WSADATA w;
    if(WSAStartup(MAKEWORD(2,2),&w))return 1;
    int a=probe(0),b=probe(1);
    WSACleanup();
    return a||b;
}
