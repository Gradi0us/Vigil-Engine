// cl /nologo /MT /O2 /W4 /WX engine\guest\ref676.c ws2_32.lib
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <windows.h>
#include <stdio.h>
#define CHECK(x) do { if (!(x)) { printf("FAIL676 line=%d err=%d\n",__LINE__,WSAGetLastError());return 1; } } while(0)
int main(void) {
    WSADATA w;
    CHECK(!WSAStartup(MAKEWORD(2,2), &w));
    SOCKET listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    CHECK(listener != INVALID_SOCKET);
    SOCKADDR_IN a = {0};
    int n = sizeof(a);
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    CHECK(!bind(listener,(SOCKADDR *)&a,n));
    CHECK(!getsockname(listener,(SOCKADDR *)&a,&n) && a.sin_port);
    CHECK(!listen(listener,1));
    SOCKET client = socket(AF_INET,SOCK_STREAM,IPPROTO_TCP);
    CHECK(client != INVALID_SOCKET);
    CHECK(!connect(client,(SOCKADDR *)&a,n));
    SOCKET server = accept(listener,NULL,NULL);
    CHECK(server != INVALID_SOCKET);
    WSAEVENT event = WSACreateEvent();
    CHECK(event != WSA_INVALID_EVENT);
    CHECK(!WSAEventSelect(client,event,FD_READ|FD_CLOSE));
    WSANETWORKEVENTS ev = {0};
    char b;
    int stale=0, signal=0;
    WSAOVERLAPPED ov = {0};
    ov.hEvent = WSACreateEvent();
    CHECK(ov.hEvent != WSA_INVALID_EVENT);
    for(int i=0;i<100;++i) {
        CHECK(send(server,"A",1,0)==1);
        CHECK(WaitForSingleObject(event,2000)==WAIT_OBJECT_0);
        CHECK(!WSAEnumNetworkEvents(client,event,&ev) && ev.lNetworkEvents==FD_READ);
        CHECK(recv(client,&b,1,MSG_PEEK)==1 && b=='A');
        CHECK(WaitForSingleObject(event,2000)==WAIT_OBJECT_0);
        if(i%2) {
            WSABUF buf={1,&b};
            DWORD received=0, flags=0;
            CHECK(!WSARecv(client,&buf,1,&received,&flags,&ov,NULL) && received==1 && b=='A');
        } else CHECK(recv(client,&b,1,0)==1 && b=='A');
        signal+=WaitForSingleObject(event,0)==WAIT_OBJECT_0;
        CHECK(!WSAEnumNetworkEvents(client,event,&ev));
        stale+=!!(ev.lNetworkEvents&FD_READ);
    }
    printf("QA676 stale=%d signal=%d\n",stale,signal);
    CHECK(stale==0 && signal==100);
    CHECK(WSACloseEvent(ov.hEvent));
    CHECK(!closesocket(client));
    CHECK(!closesocket(server));
    CHECK(WSACloseEvent(event));
    CHECK(!closesocket(listener));
    CHECK(!WSACleanup());
    return 0;
}
