// Loopback only. No DNS or external endpoints. cl /O2 /MT ref187net.c
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
#include <stdio.h>
#include <string.h>
#pragma comment(lib,"ws2_32.lib")

static unsigned rows;
static void emit(const char *group,int size,const char *label,int value) {
    printf("CASE net187.%s%d.%s %d\n",group,size,label,value);
    ++rows;
}
static int ready(SOCKET s,int writing,int wait) {
    fd_set f;
    struct timeval t={wait,0};
    FD_ZERO(&f);
    FD_SET(s,&f);
    return select(0,writing?NULL:&f,writing?&f:NULL,NULL,&t);
}
static int nonblock(SOCKET s) {
    u_long value=1;
    return ioctlsocket(s,FIONBIO,&value);
}
static int empty(SOCKET s) {
    char b;
    int n=recv(s,&b,1,0);
    return n==SOCKET_ERROR?WSAGetLastError():n;
}
static int local(SOCKET s,struct sockaddr_in *a) {
    int len=sizeof(*a);
    memset(a,0,sizeof(*a));
    a->sin_family=AF_INET;
    a->sin_addr.s_addr=htonl(INADDR_LOOPBACK);
    if (bind(s,(SOCKADDR *)a,len)) return 0;
    return !getsockname(s,(SOCKADDR *)a,&len) && a->sin_port &&
           a->sin_addr.s_addr==htonl(INADDR_LOOPBACK);
}
static int transfer(int tcp,int size) {
    int type=tcp?SOCK_STREAM:SOCK_DGRAM;
    SOCKET a=socket(AF_INET,type,0), b=socket(AF_INET,type,0), peer=INVALID_SOCKET;
    struct sockaddr_in target,source,from;
    int ok=0,len=sizeof(from);
    char data[4096],buf[4096];
    for(int i=0;i<size;i++) data[i]=(char)(size+37*i);
    if(a==INVALID_SOCKET || b==INVALID_SOCKET || !local(a,&target) ||
       !local(b,&source) || nonblock(a) || nonblock(b)) goto done;
    if(tcp) {
        if(listen(a,1)) goto done;
        int rc=connect(b,(SOCKADDR *)&target,sizeof(target));
        if(rc && WSAGetLastError()!=WSAEWOULDBLOCK) goto done;
        emit("tcp",size,"connected",ready(b,1,2));
        int error=-1,n=sizeof(error);
        emit("tcp",size,"so_error",getsockopt(b,SOL_SOCKET,SO_ERROR,(char *)&error,&n)?-1:error);
        if(ready(a,0,2)!=1) goto done;
        peer=accept(a,(SOCKADDR *)&from,&len);
        if(peer==INVALID_SOCKET || nonblock(peer)) goto done;
        emit("tcp",size,"peer",from.sin_port==source.sin_port && from.sin_addr.s_addr==source.sin_addr.s_addr);
        emit("tcp",size,"wouldblock",empty(peer));
        emit("tcp",size,"idle",ready(peer,0,0));
        emit("tcp",size,"send",send(b,data,size,0));
        emit("tcp",size,"readable",ready(peer,0,2));
        int used=0;
        while(used<size && ready(peer,0,2)==1) {
            int got=recv(peer,buf+used,size-used,0);
            if(got<=0) break;
            used+=got;
        }
        emit("tcp",size,"content",used==size && !memcmp(buf,data,size));
        emit("tcp",size,"drained",empty(peer));
        int ended=!shutdown(b,SD_SEND) && ready(peer,0,2)==1 && recv(peer,buf,1,0)==0;
        emit("tcp",size,"eof",ended);
    } else {
        emit("udp",size,"wouldblock",empty(a));
        emit("udp",size,"idle",ready(a,0,0));
        emit("udp",size,"sendto",sendto(b,data,size,0,(SOCKADDR *)&target,sizeof(target)));
        emit("udp",size,"readable",ready(a,0,2));
        u_long bytes=0;
        emit("udp",size,"available",ioctlsocket(a,FIONREAD,&bytes)?-1:(int)bytes);
        int got=recv(a,buf,sizeof(buf),MSG_PEEK);
        emit("udp",size,"peek",got==size && !memcmp(data,buf,size));
        emit("udp",size,"after_peek",ready(a,0,0));
        got=recvfrom(a,buf,sizeof(buf),0,(SOCKADDR *)&from,&len);
        emit("udp",size,"source",got>=0 && from.sin_port==source.sin_port && from.sin_addr.s_addr==source.sin_addr.s_addr);
        emit("udp",size,"content",got==size && !memcmp(data,buf,size));
        emit("udp",size,"drained",empty(a));
    }
    ok=1;
done:
    if(peer!=INVALID_SOCKET) closesocket(peer);
    if(b!=INVALID_SOCKET) closesocket(b);
    if(a!=INVALID_SOCKET) closesocket(a);
    return ok;
}
int main(void) {
    WSADATA data;
    if(WSAStartup(MAKEWORD(2,2),&data)) return 2;
    static const int sizes[]={1,255,1460,4096};
    int rc=0;
    for(int i=0;i<4;i++) {
        if(!transfer(0,sizes[i]) || !transfer(1,sizes[i])) { rc=3; break; }
    }
    WSACleanup();
    return rc?rc:rows==80?0:4;
}
