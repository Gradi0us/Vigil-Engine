/* MinGW -O2 -Wall -Wextra -Werror -static client_gsloop.c -lws2_32
 * Compare FIN and RST with the Windows TCP loopback provider. All endpoints
 * live in this process. No Internet access, names, or external resources. */
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>

static int checks, errors;
#define CHECK(x) do { ++checks; if (!(x)) { printf("FAIL line=%d err=%d %s\n",__LINE__,WSAGetLastError(),#x); ++errors; } } while(0)
#define NEED(x) do { int ok=!!(x); CHECK(ok); if (!ok) exit(2); } while (0)

static void ready(SOCKET s, unsigned readable) {
    fd_set r,w,x;
    FD_ZERO(&r); FD_ZERO(&w); FD_ZERO(&x);
    FD_SET(s,&r); FD_SET(s,&w); FD_SET(s,&x);
    struct timeval t={0,0};
    WSASetLastError(203);
    int count=select(0,&r,&w,&x,&t), error=WSAGetLastError();
    CHECK(count==(int)readable+1 && error==0);
    CHECK(r.fd_count==readable && (!readable || r.fd_array[0]==s));
    CHECK(w.fd_count==1 && w.fd_array[0]==s && !x.fd_count);
}
static void receive(SOCKET s, int flags, int expected, int ch, int expected_error) {
    char b=0;
    WSASetLastError(203);
    int n=recv(s,&b,1,flags), error=WSAGetLastError();
    if (n!=expected || error!=expected_error)
        printf("recv=%d flags=%d b=%d err=%d expected=%d/%d\n",n,flags,b,error,expected,expected_error);
    CHECK(n==expected && error==expected_error);
    if (n==1) CHECK(b==ch);
}
static void soerr(SOCKET s) {
    int e=-1,n=sizeof e;
    WSASetLastError(203);
    int r=getsockopt(s,SOL_SOCKET,SO_ERROR,(char*)&e,&n), error=WSAGetLastError();
    CHECK(!r && !error && n==sizeof e);
    CHECK(e==0);
}
static void notice(SOCKET s, WSAEVENT e, long expected, int why) {
    DWORD status=WSAWaitForMultipleEvents(1,&e,FALSE,expected?1500:0,FALSE);
    WSANETWORKEVENTS net={0};
    WSASetLastError(203);
    int r=WSAEnumNetworkEvents(s,e,&net), error=WSAGetLastError();
    CHECK(status==(expected?WSA_WAIT_EVENT_0:WSA_WAIT_TIMEOUT));
    CHECK(!r && !error && net.lNetworkEvents==expected);
    if (expected==FD_CLOSE) {
        printf("close event=%ld code=%d\n",net.lNetworkEvents,net.iErrorCode[FD_CLOSE_BIT]);
        CHECK(net.iErrorCode[FD_CLOSE_BIT]==why);
    }
    if (expected==FD_READ) CHECK(!net.iErrorCode[FD_READ_BIT]);
}
static void run(SOCKET l, SOCKADDR_IN address, int mode) {
    printf("case %d\n",mode);
    SOCKET s=socket(AF_INET,SOCK_STREAM,IPPROTO_TCP);
    NEED(s!=INVALID_SOCKET && !connect(s,(SOCKADDR*)&address,sizeof address));
    SOCKET peer=accept(l,NULL,NULL);
    NEED(peer!=INVALID_SOCKET);
    WSAEVENT e=WSACreateEvent();
    NEED(e!=WSA_INVALID_EVENT && !WSAEventSelect(s,e,FD_READ|FD_CLOSE));
    receive(s,0,SOCKET_ERROR,0,WSAEWOULDBLOCK);
    ready(s,0);
    if (!mode) {
        NEED(send(peer,"Az",2,0)==2);
        notice(s,e,FD_READ,0);
        receive(s,MSG_PEEK,1,'A',0);
        notice(s,e,FD_READ,0);
        receive(s,0,1,'A',0);
        notice(s,e,FD_READ,0);
        receive(s,0,1,'z',0);
        WSASetLastError(203);
        CHECK(!shutdown(peer,SD_SEND) && !WSAGetLastError());
    } else {
        struct linger linger={1,0};
        NEED(!setsockopt(peer,SOL_SOCKET,SO_LINGER,(char*)&linger,sizeof linger));
        NEED(!closesocket(peer));
    }
    notice(s,e,FD_CLOSE,mode?WSAECONNABORTED:0);
    ready(s,1);
    if (mode==2) soerr(s);
    for (int i=0;i<3;i++)
        receive(s,i?0:MSG_PEEK,mode?SOCKET_ERROR:0,0,mode?WSAECONNRESET:0);
    soerr(s);
    ready(s,1);
    notice(s,e,0,0);
    WSASetLastError(203);
    int n=send(s,"B",1,0), error=WSAGetLastError();
    CHECK(n==(mode?SOCKET_ERROR:1) && error==(mode?WSAECONNRESET:0));
    if (!mode) {
        CHECK(!shutdown(s,SD_SEND));
        ready(s,1);
        CHECK(!closesocket(peer));
    }
    WSASetLastError(203);
    CHECK(!closesocket(s) && !WSAGetLastError());
    CHECK(WSACloseEvent(e));
}
int main(void) {
    WSADATA data;
    NEED(!WSAStartup(MAKEWORD(2,2),&data));
    SOCKET l=socket(AF_INET,SOCK_STREAM,IPPROTO_TCP);
    SOCKADDR_IN a={0};
    a.sin_family=AF_INET;
    a.sin_addr.s_addr=htonl(INADDR_LOOPBACK);
    int n=sizeof a;
    NEED(l!=INVALID_SOCKET && !bind(l,(SOCKADDR*)&a,n));
    NEED(!getsockname(l,(SOCKADDR*)&a,&n) && a.sin_port && !listen(l,3));
    for(int i=0;i<3;i++) run(l,a,i);
    CHECK(!closesocket(l));
    CHECK(!WSACleanup());
    printf("gsloop bits=%d checks=%d errors=%d\n",(int)(sizeof(void*)*8),checks,errors);
    return errors?1:0;
}
