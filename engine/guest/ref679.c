#include <windows.h>
#include <stdio.h>
typedef LONG (NTAPI *SetT)(HANDLE, LARGE_INTEGER *, void *, void *, BOOLEAN, LONG, BOOLEAN *);
typedef LONG (NTAPI *CancelT)(HANDLE, BOOLEAN *);
typedef LONG (NTAPI *QueryT)(HANDLE, ULONG, void *, ULONG, ULONG *);
typedef struct { LARGE_INTEGER remaining; BOOLEAN state; } Info;
#define CHECK(x) do { if (!(x)) {printf("FAIL679 line=%d err=%lu\n", __LINE__,GetLastError());return 1;} } while (0)
int main(void) {
    HMODULE ntdll=GetModuleHandleW(L"ntdll.dll");
    SetT set=(SetT)GetProcAddress(ntdll,"NtSetTimer");
    CancelT cancel=(CancelT)GetProcAddress(ntdll,"NtCancelTimer");
    QueryT query=(QueryT)GetProcAddress(ntdll,"NtQueryTimer");
    CHECK(set && cancel && query);
    HANDLE timer=CreateWaitableTimerW(NULL,TRUE,NULL);
    CHECK(timer);
    LARGE_INTEGER soon, later;
    soon.QuadPart=-10000;
    later.QuadPart=-300000000;
    BOOLEAN prev=99;
    Info info={0};
    ULONG size=0;
    CHECK(!set(timer,&soon,NULL,NULL,FALSE,0,&prev));
    Sleep(100);
    CHECK(!query(timer,0,&info,sizeof(info),&size));
    CHECK(!prev && info.state && size==16);
    printf("QA679 prev=%d elapsed=%d len=%lu\n",prev,info.state,size);
    CHECK(!cancel(timer,&prev));
    CHECK(WaitForSingleObject(timer,0)==WAIT_OBJECT_0);
    CHECK(prev);
    printf("QA679 cancelled=%d\n",prev);
    CHECK(!set(timer,&later,NULL,NULL,FALSE,0,&prev));
    CHECK(!query(timer,0,&info,sizeof(info),&size));
    CHECK(prev && info.remaining.QuadPart>0 && !info.state);
    printf("QA679 replaced=%d remaining=%d state=%d\n",prev,info.remaining.QuadPart>0,info.state);
    CHECK(!cancel(timer,&prev));
    CHECK(WaitForSingleObject(timer,0)==WAIT_TIMEOUT);
    CHECK(!prev);
    printf("QA679 pending=%d\n",prev);
    HANDLE limited=NULL;
    CHECK(DuplicateHandle(GetCurrentProcess(),timer,GetCurrentProcess(),&limited,TIMER_MODIFY_STATE,FALSE,0));
    LONG err=query(limited,0,&info,sizeof(info),&size);
    CHECK(err==(LONG)0xc0000022u);
    printf("QA679 denied=%lx\n",err);
    CHECK(CloseHandle(limited));
    CHECK(!set(timer,&soon,NULL,NULL,FALSE,0,&prev));
    Sleep(100);
    CHECK(!cancel(timer,&prev) && prev);
    CHECK(WaitForSingleObject(timer,0)==WAIT_OBJECT_0);
    CHECK(CloseHandle(timer));
    puts("QA679 direct_cancel=1");
    return 0;
}
