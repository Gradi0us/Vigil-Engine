// cl /nologo /MT /O2 /W4 /WX engine\guest\ref673.c ws2_32.lib
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <windows.h>
#include <stdio.h>

#define CHECK(x) do { if (!(x)) { printf("FAIL673 line=%d err=%d\n",__LINE__,WSAGetLastError());return 1; } } while(0)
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
    char buf[8] = {0};
    CHECK(send(server,"abc",3,0)==3);
    CHECK(shutdown(server,SD_SEND)==0);
    int r=recv(client,buf,6,MSG_PEEK|MSG_WAITALL);
    CHECK(r==SOCKET_ERROR && WSAGetLastError()==WSAEOPNOTSUPP);
    u_long mode=1;
    CHECK(!ioctlsocket(client,FIONBIO,&mode));
    r=recv(client,buf,6,MSG_WAITALL);
    CHECK(r==SOCKET_ERROR && WSAGetLastError()==WSAEOPNOTSUPP);
    WSABUF b = {6,buf};
    DWORD got = 0, flags = MSG_WAITALL;
    r=WSARecv(client,&b,1,&got,&flags,NULL,NULL);
    CHECK(r==SOCKET_ERROR && WSAGetLastError()==WSAEOPNOTSUPP);
    mode=0;
    CHECK(!ioctlsocket(client,FIONBIO,&mode));
    CHECK(recv(client,buf,6,MSG_WAITALL)==3);
    CHECK(buf[0]=='a' && buf[1]=='b' && buf[2]=='c');
    CHECK(recv(client,buf,6,0)==0);
    CHECK(!closesocket(client));
    CHECK(!closesocket(server));
    CHECK(!closesocket(listener));
    CHECK(!WSACleanup());
    puts("QA673 peek_all=10045 nonblock_all=10045 wsa_all=10045 eof_partial=3");
    return 0;
}
