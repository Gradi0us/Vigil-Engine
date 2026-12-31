#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <windows.h>
#include <stdio.h>
int main(void){
    WSADATA w;
    if(WSAStartup(0x202,&w))return 1;
    SOCKET s=socket(AF_INET,SOCK_DGRAM,0),p=socket(AF_INET,SOCK_DGRAM,0);
    SOCKADDR_IN a={0};int n=sizeof(a);
    a.sin_family=AF_INET;a.sin_addr.s_addr=htonl(INADDR_LOOPBACK);
    if(bind(s,(SOCKADDR*)&a,n)||getsockname(s,(SOCKADDR*)&a,&n))return 2;
    OVERLAPPED ov={0};ov.hEvent=CreateEventW(NULL,TRUE,FALSE,NULL);
    char buf[8]={0}; WSABUF b={8,buf}; DWORD got=0,flags=0;
    int start=WSARecv(s,&b,1,&got,&flags,&ov,NULL);
    int err=start?WSAGetLastError():0;
    printf("QA632 pending=%d\n",err);
    if(err!=WSA_IO_PENDING)return 3;
    sendto(p,"A",1,0,(SOCKADDR*)&a,n);
    if(WaitForSingleObject(ov.hEvent,3000)||!WSAGetOverlappedResult(s,&ov,&got,FALSE,&flags)||got!=1||buf[0]!='A')return 4;
    ResetEvent(ov.hEvent);
    if(WSAEventSelect(s,ov.hEvent,FD_READ))return 5;
    sendto(p,"B",1,0,(SOCKADDR*)&a,n);
    WSANETWORKEVENTS ev={0};
    if(WaitForSingleObject(ov.hEvent,3000)||WSAEnumNetworkEvents(s,ov.hEvent,&ev)||!(ev.lNetworkEvents&FD_READ))return 6;
    if(WaitForSingleObject(ov.hEvent,0)!=WAIT_TIMEOUT)return 7;
    if(recv(s,buf,8,0)!=1||buf[0]!='B')return 8;
    printf("QA632 recv=1 read=1 reset=1\n");
    closesocket(s);closesocket(p);CloseHandle(ov.hEvent);WSACleanup();return 0;
}
