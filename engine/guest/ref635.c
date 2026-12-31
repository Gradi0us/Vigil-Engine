#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <windows.h>
#include <stdio.h>
int main(void){
 WSADATA w;if(WSAStartup(0x202,&w))return 1;
 SOCKET l=socket(AF_INET,SOCK_STREAM,0),s=socket(AF_INET,SOCK_STREAM,0);
 SOCKADDR_IN a={0};int n=sizeof(a);a.sin_family=AF_INET;a.sin_addr.s_addr=htonl(INADDR_LOOPBACK);
 if(bind(l,(SOCKADDR*)&a,n)||getsockname(l,(SOCKADDR*)&a,&n)||listen(l,1)||connect(s,(SOCKADDR*)&a,n))return 2;
 SOCKET p=accept(l,NULL,NULL);
 HANDLE port=CreateIoCompletionPort((HANDLE)s,NULL,123,0);
 if(!port||p==INVALID_SOCKET)return 3;
 OVERLAPPED ov={0},*done=NULL;char buf[16]={0};WSABUF b={0,buf};DWORD got=0,flags=0;ULONG_PTR key=0;
 int r=WSARecv(s,&b,1,&got,&flags,&ov,NULL);
 int err=r?WSAGetLastError():0;
 BOOL early=GetQueuedCompletionStatus(port,&got,&key,&done,100);
 DWORD e=early?0:GetLastError();
 printf("QA635 recv=%d early=%d err=%lu\n",err,early,e);
 send(p,"abc",3,0);
 BOOL ok=GetQueuedCompletionStatus(port,&got,&key,&done,2000);
 printf("QA635 ok=%d same=%d got=%lu\n",ok,done==&ov,got);
 int size=recv(s,buf,sizeof(buf),0);
 printf("QA635 data=%d\n",size);
 closesocket(s);closesocket(p);closesocket(l);CloseHandle(port);WSACleanup();
 return !ok||early||got||size!=3;
}
