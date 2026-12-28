/* No service changes or external dependencies. --history is a negative
   diagnostic fixture, never part of the normal comparison exit status. */
#define WIN32_LEAN_AND_MEAN
#define _WIN32_WINNT 0x0601
#include <windows.h>
#include <stdio.h>
#include <string.h>

static unsigned rows;
static void emit(const char *group, const char *label, const char *test, DWORD value) {
    printf("CASE %s.%s.%s %lu\n",group,label,test,value);
    ++rows;
}

static void loader(void) {
    static const struct {const char *name, *symbol;} dlls[] = {
        {"kernel32","GetCurrentProcessId"}, {"ntdll","NtClose"},
        {"advapi32","RegCloseKey"}, {"user32","GetSystemMetrics"},
        {"ole32","CoInitializeEx"}, {"oleaut32","SysFreeString"},
        {"shell32","ShellExecuteW"}, {"gdi32","DeleteObject"},
        {"ws2_32","WSAStartup"}, {"winmm","timeGetTime"},
        {"version","GetFileVersionInfoSizeW"}, {"bcrypt","BCryptGenRandom"}
    };
    for (unsigned i=0;i<sizeof dlls/sizeof dlls[0];i++) {
        const char *id=dlls[i].name;
        char name[48];
        wchar_t wide[48];
        sprintf_s(name,sizeof name,"%s.dll",id);
        for (unsigned j=0;j<=strlen(name);j++) wide[j]=(wchar_t)name[j];
        HMODULE first=LoadLibraryW(wide);
        HMODULE second=LoadLibraryExA(id,NULL,0);
        emit("dyn",id,"load",first!=NULL);
        emit("dyn",id,"alias",first && first==second);
        emit("dyn",id,"lookup",first && GetModuleHandleA(name)==first);
        FARPROC symbol=first?GetProcAddress(first,dlls[i].symbol):NULL;
        emit("dyn",id,"export",symbol!=NULL);
        SetLastError(0);
        DWORD missing=first && !GetProcAddress(first,"VigilRef185ntAbsent_6aB5")?GetLastError():0;
        emit("dyn",id,"missing",missing);
        BOOL released=second && FreeLibrary(second);
        emit("dyn",id,"retained",released && symbol && GetProcAddress(first,dlls[i].symbol)==symbol);
        if (first) FreeLibrary(first);
    }
}

static DWORD tls,fls;
static int workerTag,mainTag;
static volatile LONG cleanups;
static BOOL isolated,stored,assigned;
static DWORD fileError;
static void NTAPI cleanup(PVOID tag) {
    if (tag==&workerTag) InterlockedIncrement(&cleanups);
}
static DWORD WINAPI worker(void *arg) {
    isolated=TlsGetValue(tls)==NULL && FlsGetValue(fls)==NULL;
    stored=TlsSetValue(tls,arg) && TlsGetValue(tls)==arg;
    assigned=FlsSetValue(fls,arg) && FlsGetValue(fls)==arg;
    HANDLE f=CreateFileW(L"VigilRef185ntMissing_8C1E719D.bin",GENERIC_READ,FILE_SHARE_READ,
                         NULL,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,NULL);
    if (f==INVALID_HANDLE_VALUE) fileError=GetLastError();
    else CloseHandle(f);
    return 0x185;
}
static int callbacks(void) {
    tls=TlsAlloc();
    fls=FlsAlloc(cleanup);
    if (tls==TLS_OUT_OF_INDEXES || fls==FLS_OUT_OF_INDEXES) return 2;
    emit("thread","tls","main_set",TlsSetValue(tls,&mainTag));
    emit("thread","fls","main_set",FlsSetValue(fls,&mainTag));
    HANDLE thread=CreateThread(NULL,0,worker,&workerTag,0,NULL);
    if (!thread || WaitForSingleObject(thread,10000)!=WAIT_OBJECT_0) return 3;
    DWORD code=0;
    emit("thread","worker","exit",GetExitCodeThread(thread,&code)?code:0);
    emit("thread","worker","isolated",isolated);
    emit("thread","worker","tls",stored);
    emit("thread","worker","fls",assigned);
    emit("thread","worker","missing",fileError);
    emit("thread","fls","cleanup",InterlockedCompareExchange(&cleanups,0,0));
    emit("thread","tls","retained",TlsGetValue(tls)==&mainTag);
    emit("thread","fls","retained",FlsGetValue(fls)==&mainTag);
    emit("thread","tls","free",TlsFree(tls));
    emit("thread","fls","free",FlsFree(fls));
    CloseHandle(thread);
    return 0;
}

typedef LONG (NTAPI *NtDup)(HANDLE,HANDLE,HANDLE,HANDLE *,ACCESS_MASK,ULONG,ULONG);
typedef LONG (NTAPI *NtCloseFn)(HANDLE);
typedef LONG (NTAPI *NtEvent)(HANDLE,LONG *);
static int handles(void) {
    HMODULE n=GetModuleHandleW(L"ntdll.dll");
    if (!n) return 4;
    NtDup dupObj=(NtDup)GetProcAddress(n,"NtDuplicateObject");
    NtCloseFn closeObj=(NtCloseFn)GetProcAddress(n,"NtClose");
    NtEvent set=(NtEvent)GetProcAddress(n,"NtSetEvent");
    NtEvent reset=(NtEvent)GetProcAddress(n,"NtResetEvent");
    static const char *labels[]={"auto_idle","auto_ready","manual_idle","manual_ready"};
    for (unsigned i=0;i<4;i++) {
        const char *id=labels[i];
        HANDLE me=GetCurrentProcess(), copy=NULL;
        HANDLE event=CreateEventW(NULL,(i&2)!=0,(i&1)!=0,NULL);
        if (!event) return 5;
        DWORD absent=ERROR_PROC_NOT_FOUND;
        emit("nthandle",id,"dup",dupObj?(DWORD)dupObj(me,event,me,&copy,0,0,DUPLICATE_SAME_ACCESS):absent);
        emit("nthandle",id,"initial",WaitForSingleObject(event,0));
        emit("nthandle",id,"alias",copy?WaitForSingleObject(copy,0):WAIT_FAILED);
        emit("nthandle",id,"set",set?(DWORD)set(event,NULL):absent);
        emit("nthandle",id,"release",closeObj?(DWORD)closeObj(event):absent);
        if (!closeObj) CloseHandle(event);
        emit("nthandle",id,"retained",copy?WaitForSingleObject(copy,0):WAIT_FAILED);
        emit("nthandle",id,"reset",copy && reset?(DWORD)reset(copy,NULL):absent);
        emit("nthandle",id,"idle",copy?WaitForSingleObject(copy,0):WAIT_FAILED);
        emit("nthandle",id,"close",copy && closeObj?(DWORD)closeObj(copy):absent);
        if (copy && !closeObj) CloseHandle(copy);
    }
    return 0;
}
int main(int argc,char **argv) {
    int history=argc==2 && !strcmp(argv[1],"--history");
    if (argc!=1 && !history) return 64;
    loader();
    int rc=handles();
    if (!rc) rc=callbacks();
    if (rc || rows!=120) return rc?rc:6;
    fflush(stdout);
    if (history) {
        for (int i=0;i<1280;i++) (void)GetCurrentProcessId();
        ExitProcess(0x901);
    }
    return 0;
}
