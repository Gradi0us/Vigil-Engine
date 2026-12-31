// Two real Win32 processes with no inherited handles. Child image, cwd,
// argument and named objects contain spaces. Test Local\ object lifetime,
// event reset semantics and shared memory visibility in both directions.
#define WIN32_LEAN_AND_MEAN
#define _WIN32_WINNT 0x0601
#include <windows.h>
#include <stdio.h>
#include <wchar.h>

enum { LIMIT = 10000, ROUNDS = 4 };
typedef struct {
    DWORD parent, child, request, reply, childChecks;
} Shared;

static unsigned checks;
static const char *role = "parent";
#define CHECK(expr) do { ++checks; if (!(expr)) { \
    DWORD err = GetLastError(); \
    printf("FAIL gsipc %s line=%d api=%s error=%lu\n",role,__LINE__,#expr,err); \
    goto done; } } while (0)

typedef struct {
    WCHAR request[96], reply[96], mapping[96];
} Names;

static void make_names(Names *n, const WCHAR *id) {
    swprintf_s(n->request,96,L"Local\\%ls request",id);
    swprintf_s(n->reply,96,L"Local\\%ls reply",id);
    swprintf_s(n->mapping,96,L"Local\\%ls data",id);
}

static int child(const WCHAR *id, const WCHAR *arg) {
    HANDLE request=NULL, reply=NULL, mapping=NULL, existing=NULL;
    Shared *s=NULL;
    Names n;
    int rc=2;
    role="child";
    CHECK(wcslen(id)<60 && wcscmp(arg,L"data with spaces")==0);
    CHECK(GetFileAttributesW(L"worker ipc.exe")!=INVALID_FILE_ATTRIBUTES);
    make_names(&n,id);
    CHECK((request=OpenEventW(SYNCHRONIZE,FALSE,n.request))!=NULL);
    CHECK((reply=OpenEventW(EVENT_MODIFY_STATE,FALSE,n.reply))!=NULL);
    CHECK((mapping=OpenFileMappingW(FILE_MAP_WRITE,FALSE,n.mapping))!=NULL);
    CHECK((s=MapViewOfFile(mapping,FILE_MAP_WRITE,0,0,sizeof(*s)))!=NULL);
    CHECK(s->parent && s->parent!=GetCurrentProcessId());
    s->child=GetCurrentProcessId();
    SetLastError(0);
    // Reopening an auto-reset event cannot change its reset mode or state.
    existing=CreateEventW(NULL,TRUE,TRUE,n.request);
    CHECK(existing && GetLastError()==ERROR_ALREADY_EXISTS);
    for (DWORD i=1;i<=ROUNDS;i++) {
        CHECK(WaitForSingleObject(request,LIMIT)==WAIT_OBJECT_0);
        CHECK(WaitForSingleObject(existing,0)==WAIT_TIMEOUT);
        CHECK(s->request==i);
        s->reply=i ^ 0x47a36c11u;
        s->childChecks=checks+1;
        CHECK(SetEvent(reply));
    }
    rc=0;
done:
    if (s) UnmapViewOfFile(s);
    if (existing) CloseHandle(existing);
    if (mapping) CloseHandle(mapping);
    if (reply) CloseHandle(reply);
    if (request) CloseHandle(request);
    return rc;
}

static int parent(void) {
    WCHAR id[60], temp[MAX_PATH], dir[MAX_PATH], image[MAX_PATH], copy[MAX_PATH], cmd[512];
    HANDLE request=NULL, reply=NULL, mapping=NULL, stale=NULL;
    PROCESS_INFORMATION pi={0};
    STARTUPINFOW si={0};
    BOOL created=FALSE, copied=FALSE;
    DWORD len, code, status;
    Names n;
    Shared *s=NULL;
    int rc=1;
    si.cb=sizeof(si);
    swprintf_s(id,60,L"Vigil IPC %08lx %08lx",GetCurrentProcessId(),GetTickCount());
    make_names(&n,id);
    len=GetTempPathW(MAX_PATH,temp);
    CHECK(len && len+wcslen(id)+18<MAX_PATH);
    len=GetModuleFileNameW(NULL,image,MAX_PATH);
    CHECK(len && len<MAX_PATH);
    swprintf_s(dir,MAX_PATH,L"%ls%ls",temp,id);
    swprintf_s(copy,MAX_PATH,L"%ls\\worker ipc.exe",dir);
    CHECK((created=CreateDirectoryW(dir,NULL)));
    CHECK((copied=CopyFileW(image,copy,TRUE)));
    CHECK((request=CreateEventW(NULL,FALSE,FALSE,n.request))!=NULL);
    CHECK((reply=CreateEventW(NULL,TRUE,FALSE,n.reply))!=NULL);
    CHECK((mapping=CreateFileMappingW(INVALID_HANDLE_VALUE,NULL,PAGE_READWRITE,0,sizeof(*s),n.mapping))!=NULL);
    CHECK((s=MapViewOfFile(mapping,FILE_MAP_WRITE,0,0,sizeof(*s)))!=NULL);
    CHECK(!s->parent && !s->child && !s->request && !s->reply);
    s->parent=GetCurrentProcessId();
    swprintf_s(cmd,512,L"\"%ls\" --child \"%ls\" \"data with spaces\"",copy,id);
    CHECK(CreateProcessW(NULL,cmd,NULL,NULL,FALSE,0,NULL,dir,&si,&pi));
    CHECK(pi.dwProcessId && pi.dwProcessId!=s->parent);
    for (DWORD i=1;i<=ROUNDS;i++) {
        CHECK(WaitForSingleObject(reply,0)==WAIT_TIMEOUT);
        s->request=i;
        CHECK(SetEvent(request));
        status=WaitForSingleObject(reply,LIMIT);
        if (status!=WAIT_OBJECT_0) {
            code=0;
            GetExitCodeProcess(pi.hProcess,&code);
            printf("QA gsipc round=%lu wait=%lu child=%lu\n",i,status,code);
        }
        CHECK(status==WAIT_OBJECT_0);
        CHECK(WaitForSingleObject(reply,0)==WAIT_OBJECT_0);
        CHECK(s->child==pi.dwProcessId && s->reply==(i ^ 0x47a36c11u));
        CHECK(ResetEvent(reply));
    }
    CHECK(WaitForSingleObject(pi.hProcess,LIMIT)==WAIT_OBJECT_0);
    CHECK(GetExitCodeProcess(pi.hProcess,&code) && code==0);
    CHECK(s->childChecks==8+4*ROUNDS);
    checks+=s->childChecks;
    CHECK(UnmapViewOfFile(s));
    s=NULL;
    CHECK(CloseHandle(mapping));
    mapping=NULL;
    CHECK(CloseHandle(request));
    request=NULL;
    CHECK(CloseHandle(reply));
    reply=NULL;
    stale=OpenEventW(SYNCHRONIZE,FALSE,n.request);
    CHECK(!stale && GetLastError()==ERROR_FILE_NOT_FOUND);
    stale=OpenFileMappingW(FILE_MAP_READ,FALSE,n.mapping);
    CHECK(!stale && GetLastError()==ERROR_FILE_NOT_FOUND);
    rc=0;
done:
    if (pi.hThread) CloseHandle(pi.hThread);
    if (pi.hProcess) {
        if (rc && WaitForSingleObject(pi.hProcess,0)==WAIT_TIMEOUT) {
            TerminateProcess(pi.hProcess,3);
            WaitForSingleObject(pi.hProcess,LIMIT);
        }
        CloseHandle(pi.hProcess);
    }
    if (s) UnmapViewOfFile(s);
    if (stale) CloseHandle(stale);
    if (mapping) CloseHandle(mapping);
    if (reply) CloseHandle(reply);
    if (request) CloseHandle(request);
    if (copied && !DeleteFileW(copy)) { printf("FAIL gsipc delete error=%lu\n",GetLastError()); rc=1; }
    if (created && !RemoveDirectoryW(dir)) { printf("FAIL gsipc rmdir error=%lu\n",GetLastError()); rc=1; }
    printf("%s gsipc bits=%u rounds=%u checks=%u errors=%d\n",rc?"FAIL":"PASS",
           (unsigned)(sizeof(void*)*8),ROUNDS,checks,rc);
    return rc;
}

int wmain(int argc, WCHAR **argv) {
    setvbuf(stdout,NULL,_IONBF,0);
    if (argc==1) return parent();
    if (argc==4 && !wcscmp(argv[1],L"--child")) return child(argv[2],argv[3]);
    printf("FAIL gsipc unexpected command line argc=%d\n",argc);
    return 2;
}
