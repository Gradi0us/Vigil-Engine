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
 HANDLE port=CreateIoCompletionPort((HANDLE)s,NULL,123,0);
 if(!port)return 3;
 for(int i=0;i<5;i++){
    OVERLAPPED ov={0},*done=NULL;
    char buf[2]={0};WSABUF b={2,buf};DWORD got=0,flags=0;
    ULONG_PTR key=0;
    int len=i==1||i==2?4:1;
    if(i==2||i==3){
      sendto(p,"abcd",len,0,(SOCKADDR*)&a,n);
      fd_set f;FD_ZERO(&f);FD_SET(s,&f);struct timeval t={2,0};
      if(select(0,&f,NULL,NULL,&t)!=1)return 4;
    }
    int r=WSARecv(s,&b,1,&got,&flags,&ov,NULL);
    int err=r?WSAGetLastError():0;
    if(i<2)sendto(p,"abcd",len,0,(SOCKADDR*)&a,n);
    if(i==4 && !CancelIoEx((HANDLE)s,&ov))return 5;
    BOOL ok=GetQueuedCompletionStatus(port,&got,&key,&done,2000);
    DWORD e=ok?0:GetLastError();
    DWORD bytes=0;
    BOOL ended=WSAGetOverlappedResult(s,&ov,&bytes,FALSE,&flags);
    DWORD status=ended?0:WSAGetLastError();
    printf("QA633 i=%d recv=%d queue=%lu key=%llu same=%d got=%lu status=%lu bytes=%lu flags=%lu\n",i,err,e,(unsigned long long)key,done==&ov,got,status,bytes,flags);
 }
 closesocket(s);closesocket(p);CloseHandle(port);WSACleanup();return 0;
}
