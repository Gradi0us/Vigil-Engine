// Winsock loopback parity and wait-cost probe. No external connections.
// Build with <arch>-w64-mingw32-gcc -O2 -static client_events.c -lws2_32
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <string.h>
#define VERIFY(x) do { if (!(x)) { printf("ERR event line=%d error=%d\n", __LINE__, WSAGetLastError()); exit(2); } } while (0)
static int errors;
static long events(SOCKET s, WSAEVENT ev, DWORD ms) {
    DWORD r = WSAWaitForMultipleEvents(1, &ev, FALSE, ms, FALSE);
    WSANETWORKEVENTS n = {0};
    VERIFY(r == WSA_WAIT_EVENT_0 || r == WSA_WAIT_TIMEOUT);
    VERIFY(!WSAEnumNetworkEvents(s, ev, &n));
    if (r == WSA_WAIT_TIMEOUT && n.lNetworkEvents) errors++;
    return n.lNetworkEvents;
}
static uint64_t spent(void) {
    FILETIME create, exit, sys, user;
    ULARGE_INTEGER a, b;
    if (!GetThreadTimes(GetCurrentThread(), &create, &exit, &sys, &user)) return 0;
    memcpy(&a,&sys,8); memcpy(&b,&user,8);
    return (a.QuadPart + b.QuadPart)/10000;
}
static SOCKET listener;
static struct sockaddr_in address;
static void connect_case(int mode) {
    SOCKET s = socket(AF_INET, SOCK_STREAM, 0);
    WSAEVENT e = WSACreateEvent(), t = WSACreateEvent();
    VERIFY(s!=INVALID_SOCKET && e && t);
    long mask = FD_CONNECT|FD_WRITE|FD_READ|FD_CLOSE;
    if (mode == 1) VERIFY(!WSAEventSelect(s,e,mask));
    else if (mode == 2) { u_long one = 1; VERIFY(!ioctlsocket(s,FIONBIO,&one)); }
    int rc = connect(s,(struct sockaddr*)&address,sizeof address);
    VERIFY(!rc || (mode && WSAGetLastError()==WSAEWOULDBLOCK));
    SOCKET peer = accept(listener, NULL, NULL);
    VERIFY(peer!=INVALID_SOCKET);
    if (mode == 2) {
        fd_set err; FD_ZERO(&err); FD_SET(s,&err);
        struct timeval tv = {0,160000};
        uint64_t ts=GetTickCount64(), cpu=spent();
        rc = select(0, NULL, NULL, &err, &tv);
        cpu = spent()-cpu;
        printf("QA event except_only rc=%d elapsed_ms=%llu cpu_ms=%llu\n",rc,(unsigned long long)(GetTickCount64()-ts),(unsigned long long)cpu);
        VERIFY(!rc && !err.fd_count);
    }
    if (mode != 1) VERIFY(!WSAEventSelect(s,e,mask));
    long a = events(s,e,300);
    long a2 = events(s,e,45);
    VERIFY(send(s,"Z",1,0)==1);
    char ack;
    VERIFY(recv(peer,&ack,1,0)==1 && ack=='Z');
    long output = events(s,e,30);
    VERIFY(!WSAEventSelect(s,e,mask));
    long b = events(s,e,50);
    VERIFY(!WSAEventSelect(peer,t,mask));
    long c = events(peer,t,50);
    VERIFY(!WSAEventSelect(s,e,0));
    VERIFY(!WSAEventSelect(s,e,FD_CONNECT));
    long d = events(s,e,30);
    printf("QA event mode=%d first=%ld extra=%ld sent=%ld repeat=%ld peer=%ld again=%ld\n",mode,a,a2,output,b,c,d);
    if ((a|a2) != (FD_CONNECT|FD_WRITE) || (a&a2) || output || b || c != FD_WRITE || d) errors++;
    VERIFY(!WSAEventSelect(s,e,FD_READ|FD_CLOSE));
    VERIFY(send(peer,"XY",2,0)==2);
    long f=events(s,e,500);
    char v;
    VERIFY(recv(s,&v,1,0)==1 && v=='X');
    long g=events(s,e,500);
    VERIFY(recv(s,&v,1,0)==1 && v=='Y');
    VERIFY(!shutdown(peer,SD_SEND));
    long h=events(s,e,500);
    if (f!=FD_READ || g!=FD_READ || h!=FD_CLOSE) errors++;
    VERIFY(!closesocket(s) && !closesocket(peer));
    VERIFY(WSACloseEvent(e) && WSACloseEvent(t));
}

static void late(int change) {
    SOCKET s = socket(AF_INET, SOCK_STREAM, 0);
    WSAEVENT e = WSACreateEvent(), other = WSACreateEvent();
    VERIFY(s!=INVALID_SOCKET && e && other);
    VERIFY(!connect(s,(struct sockaddr*)&address,sizeof address));
    SOCKET peer = accept(listener, NULL, NULL);
    VERIFY(peer != INVALID_SOCKET);
    VERIFY(!WSAEventSelect(s,e,change ? FD_CONNECT|FD_WRITE : FD_READ));
    if (change) VERIFY(WSAWaitForMultipleEvents(1,&e,FALSE,500,FALSE)==WSA_WAIT_EVENT_0);
    VERIFY(!WSAEventSelect(s,other,FD_CONNECT|FD_WRITE));
    long switched = events(s,other,50);
    VERIFY(!WSAEventSelect(s,other,FD_CLOSE));
    VERIFY(!shutdown(peer, SD_SEND));
    long closed = events(s,other,500);
    VERIFY(!WSAEventSelect(s,other,FD_CLOSE));
    long again = events(s,other,50);
    printf("QA late change=%d switched=%ld close=%ld repeat=%ld\n",change,switched,closed,again);
    if (switched != (FD_CONNECT|FD_WRITE) || closed != FD_CLOSE || again) errors++;
    VERIFY(!closesocket(s) && !closesocket(peer));
    VERIFY(WSACloseEvent(e) && WSACloseEvent(other));
}

static void refused(void) {
    // Reserve a loopback port without listening. No outside destination.
    SOCKET unused = socket(AF_INET, SOCK_STREAM, 0);
    struct sockaddr_in a = address; a.sin_port = 0;
    VERIFY(unused != INVALID_SOCKET && !bind(unused,(struct sockaddr*)&a,sizeof a));
    int n = sizeof a;
    VERIFY(!getsockname(unused,(struct sockaddr*)&a,&n));
    SOCKET x = socket(AF_INET, SOCK_STREAM, 0);
    u_long one=1;
    VERIFY(x!=INVALID_SOCKET && !ioctlsocket(x,FIONBIO,&one));
    VERIFY(connect(x,(struct sockaddr*)&a,n)==SOCKET_ERROR && WSAGetLastError()==WSAEWOULDBLOCK);
    fd_set ef; FD_ZERO(&ef); FD_SET(x,&ef);
    struct timeval tv={4,0};
    VERIFY(select(0,NULL,NULL,&ef,&tv)==1 && ef.fd_count==1 && ef.fd_array[0]==x);
    int code=0; n=sizeof code;
    VERIFY(!getsockopt(x,SOL_SOCKET,SO_ERROR,(char*)&code,&n));
    printf("QA event refused=%d\n", code);
    if (code!=WSAECONNREFUSED) errors++;
    VERIFY(!closesocket(x) && !closesocket(unused));
}

int main(void) {
    WSADATA data;
    VERIFY(!WSAStartup(MAKEWORD(2,2),&data));
    listener = socket(AF_INET, SOCK_STREAM, 0);
    address.sin_family=AF_INET;
    address.sin_addr.s_addr=htonl(INADDR_LOOPBACK);
    VERIFY(listener!=INVALID_SOCKET && !bind(listener,(struct sockaddr*)&address,sizeof address));
    int len=sizeof address;
    VERIFY(!getsockname(listener,(struct sockaddr*)&address,&len) && !listen(listener,4));
    for(int i=0; i<3; ++i) connect_case(i);
    late(0); late(1);
    refused();
    VERIFY(!closesocket(listener));
    VERIFY(!WSACleanup());
    printf("QA event errors=%d\n", errors);
    return errors?1:0;
}
