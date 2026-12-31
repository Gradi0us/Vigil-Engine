#include <winsock2.h>
#include <stdio.h>
#pragma comment(lib,"ws2_32.lib")
int main(void) {
    WSADATA data;
    WSAQUERYSETW q={sizeof(q)};
    q.dwNameSpace=NS_NLA;
    HANDLE h=NULL;
    int r=WSALookupServiceBeginW(&q,LUP_RETURN_ALL,&h);
    if(r!=SOCKET_ERROR || WSAGetLastError()!=WSANOTINITIALISED)return 4;
    if(WSAStartup(0x202,&data))return 1;
    r=WSALookupServiceBeginW(&q,LUP_RETURN_ALL,&h);
    printf("begin=%d err=%d\n",r,WSAGetLastError());
    if(r)return 2;
    union { WSAQUERYSETW q; char bytes[1024]; } out={0};
    DWORD n=sizeof(q);
    out.q.dwSize=sizeof(q);
    r=WSALookupServiceNextW(h,LUP_RETURN_NAME,&n,&out.q);
    int e=WSAGetLastError();
    if(r!=SOCKET_ERROR || (e!=WSAEFAULT && e!=WSA_E_NO_MORE))return 5;
    if(e==WSAEFAULT && n<=sizeof(q))return 6;
    int count=0;
    do {
        n=sizeof(out);
        r=WSALookupServiceNextW(h,LUP_RETURN_NAME,&n,&out.q);
        if(r && WSAGetLastError()!=WSA_E_NO_MORE)return 7;
        if(!r && (out.q.dwNameSpace!=NS_NLA || !out.q.lpszServiceInstanceName ||
                  !*out.q.lpszServiceInstanceName || n>sizeof(out) || ++count>256))return 8;
    } while(!r);
    if((e==WSAEFAULT) != (count>0))return 9;
    if(WSALookupServiceEnd(h))return 3;
    r=WSALookupServiceEnd(h);
    if(r!=SOCKET_ERROR || WSAGetLastError()!=WSA_INVALID_HANDLE)return 10;
    WSACleanup();
    printf("PASS NLA connected_networks=%d startup=1 retry=1 exhausted=1 stale=1\n",count);
    return 0;
}
