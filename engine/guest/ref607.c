#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <stdio.h>

static void probe(SOCKET socket_id, const char *label, short events) {
    WSAPOLLFD p = {socket_id, events, 0};
    int n = WSAPoll(&p, 1, 0);
    printf("QA607 %s n=%d err=%d flags=%x\n", label, n, n < 0 ? WSAGetLastError() : 0, (unsigned short)p.revents);
}

int main(void) {
    WSADATA w;
    if (WSAStartup(MAKEWORD(2,2), &w)) return 1;
    SOCKET listener=socket(AF_INET,SOCK_STREAM,0), client=socket(AF_INET,SOCK_STREAM,0);
    struct sockaddr_in addr={0};
    addr.sin_family=AF_INET;
    addr.sin_addr.s_addr=htonl(INADDR_LOOPBACK);
    int len=sizeof addr;
    if (bind(listener,(SOCKADDR*)&addr,len) || listen(listener,1) || getsockname(listener,(SOCKADDR*)&addr,&len)) return 2;
    u_long nonblock=1;
    if (ioctlsocket(client,FIONBIO,&nonblock))return 3;
    int rc=connect(client,(SOCKADDR*)&addr,len);
    printf("QA607 connect=%d err=%d\n",rc,rc?WSAGetLastError():0);
    fd_set readers,writers;
    FD_ZERO(&readers);FD_ZERO(&writers);FD_SET(listener,&readers);FD_SET(client,&writers);
    struct timeval tv={2,0};
    if(select(0,&readers,NULL,NULL,&tv)!=1 || select(0,NULL,&writers,NULL,&tv)!=1)return 4;
    SOCKET peer=accept(listener,NULL,NULL);
    if (peer==INVALID_SOCKET)return 5;
    int so=-1;
    len=sizeof so;
    rc=getsockopt(client,SOL_SOCKET,SO_ERROR,(char*)&so,&len);
    printf("QA607 so_error=%d val=%d len=%d\n",rc,so,len);
    probe(client,"empty",POLLIN|POLLOUT);
    probe(client,"pri",POLLPRI);
    probe(client,"negative",-1);
    probe(client,"err",POLLERR);
    probe(INVALID_SOCKET,"invalid",POLLRDNORM);
    probe(0x777770,"missing",POLLRDNORM);
    if(send(peer,"abc",3,0)!=3)return 6;
    FD_ZERO(&readers);FD_SET(client,&readers);
    if(select(0,&readers,NULL,NULL,&tv)!=1)return 7;
    probe(client,"data",POLLIN|POLLOUT);
    probe(client,"band",POLLRDBAND);
    probe(client,"bandwrite",POLLWRBAND);
    u_long avail=0;
    rc=ioctlsocket(client,FIONREAD,&avail);
    printf("QA607 avail=%lu rc=%d\n",avail,rc);
    char buf[4]={0};
    printf("QA607 peek=%d\n",recv(client,buf,3,MSG_PEEK));
    printf("QA607 recv=%d\n",recv(client,buf,3,0));
    rc=recv(client,buf,3,0);
    printf("QA607 pending=%d err=%d\n",rc,rc<0?WSAGetLastError():0);
    shutdown(peer,SD_SEND);
    FD_ZERO(&readers);FD_SET(client,&readers);
    if(select(0,&readers,NULL,NULL,&tv)!=1)return 8;
    probe(client,"shutdown",POLLIN|POLLOUT);
    printf("QA607 eof=%d\n",recv(client,buf,3,0));
    closesocket(client);closesocket(peer);closesocket(listener);WSACleanup();
    return 0;
}
