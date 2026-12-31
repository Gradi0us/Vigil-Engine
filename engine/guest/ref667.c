// cl /nologo /MT /O2 /W4 /WX engine\guest\ref667.c ws2_32.lib
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <windows.h>
#include <stdio.h>
#include <string.h>

#define CHECK(x) do { if (!(x)) { printf("FAIL667 session=%d line=%d err=%d\n",i,__LINE__,WSAGetLastError());return 1; } } while(0)
int main(void) {
    WSADATA w;
    int i = 0;
#ifdef QA_FRAGMENTED
    int extra_read = 0;
#ifdef QA_PEEK_WAIT
#define LABEL "QA675"
#else
#define LABEL "QA674"
#endif
#endif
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
    for (i = 0; i < 10000; ++i) {
        SOCKET client = socket(AF_INET,SOCK_STREAM,IPPROTO_TCP);
        CHECK(client != INVALID_SOCKET);
        CHECK(!connect(client,(SOCKADDR *)&a,n));
        SOCKET server = accept(listener,NULL,NULL);
        CHECK(server != INVALID_SOCKET);
        char request = (char)(i & 255), received = 0;
        CHECK(send(client,&request,1,0)==1);
        CHECK(recv(server,&received,1,0)==1 && received==request);
        WSAEVENT event = WSACreateEvent();
        CHECK(event != WSA_INVALID_EVENT);
        CHECK(!WSAEventSelect(client,event,FD_READ|FD_CLOSE));
#ifdef QA_FRAGMENTED
        // Force two distinct TCP deliveries. A peek must leave the data readable.
        char reply[4023], buf[17408];
        memset(reply,received,sizeof(reply));
        for (int j=0;j<2;++j) {
            int size=j ? 1183 : 2840;
            CHECK(recv(client,buf,1,MSG_PEEK)==SOCKET_ERROR && WSAGetLastError()==WSAEWOULDBLOCK);
            CHECK(send(server,reply,size,0)==size);
            int total=0;
            while (total<size) {
                WSANETWORKEVENTS ready={0};
                CHECK(WaitForSingleObject(event,3000)==WAIT_OBJECT_0);
                CHECK(!WSAEnumNetworkEvents(client,event,&ready));
                // A previous consuming recv can leave a signalled event with
                // no pending bits (ref676). Still require the next FD_READ.
                if (!ready.lNetworkEvents) {
                    CHECK(WaitForSingleObject(event,3000)==WAIT_OBJECT_0);
                    CHECK(!WSAEnumNetworkEvents(client,event,&ready));
                }
                CHECK((ready.lNetworkEvents&FD_READ) && !ready.iErrorCode[FD_READ_BIT]);
                CHECK(recv(client,buf,1,MSG_PEEK)==1 && buf[0]==received);
#ifdef QA_PEEK_WAIT
                CHECK(WaitForSingleObject(event,100)==WAIT_OBJECT_0);
                CHECK(!WSAEnumNetworkEvents(client,event,&ready));
                CHECK(ready.lNetworkEvents==FD_READ);
#endif
                int got=recv(client,buf,sizeof(buf),0);
                CHECK(got>0 && got<=size-total && !memcmp(reply,buf,got));
                total+=got;
            }
        }
#else
        char reply[2] = {received,(char)(i >> 8)};
        CHECK(send(server,reply,2,0)==2);
        for (int j=0;j<2;++j) {
            WSANETWORKEVENTS ev = {0};
            CHECK(WaitForSingleObject(event,3000)==WAIT_OBJECT_0);
            CHECK(!WSAEnumNetworkEvents(client,event,&ev));
            CHECK((ev.lNetworkEvents&FD_READ) && !ev.iErrorCode[FD_READ_BIT]);
            CHECK(recv(client,&received,1,0)==1 && received==reply[j]);
        }
#endif
        CHECK(!shutdown(server,SD_SEND));
        WSANETWORKEVENTS ev = {0};
        CHECK(WaitForSingleObject(event,3000)==WAIT_OBJECT_0);
        CHECK(!WSAEnumNetworkEvents(client,event,&ev));
#ifdef QA_FRAGMENTED
        // A consuming recv after MSG_PEEK may retire FD_READ while the
        // event remains signaled (QA676). Still require a real FD_CLOSE.
        if (!ev.lNetworkEvents || (ev.lNetworkEvents==FD_READ && !ev.iErrorCode[FD_READ_BIT])) {
            extra_read+=!!(ev.lNetworkEvents&FD_READ);
            CHECK(WaitForSingleObject(event,3000)==WAIT_OBJECT_0);
            CHECK(!WSAEnumNetworkEvents(client,event,&ev));
        }
#endif
        CHECK((ev.lNetworkEvents&FD_CLOSE) && !ev.iErrorCode[FD_CLOSE_BIT]);
        CHECK(recv(client,&received,1,0)==0);
        CHECK(!closesocket(client));
        CHECK(!closesocket(server));
        CHECK(WSACloseEvent(event));
    }
    CHECK(!closesocket(listener));
    CHECK(!WSACleanup());
#ifdef QA_FRAGMENTED
    printf(LABEL " loopback=10000 fragments=20000 rx_bytes=40230000 eof=10000 extra_read=%d\n",extra_read);
#else
    puts("QA667 loopback=10000 tx_bytes=10000 rx_bytes=20000 rearmed=10000 eof=10000");
#endif
    return 0;
}
