#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <windows.h>
#include <stdio.h>

#define CHECK(x) do { if (!(x)) { printf("FAIL line=%d err=%d\n", __LINE__, WSAGetLastError()); return 1; } } while (0)
enum { WM_NET_TEST = WM_APP + 652 };

static int notice(SOCKET client, HWND window, WSAEVENT event, int wanted) {
    if (window) {
        ULONGLONG until = GetTickCount64() + 3000;
        MSG msg;
        do {
            if (PeekMessageW(&msg, window, WM_NET_TEST, WM_NET_TEST, PM_REMOVE))
                return msg.wParam == client && WSAGETSELECTEVENT(msg.lParam) == wanted &&
                    WSAGETSELECTERROR(msg.lParam) == 0;
            Sleep(1);
        } while (GetTickCount64() < until);
        return 0;
    }
    WSANETWORKEVENTS info = {0};
    return WaitForSingleObject(event, 3000) == WAIT_OBJECT_0 &&
        !WSAEnumNetworkEvents(client,event,&info) && (info.lNetworkEvents & wanted) &&
        !info.iErrorCode[wanted == FD_READ ? FD_READ_BIT : FD_CLOSE_BIT];
}

static int trial(int messages) {
    SOCKET listener=socket(AF_INET,SOCK_STREAM,0),client=socket(AF_INET,SOCK_STREAM,0);
    SOCKADDR_IN a={0}; int n=sizeof(a);
    a.sin_family=AF_INET;a.sin_addr.s_addr=htonl(INADDR_LOOPBACK);
    CHECK(!bind(listener,(SOCKADDR*)&a,n)&&!getsockname(listener,(SOCKADDR*)&a,&n));
    CHECK(!listen(listener,1)&&!connect(client,(SOCKADDR*)&a,n));
    SOCKET server=accept(listener,NULL,NULL);
    CHECK(server!=INVALID_SOCKET);
    closesocket(listener);
    HWND hwnd=NULL;
    WSAEVENT event=NULL;
    if (messages) {
        hwnd=CreateWindowExW(0,L"STATIC",L"QA652",0,0,0,0,0,HWND_MESSAGE,NULL,NULL,NULL);
        CHECK(hwnd && !WSAAsyncSelect(client,hwnd,WM_NET_TEST,FD_READ|FD_CLOSE));
    } else {
        event=WSACreateEvent();
        CHECK(event && !WSAEventSelect(client,event,FD_READ|FD_CLOSE));
    }
    char c;
    for (int i=0;i<12;i++) {
        CHECK(recv(client,&c,1,0)==SOCKET_ERROR && WSAGetLastError()==WSAEWOULDBLOCK);
        Sleep(5+i);
        CHECK(send(server,"ab",2,0)==2);
        CHECK(notice(client,hwnd,event,FD_READ));
        CHECK(recv(client,&c,1,0)==1 && c=='a');
        CHECK(notice(client,hwnd,event,FD_READ));
        CHECK(recv(client,&c,1,0)==1 && c=='b');
    }
    CHECK(!shutdown(server,SD_SEND));
    CHECK(notice(client,hwnd,event,FD_CLOSE));
    CHECK(!recv(client,&c,1,0));
    closesocket(client);
    closesocket(server);
    if(hwnd) DestroyWindow(hwnd);
    if(event) WSACloseEvent(event);
    printf("QA652 messages=%d fragments=12 reads=24 wouldblock=12 eof=1\n",messages);
    return 0;
}

int main(void) {
    WSADATA w;
    CHECK(!WSAStartup(0x202,&w));
    int rc=trial(0)||trial(1);
    WSACleanup();
    return rc;
}
