/* MinGW -O2 -Wall -Wextra -Werror -static client_gsnetevents.c -lws2_32
 * No external service. Drive connect, fragmented response, FIN and reply
 * deterministically from one thread. A short receive must re-arm FD_READ.
 * The sender does not queue the next fragment until this one is consumed. */
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <windows.h>
#include <stdio.h>
#include <string.h>

static int checks, errors;
static const char *phase;
#define CHECK(x) do { ++checks; if (!(x)) { \
    printf("FAIL phase=%s line=%d wsa=%d %s\n",phase,__LINE__,WSAGetLastError(),#x); \
    ++errors; } } while (0)
#define NEED(x) do { int before=errors; CHECK(x); if (errors!=before) goto done; } while (0)
#define WAIT_MS 1500

/* Enumerating with the handle consumes both the record and the signal. */
static void notice(SOCKET s, WSAEVENT event, long mask, int bit) {
    WSANETWORKEVENTS net={0};
    DWORD status=WSAWaitForMultipleEvents(1,&event,FALSE,WAIT_MS,FALSE);
    int r=WSAEnumNetworkEvents(s,event,&net);
    printf("phase=%s wait=%lu events=%ld expected=%ld code=%d\n",
        phase,(unsigned long)status,net.lNetworkEvents,mask,net.iErrorCode[bit]);
    CHECK(status==WSA_WAIT_EVENT_0);
    CHECK(!r && net.lNetworkEvents==mask);
    CHECK(net.iErrorCode[bit]==0);
    CHECK(WSAWaitForMultipleEvents(1,&event,FALSE,0,FALSE)==WSA_WAIT_TIMEOUT);
    CHECK(!WSAEnumNetworkEvents(s,event,&net) && net.lNetworkEvents==0);
}

static int readable(SOCKET s) {
    fd_set f;
    struct timeval t={1,500000};
    FD_ZERO(&f);
    FD_SET(s,&f);
    return select(0,&f,NULL,NULL,&t)==1 && f.fd_count==1 && f.fd_array[0]==s;
}

int main(void) {
    static const char response[]="HTTP/1.1 200 OK\r\nContent-Length: 2\r\n\r\n{}";
    static const int ends[]={1,8,17,34,38,39,(int)sizeof(response)-1};
    WSADATA w;
    SOCKET listener=INVALID_SOCKET,client=INVALID_SOCKET,peer=INVALID_SOCKET;
    WSAEVENT event=WSA_INVALID_EVENT;
    SOCKADDR_IN a={0};
    int addrlen=sizeof a,started=0,i,offset=0,r,err;
    char payload[sizeof(response)]={0},c=0;
    phase="listen";
    NEED(!WSAStartup(MAKEWORD(2,2),&w));
    started=1;
    listener=socket(AF_INET,SOCK_STREAM,IPPROTO_TCP);
    NEED(listener!=INVALID_SOCKET);
    a.sin_family=AF_INET;
    a.sin_addr.s_addr=htonl(INADDR_LOOPBACK);
    NEED(!bind(listener,(SOCKADDR*)&a,addrlen));
    NEED(!getsockname(listener,(SOCKADDR*)&a,&addrlen) && a.sin_port);
    NEED(!listen(listener,1));
    phase="connect";
    client=socket(AF_INET,SOCK_STREAM,IPPROTO_TCP);
    NEED(client!=INVALID_SOCKET);
    event=WSACreateEvent();
    NEED(event!=WSA_INVALID_EVENT);
    NEED(!WSAEventSelect(client,event,FD_CONNECT|FD_READ|FD_CLOSE));
    r=connect(client,(SOCKADDR*)&a,addrlen);
    err=WSAGetLastError();
    NEED(r==0 || (r==SOCKET_ERROR && err==WSAEWOULDBLOCK));
    notice(client,event,FD_CONNECT,FD_CONNECT_BIT);
    NEED(readable(listener));
    peer=accept(listener,NULL,NULL);
    NEED(peer!=INVALID_SOCKET);
    phase="empty";
    CHECK(recv(client,&c,1,0)==SOCKET_ERROR && WSAGetLastError()==WSAEWOULDBLOCK);
    for (i=0;i<(int)(sizeof ends/sizeof ends[0]);++i) {
        int length=ends[i]-offset;
        phase="fragment";
        NEED(send(peer,response+offset,length,0)==length);
        notice(client,event,FD_READ,FD_READ_BIT);
        /* Never assume a single send maps to a single receive. Read one
         * byte at a time to exercise re-arming with queued or arriving data. */
        while (offset<ends[i]) {
            NEED(recv(client,payload+offset,1,0)==1);
            CHECK(payload[offset]==response[offset]);
            ++offset;
            phase="rearmed";
            if (offset<ends[i]) notice(client,event,FD_READ,FD_READ_BIT);
        }
        phase="drained";
        CHECK(WSAWaitForMultipleEvents(1,&event,FALSE,0,FALSE)==WSA_WAIT_TIMEOUT);
        CHECK(recv(client,&c,1,0)==SOCKET_ERROR && WSAGetLastError()==WSAEWOULDBLOCK);
    }
    CHECK(!memcmp(payload,response,sizeof response));
    phase="fin";
    NEED(!shutdown(peer,SD_SEND));
    notice(client,event,FD_CLOSE,FD_CLOSE_BIT);
    CHECK(recv(client,&c,1,0)==0);
    CHECK(recv(client,&c,1,0)==0);
    CHECK(WSAWaitForMultipleEvents(1,&event,FALSE,10,FALSE)==WSA_WAIT_TIMEOUT);
    phase="half-close";
    NEED(send(client,"!",1,0)==1);
    NEED(readable(peer));
    CHECK(recv(peer,&c,1,0)==1 && c=='!');
    NEED(!shutdown(client,SD_SEND));
    NEED(readable(peer));
    CHECK(recv(peer,&c,1,0)==0);
done:
    phase="cleanup";
    if (peer!=INVALID_SOCKET) CHECK(!closesocket(peer));
    if (client!=INVALID_SOCKET) CHECK(!closesocket(client));
    if (listener!=INVALID_SOCKET) CHECK(!closesocket(listener));
    if (event!=WSA_INVALID_EVENT) CHECK(WSACloseEvent(event));
    if (started) CHECK(!WSACleanup());
    printf("gsnetevents bits=%d checks=%d errors=%d\n",(int)(sizeof(void*)*8),checks,errors);
    return errors?1:0;
}
