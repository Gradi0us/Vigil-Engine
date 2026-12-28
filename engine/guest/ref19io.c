/* Windows/Vigil comparison. No service mutation, external endpoints or filesystem. */
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <stdio.h>
#include <string.h>
#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "ws2_32.lib")

static unsigned rows;
static void emit(const char *group, unsigned index, DWORD value) {
    printf("CASE %s%02u %lu\n", group, index, value);
    ++rows;
}
static DWORD digest(const unsigned char *data, DWORD size) {
    DWORD h = 2166136261u;
    for (DWORD i=0; i<size; ++i) h = (h ^ data[i]) * 16777619u;
    return h;
}

/* The service inventory varies. Compare validation only, merging a successful
   empty enumeration with a valid nonempty enumeration's sizing response. */
static DWORD enumerate(SC_HANDLE scm, DWORD type, DWORD state, DWORD level, int wide) {
    DWORD bytes = 0, count = 0;
    BOOL ok = wide
        ? EnumServicesStatusExW(scm, (SC_ENUM_TYPE)level, type, state, NULL, 0, &bytes, &count, NULL, NULL)
        : EnumServicesStatusExA(scm, (SC_ENUM_TYPE)level, type, state, NULL, 0, &bytes, &count, NULL, NULL);
    DWORD e = ok ? 0 : GetLastError();
    return e == ERROR_MORE_DATA ? 0 : e;
}
static DWORD opened(SC_HANDLE s) {
    if (!s) return GetLastError();
    CloseServiceHandle(s);
    return 0;
}
static int services(void) {
    SC_HANDLE m = OpenSCManagerW(NULL, NULL, SC_MANAGER_CONNECT | SC_MANAGER_ENUMERATE_SERVICE);
    if (!m) return 2;
    DWORD types[] = {0,3,11,48,0x110,0x30f,0x3ff,0x400,0x80000010,0xffffffff};
    DWORD states[] = {0,1,2,3,4,7,0x80000000,0xffffffff};
    DWORD levels[] = {0,1,2,0xff,0x10000,0xffffffff};
    for (unsigned i=0;i<32;i++) emit("services.bit",i,enumerate(m,1u<<i,3,0,1));
    for (unsigned i=0;i<10;i++) emit("services.mask",i,enumerate(m,types[i],3,0,0));
    for (unsigned i=0;i<8;i++) emit("services.state",i,enumerate(m,48,states[i],0,1));
    for (unsigned i=0;i<6;i++) emit("services.level",i,enumerate(m,48,3,levels[i],i%2));
    const unsigned lengths[] = {1, 63, 255, 256, 257, 300};
    for (unsigned i=0;i<6;i++) {
        char a[301]; wchar_t w[301];
        for (unsigned j=0;j<lengths[i];j++) a[j]='X', w[j]=L'X';
        a[lengths[i]]=0; w[lengths[i]]=0;
        emit("services.lenA",i,opened(OpenServiceA(m,a,SERVICE_QUERY_STATUS)));
        emit("services.lenW",i,opened(OpenServiceW(m,w,SERVICE_QUERY_STATUS)));
    }
    const char *bad[] = {"","/","\\","Vigil/Bad","Vigil\\Bad"};
    for (unsigned i=0;i<5;i++) {
        wchar_t w[16];
        for (unsigned j=0;j<=strlen(bad[i]);j++) w[j]=(wchar_t)bad[i][j];
        emit("services.nameA",i,opened(OpenServiceA(m,bad[i],SERVICE_QUERY_STATUS)));
        emit("services.nameW",i,opened(OpenServiceW(m,w,SERVICE_QUERY_STATUS)));
    }
    const DWORD rights[] = {0, SERVICE_QUERY_CONFIG, SERVICE_QUERY_STATUS, SERVICE_INTERROGATE,
        SERVICE_ENUMERATE_DEPENDENTS, READ_CONTROL, GENERIC_READ, MAXIMUM_ALLOWED,
        GENERIC_EXECUTE, SYNCHRONIZE, 0x400, 0xffffffff};
    for (unsigned i=0;i<12;i++)
        emit("services.access",i,opened(OpenServiceW(m,L"VigilRef19Absent_53B1",rights[i])));
    CloseServiceHandle(m);
    const char *db[] = {NULL,"","ServicesActive","servicesactive","VigilRef19UnknownDB"};
    for (unsigned i=0;i<5;i++) {
        wchar_t w[32];
        if (db[i]) for (unsigned j=0;j<=strlen(db[i]);j++) w[j]=(wchar_t)db[i][j];
        emit("services.dbA",i,opened(OpenSCManagerA(NULL,db[i],SC_MANAGER_CONNECT)));
        emit("services.dbW",i,opened(OpenSCManagerW(NULL,db[i]?w:NULL,SC_MANAGER_CONNECT)));
    }
    return 0;
}

/* A closed writer guarantees reads cannot wait for more input. */
static int pipes(void) {
    const DWORD sizes[] = {1,2,3,4,7,8,15,16,17,31,32,63,64,127,255,511};
    for (unsigned i=0;i<16;i++) {
        HANDLE r,w;
        unsigned char src[512], data[512];
        DWORD len=sizes[i], n=0, available=0, first=(len+1)/2;
        for (DWORD j=0;j<len;j++) src[j]=(unsigned char)(13*j+i);
        if (!CreatePipe(&r,&w,NULL,4096)) return 3;
        BOOL ok=WriteFile(w,src,len,&n,NULL);
        emit("io.write",i,ok?n:0x80000000u|GetLastError());
        CloseHandle(w);
        ok=PeekNamedPipe(r,data,first,&n,&available,NULL);
        emit("io.peek",i,ok && n<=first ? digest(data,n)^available : 0);
        ok=ReadFile(r,data,first,&n,NULL);
        emit("io.prefix",i,ok && n<=first ? digest(data,n):0);
        ok=ReadFile(r,data,sizeof data,&n,NULL);
        emit("io.tail",i,ok && n<=sizeof data ? digest(data,n):0x80000000u|GetLastError());
        ok=ReadFile(r,data,1,&n,NULL);
        emit("io.eof",i,ok?n:0x80000000u|GetLastError());
        CloseHandle(r);
    }
    return 0;
}

static int network(void) {
    static const char *input[]={
        "0.0.0.0","127.0.0.1","192.0.2.1","255.255.255.255","224.0.0.1",
        "1.2.3","1.2.3.256","01.02.03.04","127.0.0.1:80"," 1.2.3.4","1..3.4","",
        "::","::1","2001:db8::1","2001:0DB8:0:0:0:0:0:1","fe80::1234","ff02::1",
        "::ffff:192.0.2.1","::192.0.2.1","1:2:3:4:5:6:7:8","1::2::3","fe80::1%1",
        "[::1]","fffff::1"
    };
    WSADATA d;
    if (WSAStartup(MAKEWORD(2,2),&d)) return 4;
    for (unsigned i=0;i<25;i++) {
        int af=i<12?AF_INET:AF_INET6;
        IN6_ADDR addr={0};
        int rc=InetPtonA(af,input[i],&addr);
        emit("network.parse",i,rc==1?digest((const unsigned char *)&addr,i<12?4:16):(DWORD)rc);
        char buf[64]={0};
        /* Exercise formatting even when the corresponding parse is invalid. */
        if (rc!=1) memset(&addr,(int)i,sizeof addr);
        size_t cap=(i%3==0)?4:sizeof buf;
        const char *out=InetNtopA(af,&addr,buf,cap);
        emit("network.format",i,out?digest((const unsigned char *)buf,(DWORD)strnlen(buf,cap)):(DWORD)WSAGetLastError());
    }
    WSACleanup();
    return 0;
}
int main(void) {
    int rc=services();
    if (!rc) rc=pipes();
    if (!rc) rc=network();
    return rc ? rc : (rows==230 ? 0 : 5);
}
