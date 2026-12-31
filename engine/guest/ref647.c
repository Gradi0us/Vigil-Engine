#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <windows.h>
#include <stdio.h>

#define CHECK(x) do { if (!(x)) {printf("FAIL line=%d err=%d\n",__LINE__,WSAGetLastError());return 1;} } while(0)
static int trial(int iocp){
    SOCKET listener=socket(AF_INET,SOCK_STREAM,0),client=socket(AF_INET,SOCK_STREAM,0);
    SOCKADDR_IN a={0}; int n=sizeof(a);
    a.sin_family=AF_INET;a.sin_addr.s_addr=htonl(INADDR_LOOPBACK);
    CHECK(!bind(listener,(SOCKADDR*)&a,n)&&!getsockname(listener,(SOCKADDR*)&a,&n));
    CHECK(!listen(listener,1)&&!connect(client,(SOCKADDR*)&a,n));
    SOCKET server=accept(listener,NULL,NULL);
    CHECK(server!=INVALID_SOCKET);
    closesocket(listener);
    HANDLE h=iocp?CreateIoCompletionPort((HANDLE)client,NULL,647,1):WSACreateEvent();
    CHECK(h);
    if(!iocp) CHECK(!WSAEventSelect(client,h,FD_READ|FD_CLOSE));
    for(int i=0;i<=100;i++){
        char data[2]={0};
        DWORD size=0,flags=0;
        OVERLAPPED ov={0}, *result=NULL;
        WSABUF b={2,data};
        if(iocp) CHECK(WSARecv(client,&b,1,&size,&flags,&ov,NULL)==SOCKET_ERROR&&WSAGetLastError()==WSA_IO_PENDING);
        if(i==100) CHECK(!shutdown(server,SD_SEND));
        else CHECK(send(server,"ab",2,0)==2);
        if(iocp){
            ULONG_PTR key=0;
            CHECK(GetQueuedCompletionStatus(h,&size,&key,&result,3000)&&result==&ov&&key==647);
            CHECK(size==(i==100?0u:2u));
        } else {
            for(int j=0;j<(i==100?1:2);j++){
                WSANETWORKEVENTS ev={0};
                CHECK(!WaitForSingleObject(h,3000)&&!WSAEnumNetworkEvents(client,h,&ev));
                CHECK(ev.lNetworkEvents&(i==100?FD_CLOSE:FD_READ));
                CHECK(recv(client,data+j,1,0)==(i==100?0:1));
            }
        }
        if(i<100) CHECK(data[0]=='a'&&data[1]=='b');
    }
    closesocket(client); closesocket(server); CloseHandle(h);
    printf("QA647 iocp=%d fragments=100 bytes=200 eof=1\n",iocp);
    return 0;
}
int main(void){
    WSADATA w;
    CHECK(!WSAStartup(0x202,&w));
    int rc=trial(0)||trial(1);
    WSACleanup();
    return rc;
}
