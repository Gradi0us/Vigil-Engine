#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <windows.h>
#include <stdio.h>
#define CHECK(x) do { if (!(x)) { printf("FAIL line=%d err=%d\n", __LINE__, WSAGetLastError()); return 1; } } while (0)
int main(void) {
    WSADATA w;
    CHECK(!WSAStartup(0x202,&w));
    SOCKET listener=socket(AF_INET,SOCK_STREAM,0),client=socket(AF_INET,SOCK_STREAM,0);
    SOCKADDR_IN a={0}; int n=sizeof(a);
    a.sin_family=AF_INET;a.sin_addr.s_addr=htonl(INADDR_LOOPBACK);
    CHECK(!bind(listener,(SOCKADDR*)&a,n) && !getsockname(listener,(SOCKADDR*)&a,&n));
    CHECK(!listen(listener,1)&&!connect(client,(SOCKADDR*)&a,n));
    SOCKET server=accept(listener,NULL,NULL);
    CHECK(server!=INVALID_SOCKET);
    closesocket(listener);
    WSAEVENT ev=WSACreateEvent();
    WSANETWORKEVENTS events;
    char data[4096]={0};
    WSABUF buf={sizeof(data),data};
    DWORD flags=0,count=0;
    WSASetLastError(10035);
    CHECK(!WSAEventSelect(client,ev,FD_READ|FD_CLOSE));
    int es=WSAGetLastError();
    CHECK(WSARecv(client,&buf,1,&count,&flags,NULL,NULL)==SOCKET_ERROR && WSAGetLastError()==WSAEWOULDBLOCK);
    CHECK(send(server,data,4023,0)==4023);
    CHECK(WSAWaitForMultipleEvents(1,&ev,FALSE,3000,FALSE)==0);
    WSASetLastError(10035);
    CHECK(!WSAEnumNetworkEvents(client,ev,&events) && (events.lNetworkEvents&FD_READ));
    int en=WSAGetLastError();
    WSASetLastError(10035);
    CHECK(!WSARecv(client,&buf,1,&count,&flags,NULL,NULL) && count);
    int rx=WSAGetLastError();
    CHECK(count<=4023);
    for (DWORD left=4023-count;left;) {
        int got=recv(client,data,(int)left,0);
        if(got==SOCKET_ERROR && WSAGetLastError()==WSAEWOULDBLOCK) {
            CHECK(WSAWaitForMultipleEvents(1,&ev,FALSE,3000,FALSE)==0);
            CHECK(!WSAEnumNetworkEvents(client,ev,&events));
            continue;
        }
        CHECK(got>0);
        left-=(DWORD)got;
    }
    CHECK(!WSAEnumNetworkEvents(client,ev,&events));
    WSASetLastError(10035);
    CHECK(!WSASend(client,&buf,1,&count,0,NULL,NULL) && count);
    int tx=WSAGetLastError();
    WSAOVERLAPPED ov={0}; ov.hEvent=WSACreateEvent();
    CHECK(ov.hEvent);
    WSASetLastError(10035);
    int r=WSASend(client,&buf,1,&count,0,&ov,NULL);
    int otx=WSAGetLastError();
    CHECK(!r || otx==WSA_IO_PENDING);
    CHECK(WSAWaitForMultipleEvents(1,&ov.hEvent,FALSE,3000,FALSE)==0);
    CHECK(WSAResetEvent(ov.hEvent));
    CHECK(send(server,data,8,0)==8);
    CHECK(WSAWaitForMultipleEvents(1,&ev,FALSE,3000,FALSE)==0);
    WSASetLastError(10035);
    r=WSARecv(client,&buf,1,&count,&flags,&ov,NULL);
    int orx=WSAGetLastError();
    CHECK(!r || orx==WSA_IO_PENDING);
    CHECK(WSAWaitForMultipleEvents(1,&ov.hEvent,FALSE,3000,FALSE)==0);
    WSACloseEvent(ov.hEvent);
    printf("QA664 ov_send=%d ov_recv=%d\n",otx,orx);
    printf("QA664 select=%d enum=%d recv=%d send=%d\n",es,en,rx,tx);
    closesocket(client);closesocket(server);WSACloseEvent(ev);WSACleanup();
    return (es || en || rx || tx || otx || orx) ? 2 : 0;
}
