// Win32 oracle for the address list ABI used by embedded browsers.
// Only numeric loopback / documentation addresses. No packets are sent.
#define _WIN32_WINNT 0x0601
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
typedef struct { INT count; SOCKET_ADDRESS item[6]; } List;
static unsigned errors, checks;
#define CHECK(x) do { ++checks; if (!(x)) { printf("ERR sort line %d\n", __LINE__); ++errors; } } while (0)
static void run(SOCKET fd, int mode) {
    SOCKADDR_IN6 addr[4];
    List a={0},b={0};
    a.count=4;
    memset(addr,0,sizeof addr);
    const char *const text[4]={"::ffff:127.0.0.1","::1","::ffff:127.0.0.1","::1"};
    for(int i=0;i<4;i++) {
        addr[i].sin6_family=AF_INET6;
        addr[i].sin6_port=htons((u_short)(81+i));
        CHECK(InetPtonA(AF_INET6,text[i],&addr[i].sin6_addr)==1);
        a.item[i].lpSockaddr=(SOCKADDR*)&addr[i];
        a.item[i].iSockaddrLength=sizeof(addr[i]);
    }
    List *out=mode==1 ? &a : &b;
    DWORD got=0xdead, cb=offsetof(List,item)+sizeof(a.item[0])*4, cap=cb;
    switch(mode) {
    case 2:cap=cb-1;break;
    case 3:cb--;break;
    case 4:a.count=0;break;
    case 5:a.item[2].iSockaddrLength=16;break;
    case 6:addr[2].sin6_family=AF_INET;break;
    case 7:a.count=1;cb=cap=offsetof(List,item)+sizeof(a.item[0]);break;
    case 8:cb=cap=sizeof a;break;
    case 9:a.item[2].lpSockaddr=NULL;break;
    case 10:a.count=1;cap=0;break;
    case 11:a.count=-1;break;
    case 12:addr[2].sin6_family=AF_INET;a.item[2].iSockaddrLength=16;break;
    case 13:InetPtonA(AF_INET6,"2001:db8::12",&addr[0].sin6_addr);break;
    }
    WSASetLastError(0);
    int rc=WSAIoctl(fd,SIO_ADDRESS_LIST_SORT,&a,cb,out,cap,&got,NULL,NULL);
    int err=WSAGetLastError();
    printf("sort mode=%d rc=%d err=%d got=%lu count=%d order=",mode,rc,err,(unsigned long)got,out->count);
    int wow=sizeof(void*)==4;
    int success=mode==0||mode==1||mode==4||mode==7||mode==8||mode==13||(mode==3&&wow);
    if(success) {
        int n=mode==4?0:mode==7?1:4;
        CHECK(rc==0 && out->count==n);
        CHECK(got==offsetof(List,item)+n*sizeof(SOCKET_ADDRESS));
    } else {
        int short_out=wow&&(mode==2||mode==10);
        CHECK(rc==SOCKET_ERROR && err==((mode==9||short_out)?WSAEFAULT:WSAEINVAL));
        CHECK(got==(short_out ? offsetof(List,item)+sizeof(SOCKET_ADDRESS)*(mode==10?1:4) : 0));
    }
    unsigned char seen=0;
    if(!rc)for(int i=0;i<out->count&&i<6;i++) {
        int k=0;
        while(k<4 && out->item[i].lpSockaddr!=(SOCKADDR*)&addr[k]) k++;
        const int expect[]={1,3,0,2};
        CHECK(k<4 && !(seen&(1u<<k)) && out->item[i].iSockaddrLength==28);
        seen|=(unsigned char)(1u<<k);
        if(mode==0||mode==1||mode==8||mode==3)CHECK(i<4 && k==expect[i]);
        if(mode==7)CHECK(!k);
        printf("%d(%d)",k,out->item[i].iSockaddrLength);
    }
    puts("");
}
typedef struct {SOCKADDR_IN6 *src,*dst;} Pair;
typedef ULONG (WINAPI *SortPair)(SOCKADDR_IN6 *,ULONG,SOCKADDR_IN6 *,ULONG,ULONG,Pair **,ULONG *);
static void check_pairs(void) {
    HMODULE m=LoadLibraryA("iphlpapi.dll");
    SortPair p=m?(SortPair)GetProcAddress(m,"CreateSortedAddressPairs"):NULL;
    void (WINAPI *release)(void *)=m?(void (WINAPI *)(void *))GetProcAddress(m,"FreeMibTable"):NULL;
    CHECK(p&&release);
    if(!p||!release)return;
    for(int mode=0;mode<5;mode++) {
        SOCKADDR_IN6 a[2]; memset(a,0,sizeof a);
        a[0].sin6_family=AF_INET6;a[1].sin6_family=AF_INET6;
        a[0].sin6_port=htons(84);a[1].sin6_port=htons(85);
        CHECK(InetPtonA(AF_INET6,"::ffff:127.0.0.1",&a[0].sin6_addr)==1);
        CHECK(InetPtonA(AF_INET6,"::1",&a[1].sin6_addr)==1);
        Pair *pairs=NULL;ULONG count=0;
        ULONG err=p(mode==1?a:NULL,mode==2, a,mode==3?0:2,mode==4,&pairs,&count);
        if(mode==1||mode==2) CHECK(err==ERROR_INVALID_PARAMETER);
        else CHECK(!err && count==(mode==3?0:2) && (pairs||!count));
        printf("pair m=%d error=%lu count=%lu order=",mode,err,count);
        if(!err&&pairs)for(ULONG i=0;i<count&&i<2;i++) {
            SOCKADDR_IN6 *s=pairs[i].src,*d=pairs[i].dst;
            CHECK(s && d==&a[1-i] && s->sin6_family==AF_INET6 && s->sin6_port==0 &&
                  !memcmp(&s->sin6_addr,&d->sin6_addr,16));
            printf("%u(%d,%d,%d,%d)",d?(unsigned)ntohs(d->sin6_port):0,
                   s?(int)s->sin6_family:0,s&&d?!memcmp(&s->sin6_addr,&d->sin6_addr,16):0,s?(int)ntohs(s->sin6_port):-1,d==a||d==a+1);
        }
        puts("");
        if(!err&&pairs)release(pairs);
    }
    FreeLibrary(m);
}
int main(void) {
    WSADATA wsa; if(WSAStartup(MAKEWORD(2,2),&wsa))return 1;
    printf("QA sort code=%08lx layout=%d/%d\n",(unsigned long)SIO_ADDRESS_LIST_SORT,(int)offsetof(List,item),(int)sizeof(SOCKET_ADDRESS));
    SOCKET s=socket(AF_INET6,SOCK_DGRAM,IPPROTO_UDP);
    CHECK(s!=INVALID_SOCKET);
    for(int i=0;i<=13;i++)run(s,i);
    closesocket(s);
    s=socket(AF_INET,SOCK_DGRAM,IPPROTO_UDP);
    CHECK(s!=INVALID_SOCKET);
    run(s,14);
    closesocket(s);
    check_pairs();
    WSACleanup();
    printf("QA SORT checks=%u errors=%u\n",checks,errors);
    return errors!=0;
}
