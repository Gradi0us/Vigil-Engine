// R19 x64 reference. No persistent changes: only our own process, private
// allocations and unnamed kernel objects. No IDs, addresses or timings in output.
#define WIN32_LEAN_AND_MEAN
#define _WIN32_WINNT 0x0601
#include <windows.h>
#include <stdio.h>

static unsigned rows;
static void emit(const char *group, const char *variant, const char *op, DWORD value) {
    printf("CASE %s.%s.%s %lu\n",group,variant,op,value);
    ++rows;
}
static HANDLE copy_handle(HANDLE src, BOOL inherit) {
    HANDLE dst=NULL, me=GetCurrentProcess();
    return DuplicateHandle(me,src,me,&dst,0,inherit,DUPLICATE_SAME_ACCESS) ? dst : NULL;
}
static DWORD result(BOOL ok) { return ok ? 0 : GetLastError(); }
static DWORD nonzero(FILETIME v) { return (v.dwLowDateTime|v.dwHighDateTime)!=0; }
static void process_checks(const char *v, HANDLE h) {
    DWORD code=0;
    DWORD_PTR mask=0,system=0;
    FILETIME create={0},exit_time={0},kernel={0},user={0};
    BOOL wow=TRUE;
    emit("process",v,"pid",GetProcessId(h)==GetCurrentProcessId());
    emit("process",v,"exit_query",result(GetExitCodeProcess(h,&code)));
    emit("process",v,"active",code==STILL_ACTIVE);
    emit("process",v,"wait",WaitForSingleObject(h,0));
    emit("process",v,"affinity",GetProcessAffinityMask(h,&mask,&system) && mask && !(mask & ~system));
    emit("process",v,"created",GetProcessTimes(h,&create,&exit_time,&kernel,&user) && nonzero(create));
    emit("process",v,"native",IsWow64Process(h,&wow) && !wow);
    emit("process",v,"priority",GetPriorityClass(h)!=0);
}
static DWORD WINAPI worker(LPVOID arg) {
    return WaitForSingleObject((HANDLE)arg,15000)==WAIT_OBJECT_0 ? 79 : 80;
}
static void thread_checks(const char *v, HANDLE h, DWORD id) {
    DWORD code=0;
    BOOL disabled=FALSE;
    ULONG64 cycles=0;
    FILETIME create={0},exit_time={0},kernel={0},user={0};
    emit("process",v,"tid",id && GetThreadId(h)==id);
    emit("process",v,"owner",GetProcessIdOfThread(h)==GetCurrentProcessId());
    emit("process",v,"exit_query",result(GetExitCodeThread(h,&code)));
    emit("process",v,"exit_code",code);
    emit("process",v,"wait",WaitForSingleObject(h,0));
    emit("process",v,"priority",GetThreadPriority(h)!=THREAD_PRIORITY_ERROR_RETURN);
    emit("process",v,"boost",result(GetThreadPriorityBoost(h,&disabled)));
    emit("process",v,"times",result(GetThreadTimes(h,&create,&exit_time,&kernel,&user)));
    emit("process",v,"created",nonzero(create));
    emit("process",v,"cycles",result(QueryThreadCycleTime(h,&cycles)));
}
static void processes(void) {
    HANDLE me=GetCurrentProcess(),dup=copy_handle(me,FALSE);
    process_checks("self",me);
    process_checks("self_dup",dup);
    if (dup) CloseHandle(dup);
    DWORD rights[]={PROCESS_QUERY_INFORMATION,PROCESS_QUERY_LIMITED_INFORMATION};
    for (int i=0;i<2;i++) {
        HANDLE h=OpenProcess(rights[i],FALSE,GetCurrentProcessId());
        process_checks(i?"self_limited":"self_query",h);
        if (h) CloseHandle(h);
    }
    HANDLE cur=GetCurrentThread();
    DWORD tid=GetCurrentThreadId();
    thread_checks("thread_self",cur,tid);
    dup=copy_handle(cur,FALSE);
    thread_checks("thread_dup",dup,tid);
    if (dup) CloseHandle(dup);
    HANDLE opened=OpenThread(THREAD_QUERY_INFORMATION,FALSE,tid);
    thread_checks("thread_query",opened,tid);
    if (opened) CloseHandle(opened);
    HANDLE gate=CreateEventW(NULL,TRUE,FALSE,NULL);
    DWORD child=0;
    HANDLE h=gate?CreateThread(NULL,0,worker,gate,CREATE_SUSPENDED,&child):NULL;
    thread_checks("thread_suspended",h,child);
    if (h) ResumeThread(h);
    thread_checks("thread_active",h,child);
    if (gate) SetEvent(gate);
    DWORD joined=h?WaitForSingleObject(h,5000):WAIT_FAILED;
    thread_checks("thread_joined",h,child);
    if (h) CloseHandle(h);
    if (gate && (!h || joined==WAIT_OBJECT_0)) CloseHandle(gate);
    DWORD a=TlsAlloc(),b=TlsAlloc();
    int local=42;
    emit("process","tls","allocated",a!=TLS_OUT_OF_INDEXES && b!=TLS_OUT_OF_INDEXES && a!=b);
    emit("process","tls","initial",TlsGetValue(a)==NULL);
    emit("process","tls","store",result(TlsSetValue(a,&local)));
    emit("process","tls","read",TlsGetValue(a)==&local);
    emit("process","tls","isolated",TlsGetValue(b)==NULL);
    emit("process","tls","clear",result(TlsSetValue(a,NULL)));
    emit("process","tls","cleared",TlsGetValue(a)==NULL);
    emit("process","tls","free",result(TlsFree(a)));
    if (b!=TLS_OUT_OF_INDEXES) TlsFree(b);
}
static void memory(void) {
    SYSTEM_INFO si;
    GetSystemInfo(&si);
    SIZE_T page=si.dwPageSize;
    for (unsigned i=0;i<8;i++) {
        char v[32];
        sprintf_s(v,sizeof v,"offset%u_pages%u",i%4,1+i/4);
        SIZE_T offset=(i%4)*page, length=(1+i/4)*page;
        BYTE *p=VirtualAlloc(NULL,8*page,MEM_RESERVE,PAGE_NOACCESS);
        BYTE *target=p?p+offset:NULL;
        MEMORY_BASIC_INFORMATION info={0};
        emit("memory",v,"reserve",p!=NULL);
        emit("memory",v,"reserved_state",p && VirtualQuery(target,&info,sizeof info) && info.State==MEM_RESERVE);
        BYTE *committed=p?VirtualAlloc(target,length,MEM_COMMIT,PAGE_READWRITE):NULL;
        emit("memory",v,"commit",committed && committed==target);
        emit("memory",v,"committed_state",committed && VirtualQuery(target,&info,sizeof info) && info.State==MEM_COMMIT && info.Protect==PAGE_READWRITE);
        emit("memory",v,"range",committed && info.AllocationBase==p && info.BaseAddress==target && info.RegionSize==length);
        DWORD old=0;
        emit("memory",v,"protect",committed && VirtualProtect(target,length,PAGE_READONLY,&old) && old==PAGE_READWRITE);
        emit("memory",v,"readonly",committed && VirtualQuery(target+length-1,&info,sizeof info) && info.Protect==PAGE_READONLY);
        emit("memory",v,"decommit",committed && VirtualFree(target,length,MEM_DECOMMIT));
        emit("memory",v,"post_state",p && VirtualQuery(target,&info,sizeof info) && info.State==MEM_RESERVE);
        emit("memory",v,"release",p && VirtualFree(p,0,MEM_RELEASE));
    }
}
static void sync_checks(void) {
    char v[32];
    for (unsigned i=0;i<16;i++) {
        sprintf_s(v,sizeof v,"events%u",i);
        HANDLE ev[2]={ CreateEventW(NULL,(i&1)!=0,(i&2)!=0,NULL),
                       CreateEventW(NULL,(i&4)!=0,(i&8)!=0,NULL) };
        emit("sync",v,"all",WaitForMultipleObjects(2,ev,TRUE,0));
        emit("sync",v,"any",WaitForMultipleObjects(2,ev,FALSE,0));
        SetEvent(ev[1]);
        emit("sync",v,"after_set",WaitForMultipleObjects(2,ev,FALSE,0));
        ResetEvent(ev[0]);
        emit("sync",v,"after_reset",WaitForMultipleObjects(2,ev,FALSE,0));
        for (int j=0;j<2;j++) if (ev[j]) CloseHandle(ev[j]);
    }
    for (LONG n=0;n<=5;n++) {
        sprintf_s(v,sizeof v,"sem%ld",n);
        HANDLE sem=CreateSemaphoreW(NULL,n,5,NULL);
        LONG prev=-1;
        emit("sync",v,"initial",WaitForSingleObject(sem,0));
        emit("sync",v,"add_two",result(ReleaseSemaphore(sem,2,&prev)));
        emit("sync",v,"previous",(DWORD)prev);
        emit("sync",v,"final",WaitForSingleObject(sem,0));
        if (sem) CloseHandle(sem);
    }
    for (int i=0;i<2;i++) {
        HANDLE m=CreateMutexW(NULL,i,NULL);
        sprintf_s(v,sizeof v,"mutex%d",i);
        emit("sync",v,"first",WaitForSingleObject(m,0));
        emit("sync",v,"recursive",WaitForSingleObject(m,0));
        emit("sync",v,"release_one",result(ReleaseMutex(m)));
        emit("sync",v,"release_two",result(ReleaseMutex(m)));
        emit("sync",v,"release_three",result(ReleaseMutex(m)));
        emit("sync",v,"unowned",result(ReleaseMutex(m)));
        if (m) CloseHandle(m);
    }
}
static void handles(void) {
    const char *names[]={"event","mutex","semaphore","timer","section"};
    for (unsigned i=0;i<5;i++) for (int inherit=0;inherit<=1;inherit++) {
        char v[32];
        sprintf_s(v,sizeof v,"%s%d",names[i],inherit);
        SECURITY_ATTRIBUTES sa={sizeof(sa),NULL,inherit};
        HANDLE h=NULL;
        switch (i) {
        case 0: h=CreateEventW(&sa,FALSE,FALSE,NULL); break;
        case 1: h=CreateMutexW(&sa,FALSE,NULL); break;
        case 2: h=CreateSemaphoreW(&sa,0,2,NULL); break;
        case 3: h=CreateWaitableTimerW(&sa,FALSE,NULL); break;
        case 4: h=CreateFileMappingW(INVALID_HANDLE_VALUE,&sa,PAGE_READWRITE,0,4096,NULL); break;
        }
        DWORD flags=0;
        emit("handles",v,"created",h!=NULL);
        emit("handles",v,"initial",GetHandleInformation(h,&flags)?flags:MAXDWORD);
        HANDLE d=h?copy_handle(h,!inherit):NULL;
        emit("handles",v,"duplicated",d && d!=h);
        emit("handles",v,"copy_flags",GetHandleInformation(d,&flags)?flags:MAXDWORD);
        emit("handles",v,"change",result(SetHandleInformation(h,HANDLE_FLAG_INHERIT,inherit?0:HANDLE_FLAG_INHERIT)));
        emit("handles",v,"modified_flags",GetHandleInformation(h,&flags)?flags:MAXDWORD);
        emit("handles",v,"close_source",h && CloseHandle(h));
        emit("handles",v,"closed_query",result(GetHandleInformation(h,&flags)));
        emit("handles",v,"copy_survives",GetHandleInformation(d,&flags)?flags:MAXDWORD);
        emit("handles",v,"close_copy",d && CloseHandle(d));
    }
}
int main(void) {
    processes();
    memory();
    sync_checks();
    handles();
    return rows==380?0:1;
}
