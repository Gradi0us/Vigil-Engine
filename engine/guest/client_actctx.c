// Differential test for Win32 manifest metadata. This program only queries activation
// contexts. It does not request privilege changes or run any external executables.
#define WIN32_LEAN_AND_MEAN
#define _WIN32_WINNT 0x0602
#include <windows.h>
#include <stdio.h>
#include <string.h>

static const char external[] =
    "<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>"
    "<assembly manifestVersion='1.0' xmlns='urn:schemas-microsoft-com:asm.v1'>"
    "<assemblyIdentity type='win32' name='Local.Vigil.Context.Unit' version='1.0.0.0' processorArchitecture='*'/>"
    "<!-- <requestedExecutionLevel level='requireAdministrator'/> -->"
    "<a:trustInfo xmlns:a='urn:schemas-microsoft-com:asm.v3'><a:security><a:requestedPrivileges>"
    "<a:requestedExecutionLevel level='highestAvailable' uiAccess='false'/>"
    "</a:requestedPrivileges></a:security></a:trustInfo>"
    "<application xmlns='urn:schemas-microsoft-com:asm.v3'><windowsSettings>"
    "<dpiAware xmlns='http://schemas.microsoft.com/SMI/2005/WindowsSettings'>true</dpiAware>"
    "</windowsSettings></application></assembly>";

static unsigned checks, errors;
#ifdef WITH_APP_MANIFEST
#define PROCESS_LEVEL 1
#else
#define PROCESS_LEVEL 0
#endif
#define CHECK(x) do { ++checks; if (!(x)) {printf("ERR line=%d status=%lu\n",__LINE__,GetLastError()); ++errors;} }while(0)
static void query(const char *label, DWORD flags, HANDLE h, int expected) {
    DWORD result[4]={77,77,77,0x12345678};
    SIZE_T n=0;
    SetLastError(91);
    BOOL small=QueryActCtxW(flags,h,NULL,5,NULL,0,&n);
    DWORD e=GetLastError();
    SIZE_T required=n;
    SetLastError(91);
    BOOL ok=QueryActCtxW(flags,h,NULL,5,result,sizeof(result),&n);
    DWORD last=GetLastError();
    printf("QA ctx %s small=%d/%lu/%lu ok=%d/%lu/%lu fields=%lu,%lu,%lu\n",label,
        small,e,(unsigned long)required,ok,last,(unsigned long)n,result[0],result[1],result[2]);
    if (expected>=0) {
        CHECK(!small && e==ERROR_INSUFFICIENT_BUFFER && required==12);
        CHECK(ok && n==12 && result[0]==0 && result[1]==(DWORD)expected &&
              result[2]==0 && result[3]==0x12345678);
    }
}
static void current(HANDLE expected) {
    HANDLE got=INVALID_HANDLE_VALUE;
    CHECK(GetCurrentActCtx(&got));
    printf("QA ctx current match=%d null=%d\n",got==expected,!got);
    CHECK(got==expected);
    if (got && got!=INVALID_HANDLE_VALUE) ReleaseActCtx(got);
}
static DWORD WINAPI parallel(void *arg) {
    HANDLE context=(HANDLE)arg;
    for (unsigned i=0;i<64;i++) {
        HANDLE h=NULL;
        ULONG_PTR cookie=0;
        DWORD run[3]={0};
        SIZE_T n=0;
        if (!ActivateActCtx(context,&cookie) || !cookie) return 1;
        SwitchToThread();
        if (!GetCurrentActCtx(&h) || h!=context) return 2;
        if (h) ReleaseActCtx(h);
        if (!QueryActCtxW(4,NULL,NULL,5,run,sizeof run,&n) || n!=12 ||
            run[1]!=(context?2:PROCESS_LEVEL)) return 3;
        if (!DeactivateActCtx(0,cookie)) return 4;
    }
    return 0;
}
static void concurrent(HANDLE ctx) {
    HANDLE threads[4]={0};
    for (unsigned i=0;i<4;i++) {
        threads[i]=CreateThread(NULL,0,parallel,i%2 ? NULL:ctx,0,NULL);
        CHECK(threads[i]);
    }
    for (unsigned i=0;i<4;i++) if (threads[i]) {
        DWORD rc=STILL_ACTIVE;
        CHECK(WaitForSingleObject(threads[i],8000)==WAIT_OBJECT_0);
        CHECK(GetExitCodeThread(threads[i],&rc) && rc==0);
        if (rc) printf("ERR worker=%u status=%lu\n",i,rc);
        CloseHandle(threads[i]);
    }
}
int main(void) {
    setvbuf(stdout,NULL,_IONBF,0);
    WCHAR path[MAX_PATH],folder[MAX_PATH];
    if (!GetTempPathW(MAX_PATH,folder) || !GetTempFileNameW(folder,L"vga",0,path)) return 41;
    HANDLE f=CreateFileW(path,GENERIC_WRITE,0,NULL,TRUNCATE_EXISTING,FILE_ATTRIBUTE_TEMPORARY,NULL);
    if (f==INVALID_HANDLE_VALUE) { DeleteFileW(path);return 42; }
    DWORD written=0;
    CHECK(WriteFile(f,external,sizeof(external)-1,&written,NULL) && written==sizeof(external)-1);
    CloseHandle(f);
    ACTCTXW a={0};
    a.cbSize=sizeof(a); a.lpSource=path;
    HANDLE ctx=CreateActCtxW(&a);
    printf("QA ctx create=%d err=%lu abi=%u\n",ctx!=INVALID_HANDLE_VALUE,GetLastError(),(unsigned)sizeof(a));
    CHECK(ctx!=INVALID_HANDLE_VALUE);
    if(ctx==INVALID_HANDLE_VALUE) {DeleteFileW(path);return 43;}
    AddRefActCtx(ctx);ReleaseActCtx(ctx);
    current(NULL);
    query("process",0,NULL,PROCESS_LEVEL);
    query("module",8,GetModuleHandleW(NULL),PROCESS_LEVEL);
    query("address",16,(HANDLE)main,PROCESS_LEVEL);
    query("top-default",4,NULL,PROCESS_LEVEL);
    query("external",0,ctx,2);
    SIZE_T size=0;
    struct { HANDLE h; DWORD flags; } info={0};
    BOOL basic=QueryActCtxW(0,ctx,NULL,1,&info,sizeof info,&size);
    printf("QA ctx basic=%d status=%lu len=%lu match=%d flag=%lu\n",basic,GetLastError(),
           (unsigned long)size,info.h==ctx,info.flags);
    CHECK(basic && info.h==ctx && size==sizeof info && info.flags==0);
    if (basic && info.h) ReleaseActCtx(info.h);
    ULONG_PTR first=0,second=0;
    CHECK(ActivateActCtx(ctx,&first) && first);
    current(ctx);
    query("top-active",4,NULL,2);
    query("process-active",0,NULL,PROCESS_LEVEL);
    CHECK(ActivateActCtx(ctx,&second) && second && second!=first);
    CHECK(DeactivateActCtx(0,second));
    current(ctx);
    CHECK(DeactivateActCtx(0,first));
    current(NULL);
    CHECK(ActivateActCtx(ctx,&first));
    CHECK(ActivateActCtx(NULL,&second));
    current(NULL);
    query("top-null",4,NULL,PROCESS_LEVEL);
    CHECK(DeactivateActCtx(0,second));
    current(ctx);
    CHECK(DeactivateActCtx(0,first));
    current(NULL);
    concurrent(ctx);
    current(NULL);
#ifdef WITH_APP_MANIFEST
    ACTCTXW embed={0};
    embed.cbSize=sizeof(embed);
    embed.dwFlags=ACTCTX_FLAG_RESOURCE_NAME_VALID | ACTCTX_FLAG_HMODULE_VALID;
    embed.hModule=GetModuleHandleW(NULL);
    embed.lpResourceName=MAKEINTRESOURCEW(1);
    HANDLE native=CreateActCtxW(&embed);
    CHECK(native!=INVALID_HANDLE_VALUE && native!=ctx);
    if(native!=INVALID_HANDLE_VALUE) {
        query("resource",0,native,PROCESS_LEVEL);
        DWORD compat[64]={0};
        size=0;
        BOOL got=QueryActCtxW(0,native,NULL,6,compat,sizeof compat,&size);
        printf("QA compat count=%lu bytes=%lu type=%lu\n",compat[0],(unsigned long)size,compat[6]);
        CHECK(got && compat[0]==1 && size==40 && compat[2]==0x8e0f7a12 && compat[6]==1);
        ReleaseActCtx(native);
    }
#endif
    for (unsigned i=0;i<2;i++) for (unsigned j=1;j<=6;j++) if (j==1 || j==2 || j==6) {
        ULONG_PTR data[512]={0};
        size=0;
        SetLastError(91);
        BOOL ok=QueryActCtxW(j==1?0x80000000:0,i ? ctx : NULL,NULL,j,data,sizeof data,&size);
        printf("QA ctx detail %u/%u ok=%d e=%lu size=%lu handle=%d dword=%lu\n",i,j,ok,GetLastError(),
            (unsigned long)size,data[0]!=0,((DWORD*)data)[1]);
        if (j==2 && ok) {
            DWORD d[9]; memcpy(d,data,sizeof(d));
            printf("QA detailed %lu,%lu,%lu,%lu,%lu,%lu,%lu,%lu,%lu source=%u\n",d[0],d[1],d[2],
                    d[3],d[4],d[5],d[6],d[7],d[8],(unsigned)wcslen(path));
        }
    }
    typedef BOOL (WINAPI *SettingsFn)(DWORD,HANDLE,LPCWSTR,LPCWSTR,LPWSTR,SIZE_T,SIZE_T*);
    SettingsFn setting=(SettingsFn)(void*)GetProcAddress(GetModuleHandleW(L"kernel32.dll"),"QueryActCtxSettingsW");
    CHECK(setting);
    if (setting) {
        WCHAR buffer[16]={0};
        size=0;
        BOOL ok=setting(0,ctx,NULL,L"dpiAware",buffer,2,&size);
        printf("QA ctx setting small=%d err=%lu chars=%lu\n",ok,GetLastError(),(unsigned long)size);
        CHECK(!ok && GetLastError()==ERROR_INSUFFICIENT_BUFFER && size==5);
        ok=setting(0,ctx,NULL,L"dpiAware",buffer,16,&size);
        printf("QA ctx setting ok=%d err=%lu chars=%lu value=%d\n",ok,GetLastError(),(unsigned long)size,!wcscmp(buffer,L"true"));
        CHECK(ok && size==5 && !wcscmp(buffer,L"true"));
        CHECK(!setting(0,ctx,NULL,L"missingSetting",buffer,16,&size) && GetLastError()==14007);
    }
    ReleaseActCtx(ctx);
    CHECK(DeleteFileW(path));
    SetLastError(0);
    ctx=CreateActCtxW(&a);
    CHECK(ctx==INVALID_HANDLE_VALUE && GetLastError()==ERROR_FILE_NOT_FOUND);
    if(ctx!=INVALID_HANDLE_VALUE)ReleaseActCtx(ctx);
    printf("QA ACTCTX checks=%u failed=%u\n",checks,errors);
    return errors!=0;
}
