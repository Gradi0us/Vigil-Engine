// A positive control for an audited launch. No network traffic leaves localhost.
// x86_64-w64-mingw32-gcc -O2 -static client_stages.c -lws2_32 -ld3d11 -luser32
#define COBJMACROS
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <d3d11.h>
#include <stdio.h>

#define CHECK(f) do { ++checks; if (!(f)) {printf("ERR line=%d %s\n",__LINE__,#f); ++failed; goto done;} } while (0)
int main(void) {
    unsigned checks=0, failed=0;
    WSADATA wsa;
    SOCKET server=INVALID_SOCKET, sender=INVALID_SOCKET, sink=INVALID_SOCKET;
    struct addrinfo hints={0},*list=NULL;
    struct sockaddr_in local={0};
    int len=sizeof(local), started=0;
    HINSTANCE instance=GetModuleHandleW(NULL);
    WNDCLASSW cls={0};
    HWND top=NULL, child=NULL, message=NULL;
    ID3D11Device *device=NULL;
    ID3D11DeviceContext *context=NULL;
    D3D_FEATURE_LEVEL fl=0;
    char byte=0;
    CHECK(WSAStartup(MAKEWORD(2,2),&wsa)==0);
    started=1;
    hints.ai_family=AF_INET;
    hints.ai_socktype=SOCK_STREAM;
    hints.ai_flags=AI_NUMERICHOST;
    CHECK(getaddrinfo("127.0.0.1","0",&hints,&list)==0 && list);
    CHECK(list->ai_addrlen>=sizeof(local));
    local=*(struct sockaddr_in*)list->ai_addr;
    CHECK(local.sin_addr.s_addr==htonl(INADDR_LOOPBACK));
    server=socket(AF_INET,SOCK_STREAM,0);
    sender=socket(AF_INET,SOCK_STREAM,0);
    CHECK(server!=INVALID_SOCKET && sender!=INVALID_SOCKET);
    CHECK(!bind(server,(struct sockaddr*)&local,sizeof(local)));
    CHECK(!getsockname(server,(struct sockaddr*)&local,&len) && local.sin_port);
    CHECK(!listen(server,1));
    CHECK(!connect(sender,(struct sockaddr*)&local,len));
    sink=accept(server,NULL,NULL);
    CHECK(sink!=INVALID_SOCKET);
    CHECK(send(sender,"x",1,0)==1);
    CHECK(recv(sink,&byte,1,0)==1 && byte=='x');
    cls.lpfnWndProc=DefWindowProcW;
    cls.hInstance=instance;
    cls.lpszClassName=L"VigilStageControl";
    CHECK(RegisterClassW(&cls));
    top=CreateWindowW(cls.lpszClassName,L"QA",WS_OVERLAPPEDWINDOW,8,8,384,224,NULL,NULL,instance,NULL);
    CHECK(top!=NULL);
    child=CreateWindowW(cls.lpszClassName,L"child",WS_CHILD,0,0,32,32,top,NULL,instance,NULL);
    CHECK(child!=NULL);
    message=CreateWindowW(cls.lpszClassName,L"message",0,0,0,0,0,HWND_MESSAGE,NULL,instance,NULL);
    CHECK(message!=NULL);
    ShowWindow(top,SW_SHOWNORMAL);
    ShowWindow(top,SW_SHOW);
    CHECK(IsWindowVisible(top));
    CHECK(SUCCEEDED(D3D11CreateDevice(NULL,D3D_DRIVER_TYPE_HARDWARE,NULL,0,NULL,0,
                                     D3D11_SDK_VERSION,&device,&fl,&context)));
    CHECK(device && context && fl!=0);
done:
    if(context) ID3D11DeviceContext_Release(context);
    if(device) ID3D11Device_Release(device);
    if(message) DestroyWindow(message);
    if(child) DestroyWindow(child);
    if(top) DestroyWindow(top);
    if(server!=INVALID_SOCKET) closesocket(server);
    if(sender!=INVALID_SOCKET) closesocket(sender);
    if(sink!=INVALID_SOCKET) closesocket(sink);
    if(list) freeaddrinfo(list);
    if(started) WSACleanup();
    printf("QA stages checks=%u failed=%u feature=0x%x\n",checks,failed,(unsigned)fl);
    return failed!=0;
}
